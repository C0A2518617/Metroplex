#include "engine/graphics/rail_render.h"

#include <algorithm>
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
    double width, const float color[4], std::uint8_t visual_code) {
    if (!finite_position(x0, z0, y0) || !finite_position(x1, z1, y1) ||
        !std::isfinite(width) || !(width > 0.0)) return;
    const double dx = x1 - x0;
    const double dz = z1 - z0;
    const double length = std::hypot(dx, dz);
    if (!(length > 0.001) || !std::isfinite(length)) return;
    const double nx = -dz / length * width;
    const double nz = dx / length * width;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.vertices.push_back({{static_cast<float>(x0 - nx), static_cast<float>(y0 + 0.04),
        static_cast<float>(z0 - nz)}, {color[0], color[1], color[2], color[3]}});
    mesh.vertices.push_back({{static_cast<float>(x0 + nx), static_cast<float>(y0 + 0.04),
        static_cast<float>(z0 + nz)}, {color[0], color[1], color[2], color[3]}});
    mesh.vertices.push_back({{static_cast<float>(x1 + nx), static_cast<float>(y1 + 0.04),
        static_cast<float>(z1 + nz)}, {color[0], color[1], color[2], color[3]}});
    mesh.vertices.push_back({{static_cast<float>(x1 - nx), static_cast<float>(y1 + 0.04),
        static_cast<float>(z1 - nz)}, {color[0], color[1], color[2], color[3]}});
    mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    mesh.structural_values.insert(mesh.structural_values.end(), 4U, visual_code);
}

void box(RoadRenderMesh& mesh, double x, double z, double y, float size, const float color[4],
    std::uint8_t visual_code) {
    if (!finite_position(x, z, y) || !std::isfinite(size) || !(size > 0.0F)) return;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    const float left = static_cast<float>(x) - size; const float right = static_cast<float>(x) + size;
    const float top = static_cast<float>(z) - size; const float bottom = static_cast<float>(z) + size;
    mesh.vertices.push_back({{left, static_cast<float>(y) + 0.08F, top}, {color[0], color[1], color[2], color[3]}});
    mesh.vertices.push_back({{right, static_cast<float>(y) + 0.08F, top}, {color[0], color[1], color[2], color[3]}});
    mesh.vertices.push_back({{right, static_cast<float>(y) + 0.08F, bottom}, {color[0], color[1], color[2], color[3]}});
    mesh.vertices.push_back({{left, static_cast<float>(y) + 0.08F, bottom}, {color[0], color[1], color[2], color[3]}});
    mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    mesh.structural_values.insert(mesh.structural_values.end(), 4U, visual_code);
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

} // namespace

RoadRenderMesh build_rail_mesh(const rail::RailNetwork& network, double visual_time_seconds,
    const terrain::TerrainHeightfield* terrain, const RoadRenderBounds* render_bounds) {
    RoadRenderMesh mesh;
    const float track_color[] = {0.16F, 0.19F, 0.24F, 1.0F};
    const float station_color[] = {0.20F, 0.85F, 0.90F, 1.0F};
    const float depot_color[] = {0.92F, 0.62F, 0.18F, 1.0F};
    for (const auto& edge : network.edges()) {
        const auto from = std::find_if(network.nodes().begin(), network.nodes().end(), [&edge](const auto& node) { return node.id == edge.from; });
        const auto to = std::find_if(network.nodes().begin(), network.nodes().end(), [&edge](const auto& node) { return node.id == edge.to; });
        if (from == network.nodes().end() || to == network.nodes().end() || !edge.enabled || edge.elevation_mode == rail::RailElevationMode::Underground) continue;
        const auto path = edge_path(edge, *from, *to, terrain, render_bounds);
        if (path.size() < 2U) continue;
        const float tie_color[] = {0.48F, 0.36F, 0.25F, 1.0F};
        for (std::size_t index = 1U; index < path.size(); ++index) {
            const auto& first = path[index - 1U];
            const auto& second = path[index];
            quad(mesh, first.x, first.z, first.elevation, second.x, second.z, second.elevation,
                0.18, tie_color, rail_track_visual_code);
            quad(mesh, first.x, first.z, first.elevation + 0.01, second.x, second.z,
                second.elevation + 0.01, 0.10, track_color, rail_track_visual_code);
        }
    }
    for (const auto& station : network.stations()) {
        if (!point_in_bounds(station.x, station.z, render_bounds)) continue;
        const double elevation = terrain != nullptr && station.elevation_mode == rail::RailElevationMode::Surface ?
            terrain->sample_render_height(station.x, station.z) : station.elevation;
        box(mesh, station.x, station.z, elevation, 0.32F, station_color, rail_station_visual_code);
    }
    for (const auto& depot : network.depots()) {
        if (!point_in_bounds(depot.x, depot.z, render_bounds)) continue;
        const double elevation = terrain != nullptr ? terrain->sample_render_height(depot.x, depot.z) : depot.elevation;
        box(mesh, depot.x, depot.z, elevation, 0.42F, depot_color, rail_depot_visual_code);
    }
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

} // namespace metroplex::graphics
