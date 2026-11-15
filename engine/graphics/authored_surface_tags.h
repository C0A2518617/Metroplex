#pragma once
#include "engine/graphics/road_render.h"
#include <algorithm>
#include <cstdint>
#include <unordered_set>
#include <vector>

namespace metroplex::graphics {
// An authored parcel can contain production actors. Keep their explicit
// material/packed-normal contract, while ordinary asset vertices still bypass
// road traffic colouring through 254. Never infer an actor from its RGB.
inline std::vector<std::uint8_t> authored_surface_tags(const RoadRenderMesh& mesh,
    std::uint32_t marker = 0U, bool* marker_present = nullptr) {
    std::vector<std::uint8_t> tags(mesh.vertices.size(),254U);
    if (marker_present) *marker_present = false;
    const bool structural = mesh.structural_values.size() == mesh.vertices.size();
    if (!structural && !marker_present) return tags;
    for (std::size_t i=0;i<tags.size();++i) {
        if (marker_present && mesh.vertices[i].asset_material == marker) *marker_present = true;
        if (structural) {
            const auto tag=mesh.structural_values[i];
            if (tag==30U || tag==31U || tag==50U || tag==52U) tags[i]=tag;
        }
    }
    return tags;
}

inline std::vector<std::uint32_t> requested_texture_ids(const RoadRenderMesh& mesh) {
    std::unordered_set<std::uint32_t> ids;
    for (const auto& vertex : mesh.vertices) {
        const auto id = vertex.authored_texture_id & authored_texture_id_mask;
        if (id != 0U) ids.insert(id);
    }
    std::vector<std::uint32_t> result(ids.begin(), ids.end());
    std::sort(result.begin(), result.end());
    return result;
}
}
