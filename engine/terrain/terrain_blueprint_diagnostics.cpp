#include "engine/terrain/terrain_blueprint_diagnostics.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>
#include <stdexcept>

namespace metroplex::terrain {
namespace {

double orientation(TerrainPoint a, TerrainPoint b, TerrainPoint c) noexcept {
    return (b.x - a.x) * (c.z - a.z) - (b.z - a.z) * (c.x - a.x);
}

bool proper_intersection(TerrainPoint a, TerrainPoint b, TerrainPoint c,
    TerrainPoint d) noexcept {
    const double ab_c = orientation(a, b, c);
    const double ab_d = orientation(a, b, d);
    const double cd_a = orientation(c, d, a);
    const double cd_b = orientation(c, d, b);
    return ((ab_c > 1.0e-8 && ab_d < -1.0e-8) || (ab_c < -1.0e-8 && ab_d > 1.0e-8)) &&
        ((cd_a > 1.0e-8 && cd_b < -1.0e-8) || (cd_a < -1.0e-8 && cd_b > 1.0e-8));
}

std::size_t river_self_intersections(const TerrainRiver& river) noexcept {
    std::size_t count = 0U;
    for (std::size_t first = 1U; first < river.centerline.size(); ++first) {
        for (std::size_t second = first + 2U; second < river.centerline.size(); ++second) {
            if (proper_intersection(river.centerline[first - 1U].position,
                river.centerline[first].position, river.centerline[second - 1U].position,
                river.centerline[second].position)) ++count;
        }
    }
    return count;
}

} // namespace

TerrainBlueprintRaster rasterize_terrain_blueprint(const TerrainBlueprint& blueprint,
    double extent, std::uint32_t resolution) {
    if (!std::isfinite(extent) || extent < 1'024.0 || extent > 65'536.0) {
        throw std::invalid_argument("terrain blueprint raster extent must be in [1024, 65536]");
    }
    if (resolution < 32U || resolution > 2'048U) {
        throw std::invalid_argument("terrain blueprint raster resolution must be in [32, 2048]");
    }
    std::string validation_error;
    if (!blueprint.validate(&validation_error)) {
        throw std::invalid_argument("cannot rasterize invalid terrain blueprint: " + validation_error);
    }

    TerrainBlueprintRaster result{};
    result.resolution = resolution;
    result.extent = extent;
    const std::size_t sample_count = static_cast<std::size_t>(resolution) * resolution;
    result.samples.resize(sample_count);
    result.slopes.assign(sample_count, 0.0F);
    const double spacing = extent / static_cast<double>(resolution - 1U);
    const double half = extent * 0.5;
    for (std::uint32_t z = 0U; z < resolution; ++z) {
        const double world_z = -half + static_cast<double>(z) * spacing;
        for (std::uint32_t x = 0U; x < resolution; ++x) {
            const double world_x = -half + static_cast<double>(x) * spacing;
            result.samples[static_cast<std::size_t>(z) * resolution + x] =
                blueprint.sample_preview(world_x, world_z);
        }
    }

    auto height_at = [&](std::uint32_t x, std::uint32_t z) {
        return result.samples[static_cast<std::size_t>(z) * resolution + x].design_height;
    };
    std::size_t water = 0U;
    std::size_t buildable = 0U;
    std::size_t challenging = 0U;
    std::size_t steep = 0U;
    double slope_sum = 0.0;
    result.diagnostics.minimum_height = std::numeric_limits<double>::infinity();
    result.diagnostics.maximum_height = -std::numeric_limits<double>::infinity();
    for (std::uint32_t z = 0U; z < resolution; ++z) {
        for (std::uint32_t x = 0U; x < resolution; ++x) {
            const std::size_t index = static_cast<std::size_t>(z) * resolution + x;
            const auto& sample = result.samples[index];
            result.diagnostics.minimum_height = std::min(result.diagnostics.minimum_height, sample.design_height);
            result.diagnostics.maximum_height = std::max(result.diagnostics.maximum_height, sample.design_height);
            const std::uint32_t left = x == 0U ? x : x - 1U;
            const std::uint32_t right = x + 1U >= resolution ? x : x + 1U;
            const std::uint32_t top = z == 0U ? z : z - 1U;
            const std::uint32_t bottom = z + 1U >= resolution ? z : z + 1U;
            const double dx_distance = std::max(spacing, static_cast<double>(right - left) * spacing);
            const double dz_distance = std::max(spacing, static_cast<double>(bottom - top) * spacing);
            const double dx = (height_at(right, z) - height_at(left, z)) / dx_distance;
            const double dz = (height_at(x, bottom) - height_at(x, top)) / dz_distance;
            const double slope = std::hypot(dx, dz);
            result.slopes[index] = static_cast<float>(slope);
            slope_sum += slope;
            result.diagnostics.maximum_slope = std::max(result.diagnostics.maximum_slope, slope);
            if (sample.water) {
                ++water;
            } else if (slope <= 0.08) {
                ++buildable;
            } else if (slope <= 0.15) {
                ++challenging;
            } else {
                ++steep;
            }
        }
    }

    result.diagnostics.samples = sample_count;
    result.diagnostics.relief = result.diagnostics.maximum_height - result.diagnostics.minimum_height;
    const double denominator = static_cast<double>(sample_count);
    result.diagnostics.water_fraction = static_cast<double>(water) / denominator;
    result.diagnostics.buildable_le_8_fraction = static_cast<double>(buildable) / denominator;
    result.diagnostics.challenging_8_15_fraction = static_cast<double>(challenging) / denominator;
    result.diagnostics.steep_gt_15_fraction = static_cast<double>(steep) / denominator;
    result.diagnostics.mean_slope = slope_sum / denominator;
    result.diagnostics.state_hash = blueprint.state_hash();

    for (const auto& river : blueprint.rivers()) {
        result.diagnostics.river_self_intersections += river_self_intersections(river);
        for (std::size_t index = 1U; index < river.centerline.size(); ++index) {
            if (river.centerline[index].elevation >
                river.centerline[index - 1U].elevation + 1.0e-6) {
                ++result.diagnostics.river_uphill_segments;
            }
        }
    }

    std::vector<std::uint8_t> visited(sample_count, 0U);
    std::size_t largest_component = 0U;
    std::size_t start_index = 0U;
    double nearest_start_distance = std::numeric_limits<double>::infinity();
    for (std::uint32_t z = 0U; z < resolution; ++z) {
        const double world_z = -half + static_cast<double>(z) * spacing;
        for (std::uint32_t x = 0U; x < resolution; ++x) {
            const double world_x = -half + static_cast<double>(x) * spacing;
            const double start_distance = std::hypot(world_x - blueprint.start_site().center.x,
                world_z - blueprint.start_site().center.z);
            if (start_distance < nearest_start_distance) {
                nearest_start_distance = start_distance;
                start_index = static_cast<std::size_t>(z) * resolution + x;
            }
        }
    }

    constexpr std::int32_t offsets_x[]{-1, 1, 0, 0};
    constexpr std::int32_t offsets_z[]{0, 0, -1, 1};
    for (std::size_t origin = 0U; origin < sample_count; ++origin) {
        if (visited[origin] != 0U || result.samples[origin].water || result.slopes[origin] > 0.08F) continue;
        const bool is_start_component = origin == start_index;
        bool contains_start = is_start_component;
        bool reaches_edge = false;
        std::size_t component_size = 0U;
        std::queue<std::size_t> pending;
        pending.push(origin);
        visited[origin] = 1U;
        while (!pending.empty()) {
            const std::size_t current = pending.front();
            pending.pop();
            ++component_size;
            contains_start = contains_start || current == start_index;
            const std::uint32_t x = static_cast<std::uint32_t>(current % resolution);
            const std::uint32_t z = static_cast<std::uint32_t>(current / resolution);
            reaches_edge = reaches_edge || x == 0U || z == 0U || x + 1U == resolution || z + 1U == resolution;
            for (std::size_t direction = 0U; direction < 4U; ++direction) {
                const std::int32_t nx = static_cast<std::int32_t>(x) + offsets_x[direction];
                const std::int32_t nz = static_cast<std::int32_t>(z) + offsets_z[direction];
                if (nx < 0 || nz < 0 || nx >= static_cast<std::int32_t>(resolution) ||
                    nz >= static_cast<std::int32_t>(resolution)) continue;
                const std::size_t next = static_cast<std::size_t>(nz) * resolution +
                    static_cast<std::size_t>(nx);
                if (visited[next] != 0U || result.samples[next].water || result.slopes[next] > 0.08F) continue;
                visited[next] = 1U;
                pending.push(next);
            }
        }
        largest_component = std::max(largest_component, component_size);
        if (contains_start && reaches_edge) result.diagnostics.start_has_roadable_escape = true;
    }
    result.diagnostics.largest_connected_buildable_fraction =
        static_cast<double>(largest_component) / denominator;
    return result;
}

} // namespace metroplex::terrain
