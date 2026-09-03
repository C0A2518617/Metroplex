#include "engine/rail/rail_network.h"

#include <algorithm>
#include <array>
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

constexpr double station_topology_position_epsilon = 0.05;
constexpr double station_topology_elevation_epsilon = 0.25;
constexpr double legacy_station_connection_radius = 2.5;

double elevation_for_mode(double terrain_elevation, RailElevationMode mode) noexcept {
    switch (mode) {
    case RailElevationMode::Elevated:
    case RailElevationMode::Bridge:
        return terrain_elevation + 6.0;
    case RailElevationMode::Underground:
        return terrain_elevation - 6.0;
    case RailElevationMode::Surface:
    default:
        return terrain_elevation;
    }
}

bool valid_station_document_revision(const StationDocumentRevision& revision,
    RailElevationMode station_mode) noexcept {
    switch (revision.kind) {
    case StationDocumentKind::None:
        return revision.recipe_revision == 0U &&
            revision.source_asset.id == assets::AssetUuid{} &&
            revision.source_asset.revision == 0U && revision.layout_hash == 0U;
    case StationDocumentKind::SurfaceSidePlatform:
        // The first asset-backed station recipe is deliberately surface-only.
        // Elevated and underground presets remain generic until their own
        // explicit immutable recipes are introduced.
        return station_mode == RailElevationMode::Surface &&
            revision.recipe_revision == rail_surface_side_platform_recipe_revision &&
            revision.source_asset.id != assets::AssetUuid{} &&
            revision.source_asset.revision != 0U && revision.layout_hash != 0U;
    default:
        return false;
    }
}

bool valid_optional_asset_revision(const assets::AssetRevision& revision) noexcept {
    const bool empty_id = revision.id == assets::AssetUuid{};
    const bool empty_revision = revision.revision == 0U;
    return empty_id == empty_revision;
}

struct StationTopologyNodeIds {
    std::array<RailNodeId, rail_standard_station_track_count * 2U> ports{};
    std::array<RailNodeId, rail_standard_station_track_count> stops{};
};

struct StationTopologyPoint {
    double x = 0.0;
    double z = 0.0;
};

double derived_station_heading_radians(const std::vector<RailNode>& nodes,
    const std::vector<RailEdge>& edges, const RailStation& station) noexcept {
    double sum_x = 0.0;
    double sum_z = 0.0;
    for (const auto& edge : edges) {
        if (!edge.enabled || edge.station_internal || edge.elevation_mode != station.elevation_mode)
            continue;
        const auto* from = find_by_id(nodes, edge.from);
        const auto* to = find_by_id(nodes, edge.to);
        if (from == nullptr || to == nullptr) continue;
        const bool from_at_centre = std::hypot(from->x - station.x, from->z - station.z) <=
            station_topology_position_epsilon;
        const bool to_at_centre = std::hypot(to->x - station.x, to->z - station.z) <=
            station_topology_position_epsilon;
        if (!from_at_centre && !to_at_centre) continue;
        double dx = to->x - from->x;
        double dz = to->z - from->z;
        const double length = std::hypot(dx, dz);
        if (!(length > station_topology_position_epsilon) || !std::isfinite(length)) continue;
        dx /= length;
        dz /= length;
        // An axis has no forward direction. Canonicalising lets the two
        // halves of a through line reinforce instead of cancelling out.
        if (dx < -1.0e-9 || (std::abs(dx) <= 1.0e-9 && dz < 0.0)) {
            dx = -dx;
            dz = -dz;
        }
        sum_x += dx;
        sum_z += dz;
    }
    if (std::hypot(sum_x, sum_z) <= 1.0e-9) return 0.0;
    return std::atan2(sum_z, sum_x);
}

StationTopologyPoint station_port_point(const RailStation& station, std::uint32_t track,
    std::uint32_t end, double heading) noexcept {
    const double track_offset = track == 0U ? -rail_standard_station_track_offset :
        rail_standard_station_track_offset;
    const double along = end == 0U ? -rail_standard_station_half_length :
        rail_standard_station_half_length;
    const double tx = std::cos(heading);
    const double tz = std::sin(heading);
    const double nx = -tz;
    const double nz = tx;
    return {station.x + tx * along + nx * track_offset,
        station.z + tz * along + nz * track_offset};
}

StationTopologyPoint station_stop_point(const RailStation& station, std::uint32_t track,
    double heading) noexcept {
    const double track_offset = track == 0U ? -rail_standard_station_track_offset :
        rail_standard_station_track_offset;
    const double nx = -std::sin(heading);
    const double nz = std::cos(heading);
    return {station.x + nx * track_offset, station.z + nz * track_offset};
}

