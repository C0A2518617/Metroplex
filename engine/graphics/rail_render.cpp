#include "engine/graphics/rail_render.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

namespace metroplex::graphics {
namespace {

constexpr double rail_surface_sample_spacing_m = 64.0;
constexpr std::size_t maximum_rail_surface_segments = 4096U;

struct RailPathSample {
    double x = 0.0;
    double z = 0.0;
    double elevation = 0.0;
};

bool finite_position(double x, double z, double y) noexcept {
    constexpr double maximum_float = static_cast<double>(std::numeric_limits<float>::max());
    return std::isfinite(x) && std::isfinite(z) && std::isfinite(y) &&
        std::abs(x) <= maximum_float && std::abs(z) <= maximum_float && std::abs(y) <= maximum_float;
}

bool valid_render_bounds(const RoadRenderBounds& bounds) noexcept {
    return std::isfinite(bounds.minimum_x) && std::isfinite(bounds.minimum_y) &&
        std::isfinite(bounds.maximum_x) && std::isfinite(bounds.maximum_y) &&
        bounds.minimum_x <= bounds.maximum_x && bounds.minimum_y <= bounds.maximum_y;
}

bool point_in_bounds(double x, double z, const RoadRenderBounds* bounds) noexcept {
    return bounds == nullptr || (valid_render_bounds(*bounds) && x >= bounds->minimum_x &&
        x <= bounds->maximum_x && z >= bounds->minimum_y && z <= bounds->maximum_y);
}

bool clip_edge_to_bounds(const rail::RailNode& from, const rail::RailNode& to,
    const RoadRenderBounds* bounds, double& first_t, double& last_t) noexcept {
    first_t = 0.0;
    last_t = 1.0;
    if (bounds == nullptr) return true;
    if (!valid_render_bounds(*bounds)) return false;
    const double dx = to.x - from.x;
    const double dz = to.z - from.z;
    const auto clip = [&first_t, &last_t](double p, double q) noexcept {
        if (std::abs(p) <= 1.0e-12) return q >= 0.0;
        const double ratio = q / p;
        if (p < 0.0) first_t = std::max(first_t, ratio);
        else last_t = std::min(last_t, ratio);
        return first_t <= last_t;
    };
    return clip(-dx, from.x - bounds->minimum_x) &&
        clip(dx, bounds->maximum_x - from.x) &&
        clip(-dz, from.z - bounds->minimum_y) &&
        clip(dz, bounds->maximum_y - from.z);
}

void quad(RoadRenderMesh& mesh, double x0, double z0, double y0, double x1, double z1, double y1,
    double width, const float color[4], std::uint8_t visual_code, double height_offset = 0.04) {
    if (!finite_position(x0, z0, y0) || !finite_position(x1, z1, y1) ||
        !std::isfinite(width) || !(width > 0.0)) return;
    const double dx = x1 - x0;
    const double dz = z1 - z0;
    const double length = std::hypot(dx, dz);
    if (!(length > 0.001) || !std::isfinite(length)) return;
    const double nx = -dz / length * width;
    const double nz = dx / length * width;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.vertices.push_back({{static_cast<float>(x0 - nx), static_cast<float>(y0 + height_offset),
        static_cast<float>(z0 - nz)}, {color[0], color[1], color[2], color[3]}});
    mesh.vertices.push_back({{static_cast<float>(x0 + nx), static_cast<float>(y0 + height_offset),
        static_cast<float>(z0 + nz)}, {color[0], color[1], color[2], color[3]}});
    mesh.vertices.push_back({{static_cast<float>(x1 + nx), static_cast<float>(y1 + height_offset),
        static_cast<float>(z1 + nz)}, {color[0], color[1], color[2], color[3]}});
    mesh.vertices.push_back({{static_cast<float>(x1 - nx), static_cast<float>(y1 + height_offset),
        static_cast<float>(z1 - nz)}, {color[0], color[1], color[2], color[3]}});
    mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    mesh.structural_values.insert(mesh.structural_values.end(), 4U, visual_code);
}

void box(RoadRenderMesh& mesh, double x, double z, double y, float size, const float color[4],
    std::uint8_t visual_code, std::uint32_t road_flags = 0U) {
    if (!finite_position(x, z, y) || !std::isfinite(size) || !(size > 0.0F)) return;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    const float left = static_cast<float>(x) - size; const float right = static_cast<float>(x) + size;
    const float top = static_cast<float>(z) - size; const float bottom = static_cast<float>(z) + size;
    mesh.vertices.push_back({{left, static_cast<float>(y) + 0.08F, top},
        {color[0], color[1], color[2], color[3]}, {}, 0U, road_flags});
    mesh.vertices.push_back({{right, static_cast<float>(y) + 0.08F, top},
        {color[0], color[1], color[2], color[3]}, {}, 0U, road_flags});
    mesh.vertices.push_back({{right, static_cast<float>(y) + 0.08F, bottom},
        {color[0], color[1], color[2], color[3]}, {}, 0U, road_flags});
    mesh.vertices.push_back({{left, static_cast<float>(y) + 0.08F, bottom},
        {color[0], color[1], color[2], color[3]}, {}, 0U, road_flags});
    mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    mesh.structural_values.insert(mesh.structural_values.end(), 4U, visual_code);
}

void oriented_platform(RoadRenderMesh& mesh, double center_x, double center_z, double elevation,
    double heading, double length, double width, const float color[4], std::uint8_t visual_code,
    double offset = 0.0, double height_offset = 0.08, std::uint32_t road_flags = 0U) {
    const double tx = std::cos(heading);
    const double tz = std::sin(heading);
    const double nx = -tz;
    const double nz = tx;
    const double x0 = center_x + nx * offset - tx * length * 0.5;
    const double z0 = center_z + nz * offset - tz * length * 0.5;
    const double x1 = center_x + nx * offset + tx * length * 0.5;
    const double z1 = center_z + nz * offset + tz * length * 0.5;
    quad(mesh, x0, z0, elevation, x1, z1, elevation, width, color, visual_code, height_offset);
    if (!mesh.vertices.empty() && road_flags != 0U) {
        const auto first = mesh.vertices.size() - 4U;
        for (std::size_t index = first; index < mesh.vertices.size(); ++index)
            mesh.vertices[index].road_flags = road_flags;
    }
}

void offset_ribbon(RoadRenderMesh& mesh, const RailPathSample& first, const RailPathSample& second,
    double offset, double width, const float color[4], std::uint8_t visual_code, double height_offset) {
    const double dx = second.x - first.x;
    const double dz = second.z - first.z;
    const double length = std::hypot(dx, dz);
    if (!(length > 0.001) || !std::isfinite(length)) return;
    const double nx = -dz / length;
    const double nz = dx / length;
    quad(mesh, first.x + nx * offset, first.z + nz * offset, first.elevation,
        second.x + nx * offset, second.z + nz * offset, second.elevation,
        width, color, visual_code, height_offset);
}

void sleeper(RoadRenderMesh& mesh, const RailPathSample& first, const RailPathSample& second,
    double local_t, const float color[4], std::uint8_t visual_code) {
    const double dx = second.x - first.x;
    const double dz = second.z - first.z;
    const double length = std::hypot(dx, dz);
    if (!(length > 0.001) || !std::isfinite(length)) return;
    const double tx = dx / length;
    const double tz = dz / length;
    const double x = first.x + dx * local_t;
    const double z = first.z + dz * local_t;
    const double y = first.elevation + (second.elevation - first.elevation) * local_t;
    quad(mesh, x - tx * 0.82, z - tz * 0.82, y, x + tx * 0.82, z + tz * 0.82,
        y, 0.095, color, visual_code, 0.065);
}

std::vector<RailPathSample> edge_path(const rail::RailEdge& edge, const rail::RailNode& from,
    const rail::RailNode& to, const terrain::TerrainHeightfield* terrain,
    const RoadRenderBounds* render_bounds) {
    double first_t = 0.0;
    double last_t = 1.0;
    if (!clip_edge_to_bounds(from, to, render_bounds, first_t, last_t)) return {};
    const double length = std::hypot(to.x - from.x, to.z - from.z) * (last_t - first_t);
    if (!(length > 0.001) || !std::isfinite(length)) return {};
    std::size_t segment_count = 1U;
    if (terrain != nullptr && edge.elevation_mode == rail::RailElevationMode::Surface) {
        const double requested_segments = std::ceil(length / rail_surface_sample_spacing_m);
        segment_count = requested_segments >= static_cast<double>(maximum_rail_surface_segments) ?
            maximum_rail_surface_segments : static_cast<std::size_t>(requested_segments);
        // Protect rendering from malformed imported topology without changing
        // the authoritative network or the ordinary regional sampling rate.
        segment_count = std::clamp<std::size_t>(segment_count, 1U, maximum_rail_surface_segments);
    }
    std::vector<RailPathSample> points;
    points.reserve(segment_count + 1U);
    for (std::size_t index = 0U; index <= segment_count; ++index) {
        const double local_t = static_cast<double>(index) / static_cast<double>(segment_count);
        const double t = first_t + (last_t - first_t) * local_t;
        const double x = from.x + (to.x - from.x) * t;
        const double z = from.z + (to.z - from.z) * t;
        // Surface track is a render-time skin over the complete edited terrain
        // surface. Bridges/elevated track retain their authoritative endpoint
        // elevations and therefore remain exactly linear.
        const double elevation = terrain != nullptr && edge.elevation_mode == rail::RailElevationMode::Surface ?
            static_cast<double>(terrain->sample_render_height(x, z)) :
            from.elevation + (to.elevation - from.elevation) * t;
        if (!finite_position(x, z, elevation)) return {};
        points.push_back({x, z, elevation});
    }
    return points;
}

double station_heading(const rail::RailNetwork& network, const rail::RailStation& station) {
    // Station ports are real, canonical east-west RailNodes in the first
    // playable station slice.  Do not rotate only the render asset toward an
    // approach edge: that would make a visible platform disagree with the
    // places a player can snap and route to.
    (void)network;
    (void)station;
    return 0.0;
}

void stop_marker(RoadRenderMesh& mesh, double x, double z, double elevation, double radius,
    const float color[4], std::uint8_t visual_code, double height_offset) {
    if (!finite_position(x, z, elevation) || !std::isfinite(radius) || radius <= 0.0) return;
    constexpr std::size_t sides = 12U;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.vertices.push_back({{static_cast<float>(x), static_cast<float>(elevation + height_offset),
        static_cast<float>(z)}, {color[0], color[1], color[2], color[3]}});
    mesh.structural_values.push_back(visual_code);
    for (std::size_t index = 0U; index < sides; ++index) {
        const double angle = static_cast<double>(index) * 6.28318530717958647692 /
            static_cast<double>(sides);
        mesh.vertices.push_back({{static_cast<float>(x + std::cos(angle) * radius),
            static_cast<float>(elevation + height_offset),
            static_cast<float>(z + std::sin(angle) * radius)},
            {color[0], color[1], color[2], color[3]}});
        mesh.structural_values.push_back(visual_code);
    }
    for (std::size_t index = 0U; index < sides; ++index) {
        const auto next = static_cast<std::uint32_t>((index + 1U) % sides);
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U + static_cast<std::uint32_t>(index),
            base + 1U + next});
    }
}

} // namespace

