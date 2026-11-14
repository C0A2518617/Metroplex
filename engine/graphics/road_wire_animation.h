#pragma once

#include "engine/graphics/road_render.h"
#include <algorithm>
#include <bit>
#include <cmath>

namespace metroplex::graphics {
// Render-only payload; never persisted or assigned to poles/insulators.
// basic.hlsl checks the entire marker before interpreting the otherwise
// unused hardware UV as {span parameter, phase in radians}.
inline constexpr std::uint32_t road_wire_animation_marker = 0x57495245U;
inline constexpr std::uint32_t rail_wire_material_marker = 1U << 6U; // Track traffic 21.

// Pack a render-only cross-section vector in the unused texture lane of a
// conductor. The vertex shader consumes it before interpreting texture IDs.
inline std::uint32_t pack_wire_offset(double x, double y, double z) noexcept {
    const auto pack = [](double value) {
        return static_cast<std::uint32_t>(std::lround(std::clamp(value, -.498, .498) * 1024.0)) & 1023U;
    };
    return pack(x) | (pack(y) << 10U) | (pack(z) << 20U);
}

inline float road_wire_span_phase(transport::RoadGeometryPoint a,
    transport::RoadGeometryPoint b, double offset) noexcept {
    // Canonical endpoint ordering keeps phase stable when a road is reversed,
    // rebuilt, streamed or generated at another LOD. No absolute-coordinate
    // sine and no frame/camera state are part of the identity.
    if (a.x > b.x || (a.x == b.x && a.y > b.y)) std::swap(a,b);
    std::uint64_t hash=0x574952455350414EULL;
    for (double value : {a.x,a.y,b.x,b.y,offset}) {
        auto word=std::bit_cast<std::uint64_t>(value == 0.0 ? 0.0 : value);
        word^=word>>30U;word*=0xbf58476d1ce4e5b9ULL;
        word^=word>>27U;word*=0x94d049bb133111ebULL;
        hash^=(word^(word>>31U))+0x9e3779b97f4a7c15ULL+(hash<<6U)+(hash>>2U);
    }
    return static_cast<float>(hash & 0xffffffU) * (6.283185307179586F/16777216.F);
}

// A sloped wire slab has four copies of each end. Assign from topology, not
// projected positions: offsets and float precision must not free an endpoint.
inline void tag_road_wire_slab(RoadRenderMesh& mesh, std::size_t first,
    float t0, float t1, float phase) {
    if (first>mesh.vertices.size() || mesh.vertices.size()-first != 8U) return;
    for (std::size_t i=0;i<8U;++i) {
        auto& vertex=mesh.vertices[first+i];
        const bool last = i % 4U == 1U || i % 4U == 2U;
        const auto end = last ? 1U : 0U;
        const auto& lower = mesh.vertices[first + end].position;
        const auto& upper = mesh.vertices[first + 7U - end].position;
        vertex.authored_texture_id = pack_wire_offset(
            double(vertex.position[0]) - (double(lower[0]) + upper[0]) * .5,
            double(vertex.position[1]) - (double(lower[1]) + upper[1]) * .5,
            double(vertex.position[2]) - (double(lower[2]) + upper[2]) * .5);
        vertex.asset_material=road_wire_animation_marker;
        vertex.road_coordinates[0]=last ? t1 : t0;
        vertex.road_coordinates[1]=phase;
    }
}

inline float road_wire_endpoint_envelope(float t) noexcept {
    t=std::clamp(t,0.0F,1.0F);
    return 16.F*t*t*(1.F-t)*(1.F-t);
}
} // namespace metroplex::graphics
