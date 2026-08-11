#include "engine/graphics/road_render.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace metroplex::graphics {
namespace {
constexpr double epsilon = 1.0e-9;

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
}

double road_visual_width(transport::RoadProfile profile) noexcept {
    switch (profile) {
    case transport::RoadProfile::Local: return 0.8;
    case transport::RoadProfile::Arterial: return 1.35;
    case transport::RoadProfile::HighCapacity: return 2.0;
    }
    return 0.8;
}

RoadDebugColor road_traffic_color(double vc) noexcept {
    if (!std::isfinite(vc) || vc <= 0.5) return {0.20f, 0.72f, 0.38f, 1.0f};
    if (vc <= 0.8) return {0.72f, 0.82f, 0.22f, 1.0f};
    if (vc <= 1.0) return {0.98f, 0.66f, 0.12f, 1.0f};
    if (vc <= 1.5) return {0.96f, 0.30f, 0.12f, 1.0f};
    return {0.72f, 0.08f, 0.16f, 1.0f};
}

RoadRenderMesh build_road_segment_mesh(const transport::RoadNetworkSource& source,
    const transport::RoadSourceSegment& segment, const transport::RoadSegmentTrafficStats* traffic) {
    RoadRenderMesh mesh;
    const auto* from = source.find_node(segment.from_node);
    const auto* to = source.find_node(segment.to_node);
    if (!from || !to) return mesh;
    const auto points = transport::segment_centerline(segment, from->position, to->position);
    if (points.size() < 2) return mesh;
    const auto color = traffic ? road_traffic_color(traffic->combined_vc) : road_traffic_color(0.0);
    const double half_width = road_visual_width(segment.profile) * 0.5;
    const float elevation = segment.grade == transport::RoadGrade::GradeSeparated ? 0.18f : 0.0f;
    mesh.vertices.reserve(points.size() * 2U);
    mesh.indices.reserve((points.size() - 1U) * 6U);
    for (std::size_t i = 0; i < points.size(); ++i) {
        const auto& previous = points[i == 0 ? 0 : i - 1U];
        const auto& next = points[i + 1U < points.size() ? i + 1U : i];
        double tx = next.x - previous.x;
        double ty = next.y - previous.y;
        const double length = std::hypot(tx, ty);
        if (length <= epsilon) { tx = 1.0; ty = 0.0; } else { tx /= length; ty /= length; }
        const double nx = -ty * half_width;
        const double ny = tx * half_width;
        const auto append = [&](double side) {
            mesh.vertices.push_back({{static_cast<float>(points[i].x + nx * side), elevation,
                static_cast<float>(points[i].y + ny * side)}, {color.r, color.g, color.b, color.a}});
        };
        append(-1.0);
        append(1.0);
    }
    for (std::uint32_t i = 0; i + 1U < static_cast<std::uint32_t>(points.size()); ++i) {
        const std::uint32_t base = i * 2U;
        mesh.indices.insert(mesh.indices.end(), {base, base + 2U, base + 1U, base + 1U, base + 2U, base + 3U});
    }
    return mesh;
}

void RoadRenderCache::mark_created(transport::RoadSegmentId id) { dirty_.insert(id); removed_.erase(id); }
void RoadRenderCache::mark_modified(transport::RoadSegmentId id) { dirty_.insert(id); }
void RoadRenderCache::mark_removed(transport::RoadSegmentId id) { removed_.insert(id); dirty_.erase(id); }
void RoadRenderCache::mark_all_dirty(const transport::RoadNetworkSource& source) {
    for (const auto& segment : source.segments()) dirty_.insert(segment.id);
    for (const auto& [id, unused] : segment_meshes_) { (void)unused; if (!source.find_segment(id)) removed_.insert(id); }
}

const RoadRenderMetrics& RoadRenderCache::rebuild(const transport::RoadNetworkSource& source, const transport::RoadNetwork* network) {
    const auto start = std::chrono::steady_clock::now();
    const std::size_t dirty_count = dirty_.size() + removed_.size();
    for (const auto id : removed_) segment_meshes_.erase(id);
    for (const auto id : dirty_) {
        const auto* segment = source.find_segment(id);
        if (!segment) { segment_meshes_.erase(id); continue; }
        transport::RoadSegmentTrafficStats stats{};
        const auto* stats_ptr = network ? &(stats = network->segment_statistics(id)) : nullptr;
        segment_meshes_[id] = build_road_segment_mesh(source, *segment, stats_ptr);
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
        for (const auto index : part.indices) combined_.indices.push_back(base + index);
    }
    metrics_.segments = segment_meshes_.size();
    metrics_.vertices = combined_.vertices.size();
    metrics_.indices = combined_.indices.size();
    metrics_.draw_calls = combined_.indices.empty() ? 0U : 1U;
    metrics_.upload_bytes = combined_.vertices.size() * sizeof(RoadRenderVertex) + combined_.indices.size() * sizeof(std::uint32_t);
    metrics_.dirty_segments = dirty_count;
    metrics_.cpu_mesh_build_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return metrics_;
}

transport::RoadWorldPosition RoadCamera::screen_to_world(double x, double y, std::uint32_t width, std::uint32_t height) const noexcept {
    if (width == 0U || height == 0U) return {center_x, center_y};
    const double aspect = static_cast<double>(width) / static_cast<double>(height);
    return {center_x + (x / static_cast<double>(width) - 0.5) * world_height * aspect,
        center_y + (0.5 - y / static_cast<double>(height)) * world_height};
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

} // namespace metroplex::graphics