RoadRenderMesh build_rail_mesh(const rail::RailNetwork& network, double visual_time_seconds,
    const terrain::TerrainHeightfield* terrain, const RoadRenderBounds* render_bounds) {
    // Kept in the signature for compatibility.  All time-varying service
    // geometry is emitted by build_rail_service_train_visuals() below so this
    // result remains safe to cache across train poses.
    (void)visual_time_seconds;
    RoadRenderMesh mesh;
    const float track_color[] = {0.10F, 0.12F, 0.15F, 1.0F};
    const float ballast_color[] = {0.20F, 0.17F, 0.15F, 1.0F};
    const float sleeper_color[] = {0.30F, 0.23F, 0.17F, 1.0F};
    const float rail_color[] = {0.66F, 0.70F, 0.73F, 1.0F};
    const float station_color[] = {0.56F, 0.59F, 0.60F, 1.0F};
    const float platform_edge_color[] = {0.92F, 0.70F, 0.12F, 1.0F};
    const float depot_color[] = {0.92F, 0.62F, 0.18F, 1.0F};
    for (const auto& edge : network.edges()) {
        const auto from = std::find_if(network.nodes().begin(), network.nodes().end(), [&edge](const auto& node) { return node.id == edge.from; });
        const auto to = std::find_if(network.nodes().begin(), network.nodes().end(), [&edge](const auto& node) { return node.id == edge.to; });
        if (from == network.nodes().end() || to == network.nodes().end() || !edge.enabled ||
            edge.station_internal || edge.elevation_mode == rail::RailElevationMode::Underground) continue;
        const auto path = edge_path(edge, *from, *to, terrain, render_bounds);
        if (path.size() < 2U) continue;
        for (std::size_t index = 1U; index < path.size(); ++index) {
            const auto& first = path[index - 1U];
            const auto& second = path[index];
            quad(mesh, first.x, first.z, first.elevation, second.x, second.z, second.elevation,
                0.92, ballast_color, rail_track_visual_code);
            offset_ribbon(mesh, first, second, 0.0, 0.15, track_color, rail_track_visual_code, 0.050);
            offset_ribbon(mesh, first, second, -0.36, 0.035, rail_color, rail_track_visual_code, 0.085);
            offset_ribbon(mesh, first, second, 0.36, 0.035, rail_color, rail_track_visual_code, 0.085);
            const double length = std::hypot(second.x - first.x, second.z - first.z);
            const auto sleeper_count = std::min<std::size_t>(64U,
                std::max<std::size_t>(1U, static_cast<std::size_t>(std::ceil(length / 3.0))));
            for (std::size_t sleeper_index = 0U; sleeper_index <= sleeper_count; ++sleeper_index)
                sleeper(mesh, first, second, static_cast<double>(sleeper_index) /
                    static_cast<double>(sleeper_count), sleeper_color, rail_track_visual_code);
        }
    }
    for (const auto& station : network.stations()) {
        if (!point_in_bounds(station.x, station.z, render_bounds)) continue;
        const double elevation = terrain != nullptr && station.elevation_mode == rail::RailElevationMode::Surface ?
            terrain->sample_render_height(station.x, station.z) : station.elevation;
        const double heading = station_heading(network, station);
        const auto platform_count = std::max(1U, std::min(station.platforms, 8U));
        const double tx = std::cos(heading);
        const double tz = std::sin(heading);
        const double nx = -tz;
        const double nz = tx;
        if (!station.document_revision.bound()) {
            // Generic stations own their complete base visual.  A bound fixed
            // recipe is emitted by RailVerticalSliceRuntime instead, so it
            // must not receive a second overlapping platform/track body here.
            const float station_ballast[] = {0.20F, 0.17F, 0.15F, 1.0F};
            const float station_track[] = {0.10F, 0.12F, 0.15F, 1.0F};
            const float station_rail[] = {0.66F, 0.70F, 0.73F, 1.0F};
            const float station_sleeper[] = {0.30F, 0.23F, 0.17F, 1.0F};
            for (const double track_offset : std::array<double, 2U>{
                     -rail::rail_standard_station_track_offset,
                     rail::rail_standard_station_track_offset}) {
                const RailPathSample first{station.x + nx * track_offset - tx * rail::rail_standard_station_half_length,
                    station.z + nz * track_offset - tz * rail::rail_standard_station_half_length, elevation};
                const RailPathSample second{station.x + nx * track_offset + tx * rail::rail_standard_station_half_length,
                    station.z + nz * track_offset + tz * rail::rail_standard_station_half_length, elevation};
                quad(mesh, first.x, first.z, first.elevation, second.x, second.z, second.elevation,
                    0.92, station_ballast, rail_track_visual_code);
                offset_ribbon(mesh, first, second, 0.0, 0.15, station_track, rail_track_visual_code, 0.050);
                offset_ribbon(mesh, first, second, -0.36, 0.035, station_rail, rail_track_visual_code, 0.085);
                offset_ribbon(mesh, first, second, 0.36, 0.035, station_rail, rail_track_visual_code, 0.085);
                for (std::size_t sleeper_index = 0U; sleeper_index <= 7U; ++sleeper_index)
                    sleeper(mesh, first, second, static_cast<double>(sleeper_index) / 7.0,
                        station_sleeper, rail_track_visual_code);
            }
            const double platform_spacing = platform_count == 2U ? 6.4 : 3.0;
            for (std::uint32_t platform = 0U; platform < platform_count; ++platform) {
                const double offset = (static_cast<double>(platform) -
                    static_cast<double>(platform_count - 1U) * 0.5) * platform_spacing;
                oriented_platform(mesh, station.x, station.z, elevation, heading,
                    18.0, 1.15, station_color, rail_station_visual_code, offset, 0.08,
                    rail_station_concrete_surface << road_render_surface_shift);
                oriented_platform(mesh, station.x, station.z, elevation, heading,
                    17.2, 0.055, platform_edge_color, rail_station_visual_code,
                    offset + (platform == 0U ? -0.92 : 0.92), 0.125,
                    rail_station_tile_surface << road_render_surface_shift);
            }
            box(mesh, station.x, station.z, elevation + 0.02, 0.22F, platform_edge_color,
                rail_station_visual_code, rail_station_tactile_dot_surface << road_render_surface_shift);
        }
        // Each of the two station tracks owns a visible boarding target. The
        // neutral cyan rings make a bare station legible; service planning
        // draws its own route-coloured rings above them.
        const float stop_outer[] = {0.08F, 0.20F, 0.24F, 1.0F};
        const float stop_inner[] = {0.22F, 0.86F, 0.96F, 1.0F};
        for (const double track_offset : std::array<double, 2U>{
                 -rail::rail_standard_station_track_offset,
                 rail::rail_standard_station_track_offset}) {
            const double x = station.x + nx * track_offset;
            const double z = station.z + nz * track_offset;
            stop_marker(mesh, x, z, elevation, 0.52, stop_outer, rail_station_visual_code, 0.145);
            stop_marker(mesh, x, z, elevation, 0.30, stop_inner, rail_station_visual_code, 0.155);
        }
    }
    for (const auto& depot : network.depots()) {
        if (!point_in_bounds(depot.x, depot.z, render_bounds)) continue;
        const double elevation = terrain != nullptr ? terrain->sample_render_height(depot.x, depot.z) : depot.elevation;
        box(mesh, depot.x, depot.z, elevation, 0.42F, depot_color, rail_depot_visual_code);
    }
    return mesh;
}

