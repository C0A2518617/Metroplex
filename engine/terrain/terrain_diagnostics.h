#pragma once

#include "engine/terrain/terrain_heightfield.h"
#include "engine/terrain/water_geography.h"

#include <cstddef>
#include <cstdint>

namespace metroplex::terrain {

struct TerrainDiagnostics {
    std::size_t samples = 0;
    double minimum_height = 0.0;
    double maximum_height = 0.0;
    double mean_height = 0.0;
    double maximum_slope = 0.0;
    double mean_slope = 0.0;
    double buildable_fraction = 0.0;
    std::size_t water_cells = 0;
    double water_area = 0.0;
    std::uint64_t state_hash = 0;
};

[[nodiscard]] TerrainDiagnostics analyze_terrain(
    const TerrainHeightfield& terrain, const WaterGeographySnapshot* water = nullptr) noexcept;

} // namespace metroplex::terrain
