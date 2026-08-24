#pragma once

#include "engine/corridor/corridor_definition.h"

#include <cstdint>
#include <vector>

namespace metroplex::graphics {

enum class CorridorRenderLod : std::uint8_t { Near, Medium, Far };

// Road geometry and furniture use screen-scale bands rather than individual
// object distances.  Keep the public thresholds together so the app can use
// the same values for pre-warm and hysteresis instead of duplicating magic
// numbers around the render loop.
inline constexpr double corridor_near_maximum_world_height = 220.0;
inline constexpr double corridor_medium_maximum_world_height = 1400.0;
inline constexpr double corridor_lod_hysteresis_ratio = 0.12;
enum class CorridorRenderBandRole : std::uint8_t { Element, ElementBoundary, LaneMarking };
enum class RoadCenterlineStyle : std::uint8_t { None, WhiteDashed, WhiteSolid, YellowSolid, DoubleYellow };
enum class RoadPresentationClass : std::uint8_t { Local, Collector, Arterial, Expressway };

struct RoadPresentationProfile {
    RoadPresentationClass road_class = RoadPresentationClass::Local;
    std::size_t lane_count = 0U;
    std::size_t backward_lanes = 0U;
    std::size_t forward_lanes = 0U;
    double maximum_speed_kmh = 0.0;
    bool has_median = false;
    bool has_outer_sidewalks = false;
    bool metre_scale = false;
};

// Presentation policy inferred from the compiled Corridor.  Keeping this out
// of the persisted definition preserves Save v2 while the Road Builder does
// not yet expose jurisdiction-specific traffic-regulation markings.
struct RoadMarkingPolicy {
    RoadCenterlineStyle centerline = RoadCenterlineStyle::WhiteDashed;
    bool lane_dividers = true;
    bool edge_lines = true;
    bool median_edge_lines = true;
    bool inferred_divider = false;
};

struct CorridorRenderBand {
    double minimum_offset = 0.0;
    double maximum_offset = 0.0;
    corridor::CorridorElementType element_type = corridor::CorridorElementType::VehicleLane;
    corridor::CorridorSurface surface = corridor::CorridorSurface::Asphalt;
    CorridorRenderBandRole role = CorridorRenderBandRole::Element;
    bool dashed = false;
    bool yellow = false;
};

struct CorridorRenderSection {
    double left_extent = 0.0;
    double right_extent = 0.0;
    bool inferred_median = false;
    std::vector<CorridorRenderBand> bands;
};

[[nodiscard]] CorridorRenderSection build_corridor_render_section(
    const corridor::RuntimeCorridorType& runtime, CorridorRenderLod lod);
[[nodiscard]] RoadMarkingPolicy road_marking_policy(
    const corridor::RuntimeCorridorType& runtime) noexcept;
[[nodiscard]] RoadPresentationProfile road_presentation_profile(
    const corridor::RuntimeCorridorType& runtime) noexcept;
[[nodiscard]] CorridorRenderLod corridor_render_lod_for_camera(double world_height) noexcept;
[[nodiscard]] CorridorRenderLod corridor_render_lod_for_camera(
    double world_height, CorridorRenderLod current) noexcept;

} // namespace metroplex::graphics
