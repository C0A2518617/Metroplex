#include "engine/graphics/road_render.h"
#include "engine/graphics/road_wire_animation.h"
#include "engine/graphics/road_art_contract.h"
#include "engine/graphics/street_lighting.h"
#include "engine/terrain/road_elevation.h"
#include "engine/terrain/road_construction.h"
#include "engine/transport/road_corridor.h"
#include "engine/jobs/job_system.h"

#include <algorithm>
#include <bit>
#include <numeric>
#include <chrono>
#include <cmath>
#include <cstring>
#include <limits>
#include <numbers>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>

#if defined(_WIN32)
#include <windows.h>
#include <compressapi.h>
#pragma comment(lib, "Cabinet.lib")
#endif

namespace metroplex::graphics {
namespace {
constexpr double epsilon = 1.0e-9;
constexpr double minimum_vertical_fov = 0.5235987755982988; // 30 degrees
constexpr double maximum_vertical_fov = 0.9599310885968813; // 55 degrees
constexpr double horizon_maximum_vertical_fov = 1.3962634015954636; // 80 degrees

struct CameraBasis {
    double forward[3]{};
    double right[3]{};
    double up[3]{};
};

double safe_camera_world_height(const RoadCamera& camera) noexcept {
    return std::isfinite(camera.world_height) && camera.world_height > 1.0e-6 ? camera.world_height : 1.0;
}

double safe_camera_fov(const RoadCamera& camera) noexcept {
    if (!std::isfinite(camera.vertical_fov)) return road_camera_default_vertical_fov;
    return std::clamp(camera.vertical_fov, minimum_vertical_fov,
        camera.allow_horizon ? horizon_maximum_vertical_fov : maximum_vertical_fov);
}

double perspective_distance(double world_height, double vertical_fov) noexcept {
    return world_height / (2.0 * std::tan(vertical_fov * 0.5));
}

double effective_camera_distance(const RoadCamera& camera) noexcept {
    if (camera.projection == CameraProjection::Perspective) {
        return perspective_distance(safe_camera_world_height(camera), safe_camera_fov(camera));
    }
    return std::isfinite(camera.distance) && camera.distance > 1.0 ? camera.distance : 80.0;
}

CameraBasis camera_basis(const RoadCamera& camera) noexcept {
    const double safe_yaw = std::isfinite(camera.yaw) ? camera.yaw : 0.0;
    const double safe_pitch = std::clamp(std::isfinite(camera.pitch) ? camera.pitch : 0.72,
        road_camera_minimum_pitch, camera.allow_capture_upward_pitch ? std::numbers::pi : camera.allow_horizon ?
            road_camera_horizon_maximum_pitch : road_camera_maximum_pitch);
    const double sin_pitch = std::sin(safe_pitch);
    const double cos_pitch = std::cos(safe_pitch);
    const double sin_yaw = std::sin(safe_yaw);
    const double cos_yaw = std::cos(safe_yaw);
    return {{sin_yaw * sin_pitch, -cos_pitch, cos_yaw * sin_pitch},
        {cos_yaw, 0.0, -sin_yaw},
        {sin_yaw * cos_pitch, sin_pitch, cos_yaw * cos_pitch}};
}

std::size_t align_up(std::size_t value, std::size_t alignment) noexcept {
    return ((value + alignment - 1U) / alignment) * alignment;
}

double distance_squared_to_segment(transport::RoadWorldPosition p, transport::RoadGeometryPoint a, transport::RoadGeometryPoint b) {
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double denominator = dx * dx + dy * dy;
    const double t = denominator <= epsilon ? 0.0 : std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / denominator, 0.0, 1.0);
    const double x = a.x + t * dx;
    const double y = a.y + t * dy;
    const double px = p.x - x;
    const double py = p.y - y;
    return px * px + py * py;
}

std::uint8_t structural_value(transport::RoadStructuralType type) noexcept {
    switch (type) {
    // 20-23 are water and 21 is also the rail-track semantic in basic.hlsl.
    // Keep road structures in their own range so piers/portals cannot become
    // blue or purple branch-shaped artifacts when traffic class is zero.
    case transport::RoadStructuralType::Bridge: return 40U;
    case transport::RoadStructuralType::Tunnel: return 41U;
    case transport::RoadStructuralType::Surface: return 0U;
    }
    return 0U;
}

std::uint8_t packed_road_visual_value(const RoadRenderVertex& vertex,
    std::uint8_t structural, std::uint8_t display) noexcept {
    // Selection deliberately overrides every part of the asset. Ordinary
    // congestion colouring, however, only belongs on profiled road surfaces;
    // unprofiled tunnel linings and bridge structures must retain their
    // opaque material code or they turn into bright traffic-coloured panels.
    if (display == 255U) return display;
    if (vertex.road_profile == 0U && structural != 0U) return structural;
    return display != 0U ? display : structural;
}

// A retained page can recolour its traffic stream without decoding geometry.
std::uint8_t road_surface_channel(const RoadRenderVertex& vertex) noexcept {
    if (vertex.road_profile == 0U) return 1U;
    const auto element = (vertex.road_flags >> road_render_element_shift) & 0xffU;
    constexpr auto furniture = RoadRenderGuardrail | RoadRenderPedestrianFence |
        RoadRenderStreetLight | RoadRenderLampHead | RoadRenderTrafficSignal | RoadRenderRoadsideProp;
    if (element != 0U || (vertex.road_flags & furniture) != 0U) return 0U;
    const auto direction = vertex.color[2];
    if (direction == static_cast<float>(corridor::CorridorDirection::Forward)) return 3U;
    if (direction == static_cast<float>(corridor::CorridorDirection::Backward)) return 4U;
    return 2U;
}

std::uint8_t traffic_display_value(std::uint8_t traffic_class) noexcept {
    // Zero means "no information view" in the render buffer. Offset the
    // simulation's 0-4 congestion classes while the traffic view is visible
    // so free-flowing roads still receive the first legend colour.
    return static_cast<std::uint8_t>(std::min<unsigned>(5U,
        static_cast<unsigned>(traffic_class) + 1U));
}

transport::RoadStructuralType structure_at(const terrain::RoadStructuralProfile& profile, double distance) noexcept {
    for (const auto span : profile.spans) {
        if (distance >= span.start_distance - 1.0e-7 && distance <= span.end_distance + 1.0e-7) return span.type;
    }
    return transport::RoadStructuralType::Surface;
}

std::uint32_t corridor_band_flags(const CorridorRenderBand& band) noexcept {
    auto flags = static_cast<std::uint32_t>(RoadRenderCorridorBand) |
        (static_cast<std::uint32_t>(band.element_type) << road_render_element_shift) |
        (static_cast<std::uint32_t>(band.surface) << road_render_surface_shift);
    if (band.role == CorridorRenderBandRole::LaneMarking) flags |= RoadRenderLaneMarking;
    if (band.role == CorridorRenderBandRole::ElementBoundary) flags |= RoadRenderElementBoundary;
    if (band.dashed) flags |= RoadRenderDashedMarking;
    if (band.yellow) flags |= RoadRenderYellowMarking;
    return flags;
}

double band_render_offset(const CorridorRenderBand& band, double corridor_width) noexcept {
    if (band.role == CorridorRenderBandRole::LaneMarking) {
        return road_surface_render_offset + road_lane_marking_render_offset;
    }
    if (band.role == CorridorRenderBandRole::ElementBoundary) {
        return road_surface_render_offset + road_element_boundary_render_offset;
    }
    switch (band.element_type) {
    case corridor::CorridorElementType::Sidewalk:
        return road_surface_render_offset + road_sidewalk_render_height(corridor_width);
    case corridor::CorridorElementType::Median:
        return road_surface_render_offset + road_median_render_offset;
    case corridor::CorridorElementType::Separator:
        return road_surface_render_offset + road_separator_render_offset;
    case corridor::CorridorElementType::Shoulder:
        return road_surface_render_offset + road_shoulder_render_offset;
    case corridor::CorridorElementType::Platform:
        return road_surface_render_offset + road_median_render_offset;
    default:
        return road_surface_render_offset;
    }
}

void append_box(RoadRenderMesh& mesh, double center_x, double center_y, double center_z,
    double half_x, double half_y, double half_z, std::uint8_t value) {
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    const float x0 = static_cast<float>(center_x - half_x); const float x1 = static_cast<float>(center_x + half_x);
    const float y0 = static_cast<float>(center_y - half_y); const float y1 = static_cast<float>(center_y + half_y);
    const float z0 = static_cast<float>(center_z - half_z); const float z1 = static_cast<float>(center_z + half_z);
    mesh.vertices.insert(mesh.vertices.end(), {{{x0, y0, z0}, {}}, {{x1, y0, z0}, {}}, {{x1, y1, z0}, {}}, {{x0, y1, z0},
        {}}, {{x0, y0, z1}, {}}, {{x1, y0, z1}, {}}, {{x1, y1, z1}, {}}, {{x0, y1, z1}, {}}});
    mesh.structural_values.insert(mesh.structural_values.end(), 8U, value);
    constexpr std::uint32_t faces[] = {0,1,2, 0,2,3, 4,6,5, 4,7,6, 0,4,5, 0,5,1,
        1,5,6, 1,6,2, 2,6,7, 2,7,3, 3,7,4, 3,4,0};
    for (const auto index : faces) mesh.indices.push_back(base + index);
}

void append_structural_oriented_box(RoadRenderMesh& mesh, double center_x, double base_y,
    double center_z, double tangent_x, double tangent_z, double half_length,
    double half_width, double height, std::uint8_t value) {
    const auto magnitude = std::hypot(tangent_x, tangent_z);
    if (magnitude <= epsilon || half_length <= epsilon || half_width <= epsilon || height <= epsilon) return;
    tangent_x /= magnitude;
    tangent_z /= magnitude;
    const double normal_x = -tangent_z;
    const double normal_z = tangent_x;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    for (const double y : {base_y, base_y + height}) {
        for (const auto [along, lateral] : std::array<std::pair<double, double>, 4U>{
            std::pair{-half_length, -half_width}, std::pair{half_length, -half_width},
            std::pair{half_length, half_width}, std::pair{-half_length, half_width}}) {
            RoadRenderVertex vertex{};
            vertex.position[0] = static_cast<float>(center_x + tangent_x * along + normal_x * lateral);
            vertex.position[1] = static_cast<float>(y);
            vertex.position[2] = static_cast<float>(center_z + tangent_z * along + normal_z * lateral);
            mesh.vertices.push_back(vertex);
            mesh.structural_values.push_back(value);
        }
    }
    constexpr std::uint32_t faces[] = {0,1,2, 0,2,3, 4,6,5, 4,7,6, 0,4,5, 0,5,1,
        1,5,6, 1,6,2, 2,6,7, 2,7,3, 3,7,4, 3,4,0};
    for (const auto index : faces) mesh.indices.push_back(base + index);
}

void append_structural_sloped_slab(RoadRenderMesh& mesh,
    transport::RoadGeometryPoint a, transport::RoadGeometryPoint b,
    double elevation_a, double elevation_b, double half_width, double depth,
    std::uint8_t value) {
    auto tangent_x = b.x - a.x;
    auto tangent_z = b.y - a.y;
    const auto magnitude = std::hypot(tangent_x, tangent_z);
    if (magnitude <= epsilon || half_width <= epsilon || depth <= epsilon) return;
    tangent_x /= magnitude;
    tangent_z /= magnitude;
    const auto normal_x = -tangent_z;
    const auto normal_z = tangent_x;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    const auto append = [&](transport::RoadGeometryPoint point, double lateral, double elevation) {
        mesh.vertices.push_back({{static_cast<float>(point.x + normal_x * lateral),
            static_cast<float>(elevation),
            static_cast<float>(point.y + normal_z * lateral)}, {}});
        mesh.structural_values.push_back(value);
    };
    append(a, -half_width, elevation_a - depth);
    append(b, -half_width, elevation_b - depth);
    append(b, -half_width, elevation_b);
    append(a, -half_width, elevation_a);
    append(a, half_width, elevation_a - depth);
    append(b, half_width, elevation_b - depth);
    append(b, half_width, elevation_b);
    append(a, half_width, elevation_a);
    constexpr std::uint32_t faces[] = {0,1,2, 0,2,3, 4,6,5, 4,7,6,
        0,4,5, 0,5,1, 1,5,6, 1,6,2, 2,6,7, 2,7,3, 3,7,4, 3,4,0};
    for (const auto index : faces) mesh.indices.push_back(base + index);
}

void append_oriented_box(RoadRenderMesh& mesh, double center_x, double base_y, double center_z,
    double tangent_x, double tangent_z, double half_length, double half_width, double height,
    std::uint32_t profile_code, std::uint32_t special_flag,
    corridor::CorridorElementType element_type = corridor::CorridorElementType::Separator,
    std::uint8_t visual_value = 0U) {
    const auto magnitude = std::hypot(tangent_x, tangent_z);
    if (magnitude <= epsilon || half_length <= epsilon || half_width <= epsilon || height <= epsilon) return;
    tangent_x /= magnitude;
    tangent_z /= magnitude;
    const double normal_x = -tangent_z;
    const double normal_z = tangent_x;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    const auto surface_flags = special_flag & (road_render_surface_mask << road_render_surface_shift);
    const auto flags = static_cast<std::uint32_t>(RoadRenderCorridorBand) | special_flag |
        (static_cast<std::uint32_t>(element_type) << road_render_element_shift) |
        (surface_flags != 0U ? 0U :
            static_cast<std::uint32_t>(corridor::CorridorSurface::Concrete) << road_render_surface_shift);
    for (const double y : {base_y, base_y + height}) {
        for (const auto [along, lateral] : std::array<std::pair<double, double>, 4U>{
            std::pair{-half_length, -half_width}, std::pair{half_length, -half_width},
            std::pair{half_length, half_width}, std::pair{-half_length, half_width}}) {
            const auto x = center_x + tangent_x * along + normal_x * lateral;
            const auto z = center_z + tangent_z * along + normal_z * lateral;
            RoadRenderVertex vertex{{static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)},
                {0.48F, 0.50F, 0.50F, 1.0F}};
            vertex.road_profile = profile_code;
            vertex.road_flags = flags;
            mesh.vertices.push_back(vertex);
            mesh.structural_values.push_back(visual_value);
        }
    }
    constexpr std::uint32_t faces[] = {0,1,2, 0,2,3, 4,6,5, 4,7,6, 0,4,5, 0,5,1,
        1,5,6, 1,6,2, 2,6,7, 2,7,3, 3,7,4, 3,4,0};
    for (const auto index : faces) mesh.indices.push_back(base + index);
}

void append_vertical_disc(RoadRenderMesh& mesh, double center_x, double center_y, double center_z,
    double face_x, double face_z, double radius, double thickness,
    std::uint32_t profile_code, std::uint32_t special_flag,
    corridor::CorridorElementType element_type, std::uint32_t sides = 20U) {
    const auto magnitude = std::hypot(face_x, face_z);
    if (magnitude <= epsilon || radius <= epsilon || thickness <= epsilon) return;
    face_x /= magnitude;
    face_z /= magnitude;
    const double horizontal_x = -face_z;
    const double horizontal_z = face_x;
    sides = std::clamp(sides, 8U, 20U);
    const auto flags = static_cast<std::uint32_t>(RoadRenderCorridorBand) | special_flag |
        (static_cast<std::uint32_t>(element_type) << road_render_element_shift) |
        (static_cast<std::uint32_t>(corridor::CorridorSurface::Concrete) << road_render_surface_shift);
    const auto append_vertex = [&](double x, double y, double z) {
        RoadRenderVertex vertex{{static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)},
            {0.48F, 0.50F, 0.50F, 1.0F}};
        vertex.road_profile = profile_code;
        vertex.road_flags = flags;
        mesh.vertices.push_back(vertex);
        mesh.structural_values.push_back(0U);
    };
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    for (const auto side : {-1.0, 1.0}) {
        append_vertex(center_x + face_x * thickness * 0.5 * side,
            center_y, center_z + face_z * thickness * 0.5 * side);
        for (std::uint32_t index = 0U; index < sides; ++index) {
            const auto angle = static_cast<double>(index) * 2.0 * std::numbers::pi / sides;
            append_vertex(center_x + face_x * thickness * 0.5 * side + horizontal_x * std::cos(angle) * radius,
                center_y + std::sin(angle) * radius,
                center_z + face_z * thickness * 0.5 * side + horizontal_z * std::cos(angle) * radius);
        }
    }
    const auto back_center = base;
    const auto front_center = base + sides + 1U;
    for (std::uint32_t index = 0U; index < sides; ++index) {
        const auto next = (index + 1U) % sides;
        const auto back = base + 1U + index;
        const auto back_next = base + 1U + next;
        const auto front = front_center + 1U + index;
        const auto front_next = front_center + 1U + next;
        mesh.indices.insert(mesh.indices.end(), {
            back_center, back_next, back,
            front_center, front, front_next,
            back, back_next, front_next,
            back, front_next, front});
    }
}

// Small vertical cylinders are deliberately kept separate from the general
// asset builder. Road furniture is rebuilt per segment/page and must remain
// cheap enough to instance over a large city. Eight sides preserve a readable
// round silhouette at near/medium distance for poles and bollards.
void append_vertical_cylinder(RoadRenderMesh& mesh, double center_x, double base_y,
    double center_z, double radius, double height, std::uint32_t profile_code,
    std::uint32_t special_flag, corridor::CorridorElementType element_type,
    std::uint32_t sides = 8U, double top_radius_ratio = 1.0) {
    if (radius <= epsilon || height <= epsilon) return;
    sides = std::clamp(sides, 6U, 20U);
    const auto flags = static_cast<std::uint32_t>(RoadRenderCorridorBand) | special_flag |
        (static_cast<std::uint32_t>(element_type) << road_render_element_shift) |
        (static_cast<std::uint32_t>(corridor::CorridorSurface::Concrete) << road_render_surface_shift);
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    const auto append_vertex = [&](double y, double angle) {
        const double ring_radius = radius * (y > base_y ? top_radius_ratio : 1.0);
        RoadRenderVertex vertex{{static_cast<float>(center_x + std::cos(angle) * ring_radius),
            static_cast<float>(y), static_cast<float>(center_z + std::sin(angle) * ring_radius)},
            {0.48F, 0.50F, 0.50F, 1.0F}};
        vertex.road_profile = profile_code;
        vertex.road_flags = flags;
        mesh.vertices.push_back(vertex);
        mesh.structural_values.push_back(0U);
    };
    for (const double y : {base_y, base_y + height}) {
        for (std::uint32_t side = 0U; side < sides; ++side) {
            append_vertex(y, static_cast<double>(side) * 2.0 * std::numbers::pi / sides);
        }
    }
    const auto top = base + sides;
    for (std::uint32_t side = 0U; side < sides; ++side) {
        const auto next = (side + 1U) % sides;
        mesh.indices.insert(mesh.indices.end(), {
            base + side, base + next, top + next,
            base + side, top + next, top + side});
    }
    // Caps cost only one additional triangle fan each and prevent the pole
    // from reading as an open paper tube in low-angle camera views.
    const auto append_center = [&](double y) {
        RoadRenderVertex vertex{{static_cast<float>(center_x), static_cast<float>(y),
            static_cast<float>(center_z)}, {0.48F, 0.50F, 0.50F, 1.0F}};
        vertex.road_profile = profile_code;
        vertex.road_flags = flags;
        mesh.vertices.push_back(vertex);
        mesh.structural_values.push_back(0U);
    };
    const auto bottom_center = static_cast<std::uint32_t>(mesh.vertices.size());
    append_center(base_y);
    const auto top_center = static_cast<std::uint32_t>(mesh.vertices.size());
    append_center(base_y + height);
    for (std::uint32_t side = 0U; side < sides; ++side) {
        const auto next = (side + 1U) % sides;
        mesh.indices.insert(mesh.indices.end(), {
            bottom_center, base + next, base + side,
            top_center, top + side, top + next});
    }
}

// A tiny deterministic hash keeps street furniture correlated with segment
// identity while avoiding the visually destructive "every road gets one"
// pattern. It is intentionally independent of simulation state/save data.
double roadside_style_hash(std::uint64_t value) noexcept {
    value ^= value >> 30U;
    value *= 0xbf58476d1ce4e5b9ULL;
    value ^= value >> 27U;
    value *= 0x94d049bb133111ebULL;
    value ^= value >> 31U;
    return static_cast<double>(value >> 11U) * (1.0 / 9007199254740992.0);
}

std::size_t presentation_class_index(RoadPresentationClass road_class) noexcept {
    const auto value = static_cast<std::size_t>(road_class);
    return std::min<std::size_t>(value, 3U);
}

bool sample_render_path(std::span<const transport::RoadGeometryPoint> points,
    std::span<const double> elevations, std::span<const double> distances, double target,
    transport::RoadGeometryPoint& point, transport::RoadGeometryPoint& tangent,
    double& elevation) noexcept {
    if (points.size() < 2U || elevations.size() != points.size() || distances.size() != points.size()) return false;
    target = std::clamp(target, distances.front(), distances.back());
    auto upper = std::lower_bound(distances.begin(), distances.end(), target);
    std::size_t right = upper == distances.end() ? points.size() - 1U :
        static_cast<std::size_t>(upper - distances.begin());
    if (right == 0U) right = 1U;
    const auto left = right - 1U;
    const auto span = distances[right] - distances[left];
    const auto ratio = span <= epsilon ? 0.0 : (target - distances[left]) / span;
    point = {points[left].x + (points[right].x - points[left].x) * ratio,
        points[left].y + (points[right].y - points[left].y) * ratio};
    tangent = {points[right].x - points[left].x, points[right].y - points[left].y};
    const auto tangent_length = std::hypot(tangent.x, tangent.y);
    if (tangent_length <= epsilon) return false;
    tangent.x /= tangent_length;
    tangent.y /= tangent_length;
    elevation = elevations[left] + (elevations[right] - elevations[left]) * ratio;
    return true;
}

double road_edge_height(const terrain::TerrainHeightfield* heightfield,
    const transport::RoadSourceSegment& segment, double world_x, double world_z,
    double logical_height, double render_offset) noexcept {
    if (heightfield != nullptr && segment.elevation_mode == transport::RoadElevationMode::FollowTerrain &&
        segment.grade == transport::RoadGrade::AtGrade) {
        return static_cast<double>(heightfield->sample_render_height(world_x, world_z)) + render_offset;
    }
    return logical_height + render_offset;
}

bool clip_segment_centerline(std::vector<transport::RoadGeometryPoint>& points,
    std::vector<double>& elevations, std::vector<double>& distances,
    double from_cutback, double to_cutback) {
    if (points.size() < 2U || elevations.size() != points.size() || distances.size() != points.size()) return false;
    const auto total = distances.back();
    const auto start = std::clamp(from_cutback, 0.0, total * 0.49);
    const auto end = total - std::clamp(to_cutback, 0.0, total * 0.49);
    if (end - start <= epsilon) return false;
    const auto sample = [&](double target, transport::RoadGeometryPoint& point, double& elevation) {
        const auto upper = std::lower_bound(distances.begin(), distances.end(), target);
        if (upper == distances.begin()) { point = points.front(); elevation = elevations.front(); return; }
        if (upper == distances.end()) { point = points.back(); elevation = elevations.back(); return; }
        const auto right = static_cast<std::size_t>(upper - distances.begin());
        const auto left = right - 1U;
        const auto span = distances[right] - distances[left];
        const auto t = span <= epsilon ? 0.0 : (target - distances[left]) / span;
        point = {points[left].x + (points[right].x - points[left].x) * t,
            points[left].y + (points[right].y - points[left].y) * t};
        elevation = elevations[left] + (elevations[right] - elevations[left]) * t;
    };
    std::vector<transport::RoadGeometryPoint> clipped_points;
    std::vector<double> clipped_elevations;
    std::vector<double> clipped_distances;
    clipped_points.reserve(points.size() + 2U);
    clipped_elevations.reserve(elevations.size() + 2U);
    clipped_distances.reserve(distances.size() + 2U);
    transport::RoadGeometryPoint point{};
    double elevation = 0.0;
    sample(start, point, elevation);
    clipped_points.push_back(point); clipped_elevations.push_back(elevation); clipped_distances.push_back(start);
    for (std::size_t index = 1U; index + 1U < points.size(); ++index) {
        if (distances[index] > start + epsilon && distances[index] < end - epsilon) {
            clipped_points.push_back(points[index]);
            clipped_elevations.push_back(elevations[index]);
            clipped_distances.push_back(distances[index]);
        }
    }
    sample(end, point, elevation);
    if (std::hypot(point.x - clipped_points.back().x, point.y - clipped_points.back().y) > epsilon) {
        clipped_points.push_back(point); clipped_elevations.push_back(elevation); clipped_distances.push_back(end);
    } else {
        clipped_points.back() = point; clipped_elevations.back() = elevation; clipped_distances.back() = end;
    }
    points = std::move(clipped_points);
    elevations = std::move(clipped_elevations);
    distances = std::move(clipped_distances);
    return points.size() >= 2U;
}

struct RoadEarthworkCrossSection {
    transport::RoadGeometryPoint inner{};
    transport::RoadGeometryPoint toe{};
    transport::RoadGeometryPoint wall{};
    double formation_y = 0.0;
    double toe_y = 0.0;
    double wall_terrain_y = 0.0;
    double distance = 0.0;
    double delta = 0.0;
    bool surface = false;
    bool graded_shoulder = false;
};

std::uint32_t earthwork_flags(std::uint32_t element) noexcept {
    return static_cast<std::uint32_t>(RoadRenderCorridorBand) |
        (element << road_render_element_shift) |
        (static_cast<std::uint32_t>(corridor::CorridorSurface::Concrete) <<
            road_render_surface_shift);
}

void append_earthwork_vertex(RoadRenderMesh& mesh,
    transport::RoadGeometryPoint point, double elevation, double lateral_coordinate,
    double longitudinal_coordinate, std::uint32_t profile_code, std::uint32_t element) {
    RoadRenderVertex vertex{{static_cast<float>(point.x), static_cast<float>(elevation),
        static_cast<float>(point.y)}, {0.48F, 0.50F, 0.50F, 1.0F}};
    vertex.road_coordinates[0] = static_cast<float>(lateral_coordinate);
    vertex.road_coordinates[1] = static_cast<float>(longitudinal_coordinate);
    vertex.road_profile = profile_code;
    vertex.road_flags = earthwork_flags(element);
    mesh.vertices.push_back(vertex);
    mesh.structural_values.push_back(0U);
}

// Convert the already-authoritative fixed road/terrain relationship into
// close-range construction evidence. The actual heightfield edits and costs
// remain owned by road construction; this renderer only exposes their cut,
// fill, retaining and drainage vocabulary. Keeping the result in the road
// page mesh also gives it the existing invalidation and LOD lifecycle.
void append_road_earthwork_surfaces(RoadRenderMesh& mesh,
    std::span<const transport::RoadGeometryPoint> points,
    std::span<const double> elevations, std::span<const double> distances,
    const terrain::TerrainHeightfield& terrain_heightfield,
    const terrain::RoadStructuralProfile& structural_profile,
    const corridor::RuntimeCorridorType& runtime, CorridorRenderLod lod,
    std::uint32_t profile_code) {
    if (!structural_profile.complete || lod == CorridorRenderLod::Far ||
        points.size() < 2U || elevations.size() != points.size() ||
        distances.size() != points.size()) return;

    constexpr double shoulder_outset = 0.35;
    constexpr double transition_width = 6.40;
    constexpr double visible_delta = 0.28;
    constexpr double retaining_delta = 1.20;
    constexpr double surface_separation = 0.025;
    const std::size_t sample_limit = lod == CorridorRenderLod::Near ? 320U : 160U;
    const auto sample_count = std::min(points.size(), sample_limit);
    if (sample_count < 2U) return;

    for (const auto side : {-1.0, 1.0}) {
        const auto extent = side < 0.0 ? runtime.left_extent : runtime.right_extent;
        const auto inner_offset = side * (extent + shoulder_outset);
        const auto wall_offset = side * (extent + 0.62);
        const auto toe_offset = side * (extent + transition_width);
        std::vector<RoadEarthworkCrossSection> sections;
        sections.reserve(sample_count);
        for (std::size_t sample_index = 0U; sample_index < sample_count; ++sample_index) {
            const auto index = sample_index * (points.size() - 1U) / (sample_count - 1U);
            const auto& previous = points[index == 0U ? 0U : index - 1U];
            const auto& next = points[index + 1U < points.size() ? index + 1U : index];
            auto tangent_x = next.x - previous.x;
            auto tangent_z = next.y - previous.y;
            const auto tangent_length = std::hypot(tangent_x, tangent_z);
            if (tangent_length <= epsilon) continue;
            tangent_x /= tangent_length;
            tangent_z /= tangent_length;
            const auto offset_point = [&](double offset) {
                return transport::RoadGeometryPoint{
                    points[index].x - tangent_z * offset,
                    points[index].y + tangent_x * offset};
            };
            RoadEarthworkCrossSection section{};
            section.inner = offset_point(inner_offset);
            section.wall = offset_point(wall_offset);
            section.toe = offset_point(toe_offset);
            section.formation_y = elevations[index];
            section.toe_y = terrain_heightfield.sample_render_height(
                section.toe.x, section.toe.y);
            section.wall_terrain_y = terrain_heightfield.sample_render_height(
                section.wall.x, section.wall.y);
            const auto inner_terrain_y = terrain_heightfield.sample_render_height(
                section.inner.x, section.inner.y);
            section.delta = section.formation_y - section.toe_y;
            section.distance = distances[index];
            section.surface = structure_at(structural_profile, distances[index]) ==
                transport::RoadStructuralType::Surface;
            // A real terrain brush leaves the shoulder close to formation.
            // This guards against drawing a drain on an ungraded cliff while
            // still allowing the exposed slope to preview a pending cut/fill.
            section.graded_shoulder = std::abs(inner_terrain_y - section.formation_y) < 0.55;
            sections.push_back(section);
        }

        for (std::size_t index = 1U; index < sections.size(); ++index) {
            const auto& a = sections[index - 1U];
            const auto& b = sections[index];
            // Keep the transition to daylight and across cut/fill changes.
            // Discarding either endpoint used to leave full longitudinal gaps
            // on rolling ground, especially after the Medium sampling limit.
            if (!a.surface || !b.surface ||
                (std::abs(a.delta) < visible_delta && std::abs(b.delta) < visible_delta)) continue;

            const auto earth_base = static_cast<std::uint32_t>(mesh.vertices.size());
            append_earthwork_vertex(mesh, a.inner, a.formation_y + surface_separation,
                side, a.distance, profile_code, road_render_exposed_earth_element);
            append_earthwork_vertex(mesh, b.inner, b.formation_y + surface_separation,
                side, b.distance, profile_code, road_render_exposed_earth_element);
            append_earthwork_vertex(mesh, a.toe, a.toe_y + surface_separation,
                side * 2.0, a.distance, profile_code, road_render_exposed_earth_element);
            append_earthwork_vertex(mesh, b.toe, b.toe_y + surface_separation,
                side * 2.0, b.distance, profile_code, road_render_exposed_earth_element);
            mesh.indices.insert(mesh.indices.end(), {
                earth_base, earth_base + 2U, earth_base + 1U,
                earth_base + 1U, earth_base + 2U, earth_base + 3U,
                earth_base, earth_base + 1U, earth_base + 2U,
                earth_base + 1U, earth_base + 3U, earth_base + 2U});
            if (a.delta < 0.0 || b.delta < 0.0) ++mesh.cut_slope_sections;
            if (a.delta >= 0.0 || b.delta >= 0.0) ++mesh.fill_slope_sections;

            if (std::signbit(a.delta) == std::signbit(b.delta) && std::min(std::abs(a.delta), std::abs(b.delta)) >= retaining_delta &&
                a.graded_shoulder && b.graded_shoulder) {
                const auto wall_base = static_cast<std::uint32_t>(mesh.vertices.size());
                const auto wall_bounds = [](const RoadEarthworkCrossSection& section) {
                    const auto terrain = section.wall_terrain_y;
                    const auto formation = section.formation_y;
                    return std::pair{std::min(terrain, formation) + 0.02,
                        std::max(terrain, formation) + 0.08};
                };
                const auto a_bounds = wall_bounds(a);
                const auto b_bounds = wall_bounds(b);
                append_earthwork_vertex(mesh, a.wall, a_bounds.first, side, a.distance,
                    profile_code, road_render_retaining_wall_element);
                append_earthwork_vertex(mesh, b.wall, b_bounds.first, side, b.distance,
                    profile_code, road_render_retaining_wall_element);
                append_earthwork_vertex(mesh, a.wall, a_bounds.second, side, a.distance,
                    profile_code, road_render_retaining_wall_element);
                append_earthwork_vertex(mesh, b.wall, b_bounds.second, side, b.distance,
                    profile_code, road_render_retaining_wall_element);
                mesh.indices.insert(mesh.indices.end(), {
                    wall_base, wall_base + 1U, wall_base + 2U,
                    wall_base + 1U, wall_base + 3U, wall_base + 2U,
                    wall_base, wall_base + 2U, wall_base + 1U,
                    wall_base + 1U, wall_base + 2U, wall_base + 3U});
                ++mesh.retaining_wall_sections;
            }

            if (lod == CorridorRenderLod::Near && a.delta < 0.0 &&
                a.graded_shoulder && b.graded_shoulder) {
                const auto drain_base = static_cast<std::uint32_t>(mesh.vertices.size());
                const auto drain_outer_a = transport::RoadGeometryPoint{
                    std::lerp(a.inner.x, a.wall.x, 0.72), std::lerp(a.inner.y, a.wall.y, 0.72)};
                const auto drain_outer_b = transport::RoadGeometryPoint{
                    std::lerp(b.inner.x, b.wall.x, 0.72), std::lerp(b.inner.y, b.wall.y, 0.72)};
                append_earthwork_vertex(mesh, a.inner, a.formation_y + 0.035, side,
                    a.distance, profile_code, road_render_drainage_element);
                append_earthwork_vertex(mesh, b.inner, b.formation_y + 0.035, side,
                    b.distance, profile_code, road_render_drainage_element);
                append_earthwork_vertex(mesh, drain_outer_a, a.formation_y + 0.018,
                    side * 1.08, a.distance, profile_code, road_render_drainage_element);
                append_earthwork_vertex(mesh, drain_outer_b, b.formation_y + 0.018,
                    side * 1.08, b.distance, profile_code, road_render_drainage_element);
                mesh.indices.insert(mesh.indices.end(), {drain_base, drain_base + 2U,
                    drain_base + 1U, drain_base + 1U, drain_base + 2U, drain_base + 3U});
                ++mesh.drainage_sections;
            }
        }
    }
}

}