RoadRenderMesh build_rail_service_train_visuals(const rail::RailNetwork& network,
    double visual_time_seconds, const terrain::TerrainHeightfield* terrain,
    const RoadRenderBounds* render_bounds) {
    RoadRenderMesh mesh;
    const double safe_visual_time = std::isfinite(visual_time_seconds) ? std::max(0.0, visual_time_seconds) : 0.0;
    for (const auto& service : network.services()) {
        if (service.state != rail::RailOperatingState::Active || service.assigned_trainsets == 0U) continue;
        for (std::uint32_t train = 0; train < std::min(service.assigned_trainsets, 32U); ++train) {
            if (service.route_edges.empty()) continue;
            const auto edge_index = static_cast<std::size_t>(std::fmod(safe_visual_time *
                std::max(0.1, service.frequency_per_hour * 0.05) + train,
                static_cast<double>(service.route_edges.size())));
            const auto edge_id = service.route_edges[edge_index];
            const auto edge = std::find_if(network.edges().begin(), network.edges().end(), [edge_id](const auto& value) { return value.id == edge_id; });
            if (edge == network.edges().end()) continue;
            const auto from = std::find_if(network.nodes().begin(), network.nodes().end(), [edge](const auto& node) { return node.id == edge->from; });
            const auto to = std::find_if(network.nodes().begin(), network.nodes().end(), [edge](const auto& node) { return node.id == edge->to; });
            if (from == network.nodes().end() || to == network.nodes().end() || edge->elevation_mode == rail::RailElevationMode::Underground) continue;
            const double t = std::fmod(safe_visual_time * std::max(0.1, service.frequency_per_hour * 0.002) +
                static_cast<double>(train) / std::max(1U, service.assigned_trainsets), 1.0);
            const float color[] = {static_cast<float>(service.color_r), static_cast<float>(service.color_g), static_cast<float>(service.color_b), 1.0F};
            const double x = from->x + (to->x - from->x) * t;
            const double z = from->z + (to->z - from->z) * t;
            if (!point_in_bounds(x, z, render_bounds)) continue;
            const double elevation = terrain != nullptr && edge->elevation_mode == rail::RailElevationMode::Surface ?
                terrain->sample_render_height(x, z) : from->elevation + (to->elevation - from->elevation) * t;
            box(mesh, x, z, elevation, 0.20F, color, rail_train_visual_code);
        }
    }
    return mesh;
}

