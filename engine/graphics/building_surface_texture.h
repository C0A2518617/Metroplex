#pragma once

#include "engine/graphics/road_render.h"
#include "shaders/building_surface_texture.h"

#include <algorithm>

namespace metroplex::graphics {

inline bool uses_shared_surface_image(const RoadRenderVertex& vertex, unsigned code) noexcept {
    const auto flags = vertex.road_flags;
    const auto material = vertex.asset_material;
    if (code == 21U)
        return (material & ((1U << 15U) | (1U << 18U) | (1U << 19U))) != 0U;
    const auto station_surface = (flags >> 16U) & 255U;
    if (code == 29U && !(flags & 0x80000000U))
        return (station_surface >= 1U && station_surface <= 4U) || station_surface == 18U;
    return code == 254U && vertex.road_profile == 0U &&
        ((material & 0x0c000000U) == 0x0c000000U ||
         (material & 0x2e000000U) == 0x2a000000U ||
         (material & 0x0e000000U) == 0x0a000000U);
}

inline bool has_building_surface_image(const RoadRenderVertex& vertex, unsigned code = 254U) noexcept {
    if ((vertex.authored_texture_id & authored_texture_id_mask) != 0U)
        return true;
    if (is_parcel_ground_surface(code, vertex.road_profile, vertex.asset_material) &&
        (vertex.asset_material & 127U) != 0U)
        return true;
    if ((code == 254U || code == 29U) && (vertex.road_flags & 0x80000000U) &&
        authored_texture_index(vertex) != 0U)
        return true;
    return uses_shared_surface_image(vertex, code);
}

inline void assign_building_surface_image(RoadRenderVertex& vertex, unsigned id) noexcept {
    vertex.authored_texture_id = (vertex.authored_texture_id & ~authored_texture_id_mask) | id;
}

inline unsigned building_surface_image(const RoadRenderVertex& vertex, unsigned code, unsigned fallback) noexcept {
    const auto flags = vertex.road_flags;
    const auto material = vertex.asset_material;
    const auto finish = (flags >> 16U) & 255U;
    if (code == 254U && (material & 0xffffff00U) == 0x00070000U)
        return surface_water;
    if (is_authored_clear_glazing(code, vertex.road_profile, material))
        return surface_glass;
    if (code == 30U && finish == 6U) return surface_glass;
    if (code == 29U && !(flags & 0x80000000U)) {
        switch (finish) {
        case 6U: case 15U: return surface_glass;
        case 9U: return surface_painted_metal;
        case 10U: return surface_wood;
        case 12U: case 20U: return surface_steel;
        case 13U: return surface_concrete;
        case 14U: return surface_asphalt;
        case 16U: case 17U: return surface_metal_roof;
        case 5U: case 7U: case 8U: case 11U: case 21U: return surface_paint;
        default: break;
        }
    }
    // Paint, leaves and timber often use geometry with tint instead of an
    // authored material slot. Pigment is only a last resort after semantics.
    const auto* rgb = vertex.color;
    const float maximum = std::max({rgb[0], rgb[1], rgb[2]});
    const float minimum = std::min({rgb[0], rgb[1], rgb[2]});
    if (rgb[1] > rgb[0] * 1.20F && rgb[1] > rgb[2] * 1.24F) return surface_lawn;
    if (rgb[0] > rgb[1] * 1.26F && rgb[1] > rgb[2] * 1.25F) return surface_wood;
    if (maximum - minimum > .12F) return surface_paint;
    if ((flags & 0x80000000U) != 0U && (code == 254U || code == 29U)) {
        if (finish != 0U) return surface_paint;
        if ((flags & 255U) >= 44U) return surface_painted_metal;
    }
    return fallback;
}

inline void fill_building_surface_images(RoadRenderMesh& mesh, unsigned fallback = surface_concrete,
    std::size_t first = 0U, bool use_render_tags = false) noexcept {
    for (std::size_t i = first; i < mesh.vertices.size(); ++i) {
        auto& vertex = mesh.vertices[i];
        const unsigned tag = use_render_tags && i < mesh.structural_values.size() ?
            mesh.structural_values[i] : 254U;
        const unsigned code = tag == 0U ? 254U : tag;
        if (vertex.asset_material == 0x534d4b45U ||
            (code != 254U && code != 21U && code != 29U && code != 30U) ||
            has_building_surface_image(vertex, code))
            continue;
        assign_building_surface_image(vertex, building_surface_image(vertex, code, fallback));
    }
}

} // namespace metroplex::graphics
