#pragma once

#include "engine/graphics/road_render.h"
#include "engine/land_use/area.h"

namespace metroplex::terrain { class TerrainHeightfield; }

namespace metroplex::graphics {
// An area is derived entirely from its saved boundary. Rebuild after an area
// edit or a terrain edit affecting its bounds.
[[nodiscard]] RoadRenderMesh build_area_mesh(const land_use::PlacedArea& area,
    const terrain::TerrainHeightfield* terrain = nullptr);
}