RoadRenderMesh build_rail_preview_mesh(std::span<const double> x_positions,
    std::span<const double> z_positions, bool double_track,
    rail::RailElevationMode elevation_mode, const terrain::TerrainHeightfield* terrain) {
    RoadRenderMesh mesh;
    if (x_positions.size() != z_positions.size() || x_positions.size() < 2U ||
        x_positions.size() > 64U) return mesh;
    const float ballast[] = {0.18F, 0.42F, 0.52F, 0.78F};
    const float rail_color[] = {0.50F, 0.90F, 0.98F, 0.95F};
    const double vertical_offset = elevation_mode == rail::RailElevationMode::Elevated ? 6.0 :
        elevation_mode == rail::RailElevationMode::Underground ? -6.0 : 0.0;
    for (std::size_t segment = 1U; segment < x_positions.size(); ++segment) {
        const auto height_at = [&](std::size_t index) {
            const double base = terrain != nullptr ? static_cast<double>(terrain->sample_render_height(
                x_positions[index], z_positions[index])) : 0.0;
            return base + vertical_offset;
        };
        const RailPathSample first{x_positions[segment - 1U], z_positions[segment - 1U], height_at(segment - 1U)};
        const RailPathSample second{x_positions[segment], z_positions[segment], height_at(segment)};
        const std::array<double, 2> offsets = double_track ? std::array<double, 2>{-2.2, 2.2} :
            std::array<double, 2>{0.0, 0.0};
        const std::size_t count = double_track ? 2U : 1U;
        for (std::size_t track = 0U; track < count; ++track) {
            offset_ribbon(mesh, first, second, offsets[track], 0.72, ballast, rail_track_visual_code, 0.10);
            offset_ribbon(mesh, first, second, offsets[track] - 0.36, 0.055, rail_color, rail_track_visual_code, 0.16);
            offset_ribbon(mesh, first, second, offsets[track] + 0.36, 0.055, rail_color, rail_track_visual_code, 0.16);
        }
    }
    return mesh;
}

