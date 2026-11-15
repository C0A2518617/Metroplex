#include "engine/transport/traffic_limits.h"
#include "engine/transport/goods_flow.h"

// Keep this translation unit coupled to transport-demand ABI changes.

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <numeric>
#include <queue>
#include <unordered_map>

namespace metroplex::transport {
namespace {

double clamp01(double value, double fallback = 0.0) noexcept {
    return std::isfinite(value) ? std::clamp(value, 0.0, 1.0) : fallback;
}

double nonnegative(double value) noexcept { return std::isfinite(value) ? std::max(0.0, value) : 0.0; }

std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash * 0x100000001B3ULL;
}

std::uint64_t double_bits(double value) noexcept { return std::bit_cast<std::uint64_t>(value); }

std::uint32_t manhattan(const world::Chunk& left, const world::Chunk& right) noexcept {
    const auto dx = std::llabs(static_cast<long long>(left.coord().x) - right.coord().x);
    const auto dy = std::llabs(static_cast<long long>(left.coord().y) - right.coord().y);
    return static_cast<std::uint32_t>(std::min<long long>(std::numeric_limits<std::uint32_t>::max(), dx + dy));
}

struct FreightCostTree {
    std::vector<double> distance;
};

FreightCostTree shortest_freight_tree(const RoadNetwork& network, RoadNodeId origin, bool congested) {
    FreightCostTree result;
    result.distance.assign(network.nodes().size(), std::numeric_limits<double>::infinity());
    if (origin >= result.distance.size()) return result;
    using QueueEntry = std::pair<double, RoadNodeId>;
    std::priority_queue<QueueEntry, std::vector<QueueEntry>, std::greater<>> queue;
    result.distance[origin] = 0.0;
    queue.emplace(0.0, origin);
    while (!queue.empty()) {
        const auto [distance, node] = queue.top();
        queue.pop();
        if (distance != result.distance[node]) continue;
        for (const auto edge_id : network.outgoing_edges(node)) {
            if (edge_id >= network.edges().size()) continue;
            const auto& edge = network.edges()[edge_id];
            const auto cost = congested ? edge.congested_cost : edge.free_flow_cost;
            if (!edge.enabled || edge.to >= result.distance.size() || !std::isfinite(cost) || cost < 0.0) continue;
            const auto candidate = distance + cost;
            if (candidate < result.distance[edge.to]) {
                result.distance[edge.to] = candidate;
                queue.emplace(candidate, edge.to);
            }
        }
    }
    return result;
}

std::vector<double> physical_freight_tree(const RoadNetwork& network,
    const std::vector<std::vector<RoadEdgeId>>& incoming,
    const std::vector<std::pair<RoadNodeId, double>>& seeds, bool reverse) {
    std::vector<double> distance(network.nodes().size(), std::numeric_limits<double>::infinity());
    using Entry = std::pair<double, RoadNodeId>;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<>> queue;
    for (const auto& [node, cost] : seeds) if (node < distance.size() && cost < distance[node]) {
        distance[node] = cost;
        queue.emplace(cost, node);
    }
    while (!queue.empty()) {
        const auto [cost, node] = queue.top(); queue.pop();
        if (cost != distance[node]) continue;
        const auto visit = [&](RoadEdgeId id) {
            if (id >= network.edges().size()) return;
            const auto& edge = network.edges()[id];
            const auto next = reverse ? edge.from : edge.to;
            if (!edge.enabled || edge.capacity <= 0.0 || next >= distance.size() ||
                !std::isfinite(edge.free_flow_cost) || edge.free_flow_cost < 0.0) return;
            const auto candidate = cost + edge.free_flow_cost;
            if (candidate < distance[next]) { distance[next] = candidate; queue.emplace(candidate, next); }
        };
        if (reverse) for (const auto id : incoming[node]) visit(id);
        else for (const auto id : network.outgoing_edges(node)) visit(id);
    }
    return distance;
}

} // namespace

AggregateGoodsFlow::AggregateGoodsFlow(std::size_t chunk_count, GoodsFlowConfig config)
    : config_(config), chunks_(chunk_count) {
    config_.update_period = std::max(1U, config_.update_period);
    config_.candidate_radius = std::max(1U, config_.candidate_radius);
    config_.top_k_suppliers = std::max(1U, config_.top_k_suppliers);
    config_.region_radius = std::max(1U, config_.region_radius);
    config_.production_per_industrial_job = std::max(0.0, std::isfinite(config_.production_per_industrial_job) ? config_.production_per_industrial_job : 1.0);
    config_.household_demand_per_person = std::max(0.0, std::isfinite(config_.household_demand_per_person) ? config_.household_demand_per_person : 0.18);
    config_.commercial_demand_per_job = std::max(0.0, std::isfinite(config_.commercial_demand_per_job) ? config_.commercial_demand_per_job : 0.35);
    config_.commercial_demand_per_space = std::max(0.0, std::isfinite(config_.commercial_demand_per_space) ? config_.commercial_demand_per_space : 0.015);
    config_.external_import_penalty = std::max(0.0, std::isfinite(config_.external_import_penalty) ? config_.external_import_penalty : 1.25);
    config_.external_export_penalty = std::max(0.0, std::isfinite(config_.external_export_penalty) ? config_.external_export_penalty : 1.10);
    config_.inventory_capacity_per_chunk = std::max(0.0, std::isfinite(config_.inventory_capacity_per_chunk) ? config_.inventory_capacity_per_chunk : 5000.0);
    config_.inventory_carryover = clamp01(config_.inventory_carryover, 1.0);
    config_.accessibility_smoothing = clamp01(config_.accessibility_smoothing, 0.25);
    config_.shortage_smoothing = clamp01(config_.shortage_smoothing, 0.25);
    config_.production_smoothing = clamp01(config_.production_smoothing, 0.25);
    config_.shipment_minimum = std::max(1.0e-12, std::isfinite(config_.shipment_minimum) ? config_.shipment_minimum : 1.0e-9);
    config_.external_demand_scale = std::max(0.0, std::isfinite(config_.external_demand_scale) ? config_.external_demand_scale : 1.0);
    config_.freight_distance_sensitivity = std::clamp(std::isfinite(config_.freight_distance_sensitivity) ? config_.freight_distance_sensitivity : 1.0, 0.1, 8.0);
    for (auto& state : chunks_) {
        state.industrial_logistics_accessibility = 1.0;
        state.commercial_goods_accessibility = 1.0;
        state.external_gateway_accessibility = 1.0;
    }
}

void AggregateGoodsFlow::invalidate_construction_supply() noexcept {
    construction_supply_valid_ = false;
    construction_import_headroom_ = 0.0;
    // Availability expires every tick. Connectivity does not: retain the
    // existing vectors, guarded by topology/cost/mapping/gateway keys below.
}

double AggregateGoodsFlow::construction_import_headroom(
    std::uint64_t goods_tick, const RoadNetwork& network) const noexcept {
    if (!construction_supply_valid_ || !config_.enabled || !metrics_.updated ||
        goods_tick != construction_supply_tick_ || metrics_.tick != goods_tick ||
        network.revision() != construction_network_revision_ ||
        network.cost_capacity_revision() != construction_cost_revision_) return 0.0;
    return construction_import_headroom_;
}

