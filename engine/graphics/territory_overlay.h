#pragma once

#include "engine/graphics/road_render.h"
#include "engine/regional/municipal_territory.h"
#include "engine/terrain/terrain_heightfield.h"

#include <array>
#include <optional>
#include <span>

namespace metroplex::graphics {

// Stable, well-separated colour per municipality id (golden-angle hues).
[[nodiscard]] std::array<float, 3> municipality_color(regional::MunicipalityId municipality) noexcept;

struct TerritoryBrushRing {
    double x = 0.0;
    double z = 0.0;
    double radius = 0.0;
    bool erase = false;
};

// Painted territory drawn on the ground like the zoning overlay: a
// translucent fill per cell and an opaque edge wherever the owner changes.
RoadRenderMesh territory_overlay_mesh(std::span<const regional::TerritoryCell> cells, double cell_size,
    const terrain::TerrainHeightfield* terrain, std::optional<TerritoryBrushRing> brush = {});

} // namespace metroplex::graphics