void append_japanese_road_sign(RoadRenderMesh& mesh, JapaneseRoadSign sign,
    transport::RoadGeometryPoint position, double ground_y,
    transport::RoadGeometryPoint facing, double scale, std::uint32_t profile_code) {
    const auto magnitude = std::hypot(facing.x, facing.y);
    if (!road_japanese_sign_art_assigned || magnitude <= epsilon ||
        !std::isfinite(magnitude) || !std::isfinite(ground_y) ||
        !std::isfinite(scale) || scale <= epsilon || profile_code == 0U) return;
    facing.x /= magnitude;
    facing.y /= magnitude;
    // `facing` points toward the reader. Their right is the opposite of a
    // traveller looking along that vector; using the latter mirrors every
    // letter (most visibly the parking P) on the readable side of the sign.
    const transport::RoadGeometryPoint right{-facing.y, facing.x};
    append_vertical_cylinder(mesh, position.x, ground_y, position.y,
        scale * .032, scale * 2.48, profile_code, RoadRenderRoadsideProp,
        corridor::CorridorElementType::Separator, 6U);
    // Front and galvanized rear share the supplied alpha silhouette. There is
    // no square backing behind a triangle/diamond, and no reversed rear text.
    for (const bool back : {false, true}) {
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        constexpr std::array<std::array<float, 2>, 4> uv{{
            {0.F, 0.F}, {0.F, 1.F}, {1.F, 1.F}, {1.F, 0.F}}};
        for (const auto coordinate : uv) {
            const double lateral = (coordinate[0] - .5) * scale * .82;
            const double face_offset = scale * (back ? .025 : .045);
            RoadRenderVertex vertex{{
                static_cast<float>(position.x + right.x * lateral + facing.x * face_offset),
                static_cast<float>(ground_y + scale * (2.22 + (.5 - coordinate[1]) * .82)),
                static_cast<float>(position.y + right.y * lateral + facing.y * face_offset)},
                {.72F, .73F, .71F, 1.F}};
            vertex.road_profile = profile_code;
            vertex.road_flags = RoadRenderCorridorBand | RoadRenderRoadsideProp |
                (road_japanese_sign_element << road_render_element_shift);
            vertex.road_coordinates[0] = coordinate[0];
            vertex.road_coordinates[1] = coordinate[1];
            vertex.asset_material = static_cast<std::uint32_t>(sign) |
                (back ? road_japanese_sign_back_marker : 0U);
            mesh.vertices.push_back(vertex);
            mesh.structural_values.push_back(0U);
        }
        if (back) mesh.indices.insert(mesh.indices.end(),
            {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
        else mesh.indices.insert(mesh.indices.end(),
            {base, base + 2U, base + 1U, base, base + 3U, base + 2U});
    }
}

void append_bridge_pier(RoadRenderMesh& mesh, BridgePierStyle style,
    transport::RoadGeometryPoint position, transport::RoadGeometryPoint tangent,
    double ground_y, double deck_bottom_y, double corridor_half_width,
    bool cantilever_positive_side) {
    const auto magnitude = std::hypot(tangent.x, tangent.y);
    if (magnitude <= epsilon || !std::isfinite(ground_y) || !std::isfinite(deck_bottom_y) ||
        !std::isfinite(corridor_half_width) || corridor_half_width <= epsilon ||
        deck_bottom_y <= ground_y + 0.30) return;
    tangent.x /= magnitude;
    tangent.y /= magnitude;
    const transport::RoadGeometryPoint normal{-tangent.y, tangent.x};
    const auto structural = structural_value(transport::RoadStructuralType::Bridge);
    const auto support_height = deck_bottom_y - ground_y;
    // Tall viaducts need visibly heavier columns and foundations. Furniture is
    // measured from the deck and remains full-size; scaling the support, not
    // the lamps or signs, keeps the scene readable and structurally plausible.
    const auto column_half = std::clamp(std::max(corridor_half_width * 0.055,
        support_height * 0.024), 0.14, 0.82);
    const auto along_half = std::clamp(std::max(corridor_half_width * 0.060,
        support_height * 0.020), 0.16, 0.72);
    const auto cap_depth = std::clamp(std::max(corridor_half_width * 0.065,
        support_height * 0.018), 0.16, 0.62);
    const auto footing_height = std::clamp(support_height * 0.08, 0.16, 0.48);
    const auto column_base = ground_y + footing_height;
    const auto column_top = deck_bottom_y - cap_depth;
    if (column_top <= column_base + 0.08) return;
    const auto add_at_lateral = [&](double lateral, double base_y, double half_lateral,
        double height, double along = -1.0) {
        append_structural_oriented_box(mesh,
            position.x + normal.x * lateral, base_y, position.y + normal.y * lateral,
            tangent.x, tangent.y, along > 0.0 ? along : along_half, half_lateral, height, structural);
    };
    const auto add_column = [&](double lateral) {
        add_at_lateral(lateral, ground_y, column_half * 1.55, footing_height, along_half * 1.45);
        add_at_lateral(lateral, column_base, column_half, column_top - column_base);
    };

    if (style == BridgePierStyle::Portal) {
        const auto column_offset = corridor_half_width * 0.78;
        add_column(-column_offset);
        add_column(column_offset);
        add_at_lateral(0.0, column_top, corridor_half_width * 1.06, cap_depth, along_half * 1.35);
        ++mesh.portal_pier_count;
    } else {
        const auto side = cantilever_positive_side ? 1.0 : -1.0;
        const auto column_lateral = side * corridor_half_width * 0.68;
        const auto beam_far_lateral = -side * corridor_half_width * 1.04;
        const auto beam_center = (column_lateral + beam_far_lateral) * 0.5;
        const auto beam_half = std::abs(column_lateral - beam_far_lateral) * 0.5;
        add_column(column_lateral);
        add_at_lateral(beam_center, column_top, beam_half, cap_depth, along_half * 1.35);
        ++mesh.cantilever_pier_count;
    }
    ++mesh.pier_count;
}

double road_visual_width(transport::RoadProfile profile) noexcept {
    return transport::road_corridor_type(profile).total_width;
}

std::uint32_t road_visual_profile_code(transport::RoadProfile profile) noexcept {
    return transport::road_corridor_type(profile).visual_style.legacy_profile_code;
}

RoadDebugColor road_traffic_color(double vc) noexcept {
    switch (road_traffic_class(vc)) {
    case 0U: return {0.20f, 0.72f, 0.38f, 1.0f};
    case 1U: return {0.72f, 0.82f, 0.22f, 1.0f};
    case 2U: return {0.98f, 0.66f, 0.12f, 1.0f};
    case 3U: return {0.96f, 0.30f, 0.12f, 1.0f};
    default: return {0.72f, 0.08f, 0.16f, 1.0f};
    }
}

std::uint8_t road_traffic_class(double vc) noexcept {
    if (!std::isfinite(vc) || vc <= 0.5) return 0U;
    if (vc <= 0.8) return 1U;
    if (vc <= 1.0) return 2U;
    if (vc <= 1.5) return 3U;
    return 4U;
}

std::size_t RoadRenderPageIdHash::operator()(RoadRenderPageId page) const noexcept {
    const auto x = static_cast<std::uint64_t>(static_cast<std::uint32_t>(page.x));
    const auto y = static_cast<std::uint64_t>(static_cast<std::uint32_t>(page.y));
    std::uint64_t value = (x << 32U) ^ y;
    value ^= value >> 30U;
    value *= 0xBF58476D1CE4E5B9ULL;
    value ^= value >> 27U;
    return static_cast<std::size_t>(value);
}

void clip_road_pedestrian_surfaces(RoadRenderMesh& mesh,
    std::span<const RoadCarriagewayExclusion> exclusions) {
    if (exclusions.empty()) return;
    using Polygon = std::vector<RoadRenderVertex>;
    const auto interpolate = [](const RoadRenderVertex& first, const RoadRenderVertex& second,
        double fraction) {
        auto result = first;
        const auto blend = static_cast<float>(fraction);
        for (std::size_t index = 0U; index < 3U; ++index)
            result.position[index] = std::lerp(first.position[index], second.position[index], blend);
        for (std::size_t index = 0U; index < 4U; ++index)
            result.color[index] = std::lerp(first.color[index], second.color[index], blend);
        for (std::size_t index = 0U; index < 2U; ++index)
            result.road_coordinates[index] = std::lerp(
                first.road_coordinates[index], second.road_coordinates[index], blend);
        return result;
    };
    const auto clip_half_plane = [&interpolate](const Polygon& polygon,
        transport::RoadGeometryPoint first, transport::RoadGeometryPoint second, bool inside) {
        Polygon result;
        if (polygon.empty()) return result;
        const auto signed_distance = [first, second, inside](const RoadRenderVertex& vertex) {
            const auto cross = (second.x - first.x) * (vertex.position[2] - first.y) -
                (second.y - first.y) * (vertex.position[0] - first.x);
            return inside ? cross : -cross;
        };
        auto previous = polygon.back();
        auto previous_distance = signed_distance(previous);
        for (const auto& current : polygon) {
            const auto current_distance = signed_distance(current);
            if ((previous_distance >= 0.0) != (current_distance >= 0.0)) {
                result.push_back(interpolate(previous, current,
                    previous_distance / (previous_distance - current_distance)));
            }
            if (current_distance >= 0.0) result.push_back(current);
            previous = current;
            previous_distance = current_distance;
        }
        return result;
    };
    const auto has_area = [](const Polygon& polygon) {
        // Curb faces are vertical: an XZ-only area check would discard them.
        if (polygon.size() < 3U) return false;
        for (std::size_t index = 2U; index < polygon.size(); ++index) {
            double a[3]{}, b[3]{};
            for (std::size_t axis = 0U; axis < 3U; ++axis) {
                a[axis] = polygon[index - 1U].position[axis] - polygon[0].position[axis];
                b[axis] = polygon[index].position[axis] - polygon[0].position[axis];
            }
            const auto x = a[1] * b[2] - a[2] * b[1];
            const auto y = a[2] * b[0] - a[0] * b[2];
            const auto z = a[0] * b[1] - a[1] * b[0];
            if (x * x + y * y + z * z > 1.0e-12) return true;
        }
        return false;
    };
    struct Bounds { double min_x, min_z, max_x, max_z; };
    std::vector<Bounds> exclusion_bounds;
    exclusion_bounds.reserve(exclusions.size());
    for (const auto& exclusion : exclusions) {
        Bounds bounds{exclusion[0].x, exclusion[0].y, exclusion[0].x, exclusion[0].y};
        for (const auto point : exclusion) {
            bounds.min_x = std::min(bounds.min_x, point.x);
            bounds.min_z = std::min(bounds.min_z, point.y);
            bounds.max_x = std::max(bounds.max_x, point.x);
            bounds.max_z = std::max(bounds.max_z, point.y);
        }
        exclusion_bounds.push_back(bounds);
    }
    std::vector<std::uint32_t> indices;
    indices.reserve(mesh.indices.size());
    for (std::size_t triangle = 0U; triangle + 2U < mesh.indices.size(); triangle += 3U) {
        const auto first_index = mesh.indices[triangle];
        const auto flags = mesh.vertices[first_index].road_flags;
        const auto element=(flags >> road_render_element_shift) & 0xffU;
        const bool pedestrian_surface = (flags & RoadRenderCorridorBand) != 0U &&
            (element == static_cast<std::uint32_t>(corridor::CorridorElementType::Sidewalk) ||
             element == road_render_pedestrian_shoulder_element) &&
            (flags & (RoadRenderRoadsideProp | RoadRenderStreetLight |
                RoadRenderTrafficSignal | RoadRenderPedestrianFence)) == 0U;
        bool changed = false;
        std::vector<Polygon> remaining;
        std::vector<std::size_t> candidates;
        if (pedestrian_surface) {
            const auto& first = mesh.vertices[first_index];
            Bounds triangle_bounds{first.position[0], first.position[2],
                first.position[0], first.position[2]};
            for (std::size_t corner = 1U; corner < 3U; ++corner) {
                const auto& vertex = mesh.vertices[mesh.indices[triangle + corner]];
                triangle_bounds.min_x = std::min(triangle_bounds.min_x, static_cast<double>(vertex.position[0]));
                triangle_bounds.min_z = std::min(triangle_bounds.min_z, static_cast<double>(vertex.position[2]));
                triangle_bounds.max_x = std::max(triangle_bounds.max_x, static_cast<double>(vertex.position[0]));
                triangle_bounds.max_z = std::max(triangle_bounds.max_z, static_cast<double>(vertex.position[2]));
            }
            for (std::size_t index = 0U; index < exclusion_bounds.size(); ++index) {
                const auto& bounds = exclusion_bounds[index];
                if (triangle_bounds.max_x >= bounds.min_x && triangle_bounds.min_x <= bounds.max_x &&
                    triangle_bounds.max_z >= bounds.min_z && triangle_bounds.min_z <= bounds.max_z)
                    candidates.push_back(index);
            }
        }
        if (!candidates.empty()) {
            remaining.push_back({mesh.vertices[first_index], mesh.vertices[mesh.indices[triangle + 1U]],
                mesh.vertices[mesh.indices[triangle + 2U]]});
            for (const auto exclusion_index : candidates) {
                const auto& exclusion = exclusions[exclusion_index];
                const auto& bounds = exclusion_bounds[exclusion_index];
                std::vector<Polygon> outside;
                for (const auto& polygon : remaining) {
                    if (std::all_of(polygon.begin(), polygon.end(), [&bounds](const auto& vertex) {
                            return vertex.position[0] < bounds.min_x;
                        }) || std::all_of(polygon.begin(), polygon.end(), [&bounds](const auto& vertex) {
                            return vertex.position[0] > bounds.max_x;
                        }) || std::all_of(polygon.begin(), polygon.end(), [&bounds](const auto& vertex) {
                            return vertex.position[2] < bounds.min_z;
                        }) || std::all_of(polygon.begin(), polygon.end(), [&bounds](const auto& vertex) {
                            return vertex.position[2] > bounds.max_z;
                        })) {
                        outside.push_back(polygon);
                        continue;
                    }
                    auto overlap = polygon;
                    for (std::size_t edge = 0U; edge < exclusion.size(); ++edge)
                        overlap = clip_half_plane(overlap, exclusion[edge],
                            exclusion[(edge + 1U) % exclusion.size()], true);
                    if (!has_area(overlap)) {
                        outside.push_back(polygon);
                        continue;
                    }
                    changed = true;
                    auto inside = polygon;
                    // Successive outside half-planes partition the difference
                    // into disjoint convex pieces; no hull can refill the lane.
                    for (std::size_t edge = 0U; edge < exclusion.size(); ++edge) {
                        const auto first = exclusion[edge];
                        const auto second = exclusion[(edge + 1U) % exclusion.size()];
                        auto piece = clip_half_plane(inside, first, second, false);
                        if (has_area(piece)) outside.push_back(std::move(piece));
                        inside = clip_half_plane(inside, first, second, true);
                        if (inside.empty()) break;
                    }
                }
                remaining = std::move(outside);
                if (remaining.empty()) break;
            }
        }
        if (!changed) {
            indices.insert(indices.end(), mesh.indices.begin() + triangle,
                mesh.indices.begin() + triangle + 3U);
            continue;
        }
        const auto structural = mesh.structural_values.empty() ? std::uint8_t{0U} :
            mesh.structural_values[first_index];
        for (const auto& polygon : remaining) {
            const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
            mesh.vertices.insert(mesh.vertices.end(), polygon.begin(), polygon.end());
            mesh.structural_values.insert(mesh.structural_values.end(), polygon.size(), structural);
            for (std::uint32_t index = 2U; index < polygon.size(); ++index)
                indices.insert(indices.end(), {base, base + index - 1U, base + index});
        }
    }
    mesh.indices = std::move(indices);
}

bool road_utility_span_is_clear(const RoadUtilityPoleAnchor& first,
    const RoadUtilityPoleAnchor& last) {
    if (first.road_corridor.empty() || last.road_corridor.empty()) return false;
    const double sign = first.normal.x*last.normal.x + first.normal.y*last.normal.y < 0 ? -1.0 : 1.0;
    // Clip the centre and both outer conductors to the road strips, then check
    // interval coverage analytically (sampling can miss narrow lot crossings).
    for (double offset : {-0.72, 0.0, 0.72}) {
        const transport::RoadGeometryPoint a{first.position.x + first.normal.x*offset*first.scale,
            first.position.y + first.normal.y*offset*first.scale};
        const transport::RoadGeometryPoint b{last.position.x + last.normal.x*offset*last.scale*sign,
            last.position.y + last.normal.y*offset*last.scale*sign};
        std::vector<std::pair<double, double>> intervals;
        const auto clip = [&](const auto& strips) {
            for (const auto& quad : strips) {
                double winding = 0;
                for (unsigned i = 0; i < 4; ++i)
                    winding += quad[i].x*quad[(i+1)%4].y - quad[i].y*quad[(i+1)%4].x;
                if (std::abs(winding) < 1e-9) continue;
                const double orientation = winding > 0 ? 1 : -1;
                double lo = 0, hi = 1;
                for (unsigned i = 0; i < 4 && lo <= hi; ++i) {
                    const auto p = quad[i], q = quad[(i+1)%4];
                    const auto side = [&](auto v) {
                        return orientation*((q.x-p.x)*(v.y-p.y)-(q.y-p.y)*(v.x-p.x));
                    };
                    const double start = side(a), delta = side(b)-start;
                    if (std::abs(delta) < 1e-12) { if (start < -1e-8) hi = -1; }
                    else if (delta > 0) lo = std::max(lo, (-1e-8-start)/delta);
                    else hi = std::min(hi, (-1e-8-start)/delta);
                }
                if (lo <= hi) intervals.emplace_back(lo, hi);
            }
        };
        clip(first.road_corridor); clip(last.road_corridor);
        std::sort(intervals.begin(), intervals.end());
        double covered = 0;
        for (const auto [lo, hi] : intervals) {
            if (lo > covered + 1e-8) break;
            covered = std::max(covered, hi);
        }
        if (covered < 1-1e-8) return false;
    }
    return true;
}

void append_road_junction_wires(RoadRenderMesh& mesh,
    std::span<const RoadUtilityPoleAnchor> endpoints) {
    if (endpoints.size() < 2U) return;
    std::vector<RoadUtilityPoleAnchor> anchors(endpoints.begin(), endpoints.end());
    std::vector<double> support_bases(endpoints.size(), 0.0);
    std::vector<std::array<std::uint32_t, 3>> walking_triangles;
    std::vector<std::array<float, 3>> signal_positions;
    const auto walking = [](const RoadRenderVertex& v) {
        return (v.road_flags & RoadRenderCorridorBand) != 0U &&
            (v.road_flags & (RoadRenderCurbFace | RoadRenderCurbRamp | RoadRenderTactilePaving)) == 0U &&
            ((v.road_flags >> road_render_element_shift) & 255U) ==
                static_cast<unsigned>(corridor::CorridorElementType::Sidewalk);
    };
    bool support_geometry_ready = false;
    const auto prepare_support_geometry = [&] {
        if (support_geometry_ready) return;
        // Straight continuations and rejected corners need no support search.
        // Snapshot once at the first eligible corner; this phase has not yet
        // appended any geometry, so every pair sees the same original mesh.
        for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
            if (walking(mesh.vertices[mesh.indices[i]]) && walking(mesh.vertices[mesh.indices[i + 1]]) &&
                walking(mesh.vertices[mesh.indices[i + 2]]))
                walking_triangles.push_back({mesh.indices[i], mesh.indices[i + 1], mesh.indices[i + 2]});
        for (const auto& vertex : mesh.vertices)
            if ((vertex.road_flags & RoadRenderTrafficSignal) != 0U)
                signal_positions.push_back({vertex.position[0], vertex.position[1], vertex.position[2]});
        support_geometry_ready = true;
    };
    // A bend needs a supported corner, not a diagonal shortcut across the
    // carriageway. Only use existing raised walking surfaces; no pole may be
    // invented over a private lot, road mouth, or a mesh-free far-LOD node.
    const auto walking_height = [&](transport::RoadGeometryPoint point) -> std::optional<double> {
        for (const auto& triangle : walking_triangles) {
            const auto& a = mesh.vertices[triangle[0]];
            const auto& b = mesh.vertices[triangle[1]];
            const auto& c = mesh.vertices[triangle[2]];
            const double ax = b.position[0] - a.position[0], az = b.position[2] - a.position[2];
            const double bx = c.position[0] - a.position[0], bz = c.position[2] - a.position[2];
            const double determinant = ax * bz - az * bx;
            if (std::abs(determinant) < 1e-8) continue;
            const double px = point.x - a.position[0], pz = point.y - a.position[2];
            const double u = (px * bz - pz * bx) / determinant;
            const double v = (ax * pz - az * px) / determinant;
            if (u >= -1e-7 && v >= -1e-7 && u + v <= 1.0 + 1e-7)
                return a.position[1] + u * (b.position[1] - a.position[1]) +
                    v * (c.position[1] - a.position[1]);
        }
        return std::nullopt;
    };
    for (std::size_t i = 0; i < endpoints.size(); ++i)
        for (std::size_t j = i + 1; j < endpoints.size(); ++j) {
            const auto& a = endpoints[i]; const auto& b = endpoints[j];
            if (a.node_id != b.node_id || std::abs(a.height - b.height) > 6.0) continue;
            const transport::RoadGeometryPoint da{-a.normal.y, a.normal.x}, db{-b.normal.y, b.normal.x};
            const double denominator = da.x * db.y - da.y * db.x;
            if (std::abs(denominator) < .2) continue;
            const double dx = b.position.x - a.position.x, dz = b.position.y - a.position.y;
            const double along = (dx * db.y - dz * db.x) / denominator;
            const transport::RoadGeometryPoint corner{a.position.x + da.x * along, a.position.y + da.y * along};
            if (std::hypot(corner.x - a.position.x, corner.y - a.position.y) > 80.0 ||
                std::hypot(corner.x - b.position.x, corner.y - b.position.y) > 80.0) continue;
            prepare_support_geometry();
            std::optional<transport::RoadGeometryPoint> supported;
            double base = 0.0;
            for (const double radius : {0.0, .25, .5, .75, 1.0, 1.5}) {
                for (unsigned direction = 0; direction < 8U && !supported; ++direction) {
                    const double angle = direction * .7853981633974483;
                    const transport::RoadGeometryPoint point{corner.x + radius * std::cos(angle),
                        corner.y + radius * std::sin(angle)};
                    const auto y = walking_height(point);
                    if (!y) continue;
                    bool fits = true;
                    for (const auto& signal : signal_positions)
                        if (signal[1] < *y + .3 && std::hypot(signal[0] - point.x, signal[2] - point.y) < 1.5) {
                            fits = false;
                            break;
                        }
                    for (unsigned side=0;side<12&&fits;++side) {
                        const double footprint_angle=static_cast<double>(side)*std::numbers::pi/6.0;
                        fits &= walking_height({point.x+.18*std::cos(footprint_angle),
                            point.y+.18*std::sin(footprint_angle)}).has_value();
                    }
                    if (fits) { supported = point; base = *y; }
                }
                if (supported) break;
            }
            if (!supported || (a.height + b.height) * .5 - base < 4.0) continue;
            if (std::any_of(anchors.begin(), anchors.end(), [&](const auto& old) {
                return old.node_id == a.node_id && std::hypot(old.position.x - supported->x,
                    old.position.y - supported->y) < 1.0;
            })) continue;
            auto support = a;
            support.position = *supported;
            support.height = (a.height + b.height) * .5;
            support.road_corridor.insert(support.road_corridor.end(), b.road_corridor.begin(), b.road_corridor.end());
            anchors.push_back(std::move(support));
            support_bases.push_back(base);
        }
    // Connect along either endpoint's road axis, with a small allowance for
    // the rounded sidewalk's offset. The road-strip test still protects lots.
    std::vector<std::pair<std::size_t, std::size_t>> spans;
    std::vector<bool> joined(anchors.size(), false);
    joined.front() = true;
    for (std::size_t edge = 1; edge < anchors.size(); ++edge) {
        std::size_t a = anchors.size(), b = anchors.size();
        double nearest = 80.0;
        for (std::size_t i = 0; i < anchors.size(); ++i) if (joined[i])
            for (std::size_t j = 0; j < anchors.size(); ++j) if (!joined[j]) {
                if (anchors[i].node_id != anchors[j].node_id ||
                    std::abs(anchors[i].height - anchors[j].height) > 6.0) continue;
                const double length = std::hypot(anchors[i].position.x - anchors[j].position.x,
                    anchors[i].position.y - anchors[j].position.y);
                if (length < .5) continue;
                const double dx = (anchors[j].position.x - anchors[i].position.x) / length;
                const double dz = (anchors[j].position.y - anchors[i].position.y) / length;
                const double across_first = std::abs(dx * anchors[i].normal.x + dz * anchors[i].normal.y);
                const double across_last = std::abs(dx * anchors[j].normal.x + dz * anchors[j].normal.y);
                if (std::min(across_first, across_last) > .12) continue;
                if (length < nearest && road_utility_span_is_clear(anchors[i], anchors[j])) {
                    nearest = length; a = i; b = j;
                }
            }
        if (b == anchors.size()) {
            // Keep other safe components connected even if the first component
            // cannot reach them without cutting across a block.
            const auto next = std::find(joined.begin(), joined.end(), false);
            if (next == joined.end()) break;
            *next = true;
            continue;
        }
        joined[b] = true;
        spans.emplace_back(a, b);
    }
    // Auxiliary corner poles are useful only when they join real endpoints.
    // Prune dead branches before emitting either their poles or their cables.
    bool pruned;
    do {
        pruned = false;
        std::vector<unsigned> degree(anchors.size(), 0U);
        for (const auto [a, b] : spans) { ++degree[a]; ++degree[b]; }
        const auto old_size = spans.size();
        std::erase_if(spans, [&](const auto& edge) {
            return (edge.first >= endpoints.size() && degree[edge.first] <= 1U) ||
                (edge.second >= endpoints.size() && degree[edge.second] <= 1U);
        });
        pruned = spans.size() != old_size;
    } while (pruned);
    std::vector<bool> used(anchors.size(), false);
    for (const auto [a, b] : spans) { used[a] = true; used[b] = true; }
    for (std::size_t i = endpoints.size(); i < anchors.size(); ++i) if (used[i]) {
        const auto& pole = anchors[i];
        const auto first_vertex = mesh.vertices.size();
        append_vertical_cylinder(mesh, pole.position.x, support_bases[i], pole.position.y,
            pole.scale * .16, pole.height - support_bases[i] + pole.scale * .42, 1U,
            RoadRenderRoadsideProp, corridor::CorridorElementType::Separator, 10U);
        append_oriented_box(mesh, pole.position.x, pole.height - pole.scale * .25, pole.position.y,
            pole.normal.x, pole.normal.y, pole.scale * .86, pole.scale * .06, pole.scale * .12,
            1U, RoadRenderRoadsideProp, corridor::CorridorElementType::Separator);
        append_oriented_box(mesh, pole.position.x, pole.height - pole.scale * 1.85, pole.position.y,
            pole.normal.x, pole.normal.y, pole.scale * .54, pole.scale * .055, pole.scale * .10,
            1U, RoadRenderRoadsideProp, corridor::CorridorElementType::Separator);
        for (auto v = first_vertex; v < mesh.vertices.size(); ++v) {
            mesh.vertices[v].color[0] = .49F; mesh.vertices[v].color[1] = .52F;
            mesh.vertices[v].color[2] = .51F; mesh.vertices[v].color[3] = 1.0F;
        }
        for (const double offset : {-0.68, 0.0, 0.68}) {
            const auto insulator_begin = mesh.vertices.size();
            append_vertical_cylinder(mesh, pole.position.x + pole.normal.x * offset * pole.scale,
                pole.height - pole.scale * .22, pole.position.y + pole.normal.y * offset * pole.scale,
                pole.scale * .085, pole.scale * .25, 1U, RoadRenderRoadsideProp,
                corridor::CorridorElementType::Separator, 6U);
            for (auto v = insulator_begin; v < mesh.vertices.size(); ++v) {
                mesh.vertices[v].color[0] = .71F; mesh.vertices[v].color[1] = .74F;
                mesh.vertices[v].color[2] = .69F; mesh.vertices[v].color[3] = 1.0F;
            }
        }
        ++mesh.utility_pole_count;
    }
    for (const auto [a, b] : spans) {
        const double nearest = std::hypot(anchors[a].position.x - anchors[b].position.x,
            anchors[a].position.y - anchors[b].position.y);
        ++mesh.utility_wire_span_count;
        const auto& first = anchors[a]; const auto& last = anchors[b];
        const double scale = std::min(first.scale, last.scale);
        const double normal_sign = first.normal.x*last.normal.x + first.normal.y*last.normal.y < 0 ? -1.0 : 1.0;
        for (double offset : {-0.68, 0.0, 0.68, -0.36, 0.36}) {
            const bool communication = std::abs(offset) == .36;
            // Match the segment pole's lower crossarm and conductors exactly.
            const double drop = communication ? scale * 1.8 : 0.0;
            const transport::RoadGeometryPoint start{first.position.x + first.normal.x*offset*first.scale,
                first.position.y + first.normal.y*offset*first.scale};
            const transport::RoadGeometryPoint end{last.position.x + last.normal.x*offset*last.scale*normal_sign,
                last.position.y + last.normal.y*offset*last.scale*normal_sign};
            const float phase = road_wire_span_phase(start, end, offset);
            auto previous = start;
            double previous_y = first.height - drop;
            for (unsigned step = 1; step <= 12; ++step) {
                const double t = static_cast<double>(step)/12, s = 1-t;
                const transport::RoadGeometryPoint point{s*start.x+t*end.x, s*start.y+t*end.y};
                const double y = s*first.height+t*last.height-drop - std::min(1.1, nearest*.018)*4*t*s;
                const auto first_vertex = mesh.vertices.size();
                append_structural_sloped_slab(mesh, previous, point, previous_y, y,
                    scale*.030, scale*.060, 0U);
                for (auto index = first_vertex; index < mesh.vertices.size(); ++index) {
                    auto& vertex = mesh.vertices[index];
                    vertex.color[0] = .085F; vertex.color[1] = .095F;
                    vertex.color[2] = .11F; vertex.color[3] = 1.0F;
                    // Use the same lit hardware material as segment cables.
                    // Profile zero instead selected the unlit traffic palette.
                    vertex.road_profile = 1U;
                    vertex.road_flags = RoadRenderCorridorBand | RoadRenderRoadsideProp |
                        (road_render_colored_furniture_element << road_render_element_shift);
                }
                tag_road_wire_slab(mesh, first_vertex, static_cast<float>(step-1U)/12.F,
                    static_cast<float>(step)/12.F, phase);
                previous = point; previous_y = y;
            }
        }
    }
}

std::uint32_t road_walk_surface_flags(const corridor::RuntimeCorridorType& runtime,
    transport::RoadSegmentId segment, corridor::CorridorSurface surface) noexcept {
    if (runtime.total_width < 3.0 || surface > corridor::CorridorSurface::Paving)
        return static_cast<std::uint32_t>(surface) << road_render_surface_shift;
    const auto choice = roadside_style_hash(segment ^ 0x504156454d454e54ULL);
    auto finish = RoadWalkFinish::ConcreteSlabs;
    if (surface == corridor::CorridorSurface::Asphalt) {
        finish = choice < .82 ? RoadWalkFinish::Asphalt : RoadWalkFinish::PermeableAsphalt;
    } else if (surface == corridor::CorridorSurface::Paving) {
        switch (runtime.visual_style.road_appearance) {
        case corridor::RoadAppearance::Station:
            finish = choice < .64 ? RoadWalkFinish::InterlockingPavers :
                choice < .88 ? RoadWalkFinish::Granite : RoadWalkFinish::Brick;
            break;
        case corridor::RoadAppearance::Residential:
            finish = choice < .55 ? RoadWalkFinish::Asphalt :
                choice < .82 ? RoadWalkFinish::ConcreteSlabs : RoadWalkFinish::PermeableAsphalt;
            break;
        case corridor::RoadAppearance::Arterial:
        case corridor::RoadAppearance::Standard:
            finish = choice < .57 ? RoadWalkFinish::ConcreteSlabs :
                choice < .82 ? RoadWalkFinish::Granite : RoadWalkFinish::InterlockingPavers;
            break;
        }
    }
    return static_cast<std::uint32_t>(finish) << road_render_surface_shift;
}

namespace {
// Each cache owns its road-only pool, independent of unrelated application jobs.
void run_road_geometry_jobs(std::unique_ptr<jobs::JobSystem>& pool,
    std::vector<std::function<void()>> tasks, std::size_t workers) {
    if (!pool || pool->worker_count() != workers) pool = std::make_unique<jobs::JobSystem>(workers);
    try {
        pool->submit_many(std::move(tasks));
    } catch (...) {
        // submit_many may have queued a prefix before an allocation failure.
        // Drain it while every caller-owned input/output is still alive.
        pool->wait_idle();
        throw;
    }
    pool->wait_idle();
}

class RoadJobTuningScope {
    const CityDetailTuning* previous_ = active_city_detail_tuning;
public:
    explicit RoadJobTuningScope(const CityDetailTuning& tuning) { active_city_detail_tuning = &tuning; }
    ~RoadJobTuningScope() { active_city_detail_tuning = previous_; }
};

class RoadMeshBuildTimer {
    using Clock = std::chrono::steady_clock;
    RoadSegmentBuildProfile* profile_;
    RoadMeshBuildStage stage_ = RoadMeshBuildStage::Centerline;
    Clock::time_point start_;
public:
    explicit RoadMeshBuildTimer(RoadSegmentBuildProfile* profile) : profile_(profile) {
        if (profile_) start_ = Clock::now();
    }
    void stage(RoadMeshBuildStage next) {
        if (!profile_) return;
        const auto now = Clock::now();
        profile_->stage_ms[static_cast<std::size_t>(stage_)] +=
            std::chrono::duration<double, std::milli>(now - start_).count();
        start_ = now;
        stage_ = next;
    }
    ~RoadMeshBuildTimer() { stage(stage_); }
};
}

static RoadRenderMesh build_road_segment_mesh_with_pedestrian_metadata(const transport::RoadNetworkSource& source,
    const transport::RoadSourceSegment& segment, const transport::RoadSegmentTrafficStats* traffic,
    const terrain::TerrainHeightfield* terrain_heightfield, const corridor::RuntimeCorridorType* runtime_override,
    CorridorRenderLod lod, const RoadSegmentCutbacks* cutbacks,
    std::span<const RoadDrivewayAccess> driveway_accesses,std::vector<RoadPedestrianRamp>* pedestrian_ramps,
    RoadSegmentBuildProfile* profile = nullptr) {
    RoadMeshBuildTimer timer(profile);
    const CityDetailTuningScope tuning_scope;
    const auto detail_tuning=city_detail_tuning();
    RoadRenderMesh mesh;
    const auto* from = source.find_node(segment.from_node);
    const auto* to = source.find_node(segment.to_node);
    if (!from || !to) return mesh;
    if (road_is_embedded_dead_end(source, segment)) return mesh;
    auto points = transport::segment_centerline(segment, from->position, to->position);
    if (points.size() < 2) return mesh;
    const auto color = traffic ? road_traffic_color(traffic->combined_vc) : road_traffic_color(0.0);
    timer.stage(RoadMeshBuildStage::ElevationStructure);
    const auto elevation_profile = terrain_heightfield != nullptr ?
        terrain::build_road_elevation_profile(*terrain_heightfield, source, segment) : terrain::RoadElevationProfile{};
    const auto structural_profile = terrain_heightfield != nullptr &&
        (segment.elevation_mode == transport::RoadElevationMode::Fixed || segment.grade == transport::RoadGrade::GradeSeparated) ?
        terrain::build_road_structural_profile(*terrain_heightfield, source, segment, elevation_profile) : terrain::RoadStructuralProfile{};
    const auto& runtime = runtime_override != nullptr ? *runtime_override : transport::road_corridor_type(segment.profile);
    if (runtime.domain != corridor::CorridorDomain::Road || runtime.content_hash == 0U) return mesh;
    const auto infrastructure_alignment = terrain_heightfield != nullptr && structural_profile.complete ?
        terrain::build_road_infrastructure_alignment(*terrain_heightfield, source, segment,
            elevation_profile) : transport::InfrastructureAlignment{};
    const auto tunnel_portals = transport::build_tunnel_portals(infrastructure_alignment);
    timer.stage(RoadMeshBuildStage::CrossSection);
    const auto presentation = road_presentation_profile(runtime);
    const auto render_section = build_corridor_render_section(runtime, lod);
    if (render_section.bands.empty()) return mesh;
    // Record the authored cross-section once, before appending any furniture.
    // The values describe the road hierarchy rather than the current traffic
    // state, so equal source/runtime inputs remain deterministic at every LOD.
    auto& presentation_metrics = mesh.presentation_metrics;
    presentation_metrics.road_class = presentation.road_class;
    presentation_metrics.vehicle_lane_count = presentation.lane_count;
    presentation_metrics.forward_lanes = presentation.forward_lanes;
    presentation_metrics.backward_lanes = presentation.backward_lanes;
    presentation_metrics.total_width = runtime.total_width;
    for (const auto& band : runtime.bands) {
        if (band.type == corridor::CorridorElementType::VehicleLane) {
            // Sum lane widths instead of taking an envelope: the latter
            // would incorrectly count a median between opposing carriageways
            // as drivable asphalt.
            presentation_metrics.vehicle_width +=
                std::max(0.0, band.maximum_offset - band.minimum_offset);
        } else if (band.type == corridor::CorridorElementType::Median) {
            presentation_metrics.has_median = true;
            presentation_metrics.median_width +=
                std::max(0.0, band.maximum_offset - band.minimum_offset);
        } else if (band.type == corridor::CorridorElementType::Shoulder) {
            presentation_metrics.has_shoulders = true;
            presentation_metrics.shoulder_width +=
                std::max(0.0, band.maximum_offset - band.minimum_offset);
        }
    }
    presentation_metrics.render_band_count = render_section.bands.size();
    presentation_metrics.lane_marking_band_count = static_cast<std::size_t>(std::count_if(
        render_section.bands.begin(), render_section.bands.end(), [](const auto& band) {
            return band.role == CorridorRenderBandRole::LaneMarking;
        }));
    presentation_metrics.element_boundary_band_count = static_cast<std::size_t>(std::count_if(
        render_section.bands.begin(), render_section.bands.end(), [](const auto& band) {
            return band.role == CorridorRenderBandRole::ElementBoundary;
        }));
    std::vector<double> elevations(points.size(), segment.fixed_elevation);
    if (terrain_heightfield != nullptr) {
        if (elevation_profile.complete && elevation_profile.samples.size() == points.size()) {
            for (std::size_t index = 0; index < points.size(); ++index) elevations[index] = elevation_profile.samples[index].elevation;
        } else if (elevation_profile.complete) {
            points.clear(); elevations.clear(); points.reserve(elevation_profile.samples.size()); elevations.reserve(elevation_profile.samples.size());
            for (const auto& sample : elevation_profile.samples) { points.push_back(sample.position); elevations.push_back(sample.elevation); }
        }
    } else if (segment.elevation_mode == transport::RoadElevationMode::FollowTerrain) {
        const double offset = segment.grade == transport::RoadGrade::GradeSeparated ? 0.18 : 0.0;
        std::fill(elevations.begin(), elevations.end(), offset);
    } else if (segment.grade == transport::RoadGrade::GradeSeparated) {
        for (auto& elevation : elevations) elevation += 0.18;
    }
    // Terrain elevation profiles are sampled at simulation precision
    // (roughly 1m). Do not expand that density into every render band for a
    // long road: it multiplies vertices by the number of bands and can turn a
    // single fixture segment into megabytes of upload data. Keep endpoints
    // deterministic and bounded while preserving the authoritative profile.
    const std::size_t render_point_limit = lod == CorridorRenderLod::Near ? 2048U :
        (lod == CorridorRenderLod::Medium ? 1024U : 512U);
    if (points.size() > render_point_limit) {
        std::vector<transport::RoadGeometryPoint> sampled_points;
        std::vector<double> sampled_elevations;
        sampled_points.reserve(render_point_limit);
        sampled_elevations.reserve(render_point_limit);
        for (std::size_t index = 0U; index < render_point_limit; ++index) {
            const auto source_index = index * (points.size() - 1U) /
                (render_point_limit - 1U);
            sampled_points.push_back(points[source_index]);
            sampled_elevations.push_back(elevations[source_index]);
        }
        points = std::move(sampled_points);
        elevations = std::move(sampled_elevations);
    }
    std::vector<double> distances(points.size(), 0.0);
    for (std::size_t index = 1U; index < points.size(); ++index) {
        distances[index] = distances[index - 1U] +
            std::hypot(points[index].x - points[index - 1U].x, points[index].y - points[index - 1U].y);
    }
    const auto unclipped_points = points;
    const auto unclipped_elevations = elevations;
    const auto unclipped_distances = distances;
    if (cutbacks != nullptr && !clip_segment_centerline(points, elevations, distances,
        cutbacks->from ? cutbacks->from->distance : 0.0,
        cutbacks->to ? cutbacks->to->distance : 0.0)) return mesh;
    // The junction slab and every clipped segment mouth must share the exact
    // same Y coordinate. This also bends the final ramp sample smoothly into
    // the node plane instead of leaving a vertical lip at elevated T/bend joins.
    if (cutbacks != nullptr && cutbacks->from && cutbacks->from->deck_elevation)
        elevations.front() = *cutbacks->from->deck_elevation;
    if (cutbacks != nullptr && cutbacks->to && cutbacks->to->deck_elevation)
        elevations.back() = *cutbacks->to->deck_elevation;

    struct DrivewayOpening { double station, half_width, side; };
    std::vector<DrivewayOpening> driveway_openings;
    constexpr double driveway_transition = road_driveway_transition_length;
    if (presentation.metre_scale && segment.grade == transport::RoadGrade::AtGrade) {
        for (const auto& access : driveway_accesses) {
            if (access.segment_id != segment.id || !std::isfinite(access.width) ||
                access.width < 1.5 || !std::isfinite(access.center.x) ||
                !std::isfinite(access.center.y)) continue;
            double best_distance = std::numeric_limits<double>::max();
            double station = 0.0, lateral = 0.0;
            for (std::size_t i = 1; i < points.size(); ++i) {
                const auto dx = points[i].x - points[i-1].x;
                const auto dz = points[i].y - points[i-1].y;
                const auto length = std::hypot(dx, dz);
                if (length <= epsilon) continue;
                const auto px = access.center.x - points[i-1].x;
                const auto pz = access.center.y - points[i-1].y;
                const auto t = std::clamp((px*dx + pz*dz)/(length*length), 0.0, 1.0);
                const auto distance = std::hypot(px-t*dx, pz-t*dz);
                if (distance >= best_distance) continue;
                best_distance = distance;
                station = distances[i-1] + t*(distances[i]-distances[i-1]);
                lateral = (pz*dx - px*dz)/length;
            }
            const double half_width = access.width * .5;
            // A private driveway cannot erase a junction crossing or bridge.
            const double from_clearance = cutbacks && cutbacks->from ? cutbacks->from->marking_clearance : 0.0;
            const double to_clearance = cutbacks && cutbacks->to ? cutbacks->to->marking_clearance : 0.0;
            if (std::abs(lateral) < epsilon ||
                best_distance > runtime.total_width*.5 + 12.0 ||
                station-half_width-driveway_transition < distances.front()+from_clearance ||
                station+half_width+driveway_transition > distances.back()-to_clearance ||
                (structural_profile.complete && structure_at(structural_profile, station) !=
                    transport::RoadStructuralType::Surface)) continue;
            driveway_openings.push_back({station, half_width, lateral < 0.0 ? -1.0 : 1.0});
            if(pedestrian_ramps)pedestrian_ramps->push_back({station-half_width-driveway_transition,
                station+half_width+driveway_transition,lateral<0.?-1.:1.});
        }
    }
    const auto driveway_height = [&](double station, double side) {
        const double normal_height = road_sidewalk_render_height(runtime.total_width);
        double height = normal_height;
        for (const auto& opening : driveway_openings) {
            if (opening.side*side <= 0.0) continue;
            const double blend = std::clamp((std::abs(station-opening.station)-opening.half_width)/
                driveway_transition, 0.0, 1.0);
            height = std::min(height, road_driveway_sidewalk_height +
                blend*(normal_height-road_driveway_sidewalk_height));
        }
        return height;
    };
    // The pixel shader projects a performance-friendly pool onto the road for
    // every rendered lamp. Pack the exact furniture interval and segment
    // parity so those pools stay under the poles after junction cutbacks.
    std::uint32_t road_lighting_metadata = 0U;
    if (lod == CorridorRenderLod::Near) {
        const bool metre_scale = runtime.total_width >= 3.0;
        const double furniture_buffer = metre_scale ? 1.0 : 0.12;
        double lighting_start = distances.front();
        double lighting_end = distances.back();
        if (cutbacks != nullptr && cutbacks->from)
            lighting_start += std::max(furniture_buffer, cutbacks->from->marking_clearance);
        if (cutbacks != nullptr && cutbacks->to)
            lighting_end -= std::max(furniture_buffer, cutbacks->to->marking_clearance);
        if (lighting_end > lighting_start) {
            const auto encode_half_metres = [](double distance) {
                return static_cast<std::uint32_t>(std::clamp(
                    std::llround(distance * 2.0), 0LL, 0x7fffLL));
            };
            road_lighting_metadata = 0x80000000U |
                ((static_cast<std::uint32_t>(segment.id) & 1U) << 30U) |
                (encode_half_metres(lighting_end) << 15U) |
                encode_half_metres(lighting_start);
        }
    }
    timer.stage(RoadMeshBuildStage::SurfaceMesh);
    mesh.vertices.reserve(points.size() * render_section.bands.size() * 2U + 34U);
    mesh.indices.reserve((points.size() - 1U) * render_section.bands.size() * 6U);
    const auto profile_code = runtime.visual_style.legacy_profile_code;
    const auto appearance = runtime.visual_style.road_appearance;
    const auto appearance_flags = road_appearance_flags(appearance);
    for (const auto& band : render_section.bands) {
        // A raised median must stop before a pedestrian crossing just like
        // longitudinal paint. Otherwise the concrete island occupies the
        // zebra path and its uncapped end looks transparent from the side.
        const bool crossing_cleared = cutbacks != nullptr &&
            (band.role == CorridorRenderBandRole::LaneMarking ||
                (band.role == CorridorRenderBandRole::Element &&
                    band.element_type == corridor::CorridorElementType::Median));
        auto band_points = crossing_cleared ? unclipped_points : points;
        auto band_elevations = crossing_cleared ? unclipped_elevations : elevations;
        auto band_distances = crossing_cleared ? unclipped_distances : distances;
        if (crossing_cleared) {
            const auto from_clearance = cutbacks->from ?
                cutbacks->from->distance + cutbacks->from->marking_clearance : 0.0;
            const auto to_clearance = cutbacks->to ?
                cutbacks->to->distance + cutbacks->to->marking_clearance : 0.0;
            if (!clip_segment_centerline(band_points, band_elevations, band_distances,
                from_clearance, to_clearance)) continue;
        }
        const bool driveway_sidewalk = band.role == CorridorRenderBandRole::Element &&
            band.element_type == corridor::CorridorElementType::Sidewalk;
        std::vector<transport::RoadGeometryPoint> driveway_tangents;
        if (driveway_sidewalk && !driveway_openings.empty()) {
            // Split the existing ribbon at the ramp boundaries. Moving the
            // original surface avoids an overlapping slab and an intact curb
            // concealed underneath a driveway decal.
            std::vector<double> stations = band_distances;
            const auto side = (band.minimum_offset+band.maximum_offset)*.5;
            for (const auto& opening : driveway_openings) {
                if (opening.side*side <= 0.0) continue;
                for (const double offset : {-opening.half_width-driveway_transition,
                        -opening.half_width, opening.half_width,
                        opening.half_width+driveway_transition})
                    stations.push_back(opening.station+offset);
            }
            std::sort(stations.begin(), stations.end());
            stations.erase(std::unique(stations.begin(), stations.end(), [](double a, double b) {
                return std::abs(a-b) < 1e-7;
            }), stations.end());
            std::vector<transport::RoadGeometryPoint> split_points;
            std::vector<double> split_elevations;
            const auto original_tangent = [&](std::size_t i) {
                const auto& a = band_points[i == 0 ? 0 : i-1];
                const auto& b = band_points[std::min(i+1, band_points.size()-1)];
                const auto length = std::hypot(b.x-a.x, b.y-a.y);
                return length <= epsilon ? transport::RoadGeometryPoint{1.0, 0.0} :
                    transport::RoadGeometryPoint{(b.x-a.x)/length, (b.y-a.y)/length};
            };
            for (const auto station : stations) {
                transport::RoadGeometryPoint point{}, tangent{};
                double elevation = 0.0;
                if (sample_render_path(band_points, band_elevations, band_distances,
                    station, point, tangent, elevation)) {
                    split_points.push_back(point); split_elevations.push_back(elevation);
                    const auto found = std::lower_bound(band_distances.begin(), band_distances.end(), station);
                    const auto right = std::clamp<std::size_t>(found-band_distances.begin(),
                        1U, band_distances.size()-1);
                    const auto left = right-1;
                    const double ratio = std::clamp((station-band_distances[left]) /
                        std::max(epsilon, band_distances[right]-band_distances[left]), 0.0, 1.0);
                    const auto a = original_tangent(left), b = original_tangent(right);
                    // Interpolate the existing ribbon edges exactly. Computing
                    // new averaged tangents after splitting bends would move
                    // the sidewalk away from its unchanged carriageway edge.
                    driveway_tangents.push_back({a.x+(b.x-a.x)*ratio, a.y+(b.y-a.y)*ratio});
                }
            }
            if (split_points.size() == stations.size()) {
                band_points = std::move(split_points);
                band_elevations = std::move(split_elevations);
                band_distances = std::move(stations);
            } else driveway_tangents.clear();
        }
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        auto flags = corridor_band_flags(band) | appearance_flags;
        if (band.role == CorridorRenderBandRole::Element &&
            band.element_type == corridor::CorridorElementType::Sidewalk) {
            flags &= ~(road_render_surface_mask << road_render_surface_shift);
            flags |= road_walk_surface_flags(runtime, segment.id, band.surface);
        }
        // The vehicle ribbon's tint is otherwise unused. Carry lane-local
        // coordinates in it without growing the shared city vertex format.
        const auto lane = band.role == CorridorRenderBandRole::Element &&
            band.element_type == corridor::CorridorElementType::VehicleLane &&
            lod != CorridorRenderLod::Far ?
            std::find_if(runtime.bands.begin(), runtime.bands.end(), [&](const auto& authored) {
                return authored.type == corridor::CorridorElementType::VehicleLane &&
                    std::abs(authored.minimum_offset - band.minimum_offset) < epsilon &&
                    std::abs(authored.maximum_offset - band.maximum_offset) < epsilon;
            }) : runtime.bands.end();
        if(band.element_type==corridor::CorridorElementType::Shoulder &&
            band.role==CorridorRenderBandRole::Element &&
            std::any_of(runtime.bands.begin(),runtime.bands.end(),[&](const auto& authored) {
                return authored.type==corridor::CorridorElementType::Shoulder &&
                    std::abs(authored.minimum_offset-band.minimum_offset)<epsilon &&
                    std::abs(authored.maximum_offset-band.maximum_offset)<epsilon &&
                    (authored.allowed_modes&corridor::mode_mask(corridor::CorridorMode::Pedestrian));
            })) flags=(flags&~(0xffU<<road_render_element_shift))|
                (road_render_pedestrian_shoulder_element<<road_render_element_shift);
        const auto append = [&](std::size_t point_index, double offset) {
            const auto& previous = band_points[point_index == 0U ? 0U : point_index - 1U];
            const auto& next = band_points[
                point_index + 1U < band_points.size() ? point_index + 1U : point_index];
            double tx = next.x - previous.x;
            double ty = next.y - previous.y;
            const double tangent_length = std::hypot(tx, ty);
            if (tangent_length <= epsilon) { tx = 1.0; ty = 0.0; }
            else { tx /= tangent_length; ty /= tangent_length; }
            if (!driveway_tangents.empty()) {
                tx = driveway_tangents[point_index].x;
                ty = driveway_tangents[point_index].y;
            }
            const double x = band_points[point_index].x - ty * offset;
            const double z = band_points[point_index].y + tx * offset;
            const double y = road_edge_height(terrain_heightfield, segment, x, z,
                band_elevations[point_index],
                driveway_sidewalk ? road_surface_render_offset +
                    driveway_height(band_distances[point_index], offset) :
                    band_render_offset(band, runtime.total_width));
            RoadRenderVertex vertex{{static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)},
                {color.r, color.g, color.b, color.a}};
            vertex.road_coordinates[0] = static_cast<float>(
                ((offset + runtime.left_extent) / runtime.total_width) * 2.0 - 1.0);
            const auto marking_scale = band.role == CorridorRenderBandRole::LaneMarking &&
                !presentation.metre_scale ? 10.0 : 1.0;
            vertex.road_coordinates[1] = static_cast<float>(band_distances[point_index] * marking_scale);
            vertex.road_profile = profile_code;
            vertex.road_flags = flags;
            if (lane != runtime.bands.end()) {
                const double width = band.maximum_offset - band.minimum_offset;
                vertex.color[0] = static_cast<float>(offset - band.minimum_offset - width * .5);
                vertex.color[1] = static_cast<float>(width);
                vertex.color[2] = static_cast<float>(lane->direction);
            }
            mesh.vertices.push_back(vertex);
            const auto structure = structural_profile.complete ?
                structure_at(structural_profile, band_distances[point_index]) :
                    transport::RoadStructuralType::Surface;
            mesh.structural_values.push_back(structural_value(structure));
            if (band.role == CorridorRenderBandRole::Element &&
                structure == transport::RoadStructuralType::Bridge) ++mesh.bridge_deck_vertices;
        };
        for (std::size_t point_index = 0U; point_index < band_points.size(); ++point_index) {
            append(point_index, band.minimum_offset);
            append(point_index, band.maximum_offset);
        }
        for (std::uint32_t point_index = 0U;
            point_index + 1U < static_cast<std::uint32_t>(band_points.size()); ++point_index) {
            const auto row = base + point_index * 2U;
            mesh.indices.insert(mesh.indices.end(), {row, row + 2U, row + 1U, row + 1U, row + 2U, row + 3U});
        }

        if (band.role == CorridorRenderBandRole::Element &&
            band.element_type == corridor::CorridorElementType::Median) {
            const auto face_flags = static_cast<std::uint32_t>(RoadRenderCorridorBand |
                RoadRenderCurbFace) |
                (static_cast<std::uint32_t>(corridor::CorridorElementType::Median) <<
                    road_render_element_shift) |
                (static_cast<std::uint32_t>(corridor::CorridorSurface::Concrete) <<
                    road_render_surface_shift);
            const auto append_face_vertex = [&](std::size_t point_index, double offset, bool upper) {
                const auto& previous = band_points[point_index == 0U ? 0U : point_index - 1U];
                const auto& next = band_points[
                    point_index + 1U < band_points.size() ? point_index + 1U : point_index];
                double tx = next.x - previous.x;
                double ty = next.y - previous.y;
                const auto tangent_length = std::hypot(tx, ty);
                if (tangent_length <= epsilon) { tx = 1.0; ty = 0.0; }
                else { tx /= tangent_length; ty /= tangent_length; }
                const auto x = band_points[point_index].x - ty * offset;
                const auto z = band_points[point_index].y + tx * offset;
                const auto render_offset = upper ? band_render_offset(band, runtime.total_width) :
                    road_surface_render_offset + 0.004;
                const auto y = road_edge_height(terrain_heightfield, segment, x, z,
                    band_elevations[point_index], render_offset);
                RoadRenderVertex vertex{{static_cast<float>(x), static_cast<float>(y),
                    static_cast<float>(z)}, {0.34F, 0.35F, 0.34F, 1.0F}};
                vertex.road_profile = profile_code;
                vertex.road_flags = face_flags;
                mesh.vertices.push_back(vertex);
                mesh.structural_values.push_back(0U);
            };
            for (const auto side_offset : {band.minimum_offset, band.maximum_offset}) {
                const auto face_base = static_cast<std::uint32_t>(mesh.vertices.size());
                for (std::size_t point_index = 0U; point_index < band_points.size(); ++point_index) {
                    append_face_vertex(point_index, side_offset, false);
                    append_face_vertex(point_index, side_offset, true);
                }
                for (std::uint32_t point_index = 0U;
                    point_index + 1U < static_cast<std::uint32_t>(band_points.size()); ++point_index) {
                    const auto row = face_base + point_index * 2U;
                    mesh.indices.insert(mesh.indices.end(), {
                        row, row + 1U, row + 2U, row + 1U, row + 3U, row + 2U});
                }
            }
            // Cap both longitudinal ends so the crossing-facing edge is solid.
            for (const auto point_index : {std::size_t{0U}, band_points.size() - 1U}) {
                const auto cap_base = static_cast<std::uint32_t>(mesh.vertices.size());
                append_face_vertex(point_index, band.minimum_offset, false);
                append_face_vertex(point_index, band.minimum_offset, true);
                append_face_vertex(point_index, band.maximum_offset, false);
                append_face_vertex(point_index, band.maximum_offset, true);
                mesh.indices.insert(mesh.indices.end(), {cap_base, cap_base + 1U, cap_base + 2U,
                    cap_base + 1U, cap_base + 3U, cap_base + 2U});
            }
        }

        // Metre-scale sidewalks need an actual vertical curb face.  The old
        // 1.2 cm offset only prevented z-fighting and made poles and pavement
        // read as if they floated on one plane.  Keep compact legacy roads on
        // that contract, but give authored metre corridors a 14 cm curb.
        if (presentation.metre_scale && band.role == CorridorRenderBandRole::Element &&
            band.element_type == corridor::CorridorElementType::Sidewalk) {
            std::vector<double> curb_offsets;
            if (std::abs(band.minimum_offset + runtime.left_extent) <= epsilon &&
                band.maximum_offset < runtime.right_extent - epsilon) {
                curb_offsets.push_back(band.maximum_offset);
            }
            if (std::abs(band.maximum_offset - runtime.right_extent) <= epsilon &&
                band.minimum_offset > -runtime.left_extent + epsilon) {
                curb_offsets.push_back(band.minimum_offset);
            }
            for (const auto curb_offset : curb_offsets) {
                const auto curb_base = static_cast<std::uint32_t>(mesh.vertices.size());
                const auto curb_flags = static_cast<std::uint32_t>(RoadRenderCorridorBand |
                    RoadRenderCurbFace) |
                    (static_cast<std::uint32_t>(corridor::CorridorElementType::Sidewalk) <<
                        road_render_element_shift) |
                    (static_cast<std::uint32_t>(corridor::CorridorSurface::Concrete) <<
                        road_render_surface_shift);
                for (std::size_t point_index = 0U; point_index < band_points.size(); ++point_index) {
                    const auto& previous = band_points[point_index == 0U ? 0U : point_index - 1U];
                    const auto& next = band_points[
                        point_index + 1U < band_points.size() ? point_index + 1U : point_index];
                    double tx = next.x - previous.x;
                    double ty = next.y - previous.y;
                    const auto tangent_length = std::hypot(tx, ty);
                    if (tangent_length <= epsilon) { tx = 1.0; ty = 0.0; }
                    else { tx /= tangent_length; ty /= tangent_length; }
                    if (!driveway_tangents.empty()) {
                        tx = driveway_tangents[point_index].x;
                        ty = driveway_tangents[point_index].y;
                    }
                    const auto x = band_points[point_index].x - ty * curb_offset;
                    const auto z = band_points[point_index].y + tx * curb_offset;
                    const auto lower = road_edge_height(terrain_heightfield, segment, x, z,
                        band_elevations[point_index], road_surface_render_offset + 0.004);
                    const auto upper = road_edge_height(terrain_heightfield, segment, x, z,
                        band_elevations[point_index], road_surface_render_offset +
                            driveway_height(band_distances[point_index], curb_offset));
                    for (const auto y : {lower, upper}) {
                        RoadRenderVertex vertex{{static_cast<float>(x), static_cast<float>(y),
                            static_cast<float>(z)}, {0.34F, 0.35F, 0.34F, 1.0F}};
                        vertex.road_coordinates[0] = y == upper ? 1.0F : 0.0F;
                        vertex.road_profile = profile_code;
                        vertex.road_flags = curb_flags;
                        mesh.vertices.push_back(vertex);
                        mesh.structural_values.push_back(0U);
                    }
                }
                for (std::uint32_t point_index = 0U;
                    point_index + 1U < static_cast<std::uint32_t>(band_points.size()); ++point_index) {
                    const auto row = curb_base + point_index * 2U;
                    mesh.indices.insert(mesh.indices.end(), {
                        row, row + 1U, row + 2U, row + 1U, row + 3U, row + 2U});
                }
            }
        }
    }

    // Degree-one nodes receive a rounded carriageway and an annular sidewalk,
    // not an elevated concrete fan covering the asphalt. Keep the silhouette
    // identical across LODs to avoid angular tips popping while zooming.
    const auto append_surface_cap = [&](transport::RoadGeometryPoint center,
        transport::RoadGeometryPoint outward, double logical_elevation,
        double left_radius, double right_radius, double render_offset,
        corridor::CorridorElementType element_type, corridor::CorridorSurface surface,
        double inner_left = 0.0, double inner_right = 0.0) {
        const auto tangent_length = std::hypot(outward.x, outward.y);
        if (tangent_length <= epsilon || left_radius <= epsilon || right_radius <= epsilon) return;
        outward.x /= tangent_length;
        outward.y /= tangent_length;
        const transport::RoadGeometryPoint normal{-outward.y, outward.x};
        const auto sections = 24U;
        const auto surface_flags = element_type == corridor::CorridorElementType::Sidewalk ?
            road_walk_surface_flags(runtime, segment.id, surface) :
            static_cast<std::uint32_t>(surface) << road_render_surface_shift;
        const auto flags = static_cast<std::uint32_t>(RoadRenderCorridorBand) |
            (static_cast<std::uint32_t>(element_type) << road_render_element_shift) |
            surface_flags | appearance_flags;
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        const auto add_vertex = [&](double x, double z, double lateral) {
            const auto y = road_edge_height(terrain_heightfield, segment, x, z,
                logical_elevation, render_offset);
            RoadRenderVertex vertex{{static_cast<float>(x), static_cast<float>(y),
                static_cast<float>(z)}, {color.r, color.g, color.b, color.a}};
            vertex.road_coordinates[0] = static_cast<float>(std::clamp(
                lateral / std::max(left_radius, right_radius), -1.0, 1.0));
            vertex.road_coordinates[1] = 0.0F;
            vertex.road_profile = profile_code;
            vertex.road_flags = flags;
            mesh.vertices.push_back(vertex);
            mesh.structural_values.push_back(0U);
        };
        const bool ring = inner_left > epsilon && inner_right > epsilon;
        if (!ring) add_vertex(center.x, center.y, 0.0);
        for (std::uint32_t section = 0U; section <= sections; ++section) {
            const auto theta = -std::numbers::pi * 0.5 + std::numbers::pi *
                static_cast<double>(section) / static_cast<double>(sections);
            const auto sine = std::sin(theta);
            const auto lateral = sine < 0.0 ? sine * left_radius : sine * right_radius;
            const auto forward_radius = std::clamp(
                (left_radius + right_radius) * 0.45, 0.32, 6.0);
            add_vertex(center.x + outward.x * std::cos(theta) * forward_radius + normal.x * lateral,
                center.y + outward.y * std::cos(theta) * forward_radius + normal.y * lateral,
                lateral);
            if (ring) {
                const auto inner_lateral = sine < 0.0 ? sine * inner_left : sine * inner_right;
                const auto inner_forward = std::clamp((inner_left + inner_right) * 0.45, 0.32, 6.0);
                add_vertex(center.x + outward.x * std::cos(theta) * inner_forward + normal.x * inner_lateral,
                    center.y + outward.y * std::cos(theta) * inner_forward + normal.y * inner_lateral,
                    inner_lateral);
            }
        }
        for (std::uint32_t section = 0U; section < sections; ++section) {
            if (ring) {
                const auto row = base + section * 2U;
                mesh.indices.insert(mesh.indices.end(), {row, row+1U, row+2U, row+1U, row+3U, row+2U});
            } else {
                mesh.indices.insert(mesh.indices.end(), {base, base + section + 1U,
                    base + section + 2U});
            }
        }
        if (ring) {
            const auto wall = static_cast<std::uint32_t>(mesh.vertices.size());
            for (std::uint32_t section = 0; section <= sections; ++section) {
                auto top = mesh.vertices[base + section*2U + 1U];
                top.road_flags |= RoadRenderCurbFace;
                auto bottom = top;
                bottom.position[1] -= static_cast<float>(render_offset - road_surface_render_offset - 0.004);
                bottom.road_coordinates[0] = 0.0F;
                top.road_coordinates[0] = 1.0F;
                mesh.vertices.push_back(bottom); mesh.vertices.push_back(top);
                mesh.structural_values.insert(mesh.structural_values.end(), {0U, 0U});
            }
            for (std::uint32_t section = 0; section < sections; ++section) {
                const auto row = wall + section*2U;
                mesh.indices.insert(mesh.indices.end(), {row, row+1U, row+2U, row+1U, row+3U, row+2U});
            }
        }
    };
    const auto append_structural_cap = [&](transport::RoadGeometryPoint center,
        transport::RoadGeometryPoint outward, double deck_elevation,
        double left_radius, double right_radius, double deck_depth) {
        const auto tangent_length = std::hypot(outward.x, outward.y);
        if (tangent_length <= epsilon || deck_depth <= epsilon) return;
        outward.x /= tangent_length;
        outward.y /= tangent_length;
        const transport::RoadGeometryPoint normal{-outward.y, outward.x};
        const auto sections = 24U;
        const auto structural = structural_value(transport::RoadStructuralType::Bridge);
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        const auto bottom = deck_elevation - deck_depth;
        mesh.vertices.push_back({{static_cast<float>(center.x), static_cast<float>(bottom),
            static_cast<float>(center.y)}, {}});
        mesh.structural_values.push_back(structural);
        for (std::uint32_t section = 0U; section <= sections; ++section) {
            const auto theta = -std::numbers::pi * 0.5 + std::numbers::pi *
                static_cast<double>(section) / static_cast<double>(sections);
            const auto sine = std::sin(theta);
            const auto lateral = sine < 0.0 ? sine * left_radius : sine * right_radius;
            const auto forward_radius = std::clamp(
                (left_radius + right_radius) * 0.45, 0.32, 6.0);
            const auto x = center.x + outward.x * std::cos(theta) * forward_radius + normal.x * lateral;
            const auto z = center.y + outward.y * std::cos(theta) * forward_radius + normal.y * lateral;
            mesh.vertices.push_back({{static_cast<float>(x), static_cast<float>(bottom),
                static_cast<float>(z)}, {}});
            mesh.structural_values.push_back(structural);
        }
        for (std::uint32_t section = 0U; section < sections; ++section) {
            mesh.indices.insert(mesh.indices.end(), {base, base + section + 2U,
                base + section + 1U});
        }
        const auto wall_base = static_cast<std::uint32_t>(mesh.vertices.size());
        for (std::uint32_t section = 0U; section <= sections; ++section) {
            const auto theta = -std::numbers::pi * 0.5 + std::numbers::pi *
                static_cast<double>(section) / static_cast<double>(sections);
            const auto sine = std::sin(theta);
            const auto lateral = sine < 0.0 ? sine * left_radius : sine * right_radius;
            const auto forward_radius = std::clamp(
                (left_radius + right_radius) * 0.45, 0.32, 6.0);
            const auto x = center.x + outward.x * std::cos(theta) * forward_radius + normal.x * lateral;
            const auto z = center.y + outward.y * std::cos(theta) * forward_radius + normal.y * lateral;
            for (const auto y : {bottom, deck_elevation}) {
                mesh.vertices.push_back({{static_cast<float>(x), static_cast<float>(y),
                    static_cast<float>(z)}, {}});
                mesh.structural_values.push_back(structural);
            }
        }
        for (std::uint32_t section = 0U; section < sections; ++section) {
            const auto row = wall_base + section * 2U;
            mesh.indices.insert(mesh.indices.end(), {row, row + 1U, row + 2U,
                row + 1U, row + 3U, row + 2U});
        }
    };
    double vehicle_left = 0.0;
    double vehicle_right = 0.0;
    for (const auto& band : runtime.bands) {
        if (band.type != corridor::CorridorElementType::VehicleLane) continue;
        vehicle_left = std::max(vehicle_left, std::max(0.0, -band.minimum_offset));
        vehicle_right = std::max(vehicle_right, std::max(0.0, band.maximum_offset));
    }
    const auto add_end_cap = [&](bool at_from) {
        const auto node_id = at_from ? segment.from_node : segment.to_node;
        if (source.node_degree(node_id) != 1U || unclipped_points.size() < 2U) return;
        const auto point_index = at_from ? 0U : unclipped_points.size() - 1U;
        const auto adjacent_index = at_from ? 1U : unclipped_points.size() - 2U;
        const auto center = unclipped_points[point_index];
        const transport::RoadGeometryPoint outward{
            center.x - unclipped_points[adjacent_index].x,
            center.y - unclipped_points[adjacent_index].y};
        const auto elevation = unclipped_elevations[point_index];
        // The outward tangent reverses at the from-end, so its local left and
        // right radii must reverse as well to preserve asymmetric corridors.
        const auto cap_left = at_from ? runtime.right_extent : runtime.left_extent;
        const auto cap_right = at_from ? runtime.left_extent : runtime.right_extent;
        const auto cap_vehicle_left = at_from ? vehicle_right : vehicle_left;
        const auto cap_vehicle_right = at_from ? vehicle_left : vehicle_right;
        const auto cap_sidewalk = std::find_if(runtime.bands.begin(), runtime.bands.end(),
            [](const auto& band) { return band.type == corridor::CorridorElementType::Sidewalk; });
        if (runtime.left_extent > vehicle_left + epsilon ||
            runtime.right_extent > vehicle_right + epsilon) {
            append_surface_cap(center, outward, elevation, cap_left,
                cap_right, road_surface_render_offset +
                    road_sidewalk_render_height(runtime.total_width),
                corridor::CorridorElementType::Sidewalk, cap_sidewalk != runtime.bands.end() ?
                    cap_sidewalk->surface : corridor::CorridorSurface::Concrete,
                cap_vehicle_left, cap_vehicle_right);
        }
        append_surface_cap(center, outward, elevation,
            cap_vehicle_left > epsilon ? cap_vehicle_left : cap_left,
            cap_vehicle_right > epsilon ? cap_vehicle_right : cap_right,
            road_surface_render_offset, corridor::CorridorElementType::VehicleLane,
            corridor::CorridorSurface::Asphalt);
        const auto end_distance = at_from ? unclipped_distances.front() : unclipped_distances.back();
        if (structural_profile.complete && structure_at(structural_profile, end_distance) ==
            transport::RoadStructuralType::Bridge) {
            const auto deck_depth = std::clamp(runtime.total_width * 0.028, 0.14, 0.48);
            append_structural_cap(center, outward, elevation, cap_left,
                cap_right, deck_depth);
        }
    };
    add_end_cap(true);
    add_end_cap(false);

    // Clip walking surfaces before locating support footprints; checking an
    // uncut sidewalk and clipping it away afterward leaves floating hardware.
    if (cutbacks != nullptr) {
        if (cutbacks->from)
            clip_road_pedestrian_surfaces(mesh, cutbacks->from->carriageway_exclusions);
        if (cutbacks->to)
            clip_road_pedestrian_surfaces(mesh, cutbacks->to->carriageway_exclusions);
    }
    timer.stage(RoadMeshBuildStage::FurnitureMesh);
    // Presentation furniture is derived from the Corridor and remains
    // render-only.  It therefore follows custom widths without becoming Save
    // state or affecting traffic.  Furniture is held back by the same
    // approach clearance as paint so crossings and junction mouths stay open.
    if (lod != CorridorRenderLod::Far && detail_tuning.road_density > 0.F) {
        const bool metre_scale = runtime.total_width >= 3.0;
        const double scale = metre_scale ? 1.0 : 0.10;
        const double furniture_buffer = metre_scale ? 1.0 : 0.12;
        double furniture_start = distances.front();
        double furniture_end = distances.back();
        if (cutbacks != nullptr && cutbacks->from) {
            furniture_start += std::max(furniture_buffer, cutbacks->from->marking_clearance);
        }
        if (cutbacks != nullptr && cutbacks->to) {
            furniture_end -= std::max(furniture_buffer, cutbacks->to->marking_clearance);
        }

        double vehicle_minimum = std::numeric_limits<double>::max();
        double vehicle_maximum = std::numeric_limits<double>::lowest();
        double minimum_sidewalk_width = 0.0;
        double maximum_sidewalk_width = 0.0;
        std::optional<double> median_center;
        for (const auto& band : runtime.bands) {
            if (band.type == corridor::CorridorElementType::VehicleLane) {
                vehicle_minimum = std::min(vehicle_minimum, band.minimum_offset);
                vehicle_maximum = std::max(vehicle_maximum, band.maximum_offset);
            } else if (band.type == corridor::CorridorElementType::Sidewalk) {
                if (std::abs(band.minimum_offset + runtime.left_extent) <= epsilon) {
                    minimum_sidewalk_width = band.maximum_offset - band.minimum_offset;
                }
                if (std::abs(band.maximum_offset - runtime.right_extent) <= epsilon) {
                    maximum_sidewalk_width = band.maximum_offset - band.minimum_offset;
                }
            } else if (band.type == corridor::CorridorElementType::Median && !median_center) {
                median_center = (band.minimum_offset + band.maximum_offset) * 0.5;
            }
        }
        if (!median_center && presentation.lane_count >= 6U) {
            for (std::size_t index = 1U; index < runtime.bands.size(); ++index) {
                const auto& left = runtime.bands[index - 1U];
                const auto& right = runtime.bands[index];
                if (left.type != corridor::CorridorElementType::VehicleLane ||
                    right.type != corridor::CorridorElementType::VehicleLane) continue;
                const bool opposing =
                    (left.direction == corridor::CorridorDirection::Backward &&
                        right.direction == corridor::CorridorDirection::Forward) ||
                    (left.direction == corridor::CorridorDirection::Forward &&
                        right.direction == corridor::CorridorDirection::Backward);
                if (opposing) {
                    median_center = (left.maximum_offset + right.minimum_offset) * 0.5;
                    break;
                }
            }
        }

        // Flush covered U-drains, inside the carriageway/curb boundary. The
        // cover and periodic grating are shader detail on a terrain-following
        // ribbon, not thousands of tiny boxes. Keep crossings and structures
        // clear; this is urban drainage, separate from cut/fill ditch geometry.
        if (metre_scale && presentation.road_class <= RoadPresentationClass::Collector &&
            vehicle_maximum - vehicle_minimum >= 3.0 && furniture_end > furniture_start) {
            const double step = std::max(1.0, (furniture_end - furniture_start) / 1024.0);
            for (double start = furniture_start; start < furniture_end - epsilon; start += step) {
                const double end = std::min(furniture_end, start + step);
                if (structural_profile.complete &&
                    (structure_at(structural_profile, start) != transport::RoadStructuralType::Surface ||
                     structure_at(structural_profile, (start + end) * .5) != transport::RoadStructuralType::Surface ||
                     structure_at(structural_profile, end) != transport::RoadStructuralType::Surface)) continue;
                transport::RoadGeometryPoint a{}, b{}, ta{}, tb{};
                double ya = 0.0, yb = 0.0;
                if (!sample_render_path(points, elevations, distances, start, a, ta, ya) ||
                    !sample_render_path(points, elevations, distances, end, b, tb, yb)) continue;
                for (const bool left : {true, false}) {
                    const double outer = left ? vehicle_minimum + .015 : vehicle_maximum - .295;
                    const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
                    for (unsigned endpoint = 0; endpoint < 2; ++endpoint) {
                        const auto point = endpoint == 0 ? a : b;
                        const auto tangent = endpoint == 0 ? ta : tb;
                        for (unsigned edge = 0; edge < 2; ++edge) {
                            const double offset = outer + edge * .28;
                            const double x = point.x - tangent.y * offset;
                            const double z = point.y + tangent.x * offset;
                            const double y = road_edge_height(terrain_heightfield, segment, x, z,
                                endpoint == 0 ? ya : yb,
                                road_surface_render_offset + road_covered_gutter_render_offset);
                            RoadRenderVertex vertex{{static_cast<float>(x), static_cast<float>(y),
                                static_cast<float>(z)}, {.43F, .44F, .42F, 1.0F}};
                            // Zero is always the curb side, on either side of the road.
                            vertex.road_coordinates[0] = static_cast<float>(left ? edge : 1U - edge);
                            vertex.road_coordinates[1] = static_cast<float>(endpoint == 0 ? start : end);
                            vertex.road_profile = profile_code;
                            vertex.road_flags = RoadRenderCorridorBand |
                                (road_render_covered_gutter_element << road_render_element_shift);
                            mesh.vertices.push_back(vertex);
                            mesh.structural_values.push_back(0U);
                        }
                    }
                    mesh.indices.insert(mesh.indices.end(), {first, first + 2U, first + 1U,
                        first + 1U, first + 2U, first + 3U});
                    ++mesh.covered_gutter_sections;
                }
            }
        }

        const auto furniture_base = [&](transport::RoadGeometryPoint point,
            transport::RoadGeometryPoint tangent, double lateral, double elevation,
            double additional_offset = 0.0) {
            const auto x = point.x - tangent.y * lateral;
            const auto z = point.y + tangent.x * lateral;
            return road_edge_height(terrain_heightfield, segment, x, z, elevation,
                road_surface_render_offset + additional_offset);
        };
        const auto paint_furniture = [&](std::size_t first, float r, float g, float b) {
            for(auto index=first;index<mesh.vertices.size();++index) {
                auto& vertex=mesh.vertices[index];
                vertex.color[0]=r;vertex.color[1]=g;vertex.color[2]=b;vertex.color[3]=1.0F;
                vertex.road_profile=profile_code;
                vertex.road_flags=RoadRenderCorridorBand|RoadRenderRoadsideProp|
                    (road_render_colored_furniture_element<<road_render_element_shift);
            }
        };

        // Flush street maintenance: restrained, physical-scale details rather
        // than repeated lane paint. Each vertex follows the actual curved road
        // and cross-slope; junction clearances and bridges/tunnels stay clear.
        if (lod == CorridorRenderLod::Near && metre_scale && city_detail_tuning().road_density > 0.F &&
            presentation.road_class <= RoadPresentationClass::Collector &&
            vehicle_maximum - vehicle_minimum >= 3.0) {
            // Follow the rendered asphalt triangles, not a second independent
            // terrain sample: interpolation between road vertices can differ
            // enough to bury a flush lid on cross-slopes. No road vertices are
            // corrected here; only the maintenance overlay consumes its plane.
            struct CoverSupport {
                std::array<std::uint32_t,3> indices;
                double min_x,max_x,min_z,max_z;
            };
            std::vector<CoverSupport> cover_support;
            for (std::size_t i=0;i<mesh.indices.size();i+=3) {
                const auto& a=mesh.vertices[mesh.indices[i]];
                if ((a.road_flags&RoadRenderCorridorBand)==0U ||
                    ((a.road_flags>>road_render_element_shift)&255U)!=0U ||
                    (a.road_flags&(RoadRenderLaneMarking|RoadRenderElementBoundary))!=0U) continue;
                const auto& b=mesh.vertices[mesh.indices[i+1]];
                const auto& c=mesh.vertices[mesh.indices[i+2]];
                cover_support.push_back({{mesh.indices[i],mesh.indices[i+1],mesh.indices[i+2]},
                    std::min({a.position[0],b.position[0],c.position[0]}),
                    std::max({a.position[0],b.position[0],c.position[0]}),
                    std::min({a.position[2],b.position[2],c.position[2]}),
                    std::max({a.position[2],b.position[2],c.position[2]})});
            }
            const auto support_height = [&](double x,double z,double fallback) {
                for (const auto& face:cover_support) {
                    if(x<face.min_x-1.e-5 || x>face.max_x+1.e-5 ||
                       z<face.min_z-1.e-5 || z>face.max_z+1.e-5) continue;
                    const auto& a=mesh.vertices[face.indices[0]];
                    const auto& b=mesh.vertices[face.indices[1]];
                    const auto& c=mesh.vertices[face.indices[2]];
                    const double ax=a.position[0],az=a.position[2],bx=b.position[0],bz=b.position[2];
                    const double cx=c.position[0],cz=c.position[2];
                    const double den=(bz-cz)*(ax-cx)+(cx-bx)*(az-cz);
                    if(std::abs(den)<1.e-10)continue;
                    const double u=((bz-cz)*(x-cx)+(cx-bx)*(z-cz))/den;
                    const double v=((cz-az)*(x-cx)+(ax-cx)*(z-cz))/den;
                    if(u>=-1.e-5 && v>=-1.e-5 && u+v<=1.00001)
                        return u*a.position[1]+v*b.position[1]+(1.-u-v)*c.position[1];
                }
                return fallback;
            };
            const double phase = roadside_style_hash(segment.id ^ 0x4d414e484f4c45ULL);
            const double spacing = std::max(32.0 / std::max(.05F, city_detail_tuning().road_density),
                (furniture_end - furniture_start) / 256.0);
            for (double distance = furniture_start + 5.0 + phase * 9.0;
                 distance + 3.0 < furniture_end; distance += spacing) {
                if (structural_profile.complete &&
                    (structure_at(structural_profile, distance - 2.0) != transport::RoadStructuralType::Surface ||
                     structure_at(structural_profile, distance) != transport::RoadStructuralType::Surface ||
                     structure_at(structural_profile, distance + 2.0) != transport::RoadStructuralType::Surface)) continue;
                // Keep the sewer cover and its repair patch near a road edge,
                // with enough room for the patch to remain on the asphalt.
                const double edge_inset = std::min(1.0, (vehicle_maximum - vehicle_minimum) * .25);
                const double lateral = phase < .5 ? vehicle_minimum + edge_inset :
                    vehicle_maximum - edge_inset;
                const auto add = [&](double along, double across, std::uint32_t element) {
                    transport::RoadGeometryPoint p{}, tangent{};
                    double elevation = 0;
                    sample_render_path(points, elevations, distances, distance + along,
                        p, tangent, elevation);
                    const double offset = lateral + across;
                    RoadRenderVertex v{};
                    v.position[0] = static_cast<float>(p.x - tangent.y * offset);
                    v.position[2] = static_cast<float>(p.y + tangent.x * offset);
                    const double base=support_height(v.position[0],v.position[2],
                        furniture_base(p,tangent,offset,elevation));
                    v.position[1] = static_cast<float>(base +
                        (element == road_render_manhole_element ? .011 : .004));
                    v.color[0] = v.color[1] = v.color[2] = .22F; v.color[3] = 1;
                    // Material UVs are local; unused RG tint carries the
                    // parent-road lighting coordinates independently.
                    v.color[0] = static_cast<float>(
                        ((offset + runtime.left_extent) / runtime.total_width) * 2.0 - 1.0);
                    v.color[1] = static_cast<float>(distance + along);
                    v.road_profile = profile_code;
                    v.road_flags = RoadRenderCorridorBand | (element << road_render_element_shift);
                    v.road_coordinates[0] = static_cast<float>(across);
                    v.road_coordinates[1] = static_cast<float>(along);
                    mesh.vertices.push_back(v); mesh.structural_values.push_back(0);
                };
                // Only a subset has a resurfaced rectangle around the cover.
                if (phase < .42) {
                    const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
                    add(-1.30, -.60, road_render_asphalt_repair_element);
                    add(-1.30, .60, road_render_asphalt_repair_element);
                    add(1.30, -.60, road_render_asphalt_repair_element);
                    add(1.30, .60, road_render_asphalt_repair_element);
                    mesh.indices.insert(mesh.indices.end(), {first, first+1U, first+2U,
                        first+1U, first+3U, first+2U});
                }
                const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
                add(0, 0, road_render_manhole_element);
                constexpr unsigned sides = 16U;
                for (unsigned i = 0; i < sides; ++i) {
                    const double angle = i * 2.0 * std::numbers::pi / sides;
                    add(std::cos(angle) * .32, std::sin(angle) * .32,
                        road_render_manhole_element);
                }
                for (unsigned i = 0; i < sides; ++i)
                    mesh.indices.insert(mesh.indices.end(), {first,
                        first + 1U + (i + 1U) % sides, first + 1U + i});
                // Water-service and underground fire-hydrant inspection lids
                // sit close to the kerb. Their coloured frames distinguish
                // them from the round sewer cover in a street view.
                const auto cover = [&](double along,double across,double half_length,
                                       double half_width,std::uint32_t element) {
                    const auto frame=static_cast<std::uint32_t>(mesh.vertices.size());
                    for (const double local_along : {-half_length,half_length})
                        for (const double local_across : {-half_width,half_width}) {
                            add(along+local_along,across+local_across,element);
                            // Preserve parent-road lamp coordinates in RG;
                            // local metre UVs anchor the procedural ironwork.
                            auto& v=mesh.vertices.back();
                            v.road_coordinates[0]=static_cast<float>(local_across);
                            v.road_coordinates[1]=static_cast<float>(local_along);
                        }
                    // One opaque surface: no 1mm overlapping inset and no holes.
                    mesh.indices.insert(mesh.indices.end(),{frame,frame+1U,frame+2U,
                        frame+1U,frame+3U,frame+2U});
                };
                cover(1.5,vehicle_minimum+.55-lateral,.16,.12,road_render_water_cover_element);
                if(phase<.34)cover(-1.5,vehicle_maximum-.65-lateral,.25,.19,road_render_fire_cover_element);
            }
        }

        // Roadside objects used to be emitted by unrelated passes. A lamp,
        // utility pole, sign, mirror and cabinet could consequently occupy the
        // same few metres. Keep one longitudinal occupancy list for the whole
        // segment so every later pass participates in the same spacing rule.
        struct FurnitureClaim {
            double distance = 0.0;
            double clearance = 0.0;
        };
        std::vector<FurnitureClaim> furniture_claims;
        // Keep the vehicle opening clear of poles, cabinets and signs. The
        // furniture allocator is longitudinal, so reserve both sides here.
        for (const auto& opening : driveway_openings)
            furniture_claims.push_back({opening.station, opening.half_width+.35});
        const auto claim_furniture = [&](double distance, double clearance) {
            if (!std::isfinite(distance) || distance < furniture_start - epsilon ||
                distance > furniture_end + epsilon) return false;
            for (const auto& claim : furniture_claims) {
                if (std::abs(claim.distance - distance) <
                    claim.clearance + clearance) return false;
            }
            // Node reservations are shared by every incident segment. The
            // local station list cannot see another fork's signal mast.
            if (cutbacks != nullptr) {
                transport::RoadGeometryPoint center{},tangent{};
                double elevation=0.0;
                if (!sample_render_path(points,elevations,distances,distance,
                    center,tangent,elevation)) return false;
                const transport::RoadGeometryPoint normal{-tangent.y,tangent.x};
                for (const auto* endpoint:{cutbacks->from?&*cutbacks->from:nullptr,
                        cutbacks->to?&*cutbacks->to:nullptr}) {
                    if (endpoint==nullptr) continue;
                    for (const auto& reservation:endpoint->furniture_reservations) {
                        const auto dx=reservation.position.x-center.x;
                        const auto dz=reservation.position.y-center.y;
                        const auto across=dx*normal.x+dz*normal.y;
                        if (across >= -runtime.left_extent-reservation.radius &&
                            across <= runtime.right_extent+reservation.radius &&
                            std::abs(dx*tangent.x+dz*tangent.y)<clearance+reservation.radius)
                            return false;
                    }
                }
            }
            furniture_claims.push_back(FurnitureClaim{distance, clearance});
            return true;
        };

        // Safety/wayfinding furniture reserves space before decorative lamps
        // and utilities. Local 40 km/h streets do not need a speed-limit sign
        // on every generated block; collectors and larger roads retain them.
        const bool speed_signs_enabled = road_speed_digit_art_assigned &&
            lod == CorridorRenderLod::Near &&
            presentation.road_class >= RoadPresentationClass::Collector &&
            presentation.maximum_speed_kmh >= 40.0 &&
            furniture_end - furniture_start > scale * 18.0;
        const double start_speed_sign_distance = furniture_start + scale * 6.0;
        const double end_speed_sign_distance = furniture_end - scale * 6.0;
        const bool start_speed_sign_reserved = speed_signs_enabled &&
            claim_furniture(start_speed_sign_distance, scale * 3.0);
        const bool end_speed_sign_reserved = speed_signs_enabled &&
            claim_furniture(end_speed_sign_distance, scale * 3.0);

        const bool curved_mirror_reserved = presentation.metre_scale &&
            presentation.road_class <= RoadPresentationClass::Collector &&
            segment.curve.has_value() &&
            furniture_end - furniture_start > scale * 10.0 &&
            claim_furniture((furniture_start + furniture_end) * 0.5,
                scale * 3.0);

        const bool has_bridge_span = structural_profile.complete &&
            std::any_of(structural_profile.spans.begin(), structural_profile.spans.end(),
                [furniture_start, furniture_end](const auto& span) {
                    return span.type == transport::RoadStructuralType::Bridge &&
                        span.end_distance > furniture_start + epsilon &&
                        span.start_distance < furniture_end - epsilon;
                });
        if (furniture_end - furniture_start > scale * 2.0 &&
            (presentation.road_class >= RoadPresentationClass::Arterial || has_bridge_span ||
                appearance == corridor::RoadAppearance::Station) &&
            vehicle_maximum > vehicle_minimum + epsilon) {
            const bool guardrail = presentation.road_class == RoadPresentationClass::Expressway;
            const bool noise_barrier = has_bridge_span && !guardrail &&
                presentation.road_class >= RoadPresentationClass::Arterial;
            const auto barrier_choice = roadside_style_hash(segment.id ^ 0x42415252494552ULL);
            const auto beam_finish = guardrail ? (barrier_choice < .76 ?
                RoadBarrierFinish::Galvanized : RoadBarrierFinish::IvoryPaint) :
                appearance == corridor::RoadAppearance::Station ? RoadBarrierFinish::BrownPaint :
                barrier_choice < .74 ? RoadBarrierFinish::IvoryPaint : RoadBarrierFinish::Galvanized;
            const double rail_height = scale * (guardrail ? 0.72 : 1.10);
            const double rail_thickness = scale * (guardrail ? 0.11 : (noise_barrier ? 0.08 : 0.065));
            const double section_length = scale * (guardrail ? 12.0 : 10.0);
            const double left_outer = -runtime.left_extent + rail_thickness;
            const double right_outer = runtime.right_extent - rail_thickness;
            std::vector<double> offsets = has_bridge_span || guardrail ?
                std::vector<double>{left_outer, right_outer} :
                std::vector<double>{vehicle_minimum, vehicle_maximum};
            if (median_center && (guardrail || presentation.lane_count >= 6U)) {
                offsets.push_back(*median_center);
            }
            for (std::size_t side = 0; side < offsets.size(); ++side) {
                const double lateral = offsets[side];
                const bool terrain_post = guardrail && metre_scale && side < 2U &&
                    segment.grade == transport::RoadGrade::AtGrade &&
                    segment.elevation_mode == transport::RoadElevationMode::FollowTerrain;
                for (double start = furniture_start; start < furniture_end - epsilon;
                    start += section_length) {
                    const auto end = std::min(furniture_end, start + section_length);
                    transport::RoadGeometryPoint first{}, second{}, first_tangent{}, second_tangent{};
                    double first_elevation = 0.0;
                    double second_elevation = 0.0;
                    if (!sample_render_path(points, elevations, distances, start, first,
                            first_tangent, first_elevation) ||
                        !sample_render_path(points, elevations, distances, end, second,
                            second_tangent, second_elevation)) continue;
                    const auto structure = structural_profile.complete ?
                        structure_at(structural_profile, (start + end) * 0.5) :
                        transport::RoadStructuralType::Surface;
                    if (structure == transport::RoadStructuralType::Tunnel) continue;
                    if (std::any_of(driveway_openings.begin(), driveway_openings.end(),
                        [&](const auto& opening) {
                            return opening.side*lateral > 0.0 &&
                                end > opening.station-opening.half_width-driveway_transition &&
                                start < opening.station+opening.half_width+driveway_transition;
                        })) continue;
                    // Collector/local roads only acquire furniture because of
                    // elevation; keep their barriers confined to actual bridge
                    // spans instead of continuing them across the ground ramp.
                    if (presentation.road_class < RoadPresentationClass::Arterial &&
                        appearance != corridor::RoadAppearance::Station &&
                        structure != transport::RoadStructuralType::Bridge) continue;
                    const transport::RoadGeometryPoint first_position{
                        first.x - first_tangent.y * lateral, first.y + first_tangent.x * lateral};
                    const transport::RoadGeometryPoint second_position{
                        second.x - second_tangent.y * lateral, second.y + second_tangent.x * lateral};
                    const auto dx = second_position.x - first_position.x;
                    const auto dz = second_position.y - first_position.y;
                    const auto length = std::hypot(dx, dz);
                    if (length <= epsilon) continue;
                    const auto first_base = furniture_base(first, first_tangent, lateral, first_elevation);
                    const auto second_base = furniture_base(second, second_tangent, lateral, second_elevation);
                    const auto base_height = (first_base + second_base) * 0.5;
                    const bool concrete_parapet = metre_scale && guardrail &&
                        structure == transport::RoadStructuralType::Bridge;
                    const bool panel = noise_barrier || concrete_parapet;
                    const auto finish = panel ? RoadBarrierFinish::Concrete : beam_finish;
                    const auto special_flag = (guardrail ? RoadRenderGuardrail : RoadRenderPedestrianFence) |
                        appearance_flags | (static_cast<std::uint32_t>(finish) << road_render_surface_shift);
                    if (noise_barrier) {
                        append_oriented_box(mesh,
                            (first_position.x + second_position.x) * 0.5,
                            base_height + scale * 0.08,
                            (first_position.y + second_position.y) * 0.5,
                            dx, dz, length * 0.5, rail_thickness * 0.5,
                            scale * 1.55, profile_code, special_flag);
                    } else if (concrete_parapet) {
                        append_oriented_box(mesh,
                            (first_position.x + second_position.x) * 0.5,
                            base_height,
                            (first_position.y + second_position.y) * 0.5,
                            dx, dz, length * 0.5, scale * 0.105,
                            scale * .78, profile_code, special_flag);
                    } else {
                        append_oriented_box(mesh,
                            (first_position.x + second_position.x) * 0.5,
                            base_height + rail_height * (guardrail ? 0.54 : 0.88),
                            (first_position.y + second_position.y) * 0.5,
                            dx, dz, length * 0.5, rail_thickness * 0.5, rail_thickness,
                            profile_code, special_flag);
                    }
                    if (!guardrail && !noise_barrier) {
                        append_oriented_box(mesh,
                            (first_position.x + second_position.x) * 0.5,
                            base_height + rail_height * 0.46,
                            (first_position.y + second_position.y) * 0.5,
                            dx, dz, length * 0.5, rail_thickness * 0.42, rail_thickness,
                            profile_code, special_flag);
                    }
                    if (lod == CorridorRenderLod::Near && !panel) {
                        const auto first_vertex = mesh.vertices.size();
                        append_oriented_box(mesh, first_position.x, first_base, first_position.y,
                            first_tangent.x, first_tangent.y, rail_thickness * 0.55,
                            rail_thickness * 0.55, rail_height, profile_code, special_flag,
                            terrain_post ? static_cast<corridor::CorridorElementType>(road_render_guardrail_root_element) :
                                corridor::CorridorElementType::Separator);
                        if (terrain_post) {
                            const double outward = side == 0U ? -1.0 : 1.0;
                            for (auto i = first_vertex; i < mesh.vertices.size(); ++i) {
                                mesh.vertices[i].road_coordinates[0] = static_cast<float>(-first_tangent.y * outward);
                                mesh.vertices[i].road_coordinates[1] = static_cast<float>(first_tangent.x * outward);
                            }
                        }
                    }
                    if (guardrail) ++mesh.guardrail_sections;
                    else ++mesh.fence_sections;
                }
            }
        }

        // Residential streets do not receive a lamp at every short segment:
        // that turns a dense block into a picket fence in the city view.
        // Keep a stable subset (and retain full lighting on collectors and
        // above) so two identical source states still render identically.
        const bool local_utility_selected = presentation.metre_scale &&
            presentation.road_class == RoadPresentationClass::Local &&
            roadside_style_hash(static_cast<std::uint64_t>(segment.id) ^ 0x504f574552504f4cULL) < 0.72;
        const bool local_lighting_enabled = presentation.road_class != RoadPresentationClass::Local ||
            (!local_utility_selected &&
                roadside_style_hash(static_cast<std::uint64_t>(segment.id) ^ 0x5554494c49545950ULL) < 0.60);
        if (lod != CorridorRenderLod::Far && local_lighting_enabled &&
            furniture_end - furniture_start > scale * 4.0) {
            const bool simplified_lights = lod == CorridorRenderLod::Medium;
            const double spacing = scale / std::max(.25F,detail_tuning.road_density) *
                (presentation.road_class == RoadPresentationClass::Expressway ? 38.0 :
                (presentation.road_class == RoadPresentationClass::Arterial ? 28.0 :
                (presentation.road_class == RoadPresentationClass::Collector ? 34.0 : 52.0)));
            const double pole_height = scale *
                (presentation.road_class == RoadPresentationClass::Expressway ? 10.0 :
                (presentation.road_class == RoadPresentationClass::Local ? 6.5 : 8.0));
            const double pole_width = scale *
                (presentation.road_class == RoadPresentationClass::Local ? 0.11 : 0.14);
            const double arm_length = scale *
                (presentation.road_class == RoadPresentationClass::Local ? 1.35 : 1.8);
            std::size_t light_index = 0U;
            const auto furniture_length = furniture_end - furniture_start;
            const bool short_segment = furniture_length < spacing * 0.75;
            const auto first_light = short_segment ?
                (furniture_start + furniture_end) * 0.5 : furniture_start + spacing * 0.5;
            const auto last_light = short_segment ? first_light : furniture_end - spacing * 0.25;
            for (double distance = first_light;
                distance <= last_light + epsilon; distance += spacing, ++light_index) {
                transport::RoadGeometryPoint point{}, tangent{};
                double elevation = 0.0;
                if (!sample_render_path(points, elevations, distances, distance, point, tangent, elevation)) continue;
                if (structural_profile.complete &&
                    structure_at(structural_profile, distance) == transport::RoadStructuralType::Tunnel) continue;
                if (!claim_furniture(distance, scale * 4.5)) continue;
                double lateral = 0.0;
                double inward_sign = 1.0;
                if (median_center && (presentation.lane_count >= 6U ||
                    presentation.road_class == RoadPresentationClass::Expressway)) {
                    lateral = *median_center;
                    inward_sign = ((light_index + segment.id) & 1U) == 0U ? -1.0 : 1.0;
                } else {
                    const bool minimum_side = ((light_index + segment.id) & 1U) == 0U;
                    lateral = minimum_side ?
                        -runtime.left_extent + minimum_sidewalk_width * 0.52 :
                        runtime.right_extent - maximum_sidewalk_width * 0.52;
                    inward_sign = minimum_side ? 1.0 : -1.0;
                }
                const transport::RoadGeometryPoint normal{-tangent.y, tangent.x};
                const transport::RoadGeometryPoint pole_position{
                    point.x + normal.x * lateral, point.y + normal.y * lateral};
                const auto base_height = furniture_base(point, tangent, lateral, elevation,
                    (minimum_sidewalk_width > 0.0 || maximum_sidewalk_width > 0.0) ?
                        road_sidewalk_render_height(runtime.total_width) : 0.0);
                append_oriented_box(mesh, pole_position.x, base_height, pole_position.y,
                    tangent.x, tangent.y, pole_width * 0.5, pole_width * 0.5, pole_height,
                    profile_code, RoadRenderStreetLight);
                const auto arm_direction_x = normal.x * inward_sign;
                const auto arm_direction_z = normal.y * inward_sign;
                if (!simplified_lights) {
                    append_oriented_box(mesh,
                        pole_position.x + arm_direction_x * arm_length * 0.5,
                        base_height + pole_height - pole_width,
                        pole_position.y + arm_direction_z * arm_length * 0.5,
                        arm_direction_x, arm_direction_z, arm_length * 0.5, pole_width * 0.42,
                        pole_width, profile_code, RoadRenderStreetLight);
                }
                // LOD may simplify hardware, never relocate its light source.
                const double medium_head_offset = arm_length;
                append_oriented_box(mesh,
                    pole_position.x + arm_direction_x * medium_head_offset,
                    base_height + pole_height - pole_width * 1.4,
                    pole_position.y + arm_direction_z * medium_head_offset,
                    tangent.x, tangent.y, scale * (simplified_lights ? 0.42 : 0.34),
                    scale * (simplified_lights ? 0.22 : 0.18), scale * 0.12,
                    profile_code, RoadRenderLampHead);
                ++mesh.streetlight_count;
            }
        }

        // Japanese local streets often communicate their hierarchy through a
        // white edge-only walking band rather than a raised sidewalk. Keep it
        // sparse and seed-correlated so it does not become a uniform procedural
        // stripe on every road. Medium retains the strong edge silhouette;
        // Metropolitan/Far intentionally omits it.
        const bool edge_band_candidate = presentation.metre_scale &&
            presentation.road_class <= RoadPresentationClass::Collector &&
            minimum_sidewalk_width <= epsilon && maximum_sidewalk_width <= epsilon &&
            vehicle_maximum > vehicle_minimum + epsilon;
        const double edge_band_probability = presentation.road_class == RoadPresentationClass::Local ? 0.62 : 0.24;
        const bool edge_band_enabled = edge_band_candidate &&
            roadside_style_hash(static_cast<std::uint64_t>(segment.id) ^ 0x4c4f43414c454447ULL) <
                edge_band_probability;
        if (edge_band_enabled) {
            const auto edge_spacing = scale * (lod == CorridorRenderLod::Near ? 24.0 : 42.0);
            for (double start = furniture_start; start < furniture_end - epsilon; start += edge_spacing) {
                const auto end = std::min(furniture_end, start + edge_spacing);
                transport::RoadGeometryPoint first{}, second{}, first_tangent{}, second_tangent{};
                double first_elevation = 0.0;
                double second_elevation = 0.0;
                if (!sample_render_path(points, elevations, distances, start, first, first_tangent, first_elevation) ||
                    !sample_render_path(points, elevations, distances, end, second, second_tangent, second_elevation)) continue;
                const auto length = std::hypot(second.x - first.x, second.y - first.y);
                if (length <= epsilon) continue;
                const auto midpoint = transport::RoadGeometryPoint{
                    (first.x + second.x) * 0.5, (first.y + second.y) * 0.5};
                const auto midpoint_tangent = transport::RoadGeometryPoint{
                    second.x - first.x, second.y - first.y};
                const auto midpoint_length = std::hypot(midpoint_tangent.x, midpoint_tangent.y);
                if (midpoint_length <= epsilon) continue;
                const auto midpoint_direction = transport::RoadGeometryPoint{
                    midpoint_tangent.x / midpoint_length, midpoint_tangent.y / midpoint_length};
                const auto midpoint_elevation = (first_elevation + second_elevation) * 0.5;
                const auto append_edge = [&](double lateral) {
                    const auto base_height = furniture_base(midpoint, midpoint_direction, lateral,
                        midpoint_elevation);
                    append_oriented_box(mesh, midpoint.x - midpoint_direction.y * lateral,
                        base_height + road_lane_marking_render_offset,
                        midpoint.y + midpoint_direction.x * lateral, midpoint_direction.x, midpoint_direction.y,
                        length * 0.5, scale * 0.045, scale * 0.012, profile_code,
                        RoadRenderLaneMarking, corridor::CorridorElementType::VehicleLane);
                    ++mesh.roadside_marking_count;
                };
                append_edge(vehicle_minimum + scale * 0.10);
                append_edge(vehicle_maximum - scale * 0.10);
            }
        }

        // JunctionRender owns stop control, stop bars and crossings.  Endpoint
        // marking clearance only clips this segment's longitudinal paint; it
        // does not mean that the approach is stop-controlled.  Keeping that
        // distinction here prevents the old white X from appearing in the
        // middle of ordinary junction approaches.

        // Utility poles are a high-value Japanese residential cue. They are
        // round (12-sided at Near) and appear on local/collector segments;
        // arterials and expressways remain visually open. Medium retains the
        // supported cable silhouette, using fewer curve segments and fittings.
        const bool utility_candidate = presentation.metre_scale &&
            (presentation.road_class == RoadPresentationClass::Local ||
                presentation.road_class == RoadPresentationClass::Collector);
        if (utility_candidate) {
            std::vector<std::array<std::uint32_t,3>> support_triangles;
            for (std::size_t i=0;i+2<mesh.indices.size();i+=3) {
                const auto& v=mesh.vertices[mesh.indices[i]];
                const auto element=(v.road_flags>>road_render_element_shift)&255U;
                if ((element==static_cast<unsigned>(corridor::CorridorElementType::Sidewalk)||
                        element==road_render_pedestrian_shoulder_element) &&
                    !(v.road_flags&(RoadRenderCurbFace|RoadRenderCurbRamp|RoadRenderTactilePaving)))
                    support_triangles.push_back({mesh.indices[i],mesh.indices[i+1],mesh.indices[i+2]});
            }
            const auto support_height=[&](transport::RoadGeometryPoint point)->std::optional<double> {
                for (const auto& triangle:support_triangles) {
                    const auto& a=mesh.vertices[triangle[0]];
                    const auto& b=mesh.vertices[triangle[1]];
                    const auto& c=mesh.vertices[triangle[2]];
                    const auto cross=[point](const auto& p,const auto& q) {
                        return (q.position[0]-p.position[0])*(point.y-p.position[2])-
                            (q.position[2]-p.position[2])*(point.x-p.position[0]);
                    };
                    const double area=(b.position[0]-a.position[0])*(c.position[2]-a.position[2])-
                        (b.position[2]-a.position[2])*(c.position[0]-a.position[0]);
                    const double ab=cross(a,b),bc=cross(b,c),ca=cross(c,a);
                    if (std::abs(area)>1e-8 && ((ab>=-1e-7&&bc>=-1e-7&&ca>=-1e-7)||
                        (ab<=1e-7&&bc<=1e-7&&ca<=1e-7)))
                        return (bc*a.position[1]+ca*b.position[1]+ab*c.position[1])/area;
                }
                return std::nullopt;
            };
            const auto supported=[&](transport::RoadGeometryPoint point) {
                return support_height(point).has_value();
            };
            // Subtract the union of actual walking triangles from a footprint.
            // Four supported corners alone can straddle a clipped gap or a
            // driveway, particularly after shifting an object along a curve.
            const auto footprint_supported=[&](std::span<const transport::RoadGeometryPoint> footprint) {
                using Polygon=std::vector<transport::RoadGeometryPoint>;
                const auto has_area=[](const Polygon& polygon) {
                    double area=0.0;
                    for(std::size_t i=1;i+1<polygon.size();++i)
                        area+=(polygon[i].x-polygon[0].x)*(polygon[i+1].y-polygon[0].y)-
                            (polygon[i].y-polygon[0].y)*(polygon[i+1].x-polygon[0].x);
                    return std::abs(area)>1e-10;
                };
                std::vector<Polygon> remaining{Polygon(footprint.begin(),footprint.end())};
                for(const auto& triangle:support_triangles) {
                    std::array<transport::RoadGeometryPoint,3> triangle_points{};
                    for(std::size_t i=0;i<3;++i) {
                        const auto& v=mesh.vertices[triangle[i]];
                        triangle_points[i]={v.position[0],v.position[2]};
                    }
                    const double area=(triangle_points[1].x-triangle_points[0].x)*(triangle_points[2].y-triangle_points[0].y)-
                        (triangle_points[1].y-triangle_points[0].y)*(triangle_points[2].x-triangle_points[0].x);
                    if(std::abs(area)<1e-10)continue;
                    const auto clip=[&](const Polygon& polygon,std::size_t edge,bool inside) {
                        Polygon result;
                        if(polygon.empty())return result;
                        const auto a=triangle_points[edge],b=triangle_points[(edge+1)%3];
                        const auto side=[&](auto p) {
                            return ((b.x-a.x)*(p.y-a.y)-(b.y-a.y)*(p.x-a.x))*
                                (area>0.0?1.0:-1.0)*(inside?1.0:-1.0);
                        };
                        auto previous=polygon.back();auto before=side(previous);
                        for(auto current:polygon) {
                            const auto after=side(current);
                            if((before>=0.0)!=(after>=0.0)) {
                                const double t=before/(before-after);
                                result.push_back({std::lerp(previous.x,current.x,t),
                                    std::lerp(previous.y,current.y,t)});
                            }
                            if(after>=0.0)result.push_back(current);
                            previous=current;before=after;
                        }
                        return result;
                    };
                    std::vector<Polygon> outside;
                    for(auto inside:remaining)for(std::size_t edge=0;edge<3&&!inside.empty();++edge) {
                        auto piece=clip(inside,edge,false);
                        if(has_area(piece))outside.push_back(std::move(piece));
                        inside=clip(inside,edge,true);
                    }
                    remaining=std::move(outside);
                    if(remaining.empty())return true;
                }
                return false;
            };
            const auto nominal_spacing = scale / std::max(.25F,detail_tuning.road_density) *
                (presentation.road_class == RoadPresentationClass::Local ? 24.0 : 32.0);
            // Short urban blocks need two supported anchors too. Previously
            // a 32 m street received one pole and therefore no overhead wires.
            const auto spacing = std::clamp((furniture_end - furniture_start) * 0.48,
                scale * 10.0, nominal_spacing);
            struct PoleAnchor { transport::RoadGeometryPoint point, normal; double top, distance; };
            std::optional<PoleAnchor> previous_pole;
            std::vector<std::array<transport::RoadGeometryPoint, 4>> wire_corridor;
            for (std::size_t i = 1; i < unclipped_points.size(); ++i) {
                const auto a = unclipped_points[i-1], b = unclipped_points[i];
                const double length = std::hypot(b.x-a.x, b.y-a.y);
                if (length < epsilon) continue;
                const transport::RoadGeometryPoint n{-(b.y-a.y)/length, (b.x-a.x)/length};
                wire_corridor.push_back({{{a.x-n.x*runtime.left_extent, a.y-n.y*runtime.left_extent},
                    {b.x-n.x*runtime.left_extent, b.y-n.y*runtime.left_extent},
                    {b.x+n.x*runtime.right_extent, b.y+n.y*runtime.right_extent},
                    {a.x+n.x*runtime.right_extent, a.y+n.y*runtime.right_extent}}});
            }
            const auto wire_anchor = [&](transport::RoadSourceNodeId node, auto position, auto normal, double height) {
                return RoadUtilityPoleAnchor{node, position, normal, height, scale, wire_corridor};
            };
            const bool near_poles = lod == CorridorRenderLod::Near;
            const auto paint_hardware = [&](std::size_t first, float r, float g, float b) {
                for (auto v = first; v < mesh.vertices.size(); ++v) {
                    auto& vertex = mesh.vertices[v];
                    vertex.color[0] = r; vertex.color[1] = g; vertex.color[2] = b;
                    vertex.color[3] = 1.0F;
                    vertex.road_profile = profile_code;
                    vertex.road_flags = RoadRenderCorridorBand | RoadRenderRoadsideProp |
                        (road_render_colored_furniture_element << road_render_element_shift);
                }
            };
            std::size_t pole_index = 0U;
            for (double planned_distance = furniture_start + spacing * 0.28;
                planned_distance < furniture_end - scale * 2.0; planned_distance += spacing, ++pole_index) {
                double distance = planned_distance;
                bool reserved = false;
                // Lamps and driveway openings must not silently erase most
                // poles on a short block. Slide the supported anchor within
                // its bay while preserving the shared furniture clearance.
                for (double adjustment : {0.0, 3.0, -3.0, 6.0, -6.0}) {
                    const auto candidate = planned_distance + adjustment * scale;
                    if (candidate < furniture_start + scale || candidate >= furniture_end - scale * 2.0 ||
                        (previous_pole && candidate <= previous_pole->distance + scale * 5.0)) continue;
                    if (structural_profile.complete && structure_at(structural_profile, candidate) !=
                        transport::RoadStructuralType::Surface) continue;
                    transport::RoadGeometryPoint candidate_center{},candidate_tangent{};
                    double candidate_elevation=0.0;
                    if (!sample_render_path(points,elevations,distances,candidate,
                        candidate_center,candidate_tangent,candidate_elevation))continue;
                    const bool minimum=candidate_tangent.x>epsilon ||
                        (std::abs(candidate_tangent.x)<=epsilon&&candidate_tangent.y>0.0);
                    const double lateral=minimum?-runtime.left_extent+scale*.20:
                        runtime.right_extent-scale*.20;
                    const transport::RoadGeometryPoint base{candidate_center.x-candidate_tangent.y*lateral,
                        candidate_center.y+candidate_tangent.x*lateral};
                    bool fits=supported(base);
                    // Includes all vertices of both near/medium cylinders and
                    // the wider protective sleeve, with a small tolerance.
                    for (unsigned side=0;side<24&&fits;++side) {
                        const double angle=static_cast<double>(side)*std::numbers::pi/12.0;
                        fits=supported({base.x+scale*.18*std::cos(angle),
                            base.y+scale*.18*std::sin(angle)});
                    }
                    if (!fits)continue;
                    if (claim_furniture(candidate, scale * 2.5)) {
                        distance = candidate; reserved = true; break;
                    }
                }
                if (!reserved) continue;
                transport::RoadGeometryPoint point{}, tangent{};
                double elevation = 0.0;
                if (!sample_render_path(points, elevations, distances, distance, point, tangent, elevation)) continue;
                if (structural_profile.complete && structure_at(structural_profile, distance) !=
                    transport::RoadStructuralType::Surface) continue;
                // Splitting/reversing a street must not randomly swap its poles
                // to the opposite sidewalk.
                const bool minimum_side = tangent.x > epsilon ||
                    (std::abs(tangent.x) <= epsilon && tangent.y > 0.0);
                const auto sidewalk_width = minimum_side ? minimum_sidewalk_width : maximum_sidewalk_width;
                // Ground supports and overhead fittings have different
                // envelopes. The old 0.74 m conductor inset put a 0.17 m
                // radius pole through a 0.75 m sidewalk's curb. Keep the
                // sleeve in an outer furniture strip: Collector retains over
                // 1.2 m clear, while the authored Local strip stays constrained.
                constexpr double support_radius=.176;
                const double pole_inset=scale*(support_radius+.024);
                if (sidewalk_width>epsilon && sidewalk_width<pole_inset+scale*support_radius)
                    continue; // No supported footprint exists in this band.
                const auto lateral = minimum_side ?
                    -runtime.left_extent + pole_inset : runtime.right_extent - pole_inset;
                // The complete 0.86 m crossarm stays on road-owned land and
                // intersects the shaft above walking headroom. Keep all five
                // conductor endpoints and supported span connectivity.
                const double wire_inset=std::max(sidewalk_width*.55,scale*.90);
                const double wire_lateral=minimum_side?
                    -runtime.left_extent+wire_inset:runtime.right_extent-wire_inset;
                const auto normal = transport::RoadGeometryPoint{-tangent.y, tangent.x};
                const transport::RoadGeometryPoint position{
                    point.x + normal.x * lateral, point.y + normal.y * lateral};
                const transport::RoadGeometryPoint wire_position{
                    point.x+normal.x*wire_lateral,point.y+normal.y*wire_lateral};
                const auto base_height = furniture_base(point, tangent, lateral, elevation,
                    sidewalk_width > epsilon ? road_sidewalk_render_height(runtime.total_width) : 0.0);
                const auto pole_height = scale * (presentation.road_class == RoadPresentationClass::Local ? 9.2 : 10.2);
                auto first_hardware = mesh.vertices.size();
                append_vertical_cylinder(mesh, position.x, base_height, position.y,
                    scale * 0.17, pole_height, profile_code, RoadRenderRoadsideProp,
                    corridor::CorridorElementType::Separator, near_poles ? 12U : 6U, 0.60);
                paint_hardware(first_hardware, .58F, .57F, .53F);
                ++mesh.utility_pole_count;
                if (near_poles) {
                    // Protective sleeve: alternating muted amber and charcoal.
                    for (unsigned band = 0; band < 4; ++band) {
                        first_hardware = mesh.vertices.size();
                        append_vertical_cylinder(mesh, position.x, base_height + scale * (.65 + band * .22),
                            position.y, scale * .176, scale * .22, profile_code, RoadRenderRoadsideProp,
                            corridor::CorridorElementType::Separator, 8U);
                        const bool amber = (band & 1U) == 0;
                        paint_hardware(first_hardware, amber ? .62F : .12F,
                            amber ? .43F : .13F, amber ? .12F : .13F);
                    }
                    if ((pole_index + segment.id) % 3U == 0U) {
                        // Pole-mounted neighbourhood extinguisher cabinet.
                        // Attached to the road-facing side, never on a lot or
                        // in an access opening; white pictogram reads at dusk.
                        const double inward=minimum_side?1.0:-1.0;
                        const auto cx=position.x+tangent.x*scale*.29;
                        const auto cz=position.y+tangent.y*scale*.29;
                        first_hardware=mesh.vertices.size();
                        append_oriented_box(mesh,cx,base_height+scale*.95,cz,
                            tangent.x,tangent.y,scale*.15,scale*.11,scale*.57,
                            profile_code,RoadRenderRoadsideProp,corridor::CorridorElementType::Decoration);
                        paint_hardware(first_hardware,.68F,.055F,.038F);
                        first_hardware=mesh.vertices.size();
                        append_oriented_box(mesh,cx+normal.x*inward*scale*.114,
                            base_height+scale*1.09,cz+normal.y*inward*scale*.114,
                            tangent.x,tangent.y,scale*.058,scale*.004,scale*.24,
                            profile_code,RoadRenderRoadsideProp,corridor::CorridorElementType::Decoration);
                        paint_hardware(first_hardware,.90F,.87F,.78F);
                        first_hardware=mesh.vertices.size();
                        append_oriented_box(mesh,cx+normal.x*inward*scale*.118,
                            base_height+scale*1.34,cz+normal.y*inward*scale*.118,
                            tangent.x,tangent.y,scale*.038,scale*.004,scale*.035,
                            profile_code,RoadRenderRoadsideProp,corridor::CorridorElementType::Decoration);
                        paint_hardware(first_hardware,.90F,.87F,.78F);
                    }
                }
                {
                    const double inward = minimum_side ? 1.0 : -1.0;
                    append_oriented_box(mesh, position.x + normal.x * inward * scale * .38,
                        base_height + pole_height * .65, position.y + normal.y * inward * scale * .38,
                        normal.x, normal.y, scale * .48, scale * .10, scale * .08,
                        profile_code, RoadRenderStreetLight);
                    append_oriented_box(mesh, position.x + normal.x * inward * scale * .75,
                        base_height + pole_height * .65 - scale * .045,
                        position.y + normal.y * inward * scale * .75,
                        normal.x, normal.y, scale * .20, scale * .12, scale * .065,
                        profile_code, RoadRenderStreetLight | RoadRenderLampHead);
                    ++mesh.streetlight_count;
                }
                const double wire_height=base_height+pole_height-scale*.42;
                if (near_poles) for (const double insulator : {-0.68, 0.0, 0.68}) {
                    first_hardware = mesh.vertices.size();
                    append_vertical_cylinder(mesh, wire_position.x + normal.x * insulator * scale,
                        wire_height - scale * .22, wire_position.y + normal.y * insulator * scale,
                        scale * .085, scale * .25, profile_code, RoadRenderRoadsideProp,
                        corridor::CorridorElementType::Separator, 6U);
                    paint_hardware(first_hardware, .71F, .74F, .69F);
                }
                append_oriented_box(mesh,(position.x+wire_position.x)*.5,wire_height-scale*.25,
                    (position.y+wire_position.y)*.5,normal.x,normal.y,
                    std::abs(wire_lateral-lateral)*.5+scale*.10,scale*.06,scale*.12,
                    profile_code,RoadRenderRoadsideProp,corridor::CorridorElementType::Separator);
                append_oriented_box(mesh,wire_position.x,wire_height-scale*.25,wire_position.y,
                    normal.x,normal.y,scale*.86,scale*.06,scale*.12,profile_code,
                    RoadRenderRoadsideProp,corridor::CorridorElementType::Separator);
                append_oriented_box(mesh,wire_position.x,wire_height-scale*1.85,wire_position.y,
                    normal.x,normal.y,std::max(scale*.54,std::abs(wire_lateral-lateral)+scale*.10),scale*.055,scale*.10,profile_code,
                    RoadRenderRoadsideProp,corridor::CorridorElementType::Separator);
                // Only supported, consecutive poles on this side of this road
                // are connected here. Junction-owned spans are appended from
                // actual endpoint anchors by the render caches.
                if (previous_pole && distance-previous_pole->distance < nominal_spacing*2.25 &&
                    road_utility_span_is_clear(wire_anchor(0, previous_pole->point, previous_pole->normal, previous_pole->top),
                        wire_anchor(0, wire_position, normal, wire_height))) {
                    ++mesh.utility_wire_span_count;
                    const unsigned subdivisions = near_poles ? 8U : 4U;
                    const double sag = std::clamp((distance - previous_pole->distance) * .022,
                        scale * .18, scale * .65);
                    for (const double wire : {-0.68,0.0,0.68,-0.36,0.36}) {
                        const bool communication = std::abs(wire) == .36;
                        const double drop = communication ? scale * 1.80 : 0.0;
                        transport::RoadGeometryPoint a{previous_pole->point.x+previous_pole->normal.x*wire*scale,
                            previous_pole->point.y+previous_pole->normal.y*wire*scale};
                        const transport::RoadGeometryPoint end{wire_position.x+normal.x*wire*scale,
                            wire_position.y+normal.y*wire*scale};
                        const float phase=road_wire_span_phase(a,end,wire);
                        double ay=previous_pole->top-drop;
                        for (unsigned part=1;part<=subdivisions;++part) {
                            const double t=static_cast<double>(part)/subdivisions;
                            transport::RoadGeometryPoint b{
                                (previous_pole->point.x+previous_pole->normal.x*wire*scale)*(1-t)+(wire_position.x+normal.x*wire*scale)*t,
                                (previous_pole->point.y+previous_pole->normal.y*wire*scale)*(1-t)+(wire_position.y+normal.y*wire*scale)*t};
                            const double by=previous_pole->top*(1-t)+wire_height*t-drop-
                                sag*(communication ? 1.25 : 1.0)*4*t*(1-t);
                            const auto first_vertex=mesh.vertices.size();
                            const double radius = scale * (communication ? .035 : .028);
                            append_structural_sloped_slab(mesh,a,b,ay,by,radius,radius*2,0U);
                            paint_hardware(first_vertex, .085F, .095F, .11F);
                            tag_road_wire_slab(mesh,first_vertex,static_cast<float>(part-1U)/subdivisions,
                                static_cast<float>(part)/subdivisions,phase);
                            a=b;ay=by;
                        }
                    }
                }
                if (!previous_pole && distance - distances.front() <= nominal_spacing * 1.5) {
                    mesh.utility_anchors.push_back(wire_anchor(segment.from_node, wire_position, normal, wire_height));
                }
                if (!mesh.utility_anchors.empty() && mesh.utility_anchors.back().node_id == segment.to_node)
                    mesh.utility_anchors.pop_back();
                if (distances.back() - distance <= nominal_spacing * 1.5) {
                    mesh.utility_anchors.push_back(wire_anchor(segment.to_node, wire_position, normal, wire_height));
                }
                previous_pole=PoleAnchor{wire_position,normal,wire_height,distance};
                // Round pole-mounted transformer, saddle and overhanging lid.
                const auto transformer_position = transport::RoadGeometryPoint{
                    wire_position.x - tangent.x * scale * .39, wire_position.y - tangent.y * scale * .39};
                const double transformer_y = base_height + pole_height * .73;
                append_oriented_box(mesh, (position.x+wire_position.x)*.5, transformer_y,
                    (position.y+wire_position.y)*.5,normal.x,normal.y,
                    std::abs(wire_lateral-lateral)*.5+scale*.10,scale*.09,scale*.10,
                    profile_code,RoadRenderRoadsideProp,corridor::CorridorElementType::Separator);
                append_oriented_box(mesh, wire_position.x, transformer_y, wire_position.y,
                    tangent.x, tangent.y, scale * .62, scale * .09, scale * .10,
                    profile_code, RoadRenderRoadsideProp, corridor::CorridorElementType::Separator);
                first_hardware = mesh.vertices.size();
                append_vertical_cylinder(mesh, transformer_position.x, transformer_y, transformer_position.y,
                    scale * .28, scale * .80, profile_code, RoadRenderRoadsideProp,
                    corridor::CorridorElementType::Separator, near_poles ? 14U : 6U);
                paint_hardware(first_hardware, .49F, .55F, .54F);
                if (near_poles) {
                    first_hardware = mesh.vertices.size();
                    append_vertical_cylinder(mesh, transformer_position.x, transformer_y + scale * .80,
                        transformer_position.y, scale * .31, scale * .065, profile_code, RoadRenderRoadsideProp,
                        corridor::CorridorElementType::Separator, 10U);
                    paint_hardware(first_hardware, .33F, .38F, .38F);
                    for (double offset : {-.12, .12}) {
                        append_vertical_cylinder(mesh, transformer_position.x + normal.x * offset * scale,
                            transformer_y + scale * .86, transformer_position.y + normal.y * offset * scale,
                            scale * .05, scale * .16, profile_code, RoadRenderRoadsideProp,
                            corridor::CorridorElementType::Separator, 6U);
                    }
                }
                if (near_poles && roadside_style_hash(static_cast<std::uint64_t>(segment.id) + pole_index * 17U) < 0.18) {
                    // The cabinet occupies its own longitudinal station.
                    // Reusing the pole's terrain sample buries/floats it by
                    // grade * offset, even on a simple straight incline.
                    for(const double offset:{.85,-.85,1.35,-1.35}) {
                        const double station=distance+scale*offset;
                        if(station-scale*.25<furniture_start || station+scale*.25>furniture_end)continue;
                        transport::RoadGeometryPoint center{},direction{};
                        double cabinet_elevation=0.0;
                        if(!sample_render_path(points,elevations,distances,station,
                            center,direction,cabinet_elevation))continue;
                        const transport::RoadGeometryPoint cabinet_normal{-direction.y,direction.x};
                        const transport::RoadGeometryPoint cabinet_position{center.x+cabinet_normal.x*lateral,
                            center.y+cabinet_normal.y*lateral};
                        std::array<transport::RoadGeometryPoint,4> footprint{};
                        std::array<double,4> heights{};
                        constexpr std::array<double,4> along{-.25,.25,.25,-.25};
                        constexpr std::array<double,4> across{-.18,-.18,.18,.18};
                        bool fits=true;
                        for(std::size_t i=0;i<4;++i) {
                            footprint[i]={cabinet_position.x+scale*(direction.x*along[i]+cabinet_normal.x*across[i]),
                                cabinet_position.y+scale*(direction.y*along[i]+cabinet_normal.y*across[i])};
                            const auto height=support_height(footprint[i]);
                            if(!height)fits=false;else heights[i]=*height;
                        }
                        const auto cabinet_base=support_height(cabinet_position);
                        if(!fits||!cabinet_base||!footprint_supported(footprint))continue;
                        const auto lowest=*std::min_element(heights.begin(),heights.end());
                        const auto body_base=*std::max_element(heights.begin(),heights.end())+scale*.02;
                        // A fitted plinth absorbs the grade. Keep the actual
                        // cabinet upright with a level floor and roof.
                        const auto footing_vertex=mesh.vertices.size();
                        append_oriented_box(mesh,cabinet_position.x,lowest,cabinet_position.y,
                            direction.x,direction.y,scale*.25,scale*.18,body_base-lowest,
                            profile_code,RoadRenderRoadsideProp,corridor::CorridorElementType::Separator);
                        for(std::size_t i=0;i<4;++i)
                            mesh.vertices[footing_vertex+i].position[1]=static_cast<float>(heights[i]);
                        for(std::size_t i=0;i<8;++i) {
                            mesh.vertices[footing_vertex+i].color[0]=.36F;
                            mesh.vertices[footing_vertex+i].color[1]=.37F;
                            mesh.vertices[footing_vertex+i].color[2]=.36F;
                        }
                        append_oriented_box(mesh,cabinet_position.x,body_base,cabinet_position.y,
                            direction.x,direction.y,scale*.25,scale*.18,scale*.78,
                            profile_code,RoadRenderRoadsideProp,corridor::CorridorElementType::Separator);
                        ++mesh.ground_equipment_count;
                        break;
                    }
                }
            }
        }

        // Orange-post convex mirrors are one of the strongest cues for a
        // Japanese narrow street. Curves always receive one candidate, while
        // straight local/collector roads use a segment-seeded probability and
        // therefore do not form a repetitive picket fence. The mirror face is
        // a low-poly vertical disc; Far omits the entire prop.
        const bool mirror_candidate = curved_mirror_reserved ||
            (presentation.metre_scale && !segment.curve.has_value() &&
                presentation.road_class <= RoadPresentationClass::Collector &&
                roadside_style_hash(static_cast<std::uint64_t>(segment.id) ^ 0x4d4952524f525354ULL) <
                    (presentation.road_class == RoadPresentationClass::Local ? 0.22 : 0.10));
        if (mirror_candidate && furniture_end - furniture_start > scale * 10.0) {
            const auto mirror_distance = segment.curve.has_value() ?
                (furniture_start + furniture_end) * 0.5 :
                furniture_start + (furniture_end - furniture_start) * 0.32;
            const bool mirror_space_available = segment.curve.has_value() ?
                curved_mirror_reserved : claim_furniture(mirror_distance, scale * 3.0);
            transport::RoadGeometryPoint point{}, tangent{};
            double elevation = 0.0;
            if (mirror_space_available &&
                sample_render_path(points, elevations, distances, mirror_distance,
                point, tangent, elevation) &&
                (!structural_profile.complete || structure_at(structural_profile, mirror_distance) ==
                    transport::RoadStructuralType::Surface)) {
                const bool minimum_side = (segment.id & 1U) == 0U;
                const auto sidewalk_width = minimum_side ? minimum_sidewalk_width : maximum_sidewalk_width;
                const auto lateral = minimum_side ?
                    -runtime.left_extent + (sidewalk_width > epsilon ? sidewalk_width * 0.62 : scale * 0.33) :
                    runtime.right_extent - (sidewalk_width > epsilon ? sidewalk_width * 0.62 : scale * 0.33);
                const transport::RoadGeometryPoint normal{-tangent.y, tangent.x};
                const transport::RoadGeometryPoint position{
                    point.x + normal.x * lateral, point.y + normal.y * lateral};
                const auto base_height = furniture_base(point, tangent, lateral, elevation,
                    sidewalk_width > epsilon ? road_sidewalk_render_height(runtime.total_width) : 0.0);
                const auto pole_height = scale * 2.12;
                auto first_furniture=mesh.vertices.size();
                append_vertical_cylinder(mesh, position.x, base_height, position.y,
                    scale*.047,pole_height,profile_code,RoadRenderRoadsideProp,
                    corridor::CorridorElementType::Decoration,8U);
                paint_furniture(first_furniture,.89F,.34F,.045F);
                const auto facing = minimum_side ? normal : transport::RoadGeometryPoint{-normal.x, -normal.y};
                first_furniture=mesh.vertices.size();
                append_vertical_disc(mesh, position.x + facing.x * scale * 0.02,
                    base_height + pole_height * 0.94, position.y + facing.y * scale * 0.02,
                    facing.x, facing.y, scale * 0.40, scale * 0.075, profile_code,
                    RoadRenderRoadsideProp, corridor::CorridorElementType::ParkingLane,
                    lod == CorridorRenderLod::Near ? 16U : 10U);
                paint_furniture(first_furniture,.90F,.35F,.045F);
                first_furniture=mesh.vertices.size();
                append_vertical_disc(mesh,position.x+facing.x*scale*.062,
                    base_height+pole_height*.94,position.y+facing.y*scale*.062,
                    facing.x,facing.y,scale*.35,scale*.012,profile_code,RoadRenderRoadsideProp,
                    corridor::CorridorElementType::ParkingLane,lod==CorridorRenderLod::Near?16U:10U);
                paint_furniture(first_furniture,.46F,.59F,.64F);
                ++mesh.curve_mirror_count;
            }
        }

        if (lod == CorridorRenderLod::Near &&
            furniture_end - furniture_start > scale * 18.0) {
            const auto append_speed_sign = [&](double distance, bool minimum_side) {
                // The reserved art slot has no approved glyphs yet. Suppress
                // the whole regulatory sign, including its blank circular
                // face, while retaining this deterministic placement rule.
                if (!road_speed_digit_art_assigned) return;
                transport::RoadGeometryPoint point{}, tangent{};
                double elevation = 0.0;
                if (!sample_render_path(points, elevations, distances, distance,
                    point, tangent, elevation)) return;
                if (structural_profile.complete && structure_at(structural_profile, distance) ==
                    transport::RoadStructuralType::Tunnel) return;
                const auto sidewalk_width = minimum_side ? minimum_sidewalk_width : maximum_sidewalk_width;
                const auto lateral = minimum_side ?
                    -runtime.left_extent + std::max(sidewalk_width * 0.55, scale * 0.28) :
                    runtime.right_extent - std::max(sidewalk_width * 0.55, scale * 0.28);
                const transport::RoadGeometryPoint normal{-tangent.y, tangent.x};
                const auto face_sign = minimum_side ? 1.0 : -1.0;
                const transport::RoadGeometryPoint face_direction{
                    tangent.x * face_sign, tangent.y * face_sign};
                const transport::RoadGeometryPoint face_right{
                    face_direction.y, -face_direction.x};
                const transport::RoadGeometryPoint position{
                    point.x + normal.x * lateral, point.y + normal.y * lateral};
                const auto base_height = furniture_base(point, tangent, lateral, elevation,
                    sidewalk_width > 0.0 ? road_sidewalk_render_height(runtime.total_width) : 0.0);
                const auto pole_width = scale * 0.075;
                const auto pole_height = scale * 1.64;
                const transport::RoadGeometryPoint pole_position{
                    position.x - face_direction.x * scale * 0.04,
                    position.y - face_direction.y * scale * 0.04};
                append_oriented_box(mesh, pole_position.x, base_height, pole_position.y,
                    tangent.x, tangent.y, pole_width, pole_width, pole_height,
                    profile_code, RoadRenderRoadsideProp,
                    corridor::CorridorElementType::Separator);
                // Keep only the pole and thin metal body genuinely 3D. The
                // coloured sign artwork sits on the traffic-facing side of a
                // grey backing, so the rear no longer shows mirrored digits.
                append_vertical_disc(mesh, position.x, base_height + scale * 2.03, position.y,
                    face_direction.x, face_direction.y, scale * 0.44, scale * 0.08,
                    profile_code, RoadRenderRoadsideProp,
                    corridor::CorridorElementType::Separator);
                append_vertical_disc(mesh,
                    position.x + face_direction.x * scale * 0.044,
                    base_height + scale * 2.03,
                    position.y + face_direction.y * scale * 0.044,
                    face_direction.x, face_direction.y, scale * 0.43, scale * 0.006,
                    profile_code, RoadRenderRoadsideProp,
                    corridor::CorridorElementType::Platform);
                append_vertical_disc(mesh,
                    position.x + face_direction.x * scale * 0.050,
                    base_height + scale * 2.03,
                    position.y + face_direction.y * scale * 0.050,
                    face_direction.x, face_direction.y, scale * 0.32, scale * 0.006,
                    profile_code, RoadRenderRoadsideProp,
                    corridor::CorridorElementType::ParkingLane);
                const auto speed_value = std::clamp(static_cast<int>(
                    std::lround(presentation.maximum_speed_kmh / 10.0) * 10), 10, 120);
                const auto speed_text = std::to_string(speed_value);
                const auto digit_width = scale * 0.17;
                const auto digit_height = scale * 0.34;
                const auto digit_gap = scale * 0.045;
                const auto text_width = digit_width * static_cast<double>(speed_text.size()) +
                    digit_gap * static_cast<double>(speed_text.size() - 1U);
                const auto digit_base_height = base_height + scale * 1.855;
                const transport::RoadGeometryPoint face_center{
                    position.x + face_direction.x * scale * 0.058,
                    position.y + face_direction.y * scale * 0.058};
                for (std::size_t digit_index = 0U; digit_index < speed_text.size(); ++digit_index) {
                    const auto center = -text_width * 0.5 + digit_width * 0.5 +
                        static_cast<double>(digit_index) * (digit_width + digit_gap);
                    const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
                    for (std::uint32_t corner = 0U; corner < 4U; ++corner) {
                        const double horizontal = center +
                            ((corner & 1U) ? 0.5 : -0.5) * digit_width;
                        const double vertical = (corner & 2U) ? digit_height : 0.0;
                        RoadRenderVertex vertex{{static_cast<float>(face_center.x +
                            face_right.x * horizontal),
                            static_cast<float>(digit_base_height + vertical),
                            static_cast<float>(face_center.y + face_right.y * horizontal)},
                            {0.02F, 0.02F, 0.02F, 1.0F}};
                        vertex.road_coordinates[0] = (corner & 1U) ? 1.0F : 0.0F;
                        vertex.road_coordinates[1] = (corner & 2U) ? 0.0F : 1.0F;
                        vertex.road_profile = profile_code;
                        vertex.road_flags = RoadRenderRoadsideProp |
                            (road_speed_sign_digit_element << road_render_element_shift);
                        vertex.asset_material = static_cast<std::uint32_t>(
                            speed_text[digit_index] - '0');
                        mesh.vertices.push_back(vertex);
                        mesh.structural_values.push_back(0U);
                    }
                    mesh.indices.insert(mesh.indices.end(),
                        {first, first + 1U, first + 2U,
                            first + 1U, first + 3U, first + 2U});
                }
                // The same atlas also paints a true white speed reminder in
                // the vehicle lane. Keep glyphs as separate small quads so
                // the sign and road paint always show the identical limit.
                const double paint_digit_width = scale * 0.46;
                const double paint_digit_height = scale * 0.84;
                const double paint_gap = scale * 0.10;
                const double paint_width = paint_digit_width * speed_text.size() +
                    paint_gap * (speed_text.size() - 1U);
                for (std::size_t digit_index = 0U; digit_index < speed_text.size(); ++digit_index) {
                    const double center = -paint_width * .5 + paint_digit_width * .5 +
                        digit_index * (paint_digit_width + paint_gap);
                    const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
                    for (std::uint32_t corner = 0U; corner < 4U; ++corner) {
                        const double across = center +
                            ((corner & 1U) ? .5 : -.5) * paint_digit_width;
                        const double along = ((corner & 2U) ? -.5 : .5) *
                            paint_digit_height;
                        const double x = point.x + face_right.x * across +
                            face_direction.x * along;
                        const double z = point.y + face_right.y * across +
                            face_direction.y * along;
                        RoadRenderVertex vertex{{static_cast<float>(x),
                            static_cast<float>(road_edge_height(terrain_heightfield,
                                segment, x, z, elevation,
                                road_surface_render_offset + road_lane_marking_render_offset)),
                            static_cast<float>(z)}, {1.0F, 1.0F, 1.0F, 1.0F}};
                        vertex.road_coordinates[0] = (corner & 1U) ? 1.0F : 0.0F;
                        vertex.road_coordinates[1] = (corner & 2U) ? 0.0F : 1.0F;
                        vertex.road_profile = profile_code;
                        vertex.road_flags = RoadRenderLaneMarking |
                            (road_speed_lane_digit_element << road_render_element_shift);
                        vertex.asset_material = static_cast<std::uint32_t>(
                            speed_text[digit_index] - '0');
                        mesh.vertices.push_back(vertex);
                        mesh.structural_values.push_back(0U);
                    }
                    mesh.indices.insert(mesh.indices.end(),
                        {first, first + 1U, first + 2U,
                            first + 1U, first + 3U, first + 2U});
                }
                ++mesh.speed_sign_count;
            };
            if (start_speed_sign_reserved)
                append_speed_sign(start_speed_sign_distance, false);
            if (end_speed_sign_reserved)
                append_speed_sign(end_speed_sign_distance, true);

            const bool hydrants_enabled =
                presentation.road_class >= RoadPresentationClass::Collector &&
                presentation.road_class != RoadPresentationClass::Expressway &&
                roadside_style_hash(static_cast<std::uint64_t>(segment.id) ^
                    0x48594452414e5453ULL) < 0.18;
            if (hydrants_enabled &&
                (minimum_sidewalk_width > 0.0 || maximum_sidewalk_width > 0.0)) {
                const auto hydrant_spacing = scale * 55.0;
                std::size_t hydrant_index = 0U;
                for (double distance = furniture_start + hydrant_spacing * 0.42;
                    distance < furniture_end - scale * 4.0;
                    distance += hydrant_spacing, ++hydrant_index) {
                    transport::RoadGeometryPoint point{}, tangent{};
                    double elevation = 0.0;
                    if (!sample_render_path(points, elevations, distances, distance,
                        point, tangent, elevation)) continue;
                    if (!claim_furniture(distance, scale * 3.0)) continue;
                    const bool minimum_side = ((hydrant_index + segment.id) & 1U) == 0U;
                    const auto sidewalk_width = minimum_side ? minimum_sidewalk_width : maximum_sidewalk_width;
                    if (sidewalk_width <= 0.0) continue;
                    const auto lateral = minimum_side ?
                        -runtime.left_extent + sidewalk_width * 0.72 :
                        runtime.right_extent - sidewalk_width * 0.72;
                    const transport::RoadGeometryPoint normal{-tangent.y, tangent.x};
                    const transport::RoadGeometryPoint position{
                        point.x + normal.x * lateral, point.y + normal.y * lateral};
                    const auto base_height = furniture_base(point, tangent, lateral,
                        elevation, road_sidewalk_render_height(runtime.total_width));
                    // Japanese underground hydrant location marker replaces
                    // the generic squat overseas above-ground hydrant.
                    auto first_furniture=mesh.vertices.size();
                    append_vertical_cylinder(mesh,position.x,base_height,position.y,
                        scale*.045,scale*2.65,profile_code,RoadRenderRoadsideProp,
                        corridor::CorridorElementType::Decoration,8U);
                    paint_furniture(first_furniture,.73F,.075F,.045F);
                    const auto facing=minimum_side?normal:transport::RoadGeometryPoint{-normal.x,-normal.y};
                    first_furniture=mesh.vertices.size();
                    append_vertical_disc(mesh,position.x,base_height+scale*2.45,position.y,
                        facing.x,facing.y,scale*.30,scale*.038,profile_code,RoadRenderRoadsideProp,
                        corridor::CorridorElementType::Decoration,16U);
                    paint_furniture(first_furniture,.77F,.055F,.035F);
                    first_furniture=mesh.vertices.size();
                    append_oriented_box(mesh,position.x+facing.x*scale*.022,
                        base_height+scale*2.39,position.y+facing.y*scale*.022,
                        tangent.x,tangent.y,scale*.22,scale*.004,scale*.085,profile_code,
                        RoadRenderRoadsideProp,corridor::CorridorElementType::Decoration);
                    paint_furniture(first_furniture,.92F,.88F,.76F);
                    ++mesh.hydrant_count;
                }
            }
        }
    }
    timer.stage(RoadMeshBuildStage::StructuresMesh);
    if (structural_profile.complete) {
        for (const auto span : structural_profile.spans) {
            if (span.type == transport::RoadStructuralType::Surface) continue;
            if (span.type == transport::RoadStructuralType::Bridge) {
                const auto deck_half_width = std::max(runtime.left_extent, runtime.right_extent) * 1.02;
                const auto deck_depth = std::clamp(runtime.total_width * 0.028, 0.14, 0.48);
                // Give the elevated ribbon a visible structural slab instead of
                // leaving the road bands as a zero-thickness sheet.
                for (std::size_t index = 0U; index + 1U < points.size(); ++index) {
                    const auto interval_start = std::max(distances[index], span.start_distance);
                    const auto interval_end = std::min(distances[index + 1U], span.end_distance);
                    if (interval_end <= interval_start + epsilon) continue;
                    transport::RoadGeometryPoint a{}, b{}, tangent{};
                    double elevation_a = 0.0;
                    double elevation_b = 0.0;
                    if (!sample_render_path(points, elevations, distances, interval_start,
                            a, tangent, elevation_a) ||
                        !sample_render_path(points, elevations, distances, interval_end,
                            b, tangent, elevation_b)) continue;
                    const auto length = std::hypot(b.x - a.x, b.y - a.y);
                    if (length <= epsilon) continue;
                    append_structural_sloped_slab(mesh, a, b, elevation_a, elevation_b,
                        deck_half_width, deck_depth, structural_value(span.type));
                }

                const auto span_length = span.end_distance - span.start_distance;
                const auto target_spacing = std::clamp(runtime.total_width * 1.35, 8.0, 24.0);
                const auto support_count = std::max<std::size_t>(1U,
                    static_cast<std::size_t>(std::floor(span_length / target_spacing)));
                const auto style = presentation.road_class == RoadPresentationClass::Expressway ||
                    runtime.total_width >= 11.0 ? BridgePierStyle::Portal : BridgePierStyle::Cantilever;
                for (std::size_t support = 0U; support < support_count; ++support) {
                    const auto distance = span.start_distance + span_length *
                        static_cast<double>(support + 1U) / static_cast<double>(support_count + 1U);
                    if (distance < distances.front() - epsilon || distance > distances.back() + epsilon) continue;
                    transport::RoadGeometryPoint point{}, tangent{};
                    double elevation = 0.0;
                    if (!sample_render_path(points, elevations, distances, distance,
                            point, tangent, elevation)) continue;
                    const auto height = static_cast<double>(
                        terrain_heightfield->sample_render_height(point.x, point.y));
                    append_bridge_pier(mesh, style, point, tangent, height,
                        elevation - deck_depth, deck_half_width,
                        ((segment.id + support) & 1U) == 0U);
                }
            }
        }
        // Portal placement is generated by the common infrastructure system;
        // this block is only the current procedural portal asset renderer.
        for (const auto& portal : tunnel_portals) {
            const auto normal_x = -portal.tangent_z;
            const auto normal_z = portal.tangent_x;
            const auto tunnel_direction = portal.enters_tunnel ? 1.0 : -1.0;
            // Put the visible facade just outside the analytical cover
            // crossing. The logical portal lies under the first fully covered
            // terrain sample and can otherwise be depth-occluded by a steep
            // hillside even though its placement is correct.
            constexpr double facade_outset = 0.75;
            const auto facade_x = portal.x -
                portal.tangent_x * tunnel_direction * facade_outset;
            const auto facade_z = portal.z -
                portal.tangent_z * tunnel_direction * facade_outset;
            const auto half_opening = std::max(runtime.left_extent, runtime.right_extent) * 1.12;
            const auto pillar_half_width = std::clamp(runtime.total_width * 0.035, 0.22, 0.55);
            // The descriptor stores the clear opening. Raise the procedural
            // frame above that envelope so its lintel remains visible at the
            // terrain/lining intersection instead of being z-fought into the
            // hillside.
            const auto portal_height = std::clamp(portal.opening_height + 0.9, 5.4, 7.5);
            const auto portal_visual = structural_value(transport::RoadStructuralType::Bridge);
            for (const auto side : {-1.0, 1.0}) {
                append_oriented_box(mesh,
                    facade_x + normal_x * side * (half_opening + pillar_half_width), portal.elevation,
                    facade_z + normal_z * side * (half_opening + pillar_half_width),
                    portal.tangent_x, portal.tangent_z, 0.34, pillar_half_width,
                    portal_height, 0U, RoadRenderRoadsideProp,
                    corridor::CorridorElementType::Separator, portal_visual);
            }
            append_oriented_box(mesh, facade_x, portal.elevation + portal_height,
                facade_z, portal.tangent_x, portal.tangent_z, 0.75,
                half_opening + pillar_half_width * 2.0, 0.65,
                0U, RoadRenderRoadsideProp,
                corridor::CorridorElementType::Separator, portal_visual);
            constexpr double lining_center_distance = 0.8;
            constexpr double lining_half_length = 2.4;
            const auto lining_center_x = facade_x + portal.tangent_x * tunnel_direction * lining_center_distance;
            const auto lining_center_z = facade_z + portal.tangent_z * tunnel_direction * lining_center_distance;
            const auto lining_wall_half = std::max(0.28, pillar_half_width * 0.72);
            const auto shell_half_width = portal.opening_width * 0.5 + 1.05;
            const auto tunnel_visual = structural_value(transport::RoadStructuralType::Tunnel);
            for (const auto side : {-1.0, 1.0}) {
                append_oriented_box(mesh,
                    lining_center_x + normal_x * side * (shell_half_width - lining_wall_half),
                    portal.elevation,
                    lining_center_z + normal_z * side * (shell_half_width - lining_wall_half),
                    portal.tangent_x, portal.tangent_z, lining_half_length, lining_wall_half,
                    portal_height, 0U, RoadRenderRoadsideProp,
                    corridor::CorridorElementType::Separator, tunnel_visual);
            }
            append_oriented_box(mesh,
                lining_center_x,
                portal.elevation + portal_height - 0.10,
                lining_center_z,
                portal.tangent_x, portal.tangent_z, lining_half_length,
                shell_half_width, 0.55,
                0U, RoadRenderRoadsideProp,
                corridor::CorridorElementType::Separator, tunnel_visual);
            // A short, dark occlusion panel closes the render-only terrain
            // opening. Without it the deleted heightfield triangles expose
            // the sky/ground behind the mountain and the portal looks hollow.
            const auto shadow_distance = 0.18 * tunnel_direction;
            append_oriented_box(mesh,
                facade_x + portal.tangent_x * shadow_distance,
                portal.elevation + 0.10,
                facade_z + portal.tangent_z * shadow_distance,
                portal.tangent_x, portal.tangent_z, 0.10,
                std::max(0.5, half_opening - 0.08),
                std::max(0.5, portal_height - 0.30),
                0U, RoadRenderRoadsideProp,
                corridor::CorridorElementType::Separator, tunnel_visual);
            ++mesh.tunnel_portal_count;
        }
    }
    if (terrain_heightfield != nullptr && infrastructure_alignment.complete) {
        timer.stage(RoadMeshBuildStage::EarthworksMesh);
        append_road_earthwork_surfaces(mesh, points, elevations, distances,
            *terrain_heightfield, structural_profile, runtime, lod, profile_code);
    }
    timer.stage(RoadMeshBuildStage::Finalize);
    // The visible luminaire and its renderer light share exactly this tint.
    // Apply it to both full street lamps and local utility-pole luminaires.
    const auto lamp_colour = street_lamp_colour(presentation.road_class);
    for (auto& vertex : mesh.vertices) {
        if ((vertex.road_flags & RoadRenderLampHead) == 0U) continue;
        std::copy(lamp_colour.begin(), lamp_colour.end(), vertex.color);
    }
    if (road_lighting_metadata != 0U)
        for (auto& vertex : mesh.vertices)
            if (vertex.asset_material != road_wire_animation_marker)
                vertex.asset_material = road_lighting_metadata;
    presentation_metrics.geometry_vertices = mesh.vertices.size();
    presentation_metrics.geometry_indices = mesh.indices.size();
    return mesh;
}

RoadRenderMesh build_road_segment_mesh(const transport::RoadNetworkSource& source,
    const transport::RoadSourceSegment& segment,const transport::RoadSegmentTrafficStats* traffic,
    const terrain::TerrainHeightfield* terrain,const corridor::RuntimeCorridorType* runtime,
    CorridorRenderLod lod,const RoadSegmentCutbacks* cutbacks,std::span<const RoadDrivewayAccess> driveways) {
    return build_road_segment_mesh_with_pedestrian_metadata(source,segment,traffic,terrain,runtime,lod,cutbacks,driveways,nullptr);
}

namespace {
void update_driveway_accesses(std::span<const RoadDrivewayAccess> accesses,
    std::unordered_map<transport::RoadSegmentId, std::vector<RoadDrivewayAccess>>& current,
    std::unordered_set<transport::RoadSegmentId>& dirty) {
    std::unordered_map<transport::RoadSegmentId, std::vector<RoadDrivewayAccess>> next;
    for (const auto& access : accesses) {
        if (!std::isfinite(access.center.x) || !std::isfinite(access.center.y) ||
            !std::isfinite(access.width) || access.width < 1.5) continue;
        next[access.segment_id].push_back(access);
    }
    for (const auto& [id, previous] : current) {
        const auto found = next.find(id);
        if (found == next.end() || found->second != previous) dirty.insert(id);
    }
    for (const auto& [id, entries] : next) {
        const auto found = current.find(id);
        if (found == current.end() || found->second != entries) dirty.insert(id);
    }
    current = std::move(next);
}

std::span<const RoadDrivewayAccess> segment_driveways(
    const std::unordered_map<transport::RoadSegmentId, std::vector<RoadDrivewayAccess>>& accesses,
    transport::RoadSegmentId id) {
    const auto found = accesses.find(id);
    return found == accesses.end() ? std::span<const RoadDrivewayAccess>{} : found->second;
}
}

void RoadRenderCache::set_driveway_accesses(std::span<const RoadDrivewayAccess> accesses) {
    update_driveway_accesses(accesses, driveway_accesses_, dirty_);
}

void RoadRenderPageCache::set_driveway_accesses(std::span<const RoadDrivewayAccess> accesses) {
    update_driveway_accesses(accesses, driveway_accesses_, dirty_);
}

void RoadRenderCache::mark_created(transport::RoadSegmentId id) {
    dirty_.insert(id); removed_.erase(id); node_cache_.mark_segment_created(id);
}
void RoadRenderCache::mark_modified(transport::RoadSegmentId id) {
    dirty_.insert(id); node_cache_.mark_segment_modified(id);
}
void RoadRenderCache::mark_removed(transport::RoadSegmentId id) {
    removed_.insert(id); dirty_.erase(id); node_cache_.mark_segment_removed(id);
}
void RoadRenderCache::mark_all_dirty(const transport::RoadNetworkSource& source) {
    for (const auto& segment : source.segments()) dirty_.insert(segment.id);
    for (const auto& [id, unused] : segment_meshes_) { (void)unused; if (!source.find_segment(id)) removed_.insert(id); }
    node_cache_.mark_all_dirty(source);
}

void RoadRenderCache::set_corridor_bindings(std::span<const transport::RoadSegmentCorridorBinding> bindings) {
    node_cache_.set_corridor_bindings(bindings);
    std::unordered_map<transport::RoadSegmentId, const corridor::RuntimeCorridorType*> next;
    std::unordered_map<transport::RoadSegmentId, std::uint64_t> next_hashes;
    next.reserve(bindings.size());
    next_hashes.reserve(bindings.size());
    for (const auto& binding : bindings) {
        if (binding.segment_id == 0U || binding.runtime == nullptr ||
            binding.runtime->domain != corridor::CorridorDomain::Road || binding.runtime->content_hash == 0U ||
            !next.emplace(binding.segment_id, binding.runtime).second) {
            throw std::invalid_argument("road render corridor binding is invalid or duplicated");
        }
        next_hashes.emplace(binding.segment_id, binding.runtime->content_hash);
    }
    for (const auto& [id, hash] : corridor_binding_hashes_) {
        const auto found = next_hashes.find(id);
        if (found == next_hashes.end() || found->second != hash) dirty_.insert(id);
    }
    for (const auto& [id, hash] : next_hashes) {
        const auto found = corridor_binding_hashes_.find(id);
        if (found == corridor_binding_hashes_.end() || found->second != hash) dirty_.insert(id);
    }
    corridor_bindings_ = std::move(next);
    corridor_binding_hashes_ = std::move(next_hashes);
}

bool RoadRenderCache::set_detail_level(CorridorRenderLod lod) noexcept {
    if (detail_level_ == lod) return false;
    detail_level_ = lod;
    (void)node_cache_.set_detail_level(lod);
    for (const auto& [id, mesh] : segment_meshes_) { (void)mesh; dirty_.insert(id); }
    return true;
}

const RoadRenderMetrics& RoadRenderCache::rebuild(const transport::RoadNetworkSource& source, const transport::RoadNetwork* network) {
    if(detail_tuning_revision_!=city_detail_tuning_revision()) {
        detail_tuning_revision_=city_detail_tuning_revision(); mark_all_dirty(source);
    }
    const auto start = std::chrono::steady_clock::now();
    metrics_.hierarchy_segments = {};
    metrics_.hierarchy_vertices = {};
    const auto& node_metrics = node_cache_.rebuild(source);
    for (const auto id : node_cache_.affected_segments()) {
        if (!removed_.contains(id)) dirty_.insert(id);
    }
    const std::size_t dirty_count = dirty_.size() + removed_.size();
    for (const auto id : removed_) segment_meshes_.erase(id);
    for (const auto id : dirty_) {
        const auto* segment = source.find_segment(id);
        if (!segment) { segment_meshes_.erase(id); continue; }
        transport::RoadSegmentTrafficStats stats{};
        const auto* stats_ptr = network ? &(stats = network->segment_statistics(id)) : nullptr;
        const auto binding = corridor_bindings_.find(id);
        const auto* runtime = binding == corridor_bindings_.end() ? nullptr : binding->second;
        segment_meshes_[id] = build_road_segment_mesh(source, *segment, stats_ptr, terrain_, runtime, detail_level_,
            node_cache_.find_segment_cutbacks(id), segment_driveways(driveway_accesses_, id));
    }
    dirty_.clear();
    removed_.clear();
    combined_ = {};
    std::vector<transport::RoadSegmentId> ids;
    ids.reserve(segment_meshes_.size());
    for (const auto& [id, mesh] : segment_meshes_) { (void)mesh; ids.push_back(id); }
    std::sort(ids.begin(), ids.end());
    for (const auto id : ids) {
        const auto& part = segment_meshes_.at(id);
        const auto base = static_cast<std::uint32_t>(combined_.vertices.size());
        combined_.vertices.insert(combined_.vertices.end(), part.vertices.begin(), part.vertices.end());
        combined_.structural_values.insert(combined_.structural_values.end(), part.structural_values.begin(), part.structural_values.end());
        for (const auto index : part.indices) combined_.indices.push_back(base + index);
        combined_.bridge_deck_vertices += part.bridge_deck_vertices;
        combined_.pier_count += part.pier_count;
        combined_.cantilever_pier_count += part.cantilever_pier_count;
        combined_.portal_pier_count += part.portal_pier_count;
        combined_.tunnel_portal_count += part.tunnel_portal_count;
        combined_.guardrail_sections += part.guardrail_sections;
        combined_.fence_sections += part.fence_sections;
        combined_.streetlight_count += part.streetlight_count;
        combined_.speed_sign_count += part.speed_sign_count;
        combined_.traffic_signal_count += part.traffic_signal_count;
        combined_.pedestrian_signal_count += part.pedestrian_signal_count;
        combined_.bollard_count += part.bollard_count;
        combined_.hydrant_count += part.hydrant_count;
        combined_.curve_mirror_count += part.curve_mirror_count;
        combined_.roadside_marking_count += part.roadside_marking_count;
        combined_.utility_pole_count += part.utility_pole_count;
        combined_.utility_wire_span_count += part.utility_wire_span_count;
        combined_.covered_gutter_sections += part.covered_gutter_sections;
        combined_.ground_equipment_count += part.ground_equipment_count;
        combined_.cut_slope_sections += part.cut_slope_sections;
        combined_.fill_slope_sections += part.fill_slope_sections;
        combined_.retaining_wall_sections += part.retaining_wall_sections;
        combined_.drainage_sections += part.drainage_sections;
        if (!part.vertices.empty()) {
            const auto class_index = presentation_class_index(
                part.presentation_metrics.road_class);
            ++metrics_.hierarchy_segments[class_index];
            metrics_.hierarchy_vertices[class_index] += part.vertices.size();
        }
    }
    std::vector<transport::RoadSourceNodeId> junction_ids;
    junction_ids.reserve(node_cache_.junctions().size());
    for (const auto& [id, junction] : node_cache_.junctions()) { (void)junction; junction_ids.push_back(id); }
    std::sort(junction_ids.begin(), junction_ids.end());
    for (const auto id : junction_ids) {
        const auto& part = node_cache_.junctions().at(id).mesh;
        const auto base = static_cast<std::uint32_t>(combined_.vertices.size());
        combined_.vertices.insert(combined_.vertices.end(), part.vertices.begin(), part.vertices.end());
        combined_.structural_values.insert(combined_.structural_values.end(),
            part.structural_values.begin(), part.structural_values.end());
        for (const auto index : part.indices) combined_.indices.push_back(base + index);
        combined_.traffic_signal_count += part.traffic_signal_count;
        combined_.pedestrian_signal_count += part.pedestrian_signal_count;
        combined_.bollard_count += part.bollard_count;
        std::vector<RoadUtilityPoleAnchor> anchors;
        combined_.roadside_marking_count += part.roadside_marking_count;
        for (const auto& approach : node_cache_.junctions().at(id).approaches) {
            const auto segment = segment_meshes_.find(approach.segment_id);
            if (segment != segment_meshes_.end())
                for (const auto& anchor : segment->second.utility_anchors)
                    if (anchor.node_id == id) anchors.push_back(anchor);
        }
        append_road_junction_wires(combined_, anchors);
    }
    metrics_.segments = segment_meshes_.size();
    metrics_.vertices = combined_.vertices.size();
    metrics_.indices = combined_.indices.size();
    metrics_.draw_calls = combined_.indices.empty() ? 0U : 1U;
    metrics_.upload_bytes = combined_.vertices.size() * sizeof(RoadRenderVertex) + combined_.indices.size() * sizeof(std::uint32_t);
    metrics_.dirty_segments = dirty_count;
    metrics_.junctions = node_metrics.junctions;
    metrics_.dirty_nodes = node_metrics.dirty_nodes;
    metrics_.cpu_mesh_build_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return metrics_;
}

RoadRenderPageCache::RoadRenderPageCache(double page_size) : page_size_(page_size) {
    if (!std::isfinite(page_size_) || page_size_ <= 0.0) throw std::invalid_argument("road render page size must be finite and positive");
}

void RoadGeometryStorage::compact(RoadRenderMesh& mesh) {
#if defined(_WIN32)
    const auto vertex_bytes = mesh.vertices.size() * sizeof(RoadRenderVertex);
    const auto index_bytes = mesh.indices.size() * sizeof(std::uint32_t);
    if (vertex_bytes == 0U || index_bytes == 0U || vertex_bytes + index_bytes < 4096U) return;
    struct Compressor {
        COMPRESSOR_HANDLE handle = nullptr;
        Compressor() { (void)CreateCompressor(COMPRESS_ALGORITHM_XPRESS, nullptr, &handle); }
        ~Compressor() { if (handle) CloseCompressor(handle); }
        std::vector<std::byte> raw;
        std::vector<std::byte> packed;
    };
    thread_local Compressor compressor;
    if (!compressor.handle) return;
    auto& raw = compressor.raw;
    auto& packed = compressor.packed;
    raw.resize(vertex_bytes + index_bytes);
    packed.resize(raw.size());
    std::memcpy(raw.data(), mesh.vertices.data(), vertex_bytes);
    std::memcpy(raw.data() + vertex_bytes, mesh.indices.data(), index_bytes);
    SIZE_T written = 0U;
    if (!Compress(compressor.handle, raw.data(), raw.size(), packed.data(), packed.size(), &written) ||
        written >= raw.size()) return;
    bytes.assign(packed.begin(), packed.begin() + written);
    vertices = mesh.vertices.size();
    indices = mesh.indices.size();
    std::vector<RoadRenderVertex>().swap(mesh.vertices);
    std::vector<std::uint32_t>().swap(mesh.indices);
#else
    (void)mesh;
#endif
}

void RoadGeometryStorage::decode(RoadRenderMesh& mesh) const {
    if (bytes.empty()) return;
#if defined(_WIN32)
    struct Decompressor {
        DECOMPRESSOR_HANDLE handle = nullptr;
        Decompressor() { (void)CreateDecompressor(COMPRESS_ALGORITHM_XPRESS, nullptr, &handle); }
        ~Decompressor() { if (handle) CloseDecompressor(handle); }
        std::vector<std::byte> raw;
    };
    thread_local Decompressor decompressor;
    const auto vertex_bytes = vertices * sizeof(RoadRenderVertex);
    const auto index_bytes = indices * sizeof(std::uint32_t);
    auto& raw = decompressor.raw;
    raw.resize(vertex_bytes + index_bytes);
    SIZE_T written = 0U;
    if (!decompressor.handle ||
        !Decompress(decompressor.handle, bytes.data(), bytes.size(), raw.data(), raw.size(), &written) ||
        written != raw.size()) throw std::runtime_error("Cannot decode retained road geometry");
    mesh.vertices.resize(vertices);
    mesh.indices.resize(indices);
    std::memcpy(mesh.vertices.data(), raw.data(), vertex_bytes);
    std::memcpy(mesh.indices.data(), raw.data() + vertex_bytes, index_bytes);
#else
    (void)mesh;
#endif
}

void RoadRenderPageCache::copy_pending_geometry_to(RoadRenderPageCache& target) const {
    for (const auto id : dirty_) target.mark_modified(id);
    for (const auto id : removed_) target.mark_removed(id);
}

bool RoadRenderPageCache::decode_segment_mesh(transport::RoadSegmentId id, RoadRenderMesh& mesh) const {
    const auto found = segment_entries_.find(id);
    if (found == segment_entries_.end()) return false;
    mesh = found->second.mesh;
    found->second.geometry.decode(mesh);
    return true;
}

void RoadRenderPageCache::set_corridor_bindings(std::span<const transport::RoadSegmentCorridorBinding> bindings) {
    node_cache_.set_corridor_bindings(bindings);
    std::unordered_map<transport::RoadSegmentId, const corridor::RuntimeCorridorType*> next;
    std::unordered_map<transport::RoadSegmentId, std::uint64_t> next_hashes;
    next.reserve(bindings.size());
    next_hashes.reserve(bindings.size());
    for (const auto& binding : bindings) {
        if (binding.segment_id == 0U || binding.runtime == nullptr ||
            binding.runtime->domain != corridor::CorridorDomain::Road || binding.runtime->content_hash == 0U ||
            !next.emplace(binding.segment_id, binding.runtime).second) {
            throw std::invalid_argument("road render corridor binding is invalid or duplicated");
        }
        next_hashes.emplace(binding.segment_id, binding.runtime->content_hash);
    }
    for (const auto& [id, hash] : corridor_binding_hashes_) {
        const auto found = next_hashes.find(id);
        if (found == next_hashes.end() || found->second != hash) dirty_.insert(id);
    }
    for (const auto& [id, hash] : next_hashes) {
        const auto found = corridor_binding_hashes_.find(id);
        if (found == corridor_binding_hashes_.end() || found->second != hash) dirty_.insert(id);
    }
    corridor_bindings_ = std::move(next);
    corridor_binding_hashes_ = std::move(next_hashes);
}

bool RoadRenderPageCache::set_detail_level(CorridorRenderLod lod) noexcept {
    if (detail_level_ == lod) return false;
    detail_level_ = lod;
    (void)node_cache_.set_detail_level(lod);
    for (const auto& [id, entry] : segment_entries_) { (void)entry; dirty_.insert(id); }
    return true;
}

CorridorRenderLod RoadRenderPageCache::detail_for_bounds(const RoadRenderBounds& bounds) const noexcept {
    if (!detail_focus_) return detail_level_;
    const auto [x,z,radius]=*detail_focus_;
    const double dx=std::max({bounds.minimum_x-x,0.0,x-bounds.maximum_x});
    const double dz=std::max({bounds.minimum_y-z,0.0,z-bounds.maximum_y});
    return dx*dx+dz*dz<=radius*radius ? detail_level_ : CorridorRenderLod::Far;
}

bool RoadRenderPageCache::set_detail_focus(RoadDetailFocus focus) {
    return advance_detail_focus(focus, std::numeric_limits<std::size_t>::max());
}

bool RoadRenderPageCache::advance_detail_focus(RoadDetailFocus focus,
    std::size_t segment_budget) {
    return advance_segment_detail_focus(focus, detail_level_, segment_budget);
}

bool RoadRenderPageCache::advance_detail_focus(const transport::RoadNetworkSource& source,
    RoadDetailFocus focus, CorridorRenderLod lod, std::size_t segment_budget, std::size_t node_budget) {
    const bool segments_changed = advance_segment_detail_focus(focus, lod, segment_budget);
    const bool nodes_changed = node_cache_.advance_detail_focus(source, focus, lod, node_budget);
    return segments_changed || nodes_changed;
}

bool RoadRenderPageCache::advance_segment_detail_focus(RoadDetailFocus focus, CorridorRenderLod lod,
    std::size_t segment_budget) {
    if (focus && (!std::isfinite((*focus)[0]) || !std::isfinite((*focus)[1]) ||
        !std::isfinite((*focus)[2]) || (*focus)[2]<=0.0))
        throw std::invalid_argument("road detail focus must be finite with positive radius");
    if (focus != detail_focus_ || lod != detail_level_) {
        detail_focus_ = focus;
        detail_level_ = lod;
        pending_detail_focus_.clear();
        for (const auto& [id, entry] : segment_entries_)
            if (detail_for_bounds(entry.detail_bounds) != entry.lod)
                pending_detail_focus_.push_back(id);
        // Drain changes from the centre outward. Retire off-focus geometry
        // only after nearby detail is ready.
        if (focus) {
            const double x = (*focus)[0], z = (*focus)[1];
            const auto distance = [&](const RoadRenderBounds& bounds) {
                const double dx = std::max({bounds.minimum_x - x, 0.0, x - bounds.maximum_x});
                const double dz = std::max({bounds.minimum_y - z, 0.0, z - bounds.maximum_y});
                return dx * dx + dz * dz;
            };
            std::sort(pending_detail_focus_.begin(), pending_detail_focus_.end(), [&](auto a, auto b) {
                const double da = distance(segment_entries_.at(a).detail_bounds);
                const double db = distance(segment_entries_.at(b).detail_bounds);
                return da != db ? da > db : a > b;
            });
        } else {
            std::sort(pending_detail_focus_.begin(), pending_detail_focus_.end(), std::greater<>{});
        }
    }
    bool changed=false;
    while (!pending_detail_focus_.empty() && segment_budget > 0U) {
        const auto id = pending_detail_focus_.back();
        pending_detail_focus_.pop_back();
        const auto entry = segment_entries_.find(id);
        if (entry == segment_entries_.end() || removed_.contains(id) ||
            detail_for_bounds(entry->second.detail_bounds) == entry->second.lod) continue;
        if (dirty_.insert(id).second) {
            --segment_budget;
            changed = true;
        }
    }
    return changed;
}

void RoadRenderPageCache::mark_created(transport::RoadSegmentId id) {
    dirty_.insert(id); removed_.erase(id); node_cache_.mark_segment_created(id);
}
void RoadRenderPageCache::mark_modified(transport::RoadSegmentId id) {
    dirty_.insert(id); node_cache_.mark_segment_modified(id);
}
void RoadRenderPageCache::mark_removed(transport::RoadSegmentId id) {
    removed_.insert(id); dirty_.erase(id); node_cache_.mark_segment_removed(id);
}
void RoadRenderPageCache::mark_all_dirty(const transport::RoadNetworkSource& source) {
    for (const auto& segment : source.segments()) dirty_.insert(segment.id);
    for (const auto& [id, entry] : segment_entries_) { (void)entry; if (!source.find_segment(id)) removed_.insert(id); }
    node_cache_.mark_all_dirty(source);
}

RoadRenderPageId RoadRenderPageCache::page_for_segment(const transport::RoadNetworkSource& source,
    const transport::RoadSourceSegment& segment) const noexcept {
    const auto* from = source.find_node(segment.from_node);
    const auto* to = source.find_node(segment.to_node);
    if (!from || !to) return {};
    const double x = (from->position.x + to->position.x) * 0.5;
    const double y = (from->position.y + to->position.y) * 0.5;
    return {static_cast<std::int32_t>(std::floor(x / page_size_)), static_cast<std::int32_t>(std::floor(y / page_size_))};
}

RoadRenderPageCache::PageEntry& RoadRenderPageCache::ensure_page(RoadRenderPageId id) {
    auto [iterator, inserted] = page_entries_.try_emplace(id);
    if (inserted) {
        page_views_dirty_ = true;
        iterator->second.page.id = id;
        iterator->second.page.bounds = {static_cast<double>(id.x) * page_size_, static_cast<double>(id.y) * page_size_,
            static_cast<double>(id.x + 1) * page_size_, static_cast<double>(id.y + 1) * page_size_};
    }
    return iterator->second;
}

void RoadRenderPageCache::rebuild_page(PageEntry& entry, std::uint64_t revision) const {
    auto& page = entry.page;
    page.mesh = {};
    page.geometry = {};
    page.traffic_values.clear();
    page.structural_values.clear();
    entry.surface_channels.clear();
    entry.vertex_ranges.clear();
    std::vector<transport::RoadSegmentId> ids(entry.segments.begin(), entry.segments.end());
    std::sort(ids.begin(), ids.end());
    RoadRenderMesh decoded;
    for (const auto id : ids) {
        const auto found = segment_entries_.find(id);
        if (found == segment_entries_.end()) continue;
        const auto& part = found->second.mesh;
        const auto& geometry = found->second.geometry;
        geometry.decode(decoded);
        const auto& vertices = geometry.bytes.empty() ? part.vertices : decoded.vertices;
        const auto& indices = geometry.bytes.empty() ? part.indices : decoded.indices;
        const auto vertex_base = page.mesh.vertices.size();
        const auto index_base = static_cast<std::uint32_t>(vertex_base);
        page.mesh.vertices.insert(page.mesh.vertices.end(), vertices.begin(), vertices.end());
        page.structural_values.insert(page.structural_values.end(), part.structural_values.begin(), part.structural_values.end());
        const auto display = traffic_display(id, selected_ == id);
        for (std::size_t index = 0U; index < vertices.size(); ++index) {
            const auto structural = index < part.structural_values.size() ?
                part.structural_values[index] : std::uint8_t{0U};
            const auto channel = road_surface_channel(vertices[index]);
            if (compact_retained_geometry_) entry.surface_channels.push_back(channel);
            page.traffic_values.push_back(
                road_surface_value(found->second, channel, structural, display));
        }
        for (const auto index : indices) page.mesh.indices.push_back(index_base + index);
        page.mesh.bridge_deck_vertices += part.bridge_deck_vertices;
        page.mesh.pier_count += part.pier_count;
        page.mesh.cantilever_pier_count += part.cantilever_pier_count;
        page.mesh.portal_pier_count += part.portal_pier_count;
        page.mesh.tunnel_portal_count += part.tunnel_portal_count;
        page.mesh.guardrail_sections += part.guardrail_sections;
        page.mesh.fence_sections += part.fence_sections;
        page.mesh.streetlight_count += part.streetlight_count;
        page.mesh.speed_sign_count += part.speed_sign_count;
        page.mesh.traffic_signal_count += part.traffic_signal_count;
        page.mesh.pedestrian_signal_count += part.pedestrian_signal_count;
        page.mesh.bollard_count += part.bollard_count;
        page.mesh.hydrant_count += part.hydrant_count;
        page.mesh.curve_mirror_count += part.curve_mirror_count;
        page.mesh.roadside_marking_count += part.roadside_marking_count;
        page.mesh.utility_pole_count += part.utility_pole_count;
        page.mesh.utility_wire_span_count += part.utility_wire_span_count;
        page.mesh.covered_gutter_sections += part.covered_gutter_sections;
        page.mesh.ground_equipment_count += part.ground_equipment_count;
        page.mesh.cut_slope_sections += part.cut_slope_sections;
        page.mesh.fill_slope_sections += part.fill_slope_sections;
        page.mesh.retaining_wall_sections += part.retaining_wall_sections;
        page.mesh.drainage_sections += part.drainage_sections;
        entry.vertex_ranges.emplace(id, std::pair{vertex_base, vertices.size()});
    }
    std::vector<transport::RoadSourceNodeId> node_ids(entry.nodes.begin(), entry.nodes.end());
    std::sort(node_ids.begin(), node_ids.end());
    for (const auto node_id : node_ids) {
        const auto* junction = node_cache_.find(node_id);
        if (junction == nullptr) continue;
        const auto& part = junction->mesh;
        const auto index_base = static_cast<std::uint32_t>(page.mesh.vertices.size());
        page.mesh.vertices.insert(page.mesh.vertices.end(), part.vertices.begin(), part.vertices.end());
        page.structural_values.insert(page.structural_values.end(),
            part.structural_values.begin(), part.structural_values.end());
        page.traffic_values.insert(page.traffic_values.end(), part.vertices.size(), std::uint8_t{0U});
        for (const auto index : part.indices) page.mesh.indices.push_back(index_base + index);
        page.mesh.traffic_signal_count += part.traffic_signal_count;
        page.mesh.pedestrian_signal_count += part.pedestrian_signal_count;
        page.mesh.bollard_count += part.bollard_count;
        std::vector<RoadUtilityPoleAnchor> anchors;
        page.mesh.roadside_marking_count += part.roadside_marking_count;
        for (const auto& approach : junction->approaches) {
            const auto segment = segment_entries_.find(approach.segment_id);
            if (segment != segment_entries_.end())
                for (const auto& anchor : segment->second.mesh.utility_anchors)
                    if (anchor.node_id == node_id) anchors.push_back(anchor);
        }
        const auto before = page.mesh.vertices.size();
        append_road_junction_wires(page.mesh, anchors);
        const auto added = page.mesh.vertices.size() - before;
        page.structural_values.insert(page.structural_values.end(), added, 0U);
        page.traffic_values.insert(page.traffic_values.end(), added, 0U);
    }
    page.segment_count = entry.segments.size();
    page.junction_count = entry.nodes.size();
    for (std::size_t index = 0; index < page.traffic_values.size(); ++index) {
        if (page.traffic_values[index] == 0U && index < page.structural_values.size()) page.traffic_values[index] = page.structural_values[index];
    }
    if (!page.mesh.vertices.empty()) {
        page.bounds = {page.mesh.vertices.front().position[0], page.mesh.vertices.front().position[2],
            page.mesh.vertices.front().position[0], page.mesh.vertices.front().position[2]};
        for (const auto& vertex : page.mesh.vertices) {
            page.bounds.minimum_x = std::min(page.bounds.minimum_x, static_cast<double>(vertex.position[0]));
            page.bounds.minimum_y = std::min(page.bounds.minimum_y, static_cast<double>(vertex.position[2]));
            page.bounds.maximum_x = std::max(page.bounds.maximum_x, static_cast<double>(vertex.position[0]));
            page.bounds.maximum_y = std::max(page.bounds.maximum_y, static_cast<double>(vertex.position[2]));
        }
    }
    const std::size_t used = page.mesh.vertices.size() * sizeof(RoadRenderVertex) + page.mesh.indices.size() * sizeof(std::uint32_t);
    const std::size_t requested = std::max<std::size_t>(4096U, used + used / 4U);
    page.allocated_bytes = align_up(requested, 4096U);
    page.geometry_revision = revision;
    if (compact_retained_geometry_) page.geometry.compact(page.mesh);
    entry.dirty = false;
}

void RoadRenderPageCache::publish_pages() {
    // Geometry rebuilds update existing pages in place. Rehashing the map
    // does not invalidate pointers to those pages.
    if (!page_views_dirty_) return;
    page_views_.clear();
    page_views_.reserve(page_entries_.size());
    for (const auto& [id, entry] : page_entries_) { (void)id; page_views_.push_back(&entry.page); }
    std::sort(page_views_.begin(), page_views_.end(), [](const auto* a, const auto* b) {
        const auto left = a->id;
        const auto right = b->id;
        return left.y != right.y ? left.y < right.y : left.x < right.x;
    });
    page_views_dirty_ = false;
}

const RoadPagedRenderMetrics& RoadRenderPageCache::rebuild_geometry(const transport::RoadNetworkSource& source,
    RoadGeometryBuildProfile* profile, std::size_t worker_count) {
    if (profile) *profile = {};
    const auto hardware = std::max(1U, std::thread::hardware_concurrency());
    const auto workers = worker_count == 0 ? std::min<std::size_t>(hardware, 12U) :
        std::clamp<std::size_t>(worker_count, 1U, hardware);
    const auto tuning = city_detail_tuning();
    if(detail_tuning_revision_!=city_detail_tuning_revision()) {
        detail_tuning_revision_=city_detail_tuning_revision(); mark_all_dirty(source);
    }
    const auto total_start = std::chrono::steady_clock::now();
    metrics_ = {};
    rebuilt_page_views_.clear();
    const auto& node_metrics = node_cache_.rebuild(source);
    if (profile) profile->junction_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - total_start).count();
    metrics_.junctions = node_metrics.junctions;
    metrics_.dirty_nodes = node_metrics.dirty_nodes;
    for (const auto segment : node_cache_.affected_segments()) {
        if (!removed_.contains(segment)) dirty_.insert(segment);
    }
    metrics_.dirty_segments = dirty_.size() + removed_.size();
    for (const auto id : removed_) {
        const auto found = segment_entries_.find(id);
        if (found == segment_entries_.end()) continue;
        const auto page_id = found->second.page;
        auto page = page_entries_.find(page_id);
        if (page != page_entries_.end()) { page->second.segments.erase(id); page->second.dirty = true; }
        segment_entries_.erase(found);
        traffic_classes_.erase(id);
    }
    for (const auto node_id : node_cache_.removed_nodes()) {
        const auto old = node_pages_.find(node_id);
        if (old == node_pages_.end()) continue;
        auto page = page_entries_.find(old->second);
        if (page != page_entries_.end()) { page->second.nodes.erase(node_id); page->second.dirty = true; }
        node_pages_.erase(old);
    }
    for (const auto node_id : node_cache_.updated_nodes()) {
        const auto* node = source.find_node(node_id);
        if (node == nullptr) continue;
        const RoadRenderPageId page_id{static_cast<std::int32_t>(std::floor(node->position.x / page_size_)),
            static_cast<std::int32_t>(std::floor(node->position.y / page_size_))};
        const auto old = node_pages_.find(node_id);
        if (old != node_pages_.end() && old->second != page_id) {
            auto old_page = page_entries_.find(old->second);
            if (old_page != page_entries_.end()) { old_page->second.nodes.erase(node_id); old_page->second.dirty = true; }
        }
        node_pages_[node_id] = page_id;
        auto& page = ensure_page(page_id);
        page.nodes.insert(node_id);
        page.dirty = true;
    }
    const auto mesh_start = std::chrono::steady_clock::now();
    struct SegmentWork {
        const transport::RoadSourceSegment* segment;
        const corridor::RuntimeCorridorType* runtime;
        RoadRenderPageId page;
        RoadRenderBounds bounds;
        CorridorRenderLod lod;
        RoadRenderMesh mesh;
        RoadGeometryStorage geometry;
    };
    std::vector<SegmentWork> work;
    work.reserve(dirty_.size());
    // Prepare in the legacy dirty-set order. Junction cutbacks, source,
    // terrain, corridor bindings and driveway spans are read-only until join.
    for (const auto id : dirty_) {
        const auto* segment = source.find_segment(id);
        if (!segment) continue;
        const auto page_id = page_for_segment(source, *segment);
        const auto binding = corridor_bindings_.find(id);
        const auto* runtime = binding == corridor_bindings_.end() ? nullptr : binding->second;
        // The Bezier control hull is conservative even for a long curve
        // whose endpoints are far away but which crosses the camera area.
        RoadRenderBounds detail_bounds{};
        bool have_bounds=false;
        const auto include=[&](transport::RoadGeometryPoint point) {
            if (!have_bounds) {detail_bounds={point.x,point.y,point.x,point.y};have_bounds=true;}
            else {detail_bounds.minimum_x=std::min(detail_bounds.minimum_x,point.x);
                detail_bounds.minimum_y=std::min(detail_bounds.minimum_y,point.y);
                detail_bounds.maximum_x=std::max(detail_bounds.maximum_x,point.x);
                detail_bounds.maximum_y=std::max(detail_bounds.maximum_y,point.y);}
        };
        if (const auto* node=source.find_node(segment->from_node)) include({node->position.x,node->position.y});
        if (const auto* node=source.find_node(segment->to_node)) include({node->position.x,node->position.y});
        for (const auto point:segment->geometry) include(point);
        if (segment->curve) for (const auto point:{segment->curve->p0,segment->curve->p1,
            segment->curve->p2,segment->curve->p3}) include(point);
        const auto lod=detail_for_bounds(detail_bounds);
        work.push_back({segment, runtime, page_id, detail_bounds, lod, {}, {}});
    }
    if (profile) {
        profile->segments.resize(work.size());
        for (std::size_t i = 0; i < work.size(); ++i) profile->segments[i].segment = work[i].segment->id;
    }
    constexpr std::size_t minimum_parallel_segments = 16;
    const bool large_update = workers > 1 && metrics_.dirty_segments >= minimum_parallel_segments;
    std::vector<std::vector<std::size_t>> page_work;
    if (large_update) {
        std::unordered_map<RoadRenderPageId, std::size_t, RoadRenderPageIdHash> groups;
        for (std::size_t i = 0; i < work.size(); ++i) {
            const auto [group, inserted] = groups.try_emplace(work[i].page, page_work.size());
            if (inserted) page_work.emplace_back();
            page_work[group->second].push_back(i);
        }
    }
    const bool parallel_mesh = large_update && page_work.size() >= 4;
    if (profile) {
        profile->mesh_workers = parallel_mesh ? workers : 1;
        profile->segment_page_jobs = parallel_mesh ? page_work.size() : 0;
        profile->preparation_ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - total_start).count() - profile->junction_ms;
    }
    const auto build_segment = [&](std::size_t i) {
        auto& item = work[i];
        item.mesh = build_road_segment_mesh_with_pedestrian_metadata(source, *item.segment, nullptr,
            terrain_, item.runtime, item.lod, node_cache_.find_segment_cutbacks(item.segment->id),
            segment_driveways(driveway_accesses_, item.segment->id), nullptr,
            profile ? &profile->segments[i] : nullptr);
        if (compact_retained_geometry_) item.geometry.compact(item.mesh);
    };
    if (parallel_mesh) {
        std::vector<std::function<void()>> jobs;
        jobs.reserve(page_work.size());
        for (std::size_t page = 0; page < page_work.size(); ++page) {
            jobs.emplace_back([&, page, tuning] {
                const RoadJobTuningScope tuning_scope(tuning);
                for (const auto i : page_work[page]) build_segment(i);
            });
        }
        run_road_geometry_jobs(geometry_jobs_, std::move(jobs), workers);
    }
    const auto commit_start = std::chrono::steady_clock::now();
    // All cache mutations and page insertion remain in the original order.
    // In particular, neighbouring pages may use these completed utility anchors.
    for (std::size_t i = 0; i < work.size(); ++i) {
        auto& item = work[i];
        const auto* segment = item.segment;
        const auto id = segment->id;
        const auto page_id = item.page;
        const auto old = segment_entries_.find(id);
        if (old != segment_entries_.end() && old->second.page != page_id) {
            auto old_page = page_entries_.find(old->second.page);
            if (old_page != page_entries_.end()) { old_page->second.segments.erase(id); old_page->second.dirty = true; }
        }
        if (!parallel_mesh) build_segment(i);
        auto& mesh = item.mesh;
        const auto previous_entry = segment_entries_.find(id);
        const bool has_utility_links = !mesh.utility_anchors.empty() ||
            (previous_entry != segment_entries_.end() && !previous_entry->second.mesh.utility_anchors.empty());
        auto& entry = segment_entries_[id];
        entry.mesh = std::move(mesh);
        entry.geometry = std::move(item.geometry);
        entry.page = page_id;
        entry.detail_bounds = item.bounds;
        entry.lod = item.lod;
        if (has_utility_links) {
            for (auto endpoint : {segment->from_node, segment->to_node}) {
                if (const auto owner = node_pages_.find(endpoint); owner != node_pages_.end())
                    ensure_page(owner->second).dirty = true;
            }
        }
        auto& page = ensure_page(page_id);
        page.segments.insert(id);
        page.dirty = true;
    }
    metrics_.segment_mesh_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - mesh_start).count();
    if (profile) profile->commit_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - commit_start).count();
    if (profile && !parallel_mesh) {
        for (const auto& segment : profile->segments)
            for (const auto ms : segment.stage_ms) profile->commit_ms -= ms;
    }
    dirty_.clear();
    removed_.clear();
    const auto page_start = std::chrono::steady_clock::now();
    std::vector<RoadRenderPageId> empty;
    std::vector<std::pair<PageEntry*, std::uint64_t>> rebuild_pages;
    for (auto& [id, entry] : page_entries_) {
        if (entry.segments.empty() && entry.nodes.empty()) { empty.push_back(id); continue; }
        // Allocate revisions in the legacy map traversal order, never job finish order.
        if (entry.dirty) rebuild_pages.emplace_back(&entry, next_revision_++);
    }
    const bool parallel_pages = large_update && rebuild_pages.size() >= 8;
    if (profile) profile->page_workers = parallel_pages ? workers : 1;
    if (parallel_pages) {
        std::vector<std::function<void()>> jobs;
        jobs.reserve(rebuild_pages.size());
        for (const auto [entry, revision] : rebuild_pages) {
            jobs.emplace_back([this, entry, revision, tuning] {
                const RoadJobTuningScope tuning_scope(tuning);
                rebuild_page(*entry, revision);
            });
        }
        run_road_geometry_jobs(geometry_jobs_, std::move(jobs), workers);
    } else {
        for (const auto [entry, revision] : rebuild_pages) rebuild_page(*entry, revision);
    }
    for (const auto [entry, revision] : rebuild_pages) {
        (void)revision;
        ++metrics_.rebuilt_pages;
        rebuilt_page_views_.push_back(&entry->page);
        metrics_.geometry_upload_bytes += entry->page.vertex_count() * sizeof(RoadRenderVertex) +
            entry->page.index_count() * sizeof(std::uint32_t);
    }
    if (!empty.empty()) {
        page_views_dirty_ = true;
        for (const auto id : empty) page_entries_.erase(id);
    }
    metrics_.page_rebuild_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - page_start).count();
    const auto publication_start = std::chrono::steady_clock::now();
    page_membership_changed_ = page_views_dirty_;
    publish_pages();
    metrics_.segments = segment_entries_.size();
    metrics_.pages = page_entries_.size();
    metrics_.draw_calls = metrics_.pages;
    for (const auto& [id, entry] : segment_entries_) {
        (void)id;
        const auto vertices = entry.geometry.vertex_count(entry.mesh);
        if (vertices == 0U) continue;
        const auto class_index = presentation_class_index(
            entry.mesh.presentation_metrics.road_class);
        ++metrics_.hierarchy_segments[class_index];
        metrics_.hierarchy_vertices[class_index] += vertices;
    }
    for (const auto* page : page_views_) {
        metrics_.vertices += page->vertex_count();
        metrics_.indices += page->index_count();
        metrics_.bridge_deck_vertices += page->mesh.bridge_deck_vertices;
        metrics_.pier_count += page->mesh.pier_count;
        metrics_.tunnel_portal_count += page->mesh.tunnel_portal_count;
        metrics_.guardrail_sections += page->mesh.guardrail_sections;
        metrics_.fence_sections += page->mesh.fence_sections;
        metrics_.streetlight_count += page->mesh.streetlight_count;
        metrics_.speed_sign_count += page->mesh.speed_sign_count;
        metrics_.traffic_signal_count += page->mesh.traffic_signal_count;
        metrics_.pedestrian_signal_count += page->mesh.pedestrian_signal_count;
        metrics_.bollard_count += page->mesh.bollard_count;
        metrics_.hydrant_count += page->mesh.hydrant_count;
        metrics_.curve_mirror_count += page->mesh.curve_mirror_count;
        metrics_.roadside_marking_count += page->mesh.roadside_marking_count;
        metrics_.utility_pole_count += page->mesh.utility_pole_count;
        metrics_.utility_wire_span_count += page->mesh.utility_wire_span_count;
        metrics_.covered_gutter_sections += page->mesh.covered_gutter_sections;
        metrics_.ground_equipment_count += page->mesh.ground_equipment_count;
        metrics_.cut_slope_sections += page->mesh.cut_slope_sections;
        metrics_.fill_slope_sections += page->mesh.fill_slope_sections;
        metrics_.retaining_wall_sections += page->mesh.retaining_wall_sections;
        metrics_.drainage_sections += page->mesh.drainage_sections;
        const auto used = page->vertex_count() * sizeof(RoadRenderVertex) + page->index_count() * sizeof(std::uint32_t);
        metrics_.used_bytes += used;
        metrics_.allocated_bytes += page->allocated_bytes;
    }
    metrics_.wasted_bytes = metrics_.allocated_bytes - metrics_.used_bytes;
    metrics_.fragmentation_percent = metrics_.allocated_bytes == 0U ? 0.0 :
        static_cast<double>(metrics_.wasted_bytes) * 100.0 / static_cast<double>(metrics_.allocated_bytes);
    metrics_.total_update_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - total_start).count();
    if (profile) profile->publication_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - publication_start).count();
    return metrics_;
}