RailNodeId topology_node_at(const std::vector<RailNode>& nodes, double x, double z,
    double elevation) noexcept {
    RailNodeId best = 0;
    for (const auto& node : nodes) {
        if (std::hypot(node.x - x, node.z - z) > station_topology_position_epsilon ||
            std::abs(node.elevation - elevation) > station_topology_elevation_epsilon) continue;
        if (best == 0U || node.id < best) best = node.id;
    }
    return best;
}

StationTopologyNodeIds station_topology_nodes(const std::vector<RailNode>& nodes,
    const std::vector<RailEdge>& edges, const RailStation& station) noexcept {
    StationTopologyNodeIds result{};
    const double heading = derived_station_heading_radians(nodes, edges, station);
    for (std::uint32_t track = 0U; track < rail_standard_station_track_count; ++track) {
        for (std::uint32_t end = 0U; end < 2U; ++end) {
            const auto point = station_port_point(station, track, end, heading);
            result.ports[track * 2U + end] = topology_node_at(nodes, point.x, point.z, station.elevation);
        }
        const auto point = station_stop_point(station, track, heading);
        result.stops[track] = topology_node_at(nodes, point.x, point.z, station.elevation);
    }
    return result;
}

bool contains_topology_node(const StationTopologyNodeIds& topology, RailNodeId node) noexcept {
    return std::find(topology.ports.begin(), topology.ports.end(), node) != topology.ports.end() ||
        std::find(topology.stops.begin(), topology.stops.end(), node) != topology.stops.end();
}

bool same_undirected_endpoints(const RailEdge& edge, RailNodeId first, RailNodeId second) noexcept {
    return (edge.from == first && edge.to == second) || (edge.from == second && edge.to == first);
}

bool node_supports_mode(const std::vector<RailEdge>& edges, RailNodeId node,
    RailElevationMode mode) noexcept {
    return std::any_of(edges.begin(), edges.end(), [node, mode](const RailEdge& edge) {
        return edge.enabled && edge.elevation_mode == mode && (edge.from == node || edge.to == node);
    });
}

int snap_kind_priority(RailSnapKind kind) noexcept {
    switch (kind) {
    case RailSnapKind::StationPort: return 0;
    case RailSnapKind::StationStop: return 1;
    case RailSnapKind::Node: return 2;
    case RailSnapKind::None:
    default: return 3;
    }
}

