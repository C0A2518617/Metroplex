#pragma once
#include "engine/assets/procgen/night_signage.h"
#include "engine/graphics/road_render.h"

namespace metroplex::graphics {
// Append a sealed 15cm lightbox, or thin cloth with top/bottom dark bars.
// Both use 16 vertices / 36 indices. No entity, object or draw call per sign.
[[nodiscard]] bool append_night_sign_panel(RoadRenderMesh& mesh,
    const assets::procgen::NightSignPanel& panel, double x, double z,
    double rotation, float ground, std::size_t vertex_limit, std::size_t index_limit);

// Adds the inserts to pre-authored mounting plates in building-local metres.
[[nodiscard]] bool append_building_signs(RoadRenderMesh& mesh,
    const assets::AssetDocument& document, std::uint64_t building_id,
    std::size_t vertex_limit, std::size_t index_limit);
} // namespace metroplex::graphics