bool AggregateGoodsFlow::construction_gateway_reachable(
    std::uint64_t goods_tick, std::uint32_t chunk_index,
    const RoadNetwork& network, const ChunkAccessMapping& mapping) const noexcept {
    return construction_import_headroom(goods_tick, network) > config_.shipment_minimum &&
        chunk_index < construction_reachable_chunks_.size() &&
        chunk_index < mapping.access_nodes.size() &&
        mapping.access_nodes[chunk_index] == construction_access_nodes_[chunk_index] &&
        construction_reachable_chunks_[chunk_index];
}

std::span<const std::uint8_t> AggregateGoodsFlow::construction_reachable_frontages(
    std::uint64_t goods_tick, const RoadNetwork& network) const noexcept {
    if (!physical_access_enabled_ ||
        construction_import_headroom(goods_tick, network) <= config_.shipment_minimum) return {};
    return construction_reachable_frontages_;
}

bool AggregateGoodsFlow::add_gateway(GoodsGateway gateway) {
    invalidate_construction_supply();
    if (gateway.id == 0 || gateway.chunk_index >= chunks_.size() ||
        std::any_of(gateways_.begin(), gateways_.end(), [&](const auto& existing) { return existing.id == gateway.id; })) return false;
    gateway.import_capacity = nonnegative(gateway.import_capacity);
    gateway.export_capacity = nonnegative(gateway.export_capacity);
    gateway.external_import_demand = nonnegative(gateway.external_import_demand);
    gateway.external_export_demand = nonnegative(gateway.external_export_demand);
    gateway.import_cost = std::max(0.0, std::isfinite(gateway.import_cost) ? gateway.import_cost : 1.0);
    gateway.export_cost = std::max(0.0, std::isfinite(gateway.export_cost) ? gateway.export_cost : 1.0);
    gateways_.push_back(gateway);
    std::sort(gateways_.begin(), gateways_.end(), [](const auto& left, const auto& right) { return left.id < right.id; });
    return true;
}

bool AggregateGoodsFlow::set_gateway_enabled(std::uint64_t id, bool enabled) noexcept {
    invalidate_construction_supply();
    for (auto& gateway : gateways_) if (gateway.id == id) { gateway.enabled = enabled; return true; }
    return false;
}

bool AggregateGoodsFlow::set_gateway_chunk(std::uint64_t id, std::uint32_t chunk_index) noexcept {
    invalidate_construction_supply();
    if (chunk_index >= chunks_.size()) return false;
    for (auto& gateway : gateways_) if (gateway.id == id) {
        gateway.chunk_index = chunk_index;
        return true;
    }
    return false;
}

bool AggregateGoodsFlow::set_gateway_capacity(std::uint64_t id, double import_capacity, double export_capacity) noexcept {
    invalidate_construction_supply();
    if (!std::isfinite(import_capacity) || !std::isfinite(export_capacity) || import_capacity < 0.0 || export_capacity < 0.0) return false;
    for (auto& gateway : gateways_) {
        if (gateway.id != id) continue;
        gateway.import_capacity = import_capacity;
        gateway.export_capacity = export_capacity;
        return true;
    }
    return false;
}

void AggregateGoodsFlow::set_physical_access(std::vector<PhysicalGoodsGateway> gateways,
    std::vector<PhysicalGoodsDemand> demand) {
    physical_access_enabled_ = true;
    physical_gateways_ = std::move(gateways);
    physical_demand_ = std::move(demand);
    physical_routes_.clear();
    physical_routes_valid_ = false;
    construction_reachability_cached_ = false;
    invalidate_construction_supply();
}

bool AggregateGoodsFlow::set_physical_weights(std::span<const PhysicalGoodsWeight> weights) noexcept {
    if (!physical_access_enabled_ || weights.size() != physical_demand_.size()) return false;
    for (std::size_t i = 0; i < weights.size(); ++i) {
        physical_demand_[i].weight = nonnegative(weights[i].imports);
        physical_demand_[i].export_weight = nonnegative(weights[i].exports);
    }
    return true;
}

void AggregateGoodsFlow::clear_physical_access() noexcept {
    physical_access_enabled_ = false;
    physical_gateways_.clear();
    physical_demand_.clear();
    physical_routes_.clear();
    physical_routes_valid_ = false;
    construction_reachability_cached_ = false;
    invalidate_construction_supply();
}

