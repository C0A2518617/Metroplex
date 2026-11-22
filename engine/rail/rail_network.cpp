#include "engine/rail/rail_network.h"
#include "engine/rail/rail_vehicle_runtime.h"
#include "engine/rail/station_island_concourse.h"
#include "engine/rail/station_physical_contracts.h"
#include "engine/rail/rail_economy_calibration.h"
#include "engine/economy/flow_units.h"
#include "engine/core/log.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <functional>
#include <limits>
#include <queue>
#include <unordered_map>
#include <unordered_set>

namespace metroplex::rail {
namespace {

double station_effective_capacity(const RailStation& station) noexcept {
    return station.passenger_capacity *
        (rail_station_has_module(station, RailStationModuleKind::ElevatorSet) ? 1.15 : 1.0);
}

double station_shop_concession_revenue(const RailStation& station, const RailStationDemand& station_demand) noexcept {
    return rail_station_has_module(station, RailStationModuleKind::Shop)
        ? (station_demand.boardings + station_demand.alightings) * 0.35
        : 0.0;
}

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
constexpr double full_turn_radians = 6.28318530717958647692;

double normalized_heading(double heading) noexcept {
    const double normalized = std::remainder(heading, full_turn_radians);
    return std::abs(normalized) <= 1.0e-12 ? 0.0 : normalized;
}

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
    std::vector<RailNodeId> ports;
    std::vector<RailNodeId> stops;
    std::vector<RailNodeId> ramp_nodes;
};

struct StationTopologyPoint {
    double x = 0.0;
    double z = 0.0;
};

double derived_station_heading_radians(const std::vector<RailNode>& nodes,
    const std::vector<RailEdge>& edges, const RailStation& station) noexcept {
    // Demo 1 station products are placed with an explicit transform. Only
    // legacy centre-point stations infer an axis from an old approach edge.
    if (station.layout != RailStationLayout::LegacyCompact ||
        station.platform_length_metres != 0.0)
        return station.heading_radians;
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
    const auto spec = rail_station_spec(station);
    const bool island = station.layout == RailStationLayout::IslandTwoTrack;
    const double track_offset = island ? (track == 0U ? -2.2 : 2.2) :
        rail_station_track_offset(station.layout, track);
    const double half_length = spec.half_track_length + (island ? 30.0 : 0.0);
    const double along = end == 0U ? -half_length : half_length;
    const double tx = std::cos(heading);
    const double tz = std::sin(heading);
    const double nx = -tz;
    const double nz = tx;
    return {station.x + tx * along + nx * track_offset,
        station.z + tz * along + nz * track_offset};
}

// Samples 1 through 6 run from the public port to the inner port.
StationTopologyPoint station_ramp_point(const RailStation& station, std::uint32_t track,
    std::uint32_t end, std::uint32_t sample, double heading) noexcept {
    const double t = static_cast<double>(sample) / 6.0;
    const double smooth = t * t * (3.0 - 2.0 * t);
    const double outer = track == 0U ? -2.2 : 2.2;
    const double inner = rail_station_track_offset(station.layout, track);
    const double offset = outer + (inner - outer) * smooth;
    const double along = (end == 0U ? -1.0 : 1.0) *
        (rail_station_spec(station).half_track_length + 30.0 * (1.0 - t));
    const double tx = std::cos(heading), tz = std::sin(heading);
    return {station.x + tx * along - tz * offset,
        station.z + tz * along + tx * offset};
}

StationTopologyPoint station_stop_point(const RailStation& station, std::uint32_t track,
    double heading) noexcept {
    const double track_offset = rail_station_track_offset(station.layout, track);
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
    const auto spec = rail_station_spec(station);
    StationTopologyNodeIds result{};
    result.ports.resize(spec.tracks * 2U);
    result.stops.resize(spec.tracks);
    if (station.layout == RailStationLayout::IslandTwoTrack)
        result.ramp_nodes.resize(spec.tracks * 2U * 6U);
    const double heading = derived_station_heading_radians(nodes, edges, station);
    for (std::uint32_t track = 0U; track < spec.tracks; ++track) {
        for (std::uint32_t end = 0U; end < 2U; ++end) {
            const auto point = station_port_point(station, track, end, heading);
            result.ports[track * 2U + end] = topology_node_at(nodes, point.x, point.z, station.elevation);
            if (station.layout == RailStationLayout::IslandTwoTrack) {
                for (std::uint32_t sample = 1U; sample <= 6U; ++sample) {
                    const auto ramp = station_ramp_point(station, track, end, sample, heading);
                    result.ramp_nodes[(track * 2U + end) * 6U + sample - 1U] =
                        topology_node_at(nodes, ramp.x, ramp.z, station.elevation);
                }
            }
        }
        const auto point = station_stop_point(station, track, heading);
        result.stops[track] = topology_node_at(nodes, point.x, point.z, station.elevation);
    }
    return result;
}

bool contains_topology_node(const StationTopologyNodeIds& topology, RailNodeId node) noexcept {
    return std::find(topology.ports.begin(), topology.ports.end(), node) != topology.ports.end() ||
        std::find(topology.stops.begin(), topology.stops.end(), node) != topology.stops.end() ||
        std::find(topology.ramp_nodes.begin(), topology.ramp_nodes.end(), node) != topology.ramp_nodes.end();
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
    case RailSnapKind::DepotPort: return 1;
    case RailSnapKind::Node: return 2;
    case RailSnapKind::EdgePoint: return 3;
    case RailSnapKind::StationStop: return 4;
    case RailSnapKind::None:
    default: return 5;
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

std::span<const RailStationModuleDefinition> rail_station_module_definitions() noexcept {
    using Role = RailStationModulePartRole;
    using Access = RailStationModuleAccess;
    static constexpr std::array<RailStationModuleLocalPart, 3U> shop_parts{{
        // Ground-floor west wing follows the hall's projecting sideband and
        // touches its west end. The public frontage reaches the existing apron.
        {Role::ShopShell, 0.0, 0.0, 10.0, 3.5, 0.12, Access::Unpaid, 0.16, 3.44, true},
        {Role::PublicApproach, 7.1, 2.24, 23.6, 0.8, 0.0, Access::Unpaid, 0.16, 0.16, true},
        {Role::PublicApproach, 0.0, 1.6, 1.6, 0.6, 0.0, Access::Unpaid, 0.16, 0.16, true}
    }};
    static constexpr std::array<RailStationModuleLocalPart, 10U> elevator_parts{{
        {Role::PlatformLift, 0.0, -8.35, 2.2, 2.4, 0.12, Access::Paid, 1.24, 6.12, false},
        {Role::PaidLink, 0.0, -6.875, 1.6, 0.75, 0.0, Access::Paid, 1.24, 1.24, false},
        {Role::PaidLink, 0.0, -6.875, 1.6, 0.75, 0.0, Access::Paid, 6.12, 6.12, false},
        {Role::PlatformLift, 0.0, 8.35, 2.2, 2.4, 0.12, Access::Paid, 1.24, 6.12, false},
        {Role::PaidLink, 0.0, 6.875, 1.6, 0.75, 0.0, Access::Paid, 1.24, 1.24, false},
        {Role::PaidLink, 0.0, 6.875, 1.6, 0.75, 0.0, Access::Paid, 6.12, 6.12, false},
        {Role::EntranceLift, 26.25, 12.1, 2.2, 2.4, 0.12, Access::Unpaid, 0.16, 1.24, true},
        {Role::PaidLink, 26.25, 10.225, 1.6, 1.65, 0.0, Access::Unpaid, 1.24, 1.24, true},
        {Role::PaidLink, 24.75, 9.8, 1.4, 0.8, 0.0, Access::Unpaid, 1.24, 1.24, true},
        {Role::PublicApproach, 28.05, 11.9, 1.8, 2.8, 0.0, Access::Unpaid, 0.16, 0.16, true}
    }};
    static constexpr std::array<RailStationModuleDefinition, 2U> definitions{{
        // Keep the catalog key and persisted revision/slot ID: installed legacy
        // shops resolve through the same station-owned module contract.
        {RailStationModuleKind::Shop, "station.shop.20m", 1U, 10.0, 3.5, 0.12,
            Access::Unpaid, false, 1.57079632679489661923, shop_parts},
        {RailStationModuleKind::ElevatorSet, "station.access.elevator-set", 1U,
            27.0, 23.1, 0.12, Access::Both, true, 0.0, elevator_parts}
    }};
    return definitions;
}

bool rail_station_valid_module_definition(const RailStationModuleDefinition& definition) noexcept {
    if (definition.kind > RailStationModuleKind::ElevatorSet ||
        definition.key.empty() || definition.key.size() > 96U || definition.revision == 0U ||
        !std::isfinite(definition.length_metres) || definition.length_metres <= 0.0 ||
        !std::isfinite(definition.depth_metres) || definition.depth_metres <= 0.0 ||
        !std::isfinite(definition.clearance_metres) || definition.clearance_metres < 0.0 ||
        !std::isfinite(definition.entry_heading_offset_radians) ||
        definition.access > RailStationModuleAccess::Both || definition.parts.empty() ||
        definition.parts.size() > 12U ||
        (definition.kind == RailStationModuleKind::ElevatorSet && !definition.unique_per_station)) return false;
    for (const auto& part : definition.parts) {
        if (part.role > RailStationModulePartRole::PaidLink ||
            !std::isfinite(part.along_metres) || !std::isfinite(part.lateral_metres) ||
            !std::isfinite(part.length_metres) || part.length_metres <= 0.0 ||
            !std::isfinite(part.depth_metres) || part.depth_metres <= 0.0 ||
            !std::isfinite(part.clearance_metres) || part.clearance_metres < 0.0 ||
            !std::isfinite(part.base_height_metres) || !std::isfinite(part.top_height_metres) ||
            part.top_height_metres < part.base_height_metres ||
            part.access > RailStationModuleAccess::Both ||
            (definition.access != RailStationModuleAccess::Both && part.access != definition.access)) return false;
    }
    return true;
}

bool rail_station_valid_module_slot(const RailStationModuleSlot& slot,
    const RailStationModuleDefinition& definition) noexcept {
    return rail_station_valid_module_definition(definition) && slot.id != 0U &&
        !slot.key.empty() && slot.key.size() <= 96U && slot.kind == definition.kind &&
        slot.definition_key == definition.key && slot.definition_revision == definition.revision &&
        std::isfinite(slot.along_metres) && std::isfinite(slot.lateral_metres) &&
        std::isfinite(slot.heading_offset_radians) &&
        std::isfinite(slot.length_metres) && slot.length_metres >= definition.length_metres &&
        std::isfinite(slot.depth_metres) && slot.depth_metres >= definition.depth_metres &&
        slot.access == definition.access;
}

bool rail_station_supports_modules(const RailStation& station) noexcept {
    return station.layout == RailStationLayout::LocalThreeCar &&
        station.elevation_mode == RailElevationMode::Surface &&
        !station.civic_concourse && !station.document_revision.bound();
}

namespace {
std::array<RailStationModuleSlot, rail_station_module_slot_count> authored_module_slots(
    const RailStation& station) noexcept {
    const double side = (station.id & 1U) != 0U ? 1.0 : -1.0;
    return {{{rail_station_shop_slot, RailStationModuleKind::Shop, -9.9, side * 8.9, 0.0,
        "public-shop-west", "station.shop.20m", 1U, 10.0, 3.5, RailStationModuleAccess::Unpaid},
        {rail_station_elevator_slot, RailStationModuleKind::ElevatorSet, -16.5, 0.0, 0.0,
        "complete-lift-access", "station.access.elevator-set", 1U, 27.0, 23.1, RailStationModuleAccess::Both}}};
}
}
std::vector<RailStationModuleSlot> rail_station_module_slots(const RailStation& station) {
    if (!rail_station_supports_modules(station)) return {};
    const auto slots = authored_module_slots(station);
    return {slots.begin(), slots.end()};
}

bool rail_station_has_module(const RailStation& station, RailStationModuleKind kind) noexcept {
    return std::any_of(station.modules.begin(), station.modules.end(),
        [kind](const auto& module) { return module.kind == kind; });
}

bool rail_station_validate_modules(const RailStation& station) noexcept {
    if (station.next_module_id == 0U || station.modules.size() > rail_station_module_slot_count ||
        (!station.modules.empty() && !rail_station_supports_modules(station))) return false;
    for (std::size_t index = 0U; index < station.modules.size(); ++index) {
        const auto& module = station.modules[index];
        if (module.id == 0U || module.id >= station.next_module_id ||
            module.kind > RailStationModuleKind::ElevatorSet ||
            module.definition_revision != rail_station_module_definition_revision ||
            module.slot_id != (module.kind == RailStationModuleKind::Shop ?
                rail_station_shop_slot : rail_station_elevator_slot)) return false;
        for (std::size_t previous = 0U; previous < index; ++previous) {
            const auto& other = station.modules[previous];
            if (module.id == other.id || module.slot_id == other.slot_id ||
                (module.kind == RailStationModuleKind::ElevatorSet && module.kind == other.kind)) return false;
        }
    }
    return true;
}

RailStationModuleLayout rail_station_module_layout(const RailStation& station,
    double heading, const RailStationModuleInstance& module) noexcept {
    RailStationModuleLayout layout{};
    if (!rail_station_supports_modules(station) || !std::isfinite(heading) ||
        !std::isfinite(station.x) || !std::isfinite(station.z) ||
        module.kind > RailStationModuleKind::ElevatorSet ||
        module.definition_revision != rail_station_module_definition_revision ||
        module.slot_id != (module.kind == RailStationModuleKind::Shop ?
            rail_station_shop_slot : rail_station_elevator_slot)) return layout;
    const auto slots = authored_module_slots(station);
    const auto index = static_cast<std::size_t>(module.kind);
    return rail_station_resolve_module_layout(station, heading,
        rail_station_module_definitions()[index], slots[index]);
}

RailStationModuleLayout rail_station_resolve_module_layout(const RailStation& station,
    double heading, const RailStationModuleDefinition& definition,
    const RailStationModuleSlot& slot) noexcept {
    RailStationModuleLayout layout{};
    if (!std::isfinite(station.x) || !std::isfinite(station.z) || !std::isfinite(heading) ||
        !rail_station_valid_module_slot(slot, definition)) return layout;
    const double side = (station.id & 1U) != 0U ? 1.0 : -1.0;
    const double anchor_x = station.x + std::cos(heading) * slot.along_metres -
        std::sin(heading) * slot.lateral_metres;
    const double anchor_z = station.z + std::sin(heading) * slot.along_metres +
        std::cos(heading) * slot.lateral_metres;
    const double orientation = heading + slot.heading_offset_radians;
    const double cosine = std::cos(orientation), sine = std::sin(orientation);
    for (const auto& authored : definition.parts) {
        const double along = authored.along_metres;
        const double lateral = authored.lateral_metres * (authored.mirror_with_hall ? side : 1.0);
        auto& value = layout.components[layout.component_count++];
        value.role = authored.role;
        value.footprint = {anchor_x + cosine * along - sine * lateral,
            anchor_z + sine * along + cosine * lateral,
            authored.length_metres, authored.depth_metres, orientation};
        value.protected_footprint = value.footprint;
        value.protected_footprint.width += authored.clearance_metres * 2.0;
        value.protected_footprint.depth += authored.clearance_metres * 2.0;
        value.access = authored.access;
        value.base_height_metres = authored.base_height_metres;
        value.top_height_metres = authored.top_height_metres;
    }
    return layout;
}

namespace {
void finish_station_site_envelope(RailStationSiteLayout& site,
    double station_x, double station_z, double heading, bool keep_preview_envelope = false) noexcept {
    const double cosine = std::cos(heading), sine = std::sin(heading);
    double min_along = 0.0, max_along = 0.0, min_lateral = 0.0, max_lateral = 0.0;
    if (keep_preview_envelope) {
        min_along = -site.footprint.width * 0.5;
        max_along = site.footprint.width * 0.5;
        min_lateral = -site.footprint.depth * 0.5;
        max_lateral = site.footprint.depth * 0.5;
    }
    for (const auto& part : site.protected_footprints()) {
        const double dx = part.center_x - station_x, dz = part.center_z - station_z;
        const double along = dx * cosine + dz * sine;
        const double lateral = -dx * sine + dz * cosine;
        min_along = std::min(min_along, along - part.width * 0.5);
        max_along = std::max(max_along, along + part.width * 0.5);
        min_lateral = std::min(min_lateral, lateral - part.depth * 0.5);
        max_lateral = std::max(max_lateral, lateral + part.depth * 0.5);
    }
    const double along = (min_along + max_along) * 0.5;
    const double lateral = (min_lateral + max_lateral) * 0.5;
    site.footprint = {station_x + cosine * along - sine * lateral,
        station_z + sine * along + cosine * lateral,
        max_along - min_along, max_lateral - min_lateral, heading};
}
}

RailStationSiteLayout central_station_site_layout(double station_x, double station_z,
    double heading, double hall_side, double civic_scale, RailStationLayout layout) noexcept {
    const double side = hall_side < 0.0 ? -1.0 : 1.0;
    const double scale = std::clamp(civic_scale, 0.85, 1.50);
    const double nx = -std::sin(heading), nz = std::cos(heading);
    // Four-track stations need their hall and opposite exit outside the outer
    // running tracks. The narrow authored city corridor keeps its original
    // civic frame; its surrounding roads consume this same helper.
    const double hall_offset = layout == RailStationLayout::CentralTenCar ? 16.0 :
        layout == RailStationLayout::LocalThreeCar ? 10.8 : 9.8;
    const double landing_offset = layout == RailStationLayout::CentralTenCar ? 17.2 : 9.1;
    const auto part = [&](double lateral, double width, double depth) {
        return building::ParcelFootprint{station_x + nx * side * lateral,
            station_z + nz * side * lateral, width, depth, heading};
    };
    RailStationSiteLayout site{};
    site.hall = part(hall_offset, 19.5 * scale, 7.4);
    site.street_plaza = part(hall_offset + 3.7 + 8.0 + 0.05, 21.0, 16.0);
    site.opposite_landing = part(-landing_offset, 14.0, 9.8);
    site.entrance_canopy = part(hall_offset + 3.7 + 1.35, 9.2 * scale, 2.8);
    const auto spec = rail_station_layout_spec(layout);
    site.reservations[0] = {station_x, station_z, spec.footprint_length,
        spec.footprint_width, heading};
    site.reservations[1] = site.hall;
    site.reservations[1].width += 0.8;
    site.reservations[1].depth += 0.7;
    site.reservations[2] = site.street_plaza;
    // Scaled planter pockets may project past the paving's short ends.
    site.reservations[2].width = std::max(21.0, 16.0 * scale + 3.1);
    site.reservations[3] = site.opposite_landing;
    site.reservations[4] = site.entrance_canopy;
    site.reservation_count = 5U;
    finish_station_site_envelope(site, station_x, station_z, heading);
    return site;
}

RailStationSiteLayout rail_station_site_layout(const RailStation& station,
    double heading) noexcept {
    if (rail_station_has_civic_concourse(station)) {
        auto site = central_station_site_layout(station.x, station.z, heading, 1.0,
            rail_station_civic_scale(station.passenger_capacity), station.layout);
        site.reservations[0].width = rail_station_spec(station).footprint_length;
        finish_station_site_envelope(site, station.x, station.z, heading);
        return site;
    }
    RailStationSiteLayout site{};
    const auto spec = rail_station_spec(station);
    const double side = (station.id & 1U) != 0U ? 1.0 : -1.0;
    if (island_concourse::enabled(station)) {
        using namespace island_concourse;
        const auto part = [&](double along, double lateral, double width, double depth) {
            return building::ParcelFootprint{station.x + std::cos(heading) * along - std::sin(heading) * lateral,
                station.z + std::sin(heading) * along + std::cos(heading) * lateral, width, depth, heading};
        };
        const double centre = (forecourt_first + forecourt_last) * .5;
        const double lateral = (forecourt_inner + entrance_lateral) * .5;
        const double width = forecourt_last - forecourt_first;
        const double depth = entrance_lateral - forecourt_inner;
        site.hall = part(1.60, 0.0, 8.0, bridge_half_span * 2.0);
        site.street_plaza = part(centre, side * lateral, width, depth);
        site.opposite_landing = part(centre, -side * lateral, width, depth);
        site.entrance_canopy = part(public_stair_bottom, side * 10.40, 4.0, 3.80);
        site.reservations[0] = part(0.0, 0.0, spec.footprint_length, spec.footprint_width);
        site.reservations[1] = site.street_plaza;
        site.reservations[2] = site.opposite_landing;
        site.reservation_count = 3U;
        finish_station_site_envelope(site, station.x, station.z, heading);
        return site;
    }
    const bool modern = station.layout != RailStationLayout::LegacyCompact;
    const double hall_offset = side * (modern ? 8.9 : 7.8);
    site.hall = {station.x - std::sin(heading) * hall_offset,
        station.z + std::cos(heading) * hall_offset, 9.5, modern ? 3.8 : 4.8, heading};
    site.footprint = {station.x, station.z, spec.footprint_length, spec.footprint_width, heading};
    site.reservations[0] = site.footprint;
    site.reservation_count = 1U;
    if (rail_station_supports_modules(station)) {
        const double cosine = std::cos(heading), sine = std::sin(heading);
        const auto part = [&](double along, double lateral, double width, double depth) {
            return building::ParcelFootprint{station.x + cosine * along - sine * lateral,
                station.z + sine * along + cosine * lateral, width, depth, heading};
        };
        // No future platform length or accessory bay is reserved. These are
        // the current running envelope and visible authored structures only.
        site.reservations[0] = part(0.0, 0.0, spec.half_track_length * 2.0, 7.5);
        site.reservations[1] = part(0.0, -5.2, spec.platform_length, 2.9);
        site.reservations[2] = part(0.0, 5.2, spec.platform_length, 2.9);
        site.reservations[3] = part(-16.5, 0.0, 2.48, 13.55);
        site.reservations[4] = part(0.0, side * 8.95, 9.8, 4.1);
        site.reservations[5] = part(6.15, side * 8.9, 2.8, 3.8);
        site.reservations[6] = part(9.45, side * 9.0, 4.8, 3.6);
        site.reservations[7] = part(-2.5, side * 6.875, 2.2, 0.45);
        site.reservation_count = 8U;
        // Built catenary portals project beyond the platform rear edge. Protect
        // each actual narrow support/truss footprint, not a continuous future
        // accessory strip. Keep the same <=45m grid as the rendered gantries.
        const double gantry_span = 2.0 * (spec.half_track_length -
            std::min(13.0, spec.half_track_length * .38));
        const auto gantries = std::max(2U, 1U + static_cast<unsigned>(std::ceil(gantry_span / 45.0)));
        const double mast_offset = std::abs(rail_station_platform_offset(
            station.layout, 0U, spec.platforms)) + rail_station_platform_half_width(station.layout) + .25;
        for(unsigned gantry = 0U; gantry < gantries && site.reservation_count < site.reservations.size(); ++gantry) {
            const double along = gantry_span * (static_cast<double>(gantry) / (gantries - 1U) - .5);
            site.reservations[site.reservation_count++] = part(along, 0.0, .64, mast_offset * 2.0 + .16);
        }
    }
    for (const auto& module : station.modules) {
        const auto layout = rail_station_module_layout(station, heading, module);
        for (const auto& component : layout.parts()) {
            if (site.reservation_count == site.reservations.size()) break;
            site.reservations[site.reservation_count++] = component.protected_footprint;
        }
    }
    finish_station_site_envelope(site, station.x, station.z, heading, true);
    return site;
}

bool rail_station_site_contains_point(const RailStationSiteLayout& site,
    double x, double z, double padding) noexcept {
    if (!std::isfinite(x) || !std::isfinite(z) || !std::isfinite(padding) || padding < 0.0)
        return false;
    for (const auto& part : site.protected_footprints()) {
        const double dx = x - part.center_x, dz = z - part.center_z;
        const double cosine = std::cos(part.rotation), sine = std::sin(part.rotation);
        if (std::abs(dx * cosine + dz * sine) <= part.width * 0.5 + padding &&
            std::abs(-dx * sine + dz * cosine) <= part.depth * 0.5 + padding) return true;
    }
    return false;
}

double rail_alignment_minimum_curve_radius(
    std::span<const RailAlignmentPoint> points) noexcept {
    double minimum_radius = std::numeric_limits<double>::infinity();
    for (std::size_t index = 1U; index + 1U < points.size(); ++index) {
        const auto& first = points[index - 1U];
        const auto& middle = points[index];
        const auto& last = points[index + 1U];
        const double first_length = std::hypot(middle.x - first.x, middle.z - first.z);
        const double second_length = std::hypot(last.x - middle.x, last.z - middle.z);
        const double chord_length = std::hypot(last.x - first.x, last.z - first.z);
        if (first_length <= 1.0e-8 || second_length <= 1.0e-8 || chord_length <= 1.0e-8)
            return 0.0;
        const double twice_area = std::abs((middle.x - first.x) * (last.z - first.z) -
            (middle.z - first.z) * (last.x - first.x));
        if (twice_area <= first_length * second_length * 1.0e-6) continue;
        const double radius = first_length * second_length * chord_length /
            (2.0 * twice_area);
        if (!std::isfinite(radius)) return 0.0;
        minimum_radius = std::min(minimum_radius, radius);
    }
    return minimum_radius;
}

double rail_curve_speed_limit_kmh(double radius_metres, double class_limit_kmh) noexcept {
    return std::min(class_limit_kmh, std::max(15.0,
        3.6 * std::sqrt(rail_curve_lateral_acceleration * std::max(0.0, radius_metres))));
}

std::vector<double> rail_alignment_edge_curve_radii(std::span<const RailAlignmentPoint> points) {
    if (points.size() < 2U) return {};
    std::vector<double> distances(points.size(), 0.0);
    for (std::size_t i = 1U; i < points.size(); ++i)
        distances[i] = distances[i-1U] + std::hypot(points[i].x-points[i-1U].x, points[i].z-points[i-1U].z);
    const auto at = [&](double distance) {
        distance = std::clamp(distance, 0.0, distances.back());
        const auto upper = std::upper_bound(distances.begin(), distances.end(), distance);
        if (upper == distances.begin()) return points.front();
        if (upper == distances.end()) return points.back();
        const auto index = static_cast<std::size_t>(upper - distances.begin());
        const double span = distances[index] - distances[index-1U];
        const double t = span > 1.0e-9 ? (distance-distances[index-1U])/span : 0.0;
        return RailAlignmentPoint{std::lerp(points[index-1U].x, points[index].x, t),
            std::lerp(points[index-1U].z, points[index].z, t)};
    };
    std::vector<double> radii(points.size()-1U, std::numeric_limits<double>::infinity());
    for (std::size_t i = 0U; i < radii.size(); ++i) {
        const double length = distances[i+1U]-distances[i];
        const auto samples = static_cast<std::size_t>(std::max(1.0, std::ceil(length / 2.0)));
        for (std::size_t j = 0U; j <= samples; ++j) {
            const double distance = distances[i] + length * static_cast<double>(j)/static_cast<double>(samples);
            if (distance < 1.0e-6 || distances.back()-distance < 1.0e-6) continue;
            const std::array<RailAlignmentPoint, 3U> probe{at(distance-12.0), at(distance), at(distance+12.0)};
            radii[i] = std::min(radii[i], rail_alignment_minimum_curve_radius(probe));
        }
    }
    return radii;
}

// Requests in a lane are consecutive straight pieces of one alignment.
static void apply_construction_curve_limits(std::vector<RailEdge>& edges,
    std::span<const RailTrackPlacementRequest> requests,
    std::span<const RailConstructionResult> built, const RailPlayerBundleRequest* bundle) {
    const std::size_t lane_count = bundle ? bundle->lane_count : 1U;
    for (std::size_t lane = 0U; lane < lane_count; ++lane) {
        std::vector<std::size_t> chain;
        const auto apply_chain = [&] {
            if (chain.empty()) return;
            std::vector<RailAlignmentPoint> points;
            points.push_back({requests[chain.front()].start_x, requests[chain.front()].start_z});
            for (const auto index : chain) points.push_back({requests[index].end_x, requests[index].end_z});
            const auto radii = rail_alignment_edge_curve_radii(points);
            for (std::size_t i = 0U; i < chain.size(); ++i) {
                auto* edge = find_by_id(edges, built[chain[i]].edge);
                if (edge) edge->maximum_speed_kmh = rail_curve_speed_limit_kmh(radii[i], edge->maximum_speed_kmh);
            }
            chain.clear();
        };
        for (std::size_t i = 0U; i < requests.size(); ++i) {
            if (bundle && bundle->request_lanes[i] != lane) continue;
            if (!chain.empty() && built[chain.back()].to != built[i].from) apply_chain();
            chain.push_back(i);
        }
        apply_chain();
    }
}

RailElevationMode classify_rail_structure(const RailTrackPlacementRequest& request,
    const terrain::TerrainHeightfield& terrain) {
    if (request.shared_structure) return *request.shared_structure;
    if (!request.automatic_structure || !request.start_elevation || !request.end_elevation ||
        !std::isfinite(*request.start_elevation) || !std::isfinite(*request.end_elevation) ||
        !std::isfinite(request.start_x) || !std::isfinite(request.start_z) ||
        !std::isfinite(request.end_x) || !std::isfinite(request.end_z)) return request.elevation_mode;
    const auto length = std::hypot(request.end_x - request.start_x, request.end_z - request.start_z);
    if (!std::isfinite(length)) return request.elevation_mode;
    double minimum_clearance = std::numeric_limits<double>::infinity();
    double maximum_clearance = -minimum_clearance;
    const auto probes = static_cast<int>(std::clamp(std::ceil(length / 2.0), 2.0, 4096.0));
    for (int i = 0; i <= probes; ++i) {
        const double t = static_cast<double>(i) / probes;
        const double clearance = std::lerp(*request.start_elevation, *request.end_elevation, t) -
            terrain.sample_render_height(std::lerp(request.start_x, request.end_x, t),
                std::lerp(request.start_z, request.end_z, t));
        minimum_clearance = std::min(minimum_clearance, clearance);
        maximum_clearance = std::max(maximum_clearance, clearance);
    }
    // Shallow cuts use earthworks; covered track is a tunnel. Low raised
    // formations, including station boarding slabs, remain on the surface.
    return minimum_clearance < -5.90 ? RailElevationMode::Underground :
        minimum_clearance < -0.02 ? RailElevationMode::Surface :
        maximum_clearance > rail_station_boarding_height ? RailElevationMode::Elevated : RailElevationMode::Surface;
}

RailConstructionResult RailNetwork::validate_track(
    const RailTrackPlacementRequest& request,
    const terrain::TerrainHeightfield& terrain,
    const terrain::WaterGeographySnapshot* water) const {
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
    if ((request.start_elevation && !std::isfinite(*request.start_elevation)) ||
        (request.end_elevation && !std::isfinite(*request.end_elevation))) return result;
    const auto horizontal_grade = std::abs(
        request.end_elevation.value_or(elevation_for_mode(end.height,request.elevation_mode)) -
        request.start_elevation.value_or(elevation_for_mode(start.height,request.elevation_mode))) / result.length;
    result.maximum_grade = horizontal_grade;
    result.applied_mode = classify_rail_structure(request, terrain);
    if (!request.ignore_environment_constraints && (request.start_elevation || request.end_elevation) &&
        result.applied_mode!=RailElevationMode::Underground) {
        const double h0=request.start_elevation.value_or(elevation_for_mode(start.height,request.elevation_mode));
        const double h1=request.end_elevation.value_or(elevation_for_mode(end.height,request.elevation_mode));
        const auto probes=std::max(2,static_cast<int>(std::ceil(result.length/2.0)));
        for (int i=0;i<=probes;++i) {
            const double t=static_cast<double>(i)/probes;
            const double x=request.start_x+(request.end_x-request.start_x)*t;
            const double z=request.start_z+(request.end_z-request.start_z)*t;
            const double height=h0+(h1-h0)*t;
            if (height < terrain.sample_render_height(x,z)-.15 && !request.automatic_structure) {
                result.status=RailConstructionStatus::InvalidGrade;return result;
            }
            if (water) {
                const auto sample=water->sample(x,z,terrain.config().sample_spacing);
                if (sample && height < sample.surface_level+.6) {
                    result.status=RailConstructionStatus::InvalidWaterCrossing;return result;
                }
            }
        }
    }
    if (water != nullptr) {
        const auto samples = std::max(2, static_cast<int>(std::ceil(result.length / 2.0)));
        for (int i = 0; i <= samples; ++i) {
            const auto t = static_cast<double>(i) / static_cast<double>(samples);
            if (water->sample(request.start_x + (request.end_x - request.start_x) * t,
                    request.start_z + (request.end_z - request.start_z) * t, terrain.config().sample_spacing)) {
                result.crosses_water = true;
                if (request.automatic_structure && !request.ignore_environment_constraints &&
                    result.applied_mode == RailElevationMode::Underground &&
                    request.start_elevation && request.end_elevation) {
                    const double x=std::lerp(request.start_x,request.end_x,t);
                    const double z=std::lerp(request.start_z,request.end_z,t);
                    if (std::lerp(*request.start_elevation,*request.end_elevation,t)+5.6 >
                        terrain.sample_render_height(x,z)-.25) {
                        result.status=RailConstructionStatus::InvalidWaterCrossing;
                        return result;
                    }
                    continue; // Check cover along the entire submerged tube.
                }
                break;
            }
        }
    }
    if (!request.ignore_environment_constraints &&
        (result.applied_mode == RailElevationMode::Surface || request.start_elevation || request.end_elevation) &&
        horizontal_grade > request.max_grade) {
        if (result.crosses_water && request.allow_automatic_bridge &&
            !request.start_elevation && !request.end_elevation) {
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
    result.estimated_cost = result.length *
        rail_track_construction_cost_per_metre(result.applied_mode);
    result.status = RailConstructionStatus::Valid;
    return result;
}

RailConstructionResult RailNetwork::build_track(const RailTrackPlacementRequest& request,
    const terrain::TerrainHeightfield& terrain, const terrain::WaterGeographySnapshot* water,
    RailConstructionEdgeRecord* record) {
    auto result = validate_track(request, terrain, water);
    if (!result.success()) return result;
    const auto start = terrain.sample_height(request.start_x, request.start_z);
    const auto end = terrain.sample_height(request.end_x, request.end_z);
    // Endpoints placed on an existing compatible endpoint reuse that node.
    // An exact point on the interior of a public edge splits that edge and
    // returns the real junction node. The UI supplies the magnetic projection,
    // while this second guard makes programmatic/imported construction just
    // as topologically sound.
    const auto node_at = [&](double x, double z, std::optional<double> height) -> RailNodeId {
        for (const auto& node : nodes_) {
            if (std::hypot(node.x - x, node.z - z) > 0.05) continue;
            if (height && std::abs(node.elevation-*height)>.05) continue;
            bool attached = false;
            bool compatible = false;
            for (const auto& edge : edges_) {
                if (edge.from != node.id && edge.to != node.id) continue;
                attached = true;
                compatible = compatible || edge.elevation_mode == result.applied_mode;
            }
            if (!attached || compatible || height) return node.id;
        }
        RailEdgeId split_candidate = 0U;
        double split_distance = std::numeric_limits<double>::infinity();
        for (const auto& edge : edges_) {
            if (!edge.enabled || edge.station_internal ||
                (!height && edge.elevation_mode != result.applied_mode)) continue;
            const auto* from = find_node(edge.from);
            const auto* to = find_node(edge.to);
            if (from == nullptr || to == nullptr) continue;
            const double dx = to->x - from->x;
            const double dz = to->z - from->z;
            const double length_squared = dx * dx + dz * dz;
            if (length_squared <= 1.0e-8) continue;
            const double fraction = std::clamp(((x - from->x) * dx +
                (z - from->z) * dz) / length_squared, 0.0, 1.0);
            const double projected_x = from->x + dx * fraction;
            const double projected_z = from->z + dz * fraction;
            if (height && std::abs(from->elevation+(to->elevation-from->elevation)*fraction-*height)>.05) continue;
            const double distance = std::hypot(projected_x - x, projected_z - z);
            const double length = std::sqrt(length_squared);
            if (distance > station_topology_position_epsilon ||
                fraction * length < 0.5 || (1.0 - fraction) * length < 0.5)
                continue;
            if (split_candidate == 0U || distance < split_distance - 1.0e-9 ||
                (std::abs(distance - split_distance) <= 1.0e-9 &&
                    edge.id < split_candidate)) {
                split_candidate = edge.id;
                split_distance = distance;
            }
        }
        return split_candidate == 0U ? 0U : split_edge_at(split_candidate, x, z, record);
    };
    result.from = node_at(request.start_x, request.start_z,request.start_elevation);
    result.to = node_at(request.end_x, request.end_z,request.end_elevation);
    if (result.from == 0U) result.from = next_node_id_++;
    if (result.to == 0U) result.to = next_node_id_++;
    result.edge = next_edge_id_++;
    if (find_node(result.from) == nullptr)
        nodes_.push_back({result.from, request.start_x, request.start_z,
            request.start_elevation.value_or(elevation_for_mode(start.height, result.applied_mode))});
    if (find_node(result.to) == nullptr)
        nodes_.push_back({result.to, request.end_x, request.end_z,
            request.end_elevation.value_or(elevation_for_mode(end.height, result.applied_mode))});
    edges_.push_back({result.edge, result.from, result.to, result.length, result.maximum_grade,
        result.applied_mode == RailElevationMode::Underground ? 90.0 : 120.0,
        result.applied_mode == RailElevationMode::Bridge ? 18.0 : 24.0,
        result.applied_mode, result.crosses_water, true, 0.0, 0.0});
    if (record) record->lanes.emplace(result.edge, record->current_lane);
    recompute_connectivity();
    (void)repair_disconnected_services();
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
    apply_construction_curve_limits(edges_, requests, result.segments, nullptr);
    recompute_hash();
    result.status = RailConstructionStatus::Valid;
    return result;
}

std::vector<RailConstructionFootprint> rail_construction_footprints(
    const RailTrackPlacementRequest& request, RailElevationMode applied_mode,
    const terrain::TerrainHeightfield& terrain, bool start_surface_connection,
    bool end_surface_connection) {
    std::vector<RailConstructionFootprint> footprints;
    const auto append = [&](double first, double last, double width) {
        footprints.push_back({std::lerp(request.start_x,request.end_x,first),
            std::lerp(request.start_z,request.end_z,first),
            std::lerp(request.start_x,request.end_x,last),
            std::lerp(request.start_z,request.end_z,last),width});
    };
    const bool explicit_heights = request.start_elevation && request.end_elevation;
    bool fully_buried = explicit_heights;
    for (int i=0; fully_buried && i<=4; ++i) {
        const double t=static_cast<double>(i)/4.0;
        fully_buried = std::lerp(*request.start_elevation,*request.end_elevation,t)+6.0 <=
            terrain.sample_render_height(std::lerp(request.start_x,request.end_x,t),
                std::lerp(request.start_z,request.end_z,t))+.01;
    }
    const double soil_width = rail_earthwork_half_width +
        std::sqrt(2.0)*terrain.config().sample_spacing;
    if (request.automatic_structure && explicit_heights && applied_mode==RailElevationMode::Surface) {
        append(0.0,1.0,soil_width);
    } else {
        if (!fully_buried) append(0.0,1.0,1.70);
        if (request.automatic_structure && explicit_heights && applied_mode==RailElevationMode::Underground) {
            const double fraction=std::min(.5,rail_portal_pocket_length/std::max(.5,
                std::hypot(request.end_x-request.start_x,request.end_z-request.start_z)));
            if (start_surface_connection) append(0.0,fraction,soil_width);
            if (end_surface_connection) append(1.0-fraction,1.0,soil_width);
        }
    }
    return footprints;
}

RailBatchConstructionResult RailNetwork::build_tracks_with_earthworks_atomic(
    std::span<const RailTrackPlacementRequest> requests, terrain::TerrainHeightfield& terrain,
    terrain::TerrainEditResult& earthwork, const terrain::WaterGeographySnapshot* water,
    const RailConstructionOccupancy& occupied, const RailPlayerBundleRequest* bundle_request) {
    earthwork = {};
    RailBatchConstructionResult result{};
    if (requests.empty()) { result.error="no rail segments requested"; return result; }
    const auto before=capture_persistent_state();
    const auto rollback=[&] {
        if (!earthwork.delta.empty()) (void)terrain::apply_terrain_delta(terrain,earthwork.delta,false);
        std::string ignored; (void)restore_persistent_state(before,&ignored);
        earthwork={};result.segments.clear();result.edge_ids.clear();
    };
    RailConstructionEdgeRecord record;
    if (bundle_request && (bundle_request->request_lanes.size() != requests.size() ||
        bundle_request->lane_count == 0 || bundle_request->lane_count > 4)) {
        result.error = "invalid player bundle request"; return result;
    }
    // Keep the original topology separate from segments created by this gesture.
    // Consecutive segments of the new bundle may still share their own nodes.
    std::unordered_set<RailNodeId> original_nodes;
    std::unordered_set<RailEdgeId> original_edges;
    std::vector<bool> used_connections(bundle_request ? bundle_request->allowed_connections.size() : 0U, false);
    if (bundle_request && bundle_request->lane_count == 4) {
        for (const auto& node : nodes_) original_nodes.insert(node.id);
        for (const auto& edge : edges_) original_edges.insert(edge.id);
    }
    // Validate and construct against untouched terrain, then apply only this
    // transaction's local cut. A later section failure leaves no earthworks.
    for(std::size_t i=0;i<requests.size();++i) {
        if (bundle_request) record.current_lane = bundle_request->request_lanes[i];
        const auto built=build_track(requests[i],terrain,water, bundle_request ? &record : nullptr);
        if(!built.success()) {
            result.status=built.status;result.failed_segment=i;
            result.error="rail segment "+std::to_string(i)+" failed validation";
            rollback();return result;
        }
        if (bundle_request && bundle_request->lane_count == 4) {
            const auto touches_original = [&](RailNodeId node) {
                if (original_nodes.contains(node)) return true;
                // A split retains the original edge ID on one side of the new node.
                return std::any_of(edges_.begin(), edges_.end(), [&](const RailEdge& edge) {
                    return original_edges.contains(edge.id) && (edge.from == node || edge.to == node);
                });
            };
            const auto allowed = [&](RailNodeId node_id) {
                if (!touches_original(node_id)) return true;
                const auto* node = find_node(node_id);
                if (!node) return false;
                for (std::size_t j = 0; j < bundle_request->allowed_connections.size(); ++j) {
                    const auto& connection = bundle_request->allowed_connections[j];
                    if (!used_connections[j] && connection.lane == bundle_request->request_lanes[i] &&
                        std::isfinite(connection.tolerance_metres) && connection.tolerance_metres >= 0.0 &&
                        std::hypot(node->x - connection.x, node->z - connection.z) <= connection.tolerance_metres) {
                        used_connections[j] = true;
                        return true;
                    }
                }
                return false;
            };
            if (!allowed(built.from) || !allowed(built.to)) {
                result.status = RailConstructionStatus::InvalidCoordinate;
                result.failed_segment = i;
                result.error = "four-track bundles cannot connect to existing track or nodes";
                rollback(); return result;
            }
        }
        result.segments.push_back(built);result.edge_ids.push_back(built.edge);
    }
    std::unordered_set<RailNodeId> surface_nodes;
    for(const auto& edge:edges_) if(edge.enabled && edge.elevation_mode==RailElevationMode::Surface) {
        surface_nodes.insert(edge.from);surface_nodes.insert(edge.to);
    }
    // Validate actual node connections before touching any soil. This catches
    // the short portal pocket even when the tunnel centreline is fully buried.
    if (occupied) for(std::size_t i=0;i<requests.size();++i) {
        const auto& built=result.segments[i];
        for(const auto& footprint:rail_construction_footprints(requests[i],built.applied_mode,
                terrain,surface_nodes.contains(built.from),surface_nodes.contains(built.to))) {
            if (!occupied(footprint)) continue;
            result.status=RailConstructionStatus::InvalidCoordinate;result.failed_segment=i;
            result.error="rail construction footprint enters an occupied building";
            rollback();return result;
        }
    }
    const auto grade=[&](const RailTrackPlacementRequest& request,double t0,double t1) {
        terrain::TerrainBrush brush{};
        brush.operation=terrain::TerrainEditOperation::Slope;
        brush.center_x=std::lerp(request.start_x,request.end_x,t0);
        brush.center_z=std::lerp(request.start_z,request.end_z,t0);
        brush.end_x=std::lerp(request.start_x,request.end_x,t1);
        brush.end_z=std::lerp(request.start_z,request.end_z,t1);
        brush.target_height=std::lerp(*request.start_elevation,*request.end_elevation,t0);
        brush.end_height=std::lerp(*request.start_elevation,*request.end_elevation,t1);
        brush.radius=rail_earthwork_half_width;brush.inner_radius=rail_earthwork_core_half_width;brush.strength=1.0;
        brush.falloff=terrain::TerrainBrushFalloff::Smooth;brush.clamp_to_segment_ends=true;
        auto edit=terrain::apply_terrain_brush(terrain,brush);
        if(!edit.success) {
            if(edit.error=="terrain brush changed no samples") return true;
            result.error=edit.error;return false;
        }
        earthwork.cut_volume+=edit.cut_volume;earthwork.fill_volume+=edit.fill_volume;
        terrain::merge_terrain_deltas(earthwork.delta,edit.delta);
        return true;
    };
    for(std::size_t i=0;i<requests.size();++i) {
        const auto& request=requests[i];const auto& built=result.segments[i];
        if(!request.automatic_structure || !request.start_elevation || !request.end_elevation) continue;
        if(built.applied_mode==RailElevationMode::Surface) {
            if(!grade(request,0.0,1.0)) { result.status=RailConstructionStatus::InvalidCoordinate;rollback();return result; }
        } else if(built.applied_mode==RailElevationMode::Underground) {
            // Cut a short real entrance pocket behind the opaque portal. This
            // is part of saved earthworks, not a renderer-only terrain hole.
            const double fraction=std::min(.5,rail_portal_pocket_length/std::max(.5,built.length));
            if(surface_nodes.contains(built.from) && !grade(request,0.0,fraction)) {
                result.status=RailConstructionStatus::InvalidCoordinate;rollback();return result;
            }
            if(surface_nodes.contains(built.to) && !grade(request,1.0-fraction,1.0)) {
                result.status=RailConstructionStatus::InvalidCoordinate;rollback();return result;
            }
        }
    }
    if (bundle_request) {
        const auto& line = bundle_request->centreline;
        const auto project = [&](const RailNode& node) {
            double best = std::numeric_limits<double>::infinity(), distance = 0.0, prefix = 0.0;
            for (std::size_t i = 1; i < line.size(); ++i) {
                const double dx = line[i].x-line[i-1].x, dz = line[i].z-line[i-1].z;
                const double length = std::hypot(dx,dz);
                if (length <= 1.0e-9) continue;
                const double t = std::clamp(((node.x-line[i-1].x)*dx+(node.z-line[i-1].z)*dz)/(length*length),0.0,1.0);
                const double d = std::hypot(node.x-line[i-1].x-t*dx,node.z-line[i-1].z-t*dz);
                if (d < best) { best=d; distance=prefix+t*length; }
                prefix += length;
            }
            return distance;
        };
        std::vector<std::vector<RailBundleEdge>> lanes(bundle_request->lane_count);
        bool valid = line.size() >= 2;
        std::string bundle_error = valid ? "" : "centreline has fewer than two points";
        for (const auto& [id, lane] : record.lanes) {
            const auto* edge = find_edge(id);
            if (!edge || lane >= lanes.size()) { valid=false; bundle_error="invalid constructed edge or lane"; break; }
            const auto* from = find_node(edge->from); const auto* to = find_node(edge->to);
            if (!from || !to) { valid=false; bundle_error="constructed edge has a missing node"; break; }
            const double a=project(*from), b=project(*to);
            // A collapsed projection cannot represent an edge without inventing
            // an interval that may overlap its neighbours. Leave it unbundled.
            if (!std::isfinite(a) || !std::isfinite(b) || std::abs(a-b) < 1.0e-3) {
                valid=false; bundle_error="edge projection is degenerate"; break;
            }
            lanes[lane].push_back({id,std::min(a,b),std::max(a,b),a < b});
        }
        for (auto& lane : lanes) std::sort(lane.begin(),lane.end(),[](const auto& a,const auto& b) {
            return a.s_begin < b.s_begin;
        });
        const auto operation = valid ? allocate_build_operation_id() : 0U;
        if (valid && !operation) bundle_error = "build operation ids exhausted";
        if (!operation || !create_bundle(operation,line,rail_bundle_spacing_metres,lanes,&bundle_error)) {
            core::log_format(core::LogLevel::Warning, "Rail bundle creation skipped: {}", bundle_error);
            // A real multi-lane gesture is atomic, including its membership.
            // Preserve the legacy fail-soft contract for single-lane requests.
            const bool multiple_lanes = !bundle_request->request_lanes.empty() &&
                std::any_of(bundle_request->request_lanes.begin(), bundle_request->request_lanes.end(),
                    [&](std::uint8_t lane) { return lane != bundle_request->request_lanes.front(); });
            if (multiple_lanes) {
                result.status = RailConstructionStatus::InvalidCoordinate;
                result.error = "rail bundle creation failed: " + bundle_error;
                rollback(); return result;
            }
        }
    }
    apply_construction_curve_limits(edges_, requests, result.segments, bundle_request);
    recompute_hash();
    for(const auto& page:earthwork.delta.pages) {
        earthwork.changed_pages.push_back(page.coord);earthwork.changed_samples+=page.samples.size();
    }
    earthwork.rollback_bytes=earthwork.delta.byte_size();earthwork.success=!earthwork.delta.empty();
    result.status=RailConstructionStatus::Valid;return result;
}

RailStationId RailNetwork::add_station(double x, double z, std::string name,
    const terrain::TerrainHeightfield& terrain, std::uint32_t platforms,
    RailElevationMode elevation_mode, StationDocumentRevision document_revision,
    RailStationLayout layout, double heading_radians, double platform_length_metres,
    bool civic_concourse) {
    const auto sample = terrain.sample_height(x, z);
    if (!sample || !valid_station_document_revision(document_revision, elevation_mode) ||
        layout > RailStationLayout::IslandTwoTrack ||
        !std::isfinite(heading_radians) ||
        !rail_station_valid_platform_length(platform_length_metres) ||
        (document_revision.bound() && platform_length_metres != 0.0)) return 0;
    const auto layout_spec = rail_station_layout_spec(layout);
    const RailStationId id = next_station_id_++;
    const double station_elevation = elevation_for_mode(sample.height, elevation_mode);
    RailStation station{};
    station.id = id;
    station.name = std::move(name);
    station.x = x;
    station.z = z;
    station.elevation = station_elevation;
    station.platforms = layout == RailStationLayout::LegacyCompact ?
        std::max(1U, platforms) : layout_spec.platforms;
    const auto capacity_platforms = layout == RailStationLayout::IslandTwoTrack ? 2U : station.platforms;
    station.platform_capacity = layout == RailStationLayout::CentralTenCar ?
        2400.0 : static_cast<double>(capacity_platforms) * 600.0;
    station.passenger_capacity = layout == RailStationLayout::CentralTenCar ?
        9600.0 : static_cast<double>(capacity_platforms) * 1200.0;
    station.access = 0.5;
    station.elevation_mode = elevation_mode;
    station.document_revision = document_revision;
    station.layout = layout;
    station.platform_length_metres = platform_length_metres;
    station.civic_concourse = civic_concourse;
    station.heading_radians = normalized_heading(heading_radians);
    stations_.push_back(std::move(station));
    ensure_station_topology();
    recompute_connectivity();
    (void)repair_disconnected_services();
    recompute_hash();
    return id;
}

RailStationExtensionResult RailNetwork::preview_station_extension(
    RailStationId station_id, double platform_length_metres) const {
    RailStationExtensionResult result{};
    result.station_id = station_id;
    result.platform_length_metres = platform_length_metres;
    const auto fail = [&](RailStationExtensionStatus status, std::string error,
                          RailEdgeId edge = 0U) {
        result.status = status;
        result.error = std::move(error);
        result.edge_id = edge;
        return result;
    };
    const auto* station = find_station(station_id);
    if (station == nullptr)
        return fail(RailStationExtensionStatus::StationMissing, "station no longer exists");
    result.old_platform_length_metres = rail_station_spec(*station).platform_length;
    if (station->layout == RailStationLayout::IslandTwoTrack)
        return fail(RailStationExtensionStatus::InvalidTopology,
            "island station extension is not supported");
    if (platform_length_metres == 0.0 ||
        !rail_station_valid_platform_length(platform_length_metres))
        return fail(RailStationExtensionStatus::InvalidLength,
            "choose a supported platform length (65, 165, 205, 245 or 305 metres)");
    if (station->document_revision.bound())
        return fail(RailStationExtensionStatus::UnsupportedDocument,
            "authored station documents must be rebuilt before changing platform length");
    if (platform_length_metres <= result.old_platform_length_metres)
        return fail(RailStationExtensionStatus::NotLonger,
            "extension must be longer than the existing platform");
    if (!validate_invariants())
        return fail(RailStationExtensionStatus::InvalidTopology,
            "station extension requires valid rail topology");

    const auto topology = station_topology_nodes(nodes_, edges_, *station);
    const double heading = derived_station_heading_radians(nodes_, edges_, *station);
    RailStation extended = *station;
    extended.platform_length_metres = platform_length_metres;
    extended.heading_radians = heading;
    if (!rail_station_validate_modules(extended))
        return fail(RailStationExtensionStatus::InvalidModules,
            "installed station modules are incompatible with the proposed extension");
    const double cosine = std::cos(heading), sine = std::sin(heading);
    const auto spec = rail_station_spec(*station);
    std::unordered_set<RailNodeId> moved_nodes;
    for (const auto id : topology.ports) {
        if (id == 0U || !moved_nodes.insert(id).second ||
            std::find(topology.stops.begin(), topology.stops.end(), id) != topology.stops.end())
            return fail(RailStationExtensionStatus::InvalidTopology,
                "station ports are missing or share a stop node");
    }
    for (const auto& other : stations_) {
        if (other.id == station_id) continue;
        const auto other_topology = station_topology_nodes(nodes_, edges_, other);
        for (const auto node : topology.ports) {
            if (contains_topology_node(other_topology, node))
                return fail(RailStationExtensionStatus::SharedAsset,
                    "a station port is shared with another station");
        }
    }
    for (const auto& depot : depots_) {
        const auto throat = topology_node_at(nodes_, depot.x, depot.z, depot.elevation);
        if (moved_nodes.contains(throat))
            return fail(RailStationExtensionStatus::SharedAsset,
                "a station port is shared with a depot throat");
    }

    // Each moved port must remain on the same straight, level approach. A
    // junction or bend is not silently relocated and short approaches are not
    // consumed, rewired or reversed. Existing edge IDs and far endpoints stay.
    for (std::uint32_t track = 0U; track < spec.tracks; ++track) {
        for (std::uint32_t end = 0U; end < 2U; ++end) {
            const auto node_id = topology.ports[track * 2U + end];
            const auto* node = find_node(node_id);
            const auto target = station_port_point(extended, track, end, heading);
            if (node == nullptr || !std::isfinite(target.x) || !std::isfinite(target.z))
                return fail(RailStationExtensionStatus::InvalidTopology,
                    "station port has invalid coordinates");
            const double direction = end == 0U ? -1.0 : 1.0;
            const double extension = (target.x - node->x) * cosine * direction +
                (target.z - node->z) * sine * direction;
            std::size_t internal_count = 0U;
            const RailEdge* approach = nullptr;
            for (const auto& edge : edges_) {
                if (edge.from != node_id && edge.to != node_id) continue;
                const auto other_id = edge.from == node_id ? edge.to : edge.from;
                if (edge.station_internal) {
                    if (edge.station_id != station_id || edge.station_track_index != track ||
                        other_id != topology.stops[track] || !edge.enabled)
                        return fail(RailStationExtensionStatus::InvalidTopology,
                            "station port has an unexpected internal connection", edge.id);
                    ++internal_count;
                } else {
                    if (approach != nullptr)
                        return fail(RailStationExtensionStatus::UnsafeApproach,
                            "a junction at the station port must be rebuilt before extension", edge.id);
                    approach = &edge;
                    const auto* other = find_node(other_id);
                    if (other == nullptr || moved_nodes.contains(other_id))
                        return fail(RailStationExtensionStatus::InvalidTopology,
                            "station approach has an invalid endpoint", edge.id);
                    const double along = ((other->x - node->x) * cosine +
                        (other->z - node->z) * sine) * direction;
                    const double lateral = -(other->x - node->x) * sine +
                        (other->z - node->z) * cosine;
                    if (std::abs(lateral) > station_topology_position_epsilon ||
                        std::abs(other->elevation - station->elevation) > 1.0e-6 ||
                        edge.elevation_mode != station->elevation_mode || edge.crosses_water)
                        return fail(RailStationExtensionStatus::UnsafeApproach,
                            "station extension requires a straight, level approach in the same elevation mode", edge.id);
                    if (along - extension < 0.5)
                        return fail(RailStationExtensionStatus::ApproachTooShort,
                            "not enough straight approach remains beyond the extended platform", edge.id);
                }
                result.affected_edges.push_back(edge.id);
            }
            if (internal_count != 1U)
                return fail(RailStationExtensionStatus::InvalidTopology,
                    "station port must have exactly one internal track connection");

            // Reject unrelated physical rail in the newly claimed track span.
            // This includes disabled tracks and isolated/depot nodes: neither
            // can be moved or silently absorbed into the station topology.
            const auto in_extension = [&](double x, double z) {
                const double along = ((x - node->x) * cosine + (z - node->z) * sine) * direction;
                const double lateral = -(x - node->x) * sine + (z - node->z) * cosine;
                return along > station_topology_position_epsilon &&
                    along <= extension + station_topology_position_epsilon &&
                    std::abs(lateral) <= station_topology_position_epsilon;
            };
            for (const auto& other : nodes_) {
                if (other.id != node_id &&
                    std::abs(other.elevation - station->elevation) <= station_topology_elevation_epsilon &&
                    in_extension(other.x, other.z))
                    return fail(RailStationExtensionStatus::TrackOccupied,
                        "another rail node occupies the station extension");
            }
            for (const auto& edge : edges_) {
                if ((approach != nullptr && edge.id == approach->id) ||
                    edge.from == node_id || edge.to == node_id) continue;
                const auto* from = find_node(edge.from);
                const auto* to = find_node(edge.to);
                if (from == nullptr || to == nullptr) continue;
                // Intersect the other edge with this track's local centreline.
                const double first_lateral = -(from->x - node->x) * sine + (from->z - node->z) * cosine;
                const double last_lateral = -(to->x - node->x) * sine + (to->z - node->z) * cosine;
                const double lateral_delta = last_lateral - first_lateral;
                if (std::abs(lateral_delta) > 1.0e-9) {
                    const double fraction = -first_lateral / lateral_delta;
                    if (fraction < 0.0 || fraction > 1.0) continue;
                    const double height = std::lerp(from->elevation, to->elevation, fraction);
                    if (std::abs(height - station->elevation) <= station_topology_elevation_epsilon &&
                        in_extension(std::lerp(from->x, to->x, fraction),
                            std::lerp(from->z, to->z, fraction)))
                        return fail(RailStationExtensionStatus::TrackOccupied,
                            "another track crosses the station extension", edge.id);
                } else if (std::abs(first_lateral) <= station_topology_position_epsilon) {
                    const double first_along = ((from->x - node->x) * cosine + (from->z - node->z) * sine) * direction;
                    const double last_along = ((to->x - node->x) * cosine + (to->z - node->z) * sine) * direction;
                    const double overlap_start = std::max(station_topology_position_epsilon,
                        std::min(first_along, last_along));
                    const double overlap_end = std::min(extension + station_topology_position_epsilon,
                        std::max(first_along, last_along));
                    if (overlap_start > overlap_end || std::abs(last_along - first_along) <= 1.0e-9) continue;
                    const double first_height = std::lerp(from->elevation, to->elevation,
                        (overlap_start - first_along) / (last_along - first_along));
                    const double last_height = std::lerp(from->elevation, to->elevation,
                        (overlap_end - first_along) / (last_along - first_along));
                    if (std::min(first_height, last_height) <= station->elevation + station_topology_elevation_epsilon &&
                        std::max(first_height, last_height) >= station->elevation - station_topology_elevation_epsilon)
                        return fail(RailStationExtensionStatus::TrackOccupied,
                            "another track overlaps the station extension", edge.id);
                }
            }
        }
    }
    std::sort(result.affected_edges.begin(), result.affected_edges.end());
    result.affected_edges.erase(std::unique(result.affected_edges.begin(),
        result.affected_edges.end()), result.affected_edges.end());
    for (const auto& service : services_) {
        if (service.state != RailOperatingState::Active) continue;
        const bool uses_station = std::find(service.stops.begin(), service.stops.end(), station_id) != service.stops.end();
        const bool uses_approach = std::any_of(service.route_edges.begin(), service.route_edges.end(),
            [&](RailEdgeId edge) { return std::binary_search(result.affected_edges.begin(), result.affected_edges.end(), edge); });
        if (uses_station || uses_approach)
            return fail(RailStationExtensionStatus::ActiveService,
                "suspend services using this station or its approaches before extension");
    }
    result.status = RailStationExtensionStatus::Valid;
    return result;
}

RailStationExtensionResult RailNetwork::extend_station(
    RailStationId station_id, double platform_length_metres) {
    // Re-run preflight at commit time instead of trusting a stale UI preview.
    auto result = preview_station_extension(station_id, platform_length_metres);
    if (!result.success()) return result;
    auto* station = find_station(station_id);
    const auto topology = station_topology_nodes(nodes_, edges_, *station);
    const double heading = derived_station_heading_radians(nodes_, edges_, *station);
    station->platform_length_metres = platform_length_metres;
    // A legacy station's old inferred orientation must stay fixed after growth.
    station->heading_radians = heading;
    const auto spec = rail_station_spec(*station);
    for (std::uint32_t track = 0U; track < spec.tracks; ++track) {
        for (std::uint32_t end = 0U; end < 2U; ++end) {
            auto* node = find_node(topology.ports[track * 2U + end]);
            const auto target = station_port_point(*station, track, end, heading);
            node->x = target.x;
            node->z = target.z;
        }
    }
    for (const auto edge_id : result.affected_edges) {
        auto* edge = find_edge(edge_id);
        const auto* from = find_node(edge->from);
        const auto* to = find_node(edge->to);
        edge->length = std::hypot(to->x - from->x, to->z - from->z);
        edge->maximum_grade = std::abs(to->elevation - from->elevation) / edge->length;
    }
    recompute_connectivity();
    recompute_hash();
    return result;
}

RailStationModuleResult RailNetwork::preview_station_module_add(
    RailStationId station_id, RailStationModuleKind kind, RailStationModuleSlotId slot_id) const {
    RailStationModuleResult result{};
    result.station_id = station_id;
    const auto fail = [&](RailStationModuleStatus status, std::string message) {
        result.status = status;
        result.error = std::move(message);
        return result;
    };
    const auto* station = find_station(station_id);
    if (station == nullptr)
        return fail(RailStationModuleStatus::StationMissing, "station no longer exists");
    if (!rail_station_supports_modules(*station))
        return fail(RailStationModuleStatus::UnsupportedStation,
            "modules currently require an ordinary surface two-track local station");
    if (kind > RailStationModuleKind::ElevatorSet)
        return fail(RailStationModuleStatus::UnknownDefinition, "unknown station module definition");
    if (!rail_station_validate_modules(*station))
        return fail(RailStationModuleStatus::InvalidModuleState, "existing station module state is invalid");
    const auto& definition = rail_station_module_definitions()[static_cast<std::size_t>(kind)];
    const auto slots = rail_station_module_slots(*station);
    const auto slot = std::find_if(slots.begin(), slots.end(), [&](const auto& value) {
        return value.id == slot_id && value.kind == kind;
    });
    if (slot == slots.end() || !rail_station_valid_module_slot(*slot, definition))
        return fail(RailStationModuleStatus::InvalidSlot, "module does not fit the selected authored slot");
    if (definition.unique_per_station && rail_station_has_module(*station, kind))
        return fail(RailStationModuleStatus::UniqueAlreadyInstalled,
            "the complete elevator access set is already installed");
    if (std::any_of(station->modules.begin(), station->modules.end(), [&](const auto& value) {
        return value.slot_id == slot_id;
    })) return fail(RailStationModuleStatus::SlotOccupied, "the selected station slot is already occupied");
    if (station->next_module_id == std::numeric_limits<RailStationModuleId>::max())
        return fail(RailStationModuleStatus::IdExhausted, "station module IDs are exhausted");
    auto candidate = *station;
    result.module_id = candidate.next_module_id++;
    candidate.modules.push_back({result.module_id, kind, slot_id, definition.revision});
    if (!rail_station_validate_modules(candidate))
        return fail(RailStationModuleStatus::InvalidModuleState, "proposed station module state is invalid");
    result.candidate = std::move(candidate);
    result.status = RailStationModuleStatus::Valid;
    return result;
}

RailStationModuleResult RailNetwork::add_station_module(RailStationId station_id,
    RailStationModuleKind kind, RailStationModuleSlotId slot_id) {
    auto result = preview_station_module_add(station_id, kind, slot_id);
    if (!result.success()) return result;
    *find_station(station_id) = *result.candidate;
    recompute_hash();
    return result;
}

RailStationModuleResult RailNetwork::preview_station_module_remove(
    RailStationId station_id, RailStationModuleId module_id) const {
    RailStationModuleResult result{};
    result.station_id = station_id;
    result.module_id = module_id;
    const auto* station = find_station(station_id);
    if (station == nullptr) {
        result.error = "station no longer exists";
        return result;
    }
    if (!rail_station_validate_modules(*station)) {
        result.status = RailStationModuleStatus::InvalidModuleState;
        result.error = "existing station module state is invalid";
        return result;
    }
    const auto found = std::find_if(station->modules.begin(), station->modules.end(),
        [module_id](const auto& module) { return module.id == module_id; });
    if (found == station->modules.end()) {
        result.status = RailStationModuleStatus::ModuleMissing;
        result.error = "station module no longer exists";
        return result;
    }
    auto candidate = *station;
    candidate.modules.erase(candidate.modules.begin() + (found - station->modules.begin()));
    result.candidate = std::move(candidate);
    result.status = RailStationModuleStatus::Valid;
    return result;
}

RailStationModuleResult RailNetwork::remove_station_module(
    RailStationId station_id, RailStationModuleId module_id) {
    auto result = preview_station_module_remove(station_id, module_id);
    if (!result.success()) return result;
    *find_station(station_id) = *result.candidate;
    recompute_hash();
    return result;
}

bool RailNetwork::set_station_document(RailStationId station_id,
    StationDocumentRevision document_revision) {
    auto* station = find_station(station_id);
    if (station == nullptr || !valid_station_document_revision(document_revision,
            station->elevation_mode) ||
        (document_revision.bound() && (station->platform_length_metres != 0.0 || !station->modules.empty()))) {
        return false;
    }
    if (station->document_revision == document_revision) return true;
    station->document_revision = document_revision;
    recompute_hash();
    return true;
}

RailDepotId RailNetwork::add_depot(double x, double z, const terrain::TerrainHeightfield& terrain,
    std::uint32_t trainset_capacity, double heading_radians) {
    const auto sample = terrain.sample_height(x, z);
    if (!sample || !std::isfinite(heading_radians)) return 0;
    const RailDepotId id = next_depot_id_++;
    RailDepot depot{};
    depot.id = id;
    depot.x = x;
    depot.z = z;
    depot.elevation = sample.height;
    depot.trainset_capacity = std::max(1U, trainset_capacity);
    depot.heading_radians = normalized_heading(heading_radians);
    depots_.push_back(std::move(depot));
    ensure_depot_topology();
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
    const auto track_count = rail_station_spec(*station).tracks;
    result.reserve(track_count * 2U);
    for (std::uint32_t track = 0U; track < track_count; ++track) {
        for (std::uint32_t end = 0U; end < 2U; ++end) {
            const auto point = station_port_point(*station, track, end, heading);
            result.push_back({station->id, topology.ports[track * 2U + end], track, end,
                point.x, point.z, station->elevation, station->elevation_mode});
        }
    }
    return result;
}

bool RailNetwork::is_station_topology_node(RailStationId station_id, RailNodeId node) const {
    const auto* station = find_station(station_id);
    return station != nullptr && node != 0U &&
        contains_topology_node(station_topology_nodes(nodes_, edges_, *station), node);
}

std::vector<RailStationStop> RailNetwork::station_stops(RailStationId station_id) const {
    const auto* station = find_station(station_id);
    if (station == nullptr) return {};
    const double heading = derived_station_heading_radians(nodes_, edges_, *station);
    const auto topology = station_topology_nodes(nodes_, edges_, *station);
    std::vector<RailStationStop> result;
    const auto track_count = rail_station_spec(*station).tracks;
    result.reserve(track_count);
    for (std::uint32_t track = 0U; track < track_count; ++track) {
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

bool RailNetwork::station_contains_point(RailStationId station_id,
    double x, double z, double padding) const noexcept {
    const auto* station = find_station(station_id);
    if (station == nullptr || !std::isfinite(x) || !std::isfinite(z) ||
        !std::isfinite(padding) || padding < 0.0) return false;
    const double heading = derived_station_heading_radians(nodes_, edges_, *station);
    return rail_station_site_contains_point(rail_station_site_layout(*station, heading), x, z, padding);
}

std::optional<RailStationStop> RailNetwork::station_stop(RailStationId station_id,
    std::uint32_t track_index) const {
    const auto* station = find_station(station_id);
    if (station == nullptr ||
        track_index >= rail_station_spec(*station).tracks) return std::nullopt;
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
    const auto* station = find_station(station_id);
    if (station == nullptr || end_index >= 2U ||
        track_index >= rail_station_spec(*station).tracks) return std::nullopt;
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
    const auto* station = find_station(station_id);
    if (station == nullptr || end_index >= 2U ||
        track_index >= rail_station_spec(*station).tracks) return std::nullopt;
    // Tracks are paired (0,1) and, at the central station, (2,3).  Double-track
    // construction therefore always follows the adjacent track in the same
    // throat instead of arbitrarily crossing the whole four-track station.
    return station_port(station_id, track_index ^ 1U, end_index);
}

std::optional<RailStationPort> RailNetwork::opposite_station_port(RailStationId station_id,
    std::uint32_t track_index, std::uint32_t end_index) const {
    return station_port(station_id, track_index, end_index == 0U ? 1U : 0U);
}

std::optional<RailStationPort> RailNetwork::parallel_station_port(
    const RailSnapTarget& target) const {
    if (target.kind != RailSnapKind::StationPort) return std::nullopt;
    const auto source = station_port(target.station_id, target.track_index, target.end_index);
    if (!source || source->node_id != target.node_id) return std::nullopt;
    return parallel_station_port(target.station_id, target.track_index, target.end_index);
}

std::optional<RailSnapTarget> RailNetwork::parallel_track_target(
    const RailSnapTarget& target, double nominal_spacing) const {
    if (!std::isfinite(nominal_spacing) || nominal_spacing <= 0.0) return std::nullopt;
    if (target.kind == RailSnapKind::StationPort) {
        const auto port = parallel_station_port(target);
        if (!port) return std::nullopt;
        return RailSnapTarget{RailSnapKind::StationPort, port->node_id, port->station_id,
            port->track_index, port->end_index, port->x, port->z, port->elevation,
            0.0, port->elevation_mode};
    }
    if (target.kind != RailSnapKind::Node && target.kind != RailSnapKind::EdgePoint)
        return std::nullopt;

    const RailNode* source_node = target.kind == RailSnapKind::Node ?
        find_node(target.node_id) : nullptr;
    const RailEdge* source_edge = target.kind == RailSnapKind::EdgePoint ?
        find_edge(target.edge_id) : nullptr;
    if ((target.kind == RailSnapKind::Node && source_node == nullptr) ||
        (target.kind == RailSnapKind::EdgePoint && (source_edge == nullptr ||
            !source_edge->enabled || source_edge->station_internal ||
            source_edge->elevation_mode != target.elevation_mode))) return std::nullopt;

    // A bundle endpoint has an authoritative partner even when the two
    // endpoint projections do not have the same longitudinal coordinate.
    if (source_node != nullptr) {
        for (const auto& bundle : bundles_) {
            if (bundle.lanes.size() != 2U) continue;
            for (std::size_t lane_index = 0; lane_index < 2U; ++lane_index) {
                const auto& lane = bundle.lanes[lane_index];
                if (lane.edges.empty()) continue;
                for (const bool at_start : {true, false}) {
                    const auto& endpoint = at_start ? lane.edges.front() : lane.edges.back();
                    const auto* endpoint_edge = find_edge(endpoint.edge_id);
                    if (!endpoint_edge) continue;
                    const auto endpoint_node = (at_start == endpoint.forward) ? endpoint_edge->from : endpoint_edge->to;
                    if (endpoint_node != source_node->id) continue;
                    const auto& other_lane = bundle.lanes[1U - lane_index];
                    if (other_lane.edges.empty()) return std::nullopt;
                    const auto& other_endpoint = at_start ? other_lane.edges.front() : other_lane.edges.back();
                    const auto* other_edge = find_edge(other_endpoint.edge_id);
                    if (!other_edge || !other_edge->enabled || other_edge->elevation_mode != target.elevation_mode)
                        return std::nullopt;
                    const auto other_id = (at_start == other_endpoint.forward) ? other_edge->from : other_edge->to;
                    const auto* other_node = find_node(other_id);
                    if (!other_node) return std::nullopt;
                    RailSnapTarget partner{};
                    partner.kind = RailSnapKind::Node; partner.node_id = other_id;
                    partner.x = other_node->x; partner.z = other_node->z;
                    partner.elevation = other_node->elevation; partner.elevation_mode = other_edge->elevation_mode;
                    partner.distance = std::hypot(partner.x - target.x, partner.z - target.z);
                    return partner;
                }
            }
        }
    }

    std::unordered_set<RailEdgeId> source_edges;
    double tangent_x = 0.0;
    double tangent_z = 0.0;
    const auto add_source_axis = [&](const RailEdge& edge) {
        const auto* from = find_node(edge.from);
        const auto* to = find_node(edge.to);
        if (from == nullptr || to == nullptr) return false;
        double dx = to->x - from->x;
        double dz = to->z - from->z;
        const double length = std::hypot(dx, dz);
        if (length <= 1.0e-8) return false;
        dx /= length;
        dz /= length;
        if (dx < -1.0e-9 || (std::abs(dx) <= 1.0e-9 && dz < 0.0)) {
            dx = -dx;
            dz = -dz;
        }
        tangent_x += dx;
        tangent_z += dz;
        source_edges.insert(edge.id);
        return true;
    };
    if (source_edge != nullptr) {
        if (!add_source_axis(*source_edge)) return std::nullopt;
    } else {
        for (const auto& edge : edges_) {
            if (!edge.enabled || edge.station_internal ||
                edge.elevation_mode != target.elevation_mode ||
                (edge.from != source_node->id && edge.to != source_node->id)) continue;
            (void)add_source_axis(edge);
        }
    }
    const double tangent_length = std::hypot(tangent_x, tangent_z);
    if (source_edges.empty() || tangent_length <= 1.0e-8) return std::nullopt;
    tangent_x /= tangent_length;
    tangent_z /= tangent_length;

    std::optional<RailSnapTarget> best;
    double best_spacing_error = std::numeric_limits<double>::infinity();
    for (const auto& edge : edges_) {
        if (!edge.enabled || edge.station_internal ||
            edge.elevation_mode != target.elevation_mode || source_edges.contains(edge.id)) continue;
        const auto* from = find_node(edge.from);
        const auto* to = find_node(edge.to);
        if (from == nullptr || to == nullptr) continue;
        const double dx = to->x - from->x;
        const double dz = to->z - from->z;
        const double length_squared = dx * dx + dz * dz;
        if (length_squared <= 1.0e-8) continue;
        const double length = std::sqrt(length_squared);
        if (std::abs((dx * tangent_x + dz * tangent_z) / length) < 0.965) continue;
        const double fraction = std::clamp(((target.x - from->x) * dx +
            (target.z - from->z) * dz) / length_squared, 0.0, 1.0);
        const double x = from->x + fraction * dx;
        const double z = from->z + fraction * dz;
        const double spacing = std::hypot(x - target.x, z - target.z);
        // Covers both the 4.4 m generic pair and the 3.1 m fixed station pair,
        // while rejecting an unrelated nearby line or the same split track.
        if (spacing < 2.4 || spacing > 5.8) continue;
        const double spacing_error = std::abs(spacing - nominal_spacing);
        if (best && spacing_error > best_spacing_error + 1.0e-9) continue;
        const bool at_from = fraction * length <= 0.15;
        const bool at_to = (1.0 - fraction) * length <= 0.15;
        RailSnapTarget candidate{};
        candidate.kind = at_from || at_to ? RailSnapKind::Node : RailSnapKind::EdgePoint;
        candidate.node_id = at_from ? from->id : at_to ? to->id : 0U;
        candidate.x = x;
        candidate.z = z;
        candidate.elevation = std::lerp(from->elevation, to->elevation, fraction);
        candidate.distance = spacing;
        candidate.elevation_mode = edge.elevation_mode;
        candidate.edge_id = candidate.kind == RailSnapKind::EdgePoint ? edge.id : 0U;
        if (!best || spacing_error + 1.0e-9 < best_spacing_error ||
            (std::abs(spacing_error - best_spacing_error) <= 1.0e-9 && edge.id < best->edge_id)) {
            best = candidate;
            best_spacing_error = spacing_error;
        }
    }
    return best;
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
            if (first.depot_id != second.depot_id) return first.depot_id < second.depot_id;
            if (first.edge_id != second.edge_id) return first.edge_id < second.edge_id;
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
    for (const auto& station : stations_) {
        const auto spec = rail_station_spec(station);
        const double outer_track_offset = std::abs(
            rail_station_track_offset(station.layout, spec.tracks - 1U));
        const double station_reach = std::hypot(spec.half_track_length +
            (station.layout == RailStationLayout::IslandTwoTrack ? 30.0 : 0.0),
            outer_track_offset) + station_topology_position_epsilon;
        if (station.elevation_mode != query.elevation_mode ||
            std::hypot(station.x - query.x, station.z - query.z) > query.radius + station_reach) continue;
        const double heading = derived_station_heading_radians(nodes_, edges_, station);
        const auto topology = station_topology_nodes(nodes_, edges_, station);
        for (const auto node : topology.ramp_nodes) if (node != 0U) reserved_station_nodes.insert(node);
        for (std::uint32_t track = 0U; track < spec.tracks; ++track) {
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
    std::unordered_set<RailNodeId> reserved_depot_nodes;
    if (query.include_nodes && query.elevation_mode == RailElevationMode::Surface) {
        for (const auto& depot : depots_) {
            if (!depot.enabled ||
                std::hypot(depot.x - query.x, depot.z - query.z) > query.radius) continue;
            const auto node_id = topology_node_at(nodes_, depot.x, depot.z, depot.elevation);
            if (node_id == 0U) continue;
            reserved_depot_nodes.insert(node_id);
            consider({RailSnapKind::DepotPort, node_id, 0U, 0U, 0U,
                depot.x, depot.z, depot.elevation, 0.0,
                RailElevationMode::Surface, depot.id});
        }
    }
    if (query.include_nodes) {
        for (const auto& node : nodes_) {
            if (reserved_station_nodes.contains(node.id) ||
                reserved_depot_nodes.contains(node.id)) continue;
            if (!node_supports_mode(edges_, node.id, query.elevation_mode)) continue;
            consider({RailSnapKind::Node, node.id, 0U, 0U, 0U, node.x, node.z, node.elevation,
                0.0, query.elevation_mode});
        }
        // Public rail edges are straight graph segments (curves are sampled
        // into several of them), so the closest point can be projected
        // exactly. Keep a short guard at both ends: within that distance the
        // existing Node target should win and we avoid creating tiny pieces.
        for (const auto& edge : edges_) {
            if (!edge.enabled || edge.station_internal ||
                edge.elevation_mode != query.elevation_mode) continue;
            const auto* from = find_node(edge.from);
            const auto* to = find_node(edge.to);
            if (from == nullptr || to == nullptr) continue;
            const double dx = to->x - from->x;
            const double dz = to->z - from->z;
            const double length_squared = dx * dx + dz * dz;
            if (length_squared <= 1.0e-8) continue;
            const double fraction = std::clamp(((query.x - from->x) * dx +
                (query.z - from->z) * dz) / length_squared, 0.0, 1.0);
            const double length = std::sqrt(length_squared);
            const double endpoint_guard = std::min(query.radius, 3.0);
            if (fraction * length <= endpoint_guard ||
                (1.0 - fraction) * length <= endpoint_guard) continue;
            const double x = from->x + dx * fraction;
            const double z = from->z + dz * fraction;
            const double elevation = std::lerp(from->elevation, to->elevation, fraction);
            consider({RailSnapKind::EdgePoint, 0U, 0U, 0U, 0U, x, z,
                elevation, 0.0, edge.elevation_mode, 0U, edge.id});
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
        const auto track_count = rail_station_spec(station).tracks;
        const double heading = derived_station_heading_radians(nodes_, edges_, station);
        auto topology = station_topology_nodes(nodes_, edges_, station);
        const auto ensure_node = [&](RailNodeId& node_id, const StationTopologyPoint& point) {
            if (node_id != 0U) return;
            node_id = allocate_node();
            nodes_.push_back({node_id, point.x, point.z, station.elevation});
        };
        for (std::uint32_t track = 0U; track < track_count; ++track) {
            for (std::uint32_t end = 0U; end < 2U; ++end)
                ensure_node(topology.ports[track * 2U + end],
                    station_port_point(station, track, end, heading));
            ensure_node(topology.stops[track], station_stop_point(station, track, heading));
            if (station.layout == RailStationLayout::IslandTwoTrack) {
                for (std::uint32_t end = 0U; end < 2U; ++end)
                    for (std::uint32_t sample = 1U; sample <= 6U; ++sample)
                        ensure_node(topology.ramp_nodes[(track * 2U + end) * 6U + sample - 1U],
                            station_ramp_point(station, track, end, sample, heading));
            }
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
        for (std::uint32_t track = 0U; track < track_count; ++track) {
            if (station.layout == RailStationLayout::IslandTwoTrack) {
                for (std::uint32_t end = 0U; end < 2U; ++end) {
                    RailNodeId previous = topology.ports[track * 2U + end];
                    for (std::uint32_t sample = 0U; sample < 6U; ++sample) {
                        const auto next = topology.ramp_nodes[(track * 2U + end) * 6U + sample];
                        ensure_internal_edge(previous, next, track);
                        previous = next;
                    }
                    ensure_internal_edge(previous, topology.stops[track], track);
                }
            } else {
                ensure_internal_edge(topology.ports[track * 2U], topology.stops[track], track);
                ensure_internal_edge(topology.stops[track], topology.ports[track * 2U + 1U], track);
            }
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
            for (std::uint32_t track = 0U; track < track_count; ++track) {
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

void RailNetwork::ensure_depot_topology() {
    std::vector<std::size_t> depot_order(depots_.size());
    for (std::size_t index = 0U; index < depot_order.size(); ++index)
        depot_order[index] = index;
    std::sort(depot_order.begin(), depot_order.end(), [this](std::size_t first,
            std::size_t second) {
        return depots_[first].id < depots_[second].id;
    });
    for (const auto depot_index : depot_order) {
        const auto& depot = depots_[depot_index];
        if (topology_node_at(nodes_, depot.x, depot.z, depot.elevation) != 0U)
            continue;
        while (find_node(next_node_id_) != nullptr) ++next_node_id_;
        nodes_.push_back({next_node_id_++, depot.x, depot.z, depot.elevation});
    }
}

RailBuildOperationId RailNetwork::allocate_build_operation_id() noexcept {
    if (next_build_operation_id_ == std::numeric_limits<RailBuildOperationId>::max()) return 0U;
    return next_build_operation_id_++;
}

const RailBundle* RailNetwork::bundle(RailBundleId id) const noexcept {
    return find_by_id(bundles_, id);
}

std::optional<std::vector<RailBundleLanePoint>> RailNetwork::resolve_bundle_station(
    RailBundleId id, double s) const {
    const auto* b = bundle(id);
    if (!b || !std::isfinite(s) || b->centreline.size() < 2U || b->lanes.empty()) return std::nullopt;
    double length = 0.0;
    for (std::size_t i = 1; i < b->centreline.size(); ++i) {
        length += std::hypot(b->centreline[i].x - b->centreline[i - 1].x,
            b->centreline[i].z - b->centreline[i - 1].z);
    }
    if (!std::isfinite(length) || s < 0.0 || s > length) return std::nullopt;

    std::vector<RailBundleLanePoint> points;
    points.reserve(b->lanes.size());
    for (const auto& lane : b->lanes) {
        const RailBundleEdge* selected = nullptr;
        std::size_t matches = 0;
        for (const auto& entry : lane.edges) {
            if (!std::isfinite(entry.s_begin) || !std::isfinite(entry.s_end) || entry.s_begin >= entry.s_end)
                return std::nullopt;
            if (s < entry.s_begin || s > entry.s_end) continue;
            if (++matches > 2U) return std::nullopt;
            if (selected) {
                // Only an exact shared endpoint of two intervals is unambiguous.
                if (!((selected->s_end == s && entry.s_begin == s) ||
                    (entry.s_end == s && selected->s_begin == s))) return std::nullopt;
                if (entry.edge_id < selected->edge_id) selected = &entry;
            } else selected = &entry;
        }
        if (!selected) return std::nullopt;
        const auto* edge = find_edge(selected->edge_id);
        if (!edge || !std::isfinite(edge->length) || edge->length <= 0.0) return std::nullopt;
        const auto* from = find_node(edge->from);
        const auto* to = find_node(edge->to);
        if (!from || !to) return std::nullopt;
        const double dx = to->x - from->x, dz = to->z - from->z;
        const double planar_length = std::hypot(dx, dz);
        if (!std::isfinite(planar_length) || planar_length <= 0.0) return std::nullopt;
        const double along = (s - selected->s_begin) / (selected->s_end - selected->s_begin);
        const double fraction = selected->forward ? along : 1.0 - along;
        const double direction = selected->forward ? 1.0 : -1.0;
        points.push_back({lane.lane_index, edge->id, fraction,
            std::lerp(from->x, to->x, fraction), std::lerp(from->z, to->z, fraction),
            direction * dx / planar_length, direction * dz / planar_length});
    }
    return points;
}

std::optional<RailBundleEnd> RailNetwork::find_bundle_end_at_node(RailNodeId node) const {
    if (!find_node(node)) return std::nullopt;
    const auto degree = [this](RailNodeId id) {
        return std::count_if(edges_.begin(), edges_.end(), [id](const auto& edge) {
            return edge.enabled && (edge.from == id || edge.to == id);
        });
    };
    if (degree(node) != 1) return std::nullopt;

    for (const auto& b : bundles_) {
        if (b.lanes.size() < 2U) continue;
        for (const bool at_start : {true, false}) {
            RailBundleEnd result{b.id, 0.0, at_start, {}, {}, 0.0, 0.0};
            double min_s = std::numeric_limits<double>::infinity();
            double max_s = -std::numeric_limits<double>::infinity();
            bool contains_node = false, valid = true;
            for (const auto& lane : b.lanes) {
                if (lane.edges.empty()) { valid = false; break; }
                const auto& entry = at_start ? lane.edges.front() : lane.edges.back();
                const double end_s = at_start ? entry.s_begin : entry.s_end;
                const auto* edge = find_edge(entry.edge_id);
                if (!std::isfinite(end_s) || !edge || !edge->enabled) { valid = false; break; }
                const auto* from = find_node(edge->from);
                const auto* to = find_node(edge->to);
                if (!from || !to) { valid = false; break; }
                const bool use_from = at_start == entry.forward;
                const auto* endpoint = use_from ? from : to;
                if (degree(endpoint->id) != 1) { valid = false; break; }
                const double dx = to->x - from->x, dz = to->z - from->z;
                const double length = std::hypot(dx, dz);
                if (!std::isfinite(length) || length <= 0.0) { valid = false; break; }
                const double direction = entry.forward ? 1.0 : -1.0;
                const double tx = direction * dx / length, tz = direction * dz / length;
                result.lanes.push_back({lane.lane_index, edge->id, use_from ? 0.0 : 1.0,
                    endpoint->x, endpoint->z, tx, tz});
                result.elevations.push_back(endpoint->elevation);
                result.s += end_s;
                min_s = std::min(min_s, end_s);
                max_s = std::max(max_s, end_s);
                result.outward_tangent_x += tx;
                result.outward_tangent_z += tz;
                contains_node = contains_node || endpoint->id == node;
            }
            if (!valid || !contains_node || max_s - min_s > 1.0e-3) continue;
            const double tangent_length = std::hypot(result.outward_tangent_x, result.outward_tangent_z);
            if (!std::isfinite(tangent_length) || tangent_length <= 1.0e-12) continue;
            const double outward = at_start ? -1.0 : 1.0;
            result.outward_tangent_x *= outward / tangent_length;
            result.outward_tangent_z *= outward / tangent_length;
            result.s /= static_cast<double>(b.lanes.size());
            return result;
        }
    }
    return std::nullopt;
}

RailBundleId RailNetwork::create_bundle(RailBuildOperationId operation,
    std::span<const RailAlignmentPoint> centreline, double spacing,
    const std::vector<std::vector<RailBundleEdge>>& edges_per_lane, std::string* error) {
    const auto fail = [&](const char* message) -> RailBundleId { if (error) *error = message; return 0U; };
    if (operation == 0U || operation >= next_build_operation_id_) return fail("invalid build operation id");
    if (next_bundle_id_ == std::numeric_limits<RailBundleId>::max()) return fail("bundle ids exhausted");
    if (edges_per_lane.empty() || edges_per_lane.size() > 4U) return fail("invalid lane count");
    if (centreline.size() < 2U || !std::isfinite(spacing) || spacing <= 0.0) return fail("invalid centreline or spacing");
    for (const auto& point : centreline) if (!std::isfinite(point.x) || !std::isfinite(point.z)) return fail("invalid centreline point");
    std::unordered_set<RailEdgeId> seen;
    for (const auto& lane : edges_per_lane) {
        if (lane.empty()) return fail("empty lane");
        double end = 0.0; bool first = true;
        for (const auto& entry : lane) {
            const auto* edge = find_edge(entry.edge_id);
            if (!edge || !edge->enabled || edge->station_internal || edge->bundle_id != 0U || !seen.insert(entry.edge_id).second)
                return fail("invalid or already bundled edge");
            if (!std::isfinite(entry.s_begin) || !std::isfinite(entry.s_end) || entry.s_begin >= entry.s_end ||
                (!first && std::abs(entry.s_begin - end) > 1.0e-7)) return fail("invalid lane interval");
            first = false; end = entry.s_end;
        }
    }
    RailBundle b{}; b.id = next_bundle_id_; b.build_operation_id = operation;
    b.centreline.assign(centreline.begin(), centreline.end()); b.spacing_metres = spacing;
    for (std::size_t i = 0; i < edges_per_lane.size(); ++i) {
        RailBundleLane lane{}; lane.lane_index = static_cast<std::uint8_t>(i);
        lane.lateral_offset_metres = (static_cast<double>(i) - (static_cast<double>(edges_per_lane.size()) - 1.0) / 2.0) * spacing;
        lane.edges = edges_per_lane[i]; b.lanes.push_back(std::move(lane));
    }
    bundles_.push_back(std::move(b));
    const auto id = next_bundle_id_++;
    for (std::size_t i = 0; i < edges_per_lane.size(); ++i) for (const auto& entry : edges_per_lane[i]) {
        auto* edge = find_edge(entry.edge_id); edge->bundle_id = id;
        edge->lane_index = static_cast<std::uint8_t>(i); edge->build_operation_id = operation;
    }
    if (error) error->clear(); recompute_hash(); return id;
}

bool RailNetwork::validate_bundles(std::string* error) const {
    const auto fail = [&](const char* message) { if (error) *error = message; return false; };
    std::unordered_set<RailBundleId> ids;
    std::unordered_set<RailEdgeId> seen;
    for (const auto& b : bundles_) {
        if (b.id == 0U || b.id >= next_bundle_id_ || !ids.insert(b.id).second) return fail("invalid bundle id");
        if (b.build_operation_id == 0U || b.build_operation_id >= next_build_operation_id_) return fail("invalid build operation id");
        if (b.lanes.empty() || b.lanes.size() > 4U || b.centreline.size() < 2U || !std::isfinite(b.spacing_metres) || b.spacing_metres <= 0.0) return fail("invalid bundle geometry");
        for (const auto& p : b.centreline) if (!std::isfinite(p.x) || !std::isfinite(p.z)) return fail("invalid centreline point");
        bool indices[4] = {};
        for (const auto& lane : b.lanes) {
            if (lane.lane_index >= 4U || indices[lane.lane_index] || lane.edges.empty() || !std::isfinite(lane.lateral_offset_metres)) return fail("invalid lane");
            indices[lane.lane_index] = true;
            double end = 0.0; bool first = true;
            for (const auto& entry : lane.edges) {
                const auto* edge = find_edge(entry.edge_id);
                if (!edge || !edge->enabled || edge->station_internal || !seen.insert(entry.edge_id).second || edge->bundle_id != b.id || edge->lane_index != lane.lane_index || edge->build_operation_id != b.build_operation_id) return fail("bundle edge mismatch");
                if (!std::isfinite(entry.s_begin) || !std::isfinite(entry.s_end) || entry.s_begin >= entry.s_end || (!first && std::abs(entry.s_begin - end) > 1.0e-7)) return fail("invalid lane interval");
                first = false; end = entry.s_end;
            }
        }
    }
    for (const auto& edge : edges_) {
        if (edge.bundle_id != 0U && !seen.contains(edge.id)) return fail("edge has no matching bundle");
        if (edge.bundle_id == 0U && (edge.lane_index != 0U || edge.build_operation_id != 0U)) return fail("unbundled edge has membership fields");
    }
    if (error) error->clear(); return true;
}

void RailNetwork::remove_bundle_edge(RailEdgeId id) {
    for (auto& b : bundles_) {
        for (auto& lane : b.lanes) {
            const auto it = std::find_if(lane.edges.begin(), lane.edges.end(), [id](const RailBundleEdge& e) { return e.edge_id == id; });
            if (it == lane.edges.end()) continue;
            // Keep a surviving prefix in place; close an interior gap when necessary.
            const double removed = it == lane.edges.begin() ? 0.0 : it->s_end - it->s_begin;
            const auto next = lane.edges.erase(it);
            for (auto rest = next; rest != lane.edges.end(); ++rest) { rest->s_begin -= removed; rest->s_end -= removed; }
        }
        std::erase_if(b.lanes, [](const RailBundleLane& lane) { return lane.edges.empty(); });
    }
    std::erase_if(bundles_, [](const RailBundle& b) { return b.lanes.empty(); });
}

RailNodeId RailNetwork::split_edge_at(RailEdgeId edge_id, double x, double z,
    RailConstructionEdgeRecord* record) {
    auto edge_iterator = std::find_if(edges_.begin(), edges_.end(), [edge_id](
        const RailEdge& edge) { return edge.id == edge_id; });
    if (edge_iterator == edges_.end() || !edge_iterator->enabled ||
        edge_iterator->station_internal) return 0U;
    const RailEdge original = *edge_iterator;
    const auto* from = find_node(original.from);
    const auto* to = find_node(original.to);
    if (from == nullptr || to == nullptr) return 0U;
    const double dx = to->x - from->x;
    const double dz = to->z - from->z;
    const double length_squared = dx * dx + dz * dz;
    if (length_squared <= 1.0e-8) return 0U;
    const double fraction = std::clamp(((x - from->x) * dx +
        (z - from->z) * dz) / length_squared, 0.0, 1.0);
    const double split_x = from->x + dx * fraction;
    const double split_z = from->z + dz * fraction;
    const double from_elevation = from->elevation;
    const double to_elevation = to->elevation;
    const double split_elevation = std::lerp(from_elevation, to_elevation, fraction);
    const double first_length = std::hypot(split_x - from->x, split_z - from->z);
    const double second_length = std::hypot(to->x - split_x, to->z - split_z);
    if (std::hypot(split_x - x, split_z - z) > station_topology_position_epsilon ||
        first_length < 0.5 || second_length < 0.5) return 0U;

    std::vector<RailServiceId> affected_services;
    for (const auto& service : services_) {
        if (std::find(service.route_edges.begin(), service.route_edges.end(), edge_id) !=
            service.route_edges.end()) affected_services.push_back(service.id);
    }

    while (find_node(next_node_id_) != nullptr) ++next_node_id_;
    const RailNodeId junction = next_node_id_++;
    nodes_.push_back({junction, split_x, split_z, split_elevation});

    edge_iterator->to = junction;
    edge_iterator->length = first_length;
    edge_iterator->maximum_grade = first_length > 0.0 ?
        std::abs(split_elevation - from_elevation) / first_length : 0.0;

    RailEdge second = original;
    while (find_edge(next_edge_id_) != nullptr) ++next_edge_id_;
    second.id = next_edge_id_++;
    second.from = junction;
    second.length = second_length;
    second.maximum_grade = second_length > 0.0 ?
        std::abs(to_elevation - split_elevation) / second_length : 0.0;
    edges_.push_back(second);
    if (record) {
        const auto it = record->lanes.find(edge_id);
        if (it != record->lanes.end()) record->lanes.emplace(second.id, it->second);
    }
    if (original.bundle_id != 0U) {
        auto* b = find_by_id(bundles_, original.bundle_id);
        if (b != nullptr) for (auto& lane : b->lanes) {
            for (auto it = lane.edges.begin(); it != lane.edges.end(); ++it) {
                if (it->edge_id != edge_id) continue;
                const auto old = *it;
                const double cut = std::lerp(old.s_begin, old.s_end,
                    old.forward ? fraction : 1.0 - fraction);
                RailBundleEdge first = old, latter = old;
                if (old.forward) { first.s_end = cut; latter.edge_id = second.id; latter.s_begin = cut; }
                else { first.edge_id = second.id; first.s_end = cut; latter.s_begin = cut; }
                *it = first;
                lane.edges.insert(it + 1, latter);
                break;
            }
        }
    }

    reroute_services_after_split(affected_services);
    return junction;
}

void RailNetwork::reroute_services_after_split(
    std::span<const RailServiceId> affected_services) {
    for (const auto service_id : affected_services) {
        auto* service = find_service(service_id);
        if (service == nullptr) continue;
        auto replacement = route_for_stop_points(service->stop_points, service->circular);
        if (!replacement.empty()) {
            service->route_edges = std::move(replacement);
        } else {
            service->route_edges.clear();
            service->state = RailOperatingState::Disconnected;
        }
    }
}

bool RailNetwork::remove_edge(RailEdgeId id) {
    const auto iterator = std::find_if(edges_.begin(), edges_.end(), [id](const RailEdge& edge) { return edge.id == id; });
    if (iterator == edges_.end()) return false;
    remove_bundle_edge(id);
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
    (void)repair_disconnected_services();
    recompute_hash();
    return true;
}

std::size_t RailNetwork::remove_track_section(RailEdgeId id, double edge_fraction) {
    const auto* selected = find_edge(id);
    if (selected == nullptr || !selected->enabled || selected->station_internal) return 0U;
    const auto elevation_mode = selected->elevation_mode;
    const RailBundleId bundle_id = selected->bundle_id;
    std::unordered_set<RailEdgeId> section{id};

    if (bundle_id != 0U) {
        const auto* selected_bundle = bundle(bundle_id);
        if (selected_bundle == nullptr) return 0U;
        // Boundaries on any lane apply to every lane, in centreline distance.
        double selected_s = 0.0;
        bool found_selected = false;
        std::vector<double> boundaries;
        for (const auto& lane : selected_bundle->lanes) {
            for (const auto& entry : lane.edges) {
                const auto* edge = find_edge(entry.edge_id);
                if (edge == nullptr) return 0U;
                if (entry.edge_id == id) {
                    const double fraction = std::isfinite(edge_fraction) ?
                        std::clamp(edge_fraction, 0.0, 1.0) : 0.5;
                    selected_s = std::lerp(entry.s_begin, entry.s_end,
                        entry.forward ? fraction : 1.0 - fraction);
                    selected_s = std::clamp(selected_s,
                        std::nextafter(entry.s_begin, entry.s_end),
                        std::nextafter(entry.s_end, entry.s_begin));
                    found_selected = true;
                }
                const auto boundary = [&](RailNodeId node_id) {
                    std::size_t degree = 0U;
                    bool outside = false;
                    for (const auto& incident : edges_) {
                        if (!incident.enabled || (incident.from != node_id && incident.to != node_id)) continue;
                        ++degree;
                        outside = outside || incident.bundle_id != bundle_id || incident.station_internal;
                    }
                    if (degree != 2U || outside) return true;
                    for (const auto& station : stations_) {
                        if (contains_topology_node(station_topology_nodes(nodes_, edges_, station), node_id))
                            return true;
                    }
                    return false;
                };
                if (boundary(entry.forward ? edge->from : edge->to)) boundaries.push_back(entry.s_begin);
                if (boundary(entry.forward ? edge->to : edge->from)) boundaries.push_back(entry.s_end);
            }
        }
        if (!found_selected) return 0U;
        double begin = -std::numeric_limits<double>::infinity();
        double end = std::numeric_limits<double>::infinity();
        for (const double boundary_s : boundaries) {
            if (boundary_s <= selected_s) begin = std::max(begin, boundary_s);
            else end = std::min(end, boundary_s);
        }

        // Splitting can fail for a very short edge. Restore all state in that case.
        const auto before_split = *this;
        for (const double cut : {begin, end}) {
            if (!std::isfinite(cut)) continue;
            const auto lanes = bundle(bundle_id)->lanes;
            for (const auto& lane : lanes) for (const auto& entry : lane.edges) {
                if (cut <= entry.s_begin + 1.0e-7 || cut >= entry.s_end - 1.0e-7) continue;
                const auto* edge = find_edge(entry.edge_id);
                const auto* from = edge ? find_node(edge->from) : nullptr;
                const auto* to = edge ? find_node(edge->to) : nullptr;
                if (from == nullptr || to == nullptr) { *this = before_split; return 0U; }
                double fraction = (cut - entry.s_begin) / (entry.s_end - entry.s_begin);
                if (!entry.forward) fraction = 1.0 - fraction;
                const double x = std::lerp(from->x, to->x, fraction);
                const double z = std::lerp(from->z, to->z, fraction);
                if (split_edge_at(entry.edge_id, x, z) == 0U) { *this = before_split; return 0U; }
            }
        }
        section.clear();
        for (const auto& lane : bundle(bundle_id)->lanes) for (const auto& entry : lane.edges) {
            if (entry.s_begin >= begin - 1.0e-7 && entry.s_end <= end + 1.0e-7)
                section.insert(entry.edge_id);
        }
    } else {
        const auto extend = [&](RailNodeId node_id, RailNodeId previous_node_id) {
            RailEdgeId previous_edge_id = id;
            while (true) {
                std::vector<const RailEdge*> incident;
                for (const auto& edge : edges_) {
                    if (edge.enabled && (edge.from == node_id || edge.to == node_id))
                        incident.push_back(&edge);
                }
                // Station topology and junctions are intentional deletion boundaries.
                if (incident.size() != 2U) break;
                const RailEdge* next = incident[0]->id == previous_edge_id ? incident[1] :
                    incident[1]->id == previous_edge_id ? incident[0] : nullptr;
                if (next == nullptr || next->station_internal ||
                    next->elevation_mode != elevation_mode || section.contains(next->id)) break;
                const auto next_node_id = next->from == node_id ? next->to : next->from;
                const auto* previous_node = find_node(previous_node_id);
                const auto* node = find_node(node_id);
                const auto* next_node = find_node(next_node_id);
                if (previous_node == nullptr || node == nullptr || next_node == nullptr) break;
                const double ax = node->x - previous_node->x;
                const double az = node->z - previous_node->z;
                const double bx = next_node->x - node->x;
                const double bz = next_node->z - node->z;
                const double divisor = std::hypot(ax, az) * std::hypot(bx, bz);
                if (divisor <= 1.0e-8 || (ax * bx + az * bz) / divisor < 0.94) break;
                section.insert(next->id);
                previous_node_id = node_id;
                node_id = next_node_id;
                previous_edge_id = next->id;
            }
        };
        extend(selected->from, selected->to);
        extend(selected->to, selected->from);
    }

    // Process each lane in distance order while the membership table is intact.
    std::vector<RailEdgeId> removal_order;
    if (bundle_id != 0U) {
        for (const auto& lane : bundle(bundle_id)->lanes) for (const auto& entry : lane.edges) {
            if (section.contains(entry.edge_id)) removal_order.push_back(entry.edge_id);
        }
    } else {
        removal_order.assign(section.begin(), section.end());
    }
    for (const auto edge_id : removal_order) remove_bundle_edge(edge_id);
    edges_.erase(std::remove_if(edges_.begin(), edges_.end(), [&](const RailEdge& edge) {
        return section.contains(edge.id);
    }), edges_.end());
    for (auto& service : services_) {
        const bool affected = std::any_of(service.route_edges.begin(), service.route_edges.end(),
            [&](RailEdgeId edge_id) { return section.contains(edge_id); });
        service.route_edges.erase(std::remove_if(service.route_edges.begin(), service.route_edges.end(),
            [&](RailEdgeId edge_id) { return section.contains(edge_id); }), service.route_edges.end());
        if (affected) service.state = RailOperatingState::Disconnected;
    }
    ensure_station_topology();
    recompute_connectivity();
    (void)repair_disconnected_services();
    recompute_hash();
    return section.size();
}

std::vector<RailEdgeId> RailNetwork::edges_in_build_operation(RailEdgeId id) const {
    const auto* selected = find_edge(id);
    if (selected == nullptr || !selected->enabled || selected->station_internal ||
        selected->build_operation_id == 0U) return {};
    std::vector<RailEdgeId> result;
    for (const auto& edge : edges_) {
        if (edge.enabled && !edge.station_internal &&
            edge.build_operation_id == selected->build_operation_id) result.push_back(edge.id);
    }
    return result;
}

std::size_t RailNetwork::remove_build_operation(RailEdgeId id) {
    const auto removal_order = edges_in_build_operation(id);
    if (removal_order.empty()) return 0U;
    const auto before = *this;
    const std::unordered_set<RailEdgeId> removed(removal_order.begin(), removal_order.end());
    std::unordered_set<RailNodeId> endpoints;
    for (const auto& edge : edges_) if (removed.contains(edge.id)) {
        endpoints.insert(edge.from);
        endpoints.insert(edge.to);
    }
    for (const auto edge_id : removal_order) remove_bundle_edge(edge_id);
    std::erase_if(edges_, [&](const RailEdge& edge) { return removed.contains(edge.id); });
    for (auto& service : services_) {
        const bool affected = std::any_of(service.route_edges.begin(), service.route_edges.end(),
            [&](RailEdgeId edge_id) { return removed.contains(edge_id); });
        std::erase_if(service.route_edges, [&](RailEdgeId edge_id) { return removed.contains(edge_id); });
        if (affected) service.state = RailOperatingState::Disconnected;
    }
    ensure_station_topology();
    std::unordered_set<RailNodeId> protected_nodes;
    for (const auto& edge : edges_) {
        protected_nodes.insert(edge.from);
        protected_nodes.insert(edge.to);
    }
    for (const auto& station : stations_) {
        const auto topology = station_topology_nodes(nodes_, edges_, station);
        for (const auto node_id : endpoints)
            if (contains_topology_node(topology, node_id)) protected_nodes.insert(node_id);
    }
    for (const auto& depot : depots_)
        protected_nodes.insert(topology_node_at(nodes_, depot.x, depot.z, depot.elevation));
    std::erase_if(nodes_, [&](const RailNode& node) {
        return endpoints.contains(node.id) && !protected_nodes.contains(node.id);
    });
    recompute_connectivity();
    (void)repair_disconnected_services();
    recompute_hash();
    if (!validate_bundles()) { *this = before; return 0U; }
    return removal_order.size();
}

bool RailNetwork::remove_station(RailStationId id) {
    const auto station = std::find_if(stations_.begin(), stations_.end(),
        [id](const RailStation& value) { return value.id == id; });
    if (station == stations_.end()) return false;
    const auto topology = station_topology_nodes(nodes_, edges_, *station);
    edges_.erase(std::remove_if(edges_.begin(), edges_.end(), [id](const RailEdge& edge) {
        return edge.station_internal && edge.station_id == id;
    }), edges_.end());
    services_.erase(std::remove_if(services_.begin(), services_.end(), [id](const RailService& service) {
        return std::find(service.stops.begin(), service.stops.end(), id) != service.stops.end();
    }), services_.end());
    recount_depot_trainsets();
    stations_.erase(station);
    const auto node_used = [this](RailNodeId node_id) {
        return std::any_of(edges_.begin(), edges_.end(), [node_id](const RailEdge& edge) {
            return edge.from == node_id || edge.to == node_id;
        });
    };
    nodes_.erase(std::remove_if(nodes_.begin(), nodes_.end(), [&](const RailNode& node) {
        return contains_topology_node(topology, node.id) && !node_used(node.id);
    }), nodes_.end());
    recompute_connectivity();
    recompute_hash();
    return true;
}

bool RailNetwork::remove_depot(RailDepotId id) {
    const auto depot = std::find_if(depots_.begin(), depots_.end(),
        [id](const RailDepot& value) { return value.id == id; });
    if (depot == depots_.end()) return false;
    const auto throat = topology_node_at(nodes_, depot->x, depot->z, depot->elevation);
    for (auto& service : services_) {
        if (service.depot_id != id) continue;
        service.depot_id = 0U;
        service.state = RailOperatingState::DepotUnavailable;
    }
    depots_.erase(depot);
    if (throat != 0U && !std::any_of(edges_.begin(), edges_.end(), [throat](const RailEdge& edge) {
            return edge.from == throat || edge.to == throat;
        })) {
        nodes_.erase(std::remove_if(nodes_.begin(), nodes_.end(), [throat](const RailNode& node) {
            return node.id == throat;
        }), nodes_.end());
    }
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
    service.id = id; service.line_id = id; service.name = std::move(name); service.type = type;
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

RailServiceId RailNetwork::create_circular_service(std::string name, RailServiceType type,
    std::span<const RailServiceStop> stops, std::span<const RailEdgeId> route_edges) {
    // The origin is implicit at the end of the cycle; a trailing copy (or a
    // same-station closing stop) would create a zero-length leg.
    if (stops.size() < 2U || stops.front().station_id == stops.back().station_id) return 0U;
    for (std::size_t index = 1U; index < stops.size(); ++index)
        if (stops[index - 1U].station_id == stops[index].station_id) return 0U;
    const auto id = create_service(std::move(name), type, stops, route_edges);
    auto* created = find_service(id);
    if (created == nullptr) return 0U;
    created->circular = true;
    recompute_hash();
    return id;
}

std::vector<RailEdgeId> RailNetwork::route_for_stop_points(
    std::span<const RailServiceStop> stops, bool circular) const {
    if (stops.size() < 2U) return {};
    std::vector<RailEdgeId> route;
    const auto legs = stops.size() - 1U + (circular ? 1U : 0U);
    for (std::size_t leg = 0U; leg < legs; ++leg) {
        const auto& from = stops[leg];
        const auto& to = stops[(leg + 1U) % stops.size()];
        auto path = route_between_stops(from, to);
        if (path.empty()) return {};
        route.insert(route.end(), path.begin(), path.end());
    }
    return route;
}

RailServiceId RailNetwork::duplicate_service(RailServiceId source_id) {
    const auto* source = find_service(source_id);
    if (source == nullptr || source->type == RailServiceType::Freight) return 0U;
    const auto copy = *source;
    const auto id = create_service(copy.name, RailServiceType::Custom, copy.stop_points,
        copy.route_edges);
    auto* created = find_service(id);
    if (created == nullptr) return 0U;
    created->line_id = copy.line_id == 0U ? copy.id : copy.line_id;
    created->circular = copy.circular;
    created->stopping_pattern = copy.stopping_pattern;
    created->fare = copy.fare;
    created->color_r = copy.color_r;
    created->color_g = copy.color_g;
    created->color_b = copy.color_b;
    created->vehicle_type = copy.vehicle_type;
    created->car_count = copy.car_count;
    created->motion = copy.motion;
    created->vehicle_capacity = copy.vehicle_capacity;
    created->vehicle_asset = copy.vehicle_asset;
    created->reservation_factor = copy.reservation_factor;
    {
        const auto line = created->line_id;
        const auto unused = [&](const std::string& label) {
            return std::none_of(services_.begin(), services_.end(), [&](const RailService& service) {
                return service.line_id == line && service.display_name == label;
            });
        };
        std::string label = copy.display_name.empty() ? std::string{} : copy.display_name + " (2)";
        if (label.empty() || label.size() > 96U || !unused(label)) {
            label.clear();
            for (std::size_t ordinal = 2U; ordinal <= services_.size() + 2U && label.empty(); ++ordinal) {
                auto candidate = "種別" + std::to_string(ordinal);
                if (unused(candidate)) label = std::move(candidate);
            }
        }
        created->display_name = std::move(label);
    }
    if (const auto* depot = find_depot(copy.depot_id); depot != nullptr && depot->enabled) {
        created->depot_id = depot->id;
        std::uint32_t used = 0U;
        for (const auto& candidate : services_)
            if (candidate.id != id && candidate.depot_id == depot->id) used += candidate.assigned_trainsets;
        const auto free = used >= depot->trainset_capacity ? 0U : depot->trainset_capacity - used;
        created->assigned_trainsets = std::min(copy.assigned_trainsets, free);
        recount_depot_trainsets();
    }
    recompute_hash();
    return id;
}

RailStopPlatformStatus RailNetwork::set_stop_platform(RailServiceId id,
    std::size_t stop_index, int delta) {
    auto* service = find_service(id);
    if (service == nullptr) return RailStopPlatformStatus::ServiceMissing;
    if (stop_index >= service->stop_points.size() ||
        service->stop_points.size() != service->stops.size()) return RailStopPlatformStatus::StopMissing;
    auto tracks = station_stops(service->stops[stop_index]);
    std::sort(tracks.begin(), tracks.end(), [](const RailStationStop& first, const RailStationStop& second) {
        return first.track_index < second.track_index;
    });
    if (tracks.size() < 2U || delta == 0) return RailStopPlatformStatus::NoRoutableTrack;
    const auto current = std::find_if(tracks.begin(), tracks.end(), [&](const RailStationStop& stop) {
        return stop.track_index == service->stop_points[stop_index].track_index;
    });
    const auto count = static_cast<std::ptrdiff_t>(tracks.size());
    const auto position = current == tracks.end() ? 0 : current - tracks.begin();
    const std::ptrdiff_t step = delta > 0 ? 1 : -1;
    for (std::ptrdiff_t offset = 1; offset < count; ++offset) {
        const auto candidate_index = ((position + step * offset) % count + count) % count;
        const auto& track = tracks[static_cast<std::size_t>(candidate_index)];
        auto candidate = service->stop_points;
        candidate[stop_index].station_id = track.station_id;
        candidate[stop_index].stop_node_id = track.node_id;
        candidate[stop_index].platform_index = 0U;
        candidate[stop_index].track_index = track.track_index;
        auto route = route_for_stop_points(candidate, service->circular);
        if (route.empty()) continue;
        service->stop_points = std::move(candidate);
        service->route_edges = std::move(route);
        service->timing_signature = 0U;
        recompute_hash();
        return RailStopPlatformStatus::Applied;
    }
    return RailStopPlatformStatus::NoRoutableTrack;
}

bool RailNetwork::set_station_stop(RailServiceId id, RailStationId station, bool stop) {
    auto* service = find_service(id);
    if (service == nullptr || service->stops.empty() ||
        std::find(service->stops.begin(), service->stops.end(), station) == service->stops.end())
        return false;
    if (!stop && service->circular && service->stops.front() == station) return false;
    auto candidate = service->stopping_pattern;
    for (std::size_t index = 0U; index < service->stops.size() && index < candidate.size(); ++index)
        if (service->stops[index] == station) candidate[index] = stop;
    if (std::count(candidate.begin(), candidate.end(), true) < 2) return false;
    if (service->circular && !candidate.front()) return false;
    service->stopping_pattern = std::move(candidate);
    service->timing_signature = 0U;
    if (stop && service->state == RailOperatingState::Active) {
        const auto* st = find_station(station);
        if (st != nullptr &&
            !(st->layout == RailStationLayout::LegacyCompact && st->platform_length_metres == 0.0) &&
            service->motion.train_length_metres > rail_station_spec(*st).platform_length + 1.0e-6) {
            service->state = RailOperatingState::Suspended;
        }
    }
    recompute_hash();
    return true;
}

RailServiceVehicleStatus RailNetwork::set_service_vehicle(RailServiceId id,
    std::string_view vehicle_type, std::uint32_t cars) {
    auto* service = find_service(id);
    if (service == nullptr) return RailServiceVehicleStatus::ServiceMissing;
    const auto* spec = find_rail_vehicle_type(vehicle_type);
    if (spec == nullptr) return RailServiceVehicleStatus::UnknownVehicleType;
    if (!rail_vehicle_supports_cars(*spec, cars)) return RailServiceVehicleStatus::UnsupportedCarCount;
    const auto motion = rail_vehicle_motion(*spec, cars);
    // The live fleet is rebound on the next synchronisation (positions reset
    // along the route). That is safe unless the formation no longer fits a
    // stopping platform, which would drop the running trains.
    if (service->state == RailOperatingState::Active) {
        for (std::size_t index = 0U; index < service->stops.size(); ++index) {
            if (index < service->stopping_pattern.size() && !service->stopping_pattern[index]) continue;
            const auto* station = find_station(service->stops[index]);
            if (station == nullptr ||
                (station->layout == RailStationLayout::LegacyCompact && station->platform_length_metres == 0.0))
                continue;
            if (motion.train_length_metres > rail_station_spec(*station).platform_length + 1.0e-6)
                return RailServiceVehicleStatus::PlatformTooShortWhileRunning;
        }
    }
    service->vehicle_type = std::string{spec->id};
    service->car_count = cars;
    service->motion = motion;
    service->vehicle_capacity = rail_vehicle_capacity(*spec, cars);
    service->timing_signature = 0U;
    recompute_hash();
    return RailServiceVehicleStatus::Applied;
}

bool RailNetwork::set_service_reservation_factor(RailServiceId id, std::uint32_t factor) {
    auto* service = find_service(id);
    if (service == nullptr) return false;
    service->reservation_factor = std::clamp(factor, minimum_rail_reservation_factor,
        maximum_rail_reservation_factor);
    recompute_hash();
    return true;
}

RailServiceId RailNetwork::create_service_variant(RailServiceId source_id,
    RailServiceType type) {
    const auto* source = find_service(source_id);
    if (source == nullptr || source->type == RailServiceType::Freight) return 0U;
    const auto line_id = source->line_id == 0U ? source->id : source->line_id;
    if (type != RailServiceType::Custom &&
        std::any_of(services_.begin(), services_.end(), [line_id, type](const RailService& service) {
            return service.line_id == line_id && service.type == type;
        })) return 0U;
    const auto name = source->name;
    const auto stops = source->stop_points;
    const auto route = source->route_edges;
    const auto fare = source->fare;
    const auto source_color = std::array{source->color_r, source->color_g, source->color_b};
    const bool circular = source->circular;
    const auto vehicle_type = source->vehicle_type;
    const auto car_count = source->car_count;
    const auto motion = source->motion;
    const auto vehicle_capacity = source->vehicle_capacity;
    const auto reservation_factor = source->reservation_factor;
    const auto id = create_service(name, type, stops, route);
    auto* created = find_service(id);
    if (created == nullptr) return 0U;
    created->line_id = line_id;
    created->fare = fare;
    created->circular = circular;
    created->reservation_factor = reservation_factor;
    if (type != RailServiceType::Freight) {
        created->vehicle_type = vehicle_type;
        created->car_count = car_count;
        created->motion = motion;
        created->vehicle_capacity = vehicle_capacity;
    }
    // Unlimited free-named types: give each new Custom column its own
    // ordinal label (種別N) instead of repeating the generic type name.
    if (type == RailServiceType::Custom) {
        const auto siblings = static_cast<std::size_t>(std::count_if(services_.begin(), services_.end(),
            [line_id](const RailService& service) { return service.line_id == line_id; }));
        for (std::size_t ordinal = siblings; ordinal <= siblings + services_.size(); ++ordinal) {
            auto label = "種別" + std::to_string(ordinal);
            if (std::none_of(services_.begin(), services_.end(), [&](const RailService& service) {
                    return service.line_id == line_id && service.display_name == label;
                })) {
                created->display_name = std::move(label);
                break;
            }
        }
    }
    if (type == RailServiceType::Custom) {
        created->color_r = source_color[0];
        created->color_g = source_color[1];
        created->color_b = source_color[2];
    }
    if (type == RailServiceType::Rapid || type == RailServiceType::Express) {
        std::fill(created->stopping_pattern.begin(), created->stopping_pattern.end(), false);
        created->stopping_pattern.front() = true;
        if (created->circular && created->stopping_pattern.size() >= 3U) {
            created->stopping_pattern[created->stopping_pattern.size() / 2U] = true;
        } else {
            created->stopping_pattern.back() = true;
        }
    }
    recompute_hash();
    return id;
}

bool RailNetwork::remove_service(RailServiceId id) {
    const auto before = services_.size();
    services_.erase(std::remove_if(services_.begin(), services_.end(),
        [id](const RailService& service) { return service.id == id; }), services_.end());
    if (services_.size() == before) return false;
    recount_depot_trainsets();
    recompute_hash();
    return true;
}

std::size_t RailNetwork::remove_line(std::uint64_t line_id) {
    if (line_id == 0U) return 0U;
    const auto before = services_.size();
    services_.erase(std::remove_if(services_.begin(), services_.end(),
        [line_id](const RailService& service) { return service.line_id == line_id; }), services_.end());
    const auto removed = before - services_.size();
    if (removed == 0U) return 0U;
    recount_depot_trainsets();
    recompute_hash();
    return removed;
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

std::optional<RailServiceStop> RailNetwork::preferred_service_stop(
    RailStationId station_id, const std::optional<RailServiceStop>& previous) const {
    if (previous && previous->station_id == station_id) return std::nullopt;
    const auto stops = station_stops(station_id);
    if (stops.empty()) return std::nullopt;
    std::optional<RailServiceStop> best;
    double best_length = std::numeric_limits<double>::infinity();
    for (const auto& stop : stops) {
        RailServiceStop candidate{};
        candidate.station_id = stop.station_id;
        candidate.stop_node_id = stop.node_id;
        candidate.track_index = stop.track_index;
        if (!previous) {
            if (!best || candidate.track_index < best->track_index ||
                (candidate.track_index == best->track_index &&
                    candidate.stop_node_id < best->stop_node_id)) best = candidate;
            continue;
        }
        const auto route = route_between_stops(*previous, candidate);
        if (route.empty()) continue;
        double route_length = 0.0;
        bool valid = true;
        for (const auto edge_id : route) {
            const auto* edge = find_edge(edge_id);
            if (edge == nullptr || !edge->enabled || !std::isfinite(edge->length)) {
                valid = false;
                break;
            }
            route_length += edge->length;
        }
        if (!valid) continue;
        if (!best || route_length + 1.0e-9 < best_length ||
            (std::abs(route_length - best_length) <= 1.0e-9 &&
                std::tie(candidate.track_index, candidate.stop_node_id) <
                std::tie(best->track_index, best->stop_node_id))) {
            best = candidate;
            best_length = route_length;
        }
    }
    return best;
}

bool RailNetwork::set_service_pattern(RailServiceId id, std::span<const bool> stopping_pattern) {
    auto* service = find_service(id);
    if (service == nullptr || stopping_pattern.size() != service->stops.size()) return false;
    if (std::count(stopping_pattern.begin(), stopping_pattern.end(), true) < 2) return false;
    // The origin of a circular service is its holding point: always a stop.
    if (service->circular && !stopping_pattern.front()) return false;
    service->stopping_pattern.assign(stopping_pattern.begin(), stopping_pattern.end());
    service->timing_signature = 0U;
    if (service->state == RailOperatingState::Active) {
        for (std::size_t index = 0U; index < stopping_pattern.size(); ++index) {
            if (!stopping_pattern[index]) continue;
            const auto* st = find_station(service->stops[index]);
            if (st != nullptr &&
                !(st->layout == RailStationLayout::LegacyCompact && st->platform_length_metres == 0.0) &&
                service->motion.train_length_metres > rail_station_spec(*st).platform_length + 1.0e-6) {
                service->state = RailOperatingState::Suspended;
                break;
            }
        }
    }
    recompute_hash();
    return true;
}

bool RailNetwork::set_service_pattern(RailServiceId id, std::span<const std::uint8_t> stopping_pattern) {
    auto* service = find_service(id);
    if (service == nullptr || stopping_pattern.size() != service->stops.size()) return false;
    std::vector<bool> candidate(stopping_pattern.size(), false);
    for (std::size_t index = 0; index < stopping_pattern.size(); ++index)
        candidate[index] = stopping_pattern[index] != 0U;
    if (std::count(candidate.begin(), candidate.end(), true) < 2) return false;
    if (service->circular && !candidate.front()) return false;
    service->stopping_pattern = std::move(candidate);
    service->timing_signature = 0U;
    if (service->state == RailOperatingState::Active) {
        for (std::size_t index = 0U; index < service->stopping_pattern.size(); ++index) {
            if (!service->stopping_pattern[index]) continue;
            const auto* st = find_station(service->stops[index]);
            if (st != nullptr &&
                !(st->layout == RailStationLayout::LegacyCompact && st->platform_length_metres == 0.0) &&
                service->motion.train_length_metres > rail_station_spec(*st).platform_length + 1.0e-6) {
                service->state = RailOperatingState::Suspended;
                break;
            }
        }
    }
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

bool RailNetwork::set_service_display_name(RailServiceId id, std::string name) {
    auto* service = find_service(id);
    const bool invalid_character = std::any_of(name.begin(), name.end(), [](unsigned char value) {
        return value < 0x20U || value == 0x7FU;
    });
    if (service == nullptr || name.empty() || name.size() > 96U || invalid_character) return false;
    service->display_name = std::move(name);
    recompute_hash();
    return true;
}

bool RailNetwork::set_service_color(RailServiceId id, double red, double green, double blue) {
    auto* service = find_service(id);
    if (service == nullptr || !std::isfinite(red) || !std::isfinite(green) ||
        !std::isfinite(blue) || red < 0.0 || red > 1.0 || green < 0.0 ||
        green > 1.0 || blue < 0.0 || blue > 1.0) return false;
    service->color_r = red;
    service->color_g = green;
    service->color_b = blue;
    recompute_hash();
    return true;
}

bool RailNetwork::set_line_name(std::uint64_t line_id, std::string name) {
    const bool invalid_character = std::any_of(name.begin(), name.end(), [](unsigned char value) {
        return value < 0x20U || value == 0x7FU;
    });
    if (line_id == 0U || name.empty() || name.size() > 96U || invalid_character) return false;
    bool changed = false;
    for (auto& service : services_) {
        if (service.line_id != line_id) continue;
        service.name = name;
        changed = true;
    }
    if (changed) recompute_hash();
    return changed;
}

bool RailNetwork::set_service_fare(RailServiceId id, double fare) {
    auto* service = find_service(id);
    if (service == nullptr || !std::isfinite(fare) || fare < 0.0 || fare > 50.0)
        return false;
    service->fare = std::round(fare * 100.0) / 100.0;
    recompute_hash();
    return true;
}

bool RailNetwork::assign_depot(RailServiceId id, RailDepotId depot) {
    auto* service = find_service(id);
    auto* target = find_depot(depot);
    if (service == nullptr || target == nullptr || !target->enabled) return false;
    service->depot_id = depot;
    if (service->state == RailOperatingState::DepotUnavailable) service->state = RailOperatingState::Suspended;
    recount_depot_trainsets();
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
    depot->assigned_trainsets = other + trainsets;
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

std::string_view rail_service_opening_status_message(
    RailServiceOpeningStatus status) noexcept {
    switch (status) {
    case RailServiceOpeningStatus::Ready:
        return "The service is ready to operate.";
    case RailServiceOpeningStatus::ServiceMissing:
        return "The selected rail service does not exist.";
    case RailServiceOpeningStatus::StopsInvalid:
        return "The service needs at least two valid station stops.";
    case RailServiceOpeningStatus::RouteMissing:
        return "No connected track route exists between the selected stops.";
    case RailServiceOpeningStatus::RouteEdgeMissing:
        return "The route references track that has been removed; reconnect the stops.";
    case RailServiceOpeningStatus::RouteEdgeDisabled:
        return "A route segment is disabled; repair or replace that track.";
    case RailServiceOpeningStatus::RouteDisconnected:
        return "The ordered route is disconnected from a selected station platform.";
    case RailServiceOpeningStatus::RouteTooComplex:
        return "The route contains too many track segments; simplify the alignment.";
    case RailServiceOpeningStatus::DepotMissing:
        return "Assign a rail depot to this service.";
    case RailServiceOpeningStatus::DepotDisabled:
        return "The assigned rail depot is unavailable.";
    case RailServiceOpeningStatus::DepotDisconnected:
        return "Connect the assigned depot throat to surface track.";
    case RailServiceOpeningStatus::NoTrainsets:
        return "Assign at least one trainset to this service.";
    case RailServiceOpeningStatus::TooManyTrainsets:
        return "The requested trainsets exceed the supported service limit.";
    case RailServiceOpeningStatus::PlatformTooShortForFormation:
        return "The train formation is longer than a station platform on this service.";
    case RailServiceOpeningStatus::RouteTooShortForFormation:
        return "The route is too short for the assigned trainsets and safe separation.";
    case RailServiceOpeningStatus::InvalidFormation:
        return "The selected train formation has invalid operating specifications.";
    }
    return "The service cannot be opened.";
}

bool adopt_catalog_vehicle_for_motion(RailService& service) noexcept {
    for (const auto& spec : rail_vehicle_types()) {
        for (const auto cars : spec.car_counts) {
            const auto candidate = rail_vehicle_motion(spec, cars);
            if (std::abs(candidate.train_length_metres - service.motion.train_length_metres) < 1.0e-6 &&
                std::abs(candidate.maximum_speed_kmh - service.motion.maximum_speed_kmh) < 1.0e-9) {
                try {
                    service.vehicle_type = std::string{spec.id};
                } catch (...) {
                    return false;
                }
                service.car_count = cars;
                return true;
            }
        }
    }
    return false;
}

RailServiceIssueText rail_service_issue_text(RailServiceOpeningStatus status) noexcept {
    const auto en = rail_service_opening_status_message(status);
    switch (status) {
    case RailServiceOpeningStatus::Ready:
        return {"Ready", "運行できます。", en};
    case RailServiceOpeningStatus::DepotMissing:
    case RailServiceOpeningStatus::DepotDisabled:
    case RailServiceOpeningStatus::DepotDisconnected:
        return {"NoDepot", "線路につながった車両基地がありません。", en};
    case RailServiceOpeningStatus::RouteMissing:
    case RailServiceOpeningStatus::RouteEdgeMissing:
    case RailServiceOpeningStatus::RouteEdgeDisabled:
    case RailServiceOpeningStatus::RouteDisconnected:
    case RailServiceOpeningStatus::RouteTooComplex:
        return {"Unroutable", "停車点の間を線路でつなげません。", en};
    case RailServiceOpeningStatus::PlatformTooShortForFormation:
        return {"PlatformTooShortForFormation", "編成より短いホームに停車します。", en};
    case RailServiceOpeningStatus::RouteTooShortForFormation:
        return {"RouteTooShortForFormation", "路線が短く、この運用数を安全に走らせられません。", en};
    case RailServiceOpeningStatus::StopsInvalid:
        return {"StopsInvalid", "停車駅が2駅以上必要です。", en};
    case RailServiceOpeningStatus::TooManyTrainsets:
        return {"TooManyTrainsets", "運用数が上限を超えています。", en};
    case RailServiceOpeningStatus::InvalidFormation:
        return {"InvalidFormation", "車両の性能設定が不正です。", en};
    case RailServiceOpeningStatus::NoTrainsets:
        return {"NoTrainsets", "運用数が0です。", en};
    case RailServiceOpeningStatus::ServiceMissing:
        break;
    }
    return {"ServiceMissing", "この種別は存在しません。", en};
}

RailServiceOpeningResult RailNetwork::service_opening_status(
    RailServiceId id, std::uint32_t trainsets_override) const {
    RailServiceOpeningResult result{};
    result.service_id = id;
    const auto* service = find_service(id);
    if (service == nullptr) return result;
    const auto trainsets = trainsets_override != 0U ? trainsets_override : service->assigned_trainsets;
    if (service->stops.size() < 2U ||
        service->stop_points.size() != service->stops.size() ||
        service->stopping_pattern.size() != service->stops.size() ||
        std::count(service->stopping_pattern.begin(),
            service->stopping_pattern.end(), true) < 2) {
        result.status = RailServiceOpeningStatus::StopsInvalid;
        return result;
    }
    if (service->route_edges.empty()) {
        result.status = RailServiceOpeningStatus::RouteMissing;
        return result;
    }
    const auto* depot = find_depot(service->depot_id);
    // A route-sheet probe (trainsets_override) of a type that has no depot yet
    // uses any connected depot: commissioning assigns one automatically.
    if (depot == nullptr && service->depot_id == 0U && trainsets_override != 0U) {
        auto usable = std::find_if(depots_.begin(), depots_.end(), [this, service](const RailDepot& candidate) {
            return candidate.enabled && depot_reaches_route(candidate.id, service->route_edges);
        });
        if (usable == depots_.end()) {
            usable = std::find_if(depots_.begin(), depots_.end(), [this](const RailDepot& candidate) {
                return candidate.enabled && depot_has_physical_connection(candidate.id);
            });
        }
        if (usable != depots_.end()) depot = &*usable;
    }
    if (depot == nullptr) {
        result.status = RailServiceOpeningStatus::DepotMissing;
        return result;
    }
    if (!depot->enabled) {
        result.status = RailServiceOpeningStatus::DepotDisabled;
        return result;
    }
    if (!depot_reaches_route(depot->id, service->route_edges)) {
        result.status = RailServiceOpeningStatus::DepotDisconnected;
        return result;
    }
    if (trainsets == 0U) {
        result.status = RailServiceOpeningStatus::NoTrainsets;
        return result;
    }
    for (std::size_t index = 0U; index < service->stops.size(); ++index) {
        const auto station_id = service->stops[index];
        const auto* station = find_station(station_id);
        if (station == nullptr) {
            result.status = RailServiceOpeningStatus::StopsInvalid;
            result.station_id = station_id;
            return result;
        }
        if (!service->stopping_pattern[index]) continue;
        if (station->layout == RailStationLayout::LegacyCompact &&
            station->platform_length_metres == 0.0) continue;
        const auto platform_length = rail_station_spec(*station).platform_length;
        if (service->motion.train_length_metres > platform_length + 1.0e-6) {
            result.status = RailServiceOpeningStatus::PlatformTooShortForFormation;
            result.station_id = station_id;
            result.available_metres = platform_length;
            result.required_metres = service->motion.train_length_metres;
            return result;
        }
    }

    RailVehicleRuntime preflight;
    const auto binding = preflight.bind_service(*this, service->id,
        service->motion, trainsets);
    result.edge_id = binding.edge_id;
    switch (binding.status) {
    case RailVehicleBindStatus::Valid:
        result.status = RailServiceOpeningStatus::Ready;
        break;
    case RailVehicleBindStatus::ServiceHasNoRoute:
        result.status = RailServiceOpeningStatus::RouteMissing;
        break;
    case RailVehicleBindStatus::MissingRouteEdge:
        result.status = RailServiceOpeningStatus::RouteEdgeMissing;
        break;
    case RailVehicleBindStatus::DisabledRouteEdge:
        result.status = RailServiceOpeningStatus::RouteEdgeDisabled;
        break;
    case RailVehicleBindStatus::RouteDisconnected:
    case RailVehicleBindStatus::MissingRouteNode:
    case RailVehicleBindStatus::InvalidRouteGeometry:
        result.status = RailServiceOpeningStatus::RouteDisconnected;
        break;
    case RailVehicleBindStatus::NoTrainsets:
        result.status = RailServiceOpeningStatus::NoTrainsets;
        break;
    case RailVehicleBindStatus::TooManyTrainsets:
        result.status = RailServiceOpeningStatus::TooManyTrainsets;
        break;
    case RailVehicleBindStatus::TooManyRouteEdges:
        result.status = RailServiceOpeningStatus::RouteTooComplex;
        break;
    case RailVehicleBindStatus::InsufficientBlockCapacity:
        result.status = RailServiceOpeningStatus::RouteTooShortForFormation;
        break;
    case RailVehicleBindStatus::PlatformTooShortForFormation:
        result.status = RailServiceOpeningStatus::PlatformTooShortForFormation;
        result.station_id = binding.station_id;
        result.required_metres = binding.required_metres;
        result.available_metres = binding.available_metres;
        break;
    case RailVehicleBindStatus::InvalidMotionSpec:
    case RailVehicleBindStatus::InvalidRuntimeConfig:
        result.status = RailServiceOpeningStatus::InvalidFormation;
        break;
    case RailVehicleBindStatus::InvalidStoppingPattern:
        result.status = RailServiceOpeningStatus::StopsInvalid;
        break;
    case RailVehicleBindStatus::ServiceMissing:
        result.status = RailServiceOpeningStatus::ServiceMissing;
        break;
    }
    return result;
}

std::size_t RailNetwork::repair_disconnected_services() {
    std::size_t repaired = 0U;
    for (auto& service : services_) {
        if (service.state != RailOperatingState::Disconnected ||
            service.stop_points.size() < 2U) continue;
        auto replacement = route_for_stop_points(service.stop_points, service.circular);
        if (replacement.empty()) continue;
        service.route_edges = std::move(replacement);
        service.timing_signature = 0U;
        service.state = RailOperatingState::Suspended;
        ++repaired;
    }
    if (repaired != 0U) recompute_hash();
    return repaired;
}

bool RailNetwork::set_service_state(RailServiceId id, RailOperatingState state) {
    auto* service = find_service(id);
    if (service == nullptr) return false;
    if (state == RailOperatingState::Active &&
        (service->depot_id == 0U || service->assigned_trainsets == 0U ||
         !depot_reaches_route(service->depot_id, service->route_edges))) return false;
    service->state = state;
    recompute_hash();
    return true;
}

bool RailNetwork::set_service_formation(RailServiceId id, RailVehicleMotionSpec motion, std::uint32_t capacity) {
    auto* service = find_service(id);
    if (!service || capacity == 0 || !std::isfinite(motion.train_length_metres) || motion.train_length_metres <= 0 ||
        !std::isfinite(motion.maximum_speed_kmh) || motion.maximum_speed_kmh <= 0 ||
        !std::isfinite(motion.acceleration_metres_per_second_squared) || motion.acceleration_metres_per_second_squared <= 0 ||
        !std::isfinite(motion.deceleration_metres_per_second_squared) || motion.deceleration_metres_per_second_squared <= 0) return false;
    if (service->vehicle_capacity == capacity &&
        service->motion.train_length_metres == motion.train_length_metres && service->motion.maximum_speed_kmh == motion.maximum_speed_kmh &&
        service->motion.acceleration_metres_per_second_squared == motion.acceleration_metres_per_second_squared &&
        service->motion.deceleration_metres_per_second_squared == motion.deceleration_metres_per_second_squared) return true;
    service->motion = motion;
    service->vehicle_capacity = capacity;
    service->timing_signature = 0;
    // A raw formation that is exactly a catalog formation adopts that vehicle
    // so the route sheet and renderer agree; other (authored) motions keep
    // the previous catalog identity with their own physical length.
    (void)adopt_catalog_vehicle_for_motion(*service);
    recompute_hash();
    return true;
}

void RailNetwork::tick(std::uint64_t tick) {
    const auto start = std::chrono::steady_clock::now();
    const auto previous_demand_metrics = metrics_;
    metrics_ = {};
    metrics_.tick = tick;
    double total_wait = 0.0, total_travel = 0.0, total_boardings = 0.0, total_capacity = 0.0, active_frequency = 0.0;
    std::size_t active_count = 0;
    for (auto& edge : edges_) edge.service_usage = 0.0;

    // Geometry only: operating statistics must not invalidate cached timings.
    std::uint64_t geometry = 1;
    for (const auto& node : nodes_) {
        geometry = mix(geometry, node.id); geometry = mix(geometry, double_bits(node.x));
        geometry = mix(geometry, double_bits(node.z)); geometry = mix(geometry, double_bits(node.elevation));
    }
    for (const auto& edge : edges_) {
        geometry = mix(geometry, edge.id); geometry = mix(geometry, edge.from); geometry = mix(geometry, edge.to);
        geometry = mix(geometry, edge.enabled); geometry = mix(geometry, double_bits(edge.length));
        geometry = mix(geometry, double_bits(edge.maximum_speed_kmh));
    }
    RailVehicleRuntime planner;
    // Pass 1: connectivity and (cached) free-running timing per service.
    std::vector<double> route_capacity(services_.size(), 0.0);
    std::vector<std::uint8_t> timed(services_.size(), 0U);
    for (std::size_t service_index = 0U; service_index < services_.size(); ++service_index) {
        auto& service = services_[service_index];
        if (service.state != RailOperatingState::Active) { service.ridership_per_hour = service.load_factor = service.capacity_per_hour = service.frequency_per_hour = service.operating_cost_per_hour = service.headway_minutes = service.waiting_time_minutes = 0.0; continue; }
        const auto* depot = find_depot(service.depot_id);
        const bool connected = depot != nullptr && depot->enabled &&
            depot_has_physical_connection(service.depot_id) && !service.route_edges.empty() &&
            std::all_of(service.route_edges.begin(), service.route_edges.end(), [this](RailEdgeId id) {
                const auto* edge = find_edge(id); return edge != nullptr && edge->enabled;
            }) && depot_reaches_route(service.depot_id, service.route_edges);
        if (!connected) { service.frequency_per_hour = service.capacity_per_hour = service.ridership_per_hour = service.load_factor = service.operating_cost_per_hour = service.headway_minutes = service.waiting_time_minutes = 0.0; service.state = depot == nullptr || !depot->enabled ? RailOperatingState::DepotUnavailable : RailOperatingState::Disconnected; continue; }
        double capacity = std::numeric_limits<double>::max();
        for (const auto edge_id : service.route_edges) {
            auto* edge = find_edge(edge_id);
            capacity = std::min(capacity, edge->capacity_paths_per_hour);
            edge->service_usage += 1.0;
        }
        route_capacity[service_index] = capacity;
        auto signature = geometry;
        for (auto edge : service.route_edges) signature = mix(signature, edge);
        for (auto stop : service.stops) signature = mix(signature, stop);
        for (const auto& stop : service.stop_points) { signature = mix(signature, stop.stop_node_id); signature = mix(signature, stop.track_index); }
        for (auto stop : service.stopping_pattern) signature = mix(signature, stop);
        signature = mix(signature, double_bits(service.motion.train_length_metres));
        signature = mix(signature, double_bits(service.motion.maximum_speed_kmh));
        signature = mix(signature, double_bits(service.motion.acceleration_metres_per_second_squared));
        signature = mix(signature, double_bits(service.motion.deceleration_metres_per_second_squared));
        if (service.circular) signature = mix(signature, 0x434952434CULL);
        if (service.timing_signature != signature) {
            const auto timing = planner.estimate_service_timing(*this, service.id, service.motion);
            service.timing_signature = signature;
            service.cycle_time_minutes = timing.valid ? timing.cycle_minutes : 0.0;
            service.running_minutes = timing.running_minutes;
            service.intermediate_dwell_minutes = timing.dwell_minutes;
            service.turnaround_minutes = timing.turnaround_minutes;
            service.journey_minutes = timing.journey_minutes;
            service.forward_arrivals = timing.forward_arrivals;
            service.backward_arrivals = timing.backward_arrivals;
        }
        if (service.cycle_time_minutes <= 0.0) {
            service.frequency_per_hour = service.capacity_per_hour = service.ridership_per_hour = service.load_factor = 0.0;
            service.headway_minutes = service.waiting_time_minutes = 0.0;
            continue;
        }
        timed[service_index] = 1U;
    }
    // Pass 2, track reservation factor (線路確保係数): when the services
    // sharing an edge want more paths than it offers, its capacity is divided
    // by weighted max-min fair share (weight = reservation_factor). Each
    // service is then capped by its smallest share along its route. An edge
    // with spare capacity caps nothing beyond the single-service limit.
    std::vector<double> desired_frequency(services_.size(), 0.0);
    std::unordered_map<RailEdgeId, std::vector<std::size_t>> edge_users;
    for (std::size_t index = 0U; index < services_.size(); ++index) {
        if (timed[index] == 0U || services_[index].assigned_trainsets == 0U) continue;
        bool legacy_compact_zero = false;
        for (const auto stop_id : services_[index].stops) {
            const auto* st = find_station(stop_id);
            if (st != nullptr && st->layout == RailStationLayout::LegacyCompact &&
                st->platform_length_metres == 0.0) {
                legacy_compact_zero = true;
                break;
            }
        }
        double route_length = 0.0;
        for (const auto edge_id : services_[index].route_edges) {
            if (const auto* edge = find_edge(edge_id)) route_length += edge->length;
        }
        const double req_interval = std::max(1.0,
            services_[index].motion.train_length_metres +
            RailVehicleRuntimeConfig{}.minimum_train_separation_metres);
        const std::uint32_t max_per_dir = std::max<std::uint32_t>(1U,
            static_cast<std::uint32_t>(std::floor((route_length + 1.0e-6) / req_interval)));
        const std::uint32_t max_bindable = services_[index].circular ? max_per_dir : max_per_dir * 2U;
        const std::uint32_t effective_trainsets = legacy_compact_zero ?
            services_[index].assigned_trainsets :
            std::min(services_[index].assigned_trainsets, max_bindable);
        desired_frequency[index] = std::min(route_capacity[index],
            60.0 / services_[index].cycle_time_minutes * effective_trainsets);
        auto unique_edges = services_[index].route_edges;
        std::sort(unique_edges.begin(), unique_edges.end());
        unique_edges.erase(std::unique(unique_edges.begin(), unique_edges.end()), unique_edges.end());
        for (const auto edge_id : unique_edges) edge_users[edge_id].push_back(index);
    }
    std::vector<double> shared_cap(services_.size(), std::numeric_limits<double>::max());
    for (const auto& [edge_id, users] : edge_users) {
        if (users.size() < 2U) continue;
        const auto* edge = find_edge(edge_id);
        if (edge == nullptr) continue;
        double total = 0.0;
        for (const auto index : users) total += desired_frequency[index];
        double remaining = edge->capacity_paths_per_hour;
        if (total <= remaining + 1.0e-9) continue;
        std::vector<std::uint8_t> settled(users.size(), 0U);
        const auto weight_of = [this](std::size_t index) {
            return static_cast<double>(std::clamp(services_[index].reservation_factor,
                minimum_rail_reservation_factor, maximum_rail_reservation_factor));
        };
        for (std::size_t round = 0U; round <= users.size(); ++round) {
            double weights = 0.0;
            for (std::size_t i = 0U; i < users.size(); ++i)
                if (settled[i] == 0U) weights += weight_of(users[i]);
            if (weights <= 0.0) break;
            const double unit = std::max(0.0, remaining) / weights;
            bool saturated_any = false;
            for (std::size_t i = 0U; i < users.size(); ++i) {
                if (settled[i] != 0U || desired_frequency[users[i]] > weight_of(users[i]) * unit + 1.0e-12)
                    continue;
                settled[i] = 1U;
                remaining -= desired_frequency[users[i]];
                saturated_any = true;
            }
            if (saturated_any) continue;
            for (std::size_t i = 0U; i < users.size(); ++i) {
                if (settled[i] != 0U) continue;
                auto& cap = shared_cap[users[i]];
                cap = std::min(cap, weight_of(users[i]) * unit);
            }
            break;
        }
    }
    // Pass 3: operating statistics from the granted frequency.
    for (std::size_t service_index = 0U; service_index < services_.size(); ++service_index) {
        if (timed[service_index] == 0U) continue;
        auto& service = services_[service_index];
        service.frequency_per_hour = service.assigned_trainsets > 0U ?
            std::min(desired_frequency[service_index], shared_cap[service_index]) : 0.0;
        service.headway_minutes = service.frequency_per_hour > 0.0 ? 60.0 / service.frequency_per_hour : 0.0;
        service.capacity_per_hour = service.frequency_per_hour * service.vehicle_capacity;
        service.waiting_time_minutes = service.frequency_per_hour > 0.0 ? service.headway_minutes * 0.5 : 60.0;
        service.load_factor = service.capacity_per_hour > 0.0 ? service.ridership_per_hour / service.capacity_per_hour : 0.0;
        service.operating_cost_per_hour = economy::hourly_from_monthly(
            service.assigned_trainsets * rail_economy_calibration.trainset_upkeep_per_month) +
            service.frequency_per_hour * rail_economy_calibration.cost_per_departure;
        metrics_.passenger_trips += static_cast<std::uint64_t>(std::max(0.0, service.ridership_per_hour));
        total_wait += service.waiting_time_minutes * service.ridership_per_hour;
        total_travel += service.journey_minutes * service.ridership_per_hour;
        total_boardings += service.ridership_per_hour;
        total_capacity += service.capacity_per_hour;
        active_frequency += service.frequency_per_hour; ++active_count;
        if (service.load_factor > 1.0) ++metrics_.overloaded_services;
    }
    for (auto& edge : edges_) {
        edge.volume_capacity_ratio = edge.capacity_paths_per_hour > 0.0 ? edge.service_usage / edge.capacity_paths_per_hour : 0.0;
        if (edge.volume_capacity_ratio > 1.0) ++metrics_.congested_edges;
    }
    for (const auto& station : stations_) if (station.usage > station.passenger_capacity) ++metrics_.overloaded_stations;
    metrics_.mean_headway_minutes = active_count > 0U ? 60.0 * static_cast<double>(active_count) / std::max(0.01, active_frequency) : 0.0;
    metrics_.mean_waiting_time_minutes = total_boardings > 0.0 ? total_wait / total_boardings : 0.0;
    metrics_.mean_travel_time_minutes = total_boardings > 0.0 ? total_travel / total_boardings : 0.0;
    metrics_.mean_load_factor = total_capacity > 0.0 ? total_boardings / total_capacity : 0.0;
    metrics_.rail_mode_share = demand_.trips > 0.0 ? demand_.served / demand_.trips : 0.0;
    metrics_.road_relief = demand_.commute_trips > 0.0 ? demand_.diverted_commute_trips / demand_.commute_trips : 0.0;
    metrics_.accessibility = demand_.trips > 0.0 ? demand_.accessible_trips / demand_.trips : 0.0;
    metrics_.evaluated_station_candidates = static_cast<std::uint64_t>(std::min<std::size_t>(stations_.size(), 64U));
    metrics_.transfer_candidates = static_cast<std::uint64_t>(std::min<std::size_t>(services_.size() * services_.size(), 256U));
    metrics_.passenger_trips = static_cast<std::uint64_t>(demand_.served);
    metrics_.unserved_passengers = static_cast<std::uint64_t>(demand_.denied);
    metrics_.overloaded_services = std::max(metrics_.overloaded_services, previous_demand_metrics.overloaded_services);
    metrics_.overloaded_stations = std::max(metrics_.overloaded_stations, previous_demand_metrics.overloaded_stations);
    metrics_.operations_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    recompute_hash();
}

bool RailNetwork::validate_invariants() const noexcept {
    for (const auto& edge : edges_) if (edge.id == 0 || find_by_id(nodes_, edge.from) == nullptr || find_by_id(nodes_, edge.to) == nullptr ||
        edge.length <= 0.0 || edge.maximum_grade < 0.0 || !std::isfinite(edge.length)) return false;
    for (const auto& station : stations_) {
        if (station.id == 0U || !std::isfinite(station.x) || !std::isfinite(station.z) ||
            !std::isfinite(station.elevation) || !std::isfinite(station.heading_radians) ||
            station.layout > RailStationLayout::IslandTwoTrack ||
            !rail_station_valid_platform_length(station.platform_length_metres) ||
            !rail_station_validate_modules(station) ||
            (station.document_revision.bound() && station.platform_length_metres != 0.0) ||
            !valid_station_document_revision(station.document_revision,
                station.elevation_mode)) return false;
        const auto spec = rail_station_spec(station);
        if (station.layout != RailStationLayout::LegacyCompact &&
            station.platforms != spec.platforms) return false;
        const auto topology = station_topology_nodes(nodes_, edges_, station);
        for (const auto port : topology.ports) if (port == 0U || find_node(port) == nullptr) return false;
        for (const auto stop : topology.stops) if (stop == 0U || find_node(stop) == nullptr) return false;
    }
    for (const auto& service : services_) {
        if (service.id == 0 || service.line_id == 0U || service.display_name.size() > 96U ||
            !std::isfinite(service.color_r) || !std::isfinite(service.color_g) ||
            !std::isfinite(service.color_b) || service.color_r < 0.0 || service.color_r > 1.0 ||
            service.color_g < 0.0 || service.color_g > 1.0 ||
            service.color_b < 0.0 || service.color_b > 1.0 || !std::isfinite(service.fare) ||
            service.fare < 0.0 || service.fare > 50.0 ||
            service.stops.size() < 2U || service.stopping_pattern.size() != service.stops.size() ||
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
        const auto& motion = service.motion;
        if (service.vehicle_capacity == 0 || !std::isfinite(motion.train_length_metres) || motion.train_length_metres <= 0 ||
            !std::isfinite(motion.maximum_speed_kmh) || motion.maximum_speed_kmh <= 0 || motion.maximum_speed_kmh > 500 ||
            !std::isfinite(motion.acceleration_metres_per_second_squared) || motion.acceleration_metres_per_second_squared <= 0 ||
            !std::isfinite(motion.deceleration_metres_per_second_squared) || motion.deceleration_metres_per_second_squared <= 0) return false;
        if (service.car_count == 0U || service.car_count > 64U ||
            service.reservation_factor < minimum_rail_reservation_factor ||
            service.reservation_factor > maximum_rail_reservation_factor ||
            find_rail_vehicle_type(service.vehicle_type) == nullptr ||
            (service.circular && service.stops.front() == service.stops.back())) return false;
    }
    for (const auto& depot : depots_) {
        if (depot.id == 0U || !std::isfinite(depot.x) || !std::isfinite(depot.z) ||
            !std::isfinite(depot.elevation) || !std::isfinite(depot.heading_radians) ||
            depot.assigned_trainsets > depot.trainset_capacity ||
            topology_node_at(nodes_, depot.x, depot.z, depot.elevation) == 0U) return false;
    }
    return true;
}

RailPersistentState RailNetwork::capture_persistent_state() const {
    return {nodes_, edges_, stations_, depots_, services_, metrics_, next_node_id_, next_edge_id_, next_station_id_, next_depot_id_, next_service_id_, bundles_, next_bundle_id_, next_build_operation_id_};
}

bool RailNetwork::restore_persistent_state(const RailPersistentState& state, std::string* error) {
    if (state.next_bundle_id == 0 || state.next_build_operation_id == 0 || state.next_node_id == 0 || state.next_edge_id == 0 || state.next_station_id == 0 || state.next_depot_id == 0 || state.next_service_id == 0) {
        if (error != nullptr) *error = "rail id counter is zero"; return false;
    }
    // Reject an invalid override before topology recovery can allocate nodes
    // using a non-finite or unsupported length.
    for (const auto& station : state.stations) {
        if (!rail_station_validate_modules(station)) {
            if (error != nullptr) *error = "invalid or unsupported station module installation";
            return false;
        }
        if (!rail_station_valid_platform_length(station.platform_length_metres)) {
            if (error != nullptr) *error = "invalid station platform length";
            return false;
        }
        if (station.document_revision.bound() && station.platform_length_metres != 0.0) {
            if (error != nullptr) *error = "authored station document cannot override platform length";
            return false;
        }
    }
    const auto previous = capture_persistent_state();
    nodes_ = state.nodes; edges_ = state.edges; stations_ = state.stations; depots_ = state.depots; services_ = state.services; metrics_ = state.metrics;
    next_node_id_ = state.next_node_id; next_edge_id_ = state.next_edge_id; next_station_id_ = state.next_station_id; next_depot_id_ = state.next_depot_id; next_service_id_ = state.next_service_id;
    bundles_ = state.bundles; next_bundle_id_ = state.next_bundle_id; next_build_operation_id_ = state.next_build_operation_id;
    // The binary v1 save schema has no port fields.  Build or recover the
    // layout-specific station topology from its saved centre before validating links.
    ensure_station_topology();
    // Rail v1-v5 stored the depot throat position but not a dedicated node.
    // Recover it here, allowing old connected depots and new place-first
    // depots to share the same topology contract.
    ensure_depot_topology();
    bool stop_points_valid = true;
    for (auto& service : services_) {
        if (service.line_id == 0U) service.line_id = service.id;
        // A vehicle removed from the catalog loads as the generic stock with
        // its saved physical motion; factors outside the range are clamped.
        if (find_rail_vehicle_type(service.vehicle_type) == nullptr) {
            service.vehicle_type = std::string{generic_commuter_vehicle_type_id};
            if (service.car_count == 0U) service.car_count = default_rail_car_count;
        }
        service.reservation_factor = std::clamp(service.reservation_factor,
            minimum_rail_reservation_factor, maximum_rail_reservation_factor);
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
    if (!stop_points_valid || !validate_invariants() || !validate_bundles()) {
        nodes_ = previous.nodes; edges_ = previous.edges; stations_ = previous.stations; depots_ = previous.depots; services_ = previous.services; metrics_ = previous.metrics;
        next_node_id_ = previous.next_node_id; next_edge_id_ = previous.next_edge_id; next_station_id_ = previous.next_station_id; next_depot_id_ = previous.next_depot_id; next_service_id_ = previous.next_service_id;
        bundles_ = previous.bundles; next_bundle_id_ = previous.next_bundle_id; next_build_operation_id_ = previous.next_build_operation_id;
        if (error != nullptr) *error = stop_points_valid ?
            "invalid rail reference or stopping pattern" :
            "invalid rail station stop reference";
        return false;
    }
    recompute_connectivity();
    (void)repair_disconnected_services();
    recompute_hash();
    demand_ = {}; modal_raw_demand_ = {}; modal_journeys_.clear(); modal_origin_points_.clear();
    modal_station_origins_.clear(); modal_station_served_.clear(); has_modal_baseline_ = false;
    return true;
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
const RailService* RailNetwork::find_service(RailServiceId id) const noexcept { return find_by_id(services_, id); }

bool RailNetwork::depot_has_physical_connection(RailDepotId depot_id) const noexcept {
    const auto* depot = find_depot(depot_id);
    if (depot == nullptr || !depot->enabled) return false;
    return std::any_of(depot->connected_edges.begin(), depot->connected_edges.end(), [this](RailEdgeId edge_id) {
        const auto* edge = find_edge(edge_id);
        return edge != nullptr && edge->enabled && !edge->station_internal;
    });
}

bool RailNetwork::depot_reaches_route(RailDepotId depot_id,
    std::span<const RailEdgeId> route_edges) const {
    if (!depot_has_physical_connection(depot_id) || route_edges.empty()) return false;
    const auto* depot = find_depot(depot_id);
    if (depot == nullptr) return false;
    const auto throat = topology_node_at(nodes_, depot->x, depot->z, depot->elevation);
    if (throat == 0U) return false;

    std::unordered_set<RailNodeId> targets;
    targets.reserve(route_edges.size() * 2U);
    for (const auto edge_id : route_edges) {
        const auto* edge = find_edge(edge_id);
        if (edge == nullptr || !edge->enabled) continue;
        targets.insert(edge->from);
        targets.insert(edge->to);
    }
    if (targets.empty()) return false;
    if (targets.contains(throat)) return true;

    std::unordered_map<RailNodeId, std::vector<RailNodeId>> adjacency;
    adjacency.reserve(edges_.size());
    for (const auto& edge : edges_) {
        if (!edge.enabled) continue;
        adjacency[edge.from].push_back(edge.to);
        adjacency[edge.to].push_back(edge.from);
    }
    for (const auto& station : stations_) {
        const auto topology = station_topology_nodes(nodes_, edges_, station);
        std::vector<RailNodeId> nodes_in_station;
        nodes_in_station.reserve(topology.ports.size() + topology.stops.size() +
            topology.ramp_nodes.size() + station.connected_edges.size() * 2U);
        const auto append_node = [&](RailNodeId node_id) {
            if (node_id != 0U) nodes_in_station.push_back(node_id);
        };
        for (const auto node_id : topology.ports) append_node(node_id);
        for (const auto node_id : topology.stops) append_node(node_id);
        for (const auto node_id : topology.ramp_nodes) append_node(node_id);
        for (const auto edge_id : station.connected_edges) {
            const auto* edge = find_edge(edge_id);
            if (edge == nullptr || !edge->enabled) continue;
            append_node(edge->from);
            append_node(edge->to);
        }
        for (std::size_t i = 1U; i < nodes_in_station.size(); ++i) {
            adjacency[nodes_in_station[0]].push_back(nodes_in_station[i]);
            adjacency[nodes_in_station[i]].push_back(nodes_in_station[0]);
        }
    }

    std::unordered_set<RailNodeId> visited;
    visited.reserve(adjacency.size());
    std::queue<RailNodeId> pending;
    visited.insert(throat);
    pending.push(throat);
    while (!pending.empty()) {
        const auto current = pending.front();
        pending.pop();
        const auto it = adjacency.find(current);
        if (it == adjacency.end()) continue;
        for (const auto next : it->second) {
            if (targets.contains(next)) return true;
            if (visited.insert(next).second) pending.push(next);
        }
    }
    return false;
}

void RailNetwork::recompute_connectivity() {
    for (auto& station : stations_) {
        station.connected_edges.clear();
        const auto topology = station_topology_nodes(nodes_, edges_, station);
        for (const auto& edge : edges_) {
            if (edge.station_internal) continue;
            const auto* from = find_node(edge.from); const auto* to = find_node(edge.to);
            if (from == nullptr || to == nullptr) continue;
            const bool physical_port=contains_topology_node(topology,from->id) || contains_topology_node(topology,to->id);
            if (!physical_port && edge.elevation_mode!=station.elevation_mode) continue;
            const auto near = [&station](const RailNode& node) {
                return std::hypot(node.x - station.x, node.z - station.z) <= legacy_station_connection_radius;
            };
            if (physical_port ||
                near(*from) || near(*to)) station.connected_edges.push_back(edge.id);
        }
        std::sort(station.connected_edges.begin(), station.connected_edges.end());
        station.connected_edges.erase(std::unique(station.connected_edges.begin(), station.connected_edges.end()),
            station.connected_edges.end());
    }
    for (auto& depot : depots_) {
        depot.connected_edges.clear();
        const auto throat = topology_node_at(nodes_, depot.x, depot.z, depot.elevation);
        if (throat == 0U) continue;
        for (const auto& edge : edges_) {
            if (!edge.enabled || edge.station_internal ||
                edge.elevation_mode != RailElevationMode::Surface)
                continue;
            if (edge.from == throat || edge.to == throat)
                depot.connected_edges.push_back(edge.id);
        }
    }
}

void RailNetwork::recount_depot_trainsets() noexcept {
    for (auto& depot : depots_) {
        depot.assigned_trainsets = 0U;
        for (const auto& service : services_)
            if (service.depot_id == depot.id)
                depot.assigned_trainsets += service.assigned_trainsets;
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
        if (station.layout != RailStationLayout::LegacyCompact ||
            station.platform_length_metres != 0.0) {
            hash = mix(hash, static_cast<std::uint8_t>(station.layout));
            hash = mix(hash, double_bits(station.heading_radians));
        }
        if (station.civic_concourse) hash = mix(hash, 0x4349564943ULL);
        // The compatibility zero does not perturb historic state hashes.
        if (station.platform_length_metres != 0.0)
            hash = mix(hash, double_bits(station.platform_length_metres));
        if (station.next_module_id != 1U || !station.modules.empty()) {
            hash = mix(hash, 0x4D4F44554C45ULL);
            hash = mix(hash, station.next_module_id);
            hash = mix(hash, station.modules.size());
            for (const auto& module : station.modules) {
                hash = mix(hash, module.id);
                hash = mix(hash, static_cast<std::uint8_t>(module.kind));
                hash = mix(hash, module.slot_id);
                hash = mix(hash, module.definition_revision);
            }
        }
        // Usage and waiting passengers are operating outputs, not topology.
        // Keeping them out of this structural hash prevents the static rail
        // mesh and routing obstacles from rebuilding every simulation tick.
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
    for (const auto& depot : depots_) {
        hash = mix(hash, depot.id);
        hash = mix(hash, depot.assigned_trainsets);
        hash = mix(hash, double_bits(depot.heading_radians));
    }
    for (const auto& service : services_) {
        hash = mix(hash, service.id);
        hash = mix(hash, service.line_id);
        hash = mix(hash, double_bits(service.fare));
        hash = mix(hash, static_cast<std::uint8_t>(service.type));
        hash = mix(hash, static_cast<std::uint8_t>(service.state));
        hash = mix(hash, service.depot_id);
        hash = mix(hash, service.assigned_trainsets);
        hash = mix(hash, service.vehicle_capacity);
        hash = mix(hash, double_bits(service.motion.train_length_metres));
        hash = mix(hash, double_bits(service.motion.maximum_speed_kmh));
        hash = mix(hash, double_bits(
            service.motion.acceleration_metres_per_second_squared));
        hash = mix(hash, double_bits(
            service.motion.deceleration_metres_per_second_squared));
        for (const auto edge_id : service.route_edges) hash = mix(hash, edge_id);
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
        // Route-sheet fields perturb the hash only when they leave their
        // defaults, keeping historic worlds hash-stable.
        if (service.circular) hash = mix(hash, 0x434952434CULL);
        if (service.reservation_factor != default_rail_reservation_factor)
            hash = mix(hash, 0x52455356ULL + service.reservation_factor);
        if (service.vehicle_type != generic_commuter_vehicle_type_id ||
            service.car_count != default_rail_car_count) {
            for (const char character : service.vehicle_type)
                hash = mix(hash, static_cast<unsigned char>(character));
            hash = mix(hash, service.car_count);
        }
    }
    if (!bundles_.empty() || std::any_of(edges_.begin(), edges_.end(), [](const RailEdge& e) { return e.bundle_id != 0U; })) {
        hash = mix(hash, 0x42554e444c45ULL);
        for (const auto& edge : edges_) if (edge.bundle_id != 0U) {
            hash = mix(hash, edge.id); hash = mix(hash, edge.bundle_id);
            hash = mix(hash, edge.lane_index); hash = mix(hash, edge.build_operation_id);
        }
        for (const auto& b : bundles_) {
            hash = mix(hash, b.id); hash = mix(hash, b.build_operation_id);
            hash = mix(hash, double_bits(b.spacing_metres)); hash = mix(hash, b.centreline.size());
            for (const auto& p : b.centreline) { hash = mix(hash, double_bits(p.x)); hash = mix(hash, double_bits(p.z)); }
            hash = mix(hash, b.lanes.size());
            for (const auto& lane : b.lanes) {
                hash = mix(hash, lane.lane_index); hash = mix(hash, double_bits(lane.lateral_offset_metres));
                hash = mix(hash, lane.edges.size());
                for (const auto& e : lane.edges) {
                    hash = mix(hash, e.edge_id); hash = mix(hash, double_bits(e.s_begin));
                    hash = mix(hash, double_bits(e.s_end)); hash = mix(hash, e.forward);
                }
            }
        }
    }
    metrics_.state_hash = hash;
}


void RailNetwork::update_passenger_demand(std::span<const RailDemandLocation> locations,
    std::size_t chunk_count, bool reuse_static_work) {
    demand_work_metrics_ = {};
    has_modal_baseline_ = false;
    modal_journeys_.clear(); modal_origin_points_.clear();
    demand_ = {};
    demand_.chunk_share.resize(chunk_count);
    const auto count = stations_.size();
    auto& cache = demand_cache_;
    const auto cell = [](double coordinate) -> std::optional<std::int64_t> {
        // Leave room for the neighbouring cells; invalid imported coordinates
        // retain the exhaustive comparison's behaviour instead of overflowing.
        const double value = std::floor(coordinate / 500.0);
        if (!std::isfinite(value) || std::abs(value) > 9.0e15) return {};
        return static_cast<std::int64_t>(value);
    };
    if (reuse_static_work) {
        std::vector<std::array<std::uint64_t, 3>> keys;
        keys.reserve(count);
        for (const auto& station : stations_)
            keys.push_back({station.id, double_bits(station.x), double_bits(station.z)});
        if (!cache.grid_valid || cache.station_keys != keys) {
            cache.station_keys = std::move(keys);
            cache.station_cells.clear(); cache.locations.clear();
            cache.grid_valid = true;
            for (std::size_t index = 0; index < count; ++index) {
                const auto x = cell(stations_[index].x), z = cell(stations_[index].z);
                if (!x || !z) { cache.grid_valid = false; break; }
                cache.station_cells[{*x, *z}].push_back(index);
            }
        }
        // This limits retained scratch memory, never the number of locations
        // evaluated. Larger inputs use indexed queries for the remaining rows.
        cache.locations.resize(std::min<std::size_t>(locations.size(), 262'144U));
    }
    std::vector<double> origins(count), destinations(count), walk(count), chunk_trips(chunk_count);
    std::vector<std::size_t> nearest(locations.size(), count);
    std::vector<double> trips(locations.size());
    for (std::size_t i = 0; i < locations.size(); ++i) {
        const auto& point = locations[i];
        const auto commute_per_hour = economy::hourly_from_daily(std::max(0.0, point.workers) *
            rail_economy_calibration.commute_trips_per_worker_per_day);
        trips[i] = commute_per_hour + economy::hourly_from_daily(std::max(0.0, point.residents) *
            rail_economy_calibration.other_trips_per_resident_per_day);
        demand_.trips += trips[i];
        demand_.commute_trips += commute_per_hour;
        if (point.chunk < chunk_count) chunk_trips[point.chunk] += trips[i];
        double distance = 500.0; // Walking catchment: no city-wide access floor.
        const auto consider = [&](std::size_t j) {
            ++demand_work_metrics_.station_distance_tests;
            const double d = std::hypot(point.x - stations_[j].x, point.z - stations_[j].z);
            // The exhaustive scan resolves equal distances by station order.
            if (d < distance || (d == distance && d < 500.0 && j < nearest[i])) {
                distance = d; nearest[i] = j;
            }
        };
        const auto x = cell(point.x), z = cell(point.z);
        auto* access = reuse_static_work && i < cache.locations.size() ? &cache.locations[i] : nullptr;
        if (access && access->valid && double_bits(access->x) == double_bits(point.x) &&
                double_bits(access->z) == double_bits(point.z)) {
            nearest[i] = access->station; distance = access->distance;
            ++demand_work_metrics_.location_cache_hits;
        } else {
            if (reuse_static_work && cache.grid_valid && x && z) {
                for (std::int64_t dz = -1; dz <= 1; ++dz)
                    for (std::int64_t dx = -1; dx <= 1; ++dx) {
                        const auto found = cache.station_cells.find({*x + dx, *z + dz});
                        if (found != cache.station_cells.end())
                            for (const auto j : found->second) consider(j);
                    }
            } else {
                for (std::size_t j = 0; j < count; ++j) consider(j);
            }
            if (access) *access = {point.x, point.z, distance, nearest[i], true};
        }
        if (nearest[i] == count) continue;
        const auto j = nearest[i];
        origins[j] += trips[i];
        destinations[j] += std::max(0.0, point.jobs) + std::max(0.0, point.customers) * 0.20;
        walk[j] += trips[i] * distance / 80.0;
    }
    for (std::size_t i = 0; i < count; ++i) {
        walk[i] = origins[i] > 0.0 ? walk[i] / origins[i] : 3.0;
        stations_[i].usage = stations_[i].waiting_passengers = 0.0;
        demand_.stations.push_back({stations_[i].id});
    }
    std::vector<double> effective_station_capacity(count, 0.0);
    for (std::size_t i = 0; i < count; ++i) {
        effective_station_capacity[i] = station_effective_capacity(stations_[i]);
        if (rail_station_has_module(stations_[i], RailStationModuleKind::ElevatorSet)) {
            walk[i] *= 0.85;
        }
        if (rail_station_has_module(stations_[i], RailStationModuleKind::Shop)) {
            destinations[i] += 18.0 + destinations[i] * 0.08;
        }
    }
    using Link = DemandLink;
    std::vector<std::vector<Link>> graph(count);
    for (std::size_t k = 0; k < services_.size(); ++k) {
        auto& service = services_[k];
        service.ridership_per_hour = service.load_factor = 0.0;
        if (service.state != RailOperatingState::Active || service.capacity_per_hour <= 0.0) continue;
        demand_.operating_per_hour += service.operating_cost_per_hour;
        if (service.type == RailServiceType::Freight) continue;
        std::vector<std::size_t> stops, timing_indices;
        for (std::size_t n = 0; n < service.stops.size(); ++n) {
            if (!service.stopping_pattern[n]) continue;
            const auto it = std::find_if(stations_.begin(), stations_.end(), [&](const auto& st) { return st.id == service.stops[n]; });
            if (it != stations_.end()) { stops.push_back(static_cast<std::size_t>(it - stations_.begin())); timing_indices.push_back(n); }
        }
        if (service.circular) {
            // Every train runs the cycle forward, so a rider boards at visit a
            // and rides forward (wrapping through the origin) to visit b.
            const double dwell = RailVehicleRuntimeConfig{}.station_dwell_seconds / 60.0;
            const double cycle = service.cycle_time_minutes;
            if (cycle <= 0.0) continue;
            for (std::size_t a = 0; a < stops.size(); ++a) for (std::size_t b = 0; b < stops.size(); ++b) {
                if (a == b || stops[a] == stops[b]) continue;
                const auto ai = timing_indices[a], bi = timing_indices[b];
                if (service.forward_arrivals.size() <= std::max(ai, bi) ||
                    service.forward_arrivals[ai] < 0.0 || service.forward_arrivals[bi] < 0.0) continue;
                // forward_arrivals[0] is the origin departure; the train
                // returns to the origin after journey_minutes.
                double ride = (bi == 0U ? service.journey_minutes : service.forward_arrivals[bi]) -
                    service.forward_arrivals[ai];
                if (b < a && bi != 0U) ride += cycle;
                if (ai != 0U) ride -= dwell;
                if (ride < 0.0) continue;
                graph[stops[a]].push_back({stops[b], k,
                    ride + service.waiting_time_minutes + service.fare});
            }
            continue;
        }
        for (std::size_t a = 0; a < stops.size(); ++a) for (std::size_t b = a + 1; b < stops.size(); ++b) {
            if (stops[a] == stops[b]) continue;
            const auto ai = timing_indices[a], bi = timing_indices[b];
            if (service.forward_arrivals.size() <= bi || service.backward_arrivals.size() <= bi) continue;
            const double dwell = RailVehicleRuntimeConfig{}.station_dwell_seconds / 60.0;
            const double outward = service.forward_arrivals[bi] - service.forward_arrivals[ai] - (a > 0 ? dwell : 0.0);
            const double inward = service.backward_arrivals[ai] - service.backward_arrivals[bi] - (b + 1 < stops.size() ? dwell : 0.0);
            if (outward < 0 || inward < 0) continue;
            // Boarding wait once per service leg; no turnaround or extra stop penalty.
            graph[stops[a]].push_back({stops[b], k,
                outward + service.waiting_time_minutes + service.fare});
            graph[stops[b]].push_back({stops[a], k,
                inward + service.waiting_time_minutes + service.fare});
        }
    }
    // Track/station upkeep remains payable when trains are suspended.
    for (const auto& edge : edges_) demand_.operating_per_hour += economy::hourly_from_monthly(
        edge.length * rail_economy_calibration.track_upkeep_per_metre_per_month);
    demand_.operating_per_hour += economy::hourly_from_monthly(
        static_cast<double>(count) * rail_economy_calibration.station_upkeep_per_month);
    if (reuse_static_work && (cache.graph != graph || cache.service_count != services_.size())) {
        cache.graph = graph; cache.service_count = services_.size(); cache.paths.clear();
    }
    if (reuse_static_work) {
        constexpr std::size_t route_cache_bytes = 64U * 1024U * 1024U;
        const auto bytes_per_origin = count * (sizeof(double) + 2U * sizeof(std::size_t));
        cache.paths.resize(bytes_per_origin == 0U ? 0U :
            std::min(count, route_cache_bytes / bytes_per_origin));
    }
    using Journey = ModalDemandJourney;
    auto& journeys = modal_journeys_;
    std::vector<double> wanted(services_.size()), station_wanted(count);
    for (std::size_t origin = 0; origin < count; ++origin) {
        if (origins[origin] <= 0.0) continue;
        DemandPath scratch;
        auto& path = reuse_static_work && origin < cache.paths.size() ? cache.paths[origin] : scratch;
        if (path.distance.size() == count) {
            ++demand_work_metrics_.route_cache_hits;
        } else {
            ++demand_work_metrics_.route_searches;
            path.distance.assign(count, 1.0e12);
            path.previous.assign(count, count); path.via.assign(count, services_.size());
            auto& distance = path.distance; auto& previous = path.previous; auto& via = path.via;
            std::vector<bool> settled(count);
            distance[origin] = 0.0;
            if (reuse_static_work) {
                // Distance then station index reproduces the original scan's
                // tie order. Equal-cost relaxations keep the first service leg.
                using Pending = std::pair<double, std::size_t>;
                std::priority_queue<Pending, std::vector<Pending>, std::greater<Pending>> pending;
                pending.emplace(0.0, origin);
                while (!pending.empty()) {
                    const auto [cost, node] = pending.top(); pending.pop();
                    if (settled[node] || cost != distance[node] || cost >= 1.0e12) continue;
                    settled[node] = true;
                    for (const auto& link : graph[node]) if (distance[node] + link.minutes < distance[link.to]) {
                        distance[link.to] = distance[node] + link.minutes;
                        previous[link.to] = node; via[link.to] = link.service;
                        pending.emplace(distance[link.to], link.to);
                    }
                }
            } else {
                for (std::size_t pass = 0; pass < count; ++pass) {
                    auto node = count;
                    for (std::size_t j = 0; j < count; ++j)
                        if (!settled[j] && (node == count || distance[j] < distance[node])) node = j;
                    if (node == count || distance[node] >= 1.0e12) break;
                    settled[node] = true;
                    for (const auto& link : graph[node]) if (distance[node] + link.minutes < distance[link.to]) {
                        distance[link.to] = distance[node] + link.minutes;
                        previous[link.to] = node; via[link.to] = link.service;
                    }
                }
            }
        }
        const auto& distance = path.distance;
        const auto& previous = path.previous;
        const auto& via = path.via;
        double weights = 0.0;
        for (std::size_t j = 0; j < count; ++j)
            weights += destinations[j] / (1.0 + std::hypot(stations_[origin].x-stations_[j].x, stations_[origin].z-stations_[j].z) / 1500.0);
        if (weights <= 0.0) continue;
        for (std::size_t dest = 0; dest < count; ++dest) {
            if (dest == origin || destinations[dest] <= 0.0 || previous[dest] == count) continue;
            const double metres = std::hypot(stations_[origin].x-stations_[dest].x, stations_[origin].z-stations_[dest].z);
            const double potential = origins[origin] * destinations[dest] / (1.0 + metres/1500.0) / weights;
            const double alternative = std::min(metres/80.0, 6.0 + metres/400.0);
            // Fare is included in every service link as a transparent
            // generalized-time cost. A transfer boards another service and
            // therefore pays that service's fare as well.
            const double rail_time = distance[dest] + walk[origin] + walk[dest];
            const double choice = 1.0 / (1.0 + std::exp(std::clamp((rail_time-alternative)*0.18, -40.0, 40.0)));
            Journey journey{origin, dest, potential * choice, 0.0, {}};
            for (auto node = dest; node != origin; node = previous[node]) {
                journey.legs.push_back({node, via[node], 0.0});
                wanted[via[node]] += journey.wanted;
                journey.fare += services_[via[node]].fare;
            }
            std::reverse(journey.legs.begin(), journey.legs.end());
            station_wanted[origin] += journey.wanted;
            for (const auto& leg : journey.legs)
                station_wanted[leg.to] += journey.wanted * (leg.to == dest ? 1.0 : 2.0);
            journeys.push_back(std::move(journey));
        }
    }
    std::vector<double> served_origin(count);
    for (auto& journey : journeys) {
        double fraction = 1.0;
        auto station = journey.from;
        for (const auto& leg : journey.legs) {
            fraction = std::min(fraction, services_[leg.service].capacity_per_hour / std::max(1.0e-9, wanted[leg.service]));
            fraction = std::min(fraction, effective_station_capacity[station] / std::max(1.0e-9, station_wanted[station]));
            fraction = std::min(fraction, effective_station_capacity[leg.to] / std::max(1.0e-9, station_wanted[leg.to]));
            station = leg.to;
        }
        const double served = journey.wanted * std::clamp(fraction, 0.0, 1.0);
        const double denied = journey.wanted - served;
        journey.served = served; journey.denied = denied;
        demand_.served += served; demand_.denied += denied; served_origin[journey.from] += served;
        demand_.fare_per_hour += served * journey.fare;
        station = journey.from;
        for (const auto& leg : journey.legs) {
            auto& service = services_[leg.service];
            service.ridership_per_hour += served;
            auto& boarding = demand_.stations[station];
            boarding.boardings += served;
            boarding.waiting += served * service.waiting_time_minutes / 60.0;
            demand_.stations[leg.to].alightings += served;
            station = leg.to;
        }
        demand_.stations[journey.from].denied_per_hour += denied;
    }
    for (std::size_t i = 0; i < count; ++i)
        demand_.fare_per_hour += station_shop_concession_revenue(stations_[i], demand_.stations[i]);
    metrics_.passenger_trips = static_cast<std::uint64_t>(demand_.served);
    metrics_.unserved_passengers = static_cast<std::uint64_t>(demand_.denied);
    metrics_.rail_mode_share = demand_.trips > 0.0 ? demand_.served / demand_.trips : 0.0;
    metrics_.mean_load_factor = 0.0; metrics_.overloaded_services = 0; metrics_.overloaded_stations = 0;
    double total_boardings = 0.0, total_capacity = 0.0, total_wait = 0.0, total_travel = 0.0;
    for (std::size_t i = 0; i < services_.size(); ++i) {
        auto& service = services_[i];
        service.load_factor = service.capacity_per_hour > 0.0 ? service.ridership_per_hour/service.capacity_per_hour : 0.0;
        total_boardings += service.ridership_per_hour;
        total_capacity += service.capacity_per_hour;
        total_wait += service.waiting_time_minutes * service.ridership_per_hour;
        total_travel += service.journey_minutes * service.ridership_per_hour;
        if (wanted[i] > service.capacity_per_hour) ++metrics_.overloaded_services;
    }
    metrics_.mean_load_factor = total_capacity > 0.0 ? total_boardings / total_capacity : 0.0;
    metrics_.mean_waiting_time_minutes = total_boardings > 0.0 ? total_wait / total_boardings : 0.0;
    metrics_.mean_travel_time_minutes = total_boardings > 0.0 ? total_travel / total_boardings : 0.0;
    for (std::size_t i = 0; i < count; ++i) {
        stations_[i].usage = demand_.stations[i].boardings + demand_.stations[i].alightings;
        stations_[i].waiting_passengers = demand_.stations[i].waiting;
        if (station_wanted[i] > effective_station_capacity[i]) ++metrics_.overloaded_stations;
    }
    for (std::size_t i = 0; i < locations.size(); ++i) if (nearest[i] < count) {
        if (!graph[nearest[i]].empty()) demand_.accessible_trips += trips[i];
        if (origins[nearest[i]] > 0.0) {
            modal_origin_points_.push_back({nearest[i],locations[i].chunk,trips[i],economy::hourly_from_daily(
                std::max(0.0,locations[i].workers)*rail_economy_calibration.commute_trips_per_worker_per_day)});
            const auto served_fraction = std::clamp(served_origin[nearest[i]] / origins[nearest[i]], 0.0, 1.0);
            demand_.diverted_commute_trips += economy::hourly_from_daily(
                std::max(0.0, locations[i].workers) * rail_economy_calibration.commute_trips_per_worker_per_day) * served_fraction;
            if (locations[i].chunk < chunk_count)
                demand_.chunk_share[locations[i].chunk] += served_fraction * trips[i];
        }
    }
    metrics_.road_relief = demand_.commute_trips > 0.0 ? demand_.diverted_commute_trips / demand_.commute_trips : 0.0;
    metrics_.accessibility = demand_.trips > 0.0 ? demand_.accessible_trips / demand_.trips : 0.0;
    for (std::size_t i = 0; i < chunk_count; ++i)
        demand_.chunk_share[i] = chunk_trips[i] > 0.0 ? std::clamp(demand_.chunk_share[i]/chunk_trips[i], 0.0, 1.0) : 0.0;
    recompute_hash();
    modal_raw_demand_ = demand_; modal_station_origins_ = std::move(origins);
    modal_station_served_ = std::move(served_origin); modal_baseline_hash_ = state_hash(); has_modal_baseline_ = true;
}

bool RailNetwork::apply_modal_demand_limits(std::span<const double> max_chunk_shares) {
    if (!has_modal_baseline_ || max_chunk_shares.size() != modal_raw_demand_.chunk_share.size() ||
        state_hash() != modal_baseline_hash_ || modal_raw_demand_.stations.size() != stations_.size()) return false;
    for (const auto value : max_chunk_shares) if (!std::isfinite(value) || value < 0.0 || value > 1.0) return false;
    std::vector<double> chunk_factor(max_chunk_shares.size(),1.0);
    auto next = modal_raw_demand_;
    for (std::size_t i = 0; i < chunk_factor.size(); ++i) {
        const auto raw = modal_raw_demand_.chunk_share[i];
        next.chunk_share[i] = std::min(raw,max_chunk_shares[i]);
        chunk_factor[i] = raw > 0.0 ? next.chunk_share[i] / raw : 1.0;
    }
    std::vector<double> origin_factor(stations_.size(),0.0);
    for (const auto& point : modal_origin_points_) {
        const double factor = point.chunk < chunk_factor.size() ? chunk_factor[point.chunk] : 1.0;
        origin_factor[point.station] += point.trips * factor;
    }
    for (std::size_t i = 0; i < origin_factor.size(); ++i)
        origin_factor[i] = modal_station_origins_[i] > 0.0 ?
            std::clamp(origin_factor[i] / modal_station_origins_[i],0.0,1.0) : 1.0;
    next.served = next.denied = next.fare_per_hour = next.diverted_commute_trips = 0.0;
    for (auto& station : next.stations) station = RailStationDemand{station.id};
    std::vector<double> ridership(services_.size()), wanted(services_.size()), station_wanted(stations_.size());
    for (const auto& journey : modal_journeys_) {
        const double factor = origin_factor[journey.from];
        const double served = journey.served * factor, desired = journey.wanted * factor;
        next.served += served; next.denied += journey.denied * factor; next.fare_per_hour += served * journey.fare;
        station_wanted[journey.from] += desired;
        auto station = journey.from;
        for (const auto& leg : journey.legs) {
            wanted[leg.service] += desired; ridership[leg.service] += served;
            next.stations[station].boardings += served;
            next.stations[station].waiting += served * services_[leg.service].waiting_time_minutes / 60.0;
            next.stations[leg.to].alightings += served;
            station_wanted[leg.to] += desired * (leg.to == journey.to ? 1.0 : 2.0);
            station = leg.to;
        }
        next.stations[journey.from].denied_per_hour += journey.denied * factor;
    }
    for (const auto& point : modal_origin_points_) {
        const double served_fraction = modal_station_origins_[point.station] > 0.0 ?
            std::clamp(modal_station_served_[point.station] / modal_station_origins_[point.station],0.0,1.0) : 0.0;
        const double factor = point.chunk < chunk_factor.size() ? chunk_factor[point.chunk] : 1.0;
        next.diverted_commute_trips += point.commute * served_fraction * factor;
    }
    // All validation precedes mutation. The journey ledger preserves original
    // routes and transfer fares; only actual riders and their income change.
    for (std::size_t i = 0; i < stations_.size(); ++i)
        next.fare_per_hour += station_shop_concession_revenue(stations_[i], next.stations[i]);
    demand_ = std::move(next);
    metrics_.passenger_trips = static_cast<std::uint64_t>(demand_.served);
    metrics_.unserved_passengers = static_cast<std::uint64_t>(demand_.denied);
    metrics_.rail_mode_share = demand_.trips > 0.0 ? demand_.served / demand_.trips : 0.0;
    metrics_.road_relief = demand_.commute_trips > 0.0 ? demand_.diverted_commute_trips / demand_.commute_trips : 0.0;
    metrics_.overloaded_services = metrics_.overloaded_stations = 0;
    double total_boardings = 0.0, total_capacity = 0.0, total_wait = 0.0, total_travel = 0.0;
    for (std::size_t i = 0; i < services_.size(); ++i) {
        auto& service = services_[i]; service.ridership_per_hour = ridership[i];
        service.load_factor = service.capacity_per_hour > 0.0 ? ridership[i] / service.capacity_per_hour : 0.0;
        total_boardings += ridership[i]; total_capacity += service.capacity_per_hour;
        total_wait += service.waiting_time_minutes * ridership[i]; total_travel += service.journey_minutes * ridership[i];
        if (wanted[i] > service.capacity_per_hour) ++metrics_.overloaded_services;
    }
    metrics_.mean_load_factor = total_capacity > 0.0 ? total_boardings / total_capacity : 0.0;
    metrics_.mean_waiting_time_minutes = total_boardings > 0.0 ? total_wait / total_boardings : 0.0;
    metrics_.mean_travel_time_minutes = total_boardings > 0.0 ? total_travel / total_boardings : 0.0;
    for (std::size_t i = 0; i < stations_.size(); ++i) {
        stations_[i].usage = demand_.stations[i].boardings + demand_.stations[i].alightings;
        stations_[i].waiting_passengers = demand_.stations[i].waiting;
        if (station_wanted[i] > station_effective_capacity(stations_[i])) ++metrics_.overloaded_stations;
    }
    recompute_hash(); return true;
}

} // namespace metroplex::rail
