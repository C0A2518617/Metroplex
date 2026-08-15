#include "engine/graphics/road_render.h"
#include "engine/terrain/road_elevation.h"
#include "engine/terrain/road_construction.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>

namespace metroplex::graphics {
namespace {
constexpr double epsilon = 1.0e-9;
constexpr double minimum_vertical_fov = 0.5235987755982988; // 30 degrees
constexpr double maximum_vertical_fov = 0.9599310885968813; // 55 degrees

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
    return std::clamp(camera.vertical_fov, minimum_vertical_fov, maximum_vertical_fov);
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
        road_camera_minimum_pitch, road_camera_maximum_pitch);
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

transport::RoadStructuralType structure_at(const terrain::RoadStructuralProfile& profile, double distance) noexcept {
    for (const auto span : profile.spans) {
        if (distance >= span.start_distance - 1.0e-7 && distance <= span.end_distance + 1.0e-7) return span.type;
    }
    return transport::RoadStructuralType::Surface;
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

double road_edge_height(const terrain::TerrainHeightfield* heightfield,
    const transport::RoadSourceSegment& segment, double world_x, double world_z,
    double logical_height, double render_offset) noexcept {
    if (heightfield != nullptr && segment.elevation_mode == transport::RoadElevationMode::FollowTerrain &&
        segment.grade == transport::RoadGrade::AtGrade) {
        return static_cast<double>(heightfield->sample_render_height(world_x, world_z)) + render_offset;
    }
    return logical_height + render_offset;
}

void append_junction_surface(RoadRenderMesh& mesh,
    const transport::RoadNetworkSource& source, const transport::RoadSourceNode& node,
    transport::RoadSegmentId owner, const terrain::TerrainHeightfield* heightfield) {
    std::vector<transport::RoadSegmentId> at_grade_segments;
    at_grade_segments.reserve(node.connected_segments.size());
    for (const auto id : node.connected_segments) {
        const auto* connected = source.find_segment(id);
        if (connected != nullptr && connected->grade == transport::RoadGrade::AtGrade) {
            at_grade_segments.push_back(id);
        }
    }
    if (at_grade_segments.size() < 3U ||
        *std::min_element(at_grade_segments.begin(), at_grade_segments.end()) != owner) return;
    double radius = 0.0;
    transport::RoadProfile widest_profile = transport::RoadProfile::Local;
    for (const auto id : node.connected_segments) {
        const auto* connected = source.find_segment(id);
        if (connected == nullptr || connected->grade != transport::RoadGrade::AtGrade) continue;
        const double half_width = road_visual_width(connected->profile) * 0.5;
        if (half_width > radius) {
            radius = half_width;
            widest_profile = connected->profile;
        }
    }
    if (radius <= epsilon) return;
    radius *= 1.30;
    struct JunctionPoint { double x = 0.0; double z = 0.0; double angle = 0.0; };
    std::vector<JunctionPoint> outline;
    outline.reserve(node.connected_segments.size() * 2U);
    for (const auto id : node.connected_segments) {
        const auto* connected = source.find_segment(id);
        const auto* from_node = connected == nullptr ? nullptr : source.find_node(connected->from_node);
        const auto* to_node = connected == nullptr ? nullptr : source.find_node(connected->to_node);
        if (connected == nullptr || from_node == nullptr || to_node == nullptr ||
            connected->grade != transport::RoadGrade::AtGrade) continue;
        const auto centerline = transport::segment_centerline(*connected, from_node->position, to_node->position);
        if (centerline.size() < 2U) continue;
        double dx = 0.0;
        double dz = 0.0;
        if (connected->from_node == node.id) {
            dx = centerline[1U].x - centerline[0U].x;
            dz = centerline[1U].y - centerline[0U].y;
        } else {
            dx = centerline[centerline.size() - 2U].x - centerline.back().x;
            dz = centerline[centerline.size() - 2U].y - centerline.back().y;
        }
        const double length = std::hypot(dx, dz);
        if (length <= epsilon) continue;
        dx /= length;
        dz /= length;
        const double half_width = road_visual_width(connected->profile) * 0.5;
        const double center_x = node.position.x + dx * radius;
        const double center_z = node.position.y + dz * radius;
        for (const double side : {-1.0, 1.0}) {
            const double x = center_x - dz * half_width * side;
            const double z = center_z + dx * half_width * side;
            outline.push_back({x, z, std::atan2(z - node.position.y, x - node.position.x)});
        }
    }
    if (outline.size() < 3U) return;
    std::sort(outline.begin(), outline.end(), [](const auto& left, const auto& right) {
        return left.angle < right.angle;
    });
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    const auto profile = road_visual_profile_code(widest_profile);
    const double center_y = heightfield == nullptr ? road_junction_render_offset :
        static_cast<double>(heightfield->sample_render_height(node.position.x, node.position.y)) + road_junction_render_offset;
    RoadRenderVertex center{{static_cast<float>(node.position.x), static_cast<float>(center_y),
        static_cast<float>(node.position.y)}, {}};
    center.road_profile = profile;
    center.road_flags = RoadRenderJunction;
    mesh.vertices.push_back(center);
    mesh.structural_values.push_back(0U);
    for (const auto point : outline) {
        const double x = point.x;
        const double z = point.z;
        const double y = heightfield == nullptr ? road_junction_render_offset :
            static_cast<double>(heightfield->sample_render_height(x, z)) + road_junction_render_offset;
        RoadRenderVertex vertex{{static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)}, {}};
        vertex.road_coordinates[0] = 1.0F;
        vertex.road_profile = profile;
        vertex.road_flags = RoadRenderJunction;
        mesh.vertices.push_back(vertex);
        mesh.structural_values.push_back(0U);
    }
    for (std::uint32_t side = 0U; side < static_cast<std::uint32_t>(outline.size()); ++side) {
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U + side,
            base + 1U + ((side + 1U) % static_cast<std::uint32_t>(outline.size()))});
    }
}

}

