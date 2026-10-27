#pragma once
#include "engine/transport/road_pedestrian_access.h"

#include "engine/rail/rail_network.h"
#include "engine/transport/road_network.h"

#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <vector>



namespace metroplex::rail {

// Authoring coordinates are metres: x=along the tracks, z=across the tracks,
// y=height above the station formation. No normalized footprint coordinates.
struct StationPedestrianPoint {
    double x = 0., y = 0., z = 0.;
    friend bool operator==(const StationPedestrianPoint&, const StationPedestrianPoint&) = default;
};
enum class StationPedestrianAccess : std::uint8_t { Unpaid, Paid };
enum class StationPedestrianNodeKind : std::uint8_t { Entrance, Landing, Gate, Bridge, Platform };
enum class StationPedestrianEdgeKind : std::uint8_t { Walk, Stairs, Gate, Bridge, Elevator, GroundApproach, CurbStep };
struct StationPedestrianNode {
    StationPedestrianPoint position;
    StationPedestrianNodeKind kind = StationPedestrianNodeKind::Landing;
    StationPedestrianAccess access = StationPedestrianAccess::Unpaid;
    int track_index = -1;
    // Unit public-facing normal for Entrance nodes (station local x/z).
    double outward_x = 0., outward_z = 0.;
    // Explicit author opt-in for the existing unpaved public approach outside
    // the apron. This neither builds paving nor reserves land. Zero requires
    // sidewalk contact; the supported bounded terrain approach is at most 2 m.
    double maximum_ground_approach_metres = 0., ground_approach_width_metres = .8;
};
struct StationPedestrianEdge {
    std::uint32_t from = 0U, to = 0U; // Indices in definition.nodes.
    StationPedestrianEdgeKind kind = StationPedestrianEdgeKind::Walk;
    double width_metres = 1.2, headroom_metres = 2.1;
    bool bidirectional = true, enabled = true;
    // Excludes endpoint nodes. Stair treads/landings are explicit floor points.
    std::vector<StationPedestrianPoint> via;
};
struct StationPedestrianQueueRegion {
    unsigned track_index = 0U;
    std::uint32_t platform_node = 0U;
    double first_along = 0., last_along = 0.;
    double minimum_lateral = 0., maximum_lateral = 0.;
    double floor_height = 0., aisle_lateral = 0.;
    // Optional authored detour to the positive-along aisle. Used only for
    // destinations beyond its last point; reverse it for departures.
    std::vector<StationPedestrianPoint> positive_aisle_via;
};
struct StationPedestrianExclusion {
    double first_along = 0., last_along = 0.;
    double minimum_lateral = 0., maximum_lateral = 0.;
};
struct StationPedestrianRouteDefinition {
    std::string key;
    std::uint32_t revision = 1U;
    std::vector<StationPedestrianNode> nodes;
    std::vector<StationPedestrianEdge> edges;
    std::vector<std::uint32_t> sidewalk_ports; // Unpaid entrance node indices.
    std::vector<StationPedestrianQueueRegion> queue_regions;
    // Author-owned furniture, columns, stairwells and other unavailable floors.
    std::vector<StationPedestrianExclusion> queue_exclusions;
};
struct StationPedestrianTransform {
    double x = 0., z = 0., elevation = 0., heading = 0.;
};
struct StationPedestrianPath {
    std::vector<StationPedestrianPoint> points; // World coordinates, feet on floor.
    // kinds[i] describes points[i] -> points[i+1].
    std::vector<StationPedestrianEdgeKind> kinds;
    double length_metres = 0.;
    double gate_distance_metres = -1.;
    [[nodiscard]] bool valid() const noexcept { return points.size() >= 2U; }
};
enum class StationSidewalkStatus : std::uint8_t {
    Connected, UnsupportedStation, InvalidDefinition, NoTouchingSidewalk, Blocked
};
struct StationSidewalkConnection {
    StationSidewalkStatus status = StationSidewalkStatus::NoTouchingSidewalk;
    transport::RoadSegmentId segment_id = 0U;
    std::uint32_t entrance_node = 0U;
    // Actual sidewalk, plus only the explicitly authored short ground approach.
    StationPedestrianPath path;
    bool ground_approach = false; // Bounded existing terrain or authored public paving.
    double ground_approach_metres = 0.; // Apron edge to actual sidewalk outer edge.
    bool unpaved_approach = false; // Any center/shoulder sample uses bare terrain.
    [[nodiscard]] bool connected() const noexcept { return status == StationSidewalkStatus::Connected; }
};
struct StationPedestrianObstacle {
    building::ParcelFootprint footprint;
    double minimum_height = -std::numeric_limits<double>::infinity();
    double maximum_height = std::numeric_limits<double>::infinity();
    bool walkable_top = false; // Existing authored PublicApproach floor only.
};
struct StationPedestrianRoutes {
    StationPedestrianRouteDefinition definition;
    StationPedestrianTransform transform;
    StationSidewalkConnection sidewalk;
    std::uint64_t signature = 0U;
    // Read-only physical exclusions resolved at synchronization, never saved.
    std::vector<StationPedestrianObstacle> obstacles;
};

[[nodiscard]] bool validate_station_pedestrian_routes(
    const StationPedestrianRouteDefinition&, std::string* error = nullptr);
[[nodiscard]] StationPedestrianPoint station_pedestrian_world_point(
    StationPedestrianPoint, const StationPedestrianTransform&) noexcept;
[[nodiscard]] StationPedestrianRouteDefinition make_surface_local_station_pedestrian_routes(const RailStation&);
[[nodiscard]] StationPedestrianRouteDefinition make_surface_central_station_pedestrian_routes(const RailStation&);
[[nodiscard]] StationPedestrianPath resolve_station_pedestrian_path(
    const StationPedestrianRouteDefinition&, const StationPedestrianTransform&,
    std::uint32_t from, std::uint32_t to, double minimum_width_metres = .60);
[[nodiscard]] StationSidewalkConnection discover_station_sidewalk_connection(
    const transport::RoadPedestrianAccessQuery&,
    const StationPedestrianRouteDefinition&, const StationPedestrianTransform&,
    const transport::RoadNetworkSource&, const terrain::TerrainHeightfield* = nullptr,
    std::span<const transport::RoadSegmentCorridorBinding> = {},
    std::span<const building::ParcelFootprint> obstacles = {}, const RailNetwork* rails = nullptr,
    std::span<const transport::RoadDrivewayAccess> driveway_accesses = {});
// Shared physical sidewalk discovery for non-station authored public entrances.
// Does not require platform/gate metadata; retains the same road, prop, slope,
// junction, crossing and bounded ground-approach checks as station access.
[[nodiscard]] StationSidewalkConnection discover_public_sidewalk_connection(
    const transport::RoadPedestrianAccessQuery&,
    const StationPedestrianNode& port, const StationPedestrianTransform&,
    const transport::RoadNetworkSource&, const terrain::TerrainHeightfield*,
    std::span<const transport::RoadSegmentCorridorBinding> = {},
    std::span<const building::ParcelFootprint> obstacles = {}, const RailNetwork* rails = nullptr,
    std::span<const transport::RoadDrivewayAccess> driveway_accesses = {},
    double pedestrian_clearance_radius = .36);
[[nodiscard]] StationPedestrianRoutes make_station_pedestrian_routes(
    const transport::RoadPedestrianAccessQuery&,
    const RailStation&, double heading, double formation_elevation,
    const transport::RoadNetworkSource* roads, const terrain::TerrainHeightfield* terrain = nullptr,
    std::span<const transport::RoadSegmentCorridorBinding> bindings = {},
    std::span<const building::ParcelFootprint> obstacles = {}, const RailNetwork* rails = nullptr,
    std::span<const transport::RoadDrivewayAccess> driveway_accesses = {});
// door_along must come from the actual shared formation/stop/door contract.
// Returns false for unavailable slots; never expands a queue beyond safe floor.
[[nodiscard]] bool station_pedestrian_queue_point(const StationPedestrianRouteDefinition&,
    unsigned track_index, double door_along, unsigned slot, StationPedestrianPoint& local_point);
[[nodiscard]] StationPedestrianPath station_pedestrian_inbound_path(
    const StationPedestrianRoutes&, unsigned track_index, double door_along, unsigned slot = 0U);
[[nodiscard]] StationPedestrianPath station_pedestrian_outbound_path(
    const StationPedestrianRoutes&, unsigned track_index, double door_along, unsigned slot = 0U);
[[nodiscard]] StationPedestrianPath reverse_station_pedestrian_path(const StationPedestrianPath&);
[[nodiscard]] std::string_view station_sidewalk_status_message(StationSidewalkStatus) noexcept;

} // namespace metroplex::rail
