#pragma once
#include "engine/assets/procgen/night_signage.h"
#include "engine/graphics/road_render.h"

namespace metroplex::graphics {
// Append one sealed, 15cm lightbox: two printed quads + four dark edge quads,
// 16 vertices / 36 indices. No entity, object, instance or draw call per sign.
[[nodiscard]] bool append_night_sign_panel(RoadRenderMesh& mesh,
    const assets::procgen::NightSignPanel& panel, double x, double z,
    double rotation, float ground, std::size_t vertex_limit, std::size_t index_limit);
} // namespace metroplex::graphics
