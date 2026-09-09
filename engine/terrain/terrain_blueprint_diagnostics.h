#pragma once

#include "engine/terrain/terrain_blueprint.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace metroplex::terrain {

struct TerrainBlueprintDiagnostics {
    std::size_t samples = 0;
    double minimum_height = 0.0;
    double maximum_height = 0.0;
    double relief = 0.0;
    double water_fraction = 0.0;
    double buildable_le_8_fraction = 0.0;
    double challenging_8_15_fraction = 0.0;
    double steep_gt_15_fraction = 0.0;
    double largest_connected_buildable_fraction = 0.0;
    double maximum_slope = 0.0;
    double mean_slope = 0.0;
    bool start_has_roadable_escape = false;
    std::size_t river_uphill_segments = 0;
    std::size_t river_self_intersections = 0;
    std::uint64_t state_hash = 0;
};

struct TerrainBlueprintRaster {
    std::uint32_t resolution = 0;
    double extent = 0.0;
    std::vector<TerrainBlueprintSample> samples;
    std::vector<float> slopes;
    TerrainBlueprintDiagnostics diagnostics{};
};

[[nodiscard]] TerrainBlueprintRaster rasterize_terrain_blueprint(
    const TerrainBlueprint& blueprint, double extent, std::uint32_t resolution);

} // namespace metroplex::terrain