double road_visual_width(transport::RoadProfile profile) noexcept {
    switch (profile) {
    case transport::RoadProfile::Local: return 0.8;
    case transport::RoadProfile::Arterial: return 1.35;
    case transport::RoadProfile::HighCapacity: return 2.0;
    case transport::RoadProfile::Collector: return 1.05;
    }
    return 0.8;
}

std::uint32_t road_visual_profile_code(transport::RoadProfile profile) noexcept {
    switch (profile) {
    case transport::RoadProfile::Local: return 1U;
    case transport::RoadProfile::Collector: return 2U;
    case transport::RoadProfile::Arterial: return 3U;
    case transport::RoadProfile::HighCapacity: return 4U;
    }
    return 1U;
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

RoadRenderMesh build_road_segment_mesh(const transport::RoadNetworkSource& source,
    const transport::RoadSourceSegment& segment, const transport::RoadSegmentTrafficStats* traffic,
    const terrain::TerrainHeightfield* terrain_heightfield) {
    RoadRenderMesh mesh;
    const auto* from = source.find_node(segment.from_node);
    const auto* to = source.find_node(segment.to_node);
    if (!from || !to) return mesh;
    auto points = transport::segment_centerline(segment, from->position, to->position);
    if (points.size() < 2) return mesh;
    const auto color = traffic ? road_traffic_color(traffic->combined_vc) : road_traffic_color(0.0);
    const auto elevation_profile = terrain_heightfield != nullptr ?
        terrain::build_road_elevation_profile(*terrain_heightfield, source, segment) : terrain::RoadElevationProfile{};
    const auto structural_profile = terrain_heightfield != nullptr &&
        (segment.elevation_mode == transport::RoadElevationMode::Fixed || segment.grade == transport::RoadGrade::GradeSeparated) ?
        terrain::build_road_structural_profile(*terrain_heightfield, source, segment, elevation_profile) : terrain::RoadStructuralProfile{};
    const double half_width = road_visual_width(segment.profile) * 0.5;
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
    mesh.vertices.reserve(points.size() * 2U + 34U);
    mesh.indices.reserve((points.size() - 1U) * 6U);
    std::vector<double> distances(points.size(), 0.0);
    for (std::size_t index = 1U; index < points.size(); ++index) {
        distances[index] = distances[index - 1U] +
            std::hypot(points[index].x - points[index - 1U].x, points[index].y - points[index - 1U].y);
    }
    const auto profile_code = road_visual_profile_code(segment.profile);
    for (std::size_t i = 0; i < points.size(); ++i) {
        const auto& previous = points[i == 0 ? 0 : i - 1U];
        const auto& next = points[i + 1U < points.size() ? i + 1U : i];
        double tx = next.x - previous.x;
        double ty = next.y - previous.y;
        const double length = std::hypot(tx, ty);
        if (length <= epsilon) { tx = 1.0; ty = 0.0; } else { tx /= length; ty /= length; }
        const double nx = -ty * half_width;
        const double ny = tx * half_width;
        const auto structure = structural_profile.complete ? structure_at(structural_profile, distances[i]) : transport::RoadStructuralType::Surface;
        const auto append = [&](double side) {
            const double x = points[i].x + nx * side;
            const double z = points[i].y + ny * side;
            const double y = road_edge_height(terrain_heightfield, segment, x, z, elevations[i], road_surface_render_offset);
            RoadRenderVertex vertex{{static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)},
                {color.r, color.g, color.b, color.a}};
            vertex.road_coordinates[0] = static_cast<float>(side);
            vertex.road_coordinates[1] = static_cast<float>(distances[i]);
            vertex.road_profile = profile_code;
            mesh.vertices.push_back(vertex);
            // Surface ribbons always use the road material. Only separately
            // generated piers/portals carry structure semantics.
            (void)structure;
            mesh.structural_values.push_back(0U);
        };
        append(-1.0);
        append(1.0);
    }
    append_junction_surface(mesh, source, *from, segment.id, terrain_heightfield);
    if (to->id != from->id) append_junction_surface(mesh, source, *to, segment.id, terrain_heightfield);
    for (std::uint32_t i = 0; i + 1U < static_cast<std::uint32_t>(points.size()); ++i) {
        const std::uint32_t base = i * 2U;
        mesh.indices.insert(mesh.indices.end(), {base, base + 2U, base + 1U, base + 1U, base + 2U, base + 3U});
    }
    if (structural_profile.complete) {
        for (const auto span : structural_profile.spans) {
            if (span.type == transport::RoadStructuralType::Surface) continue;
            const double spacing = span.type == transport::RoadStructuralType::Bridge ? 8.0 : 0.0;
            const double start = span.start_distance + 0.5;
            const double end = span.end_distance - 0.5;
            if (span.type == transport::RoadStructuralType::Bridge && end >= start) {
                for (double distance = start; distance <= end + 1.0e-9; distance += spacing) {
                    std::size_t index = 1U;
                    double walked = 0.0;
                    for (; index < points.size(); ++index) {
                        walked += std::hypot(points[index].x - points[index - 1U].x, points[index].y - points[index - 1U].y);
                        if (walked >= distance) break;
                    }
                    index = std::min(index, points.size() - 1U);
                    const auto& point = points[index];
                    const auto height = terrain_heightfield->sample_height(point.x, point.y);
                    if (!height) continue;
                    append_box(mesh, point.x, (height.height + elevations[index]) * 0.5, point.y,
                        0.22, std::abs(elevations[index] - height.height) * 0.5, 0.22,
                        structural_value(span.type));
                    ++mesh.pier_count;
                }
            } else if (span.type == transport::RoadStructuralType::Tunnel) {
                for (const double distance : {span.start_distance, span.end_distance}) {
                    std::size_t index = 1U; double walked = 0.0;
                    for (; index < points.size(); ++index) {
                        walked += std::hypot(points[index].x - points[index - 1U].x, points[index].y - points[index - 1U].y);
                        if (walked >= distance) break;
                    }
                    index = std::min(index, points.size() - 1U);
                    const auto& point = points[index];
                    const auto& previous = points[index == 0U ? 0U : index - 1U];
                    const auto& next = points[index + 1U < points.size() ? index + 1U : index];
                    const double angle = std::atan2(next.y - previous.y, next.x - previous.x);
                    const double portal_half_width = road_visual_width(segment.profile) * 0.75;
                    append_box(mesh, point.x, elevations[index] + 1.0, point.y,
                        portal_half_width, 1.0, 0.25, structural_value(span.type));
                    (void)angle;
                    ++mesh.tunnel_portal_count;
                }
            }
        }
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
        segment_meshes_[id] = build_road_segment_mesh(source, *segment, stats_ptr, terrain_);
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

RoadRenderPageCache::RoadRenderPageCache(double page_size) : page_size_(page_size) {
    if (!std::isfinite(page_size_) || page_size_ <= 0.0) throw std::invalid_argument("road render page size must be finite and positive");
}

void RoadRenderPageCache::mark_created(transport::RoadSegmentId id) { dirty_.insert(id); removed_.erase(id); }
void RoadRenderPageCache::mark_modified(transport::RoadSegmentId id) { dirty_.insert(id); }
void RoadRenderPageCache::mark_removed(transport::RoadSegmentId id) { removed_.insert(id); dirty_.erase(id); }
void RoadRenderPageCache::mark_all_dirty(const transport::RoadNetworkSource& source) {
    for (const auto& segment : source.segments()) dirty_.insert(segment.id);
    for (const auto& [id, entry] : segment_entries_) { (void)entry; if (!source.find_segment(id)) removed_.insert(id); }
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
        iterator->second.page.id = id;
        iterator->second.page.bounds = {static_cast<double>(id.x) * page_size_, static_cast<double>(id.y) * page_size_,
            static_cast<double>(id.x + 1) * page_size_, static_cast<double>(id.y + 1) * page_size_};
    }
    return iterator->second;
}

void RoadRenderPageCache::rebuild_page(PageEntry& entry) {
    auto& page = entry.page;
    page.mesh = {};
    page.traffic_values.clear();
    page.structural_values.clear();
    entry.vertex_ranges.clear();
    std::vector<transport::RoadSegmentId> ids(entry.segments.begin(), entry.segments.end());
    std::sort(ids.begin(), ids.end());
    for (const auto id : ids) {
        const auto found = segment_entries_.find(id);
        if (found == segment_entries_.end()) continue;
        const auto& part = found->second.mesh;
        const auto vertex_base = page.mesh.vertices.size();
        const auto index_base = static_cast<std::uint32_t>(vertex_base);
        page.mesh.vertices.insert(page.mesh.vertices.end(), part.vertices.begin(), part.vertices.end());
        page.structural_values.insert(page.structural_values.end(), part.structural_values.begin(), part.structural_values.end());
        const auto traffic = selected_ && *selected_ == id ? std::uint8_t{255U} :
            (traffic_classes_.contains(id) ? traffic_classes_.at(id) : std::uint8_t{0U});
        page.traffic_values.insert(page.traffic_values.end(), part.vertices.size(), traffic);
        for (const auto index : part.indices) page.mesh.indices.push_back(index_base + index);
        entry.vertex_ranges.emplace(id, std::pair{vertex_base, part.vertices.size()});
    }
    page.segment_count = entry.segments.size();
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
    page.geometry_revision = next_revision_++;
    entry.dirty = false;
}

void RoadRenderPageCache::publish_pages() {
    page_views_.clear();
    page_views_.reserve(page_entries_.size());
    std::vector<RoadRenderPageId> ids;
    ids.reserve(page_entries_.size());
    for (const auto& [id, entry] : page_entries_) { (void)entry; ids.push_back(id); }
    std::sort(ids.begin(), ids.end(), [](RoadRenderPageId left, RoadRenderPageId right) {
        return left.y != right.y ? left.y < right.y : left.x < right.x;
    });
    for (const auto id : ids) page_views_.push_back(&page_entries_.at(id).page);
}

const RoadPagedRenderMetrics& RoadRenderPageCache::rebuild_geometry(const transport::RoadNetworkSource& source) {
    const auto total_start = std::chrono::steady_clock::now();
    metrics_ = {};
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
    const auto mesh_start = std::chrono::steady_clock::now();
    for (const auto id : dirty_) {
        const auto* segment = source.find_segment(id);
        if (!segment) continue;
        const auto page_id = page_for_segment(source, *segment);
        const auto old = segment_entries_.find(id);
        if (old != segment_entries_.end() && old->second.page != page_id) {
            auto old_page = page_entries_.find(old->second.page);
            if (old_page != page_entries_.end()) { old_page->second.segments.erase(id); old_page->second.dirty = true; }
        }
        auto mesh = build_road_segment_mesh(source, *segment, nullptr, terrain_);
        segment_entries_[id] = {std::move(mesh), page_id};
        auto& page = ensure_page(page_id);
        page.segments.insert(id);
        page.dirty = true;
    }
    metrics_.segment_mesh_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - mesh_start).count();
    dirty_.clear();
    removed_.clear();
    const auto page_start = std::chrono::steady_clock::now();
    std::vector<RoadRenderPageId> empty;
    for (auto& [id, entry] : page_entries_) {
        if (entry.segments.empty()) { empty.push_back(id); continue; }
        if (entry.dirty) { rebuild_page(entry); ++metrics_.rebuilt_pages; metrics_.geometry_upload_bytes +=
            entry.page.mesh.vertices.size() * sizeof(RoadRenderVertex) + entry.page.mesh.indices.size() * sizeof(std::uint32_t); }
    }
    for (const auto id : empty) page_entries_.erase(id);
    metrics_.page_rebuild_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - page_start).count();
    publish_pages();
    metrics_.segments = segment_entries_.size();
    metrics_.pages = page_entries_.size();
    metrics_.draw_calls = metrics_.pages;
    for (const auto* page : page_views_) {
        metrics_.vertices += page->mesh.vertices.size();
        metrics_.indices += page->mesh.indices.size();
        const auto used = page->mesh.vertices.size() * sizeof(RoadRenderVertex) + page->mesh.indices.size() * sizeof(std::uint32_t);
        metrics_.used_bytes += used;
        metrics_.allocated_bytes += page->allocated_bytes;
    }
    metrics_.wasted_bytes = metrics_.allocated_bytes - metrics_.used_bytes;
    metrics_.fragmentation_percent = metrics_.allocated_bytes == 0U ? 0.0 :
        static_cast<double>(metrics_.wasted_bytes) * 100.0 / static_cast<double>(metrics_.allocated_bytes);
    metrics_.total_update_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - total_start).count();
    return metrics_;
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
    std::vector<std::pair<transport::RoadSegmentId, std::uint8_t>> values;
    values.reserve(statistics.size());
    for (const auto& stats : statistics) values.emplace_back(stats.segment_id, road_traffic_class(stats.combined_vc));
    metrics_.traffic_conversion_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - conversion_start).count();
    struct MappedTrafficValue {
        transport::RoadSegmentId segment_id = 0;
        std::uint8_t value = 0;
        RoadRenderPageId page_id{};
        PageEntry* page = nullptr;
        std::pair<std::size_t, std::size_t> range{};
    };
    const auto mapping_start = std::chrono::steady_clock::now();
    std::vector<MappedTrafficValue> mapped;
    mapped.reserve(values.size());
    for (const auto [segment_id, value] : values) {
        const auto segment = segment_entries_.find(segment_id);
        if (segment == segment_entries_.end()) continue;
        auto page = page_entries_.find(segment->second.page);
        if (page == page_entries_.end()) continue;
        const auto range = page->second.vertex_ranges.find(segment_id);
        if (range == page->second.vertex_ranges.end()) continue;
        mapped.push_back({segment_id, value, segment->second.page, &page->second, range->second});
    }
    metrics_.traffic_mapping_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - mapping_start).count();

    const auto detection_start = std::chrono::steady_clock::now();
    std::vector<MappedTrafficValue> changed;
    changed.reserve(mapped.size());
    for (const auto& value : mapped) {
        const auto previous = traffic_classes_.find(value.segment_id);
        if (previous != traffic_classes_.end() && previous->second == value.value) continue;
        traffic_classes_[value.segment_id] = value.value;
        changed.push_back(value);
    }
    metrics_.changed_traffic_segments = changed.size();
    metrics_.traffic_dirty_detection_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - detection_start).count();

    const auto packing_start = std::chrono::steady_clock::now();
    std::unordered_set<RoadRenderPageId, RoadRenderPageIdHash> changed_pages;
    changed_pages.reserve(std::min(changed.size(), page_entries_.size()));
    for (const auto& value : changed) {
        const auto display_value = selected_ && *selected_ == value.segment_id ? std::uint8_t{255U} : value.value;
        for (std::size_t index = value.range.first; index < value.range.first + value.range.second; ++index) {
            value.page->page.traffic_values[index] = display_value != 0U ? display_value :
                (index < value.page->page.structural_values.size() ? value.page->page.structural_values[index] : 0U);
        }
        changed_pages.insert(value.page_id);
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
        const auto value = selected ? std::uint8_t{255U} :
            (traffic_classes_.contains(id) ? traffic_classes_.at(id) : std::uint8_t{0U});
        for (std::size_t index = range->second.first; index < range->second.first + range->second.second; ++index) {
            page->second.page.traffic_values[index] = value != 0U ? value :
                (index < page->second.page.structural_values.size() ? page->second.page.structural_values[index] : 0U);
        }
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

std::array<float, 16> RoadCamera::clip_rows(double aspect) const noexcept {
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
        const double near_plane = std::max(0.1, safe_distance * 0.001);
        const double far_plane = std::max(near_plane + 1.0,
            safe_distance + std::max(1024.0, safe_height * 16.0));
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

std::array<float, 20> camera_root_constants(const RoadCamera& camera, double aspect) noexcept {
    const auto rows = camera.clip_rows(aspect);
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
        road_camera_minimum_pitch, road_camera_maximum_pitch);
    camera.target_height = std::isfinite(camera.target_height) ? camera.target_height : 0.0;
    if (camera.projection != CameraProjection::Perspective && camera.projection != CameraProjection::Orthographic) {
        camera.projection = CameraProjection::Perspective;
    }
    camera.vertical_fov = std::clamp(std::isfinite(camera.vertical_fov) ? camera.vertical_fov :
        road_camera_default_vertical_fov, minimum_vertical_fov, maximum_vertical_fov);
    if (camera.projection == CameraProjection::Perspective) {
        camera.distance = perspective_distance(camera.world_height, camera.vertical_fov);
    } else {
        camera.distance = std::clamp(std::isfinite(camera.distance) ? camera.distance : camera.world_height,
            minimum_world_height * 1.5, maximum_world_height * 2.0);
    }
}

} // namespace metroplex::graphics
