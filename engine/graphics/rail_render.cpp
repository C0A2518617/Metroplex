#include "engine/graphics/rail_render.h"

#include <algorithm>
#include <cmath>

namespace metroplex::graphics {
namespace {

void quad(RoadRenderMesh& mesh, float x0, float z0, float y0, float x1, float z1, float y1, float width, const float color[4]) {
    const float dx = x1 - x0; const float dz = z1 - z0; const float length = std::max(0.001F, std::hypot(dx, dz));
    const float nx = -dz / length * width; const float nz = dx / length * width;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.vertices.push_back({{x0 - nx, y0 + 0.04F, z0 - nz}, {color[0], color[1], color[2], color[3]}});
    mesh.vertices.push_back({{x0 + nx, y0 + 0.04F, z0 + nz}, {color[0], color[1], color[2], color[3]}});
    mesh.vertices.push_back({{x1 + nx, y1 + 0.04F, z1 + nz}, {color[0], color[1], color[2], color[3]}});
    mesh.vertices.push_back({{x1 - nx, y1 + 0.04F, z1 - nz}, {color[0], color[1], color[2], color[3]}});
    mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
}

void box(RoadRenderMesh& mesh, double x, double z, double y, float size, const float color[4]) {
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    const float left = static_cast<float>(x) - size; const float right = static_cast<float>(x) + size;
    const float top = static_cast<float>(z) - size; const float bottom = static_cast<float>(z) + size;
    mesh.vertices.push_back({{left, static_cast<float>(y) + 0.08F, top}, {color[0], color[1], color[2], color[3]}});
    mesh.vertices.push_back({{right, static_cast<float>(y) + 0.08F, top}, {color[0], color[1], color[2], color[3]}});
    mesh.vertices.push_back({{right, static_cast<float>(y) + 0.08F, bottom}, {color[0], color[1], color[2], color[3]}});
    mesh.vertices.push_back({{left, static_cast<float>(y) + 0.08F, bottom}, {color[0], color[1], color[2], color[3]}});
    mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
}

} // namespace

RoadRenderMesh build_rail_mesh(const rail::RailNetwork& network, double visual_time_seconds) {
    RoadRenderMesh mesh;
    const float track_color[] = {0.16F, 0.19F, 0.24F, 1.0F};
    const float station_color[] = {0.20F, 0.85F, 0.90F, 1.0F};
    const float depot_color[] = {0.92F, 0.62F, 0.18F, 1.0F};
    for (const auto& edge : network.edges()) {
        const auto from = std::find_if(network.nodes().begin(), network.nodes().end(), [&edge](const auto& node) { return node.id == edge.from; });
        const auto to = std::find_if(network.nodes().begin(), network.nodes().end(), [&edge](const auto& node) { return node.id == edge.to; });
        if (from == network.nodes().end() || to == network.nodes().end() || !edge.enabled || edge.elevation_mode == rail::RailElevationMode::Underground) continue;
        quad(mesh, static_cast<float>(from->x), static_cast<float>(from->z), static_cast<float>(from->elevation), static_cast<float>(to->x), static_cast<float>(to->z), static_cast<float>(to->elevation), 0.10F, track_color);
        const float tie_color[] = {0.48F, 0.36F, 0.25F, 1.0F};
        quad(mesh, static_cast<float>(from->x), static_cast<float>(from->z), static_cast<float>(from->elevation) + 0.01F, static_cast<float>(to->x), static_cast<float>(to->z), static_cast<float>(to->elevation) + 0.01F, 0.18F, tie_color);
    }
    for (const auto& station : network.stations()) box(mesh, station.x, station.z, station.elevation, 0.32F, station_color);
    for (const auto& depot : network.depots()) box(mesh, depot.x, depot.z, depot.elevation, 0.42F, depot_color);
    for (const auto& service : network.services()) {
        if (service.state != rail::RailOperatingState::Active || service.assigned_trainsets == 0U) continue;
        for (std::uint32_t train = 0; train < std::min(service.assigned_trainsets, 32U); ++train) {
            if (service.route_edges.empty()) continue;
            const auto edge_index = static_cast<std::size_t>(std::fmod(visual_time_seconds * std::max(0.1, service.frequency_per_hour * 0.05) + train, static_cast<double>(service.route_edges.size())));
            const auto edge_id = service.route_edges[edge_index];
            const auto edge = std::find_if(network.edges().begin(), network.edges().end(), [edge_id](const auto& value) { return value.id == edge_id; });
            if (edge == network.edges().end()) continue;
            const auto from = std::find_if(network.nodes().begin(), network.nodes().end(), [edge](const auto& node) { return node.id == edge->from; });
            const auto to = std::find_if(network.nodes().begin(), network.nodes().end(), [edge](const auto& node) { return node.id == edge->to; });
            if (from == network.nodes().end() || to == network.nodes().end() || edge->elevation_mode == rail::RailElevationMode::Underground) continue;
            const double t = std::fmod(visual_time_seconds * std::max(0.1, service.frequency_per_hour * 0.002) + static_cast<double>(train) / std::max(1U, service.assigned_trainsets), 1.0);
            const float color[] = {static_cast<float>(service.color_r), static_cast<float>(service.color_g), static_cast<float>(service.color_b), 1.0F};
            box(mesh, from->x + (to->x - from->x) * t, from->z + (to->z - from->z) * t, from->elevation + (to->elevation - from->elevation) * t, 0.20F, color);
        }
    }
    return mesh;
}

} // namespace metroplex::graphics