RoadRenderMesh build_rail_service_preview_mesh(const rail::RailNetwork& network,
    std::span<const rail::RailEdgeId> route_edges, std::span<const rail::RailServiceStop> stops,
    const std::array<float, 4>& color, const terrain::TerrainHeightfield* terrain) {
    RoadRenderMesh mesh;
    const float route_casing[] = {0.03F, 0.08F, 0.11F, 0.88F};
    const float route_core[] = {color[0], color[1], color[2], color[3]};
    const float route_center[] = {0.94F, 0.98F, 1.0F, 0.96F};
    for (const auto edge_id : route_edges) {
        const auto edge = std::find_if(network.edges().begin(), network.edges().end(),
            [edge_id](const auto& candidate) { return candidate.id == edge_id; });
        if (edge == network.edges().end() || !edge->enabled ||
            edge->elevation_mode == rail::RailElevationMode::Underground) continue;
        const auto from = std::find_if(network.nodes().begin(), network.nodes().end(),
            [edge](const auto& node) { return node.id == edge->from; });
        const auto to = std::find_if(network.nodes().begin(), network.nodes().end(),
            [edge](const auto& node) { return node.id == edge->to; });
        if (from == network.nodes().end() || to == network.nodes().end()) continue;
        const auto path = edge_path(*edge, *from, *to, terrain, nullptr);
        for (std::size_t index = 1U; index < path.size(); ++index) {
            const auto& first = path[index - 1U];
            const auto& second = path[index];
            offset_ribbon(mesh, first, second, 0.0, 0.68, route_casing, rail_track_visual_code, 0.175);
            offset_ribbon(mesh, first, second, 0.0, 0.47, route_core, rail_track_visual_code, 0.185);
            offset_ribbon(mesh, first, second, 0.0, 0.065, route_center, rail_track_visual_code, 0.195);
        }
    }
    for (const auto& requested_stop : stops) {
        const auto resolved_stop = network.resolve_service_stop(requested_stop);
        if (!resolved_stop) continue;
        const auto physical_stop = network.station_stop(resolved_stop->station_id,
            resolved_stop->track_index);
        if (!physical_stop || physical_stop->node_id != resolved_stop->stop_node_id) continue;
        const double elevation = terrain != nullptr &&
                physical_stop->elevation_mode == rail::RailElevationMode::Surface ?
            terrain->sample_render_height(physical_stop->x, physical_stop->z) :
            physical_stop->elevation;
        stop_marker(mesh, physical_stop->x, physical_stop->z, elevation, 0.66,
            route_casing, rail_track_visual_code, 0.205);
        stop_marker(mesh, physical_stop->x, physical_stop->z, elevation, 0.45,
            route_core, rail_track_visual_code, 0.215);
        stop_marker(mesh, physical_stop->x, physical_stop->z, elevation, 0.19,
            route_center, rail_track_visual_code, 0.225);
    }
    return mesh;
}

