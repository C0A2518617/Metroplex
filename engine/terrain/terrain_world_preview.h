#pragma once

#include "engine/terrain/terrain_heightfield.h"

#include <cstdint>
#include <string>

namespace metroplex::terrain {

struct TerrainWorldPreview {
    std::uint32_t width = 0U;
    std::uint32_t height = 0U;
    double world_width = 0.0;
    double world_height = 0.0;
    std::string encoded_cells;
    double start_u = 0.5;
    double start_v = 0.5;
    double minimum_height = 0.0;
    double maximum_height = 0.0;
    double relief = 0.0;
    double water_fraction = 0.0;
    double buildable_fraction = 0.0;
    double challenging_fraction = 0.0;
    double steep_fraction = 0.0;
    std::uint64_t state_hash = 0U;
};

// Produces the compact, deterministic geographic map shown before world
// creation. Each encoded character contains a three-bit semantic land-cover
// class and a three-bit elevation shade; it is display data, not save state.
[[nodiscard]] TerrainWorldPreview build_terrain_world_preview(
    const TerrainConfig& config, std::uint32_t width = 96U,
    std::uint32_t height = 54U);

} // namespace metroplex::terrain