std::vector<RailEdgeId> shortest_enabled_route(const std::vector<RailNode>& nodes,
    const std::vector<RailEdge>& edges, std::span<const RailNodeId> starts,
    std::span<const RailNodeId> targets) {
    if (starts.empty() || targets.empty()) return {};

    using Adjacency = std::pair<RailNodeId, RailEdgeId>;
    std::unordered_map<RailNodeId, std::vector<Adjacency>> graph;
    std::unordered_map<RailEdgeId, double> lengths;
    for (const auto& edge : edges) {
        if (!edge.enabled || find_by_id(nodes, edge.from) == nullptr ||
            find_by_id(nodes, edge.to) == nullptr) continue;
        graph[edge.from].push_back({edge.to, edge.id});
        graph[edge.to].push_back({edge.from, edge.id});
        lengths.emplace(edge.id, edge.length);
    }

    std::unordered_set<RailNodeId> target_nodes(targets.begin(), targets.end());
    using QueueEntry = std::pair<double, RailNodeId>;
    std::priority_queue<QueueEntry, std::vector<QueueEntry>, std::greater<QueueEntry>> open;
    std::unordered_map<RailNodeId, double> distance;
    struct Previous { RailNodeId node = 0; RailEdgeId edge = 0; };
    std::unordered_map<RailNodeId, Previous> previous;
    for (const auto start : starts) {
        if (find_by_id(nodes, start) == nullptr) continue;
        if (distance.emplace(start, 0.0).second) open.push({0.0, start});
    }

    RailNodeId reached = 0U;
    while (!open.empty()) {
        const auto [cost, node] = open.top();
        open.pop();
        const auto current = distance.find(node);
        if (current == distance.end() || cost != current->second) continue;
        if (target_nodes.contains(node)) {
            reached = node;
            break;
        }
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
    while (std::find(starts.begin(), starts.end(), reached) == starts.end()) {
        const auto step = previous.find(reached);
        if (step == previous.end()) return {};
        path.push_back(step->second.edge);
        reached = step->second.node;
    }
    std::reverse(path.begin(), path.end());
    return path;
}

void remove_station_internal_edges(std::vector<RailEdgeId>& path,
    const std::vector<RailEdge>& edges) {
    path.erase(std::remove_if(path.begin(), path.end(), [&edges](RailEdgeId id) {
        const auto* edge = find_by_id(edges, id);
        return edge != nullptr && edge->station_internal;
    }), path.end());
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
    if (!request.ignore_environment_constraints && request.elevation_mode == RailElevationMode::Surface &&
        horizontal_grade > request.max_grade) {
        if (result.crosses_water && request.allow_automatic_bridge) {
            result.applied_mode = RailElevationMode::Bridge;
        } else {
            result.status = RailConstructionStatus::InvalidGrade;
            return result;
        }
    }
    if (!request.ignore_environment_constraints && result.crosses_water &&
        result.applied_mode == RailElevationMode::Surface) {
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
        nodes_.push_back({result.from, request.start_x, request.start_z,
            elevation_for_mode(start.height, result.applied_mode)});
    if (find_node(result.to) == nullptr)
        nodes_.push_back({result.to, request.end_x, request.end_z,
            elevation_for_mode(end.height, result.applied_mode)});
    edges_.push_back({result.edge, result.from, result.to, result.length, result.maximum_grade,
        result.applied_mode == RailElevationMode::Underground ? 90.0 : 120.0,
        result.applied_mode == RailElevationMode::Bridge ? 18.0 : 24.0,
        result.applied_mode, result.crosses_water, true, 0.0, 0.0});
    result.estimated_cost = result.length *
        rail_track_construction_cost_per_metre(result.applied_mode);
    result.status = RailConstructionStatus::Valid;
    recompute_connectivity();
    recompute_hash();
    return result;
}

RailBatchConstructionResult RailNetwork::build_tracks_atomic(
    std::span<const RailTrackPlacementRequest> requests,
    const terrain::TerrainHeightfield& terrain, const terrain::WaterGeographySnapshot* water) {
    RailBatchConstructionResult result{};
    if (requests.empty()) {
        result.error = "no rail segments requested";
        return result;
    }

    const auto before = capture_persistent_state();
    result.segments.reserve(requests.size());
    result.edge_ids.reserve(requests.size());
    for (std::size_t index = 0U; index < requests.size(); ++index) {
        const auto segment = build_track(requests[index], terrain, water);
        if (!segment.success()) {
            std::string ignored;
            (void)restore_persistent_state(before, &ignored);
            result.status = segment.status;
            result.failed_segment = index;
            result.segments.clear();
            result.edge_ids.clear();
            result.error = "rail segment " + std::to_string(index) +
                " failed validation; construction transaction rolled back";
            return result;
        }
        result.segments.push_back(segment);
        result.edge_ids.push_back(segment.edge);
    }
    result.status = RailConstructionStatus::Valid;
    return result;
}

RailStationId RailNetwork::add_station(double x, double z, std::string name,
    const terrain::TerrainHeightfield& terrain, std::uint32_t platforms,
    RailElevationMode elevation_mode, StationDocumentRevision document_revision) {
    const auto sample = terrain.sample_height(x, z);
    if (!sample || !valid_station_document_revision(document_revision, elevation_mode)) return 0;
    const RailStationId id = next_station_id_++;
    const double station_elevation = elevation_for_mode(sample.height, elevation_mode);
    RailStation station{};
    station.id = id;
    station.name = std::move(name);
    station.x = x;
    station.z = z;
    station.elevation = station_elevation;
    station.platforms = std::max(1U, platforms);
    station.platform_capacity = static_cast<double>(station.platforms) * 600.0;
    station.passenger_capacity = static_cast<double>(station.platforms) * 1200.0;
    station.access = 0.5;
    station.elevation_mode = elevation_mode;
    station.document_revision = document_revision;
    stations_.push_back(std::move(station));
    ensure_station_topology();
    recompute_connectivity();
    recompute_hash();
    return id;
}

bool RailNetwork::set_station_document(RailStationId station_id,
    StationDocumentRevision document_revision) {
    auto* station = find_station(station_id);
    if (station == nullptr || !valid_station_document_revision(document_revision,
            station->elevation_mode)) {
        return false;
    }
    if (station->document_revision == document_revision) return true;
    station->document_revision = document_revision;
    recompute_hash();
    return true;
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

std::vector<RailStationPort> RailNetwork::station_ports(RailStationId station_id) const {
    const auto* station = find_station(station_id);
    if (station == nullptr) return {};
    const double heading = derived_station_heading_radians(nodes_, edges_, *station);
    const auto topology = station_topology_nodes(nodes_, edges_, *station);
    std::vector<RailStationPort> result;
    result.reserve(rail_standard_station_track_count * 2U);
    for (std::uint32_t track = 0U; track < rail_standard_station_track_count; ++track) {
        for (std::uint32_t end = 0U; end < 2U; ++end) {
            const auto point = station_port_point(*station, track, end, heading);
            result.push_back({station->id, topology.ports[track * 2U + end], track, end,
                point.x, point.z, station->elevation, station->elevation_mode});
        }
    }
    return result;
}

std::vector<RailStationStop> RailNetwork::station_stops(RailStationId station_id) const {
    const auto* station = find_station(station_id);
    if (station == nullptr) return {};
    const double heading = derived_station_heading_radians(nodes_, edges_, *station);
    const auto topology = station_topology_nodes(nodes_, edges_, *station);
    std::vector<RailStationStop> result;
    result.reserve(rail_standard_station_track_count);
    for (std::uint32_t track = 0U; track < rail_standard_station_track_count; ++track) {
        const auto point = station_stop_point(*station, track, heading);
        result.push_back({station->id, topology.stops[track], track, point.x, point.z,
            station->elevation, station->elevation_mode});
    }
    return result;
}

double RailNetwork::station_heading_radians(RailStationId station_id) const noexcept {
    const auto* station = find_station(station_id);
    return station == nullptr ? 0.0 : derived_station_heading_radians(nodes_, edges_, *station);
}

std::optional<RailStationStop> RailNetwork::station_stop(RailStationId station_id,
    std::uint32_t track_index) const {
    if (track_index >= rail_standard_station_track_count) return std::nullopt;
    const auto* station = find_station(station_id);
    if (station == nullptr) return std::nullopt;
    const double heading = derived_station_heading_radians(nodes_, edges_, *station);
    const auto topology = station_topology_nodes(nodes_, edges_, *station);
    const auto node_id = topology.stops[track_index];
    if (node_id == 0U) return std::nullopt;
    const auto point = station_stop_point(*station, track_index, heading);
    return RailStationStop{station->id, node_id, track_index, point.x, point.z,
        station->elevation, station->elevation_mode};
}

std::optional<RailServiceStop> RailNetwork::resolve_service_stop(
    const RailServiceStop& stop) const {
    if (find_station(stop.station_id) == nullptr) return std::nullopt;

    // A zero node is the only supported station-level compatibility spelling.
    // It deliberately resolves to track zero so a v1 save becomes equivalent
    // to a newly created legacy station-only service after one restore.
    if (stop.stop_node_id == 0U) {
        if (stop.platform_index != 0U || stop.track_index != 0U) return std::nullopt;
        const auto physical = station_stop(stop.station_id, 0U);
        if (!physical) return std::nullopt;
        RailServiceStop result{};
        result.station_id = physical->station_id;
        result.stop_node_id = physical->node_id;
        result.track_index = physical->track_index;
        return result;
    }

    // The historical platform_index was never backed by a real station
    // platform.  Reject it rather than serialising metadata that does not
    // select a unique physical stop.
    if (stop.platform_index != 0U) return std::nullopt;
    const auto physical = station_stop(stop.station_id, stop.track_index);
    if (!physical || physical->node_id != stop.stop_node_id) return std::nullopt;
    RailServiceStop result{};
    result.station_id = physical->station_id;
    result.stop_node_id = physical->node_id;
    result.track_index = physical->track_index;
    return result;
}

std::optional<RailStationPort> RailNetwork::station_port(RailStationId station_id,
    std::uint32_t track_index, std::uint32_t end_index) const {
    if (track_index >= rail_standard_station_track_count || end_index >= 2U) return std::nullopt;
    const auto* station = find_station(station_id);
    if (station == nullptr) return std::nullopt;
    const double heading = derived_station_heading_radians(nodes_, edges_, *station);
    const auto topology = station_topology_nodes(nodes_, edges_, *station);
    const auto node_id = topology.ports[track_index * 2U + end_index];
    if (node_id == 0U) return std::nullopt;
    const auto point = station_port_point(*station, track_index, end_index, heading);
    return RailStationPort{station->id, node_id, track_index, end_index,
        point.x, point.z, station->elevation, station->elevation_mode};
}

std::optional<RailStationPort> RailNetwork::parallel_station_port(RailStationId station_id,
    std::uint32_t track_index, std::uint32_t end_index) const {
    if (track_index >= rail_standard_station_track_count || end_index >= 2U) return std::nullopt;
    // This playable slice deliberately has exactly two tracks.  Keeping the
    // mapping explicit avoids silently choosing a non-deterministic neighbour
    // when a future station asset adds more tracks.
    static_assert(rail_standard_station_track_count == 2U,
        "parallel_station_port must be redesigned for a station with more than two tracks");
    return station_port(station_id, track_index == 0U ? 1U : 0U, end_index);
}

std::optional<RailStationPort> RailNetwork::opposite_station_port(RailStationId station_id,
    std::uint32_t track_index, std::uint32_t end_index) const {
    if (track_index >= rail_standard_station_track_count || end_index >= 2U) return std::nullopt;
    return station_port(station_id, track_index, end_index == 0U ? 1U : 0U);
}

std::optional<RailStationPort> RailNetwork::parallel_station_port(
    const RailSnapTarget& target) const {
    if (target.kind != RailSnapKind::StationPort) return std::nullopt;
    const auto source = station_port(target.station_id, target.track_index, target.end_index);
    if (!source || source->node_id != target.node_id) return std::nullopt;
    return parallel_station_port(target.station_id, target.track_index, target.end_index);
}

std::optional<RailSnapTarget> RailNetwork::find_snap_target(const RailSnapQuery& query) const {
    if (!std::isfinite(query.x) || !std::isfinite(query.z) || !std::isfinite(query.radius) ||
        query.radius <= 0.0) return std::nullopt;

    std::optional<RailSnapTarget> best;
    const auto consider = [&](RailSnapTarget candidate) {
        candidate.distance = std::hypot(candidate.x - query.x, candidate.z - query.z);
        if (candidate.distance > query.radius) return;
        const auto target_less = [](const RailSnapTarget& first, const RailSnapTarget& second) {
            const auto first_priority = snap_kind_priority(first.kind);
            const auto second_priority = snap_kind_priority(second.kind);
            if (first_priority != second_priority) return first_priority < second_priority;
            if (first.station_id != second.station_id) return first.station_id < second.station_id;
            if (first.track_index != second.track_index) return first.track_index < second.track_index;
            if (first.end_index != second.end_index) return first.end_index < second.end_index;
            return first.node_id < second.node_id;
        };
        if (!best || candidate.distance + 1.0e-9 < best->distance ||
            (std::abs(candidate.distance - best->distance) <= 1.0e-9 && target_less(candidate, *best))) {
            best = candidate;
        }
    };

    // Internal station nodes must never leak out as generic rail nodes.  In
    // particular, a construction query that asks only for ports must not snap
    // to the midpoint of a platform just because that stop is implemented as
    // a real graph node.  Restrict the topology lookup to stations close
    // enough to contribute a candidate so this remains inexpensive while a
    // player moves the construction cursor over a large map.
    std::unordered_set<RailNodeId> reserved_station_nodes;
    const double station_reach = std::hypot(rail_standard_station_half_length,
        rail_standard_station_track_offset) + station_topology_position_epsilon;
    for (const auto& station : stations_) {
        if (station.elevation_mode != query.elevation_mode ||
            std::hypot(station.x - query.x, station.z - query.z) > query.radius + station_reach) continue;
        const double heading = derived_station_heading_radians(nodes_, edges_, station);
        const auto topology = station_topology_nodes(nodes_, edges_, station);
        for (std::uint32_t track = 0U; track < rail_standard_station_track_count; ++track) {
            for (std::uint32_t end = 0U; end < 2U; ++end) {
                const auto node_id = topology.ports[track * 2U + end];
                if (node_id == 0U) continue;
                reserved_station_nodes.insert(node_id);
                if (!query.include_station_ports) continue;
                const auto point = station_port_point(station, track, end, heading);
                consider({RailSnapKind::StationPort, node_id, station.id, track, end,
                    point.x, point.z, station.elevation, 0.0, station.elevation_mode});
            }
            const auto stop_id = topology.stops[track];
            if (stop_id == 0U) continue;
            reserved_station_nodes.insert(stop_id);
            if (!query.include_station_stops) continue;
            const auto point = station_stop_point(station, track, heading);
            consider({RailSnapKind::StationStop, stop_id, station.id, track, 0U,
                point.x, point.z, station.elevation, 0.0, station.elevation_mode});
        }
    }
    if (query.include_nodes) {
        for (const auto& node : nodes_) {
            if (reserved_station_nodes.contains(node.id)) continue;
            if (!node_supports_mode(edges_, node.id, query.elevation_mode)) continue;
            consider({RailSnapKind::Node, node.id, 0U, 0U, 0U, node.x, node.z, node.elevation,
                0.0, query.elevation_mode});
        }
    }
    return best;
}

void RailNetwork::ensure_station_topology() {
    std::vector<std::size_t> station_order(stations_.size());
    for (std::size_t index = 0U; index < station_order.size(); ++index) station_order[index] = index;
    std::sort(station_order.begin(), station_order.end(), [this](std::size_t first, std::size_t second) {
        return stations_[first].id < stations_[second].id;
    });

    const auto allocate_node = [this]() {
        while (find_node(next_node_id_) != nullptr) ++next_node_id_;
        return next_node_id_++;
    };
    const auto allocate_edge = [this]() {
        while (find_edge(next_edge_id_) != nullptr) ++next_edge_id_;
        return next_edge_id_++;
    };

    for (const auto station_index : station_order) {
        auto& station = stations_[station_index];
        const double heading = derived_station_heading_radians(nodes_, edges_, station);
        auto topology = station_topology_nodes(nodes_, edges_, station);
        const auto ensure_node = [&](RailNodeId& node_id, const StationTopologyPoint& point) {
            if (node_id != 0U) return;
            node_id = allocate_node();
            nodes_.push_back({node_id, point.x, point.z, station.elevation});
        };
        for (std::uint32_t track = 0U; track < rail_standard_station_track_count; ++track) {
            for (std::uint32_t end = 0U; end < 2U; ++end)
                ensure_node(topology.ports[track * 2U + end],
                    station_port_point(station, track, end, heading));
            ensure_node(topology.stops[track], station_stop_point(station, track, heading));
        }

        const auto ensure_internal_edge = [&](RailNodeId first, RailNodeId second, std::uint32_t track) {
            if (first == 0U || second == 0U || first == second) return;
            const auto existing = std::find_if(edges_.begin(), edges_.end(), [first, second, &station](const RailEdge& edge) {
                return same_undirected_endpoints(edge, first, second) && edge.elevation_mode == station.elevation_mode;
            });
            if (existing != edges_.end()) {
                existing->station_internal = true;
                existing->station_id = station.id;
                existing->station_track_index = static_cast<std::uint8_t>(track);
                existing->enabled = true;
                return;
            }
            const auto* from = find_node(first);
            const auto* to = find_node(second);
            if (from == nullptr || to == nullptr) return;
            RailEdge edge{};
            edge.id = allocate_edge();
            edge.from = first;
            edge.to = second;
            edge.length = std::hypot(to->x - from->x, to->z - from->z);
            edge.maximum_grade = edge.length > 0.0 ? std::abs(to->elevation - from->elevation) / edge.length : 0.0;
            edge.maximum_speed_kmh = station.elevation_mode == RailElevationMode::Underground ? 90.0 : 120.0;
            edge.capacity_paths_per_hour = 24.0;
            edge.elevation_mode = station.elevation_mode;
            edge.enabled = true;
            edge.station_internal = true;
            edge.station_id = station.id;
            edge.station_track_index = static_cast<std::uint8_t>(track);
            edges_.push_back(edge);
        };

        // Each platform stop sits midway along a real, two-piece track.
        for (std::uint32_t track = 0U; track < rail_standard_station_track_count; ++track) {
            ensure_internal_edge(topology.ports[track * 2U], topology.stops[track], track);
            ensure_internal_edge(topology.stops[track], topology.ports[track * 2U + 1U], track);
        }

        // v1 stations were connected to a loose endpoint near the station
        // centre.  Preserve those saves by adding a deterministic invisible
        // access link from the old endpoint to the closest platform stop.
        std::vector<RailNodeId> legacy_nodes;
        for (const auto& edge : edges_) {
            if (!edge.enabled || edge.station_internal || edge.elevation_mode != station.elevation_mode) continue;
            const auto consider_legacy_node = [&](RailNodeId node_id) {
                const auto* node = find_node(node_id);
                if (node == nullptr || contains_topology_node(topology, node_id) ||
                    std::hypot(node->x - station.x, node->z - station.z) > legacy_station_connection_radius) return;
                legacy_nodes.push_back(node_id);
            };
            consider_legacy_node(edge.from);
            consider_legacy_node(edge.to);
        }
        std::sort(legacy_nodes.begin(), legacy_nodes.end());
        legacy_nodes.erase(std::unique(legacy_nodes.begin(), legacy_nodes.end()), legacy_nodes.end());
        for (const auto node_id : legacy_nodes) {
            const auto* node = find_node(node_id);
            if (node == nullptr) continue;
            std::uint32_t closest_track = 0U;
            double closest_distance = std::numeric_limits<double>::infinity();
            for (std::uint32_t track = 0U; track < rail_standard_station_track_count; ++track) {
                const auto point = station_stop_point(station, track, heading);
                const double distance = std::hypot(node->x - point.x, node->z - point.z);
                if (distance < closest_distance - 1.0e-9) {
                    closest_distance = distance;
                    closest_track = track;
                }
            }
            ensure_internal_edge(node_id, topology.stops[closest_track], closest_track);
        }
    }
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
    // Station track halves are structural topology rather than removable
    // player approaches.  Recreate them deterministically if a generic
    // removal request reached one.
    ensure_station_topology();
    recompute_connectivity();
    recompute_hash();
    return true;
}

RailServiceId RailNetwork::create_service(std::string name, RailServiceType type,
    std::span<const RailStationId> stops, std::span<const RailEdgeId> route_edges) {
    std::vector<RailServiceStop> station_stops;
    station_stops.reserve(stops.size());
    for (const auto station_id : stops) {
        RailServiceStop stop{};
        stop.station_id = station_id;
        station_stops.push_back(stop);
    }
    return create_service(std::move(name), type, station_stops, route_edges);
}

RailServiceId RailNetwork::create_service(std::string name, RailServiceType type,
    std::span<const RailServiceStop> stops, std::span<const RailEdgeId> route_edges) {
    if (stops.size() < 2U || route_edges.empty()) return 0;
    std::vector<RailServiceStop> resolved_stops;
    std::vector<RailStationId> station_ids;
    resolved_stops.reserve(stops.size());
    station_ids.reserve(stops.size());
    for (const auto& requested : stops) {
        const auto resolved = resolve_service_stop(requested);
        if (!resolved) return 0;
        resolved_stops.push_back(*resolved);
        station_ids.push_back(resolved->station_id);
    }
    for (const auto edge : route_edges) if (find_edge(edge) == nullptr) return 0;
    const auto id = next_service_id_++;
    RailService service{};
    service.id = id; service.name = std::move(name); service.type = type;
    service.route_edges.assign(route_edges.begin(), route_edges.end());
    service.stops = std::move(station_ids);
    service.stop_points = std::move(resolved_stops);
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

    const auto station_nodes = [&](const RailStation& station) {
        std::vector<RailNodeId> result;
        for (const auto& stop : station_stops(station.id)) if (stop.node_id != 0U) result.push_back(stop.node_id);
        std::sort(result.begin(), result.end());
        result.erase(std::unique(result.begin(), result.end()), result.end());
        return result;
    };
    const auto starts = station_nodes(*from_station);
    const auto targets = station_nodes(*to_station);
    auto path = shortest_enabled_route(nodes_, edges_, starts, targets);
    // Station track halves and v1 migration access links are physical graph
    // edges but not player-built route mileage.  Hiding them from the service
    // result preserves the public route contract while Dijkstra still uses
    // them to enter and leave the correct platform stop.
    remove_station_internal_edges(path, edges_);
    return path;
}

std::vector<RailEdgeId> RailNetwork::route_between_stops(const RailServiceStop& from,
    const RailServiceStop& to) const {
    const auto resolved_from = resolve_service_stop(from);
    const auto resolved_to = resolve_service_stop(to);
    if (!resolved_from || !resolved_to) return {};
    const std::array<RailNodeId, 1U> starts{resolved_from->stop_node_id};
    const std::array<RailNodeId, 1U> targets{resolved_to->stop_node_id};
    auto path = shortest_enabled_route(nodes_, edges_, starts, targets);
    remove_station_internal_edges(path, edges_);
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

bool RailNetwork::set_service_name(RailServiceId id, std::string name) {
    auto* service = find_service(id);
    const bool invalid_character = std::any_of(name.begin(), name.end(), [](unsigned char value) {
        return value < 0x20U || value == 0x7FU;
    });
    if (service == nullptr || name.empty() || name.size() > 96U || invalid_character) return false;
    service->name = std::move(name);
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

bool RailNetwork::set_service_vehicle_asset(RailServiceId id,
    assets::AssetRevision vehicle_asset) {
    auto* service = find_service(id);
    if (service == nullptr || !valid_optional_asset_revision(vehicle_asset)) return false;
    service->vehicle_asset = vehicle_asset;
    recompute_hash();
    return true;
}

bool RailNetwork::set_service_state(RailServiceId id, RailOperatingState state) {
    auto* service = find_service(id);
    if (service == nullptr) return false;
    if (state == RailOperatingState::Active &&
        (service->depot_id == 0U || service->assigned_trainsets == 0U ||
         !depot_has_physical_connection(service->depot_id))) return false;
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
        const bool connected = depot != nullptr && depot->enabled &&
            depot_has_physical_connection(service.depot_id) && !service.route_edges.empty() &&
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
    for (const auto& station : stations_) {
        if (station.id == 0U || !std::isfinite(station.x) || !std::isfinite(station.z) ||
            !std::isfinite(station.elevation) ||
            !valid_station_document_revision(station.document_revision,
                station.elevation_mode)) return false;
        const auto topology = station_topology_nodes(nodes_, edges_, station);
        for (const auto port : topology.ports) if (port == 0U || find_node(port) == nullptr) return false;
        for (const auto stop : topology.stops) if (stop == 0U || find_node(stop) == nullptr) return false;
    }
    for (const auto& service : services_) {
        if (service.id == 0 || service.stops.size() < 2U || service.stopping_pattern.size() != service.stops.size() ||
            service.stop_points.size() != service.stops.size() ||
            std::count(service.stopping_pattern.begin(), service.stopping_pattern.end(), true) < 2) return false;
        for (const auto id : service.route_edges) if (find_by_id(edges_, id) == nullptr) return false;
        for (std::size_t index = 0U; index < service.stops.size(); ++index) {
            if (find_by_id(stations_, service.stops[index]) == nullptr ||
                service.stop_points[index].station_id != service.stops[index]) return false;
            const auto resolved = resolve_service_stop(service.stop_points[index]);
            if (!resolved || !(*resolved == service.stop_points[index])) return false;
        }
        if (service.depot_id != 0 && find_by_id(depots_, service.depot_id) == nullptr) return false;
        if (!valid_optional_asset_revision(service.vehicle_asset)) return false;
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
    // The binary v1 save schema has no port fields.  Build or recover the
    // fixed station topology from its saved centre before validating links.
    ensure_station_topology();
    bool stop_points_valid = true;
    for (auto& service : services_) {
        if (service.stop_points.empty()) {
            service.stop_points.reserve(service.stops.size());
            for (const auto station_id : service.stops) {
                RailServiceStop legacy_stop{};
                legacy_stop.station_id = station_id;
                service.stop_points.push_back(legacy_stop);
            }
        }
        if (service.stop_points.size() != service.stops.size()) {
            stop_points_valid = false;
            break;
        }
        for (std::size_t index = 0U; index < service.stop_points.size(); ++index) {
            if (service.stop_points[index].station_id != service.stops[index]) {
                stop_points_valid = false;
                break;
            }
            const auto resolved = resolve_service_stop(service.stop_points[index]);
            if (!resolved) {
                stop_points_valid = false;
                break;
            }
            service.stop_points[index] = *resolved;
        }
        if (!stop_points_valid) break;
    }
    if (!stop_points_valid || !validate_invariants()) {
        nodes_ = previous.nodes; edges_ = previous.edges; stations_ = previous.stations; depots_ = previous.depots; services_ = previous.services; metrics_ = previous.metrics;
        next_node_id_ = previous.next_node_id; next_edge_id_ = previous.next_edge_id; next_station_id_ = previous.next_station_id; next_depot_id_ = previous.next_depot_id; next_service_id_ = previous.next_service_id;
        if (error != nullptr) *error = stop_points_valid ?
            "invalid rail reference or stopping pattern" :
            "invalid rail station stop reference";
        return false;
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

bool RailNetwork::depot_has_physical_connection(RailDepotId depot_id) const noexcept {
    const auto* depot = find_depot(depot_id);
    if (depot == nullptr || !depot->enabled) return false;
    return std::any_of(depot->connected_edges.begin(), depot->connected_edges.end(), [this](RailEdgeId edge_id) {
        const auto* edge = find_edge(edge_id);
        return edge != nullptr && edge->enabled && !edge->station_internal;
    });
}

void RailNetwork::recompute_connectivity() {
    for (auto& station : stations_) {
        station.connected_edges.clear();
        const auto topology = station_topology_nodes(nodes_, edges_, station);
        for (const auto& edge : edges_) {
            if (edge.station_internal || edge.elevation_mode != station.elevation_mode) continue;
            const auto* from = find_node(edge.from); const auto* to = find_node(edge.to);
            if (from == nullptr || to == nullptr) continue;
            const auto near = [&station](const RailNode& node) {
                return std::hypot(node.x - station.x, node.z - station.z) <= legacy_station_connection_radius;
            };
            if (contains_topology_node(topology, from->id) || contains_topology_node(topology, to->id) ||
                near(*from) || near(*to)) station.connected_edges.push_back(edge.id);
        }
        std::sort(station.connected_edges.begin(), station.connected_edges.end());
        station.connected_edges.erase(std::unique(station.connected_edges.begin(), station.connected_edges.end()),
            station.connected_edges.end());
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
    for (const auto& edge : edges_) {
        hash = mix(hash, edge.id); hash = mix(hash, edge.from); hash = mix(hash, edge.to);
        hash = mix(hash, double_bits(edge.length)); hash = mix(hash, edge.enabled ? 1U : 0U);
        hash = mix(hash, edge.station_internal ? 1U : 0U);
        hash = mix(hash, edge.station_id);
        hash = mix(hash, edge.station_track_index);
    }
    for (const auto& station : stations_) {
        hash = mix(hash, station.id);
        hash = mix(hash, double_bits(station.x));
        hash = mix(hash, double_bits(station.usage));
        // Keep v1/v2 generic worlds byte-for-byte hash compatible.  Only an
        // actual immutable asset binding participates in simulation state.
        if (station.document_revision.bound()) {
            hash = mix(hash, static_cast<std::uint8_t>(station.document_revision.kind));
            hash = mix(hash, station.document_revision.recipe_revision);
            for (const auto word : station.document_revision.source_asset.id.words)
                hash = mix(hash, word);
            hash = mix(hash, station.document_revision.source_asset.revision);
            hash = mix(hash, station.document_revision.layout_hash);
        }
    }
    for (const auto& depot : depots_) { hash = mix(hash, depot.id); hash = mix(hash, depot.assigned_trainsets); }
    for (const auto& service : services_) {
        hash = mix(hash, service.id);
        hash = mix(hash, static_cast<std::uint8_t>(service.type));
        hash = mix(hash, static_cast<std::uint8_t>(service.state));
        hash = mix(hash, service.assigned_trainsets);
        for (const auto& stop : service.stop_points) {
            hash = mix(hash, stop.station_id);
            hash = mix(hash, stop.stop_node_id);
            hash = mix(hash, stop.track_index);
        }
        for (const auto stop : service.stopping_pattern) hash = mix(hash, stop ? 1U : 0U);
        // Empty is the exact Rail v1-v3 compatibility value.  Omitting it
        // from the hash keeps old worlds deterministic across migration.
        if (service.vehicle_asset.id != assets::AssetUuid{}) {
            for (const auto word : service.vehicle_asset.id.words) hash = mix(hash, word);
            hash = mix(hash, service.vehicle_asset.revision);
        }
    }
    metrics_.state_hash = hash;
}

} // namespace metroplex::rail
