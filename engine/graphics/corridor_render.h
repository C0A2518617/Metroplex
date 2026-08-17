#pragma once

#include "engine/corridor/corridor_definition.h"

#include <cstdint>
#include <vector>

namespace metroplex::graphics {

enum class CorridorRenderLod : std::uint8_t { Near, Medium, Far };
enum class CorridorRenderBandRole : std::uint8_t { Element, ElementBoundary, LaneMarking };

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
    std::vector<CorridorRenderBand> bands;
};

[[nodiscard]] CorridorRenderSection build_corridor_render_section(
    const corridor::RuntimeCorridorType& runtime, CorridorRenderLod lod);
[[nodiscard]] CorridorRenderLod corridor_render_lod_for_camera(double world_height) noexcept;

} // namespace metroplex::graphics
