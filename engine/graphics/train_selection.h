#pragma once

#include "engine/graphics/road_render.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

namespace metroplex::graphics {

struct TrainCarBox {
    double x = 0.0, z = 0.0, elevation = 0.0, heading = 0.0;
    double length = 19.35, width = 3.0, height = 4.15;
};

// Capture a consist's actual generated triangles after its movement rig has
// been applied. The caller uses these same surfaces for the hover overlay.
inline void append_selected_train_geometry(RoadRenderMesh& destination,
    const RoadRenderMesh& source, std::size_t first_vertex, std::size_t first_index) {
    const auto base=static_cast<std::uint32_t>(destination.vertices.size());
    destination.vertices.insert(destination.vertices.end(),source.vertices.begin()+first_vertex,source.vertices.end());
    destination.structural_values.insert(destination.structural_values.end(),
        source.vertices.size()-first_vertex,0U);
    for(std::size_t i=first_index;i<source.indices.size();++i)
        destination.indices.push_back(base+source.indices[i]-static_cast<std::uint32_t>(first_vertex));
}

// Surface render height can change independently of the saved track datum.
// The broad phase is intentionally horizontal; the car OBB below uses the
// resolved rendered height for the final hit test.
[[nodiscard]] inline bool train_ray_may_reach_formation(double x, double z, double reach,
    const double origin[3], const double direction[3], double maximum_distance) noexcept {
    if (!std::isfinite(x) || !std::isfinite(z) || !std::isfinite(reach) || reach <= 0.0 ||
        !(maximum_distance > 0.0)) return false;
    double enter = 0.0, leave = maximum_distance;
    for (const unsigned axis : {0U, 2U}) {
        if (!std::isfinite(origin[axis]) || !std::isfinite(direction[axis])) return false;
        const double centre = axis == 0U ? x : z;
        if (std::abs(direction[axis]) <= 1.0e-9) {
            if (origin[axis] < centre - reach || origin[axis] > centre + reach) return false;
        } else {
            double first = (centre - reach - origin[axis]) / direction[axis];
            double second = (centre + reach - origin[axis]) / direction[axis];
            if (first > second) std::swap(first, second);
            enter = std::max(enter, first); leave = std::min(leave, second);
            if (leave < enter) return false;
        }
    }
    return true;
}

[[nodiscard]] inline std::optional<double> intersect_train_box(const TrainCarBox& box,
    const double origin[3], const double direction[3],
    double maximum_distance = std::numeric_limits<double>::infinity()) noexcept {
    if (!std::isfinite(box.x) || !std::isfinite(box.z) || !std::isfinite(box.elevation) ||
        !std::isfinite(box.heading) || !(box.length > 0.0) || !(box.width > 0.0) ||
        !(box.height > 0.0) || !(maximum_distance > 0.0)) return {};
    const double cosine = std::cos(box.heading), sine = std::sin(box.heading);
    const double dx = origin[0] - box.x, dz = origin[2] - box.z;
    const double local_origin[]{dx * cosine + dz * sine,
        origin[1] - box.elevation, -dx * sine + dz * cosine};
    const double local_direction[]{direction[0] * cosine + direction[2] * sine,
        direction[1], -direction[0] * sine + direction[2] * cosine};
    const double minimum[]{-box.length * 0.5, 0.0, -box.width * 0.5};
    const double maximum[]{box.length * 0.5, box.height, box.width * 0.5};
    double enter = 0.0, leave = maximum_distance, magnitude = 0.0;
    for (unsigned axis = 0U; axis < 3U; ++axis) {
        if (!std::isfinite(local_origin[axis]) || !std::isfinite(local_direction[axis])) return {};
        magnitude += local_direction[axis] * local_direction[axis];
        if (std::abs(local_direction[axis]) <= 1.0e-9) {
            if (local_origin[axis] < minimum[axis] || local_origin[axis] > maximum[axis]) return {};
        } else {
            auto first = (minimum[axis] - local_origin[axis]) / local_direction[axis];
            auto second = (maximum[axis] - local_origin[axis]) / local_direction[axis];
            if (first > second) std::swap(first, second);
            enter = std::max(enter, first); leave = std::min(leave, second);
            if (leave < enter) return {};
        }
    }
    return magnitude > 1.0e-12 ? std::optional<double>{enter} : std::nullopt;
}

// Thin depth-tested beams around each visible car. This remains a tiny dynamic
// overlay and never dirties rail topology, terrain, or the city building mesh.
inline void append_train_selection_outline(graphics::RoadRenderMesh& mesh, const TrainCarBox& box) {
    const double cosine = std::cos(box.heading), sine = std::sin(box.heading);
    const auto beam = [&](double x0, double x1, double y0, double y1, double z0, double z1) {
        constexpr unsigned faces[6][4]{{0,1,3,2},{4,6,7,5},{0,4,5,1},{2,3,7,6},{0,2,6,4},{1,5,7,3}};
        for (const auto& face : faces) {
            const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
            for (const auto corner : face) {
                const double x = (corner & 1U) ? x1 : x0;
                const double y = (corner & 2U) ? y1 : y0;
                const double z = (corner & 4U) ? z1 : z0;
                graphics::RoadRenderVertex vertex{};
                vertex.position[0] = static_cast<float>(box.x + x * cosine - z * sine);
                vertex.position[1] = static_cast<float>(box.elevation + y);
                vertex.position[2] = static_cast<float>(box.z + x * sine + z * cosine);
                vertex.color[0] = 0.20F; vertex.color[1] = 0.95F;
                vertex.color[2] = 1.0F; vertex.color[3] = 1.0F;
                vertex.asset_material = graphics::data_overlay_material_marker;
                mesh.vertices.push_back(vertex);
                mesh.structural_values.push_back(0U);
            }
            mesh.indices.insert(mesh.indices.end(), {base,base+1U,base+2U,base,base+2U,base+3U});
        }
    };
    const double x = box.length * 0.5 + 0.10, z = box.width * 0.5 + 0.10;
    constexpr double thickness = 0.055;
    for (const double y : {0.30, box.height + 0.08}) {
        for (const double side : {-z,z}) beam(-x,x,y-thickness,y+thickness,side-thickness,side+thickness);
        for (const double end : {-x,x}) beam(end-thickness,end+thickness,y-thickness,y+thickness,-z,z);
    }
    for (const double end : {-x,x}) for (const double side : {-z,z})
        beam(end-thickness,end+thickness,0.30,box.height+0.08,side-thickness,side+thickness);
}

} // namespace metroplex::graphics
