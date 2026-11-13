#pragma once

#include "engine/transport/network_grade.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace metroplex::corridor {

// Corridor dimensions use metres throughout the authoring, simulation, and
// rendering pipelines: one world unit is one metre.
enum class TrafficHandedness : std::uint8_t { Left, Right };
inline constexpr TrafficHandedness default_traffic_handedness = TrafficHandedness::Left;
inline constexpr double corridor_width_quantum_metres = 0.1;
inline constexpr double target_world_units_per_metre = 1.0;

struct CorridorAssetId {
    std::uint64_t high = 0;
    std::uint64_t low = 0;
    friend bool operator==(const CorridorAssetId&, const CorridorAssetId&) = default;
    friend bool operator<(const CorridorAssetId& left, const CorridorAssetId& right) noexcept {
        return left.high != right.high ? left.high < right.high : left.low < right.low;
    }
    [[nodiscard]] bool valid() const noexcept { return high != 0U || low != 0U; }
};

enum class CorridorDomain : std::uint8_t { Road, Tram, Rail };
enum class CorridorOwnership : std::uint8_t { Public = 0, Private = 1 };
enum class CorridorElementType : std::uint8_t {
    VehicleLane,
    Sidewalk,
    Median,
    Separator,
    Shoulder,
    ParkingLane,
    Decoration,
    BikeLane,
    TramTrack,
    RailTrack,
    Platform,
};
enum class CorridorDirection : std::uint8_t { None, Forward, Backward, Bidirectional };
enum class CorridorSurface : std::uint8_t { Asphalt, Concrete, Paving, Ballast, Platform };
enum class RoadAppearance : std::uint8_t { Standard, Residential, Station, Arterial };
enum class CorridorMode : std::uint32_t {
    None = 0,
    Pedestrian = 1U << 0U,
    GeneralVehicle = 1U << 1U,
    Bus = 1U << 2U,
    Taxi = 1U << 3U,
    Freight = 1U << 4U,
    Emergency = 1U << 5U,
    Bicycle = 1U << 6U,
    Tram = 1U << 7U,
    Rail = 1U << 8U,
};

[[nodiscard]] constexpr std::uint32_t mode_mask(CorridorMode mode) noexcept {
    return static_cast<std::uint32_t>(mode);
}
[[nodiscard]] constexpr std::uint32_t operator|(CorridorMode left, CorridorMode right) noexcept {
    return mode_mask(left) | mode_mask(right);
}
[[nodiscard]] constexpr std::uint32_t operator|(std::uint32_t left, CorridorMode right) noexcept {
    return left | mode_mask(right);
}

struct CorridorElement {
    std::uint32_t id = 0;
    CorridorElementType type = CorridorElementType::VehicleLane;
    double width = 0.0;
    CorridorDirection direction = CorridorDirection::None;
    std::uint32_t allowed_modes = 0U;
    CorridorSurface surface = CorridorSurface::Asphalt;
    bool supports_building_access = false;
    bool supports_zoning = false;
    double maximum_speed_kmh = 0.0;
    double capacity = 0.0;
};

struct CorridorGeometryRules {
    double minimum_curve_radius = 0.0;
    double maximum_grade = transport::network_maximum_average_grade;
};

struct CorridorNodeRules {
    bool allow_at_grade_intersections = true;
    bool reject_unsupported_intersections = true;
};

struct CorridorSimulationRules {
    double free_flow_cost = 1.0;
};

struct CorridorConstructionRules {
    // Stored as the cost of a stable reference length so existing corridor
    // assets and saves retain their economics. Player construction is charged
    // continuously per metre; graph segmentation must never affect price.
    double capital_cost_per_reference_length = 20.0;  // 30万円/m at 300,000 yen per unit
    double maintenance_cost_per_segment = 0.2;
    double maintenance_cost_per_capacity = 0.001;
};

inline constexpr double road_construction_reference_length_metres = 20.0;

[[nodiscard]] constexpr double road_construction_cost_per_metre(
    double reference_length_cost) noexcept {
    return reference_length_cost / road_construction_reference_length_metres;
}

[[nodiscard]] constexpr double road_construction_cost(
    double length_metres, double reference_length_cost) noexcept {
    return length_metres <= 0.0 || reference_length_cost <= 0.0 ? 0.0 :
        length_metres * road_construction_cost_per_metre(reference_length_cost);
}

struct CorridorVisualStyle {
    CorridorSurface surface = CorridorSurface::Asphalt;
    double lane_visual_width = 3.2;
    double marking_width = 0.1;
    double curb_width = 0.15;
    bool median = false;
    std::uint32_t legacy_profile_code = 1U;
    RoadAppearance road_appearance = RoadAppearance::Standard;
};

struct CorridorDefinition {
    CorridorAssetId asset_id{};
    std::uint32_t revision = 1U;
    std::string name;
    CorridorDomain domain = CorridorDomain::Road;
    CorridorOwnership ownership = CorridorOwnership::Public;
    std::vector<CorridorElement> elements;
    // Distance from the ordered cross section's left edge to the authoritative
    // corridor centreline. Omitted keeps the legacy geometric midpoint.
    std::optional<double> centerline_offset_from_left;
    CorridorGeometryRules geometry_rules{};
    CorridorNodeRules node_rules{};
    CorridorSimulationRules simulation_rules{};
    CorridorConstructionRules construction_rules{};
    CorridorVisualStyle visual_style{};
};

struct RuntimeCorridorBand {
    std::uint32_t element_id = 0;
    CorridorElementType type = CorridorElementType::VehicleLane;
    double minimum_offset = 0.0;
    double maximum_offset = 0.0;
    CorridorDirection direction = CorridorDirection::None;
    std::uint32_t allowed_modes = 0U;
    CorridorSurface surface = CorridorSurface::Asphalt;
    bool supports_building_access = false;
    bool supports_zoning = false;
    double maximum_speed_kmh = 0.0;
    double capacity = 0.0;
};

struct RuntimeDirectionGroup {
    CorridorDirection direction = CorridorDirection::None;
    std::uint32_t allowed_modes = 0U;
    std::uint32_t lane_count = 0U;
    double capacity = 0.0;
    double maximum_speed_kmh = 0.0;
};

struct RuntimeCorridorType {
    CorridorAssetId asset_id{};
    std::uint32_t asset_revision = 0U;
    std::uint64_t content_hash = 0U;
    CorridorDomain domain = CorridorDomain::Road;
    double total_width = 0.0;
    double left_extent = 0.0;
    double right_extent = 0.0;
    bool supports_building_access_left = false;
    bool supports_building_access_right = false;
    bool supports_zoning_left = false;
    bool supports_zoning_right = false;
    double building_access_edge_left = 0.0;
    double building_access_edge_right = 0.0;
    double zoning_edge_left = 0.0;
    double zoning_edge_right = 0.0;
    double nominal_direction_capacity = 0.0;
    double free_flow_cost = 1.0;
    CorridorGeometryRules geometry_rules{};
    CorridorNodeRules node_rules{};
    CorridorConstructionRules construction_rules{};
    CorridorVisualStyle visual_style{};
    std::vector<RuntimeCorridorBand> bands;
    std::vector<RuntimeDirectionGroup> direction_groups;
};

struct CorridorCompileResult {
    RuntimeCorridorType runtime{};
    std::string error;
    [[nodiscard]] bool success() const noexcept { return error.empty(); }
};

[[nodiscard]] CorridorCompileResult compile_corridor_definition(const CorridorDefinition& definition);

} // namespace metroplex::corridor