std::uint8_t RoadRenderPageCache::traffic_display(transport::RoadSegmentId id,
    bool selected) const noexcept {
    if (selected) return 255U;
    if (!traffic_visible_) return 0U;
    const auto traffic = traffic_classes_.find(id);
    return traffic == traffic_classes_.end() ? 0U : traffic_display_value(traffic->second);
}

std::uint8_t RoadRenderPageCache::road_surface_value(const SegmentEntry& segment,
    std::uint8_t channel, std::uint8_t structural, std::uint8_t display) const noexcept {
    if (display != 0U) return display != 255U && channel == 1U && structural != 0U ?
        structural : display;
    if (!snow_traffic_visible_ || channel < 2U || structural == 41U) return structural;
    const auto wear = channel == 3U ? segment.snow_forward :
        channel == 4U ? segment.snow_backward : segment.snow_shared;
    // 128–143 surface, 144–159 bridge. The shader restores the normal
    // material tag before shading. Selection and diagnostic colours win.
    return wear == 0U ? structural :
        static_cast<std::uint8_t>((structural == 40U ? 144U : 128U) + wear);
}

bool RoadRenderPageCache::repack_traffic(PageEntry& entry,
    std::pair<std::size_t, std::size_t> range, transport::RoadSegmentId id,
    const SegmentEntry& segment, bool selected) const {
    bool changed = false;
    auto& page = entry.page;
    const auto display = traffic_display(id, selected);
    for (std::size_t index = range.first; index < range.first + range.second; ++index) {
        const auto structural = index < page.structural_values.size() ?
            page.structural_values[index] : std::uint8_t{0U};
        const auto channel = compact_retained_geometry_ ? entry.surface_channels[index] :
            road_surface_channel(page.mesh.vertices[index]);
        const auto value = road_surface_value(segment, channel, structural, display);
        if (page.traffic_values[index] == value) continue;
        page.traffic_values[index] = value;
        changed = true;
    }
    return changed;
}

