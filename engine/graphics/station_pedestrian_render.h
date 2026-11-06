#pragma once

#include "engine/graphics/road_render.h"
#include "engine/graphics/individual_visual.h"

#include <cstddef>
#include <cstdint>
#include <span>

namespace metroplex::rail {
struct StationPedestrianAgent;
class StationPedestrianRuntime;
}

namespace metroplex::graphics {

// These are visual representatives of the existing aggregate demand. Near
// uses the shared citizen mesh and interpolated gait, Medium uses its coarse
// mesh and four gait poses, and Far deliberately emits no individual people.
inline constexpr std::size_t maximum_station_pedestrians_near = 192U;
inline constexpr std::size_t maximum_station_pedestrians_medium = 96U;
inline constexpr std::size_t maximum_station_pedestrians_per_station_near = 96U;
inline constexpr std::size_t maximum_station_pedestrians_per_station_medium = 48U;
inline constexpr std::uint8_t station_pedestrian_visual_code = 50U;
inline constexpr unsigned station_pedestrian_phase_shift = 8U;
inline constexpr std::uint32_t station_pedestrian_phase_mask = 0xfU <<
    station_pedestrian_phase_shift;

struct StationPedestrianRenderStats {
    std::size_t input_agents = 0U;
    std::size_t visible_agents = 0U;
    std::size_t rendered_agents = 0U;
    std::size_t invalid_agents = 0U;
    std::size_t bounds_culled_agents = 0U;
    std::size_t lod_culled_agents = 0U;
    std::size_t vertices = 0U;
    std::size_t triangles = 0U;
};

// Append consumes runtime poses without mutating them or deriving a clock.
// Feet are already at the resolved station/sidewalk floor. Identity, clothing,
// accessories and stature depend only on the stable runtime ID/appearance.
// Selection is deterministic, bounded and independent of span insertion order.
[[nodiscard]] StationPedestrianRenderStats append_station_pedestrian_visuals(
    RoadRenderMesh&, std::span<const rail::StationPedestrianAgent>,
    double fixed_tick_interpolation = 1.0,
    const RoadRenderBounds* render_bounds = nullptr,
    CorridorRenderLod lod = CorridorRenderLod::Near,
    std::vector<IndividualVisualRange>* individuals = nullptr,
    std::uint32_t source = 1U);

// Separate from train geometry so an authored/generic train split cannot
// append the same people twice. The caller owns the presentation runtime.
[[nodiscard]] RoadRenderMesh build_station_pedestrian_mesh(
    const rail::StationPedestrianRuntime&, double fixed_tick_interpolation = 1.0,
    const RoadRenderBounds* render_bounds = nullptr,
    CorridorRenderLod lod = CorridorRenderLod::Near,
    StationPedestrianRenderStats* stats = nullptr,
    std::vector<IndividualVisualRange>* individuals = nullptr);

} // namespace metroplex::graphics
