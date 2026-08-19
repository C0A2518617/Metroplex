#include "engine/rail/rail_network.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <limits>
#include <queue>
#include <unordered_map>
#include <unordered_set>

namespace metroplex::rail {
namespace {

template <typename T>
T* find_by_id(std::vector<T>& values, std::uint64_t id) noexcept {
    const auto iterator = std::find_if(values.begin(), values.end(), [id](const T& value) { return value.id == id; });
    return iterator == values.end() ? nullptr : &*iterator;
}

template <typename T>
const T* find_by_id(const std::vector<T>& values, std::uint64_t id) noexcept {
    const auto iterator = std::find_if(values.begin(), values.end(), [id](const T& value) { return value.id == id; });
    return iterator == values.end() ? nullptr : &*iterator;
}

std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash;
}

std::uint64_t double_bits(double value) noexcept {
    std::uint64_t bits = 0;
    static_assert(sizeof(bits) == sizeof(value));
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

} // namespace

RailConstructionResult RailNetwork::build_track(const RailTrackPlacementRequest& request,
    const terrain::TerrainHeightfield& terrain, const terrain::WaterGeographySnapshot* water) {
    RailConstructionResult result{};
    const auto start = terrain.sample_height(request.start_x, request.start_z);
    const auto end = terrain.sample_height(request.end_x, request.end_z);
    if (!start || !end || !std::isfinite(request.start_x) || !std::isfinite(request.start_z) ||
        !std::isfinite(request.end_x) || !std::isfinite(request.end_z)) {
        result.status = RailConstructionStatus::InvalidCoordinate;
        return result;
    }
    result.length = std::hypot(request.end_x - request.start_x, request.end_z - request.start_z);
    if (result.length < 0.5) {
        result.status = RailConstructionStatus::InvalidCoordinate;
        return result;
    }
    const auto horizontal_grade = std::abs(end.height - start.height) / result.length;
    result.maximum_grade = horizontal_grade;
    result.applied_mode = request.elevation_mode;
    if (water != nullptr) {
        const auto samples = std::max(2, static_cast<int>(std::ceil(result.length / 2.0)));
        for (int i = 0; i <= samples; ++i) {
            const auto t = static_cast<double>(i) / static_cast<double>(samples);
            if (water->sample(request.start_x + (request.end_x - request.start_x) * t,
                    request.start_z + (request.end_z - request.start_z) * t, terrain.config().sample_spacing)) {
                result.crosses_water = true;
                break;
            }
        }
    }
    if (request.elevation_mode == RailElevationMode::Surface && horizontal_grade > request.max_grade) {
        if (result.crosses_water && request.allow_automatic_bridge) {
            result.applied_mode = RailElevationMode::Bridge;
        } else {
            result.status = RailConstructionStatus::InvalidGrade;
            return result;
        }
    }
    if (result.crosses_water && result.applied_mode == RailElevationMode::Surface) {
        result.status = RailConstructionStatus::InvalidWaterCrossing;
        return result;
    }
    // Endpoints placed on an existing compatible endpoint reuse that node.
    // The UI supplies the magnetic snap position, while this second guard
    // makes programmatic/imported construction just as topologically sound.
    const auto node_at = [&](double x, double z) -> RailNodeId {
        for (const auto& node : nodes_) {
            if (std::hypot(node.x - x, node.z - z) > 0.05) continue;
            bool attached = false;
            bool compatible = false;
            for (const auto& edge : edges_) {
                if (edge.from != node.id && edge.to != node.id) continue;
                attached = true;
                compatible = compatible || edge.elevation_mode == result.applied_mode;
            }
            if (!attached || compatible) return node.id;
        }
        return 0;
    };
    result.from = node_at(request.start_x, request.start_z);
    result.to = node_at(request.end_x, request.end_z);
    if (result.from == 0U) result.from = next_node_id_++;
    if (result.to == 0U) result.to = next_node_id_++;
    result.edge = next_edge_id_++;
    if (find_node(result.from) == nullptr)
        nodes_.push_back({result.from, request.start_x, request.start_z, start.height});
    if (find_node(result.to) == nullptr)
        nodes_.push_back({result.to, request.end_x, request.end_z, end.height});
    edges_.push_back({result.edge, result.from, result.to, result.length, result.maximum_grade,
        result.applied_mode == RailElevationMode::Underground ? 90.0 : 120.0,
        result.applied_mode == RailElevationMode::Bridge ? 18.0 : 24.0,
        result.applied_mode, result.crosses_water, true, 0.0, 0.0});
    const double unit_cost = result.applied_mode == RailElevationMode::Underground ? 180.0 :
        result.applied_mode == RailElevationMode::Elevated ? 140.0 :
        result.applied_mode == RailElevationMode::Bridge ? 125.0 : 85.0;
    result.estimated_cost = result.length * unit_cost;
    result.status = RailConstructionStatus::Valid;
    recompute_connectivity();
    recompute_hash();
    return result;
}

RailStationId RailNetwork::add_station(double x, double z, std::string name,
    const terrain::TerrainHeightfield& terrain, std::uint32_t platforms,
    RailElevationMode elevation_mode) {
    const auto sample = terrain.sample_height(x, z);
    if (!sample) return 0;
    const RailStationId id = next_station_id_++;
    const double station_elevation = elevation_mode == RailElevationMode::Elevated ?
        sample.height + 6.0 : elevation_mode == RailElevationMode::Underground ? sample.height - 6.0 : sample.height;
    stations_.push_back({id, std::move(name), x, z, station_elevation, std::max(1U, platforms),
        static_cast<double>(std::max(1U, platforms)) * 600.0,
        static_cast<double>(std::max(1U, platforms)) * 1200.0, 0.5, RailElevationMode::Surface});
    stations_.back().elevation_mode = elevation_mode;
    recompute_connectivity();
    recompute_hash();
    return id;
}

RailDepotId RailNetwork::add_depot(double x, double z, const terrain::TerrainHeightfield& terrain,
    std::uint32_t trainset_capacity) {
    const auto sample = terrain.sample_height(x, z);
    if (!sample) return 0;
    const RailDepotId id = next_depot_id_++;
    depots_.push_back({id, x, z, sample.height, std::max(1U, trainset_capacity), 0U});
    recompute_connectivity();
    recompute_hash();
    return id;
}

bool RailNetwork::remove_edge(RailEdgeId id) {
    const auto iterator = std::find_if(edges_.begin(), edges_.end(), [id](const RailEdge& edge) { return edge.id == id; });
    if (iterator == edges_.end()) return false;
    edges_.erase(iterator);
    for (auto& service : services_) {
        const auto had_edge = std::find(service.route_edges.begin(), service.route_edges.end(), id) != service.route_edges.end();
        service.route_edges.erase(std::remove(service.route_edges.begin(), service.route_edges.end(), id), service.route_edges.end());
        if (had_edge) service.state = RailOperatingState::Disconnected;
    }
    recompute_connectivity();
    recompute_hash();
    return true;
}

RailServiceId RailNetwork::create_service(std::string name, RailServiceType type,
    std::span<const RailStationId> stops, std::span<const RailEdgeId> route_edges) {
    if (stops.size() < 2U || route_edges.empty()) return 0;
    for (const auto station : stops) if (find_station(station) == nullptr) return 0;
    for (const auto edge : route_edges) if (find_edge(edge) == nullptr) return 0;
    const auto id = next_service_id_++;
    RailService service{};
    service.id = id; service.name = std::move(name); service.type = type;
    service.route_edges.assign(route_edges.begin(), route_edges.end());
    service.stops.assign(stops.begin(), stops.end());
    service.stopping_pattern.assign(stops.size(), true);
    service.color_r = type == RailServiceType::Rapid ? 1.0 : 0.25;
    service.color_g = type == RailServiceType::Local ? 0.75 : 0.45;
    service.color_b = type == RailServiceType::Express ? 0.25 : 1.0;
    services_.push_back(std::move(service));
    recompute_hash();
    return id;
}

std::vector<RailEdgeId> RailNetwork::route_between_stations(RailStationId from_id,
    RailStationId to_id) const {
    const auto* from_station = find_station(from_id);
    const auto* to_station = find_station(to_id);
    if (from_station == nullptr || to_station == nullptr || from_id == to_id) return {};

    using Adjacency = std::pair<RailNodeId, RailEdgeId>;
    std::unordered_map<RailNodeId, std::vector<Adjacency>> graph;
    std::unordered_map<RailEdgeId, double> lengths;
    for (const auto& edge : edges_) {
        if (!edge.enabled || find_node(edge.from) == nullptr || find_node(edge.to) == nullptr) continue;
        graph[edge.from].push_back({edge.to, edge.id});
        graph[edge.to].push_back({edge.from, edge.id});
        lengths.emplace(edge.id, edge.length);
    }
    const auto station_nodes = [&](const RailStation& station) {
        std::vector<RailNodeId> result;
        for (const auto edge_id : station.connected_edges) {
            const auto* edge = find_edge(edge_id);
            if (edge == nullptr || !edge->enabled) continue;
            const auto* from = find_node(edge->from);
            const auto* to = find_node(edge->to);
            if (from != nullptr && std::hypot(from->x - station.x, from->z - station.z) <= 2.5)
                result.push_back(edge->from);
            if (to != nullptr && std::hypot(to->x - station.x, to->z - station.z) <= 2.5)
                result.push_back(edge->to);
        }
        std::sort(result.begin(), result.end());
        result.erase(std::unique(result.begin(), result.end()), result.end());
        return result;
    };
    const auto starts = station_nodes(*from_station);
    const auto targets = station_nodes(*to_station);
    if (starts.empty() || targets.empty()) return {};
    const std::unordered_set<RailNodeId> target_nodes(targets.begin(), targets.end());
    using QueueEntry = std::pair<double, RailNodeId>;
    std::priority_queue<QueueEntry, std::vector<QueueEntry>, std::greater<QueueEntry>> open;
    std::unordered_map<RailNodeId, double> distance;
    struct Previous { RailNodeId node = 0; RailEdgeId edge = 0; };
    std::unordered_map<RailNodeId, Previous> previous;
    for (const auto start : starts) {
        distance.emplace(start, 0.0);
        open.push({0.0, start});
    }
    RailNodeId reached = 0U;
    while (!open.empty()) {
        const auto [cost, node] = open.top();
        open.pop();
        const auto current = distance.find(node);
        if (current == distance.end() || cost != current->second) continue;
        if (target_nodes.contains(node)) { reached = node; break; }
        const auto neighbours = graph.find(node);
        if (neighbours == graph.end()) continue;
        for (const auto [next, edge] : neighbours->second) {
            const auto length = lengths.find(edge);
            if (length == lengths.end()) continue;
            const double candidate = cost + length->second;
            const auto known = distance.find(next);
            if (known != distance.end() && candidate >= known->second) continue;
            distance[next] = candidate;
            previous[next] = {node, edge};
            open.push({candidate, next});
        }
    }
    if (reached == 0U) return {};
    std::vector<RailEdgeId> path;
    while (!starts.empty() && std::find(starts.begin(), starts.end(), reached) == starts.end()) {
        const auto step = previous.find(reached);
        if (step == previous.end()) return {};
        path.push_back(step->second.edge);
        reached = step->second.node;
    }
    std::reverse(path.begin(), path.end());
    return path;
}

bool RailNetwork::set_service_pattern(RailServiceId id, std::span<const bool> stopping_pattern) {
    auto* service = find_service(id);
    if (service == nullptr || stopping_pattern.size() != service->stops.size()) return false;
    if (std::count(stopping_pattern.begin(), stopping_pattern.end(), true) < 2) return false;
    service->stopping_pattern.assign(stopping_pattern.begin(), stopping_pattern.end());
    recompute_hash();
    return true;
}

bool RailNetwork::set_service_pattern(RailServiceId id, std::span<const std::uint8_t> stopping_pattern) {
    auto* service = find_service(id);
    if (service == nullptr || stopping_pattern.size() != service->stops.size()) return false;
    service->stopping_pattern.assign(stopping_pattern.size(), false);
    for (std::size_t index = 0; index < stopping_pattern.size(); ++index) service->stopping_pattern[index] = stopping_pattern[index] != 0U;
    if (std::count(service->stopping_pattern.begin(), service->stopping_pattern.end(), true) < 2) return false;
    recompute_hash();
    return true;
}

bool RailNetwork::assign_depot(RailServiceId id, RailDepotId depot) {
    auto* service = find_service(id);
    auto* target = find_depot(depot);
    if (service == nullptr || target == nullptr || !target->enabled) return false;
    service->depot_id = depot;
    if (service->state == RailOperatingState::DepotUnavailable) service->state = RailOperatingState::Suspended;
    recompute_hash();
    return true;
}

bool RailNetwork::assign_trainsets(RailServiceId id, std::uint32_t trainsets) {
    auto* service = find_service(id);
    if (service == nullptr) return false;
    if (service->depot_id == 0) return false;
    auto* depot = find_depot(service->depot_id);
    if (depot == nullptr) return false;
    std::uint32_t other = 0;
    for (const auto& candidate : services_) if (candidate.depot_id == depot->id && candidate.id != id) other += candidate.assigned_trainsets;
    if (trainsets > depot->trainset_capacity || other > depot->trainset_capacity - trainsets) return false;
    service->assigned_trainsets = trainsets;
    recompute_hash();
    return true;
}

bool RailNetwork::set_service_state(RailServiceId id, RailOperatingState state) {
    auto* service = find_service(id);
    if (service == nullptr) return false;
    if (state == RailOperatingState::Active && (service->depot_id == 0 || service->assigned_trainsets == 0)) return false;
    service->state = state;
    recompute_hash();
    return true;
}

void RailNetwork::tick(std::uint64_t tick) {
    const auto start = std::chrono::steady_clock::now();
    metrics_ = {};
    metrics_.tick = tick;
    double total_wait = 0.0, total_travel = 0.0, total_load = 0.0, active_frequency = 0.0;
    std::size_t active_count = 0;
    for (auto& edge : edges_) edge.service_usage = 0.0;
    for (auto& station : stations_) { station.usage = 0.0; station.waiting_passengers *= 0.98; }
    for (auto& service : services_) {
        if (service.state != RailOperatingState::Active) continue;
        const auto* depot = find_depot(service.depot_id);
        const bool connected = depot != nullptr && depot->enabled && !service.route_edges.empty() &&
            std::all_of(service.route_edges.begin(), service.route_edges.end(), [this](RailEdgeId id) {
                const auto* edge = find_edge(id); return edge != nullptr && edge->enabled;
            });
        if (!connected) { service.state = depot == nullptr || !depot->enabled ? RailOperatingState::DepotUnavailable : RailOperatingState::Disconnected; continue; }
        double distance = 0.0;
        double capacity = std::numeric_limits<double>::max();
        for (const auto edge_id : service.route_edges) {
            auto* edge = find_edge(edge_id);
            distance += edge->length;
            capacity = std::min(capacity, edge->capacity_paths_per_hour);
            edge->service_usage += 1.0;
        }
        const double speed_factor = service.type == RailServiceType::Rapid ? 1.15 : service.type == RailServiceType::Express ? 1.30 : 1.0;
        service.cycle_time_minutes = std::max(4.0, distance / (std::max(30.0, 80.0 * speed_factor)) * 60.0 +
            static_cast<double>(std::count(service.stopping_pattern.begin(), service.stopping_pattern.end(), true)) * 1.5 + 6.0);
        service.frequency_per_hour = service.assigned_trainsets > 0U ? std::min(60.0 / service.cycle_time_minutes * service.assigned_trainsets, capacity) : 0.0;
        service.headway_minutes = service.frequency_per_hour > 0.0 ? 60.0 / service.frequency_per_hour : 0.0;
        service.capacity_per_hour = service.frequency_per_hour * 240.0;
        service.ridership_per_hour = service.capacity_per_hour * std::clamp(0.35 + service.frequency_per_hour * 0.02, 0.0, 1.15);
        service.waiting_time_minutes = service.frequency_per_hour > 0.0 ? service.headway_minutes * 0.5 : 60.0;
        service.load_factor = service.capacity_per_hour > 0.0 ? service.ridership_per_hour / service.capacity_per_hour : 0.0;
        service.operating_cost_per_hour = service.assigned_trainsets * 120.0 + service.frequency_per_hour * 35.0;
        for (const auto station_id : service.stops) if (auto* station = find_station(station_id)) station->usage += service.ridership_per_hour / static_cast<double>(service.stops.size());
        metrics_.passenger_trips += static_cast<std::uint64_t>(std::max(0.0, service.ridership_per_hour));
        total_wait += service.waiting_time_minutes; total_travel += service.cycle_time_minutes * 0.5; total_load += service.load_factor;
        active_frequency += service.frequency_per_hour; ++active_count;
        if (service.load_factor > 1.0) ++metrics_.overloaded_services;
    }
    for (auto& edge : edges_) {
        edge.volume_capacity_ratio = edge.capacity_paths_per_hour > 0.0 ? edge.service_usage / edge.capacity_paths_per_hour : 0.0;
        if (edge.volume_capacity_ratio > 1.0) ++metrics_.congested_edges;
    }
    for (const auto& station : stations_) if (station.usage > station.passenger_capacity) ++metrics_.overloaded_stations;
    metrics_.mean_headway_minutes = active_count > 0U ? 60.0 * static_cast<double>(active_count) / std::max(0.01, active_frequency) : 0.0;
    metrics_.mean_waiting_time_minutes = active_count > 0U ? total_wait / static_cast<double>(active_count) : 0.0;
    metrics_.mean_travel_time_minutes = active_count > 0U ? total_travel / static_cast<double>(active_count) : 0.0;
    metrics_.mean_load_factor = active_count > 0U ? total_load / static_cast<double>(active_count) : 0.0;
    metrics_.rail_mode_share = std::clamp(active_frequency * 0.018, 0.0, 0.65);
    metrics_.road_relief = metrics_.rail_mode_share * 0.18;
    metrics_.accessibility = std::clamp(0.12 + metrics_.rail_mode_share * 1.25, 0.0, 1.0);
    metrics_.evaluated_station_candidates = static_cast<std::uint64_t>(std::min<std::size_t>(stations_.size(), 64U));
    metrics_.transfer_candidates = static_cast<std::uint64_t>(std::min<std::size_t>(services_.size() * services_.size(), 256U));
    metrics_.operations_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    recompute_hash();
}

bool RailNetwork::validate_invariants() const noexcept {
    for (const auto& edge : edges_) if (edge.id == 0 || find_by_id(nodes_, edge.from) == nullptr || find_by_id(nodes_, edge.to) == nullptr ||
        edge.length <= 0.0 || edge.maximum_grade < 0.0 || !std::isfinite(edge.length)) return false;
    for (const auto& service : services_) {
        if (service.id == 0 || service.stops.size() < 2U || service.stopping_pattern.size() != service.stops.size() ||
            std::count(service.stopping_pattern.begin(), service.stopping_pattern.end(), true) < 2) return false;
        for (const auto id : service.route_edges) if (find_by_id(edges_, id) == nullptr) return false;
        for (const auto id : service.stops) if (find_by_id(stations_, id) == nullptr) return false;
        if (service.depot_id != 0 && find_by_id(depots_, service.depot_id) == nullptr) return false;
    }
    for (const auto& depot : depots_) if (depot.assigned_trainsets > depot.trainset_capacity) return false;
    return true;
}

RailPersistentState RailNetwork::capture_persistent_state() const {
    return {nodes_, edges_, stations_, depots_, services_, metrics_, next_node_id_, next_edge_id_, next_station_id_, next_depot_id_, next_service_id_};
}

bool RailNetwork::restore_persistent_state(const RailPersistentState& state, std::string* error) {
    if (state.next_node_id == 0 || state.next_edge_id == 0 || state.next_station_id == 0 || state.next_depot_id == 0 || state.next_service_id == 0) {
        if (error != nullptr) *error = "rail id counter is zero"; return false;
    }
    const auto previous = capture_persistent_state();
    nodes_ = state.nodes; edges_ = state.edges; stations_ = state.stations; depots_ = state.depots; services_ = state.services; metrics_ = state.metrics;
    next_node_id_ = state.next_node_id; next_edge_id_ = state.next_edge_id; next_station_id_ = state.next_station_id; next_depot_id_ = state.next_depot_id; next_service_id_ = state.next_service_id;
    if (!validate_invariants()) {
        nodes_ = previous.nodes; edges_ = previous.edges; stations_ = previous.stations; depots_ = previous.depots; services_ = previous.services; metrics_ = previous.metrics;
        next_node_id_ = previous.next_node_id; next_edge_id_ = previous.next_edge_id; next_station_id_ = previous.next_station_id; next_depot_id_ = previous.next_depot_id; next_service_id_ = previous.next_service_id;
        if (error != nullptr) *error = "invalid rail reference or stopping pattern"; return false;
    }
    recompute_connectivity(); recompute_hash(); return true;
}

RailNode* RailNetwork::find_node(RailNodeId id) noexcept { return find_by_id(nodes_, id); }
RailEdge* RailNetwork::find_edge(RailEdgeId id) noexcept { return find_by_id(edges_, id); }
RailStation* RailNetwork::find_station(RailStationId id) noexcept { return find_by_id(stations_, id); }
RailDepot* RailNetwork::find_depot(RailDepotId id) noexcept { return find_by_id(depots_, id); }
RailService* RailNetwork::find_service(RailServiceId id) noexcept { return find_by_id(services_, id); }
const RailNode* RailNetwork::find_node(RailNodeId id) const noexcept { return find_by_id(nodes_, id); }
const RailEdge* RailNetwork::find_edge(RailEdgeId id) const noexcept { return find_by_id(edges_, id); }
const RailStation* RailNetwork::find_station(RailStationId id) const noexcept { return find_by_id(stations_, id); }
const RailDepot* RailNetwork::find_depot(RailDepotId id) const noexcept { return find_by_id(depots_, id); }

void RailNetwork::recompute_connectivity() {
    for (auto& station : stations_) {
        station.connected_edges.clear();
        for (const auto& edge : edges_) {
            const auto* from = find_node(edge.from); const auto* to = find_node(edge.to);
            if (from == nullptr || to == nullptr) continue;
            const auto near = [x = station.x, z = station.z](const RailNode& node) { return std::hypot(node.x - x, node.z - z) <= 2.5; };
            if (near(*from) || near(*to)) station.connected_edges.push_back(edge.id);
        }
    }
    for (auto& depot : depots_) {
        depot.connected_edges.clear();
        for (const auto& edge : edges_) {
            const auto* from = find_node(edge.from); const auto* to = find_node(edge.to);
            if (from == nullptr || to == nullptr) continue;
            if (std::hypot(from->x - depot.x, from->z - depot.z) <= 3.0 || std::hypot(to->x - depot.x, to->z - depot.z) <= 3.0) depot.connected_edges.push_back(edge.id);
        }
    }
}

void RailNetwork::recompute_hash() noexcept {
    std::uint64_t hash = 1469598103934665603ULL;
    for (const auto& node : nodes_) { hash = mix(hash, node.id); hash = mix(hash, double_bits(node.x)); hash = mix(hash, double_bits(node.z)); hash = mix(hash, double_bits(node.elevation)); }
    for (const auto& edge : edges_) { hash = mix(hash, edge.id); hash = mix(hash, edge.from); hash = mix(hash, edge.to); hash = mix(hash, double_bits(edge.length)); hash = mix(hash, edge.enabled ? 1U : 0U); }
    for (const auto& station : stations_) { hash = mix(hash, station.id); hash = mix(hash, double_bits(station.x)); hash = mix(hash, double_bits(station.usage)); }
    for (const auto& depot : depots_) { hash = mix(hash, depot.id); hash = mix(hash, depot.assigned_trainsets); }
    for (const auto& service : services_) { hash = mix(hash, service.id); hash = mix(hash, static_cast<std::uint8_t>(service.type)); hash = mix(hash, static_cast<std::uint8_t>(service.state)); hash = mix(hash, service.assigned_trainsets); for (const auto stop : service.stopping_pattern) hash = mix(hash, stop ? 1U : 0U); }
    metrics_.state_hash = hash;
}

} // namespace metroplex::rail