const RoadPagedRenderMetrics& RoadRenderPageCache::update_traffic(std::span<const transport::RoadSegmentTrafficStats> statistics) {
    const auto start = std::chrono::steady_clock::now();
    metrics_.traffic_upload_bytes = 0U;
    metrics_.changed_traffic_segments = 0U;
    metrics_.dirty_traffic_pages = 0U;
    metrics_.traffic_conversion_ms = 0.0;
    metrics_.traffic_mapping_ms = 0.0;
    metrics_.traffic_dirty_detection_ms = 0.0;
    metrics_.traffic_packing_ms = 0.0;
    const auto conversion_start = std::chrono::steady_clock::now();
    struct TrafficValue {
        transport::RoadSegmentId id;
        std::uint8_t congestion;
        double forward_flow;
        double backward_flow;
    };
    std::vector<TrafficValue> values;
    values.reserve(statistics.size());
    for (const auto& stats : statistics)
        values.push_back({stats.segment_id, road_traffic_class(stats.combined_vc),
            stats.direction_a_flow, stats.direction_b_flow});
    metrics_.traffic_conversion_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - conversion_start).count();
    struct MappedTrafficValue {
        transport::RoadSegmentId segment_id = 0;
        RoadRenderPageId page_id{};
        PageEntry* page = nullptr;
        const SegmentEntry* segment = nullptr;
        std::pair<std::size_t, std::size_t> range{};
    };
    // Detect changes before resolving page/vertex maps. Most traffic classes
    // stay unchanged, especially in the normal (non-overlay) city view. Keep
    // the input order so repeated segment IDs still apply their final value.
    const auto detection_start = std::chrono::steady_clock::now();
    std::vector<transport::RoadSegmentId> changed;
    changed.reserve(values.size());
    const auto snow_wear = [](double flow, std::size_t lanes) {
        // Aggregate equivalent throughput is already smoothed by assignment.
        // Quantise the visual response to avoid uploading tiny fluctuations.
        const double per_lane = std::max(0.0, flow) / std::max(1.0, static_cast<double>(lanes));
        return static_cast<std::uint8_t>(std::lround(15.0 *
            std::sqrt(std::min(1.0, per_lane / 30.0))));
    };
    for (const auto [segment_id, value, forward_flow, backward_flow] : values) {
        const auto previous = traffic_classes_.find(segment_id);
        const bool congestion_changed = previous == traffic_classes_.end() || previous->second != value;
        if (!congestion_changed && !snow_traffic_visible_) continue;
        const auto segment = segment_entries_.find(segment_id);
        if (segment == segment_entries_.end()) continue;
        auto& entry = segment->second;
        if (snow_traffic_visible_) {
            const auto& layout = entry.mesh.presentation_metrics;
            const auto forward = snow_wear(forward_flow, layout.forward_lanes);
            const auto backward = snow_wear(backward_flow, layout.backward_lanes);
            const auto shared = snow_wear(forward_flow + backward_flow, layout.vehicle_lane_count);
            const bool snow_changed = forward != entry.snow_forward ||
                backward != entry.snow_backward || shared != entry.snow_shared;
            if (!congestion_changed && !snow_changed) continue;
            entry.snow_forward = forward;
            entry.snow_backward = backward;
            entry.snow_shared = shared;
        }
        auto page = page_entries_.find(segment->second.page);
        if (page == page_entries_.end()) continue;
        const auto range = page->second.vertex_ranges.find(segment_id);
        if (range == page->second.vertex_ranges.end()) continue;
        traffic_classes_[segment_id] = value;
        changed.push_back(segment_id);
    }
    metrics_.changed_traffic_segments = changed.size();
    metrics_.traffic_dirty_detection_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - detection_start).count();

    // Keep simulation truth warm while the normal city view is active, but do
    // not leak diagnostic congestion colours into the product presentation.
    // Enabling the traffic view later repacks the cached classes in one pass.
    if (!traffic_visible_ && !snow_traffic_visible_) {
        metrics_.traffic_packing_ms = 0.0;
        metrics_.traffic_update_ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - start).count();
        return metrics_;
    }

    const auto mapping_start = std::chrono::steady_clock::now();
    std::vector<MappedTrafficValue> mapped;
    mapped.reserve(changed.size());
    for (const auto segment_id : changed) {
        const auto& segment = segment_entries_.at(segment_id);
        auto& page = page_entries_.at(segment.page);
        mapped.push_back({segment_id, segment.page, &page, &segment,
            page.vertex_ranges.at(segment_id)});
    }
    metrics_.traffic_mapping_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - mapping_start).count();
    const auto packing_start = std::chrono::steady_clock::now();
    std::unordered_set<RoadRenderPageId, RoadRenderPageIdHash> changed_pages;
    changed_pages.reserve(std::min(changed.size(), page_entries_.size()));
    for (const auto& value : mapped) {
        if (repack_traffic(*value.page, value.range, value.segment_id, *value.segment,
            selected_ == value.segment_id)) changed_pages.insert(value.page_id);
    }
    metrics_.traffic_packing_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - packing_start).count();
    for (const auto page_id : changed_pages) {
        auto& page = page_entries_.at(page_id).page;
        page.traffic_revision = next_revision_++;
        metrics_.traffic_upload_bytes += page.traffic_values.size();
    }
    metrics_.dirty_traffic_pages = changed_pages.size();
    metrics_.traffic_update_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return metrics_;
}