GoodsFlowMetrics AggregateGoodsFlow::tick(
    std::uint64_t tick_value,
    const world::ChunkWorld& world,
    const economy::AggregateEconomy& economy,
    land_use::GeneralizedLandUseSystem& land_use,
    AggregateTransportDemand& transport,
    RoadNetwork& network,
    const ChunkAccessMapping& mapping) {
    tick_profile_ms_ = {};
    invalidate_construction_supply();
    const auto previous_metrics = metrics_;
    metrics_ = {};
    metrics_.tick = tick_value;
    if (!config_.enabled || tick_value % config_.update_period != 0U || chunks_.size() != world.chunks().size() ||
        economy.chunk_count() != chunks_.size() || land_use.chunks().size() != chunks_.size() ||
        mapping.access_nodes.size() != chunks_.size()) {
        metrics_ = previous_metrics;
        metrics_.tick = tick_value;
        metrics_.updated = false;
        return metrics_;
    }
    const auto production_start = std::chrono::steady_clock::now();
    auto phase_start = production_start;
    const auto finish_phase = [&](std::size_t phase) {
        const auto now = std::chrono::steady_clock::now();
        tick_profile_ms_[phase] = std::chrono::duration<double, std::milli>(now - phase_start).count();
        phase_start = now;
    };
    std::vector<double> available(chunks_.size(), 0.0);
    std::vector<double> residual_demand(chunks_.size(), 0.0);
    std::vector<double> local_supply(chunks_.size(), 0.0);
    std::vector<double> internal_received(chunks_.size(), 0.0);
    std::vector<double> internal_shipped(chunks_.size(), 0.0);
    std::vector<double> flow_cost(chunks_.size(), 0.0);
    std::vector<double> gateway_access(chunks_.size(), 0.0);
    std::vector<double> gateway_imported(gateways_.size(), 0.0);
    std::vector<double> gateway_exported(gateways_.size(), 0.0);
    std::vector<double> previous_inventory(chunks_.size(), 0.0);
    if (freight_cache_network_revision_ != network.revision() ||
        freight_cache_cost_capacity_revision_ != network.cost_capacity_revision()) {
        freight_distance_cache_.clear();
        construction_reachability_cached_ = false;
        freight_cache_network_revision_ = network.revision();
        freight_cache_cost_capacity_revision_ = network.cost_capacity_revision();
    }
    // ChunkWorld already owns the exact coordinate index. Rebuilding another
    // node-based map on every goods tick duplicated both work and memory.
    std::uint64_t freight_route_searches = 0;
    const auto congestion_multiplier = 1.0 + std::clamp(
        transport.metrics().average_free_flow_cost > 0.0 ? transport.metrics().congestion_delay / transport.metrics().average_free_flow_cost : 0.0,
        0.0, 4.0);
    const auto route_cost = [&](std::size_t origin, std::size_t destination) {
        if (origin >= mapping.access_nodes.size() || destination >= mapping.access_nodes.size()) return std::numeric_limits<double>::infinity();
        const auto origin_node = mapping.access_nodes[origin];
        const auto destination_node = mapping.access_nodes[destination];
        auto [tree, inserted] = freight_distance_cache_.try_emplace(origin_node);
        if (inserted) {
            tree->second = shortest_freight_tree(network, origin_node, false).distance;
            ++freight_route_searches;
        }
        const auto& distance = tree->second;
        return destination_node < distance.size() && std::isfinite(distance[destination_node]) ?
            distance[destination_node] * congestion_multiplier : std::numeric_limits<double>::infinity();
    };
    if (physical_access_enabled_ && (!physical_routes_valid_ ||
            physical_network_revision_ != network.revision() ||
            physical_cost_revision_ != network.cost_capacity_revision())) {
        constexpr double infinity = std::numeric_limits<double>::infinity();
        std::unordered_map<RoadSegmentId, std::vector<RoadEdgeId>> segments;
        std::vector<std::vector<RoadEdgeId>> incoming(network.nodes().size());
        for (RoadEdgeId id = 0; id < network.edges().size(); ++id) {
            const auto& edge = network.edges()[id];
            segments[edge.source_segment_id].push_back(id);
            if (edge.to < incoming.size()) incoming[edge.to].push_back(id);
        }
        physical_routes_.clear();
        physical_routes_.reserve(physical_gateways_.size());
        for (const auto& gateway : physical_gateways_) {
            PhysicalRoute route;
            route.id = gateway.id;
            route.inbound.assign(physical_demand_.size(), infinity);
            route.outbound.assign(physical_demand_.size(), infinity);
            const auto gate_edges = segments.find(gateway.segment);
            if (gateway.segment && std::isfinite(gateway.fraction) && gate_edges != segments.end() && !gate_edges->second.empty()) {
                std::vector<std::pair<RoadNodeId, double>> outbound_seeds, inbound_seeds;
                const auto forward = network.edges()[gate_edges->second.front()].from;
                for (const auto id : gate_edges->second) {
                    const auto& edge = network.edges()[id];
                    if (!edge.enabled || edge.capacity <= 0.0 || !std::isfinite(edge.free_flow_cost) || edge.free_flow_cost < 0.0) continue;
                    route.connected = true;
                    const double f = edge.from == forward ? std::clamp(gateway.fraction,0.0,1.0) : 1.0-std::clamp(gateway.fraction,0.0,1.0);
                    outbound_seeds.emplace_back(edge.to, (1.0-f)*edge.free_flow_cost);
                    inbound_seeds.emplace_back(edge.from, f*edge.free_flow_cost);
                    // At an exact junction, other connected roads are reachable
                    // without first traversing the endpoint's own segment.
                    if (f <= 1e-9) outbound_seeds.emplace_back(edge.from,0.0);
                    if (f >= 1.0-1e-9) inbound_seeds.emplace_back(edge.to,0.0);
                }
                const auto from_gate = physical_freight_tree(network,incoming,outbound_seeds,false);
                const auto to_gate = physical_freight_tree(network,incoming,inbound_seeds,true);
                for (std::size_t i = 0; i < physical_demand_.size(); ++i) {
                    const auto& demand = physical_demand_[i];
                    const auto found = segments.find(demand.segment);
                    if (!std::isfinite(demand.fraction) || found == segments.end() || found->second.empty()) continue;
                    const auto demand_forward = network.edges()[found->second.front()].from;
                    for (const auto id : found->second) {
                        const auto& edge = network.edges()[id];
                        if (!edge.enabled || edge.capacity <= 0.0 || !std::isfinite(edge.free_flow_cost) || edge.free_flow_cost < 0.0) continue;
                        const double f = edge.from == demand_forward ? std::clamp(demand.fraction,0.0,1.0) : 1.0-std::clamp(demand.fraction,0.0,1.0);
                        if (edge.from < from_gate.size()) route.inbound[i] = std::min(route.inbound[i],from_gate[edge.from]+f*edge.free_flow_cost);
                        if (edge.to < to_gate.size()) route.outbound[i] = std::min(route.outbound[i],to_gate[edge.to]+(1.0-f)*edge.free_flow_cost);
                        if (demand.segment == gateway.segment) {
                            const double g = edge.from == demand_forward ? std::clamp(gateway.fraction,0.0,1.0) : 1.0-std::clamp(gateway.fraction,0.0,1.0);
                            if (f >= g) route.inbound[i] = std::min(route.inbound[i],(f-g)*edge.free_flow_cost);
                            if (g >= f) route.outbound[i] = std::min(route.outbound[i],(g-f)*edge.free_flow_cost);
                        }
                    }
                }
            }
            physical_routes_.push_back(std::move(route));
        }
        physical_network_revision_ = network.revision();
        physical_cost_revision_ = network.cost_capacity_revision();
        physical_routes_valid_ = true;
        construction_reachability_cached_ = false;
    }
    const auto physical_route = [&](std::uint64_t id) -> const PhysicalRoute* {
        const auto found = std::find_if(physical_routes_.begin(),physical_routes_.end(),
            [&](const auto& route) { return route.id == id; });
        return found == physical_routes_.end() ? nullptr : &*found;
    };
    const auto external = economy.external_economy();
    for (std::size_t index = 0; index < chunks_.size(); ++index) {
        auto& state = chunks_[index];
        const auto& property = land_use.chunks()[index].industrial;
        const auto& commercial = land_use.chunks()[index].commercial;
        const auto& manufacturing = economy.chunk_at(index).sectors[static_cast<std::size_t>(economy::Sector::Manufacturing)];
        const auto infrastructure = clamp01(economy.chunk_at(index).infrastructure_condition, 1.0);
        state.goods_production_potential = nonnegative(property.realized_employment) *
            std::max(0.0, manufacturing.effective_productivity) * config_.production_per_industrial_job * (0.80 + 0.20 * infrastructure);
        state.goods_production = state.goods_production_potential * (0.55 + 0.45 * clamp01(state.industrial_logistics_accessibility, 1.0)) *
            std::clamp(0.75 + 0.25 * external.goods_supply_index, 0.0, 2.0);
        state.household_goods_demand = static_cast<double>(world.chunks()[index].aggregate().population) * config_.household_demand_per_person * external.consumer_demand_index;
        state.commercial_goods_demand = (nonnegative(commercial.realized_employment) * config_.commercial_demand_per_job +
            nonnegative(commercial.occupied_space) * config_.commercial_demand_per_space) * external.consumer_demand_index;
        state.goods_demand = state.household_goods_demand + state.commercial_goods_demand;
        state.goods_supplied = state.goods_unmet_demand = state.goods_surplus = 0.0;
        state.imported_goods = state.exported_goods = 0.0;
        state.freight_generated = state.freight_received = 0.0;
        state.freight_transport_cost = 0.0;
        state.inventory_loss = 0.0;
        state.categories = {};
        state.industrial_constraint = state.commercial_constraint = state.gateway_constraint = GoodsConstraint::None;
        previous_inventory[index] = std::clamp(nonnegative(state.inventory), 0.0, config_.inventory_capacity_per_chunk);
        available[index] = state.goods_production + previous_inventory[index];
        residual_demand[index] = state.goods_demand;
        metrics_.total_potential_production += state.goods_production_potential;
        metrics_.total_production += state.goods_production;
        metrics_.total_demand += state.goods_demand;
    }
    metrics_.production_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - production_start).count();
    finish_phase(0);

    const auto allocation_start = std::chrono::steady_clock::now();
    for (std::size_t index = 0; index < chunks_.size(); ++index) {
        const auto amount = std::min(available[index], residual_demand[index]);
        local_supply[index] = amount;
        available[index] -= amount;
        residual_demand[index] -= amount;
        chunks_[index].goods_supplied += amount;
    }
    std::vector<std::size_t> destinations(chunks_.size());
    std::iota(destinations.begin(), destinations.end(), 0U);
    std::sort(destinations.begin(), destinations.end(), [&](std::size_t left, std::size_t right) {
        if (residual_demand[left] != residual_demand[right]) return residual_demand[left] > residual_demand[right];
        return left < right;
    });
    std::vector<std::size_t> top_suppliers(chunks_.size());
    std::iota(top_suppliers.begin(), top_suppliers.end(), 0U);
    const auto supplier_count = std::min<std::size_t>(top_suppliers.size(), config_.top_k_suppliers);
    std::partial_sort(top_suppliers.begin(), top_suppliers.begin() + supplier_count, top_suppliers.end(), [&](std::size_t left, std::size_t right) {
        if (available[left] != available[right]) return available[left] > available[right];
        return left < right;
    });
    top_suppliers.resize(supplier_count);
    std::vector<std::size_t> active_top_suppliers;
    active_top_suppliers.reserve(top_suppliers.size());
    for (const auto supplier : top_suppliers)
        if (available[supplier] > config_.shipment_minimum) active_top_suppliers.push_back(supplier);
    last_freight_od_.clear();
    {
    // One bounded scratch pair of arrays per tick, rather than allocations
    // for every destination. No retained city-sized workspace or worker copy.
    std::vector<std::size_t> candidates;
    std::vector<std::pair<double, std::size_t>> ranked_candidates;
    std::vector<std::uint32_t> candidate_stamp(chunks_.size(), 0U);
    std::uint32_t stamp = 0U;
    std::vector<const std::vector<double>*> supplier_trees(chunks_.size(), nullptr);
    const auto cached_tree = [&](std::size_t origin) -> const std::vector<double>* {
        if (origin >= mapping.access_nodes.size()) return nullptr;
        auto*& slot = supplier_trees[origin];
        if (slot != nullptr) return slot;
        const auto origin_node = mapping.access_nodes[origin];
        auto [tree, inserted] = freight_distance_cache_.try_emplace(origin_node);
        if (inserted) {
            tree->second = shortest_freight_tree(network, origin_node, false).distance;
            ++freight_route_searches;
        }
        slot = &tree->second;
        return slot;
    };
    const auto radius = static_cast<std::int64_t>(config_.candidate_radius);
    for (const auto destination : destinations) {
        if (residual_demand[destination] <= config_.shipment_minimum) continue;
        if (destination >= mapping.access_nodes.size()) continue;
        const auto destination_node = mapping.access_nodes[destination];
        candidates.clear();
        ++stamp;
        const auto center = world.chunks()[destination].coord();
        for (std::int64_t dx = -radius; dx <= radius; ++dx) for (std::int64_t dy = -radius; dy <= radius; ++dy) {
            const auto x = static_cast<std::int64_t>(center.x) + dx;
            const auto y = static_cast<std::int64_t>(center.y) + dy;
            if (x < std::numeric_limits<std::int32_t>::min() || x > std::numeric_limits<std::int32_t>::max() ||
                y < std::numeric_limits<std::int32_t>::min() || y > std::numeric_limits<std::int32_t>::max()) continue;
            const auto* found = world.find({static_cast<std::int32_t>(x), static_cast<std::int32_t>(y)});
            if (found != nullptr) {
                const auto index = static_cast<std::size_t>(found - world.chunks().data());
                if (index != destination && available[index] > config_.shipment_minimum &&
                    candidate_stamp[index] != stamp) {
                    candidate_stamp[index] = stamp;
                    candidates.push_back(index);
                }
            }
        }
        for (const auto supplier : active_top_suppliers) {
            if (available[supplier] <= config_.shipment_minimum || supplier == destination ||
                candidate_stamp[supplier] == stamp) continue;
            candidate_stamp[supplier] = stamp;
            candidates.push_back(supplier);
        }
        ranked_candidates.clear();
        ranked_candidates.reserve(candidates.size());
        for (const auto supplier : candidates) {
            ++metrics_.freight_candidate_pairs_evaluated;
            const auto* tree = cached_tree(supplier);
            const auto cost = (tree != nullptr && destination_node < tree->size() &&
                std::isfinite((*tree)[destination_node])) ?
                (*tree)[destination_node] * congestion_multiplier : std::numeric_limits<double>::infinity();
            if (std::isfinite(cost)) ranked_candidates.emplace_back(cost, supplier);
        }
        std::sort(ranked_candidates.begin(), ranked_candidates.end(), [](const auto& left, const auto& right) {
            if (left.first != right.first) return left.first < right.first;
            return left.second < right.second;
        });
        for (const auto [cost, supplier] : ranked_candidates) {
            if (residual_demand[destination] <= config_.shipment_minimum) break;
            const auto amount = std::min(available[supplier], residual_demand[destination]);
            if (amount <= config_.shipment_minimum) continue;
            last_freight_od_.push_back({static_cast<ChunkIndex>(supplier), static_cast<ChunkIndex>(destination), economy::Sector::Manufacturing, amount, cost});
            available[supplier] -= amount;
            residual_demand[destination] -= amount;
            internal_shipped[supplier] += amount;
            internal_received[destination] += amount;
            flow_cost[destination] += amount * cost;
            chunks_[supplier].freight_generated += amount;
            chunks_[destination].freight_received += amount;
            const auto regional = manhattan(world.chunks()[supplier], world.chunks()[destination]) <= config_.region_radius;
            if (regional) metrics_.intra_region_freight += amount;
            else metrics_.inter_region_freight += amount;
            metrics_.internal_freight += amount;
        }
    }
    }
    // The starter external contract becomes usable at the first active road.
    finish_phase(1);
    // A lone routing node is not a road and cannot carry imports or migrants.
    std::vector<bool> road_nodes(network.nodes().size(), false);
    for (const auto& edge : network.edges()) if (edge.enabled &&
        edge.from < road_nodes.size() && edge.to < road_nodes.size()) {
        road_nodes[edge.from] = true;
        road_nodes[edge.to] = true;
    }
    const auto gateway_connected = [&](const GoodsGateway& gateway) {
        if (physical_access_enabled_) {
            const auto* route = physical_route(gateway.id);
            return gateway.enabled && route && route->connected;
        }
        return gateway.enabled && gateway.chunk_index < chunks_.size() && gateway.chunk_index < mapping.access_nodes.size() &&
            mapping.access_nodes[gateway.chunk_index] < road_nodes.size() &&
            road_nodes[mapping.access_nodes[gateway.chunk_index]];
    };
    if (!physical_access_enabled_) {
    for (const auto& gateway : gateways_) {
        if (gateway_connected(gateway)) {
            ++metrics_.connected_gateways;
            for (std::size_t index = 0; index < chunks_.size(); ++index) {
                const auto network_cost = route_cost(gateway.chunk_index, index);
                if (!std::isfinite(network_cost)) continue;
                const auto cost = network_cost + gateway.import_cost + config_.external_import_penalty;
                gateway_access[index] = std::max(gateway_access[index], 1.0 / (1.0 + cost));
            }
        }
    }
    for (std::size_t gateway_index = 0; gateway_index < gateways_.size(); ++gateway_index) {
        auto& gateway = gateways_[gateway_index];
        const bool connected = gateway_connected(gateway);
        double import_remaining = connected ? gateway.import_capacity * external.import_capacity : 0.0;
        double external_demand_remaining = gateway.external_import_demand > 0.0 ? gateway.external_import_demand * external.import_capacity : import_remaining;
        for (std::size_t destination = 0; destination < chunks_.size() && import_remaining > config_.shipment_minimum; ++destination) {
            if (residual_demand[destination] <= config_.shipment_minimum) continue;
            const auto amount = std::min({residual_demand[destination], import_remaining, external_demand_remaining});
            if (amount <= config_.shipment_minimum) continue;
            const auto network_cost = route_cost(gateway.chunk_index, destination);
            if (!std::isfinite(network_cost)) continue;
            const auto cost = network_cost + gateway.import_cost + config_.external_import_penalty;
            if (gateway.chunk_index != destination) last_freight_od_.push_back({static_cast<ChunkIndex>(gateway.chunk_index), static_cast<ChunkIndex>(destination), economy::Sector::Manufacturing, amount, cost});
            residual_demand[destination] -= amount;
            import_remaining -= amount;
            external_demand_remaining -= amount;
            gateway_imported[gateway_index] += amount;
            chunks_[destination].imported_goods += amount;
            chunks_[destination].freight_received += amount;
            flow_cost[destination] += amount * cost;
            metrics_.imports += amount;
        }
    }
    for (std::size_t gateway_index = 0; gateway_index < gateways_.size(); ++gateway_index) {
        auto& gateway = gateways_[gateway_index];
        const bool connected = gateway_connected(gateway);
        double export_remaining = connected ? gateway.export_capacity * external.export_capacity : 0.0;
        double external_demand_remaining = gateway.external_export_demand * config_.external_demand_scale * external.export_capacity;
        for (std::size_t origin = 0; origin < chunks_.size() && export_remaining > config_.shipment_minimum; ++origin) {
            if (available[origin] <= config_.shipment_minimum) continue;
            const auto amount = std::min({available[origin], export_remaining, external_demand_remaining});
            if (amount <= config_.shipment_minimum) continue;
            const auto network_cost = route_cost(origin, gateway.chunk_index);
            if (!std::isfinite(network_cost)) continue;
            const auto cost = network_cost + gateway.export_cost + config_.external_export_penalty;
            if (origin != gateway.chunk_index) last_freight_od_.push_back({static_cast<ChunkIndex>(origin), static_cast<ChunkIndex>(gateway.chunk_index), economy::Sector::Manufacturing, amount, cost});
            available[origin] -= amount;
            export_remaining -= amount;
            external_demand_remaining -= amount;
            gateway_exported[gateway_index] += amount;
            chunks_[origin].exported_goods += amount;
            chunks_[origin].freight_generated += amount;
            flow_cost[origin] += amount * cost;
            metrics_.exports += amount;
        }
    }
    } else {
        // Demand in one accounting chunk may sit on several disconnected
        // roads. Split the aggregate over real frontage and allocate only the
        // shares that each gateway can reach. Shares remain decremented across
        // gateways, so multiple entrances cannot import the same demand twice.
        std::vector<double> total_weight(chunks_.size(),0.0), total_export_weight(chunks_.size(),0.0);
        for (const auto& demand : physical_demand_) if (demand.chunk < total_weight.size()) {
            total_weight[demand.chunk] += nonnegative(demand.weight);
            total_export_weight[demand.chunk] += nonnegative(demand.export_weight);
        }
        std::vector<double> remaining(physical_demand_.size()), surplus(physical_demand_.size());
        for (std::size_t i = 0; i < physical_demand_.size(); ++i) {
            const auto& demand = physical_demand_[i];
            if (demand.chunk >= chunks_.size()) continue;
            if (total_weight[demand.chunk] > 0.0)
                remaining[i] = residual_demand[demand.chunk] * nonnegative(demand.weight) / total_weight[demand.chunk];
            if (total_export_weight[demand.chunk] > 0.0)
                surplus[i] = available[demand.chunk] * nonnegative(demand.export_weight) / total_export_weight[demand.chunk];
        }
        for (std::size_t gi = 0; gi < gateways_.size(); ++gi) {
            const auto& gateway = gateways_[gi];
            const auto* route = physical_route(gateway.id);
            if (!gateway_connected(gateway) || !route) continue;
            ++metrics_.connected_gateways;
            double import_remaining = gateway.import_capacity * external.import_capacity;
            double import_demand = gateway.external_import_demand > 0.0 ?
                gateway.external_import_demand * external.import_capacity : import_remaining;
            double export_remaining = gateway.export_capacity * external.export_capacity;
            double export_demand = gateway.external_export_demand * config_.external_demand_scale * external.export_capacity;
            std::vector<double> access(chunks_.size(),0.0);
            for (std::size_t i = 0; i < physical_demand_.size(); ++i) {
                const auto& demand = physical_demand_[i];
                if (demand.chunk >= chunks_.size()) continue;
                if (total_weight[demand.chunk] > 0.0 && demand.weight > 0.0 && std::isfinite(route->inbound[i])) {
                    const double cost = route->inbound[i]*congestion_multiplier + gateway.import_cost + config_.external_import_penalty;
                    access[demand.chunk] += demand.weight / total_weight[demand.chunk] / (1.0 + cost);
                    const double amount = std::min({remaining[i],import_remaining,import_demand});
                    if (amount > config_.shipment_minimum) {
                        if (gateway.chunk_index != demand.chunk) last_freight_od_.push_back({gateway.chunk_index,demand.chunk,economy::Sector::Manufacturing,amount,cost});
                        remaining[i] -= amount; residual_demand[demand.chunk] -= amount;
                        import_remaining -= amount; import_demand -= amount; gateway_imported[gi] += amount;
                        chunks_[demand.chunk].imported_goods += amount; chunks_[demand.chunk].freight_received += amount;
                        flow_cost[demand.chunk] += amount * cost; metrics_.imports += amount;
                    }
                }
                if (total_export_weight[demand.chunk] > 0.0 && demand.export_weight > 0.0 && std::isfinite(route->outbound[i])) {
                    const double amount = std::min({surplus[i],export_remaining,export_demand});
                    if (amount > config_.shipment_minimum) {
                        const double cost = route->outbound[i]*congestion_multiplier + gateway.export_cost + config_.external_export_penalty;
                        if (gateway.chunk_index != demand.chunk) last_freight_od_.push_back({demand.chunk,gateway.chunk_index,economy::Sector::Manufacturing,amount,cost});
                        surplus[i] -= amount; available[demand.chunk] -= amount;
                        export_remaining -= amount; export_demand -= amount; gateway_exported[gi] += amount;
                        chunks_[demand.chunk].exported_goods += amount; chunks_[demand.chunk].freight_generated += amount;
                        flow_cost[demand.chunk] += amount * cost; metrics_.exports += amount;
                    }
                }
            }
            for (std::size_t chunk = 0; chunk < chunks_.size(); ++chunk)
                gateway_access[chunk] = std::max(gateway_access[chunk],access[chunk]);
        }
    }
    metrics_.allocation_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - allocation_start).count();
    finish_phase(2);
    for (std::size_t index = 0; index < chunks_.size(); ++index) {
        auto& state = chunks_[index];
        state.goods_supplied = local_supply[index] + internal_received[index] + state.imported_goods;
        state.goods_unmet_demand = std::max(0.0, state.goods_demand - state.goods_supplied);
        state.goods_surplus = std::max(0.0, available[index]);
        state.local_supply_share = state.goods_demand > 0.0 ? local_supply[index] / state.goods_demand : 1.0;
        state.intra_region_supply_share = (internal_received[index] + local_supply[index]) > 0.0 ?
            (internal_received[index] + local_supply[index]) / std::max(1.0e-9, state.goods_supplied) : 0.0;
        state.commercial_goods_accessibility += config_.accessibility_smoothing *
            (clamp01(state.goods_demand > 0.0 ? state.goods_supplied / state.goods_demand : 1.0) - state.commercial_goods_accessibility);
        const auto market_access = state.goods_production > 0.0 ?
            clamp01((local_supply[index] + internal_shipped[index] + state.exported_goods) / state.goods_production) : 0.5;
        const auto cost_access = flow_cost[index] > 0.0 ? 1.0 / (1.0 + flow_cost[index] / std::max(1.0, state.freight_generated + state.freight_received)) : 1.0;
        const auto raw_industrial = clamp01(0.45 * market_access + 0.35 * gateway_access[index] + 0.20 * cost_access);
        state.industrial_logistics_accessibility += config_.accessibility_smoothing * (raw_industrial - state.industrial_logistics_accessibility);
        state.external_gateway_accessibility += config_.accessibility_smoothing * (gateway_access[index] - state.external_gateway_accessibility);
        state.freight_transport_cost = state.freight_generated + state.freight_received > 0.0 ?
            flow_cost[index] / (state.freight_generated + state.freight_received) : 0.0;
        const auto inventory_before = previous_inventory[index];
        const auto inventory_after = std::min(config_.inventory_capacity_per_chunk, std::max(0.0, available[index]) * config_.inventory_carryover);
        state.inventory_loss = std::max(0.0, available[index] - inventory_after);
        state.inventory = inventory_after;
        metrics_.inventory_conservation_residual += std::abs(
            state.goods_production + inventory_before - local_supply[index] - internal_shipped[index] - state.exported_goods - inventory_after - state.inventory_loss);
        const auto total_demand = std::max(1.0, state.goods_demand);
        auto& consumer = state.categories[static_cast<std::size_t>(GoodsCategory::Consumer)];
        consumer.demand = state.household_goods_demand;
        consumer.supply = std::min(consumer.demand, state.goods_supplied * consumer.demand / total_demand);
        consumer.unmet_demand = std::max(0.0, consumer.demand - consumer.supply);
        auto& input = state.categories[static_cast<std::size_t>(GoodsCategory::IndustrialInput)];
        input.demand = state.goods_production_potential * 0.25;
        input.supply = std::min(input.demand, state.goods_supplied * input.demand / total_demand);
        input.unmet_demand = std::max(0.0, input.demand - input.supply);
        auto& output = state.categories[static_cast<std::size_t>(GoodsCategory::IndustrialOutput)];
        output.supply = state.goods_production * 0.75;
        output.demand = state.commercial_goods_demand * 0.15;
        output.unmet_demand = std::max(0.0, output.demand - std::min(output.demand, state.goods_supplied * 0.15));
        auto& bulk = state.categories[static_cast<std::size_t>(GoodsCategory::Bulk)];
        bulk.supply = state.goods_production * 0.25;
        bulk.demand = state.commercial_goods_demand * 0.10;
        bulk.unmet_demand = std::max(0.0, bulk.demand - std::min(bulk.demand, state.goods_supplied * 0.10));
        for (auto& category : state.categories) {
            const auto supply_base = std::max(1.0, category.supply + category.demand);
            category.surplus = std::max(0.0, category.supply - category.demand);
            category.imported = state.imported_goods * category.demand / total_demand;
            category.exported = state.exported_goods * category.supply / supply_base;
        }
        state.commercial_constraint = state.goods_unmet_demand > config_.shipment_minimum ? GoodsConstraint::GoodsShortage : GoodsConstraint::None;
        state.industrial_constraint = state.industrial_logistics_accessibility < 0.35 ? GoodsConstraint::LogisticsCost :
            state.external_gateway_accessibility < 0.15 && !gateways_.empty() ? GoodsConstraint::DisconnectedGateway :
            state.goods_surplus <= config_.shipment_minimum && state.goods_production > config_.shipment_minimum ? GoodsConstraint::ExternalDemand : GoodsConstraint::None;
        state.gateway_constraint = state.external_gateway_accessibility < 0.15 && !gateways_.empty() ? GoodsConstraint::DisconnectedGateway : GoodsConstraint::None;
        metrics_.average_freight_accessibility += 0.5 * (state.industrial_logistics_accessibility + state.commercial_goods_accessibility);
        metrics_.total_supplied += state.goods_supplied;
        metrics_.total_unmet_demand += state.goods_unmet_demand;
        metrics_.total_surplus += state.goods_surplus;
        metrics_.local_supply_share += state.goods_demand > 0.0 ? local_supply[index] : 0.0;
        metrics_.demand_accounting_residual += std::abs(state.goods_demand - state.goods_supplied - state.goods_unmet_demand);
        metrics_.supply_capacity_residual += std::max(0.0, local_supply[index] + internal_shipped[index] + state.exported_goods + state.inventory -
            state.goods_production - inventory_before);
    }
    const auto total_internal_shipped = std::accumulate(internal_shipped.begin(), internal_shipped.end(), 0.0);
    const auto total_internal_received = std::accumulate(internal_received.begin(), internal_received.end(), 0.0);
    metrics_.internal_flow_conservation_residual = std::abs(total_internal_shipped - total_internal_received);
    metrics_.local_supply_share = metrics_.total_demand > 0.0 ? metrics_.local_supply_share / metrics_.total_demand : 1.0;
    metrics_.average_freight_accessibility = chunks_.empty() ? 1.0 : metrics_.average_freight_accessibility / static_cast<double>(chunks_.size());
    metrics_.average_freight_cost = metrics_.internal_freight + metrics_.imports + metrics_.exports > 0.0 ?
        std::accumulate(chunks_.begin(), chunks_.end(), 0.0, [](double sum, const auto& state) { return sum + state.freight_transport_cost * (state.freight_generated + state.freight_received); }) /
        (metrics_.internal_freight + metrics_.imports + metrics_.exports) : 0.0;
    metrics_.freight_od_pairs = last_freight_od_.size();
    metrics_.freight_route_searches = freight_route_searches;
    metrics_.gateway_count = gateways_.size();
    metrics_.import_capacity_residual = 0.0;
    metrics_.export_capacity_residual = 0.0;
    for (std::size_t gateway_index = 0; gateway_index < gateways_.size(); ++gateway_index) {
        metrics_.import_capacity_residual += std::max(0.0, gateway_imported[gateway_index] - gateways_[gateway_index].import_capacity);
        metrics_.export_capacity_residual += std::max(0.0, gateway_exported[gateway_index] - gateways_[gateway_index].export_capacity);
        metrics_.gateway_inbound_flow += gateway_imported[gateway_index];
        metrics_.gateway_outbound_flow += gateway_exported[gateway_index];
        const auto import_vc = gateways_[gateway_index].import_capacity > 0.0 ? gateway_imported[gateway_index] / gateways_[gateway_index].import_capacity : 0.0;
        const auto export_vc = gateways_[gateway_index].export_capacity > 0.0 ? gateway_exported[gateway_index] / gateways_[gateway_index].export_capacity : 0.0;
        metrics_.max_gateway_vc = std::max({metrics_.max_gateway_vc, import_vc, export_vc});
    }
    const auto assignment_start = std::chrono::steady_clock::now();
    finish_phase(3);
    const auto transport_metrics = transport.tick(tick_value, world, economy, network, mapping, last_freight_od_);
    metrics_.assignment_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - assignment_start).count();
    finish_phase(4);
    if (!network.nodes().empty()) refresh_transport_metrics(transport, network);
    std::vector<land_use::LandUseLogisticsInput> logistics_inputs(chunks_.size());
    for (std::size_t index = 0; index < chunks_.size(); ++index) {
        logistics_inputs[index] = {chunks_[index].industrial_logistics_accessibility, chunks_[index].commercial_goods_accessibility,
            std::clamp(1.0 + chunks_[index].freight_transport_cost / 20.0, 0.25, 4.0), 0.0, 0.0};
    }
    land_use.set_logistics_inputs(logistics_inputs);
    metrics_.stable = (network.nodes().empty() || transport_metrics.stable) &&
        metrics_.internal_flow_conservation_residual < 1.0e-5 && metrics_.inventory_conservation_residual < 1.0e-5 && metrics_.demand_accounting_residual < 1.0e-5 &&
        metrics_.supply_capacity_residual < 1.0e-5 && metrics_.import_capacity_residual < 1.0e-5 && metrics_.export_capacity_residual < 1.0e-5;
    metrics_.updated = true;
    last_update_tick_ = tick_value;
    has_update_tick_ = true;
    finish_phase(5);
    // Consumer shipments already paid for are not construction material.
    if (physical_access_enabled_) {
        // Track individual frontages, including empty lots, while keeping one
        // shared pool. The smallest participating gateway's residual cap is
        // conservative even if every delivery uses that one entrance.
        double shared_capacity = std::numeric_limits<double>::infinity();
        std::vector<bool> reachable_chunks(chunks_.size(),false);
        std::vector<std::uint8_t> reachable_frontages(physical_demand_.size(),0U);
        for (std::size_t i = 0; i < gateways_.size(); ++i) {
            const auto& gateway = gateways_[i];
            const auto* route = physical_route(gateway.id);
            if (!gateway_connected(gateway) || !route) continue;
            const auto cap = nonnegative(gateway.import_capacity * external.import_capacity);
            const auto demand_cap = gateway.external_import_demand > 0.0 ?
                nonnegative(gateway.external_import_demand * external.import_capacity) : cap;
            const auto remaining = std::max(0.0,std::min(cap,demand_cap)-gateway_imported[i]);
            if (remaining <= config_.shipment_minimum) continue;
            bool participates = false;
            for (std::size_t part = 0; part < physical_demand_.size(); ++part) {
                const auto& demand = physical_demand_[part];
                if (demand.chunk >= chunks_.size()) continue;
                if (!std::isfinite(route->inbound[part]) || !std::isfinite(route->outbound[part])) continue;
                reachable_chunks[demand.chunk] = true;
                reachable_frontages[part] = 1U;
                participates = true;
            }
            if (!participates) continue;
            shared_capacity = std::min(shared_capacity,remaining);
        }
        if (std::isfinite(shared_capacity) && shared_capacity > config_.shipment_minimum) {
            construction_reachable_chunks_ = std::move(reachable_chunks);
            construction_reachable_frontages_ = std::move(reachable_frontages);
            construction_import_headroom_ = shared_capacity;
            construction_access_nodes_ = mapping.access_nodes;
            construction_supply_tick_ = tick_value;
            construction_network_revision_ = network.revision();
            construction_cost_revision_ = network.cost_capacity_revision();
            construction_supply_valid_ = true;
        }
    } else {
    // Legacy worlds keep gateway 1's existing construction contract.
    for (std::size_t i = 0; i < gateways_.size(); ++i) {
        const auto& gateway = gateways_[i];
        if (gateway.id != 1U || !gateway_connected(gateway)) continue;
        const auto capacity = nonnegative(gateway.import_capacity * external.import_capacity);
        const auto demand_cap = gateway.external_import_demand > 0.0 ?
            nonnegative(gateway.external_import_demand * external.import_capacity) : capacity;
        construction_import_headroom_ = std::max(0.0, std::min(capacity, demand_cap) - gateway_imported[i]);
        if (construction_import_headroom_ <= config_.shipment_minimum) break;
        const auto gateway_node = mapping.access_nodes[gateway.chunk_index];
        if (!construction_reachability_cached_ ||
            construction_network_revision_ != network.revision() ||
            construction_cost_revision_ != network.cost_capacity_revision() ||
            construction_gateway_node_ != gateway_node ||
            construction_access_nodes_ != mapping.access_nodes) {
        construction_access_nodes_ = mapping.access_nodes;
        construction_reachable_chunks_.assign(chunks_.size(), false);
        // Reverse traversal proves chunk -> gateway connectivity without one
        // new whole-network shortest-path search per parcel/chunk.
        std::vector<std::vector<RoadNodeId>> incoming(network.nodes().size());
        for (const auto& edge : network.edges()) {
            if (edge.enabled && edge.from < incoming.size() && edge.to < incoming.size() &&
                std::isfinite(edge.free_flow_cost) && edge.free_flow_cost >= 0.0) {
                incoming[edge.to].push_back(edge.from);
            }
        }
        std::vector<bool> can_return(incoming.size(), false);
        std::vector<RoadNodeId> pending{gateway_node};
        can_return[gateway_node] = true;
        for (std::size_t next = 0; next < pending.size(); ++next) {
            for (const auto node : incoming[pending[next]]) {
                if (!can_return[node]) { can_return[node] = true; pending.push_back(node); }
            }
        }
        const auto tree = freight_distance_cache_.find(gateway_node);
        if (tree != freight_distance_cache_.end()) {
            for (std::size_t chunk = 0; chunk < chunks_.size(); ++chunk) {
                const auto node = mapping.access_nodes[chunk];
                construction_reachable_chunks_[chunk] = node < can_return.size() && can_return[node] &&
                    node < tree->second.size() && std::isfinite(tree->second[node]);
            }
        }
        construction_gateway_node_ = gateway_node;
        construction_reachability_cached_ = tree != freight_distance_cache_.end();
        }
        construction_supply_tick_ = tick_value;
        construction_network_revision_ = network.revision();
        construction_cost_revision_ = network.cost_capacity_revision();
        construction_supply_valid_ = true;
        break;
    }
    }
    finish_phase(6);
    std::uint64_t hash = 1469598103934665603ULL;
    for (const auto& state : chunks_) for (const auto value : {state.goods_production_potential, state.goods_production, state.goods_demand,
        state.household_goods_demand, state.commercial_goods_demand, state.goods_supplied, state.goods_unmet_demand, state.goods_surplus,
        state.imported_goods, state.exported_goods, state.local_supply_share, state.intra_region_supply_share,
        state.industrial_logistics_accessibility, state.commercial_goods_accessibility, state.external_gateway_accessibility,
        state.freight_transport_cost, state.freight_generated, state.freight_received, state.inventory, state.inventory_loss}) hash = mix(hash, double_bits(value));
    for (const auto& state : chunks_) {
        for (const auto& category : state.categories) for (const auto value : {category.demand, category.supply, category.unmet_demand, category.surplus, category.imported, category.exported}) {
            hash = mix(hash, double_bits(value));
        }
        hash = mix(hash, static_cast<std::uint8_t>(state.industrial_constraint));
        hash = mix(hash, static_cast<std::uint8_t>(state.commercial_constraint));
        hash = mix(hash, static_cast<std::uint8_t>(state.gateway_constraint));
    }
    for (const auto& flow : last_freight_od_) { hash = mix(hash, flow.origin); hash = mix(hash, flow.destination); hash = mix(hash, double_bits(flow.quantity)); hash = mix(hash, double_bits(flow.distance)); }
    for (const auto& gateway : gateways_) { hash = mix(hash, gateway.id); hash = mix(hash, gateway.chunk_index); hash = mix(hash, double_bits(gateway.import_capacity)); hash = mix(hash, double_bits(gateway.export_capacity)); hash = mix(hash, gateway.enabled ? 1U : 0U); }
    metrics_.state_hash = hash;
    finish_phase(7);
    return metrics_;
}

