#pragma once

#include "engine/building/parcel_footprint.h"
#include "engine/graphics/vegetation_render_data.h"
#include "engine/land_use/area.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <span>
#include <vector>

namespace metroplex::graphics {

// Space for tree crowns and far-LOD stand crowns outside the physical site.
inline constexpr double vegetation_facility_clearance = 16.0;

struct VegetationFacilityExclusion {
    double x, z, half_width, half_depth, c, s, extent_x, extent_z;
    std::vector<land_use::AreaPoint> boundary;

    [[nodiscard]] bool intersects(const RoadRenderBounds& bounds, double extra = 0.0) const noexcept {
        const double margin = (std::abs(c) + std::abs(s)) * extra;
        return x + extent_x + margin >= bounds.minimum_x && x - extent_x - margin <= bounds.maximum_x &&
            z + extent_z + margin >= bounds.minimum_y && z - extent_z - margin <= bounds.maximum_y;
    }
    [[nodiscard]] bool contains(double px, double pz, double extra = 0.0) const noexcept {
        if (!boundary.empty()) {
            if (std::abs(px - x) > extent_x + extra || std::abs(pz - z) > extent_z + extra) return false;
            const land_use::AreaPoint point{px, pz};
            return extra > 0.0 ? land_use::area_intersects_segment(boundary, point, point, extra) :
                land_use::area_contains_point(boundary, point);
        }
        const double dx = px - x, dz = pz - z;
        return std::abs(dx*c + dz*s) <= half_width + extra &&
            std::abs(-dx*s + dz*c) <= half_depth + extra;
    }
};

[[nodiscard]] inline std::vector<VegetationFacilityExclusion> vegetation_facility_exclusions(
    std::span<const building::ParcelFootprint> footprints,
    std::span<const land_use::PlacedArea> areas = {}) {
    std::vector<VegetationFacilityExclusion> result;
    result.reserve(footprints.size() + areas.size());
    for (const auto& p : footprints) {
        if (!std::isfinite(p.center_x) || !std::isfinite(p.center_z) ||
            !std::isfinite(p.width) || !std::isfinite(p.depth) ||
            !std::isfinite(p.rotation) || p.width <= 0.0 || p.depth <= 0.0) continue;
        const double c = std::cos(p.rotation), s = std::sin(p.rotation);
        const double w = p.width*.5 + vegetation_facility_clearance;
        const double d = p.depth*.5 + vegetation_facility_clearance;
        result.push_back({p.center_x, p.center_z, w, d, c, s,
            std::abs(c)*w + std::abs(s)*d, std::abs(s)*w + std::abs(c)*d, {}});
    }
    for (const auto& area : areas) {
        const auto bounds = land_use::area_bounds(area.boundary);
        const double width = (bounds.max_x - bounds.min_x) * .5;
        const double depth = (bounds.max_z - bounds.min_z) * .5;
        result.push_back({bounds.min_x + width, bounds.min_z + depth,
            width, depth, 1.0, 0.0, width, depth, area.boundary});
    }
    return result;
}

struct VegetationAllowedRange { std::size_t first = 0U, count = 0U; };
struct VegetationTileExclusionMask {
    bool restricted = false;
    std::array<std::vector<VegetationAllowedRange>, vegetation_prototype_count> allowed;
};

// Old GPU tiles can remain visible during a multi-frame replacement. Build
// contiguous safe draw ranges once per tile/site change instead of removing
// the entire tile or uploading new buffers on the render thread.
[[nodiscard]] inline VegetationTileExclusionMask vegetation_tile_exclusion_mask(
    const PreparedVegetationTile& tile, std::span<const VegetationFacilityExclusion> sites) {
    VegetationTileExclusionMask result;
    const RoadRenderBounds bounds{tile.id.x*512.0, tile.id.z*512.0,
        (tile.id.x+1.0)*512.0, (tile.id.z+1.0)*512.0};
    // Stand proxies cover a 32 m cell; their bounds extend 24 m from centre.
    constexpr double stand_radius = 24.0;
    if (std::none_of(sites.begin(), sites.end(), [&](const auto& site) {
        return site.intersects(bounds, stand_radius);
    })) return result;
    for (std::size_t variant = 0U; variant < vegetation_prototype_count; ++variant) {
        const auto instances = tile.instances[variant];
        auto& ranges = result.allowed[variant];
        std::size_t first = 0U;
        for (std::size_t i = 0U; i < instances.size(); ++i) {
            const auto& tree = instances[i];
            const double extra = variant == vegetation_stand_variant ? stand_radius*std::abs(tree.scale) : 0.0;
            if (std::any_of(sites.begin(), sites.end(), [&](const auto& site) {
                return site.contains(tree.position[0], tree.position[2], extra);
            })) {
                if (i > first) ranges.push_back({first, i-first});
                first = i+1U;
                result.restricted = true;
            }
        }
        if (first < instances.size()) ranges.push_back({first, instances.size()-first});
    }
    return result;
}

// Intersect a visibility chunk with the safe runs. The same ranges are used
// for colour, billboards and shadows, including while an older tile is staged.
template<class Fn>
void for_each_vegetation_allowed_range(const VegetationTileExclusionMask* mask,
    std::size_t variant, std::size_t first, std::size_t count, Fn&& fn) {
    if (!mask || !mask->restricted) { if (count) fn(first, count); return; }
    const auto end = first + count;
    const auto& ranges = mask->allowed[variant];
    auto range = std::lower_bound(ranges.begin(), ranges.end(), first,
        [](const auto& candidate, std::size_t value) { return candidate.first + candidate.count <= value; });
    for (; range != ranges.end() && range->first < end; ++range) {
        const auto begin = std::max(first, range->first);
        const auto last = std::min(end, range->first + range->count);
        if (begin < last) fn(begin, last-begin);
    }
}

} // namespace metroplex::graphics