bool RoadRenderPageCache::set_traffic_visible(bool visible, bool show_snow_tracks) {
    if (traffic_visible_ == visible && snow_traffic_visible_ == show_snow_tracks) return false;
    traffic_visible_ = visible;
    snow_traffic_visible_ = show_snow_tracks;
    metrics_.traffic_upload_bytes = 0U;
    metrics_.dirty_traffic_pages = 0U;

    for (auto& [page_id, entry] : page_entries_) {
        (void)page_id;
        bool changed = false;
        for (const auto& [segment_id, range] : entry.vertex_ranges) {
            changed |= repack_traffic(entry, range, segment_id,
                segment_entries_.at(segment_id), selected_ == segment_id);
        }
        if (!changed) continue;
        entry.page.traffic_revision = next_revision_++;
        metrics_.traffic_upload_bytes += entry.page.traffic_values.size();
        ++metrics_.dirty_traffic_pages;
    }
    return true;
}

const RoadPagedRenderMetrics& RoadRenderPageCache::invalidate_traffic(
    std::span<const transport::RoadSegmentId> segments) {
    std::vector<transport::RoadSegmentTrafficStats> unknown;
    unknown.reserve(segments.size());
    for (const auto segment : segments) unknown.push_back({.segment_id = segment, .combined_vc = 0.0});
    return update_traffic(unknown);
}