RoadRenderMesh build_rail_service_preview_mesh(const rail::RailNetwork& network,
    std::span<const rail::RailEdgeId> route_edges, std::span<const rail::RailStationId> stops,
    const std::array<float, 4>& color, const terrain::TerrainHeightfield* terrain) {
    std::vector<rail::RailServiceStop> explicit_stops;
    explicit_stops.reserve(stops.size());
    for (const auto station_id : stops) {
        rail::RailServiceStop stop{};
        stop.station_id = station_id;
        if (const auto resolved = network.resolve_service_stop(stop))
            explicit_stops.push_back(*resolved);
    }
    return build_rail_service_preview_mesh(network, route_edges, explicit_stops, color, terrain);
}

namespace {
constexpr std::size_t prism_vertex_count = 8U;
constexpr std::size_t prism_index_count = 36U;
constexpr std::size_t side_band_vertex_count = 8U;
constexpr std::size_t side_band_index_count = 12U;
constexpr std::size_t commuter_vertex_count = prism_vertex_count + side_band_vertex_count;
constexpr std::size_t commuter_index_count = prism_index_count + side_band_index_count;

static_assert(maximum_commuter_visual_cars * commuter_vertex_count <=
    std::numeric_limits<std::uint32_t>::max());

bool reserve_prisms(RoadRenderMesh& mesh, std::size_t prism_count) {
    if (prism_count > mesh.vertices.max_size() / prism_vertex_count ||
        prism_count > mesh.indices.max_size() / prism_index_count ||
        prism_count > mesh.structural_values.max_size() / prism_vertex_count) {
        return false;
    }
    const std::size_t vertex_count = prism_count * prism_vertex_count;
    const std::size_t index_count = prism_count * prism_index_count;
    if (vertex_count > std::numeric_limits<std::uint32_t>::max()) return false;
    mesh.vertices.reserve(vertex_count);
    mesh.indices.reserve(index_count);
    mesh.structural_values.reserve(vertex_count);
    return true;
}

bool reserve_commuter_visual(RoadRenderMesh& mesh, std::size_t car_count) {
    if (car_count > mesh.vertices.max_size() / commuter_vertex_count ||
        car_count > mesh.indices.max_size() / commuter_index_count ||
        car_count > mesh.structural_values.max_size() / commuter_vertex_count) {
        return false;
    }
    const std::size_t vertex_count = car_count * commuter_vertex_count;
    const std::size_t index_count = car_count * commuter_index_count;
    if (vertex_count > std::numeric_limits<std::uint32_t>::max()) return false;
    mesh.vertices.reserve(vertex_count);
    mesh.indices.reserve(index_count);
    mesh.structural_values.reserve(vertex_count);
    return true;
}

bool prism_fits_float(double x, double z, double y, double length, double width,
    double height) {
    constexpr double maximum_float = static_cast<double>(std::numeric_limits<float>::max());
    if (!std::isfinite(x) || !std::isfinite(z) || !std::isfinite(y) ||
        !std::isfinite(length) || !std::isfinite(width) || !std::isfinite(height) ||
        length <= 0.0 || width <= 0.0 || height <= 0.0) {
        return false;
    }
    const double horizontal_radius = length * 0.5 + width * 0.5;
    return std::isfinite(horizontal_radius) && horizontal_radius <= maximum_float &&
        std::abs(x) <= maximum_float - horizontal_radius &&
        std::abs(z) <= maximum_float - horizontal_radius &&
        std::abs(y) <= maximum_float - height;
}

void oriented_prism(RoadRenderMesh& mesh, double x, double z, double y, double heading,
    double length, double width, double height, const float color[4], std::uint8_t code,
    std::uint32_t road_flags = 0U) {
    const double cosine = std::cos(heading);
    const double sine = std::sin(heading);
    const double half_length = length * 0.5;
    const double half_width = width * 0.5;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    for (int upper = 0; upper < 2; ++upper) {
        for (int corner = 0; corner < 4; ++corner) {
            const double local_x = (corner == 0 || corner == 3) ? -half_length : half_length;
            const double local_z = corner < 2 ? -half_width : half_width;
            mesh.vertices.push_back({{static_cast<float>(x + local_x * cosine - local_z * sine),
                static_cast<float>(y + upper * height),
                static_cast<float>(z + local_x * sine + local_z * cosine)},
                {color[0], color[1], color[2], color[3]}, {}, 0U, road_flags});
            mesh.structural_values.push_back(code);
        }
    }
    constexpr std::uint32_t faces[] = {0,1,2,0,2,3,4,6,5,4,7,6,0,4,5,0,5,1,
        1,5,6,1,6,2,2,6,7,2,7,3,3,7,4,3,4,0};
    for (const auto index : faces) mesh.indices.push_back(base + index);
}

void oriented_side_band(RoadRenderMesh& mesh, double x, double z, double y, double heading,
    double length, double width, double height, const float color[4], std::uint8_t code) {
    const double cosine = std::cos(heading);
    const double sine = std::sin(heading);
    const double half_length = length * 0.5;
    const double half_width = width * 0.5;
    const auto append_vertex = [&](double local_x, double local_z, double local_y) {
        mesh.vertices.push_back({{static_cast<float>(x + local_x * cosine - local_z * sine),
            static_cast<float>(y + local_y),
            static_cast<float>(z + local_x * sine + local_z * cosine)},
            {color[0], color[1], color[2], color[3]}});
        mesh.structural_values.push_back(code);
    };

    const auto negative_side = static_cast<std::uint32_t>(mesh.vertices.size());
    append_vertex(-half_length, -half_width, 0.0);
    append_vertex(-half_length, -half_width, height);
    append_vertex(half_length, -half_width, height);
    append_vertex(half_length, -half_width, 0.0);
    mesh.indices.insert(mesh.indices.end(), {negative_side, negative_side + 1U,
        negative_side + 2U, negative_side, negative_side + 2U, negative_side + 3U});

    const auto positive_side = static_cast<std::uint32_t>(mesh.vertices.size());
    append_vertex(-half_length, half_width, 0.0);
    append_vertex(half_length, half_width, 0.0);
    append_vertex(half_length, half_width, height);
    append_vertex(-half_length, half_width, height);
    mesh.indices.insert(mesh.indices.end(), {positive_side, positive_side + 1U,
        positive_side + 2U, positive_side, positive_side + 2U, positive_side + 3U});
}

bool valid_placement(const RailPresetPlacement& placement) {
    return std::isfinite(placement.x) && std::isfinite(placement.z) &&
        std::isfinite(placement.elevation) && std::isfinite(placement.heading_radians);
}
}