bool AggregateGoodsFlow::validate_invariants() const noexcept {
    if (!std::isfinite(metrics_.demand_accounting_residual) || metrics_.demand_accounting_residual > 1.0e-5 ||
        !std::isfinite(metrics_.supply_capacity_residual) || metrics_.supply_capacity_residual > 1.0e-5 ||
        !std::isfinite(metrics_.internal_flow_conservation_residual) || metrics_.internal_flow_conservation_residual > 1.0e-5) return false;
    for (const auto& state : chunks_) {
        for (const auto value : {state.goods_production_potential, state.goods_production, state.goods_demand, state.household_goods_demand,
            state.commercial_goods_demand, state.goods_supplied, state.goods_unmet_demand, state.goods_surplus, state.imported_goods,
            state.exported_goods, state.local_supply_share, state.intra_region_supply_share, state.industrial_logistics_accessibility,
            state.commercial_goods_accessibility, state.external_gateway_accessibility, state.freight_transport_cost,
            state.freight_generated, state.freight_received, state.inventory, state.inventory_loss}) if (!std::isfinite(value) || value < 0.0) return false;
        for (const auto& category : state.categories) for (const auto value : {category.demand, category.supply, category.unmet_demand, category.surplus, category.imported, category.exported}) {
            if (!std::isfinite(value) || value < 0.0) return false;
        }
        if (state.local_supply_share > 1.0 || state.intra_region_supply_share > 1.0 || state.industrial_logistics_accessibility > 1.0 ||
            state.commercial_goods_accessibility > 1.0 || state.external_gateway_accessibility > 1.0 || state.goods_supplied > state.goods_demand + 1.0e-5 ||
            static_cast<std::uint8_t>(state.industrial_constraint) > static_cast<std::uint8_t>(GoodsConstraint::ExternalDemand) ||
            static_cast<std::uint8_t>(state.commercial_constraint) > static_cast<std::uint8_t>(GoodsConstraint::ExternalDemand) ||
            static_cast<std::uint8_t>(state.gateway_constraint) > static_cast<std::uint8_t>(GoodsConstraint::ExternalDemand)) return false;
    }
    for (const auto& gateway : gateways_) {
        if (gateway.id == 0 || gateway.chunk_index >= chunks_.size() || gateway.import_capacity < 0.0 || gateway.export_capacity < 0.0 ||
            !std::isfinite(gateway.import_capacity) || !std::isfinite(gateway.export_capacity)) return false;
    }
    for (const auto& flow : last_freight_od_) if (flow.origin >= chunks_.size() || flow.destination >= chunks_.size() ||
        !std::isfinite(flow.quantity) || flow.quantity <= 0.0 || !std::isfinite(flow.distance) || flow.distance < 0.0) return false;
    return metrics_.inventory_conservation_residual >= 0.0 && std::isfinite(metrics_.inventory_conservation_residual);
}