void RoadRenderPageCache::set_selected(std::optional<transport::RoadSegmentId> segment) {
    if (selected_ == segment) return;
    const auto recolor = [&](transport::RoadSegmentId id, bool selected) {
        const auto found = segment_entries_.find(id);
        if (found == segment_entries_.end()) return;
        auto page = page_entries_.find(found->second.page);
        if (page == page_entries_.end()) return;
        const auto range = page->second.vertex_ranges.find(id);
        if (range == page->second.vertex_ranges.end()) return;
        if (repack_traffic(page->second, range->second, id, found->second, selected))
            page->second.page.traffic_revision = next_revision_++;
    };
    if (selected_) recolor(*selected_, false);
    selected_ = segment;
    if (selected_) recolor(*selected_, true);
}

std::array<double, 3> RoadCamera::eye_position() const noexcept {
    const auto basis = camera_basis(*this);
    const double safe_center_x = std::isfinite(center_x) ? center_x : 0.0;
    const double safe_center_z = std::isfinite(center_y) ? center_y : 0.0;
    const double safe_target_height = std::isfinite(target_height) ? target_height : 0.0;
    const double safe_distance = effective_camera_distance(*this);
    return {safe_center_x - basis.forward[0] * safe_distance,
        safe_target_height - basis.forward[1] * safe_distance,
        safe_center_z - basis.forward[2] * safe_distance};
}

