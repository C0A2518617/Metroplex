#pragma once
#include "engine/graphics/mesh_visibility.h"
#include "shaders/parcel_material.h"

namespace metroplex::graphics {
// Describe original index blocks without reordering triangles or duplicating
// any vertex/index storage. A block is rejected only outside the whole frustum.
inline std::vector<MeshVisibilityRange> contiguous_mesh_visibility_ranges(
    const RoadRenderMesh& mesh, std::size_t triangles_per_range = 512U, bool authored_tags = true) {
    const auto block = std::max<std::size_t>(1U, triangles_per_range) * 3U;
    std::vector<MeshVisibilityRange> ranges;
    ranges.reserve((mesh.indices.size() + block - 1U) / block);
    for (std::size_t first = 0U; first < mesh.indices.size(); first += block) {
        MeshVisibilityRange bounds;
        bounds.first = static_cast<std::uint32_t>(first);
        bounds.count = static_cast<std::uint32_t>(std::min(block, mesh.indices.size() - first));
        bounds.minimum.fill(std::numeric_limits<float>::infinity());
        bounds.maximum.fill(-std::numeric_limits<float>::infinity());
        bool valid = true;
        bool all_optional = true;
        float fade_end = 0;
        for (std::size_t i = first; i < first + bounds.count; ++i) {
            if (mesh.indices[i] >= mesh.vertices.size()) { valid = false; break; }
            const auto& vertex = mesh.vertices[mesh.indices[i]];
            const auto index = mesh.indices[i];
            const auto source_tag = index < mesh.structural_values.size() ? mesh.structural_values[index] : 254U;
            const auto tag = authored_tags && (mesh.structural_values.size()!=mesh.vertices.size() ||
                (source_tag!=30U && source_tag!=31U && source_tag!=50U && source_tag!=52U)) ? 254U : source_tag;
            const bool city = is_optional_city_prop(tag, vertex.road_profile, vertex.asset_material);
            const bool roadside = vertex.road_profile != 0U && (vertex.road_flags & (1U<<31U)) &&
                !(vertex.road_flags & ((1U<<28U)|(1U<<29U)|(1U<<30U)));
            all_optional &= city || roadside;
            fade_end = std::max(fade_end, city ? 320.F : 640.F);
            // Plume/fire billboards expand and advect in the vertex shader.
            // Their source-point bounds are not their animated coverage.
            if (vertex.asset_material == 0x534d4b45U ||
                (vertex.asset_material >= 0x46495210U && vertex.asset_material <= 0x46495212U)) {
                valid = false; break;
            }
            const auto& position = vertex.position;
            for (std::size_t axis = 0U; axis < 3U; ++axis) {
                if (!std::isfinite(position[axis])) { valid = false; break; }
                const auto margin = std::max(.25F, std::abs(position[axis]) * 1.e-6F);
                bounds.minimum[axis] = std::min(bounds.minimum[axis], position[axis] - margin);
                bounds.maximum[axis] = std::max(bounds.maximum[axis], position[axis] + margin);
            }
        }
        if (!valid) {
            bounds.minimum.fill(-std::numeric_limits<float>::infinity());
            bounds.maximum.fill(std::numeric_limits<float>::infinity());
        }
        bounds.optional_fade_end = valid && all_optional ? fade_end : 0.F;
        ranges.push_back(bounds);
    }
    return ranges;
}
}