void AggregateGoodsFlow::apply_economy_feedback(economy::AggregateEconomy& economy) const {
    std::vector<economy::FirmInput> inputs(economy.firm_inputs().begin(), economy.firm_inputs().end());
    if (inputs.size() != chunks_.size()) inputs.assign(chunks_.size(), {});
    for (std::size_t index = 0; index < inputs.size(); ++index) {
        const auto& state = chunks_[index];
        const auto access = std::clamp(0.55 * state.industrial_logistics_accessibility + 0.45 * state.commercial_goods_accessibility, 0.0, 1.0);
        inputs[index].accessibility = std::clamp(0.65 * inputs[index].accessibility + 0.35 * access, 0.0, 1.0);
        const auto logistics_multiplier = std::clamp(access / std::max(0.25, 1.0 + state.freight_transport_cost / 20.0), 0.0, 1.0);
        for (const auto industry : {economy::FirmIndustry::Logistics,
                economy::FirmIndustry::ResourceExtraction,
                economy::FirmIndustry::HeavyIndustry,
                economy::FirmIndustry::GpuComponents,
                economy::FirmIndustry::GpuManufacturing,
                economy::FirmIndustry::GpuRetail}) {
            const auto i = static_cast<std::size_t>(industry);
            inputs[index].capacity_multiplier[i] = std::clamp(0.70 * inputs[index].capacity_multiplier[i] + 0.30 * logistics_multiplier, 0.0, 4.0);
        }
    }
    economy.set_firm_inputs(inputs);
}