RoadRenderMesh build_commuter_train_visual(const rail::TrainDocument& train,
    const RailPresetPlacement& placement) {
    RoadRenderMesh mesh;
    if (!valid_placement(placement) || train.cars.size() > maximum_commuter_visual_cars ||
        !rail::validate_train(train, nullptr)) return mesh;

    double validation_cursor = 0.0;
    for (const auto& car : train.cars) {
        const double center = validation_cursor + car.length * 0.5;
        const double x = placement.x + std::cos(placement.heading_radians) * center;
        const double z = placement.z + std::sin(placement.heading_radians) * center;
        if (!prism_fits_float(x, z, placement.elevation, car.length, 2.95, 3.62) ||
            !prism_fits_float(x, z, placement.elevation + 1.15,
                car.length + 0.02, 2.97, 0.32)) {
            return {};
        }
        validation_cursor += car.length + 0.35;
        if (!std::isfinite(validation_cursor)) return {};
    }
    if (!reserve_commuter_visual(mesh, train.cars.size())) return {};

    const float silver[] = {0.70F, 0.74F, 0.76F, 1.0F};
    const float orange[] = {0.95F, 0.35F, 0.04F, 1.0F};
    double cursor = 0.0;
    for (const auto& car : train.cars) {
        const double center = cursor + car.length * 0.5;
        const double x = placement.x + std::cos(placement.heading_radians) * center;
        const double z = placement.z + std::sin(placement.heading_radians) * center;
        oriented_prism(mesh, x, z, placement.elevation, placement.heading_radians,
            car.length, 2.95, 3.62, silver, rail_train_visual_code);
        // Keep the livery outside the body instead of intersecting it. Two
        // authored side panels remain visible from either camera side without
        // adding a material pass or a draw call.
        oriented_side_band(mesh, x, z, placement.elevation + 1.15,
            placement.heading_radians, car.length + 0.02, 2.97, 0.32,
            orange, rail_train_visual_code);
        cursor += car.length + 0.35;
    }
    return mesh;
}

