#pragma once

#include "engine/placement/placement_solver.h"
#include "engine/building/parcel_building.h"
#include "engine/rail/rail_network.h"
#include "engine/rail/rail_vehicle_runtime.h"
#include "engine/terrain/terrain_footprint.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/transport/road_corridor.h"
#include "engine/transport/road_geometry.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <functional>
#include <span>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>

namespace metroplex::app {

// A native, read-only plan shared by preview and commit. The caller supplies
// all occupied sites except this station, never a browser-computed verdict.
struct StationExtensionPreview {
    rail::RailStationId station_id = 0U;
    std::uint32_t cars = 0U;
    double old_platform_length = 0.0;
    double platform_length = 0.0;
    double cost = 0.0;
    bool anarchy = false;
    bool overlap_waived = false;
    rail::RailStationExtensionStatus topology_status = rail::RailStationExtensionStatus::Valid;
    placement::PlacementResult placement{};
    rail::RailStationSiteLayout site{};
    std::string message;
};

// Station history restores a complete rail snapshot. The ordinary structural
// hash intentionally omits names, colors and live operation outputs, so it is
// not sufficient permission to overwrite that snapshot. Fail closed on any
// intervening saved-field change, including simulation progress and ID counters.
// This is an in-memory edit guard only; it does not change save/state hashes.
[[nodiscard]] inline std::uint64_t station_extension_history_signature(
    const rail::RailNetwork& network) {
    const auto state = network.capture_persistent_state();
    std::uint64_t hash = network.state_hash();
    const auto scalar = [&](auto value) {
        using Value = decltype(value);
        const auto bits = [&] {
            if constexpr (std::is_floating_point_v<Value>) return std::bit_cast<std::uint64_t>(value);
            else return static_cast<std::uint64_t>(value);
        }();
        for (unsigned shift = 0U; shift < 64U; shift += 8U) {
            hash ^= (bits >> shift) & 0xffU;
            hash *= 1099511628211ULL;
        }
    };
    const auto text = [&](const std::string& value) {
        scalar(value.size());
        for (const unsigned char character : value) scalar(character);
    };
    const auto sequence = [&](const auto& values) {
        scalar(values.size());
        for (const auto value : values) scalar(value);
    };
    scalar(state.nodes.size());
    for (const auto& node : state.nodes) {
        scalar(node.id); scalar(node.x); scalar(node.z); scalar(node.elevation);
    }
    scalar(state.edges.size());
    for (const auto& edge : state.edges) {
        scalar(edge.id); scalar(edge.from); scalar(edge.to); scalar(edge.length);
        scalar(edge.maximum_grade); scalar(edge.maximum_speed_kmh); scalar(edge.capacity_paths_per_hour);
        scalar(edge.elevation_mode); scalar(edge.crosses_water); scalar(edge.enabled);
        scalar(edge.service_usage); scalar(edge.volume_capacity_ratio);
        scalar(edge.station_internal); scalar(edge.station_id); scalar(edge.station_track_index);
    }
    scalar(state.stations.size());
    for (const auto& station : state.stations) {
        scalar(station.id); text(station.name); scalar(station.x); scalar(station.z);
        scalar(station.elevation); scalar(station.platforms); scalar(station.platform_capacity);
        scalar(station.passenger_capacity); scalar(station.access); scalar(station.elevation_mode);
        sequence(station.connected_edges); scalar(station.waiting_passengers); scalar(station.usage);
        scalar(station.document_revision.kind); scalar(station.document_revision.recipe_revision);
        sequence(station.document_revision.source_asset.id.words);
        scalar(station.document_revision.source_asset.revision); scalar(station.document_revision.layout_hash);
        scalar(station.layout); scalar(station.heading_radians); scalar(station.civic_concourse);
        scalar(station.platform_length_metres);
        scalar(station.next_module_id);scalar(station.modules.size());
        for(const auto& module:station.modules) {
            scalar(module.id);scalar(module.kind);scalar(module.slot_id);scalar(module.definition_revision);
        }
    }
    scalar(state.depots.size());
    for (const auto& depot : state.depots) {
        scalar(depot.id); scalar(depot.x); scalar(depot.z); scalar(depot.elevation);
        scalar(depot.trainset_capacity); scalar(depot.assigned_trainsets);
        sequence(depot.connected_edges); scalar(depot.enabled); scalar(depot.heading_radians);
    }
    scalar(state.services.size());
    for (const auto& service : state.services) {
        scalar(service.id); text(service.name); scalar(service.type); text(service.display_name);
        scalar(service.state); scalar(service.depot_id); sequence(service.route_edges); sequence(service.stops);
        scalar(service.stop_points.size());
        for (const auto& stop : service.stop_points) {
            scalar(stop.station_id); scalar(stop.stop_node_id); scalar(stop.platform_index); scalar(stop.track_index);
        }
        scalar(service.stopping_pattern.size());
        for (const bool stops : service.stopping_pattern) scalar(stops);
        scalar(service.assigned_trainsets); scalar(service.color_r); scalar(service.color_g); scalar(service.color_b);
        scalar(service.motion.train_length_metres); scalar(service.motion.maximum_speed_kmh);
        scalar(service.motion.acceleration_metres_per_second_squared);
        scalar(service.motion.deceleration_metres_per_second_squared); scalar(service.vehicle_capacity);
        scalar(service.timing_signature); scalar(service.running_minutes); scalar(service.intermediate_dwell_minutes);
        scalar(service.turnaround_minutes); scalar(service.journey_minutes);
        sequence(service.forward_arrivals); sequence(service.backward_arrivals);
        scalar(service.cycle_time_minutes); scalar(service.headway_minutes); scalar(service.frequency_per_hour);
        scalar(service.capacity_per_hour); scalar(service.ridership_per_hour); scalar(service.waiting_time_minutes);
        scalar(service.load_factor); scalar(service.operating_cost_per_hour);
        sequence(service.vehicle_asset.id.words); scalar(service.vehicle_asset.revision);
        scalar(service.line_id); scalar(service.fare);
    }
    const auto& metrics = state.metrics;
    scalar(metrics.tick); scalar(metrics.passenger_trips); scalar(metrics.unserved_passengers);
    scalar(metrics.mean_headway_minutes); scalar(metrics.mean_waiting_time_minutes);
    scalar(metrics.mean_travel_time_minutes); scalar(metrics.mean_load_factor); scalar(metrics.rail_mode_share);
    scalar(metrics.road_relief); scalar(metrics.accessibility); scalar(metrics.overloaded_services);
    scalar(metrics.overloaded_stations); scalar(metrics.congested_edges);
    scalar(metrics.evaluated_station_candidates); scalar(metrics.transfer_candidates);
    scalar(metrics.operations_ms); scalar(metrics.state_hash);
    scalar(state.next_node_id); scalar(state.next_edge_id); scalar(state.next_station_id);
    scalar(state.next_depot_id); scalar(state.next_service_id);
    return hash;
}

// History replay cannot use the ordinary extension validator when undoing
// to a shorter length. Guard current service/fleet authority in either direction
// and require the expected rail/zoning snapshots before replacing either.
[[nodiscard]] inline std::string station_extension_history_block_reason(
    const rail::RailNetwork& network, rail::RailStationId station_id,
    std::uint64_t expected_rail_signature, bool zoning_unchanged,
    std::span<const rail::RailVehicleState> vehicles,
    std::span<const rail::RailVehicleState> authored_vehicles) {
    const auto station = std::find_if(network.stations().begin(), network.stations().end(),
        [station_id](const auto& value) { return value.id == station_id; });
    if (station == network.stations().end()) return "Station history is no longer applicable: the station is missing";
    const auto ports = network.station_ports(station_id);
    const auto affected = [&](const rail::RailService& service) {
        if (std::find(service.stops.begin(), service.stops.end(), station_id) != service.stops.end()) return true;
        return std::any_of(network.edges().begin(), network.edges().end(), [&](const auto& edge) {
            return std::find(service.route_edges.begin(), service.route_edges.end(), edge.id) != service.route_edges.end() &&
                std::any_of(ports.begin(), ports.end(), [&](const auto& port) {
                    return edge.from == port.node_id || edge.to == port.node_id;
                });
        });
    };
    if (std::any_of(network.services().begin(), network.services().end(), [&](const auto& service) {
            return service.state == rail::RailOperatingState::Active && affected(service);
        })) return "Suspend affected services before undoing or redoing station length";
    for (const auto fleet : {vehicles, authored_vehicles}) {
        if (std::any_of(fleet.begin(), fleet.end(), [&](const auto& vehicle) {
                const auto service = std::find_if(network.services().begin(), network.services().end(),
                    [&](const auto& value) { return value.id == vehicle.service_id; });
                return service == network.services().end() || affected(*service);
            })) return "Withdraw affected trainsets before undoing or redoing station length; suspended trains are retained";
    }
    if (station_extension_history_signature(network) != expected_rail_signature || !zoning_unchanged)
        return "Station history cannot overwrite rail, service, simulation or zoning changes made after this edit";
    return {};
}

[[nodiscard]] inline StationExtensionPreview preview_station_extension(
    const rail::RailNetwork& network, rail::RailStationId station_id,
    std::uint32_t cars, const terrain::TerrainHeightfield& terrain,
    const transport::RoadNetworkSource& roads,
    std::span<const placement::PlacementObstacle> obstacles,
    std::span<const rail::RailVehicleState> vehicles,
    std::span<const rail::RailVehicleState> authored_vehicles,
    double construction_cost, double available_cash,
    const terrain::WaterGeographySnapshot* water = nullptr, bool anarchy = false) {
    StationExtensionPreview result{};
    result.anarchy = anarchy;
    result.station_id = station_id;
    result.cars = cars;
    result.platform_length = rail::rail_station_platform_length_for_cars(cars);
    result.cost = construction_cost;
    const auto reject = [&](std::string_view reason, std::string message,
        placement::PlacementFailure failure = placement::PlacementFailure::InfrastructureConflict) {
        result.placement.valid = false;
        result.placement.reason = reason;
        result.placement.failure = failure;
        result.message = std::move(message);
        return result;
    };
    const auto found = std::find_if(network.stations().begin(), network.stations().end(),
        [station_id](const auto& station) { return station.id == station_id; });
    if (found == network.stations().end())
        return reject("StationMissing", "Station no longer exists");
    result.old_platform_length = rail::rail_station_spec(*found).platform_length;
    if (result.platform_length <= 0.0)
        return reject("InvalidPreset", "Choose a 3, 8, 10, 12 or 15-car preset");
    auto candidate = *found;
    candidate.platform_length_metres = result.platform_length;
    result.site = rail::rail_station_site_layout(candidate,
        network.station_heading_radians(station_id));
    const auto& bounds = result.site.footprint;
    result.placement.footprint = {bounds.center_x, bounds.center_z,
        bounds.width, bounds.depth, bounds.rotation};
    result.placement.aligned_rotation = bounds.rotation;
    const auto topology = network.preview_station_extension(station_id, result.platform_length);
    result.topology_status = topology.status;
    if (!topology.success()) return reject("TopologyBlocked", topology.error);

    const auto ports = network.station_ports(station_id);
    const auto touches_station = [&](const rail::RailEdge& edge) {
        return std::any_of(ports.begin(), ports.end(), [&](const auto& port) {
            return edge.from == port.node_id || edge.to == port.node_id;
        });
    };
    const auto affected_service = [&](rail::RailServiceId id) {
        const auto service = std::find_if(network.services().begin(), network.services().end(),
            [id](const auto& value) { return value.id == id; });
        if (service == network.services().end()) return true; // Stale runtime fails closed.
        if (std::find(service->stops.begin(), service->stops.end(), station_id) != service->stops.end())
            return true;
        return std::any_of(network.edges().begin(), network.edges().end(), [&](const auto& edge) {
            return touches_station(edge) && std::find(service->route_edges.begin(),
                service->route_edges.end(), edge.id) != service->route_edges.end();
        });
    };
    // Suspended consists retain route coordinates. Even a train away from the
    // site could teleport when its shortened approach route is rebound, so
    // retain all vehicle state and reject until those trainsets are withdrawn.
    for (const auto fleet : {vehicles, authored_vehicles})
        if (std::any_of(fleet.begin(), fleet.end(), [&](const auto& vehicle) {
                return affected_service(vehicle.service_id);
            }))
            return reject("TrainsPresent",
                "In Rail Services, reduce affected services to 0 trainsets before extending; suspension preserves trains");

    // Lengthening a level station does not perform terrain edits. Validate
    // each new running-track strip against the station's fixed railhead, not
    // merely against its own relief (a uniformly raised plateau is still wrong).
    const auto old_spec = rail::rail_station_spec(*found);
    const auto new_spec = rail::rail_station_spec(candidate);
    const auto heading = network.station_heading_radians(station_id);
    const auto cosine = std::cos(heading), sine = std::sin(heading);
    const auto extra = new_spec.half_track_length - old_spec.half_track_length;
    for (std::uint32_t track = 0U; track < new_spec.tracks; ++track) {
        const auto lateral = rail::rail_station_track_offset(candidate.layout, track);
        for (const double end : {-1.0, 1.0}) {
            const auto along = end * (old_spec.half_track_length + extra * 0.5);
            const auto heights = terrain::sample_footprint_render_height_extrema(terrain,
                {candidate.x + cosine * along - sine * lateral,
                    candidate.z + sine * along + cosine * lateral, extra, 3.4, heading});
            const bool aligned = heights && (candidate.elevation_mode == rail::RailElevationMode::Surface ?
                heights->minimum >= candidate.elevation - 0.5 && heights->maximum <= candidate.elevation + 0.5 :
                candidate.elevation_mode == rail::RailElevationMode::Underground ?
                    heights->minimum >= candidate.elevation + 4.5 :
                    heights->maximum <= candidate.elevation - 4.5);
            if (!aligned) return reject("RailGradeMismatch",
                "Level the extension track bed to the existing station height before extending",
                placement::PlacementFailure::InvalidLocation);
        }
    }

    const auto blocks_overlap = [&] {
        if(anarchy) { result.overlap_waived = true; return false; }
        return true;
    };
    for (const auto& part : result.site.protected_footprints()) {
        if (std::any_of(obstacles.begin(), obstacles.end(), [&](const auto& obstacle) {
                return building::parcel_footprints_overlap(part,
                    {obstacle.x, obstacle.z, obstacle.width, obstacle.depth, obstacle.rotation});
            }) && blocks_overlap()) return reject("Collision", "Extension overlaps a building, station, depot or facility",
                placement::PlacementFailure::Collision);
        for (const auto& segment : roads.segments()) {
            const auto* from = roads.find_node(segment.from_node);
            const auto* to = roads.find_node(segment.to_node);
            if (!from || !to) continue;
            const auto line = transport::segment_centerline(segment, from->position, to->position);
            const auto half_width = transport::road_corridor_type(segment.profile).total_width * 0.5;
            for (std::size_t i = 1U; i < line.size(); ++i)
                if (building::parcel_footprint_intersects_segment(part,
                        line[i - 1U].x, line[i - 1U].y, line[i].x, line[i].y, half_width) && blocks_overlap())
                    return segment.grade == transport::RoadGrade::AtGrade ?
                        reject("RoadOccupied", "Extension overlaps a surface road") :
                        reject("VerticalInfrastructureConflict",
                            "Extension crosses an overpass or underpass; in-place civil clearance is not supported here");
        }
        for (const auto& edge : network.edges()) {
            if (std::find(topology.affected_edges.begin(), topology.affected_edges.end(),
                    edge.id) != topology.affected_edges.end()) continue;
            const auto from = std::find_if(network.nodes().begin(), network.nodes().end(),
                [&](const auto& node) { return node.id == edge.from; });
            const auto to = std::find_if(network.nodes().begin(), network.nodes().end(),
                [&](const auto& node) { return node.id == edge.to; });
            if (from != network.nodes().end() && to != network.nodes().end() &&
                building::parcel_footprint_intersects_segment(part, from->x, from->z, to->x, to->z, 1.70) && blocks_overlap())
                return edge.elevation_mode == candidate.elevation_mode ?
                    reject("RailOccupied", "Extension overlaps another railway") :
                    reject("VerticalInfrastructureConflict",
                        "Extension crosses a railway on another level; in-place civil clearance is not supported here");
        }
        // Check authored lakes/rivers and resident hydrology too: these may
        // lie above the global ocean level. Filled water cells are judged by
        // the current terrain surface so stale hydrology cannot invent water.
        const auto spacing = std::clamp(terrain.config().sample_spacing, 0.25, 1.0);
        const auto columns = static_cast<std::size_t>(std::ceil(part.width / spacing));
        const auto rows = static_cast<std::size_t>(std::ceil(part.depth / spacing));
        if (columns > 10000U || rows > 10000U || columns * rows > 250000U)
            return reject("TerrainUnavailable", "Extension site is too large to validate safely");
        for (std::size_t row = 0U; row <= rows; ++row) {
            const auto z = -part.depth * 0.5 + part.depth * static_cast<double>(row) / std::max<std::size_t>(1U, rows);
            for (std::size_t col = 0U; col <= columns; ++col) {
                const auto x = -part.width * 0.5 + part.width * static_cast<double>(col) / std::max<std::size_t>(1U, columns);
                const auto world_x = part.center_x + std::cos(part.rotation) * x - std::sin(part.rotation) * z;
                const auto world_z = part.center_z + std::sin(part.rotation) * x + std::cos(part.rotation) * z;
                const auto ground = terrain.sample_render_height(world_x, world_z);
                const auto authored = terrain.sample_authored_surface(world_x, world_z);
                const auto sampled = water ? water->sample(world_x, world_z, terrain.config().sample_spacing) : terrain::WaterSample{};
                if ((authored.available && authored.water && ground < authored.water_surface - 0.05) ||
                    (sampled && ground < sampled.surface_level - 0.05))
                    return reject("WaterOccupied", "Extension overlaps water; choose a dry site or reclaim it first",
                        placement::PlacementFailure::InvalidLocation);
            }
        }
        const auto heights = terrain::sample_footprint_render_height_extrema(terrain,
            {part.center_x, part.center_z, part.width, part.depth, part.rotation});
        if (!heights || heights->minimum <= terrain.config().water_level ||
            heights->relief() > terrain::default_facility_maximum_terrain_relief)
            return reject("TerrainUneven", "Extension needs clear, dry and level terrain across its complete site",
                placement::PlacementFailure::InvalidLocation);
    }
    if (!std::isfinite(construction_cost) || construction_cost < 0.0 ||
        !std::isfinite(available_cash) || construction_cost > available_cash + 1.0e-6)
        return reject("InsufficientFunds", "Insufficient funds for station extension",
            placement::PlacementFailure::InsufficientFunds);
    result.placement.valid = true;
    result.placement.reason = result.overlap_waived ? "AnarchyOverlap" : "Ready";
    result.message = result.overlap_waived ?
        "Anarchy: spatial overlap accepted; existing objects remain, collision-free access is not guaranteed" :
        "Ready: extend in place; layout, station identity and connections retained";
    return result;
}

// The native caller supplies its current-world validator. A finance failure
// must leave the graph, station length and allocation counters untouched.
template<class Validate, class Charge>
[[nodiscard]] bool commit_station_extension(rail::RailNetwork& network,
    const StationExtensionPreview& preview, Validate&& validate, Charge&& charge,
    std::string* error = nullptr) {
    const auto fail = [&](std::string message) {
        if (error) *error = std::move(message);
        return false;
    };
    if (!preview.placement.valid) return fail("Station extension preview expired; choose the length again");
    const auto checked = std::invoke(std::forward<Validate>(validate), preview.station_id, preview.cars);
    if (!checked.placement.valid) return fail(checked.message);
    if (checked.old_platform_length != preview.old_platform_length ||
        checked.platform_length != preview.platform_length || checked.cost != preview.cost ||
        checked.anarchy != preview.anarchy || checked.overlap_waived != preview.overlap_waived)
        return fail("Station extension preview changed; choose the length again");
    const auto before = network.capture_persistent_state();
    const auto changed = network.extend_station(preview.station_id, checked.platform_length);
    if (!changed.success()) return fail(changed.error);
    const auto rollback = [&] {
        std::string reason;
        if (!network.restore_persistent_state(before, &reason))
            throw std::runtime_error("Station extension rollback failed: " + reason);
    };
    bool charged = false;
    try { charged = std::invoke(std::forward<Charge>(charge), checked.cost); }
    catch (...) { rollback(); throw; }
    if (!charged) {
        rollback();
        return fail("Station extension cancelled: construction funds changed");
    }
    return true;
}

} // namespace metroplex::app
