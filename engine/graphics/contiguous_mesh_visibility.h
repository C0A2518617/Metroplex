#pragma once
#include "engine/graphics/mesh_visibility.h"
#include "shaders/parcel_material.h"

namespace metroplex::graphics {
// Describe original index blocks without reordering triangles or duplicating
// any vertex/index storage. A block is rejected only outside the whole frustum.
inline std::vector<MeshVisibilityRange> contiguous_mesh_visibility_ranges(
    const RoadRenderMesh& mesh, std::size_t triangles_per_range = 512U, bool authored_tags = true,
    std::size_t first_index = 0U, bool deduplicate_vertices = false) {
    const auto block = std::max<std::size_t>(1U, triangles_per_range) * 3U;
    std::vector<MeshVisibilityRange> ranges;
    if (first_index > mesh.indices.size()) return ranges;
    ranges.reserve((mesh.indices.size() - first_index + block - 1U) / block);
    for (std::size_t first = first_index; first < mesh.indices.size(); first += block) {
        MeshVisibilityRange bounds;
        bounds.first = static_cast<std::uint32_t>(first);
        bounds.count = static_cast<std::uint32_t>(std::min(block, mesh.indices.size() - first));
        bounds.minimum.fill(std::numeric_limits<float>::infinity());
        bounds.maximum.fill(-std::numeric_limits<float>::infinity());
        bool valid = true;
        bool all_optional = true;
        float fade_end = 0;
        // Each bound/tag reduction is idempotent. Keep first-occurrence order,
        // including signed zero and invalid-coordinate handling. Collisions
        // only repeat work; scratch storage is independent of mesh size.
        std::array<std::uint32_t, 512U> seen;
        if (deduplicate_vertices) seen.fill(std::numeric_limits<std::uint32_t>::max());
        for (std::size_t i = first; i < first + bounds.count; ++i) {
            if (mesh.indices[i] >= mesh.vertices.size()) { valid = false; break; }
            if (deduplicate_vertices) {
                auto& previous = seen[mesh.indices[i] % seen.size()];
                if (previous == mesh.indices[i]) continue;
                previous = mesh.indices[i];
            }
            const auto& vertex = mesh.vertices[mesh.indices[i]];
            const auto index = mesh.indices[i];
            const auto source_tag = index < mesh.structural_values.size() ? mesh.structural_values[index] : 254U;
            const auto tag = authored_tags && (mesh.structural_values.size()!=mesh.vertices.size() ||
                (source_tag!=30U && source_tag!=31U && source_tag!=50U && source_tag!=52U)) ? 254U : source_tag;
            const bool city = is_optional_city_prop(tag, vertex.road_profile, vertex.asset_material);
            // VS can decode authored profiles and smooth actor profiles to
            // zero before the pixel fade. Do not infer a roadside fade from
            // those input bits when the shader may never apply one.
            const bool smooth_actor = (tag == 30U || tag == 31U || tag == 50U) &&
                (vertex.road_flags & (1U<<15U));
            const bool roadside = tag != 254U && !smooth_actor && vertex.road_profile != 0U &&
                (vertex.road_flags & (1U<<31U)) &&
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
            // Bicycle fade uses its shared world-space anchor rather than
            // interpolated vertex position. Include it so a distant box can
            // never reject a bicycle whose anchor is still inside the fade.
            if (city && vertex.road_profile == 0xe5000000U) {
                for (const auto axis : {0U, 2U}) {
                    const auto anchor = vertex.road_coordinates[axis == 0U ? 0U : 1U];
                    if (!std::isfinite(anchor)) { valid = false; break; }
                    const auto margin = std::max(.25F, std::abs(anchor) * 1.e-6F);
                    bounds.minimum[axis] = std::min(bounds.minimum[axis], anchor - margin);
                    bounds.maximum[axis] = std::max(bounds.maximum[axis], anchor + margin);
                }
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
