#pragma once
#include "engine/graphics/contiguous_mesh_visibility.h"

namespace metroplex::graphics {
// No reordering. Refuse culling if the shader could displace a vertex or
// if upload data cannot be represented as complete contiguous triangles.
inline std::vector<MeshVisibilityRange> continuous_water_ranges(const RoadRenderMesh& mesh) {
    if (mesh.indices.empty() || mesh.indices.size() % 3U ||
        mesh.indices.size() > std::numeric_limits<std::uint32_t>::max() ||
        mesh.structural_values.size() != mesh.vertices.size()) return {};
    for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
        const auto& v = mesh.vertices[i];
        const auto tag = mesh.structural_values[i];
        if ((tag != 20U && tag != 22U && tag != 23U) || v.asset_material != 0U ||
            v.road_profile != 0U || v.road_flags != 0U) return {};
    }
    for (auto index : mesh.indices) if (index >= mesh.vertices.size()) return {};
    return contiguous_mesh_visibility_ranges(mesh, 256U, false);
}

inline bool continuous_water_near_safe(const MeshVisibilityRange& range,
                                        const std::array<float,20>& camera) noexcept {
    // If an AABB intersects near clip or W=0, do not cull it on any plane.
    // Expanded bounds from contiguous_mesh_visibility_ranges add extra margin.
    for (unsigned corner = 0; corner < 8U; ++corner) {
        const double x = (corner & 1U ? range.maximum[0] : range.minimum[0]) - camera[16];
        const double y = corner & 2U ? range.maximum[1] : range.minimum[1];
        const double z = (corner & 4U ? range.maximum[2] : range.minimum[2]) - camera[17];
        const double near_z = camera[8]*x + camera[9]*y + camera[10]*z + camera[11];
        const double w = camera[12]*x + camera[13]*y + camera[14]*z + camera[15];
        if (!std::isfinite(near_z) || !std::isfinite(w) || near_z <= 1.e-3 || w <= 1.e-3)
            return false;
    }
    return true;
}

// D3D clips z < 0 and cannot accept any point with w < 0. A linear
// clip coordinate reaches its maximum at an AABB corner. Reject only when
// every expanded corner is strictly behind one plane, with a conservative
// bound on shader float transform/subtraction rounding. Unknown values remain
// visible. All three continuous-water PSOs enable depth clipping.
inline bool continuous_water_entirely_behind(const MeshVisibilityRange& range,
                                             const std::array<float,20>& camera) noexcept {
    bool behind_z = true, behind_w = true;
    for (unsigned corner = 0; corner < 8U; ++corner) {
        const double px = corner & 1U ? range.maximum[0] : range.minimum[0];
        const double y = corner & 2U ? range.maximum[1] : range.minimum[1];
        const double pz = corner & 4U ? range.maximum[2] : range.minimum[2];
        const double x = px - camera[16], z = pz - camera[17];
        if (!std::isfinite(px) || !std::isfinite(y) || !std::isfinite(pz) ||
            !std::isfinite(x) || !std::isfinite(z)) return false;
        for (unsigned row : {8U, 12U}) {
            const double a=camera[row], b=camera[row+1U], c=camera[row+2U], d=camera[row+3U];
            const double value=a*x+b*y+c*z+d;
            // Also account for shader float camera-origin subtraction. Using
            // full absolute inputs protects catastrophic cancellation at large
            // world coordinates; uncertainty can only make us keep the range.
            const double scale=std::abs(a)*(std::abs(px)+std::abs(camera[16])) +
                std::abs(b*y) + std::abs(c)*(std::abs(pz)+std::abs(camera[17])) + std::abs(d);
            const double margin=1.e-4 + 32.0*std::numeric_limits<float>::epsilon()*scale;
            if (!std::isfinite(value) || !std::isfinite(margin)) return false;
            if (value >= -margin) {
                if (row == 8U) behind_z = false; else behind_w = false;
            }
        }
    }
    return behind_z || behind_w;
}

inline std::vector<MeshVisibilityRange> continuous_water_visible_ranges(
    const std::vector<MeshVisibilityRange>& ranges, const std::array<float,20>& camera) {
    const MeshVisibilityFrustum frustum(camera, true);
    std::vector<MeshVisibilityRange> visible;
    visible.reserve(ranges.size());
    for (const auto& range : ranges) {
        if (continuous_water_entirely_behind(range, camera)) continue;
        if (continuous_water_near_safe(range, camera) && !frustum.visible(range)) continue;
        if (!visible.empty() && visible.back().first + visible.back().count == range.first)
            visible.back().count += range.count;
        else visible.push_back(range);
    }
    return visible;
}
} // namespace metroplex::graphics
