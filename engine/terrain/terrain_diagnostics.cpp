#include "engine/terrain/terrain_diagnostics.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace metroplex::terrain {

TerrainDiagnostics analyze_terrain(const TerrainHeightfield& terrain, const WaterGeographySnapshot* water) noexcept {
    TerrainDiagnostics result{};
    result.minimum_height = std::numeric_limits<double>::infinity();
    result.maximum_height = -std::numeric_limits<double>::infinity();
    std::size_t buildable = 0;
    for (const auto* page : terrain.resident_pages()) {
        for (std::uint32_t z = 0; z < page->resolution; ++z) {
            for (std::uint32_t x = 0; x < page->resolution; ++x) {
                const auto height = static_cast<double>(page->heights[static_cast<std::size_t>(z) * page->resolution + x]);
                result.minimum_height = std::min(result.minimum_height, height);
                result.maximum_height = std::max(result.maximum_height, height);
                result.mean_height += height;
                const auto world_x = static_cast<double>(page->coord.x) * terrain.page_extent() + x * page->sample_spacing;
                const auto world_z = static_cast<double>(page->coord.z) * terrain.page_extent() + z * page->sample_spacing;
                if (const auto gradient = terrain.sample_gradient(world_x, world_z)) {
                    const auto slope = std::hypot(gradient.dx, gradient.dz);
                    result.mean_slope += slope;
                    result.maximum_slope = std::max(result.maximum_slope, slope);
                    const auto authored = terrain.sample_authored_surface(world_x, world_z);
                    const bool dry_land = authored.available ?
                        (!authored.water || height > authored.water_surface + 0.25) :
                        (!terrain_has_standing_water(terrain.config().fixture) ||
                            height >= terrain.config().water_level);
                    if (dry_land && slope <= 0.15) ++buildable;
                }
                ++result.samples;
            }
        }
    }
    if (result.samples == 0U) result.minimum_height = result.maximum_height = 0.0;
    else {
        result.mean_height /= static_cast<double>(result.samples);
        result.mean_slope /= static_cast<double>(result.samples);
        result.buildable_fraction = static_cast<double>(buildable) / static_cast<double>(result.samples);
    }
    if (water != nullptr) {
        result.water_cells = water->metrics().cells;
        result.water_area = water->metrics().water_area;
        result.state_hash = water->state_hash();
    }
    return result;
}

} // namespace metroplex::terrain