RoadRenderMesh build_station_preset_visual(const rail::StationRuntimeDescriptor& station,
    const RailPresetPlacement& placement) {
    RoadRenderMesh mesh;
    if (!valid_placement(placement) ||
        station.components.size() > maximum_station_visual_components) return mesh;
    if (std::any_of(station.components.begin(), station.components.end(), [](const auto& component) {
        return !std::isfinite(component.elevation);
    })) return mesh;

    const std::size_t platform_count = static_cast<std::size_t>(std::count_if(
        station.components.begin(), station.components.end(), [](const auto& component) {
            return component.type == rail::StationComponentType::Platform;
        }));
    const std::size_t prism_count = static_cast<std::size_t>(std::count_if(
        station.components.begin(), station.components.end(), [](const auto& component) {
            return component.type == rail::StationComponentType::Platform ||
                component.type == rail::StationComponentType::Track ||
                component.type == rail::StationComponentType::Concourse ||
                component.type == rail::StationComponentType::Entrance;
        }));
    if (platform_count > (std::numeric_limits<std::size_t>::max() - prism_count) / 2U ||
        !reserve_prisms(mesh, prism_count + platform_count * 2U)) return {};

    const float platform_color[] = {0.56F, 0.58F, 0.60F, 1.0F};
    const float tactile_color[] = {0.86F, 0.66F, 0.08F, 1.0F};
    const float track_color[] = {0.16F, 0.19F, 0.24F, 1.0F};
    const float building_color[] = {0.46F, 0.48F, 0.50F, 1.0F};
    constexpr double station_track_length = rail::rail_standard_station_half_length * 2.0;
    constexpr double station_platform_length = station_track_length - 3.0;
    constexpr double station_tactile_length = station_platform_length - 0.8;
    std::size_t platform_index = 0;
    std::size_t track_index = 0;
    const auto station_surface_flags = [](std::uint32_t surface) noexcept {
        return surface << road_render_surface_shift;
    };
    for (const auto& component : station.components) {
        if (component.type == rail::StationComponentType::Platform) {
            const double side = platform_index++ % 2 == 0 ? -3.2 : 3.2;
            const double track_side = side < 0.0 ? side + 1.18 : side - 1.18;
            oriented_prism(mesh, placement.x - std::sin(placement.heading_radians) * side,
                placement.z + std::cos(placement.heading_radians) * side,
                placement.elevation + component.elevation, placement.heading_radians,
                station_platform_length, 3.0, 0.35, platform_color, rail_station_visual_code,
                station_surface_flags(rail_station_tile_surface));
            oriented_prism(mesh, placement.x - std::sin(placement.heading_radians) * track_side,
                placement.z + std::cos(placement.heading_radians) * track_side,
                placement.elevation + component.elevation + 0.36, placement.heading_radians,
                station_tactile_length, 0.34, 0.025, tactile_color, rail_station_visual_code,
                station_surface_flags(rail_station_tactile_dot_surface));
            oriented_prism(mesh, placement.x - std::sin(placement.heading_radians) * side,
                placement.z + std::cos(placement.heading_radians) * side,
                placement.elevation + component.elevation + 0.39, placement.heading_radians,
                6.0, 1.45, 0.022, tactile_color, rail_station_visual_code,
                station_surface_flags(rail_station_tactile_stripe_surface));
        } else if (component.type == rail::StationComponentType::Track) {
            const double side = track_index++ % 2 == 0 ?
                -rail::rail_standard_station_track_offset :
                rail::rail_standard_station_track_offset;
            oriented_prism(mesh, placement.x - std::sin(placement.heading_radians) * side,
                placement.z + std::cos(placement.heading_radians) * side,
                placement.elevation + component.elevation, placement.heading_radians,
                station_track_length, 0.18, 0.12, track_color, rail_track_visual_code);
        } else if (component.type == rail::StationComponentType::Concourse ||
            component.type == rail::StationComponentType::Entrance) {
            const double length = component.type == rail::StationComponentType::Concourse ? 18.0 : 5.0;
            const auto surface = component.type == rail::StationComponentType::Concourse ?
                rail_station_tile_surface : rail_station_concrete_surface;
            oriented_prism(mesh, placement.x, placement.z,
                placement.elevation + component.elevation, placement.heading_radians,
                length, 7.0, 2.8, building_color, rail_station_visual_code,
                station_surface_flags(surface));
        }
    }
    return mesh;
}

} // namespace metroplex::graphics
