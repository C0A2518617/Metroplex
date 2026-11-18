#include "engine/simulation/city_network_systems.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>

namespace metroplex::simulation {
namespace {
constexpr std::uint32_t UpdatePeriod = 120U;
constexpr double Infinity = std::numeric_limits<double>::infinity();
bool fraction(double value) noexcept { return std::isfinite(value) && value >= 0.0 && value <= 1.0; }
freight::LogisticsConfig freight_config() {
    freight::LogisticsConfig result;
    result.update_period = UpdatePeriod;
    result.road_capacity = 0.0;
    return result;
}
transport::MultimodalConfig passenger_config() {
    transport::MultimodalConfig result;
    result.update_period = UpdatePeriod;
    result.rail_access_floor = 0.0;
    return result;
}
}

CityNetworkSystems::CityNetworkSystems(std::size_t count)
    : logistics_(count, freight_config()), multimodal_(count, passenger_config()), rail_shares_(count) {}

bool CityNetworkSystems::set_policy(CityNetworkPolicy value) noexcept {
    if (!fraction(value.freight_road_allocation) || !fraction(value.freight_rail_allocation)) return false;
    policy_ = value;
    return true;
}

bool CityNetworkSystems::tick(std::uint64_t tick_value, const world::ChunkWorld& world,
    const economy::AggregateEconomy& economy, const rail::RailNetwork& rail,
    const transport::RoadNetwork& roads, const transport::ChunkAccessMapping& mapping,
    std::span<const transport::GoodsGateway> gateways, double road_congestion) {
    const auto count = rail_shares_.size();
    if (world.chunks().size() != count || economy.chunk_count() != count || mapping.access_nodes.size() != count) return false;
    if (logistics_.has_update_tick() && (tick_value <= logistics_.last_update_tick() ||
        tick_value - logistics_.last_update_tick() < UpdatePeriod)) return false;
    if (road_revision_ != roads.revision() || road_cost_revision_ != roads.cost_capacity_revision() || mapping_hash_ != mapping.state_hash) {
        road_distances_.clear();
        road_revision_ = roads.revision(); road_cost_revision_ = roads.cost_capacity_revision();
        mapping_hash_ = mapping.state_hash;
    }
    double road_capacity = 0.0;
    for (const auto& edge : roads.edges())
        if (edge.enabled && std::isfinite(edge.capacity) && edge.capacity > 0.0) road_capacity += edge.capacity;
    // Each shipment typically traverses several directed links. Reserving a
    // fraction of mean corridor capacity avoids counting every link as a new
    // independent, unlimited freight highway.
    road_capacity = roads.edges().empty() ? 0.0 : road_capacity /
        std::max(1.0, std::sqrt(static_cast<double>(roads.nodes().size())));

    std::vector<std::vector<std::uint64_t>> freight_services(count);
    double rail_capacity = 0.0;
    const auto station_chunk = [&](rail::RailStationId id) -> std::size_t {
        const auto station = std::find_if(rail.stations().begin(), rail.stations().end(), [id](const auto& s) { return s.id == id; });
        if (station == rail.stations().end()) return count;
        std::size_t closest = count; double distance = Infinity;
        for (std::size_t i = 0; i < count; ++i) {
            const auto node = mapping.access_nodes[i];
            if (node >= roads.nodes().size()) continue;
            const auto& position = roads.nodes()[node];
            const auto delta = std::hypot(position.x - station->x, position.y - station->z);
            if (delta < distance) { closest = i; distance = delta; }
        }
        return closest;
    };
    for (const auto& service : rail.services()) {
        if (service.state != rail::RailOperatingState::Active || service.type != rail::RailServiceType::Freight ||
            service.capacity_per_hour <= 0.0 || !rail.service_opening_status(service.id).ready()) continue;
        rail_capacity += service.capacity_per_hour;
        for (const auto stop : service.stops) {
            const auto chunk = station_chunk(stop);
            if (chunk < count) freight_services[chunk].push_back(service.id);
        }
    }
    auto freight_settings = logistics_.config();
    freight_settings.road_capacity = road_capacity * policy_.freight_road_allocation;
    freight_settings.rail_capacity = rail_capacity * policy_.freight_rail_allocation;
    (void)logistics_.set_config(freight_settings);
    std::vector<freight::ExternalConnection> connections;
    connections.reserve(gateways.size());
    const auto external = economy.external_economy();
    for (const auto& gateway : gateways) {
        if (gateway.chunk_index >= count) continue;
        const auto physical=std::find_if(gateway_modes_.begin(),gateway_modes_.end(),[&](const auto& value){return value.first==gateway.id;});
        connections.push_back({gateway.id, physical==gateway_modes_.end()?freight::ConnectionMode::Road:physical->second, gateway.chunk_index,
            (gateway.external_import_demand > 0.0 ? std::min(gateway.import_capacity, gateway.external_import_demand) : gateway.import_capacity) * external.import_capacity,
            (gateway.external_export_demand > 0.0 ? std::min(gateway.export_capacity, gateway.external_export_demand) : gateway.export_capacity) * external.export_capacity,
            std::max(gateway.import_cost, gateway.export_cost),
            (gateway.external_export_demand > 0.0 ? gateway.external_export_demand : gateway.export_capacity) * external.export_capacity, gateway.enabled});
    }
    if (!logistics_.replace_connections(connections)) return false;
    const auto route_cost = [&](std::uint32_t from, std::uint32_t to, freight::FreightMode mode) -> double {
        if (from >= count || to >= count) return Infinity;
        if (mode == freight::FreightMode::Rail) {
            const auto same_service = std::any_of(freight_services[from].begin(), freight_services[from].end(),
                [&](const auto id) {
                    return std::find(freight_services[to].begin(), freight_services[to].end(), id) != freight_services[to].end();
                });
            if (!same_service) return Infinity;
            const auto a = world.chunks()[from].coord(), b = world.chunks()[to].coord();
            return 1.0 + std::hypot(static_cast<double>(a.x) - b.x, static_cast<double>(a.y) - b.y);
        }
        const auto origin = mapping.access_nodes[from], destination = mapping.access_nodes[to];
        if (origin >= roads.nodes().size() || destination >= roads.nodes().size()) return Infinity;
        auto found = road_distances_.find(origin);
        if (found == road_distances_.end()) {
            std::vector<double> distances(roads.nodes().size(), Infinity);
            using Entry = std::pair<double, transport::RoadNodeId>;
            std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> open;
            distances[origin] = 0.0; open.push({0.0, origin});
            while (!open.empty()) {
                const auto [distance, node] = open.top(); open.pop();
                if (distance != distances[node]) continue;
                for (const auto edge_id : roads.outgoing_edges(node)) {
                    const auto& edge = roads.edges()[edge_id];
                    if (!edge.enabled || edge.capacity <= 0.0 || edge.to >= distances.size()) continue;
                    const auto cost = std::max(0.001, edge.free_flow_cost);
                    if (!std::isfinite(cost) || distance + cost >= distances[edge.to]) continue;
                    distances[edge.to] = distance + cost; open.push({distances[edge.to], edge.to});
                }
            }
            // Keep only chunk destinations, not every street node, in the
            // long-lived cache. Large detailed road graphs then use O(zones^2)
            // cached values instead of O(zones * road nodes).
            std::vector<double> chunk_distances(count, Infinity);
            for (std::size_t i = 0; i < count; ++i) if (mapping.access_nodes[i] < distances.size())
                chunk_distances[i] = distances[mapping.access_nodes[i]];
            found = road_distances_.emplace(origin, std::move(chunk_distances)).first;
        }
        return std::isfinite(found->second[to]) ? 1.0 + found->second[to] : Infinity;
    };
    const auto freight = logistics_.tick(tick_value, world, economy, road_congestion, route_cost);
    auto passenger_settings = multimodal_.config();
    passenger_settings.road_capacity = road_capacity;
    // Feed the real previous road assignment back into the competing mode's
    // generalized time, so a road bottleneck can change the player's choice.
    passenger_settings.road_free_flow_minutes = 18.0 * (1.0 + 0.5 * std::clamp(
        std::isfinite(road_congestion) ? road_congestion : 0.0, 0.0, 4.0));
    (void)multimodal_.set_config(passenger_settings);
    const auto& actual = rail.demand().chunk_share;
    const std::vector<double> no_rail(count, 0.0);
    (void)multimodal_.tick(tick_value, world, economy, rail, &logistics_,
        actual.size() == count ? std::span<const double>(actual) : std::span<const double>(no_rail));
    for (std::size_t i = 0; i < count; ++i) {
        const auto& zone = multimodal_.zones()[i];
        const auto demand = zone.road_passenger_trips + zone.rail_passenger_trips;
        const auto model_share = demand > 0.0 ? zone.rail_passenger_trips / demand : 0.0;
        rail_shares_[i] = i < actual.size() && std::isfinite(actual[i]) ?
            std::clamp(std::min(actual[i], model_share), 0.0, 1.0) : 0.0;
    }
    return freight.updated;
}

void CityNetworkSystems::merge_logistics_inputs(std::span<land_use::LandUseLogisticsInput> inputs) const noexcept {
    if (inputs.size() != logistics_.chunks().size()) return;
    for (std::size_t i = 0; i < inputs.size(); ++i) {
        const auto& commodity = logistics_.chunks()[i];
        auto& input = inputs[i];
        input.industrial_logistics_accessibility = std::min(input.industrial_logistics_accessibility, commodity.availability);
        input.commercial_goods_accessibility = std::min(input.commercial_goods_accessibility, commodity.availability);
        input.freight_cost_modifier = std::max(input.freight_cost_modifier, std::clamp(commodity.logistics_cost, 1.0, 2.0));
    }
}

bool CityNetworkSystems::validate_invariants() const noexcept {
    if (!fraction(policy_.freight_road_allocation) || !fraction(policy_.freight_rail_allocation) ||
        logistics_.chunks().size() != rail_shares_.size() || multimodal_.zones().size() != rail_shares_.size() ||
        !logistics_.validate_invariants() || !multimodal_.validate_invariants()) return false;
    return std::all_of(rail_shares_.begin(), rail_shares_.end(), fraction);
}

CityNetworkPersistentState CityNetworkSystems::capture_persistent_state() const {
    return {policy_, logistics_.capture_persistent_state(), multimodal_.capture_persistent_state(), rail_shares_};
}

bool CityNetworkSystems::restore_persistent_state(const CityNetworkPersistentState& state, std::string* error) {
    const auto fail = [&](const char* message) { if (error) *error = message; return false; };
    if (state.rail_shares.size() != state.logistics.chunks.size() || state.rail_shares.size() != state.multimodal.zones.size())
        return fail("city network chunk count mismatch");
    CityNetworkSystems candidate(state.rail_shares.size());
    if (!candidate.set_policy(state.policy)) return fail("invalid freight capacity policy");
    if (!candidate.logistics_.restore_persistent_state(state.logistics, error) ||
        !candidate.multimodal_.restore_persistent_state(state.multimodal, error)) return false;
    candidate.rail_shares_ = state.rail_shares;
    if (!candidate.validate_invariants()) return fail("invalid city network rail shares");
    *this = std::move(candidate); return true;
}

} // namespace metroplex::simulation
