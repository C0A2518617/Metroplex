#pragma once
#include "engine/graphics/mesh_visibility.h"
#include "engine/graphics/residential_buildings.h"
#include <cmath>

namespace metroplex::graphics {
// Ranges address the ORIGINAL instance buffer; grouping never reorders or
// duplicates instances. Shadows continue to use the complete resident batch.
inline std::vector<MeshVisibilityRange> static_instance_visibility_ranges(
    std::span<const BuildingGpuInstance> instances, const MeshVisibilityRange& prototype,
    std::size_t group_size = 16U) {
    std::vector<MeshVisibilityRange> result;
    group_size = std::max<std::size_t>(1U, group_size);
    result.reserve((instances.size() + group_size - 1U) / group_size);
    for (std::size_t first = 0; first < instances.size(); first += group_size) {
        MeshVisibilityRange range;
        range.first = static_cast<std::uint32_t>(first);
        range.count = static_cast<std::uint32_t>(std::min(group_size, instances.size() - first));
        range.minimum.fill(std::numeric_limits<float>::infinity());
        range.maximum.fill(-std::numeric_limits<float>::infinity());
        for (std::size_t n = first; n < first + range.count; ++n) {
            const auto& instance = instances[n];
            const auto c = std::cos(instance.rotation), s = std::sin(instance.rotation);
            // Foundation Y uses a different scale in building.hlsl. Taking
            // both intervals encloses both contracts, including deep footings.
            for (const auto y_scale : {instance.size_y * instance.scale,
                    std::max(.18F, instance.foundation_depth)})
            for (unsigned corner = 0U; corner < 8U; ++corner) {
                const float x = ((corner & 1U) ? prototype.maximum[0] : prototype.minimum[0]) * instance.size_x * instance.scale;
                const float y = ((corner & 2U) ? prototype.maximum[1] : prototype.minimum[1]) * y_scale;
                const float z = ((corner & 4U) ? prototype.maximum[2] : prototype.minimum[2]) * instance.size_z * instance.scale;
                const std::array<float, 3> point{instance.position_x + x*c - z*s,
                    instance.position_y + y, instance.position_z + x*s + z*c};
                for (std::size_t axis = 0; axis < 3; ++axis) {
                    if (!std::isfinite(point[axis])) {
                        range.minimum.fill(-std::numeric_limits<float>::infinity());
                        range.maximum.fill(std::numeric_limits<float>::infinity());
                        continue;
                    }
                    const auto margin = std::max(.25F, std::abs(point[axis]) * 1.e-6F);
                    range.minimum[axis] = std::min(range.minimum[axis], point[axis] - margin);
                    range.maximum[axis] = std::max(range.maximum[axis], point[axis] + margin);
                }
            }
        }
        result.push_back(range);
    }
    return result;
}
}
