#include "engine/core/log.h"
#include "engine/core/profiling.h"
#include "engine/jobs/job_system.h"
#include "engine/graphics/dx12/dx12_renderer.h"
#include "engine/graphics/road_render.h"
#include "engine/graphics/road_activity.h"
#include "engine/graphics/rail_render.h"
#include "engine/app/rail_vertical_slice.h"
#include "engine/app/render_benchmark_rail_fixture.h"
#include "engine/app/population_city_fixture.h"
#include "engine/graphics/road_visuals.h"
#include "engine/graphics/residential_buildings.h"
#include "engine/graphics/generalized_buildings.h"
#include "engine/graphics/parcel_buildings.h"
#include "engine/graphics/terrain_render.h"
#include "engine/graphics/metro_view.h"
#include "engine/graphics/japan_night_showcase.h"
#include "engine/graphics/day_night.h"
#include "engine/economy/aggregate_economy.h"
#include "engine/land_use/residential_housing.h"
#include "engine/land_use/land_value.h"
#include "engine/civic/civic_services.h"
#include "engine/civic/civic_outcomes.h"
#include "engine/land_use/zoning.h"
#include "engine/platform/windows/win32_window.h"
#if defined(METROPLEX_WEB_UI_AVAILABLE)
#include "engine/platform/windows/webview2_host.h"
#include "engine/platform/windows/ui_screenshot.h"
#endif
#include "engine/transport/congestion_assignment.h"
#include "engine/transport/transport_demand.h"
#include "engine/transport/goods_flow.h"
#include "engine/building/building_development.h"
#include "engine/building/parcel_building.h"
#include "engine/building/zoned_parcel_bridge.h"
#include "engine/corridor/corridor_save.h"
#include "engine/corridor/road_builder.h"

// Keep the visual integration translation unit coupled to aggregate freight state layout changes.
#include "engine/finance/municipal_finance.h"
#include "engine/transport/road_tool.h"
#include "engine/transport/road_preview.h"
#include "engine/transport/road_corridor.h"
#include "engine/land_use/zoning_placement.h"
#include "engine/placement/placement_solver.h"
#include "engine/rail/rail_line_builder.h"
#include "engine/rail/rail_network.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/terrain/terrain_edit.h"
#include "engine/terrain/road_construction.h"
#include "engine/terrain/hydrology.h"
#include "engine/terrain/water_geography.h"
#include "engine/terrain/terrain_material.h"
#include "engine/assets/published_asset_catalog.h"
#include "engine/graphics/asset_preview.h"
#include "engine/assets/growable_buildings.h"
#include "engine/graphics/growable_building_mesh.h"
#include "engine/graphics/parcel_life_dressing.h"
#include "engine/power/power_utility.h"
#include "engine/water/water_utility.h"
#include "engine/utilities/starter_utilities.h"
#include "engine/ui/player_ui.h"
#include "engine/ui/player_ui_render.h"
#include "engine/ui/data_visualization.h"
#include "engine/ui/management_ui.h"
#include "engine/ui/notification_center.h"
#include "engine/ui/advisor_news.h"
#include "engine/game/game_session.h"
#include "engine/audio/audio_runtime.h"
#include "engine/audio/audio_system.h"
#include "engine/shipping/runtime_paths.h"
#include "engine/shipping/settings.h"
#include "engine/shipping/save_manager.h"
#include "engine/shipping/build_info.h"
#include "engine/persistence/world_save.h"

#include <Windows.h>

#include <exception>
#include <filesystem>
#include <fstream>
#include <format>
#include <iomanip>
#include <chrono>
#include <charconv>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <deque>
#include <limits>
#include <map>
#include <mutex>
#include <numbers>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>
#include <optional>
#include <numeric>
#include <stdexcept>
#include <thread>
#include <tuple>
#include <utility>
#include <unordered_set>
#include <unordered_map>
#include <vector>

namespace {
enum class TerrainToolMode : std::uint8_t {
    None,
    Raise,
    Lower,
    Level,
    Smooth,
    Slope
};

std::string_view terrain_tool_mode_name(TerrainToolMode mode) noexcept {
    switch (mode) {
    case TerrainToolMode::Raise: return "Raise";
    case TerrainToolMode::Lower: return "Lower";
    case TerrainToolMode::Level: return "Level";
    case TerrainToolMode::Smooth: return "Smooth";
    case TerrainToolMode::Slope: return "Slope";
    case TerrainToolMode::None: return "None";
    }
    return "None";
}

using RailWorldPoint = metroplex::transport::RoadWorldPosition;

constexpr double rail_auto_curve_maximum_angle_degrees = 52.0;
constexpr double rail_station_port_snap_minimum_radius = 1.75;
constexpr double rail_station_port_snap_maximum_radius = 4.0;

double rail_path_length(std::span<const RailWorldPoint> points) noexcept {
    double result = 0.0;
    for (std::size_t index = 1U; index < points.size(); ++index)
        result += std::hypot(points[index].x - points[index - 1U].x,
            points[index].y - points[index - 1U].y);
    return result;
}

std::vector<RailWorldPoint> rail_sample_quadratic(const RailWorldPoint& start,
    const RailWorldPoint& control, const RailWorldPoint& end) {
    const double control_length = std::hypot(control.x - start.x, control.y - start.y) +
        std::hypot(end.x - control.x, end.y - control.y);
    const auto segment_count = static_cast<std::size_t>(std::clamp(
        static_cast<int>(std::ceil(control_length / 2.5)), 1, 32));
    std::vector<RailWorldPoint> result;
    result.reserve(segment_count + 1U);
    result.push_back(start);
    for (std::size_t segment = 1U; segment <= segment_count; ++segment) {
        const double t = static_cast<double>(segment) / static_cast<double>(segment_count);
        const double inverse = 1.0 - t;
        result.push_back({inverse * inverse * start.x + 2.0 * inverse * t * control.x + t * t * end.x,
            inverse * inverse * start.y + 2.0 * inverse * t * control.y + t * t * end.y});
    }
    return result;
}

std::vector<RailWorldPoint> rail_sample_cubic(const RailWorldPoint& start,
    const RailWorldPoint& start_handle, const RailWorldPoint& end_handle,
    const RailWorldPoint& end) {
    const double control_length = std::hypot(start_handle.x - start.x, start_handle.y - start.y) +
        std::hypot(end_handle.x - start_handle.x, end_handle.y - start_handle.y) +
        std::hypot(end.x - end_handle.x, end.y - end_handle.y);
    const auto segment_count = static_cast<std::size_t>(std::clamp(
        static_cast<int>(std::ceil(control_length / 2.5)), 1, 32));
    std::vector<RailWorldPoint> result;
    result.reserve(segment_count + 1U);
    result.push_back(start);
    for (std::size_t segment = 1U; segment <= segment_count; ++segment) {
        const double t = static_cast<double>(segment) / static_cast<double>(segment_count);
        const double inverse = 1.0 - t;
        result.push_back({
            inverse * inverse * inverse * start.x + 3.0 * inverse * inverse * t * start_handle.x +
                3.0 * inverse * t * t * end_handle.x + t * t * t * end.x,
            inverse * inverse * inverse * start.y + 3.0 * inverse * inverse * t * start_handle.y +
                3.0 * inverse * t * t * end_handle.y + t * t * t * end.y});
    }
    return result;
}

std::vector<RailWorldPoint> rail_offset_path(std::span<const RailWorldPoint> points,
    double offset) {
    std::vector<RailWorldPoint> result;
    if (points.size() < 2U) return result;
    result.reserve(points.size());
    const auto direction_at = [&points](std::size_t first, std::size_t second) {
        const double dx = points[second].x - points[first].x;
        const double dz = points[second].y - points[first].y;
        const double length = std::hypot(dx, dz);
        return std::array<double, 2U>{length > 1.0e-8 ? dx / length : 0.0,
            length > 1.0e-8 ? dz / length : 0.0};
    };
    for (std::size_t index = 0U; index < points.size(); ++index) {
        const auto previous = index == 0U ? direction_at(0U, 1U) : direction_at(index - 1U, index);
        const auto next = index + 1U == points.size() ? previous : direction_at(index, index + 1U);
        double tangent_x = previous[0] + next[0];
        double tangent_z = previous[1] + next[1];
        const double tangent_length = std::hypot(tangent_x, tangent_z);
        if (tangent_length <= 1.0e-8) {
            tangent_x = next[0];
            tangent_z = next[1];
        } else {
            tangent_x /= tangent_length;
            tangent_z /= tangent_length;
        }
        const double normal_x = -tangent_z;
        const double normal_z = tangent_x;
        const double segment_normal_x = -previous[1];
        const double segment_normal_z = previous[0];
        const double denominator = normal_x * segment_normal_x + normal_z * segment_normal_z;
        const double miter = std::clamp(offset / (std::abs(denominator) > 0.45 ? denominator :
            (denominator < 0.0 ? -0.45 : 0.45)), -std::abs(offset) * 2.2, std::abs(offset) * 2.2);
        result.push_back({points[index].x + normal_x * miter, points[index].y + normal_z * miter});
    }
    return result;
}

// A double-track build that starts or ends on a station port cannot use the
// usual normal offset: that would move the endpoint away from the other real
// station rail.  Instead, carry the resolved port displacement along the
// already-sampled path.  With today's fixed station orientation both endpoint
// displacements are equal, but interpolating them also keeps a future rotated
// station pair smooth and deterministic.
std::vector<RailWorldPoint> rail_paired_station_path(std::span<const RailWorldPoint> primary,
    const std::optional<RailWorldPoint>& paired_start,
    const std::optional<RailWorldPoint>& paired_end) {
    std::vector<RailWorldPoint> result;
    if (primary.size() < 2U || (!paired_start && !paired_end)) return result;
    const auto length = rail_path_length(primary);
    if (!std::isfinite(length) || length <= 1.0e-8) return result;

    const RailWorldPoint start_delta = paired_start ? RailWorldPoint{
        paired_start->x - primary.front().x, paired_start->y - primary.front().y} :
        RailWorldPoint{paired_end->x - primary.back().x, paired_end->y - primary.back().y};
    const RailWorldPoint end_delta = paired_end ? RailWorldPoint{
        paired_end->x - primary.back().x, paired_end->y - primary.back().y} : start_delta;
    if (!std::isfinite(start_delta.x) || !std::isfinite(start_delta.y) ||
        !std::isfinite(end_delta.x) || !std::isfinite(end_delta.y)) return result;

    result.reserve(primary.size());
    double travelled = 0.0;
    for (std::size_t index = 0U; index < primary.size(); ++index) {
        if (index > 0U) travelled += std::hypot(primary[index].x - primary[index - 1U].x,
            primary[index].y - primary[index - 1U].y);
        const auto t = std::clamp(travelled / length, 0.0, 1.0);
        result.push_back({primary[index].x + start_delta.x + (end_delta.x - start_delta.x) * t,
            primary[index].y + start_delta.y + (end_delta.y - start_delta.y) * t});
    }
    if (paired_start) result.front() = *paired_start;
    if (paired_end) result.back() = *paired_end;
    return result;
}

bool rail_path_has_constructible_segments(std::span<const RailWorldPoint> points) noexcept {
    if (points.size() < 2U) return false;
    for (std::size_t index = 1U; index < points.size(); ++index) {
        const auto length = std::hypot(points[index].x - points[index - 1U].x,
            points[index].y - points[index - 1U].y);
        if (!std::isfinite(length) || length < 0.5) return false;
    }
    return true;
}

bool append_rail_preview_mesh(metroplex::graphics::RoadRenderMesh& destination,
    const metroplex::graphics::RoadRenderMesh& source) {
    const auto maximum_vertices = static_cast<std::size_t>(
        std::numeric_limits<std::uint32_t>::max());
    if (source.vertices.size() > maximum_vertices - destination.vertices.size()) return false;
    if (destination.structural_values.size() != destination.vertices.size())
        destination.structural_values.resize(destination.vertices.size(), 0U);
    const auto base = static_cast<std::uint32_t>(destination.vertices.size());
    destination.vertices.insert(destination.vertices.end(), source.vertices.begin(), source.vertices.end());
    destination.indices.reserve(destination.indices.size() + source.indices.size());
    for (const auto index : source.indices) destination.indices.push_back(base + index);
    if (source.structural_values.size() == source.vertices.size()) {
        destination.structural_values.insert(destination.structural_values.end(),
            source.structural_values.begin(), source.structural_values.end());
    } else {
        destination.structural_values.insert(destination.structural_values.end(),
            source.vertices.size(), 0U);
    }
    destination.bridge_deck_vertices += source.bridge_deck_vertices;
    destination.pier_count += source.pier_count;
    destination.cantilever_pier_count += source.cantilever_pier_count;
    destination.portal_pier_count += source.portal_pier_count;
    destination.tunnel_portal_count += source.tunnel_portal_count;
    destination.guardrail_sections += source.guardrail_sections;
    destination.fence_sections += source.fence_sections;
    destination.streetlight_count += source.streetlight_count;
    destination.speed_sign_count += source.speed_sign_count;
    destination.traffic_signal_count += source.traffic_signal_count;
    destination.pedestrian_signal_count += source.pedestrian_signal_count;
    destination.bollard_count += source.bollard_count;
    destination.hydrant_count += source.hydrant_count;
    destination.curve_mirror_count += source.curve_mirror_count;
    destination.roadside_marking_count += source.roadside_marking_count;
    destination.utility_pole_count += source.utility_pole_count;
    destination.ground_equipment_count += source.ground_equipment_count;
    return true;
}

std::vector<metroplex::graphics::TerrainRenderCutout> tunnel_terrain_cutouts(
    const metroplex::transport::RoadNetworkSource& source,
    const metroplex::terrain::TerrainHeightfield& terrain) {
    std::vector<metroplex::graphics::TerrainRenderCutout> result;
    for (const auto& segment : source.segments()) {
        if (segment.elevation_mode != metroplex::transport::RoadElevationMode::Fixed &&
            segment.grade != metroplex::transport::RoadGrade::GradeSeparated) continue;
        const auto elevation = metroplex::terrain::build_road_elevation_profile(terrain, source, segment);
        if (!elevation.complete) continue;
        const auto alignment = metroplex::terrain::build_road_infrastructure_alignment(
            terrain, source, segment, elevation);
        for (const auto& portal : metroplex::transport::build_tunnel_portals(alignment)) {
            const auto tunnel_direction = portal.enters_tunnel ? 1.0 : -1.0;
            // Keep this opening shorter and narrower than the opaque shell
            // generated by road_render.cpp. Every removed terrain triangle is
            // therefore backed by concrete or the dark tunnel mouth.
            constexpr double outside_reveal = 0.40;
            constexpr double inside_reveal = 2.20;
            const auto half_length = (outside_reveal + inside_reveal) * 0.5;
            const auto center_offset = (inside_reveal - outside_reveal) * 0.5;
            result.push_back({
                portal.x + portal.tangent_x * tunnel_direction * center_offset,
                portal.z + portal.tangent_z * tunnel_direction * center_offset,
                portal.tangent_x * tunnel_direction,
                portal.tangent_z * tunnel_direction,
                half_length,
                portal.opening_width * 0.5 + 0.45,
                // Only remove terrain up to the portal crown.  A very large
                // sentinel here cuts unrelated hillside triangles and leaves
                // an oversized void around the entrance; the opaque portal
                // shell remains responsible for the actual opening.
                portal.elevation + portal.opening_height + 0.50});
        }
    }
    return result;
}

metroplex::graphics::RoadRenderMesh preview_mesh(const metroplex::transport::RoadPlacementPreview& placement,
    const metroplex::terrain::TerrainHeightfield* terrain,
    const metroplex::corridor::RuntimeCorridorType* runtime = nullptr,
    const metroplex::transport::RoadSnapSettings* snap_settings = nullptr) {
    using namespace metroplex::transport;
    const auto& request = placement.request;
    if (request.points.size() < 2U) return {};
    RoadNetworkSource preview;
    preview.add_node({1, request.points.front(), {}});
    preview.add_node({2, request.points.back(), {}});
    RoadSourceSegment segment{1, 1, 2, request.profile, request.directionality, request.capacity,
        request.free_flow_cost, {}, request.grade, request.curve, request.elevation_mode, request.fixed_elevation,
        request.linear_vertical_profile, request.fixed_elevation_end};
    preview.add_segment(segment);
    auto mesh = metroplex::graphics::build_road_segment_mesh(
        preview, *preview.find_segment(1), nullptr, terrain, runtime);
    auto color = placement.valid ? std::array{0.15f, 0.85f, 1.0f} : std::array{1.0f, 0.12f, 0.12f};
    if (terrain != nullptr && placement.valid) {
        const auto& diagnostic = placement.terrain;
        if (diagnostic.classification == metroplex::terrain::RoadConstructionClass::BridgeCandidate) color = {0.25f, 0.65f, 1.0f};
        else if (diagnostic.classification == metroplex::terrain::RoadConstructionClass::TunnelCandidate) color = {0.65f, 0.30f, 0.85f};
        else if (diagnostic.classification == metroplex::terrain::RoadConstructionClass::RequiresIntervention) color = {1.0f, 0.18f, 0.12f};
        else if (diagnostic.classification == metroplex::terrain::RoadConstructionClass::SurfaceWithEarthwork) color = {1.0f, 0.68f, 0.12f};
    }
    for (auto& vertex : mesh.vertices) { vertex.color[0] = color[0]; vertex.color[1] = color[1]; vertex.color[2] = color[2]; }

    const auto preview_height = [&request, terrain](metroplex::transport::RoadWorldPosition point,
        double along) {
        double height = 0.0;
        if (request.elevation_mode == RoadElevationMode::Fixed) {
            height = request.fixed_elevation;
            if (request.linear_vertical_profile) {
                height += (request.fixed_elevation_end - request.fixed_elevation) *
                    road_vertical_profile_blend(std::clamp(along, 0.0, 1.0));
            }
        } else if (terrain != nullptr) {
            height = terrain->sample_height(point.x, point.y).height;
        }
        if (request.grade == RoadGrade::GradeSeparated) height += 0.18;
        return height + 0.28;
    };
    const auto add_vertex = [&mesh](RoadWorldPosition point, double height,
        std::array<float, 4> vertex_color) {
        metroplex::graphics::RoadRenderVertex vertex{};
        vertex.position[0] = static_cast<float>(point.x);
        vertex.position[1] = static_cast<float>(height);
        vertex.position[2] = static_cast<float>(point.y);
        for (std::size_t channel = 0U; channel < vertex_color.size(); ++channel)
            vertex.color[channel] = vertex_color[channel];
        mesh.vertices.push_back(vertex);
        mesh.structural_values.push_back(0U);
    };
    const auto line = [&mesh, &add_vertex](RoadWorldPosition from, RoadWorldPosition to,
        double from_height, double to_height, double width, std::array<float, 4> line_color) {
        const auto dx = to.x - from.x;
        const auto dz = to.y - from.y;
        const auto length = std::hypot(dx, dz);
        if (length <= 1.0e-8) return;
        const auto nx = -dz / length * width * 0.5;
        const auto nz = dx / length * width * 0.5;
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        add_vertex({from.x + nx, from.y + nz}, from_height, line_color);
        add_vertex({from.x - nx, from.y - nz}, from_height, line_color);
        add_vertex({to.x - nx, to.y - nz}, to_height, line_color);
        add_vertex({to.x + nx, to.y + nz}, to_height, line_color);
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U,
            base, base + 2U, base + 3U});
    };
    const auto dashed_line = [&line](RoadWorldPosition from, RoadWorldPosition to,
        double from_height, double to_height, double width, std::array<float, 4> line_color,
        double dash = 0.75, double gap = 0.55) {
        const auto dx = to.x - from.x;
        const auto dz = to.y - from.y;
        const auto length = std::hypot(dx, dz);
        if (length <= 1.0e-8) return;
        for (double distance = 0.0; distance < length; distance += dash + gap) {
            const auto end_distance = std::min(length, distance + dash);
            const auto a = distance / length;
            const auto b = end_distance / length;
            line({from.x + dx * a, from.y + dz * a}, {from.x + dx * b, from.y + dz * b},
                from_height + (to_height - from_height) * a,
                from_height + (to_height - from_height) * b, width, line_color);
        }
    };
    const auto ring = [&line](RoadWorldPosition centre, double height, double radius,
        std::array<float, 4> ring_color, bool dotted = false) {
        constexpr std::size_t sections = 32U;
        constexpr double tau = 6.28318530717958647692;
        for (std::size_t index = 0U; index < sections; ++index) {
            if (dotted && index % 2U != 0U) continue;
            const auto a = tau * static_cast<double>(index) / static_cast<double>(sections);
            const auto b = tau * static_cast<double>(index + 1U) / static_cast<double>(sections);
            line({centre.x + std::cos(a) * radius, centre.y + std::sin(a) * radius},
                {centre.x + std::cos(b) * radius, centre.y + std::sin(b) * radius},
                height, height, 0.10, ring_color);
        }
    };
    const auto marker = [&mesh, &add_vertex, &preview_height](RoadWorldPosition point,
        double along, std::array<float, 4> marker_color) {
        constexpr float radius = 0.20F;
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        const auto height = preview_height(point, along);
        add_vertex({point.x - radius, point.y - radius}, height, marker_color);
        add_vertex({point.x + radius, point.y - radius}, height, marker_color);
        add_vertex({point.x + radius, point.y + radius}, height, marker_color);
        add_vertex({point.x - radius, point.y + radius}, height, marker_color);
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    };
    const auto start = request.points.front();
    const auto endpoint = request.points.back();
    const auto start_height = preview_height(start, 0.0);
    const auto end_height = preview_height(endpoint, 1.0);
    const auto dx = endpoint.x - start.x;
    const auto dz = endpoint.y - start.y;
    const auto length = std::hypot(dx, dz);
    const std::array<float, 4> guide_color{0.10F, 0.76F, 1.0F, 0.84F};
    const std::array<float, 4> grid_color{0.18F, 0.68F, 1.0F, 0.42F};
    if (snap_settings != nullptr && snap_settings->enabled) {
        if ((snap_settings->guideline || snap_settings->orthogonal) && length > 1.0e-8) {
            const auto ux = dx / length;
            const auto uz = dz / length;
            dashed_line({start.x - ux * 20.0, start.y - uz * 20.0}, start,
                start_height, start_height, 0.09, guide_color);
            dashed_line(endpoint, {endpoint.x + ux * 28.0, endpoint.y + uz * 28.0},
                end_height, end_height, 0.09, guide_color);
        }
        if (snap_settings->grid && snap_settings->grid_size > 0.0) {
            const auto spacing = std::max(0.5, snap_settings->grid_size);
            const auto extent = std::max(5.0, spacing * 5.0);
            const auto centre_x = std::round(endpoint.x / spacing) * spacing;
            const auto centre_z = std::round(endpoint.y / spacing) * spacing;
            for (double offset = -extent; offset <= extent + 1.0e-8; offset += spacing) {
                dashed_line({centre_x - extent, centre_z + offset},
                    {centre_x + extent, centre_z + offset}, end_height, end_height,
                    0.045, grid_color, 0.28, 0.42);
                dashed_line({centre_x + offset, centre_z - extent},
                    {centre_x + offset, centre_z + extent}, end_height, end_height,
                    0.045, grid_color, 0.28, 0.42);
            }
        }
        if (snap_settings->length && length > 1.0e-8)
            ring(start, start_height, length, grid_color, true);
    }
    if (placement.edit.snapped_points.size() >= 2U) {
        const auto snap_color = placement.edit.snap_node != 0U ?
            std::array<float, 4>{0.20F, 1.0F, 0.38F, 0.92F} :
            std::array<float, 4>{0.25F, 0.72F, 1.0F, 0.92F};
        marker(placement.edit.snapped_points.front(), 0.0, snap_color);
        marker(placement.edit.snapped_points.back(), 1.0, snap_color);
        if (placement.edit.snap_node != 0U || placement.edit.snap_segment != 0U) {
            ring(placement.edit.snapped_points.back(), end_height,
                placement.edit.snap_node != 0U ? 0.85 : 0.62, snap_color);
            ring(placement.edit.snapped_points.back(), end_height,
                placement.edit.snap_node != 0U ? 1.18 : 0.92, snap_color, true);
        }
    }
    for (const auto point : placement.edit.intersection_points)
        marker(point, 0.5, {1.0F, 0.86F, 0.18F, 0.95F});
    return mesh;
}

void append_road_cursor(metroplex::graphics::RoadRenderMesh& mesh,
    metroplex::transport::RoadWorldPosition centre, double elevation,
    double radius, bool snapped, bool valid) {
    using metroplex::graphics::RoadRenderVertex;
    constexpr std::size_t sections = 48U;
    constexpr double tau = 6.28318530717958647692;
    const auto color = !valid ? std::array<float, 4>{1.0F, 0.14F, 0.14F, 0.96F} :
        snapped ? std::array<float, 4>{0.22F, 1.0F, 0.46F, 0.98F} :
        std::array<float, 4>{0.10F, 0.80F, 1.0F, 0.94F};
    const auto inner = radius * 0.80;
    const auto height = elevation + 0.32;
    const auto add_vertex = [&mesh, &color, height](double x, double z) {
        RoadRenderVertex vertex{};
        vertex.position[0] = static_cast<float>(x);
        vertex.position[1] = static_cast<float>(height);
        vertex.position[2] = static_cast<float>(z);
        for (std::size_t channel = 0U; channel < color.size(); ++channel)
            vertex.color[channel] = color[channel];
        mesh.vertices.push_back(vertex);
        mesh.structural_values.push_back(0U);
    };
    for (std::size_t index = 0U; index < sections; ++index) {
        const auto a = tau * static_cast<double>(index) / static_cast<double>(sections);
        const auto b = tau * static_cast<double>(index + 1U) / static_cast<double>(sections);
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        add_vertex(centre.x + std::cos(a) * inner, centre.y + std::sin(a) * inner);
        add_vertex(centre.x + std::cos(a) * radius, centre.y + std::sin(a) * radius);
        add_vertex(centre.x + std::cos(b) * radius, centre.y + std::sin(b) * radius);
        add_vertex(centre.x + std::cos(b) * inner, centre.y + std::sin(b) * inner);
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U,
            base, base + 2U, base + 3U});
    }
    // A small centre disc makes the exact snap point readable even when the
    // surrounding road surface has similar colours.
    const auto centre_base = static_cast<std::uint32_t>(mesh.vertices.size());
    add_vertex(centre.x, centre.y);
    constexpr double dot_radius_scale = 0.13;
    for (std::size_t index = 0U; index <= sections; ++index) {
        const auto angle = tau * static_cast<double>(index) / static_cast<double>(sections);
        add_vertex(centre.x + std::cos(angle) * radius * dot_radius_scale,
            centre.y + std::sin(angle) * radius * dot_radius_scale);
    }
    for (std::size_t index = 0U; index < sections; ++index) {
        mesh.indices.insert(mesh.indices.end(), {centre_base,
            centre_base + static_cast<std::uint32_t>(index) + 1U,
            centre_base + static_cast<std::uint32_t>(index) + 2U});
    }
}

metroplex::graphics::RoadRenderMesh terrain_brush_mesh(
    const metroplex::terrain::TerrainHeightfield& terrain,
    const metroplex::terrain::TerrainBrush& brush,
    TerrainToolMode mode,
    bool slope_start_pending) {
    using metroplex::graphics::RoadRenderMesh;
    using metroplex::graphics::RoadRenderVertex;
    RoadRenderMesh mesh;
    constexpr std::size_t sections = 64U;
    constexpr double tau = 6.28318530717958647692;
    const auto main_color = mode == TerrainToolMode::Lower ?
        std::array<float, 4>{1.0F, 0.44F, 0.18F, 0.90F} :
        mode == TerrainToolMode::Level ? std::array<float, 4>{0.40F, 0.82F, 1.0F, 0.90F} :
        mode == TerrainToolMode::Smooth ? std::array<float, 4>{0.72F, 0.48F, 1.0F, 0.90F} :
        mode == TerrainToolMode::Slope ? std::array<float, 4>{1.0F, 0.82F, 0.22F, 0.92F} :
        std::array<float, 4>{0.20F, 1.0F, 0.48F, 0.90F};
    const auto add_vertex = [&mesh](double x, double y, double z,
        const std::array<float, 4>& color) {
        RoadRenderVertex vertex{};
        vertex.position[0] = static_cast<float>(x);
        vertex.position[1] = static_cast<float>(y);
        vertex.position[2] = static_cast<float>(z);
        std::copy(color.begin(), color.end(), vertex.color);
        mesh.vertices.push_back(vertex);
        mesh.structural_values.push_back(0U);
    };
    const auto surface_height = [&terrain](double x, double z) {
        return static_cast<double>(terrain.sample_render_height(x, z)) + 0.24;
    };
    const auto append_ring = [&](double cx, double cz, double radius, double width,
        std::array<float, 4> color, bool dotted) {
        const auto inner = std::max(0.01, radius - width);
        for (std::size_t index = 0U; index < sections; ++index) {
            if (dotted && index % 2U != 0U) continue;
            const auto a = tau * static_cast<double>(index) / static_cast<double>(sections);
            const auto b = tau * static_cast<double>(index + 1U) / static_cast<double>(sections);
            const auto ax0 = cx + std::cos(a) * inner;
            const auto az0 = cz + std::sin(a) * inner;
            const auto ax1 = cx + std::cos(a) * radius;
            const auto az1 = cz + std::sin(a) * radius;
            const auto bx1 = cx + std::cos(b) * radius;
            const auto bz1 = cz + std::sin(b) * radius;
            const auto bx0 = cx + std::cos(b) * inner;
            const auto bz0 = cz + std::sin(b) * inner;
            const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
            add_vertex(ax0, surface_height(ax0, az0), az0, color);
            add_vertex(ax1, surface_height(ax1, az1), az1, color);
            add_vertex(bx1, surface_height(bx1, bz1), bz1, color);
            add_vertex(bx0, surface_height(bx0, bz0), bz0, color);
            mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U,
                base, base + 2U, base + 3U});
        }
    };
    const auto append_disc = [&](double cx, double cz, double radius,
        std::array<float, 4> color) {
        color[3] = 0.13F;
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        add_vertex(cx, surface_height(cx, cz), cz, color);
        for (std::size_t index = 0U; index <= sections; ++index) {
            const auto angle = tau * static_cast<double>(index) / static_cast<double>(sections);
            const auto x = cx + std::cos(angle) * radius;
            const auto z = cz + std::sin(angle) * radius;
            add_vertex(x, surface_height(x, z), z, color);
        }
        for (std::size_t index = 0U; index < sections; ++index)
            mesh.indices.insert(mesh.indices.end(), {base, base + static_cast<std::uint32_t>(index) + 1U,
                base + static_cast<std::uint32_t>(index) + 2U});
    };
    const auto append_line = [&](double ax, double az, double bx, double bz,
        double width, std::array<float, 4> color) {
        const auto dx = bx - ax;
        const auto dz = bz - az;
        const auto length = std::hypot(dx, dz);
        if (length <= 1.0e-6) return;
        const auto nx = -dz / length * width * 0.5;
        const auto nz = dx / length * width * 0.5;
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        add_vertex(ax + nx, surface_height(ax + nx, az + nz), az + nz, color);
        add_vertex(ax - nx, surface_height(ax - nx, az - nz), az - nz, color);
        add_vertex(bx - nx, surface_height(bx - nx, bz - nz), bz - nz, color);
        add_vertex(bx + nx, surface_height(bx + nx, bz + nz), bz + nz, color);
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U,
            base, base + 2U, base + 3U});
    };

    append_disc(brush.center_x, brush.center_z, brush.radius, main_color);
    append_ring(brush.center_x, brush.center_z, brush.radius,
        std::clamp(brush.radius * 0.055, 0.08, 0.35), main_color, false);
    append_ring(brush.center_x, brush.center_z, brush.radius * 0.58,
        std::clamp(brush.radius * 0.025, 0.04, 0.16), main_color, true);
    if (mode == TerrainToolMode::Slope && slope_start_pending) {
        append_line(brush.center_x, brush.center_z, brush.end_x, brush.end_z,
            std::clamp(brush.radius * 0.06, 0.10, 0.42), main_color);
        append_ring(brush.end_x, brush.end_z,
            std::clamp(brush.radius * 0.22, 0.32, 1.20), 0.10, main_color, false);
    }
    return mesh;
}

enum class PlacementPreviewStyle : std::uint8_t { Civic, WaterPlant, SewagePlant, OilPowerPlant };

metroplex::graphics::RoadRenderMesh placement_preview_mesh(const metroplex::placement::PlacementResult& placement,
    const metroplex::terrain::TerrainHeightfield* terrain,
    PlacementPreviewStyle style = PlacementPreviewStyle::Civic) {
    metroplex::graphics::RoadRenderMesh mesh;
    const auto& footprint = placement.footprint;
    const auto c = std::cos(footprint.rotation);
    const auto s = std::sin(footprint.rotation);
    double height = 0.0;
    if (terrain != nullptr) height = terrain->sample_height(footprint.x, footprint.z).height;
    const auto color = placement.valid ? std::array<float, 4>{0.20F, 0.95F, 0.52F, 0.46F} :
        std::array<float, 4>{1.0F, 0.12F, 0.12F, 0.52F};
    const auto append_box = [&](double local_x, double local_z, double width, double depth,
        double box_height, double base_height, float tint) {
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        const auto half_width = width * 0.5;
        const auto half_depth = depth * 0.5;
        const std::array<std::array<double, 3>, 8> corners{{
            {-half_width, base_height, -half_depth}, {half_width, base_height, -half_depth},
            {half_width, base_height, half_depth}, {-half_width, base_height, half_depth},
            {-half_width, base_height + box_height, -half_depth}, {half_width, base_height + box_height, -half_depth},
            {half_width, base_height + box_height, half_depth}, {-half_width, base_height + box_height, half_depth}}};
        for (const auto& corner : corners) {
            const auto offset_x = local_x + corner[0];
            const auto offset_z = local_z + corner[2];
            metroplex::graphics::RoadRenderVertex vertex{};
            vertex.position[0] = static_cast<float>(footprint.x + offset_x * c - offset_z * s);
            vertex.position[1] = static_cast<float>(height + corner[1]);
            vertex.position[2] = static_cast<float>(footprint.z + offset_x * s + offset_z * c);
            for (std::size_t channel = 0U; channel < 3U; ++channel)
                vertex.color[channel] = std::clamp(color[channel] * tint, 0.0F, 1.0F);
            vertex.color[3] = color[3];
            mesh.vertices.push_back(vertex);
        }
        constexpr std::array<std::uint32_t, 36> indices{{
            0, 2, 1, 0, 3, 2, 4, 5, 6, 4, 6, 7,
            0, 1, 5, 0, 5, 4, 1, 2, 6, 1, 6, 5,
            2, 3, 7, 2, 7, 6, 3, 0, 4, 3, 4, 7}};
        for (const auto index : indices) mesh.indices.push_back(base + index);
    };
    append_box(0.0, 0.0, footprint.width, footprint.depth, 0.18, 0.10, 0.72F);
    if (style == PlacementPreviewStyle::OilPowerPlant) {
        append_box(-footprint.width * 0.22, 0.0, footprint.width * 0.24, footprint.depth * 0.58, 1.15, 0.28, 0.88F);
        append_box(footprint.width * 0.22, 0.0, footprint.width * 0.24, footprint.depth * 0.58, 1.15, 0.28, 0.88F);
        append_box(0.0, -footprint.depth * 0.34, footprint.width * 0.76, footprint.depth * 0.08, 1.9, 0.28, 1.0F);
    } else if (style == PlacementPreviewStyle::WaterPlant) {
        append_box(-footprint.width * 0.22, 0.0, footprint.width * 0.36, footprint.depth * 0.62, 1.0, 0.28, 0.92F);
        append_box(footprint.width * 0.24, 0.0, footprint.width * 0.30, footprint.depth * 0.46, 1.65, 0.28, 1.0F);
    } else if (style == PlacementPreviewStyle::SewagePlant) {
        append_box(-footprint.width * 0.25, 0.0, footprint.width * 0.30, footprint.depth * 0.52, 0.72, 0.28, 0.84F);
        append_box(0.10, 0.0, footprint.width * 0.24, footprint.depth * 0.52, 0.72, 0.28, 0.84F);
        append_box(footprint.width * 0.31, 0.0, footprint.width * 0.18, footprint.depth * 0.42, 1.55, 0.28, 1.0F);
    } else {
        append_box(0.0, 0.0, footprint.width * 0.74, footprint.depth * 0.70, 1.8, 0.28, 1.0F);
    }
    return mesh;
}

std::array<float, 4> zoning_color(metroplex::land_use::ZoningDesignationType type,
    std::int32_t density = 2, bool preview = false) noexcept {
    using metroplex::land_use::ZoningDesignationType;
    const auto shade = static_cast<float>(std::clamp(density, 0, 4)) / 4.0F;
    const auto alpha = preview ? 0.52F : 0.28F + shade * 0.14F;
    const auto tint = [shade, alpha](std::array<float, 3> base) {
        const auto light_mix = (1.0F - shade) * 0.36F;
        const auto dark_scale = 1.0F - shade * 0.22F;
        return std::array<float, 4>{
            std::clamp((base[0] + (1.0F - base[0]) * light_mix) * dark_scale, 0.0F, 1.0F),
            std::clamp((base[1] + (1.0F - base[1]) * light_mix) * dark_scale, 0.0F, 1.0F),
            std::clamp((base[2] + (1.0F - base[2]) * light_mix) * dark_scale, 0.0F, 1.0F), alpha};
    };
    switch (type) {
    case ZoningDesignationType::Residential: return tint({0.10F, 0.72F, 0.28F});
    case ZoningDesignationType::Commercial: return tint({0.08F, 0.42F, 0.92F});
    case ZoningDesignationType::Industrial: return tint({0.96F, 0.70F, 0.06F});
    case ZoningDesignationType::Office: return tint({0.56F, 0.22F, 0.88F});
    case ZoningDesignationType::Mixed: return tint({0.18F, 0.66F, 0.58F});
    case ZoningDesignationType::Civic: return tint({0.28F, 0.58F, 0.96F});
    case ZoningDesignationType::NoDevelopment: return {0.82F, 0.20F, 0.24F, preview ? 0.52F : 0.36F};
    case ZoningDesignationType::Unrestricted: return {0.46F, 0.47F, 0.49F, preview ? 0.46F : 0.24F};
    }
    return {0.46F, 0.47F, 0.49F, 0.24F};
}

std::vector<metroplex::land_use::ZoningRect> road_frontage_grid(
    const metroplex::transport::RoadNetworkSource& roads, double cursor_x, double cursor_z,
    double requested_depth, double query_radius = 72.0) {
    return metroplex::land_use::build_roadside_zoning_grid(roads, cursor_x, cursor_z,
        {.cell_size = 1.0, .frontage_depth = std::clamp(requested_depth, 1.0, 12.0),
            .query_radius = query_radius, .maximum_cells = 16'384U});
}

metroplex::graphics::RoadRenderMesh zoning_overlay_mesh(
    std::span<const metroplex::land_use::ZoningDesignation> designations,
    std::span<const metroplex::land_use::ZoningRect> available_cells,
    std::span<const metroplex::land_use::ZoningRect> preview_cells,
    metroplex::land_use::ZoningDesignationType preview_type,
    std::int32_t preview_density,
    bool show_cell_boundaries,
    double available_cell_step,
    const metroplex::terrain::TerrainHeightfield* terrain) {
    metroplex::graphics::RoadRenderMesh mesh;
    const auto append_rect = [&mesh, terrain, show_cell_boundaries](const metroplex::land_use::ZoningRect& raw_area,
        metroplex::land_use::ZoningDesignationType type, std::int32_t density, int layer) {
        auto area = raw_area;
        if (area.minimum_x > area.maximum_x) std::swap(area.minimum_x, area.maximum_x);
        if (area.minimum_z > area.maximum_z) std::swap(area.minimum_z, area.maximum_z);
        if (area.minimum_x >= area.maximum_x || area.minimum_z >= area.maximum_z) return;
        const auto inset = show_cell_boundaries ? std::min({0.055, (area.maximum_x - area.minimum_x) * 0.12,
            (area.maximum_z - area.minimum_z) * 0.12}) : 0.0;
        area.minimum_x += inset; area.minimum_z += inset;
        area.maximum_x -= inset; area.maximum_z -= inset;
        if (area.minimum_x >= area.maximum_x || area.minimum_z >= area.maximum_z) return;
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        const auto corners = metroplex::land_use::zoning_rect_corners(area);
        const auto color = layer == 0 ? std::array<float, 4>{0.46F, 0.47F, 0.49F, 0.22F} :
            zoning_color(type, density, layer == 2);
        const auto height = [terrain, layer](double x, double z) {
            const auto ground = terrain == nullptr ? 0.0 : terrain->sample_height(x, z).height;
            return static_cast<float>(ground + (layer == 0 ? 0.010 : layer == 1 ? 0.016 : 0.022));
        };
        for (const auto corner : corners) mesh.vertices.push_back({
            {static_cast<float>(corner.x), height(corner.x, corner.z), static_cast<float>(corner.z)},
            {color[0], color[1], color[2], color[3]}});
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    };
    // The complete roadside grid can contain more than one hundred thousand
    // one-metre cells.  At city zoom those cells are sub-pixel, so merge only
    // the neutral "available" layer into stable screen-appropriate buckets.
    // Painted zones and the active brush remain exact one-metre geometry.
    const auto grid_step = std::max(1.0, available_cell_step);
    if (grid_step <= 1.0 + 1.0e-6) {
        for (const auto& cell : available_cells)
            append_rect(cell, metroplex::land_use::ZoningDesignationType::Unrestricted, 0, 0);
    } else {
        std::vector<metroplex::land_use::ZoningRect> buckets;
        std::unordered_map<std::uint64_t, std::size_t> bucket_indices;
        buckets.reserve(available_cells.size() / 4U + 1U);
        bucket_indices.reserve(available_cells.size() / 4U + 1U);
        for (const auto& raw_cell : available_cells) {
            auto cell = raw_cell;
            if (cell.minimum_x > cell.maximum_x) std::swap(cell.minimum_x, cell.maximum_x);
            if (cell.minimum_z > cell.maximum_z) std::swap(cell.minimum_z, cell.maximum_z);
            const auto center_x = (cell.minimum_x + cell.maximum_x) * 0.5;
            const auto center_z = (cell.minimum_z + cell.maximum_z) * 0.5;
            const auto bucket_x = static_cast<std::int64_t>(std::floor(center_x / grid_step));
            const auto bucket_z = static_cast<std::int64_t>(std::floor(center_z / grid_step));
            const auto key = (static_cast<std::uint64_t>(static_cast<std::uint32_t>(bucket_x)) << 32U) |
                static_cast<std::uint32_t>(bucket_z);
            const auto [found, inserted] = bucket_indices.emplace(key, buckets.size());
            if (inserted) {
                buckets.push_back(cell);
            } else {
                auto& area = buckets[found->second];
                area.minimum_x = std::min(area.minimum_x, cell.minimum_x);
                area.minimum_z = std::min(area.minimum_z, cell.minimum_z);
                area.maximum_x = std::max(area.maximum_x, cell.maximum_x);
                area.maximum_z = std::max(area.maximum_z, cell.maximum_z);
            }
        }
        for (const auto& area : buckets)
            append_rect(area, metroplex::land_use::ZoningDesignationType::Unrestricted, 0, 0);
    }
    for (const auto& designation : designations)
        append_rect(designation.area, designation.type, designation.priority, 1);
    for (const auto& cell : preview_cells) append_rect(cell, preview_type, preview_density, 2);
    return mesh;
}

std::array<float, 4> land_value_color(double value) noexcept {
    const auto t = static_cast<float>(std::clamp(value, 0.0, 1.0));
    return {0.20f + 0.80f * t, 0.20f + 0.55f * (1.0f - std::abs(2.0f * t - 1.0f)), 0.92f - 0.70f * t, 0.58f};
}

metroplex::graphics::RoadRenderMesh land_value_overlay_mesh(
    std::span<const metroplex::world::Chunk> chunks,
    std::span<const metroplex::land_use::LandValueChunkState> states,
    metroplex::land_use::LandValueUse use,
    const metroplex::terrain::TerrainHeightfield* terrain) {
    metroplex::graphics::RoadRenderMesh mesh;
    const auto count = std::min(chunks.size(), states.size());
    for (std::size_t index = 0; index < count; ++index) {
        const auto coord = chunks[index].coord();
        const auto color = land_value_color(states[index].value[static_cast<std::size_t>(use)]);
        const auto x = static_cast<double>(coord.x);
        const auto z = static_cast<double>(coord.y);
        double height = 0.0;
        if (terrain != nullptr) height = terrain->sample_height(x + 0.5, z + 0.5).height;
        const auto y = static_cast<float>(height + 0.10);
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back({{static_cast<float>(x), y, static_cast<float>(z)}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{static_cast<float>(x + 1.0), y, static_cast<float>(z)}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{static_cast<float>(x + 1.0), y, static_cast<float>(z + 1.0)}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{static_cast<float>(x), y, static_cast<float>(z + 1.0)}, {color[0], color[1], color[2], color[3]}});
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    }
    return mesh;
}

metroplex::graphics::RoadRenderMesh utility_overlay_mesh(
    std::span<const metroplex::world::Chunk> chunks,
    std::span<const metroplex::water::ChunkUtilityService> water_services,
    std::span<const metroplex::power::ChunkPowerService> power_services,
    const metroplex::terrain::TerrainHeightfield* terrain) {
    metroplex::graphics::RoadRenderMesh mesh;
    const auto count = std::min({chunks.size(), water_services.size(), power_services.size()});
    for (std::size_t index = 0; index < count; ++index) {
        const auto reliability = std::clamp(std::min({water_services[index].water_service_reliability,
            water_services[index].sewage_service_reliability, power_services[index].service_ratio}), 0.0, 1.0);
        const auto t = static_cast<float>(reliability);
        const auto color = std::array<float, 4>{0.92F - 0.70F * t, 0.18F + 0.72F * t,
            0.16F + 0.18F * (1.0F - t), 0.62F};
        const auto coord = chunks[index].coord();
        double height = 0.0;
        if (terrain != nullptr) height = terrain->sample_height(static_cast<double>(coord.x) + 0.5,
            static_cast<double>(coord.y) + 0.5).height;
        const auto y = static_cast<float>(height + 0.21);
        const auto x = static_cast<float>(coord.x);
        const auto z = static_cast<float>(coord.y);
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back({{x, y, z}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x + 1.0F, y, z}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x + 1.0F, y, z + 1.0F}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x, y, z + 1.0F}, {color[0], color[1], color[2], color[3]}});
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    }
    return mesh;
}

metroplex::graphics::RoadRenderMesh economy_overlay_mesh(
    std::span<const metroplex::world::Chunk> chunks,
    std::span<const metroplex::economy::EconomyChunkState> states,
    const metroplex::terrain::TerrainHeightfield* terrain) {
    metroplex::graphics::RoadRenderMesh mesh;
    const auto count = std::min(chunks.size(), states.size());
    double maximum_output = 0.0;
    for (std::size_t index = 0; index < count; ++index) maximum_output = std::max(maximum_output, states[index].economic_output);
    for (std::size_t index = 0; index < count; ++index) {
        const auto value = maximum_output > 0.0 ? std::clamp(states[index].economic_output / maximum_output, 0.0, 1.0) : 0.0;
        const auto color = land_value_color(value);
        const auto coord = chunks[index].coord();
        double height = 0.0;
        if (terrain != nullptr) height = terrain->sample_height(static_cast<double>(coord.x) + 0.5,
            static_cast<double>(coord.y) + 0.5).height;
        const auto y = static_cast<float>(height + 0.21);
        const auto x = static_cast<float>(coord.x);
        const auto z = static_cast<float>(coord.y);
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back({{x, y, z}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x + 1.0F, y, z}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x + 1.0F, y, z + 1.0F}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x, y, z + 1.0F}, {color[0], color[1], color[2], color[3]}});
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    }
    return mesh;
}

std::array<float, 4> civic_service_color(double ratio) noexcept {
    const auto t = static_cast<float>(std::clamp(ratio, 0.0, 1.0));
    return {0.92f - 0.70f * t, 0.18f + 0.72f * t, 0.16f + 0.18f * (1.0f - t), 0.62f};
}

metroplex::graphics::RoadRenderMesh civic_overlay_mesh(
    std::span<const metroplex::world::Chunk> chunks,
    std::span<const metroplex::civic::CivicChunkServiceState> states,
    metroplex::civic::CivicServiceType service,
    const metroplex::terrain::TerrainHeightfield* terrain) {
    metroplex::graphics::RoadRenderMesh mesh;
    const auto count = std::min(chunks.size(), states.size());
    const auto slot = static_cast<std::size_t>(service);
    for (std::size_t index = 0; index < count; ++index) {
        const auto coord = chunks[index].coord();
        const auto color = civic_service_color(states[index].service_ratio[slot]);
        const auto x = static_cast<double>(coord.x);
        const auto z = static_cast<double>(coord.y);
        double height = 0.0;
        if (terrain != nullptr) height = terrain->sample_height(x + 0.5, z + 0.5).height;
        const auto y = static_cast<float>(height + 0.12);
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back({{static_cast<float>(x), y, static_cast<float>(z)}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{static_cast<float>(x + 1.0), y, static_cast<float>(z)}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{static_cast<float>(x + 1.0), y, static_cast<float>(z + 1.0)}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{static_cast<float>(x), y, static_cast<float>(z + 1.0)}, {color[0], color[1], color[2], color[3]}});
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    }
    return mesh;
}

std::array<float, 4> housing_overlay_color(double value) noexcept {
    const auto t = static_cast<float>(std::clamp(value, 0.0, 1.0));
    return {0.18f + 0.78f * t, 0.24f + 0.60f * (1.0f - std::abs(2.0f * t - 1.0f)), 0.92f - 0.68f * t, 0.64f};
}

metroplex::graphics::RoadRenderMesh housing_overlay_mesh(
    std::span<const metroplex::world::Chunk> chunks,
    std::span<const metroplex::land_use::HousingChunkState> states,
    std::uint8_t view,
    const metroplex::terrain::TerrainHeightfield* terrain) {
    metroplex::graphics::RoadRenderMesh mesh;
    const auto count = std::min(chunks.size(), states.size());
    for (std::size_t index = 0; index < count; ++index) {
        const auto& state = states[index];
        double value = 0.0;
        if (view == 0U) value = std::clamp(std::log(std::max(0.25, state.housing_price_index)) / std::log(4.0), 0.0, 1.0);
        else if (view == 1U) value = state.residential_capacity > 0U ?
            static_cast<double>(state.vacant_units) / static_cast<double>(state.residential_capacity) : 0.0;
        else if (view == 2U) value = state.potential_development_pressure;
        else value = state.max_developable_capacity > 0U ?
            static_cast<double>(state.residential_capacity) / static_cast<double>(state.max_developable_capacity) : 0.0;
        const auto coord = chunks[index].coord();
        const auto color = housing_overlay_color(value);
        const auto x = static_cast<double>(coord.x);
        const auto z = static_cast<double>(coord.y);
        double height = 0.0;
        if (terrain != nullptr) height = terrain->sample_height(x + 0.5, z + 0.5).height;
        const auto y = static_cast<float>(height + 0.14);
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back({{static_cast<float>(x), y, static_cast<float>(z)}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{static_cast<float>(x + 1.0), y, static_cast<float>(z)}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{static_cast<float>(x + 1.0), y, static_cast<float>(z + 1.0)}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{static_cast<float>(x), y, static_cast<float>(z + 1.0)}, {color[0], color[1], color[2], color[3]}});
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    }
    return mesh;
}

metroplex::graphics::RoadRenderMesh property_overlay_mesh(
    std::span<const metroplex::world::Chunk> chunks,
    std::span<const metroplex::land_use::GeneralizedLandUseChunkState> states,
    std::uint8_t view,
    const metroplex::terrain::TerrainHeightfield* terrain) {
    metroplex::graphics::RoadRenderMesh mesh;
    const auto count = std::min(chunks.size(), states.size());
    for (std::size_t index = 0; index < count; ++index) {
        const auto& property = view < 3U ? states[index].commercial : states[index].industrial;
        const auto rent_value = std::clamp(std::log(std::max(0.25, property.rent_index)) / std::log(4.0), 0.0, 1.0);
        const auto vacancy_value = property.floor_space > 0.0 ? std::clamp(property.vacant_space / property.floor_space, 0.0, 1.0) : 0.0;
        const auto value = view % 3U == 0U ? rent_value : view % 3U == 1U ? vacancy_value : property.potential_development_pressure;
        const auto color = housing_overlay_color(value);
        const auto coord = chunks[index].coord();
        double height = 0.0;
        if (terrain != nullptr) height = terrain->sample_height(static_cast<double>(coord.x) + 0.5, static_cast<double>(coord.y) + 0.5).height;
        const auto y = static_cast<float>(height + 0.16);
        const auto x = static_cast<float>(coord.x);
        const auto z = static_cast<float>(coord.y);
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back({{x, y, z}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x + 1.0f, y, z}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x + 1.0f, y, z + 1.0f}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x, y, z + 1.0f}, {color[0], color[1], color[2], color[3]}});
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    }
    return mesh;
}

std::array<float, 4> development_overlay_color(double value) noexcept {
    const auto t = static_cast<float>(std::clamp(value, 0.0, 1.0));
    return {0.96f * t + 0.12f, 0.22f + 0.66f * (1.0f - t), 0.18f + 0.70f * (1.0f - std::abs(2.0f * t - 1.0f)), 0.68f};
}

metroplex::graphics::RoadRenderMesh development_overlay_mesh(
    std::span<const metroplex::world::Chunk> chunks,
    std::span<const metroplex::building::DevelopmentUnitState> units,
    std::span<const metroplex::building::BuildingRecord> buildings,
    std::uint8_t view,
    const metroplex::terrain::TerrainHeightfield* terrain) {
    metroplex::graphics::RoadRenderMesh mesh;
    const auto count = std::min(chunks.size(), units.size());
    for (std::size_t index = 0; index < count; ++index) {
        const auto& unit = units[index];
        double value = 0.0;
        if (view == 0U) {
            value = std::accumulate(unit.pressure.begin(), unit.pressure.begin() + 3, 0.0) / 3.0;
        } else if (view == 1U) {
            value = std::accumulate(unit.viability.begin(), unit.viability.begin() + 3, 0.0) / 3.0;
        } else if (view == 2U) {
            value = std::accumulate(unit.redevelopment_pressure.begin(), unit.redevelopment_pressure.begin() + 3, 0.0) / 3.0;
        } else if (view == 3U) {
            value = std::accumulate(unit.vacancy.begin(), unit.vacancy.begin() + 3, 0.0) / 3.0;
        } else if (view == 4U) {
            value = static_cast<double>(unit.selected_density) / static_cast<double>(metroplex::building::DevelopmentDensity::High);
        } else if (view == 5U) {
            double construction = 0.0;
            const auto offset = index * metroplex::building::BuildingUseCount;
            for (std::size_t use = 0; use < 3 && offset + use < buildings.size(); ++use) construction += buildings[offset + use].under_construction_capacity;
            value = std::clamp(construction / 512.0, 0.0, 1.0);
        } else {
            value = std::clamp(unit.average_condition, 0.0, 1.0);
        }
        const auto coord = chunks[index].coord();
        const auto color = development_overlay_color(value);
        const auto x = static_cast<float>(coord.x);
        const auto z = static_cast<float>(coord.y);
        double height = 0.0;
        if (terrain != nullptr) height = terrain->sample_height(static_cast<double>(coord.x) + 0.5, static_cast<double>(coord.y) + 0.5).height;
        const auto y = static_cast<float>(height + 0.18);
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back({{x, y, z}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x + 1.0f, y, z}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x + 1.0f, y, z + 1.0f}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x, y, z + 1.0f}, {color[0], color[1], color[2], color[3]}});
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    }
    return mesh;
}

metroplex::graphics::RoadRenderMesh migration_overlay_mesh(
    std::span<const metroplex::world::Chunk> chunks,
    std::span<const metroplex::simulation::MigrationChunkState> states,
    std::span<const metroplex::simulation::MigrationResidentialInput> inputs,
    std::uint8_t view,
    const metroplex::terrain::TerrainHeightfield* terrain) {
    metroplex::graphics::RoadRenderMesh mesh;
    const auto count = std::min(chunks.size(), states.size());
    for (std::size_t index = 0; index < count; ++index) {
        const auto& state = states[index];
        double value = state.smoothed_attractiveness;
        if (view == 1U) {
            const auto population = static_cast<double>(std::max<std::uint64_t>(1ULL, chunks[index].aggregate().population));
            value = std::clamp(0.5 + state.net_migration / std::max(1.0, population * 0.02), 0.0, 1.0);
        } else if (view == 2U) {
            value = state.housing_constraint;
        } else if (index < inputs.size()) {
            value = std::clamp(inputs[index].employment_accessibility * (1.0 - inputs[index].commute_burden), 0.0, 1.0);
        } else {
            value = state.employment_accessibility;
        }
        const auto color = housing_overlay_color(value);
        const auto coord = chunks[index].coord();
        double height = 0.0;
        if (terrain != nullptr) height = terrain->sample_height(static_cast<double>(coord.x) + 0.5, static_cast<double>(coord.y) + 0.5).height;
        const auto y = static_cast<float>(height + 0.18);
        const auto x = static_cast<float>(coord.x);
        const auto z = static_cast<float>(coord.y);
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back({{x, y, z}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x + 1.0f, y, z}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x + 1.0f, y, z + 1.0f}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x, y, z + 1.0f}, {color[0], color[1], color[2], color[3]}});
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    }
    return mesh;
}

std::array<float, 4> transport_overlay_color(double value) noexcept {
    const auto t = static_cast<float>(std::clamp(value, 0.0, 1.0));
    return {0.16f + 0.80f * t, 0.24f + 0.58f * (1.0f - std::abs(2.0f * t - 1.0f)), 0.90f - 0.66f * t, 0.64f};
}

metroplex::graphics::RoadRenderMesh transport_overlay_mesh(
    std::span<const metroplex::world::Chunk> chunks,
    std::span<const metroplex::transport::TransportChunkState> states,
    std::uint8_t view,
    const metroplex::terrain::TerrainHeightfield* terrain) {
    metroplex::graphics::RoadRenderMesh mesh;
    const auto count = std::min(chunks.size(), states.size());
    double maximum_traffic = 0.0;
    double maximum_cost = 0.0;
    for (std::size_t index = 0; index < count; ++index) {
        maximum_traffic = std::max(maximum_traffic, states[index].traffic_volume);
        maximum_cost = std::max(maximum_cost, states[index].average_commute_cost);
    }
    for (std::size_t index = 0; index < count; ++index) {
        const auto& state = states[index];
        const auto raw_value = view == 0U ? state.employment_accessibility : view == 1U ? state.worker_accessibility :
            view == 2U ? state.commute_burden : view == 3U ? (maximum_cost > 0.0 ? state.average_commute_cost / maximum_cost : 0.0) :
            view == 4U ? (maximum_traffic > 0.0 ? state.traffic_volume / maximum_traffic : 0.0) :
            view == 5U ? state.congestion_exposure : state.volume_capacity_ratio;
        const auto value = std::clamp(raw_value, 0.0, 1.0);
        const auto color = transport_overlay_color(value);
        const auto coord = chunks[index].coord();
        double height = 0.0;
        if (terrain != nullptr) height = terrain->sample_height(static_cast<double>(coord.x) + 0.5, static_cast<double>(coord.y) + 0.5).height;
        const auto y = static_cast<float>(height + 0.20);
        const auto x = static_cast<float>(coord.x);
        const auto z = static_cast<float>(coord.y);
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back({{x, y, z}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x + 1.0f, y, z}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x + 1.0f, y, z + 1.0f}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x, y, z + 1.0f}, {color[0], color[1], color[2], color[3]}});
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    }
    return mesh;
}

metroplex::graphics::RoadRenderMesh goods_overlay_mesh(
    std::span<const metroplex::world::Chunk> chunks,
    std::span<const metroplex::transport::GoodsChunkState> states,
    std::uint8_t view,
    const metroplex::terrain::TerrainHeightfield* terrain) {
    metroplex::graphics::RoadRenderMesh mesh;
    const auto count = std::min(chunks.size(), states.size());
    double maximum = 0.0;
    for (std::size_t index = 0; index < count; ++index) {
        const auto& state = states[index];
        maximum = std::max(maximum, view == 0U ? state.goods_production : view == 1U ? state.goods_demand :
            view == 2U ? state.goods_unmet_demand : view == 3U ? state.freight_generated + state.freight_received :
            view == 4U ? state.industrial_logistics_accessibility : state.imported_goods + state.exported_goods);
    }
    for (std::size_t index = 0; index < count; ++index) {
        const auto& state = states[index];
        const auto raw = view == 0U ? state.goods_production : view == 1U ? state.goods_demand :
            view == 2U ? state.goods_unmet_demand : view == 3U ? state.freight_generated + state.freight_received :
            view == 4U ? state.industrial_logistics_accessibility : state.imported_goods + state.exported_goods;
        const auto value = maximum > 0.0 ? std::clamp(raw / maximum, 0.0, 1.0) : 0.0;
        const auto color = transport_overlay_color(value);
        const auto coord = chunks[index].coord();
        double height = 0.0;
        if (terrain != nullptr) height = terrain->sample_height(static_cast<double>(coord.x) + 0.5, static_cast<double>(coord.y) + 0.5).height;
        const auto y = static_cast<float>(height + 0.22);
        const auto x = static_cast<float>(coord.x);
        const auto z = static_cast<float>(coord.y);
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back({{x, y, z}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x + 1.0f, y, z}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x + 1.0f, y, z + 1.0f}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x, y, z + 1.0f}, {color[0], color[1], color[2], color[3]}});
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    }
    return mesh;
}

metroplex::graphics::RoadRenderMesh outcome_overlay_mesh(
    std::span<const metroplex::world::Chunk> chunks,
    std::span<const metroplex::civic::CivicOutcomeChunkState> states,
    bool health_view,
    const metroplex::terrain::TerrainHeightfield* terrain) {
    metroplex::graphics::RoadRenderMesh mesh;
    const auto count = std::min(chunks.size(), states.size());
    for (std::size_t index = 0; index < count; ++index) {
        const auto value = static_cast<float>(std::clamp(health_view ? states[index].health : states[index].human_capital, 0.0, 1.0));
        const auto color = std::array<float, 4>{0.90f - 0.70f * value, 0.20f + 0.70f * value, 0.16f + 0.18f * (1.0f - value), 0.62f};
        const auto coord = chunks[index].coord();
        double height = 0.0;
        if (terrain != nullptr) height = terrain->sample_height(static_cast<double>(coord.x) + 0.5, static_cast<double>(coord.y) + 0.5).height;
        const auto y = static_cast<float>(height + 0.14);
        const auto x = static_cast<float>(coord.x);
        const auto z = static_cast<float>(coord.y);
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back({{x, y, z}, {color[0], color[1], color[2], color[3]}}); mesh.vertices.push_back({{x + 1.0f, y, z}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x + 1.0f, y, z + 1.0f}, {color[0], color[1], color[2], color[3]}}); mesh.vertices.push_back({{x, y, z + 1.0f}, {color[0], color[1], color[2], color[3]}});
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    }
    return mesh;
}

metroplex::transport::RoadNetworkSource make_render_fixture(std::uint64_t count, bool curves) {
    using namespace metroplex::transport;
    RoadNetworkSource source;
    for (std::uint64_t index = 0; index <= count; ++index) source.add_node({index + 1U, {static_cast<double>(index), 0.0}, {}});
    for (std::uint64_t index = 0; index < count; ++index) {
        std::optional<RoadCubicBezier> curve;
        if (curves) curve = RoadCubicBezier{{static_cast<double>(index), 0.0}, {static_cast<double>(index) + 0.33, 0.2},
            {static_cast<double>(index) + 0.66, -0.2}, {static_cast<double>(index + 1U), 0.0}};
        source.add_segment({index + 1U, index + 1U, index + 2U, index % 5U == 0U ? RoadProfile::Arterial : RoadProfile::Local,
            RoadDirectionality::TwoWay, 128.0, 1.0, {}, RoadGrade::AtGrade, curve});
    }
    return source;
}

constexpr std::uint32_t population_benchmark_city_side = 32U;
constexpr double population_benchmark_block_spacing = 12.0;

metroplex::transport::RoadNetworkSource make_population_benchmark_road_fixture() {
    using namespace metroplex::transport;
    RoadNetworkSource source;
    constexpr auto node_side = population_benchmark_city_side + 1U;
    std::array<std::array<RoadSourceNodeId, node_side>, node_side> nodes{};
    RoadSourceNodeId next_node = 1U;
    RoadSegmentId next_segment = 1U;
    for (std::uint32_t z = 0U; z < node_side; ++z) {
        for (std::uint32_t x = 0U; x < node_side; ++x) {
            const auto id = next_node++;
            nodes[z][x] = id;
            if (!source.add_node({id,
                    {static_cast<double>(x) * population_benchmark_block_spacing,
                     static_cast<double>(z) * population_benchmark_block_spacing}, {}})) {
                throw std::runtime_error("population benchmark road node rejected");
            }
        }
    }
    const auto add_segment = [&](RoadSourceNodeId from, RoadSourceNodeId to,
                                 RoadProfile profile) {
        const double capacity = profile == RoadProfile::Arterial ? 384.0 :
            profile == RoadProfile::Collector ? 224.0 : 128.0;
        const double cost = profile == RoadProfile::Arterial ? 0.95 :
            profile == RoadProfile::Collector ? 1.15 : 1.45;
        if (!source.add_segment({next_segment++, from, to, profile,
                RoadDirectionality::TwoWay, capacity, cost, {}})) {
            throw std::runtime_error("population benchmark road segment rejected");
        }
    };
    for (std::uint32_t z = 0U; z < node_side; ++z) {
        const auto profile = z % 16U == 0U ? RoadProfile::Arterial :
            z % 8U == 0U ? RoadProfile::Collector : RoadProfile::Local;
        for (std::uint32_t x = 0U; x < population_benchmark_city_side; ++x)
            add_segment(nodes[z][x], nodes[z][x + 1U], profile);
    }
    for (std::uint32_t x = 0U; x < node_side; ++x) {
        const auto profile = x % 16U == 0U ? RoadProfile::Arterial :
            x % 8U == 0U ? RoadProfile::Collector : RoadProfile::Local;
        for (std::uint32_t z = 0U; z < population_benchmark_city_side; ++z)
            add_segment(nodes[z][x], nodes[z + 1U][x], profile);
    }
    std::string error;
    if (!source.validate(&error))
        throw std::runtime_error("population benchmark road fixture invalid: " + error);
    return source;
}

constexpr double fixed_renderer_focus_x = 80.0;
constexpr double fixed_renderer_focus_z = 4.0;
constexpr double fixed_renderer_yaw = 0.28;

enum class FixedRoadDensity : std::uint8_t { Empty, Small, Dense };

std::string_view fixed_road_density_name(FixedRoadDensity density) noexcept {
    switch (density) {
    case FixedRoadDensity::Empty: return "empty";
    case FixedRoadDensity::Small: return "small";
    case FixedRoadDensity::Dense: return "dense";
    }
    return "dense";
}

metroplex::transport::RoadNetworkSource make_camera_world_surface_fixture(FixedRoadDensity density = FixedRoadDensity::Dense) {
    using namespace metroplex::transport;
    RoadNetworkSource source;
    if (density == FixedRoadDensity::Empty) return source;
    RoadSourceNodeId next_node = 1U;
    RoadSegmentId next_segment = 1U;
    const auto add_node = [&](double x, double z) {
        const auto id = next_node++;
        if (!source.add_node({id, {x, z}, {}})) throw std::runtime_error("fixed renderer road node rejected");
        return id;
    };
    const auto add_segment = [&](RoadSourceNodeId from, RoadSourceNodeId to, RoadProfile profile,
                                 RoadGrade grade = RoadGrade::AtGrade,
                                 std::vector<RoadGeometryPoint> geometry = {}) {
        const double capacity = profile == RoadProfile::HighCapacity ? 768.0 :
            profile == RoadProfile::Arterial ? 384.0 : profile == RoadProfile::Collector ? 224.0 : 128.0;
        const double cost = profile == RoadProfile::HighCapacity ? 0.72 :
            profile == RoadProfile::Arterial ? 0.95 : profile == RoadProfile::Collector ? 1.15 : 1.45;
        RoadSourceSegment segment{next_segment++, from, to, profile, RoadDirectionality::TwoWay,
            capacity, cost, std::move(geometry)};
        segment.grade = grade;
        if (!source.add_segment(std::move(segment))) throw std::runtime_error("fixed renderer road segment rejected");
        return next_segment - 1U;
    };

    // A compact east-bank street grid gives Close and Block real roads while
    // keeping the fixed camera on a dry arterial intersection. Its 32 m block
    // cadence matches the benchmark-only parcel district below.
    constexpr std::array<double, 4> local_x{64.0, 80.0, 96.0, 112.0};
    constexpr std::array<double, 5> local_z{4.0, 12.0, 20.0, 28.0, 36.0};
    std::array<std::array<RoadSourceNodeId, local_x.size()>, local_z.size()> local_nodes{};
    for (std::size_t z = 0U; z < local_z.size(); ++z) {
        for (std::size_t x = 0U; x < local_x.size(); ++x) {
            local_nodes[z][x] = add_node(local_x[x], local_z[z]);
        }
    }
    for (std::size_t z = 0U; z < local_z.size(); ++z) {
        const auto profile = z == 1U ? RoadProfile::Arterial :
            z == 0U || z == 3U ? RoadProfile::Collector : RoadProfile::Local;
        for (std::size_t x = 0U; x + 1U < local_x.size(); ++x) {
            (void)add_segment(local_nodes[z][x], local_nodes[z][x + 1U], profile);
        }
    }
    for (std::size_t x = 0U; x < local_x.size(); ++x) {
        const auto profile = x == 1U ? RoadProfile::Arterial :
            x == 2U ? RoadProfile::Collector : RoadProfile::Local;
        for (std::size_t z = 0U; z + 1U < local_z.size(); ++z) {
            (void)add_segment(local_nodes[z][x], local_nodes[z + 1U][x], profile);
        }
    }

    // Make the shoreline crossing an actual raised bridge in the detailed
    // bands instead of laying an at-grade ribbon under the benchmark river.
    const auto bridge_west = add_node(20.0, 12.0);
    RoadSourceSegment bridge{next_segment++, bridge_west, local_nodes[1U][0U], RoadProfile::HighCapacity,
        RoadDirectionality::TwoWay, 768.0, 0.72, {}};
    bridge.grade = RoadGrade::GradeSeparated;
    bridge.elevation_mode = RoadElevationMode::Fixed;
    bridge.fixed_elevation = 6.0;
    if (!source.add_segment(std::move(bridge))) throw std::runtime_error("fixed renderer bridge rejected");

    if (density == FixedRoadDensity::Small) {
        std::string error;
        if (!source.validate(&error)) throw std::runtime_error("small fixed renderer road fixture invalid: " + error);
        return source;
    }

    // City and Metropolitan keep the single low-draw overview overlay, but
    // it now receives topology at the scale visible in those bands. Interior
    // points also seed a readable, corridor-shaped urban footprint.
    const auto add_corridor = [&](std::vector<RoadWorldPosition> points, RoadProfile profile,
                                  RoadGrade grade = RoadGrade::AtGrade) {
        if (points.size() < 2U) return;
        const auto from = add_node(points.front().x, points.front().y);
        const auto to = add_node(points.back().x, points.back().y);
        std::vector<RoadGeometryPoint> interior;
        interior.reserve(points.size() - 2U);
        for (std::size_t index = 1U; index + 1U < points.size(); ++index) {
            interior.push_back({points[index].x, points[index].y});
        }
        (void)add_segment(from, to, profile, grade, std::move(interior));
    };
    // A sparse kilometre-scale grid keeps the District capture readable
    // without turning the detailed renderer into a building-by-building City
    // view. Each corridor remains one source segment and one low-cost render
    // page; its points also seed the aggregate urban footprint farther out.
    add_corridor({{-1800.0, -600.0}, {-1200.0, -600.0}, {-600.0, -600.0},
        {0.0, -600.0}, {600.0, -600.0}, {1200.0, -600.0}, {1800.0, -600.0}},
        RoadProfile::Arterial);
    add_corridor({{-1800.0, 0.0}, {-1200.0, 0.0}, {-600.0, 0.0},
        {0.0, 0.0}, {600.0, 0.0}, {1200.0, 0.0}, {1800.0, 0.0}},
        RoadProfile::HighCapacity, RoadGrade::GradeSeparated);
    add_corridor({{-1800.0, 600.0}, {-1200.0, 600.0}, {-600.0, 600.0},
        {0.0, 600.0}, {600.0, 600.0}, {1200.0, 600.0}, {1800.0, 600.0}},
        RoadProfile::Collector);
    add_corridor({{-1800.0, 1200.0}, {-1200.0, 1200.0}, {-600.0, 1200.0},
        {0.0, 1200.0}, {600.0, 1200.0}, {1200.0, 1200.0}, {1800.0, 1200.0}},
        RoadProfile::Arterial);
    add_corridor({{-1800.0, -300.0}, {-1200.0, -300.0}, {-600.0, -300.0},
        {0.0, -300.0}, {600.0, -300.0}, {1200.0, -300.0}, {1800.0, -300.0}},
        RoadProfile::Collector);
    add_corridor({{-1800.0, 300.0}, {-1200.0, 300.0}, {-600.0, 300.0},
        {0.0, 300.0}, {600.0, 300.0}, {1200.0, 300.0}, {1800.0, 300.0}},
        RoadProfile::Arterial);
    add_corridor({{-1800.0, 900.0}, {-1200.0, 900.0}, {-600.0, 900.0},
        {0.0, 900.0}, {600.0, 900.0}, {1200.0, 900.0}, {1800.0, 900.0}},
        RoadProfile::Collector);
    add_corridor({{-1800.0, 1500.0}, {-1200.0, 1500.0}, {-600.0, 1500.0},
        {0.0, 1500.0}, {600.0, 1500.0}, {1200.0, 1500.0}, {1800.0, 1500.0}},
        RoadProfile::Arterial);
    add_corridor({{-1200.0, -1000.0}, {-1200.0, -400.0}, {-1200.0, 200.0},
        {-1200.0, 800.0}, {-1200.0, 1400.0}, {-1200.0, 1800.0}},
        RoadProfile::Arterial);
    add_corridor({{-400.0, -1000.0}, {-400.0, -400.0}, {-400.0, 200.0},
        {-400.0, 800.0}, {-400.0, 1400.0}, {-400.0, 1800.0}},
        RoadProfile::Collector);
    add_corridor({{400.0, -1000.0}, {400.0, -400.0}, {400.0, 200.0},
        {400.0, 800.0}, {400.0, 1400.0}, {400.0, 1800.0}},
        RoadProfile::HighCapacity, RoadGrade::GradeSeparated);
    add_corridor({{1200.0, -1000.0}, {1200.0, -400.0}, {1200.0, 200.0},
        {1200.0, 800.0}, {1200.0, 1400.0}, {1200.0, 1800.0}},
        RoadProfile::Arterial);
    add_corridor({{-1600.0, -1000.0}, {-1600.0, -400.0}, {-1600.0, 200.0},
        {-1600.0, 800.0}, {-1600.0, 1400.0}, {-1600.0, 1800.0}},
        RoadProfile::Collector);
    add_corridor({{-800.0, -1000.0}, {-800.0, -400.0}, {-800.0, 200.0},
        {-800.0, 800.0}, {-800.0, 1400.0}, {-800.0, 1800.0}},
        RoadProfile::Arterial);
    add_corridor({{800.0, -1000.0}, {800.0, -400.0}, {800.0, 200.0},
        {800.0, 800.0}, {800.0, 1400.0}, {800.0, 1800.0}},
        RoadProfile::Collector);
    add_corridor({{1600.0, -1000.0}, {1600.0, -400.0}, {1600.0, 200.0},
        {1600.0, 800.0}, {1600.0, 1400.0}, {1600.0, 1800.0}},
        RoadProfile::Arterial);
    add_corridor({{1200.0, -3500.0}, {4000.0, -3500.0}, {7000.0, -3500.0},
        {10000.0, -3500.0}, {13000.0, -3500.0}, {16000.0, -3500.0},
        {19000.0, -3500.0}, {22000.0, -3500.0}}, RoadProfile::HighCapacity, RoadGrade::GradeSeparated);
    add_corridor({{-16000.0, 4500.0}, {-14000.0, 4500.0}, {-12000.0, 4500.0},
        {-10000.0, 4500.0}, {-8000.0, 4500.0}, {-6000.0, 4500.0},
        {-4000.0, 4500.0}, {-1800.0, 4500.0}}, RoadProfile::Arterial);
    add_corridor({{5200.0, -14000.0}, {5200.0, -9000.0}, {5200.0, -4000.0},
        {5200.0, 1000.0}, {5200.0, 6500.0}, {5200.0, 12000.0},
        {5200.0, 19000.0}, {5200.0, 27000.0}}, RoadProfile::HighCapacity, RoadGrade::GradeSeparated);
    add_corridor({{-7200.0, -10000.0}, {-7200.0, -5000.0}, {-7200.0, 0.0},
        {-7200.0, 5000.0}, {-7200.0, 11000.0}, {-7200.0, 18000.0}}, RoadProfile::Arterial);
    add_corridor({{1600.0, 17000.0}, {5000.0, 17000.0}, {8000.0, 17000.0},
        {11000.0, 17000.0}, {14000.0, 17000.0}, {18000.0, 17000.0},
        {22000.0, 17000.0}}, RoadProfile::HighCapacity, RoadGrade::GradeSeparated);
    add_corridor({{-18000.0, -10000.0}, {-18000.0, -4000.0}, {-18000.0, 2000.0},
        {-18000.0, 8000.0}, {-18000.0, 15000.0}, {-18000.0, 21000.0},
        {-18000.0, 27000.0}}, RoadProfile::HighCapacity, RoadGrade::GradeSeparated);
    add_corridor({{-10000.0, 1200.0}, {-8000.0, 1200.0}, {-6500.0, 1200.0},
        {-5000.0, 1200.0}, {-3600.0, 1200.0}, {-2400.0, 1200.0},
        {-1200.0, 1200.0}}, RoadProfile::Arterial);

    std::string error;
    if (!source.validate(&error)) throw std::runtime_error("fixed renderer road fixture invalid: " + error);
    return source;
}

}

bool append_benchmark_metadata(const std::filesystem::path& path, std::string_view metadata) {
    std::ofstream trailer(path, std::ios::binary | std::ios::app);
    if (!trailer) return false;
    trailer << "\nMETROPLEX_BENCHMARK_META:" << metadata << "\n";
    return static_cast<bool>(trailer);
}

std::string json_escape(std::string_view value) {
    std::string escaped;
    escaped.reserve(value.size());
    for (const char character : value) {
        switch (character) {
        case '\\': escaped += "\\\\"; break;
        case '"': escaped += "\\\""; break;
        case '\n': escaped += "\\n"; break;
        case '\r': escaped += "\\r"; break;
        case '\t': escaped += "\\t"; break;
        default:
            if (static_cast<unsigned char>(character) >= 0x20U) escaped += character;
            break;
        }
    }
    return escaped;
}

std::string corridor_asset_key(metroplex::corridor::CorridorAssetReference reference) {
    return std::format("{:016x}:{:016x}:{}", reference.asset_id.high, reference.asset_id.low, reference.revision);
}

#if defined(METROPLEX_WEB_UI_AVAILABLE)
std::optional<std::string> web_json_string(std::string_view json, std::string_view key) {
    const std::string token = "\"" + std::string(key) + "\":";
    auto position = json.find(token);
    if (position == std::string_view::npos) return {};
    position += token.size();
    while (position < json.size() && json[position] == ' ') ++position;
    if (position >= json.size() || json[position] != '"') return {};
    std::string value;
    for (++position; position < json.size(); ++position) {
        const char character = json[position];
        if (character == '"') return value;
        if (character != '\\') { value += character; continue; }
        if (++position >= json.size()) return {};
        switch (json[position]) {
        case '"': value += '"'; break;
        case '\\': value += '\\'; break;
        case '/': value += '/'; break;
        case 'b': value += '\b'; break;
        case 'f': value += '\f'; break;
        case 'n': value += '\n'; break;
        case 'r': value += '\r'; break;
        case 't': value += '\t'; break;
        default: return {};
        }
    }
    return {};
}

std::optional<double> web_json_number(std::string_view json, std::string_view key) {
    const std::string token = "\"" + std::string(key) + "\":";
    auto position = json.find(token);
    if (position == std::string_view::npos) return {};
    position += token.size();
    while (position < json.size() && json[position] == ' ') ++position;
    double value = 0.0;
    const auto result = std::from_chars(json.data() + position, json.data() + json.size(), value);
    if (result.ec != std::errc{}) return {};
    return value;
}

std::optional<bool> web_json_bool(std::string_view json, std::string_view key) {
    const std::string token = "\"" + std::string(key) + "\":";
    auto position = json.find(token);
    if (position == std::string_view::npos) return {};
    position += token.size();
    while (position < json.size() && json[position] == ' ') ++position;
    if (json.substr(position, 4U) == "true") return true;
    if (json.substr(position, 5U) == "false") return false;
    return {};
}

std::optional<metroplex::corridor::CorridorAssetReference> corridor_asset_reference(std::string_view value) {
    const auto first = value.find(':');
    const auto second = first == std::string_view::npos ? std::string_view::npos : value.find(':', first + 1U);
    if (first == std::string_view::npos || second == std::string_view::npos) return {};
    metroplex::corridor::CorridorAssetReference reference{};
    const auto high = std::from_chars(value.data(), value.data() + first, reference.asset_id.high, 16);
    const auto low = std::from_chars(value.data() + first + 1U, value.data() + second, reference.asset_id.low, 16);
    const auto revision = std::from_chars(value.data() + second + 1U, value.data() + value.size(), reference.revision);
    if (high.ec != std::errc{} || low.ec != std::errc{} || revision.ec != std::errc{} ||
        !reference.asset_id.valid() || reference.revision == 0U) return {};
    return reference;
}

std::optional<metroplex::ui::UiControlId> web_ui_control(std::string_view name) {
    using enum metroplex::ui::UiControlId;
    if (name == "Roads") return Roads;
    if (name == "Zoning") return Zoning;
    if (name == "Civic") return Civic;
    if (name == "Rail") return Rail;
    if (name == "Utilities") return Utilities;
    if (name == "InspectTool") return InspectTool;
    if (name == "Demolition") return Demolition;
    if (name == "MunicipalitiesScreen") return MunicipalitiesScreen;
    if (name == "FinanceScreen") return FinanceScreen;
    if (name == "StatisticsScreen") return StatisticsScreen;
    if (name == "RailServicesScreen") return RailServicesScreen;
    if (name == "RoadLocal") return RoadLocal;
    if (name == "RoadCollector") return RoadCollector;
    if (name == "RoadArterial") return RoadArterial;
    if (name == "RoadHighway") return RoadHighway;
    if (name == "ZoneResidential") return ZoneResidential;
    if (name == "ZoneCommercial") return ZoneCommercial;
    if (name == "ZoneIndustrial") return ZoneIndustrial;
    if (name == "ZoneOffice") return ZoneOffice;
    if (name == "ZoneMixed") return ZoneMixed;
    if (name == "RailTrack") return RailTrack;
    if (name == "RailTrackSingle") return RailTrackSingle;
    if (name == "RailTrackDouble") return RailTrackDouble;
    if (name == "RailTrackElevated") return RailTrackElevated;
    if (name == "RailTrackUnderground") return RailTrackUnderground;
    if (name == "RailStation") return RailStation;
    if (name == "RailStationSurface") return RailStationSurface;
    if (name == "RailStationElevated") return RailStationElevated;
    if (name == "RailStationUnderground") return RailStationUnderground;
    if (name == "RailDepot") return RailDepot;
    if (name == "RailService") return RailService;
    if (name == "RailServiceRapid") return RailServiceRapid;
    if (name == "CivicFire") return CivicFire;
    if (name == "CivicPolice") return CivicPolice;
    if (name == "CivicHealthcare") return CivicHealthcare;
    if (name == "CivicEducation") return CivicEducation;
    if (name == "UtilityWater") return UtilityWater;
    if (name == "UtilitySewage") return UtilitySewage;
    if (name == "UtilityPower") return UtilityPower;
    if (name == "SaveCity" || name == "QuickSave") return QuickSave;
    if (name == "OpenMenu") return OpenMenu;
    if (name == "Overview") return Overview;
    if (name == "ToggleDataPanel") return ToggleDataPanel;
    if (name == "TrainCabView") return TrainCabView;
    if (name == "PauseResume") return PauseResume;
    if (name == "PauseLoad") return PauseLoad;
    if (name == "PauseSettings") return PauseSettings;
    if (name == "PauseExit") return PauseExit;
    if (name == "PauseMainMenu") return PauseMainMenu;
    if (name == "ExitDesktop") return ExitDesktop;
    if (name == "ExitTitle") return ExitTitle;
    if (name == "ExitCancel") return ExitCancel;
    if (name == "MainContinue") return MainContinue;
    if (name == "MainNewGame") return MainNewGame;
    if (name == "MainSettings") return MainSettings;
    if (name == "MainQuit") return MainQuit;
    if (name == "DemoContinueToFull") return DemoContinueToFull;
    if (name == "DemoExit") return DemoExit;
    if (name == "SettingsMute") return SettingsMute;
    if (name == "SettingsAutosaveDown") return SettingsAutosaveDown;
    if (name == "SettingsAutosaveUp") return SettingsAutosaveUp;
    if (name == "SettingsGraphicsLow") return SettingsGraphicsLow;
    if (name == "SettingsGraphicsMedium") return SettingsGraphicsMedium;
    if (name == "SettingsGraphicsHigh") return SettingsGraphicsHigh;
    if (name == "SettingsPanDown") return SettingsPanDown;
    if (name == "SettingsPanUp") return SettingsPanUp;
    if (name == "SettingsZoomDown") return SettingsZoomDown;
    if (name == "SettingsZoomUp") return SettingsZoomUp;
    if (name == "SettingsEdgeScroll") return SettingsEdgeScroll;
    if (name == "SettingsVsync") return SettingsVsync;
    if (name == "SettingsFrameRateDown") return SettingsFrameRateDown;
    if (name == "SettingsFrameRateUp") return SettingsFrameRateUp;
    if (name == "SettingsSave") return SettingsSave;
    if (name == "SettingsBack") return SettingsBack;
    if (name == "NewGameTerrainPrev") return NewGameTerrainPrev;
    if (name == "NewGameTerrainNext") return NewGameTerrainNext;
    if (name == "NewGameSeedReroll") return NewGameSeedReroll;
    if (name == "NewGameWaterDown") return NewGameWaterDown;
    if (name == "NewGameWaterUp") return NewGameWaterUp;
    if (name == "NewGameConfirm") return NewGameConfirm;
    if (name == "NewGameCancel") return NewGameCancel;
    if (name == "TutorialSkip") return TutorialSkip;
    return {};
}

std::string_view web_ui_screen_name(metroplex::ui::UiScreen screen) noexcept {
    using enum metroplex::ui::UiScreen;
    switch (screen) {
    case City: return "City";
    case Statistics: return "Statistics";
    case Finance: return "Finance";
    case Municipalities: return "Municipalities";
    case RailServices: return "RailServices";
    case Notifications: return "Notifications";
    case Settings: return "Settings";
    case MainMenu: return "MainMenu";
    case PauseMenu: return "PauseMenu";
    case ExitMenu: return "ExitMenu";
    case DemoEnding: return "DemoEnding";
    case NewGameSetup: return "NewGameSetup";
    }
    return "City";
}

std::string_view web_tutorial_highlight(metroplex::ui::TutorialHighlightTarget target) noexcept {
    using enum metroplex::ui::TutorialHighlightTarget;
    switch (target) {
    case None: return "None";
    case RoadMenu: return "RoadMenu";
    case ZoningMenu: return "ZoningMenu";
    case ElectricityTool: return "ElectricityTool";
    case WaterTool: return "WaterTool";
    case SewageTool: return "SewageTool";
    case SimulationControls: return "SimulationControls";
    case InspectTool: return "InspectTool";
    case DataViewButton: return "DataViewButton";
    case FinanceButton: return "FinanceButton";
    case CivicMenu: return "CivicMenu";
    case RailMenu: return "RailMenu";
    }
    return "None";
}
#endif

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR command_line, int) {
    using namespace metroplex;
    const auto runtime_paths = shipping::RuntimePaths::from_process();
    core::initialize_logging(runtime_paths.log_root / "metroplex.log");
    try {
        shipping::SettingsState shipping_settings{};
        std::string settings_error;
        (void)shipping::load_settings(runtime_paths.settings_path, shipping_settings, &settings_error);
        const std::wstring arguments = command_line ? command_line : L"";
#ifdef METROPLEX_RENDER_BENCHMARK
        constexpr bool render_benchmark = true;
#else
        const bool render_benchmark = arguments.find(L"--render-benchmark") != std::wstring::npos;
#endif
        if (render_benchmark) {
            // Keep the fixed gate from being dominated by unrelated desktop
            // scheduler pre-emption while leaving enough priority for the OS,
            // driver, and capture stack to make progress.
            if (!SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS)) {
                core::log(core::LogLevel::Warning, "Could not raise fixed renderer benchmark process priority");
            }
            shipping_settings.width = 1920U;
            shipping_settings.height = 1080U;
            shipping_settings.vsync = false;
            shipping_settings.edge_scroll = false;
            shipping_settings.graphics = shipping::GraphicsPreset::Medium;
        }
        const auto argument_value = [&](std::wstring_view key) -> std::wstring {
            const auto position = arguments.find(key);
            if (position == std::wstring::npos) return {};
            auto value = arguments.substr(position + key.size());
            if (!value.empty() && value.front() == L'"') {
                value.erase(0, 1);
                const auto end = value.find(L'"');
                if (end != std::wstring::npos) value.resize(end);
                return value;
            }
            const auto end = value.find(L' ');
            if (end != std::wstring::npos) value.resize(end);
            return value;
        };
        const auto benchmark_city_argument = argument_value(L"--benchmark-city=");
        const auto playable_city_argument = argument_value(L"--play-city=");
        if (!benchmark_city_argument.empty() && !playable_city_argument.empty())
            throw std::runtime_error("benchmark-city and play-city cannot be combined");
        const bool playable_city_fixture = !playable_city_argument.empty();
        std::uint64_t benchmark_city_population = 0U;
        if (!benchmark_city_argument.empty() || playable_city_fixture) {
            benchmark_city_population = std::stoull(playable_city_fixture ?
                playable_city_argument : benchmark_city_argument);
            if (benchmark_city_population == 0U)
                throw std::runtime_error("city fixture population must be greater than zero");
        }
        const bool benchmark_city_build_burst = benchmark_city_population > 0U &&
            arguments.find(L"--benchmark-city-build-burst") != std::wstring::npos;
        const auto visual_scene = argument_value(L"--visual-scene=");
        const auto road_density_argument = argument_value(L"--road-density=");
        std::optional<float> forced_time_of_day;
        if (const auto value = argument_value(L"--time-of-day="); !value.empty()) {
            forced_time_of_day = graphics::wrap_hour(std::stof(value));
        }
        const auto fixed_road_density = road_density_argument == L"empty" ? FixedRoadDensity::Empty :
            road_density_argument == L"small" ? FixedRoadDensity::Small : FixedRoadDensity::Dense;
        double benchmark_focus_x = fixed_renderer_focus_x;
        double benchmark_focus_z = fixed_renderer_focus_z;
        double benchmark_yaw = fixed_renderer_yaw;
        if (visual_scene == L"junction") {
            benchmark_focus_x = 96.0;
            benchmark_focus_z = 20.0;
            benchmark_yaw = 0.34;
        } else if (visual_scene == L"building-slope") {
            benchmark_focus_x = 4200.0;
            benchmark_focus_z = 0.0;
            benchmark_yaw = 0.56;
        } else if (visual_scene == L"terrain-showcase") {
            if (arguments.find(L"--terrain=mountainous") != std::wstring::npos ||
                arguments.find(L"--terrain=ridge") != std::wstring::npos) {
                benchmark_focus_x = 4200.0;
                benchmark_focus_z = 0.0;
                benchmark_yaw = 0.78;
            } else if (arguments.find(L"--terrain=coastal") != std::wstring::npos) {
                benchmark_focus_x = 0.0;
                benchmark_focus_z = 0.0;
                benchmark_yaw = 0.22;
            } else {
                benchmark_focus_x = 0.0;
                benchmark_focus_z = 0.0;
                benchmark_yaw = 0.28;
            }
        }
        std::filesystem::path benchmark_output_dir = std::filesystem::current_path() / "out";
        if (const auto value = argument_value(L"--benchmark-output="); !value.empty()) benchmark_output_dir = value;
        const bool demo_build =
#ifdef METROPLEX_DEMO_BUILD
            true;
#else
            arguments.find(L"--demo") != std::wstring::npos;
#endif
        const bool smoke_test = arguments.find(L"--smoke-test") != std::wstring::npos;
        const bool save_self_test = arguments.find(L"--save-self-test") != std::wstring::npos;
        std::filesystem::path building_visual_capture_dir;
        if (const auto value = argument_value(L"--building-visual-capture="); !value.empty())
            building_visual_capture_dir = value;
        const bool building_visual_capture = !building_visual_capture_dir.empty();
        std::filesystem::path japan_night_capture_dir;
        if (const auto value = argument_value(L"--japan-night-capture="); !value.empty())
            japan_night_capture_dir = value;
        const bool japan_night_capture = !japan_night_capture_dir.empty();
        const bool japan_night_showcase = japan_night_capture ||
            arguments.find(L"--japan-night-showcase") != std::wstring::npos;
        std::filesystem::path playable_city_capture_path;
        if (const auto value = argument_value(L"--play-city-capture="); !value.empty())
            playable_city_capture_path = value;
        const bool playable_city_capture = !playable_city_capture_path.empty();
        std::filesystem::path ui_screenshot_path;
        if (const auto value = argument_value(L"--ui-screenshot="); !value.empty())
            ui_screenshot_path = value;
        const bool borderless_fullscreen_requested =
            arguments.find(L"--borderless") != std::wstring::npos ||
            !ui_screenshot_path.empty();
        const bool playable_city_cab_demo =
            arguments.find(L"--play-city-cab-demo") != std::wstring::npos;
        std::wstring playable_city_capture_view = L"overview";
        if (const auto value = argument_value(L"--play-city-capture-view="); !value.empty())
            playable_city_capture_view = value;
        if (building_visual_capture && japan_night_showcase)
            throw std::runtime_error("building and Japan showcase capture modes cannot be combined");
        if (playable_city_capture && !playable_city_fixture)
            throw std::runtime_error("play-city-capture requires --play-city");
        if (playable_city_cab_demo && !playable_city_fixture)
            throw std::runtime_error("play-city-cab-demo requires --play-city");
        if (playable_city_capture && (building_visual_capture || japan_night_showcase))
            throw std::runtime_error("playable city capture cannot be combined with another visual capture mode");
        if (!ui_screenshot_path.empty() && (render_benchmark || smoke_test ||
            playable_city_capture || building_visual_capture || japan_night_showcase))
            throw std::runtime_error(
                "ui-screenshot cannot be combined with a headless or no-UI capture mode");
#if !defined(METROPLEX_WEB_UI_AVAILABLE)
        if (!ui_screenshot_path.empty())
            throw std::runtime_error("ui-screenshot requires the web-ui build");
#endif
        if (playable_city_capture && playable_city_capture_view != L"overview" &&
            playable_city_capture_view != L"station" &&
            playable_city_capture_view != L"residential" &&
            playable_city_capture_view != L"industrial" &&
            playable_city_capture_view != L"rail" &&
            playable_city_capture_view != L"edge" &&
            playable_city_capture_view != L"edge_south" &&
            playable_city_capture_view != L"edge_north" &&
            playable_city_capture_view != L"edge_west" &&
            playable_city_capture_view != L"edge_east" &&
            playable_city_capture_view != L"hero" &&
            playable_city_capture_view != L"cab" &&
            playable_city_capture_view != L"night")
            throw std::runtime_error("unknown play-city-capture-view");
        std::filesystem::path perf_capture_path;
        std::filesystem::path ui_icon_capture_path;
        std::wstring perf_scenario = L"static";
        std::wstring ui_icon_capture_mode = L"roads";
        std::uint32_t perf_frames = 0;
        std::uint32_t perf_warmup_frames = 8U;
        double perf_seconds = 0.0;
        if (const auto value = argument_value(L"--perf-capture="); !value.empty()) perf_capture_path = value;
        if (const auto value = argument_value(L"--ui-icon-capture="); !value.empty()) ui_icon_capture_path = value;
        if (const auto value = argument_value(L"--ui-icon-capture-mode="); !value.empty()) ui_icon_capture_mode = value;
        if (const auto value = argument_value(L"--perf-scenario="); !value.empty()) perf_scenario = value;
        if (const auto value = argument_value(L"--perf-frames="); !value.empty()) {
            perf_frames = static_cast<std::uint32_t>(std::stoul(value));
        }
        if (const auto value = argument_value(L"--perf-warmup="); !value.empty()) {
            perf_warmup_frames = static_cast<std::uint32_t>(std::stoul(value));
        }
        if (const auto value = argument_value(L"--perf-seconds="); !value.empty()) {
            perf_seconds = std::stod(value);
            if (!std::isfinite(perf_seconds) || perf_seconds <= 0.0)
                throw std::runtime_error("perf-seconds must be finite and positive");
        }
        if (!perf_capture_path.empty()) {
            if (const auto value = argument_value(L"--perf-width="); !value.empty())
                shipping_settings.width = std::clamp(
                    static_cast<std::uint32_t>(std::stoul(value)), 960U, 3840U);
            if (const auto value = argument_value(L"--perf-height="); !value.empty())
                shipping_settings.height = std::clamp(
                    static_cast<std::uint32_t>(std::stoul(value)), 540U, 2160U);
            if (perf_frames == 0U && perf_seconds == 0.0) perf_frames = 32U;
        }
        if (!ui_icon_capture_path.empty()) {
            if (ui_icon_capture_mode != L"roads" && ui_icon_capture_mode != L"zoning" &&
                ui_icon_capture_mode != L"civic" && ui_icon_capture_mode != L"terrain" &&
                ui_icon_capture_mode != L"underground" && ui_icon_capture_mode != L"utility") {
                throw std::runtime_error(
                    "UI icon capture mode must be roads, zoning, civic, terrain, underground, or utility");
            }
            shipping_settings.width = 1920U;
            shipping_settings.height = 1080U;
            if (const auto value = argument_value(L"--ui-icon-capture-width="); !value.empty()) {
                shipping_settings.width = std::clamp(static_cast<std::uint32_t>(std::stoul(value)), 960U, 3840U);
            }
            if (const auto value = argument_value(L"--ui-icon-capture-height="); !value.empty()) {
                shipping_settings.height = std::clamp(static_cast<std::uint32_t>(std::stoul(value)), 540U, 2160U);
            }
            shipping_settings.vsync = false;
        }
#if defined(METROPLEX_WEB_UI_AVAILABLE)
        // The WebView is the product UI. Keep benchmark/smoke-test runs
        // headless and deterministic, but retain it for the explicit cab-view
        // acceptance capture and ordinary desktop play.
        const bool web_ui_requested = !render_benchmark && !smoke_test &&
            (benchmark_city_population == 0U || playable_city_fixture) &&
            (perf_capture_path.empty() || playable_city_cab_demo) &&
            !building_visual_capture && !japan_night_showcase &&
            !playable_city_capture;
#endif
        if (building_visual_capture) {
            shipping_settings.width = 1920U;
            shipping_settings.height = 1080U;
            shipping_settings.vsync = false;
            shipping_settings.edge_scroll = false;
            shipping_settings.graphics = shipping::GraphicsPreset::High;
            forced_time_of_day = 0.0F;
        }
        if (japan_night_showcase) {
            shipping_settings.vsync = false;
            shipping_settings.edge_scroll = false;
            shipping_settings.graphics = shipping::GraphicsPreset::High;
            forced_time_of_day = 0.0F;
        }
        if (japan_night_capture) {
            shipping_settings.width = 1920U;
            shipping_settings.height = 1080U;
        }
        if (playable_city_capture) {
            shipping_settings.width = 1920U;
            shipping_settings.height = 1080U;
            shipping_settings.vsync = false;
            shipping_settings.edge_scroll = false;
            shipping_settings.graphics = shipping::GraphicsPreset::High;
            if (!forced_time_of_day) forced_time_of_day = 10.0F;
        }
        const bool curve_benchmark = arguments.find(L"--curve-heavy") != std::wstring::npos;
        const bool flat_terrain = building_visual_capture || japan_night_showcase ||
            (!render_benchmark && arguments.find(L"--flat-terrain") != std::wstring::npos);
        const bool hydrology_debug = arguments.find(L"--hydrology-debug") != std::wstring::npos;
        auto terrain_debug_mode = terrain::TerrainMaterialDebugMode::None;
        if (const auto value = argument_value(L"--terrain-debug="); !value.empty()) {
            char name[32]{};
            const auto length = std::min(value.size(), sizeof(name) - 1U);
            for (std::size_t i = 0; i < length; ++i) name[i] = static_cast<char>(value[i] & 0x7F);
            terrain_debug_mode = terrain::parse_terrain_debug_mode(name);
        }
        if (const auto position = arguments.find(L"--validate-save="); position != std::wstring::npos) {
            const auto save_path = std::filesystem::path(arguments.substr(position + 16U));
            game::GameSessionPersistentState loaded{}; game::SaveMetadata metadata{}; std::string load_error;
            bool valid = game::load_game_session(save_path, loaded, &load_error, &metadata);
            if (!valid) {
                shipping::CitySaveState city{}; std::string city_error;
                valid = shipping::load_city(save_path, city, &city_error, &metadata);
                if (!valid) load_error += "; city: " + city_error;
            }
            core::log_format(valid ? core::LogLevel::Info : core::LogLevel::Error, "Save validation {}: {}", valid ? "passed" : "failed", valid ? metadata.build_version : load_error);
            core::shutdown_logging(); return valid ? 0 : 2;
        }
        std::uint64_t road_benchmark_count = 0U;
        if (const auto position = arguments.find(L"--road-count="); position != std::wstring::npos) {
            road_benchmark_count = std::stoull(arguments.substr(position + 13U));
        }
        platform::windows::Win32Window window;
        graphics::dx12::Dx12Renderer renderer;
#if defined(METROPLEX_WEB_UI_AVAILABLE)
        std::deque<std::string> web_ui_messages;
        platform::windows::WebView2Host web_ui;
        bool web_ui_enabled = false;
#endif
        if (!window.create(L"Metroplex", shipping_settings.width, shipping_settings.height, [&](std::uint32_t width, std::uint32_t height) {
                renderer.resize(width, height);
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                web_ui.resize(width, height);
#endif
            }, playable_city_capture || borderless_fullscreen_requested ||
                (!perf_capture_path.empty() && playable_city_cab_demo),
                borderless_fullscreen_requested)) {
            core::log(core::LogLevel::Fatal, "Metroplex window creation failed");
            core::shutdown_logging();
            return 1;
        }
        renderer.initialize(window.native_handle(), window.width(), window.height());
        renderer.set_vsync(shipping_settings.vsync);
        renderer.set_draw_distance_scale(shipping_settings.graphics == shipping::GraphicsPreset::Low ? 0.85 :
            shipping_settings.graphics == shipping::GraphicsPreset::High ? 1.15 : 1.0);
        renderer.set_visual_quality(static_cast<std::uint32_t>(shipping_settings.graphics));
#if defined(METROPLEX_WEB_UI_AVAILABLE)
        if (web_ui_requested) {
            const auto document = runtime_paths.install_root / "web_ui" / "final.html";
            web_ui_enabled = web_ui.initialize(window.native_handle(), document, true,
                [&web_ui_messages](std::string_view message) {
                    if (web_ui_messages.size() < 512U) web_ui_messages.emplace_back(message);
                });
            if (!web_ui_enabled)
                core::log_format(core::LogLevel::Warning, "Web UI unavailable; using native UI: {}", web_ui.error());
        }
#endif
        window.show();
        core::log_format(core::LogLevel::Info, "Metroplex started with {} backend", renderer.backend_name());
        core::log_format(core::LogLevel::Info, "Metroplex build {}", shipping::build_version);

        std::optional<app::PopulationCityBlueprint> playable_city_blueprint;
        if (playable_city_fixture) {
            const auto blueprint_started = std::chrono::steady_clock::now();
            auto city_config = app::population_city_config_for_target(
                benchmark_city_population);
            if (const auto value = argument_value(L"--seed="); !value.empty())
                city_config.seed = std::stoull(value);
            playable_city_blueprint.emplace(app::make_population_city_blueprint(city_config));
            std::string city_error;
            if (!app::validate_population_city_blueprint(*playable_city_blueprint, &city_error))
                throw std::runtime_error("playable city blueprint invalid: " + city_error);
            const auto blueprint_ms = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - blueprint_started).count();
            core::log_format(core::LogLevel::Info,
                "Playable city blueprint: {} blocks, {} parcels, {} roads in {:.3f} ms",
                city_config.blocks_x * city_config.blocks_z,
                playable_city_blueprint->metrics.total_parcels,
                playable_city_blueprint->roads.segments().size(), blueprint_ms);
        }
        transport::RoadNetworkSource road_source = road_benchmark_count > 0U ?
            make_render_fixture(road_benchmark_count, curve_benchmark) :
            playable_city_blueprint ? playable_city_blueprint->roads :
            benchmark_city_population > 0U ? make_population_benchmark_road_fixture() :
            (building_visual_capture || japan_night_showcase) ? transport::RoadNetworkSource{} :
            render_benchmark ? make_camera_world_surface_fixture(fixed_road_density) :
            transport::RoadNetworkSource::make_irregular_fixture();
        transport::RoadNetwork routing;
        corridor::CorridorRuntimeState corridor_runtime;
        std::string corridor_restore_error;
        if (!corridor_runtime.restore({}, road_source, {}, &corridor_restore_error)) {
            throw std::runtime_error("could not initialize corridor runtime: " + corridor_restore_error);
        }
        const auto road_visual_registry = graphics::RoadVisualRegistry::make_default();
        const double road_render_page_size = road_benchmark_count > 0U ? 512.0 :
            render_benchmark ? 4.0 : 32.0;
        auto road_visual_snapshot = graphics::build_road_visual_snapshot(
            road_source, road_visual_registry, road_render_page_size);
        graphics::RoadRenderPageCache road_cache(road_render_page_size);
        terrain::TerrainConfig terrain_config{};
#ifdef METROPLEX_RENDER_BENCHMARK
        terrain_config.seed = 0x4D4554524F504C58ULL;
#endif
        terrain_config.fixture = render_benchmark ? terrain::TerrainFixture::RiverValley :
            flat_terrain ? terrain::TerrainFixture::Flat : terrain::TerrainFixture::Rolling;
        if (arguments.find(L"--terrain=coastal") != std::wstring::npos) terrain_config.fixture = terrain::TerrainFixture::Coastal;
        else if (arguments.find(L"--terrain=river-valley") != std::wstring::npos) terrain_config.fixture = terrain::TerrainFixture::RiverValley;
        else if (arguments.find(L"--terrain=mountainous") != std::wstring::npos || arguments.find(L"--terrain=ridge") != std::wstring::npos) terrain_config.fixture = terrain::TerrainFixture::Ridge;
        if (terrain_config.fixture == terrain::TerrainFixture::Flat) terrain_config.water_level = -100.0;
        if (const auto position = arguments.find(L"--seed="); position != std::wstring::npos) {
            terrain_config.seed = std::stoull(arguments.substr(position + 7U));
        }
        terrain_config.sample_spacing = 0.5;
        terrain::TerrainConfig pending_terrain_config = terrain_config;
        renderer.set_terrain_material(terrain_config.fixture, terrain_config.seed,
            static_cast<float>(terrain_config.water_level), terrain_debug_mode);
        terrain::TerrainHeightfield terrain_heightfield(terrain_config);
        if (visual_scene == L"terrain-showcase" &&
            terrain_config.fixture == terrain::TerrainFixture::Ridge) {
            double best_relief = -1.0;
            for (double z = -4000.0; z <= 4000.0; z += 250.0) {
                for (double x = 2000.0; x <= 6000.0; x += 250.0) {
                    const auto west = terrain_heightfield.sample_generated_height(x - 350.0, z);
                    const auto east = terrain_heightfield.sample_generated_height(x + 350.0, z);
                    const auto north = terrain_heightfield.sample_generated_height(x, z - 350.0);
                    const auto south = terrain_heightfield.sample_generated_height(x, z + 350.0);
                    const double relief_score = std::max(std::abs(static_cast<double>(east - west)),
                        std::abs(static_cast<double>(south - north)));
                    if (relief_score > best_relief) {
                        best_relief = relief_score;
                        benchmark_focus_x = x;
                        benchmark_focus_z = z;
                    }
                }
            }
        }
        struct CompletedTerrainPage {
            std::uint64_t epoch = 0U;
            terrain::TerrainPage page;
        };
        std::mutex terrain_generation_mutex;
        std::deque<CompletedTerrainPage> completed_terrain_pages;
        std::unordered_map<terrain::TerrainPageCoord, std::uint64_t, terrain::TerrainPageCoordHash> terrain_pages_in_flight;
        jobs::JobSystem terrain_generation_jobs(2U);
        std::uint64_t terrain_generation_epoch = 1U;
        const auto reset_async_terrain_generation = [&] {
            std::scoped_lock lock(terrain_generation_mutex);
            ++terrain_generation_epoch;
            completed_terrain_pages.clear();
            terrain_pages_in_flight.clear();
        };
        const auto terrain_quality_step = [&]() -> std::uint32_t {
            if (terrain_heightfield.config().resolution < 33U) return 1U;
            if (shipping_settings.graphics == shipping::GraphicsPreset::Low) return 4U;
            if (shipping_settings.graphics == shipping::GraphicsPreset::High) return 1U;
            return 2U;
        };
        std::uint32_t zoom_tile_size = 1U;
        std::uint32_t zoom_visual_step = terrain_quality_step();
        const auto update_zoom_lod = [&](double world_height) {
            const auto target_tile = graphics::terrain_zoom_tile_size(world_height);
            const auto target_step = graphics::terrain_zoom_visual_step(terrain_quality_step(), world_height);
            if (target_tile > zoom_tile_size) zoom_tile_size = target_tile;
            else if (zoom_tile_size == 4U && world_height < 72.0) zoom_tile_size = 2U;
            else if (zoom_tile_size == 2U && world_height < 36.0) zoom_tile_size = 1U;
            if (target_step > zoom_visual_step) zoom_visual_step = target_step;
            else if (zoom_visual_step >= 8U && world_height < 72.0) zoom_visual_step = std::max(target_step, 4U);
            else if (zoom_visual_step >= 4U && world_height < 36.0) zoom_visual_step = target_step;
        };
        const auto apply_graphics_quality = [&] {
            renderer.set_vsync(shipping_settings.vsync);
            renderer.set_draw_distance_scale(shipping_settings.graphics == shipping::GraphicsPreset::Low ? 0.85 :
                shipping_settings.graphics == shipping::GraphicsPreset::High ? 1.15 : 1.0);
            renderer.set_visual_quality(static_cast<std::uint32_t>(shipping_settings.graphics));
        };
        graphics::TerrainRenderPageCache terrain_cache;
        std::uint64_t terrain_cutout_source_hash = 0U;
        std::uint64_t terrain_cutout_edit_generation = std::numeric_limits<std::uint64_t>::max();
        std::vector<graphics::TerrainRenderCutout> cached_terrain_cutouts;
        graphics::WaterRenderPageCache water_cache;
        graphics::MetroOverviewMesh metro_overview;
        std::uint64_t metro_overview_hash = 0;
        graphics::JapanTerrainDataset japan_terrain;
        graphics::JapanNightShowcaseMetrics japan_showcase_metrics{};
        if (japan_night_showcase) {
            std::string japan_error;
            const auto japan_path = runtime_paths.asset_root / "geodata" / "japan_national.mjp";
            if (!graphics::load_japan_terrain_dataset(japan_path, japan_terrain, &japan_error))
                throw std::runtime_error("could not load Japan showcase terrain: " + japan_error);
            metro_overview = graphics::build_japan_night_showcase(
                japan_terrain, &japan_showcase_metrics);
            if (metro_overview.terrain.vertices.empty() ||
                metro_overview.overlay.vertices.empty())
                throw std::runtime_error("Japan showcase terrain or city lights are empty");
            renderer.update_metro_overview(metro_overview);
            metro_overview_hash = metro_overview.content_hash;
            core::log_format(core::LogLevel::Info,
                "Japan night showcase: {}x{} DEM, {} land samples, {} light points, {:.0f}x{:.0f} km",
                japan_terrain.width, japan_terrain.height,
                japan_showcase_metrics.land_samples,
                japan_showcase_metrics.light_points,
                japan_showcase_metrics.world_width_m / 1000.0,
                japan_showcase_metrics.world_depth_m / 1000.0);
        }
        std::uint64_t metro_edit_generation = 0;
        std::uint64_t metro_structure_generation = 0;
        struct CompletedRoadLod {
            std::uint64_t generation = 0U;
            graphics::CorridorRenderLod lod = graphics::CorridorRenderLod::Near;
            std::unique_ptr<graphics::RoadRenderPageCache> cache;
            std::string error;
        };
        struct CompletedMetroOverview {
            std::uint64_t generation = 0U;
            std::uint64_t request_hash = 0U;
            graphics::MetroZoomBand band = graphics::MetroZoomBand::Close;
            std::unique_ptr<graphics::MetroOverviewMesh> mesh;
            std::string error;
        };
        struct MetroOverviewRequest {
            std::uint64_t generation = 0U;
            std::uint64_t request_hash = 0U;
            graphics::MetroZoomBand band = graphics::MetroZoomBand::Close;
            transport::RoadWorldPosition center{};
            terrain::TerrainPersistentState terrain;
            transport::RoadNetworkSource roads;
            rail::RailPersistentState rails;
            terrain::WaterGeographySnapshot water;
            std::vector<graphics::MetroOverviewStructure> structures;
            bool aggregate_overlay = true;
        };
        std::mutex road_lod_prewarm_mutex;
        std::deque<CompletedRoadLod> completed_road_lods;
        std::deque<CompletedMetroOverview> completed_metro_overviews;
        std::array<std::unique_ptr<graphics::RoadRenderPageCache>, 3U> ready_road_lods{};
        std::array<bool, 3U> ready_road_lod_gpu{};
        std::array<std::uint64_t, 3U> road_lod_retry_after_frame{};
        std::array<std::uint32_t, 3U> road_lod_capacity_rejections{};
        std::array<std::uint64_t, 3U> road_lod_suppressed_signatures{};
        std::optional<graphics::CorridorRenderLod> road_lod_in_flight;
        std::uint64_t road_lod_in_flight_generation = 0U;
        std::uint64_t road_lod_generation = 1U;
        std::uint64_t road_lod_signature = std::numeric_limits<std::uint64_t>::max();
        auto active_road_lod = graphics::CorridorRenderLod::Near;
        std::array<std::unique_ptr<graphics::MetroOverviewMesh>, 5U> ready_metro_overviews{};
        std::array<std::uint64_t, 5U> ready_metro_overview_hashes{};
        std::array<bool, 5U> ready_metro_overview_gpu{};
        std::optional<MetroOverviewRequest> pending_metro_overview_request;
        bool metro_overview_worker_running = false;
        std::optional<std::uint64_t> metro_overview_active_request_hash;
        std::uint64_t metro_overview_active_generation = 0U;
        std::uint64_t metro_overview_generation = 1U;
        std::optional<std::size_t> staged_metro_overview_owner;
        std::uint64_t staged_metro_overview_request_hash = 0U;
        std::uint64_t staged_metro_overview_content_hash = 0U;
        std::array<std::uint64_t, 5U> metro_overview_retry_after_frame{};
        std::array<std::uint32_t, 5U> metro_overview_capacity_rejections{};
        std::array<std::uint64_t, 5U> metro_overview_suppressed_hashes{};
        // Destroy (and join) the worker before any state captured by its jobs.
        jobs::JobSystem road_lod_prewarm_jobs(1U);
        const auto road_lod_index = [](graphics::CorridorRenderLod lod) noexcept {
            switch (lod) {
            case graphics::CorridorRenderLod::Near: return std::size_t{0U};
            case graphics::CorridorRenderLod::Medium: return std::size_t{1U};
            case graphics::CorridorRenderLod::Far: return std::size_t{2U};
            }
            return std::size_t{0U};
        };
        const auto metro_band_index = [](graphics::MetroZoomBand band) noexcept {
            return static_cast<std::size_t>(band);
        };
        terrain::HydrologySystem hydrology;
        terrain::WaterGeographySnapshot water_geography;
        std::unordered_set<terrain::TerrainPageCoord, terrain::TerrainPageCoordHash> water_stream_pending;
        std::uint64_t cached_rail_render_hash = std::numeric_limits<std::uint64_t>::max();
        std::uint64_t cached_rail_static_slice_revision =
            std::numeric_limits<std::uint64_t>::max();
        std::uint64_t cached_rail_train_visual_revision =
            std::numeric_limits<std::uint64_t>::max();
        // Generic RailNetwork service markers are visual-only and move at the
        // same deterministic tick as the asset-backed train overlay.
        std::uint64_t cached_rail_service_visual_tick =
            std::numeric_limits<std::uint64_t>::max();
        std::uint64_t cached_road_activity_visual_tick =
            std::numeric_limits<std::uint64_t>::max();
        graphics::RoadRenderBounds cached_rail_render_bounds{1.0, 1.0, -1.0, -1.0};
        graphics::RoadRenderBounds cached_road_activity_bounds{1.0, 1.0, -1.0, -1.0};
        graphics::RoadActivityVisibility cached_road_activity_visibility{-1.0, -1.0};
        bool benchmark_terrain_cache_executed = false;
        bool benchmark_water_hydrology_executed = false;
        // Every call goes through refresh_terrain_visual, so this tracks a
        // staging advance across input, edit, and streaming paths alike.
        bool terrain_visual_refreshed_this_frame = false;
        std::uint64_t new_game_serial = 0U;
        const auto new_game_seed = [&] {
            auto value = static_cast<std::uint64_t>(std::chrono::high_resolution_clock::now().time_since_epoch().count());
            value ^= ++new_game_serial * 0x9E3779B97F4A7C15ULL;
            value ^= value >> 30U; value *= 0xBF58476D1CE4E5B9ULL;
            value ^= value >> 27U; value *= 0x94D049BB133111EBULL;
            value ^= value >> 31U;
            return value == 0U ? 0x4D4554524F504C58ULL : value;
        };
        const auto new_game_city_id = [&] {
            return std::format("{:016x}{:016x}", new_game_seed(), new_game_seed());
        };
        const auto terrain_fixture_name = [](terrain::TerrainFixture fixture) -> std::string_view {
            switch (fixture) {
            case terrain::TerrainFixture::Flat: return "Flat";
            case terrain::TerrainFixture::Rolling: return "Rolling";
            case terrain::TerrainFixture::Ridge: return "Ridge";
            case terrain::TerrainFixture::Coastal: return "Coastal";
            case terrain::TerrainFixture::RiverValley: return "River Valley";
            }
            return "Rolling";
        };
        const auto cycle_pending_terrain_fixture = [&](int direction) {
            constexpr int fixture_count = 5;
            auto value = static_cast<int>(pending_terrain_config.fixture);
            value = (value + direction + fixture_count) % fixture_count;
            pending_terrain_config.fixture = static_cast<terrain::TerrainFixture>(value);
            if (pending_terrain_config.fixture == terrain::TerrainFixture::Flat) {
                pending_terrain_config.water_level = -100.0;
            } else if (pending_terrain_config.water_level <= -99.0) {
                pending_terrain_config.water_level = 0.0;
            }
        };
        const auto refresh_terrain_visual = [&](double world_height, std::uint32_t max_rebuilds) {
            terrain_visual_refreshed_this_frame = true;
            update_zoom_lod(world_height);
            benchmark_terrain_cache_executed = true;
            const auto road_hash = road_source.state_hash();
            if (road_hash != terrain_cutout_source_hash ||
                metro_edit_generation != terrain_cutout_edit_generation) {
                cached_terrain_cutouts = tunnel_terrain_cutouts(road_source, terrain_heightfield);
                terrain_cutout_source_hash = road_hash;
                terrain_cutout_edit_generation = metro_edit_generation;
            }
            terrain_cache.synchronize(terrain_heightfield, &hydrology.snapshot(),
                zoom_visual_step, zoom_tile_size, max_rebuilds, &water_geography,
                cached_terrain_cutouts);
        };
        water::WaterNetwork water_network;
        water::SewageNetwork sewage_network;
        power::PowerNetwork power_network;
        world::ChunkWorld utility_world({benchmark_city_population > 0U ?
            benchmark_city_population : 1'000U,
            playable_city_blueprint ? playable_city_blueprint->config.chunk_count : 4U,
            0xC175EED});
        economy::AggregateEconomy visual_economy(utility_world);
        visual_economy.tick(0, economy::EconomyMode::Lod);
        land_use::ResidentialHousingConfig visual_housing_config{};
        visual_housing_config.update_period = 1;
        visual_housing_config.development_rate = 0.0;
        land_use::ResidentialHousingSystem visual_housing(utility_world, visual_housing_config);
        land_use::ZoningSystem zoning(utility_world);
        land_use::LandValueSystem visual_land_value(utility_world, visual_economy, visual_housing);
        std::vector<land_use::LandValueExternalInput> visual_land_value_inputs(utility_world.chunks().size());
        for (std::size_t i = 0; i < visual_land_value_inputs.size(); ++i) {
            const auto x = static_cast<double>(utility_world.chunks()[i].coord().x);
            visual_land_value_inputs[i].passenger_accessibility = 0.30 + 0.62 / (1.0 + x * 0.22);
            visual_land_value_inputs[i].customer_accessibility = 0.25 + 0.68 / (1.0 + x * 0.30);
            visual_land_value_inputs[i].freight_accessibility = 0.25 + 0.65 * std::min(1.0, x / 10.0);
            visual_land_value_inputs[i].road_access = 0.38 + 0.54 / (1.0 + x * 0.18);
            visual_land_value_inputs[i].terrain_suitability = 0.90;
            visual_land_value_inputs[i].congestion = std::min(0.80, 0.06 + x * 0.035);
        }
        visual_land_value.set_external_inputs(visual_land_value_inputs);
        std::vector<land_use::HousingMarketInput> visual_housing_inputs(utility_world.chunks().size());
        std::vector<water::PopulationUtilityDemandInput> visual_utility_demand_inputs(utility_world.chunks().size());
        land_use::GeneralizedLandUseConfig visual_land_use_config{};
        visual_land_use_config.update_period = 1;
        visual_land_use_config.property_development_rate = 0.0;
        land_use::GeneralizedLandUseSystem visual_land_use(utility_world, visual_housing, visual_economy, visual_land_use_config);
        visual_land_use.set_zoning_system(&zoning);
        visual_land_use.set_land_value_system(&visual_land_value);
        simulation::MigrationAttractivenessConfig visual_migration_config{};
        visual_migration_config.enabled = true;
        visual_migration_config.update_period = 1;
        visual_migration_config.candidate_radius = 3;
        visual_migration_config.external_in_migration_rate = 0.002;
        visual_migration_config.external_out_migration_rate = 0.001;
        if (benchmark_city_population > 0U && !playable_city_fixture) {
            // Keep the fixture at its requested population so repeated runs
            // compare the same city instead of benchmarking migration growth.
            visual_migration_config.enabled = false;
            visual_migration_config.external_in_migration_rate = 0.0;
            visual_migration_config.external_out_migration_rate = 0.0;
        }
        simulation::MigrationAttractivenessSystem visual_migration(utility_world.chunks().size(), visual_migration_config);
        std::vector<simulation::MigrationResidentialInput> visual_migration_inputs(utility_world.chunks().size());
        std::vector<std::uint64_t> visual_migration_receiving_capacity(
            utility_world.chunks().size());
        const bool megacity_simulation_profile = playable_city_blueprint &&
            playable_city_blueprint->config.target_population >= 5'000'000U;
        transport::TransportDemandConfig visual_transport_config{};
        if (megacity_simulation_profile) {
            // Ten-million-resident fixtures represent 64 aggregate regions,
            // not ten million individual commuters.  Solving the complete
            // 5,000-road assignment at the small-city 0.4-second cadence only
            // produces periodic frame stalls; a slower four-pass regional
            // refresh preserves the same authoritative totals and graph data.
            visual_transport_config.update_period = 128U;
            visual_transport_config.congestion.max_iterations = 4U;
            visual_transport_config.congestion.threads = 4U;
        }
        transport::AggregateTransportDemand visual_transport(
            utility_world.chunks().size(), visual_transport_config);
        rail::RailNetwork rail_network;
        static rail::StationLevelRailLinePathResolver rail_line_resolver;
        rail::RailLineBuilder rail_line_builder{rail_line_resolver};
        rail::RailLineValidation rail_line_validation{};
        std::string rail_line_message;
        // Validation errors and the normal "one stop so far" state should
        // not look the same in the web route builder.  Keep the former as an
        // explicit transient UI state; the draft itself remains entirely in
        // RailLineBuilder and is never serialized here.
        bool rail_line_error = false;
        std::optional<app::RenderBenchmarkRailFixture> render_benchmark_rail_fixture;
        if (render_benchmark && visual_scene != L"terrain-showcase" &&
            visual_scene != L"building-slope") {
            render_benchmark_rail_fixture =
                app::make_render_benchmark_rail_fixture(terrain_config);
            std::string rail_error;
            if (!rail_network.restore_persistent_state(
                    render_benchmark_rail_fixture->persistent_state, &rail_error)) {
                throw std::runtime_error("fixed renderer rail fixture invalid: " + rail_error);
            }
        } else if (playable_city_blueprint) {
            const auto playable_rail = app::make_population_city_rail_fixture(
                *playable_city_blueprint, terrain_heightfield);
            std::string rail_error;
            if (!rail_network.restore_persistent_state(playable_rail, &rail_error)) {
                throw std::runtime_error("playable city rail fixture invalid: " + rail_error);
            }
        }
        transport::GoodsFlowConfig visual_goods_config{};
        if (megacity_simulation_profile) visual_goods_config.update_period = 128U;
        transport::AggregateGoodsFlow visual_goods(
            utility_world.chunks().size(), visual_goods_config);
        const double fixture_gateway_capacity = playable_city_fixture ?
            std::max(100'000.0, static_cast<double>(benchmark_city_population) * 2.0) : 5'000.0;
        visual_goods.add_gateway({1U, 0U, fixture_gateway_capacity, fixture_gateway_capacity,
            fixture_gateway_capacity, fixture_gateway_capacity, 1.0, 1.0, true});
        finance::MunicipalFinanceSystem visual_finance(utility_world.chunks().size());
        civic::CivicServiceConfig visual_civic_config{};
        visual_civic_config.update_period = 8;
        civic::CivicServiceSystem visual_civic(utility_world, visual_economy, visual_housing, visual_land_use, visual_civic_config);
        const double fixture_civic_capacity = playable_city_fixture ?
            std::max(100'000.0, static_cast<double>(benchmark_city_population) * 2.0) : 1'000.0;
        visual_civic.create_facility(civic::CivicServiceType::Fire, utility_world.chunks()[0].coord(), fixture_civic_capacity);
        visual_civic.create_facility(civic::CivicServiceType::Police, utility_world.chunks()[1].coord(), fixture_civic_capacity);
        visual_civic.create_facility(civic::CivicServiceType::Healthcare, utility_world.chunks()[2].coord(), fixture_civic_capacity);
        visual_civic.create_facility(civic::CivicServiceType::Education, utility_world.chunks()[3].coord(), fixture_civic_capacity);
        civic::CivicOutcomeSystem visual_outcomes(utility_world, visual_civic, visual_economy);
        building::BuildingDevelopmentConfig visual_development_config{};
        visual_development_config.update_period = 1;
        visual_development_config.max_evaluations_per_update = 128;
        building::BuildingDevelopmentSystem visual_development(utility_world, visual_development_config);
        building::ParcelBuildingConfig parcel_building_config{};
        // Keep ordinary play on its compact 16-unit fixture. The fixed renderer
        // uses a wider east-bank strip with smaller real parcel buildings, so
        // Close shows streets, façades, shoreline, and relief in one frame.
        parcel_building_config.chunk_world_size = render_benchmark ? 32.0 : 16.0;
        parcel_building_config.minimum_area = render_benchmark ? 20.0 : 40.0;
        parcel_building_config.minimum_frontage = 4.0;
        parcel_building_config.maximum_frontage = playable_city_blueprint ?
            playable_city_blueprint->config.maximum_frontage :
            benchmark_city_population > 0U ? 9.0 :
            render_benchmark ? 5.0 : 18.0;
        parcel_building_config.usable_depth = render_benchmark ? 6.0 : 10.0;
        // Natural play issues permits once per second at x1. Fixed visual
        // benchmarks keep their one-tick cadence because their fixture state
        // is authored and their warm-up interval is deliberately bounded.
        parcel_building_config.update_period = render_benchmark ? 1U : 20U;
        const auto parcel_fixture_started = std::chrono::steady_clock::now();
        assets::GrowableBuildingCatalog growable_building_catalog;
        growable_building_catalog.reset_to_builtins();
        building::ParcelBuildingSystem parcel_buildings(utility_world.chunks().size(), parcel_building_config);
        parcel_buildings.set_growable_asset_catalog(&growable_building_catalog);
        std::vector<building::ParcelFormationInput> parcel_formation(utility_world.chunks().size());
        std::vector<building::ParcelDevelopmentInput> parcel_development_inputs(utility_world.chunks().size());
        std::array<std::array<std::uint64_t, building::DevelopmentRejectionReasonCount>, 4>
            current_development_rejections_by_use{};
        std::array<std::uint64_t, building::DevelopmentRejectionReasonCount>
            current_development_rejections{};
        std::array<double, 4> current_development_pressure_by_use{};
        std::array<double, 4> current_development_vacancy_by_use{};
        const auto current_parcel_development_pressure = [&] {
            if (parcel_development_inputs.empty()) return 0.0;
            double total = 0.0;
            for (const auto& input : parcel_development_inputs)
                total += *std::max_element(input.demand.begin(), input.demand.end());
            return total / static_cast<double>(parcel_development_inputs.size());
        };
        if (playable_city_blueprint) {
            parcel_formation = playable_city_blueprint->parcel_formation;
            for (auto& input : parcel_development_inputs) {
                input.demand[static_cast<std::size_t>(building::BuildingUse::Residential)] = 0.90;
                input.demand[static_cast<std::size_t>(building::BuildingUse::Commercial)] = 0.72;
                input.demand[static_cast<std::size_t>(building::BuildingUse::Industrial)] = 0.68;
                input.demand[static_cast<std::size_t>(building::BuildingUse::Office)] = 0.70;
                input.land_value = 0.65;
                input.accessibility = 0.80;
                input.freight_accessibility = 0.80;
            }
        } else if (benchmark_city_population > 0U) {
            for (auto& formation : parcel_formation)
                formation.use_explicit_candidates = true;
            for (std::uint32_t z = 0U; z < population_benchmark_city_side; ++z) {
                for (std::uint32_t x = 0U; x < population_benchmark_city_side; ++x) {
                    const auto linear = z * population_benchmark_city_side + x;
                    const auto chunk = static_cast<std::size_t>(linear % parcel_formation.size());
                    building::ParcelFormationInput::Candidate candidate{};
                    candidate.footprint = {
                        (static_cast<double>(x) + 0.5) * population_benchmark_block_spacing,
                        (static_cast<double>(z) + 0.5) * population_benchmark_block_spacing,
                        9.0, 9.0, 0.0};
                    candidate.road_id = 1U + linear;
                    candidate.land_use = building::BuildingUse::Residential;
                    candidate.municipality = 1U;
                    candidate.road_access = 1.0;
                    candidate.terrain_suitability = 1.0;
                    parcel_formation[chunk].candidates.push_back(candidate);
                }
            }
            for (auto& input : parcel_development_inputs) {
                input.demand[static_cast<std::size_t>(building::BuildingUse::Residential)] = 0.9;
                input.land_value = 0.65;
                input.accessibility = 0.8;
                input.freight_accessibility = 0.8;
            }
        } else {
            for (std::size_t i = 0; i < parcel_formation.size(); ++i) {
                // The fixed Close shot uses the two compact street-facing assets;
                // warehouse and mixed-use footprints remain available in ordinary
                // play but would occlude this 16 m representative camera view.
                const auto preferred = render_benchmark ?
                    (i % 2U == 0U ? building::BuildingUse::Residential : building::BuildingUse::Commercial) :
                    static_cast<building::BuildingUse>(i % building::BuildingUseCount);
                parcel_formation[i] = {1U, std::clamp(visual_land_value_inputs[i].road_access, 0.0, 1.0), static_cast<transport::RoadSegmentId>(i + 1U), 0.9, 0.0, preferred, 0.5};
                parcel_development_inputs[i].demand[static_cast<std::size_t>(preferred)] = 0.9; parcel_development_inputs[i].land_value = 0.65; parcel_development_inputs[i].accessibility = visual_land_value_inputs[i].passenger_accessibility; parcel_development_inputs[i].freight_accessibility = visual_land_value_inputs[i].freight_accessibility;
            }
        }
        (void)parcel_buildings.rebuild_dirty(parcel_formation);
        if (benchmark_city_population > 0U) {
            const auto find_city_parcel = [&](const building::ParcelRecord& parcel) ->
                const app::CityParcelBlueprint* {
                if (!playable_city_blueprint) return nullptr;
                const auto found = std::find_if(playable_city_blueprint->parcels.begin(),
                    playable_city_blueprint->parcels.end(), [&](const auto& candidate) {
                        return candidate.buildable &&
                            candidate.formation.road_id == parcel.road_id &&
                            std::abs(candidate.formation.footprint.center_x -
                                parcel.footprint.center_x) < 1.0e-6 &&
                            std::abs(candidate.formation.footprint.center_z -
                                parcel.footprint.center_z) < 1.0e-6;
                    });
                return found == playable_city_blueprint->parcels.end() ? nullptr : &*found;
            };
            const auto building_count = static_cast<std::uint64_t>(parcel_buildings.parcels().size());
            const auto residential_count = static_cast<std::uint64_t>(std::count_if(
                parcel_buildings.parcels().begin(), parcel_buildings.parcels().end(),
                [](const auto& parcel) { return parcel.land_use == building::BuildingUse::Residential; }));
            const auto job_count = building_count - residential_count;
            const auto housing_divisor = playable_city_fixture ? residential_count : building_count;
            const auto capacity_each = benchmark_city_population /
                std::max<std::uint64_t>(1U, housing_divisor);
            const auto capacity_remainder = benchmark_city_population %
                std::max<std::uint64_t>(1U, housing_divisor);
            const auto jobs_target = static_cast<std::uint64_t>(std::llround(
                static_cast<double>(benchmark_city_population) * 0.68));
            const auto jobs_each = jobs_target / std::max<std::uint64_t>(1U, job_count);
            const auto jobs_remainder = jobs_target % std::max<std::uint64_t>(1U, job_count);
            double residential_weight_total = 0.0;
            double employment_weight_total = 0.0;
            if (playable_city_blueprint) {
                for (const auto& parcel : parcel_buildings.parcels()) {
                    const auto* city_parcel = find_city_parcel(parcel);
                    if (city_parcel == nullptr)
                        throw std::runtime_error("playable city parcel metadata missing");
                    const auto weight = std::max(0.01, city_parcel->initial_capacity_weight);
                    if (parcel.land_use == building::BuildingUse::Residential)
                        residential_weight_total += weight;
                    else
                        employment_weight_total += weight;
                }
            }
            std::uint64_t index = 0U;
            std::uint64_t residential_index = 0U;
            std::uint64_t job_index = 0U;
            std::uint64_t residential_capacity_assigned = 0U;
            std::uint64_t employment_capacity_assigned = 0U;
            double residential_weight_seen = 0.0;
            double employment_weight_seen = 0.0;
            std::vector<building::BuildingCreationRequest> fixture_buildings;
            fixture_buildings.reserve(parcel_buildings.parcels().size());
            for (const auto& parcel : parcel_buildings.parcels()) {
                building::BuildingEntity prototype{};
                prototype.land_use = playable_city_fixture ? parcel.land_use : building::BuildingUse::Residential;
                prototype.asset_id = 1U + static_cast<std::uint64_t>(prototype.land_use) * 10U;
                const auto* city_parcel = find_city_parcel(parcel);
                if (city_parcel != nullptr) {
                    prototype.floor_count = city_parcel->planned_floor_count;
                    prototype.development_level = prototype.floor_count >= 10U ?
                        building::DevelopmentDensity::High : prototype.floor_count >= 4U ?
                        building::DevelopmentDensity::Medium : building::DevelopmentDensity::Low;
                } else {
                    prototype.development_level = index % 5U == 0U ? building::DevelopmentDensity::High :
                        index % 3U == 0U ? building::DevelopmentDensity::Low :
                        building::DevelopmentDensity::Medium;
                    prototype.floor_count = prototype.development_level == building::DevelopmentDensity::High ? 12U :
                        prototype.development_level == building::DevelopmentDensity::Medium ? 5U : 2U;
                }
                prototype.floor_area = parcel.area * 0.72 * static_cast<double>(prototype.floor_count);
                prototype.use_shares = {};
                prototype.use_shares[static_cast<std::size_t>(prototype.land_use)] = 1.0;
                if (prototype.land_use == building::BuildingUse::Residential) {
                    std::uint64_t residential_capacity = capacity_each +
                        (residential_index < capacity_remainder ? 1U : 0U);
                    if (city_parcel != nullptr) {
                        residential_weight_seen += std::max(0.01, city_parcel->initial_capacity_weight);
                        const auto cumulative_target = static_cast<std::uint64_t>(std::llround(
                            static_cast<double>(benchmark_city_population) * residential_weight_seen /
                            std::max(0.01, residential_weight_total)));
                        residential_capacity = cumulative_target - residential_capacity_assigned;
                        residential_capacity_assigned = cumulative_target;
                    }
                    prototype.residential_capacity = static_cast<double>(residential_capacity);
                    prototype.residential_occupancy = benchmark_city_build_burst ? 0.0 :
                        prototype.residential_capacity;
                    ++residential_index;
                } else {
                    std::uint64_t allocated_jobs = jobs_each +
                        (job_index < jobs_remainder ? 1U : 0U);
                    if (city_parcel != nullptr) {
                        employment_weight_seen += std::max(0.01, city_parcel->initial_capacity_weight);
                        const auto cumulative_target = static_cast<std::uint64_t>(std::llround(
                            static_cast<double>(jobs_target) * employment_weight_seen /
                            std::max(0.01, employment_weight_total)));
                        allocated_jobs = cumulative_target - employment_capacity_assigned;
                        employment_capacity_assigned = cumulative_target;
                    }
                    const double job_capacity = static_cast<double>(allocated_jobs);
                    if (prototype.land_use == building::BuildingUse::Commercial)
                        prototype.commercial_capacity = prototype.commercial_occupancy = job_capacity;
                    else if (prototype.land_use == building::BuildingUse::Industrial)
                        prototype.industrial_capacity = prototype.industrial_occupancy = job_capacity;
                    else if (prototype.land_use == building::BuildingUse::Office)
                        prototype.office_capacity = prototype.office_occupancy = job_capacity;
                    prototype.employment_capacity = job_capacity;
                    prototype.employment_occupancy = job_capacity;
                    ++job_index;
                }
                prototype.lifecycle = benchmark_city_build_burst ?
                    building::BuildingLifecycleState::UnderConstruction :
                    building::BuildingLifecycleState::Active;
                prototype.construction_started_tick = 0U;
                prototype.construction_duration = benchmark_city_build_burst ? 1'000U : 0U;
                prototype.variation_seed = playable_city_blueprint ?
                    playable_city_blueprint->config.seed ^
                        ((index + 1U) * 0x9E3779B97F4A7C15ULL) :
                    0x50000U + index;
                fixture_buildings.push_back({{parcel.id, parcel.generation}, prototype});
                ++index;
            }
            const auto created_fixture_buildings = parcel_buildings.create_buildings(
                fixture_buildings);
            if (created_fixture_buildings.size() != fixture_buildings.size() ||
                std::any_of(created_fixture_buildings.begin(),
                    created_fixture_buildings.end(), [](const auto& reference) {
                        return reference.id == 0U;
                    }))
                throw std::runtime_error("population benchmark building fixture rejected");
            // Bind all directly created buildings to the ordinary authored
            // growable catalog, exactly as gameplay development does.
            parcel_buildings.set_growable_asset_catalog(&growable_building_catalog);
        } else {
            for (std::uint64_t warmup = 0; warmup < 8U; ++warmup)
                (void)parcel_buildings.tick(warmup, parcel_development_inputs, true);
        }
        if (playable_city_blueprint) {
            const auto parcel_fixture_ms = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - parcel_fixture_started).count();
            core::log_format(core::LogLevel::Info,
                "Playable city parcel runtime: {} parcels, {} buildings in {:.3f} ms",
                parcel_buildings.parcels().size(), parcel_buildings.buildings().size(),
                parcel_fixture_ms);
        }
        graphics::GeneralizedVisualProjectionConfig building_config{};
        building_config.lots.minimum_frontage = 20.0;
        building_config.lots.intersection_exclusion_radius = 0.5;
        graphics::GeneralizedLandUseVisualProjection building_projection(utility_world, visual_land_use, building_config,
            graphics::BuildingAssetCatalog::make_procedural_generalized(), &visual_development);
        building_projection.set_road_source(&road_source);
        building_projection.set_terrain(&terrain_heightfield);
        // Rendering below consumes parcel_visual_pages; the generalized
        // projection is retained only as the fallback asset catalog. Running
        // its legacy city-wide lot generator here would create a second,
        // invisible building city beside the authoritative parcel system.
        auto parcel_visual_pages = graphics::project_parcel_buildings(parcel_buildings, building_projection.assets(), 0U, nullptr, &terrain_heightfield);
        graphics::RoadRenderMesh authored_building_mesh;
        graphics::GrowableBuildingMeshMetrics authored_building_metrics;
        app::PopulationCityLandscapeMetrics population_city_landscape_metrics{};
        graphics::ParcelLifeDressingMetrics parcel_life_dressing_metrics{};
        const auto append_playable_city_dressing = [&](graphics::RoadRenderMesh& mesh) {
            population_city_landscape_metrics = {};
            parcel_life_dressing_metrics = {};
            if (!playable_city_blueprint) return true;
            const bool megacity_scale = playable_city_blueprint->config.target_population >=
                5'000'000U;
            const bool metropolitan_scale = playable_city_blueprint->config.target_population >=
                750'000U;
            const std::size_t maximum_authored_vertices = megacity_scale ?
                6'500'000U : metropolitan_scale ?
                2'600'000U : 1'200'000U;
            const std::size_t maximum_authored_indices = megacity_scale ?
                19'500'000U : metropolitan_scale ?
                7'800'000U : 3'600'000U;
            auto landscape = app::build_population_city_landscape_mesh(
                *playable_city_blueprint, &terrain_heightfield, false,
                megacity_scale ? 1'350'000U : metropolitan_scale ? 650'000U : 250'000U,
                megacity_scale ? 2'700'000U : metropolitan_scale ? 1'300'000U : 500'000U);
            population_city_landscape_metrics = landscape.metrics;
            if (landscape.metrics.truncated ||
                landscape.mesh.vertices.size() >
                    maximum_authored_vertices - std::min(maximum_authored_vertices, mesh.vertices.size()) ||
                landscape.mesh.indices.size() >
                    maximum_authored_indices - std::min(maximum_authored_indices, mesh.indices.size()) ||
                !append_rail_preview_mesh(mesh, landscape.mesh)) {
                core::log(core::LogLevel::Warning,
                    "Playable city landscape exceeded authored mesh limits");
                return false;
            }
            for (const auto& building : parcel_buildings.buildings()) {
                const auto* parcel = parcel_buildings.find(building.parcel);
                if (parcel == nullptr) continue;
                const auto remaining_vertices = maximum_authored_vertices -
                    std::min(maximum_authored_vertices, mesh.vertices.size());
                const auto remaining_indices = maximum_authored_indices -
                    std::min(maximum_authored_indices, mesh.indices.size());
                if (remaining_vertices == 0U || remaining_indices == 0U) {
                    ++parcel_life_dressing_metrics.budget_rejected;
                    break;
                }
                const graphics::ParcelLifeDressingBudget budget{
                    std::min<std::size_t>(768U, remaining_vertices),
                    std::min<std::size_t>(2'048U, remaining_indices), 16U};
                const auto ground_y = static_cast<float>(terrain_heightfield.sample_render_height(
                    parcel->footprint.center_x, parcel->footprint.center_z));
                const auto added = graphics::append_parcel_life_dressing(mesh, *parcel,
                    building, building.variation_seed, budget, ground_y);
                parcel_life_dressing_metrics.props += added.props;
                parcel_life_dressing_metrics.vertices += added.vertices;
                parcel_life_dressing_metrics.indices += added.indices;
                parcel_life_dressing_metrics.budget_rejected += added.budget_rejected;
                for (std::size_t family = 0U;
                    family < graphics::ParcelLifePropFamilyCount; ++family) {
                    parcel_life_dressing_metrics.family_counts[family] +=
                        added.family_counts[family];
                }
            }
            return mesh.vertices.size() <= maximum_authored_vertices &&
                mesh.indices.size() <= maximum_authored_indices;
        };
        {
            const auto authored_mesh_started = std::chrono::steady_clock::now();
            std::string authored_error;
            if (!graphics::build_growable_building_mesh(parcel_buildings,
                    growable_building_catalog, runtime_paths.asset_root,
                    &terrain_heightfield, 0U, authored_building_mesh,
                    &authored_building_metrics, &authored_error)) {
                core::log_format(core::LogLevel::Warning,
                    "Authored growable mesh initialization skipped: {}", authored_error);
            }
            const auto authored_mesh_ms = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - authored_mesh_started).count();
            if (playable_city_blueprint)
                core::log_format(core::LogLevel::Info,
                    "Playable city authored mesh: {} buildings, {} vertices in {:.3f} ms",
                    authored_building_metrics.authored_buildings,
                    authored_building_mesh.vertices.size(), authored_mesh_ms);
        }
        const auto city_dressing_started = std::chrono::steady_clock::now();
        (void)append_playable_city_dressing(authored_building_mesh);
        if (playable_city_blueprint) {
            const auto city_dressing_ms = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - city_dressing_started).count();
            core::log_format(core::LogLevel::Info,
                "Playable city landscape/life dressing: {} vertices, {} props in {:.3f} ms",
                population_city_landscape_metrics.vertex_count +
                    parcel_life_dressing_metrics.vertices,
                parcel_life_dressing_metrics.props, city_dressing_ms);
        }
        std::optional<std::array<double, 2U>> visual_building_location;
        const auto append_visual_scene_building = [&] {
            if (visual_scene == L"terrain-showcase") {
                parcel_visual_pages.clear();
                return;
            }
            if (visual_scene != L"building-slope" ||
                building_projection.assets().archetypes().empty()) return;
            const auto* selected_asset = building_projection.assets().find(3U);
            const auto& asset = selected_asset != nullptr ? *selected_asset :
                building_projection.assets().archetypes().front();
            constexpr float scale = 0.35F;
            graphics::BuildingGroundingSample best{};
            double best_x = visual_building_location ? (*visual_building_location)[0] : benchmark_focus_x;
            double best_z = visual_building_location ? (*visual_building_location)[1] : benchmark_focus_z;
            if (!visual_building_location) {
                for (double dz = -1024.0; dz <= 1024.0; dz += 16.0) {
                    for (double dx = -1024.0; dx <= 1024.0; dx += 16.0) {
                        const auto candidate = graphics::sample_building_grounding(&terrain_heightfield,
                            benchmark_focus_x + dx, benchmark_focus_z + dz, 0.35,
                            static_cast<double>(asset.footprint_width) * scale,
                            static_cast<double>(asset.footprint_depth) * scale);
                        if (!candidate.valid || candidate.footprint_slope > 0.28) continue;
                        if (!best.valid || candidate.footprint_slope > best.footprint_slope) {
                            best = candidate;
                            best_x = benchmark_focus_x + dx;
                            best_z = benchmark_focus_z + dz;
                        }
                    }
                }
                if (!best.valid) return;
                visual_building_location = std::array<double, 2U>{best_x, best_z};
            } else {
                best = graphics::sample_building_grounding(&terrain_heightfield,
                    best_x, best_z, 0.35,
                    static_cast<double>(asset.footprint_width) * scale,
                    static_cast<double>(asset.footprint_depth) * scale);
                if (!best.valid) return;
            }
            benchmark_focus_x = best_x;
            benchmark_focus_z = best_z;
            graphics::BuildingInstance instance{};
            instance.stable_id = 0x56495355414C534CULL;
            instance.asset_id = asset.id;
            instance.flags = 1U;
            instance.position_x = static_cast<float>(best_x);
            instance.position_y = best.placement_height;
            instance.position_z = static_cast<float>(best_z);
            instance.rotation = 0.35F;
            instance.scale = scale;
            instance.foundation_depth = best.foundation_depth;
            graphics::BuildingVisualPage page{};
            page.resident = true;
            page.minimum_x = best_x - 24.0;
            page.minimum_z = best_z - 24.0;
            page.maximum_x = best_x + 24.0;
            page.maximum_z = best_z + 24.0;
            page.instances.push_back(instance);
            parcel_visual_pages.clear();
            parcel_visual_pages.push_back(std::move(page));
        };
        append_visual_scene_building();
        graphics::GrowableBuildingGalleryLayout building_gallery_layout{};
        if (building_visual_capture) {
            std::string gallery_error;
            if (!graphics::build_growable_building_gallery_mesh(
                    growable_building_catalog, runtime_paths.asset_root,
                    authored_building_mesh, &building_gallery_layout, &gallery_error)) {
                throw std::runtime_error("could not build building visual gallery: " + gallery_error);
            }
            parcel_visual_pages.clear();
            authored_building_metrics = {};
            authored_building_metrics.authored_buildings = building_gallery_layout.building_count;
        }
        for (const auto& chunk : utility_world.chunks()) {
            const auto node = water::chunk_utility_node_id(chunk.coord());
            water_network.add_node({node, static_cast<double>(chunk.coord().x), static_cast<double>(chunk.coord().y)});
            sewage_network.add_node({node, static_cast<double>(chunk.coord().x), static_cast<double>(chunk.coord().y)});
            power_network.add_node({node, static_cast<double>(chunk.coord().x), static_cast<double>(chunk.coord().y)});
        }
        water::PopulationUtilityLoop utility_loop(utility_world, water_network, sewage_network,
            {.water_per_person = 1.0, .sewage_return_fraction = 0.8, .solve_period_ticks = 8});
        power::PopulationPowerLoop power_loop(utility_world, power_network);
        std::uint64_t utility_tick = 0U;
        struct UtilityPlacement { std::uint64_t id; double x; double z; };
        std::vector<UtilityPlacement> utility_placements;
        struct UtilityFacilityPlacement {
            std::uint64_t id = 0U;
            ui::UtilityFacilityKind kind = ui::UtilityFacilityKind::OilPowerPlant;
            double x = 0.0;
            double z = 0.0;
            double width = 0.0;
            double depth = 0.0;
            double rotation = 0.0;
        };
        std::vector<UtilityFacilityPlacement> utility_facility_placements;
        std::uint64_t next_utility_node_id = 1U;
        std::uint64_t next_utility_record_id = 1U;
        std::uint64_t next_utility_pipe_id = 1U;
        if (playable_city_fixture) {
            const double capacity = std::max(100'000.0,
                static_cast<double>(benchmark_city_population) * 2.0);
            const auto starter_utilities = utilities::install_starter_utilities(
                utility_world, water_network, sewage_network, power_network,
                next_utility_record_id, next_utility_pipe_id,
                {capacity, capacity, capacity, capacity});
            next_utility_record_id = starter_utilities.next_record_id;
            next_utility_pipe_id = starter_utilities.next_connection_id;
            if (!starter_utilities.installed)
                throw std::runtime_error("playable city fixture utilities failed to install");
        }
        std::uint64_t pending_utility_node = 0U;
        enum class UtilityMode : std::uint8_t { Road, Water, Sewage, Power };
        UtilityMode utility_mode = UtilityMode::Road;
        std::optional<ui::UtilityFacilityKind> utility_facility_mode;
        placement::PlacementResult utility_facility_preview{};
        double utility_facility_rotation = 0.0;
        double utility_facility_cost = 5000.0;
        bool utility_facility_position_snap_enabled = true;
        bool utility_facility_angle_snap_enabled = true;
        // A deliberately explicit, transient construction override. It is
        // reset for New Game and Load so a dangerous placement mode is never
        // inherited silently. Affordability and structural input sanity remain
        // mandatory while spatial/environmental constraints are disabled.
        bool construction_anarchy = false;
        bool zoning_mode = false;
        bool zoning_erase = false;
        bool zoning_view = false;
        land_use::ZoningPlacementTool zoning_tool;
        bool zoning_pointer_active = false;
        placement::PlacementResult civic_placement_preview{};
        double civic_preview_cost = 1000.0;
        double civic_placement_rotation = 0.0;
        std::vector<placement::PlacementObstacle> civic_obstacles;
        land_use::ZoningDesignationType zoning_type = land_use::ZoningDesignationType::Residential;
        std::int32_t zoning_density = 2;
        double zoning_frontage_depth = 10.0;
        std::vector<land_use::ZoningRect> complete_zoning_grid;
        std::uint64_t complete_zoning_grid_road_hash = 0U;
        double complete_zoning_grid_depth = 0.0;
        std::int64_t zoning_hover_cell_x = std::numeric_limits<std::int64_t>::min();
        std::int64_t zoning_hover_cell_z = std::numeric_limits<std::int64_t>::min();
        bool land_value_view = false;
        land_use::LandValueUse land_value_use = land_use::LandValueUse::Residential;
        bool civic_view = false;
        bool civic_placement_mode = false;
        civic::CivicServiceType civic_service = civic::CivicServiceType::Fire;
        bool outcome_view = false;
        bool outcome_health_view = false;
        bool housing_view = false;
        std::uint8_t housing_view_mode = 0;
        bool property_view = false;
        std::uint8_t property_view_mode = 0;
        bool development_view = false;
        std::uint8_t development_view_mode = 0;
        bool migration_view = false;
        std::uint8_t migration_view_mode = 0;
        bool transport_view = false;
        std::uint8_t transport_view_mode = 0;
        bool goods_view = false;
        std::uint8_t goods_view_mode = 0;
        ui::PlayerUiState player_ui;
        // The product pause overlay lives in WebView. Keep its visibility
        // separate from UiScreen so the native city renderer remains active;
        // UiScreen::PauseMenu is retained only as the WebView2 fallback.
        bool web_pause_menu_open = false;
        ui::SimulationSpeed web_pause_resume_speed = ui::SimulationSpeed::One;
        bool web_settings_return_to_pause = false;
        shipping::SaveManager save_manager(runtime_paths);
        save_manager.set_autosave_interval(std::chrono::seconds{shipping_settings.autosave_interval_seconds});
        player_ui.saved_game_available = save_manager.continue_save_id().has_value();
        game::GameRules game_rules{};
        game_rules.mode = demo_build ? game::GameMode::Demo : game::GameMode::Standard;
        game_rules.maximum_elapsed_ticks = demo_build ? 2'400U : 0U;
        // The demo must be playable through its timed ending even when the
        // intentionally minimal starter city enters fiscal distress. Keep
        // critical auto-pause for the full game, but let the demo timer win.
        game_rules.auto_pause_critical = !demo_build && benchmark_city_population == 0U;
        game_rules.difficulty = game::Difficulty::Normal;
        game_rules.seed = terrain_config.seed;
        game_rules.city_id = playable_city_fixture ?
            std::format("fixture-{}-{:016x}", benchmark_city_population,
                game_rules.seed) : new_game_city_id();
        game_rules.city_name = playable_city_fixture ?
            (benchmark_city_population >= 1'000'000U ?
                "Metroplex 1M Metropolis" :
                benchmark_city_population >= 150'000U ?
                    "Metroplex 200K Regional City" :
                    "Metroplex 50K Sandbox") : "Metroplex";
        game_rules.region_name = "Metroplex Region";
        game::StartConfiguration game_start{};
        game_start.starting_cash_override = playable_city_fixture ?
            benchmark_city_population >= 150'000U ? 12'000'000.0 :
                5'000'000.0 : 500'000.0;
        game::GameSession game_session(game_rules, game_start);
        game::TutorialStepId observed_tutorial_step = game_session.tutorial().current;
        auto tutorial_step_started_at = std::chrono::steady_clock::now();
        bool game_active = benchmark_city_population > 0U || building_visual_capture ||
            japan_night_showcase;
        player_ui.screen = game_active ? ui::UiScreen::City : ui::UiScreen::MainMenu;
        if (game_active) {
            game_session.start_new_game();
            player_ui.speed = playable_city_capture ? ui::SimulationSpeed::Paused :
                benchmark_city_build_burst ? ui::SimulationSpeed::Four : ui::SimulationSpeed::One;
        }
        audio::AudioRuntime audio_runtime;
        std::string audio_error;
        if (!audio::register_default_builtin_audio_assets(audio_runtime, &audio_error))
            core::log_format(core::LogLevel::Warning, "Audio asset registration incomplete: {}", audio_error);
        audio::AudioRuntimeBackend audio_backend(audio_runtime);
        audio::AudioSystem audio_system(audio_backend);
        audio_system.set_settings({shipping_settings.master_volume, shipping_settings.ui_volume, shipping_settings.effects_volume,
            shipping_settings.ambient_volume, shipping_settings.music_volume, shipping_settings.muted});
        audio::AudioPresentationBridge audio_bridge(audio_system);
        audio::AudioDirector audio_director(audio_system);
        audio_system.emit(audio::make_audio_event(audio::AudioEventType::MenuEnter, 0U));
        ui::PlayerCommandQueue player_commands;
        ui::NotificationFeed notification_feed;
        ui::NotificationCenter advisor_notifications;
        ui::AdvisorSystem advisor_system;
        ui::NewsFeed city_news;
        ui::HistoryStore city_history(2'400U, 1U);
        graphics::SolarClock solar_clock{};
        std::uint64_t last_advisor_tick = std::numeric_limits<std::uint64_t>::max();
        std::uint64_t last_game_event_sequence = 0U;
        double cached_max_road_vc = 0.0;
        rail::RailServiceId managed_rail_service = 0U;
        std::size_t managed_municipality = 0U;
        const auto log_utility_service = [&] {
            (void)utility_loop.update(utility_tick, true);
            (void)power_loop.update(utility_tick, true);
            if (utility_mode == UtilityMode::Water) {
                const auto& metrics = water_network.metrics();
                core::log_format(core::LogLevel::Info, "Water utility: population {}, chunks {}, demand {:.1f}, supply {:.1f}, delivered {:.1f}, unmet {:.1f}, served population {}, solve {:.3f} ms",
                    utility_world.total_population(), utility_loop.services().size(), metrics.total_demand, metrics.available_supply,
                    metrics.delivered, metrics.unmet_demand, metrics.served_population, metrics.solve_ms);
            } else if (utility_mode == UtilityMode::Sewage) {
                const auto& metrics = sewage_network.metrics();
                core::log_format(core::LogLevel::Info, "Sewage utility: generated {:.1f}, collected {:.1f}, treated {:.1f}, unhandled {:.1f}, chunks {}, solve {:.3f} ms",
                    metrics.generated, metrics.collected, metrics.treated, metrics.unhandled, utility_loop.services().size(), metrics.solve_ms);
            } else if (utility_mode == UtilityMode::Power) {
                const auto& metrics = power_network.metrics();
                core::log_format(core::LogLevel::Info, "Power utility: population {}, chunks {}, demand {:.1f}, generation {:.1f}, delivered {:.1f}, unserved {:.1f}, islands {}, served population {}, solve {:.3f} ms",
                    utility_world.total_population(), power_loop.services().size(), metrics.total_demand, metrics.available_generation,
                    metrics.delivered, metrics.unserved, metrics.islands.size(), metrics.served_population, metrics.solve_ms);
            }
        };
        road_cache.mark_all_dirty(road_source);
        road_cache.set_corridor_bindings(corridor_runtime.bindings());
        transport::RoadPlacementTool road_tool;
        double road_height_offset = 0.0;
        std::optional<double> road_start_height_offset;
        std::optional<double> road_start_surface_elevation;
        bool road_start_on_elevated_surface = false;
        corridor::RoadBuilderEditor road_builder_editor;
        std::optional<corridor::CorridorAssetReference> active_custom_road;
        assets::PublishedAssetCatalog published_asset_catalog;
        struct AssetBuilderState {
            bool open = false;
            assets::AssetDocument draft{};
            std::optional<assets::AssetRevision> selected;
            std::string status = "Idle";
            std::string error;
            double position_x = 0.0;
            double position_z = 0.0;
            graphics::RoadRenderMesh preview_mesh;
            graphics::RoadRenderMesh placed_mesh;
            std::vector<assets::AssetDocument> projects;
            std::size_t selected_object = 0;
        } asset_builder;
        app::RailVerticalSliceRuntime rail_vertical_slice;
        const auto rail_preset_root = runtime_paths.user_data_root / "assets" / "rail_presets";
        const auto station_preset_artifact = rail_preset_root / "surface_side_platform.mstation";
        const auto train_preset_artifact = rail_preset_root / "orange_line_commuter.mtrain";
        {
            std::string catalog_error;
            if (!published_asset_catalog.load_directory(runtime_paths.user_data_root / "assets", &catalog_error) &&
                !catalog_error.empty()) {
                core::log_format(core::LogLevel::Warning, "Published asset catalog load skipped: {}", catalog_error);
            }
            growable_building_catalog.append(published_asset_catalog);
            parcel_buildings.set_growable_asset_catalog(&growable_building_catalog);
        }
        {
            const auto load_projects = [&](const std::filesystem::path& project_root) {
                std::error_code ec;
                if (std::filesystem::exists(project_root, ec) && !ec) {
                    std::vector<std::filesystem::path> files;
                    for (std::filesystem::recursive_directory_iterator iterator(project_root, ec);
                        !ec && iterator != std::filesystem::recursive_directory_iterator(); iterator.increment(ec)) {
                        const auto extension = iterator->path().extension();
                        if (iterator->is_regular_file() &&
                            (extension == L".massetproj" || extension == L".masset"))
                            files.push_back(iterator->path());
                    }
                    std::sort(files.begin(), files.end());
                    for (const auto& file : files) {
                        assets::AssetDocument project;
                        std::string project_error;
                        if (assets::load_document(file, project, &project_error)) {
                            const auto existing = std::find_if(asset_builder.projects.begin(),
                                asset_builder.projects.end(), [&](const auto& candidate) {
                                    return candidate.id == project.id;
                                });
                            if (existing == asset_builder.projects.end())
                                asset_builder.projects.push_back(std::move(project));
                            else
                                *existing = std::move(project);
                        } else
                            core::log_format(core::LogLevel::Warning,
                                "Asset project load skipped: {} ({})", file.string(), project_error);
                    }
                }
            };
            // Shipped projects are editable starting points. A user draft with
            // the same UUID is loaded second and therefore overrides it.
            load_projects(runtime_paths.asset_root / "projects");
            load_projects(runtime_paths.user_data_root / "assets" / "drafts");
        }
        if (render_benchmark_rail_fixture) {
            // Keep the test asset and its generated train artifact underneath
            // the requested benchmark output. This prevents a fixed renderer
            // run from reading or modifying the user's published asset data.
            const auto fixture_root = benchmark_output_dir / "rail_runtime_fixture" /
                std::to_string(GetCurrentProcessId());
            assets::PublishedAssetCatalog fixture_catalog;
            std::string fixture_error;
            if (!fixture_catalog.load_directory(fixture_root, &fixture_error)) {
                throw std::runtime_error("fixed renderer rail asset catalog invalid: " + fixture_error);
            }
            assets::AssetRevision fixture_asset_revision{};
            if (!fixture_catalog.publish(render_benchmark_rail_fixture->vehicle_asset,
                    fixture_root, fixture_asset_revision, &fixture_error)) {
                throw std::runtime_error("fixed renderer rail asset publish failed: " + fixture_error);
            }
            if (!rail_vertical_slice.generate_train(fixture_asset_revision,
                    render_benchmark_rail_fixture->service_id, rail_network, fixture_catalog,
                    fixture_root / "active_commuter.mtrain", &fixture_error) ||
                !rail_vertical_slice.train_loaded() || !rail_vertical_slice.train_visible() ||
                rail_vertical_slice.train_poses().empty()) {
                throw std::runtime_error("fixed renderer active rail train setup failed: " +
                    (fixture_error.empty() ? std::string(rail_vertical_slice.status()) : fixture_error));
            }
        }
        transport::RoadPlacementPreview road_preview_state{};
        std::vector<transport::RoadPlacementPreview> road_grid_preview_states;
        std::vector<transport::RoadPlacementRequest> road_grid_preview_requests;
        double road_preview_cost = 0.0;
        bool road_preview_funds_ok = true;
        std::string road_feedback_storage;
        struct InfrastructureHistoryState {
            transport::RoadNetworkSourcePersistentState roads;
            corridor::CorridorSaveState corridors;
            terrain::TerrainPersistentState terrain;
        };
        struct InfrastructureHistoryRecord {
            InfrastructureHistoryState before;
            InfrastructureHistoryState after;
        };
        std::vector<InfrastructureHistoryRecord> infrastructure_undo;
        std::vector<InfrastructureHistoryRecord> infrastructure_redo;
        std::optional<transport::RoadWorldPosition> rail_pending_start;
        std::optional<rail::RailSnapTarget> rail_pending_start_snap;
        std::optional<transport::RoadWorldPosition> rail_pending_control;
        bool rail_snap_enabled = true;
        // False is the Cities-style default: start/end are two clicks and a
        // compatible endpoint is eased automatically. True is the explicit
        // three-click Bézier mode requested by the Curve assist.
        bool rail_curve_mode = false;
        transport::RoadWorldPosition uploaded_rail_preview_cursor{};
        bool uploaded_rail_preview_active = false;
        graphics::RoadCamera camera = road_benchmark_count > 0U ?
            graphics::RoadCamera{static_cast<double>(road_benchmark_count) * 0.5, 0.0,
                std::max(16.0, static_cast<double>(road_benchmark_count) * 0.60)} : graphics::RoadCamera{5.5, 4.0, 16.0};
        if (benchmark_city_population > 0U) {
            const auto city_extent = playable_city_blueprint ?
                static_cast<double>(playable_city_blueprint->config.blocks_x) *
                    playable_city_blueprint->config.block_spacing :
                static_cast<double>(population_benchmark_city_side) *
                    population_benchmark_block_spacing;
            const auto aspect = window.height() == 0U ? 1.0 :
                static_cast<double>(window.width()) / static_cast<double>(window.height());
            camera.center_x = city_extent * 0.5;
            camera.center_y = city_extent * 0.5;
            camera.world_height = graphics::world_height_for_visible_width(city_extent * 1.18, aspect);
            camera.yaw = 0.36;
            if (playable_city_capture) {
                // Crop well inside the fixture boundary so the overview reads
                // as a continuing city rather than exposing the rectangular
                // test board and its empty green surround.
                camera.center_x = city_extent * 0.50;
                camera.center_y = city_extent * 0.50;
                camera.world_height = graphics::world_height_for_visible_width(
                    city_extent * 0.68, aspect);
                camera.yaw = 0.54;
                camera.pitch = 0.64;
                camera.target_height = 7.0;
                if (playable_city_capture_view == L"station") {
                    // Treat this as the railway product shot: frame the
                    // concourse, platforms and a full commuter formation tightly enough
                    // that the station is the subject rather than one more
                    // roof in a broad district survey.
                    camera.center_x = city_extent * 0.465;
                    camera.center_y = city_extent * 0.518;
                    camera.world_height = graphics::world_height_for_visible_width(
                        city_extent * 0.17, aspect);
                    camera.yaw = -0.08;
                    camera.pitch = 0.86;
                    camera.target_height = 4.5;
                } else if (playable_city_capture_view == L"residential") {
                    camera.center_x = city_extent * 0.27;
                    camera.center_y = city_extent * 0.58;
                    camera.world_height = graphics::world_height_for_visible_width(
                        city_extent * 0.34, aspect);
                    camera.yaw = 0.46;
                    camera.pitch = 0.72;
                    camera.target_height = 3.5;
                } else if (playable_city_capture_view == L"industrial") {
                    camera.center_x = city_extent * 0.80;
                    camera.center_y = city_extent * 0.72;
                    camera.world_height = graphics::world_height_for_visible_width(
                        city_extent * 0.28, aspect);
                    camera.yaw = 0.44;
                    camera.pitch = 0.78;
                    camera.target_height = 4.5;
                } else if (playable_city_capture_view == L"rail") {
                    camera.center_x = city_extent * 0.50;
                    camera.center_y = city_extent * 0.51;
                    camera.world_height = graphics::world_height_for_visible_width(
                        city_extent * 0.58, aspect);
                    camera.yaw = 0.24;
                    camera.pitch = 0.60;
                    camera.target_height = 5.0;
                } else if (playable_city_capture_view == L"edge") {
                    // Keep one deterministic boundary view for checking the
                    // playable transition between authored urban blocks and
                    // the surrounding terrain. This is a QA view, not part of
                    // the cropped store suite.
                    camera.center_x = city_extent * 0.075;
                    camera.center_y = city_extent * 0.075;
                    camera.world_height = graphics::world_height_for_visible_width(
                        city_extent * 0.26, aspect);
                    camera.yaw = 0.34;
                    camera.pitch = 0.72;
                    camera.target_height = 2.5;
                } else if (playable_city_capture_view == L"edge_south" ||
                           playable_city_capture_view == L"edge_north" ||
                           playable_city_capture_view == L"edge_west" ||
                           playable_city_capture_view == L"edge_east") {
                    // Four deterministic side-on QA views expose the complete
                    // urban/peri-urban boundary. These deliberately include
                    // terrain outside the city and are not store-page crops.
                    camera.center_x = city_extent * 0.50;
                    camera.center_y = city_extent * 0.50;
                    if (playable_city_capture_view == L"edge_south") {
                        camera.center_y = city_extent * 0.015;
                        camera.yaw = 0.26;
                    } else if (playable_city_capture_view == L"edge_north") {
                        camera.center_y = city_extent * 0.985;
                        camera.yaw = 0.62;
                    } else if (playable_city_capture_view == L"edge_west") {
                        camera.center_x = city_extent * 0.015;
                        camera.center_y = city_extent * 0.30;
                        camera.yaw = 0.46;
                    } else {
                        camera.center_x = city_extent * 0.985;
                        camera.center_y = city_extent * 0.70;
                        camera.yaw = 0.18;
                    }
                    camera.world_height = graphics::world_height_for_visible_width(
                        city_extent * 0.34, aspect);
                    camera.pitch = 0.72;
                    camera.target_height = 2.5;
                } else if (playable_city_capture_view == L"hero") {
                    const bool megacity_hero = playable_city_blueprint &&
                        playable_city_blueprint->config.target_population >= 5'000'000U;
                    const bool metropolitan_hero = playable_city_blueprint &&
                        playable_city_blueprint->config.target_population >= 750'000U;
                    const bool regional_hero = playable_city_blueprint &&
                        playable_city_blueprint->config.target_population >= 150'000U &&
                        !metropolitan_hero;
                    if (megacity_hero) {
                        // The 10M lead is a skyline view, not a survey map.
                        // A lower pitch preserves building height; the broad
                        // crop keeps Central, the railway and two secondary
                        // centres in one frame while streets continue at every
                        // edge.
                        camera.center_x = city_extent * 0.490;
                        camera.center_y = city_extent * 0.490;
                        camera.world_height = graphics::world_height_for_visible_width(
                            city_extent * 0.24, aspect);
                        camera.yaw = 0.52;
                        camera.pitch = 1.05;
                        camera.target_height = 20.0;
                        camera.allow_horizon = true;
                    } else if (metropolitan_hero) {
                        // Steam lead image: put the central station and active
                        // railway in the near third, then look along the urban
                        // grain toward the eastern rail-led centre. The crop is
                        // still well inside the 1M fixture, so streets and
                        // buildings continue through every edge instead of
                        // exposing a rectangular test board.
                        camera.center_x = city_extent * 0.545;
                        camera.center_y = city_extent * 0.535;
                        camera.world_height = graphics::world_height_for_visible_width(
                            city_extent * 0.30, aspect);
                        camera.yaw = 0.55;
                        camera.pitch = 0.84;
                        camera.target_height = 11.0;
                    } else if (regional_hero) {
                        // The 200K store image must sell a larger city, not
                        // repeat the 50K station close-up. Frame Central in the
                        // near third while retaining the western and eastern
                        // rail-led centres as a continuous regional skyline.
                        camera.center_x = city_extent * 0.515;
                        camera.center_y = city_extent * 0.515;
                        camera.world_height = graphics::world_height_for_visible_width(
                            city_extent * 0.44, aspect);
                        camera.yaw = 0.53;
                        camera.pitch = 0.76;
                        camera.target_height = 8.0;
                    } else {
                        // The established 50K lead crop remains a close station
                        // image; it does not have the physical second skyline
                        // required by the metropolitan composition.
                        camera.center_x = city_extent * 0.495;
                        camera.center_y = city_extent * 0.515;
                        camera.world_height = graphics::world_height_for_visible_width(
                            city_extent * 0.185, aspect);
                        camera.yaw = 0.55;
                        camera.pitch = 0.79;
                        camera.target_height = 6.0;
                    }
                } else if (playable_city_capture_view == L"night") {
                    // At night the lit station approaches and surrounding
                    // blocks are the subject; the former wide overview left
                    // the railway as an unreadable black stripe.
                    camera.center_x = city_extent * 0.50;
                    camera.center_y = city_extent * 0.515;
                    camera.world_height = graphics::world_height_for_visible_width(
                        city_extent * 0.31, aspect);
                    camera.yaw = 0.38;
                    camera.pitch = 0.78;
                    camera.target_height = 5.0;
                }
            }
        }
        const bool metropolitan_store_hero = playable_city_capture &&
            playable_city_blueprint &&
            playable_city_blueprint->config.target_population >= 750'000U &&
            playable_city_capture_view == L"hero";
        const bool regional_store_hero = playable_city_capture &&
            playable_city_blueprint &&
            playable_city_blueprint->config.target_population >= 150'000U &&
            playable_city_blueprint->config.target_population < 750'000U &&
            playable_city_capture_view == L"hero";
        if (metropolitan_store_hero || regional_store_hero) {
            // The lead image is read at thumbnail scale, where physically
            // distinct concrete, planting and facade families otherwise
            // collapse into one grey mass. Keep the correction capture-local:
            // gameplay, all other store views and the established 50K suite
            // retain the neutral renderer grade.
            renderer.set_presentation_exposure(
                playable_city_blueprint->config.target_population >= 5'000'000U ?
                    1.06F : metropolitan_store_hero ? 1.045F : 1.025F);
        }
        if (render_benchmark) {
            camera.center_x = benchmark_focus_x;
            camera.center_y = benchmark_focus_z;
            camera.yaw = benchmark_yaw;
        }
        const auto frame_building_visual_gallery = [&](const auto& layout, bool detail_page) {
            camera.center_x = layout.center_x;
            camera.center_y = layout.center_z;
            // The overview leaves a broad border around all thirty buildings.
            // Detail pages are intentionally closer but still account for the
            // projected height of a tower at the fixed 45-degree pitch.
            camera.world_height = detail_page ?
                std::max({layout.width / 1.10, layout.depth * 1.18,
                    layout.maximum_height * 1.65, 42.0}) :
                std::max({layout.width / 1.25, layout.depth * 1.55,
                    layout.maximum_height * 3.10, 132.0});
            camera.yaw = std::numbers::pi / 4.0;
            camera.pitch = std::numbers::pi / 4.0;
            camera.target_height = layout.maximum_height * (detail_page ? 0.34 : 0.28);
            camera.distance = std::max(8.0, camera.world_height * 1.8);
        };
        if (building_visual_capture)
            frame_building_visual_gallery(building_gallery_layout, false);
        if (japan_night_showcase) {
            const auto aspect = window.height() == 0U ? 1.0 :
                static_cast<double>(window.width()) / static_cast<double>(window.height());
            camera = graphics::japan_night_showcase_camera(japan_terrain, aspect);
        }
        camera.pitch = road_benchmark_count > 0U ? 0.45 :
            benchmark_city_population > 0U ?
                (playable_city_capture ? camera.pitch : 0.64) :
            (building_visual_capture || japan_night_showcase) ? camera.pitch :
            visual_scene == L"terrain-showcase" ? 0.44 : 0.72;
        camera.distance = std::max(8.0, camera.world_height * 1.8);
        bool train_cab_view = false;
        graphics::RoadCamera train_cab_return_camera = camera;
        std::optional<rail::RailVehiclePose> train_cab_previous_pose;
        std::optional<rail::RailVehiclePose> train_cab_current_pose;
        double train_cab_speed_kmh = 0.0;
        const auto train_visual_length = [&]() {
            const auto& cars = rail_vertical_slice.train_document().cars;
            const double car_length = std::accumulate(cars.begin(), cars.end(), 0.0,
                [](double total, const rail::TrainCar& car) { return total + car.length; });
            return car_length + (cars.empty() ? 0.0 :
                static_cast<double>(cars.size() - 1U) * 0.42);
        };
        const auto select_cab_pose = [&]() -> std::optional<rail::RailVehiclePose> {
            const auto poses = rail_vertical_slice.train_poses();
            if (poses.empty()) return {};
            const auto selected = std::find_if(poses.begin(), poses.end(),
                [&](const rail::RailVehiclePose& pose) {
                    return pose.valid && (managed_rail_service == 0U ||
                        pose.service_id == managed_rail_service);
                });
            if (selected != poses.end()) return *selected;
            const auto any = std::find_if(poses.begin(), poses.end(),
                [](const rail::RailVehiclePose& pose) { return pose.valid; });
            return any == poses.end() ? std::optional<rail::RailVehiclePose>{} :
                std::optional<rail::RailVehiclePose>{*any};
        };
        active_road_lod = graphics::corridor_render_lod_for_camera(camera.world_height);
        (void)road_cache.set_detail_level(active_road_lod);
        struct RoadLodCorridorSnapshot {
            transport::RoadSegmentId segment_id = 0U;
            corridor::RuntimeCorridorType runtime{};
            bool use_runtime_simulation = true;
        };
        const auto road_lod_content_signature = [&] {
            std::uint64_t hash = road_source.state_hash();
            hash ^= metro_edit_generation + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
            hash ^= terrain_heightfield.config().seed;
            hash ^= static_cast<std::uint64_t>(terrain_heightfield.config().fixture) << 56U;
            for (const auto& binding : corridor_runtime.bindings()) {
                const auto runtime_hash = binding.runtime == nullptr ? 0U : binding.runtime->content_hash;
                hash ^= binding.segment_id + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
                hash ^= runtime_hash + (binding.use_runtime_simulation ? 0xA0761D6478BD642FULL : 0U);
            }
            return hash;
        };
        const bool megacity_road_lod_profile = playable_city_blueprint &&
            playable_city_blueprint->config.target_population >= 5'000'000U;
        const auto cancel_road_lod_prewarm = [&] {
            ++road_lod_generation;
            ++metro_overview_generation;
            for (auto& ready : ready_road_lods) ready.reset();
            ready_road_lod_gpu.fill(false);
            road_lod_retry_after_frame.fill(0U);
            road_lod_capacity_rejections.fill(0U);
            road_lod_suppressed_signatures.fill(0U);
            renderer.cancel_staged_road_lods();
            for (auto& ready : ready_metro_overviews) ready.reset();
            ready_metro_overview_hashes.fill(0U);
            ready_metro_overview_gpu.fill(false);
            staged_metro_overview_owner.reset();
            staged_metro_overview_request_hash = 0U;
            staged_metro_overview_content_hash = 0U;
            metro_overview_retry_after_frame.fill(0U);
            metro_overview_capacity_rejections.fill(0U);
            metro_overview_suppressed_hashes.fill(0U);
            {
                std::scoped_lock lock(road_lod_prewarm_mutex);
                pending_metro_overview_request.reset();
                completed_metro_overviews.clear();
            }
            renderer.cancel_staged_metro_overview();
        };
        const auto schedule_road_lod_prewarm = [&](graphics::CorridorRenderLod lod) {
            const auto lod_index = road_lod_index(lod);
            if (lod == active_road_lod || road_lod_in_flight.has_value() ||
                ready_road_lods[lod_index] != nullptr ||
                road_lod_suppressed_signatures[lod_index] == road_lod_signature) return;
            auto source_snapshot = road_source;
            auto terrain_state = terrain_heightfield.capture_persistent_state();
            std::vector<RoadLodCorridorSnapshot> corridor_snapshot;
            corridor_snapshot.reserve(corridor_runtime.bindings().size());
            for (const auto& binding : corridor_runtime.bindings()) {
                if (binding.runtime == nullptr) continue;
                corridor_snapshot.push_back({binding.segment_id, *binding.runtime,
                    binding.use_runtime_simulation});
            }
            const auto generation = road_lod_generation;
            const auto page_size = road_cache.page_size();
            road_lod_in_flight = lod;
            road_lod_in_flight_generation = generation;
            road_lod_prewarm_jobs.submit([
                generation, lod, page_size, source_snapshot = std::move(source_snapshot),
                terrain_state = std::move(terrain_state), corridor_snapshot = std::move(corridor_snapshot),
                &road_lod_prewarm_mutex, &completed_road_lods]() mutable {
                CompletedRoadLod completed{};
                completed.generation = generation;
                completed.lod = lod;
                try {
                    terrain::TerrainHeightfield terrain_snapshot(terrain_state.config);
                    std::string terrain_error;
                    if (!terrain_snapshot.restore_persistent_state(terrain_state, &terrain_error))
                        throw std::runtime_error("road LOD terrain snapshot invalid: " + terrain_error);
                    std::vector<transport::RoadSegmentCorridorBinding> bindings;
                    bindings.reserve(corridor_snapshot.size());
                    for (const auto& binding : corridor_snapshot) {
                        bindings.push_back({binding.segment_id, &binding.runtime,
                            binding.use_runtime_simulation});
                    }
                    auto cache = std::make_unique<graphics::RoadRenderPageCache>(page_size);
                    cache->set_terrain(&terrain_snapshot);
                    cache->set_corridor_bindings(bindings);
                    (void)cache->set_detail_level(lod);
                    cache->mark_all_dirty(source_snapshot);
                    (void)cache->rebuild_geometry(source_snapshot);
                    completed.cache = std::move(cache);
                } catch (const std::exception& exception) {
                    completed.error = exception.what();
                }
                std::scoped_lock lock(road_lod_prewarm_mutex);
                completed_road_lods.push_back(std::move(completed));
            });
        };
        const auto refresh_road_lod_prewarm = [&](graphics::CorridorRenderLod desired_lod) {
            const auto signature = road_lod_content_signature();
            if (signature != road_lod_signature) {
                road_lod_signature = signature;
                cancel_road_lod_prewarm();
            }
            std::deque<CompletedRoadLod> completed;
            {
                std::scoped_lock lock(road_lod_prewarm_mutex);
                completed.swap(completed_road_lods);
            }
            for (auto& result : completed) {
                if (road_lod_in_flight == result.lod &&
                    road_lod_in_flight_generation == result.generation) {
                    road_lod_in_flight.reset();
                }
                if (result.generation != road_lod_generation) continue;
                if (!result.error.empty() || result.cache == nullptr) {
                    core::log_format(core::LogLevel::Warning,
                        "Road LOD prewarm failed for {}: {}", static_cast<unsigned>(result.lod), result.error);
                    continue;
                }
                result.cache->set_terrain(&terrain_heightfield);
                result.cache->set_corridor_bindings(corridor_runtime.bindings());
                ready_road_lods[road_lod_index(result.lod)] = std::move(result.cache);
                ready_road_lod_gpu[road_lod_index(result.lod)] = false;
                road_lod_retry_after_frame[road_lod_index(result.lod)] = 0U;
                road_lod_capacity_rejections[road_lod_index(result.lod)] = 0U;
                // A cached GPU geometry set can be reused when returning to a
                // LOD, but traffic and selection are live state and must be
                // repacked from the newly completed CPU cache.
                renderer.invalidate_staged_road_lod_traffic(result.lod);
            }
            if (desired_lod != active_road_lod) {
                schedule_road_lod_prewarm(desired_lod);
            } else if (!megacity_road_lod_profile &&
                active_road_lod == graphics::CorridorRenderLod::Near) {
                schedule_road_lod_prewarm(graphics::CorridorRenderLod::Medium);
            } else if (!megacity_road_lod_profile &&
                active_road_lod == graphics::CorridorRenderLod::Medium) {
                schedule_road_lod_prewarm(graphics::CorridorRenderLod::Far);
            } else if (!megacity_road_lod_profile) {
                schedule_road_lod_prewarm(graphics::CorridorRenderLod::Medium);
            }
        };
        const auto capture_metro_overview_structures = [&](graphics::MetroZoomBand band) {
            std::vector<graphics::MetroOverviewStructure> structures;
            if (band < graphics::MetroZoomBand::District || visual_scene == L"terrain-showcase")
                return structures;
            structures.reserve(parcel_buildings.buildings().size() +
                utility_facility_placements.size());
            for (const auto& entity : parcel_buildings.buildings()) {
                if (entity.lifecycle == building::BuildingLifecycleState::Vacant ||
                    entity.lifecycle == building::BuildingLifecycleState::Planned ||
                    entity.lifecycle == building::BuildingLifecycleState::Demolished) continue;
                const auto* parcel = parcel_buildings.find(entity.parcel);
                if (parcel == nullptr) continue;
                const double completed_height = std::max(2.8,
                    static_cast<double>(std::max<std::uint16_t>(
                        std::uint16_t{1}, entity.floor_count)) * 3.2);
                const double visible_height = entity.lifecycle ==
                    building::BuildingLifecycleState::UnderConstruction ?
                    std::max(2.5, completed_height * 0.45) : completed_height;
                structures.push_back({parcel->footprint.center_x, parcel->footprint.center_z,
                    parcel->footprint.width, parcel->footprint.depth, parcel->footprint.rotation,
                    visible_height, entity.variation_seed == 0U ? entity.id : entity.variation_seed,
                    static_cast<std::uint8_t>(entity.land_use)});
            }
            for (const auto& facility : utility_facility_placements) {
                double height = 14.0;
                if (facility.kind == ui::UtilityFacilityKind::WaterPlant) height = 30.0;
                else if (facility.kind == ui::UtilityFacilityKind::OilPowerPlant) height = 38.0;
                structures.push_back({facility.x, facility.z, facility.width, facility.depth,
                    facility.rotation, height,
                    facility.id ^ (static_cast<std::uint64_t>(facility.kind) << 56U),
                    static_cast<std::uint8_t>(building::BuildingUse::Industrial)});
            }
            return structures;
        };
        const auto metro_overview_request_hash = [&](graphics::MetroZoomBand band,
            transport::RoadWorldPosition center) {
            auto hash = metro_edit_generation ^ road_source.state_hash() ^ rail_network.state_hash();
            hash ^= terrain_heightfield.config().seed;
            hash ^= static_cast<std::uint64_t>(terrain_heightfield.config().fixture);
            hash ^= static_cast<std::uint64_t>(band) << 8U;
            hash ^= static_cast<std::uint64_t>(graphics::metro_overview_width_class(band));
            hash ^= static_cast<std::uint64_t>(std::llround(center.x));
            hash ^= static_cast<std::uint64_t>(std::llround(center.y)) << 1U;
            hash ^= water_geography.state_hash();
            if (band >= graphics::MetroZoomBand::District)
                hash ^= metro_structure_generation + 0xD6E8FEB86659FD93ULL;
            return hash;
        };
        const auto drain_metro_overview_prewarm = [&] {
            std::deque<CompletedMetroOverview> completed;
            {
                std::scoped_lock lock(road_lod_prewarm_mutex);
                completed.swap(completed_metro_overviews);
            }
            for (auto& result : completed) {
                if (result.generation != metro_overview_generation) continue;
                if (!result.error.empty() || result.mesh == nullptr) {
                    core::log_format(core::LogLevel::Warning,
                        "Metro overview prewarm failed: {}", result.error);
                    continue;
                }
                const auto index = metro_band_index(result.band);
                ready_metro_overview_hashes[index] = result.request_hash;
                ready_metro_overview_gpu[index] = false;
                ready_metro_overviews[index] = std::move(result.mesh);
                metro_overview_retry_after_frame[index] = 0U;
                metro_overview_capacity_rejections[index] = 0U;
                if (metro_overview_suppressed_hashes[index] != result.request_hash)
                    metro_overview_suppressed_hashes[index] = 0U;
            }
        };
        const auto schedule_metro_overview_prewarm = [&](graphics::MetroZoomBand band,
            transport::RoadWorldPosition center, std::uint64_t request_hash) {
            const auto index = metro_band_index(band);
            if (ready_metro_overviews[index] != nullptr &&
                ready_metro_overview_hashes[index] == request_hash) return;
            {
                std::scoped_lock lock(road_lod_prewarm_mutex);
                if ((metro_overview_active_request_hash == request_hash &&
                        metro_overview_active_generation == metro_overview_generation) ||
                    (pending_metro_overview_request.has_value() &&
                        pending_metro_overview_request->request_hash == request_hash &&
                        pending_metro_overview_request->generation == metro_overview_generation)) return;
            }
            MetroOverviewRequest request{};
            request.generation = metro_overview_generation;
            request.request_hash = request_hash;
            request.band = band;
            request.center = center;
            request.terrain = terrain_heightfield.capture_persistent_state();
            request.roads = road_source;
            request.rails = rail_network.capture_persistent_state();
            request.water = water_geography;
            request.structures = capture_metro_overview_structures(band);
            request.aggregate_overlay = visual_scene != L"terrain-showcase";
            {
                std::scoped_lock lock(road_lod_prewarm_mutex);
                if (metro_overview_worker_running) {
                    if ((metro_overview_active_request_hash == request_hash &&
                            metro_overview_active_generation == request.generation) ||
                        (pending_metro_overview_request.has_value() &&
                            pending_metro_overview_request->request_hash == request_hash &&
                            pending_metro_overview_request->generation == request.generation)) return;
                    // Coalesce rapid zoom/edit/reset requests: at most one heavy
                    // build is active and only the latest snapshot remains queued.
                    pending_metro_overview_request = std::move(request);
                    return;
                }
                metro_overview_worker_running = true;
                metro_overview_active_request_hash = request_hash;
                metro_overview_active_generation = request.generation;
            }
            road_lod_prewarm_jobs.submit([
                request = std::move(request), &road_lod_prewarm_mutex,
                &completed_metro_overviews, &pending_metro_overview_request,
                &metro_overview_worker_running, &metro_overview_active_request_hash,
                &metro_overview_active_generation]() mutable {
                for (;;) {
                    CompletedMetroOverview completed{};
                    completed.generation = request.generation;
                    completed.request_hash = request.request_hash;
                    completed.band = request.band;
                    try {
                        terrain::TerrainHeightfield terrain_snapshot(request.terrain.config);
                        std::string error;
                        if (!terrain_snapshot.restore_persistent_state(request.terrain, &error))
                            throw std::runtime_error("overview terrain snapshot invalid: " + error);
                        rail::RailNetwork rail_snapshot;
                        if (!rail_snapshot.restore_persistent_state(request.rails, &error))
                            throw std::runtime_error("overview rail snapshot invalid: " + error);
                        completed.mesh = std::make_unique<graphics::MetroOverviewMesh>(
                            graphics::build_metro_overview(terrain_snapshot, &request.roads,
                                &rail_snapshot, request.band, &request.water, request.center,
                                request.aggregate_overlay, request.structures));
                    } catch (const std::exception& exception) {
                        completed.error = exception.what();
                    }
                    std::scoped_lock lock(road_lod_prewarm_mutex);
                    completed_metro_overviews.push_back(std::move(completed));
                    if (!pending_metro_overview_request.has_value()) {
                        metro_overview_worker_running = false;
                        metro_overview_active_request_hash.reset();
                        metro_overview_active_generation = 0U;
                        break;
                    }
                    request = std::move(*pending_metro_overview_request);
                    pending_metro_overview_request.reset();
                    metro_overview_active_request_hash = request.request_hash;
                    metro_overview_active_generation = request.generation;
                }
            });
        };
        const auto camera_maximum_world_height = [&window, japan_night_showcase,
            &japan_showcase_metrics] {
            const double aspect = window.height() == 0U ? 1.0 :
                static_cast<double>(window.width()) / static_cast<double>(window.height());
            if (japan_night_showcase) return std::max(2.0,
                std::max(japan_showcase_metrics.world_depth_m,
                    japan_showcase_metrics.world_width_m / aspect) * 2.0);
            return graphics::metro_maximum_world_height(aspect);
        };
        double overview_return_world_height = camera.world_height;
        if (!perf_capture_path.empty()) {
            renderer.set_vsync(false);
            if (perf_scenario == L"zoomout" || perf_scenario == L"dense" || perf_scenario == L"metro") {
                if (perf_scenario == L"metro") camera.world_height = graphics::metro_maximum_world_height();
                else camera.world_height = perf_scenario == L"dense" ? 28.0 : 96.0;
                camera.distance = std::max(8.0, camera.world_height * 1.8);
            }
        }
        audio_runtime.update_listener(static_cast<float>(camera.center_x), 0.0F, static_cast<float>(camera.center_y));
        const auto utility_chunk_at = [&](double x, double z) -> const world::Chunk* {
            const auto tolerance = std::max(0.35, camera.world_height * 0.012);
            for (const auto& chunk : utility_world.chunks()) {
                if (std::hypot(static_cast<double>(chunk.coord().x) - x, static_cast<double>(chunk.coord().y) - z) <= tolerance) return &chunk;
            }
            return nullptr;
        };
        const auto utility_node_at = [&](double x, double z) {
            const auto tolerance = std::max(0.5, camera.world_height * 0.02);
            for (const auto& placement : utility_placements) if (std::hypot(placement.x - x, placement.z - z) <= tolerance) return placement.id;
            if (const auto* chunk = utility_chunk_at(x, z)) return water::chunk_utility_node_id(chunk->coord());
            const auto id = next_utility_node_id++;
            utility_placements.push_back({id, x, z});
            water_network.add_node({id, x, z});
            sewage_network.add_node({id, x, z});
            power_network.add_node({id, x, z});
            return id;
        };
        const auto aggregate_utility_node_at = [&](double x, double z) {
            const auto scale = zoning.config().chunk_world_size;
            const auto target_x = x / scale;
            const auto target_z = z / scale;
            const world::Chunk* nearest = nullptr;
            auto nearest_distance = std::numeric_limits<double>::infinity();
            for (const auto& chunk : utility_world.chunks()) {
                const auto dx = static_cast<double>(chunk.coord().x) - target_x;
                const auto dz = static_cast<double>(chunk.coord().y) - target_z;
                const auto distance = dx * dx + dz * dz;
                if (distance < nearest_distance) {
                    nearest = &chunk;
                    nearest_distance = distance;
                }
            }
            return nearest != nullptr ? water::chunk_utility_node_id(nearest->coord()) : 0U;
        };
        const auto utility_facility_dimensions = [](ui::UtilityFacilityKind kind) {
            return kind == ui::UtilityFacilityKind::WaterPlant ? std::pair{26.0, 24.0} :
                kind == ui::UtilityFacilityKind::SewagePlant ? std::pair{48.0, 44.0} :
                std::pair{40.0, 34.0};
        };
        const auto utility_facility_preview_style = [](ui::UtilityFacilityKind kind) {
            return kind == ui::UtilityFacilityKind::WaterPlant ? PlacementPreviewStyle::WaterPlant :
                kind == ui::UtilityFacilityKind::SewagePlant ? PlacementPreviewStyle::SewagePlant :
                PlacementPreviewStyle::OilPowerPlant;
        };
        const auto asset_key = [](assets::AssetRevision ref) {
            return assets::to_string(ref.id) + ":" + std::to_string(ref.revision);
        };
        const auto parse_asset_key = [](std::string_view value) -> std::optional<assets::AssetRevision> {
            const auto separator = value.rfind(':');
            if (separator == std::string_view::npos) return {};
            assets::AssetRevision result{};
            if (!assets::parse_uuid(std::string(value.substr(0, separator)), result.id)) return {};
            try {
                std::size_t used = 0U;
                result.revision = std::stoull(std::string(value.substr(separator + 1U)), &used);
                if (used != value.size() - separator - 1U || result.revision == 0U) return {};
            } catch (...) { return {}; }
            return result;
        };
        const auto transform_asset_mesh = [&](graphics::RoadRenderMesh mesh,
            double x, double z, double rotation) {
            const auto ground = static_cast<float>(terrain_heightfield.sample_render_height(x, z));
            graphics::transform_asset_preview_mesh(mesh, x, ground, z, rotation);
            return mesh;
        };
        const auto load_asset_mesh = [&](const assets::AssetDocument& document,
            double x, double z, graphics::RoadRenderMesh& output, std::string& error,
            double rotation = 0.0) {
            graphics::RoadRenderMesh loaded;
            if (!graphics::build_asset_preview_mesh(runtime_paths.asset_root, document, loaded, &error)) return false;
            if (loaded.vertices.size() > 100000U || loaded.indices.size() > 300000U) {
                error = "Asset preview exceeds render limits"; return false;
            }
            output = transform_asset_mesh(std::move(loaded), x, z, rotation);
            return true;
        };
        const auto utility_facility_project = [&](ui::UtilityFacilityKind kind) -> const assets::AssetDocument* {
            const std::string_view model_name = kind == ui::UtilityFacilityKind::WaterPlant ?
                "Water Tower" : kind == ui::UtilityFacilityKind::SewagePlant ?
                "Sewage Treatment Plant" : "Oil Power Plant";
            const auto project = std::find_if(asset_builder.projects.begin(), asset_builder.projects.end(),
                [&](const auto& candidate) { return candidate.name == model_name; });
            return project == asset_builder.projects.end() ? nullptr : &*project;
        };
        const auto load_utility_facility_model = [&](ui::UtilityFacilityKind kind,
            double x, double z, double rotation, graphics::RoadRenderMesh& mesh) {
            const auto* project = utility_facility_project(kind);
            if (project == nullptr) return false;
            std::string error;
            return load_asset_mesh(*project, x, z, mesh, error, rotation);
        };
        const auto utility_facility_model_preview = [&](const placement::PlacementResult& placement,
            ui::UtilityFacilityKind kind) {
            graphics::RoadRenderMesh mesh;
            if (!load_utility_facility_model(kind, placement.footprint.x, placement.footprint.z,
                    placement.footprint.rotation, mesh))
                return placement_preview_mesh(placement, &terrain_heightfield,
                    utility_facility_preview_style(kind));
            for (auto& vertex : mesh.vertices) {
                vertex.color[3] = placement.valid ? 0.48F : 0.58F;
                if (!placement.valid) {
                    vertex.color[0] = std::max(vertex.color[0], 0.92F);
                    vertex.color[1] *= 0.16F;
                    vertex.color[2] *= 0.16F;
                }
            }
            return mesh;
        };
        const auto append_asset_mesh = [&](graphics::RoadRenderMesh& destination,
            const graphics::RoadRenderMesh& source) {
            const bool megacity_scale = playable_city_blueprint &&
                playable_city_blueprint->config.target_population >= 5'000'000U;
            const bool metropolitan_scale = playable_city_blueprint &&
                playable_city_blueprint->config.target_population >= 750'000U;
            const std::size_t maximum_vertices = megacity_scale ? 6'600'000U :
                metropolitan_scale ? 2'650'000U : 1'200'000U;
            const std::size_t maximum_indices = megacity_scale ? 19'800'000U :
                metropolitan_scale ? 7'950'000U : 3'600'000U;
            if (destination.vertices.size() + source.vertices.size() > maximum_vertices ||
                destination.indices.size() + source.indices.size() > maximum_indices) return false;
            if (destination.structural_values.size() != destination.vertices.size())
                destination.structural_values.resize(destination.vertices.size(), 0U);
            const auto base = static_cast<std::uint32_t>(destination.vertices.size());
            destination.vertices.insert(destination.vertices.end(), source.vertices.begin(), source.vertices.end());
            for (const auto index : source.indices) destination.indices.push_back(base + index);
            if (source.structural_values.size() == source.vertices.size()) {
                destination.structural_values.insert(destination.structural_values.end(),
                    source.structural_values.begin(), source.structural_values.end());
            } else {
                destination.structural_values.insert(destination.structural_values.end(),
                    source.vertices.size(), 0U);
            }
            return true;
        };
        // Only the complete hydrology halo is generated synchronously. The
        // surrounding visible ring streams from the terrain workers after the
        // first frame, keeping New World confirmation responsive.
        terrain_heightfield.update_residency(camera.center_x, camera.center_y, 1U);
        const bool playable_city_transit_capture = playable_city_cab_demo ||
            (playable_city_capture && playable_city_capture_view != L"residential" &&
                playable_city_capture_view != L"industrial");
        if (playable_city_transit_capture && playable_city_blueprint &&
            rail_network.services().empty() &&
            rail_network.stations().size() >= 3U && rail_network.edges().size() >= 6U &&
            rail_network.nodes().size() > 3U) {
            // The authored city fixture intentionally contains only the
            // physical rail axis. Give every deterministic product capture one
            // small, stable service so overview, station, rail, hero, and night
            // frames all carry a lived-in transport read. Ordinary playable-
            // city launches retain the empty starting rail state; the explicit
            // cab-demo flag reuses this setup solely for reproducible real-UI QA.
            const auto& depot_node = rail_network.nodes()[3U];
            // Depot elevation validation samples the resident heightfield.
            // Product cameras may frame the station off-centre, so residency
            // must follow the physical depot rather than accidentally relying
            // on the camera halo covering this node.
            terrain_heightfield.update_residency(
                depot_node.x, depot_node.z, 1U);
            const auto depot = rail_network.add_depot(
                depot_node.x, depot_node.z, terrain_heightfield,
                playable_city_blueprint->config.target_population >= 5'000'000U ?
                    12U : 8U);
            std::vector<rail::RailStationId> stops;
            stops.reserve(rail_network.stations().size());
            for (const auto& station : rail_network.stations())
                stops.push_back(station.id);
            // The scheduled path begins at West Gate (node 3), not at the
            // off-map approach. Including edges 1-2 before the first stop was
            // harmless to the former cosmetic train marker but is physically
            // disconnected from an authoritative station-to-station service.
            std::vector<rail::RailEdgeId> route;
            route.reserve(rail_network.edges().size());
            for (const auto& edge : rail_network.edges()) {
                if (!edge.station_internal && edge.id >= 3U) route.push_back(edge.id);
            }
            std::sort(route.begin(), route.end());
            const auto service = rail_network.create_service(
                "Metroplex Regional Through", rail::RailServiceType::Local, stops, route);
            const bool depot_assigned = depot != 0U && service != 0U &&
                rail_network.assign_depot(service, depot);
            const bool metropolitan_hero = playable_city_blueprint &&
                playable_city_blueprint->config.target_population >= 750'000U &&
                playable_city_capture_view == L"hero";
            const bool megacity_hero = metropolitan_hero &&
                playable_city_blueprint->config.target_population >= 5'000'000U;
            const bool regional_hero = playable_city_blueprint &&
                playable_city_blueprint->config.target_population >= 150'000U &&
                playable_city_blueprint->config.target_population < 750'000U &&
                playable_city_capture_view == L"hero";
            // A ten-car authored formation occupies most of this short QA
            // shuttle. Use one physically separated consist for the cab view;
            // the distant store compositions retain their lighter three-car
            // generic formations and denser presentation traffic.
            const auto capture_trainsets = (playable_city_cab_demo ||
                playable_city_capture_view == L"cab") ? 1U :
                megacity_hero ? 10U : metropolitan_hero ? 6U : regional_hero ? 5U : 4U;
            const bool trainsets_assigned = depot_assigned &&
                rail_network.assign_trainsets(service, capture_trainsets);
            const bool service_active = trainsets_assigned &&
                rail_network.set_service_state(service, rail::RailOperatingState::Active);
            if (!depot_assigned || !trainsets_assigned || !service_active) {
                throw std::runtime_error(std::format(
                    "playable city capture rail service setup failed (depot {}, service {}, assign {}, trainsets {}, active {})",
                    depot, service, depot_assigned, trainsets_assigned, service_active));
            }
            if (playable_city_cab_demo || playable_city_capture_view == L"cab") {
                // The ordinary store suite can use the cheap generic service
                // formations. This QA view must instead bind the same authored
                // ten-car commuter runtime used by the interactive cab camera,
                // so its camera and vehicle motion share one authoritative pose.
                const auto rail_fixture = app::make_render_benchmark_rail_fixture(terrain_config);
                const assets::AssetRevision dependency{rail_fixture.vehicle_asset.id, 1U};
                std::string train_error;
                if (!rail_network.set_service_vehicle_asset(service, dependency) ||
                    !rail_vertical_slice.restore_generated_train(
                        dependency, service, rail_network, &train_error)) {
                    throw std::runtime_error("cab capture train setup failed: " + train_error);
                }
                managed_rail_service = service;
                // Binding allocates the authoritative consists; the first
                // fixed simulation step materializes their route poses.
                rail_vertical_slice.tick(rail_network);
                const auto pose = select_cab_pose();
                if (!pose)
                    throw std::runtime_error(std::format(
                        "cab capture requires an active rail vehicle pose ({} poses; {})",
                        rail_vertical_slice.train_poses().size(), rail_vertical_slice.status()));
                train_cab_previous_pose = *pose;
                train_cab_current_pose = *pose;
                train_cab_view = true;
                const auto view = graphics::build_rail_cab_view(
                    *pose, *pose, 1.0, train_visual_length());
                if (!view)
                    throw std::runtime_error("cab capture could not build the rail camera");
                camera = view->camera;
                train_cab_speed_kmh = view->speed_kmh;
                active_road_lod = graphics::corridor_render_lod_for_camera(camera.world_height);
                (void)road_cache.set_detail_level(active_road_lod);
            }
            rail_network.tick(utility_tick);
        }
        if (!japan_night_showcase) {
            (void)graphics::constrain_camera_to_terrain(
                camera, terrain_heightfield, 0.0, 10.0, 2.0, camera_maximum_world_height());
        }
        {
            const auto& snapshot = hydrology.rebuild(terrain_heightfield);
            water_geography = terrain::WaterGeographySnapshot::build(terrain_heightfield, snapshot);
            refresh_terrain_visual(camera.world_height, 0U);
            water_cache.rebuild_resident(terrain_heightfield, snapshot, &water_geography);
            core::log_format(core::LogLevel::Info, "Terrain/Water: fixture {}, seed {}, {} water cells, {} bodies, {:.2f} area, {} river segments",
                static_cast<int>(terrain_heightfield.config().fixture), terrain_heightfield.config().seed,
                water_geography.metrics().cells, water_geography.metrics().bodies, water_geography.metrics().water_area,
                snapshot.metrics().river_segments);
            if (terrain_debug_mode != terrain::TerrainMaterialDebugMode::None) {
                core::log_format(core::LogLevel::Info, "Terrain material debug view: {}",
                    terrain::terrain_debug_mode_name(terrain_debug_mode));
            }
            if (hydrology_debug) core::log_format(core::LogLevel::Info, "Hydrology debug: {} cells, {} watersheds, {:.3f} ms",
                snapshot.metrics().cells, snapshot.metrics().watersheds, hydrology.update_metrics().update_ms);
        }
        terrain::RoadTerrainDependencyIndex terrain_road_dependencies;
        if (road_benchmark_count == 0U) terrain_road_dependencies.rebuild(terrain_heightfield, road_source);
        road_cache.set_terrain(&terrain_heightfield);
        std::optional<transport::RoadSegmentId> selected;
        ui::SelectionState world_selection;
        bool geometry_dirty = true;
        bool page_upload_required = true;
        bool preview_upload_required = true;
        bool authored_building_upload_required = true;
        std::uint64_t authored_building_revision = 0U;
        bool authored_building_revision_valid = false;
        const auto rebuild_authored_buildings = [&] {
            if (building_visual_capture || japan_night_showcase) return true;
            auto revision = graphics::growable_building_mesh_revision(
                parcel_buildings, &terrain_heightfield, utility_tick);
            const auto mix_revision = [](std::uint64_t hash, std::uint64_t value) {
                return hash ^ (value + 0x9E3779B97F4A7C15ULL +
                    (hash << 6U) + (hash >> 2U));
            };
            for (const auto& facility : utility_facility_placements) {
                revision = mix_revision(revision, facility.id);
                revision = mix_revision(revision, static_cast<std::uint8_t>(facility.kind));
                revision = mix_revision(revision, std::bit_cast<std::uint64_t>(facility.x));
                revision = mix_revision(revision, std::bit_cast<std::uint64_t>(facility.z));
                revision = mix_revision(revision, std::bit_cast<std::uint64_t>(facility.width));
                revision = mix_revision(revision, std::bit_cast<std::uint64_t>(facility.depth));
                revision = mix_revision(revision, std::bit_cast<std::uint64_t>(facility.rotation));
                const auto ground = static_cast<float>(
                    terrain_heightfield.sample_render_height(facility.x, facility.z));
                revision = mix_revision(revision, std::bit_cast<std::uint32_t>(ground));
            }
            if (authored_building_revision_valid && revision == authored_building_revision)
                return true;
            graphics::RoadRenderMesh rebuilt;
            graphics::GrowableBuildingMeshMetrics metrics;
            std::string authored_error;
            if (!graphics::build_growable_building_mesh(parcel_buildings,
                    growable_building_catalog, runtime_paths.asset_root,
                    &terrain_heightfield, utility_tick, rebuilt, &metrics,
                    &authored_error)) {
                core::log_format(core::LogLevel::Warning,
                    "Authored growable mesh rebuild skipped: {}", authored_error);
                return false;
            }
            if (!append_playable_city_dressing(rebuilt)) return false;
            for (const auto& facility : utility_facility_placements) {
                graphics::RoadRenderMesh facility_mesh;
                if (!load_utility_facility_model(facility.kind, facility.x, facility.z,
                        facility.rotation, facility_mesh)) {
                    placement::PlacementResult fallback{};
                    fallback.valid = true;
                    fallback.footprint = {facility.x, facility.z, facility.width,
                        facility.depth, facility.rotation};
                    facility_mesh = placement_preview_mesh(fallback, &terrain_heightfield,
                        utility_facility_preview_style(facility.kind));
                }
                for (auto& vertex : facility_mesh.vertices) vertex.color[3] = 1.0F;
                if (!append_asset_mesh(rebuilt, facility_mesh)) {
                    core::log(core::LogLevel::Warning,
                        "Placed utility facility mesh limit reached");
                    break;
                }
            }
            authored_building_mesh = std::move(rebuilt);
            authored_building_metrics = metrics;
            authored_building_revision = revision;
            authored_building_revision_valid = true;
            ++metro_structure_generation;
            authored_building_upload_required = true;
            return true;
        };
        transport::RoadWorldPosition uploaded_road_cursor{
            std::numeric_limits<double>::quiet_NaN(),
            std::numeric_limits<double>::quiet_NaN()};
        double uploaded_road_cursor_elevation = std::numeric_limits<double>::quiet_NaN();
        bool uploaded_road_cursor_active = false;
        bool uploaded_road_cursor_on_surface = false;
        bool terrain_upload_required = true;
        bool water_upload_required = true;
        bool building_upload_required = true;
        building::ZonedParcelBridgeMetrics zoned_parcel_metrics{};
        const auto refresh_zoned_parcels = [&] {
            parcel_formation = building::build_zoned_parcel_formation(utility_world, zoning,
                road_source, {.chunk_world_size = zoning.config().chunk_world_size,
                    .frontage_cell_size = 1.0,
                    .minimum_frontage = parcel_building_config.minimum_frontage,
                    .maximum_frontage = parcel_building_config.maximum_frontage,
                    .low_density_maximum_frontage = 8.0,
                    .medium_density_maximum_frontage = 12.0,
                    .parcel_depth = parcel_building_config.usable_depth,
                    .terrain = &terrain_heightfield,
                    .water = &water_geography,
                    .rail = &rail_network},
                &zoned_parcel_metrics);
            for (std::uint32_t chunk = 0U; chunk < parcel_buildings.chunk_count(); ++chunk)
                (void)parcel_buildings.mark_chunk_dirty(chunk);
            const auto rebuilt = parcel_buildings.rebuild_dirty(parcel_formation,
                static_cast<std::uint32_t>(parcel_buildings.chunk_count()));
            parcel_visual_pages = graphics::project_parcel_buildings(parcel_buildings,
                building_projection.assets(), utility_tick, nullptr, &terrain_heightfield);
            (void)rebuild_authored_buildings();
            append_visual_scene_building();
            building_upload_required = true;
            core::log_format(core::LogLevel::Info,
                "Zoned parcels: {} cells, {} frontage cells, {} parcels, {} steep, {} water blocked, {} rail blocked, {} chunks rebuilt",
                zoned_parcel_metrics.zoning_cells, zoned_parcel_metrics.frontage_cells,
                zoned_parcel_metrics.formed_parcels, zoned_parcel_metrics.steep_parcels,
                zoned_parcel_metrics.water_blocked_parcels,
                zoned_parcel_metrics.rail_blocked_parcels, rebuilt);
        };
        TerrainToolMode terrain_tool_mode = TerrainToolMode::None;
        double terrain_brush_radius = 8.0;
        double terrain_brush_strength = 0.80;
        terrain::TerrainBrushFalloff terrain_brush_falloff = terrain::TerrainBrushFalloff::Smooth;
        terrain::TerrainEditHistory terrain_edit_history(96U);
        terrain::TerrainEditDelta terrain_stroke_delta{};
        terrain::TerrainBrushPreview terrain_brush_preview{};
        terrain::TerrainBrush current_terrain_brush{};
        std::optional<transport::RoadWorldPosition> terrain_slope_start;
        double terrain_slope_start_height = 0.0;
        std::optional<double> terrain_level_height;
        bool terrain_pointer_active = false;
        [[maybe_unused]] bool underground_view = false;
        transport::RoadWorldPosition last_terrain_stroke_point{};
        struct PendingTerrainRefresh {
            std::unordered_set<terrain::TerrainPageCoord, terrain::TerrainPageCoordHash> pages;
            std::size_t edits = 0U;
            std::size_t changed_samples = 0U;
            double cut_volume = 0.0;
            double fill_volume = 0.0;
            double mutation_ms = 0.0;
            std::chrono::steady_clock::time_point last_edit{};

            void clear() {
                pages.clear();
                edits = 0U;
                changed_samples = 0U;
                cut_volume = 0.0;
                fill_volume = 0.0;
                mutation_ms = 0.0;
                last_edit = {};
            }
        } pending_terrain_refresh;
        std::vector<transport::RoadSegmentId> pending_traffic_invalidation;
        transport::RoadNetworkCompileWorkspace routing_workspace;
        transport::RoadRoutingRebuildDebounce routing_debounce;
        std::uint32_t assignment_delay_frames = 0U;
        std::uint64_t assignment_generation = 0U;
        std::uint64_t assignment_cost_generation = 0U;
        const auto compile_routing = [&] {
            const auto start = std::chrono::steady_clock::now();
            std::string corridor_error;
            if (!corridor_runtime.synchronize(road_source, &corridor_error)) {
                throw std::runtime_error("could not synchronize road corridors: " + corridor_error);
            }
            road_cache.set_corridor_bindings(corridor_runtime.bindings());
            routing = transport::RoadNetwork::compile_with_corridors(
                road_source, corridor_runtime.bindings(), nullptr, &routing_workspace);
            if (road_benchmark_count == 0U) {
                std::vector<terrain::TerrainPageCoord> resident_pages;
                resident_pages.reserve(terrain_heightfield.resident_pages().size());
                for (const auto* page : terrain_heightfield.resident_pages()) resident_pages.push_back(page->coord);
                terrain_road_dependencies.refresh(terrain_heightfield, road_source, resident_pages, &routing);
            }
            const auto elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            core::log_format(core::LogLevel::Info, "Road CSR rebuilt in {:.3f} ms: {} nodes, {} edges", elapsed,
                routing.nodes().size(), routing.edges().size());
        };
        const auto run_assignment = [&] {
            if (routing.revision() != road_source.topology_version()) return;
            const auto start = std::chrono::steady_clock::now();
            if (!routing.nodes().empty()) {
                const auto mapping = transport::map_chunks_to_network(utility_world, routing);
                const auto metrics = visual_transport.tick(utility_tick, utility_world,
                    visual_economy, routing, mapping, visual_goods.freight_od());
                road_cache.update_traffic(routing.all_segment_statistics());
                assignment_generation = routing.revision();
                assignment_cost_generation = routing.cost_capacity_revision();
                page_upload_required = true;
                core::log_format(core::LogLevel::Info, "Deferred traffic assignment topology/cost generation {}/{} completed in {:.3f} ms, max V/C {:.3f}",
                    assignment_generation, assignment_cost_generation,
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(),
                    metrics.max_volume_capacity_ratio);
            }
        };
        const auto flush_terrain_edit_dependencies = [&] {
            if (pending_terrain_refresh.pages.empty()) return;
            std::vector<terrain::TerrainPageCoord> changed_pages(
                pending_terrain_refresh.pages.begin(), pending_terrain_refresh.pages.end());
            std::sort(changed_pages.begin(), changed_pages.end(), [](auto left, auto right) {
                return left.z != right.z ? left.z < right.z : left.x < right.x;
            });
            const auto& snapshot = hydrology.rebuild_after_terrain_edit(
                terrain_heightfield, changed_pages);
            water_geography = terrain::WaterGeographySnapshot::build(terrain_heightfield, snapshot);
            refresh_terrain_visual(camera.world_height, 0U);
            for (const auto page : changed_pages)
                water_cache.upsert(terrain_heightfield, page, snapshot, &water_geography);
            water_upload_required = true;
            if (hydrology_debug) core::log_format(core::LogLevel::Info,
                "Hydrology edit: {} changed pages, {} affected cells, {} recomputed, {:.3f} ms",
                changed_pages.size(), hydrology.update_metrics().affected_cells,
                hydrology.update_metrics().recomputed_cells, hydrology.update_metrics().update_ms);
            const auto& refresh = terrain_road_dependencies.refresh(
                terrain_heightfield, road_source, changed_pages, &routing);
            for (const auto id : terrain_road_dependencies.dependent_roads(changed_pages))
                road_cache.mark_modified(id);
            geometry_dirty = geometry_dirty || refresh.affected_roads != 0U;
            terrain_upload_required = true;
            preview_upload_required = true;
            if (refresh.routing_cost_updates != 0U) assignment_delay_frames = 1U;
            core::log_format(core::LogLevel::Info,
                "Terrain edit batch: {} dabs, {} pages, {} samples, cut {:.2f}m3, fill {:.2f}m3, {:.3f} ms mutation, {} roads/{:.3f} ms",
                pending_terrain_refresh.edits, changed_pages.size(),
                pending_terrain_refresh.changed_samples, pending_terrain_refresh.cut_volume,
                pending_terrain_refresh.fill_volume, pending_terrain_refresh.mutation_ms,
                refresh.affected_roads, refresh.elevation_refresh_ms);
            pending_terrain_refresh.clear();
        };
        const auto refresh_after_terrain_edit = [&](const terrain::TerrainEditResult& edit) {
            if (!edit.success || edit.changed_pages.empty()) return;
            pending_terrain_refresh.pages.insert(edit.changed_pages.begin(), edit.changed_pages.end());
            ++pending_terrain_refresh.edits;
            pending_terrain_refresh.changed_samples += edit.changed_samples;
            pending_terrain_refresh.cut_volume += edit.cut_volume;
            pending_terrain_refresh.fill_volume += edit.fill_volume;
            pending_terrain_refresh.mutation_ms += edit.mutation_ms;
            pending_terrain_refresh.last_edit = std::chrono::steady_clock::now();

            // The sculpted surface must follow the pointer immediately. Water,
            // road elevation and routing are derived data and are intentionally
            // rebuilt once after a short idle period instead of once per dab.
            ++metro_edit_generation;
            refresh_terrain_visual(camera.world_height, 8U);
            terrain_upload_required = true;
            preview_upload_required = true;
        };
        const auto capture_city_state = [&] {
            (void)utility_loop.update(utility_tick, true); (void)power_loop.update(utility_tick, true);
            // A save can be requested before the first simulation frame (for example by
            // the shipping self-test or immediately after New Game).  Materialize the
            // derived civic/outcome state once so the persisted snapshot is restorable
            // even when no frame has run yet.
            const auto civic_snapshot = visual_civic.capture_persistent_state();
            if (civic_snapshot.facility_diagnostics.size() != civic_snapshot.facilities.size()) {
                (void)visual_civic.update(utility_tick);
            }
            const auto outcome_snapshot = visual_outcomes.capture_persistent_state();
            if (outcome_snapshot.chunks.size() != utility_world.chunks().size()) {
                (void)visual_outcomes.update(utility_tick);
            }
            shipping::CitySaveState city{};
            city.session = game_session.capture_persistent_state();
            city.world.simulation_tick = utility_tick;
            city.world.world = utility_world.capture_persistent_state(); city.world.economy = visual_economy.capture_persistent_state();
            city.world.terrain = terrain_heightfield.capture_persistent_state(); city.world.roads = road_source.capture_persistent_state();
            city.world.corridors = corridor_runtime.capture(road_source);
            city.world.zoning = zoning.capture_persistent_state(); city.world.housing = visual_housing.capture_persistent_state(); city.world.land_use = visual_land_use.capture_persistent_state();
            city.world.migration = visual_migration.capture_persistent_state(); city.world.water = water_network.capture_persistent_state(); city.world.sewage = sewage_network.capture_persistent_state(); city.world.water_loop = utility_loop.capture_persistent_state();
            city.world.power = power_network.capture_persistent_state(); city.world.power_loop = power_loop.capture_persistent_state(); city.world.land_value = visual_land_value.capture_persistent_state();
            city.world.civic = visual_civic.capture_persistent_state(); city.world.outcomes = visual_outcomes.capture_persistent_state(); city.world.transport_demand = visual_transport.capture_persistent_state(); city.world.goods_flow = visual_goods.capture_persistent_state();
            city.world.building_development = visual_development.capture_persistent_state();
            city.world.has_parcel_buildings = true;
            city.world.parcel_buildings = parcel_buildings.capture_persistent_state();
            city.world.municipal_finance = visual_finance.capture_persistent_state(); city.world.rail = rail_network.capture_persistent_state();
            if (const auto vehicles = rail_vertical_slice.capture_train_runtime_state()) {
                city.world.has_rail_vehicles = true;
                city.world.rail_vehicles = *vehicles;
            }
            city.world.has_chronology = true;
            city.world.solar_hour = solar_clock.hour;
            city.world.history = city_history.capture_persistent_state();
            return city;
        };
        const auto prime_station_asset_decorators = [&](std::string_view context,
            std::string* warning = nullptr) {
            std::string preload_error;
            const bool ready = rail_vertical_slice.prime_station_asset_decorators(
                rail_network, published_asset_catalog, runtime_paths.asset_root,
                &preload_error);
            if (!ready && !preload_error.empty()) {
                core::log_format(core::LogLevel::Warning,
                    "Station asset preload during {}: {}", context, preload_error);
            }
            if (warning != nullptr) *warning = std::move(preload_error);
            return ready;
        };
        const auto restore_city_state = [&](const shipping::CitySaveState& city, std::string* error) {
            reset_async_terrain_generation();
            construction_anarchy = false;
            if (!game_session.restore_persistent_state(city.session, error)) return false;
            if (train_cab_view) camera = train_cab_return_camera;
            train_cab_view = false;
            train_cab_previous_pose.reset();
            train_cab_current_pose.reset();
            train_cab_speed_kmh = 0.0;
            if (city.world.has_chronology) {
                if (!city_history.restore_persistent_state(city.world.history)) {
                    if (error != nullptr) *error = "invalid dated city history";
                    return false;
                }
                solar_clock.hour = city.world.solar_hour;
            } else {
                city_history.clear();
                solar_clock.hour = graphics::simulation_time_of_day(
                    city.world.simulation_tick).hour;
            }
            if (!utility_world.restore_persistent_state(city.world.world, error) || !visual_economy.restore_persistent_state(city.world.economy, error) ||
                !terrain_heightfield.restore_persistent_state(city.world.terrain, error) ||
                !road_source.restore_persistent_state(city.world.roads, error)) return false;
            if (!corridor_runtime.restore(city.world.corridors, road_source, {}, error)) return false;
            road_cache.set_corridor_bindings(corridor_runtime.bindings());
            if (active_custom_road && corridor_runtime.find_definition(*active_custom_road) == nullptr) active_custom_road.reset();
            road_builder_editor.close();
            if (!zoning.restore_persistent_state(city.world.zoning, error) || !visual_housing.restore_persistent_state(city.world.housing, error) || !visual_land_use.restore_persistent_state(city.world.land_use, error) ||
                !visual_migration.restore_persistent_state(city.world.migration, error) || !water_network.restore_persistent_state(city.world.water, error) || !sewage_network.restore_persistent_state(city.world.sewage, error) || !utility_loop.restore_persistent_state(city.world.water_loop, error) ||
                !power_network.restore_persistent_state(city.world.power, error) || !power_loop.restore_persistent_state(city.world.power_loop, error) || !visual_land_value.restore_persistent_state(city.world.land_value, error) ||
                !visual_civic.restore_persistent_state(city.world.civic, error) || !visual_outcomes.restore_persistent_state(city.world.outcomes, error) || !visual_transport.restore_persistent_state(city.world.transport_demand, error) || !visual_goods.restore_persistent_state(city.world.goods_flow, error) ||
                !visual_development.restore_persistent_state(city.world.building_development, error) || !visual_finance.restore_persistent_state(city.world.municipal_finance, error) || !rail_network.restore_persistent_state(city.world.rail, error)) return false;
            // Version 17 saves retain construction progress, building identity and the immutable
            // authored revision binding. Older saves still reconstruct from authoritative zoning.
            parcel_buildings = building::ParcelBuildingSystem(utility_world.chunks().size(), parcel_building_config);
            if (city.world.has_parcel_buildings &&
                !parcel_buildings.restore_persistent_state(city.world.parcel_buildings, error)) return false;
            parcel_buildings.set_growable_asset_catalog(&growable_building_catalog);
            parcel_development_inputs.assign(utility_world.chunks().size(), {});
            refresh_zoned_parcels();
            // The authoring artifact is optional and may have been moved or
            // deleted between sessions. Reconstruct one deterministic visible
            // train from an active bound service (then lowest ID) in
            // authoritative save state, and always clear a train left over
            // from the previous city.
            rail_vertical_slice.clear_train();
            managed_rail_service = 0U;
            const rail::RailService* restored_train_service = nullptr;
            for (const auto& service : rail_network.services()) {
                if (service.vehicle_asset.id == assets::AssetUuid{} ||
                    service.vehicle_asset.revision == 0U) continue;
                const bool service_is_active =
                    service.state == rail::RailOperatingState::Active;
                const bool selected_is_active = restored_train_service != nullptr &&
                    restored_train_service->state == rail::RailOperatingState::Active;
                if (restored_train_service == nullptr ||
                    (service_is_active && !selected_is_active) ||
                    (service_is_active == selected_is_active &&
                        service.id < restored_train_service->id)) {
                    restored_train_service = &service;
                }
            }
            if (restored_train_service != nullptr) {
                std::string train_restore_error;
                if (rail_vertical_slice.restore_generated_train(
                        restored_train_service->vehicle_asset,
                        restored_train_service->id, rail_network,
                        &train_restore_error)) {
                    managed_rail_service = restored_train_service->id;
                    if (city.world.has_rail_vehicles &&
                        !rail_vertical_slice.restore_train_runtime_state(
                            rail_network, city.world.rail_vehicles,
                            &train_restore_error)) {
                        core::log_format(core::LogLevel::Warning,
                            "Saved rail vehicle state restore skipped for service {}: {}",
                            restored_train_service->id, train_restore_error);
                    }
                } else {
                    core::log_format(core::LogLevel::Warning,
                        "Saved train restore skipped for service {}: {}",
                        restored_train_service->id, train_restore_error);
                }
            }
            (void)prime_station_asset_decorators("city restore");
            terrain_config = terrain_heightfield.config();
            pending_terrain_config = terrain_config;
            // Save data is authoritative; every render-side surface is derived.
            // Reusing caches from the previously loaded city can otherwise
            // leave edited heights, water classification, and rail elevations
            // stale when the seed/topology happens to be unchanged.
            terrain_cache = {};
            water_cache = {};
            hydrology = terrain::HydrologySystem{};
            water_geography = {};
            water_stream_pending.clear();
            terrain_heightfield.update_residency(camera.center_x, camera.center_y, 1U);
            (void)graphics::constrain_camera_to_terrain(
                camera, terrain_heightfield, 0.0, 10.0, 2.0, camera_maximum_world_height());
            const auto& restored_hydrology = hydrology.rebuild(terrain_heightfield);
            water_geography = terrain::WaterGeographySnapshot::build(
                terrain_heightfield, restored_hydrology);
            refresh_terrain_visual(camera.world_height, 0U);
            water_cache.rebuild_resident(
                terrain_heightfield, restored_hydrology, &water_geography);
            terrain_edit_history.clear();
            terrain_stroke_delta = {};
            infrastructure_undo.clear();
            infrastructure_redo.clear();
            terrain_slope_start.reset();
            terrain_level_height.reset();
            terrain_pointer_active = false;
            pending_terrain_refresh.clear();
            metro_overview = {};
            metro_overview_hash = 0U;
            ++metro_edit_generation;
            cached_rail_render_hash = std::numeric_limits<std::uint64_t>::max();
            cached_rail_static_slice_revision = std::numeric_limits<std::uint64_t>::max();
            cached_rail_train_visual_revision = std::numeric_limits<std::uint64_t>::max();
            cached_rail_service_visual_tick = std::numeric_limits<std::uint64_t>::max();
            cached_rail_render_bounds = {1.0, 1.0, -1.0, -1.0};
            cached_road_activity_visual_tick = std::numeric_limits<std::uint64_t>::max();
            cached_road_activity_bounds = {1.0, 1.0, -1.0, -1.0};
            cached_road_activity_visibility = {-1.0, -1.0};
            renderer.set_terrain_material(terrain_config.fixture, terrain_config.seed,
                static_cast<float>(terrain_config.water_level), terrain_debug_mode);
            compile_routing(); parcel_visual_pages = graphics::project_parcel_buildings(parcel_buildings, building_projection.assets(), utility_tick, nullptr, &terrain_heightfield); (void)rebuild_authored_buildings(); append_visual_scene_building();
            advisor_notifications = ui::NotificationCenter{}; advisor_system = ui::AdvisorSystem{}; city_news = ui::NewsFeed{};
            std::uint64_t restored_audio_milestones = 0U;
            for (const auto& milestone : game_session.milestones()) if (milestone.completed)
                restored_audio_milestones |= std::uint64_t{1} << static_cast<std::uint8_t>(milestone.id);
            audio_bridge.reset_presentation_tracking(restored_audio_milestones, rail_network.services().size());
            last_advisor_tick = std::numeric_limits<std::uint64_t>::max(); last_game_event_sequence = 0U;
            observed_tutorial_step = game_session.tutorial().current; tutorial_step_started_at = std::chrono::steady_clock::now();
            geometry_dirty = true; terrain_upload_required = true; water_upload_required = true;
            preview_upload_required = true; page_upload_required = true; building_upload_required = true;
            player_ui.overview_active = false;
            overview_return_world_height = camera.world_height;
            return true;
        };
        const auto schedule_routing_rebuild = [&] {
            routing_debounce.notify_edit();
            assignment_delay_frames = 0U;
        };
        const auto selected_corridor_runtime = [&]() -> const corridor::RuntimeCorridorType* {
            return active_custom_road ? corridor_runtime.registry().find_runtime(
                active_custom_road->asset_id, active_custom_road->revision) : nullptr;
        };
        const auto occupied_building_footprint = [&](const building::BuildingEntity& building) {
            const auto* parcel = parcel_buildings.find(building.parcel);
            if (parcel == nullptr) return building::ParcelFootprint{};
            const auto* binding = parcel_buildings.asset_binding(building.id);
            const auto* document = binding != nullptr ?
                growable_building_catalog.resolve(binding->revision) : nullptr;
            if (binding == nullptr || document == nullptr) return parcel->footprint;
            return building::fitted_building_occupancy_footprint(parcel->footprint,
                document->growable.footprint_width,
                document->growable.footprint_depth, binding->scale);
        };
        const auto occupied_building_footprint_intersects = [&](const building::ParcelFootprint& query) {
            return std::any_of(parcel_buildings.buildings().begin(),
                parcel_buildings.buildings().end(), [&](const building::BuildingEntity& building) {
                    if (building.lifecycle == building::BuildingLifecycleState::Demolished)
                        return false;
                    const auto occupied = occupied_building_footprint(building);
                    return occupied.width > 0.0 && occupied.depth > 0.0 &&
                        building::parcel_footprints_overlap(occupied, query);
                });
        };
        const auto occupied_corridor_intersects = [&](std::span<const RailWorldPoint> path,
            double half_width) {
            std::vector<std::array<double, 2U>> points;
            points.reserve(path.size());
            for (const auto point : path) points.push_back({point.x, point.y});
            return std::any_of(parcel_buildings.buildings().begin(),
                parcel_buildings.buildings().end(), [&](const building::BuildingEntity& building) {
                    if (building.lifecycle == building::BuildingLifecycleState::Demolished)
                        return false;
                    const auto occupied = occupied_building_footprint(building);
                    return occupied.width > 0.0 && occupied.depth > 0.0 &&
                        building::parcel_footprint_intersects_polyline(
                            occupied, points, half_width);
                });
        };
        const auto road_request_intersects_buildings = [&](const transport::RoadPlacementRequest& request,
            const corridor::RuntimeCorridorType* runtime) {
            std::vector<RailWorldPoint> path;
            if (request.curve) {
                const auto sampled = transport::tessellate_curve(*request.curve);
                path.reserve(sampled.size());
                for (const auto point : sampled) path.push_back({point.x, point.y});
            } else {
                path = request.points;
            }
            const double width = runtime != nullptr ? runtime->total_width :
                transport::road_corridor_type(request.profile).total_width;
            // Parcel formation intentionally permits a facade to meet the
            // outside edge of a road/sidewalk. Compensate for the sub-cell
            // frontage quantization so such a legal edge contact is not
            // reported as a building penetration.
            constexpr double frontage_quantization_tolerance = 0.25;
            return occupied_corridor_intersects(path,
                std::max(0.0, width * 0.5 - frontage_quantization_tolerance));
        };
        const auto configure_road_request = [&](transport::RoadPlacementRequest request) {
            const auto* runtime = selected_corridor_runtime();
            if (runtime != nullptr) {
                request.capacity = runtime->nominal_direction_capacity;
                request.free_flow_cost = runtime->free_flow_cost;
                const auto forward = transport::road_corridor_direction(*runtime, corridor::CorridorDirection::Forward);
                const auto backward = transport::road_corridor_direction(*runtime, corridor::CorridorDirection::Backward);
                request.directionality = backward.routable() ? transport::RoadDirectionality::TwoWay :
                    transport::RoadDirectionality::OneWay;
                request.profile = runtime->total_width >= 24.0 ? transport::RoadProfile::HighCapacity :
                    runtime->total_width >= 16.0 ? transport::RoadProfile::Arterial :
                    runtime->total_width >= 10.0 ? transport::RoadProfile::Collector : transport::RoadProfile::Local;
                if (!forward.routable() && backward.routable()) request.directionality = transport::RoadDirectionality::OneWay;
            }
            if (request.points.size() >= 2U && (request.snap_to_nodes || request.snap_to_segments)) {
                constexpr double grade_separated_lift = 0.18;
                const transport::RoadGeometryConfig geometry_config{};
                std::array<std::optional<terrain::RoadElevationHit>, 2U> hits{
                    terrain::find_road_elevation_near(terrain_heightfield, road_source,
                        request.points.front(), geometry_config.segment_snap_tolerance),
                    terrain::find_road_elevation_near(terrain_heightfield, road_source,
                        request.points.back(), geometry_config.segment_snap_tolerance)};
                const bool joins_elevated = std::any_of(hits.begin(), hits.end(), [](const auto& hit) {
                    return hit && (hit->grade == transport::RoadGrade::GradeSeparated ||
                        hit->elevation_mode == transport::RoadElevationMode::Fixed);
                });
                if (request.elevation_mode == transport::RoadElevationMode::Fixed || joins_elevated) {
                    std::array<double, 2U> actual_elevations{};
                    if (request.elevation_mode == transport::RoadElevationMode::Fixed) {
                        actual_elevations = {request.fixed_elevation + grade_separated_lift,
                            (request.linear_vertical_profile ? request.fixed_elevation_end : request.fixed_elevation) +
                                grade_separated_lift};
                    } else {
                        actual_elevations = {
                            static_cast<double>(terrain_heightfield.sample_render_height(
                                request.points.front().x, request.points.front().y)),
                            static_cast<double>(terrain_heightfield.sample_render_height(
                                request.points.back().x, request.points.back().y))};
                    }
                    for (std::size_t index = 0U; index < hits.size(); ++index) {
                        if (hits[index]) actual_elevations[index] = hits[index]->elevation;
                    }
                    request.grade = transport::RoadGrade::GradeSeparated;
                    request.connect_at_grade_intersections = false;
                    request.elevation_mode = transport::RoadElevationMode::Fixed;
                    request.fixed_elevation = actual_elevations.front() - grade_separated_lift;
                    request.fixed_elevation_end = actual_elevations.back() - grade_separated_lift;
                    request.linear_vertical_profile = std::abs(
                        request.fixed_elevation_end - request.fixed_elevation) > 1.0e-9;
                }
            }
            return request;
        };
        const auto apply_road_height_profile = [&](transport::RoadWorldPosition endpoint,
            std::optional<double> endpoint_surface_elevation = std::nullopt,
            bool endpoint_on_elevated_surface = false) {
            const auto start_offset = road_start_height_offset.value_or(road_height_offset);
            const bool joins_elevated_surface = road_start_on_elevated_surface ||
                endpoint_on_elevated_surface;
            // Fixed profiles store the logical elevation before the small
            // grade-separated render/simulation lift is applied.
            constexpr double grade_separated_lift = 0.18;
            const auto start = road_tool.start_position().value_or(endpoint);
            const auto start_surface = road_start_on_elevated_surface && road_start_surface_elevation ?
                *road_start_surface_elevation : static_cast<double>(
                    terrain_heightfield.sample_render_height(start.x, start.y));
            const auto end_surface = endpoint_on_elevated_surface && endpoint_surface_elevation ?
                *endpoint_surface_elevation : static_cast<double>(
                    terrain_heightfield.sample_render_height(endpoint.x, endpoint.y));
            const bool zero_offset = std::abs(start_offset) <= 1.0e-9 &&
                std::abs(road_height_offset) <= 1.0e-9 && !joins_elevated_surface;
            bool mountain_requires_tunnel = false;
            if (zero_offset && road_tool.placing() &&
                std::hypot(endpoint.x - start.x, endpoint.y - start.y) >= 2.0) {
                // Height 0 normally follows terrain.  If the endpoint chord is
                // covered deeply enough to form a real bore, preserve both 0 m
                // endpoints and automatically switch only this placement to a
                // fixed vertical profile.  This makes ground -> mountain ->
                // ground work without the player introducing an artificial
                // negative elevation merely to opt into tunnel detection.
                transport::RoadNetworkSource probe;
                (void)probe.add_node({1U, start, {}});
                (void)probe.add_node({2U, endpoint, {}});
                auto request = road_tool.preview_request();
                transport::RoadSourceSegment segment{1U, 1U, 2U, request.profile,
                    request.directionality, request.capacity, request.free_flow_cost, {},
                    transport::RoadGrade::GradeSeparated, request.curve,
                    transport::RoadElevationMode::Fixed,
                    start_surface - grade_separated_lift,
                    std::abs(end_surface - start_surface) > 1.0e-9,
                    end_surface - grade_separated_lift};
                if (probe.add_segment(segment)) {
                    const auto diagnostic = terrain::evaluate_road_construction(
                        terrain_heightfield, probe, *probe.find_segment(1U));
                    mountain_requires_tunnel = diagnostic.tunnel_span >=
                        terrain::RoadConstructionConfig{}.minimum_structure_span;
                }
            }
            if (zero_offset && !mountain_requires_tunnel) {
                road_tool.set_grade(transport::RoadGrade::AtGrade);
                road_tool.set_follow_terrain();
                return;
            }
            const auto start_elevation = start_surface + start_offset;
            const auto end_elevation = end_surface + road_height_offset;
            road_tool.set_grade(transport::RoadGrade::GradeSeparated);
            road_tool.set_fixed_profile(start_elevation - grade_separated_lift,
                end_elevation - grade_separated_lift);
        };
        const auto evaluate_build_road = [&](const transport::RoadPlacementRequest& request) {
            auto effective_request = request;
            if (construction_anarchy) {
                // Do not split or connect an overlapping/crossing road. This
                // leaves the placed corridor structurally valid while allowing
                // the visual overlap requested by Anarchy.
                effective_request.connect_at_grade_intersections = false;
            }
            auto preview = transport::evaluate_road_preview(
                road_source, effective_request, &terrain_heightfield);
            const auto* runtime = selected_corridor_runtime();
            if (!construction_anarchy && preview.valid &&
                road_request_intersects_buildings(preview.request, runtime)) {
                preview.valid = false;
                preview.reason = "BuildingOccupied";
                preview.edit.failure = transport::RoadEditFailure::InfrastructureConflict;
                preview.edit.error = "road corridor enters an occupied building parcel";
            }
            if (construction_anarchy && preview.edit.success) {
                preview.valid = true;
                preview.reason = "Anarchy";
                preview.edit.failure = transport::RoadEditFailure::None;
                preview.edit.error.clear();
            }
            const auto unit_cost = runtime == nullptr ? visual_finance.config().capital_cost_per_road_segment :
                runtime->construction_rules.capital_cost_per_segment;
            const auto planned_cost = static_cast<double>(preview.edit.placed_segments.size()) * unit_cost +
                preview.infrastructure_cost.estimated_earthwork_cost +
                preview.infrastructure_cost.estimated_tunnel_cost;
            if (preview.valid && planned_cost > visual_finance.available_construction_cash() + 1.0e-6) {
                preview.valid = false;
                preview.reason = "InsufficientFunds";
                preview.edit.failure = transport::RoadEditFailure::InsufficientFunds;
            }
            return std::pair{std::move(preview), planned_cost};
        };
        struct RoadGridEvaluation {
            std::vector<transport::RoadPlacementPreview> previews;
            std::vector<transport::RoadPlacementRequest> requests;
            bool valid = false;
            std::string reason = "InvalidGridGeometry";
            double cost = 0.0;
        };
        const auto evaluate_build_road_grid = [&](std::span<const transport::RoadPlacementRequest> requests) {
            RoadGridEvaluation result{};
            if (requests.size() < 4U || requests.size() > 64U) return result;
            auto staged = road_source;
            result.previews.reserve(requests.size());
            result.requests.reserve(requests.size());
            for (const auto& input : requests) {
                auto [preview, cost] = evaluate_build_road(input);
                result.cost += cost;
                result.reason = preview.reason;
                result.previews.push_back(preview);
                if (!preview.valid) return result;
                const auto edit = transport::place_road(staged, preview.request);
                if (!edit.success) {
                    result.reason = edit.error.empty() ? "InvalidGridGeometry" : edit.error;
                    return result;
                }
                result.requests.push_back(preview.request);
            }
            result.valid = true;
            result.reason = "Ready";
            return result;
        };
        const auto apply_road_earthworks = [&](std::span<const transport::RoadSegmentId> segments) {
            terrain::TerrainEditResult combined{};
            terrain::TerrainEditDelta merged_delta;
            for (const auto id : segments) {
                const auto* segment = road_source.find_segment(id);
                if (segment == nullptr ||
                    (segment->elevation_mode != transport::RoadElevationMode::Fixed &&
                        segment->grade != transport::RoadGrade::GradeSeparated)) continue;
                const auto elevation = terrain::build_road_elevation_profile(
                    terrain_heightfield, road_source, *segment);
                const auto alignment = terrain::build_road_infrastructure_alignment(
                    terrain_heightfield, road_source, *segment, elevation);
                const auto plan = transport::build_infrastructure_earthwork_plan(alignment,
                    {.shoulder_width = 0.75, .transition_margin = 6.0});
                if (!plan.complete) continue;
                std::optional<transport::InfrastructureEarthworkSample> previous;
                for (const auto& sample : plan.samples) {
                    if (sample.starts_span || !previous) {
                        previous = sample;
                        continue;
                    }
                    if (std::hypot(sample.x - previous->x, sample.z - previous->z) <= 1.0e-8) {
                        previous = sample;
                        continue;
                    }
                    terrain::TerrainBrush brush{};
                    brush.operation = terrain::TerrainEditOperation::Slope;
                    brush.center_x = previous->x;
                    brush.center_z = previous->z;
                    brush.radius = std::max(previous->affected_half_width,
                        sample.affected_half_width);
                    brush.strength = 1.0;
                    brush.target_height = previous->target_elevation;
                    brush.falloff = terrain::TerrainBrushFalloff::Smooth;
                    brush.end_x = sample.x;
                    brush.end_z = sample.z;
                    brush.end_height = sample.target_elevation;
                    brush.inner_radius = std::min(previous->flatten_half_width,
                        sample.flatten_half_width);
                    brush.clamp_to_segment_ends = true;
                    auto edit = terrain::apply_terrain_brush(terrain_heightfield, brush);
                    previous = sample;
                    if (!edit.success) continue;
                    combined.mutation_ms += edit.mutation_ms;
                    combined.validation_ms += edit.validation_ms;
                    combined.cut_volume += edit.cut_volume;
                    combined.fill_volume += edit.fill_volume;
                    terrain::merge_terrain_deltas(merged_delta, edit.delta);
                }
            }
            combined.delta = std::move(merged_delta);
            for (const auto& page : combined.delta.pages) {
                combined.changed_pages.push_back(page.coord);
                combined.changed_samples += page.samples.size();
            }
            combined.rollback_bytes = combined.delta.byte_size();
            combined.success = !combined.delta.empty();
            return combined;
        };
        const auto capture_infrastructure_history = [&] {
            return InfrastructureHistoryState{road_source.capture_persistent_state(),
                corridor_runtime.capture(road_source),
                terrain_heightfield.capture_persistent_state()};
        };
        const auto restore_infrastructure_history = [&](const InfrastructureHistoryState& state) {
            std::string restore_error;
            if (!terrain_heightfield.restore_persistent_state(state.terrain, &restore_error) ||
                !road_source.restore_persistent_state(state.roads, &restore_error) ||
                !corridor_runtime.restore(state.corridors, road_source, {}, &restore_error)) {
                core::log_format(core::LogLevel::Error,
                    "Infrastructure history restore failed: {}", restore_error);
                return false;
            }
            terrain_heightfield.update_residency(camera.center_x, camera.center_y, 1U);
            hydrology.rebuild(terrain_heightfield);
            water_geography = terrain::WaterGeographySnapshot::build(
                terrain_heightfield, hydrology.snapshot());
            terrain_cache = {};
            water_cache = {};
            ++metro_edit_generation;
            refresh_terrain_visual(camera.world_height, 0U);
            water_cache.rebuild_resident(
                terrain_heightfield, hydrology.snapshot(), &water_geography);
            pending_terrain_refresh.clear();
            terrain_upload_required = true;
            water_upload_required = true;
            const auto page_size = road_cache.page_size();
            road_cache = graphics::RoadRenderPageCache(page_size);
            road_cache.set_terrain(&terrain_heightfield);
            road_cache.set_corridor_bindings(corridor_runtime.bindings());
            active_road_lod = graphics::corridor_render_lod_for_camera(camera.world_height);
            (void)road_cache.set_detail_level(active_road_lod);
            cancel_road_lod_prewarm();
            renderer.reset_road_lod(active_road_lod);
            road_cache.mark_all_dirty(road_source);
            terrain_road_dependencies.rebuild(terrain_heightfield, road_source);
            compile_routing();
            refresh_zoned_parcels();
            geometry_dirty = true;
            page_upload_required = true;
            preview_upload_required = true;
            selected.reset();
            road_cache.set_selected({});
            return true;
        };
        const auto push_infrastructure_history = [&](InfrastructureHistoryState before) {
            infrastructure_redo.clear();
            infrastructure_undo.push_back({std::move(before), capture_infrastructure_history()});
            if (infrastructure_undo.size() > 64U)
                infrastructure_undo.erase(infrastructure_undo.begin());
        };
        const auto undo_infrastructure = [&] {
            if (infrastructure_undo.empty()) return false;
            auto record = std::move(infrastructure_undo.back());
            infrastructure_undo.pop_back();
            if (!restore_infrastructure_history(record.before)) {
                infrastructure_undo.push_back(std::move(record));
                return false;
            }
            infrastructure_redo.push_back(std::move(record));
            return true;
        };
        const auto redo_infrastructure = [&] {
            if (infrastructure_redo.empty()) return false;
            auto record = std::move(infrastructure_redo.back());
            infrastructure_redo.pop_back();
            if (!restore_infrastructure_history(record.after)) {
                infrastructure_redo.push_back(std::move(record));
                return false;
            }
            infrastructure_undo.push_back(std::move(record));
            return true;
        };
        const auto append_road_builder_snapshot = [&](std::ostringstream& snapshot) {
            const auto element_type_name = [](corridor::CorridorElementType type) -> std::string_view {
                switch (type) {
                case corridor::CorridorElementType::VehicleLane: return "VehicleLane";
                case corridor::CorridorElementType::Sidewalk: return "Sidewalk";
                case corridor::CorridorElementType::Median: return "Median";
                case corridor::CorridorElementType::Shoulder: return "Shoulder";
                default: return "Unsupported";
                }
            };
            const auto direction_name = [](corridor::CorridorDirection direction) -> std::string_view {
                switch (direction) {
                case corridor::CorridorDirection::Forward: return "Forward";
                case corridor::CorridorDirection::Backward: return "Backward";
                case corridor::CorridorDirection::Bidirectional: return "Bidirectional";
                default: return "None";
                }
            };
            std::map<corridor::CorridorAssetId, const corridor::CorridorDefinition*> latest_assets;
            for (const auto& definition : corridor_runtime.registry().definitions()) {
                if (!corridor::is_user_corridor_asset(definition.asset_id)) continue;
                const auto found = latest_assets.find(definition.asset_id);
                if (found == latest_assets.end() || found->second->revision < definition.revision)
                    latest_assets[definition.asset_id] = &definition;
            }
            snapshot << ",\"roadBuilder\":{\"open\":" << (road_builder_editor.open() ? "true" : "false")
                << ",\"changeRevision\":" << road_builder_editor.change_revision()
                << ",\"dirty\":" << (road_builder_editor.dirty() ? "true" : "false")
                << ",\"activeAsset\":\"" << (active_custom_road ? corridor_asset_key(*active_custom_road) : "")
                << "\",\"assets\":[";
            bool first_asset = true;
            for (const auto& [asset_id, definition] : latest_assets) {
                (void)asset_id;
                const auto compiled = corridor::compile_corridor_definition(*definition);
                if (!first_asset) snapshot << ',';
                first_asset = false;
                snapshot << "{\"key\":\"" << corridor_asset_key({definition->asset_id, definition->revision})
                    << "\",\"name\":\"" << json_escape(definition->name)
                    << "\",\"revision\":" << definition->revision
                    << ",\"width\":" << (compiled.success() ? compiled.runtime.total_width : 0.0) << '}';
            }
            snapshot << "],\"draft\":";
            const auto* draft = road_builder_editor.draft();
            if (draft == nullptr) {
                snapshot << "null}";
                return;
            }
            const auto compiled = road_builder_editor.compile_preview();
            double width = 0.0;
            for (const auto& element : draft->elements) width += element.width;
            snapshot << "{\"name\":\"" << json_escape(draft->name)
                << "\",\"assetKey\":\"" << (draft->asset_id.valid() ?
                    corridor_asset_key({draft->asset_id, draft->revision}) : "")
                << "\",\"revision\":" << draft->revision
                << ",\"selectedElement\":" << road_builder_editor.selected_element_id()
                << ",\"valid\":" << (compiled.success() ? "true" : "false")
                << ",\"validation\":\"" << json_escape(compiled.error)
                << "\",\"totalWidth\":" << width << ",\"elements\":[";
            bool first_element = true;
            for (const auto& element : draft->elements) {
                if (!first_element) snapshot << ',';
                first_element = false;
                snapshot << "{\"id\":" << element.id
                    << ",\"type\":\"" << element_type_name(element.type) << '"'
                    << ",\"width\":" << element.width
                    << ",\"direction\":\"" << direction_name(element.direction) << '"'
                    << ",\"modes\":" << element.allowed_modes
                    << ",\"speed\":" << element.maximum_speed_kmh
                    << ",\"capacity\":" << element.capacity
                    << ",\"access\":" << (element.supports_building_access ? "true" : "false")
                    << ",\"zoning\":" << (element.supports_zoning ? "true" : "false")
                    << ",\"selected\":" << (element.id == road_builder_editor.selected_element_id() ? "true" : "false") << '}';
            }
            snapshot << "]}}";
        };
        const auto append_asset_builder_snapshot = [&](std::ostringstream& snapshot) {
            std::uint64_t instance_count = 0;
            for (const auto& object : asset_builder.draft.objects) {
                std::uint64_t count = 1;
                for (const auto axis_count : object.array_count) count *= axis_count;
                instance_count += count;
            }
            snapshot << ",\"assetBuilder\":{\"open\":" << (asset_builder.open ? "true" : "false")
                << ",\"assetId\":\"" << (asset_builder.draft.id == assets::AssetUuid{} ? "" : assets::to_string(asset_builder.draft.id))
                << "\",\"selectedAssetKey\":\"" << (asset_builder.selected ? asset_key(*asset_builder.selected) : "")
                << "\",\"selectedObject\":" << asset_builder.selected_object
                << ",\"projects\":[";
            bool first = true;
            for (const auto& project : asset_builder.projects) {
                if (!first) snapshot << ',';
                first = false;
                snapshot << "{\"id\":\"" << assets::to_string(project.id)
                    << "\",\"name\":\"" << json_escape(project.name)
                    << "\",\"type\":" << static_cast<unsigned>(project.asset_type) << '}';
            }
            snapshot << "],\"assets\":[";
            first = true;
            for (const auto& ref : published_asset_catalog.revisions()) {
                const auto* document = published_asset_catalog.resolve(ref);
                if (document == nullptr) continue;
                if (!first) snapshot << ',';
                first = false;
                snapshot << "{\"key\":\"" << asset_key(ref) << "\",\"id\":\"" << assets::to_string(ref.id)
                    << "\",\"name\":\"" << json_escape(document->name) << "\",\"revision\":" << ref.revision << '}';
            }
            snapshot << "],\"document\":{\"name\":\"" << json_escape(asset_builder.draft.name)
                << "\",\"meshPath\":\"" << json_escape(asset_builder.draft.mesh_path)
                << "\",\"assetType\":" << static_cast<unsigned>(asset_builder.draft.asset_type)
                << ",\"positionX\":" << asset_builder.position_x << ",\"positionZ\":" << asset_builder.position_z
                << ",\"size\":" << asset_builder.draft.transform.size
                << ",\"groundOffset\":" << asset_builder.draft.transform.ground_offset
                << ",\"orientation\":" << asset_builder.draft.transform.orientation_degrees
                << ",\"materials\":[";
            for (std::size_t index = 0; index < asset_builder.draft.materials.size(); ++index) {
                const auto& material = asset_builder.draft.materials[index];
                if (index != 0U) snapshot << ',';
                snapshot << "{\"name\":\"" << json_escape(material.name)
                    << "\",\"texture\":\"" << json_escape(material.texture)
                    << "\",\"reflectivity\":" << material.reflectivity
                    << ",\"roughness\":" << material.roughness
                    << ",\"emission\":" << material.emission
                    << ",\"color\":[" << material.base_color[0] << ',' << material.base_color[1]
                    << ',' << material.base_color[2] << ',' << material.base_color[3]
                    << "],\"textureScale\":" << material.texture_scale_m
                    << ",\"alphaMode\":" << static_cast<unsigned>(material.alpha_mode)
                    << ",\"alphaCutoff\":" << material.alpha_cutoff
                    << ",\"doubleSided\":" << (material.double_sided ? "true" : "false") << '}';
            }
            snapshot << "],\"objects\":[";
            for (std::size_t index = 0; index < asset_builder.draft.objects.size(); ++index) {
                const auto& object = asset_builder.draft.objects[index];
                if (index != 0U) snapshot << ',';
                snapshot << "{\"id\":" << object.id << ",\"name\":\"" << json_escape(object.name)
                    << "\",\"kind\":" << static_cast<unsigned>(object.kind)
                    << ",\"position\":[" << object.position[0] << ',' << object.position[1] << ',' << object.position[2]
                    << "],\"rotation\":[" << object.rotation_degrees[0] << ',' << object.rotation_degrees[1] << ',' << object.rotation_degrees[2]
                    << "],\"dimensions\":[" << object.dimensions[0] << ',' << object.dimensions[1] << ',' << object.dimensions[2]
                    << "],\"faceMaterials\":[" << object.face_materials[0] << ',' << object.face_materials[1] << ','
                    << object.face_materials[2] << ',' << object.face_materials[3] << ',' << object.face_materials[4] << ',' << object.face_materials[5]
                    << "],\"arrayCount\":[" << object.array_count[0] << ',' << object.array_count[1] << ',' << object.array_count[2]
                    << "],\"arraySpacing\":[" << object.array_spacing[0] << ',' << object.array_spacing[1] << ',' << object.array_spacing[2]
                    << "],\"segments\":" << object.segments << '}';
            }
            snapshot << "]},\"metrics\":{\"objects\":" << asset_builder.draft.objects.size()
                << ",\"instances\":" << instance_count
                << ",\"materials\":" << asset_builder.draft.materials.size()
                << ",\"vertices\":" << asset_builder.preview_mesh.vertices.size()
                << ",\"triangles\":" << asset_builder.preview_mesh.indices.size() / 3U
                << "},\"dirty\":false,\"validationError\":\"" << json_escape(asset_builder.error)
                << "\",\"status\":\"" << json_escape(asset_builder.status)
                << "\",\"runtimeReady\":" << (asset_builder.selected ? "true" : "false")
                << ",\"railPresets\":{\"stationVisible\":"
                << (rail_vertical_slice.station_visible() ? "true" : "false")
                << ",\"trainVisible\":" << (rail_vertical_slice.train_visible() ? "true" : "false")
                << ",\"trainLoaded\":" << (rail_vertical_slice.train_loaded() ? "true" : "false")
                << ",\"trainOperating\":" << (rail_vertical_slice.train_operating() ? "true" : "false")
                << ",\"status\":\"" << json_escape(rail_vertical_slice.status()) << "\"}}";
        };
        const auto process_player_commands = [&] {
            for (const auto& command : player_commands.drain()) {
                auto result = ui::validate_command(command);
                std::optional<game::TutorialAction> tutorial_action;
                if (!result.success()) {
                    notification_feed.push(result.message_key, ui::NotificationSeverity::Warning, utility_tick);
                    core::log_format(core::LogLevel::Warning, "Player command {} rejected: {}", command.sequence, result.message_key);
                    continue;
                }
                std::visit([&](const auto& payload) {
                    using T = std::decay_t<decltype(payload)>;
                    if constexpr (std::is_same_v<T, ui::SetSimulationSpeedCommand>) {
                        const auto previous_speed = player_ui.speed;
                        player_ui.speed = payload.speed;
                        result.state_changed = previous_speed != payload.speed;
                        if (previous_speed == ui::SimulationSpeed::Paused &&
                            payload.speed != ui::SimulationSpeed::Paused) {
                            game_session.acknowledge_critical_pause();
                        }
                        if (result.state_changed) tutorial_action = previous_speed == ui::SimulationSpeed::Paused && payload.speed != ui::SimulationSpeed::Paused ?
                            game::TutorialAction::SimulationStarted : game::TutorialAction::SimulationSpeedChanged;
                    } else if constexpr (std::is_same_v<T, ui::SetTaxRateCommand>) {
                        result.state_changed = visual_finance.set_tax_rate(payload.category, payload.rate);
                        if (!result.state_changed) result.code = ui::CommandResultCode::InvalidInput;
                    } else if constexpr (std::is_same_v<T, ui::SetFundingCommand>) {
                        result.state_changed = visual_finance.set_civic_funding(payload.service, payload.funding);
                        if (!result.state_changed) result.code = ui::CommandResultCode::InvalidInput;
                    } else if constexpr (std::is_same_v<T, ui::BuildRoadCommand>) {
                        auto [preview, planned_cost] = evaluate_build_road(payload.request);
                        if (!preview.valid) {
                            result.code = preview.edit.failure == transport::RoadEditFailure::InsufficientFunds ?
                                ui::CommandResultCode::InsufficientFunds :
                                preview.edit.failure == transport::RoadEditFailure::InfrastructureConflict ?
                                    ui::CommandResultCode::InfrastructureConflict : ui::CommandResultCode::InvalidGeometry;
                            result.message_key = preview.reason;
                            return;
                        }
                        if (planned_cost > visual_finance.available_construction_cash() + 1.0e-6) {
                            result.code = ui::CommandResultCode::InsufficientFunds;
                            result.message_key = "InsufficientFunds";
                            return;
                        }
                        auto history_before = capture_infrastructure_history();
                        // Preview and commit share the same authoritative operation;
                        // the preview ran on an isolated source copy above.
                        const auto edit = transport::place_road(road_source, preview.request);
                        if (!edit.success) {
                            result.code = ui::CommandResultCode::InvalidGeometry;
                            result.message_key = edit.error;
                            return;
                        }
                        std::string corridor_error;
                        if (!corridor_runtime.apply_road_edit(road_source, edit, payload.corridor, &corridor_error)) {
                            throw std::runtime_error("could not apply placed road corridor: " + corridor_error);
                        }
                        std::vector<transport::RoadSegmentId> earthwork_segments = edit.created_segments;
                        earthwork_segments.insert(earthwork_segments.end(),
                            edit.replaced_segments.begin(), edit.replaced_segments.end());
                        auto earthwork = apply_road_earthworks(earthwork_segments);
                        road_cache.set_corridor_bindings(corridor_runtime.bindings());
                        result.entity_id = edit.created_segments.empty() ? 0U : edit.created_segments.front();
                        result.estimated_cost = planned_cost;
                        (void)visual_finance.record_capital_expenditure(result.estimated_cost);
                        for (const auto id : edit.created_segments) road_cache.mark_created(id);
                        for (const auto id : edit.removed_segments) road_cache.mark_removed(id);
                        for (const auto id : edit.replaced_segments) road_cache.mark_modified(id);
                        for (const auto id : edit.removed_segments) terrain_road_dependencies.remove_segment(id);
                        for (const auto id : edit.created_segments) terrain_road_dependencies.update_segment(terrain_heightfield, road_source, id);
                        for (const auto id : edit.replaced_segments) terrain_road_dependencies.update_segment(terrain_heightfield, road_source, id);
                        if (earthwork.success) refresh_after_terrain_edit(earthwork);
                        pending_traffic_invalidation.insert(pending_traffic_invalidation.end(), edit.created_segments.begin(), edit.created_segments.end());
                        pending_traffic_invalidation.insert(pending_traffic_invalidation.end(), edit.replaced_segments.begin(), edit.replaced_segments.end());
                        schedule_routing_rebuild();
                        geometry_dirty = true;
                        road_tool.cancel();
                        road_start_height_offset.reset();
                        road_start_surface_elevation.reset();
                        road_start_on_elevated_surface = false;
                        result.state_changed = true;
                        refresh_zoned_parcels();
                        push_infrastructure_history(std::move(history_before));
                        tutorial_action = game::TutorialAction::RoadBuilt;
                    } else if constexpr (std::is_same_v<T, ui::BuildRoadGridCommand>) {
                        auto evaluation = evaluate_build_road_grid(payload.requests);
                        if (!evaluation.valid) {
                            result.code = evaluation.reason == "InsufficientFunds" ?
                                ui::CommandResultCode::InsufficientFunds :
                                evaluation.reason == "InfrastructureConflict" ?
                                    ui::CommandResultCode::InfrastructureConflict :
                                    ui::CommandResultCode::InvalidGeometry;
                            result.message_key = evaluation.reason;
                            return;
                        }
                        if (evaluation.cost > visual_finance.available_construction_cash() + 1.0e-6) {
                            result.code = ui::CommandResultCode::InsufficientFunds;
                            result.message_key = "InsufficientFunds";
                            return;
                        }
                        auto history_before = capture_infrastructure_history();
                        auto staged_roads = road_source;
                        auto staged_corridors = corridor_runtime;
                        std::vector<transport::RoadEditResult> edits;
                        edits.reserve(evaluation.requests.size());
                        for (const auto& request : evaluation.requests) {
                            auto edit = transport::place_road(staged_roads, request);
                            if (!edit.success) {
                                result.code = ui::CommandResultCode::InvalidGeometry;
                                result.message_key = edit.error;
                                return;
                            }
                            std::string corridor_error;
                            if (!staged_corridors.apply_road_edit(staged_roads, edit,
                                    payload.corridor, &corridor_error)) {
                                result.code = ui::CommandResultCode::InvalidGeometry;
                                result.message_key = corridor_error;
                                return;
                            }
                            edits.push_back(std::move(edit));
                        }
                        road_source = std::move(staged_roads);
                        corridor_runtime = std::move(staged_corridors);

                        std::vector<transport::RoadSegmentId> earthwork_segments;
                        for (const auto& edit : edits) {
                            earthwork_segments.insert(earthwork_segments.end(),
                                edit.created_segments.begin(), edit.created_segments.end());
                            earthwork_segments.insert(earthwork_segments.end(),
                                edit.replaced_segments.begin(), edit.replaced_segments.end());
                            for (const auto id : edit.created_segments) road_cache.mark_created(id);
                            for (const auto id : edit.removed_segments) road_cache.mark_removed(id);
                            for (const auto id : edit.replaced_segments) road_cache.mark_modified(id);
                            for (const auto id : edit.removed_segments) terrain_road_dependencies.remove_segment(id);
                        }
                        std::sort(earthwork_segments.begin(), earthwork_segments.end());
                        earthwork_segments.erase(std::unique(earthwork_segments.begin(),
                            earthwork_segments.end()), earthwork_segments.end());
                        earthwork_segments.erase(std::remove_if(earthwork_segments.begin(),
                            earthwork_segments.end(), [&](const auto id) {
                                return road_source.find_segment(id) == nullptr;
                            }), earthwork_segments.end());
                        for (const auto id : earthwork_segments)
                            terrain_road_dependencies.update_segment(terrain_heightfield, road_source, id);
                        auto earthwork = apply_road_earthworks(earthwork_segments);
                        if (earthwork.success) refresh_after_terrain_edit(earthwork);
                        road_cache.set_corridor_bindings(corridor_runtime.bindings());
                        pending_traffic_invalidation.insert(pending_traffic_invalidation.end(),
                            earthwork_segments.begin(), earthwork_segments.end());
                        schedule_routing_rebuild();
                        geometry_dirty = true;
                        result.entity_id = earthwork_segments.empty() ? 0U : earthwork_segments.front();
                        result.estimated_cost = evaluation.cost;
                        (void)visual_finance.record_capital_expenditure(result.estimated_cost);
                        road_tool.cancel();
                        road_start_height_offset.reset();
                        road_start_surface_elevation.reset();
                        road_start_on_elevated_surface = false;
                        result.state_changed = true;
                        refresh_zoned_parcels();
                        push_infrastructure_history(std::move(history_before));
                        tutorial_action = game::TutorialAction::RoadBuilt;
                    } else if constexpr (std::is_same_v<T, ui::ApplyZoneCommand>) {
                        if (payload.areas.empty()) {
                            result.entity_id = zoning.paint_rectangle(payload.area, payload.type,
                                std::clamp(payload.density, 0, 4));
                        } else {
                            const auto ids = zoning.paint_rectangles(payload.areas, payload.type,
                                std::clamp(payload.density, 0, 4));
                            result.entity_id = ids.empty() ? 0U : ids.front();
                        }
                        result.state_changed = result.entity_id != 0U;
                        if (!result.state_changed) result.code = ui::CommandResultCode::ZoningConflict;
                        if (result.state_changed) tutorial_action = payload.type == land_use::ZoningDesignationType::Residential ?
                            game::TutorialAction::ZoneAppliedResidential : game::TutorialAction::ZoneAppliedOther;
                        if (result.state_changed) refresh_zoned_parcels();
                        preview_upload_required = true;
                    } else if constexpr (std::is_same_v<T, ui::ClearZoneCommand>) {
                        if (payload.areas.empty()) {
                            result.state_changed = zoning.remove_at(payload.x, payload.z);
                        } else {
                            for (const auto& area : payload.areas) {
                                result.state_changed = zoning.remove_at(
                                    (area.minimum_x + area.maximum_x) * 0.5,
                                    (area.minimum_z + area.maximum_z) * 0.5) || result.state_changed;
                            }
                        }
                        if (!result.state_changed) result.code = ui::CommandResultCode::InvalidLocation;
                        if (result.state_changed) refresh_zoned_parcels();
                        preview_upload_required = true;
                    } else if constexpr (std::is_same_v<T, ui::RemoveRoadCommand>) {
                        auto history_before = capture_infrastructure_history();
                        const auto edit = transport::remove_segment_edit(road_source, payload.segment_id);
                        result.state_changed = edit.success;
                        if (!result.state_changed) result.code = ui::CommandResultCode::InvalidLocation;
                        if (result.state_changed) {
                            std::string corridor_error;
                            if (!corridor_runtime.apply_road_edit(road_source, edit, {}, &corridor_error)) {
                                throw std::runtime_error("could not remove road corridor binding: " + corridor_error);
                            }
                            road_cache.set_corridor_bindings(corridor_runtime.bindings());
                            for (const auto id : edit.removed_segments) road_cache.mark_removed(id);
                            for (const auto id : edit.removed_segments) terrain_road_dependencies.remove_segment(id);
                            selected.reset(); road_cache.set_selected({}); schedule_routing_rebuild(); geometry_dirty = true;
                            refresh_zoned_parcels();
                            push_infrastructure_history(std::move(history_before));
                        }
                    } else if constexpr (std::is_same_v<T, ui::PlaceCivicCommand>) {
                        const placement::PlacementRequest request{
                            static_cast<double>(payload.chunk.x), static_cast<double>(payload.chunk.y), civic_placement_rotation,
                            1.0, 1.0, 1000.0, 25.0, payload.capacity, 0.85, 3.0, true, true};
                        const auto placement = placement::solve(request, road_source, civic_obstacles,
                            construction_anarchy ? placement::PlacementRules{false, false} :
                                placement::PlacementRules{});
                        if (!placement.valid) {
                            result.code = placement.failure == placement::PlacementFailure::Collision ?
                                ui::CommandResultCode::InfrastructureConflict :
                                placement.failure == placement::PlacementFailure::InsufficientFunds ?
                                    ui::CommandResultCode::InsufficientFunds : ui::CommandResultCode::NotConnected;
                            result.message_key = placement.reason;
                            return;
                        }
                        if (1000.0 > visual_finance.available_construction_cash() + 1.0e-6) {
                            result.code = ui::CommandResultCode::InsufficientFunds;
                            result.message_key = "InsufficientFunds";
                            return;
                        }
                        result.entity_id = visual_civic.create_facility(payload.service, payload.chunk, payload.capacity, payload.archetype);
                        result.state_changed = result.entity_id != 0U;
                        if (!result.state_changed) result.code = ui::CommandResultCode::InfrastructureConflict;
                        if (result.state_changed) (void)visual_finance.record_capital_expenditure(1000.0);
                        if (result.state_changed) tutorial_action = game::TutorialAction::CivicFacilityBuilt;
                        preview_upload_required = true;
                    } else if constexpr (std::is_same_v<T, ui::PlaceUtilityLineCommand>) {
                        const auto construction_cost = payload.capacity * 0.25;
                        if (construction_cost > visual_finance.available_construction_cash() + 1.0e-6) {
                            result.code = ui::CommandResultCode::InsufficientFunds;
                            result.message_key = "InsufficientFunds";
                            return;
                        }
                        const auto pipe = water::UtilityPipe{next_utility_pipe_id++, payload.from, payload.to, payload.capacity, true};
                        const bool placed = payload.network == ui::UtilityNetworkKind::Water ? water_network.add_pipe(pipe) :
                            payload.network == ui::UtilityNetworkKind::Sewage ? sewage_network.add_pipe(pipe) :
                            power_network.add_line({pipe.id, pipe.from, pipe.to, pipe.capacity, pipe.bidirectional, true});
                        result.entity_id = pipe.id;
                        result.state_changed = placed;
                        if (!placed) result.code = ui::CommandResultCode::InfrastructureConflict;
                        if (placed) {
                            (void)visual_finance.record_capital_expenditure(construction_cost);
                            log_utility_service();
                            tutorial_action = payload.network == ui::UtilityNetworkKind::Water ? game::TutorialAction::WaterBuilt :
                                payload.network == ui::UtilityNetworkKind::Sewage ? game::TutorialAction::SewageBuilt : game::TutorialAction::ElectricityBuilt;
                        }
                    } else if constexpr (std::is_same_v<T, ui::PlaceUtilityFacilityCommand>) {
                        const auto [width, depth] = utility_facility_dimensions(payload.kind);
                        std::vector<placement::PlacementObstacle> obstacles;
                        obstacles.reserve(visual_civic.facilities().size() + utility_facility_placements.size());
                        for (const auto& facility : visual_civic.facilities()) {
                            const auto size = facility.archetype == civic::CivicFacilityArchetype::Major ? 1.5 : 1.0;
                            obstacles.push_back({static_cast<double>(facility.chunk.x),
                                static_cast<double>(facility.chunk.y), size, size, 0.0});
                        }
                        for (const auto& facility : utility_facility_placements)
                            obstacles.push_back({facility.x, facility.z, facility.width, facility.depth, facility.rotation});
                        placement::PlacementRequest request{};
                        request.x = payload.x;
                        request.z = payload.z;
                        request.rotation = payload.rotation;
                        request.width = width;
                        request.depth = depth;
                        request.construction_cost = utility_facility_cost;
                        request.upkeep_cost = 25.0;
                        request.capacity = payload.capacity;
                        request.service_coverage = 0.85;
                        request.road_connection_radius = 3.0;
                        // The command already contains the authoritative preview footprint.
                        // Revalidate it without applying the road angle or magnetic offset twice.
                        request.align_to_road = false;
                        request.require_road_connection = true;
                        const auto placement = placement::solve(request, road_source, obstacles,
                            construction_anarchy ? placement::PlacementRules{false, false} :
                                placement::PlacementRules{});
                        if (!placement.valid) {
                            result.code = placement.failure == placement::PlacementFailure::Collision ?
                                ui::CommandResultCode::InfrastructureConflict :
                                placement.failure == placement::PlacementFailure::InsufficientFunds ?
                                    ui::CommandResultCode::InsufficientFunds : ui::CommandResultCode::NotConnected;
                            result.message_key = placement.reason;
                            return;
                        }
                        if (utility_facility_cost > visual_finance.available_construction_cash() + 1.0e-6) {
                            result.code = ui::CommandResultCode::InsufficientFunds;
                            result.message_key = "InsufficientFunds";
                            return;
                        }
                        const auto node = utility_node_at(placement.footprint.x, placement.footprint.z);
                        const auto service_node = aggregate_utility_node_at(
                            placement.footprint.x, placement.footprint.z);
                        bool placed = false;
                        if (payload.kind == ui::UtilityFacilityKind::WaterPlant) {
                            const bool source = water_network.add_source({next_utility_record_id++, node,
                                water::WaterSourceType::Reservoir, payload.capacity, 1.0});
                            const bool treatment = water_network.add_treatment({next_utility_record_id++, node,
                                payload.capacity, true});
                            const bool connected = service_node == 0U || service_node == node ||
                                water_network.add_pipe({next_utility_pipe_id++, node, service_node,
                                    payload.capacity, true, true});
                            placed = source && treatment && connected;
                            tutorial_action = game::TutorialAction::WaterBuilt;
                        } else if (payload.kind == ui::UtilityFacilityKind::SewagePlant) {
                            const bool treatment = sewage_network.add_treatment(
                                {next_utility_record_id++, node, payload.capacity});
                            const bool connected = service_node == 0U || service_node == node ||
                                sewage_network.add_pipe({next_utility_pipe_id++, node, service_node,
                                    payload.capacity, true, true});
                            placed = treatment && connected;
                            tutorial_action = game::TutorialAction::SewageBuilt;
                        } else {
                            const bool generator = power_network.add_generator({next_utility_record_id++, node,
                                power::PowerGeneratorType::Generic, payload.capacity, true});
                            const bool connected = service_node == 0U || service_node == node ||
                                power_network.add_line({next_utility_pipe_id++, node, service_node,
                                    payload.capacity, true, true});
                            placed = generator && connected;
                            tutorial_action = game::TutorialAction::ElectricityBuilt;
                        }
                        result.entity_id = node;
                        result.state_changed = placed;
                        if (!placed) result.code = ui::CommandResultCode::InfrastructureConflict;
                        if (placed) {
                            utility_facility_placements.push_back({node, payload.kind,
                                placement.footprint.x, placement.footprint.z, width, depth,
                                placement.footprint.rotation});
                            (void)rebuild_authored_buildings();
                            (void)visual_finance.record_capital_expenditure(utility_facility_cost);
                            log_utility_service();
                            preview_upload_required = true;
                        }
                    }
                }, command.payload);
                if (!result.success()) {
                    notification_feed.push(ui::command_result_text(result.code), ui::NotificationSeverity::Warning, utility_tick);
                } else if (result.state_changed) {
                    if (tutorial_action) (void)game_session.record_action(*tutorial_action, utility_tick);
                    const auto success_message = std::visit([](const auto& payload) -> std::string_view {
                        using T = std::decay_t<decltype(payload)>;
                        if constexpr (std::is_same_v<T, ui::BuildRoadCommand>) return "道路を建設しました";
                        if constexpr (std::is_same_v<T, ui::BuildRoadGridCommand>) return "道路グリッドを建設しました";
                        if constexpr (std::is_same_v<T, ui::RemoveRoadCommand>) return "道路を撤去しました";
                        if constexpr (std::is_same_v<T, ui::ApplyZoneCommand>) return "ゾーンを指定しました";
                        if constexpr (std::is_same_v<T, ui::ClearZoneCommand>) return "ゾーンを解除しました";
                        if constexpr (std::is_same_v<T, ui::PlaceCivicCommand>) return "公共施設を建設しました";
                        if constexpr (std::is_same_v<T, ui::PlaceUtilityLineCommand>) return "インフラ管線を接続しました";
                        if constexpr (std::is_same_v<T, ui::PlaceUtilityFacilityCommand>) return "インフラ施設を建設しました";
                        return "都市設定を更新しました";
                    }, command.payload);
                    notification_feed.push(success_message, ui::NotificationSeverity::Info, utility_tick);
                    if (const auto* speed = std::get_if<ui::SetSimulationSpeedCommand>(&command.payload)) {
                        audio_system.emit(audio::make_audio_event(speed->speed == ui::SimulationSpeed::Paused ?
                            audio::AudioEventType::Pause : audio::AudioEventType::Resume, utility_tick));
                    } else {
                        const auto action = (std::holds_alternative<ui::BuildRoadCommand>(command.payload) ||
                            std::holds_alternative<ui::BuildRoadGridCommand>(command.payload)) ? audio::PlayerAudioAction::Road :
                            std::holds_alternative<ui::RemoveRoadCommand>(command.payload) ? audio::PlayerAudioAction::Demolition :
                            std::holds_alternative<ui::PlaceCivicCommand>(command.payload) ? audio::PlayerAudioAction::Civic :
                            (std::holds_alternative<ui::PlaceUtilityLineCommand>(command.payload) ||
                             std::holds_alternative<ui::PlaceUtilityFacilityCommand>(command.payload)) ?
                                audio::PlayerAudioAction::Utility : audio::PlayerAudioAction::Other;
                        audio_bridge.command_succeeded(action, utility_tick);
                    }
                }
            }
            notification_feed.expire(utility_tick);
        };
        const auto clear_player_views = [&] {
            if (!terrain_stroke_delta.empty())
                terrain_edit_history.push(std::move(terrain_stroke_delta));
            terrain_stroke_delta = {};
            zoning_mode = false; zoning_erase = false; zoning_view = false;
            zoning_tool.cancel(); zoning_pointer_active = false;
            utility_mode = UtilityMode::Road; pending_utility_node = 0U;
            utility_facility_mode.reset(); utility_facility_preview = {};
            civic_view = false; civic_placement_mode = false;
            land_value_view = false; outcome_view = false; housing_view = false;
            property_view = false; development_view = false; migration_view = false;
            transport_view = false; goods_view = false;
            player_ui.overlay = ui::OverlayKind::None;
            selected.reset(); road_cache.set_selected({}); player_ui.selected_entity.reset(); world_selection.clear();
            rail_pending_start.reset();
            rail_pending_start_snap.reset();
            rail_pending_control.reset();
            rail_line_builder.clear();
            rail_line_validation = {};
            rail_line_message.clear();
            rail_line_error = false;
            road_tool.cancel();
            road_start_height_offset.reset();
            road_start_surface_elevation.reset();
            road_start_on_elevated_surface = false;
            terrain_tool_mode = TerrainToolMode::None;
            terrain_slope_start.reset();
            terrain_level_height.reset();
            terrain_pointer_active = false;
            preview_upload_required = true;
        };
        const auto ensure_complete_zoning_grid = [&]() -> const std::vector<land_use::ZoningRect>& {
            const auto road_hash = road_source.state_hash();
            if (complete_zoning_grid_road_hash != road_hash ||
                std::abs(complete_zoning_grid_depth - zoning_frontage_depth) > 1.0e-6) {
                complete_zoning_grid = land_use::build_complete_roadside_zoning_grid(
                    road_source, {.cell_size = 1.0,
                        .frontage_depth = zoning_frontage_depth,
                        .query_radius = 256.0,
                        .maximum_cells = 131'072U});
                complete_zoning_grid_road_hash = road_hash;
                complete_zoning_grid_depth = zoning_frontage_depth;
            }
            return complete_zoning_grid;
        };
        const auto return_to_city = [&] {
            player_ui.screen = ui::UiScreen::City;
            player_ui.tool = ui::PlayerTool::Select;
            player_ui.speed = ui::SimulationSpeed::One;
            player_ui.data_panel_open = false;
            player_ui.context_panel_open = false;
        };
        const auto reset_world_for_new_game = [&] {
            // New Game must start from a blank, playable map.  The renderer's
            // initial fixture is intentionally populated for the first frame,
            // so every simulation subsystem needs an explicit empty snapshot.
            auto world_config = utility_world.config();
            world_config.population = 0U;
            world_config.seed = terrain_config.seed;
            utility_world = world::ChunkWorld(world_config);

            // Product New Game is blank. The fixed renderer benchmark keeps
            // its authored road fixture so CLOSE/BLOCK captures exercise the
            // real Segment/Junction path instead of stale pre-reset GPU pages.
            road_source = render_benchmark ?
                make_camera_world_surface_fixture(fixed_road_density) :
                transport::RoadNetworkSource{};
            routing = transport::RoadNetwork{};
            std::string corridor_error;
            if (!corridor_runtime.synchronize(road_source, &corridor_error))
                core::log_format(core::LogLevel::Error, "New Game corridor reset failed: {}", corridor_error);
            road_cache.set_corridor_bindings(corridor_runtime.bindings());
            active_custom_road.reset();
            road_builder_editor.close();
            water_network = water::WaterNetwork{};
            sewage_network = water::SewageNetwork{};
            power_network = power::PowerNetwork{};
            for (const auto& chunk : utility_world.chunks()) {
                const auto node = water::chunk_utility_node_id(chunk.coord());
                water_network.add_node({node, static_cast<double>(chunk.coord().x), static_cast<double>(chunk.coord().y)});
                sewage_network.add_node({node, static_cast<double>(chunk.coord().x), static_cast<double>(chunk.coord().y)});
                power_network.add_node({node, static_cast<double>(chunk.coord().x), static_cast<double>(chunk.coord().y)});
            }
            next_utility_node_id = 1U;
            next_utility_record_id = 1U;
            next_utility_pipe_id = 1U;
            pending_utility_node = 0U;
            utility_placements.clear();
            utility_facility_placements.clear();
            utility_facility_mode.reset();
            utility_facility_preview = {};
            construction_anarchy = false;
            const auto starter_utilities = utilities::install_starter_utilities(utility_world,
                water_network, sewage_network, power_network,
                next_utility_record_id, next_utility_pipe_id);
            next_utility_record_id = starter_utilities.next_record_id;
            next_utility_pipe_id = starter_utilities.next_connection_id;
            if (!starter_utilities.installed)
                core::log(core::LogLevel::Error, "New Game starter utilities failed to install");

            const auto restore_empty = [](auto& target, const auto& source) {
                std::string error;
                if (!target.restore_persistent_state(source.capture_persistent_state(), &error))
                    core::log_format(core::LogLevel::Error, "New Game reset failed: {}", error);
            };
            economy::AggregateEconomy empty_economy(utility_world, visual_economy.config());
            restore_empty(visual_economy, empty_economy);
            land_use::ResidentialHousingSystem empty_housing(utility_world, visual_housing.config());
            restore_empty(visual_housing, empty_housing);
            land_use::ZoningSystem empty_zoning(utility_world, zoning.config());
            restore_empty(zoning, empty_zoning);
            land_use::LandValueSystem empty_land_value(utility_world, visual_economy, visual_housing, visual_land_value.config());
            restore_empty(visual_land_value, empty_land_value);
            land_use::GeneralizedLandUseSystem empty_land_use(utility_world, visual_housing, visual_economy, visual_land_use.config());
            empty_land_use.set_zoning_system(&zoning);
            empty_land_use.set_land_value_system(&visual_land_value);
            restore_empty(visual_land_use, empty_land_use);
            visual_land_use.set_zoning_system(&zoning);
            visual_land_use.set_land_value_system(&visual_land_value);

            simulation::MigrationAttractivenessSystem empty_migration(utility_world.chunks().size(), visual_migration.config());
            restore_empty(visual_migration, empty_migration);
            water::PopulationUtilityLoop empty_utility_loop(utility_world, water_network, sewage_network, utility_loop.config());
            restore_empty(utility_loop, empty_utility_loop);
            power::PopulationPowerLoop empty_power_loop(utility_world, power_network, nullptr, power_loop.config());
            (void)empty_power_loop.update(0U, true);
            restore_empty(power_loop, empty_power_loop);
            (void)utility_loop.update(0U, true);
            (void)power_loop.update(0U, true);
            transport::AggregateTransportDemand empty_transport(utility_world.chunks().size(), visual_transport.config());
            restore_empty(visual_transport, empty_transport);
            transport::AggregateGoodsFlow empty_goods(utility_world.chunks().size(), visual_goods.config());
            restore_empty(visual_goods, empty_goods);
            civic::CivicServiceSystem empty_civic(utility_world, visual_economy, visual_housing, visual_land_use, visual_civic.config());
            restore_empty(visual_civic, empty_civic);
            civic::CivicOutcomeSystem empty_outcomes(utility_world, visual_civic, visual_economy, visual_outcomes.config());
            restore_empty(visual_outcomes, empty_outcomes);
            building::BuildingDevelopmentSystem empty_development(utility_world, visual_development.config());
            restore_empty(visual_development, empty_development);
            building::ParcelBuildingSystem empty_parcels(utility_world.chunks().size(), parcel_buildings.config());
            empty_parcels.set_growable_asset_catalog(&growable_building_catalog);
            restore_empty(parcel_buildings, empty_parcels);
            parcel_buildings.set_growable_asset_catalog(&growable_building_catalog);

            auto finance_config = visual_finance.config();
            finance_config.initial_cash = 500'000.0;
            finance::MunicipalFinanceSystem empty_finance(utility_world.chunks().size(), finance_config);
            restore_empty(visual_finance, empty_finance);
            rail::RailNetwork empty_rail;
            restore_empty(rail_network, empty_rail);
            // Parcel formation is rail-aware, so run it only after the prior
            // city's rail reservation has been cleared.
            refresh_zoned_parcels();
            // The fixed renderer samples only after it has entered a new
            // game. Restore its immutable rail fixture after the ordinary
            // blank-world reset so the measured interval includes the active
            // service and fixed-tick vehicle, never a stale pre-reset mesh.
            if (render_benchmark_rail_fixture) {
                std::string rail_fixture_error;
                if (!rail_network.restore_persistent_state(
                        render_benchmark_rail_fixture->persistent_state,
                        &rail_fixture_error)) {
                    throw std::runtime_error("fixed renderer rail fixture reset failed: " +
                        rail_fixture_error);
                }
            }
            rail_line_builder.clear();
            rail_line_validation = {};
            rail_line_message.clear();
            rail_line_error = false;
            (void)utility_loop.update(0U, true);
            (void)power_loop.update(0U, true);
            visual_housing_inputs.assign(utility_world.chunks().size(), {});
            visual_utility_demand_inputs.assign(utility_world.chunks().size(), {});
            visual_migration_inputs.assign(utility_world.chunks().size(), {});
            parcel_development_inputs.assign(utility_world.chunks().size(), {});
        };
        const auto start_new_game = [&] {
            reset_async_terrain_generation();
            if (train_cab_view) camera = train_cab_return_camera;
            train_cab_view = false;
            train_cab_previous_pose.reset();
            train_cab_current_pose.reset();
            train_cab_speed_kmh = 0.0;
            city_history.clear();
            solar_clock.hour = graphics::simulation_start_hour;
            terrain_config = pending_terrain_config;
            game_rules.seed = terrain_config.seed;
            game_rules.city_id = playable_city_fixture ?
                std::format("fixture-{}-{:016x}", benchmark_city_population,
                    game_rules.seed) : new_game_city_id();
            renderer.set_terrain_material(terrain_config.fixture, terrain_config.seed,
                static_cast<float>(terrain_config.water_level), terrain_debug_mode);
            terrain_heightfield = terrain::TerrainHeightfield(terrain_config);
            reset_world_for_new_game();
            terrain_cache = {};
            water_cache = {};
            hydrology = terrain::HydrologySystem{};
            water_geography = {};
            // Road surface vertices contain terrain-relative heights baked at
            // mesh build time. A new world also replaces the complete topology;
            // reconstructing the cache guarantees removed node-only Junction
            // pages cannot survive the reset on the GPU.
            road_cache = graphics::RoadRenderPageCache(road_cache.page_size());
            road_cache.set_terrain(&terrain_heightfield);
            road_cache.set_corridor_bindings(corridor_runtime.bindings());
            active_road_lod = graphics::corridor_render_lod_for_camera(camera.world_height);
            (void)road_cache.set_detail_level(active_road_lod);
            cancel_road_lod_prewarm();
            renderer.reset_road_lod(active_road_lod);
            road_cache.mark_all_dirty(road_source);
            water_stream_pending.clear();
            cached_rail_render_hash = std::numeric_limits<std::uint64_t>::max();
            cached_rail_static_slice_revision = std::numeric_limits<std::uint64_t>::max();
            cached_rail_train_visual_revision = std::numeric_limits<std::uint64_t>::max();
            cached_rail_service_visual_tick = std::numeric_limits<std::uint64_t>::max();
            cached_rail_render_bounds = {1.0, 1.0, -1.0, -1.0};
            cached_road_activity_visual_tick = std::numeric_limits<std::uint64_t>::max();
            cached_road_activity_bounds = {1.0, 1.0, -1.0, -1.0};
            cached_road_activity_visibility = {-1.0, -1.0};
            terrain_heightfield.update_residency(camera.center_x, camera.center_y, 1U);
            (void)graphics::constrain_camera_to_terrain(
                camera, terrain_heightfield, 0.0, 10.0, 2.0, camera_maximum_world_height());
            hydrology.rebuild(terrain_heightfield);
            benchmark_water_hydrology_executed = true;
            water_geography = terrain::WaterGeographySnapshot::build(terrain_heightfield, hydrology.snapshot());
            refresh_terrain_visual(camera.world_height, 0U);
            water_cache.rebuild_resident(terrain_heightfield, hydrology.snapshot(), &water_geography);
            terrain_edit_history.clear();
            terrain_stroke_delta = {};
            infrastructure_undo.clear();
            infrastructure_redo.clear();
            terrain_slope_start.reset();
            terrain_level_height.reset();
            terrain_pointer_active = false;
            pending_terrain_refresh.clear();
            if (road_benchmark_count == 0U) terrain_road_dependencies.rebuild(terrain_heightfield, road_source);
            metro_overview = {};
            metro_overview_hash = 0U;
            geometry_dirty = true;
            terrain_upload_required = true;
            water_upload_required = true;
            page_upload_required = true;
            building_upload_required = true;
            game_rules.mode = demo_build ? game::GameMode::Demo : game::GameMode::Standard;
            game_rules.maximum_elapsed_ticks = demo_build ? 2'400U : 0U;
            game_rules.auto_pause_critical = !demo_build;
            game_session = game::GameSession(game_rules, game_start);
            game_session.start_new_game();
            audio_bridge.reset_presentation_tracking();
            advisor_notifications = ui::NotificationCenter{}; advisor_system = ui::AdvisorSystem{}; city_news = ui::NewsFeed{};
            last_advisor_tick = std::numeric_limits<std::uint64_t>::max(); last_game_event_sequence = 0U;
            observed_tutorial_step = game_session.tutorial().current; tutorial_step_started_at = std::chrono::steady_clock::now();
            game_active = true;
            player_ui.overview_active = false;
            overview_return_world_height = camera.world_height;
            return_to_city();
            if (render_benchmark_rail_fixture) {
                const auto service = std::find_if(rail_network.services().begin(),
                    rail_network.services().end(), [&](const rail::RailService& value) {
                        return value.id == render_benchmark_rail_fixture->service_id;
                    });
                const auto poses = rail_vertical_slice.train_poses();
                const bool has_valid_pose = std::any_of(poses.begin(), poses.end(),
                    [](const rail::RailVehiclePose& pose) { return pose.valid; });
                if (service == rail_network.services().end() ||
                    service->state != rail::RailOperatingState::Active ||
                    service->assigned_trainsets != render_benchmark_rail_fixture->active_trainsets ||
                    !rail_network.depot_has_physical_connection(
                        render_benchmark_rail_fixture->depot_id) ||
                    !rail_vertical_slice.train_visible() || !has_valid_pose) {
                    throw std::runtime_error(
                        "fixed renderer active rail fixture was not restored after New Game");
                }
            }
            audio_system.emit(audio::make_audio_event(audio::AudioEventType::GameEnter, utility_tick));
            core::log_format(core::LogLevel::Info, "UI: New Game terrain seed {}", terrain_heightfield.config().seed);
            core::log(core::LogLevel::Info, "UI: New Game ready");
        };
        const auto load_save_id = [&](std::string_view save_id) {
            shipping::CitySaveState loaded{};
            shipping::SaveLoadReport report{};
            if (!save_manager.load_save(save_id, loaded, &report)) {
                notification_feed.push(report.user_message.empty() ?
                    "Unable to load save" : report.user_message,
                    ui::NotificationSeverity::Critical, utility_tick);
                core::log_format(core::LogLevel::Warning, "Save load failed: {}",
                    report.diagnostic);
                return false;
            }
            std::string load_error;
            if (!restore_city_state(loaded, &load_error)) {
                notification_feed.push("Unable to restore saved city",
                    ui::NotificationSeverity::Critical, utility_tick);
                core::log_format(core::LogLevel::Warning, "Save restore failed: {}", load_error);
                return false;
            }
            game_rules = loaded.session.rules;
            utility_tick = loaded.world.simulation_tick;
            // Loading a city is not a new simulation interval. Preserve the
            // pre-load autosave as a recovery point instead of immediately
            // replacing it with the just-loaded slot on the next frame.
            save_manager.mark_autosave(std::chrono::steady_clock::now());
            game_active = true;
            web_pause_menu_open = false;
            player_ui.saved_game_available = true;
            audio_bridge.reset_presentation_tracking();
            return_to_city();
            notification_feed.push(report.recovered_backup ?
                "Backup save recovered and loaded" : "City loaded",
                report.recovered_backup ? ui::NotificationSeverity::Warning :
                    ui::NotificationSeverity::Info,
                utility_tick);
            return true;
        };
        const auto apply_ui_control = [&](ui::UiControlId control) {
            using enum ui::UiControlId;
            if (control == CaptureOnly) return;
            if (control != NewGameCancel && control != SettingsBack)
                audio_system.emit(audio::make_audio_event(audio::AudioEventType::UiConfirm, utility_tick));
            if (control == TutorialSkip) { game_session.skip_tutorial(); player_ui.tutorial_active = false; return; }
            if (control == ToggleDataPanel) {
                player_ui.data_panel_open = !player_ui.data_panel_open;
                if (player_ui.data_panel_open) player_ui.context_panel_open = false;
                return;
            }
            if (control == CloseContext) { player_ui.context_panel_open = false; return; }
            if (control == TrainCabView) {
                if (train_cab_view) {
                    camera = train_cab_return_camera;
                    train_cab_view = false;
                    train_cab_previous_pose.reset();
                    train_cab_current_pose.reset();
                    train_cab_speed_kmh = 0.0;
                    notification_feed.push("前面展望を終了しました", ui::NotificationSeverity::Info,
                        utility_tick);
                    return;
                }
                const auto pose = select_cab_pose();
                if (!pose || train_visual_length() <= 0.0) {
                    notification_feed.push("運行中の実車がありません",
                        ui::NotificationSeverity::Warning, utility_tick);
                    return;
                }
                train_cab_return_camera = camera;
                train_cab_previous_pose = *pose;
                train_cab_current_pose = *pose;
                managed_rail_service = pose->service_id;
                train_cab_view = true;
                player_ui.overview_active = false;
                if (const auto view = graphics::build_rail_cab_view(*pose, *pose, 1.0,
                        train_visual_length())) {
                    camera = view->camera;
                    train_cab_speed_kmh = view->speed_kmh;
                }
                notification_feed.push("実車の前面展望 · Vで戻る",
                    ui::NotificationSeverity::Info, utility_tick);
                return;
            }
            if (control == Overview) {
                if (!player_ui.overview_active) {
                    overview_return_world_height = camera.world_height;
                    camera.world_height = camera_maximum_world_height();
                } else {
                    camera.world_height = std::clamp(overview_return_world_height, 2.0, camera_maximum_world_height());
                }
                player_ui.overview_active = !player_ui.overview_active;
                camera.distance = std::max(8.0, camera.world_height * 1.8);
                refresh_terrain_visual(camera.world_height, 0U);
                terrain_upload_required = true;
                water_upload_required = true;
                return;
            }
            if (control == QuickSave) {
                std::string save_error;
                if (!game_active || !save_manager.save_manual(capture_city_state(), {}, &save_error))
                    notification_feed.push(game_active ? "Unable to save" : "No active city", ui::NotificationSeverity::Critical, utility_tick);
                else notification_feed.push("City saved", ui::NotificationSeverity::Info, utility_tick);
                return;
            }
            if (control == OpenMenu) {
                if (player_ui.speed != ui::SimulationSpeed::Paused)
                    web_pause_resume_speed = player_ui.speed;
                player_ui.speed = ui::SimulationSpeed::Paused;
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                if (web_ui_enabled) {
                    player_ui.screen = ui::UiScreen::City;
                    web_pause_menu_open = true;
                    audio_system.emit(audio::make_audio_event(audio::AudioEventType::Pause, utility_tick));
                    return;
                }
#endif
                player_ui.screen = ui::UiScreen::PauseMenu;
                audio_system.emit(audio::make_audio_event(audio::AudioEventType::Pause, utility_tick));
                return;
            }
            if (control == NewGameTerrainPrev) { cycle_pending_terrain_fixture(-1); return; }
            if (control == NewGameTerrainNext) { cycle_pending_terrain_fixture(1); return; }
            if (control == NewGameSeedReroll) { pending_terrain_config.seed = new_game_seed(); return; }
            if (control == NewGameWaterDown || control == NewGameWaterUp) {
                if (pending_terrain_config.fixture != terrain::TerrainFixture::Flat) {
                    const double delta = control == NewGameWaterUp ? 1.0 : -1.0;
                    pending_terrain_config.water_level = std::clamp(pending_terrain_config.water_level + delta, -20.0, 20.0);
                }
                return;
            }
            if (control == NewGameCancel) { audio_system.emit(audio::make_audio_event(audio::AudioEventType::UiCancel, utility_tick)); player_ui.screen = ui::UiScreen::MainMenu; player_ui.speed = ui::SimulationSpeed::Paused; return; }
            if (control == NewGameConfirm) { start_new_game(); return; }
            if (control == MainNewGame) {
                core::log(core::LogLevel::Info, "UI: New Game selected");
                pending_terrain_config = terrain_config;
                pending_terrain_config.seed = new_game_seed();
                player_ui.screen = ui::UiScreen::NewGameSetup;
                player_ui.tool = ui::PlayerTool::Select;
                player_ui.speed = ui::SimulationSpeed::Paused;
                audio_system.emit(audio::make_audio_event(audio::AudioEventType::UiOpen, utility_tick));
                return;
            }
            if (control == MainContinue || control == MainLoadGame) {
                if (const auto save_id = save_manager.continue_save_id()) {
                    (void)load_save_id(*save_id);
                }
                return;
            }
            if (control == MainSettings || control == PauseSettings) {
                web_settings_return_to_pause = control == PauseSettings || web_pause_menu_open;
                web_pause_menu_open = false;
                player_ui.screen = ui::UiScreen::Settings;
                audio_system.emit(audio::make_audio_event(audio::AudioEventType::UiOpen, utility_tick));
                return;
            }
            if (control == MainCredits) { player_ui.screen = ui::UiScreen::Settings; return; }
            if (control == SettingsMute) {
                shipping_settings.muted = !shipping_settings.muted;
                audio_system.set_settings({shipping_settings.master_volume, shipping_settings.ui_volume, shipping_settings.effects_volume,
                    shipping_settings.ambient_volume, shipping_settings.music_volume, shipping_settings.muted});
                return;
            }
            if (control == SettingsAutosaveDown || control == SettingsAutosaveUp) {
                const auto delta = control == SettingsAutosaveUp ? 15U : 15U;
                shipping_settings.autosave_interval_seconds = control == SettingsAutosaveUp ?
                    std::min(3600U, shipping_settings.autosave_interval_seconds + delta) :
                    shipping_settings.autosave_interval_seconds > 15U ? shipping_settings.autosave_interval_seconds - delta : 15U;
                save_manager.set_autosave_interval(std::chrono::seconds{shipping_settings.autosave_interval_seconds}); return;
            }
            if (control == SettingsGraphicsLow || control == SettingsGraphicsMedium || control == SettingsGraphicsHigh) {
                shipping_settings.graphics = control == SettingsGraphicsLow ? shipping::GraphicsPreset::Low :
                    control == SettingsGraphicsHigh ? shipping::GraphicsPreset::High : shipping::GraphicsPreset::Medium;
                apply_graphics_quality();
                refresh_terrain_visual(camera.world_height, 0U);
                terrain_upload_required = true;
                return;
            }
            if (control == SettingsPanDown) { shipping_settings.pan_speed = std::max(0.35F, shipping_settings.pan_speed - 0.15F); return; }
            if (control == SettingsPanUp) { shipping_settings.pan_speed = std::min(2.5F, shipping_settings.pan_speed + 0.15F); return; }
            if (control == SettingsZoomDown) { shipping_settings.zoom_speed = std::max(0.35F, shipping_settings.zoom_speed - 0.15F); return; }
            if (control == SettingsZoomUp) { shipping_settings.zoom_speed = std::min(2.5F, shipping_settings.zoom_speed + 0.15F); return; }
            if (control == SettingsEdgeScroll) { shipping_settings.edge_scroll = !shipping_settings.edge_scroll; return; }
            if (control == SettingsVsync) { shipping_settings.vsync = !shipping_settings.vsync; apply_graphics_quality(); return; }
            if (control == SettingsFrameRateDown) {
                shipping_settings.frame_rate_limit = std::max(30U, shipping_settings.frame_rate_limit - 30U); return;
            }
            if (control == SettingsFrameRateUp) {
                shipping_settings.frame_rate_limit = std::min(240U, shipping_settings.frame_rate_limit + 30U); return;
            }
            if (control == SettingsSave) { std::string save_error; if (!shipping::save_settings(runtime_paths.settings_path, shipping_settings, &save_error)) core::log_format(core::LogLevel::Warning, "Settings save failed: {}", save_error); return; }
            if (control == SettingsBack) {
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                if (web_ui_enabled) {
                    if (game_active && web_settings_return_to_pause) {
                        player_ui.screen = ui::UiScreen::City;
                        web_pause_menu_open = true;
                    } else {
                        player_ui.screen = game_active ? ui::UiScreen::City : ui::UiScreen::MainMenu;
                    }
                    web_settings_return_to_pause = false;
                    audio_system.emit(audio::make_audio_event(audio::AudioEventType::UiClose, utility_tick));
                    return;
                }
#endif
                player_ui.screen = game_active ? ui::UiScreen::PauseMenu : ui::UiScreen::MainMenu;
                audio_system.emit(audio::make_audio_event(audio::AudioEventType::UiClose, utility_tick));
                return;
            }
            if (control == MainQuit || control == PauseQuit || control == ExitDesktop) { PostMessageW(window.native_handle(), WM_CLOSE, 0, 0); return; }
            if (control == PauseResume) {
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                if (web_ui_enabled) {
                    web_pause_menu_open = false;
                    player_ui.screen = ui::UiScreen::City;
                    player_ui.speed = web_pause_resume_speed;
                    audio_system.emit(audio::make_audio_event(audio::AudioEventType::Resume, utility_tick));
                    return;
                }
#endif
                return_to_city(); audio_system.emit(audio::make_audio_event(audio::AudioEventType::Resume, utility_tick)); return;
            }
            if (control == PauseExit) {
                player_ui.screen = ui::UiScreen::ExitMenu;
                player_ui.speed = ui::SimulationSpeed::Paused;
                audio_system.emit(audio::make_audio_event(audio::AudioEventType::UiOpen, utility_tick));
                return;
            }
            if (control == ExitCancel) {
                player_ui.screen = ui::UiScreen::PauseMenu;
                audio_system.emit(audio::make_audio_event(audio::AudioEventType::UiCancel, utility_tick));
                return;
            }
            if (control == ExitTitle) {
                if (game_active) { std::string save_error; (void)save_manager.save_autosave(capture_city_state(), {}, &save_error); }
                web_pause_menu_open = false;
                game_active = false;
                player_ui.screen = ui::UiScreen::MainMenu;
                player_ui.speed = ui::SimulationSpeed::Paused;
                audio_system.emit(audio::make_audio_event(audio::AudioEventType::MenuEnter, utility_tick));
                return;
            }
            if (control == PauseSave) {
                std::string save_error; if (!save_manager.save_manual(capture_city_state(), {}, &save_error)) notification_feed.push("Unable to save", ui::NotificationSeverity::Critical, utility_tick);
                else notification_feed.push("Saved", ui::NotificationSeverity::Info, utility_tick);
                return;
            }
            if (control == PauseLoad) {
                if (const auto save_id = save_manager.continue_save_id()) {
                    (void)load_save_id(*save_id);
                }
                return;
            }
            if (control == PauseMainMenu) {
                if (game_active) { std::string save_error; (void)save_manager.save_autosave(capture_city_state(), {}, &save_error); }
                game_active = false;
                player_ui.screen = ui::UiScreen::MainMenu; player_ui.speed = ui::SimulationSpeed::Paused;
                audio_system.emit(audio::make_audio_event(audio::AudioEventType::MenuEnter, utility_tick)); return;
            }
            if (control == DemoContinueToFull) {
                auto state = capture_city_state(); state.session.rules.mode = game::GameMode::Standard; state.session.rules.maximum_elapsed_ticks = 0U; state.session.demo_state = game::DemoState::NotApplicable;
                std::string restore_error; if (restore_city_state(state, &restore_error)) {
                    game_rules = state.session.rules;
                    game_active = true; std::string save_error; (void)save_manager.save_manual(capture_city_state(), {}, &save_error); return_to_city();
                }
                return;
            }
            if (control == DemoExit) { player_ui.screen = ui::UiScreen::MainMenu; game_active = false; return; }
            if (control == Pause) {
                if (player_ui.screen == ui::UiScreen::City)
                    player_commands.enqueue(ui::SetSimulationSpeedCommand{ui::SimulationSpeed::Paused});
                return;
            }
            if (control == SpeedOne || control == SpeedTwo || control == SpeedFour) {
                const auto speed = control == SpeedOne ? ui::SimulationSpeed::One :
                    control == SpeedTwo ? ui::SimulationSpeed::Two : ui::SimulationSpeed::Four;
                player_commands.enqueue(ui::SetSimulationSpeedCommand{speed});
                return;
            }
            if (control == CityScreen || control == StatisticsScreen || control == FinanceScreen ||
                control == MunicipalitiesScreen || control == RailServicesScreen || control == NotificationsScreen || control == SettingsScreen) {
                clear_player_views();
                player_ui.data_panel_open = false;
                player_ui.context_panel_open = false;
                player_ui.screen = control == CityScreen ? ui::UiScreen::City :
                    control == StatisticsScreen ? ui::UiScreen::Statistics :
                    control == FinanceScreen ? ui::UiScreen::Finance :
                    control == MunicipalitiesScreen ? ui::UiScreen::Municipalities :
                    control == RailServicesScreen ? ui::UiScreen::RailServices :
                    control == NotificationsScreen ? ui::UiScreen::Notifications : ui::UiScreen::Settings;
                player_ui.tool = ui::PlayerTool::Select;
                if (control == FinanceScreen) (void)game_session.record_action(game::TutorialAction::FinanceOpened, utility_tick);
                return;
            }
            if (control == InspectTool) {
                clear_player_views(); player_ui.screen = ui::UiScreen::City; player_ui.tool = ui::PlayerTool::Inspect;
                player_ui.data_panel_open = false; player_ui.context_panel_open = false; return;
            }
            const auto adjust_tax = [&](finance::RevenueCategory category, std::size_t index, double delta) {
                const auto rates = visual_finance.tax_rates();
                player_commands.enqueue(ui::SetTaxRateCommand{category, std::clamp(rates[index] + delta, 0.0, 0.20)});
            };
            if (control == TaxResidentialDown || control == TaxResidentialUp) { adjust_tax(finance::RevenueCategory::ResidentialProperty, 0U, control == TaxResidentialUp ? 0.001 : -0.001); return; }
            if (control == TaxCommercialDown || control == TaxCommercialUp) { adjust_tax(finance::RevenueCategory::CommercialProperty, 1U, control == TaxCommercialUp ? 0.001 : -0.001); return; }
            if (control == TaxIndustrialDown || control == TaxIndustrialUp) { adjust_tax(finance::RevenueCategory::IndustrialProperty, 2U, control == TaxIndustrialUp ? 0.001 : -0.001); return; }
            if (control == TaxOfficeDown || control == TaxOfficeUp) { adjust_tax(finance::RevenueCategory::OfficeProperty, 3U, control == TaxOfficeUp ? 0.001 : -0.001); return; }
            const auto adjust_funding = [&](civic::CivicServiceType service, std::size_t index, double delta) {
                const auto funding = visual_finance.civic_funding();
                player_commands.enqueue(ui::SetFundingCommand{service, std::clamp(funding[index] + delta, 0.0, 2.0)});
            };
            if (control == FundingFireDown || control == FundingFireUp) { adjust_funding(civic::CivicServiceType::Fire, 0U, control == FundingFireUp ? 0.05 : -0.05); return; }
            if (control == FundingPoliceDown || control == FundingPoliceUp) { adjust_funding(civic::CivicServiceType::Police, 1U, control == FundingPoliceUp ? 0.05 : -0.05); return; }
            if (control == FundingHealthcareDown || control == FundingHealthcareUp) { adjust_funding(civic::CivicServiceType::Healthcare, 2U, control == FundingHealthcareUp ? 0.05 : -0.05); return; }
            if (control == FundingEducationDown || control == FundingEducationUp) { adjust_funding(civic::CivicServiceType::Education, 3U, control == FundingEducationUp ? 0.05 : -0.05); return; }
            if (control == RailPrevious || control == RailNext) {
                const auto services = rail_network.services();
                if (!services.empty()) {
                    auto found = std::find_if(services.begin(), services.end(), [&](const auto& value) { return value.id == managed_rail_service; });
                    std::size_t index = found == services.end() ? 0U : static_cast<std::size_t>(found - services.begin());
                    index = control == RailNext ? (index + 1U) % services.size() : (index + services.size() - 1U) % services.size();
                    managed_rail_service = services[index].id;
                }
                return;
            }
            if (control == RailTrainsetsDown || control == RailTrainsetsUp || control == RailToggleActive) {
                const auto services = rail_network.services();
                const auto found = std::find_if(services.begin(), services.end(), [&](const auto& value) { return value.id == managed_rail_service; });
                if (found != services.end()) {
                    ui::ManagementResult edit{};
                    if (control == RailToggleActive) edit = ui::apply_rail_service_edit(rail_network, ui::SetRailStateEdit{found->id,
                        found->state == rail::RailOperatingState::Active ? rail::RailOperatingState::Suspended : rail::RailOperatingState::Active});
                    else edit = ui::apply_rail_service_edit(rail_network, ui::SetRailTrainsetsEdit{found->id,
                        control == RailTrainsetsUp ? found->assigned_trainsets + 1U : found->assigned_trainsets == 0U ? 0U : found->assigned_trainsets - 1U});
                    notification_feed.push(edit.message, edit.success ? ui::NotificationSeverity::Info : ui::NotificationSeverity::Warning, utility_tick);
                }
                return;
            }
            if (control == MunicipalityPrevious || control == MunicipalityNext) {
                const auto count = parcel_buildings.municipality_aggregates().size();
                if (count != 0U) managed_municipality = control == MunicipalityNext ? (managed_municipality + 1U) % count : (managed_municipality + count - 1U) % count;
                return;
            }
            if (control == NotificationAcknowledge) {
                const auto visible = advisor_notifications.visible(); if (!visible.empty()) (void)advisor_notifications.acknowledge(visible.front()->id); return;
            }
            if (control == NotificationNavigate) {
                const auto visible = advisor_notifications.visible();
                if (!visible.empty()) {
                    const auto& target = visible.front()->signal.target;
                    if (target.screen) player_ui.screen = *target.screen;
                    if (target.data_view) {
                        clear_player_views(); player_ui.screen = ui::UiScreen::City; player_ui.category = ui::BuildCategory::Data; player_ui.tool = ui::PlayerTool::Select;
                        const auto metric = *target.data_view;
                        player_ui.active_option = metric == ui::DataMetric::Congestion || metric == ui::DataMetric::TrafficVolume || metric == ui::DataMetric::Accessibility ? DataTransportation :
                            metric == ui::DataMetric::RailRidership ? DataRail : metric == ui::DataMetric::FreightFlow || metric == ui::DataMetric::FreightBottleneck ? DataFreight :
                            metric >= ui::DataMetric::PowerCoverage && metric <= ui::DataMetric::TelecomStress ? DataUtilities :
                            metric >= ui::DataMetric::FireCoverage ? DataCivic : metric >= ui::DataMetric::Employment && metric <= ui::DataMetric::IndustrialActivity ? DataEconomy : DataDevelopment;
                        if (player_ui.active_option == DataTransportation) { transport_view = true; transport_view_mode = 4U; player_ui.overlay = ui::OverlayKind::Transportation; }
                        else if (player_ui.active_option == DataFreight) { goods_view = true; goods_view_mode = 3U; player_ui.overlay = ui::OverlayKind::Freight; }
                        else if (player_ui.active_option == DataUtilities) player_ui.overlay = ui::OverlayKind::Utilities;
                        else if (player_ui.active_option == DataCivic) { civic_view = true; player_ui.overlay = ui::OverlayKind::Civic; }
                        else if (player_ui.active_option == DataEconomy) player_ui.overlay = ui::OverlayKind::Economy;
                        else { development_view = true; player_ui.overlay = ui::OverlayKind::LandDevelopment; }
                        preview_upload_required = true;
                    }
                }
                return;
            }
            if (control == Roads || control == Rail || control == Zoning || control == Utilities || control == Civic ||
                control == Demolition || control == Data) {
                clear_player_views();
                player_ui.data_panel_open = control == Data;
                player_ui.context_panel_open = control != Data;
                player_ui.screen = ui::UiScreen::City;
                player_ui.category = control == Roads ? ui::BuildCategory::Roads : control == Rail ? ui::BuildCategory::Rail : control == Zoning ? ui::BuildCategory::Zoning :
                    control == Utilities ? ui::BuildCategory::Utilities : control == Civic ? ui::BuildCategory::Civic :
                    control == Demolition ? ui::BuildCategory::Demolition : ui::BuildCategory::Data;
                player_ui.tool = control == Roads ? ui::PlayerTool::Road : control == Rail ? ui::PlayerTool::Rail : control == Zoning ? ui::PlayerTool::Zoning :
                    control == Utilities ? ui::PlayerTool::Utility : control == Civic ? ui::PlayerTool::Civic :
                    control == Demolition ? ui::PlayerTool::Demolition : ui::PlayerTool::Select;
                player_ui.active_option = control == Roads ? RoadLocal : control == Rail ? RailTrack : control == Zoning ? ZoneResidential :
                    control == Utilities ? UtilityWater : control == Civic ? CivicFire :
                    control == Data ? DataDevelopment : CaptureOnly;
                if (control == Roads) { road_tool.set_profile(transport::RoadProfile::Local); active_custom_road.reset(); }
                if (control == Rail) player_ui.overlay = ui::OverlayKind::Rail;
                if (control == Zoning) {
                    zoning_mode = true; zoning_view = true; zoning_type = land_use::ZoningDesignationType::Residential;
                    zoning_tool.set_alignment_mode(land_use::ZoningAlignmentMode::Grid);
                    zoning_tool.set_mode(land_use::ZoningToolMode::Brush);
                    zoning_tool.set_cell_size(1.0);
                    zoning_tool.set_frontage_depth(zoning_frontage_depth);
                }
                if (control == Utilities) { utility_mode = UtilityMode::Water; utility_facility_mode.reset(); player_ui.overlay = ui::OverlayKind::Utilities; }
                if (control == Civic) { civic_placement_mode = true; civic_view = true; civic_service = civic::CivicServiceType::Fire; player_ui.overlay = ui::OverlayKind::Civic; }
                if (control == Data) { development_view = true; player_ui.overlay = ui::OverlayKind::LandDevelopment; }
                if (control == Data) (void)game_session.record_action(game::TutorialAction::DataViewOpened, utility_tick);
                return;
            }
            player_ui.active_option = control;
            player_ui.tool = player_ui.category == ui::BuildCategory::Roads ? ui::PlayerTool::Road :
                player_ui.category == ui::BuildCategory::Rail ? ui::PlayerTool::Rail :
                player_ui.category == ui::BuildCategory::Zoning ? ui::PlayerTool::Zoning :
                player_ui.category == ui::BuildCategory::Utilities ? ui::PlayerTool::Utility :
                player_ui.category == ui::BuildCategory::Civic ? ui::PlayerTool::Civic : ui::PlayerTool::Select;
            if (control == RailTrack || control == RailTrackSingle || control == RailTrackDouble ||
                control == RailTrackElevated || control == RailTrackUnderground || control == RailStation ||
                control == RailStationSurface || control == RailStationElevated || control == RailStationUnderground ||
                control == RailDepot || control == RailService || control == RailServiceRapid) {
                player_ui.overlay = ui::OverlayKind::Rail;
                rail_pending_start.reset();
                rail_pending_start_snap.reset();
                rail_pending_control.reset();
                rail_line_builder.clear();
                rail_line_validation = {};
                rail_line_message.clear();
                rail_line_error = false;
            } else if (control == RoadLocal) { road_tool.set_profile(transport::RoadProfile::Local); active_custom_road.reset(); }
            else if (control == RoadCollector) { road_tool.set_profile(transport::RoadProfile::Collector); active_custom_road.reset(); }
            else if (control == RoadArterial) { road_tool.set_profile(transport::RoadProfile::Arterial); active_custom_road.reset(); }
            else if (control == RoadHighway) { road_tool.set_profile(transport::RoadProfile::Highway); active_custom_road.reset(); }
            else if (control == ZoneResidential || control == ZoneCommercial || control == ZoneIndustrial || control == ZoneOffice ||
                control == ZoneMixed || control == ZoneClear) {
                zoning_mode = true; zoning_view = true; zoning_erase = control == ZoneClear;
                if (control == ZoneResidential) zoning_type = land_use::ZoningDesignationType::Residential;
                else if (control == ZoneCommercial) zoning_type = land_use::ZoningDesignationType::Commercial;
                else if (control == ZoneIndustrial) zoning_type = land_use::ZoningDesignationType::Industrial;
                else if (control == ZoneOffice) zoning_type = land_use::ZoningDesignationType::Office;
                else if (control == ZoneMixed) zoning_type = land_use::ZoningDesignationType::Mixed;
            } else if (control == UtilityWater || control == UtilitySewage || control == UtilityPower) {
                utility_mode = control == UtilityWater ? UtilityMode::Water : control == UtilitySewage ? UtilityMode::Sewage : UtilityMode::Power;
                utility_facility_mode.reset(); pending_utility_node = 0U; player_ui.overlay = ui::OverlayKind::Utilities;
            } else if (control == CivicFire || control == CivicPolice || control == CivicHealthcare || control == CivicEducation) {
                utility_facility_mode.reset(); civic_placement_mode = true; civic_view = true; player_ui.overlay = ui::OverlayKind::Civic;
                civic_service = control == CivicFire ? civic::CivicServiceType::Fire : control == CivicPolice ? civic::CivicServiceType::Police :
                    control == CivicHealthcare ? civic::CivicServiceType::Healthcare : civic::CivicServiceType::Education;
            } else {
                clear_player_views(); player_ui.category = ui::BuildCategory::Data; player_ui.tool = ui::PlayerTool::Select;
                player_ui.data_panel_open = true; player_ui.context_panel_open = false;
                player_ui.active_option = control;
                if (control == DataDevelopment) { development_view = true; player_ui.overlay = ui::OverlayKind::LandDevelopment; }
                else if (control == DataLandValue) { land_value_view = true; land_value_use = land_use::LandValueUse::Residential; player_ui.overlay = ui::OverlayKind::LandDevelopment; }
                else if (control == DataTransportation) { transport_view = true; transport_view_mode = 4U; player_ui.overlay = ui::OverlayKind::Transportation; }
                else if (control == DataRail) { player_ui.overlay = ui::OverlayKind::Rail; }
                else if (control == DataFreight) { goods_view = true; goods_view_mode = 3U; player_ui.overlay = ui::OverlayKind::Freight; }
                else if (control == DataUtilities) { player_ui.overlay = ui::OverlayKind::Utilities; }
                else if (control == DataCivic) { civic_view = true; civic_placement_mode = false; player_ui.overlay = ui::OverlayKind::Civic; }
                else if (control == DataEconomy) { player_ui.overlay = ui::OverlayKind::Economy; }
                if (control == DataDevelopment || control == DataLandValue || control == DataTransportation || control == DataRail ||
                    control == DataFreight || control == DataUtilities || control == DataCivic || control == DataEconomy)
                    (void)game_session.record_action(game::TutorialAction::DataViewOpened, utility_tick);
            }
            preview_upload_required = true;
        };
        compile_routing();
        visual_civic.set_road_network(&routing);
        road_cache.rebuild_geometry(road_source);
        if (road_benchmark_count == 0U) run_assignment();
        core::log(core::LogLevel::Info, "Road: straight uses start/end clicks; simple curve uses start/tangent/end clicks; grid uses corner/width/depth clicks; O one-way; G grade; C cycles geometry; [ raises and ] lowers road elevation; B +6m overpass; T tunnel profile; N terrain profile; / select; Delete remove. Simulation: 1/2/4 speed, Space pause/resume. Mouse wheel zoom; hold WASD to smoothly pan; hold Q/E to rotate; hold R/F to change view angle; right-drag orbit; Z/X yaw. Zoning and road profiles are selected in the UI. Land value: F1/F2/F3/F4 residential/commercial/industrial/mixed heatmap. Civic: F5/F6/F7/F8 Fire/Police/Healthcare/Education heatmap and click-place facility, Delete removes nearest civic facility. Outcomes: F9 Human Capital, F10 Health. Housing: F11 price/rent, F12 vacancy, F13 development pressure, F14 density heatmap. Building development: Insert pressure view, Scroll Lock cycles viability/redevelopment/vacancy/density/construction/condition. Property: F15/F16/F17 commercial rent/vacancy/pressure, F18/F19/F20 industrial rent/vacancy/pressure. Migration: F21 attractiveness, F22 net migration, F23 blocked in-migration, F24 employment access/commute. Transport: PageUp job accessibility; PageDown cycles worker accessibility, commute burden, travel time, traffic flow, congestion, V-C. Goods: Home production, End cycle demand/unmet/freight/logistics/import-export. Terrain: +/- raise/lower; H flatten; J smooth; comma/period radius. Hydrology debug: --hydrology-debug. Utilities: U water line, Y sewage line, M power line, V water source, I power generator, P population, K treatment, Esc road mode.");

        if (save_self_test) {
            const auto city = capture_city_state(); std::string save_error;
            const bool saved = save_manager.save(shipping::SaveSlot::ManualSave, city, {}, &save_error);
            shipping::CitySaveState loaded{}; shipping::SaveLoadReport report{}; const bool loaded_ok = saved && save_manager.load(shipping::SaveSlot::ManualSave, loaded, &report);
            std::string restore_error; const bool restored = loaded_ok && restore_city_state(loaded, &restore_error);
            core::log_format((saved && loaded_ok && restored) ? core::LogLevel::Info : core::LogLevel::Error,
                "City save self-test {}", (saved && loaded_ok && restored) ? "passed" : (save_error + "; " + report.diagnostic + "; " + restore_error));
            renderer.shutdown(); core::shutdown_logging(); return (saved && loaded_ok && restored) ? 0 : 3;
        }

        std::uint32_t rendered_frames = 0;
        graphics::MetroOverviewMesh smoke_metro_overview;
        bool smoke_empty_road_lod_verified = false;
        bool smoke_metro_oversized_verified = false;
        bool smoke_metro_cold_ready = false;
        std::uint32_t smoke_metro_cold_attempts = 0U;
        if (smoke_test) {
            smoke_metro_overview.terrain.vertices.resize(3U);
            smoke_metro_overview.terrain.vertices[0].position[0] = -1.0F;
            smoke_metro_overview.terrain.vertices[1].position[0] = 1.0F;
            smoke_metro_overview.terrain.vertices[2].position[2] = 1.0F;
            smoke_metro_overview.terrain.indices = {0U, 1U, 2U};
            smoke_metro_overview.terrain_visual = {1U, 1U, 1U};
            smoke_metro_overview.overlay.vertices.resize(3U);
            smoke_metro_overview.overlay.indices = {0U, 1U, 2U};
            smoke_metro_overview.overlay.structural_values = {0U, 0U, 0U};
            smoke_metro_overview.bounds = {-1.0, -1.0, 1.0, 1.0};
            smoke_metro_overview.content_hash = 0x53544d4554524f31ULL;
        }
        struct PerfAccumulator {
            double fps = 0.0;
            double cpu_ms = 0.0;
            double gpu_ms = 0.0;
            double sim_ms = 0.0;
            double sim_rail_ms = 0.0;
            double sim_routing_ms = 0.0;
            double sim_economy_ms = 0.0;
            double sim_utility_ms = 0.0;
            double sim_housing_ms = 0.0;
            double sim_goods_ms = 0.0;
            double sim_migration_ms = 0.0;
            double sim_land_use_ms = 0.0;
            double sim_civic_development_ms = 0.0;
            double sim_parcel_projection_ms = 0.0;
            double sim_parcel_updates_ms = 0.0;
            double sim_visual_projection_ms = 0.0;
            double sim_outcomes_finance_ms = 0.0;
            double sim_session_ms = 0.0;
            double draw_calls = 0.0;
            double instance_draws = 0.0;
            double triangles = 0.0;
            double upload_bytes = 0.0;
            double rebuild_count = 0.0;
            double visible_instances = 0.0;
            double resident_instances = 0.0;
            double culled_instances = 0.0;
            double instance_batches = 0.0;
            double terrain_pages = 0.0;
            double road_pages = 0.0;
            double building_pages = 0.0;
            double used_bytes = 0.0;
            double allocated_bytes = 0.0;
            double wall_seconds = 0.0;
            std::uint64_t simulation_ticks = 0U;
            std::uint32_t samples = 0;
            std::vector<double> fps_samples;
        } perf_accumulator;
        struct CabSoakDiagnostics {
            std::uint64_t pose_updates = 0U;
            std::uint64_t lost_pose_ticks = 0U;
            std::uint64_t teleport_count = 0U;
            std::uint64_t instant_reversal_count = 0U;
            double maximum_pose_step_metres = 0.0;
            double maximum_heading_step_degrees = 0.0;
        } cab_soak_diagnostics;
        constexpr double fixed_simulation_tick_seconds = 1.0 / 20.0;
        std::size_t perf_terrain_edit_count = 0U;
        std::size_t perf_terrain_max_changed_pages = 0U;
        std::size_t perf_terrain_changed_samples = 0U;
        auto last_frame_time = std::chrono::steady_clock::now();
        auto last_ui_build_time = std::chrono::steady_clock::time_point::min();
#if defined(METROPLEX_WEB_UI_AVAILABLE)
        auto last_web_ui_snapshot = std::chrono::steady_clock::time_point::min();
        enum class UiScreenshotStage : std::uint8_t {
            Idle,
            AwaitingUi,
            AwaitingCityFrame,
            AwaitingUiPreview
        };
        UiScreenshotStage ui_screenshot_stage = ui_screenshot_path.empty() ?
            UiScreenshotStage::Idle : UiScreenshotStage::AwaitingUi;
        std::filesystem::path ui_screenshot_output = ui_screenshot_path;
        std::filesystem::path ui_screenshot_city_frame;
        std::filesystem::path ui_screenshot_ui_preview;
        const bool ui_screenshot_exit_when_complete = !ui_screenshot_path.empty();
        std::uint32_t ui_screenshot_ready_frames = 0U;
        auto ui_screenshot_armed_at = std::chrono::steady_clock::now();
#endif
        double simulation_accumulator = 0.0;
        double camera_velocity_x = 0.0;
        double camera_velocity_z = 0.0;
        double last_simulation_ms = 0.0;
        struct SimulationFrameDiagnostics {
            std::uint64_t first_tick = 0U;
            std::uint64_t last_tick = 0U;
            bool thread_cpu_sampled = false;
            double thread_cpu_ms = 0.0;
            double rail_ms = 0.0;
            double routing_ms = 0.0;
            double economy_ms = 0.0;
            double utility_ms = 0.0;
            double housing_ms = 0.0;
            double goods_ms = 0.0;
            double migration_ms = 0.0;
            double land_use_ms = 0.0;
            double civic_development_ms = 0.0;
            double parcel_projection_ms = 0.0;
            double parcel_updates_ms = 0.0;
            double visual_projection_ms = 0.0;
            double outcomes_finance_ms = 0.0;
            double session_ms = 0.0;
            std::uint32_t utility_update_calls = 0U;
            std::uint32_t utility_solve_count = 0U;
            std::uint32_t utility_reused_count = 0U;
            std::uint32_t utility_initial_count = 0U;
            std::uint32_t utility_demand_changed_count = 0U;
            std::uint32_t utility_network_changed_count = 0U;
            std::uint32_t utility_cadence_count = 0U;
            std::uint32_t utility_forced_count = 0U;
            double utility_full_solve_ms = 0.0;
            double utility_demand_derivation_ms = 0.0;
            double utility_water_solve_ms = 0.0;
            double utility_sewage_generation_ms = 0.0;
            double utility_sewage_solve_ms = 0.0;
        } frame_simulation_diagnostics{};
        const auto current_thread_cpu_time = []() noexcept -> std::optional<std::uint64_t> {
            FILETIME creation{}, exit{}, kernel{}, user{};
            if (!GetThreadTimes(GetCurrentThread(), &creation, &exit, &kernel, &user)) return std::nullopt;
            ULARGE_INTEGER kernel_value{};
            kernel_value.LowPart = kernel.dwLowDateTime;
            kernel_value.HighPart = kernel.dwHighDateTime;
            ULARGE_INTEGER user_value{};
            user_value.LowPart = user.dwLowDateTime;
            user_value.HighPart = user.dwHighDateTime;
            return kernel_value.QuadPart + user_value.QuadPart;
        };
        struct RenderBenchmarkSample {
            double elapsed_seconds = 0.0;
            double frame_ms = 0.0;
            double fps = 0.0;
            double cpu_ms = 0.0;
            double gpu_ms = 0.0;
            double simulation_ms = 0.0;
            std::size_t simulation_steps = 0U;
            SimulationFrameDiagnostics simulation_diagnostics{};
            std::size_t draw_calls = 0U;
            std::size_t triangles = 0U;
            std::size_t visible_terrain_pages = 0U;
            std::size_t resident_terrain_pages = 0U;
            std::size_t pending_terrain_pages = 0U;
            std::size_t generated = 0U;
            std::size_t rebuilt = 0U;
            std::size_t uploaded = 0U;
            std::size_t upload_bytes = 0U;
            std::size_t visible_water_pages = 0U;
            std::size_t resource_creations = 0U;
            std::size_t resource_creations_terrain = 0U;
            std::size_t resource_creations_water = 0U;
            std::size_t resource_creations_staging = 0U;
            std::size_t resource_creations_ui = 0U;
            std::size_t resource_creations_screenshot = 0U;
            std::size_t resource_creations_other = 0U;
            std::size_t live_default_resources = 0U;
            std::size_t retired_default_resources = 0U;
            std::size_t pooled_default_resources = 0U;
            std::size_t pooled_upload_resources = 0U;
            std::size_t pending_upload_resources = 0U;
            std::size_t in_flight_upload_resources = 0U;
            std::size_t live_default_bytes = 0U;
            std::size_t retired_default_bytes = 0U;
            std::size_t pooled_default_bytes = 0U;
            std::size_t pooled_upload_bytes = 0U;
            std::size_t pending_upload_bytes = 0U;
            std::size_t in_flight_upload_bytes = 0U;
            double wait_for_frame_ms = 0.0;
            double terrain_install_ms = 0.0;
            double streaming_apply_ms = 0.0;
            double streaming_install_ms = 0.0;
            double streaming_evict_ms = 0.0;
            double streaming_publish_ms = 0.0;
            double streaming_metrics_ms = 0.0;
            double terrain_cache_ms = 0.0;
            double water_hydrology_ms = 0.0;
            double overview_ms = 0.0;
            double resource_creation_ms = 0.0;
            double ui_build_ms = 0.0;
            double screenshot_ms = 0.0;
            bool rail_train_active = false;
            std::uint64_t rail_slice_revision = 0U;
            std::uint64_t rail_static_slice_revision = 0U;
            std::uint64_t rail_train_visual_revision = 0U;
            bool rail_mesh_rebuilt = false;
            bool rail_mesh_rebuild_network_changed = false;
            bool rail_mesh_rebuild_bounds_changed = false;
            bool rail_mesh_rebuild_slice_revision_changed = false;
            double rail_mesh_build_ms = 0.0;
            double rail_mesh_append_ms = 0.0;
            double rail_mesh_set_ms = 0.0;
            std::size_t rail_mesh_vertices = 0U;
            std::size_t rail_mesh_indices = 0U;
            std::size_t rail_mesh_upload_bytes = 0U;
            bool rail_train_mesh_rebuilt = false;
            double rail_train_mesh_build_ms = 0.0;
            double rail_train_mesh_set_ms = 0.0;
            std::size_t rail_train_mesh_vertices = 0U;
            std::size_t rail_train_mesh_indices = 0U;
            std::size_t rail_train_mesh_upload_bytes = 0U;
            bool rail_upload_performed = false;
            std::uint64_t rail_upload_revision = 0U;
            std::size_t rail_upload_vertices = 0U;
            std::size_t rail_upload_indices = 0U;
            std::size_t rail_upload_bytes = 0U;
            double rail_upload_ms = 0.0;
            bool rail_train_upload_performed = false;
            std::uint64_t rail_train_upload_revision = 0U;
            std::size_t rail_train_upload_vertices = 0U;
            std::size_t rail_train_upload_indices = 0U;
            std::size_t rail_train_upload_bytes = 0U;
            std::size_t rail_train_upload_capacity_bytes = 0U;
            std::size_t rail_train_upload_resource_creations = 0U;
            double rail_train_upload_ms = 0.0;
            double command_list_close_ms = 0.0;
            double execute_command_lists_ms = 0.0;
            double present_ms = 0.0;
            double queue_signal_ms = 0.0;
            std::size_t lod_switches = 0U;
            std::size_t fallbacks = 0U;
            std::size_t terrain_holes = 0U;
            std::size_t invalid_pages = 0U;
            std::size_t nan_detections = 0U;
            bool invalid = false;
        };
        struct RenderBenchmarkSegment {
            std::string band;
            std::string phase;
            double start = 0.0;
            double end = 0.0;
            std::size_t final_draw_calls = 0U;
            std::size_t final_triangles = 0U;
            bool screenshot_matches_final_frame = false;
            std::vector<RenderBenchmarkSample> samples;
        };
        struct RenderBenchmarkScreenshot {
            std::string band;
            std::string metadata;
            std::uint64_t non_ui_pixel_hash = 0U;
        };
        // Capture frames intentionally do not enter RenderBenchmarkSegment::samples.
        // Keep their synchronous readback and disk-write costs in a separate
        // record so the normal FPS contract stays meaningful and diagnosis
        // remains possible from the same benchmark artifact.
        struct RenderBenchmarkCapture {
            double elapsed_seconds = 0.0;
            double frame_ms = 0.0;
            std::string band;
            std::string phase;
            bool requested = false;
            bool completed = false;
            bool succeeded = false;
            std::size_t readback_resources = 0U;
            std::size_t readback_bytes = 0U;
            double readback_creation_ms = 0.0;
            double fence_wait_ms = 0.0;
            double cpu_readback_ms = 0.0;
            double bmp_write_ms = 0.0;
            double total_ms = 0.0;
        };
        // This is deliberately a black-box probe of the app-level vertical
        // slice: it observes a valid rendered pose only after main's fixed
        // simulation loop has called RailVerticalSliceRuntime::tick().
        struct RenderBenchmarkRailRuntimeProbe {
            bool required = false;
            bool setup_ready = false;
            bool service_operating_seen = false;
            bool train_visible_seen = false;
            bool valid_pose_seen = false;
            bool motion_seen = false;
            bool initial_pose_captured = false;
            std::uint64_t fixed_tick_calls = 0U;
            std::size_t maximum_pose_count = 0U;
            double initial_x = 0.0;
            double initial_z = 0.0;
            double maximum_displacement_metres = 0.0;
            // Populated only once the train has demonstrably left its first
            // station dwell; this supplies a p99/max specific to a moving
            // asset train rather than the static rail fixture.
            std::vector<double> active_motion_frame_times_ms;
        };
        std::vector<RenderBenchmarkSegment> render_benchmark_segments;
        std::vector<RenderBenchmarkScreenshot> render_benchmark_screenshots;
        std::vector<RenderBenchmarkCapture> render_benchmark_captures;
        RenderBenchmarkRailRuntimeProbe benchmark_rail_runtime{};
        benchmark_rail_runtime.required = render_benchmark_rail_fixture.has_value();
        benchmark_rail_runtime.active_motion_frame_times_ms.reserve(65'536U);
        bool correctness_failed = false;
        bool performance_failed = false;
        bool resource_plateau_failed = false;
        double benchmark_world_authority_ready = -1.0;
        double benchmark_first_valid_ground_frame = -1.0;
        double benchmark_steady_ready = -1.0;
        std::size_t benchmark_steady_frames = 0U;
        double benchmark_game_start_seconds = 0.0;
        const auto benchmark_started_at = std::chrono::steady_clock::now();
        constexpr std::size_t benchmark_trace_max_lines = 20'000U;
        constexpr std::size_t benchmark_trace_max_bytes = 16U * 1024U * 1024U;
        std::vector<std::string> benchmark_trace_lines;
        benchmark_trace_lines.reserve(4096U);
        std::size_t benchmark_trace_bytes = 0U;
        const auto append_benchmark_trace = [&](std::string line) {
            const auto stored_bytes = line.size() + 1U;
            if (benchmark_trace_lines.size() >= benchmark_trace_max_lines ||
                stored_bytes > benchmark_trace_max_bytes -
                    std::min(benchmark_trace_bytes, benchmark_trace_max_bytes)) {
                correctness_failed = true;
                return false;
            }
            benchmark_trace_bytes += stored_bytes;
            benchmark_trace_lines.push_back(std::move(line));
            return true;
        };
        constexpr double benchmark_rail_motion_threshold_metres = 0.25;
        const auto sample_benchmark_rail_runtime = [&] {
            if (!benchmark_rail_runtime.required) return;
            const auto service = std::find_if(rail_network.services().begin(),
                rail_network.services().end(), [&](const rail::RailService& value) {
                    return value.id == render_benchmark_rail_fixture->service_id;
                });
            const bool service_operating = service != rail_network.services().end() &&
                service->state == rail::RailOperatingState::Active &&
                service->assigned_trainsets == render_benchmark_rail_fixture->active_trainsets &&
                rail_network.depot_has_physical_connection(
                    render_benchmark_rail_fixture->depot_id);
            benchmark_rail_runtime.service_operating_seen =
                benchmark_rail_runtime.service_operating_seen || service_operating;
            benchmark_rail_runtime.train_visible_seen =
                benchmark_rail_runtime.train_visible_seen || rail_vertical_slice.train_visible();
            const auto poses = rail_vertical_slice.train_poses();
            benchmark_rail_runtime.maximum_pose_count = std::max(
                benchmark_rail_runtime.maximum_pose_count, poses.size());
            bool valid_pose = false;
            for (const auto& pose : poses) {
                if (!pose.valid) continue;
                valid_pose = true;
                if (!benchmark_rail_runtime.initial_pose_captured) {
                    benchmark_rail_runtime.initial_pose_captured = true;
                    benchmark_rail_runtime.initial_x = pose.x;
                    benchmark_rail_runtime.initial_z = pose.z;
                }
                const double displacement = std::hypot(
                    pose.x - benchmark_rail_runtime.initial_x,
                    pose.z - benchmark_rail_runtime.initial_z);
                benchmark_rail_runtime.maximum_displacement_metres = std::max(
                    benchmark_rail_runtime.maximum_displacement_metres, displacement);
            }
            benchmark_rail_runtime.valid_pose_seen =
                benchmark_rail_runtime.valid_pose_seen || valid_pose;
            benchmark_rail_runtime.motion_seen = benchmark_rail_runtime.motion_seen ||
                benchmark_rail_runtime.maximum_displacement_metres >
                    benchmark_rail_motion_threshold_metres;
            benchmark_rail_runtime.setup_ready = benchmark_rail_runtime.setup_ready ||
                (service_operating && rail_vertical_slice.train_loaded() &&
                    rail_vertical_slice.train_visible() && valid_pose && !poses.empty());
        };
        sample_benchmark_rail_runtime();
        constexpr double benchmark_camera_pan_distance = 180.0;
        constexpr double benchmark_camera_moving_seconds = 5.0;
        constexpr double benchmark_camera_pan_speed =
            benchmark_camera_pan_distance / benchmark_camera_moving_seconds;
        constexpr double benchmark_warmup_pan_speed = 60.0;
        constexpr double benchmark_camera_warmup_seconds =
            2.0 * benchmark_camera_pan_distance / benchmark_warmup_pan_speed;
        constexpr double benchmark_band_segment_seconds = 8.0;
        constexpr std::size_t benchmark_camera_band_count = 5U;
        constexpr double benchmark_camera_end_seconds = benchmark_camera_warmup_seconds +
            benchmark_band_segment_seconds * static_cast<double>(benchmark_camera_band_count);
#if defined(NDEBUG)
        constexpr std::string_view benchmark_build_configuration = "Release";
#else
        constexpr std::string_view benchmark_build_configuration = "Debug";
#endif
        const auto benchmark_write_results = [&] {
            const std::filesystem::path json_path = benchmark_output_dir / "render_benchmark.json";
            const std::filesystem::path csv_path = benchmark_output_dir / "render_benchmark.csv";
            std::error_code output_error;
            std::filesystem::create_directories(json_path.parent_path(), output_error);
            constexpr std::array<std::pair<std::string_view, std::string_view>, 14U> expected_segments{{
                {"CLOSE", "moving"}, {"CLOSE", "stopped"},
                {"BLOCK", "zoom_transition"}, {"BLOCK", "moving"}, {"BLOCK", "stopped"},
                {"DISTRICT", "zoom_transition"}, {"DISTRICT", "moving"}, {"DISTRICT", "stopped"},
                {"CITY", "zoom_transition"}, {"CITY", "moving"}, {"CITY", "stopped"},
                {"METROPOLITAN", "zoom_transition"}, {"METROPOLITAN", "moving"},
                {"METROPOLITAN", "stopped"}}};
            if (render_benchmark_segments.size() != expected_segments.size()) {
                correctness_failed = true;
            } else {
                for (std::size_t index = 0U; index < expected_segments.size(); ++index) {
                    const auto& segment = render_benchmark_segments[index];
                    const auto& expected = expected_segments[index];
                    if (segment.band != expected.first || segment.phase != expected.second || segment.samples.empty()) {
                        correctness_failed = true;
                    }
                }
            }
            std::unordered_set<std::uint64_t> non_ui_hashes;
            for (const auto& screenshot : render_benchmark_screenshots) {
                non_ui_hashes.insert(screenshot.non_ui_pixel_hash);
            }
            if (render_benchmark_screenshots.size() != 5U || non_ui_hashes.size() != 5U ||
                non_ui_hashes.contains(0U)) correctness_failed = true;
            sample_benchmark_rail_runtime();
            const auto active_rail_service = benchmark_rail_runtime.required ?
                std::find_if(rail_network.services().begin(), rail_network.services().end(),
                    [&](const rail::RailService& value) {
                        return value.id == render_benchmark_rail_fixture->service_id;
                    }) : rail_network.services().end();
            const bool active_rail_service_current = !benchmark_rail_runtime.required ||
                (active_rail_service != rail_network.services().end() &&
                    active_rail_service->state == rail::RailOperatingState::Active &&
                    active_rail_service->assigned_trainsets ==
                        render_benchmark_rail_fixture->active_trainsets &&
                    rail_network.depot_has_physical_connection(
                        render_benchmark_rail_fixture->depot_id));
            const auto active_rail_poses = rail_vertical_slice.train_poses();
            const bool active_rail_pose_current = !benchmark_rail_runtime.required ||
                (rail_vertical_slice.train_visible() && std::any_of(
                    active_rail_poses.begin(), active_rail_poses.end(),
                    [](const rail::RailVehiclePose& pose) { return pose.valid; }));
            const bool rail_runtime_verification_failed = benchmark_rail_runtime.required &&
                (!benchmark_rail_runtime.setup_ready ||
                    !benchmark_rail_runtime.service_operating_seen ||
                    !benchmark_rail_runtime.train_visible_seen ||
                    !benchmark_rail_runtime.valid_pose_seen ||
                    !benchmark_rail_runtime.motion_seen ||
                    benchmark_rail_runtime.fixed_tick_calls == 0U ||
                    benchmark_rail_runtime.maximum_pose_count !=
                        render_benchmark_rail_fixture->active_trainsets ||
                    benchmark_rail_runtime.active_motion_frame_times_ms.empty() ||
                    !active_rail_service_current || !active_rail_pose_current);
            if (rail_runtime_verification_failed) correctness_failed = true;

            std::size_t measured_frame_count = 0U;
            double measured_frame_max_ms = 0.0;
            for (const auto& segment : render_benchmark_segments) {
                for (const auto& sample : segment.samples) {
                    ++measured_frame_count;
                    measured_frame_max_ms = std::max(measured_frame_max_ms, sample.frame_ms);
                }
            }
            const bool absolute_60fps_verified = measured_frame_count != 0U &&
                measured_frame_max_ms <= 16.67;
            std::size_t capture_request_count = 0U;
            std::size_t capture_completion_count = 0U;
            std::size_t capture_success_count = 0U;
            std::size_t capture_readback_resources = 0U;
            std::size_t capture_readback_bytes = 0U;
            double capture_readback_creation_ms = 0.0;
            double capture_fence_wait_ms = 0.0;
            double capture_cpu_readback_ms = 0.0;
            double capture_bmp_write_ms = 0.0;
            double capture_total_ms = 0.0;
            std::vector<double> capture_frame_times;
            capture_frame_times.reserve(render_benchmark_captures.size());
            for (const auto& capture : render_benchmark_captures) {
                capture_request_count += capture.requested ? 1U : 0U;
                capture_completion_count += capture.completed ? 1U : 0U;
                capture_success_count += capture.succeeded ? 1U : 0U;
                capture_readback_resources += capture.readback_resources;
                capture_readback_bytes += capture.readback_bytes;
                capture_readback_creation_ms += capture.readback_creation_ms;
                capture_fence_wait_ms += capture.fence_wait_ms;
                capture_cpu_readback_ms += capture.cpu_readback_ms;
                capture_bmp_write_ms += capture.bmp_write_ms;
                capture_total_ms += capture.total_ms;
                capture_frame_times.push_back(capture.frame_ms);
            }
            std::sort(capture_frame_times.begin(), capture_frame_times.end());
            const auto capture_p99_index = capture_frame_times.empty() ? 0U :
                static_cast<std::size_t>(0.99 *
                    static_cast<double>(capture_frame_times.size() - 1U));
            const double capture_frame_p99_ms = capture_frame_times.empty() ? 0.0 :
                capture_frame_times[capture_p99_index];
            const double capture_frame_max_ms = capture_frame_times.empty() ? 0.0 :
                capture_frame_times.back();
            auto active_motion_frame_times = benchmark_rail_runtime.active_motion_frame_times_ms;
            std::sort(active_motion_frame_times.begin(), active_motion_frame_times.end());
            const auto active_motion_p99_index = active_motion_frame_times.empty() ? 0U :
                static_cast<std::size_t>(0.99 *
                    static_cast<double>(active_motion_frame_times.size() - 1U));
            const double active_motion_p99_ms = active_motion_frame_times.empty() ? 0.0 :
                active_motion_frame_times[active_motion_p99_index];
            const double active_motion_max_ms = active_motion_frame_times.empty() ? 0.0 :
                active_motion_frame_times.back();
            const auto trace_path = benchmark_output_dir / "render_benchmark_trace.jsonl";
            std::ofstream trace(trace_path, std::ios::trunc);
            if (!trace) {
                correctness_failed = true;
                core::log_format(core::LogLevel::Error,
                    "Render benchmark could not open trace output {}", trace_path.string());
            } else {
                for (const auto& line : benchmark_trace_lines) trace << line << '\n';
                trace.flush();
                if (!trace) {
                    correctness_failed = true;
                    core::log_format(core::LogLevel::Error,
                        "Render benchmark could not write trace output {}", trace_path.string());
                }
            }
            std::ofstream json(json_path, std::ios::trunc);
            std::ofstream csv(csv_path, std::ios::trunc);
            csv << "scenario,zoom_band,phase,start_seconds,end_seconds,fps,frame_time_p50_ms,frame_time_p95_ms,frame_time_p99_ms,frame_time_max_ms,cpu_submission_ms,gpu_frame_ms,simulation_ms,draw_calls,triangles,visible_terrain_pages,resident_terrain_pages,pending_terrain_pages,terrain_pages_generated,terrain_pages_rebuilt,terrain_pages_uploaded,terrain_upload_bytes,visible_water_pages,resource_creations,lod_switches,fallbacks,terrain_holes,invalid_pages,nan_detections,live_default_resources,retired_default_resources,pooled_default_resources,pooled_upload_resources,pending_upload_resources,in_flight_upload_resources,live_default_bytes,retired_default_bytes,pooled_default_bytes,pooled_upload_bytes,pending_upload_bytes,in_flight_upload_bytes\n";
            const auto total_resource_count = [](const RenderBenchmarkSample& sample) {
                return sample.live_default_resources + sample.retired_default_resources +
                    sample.pooled_default_resources + sample.pooled_upload_resources +
                    sample.pending_upload_resources + sample.in_flight_upload_resources;
            };
            const auto total_resource_bytes = [](const RenderBenchmarkSample& sample) {
                return sample.live_default_bytes + sample.retired_default_bytes +
                    sample.pooled_default_bytes + sample.pooled_upload_bytes +
                    sample.pending_upload_bytes + sample.in_flight_upload_bytes;
            };
            constexpr std::size_t maximum_bounded_buffer_resources = 2048U;
            constexpr std::size_t maximum_bounded_buffer_bytes = 512U * 1024U * 1024U;
            for (const auto& segment : render_benchmark_segments) {
                std::vector<double> frame_times;
                for (const auto& sample : segment.samples) frame_times.push_back(sample.frame_ms);
                std::sort(frame_times.begin(), frame_times.end());
                const auto p99_index = frame_times.empty() ? 0U : static_cast<std::size_t>(0.99 * static_cast<double>(frame_times.size() - 1U));
                const double p99 = frame_times.empty() ? 0.0 : frame_times[p99_index];
                const double max_frame = frame_times.empty() ? 0.0 : frame_times.back();
                if (p99 > 16.67 || (segment.phase == "zoom_transition" && max_frame > 33.3)) performance_failed = true;
                for (const auto& sample : segment.samples) {
                    if (total_resource_count(sample) > maximum_bounded_buffer_resources ||
                        total_resource_bytes(sample) > maximum_bounded_buffer_bytes) {
                        resource_plateau_failed = true;
                    }
                }
                if (segment.phase == "stopped" && segment.samples.size() >= 8U) {
                    const double plateau_cutoff_seconds =
                        segment.start + (segment.end - segment.start) * 0.75;
                    for (auto sample = segment.samples.begin(); sample != segment.samples.end(); ++sample) {
                        if (sample->elapsed_seconds < plateau_cutoff_seconds) continue;
                        const auto after_ui_creations = sample->resource_creations >
                            sample->resource_creations_ui ?
                            sample->resource_creations - sample->resource_creations_ui : 0U;
                        const auto non_ui_creations = after_ui_creations >
                            sample->resource_creations_screenshot ?
                            after_ui_creations - sample->resource_creations_screenshot : 0U;
                        if (non_ui_creations != 0U) resource_plateau_failed = true;
                    }
                }
            }
            if (resource_plateau_failed) correctness_failed = true;
            json << "{\n  \"scenario\": \"fixed_renderer\",\n  \"width\": 1920,\n  \"height\": 1080,\n  \"vsync\": false,\n  \"graphics_preset\": \"Medium\",\n  \"road_density\": \"" << fixed_road_density_name(fixed_road_density) << "\",\n  \"build_configuration\": \"" << benchmark_build_configuration
                << "\",\n  \"adapter\": {\"name\":\"" << json_escape(renderer.adapter_name())
                << "\",\"driver_version\":\"" << json_escape(renderer.adapter_driver_version())
                << "\",\"vendor_id\":" << renderer.adapter_vendor_id()
                << ",\"device_id\":" << renderer.adapter_device_id()
                << ",\"dedicated_video_memory_bytes\":" << renderer.adapter_dedicated_video_memory() << "},\n"
                << "  \"correctness_failed\": " << (correctness_failed ? "true" : "false") << ",\n  \"performance_failed\": " << (performance_failed ? "true" : "false") << ",\n  \"resource_plateau_failed\": " << (resource_plateau_failed ? "true" : "false") << ",\n  \"startup_seconds\": " << std::chrono::duration<double>(benchmark_started_at - benchmark_started_at).count() << ",\n  \"new_game_start_seconds\": " << benchmark_game_start_seconds << ",\n  \"world_authority_ready_seconds\": " << benchmark_world_authority_ready << ",\n  \"first_valid_ground_frame_seconds\": " << benchmark_first_valid_ground_frame << ",\n  \"steady_ready_seconds\": " << benchmark_steady_ready << ",\n  \"terrain_fixture\": \"" << terrain_fixture_name(terrain_heightfield.config().fixture) << "\",\n  \"seed\": " << terrain_config.seed
                << ",\n  \"frame_budget_contract\": {\"target_fps\":60,\"legacy_p99_frame_time_budget_ms\":16.67,\"legacy_zoom_transition_max_frame_time_budget_ms\":33.3,\"observed_max_frame_time_ms\":" << measured_frame_max_ms
                << ",\"measured_frame_count\":" << measured_frame_count
                << ",\"capture_frame_count_excluded\":" << render_benchmark_captures.size()
                << ",\"capture_frames_excluded_from_percentiles\":true"
                << ",\"absolute_60fps_verified\":" << (absolute_60fps_verified ? "true" : "false") << "},\n"
                << "  \"rail_runtime\": {\"fixture_active\":" << (benchmark_rail_runtime.required ? "true" : "false")
                << ",\"service_id\":" << (render_benchmark_rail_fixture ? render_benchmark_rail_fixture->service_id : 0U)
                << ",\"expected_trainsets\":" << (render_benchmark_rail_fixture ? render_benchmark_rail_fixture->active_trainsets : 0U)
                << ",\"setup_ready\":" << (benchmark_rail_runtime.setup_ready ? "true" : "false")
                << ",\"service_operating_seen\":" << (benchmark_rail_runtime.service_operating_seen ? "true" : "false")
                << ",\"train_visible_seen\":" << (benchmark_rail_runtime.train_visible_seen ? "true" : "false")
                << ",\"valid_pose_seen\":" << (benchmark_rail_runtime.valid_pose_seen ? "true" : "false")
                << ",\"motion_seen\":" << (benchmark_rail_runtime.motion_seen ? "true" : "false")
                << ",\"fixed_tick_calls\":" << benchmark_rail_runtime.fixed_tick_calls
                << ",\"maximum_pose_count\":" << benchmark_rail_runtime.maximum_pose_count
                << ",\"motion_threshold_metres\":" << benchmark_rail_motion_threshold_metres
                << ",\"maximum_displacement_metres\":" << benchmark_rail_runtime.maximum_displacement_metres
                << ",\"active_motion_sample_count\":" << active_motion_frame_times.size()
                << ",\"active_motion_frame_time_p99_ms\":" << active_motion_p99_ms
                << ",\"active_motion_frame_time_max_ms\":" << active_motion_max_ms
                << ",\"active_motion_p99_within_60fps\":" <<
                    (!active_motion_frame_times.empty() && active_motion_p99_ms <= 16.67 ? "true" : "false")
                << ",\"verification_failed\":" << (rail_runtime_verification_failed ? "true" : "false") << "},\n"
                << "  \"capture_metrics\": {\"capture_frame_count\":" << render_benchmark_captures.size()
                << ",\"request_count\":" << capture_request_count
                << ",\"completion_count\":" << capture_completion_count
                << ",\"success_count\":" << capture_success_count
                << ",\"readback_resources\":" << capture_readback_resources
                << ",\"readback_bytes\":" << capture_readback_bytes
                << ",\"readback_creation_ms\":" << capture_readback_creation_ms
                << ",\"fence_wait_ms\":" << capture_fence_wait_ms
                << ",\"cpu_readback_ms\":" << capture_cpu_readback_ms
                << ",\"bmp_write_ms\":" << capture_bmp_write_ms
                << ",\"total_ms\":" << capture_total_ms
                << ",\"frame_time_p99_ms\":" << capture_frame_p99_ms
                << ",\"frame_time_max_ms\":" << capture_frame_max_ms
                << ",\"excluded_from_normal_frame_statistics\":true},\n"
                << "  \"segments\": [\n";
            const auto percentile = [](std::vector<double> values, double p) {
                if (values.empty()) return 0.0;
                std::sort(values.begin(), values.end());
                const auto index = static_cast<std::size_t>(p * static_cast<double>(values.size() - 1U));
                return values[index];
            };
            const auto timing_fields = [](std::string_view name, const std::vector<RenderBenchmarkSample>& samples,
                                          auto getter) {
                std::size_t active = 0U;
                double total = 0.0;
                double maximum = 0.0;
                for (const auto& sample : samples) {
                    const double value = getter(sample);
                    if (value > 0.0) {
                        ++active;
                        total += value;
                        maximum = std::max(maximum, value);
                    }
                }
                const double mean = active == 0U ? 0.0 : total / static_cast<double>(active);
                return std::format(",\"{}_active_frames\":{},\"{}_total_ms\":{},\"{}_mean_active_ms\":{},\"{}_max_ms\":{}",
                    name, active, name, total, name, mean, name, maximum);
            };
            for (std::size_t index = 0U; index < render_benchmark_segments.size(); ++index) {
                const auto& segment = render_benchmark_segments[index];
                std::vector<double> frame_times;
                double cpu = 0.0, gpu = 0.0, simulation = 0.0;
                std::size_t draws = 0U, triangles = 0U, visible = 0U, resident = 0U, pending = 0U;
                std::size_t generated = 0U, rebuilt = 0U, uploaded = 0U, bytes = 0U, water = 0U, resources = 0U, resource_terrain = 0U, resource_water = 0U, resource_staging = 0U, resource_ui = 0U, resource_screenshot = 0U, resource_other = 0U, lod = 0U;
                std::size_t fallbacks = 0U, terrain_holes = 0U, invalid_pages = 0U, nan_detections = 0U;
                std::size_t live_default = 0U, retired_default = 0U, pooled_default = 0U, pooled_upload = 0U;
                std::size_t pending_upload = 0U, in_flight_upload = 0U;
                std::size_t live_default_bytes = 0U, retired_default_bytes = 0U;
                std::size_t pooled_default_bytes = 0U, pooled_upload_bytes = 0U;
                std::size_t pending_upload_bytes = 0U, in_flight_upload_bytes = 0U;
                std::size_t simulation_steps_total = 0U;
                std::size_t rail_train_active_frames = 0U;
                std::size_t rail_mesh_rebuilds = 0U;
                std::size_t rail_mesh_rebuild_network_changed = 0U;
                std::size_t rail_mesh_rebuild_bounds_changed = 0U;
                std::size_t rail_mesh_rebuild_slice_revision_changed = 0U;
                std::size_t rail_mesh_vertices_max = 0U;
                std::size_t rail_mesh_indices_max = 0U;
                std::size_t rail_mesh_upload_bytes_total = 0U;
                std::size_t rail_static_rebuilds_during_motion = 0U;
                std::size_t rail_upload_events = 0U;
                std::size_t rail_static_upload_events_during_motion = 0U;
                std::size_t rail_upload_vertices_max = 0U;
                std::size_t rail_upload_indices_max = 0U;
                std::size_t rail_upload_bytes_total = 0U;
                std::size_t rail_train_mesh_rebuilds = 0U;
                std::size_t rail_train_mesh_vertices_max = 0U;
                std::size_t rail_train_mesh_indices_max = 0U;
                std::size_t rail_train_mesh_upload_bytes_total = 0U;
                std::size_t rail_train_upload_events = 0U;
                std::size_t rail_train_upload_vertices_max = 0U;
                std::size_t rail_train_upload_indices_max = 0U;
                std::size_t rail_train_upload_bytes_total = 0U;
                std::size_t rail_train_upload_capacity_bytes_max = 0U;
                std::size_t rail_train_upload_resource_creations = 0U;
                std::uint64_t rail_slice_revision_max = 0U;
                std::uint64_t rail_static_slice_revision_max = 0U;
                std::uint64_t rail_train_visual_revision_max = 0U;
                std::uint64_t rail_upload_revision_max = 0U;
                std::uint64_t rail_train_upload_revision_max = 0U;
                std::size_t maximum_total_buffer_resources = 0U;
                std::size_t maximum_total_buffer_bytes = 0U;
                std::size_t plateau_samples_checked = 0U;
                std::size_t plateau_creation_frames = 0U;
                std::size_t plateau_non_ui_creations = 0U;
                double wait_for_frame = 0.0, terrain_install = 0.0, streaming_apply = 0.0,
                    streaming_install = 0.0, streaming_evict = 0.0, streaming_publish = 0.0,
                    streaming_metrics = 0.0, terrain_cache = 0.0, water_hydrology = 0.0,
                    overview = 0.0, resource_creation = 0.0, ui_build = 0.0, screenshot = 0.0;
                for (std::size_t sample_index = 0U; sample_index < segment.samples.size(); ++sample_index) {
                    const auto& sample = segment.samples[sample_index];
                    frame_times.push_back(sample.frame_ms); cpu += sample.cpu_ms; gpu += sample.gpu_ms; simulation += sample.simulation_ms;
                    simulation_steps_total += sample.simulation_steps;
                    draws += sample.draw_calls; triangles += sample.triangles; visible += sample.visible_terrain_pages; resident += sample.resident_terrain_pages; pending += sample.pending_terrain_pages;
                    generated += sample.generated; rebuilt += sample.rebuilt;
                    uploaded += sample.uploaded; bytes += sample.upload_bytes; water += sample.visible_water_pages;
                    resources += sample.resource_creations; lod += sample.lod_switches;
                    resource_terrain += sample.resource_creations_terrain; resource_water += sample.resource_creations_water; resource_staging += sample.resource_creations_staging; resource_ui += sample.resource_creations_ui; resource_screenshot += sample.resource_creations_screenshot; resource_other += sample.resource_creations_other;
                    wait_for_frame += sample.wait_for_frame_ms; terrain_install += sample.terrain_install_ms;
                    streaming_apply += sample.streaming_apply_ms; streaming_install += sample.streaming_install_ms;
                    streaming_evict += sample.streaming_evict_ms; streaming_publish += sample.streaming_publish_ms;
                    streaming_metrics += sample.streaming_metrics_ms; terrain_cache += sample.terrain_cache_ms;
                    water_hydrology += sample.water_hydrology_ms; overview += sample.overview_ms;
                    resource_creation += sample.resource_creation_ms; ui_build += sample.ui_build_ms;
                    screenshot += sample.screenshot_ms;
                    fallbacks += sample.fallbacks; terrain_holes += sample.terrain_holes;
                    invalid_pages += sample.invalid_pages; nan_detections += sample.nan_detections;
                    live_default += sample.live_default_resources; retired_default += sample.retired_default_resources;
                    pooled_default += sample.pooled_default_resources; pooled_upload += sample.pooled_upload_resources;
                    pending_upload += sample.pending_upload_resources;
                    in_flight_upload += sample.in_flight_upload_resources;
                    live_default_bytes += sample.live_default_bytes;
                    retired_default_bytes += sample.retired_default_bytes;
                    pooled_default_bytes += sample.pooled_default_bytes; pooled_upload_bytes += sample.pooled_upload_bytes;
                    pending_upload_bytes += sample.pending_upload_bytes;
                    in_flight_upload_bytes += sample.in_flight_upload_bytes;
                    rail_train_active_frames += sample.rail_train_active ? 1U : 0U;
                    rail_slice_revision_max = std::max(rail_slice_revision_max, sample.rail_slice_revision);
                    rail_static_slice_revision_max = std::max(rail_static_slice_revision_max,
                        sample.rail_static_slice_revision);
                    rail_train_visual_revision_max = std::max(rail_train_visual_revision_max,
                        sample.rail_train_visual_revision);
                    rail_mesh_rebuilds += sample.rail_mesh_rebuilt ? 1U : 0U;
                    rail_mesh_rebuild_network_changed += sample.rail_mesh_rebuild_network_changed ? 1U : 0U;
                    rail_mesh_rebuild_bounds_changed += sample.rail_mesh_rebuild_bounds_changed ? 1U : 0U;
                    rail_mesh_rebuild_slice_revision_changed += sample.rail_mesh_rebuild_slice_revision_changed ? 1U : 0U;
                    rail_mesh_vertices_max = std::max(rail_mesh_vertices_max, sample.rail_mesh_vertices);
                    rail_mesh_indices_max = std::max(rail_mesh_indices_max, sample.rail_mesh_indices);
                    rail_mesh_upload_bytes_total += sample.rail_mesh_upload_bytes;
                    rail_upload_events += sample.rail_upload_performed ? 1U : 0U;
                    if (sample.rail_train_active) {
                        rail_static_rebuilds_during_motion += sample.rail_mesh_rebuilt ? 1U : 0U;
                        rail_static_upload_events_during_motion +=
                            sample.rail_upload_performed ? 1U : 0U;
                    }
                    rail_upload_revision_max = std::max(rail_upload_revision_max, sample.rail_upload_revision);
                    rail_upload_vertices_max = std::max(rail_upload_vertices_max, sample.rail_upload_vertices);
                    rail_upload_indices_max = std::max(rail_upload_indices_max, sample.rail_upload_indices);
                    rail_upload_bytes_total += sample.rail_upload_bytes;
                    rail_train_mesh_rebuilds += sample.rail_train_mesh_rebuilt ? 1U : 0U;
                    rail_train_mesh_vertices_max = std::max(rail_train_mesh_vertices_max,
                        sample.rail_train_mesh_vertices);
                    rail_train_mesh_indices_max = std::max(rail_train_mesh_indices_max,
                        sample.rail_train_mesh_indices);
                    rail_train_mesh_upload_bytes_total += sample.rail_train_mesh_upload_bytes;
                    rail_train_upload_events += sample.rail_train_upload_performed ? 1U : 0U;
                    rail_train_upload_revision_max = std::max(rail_train_upload_revision_max,
                        sample.rail_train_upload_revision);
                    rail_train_upload_vertices_max = std::max(rail_train_upload_vertices_max,
                        sample.rail_train_upload_vertices);
                    rail_train_upload_indices_max = std::max(rail_train_upload_indices_max,
                        sample.rail_train_upload_indices);
                    rail_train_upload_bytes_total += sample.rail_train_upload_bytes;
                    rail_train_upload_capacity_bytes_max = std::max(
                        rail_train_upload_capacity_bytes_max,
                        sample.rail_train_upload_capacity_bytes);
                    rail_train_upload_resource_creations +=
                        sample.rail_train_upload_resource_creations;
                    maximum_total_buffer_resources = std::max(
                        maximum_total_buffer_resources, total_resource_count(sample));
                    maximum_total_buffer_bytes = std::max(
                        maximum_total_buffer_bytes, total_resource_bytes(sample));
                    if (segment.phase == "stopped" &&
                        segment.samples.size() >= 8U &&
                        sample.elapsed_seconds >= segment.start + (segment.end - segment.start) * 0.75) {
                        ++plateau_samples_checked;
                        const auto after_ui_creations = sample.resource_creations >
                            sample.resource_creations_ui ?
                            sample.resource_creations - sample.resource_creations_ui : 0U;
                        const auto non_ui_creations = after_ui_creations >
                            sample.resource_creations_screenshot ?
                            after_ui_creations - sample.resource_creations_screenshot : 0U;
                        if (non_ui_creations != 0U) {
                            ++plateau_creation_frames;
                            plateau_non_ui_creations += non_ui_creations;
                        }
                    }
                }
                const auto count = std::max<std::size_t>(1U, segment.samples.size());
                const auto avg = [count](std::size_t value) { return static_cast<double>(value) / static_cast<double>(count); };
                const auto avg_double = [count](double value) { return value / static_cast<double>(count); };
                const auto simulation_counter_total = [&segment](auto accessor) {
                    return std::accumulate(segment.samples.begin(), segment.samples.end(), std::uint64_t{0U},
                        [&](std::uint64_t total, const RenderBenchmarkSample& sample) {
                            return total + static_cast<std::uint64_t>(accessor(sample.simulation_diagnostics));
                        });
                };
                const double elapsed_seconds = std::accumulate(frame_times.begin(), frame_times.end(), 0.0) / 1000.0;
                const double fps = frame_times.empty() || elapsed_seconds <= 0.0 ? 0.0 : static_cast<double>(frame_times.size()) / elapsed_seconds;
                const double p50 = percentile(frame_times, 0.50), p95 = percentile(frame_times, 0.95), p99 = percentile(frame_times, 0.99);
                const double duration = std::max(0.0, segment.end - segment.start);
                const double max_frame = frame_times.empty() ? 0.0 : *std::max_element(frame_times.begin(), frame_times.end());
                if (p99 > 16.67 || (segment.phase == "zoom_transition" && max_frame > 33.3)) performance_failed = true;
                json << "    {\"zoom_band\":\"" << segment.band << "\",\"phase\":\"" << segment.phase << "\",\"start_seconds\":" << segment.start << ",\"end_seconds\":" << segment.end << ",\"duration_seconds\":" << duration << ",\"sample_count\":" << segment.samples.size()
                    << ",\"fps\":" << fps << ",\"frame_time_p50_ms\":" << p50 << ",\"frame_time_p95_ms\":" << p95 << ",\"frame_time_p99_ms\":" << p99 << ",\"frame_time_max_ms\":" << (frame_times.empty() ? 0.0 : *std::max_element(frame_times.begin(), frame_times.end()))
                    << ",\"cpu_submission_ms\":" << avg_double(cpu) << ",\"gpu_frame_ms\":" << avg_double(gpu) << ",\"simulation_ms\":" << avg_double(simulation) << ",\"simulation_steps_total\":" << simulation_steps_total << ",\"simulation_steps_mean\":" << avg(simulation_steps_total) << ",\"draw_calls\":" << avg(draws) << ",\"triangles\":" << avg(triangles)
                    << ",\"final_frame_draw_calls\":" << segment.final_draw_calls << ",\"final_frame_triangles\":" << segment.final_triangles << ",\"screenshot_matches_final_frame\":" << (segment.screenshot_matches_final_frame ? "true" : "false")
                    << ",\"wait_for_frame_ms\":" << avg_double(wait_for_frame) << ",\"terrain_install_ms\":" << avg_double(terrain_install)
                    << ",\"streaming_apply_ms\":" << avg_double(streaming_apply)
                    << ",\"streaming_install_ms\":" << avg_double(streaming_install)
                    << ",\"streaming_evict_ms\":" << avg_double(streaming_evict)
                    << ",\"streaming_publish_ms\":" << avg_double(streaming_publish)
                    << ",\"streaming_metrics_ms\":" << avg_double(streaming_metrics)
                    << ",\"terrain_cache_ms\":" << avg_double(terrain_cache) << ",\"water_hydrology_ms\":" << avg_double(water_hydrology) << ",\"overview_build_upload_ms\":" << avg_double(overview) << ",\"resource_creation_ms\":" << avg_double(resource_creation) << ",\"ui_build_ms\":" << avg_double(ui_build) << ",\"screenshot_ms\":" << avg_double(screenshot)
                    << timing_fields("wait_for_frame", segment.samples, [](const auto& sample) { return sample.wait_for_frame_ms; })
                    << timing_fields("terrain_install", segment.samples, [](const auto& sample) { return sample.terrain_install_ms; })
                    << timing_fields("streaming_apply", segment.samples, [](const auto& sample) { return sample.streaming_apply_ms; })
                    << timing_fields("streaming_install", segment.samples, [](const auto& sample) { return sample.streaming_install_ms; })
                    << timing_fields("streaming_evict", segment.samples, [](const auto& sample) { return sample.streaming_evict_ms; })
                    << timing_fields("streaming_publish", segment.samples, [](const auto& sample) { return sample.streaming_publish_ms; })
                    << timing_fields("streaming_metrics", segment.samples, [](const auto& sample) { return sample.streaming_metrics_ms; })
                    << timing_fields("terrain_cache", segment.samples, [](const auto& sample) { return sample.terrain_cache_ms; })
                    << timing_fields("water_hydrology", segment.samples, [](const auto& sample) { return sample.water_hydrology_ms; })
                    << timing_fields("overview_build_upload", segment.samples, [](const auto& sample) { return sample.overview_ms; })
                    << timing_fields("resource_creation", segment.samples, [](const auto& sample) { return sample.resource_creation_ms; })
                    << timing_fields("ui_build", segment.samples, [](const auto& sample) { return sample.ui_build_ms; })
                    << timing_fields("screenshot", segment.samples, [](const auto& sample) { return sample.screenshot_ms; })
                    << timing_fields("rail_mesh_build", segment.samples, [](const auto& sample) { return sample.rail_mesh_build_ms; })
                    << timing_fields("rail_mesh_append", segment.samples, [](const auto& sample) { return sample.rail_mesh_append_ms; })
                    << timing_fields("rail_mesh_set", segment.samples, [](const auto& sample) { return sample.rail_mesh_set_ms; })
                    << timing_fields("rail_train_mesh_build", segment.samples, [](const auto& sample) { return sample.rail_train_mesh_build_ms; })
                    << timing_fields("rail_train_mesh_set", segment.samples, [](const auto& sample) { return sample.rail_train_mesh_set_ms; })
                    << timing_fields("rail_upload", segment.samples, [](const auto& sample) { return sample.rail_upload_ms; })
                    << timing_fields("rail_train_upload", segment.samples, [](const auto& sample) { return sample.rail_train_upload_ms; })
                    << timing_fields("command_list_close", segment.samples, [](const auto& sample) { return sample.command_list_close_ms; })
                    << timing_fields("execute_command_lists", segment.samples, [](const auto& sample) { return sample.execute_command_lists_ms; })
                    << timing_fields("present", segment.samples, [](const auto& sample) { return sample.present_ms; })
                    << timing_fields("queue_signal", segment.samples, [](const auto& sample) { return sample.queue_signal_ms; })
                    << timing_fields("simulation_thread_cpu", segment.samples, [](const auto& sample) { return sample.simulation_diagnostics.thread_cpu_ms; })
                    << timing_fields("simulation_rail", segment.samples, [](const auto& sample) { return sample.simulation_diagnostics.rail_ms; })
                    << timing_fields("simulation_routing", segment.samples, [](const auto& sample) { return sample.simulation_diagnostics.routing_ms; })
                    << timing_fields("simulation_economy", segment.samples, [](const auto& sample) { return sample.simulation_diagnostics.economy_ms; })
                    << timing_fields("simulation_utility", segment.samples, [](const auto& sample) { return sample.simulation_diagnostics.utility_ms; })
                    << timing_fields("simulation_housing", segment.samples, [](const auto& sample) { return sample.simulation_diagnostics.housing_ms; })
                    << timing_fields("simulation_goods", segment.samples, [](const auto& sample) { return sample.simulation_diagnostics.goods_ms; })
                    << timing_fields("simulation_migration", segment.samples, [](const auto& sample) { return sample.simulation_diagnostics.migration_ms; })
                    << timing_fields("simulation_land_use", segment.samples, [](const auto& sample) { return sample.simulation_diagnostics.land_use_ms; })
                    << timing_fields("simulation_civic_development", segment.samples, [](const auto& sample) { return sample.simulation_diagnostics.civic_development_ms; })
                    << timing_fields("simulation_parcel_projection", segment.samples, [](const auto& sample) { return sample.simulation_diagnostics.parcel_projection_ms; })
                    << timing_fields("simulation_outcomes_finance", segment.samples, [](const auto& sample) { return sample.simulation_diagnostics.outcomes_finance_ms; })
                    << timing_fields("simulation_session", segment.samples, [](const auto& sample) { return sample.simulation_diagnostics.session_ms; })
                    << timing_fields("utility_full_solve", segment.samples, [](const auto& sample) { return sample.simulation_diagnostics.utility_full_solve_ms; })
                    << timing_fields("utility_demand_derivation", segment.samples, [](const auto& sample) { return sample.simulation_diagnostics.utility_demand_derivation_ms; })
                    << timing_fields("utility_water_solve", segment.samples, [](const auto& sample) { return sample.simulation_diagnostics.utility_water_solve_ms; })
                    << timing_fields("utility_sewage_generation", segment.samples, [](const auto& sample) { return sample.simulation_diagnostics.utility_sewage_generation_ms; })
                    << timing_fields("utility_sewage_solve", segment.samples, [](const auto& sample) { return sample.simulation_diagnostics.utility_sewage_solve_ms; })
                    << ",\"simulation_thread_cpu_samples_total\":" << simulation_counter_total([](const auto& value) { return value.thread_cpu_sampled ? 1U : 0U; })
                    << ",\"utility_update_calls_total\":" << simulation_counter_total([](const auto& value) { return value.utility_update_calls; })
                    << ",\"utility_solve_count_total\":" << simulation_counter_total([](const auto& value) { return value.utility_solve_count; })
                    << ",\"utility_reused_count_total\":" << simulation_counter_total([](const auto& value) { return value.utility_reused_count; })
                    << ",\"utility_initial_count_total\":" << simulation_counter_total([](const auto& value) { return value.utility_initial_count; })
                    << ",\"utility_demand_changed_count_total\":" << simulation_counter_total([](const auto& value) { return value.utility_demand_changed_count; })
                    << ",\"utility_network_changed_count_total\":" << simulation_counter_total([](const auto& value) { return value.utility_network_changed_count; })
                    << ",\"utility_cadence_count_total\":" << simulation_counter_total([](const auto& value) { return value.utility_cadence_count; })
                    << ",\"utility_forced_count_total\":" << simulation_counter_total([](const auto& value) { return value.utility_forced_count; })
                    << ",\"timing_inclusive\":\"frame\",\"timing_exclusive\":\"frame_minus_capture\""
                    << ",\"rail_train_active_frames\":" << rail_train_active_frames
                    << ",\"rail_slice_revision_max\":" << rail_slice_revision_max
                    << ",\"rail_static_slice_revision_max\":" << rail_static_slice_revision_max
                    << ",\"rail_train_visual_revision_max\":" << rail_train_visual_revision_max
                    << ",\"rail_mesh_rebuilds\":" << rail_mesh_rebuilds
                    << ",\"rail_mesh_rebuild_network_changed\":" << rail_mesh_rebuild_network_changed
                    << ",\"rail_mesh_rebuild_bounds_changed\":" << rail_mesh_rebuild_bounds_changed
                    << ",\"rail_mesh_rebuild_slice_revision_changed\":" << rail_mesh_rebuild_slice_revision_changed
                    << ",\"rail_mesh_vertices_max\":" << rail_mesh_vertices_max
                    << ",\"rail_mesh_indices_max\":" << rail_mesh_indices_max
                    << ",\"rail_mesh_upload_bytes_total\":" << rail_mesh_upload_bytes_total
                    << ",\"rail_static_rebuilds_during_motion\":" << rail_static_rebuilds_during_motion
                    << ",\"rail_upload_events\":" << rail_upload_events
                    << ",\"rail_static_upload_events_during_motion\":" << rail_static_upload_events_during_motion
                    << ",\"rail_upload_revision_max\":" << rail_upload_revision_max
                    << ",\"rail_upload_vertices_max\":" << rail_upload_vertices_max
                    << ",\"rail_upload_indices_max\":" << rail_upload_indices_max
                    << ",\"rail_upload_bytes_total\":" << rail_upload_bytes_total
                    << ",\"rail_train_mesh_rebuilds\":" << rail_train_mesh_rebuilds
                    << ",\"rail_train_mesh_vertices_max\":" << rail_train_mesh_vertices_max
                    << ",\"rail_train_mesh_indices_max\":" << rail_train_mesh_indices_max
                    << ",\"rail_train_mesh_upload_bytes_total\":" << rail_train_mesh_upload_bytes_total
                    << ",\"rail_train_upload_events\":" << rail_train_upload_events
                    << ",\"rail_train_upload_revision_max\":" << rail_train_upload_revision_max
                    << ",\"rail_train_upload_vertices_max\":" << rail_train_upload_vertices_max
                    << ",\"rail_train_upload_indices_max\":" << rail_train_upload_indices_max
                    << ",\"rail_train_upload_bytes_total\":" << rail_train_upload_bytes_total
                    << ",\"rail_train_upload_capacity_bytes_max\":" << rail_train_upload_capacity_bytes_max
                    << ",\"rail_train_upload_resource_creations\":" << rail_train_upload_resource_creations
                    << ",\"visible_terrain_pages\":" << avg(visible) << ",\"resident_terrain_pages\":" << avg(resident) << ",\"pending_terrain_pages\":" << avg(pending) << ",\"terrain_pages_generated\":" << generated << ",\"terrain_pages_rebuilt\":" << rebuilt << ",\"terrain_pages_uploaded\":" << uploaded << ",\"terrain_upload_bytes\":" << bytes << ",\"visible_water_pages\":" << avg(water) << ",\"resource_creations\":" << resources << ",\"lod_switches\":" << lod << ",\"resource_creations_terrain\":" << resource_terrain << ",\"resource_creations_water\":" << resource_water << ",\"resource_creations_staging\":" << resource_staging << ",\"resource_creations_ui\":" << resource_ui << ",\"resource_creations_screenshot\":" << resource_screenshot << ",\"resource_creations_other\":" << resource_other << ",\"fallbacks\":" << fallbacks << ",\"terrain_holes\":" << terrain_holes << ",\"invalid_pages\":" << invalid_pages << ",\"nan_detections\":" << nan_detections << ",\"live_default_resources\":" << avg(live_default) << ",\"retired_default_resources\":" << avg(retired_default) << ",\"pooled_default_resources\":" << avg(pooled_default) << ",\"pooled_upload_resources\":" << avg(pooled_upload) << ",\"pending_upload_resources\":" << avg(pending_upload) << ",\"in_flight_upload_resources\":" << avg(in_flight_upload) << ",\"live_default_bytes\":" << avg(live_default_bytes) << ",\"retired_default_bytes\":" << avg(retired_default_bytes) << ",\"pooled_default_bytes\":" << avg(pooled_default_bytes) << ",\"pooled_upload_bytes\":" << avg(pooled_upload_bytes) << ",\"pending_upload_bytes\":" << avg(pending_upload_bytes) << ",\"in_flight_upload_bytes\":" << avg(in_flight_upload_bytes)
                    << ",\"maximum_total_buffer_resources\":" << maximum_total_buffer_resources
                    << ",\"maximum_total_buffer_bytes\":" << maximum_total_buffer_bytes
                    << ",\"plateau_samples_checked\":" << plateau_samples_checked
                    << ",\"plateau_creation_frames\":" << plateau_creation_frames
                    << ",\"plateau_non_ui_creations\":" << plateau_non_ui_creations << "}"
                    << (index + 1U == render_benchmark_segments.size() ? "\n" : ",\n");
                csv << "fixed_renderer," << segment.band << ',' << segment.phase << ',' << segment.start << ',' << segment.end << ',' << fps << ',' << p50 << ',' << p95 << ',' << p99 << ',' << (frame_times.empty() ? 0.0 : *std::max_element(frame_times.begin(), frame_times.end())
                    ) << ',' << avg_double(cpu) << ',' << avg_double(gpu) << ',' << avg_double(simulation) << ',' << avg(draws) << ',' << avg(triangles) << ',' << avg(visible) << ',' << avg(resident) << ',' << avg(pending) << ',' << generated << ',' << rebuilt << ',' << uploaded << ',' << bytes << ',' << avg(water) << ',' << resources << ',' << lod << ',' << fallbacks << ',' << terrain_holes << ',' << invalid_pages << ',' << nan_detections << ',' << avg(live_default) << ',' << avg(retired_default) << ',' << avg(pooled_default) << ',' << avg(pooled_upload) << ',' << avg(pending_upload) << ',' << avg(in_flight_upload) << ',' << avg(live_default_bytes) << ',' << avg(retired_default_bytes) << ',' << avg(pooled_default_bytes) << ',' << avg(pooled_upload_bytes) << ',' << avg(pending_upload_bytes) << ',' << avg(in_flight_upload_bytes) << "\n";
            }
            json << "  ],\n  \"captures\": [\n";
            for (std::size_t index = 0U; index < render_benchmark_captures.size(); ++index) {
                const auto& capture = render_benchmark_captures[index];
                json << "    {\"elapsed_seconds\":" << capture.elapsed_seconds
                    << ",\"zoom_band\":\"" << capture.band << "\",\"phase\":\"" << capture.phase
                    << "\",\"frame_time_ms\":" << capture.frame_ms
                    << ",\"requested\":" << (capture.requested ? "true" : "false")
                    << ",\"completed\":" << (capture.completed ? "true" : "false")
                    << ",\"succeeded\":" << (capture.succeeded ? "true" : "false")
                    << ",\"readback_resources\":" << capture.readback_resources
                    << ",\"readback_bytes\":" << capture.readback_bytes
                    << ",\"readback_creation_ms\":" << capture.readback_creation_ms
                    << ",\"fence_wait_ms\":" << capture.fence_wait_ms
                    << ",\"cpu_readback_ms\":" << capture.cpu_readback_ms
                    << ",\"bmp_write_ms\":" << capture.bmp_write_ms
                    << ",\"total_ms\":" << capture.total_ms
                    << ",\"excluded_from_normal_frame_statistics\":true}"
                    << (index + 1U == render_benchmark_captures.size() ? "\n" : ",\n");
            }
            json << "  ],\n  \"screenshots\": [\n";
            for (std::size_t index = 0U; index < render_benchmark_screenshots.size(); ++index) {
                json << "    " << render_benchmark_screenshots[index].metadata
                    << (index + 1U == render_benchmark_screenshots.size() ? "\n" : ",\n");
            }
            json << "  ]\n}\n";
            core::log_format(core::LogLevel::Info, "Render benchmark wrote {} and {} (New Game {:.3f}s, world ready {:.3f}s, first ground {:.3f}s, steady {:.3f}s)",
                json_path.string(), csv_path.string(), benchmark_game_start_seconds, benchmark_world_authority_ready,
                benchmark_first_valid_ground_frame, benchmark_steady_ready);
        };
        if (render_benchmark) {
            std::error_code trace_error;
            std::filesystem::create_directories(benchmark_output_dir, trace_error);
            if (trace_error) {
                correctness_failed = true;
                core::log_format(core::LogLevel::Error,
                    "Render benchmark could not create output directory {}: {}",
                    benchmark_output_dir.string(), trace_error.message());
            }
        }
        bool benchmark_game_started = false;
        bool benchmark_finished = false;
        std::size_t benchmark_last_lod_switches = 0U;
        bool benchmark_overview_updated = false;
        std::unordered_set<std::string> benchmark_screenshots;
        double benchmark_frame_scenario_time = -1.0;
        double benchmark_overview_ms = 0.0;
        double benchmark_ui_build_ms = 0.0;
        std::optional<std::filesystem::path> benchmark_capture_path;
        std::string benchmark_capture_band;
        std::size_t benchmark_capture_hud_draw_calls = 0U;
        std::size_t benchmark_capture_hud_triangles = 0U;
        struct BenchmarkTraceHistoryEntry {
            std::uint64_t sequence = 0U;
            std::string line;
        };
        std::deque<BenchmarkTraceHistoryEntry> benchmark_trace_history;
        std::uint64_t benchmark_trace_sequence = 0U;
        std::uint64_t benchmark_trace_last_emitted = 0U;
        std::size_t benchmark_trace_after_long = 0U;
        bool ui_icon_capture_requested = false;
        bool playable_city_capture_requested = false;
        struct BuildingVisualCaptureJob {
            std::string_view name;
            float hour = 0.0F;
            std::size_t first_asset = 0U;
            std::size_t building_count = 0U;
            bool detail_page = false;
        };
        constexpr std::array<BuildingVisualCaptureJob, 12U> building_capture_jobs{{
            {"buildings_0000.bmp", 0.0F, 0U, 30U, false},
            {"buildings_1200.bmp", 12.0F, 0U, 30U, false},
            {"buildings_page_01_0000.bmp", 0.0F, 0U, 6U, true},
            {"buildings_page_01_1200.bmp", 12.0F, 0U, 6U, true},
            {"buildings_page_02_0000.bmp", 0.0F, 6U, 6U, true},
            {"buildings_page_02_1200.bmp", 12.0F, 6U, 6U, true},
            {"buildings_page_03_0000.bmp", 0.0F, 12U, 6U, true},
            {"buildings_page_03_1200.bmp", 12.0F, 12U, 6U, true},
            {"buildings_page_04_0000.bmp", 0.0F, 18U, 6U, true},
            {"buildings_page_04_1200.bmp", 12.0F, 18U, 6U, true},
            {"buildings_page_05_0000.bmp", 0.0F, 24U, 6U, true},
            {"buildings_page_05_1200.bmp", 12.0F, 24U, 6U, true},
        }};
        std::array<graphics::dx12::Dx12Renderer::FrameCaptureResult, 12U>
            building_capture_results{};
        std::size_t building_capture_index = 0U;
        std::size_t active_building_capture_page = std::numeric_limits<std::size_t>::max();
        bool building_capture_requested = false;
        std::uint32_t building_capture_next_frame = 8U;
        bool japan_capture_requested = false;
        const auto japan_capture_path = japan_night_capture_dir / "japan_night_store.bmp";
        const auto prepare_building_capture_job = [&](const auto& job) {
            if (!job.detail_page || active_building_capture_page == job.first_asset) return;
            graphics::GrowableBuildingGalleryLayout page_layout{};
            std::string page_error;
            if (!graphics::build_growable_building_gallery_page_mesh(
                    growable_building_catalog, runtime_paths.asset_root,
                    job.first_asset, job.building_count, authored_building_mesh,
                    &page_layout, &page_error)) {
                throw std::runtime_error("could not build building visual detail page: " +
                    page_error);
            }
            active_building_capture_page = job.first_asset;
            authored_building_metrics = {};
            authored_building_metrics.authored_buildings = page_layout.building_count;
            authored_building_upload_required = true;
            frame_building_visual_gallery(page_layout, true);
        };
        if (building_visual_capture) {
            std::error_code directory_error;
            std::filesystem::create_directories(building_visual_capture_dir, directory_error);
            if (directory_error) {
                throw std::runtime_error("could not create building visual capture directory: " +
                    directory_error.message());
            }
        }
        if (japan_night_capture) {
            std::error_code directory_error;
            std::filesystem::create_directories(japan_night_capture_dir, directory_error);
            if (directory_error) {
                throw std::runtime_error("could not create Japan night capture directory: " +
                    directory_error.message());
            }
        }
        if (playable_city_capture) {
            std::error_code directory_error;
            const auto parent = playable_city_capture_path.parent_path();
            if (!parent.empty()) std::filesystem::create_directories(parent, directory_error);
            if (directory_error) {
                throw std::runtime_error("could not create playable city capture directory: " +
                    directory_error.message());
            }
        }
        bool terrain_tunnel_showcase_ready = false;
        const auto prepare_terrain_tunnel_showcase = [&] {
            if (terrain_tunnel_showcase_ready) return;
            terrain_tunnel_showcase_ready = true;
            for (std::size_t dab = 0U; dab < 8U; ++dab) {
                const auto edit = terrain::apply_terrain_brush(terrain_heightfield,
                    {terrain::TerrainEditOperation::Raise, 5.0, 4.0, 9.0, 1.5,
                        0.0, terrain::TerrainBrushFalloff::Smooth});
                if (edit.success) terrain_edit_history.push(edit.delta);
            }
            (void)road_source.add_node({1U, {-30.0, 4.0}, {}});
            (void)road_source.add_node({2U, {40.0, 4.0}, {}});
            transport::RoadSourceSegment tunnel_road{1U, 1U, 2U,
                transport::RoadProfile::Local};
            tunnel_road.grade = transport::RoadGrade::GradeSeparated;
            tunnel_road.elevation_mode = transport::RoadElevationMode::Fixed;
            tunnel_road.fixed_elevation = 0.0;
            (void)road_source.add_segment(tunnel_road);
            const std::array showcase_segment{transport::RoadSegmentId{1U}};
            (void)apply_road_earthworks(showcase_segment);
            road_cache.mark_all_dirty(road_source);
            terrain_road_dependencies.rebuild(terrain_heightfield, road_source);
            terrain_tool_mode = TerrainToolMode::Raise;
            current_terrain_brush = {terrain::TerrainEditOperation::Raise,
                5.0, 4.0, terrain_brush_radius, terrain_brush_strength, 0.0,
                terrain_brush_falloff};
            terrain_brush_preview = terrain::preview_terrain_brush(
                terrain_heightfield, current_terrain_brush);
            camera.center_x = -1.0;
            camera.center_y = 4.0;
            camera.world_height = 25.0;
            camera.yaw = 1.35;
            camera.pitch = 0.98;
            camera.distance = std::max(8.0, camera.world_height * 1.8);
            geometry_dirty = true;
            terrain_upload_required = true;
            page_upload_required = true;
            preview_upload_required = true;
            if (ui_icon_capture_mode == L"underground") {
                underground_view = true;
                renderer.set_underground_view(true);
            }
        };
        const auto force_ui_icon_showcase = [&] {
            player_ui.screen = ui::UiScreen::City;
            if ((ui_icon_capture_mode == L"zoning" || ui_icon_capture_mode == L"civic" ||
                ui_icon_capture_mode == L"utility") && road_source.segments().empty()) {
                transport::RoadNetworkSource showcase_roads;
                (void)showcase_roads.add_node({1U, {-36.0, 0.0}, {}});
                (void)showcase_roads.add_node({2U, {36.0, 0.0}, {}});
                (void)showcase_roads.add_segment({1U, 1U, 2U, transport::RoadProfile::Local});
                road_source = std::move(showcase_roads);
                corridor_runtime = corridor::CorridorRuntimeState{};
                road_cache.set_corridor_bindings({});
                road_cache.mark_all_dirty(road_source);
                road_cache.rebuild_geometry(road_source);
                schedule_routing_rebuild();
                page_upload_required = true;
                preview_upload_required = true;
            }
            if (ui_icon_capture_mode == L"terrain" ||
                ui_icon_capture_mode == L"underground") {
                if (road_source.find_segment(1U) == nullptr)
                    terrain_tunnel_showcase_ready = false;
                prepare_terrain_tunnel_showcase();
                player_ui.category = ui::BuildCategory::Roads;
                player_ui.tool = ui::PlayerTool::Select;
                player_ui.active_option = ui::UiControlId::RoadLocal;
                player_ui.hovered_control = ui::UiControlId::Roads;
            } else if (ui_icon_capture_mode == L"zoning") {
                player_ui.category = ui::BuildCategory::Zoning;
                player_ui.tool = ui::PlayerTool::Zoning;
                player_ui.active_option = ui::UiControlId::ZoneResidential;
                player_ui.hovered_control = ui::UiControlId::ZoneCommercial;
                zoning_mode = true;
                zoning_view = true;
            } else if (ui_icon_capture_mode == L"civic") {
                player_ui.category = ui::BuildCategory::Civic;
                player_ui.tool = ui::PlayerTool::Civic;
                player_ui.active_option = ui::UiControlId::CivicFire;
                player_ui.hovered_control = ui::UiControlId::CivicHealthcare;
                civic_placement_mode = true;
                civic_view = true;
            } else if (ui_icon_capture_mode == L"utility") {
                player_ui.category = ui::BuildCategory::Utilities;
                player_ui.tool = ui::PlayerTool::Utility;
                player_ui.active_option = ui::UiControlId::UtilityPower;
                player_ui.hovered_control = ui::UiControlId::UtilityWater;
                utility_mode = UtilityMode::Power;
                utility_facility_mode = ui::UtilityFacilityKind::OilPowerPlant;
                camera.center_x = 0.0;
                camera.center_y = 18.0;
                camera.world_height = 82.0;
                camera.yaw = 0.72;
                camera.pitch = 0.70;
                camera.distance = camera.world_height * 1.8;
            } else {
                player_ui.category = ui::BuildCategory::Roads;
                player_ui.tool = ui::PlayerTool::Road;
                player_ui.active_option = ui::UiControlId::RoadLocal;
                player_ui.hovered_control = ui::UiControlId::Roads;
            }
            player_ui.context_panel_open = true;
            player_ui.data_panel_open = false;
            player_ui.overview_active = false;
            player_ui.feed_visible = false;
            player_ui.tutorial_active = false;
        };
        if (!ui_icon_capture_path.empty()) {
            start_new_game();
            force_ui_icon_showcase();
            const auto capture_mode_name = ui_icon_capture_mode == L"zoning" ? "zoning" :
                ui_icon_capture_mode == L"civic" ? "civic" :
                ui_icon_capture_mode == L"utility" ? "utility" :
                ui_icon_capture_mode == L"terrain" ? "terrain" :
                ui_icon_capture_mode == L"underground" ? "underground" : "roads";
            core::log_format(core::LogLevel::Info,
                "UI icon showcase capture armed for {} ({})", ui_icon_capture_path.string(), capture_mode_name);
        }
#if defined(METROPLEX_WEB_UI_AVAILABLE)
        const auto remove_ui_screenshot_temporary_files = [&] {
            std::error_code ignored;
            if (!ui_screenshot_city_frame.empty())
                std::filesystem::remove(ui_screenshot_city_frame, ignored);
            ignored.clear();
            if (!ui_screenshot_ui_preview.empty())
                std::filesystem::remove(ui_screenshot_ui_preview, ignored);
        };
        const auto arm_ui_screenshot = [&] {
            if (ui_screenshot_stage != UiScreenshotStage::Idle) {
                core::log(core::LogLevel::Warning,
                    "A UI screenshot is already in progress");
                return;
            }
            const auto timestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            ui_screenshot_output = std::filesystem::current_path() / "out" /
                "screenshots" / std::format("metroplex_ui_{}.png", timestamp);
            ui_screenshot_ready_frames = 0U;
            ui_screenshot_armed_at = std::chrono::steady_clock::now();
            ui_screenshot_stage = UiScreenshotStage::AwaitingUi;
            core::log_format(core::LogLevel::Info,
                "UI screenshot armed for {}", ui_screenshot_output.string());
        };
        const auto process_web_ui_messages = [&] {
            while (!web_ui_messages.empty()) {
                const std::string message = std::move(web_ui_messages.front());
                web_ui_messages.pop_front();
                const auto type = web_json_string(message, "type");
                if (!type) continue;
                if (*type == "ready") {
                    core::log(core::LogLevel::Info, "Web UI bridge ready; world input forwarding enabled");
                    continue;
                }
                if (*type == "screenshot") {
                    arm_ui_screenshot();
                    continue;
                }
                if (*type == "financeTax") {
                    const auto category_index = static_cast<std::size_t>(std::clamp(
                        web_json_number(message, "category").value_or(0.0), 0.0, 3.0));
                    constexpr std::array categories{
                        finance::RevenueCategory::ResidentialProperty,
                        finance::RevenueCategory::CommercialProperty,
                        finance::RevenueCategory::IndustrialProperty,
                        finance::RevenueCategory::OfficeProperty};
                    const auto rate = std::clamp(
                        web_json_number(message, "rate").value_or(0.0), 0.0, 0.20);
                    player_commands.enqueue(ui::SetTaxRateCommand{categories[category_index], rate});
                    continue;
                }
                if (*type == "financeFunding") {
                    const auto service_index = static_cast<std::size_t>(std::clamp(
                        web_json_number(message, "service").value_or(0.0), 0.0, 3.0));
                    constexpr std::array services{
                        civic::CivicServiceType::Fire, civic::CivicServiceType::Police,
                        civic::CivicServiceType::Healthcare, civic::CivicServiceType::Education};
                    const auto funding = std::clamp(
                        web_json_number(message, "funding").value_or(1.0), 0.0, 2.0);
                    player_commands.enqueue(ui::SetFundingCommand{services[service_index], funding});
                    continue;
                }
                if (*type == "toggleUi") {
                    // WebView is the authoritative player UI. Keep the bridge
                    // visible even if an old keyboard shortcut is still sent.
                    web_ui.set_visible(true);
                    continue;
                }
                if (*type == "zoneStyle") {
                    zoning_density = static_cast<std::int32_t>(std::clamp(
                        web_json_number(message, "density").value_or(2.0), 0.0, 4.0));
                    preview_upload_required = true;
                    continue;
                }
                if (*type == "utilityFacility") {
                    const auto kind = web_json_string(message, "kind").value_or("Power");
                    clear_player_views();
                    utility_facility_mode = kind == "Water" ? ui::UtilityFacilityKind::WaterPlant :
                        kind == "Sewage" ? ui::UtilityFacilityKind::SewagePlant :
                        ui::UtilityFacilityKind::OilPowerPlant;
                    utility_mode = kind == "Water" ? UtilityMode::Water :
                        kind == "Sewage" ? UtilityMode::Sewage : UtilityMode::Power;
                    player_ui.screen = ui::UiScreen::City;
                    player_ui.category = ui::BuildCategory::Utilities;
                    player_ui.tool = ui::PlayerTool::Utility;
                    player_ui.active_option = kind == "Water" ? ui::UiControlId::UtilityWater :
                        kind == "Sewage" ? ui::UiControlId::UtilitySewage : ui::UiControlId::UtilityPower;
                    player_ui.overlay = ui::OverlayKind::Utilities;
                    player_ui.context_panel_open = true;
                    preview_upload_required = true;
                    continue;
                }
                if (*type == "zoningDepth") {
                    zoning_frontage_depth = std::clamp(
                        web_json_number(message, "depth").value_or(10.0), 1.0, 12.0);
                    zoning_tool.set_frontage_depth(zoning_frontage_depth);
                    preview_upload_required = true;
                    continue;
                }
                if (*type == "roadElevation") {
                    road_height_offset = std::clamp(
                        web_json_number(message, "height").value_or(0.0), -12.0, 30.0);
                    preview_upload_required = true;
                    continue;
                }
                if (*type == "roadGridSpacing") {
                    road_tool.set_grid_spacing(
                        web_json_number(message, "spacing").value_or(32.0));
                    preview_upload_required = true;
                    continue;
                }
                if (*type == "terrainTool") {
                    const auto mode = web_json_string(message, "mode").value_or("Raise");
                    clear_player_views();
                    terrain_tool_mode = mode == "Lower" ? TerrainToolMode::Lower :
                        mode == "Level" ? TerrainToolMode::Level :
                        mode == "Smooth" ? TerrainToolMode::Smooth :
                        mode == "Slope" ? TerrainToolMode::Slope : TerrainToolMode::Raise;
                    player_ui.screen = ui::UiScreen::City;
                    player_ui.tool = ui::PlayerTool::Select;
                    player_ui.context_panel_open = true;
                    terrain_slope_start.reset();
                    terrain_level_height.reset();
                    terrain_pointer_active = false;
                    preview_upload_required = true;
                    continue;
                }
                if (*type == "terrainSettings") {
                    terrain_brush_radius = std::clamp(
                        web_json_number(message, "radius").value_or(terrain_brush_radius), 1.0, 64.0);
                    terrain_brush_strength = std::clamp(
                        web_json_number(message, "strength").value_or(terrain_brush_strength), 0.05, 1.0);
                    const auto falloff = web_json_string(message, "falloff").value_or("Smooth");
                    terrain_brush_falloff = falloff == "Constant" ? terrain::TerrainBrushFalloff::Constant :
                        falloff == "Linear" ? terrain::TerrainBrushFalloff::Linear :
                        terrain::TerrainBrushFalloff::Smooth;
                    preview_upload_required = true;
                    continue;
                }
                if (*type == "terrainHistory") {
                    const auto action = web_json_string(message, "action").value_or("");
                    auto result = action == "undo" ? terrain_edit_history.undo(terrain_heightfield) :
                        action == "redo" ? terrain_edit_history.redo(terrain_heightfield) : terrain::TerrainEditResult{};
                    if (result.success) refresh_after_terrain_edit(result);
                    continue;
                }
                if (*type == "infrastructureHistory") {
                    const auto action = web_json_string(message, "action").value_or("");
                    const bool changed = action == "undo" ? undo_infrastructure() :
                        action == "redo" ? redo_infrastructure() : false;
                    if (!changed)
                        notification_feed.push("Infrastructure history is empty",
                            ui::NotificationSeverity::Info, utility_tick);
                    continue;
                }
                if (*type == "undergroundView") {
                    underground_view = web_json_bool(message, "enabled").value_or(!underground_view);
                    renderer.set_underground_view(underground_view);
                    preview_upload_required = true;
                    continue;
                }
                if (*type == "tutorialShown") {
                    core::log_format(core::LogLevel::Info, "Web UI tutorial rendered: step {}",
                        web_json_number(message, "step").value_or(0.0));
                    continue;
                }
                if (*type == "roadBuilder") {
                    const auto action = web_json_string(message, "action").value_or("");
                    std::string builder_error;
                    if (action == "openPreset") {
                        const auto preset_name = web_json_string(message, "preset").value_or("Local");
                        const auto preset = preset_name == "Japanese2Lane" ? corridor::BuiltInCorridorPreset::Japanese2Lane :
                            preset_name == "Japanese2LaneMarked" ? corridor::BuiltInCorridorPreset::Japanese2LaneMarked :
                            preset_name == "Japanese4Lane" ? corridor::BuiltInCorridorPreset::Japanese4Lane :
                            preset_name == "Japanese6Lane" ? corridor::BuiltInCorridorPreset::Japanese6Lane :
                            preset_name == "Japanese8Lane" ? corridor::BuiltInCorridorPreset::Japanese8Lane :
                            preset_name == "Collector" ? corridor::BuiltInCorridorPreset::Collector :
                            preset_name == "Arterial" ? corridor::BuiltInCorridorPreset::Arterial :
                            preset_name == "Highway" ? corridor::BuiltInCorridorPreset::Highway :
                            corridor::BuiltInCorridorPreset::LocalStreet;
                        (void)road_builder_editor.begin_from_preset(preset, &builder_error);
                    } else if (action == "editAsset" || action == "selectAsset") {
                        const auto parsed = corridor_asset_reference(web_json_string(message, "assetKey").value_or(""));
                        const auto* definition = parsed ? corridor_runtime.find_definition(*parsed) : nullptr;
                        if (definition == nullptr) builder_error = "Road asset is missing";
                        else if (action == "editAsset") (void)road_builder_editor.begin_from_asset(*definition, &builder_error);
                        else {
                            active_custom_road = *parsed;
                            const auto* runtime = selected_corridor_runtime();
                            if (runtime != nullptr) road_tool.set_profile(runtime->total_width >= 24.0 ? transport::RoadProfile::HighCapacity :
                                runtime->total_width >= 16.0 ? transport::RoadProfile::Arterial :
                                runtime->total_width >= 10.0 ? transport::RoadProfile::Collector : transport::RoadProfile::Local);
                            road_tool.cancel();
                            road_start_height_offset.reset();
                            road_start_surface_elevation.reset();
                            road_start_on_elevated_surface = false;
                            player_ui.screen = ui::UiScreen::City;
                            player_ui.category = ui::BuildCategory::Roads;
                            player_ui.tool = ui::PlayerTool::Road;
                            preview_upload_required = true;
                        }
                    } else if (action == "selectElement") {
                        (void)road_builder_editor.select_element(static_cast<std::uint32_t>(std::max(0.0,
                            web_json_number(message, "elementId").value_or(0.0))));
                    } else if (action == "setName") {
                        (void)road_builder_editor.set_name(web_json_string(message, "value").value_or(""));
                    } else if (action == "setWidth") {
                        (void)road_builder_editor.set_width(web_json_number(message, "value").value_or(0.0));
                    } else if (action == "setDirection") {
                        const auto value = web_json_string(message, "value").value_or("Forward");
                        const auto direction = value == "Backward" ? corridor::CorridorDirection::Backward :
                            value == "Bidirectional" ? corridor::CorridorDirection::Bidirectional :
                            corridor::CorridorDirection::Forward;
                        (void)road_builder_editor.set_direction(direction);
                    } else if (action == "setSpeed") {
                        (void)road_builder_editor.set_speed(web_json_number(message, "value").value_or(0.0));
                    } else if (action == "toggleMode") {
                        const auto value = static_cast<std::uint32_t>(std::max(0.0,
                            web_json_number(message, "mode").value_or(0.0)));
                        if (value != 0U && (value & (value - 1U)) == 0U && value <= corridor::mode_mask(corridor::CorridorMode::Rail))
                            (void)road_builder_editor.toggle_mode(static_cast<corridor::CorridorMode>(value));
                    } else if (action == "setAccess") {
                        (void)road_builder_editor.set_building_access(
                            web_json_bool(message, "enabled").value_or(false));
                    } else if (action == "setZoning") {
                        (void)road_builder_editor.set_zoning(
                            web_json_bool(message, "enabled").value_or(false));
                    } else if (action == "addElement") {
                        const auto value = web_json_string(message, "elementType").value_or("");
                        const auto element_type = value == "Sidewalk" ? corridor::CorridorElementType::Sidewalk :
                            value == "Median" ? corridor::CorridorElementType::Median :
                            value == "Shoulder" ? corridor::CorridorElementType::Shoulder :
                            corridor::CorridorElementType::VehicleLane;
                        (void)road_builder_editor.add_element(element_type);
                    } else if (action == "duplicateElement") {
                        (void)road_builder_editor.duplicate_element();
                    } else if (action == "removeElement") {
                        (void)road_builder_editor.remove_element();
                    } else if (action == "moveElement") {
                        (void)road_builder_editor.move_element(
                            web_json_number(message, "direction").value_or(0.0) < 0.0 ? -1 : 1);
                    } else if (action == "save") {
                        corridor::CorridorAssetReference saved_reference{};
                        if (road_builder_editor.save(corridor_runtime, road_source, &saved_reference, &builder_error)) {
                            active_custom_road = saved_reference;
                            road_cache.set_corridor_bindings(corridor_runtime.bindings());
                            notification_feed.push("Road asset saved", ui::NotificationSeverity::Info, utility_tick);
                            preview_upload_required = true;
                        }
                    } else if (action == "close") {
                        road_builder_editor.close();
                    }
                    if (!builder_error.empty()) {
                        notification_feed.push(builder_error, ui::NotificationSeverity::Warning, utility_tick);
                    }
                    continue;
                }
                if (*type == "assetBuilder") {
                    const auto action = web_json_string(message, "action").value_or("");
                    const auto previous = asset_builder;
                    std::string builder_error;
                    const auto selected_published_revision = [&]() -> std::optional<assets::AssetRevision> {
                        if (const auto key = web_json_string(message, "assetKey"); key && !key->empty()) {
                            const auto reference = parse_asset_key(*key);
                            if (reference && published_asset_catalog.resolve(*reference) != nullptr)
                                return reference;
                        }
                        if (asset_builder.selected &&
                            published_asset_catalog.resolve(*asset_builder.selected) != nullptr)
                            return asset_builder.selected;
                        const auto revisions = published_asset_catalog.revisions();
                        return revisions.empty() ? std::optional<assets::AssetRevision>{} :
                            std::optional<assets::AssetRevision>{revisions.back()};
                    };
                    const auto document_from_message = [&](assets::AssetDocument draft) {
                        if (const auto value = web_json_string(message, "name")) draft.name = *value;
                        if (const auto value = web_json_string(message, "meshPath")) draft.mesh_path = *value;
                        if (const auto value = web_json_number(message, "assetType"); value &&
                            *value >= 0.0 && *value <= static_cast<double>(assets::AssetBuilderType::Infrastructure) &&
                            std::floor(*value) == *value)
                            draft.asset_type = static_cast<assets::AssetBuilderType>(static_cast<unsigned>(*value));
                        if (const auto value = web_json_number(message, "size")) draft.transform.size = static_cast<float>(*value);
                        if (const auto value = web_json_number(message, "groundOffset")) draft.transform.ground_offset = static_cast<float>(*value);
                        if (const auto value = web_json_number(message, "orientation")) draft.transform.orientation_degrees = static_cast<float>(*value);
                        while (draft.materials.size() < 3U) {
                            assets::AssetMaterialSlot material;
                            material.name = draft.materials.empty() ? "Facade" :
                                (draft.materials.size() == 1U ? "Roof" : "Foundation");
                            draft.materials.push_back(std::move(material));
                        }
                        const auto apply_material = [&](std::size_t index, std::string_view prefix) {
                            const std::string key(prefix);
                            if (const auto value = web_json_string(message, key + "Texture")) draft.materials[index].texture = *value;
                            if (const auto value = web_json_number(message, key + "Reflectivity")) draft.materials[index].reflectivity = static_cast<float>(*value);
                            if (const auto value = web_json_number(message, key + "Roughness")) draft.materials[index].roughness = static_cast<float>(*value);
                            if (const auto value = web_json_number(message, key + "Emission")) draft.materials[index].emission = static_cast<float>(*value);
                            if (const auto value = web_json_number(message, key + "TextureScale")) draft.materials[index].texture_scale_m = static_cast<float>(*value);
                            if (const auto value = web_json_number(message, key + "AlphaMode"); value &&
                                *value >= 0.0 && *value <= static_cast<double>(assets::AssetAlphaMode::Mask) &&
                                std::floor(*value) == *value)
                                draft.materials[index].alpha_mode = static_cast<assets::AssetAlphaMode>(static_cast<unsigned>(*value));
                            if (const auto value = web_json_number(message, key + "AlphaCutoff")) draft.materials[index].alpha_cutoff = static_cast<float>(*value);
                            if (const auto value = web_json_bool(message, key + "DoubleSided")) draft.materials[index].double_sided = *value;
                            if (const auto value = web_json_number(message, key + "R")) draft.materials[index].base_color[0] = static_cast<float>(*value);
                            if (const auto value = web_json_number(message, key + "G")) draft.materials[index].base_color[1] = static_cast<float>(*value);
                            if (const auto value = web_json_number(message, key + "B")) draft.materials[index].base_color[2] = static_cast<float>(*value);
                        };
                        apply_material(0U, "facade"); apply_material(1U, "roof"); apply_material(2U, "foundation");
                        std::size_t selected_object = asset_builder.selected_object;
                        if (const auto value = web_json_number(message, "selectedObject"); value && *value >= 0.0 && std::floor(*value) == *value)
                            selected_object = static_cast<std::size_t>(*value);
                        if (selected_object < draft.objects.size()) {
                            auto& object = draft.objects[selected_object];
                            if (const auto value = web_json_string(message, "objectName")) object.name = *value;
                            if (const auto value = web_json_number(message, "objectKind"); value && *value >= 0.0 &&
                                *value <= static_cast<double>(assets::AssetObjectKind::Cylinder) && std::floor(*value) == *value)
                                object.kind = static_cast<assets::AssetObjectKind>(static_cast<unsigned>(*value));
                            const auto set_float = [&](const char* key, float& target) {
                                if (const auto value = web_json_number(message, key)) target = static_cast<float>(*value);
                            };
                            set_float("objectX", object.position[0]); set_float("objectY", object.position[1]); set_float("objectZ", object.position[2]);
                            set_float("rotationX", object.rotation_degrees[0]); set_float("rotationY", object.rotation_degrees[1]); set_float("rotationZ", object.rotation_degrees[2]);
                            set_float("dimensionX", object.dimensions[0]); set_float("dimensionY", object.dimensions[1]); set_float("dimensionZ", object.dimensions[2]);
                            set_float("spacingX", object.array_spacing[0]); set_float("spacingY", object.array_spacing[1]); set_float("spacingZ", object.array_spacing[2]);
                            const auto set_count = [&](const char* key, std::uint32_t& target) {
                                if (const auto value = web_json_number(message, key); value && *value >= 0.0 &&
                                    *value <= 64.0 && std::floor(*value) == *value) target = static_cast<std::uint32_t>(*value);
                            };
                            set_count("countX", object.array_count[0]); set_count("countY", object.array_count[1]); set_count("countZ", object.array_count[2]);
                            const auto set_material = [&](const char* key, std::uint16_t& target) {
                                if (const auto value = web_json_number(message, key); value && *value >= 0.0 &&
                                    *value < static_cast<double>(draft.materials.size()) && std::floor(*value) == *value)
                                    target = static_cast<std::uint16_t>(*value);
                            };
                            for (std::size_t face = 0; face < 4U; ++face) set_material("sideMaterial", object.face_materials[face]);
                            set_material("topMaterial", object.face_materials[4]); set_material("bottomMaterial", object.face_materials[5]);
                            set_count("segments", object.segments);
                        }
                        return draft;
                    };
                    if (action == "generateStation") {
                        const auto dependency = selected_published_revision();
                        if (!dependency) builder_error = "Publish or select an Asset revision first";
                        else if (rail_vertical_slice.generate_station(*dependency,
                            published_asset_catalog, station_preset_artifact, &builder_error)) {
                            std::string preload_warning;
                            if (!prime_station_asset_decorators("station generation", &preload_warning) &&
                                !preload_warning.empty()) {
                                notification_feed.push(preload_warning,
                                    ui::NotificationSeverity::Warning, utility_tick);
                            }
                        }
                    } else if (action == "generateTrain") {
                        const auto dependency = selected_published_revision();
                        if (!dependency) builder_error = "Publish or select an Asset revision first";
                        else {
                            // A line can legitimately be confirmed before its depot is built.
                            // Generating its first asset train is the convenient point to
                            // connect an available depot, allocate a formation, and start it.
                            const auto services = rail_network.services();
                            auto service = std::find_if(services.begin(), services.end(),
                                [&](const auto& candidate) {
                                    return candidate.id == managed_rail_service &&
                                        !candidate.route_edges.empty();
                                });
                            if (service == services.end()) {
                                service = std::find_if(services.begin(), services.end(),
                                    [](const auto& candidate) { return !candidate.route_edges.empty(); });
                            }
                            if (service == services.end()) {
                                builder_error = "Confirm a rail line with at least two station stops first";
                            } else {
                                const auto service_id = service->id;
                                const auto depots = rail_network.depots();
                                const auto connected_depot = std::find_if(depots.begin(),
                                    depots.end(), [&](const rail::RailDepot& depot) {
                                        return depot.id == service->depot_id && depot.enabled &&
                                            rail_network.depot_has_physical_connection(depot.id);
                                    });
                                const auto any_connected_depot = connected_depot != depots.end() ?
                                    connected_depot : std::find_if(depots.begin(),
                                        depots.end(), [&rail_network](const rail::RailDepot& depot) {
                                            return depot.enabled && rail_network.depot_has_physical_connection(depot.id);
                                        });
                                if (any_connected_depot == depots.end()) {
                                    builder_error = "Place a depot snapped to an enabled rail track before generating a train";
                                } else {
                                    const auto network_before_train_generation =
                                        rail_network.capture_persistent_state();
                                    const auto configured_services = rail_network.services();
                                    const auto configured = std::find_if(configured_services.begin(),
                                        configured_services.end(), [service_id](const auto& candidate) {
                                            return candidate.id == service_id;
                                        });
                                    const auto requested_trainsets = configured == configured_services.end() ||
                                        configured->assigned_trainsets == 0U ? 1U : configured->assigned_trainsets;
                                    if (!rail_network.assign_depot(service_id,
                                            any_connected_depot->id)) {
                                        builder_error = "Could not assign the connected depot to this rail line";
                                    } else if (!rail_network.assign_trainsets(service_id,
                                            requested_trainsets)) {
                                        builder_error = "The connected depot has no capacity for this trainset";
                                    } else if (!rail_network.set_service_state(service_id,
                                        rail::RailOperatingState::Active)) {
                                        builder_error = "The rail service could not be activated; check its depot connection";
                                    } else if (!rail_network.set_service_vehicle_asset(
                                            service_id, *dependency)) {
                                        builder_error = "Could not bind the selected Asset revision to this rail line";
                                    } else if (!rail_vertical_slice.generate_train(*dependency,
                                            service_id, rail_network, published_asset_catalog,
                                            train_preset_artifact, &builder_error)) {
                                        if (builder_error.empty())
                                            builder_error = "Train preset generation failed";
                                    } else {
                                        managed_rail_service = service_id;
                                    }
                                    if (!builder_error.empty()) {
                                        std::string rollback_error;
                                        if (!rail_network.restore_persistent_state(
                                                network_before_train_generation,
                                                &rollback_error)) {
                                            builder_error += "; rail rollback failed: " +
                                                rollback_error;
                                        }
                                    }
                                }
                            }
                        }
                    } else if (action == "loadStationPreset") {
                        if (rail_vertical_slice.load_station(station_preset_artifact,
                            published_asset_catalog, &builder_error)) {
                            std::string preload_warning;
                            if (!prime_station_asset_decorators("station preset load", &preload_warning) &&
                                !preload_warning.empty()) {
                                notification_feed.push(preload_warning,
                                    ui::NotificationSeverity::Warning, utility_tick);
                            }
                        }
                    } else if (action == "loadTrainPreset") {
                        (void)rail_vertical_slice.load_train(train_preset_artifact,
                            rail_network, published_asset_catalog, &builder_error);
                    } else if (action == "clearStationPreset") {
                        rail_vertical_slice.clear_station();
                        (void)prime_station_asset_decorators("station preset clear");
                    } else if (action == "clearTrainPreset") {
                        rail_vertical_slice.clear_train();
                    } else if (action == "open") {
                        asset_builder.open = true; asset_builder.error.clear(); asset_builder.status = "Ready";
                    } else if (action == "close") {
                        asset_builder.open = false; asset_builder.preview_mesh = {};
                    } else if (action == "new") {
                        assets::AssetDocument draft{};
                        draft.id = assets::make_asset_uuid();
                        draft.name = "Low-poly Building";
                        draft.materials.push_back({"Facade", "window01_dark", 0.08F, 0.62F, 0.0F});
                        draft.materials.push_back({"Roof", "totan", 0.12F, 0.72F, 0.0F});
                        draft.materials.push_back({"Foundation", "concrete001", 0.04F, 0.86F, 0.0F});
                        assets::AssetObject building;
                        building.id = 1U; building.name = "Building mass";
                        building.position = {0.0F, 6.0F, 0.0F};
                        building.dimensions = {10.0F, 12.0F, 8.0F};
                        building.face_materials = {0U, 0U, 0U, 0U, 1U, 2U};
                        draft.objects.push_back(std::move(building));
                        graphics::RoadRenderMesh preview;
                        if (!assets::validate(draft, &builder_error) ||
                            !load_asset_mesh(draft, 0.0, 0.0, preview, builder_error)) {
                            asset_builder = previous;
                        } else {
                            asset_builder.open = true; asset_builder.draft = std::move(draft);
                            asset_builder.selected.reset(); asset_builder.selected_object = 0U;
                            asset_builder.position_x = 0.0; asset_builder.position_z = 0.0;
                            asset_builder.preview_mesh = std::move(preview); asset_builder.error.clear();
                            asset_builder.status = "Building draft ready";
                        }
                    } else if (action == "loadProject" || action == "load") {
                        assets::AssetUuid project_id{};
                        const auto id_text = web_json_string(message, "projectId").value_or("");
                        const auto project = std::find_if(asset_builder.projects.begin(), asset_builder.projects.end(),
                            [&](const auto& candidate) { return (!id_text.empty() && assets::parse_uuid(id_text, project_id) && candidate.id == project_id); });
                        const auto selected_project = project != asset_builder.projects.end() ? project :
                            (asset_builder.projects.empty() ? asset_builder.projects.end() : std::prev(asset_builder.projects.end()));
                        if (selected_project == asset_builder.projects.end()) builder_error = "No saved Asset Project";
                        else {
                            graphics::RoadRenderMesh preview;
                            if (!load_asset_mesh(*selected_project, asset_builder.position_x,
                                asset_builder.position_z, preview, builder_error)) asset_builder = previous;
                            else {
                                asset_builder.open = true; asset_builder.draft = *selected_project;
                                asset_builder.selected.reset(); asset_builder.selected_object = 0U;
                                asset_builder.preview_mesh = std::move(preview);
                                asset_builder.status = "Project loaded"; asset_builder.error.clear();
                            }
                        }
                    } else if (action == "select") {
                        const auto reference = parse_asset_key(web_json_string(message, "assetKey").value_or(""));
                        const auto* document = reference ? published_asset_catalog.resolve(*reference) : nullptr;
                        if (!reference || document == nullptr) builder_error = "Asset revision is missing";
                        else {
                            graphics::RoadRenderMesh preview;
                            if (!load_asset_mesh(*document, asset_builder.position_x, asset_builder.position_z,
                                preview, builder_error)) asset_builder = previous;
                            else { asset_builder.open = true; asset_builder.draft = *document; asset_builder.selected = *reference;
                                asset_builder.selected_object = 0U; asset_builder.preview_mesh = std::move(preview);
                                asset_builder.status = "Published revision loaded"; asset_builder.error.clear(); }
                        }
                    } else if (action == "selectObject" || action == "addBox" || action == "addPlane" ||
                        action == "addCylinder" || action == "duplicateObject" || action == "deleteObject") {
                        auto draft = document_from_message(asset_builder.draft);
                        std::size_t selected = asset_builder.selected_object;
                        if (action == "selectObject") {
                            if (const auto value = web_json_number(message, "targetObject"); value && *value >= 0.0 &&
                                std::floor(*value) == *value && *value < static_cast<double>(draft.objects.size()))
                                selected = static_cast<std::size_t>(*value);
                            else builder_error = "Object selection is out of range";
                        } else if (action == "deleteObject") {
                            if (draft.objects.size() <= 1U || selected >= draft.objects.size())
                                builder_error = "A project must keep at least one object";
                            else { draft.objects.erase(draft.objects.begin() + static_cast<std::ptrdiff_t>(selected));
                                selected = std::min(selected, draft.objects.size() - 1U); }
                        } else {
                            std::uint32_t next_id = 1U;
                            for (const auto& object : draft.objects) next_id = std::max(next_id, object.id + 1U);
                            assets::AssetObject object;
                            if (action == "duplicateObject" && selected < draft.objects.size()) {
                                object = draft.objects[selected]; object.name += " copy";
                                object.position[0] += object.dimensions[0] + 1.0F;
                            } else {
                                object.kind = action == "addPlane" ? assets::AssetObjectKind::Plane :
                                    (action == "addCylinder" ? assets::AssetObjectKind::Cylinder : assets::AssetObjectKind::Box);
                                object.name = action == "addPlane" ? "Plane" : (action == "addCylinder" ? "Cylinder" : "Box");
                                object.dimensions = object.kind == assets::AssetObjectKind::Plane ?
                                    std::array<float, 3>{8.0F, 0.1F, 8.0F} : std::array<float, 3>{4.0F, 4.0F, 4.0F};
                                object.position[1] = object.kind == assets::AssetObjectKind::Plane ? 0.05F : 2.0F;
                                object.face_materials = {0U, 0U, 0U, 0U, 1U, 2U};
                            }
                            object.id = next_id; draft.objects.push_back(std::move(object));
                            selected = draft.objects.size() - 1U;
                        }
                        graphics::RoadRenderMesh preview;
                        if (builder_error.empty() && (!assets::validate(draft, &builder_error) ||
                            !load_asset_mesh(draft, asset_builder.position_x, asset_builder.position_z,
                                preview, builder_error))) asset_builder = previous;
                        else if (builder_error.empty()) {
                            asset_builder.draft = std::move(draft); asset_builder.selected_object = selected;
                            asset_builder.preview_mesh = std::move(preview); asset_builder.selected.reset();
                            asset_builder.error.clear(); asset_builder.status = "Object updated";
                        }
                    } else if (action == "preview") {
                        auto draft = document_from_message(asset_builder.draft);
                        double preview_x = asset_builder.position_x;
                        double preview_z = asset_builder.position_z;
                        if (const auto value = web_json_number(message, "positionX")) preview_x = *value;
                        if (const auto value = web_json_number(message, "positionZ")) preview_z = *value;
                        if (!std::isfinite(preview_x) || !std::isfinite(preview_z) ||
                            std::abs(preview_x) > 1.0e6 || std::abs(preview_z) > 1.0e6)
                            builder_error = "Asset position is out of range";
                        if (!builder_error.empty() || !assets::validate(draft, &builder_error) || !load_asset_mesh(draft, preview_x, preview_z, asset_builder.preview_mesh, builder_error)) {
                            asset_builder = previous;
                        } else { asset_builder.draft = std::move(draft); asset_builder.position_x = preview_x; asset_builder.position_z = preview_z; asset_builder.error.clear(); asset_builder.status = "Preview"; }
                    } else if (action == "save" || action == "saveAs") {
                        auto draft = document_from_message(asset_builder.draft);
                        if (action == "saveAs") draft.id = assets::make_asset_uuid();
                        if (!assets::validate(draft, &builder_error)) builder_error = builder_error.empty() ? "Invalid asset" : builder_error;
                        else {
                            const auto root = runtime_paths.user_data_root / "assets" / "drafts";
                            std::error_code ec; std::filesystem::create_directories(root, ec);
                            if (ec || !assets::save_document(root / (assets::to_string(draft.id) + ".massetproj"), draft, &builder_error)) builder_error = builder_error.empty() ? "Asset save failed" : builder_error;
                            else {
                                const auto existing = std::find_if(asset_builder.projects.begin(), asset_builder.projects.end(),
                                    [&](const auto& project) { return project.id == draft.id; });
                                if (existing == asset_builder.projects.end()) asset_builder.projects.push_back(draft);
                                else *existing = draft;
                                asset_builder.draft = std::move(draft); asset_builder.selected.reset();
                                asset_builder.status = action == "saveAs" ? "Saved as new Project" : "Project saved";
                            }
                        }
                    } else if (action == "publish") {
                        auto draft = document_from_message(asset_builder.draft);
                        assets::AssetRevision reference{};
                        graphics::RoadRenderMesh validated_mesh;
                        if (!assets::validate(draft, &builder_error) ||
                            !load_asset_mesh(draft, asset_builder.position_x, asset_builder.position_z,
                                validated_mesh, builder_error) ||
                            !published_asset_catalog.publish(draft, runtime_paths.user_data_root / "assets", reference, &builder_error)) builder_error = builder_error.empty() ? "Asset publish failed" : builder_error;
                        else { asset_builder.draft = std::move(draft); asset_builder.selected = reference;
                            asset_builder.preview_mesh = std::move(validated_mesh);
                            growable_building_catalog.append(published_asset_catalog);
                            parcel_buildings.set_growable_asset_catalog(&growable_building_catalog);
                            asset_builder.status = "Published"; asset_builder.error.clear(); }
                    } else if (action == "place") {
                        const auto reference = parse_asset_key(web_json_string(message, "assetKey").value_or(""));
                        const auto* published = reference ? published_asset_catalog.resolve(*reference) : nullptr;
                        if (!reference || published == nullptr) builder_error = "Published asset revision is required";
                        else {
                            graphics::RoadRenderMesh candidate;
                            auto placed = asset_builder.placed_mesh;
                            if (!load_asset_mesh(*published, asset_builder.position_x, asset_builder.position_z, candidate, builder_error) || !append_asset_mesh(placed, candidate)) builder_error = builder_error.empty() ? "Asset placement limit exceeded" : builder_error;
                            else { asset_builder.selected = *reference; asset_builder.preview_mesh = std::move(candidate); asset_builder.placed_mesh = std::move(placed); asset_builder.status = "Placed"; asset_builder.error.clear(); preview_upload_required = true; }
                        }
                    } else { builder_error = "Unknown asset builder action"; }
                    if (!builder_error.empty()) { asset_builder.error = builder_error; asset_builder.status = "Error"; asset_builder = (action == "open" || action == "close") ? asset_builder : previous; asset_builder.error = builder_error; asset_builder.status = "Error"; }
                    else {
                        asset_builder.error.clear();
                        preview_upload_required = true;
                    }
                    continue;
                }
                if (*type == "railLine") {
                    const auto action = web_json_string(message, "action").value_or("");
                    const auto refresh_validation = [&] {
                        rail_line_validation = rail_line_builder.validate(rail_network);
                    };
                    if (action == "back") {
                        const auto result = rail_line_builder.remove_last_stop();
                        if (result.changed) {
                            refresh_validation();
                            rail_line_error = false;
                            const auto* draft = rail_line_builder.draft();
                            const auto count = draft != nullptr ? draft->stops.size() : 0U;
                            rail_line_message = count == 0U ? "Select a coloured station stop point." :
                                count == 1U ? "Choose the next coloured stop point." :
                                "Add more stops or confirm the line.";
                            notification_feed.push("Removed last rail stop", ui::NotificationSeverity::Info, utility_tick);
                        } else if (!result.validation.issues.empty()) {
                            refresh_validation();
                            rail_line_error = true;
                            rail_line_message = std::string(rail::rail_line_issue_message(
                                result.validation.issues.front().code));
                        }
                    } else if (action == "cancel") {
                        rail_line_builder.clear();
                        rail_line_validation = {};
                        rail_line_message.clear();
                        rail_line_error = false;
                        notification_feed.push("Rail line draft cancelled", ui::NotificationSeverity::Info, utility_tick);
                    } else if (action == "finish") {
                        const auto result = rail_line_builder.finalize(rail_network);
                        rail_line_validation = result.validation;
                        if (result.success()) {
                            managed_rail_service = result.service_id;
                            bool service_ready = false;
                            const auto connected_depot = std::find_if(rail_network.depots().begin(),
                                rail_network.depots().end(), [&rail_network](const rail::RailDepot& depot) {
                                    return depot.enabled && rail_network.depot_has_physical_connection(depot.id);
                                });
                            if (connected_depot != rail_network.depots().end()) {
                                service_ready = rail_network.assign_depot(result.service_id,
                                    connected_depot->id) &&
                                    rail_network.assign_trainsets(result.service_id, 1U) &&
                                    rail_network.set_service_state(result.service_id,
                                        rail::RailOperatingState::Active);
                            }
                            if (service_ready) {
                                (void)game_session.record_action(game::TutorialAction::RailServiceCreated, utility_tick);
                                audio_bridge.update_rail_service_count(rail_network.services().size(), utility_tick);
                                notification_feed.push("Rail line activated: Asset > Generate Train starts the visible train",
                                    ui::NotificationSeverity::Info, utility_tick);
                            } else {
                                notification_feed.push("Rail line saved: add a physically connected depot and trainsets to start it",
                                    ui::NotificationSeverity::Warning, utility_tick);
                            }
                            rail_line_validation = {};
                            rail_line_message.clear();
                            rail_line_error = false;
                        } else if (!result.validation.issues.empty()) {
                            rail_line_error = true;
                            rail_line_message = std::string(rail::rail_line_issue_message(
                                result.validation.issues.front().code));
                            notification_feed.push(rail_line_message, ui::NotificationSeverity::Warning, utility_tick);
                        }
                    }
                    preview_upload_required = true;
                    continue;
                }
                if (*type == "loadSave") {
                    if (const auto save_id = web_json_string(message, "id"))
                        (void)load_save_id(*save_id);
                    continue;
                }
                if (*type == "control") {
                    if (const auto name = web_json_string(message, "name")) {
                        if (const auto control = web_ui_control(*name)) apply_ui_control(*control);
                    }
                    continue;
                }
                if (*type == "assist") {
                    if (const auto name = web_json_string(message, "name")) {
                        if (*name == "Anarchy") {
                            construction_anarchy = !construction_anarchy;
                            notification_feed.push(construction_anarchy ?
                                "Anarchy enabled: placement rules ignored; costs still apply" :
                                "Anarchy disabled: normal placement rules restored",
                                construction_anarchy ? ui::NotificationSeverity::Warning :
                                    ui::NotificationSeverity::Info,
                                utility_tick);
                        } else if (*name == "RailSnap") {
                            if (player_ui.category == ui::BuildCategory::Rail) rail_snap_enabled = !rail_snap_enabled;
                        } else if (*name == "FacilityPositionSnap") {
                            if (player_ui.category == ui::BuildCategory::Utilities)
                                utility_facility_position_snap_enabled = !utility_facility_position_snap_enabled;
                        } else if (*name == "FacilityAngleSnap") {
                            if (player_ui.category == ui::BuildCategory::Utilities)
                                utility_facility_angle_snap_enabled = !utility_facility_angle_snap_enabled;
                        } else if (*name == "Snap" || *name == "SnapMaster" || *name == "スナップ") {
                            if (player_ui.category == ui::BuildCategory::Utilities)
                                utility_facility_position_snap_enabled = !utility_facility_position_snap_enabled;
                            else road_tool.toggle_snapping();
                        }
                        else if (*name == "SnapNode") road_tool.toggle_node_snap();
                        else if (*name == "SnapSegment") road_tool.toggle_segment_snap();
                        else if (*name == "Angle" || *name == "SnapGuideline" || *name == "角度")
                            road_tool.toggle_guideline_snap();
                        else if (*name == "SnapOrthogonal") road_tool.toggle_orthogonal_snap();
                        else if (*name == "Length" || *name == "SnapLength" || *name == "長さ")
                            road_tool.toggle_length_snap();
                        else if (*name == "SnapGrid") road_tool.toggle_grid_snap();
                        else if (*name == "GridMode") {
                            if (player_ui.category == ui::BuildCategory::Zoning) {
                                zoning_tool.set_alignment_mode(land_use::ZoningAlignmentMode::Grid);
                                zoning_tool.set_cell_size(1.0);
                                zoning_tool.set_frontage_depth(zoning_frontage_depth);
                            }
                            else road_tool.toggle_grid_snap();
                        } else if (*name == "FreeMode") {
                            if (player_ui.category == ui::BuildCategory::Zoning) {
                                zoning_tool.set_alignment_mode(land_use::ZoningAlignmentMode::Free);
                                zoning_tool.set_cell_size(1.0);
                            }
                            else road_tool.set_mode(transport::RoadToolMode::Freeform);
                        }
                        else if (*name == "Brush") zoning_tool.set_mode(land_use::ZoningToolMode::Brush);
                        else if (*name == "Marquee") zoning_tool.set_mode(land_use::ZoningToolMode::Marquee);
                        else if (*name == "Fill") zoning_tool.set_mode(land_use::ZoningToolMode::Fill);
                        else if (*name == "Rotate") {
                            if (utility_facility_mode) utility_facility_rotation += 3.14159265358979323846 * 0.5;
                            else civic_placement_rotation += 3.14159265358979323846 * 0.5;
                        }
                        else if (*name == "Parallel" || *name == "並行") road_tool.toggle_parallel();
                        else if (*name == "RoadGrid")
                            road_tool.set_mode(transport::RoadToolMode::Grid);
                        else if (*name == "Straight") {
                            if (player_ui.category == ui::BuildCategory::Rail) {
                                rail_curve_mode = false;
                                rail_pending_start.reset();
                                rail_pending_start_snap.reset();
                                rail_pending_control.reset();
                            } else road_tool.set_mode(transport::RoadToolMode::Straight);
                        }
                        else if (*name == "Curve" || *name == "曲面") {
                            if (player_ui.category == ui::BuildCategory::Rail) {
                                rail_curve_mode = true;
                                rail_pending_start.reset();
                                rail_pending_start_snap.reset();
                                rail_pending_control.reset();
                            } else road_tool.set_mode(transport::RoadToolMode::Curve);
                        }
                        preview_upload_required = true;
                    }
                    continue;
                }
                if (*type == "speed") {
                    const auto value = web_json_number(message, "value").value_or(1.0);
                    const auto rounded = static_cast<unsigned int>(std::clamp(
                        std::round(value), 0.0, 255.0));
                    const auto requested = static_cast<ui::SimulationSpeed>(rounded);
                    if (ui::valid_simulation_speed(requested))
                        player_commands.enqueue(ui::SetSimulationSpeedCommand{requested});
                    continue;
                }
                const auto scale_pointer = [&](std::string_view coordinate,
                    std::string_view extent, std::uint32_t native_extent) {
                    const double css_coordinate = web_json_number(message, coordinate).value_or(0.0);
                    const double css_extent = std::max(1.0,
                        web_json_number(message, extent).value_or(static_cast<double>(native_extent)));
                    return static_cast<std::int32_t>(std::lround(css_coordinate *
                        static_cast<double>(native_extent) / css_extent));
                };
                if (*type == "pointer") {
                    const auto phase = web_json_string(message, "phase");
                    if (!phase) continue;
                    const auto x = scale_pointer("x", "viewportWidth", window.width());
                    const auto y = scale_pointer("y", "viewportHeight", window.height());
                    const auto button_value = web_json_number(message, "button").value_or(0.0);
                    const auto button = static_cast<std::uint8_t>(std::clamp(button_value, 0.0, 2.0));
                    if (*phase == "move") window.inject_mouse_move(x, y);
                    else window.inject_mouse_button(button, *phase == "down", x, y);
                    continue;
                }
                if (*type == "wheel") {
                    window.inject_mouse_move(
                        scale_pointer("x", "viewportWidth", window.width()),
                        scale_pointer("y", "viewportHeight", window.height()));
                    window.inject_mouse_wheel(static_cast<float>(
                        std::clamp(web_json_number(message, "delta").value_or(0.0), -8.0, 8.0)));
                    continue;
                }
                if (*type == "key") {
                    const auto phase = web_json_string(message, "phase");
                    const double key_value = web_json_number(message, "key").value_or(0.0);
                    if (phase && key_value >= 0.0 && key_value <= 255.0)
                        window.inject_key(static_cast<std::uint8_t>(key_value), *phase == "down");
                }
            }
        };
        // A playable fixture is already a fully initialized game. Starting a
        // second blank game here would discard it just before the first frame.
        if (web_ui_enabled && !playable_city_fixture) start_new_game();
#endif
        while (window.pump_messages()) {
            METROPLEX_ZONE_SCOPED("frame");
            terrain_visual_refreshed_this_frame = false;
            const auto frame_time = std::chrono::steady_clock::now();
            const double raw_frame_delta = std::max(0.0,
                std::chrono::duration<double>(frame_time - last_frame_time).count());
            const double frame_delta = std::clamp(raw_frame_delta, 0.0, 0.10);
            last_frame_time = frame_time;
            solar_clock.advance(frame_delta, !forced_time_of_day && game_active &&
                player_ui.screen == ui::UiScreen::City &&
                player_ui.speed != ui::SimulationSpeed::Paused);
            // These diagnostics only describe work done by this loop iteration.
            // They are emitted for long benchmark frames so a train pose update
            // cannot be mistaken for a capture, terrain, or Present stall.
            std::size_t frame_simulation_steps = 0U;
            bool frame_rail_train_active = false;
            std::uint64_t frame_rail_slice_revision = rail_vertical_slice.revision();
            std::uint64_t frame_rail_static_slice_revision =
                rail_vertical_slice.static_visual_revision();
            std::uint64_t frame_rail_train_visual_revision =
                rail_vertical_slice.train_visual_revision();
            bool frame_rail_mesh_rebuilt = false;
            bool frame_rail_mesh_rebuild_network_changed = false;
            bool frame_rail_mesh_rebuild_bounds_changed = false;
            bool frame_rail_mesh_rebuild_slice_revision_changed = false;
            double frame_rail_mesh_build_ms = 0.0;
            double frame_rail_mesh_append_ms = 0.0;
            double frame_rail_mesh_set_ms = 0.0;
            std::size_t frame_rail_mesh_vertices = 0U;
            std::size_t frame_rail_mesh_indices = 0U;
            std::size_t frame_rail_mesh_upload_bytes = 0U;
            bool frame_rail_train_mesh_rebuilt = false;
            double frame_rail_train_mesh_build_ms = 0.0;
            double frame_rail_train_mesh_set_ms = 0.0;
            std::size_t frame_rail_train_mesh_vertices = 0U;
            std::size_t frame_rail_train_mesh_indices = 0U;
            std::size_t frame_rail_train_mesh_upload_bytes = 0U;
            benchmark_capture_path.reset();
            benchmark_capture_band.clear();
            bool ui_hover_changed = false;
            // Start accounting before simulation-driven overview/page updates so
            // their allocations cannot be reset out of the benchmark sample.
            renderer.begin_resource_uploads();
            bool native_player_ui_visible = true;
#if defined(METROPLEX_WEB_UI_AVAILABLE)
            if (web_ui_enabled) {
                process_web_ui_messages();
                // The WebView owns every product screen, including New World,
                // Settings, and Demo Ending. Never reveal the legacy native
                // UI while switching screens or waiting for WebView readiness.
                native_player_ui_visible = false;
                if (!web_ui.visible()) {
                    web_ui.set_visible(true);
                    last_ui_build_time = std::chrono::steady_clock::time_point::min();
                }
            }
#endif
            transport::RoadWorldPosition cursor{};
            transport::RoadWorldPosition rail_cursor{};
            std::optional<rail::RailSnapTarget> rail_cursor_snap;
            std::vector<RailWorldPoint> rail_current_path;
            std::vector<RailWorldPoint> rail_current_paired_path;
            bool rail_current_path_auto_curve = false;
            bool rail_current_path_valid = true;
            bool rail_current_path_has_station_pair = false;
            bool rail_current_path_single_approach = false;
            std::string_view rail_current_path_reason = "Ready";
            double cursor_surface_elevation = 0.0;
            bool cursor_on_road_surface = false;
            bool cursor_on_elevated_surface = false;
            bool road_pointer_active = false;
            {
                METROPLEX_ZONE_SCOPED("simulation");
                METROPLEX_ZONE_SCOPED("world update");
                process_player_commands();
                if (player_ui.screen == ui::UiScreen::MainMenu) {
                    player_ui.saved_game_available = save_manager.continue_save_id().has_value();
                }
                std::optional<ui::UiControlId> next_hover;
                if (native_player_ui_visible) {
                    const auto hover_layout = ui::build_player_ui_layout(
                        window.width(), window.height(), player_ui);
                    for (auto it = hover_layout.controls.rbegin();
                        it != hover_layout.controls.rend(); ++it) {
                        if (it->enabled && it->bounds.contains(
                                static_cast<float>(window.mouse_x()),
                                static_cast<float>(window.mouse_y()))) {
                            next_hover = it->id;
                            break;
                        }
                    }
                }
                ui_hover_changed = next_hover != player_ui.hovered_control;
                player_ui.hovered_control = next_hover;
                if (!ui_icon_capture_path.empty()) {
                    const auto showcase_hover = ui_icon_capture_mode == L"zoning" ?
                        ui::UiControlId::ZoneCommercial : ui_icon_capture_mode == L"civic" ?
                        ui::UiControlId::CivicHealthcare : ui::UiControlId::Roads;
                    ui_hover_changed = ui_hover_changed ||
                        player_ui.hovered_control != showcase_hover;
                    force_ui_icon_showcase();
                }
                benchmark_overview_updated = false;
                benchmark_overview_ms = 0.0;
                benchmark_ui_build_ms = 0.0;
                benchmark_terrain_cache_executed = false;
                benchmark_water_hydrology_executed = false;
                const double benchmark_elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - benchmark_started_at).count();
                benchmark_frame_scenario_time = benchmark_game_started ? benchmark_elapsed - benchmark_game_start_seconds : -1.0;
                if (render_benchmark && !benchmark_game_started && benchmark_elapsed >= 3.0) {
                    start_new_game();
                    benchmark_game_started = true;
                    benchmark_game_start_seconds = benchmark_elapsed;
                    benchmark_world_authority_ready = benchmark_elapsed;
                    core::log(core::LogLevel::Info, "Render benchmark: automated New Game started");
                }
                double ray_origin[3]{}; double ray_direction[3]{};
                camera.screen_ray(window.mouse_x(), window.mouse_y(), window.width(), window.height(), ray_origin, ray_direction);
                const auto terrain_pick = graphics::pick_terrain_ray(terrain_heightfield, ray_origin, ray_direction);
                const auto projected_cursor = camera.screen_to_world(window.mouse_x(), window.mouse_y(), window.width(), window.height());
                cursor = {terrain_pick.status == terrain::TerrainSampleStatus::Resident ? terrain_pick.world_x : projected_cursor.x,
                    terrain_pick.status == terrain::TerrainSampleStatus::Resident ? terrain_pick.world_z : projected_cursor.y};
                cursor_surface_elevation = terrain_pick.status == terrain::TerrainSampleStatus::Resident ?
                    static_cast<double>(terrain_pick.height) : static_cast<double>(
                        terrain_heightfield.sample_render_height(cursor.x, cursor.y));
                road_tool.set_magnetic_target(std::nullopt);
                road_pointer_active = game_active && player_ui.screen == ui::UiScreen::City &&
                    utility_mode == UtilityMode::Road && player_ui.tool == ui::PlayerTool::Road;
                const auto& road_snap = road_tool.snap_settings();
                if (road_pointer_active && road_snap.enabled && (road_snap.node || road_snap.segment)) {
                    const auto magnetic_margin = std::clamp(camera.world_height * 0.006, 0.5, 3.0);
                    const auto road_hit = terrain::find_road_surface_ray(terrain_heightfield,
                        road_source, ray_origin, ray_direction, magnetic_margin,
                        &terrain_road_dependencies);
                    double terrain_ray_distance = std::numeric_limits<double>::infinity();
                    if (terrain_pick.status == terrain::TerrainSampleStatus::Resident) {
                        terrain_ray_distance =
                            (terrain_pick.world_x - ray_origin[0]) * ray_direction[0] +
                            (static_cast<double>(terrain_pick.height) - ray_origin[1]) * ray_direction[1] +
                            (terrain_pick.world_z - ray_origin[2]) * ray_direction[2];
                    }
                    // Only a road surface in front of the terrain may capture the
                    // pointer. The target itself is the centreline, producing the
                    // visible Cities-style magnetic pull and exact segment split.
                    if (road_hit && road_hit->ray_distance <= terrain_ray_distance + 0.20) {
                        cursor = road_hit->position;
                        cursor_surface_elevation = road_hit->elevation;
                        cursor_on_road_surface = true;
                        if (const auto* hit_segment = road_source.find_segment(road_hit->segment_id)) {
                            cursor_on_elevated_surface =
                                hit_segment->grade == transport::RoadGrade::GradeSeparated ||
                                hit_segment->elevation_mode == transport::RoadElevationMode::Fixed;
                        }
                        road_tool.set_magnetic_target(road_hit->position);
                    }
                }
                // Rail snapping uses the authoritative topology, including
                // station-track ports. The chosen coordinate is passed back to
                // RailNetwork unchanged, so visual alignment and routing use
                // the same node rather than a screen-space approximation.
                rail_cursor = cursor;
                const bool rail_track_active = player_ui.category == ui::BuildCategory::Rail &&
                    player_ui.tool == ui::PlayerTool::Rail &&
                    (player_ui.active_option == ui::UiControlId::RailTrack ||
                     player_ui.active_option == ui::UiControlId::RailTrackSingle ||
                      player_ui.active_option == ui::UiControlId::RailTrackDouble ||
                      player_ui.active_option == ui::UiControlId::RailTrackElevated ||
                      player_ui.active_option == ui::UiControlId::RailTrackUnderground);
                const bool rail_depot_active = player_ui.category == ui::BuildCategory::Rail &&
                    player_ui.tool == ui::PlayerTool::Rail &&
                    player_ui.active_option == ui::UiControlId::RailDepot;
                const auto rail_active_elevation = player_ui.active_option == ui::UiControlId::RailTrackElevated ?
                    rail::RailElevationMode::Elevated : player_ui.active_option == ui::UiControlId::RailTrackUnderground ?
                    rail::RailElevationMode::Underground : rail::RailElevationMode::Surface;
                if ((rail_track_active || rail_depot_active) && rail_snap_enabled) {
                    const auto snap_elevation = rail_depot_active ?
                        rail::RailElevationMode::Surface : rail_active_elevation;
                    const double station_port_snap_radius = std::clamp(camera.world_height * 0.009,
                        rail_station_port_snap_minimum_radius, rail_station_port_snap_maximum_radius);
                    // A station throat is a small target at close zoom. Prefer
                    // its real topology port over a visually adjacent free end
                    // so a rail that looks connected cannot silently be built
                    // as a disconnected near miss. Ordinary rail nodes retain
                    // the tighter existing magnetic radius below.
                    rail_cursor_snap = rail_network.find_snap_target({cursor.x, cursor.y,
                        station_port_snap_radius, snap_elevation, false,
                        rail_track_active || rail_depot_active, false});
                    if (!rail_cursor_snap) {
                        const double generic_snap_radius = std::clamp(camera.world_height * 0.006,
                            0.75, 3.0);
                        rail_cursor_snap = rail_network.find_snap_target({cursor.x, cursor.y,
                            generic_snap_radius, snap_elevation, true, false, false});
                    }
                    if (rail_cursor_snap) {
                        rail_cursor = {rail_cursor_snap->x, rail_cursor_snap->z};
                    }
                }
                if (rail_track_active && rail_pending_start) {
                    // These values describe the current cursor proposal, not
                    // the construction gesture as a whole. Reset them before
                    // sampling so a prior station-port pair or invalid reason
                    // cannot leak into a later free/node endpoint preview.
                    rail_current_paired_path.clear();
                    rail_current_path_auto_curve = false;
                    rail_current_path_valid = true;
                    rail_current_path_has_station_pair = false;
                    rail_current_path_single_approach = false;
                    rail_current_path_reason = "Ready";
                    const auto endpoint_tangent = [&](const RailWorldPoint& endpoint,
                        const std::optional<rail::RailSnapTarget>& snap,
                        const std::array<double, 2U>& chord_direction)
                        -> std::optional<std::array<double, 2U>> {
                        if (!snap || snap->kind == rail::RailSnapKind::None) return std::nullopt;
                        std::array<double, 2U> selected{};
                        bool found = false;
                        if (snap->kind == rail::RailSnapKind::StationPort) {
                            // The station topology uses a fixed east-west axis;
                            // end 0 is the west throat and end 1 the east throat.
                            selected = snap->end_index == 0U ? std::array<double, 2U>{1.0, 0.0} :
                                std::array<double, 2U>{-1.0, 0.0};
                            found = true;
                        } else if (snap->kind == rail::RailSnapKind::Node) {
                            double best_alignment = -1.0;
                            rail::RailEdgeId best_edge = std::numeric_limits<rail::RailEdgeId>::max();
                            for (const auto& edge : rail_network.edges()) {
                                if (!edge.enabled || edge.elevation_mode != rail_active_elevation ||
                                    (edge.from != snap->node_id && edge.to != snap->node_id)) continue;
                                const auto other_id = edge.from == snap->node_id ? edge.to : edge.from;
                                const auto other = std::find_if(rail_network.nodes().begin(), rail_network.nodes().end(),
                                    [other_id](const auto& node) { return node.id == other_id; });
                                if (other == rail_network.nodes().end()) continue;
                                double dx = endpoint.x - other->x;
                                double dz = endpoint.y - other->z;
                                const double length = std::hypot(dx, dz);
                                if (length <= 1.0e-8) continue;
                                dx /= length;
                                dz /= length;
                                const double alignment = std::abs(dx * chord_direction[0] + dz * chord_direction[1]);
                                if (!found || alignment > best_alignment + 1.0e-9 ||
                                    (std::abs(alignment - best_alignment) <= 1.0e-9 && edge.id < best_edge)) {
                                    selected = {dx, dz};
                                    best_alignment = alignment;
                                    best_edge = edge.id;
                                    found = true;
                                }
                            }
                        }
                        if (!found) return std::nullopt;
                        if (selected[0] * chord_direction[0] + selected[1] * chord_direction[1] < 0.0) {
                            selected[0] = -selected[0];
                            selected[1] = -selected[1];
                        }
                        return selected;
                    };
                    const double dx = rail_cursor.x - rail_pending_start->x;
                    const double dz = rail_cursor.y - rail_pending_start->y;
                    const double direct_length = std::hypot(dx, dz);
                    if (rail_curve_mode && rail_pending_control) {
                        rail_current_path = rail_sample_quadratic(*rail_pending_start,
                            *rail_pending_control, rail_cursor);
                    } else {
                        rail_current_path = {*rail_pending_start, rail_cursor};
                        if (!rail_curve_mode && direct_length >= 4.0) {
                            const std::array<double, 2U> chord_direction{dx / direct_length, dz / direct_length};
                            const auto start_tangent = endpoint_tangent(*rail_pending_start,
                                rail_pending_start_snap, chord_direction);
                            const auto end_tangent = endpoint_tangent(rail_cursor,
                                rail_cursor_snap, chord_direction);
                            const auto tangent_is_modest = [&chord_direction](const auto& tangent) {
                                const double cosine = std::clamp(tangent[0] * chord_direction[0] +
                                    tangent[1] * chord_direction[1], -1.0, 1.0);
                                return std::acos(cosine) * 180.0 / 3.14159265358979323846 <=
                                    rail_auto_curve_maximum_angle_degrees;
                            };
                            if ((!start_tangent || tangent_is_modest(*start_tangent)) &&
                                (!end_tangent || tangent_is_modest(*end_tangent)) &&
                                (start_tangent || end_tangent)) {
                                const double handle = std::clamp(direct_length * 0.34, 1.2, 8.0);
                                const auto start_direction = start_tangent.value_or(chord_direction);
                                const auto end_direction = end_tangent.value_or(chord_direction);
                                rail_current_path = rail_sample_cubic(*rail_pending_start,
                                    {rail_pending_start->x + start_direction[0] * handle,
                                        rail_pending_start->y + start_direction[1] * handle},
                                    {rail_cursor.x - end_direction[0] * handle,
                                        rail_cursor.y - end_direction[1] * handle}, rail_cursor);
                                rail_current_path_auto_curve = true;
                            }
                        }
                    }
                    rail_current_path_valid = rail_path_has_constructible_segments(rail_current_path);
                    if (!rail_current_path_valid) rail_current_path_reason = "TooShort";

                    const bool double_track =
                        player_ui.active_option == ui::UiControlId::RailTrackDouble;
                    const auto is_station_port = [](const std::optional<rail::RailSnapTarget>& snap) {
                        return snap && snap->kind == rail::RailSnapKind::StationPort;
                    };
                    const auto is_non_port_snap = [&is_station_port](
                        const std::optional<rail::RailSnapTarget>& snap) {
                        return snap.has_value() && !is_station_port(snap);
                    };
                    const bool start_station_port = is_station_port(rail_pending_start_snap);
                    const bool end_station_port = is_station_port(rail_cursor_snap);
                    const bool generic_node_endpoint = is_non_port_snap(rail_pending_start_snap) ||
                        is_non_port_snap(rail_cursor_snap);
                    const bool crossed_station_pair = start_station_port && end_station_port &&
                        rail_pending_start_snap->track_index != rail_cursor_snap->track_index;
                    if (double_track && rail_current_path_valid &&
                        (start_station_port || end_station_port) && generic_node_endpoint) {
                        // There is no companion for a generic topology node.
                        // Reject this mixed request instead of claiming that a
                        // double station approach was built while only one rail
                        // reaches the existing node.
                        rail_current_path_valid = false;
                        rail_current_path_reason = "PairedPortRequiresFreeOrPort";
                    } else if (double_track && rail_current_path_valid && crossed_station_pair) {
                        // Pairing unlike tracks would create an X crossing in
                        // the approach. Turnout/crossing topology is not part
                        // of this vertical slice, so reject it explicitly.
                        rail_current_path_valid = false;
                        rail_current_path_reason = "PairedPortTrackMismatch";
                    } else if (double_track && rail_current_path_valid &&
                        (start_station_port || end_station_port)) {
                        const auto paired_start = start_station_port ?
                            rail_network.parallel_station_port(*rail_pending_start_snap) :
                            std::optional<rail::RailStationPort>{};
                        const auto paired_end = end_station_port ?
                            rail_network.parallel_station_port(*rail_cursor_snap) :
                            std::optional<rail::RailStationPort>{};
                        if ((start_station_port && !paired_start) ||
                            (end_station_port && !paired_end)) {
                            // A port snap identifies an actual station rail. Do
                            // not silently offset the other rail away from it.
                            rail_current_path_valid = false;
                            rail_current_path_reason = "PairedPortUnavailable";
                        } else {
                            const auto paired_start_point = paired_start ?
                                std::optional<RailWorldPoint>{{paired_start->x, paired_start->z}} :
                                std::optional<RailWorldPoint>{};
                            const auto paired_end_point = paired_end ?
                                std::optional<RailWorldPoint>{{paired_end->x, paired_end->z}} :
                                std::optional<RailWorldPoint>{};
                            rail_current_paired_path = rail_paired_station_path(rail_current_path,
                                paired_start_point, paired_end_point);
                            if (!rail_path_has_constructible_segments(rail_current_paired_path)) {
                                rail_current_path_valid = false;
                                rail_current_path_reason = "PairedPathInvalid";
                            } else {
                                rail_current_path_has_station_pair = true;
                            }
                        }
                    }
                    // A generic node is one real rail, so a node-only snap
                    // remains a deliberate single approach. A station port
                    // either gets the paired construction above or fails
                    // visibly; the mixed port/node case is never downgraded.
                    rail_current_path_single_approach = double_track &&
                        !rail_current_path_has_station_pair &&
                        !start_station_port && !end_station_port && generic_node_endpoint;
                    if (!construction_anarchy && rail_current_path_valid) {
                        constexpr double single_track_occupied_half_width = 1.70;
                        const double primary_half_width = double_track &&
                                !rail_current_path_has_station_pair ?
                            4.40 : single_track_occupied_half_width;
                        const bool primary_occupied = occupied_corridor_intersects(
                            rail_current_path, primary_half_width);
                        const bool paired_occupied = rail_current_path_has_station_pair &&
                            occupied_corridor_intersects(rail_current_paired_path,
                                single_track_occupied_half_width);
                        if (primary_occupied || paired_occupied) {
                            rail_current_path_valid = false;
                            rail_current_path_reason = "BuildingOccupied";
                        }
                    }
                }
                if (terrain_tool_mode != TerrainToolMode::None) {
                    const auto operation = terrain_tool_mode == TerrainToolMode::Lower ?
                        terrain::TerrainEditOperation::Lower :
                        terrain_tool_mode == TerrainToolMode::Level ? terrain::TerrainEditOperation::Level :
                        terrain_tool_mode == TerrainToolMode::Smooth ? terrain::TerrainEditOperation::Smooth :
                        terrain_tool_mode == TerrainToolMode::Slope ? terrain::TerrainEditOperation::Slope :
                        terrain::TerrainEditOperation::Raise;
                    const auto start = terrain_slope_start.value_or(cursor);
                    const auto start_height = terrain_slope_start ? terrain_slope_start_height : cursor_surface_elevation;
                    const auto target_height = terrain_tool_mode == TerrainToolMode::Level ?
                        terrain_level_height.value_or(cursor_surface_elevation) : start_height;
                    terrain::TerrainBrush next_brush{operation, start.x, start.y,
                        terrain_brush_radius, terrain_brush_strength, target_height,
                        terrain_brush_falloff, cursor.x, cursor.y, cursor_surface_elevation};
                    const bool moved = next_brush.center_x != current_terrain_brush.center_x ||
                        next_brush.center_z != current_terrain_brush.center_z ||
                        next_brush.end_x != current_terrain_brush.end_x ||
                        next_brush.end_z != current_terrain_brush.end_z ||
                        next_brush.radius != current_terrain_brush.radius ||
                        next_brush.strength != current_terrain_brush.strength ||
                        next_brush.operation != current_terrain_brush.operation ||
                        next_brush.falloff != current_terrain_brush.falloff;
                    current_terrain_brush = next_brush;
                    terrain_brush_preview = terrain::preview_terrain_brush(
                        terrain_heightfield, current_terrain_brush);
                    if (moved) preview_upload_required = true;
                } else {
                    terrain_brush_preview = {};
                }
                if (zoning_view && zoning_mode) {
                    const auto hover_x = static_cast<std::int64_t>(std::floor(cursor.x));
                    const auto hover_z = static_cast<std::int64_t>(std::floor(cursor.y));
                    if (hover_x != zoning_hover_cell_x || hover_z != zoning_hover_cell_z) {
                        zoning_hover_cell_x = hover_x;
                        zoning_hover_cell_z = hover_z;
                        preview_upload_required = true;
                    }
                }
                const auto previous_preview = road_tool.preview_request();
                road_tool.move(cursor);
                if (road_tool.placing()) apply_road_height_profile(cursor,
                    cursor_on_road_surface ? std::optional<double>{cursor_surface_elevation} : std::nullopt,
                    cursor_on_elevated_surface);
                if (zoning_tool.active()) {
                    zoning_tool.move(cursor.x, cursor.y);
                    zoning_tool.set_grid_cells(road_frontage_grid(road_source, cursor.x, cursor.y,
                        zoning_frontage_depth,
                        zoning_tool.mode() == land_use::ZoningToolMode::Fill ? 48.0 : 16.0));
                    preview_upload_required = true;
                }
                civic_placement_preview = {};
                if (civic_placement_mode) {
                    civic_obstacles.clear();
                    civic_obstacles.reserve(visual_civic.facilities().size());
                    for (const auto& facility : visual_civic.facilities()) {
                        const auto size = facility.archetype == civic::CivicFacilityArchetype::Major ? 1.5 : 1.0;
                        civic_obstacles.push_back({static_cast<double>(facility.chunk.x),
                            static_cast<double>(facility.chunk.y), size, size, 0.0});
                    }
                    const placement::PlacementRequest request{
                        cursor.x, cursor.y, civic_placement_rotation, 1.0, 1.0, civic_preview_cost, 25.0, 500.0, 0.85, 3.0, true, true};
                    civic_placement_preview = placement::solve(request, road_source, civic_obstacles,
                        construction_anarchy ? placement::PlacementRules{false, false} :
                            placement::PlacementRules{});
                    if (civic_placement_preview.valid && civic_preview_cost > visual_finance.available_construction_cash() + 1.0e-6) {
                        civic_placement_preview.valid = false;
                        civic_placement_preview.failure = placement::PlacementFailure::InsufficientFunds;
                        civic_placement_preview.reason = "InsufficientFunds";
                    }
                    preview_upload_required = true;
                }
                utility_facility_preview = {};
                if (utility_facility_mode) {
                    civic_obstacles.clear();
                    civic_obstacles.reserve(visual_civic.facilities().size() + utility_facility_placements.size());
                    for (const auto& facility : visual_civic.facilities()) {
                        const auto size = facility.archetype == civic::CivicFacilityArchetype::Major ? 1.5 : 1.0;
                        civic_obstacles.push_back({static_cast<double>(facility.chunk.x),
                            static_cast<double>(facility.chunk.y), size, size, 0.0});
                    }
                    for (const auto& facility : utility_facility_placements)
                        civic_obstacles.push_back({facility.x, facility.z, facility.width, facility.depth, facility.rotation});
                    const auto [width, depth] = utility_facility_dimensions(*utility_facility_mode);
                    const auto preview_x = ui_icon_capture_mode == L"utility" && !ui_icon_capture_path.empty() ? 0.0 : cursor.x;
                    const auto preview_z = ui_icon_capture_mode == L"utility" && !ui_icon_capture_path.empty() ? 20.0 : cursor.y;
                    placement::PlacementRequest request{};
                    request.x = preview_x;
                    request.z = preview_z;
                    request.rotation = utility_facility_rotation;
                    request.width = width;
                    request.depth = depth;
                    request.construction_cost = utility_facility_cost;
                    request.upkeep_cost = 25.0;
                    request.capacity = 250.0;
                    request.service_coverage = 0.85;
                    request.road_connection_radius = 3.0;
                    request.align_to_road = utility_facility_angle_snap_enabled;
                    request.require_road_connection = true;
                    request.snap_to_road = utility_facility_position_snap_enabled;
                    utility_facility_preview = placement::solve(request, road_source, civic_obstacles,
                        construction_anarchy ? placement::PlacementRules{false, false} :
                            placement::PlacementRules{});
                    if (utility_facility_preview.valid &&
                        utility_facility_cost > visual_finance.available_construction_cash() + 1.0e-6) {
                        utility_facility_preview.valid = false;
                        utility_facility_preview.failure = placement::PlacementFailure::InsufficientFunds;
                        utility_facility_preview.reason = "InsufficientFunds";
                    }
                    preview_upload_required = true;
                }
                if (road_tool.placing() && (previous_preview.points.empty() || previous_preview.points.back().x != cursor.x || previous_preview.points.back().y != cursor.y)) preview_upload_required = true;
                if (road_pointer_active != uploaded_road_cursor_active ||
                    (road_pointer_active &&
                        (cursor.x != uploaded_road_cursor.x || cursor.y != uploaded_road_cursor.y ||
                         cursor_surface_elevation != uploaded_road_cursor_elevation ||
                         cursor_on_road_surface != uploaded_road_cursor_on_surface))) {
                    preview_upload_required = true;
                    uploaded_road_cursor = cursor;
                    uploaded_road_cursor_elevation = cursor_surface_elevation;
                    uploaded_road_cursor_active = road_pointer_active;
                    uploaded_road_cursor_on_surface = cursor_on_road_surface;
                }
                const auto rail_track_option = player_ui.active_option == ui::UiControlId::RailTrack ||
                    player_ui.active_option == ui::UiControlId::RailTrackSingle ||
                    player_ui.active_option == ui::UiControlId::RailTrackDouble ||
                    player_ui.active_option == ui::UiControlId::RailTrackElevated ||
                    player_ui.active_option == ui::UiControlId::RailTrackUnderground;
                const bool rail_preview_active = game_active &&
                    player_ui.screen == ui::UiScreen::City &&
                    player_ui.category == ui::BuildCategory::Rail &&
                    player_ui.tool == ui::PlayerTool::Rail &&
                    ((rail_track_option && rail_pending_start.has_value()) ||
                      ((player_ui.active_option == ui::UiControlId::RailService ||
                        player_ui.active_option == ui::UiControlId::RailServiceRapid) &&
                       rail_line_builder.active()));
                if (rail_preview_active != uploaded_rail_preview_active ||
                    (rail_preview_active && (rail_cursor.x != uploaded_rail_preview_cursor.x ||
                        rail_cursor.y != uploaded_rail_preview_cursor.y))) {
                    uploaded_rail_preview_active = rail_preview_active;
                    uploaded_rail_preview_cursor = rail_cursor;
                    preview_upload_required = true;
                }
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                if (window.consume_key(VK_SNAPSHOT)) arm_ui_screenshot();
#endif
                for (std::size_t digit = 0U; digit < ui::simulation_speed_digit_presets.size(); ++digit) {
                    const auto top_row_key = static_cast<std::uint8_t>('0' + digit);
                    const auto numpad_key = static_cast<std::uint8_t>(VK_NUMPAD0 + digit);
                    if (window.consume_key(top_row_key) || window.consume_key(numpad_key))
                        player_commands.enqueue(ui::SetSimulationSpeedCommand{
                            ui::simulation_speed_for_digit(digit)});
                }
                if (window.consume_key('V')) apply_ui_control(ui::UiControlId::TrainCabView);
                if (window.consume_key(VK_SPACE)) player_commands.enqueue(ui::SetSimulationSpeedCommand{
                    player_ui.speed == ui::SimulationSpeed::Paused ? ui::SimulationSpeed::One : ui::SimulationSpeed::Paused});
                if (window.consume_key('O')) { road_tool.toggle_one_way(); preview_upload_required = true; }
                if (window.consume_key('G')) { road_tool.toggle_grade(); preview_upload_required = true; }
                if (window.consume_key('C')) { road_tool.toggle_mode(); preview_upload_required = true; }
                if (window.consume_key('B')) { road_height_offset = 6.0; preview_upload_required = true; }
                if (window.consume_key('T')) { road_height_offset = -3.0; preview_upload_required = true; }
                if (window.consume_key('N')) { road_height_offset = 0.0; preview_upload_required = true; }
                if (window.consume_key(VK_OEM_4)) {
                    road_height_offset = std::min(30.0, road_height_offset + 1.0);
                    preview_upload_required = true;
                }
                if (window.consume_key(VK_OEM_6)) {
                    road_height_offset = std::max(-12.0, road_height_offset - 1.0);
                    preview_upload_required = true;
                }
                if (window.consume_key('A')) { road_tool.toggle_angle_snap(); preview_upload_required = true; }
                if (window.consume_key('L')) { road_tool.toggle_length_snap(); preview_upload_required = true; }
                if (window.consume_key('X')) { road_tool.toggle_grid_snap(); preview_upload_required = true; }
                if (window.consume_key('P')) { road_tool.toggle_parallel(); preview_upload_required = true; }
                if (window.consume_key(VK_TAB) && civic_placement_mode) {
                    civic_placement_rotation += 3.14159265358979323846 * 0.5;
                    preview_upload_required = true;
                }
                road_preview_state = {};
                road_grid_preview_states.clear();
                road_grid_preview_requests.clear();
                road_preview_cost = 0.0;
                road_preview_funds_ok = true;
                if (road_tool.placing()) {
                    if (road_tool.mode() == transport::RoadToolMode::Grid &&
                        road_tool.grid_width_locked()) {
                        const auto layout = road_tool.grid_layout();
                        if (layout.valid) {
                            std::vector<transport::RoadPlacementRequest> configured;
                            configured.reserve(layout.roads.size());
                            for (const auto& request : layout.roads)
                                configured.push_back(configure_road_request(request));
                            auto evaluated = evaluate_build_road_grid(configured);
                            road_grid_preview_states = std::move(evaluated.previews);
                            road_grid_preview_requests = std::move(evaluated.requests);
                            road_preview_cost = evaluated.cost;
                            if (!road_grid_preview_states.empty())
                                road_preview_state = road_grid_preview_states.front();
                            road_preview_state.valid = evaluated.valid;
                            road_preview_state.reason = evaluated.reason;
                            road_preview_state.distance = layout.width + layout.depth;
                        } else {
                            road_preview_state.valid = false;
                            road_preview_state.reason = layout.error;
                        }
                    } else {
                        auto evaluated = evaluate_build_road(configure_road_request(road_tool.preview_request()));
                        road_preview_state = std::move(evaluated.first);
                        road_preview_cost = evaluated.second;
                    }
                    if (road_tool.parallel() && road_tool.mode() != transport::RoadToolMode::Grid) {
                        const auto parallel = evaluate_build_road(configure_road_request(road_tool.parallel_request()));
                        road_preview_cost += parallel.second;
                        if (!parallel.first.valid && road_preview_state.valid) {
                            road_preview_state.valid = false;
                            road_preview_state.reason = parallel.first.reason;
                            road_preview_state.edit.failure = parallel.first.edit.failure;
                        }
                    }
                    road_preview_funds_ok = road_preview_cost <= visual_finance.available_construction_cash() + 1.0e-6;
                    if (!road_preview_funds_ok) {
                        road_preview_state.valid = false;
                        road_preview_state.reason = "InsufficientFunds";
                        road_preview_state.edit.failure = transport::RoadEditFailure::InsufficientFunds;
                    }
                }
                if (window.consume_key(VK_TAB)) { zoning_view = !zoning_view; preview_upload_required = true; }
                if (window.consume_key(VK_F1)) { housing_view = false; land_value_view = true; civic_view = false; civic_placement_mode = false; outcome_view = false; land_value_use = land_use::LandValueUse::Residential; zoning_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F2)) { housing_view = false; land_value_view = true; civic_view = false; civic_placement_mode = false; outcome_view = false; land_value_use = land_use::LandValueUse::Commercial; zoning_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F3)) { housing_view = false; land_value_view = true; civic_view = false; outcome_view = false; civic_placement_mode = false; land_value_use = land_use::LandValueUse::Industrial; zoning_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F4)) { housing_view = false; land_value_view = true; civic_view = false; civic_placement_mode = false; outcome_view = false; land_value_use = land_use::LandValueUse::Mixed; zoning_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F5)) { housing_view = false; civic_view = true; civic_placement_mode = true; outcome_view = false; civic_service = civic::CivicServiceType::Fire; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F6)) { housing_view = false; civic_view = true; civic_placement_mode = true; outcome_view = false; civic_service = civic::CivicServiceType::Police; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F7)) { housing_view = false; civic_view = true; civic_placement_mode = true; outcome_view = false; civic_service = civic::CivicServiceType::Healthcare; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F8)) { housing_view = false; civic_view = true; civic_placement_mode = true; outcome_view = false; civic_service = civic::CivicServiceType::Education; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F9)) { housing_view = false; outcome_view = true; outcome_health_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F10)) { housing_view = false; outcome_view = true; outcome_health_view = true; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F11)) { housing_view = true; housing_view_mode = 0U; outcome_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F12)) { housing_view = true; housing_view_mode = 1U; outcome_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F13)) { housing_view = true; housing_view_mode = 2U; outcome_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F14)) { housing_view = true; housing_view_mode = 3U; outcome_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_INSERT)) {
                    development_view = !development_view;
                    if (development_view) {
                        property_view = false; migration_view = false; transport_view = false; goods_view = false;
                        housing_view = false; outcome_view = false; civic_view = false; civic_placement_mode = false;
                        zoning_view = false; land_value_view = false;
                    }
                    preview_upload_required = true;
                }
                if (window.consume_key(VK_SCROLL)) {
                    development_view = true;
                    development_view_mode = static_cast<std::uint8_t>((development_view_mode + 1U) % 7U);
                    property_view = false; migration_view = false; transport_view = false; goods_view = false;
                    housing_view = false; outcome_view = false; civic_view = false; civic_placement_mode = false;
                    zoning_view = false; land_value_view = false;
                    preview_upload_required = true;
                }
                if (window.consume_key(VK_F15)) { property_view = true; property_view_mode = 0U; housing_view = false; outcome_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F16)) { property_view = true; property_view_mode = 1U; housing_view = false; outcome_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F17)) { property_view = true; property_view_mode = 2U; housing_view = false; outcome_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F18)) { property_view = true; property_view_mode = 3U; housing_view = false; outcome_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F19)) { property_view = true; property_view_mode = 4U; housing_view = false; outcome_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F20)) { property_view = true; property_view_mode = 5U; housing_view = false; outcome_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F21)) { migration_view = true; migration_view_mode = 0U; property_view = false; housing_view = false; outcome_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F22)) { migration_view = true; migration_view_mode = 1U; property_view = false; housing_view = false; outcome_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F23)) { migration_view = true; migration_view_mode = 2U; property_view = false; housing_view = false; outcome_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F24)) { migration_view = true; migration_view_mode = 3U; property_view = false; housing_view = false; outcome_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_PRIOR)) { transport_view = true; goods_view = false; transport_view_mode = 0U; migration_view = false; property_view = false; housing_view = false; outcome_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_NEXT)) { const bool was_transport_view = transport_view; transport_view = true; goods_view = false; transport_view_mode = was_transport_view ? static_cast<std::uint8_t>((transport_view_mode + 1U) % 7U) : 0U; migration_view = false; property_view = false; housing_view = false; outcome_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_HOME)) { goods_view = true; transport_view = false; goods_view_mode = 0U; migration_view = false; property_view = false; housing_view = false; outcome_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_END)) { const bool was_goods_view = goods_view; goods_view = true; transport_view = false; goods_view_mode = was_goods_view ? static_cast<std::uint8_t>((goods_view_mode + 1U) % 6U) : 0U; migration_view = false; property_view = false; housing_view = false; outcome_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (land_value_view || civic_view || outcome_view || housing_view || zoning_view || migration_view || goods_view || transport_view || property_view) development_view = false;
                const bool control_down = window.key_down(VK_CONTROL) || window.key_down(VK_LCONTROL) ||
                    window.key_down(VK_RCONTROL);
                if (control_down && window.consume_key('Z')) {
                    if (terrain_tool_mode != TerrainToolMode::None && terrain_edit_history.can_undo()) {
                        const auto edit = terrain_edit_history.undo(terrain_heightfield);
                        if (edit.success) refresh_after_terrain_edit(edit);
                    } else {
                        (void)undo_infrastructure();
                    }
                }
                if (control_down && window.consume_key('Y')) {
                    if (terrain_tool_mode != TerrainToolMode::None && terrain_edit_history.can_redo()) {
                        const auto edit = terrain_edit_history.redo(terrain_heightfield);
                        if (edit.success) refresh_after_terrain_edit(edit);
                    } else {
                        (void)redo_infrastructure();
                    }
                }
                if (window.consume_key('U')) { utility_mode = UtilityMode::Water; pending_utility_node = 0U; }
                if (window.consume_key('Y')) { utility_mode = UtilityMode::Sewage; pending_utility_node = 0U; }
                if (window.consume_key('M')) { utility_mode = UtilityMode::Power; pending_utility_node = 0U; }
                if (window.consume_key(VK_ESCAPE)) {
                    const auto previous_screen = player_ui.screen;
                    const bool closes_construction = previous_screen == ui::UiScreen::City &&
                        (player_ui.context_panel_open || player_ui.tool != ui::PlayerTool::Select ||
                            zoning_view || utility_facility_mode || civic_placement_mode ||
                            terrain_tool_mode != TerrainToolMode::None);
                    player_ui.cancel(); clear_player_views();
                    if (closes_construction) { player_ui.screen = ui::UiScreen::City; }
                    else if (previous_screen == ui::UiScreen::NewGameSetup) { player_ui.screen = ui::UiScreen::MainMenu; player_ui.speed = ui::SimulationSpeed::Paused; }
                    else if (previous_screen == ui::UiScreen::Settings) {
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                        if (web_ui_enabled) apply_ui_control(ui::UiControlId::SettingsBack);
                        else
#endif
                        player_ui.screen = game_active ? ui::UiScreen::PauseMenu : ui::UiScreen::MainMenu;
                    }
                    else if ((previous_screen == ui::UiScreen::City || previous_screen == ui::UiScreen::ExitMenu) && game_active) {
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                        if (web_ui_enabled) {
                            if (web_pause_menu_open) {
                                web_pause_menu_open = false;
                                player_ui.speed = web_pause_resume_speed;
                            } else {
                                if (player_ui.speed != ui::SimulationSpeed::Paused)
                                    web_pause_resume_speed = player_ui.speed;
                                player_ui.speed = ui::SimulationSpeed::Paused;
                                web_pause_menu_open = true;
                            }
                            player_ui.screen = ui::UiScreen::City;
                        } else
#endif
                        { player_ui.speed = ui::SimulationSpeed::Paused; player_ui.screen = ui::UiScreen::PauseMenu; }
                    }
                }
                if (window.consume_key('V')) {
                    const auto node = utility_node_at(cursor.x, cursor.y);
                    if (water_network.add_source({next_utility_record_id++, node, water::WaterSourceType::Reservoir, 250.0, 1.0}))
                        (void)visual_finance.record_capital_expenditure(250.0 * visual_finance.config().capital_cost_per_civic_capacity);
                    core::log_format(core::LogLevel::Info, "Placed debug water source at utility node {}", node);
                    utility_mode = UtilityMode::Water; log_utility_service();
                }
                if (window.consume_key('I')) {
                    const auto node = utility_node_at(cursor.x, cursor.y);
                    power_network.add_generator({next_utility_record_id++, node, power::PowerGeneratorType::Generic, 250.0, true});
                    core::log_format(core::LogLevel::Info, "Placed debug power generator at utility node {}", node);
                    utility_mode = UtilityMode::Power; log_utility_service();
                }
                if (window.consume_key('P')) {
                    if (const auto* chunk = utility_chunk_at(cursor.x, cursor.y)) {
                        const auto population = chunk->aggregate().population;
                        utility_world.set_chunk_population(chunk->coord(), population + 100U);
                        core::log_format(core::LogLevel::Info, "Increased debug population at chunk ({}, {}) to {}", chunk->coord().x, chunk->coord().y, population + 100U);
                    } else {
                        core::log(core::LogLevel::Warning, "Population debug input must target an automatic chunk utility endpoint");
                    }
                    utility_mode = UtilityMode::Water; log_utility_service();
                }
                if (window.consume_key('K')) {
                    const auto node = utility_node_at(cursor.x, cursor.y);
                    if (sewage_network.add_treatment({next_utility_record_id++, node, 250.0}))
                        (void)visual_finance.record_capital_expenditure(250.0 * visual_finance.config().capital_cost_per_civic_capacity);
                    core::log_format(core::LogLevel::Info, "Placed debug sewage treatment at utility node {}", node);
                    utility_mode = UtilityMode::Sewage; log_utility_service();
                }
                if (window.consume_key(VK_OEM_COMMA)) terrain_brush_radius = std::max(0.5, terrain_brush_radius * 0.75);
                if (window.consume_key(VK_OEM_PERIOD)) terrain_brush_radius = std::min(12.0, terrain_brush_radius * 1.25);
                if (player_ui.screen != ui::UiScreen::City) { player_ui.tool = ui::PlayerTool::Select; }
                else if (player_ui.tool == ui::PlayerTool::Inspect) { }
                else if (player_ui.tool == ui::PlayerTool::Demolition) { player_ui.category = ui::BuildCategory::Demolition; }
                else if (player_ui.tool == ui::PlayerTool::Rail) { player_ui.category = ui::BuildCategory::Rail; }
                else if (zoning_mode) { player_ui.category = ui::BuildCategory::Zoning; player_ui.tool = ui::PlayerTool::Zoning; }
                else if (civic_placement_mode) { player_ui.category = ui::BuildCategory::Civic; player_ui.tool = ui::PlayerTool::Civic; }
                else if (utility_mode != UtilityMode::Road) { player_ui.category = ui::BuildCategory::Utilities; player_ui.tool = ui::PlayerTool::Utility; }
                else if (terrain_tool_mode != TerrainToolMode::None) {
                    player_ui.category = ui::BuildCategory::Roads;
                    player_ui.tool = ui::PlayerTool::Select;
                }
                else if (land_value_view || civic_view || outcome_view || housing_view || property_view || development_view || migration_view || transport_view || goods_view) {
                    player_ui.category = ui::BuildCategory::Data; player_ui.tool = ui::PlayerTool::Select;
                } else { player_ui.category = ui::BuildCategory::Roads; player_ui.tool = ui::PlayerTool::Road; }
                if (player_ui.category == ui::BuildCategory::Data && player_ui.active_option == ui::UiControlId::DataUtilities) player_ui.overlay = ui::OverlayKind::Utilities;
                else if (player_ui.category == ui::BuildCategory::Data && player_ui.active_option == ui::UiControlId::DataEconomy) player_ui.overlay = ui::OverlayKind::Economy;
                else if (transport_view) player_ui.overlay = ui::OverlayKind::Transportation;
                else if (goods_view) player_ui.overlay = ui::OverlayKind::Freight;
                else if (civic_view) player_ui.overlay = ui::OverlayKind::Civic;
                else if (utility_mode != UtilityMode::Road) player_ui.overlay = ui::OverlayKind::Utilities;
                else if (land_value_view || housing_view || property_view || development_view || migration_view || outcome_view || zoning_view) player_ui.overlay = ui::OverlayKind::LandDevelopment;
                else player_ui.overlay = ui::OverlayKind::None;
                // Road V/C colours are a traffic diagnostic, not a road
                // material. Keep normal play and deterministic store captures
                // on neutral asphalt; only the traffic-volume, congestion and
                // V/C transport modes opt into the segment tint.
                const bool road_traffic_tint_visible = transport_view &&
                    transport_view_mode >= 4U;
                if (road_cache.set_traffic_visible(road_traffic_tint_visible))
                    page_upload_required = true;
                if (!ui_icon_capture_path.empty()) force_ui_icon_showcase();
                std::optional<terrain::TerrainBrush> terrain_brush;
                if (window.consume_key(VK_OEM_PLUS)) terrain_brush = terrain::TerrainBrush{terrain::TerrainEditOperation::RaiseLower,
                    cursor.x, cursor.y, terrain_brush_radius, 0.8, 0.0, terrain::TerrainBrushFalloff::Smooth};
                if (window.consume_key(VK_OEM_MINUS)) terrain_brush = terrain::TerrainBrush{terrain::TerrainEditOperation::RaiseLower,
                    cursor.x, cursor.y, terrain_brush_radius, -0.8, 0.0, terrain::TerrainBrushFalloff::Smooth};
                if (window.consume_key('H')) terrain_brush = terrain::TerrainBrush{terrain::TerrainEditOperation::Flatten,
                    cursor.x, cursor.y, terrain_brush_radius, 0.65, terrain_pick.height, terrain::TerrainBrushFalloff::Smooth};
                if (window.consume_key('J')) terrain_brush = terrain::TerrainBrush{terrain::TerrainEditOperation::Smooth,
                    cursor.x, cursor.y, terrain_brush_radius, 0.65, 0.0, terrain::TerrainBrushFalloff::Smooth};
                if (terrain_brush) {
                    auto edit = terrain::apply_terrain_brush(terrain_heightfield, *terrain_brush);
                    if (edit.success) {
                        terrain_edit_history.push(edit.delta);
                        refresh_after_terrain_edit(edit);
                    }
                }
                const double pan_multiplier = std::clamp(static_cast<double>(shipping_settings.pan_speed), 0.35, 2.5);
                const double zoom_multiplier = std::clamp(static_cast<double>(shipping_settings.zoom_speed), 0.35, 2.5);
                const double pan_speed = std::max(4.0, camera.world_height * 1.5) * pan_multiplier;
                const double sin_yaw = std::sin(camera.yaw); const double cos_yaw = std::cos(camera.yaw);
                const double right_x = cos_yaw; const double right_z = -sin_yaw;
                const double forward_x = sin_yaw; const double forward_z = cos_yaw;
                double input_x = 0.0;
                double input_z = 0.0;
                if (window.key_down('A')) { input_x -= right_x; input_z -= right_z; }
                if (window.key_down('D')) { input_x += right_x; input_z += right_z; }
                if (window.key_down('W')) { input_x += forward_x; input_z += forward_z; }
                if (window.key_down('S')) { input_x -= forward_x; input_z -= forward_z; }
                if (shipping_settings.edge_scroll && player_ui.screen == ui::UiScreen::City) {
                    constexpr std::int32_t edge = 18;
                    if (window.mouse_x() <= edge) { input_x -= right_x; input_z -= right_z; }
                    if (window.mouse_x() >= static_cast<std::int32_t>(window.width()) - edge) { input_x += right_x; input_z += right_z; }
                    if (window.mouse_y() <= edge) { input_x += forward_x; input_z += forward_z; }
                    if (window.mouse_y() >= static_cast<std::int32_t>(window.height()) - edge) { input_x -= forward_x; input_z -= forward_z; }
                }
                const double input_length = std::hypot(input_x, input_z);
                if (input_length > 0.0 && game_active) (void)game_session.record_action(game::TutorialAction::CameraPan, utility_tick);
                if (input_length > 0.0) { input_x /= input_length; input_z /= input_length; }
                const double target_velocity_x = input_x * pan_speed;
                const double target_velocity_z = input_z * pan_speed;
                const double camera_response = std::min(1.0, frame_delta * 16.0);
                camera_velocity_x += (target_velocity_x - camera_velocity_x) * camera_response;
                camera_velocity_z += (target_velocity_z - camera_velocity_z) * camera_response;
                camera.center_x += camera_velocity_x * frame_delta;
                camera.center_y += camera_velocity_z * frame_delta;
                std::int32_t middle_x = 0; std::int32_t middle_y = 0;
                if (window.consume_middle_drag(middle_x, middle_y)) {
                    const double drag_scale = camera.world_height * 0.0025 * pan_multiplier;
                    camera.center_x -= right_x * static_cast<double>(middle_x) * drag_scale +
                        forward_x * static_cast<double>(-middle_y) * drag_scale;
                    camera.center_y -= right_z * static_cast<double>(middle_x) * drag_scale +
                        forward_z * static_cast<double>(-middle_y) * drag_scale;
                    camera_velocity_x = 0.0;
                    camera_velocity_z = 0.0;
                    if (game_active) (void)game_session.record_action(game::TutorialAction::CameraPan, utility_tick);
                }
                const double keyboard_rotation = ((window.key_down('E') ? 1.0 : 0.0) -
                    (window.key_down('Q') ? 1.0 : 0.0)) * frame_delta * 1.7;
                const double keyboard_angle = ((window.key_down('R') ? 1.0 : 0.0) -
                    (window.key_down('F') ? 1.0 : 0.0)) * frame_delta * 1.2;
                if (keyboard_rotation != 0.0 || keyboard_angle != 0.0) {
                    camera.yaw += keyboard_rotation;
                    camera.pitch = std::clamp(camera.pitch + keyboard_angle,
                        graphics::road_camera_minimum_pitch, graphics::road_camera_maximum_pitch);
                    if (game_active) (void)game_session.record_action(game::TutorialAction::CameraRotate, utility_tick);
                }
                if (window.consume_key('Z')) { camera.yaw -= 0.18; if (game_active) (void)game_session.record_action(game::TutorialAction::CameraRotate, utility_tick); }
                if (window.consume_key('X')) { camera.yaw += 0.18; if (game_active) (void)game_session.record_action(game::TutorialAction::CameraRotate, utility_tick); }
                std::int32_t drag_x = 0; std::int32_t drag_y = 0;
                if (window.consume_right_drag(drag_x, drag_y)) {
                    camera.yaw += static_cast<double>(drag_x) * 0.008;
                    camera.pitch = std::clamp(camera.pitch + static_cast<double>(drag_y) * 0.008,
                        graphics::road_camera_minimum_pitch, graphics::road_camera_maximum_pitch);
                    if (game_active) (void)game_session.record_action(game::TutorialAction::CameraRotate, utility_tick);
                }
                if (window.consume_right_click()) {
                    // Rail construction keeps its context panel open. A right
                    // click cancels only the in-progress endpoint sequence;
                    // the old unconditional PlayerUiState::cancel() changed
                    // the tool to Select and made the web panel appear stuck
                    // on the road defaults until the category was reopened.
                    if (zoning_mode) {
                        // Right-click is the zoning eraser.  It uses the same
                        // brush/fill selection as the active tool and leaves the
                        // zoning grid visible instead of cancelling the view.
                        land_use::ZoningPlacementTool erase_tool;
                        erase_tool.set_alignment_mode(zoning_tool.alignment_mode());
                        erase_tool.set_mode(zoning_tool.mode());
                        erase_tool.set_cell_size(1.0);
                        erase_tool.set_frontage_depth(zoning_frontage_depth);
                        erase_tool.begin(cursor.x, cursor.y);
                        erase_tool.set_grid_cells(ensure_complete_zoning_grid());
                        const auto erased = erase_tool.finish();
                        if (!erased.cells.empty()) {
                            ui::ClearZoneCommand command{};
                            command.areas = erased.cells;
                            player_commands.enqueue(std::move(command));
                        }
                        preview_upload_required = true;
                    } else if (player_ui.category == ui::BuildCategory::Rail &&
                        player_ui.tool == ui::PlayerTool::Rail) {
                        rail_pending_start.reset();
                        rail_pending_start_snap.reset();
                        rail_pending_control.reset();
                        if (rail_line_builder.active()) {
                            rail_line_builder.clear();
                            rail_line_validation = {};
                            rail_line_message.clear();
                            rail_line_error = false;
                        }
                        preview_upload_required = true;
                    } else if (player_ui.category == ui::BuildCategory::Roads &&
                        player_ui.tool == ui::PlayerTool::Road && road_tool.cancel_step()) {
                        road_start_height_offset.reset();
                        road_start_surface_elevation.reset();
                        road_start_on_elevated_surface = false;
                        preview_upload_required = true;
                    } else {
                        player_ui.cancel();
                        clear_player_views();
                    }
                }
                camera.yaw = std::remainder(camera.yaw, 6.2831853071795864769);
                if (window.consume_key(VK_OEM_2)) {
                    selected = underground_view ? graphics::pick_tunnel_road_segment(
                        road_source, terrain_heightfield, cursor, camera.world_height * 0.015) :
                        graphics::pick_road_segment(road_source, cursor, camera.world_height * 0.015);
                    road_cache.set_selected(selected);
                    page_upload_required = true;
                    if (selected) {
                        const auto* segment = road_source.find_segment(*selected);
                        const auto stats = routing.segment_statistics(*selected);
                        const auto* from = segment ? road_source.find_node(segment->from_node) : nullptr;
                        const auto* to = segment ? road_source.find_node(segment->to_node) : nullptr;
                        double length = 0.0;
                        double passenger = 0.0;
                        double freight = 0.0;
                        if (segment && from && to) length = transport::polyline_length(transport::segment_centerline(*segment, from->position, to->position));
                        for (const auto& edge : routing.edges()) if (edge.source_segment_id == *selected) {
                            passenger += edge.passenger_flow;
                            freight += edge.freight_flow;
                        }
                        core::log_format(core::LogLevel::Info,
                            "Selected road {} profile={} direction={} length={:.2f} capacity={:.1f} passenger={:.1f} freight={:.1f} V/C={:.3f}",
                            *selected, static_cast<int>(segment->profile), static_cast<int>(segment->directionality), length,
                            segment->capacity, passenger, freight, stats.combined_vc);
                    }
                }
                const double wheel_axis = static_cast<double>(window.consume_mouse_wheel());
                const double zoom_axis_total = wheel_axis * 0.08 * zoom_multiplier *
                    graphics::adaptive_zoom_input_scale(camera.world_height);
                if (zoom_axis_total != 0.0) {
                    const double zoom_factor = std::exp(-zoom_axis_total);
                    camera.world_height *= zoom_factor;
                    camera.distance *= zoom_factor;
                    if (zoning_view) preview_upload_required = true;
                    if (game_active) (void)game_session.record_action(game::TutorialAction::CameraZoom, utility_tick);
                }
                if (!perf_capture_path.empty() && rendered_frames >= perf_warmup_frames &&
                    (perf_scenario == L"pan" || perf_scenario == L"dense" ||
                     perf_scenario == L"city50k" || perf_scenario == L"city50k-burst")) {
                    camera.center_x += 0.12;
                }
                if (!perf_capture_path.empty() && rendered_frames >= perf_warmup_frames &&
                    perf_scenario == L"terrain-edit") {
                    const auto phase = static_cast<double>(perf_terrain_edit_count % 24U) /
                        24.0 * 6.2831853071795864769;
                    const auto edit = terrain::apply_terrain_brush(terrain_heightfield,
                        {terrain::TerrainEditOperation::Raise,
                            camera.center_x + std::cos(phase) * 5.0,
                            camera.center_y + std::sin(phase) * 5.0,
                            4.0, 0.08, 0.0, terrain::TerrainBrushFalloff::Smooth});
                    if (!edit.success)
                        throw std::runtime_error("terrain-edit performance scenario failed");
                    ++perf_terrain_edit_count;
                    perf_terrain_max_changed_pages = std::max(
                        perf_terrain_max_changed_pages, edit.changed_pages.size());
                    perf_terrain_changed_samples += edit.changed_samples;
                    refresh_after_terrain_edit(edit);
                }
                if (render_benchmark && benchmark_game_started) {
                    const double scenario_time = benchmark_elapsed - benchmark_game_start_seconds;
                    constexpr std::array<double, 5> heights{16.0, 400.0, 2000.0, 10000.0, 30000.0};
                    if (scenario_time < benchmark_camera_warmup_seconds) {
                        // Traverse the exact Close corridor in both directions using
                        // the normal product residency policy and a supported pan
                        // speed. The measured third traversal therefore exercises
                        // eviction/pool reuse for the same Terrain/Water capacity
                        // distribution without pre-allocating an enlarged resident set.
                        camera.world_height = heights.front();
                        camera.distance = std::max(8.0, camera.world_height * 1.8);
                        const double warmup_half = benchmark_camera_warmup_seconds * 0.5;
                        if (scenario_time < warmup_half) {
                            camera.center_x = benchmark_focus_x + benchmark_camera_pan_distance -
                                benchmark_warmup_pan_speed * scenario_time;
                            camera_velocity_x = -benchmark_warmup_pan_speed;
                        } else {
                            camera.center_x = benchmark_focus_x + benchmark_warmup_pan_speed *
                                (scenario_time - warmup_half);
                            camera_velocity_x = benchmark_warmup_pan_speed;
                        }
                        camera.center_y = benchmark_focus_z;
                        camera_velocity_z = 0.0;
                    } else {
                        const auto segment_index = static_cast<std::size_t>(
                            (scenario_time - benchmark_camera_warmup_seconds) / benchmark_band_segment_seconds);
                        if (segment_index < heights.size()) {
                            const double within = std::fmod(
                                scenario_time - benchmark_camera_warmup_seconds, benchmark_band_segment_seconds);
                            camera.world_height = heights[segment_index];
                            camera.distance = std::max(8.0, camera.world_height * 1.8);
                            // The path is a function of scenario time, not frame count. This keeps
                            // camera targets identical across benchmark reruns even around spikes.
                            camera.center_x = benchmark_focus_x + benchmark_camera_pan_speed *
                                (benchmark_camera_moving_seconds -
                                    std::min(within, benchmark_camera_moving_seconds));
                            camera.center_y = benchmark_focus_z;
                            camera_velocity_x = within < benchmark_camera_moving_seconds ?
                                -benchmark_camera_pan_speed : 0.0;
                            camera_velocity_z = 0.0;
                            // Product camera tracking remains time-smoothed, but the fixed
                            // benchmark's stopped interval must converge to identical camera
                            // metadata and pixels regardless of how many frames a run produced.
                            if (within >= benchmark_camera_moving_seconds) {
                                camera.target_height = static_cast<double>(terrain_heightfield.sample_render_height(
                                    camera.center_x, camera.center_y));
                            }
                        } else {
                            benchmark_finished = true;
                        }
                    }
                }
                const double camera_aspect = window.height() == 0U ? 1.0 :
                    static_cast<double>(window.width()) / static_cast<double>(window.height());
                graphics::sanitize_camera(camera, 2.0,
                    camera_maximum_world_height());
                if (!japan_night_showcase) {
                    (void)graphics::constrain_camera_to_terrain(
                        camera, terrain_heightfield, frame_delta, 10.0, 2.0,
                        graphics::metro_maximum_world_height(camera_aspect));
                }
                const auto zoom_band = graphics::metro_zoom_band(camera.world_height, camera_aspect);
                const auto previous_tile_size = zoom_tile_size;
                const auto previous_visual_step = zoom_visual_step;
                update_zoom_lod(camera.world_height);
                const auto desired_road_lod = graphics::corridor_render_lod_for_camera(
                    camera.world_height, active_road_lod);
                refresh_road_lod_prewarm(desired_road_lod);
                const auto residency_radius = graphics::metro_draw_detailed_terrain(zoom_band) ?
                    graphics::camera_residency_radius(
                        camera.world_height, terrain_heightfield.page_extent(), camera_aspect, 2U, 8U) : 2U;
                const auto keep_radius = std::min(10U, residency_radius + 2U);
                std::unordered_set<terrain::TerrainPageCoord, terrain::TerrainPageCoordHash> previously_resident;
                previously_resident.reserve(terrain_heightfield.resident_pages().size());
                for (const auto* page : terrain_heightfield.resident_pages()) previously_resident.insert(page->coord);
                const bool camera_busy = std::hypot(camera_velocity_x, camera_velocity_z) > 2.0 || zoom_axis_total != 0.0;
                // Bias page creation toward the movement direction while
                // keeping the real camera inside the residency radius. This
                // reduces the visible-latency window. Missing pages are built
                // by the terrain workers so camera movement never performs a
                // full procedural generation pass on the render thread.
                const auto camera_speed = std::hypot(camera_velocity_x, camera_velocity_z);
                const auto lookahead_pages = camera_busy ? std::clamp<std::int32_t>(
                    static_cast<std::int32_t>(std::ceil(camera_speed * 0.20 / terrain_heightfield.page_extent())), 1, 3) : 0;
                const auto stream_length = static_cast<double>(lookahead_pages) * terrain_heightfield.page_extent();
                const auto stream_scale = camera_speed > 1.0e-6 ? stream_length / camera_speed : 0.0;
                const auto stream_center_x = camera.center_x + camera_velocity_x * stream_scale;
                const auto stream_center_z = camera.center_y + camera_velocity_z * stream_scale;
                std::deque<CompletedTerrainPage> completed_pages;
                {
                    std::scoped_lock lock(terrain_generation_mutex);
                    completed_pages.swap(completed_terrain_pages);
                }
                std::vector<terrain::TerrainPage> ready_pages;
                ready_pages.reserve(completed_pages.size());
                for (auto& completed : completed_pages) {
                    {
                        std::scoped_lock lock(terrain_generation_mutex);
                        const auto in_flight = terrain_pages_in_flight.find(completed.page.coord);
                        if (in_flight != terrain_pages_in_flight.end() && in_flight->second == completed.epoch) {
                            terrain_pages_in_flight.erase(in_flight);
                        }
                    }
                    if (completed.epoch == terrain_generation_epoch) ready_pages.push_back(std::move(completed.page));
                }
                const auto residency = terrain_heightfield.apply_streaming_pages(
                    stream_center_x, stream_center_z, keep_radius, ready_pages);
                if (graphics::metro_draw_detailed_terrain(zoom_band)) {
                    constexpr std::size_t request_window = 48U;
                    const auto in_flight_limit = camera_busy ? 16U : 24U;
                    const auto requests = terrain_heightfield.missing_residency_pages(
                        stream_center_x, stream_center_z, residency_radius, request_window);
                    for (const auto coord : requests) {
                        std::uint64_t request_epoch = 0U;
                        bool submit = false;
                        {
                            std::scoped_lock lock(terrain_generation_mutex);
                            if (terrain_pages_in_flight.size() >= in_flight_limit) break;
                            if (!terrain_pages_in_flight.contains(coord)) {
                                request_epoch = terrain_generation_epoch;
                                terrain_pages_in_flight.emplace(coord, request_epoch);
                                submit = true;
                            }
                        }
                        if (!submit) continue;
                        const auto generation_config = terrain_heightfield.config();
                        terrain_generation_jobs.submit([
                            generation_config, coord, request_epoch,
                            &terrain_generation_mutex, &completed_terrain_pages] {
                            terrain::TerrainHeightfield generator(generation_config);
                            auto page = generator.generate_page_copy(coord);
                            std::scoped_lock lock(terrain_generation_mutex);
                            completed_terrain_pages.push_back({request_epoch, std::move(page)});
                        });
                    }
                }
                const bool lod_changed = previous_tile_size != zoom_tile_size || previous_visual_step != zoom_visual_step;
                if (graphics::metro_draw_detailed_terrain(zoom_band) &&
                    (residency.pages_created != 0U || residency.pages_destroyed != 0U || lod_changed)) {
                    // Camera streaming must stay incremental. Zoom-out grows residency
                    // with the view, but far pages use coarser tiled meshes so draw
                    // count does not explode with visible area.
                    // A zoom LOD change invalidates every terrain tile. Rebuilding
                    // the new tile layout as one batch prevents the old layout
                    // from being discarded while the new layout is incomplete.
                    refresh_terrain_visual(camera.world_height, lod_changed ? 0U : (camera_busy ? 4U : 8U));
                    if (terrain_cache.metrics().pages_created != 0U || terrain_cache.metrics().pages_destroyed != 0U ||
                        terrain_cache.metrics().gpu_upload_bytes != 0U) terrain_upload_required = true;
                    if (graphics::metro_draw_detailed_water(zoom_band)) {
                        for (const auto* page : terrain_heightfield.resident_pages()) {
                            if (previously_resident.contains(page->coord)) continue;
                            // Rebuild the new page and its resident neighbors. A water
                            // page is only accepted with a complete 3x3 terrain halo,
                            // which keeps river classification stable at page seams.
                            for (std::int32_t dz = -1; dz <= 1; ++dz) {
                                for (std::int32_t dx = -1; dx <= 1; ++dx) {
                                    const terrain::TerrainPageCoord neighbor{page->coord.x + dx, page->coord.z + dz};
                                    if (terrain_heightfield.find_page(neighbor) != nullptr) {
                                        water_stream_pending.insert(neighbor);
                                    }
                                }
                            }
                        }
                    }
                    if (residency.pages_destroyed != 0U && graphics::metro_draw_detailed_water(zoom_band)) {
                        water_cache.retain(terrain_heightfield);
                        water_upload_required = true;
                    }
                    if (hydrology_debug) {
                        benchmark_water_hydrology_executed = true;
                        hydrology.rebuild(terrain_heightfield);
                        water_geography = terrain::WaterGeographySnapshot::build(terrain_heightfield, hydrology.snapshot());
                        refresh_terrain_visual(camera.world_height, 0U);
                        water_cache.rebuild_resident(terrain_heightfield, hydrology.snapshot(), &water_geography);
                        water_stream_pending.clear();
                        water_upload_required = true;
                        terrain_upload_required = true;
                    }
                }
                // A layout transition leaves the published page set intact
                // while TerrainRenderPageCache builds its replacement.  Keep
                // advancing that staging cache under a small per-frame budget;
                // only its final atomic swap is allowed to request a GPU upload.
                if (terrain_cache.has_pending_layout() && !terrain_visual_refreshed_this_frame) {
                    refresh_terrain_visual(camera.world_height, camera_busy ? 2U : 4U);
                    if (terrain_cache.metrics().pages_created != 0U ||
                        terrain_cache.metrics().pages_destroyed != 0U ||
                        terrain_cache.metrics().gpu_upload_bytes != 0U)
                        terrain_upload_required = true;
                }
                if (!graphics::metro_draw_detailed_water(zoom_band) &&
                    (!water_cache.pages().empty() || !water_stream_pending.empty())) {
                    // The raised per-page water mesh is a Close-only detail layer.
                    // Block and farther bands get continuous water from the bounded
                    // Overview material, so retaining or streaming invisible page
                    // buffers would create resources in proportion to camera travel.
                    water_cache = {};
                    water_stream_pending.clear();
                    water_upload_required = true;
                }
                if (graphics::metro_draw_detailed_water(zoom_band) && !hydrology_debug &&
                    water_cache.pages().empty() && water_stream_pending.empty()) {
                    // Returning from Block/District to Close must repopulate the
                    // raised detail layer even when all terrain pages stayed
                    // resident while that invisible cache was released.
                    for (const auto* page : terrain_heightfield.resident_pages()) {
                        water_stream_pending.insert(page->coord);
                    }
                }
                if (!graphics::metro_draw_detailed_terrain(zoom_band) &&
                    (!terrain_cache.pages().empty() || !water_cache.pages().empty())) {
                    // City and Metropolitan render the bounded Overview surface.
                    // Release the last detailed residency set instead of retaining
                    // invisible DEFAULT buffers until the player zooms back in.
                    terrain_cache = {};
                    water_cache = {};
                    water_stream_pending.clear();
                    terrain_upload_required = true;
                    water_upload_required = true;
                }
                if (graphics::metro_draw_overview(zoom_band) && !japan_night_showcase) {
                    drain_metro_overview_prewarm();
                    const auto ground_footprint = graphics::metro_camera_ground_footprint(
                        camera, window.width(), window.height(), camera.target_height);
                    const double overview_margin = std::max(
                        graphics::metro_overview_extent(zoom_band) * 0.02, camera.world_height * 0.15);
                    const auto overview_center = ground_footprint.valid ?
                        graphics::metro_overview_center_for_footprint(ground_footprint, zoom_band, overview_margin) :
                        graphics::metro_overview_center(camera.center_x, camera.center_y, zoom_band);
                    const auto next_hash = metro_overview_request_hash(zoom_band, overview_center);
                    if (next_hash != metro_overview_hash) {
                        const auto overview_started = std::chrono::steady_clock::now();
                        const auto index = metro_band_index(zoom_band);
                        bool overview_changed = false;
                        if (ready_metro_overviews[index] != nullptr &&
                            ready_metro_overview_hashes[index] == next_hash &&
                            ready_metro_overview_gpu[index]) {
                            const auto content_hash = ready_metro_overviews[index]->content_hash;
                            const bool owns_staged_slot = staged_metro_overview_owner == index &&
                                staged_metro_overview_request_hash == next_hash &&
                                staged_metro_overview_content_hash == content_hash;
                            if (owns_staged_slot &&
                                renderer.activate_staged_metro_overview(content_hash)) {
                                metro_overview = std::move(*ready_metro_overviews[index]);
                                ready_metro_overviews[index].reset();
                                ready_metro_overview_gpu.fill(false);
                                staged_metro_overview_owner.reset();
                                staged_metro_overview_request_hash = 0U;
                                staged_metro_overview_content_hash = 0U;
                                overview_changed = true;
                            } else {
                                // The renderer has one overview staging slot. A
                                // newer band's upload may have replaced it.
                                // Clear the stale flag so this band is restaged.
                                ready_metro_overview_gpu[index] = false;
                                if (staged_metro_overview_owner == index) {
                                    staged_metro_overview_owner.reset();
                                    staged_metro_overview_request_hash = 0U;
                                    staged_metro_overview_content_hash = 0U;
                                    renderer.cancel_staged_metro_overview();
                                }
                            }
                        } else if (graphics::metro_overview_covers_footprint(
                            metro_overview.bounds, ground_footprint, overview_margin)) {
                            // The old overview remains a valid ground surface.
                            // Generate the exact new center without stalling the
                            // transition frame, then swap it once upload completes.
                            schedule_metro_overview_prewarm(
                                zoom_band, overview_center, next_hash);
                        } else {
                            metro_overview = graphics::build_metro_overview(
                                terrain_heightfield, &road_source, &rail_network, zoom_band, &water_geography,
                                overview_center, visual_scene != L"terrain-showcase",
                                capture_metro_overview_structures(zoom_band));
                            renderer.update_metro_overview(metro_overview);
                            overview_changed = true;
                        }
                        if (overview_changed) {
                            metro_overview_hash = next_hash;
                            benchmark_overview_updated = true;
                            benchmark_overview_ms = std::chrono::duration<double, std::milli>(
                                std::chrono::steady_clock::now() - overview_started).count();
                        }
                    }
                    if (zoom_band != graphics::MetroZoomBand::Metropolitan) {
                        const auto anticipated_band = static_cast<graphics::MetroZoomBand>(
                            static_cast<unsigned>(zoom_band) + 1U);
                        const auto anticipated_world_height = [&] {
                            switch (anticipated_band) {
                            case graphics::MetroZoomBand::Close: return 16.0;
                            case graphics::MetroZoomBand::Block: return 400.0;
                            case graphics::MetroZoomBand::District: return 2000.0;
                            case graphics::MetroZoomBand::City: return 10000.0;
                            case graphics::MetroZoomBand::Metropolitan: return 30000.0;
                            }
                            return camera.world_height;
                        }();
                        auto anticipated_camera = camera;
                        anticipated_camera.world_height = anticipated_world_height;
                        anticipated_camera.distance = std::max(8.0, anticipated_world_height * 1.8);
                        const auto anticipated_footprint = graphics::metro_camera_ground_footprint(
                            anticipated_camera, window.width(), window.height(),
                            anticipated_camera.target_height);
                        const auto anticipated_margin = std::max(
                            graphics::metro_overview_extent(anticipated_band) * 0.02,
                            anticipated_world_height * 0.15);
                        const auto anticipated_center = anticipated_footprint.valid ?
                            graphics::metro_overview_center_for_footprint(
                                anticipated_footprint, anticipated_band, anticipated_margin) :
                            graphics::metro_overview_center(
                                camera.center_x, camera.center_y, anticipated_band);
                        schedule_metro_overview_prewarm(anticipated_band, anticipated_center,
                            metro_overview_request_hash(anticipated_band, anticipated_center));
                    }
                }
                if (!water_stream_pending.empty() && !hydrology_debug &&
                    graphics::metro_draw_detailed_water(zoom_band)) {
                    const auto center = terrain_heightfield.page_coord(camera.center_x, camera.center_y);
                    auto budget = camera_busy ? 1U : 2U;
                    while (budget > 0U && !water_stream_pending.empty()) {
                        auto best = water_stream_pending.begin();
                        auto best_distance = std::numeric_limits<std::int64_t>::max();
                        for (auto iterator = water_stream_pending.begin(); iterator != water_stream_pending.end(); ++iterator) {
                            const auto distance = std::max(std::abs(static_cast<std::int64_t>(iterator->x) - center.x),
                                std::abs(static_cast<std::int64_t>(iterator->z) - center.z));
                            if (distance < best_distance) {
                                best_distance = distance;
                                best = iterator;
                            }
                        }
                        const auto coord = *best;
                        water_stream_pending.erase(best);
                        --budget;
                        if (terrain_heightfield.find_page(coord) == nullptr) continue;
                        std::vector<terrain::TerrainPageCoord> hydro_pages;
                        hydro_pages.reserve(9U);
                        for (std::int32_t dz = -1; dz <= 1; ++dz) {
                            for (std::int32_t dx = -1; dx <= 1; ++dx) {
                                const terrain::TerrainPageCoord neighbor{coord.x + dx, coord.z + dz};
                                if (terrain_heightfield.find_page(neighbor) != nullptr) hydro_pages.push_back(neighbor);
                            }
                        }
                        if (hydro_pages.size() != 9U) continue;
                        const auto page_hydrology = terrain::HydrologySnapshot::build(terrain_heightfield, hydro_pages);
                        water_cache.upsert(terrain_heightfield, coord, page_hydrology);
                        water_upload_required = true;
                    }
                }
                if (window.consume_key(VK_DELETE) && civic_placement_mode) {
                    std::optional<civic::CivicFacilityId> nearest;
                    double nearest_distance = std::numeric_limits<double>::infinity();
                    for (const auto& facility : visual_civic.facilities()) {
                        const auto distance = std::hypot(static_cast<double>(facility.chunk.x) - cursor.x,
                            static_cast<double>(facility.chunk.y) - cursor.y);
                        if (distance < nearest_distance) { nearest_distance = distance; nearest = facility.id; }
                    }
                    if (nearest && nearest_distance <= 1.5) {
                        visual_civic.remove_facility(*nearest);
                        core::log_format(core::LogLevel::Info, "Removed civic facility {}", *nearest);
                        preview_upload_required = true;
                    }
                } else if (window.consume_key(VK_DELETE) && zoning_mode) {
                    if (zoning.remove_at(cursor.x, cursor.y)) {
                        core::log_format(core::LogLevel::Info, "Removed zoning designation at ({:.1f}, {:.1f})", cursor.x, cursor.y);
                        refresh_zoned_parcels();
                        preview_upload_required = true;
                    }
                } else if (window.consume_key(VK_DELETE) && selected) {
                    player_commands.enqueue(ui::RemoveRoadCommand{*selected});
                }
                bool world_click = window.consume_left_click();
                bool native_player_ui_input = true;
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                // WebView owns every visible City HUD hit area. Letting the
                // legacy native layout capture the same coordinates makes a
                // world click beneath a web panel disappear (and was the
                // source of rail's unreliable second click).
                native_player_ui_input = !web_ui_enabled;
#endif
                if (world_click && native_player_ui_input) {
                    const auto layout = ui::build_player_ui_layout(window.width(), window.height(), player_ui);
                    if (const auto control = ui::hit_test_player_ui(layout, static_cast<float>(window.mouse_x()), static_cast<float>(window.mouse_y()))) {
                        player_ui.ui_capture = true;
                        apply_ui_control(*control);
                        world_click = false;
                    } else player_ui.ui_capture = false;
                } else if (world_click) {
                    player_ui.ui_capture = false;
                }
                if (world_click && terrain_tool_mode != TerrainToolMode::None) {
                    if (terrain_tool_mode == TerrainToolMode::Slope) {
                        if (!terrain_slope_start) {
                            terrain_slope_start = cursor;
                            terrain_slope_start_height = cursor_surface_elevation;
                            preview_upload_required = true;
                        } else {
                            current_terrain_brush.center_x = terrain_slope_start->x;
                            current_terrain_brush.center_z = terrain_slope_start->y;
                            current_terrain_brush.target_height = terrain_slope_start_height;
                            current_terrain_brush.end_x = cursor.x;
                            current_terrain_brush.end_z = cursor.y;
                            current_terrain_brush.end_height = cursor_surface_elevation;
                            auto edit = terrain::apply_terrain_brush(
                                terrain_heightfield, current_terrain_brush);
                            if (edit.success) {
                                terrain_edit_history.push(edit.delta);
                                refresh_after_terrain_edit(edit);
                            } else {
                                notification_feed.push(edit.error, ui::NotificationSeverity::Warning, utility_tick);
                            }
                            terrain_slope_start.reset();
                        }
                    } else {
                        terrain_stroke_delta = {};
                        if (terrain_tool_mode == TerrainToolMode::Level) {
                            terrain_level_height = cursor_surface_elevation;
                            current_terrain_brush.target_height = *terrain_level_height;
                        }
                        current_terrain_brush.center_x = cursor.x;
                        current_terrain_brush.center_z = cursor.y;
                        current_terrain_brush.end_x = cursor.x;
                        current_terrain_brush.end_z = cursor.y;
                        auto edit = terrain::apply_terrain_brush(
                            terrain_heightfield, current_terrain_brush);
                        if (edit.success) {
                            terrain::merge_terrain_deltas(terrain_stroke_delta, edit.delta);
                            refresh_after_terrain_edit(edit);
                        }
                        terrain_pointer_active = true;
                        last_terrain_stroke_point = cursor;
                    }
                    world_click = false;
                }
                if (world_click && player_ui.tool == ui::PlayerTool::Inspect) {
                    world_selection.clear(); selected.reset(); road_cache.set_selected({});
                    double nearest_distance = std::numeric_limits<double>::infinity();
                    ui::SelectionRef nearest_selection{};
                    for (const auto& entity : parcel_buildings.buildings()) {
                        const auto* parcel = parcel_buildings.find(entity.parcel); if (parcel == nullptr) continue;
                        const auto distance = std::hypot(parcel->footprint.center_x - cursor.x, parcel->footprint.center_z - cursor.y);
                        const auto radius = std::max(2.0, std::hypot(parcel->footprint.width, parcel->footprint.depth) * 0.5);
                        if (distance <= radius && distance < nearest_distance) { nearest_distance = distance; nearest_selection = {ui::SelectionKind::Building, entity.id, entity.generation}; }
                    }
                    for (const auto& station : rail_network.stations()) {
                        const auto distance = std::hypot(station.x - cursor.x, station.z - cursor.y);
                        if (distance <= 3.0 && distance < nearest_distance) { nearest_distance = distance; nearest_selection = {ui::SelectionKind::Station, station.id, 0U}; }
                    }
                    for (const auto& depot : rail_network.depots()) {
                        const auto distance = std::hypot(depot.x - cursor.x, depot.z - cursor.y);
                        if (distance <= 3.0 && distance < nearest_distance) { nearest_distance = distance; nearest_selection = {ui::SelectionKind::Depot, depot.id, 0U}; }
                    }
                    for (const auto& facility : visual_civic.facilities()) {
                        const auto distance = std::hypot(static_cast<double>(facility.chunk.x) - cursor.x, static_cast<double>(facility.chunk.y) - cursor.y);
                        if (distance <= 1.5 && distance < nearest_distance) { nearest_distance = distance; nearest_selection = {ui::SelectionKind::Civic, facility.id, 0U}; }
                    }
                    for (const auto& node : water_network.nodes()) {
                        const auto distance = std::hypot(node.x - cursor.x, node.z - cursor.y);
                        if (distance <= 0.45 && distance < nearest_distance) { nearest_distance = distance; nearest_selection = {ui::SelectionKind::Utility, node.id, 0U}; }
                    }
                    if (!nearest_selection) {
                        selected = underground_view ? graphics::pick_tunnel_road_segment(
                            road_source, terrain_heightfield, cursor, camera.world_height * 0.015) :
                            graphics::pick_road_segment(road_source, cursor, camera.world_height * 0.015);
                        if (selected) nearest_selection = {ui::SelectionKind::Road, *selected, 0U};
                    }
                    if (!nearest_selection) for (const auto& parcel : parcel_buildings.parcels()) {
                        const auto distance = std::hypot(parcel.footprint.center_x - cursor.x, parcel.footprint.center_z - cursor.y);
                        if (distance <= std::max(2.0, std::hypot(parcel.footprint.width, parcel.footprint.depth) * 0.5) && distance < nearest_distance) {
                            nearest_distance = distance; nearest_selection = {ui::SelectionKind::Parcel, parcel.id, parcel.generation};
                        }
                    }
                    if (!nearest_selection && utility_chunk_at(cursor.x, cursor.y) != nullptr) {
                        nearest_selection = {ui::SelectionKind::Municipality, 1U, 0U};
                    }
                    if (nearest_selection) {
                        world_selection.select(nearest_selection); player_ui.select(nearest_selection.id, nearest_selection.generation);
                        if (nearest_selection.kind == ui::SelectionKind::Road) { selected = nearest_selection.id; road_cache.set_selected(selected); }
                        (void)game_session.record_action(game::TutorialAction::EntityInspected, utility_tick);
                    } else { player_ui.selected_entity.reset(); notification_feed.push("Nothing to inspect here", ui::NotificationSeverity::Info, utility_tick); }
                    page_upload_required = true;
                } else if (world_click && player_ui.tool == ui::PlayerTool::Demolition) {
                    const auto target = underground_view ? graphics::pick_tunnel_road_segment(
                        road_source, terrain_heightfield, cursor, camera.world_height * 0.015) :
                        graphics::pick_road_segment(road_source, cursor, camera.world_height * 0.015);
                    if (target) player_commands.enqueue(ui::RemoveRoadCommand{*target});
                    else notification_feed.push("No removable road here", ui::NotificationSeverity::Info, utility_tick);
                    preview_upload_required = true;
                } else if (world_click) {
                    if (player_ui.tool == ui::PlayerTool::Rail) {
                        const auto option = player_ui.active_option;
                        const bool track_option = option == ui::UiControlId::RailTrack ||
                            option == ui::UiControlId::RailTrackSingle || option == ui::UiControlId::RailTrackDouble ||
                            option == ui::UiControlId::RailTrackElevated || option == ui::UiControlId::RailTrackUnderground;
                        if (track_option) {
                            if (!rail_pending_start) {
                                rail_pending_start = rail_cursor;
                                rail_pending_start_snap = rail_cursor_snap;
                                const bool station_port_locked = rail_pending_start_snap &&
                                    rail_pending_start_snap->kind == rail::RailSnapKind::StationPort;
                                notification_feed.push(station_port_locked ?
                                    (rail_curve_mode ?
                                        "Station port locked: choose a curve control point" :
                                        "Station port locked: choose an end point") :
                                    (rail_curve_mode ?
                                        "Rail start selected: choose a curve control point" :
                                        "Rail start selected: choose an end point"),
                                    ui::NotificationSeverity::Info, utility_tick);
                                preview_upload_required = true;
                            } else if (rail_curve_mode && !rail_pending_control) {
                                // A manual curve's middle click is intentionally
                                // freeform; snapping is reserved for its real
                                // endpoints so the tangent can be shaped freely.
                                rail_pending_control = cursor;
                                notification_feed.push("Curve control selected: choose an end point",
                                    ui::NotificationSeverity::Info, utility_tick);
                                preview_upload_required = true;
                            }
                            else {
                                const auto elevation = option == ui::UiControlId::RailTrackElevated ? rail::RailElevationMode::Elevated :
                                    option == ui::UiControlId::RailTrackUnderground ? rail::RailElevationMode::Underground : rail::RailElevationMode::Surface;
                                const bool double_track = option == ui::UiControlId::RailTrackDouble;
                                std::vector<rail::RailTrackPlacementRequest> requests;
                                const auto append_path = [&](std::span<const RailWorldPoint> path,
                                    bool allow_automatic_bridge = true) {
                                    if (path.size() < 2U) return false;
                                    for (std::size_t segment = 1U; segment < path.size(); ++segment) {
                                        if (std::hypot(path[segment].x - path[segment - 1U].x,
                                                path[segment].y - path[segment - 1U].y) < 0.5) return false;
                                        requests.push_back({path[segment - 1U].x, path[segment - 1U].y,
                                            path[segment].x, path[segment].y, elevation, allow_automatic_bridge,
                                            transport::network_maximum_average_grade,
                                            construction_anarchy});
                                    }
                                    return true;
                                };
                                bool request_geometry_valid = construction_anarchy ?
                                    rail_current_path.size() >= 2U : rail_current_path_valid;
                                const bool paired_station_approach = double_track &&
                                    rail_current_path_has_station_pair;
                                const bool single_approach = double_track &&
                                    rail_current_path_single_approach;
                                if (request_geometry_valid && paired_station_approach) {
                                    // Both paths have exact station-port
                                    // endpoints. Submit their complete sampled
                                    // geometries as one transaction so a failed
                                    // companion cannot leave a half approach.
                                    // A promoted bridge endpoint would no
                                    // longer reuse a surface station-port
                                    // node. Reject instead of reporting a
                                    // disconnected station approach as built.
                                    request_geometry_valid = append_path(rail_current_path, false) &&
                                        append_path(rail_current_paired_path, false);
                                } else if (request_geometry_valid && double_track && !single_approach) {
                                    const auto first = rail_offset_path(rail_current_path, -2.2);
                                    const auto second = rail_offset_path(rail_current_path, 2.2);
                                    request_geometry_valid = append_path(first) && append_path(second);
                                } else if (request_geometry_valid) {
                                    request_geometry_valid = append_path(rail_current_path);
                                }
                                constexpr double rail_building_clearance_half_width = 1.70;
                                const bool building_occupied = !construction_anarchy && request_geometry_valid &&
                                    std::any_of(requests.begin(), requests.end(),
                                        [&](const rail::RailTrackPlacementRequest& request) {
                                            const std::array<RailWorldPoint, 2U> segment{{
                                                {request.start_x, request.start_z},
                                                {request.end_x, request.end_z}}};
                                            return occupied_corridor_intersects(segment,
                                                rail_building_clearance_half_width);
                                        });
                                if (building_occupied) {
                                    request_geometry_valid = false;
                                    rail_current_path_reason = "BuildingOccupied";
                                }
                                if (!request_geometry_valid || requests.empty()) {
                                    const auto* construction_error =
                                        rail_current_path_reason == "BuildingOccupied" ?
                                            "Rail corridor enters an occupied building parcel" :
                                        rail_current_path_reason == "PairedPortRequiresFreeOrPort" ?
                                            "Double station rail needs a free end or another station port; use single track for an existing rail" :
                                        rail_current_path_reason == "PairedPortTrackMismatch" ?
                                            "Double station rail must use the same track number at both station ports" :
                                        rail_current_path_reason == "PairedPortUnavailable" ?
                                            "Station port pair is no longer available; reselect the port" :
                                        rail_current_path_reason == "PairedPathInvalid" ?
                                            "Paired station approach is too short or has invalid geometry" :
                                            "Rail track is too short or has invalid geometry";
                                    notification_feed.push(construction_error,
                                        ui::NotificationSeverity::Warning, utility_tick);
                                } else {
                                    const auto before_construction = rail_network.capture_persistent_state();
                                    const auto built = rail_network.build_tracks_atomic(requests,
                                        terrain_heightfield, &water_geography);
                                    double total_cost = 0.0;
                                    for (const auto& segment : built.segments)
                                        total_cost += segment.estimated_cost;
                                    const bool affordable =
                                        total_cost <= visual_finance.available_construction_cash() + 1.0e-6;
                                    bool station_port_contract_valid = built.success();
                                    if (station_port_contract_valid && paired_station_approach &&
                                        !construction_anarchy) {
                                        const std::size_t primary_segment_count =
                                            rail_current_path.size() - 1U;
                                        const std::size_t paired_segment_count =
                                            rail_current_paired_path.size() - 1U;
                                        station_port_contract_valid =
                                            built.segments.size() ==
                                                primary_segment_count + paired_segment_count;
                                        const auto endpoint_matches = [&](const auto& snap,
                                            std::size_t segment_index, bool from) {
                                            return !snap || snap->kind != rail::RailSnapKind::StationPort ||
                                                (segment_index < built.segments.size() &&
                                                    (from ? built.segments[segment_index].from :
                                                        built.segments[segment_index].to) == snap->node_id);
                                        };
                                        station_port_contract_valid = station_port_contract_valid &&
                                            endpoint_matches(rail_pending_start_snap, 0U, true) &&
                                            endpoint_matches(rail_cursor_snap,
                                                primary_segment_count - 1U, false);
                                        const auto paired_start = rail_pending_start_snap &&
                                                rail_pending_start_snap->kind == rail::RailSnapKind::StationPort ?
                                            rail_network.parallel_station_port(*rail_pending_start_snap) :
                                            std::optional<rail::RailStationPort>{};
                                        const auto paired_end = rail_cursor_snap &&
                                                rail_cursor_snap->kind == rail::RailSnapKind::StationPort ?
                                            rail_network.parallel_station_port(*rail_cursor_snap) :
                                            std::optional<rail::RailStationPort>{};
                                        station_port_contract_valid = station_port_contract_valid &&
                                            (!paired_start ||
                                                built.segments[primary_segment_count].from ==
                                                    paired_start->node_id) &&
                                            (!paired_end ||
                                                built.segments[primary_segment_count +
                                                    paired_segment_count - 1U].to ==
                                                    paired_end->node_id);

                                        // With two station endpoints, both
                                        // platform tracks must immediately be
                                        // routable. This catches a visually
                                        // touching but topologically free end
                                        // before the player pays for it.
                                        if (station_port_contract_valid && rail_pending_start_snap &&
                                            rail_cursor_snap &&
                                            rail_pending_start_snap->kind == rail::RailSnapKind::StationPort &&
                                            rail_cursor_snap->kind == rail::RailSnapKind::StationPort &&
                                            rail_pending_start_snap->station_id !=
                                                rail_cursor_snap->station_id) {
                                            for (std::uint32_t track = 0U;
                                                track < rail::rail_standard_station_track_count; ++track) {
                                                const auto start_stop = rail_network.station_stop(
                                                    rail_pending_start_snap->station_id, track);
                                                const auto end_stop = rail_network.station_stop(
                                                    rail_cursor_snap->station_id, track);
                                                rail::RailServiceStop start_ref{};
                                                rail::RailServiceStop end_ref{};
                                                if (start_stop && end_stop) {
                                                    start_ref.station_id = start_stop->station_id;
                                                    start_ref.stop_node_id = start_stop->node_id;
                                                    start_ref.track_index = start_stop->track_index;
                                                    end_ref.station_id = end_stop->station_id;
                                                    end_ref.stop_node_id = end_stop->node_id;
                                                    end_ref.track_index = end_stop->track_index;
                                                }
                                                if (!start_stop || !end_stop ||
                                                    rail_network.route_between_stops(start_ref,
                                                        end_ref).empty()) {
                                                    station_port_contract_valid = false;
                                                    break;
                                                }
                                            }
                                        }
                                    }
                                    if (built.success() && !station_port_contract_valid) {
                                        std::string rollback_error;
                                        (void)rail_network.restore_persistent_state(
                                            before_construction, &rollback_error);
                                        notification_feed.push(
                                            "Station connection rejected: both platform tracks must attach to real station ports",
                                            ui::NotificationSeverity::Warning, utility_tick);
                                    } else if (built.success() && !affordable) {
                                        std::string rollback_error;
                                        (void)rail_network.restore_persistent_state(
                                            before_construction, &rollback_error);
                                        notification_feed.push("Insufficient funds",
                                            ui::NotificationSeverity::Warning, utility_tick);
                                    } else if (built.success()) {
                                        (void)visual_finance.record_capital_expenditure(total_cost);
                                        // Vacant zoning crossed by the new
                                        // railway must not later develop into
                                        // a building on top of the track.
                                        refresh_zoned_parcels();
                                        notification_feed.push("Rail track built", ui::NotificationSeverity::Info, utility_tick);
                                        (void)game_session.record_action(game::TutorialAction::RailTrackBuilt, utility_tick);
                                        audio_bridge.command_succeeded(audio::PlayerAudioAction::Rail, utility_tick, audio::AudioWorldPosition{static_cast<float>(rail_cursor.x), 0.0F, static_cast<float>(rail_cursor.y)});
                                        if (paired_station_approach) {
                                            notification_feed.push("Station ports paired: built both approach rails atomically",
                                                ui::NotificationSeverity::Info, utility_tick);
                                        } else if (single_approach) {
                                            notification_feed.push("Snapped existing rail: built one approach rail",
                                                ui::NotificationSeverity::Info, utility_tick);
                                        }
                                    } else {
                                        notification_feed.push("Rail track invalid; no partial track was built",
                                            ui::NotificationSeverity::Warning, utility_tick);
                                    }
                                }
                                rail_pending_start.reset();
                                rail_pending_start_snap.reset();
                                rail_pending_control.reset();
                                preview_upload_required = true;
                            }
                        } else if (option == ui::UiControlId::RailStation || option == ui::UiControlId::RailStationSurface ||
                            option == ui::UiControlId::RailStationElevated || option == ui::UiControlId::RailStationUnderground) {
                            const auto station_mode = option == ui::UiControlId::RailStationElevated ? rail::RailElevationMode::Elevated :
                                option == ui::UiControlId::RailStationUnderground ? rail::RailElevationMode::Underground : rail::RailElevationMode::Surface;
                            const auto station_binding = station_mode == rail::RailElevationMode::Surface ?
                                rail_vertical_slice.active_station_binding() :
                                std::optional<rail::StationDocumentRevision>{};
                            // The standard station is 21 m long before its
                            // hall/canopies. An orientation-independent square
                            // prevents those real station pieces from being
                            // committed through an existing building parcel.
                            const building::ParcelFootprint station_occupancy{
                                cursor.x, cursor.y, 28.0, 28.0, 0.0};
                            const bool station_building_occupied = !construction_anarchy &&
                                occupied_building_footprint_intersects(station_occupancy);
                            constexpr double station_cost = 2400.0;
                            const bool station_affordable =
                                station_cost <= visual_finance.available_construction_cash() + 1.0e-6;
                            const auto id = station_building_occupied || !station_affordable ? 0U :
                                rail_network.add_station(cursor.x, cursor.y,
                                "Station " + std::to_string(rail_network.stations().size() + 1U),
                                terrain_heightfield, 2U, station_mode,
                                station_binding.value_or(rail::StationDocumentRevision{}));
                            if (id != 0U) {
                                refresh_zoned_parcels();
                                std::string preload_warning;
                                if (!prime_station_asset_decorators("station placement", &preload_warning) &&
                                    !preload_warning.empty()) {
                                    notification_feed.push(preload_warning,
                                        ui::NotificationSeverity::Warning, utility_tick);
                                }
                                (void)visual_finance.record_capital_expenditure(station_cost);
                                (void)game_session.record_action(game::TutorialAction::RailStationBuilt, utility_tick);
                                audio_bridge.command_succeeded(audio::PlayerAudioAction::Rail, utility_tick,
                                    audio::AudioWorldPosition{static_cast<float>(cursor.x), 0.0F,
                                        static_cast<float>(cursor.y)});
                                if (station_binding) {
                                    notification_feed.push("Station asset revision bound to this 2-platform station",
                                        ui::NotificationSeverity::Info, utility_tick);
                                }
                            }
                            else notification_feed.push(!station_affordable ? "Insufficient funds" :
                                station_building_occupied ?
                                "Station footprint enters an occupied building parcel" :
                                "Station location invalid", ui::NotificationSeverity::Warning, utility_tick);
                        } else if (player_ui.active_option == ui::UiControlId::RailDepot) {
                            const bool depot_snap_valid = rail_cursor_snap &&
                                (rail_cursor_snap->kind == rail::RailSnapKind::Node ||
                                    rail_cursor_snap->kind == rail::RailSnapKind::StationPort);
                            constexpr double depot_cost = 3600.0;
                            const bool depot_affordable =
                                depot_cost <= visual_finance.available_construction_cash() + 1.0e-6;
                            if (!depot_affordable) {
                                notification_feed.push("Insufficient funds",
                                    ui::NotificationSeverity::Warning, utility_tick);
                            } else if (!construction_anarchy && !depot_snap_valid) {
                                notification_feed.push("Snap the depot to a surface rail node or station track end before placing it",
                                    ui::NotificationSeverity::Warning, utility_tick);
                            } else {
                                const auto id = rail_network.add_depot(rail_cursor.x, rail_cursor.y,
                                    terrain_heightfield);
                                if (id != 0U && (construction_anarchy ||
                                    rail_network.depot_has_physical_connection(id))) {
                                    refresh_zoned_parcels();
                                    (void)visual_finance.record_capital_expenditure(depot_cost);
                                    (void)game_session.record_action(game::TutorialAction::RailDepotBuilt, utility_tick);
                                    audio_bridge.command_succeeded(audio::PlayerAudioAction::Rail, utility_tick,
                                        audio::AudioWorldPosition{static_cast<float>(rail_cursor.x), 0.0F,
                                            static_cast<float>(rail_cursor.y)});
                                    notification_feed.push("Rail depot snapped to a connected rail endpoint",
                                        ui::NotificationSeverity::Info, utility_tick);
                                } else {
                                    notification_feed.push("Depot location invalid", ui::NotificationSeverity::Warning,
                                        utility_tick);
                                }
                            }
                        } else if (player_ui.active_option == ui::UiControlId::RailService || player_ui.active_option == ui::UiControlId::RailServiceRapid) {
                            std::optional<rail::RailSnapTarget> nearest_stop;
                            constexpr std::array rail_stop_modes{rail::RailElevationMode::Surface,
                                rail::RailElevationMode::Elevated, rail::RailElevationMode::Underground};
                            for (const auto mode : rail_stop_modes) {
                                const auto candidate = rail_network.find_snap_target({cursor.x, cursor.y, 2.2,
                                    mode, false, false, true});
                                if (!candidate || candidate->kind != rail::RailSnapKind::StationStop) continue;
                                if (!nearest_stop || candidate->distance < nearest_stop->distance - 1.0e-9 ||
                                    (std::abs(candidate->distance - nearest_stop->distance) <= 1.0e-9 &&
                                        std::tie(candidate->station_id, candidate->track_index) <
                                        std::tie(nearest_stop->station_id, nearest_stop->track_index))) {
                                    nearest_stop = candidate;
                                }
                            }
                            if (!nearest_stop) {
                                notification_feed.push("Select a coloured station stop point", ui::NotificationSeverity::Info, utility_tick);
                                rail_line_message = "Select a coloured station stop point.";
                                rail_line_error = rail_line_builder.active();
                            } else {
                                const bool rapid = player_ui.active_option == ui::UiControlId::RailServiceRapid;
                                if (!rail_line_builder.active()) {
                                    const auto ordinal = rail_network.services().size() + 1U;
                                    rail_line_builder.begin((rapid ? "Metro Rapid " : "Metro Local ") +
                                        std::to_string(ordinal), rapid ? rail::RailServiceType::Rapid :
                                        rail::RailServiceType::Local);
                                    rail_line_error = false;
                                }
                                const auto physical_stop = rail_network.station_stop(nearest_stop->station_id,
                                    nearest_stop->track_index);
                                if (!physical_stop || physical_stop->node_id != nearest_stop->node_id) {
                                    rail_line_validation = rail_line_builder.validate(rail_network);
                                    rail_line_error = true;
                                    rail_line_message = "Selected station stop is no longer available.";
                                    notification_feed.push(rail_line_message, ui::NotificationSeverity::Warning,
                                        utility_tick);
                                } else {
                                    rail::RailStationStopRef selected_stop{};
                                    selected_stop.station_id = physical_stop->station_id;
                                    selected_stop.stop_node_id = physical_stop->node_id;
                                    selected_stop.track_index = physical_stop->track_index;
                                    const auto result = rail_line_builder.append_stop(rail_network, selected_stop);
                                    rail_line_validation = rail_line_builder.validate(rail_network);
                                    if (result.changed) {
                                        const auto* draft = rail_line_builder.draft();
                                        const auto count = draft != nullptr ? draft->stops.size() : 0U;
                                        rail_line_message = count < 2U ?
                                            "Choose the next coloured stop point." : "Add more stops or confirm the line.";
                                        rail_line_error = false;
                                        notification_feed.push("Rail stop selected: track " +
                                            std::to_string(physical_stop->track_index + 1U),
                                            ui::NotificationSeverity::Info, utility_tick);
                                    } else if (!result.validation.issues.empty()) {
                                        rail_line_error = true;
                                        rail_line_message = std::string(rail::rail_line_issue_message(
                                            result.validation.issues.front().code));
                                        notification_feed.push(rail_line_message, ui::NotificationSeverity::Warning,
                                            utility_tick);
                                    }
                                }
                                preview_upload_required = true;
                            }
                        }
                    } else if (utility_facility_mode) {
                        if (utility_facility_preview.valid) {
                            player_commands.enqueue(ui::PlaceUtilityFacilityCommand{*utility_facility_mode,
                                utility_facility_preview.footprint.x, utility_facility_preview.footprint.z,
                                utility_facility_preview.footprint.rotation, 250.0});
                        } else {
                            notification_feed.push(utility_facility_preview.reason.empty() ?
                                "施設を道路沿いの空き地へ配置してください" : utility_facility_preview.reason,
                                ui::NotificationSeverity::Warning, utility_tick);
                        }
                    } else if (civic_placement_mode) {
                        if (const auto* chunk = utility_chunk_at(cursor.x, cursor.y)) {
                            player_commands.enqueue(ui::PlaceCivicCommand{civic_service, chunk->coord(), 500.0});
                        }
                    } else if (zoning_mode) {
                        zoning_tool.begin(cursor.x, cursor.y);
                        zoning_tool.set_grid_cells(ensure_complete_zoning_grid());
                        zoning_pointer_active = true;
                    } else if (utility_mode != UtilityMode::Road) {
                        const auto node = utility_node_at(cursor.x, cursor.y);
                        if (pending_utility_node == 0U) pending_utility_node = node;
                        else if (pending_utility_node != node) {
                            const auto network = utility_mode == UtilityMode::Water ? ui::UtilityNetworkKind::Water :
                                utility_mode == UtilityMode::Sewage ? ui::UtilityNetworkKind::Sewage : ui::UtilityNetworkKind::Power;
                            player_commands.enqueue(ui::PlaceUtilityLineCommand{network, pending_utility_node, node, 100.0});
                            pending_utility_node = 0U;
                        }
                    }
                    if (!civic_placement_mode && !zoning_mode && utility_mode == UtilityMode::Road && player_ui.tool == ui::PlayerTool::Road) {
                        if (!road_tool.placing()) {
                            road_start_height_offset = road_height_offset;
                            road_start_surface_elevation = cursor_on_road_surface ?
                                std::optional<double>{cursor_surface_elevation} : std::nullopt;
                            road_start_on_elevated_surface = cursor_on_elevated_surface;
                        }
                        apply_road_height_profile(cursor,
                            cursor_on_road_surface ? std::optional<double>{cursor_surface_elevation} : std::nullopt,
                            cursor_on_elevated_surface);
                        if (road_tool.accept_click(cursor)) {
                            if (road_tool.mode() == transport::RoadToolMode::Grid) {
                                const auto layout = road_tool.grid_layout();
                                std::vector<transport::RoadPlacementRequest> requests;
                                if (layout.valid) {
                                    requests.reserve(layout.roads.size());
                                    for (const auto& request : layout.roads)
                                        requests.push_back(configure_road_request(request));
                                }
                                player_commands.enqueue(ui::BuildRoadGridCommand{
                                    std::move(requests), active_custom_road});
                            } else {
                                player_commands.enqueue(ui::BuildRoadCommand{
                                    configure_road_request(road_tool.preview_request()), active_custom_road});
                                if (road_tool.parallel())
                                    player_commands.enqueue(ui::BuildRoadCommand{
                                        configure_road_request(road_tool.parallel_request()), active_custom_road});
                            }
                        }
                    }
                    preview_upload_required = true;
                }
                if (terrain_pointer_active && terrain_tool_mode != TerrainToolMode::None &&
                    terrain_tool_mode != TerrainToolMode::Slope) {
                    if (window.left_button_down()) {
                        const auto spacing = std::max(0.30, terrain_brush_radius * 0.12);
                        if (std::hypot(cursor.x - last_terrain_stroke_point.x,
                            cursor.y - last_terrain_stroke_point.y) >= spacing) {
                            current_terrain_brush.center_x = cursor.x;
                            current_terrain_brush.center_z = cursor.y;
                            current_terrain_brush.end_x = cursor.x;
                            current_terrain_brush.end_z = cursor.y;
                            if (terrain_level_height)
                                current_terrain_brush.target_height = *terrain_level_height;
                            auto edit = terrain::apply_terrain_brush(
                                terrain_heightfield, current_terrain_brush);
                            if (edit.success) {
                                terrain::merge_terrain_deltas(terrain_stroke_delta, edit.delta);
                                refresh_after_terrain_edit(edit);
                            }
                            last_terrain_stroke_point = cursor;
                        }
                    } else {
                        terrain_edit_history.push(std::move(terrain_stroke_delta));
                        terrain_stroke_delta = {};
                        terrain_pointer_active = false;
                        terrain_level_height.reset();
                        preview_upload_required = true;
                    }
                }
                constexpr auto terrain_dependency_idle_delay = std::chrono::milliseconds(120);
                if (!terrain_pointer_active && !pending_terrain_refresh.pages.empty() &&
                    std::chrono::steady_clock::now() - pending_terrain_refresh.last_edit >=
                        terrain_dependency_idle_delay) {
                    flush_terrain_edit_dependencies();
                }
                if (zoning_pointer_active && zoning_mode) {
                    zoning_tool.move(cursor.x, cursor.y);
                    if (!window.left_button_down()) {
                        const auto painted = zoning_tool.finish();
                        zoning_pointer_active = false;
                        if (painted.valid) {
                            if (!zoning_erase && !painted.cells.empty()) {
                                ui::ApplyZoneCommand command{};
                                command.area = painted.area;
                                command.type = zoning_type;
                                command.density = zoning_density;
                                command.areas = painted.cells;
                                player_commands.enqueue(std::move(command));
                            } else if (zoning_erase && !painted.cells.empty()) {
                                ui::ClearZoneCommand command{};
                                command.areas = painted.cells;
                                player_commands.enqueue(std::move(command));
                            }
                        }
                        preview_upload_required = true;
                    }
                }
                // Menus and modal screens must be quiescent.  Before this gate the
                // economy/finance systems advanced while the application was still
                // sitting on Main Menu, so a user could enter New Game with a
                // pre-aged city and autosave timing already consumed.
                // Simulation ticks are deliberately decoupled from render frames.  Running
                // a full city update once per frame made 1x speed mean 60+ simulation
                // ticks/second on a 60 Hz display, leaving too little time for rendering.
                constexpr double simulation_tick_period = fixed_simulation_tick_seconds;
                // x100 at 60 FPS requires about 33 fixed 20 Hz simulation ticks per
                // rendered frame.  Keep headroom for frame-time variation without
                // allowing an unlimited catch-up spiral after a long stall.
                constexpr std::uint8_t maximum_simulation_steps_per_frame = 64U;
                const auto speed = (game_active && player_ui.screen == ui::UiScreen::City)
                    ? ui::simulation_speed_multiplier(player_ui.speed) : 0U;
                if (speed == 0U) {
                    simulation_accumulator = 0.0;
                } else {
                    simulation_accumulator = std::min(
                        simulation_accumulator + frame_delta * static_cast<double>(speed),
                        simulation_tick_period * static_cast<double>(maximum_simulation_steps_per_frame));
                }
                std::uint8_t simulation_steps = 0U;
                while (simulation_accumulator >= simulation_tick_period &&
                    simulation_steps < maximum_simulation_steps_per_frame) {
                    simulation_accumulator -= simulation_tick_period;
                    ++simulation_steps;
                }
                frame_simulation_diagnostics = {};
                const bool measure_simulation = render_benchmark || !perf_capture_path.empty();
                if (measure_simulation && simulation_steps != 0U) {
                    frame_simulation_diagnostics.first_tick = utility_tick + 1U;
                    frame_simulation_diagnostics.last_tick = utility_tick + simulation_steps;
                }
                const auto simulation_started = std::chrono::steady_clock::now();
                const auto simulation_thread_cpu_started =
                    measure_simulation && simulation_steps != 0U ? current_thread_cpu_time() : std::nullopt;
                const auto measure_simulation_phase = [&](double& elapsed_ms, auto&& work) {
                    if (!measure_simulation) {
                        std::forward<decltype(work)>(work)();
                        return;
                    }
                    const auto started = std::chrono::steady_clock::now();
                    std::forward<decltype(work)>(work)();
                    elapsed_ms += std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - started).count();
                };
                for (std::uint8_t simulation_step = 0U; simulation_step < simulation_steps; ++simulation_step) {
                    ++utility_tick;
                    measure_simulation_phase(frame_simulation_diagnostics.rail_ms, [&] {
                        if (train_cab_view && train_cab_current_pose)
                            train_cab_previous_pose = train_cab_current_pose;
                        rail_network.tick(utility_tick);
                        rail_vertical_slice.tick(rail_network);
                        if (train_cab_view) {
                            if (const auto pose = select_cab_pose()) {
                                if (!perf_capture_path.empty() && train_cab_current_pose &&
                                    train_cab_current_pose->valid && pose->valid) {
                                    const double pose_step = std::hypot(
                                        pose->x - train_cab_current_pose->x,
                                        pose->z - train_cab_current_pose->z);
                                    const double heading_step = std::abs(std::remainder(
                                        pose->heading_radians - train_cab_current_pose->heading_radians,
                                        std::numbers::pi_v<double> * 2.0));
                                    cab_soak_diagnostics.maximum_pose_step_metres = std::max(
                                        cab_soak_diagnostics.maximum_pose_step_metres, pose_step);
                                    cab_soak_diagnostics.maximum_heading_step_degrees = std::max(
                                        cab_soak_diagnostics.maximum_heading_step_degrees,
                                        heading_step * 180.0 / std::numbers::pi_v<double>);
                                    const double maximum_physical_step = std::max(
                                        pose->speed_metres_per_second,
                                        train_cab_current_pose->speed_metres_per_second) *
                                        fixed_simulation_tick_seconds + 0.25;
                                    if (pose_step > maximum_physical_step)
                                        ++cab_soak_diagnostics.teleport_count;
                                    if (heading_step > std::numbers::pi_v<double> * 0.5)
                                        ++cab_soak_diagnostics.instant_reversal_count;
                                }
                                if (!train_cab_previous_pose)
                                    train_cab_previous_pose = *pose;
                                train_cab_current_pose = *pose;
                                ++cab_soak_diagnostics.pose_updates;
                            } else {
                                train_cab_current_pose.reset();
                                if (!perf_capture_path.empty())
                                    ++cab_soak_diagnostics.lost_pose_ticks;
                            }
                        }
                        if (benchmark_rail_runtime.required) {
                            ++benchmark_rail_runtime.fixed_tick_calls;
                            sample_benchmark_rail_runtime();
                        }
                    });
                    measure_simulation_phase(frame_simulation_diagnostics.routing_ms, [&] {
                        if (routing_debounce.advance_frame()) {
                            compile_routing();
                            assignment_delay_frames = 2U;
                        }
                        if (assignment_delay_frames > 0U && --assignment_delay_frames == 0U)
                            run_assignment();
                    });
                    measure_simulation_phase(frame_simulation_diagnostics.economy_ms, [&] {
                        const auto completed_job_capacity = parcel_buildings.completed_job_capacity_by_chunk();
                        std::vector<economy::JobCapacityInput> job_capacity_inputs(completed_job_capacity.size());
                        for (std::size_t i = 0; i < completed_job_capacity.size(); ++i) {
                            job_capacity_inputs[i].chunk = utility_world.chunks()[i].coord();
                            job_capacity_inputs[i].commercial = completed_job_capacity[i].commercial;
                            job_capacity_inputs[i].industrial = completed_job_capacity[i].industrial;
                            job_capacity_inputs[i].office = completed_job_capacity[i].office;
                        }
                        visual_economy.set_job_capacity_inputs(job_capacity_inputs);
                        const auto event_modifier = game_session.effective_modifiers();
                        economy::EconomyShock event_shock{};
                        event_shock.external_demand_multiplier = std::max(0.0, 1.0 + event_modifier.demand);
                        event_shock.employment_multiplier = std::max(0.0, 1.0 - event_modifier.unemployment);
                        event_shock.export_capacity_multiplier = std::max(0.0, 1.0 + event_modifier.export_capacity);
                        (void)visual_economy.tick(utility_tick, economy::EconomyMode::Lod, event_shock);
                        for (std::size_t i = 0; i < visual_utility_demand_inputs.size(); ++i) {
                            const auto& economy_state = visual_economy.chunks()[i];
                            visual_utility_demand_inputs[i].commercial_activity = economy_state.sectors[static_cast<std::size_t>(economy::Sector::Services)].employment;
                            visual_utility_demand_inputs[i].industrial_activity = economy_state.sectors[static_cast<std::size_t>(economy::Sector::Manufacturing)].employment;
                            visual_utility_demand_inputs[i].industrial_production = economy_state.sectors[static_cast<std::size_t>(economy::Sector::Manufacturing)].production;
                            visual_utility_demand_inputs[i].office_activity = economy_state.office_activity;
                        }
                    });
                    measure_simulation_phase(frame_simulation_diagnostics.utility_ms, [&] {
                        utility_loop.set_demand_inputs(visual_utility_demand_inputs);
                        auto update_reason = water::PopulationUtilityUpdateReason::Reused;
                        if (measure_simulation) update_reason = utility_loop.update_reason(utility_tick);
                        const bool utility_solved = utility_loop.update_if_needed(utility_tick);
                        if (measure_simulation) {
                            ++frame_simulation_diagnostics.utility_update_calls;
                            switch (update_reason) {
                            case water::PopulationUtilityUpdateReason::Reused:
                                ++frame_simulation_diagnostics.utility_reused_count;
                                break;
                            case water::PopulationUtilityUpdateReason::Initial:
                                ++frame_simulation_diagnostics.utility_initial_count;
                                break;
                            case water::PopulationUtilityUpdateReason::DemandChanged:
                                ++frame_simulation_diagnostics.utility_demand_changed_count;
                                break;
                            case water::PopulationUtilityUpdateReason::NetworkChanged:
                                ++frame_simulation_diagnostics.utility_network_changed_count;
                                break;
                            case water::PopulationUtilityUpdateReason::Cadence:
                                ++frame_simulation_diagnostics.utility_cadence_count;
                                break;
                            case water::PopulationUtilityUpdateReason::Forced:
                                ++frame_simulation_diagnostics.utility_forced_count;
                                break;
                            }
                            if (utility_solved) {
                                ++frame_simulation_diagnostics.utility_solve_count;
                                const auto& metrics = utility_loop.metrics();
                                frame_simulation_diagnostics.utility_full_solve_ms += metrics.full_solve_ms;
                                frame_simulation_diagnostics.utility_demand_derivation_ms += metrics.demand_derivation_ms;
                                frame_simulation_diagnostics.utility_water_solve_ms += metrics.water_solve_ms;
                                frame_simulation_diagnostics.utility_sewage_generation_ms += metrics.sewage_generation_ms;
                                frame_simulation_diagnostics.utility_sewage_solve_ms += metrics.sewage_solve_ms;
                            }
                        }
                        (void)visual_finance.set_utility_operating_cost(
                            static_cast<double>(water_network.pipes().size() + sewage_network.pipes().size()) * 0.35 +
                            static_cast<double>(water_network.sources().size() + water_network.treatments().size() + sewage_network.treatments().size()) * 2.0);
                    });
                    measure_simulation_phase(frame_simulation_diagnostics.housing_ms, [&] {
                        const auto completed_residential_capacity =
                            parcel_buildings.completed_residential_capacity_by_chunk();
                        for (std::size_t i = 0; i < completed_residential_capacity.size(); ++i) {
                            (void)visual_housing.set_residential_capacity(
                                i, completed_residential_capacity[i]);
                        }
                        for (std::size_t i = 0; i < visual_housing_inputs.size(); ++i) {
                            const auto& external = visual_land_value.external_inputs()[i];
                            const double civic_outcome = visual_outcomes.chunks()[i].health * 0.30 +
                                visual_outcomes.chunks()[i].human_capital * 0.30 +
                                visual_outcomes.chunks()[i].public_safety * 0.40;
                            const auto& utility = utility_loop.services()[i];
                            visual_housing_inputs[i] = land_use::HousingMarketInput{
                                visual_land_value.value(i, land_use::LandValueUse::Residential),
                                external.passenger_accessibility,
                                civic_outcome,
                                i < visual_finance.tax_bases().size() ? visual_finance.tax_bases()[i].residential_burden : 0.0,
                                utility.water_service_reliability, utility.sewage_service_reliability};
                        }
                        visual_housing.set_market_inputs(visual_housing_inputs);
                        // Feed the previous migration decision back into the
                        // housing market. Without this edge, blocked or desired
                        // arrivals never become housing demand and the permit
                        // system can only react to households that already live
                        // in the city.
                        (void)visual_housing.update(utility_tick, visual_economy,
                            visual_migration.states(),
                            visual_migration.last_destination_desired(),
                            visual_migration.last_destination_housing_blocked(),
                            zoning.residential_development_permissions());
                    });
                    measure_simulation_phase(frame_simulation_diagnostics.goods_ms, [&] {
                        if (!routing.nodes().empty()) {
                            const auto transport_mapping = transport::map_chunks_to_network(utility_world, routing);
                            (void)visual_goods.tick(utility_tick, utility_world, visual_economy, visual_land_use, visual_transport, routing, transport_mapping);
                            if (visual_transport.metrics().updated) {
                                road_cache.update_traffic(routing.all_segment_statistics());
                                page_upload_required = true;
                            }
                            visual_goods.apply_economy_feedback(visual_economy);
                            visual_transport.apply_economy_feedback(visual_economy);
                        }
                        auto visual_logistics_inputs = std::vector<land_use::LandUseLogisticsInput>(
                            visual_land_use.logistics_inputs().begin(), visual_land_use.logistics_inputs().end());
                        for (std::size_t i = 0; i < visual_logistics_inputs.size(); ++i) {
                            const auto& utility = utility_loop.services()[i];
                            visual_logistics_inputs[i].commercial_water_reliability = utility.water_service_reliability;
                            visual_logistics_inputs[i].commercial_sewage_reliability = utility.sewage_service_reliability;
                            visual_logistics_inputs[i].industrial_water_reliability = utility.water_service_reliability;
                            visual_logistics_inputs[i].industrial_sewage_reliability = utility.sewage_service_reliability;
                            visual_logistics_inputs[i].office_water_reliability = utility.water_service_reliability;
                            visual_logistics_inputs[i].office_sewage_reliability = utility.sewage_service_reliability;
                            visual_logistics_inputs[i].office_accessibility = visual_land_value_inputs[i].passenger_accessibility;
                            visual_land_value_inputs[i].water_service_reliability = utility.water_service_reliability;
                            visual_land_value_inputs[i].sewage_service_reliability = utility.sewage_service_reliability;
                        }
                        visual_land_use.set_logistics_inputs(visual_logistics_inputs);
                    });
                    measure_simulation_phase(frame_simulation_diagnostics.migration_ms, [&] {
                        for (std::size_t i = 0; i < visual_migration_inputs.size(); ++i) {
                            const auto& housing = visual_housing.chunks()[i];
                            const auto& external = visual_land_value.external_inputs()[i];
                            const auto& transport_state = visual_transport.chunks()[i];
                            visual_migration_inputs[i] = simulation::MigrationResidentialInput{
                                utility_world.chunks()[i].coord(), housing.affordability,
                                housing.residential_capacity > 0 ? static_cast<double>(housing.vacant_units) / static_cast<double>(housing.residential_capacity) : 0.0,
                                static_cast<double>(housing.residential_capacity),
                                visual_land_value.value(i, land_use::LandValueUse::Residential),
                                visual_transport.metrics().updated ? transport_state.employment_accessibility : external.passenger_accessibility,
                                visual_transport.metrics().updated ? transport_state.commute_burden : external.congestion,
                                visual_outcomes.chunks()[i].health * 0.30 +
                                    visual_outcomes.chunks()[i].human_capital * 0.30 +
                                    visual_outcomes.chunks()[i].public_safety * 0.40,
                                visual_economy.chunks()[i].infrastructure_condition};
                        }
                        visual_migration.set_residential_inputs(visual_migration_inputs);
                        auto migration_receiving_capacity =
                            visual_housing.receiving_capacity_people();
                        if (playable_city_fixture) {
                            // The aggregate housing system tracks vacant dwelling
                            // units, while authored parcel capacities are expressed
                            // as residents.  Chunk initialization is intentionally
                            // uniform, so summing the per-chunk vacant-unit estimate
                            // can otherwise create more receiving room than the
                            // completed buildings contain city-wide.  Preserve the
                            // geographic preference of the housing estimate, but cap
                            // it at the authoritative authored spare capacity.
                            std::copy(migration_receiving_capacity.begin(),
                                migration_receiving_capacity.end(),
                                visual_migration_receiving_capacity.begin());
                            const auto completed_capacity = static_cast<std::uint64_t>(
                                std::llround(parcel_buildings.metrics().residential_capacity));
                            const auto population = utility_world.total_population();
                            const auto authored_spare = completed_capacity > population ?
                                completed_capacity - population : 0U;
                            const auto raw_total = std::accumulate(
                                migration_receiving_capacity.begin(),
                                migration_receiving_capacity.end(), std::uint64_t{0});
                            const auto capped_total = std::min(authored_spare, raw_total);
                            std::uint64_t raw_seen = 0U;
                            std::uint64_t capped_seen = 0U;
                            for (std::size_t i = 0;
                                 i < visual_migration_receiving_capacity.size(); ++i) {
                                raw_seen += migration_receiving_capacity[i];
                                const auto cumulative = raw_total > 0U ?
                                    static_cast<std::uint64_t>(std::llround(
                                        static_cast<double>(capped_total) *
                                        static_cast<double>(raw_seen) /
                                        static_cast<double>(raw_total))) : 0U;
                                visual_migration_receiving_capacity[i] =
                                    cumulative - capped_seen;
                                capped_seen = cumulative;
                            }
                            migration_receiving_capacity =
                                visual_migration_receiving_capacity;
                        }
                        (void)visual_migration.tick(utility_tick, utility_world,
                            visual_economy, migration_receiving_capacity);
                        visual_housing.sync_after_migration();
                    });
                    measure_simulation_phase(frame_simulation_diagnostics.land_use_ms, [&] {
                        const auto completed_job_capacity = parcel_buildings.completed_job_capacity_by_chunk();
                        const auto& land_use_config = visual_land_use.config();
                        for (std::size_t i = 0; i < completed_job_capacity.size(); ++i) {
                            (void)visual_land_use.set_built_capacity(i, land_use::LandUseComponent::Commercial,
                                completed_job_capacity[i].commercial * land_use_config.commercial_space_per_job);
                            (void)visual_land_use.set_built_capacity(i, land_use::LandUseComponent::Industrial,
                                completed_job_capacity[i].industrial * land_use_config.industrial_space_per_job);
                            (void)visual_land_use.set_built_capacity(i, land_use::LandUseComponent::Office,
                                completed_job_capacity[i].office * land_use_config.office_space_per_job);
                        }
                        for (std::size_t i = 0; i < visual_land_value_inputs.size(); ++i) {
                            const auto& property = visual_land_use.chunks()[i];
                            visual_land_value_inputs[i].commercial_rent = property.commercial.rent_index;
                            visual_land_value_inputs[i].industrial_rent = property.industrial.rent_index;
                            visual_land_value_inputs[i].commercial_pressure = property.commercial.potential_development_pressure;
                            visual_land_value_inputs[i].industrial_pressure = property.industrial.potential_development_pressure;
                            visual_land_value_inputs[i].office_rent = property.office.rent_index;
                            visual_land_value_inputs[i].office_pressure = property.office.potential_development_pressure;
                            visual_land_value_inputs[i].office_accessibility = visual_land_value_inputs[i].passenger_accessibility;
                            visual_land_value_inputs[i].education_signal = visual_outcomes.chunks()[i].human_capital;
                            visual_land_value_inputs[i].civic_quality = visual_outcomes.chunks()[i].health * 0.30 +
                                visual_outcomes.chunks()[i].human_capital * 0.30 +
                                visual_outcomes.chunks()[i].public_safety * 0.40;
                        }
                        visual_land_value.set_external_inputs(visual_land_value_inputs);
                        (void)visual_land_value.update(utility_tick);
                        (void)visual_land_use.update(utility_tick);
                    });
                    measure_simulation_phase(frame_simulation_diagnostics.civic_development_ms, [&] {
                        const auto funding = visual_finance.effective_civic_funding();
                        for (std::size_t i = 0; i < funding.size(); ++i)
                            (void)visual_civic.set_funding_level(static_cast<civic::CivicServiceType>(i), funding[i]);
                        (void)visual_civic.update(utility_tick);
                    });
                    bool parcel_visual_update_required = false;
                    measure_simulation_phase(frame_simulation_diagnostics.parcel_updates_ms, [&] {
                        const auto completed_job_capacity = parcel_buildings.completed_job_capacity_by_chunk();
                        const auto committed_capacity = parcel_buildings.chunk_aggregates();
                        const auto vacancy_ratio = [](double capacity, double occupied) {
                            return capacity > 0.0 ?
                                std::clamp(1.0 - occupied / capacity, 0.0, 1.0) : 0.0;
                        };
                        for (std::size_t i = 0; i < parcel_development_inputs.size(); ++i) {
                            const auto& housing = visual_housing.chunks()[i]; const auto& land = visual_land_use.chunks()[i]; const auto& utility = utility_loop.services()[i]; const auto& economy_chunk = visual_economy.chunks()[i]; const auto power_ratio = i < power_loop.services().size() ? power_loop.services()[i].service_ratio : 1.0; auto& input = parcel_development_inputs[i];
                            input.demand[0] = std::clamp(housing.potential_development_pressure, 0.0, 1.0); input.demand[1] = std::clamp(land.commercial.potential_development_pressure, 0.0, 1.0); input.demand[2] = std::clamp(land.industrial.potential_development_pressure, 0.0, 1.0); input.demand[3] = (input.demand[0] + input.demand[1]) * 0.5; input.demand[4] = std::clamp(land.office.potential_development_pressure, 0.0, 1.0);
                            const auto services_filled = economy_chunk.sectors[static_cast<std::size_t>(economy::Sector::Services)].employment;
                            const auto industrial_filled = economy_chunk.sectors[static_cast<std::size_t>(economy::Sector::Food)].employment + economy_chunk.sectors[static_cast<std::size_t>(economy::Sector::Manufacturing)].employment;
                            input.vacancy[0] = vacancy_ratio(static_cast<double>(housing.residential_capacity), static_cast<double>(housing.occupied_units));
                            input.vacancy[1] = vacancy_ratio(completed_job_capacity[i].commercial, std::max(0.0, services_filled - economy_chunk.office_jobs_filled));
                            input.vacancy[2] = vacancy_ratio(completed_job_capacity[i].industrial, industrial_filled);
                            input.vacancy[3] = (input.vacancy[0] + input.vacancy[1]) * 0.5;
                            input.vacancy[4] = vacancy_ratio(completed_job_capacity[i].office, economy_chunk.office_jobs_filled);
                            input.committed_capacity = {};
                            input.committed_vacancy = {};
                            if (i < committed_capacity.size()) {
                                input.committed_capacity = committed_capacity[i].capacity;
                                const auto projected_housing_demand = std::max(
                                    static_cast<double>(housing.occupied_units),
                                    housing.residential_demand);
                                input.committed_vacancy[0] = vacancy_ratio(
                                    input.committed_capacity[0], projected_housing_demand);
                                input.committed_vacancy[1] = vacancy_ratio(
                                    input.committed_capacity[1],
                                    std::max(0.0, services_filled - economy_chunk.office_jobs_filled));
                                input.committed_vacancy[2] = vacancy_ratio(
                                    input.committed_capacity[2], industrial_filled);
                                input.committed_capacity[3] =
                                    input.committed_capacity[0] + input.committed_capacity[1];
                                input.committed_vacancy[3] = vacancy_ratio(
                                    input.committed_capacity[3],
                                    projected_housing_demand +
                                        std::max(0.0, services_filled -
                                            economy_chunk.office_jobs_filled));
                                input.committed_vacancy[4] = vacancy_ratio(
                                    input.committed_capacity[4], economy_chunk.office_jobs_filled);
                            }
                            input.available_floor_space = {};
                            input.available_floor_space[static_cast<std::size_t>(building::BuildingUse::Commercial)] = land.commercial.vacant_space;
                            input.available_floor_space[static_cast<std::size_t>(building::BuildingUse::Industrial)] = land.industrial.vacant_space;
                            input.available_floor_space[static_cast<std::size_t>(building::BuildingUse::Office)] = land.office.vacant_space;
                            input.available_floor_space[static_cast<std::size_t>(building::BuildingUse::Mixed)] = land.commercial.vacant_space;
                            input.starter_bootstrap = false;
                            if (utility_world.total_population() == 0U &&
                                parcel_buildings.metrics().building_count == 0U) {
                                const auto parcels = parcel_buildings.parcels_for_chunk(
                                    static_cast<std::uint32_t>(i));
                                const bool has_residential_seed = std::any_of(parcels.begin(), parcels.end(),
                                    [](const auto& parcel) {
                                        return parcel.land_use == building::BuildingUse::Residential ||
                                            parcel.land_use == building::BuildingUse::Mixed;
                                    });
                                if (has_residential_seed) {
                                    input.demand[0] = std::max(input.demand[0], 0.80);
                                    input.starter_bootstrap = true;
                                }
                            }
                            input.land_value = std::clamp(visual_land_value.value(i, land_use::LandValueUse::Residential), 0.0, 1.0); input.accessibility = visual_land_value_inputs[i].passenger_accessibility; input.freight_accessibility = visual_land_value_inputs[i].freight_accessibility; input.utility_service = {power_ratio, utility.water_service_reliability, utility.sewage_service_reliability, 1.0, 1.0}; input.utility_capacity = std::min({power_ratio, utility.water_service_reliability, utility.sewage_service_reliability}); input.civic_quality = visual_outcomes.chunks()[i].health * 0.30 + visual_outcomes.chunks()[i].human_capital * 0.30 + visual_outcomes.chunks()[i].public_safety * 0.40; input.tax_burden = i < visual_finance.tax_bases().size() ? visual_finance.tax_bases()[i].residential_burden : 0.0; input.office_tax_burden = i < visual_finance.tax_bases().size() ? visual_finance.tax_bases()[i].office_burden : 0.0;
                        }
                        const auto parcel_hash_before = parcel_buildings.metrics().state_hash;
                        (void)parcel_buildings.tick(utility_tick + 8U, parcel_development_inputs);
                        parcel_visual_update_required =
                            parcel_hash_before != parcel_buildings.metrics().state_hash;
                    });
                    measure_simulation_phase(frame_simulation_diagnostics.visual_projection_ms, [&] {
                        if (parcel_visual_update_required && !building_visual_capture) {
                            parcel_visual_pages = graphics::project_parcel_buildings(parcel_buildings,
                                building_projection.assets(), utility_tick, nullptr, &terrain_heightfield);
                            (void)rebuild_authored_buildings();
                            append_visual_scene_building();
                            building_upload_required = true;
                        }
                    });
                    measure_simulation_phase(frame_simulation_diagnostics.outcomes_finance_ms, [&] {
                        visual_outcomes.set_external_health_stress(utility_loop.health_stress());
                        (void)visual_outcomes.update(utility_tick);
                        (void)visual_finance.tick(utility_tick, utility_world, visual_economy,
                            visual_housing, visual_land_use, visual_civic, road_source);
                    });
                    measure_simulation_phase(frame_simulation_diagnostics.session_ms, [&] {
                        const auto economy_totals = visual_economy.totals();
                        double utility_coverage = 1.0;
                        if (!utility_loop.services().empty()) {
                            utility_coverage = 0.0;
                            for (const auto& service : utility_loop.services())
                                utility_coverage += std::min(service.water_service_reliability, service.sewage_service_reliability);
                            utility_coverage /= static_cast<double>(utility_loop.services().size());
                        }
                        game::ProgressMetrics session_metrics{};
                        session_metrics.population = utility_world.total_population();
                        session_metrics.developed_floor_area = parcel_buildings.metrics().total_floor_area;
                        session_metrics.municipal_revenue = visual_finance.revenue().total;
                        session_metrics.employment = economy_totals.employed;
                        session_metrics.service_coverage = utility_coverage;
                        session_metrics.utility_coverage = utility_coverage;
                        session_metrics.rail_ridership = static_cast<double>(rail_network.metrics().passenger_trips);
                        session_metrics.congestion = cached_max_road_vc;
                        session_metrics.cash = visual_finance.cash_balance();
                        session_metrics.debt = visual_finance.outstanding_debt();
                        session_metrics.fiscal_stress = visual_finance.fiscal_stress_index();
                        session_metrics.unemployment = economy_totals.unemployment_rate;
                        session_metrics.freight_access = 1.0;
                        session_metrics.infrastructure_scale = static_cast<double>(road_source.segments().size() +
                            rail_network.edges().size() + water_network.pipes().size() + sewage_network.pipes().size());
                        if (game_active) game_session.tick(utility_tick, session_metrics);
                        // Deterministic captures are read-only diagnostics. They
                        // must never replace the player's real autosave slot.
                        if (game_active && perf_capture_path.empty() &&
                            save_manager.autosave_due(std::chrono::steady_clock::now())) {
                            std::string autosave_error;
                            if (!save_manager.save_autosave(capture_city_state(), {}, &autosave_error))
                                core::log_format(core::LogLevel::Warning, "Autosave failed: {}", autosave_error);
                        }
                        if (game_active && game_session.demo_state() == game::DemoState::Ending) {
                            player_ui.screen = ui::UiScreen::DemoEnding;
                            player_ui.speed = ui::SimulationSpeed::Paused;
                        }
                        for (const auto& event : game_session.active_events()) {
                            if (event.id > last_game_event_sequence) {
                                if (!render_benchmark) notification_feed.push(std::string("Event: ") +
                                    std::string(game::GameSession::event_name(event.type)),
                                    ui::NotificationSeverity::Info, utility_tick);
                                audio_system.emit(audio::make_audio_event(
                                    audio::AudioEventType::NotificationInfo, utility_tick));
                                last_game_event_sequence = event.id;
                            }
                        }
                        if (game_session.paused_for_critical()) player_ui.speed = ui::SimulationSpeed::Paused;
                    });
                }
                frame_simulation_diagnostics.parcel_projection_ms =
                    frame_simulation_diagnostics.parcel_updates_ms +
                    frame_simulation_diagnostics.visual_projection_ms;
                if (simulation_thread_cpu_started) {
                    const auto finished = current_thread_cpu_time();
                    if (finished && *finished >= *simulation_thread_cpu_started) {
                        frame_simulation_diagnostics.thread_cpu_sampled = true;
                        frame_simulation_diagnostics.thread_cpu_ms =
                            static_cast<double>(*finished - *simulation_thread_cpu_started) * 0.0001;
                    }
                }
                frame_simulation_steps = simulation_steps;
                last_simulation_ms = simulation_steps == 0U ? 0.0 :
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - simulation_started).count();
                frame_rail_slice_revision = rail_vertical_slice.revision();
                frame_rail_static_slice_revision =
                    rail_vertical_slice.static_visual_revision();
                frame_rail_train_visual_revision =
                    rail_vertical_slice.train_visual_revision();
                if (render_benchmark && rail_vertical_slice.train_visible()) {
                    const auto poses = rail_vertical_slice.train_poses();
                    frame_rail_train_active = std::any_of(poses.begin(), poses.end(),
                        [](const rail::RailVehiclePose& pose) { return pose.valid && !pose.dwelling; });
                }
                if (train_cab_view) {
                    const double interpolation = player_ui.speed == ui::SimulationSpeed::Paused ?
                        1.0 : std::clamp(simulation_accumulator / simulation_tick_period, 0.0, 1.0);
                    const auto view = train_cab_previous_pose && train_cab_current_pose ?
                        graphics::build_rail_cab_view(*train_cab_previous_pose,
                            *train_cab_current_pose, interpolation, train_visual_length()) :
                        std::optional<graphics::RailCabView>{};
                    if (view) {
                        camera = view->camera;
                        train_cab_speed_kmh = view->speed_kmh;
                    } else {
                        camera = train_cab_return_camera;
                        train_cab_view = false;
                        train_cab_previous_pose.reset();
                        train_cab_current_pose.reset();
                        train_cab_speed_kmh = 0.0;
                        notification_feed.push("前面展望を終了しました · 実車を追跡できません",
                            ui::NotificationSeverity::Warning, utility_tick);
                    }
                }
            }
            {
                METROPLEX_ZONE_SCOPED("rendering");
                renderer.set_camera(camera);
                const auto rail_zoom_band = graphics::metro_zoom_band(camera.world_height,
                    static_cast<double>(window.width()) / std::max(1U, window.height()));
                // Detailed rail is one upload/draw today, so build only the
                // stable near-field rectangle rather than feeding regional
                // topology to the rasterizer and relying on viewport clipping.
                // Perspective footprints are asymmetric: a camera-centred
                // square can end inside the far half of the screen and make a
                // railway appear to terminate at a coincident crossing. Cover
                // the actual ground footprint plus a quantized guard band.
                const double rail_render_extent = rail_zoom_band == graphics::MetroZoomBand::Close ? 256.0 :
                    rail_zoom_band == graphics::MetroZoomBand::Block ? 2048.0 : 8192.0;
                const double rail_render_snap = rail_render_extent / 8.0;
                const transport::RoadWorldPosition rail_render_center{
                    std::round(camera.center_x / rail_render_snap) * rail_render_snap,
                    std::round(camera.center_y / rail_render_snap) * rail_render_snap};
                const double rail_render_half = rail_render_extent * 0.5;
                auto rail_render_bounds = graphics::RoadRenderBounds{
                    rail_render_center.x - rail_render_half, rail_render_center.y - rail_render_half,
                    rail_render_center.x + rail_render_half, rail_render_center.y + rail_render_half};
                const auto camera_ground_footprint = graphics::metro_camera_ground_footprint(
                    camera, window.width(), window.height(), camera.target_height);
                const auto camera_visible_width = graphics::visible_world_width(
                    camera.world_height,
                    static_cast<double>(window.width()) / std::max(1U, window.height()));
                const double rail_guard_margin = std::max(48.0, camera_visible_width * 0.12);
                if (camera_ground_footprint.valid) {
                    const auto required = graphics::metro_expand_bounds(
                        camera_ground_footprint.bounds, rail_guard_margin);
                    rail_render_bounds = {
                        std::floor(required.minimum_x / rail_render_snap) * rail_render_snap,
                        std::floor(required.minimum_y / rail_render_snap) * rail_render_snap,
                        std::ceil(required.maximum_x / rail_render_snap) * rail_render_snap,
                        std::ceil(required.maximum_y / rail_render_snap) * rail_render_snap};
                }
                // Road users are presentation representatives of citywide
                // aggregate flow. Build them for the actual perspective
                // footprint plus a quantized guard band, rather than a fixed
                // camera-centred square that can end inside the viewport.
                const auto& activity_footprint = camera_ground_footprint;
                const auto activity_visible_width = camera_visible_width;
                const auto activity_guard_margin = std::max(120.0, activity_visible_width * 0.22);
                const auto activity_snap = std::max(32.0, activity_guard_margin * 0.5);
                auto road_activity_bounds = rail_render_bounds;
                if (activity_footprint.valid) {
                    road_activity_bounds.minimum_x = std::floor(
                        (activity_footprint.bounds.minimum_x - activity_guard_margin) /
                            activity_snap) * activity_snap;
                    road_activity_bounds.minimum_y = std::floor(
                        (activity_footprint.bounds.minimum_y - activity_guard_margin) /
                            activity_snap) * activity_snap;
                    road_activity_bounds.maximum_x = std::ceil(
                        (activity_footprint.bounds.maximum_x + activity_guard_margin) /
                            activity_snap) * activity_snap;
                    road_activity_bounds.maximum_y = std::ceil(
                        (activity_footprint.bounds.maximum_y + activity_guard_margin) /
                            activity_snap) * activity_snap;
                }
                auto road_activity_visibility = graphics::road_activity_visibility_for_camera(
                    camera.world_height);
                // Avoid dynamic-buffer churn from sub-pixel zoom changes while
                // retaining a smooth sixteen-step cross-fade.
                road_activity_visibility.individual = std::round(
                    road_activity_visibility.individual * 16.0) / 16.0;
                road_activity_visibility.flow = std::round(
                    road_activity_visibility.flow * 16.0) / 16.0;
                const bool road_activity_bounds_changed =
                    road_activity_bounds.minimum_x != cached_road_activity_bounds.minimum_x ||
                    road_activity_bounds.minimum_y != cached_road_activity_bounds.minimum_y ||
                    road_activity_bounds.maximum_x != cached_road_activity_bounds.maximum_x ||
                    road_activity_bounds.maximum_y != cached_road_activity_bounds.maximum_y;
                const bool road_activity_lod_changed =
                    road_activity_visibility.individual != cached_road_activity_visibility.individual ||
                    road_activity_visibility.flow != cached_road_activity_visibility.flow;
                const bool rail_bounds_changed = rail_render_bounds.minimum_x != cached_rail_render_bounds.minimum_x ||
                    rail_render_bounds.minimum_y != cached_rail_render_bounds.minimum_y ||
                    rail_render_bounds.maximum_x != cached_rail_render_bounds.maximum_x ||
                    rail_render_bounds.maximum_y != cached_rail_render_bounds.maximum_y;
                const bool rail_network_changed = cached_rail_render_hash != rail_network.state_hash();
                const bool rail_static_slice_revision_changed =
                    cached_rail_static_slice_revision !=
                        rail_vertical_slice.static_visual_revision();
                const bool rail_train_visual_revision_changed =
                    cached_rail_train_visual_revision !=
                        rail_vertical_slice.train_visual_revision();
                const bool rail_service_train_visuals_active = std::any_of(
                    rail_network.services().begin(), rail_network.services().end(),
                    [](const rail::RailService& service) {
                        return service.state == rail::RailOperatingState::Active &&
                            service.assigned_trainsets > 0U && !service.route_edges.empty();
                    });
                const bool rail_service_visual_tick_changed =
                    rail_service_train_visuals_active &&
                    cached_rail_service_visual_tick != utility_tick;
                const bool road_activity_visual_tick_changed =
                    cached_road_activity_visual_tick != utility_tick;
                // Changes to service state, route, material, or bounds must
                // redraw the small overlay once even when simulation is paused.
                const bool rail_dynamic_train_visual_changed =
                    rail_train_visual_revision_changed || rail_service_visual_tick_changed ||
                    road_activity_visual_tick_changed || rail_network_changed || rail_bounds_changed ||
                    road_activity_bounds_changed || road_activity_lod_changed;
                const bool draw_local_rail = graphics::metro_draw_local_roads(rail_zoom_band);
                if (draw_local_rail &&
                    (rail_network_changed || rail_bounds_changed ||
                        rail_static_slice_revision_changed)) {
                    frame_rail_mesh_rebuilt = true;
                    frame_rail_mesh_rebuild_network_changed = rail_network_changed;
                    frame_rail_mesh_rebuild_bounds_changed = rail_bounds_changed;
                    frame_rail_mesh_rebuild_slice_revision_changed = rail_static_slice_revision_changed;
                    const auto rail_mesh_build_started = std::chrono::steady_clock::now();
                    auto rail_mesh = graphics::build_rail_mesh(
                        rail_network, static_cast<double>(utility_tick) * 0.05,
                        &terrain_heightfield, &rail_render_bounds);
                    frame_rail_mesh_build_ms = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - rail_mesh_build_started).count();
                    app::RailVerticalSliceMeshMetrics slice_metrics;
                    const auto rail_mesh_append_started = std::chrono::steady_clock::now();
                    if (!rail_vertical_slice.append_static_visuals(rail_mesh, rail_network,
                        camera.center_x, camera.center_y,
                        terrain_heightfield.sample_render_height(camera.center_x, camera.center_y),
                        &slice_metrics, &rail_render_bounds, &published_asset_catalog,
                        runtime_paths.asset_root) &&
                        rail_static_slice_revision_changed) {
                        core::log(core::LogLevel::Warning,
                            "Static rail preset mesh rejected; preserving the base rail mesh");
                    }
                    frame_rail_mesh_append_ms = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - rail_mesh_append_started).count();
                    frame_rail_mesh_vertices = rail_mesh.vertices.size();
                    frame_rail_mesh_indices = rail_mesh.indices.size();
                    frame_rail_mesh_upload_bytes = rail_mesh.vertices.size() * sizeof(graphics::RoadRenderVertex) +
                        rail_mesh.indices.size() * sizeof(std::uint32_t) + rail_mesh.structural_values.size();
                    const auto rail_mesh_set_started = std::chrono::steady_clock::now();
                    renderer.set_rail_mesh(rail_mesh);
                    frame_rail_mesh_set_ms = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - rail_mesh_set_started).count();
                    cached_rail_render_hash = rail_network.state_hash();
                    cached_rail_render_bounds = rail_render_bounds;
                    cached_rail_static_slice_revision =
                        rail_vertical_slice.static_visual_revision();
                }
                // A train pose advances at the deterministic simulation rate.
                // Keep that tiny visual payload separate from the topology and
                // station mesh so it cannot rebuild/upload the local rail
                // rectangle on every vehicle tick.
                if (draw_local_rail && rail_dynamic_train_visual_changed) {
                    frame_rail_train_mesh_rebuilt = true;
                    const auto rail_train_mesh_build_started = std::chrono::steady_clock::now();
                    auto train_mesh = graphics::build_rail_service_train_visuals(
                        rail_network, static_cast<double>(utility_tick) * 0.05,
                        &terrain_heightfield, &rail_render_bounds, managed_rail_service);
                    app::RailVerticalSliceMeshMetrics train_metrics;
                    graphics::RoadRenderMesh asset_train_mesh;
                    const auto hidden_service = train_cab_view && train_cab_current_pose ?
                        train_cab_current_pose->service_id : 0U;
                    const auto hidden_trainset = train_cab_view && train_cab_current_pose ?
                        train_cab_current_pose->trainset_index : ~0U;
                    if (!rail_vertical_slice.build_train_visuals(asset_train_mesh, &train_metrics,
                            hidden_service, hidden_trainset)) {
                        core::log(core::LogLevel::Warning,
                            "Dynamic rail train mesh rejected; clearing the train overlay");
                        asset_train_mesh = {};
                    }
                    if (!append_rail_preview_mesh(train_mesh, asset_train_mesh)) {
                        core::log(core::LogLevel::Warning,
                            "Dynamic rail train mesh exceeded the overlay vertex limit");
                        train_mesh = {};
                    }
                    const auto road_statistics = routing.all_segment_statistics();
                    graphics::RoadActivityConfig road_activity_config;
                    road_activity_config.individual_visibility =
                        road_activity_visibility.individual;
                    road_activity_config.flow_visibility = road_activity_visibility.flow;
                    // A prebuilt playable city is already inhabited before its
                    // first traffic-assignment cadence completes. Keep a sparse
                    // presentation baseline during that warm-up instead of
                    // showing fifty thousand residents in a completely frozen
                    // road network. Aggregate routing remains authoritative and
                    // replaces the one-per-origin baseline as soon as flow is
                    // available.
                    if (playable_city_blueprint)
                        road_activity_config.minimum_visible_flow = 0.0;
                    const bool metropolitan_activity_hero = playable_city_capture &&
                        playable_city_blueprint &&
                        playable_city_blueprint->config.target_population >= 750'000U &&
                        playable_city_capture_view == L"hero";
                    const bool megacity_activity_hero = metropolitan_activity_hero &&
                        playable_city_blueprint->config.target_population >= 5'000'000U;
                    if (megacity_activity_hero) {
                        road_activity_config.maximum_vehicles = 1'200U;
                        road_activity_config.maximum_pedestrians = 720U;
                        road_activity_config.maximum_origin_segments = 3'600U;
                        road_activity_config.minimum_vehicles_per_origin = 2U;
                        road_activity_config.minimum_pedestrians_per_origin = 1U;
                    } else if (metropolitan_activity_hero) {
                        road_activity_config.maximum_vehicles = 720U;
                        road_activity_config.maximum_pedestrians = 420U;
                        road_activity_config.maximum_origin_segments = 1'800U;
                        road_activity_config.minimum_vehicles_per_origin = 2U;
                        road_activity_config.minimum_pedestrians_per_origin = 1U;
                    } else if (playable_city_capture && playable_city_blueprint &&
                        playable_city_blueprint->config.target_population >= 150'000U &&
                        playable_city_capture_view == L"hero") {
                        road_activity_config.maximum_vehicles = 520U;
                        road_activity_config.maximum_pedestrians = 320U;
                        road_activity_config.maximum_origin_segments = 1'300U;
                        road_activity_config.minimum_vehicles_per_origin = 1U;
                        road_activity_config.minimum_pedestrians_per_origin = 1U;
                    }
                    road_activity_config.boundary_fade_distance = activity_guard_margin * 0.72;
                    road_activity_config.origin_query_margin = std::max(
                        512.0, activity_visible_width * 0.30);
                    auto road_activity_mesh = graphics::build_representative_road_activity(
                        road_source, road_statistics,
                        static_cast<double>(utility_tick) * 0.05,
                        &terrain_heightfield, &road_activity_bounds, road_activity_config);
                    if (!append_rail_preview_mesh(train_mesh, road_activity_mesh)) {
                        core::log(core::LogLevel::Warning,
                            "Representative road activity exceeded the dynamic overlay limit");
                    }
                    frame_rail_train_mesh_build_ms = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() -
                            rail_train_mesh_build_started).count();
                    frame_rail_train_mesh_vertices = train_mesh.vertices.size();
                    frame_rail_train_mesh_indices = train_mesh.indices.size();
                    frame_rail_train_mesh_upload_bytes =
                        train_mesh.vertices.size() * sizeof(graphics::RoadRenderVertex) +
                        train_mesh.indices.size() * sizeof(std::uint32_t) +
                        train_mesh.structural_values.size();
                    const auto rail_train_mesh_set_started = std::chrono::steady_clock::now();
                    renderer.set_rail_train_mesh(train_mesh);
                    frame_rail_train_mesh_set_ms = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() -
                            rail_train_mesh_set_started).count();
                    cached_rail_train_visual_revision =
                        rail_vertical_slice.train_visual_revision();
                    cached_rail_service_visual_tick = utility_tick;
                    cached_road_activity_visual_tick = utility_tick;
                    cached_road_activity_bounds = road_activity_bounds;
                    cached_road_activity_visibility = road_activity_visibility;
                }
                if (last_advisor_tick != utility_tick) {
                    cached_max_road_vc = 0.0;
                    for (const auto& value : routing.all_segment_statistics()) cached_max_road_vc = std::max(cached_max_road_vc, value.combined_vc);
                    const auto ratio = [](double supplied, double demand) { return demand <= 0.0 ? 1.0 : std::clamp(supplied / demand, 0.0, 1.0); };
                    const auto economy_totals = visual_economy.totals();
                    double housing_capacity = 0.0;
                    double housing_occupancy = 0.0;
                    for (const auto& housing : visual_housing.chunks()) {
                        housing_capacity += static_cast<double>(housing.residential_capacity);
                        housing_occupancy += static_cast<double>(housing.occupied_units);
                    }
                    const double vacancy = housing_capacity <= 0.0 ? 0.0 :
                        std::clamp(1.0 - housing_occupancy / housing_capacity, 0.0, 1.0);
                    const double demand_total = std::accumulate(economy_totals.demand.begin(), economy_totals.demand.end(), 0.0);
                    const double unmet_total = std::accumulate(economy_totals.unmet_demand.begin(), economy_totals.unmet_demand.end(), 0.0);
                    ui::AdvisorInputs advisor_inputs{};
                    advisor_inputs.population = utility_world.total_population();
                    advisor_inputs.utility_service = {
                        ratio(power_network.metrics().delivered, power_network.metrics().total_demand),
                        ratio(water_network.metrics().delivered, water_network.metrics().total_demand),
                        ratio(sewage_network.metrics().treated, sewage_network.metrics().generated), 1.0, 1.0};
                    advisor_inputs.utility_reliability = {
                        advisor_inputs.utility_service[0], water_network.metrics().service_reliability,
                        sewage_network.metrics().service_reliability, 1.0, 1.0};
                    advisor_inputs.utility_disconnected_areas = static_cast<std::size_t>(
                        std::count_if(power_network.metrics().demand_services.begin(), power_network.metrics().demand_services.end(),
                            [](const auto& service) { return service.category != power::PowerServiceCategory::Powered; })) +
                        static_cast<std::size_t>(water_network.metrics().disconnected_demands) +
                        static_cast<std::size_t>(sewage_network.metrics().disconnected_generators);
                    advisor_inputs.maximum_road_volume_capacity = cached_max_road_vc;
                    advisor_inputs.accessibility = rail_network.metrics().accessibility <= 0.0 ? 1.0 : rail_network.metrics().accessibility;
                    advisor_inputs.overloaded_rail_services = rail_network.metrics().overloaded_services;
                    advisor_inputs.overloaded_rail_stations = rail_network.metrics().overloaded_stations;
                    advisor_inputs.rail_unmet_demand = rail_network.metrics().passenger_trips == 0U ? 0.0 :
                        static_cast<double>(rail_network.metrics().unserved_passengers) /
                        static_cast<double>(rail_network.metrics().passenger_trips + rail_network.metrics().unserved_passengers);
                    if (!rail_network.services().empty() &&
                        rail_network.metrics().mean_headway_minutes > 0.0) {
                        advisor_inputs.rail_frequency_adequacy = std::clamp(
                            10.0 / rail_network.metrics().mean_headway_minutes,
                            0.0, 1.0);
                    }
                    if (visual_transport.metrics().updated) {
                        double commute_weight = 0.0;
                        double weighted_commute_burden = 0.0;
                        for (const auto& transport_chunk : visual_transport.chunks()) {
                            const double weight = std::max(0.0,
                                transport_chunk.resident_workers);
                            commute_weight += weight;
                            weighted_commute_burden +=
                                transport_chunk.commute_burden * weight;
                        }
                        if (commute_weight > 0.0) {
                            advisor_inputs.commuting_burden = std::clamp(
                                weighted_commute_burden / commute_weight,
                                0.0, 1.0);
                        }
                    }
                    advisor_inputs.unemployment = economy_totals.unemployment_rate;
                    advisor_inputs.labor_shortage = economy_totals.jobs_available <= 0.0 ? 0.0 :
                        std::max(0.0, economy_totals.jobs_available - economy_totals.labor_force) / economy_totals.jobs_available;
                    const auto sector_strength = [&](economy::Sector sector) {
                        const auto index = static_cast<std::size_t>(sector);
                        return economy_totals.demand[index] <= 0.0 ? 1.0 : std::clamp(economy_totals.sales[index] / economy_totals.demand[index], 0.0, 1.0);
                    };
                    advisor_inputs.industrial_strength = sector_strength(economy::Sector::Manufacturing);
                    advisor_inputs.commercial_strength = sector_strength(economy::Sector::Services);
                    advisor_inputs.office_strength = economy_totals.office_activity;
                    advisor_inputs.office_demand = economy_totals.office_demand;
                    advisor_inputs.office_vacancy = economy_totals.office_jobs_available > 0.0 ?
                        economy_totals.office_vacancies / economy_totals.office_jobs_available : 0.0;
                    if (!visual_finance.tax_bases().empty()) {
                        for (const auto& base : visual_finance.tax_bases()) {
                            advisor_inputs.tax_burden[0] += base.residential_burden;
                            advisor_inputs.tax_burden[1] += base.commercial_burden;
                            advisor_inputs.tax_burden[2] += base.industrial_burden;
                            advisor_inputs.tax_burden[3] += base.office_burden;
                        }
                        for (auto& burden : advisor_inputs.tax_burden)
                            burden /= static_cast<double>(visual_finance.tax_bases().size());
                        advisor_inputs.office_tax_burden = advisor_inputs.tax_burden[3];
                    }
                    advisor_inputs.target_civic_funding = visual_finance.civic_funding();
                    advisor_inputs.effective_civic_funding = visual_finance.effective_civic_funding();
                    advisor_inputs.target_tax_rates = visual_finance.tax_rates();
                    advisor_inputs.effective_tax_rates = visual_finance.effective_tax_rates();
                    advisor_inputs.policy_transition_active = visual_finance.policy_transition_active();
                    const auto policy_period_ticks = std::max<std::uint64_t>(1U,
                        visual_finance.config().policy_period_ticks);
                    advisor_inputs.policy_ticks_until_next_step = policy_period_ticks -
                        utility_tick % policy_period_ticks;
                    advisor_inputs.health_outcome = visual_outcomes.summary().health_mean;
                    advisor_inputs.human_capital_outcome = visual_outcomes.summary().human_capital_mean;
                    advisor_inputs.public_safety_outcome = visual_outcomes.summary().public_safety_mean;
                    advisor_inputs.logistics_constraint = demand_total <= 0.0 ? 0.0 : unmet_total / demand_total;
                    advisor_inputs.vacancy = vacancy;
                    advisor_inputs.industrial_freight_constraint = advisor_inputs.logistics_constraint;
                    for (const auto& land_chunk : visual_land_use.chunks()) {
                        advisor_inputs.development_blocked[0] = std::max(advisor_inputs.development_blocked[0], land_chunk.blocked_development_pressure[0]);
                        advisor_inputs.development_blocked[1] = std::max(advisor_inputs.development_blocked[1], land_chunk.blocked_development_pressure[1]);
                        advisor_inputs.development_blocked[2] = std::max(advisor_inputs.development_blocked[2], land_chunk.blocked_development_pressure[2]);
                        advisor_inputs.development_blocked[3] = std::max(advisor_inputs.development_blocked[3], land_chunk.blocked_development_pressure[static_cast<std::size_t>(land_use::LandUseComponent::Office)]);
                    }
                    advisor_inputs.operating_balance = visual_finance.metrics().operating_balance;
                    advisor_inputs.cash = visual_finance.cash_balance();
                    advisor_inputs.reserve_ratio = visual_finance.metrics().reserve_ratio;
                    advisor_inputs.debt_ratio = visual_finance.metrics().debt_to_revenue_ratio;
                    advisor_inputs.debt_service_stress = visual_finance.metrics().debt_service_to_revenue_ratio;
                    advisor_inputs.fiscal_stress = visual_finance.fiscal_stress_index();
                    for (std::size_t index = 0U; index < advisor_inputs.civic_coverage.size(); ++index) {
                        advisor_inputs.civic_coverage[index] = visual_civic.services()[index].mean_coverage_ratio;
                        advisor_inputs.civic_capacity[index] = visual_civic.services()[index].mean_service_ratio;
                    }
                    const auto advisor_snapshot = advisor_system.evaluate(utility_tick, advisor_inputs);
                    const auto alerts = ui::notification_signals(advisor_snapshot.messages);
                    if (!render_benchmark) (void)advisor_notifications.evaluate(utility_tick, alerts);
                    std::vector<audio::AudioNotification> audio_notifications;
                    audio_notifications.reserve(alerts.size());
                    for (const auto& alert : alerts) audio_notifications.push_back({alert.key,
                        alert.severity == ui::NotificationSeverity::Critical ? audio::AudioNotificationSeverity::Critical :
                        alert.severity == ui::NotificationSeverity::Warning ? audio::AudioNotificationSeverity::Warning : audio::AudioNotificationSeverity::Info});
                    audio_bridge.update_notifications(audio_notifications, utility_tick);

                    std::vector<ui::NewsEventState> news_events;
                    news_events.reserve(game_session.active_events().size());
                    for (const auto& event : game_session.active_events()) news_events.push_back({event.id, std::string{game::GameSession::event_name(event.type)}});
                    std::uint64_t milestone_mask = 0U;
                    for (const auto& milestone : game_session.milestones()) if (milestone.completed)
                        milestone_mask |= std::uint64_t{1} << static_cast<std::uint8_t>(milestone.id);
                    audio_bridge.update_milestones(milestone_mask, utility_tick);
                    audio_bridge.update_rail_service_count(rail_network.services().size(), utility_tick);
                    const double minimum_utility_service = *std::min_element(advisor_inputs.utility_service.begin(), advisor_inputs.utility_service.end());
                    ui::NewsInputs news_inputs{};
                    news_inputs.population = utility_world.total_population();
                    news_inputs.employment = economy_totals.employed;
                    news_inputs.industrial_activity = advisor_inputs.industrial_strength;
                    news_inputs.commercial_activity = advisor_inputs.commercial_strength;
                    news_inputs.maximum_road_volume_capacity = cached_max_road_vc;
                    news_inputs.rail_service_count = rail_network.services().size();
                    news_inputs.rail_ridership = static_cast<double>(
                        rail_network.metrics().passenger_trips);
                    news_inputs.rail_unmet_demand = advisor_inputs.rail_unmet_demand;
                    news_inputs.minimum_utility_service = minimum_utility_service;
                    news_inputs.fiscal_stress = visual_finance.fiscal_stress_index();
                    news_inputs.development_activity = current_parcel_development_pressure();
                    news_inputs.vacancy = vacancy;
                    news_inputs.labor_shortage = advisor_inputs.labor_shortage;
                    news_inputs.commuting_burden = advisor_inputs.commuting_burden;
                    news_inputs.healthcare_capacity = advisor_inputs.civic_capacity[2];
                    news_inputs.education_capacity = advisor_inputs.civic_capacity[3];
                    news_inputs.achieved_milestone_mask = milestone_mask;
                    news_inputs.active_events = news_events;
                    if (!render_benchmark)
                        (void)city_news.evaluate(utility_tick, news_inputs);
                    current_development_rejections = {};
                    current_development_rejections_by_use = {};
                    current_development_pressure_by_use = {};
                    std::array<std::uint64_t, 4> pressure_samples{};
                    for (const auto& parcel : parcel_buildings.parcels()) {
                        if (parcel.building.id != 0U ||
                            parcel.development_state == building::ParcelDevelopmentState::Demolished ||
                            parcel.chunk_index >= parcel_development_inputs.size()) continue;
                        const auto evaluation = parcel_buildings.evaluate_development(
                            {parcel.id, parcel.generation}, parcel_development_inputs[parcel.chunk_index]);
                        const auto reason = static_cast<std::size_t>(evaluation.rejection);
                        if (reason < current_development_rejections.size())
                            ++current_development_rejections[reason];
                        const auto record_for_use = [&](std::size_t index) {
                            current_development_pressure_by_use[index] += evaluation.pressure;
                            ++pressure_samples[index];
                            if (reason < current_development_rejections_by_use[index].size())
                                ++current_development_rejections_by_use[index][reason];
                        };
                        switch (evaluation.use) {
                        case building::BuildingUse::Residential: record_for_use(0U); break;
                        case building::BuildingUse::Commercial: record_for_use(1U); break;
                        case building::BuildingUse::Industrial: record_for_use(2U); break;
                        case building::BuildingUse::Office: record_for_use(3U); break;
                        case building::BuildingUse::Mixed:
                            record_for_use(0U);
                            record_for_use(1U);
                            break;
                        default: break;
                        }
                    }
                    for (std::size_t index = 0; index < current_development_pressure_by_use.size(); ++index) {
                        if (pressure_samples[index] > 0U)
                            current_development_pressure_by_use[index] /= static_cast<double>(pressure_samples[index]);
                    }
                    std::array<double, ui::HistoryMetricCount> history{};
                    history[static_cast<std::size_t>(ui::HistoryMetric::Population)] = static_cast<double>(utility_world.total_population());
                    std::uint64_t child_population = 0U;
                    std::uint64_t working_age_population = 0U;
                    std::uint64_t senior_population = 0U;
                    for (const auto& chunk : utility_world.chunks()) {
                        child_population += chunk.aggregate().child_population;
                        working_age_population += chunk.aggregate().working_age_population;
                        senior_population += chunk.aggregate().senior_population;
                    }
                    history[static_cast<std::size_t>(ui::HistoryMetric::ChildPopulation)] =
                        static_cast<double>(child_population);
                    history[static_cast<std::size_t>(ui::HistoryMetric::WorkingAgePopulation)] =
                        static_cast<double>(working_age_population);
                    history[static_cast<std::size_t>(ui::HistoryMetric::SeniorPopulation)] =
                        static_cast<double>(senior_population);
                    history[static_cast<std::size_t>(ui::HistoryMetric::Employment)] = economy_totals.employed;
                    history[static_cast<std::size_t>(ui::HistoryMetric::Unemployment)] = economy_totals.unemployment_rate;
                    history[static_cast<std::size_t>(ui::HistoryMetric::LaborForce)] = economy_totals.labor_force;
                    history[static_cast<std::size_t>(ui::HistoryMetric::UnemployedCount)] = economy_totals.unemployed;
                    history[static_cast<std::size_t>(ui::HistoryMetric::Cash)] = visual_finance.cash_balance();
                    history[static_cast<std::size_t>(ui::HistoryMetric::Revenue)] = visual_finance.revenue().total;
                    history[static_cast<std::size_t>(ui::HistoryMetric::Expenses)] = visual_finance.expenditure().total;
                    history[static_cast<std::size_t>(ui::HistoryMetric::ResidentialDemand)] =
                        current_development_pressure_by_use[0];
                    history[static_cast<std::size_t>(ui::HistoryMetric::CommercialDemand)] =
                        current_development_pressure_by_use[1];
                    history[static_cast<std::size_t>(ui::HistoryMetric::IndustrialDemand)] =
                        current_development_pressure_by_use[2];
                    history[static_cast<std::size_t>(ui::HistoryMetric::Imports)] = economy_totals.external_imports;
                    history[static_cast<std::size_t>(ui::HistoryMetric::Exports)] = economy_totals.external_exports;
                    history[static_cast<std::size_t>(ui::HistoryMetric::Congestion)] = cached_max_road_vc;
                    history[static_cast<std::size_t>(ui::HistoryMetric::RailRidership)] = static_cast<double>(rail_network.metrics().passenger_trips);
                    history[static_cast<std::size_t>(ui::HistoryMetric::OfficeDemand)] =
                        current_development_pressure_by_use[3];
                    history[static_cast<std::size_t>(ui::HistoryMetric::ResidentialCapacity)] = housing_capacity;
                    history[static_cast<std::size_t>(ui::HistoryMetric::ResidentialOccupancy)] = housing_occupancy;
                    history[static_cast<std::size_t>(ui::HistoryMetric::ResidentialVacancyRate)] = vacancy;
                    std::array<double, 4> zoning_totals{};
                    std::array<double, 4> zoning_planned{};
                    std::array<double, 4> zoning_properties{};
                    const auto building_use_index = [](building::BuildingUse use) -> std::optional<std::size_t> {
                        switch (use) {
                        case building::BuildingUse::Residential: return 0U;
                        case building::BuildingUse::Commercial: return 1U;
                        case building::BuildingUse::Industrial: return 2U;
                        case building::BuildingUse::Office: return 3U;
                        default: return std::nullopt;
                        }
                    };
                    for (const auto& parcel : parcel_buildings.parcels()) {
                        if (parcel.development_state == building::ParcelDevelopmentState::Demolished) continue;
                        // Keep all three zoning series in parcel units. Counting
                        // designation records made one large fill equal to one
                        // cell and allowed brush fragmentation to change totals.
                        const auto* parcel_building = parcel.building.id == 0U ? nullptr : parcel_buildings.find(parcel.building);
                        const auto count_for_use = [&](std::size_t index) {
                            zoning_totals[index] += 1.0;
                            if (parcel_building == nullptr ||
                                parcel_building->lifecycle == building::BuildingLifecycleState::Vacant ||
                                parcel_building->lifecycle == building::BuildingLifecycleState::Planned ||
                                parcel_building->lifecycle == building::BuildingLifecycleState::UnderConstruction) {
                                zoning_planned[index] += 1.0;
                            } else if (parcel_building->lifecycle != building::BuildingLifecycleState::Demolished) {
                                zoning_properties[index] += 1.0;
                            }
                        };
                        if (parcel.land_use == building::BuildingUse::Mixed) {
                            count_for_use(0U);
                            count_for_use(1U);
                        } else if (const auto index = building_use_index(parcel.land_use)) {
                            count_for_use(*index);
                        }
                    }
                    constexpr std::array zoning_total_metrics{
                        ui::HistoryMetric::ResidentialZoningTotal, ui::HistoryMetric::CommercialZoningTotal,
                        ui::HistoryMetric::IndustrialZoningTotal, ui::HistoryMetric::OfficeZoningTotal};
                    constexpr std::array zoning_planned_metrics{
                        ui::HistoryMetric::ResidentialZoningPlanned, ui::HistoryMetric::CommercialZoningPlanned,
                        ui::HistoryMetric::IndustrialZoningPlanned, ui::HistoryMetric::OfficeZoningPlanned};
                    constexpr std::array zoning_property_metrics{
                        ui::HistoryMetric::ResidentialZoningProperties, ui::HistoryMetric::CommercialZoningProperties,
                        ui::HistoryMetric::IndustrialZoningProperties, ui::HistoryMetric::OfficeZoningProperties};
                    for (std::size_t index = 0; index < zoning_totals.size(); ++index) {
                        history[static_cast<std::size_t>(zoning_total_metrics[index])] = zoning_totals[index];
                        history[static_cast<std::size_t>(zoning_planned_metrics[index])] = zoning_planned[index];
                        history[static_cast<std::size_t>(zoning_property_metrics[index])] = zoning_properties[index];
                    }
                    std::array<double, 4> jobs_available{};
                    const auto completed_jobs = parcel_buildings.completed_job_capacity_by_chunk();
                    for (const auto& capacity : completed_jobs) {
                        jobs_available[1] += capacity.commercial;
                        jobs_available[2] += capacity.industrial;
                        jobs_available[3] += capacity.office;
                    }
                    std::array<double, 4> jobs_filled{};
                    for (const auto& economy_chunk : visual_economy.chunks()) {
                        const auto services = economy_chunk.sectors[static_cast<std::size_t>(economy::Sector::Services)].employment;
                        jobs_filled[3] += economy_chunk.office_jobs_filled;
                        jobs_filled[1] += std::max(0.0, services - economy_chunk.office_jobs_filled);
                        jobs_filled[2] += economy_chunk.sectors[static_cast<std::size_t>(economy::Sector::Food)].employment +
                            economy_chunk.sectors[static_cast<std::size_t>(economy::Sector::Manufacturing)].employment;
                    }
                    constexpr std::array job_metrics{
                        ui::HistoryMetric::ResidentialJobs, ui::HistoryMetric::CommercialJobs,
                        ui::HistoryMetric::IndustrialJobs, ui::HistoryMetric::OfficeJobs};
                    constexpr std::array employment_metrics{
                        ui::HistoryMetric::ResidentialEmployment, ui::HistoryMetric::CommercialEmployment,
                        ui::HistoryMetric::IndustrialEmployment, ui::HistoryMetric::OfficeEmployment};
                    for (std::size_t index = 0; index < jobs_available.size(); ++index) {
                        history[static_cast<std::size_t>(job_metrics[index])] = jobs_available[index];
                        history[static_cast<std::size_t>(employment_metrics[index])] = jobs_filled[index];
                    }
                    const auto total_jobs_available = std::accumulate(
                        jobs_available.begin(), jobs_available.end(), 0.0);
                    const auto total_jobs_filled = std::accumulate(
                        jobs_filled.begin(), jobs_filled.end(), 0.0);
                    history[static_cast<std::size_t>(ui::HistoryMetric::JobsAvailableTotal)] = total_jobs_available;
                    history[static_cast<std::size_t>(ui::HistoryMetric::JobVacancies)] =
                        std::max(0.0, total_jobs_available - total_jobs_filled);
                    current_development_vacancy_by_use[0] = vacancy;
                    for (std::size_t index = 1; index < current_development_vacancy_by_use.size(); ++index) {
                        current_development_vacancy_by_use[index] = jobs_available[index] > 0.0 ?
                            std::clamp(1.0 - jobs_filled[index] / jobs_available[index], 0.0, 1.0) : 0.0;
                    }
                    history[static_cast<std::size_t>(ui::HistoryMetric::CommercialVacancyRate)] =
                        current_development_vacancy_by_use[1];
                    history[static_cast<std::size_t>(ui::HistoryMetric::IndustrialVacancyRate)] =
                        current_development_vacancy_by_use[2];
                    history[static_cast<std::size_t>(ui::HistoryMetric::OfficeVacancyRate)] =
                        current_development_vacancy_by_use[3];
                    constexpr std::array rejection_history_metrics{
                        ui::HistoryMetric::DevelopmentPressureRejections,
                        ui::HistoryMetric::RoadAccessRejections,
                        ui::HistoryMetric::UtilityRejections,
                        ui::HistoryMetric::LandValueRejections,
                        ui::HistoryMetric::ZoningRejections,
                        ui::HistoryMetric::ParcelSizeRejections,
                        ui::HistoryMetric::FreightRejections};
                    for (std::size_t index = 0; index < rejection_history_metrics.size(); ++index) {
                        history[static_cast<std::size_t>(rejection_history_metrics[index])] =
                            static_cast<double>(current_development_rejections[index + 1U]);
                    }
                    history[static_cast<std::size_t>(ui::HistoryMetric::OfficeTaxRevenue)] = visual_finance.revenue().categories[static_cast<std::size_t>(finance::RevenueCategory::OfficeProperty)];
                    history[static_cast<std::size_t>(ui::HistoryMetric::EconomicOutput)] =
                        economy_totals.economic_output;
                    std::array<double, land_use::LandValueUseCount> land_value_sums{};
                    double general_land_value = 0.0;
                    for (const auto& state : visual_land_value.chunks()) {
                        for (std::size_t index = 0U; index < state.value.size(); ++index)
                            land_value_sums[index] += state.value[index];
                        general_land_value += state.general_value;
                    }
                    const double land_value_divisor = visual_land_value.chunks().empty() ?
                        1.0 : static_cast<double>(visual_land_value.chunks().size());
                    constexpr std::array land_value_history_metrics{
                        ui::HistoryMetric::ResidentialLandValue,
                        ui::HistoryMetric::CommercialLandValue,
                        ui::HistoryMetric::IndustrialLandValue,
                        ui::HistoryMetric::OfficeLandValue};
                    constexpr std::array land_value_uses{
                        land_use::LandValueUse::Residential,
                        land_use::LandValueUse::Commercial,
                        land_use::LandValueUse::Industrial,
                        land_use::LandValueUse::Office};
                    for (std::size_t index = 0U; index < land_value_history_metrics.size(); ++index) {
                        history[static_cast<std::size_t>(land_value_history_metrics[index])] =
                            land_value_sums[static_cast<std::size_t>(land_value_uses[index])] /
                            land_value_divisor;
                    }
                    history[static_cast<std::size_t>(ui::HistoryMetric::GeneralLandValue)] =
                        general_land_value / land_value_divisor;
                    const auto policy_tax_rates = visual_finance.tax_rates();
                    const auto policy_effective_tax_rates = visual_finance.effective_tax_rates();
                    const auto policy_civic_funding = visual_finance.civic_funding();
                    const auto policy_effective_civic_funding = visual_finance.effective_civic_funding();
                    constexpr std::array tax_target_history_metrics{
                        ui::HistoryMetric::TaxRateResidentialTarget,
                        ui::HistoryMetric::TaxRateCommercialTarget,
                        ui::HistoryMetric::TaxRateIndustrialTarget,
                        ui::HistoryMetric::TaxRateOfficeTarget};
                    constexpr std::array tax_effective_history_metrics{
                        ui::HistoryMetric::TaxRateResidentialEffective,
                        ui::HistoryMetric::TaxRateCommercialEffective,
                        ui::HistoryMetric::TaxRateIndustrialEffective,
                        ui::HistoryMetric::TaxRateOfficeEffective};
                    constexpr std::array funding_target_history_metrics{
                        ui::HistoryMetric::FundingFireTarget,
                        ui::HistoryMetric::FundingPoliceTarget,
                        ui::HistoryMetric::FundingHealthcareTarget,
                        ui::HistoryMetric::FundingEducationTarget};
                    constexpr std::array funding_effective_history_metrics{
                        ui::HistoryMetric::FundingFireEffective,
                        ui::HistoryMetric::FundingPoliceEffective,
                        ui::HistoryMetric::FundingHealthcareEffective,
                        ui::HistoryMetric::FundingEducationEffective};
                    for (std::size_t index = 0U; index < policy_tax_rates.size(); ++index) {
                        history[static_cast<std::size_t>(tax_target_history_metrics[index])] =
                            policy_tax_rates[index];
                        history[static_cast<std::size_t>(tax_effective_history_metrics[index])] =
                            policy_effective_tax_rates[index];
                        history[static_cast<std::size_t>(funding_target_history_metrics[index])] =
                            policy_civic_funding[index];
                        history[static_cast<std::size_t>(funding_effective_history_metrics[index])] =
                            policy_effective_civic_funding[index];
                    }
                    const auto& outcome_summary = visual_outcomes.summary();
                    history[static_cast<std::size_t>(ui::HistoryMetric::FireServiceOutcome)] =
                        outcome_summary.fire_service_mean;
                    history[static_cast<std::size_t>(ui::HistoryMetric::PoliceServiceOutcome)] =
                        outcome_summary.police_service_mean;
                    history[static_cast<std::size_t>(ui::HistoryMetric::HealthOutcome)] =
                        outcome_summary.health_mean;
                    history[static_cast<std::size_t>(ui::HistoryMetric::HumanCapitalOutcome)] =
                        outcome_summary.human_capital_mean;
                    history[static_cast<std::size_t>(ui::HistoryMetric::PublicSafetyOutcome)] =
                        outcome_summary.public_safety_mean;
                    const auto& construction_metrics = parcel_buildings.metrics();
                    history[static_cast<std::size_t>(ui::HistoryMetric::ConstructionStartsTotal)] =
                        static_cast<double>(construction_metrics.construction_starts);
                    history[static_cast<std::size_t>(ui::HistoryMetric::ConstructionCompletionsTotal)] =
                        static_cast<double>(construction_metrics.construction_completions);
                    history[static_cast<std::size_t>(ui::HistoryMetric::BuildingsUnderConstruction)] =
                        static_cast<double>(construction_metrics.buildings_under_construction);
                    (void)city_history.record_month(utility_tick,
                        game_session.calendar().year, game_session.calendar().month, history);
                    last_advisor_tick = utility_tick;
                }
                player_ui.tutorial_active = game_session.tutorial().active;
                const auto tutorial_now = std::chrono::steady_clock::now();
                if (observed_tutorial_step != game_session.tutorial().current) {
                    observed_tutorial_step = game_session.tutorial().current;
                    tutorial_step_started_at = tutorial_now;
                }
                auto tutorial_snapshot = ui::build_tutorial_snapshot(game_session.tutorial(),
                    std::chrono::duration<double>(tutorial_now - tutorial_step_started_at).count());
#if defined(METROPLEX_RENDER_BENCHMARK)
                player_ui.tutorial_active = false;
                tutorial_snapshot.visible = false;
#else
                if (render_benchmark || !ui_icon_capture_path.empty()) {
                    player_ui.tutorial_active = false;
                    tutorial_snapshot.visible = false;
                }
#endif
                const auto hud = ui::build_hud_snapshot(visual_finance, utility_world, player_ui,
                    notification_feed.warning_count() + advisor_notifications.active_warning_count());
                const auto economy_status = visual_economy.totals();
                double web_housing_capacity = 0.0;
                double web_housing_occupancy = 0.0;
                for (const auto& housing : visual_housing.chunks()) {
                    web_housing_capacity += static_cast<double>(housing.residential_capacity);
                    web_housing_occupancy += static_cast<double>(housing.occupied_units);
                }
                std::array<double, 4> city_demand{};
                if (!parcel_development_inputs.empty()) {
                    for (const auto& input : parcel_development_inputs) {
                        city_demand[0] += std::clamp(input.demand[0], 0.0, 1.0);
                        city_demand[1] += std::clamp(input.demand[1], 0.0, 1.0);
                        city_demand[2] += std::clamp(input.demand[2], 0.0, 1.0);
                        city_demand[3] += std::clamp(input.demand[4], 0.0, 1.0);
                    }
                    for (auto& value : city_demand)
                        value /= static_cast<double>(parcel_development_inputs.size());
                }
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                const double web_vacancy = web_housing_capacity <= 0.0 ? 0.0 :
                    std::clamp(1.0 - web_housing_occupancy / web_housing_capacity, 0.0, 1.0);
                const double web_accessibility = visual_transport.metrics().updated ?
                    std::clamp(visual_transport.metrics().average_job_accessibility, 0.0, 1.0) :
                    rail_network.metrics().accessibility <= 0.0 ? 1.0 :
                        std::clamp(rail_network.metrics().accessibility, 0.0, 1.0);
                const double web_demand_total = std::accumulate(economy_status.demand.begin(),
                    economy_status.demand.end(), 0.0);
                const double web_unmet_total = std::accumulate(economy_status.unmet_demand.begin(),
                    economy_status.unmet_demand.end(), 0.0);
                const double web_freight_constraint = web_demand_total <= 0.0 ? 0.0 :
                    std::clamp(web_unmet_total / web_demand_total, 0.0, 1.0);
#endif
                const auto status_ratio = [](double supplied, double demand) {
                    return demand <= 0.0 ? 1.0 : std::clamp(supplied / demand, 0.0, 1.0);
                };
                const auto& civic_status = visual_civic.services();
                const double rail_quality = rail_network.services().empty() ? 1.0 : std::clamp(1.0 -
                    static_cast<double>(rail_network.metrics().overloaded_services) /
                    static_cast<double>(rail_network.services().size()), 0.0, 1.0);
                const std::array<ui::HudStatus, 12> city_status{{
                    {"PWR", "POWER", status_ratio(power_network.metrics().delivered,
                        power_network.metrics().total_demand), ui::UiIcon::Electricity},
                    {"WTR", "WATER", status_ratio(water_network.metrics().delivered,
                        water_network.metrics().total_demand), ui::UiIcon::Water},
                    {"SEW", "SEWAGE", status_ratio(sewage_network.metrics().treated,
                        sewage_network.metrics().generated), ui::UiIcon::WaterSewage},
                    {"FIR", "FIRE", civic_status[static_cast<std::size_t>(
                        civic::CivicServiceType::Fire)].mean_service_ratio, ui::UiIcon::Fire},
                    {"POL", "POLICE", civic_status[static_cast<std::size_t>(
                        civic::CivicServiceType::Police)].mean_service_ratio, ui::UiIcon::Police},
                    {"MED", "HEALTH", civic_status[static_cast<std::size_t>(
                        civic::CivicServiceType::Healthcare)].mean_service_ratio, ui::UiIcon::Healthcare},
                    {"EDU", "EDUCATION", civic_status[static_cast<std::size_t>(
                        civic::CivicServiceType::Education)].mean_service_ratio, ui::UiIcon::Education},
                    {"RD", "ROAD", std::clamp(1.5 - cached_max_road_vc, 0.0, 1.0), ui::UiIcon::Roads},
                    {"HSE", "HOUSING", std::clamp(1.0 - city_demand[0], 0.0, 1.0), ui::UiIcon::Buildings},
                    {"JOB", "EMPLOYMENT", std::clamp(1.0 - economy_status.unemployment_rate * 5.0,
                        0.0, 1.0), ui::UiIcon::Employment},
                    {"FIN", "FINANCE", std::clamp(1.0 - visual_finance.fiscal_stress_index(),
                        0.0, 1.0), ui::UiIcon::Budget},
                    {"RAIL", "RAIL", rail_quality, ui::UiIcon::Rail}
                }};
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                if (web_ui_enabled && web_ui.ready() && web_ui.visible() &&
                    (last_web_ui_snapshot == std::chrono::steady_clock::time_point::min() ||
                    std::chrono::duration<double>(frame_time - last_web_ui_snapshot).count() >= 0.10)) {
                    std::ostringstream snapshot;
                    const auto clock = forced_time_of_day ? graphics::simulation_time_at_hour(*forced_time_of_day) :
                        graphics::simulation_time_at_hour(static_cast<float>(solar_clock.hour));
                    const bool web_rail_track_active = player_ui.category == ui::BuildCategory::Rail &&
                        player_ui.tool == ui::PlayerTool::Rail &&
                        (player_ui.active_option == ui::UiControlId::RailTrack ||
                         player_ui.active_option == ui::UiControlId::RailTrackSingle ||
                         player_ui.active_option == ui::UiControlId::RailTrackDouble ||
                         player_ui.active_option == ui::UiControlId::RailTrackElevated ||
                         player_ui.active_option == ui::UiControlId::RailTrackUnderground);
                    const bool web_rail_construction_valid = !rail_pending_start ||
                        (construction_anarchy ?
                            rail_path_has_constructible_segments(rail_current_path) :
                            rail_current_path_valid);
                    const auto web_rail_phase = !rail_pending_start ? "Start" :
                        rail_curve_mode && !rail_pending_control ? "Control" : "End";
                    const auto rail_snap_label = [](const std::optional<rail::RailSnapTarget>& target)
                        -> std::string_view {
                        if (!target) return "";
                        switch (target->kind) {
                        case rail::RailSnapKind::StationPort: return "駅番線";
                        case rail::RailSnapKind::StationStop: return "停車ポイント";
                        case rail::RailSnapKind::Node: return "線路端";
                        case rail::RailSnapKind::None: break;
                        }
                        return "";
                    };
                    const auto* web_rail_draft = rail_line_builder.draft();
                    const auto web_rail_stop_count = web_rail_draft != nullptr ?
                        web_rail_draft->stops.size() : 0U;
                    std::ostringstream web_rail_stops_json;
                    web_rail_stops_json << '[';
                    if (web_rail_draft != nullptr) {
                        for (std::size_t index = 0U; index < web_rail_draft->stops.size(); ++index) {
                            const auto& stop = web_rail_draft->stops[index];
                            if (index != 0U) web_rail_stops_json << ',';
                            web_rail_stops_json << "{\"stationId\":" << stop.station_id
                                << ",\"trackIndex\":" << stop.track_index
                                << ",\"stopNodeId\":" << stop.stop_node_id << '}';
                        }
                    }
                    web_rail_stops_json << ']';
                    std::ostringstream web_development_json;
                    const auto& parcel_metrics = parcel_buildings.metrics();
                    const auto minimum_service = [](const auto& services, auto projection) {
                        if (services.empty()) return 0.0;
                        double result = 1.0;
                        for (const auto& service : services)
                            result = std::min(result, std::clamp(projection(service), 0.0, 1.0));
                        return result;
                    };
                    const auto development_power_service = minimum_service(power_loop.services(),
                        [](const auto& service) { return service.service_ratio; });
                    const auto development_water_service = minimum_service(utility_loop.services(),
                        [](const auto& service) { return service.water_service_reliability; });
                    const auto development_sewage_service = minimum_service(utility_loop.services(),
                        [](const auto& service) { return service.sewage_service_reliability; });
                    const double web_infrastructure_shortage = 1.0 - std::min({
                        development_power_service, development_water_service,
                        development_sewage_service});
                    std::array<std::size_t, 4> web_zoned_parcels{};
                    for (const auto& parcel : parcel_buildings.parcels()) {
                        if (parcel.development_state == building::ParcelDevelopmentState::Demolished) continue;
                        switch (parcel.land_use) {
                        case building::BuildingUse::Residential: ++web_zoned_parcels[0]; break;
                        case building::BuildingUse::Commercial: ++web_zoned_parcels[1]; break;
                        case building::BuildingUse::Industrial: ++web_zoned_parcels[2]; break;
                        case building::BuildingUse::Office: ++web_zoned_parcels[3]; break;
                        case building::BuildingUse::Mixed:
                            ++web_zoned_parcels[0]; ++web_zoned_parcels[1]; break;
                        default: break;
                        }
                    }
                    double web_zoning_mismatch = 0.0;
                    for (std::size_t index = 0; index < web_zoned_parcels.size(); ++index) {
                        if (web_zoned_parcels[index] == 0U)
                            web_zoning_mismatch = std::max(web_zoning_mismatch, city_demand[index]);
                    }
                    web_development_json << "{\"zoneCells\":" << zoned_parcel_metrics.zoning_cells
                        << ",\"frontageCells\":" << zoned_parcel_metrics.frontage_cells
                        << ",\"formedParcels\":" << zoned_parcel_metrics.formed_parcels
                        << ",\"parcels\":" << parcel_metrics.parcel_count
                        << ",\"buildings\":" << parcel_metrics.building_count
                        << ",\"underConstruction\":" << parcel_metrics.buildings_under_construction
                        << ",\"developmentAttempts\":" << parcel_metrics.development_attempts
                        << ",\"population\":" << utility_world.total_population()
                        << ",\"powerService\":" << development_power_service
                        << ",\"waterService\":" << development_water_service
                        << ",\"sewageService\":" << development_sewage_service
                        << ",\"constructionStarts\":" << parcel_metrics.construction_starts
                        << ",\"constructionCompletions\":" << parcel_metrics.construction_completions
                        << ",\"authoredBuildings\":" << authored_building_metrics.authored_buildings
                        << ",\"constructionProxies\":" << authored_building_metrics.construction_proxies
                        << ",\"missingRevisions\":" << authored_building_metrics.missing_revisions
                        << ",\"developmentThreshold\":" << parcel_buildings.config().development_threshold
                        << ",\"pressureByUse\":[" << current_development_pressure_by_use[0] << ','
                        << current_development_pressure_by_use[1] << ','
                        << current_development_pressure_by_use[2] << ','
                        << current_development_pressure_by_use[3] << ']'
                        << ",\"vacancyByUse\":[" << current_development_vacancy_by_use[0] << ','
                        << current_development_vacancy_by_use[1] << ','
                        << current_development_vacancy_by_use[2] << ','
                        << current_development_vacancy_by_use[3] << ']'
                        << ",\"rejectionsByUse\":[";
                    for (std::size_t use = 0U; use < current_development_rejections_by_use.size(); ++use) {
                        if (use != 0U) web_development_json << ',';
                        web_development_json << '[';
                        for (std::size_t reason = 0U;
                            reason < current_development_rejections_by_use[use].size(); ++reason) {
                            if (reason != 0U) web_development_json << ',';
                            web_development_json << current_development_rejections_by_use[use][reason];
                        }
                        web_development_json << ']';
                    }
                    web_development_json << ']'
                        << ",\"rejections\":[";
                    for (std::size_t index = 0U; index < parcel_metrics.rejected_reasons.size(); ++index) {
                        if (index != 0U) web_development_json << ',';
                        web_development_json << parcel_metrics.rejected_reasons[index];
                    }
                    web_development_json << "]}";
                    const auto web_feed_tier = [](ui::NotificationSeverity severity) -> std::string_view {
                        return severity == ui::NotificationSeverity::Critical ? "crucial" :
                            severity == ui::NotificationSeverity::Warning || severity == ui::NotificationSeverity::Notice ?
                                "important" : "daily";
                    };
                    const auto web_news_category = [](ui::NewsCategory category) -> std::string_view {
                        switch (category) {
                        case ui::NewsCategory::Economy: return "経済";
                        case ui::NewsCategory::Development: return "開発";
                        case ui::NewsCategory::Transportation: return "交通";
                        case ui::NewsCategory::Rail: return "鉄道";
                        case ui::NewsCategory::Utilities: return "インフラ";
                        case ui::NewsCategory::Civic: return "公共サービス";
                        case ui::NewsCategory::Finance: return "財政";
                        case ui::NewsCategory::Milestone: return "マイルストーン";
                        case ui::NewsCategory::Event: return "イベント";
                        case ui::NewsCategory::General: return "都市";
                        }
                        return "都市";
                    };
                    std::ostringstream web_city_feed_json;
                    web_city_feed_json << '[';
                    bool web_feed_first = true;
                    const auto append_web_feed = [&](std::string_view id, std::string_view title,
                        std::string_view summary, std::string_view category, ui::NotificationSeverity severity,
                        std::string_view cause = {}, std::string_view action = {},
                        std::string_view source_key = {}) {
                        if (!web_feed_first) web_city_feed_json << ',';
                        web_feed_first = false;
                        web_city_feed_json << "{\"id\":\"" << json_escape(id)
                            << "\",\"title\":\"" << json_escape(title)
                            << "\",\"summary\":\"" << json_escape(summary)
                            << "\",\"category\":\"" << json_escape(category)
                            << "\",\"tier\":\"" << web_feed_tier(severity)
                            << "\",\"tone\":" << static_cast<unsigned int>(severity)
                            << ",\"time\":\"" << static_cast<unsigned int>(clock.display_hour) << ':'
                            << std::setfill('0') << std::setw(2) << static_cast<unsigned int>(clock.minute)
                            << std::setfill(' ') << "\",\"cause\":\"" << json_escape(cause)
                            << "\",\"action\":\"" << json_escape(action)
                            << "\",\"sourceKey\":\"" << json_escape(source_key) << "\"}";
                    };
                    for (const auto& item : notification_feed.visible()) {
                        append_web_feed("command-" + std::to_string(item.id), item.message_key,
                            item.message_key, "建設・操作", item.severity, {}, {}, item.message_key);
                    }
                    for (const auto& item : advisor_system.snapshot().messages) {
                        append_web_feed("advisor-" + std::to_string(item.id), item.headline,
                            item.body, "アドバイザー", item.severity, item.cause,
                            item.recommended_action, item.issue_key);
                    }
                    for (const auto& item : city_news.snapshot().items) {
                        append_web_feed("news-" + std::to_string(item.id), item.headline,
                            item.summary, web_news_category(item.category), item.importance,
                            {}, {}, item.related_issue_key);
                    }
                    web_city_feed_json << ']';
                    const auto append_history_series = [&](std::ostringstream& output,
                        ui::HistoryMetric metric, double scale = 1.0) {
                        const auto series = city_history.series(metric);
                        output << '[';
                        for (std::size_t sample = 0U; sample < series.size(); ++sample) {
                            if (sample != 0U) output << ',';
                            output << series[sample] * scale;
                        }
                        output << ']';
                    };
                    std::ostringstream web_history_json;
                    web_history_json << "{\"dates\":[";
                    for (std::size_t sample = 0U; sample < city_history.samples().size(); ++sample) {
                        if (sample != 0U) web_history_json << ',';
                        const auto& dated = city_history.samples()[sample];
                        web_history_json << '"' << dated.year << '/' << std::setw(2)
                            << std::setfill('0') << static_cast<unsigned int>(dated.month)
                            << std::setfill(' ') << '"';
                    }
                    web_history_json << "],\"population\":";
                    append_history_series(web_history_json, ui::HistoryMetric::Population);
                    web_history_json << ",\"employment\":";
                    append_history_series(web_history_json, ui::HistoryMetric::Employment);
                    const auto append_named_history = [&](std::string_view name, ui::HistoryMetric metric,
                                                          double scale = 1.0) {
                        web_history_json << ",\"" << name << "\":";
                        append_history_series(web_history_json, metric, scale);
                    };
                    append_named_history("childPopulation", ui::HistoryMetric::ChildPopulation);
                    append_named_history("workingAgePopulation", ui::HistoryMetric::WorkingAgePopulation);
                    append_named_history("seniorPopulation", ui::HistoryMetric::SeniorPopulation);
                    append_named_history("unemploymentRate", ui::HistoryMetric::Unemployment, 100.0);
                    append_named_history("laborForce", ui::HistoryMetric::LaborForce);
                    append_named_history("unemployedCount", ui::HistoryMetric::UnemployedCount);
                    append_named_history("jobsAvailableTotal", ui::HistoryMetric::JobsAvailableTotal);
                    append_named_history("jobVacancies", ui::HistoryMetric::JobVacancies);
                    append_named_history("demandResidential", ui::HistoryMetric::ResidentialDemand, 100.0);
                    append_named_history("demandCommercial", ui::HistoryMetric::CommercialDemand, 100.0);
                    append_named_history("demandIndustrial", ui::HistoryMetric::IndustrialDemand, 100.0);
                    append_named_history("demandOffice", ui::HistoryMetric::OfficeDemand, 100.0);
                    append_named_history("housingCapacity", ui::HistoryMetric::ResidentialCapacity);
                    append_named_history("housingOccupied", ui::HistoryMetric::ResidentialOccupancy);
                    append_named_history("vacancyResidential", ui::HistoryMetric::ResidentialVacancyRate, 100.0);
                    append_named_history("vacancyCommercial", ui::HistoryMetric::CommercialVacancyRate, 100.0);
                    append_named_history("vacancyIndustrial", ui::HistoryMetric::IndustrialVacancyRate, 100.0);
                    append_named_history("vacancyOffice", ui::HistoryMetric::OfficeVacancyRate, 100.0);
                    append_named_history("rejectionPressure", ui::HistoryMetric::DevelopmentPressureRejections);
                    append_named_history("rejectionRoad", ui::HistoryMetric::RoadAccessRejections);
                    append_named_history("rejectionUtility", ui::HistoryMetric::UtilityRejections);
                    append_named_history("rejectionLandValue", ui::HistoryMetric::LandValueRejections);
                    append_named_history("rejectionZoning", ui::HistoryMetric::ZoningRejections);
                    append_named_history("rejectionParcelSize", ui::HistoryMetric::ParcelSizeRejections);
                    append_named_history("rejectionFreight", ui::HistoryMetric::FreightRejections);
                    append_named_history("revenue", ui::HistoryMetric::Revenue);
                    append_named_history("expenses", ui::HistoryMetric::Expenses);
                    append_named_history("zoningResidentialTotal", ui::HistoryMetric::ResidentialZoningTotal);
                    append_named_history("zoningResidentialPlanned", ui::HistoryMetric::ResidentialZoningPlanned);
                    append_named_history("zoningResidentialProperties", ui::HistoryMetric::ResidentialZoningProperties);
                    append_named_history("zoningCommercialTotal", ui::HistoryMetric::CommercialZoningTotal);
                    append_named_history("zoningCommercialPlanned", ui::HistoryMetric::CommercialZoningPlanned);
                    append_named_history("zoningCommercialProperties", ui::HistoryMetric::CommercialZoningProperties);
                    append_named_history("zoningIndustrialTotal", ui::HistoryMetric::IndustrialZoningTotal);
                    append_named_history("zoningIndustrialPlanned", ui::HistoryMetric::IndustrialZoningPlanned);
                    append_named_history("zoningIndustrialProperties", ui::HistoryMetric::IndustrialZoningProperties);
                    append_named_history("zoningOfficeTotal", ui::HistoryMetric::OfficeZoningTotal);
                    append_named_history("zoningOfficePlanned", ui::HistoryMetric::OfficeZoningPlanned);
                    append_named_history("zoningOfficeProperties", ui::HistoryMetric::OfficeZoningProperties);
                    append_named_history("jobsResidentialAvailable", ui::HistoryMetric::ResidentialJobs);
                    append_named_history("jobsCommercialAvailable", ui::HistoryMetric::CommercialJobs);
                    append_named_history("jobsIndustrialAvailable", ui::HistoryMetric::IndustrialJobs);
                    append_named_history("jobsOfficeAvailable", ui::HistoryMetric::OfficeJobs);
                    append_named_history("jobsResidentialFilled", ui::HistoryMetric::ResidentialEmployment);
                    append_named_history("jobsCommercialFilled", ui::HistoryMetric::CommercialEmployment);
                    append_named_history("jobsIndustrialFilled", ui::HistoryMetric::IndustrialEmployment);
                    append_named_history("jobsOfficeFilled", ui::HistoryMetric::OfficeEmployment);
                    append_named_history("economicOutput", ui::HistoryMetric::EconomicOutput);
                    append_named_history("landValueResidential", ui::HistoryMetric::ResidentialLandValue, 100.0);
                    append_named_history("landValueCommercial", ui::HistoryMetric::CommercialLandValue, 100.0);
                    append_named_history("landValueIndustrial", ui::HistoryMetric::IndustrialLandValue, 100.0);
                    append_named_history("landValueOffice", ui::HistoryMetric::OfficeLandValue, 100.0);
                    append_named_history("landValueGeneral", ui::HistoryMetric::GeneralLandValue, 100.0);
                    append_named_history("taxRateResidentialTarget", ui::HistoryMetric::TaxRateResidentialTarget, 100.0);
                    append_named_history("taxRateCommercialTarget", ui::HistoryMetric::TaxRateCommercialTarget, 100.0);
                    append_named_history("taxRateIndustrialTarget", ui::HistoryMetric::TaxRateIndustrialTarget, 100.0);
                    append_named_history("taxRateOfficeTarget", ui::HistoryMetric::TaxRateOfficeTarget, 100.0);
                    append_named_history("taxRateResidentialEffective", ui::HistoryMetric::TaxRateResidentialEffective, 100.0);
                    append_named_history("taxRateCommercialEffective", ui::HistoryMetric::TaxRateCommercialEffective, 100.0);
                    append_named_history("taxRateIndustrialEffective", ui::HistoryMetric::TaxRateIndustrialEffective, 100.0);
                    append_named_history("taxRateOfficeEffective", ui::HistoryMetric::TaxRateOfficeEffective, 100.0);
                    append_named_history("fundingFireTarget", ui::HistoryMetric::FundingFireTarget, 100.0);
                    append_named_history("fundingPoliceTarget", ui::HistoryMetric::FundingPoliceTarget, 100.0);
                    append_named_history("fundingHealthcareTarget", ui::HistoryMetric::FundingHealthcareTarget, 100.0);
                    append_named_history("fundingEducationTarget", ui::HistoryMetric::FundingEducationTarget, 100.0);
                    append_named_history("fundingFireEffective", ui::HistoryMetric::FundingFireEffective, 100.0);
                    append_named_history("fundingPoliceEffective", ui::HistoryMetric::FundingPoliceEffective, 100.0);
                    append_named_history("fundingHealthcareEffective", ui::HistoryMetric::FundingHealthcareEffective, 100.0);
                    append_named_history("fundingEducationEffective", ui::HistoryMetric::FundingEducationEffective, 100.0);
                    append_named_history("outcomeFireService", ui::HistoryMetric::FireServiceOutcome, 100.0);
                    append_named_history("outcomePoliceService", ui::HistoryMetric::PoliceServiceOutcome, 100.0);
                    append_named_history("outcomeHealth", ui::HistoryMetric::HealthOutcome, 100.0);
                    append_named_history("outcomeHumanCapital", ui::HistoryMetric::HumanCapitalOutcome, 100.0);
                    append_named_history("outcomePublicSafety", ui::HistoryMetric::PublicSafetyOutcome, 100.0);
                    append_named_history("constructionStartsTotal", ui::HistoryMetric::ConstructionStartsTotal);
                    append_named_history("constructionCompletionsTotal", ui::HistoryMetric::ConstructionCompletionsTotal);
                    append_named_history("buildingsUnderConstruction", ui::HistoryMetric::BuildingsUnderConstruction);
                    web_history_json << ",\"congestion\":";
                    append_history_series(web_history_json, ui::HistoryMetric::Congestion, 100.0);
                    web_history_json << ",\"railRidership\":";
                    append_history_series(web_history_json, ui::HistoryMetric::RailRidership);
                    web_history_json << ",\"cash\":";
                    append_history_series(web_history_json, ui::HistoryMetric::Cash);
                    const auto revenue_history = city_history.series(ui::HistoryMetric::Revenue);
                    const auto expense_history = city_history.series(ui::HistoryMetric::Expenses);
                    const auto history_count = std::min(revenue_history.size(), expense_history.size());
                    web_history_json << ",\"net\":[";
                    for (std::size_t sample = 0U; sample < history_count; ++sample) {
                        if (sample != 0U) web_history_json << ',';
                        web_history_json << revenue_history[sample] - expense_history[sample];
                    }
                    web_history_json << "]}";
                    const auto web_tax_rates = visual_finance.tax_rates();
                    const auto web_effective_tax_rates = visual_finance.effective_tax_rates();
                    const auto web_civic_funding = visual_finance.civic_funding();
                    const auto web_effective_civic_funding = visual_finance.effective_civic_funding();
                    const auto& web_revenue = visual_finance.revenue();
                    const auto& web_expenditure = visual_finance.expenditure();
                    std::ostringstream web_finance_json;
                    web_finance_json << "{\"cash\":" << visual_finance.cash_balance()
                        << ",\"reserve\":" << visual_finance.reserve_balance()
                        << ",\"debt\":" << visual_finance.outstanding_debt()
                        << ",\"stress\":" << visual_finance.fiscal_stress_index()
                        << ",\"operatingBalance\":" << visual_finance.metrics().operating_balance
                        << ",\"totalBalance\":" << visual_finance.metrics().total_balance
                        << ",\"debtToRevenue\":" << visual_finance.metrics().debt_to_revenue_ratio
                        << ",\"revenueTotal\":" << web_revenue.total
                        << ",\"expenseTotal\":" << web_expenditure.total
                        << ",\"operatingTotal\":" << web_expenditure.operating_total
                        << ",\"capitalTotal\":" << web_expenditure.capital_total
                        << ",\"interest\":" << web_expenditure.interest
                        << ",\"principal\":" << web_expenditure.principal_repayment
                        << ",\"debtService\":" << web_expenditure.debt_service
                        << ",\"taxRates\":[" << web_tax_rates[0] << ',' << web_tax_rates[1]
                        << ',' << web_tax_rates[2] << ',' << web_tax_rates[3] << "]"
                        << ",\"effectiveTaxRates\":[" << web_effective_tax_rates[0] << ','
                        << web_effective_tax_rates[1] << ',' << web_effective_tax_rates[2] << ','
                        << web_effective_tax_rates[3] << "]"
                        << ",\"civicFunding\":[" << web_civic_funding[0] << ',' << web_civic_funding[1]
                        << ',' << web_civic_funding[2] << ',' << web_civic_funding[3] << "]"
                        << ",\"effectiveCivicFunding\":[" << web_effective_civic_funding[0] << ','
                        << web_effective_civic_funding[1] << ',' << web_effective_civic_funding[2] << ','
                        << web_effective_civic_funding[3] << "]"
                        << ",\"policyTransitionActive\":" << (visual_finance.policy_transition_active() ? "true" : "false")
                        << ",\"revenueCategories\":[";
                    for (std::size_t index = 0U; index < web_revenue.categories.size(); ++index) {
                        if (index != 0U) web_finance_json << ',';
                        web_finance_json << web_revenue.categories[index];
                    }
                    web_finance_json << "],\"operatingCategories\":[";
                    for (std::size_t index = 0U; index < web_expenditure.operating.size(); ++index) {
                        if (index != 0U) web_finance_json << ',';
                        web_finance_json << web_expenditure.operating[index];
                    }
                    web_finance_json << "]}";
                    std::string cab_next_station_name;
                    if (train_cab_current_pose &&
                        train_cab_current_pose->next_station_id != 0U) {
                        const auto next_station = std::find_if(
                            rail_network.stations().begin(), rail_network.stations().end(),
                            [&](const rail::RailStation& station) {
                                return station.id ==
                                    train_cab_current_pose->next_station_id;
                            });
                        if (next_station != rail_network.stations().end())
                            cab_next_station_name = next_station->name;
                    }
                    const auto save_catalog = save_manager.catalog();
                    snapshot << "{\"type\":\"snapshot\",\"population\":" << hud.population
                        << ",\"uiScreen\":\"" << web_ui_screen_name(player_ui.screen) << "\""
                        << ",\"mainMenu\":" << (player_ui.screen == ui::UiScreen::MainMenu ? "true" : "false")
                        << ",\"savedGameAvailable\":" << (player_ui.saved_game_available ? "true" : "false")
                        << ",\"saveEntries\":[";
                    for (std::size_t index = 0U; index < save_catalog.size(); ++index) {
                        const auto& entry = save_catalog[index];
                        const auto& save = entry.summary;
                        if (index != 0U) snapshot << ',';
                        snapshot << "{\"id\":\"" << json_escape(entry.id) << "\""
                            << ",\"cityId\":\"" << json_escape(entry.city_id) << "\""
                            << ",\"kind\":\""
                            << (entry.kind == shipping::CitySaveKind::Manual ? "manual" : "autosave")
                            << "\",\"generation\":" << entry.generation
                            << ",\"importedLegacy\":" << (entry.imported_legacy ? "true" : "false")
                            << ",\"recoveredBackup\":" << (save.recovered_backup ? "true" : "false")
                            << ",\"cityName\":\"" << json_escape(save.city_name) << "\""
                            << ",\"population\":" << save.population
                            << ",\"year\":" << save.year
                            << ",\"month\":" << static_cast<unsigned int>(save.month)
                            << ",\"roads\":" << save.road_count
                            << ",\"buildings\":" << save.building_count
                            << ",\"modifiedUnixSeconds\":" << save.modified_unix_seconds
                            << '}';
                    }
                    snapshot << "]"
                        << ",\"newWorld\":{\"active\":"
                        << (player_ui.screen == ui::UiScreen::NewGameSetup ? "true" : "false")
                        << ",\"terrain\":\"" << terrain_fixture_name(pending_terrain_config.fixture) << "\""
                        << ",\"seed\":" << pending_terrain_config.seed
                        << ",\"waterLevel\":" << pending_terrain_config.water_level
                        << ",\"waterEnabled\":"
                        << (pending_terrain_config.fixture == terrain::TerrainFixture::Flat ? "false" : "true")
                        << "}"
                        << ",\"settings\":{\"active\":"
                        << (player_ui.screen == ui::UiScreen::Settings ? "true" : "false")
                        << ",\"graphics\":\""
                        << (shipping_settings.graphics == shipping::GraphicsPreset::Low ? "Low" :
                            shipping_settings.graphics == shipping::GraphicsPreset::High ? "High" : "Medium")
                        << "\",\"vsync\":" << (shipping_settings.vsync ? "true" : "false")
                        << ",\"frameRate\":" << shipping_settings.frame_rate_limit
                        << ",\"panSpeed\":" << shipping_settings.pan_speed
                        << ",\"zoomSpeed\":" << shipping_settings.zoom_speed
                        << ",\"edgeScroll\":" << (shipping_settings.edge_scroll ? "true" : "false")
                        << ",\"muted\":" << (shipping_settings.muted ? "true" : "false")
                        << ",\"autosaveSeconds\":" << shipping_settings.autosave_interval_seconds
                        << ",\"width\":" << shipping_settings.width
                        << ",\"height\":" << shipping_settings.height
                        << "}"
                        << ",\"demoEnding\":{\"active\":"
                        << (player_ui.screen == ui::UiScreen::DemoEnding ? "true" : "false")
                        << "}"
                        << ",\"cityName\":\"" << json_escape(game_session.rules().city_name) << "\""
                        << ",\"cash\":" << hud.municipal_cash
                        << ",\"revenue\":" << hud.revenue
                        << ",\"expenses\":" << hud.expenses
                        << ",\"speed\":" << static_cast<unsigned int>(hud.speed)
                        << ",\"cabView\":" << (train_cab_view ? "true" : "false")
                        << ",\"cabAvailable\":" << (select_cab_pose().has_value() ? "true" : "false")
                        << ",\"cabSpeedKmh\":" << train_cab_speed_kmh
                        << ",\"cabSignalHeld\":" << (train_cab_current_pose &&
                            train_cab_current_pose->signal_held ? "true" : "false")
                        << ",\"cabAuthorityMetres\":" << (train_cab_current_pose &&
                            std::isfinite(train_cab_current_pose->movement_authority_metres) ?
                            train_cab_current_pose->movement_authority_metres : -1.0)
                        << ",\"cabServiceId\":" << (train_cab_current_pose ?
                            train_cab_current_pose->service_id : 0U)
                        << ",\"cabSpeedLimitKmh\":" << (train_cab_current_pose ?
                            train_cab_current_pose->speed_limit_kmh : 0.0)
                        << ",\"cabNextStation\":\"" << json_escape(cab_next_station_name) << "\""
                        << ",\"cabNextStationMetres\":" << (train_cab_current_pose ?
                            train_cab_current_pose->distance_to_next_station_metres : 0.0)
                        << ",\"cabDwelling\":" << (train_cab_current_pose &&
                            train_cab_current_pose->dwelling ? "true" : "false")
                        << ",\"cabStopErrorMetres\":" << (train_cab_current_pose ?
                            train_cab_current_pose->station_stop_error_metres : 0.0)
                        << ",\"pauseMenuOpen\":" << (web_pause_menu_open ? "true" : "false")
                        << ",\"roadElevation\":" << road_height_offset
                        << ",\"terrain\":{\"active\":" << (terrain_tool_mode != TerrainToolMode::None ? "true" : "false")
                        << ",\"mode\":\"" << terrain_tool_mode_name(terrain_tool_mode) << "\""
                        << ",\"radius\":" << terrain_brush_radius
                        << ",\"strength\":" << terrain_brush_strength
                        << ",\"falloff\":\"" << (terrain_brush_falloff == terrain::TerrainBrushFalloff::Constant ? "Constant" :
                            terrain_brush_falloff == terrain::TerrainBrushFalloff::Linear ? "Linear" : "Smooth") << "\""
                        << ",\"previewValid\":" << (terrain_brush_preview.valid ? "true" : "false")
                        << ",\"cut\":" << terrain_brush_preview.cut_volume
                        << ",\"fill\":" << terrain_brush_preview.fill_volume
                        << ",\"affected\":" << terrain_brush_preview.affected_samples
                        << ",\"canUndo\":" << (terrain_edit_history.can_undo() ? "true" : "false")
                        << ",\"canRedo\":" << (terrain_edit_history.can_redo() ? "true" : "false")
                        << ",\"canInfrastructureUndo\":" << (!infrastructure_undo.empty() ? "true" : "false")
                        << ",\"canInfrastructureRedo\":" << (!infrastructure_redo.empty() ? "true" : "false")
                        << ",\"underground\":" << (underground_view ? "true" : "false") << "}"
                        << ",\"year\":" << game_session.calendar().year
                        << ",\"month\":" << static_cast<unsigned int>(game_session.calendar().month)
                        << ",\"hour\":" << static_cast<unsigned int>(clock.display_hour)
                        << ",\"minute\":" << static_cast<unsigned int>(clock.minute)
                        << ",\"demand\":{\"values\":[" << current_development_pressure_by_use[0] << ','
                        << current_development_pressure_by_use[1] << ','
                        << current_development_pressure_by_use[2] << ','
                        << current_development_pressure_by_use[3] << "],\"history\":[";
                    constexpr std::array demand_history_metrics{
                        ui::HistoryMetric::ResidentialDemand, ui::HistoryMetric::CommercialDemand,
                        ui::HistoryMetric::IndustrialDemand, ui::HistoryMetric::OfficeDemand};
                    for (std::size_t demand_index = 0U;
                        demand_index < demand_history_metrics.size(); ++demand_index) {
                        if (demand_index != 0U) snapshot << ',';
                        const auto series = city_history.series(demand_history_metrics[demand_index]);
                        const auto first = series.size() > 12U ? series.size() - 12U : 0U;
                        snapshot << '[';
                        for (std::size_t sample = first; sample < series.size(); ++sample) {
                            if (sample != first) snapshot << ',';
                            snapshot << std::clamp(series[sample], 0.0, 1.0);
                        }
                        snapshot << ']';
                    }
                    snapshot << "],\"vacancy\":" << web_vacancy
                        << ",\"unemployment\":" << economy_status.unemployment_rate
                        << ",\"accessibility\":" << web_accessibility
                        << ",\"freightConstraint\":" << web_freight_constraint
                        << ",\"infrastructureShortage\":" << web_infrastructure_shortage
                        << ",\"zoningMismatch\":" << web_zoning_mismatch << "}"
                        << ",\"cityStatus\":[";
                    constexpr std::array status_keys{"power", "water", "sewage", "fire", "police",
                        "health", "education", "road", "housing", "employment", "finance", "rail"};
                    constexpr std::array status_labels{"電力", "上水", "下水", "消防", "警察", "医療",
                        "教育", "道路", "住宅", "雇用", "財政", "鉄道"};
                    for (std::size_t status_index = 0U; status_index < city_status.size(); ++status_index) {
                        if (status_index != 0U) snapshot << ',';
                        const auto idle = (status_index == 0U && power_network.metrics().total_demand <= 0.0 &&
                                power_network.generators().empty()) ||
                            (status_index == 1U && water_network.metrics().total_demand <= 0.0 &&
                                water_network.sources().empty()) ||
                            (status_index == 2U && sewage_network.metrics().generated <= 0.0 &&
                                sewage_network.treatments().empty()) ||
                            (status_index == 11U && rail_network.services().empty());
                        snapshot << "{\"key\":\"" << status_keys[status_index]
                            << "\",\"label\":\"" << status_labels[status_index]
                            << "\",\"quality\":" << std::clamp(city_status[status_index].quality, 0.0, 1.0)
                            << ",\"icon\":\"" << ui::ui_icon_name(city_status[status_index].icon)
                            << "\",\"idle\":" << (idle ? "true" : "false") << '}';
                    }
                    snapshot << ']'
                        << ",\"history\":" << web_history_json.str()
                        << ",\"finance\":" << web_finance_json.str()
                        << ",\"development\":" << web_development_json.str()
                        << ",\"cityFeed\":" << web_city_feed_json.str()
                        << ",\"dayPhase\":\"" << graphics::day_phase_name_ja(clock.phase) << "\""
                        << ",\"construction\":{\"active\":" << (road_tool.placing() || civic_placement_mode || utility_facility_mode ? "true" : "false")
                        << ",\"anarchy\":" << (construction_anarchy ? "true" : "false")
                        << ",\"valid\":" << ((road_tool.placing() ? road_preview_state.valid :
                            utility_facility_mode ? utility_facility_preview.valid :
                            !civic_placement_mode || civic_placement_preview.valid) ? "true" : "false")
                        << ",\"cost\":" << (road_tool.placing() ? road_preview_cost :
                            utility_facility_mode ? utility_facility_cost : civic_placement_mode ? civic_preview_cost : 0.0)
                        << ",\"distance\":" << (road_tool.placing() ? road_preview_state.distance : 0.0)
                        << ",\"grade\":" << (road_tool.placing() ? road_preview_state.maximum_grade * 100.0 : 0.0)
                        << ",\"reason\":\"" << json_escape(road_tool.placing() ? std::string_view{road_preview_state.reason} :
                            utility_facility_mode ? std::string_view{utility_facility_preview.reason} :
                            civic_placement_mode ? std::string_view{civic_placement_preview.reason} : std::string_view{"Idle"}) << "\""
                        << ",\"snapEnabled\":" << (utility_facility_position_snap_enabled ? "true" : "false")
                        << ",\"snapped\":" << (utility_facility_mode && utility_facility_preview.snapped_to_road ? "true" : "false")
                        << ",\"positionSnapEnabled\":" << (utility_facility_position_snap_enabled ? "true" : "false")
                        << ",\"angleSnapEnabled\":" << (utility_facility_angle_snap_enabled ? "true" : "false")
                        << ",\"positionSnapped\":" << (utility_facility_mode && utility_facility_preview.snapped_to_road ? "true" : "false")
                        << ",\"angleSnapped\":" << (utility_facility_mode && utility_facility_preview.aligned_to_road ? "true" : "false")
                        << ",\"roadMode\":\"" << (road_tool.mode() == transport::RoadToolMode::Grid ? "Grid" :
                            road_tool.mode() == transport::RoadToolMode::Curve ? "Curve" :
                            road_tool.mode() == transport::RoadToolMode::Freeform ? "Freeform" : "Straight") << "\""
                        << ",\"roadPhase\":\"" << (!road_tool.placing() ? "Start" :
                            road_tool.mode() == transport::RoadToolMode::Grid && !road_tool.grid_width_locked() ?
                                "Width" : "Depth") << "\""
                        << ",\"gridSpacing\":" << road_tool.grid_spacing()
                        << ",\"gridRoads\":" << road_grid_preview_states.size() << "}"
                        << ",\"rail\":{\"construction\":{\"active\":" << (web_rail_track_active ? "true" : "false")
                        << ",\"valid\":" << (web_rail_construction_valid ? "true" : "false")
                        << ",\"phase\":\"" << web_rail_phase << "\""
                        << ",\"snapEnabled\":" << (rail_snap_enabled ? "true" : "false")
                        << ",\"snapped\":" << (web_rail_track_active && rail_cursor_snap ? "true" : "false")
                        << ",\"snapLabel\":\"" << rail_snap_label(rail_cursor_snap) << "\""
                        << ",\"startSnapped\":" << (rail_pending_start && rail_pending_start_snap ? "true" : "false")
                        << ",\"startSnapLabel\":\"" << rail_snap_label(rail_pending_start_snap) << "\""
                        << ",\"manualCurve\":" << (rail_curve_mode ? "true" : "false")
                        << ",\"autoCurve\":" << (rail_current_path_auto_curve ? "true" : "false")
                        << ",\"singleApproach\":" << (rail_current_path_single_approach ? "true" : "false")
                        << ",\"distance\":" << (rail_pending_start ? rail_path_length(rail_current_path) : 0.0)
                        << ",\"reason\":\"" << json_escape(rail_pending_start ?
                            (construction_anarchy && web_rail_construction_valid ?
                                std::string_view{"Anarchy"} : rail_current_path_reason) :
                            std::string_view{"Ready"}) << "\"}"
                        << ",\"line\":{\"active\":" << (rail_line_builder.active() ? "true" : "false")
                        << ",\"stopCount\":" << web_rail_stop_count
                        << ",\"stops\":" << web_rail_stops_json.str()
                        << ",\"canFinish\":" << (rail_line_builder.active() && rail_line_validation.can_finalize() ? "true" : "false")
                        << ",\"invalid\":" << (rail_line_error ? "true" : "false")
                        << ",\"message\":\"" << json_escape(rail_line_message) << "\"}"
                        << ",\"services\":[";
                    const auto rail_type_name = [](rail::RailServiceType type) {
                        return type == rail::RailServiceType::Rapid ? "Rapid" :
                            type == rail::RailServiceType::Express ? "Express" :
                            type == rail::RailServiceType::Freight ? "Freight" : "Local";
                    };
                    const auto rail_state_name = [](rail::RailOperatingState state) {
                        return state == rail::RailOperatingState::Active ? "Active" :
                            state == rail::RailOperatingState::Disconnected ? "Disconnected" :
                            state == rail::RailOperatingState::DepotUnavailable ? "DepotUnavailable" : "Suspended";
                    };
                    for (std::size_t service_index = 0U; service_index < rail_network.services().size(); ++service_index) {
                        const auto& service = rail_network.services()[service_index];
                        if (service_index != 0U) snapshot << ',';
                        double length = 0.0;
                        for (const auto edge_id : service.route_edges) {
                            const auto edge = std::find_if(rail_network.edges().begin(), rail_network.edges().end(),
                                [edge_id](const auto& value) { return value.id == edge_id; });
                            if (edge != rail_network.edges().end()) length += edge->length;
                        }
                        const char* color = service.type == rail::RailServiceType::Rapid ? "#ffb347" :
                            service.type == rail::RailServiceType::Express ? "#c984ff" :
                            service.type == rail::RailServiceType::Freight ? "#8fd4ff" : "#37c7ff";
                        snapshot << "{\"id\":" << service.id
                            << ",\"name\":\"" << json_escape(service.name) << "\""
                            << ",\"type\":\"" << rail_type_name(service.type) << "\""
                            << ",\"state\":\"" << rail_state_name(service.state) << "\""
                            << ",\"color\":\"" << color << "\""
                            << ",\"lengthKm\":" << length / 1000.0
                            << ",\"riders\":" << service.ridership_per_hour
                            << ",\"load\":" << service.load_factor
                            << ",\"frequency\":" << service.frequency_per_hour
                            << ",\"stops\":[";
                        for (std::size_t stop_index = 0U; stop_index < service.stops.size(); ++stop_index) {
                            if (stop_index != 0U) snapshot << ',';
                            const auto station_id = service.stops[stop_index];
                            const auto station = std::find_if(rail_network.stations().begin(), rail_network.stations().end(),
                                [station_id](const auto& value) { return value.id == station_id; });
                            snapshot << "\"" << json_escape(station != rail_network.stations().end() ?
                                std::string_view{station->name} : std::string_view{"Unknown station"}) << "\"";
                        }
                        snapshot << "]}";
                    }
                    snapshot << "]}"
                        << ",\"tutorial\":{\"visible\":" << (tutorial_snapshot.visible ? "true" : "false")
                        << ",\"canSkip\":" << (tutorial_snapshot.can_skip ? "true" : "false")
                        << ",\"step\":" << static_cast<unsigned int>(tutorial_snapshot.step)
                        << ",\"substep\":" << tutorial_snapshot.substep
                        << ",\"title\":\"" << json_escape(tutorial_snapshot.title)
                        << "\",\"instruction\":\"" << json_escape(tutorial_snapshot.instruction)
                        << "\",\"hint\":\"" << json_escape(tutorial_snapshot.hint)
                        << "\",\"progress\":" << tutorial_snapshot.progress
                        << ",\"highlight\":\"" << web_tutorial_highlight(tutorial_snapshot.highlight)
                        << "\"}";
                    append_road_builder_snapshot(snapshot);
                    append_asset_builder_snapshot(snapshot);
                    snapshot << '}';
                    if (web_ui.post_json(snapshot.str())) last_web_ui_snapshot = frame_time;
                }
#endif
                const double preview_cost = road_tool.placing() ? road_preview_cost :
                    utility_facility_mode ? utility_facility_cost : civic_placement_mode ? civic_preview_cost : 0.0;
                if (road_tool.placing()) {
                    const auto snap_label = road_preview_state.edit.snap_node != 0U ? "NODE" :
                        road_preview_state.edit.snap_segment != 0U ? "SEGMENT" : "FREE";
                    road_feedback_storage = std::format("{} D {:.1f}m A {:.0f} G {:.1f}% SNAP {} {} COST {:.0f}",
                        road_preview_state.valid ? "VALID" : "INVALID", road_preview_state.distance,
                        road_preview_state.angle_degrees, road_preview_state.maximum_grade * 100.0,
                        snap_label, road_preview_state.reason, road_preview_cost);
                } else {
                    road_feedback_storage.clear();
                }
                if (civic_placement_mode) {
                    road_feedback_storage = std::format("{} FOOTPRINT {:.1f}x{:.1f} ROT {:.0f} ROAD {:.1f}m COST {:.0f} UPKEEP 25 CAP 500 COVER {:.0f}%",
                        civic_placement_preview.valid ? "VALID" : "INVALID",
                        civic_placement_preview.footprint.width, civic_placement_preview.footprint.depth,
                        civic_placement_preview.aligned_rotation * 180.0 / 3.14159265358979323846,
                        civic_placement_preview.road_distance, civic_preview_cost, civic_placement_preview.coverage * 100.0);
                } else if (utility_facility_mode) {
                    road_feedback_storage = std::format("{} UTILITY {:.1f}x{:.1f} ROAD {:.1f}m COST {:.0f}",
                        utility_facility_preview.valid ? "VALID" : "INVALID",
                        utility_facility_preview.footprint.width, utility_facility_preview.footprint.depth,
                        utility_facility_preview.road_distance, utility_facility_cost);
                }
                const std::string_view feedback = road_tool.placing() ? road_feedback_storage :
                    player_ui.tool == ui::PlayerTool::Rail ? "CLICK TRACK / STATION / DEPOT / ESC" :
                    player_ui.tool == ui::PlayerTool::Demolition ? "CLICK A ROAD TO REMOVE" :
                    player_ui.category == ui::BuildCategory::Zoning ? "DRAG TO ZONE / DELETE TO CLEAR" :
                    player_ui.category == ui::BuildCategory::Utilities ? "CLICK-CLICK LINE / ESC TO CANCEL" :
                    player_ui.category == ui::BuildCategory::Civic ? road_feedback_storage :
                    player_ui.category == ui::BuildCategory::Data ? "SELECT A METRIC / LEGEND BELOW" :
                    "WASD PAN / WHEEL ZOOM / CLICK TO BUILD";
                std::vector<ui::InspectionRow> management_storage;
                management_storage.reserve(20U);
                auto management_row = [&management_storage](std::string label, std::string value) {
                    management_storage.push_back({std::move(label), std::move(value)});
                };
                std::string management_title;
                std::vector<double> management_graph;
                if (player_ui.screen == ui::UiScreen::Statistics) {
                    management_title = "CITY STATISTICS";
                    const auto totals = visual_economy.totals();
                    management_row("Population", ui::format_compact_number(static_cast<double>(utility_world.total_population())));
                    management_row("Employment", ui::format_compact_number(totals.employment));
                    management_row("Unemployment", ui::format_precise_number(totals.unemployment_rate * 100.0, 1U) + "%");
                    management_row("Buildings", ui::format_compact_number(static_cast<double>(parcel_buildings.metrics().building_count)));
                    management_row("Floor area", ui::format_compact_number(parcel_buildings.metrics().total_floor_area));
                    management_row("Office demand / jobs", ui::format_precise_number(totals.office_demand * 100.0, 1U) + "% / " + ui::format_compact_number(totals.office_jobs_filled));
                    management_row("Congestion", ui::format_precise_number(cached_max_road_vc * 100.0, 1U) + "%");
                    management_row("Rail ridership", ui::format_compact_number(static_cast<double>(rail_network.metrics().passenger_trips)));
                    management_row("History samples", std::to_string(city_history.samples().size()));
                    management_graph = city_history.series(ui::HistoryMetric::Population);
                } else if (player_ui.screen == ui::UiScreen::Finance) {
                    management_title = "MUNICIPAL FINANCE";
                    const auto model = ui::build_finance_model(visual_finance);
                    management_row("Residential tax", ui::format_precise_number(model.tax_rates[0] * 100.0, 1U) + "%");
                    management_row("Commercial tax", ui::format_precise_number(model.tax_rates[1] * 100.0, 1U) + "%");
                    management_row("Industrial tax", ui::format_precise_number(model.tax_rates[2] * 100.0, 1U) + "%");
                    management_row("Office tax", ui::format_precise_number(model.tax_rates[3] * 100.0, 1U) + "%");
                    management_row("Cash / balance", ui::format_money(model.cash) + " / " + ui::format_money(model.total_balance));
                    management_row("Fire funding", ui::format_precise_number(model.civic_funding[0] * 100.0, 0U) + "%");
                    management_row("Police funding", ui::format_precise_number(model.civic_funding[1] * 100.0, 0U) + "%");
                    management_row("Healthcare funding", ui::format_precise_number(model.civic_funding[2] * 100.0, 0U) + "%");
                    management_row("Education funding", ui::format_precise_number(model.civic_funding[3] * 100.0, 0U) + "%");
                    management_row("Revenue", ui::format_money(model.revenue)); management_row("Operating expenses", ui::format_money(model.operating_expenses));
                    management_row("Capital / interest", ui::format_money(model.capital_expenses) + " / " + ui::format_money(model.interest));
                    management_row("Debt / reserve", ui::format_money(model.debt) + " / " + ui::format_money(model.reserve));
                    management_row("Fiscal stress", ui::format_precise_number(model.stress * 100.0, 1U) + "%");
                } else if (player_ui.screen == ui::UiScreen::Municipalities) {
                    management_title = "MUNICIPALITIES";
                    const auto aggregates = parcel_buildings.municipality_aggregates();
                    if (!aggregates.empty()) {
                        managed_municipality %= aggregates.size(); const auto& aggregate = aggregates[managed_municipality];
                        management_row("Municipality " + std::to_string(aggregate.municipality),
                            ui::format_compact_number(static_cast<double>(aggregate.building_count)) + " buildings / " +
                            ui::format_precise_number(aggregate.vacancy * 100.0, 1U) + "% vacancy");
                    }
                    if (management_storage.empty()) management_row("Region", "No municipality data");
                } else if (player_ui.screen == ui::UiScreen::RailServices) {
                    management_title = "RAIL SERVICES";
                    const auto services = ui::build_rail_service_models(rail_network);
                    if (!services.empty()) {
                        auto service = std::find_if(services.begin(), services.end(), [&](const auto& value) { return value.id == managed_rail_service; });
                        if (service == services.end()) { managed_rail_service = services.front().id; service = services.begin(); }
                        management_row("Service", service->name); management_row("Pattern", service->type == rail::RailServiceType::Rapid ? "Rapid" : "Local");
                        management_row("Stops / trainsets", std::to_string(service->stops.size()) + " / " + std::to_string(service->trainsets));
                        management_row("Headway", ui::format_precise_number(service->headway_minutes, 1U) + " min");
                        management_row("Frequency", ui::format_precise_number(service->frequency_per_hour, 1U) + " / hr");
                        management_row("Capacity / riders", ui::format_compact_number(service->capacity_per_hour) + " / " + ui::format_compact_number(service->ridership_per_hour));
                        management_row("Load / unmet", ui::format_precise_number(service->load_factor * 100.0, 0U) + "% / " + ui::format_compact_number(service->unmet_demand));
                    }
                    if (management_storage.empty()) management_row("Services", "Build track, stations, and a depot first");
                } else if (player_ui.screen == ui::UiScreen::Notifications) {
                    management_title = "ADVISOR / CITY NEWS";
                    for (const auto& item : advisor_system.snapshot().messages)
                        management_row(item.headline, item.cause + " / " + item.recommended_action);
                    std::size_t news_count = 0U;
                    for (const auto& item : city_news.snapshot().items) {
                        if (news_count++ >= 4U) break;
                        management_row(item.headline, item.summary);
                    }
                    if (management_storage.empty()) management_row("City status", "No active problems or recent news");
                } else if (player_ui.screen == ui::UiScreen::Settings) {
                    management_title = "SETTINGS / BUILD 1.0.0";
                    management_row("Graphics", shipping_settings.graphics == shipping::GraphicsPreset::Low ? "Low" : shipping_settings.graphics == shipping::GraphicsPreset::High ? "High" : "Medium");
                    management_row("VSync", shipping_settings.vsync ? "On" : "Off");
                    management_row("Frame rate limit", std::to_string(shipping_settings.frame_rate_limit) + " FPS");
                    management_row("Pan / zoom", ui::format_precise_number(shipping_settings.pan_speed, 2U) + " / " + ui::format_precise_number(shipping_settings.zoom_speed, 2U));
                    management_row("Edge scroll", shipping_settings.edge_scroll ? "On" : "Off");
                    management_row("Resolution", std::to_string(shipping_settings.width) + "x" + std::to_string(shipping_settings.height));
                    management_row("Audio", shipping_settings.muted ? "Muted" : "Enabled");
                    management_row("Autosave", std::to_string(shipping_settings.autosave_interval_seconds) + " seconds");
                } else if (player_ui.screen == ui::UiScreen::NewGameSetup) {
                    management_title = "NEW GAME / TERRAIN GENERATION";
                    management_row("Terrain preset", std::string{terrain_fixture_name(pending_terrain_config.fixture)});
                    management_row("Seed", std::to_string(pending_terrain_config.seed));
                    if (pending_terrain_config.fixture == terrain::TerrainFixture::Flat) management_row("Water level", "Disabled for flat terrain");
                    else management_row("Water level", ui::format_precise_number(pending_terrain_config.water_level, 1U));
                    management_row("Preset", "< / > to change");
                    management_row("Actions", "Use the buttons below");
                } else if (player_ui.tool == ui::PlayerTool::Inspect && world_selection.validate(parcel_buildings, road_source, rail_network)) {
                    const auto selection = world_selection.current();
                    if (selection.kind == ui::SelectionKind::Road) {
                        if (const auto* segment = road_source.find_segment(selection.id)) {
                            double length = 0.0;
                            const auto* from = road_source.find_node(segment->from_node); const auto* to = road_source.find_node(segment->to_node);
                            if (from != nullptr && to != nullptr) length = transport::polyline_length(transport::segment_centerline(*segment, from->position, to->position));
                            const auto stats = routing.segment_statistics(selection.id);
                            const auto model = ui::inspect_road(*segment, length, stats.combined_flow, 0.0, stats.combined_vc);
                            management_title = model.title; management_storage = model.rows;
                            for (const auto& reason : model.reasons) management_row("WHY", reason.cause + " / " + reason.action);
                        }
                    } else if (selection.kind == ui::SelectionKind::Building) {
                        if (const auto* entity = parcel_buildings.find(building::BuildingReference{selection.id, selection.generation})) {
                            const auto* parcel = parcel_buildings.find(entity->parcel);
                            const auto* environment = parcel != nullptr && parcel->chunk_index < parcel_development_inputs.size() ? &parcel_development_inputs[parcel->chunk_index] : nullptr;
                            const auto model = ui::inspect_building(*entity, parcel, environment); management_title = model.title; management_storage = model.rows;
                            for (const auto& reason : model.reasons) management_row("WHY", reason.cause + " / " + reason.action);
                        }
                    } else if (selection.kind == ui::SelectionKind::Parcel) {
                        if (const auto* parcel = parcel_buildings.find(building::ParcelReference{selection.id, selection.generation})) {
                            const auto model = ui::inspect_parcel(*parcel); management_title = model.title; management_storage = model.rows;
                            for (const auto& reason : model.reasons) management_row("WHY", reason.cause + " / " + reason.action);
                        }
                    } else if (selection.kind == ui::SelectionKind::Station) {
                        const auto station = std::find_if(rail_network.stations().begin(), rail_network.stations().end(), [&](const auto& value) { return value.id == selection.id; });
                        if (station != rail_network.stations().end()) { const auto model = ui::inspect_station(*station, rail_network.services()); management_title = model.title; management_storage = model.rows; for (const auto& reason : model.reasons) management_row("WHY", reason.cause + " / " + reason.action); }
                    } else if (selection.kind == ui::SelectionKind::Depot) {
                        const auto depot = std::find_if(rail_network.depots().begin(), rail_network.depots().end(), [&](const auto& value) { return value.id == selection.id; });
                        if (depot != rail_network.depots().end()) { const auto model = ui::inspect_depot(*depot, rail_network.services()); management_title = model.title; management_storage = model.rows; }
                    } else if (selection.kind == ui::SelectionKind::Civic) {
                        const auto* facility = visual_civic.find_facility(selection.id);
                        if (facility != nullptr) {
                            management_title = "CIVIC FACILITY " + std::to_string(facility->id);
                            management_row("Service", facility->service == civic::CivicServiceType::Fire ? "Fire" : facility->service == civic::CivicServiceType::Police ? "Police" : facility->service == civic::CivicServiceType::Healthcare ? "Healthcare" : "Education");
                            management_row("Capacity", ui::format_compact_number(facility->capacity)); management_row("Enabled", facility->enabled ? "Yes" : "No");
                            const auto& summary = visual_civic.services()[static_cast<std::size_t>(facility->service)];
                            management_row("Delivered / unmet", ui::format_compact_number(summary.total_delivered) + " / " + ui::format_compact_number(summary.total_unmet));
                            management_row("Coverage", ui::format_precise_number(summary.mean_coverage_ratio * 100.0, 1U) + "%");
                        }
                    } else if (selection.kind == ui::SelectionKind::Utility) {
                        management_title = "UTILITY NODE " + std::to_string(selection.id);
                        management_row("Water service", ui::format_compact_number(water_network.metrics().delivered) + " / " + ui::format_compact_number(water_network.metrics().total_demand));
                        management_row("Sewage treatment", ui::format_compact_number(sewage_network.metrics().treated) + " / " + ui::format_compact_number(sewage_network.metrics().generated));
                        management_row("Power service", ui::format_compact_number(power_network.metrics().delivered) + " / " + ui::format_compact_number(power_network.metrics().total_demand));
                    } else if (selection.kind == ui::SelectionKind::Municipality) {
                        management_title = "MUNICIPALITY " + std::to_string(selection.id);
                        const auto aggregates = parcel_buildings.municipality_aggregates();
                        const auto aggregate = std::find_if(aggregates.begin(), aggregates.end(), [&](const auto& value) { return value.municipality == selection.id; });
                        if (aggregate != aggregates.end()) {
                            management_row("Buildings", ui::format_compact_number(static_cast<double>(aggregate->building_count)));
                            management_row("Vacancy", ui::format_precise_number(aggregate->vacancy * 100.0, 1U) + "%");
                            management_row("Development activity", ui::format_precise_number(aggregate->development_activity * 100.0, 1U) + "%");
                        }
                    }
                }
                std::vector<ui::UiTextRow> management_rows;
                management_rows.reserve(management_storage.size());
                for (const auto& row : management_storage) management_rows.push_back({row.label, row.value});
                ui::DataMetric active_metric = ui::DataMetric::DevelopmentPressure;
                if (player_ui.active_option == ui::UiControlId::DataLandValue) active_metric = ui::DataMetric::LandValue;
                else if (player_ui.active_option == ui::UiControlId::DataTransportation) active_metric = ui::DataMetric::Congestion;
                else if (player_ui.active_option == ui::UiControlId::DataRail) active_metric = ui::DataMetric::RailRidership;
                else if (player_ui.active_option == ui::UiControlId::DataFreight) active_metric = ui::DataMetric::FreightBottleneck;
                else if (player_ui.active_option == ui::UiControlId::DataUtilities) active_metric = ui::DataMetric::PowerStress;
                else if (player_ui.active_option == ui::UiControlId::DataCivic) active_metric = ui::DataMetric::FireCoverage;
                else if (player_ui.active_option == ui::UiControlId::DataEconomy) active_metric = ui::DataMetric::Employment;
                const auto& data_definition = ui::data_view_definition(active_metric);
                const auto data_legend = ui::build_data_legend(data_definition);
                player_ui.feed_visible = !notification_feed.visible().empty() ||
                    !advisor_system.snapshot().messages.empty() || !city_news.snapshot().items.empty();
                std::vector<ui::UiFeedItem> city_feed_items;
                city_feed_items.reserve(notification_feed.visible().size() + advisor_system.snapshot().messages.size() +
                    city_news.snapshot().items.size());
                for (const auto& item : notification_feed.visible())
                    city_feed_items.push_back({item.message_key, "PLAYER ACTION", item.severity});
                for (const auto& item : advisor_system.snapshot().messages)
                    city_feed_items.push_back({item.headline, item.recommended_action, item.severity});
                for (const auto& item : city_news.snapshot().items)
                    city_feed_items.push_back({item.headline, item.summary, item.importance});
                std::stable_sort(city_feed_items.begin(), city_feed_items.end(), [](const auto& left, const auto& right) {
                    return static_cast<std::uint8_t>(left.severity) > static_cast<std::uint8_t>(right.severity);
                });

                ui::PlayerUiPresentation presentation{};
                presentation.hud = hud; presentation.notifications = notification_feed.visible(); presentation.feedback = feedback;
                presentation.city_name = game_session.rules().city_name;
                presentation.calendar_year = game_session.calendar().year;
                presentation.calendar_month = game_session.calendar().month;
                const auto clock = forced_time_of_day ? graphics::simulation_time_at_hour(*forced_time_of_day) :
                    graphics::simulation_time_at_hour(static_cast<float>(solar_clock.hour));
                presentation.clock_hour = clock.display_hour;
                presentation.clock_minute = clock.minute;
                presentation.day_phase = graphics::day_phase_name_ja(clock.phase);
                renderer.set_time_of_day(clock.hour);
                presentation.demand_values = city_demand;
                presentation.city_feed = city_feed_items;
                presentation.city_status = city_status;
                presentation.city_status_count = static_cast<std::uint8_t>(presentation.city_status.size());
                presentation.perf.visible = false;
                presentation.perf.fps = frame_delta > 0.0 ? 1.0 / frame_delta : 0.0;
                presentation.perf.cpu_ms = renderer.frame_metrics().cpu_submission_ms;
                presentation.perf.gpu_ms = renderer.frame_metrics().gpu_frame_ms;
                presentation.perf.simulation_ms = last_simulation_ms;
                presentation.perf.draw_calls = renderer.frame_metrics().scene_draw_calls;
                presentation.perf.triangles = renderer.frame_metrics().scene_triangles;
                presentation.perf.instances = renderer.frame_metrics().instances;
                presentation.perf.resident_instances = renderer.frame_metrics().resident_instances;
                presentation.perf.instance_draws = renderer.frame_metrics().instance_draws;
                presentation.perf.culled_instances = renderer.frame_metrics().culled_buildings;
                presentation.perf.upload_bytes = renderer.frame_metrics().last_upload_bytes;
                presentation.perf.visible_terrain_pages = renderer.frame_metrics().visible_terrain_pages;
                presentation.perf.visible_road_pages = renderer.frame_metrics().visible_pages;
                presentation.perf.visible_building_pages = renderer.frame_metrics().visible_building_pages;
                const double hud_aspect = window.height() == 0U ? 1.0 :
                    static_cast<double>(window.width()) / static_cast<double>(window.height());
                const auto hud_band = graphics::metro_zoom_band(camera.world_height, hud_aspect);
                presentation.perf.zoom_band = hud_band == graphics::MetroZoomBand::Metropolitan ?
                    "METROPOLITAN" : graphics::metro_zoom_band_name(hud_band);
                presentation.perf.visible_width_km = graphics::visible_world_width(camera.world_height, hud_aspect) / 1000.0;
                presentation.perf.world_height = camera.world_height;
                presentation.perf.camera_distance = camera.distance;
                presentation.perf.target_height = camera.target_height;
                presentation.perf.zoom_factor = 16.0 / std::max(1.0e-6, camera.world_height);
                const auto camera_eye = camera.eye_position();
                presentation.perf.camera_x = camera_eye[0];
                presentation.perf.camera_y = camera_eye[1];
                presentation.perf.camera_z = camera_eye[2];
                presentation.perf.target_x = camera.center_x;
                presentation.perf.target_z = camera.center_y;
                presentation.estimated_cost = preview_cost;
                presentation.preview_active = road_tool.placing() || civic_placement_mode || utility_facility_mode;
                presentation.preview_valid = road_tool.placing() ? road_preview_state.valid :
                    utility_facility_mode ? utility_facility_preview.valid :
                    !civic_placement_mode || civic_placement_preview.valid;
                presentation.management_title = management_title; presentation.management_rows = management_rows;
                presentation.build_version = shipping::build_version;
                presentation.product_label = shipping::edition_label(
#ifdef METROPLEX_DEMO_BUILD
                    shipping::ProductEdition::Demo
#else
                    shipping::ProductEdition::Full
#endif
                );
                presentation.tutorial = tutorial_snapshot;
                presentation.context_panel_visible = !render_benchmark;
                presentation.legend_title = data_definition.title_key; presentation.legend_value_count = data_legend.tick_count;
                presentation.graph_values = management_graph;
                for (std::size_t index = 0U; index < data_legend.tick_count; ++index) presentation.legend_values[index] = data_legend.ticks[index].value;
                if (render_benchmark && benchmark_game_started &&
                    benchmark_frame_scenario_time >= benchmark_camera_warmup_seconds &&
                    benchmark_frame_scenario_time < benchmark_camera_end_seconds) {
                    const double within = std::fmod(
                        benchmark_frame_scenario_time - benchmark_camera_warmup_seconds,
                        benchmark_band_segment_seconds);
                    if (within >= 7.5) {
                        const auto capture_band = graphics::metro_zoom_band(camera.world_height, hud_aspect);
                        benchmark_capture_band = capture_band == graphics::MetroZoomBand::Metropolitan ?
                            "METROPOLITAN" : std::string(graphics::metro_zoom_band_name(capture_band));
                        const auto screenshot_key = benchmark_capture_band + "_stopped";
                        if (!benchmark_screenshots.contains(screenshot_key)) {
                            benchmark_capture_path = benchmark_output_dir / ("render_benchmark_" + screenshot_key + ".bmp");
                            benchmark_capture_hud_draw_calls = renderer.frame_metrics().scene_draw_calls;
                            benchmark_capture_hud_triangles = renderer.frame_metrics().scene_triangles;
                        } else {
                            benchmark_capture_band.clear();
                        }
                    }
                }
                const auto ui_refresh_due = benchmark_capture_path.has_value() ||
                    !ui_icon_capture_path.empty() ||
                    ui_hover_changed ||
                    last_ui_build_time == std::chrono::steady_clock::time_point::min() ||
                    std::chrono::duration<double>(frame_time - last_ui_build_time).count() >= 1.0 / 20.0;
                if (ui_refresh_due) {
                    const auto ui_build_started = std::chrono::steady_clock::now();
                    if (building_visual_capture || japan_night_showcase || playable_city_capture) {
                        renderer.set_player_ui_mesh({});
                    } else {
                        if (!native_player_ui_visible)
                            renderer.set_player_ui_mesh({});
                        else
                            renderer.set_player_ui_mesh(ui::build_player_ui_mesh(
                                window.width(), window.height(), player_ui, presentation));
                    }
                    benchmark_ui_build_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - ui_build_started).count();
                    last_ui_build_time = frame_time;
                }
                if (terrain_upload_required) { renderer.update_terrain_pages(terrain_cache.pages()); terrain_upload_required = false; }
                if (water_upload_required) { renderer.update_water_pages(water_cache.pages()); water_upload_required = false; }
                if (geometry_dirty) {
                    const auto road_geometry_hash = road_source.state_hash();
                    if (road_geometry_hash != terrain_cutout_source_hash) {
                        refresh_terrain_visual(camera.world_height, 0U);
                        if (terrain_cache.metrics().pages_created != 0U ||
                            terrain_cache.metrics().pages_updated != 0U ||
                            terrain_cache.metrics().gpu_upload_bytes != 0U)
                            terrain_upload_required = true;
                        terrain_cutout_source_hash = road_geometry_hash;
                    }
                    const auto& update = road_cache.rebuild_geometry(road_source);
                    road_visual_snapshot = graphics::build_road_visual_snapshot(road_source, road_visual_registry,
                        road_cache.page_size(), {camera.center_x, camera.center_y}, camera.distance);
                    core::log_format(core::LogLevel::Info, "Road render update: {} dirty segments, {} pages, {:.3f} ms, {} upload bytes",
                        update.dirty_segments, update.rebuilt_pages, update.total_update_ms, update.geometry_upload_bytes);
                    core::log_format(core::LogLevel::Info, "Road visual snapshot: {} nodes, {} segments, hash {:016x}, {} bytes",
                        road_visual_snapshot.nodes.size(), road_visual_snapshot.segments.size(), road_visual_snapshot.state_hash(), road_visual_snapshot.memory_bytes());
                    if (!pending_traffic_invalidation.empty()) {
                        road_cache.invalidate_traffic(pending_traffic_invalidation);
                        pending_traffic_invalidation.clear();
                    }
                    page_upload_required = true;
                    geometry_dirty = false;
                }
                const auto run_render_prewarm = [&] {
                const auto upload_desired_road_lod =
                    graphics::corridor_render_lod_for_camera(camera.world_height, active_road_lod);
                std::size_t prewarm_upload_budget = 4U * 1024U * 1024U;
                auto staging_road_lod = upload_desired_road_lod;
                if (!megacity_road_lod_profile && staging_road_lod == active_road_lod) {
                    const auto anticipated = active_road_lod == graphics::CorridorRenderLod::Near ?
                        graphics::CorridorRenderLod::Medium :
                        active_road_lod == graphics::CorridorRenderLod::Medium ?
                            graphics::CorridorRenderLod::Far : graphics::CorridorRenderLod::Medium;
                    if (ready_road_lods[road_lod_index(anticipated)] != nullptr)
                        staging_road_lod = anticipated;
                }
                if (staging_road_lod != active_road_lod) {
                    const auto target_index = road_lod_index(staging_road_lod);
                    auto& target = ready_road_lods[target_index];
                    if (target != nullptr && target->pages().empty() &&
                        staging_road_lod == upload_desired_road_lod) {
                        auto retired = std::make_shared<graphics::RoadRenderPageCache>(
                            std::move(road_cache));
                        road_cache = std::move(*target);
                        target.reset();
                        renderer.reset_road_lod(upload_desired_road_lod);
                        active_road_lod = upload_desired_road_lod;
                        ready_road_lod_gpu[target_index] = false;
                        page_upload_required = false;
                        road_lod_prewarm_jobs.submit([retired = std::move(retired)] {});
                        core::log_format(core::LogLevel::Info,
                            "Empty road network LOD {} activated without GPU staging",
                            static_cast<unsigned>(active_road_lod));
                    }
                    if (target != nullptr &&
                        renderer.frame_serial() >= road_lod_retry_after_frame[target_index]) {
                        target->set_selected(selected);
                        (void)target->set_traffic_visible(
                            transport_view && transport_view_mode >= 4U);
                        (void)target->update_traffic(routing.all_segment_statistics());
                        std::size_t road_prewarm_upload_bytes = 0U;
                        bool road_capacity_rejected = false;
                        ready_road_lod_gpu[target_index] = renderer.stage_road_lod(
                            staging_road_lod, target->pages(), prewarm_upload_budget,
                            &road_prewarm_upload_bytes, &road_capacity_rejected);
                        prewarm_upload_budget -= std::min(
                            prewarm_upload_budget, road_prewarm_upload_bytes);
                        if (road_capacity_rejected) {
                            ++road_lod_capacity_rejections[target_index];
                            road_lod_retry_after_frame[target_index] = renderer.frame_serial() + 120U;
                            const auto rejection_limit = megacity_road_lod_profile ? 1U : 3U;
                            core::log_format(core::LogLevel::Warning,
                                "Road LOD prewarm rejected by 512 MiB cap (LOD {}, attempt {}, total rejections {}); old LOD remains active",
                                static_cast<unsigned>(staging_road_lod),
                                road_lod_capacity_rejections[target_index],
                                renderer.prewarm_capacity_rejections());
                            if (road_lod_capacity_rejections[target_index] >= rejection_limit) {
                                road_lod_suppressed_signatures[target_index] = road_lod_signature;
                                target.reset();
                                road_lod_capacity_rejections[target_index] = 0U;
                                core::log_format(core::LogLevel::Warning,
                                    "Road LOD {} suppressed until road content changes",
                                    static_cast<unsigned>(staging_road_lod));
                            }
                        }
                        if (staging_road_lod == upload_desired_road_lod &&
                            target != nullptr && ready_road_lod_gpu[target_index]) {
                            const auto activation_started = std::chrono::steady_clock::now();
                            auto retired = std::make_shared<graphics::RoadRenderPageCache>(std::move(road_cache));
                            road_cache = std::move(*target);
                            target.reset();
                            if (!renderer.activate_staged_road_lod(upload_desired_road_lod)) {
                                throw std::runtime_error("completed road LOD GPU set could not be activated");
                            }
                            active_road_lod = upload_desired_road_lod;
                            ready_road_lod_gpu[target_index] = false;
                            // Destruction of the previous LOD can release hundreds of
                            // megabytes of vector storage. Retire it on the same serial
                            // worker after generation instead of charging the switch frame.
                            road_lod_prewarm_jobs.submit([retired = std::move(retired)] {});
                            page_upload_required = false;
                            core::log_format(core::LogLevel::Info,
                                "Road LOD activation {} completed in {:.3f} ms",
                                static_cast<unsigned>(active_road_lod),
                                std::chrono::duration<double, std::milli>(
                                    std::chrono::steady_clock::now() - activation_started).count());
                        }
                    }
                }
                if (!smoke_test && prewarm_upload_budget != 0U) {
                    for (std::size_t index = 0U; index < ready_metro_overviews.size(); ++index) {
                        if (ready_metro_overview_gpu[index] ||
                            ready_metro_overviews[index] == nullptr ||
                            metro_overview_suppressed_hashes[index] ==
                                ready_metro_overview_hashes[index] ||
                            renderer.frame_serial() < metro_overview_retry_after_frame[index]) continue;
                        bool overview_capacity_rejected = false;
                        bool overview_oversized = false;
                        if (renderer.stage_metro_overview(*ready_metro_overviews[index],
                            prewarm_upload_budget, &overview_capacity_rejected,
                            &overview_oversized)) {
                            ready_metro_overview_gpu.fill(false);
                            ready_metro_overview_gpu[index] = true;
                            staged_metro_overview_owner = index;
                            staged_metro_overview_request_hash = ready_metro_overview_hashes[index];
                            staged_metro_overview_content_hash =
                                ready_metro_overviews[index]->content_hash;
                        } else if (overview_oversized) {
                            metro_overview_suppressed_hashes[index] =
                                ready_metro_overview_hashes[index];
                            core::log_format(core::LogLevel::Warning,
                                "Metro overview {} exceeds the 4 MiB staged upload budget; old overview remains active until content changes",
                                ready_metro_overview_hashes[index]);
                        } else if (overview_capacity_rejected) {
                            ++metro_overview_capacity_rejections[index];
                            metro_overview_retry_after_frame[index] = renderer.frame_serial() + 120U;
                            core::log_format(core::LogLevel::Warning,
                                "Metro overview prewarm rejected by 512 MiB cap (attempt {}, total rejections {}); old overview remains active, retry in 120 frames",
                                metro_overview_capacity_rejections[index],
                                renderer.prewarm_capacity_rejections());
                            if (metro_overview_capacity_rejections[index] >= 3U) {
                                metro_overview_suppressed_hashes[index] =
                                    ready_metro_overview_hashes[index];
                                metro_overview_capacity_rejections[index] = 0U;
                                core::log_format(core::LogLevel::Warning,
                                    "Metro overview {} remains on the old render after repeated capacity rejection; retry waits for content change",
                                    ready_metro_overview_hashes[index]);
                            }
                        }
                        break;
                    }
                }
                };
                if (page_upload_required) { renderer.update_road_pages(road_cache.pages()); page_upload_required = false; }
                if (building_upload_required) {
                    renderer.update_building_pages(parcel_visual_pages, building_projection.assets());
                    building_upload_required = false;
                }
                if (authored_building_upload_required) {
                    renderer.set_authored_building_mesh(authored_building_mesh);
                    authored_building_upload_required = false;
                }
                if (preview_upload_required) {
                    if (building_visual_capture || japan_night_showcase || playable_city_capture) {
                        renderer.set_preview_mesh({});
                    } else if (terrain_tool_mode != TerrainToolMode::None) {
                        renderer.set_preview_mesh(terrain_brush_mesh(terrain_heightfield,
                            current_terrain_brush, terrain_tool_mode, terrain_slope_start.has_value()));
                    } else if (player_ui.category == ui::BuildCategory::Data && player_ui.active_option == ui::UiControlId::DataUtilities) {
                        renderer.set_preview_mesh(utility_overlay_mesh(utility_world.chunks(), utility_loop.services(), power_loop.services(), &terrain_heightfield));
                    } else if (player_ui.category == ui::BuildCategory::Data && player_ui.active_option == ui::UiControlId::DataEconomy) {
                        renderer.set_preview_mesh(economy_overlay_mesh(utility_world.chunks(), visual_economy.chunks(), &terrain_heightfield));
                    } else if (development_view) {
                        renderer.set_preview_mesh(development_overlay_mesh(utility_world.chunks(), visual_development.units(), visual_development.buildings(), development_view_mode, &terrain_heightfield));
                    } else if (property_view) {
                        renderer.set_preview_mesh(property_overlay_mesh(utility_world.chunks(), visual_land_use.chunks(), property_view_mode, &terrain_heightfield));
                    } else if (migration_view) {
                        renderer.set_preview_mesh(migration_overlay_mesh(utility_world.chunks(), visual_migration.states(), visual_migration.residential_inputs(), migration_view_mode, &terrain_heightfield));
                    } else if (housing_view) {
                        renderer.set_preview_mesh(housing_overlay_mesh(utility_world.chunks(), visual_housing.chunks(), housing_view_mode, &terrain_heightfield));
                    } else if (outcome_view) {
                        renderer.set_preview_mesh(outcome_overlay_mesh(utility_world.chunks(), visual_outcomes.chunks(), outcome_health_view, &terrain_heightfield));
                    } else if (utility_facility_mode) {
                        auto facility_preview = utility_facility_model_preview(
                            utility_facility_preview, *utility_facility_mode);
                        renderer.set_preview_mesh(std::move(facility_preview));
                    } else if (civic_placement_mode) {
                        renderer.set_preview_mesh(placement_preview_mesh(civic_placement_preview, &terrain_heightfield));
                    } else if (civic_view) {
                        renderer.set_preview_mesh(civic_overlay_mesh(utility_world.chunks(), visual_civic.chunks(), civic_service, &terrain_heightfield));
                    } else if (land_value_view) {
                        renderer.set_preview_mesh(land_value_overlay_mesh(utility_world.chunks(), visual_land_value.chunks(), land_value_use, &terrain_heightfield));
                    } else if (zoning_view) {
                        const auto preview = zoning_tool.preview();
                        const auto& available_grid = ensure_complete_zoning_grid();
                        std::vector<land_use::ZoningRect> hover_cells;
                        if (zoning_mode && !zoning_tool.active() && !available_grid.empty()) {
                            land_use::ZoningPlacementTool hover_tool;
                            hover_tool.set_alignment_mode(zoning_tool.alignment_mode());
                            hover_tool.set_mode(zoning_tool.mode());
                            hover_tool.set_cell_size(1.0);
                            hover_tool.begin(cursor.x, cursor.y);
                            hover_tool.set_grid_cells(available_grid);
                            hover_cells = hover_tool.preview().cells;
                        }
                        const auto preview_cells = zoning_mode ?
                            (zoning_tool.active() ? std::span<const land_use::ZoningRect>{preview.cells} :
                                std::span<const land_use::ZoningRect>{hover_cells}) :
                            std::span<const land_use::ZoningRect>{};
                        auto zoning_mesh = zoning_overlay_mesh(zoning.designations(), available_grid,
                            preview_cells, zoning_erase ? land_use::ZoningDesignationType::NoDevelopment : zoning_type,
                            zoning_density, zoning_tool.alignment_mode() == land_use::ZoningAlignmentMode::Grid,
                            camera.world_height >= 140.0 ? 4.0 : camera.world_height >= 55.0 ? 2.0 : 1.0,
                            &terrain_heightfield);
                        renderer.set_preview_mesh(std::move(zoning_mesh));
                    } else if (transport_view) {
                        renderer.set_preview_mesh(transport_overlay_mesh(utility_world.chunks(), visual_transport.chunks(), transport_view_mode, &terrain_heightfield));
                    } else if (goods_view) {
                        renderer.set_preview_mesh(goods_overlay_mesh(utility_world.chunks(), visual_goods.chunks(), goods_view_mode, &terrain_heightfield));
                    } else if (player_ui.category == ui::BuildCategory::Rail &&
                        player_ui.tool == ui::PlayerTool::Rail &&
                        (player_ui.active_option == ui::UiControlId::RailTrack ||
                         player_ui.active_option == ui::UiControlId::RailTrackSingle ||
                         player_ui.active_option == ui::UiControlId::RailTrackDouble ||
                         player_ui.active_option == ui::UiControlId::RailTrackElevated ||
                         player_ui.active_option == ui::UiControlId::RailTrackUnderground) &&
                        rail_pending_start.has_value()) {
                        const auto preview_elevation = player_ui.active_option == ui::UiControlId::RailTrackElevated ?
                            rail::RailElevationMode::Elevated : player_ui.active_option == ui::UiControlId::RailTrackUnderground ?
                            rail::RailElevationMode::Underground : rail::RailElevationMode::Surface;
                        const auto build_preview_path = [&](std::span<const RailWorldPoint> path,
                            bool double_track) {
                            std::vector<double> preview_x;
                            std::vector<double> preview_z;
                            preview_x.reserve(path.size());
                            preview_z.reserve(path.size());
                            for (const auto& point : path) {
                                preview_x.push_back(point.x);
                                preview_z.push_back(point.y);
                            }
                            return graphics::build_rail_preview_mesh(preview_x, preview_z,
                                double_track, preview_elevation, &terrain_heightfield);
                        };
                        const bool preview_double_track =
                            player_ui.active_option == ui::UiControlId::RailTrackDouble &&
                            !rail_current_path_single_approach &&
                            !rail_current_path_has_station_pair;
                        auto rail_preview = build_preview_path(rail_current_path, preview_double_track);
                        if (rail_current_path_has_station_pair) {
                            // The primary path already sits on a real station
                            // rail. Render each member independently instead
                            // of offsetting that rail away from its port.
                            const auto paired_preview = build_preview_path(rail_current_paired_path, false);
                            (void)append_rail_preview_mesh(rail_preview, paired_preview);
                        }
                        // Preview feedback uses a high-contrast tint only; permanent
                        // rail materials remain untouched after the atomic build.
                        const std::array<float, 4> preview_color =
                            !construction_anarchy && !rail_current_path_valid ?
                            std::array<float, 4>{1.0F, 0.28F, 0.34F, 0.94F} :
                            (rail_cursor_snap || rail_pending_start_snap ?
                                std::array<float, 4>{0.32F, 0.96F, 0.55F, 0.94F} :
                                std::array<float, 4>{0.24F, 0.80F, 1.0F, 0.90F});
                        for (auto& vertex : rail_preview.vertices) {
                            vertex.color[0] = preview_color[0];
                            vertex.color[1] = preview_color[1];
                            vertex.color[2] = preview_color[2];
                            vertex.color[3] = preview_color[3];
                        }
                        renderer.set_preview_mesh(std::move(rail_preview));
                    } else if (player_ui.category == ui::BuildCategory::Rail &&
                        player_ui.tool == ui::PlayerTool::Rail &&
                        (player_ui.active_option == ui::UiControlId::RailService ||
                         player_ui.active_option == ui::UiControlId::RailServiceRapid) &&
                        rail_line_builder.active()) {
                        const auto* draft = rail_line_builder.draft();
                        std::vector<rail::RailServiceStop> stops;
                        std::vector<rail::RailEdgeId> route;
                        if (draft != nullptr) {
                            stops.reserve(draft->stops.size() + 1U);
                            stops.insert(stops.end(), draft->stops.begin(), draft->stops.end());
                            for (const auto& leg : draft->legs)
                                route.insert(route.end(), leg.route_edges.begin(), leg.route_edges.end());
                        }
                        std::optional<rail::RailSnapTarget> hovered_stop;
                        constexpr std::array rail_stop_modes{rail::RailElevationMode::Surface,
                            rail::RailElevationMode::Elevated, rail::RailElevationMode::Underground};
                        for (const auto mode : rail_stop_modes) {
                            const auto candidate = rail_network.find_snap_target({cursor.x, cursor.y, 2.2,
                                mode, false, false, true});
                            if (!candidate || candidate->kind != rail::RailSnapKind::StationStop) continue;
                            if (!hovered_stop || candidate->distance < hovered_stop->distance - 1.0e-9 ||
                                (std::abs(candidate->distance - hovered_stop->distance) <= 1.0e-9 &&
                                    std::tie(candidate->station_id, candidate->track_index) <
                                    std::tie(hovered_stop->station_id, hovered_stop->track_index))) {
                                hovered_stop = candidate;
                            }
                        }
                        if (hovered_stop && !stops.empty()) {
                            const auto physical_stop = rail_network.station_stop(hovered_stop->station_id,
                                hovered_stop->track_index);
                            if (physical_stop && physical_stop->node_id == hovered_stop->node_id) {
                                rail::RailServiceStop hover_stop{};
                                hover_stop.station_id = physical_stop->station_id;
                                hover_stop.stop_node_id = physical_stop->node_id;
                                hover_stop.track_index = physical_stop->track_index;
                                if (!(hover_stop == stops.back())) {
                                    const auto hover_route = rail_network.route_between_stops(stops.back(), hover_stop);
                                    if (!hover_route.empty()) {
                                        route.insert(route.end(), hover_route.begin(), hover_route.end());
                                        stops.push_back(hover_stop);
                                    }
                                }
                            }
                        }
                        const std::array<float, 4> route_color =
                            player_ui.active_option == ui::UiControlId::RailServiceRapid ?
                                std::array<float, 4>{1.0F, 0.55F, 0.16F, 1.0F} :
                                std::array<float, 4>{0.15F, 0.78F, 1.0F, 1.0F};
                        auto service_preview = graphics::build_rail_service_preview_mesh(
                            rail_network, route, stops, route_color, &terrain_heightfield);
                        renderer.set_preview_mesh(service_preview);
                    } else {
                        auto road_mesh = graphics::RoadRenderMesh{};
                        if (road_tool.placing() && !road_grid_preview_states.empty()) {
                            for (const auto& grid_preview : road_grid_preview_states) {
                                const auto part = preview_mesh(grid_preview, &terrain_heightfield,
                                    selected_corridor_runtime(), &road_tool.snap_settings());
                                if (!append_rail_preview_mesh(road_mesh, part)) break;
                            }
                        } else if (road_tool.placing()) {
                            road_mesh = preview_mesh(road_preview_state, &terrain_heightfield,
                                selected_corridor_runtime(), &road_tool.snap_settings());
                        }
                        if (road_pointer_active) {
                            auto cursor_elevation = cursor_surface_elevation + road_height_offset;
                            const auto cursor_request = road_tool.preview_request();
                            if (road_tool.placing() && cursor_request.elevation_mode ==
                                transport::RoadElevationMode::Fixed) {
                                constexpr double grade_separated_lift = 0.18;
                                cursor_elevation = (cursor_request.linear_vertical_profile ?
                                    cursor_request.fixed_elevation_end : cursor_request.fixed_elevation) +
                                    grade_separated_lift;
                            }
                            append_road_cursor(road_mesh, cursor, cursor_elevation,
                                std::clamp(camera.world_height * 0.012, 0.72, 4.0),
                                cursor_on_road_surface, !road_tool.placing() || road_preview_state.valid);
                        }
                        if (!road_tool.placing() && !road_pointer_active &&
                            (!asset_builder.placed_mesh.vertices.empty() || asset_builder.open)) {
                            auto asset_mesh = graphics::RoadRenderMesh{};
                            (void)append_asset_mesh(asset_mesh, asset_builder.placed_mesh);
                            if (asset_builder.open)
                                (void)append_asset_mesh(asset_mesh, asset_builder.preview_mesh);
                            renderer.set_preview_mesh(asset_mesh);
                        } else {
                            renderer.set_preview_mesh(road_mesh);
                        }
                    }
                    preview_upload_required = false;
                }
                // Prewarm only after every normal terrain/water/road/building/preview
                // upload for this frame, so its strict capacity projection sees
                // all newly allocated DEFAULT destinations and pending copies.
                if (smoke_test && rendered_frames == 0U) {
                    std::size_t empty_upload_bytes = 0U;
                    bool empty_capacity_rejected = false;
                    smoke_empty_road_lod_verified = !renderer.stage_road_lod(
                        graphics::CorridorRenderLod::Medium, {}, 4U * 1024U * 1024U,
                        &empty_upload_bytes, &empty_capacity_rejected) &&
                        empty_upload_bytes == 0U && !empty_capacity_rejected;
                    const auto diagnostic_bytes =
                        smoke_metro_overview.terrain.vertices.size() * sizeof(graphics::TerrainRenderVertex) +
                        smoke_metro_overview.terrain.indices.size() * sizeof(std::uint32_t) +
                        smoke_metro_overview.terrain_visual.size() +
                        smoke_metro_overview.overlay.vertices.size() * sizeof(graphics::RoadRenderVertex) +
                        smoke_metro_overview.overlay.indices.size() * sizeof(std::uint32_t) +
                        smoke_metro_overview.overlay.vertices.size();
                    bool capacity_rejected = false;
                    bool oversized = false;
                    const bool ready = renderer.stage_metro_overview(smoke_metro_overview,
                        diagnostic_bytes - 1U, &capacity_rejected, &oversized);
                    smoke_metro_oversized_verified = !ready && !capacity_rejected && oversized;
                } else if (smoke_test && !smoke_metro_cold_ready) {
                    bool capacity_rejected = false;
                    bool oversized = false;
                    ++smoke_metro_cold_attempts;
                    smoke_metro_cold_ready = renderer.stage_metro_overview(smoke_metro_overview,
                        4U * 1024U * 1024U, &capacity_rejected, &oversized);
                    if (capacity_rejected || oversized)
                        throw std::runtime_error("DX12 cold Metro staging diagnostic was unexpectedly rejected");
                }
                run_render_prewarm();
                const auto population = utility_world.total_population();
                const auto fiscal_stress = visual_finance.fiscal_stress_index();
                (void)audio_director.update({!game_active || player_ui.screen == ui::UiScreen::MainMenu,
                    player_ui.speed == ui::SimulationSpeed::Paused, population, fiscal_stress,
                    game_session.paused_for_critical() || fiscal_stress > 0.90}, utility_tick);
                audio_system.set_ambient_mix({std::clamp(static_cast<float>(population) / 25'000.0F, 0.0F, 1.0F),
                    std::clamp(static_cast<float>(current_parcel_development_pressure()), 0.0F, 1.0F),
                    terrain_config.fixture == terrain::TerrainFixture::Coastal ? 1.0F : 0.0F,
                    std::clamp(static_cast<float>(rail_network.services().size()) / 8.0F, 0.0F, 1.0F)});
                audio_system.update(utility_tick);
                if (benchmark_capture_path && !renderer.request_frame_capture(*benchmark_capture_path)) {
                    correctness_failed = true;
                    benchmark_capture_path.reset();
                    benchmark_capture_band.clear();
                }
                if (building_visual_capture &&
                    building_capture_index < building_capture_jobs.size() &&
                    rendered_frames >= building_capture_next_frame &&
                    !building_capture_requested) {
                    const auto& job = building_capture_jobs[building_capture_index];
                    forced_time_of_day = job.hour;
                    renderer.set_time_of_day(*forced_time_of_day);
                    const auto capture_path = building_visual_capture_dir / job.name;
                    if (!renderer.request_frame_capture(capture_path)) {
                        throw std::runtime_error("could not request building visual capture");
                    }
                    building_capture_requested = true;
                }
                if (japan_night_capture && rendered_frames >= 10U &&
                    !japan_capture_requested) {
                    if (!renderer.request_frame_capture(japan_capture_path)) {
                        throw std::runtime_error("could not request Japan night capture");
                    }
                    japan_capture_requested = true;
                }
                if (!ui_icon_capture_path.empty() && rendered_frames >= 8U &&
                    !ui_icon_capture_requested) {
                    if (!renderer.request_frame_capture(ui_icon_capture_path)) {
                        throw std::runtime_error("could not request UI icon showcase capture");
                    }
                    ui_icon_capture_requested = true;
                }
                if (playable_city_capture && rendered_frames >= 12U &&
                    !playable_city_capture_requested) {
                    if (!renderer.request_frame_capture(playable_city_capture_path)) {
                        throw std::runtime_error("could not request playable city capture");
                    }
                    playable_city_capture_requested = true;
                }
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                if (ui_screenshot_stage == UiScreenshotStage::AwaitingUi) {
                    if (std::chrono::duration<double>(frame_time -
                            ui_screenshot_armed_at).count() > 15.0) {
                        throw std::runtime_error(
                            "UI screenshot timed out while waiting for the Web UI");
                    }
                    if (web_ui_enabled && web_ui.ready() && web_ui.visible() &&
                        last_web_ui_snapshot != std::chrono::steady_clock::time_point::min()) {
                        ++ui_screenshot_ready_frames;
                        if (ui_screenshot_ready_frames >= 15U) {
                            ui_screenshot_city_frame = ui_screenshot_output;
                            ui_screenshot_city_frame += L".city.tmp.bmp";
                            ui_screenshot_ui_preview = ui_screenshot_output;
                            ui_screenshot_ui_preview += L".ui.tmp.png";
                            if (!renderer.request_frame_capture(
                                    ui_screenshot_city_frame)) {
                                throw std::runtime_error(
                                    "could not request the UI screenshot city frame");
                            }
                            ui_screenshot_stage =
                                UiScreenshotStage::AwaitingCityFrame;
                        }
                    }
                }
#endif
                renderer.render_frame();
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                if (ui_screenshot_stage == UiScreenshotStage::AwaitingCityFrame) {
                    if (const auto city_result = renderer.take_frame_capture_result()) {
                        if (!city_result->success)
                            throw std::runtime_error("UI screenshot city frame failed: " +
                                city_result->error);
                        if (!web_ui.request_preview_capture(
                                ui_screenshot_ui_preview)) {
                            const auto preview_result =
                                web_ui.take_preview_capture_result();
                            throw std::runtime_error(preview_result ?
                                "UI screenshot preview failed: " + preview_result->error :
                                "could not request the Web UI screenshot preview");
                        }
                        ui_screenshot_stage =
                            UiScreenshotStage::AwaitingUiPreview;
                    }
                }
                bool ui_screenshot_completed = false;
                if (ui_screenshot_stage == UiScreenshotStage::AwaitingUiPreview) {
                    if (const auto preview_result =
                            web_ui.take_preview_capture_result()) {
                        if (!preview_result->success)
                            throw std::runtime_error("UI screenshot preview failed: " +
                                preview_result->error);
                        const auto composite =
                            platform::windows::composite_ui_screenshot(
                                ui_screenshot_city_frame,
                                ui_screenshot_ui_preview,
                                ui_screenshot_output, 1920U, 1080U);
                        remove_ui_screenshot_temporary_files();
                        if (!composite.success)
                            throw std::runtime_error("UI screenshot composition failed: " +
                                composite.error);
                        core::log_format(core::LogLevel::Info,
                            "UI screenshot captured {} ({}x{}, hash {:016x})",
                            ui_screenshot_output.string(), composite.width,
                            composite.height, composite.pixel_hash);
                        ui_screenshot_stage = UiScreenshotStage::Idle;
                        ui_screenshot_ready_frames = 0U;
                        ui_screenshot_completed = true;
                    }
                }
                if (ui_screenshot_completed && ui_screenshot_exit_when_complete)
                    break;
#endif
                if (playable_city_capture_requested) {
                    const auto result = renderer.take_frame_capture_result();
                    if (!result) throw std::runtime_error(
                        "playable city capture returned no result");
                    if (!result->success) throw std::runtime_error(
                        "playable city capture failed: " + result->error);
                    if (result->non_ui_pixel_hash == 0U) throw std::runtime_error(
                        "playable city capture produced an empty image");
                    core::log_format(core::LogLevel::Info,
                        "Playable city captured {} ({}x{}, hash {:016x})",
                        playable_city_capture_path.string(), result->width, result->height,
                        result->non_ui_pixel_hash);
                    break;
                }
                if (japan_capture_requested) {
                    const auto result = renderer.take_frame_capture_result();
                    if (!result) throw std::runtime_error(
                        "Japan night capture returned no result");
                    if (!result->success) throw std::runtime_error(
                        "Japan night capture failed: " + result->error);
                    if (result->non_ui_pixel_hash == 0U) throw std::runtime_error(
                        "Japan night capture produced an empty image");
                    const auto manifest_path = japan_night_capture_dir /
                        "japan_night_capture.txt";
                    std::ofstream manifest(manifest_path, std::ios::trunc);
                    if (!manifest) throw std::runtime_error(
                        "could not write Japan night capture manifest");
                    manifest << "mode=japan-night-showcase\n"
                        << "file=" << japan_capture_path.filename().string() << "\n"
                        << "width=" << result->width << "\n"
                        << "height=" << result->height << "\n"
                        << "hour=0\n"
                        << "pixel_hash=" << std::format("{:016x}",
                            result->non_ui_pixel_hash) << "\n"
                        << "terrain_resolution=" << japan_terrain.width << "x" <<
                            japan_terrain.height << "\n"
                        << "terrain_source_zoom=" << japan_terrain.source_zoom << "\n"
                        << "land_samples=" << japan_showcase_metrics.land_samples << "\n"
                        << "light_points=" << japan_showcase_metrics.light_points << "\n"
                        << "source=Geospatial Information Authority of Japan elevation tiles\n"
                        << "attribution=Created by processing GSI Tiles (elevation tiles)\n";
                    core::log_format(core::LogLevel::Info,
                        "Japan night showcase captured {} ({}x{}, hash {:016x})",
                        japan_capture_path.string(), result->width, result->height,
                        result->non_ui_pixel_hash);
                    break;
                }
                if (building_capture_requested) {
                    const auto result = renderer.take_frame_capture_result();
                    if (!result) {
                        throw std::runtime_error("building visual capture returned no result");
                    }
                    if (!result->success) {
                        throw std::runtime_error("building visual capture failed: " + result->error);
                    }
                    building_capture_results[building_capture_index] = *result;
                    const auto& completed_job = building_capture_jobs[building_capture_index];
                    core::log_format(core::LogLevel::Info,
                        "Building visual captured {} at {:02.0f}:00 ({}x{}, hash {:016x})",
                        (building_visual_capture_dir / completed_job.name).string(),
                        completed_job.hour, result->width,
                        result->height, result->non_ui_pixel_hash);
                    ++building_capture_index;
                    building_capture_requested = false;
                    if (building_capture_index < building_capture_jobs.size()) {
                        const auto& next_job = building_capture_jobs[building_capture_index];
                        prepare_building_capture_job(next_job);
                        forced_time_of_day = next_job.hour;
                        building_capture_next_frame = rendered_frames + 4U;
                    } else {
                        for (std::size_t index = 0U;
                            index < building_capture_results.size(); ++index) {
                            if (building_capture_results[index].non_ui_pixel_hash == 0U) {
                                throw std::runtime_error(
                                    "building visual capture produced an empty image");
                            }
                        }
                        for (std::size_t pair = 0U; pair < 6U; ++pair) {
                            const auto midnight = pair * 2U;
                            const auto noon = midnight + 1U;
                            if (building_capture_results[midnight].non_ui_pixel_hash ==
                                building_capture_results[noon].non_ui_pixel_hash) {
                                throw std::runtime_error(
                                    "building visual day/night capture pair was identical");
                            }
                        }
                        const auto manifest_path = building_visual_capture_dir /
                            "building_visual_capture.txt";
                        std::ofstream manifest(manifest_path, std::ios::trunc);
                        if (!manifest) {
                            throw std::runtime_error(
                                "could not write building visual capture manifest");
                        }
                        manifest << "mode=building-visual-capture\n"
                            << "building_count=" << building_gallery_layout.building_count << "\n"
                            << "width=" << building_capture_results[0].width << "\n"
                            << "height=" << building_capture_results[0].height << "\n"
                            << "camera_yaw_degrees=45\n"
                            << "camera_pitch_degrees=45\n"
                            << "capture_count=" << building_capture_jobs.size() << "\n"
                            << "overview_midnight_file=" << building_capture_jobs[0].name << "\n"
                            << "overview_midnight_hour=0\n"
                            << "overview_midnight_hash=" << std::format("{:016x}",
                                building_capture_results[0].non_ui_pixel_hash) << "\n"
                            << "overview_noon_file=" << building_capture_jobs[1].name << "\n"
                            << "overview_noon_hour=12\n"
                            << "overview_noon_hash=" << std::format("{:016x}",
                                building_capture_results[1].non_ui_pixel_hash) << "\n"
                            << "detail_page_count=5\n";
                        const auto gallery_assets = growable_building_catalog.assets();
                        for (std::size_t page = 0U; page < 5U; ++page) {
                            const auto midnight = 2U + page * 2U;
                            const auto noon = midnight + 1U;
                            const auto& job = building_capture_jobs[midnight];
                            const auto prefix = std::format("page_{:02}", page + 1U);
                            manifest << prefix << "_first_asset=" << job.first_asset + 1U << "\n"
                                << prefix << "_building_count=" << job.building_count << "\n"
                                << prefix << "_assets=";
                            for (std::size_t local = 0U; local < job.building_count; ++local) {
                                if (local != 0U) manifest << '|';
                                manifest << gallery_assets[job.first_asset + local].document.name;
                            }
                            manifest << "\n"
                                << prefix << "_midnight_file=" << job.name << "\n"
                                << prefix << "_midnight_hash=" << std::format("{:016x}",
                                    building_capture_results[midnight].non_ui_pixel_hash) << "\n"
                                << prefix << "_noon_file=" << building_capture_jobs[noon].name << "\n"
                                << prefix << "_noon_hash=" << std::format("{:016x}",
                                    building_capture_results[noon].non_ui_pixel_hash) << "\n";
                        }
                        core::log_format(core::LogLevel::Info,
                            "Building visual capture completed: {}", manifest_path.string());
                        break;
                    }
                }
                if (ui_icon_capture_requested) {
                    const auto capture_result = renderer.take_frame_capture_result();
                    if (!capture_result) {
                        throw std::runtime_error("UI icon showcase capture returned no result");
                    }
                    if (!capture_result->success) {
                        throw std::runtime_error("UI icon showcase capture failed: " + capture_result->error);
                    }
                    const auto& metrics = renderer.frame_metrics();
                    core::log_format(core::LogLevel::Info,
                        "UI icon showcase captured {} ({}x{}, frame {}, UI build {:.3f} ms, UI GPU {:.3f} ms, {} draw calls, atlas {} bytes/{} pages, {} descriptors, {} texture switches)",
                        ui_icon_capture_path.string(), capture_result->width, capture_result->height,
                        capture_result->frame_serial, benchmark_ui_build_ms, metrics.ui_gpu_ms,
                        metrics.ui_draw_calls, metrics.ui_icon_atlas_bytes, metrics.ui_icon_atlas_pages,
                        metrics.ui_texture_descriptors,
                        metrics.ui_texture_switches);
                    break;
                }
                if (render_benchmark && benchmark_game_started) {
                    const auto rendered_residency = terrain_heightfield.residency_metrics();
                    if (benchmark_frame_scenario_time >= 0.0 && benchmark_first_valid_ground_frame < 0.0 && rendered_residency.resident_pages != 0U &&
                        terrain_heightfield.sample_height(camera.center_x, camera.center_y)) {
                        benchmark_first_valid_ground_frame = benchmark_game_start_seconds + benchmark_frame_scenario_time;
                    }
                    const double capture_time = benchmark_frame_scenario_time;
                    if (capture_time >= benchmark_camera_warmup_seconds &&
                        capture_time < benchmark_camera_end_seconds) {
                        const auto segment_index = static_cast<std::size_t>(
                            (capture_time - benchmark_camera_warmup_seconds) / benchmark_band_segment_seconds);
                        const double within = std::fmod(
                            capture_time - benchmark_camera_warmup_seconds,
                            benchmark_band_segment_seconds);
                        const auto band = graphics::metro_zoom_band(camera.world_height, static_cast<double>(window.width()) / static_cast<double>(window.height()));
                        const auto band_name = band == graphics::MetroZoomBand::Metropolitan ? std::string("METROPOLITAN") : std::string(graphics::metro_zoom_band_name(band));
                        const std::string phase = segment_index != 0U && within < 0.5 ?
                            "zoom_transition" : within < benchmark_camera_moving_seconds ? "moving" : "stopped";
                        const auto key_matches = [&band_name, &phase](const RenderBenchmarkSegment& value) { return value.band == band_name && value.phase == phase; };
                        auto iterator = std::find_if(render_benchmark_segments.begin(), render_benchmark_segments.end(), key_matches);
                        if (iterator == render_benchmark_segments.end()) {
                            render_benchmark_segments.push_back({band_name, phase, benchmark_game_start_seconds + capture_time, benchmark_game_start_seconds + capture_time, 0U, 0U, false, {}});
                            iterator = std::prev(render_benchmark_segments.end());
                        }
                        const auto& frame_metrics = renderer.frame_metrics();
                        iterator->final_draw_calls = frame_metrics.scene_draw_calls;
                        iterator->final_triangles = frame_metrics.scene_triangles;
                        std::size_t invalid_pages = 0U;
                        std::size_t nan_detections = 0U;
                        for (const auto* page : terrain_heightfield.resident_pages()) {
                            if (page == nullptr || !page->validate()) { ++invalid_pages; continue; }
                            nan_detections += static_cast<std::size_t>(std::count_if(page->heights.begin(), page->heights.end(),
                                [](float value) { return !std::isfinite(value); }));
                        }
                        const auto camera_position = camera.eye_position();
                        nan_detections += static_cast<std::size_t>(std::count_if(camera_position.begin(), camera_position.end(),
                            [](double value) { return !std::isfinite(value); }));
                        nan_detections += !std::isfinite(camera.center_x) || !std::isfinite(camera.center_y) ||
                            !std::isfinite(camera.target_height) || !std::isfinite(camera.world_height) ||
                            !std::isfinite(camera.distance) ? 1U : 0U;
                        const auto ground_footprint = graphics::metro_camera_ground_footprint(
                            camera, window.width(), window.height(), camera.target_height);
                        const double overview_margin = std::max(
                            graphics::metro_overview_extent(band) * 0.02, camera.world_height * 0.15);
                        const bool overview_covers_footprint = !graphics::metro_draw_overview(band) ||
                            (ground_footprint.valid && graphics::metro_overview_covers_footprint(
                                metro_overview.bounds, ground_footprint, overview_margin));
                        const std::size_t terrain_holes =
                            (frame_metrics.overview_terrain_draws + frame_metrics.detailed_terrain_draws == 0U ||
                                !overview_covers_footprint) ? 1U : 0U;
                        const std::size_t fallbacks = graphics::metro_draw_detailed_terrain(band) &&
                            frame_metrics.detailed_terrain_draws == 0U && frame_metrics.overview_terrain_draws != 0U ? 1U : 0U;
                        if (invalid_pages != 0U || nan_detections != 0U || terrain_holes != 0U) correctness_failed = true;
                        std::size_t pending_pages = 0U;
                        { std::scoped_lock lock(terrain_generation_mutex); pending_pages = terrain_pages_in_flight.size(); }
                        const auto& residency_metrics = terrain_heightfield.residency_metrics();
                        if (benchmark_first_valid_ground_frame < 0.0 && invalid_pages == 0U && nan_detections == 0U && residency_metrics.resident_pages != 0U && terrain_heightfield.sample_height(camera.center_x, camera.center_y)) benchmark_first_valid_ground_frame = benchmark_game_start_seconds + capture_time;
                        if (invalid_pages == 0U && nan_detections == 0U && pending_pages == 0U) ++benchmark_steady_frames; else benchmark_steady_frames = 0U;
                        if (benchmark_steady_ready < 0.0 && benchmark_steady_frames >= 30U) benchmark_steady_ready = benchmark_game_start_seconds + capture_time;
                        const auto lod_switch = (benchmark_last_lod_switches != 0U && benchmark_last_lod_switches != zoom_tile_size + zoom_visual_step) ? 1U : 0U;
                        benchmark_last_lod_switches = zoom_tile_size + zoom_visual_step;
                        // Treat the renderer's capture state as authoritative:
                        // the app-level path is only a scheduling request, while
                        // these flags prove that this frame allocated/read back
                        // a swapchain image.  Capture frames are never added to
                        // normal samples, percentile/max calculations, active
                        // train timing, or plateau/resource checks.
                        const bool capture_frame = frame_metrics.frame_capture_requested ||
                            frame_metrics.frame_capture_completed;
                        const bool benchmark_screenshot_frame = benchmark_capture_path.has_value();
                        const bool measure_this_frame = !capture_frame;
                        std::optional<std::string> benchmark_resource_trace;
                        // frame_delta belongs to the interval that ended at this
                        // loop's start. Measure the update + submission + Present
                        // that just completed so a transition spike is attributed
                        // to the band/phase which actually produced it.
                        const double measured_frame_seconds = std::max(1.0e-9,
                            std::chrono::duration<double>(
                                std::chrono::steady_clock::now() - frame_time).count());
                        if (capture_frame) {
                            render_benchmark_captures.push_back({
                                benchmark_game_start_seconds + capture_time,
                                measured_frame_seconds * 1000.0,
                                band_name,
                                phase,
                                frame_metrics.frame_capture_requested,
                                frame_metrics.frame_capture_completed,
                                frame_metrics.frame_capture_succeeded,
                                frame_metrics.frame_capture_readback_resources,
                                frame_metrics.frame_capture_readback_bytes,
                                frame_metrics.frame_capture_readback_creation_ms,
                                frame_metrics.frame_capture_fence_wait_ms,
                                frame_metrics.frame_capture_cpu_readback_ms,
                                frame_metrics.frame_capture_bmp_write_ms,
                                frame_metrics.frame_capture_total_ms});
                        }
                        if (measure_this_frame) {
                            RenderBenchmarkSample sample{};
                            sample.elapsed_seconds = benchmark_game_start_seconds + capture_time;
                            sample.frame_ms = measured_frame_seconds * 1000.0;
                            sample.fps = 1.0 / measured_frame_seconds;
                            sample.cpu_ms = frame_metrics.cpu_submission_ms; sample.gpu_ms = frame_metrics.gpu_frame_ms; sample.simulation_ms = last_simulation_ms;
                            sample.simulation_steps = frame_simulation_steps;
                            sample.simulation_diagnostics = frame_simulation_diagnostics;
                            sample.draw_calls = frame_metrics.scene_draw_calls; sample.triangles = frame_metrics.scene_triangles; sample.visible_terrain_pages = frame_metrics.visible_terrain_pages;
                            sample.resident_terrain_pages = residency_metrics.resident_pages; sample.pending_terrain_pages = pending_pages;
                            sample.generated = residency_metrics.pages_created; sample.rebuilt = frame_metrics.terrain_upload_pages; sample.uploaded = frame_metrics.terrain_upload_pages; sample.upload_bytes = frame_metrics.terrain_upload_bytes;
                            sample.visible_water_pages = frame_metrics.visible_water_pages; sample.resource_creations = frame_metrics.resource_creations;
                            sample.resource_creations_terrain = frame_metrics.resource_creations_terrain; sample.resource_creations_water = frame_metrics.resource_creations_water; sample.resource_creations_staging = frame_metrics.resource_creations_staging;
                            sample.resource_creations_ui = frame_metrics.resource_creations_ui; sample.resource_creations_screenshot = frame_metrics.resource_creations_screenshot; sample.resource_creations_other = frame_metrics.resource_creations_other;
                            sample.live_default_resources = frame_metrics.live_default_resources;
                            sample.retired_default_resources = frame_metrics.retired_default_resources;
                            sample.pooled_default_resources = frame_metrics.pooled_default_resources;
                            sample.pooled_upload_resources = frame_metrics.pooled_upload_resources;
                            sample.pending_upload_resources = frame_metrics.pending_upload_resources;
                            sample.in_flight_upload_resources = frame_metrics.in_flight_upload_resources;
                            sample.live_default_bytes = frame_metrics.live_default_bytes;
                            sample.retired_default_bytes = frame_metrics.retired_default_bytes;
                            sample.pooled_default_bytes = frame_metrics.pooled_default_bytes;
                            sample.pooled_upload_bytes = frame_metrics.pooled_upload_bytes;
                            sample.pending_upload_bytes = frame_metrics.pending_upload_bytes;
                            sample.in_flight_upload_bytes = frame_metrics.in_flight_upload_bytes;
                            sample.wait_for_frame_ms = frame_metrics.wait_for_frame_ms; sample.terrain_install_ms = frame_metrics.terrain_install_ms; sample.resource_creation_ms = frame_metrics.resource_creation_ms;
                            sample.streaming_apply_ms = residency_metrics.update_ms;
                            sample.streaming_install_ms = residency_metrics.install_ms;
                            sample.streaming_evict_ms = residency_metrics.evict_ms;
                            sample.streaming_publish_ms = residency_metrics.publish_ms;
                            sample.streaming_metrics_ms = residency_metrics.metrics_ms;
                            sample.terrain_cache_ms = benchmark_terrain_cache_executed ? terrain_cache.metrics().mesh_generation_ms : 0.0;
                            sample.water_hydrology_ms = benchmark_water_hydrology_executed ? hydrology.update_metrics().update_ms + water_cache.metrics().generation_ms : 0.0;
                            sample.overview_ms = benchmark_overview_ms; sample.ui_build_ms = benchmark_ui_build_ms;
                            sample.rail_train_active = frame_rail_train_active;
                            sample.rail_slice_revision = frame_rail_slice_revision;
                            sample.rail_static_slice_revision = frame_rail_static_slice_revision;
                            sample.rail_train_visual_revision = frame_rail_train_visual_revision;
                            sample.rail_mesh_rebuilt = frame_rail_mesh_rebuilt;
                            sample.rail_mesh_rebuild_network_changed = frame_rail_mesh_rebuild_network_changed;
                            sample.rail_mesh_rebuild_bounds_changed = frame_rail_mesh_rebuild_bounds_changed;
                            sample.rail_mesh_rebuild_slice_revision_changed = frame_rail_mesh_rebuild_slice_revision_changed;
                            sample.rail_mesh_build_ms = frame_rail_mesh_build_ms;
                            sample.rail_mesh_append_ms = frame_rail_mesh_append_ms;
                            sample.rail_mesh_set_ms = frame_rail_mesh_set_ms;
                            sample.rail_mesh_vertices = frame_rail_mesh_vertices;
                            sample.rail_mesh_indices = frame_rail_mesh_indices;
                            sample.rail_mesh_upload_bytes = frame_rail_mesh_upload_bytes;
                            sample.rail_train_mesh_rebuilt = frame_rail_train_mesh_rebuilt;
                            sample.rail_train_mesh_build_ms = frame_rail_train_mesh_build_ms;
                            sample.rail_train_mesh_set_ms = frame_rail_train_mesh_set_ms;
                            sample.rail_train_mesh_vertices = frame_rail_train_mesh_vertices;
                            sample.rail_train_mesh_indices = frame_rail_train_mesh_indices;
                            sample.rail_train_mesh_upload_bytes = frame_rail_train_mesh_upload_bytes;
                            sample.rail_upload_performed = frame_metrics.rail_upload_performed;
                            sample.rail_upload_revision = frame_metrics.rail_upload_revision;
                            sample.rail_upload_vertices = frame_metrics.rail_upload_vertices;
                            sample.rail_upload_indices = frame_metrics.rail_upload_indices;
                            sample.rail_upload_bytes = frame_metrics.rail_upload_bytes;
                            sample.rail_upload_ms = frame_metrics.rail_upload_ms;
                            sample.rail_train_upload_performed =
                                frame_metrics.rail_train_upload_performed;
                            sample.rail_train_upload_revision =
                                frame_metrics.rail_train_upload_revision;
                            sample.rail_train_upload_vertices =
                                frame_metrics.rail_train_upload_vertices;
                            sample.rail_train_upload_indices =
                                frame_metrics.rail_train_upload_indices;
                            sample.rail_train_upload_bytes =
                                frame_metrics.rail_train_upload_bytes;
                            sample.rail_train_upload_capacity_bytes =
                                frame_metrics.rail_train_upload_capacity_bytes;
                            sample.rail_train_upload_resource_creations =
                                frame_metrics.rail_train_upload_resource_creations;
                            sample.rail_train_upload_ms = frame_metrics.rail_train_upload_ms;
                            sample.command_list_close_ms = frame_metrics.command_list_close_ms;
                            sample.execute_command_lists_ms = frame_metrics.execute_command_lists_ms;
                            sample.present_ms = frame_metrics.present_ms;
                            sample.queue_signal_ms = frame_metrics.queue_signal_ms;
                            sample.lod_switches = lod_switch; sample.fallbacks = fallbacks;
                            sample.terrain_holes = terrain_holes; sample.invalid_pages = invalid_pages;
                            sample.nan_detections = nan_detections;
                            sample.invalid = invalid_pages != 0U || nan_detections != 0U || terrain_holes != 0U;
                            iterator->samples.push_back(sample);
                            const auto active_train_poses = rail_vertical_slice.train_poses();
                            if (benchmark_rail_runtime.required &&
                                benchmark_rail_runtime.motion_seen &&
                                rail_vertical_slice.train_visible() &&
                                benchmark_rail_runtime.active_motion_frame_times_ms.size() <
                                    benchmark_rail_runtime.active_motion_frame_times_ms.capacity() &&
                                std::any_of(active_train_poses.begin(), active_train_poses.end(),
                                    [](const rail::RailVehiclePose& pose) {
                                        return pose.valid && !pose.dwelling;
                                    })) {
                                benchmark_rail_runtime.active_motion_frame_times_ms.push_back(
                                    sample.frame_ms);
                            }
                            iterator->end = sample.elapsed_seconds;
                            iterator->final_draw_calls = sample.draw_calls; iterator->final_triangles = sample.triangles;
                            const auto after_ui_creations = sample.resource_creations >
                                sample.resource_creations_ui ?
                                sample.resource_creations - sample.resource_creations_ui : 0U;
                            const auto non_ui_creations = after_ui_creations >
                                sample.resource_creations_screenshot ?
                                after_ui_creations - sample.resource_creations_screenshot : 0U;
                            if (non_ui_creations != 0U) {
                                std::ostringstream resource_trace;
                                resource_trace << "{\"event\":\"resource_creation\",\"elapsed_seconds\":"
                                    << capture_time << ",\"zoom_band\":\"" << band_name
                                    << "\",\"phase\":\"" << phase << "\",\"total\":"
                                    << sample.resource_creations << ",\"non_ui\":" << non_ui_creations
                                    << ",\"terrain\":" << sample.resource_creations_terrain
                                    << ",\"water\":" << sample.resource_creations_water
                                    << ",\"staging\":" << sample.resource_creations_staging
                                    << ",\"other\":" << sample.resource_creations_other
                                    << ",\"live_default_resources\":" << sample.live_default_resources
                                    << ",\"retired_default_resources\":" << sample.retired_default_resources
                                    << ",\"pooled_default_resources\":" << sample.pooled_default_resources
                                    << ",\"pending_upload_resources\":" << sample.pending_upload_resources
                                    << ",\"in_flight_upload_resources\":" << sample.in_flight_upload_resources
                                    << ",\"live_default_bytes\":" << sample.live_default_bytes
                                    << ",\"retired_default_bytes\":" << sample.retired_default_bytes
                                    << ",\"pooled_default_bytes\":" << sample.pooled_default_bytes
                                    << ",\"pending_upload_bytes\":" << sample.pending_upload_bytes
                                    << ",\"in_flight_upload_bytes\":" << sample.in_flight_upload_bytes
                                    << ",\"visible_terrain_pages\":" << sample.visible_terrain_pages
                                    << ",\"resident_terrain_pages\":" << sample.resident_terrain_pages
                                    << ",\"pending_terrain_pages\":" << sample.pending_terrain_pages
                                    << ",\"visible_water_pages\":" << sample.visible_water_pages << "}";
                                benchmark_resource_trace = resource_trace.str();
                            }
                        }
                        std::ostringstream trace_line;
                        trace_line << "{\"elapsed_seconds\":" << capture_time << ",\"zoom_band\":\"" << band_name << "\",\"phase\":\"" << phase
                            << "\",\"frame_ms\":" << measured_frame_seconds * 1000.0 << ",\"generated_pages\":" << residency_metrics.pages_created
                            << ",\"simulation_steps\":" << frame_simulation_steps
                            << ",\"simulation_ms\":" << last_simulation_ms
                            << ",\"simulation_tick_first\":" << frame_simulation_diagnostics.first_tick
                            << ",\"simulation_tick_last\":" << frame_simulation_diagnostics.last_tick
                            << ",\"simulation_thread_cpu_sampled\":" << (frame_simulation_diagnostics.thread_cpu_sampled ? "true" : "false")
                            << ",\"simulation_thread_cpu_ms\":" << frame_simulation_diagnostics.thread_cpu_ms
                            << ",\"simulation_rail_ms\":" << frame_simulation_diagnostics.rail_ms
                            << ",\"simulation_routing_ms\":" << frame_simulation_diagnostics.routing_ms
                            << ",\"simulation_economy_ms\":" << frame_simulation_diagnostics.economy_ms
                            << ",\"simulation_utility_ms\":" << frame_simulation_diagnostics.utility_ms
                            << ",\"simulation_housing_ms\":" << frame_simulation_diagnostics.housing_ms
                            << ",\"simulation_goods_ms\":" << frame_simulation_diagnostics.goods_ms
                            << ",\"simulation_migration_ms\":" << frame_simulation_diagnostics.migration_ms
                            << ",\"simulation_land_use_ms\":" << frame_simulation_diagnostics.land_use_ms
                            << ",\"simulation_civic_development_ms\":" << frame_simulation_diagnostics.civic_development_ms
                            << ",\"simulation_parcel_projection_ms\":" << frame_simulation_diagnostics.parcel_projection_ms
                            << ",\"simulation_outcomes_finance_ms\":" << frame_simulation_diagnostics.outcomes_finance_ms
                            << ",\"simulation_session_ms\":" << frame_simulation_diagnostics.session_ms
                            << ",\"utility_update_calls\":" << frame_simulation_diagnostics.utility_update_calls
                            << ",\"utility_solve_count\":" << frame_simulation_diagnostics.utility_solve_count
                            << ",\"utility_reused_count\":" << frame_simulation_diagnostics.utility_reused_count
                            << ",\"utility_initial_count\":" << frame_simulation_diagnostics.utility_initial_count
                            << ",\"utility_demand_changed_count\":" << frame_simulation_diagnostics.utility_demand_changed_count
                            << ",\"utility_network_changed_count\":" << frame_simulation_diagnostics.utility_network_changed_count
                            << ",\"utility_cadence_count\":" << frame_simulation_diagnostics.utility_cadence_count
                            << ",\"utility_forced_count\":" << frame_simulation_diagnostics.utility_forced_count
                            << ",\"utility_full_solve_ms\":" << frame_simulation_diagnostics.utility_full_solve_ms
                            << ",\"utility_demand_derivation_ms\":" << frame_simulation_diagnostics.utility_demand_derivation_ms
                            << ",\"utility_water_solve_ms\":" << frame_simulation_diagnostics.utility_water_solve_ms
                            << ",\"utility_sewage_generation_ms\":" << frame_simulation_diagnostics.utility_sewage_generation_ms
                            << ",\"utility_sewage_solve_ms\":" << frame_simulation_diagnostics.utility_sewage_solve_ms
                            << ",\"rail_train_active\":" << (frame_rail_train_active ? "true" : "false")
                            << ",\"rail_slice_revision\":" << frame_rail_slice_revision
                            << ",\"rail_static_slice_revision\":" << frame_rail_static_slice_revision
                            << ",\"rail_train_visual_revision\":" << frame_rail_train_visual_revision
                            << ",\"rail_mesh_rebuilt\":" << (frame_rail_mesh_rebuilt ? "true" : "false")
                            << ",\"rail_mesh_rebuild_network_changed\":" << (frame_rail_mesh_rebuild_network_changed ? "true" : "false")
                            << ",\"rail_mesh_rebuild_bounds_changed\":" << (frame_rail_mesh_rebuild_bounds_changed ? "true" : "false")
                            << ",\"rail_mesh_rebuild_slice_revision_changed\":" << (frame_rail_mesh_rebuild_slice_revision_changed ? "true" : "false")
                            << ",\"rail_mesh_build_ms\":" << frame_rail_mesh_build_ms
                            << ",\"rail_mesh_append_ms\":" << frame_rail_mesh_append_ms
                            << ",\"rail_mesh_set_ms\":" << frame_rail_mesh_set_ms
                            << ",\"rail_mesh_vertices\":" << frame_rail_mesh_vertices
                            << ",\"rail_mesh_indices\":" << frame_rail_mesh_indices
                            << ",\"rail_mesh_upload_bytes\":" << frame_rail_mesh_upload_bytes
                            << ",\"rail_train_mesh_rebuilt\":" << (frame_rail_train_mesh_rebuilt ? "true" : "false")
                            << ",\"rail_train_mesh_build_ms\":" << frame_rail_train_mesh_build_ms
                            << ",\"rail_train_mesh_set_ms\":" << frame_rail_train_mesh_set_ms
                            << ",\"rail_train_mesh_vertices\":" << frame_rail_train_mesh_vertices
                            << ",\"rail_train_mesh_indices\":" << frame_rail_train_mesh_indices
                            << ",\"rail_train_mesh_upload_bytes\":" << frame_rail_train_mesh_upload_bytes
                            << ",\"terrain_upload_pages\":" << frame_metrics.terrain_upload_pages << ",\"terrain_upload_bytes\":" << frame_metrics.terrain_upload_bytes
                            << ",\"overview_updated\":" << (benchmark_overview_updated ? "true" : "false")
                            << ",\"wait_idle_calls\":" << frame_metrics.wait_idle_calls << ",\"wait_for_frame_ms\":" << frame_metrics.wait_for_frame_ms
                            << ",\"cpu_submission_ms\":" << frame_metrics.cpu_submission_ms
                            << ",\"gpu_frame_ms\":" << frame_metrics.gpu_frame_ms
                            << ",\"rail_upload_performed\":" << (frame_metrics.rail_upload_performed ? "true" : "false")
                            << ",\"rail_upload_revision\":" << frame_metrics.rail_upload_revision
                            << ",\"rail_upload_vertices\":" << frame_metrics.rail_upload_vertices
                            << ",\"rail_upload_indices\":" << frame_metrics.rail_upload_indices
                            << ",\"rail_upload_bytes\":" << frame_metrics.rail_upload_bytes
                            << ",\"rail_upload_ms\":" << frame_metrics.rail_upload_ms
                            << ",\"rail_train_upload_performed\":" << (frame_metrics.rail_train_upload_performed ? "true" : "false")
                            << ",\"rail_train_upload_revision\":" << frame_metrics.rail_train_upload_revision
                            << ",\"rail_train_upload_vertices\":" << frame_metrics.rail_train_upload_vertices
                            << ",\"rail_train_upload_indices\":" << frame_metrics.rail_train_upload_indices
                            << ",\"rail_train_upload_bytes\":" << frame_metrics.rail_train_upload_bytes
                            << ",\"rail_train_upload_capacity_bytes\":" << frame_metrics.rail_train_upload_capacity_bytes
                            << ",\"rail_train_upload_resource_creations\":" << frame_metrics.rail_train_upload_resource_creations
                            << ",\"rail_train_upload_ms\":" << frame_metrics.rail_train_upload_ms
                            << ",\"command_list_close_ms\":" << frame_metrics.command_list_close_ms
                            << ",\"execute_command_lists_ms\":" << frame_metrics.execute_command_lists_ms
                            << ",\"present_ms\":" << frame_metrics.present_ms
                            << ",\"queue_signal_ms\":" << frame_metrics.queue_signal_ms
                            << ",\"terrain_install_ms\":" << frame_metrics.terrain_install_ms
                            << ",\"streaming_apply_ms\":" << residency_metrics.update_ms
                            << ",\"streaming_install_ms\":" << residency_metrics.install_ms
                            << ",\"streaming_evict_ms\":" << residency_metrics.evict_ms
                            << ",\"streaming_publish_ms\":" << residency_metrics.publish_ms
                            << ",\"streaming_metrics_ms\":" << residency_metrics.metrics_ms
                            << ",\"terrain_cache_ms\":" << (benchmark_terrain_cache_executed ? terrain_cache.metrics().mesh_generation_ms : 0.0)
                            << ",\"water_hydrology_ms\":" << (benchmark_water_hydrology_executed ? hydrology.update_metrics().update_ms + water_cache.metrics().generation_ms : 0.0)
                            << ",\"overview_build_upload_ms\":" << benchmark_overview_ms << ",\"resource_creation_ms\":" << frame_metrics.resource_creation_ms
                            << ",\"ui_build_ms\":" << benchmark_ui_build_ms
                            << ",\"screenshot_ms\":" << frame_metrics.frame_capture_total_ms
                            << ",\"resource_creations\":" << frame_metrics.resource_creations
                            << ",\"capture_requested\":" << (frame_metrics.frame_capture_requested ? "true" : "false")
                            << ",\"capture_completed\":" << (frame_metrics.frame_capture_completed ? "true" : "false")
                            << ",\"capture_succeeded\":" << (frame_metrics.frame_capture_succeeded ? "true" : "false")
                            << ",\"capture_readback_resources\":" << frame_metrics.frame_capture_readback_resources
                            << ",\"capture_readback_bytes\":" << frame_metrics.frame_capture_readback_bytes
                            << ",\"capture_readback_creation_ms\":" << frame_metrics.frame_capture_readback_creation_ms
                            << ",\"capture_fence_wait_ms\":" << frame_metrics.frame_capture_fence_wait_ms
                            << ",\"capture_cpu_readback_ms\":" << frame_metrics.frame_capture_cpu_readback_ms
                            << ",\"capture_bmp_write_ms\":" << frame_metrics.frame_capture_bmp_write_ms
                            << ",\"capture_excluded_from_measurements\":" << (capture_frame ? "true" : "false")
                            << "}";
                        benchmark_trace_history.push_back(
                            {++benchmark_trace_sequence, trace_line.str()});
                        while (benchmark_trace_history.size() > 3U) benchmark_trace_history.pop_front();
                        const bool long_frame = measured_frame_seconds > 0.01667;
                        if (long_frame) benchmark_trace_after_long = 2U;
                        if (long_frame || benchmark_trace_after_long != 0U) {
                            for (const auto& entry : benchmark_trace_history) {
                                if (entry.sequence <= benchmark_trace_last_emitted) continue;
                                (void)append_benchmark_trace(entry.line);
                                benchmark_trace_last_emitted = entry.sequence;
                            }
                            if (!long_frame && benchmark_trace_after_long != 0U)
                                --benchmark_trace_after_long;
                        }
                        if (benchmark_resource_trace)
                            (void)append_benchmark_trace(std::move(*benchmark_resource_trace));
                        if (capture_frame) {
                            std::ostringstream capture_trace;
                            capture_trace << "{\"event\":\"frame_capture\",\"elapsed_seconds\":" << capture_time
                                << ",\"zoom_band\":\"" << band_name << "\",\"phase\":\"" << phase
                                << "\",\"frame_ms\":" << measured_frame_seconds * 1000.0
                                << ",\"requested\":" << (frame_metrics.frame_capture_requested ? "true" : "false")
                                << ",\"completed\":" << (frame_metrics.frame_capture_completed ? "true" : "false")
                                << ",\"succeeded\":" << (frame_metrics.frame_capture_succeeded ? "true" : "false")
                                << ",\"readback_resources\":" << frame_metrics.frame_capture_readback_resources
                                << ",\"readback_bytes\":" << frame_metrics.frame_capture_readback_bytes
                                << ",\"readback_creation_ms\":" << frame_metrics.frame_capture_readback_creation_ms
                                << ",\"fence_wait_ms\":" << frame_metrics.frame_capture_fence_wait_ms
                                << ",\"cpu_readback_ms\":" << frame_metrics.frame_capture_cpu_readback_ms
                                << ",\"bmp_write_ms\":" << frame_metrics.frame_capture_bmp_write_ms
                                << ",\"total_ms\":" << frame_metrics.frame_capture_total_ms
                                << ",\"excluded_from_measurements\":true}";
                            (void)append_benchmark_trace(capture_trace.str());
                        }
                        if (benchmark_screenshot_frame) {
                            const auto screenshot_key = band_name + "_stopped";
                            const auto capture_result = renderer.take_frame_capture_result();
                            const bool hud_matches_metrics = frame_metrics.scene_draw_calls == benchmark_capture_hud_draw_calls &&
                                frame_metrics.scene_triangles == benchmark_capture_hud_triangles;
                            if (!capture_result || !capture_result->success || !hud_matches_metrics ||
                                benchmark_capture_band != band_name || !benchmark_capture_path) {
                                correctness_failed = true;
                            } else {
                                const double visible_width = graphics::visible_world_width(camera.world_height,
                                    static_cast<double>(window.width()) / static_cast<double>(window.height()));
                                std::ostringstream metadata;
                                metadata << std::setprecision(17);
                                metadata << "{\"file\":\"" << json_escape(benchmark_capture_path->filename().string())
                                    << "\",\"band\":\"" << band_name << "\",\"phase\":\"stopped\""
                                    << ",\"target_x\":" << camera.center_x << ",\"target_z\":" << camera.center_y
                                    << ",\"camera_position\":{\"x\":" << camera_position[0] << ",\"y\":" << camera_position[1]
                                    << ",\"z\":" << camera_position[2] << "},\"target_height\":" << camera.target_height
                                    << ",\"distance\":" << camera.distance << ",\"world_height\":" << camera.world_height
                                    << ",\"visible_width\":" << visible_width << ",\"draw_calls\":" << frame_metrics.scene_draw_calls
                                    << ",\"triangles\":" << frame_metrics.scene_triangles << ",\"frame_serial\":" << capture_result->frame_serial
                                    << ",\"pixel_hash\":\"" << std::format("{:016x}", capture_result->pixel_hash)
                                    << "\",\"non_ui_pixel_hash\":\"" << std::format("{:016x}", capture_result->non_ui_pixel_hash)
                                    << "\",\"hud_matches_metrics\":true,\"ground_footprint_valid\":"
                                    << (ground_footprint.valid ? "true" : "false")
                                    << ",\"ground_footprint_bounds\":{\"minimum_x\":" << ground_footprint.bounds.minimum_x
                                    << ",\"minimum_z\":" << ground_footprint.bounds.minimum_y
                                    << ",\"maximum_x\":" << ground_footprint.bounds.maximum_x
                                    << ",\"maximum_z\":" << ground_footprint.bounds.maximum_y
                                    << "},\"overview_margin\":" << overview_margin
                                    << ",\"actual_overview_bounds\":{\"minimum_x\":" << metro_overview.bounds.minimum_x
                                    << ",\"minimum_z\":" << metro_overview.bounds.minimum_y
                                    << ",\"maximum_x\":" << metro_overview.bounds.maximum_x
                                    << ",\"maximum_z\":" << metro_overview.bounds.maximum_y
                                    << "},\"overview_covers_footprint\":" << (overview_covers_footprint ? "true" : "false") << "}";
                                const auto metadata_text = metadata.str();
                                const bool metadata_written = append_benchmark_metadata(*benchmark_capture_path, metadata_text);
                                if (!metadata_written) correctness_failed = true;
                                iterator->screenshot_matches_final_frame = metadata_written;
                                render_benchmark_screenshots.push_back({band_name, metadata_text,
                                    capture_result->non_ui_pixel_hash});
                                benchmark_screenshots.insert(screenshot_key);
                                std::ostringstream screenshot_trace;
                                screenshot_trace << "{\"event\":\"gpu_backbuffer_capture\",\"zoom_band\":\"" << band_name
                                    << "\",\"frame_serial\":" << capture_result->frame_serial << ",\"pixel_hash\":\""
                                    << std::format("{:016x}", capture_result->pixel_hash) << "\",\"non_ui_pixel_hash\":\""
                                    << std::format("{:016x}", capture_result->non_ui_pixel_hash)
                                    << "\",\"capture_fence_wait_ms\":" << frame_metrics.frame_capture_fence_wait_ms
                                    << ",\"capture_bmp_write_ms\":" << frame_metrics.frame_capture_bmp_write_ms
                                    << ",\"capture_total_ms\":" << frame_metrics.frame_capture_total_ms
                                    << ",\"excluded_from_measurements\":true}";
                                (void)append_benchmark_trace(screenshot_trace.str());
                            }
                        }
                        // Do not let a synchronous capture's CPU wait leak into
                        // the following regular frame interval.
                        if (capture_frame)
                            last_frame_time = std::chrono::steady_clock::now();
                    }
                    if (benchmark_finished) {
                        benchmark_write_results();
                        break;
                    }
                }
            }
            ++rendered_frames;
            if (!perf_capture_path.empty() && rendered_frames > perf_warmup_frames) {
                const auto& metrics = renderer.frame_metrics();
                perf_accumulator.fps += raw_frame_delta > 0.0 ? 1.0 / raw_frame_delta : 0.0;
                perf_accumulator.cpu_ms += metrics.cpu_submission_ms;
                perf_accumulator.gpu_ms += metrics.gpu_frame_ms;
                perf_accumulator.sim_ms += last_simulation_ms;
                perf_accumulator.sim_rail_ms += frame_simulation_diagnostics.rail_ms;
                perf_accumulator.sim_routing_ms += frame_simulation_diagnostics.routing_ms;
                perf_accumulator.sim_economy_ms += frame_simulation_diagnostics.economy_ms;
                perf_accumulator.sim_utility_ms += frame_simulation_diagnostics.utility_ms;
                perf_accumulator.sim_housing_ms += frame_simulation_diagnostics.housing_ms;
                perf_accumulator.sim_goods_ms += frame_simulation_diagnostics.goods_ms;
                perf_accumulator.sim_migration_ms += frame_simulation_diagnostics.migration_ms;
                perf_accumulator.sim_land_use_ms += frame_simulation_diagnostics.land_use_ms;
                perf_accumulator.sim_civic_development_ms += frame_simulation_diagnostics.civic_development_ms;
                perf_accumulator.sim_parcel_projection_ms += frame_simulation_diagnostics.parcel_projection_ms;
                perf_accumulator.sim_parcel_updates_ms += frame_simulation_diagnostics.parcel_updates_ms;
                perf_accumulator.sim_visual_projection_ms += frame_simulation_diagnostics.visual_projection_ms;
                perf_accumulator.sim_outcomes_finance_ms += frame_simulation_diagnostics.outcomes_finance_ms;
                perf_accumulator.sim_session_ms += frame_simulation_diagnostics.session_ms;
                perf_accumulator.draw_calls += static_cast<double>(metrics.draw_calls);
                perf_accumulator.instance_draws += static_cast<double>(metrics.instance_draws);
                perf_accumulator.triangles += static_cast<double>(metrics.triangles);
                perf_accumulator.upload_bytes += static_cast<double>(metrics.last_upload_bytes);
                perf_accumulator.rebuild_count += static_cast<double>(metrics.rebuild_count);
                perf_accumulator.visible_instances += static_cast<double>(metrics.visible_buildings);
                perf_accumulator.resident_instances += static_cast<double>(metrics.resident_instances);
                perf_accumulator.culled_instances += static_cast<double>(metrics.culled_buildings);
                perf_accumulator.instance_batches += static_cast<double>(metrics.instance_batches);
                perf_accumulator.terrain_pages += static_cast<double>(metrics.visible_terrain_pages);
                perf_accumulator.road_pages += static_cast<double>(metrics.visible_pages);
                perf_accumulator.building_pages += static_cast<double>(metrics.visible_building_pages);
                perf_accumulator.used_bytes += static_cast<double>(metrics.used_buffer_bytes);
                perf_accumulator.allocated_bytes += static_cast<double>(metrics.allocated_buffer_bytes);
                perf_accumulator.wall_seconds += raw_frame_delta;
                perf_accumulator.simulation_ticks += frame_simulation_steps;
                ++perf_accumulator.samples;
                perf_accumulator.fps_samples.push_back(raw_frame_delta > 0.0 ?
                    1.0 / raw_frame_delta : 0.0);
                const bool duration_complete = perf_seconds > 0.0 &&
                    perf_accumulator.wall_seconds >= perf_seconds;
                const bool frame_count_complete = perf_seconds == 0.0 &&
                    perf_accumulator.samples >= perf_frames;
                if (duration_complete || frame_count_complete) {
                    std::error_code directory_error;
                    if (!perf_capture_path.parent_path().empty()) std::filesystem::create_directories(perf_capture_path.parent_path(), directory_error);
                    std::ofstream out(perf_capture_path, std::ios::trunc);
                    const double n = std::max(1.0, static_cast<double>(perf_accumulator.samples));
                    const auto scenario = perf_scenario == L"pan" ? "pan" : perf_scenario == L"zoomout" ? "zoomout" :
                        perf_scenario == L"dense" ? "dense" : perf_scenario == L"metro" ? "metro" :
                        perf_scenario == L"terrain-edit" ? "terrain-edit" :
                        perf_scenario == L"city50k" ? "city50k" :
                        perf_scenario == L"city50k-burst" ? "city50k-burst" :
                        perf_scenario == L"city200k" ? "city200k" : "static";
                    auto fps_sorted = perf_accumulator.fps_samples;
                    std::sort(fps_sorted.begin(), fps_sorted.end());
                    const double fps_1p = fps_sorted.empty() ? 0.0 :
                        fps_sorted[static_cast<std::size_t>((fps_sorted.size() - 1U) * 1 / 100)];
                    out << "scenario=" << scenario << "\n"
#ifdef METROPLEX_DEBUG_BUILD
                        << "build=Debug\n"
#else
                        << "build=Release\n"
#endif
                        << "width=" << window.width() << "\nheight=" << window.height()
                        << "\ngraphics=" << static_cast<int>(shipping_settings.graphics)
                        << "\nvsync=0\nframes=" << perf_accumulator.samples
                        << "\nwarmup_frames=" << perf_warmup_frames
                        << "\nwall_seconds=" << perf_accumulator.wall_seconds
                        << "\nsimulation_ticks=" << perf_accumulator.simulation_ticks
                        << "\nsimulation_seconds=" << perf_accumulator.simulation_ticks *
                            fixed_simulation_tick_seconds
                        << "\nsimulation_to_wall_ratio=" <<
                            (perf_accumulator.wall_seconds > 0.0 ?
                                perf_accumulator.simulation_ticks * fixed_simulation_tick_seconds /
                                    perf_accumulator.wall_seconds : 0.0)
                        << "\nfps=" << perf_accumulator.fps / n
                        << "\nfps_1p_low=" << fps_1p
                        << "\ncpu_ms=" << perf_accumulator.cpu_ms / n
                        << "\ngpu_ms=" << perf_accumulator.gpu_ms / n
                        << "\nsim_ms=" << perf_accumulator.sim_ms / n
                        << "\nsim_rail_ms=" << perf_accumulator.sim_rail_ms / n
                        << "\nsim_routing_ms=" << perf_accumulator.sim_routing_ms / n
                        << "\nsim_economy_ms=" << perf_accumulator.sim_economy_ms / n
                        << "\nsim_utility_ms=" << perf_accumulator.sim_utility_ms / n
                        << "\nsim_housing_ms=" << perf_accumulator.sim_housing_ms / n
                        << "\nsim_goods_ms=" << perf_accumulator.sim_goods_ms / n
                        << "\nsim_migration_ms=" << perf_accumulator.sim_migration_ms / n
                        << "\nsim_land_use_ms=" << perf_accumulator.sim_land_use_ms / n
                        << "\nsim_civic_development_ms=" << perf_accumulator.sim_civic_development_ms / n
                        << "\nsim_parcel_projection_ms=" << perf_accumulator.sim_parcel_projection_ms / n
                        << "\nsim_parcel_updates_ms=" << perf_accumulator.sim_parcel_updates_ms / n
                        << "\nsim_visual_projection_ms=" << perf_accumulator.sim_visual_projection_ms / n
                        << "\nsim_outcomes_finance_ms=" << perf_accumulator.sim_outcomes_finance_ms / n
                        << "\nsim_session_ms=" << perf_accumulator.sim_session_ms / n
                        << "\ndraw_calls=" << perf_accumulator.draw_calls / n
                        << "\ninstance_draws=" << perf_accumulator.instance_draws / n
                        << "\ntriangles=" << perf_accumulator.triangles / n
                        << "\nupload_bytes=" << perf_accumulator.upload_bytes / n
                        << "\nrebuild_count=" << perf_accumulator.rebuild_count / n
                        << "\nvisible_instances=" << perf_accumulator.visible_instances / n
                        << "\nresident_instances=" << perf_accumulator.resident_instances / n
                        << "\nculled_instances=" << perf_accumulator.culled_instances / n
                        << "\ninstance_batches=" << perf_accumulator.instance_batches / n
                        << "\nvisible_terrain_pages=" << perf_accumulator.terrain_pages / n
                        << "\nvisible_road_pages=" << perf_accumulator.road_pages / n
                        << "\nvisible_building_pages=" << perf_accumulator.building_pages / n
                        << "\nused_buffer_bytes=" << perf_accumulator.used_bytes / n
                        << "\nallocated_buffer_bytes=" << perf_accumulator.allocated_bytes / n << "\n";
                    if (train_cab_view || playable_city_cab_demo) {
                        out << "cab_pose_updates=" << cab_soak_diagnostics.pose_updates
                            << "\ncab_lost_pose_ticks=" << cab_soak_diagnostics.lost_pose_ticks
                            << "\ncab_teleport_count=" << cab_soak_diagnostics.teleport_count
                            << "\ncab_instant_reversal_count=" <<
                                cab_soak_diagnostics.instant_reversal_count
                            << "\ncab_maximum_pose_step_metres=" <<
                                cab_soak_diagnostics.maximum_pose_step_metres
                            << "\ncab_maximum_heading_step_degrees=" <<
                                cab_soak_diagnostics.maximum_heading_step_degrees << "\n";
                    }
                    if (benchmark_city_population > 0U) {
                        std::array<std::uint64_t, 4U> fixture_use_counts{};
                        for (const auto& building : parcel_buildings.buildings()) {
                            switch (building.land_use) {
                            case building::BuildingUse::Residential: ++fixture_use_counts[0]; break;
                            case building::BuildingUse::Commercial: ++fixture_use_counts[1]; break;
                            case building::BuildingUse::Industrial: ++fixture_use_counts[2]; break;
                            case building::BuildingUse::Office: ++fixture_use_counts[3]; break;
                            default: break;
                            }
                        }
                        out << "target_population=" << benchmark_city_population
                            << "\nfixture_population=" << utility_world.total_population()
                            << "\nfixture_parcels=" << parcel_buildings.parcels().size()
                            << "\nfixture_buildings=" << parcel_buildings.buildings().size()
                            << "\nfixture_residential_buildings=" << fixture_use_counts[0]
                            << "\nfixture_commercial_buildings=" << fixture_use_counts[1]
                            << "\nfixture_industrial_buildings=" << fixture_use_counts[2]
                            << "\nfixture_office_buildings=" << fixture_use_counts[3]
                            << "\nfixture_residential_capacity=" <<
                                parcel_buildings.metrics().residential_capacity
                            << "\nfixture_employment_capacity=" <<
                                parcel_buildings.metrics().employment_capacity
                            << "\nfixture_under_construction=" <<
                                parcel_buildings.metrics().buildings_under_construction
                            << "\nfixture_road_segments=" << road_source.segments().size()
                            << "\nauthored_building_instances=" <<
                                authored_building_metrics.authored_buildings
                            << "\nauthored_building_skipped_limits=" <<
                                authored_building_metrics.skipped_limits
                            << "\nauthored_building_skipped_steep=" <<
                                authored_building_metrics.skipped_steep_terrain
                            << "\nauthored_building_missing_revisions=" <<
                                authored_building_metrics.missing_revisions
                            << "\nauthored_building_vertices=" << authored_building_mesh.vertices.size()
                            << "\nauthored_building_triangles=" << authored_building_mesh.indices.size() / 3U
                            << "\nauthored_building_dressed_props=" << authored_building_metrics.dressed_props
                            << "\n";
                        if (playable_city_blueprint) {
                            const auto& city_metrics = playable_city_blueprint->metrics;
                            const auto district_types = static_cast<std::size_t>(std::count_if(
                                city_metrics.parcels_by_district.begin(),
                                city_metrics.parcels_by_district.end(),
                                [](const auto count) { return count > 0U; }));
                            const auto open_space_types = static_cast<std::size_t>(std::count_if(
                                city_metrics.parcels_by_open_space.begin() + 1U,
                                city_metrics.parcels_by_open_space.end(),
                                [](const auto count) { return count > 0U; }));
                            out << "fixture_total_city_parcels=" << city_metrics.total_parcels
                                << "\nfixture_open_space_parcels=" << city_metrics.open_space_parcels
                                << "\nfixture_district_types=" << district_types
                                << "\nfixture_open_space_types=" << open_space_types
                                << "\nfixture_high_rise_buildings=" << city_metrics.high_rise_parcels
                                << "\nfixture_curved_road_segments=" << city_metrics.curved_road_segments
                                << "\nfixture_diagonal_road_segments=" << city_metrics.diagonal_road_segments
                                << "\nfixture_station_aligned_road_segments=" <<
                                    city_metrics.station_aligned_road_segments
                                << "\nfixture_station_aligned_frontage_parcels=" <<
                                    city_metrics.station_aligned_frontage_parcels
                                << "\nfixture_station_transition_greenways=" <<
                                    city_metrics.station_transition_greenways
                                << "\nfixture_station_transition_plazas=" <<
                                    city_metrics.station_transition_plazas
                                << "\nfixture_station_transition_mobility_courts=" <<
                                    city_metrics.station_transition_mobility_courts
                                << "\nfixture_station_public_realm_surfaces=" <<
                                    city_metrics.station_public_realm_surfaces
                                << "\nfixture_station_public_realm_road_violations=" <<
                                    city_metrics.station_public_realm_road_violations
                                << "\nfixture_station_public_realm_rail_violations=" <<
                                    city_metrics.station_public_realm_rail_violations
                                << "\nfixture_station_public_realm_building_violations=" <<
                                    city_metrics.station_public_realm_building_violations
                                << "\nfixture_station_public_realm_open_space_violations=" <<
                                    city_metrics.station_public_realm_open_space_violations
                                << "\nfixture_omitted_grid_segments=" << city_metrics.omitted_grid_segments
                                << "\nfixture_void_blocks=" << city_metrics.void_blocks
                                << "\nfixture_rail_edges=" << rail_network.edges().size()
                                 << "\nfixture_rail_stations=" << rail_network.stations().size()
                                 << "\nfixture_maximum_same_footprint_run=" <<
                                     city_metrics.maximum_same_footprint_run
                                 << "\nfixture_building_road_violations=" <<
                                     city_metrics.building_road_clearance_violations
                                 << "\nfixture_building_rail_violations=" <<
                                     city_metrics.building_rail_clearance_violations
                                 << "\nfixture_building_overlap_violations=" <<
                                     city_metrics.building_building_overlap_violations
                                 << "\nfixture_rail_crossings=" << city_metrics.rail_crossings
                                 << "\nfixture_unauthorized_rail_crossings=" <<
                                     city_metrics.unauthorized_rail_crossings
                                 << "\nfixture_road_rail_buffer_violations=" <<
                                     city_metrics.road_rail_buffer_violations
                                 << "\nfixture_maximum_road_node_degree=" <<
                                     city_metrics.maximum_road_node_degree
                                 << "\nlandscape_vertices=" << population_city_landscape_metrics.vertex_count
                                << "\nlandscape_triangles=" <<
                                    population_city_landscape_metrics.index_count / 3U
                                << "\nlandscape_rail_boundary_fence_spans=" <<
                                    population_city_landscape_metrics.rail_boundary_fence_spans
                                << "\nlandscape_rail_boundary_openings=" <<
                                    population_city_landscape_metrics.rail_boundary_openings
                                << "\nlandscape_rail_intersecting_block_surfaces_clipped=" <<
                                    population_city_landscape_metrics.rail_intersecting_block_surfaces_clipped
                                << "\nlandscape_rail_adjacent_lot_surfaces_clipped=" <<
                                    population_city_landscape_metrics.rail_adjacent_lot_surfaces_clipped
                                << "\nlandscape_rail_crossing_decks=" <<
                                    population_city_landscape_metrics.rail_crossing_decks
                                << "\nlandscape_rail_crossing_rail_head_surfaces=" <<
                                    population_city_landscape_metrics.
                                        rail_crossing_rail_head_surfaces
                                << "\nlandscape_station_public_realm_protected_blocks=" <<
                                    population_city_landscape_metrics.station_public_realm_protected_blocks
                                << "\nlandscape_station_adjacent_lot_surfaces_clipped=" <<
                                    population_city_landscape_metrics.station_adjacent_lot_surfaces_clipped
                                << "\nlandscape_central_property_hidden_axis_extensions=" <<
                                    population_city_landscape_metrics.
                                        central_property_hidden_axis_extensions
                                << "\nlandscape_central_property_large_surfaces=" <<
                                    population_city_landscape_metrics.
                                        central_property_large_surfaces
                                << "\nlandscape_central_property_large_use_divisions=" <<
                                    population_city_landscape_metrics.
                                        central_property_large_use_divisions
                                << "\nlandscape_central_property_residual_bands=" <<
                                    population_city_landscape_metrics.
                                        central_property_residual_bands
                                << "\nlandscape_central_property_service_courts=" <<
                                    population_city_landscape_metrics.
                                        central_property_service_courts
                                << "\nlandscape_central_property_forecourts=" <<
                                    population_city_landscape_metrics.
                                        central_property_forecourts
                                << "\nlandscape_central_property_side_accesses=" <<
                                    population_city_landscape_metrics.
                                        central_property_side_accesses
                                << "\nlandscape_station_property_public_realm_surfaces=" <<
                                    population_city_landscape_metrics.
                                        station_property_public_realm_surfaces
                                << "\nlandscape_central_single_building_residual_courts=" <<
                                    population_city_landscape_metrics.
                                        central_single_building_residual_courts
                                << "\nlandscape_central_single_building_residual_divisions=" <<
                                    population_city_landscape_metrics.
                                        central_single_building_residual_divisions
                                << "\nlandscape_central_irregular_block_reuses=" <<
                                    population_city_landscape_metrics.
                                        central_irregular_block_reuses
                                << "\nlandscape_central_residual_strip_reuses=" <<
                                    population_city_landscape_metrics.
                                        central_residual_strip_reuses
                                << "\nlandscape_central_irregular_microcourts=" <<
                                    population_city_landscape_metrics.
                                        central_irregular_microcourts
                                << "\nlandscape_central_irregular_microcourt_divisions=" <<
                                    population_city_landscape_metrics.
                                        central_irregular_microcourt_divisions
                                << "\nlandscape_industrial_side_work_cells=" <<
                                    population_city_landscape_metrics.
                                        industrial_side_work_cells
                                << "\nlandscape_industrial_property_surfaces=" <<
                                    population_city_landscape_metrics.
                                        industrial_property_surfaces
                                << "\nlandscape_industrial_property_surface_blocks=" <<
                                    population_city_landscape_metrics.
                                        industrial_property_surface_blocks
                                << "\nlandscape_industrial_property_accesses=" <<
                                    population_city_landscape_metrics.
                                        industrial_property_accesses
                                << "\nlandscape_industrial_property_work_zones=" <<
                                    population_city_landscape_metrics.
                                        industrial_property_work_zones
                                << "\nlandscape_periurban_field_parcels=" <<
                                    population_city_landscape_metrics.
                                        periurban_field_parcels
                                << "\nlandscape_periurban_hedgerow_spans=" <<
                                    population_city_landscape_metrics.
                                        periurban_hedgerow_spans
                                << "\nlandscape_periurban_access_tracks=" <<
                                    population_city_landscape_metrics.
                                        periurban_access_tracks
                                << "\nlandscape_periurban_trees=" <<
                                    population_city_landscape_metrics.periurban_trees
                                << "\nlandscape_periurban_rail_bed_segments=" <<
                                    population_city_landscape_metrics.
                                        periurban_rail_bed_segments
                                << "\nlandscape_periurban_clearance_rejections=" <<
                                    population_city_landscape_metrics.
                                        periurban_clearance_rejections
                                << "\nlandscape_periurban_road_clearance_violations=" <<
                                    population_city_landscape_metrics.
                                        periurban_road_clearance_violations
                                << "\nlandscape_periurban_rail_clearance_violations=" <<
                                    population_city_landscape_metrics.
                                        periurban_rail_clearance_violations
                                << "\nlandscape_periurban_building_clearance_violations=" <<
                                    population_city_landscape_metrics.
                                        periurban_building_clearance_violations
                                << "\nparcel_life_props=" << parcel_life_dressing_metrics.props
                                << "\nparcel_life_vertices=" << parcel_life_dressing_metrics.vertices
                                << "\nparcel_life_triangles=" << parcel_life_dressing_metrics.indices / 3U
                                << "\nparcel_life_budget_rejected=" <<
                                    parcel_life_dressing_metrics.budget_rejected
                                << "\n";
                        }
                    }
                    if (perf_scenario == L"terrain-edit") {
                        out << "terrain_edits=" << perf_terrain_edit_count
                            << "\nterrain_max_changed_pages=" << perf_terrain_max_changed_pages
                            << "\nterrain_changed_samples=" << perf_terrain_changed_samples
                            << "\nterrain_world_rebuilds=0\n";
                    }
                    core::log_format(core::LogLevel::Info, "Perf capture wrote {} ({} {} frames)",
                        perf_capture_path.string(), scenario, perf_accumulator.samples);
                    break;
                }
            }
            if (smoke_test && rendered_frames >= 8U) {
                if (!smoke_empty_road_lod_verified || !smoke_metro_oversized_verified ||
                    !smoke_metro_cold_ready ||
                    smoke_metro_cold_attempts < 2U)
                    throw std::runtime_error("DX12 Metro prewarm boundary diagnostic did not complete");
                const auto& metrics = renderer.frame_metrics();
                core::log_format(core::LogLevel::Info,
                    "DX12 prewarm diagnostic: empty road {}, Metro oversized {}, cold ready after {} staged frames",
                    smoke_empty_road_lod_verified, smoke_metro_oversized_verified,
                    smoke_metro_cold_attempts);
                core::log_format(core::LogLevel::Info, "DX12 terrain/road/building/UI frame: CPU {:.3f} ms GPU {:.3f} ms sim {:.3f} ms draws {} tris {} instance draws {} visible {}/{} culled {} uploads {} rebuilds {} UI draws {} vertices {} terrain pages {} road pages {} building pages {} buildings {} buffers {}/{} bytes",
                    metrics.cpu_submission_ms, metrics.gpu_frame_ms, last_simulation_ms, metrics.draw_calls, metrics.triangles, metrics.instance_draws, metrics.visible_buildings, metrics.resident_instances, metrics.culled_buildings, metrics.last_upload_bytes, metrics.rebuild_count, metrics.ui_draw_calls, metrics.ui_vertices, metrics.visible_terrain_pages, metrics.visible_pages,
                    metrics.visible_building_pages, metrics.visible_buildings, metrics.used_buffer_bytes, metrics.allocated_buffer_bytes);
                break;
            }
#if !defined(METROPLEX_RENDER_BENCHMARK)
            if (!render_benchmark && perf_capture_path.empty() && !smoke_test &&
                !building_visual_capture && !japan_night_capture && !playable_city_capture) {
                const auto target_frame_time = std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                    std::chrono::duration<double>{1.0 / static_cast<double>(shipping_settings.frame_rate_limit)});
                std::this_thread::sleep_until(frame_time + target_frame_time);
            }
#endif
        }
        if (ui_icon_capture_path.empty() && !building_visual_capture &&
            !japan_night_capture && !playable_city_capture) {
            std::string final_settings_error;
            (void)shipping::save_settings(runtime_paths.settings_path, shipping_settings, &final_settings_error);
        }
        renderer.shutdown();
        core::shutdown_logging();
        return render_benchmark && (correctness_failed || performance_failed) ? 4 : 0;
    } catch (const std::exception& error) {
        core::log_format(core::LogLevel::Fatal, "Metroplex terminated with error: {}", error.what());
        core::shutdown_logging();
        return 1;
    }
}
