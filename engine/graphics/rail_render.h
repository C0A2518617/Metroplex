#pragma once

#include "engine/graphics/road_render.h"
#include "engine/rail/rail_network.h"

namespace metroplex::graphics {

[[nodiscard]] RoadRenderMesh build_rail_mesh(const rail::RailNetwork& network, double visual_time_seconds = 0.0);

} // namespace metroplex::graphics
