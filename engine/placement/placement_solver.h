#pragma once

#include "engine/land_use/area.h"
#include "engine/transport/road_network_source.h"

#include <cstdint>
#include <span>
#include <string_view>

namespace metroplex::placement {

enum class PlacementFailure : std::uint8_t {
    None,
    InvalidLocation,
    InfrastructureConflict,
    Collision,
    InsufficientFunds,
    CapacityConstraint,
    NotConnected,
};

struct PlacementObstacle {
    double x = 0.0;
    double z = 0.0;
    double width = 1.0;
    double depth = 1.0;
    double rotation = 0.0;
    // Empty for a rectangular obstacle. The caller owns polygon vertices.
    std::span<const land_use::AreaPoint> boundary{};
};

struct PlacementRequest {
    double x = 0.0;
    double z = 0.0;
    double rotation = 0.0;
    double width = 1.0;
    double depth = 1.0;
    double construction_cost = 0.0;
    double upkeep_cost = 0.0;
    double capacity = 0.0;
    double service_coverage = 0.0;
    double road_connection_radius = 2.5;
    bool align_to_road = true;
    bool require_road_connection = true;
    bool snap_to_road = false;
    double road_setback = 0.5;
    double road_snap_radius = 32.0;
    // Align the facility's local +Z frontage toward the road before applying
    // the player's relative rotation. Symmetric and older callers opt in.
    bool face_road = false;
};

struct PlacementResult {
    bool valid = false;
    PlacementFailure failure = PlacementFailure::None;
    std::string_view reason = "InvalidLocation";
    PlacementObstacle footprint{};
    double aligned_rotation = 0.0;
    double road_distance = 0.0;
    double coverage = 0.0;
    bool road_connected = false;
    bool snapped_to_road = false;
    bool aligned_to_road = false;
    transport::RoadSegmentId road_id = 0;
};

struct PlacementRules {
    bool require_road_connection = true;
    bool reject_obstacle_collisions = true;
};

[[nodiscard]] PlacementResult solve(
    const PlacementRequest& request,
    const transport::RoadNetworkSource& roads,
    std::span<const PlacementObstacle> obstacles = {},
    PlacementRules rules = {});

} // namespace metroplex::placement