transport::RoadWorldPosition RoadCamera::screen_to_world(double x, double y, std::uint32_t width, std::uint32_t height) const noexcept {
    double origin[3]{}; double direction[3]{};
    screen_ray(x, y, width, height, origin, direction);
    if (std::abs(direction[1]) <= epsilon) return {center_x, center_y};
    const double t = (target_height - origin[1]) / direction[1];
    if (!std::isfinite(t) || t < 0.0) return {center_x, center_y};
    return {origin[0] + direction[0] * t, origin[2] + direction[2] * t};
}

double RoadCamera::near_clip_distance() const noexcept {
    // Forward-Z precision is dominated by the near plane. The old 0.1% orbit
    // distance left centimetre-separated facade/parcel layers sharing depth
    // values in aerial views. 0.8% remains safely behind the closest possible
    // view volume corner while yielding eight times the useful precision.
    if (safe_camera_world_height(*this) <= 32.0) return 0.1;
    return std::max(0.1, effective_camera_distance(*this) * 0.008);
}

double RoadCamera::detail_far_clip_distance() const noexcept {
    const double safe_distance = effective_camera_distance(*this);
    const double safe_height = safe_camera_world_height(*this);
    if (projection == CameraProjection::Perspective) {
        const double near_plane = near_clip_distance();
        return std::max(near_plane + 1.0,
            safe_distance + std::max(1024.0, safe_height * 16.0) * detail_distance_scale());
    }
    return std::max(-safe_height * 4.0 + 1.0, safe_distance + safe_height * 4.0);
}

