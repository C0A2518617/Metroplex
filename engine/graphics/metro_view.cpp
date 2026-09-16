#include "engine/graphics/metro_view.h"
#include "engine/terrain/hachiyo_region.h"
#include "engine/graphics/rail_render.h"

#include "engine/terrain/hydrology.h"
#include "engine/terrain/terrain_material.h"
#include "engine/terrain/water_geography.h"
#include "engine/transport/road_geometry.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <vector>

namespace metroplex::graphics {
namespace {

std::uint64_t mix_u64(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash;
}

bool major_road_profile(transport::RoadProfile profile) noexcept {
    return profile == transport::RoadProfile::Arterial || profile == transport::RoadProfile::HighCapacity ||
        profile == transport::RoadProfile::Collector;
}

bool point_in_bounds(double x, double z, const RoadRenderBounds& bounds) noexcept {
    return std::isfinite(x) && std::isfinite(z) && metro_bounds_valid(bounds) &&
        x >= bounds.minimum_x && x <= bounds.maximum_x &&
        z >= bounds.minimum_y && z <= bounds.maximum_y;
}

bool clip_segment_to_bounds(double x0, double z0, double x1, double z1,
    const RoadRenderBounds& bounds, double& first_t, double& last_t) noexcept {
    first_t = 0.0;
    last_t = 1.0;
    if (!std::isfinite(x0) || !std::isfinite(z0) || !std::isfinite(x1) || !std::isfinite(z1) ||
        !metro_bounds_valid(bounds)) return false;
    const double dx = x1 - x0;
    const double dz = z1 - z0;
    const auto clip = [&first_t, &last_t](double p, double q) noexcept {
        if (std::abs(p) <= 1.0e-12) return q >= 0.0;
        const double ratio = q / p;
        if (p < 0.0) first_t = std::max(first_t, ratio);
        else last_t = std::min(last_t, ratio);
        return first_t <= last_t;
    };
    return clip(-dx, x0 - bounds.minimum_x) &&
        clip(dx, bounds.maximum_x - x0) &&
        clip(-dz, z0 - bounds.minimum_y) &&
        clip(dz, bounds.maximum_y - z0);
}

void append_ribbon(RoadRenderMesh& mesh, double x0, double z0, double y0, double x1, double z1, double y1,
    double half_width, std::uint8_t traffic, double layer_offset) {
    const double dx = x1 - x0;
    const double dz = z1 - z0;
    const double length = std::hypot(dx, dz);
    if (!(length > 1.0e-6) || !(half_width > 0.0) || !std::isfinite(x0) || !std::isfinite(z0) ||
        !std::isfinite(x1) || !std::isfinite(z1)) return;
    const double nx = -dz / length * half_width;
    const double nz = dx / length * half_width;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    const float y0f = static_cast<float>(y0 + layer_offset);
    const float y1f = static_cast<float>(y1 + layer_offset);
    mesh.vertices.push_back({{static_cast<float>(x0 - nx), y0f, static_cast<float>(z0 - nz)}, {}});
    mesh.vertices.push_back({{static_cast<float>(x0 + nx), y0f, static_cast<float>(z0 + nz)}, {}});
    mesh.vertices.push_back({{static_cast<float>(x1 + nx), y1f, static_cast<float>(z1 + nz)}, {}});
    mesh.vertices.push_back({{static_cast<float>(x1 - nx), y1f, static_cast<float>(z1 - nz)}, {}});
    mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    mesh.structural_values.insert(mesh.structural_values.end(), 4U, traffic);
}

struct OverviewWaterRibbonPoint {
    double x = 0.0;
    double z = 0.0;
    double y = 0.0;
    double width = 0.0;
};

std::size_t append_water_strip(TerrainRenderMesh& mesh, std::vector<std::uint8_t>& visual,
    std::span<const OverviewWaterRibbonPoint> points, const terrain::TerrainHeightfield& heightfield) {
    if (points.size() < 2U) return 0U;
    for (std::size_t index = 0U; index < points.size(); ++index) {
        const auto& point = points[index];
        const auto& previous = points[index == 0U ? index : index - 1U];
        const auto& next = points[index + 1U < points.size() ? index + 1U : index];
        if (!std::isfinite(point.x) || !std::isfinite(point.z) || !std::isfinite(point.y) ||
            !(point.width > 0.0) ||
            std::hypot(next.x - previous.x, next.z - previous.z) <= 1.0e-6) return 0U;
    }
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    // Points arrive at the resident +0.02 m water level. Move this fallback to
    // the public overview offset so detailed water wins depth in overlap.
    constexpr float layer = static_cast<float>(metro_overview_water_surface_offset_m - 0.02);
    const auto water_visual = terrain::pack_terrain_visual(
        true, terrain::WaterBodyType::River, 0.0F, 0.5F);
    constexpr std::uint32_t cross_sections = 16U;
    for (std::size_t index = 0U; index < points.size(); ++index) {
        const auto& point = points[index];
        const auto& previous = points[index == 0U ? index : index - 1U];
        const auto& next = points[index + 1U < points.size() ? index + 1U : index];
        const double tangent_x = next.x - previous.x;
        const double tangent_z = next.z - previous.z;
        const double length = std::hypot(tangent_x, tangent_z);
        const double normal_x = -tangent_z / length;
        const double normal_z = tangent_x / length;
        const double half_width = point.width * 0.5;
        const float y = static_cast<float>(point.y) + layer;
        for (std::uint32_t cross = 0U; cross <= cross_sections; ++cross) {
            // Cosine spacing gives shallow shelves more samples than the deep centre.
            const double lateral = std::cos(std::numbers::pi * cross / cross_sections);
            const double x = point.x + normal_x * half_width * lateral;
            const double z = point.z + normal_z * half_width * lateral;
            const auto depth = static_cast<float>(std::max(0.0,
                point.y - heightfield.sample_render_height(x, z)));
            mesh.vertices.push_back({{static_cast<float>(x), y, static_cast<float>(z)},
                {0.0F, 1.0F, 0.0F}, depth});
            visual.push_back(water_visual);
        }
    }
    for (std::uint32_t index = 0U; index + 1U < points.size(); ++index) {
        for (std::uint32_t cross = 0U; cross < cross_sections; ++cross) {
            const auto first = base + index * (cross_sections + 1U) + cross;
            const auto second = first + cross_sections + 1U;
            mesh.indices.insert(mesh.indices.end(), {first, second, first + 1U,
                first + 1U, second, second + 1U});
        }
    }
    return points.size() - 1U;
}

std::size_t append_lake_disc(TerrainRenderMesh& mesh, std::vector<std::uint8_t>& visual,
    const terrain::TerrainAuthoredLake& lake, double draw_height,
    std::uint32_t segment_count, const terrain::TerrainHeightfield& heightfield) {
    if (!std::isfinite(lake.world_x) || !std::isfinite(lake.world_z) ||
        !std::isfinite(lake.major_radius) || !std::isfinite(lake.minor_radius) ||
        !std::isfinite(lake.rotation) || !std::isfinite(draw_height) ||
        lake.major_radius <= 0.0 || lake.minor_radius <= 0.0 || segment_count < 12U) return 0U;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    // draw_height includes the resident +0.02 m offset; lakes follow the same
    // below-detail contract as river ribbons.
    const float y = static_cast<float>(draw_height +
        metro_overview_water_surface_offset_m - 0.02);
    const auto water_visual = terrain::pack_terrain_visual(
        true, terrain::WaterBodyType::Lake, 0.0F, 0.5F);
    mesh.vertices.push_back({{static_cast<float>(lake.world_x), y,
        static_cast<float>(lake.world_z)}, {0.0F, 1.0F, 0.0F},
        static_cast<float>(std::max(0.0, draw_height -
            heightfield.sample_render_height(lake.world_x, lake.world_z)))});
    visual.push_back(water_visual);
    const double cosine = std::cos(lake.rotation);
    const double sine = std::sin(lake.rotation);
    constexpr std::uint32_t rings = 24U;
    for (std::uint32_t ring = 1U; ring <= rings; ++ring) {
      const double radius = std::sin(std::numbers::pi * 0.5 * ring / rings);
      for (std::uint32_t segment = 0U; segment < segment_count; ++segment) {
        const double angle = std::numbers::pi * 2.0 *
            static_cast<double>(segment) / static_cast<double>(segment_count);
        const double local_x = std::cos(angle) * lake.major_radius * radius;
        const double local_z = std::sin(angle) * lake.minor_radius * radius;
        const double x = lake.world_x + local_x * cosine - local_z * sine;
        const double z = lake.world_z + local_x * sine + local_z * cosine;
        mesh.vertices.push_back({{static_cast<float>(x), y, static_cast<float>(z)},
            {0.0F, 1.0F, 0.0F}, static_cast<float>(std::max(0.0,
                draw_height - heightfield.sample_render_height(x, z)))});
        visual.push_back(water_visual);
      }
      for (std::uint32_t segment = 0U; segment < segment_count; ++segment) {
        const auto first = base + 1U + (ring - 1U) * segment_count + segment;
        const auto second = base + 1U + (ring - 1U) * segment_count + (segment + 1U) % segment_count;
        // X/Z angles advance counter-clockwise when viewed from above. D3D's
        // terrain pass expects the opposite index order for an upward-facing
        // triangle; the previous order made the map-scale lake disappear
        // under back-face culling even though its metrics were non-zero.
        if (ring == 1U) mesh.indices.insert(mesh.indices.end(), {base, second, first});
        else {
            const auto inner_first = first - segment_count;
            const auto inner_second = second - segment_count;
            mesh.indices.insert(mesh.indices.end(), {inner_first, second, first,
                inner_first, inner_second, second});
        }
      }
    }
    return segment_count * (2U * rings - 1U);
}

void append_marker(RoadRenderMesh& mesh, double x, double z, double y, double half_size,
    std::uint8_t traffic, double layer_offset) {
    if (!std::isfinite(x) || !std::isfinite(z) || !(half_size > 0.0)) return;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    const float left = static_cast<float>(x - half_size);
    const float right = static_cast<float>(x + half_size);
    const float top = static_cast<float>(z - half_size);
    const float bottom = static_cast<float>(z + half_size);
    const float yf = static_cast<float>(y + layer_offset);
    mesh.vertices.push_back({{left, yf, top}, {}});
    mesh.vertices.push_back({{right, yf, top}, {}});
    mesh.vertices.push_back({{right, yf, bottom}, {}});
    mesh.vertices.push_back({{left, yf, bottom}, {}});
    mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    mesh.structural_values.insert(mesh.structural_values.end(), 4U, traffic);
}

void append_structure_box(RoadRenderMesh& mesh, const MetroOverviewStructure& structure,
    double base_y, double minimum_footprint, std::uint8_t visual) {
    if (!std::isfinite(structure.center_x) || !std::isfinite(structure.center_z) ||
        !std::isfinite(structure.rotation) || !std::isfinite(base_y)) return;
    const double width = std::max(minimum_footprint, structure.width);
    const double depth = std::max(minimum_footprint, structure.depth);
    const double height = std::clamp(structure.height, 2.5, 420.0);
    if (!(width > 0.0) || !(depth > 0.0)) return;
    const double c = std::cos(structure.rotation);
    const double s = std::sin(structure.rotation);
    const auto corner = [&](double local_x, double local_z, double y) {
        RoadRenderVertex vertex{};
        vertex.position[0] = static_cast<float>(
            structure.center_x + local_x * c - local_z * s);
        vertex.position[1] = static_cast<float>(y);
        vertex.position[2] = static_cast<float>(
            structure.center_z + local_x * s + local_z * c);
        vertex.asset_material = static_cast<std::uint32_t>(
            structure.visual_seed ^ (structure.visual_seed >> 32U));
        return vertex;
    };
    const double half_width = width * 0.5;
    const double half_depth = depth * 0.5;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.vertices.push_back(corner(-half_width, -half_depth, base_y));
    mesh.vertices.push_back(corner( half_width, -half_depth, base_y));
    mesh.vertices.push_back(corner( half_width,  half_depth, base_y));
    mesh.vertices.push_back(corner(-half_width,  half_depth, base_y));
    mesh.vertices.push_back(corner(-half_width, -half_depth, base_y + height));
    mesh.vertices.push_back(corner( half_width, -half_depth, base_y + height));
    mesh.vertices.push_back(corner( half_width,  half_depth, base_y + height));
    mesh.vertices.push_back(corner(-half_width,  half_depth, base_y + height));
    constexpr std::array<std::uint32_t, 36U> box_indices{
        0U, 2U, 1U, 0U, 3U, 2U,
        4U, 5U, 6U, 4U, 6U, 7U,
        0U, 1U, 5U, 0U, 5U, 4U,
        1U, 2U, 6U, 1U, 6U, 5U,
        2U, 3U, 7U, 2U, 7U, 6U,
        3U, 0U, 4U, 3U, 4U, 7U};
    for (const auto index : box_indices) mesh.indices.push_back(base + index);
    mesh.structural_values.insert(mesh.structural_values.end(), 8U, visual);
}

void append_horizon_curtain_segment(TerrainRenderMesh& mesh, std::vector<std::uint8_t>& visual,
    std::uint32_t first, std::uint32_t second, float normal_x, float normal_z, float depth) {
    const auto first_top = mesh.vertices[first];
    const auto second_top = mesh.vertices[second];
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.vertices.push_back({{first_top.position[0], first_top.position[1], first_top.position[2]},
        {normal_x, 0.0F, normal_z}});
    mesh.vertices.push_back({{second_top.position[0], second_top.position[1], second_top.position[2]},
        {normal_x, 0.0F, normal_z}});
    mesh.vertices.push_back({{first_top.position[0], first_top.position[1] - depth, first_top.position[2]},
        {normal_x, 0.0F, normal_z}});
    mesh.vertices.push_back({{second_top.position[0], second_top.position[1] - depth, second_top.position[2]},
        {normal_x, 0.0F, normal_z}});
    visual.insert(visual.end(), {visual[first], visual[second], visual[first], visual[second]});

    // Emit both windings. The camera is inside the overview rectangle, while
    // debug/map cameras may inspect it from outside; neither view may expose
    // the finite edge when back-face culling is enabled.
    mesh.indices.insert(mesh.indices.end(), {
        base, base + 2U, base + 1U, base + 1U, base + 2U, base + 3U,
        base + 1U, base + 2U, base, base + 3U, base + 2U, base + 1U});
}

double maximum_ground_footprint_span_per_world_height(double aspect) noexcept {
    const double safe_aspect = std::isfinite(aspect) && aspect > 0.0 ? aspect : 1.0;
    const double tan_half_fov = std::tan(road_camera_default_vertical_fov * 0.5);
    const double distance = 1.0 / (2.0 * tan_half_fov);
    const double sin_pitch = std::sin(road_camera_distant_maximum_pitch);
    const double cos_pitch = std::cos(road_camera_distant_maximum_pitch);
    std::array<transport::RoadWorldPosition, 4> corners{};
    std::size_t index = 0U;
    for (const double ny : {-1.0, 1.0}) {
        for (const double nx : {-1.0, 1.0}) {
            const double denominator = cos_pitch - sin_pitch * ny * tan_half_fov;
            if (!(denominator > 1.0e-9)) return std::numeric_limits<double>::infinity();
            const double ray_distance = cos_pitch * distance / denominator;
            corners[index++] = {
                ray_distance * nx * tan_half_fov * safe_aspect,
                -sin_pitch * distance + ray_distance * (sin_pitch + cos_pitch * ny * tan_half_fov)};
        }
    }
    double maximum_span = 0.0;
    for (const auto& first : corners) {
        for (const auto& second : corners) {
            maximum_span = std::max(maximum_span, std::hypot(first.x - second.x, first.y - second.y));
        }
    }
    return maximum_span;
}

} // namespace

double visible_world_width(double world_height, double aspect) noexcept {
    if (!std::isfinite(world_height) || world_height <= 0.0) return 0.0;
    const double safe_aspect = std::isfinite(aspect) && aspect > 0.0 ? aspect : 1.0;
    return world_height * safe_aspect;
}

double world_height_for_visible_width(double visible_width, double aspect) noexcept {
    if (!std::isfinite(visible_width) || visible_width <= 0.0) return 2.0;
    const double safe_aspect = std::isfinite(aspect) && aspect > 0.0 ? aspect : 1.0;
    return visible_width / safe_aspect;
}

double metro_maximum_world_height(double aspect) noexcept {
    const double requested_height = world_height_for_visible_width(metro_minimum_visible_width_m, aspect);
    const double footprint_span = maximum_ground_footprint_span_per_world_height(aspect);
    const double extent_margin = metro_overview_extent_m * metro_overview_extent_margin_ratio;
    const double center_snap = metro_overview_extent_m * metro_overview_center_snap_ratio;
    const double fixed_margin_limit = footprint_span > 0.0 && std::isfinite(footprint_span) ?
        (metro_overview_extent_m - extent_margin * 2.0 - center_snap) / footprint_span : 2.0;
    const double camera_margin_limit = footprint_span > 0.0 && std::isfinite(footprint_span) ?
        (metro_overview_extent_m - center_snap) /
            (footprint_span + metro_overview_camera_margin_ratio * 2.0) : 2.0;
    const double coverage_height = std::max(2.0,
        std::min(fixed_margin_limit, camera_margin_limit) * (1.0 - 1.0e-9));
    return std::max(2.0, std::min(requested_height, coverage_height));
}

MetroZoomBand metro_zoom_band(double world_height, double aspect) noexcept {
    const auto width = visible_world_width(world_height, aspect);
    if (!(width > 0.0)) return MetroZoomBand::Close;
    if (width >= 50000.0) return MetroZoomBand::Metropolitan;
    if (width >= 15000.0) return MetroZoomBand::City;
    if (width >= 3000.0) return MetroZoomBand::District;
    if (width >= 500.0) return MetroZoomBand::Block;
    return MetroZoomBand::Close;
}

const char* metro_zoom_band_name(MetroZoomBand band) noexcept {
    switch (band) {
    case MetroZoomBand::Block: return "BLOCK";
    case MetroZoomBand::District: return "DISTRICT";
    case MetroZoomBand::City: return "CITY";
    case MetroZoomBand::Metropolitan: return "METRO";
    default: return "CLOSE";
    }
}

bool metro_draw_detailed_terrain(MetroZoomBand band) noexcept {
    return band <= MetroZoomBand::District;
}

bool metro_draw_detailed_water(MetroZoomBand band) noexcept {
    // Water pages are generated at the resident heightfield resolution. Once
    // the camera footprint grows past Close, those pages cover only the local
    // detail island while the overview supplies the rest of the river/coast.
    // Drawing both exposes the resident-page outline because their shoreline
    // tessellation densities differ. Detailed terrain still carries the same
    // water classification/material in the overlap bands.
    return band == MetroZoomBand::Close;
}

bool metro_draw_buildings(MetroZoomBand band, bool overview_covers_view) noexcept {
    return band <= MetroZoomBand::Block || !overview_covers_view;
}

bool metro_draw_local_roads(MetroZoomBand band) noexcept {
    return band <= MetroZoomBand::District;
}

bool metro_draw_overview(MetroZoomBand band) noexcept {
    (void)band;
    return true;
}

bool metro_draw_overview_overlay(MetroZoomBand band) noexcept {
    // Ground coverage is permanent, but coarse symbolic buildings are not.
    // A horizon-expanded or retained Metro mesh may contain 70 m-wide boxes;
    // drawing those over a close camera creates giant blocks behind the city.
    return !metro_draw_buildings(band);
}

double metro_overview_extent(MetroZoomBand band) noexcept {
    switch (band) {
    case MetroZoomBand::Close: return 8192.0;
    case MetroZoomBand::Block: return 16384.0;
    case MetroZoomBand::District: return 32768.0;
    case MetroZoomBand::City: return 131072.0;
    case MetroZoomBand::Metropolitan: return metro_overview_extent_m;
    }
    return 8192.0;
}

transport::RoadWorldPosition metro_overview_center(double camera_x, double camera_z, MetroZoomBand band) noexcept {
    if (!std::isfinite(camera_x)) camera_x = 0.0;
    if (!std::isfinite(camera_z)) camera_z = 0.0;
    const double snap = metro_overview_extent(band) * 0.25;
    return {std::round(camera_x / snap) * snap, std::round(camera_z / snap) * snap};
}

MetroGroundFootprint metro_camera_ground_footprint(const RoadCamera& camera, std::uint32_t viewport_width,
    std::uint32_t viewport_height, double target_plane_y, bool include_landscape_horizon) noexcept {
    MetroGroundFootprint result;
    if (viewport_width == 0U || viewport_height == 0U || !std::isfinite(target_plane_y)) return result;
    const std::array<std::array<double, 2>, 4> viewport_corners{{
        {0.0, 0.0}, {static_cast<double>(viewport_width), 0.0},
        {static_cast<double>(viewport_width), static_cast<double>(viewport_height)},
        {0.0, static_cast<double>(viewport_height)}}};
    RoadRenderBounds bounds{std::numeric_limits<double>::max(), std::numeric_limits<double>::max(),
        std::numeric_limits<double>::lowest(), std::numeric_limits<double>::lowest()};
    // An infinite ray/plane intersection tends to infinity at the horizon,
    // then becomes invalid. It must never drive mesh generation or residency.
    // Clip to finite detail depth, or the landscape projection when requested. With the
    // orbit camera's zero roll, a clipped corner lies on its vertical far edge.
    std::array<std::array<double, 3>, 4> far_corners{};
    std::array<double, 4> far_ray_distances{};
    const bool perspective = camera.projection == CameraProjection::Perspective;
    if (perspective) {
        double center_origin[3]{}, forward[3]{};
        camera.screen_ray(viewport_width * 0.5, viewport_height * 0.5,
            viewport_width, viewport_height, center_origin, forward);
        const double far_depth = include_landscape_horizon ? camera.far_clip_distance() :
            camera.detail_far_clip_distance();
        for (std::size_t index = 0; index < viewport_corners.size(); ++index) {
            double origin[3]{}, direction[3]{};
            camera.screen_ray(viewport_corners[index][0], viewport_corners[index][1],
                viewport_width, viewport_height, origin, direction);
            const double forward_component = direction[0] * forward[0] +
                direction[1] * forward[1] + direction[2] * forward[2];
            if (!std::isfinite(forward_component) || forward_component <= 1.0e-9) return result;
            far_ray_distances[index] = far_depth / forward_component;
            for (std::size_t axis = 0; axis < 3U; ++axis)
                far_corners[index][axis] = origin[axis] + direction[axis] * far_ray_distances[index];
        }
    }
    for (std::size_t index = 0; index < viewport_corners.size(); ++index) {
        double origin[3]{};
        double direction[3]{};
        camera.screen_ray(viewport_corners[index][0], viewport_corners[index][1], viewport_width, viewport_height,
            origin, direction);
        if (!std::isfinite(origin[0]) || !std::isfinite(origin[1]) || !std::isfinite(origin[2]) ||
            !std::isfinite(direction[0]) || !std::isfinite(direction[1]) || !std::isfinite(direction[2])) return result;
        const double distance = std::abs(direction[1]) > 1.0e-9 ?
            (target_plane_y - origin[1]) / direction[1] : std::numeric_limits<double>::infinity();
        double world_x = 0.0, world_z = 0.0;
        if (perspective && (!std::isfinite(distance) || distance < 0.0 ||
                distance > far_ray_distances[index])) {
            const auto& first = far_corners[index];
            const auto& second = far_corners[3U - index];
            const double dy = second[1] - first[1];
            if (std::abs(dy) <= 1.0e-9) return result;
            const double t = (target_plane_y - first[1]) / dy;
            if (!std::isfinite(t) || t < 0.0 || t > 1.0) return result;
            world_x = first[0] + (second[0] - first[0]) * t;
            world_z = first[2] + (second[2] - first[2]) * t;
        } else {
            if (!std::isfinite(distance) || distance < 0.0) return result;
            world_x = origin[0] + direction[0] * distance;
            world_z = origin[2] + direction[2] * distance;
        }
        if (!std::isfinite(world_x) || !std::isfinite(world_z)) return result;
        result.corners[index] = {world_x, world_z};
        bounds.minimum_x = std::min(bounds.minimum_x, world_x);
        bounds.minimum_y = std::min(bounds.minimum_y, world_z);
        bounds.maximum_x = std::max(bounds.maximum_x, world_x);
        bounds.maximum_y = std::max(bounds.maximum_y, world_z);
    }
    result.bounds = bounds;
    result.valid = metro_bounds_valid(bounds);
    return result;
}

transport::RoadWorldPosition metro_overview_center_for_footprint(const MetroGroundFootprint& footprint,
    MetroZoomBand band, double margin_m) noexcept {
    if (!footprint.valid || !metro_bounds_valid(footprint.bounds)) return metro_overview_center(0.0, 0.0, band);
    const auto required = metro_expand_bounds(footprint.bounds, margin_m);
    const double extent = metro_overview_extent(band);
    const double half_extent = extent * 0.5;
    // Perspective footprints are asymmetric and rotate in world XZ. A coarse
    // grid can have no legal snapped center near maximum zoom even when the
    // footprint itself fits. Thirty-second-extent cells preserve a stable
    // rebuild interval while guaranteeing a center inside the safety slack.
    const double snap = extent * metro_overview_center_snap_ratio;
    const auto snapped_axis = [half_extent, snap](double minimum, double maximum) noexcept {
        const double desired = (minimum + maximum) * 0.5;
        const double lowest_center = maximum - half_extent;
        const double highest_center = minimum + half_extent;
        if (lowest_center > highest_center) return std::round(desired / snap) * snap;
        const double first = std::ceil(lowest_center / snap) * snap;
        const double last = std::floor(highest_center / snap) * snap;
        // The footprint can fit even when the legal center interval contains no
        // snapped grid point near maximum zoom. Use the closest legal center
        // instead of returning a snapped point outside the coverage interval.
        if (first > last) return std::clamp(desired, lowest_center, highest_center);
        return std::clamp(std::round(desired / snap) * snap, first, last);
    };
    return {snapped_axis(required.minimum_x, required.maximum_x),
        snapped_axis(required.minimum_y, required.maximum_y)};
}

RoadRenderBounds metro_overview_bounds(transport::RoadWorldPosition center, MetroZoomBand band) noexcept {
    const double extent = metro_overview_extent(band);
    const double half_extent = extent * 0.5;
    return {center.x - half_extent, center.y - half_extent, center.x + half_extent, center.y + half_extent};
}

bool metro_bounds_valid(const RoadRenderBounds& bounds) noexcept {
    return std::isfinite(bounds.minimum_x) && std::isfinite(bounds.maximum_x) &&
        std::isfinite(bounds.minimum_y) && std::isfinite(bounds.maximum_y) &&
        bounds.maximum_x >= bounds.minimum_x && bounds.maximum_y >= bounds.minimum_y;
}

RoadRenderBounds metro_expand_bounds(const RoadRenderBounds& bounds, double margin_m) noexcept {
    RoadRenderBounds result = bounds;
    if (!metro_bounds_valid(result)) return result;
    const double margin = std::isfinite(margin_m) && margin_m > 0.0 ? margin_m : 0.0;
    result.minimum_x -= margin;
    result.minimum_y -= margin;
    result.maximum_x += margin;
    result.maximum_y += margin;
    return result;
}

RoadRenderBounds metro_union_bounds(std::span<const RoadRenderBounds> bounds) noexcept {
    RoadRenderBounds result{1.0, 1.0, -1.0, -1.0};
    bool any = false;
    for (const auto& box : bounds) {
        if (!metro_bounds_valid(box)) continue;
        if (!any) {
            result = box;
            any = true;
            continue;
        }
        result.minimum_x = std::min(result.minimum_x, box.minimum_x);
        result.minimum_y = std::min(result.minimum_y, box.minimum_y);
        result.maximum_x = std::max(result.maximum_x, box.maximum_x);
        result.maximum_y = std::max(result.maximum_y, box.maximum_y);
    }
    return result;
}

bool metro_overview_covers_footprint(const RoadRenderBounds& overview_bounds,
    const MetroGroundFootprint& footprint, double margin_m) noexcept {
    if (!metro_bounds_valid(overview_bounds) || !footprint.valid || !metro_bounds_valid(footprint.bounds)) return false;
    const auto required = metro_expand_bounds(footprint.bounds, margin_m);
    if (!metro_bounds_valid(required)) return false;
    return required.minimum_x >= overview_bounds.minimum_x && required.minimum_y >= overview_bounds.minimum_y &&
        required.maximum_x <= overview_bounds.maximum_x && required.maximum_y <= overview_bounds.maximum_y;
}

MetroOverviewCoverage metro_overview_coverage(MetroZoomBand minimum_band,
    const MetroGroundFootprint& footprint, double camera_world_height) noexcept {
    MetroOverviewCoverage result{};
    result.band = minimum_band;
    if (!footprint.valid || !metro_bounds_valid(footprint.bounds)) return result;

    const double safe_world_height = std::isfinite(camera_world_height) && camera_world_height > 0.0 ?
        camera_world_height : 0.0;
    const auto first_band = static_cast<unsigned>(minimum_band);
    const auto last_band = static_cast<unsigned>(MetroZoomBand::Metropolitan);
    for (auto candidate_index = first_band; candidate_index <= last_band; ++candidate_index) {
        const auto candidate = static_cast<MetroZoomBand>(candidate_index);
        const double margin = std::max(
            metro_overview_extent(candidate) * metro_overview_extent_margin_ratio,
            safe_world_height * metro_overview_camera_margin_ratio);
        const auto center = metro_overview_center_for_footprint(footprint, candidate, margin);
        result = {candidate, center, margin,
            metro_overview_covers_footprint(metro_overview_bounds(center, candidate), footprint, margin)};
        if (result.covers) return result;
    }
    return result;
}

MetroOverviewCoverage metro_landscape_coverage(const RoadCamera& camera,
    std::uint32_t width, std::uint32_t height) noexcept {
    const auto footprint = metro_camera_ground_footprint(camera, width, height, camera.target_height, true);
    const double aspect = height > 0U ? static_cast<double>(width) / height : metro_design_aspect;
    const auto visual_band = metro_zoom_band(camera.world_height, aspect);
    // A stable geographic grid, not a different mountain mesh at each local
    // zoom band. Detailed terrain still owns the nearby pixels via stencil.
    const auto minimum_band = camera.projection == CameraProjection::Perspective ?
        std::max(visual_band, MetroZoomBand::City) : visual_band;
    auto coverage = metro_overview_coverage(minimum_band, footprint, camera.world_height);
    const auto anchored_center = camera.projection == CameraProjection::Perspective ?
        transport::RoadWorldPosition{std::round(camera.center_x / 1024.0) * 1024.0,
            std::round(camera.center_y / 1024.0) * 1024.0} :
        metro_overview_center(camera.center_x, camera.center_y, coverage.band);
    if (metro_overview_covers_footprint(metro_overview_bounds(anchored_center, coverage.band),
            footprint, coverage.margin_m)) coverage.center = anchored_center;
    return coverage;
}

bool metro_surface_coverage_valid(const MetroSurfaceCoverageState& coverage) noexcept {
    return coverage.detailed_valid || coverage.overview_valid || coverage.fallback_valid;
}

MetroGroundRepresentation metro_active_ground_representation(const MetroSurfaceCoverageState& coverage) noexcept {
    if (coverage.detailed_valid) return MetroGroundRepresentation::Detailed;
    if (coverage.overview_valid) return MetroGroundRepresentation::Overview;
    if (coverage.fallback_valid) return MetroGroundRepresentation::Fallback;
    return MetroGroundRepresentation::None;
}

double metro_horizon_skirt_depth(double overview_extent) noexcept {
    if (!std::isfinite(overview_extent) || overview_extent <= 0.0) return metro_horizon_skirt_minimum_depth_m;
    return std::clamp(overview_extent * metro_horizon_skirt_depth_ratio,
        metro_horizon_skirt_minimum_depth_m, metro_horizon_skirt_maximum_depth_m);
}

std::uint8_t metro_overview_width_class(MetroZoomBand band) noexcept {
    if (band >= MetroZoomBand::Metropolitan) return 2U;
    if (band >= MetroZoomBand::City) return 1U;
    return 0U;
}

double adaptive_zoom_input_scale(double world_height) noexcept {
    const double safe = std::isfinite(world_height) && world_height > 1.0 ? world_height : 16.0;
    const double ratio = std::max(1.0, safe / 16.0);
    return std::clamp(1.6 * std::pow(ratio, 0.42), 1.6, 12.0);
}

double apply_adaptive_zoom(double world_height, double input, double zoom_multiplier) noexcept {
    const double safe_height = std::isfinite(world_height) && world_height > 0.0 ? world_height : 2.0;
    if (!std::isfinite(input) || input == 0.0) return safe_height;
    const double multiplier = std::isfinite(zoom_multiplier) && zoom_multiplier > 0.0 ? zoom_multiplier : 1.0;
    return safe_height * std::exp(-input * 0.08 * multiplier * adaptive_zoom_input_scale(safe_height));
}

MetroOverviewMesh build_metro_overview(
    const terrain::TerrainHeightfield& heightfield,
    const transport::RoadNetworkSource* roads,
    const rail::RailNetwork* rails,
    MetroZoomBand band,
    const terrain::WaterGeographySnapshot* water,
    transport::RoadWorldPosition center,
    bool aggregate_overlay,
    std::span<const MetroOverviewStructure> structures) {
    MetroOverviewMesh result;
    // Near-city backdrop needs enough samples to preserve physical river
    // banks. The former 85-170 m cells could miss an entire 60 m channel.
    result.resolution = heightfield.config().generator_version == terrain::terrain_generator_blueprint_version &&
        band <= MetroZoomBand::Block ? 257U : metro_overview_resolution;
    result.extent = metro_overview_extent(band);
    const auto cells = result.resolution - 1U;
    const double spacing = result.extent / static_cast<double>(cells);
    const double origin_x = center.x - result.extent * 0.5;
    const double origin_z = center.y - result.extent * 0.5;
    result.bounds = metro_overview_bounds(center, band);
    result.horizon_skirt_depth = metro_horizon_skirt_depth(result.extent);
    const auto core_vertices = static_cast<std::size_t>(result.resolution) * result.resolution;
    const auto core_indices = static_cast<std::size_t>(cells) * cells * 6U;
    const auto skirt_segments = static_cast<std::size_t>(cells) * 4U;
    result.terrain.vertices.reserve(core_vertices + skirt_segments * 4U);
    result.terrain_visual.reserve(core_vertices + skirt_segments * 4U);
    result.terrain.indices.reserve(core_indices + skirt_segments * 12U);

    std::vector<float> heights(static_cast<std::size_t>(result.resolution) * result.resolution);
    std::vector<terrain::TerrainAuthoredSurfaceSample> authored_samples(heights.size());
    const auto& config = heightfield.config();
    // Stencil now owns the overlap; a lowered near backdrop creates an actual
    // ledge (and an AO line) at every detailed tile boundary.
    const float depth_separation = config.generator_version == terrain::terrain_generator_blueprint_version &&
        band <= MetroZoomBand::Block ? 0.0F : metro_overview_depth_separation_m;
    const double water_level = config.water_level;
    for (std::uint32_t z = 0; z < result.resolution; ++z) {
        for (std::uint32_t x = 0; x < result.resolution; ++x) {
            const double world_x = origin_x + static_cast<double>(x) * spacing;
            const double world_z = origin_z + static_cast<double>(z) * spacing;
            const auto index = static_cast<std::size_t>(z) * result.resolution + x;
            const auto surface = heightfield.sample_landscape_surface(world_x, world_z);
            heights[index] = surface.height;
            authored_samples[index] = surface.authored;
        }
    }

    std::vector<std::uint32_t> accumulation(heights.size(), 1U);
    std::vector<int> downstream(heights.size(), -1);
    std::vector<std::uint32_t> flow_order;
    flow_order.reserve(heights.size());
    for (std::uint32_t z = 0; z < result.resolution; ++z) {
        for (std::uint32_t x = 0; x < result.resolution; ++x) {
            const auto index = static_cast<std::size_t>(z) * result.resolution + x;
            flow_order.push_back(static_cast<std::uint32_t>(index));
            const auto& authored = authored_samples[index];
            if ((authored.available && authored.water) ||
                (!authored.available && terrain::terrain_has_standing_water(config.fixture) &&
                    heights[index] <= static_cast<float>(water_level))) continue;
            float best = heights[index];
            int best_index = -1;
            for (int dz = -1; dz <= 1; ++dz) {
                for (int dx = -1; dx <= 1; ++dx) {
                    if (dx == 0 && dz == 0) continue;
                    const int nx = static_cast<int>(x) + dx;
                    const int nz = static_cast<int>(z) + dz;
                    if (nx < 0 || nz < 0 || nx >= static_cast<int>(result.resolution) ||
                        nz >= static_cast<int>(result.resolution)) continue;
                    const auto neighbor_index = static_cast<std::size_t>(nz) * result.resolution + static_cast<std::size_t>(nx);
                    const auto neighbor = heights[neighbor_index];
                    if (neighbor < best || (neighbor == best &&
                        (best_index < 0 || static_cast<int>(neighbor_index) < best_index))) {
                        best = neighbor;
                        best_index = static_cast<int>(neighbor_index);
                    }
                }
            }
            downstream[index] = best_index;
        }
    }
    std::sort(flow_order.begin(), flow_order.end(), [&](std::uint32_t left, std::uint32_t right) {
        if (heights[left] != heights[right]) return heights[left] > heights[right];
        return left < right;
    });
    for (const auto index : flow_order) {
        if (downstream[index] >= 0) accumulation[static_cast<std::size_t>(downstream[index])] += accumulation[index];
    }

    const bool draw_aggregate_overlay = aggregate_overlay && band >= MetroZoomBand::City;
    const bool draw_structure_overlay = aggregate_overlay && band >= MetroZoomBand::District;
    // Water LOD must not change its predicate at the edge of the resident
    // hydrology snapshot. The snapshot includes ordinary RiverValley channels;
    // suppressing Overview accumulation in the near bands made the channel
    // abruptly narrow outside that rectangle. Use the detailed threshold while
    // detailed terrain overlaps and retain the major-channel threshold for the
    // low-draw City/Metropolitan representation.
    const auto stream_threshold = terrain::water_accumulation_threshold(
        config.fixture, terrain::HydrologyConfig{}, draw_aggregate_overlay);
    const double sample_spacing = std::max(1.0e-9, config.sample_spacing);
    for (std::uint32_t z = 0; z < result.resolution; ++z) {
        for (std::uint32_t x = 0; x < result.resolution; ++x) {
            const auto index = static_cast<std::size_t>(z) * result.resolution + x;
            const double world_x = origin_x + static_cast<double>(x) * spacing;
            const double world_z = origin_z + static_cast<double>(z) * spacing;
            const auto height = heights[index];
            const auto gx = static_cast<std::int64_t>(std::floor(world_x / sample_spacing));
            const auto& authored = authored_samples[index];
            auto classified = authored.available ? terrain::WaterClassification{} :
                terrain::classify_water_sample(config.fixture, config.water_level, height,
                    accumulation[index], stream_threshold, gx);
            if (authored.available && authored.water &&
                static_cast<double>(height) <= authored.water_surface + 0.25) {
                classified = {true,
                    authored.water_kind == terrain::TerrainWaterKind::Lake ?
                        terrain::WaterBodyType::Lake : terrain::WaterBodyType::River,
                    static_cast<float>(authored.water_surface + 0.02)};
            }
            if (water != nullptr) {
                const auto sampled = water->sample(world_x, world_z, sample_spacing);
                if (sampled.status == terrain::WaterSampleStatus::Water) {
                    classified.water = true;
                    classified.type = sampled.type;
                    classified.surface_level = static_cast<float>(sampled.surface_level);
                } else if (sampled.status == terrain::WaterSampleStatus::Dry) {
                    // Inside the authoritative snapshot extent, Dry is as
                    // meaningful as Water. Honouring it in overlap bands keeps
                    // the Overview material beneath a detailed page identical
                    // at river/lake boundaries instead of exposing a dark page
                    // rectangle during LOD replacement.
                    classified = {};
                }
            }
            if (config.generator_version == terrain::terrain_generator_blueprint_version) {
                // Physical ribbons/discs own V4 water at every distance. A wet
                // coarse vertex must not tint kilometre-wide ground triangles.
                classified = {};
            }
            // The shared classifier owns the RiverValley shoreline. Do not
            // override authoritative dry samples solely at overview distances.
            if (classified.water && !water_body_renderable(config.fixture, classified.type)) classified = {};
            // The overview always remains under detailed terrain as a continuous
            // backdrop. A small vertical separation avoids depth fighting while
            // preserving the same large-scale shape at every zoom band.
            // Water is a material classification on this coarse mesh; retaining
            // the underlying terrain height guarantees ground coverage beneath
            // every wet sample even before a detailed water page is GPU-ready.
            const float draw_height = height - depth_separation;
            float nx = 0.0F;
            float ny = 1.0F;
            float nz = 0.0F;
            float curvature = 0.5F;
            if (x > 0U && z > 0U && x + 1U < result.resolution && z + 1U < result.resolution) {
                const float n = heights[static_cast<std::size_t>(z - 1U) * result.resolution + x];
                const float s = heights[static_cast<std::size_t>(z + 1U) * result.resolution + x];
                const float w = heights[static_cast<std::size_t>(z) * result.resolution + (x - 1U)];
                const float e = heights[static_cast<std::size_t>(z) * result.resolution + (x + 1U)];
                curvature = std::clamp((height - (n + s + w + e) * 0.25F) / 80.0F + 0.5F, 0.0F, 1.0F);
                const float dx = (e - w) / static_cast<float>(2.0 * spacing);
                const float dz = (s - n) / static_cast<float>(2.0 * spacing);
                const float inv = 1.0F / std::max(1.0e-5F, std::sqrt(dx * dx + 1.0F + dz * dz));
                nx = -dx * inv;
                ny = inv;
                nz = -dz * inv;
            }
            if (config.generator_version == terrain::terrain_generator_blueprint_version) {
                // Lighting must not measure slopes over kilometres outside
                // the refined patch and 16 m inside it. Use the same physical
                // normal baseline as refined and resident V6 terrain.
                const float dx = (heightfield.sample_render_height(world_x+8.0,world_z)-
                    heightfield.sample_render_height(world_x-8.0,world_z))/16.0F;
                const float dz = (heightfield.sample_render_height(world_x,world_z+8.0)-
                    heightfield.sample_render_height(world_x,world_z-8.0))/16.0F;
                const float inv=1.0F/std::sqrt(1.0F+dx*dx+dz*dz);
                nx=-dx*inv; ny=inv; nz=-dz*inv;
            }
            result.terrain.vertices.push_back({
                {static_cast<float>(world_x), draw_height, static_cast<float>(world_z)},
                {nx, ny, nz}, -1.0F, config.generator_version == terrain::terrain_generator_blueprint_version &&
                    authored.available && !authored.water ?
                    static_cast<float>(std::max(0.0, authored.river_bank_distance)) : -1.0F});
            std::uint8_t visual = terrain::pack_terrain_visual(false, terrain::WaterBodyType::Lake, 1.0F, curvature);
            if (classified.water) {
                visual = terrain::pack_terrain_visual(true, classified.type, 0.0F, curvature);
                ++result.water_cells;
            } else {
                if (authored.available && !authored.water) {
                    visual = terrain::pack_terrain_visual_land_cover(authored.land_cover, curvature);
                }
            }
            result.terrain_visual.push_back(visual);
        }
    }
    // Retain the cheap horizon grid, but replace its cells over the finite
    // Hachiyo region with a bounded 32 m geographic patch. A 131 km overview
    // otherwise samples the entire city in only a handful of cells, losing
    // rivers and field/forest patterns. This is generated by the existing LOD
    // worker; it does not enable distant full-detail buildings.
    const bool blueprint_patch=config.generator_version==terrain::terrain_generator_blueprint_version &&
        band>=MetroZoomBand::District;
    const bool regional_patch=config.generator_version==terrain::terrain_generator_hachiyo_version;
    const auto snap_cell=[&](double v,double origin,bool upper) {
        const double cell=(v-origin)/spacing;
        return static_cast<std::uint32_t>(std::clamp(upper ? std::ceil(cell) : std::floor(cell),0.0,static_cast<double>(cells)));
    };
    // The close camera now shares the distant landscape. Preserve its local
    // 32m surface instead of stretching a kilometre-wide triangle over lots.
    const auto px0=snap_cell(blueprint_patch ? center.x-4096.0 : -512.0,origin_x,false);
    const auto pz0=snap_cell(blueprint_patch ? center.y-4096.0 : -512.0,origin_z,false);
    const auto px1=snap_cell(blueprint_patch ? center.x+4096.0 : terrain::hachiyo_width+512.0,origin_x,true);
    const auto pz1=snap_cell(blueprint_patch ? center.y+4096.0 : terrain::hachiyo_depth+512.0,origin_z,true);
    // Refine the geographic water corridor itself, rather than lifting a blue
    // ribbon above an undersampled valley. A one-cell dry collar permits a
    // continuous transition to the horizon grid without moving the shoreline.
    std::vector<bool> geographic_cells(static_cast<std::size_t>(cells)*cells, false);
    if (config.generator_version==terrain::terrain_generator_blueprint_version) {
        const auto mark=[&](double x,double z,double radius) {
            const auto x0=snap_cell(x-radius,origin_x,false),x1=snap_cell(x+radius,origin_x,true);
            const auto z0=snap_cell(z-radius,origin_z,false),z1=snap_cell(z+radius,origin_z,true);
            for (auto iz=z0;iz<z1;++iz) for(auto ix=x0;ix<x1;++ix)
                geographic_cells[static_cast<std::size_t>(iz)*cells+ix]=true;
        };
        if (blueprint_patch) mark(center.x,center.y,4096.0);
        for(const auto& waterway:heightfield.authored_waterways()) {
            for(std::size_t i=1;i<waterway.centerline.size();++i) {
                const auto& a=waterway.centerline[i-1];const auto& b=waterway.centerline[i];
                const auto count=std::max(1U,static_cast<unsigned>(std::ceil(
                    std::hypot(b.world_x-a.world_x,b.world_z-a.world_z)/(spacing*.5))));
                for(unsigned j=0;j<=count;++j) {
                    const double t=static_cast<double>(j)/count;
                    mark(a.world_x+(b.world_x-a.world_x)*t,a.world_z+(b.world_z-a.world_z)*t,
                        std::max(a.width,b.width)*.5+spacing);
                }
            }
        }
        for(const auto& lake:heightfield.authored_lakes())
            mark(lake.world_x,lake.world_z,std::max(lake.major_radius,lake.minor_radius)+spacing);
    }
    for (std::uint32_t z = 0; z + 1U < result.resolution; ++z) {
        for (std::uint32_t x = 0; x + 1U < result.resolution; ++x) {
            if (regional_patch && x>=px0 && x<px1 && z>=pz0 && z<pz1) continue;
            if (geographic_cells[static_cast<std::size_t>(z)*cells+x]) continue;
            const auto a = z * result.resolution + x;
            const auto b = a + 1U;
            const auto c = a + result.resolution;
            const auto d = c + 1U;
            result.terrain.indices.insert(result.terrain.indices.end(), {a, c, b, b, c, d});
        }
    }
    if (regional_patch && px1>px0 && pz1>pz0) {
        const double x0=origin_x+px0*spacing,z0=origin_z+pz0*spacing;
        const double width=(px1-px0)*spacing,depth=(pz1-pz0)*spacing;
        const auto nx=static_cast<std::uint32_t>(std::ceil(width/32.0));
        const auto nz=static_cast<std::uint32_t>(std::ceil(depth/32.0));
        const auto first=static_cast<std::uint32_t>(result.terrain.vertices.size());
        for (std::uint32_t z=0;z<=nz;++z) for (std::uint32_t x=0;x<=nx;++x) {
            const double wx=x0+width*x/nx,wz=z0+depth*z/nz;
            const auto surface=heightfield.sample_landscape_surface(wx,wz);
            const bool wet=surface.authored.water && surface.height<=surface.authored.water_surface+.25;
            float h=wet ? static_cast<float>(surface.authored.water_surface) : surface.height;
            const double dx=(heightfield.sample_render_height(wx+16,wz)-heightfield.sample_render_height(wx-16,wz))/32.0;
            const double dz=(heightfield.sample_render_height(wx,wz+16)-heightfield.sample_render_height(wx,wz-16))/32.0;
            const double normal=std::sqrt(1.0+dx*dx+dz*dz);
            result.terrain.vertices.push_back({{static_cast<float>(wx),h-metro_overview_depth_separation_m,static_cast<float>(wz)},
                {static_cast<float>(-dx/normal),static_cast<float>(1.0/normal),static_cast<float>(-dz/normal)}});
            result.terrain_visual.push_back(wet ? terrain::pack_terrain_visual(true,terrain::WaterBodyType::River,0.0F,.5F) :
                terrain::pack_terrain_visual_land_cover(surface.authored.land_cover,.5F));
        }
        for (std::uint32_t z=0;z<nz;++z) for (std::uint32_t x=0;x<nx;++x) {
            const auto a=first+z*(nx+1)+x,b=a+1,c=a+nx+1,d=c+1;
            result.terrain.indices.insert(result.terrain.indices.end(),{a,c,b,b,c,d});
        }
    }
    const auto refined=[&](int x,int z) {
        return x>=0 && z>=0 && x<static_cast<int>(cells) && z<static_cast<int>(cells) &&
            geographic_cells[static_cast<std::size_t>(z)*cells+x];
    };
    // River banks also need sub-32m terrain: a main channel only 60m wide has
    // barely two cells otherwise. Index corridors, not whole kilometre cells.
    struct StreamSegment { double ax,az,bx,bz,radius; };
    std::vector<std::vector<StreamSegment>> narrow_streams(static_cast<std::size_t>(cells)*cells);
    if(config.generator_version==terrain::terrain_generator_blueprint_version) {
        for(const auto& waterway:heightfield.authored_waterways()) {
            for(std::size_t i=1;i<waterway.centerline.size();++i) {
                const auto& a=waterway.centerline[i-1];const auto& b=waterway.centerline[i];
                const double radius=std::max(a.width,b.width)*.5+48.0;
                const auto x0=snap_cell(std::min(a.world_x,b.world_x)-radius,origin_x,false);
                const auto x1=snap_cell(std::max(a.world_x,b.world_x)+radius,origin_x,true);
                const auto z0=snap_cell(std::min(a.world_z,b.world_z)-radius,origin_z,false);
                const auto z1=snap_cell(std::max(a.world_z,b.world_z)+radius,origin_z,true);
                for(auto z=z0;z<z1;++z) for(auto x=x0;x<x1;++x)
                    narrow_streams[static_cast<std::size_t>(z)*cells+x].push_back(
                        {a.world_x,a.world_z,b.world_x,b.world_z,radius});
            }
        }
    }
    const auto landscape_visual = [&](const terrain::TerrainOverviewSurfaceSample& surface) {
        const auto& bank = surface.authored;
        if (config.generator_version == terrain::terrain_generator_blueprint_version &&
            bank.available && !bank.water && bank.landform == terrain::TerrainLandform::Floodplain &&
            bank.river_bank_distance >= 0.0 && bank.river_bank_distance < 36.0)
            return terrain::pack_terrain_visual(true, terrain::WaterBodyType::River,
                static_cast<float>(0.30 + 0.70 * bank.river_bank_distance / 36.0), .5F);
        return terrain::pack_terrain_visual_land_cover(bank.land_cover, .5F);
    };
    const auto shoreline_lakes = heightfield.authored_lakes();
    const auto divisions=std::max(1U,static_cast<unsigned>(std::ceil(spacing/32.0)));
    for(unsigned cz=0;cz<cells;++cz) for(unsigned cx=0;cx<cells;++cx) {
        if(!refined(cx,cz)) continue;
        const auto first=static_cast<std::uint32_t>(result.terrain.vertices.size());
        const auto at=[&](unsigned x,unsigned z) {return heights[static_cast<std::size_t>(z)*result.resolution+x];};
        for(unsigned z=0;z<=divisions;++z) for(unsigned x=0;x<=divisions;++x) {
            const double tx=static_cast<double>(x)/divisions,tz=static_cast<double>(z)/divisions;
            const double wx=origin_x+(cx+tx)*spacing,wz=origin_z+(cz+tz)*spacing;
            const auto surface=heightfield.sample_landscape_surface(wx,wz);
            // Ground stays ground; the canonical ribbons/discs below own water.
            double h=surface.height;
            double edge=spacing;
            if(!refined(static_cast<int>(cx)-1,cz)) edge=std::min(edge,tx*spacing);
            if(!refined(cx+1,cz)) edge=std::min(edge,(1-tx)*spacing);
            if(!refined(cx,static_cast<int>(cz)-1)) edge=std::min(edge,tz*spacing);
            if(!refined(cx,cz+1)) edge=std::min(edge,(1-tz)*spacing);
            // Match the actual coarse triangle, not a bilinear quad, at seams.
            const double coarse=tx+tz<=1 ? at(cx,cz)+(at(cx+1,cz)-at(cx,cz))*tx+
                (at(cx,cz+1)-at(cx,cz))*tz : at(cx+1,cz+1)+
                (at(cx,cz+1)-at(cx+1,cz+1))*(1-tx)+(at(cx+1,cz)-at(cx+1,cz+1))*(1-tz);
            const double blend=std::clamp(edge/32.0,0.0,1.0);
            h=coarse+(h-coarse)*blend;
            const double dx=(heightfield.sample_landscape_surface(wx+8,wz).height-heightfield.sample_landscape_surface(wx-8,wz).height)/16;
            const double dz=(heightfield.sample_landscape_surface(wx,wz+8).height-heightfield.sample_landscape_surface(wx,wz-8).height)/16;
            const double length=std::sqrt(1+dx*dx+dz*dz);
            result.terrain.vertices.push_back({{static_cast<float>(wx),static_cast<float>(h-depth_separation),static_cast<float>(wz)},
                {static_cast<float>(-dx/length),static_cast<float>(1/length),static_cast<float>(-dz/length)},
                -1.0F, surface.authored.available && !surface.authored.water ?
                    static_cast<float>(std::max(0.0, surface.authored.river_bank_distance)) : -1.0F});
            result.terrain_visual.push_back(landscape_visual(surface));
        }
        const double tile=spacing/divisions;
        const auto needs_stream_detail=[&](int x,int z) {
            const double wx=origin_x+cx*spacing+(x+.5)*tile;
            const double wz=origin_z+cz*spacing+(z+.5)*tile;
            // Lakes need the same shore resolution as river corridors. A
            // 32 m triangle can bridge the entire shallow shelf otherwise.
            for (const auto& lake : shoreline_lakes) {
                const double dx=wx-lake.world_x,dz=wz-lake.world_z;
                const double c=std::cos(lake.rotation),s=std::sin(lake.rotation);
                const double radius = std::hypot((dx*c+dz*s)/lake.major_radius,
                    (-dx*s+dz*c)/lake.minor_radius);
                const double distance = (radius-1.0)*std::min(lake.major_radius,lake.minor_radius);
                if (distance > -48.0 && distance < lake.shoreline_width+48.0) return true;
            }
            for(const auto& stream:narrow_streams[static_cast<std::size_t>(cz)*cells+cx]) {
                const double dx=stream.bx-stream.ax,dz=stream.bz-stream.az;
                const double t=std::clamp(((wx-stream.ax)*dx+(wz-stream.az)*dz)/
                    std::max(1.e-9,dx*dx+dz*dz),0.0,1.0);
                if(std::hypot(wx-stream.ax-dx*t,wz-stream.az-dz*t)<stream.radius) return true;
            }
            return false;
        };
        for(unsigned z=0;z<divisions;++z) for(unsigned x=0;x<divisions;++x) {
            const auto a=first+z*(divisions+1)+x,b=a+1,c=a+divisions+1,d=c+1;
            if(needs_stream_detail(x,z)) {
                // 6-18m tributaries were hidden between 32m ground samples.
                // Keep canonical water elevation; resolve the bed instead.
                const auto n=std::max(1U,static_cast<unsigned>(std::ceil(tile/3.0)));
                const auto patch=static_cast<std::uint32_t>(result.terrain.vertices.size());
                const auto va=result.terrain.vertices[a],vb=result.terrain.vertices[b];
                const auto vc=result.terrain.vertices[c],vd=result.terrain.vertices[d];
                const bool left=needs_stream_detail(static_cast<int>(x)-1,z);
                const bool right=needs_stream_detail(x+1,z);
                const bool top=needs_stream_detail(x,static_cast<int>(z)-1);
                const bool bottom=needs_stream_detail(x,z+1);
                for(unsigned iz=0;iz<=n;++iz) for(unsigned ix=0;ix<=n;++ix) {
                    const double tx=static_cast<double>(ix)/n,tz=static_cast<double>(iz)/n;
                    const double wx=origin_x+cx*spacing+(x+tx)*tile;
                    const double wz=origin_z+cz*spacing+(z+tz)*tile;
                    const auto surface=heightfield.sample_landscape_surface(wx,wz);
                    double h=surface.height-depth_separation;
                    // Fine/coarse edges must use the exact same linear height.
                    if(ix==0 && !left) h=va.position[1]+(vc.position[1]-va.position[1])*tz;
                    if(ix==n && !right) h=vb.position[1]+(vd.position[1]-vb.position[1])*tz;
                    if(iz==0 && !top) h=va.position[1]+(vb.position[1]-va.position[1])*tx;
                    if(iz==n && !bottom) h=vc.position[1]+(vd.position[1]-vc.position[1])*tx;
                    // Do not switch from sloped 32 m normals to +Y in each
                    // refined rectangle: that made the whole corridor patch
                    // visible in grazing sunlight. Match parent edge normals.
                    std::array<float,3> normal{};
                    for (std::size_t axis=0;axis<3;++axis)
                        normal[axis]=static_cast<float>((1-tz)*((1-tx)*va.normal[axis]+tx*vb.normal[axis])+
                            tz*((1-tx)*vc.normal[axis]+tx*vd.normal[axis]));
                    result.terrain.vertices.push_back({{static_cast<float>(wx),static_cast<float>(h),
                        static_cast<float>(wz)},{normal[0],normal[1],normal[2]}, -1.0F,
                        surface.authored.available && !surface.authored.water ?
                            static_cast<float>(std::max(0.0, surface.authored.river_bank_distance)) : -1.0F});
                    result.terrain_visual.push_back(landscape_visual(surface));
                }
                // Compute bank normals from the already sampled patch, without
                // four additional expensive blueprint evaluations per vertex.
                for(unsigned iz=0;iz<=n;++iz) for(unsigned ix=0;ix<=n;++ix) {
                    const auto xl=ix?ix-1:ix,xr=std::min(ix+1,n);
                    const auto zt=iz?iz-1:iz,zb=std::min(iz+1,n);
                    const auto h=[&](unsigned xx,unsigned zz) {return result.terrain.vertices[patch+zz*(n+1)+xx].position[1];};
                    const double dx=(h(xr,iz)-h(xl,iz))/((xr-xl)*tile/n);
                    const double dz=(h(ix,zb)-h(ix,zt))/((zb-zt)*tile/n);
                    const double len=std::sqrt(1+dx*dx+dz*dz);
                    auto& v=result.terrain.vertices[patch+iz*(n+1)+ix];
                    v.normal[0]=static_cast<float>(-dx/len);v.normal[1]=static_cast<float>(1/len);
                    v.normal[2]=static_cast<float>(-dz/len);
                }
                for(unsigned iz=0;iz<n;++iz) for(unsigned ix=0;ix<n;++ix) {
                    const auto p=patch+iz*(n+1)+ix,q=p+1,r=p+n+1,s=r+1;
                    result.terrain.indices.insert(result.terrain.indices.end(),{p,r,q,q,r,s});
                }
                continue;
            }
            result.terrain.indices.insert(result.terrain.indices.end(),{a,c,b,b,c,d});
        }
    }
    result.core_vertex_count = result.terrain.vertices.size();
    result.core_index_count = result.terrain.indices.size();
    const auto skirt_vertex_begin = result.terrain.vertices.size();
    const auto skirt_index_begin = result.terrain.indices.size();
    const auto curtain_depth = static_cast<float>(result.horizon_skirt_depth);
    for (std::uint32_t offset = 0; offset < cells; ++offset) {
        append_horizon_curtain_segment(result.terrain, result.terrain_visual,
            offset, offset + 1U, 0.0F, -1.0F, curtain_depth);
        append_horizon_curtain_segment(result.terrain, result.terrain_visual,
            offset * result.resolution + cells, (offset + 1U) * result.resolution + cells,
            1.0F, 0.0F, curtain_depth);
        append_horizon_curtain_segment(result.terrain, result.terrain_visual,
            cells * result.resolution + cells - offset, cells * result.resolution + cells - offset - 1U,
            0.0F, 1.0F, curtain_depth);
        append_horizon_curtain_segment(result.terrain, result.terrain_visual,
            (cells - offset) * result.resolution, (cells - offset - 1U) * result.resolution,
            -1.0F, 0.0F, curtain_depth);
    }
    result.horizon_skirt_vertex_count = result.terrain.vertices.size() - skirt_vertex_begin;
    result.horizon_skirt_index_count = result.terrain.indices.size() - skirt_index_begin;

    // The 97x97 overview grid cannot reliably hit a physical 40-100 m river.
    // Add the canonical V4 centerline as a water-material ribbon. This keeps
    // the authored course and downstream elevation instead of widening coarse
    // grid cells into kilometre-scale blocks.
    if (config.generator_version == terrain::terrain_generator_blueprint_version) {
        const auto waterways = heightfield.authored_waterways();
        const auto interpolate = [](double a, double b, double t) {
            return a + (b - a) * t;
        };
        for (const auto& waterway : waterways) {
            const auto& river = waterway.centerline;
            const double minimum_width = 0.0;
            // The fallback remains visible at detail margins. Four-metre
            // cross-sections keep curved banks from reading as a sawtooth.
            const double maximum_segment_length = 4.0;
            std::vector<OverviewWaterRibbonPoint> strip;
            const auto flush_strip = [&] {
                const auto segments = append_water_strip(result.terrain, result.terrain_visual, strip, heightfield);
                result.authored_river_segments += segments;
                if (!waterway.main_channel) result.authored_tributary_segments += segments;
                strip.clear();
            };
            for (std::size_t index = 1U; index < river.size(); ++index) {
                const auto& first = river[index - 1U];
                const auto& second = river[index];
                double first_t = 0.0;
                double last_t = 1.0;
                if (!clip_segment_to_bounds(first.world_x, first.world_z,
                    second.world_x, second.world_z, result.bounds, first_t, last_t)) {
                    flush_strip();
                    continue;
                }
                const double x0 = interpolate(first.world_x, second.world_x, first_t);
                const double z0 = interpolate(first.world_z, second.world_z, first_t);
                const double x1 = interpolate(first.world_x, second.world_x, last_t);
                const double z1 = interpolate(first.world_z, second.world_z, last_t);
                const double width0 = std::max(minimum_width,
                    interpolate(first.width, second.width, first_t));
                const double width1 = std::max(minimum_width,
                    interpolate(first.width, second.width, last_t));
                const double segment_x = x1 - x0;
                const double segment_z = z1 - z0;
                const double segment_length = std::hypot(segment_x, segment_z);
                if (!(segment_length > 1.0e-6)) continue;
                const auto subdivisions = std::max(1U, static_cast<std::uint32_t>(
                    std::ceil(segment_length / maximum_segment_length)));
                const auto append_sample = [&](double local) {
                    const double x = interpolate(x0, x1, local);
                    const double z = interpolate(z0, z1, local);
                    const auto authored = heightfield.sample_authored_surface(x, z);
                    if (authored.available && authored.water &&
                        authored.water_kind == terrain::TerrainWaterKind::Lake) {
                        flush_strip();
                        return;
                    }
                    const double width = interpolate(width0, width1, local);
                    const double source_t = interpolate(first_t, last_t, local);
                    const double water_height = interpolate(first.water_surface,
                        second.water_surface, source_t);
                    if (!strip.empty() &&
                        std::hypot(strip.back().x - x, strip.back().z - z) < 1.0e-4) return;
                    strip.push_back({x, z, water_height + 0.02, width});
                };
                const bool continues = !strip.empty() &&
                    std::hypot(strip.back().x - x0, strip.back().z - z0) < 1.0e-3;
                if (!continues) {
                    flush_strip();
                    append_sample(0.0);
                }
                for (std::uint32_t subdivision = 1U; subdivision <= subdivisions; ++subdivision) {
                    append_sample(static_cast<double>(subdivision) / subdivisions);
                }
            }
            flush_strip();
        }
        const auto lakes = heightfield.authored_lakes();
        for (const auto& lake : lakes) {
            if (lake.world_x + lake.major_radius < result.bounds.minimum_x ||
                lake.world_x - lake.major_radius > result.bounds.maximum_x ||
                lake.world_z + lake.major_radius < result.bounds.minimum_y ||
                lake.world_z - lake.major_radius > result.bounds.maximum_y) continue;
            constexpr auto segments = 128U;
            const double draw_height = lake.water_surface + 0.02;
            result.authored_lake_triangles += append_lake_disc(result.terrain,
                result.terrain_visual, lake, draw_height, segments, heightfield);
        }
    }

    const auto width_class = metro_overview_width_class(band);
    // These are minimum screen-readable widths, not kilometre-wide map
    // symbols. They stay close enough to physical infrastructure scale to read
    // as an aerial image while retaining a one-to-two pixel line at City/Metro.
    const double highway_width = width_class == 2U ? 90.0 : width_class == 1U ? 38.0 : 22.0;
    const double arterial_width = width_class == 2U ? 60.0 : width_class == 1U ? 24.0 : 16.0;
    const double collector_width = width_class == 2U ? 32.0 : width_class == 1U ? 15.0 : 10.0;
    const double rail_width = width_class == 2U ? 30.0 : width_class == 1U ? 12.0 : 7.0;
    const double station_size = width_class == 2U ? 100.0 : width_class == 1U ? 45.0 : 24.0;
    if (roads != nullptr && draw_aggregate_overlay) {
        const auto segment_ids = roads->segments_in_bounds(
            {result.bounds.minimum_x, result.bounds.minimum_y},
            {result.bounds.maximum_x, result.bounds.maximum_y});
        for (const auto segment_id : segment_ids) {
            const auto* segment = roads->find_segment(segment_id);
            if (segment == nullptr) continue;
            const bool keep_major = major_road_profile(segment->profile);
            if (!keep_major && band >= MetroZoomBand::City) continue;
            const auto* from = roads->find_node(segment->from_node);
            const auto* to = roads->find_node(segment->to_node);
            if (from == nullptr || to == nullptr) continue;
            const auto points = transport::segment_centerline(*segment, from->position, to->position);
            bool intersects_bounds = false;
            if (keep_major || band <= MetroZoomBand::District) {
                const double half = segment->profile == transport::RoadProfile::HighCapacity ? highway_width * 0.5 :
                    segment->profile == transport::RoadProfile::Arterial ? arterial_width * 0.5 : collector_width * 0.5;
                for (std::size_t i = 1; i < points.size(); ++i) {
                    const auto& first = points[i - 1U];
                    const auto& second = points[i];
                    double first_t = 0.0;
                    double last_t = 1.0;
                    if (!clip_segment_to_bounds(first.x, first.y, second.x, second.y,
                        result.bounds, first_t, last_t)) continue;
                    const double clipped_x0 = first.x + (second.x - first.x) * first_t;
                    const double clipped_z0 = first.y + (second.y - first.y) * first_t;
                    const double clipped_x1 = first.x + (second.x - first.x) * last_t;
                    const double clipped_z1 = first.y + (second.y - first.y) * last_t;
                    const double length = std::hypot(clipped_x1 - clipped_x0, clipped_z1 - clipped_z0);
                    if (!(length > 1.0e-6) || !std::isfinite(length)) continue;
                    intersects_bounds = true;
                    const double requested_subdivisions = std::ceil(length /
                        metro_overview_transport_sample_spacing_m);
                    const auto subdivisions = requested_subdivisions >=
                        static_cast<double>(metro_overview_transport_max_segments) ?
                        metro_overview_transport_max_segments : std::max<std::size_t>(1U,
                            static_cast<std::size_t>(requested_subdivisions));
                    for (std::size_t part = 1U; part <= subdivisions; ++part) {
                        const double t0 = static_cast<double>(part - 1U) / static_cast<double>(subdivisions);
                        const double t1 = static_cast<double>(part) / static_cast<double>(subdivisions);
                        const double x0 = clipped_x0 + (clipped_x1 - clipped_x0) * t0;
                        const double z0 = clipped_z0 + (clipped_z1 - clipped_z0) * t0;
                        const double x1 = clipped_x0 + (clipped_x1 - clipped_x0) * t1;
                        const double z1 = clipped_z0 + (clipped_z1 - clipped_z0) * t1;
                        append_ribbon(result.overlay, x0, z0, heightfield.sample_render_height(x0, z0),
                            x1, z1, heightfield.sample_render_height(x1, z1), half,
                            metro_overview_road_visual_code,
                            metro_overview_road_layer_m);
                    }
                }
                if (keep_major && intersects_bounds) ++result.major_road_segments;
            }
        }
    }

    if (draw_structure_overlay) {
        const double minimum_footprint = band >= MetroZoomBand::Metropolitan ? 70.0 :
            band >= MetroZoomBand::City ? 22.0 : 4.0;
        for (const auto& structure : structures) {
            if (!point_in_bounds(structure.center_x, structure.center_z, result.bounds)) continue;
            const auto use = std::min<std::uint8_t>(structure.use, 4U);
            const auto visual = static_cast<std::uint8_t>(42U + use);
            const double base_height = heightfield.sample_render_height(
                structure.center_x, structure.center_z) +
                metro_overview_structure_base_offset_m;
            append_structure_box(result.overlay, structure, base_height,
                minimum_footprint, visual);
            ++result.urban_cells;
        }
    }

    if (rails != nullptr && draw_aggregate_overlay) {
        for (const auto& edge : rails->edges()) {
            // Station track halves are authoritative topology, but the
            // station asset owns their overview depiction.  Counting them
            // here would inflate the player's rail total after v1-save
            // topology repair and double-render each station track.
            if (!edge.enabled || edge.station_internal ||
                edge.elevation_mode == rail::RailElevationMode::Underground) continue;
            const auto from = std::find_if(rails->nodes().begin(), rails->nodes().end(),
                [&edge](const auto& node) { return node.id == edge.from; });
            const auto to = std::find_if(rails->nodes().begin(), rails->nodes().end(),
                [&edge](const auto& node) { return node.id == edge.to; });
            if (from == rails->nodes().end() || to == rails->nodes().end()) continue;
            double first_t = 0.0;
            double last_t = 1.0;
            if (!clip_segment_to_bounds(from->x, from->z, to->x, to->z,
                result.bounds, first_t, last_t)) continue;
            const double length = std::hypot(to->x - from->x, to->z - from->z) * (last_t - first_t);
            if (!(length > 1.0e-6) || !std::isfinite(length)) continue;
            const double requested_segments = std::ceil(length /
                metro_overview_transport_sample_spacing_m);
            const auto segment_count = requested_segments >=
                static_cast<double>(metro_overview_transport_max_segments) ?
                metro_overview_transport_max_segments : std::max<std::size_t>(1U,
                    static_cast<std::size_t>(requested_segments));
            for (std::size_t index = 1U; index <= segment_count; ++index) {
                const double local_t0 = static_cast<double>(index - 1U) / static_cast<double>(segment_count);
                const double local_t1 = static_cast<double>(index) / static_cast<double>(segment_count);
                const double t0 = first_t + (last_t - first_t) * local_t0;
                const double t1 = first_t + (last_t - first_t) * local_t1;
                const double x0 = from->x + (to->x - from->x) * t0;
                const double z0 = from->z + (to->z - from->z) * t0;
                const double x1 = from->x + (to->x - from->x) * t1;
                const double z1 = from->z + (to->z - from->z) * t1;
                // Surface edges follow the edited render surface. Bridges and
                // elevated edges remain the authoritative endpoint line.
                const double y0 = edge.elevation_mode == rail::RailElevationMode::Surface ?
                    heightfield.sample_render_height(x0, z0) :
                    from->elevation + (to->elevation - from->elevation) * t0;
                const double y1 = edge.elevation_mode == rail::RailElevationMode::Surface ?
                    heightfield.sample_render_height(x1, z1) :
                    from->elevation + (to->elevation - from->elevation) * t1;
                append_ribbon(result.overlay, x0, z0, y0, x1, z1, y1, rail_width * 0.5,
                    metro_overview_rail_visual_code, metro_overview_rail_layer_m);
            }
            ++result.rail_edges;
        }
        for (const auto& station : rails->stations()) {
            if (!point_in_bounds(station.x, station.z, result.bounds)) continue;
            const double elevation = station.elevation_mode == rail::RailElevationMode::Surface ?
                heightfield.sample_render_height(station.x, station.z) : station.elevation;
            append_marker(result.overlay, station.x, station.z, elevation, station_size * 0.5,
                metro_overview_station_visual_code, metro_overview_station_layer_m);
        }
    }

    result.content_hash = 0x4D4554524F564CULL;
    result.content_hash = mix_u64(result.content_hash, config.seed);
    result.content_hash = mix_u64(result.content_hash, static_cast<std::uint64_t>(config.fixture));
    result.content_hash = mix_u64(result.content_hash, static_cast<std::uint64_t>(band));
    result.content_hash = mix_u64(result.content_hash, static_cast<std::uint64_t>(width_class));
    result.content_hash = mix_u64(result.content_hash, static_cast<std::uint64_t>(std::llround(center.x)));
    result.content_hash = mix_u64(result.content_hash, static_cast<std::uint64_t>(std::llround(center.y)));
    result.content_hash = mix_u64(result.content_hash, static_cast<std::uint64_t>(result.core_vertex_count));
    result.content_hash = mix_u64(result.content_hash, static_cast<std::uint64_t>(result.core_index_count));
    result.content_hash = mix_u64(result.content_hash, static_cast<std::uint64_t>(result.horizon_skirt_vertex_count));
    result.content_hash = mix_u64(result.content_hash, static_cast<std::uint64_t>(result.horizon_skirt_index_count));
    result.content_hash = mix_u64(result.content_hash,
        static_cast<std::uint64_t>(std::llround(result.horizon_skirt_depth * 1000.0)));
    result.content_hash = mix_u64(result.content_hash, static_cast<std::uint64_t>(result.water_cells));
    result.content_hash = mix_u64(result.content_hash,
        static_cast<std::uint64_t>(result.authored_river_segments));
    result.content_hash = mix_u64(result.content_hash,
        static_cast<std::uint64_t>(result.authored_tributary_segments));
    result.content_hash = mix_u64(result.content_hash,
        static_cast<std::uint64_t>(result.authored_lake_triangles));
    result.content_hash = mix_u64(result.content_hash, static_cast<std::uint64_t>(result.urban_cells));
    result.content_hash = mix_u64(result.content_hash, static_cast<std::uint64_t>(result.major_road_segments));
    result.content_hash = mix_u64(result.content_hash, static_cast<std::uint64_t>(result.rail_edges));
    if (draw_structure_overlay) {
        for (const auto& structure : structures) {
            if (!point_in_bounds(structure.center_x, structure.center_z, result.bounds)) continue;
            result.content_hash = mix_u64(result.content_hash, structure.visual_seed);
            result.content_hash = mix_u64(result.content_hash,
                std::bit_cast<std::uint64_t>(structure.center_x));
            result.content_hash = mix_u64(result.content_hash,
                std::bit_cast<std::uint64_t>(structure.center_z));
            result.content_hash = mix_u64(result.content_hash,
                std::bit_cast<std::uint64_t>(structure.width));
            result.content_hash = mix_u64(result.content_hash,
                std::bit_cast<std::uint64_t>(structure.depth));
            result.content_hash = mix_u64(result.content_hash,
                std::bit_cast<std::uint64_t>(structure.rotation));
            result.content_hash = mix_u64(result.content_hash,
                std::bit_cast<std::uint64_t>(structure.height));
            result.content_hash = mix_u64(result.content_hash, structure.use);
        }
    }
    // The renderer uses this hash as its upload revision. Include the actual
    // terrain payload, not just configuration and aggregate counts, so a dry
    // resident height edit with unchanged topology cannot leave City/Metro
    // showing stale GPU vertices or material bytes.
    for (std::size_t index = 0; index < result.terrain.vertices.size(); ++index) {
        const auto& vertex = result.terrain.vertices[index];
        for (const float component : vertex.position) {
            result.content_hash = mix_u64(result.content_hash, std::bit_cast<std::uint32_t>(component));
        }
        for (const float component : vertex.normal) {
            result.content_hash = mix_u64(result.content_hash, std::bit_cast<std::uint32_t>(component));
        }
        result.content_hash = mix_u64(result.content_hash,
            std::bit_cast<std::uint32_t>(vertex.water_depth));
        result.content_hash = mix_u64(result.content_hash,
            std::bit_cast<std::uint32_t>(vertex.shore_distance));
        if (index < result.terrain_visual.size()) {
            result.content_hash = mix_u64(result.content_hash, result.terrain_visual[index]);
        }
    }
    // The transport source can be much larger than the current Overview. Hash
    // only the clipped GPU payload so out-of-bounds topology neither triggers
    // an upload nor hides an in-bounds render-height edit behind unchanged
    // road/rail state hashes.
    result.content_hash = mix_u64(result.content_hash,
        static_cast<std::uint64_t>(result.overlay.vertices.size()));
    result.content_hash = mix_u64(result.content_hash,
        static_cast<std::uint64_t>(result.overlay.indices.size()));
    result.content_hash = mix_u64(result.content_hash,
        static_cast<std::uint64_t>(result.overlay.structural_values.size()));
    result.content_hash = mix_u64(result.content_hash,
        static_cast<std::uint64_t>(result.overlay.bridge_deck_vertices));
    result.content_hash = mix_u64(result.content_hash,
        static_cast<std::uint64_t>(result.overlay.pier_count));
    result.content_hash = mix_u64(result.content_hash,
        static_cast<std::uint64_t>(result.overlay.tunnel_portal_count));
    for (const auto& vertex : result.overlay.vertices) {
        for (const float component : vertex.position) {
            result.content_hash = mix_u64(result.content_hash, std::bit_cast<std::uint32_t>(component));
        }
        for (const float component : vertex.color) {
            result.content_hash = mix_u64(result.content_hash, std::bit_cast<std::uint32_t>(component));
        }
    }
    for (const auto index : result.overlay.indices) {
        result.content_hash = mix_u64(result.content_hash, index);
    }
    for (const auto structural : result.overlay.structural_values) {
        result.content_hash = mix_u64(result.content_hash, structural);
    }
    if (water != nullptr) result.content_hash = mix_u64(result.content_hash, water->state_hash());
    return result;
}

MetroOverviewMesh build_metro_ground_fallback(
    const MetroGroundFootprint& footprint, double plane_y, double margin_m) {
    MetroOverviewMesh result;
    if (!footprint.valid || !metro_bounds_valid(footprint.bounds) ||
        !std::isfinite(plane_y)) return result;
    const double safe_margin = std::isfinite(margin_m) ? std::max(0.0, margin_m) : 0.0;
    transport::RoadWorldPosition center{};
    for (const auto& corner : footprint.corners) {
        center.x += corner.x * 0.25;
        center.y += corner.y * 0.25;
    }
    result.bounds = {std::numeric_limits<double>::max(), std::numeric_limits<double>::max(),
        std::numeric_limits<double>::lowest(), std::numeric_limits<double>::lowest()};
    const float y = static_cast<float>(plane_y);
    for (const auto& corner : footprint.corners) {
        const double dx = corner.x - center.x;
        const double dz = corner.y - center.y;
        const double length = std::hypot(dx, dz);
        const double scale = length > 1.0e-9 ? (length + safe_margin) / length : 1.0;
        const double x = center.x + dx * scale;
        const double z = center.y + dz * scale;
        result.terrain.vertices.push_back(
            {{static_cast<float>(x), y, static_cast<float>(z)}, {0.0F, 1.0F, 0.0F}});
        result.bounds.minimum_x = std::min(result.bounds.minimum_x, x);
        result.bounds.minimum_y = std::min(result.bounds.minimum_y, z);
        result.bounds.maximum_x = std::max(result.bounds.maximum_x, x);
        result.bounds.maximum_y = std::max(result.bounds.maximum_y, z);
    }
    // Footprint corners follow screen order: top-left, top-right,
    // bottom-right, bottom-left. Preserve their convex perspective shape so
    // no axis-aligned corner can rotate behind the camera and be clipped.
    result.terrain.indices = {0U, 1U, 3U, 1U, 2U, 3U};
    const auto visual = terrain::pack_terrain_visual(false,
        terrain::WaterBodyType::Lake, 1.0F, 0.5F);
    result.terrain_visual.assign(4U, visual);
    result.resolution = 2U;
    result.extent = std::max(result.bounds.maximum_x - result.bounds.minimum_x,
        result.bounds.maximum_y - result.bounds.minimum_y);
    result.core_vertex_count = result.terrain.vertices.size();
    result.core_index_count = result.terrain.indices.size();
    result.content_hash = 0x46414C4C4241434BULL;
    for (const auto& vertex : result.terrain.vertices) {
        for (const auto component : vertex.position)
            result.content_hash = mix_u64(result.content_hash,
                std::bit_cast<std::uint32_t>(component));
    }
    return result;
}

} // namespace metroplex::graphics