GoodsFlowPersistentState AggregateGoodsFlow::capture_persistent_state() const {
    auto persistent_metrics = metrics_;
    persistent_metrics.production_ms = persistent_metrics.allocation_ms = persistent_metrics.assignment_ms = 0.0;
    return {config_, chunks_, gateways_, last_freight_od_, persistent_metrics, last_update_tick_, has_update_tick_};
}

bool AggregateGoodsFlow::restore_persistent_state(const GoodsFlowPersistentState& state, std::string* error) {
    invalidate_construction_supply();
    construction_reachability_cached_ = false;
    const auto fail = [error](const char* message) { if (error != nullptr) *error = message; return false; };
    config_ = state.config;
    chunks_ = state.chunks;
    gateways_ = state.gateways;
    last_freight_od_ = state.last_freight_od;
    metrics_ = state.metrics;
    last_update_tick_ = state.last_update_tick;
    has_update_tick_ = state.has_update_tick;
    freight_distance_cache_.clear();
    freight_cache_network_revision_ = 0U;
    freight_cache_cost_capacity_revision_ = 0U;
    return validate_invariants() ? true : fail("goods state invariant failure");
}

void AggregateGoodsFlow::refresh_transport_metrics(const AggregateTransportDemand& transport,
    const RoadNetwork& network) {
    metrics_.freight_road_equivalent_flow = transport.metrics().total_freight_road_equivalent_volume;
    metrics_.max_freight_vc_contribution = 0.0;
    for (const auto& edge : network.edges()) {
        if (!edge.enabled || !std::isfinite(edge.capacity) || edge.capacity <= 0.0) continue;
        metrics_.max_freight_vc_contribution = std::max(metrics_.max_freight_vc_contribution,
            bounded_volume_capacity(edge.freight_road_equivalent_flow, edge.capacity));
    }
}

} // namespace metroplex::transport