double RoadCamera::far_clip_distance() const noexcept {
    const double detail = detail_far_clip_distance();
    // Keep distant relief in the projection while zooming into a street.
    // This does not enlarge road/vehicle streaming or ground-query bounds.
    return projection == CameraProjection::Perspective ? std::max(32768.0, detail) : detail;
}

std::array<float, 16> RoadCamera::clip_rows(double aspect, bool detail_frustum) const noexcept {
    const double safe_aspect = std::isfinite(aspect) && aspect > 0.0 ? aspect : 1.0;
    const double safe_height = safe_camera_world_height(*this);
    const double half_height = safe_height * 0.5;
    const double half_width = half_height * safe_aspect;
    const auto basis = camera_basis(*this);
    // Camera-relative XZ: the vertex shader subtracts camera.xz so far-from-origin
    // pans keep float precision. Simulation coordinates stay unchanged.
    const double target[3] = {0.0, target_height, 0.0};
    const auto translation = [&target](const double basis[3]) {
        return -(basis[0] * target[0] + basis[1] * target[1] + basis[2] * target[2]);
    };
    const double safe_distance = effective_camera_distance(*this);
    if (projection == CameraProjection::Perspective) {
        const double safe_vertical_fov = safe_camera_fov(*this);
        const double y_scale = 1.0 / std::tan(safe_vertical_fov * 0.5);
        const double x_scale = y_scale / safe_aspect;
        const double near_plane = near_clip_distance();
        const double far_plane = detail_frustum ? detail_far_clip_distance() : far_clip_distance();
        const double depth_scale = far_plane / (far_plane - near_plane);
        const double view_translation = translation(basis.forward) + safe_distance;
        const double depth_translation = view_translation * depth_scale -
            near_plane * far_plane / (far_plane - near_plane);
        return {static_cast<float>(basis.right[0] * x_scale), static_cast<float>(basis.right[1] * x_scale),
            static_cast<float>(basis.right[2] * x_scale), static_cast<float>(translation(basis.right) * x_scale),
            static_cast<float>(basis.up[0] * y_scale), static_cast<float>(basis.up[1] * y_scale),
            static_cast<float>(basis.up[2] * y_scale), static_cast<float>(translation(basis.up) * y_scale),
            static_cast<float>(basis.forward[0] * depth_scale), static_cast<float>(basis.forward[1] * depth_scale),
            static_cast<float>(basis.forward[2] * depth_scale), static_cast<float>(depth_translation),
            static_cast<float>(basis.forward[0]), static_cast<float>(basis.forward[1]),
            static_cast<float>(basis.forward[2]), static_cast<float>(view_translation)};
    }
    // Every world vertex previously received the same depth value (0.5), so
    // the last draw call won even when its geometry was behind another object.
    // Compute an orthographic depth from the camera-forward distance instead.
    const double near_plane = -safe_height * 4.0;
    const double far_plane = std::max(near_plane + 1.0, safe_distance + safe_height * 4.0);
    const double depth_range = far_plane - near_plane;
    const double depth_translation = translation(basis.forward) - near_plane;
    return {static_cast<float>(basis.right[0] / half_width), static_cast<float>(basis.right[1] / half_width),
        static_cast<float>(basis.right[2] / half_width), static_cast<float>(translation(basis.right) / half_width),
        static_cast<float>(basis.up[0] / half_height), static_cast<float>(basis.up[1] / half_height),
        static_cast<float>(basis.up[2] / half_height), static_cast<float>(translation(basis.up) / half_height),
        static_cast<float>(basis.forward[0] / depth_range), static_cast<float>(basis.forward[1] / depth_range),
        static_cast<float>(basis.forward[2] / depth_range), static_cast<float>(depth_translation / depth_range),
        0.0f, 0.0f, 0.0f, 1.0f};
}

void RoadCamera::screen_ray(double x, double y, std::uint32_t width, std::uint32_t height,
    double origin[3], double direction[3]) const noexcept {
    const double safe_width = width == 0U ? 1.0 : static_cast<double>(width);
    const double safe_height = height == 0U ? 1.0 : static_cast<double>(height);
    const double aspect = safe_width / safe_height;
    const double half_height = safe_camera_world_height(*this) * 0.5;
    const double half_width = half_height * aspect;
    const auto basis = camera_basis(*this);
    const double nx = (x / safe_width - 0.5) * 2.0;
    const double ny = (0.5 - y / safe_height) * 2.0;
    const auto eye = eye_position();
    if (projection == CameraProjection::Perspective) {
        const double tan_half_fov = std::tan(safe_camera_fov(*this) * 0.5);
        const double view_x = nx * tan_half_fov * aspect;
        const double view_y = ny * tan_half_fov;
        direction[0] = basis.forward[0] + basis.right[0] * view_x + basis.up[0] * view_y;
        direction[1] = basis.forward[1] + basis.right[1] * view_x + basis.up[1] * view_y;
        direction[2] = basis.forward[2] + basis.right[2] * view_x + basis.up[2] * view_y;
        const double length = std::sqrt(direction[0] * direction[0] + direction[1] * direction[1] +
            direction[2] * direction[2]);
        if (length > epsilon) {
            direction[0] /= length; direction[1] /= length; direction[2] /= length;
        }
        origin[0] = eye[0]; origin[1] = eye[1]; origin[2] = eye[2];
        return;
    }
    origin[0] = eye[0] + basis.right[0] * nx * half_width + basis.up[0] * ny * half_height;
    origin[1] = eye[1] + basis.right[1] * nx * half_width + basis.up[1] * ny * half_height;
    origin[2] = eye[2] + basis.right[2] * nx * half_width + basis.up[2] * ny * half_height;
    direction[0] = basis.forward[0]; direction[1] = basis.forward[1]; direction[2] = basis.forward[2];
}

RoadRenderMesh road_mesh_to_clip(const RoadRenderMesh& world, const RoadCamera& camera, std::uint32_t width, std::uint32_t height) {
    RoadRenderMesh result = world;
    const double aspect = height == 0U ? 1.0 : static_cast<double>(width) / static_cast<double>(height);
    const double world_width = camera.world_height * aspect;
    for (auto& vertex : result.vertices) {
        const double world_x = vertex.position[0];
        const double world_y = vertex.position[2];
        vertex.position[0] = static_cast<float>((world_x - camera.center_x) * 2.0 / world_width);
        vertex.position[1] = static_cast<float>((world_y - camera.center_y) * 2.0 / camera.world_height + static_cast<double>(vertex.position[1]) * 0.03);
        vertex.position[2] = 0.0f;
    }
    return result;
}

std::optional<transport::RoadSegmentId> pick_road_segment(const transport::RoadNetworkSource& source,
    transport::RoadWorldPosition position, double tolerance) {
    const auto candidates = source.segments_in_bounds({position.x - tolerance, position.y - tolerance},
        {position.x + tolerance, position.y + tolerance});
    double best = tolerance * tolerance;
    std::optional<transport::RoadSegmentId> result;
    for (const auto id : candidates) {
        const auto* segment = source.find_segment(id);
        if (!segment) continue;
        const auto* from = source.find_node(segment->from_node);
        const auto* to = source.find_node(segment->to_node);
        if (!from || !to) continue;
        const auto points = transport::segment_centerline(*segment, from->position, to->position);
        for (std::size_t i = 1; i < points.size(); ++i) {
            const double distance = distance_squared_to_segment(position, points[i - 1U], points[i]);
            if (distance <= best) { best = distance; result = id; }
        }
    }
    return result;
}

std::optional<transport::RoadSegmentId> pick_tunnel_road_segment(
    const transport::RoadNetworkSource& source, const terrain::TerrainHeightfield& terrain,
    transport::RoadWorldPosition position, double tolerance) {
    const auto candidates = source.segments_in_bounds({position.x - tolerance, position.y - tolerance},
        {position.x + tolerance, position.y + tolerance});
    auto best = tolerance * tolerance;
    std::optional<transport::RoadSegmentId> result;
    for (const auto id : candidates) {
        const auto* segment = source.find_segment(id);
        if (segment == nullptr) continue;
        const auto* from = source.find_node(segment->from_node);
        const auto* to = source.find_node(segment->to_node);
        if (from == nullptr || to == nullptr) continue;
        const auto points = transport::segment_centerline(*segment, from->position, to->position);
        const auto elevation = terrain::build_road_elevation_profile(terrain, source, *segment);
        const auto structure = terrain::build_road_structural_profile(
            terrain, source, *segment, elevation);
        if (!structure.complete || points.size() < 2U) continue;
        double distance_along = 0.0;
        for (std::size_t index = 1U; index < points.size(); ++index) {
            const auto& a = points[index - 1U];
            const auto& b = points[index];
            const auto dx = b.x - a.x;
            const auto dz = b.y - a.y;
            const auto length_squared = dx * dx + dz * dz;
            const auto t = length_squared <= epsilon ? 0.0 : std::clamp(
                ((position.x - a.x) * dx + (position.y - a.y) * dz) / length_squared,
                0.0, 1.0);
            const auto nearest{transport::RoadWorldPosition{a.x + dx * t, a.y + dz * t}};
            const auto square_distance = (position.x - nearest.x) * (position.x - nearest.x) +
                (position.y - nearest.y) * (position.y - nearest.y);
            const auto segment_length = std::sqrt(length_squared);
            if (square_distance <= best && structure_at(structure,
                distance_along + segment_length * t) == transport::RoadStructuralType::Tunnel) {
                best = square_distance;
                result = id;
            }
            distance_along += segment_length;
        }
    }
    return result;
}

std::array<float, 20> camera_root_constants(const RoadCamera& camera, double aspect, bool detail_frustum) noexcept {
    const auto rows = camera.clip_rows(aspect, detail_frustum);
    std::array<float, 20> constants{};
    for (std::size_t index = 0; index < 16; ++index) constants[index] = rows[index];
    constants[16] = static_cast<float>(std::isfinite(camera.center_x) ? camera.center_x : 0.0);
    constants[17] = static_cast<float>(std::isfinite(camera.center_y) ? camera.center_y : 0.0);
    constants[18] = static_cast<float>(std::isfinite(camera.world_height) ? camera.world_height : 16.0);
    return constants;
}

void sanitize_camera(RoadCamera& camera, double minimum_world_height, double maximum_world_height) noexcept {
    if (!std::isfinite(minimum_world_height) || minimum_world_height <= 0.0) minimum_world_height = 2.0;
    if (!std::isfinite(maximum_world_height) || maximum_world_height < minimum_world_height) maximum_world_height = 250000.0;
    camera.center_x = std::isfinite(camera.center_x) ? camera.center_x : 0.0;
    camera.center_y = std::isfinite(camera.center_y) ? camera.center_y : 0.0;
    camera.world_height = std::clamp(std::isfinite(camera.world_height) ? camera.world_height : minimum_world_height, minimum_world_height, maximum_world_height);
    camera.yaw = std::isfinite(camera.yaw) ? std::remainder(camera.yaw, 6.2831853071795864769) : 0.0;
    camera.pitch = std::clamp(std::isfinite(camera.pitch) ? camera.pitch : 0.72,
        road_camera_minimum_pitch, camera.allow_capture_upward_pitch ? std::numbers::pi : camera.allow_horizon ?
            road_camera_horizon_maximum_pitch :
                road_camera_maximum_pitch_for_world_height(camera.world_height));
    camera.target_height = std::isfinite(camera.target_height) ? camera.target_height : 0.0;
    if (camera.projection != CameraProjection::Perspective && camera.projection != CameraProjection::Orthographic) {
        camera.projection = CameraProjection::Perspective;
    }
    camera.vertical_fov = std::clamp(std::isfinite(camera.vertical_fov) ? camera.vertical_fov :
        road_camera_default_vertical_fov, minimum_vertical_fov,
        camera.allow_horizon ? horizon_maximum_vertical_fov : maximum_vertical_fov);
    if (camera.projection == CameraProjection::Perspective) {
        camera.distance = perspective_distance(camera.world_height, camera.vertical_fov);
    } else {
        camera.distance = std::clamp(std::isfinite(camera.distance) ? camera.distance : camera.world_height,
            minimum_world_height * 1.5, maximum_world_height * 2.0);
    }
}

void orbit_camera(RoadCamera& camera, double yaw_delta, double pitch_delta) noexcept {
    camera.allow_horizon = true;
    camera.yaw = std::remainder((std::isfinite(camera.yaw) ? camera.yaw : 0.0) +
        (std::isfinite(yaw_delta) ? yaw_delta : 0.0), 6.2831853071795864769);
    camera.pitch = std::clamp((std::isfinite(camera.pitch) ? camera.pitch : 0.72) +
        (std::isfinite(pitch_delta) ? pitch_delta : 0.0),
        road_camera_minimum_pitch, road_camera_horizon_maximum_pitch);
}

double road_camera_maximum_pitch_for_world_height(double world_height) noexcept {
    // Low compositions are useful while reading streets and buildings, but at
    // regional scale their ground footprint grows faster than the bounded
    // overview surface.  Ease back to the former safe limit only while zooming
    // through City/Metropolitan scale.
    constexpr double taper_start = 12'000.0;
    constexpr double taper_end = 50'000.0;
    const auto safe_height = std::isfinite(world_height) ? world_height : taper_end;
    const auto linear = std::clamp((safe_height - taper_start) /
        (taper_end - taper_start), 0.0, 1.0);
    const auto eased = linear * linear * (3.0 - 2.0 * linear);
    return road_camera_maximum_pitch +
        (road_camera_distant_maximum_pitch - road_camera_maximum_pitch) * eased;
}

namespace {
constexpr std::size_t pedestrian_obstacle_cache_capacity=64U;
constexpr std::size_t pedestrian_obstacle_limit=2048U;
constexpr std::size_t pedestrian_mesh_vertex_limit=200000U;
constexpr std::uint32_t physical_road_prop_flags=RoadRenderGuardrail|RoadRenderPedestrianFence|
    RoadRenderStreetLight|RoadRenderTrafficSignal|RoadRenderRoadsideProp;

bool fit_pedestrian_obstacle(RoadPedestrianObstacle& obstacle,
    std::vector<std::array<double,2>>& points) {
    std::sort(points.begin(),points.end());points.erase(std::unique(points.begin(),points.end()),points.end());
    if(points.empty())return false;
    if(points.size()==1U) {
        obstacle.center_x=points.front()[0];obstacle.center_z=points.front()[1];
        obstacle.width=obstacle.depth=.001;return true;
    }
    const auto cross=[](const auto& a,const auto& b,const auto& c) {
        return (b[0]-a[0])*(c[1]-a[1])-(b[1]-a[1])*(c[0]-a[0]);
    };
    std::vector<std::array<double,2>> hull(points.size()*2U);std::size_t count=0;
    for(const auto p:points) {
        while(count>=2U && cross(hull[count-2U],hull[count-1U],p)<=0.)--count;
        hull[count++]=p;
    }
    const auto lower=count+1U;
    for(std::size_t i=points.size()-1U;i>0U;--i) {
        const auto p=points[i-1U];
        while(count>=lower && cross(hull[count-2U],hull[count-1U],p)<=0.)--count;
        hull[count++]=p;
    }
    hull.resize(count-1U);
    if(hull.size()>256U)return false;
    const auto origin=hull.front();double best=std::numeric_limits<double>::infinity();
    for(std::size_t i=0;i<hull.size();++i) {
        const auto a=hull[i],b=hull[(i+1U)%hull.size()];
        const double length=std::hypot(b[0]-a[0],b[1]-a[1]);if(length<=1.e-12)continue;
        const double c=(b[0]-a[0])/length,s=(b[1]-a[1])/length;
        double lo_u=0.,hi_u=0.,lo_v=0.,hi_v=0.;
        for(const auto p:hull) {
            const double x=p[0]-origin[0],z=p[1]-origin[1],u=x*c+z*s,v=-x*s+z*c;
            lo_u=std::min(lo_u,u);hi_u=std::max(hi_u,u);lo_v=std::min(lo_v,v);hi_v=std::max(hi_v,v);
        }
        const double area=(hi_u-lo_u)*(hi_v-lo_v);if(area>=best)continue;
        best=area;const double u=(lo_u+hi_u)*.5,v=(lo_v+hi_v)*.5;
        obstacle.center_x=origin[0]+c*u-s*v;obstacle.center_z=origin[1]+s*u+c*v;
        obstacle.width=std::max(.001,hi_u-lo_u+1.e-5);obstacle.depth=std::max(.001,hi_v-lo_v+1.e-5);
        obstacle.rotation=std::atan2(s,c);
    }
    return std::isfinite(best);
}

bool collect_pedestrian_obstacles(const RoadRenderMesh& mesh,RoadPedestrianObstacles& result) {
    if(mesh.vertices.size()>pedestrian_mesh_vertex_limit || mesh.indices.size()>1200000U || mesh.indices.size()%3U)return false;
    result.source_vertices+=mesh.vertices.size();
    if(result.source_vertices>pedestrian_mesh_vertex_limit*2U)return false;
    std::vector<std::uint32_t> parents(mesh.vertices.size());std::iota(parents.begin(),parents.end(),0U);
    const auto root=[&](std::uint32_t id) {
        while(parents[id]!=id){parents[id]=parents[parents[id]];id=parents[id];}return id;
    };
    for(std::size_t i=0;i<mesh.indices.size();i+=3U) {
        const auto a=mesh.indices[i],b=mesh.indices[i+1],c=mesh.indices[i+2];
        if(a>=mesh.vertices.size()||b>=mesh.vertices.size()||c>=mesh.vertices.size())return false;
        if(!(mesh.vertices[a].road_flags&physical_road_prop_flags) ||
            !(mesh.vertices[b].road_flags&physical_road_prop_flags) || !(mesh.vertices[c].road_flags&physical_road_prop_flags))continue;
        parents[root(b)]=root(a);parents[root(c)]=root(a);
    }
    std::unordered_map<std::uint32_t,std::size_t> components;
    const auto first_obstacle=result.obstacles.size();
    std::vector<std::vector<std::array<double,2>>> projected;
    for(std::uint32_t i=0;i<mesh.vertices.size();++i) {
        const auto& vertex=mesh.vertices[i];if(!(vertex.road_flags&physical_road_prop_flags))continue;
        if(!std::isfinite(vertex.position[0])||!std::isfinite(vertex.position[1])||!std::isfinite(vertex.position[2]))return false;
        const auto [entry,inserted]=components.try_emplace(root(i),result.obstacles.size());
        if(inserted) {
            if(result.obstacles.size()>=pedestrian_obstacle_limit)return false;
            RoadPedestrianObstacle obstacle;
            for(unsigned axis=0;axis<3;++axis)obstacle.minimum[axis]=obstacle.maximum[axis]=vertex.position[axis];
            result.obstacles.push_back(obstacle);projected.emplace_back();
        } else for(unsigned axis=0;axis<3;++axis) {
            auto& obstacle=result.obstacles[entry->second];
            obstacle.minimum[axis]=std::min(obstacle.minimum[axis],double(vertex.position[axis]));
            obstacle.maximum[axis]=std::max(obstacle.maximum[axis],double(vertex.position[axis]));
        }
        projected[entry->second-first_obstacle].push_back({vertex.position[0],vertex.position[2]});
    }
    for(std::size_t i=0;i<projected.size();++i)
        if(!fit_pedestrian_obstacle(result.obstacles[first_obstacle+i],projected[i]))return false;
    return true;
}
void pedestrian_hash(std::uint64_t& hash,std::uint64_t part){hash^=part;hash*=1099511628211ULL;}
void pedestrian_hash_double(std::uint64_t& hash,double part){pedestrian_hash(hash,std::bit_cast<std::uint64_t>(part));}
}

RoadPedestrianObstacles query_road_pedestrian_obstacles(const transport::RoadNetworkSource& source,
    const transport::RoadSourceSegment& segment,const terrain::TerrainHeightfield* terrain,
    std::span<const transport::RoadSegmentCorridorBinding> bindings,std::span<const RoadDrivewayAccess> driveways) {
    // Never satisfy a detached/stale copy from an ID-only cache hit.
    if(source.find_segment(segment.id)!=&segment)return {};
    using Key=std::array<std::uint64_t,7>;
    struct Entry{Key key{};RoadPedestrianObstacles value;};
    // Only physical metadata survives the call. No mesh/page/source pointers
    // are retained, so deletion, new worlds and eviction cannot dangle assets.
    static thread_local std::vector<Entry> cache;
    std::uint64_t binding_hash=1469598103934665603ULL,driveway_hash=binding_hash,terrain_hash=binding_hash;
    for(const auto& binding:bindings){pedestrian_hash(binding_hash,binding.segment_id);pedestrian_hash(binding_hash,binding.runtime?binding.runtime->content_hash:0);}
    for(const auto& driveway:driveways)if(driveway.segment_id==segment.id) {
        pedestrian_hash(driveway_hash,driveway.segment_id);pedestrian_hash_double(driveway_hash,driveway.center.x);
        pedestrian_hash_double(driveway_hash,driveway.center.y);pedestrian_hash_double(driveway_hash,driveway.width);
    }
    if(terrain) {
        const auto& config=terrain->config();pedestrian_hash(terrain_hash,terrain->render_revision());
        pedestrian_hash(terrain_hash,reinterpret_cast<std::uintptr_t>(terrain));
        pedestrian_hash(terrain_hash,static_cast<std::uint64_t>(config.fixture));pedestrian_hash(terrain_hash,config.seed);
        pedestrian_hash(terrain_hash,config.generator_version);pedestrian_hash_double(terrain_hash,config.amplitude);
        pedestrian_hash_double(terrain_hash,config.frequency);pedestrian_hash_double(terrain_hash,config.water_level);
        pedestrian_hash_double(terrain_hash,config.sample_spacing);pedestrian_hash(terrain_hash,config.resolution);
    }
    const Key key{source.change_stamp(),segment.id,terrain_hash,binding_hash,driveway_hash,city_detail_tuning_revision(),2U};
    for(const auto& entry:cache)if(entry.key==key){auto result=entry.value;result.cache_hit=true;return result;}
    RoadPedestrianObstacles result;
    const auto remember=[&]() {
        if(cache.size()>=pedestrian_obstacle_cache_capacity)cache.erase(cache.begin());
        cache.push_back({key,result});return result;
    };
    const auto* from=source.find_node(segment.from_node);const auto* to=source.find_node(segment.to_node);
    if(!terrain || !from || !to || source.find_segment(segment.id)!=&segment ||
        source.node_degree(segment.from_node)>8U || source.node_degree(segment.to_node)>8U || segment.geometry.size()>256U)return remember();
    const auto points=transport::segment_centerline(segment,from->position,to->position);
    const double length=transport::polyline_length(points);
    if(points.size()>256U || !std::isfinite(length) || length<=0. || length>512.)return remember();
    RoadCorridorRuntimeMap runtime_map;
    for(const auto& binding:bindings) {
        if(!binding.runtime || !binding.runtime->content_hash || binding.runtime->domain!=corridor::CorridorDomain::Road)return remember();
        runtime_map.emplace(binding.segment_id,binding.runtime);
    }
    RoadSegmentCutbacks cutbacks;
    for(const auto* node:{from,to}) {
        const auto junction=build_road_junction_geometry(source,*node,terrain,&runtime_map,CorridorRenderLod::Near);
        if(!collect_pedestrian_obstacles(junction.mesh,result))return remember();
        for(const auto& approach:junction.approaches)if(approach.segment_id==segment.id) {
            if(approach.at_from_node)cutbacks.from=approach.cutback;else cutbacks.to=approach.cutback;
        }
    }
    const auto binding=runtime_map.find(segment.id);
    std::vector<RoadDrivewayAccess> selected_driveways;
    for(const auto& driveway:driveways)if(driveway.segment_id==segment.id)selected_driveways.push_back(driveway);
    if(selected_driveways.size()>128U)return remember();
    const auto mesh=build_road_segment_mesh_with_pedestrian_metadata(source,segment,nullptr,terrain,
        binding==runtime_map.end()?nullptr:binding->second,CorridorRenderLod::Near,&cutbacks,selected_driveways,&result.driveway_ramps);
    if(mesh.vertices.empty() || !collect_pedestrian_obstacles(mesh,result))return remember();
    result.minimum_station_metres=cutbacks.from?cutbacks.from->distance:0.;
    result.maximum_station_metres=length-(cutbacks.to?cutbacks.to->distance:0.);
    result.complete=result.maximum_station_metres>result.minimum_station_metres;
    return remember();
}

} // namespace metroplex::graphics
