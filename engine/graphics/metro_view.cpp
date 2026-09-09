#include "engine/graphics/metro_view.h"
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
    std::span<const OverviewWaterRibbonPoint> points) {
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
    constexpr float layer = 0.08F;
    const auto water_visual = terrain::pack_terrain_visual(
        true, terrain::WaterBodyType::River, 0.0F, 0.5F);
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
        mesh.vertices.push_back({{static_cast<float>(point.x - normal_x * half_width), y,
            static_cast<float>(point.z - normal_z * half_width)}, {0.0F, 1.0F, 0.0F}});
        mesh.vertices.push_back({{static_cast<float>(point.x + normal_x * half_width), y,
            static_cast<float>(point.z + normal_z * half_width)}, {0.0F, 1.0F, 0.0F}});
        visual.push_back(water_visual);
        visual.push_back(water_visual);
    }
    for (std::uint32_t index = 0U; index + 1U < points.size(); ++index) {
        const auto first = base + index * 2U;
        const auto second = first + 2U;
        mesh.indices.insert(mesh.indices.end(), {first, first + 1U, second,
            first + 1U, second + 1U, second});
    }
    return points.size() - 1U;
}

std::size_t append_lake_disc(TerrainRenderMesh& mesh, std::vector<std::uint8_t>& visual,
    const terrain::TerrainAuthoredLake& lake, double draw_height,
    std::uint32_t segment_count) {
    if (!std::isfinite(lake.world_x) || !std::isfinite(lake.world_z) ||
        !std::isfinite(lake.major_radius) || !std::isfinite(lake.minor_radius) ||
        !std::isfinite(lake.rotation) || !std::isfinite(draw_height) ||
        lake.major_radius <= 0.0 || lake.minor_radius <= 0.0 || segment_count < 12U) return 0U;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    const float y = static_cast<float>(draw_height + 0.12);
    const auto water_visual = terrain::pack_terrain_visual(
        true, terrain::WaterBodyType::Lake, 0.0F, 0.5F);
    mesh.vertices.push_back({{static_cast<float>(lake.world_x), y,
        static_cast<float>(lake.world_z)}, {0.0F, 1.0F, 0.0F}});
    visual.push_back(water_visual);
    const double cosine = std::cos(lake.rotation);
    const double sine = std::sin(lake.rotation);
    for (std::uint32_t segment = 0U; segment < segment_count; ++segment) {
        const double angle = std::numbers::pi * 2.0 *
            static_cast<double>(segment) / static_cast<double>(segment_count);
        const double local_x = std::cos(angle) * lake.major_radius;
        const double local_z = std::sin(angle) * lake.minor_radius;
        const double x = lake.world_x + local_x * cosine - local_z * sine;
        const double z = lake.world_z + local_x * sine + local_z * cosine;
        mesh.vertices.push_back({{static_cast<float>(x), y, static_cast<float>(z)},
            {0.0F, 1.0F, 0.0F}});
        visual.push_back(water_visual);
    }
    for (std::uint32_t segment = 0U; segment < segment_count; ++segment) {
        const auto first = base + 1U + segment;
        const auto second = base + 1U + (segment + 1U) % segment_count;
        // X/Z angles advance counter-clockwise when viewed from above. D3D's
        // terrain pass expects the opposite index order for an upward-facing
        // triangle; the previous order made the map-scale lake disappear
        // under back-face culling even though its metrics were non-zero.
        mesh.indices.insert(mesh.indices.end(), {base, second, first});
    }
    return segment_count;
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
    const double sin_pitch = std::sin(road_camera_maximum_pitch);
    const double cos_pitch = std::cos(road_camera_maximum_pitch);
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

bool metro_draw_buildings(MetroZoomBand band) noexcept {
    return band <= MetroZoomBand::Block;
}

bool metro_draw_local_roads(MetroZoomBand band) noexcept {
    return band <= MetroZoomBand::District;
}

bool metro_draw_overview(MetroZoomBand band) noexcept {
    (void)band;
    return true;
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
    std::uint32_t viewport_height, double target_plane_y) noexcept {
    MetroGroundFootprint result;
    if (viewport_width == 0U || viewport_height == 0U || !std::isfinite(target_plane_y)) return result;
    const std::array<std::array<double, 2>, 4> viewport_corners{{
        {0.0, 0.0}, {static_cast<double>(viewport_width), 0.0},
        {static_cast<double>(viewport_width), static_cast<double>(viewport_height)},
        {0.0, static_cast<double>(viewport_height)}}};
    RoadRenderBounds bounds{std::numeric_limits<double>::max(), std::numeric_limits<double>::max(),
        std::numeric_limits<double>::lowest(), std::numeric_limits<double>::lowest()};
    for (std::size_t index = 0; index < viewport_corners.size(); ++index) {
        double origin[3]{};
        double direction[3]{};
        camera.screen_ray(viewport_corners[index][0], viewport_corners[index][1], viewport_width, viewport_height,
            origin, direction);
        if (!std::isfinite(origin[0]) || !std::isfinite(origin[1]) || !std::isfinite(origin[2]) ||
            !std::isfinite(direction[0]) || !std::isfinite(direction[1]) || !std::isfinite(direction[2]) ||
            std::abs(direction[1]) <= 1.0e-9) return result;
        const double distance = (target_plane_y - origin[1]) / direction[1];
        if (!std::isfinite(distance) || distance < 0.0) return result;
        const double world_x = origin[0] + direction[0] * distance;
        const double world_z = origin[2] + direction[2] * distance;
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
    result.resolution = metro_overview_resolution;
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
    const double water_level = config.water_level;
    for (std::uint32_t z = 0; z < result.resolution; ++z) {
        for (std::uint32_t x = 0; x < result.resolution; ++x) {
            const double world_x = origin_x + static_cast<double>(x) * spacing;
            const double world_z = origin_z + static_cast<double>(z) * spacing;
            const auto index = static_cast<std::size_t>(z) * result.resolution + x;
            const auto surface = heightfield.sample_overview_surface(world_x, world_z);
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
            if (config.generator_version == terrain::terrain_generator_blueprint_version &&
                band >= MetroZoomBand::City) {
                if (authored.available && authored.water &&
                    authored.water_kind == terrain::TerrainWaterKind::Lake) {
                    // A dedicated smooth lake disc is appended below. Leaving
                    // the 97x97 classification active produces kilometre-scale
                    // rectangular shore steps around that disc.
                    classified = {};
                }
            }
            // The overview grid is much coarser than resident hydrology. A
            // thresholded D8 channel can therefore collapse to one coarse
            // vertex just outside the snapshot and expose its rectangular
            // boundary. RiverValley owns an authored lowland corridor, so use
            // that same continuous height gate for its map-scale water LOD,
            // independent of render residency or accumulation resolution.
            if (config.fixture == terrain::TerrainFixture::RiverValley &&
                config.generator_version != terrain::terrain_generator_blueprint_version) {
                classified.water = static_cast<double>(height) <= water_level + 2.5;
                classified.type = terrain::WaterBodyType::River;
                classified.surface_level = classified.water ?
                    std::max(static_cast<float>(water_level), height + 0.30F) : 0.0F;
            }
            if (classified.water && !water_body_renderable(config.fixture, classified.type)) classified = {};
            // The overview always remains under detailed terrain as a continuous
            // backdrop. A small vertical separation avoids depth fighting while
            // preserving the same large-scale shape at every zoom band.
            // Water is a material classification on this coarse mesh; retaining
            // the underlying terrain height guarantees ground coverage beneath
            // every wet sample even before a detailed water page is GPU-ready.
            const float draw_height = height - metro_overview_depth_separation_m;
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
            result.terrain.vertices.push_back({
                {static_cast<float>(world_x), draw_height, static_cast<float>(world_z)},
                {nx, ny, nz}});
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
    for (std::uint32_t z = 0; z + 1U < result.resolution; ++z) {
        for (std::uint32_t x = 0; x + 1U < result.resolution; ++x) {
            const auto a = z * result.resolution + x;
            const auto b = a + 1U;
            const auto c = a + result.resolution;
            const auto d = c + 1U;
            result.terrain.indices.insert(result.terrain.indices.end(), {a, c, b, b, c, d});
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
    if (config.generator_version == terrain::terrain_generator_blueprint_version &&
        band >= MetroZoomBand::City) {
        const auto waterways = heightfield.authored_waterways();
        const auto overview_surface_height = [&](double world_x, double world_z) {
            const double gx = std::clamp((world_x - origin_x) / spacing, 0.0,
                static_cast<double>(cells));
            const double gz = std::clamp((world_z - origin_z) / spacing, 0.0,
                static_cast<double>(cells));
            const auto x0 = static_cast<std::uint32_t>(std::floor(gx));
            const auto z0 = static_cast<std::uint32_t>(std::floor(gz));
            const auto x1 = std::min(x0 + 1U, cells);
            const auto z1 = std::min(z0 + 1U, cells);
            const double tx = gx - static_cast<double>(x0);
            const double tz = gz - static_cast<double>(z0);
            const auto at = [&](std::uint32_t x, std::uint32_t z) {
                return static_cast<double>(heights[static_cast<std::size_t>(z) *
                    result.resolution + x]);
            };
            const double north = at(x0, z0) + (at(x1, z0) - at(x0, z0)) * tx;
            const double south = at(x0, z1) + (at(x1, z1) - at(x0, z1)) * tx;
            return north + (south - north) * tz - metro_overview_depth_separation_m;
        };
        const auto visible_water_height = [&](double x, double z, double water_height,
            double width) {
            const double half_width = width * 0.5;
            const double overview_height = std::max({
                overview_surface_height(x, z),
                overview_surface_height(x - half_width, z),
                overview_surface_height(x + half_width, z),
                overview_surface_height(x, z - half_width),
                overview_surface_height(x, z + half_width)});
            // Sub-metre separation collapses in the far camera depth range and
            // presents as broken blue dashes. This affects only the Overview
            // representation; detailed water retains its authored elevation.
            // City and Metropolitan use a very deep projection range. Keep the
            // map-scale water layer one coarse relief step above the terrain so
            // it cannot disappear behind the bilinear surface between samples.
            // This lift is never used by the detailed water representation.
            const double depth_clearance = band >= MetroZoomBand::Metropolitan ? 96.0 : 48.0;
            return std::max(water_height, overview_height + depth_clearance);
        };
        const auto interpolate = [](double a, double b, double t) {
            return a + (b - a) * t;
        };
        for (const auto& waterway : waterways) {
            const auto& river = waterway.centerline;
            const double minimum_width = waterway.main_channel ?
                (band >= MetroZoomBand::Metropolitan ? 160.0 : 90.0) :
                (band >= MetroZoomBand::Metropolitan ? 0.0 : 24.0);
            const double maximum_segment_length = band >= MetroZoomBand::Metropolitan ?
                220.0 : 120.0;
            std::vector<OverviewWaterRibbonPoint> strip;
            const auto flush_strip = [&] {
                const auto segments = append_water_strip(result.terrain, result.terrain_visual, strip);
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
                    strip.push_back({x, z, visible_water_height(x, z, water_height, width), width});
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
            const auto segments = band >= MetroZoomBand::Metropolitan ? 48U : 64U;
            const double cosine = std::cos(lake.rotation);
            const double sine = std::sin(lake.rotation);
            const double depth_clearance = band >= MetroZoomBand::Metropolitan ? 96.0 : 48.0;
            double draw_height = lake.water_surface;
            constexpr std::uint32_t height_samples = 32U;
            for (std::uint32_t sample = 0U; sample < height_samples; ++sample) {
                const double angle = std::numbers::pi * 2.0 *
                    static_cast<double>(sample) / static_cast<double>(height_samples);
                const double local_x = std::cos(angle) * lake.major_radius;
                const double local_z = std::sin(angle) * lake.minor_radius;
                const double x = lake.world_x + local_x * cosine - local_z * sine;
                const double z = lake.world_z + local_x * sine + local_z * cosine;
                draw_height = std::max(draw_height,
                    overview_surface_height(x, z) + depth_clearance);
            }
            result.authored_lake_triangles += append_lake_disc(result.terrain,
                result.terrain_visual, lake, draw_height, segments);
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

} // namespace metroplex::graphics
