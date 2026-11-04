#include "engine/terrain/road_elevation.h"
#include "engine/terrain/road_construction.h"
#include "engine/terrain/ray_pick.h"
#include "engine/transport/road_corridor.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <limits>

namespace metroplex::terrain {
namespace {

using Point3 = std::array<double, 3>;

Point3 subtract(Point3 left, Point3 right) noexcept {
    return {left[0] - right[0], left[1] - right[1], left[2] - right[2]};
}

Point3 cross(Point3 left, Point3 right) noexcept {
    return {left[1] * right[2] - left[2] * right[1],
        left[2] * right[0] - left[0] * right[2],
        left[0] * right[1] - left[1] * right[0]};
}

double dot(Point3 left, Point3 right) noexcept {
    return left[0] * right[0] + left[1] * right[1] + left[2] * right[2];
}

std::optional<double> ray_triangle(Point3 origin, Point3 direction,
    Point3 first, Point3 second, Point3 third) noexcept {
    constexpr double epsilon = 1.0e-9;
    const auto edge_one = subtract(second, first);
    const auto edge_two = subtract(third, first);
    const auto p = cross(direction, edge_two);
    const auto determinant = dot(edge_one, p);
    if (std::abs(determinant) <= epsilon) return std::nullopt;
    const auto inverse = 1.0 / determinant;
    const auto from_first = subtract(origin, first);
    const auto u = dot(from_first, p) * inverse;
    if (u < -epsilon || u > 1.0 + epsilon) return std::nullopt;
    const auto q = cross(from_first, edge_one);
    const auto v = dot(direction, q) * inverse;
    if (v < -epsilon || u + v > 1.0 + epsilon) return std::nullopt;
    const auto distance = dot(edge_two, q) * inverse;
    return distance >= 0.0 && std::isfinite(distance) ?
        std::optional<double>{distance} : std::nullopt;
}

bool ray_box(Point3 origin, Point3 direction,
    double minimum_x, double minimum_y, double minimum_z,
    double maximum_x, double maximum_y, double maximum_z,
    double maximum_distance) noexcept {
    constexpr double epsilon = 1.0e-12;
    double t_min = 0.0;
    double t_max = std::isfinite(maximum_distance) ? maximum_distance :
        std::numeric_limits<double>::infinity();
    const auto slab = [&](double start, double delta, double minimum, double maximum) {
        if (std::abs(delta) <= epsilon) return start >= minimum && start <= maximum;
        double near_t = (minimum - start) / delta;
        double far_t = (maximum - start) / delta;
        if (near_t > far_t) std::swap(near_t, far_t);
        t_min = std::max(t_min, near_t);
        t_max = std::min(t_max, far_t);
        return t_max >= t_min;
    };
    return slab(origin[0], direction[0], minimum_x, maximum_x) &&
        slab(origin[1], direction[1], minimum_y, maximum_y) &&
        slab(origin[2], direction[2], minimum_z, maximum_z);
}

} // namespace

RoadElevationProfile build_road_elevation_profile(const TerrainHeightfield& terrain,
    const transport::RoadNetworkSource& source, const transport::RoadSourceSegment& segment) {
    RoadElevationProfile profile{};
    profile.mode = segment.elevation_mode;
    const auto* from = source.find_node(segment.from_node);
    const auto* to = source.find_node(segment.to_node);
    if (from == nullptr || to == nullptr) return profile;
    auto points = transport::segment_centerline(segment, from->position, to->position);
    if (points.size() < 2U) return profile;
    if (segment.elevation_mode == transport::RoadElevationMode::FollowTerrain ||
        (segment.elevation_mode == transport::RoadElevationMode::Fixed &&
            segment.linear_vertical_profile)) {
        std::vector<transport::RoadGeometryPoint> sampled;
        sampled.reserve(points.size()); sampled.push_back(points.front());
        // A road surface must not bridge over a terrain crest between coarse
        // height samples. Keep both fixed ramps and terrain-following roads at
        // metre resolution or finer; render pages cache the resulting profile.
        const double interval = segment.elevation_mode == transport::RoadElevationMode::Fixed ?
            std::clamp(terrain.config().sample_spacing * 0.5, 0.75, 1.0) :
            std::clamp(terrain.config().sample_spacing, 0.75, 1.0);
        for (std::size_t index = 1; index < points.size(); ++index) {
            const auto a = points[index - 1U]; const auto b = points[index];
            const double horizontal = std::hypot(b.x - a.x, b.y - a.y);
            const double piece_count = std::ceil(horizontal / interval);
            if (!std::isfinite(piece_count) || piece_count > std::numeric_limits<std::uint32_t>::max()) return profile;
            const auto pieces = std::max<std::uint32_t>(1U, static_cast<std::uint32_t>(piece_count));
            for (std::uint32_t piece = 1; piece <= pieces; ++piece) {
                const double t = static_cast<double>(piece) / pieces;
                sampled.push_back({a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t});
            }
        }
        points = std::move(sampled);
    }
    profile.samples.reserve(points.size());
    profile.dependencies.reserve(points.size());
    double total_horizontal = 0.0;
    std::vector<double> distances(points.size(), 0.0);
    for (std::size_t index = 1; index < points.size(); ++index) {
        total_horizontal += std::hypot(points[index].x - points[index - 1U].x, points[index].y - points[index - 1U].y);
        distances[index] = total_horizontal;
    }
    for (std::size_t index = 0; index < points.size(); ++index) {
        const auto point = points[index];
        const auto height = static_cast<double>(terrain.sample_render_height(point.x, point.y));
        ++profile.terrain_queries;
        double elevation = segment.fixed_elevation;
        if (segment.elevation_mode == transport::RoadElevationMode::FollowTerrain) elevation = height;
        else if (segment.linear_vertical_profile && total_horizontal > 1.0e-12) {
            const double t = transport::road_vertical_profile_blend(
                distances[index] / total_horizontal);
            elevation += (segment.fixed_elevation_end - segment.fixed_elevation) * t;
        }
        if (segment.grade == transport::RoadGrade::GradeSeparated) elevation += 0.18;
        profile.samples.push_back({point, elevation});
        profile.dependencies.push_back(terrain.page_coord(point.x, point.y));
    }
    if (!profile.samples.empty()) {
        profile.minimum_x = profile.maximum_x = profile.samples.front().position.x;
        profile.minimum_z = profile.maximum_z = profile.samples.front().position.y;
        profile.minimum_elevation = profile.maximum_elevation = profile.samples.front().elevation;
        for (const auto& sample : profile.samples) {
            profile.minimum_x = std::min(profile.minimum_x, sample.position.x);
            profile.maximum_x = std::max(profile.maximum_x, sample.position.x);
            profile.minimum_z = std::min(profile.minimum_z, sample.position.y);
            profile.maximum_z = std::max(profile.maximum_z, sample.position.y);
            profile.minimum_elevation = std::min(profile.minimum_elevation, sample.elevation);
            profile.maximum_elevation = std::max(profile.maximum_elevation, sample.elevation);
        }
    }
    std::sort(profile.dependencies.begin(), profile.dependencies.end(), [](auto a, auto b) { return a.z != b.z ? a.z < b.z : a.x < b.x; });
    profile.dependencies.erase(std::unique(profile.dependencies.begin(), profile.dependencies.end()), profile.dependencies.end());
    double grade_sum = 0.0;
    std::size_t grade_count = 0;
    for (std::size_t index = 1; index < profile.samples.size(); ++index) {
        const auto& a = profile.samples[index - 1U];
        const auto& b = profile.samples[index];
        const double horizontal = std::hypot(b.position.x - a.position.x, b.position.y - a.position.y);
        if (horizontal <= 1.0e-12) continue;
        const double grade = std::abs(b.elevation - a.elevation) / horizontal;
        profile.horizontal_length += horizontal;
        profile.spatial_length += std::hypot(horizontal, b.elevation - a.elevation);
        grade_sum += grade; ++grade_count; profile.max_grade = std::max(profile.max_grade, grade);
    }
    profile.mean_grade = grade_count == 0U ? 0.0 : grade_sum / static_cast<double>(grade_count);
    profile.slope_class = profile.max_grade <= 0.08 ? RoadSlopeClass::Acceptable :
        (profile.max_grade <= 0.15 ? RoadSlopeClass::Steep : RoadSlopeClass::Extreme);
    profile.complete = true;
    return profile;
}

std::optional<RoadElevationHit> find_road_elevation_near(const TerrainHeightfield& terrain,
    const transport::RoadNetworkSource& source, transport::RoadWorldPosition position,
    double tolerance) {
    if (!std::isfinite(position.x) || !std::isfinite(position.y) ||
        !std::isfinite(tolerance) || tolerance < 0.0) return std::nullopt;
    const auto candidates = source.segments_in_bounds(
        {position.x - tolerance, position.y - tolerance},
        {position.x + tolerance, position.y + tolerance});
    std::optional<RoadElevationHit> best;
    for (const auto id : candidates) {
        const auto* segment = source.find_segment(id);
        if (segment == nullptr) continue;
        const auto profile = build_road_elevation_profile(terrain, source, *segment);
        if (!profile.complete || profile.samples.size() < 2U) continue;
        for (std::size_t index = 1U; index < profile.samples.size(); ++index) {
            const auto& a = profile.samples[index - 1U];
            const auto& b = profile.samples[index];
            const auto dx = b.position.x - a.position.x;
            const auto dy = b.position.y - a.position.y;
            const auto length_squared = dx * dx + dy * dy;
            if (length_squared <= 1.0e-18) continue;
            const auto t = std::clamp(((position.x - a.position.x) * dx +
                (position.y - a.position.y) * dy) / length_squared, 0.0, 1.0);
            const transport::RoadWorldPosition projected{
                a.position.x + dx * t, a.position.y + dy * t};
            const auto offset_x = position.x - projected.x;
            const auto offset_y = position.y - projected.y;
            const auto distance_squared = offset_x * offset_x + offset_y * offset_y;
            if (distance_squared > tolerance * tolerance) continue;
            if (!best || distance_squared < best->distance_squared ||
                (distance_squared == best->distance_squared && id < best->segment_id)) {
                best = RoadElevationHit{id, projected,
                    a.elevation + (b.elevation - a.elevation) * t, distance_squared,
                    segment->grade, segment->elevation_mode};
            }
        }
    }
    return best;
}

std::optional<transport::RoadSegmentId> pick_demolition_road_ray(
    const TerrainHeightfield& terrain, const transport::RoadNetworkSource& source,
    const double ray_origin[3], const double ray_direction[3], double tolerance,
    bool underground_view) {
    std::optional<transport::RoadSegmentId> result;
    std::optional<RaySegmentClosest> best;
    for (const auto& segment : source.segments()) {
        const auto profile = build_road_elevation_profile(terrain, source, segment);
        if (!profile.complete || profile.samples.size() < 2U) continue;
        const auto structure = build_road_structural_profile(terrain, source, segment, profile);
        if (!structure.complete) continue;
        double along = 0.0;
        for (std::size_t i = 1; i < profile.samples.size(); ++i) {
            const auto& a = profile.samples[i - 1U];
            const auto& b = profile.samples[i];
            const double length = std::hypot(b.position.x - a.position.x, b.position.y - a.position.y);
            if (length <= 1.0e-12) continue;
            // Clip each profile segment to structural spans so a portal cannot
            // make a hidden part selectable in the other view.
            for (const auto& span : structure.spans) {
                if ((span.type == transport::RoadStructuralType::Tunnel) != underground_view) continue;
                const double start = std::max(along, span.start_distance);
                const double end = std::min(along + length, span.end_distance);
                if (end <= start) continue;
                const auto point = [&](double distance) {
                    const double t = (distance - along) / length;
                    return std::array<double, 3>{a.position.x + (b.position.x - a.position.x) * t,
                        a.elevation + (b.elevation - a.elevation) * t,
                        a.position.y + (b.position.y - a.position.y) * t};
                };
                const auto hit = closest_ray_segment(ray_origin, ray_direction, point(start), point(end));
                if (hit && better_ray_pick(*hit, best, tolerance)) { best = hit; result = segment.id; }
            }
            along += length;
        }
    }
    return result;
}

std::optional<RoadRayHit> find_road_surface_ray(const TerrainHeightfield& terrain,
    const transport::RoadNetworkSource& source, const double ray_origin[3],
    const double ray_direction[3], double magnetic_margin,
    const RoadTerrainDependencyIndex* profile_index) {
    if (ray_origin == nullptr || ray_direction == nullptr ||
        !std::isfinite(magnetic_margin) || magnetic_margin < 0.0) return std::nullopt;
    Point3 origin{ray_origin[0], ray_origin[1], ray_origin[2]};
    Point3 direction{ray_direction[0], ray_direction[1], ray_direction[2]};
    if (!std::all_of(origin.begin(), origin.end(), [](double value) { return std::isfinite(value); }) ||
        !std::all_of(direction.begin(), direction.end(), [](double value) { return std::isfinite(value); })) {
        return std::nullopt;
    }
    const auto direction_length = std::sqrt(dot(direction, direction));
    if (direction_length <= 1.0e-12) return std::nullopt;
    for (auto& value : direction) value /= direction_length;

    std::optional<RoadRayHit> best;
    for (const auto& segment : source.segments()) {
        RoadElevationProfile built_profile;
        const auto* cached_profile = profile_index == nullptr ? nullptr :
            profile_index->profile(segment.id);
        if (cached_profile == nullptr) {
            // Reject in plan view before sampling terrain at metre intervals.
            // The endpoint/geometry/Bezier control hull contains the complete
            // ribbon, including curves that leave the endpoint bounds. Height
            // stays unbounded so bridges, ramps and edited terrain cannot be
            // lost by this allocation-free broad phase.
            const auto* from = source.find_node(segment.from_node);
            const auto* to = source.find_node(segment.to_node);
            if (!from || !to) continue;
            double min_x = std::min(from->position.x, to->position.x);
            double min_z = std::min(from->position.y, to->position.y);
            double max_x = std::max(from->position.x, to->position.x);
            double max_z = std::max(from->position.y, to->position.y);
            const auto include = [&](const auto& point) {
                min_x = std::min(min_x, point.x); min_z = std::min(min_z, point.y);
                max_x = std::max(max_x, point.x); max_z = std::max(max_z, point.y);
            };
            for (const auto& point : segment.geometry) include(point);
            if (segment.curve) {
                include(segment.curve->p0); include(segment.curve->p1);
                include(segment.curve->p2); include(segment.curve->p3);
            }
            const auto width = transport::road_corridor_type(segment.profile).total_width * .5 +
                magnetic_margin;
            const auto infinity = std::numeric_limits<double>::infinity();
            if (!ray_box(origin, direction, min_x - width, -infinity, min_z - width,
                max_x + width, infinity, max_z + width,
                best ? best->ray_distance : infinity)) continue;
            built_profile = build_road_elevation_profile(terrain, source, segment);
            cached_profile = &built_profile;
        }
        const auto& profile = *cached_profile;
        if (!profile.complete || profile.samples.size() < 2U) continue;
        const auto half_width = transport::road_corridor_type(segment.profile).total_width * 0.5 +
            magnetic_margin;
        const double elevation_margin = std::max(2.0, magnetic_margin * 2.0);
        if (!ray_box(origin, direction,
            profile.minimum_x - half_width, profile.minimum_elevation - elevation_margin,
            profile.minimum_z - half_width, profile.maximum_x + half_width,
            profile.maximum_elevation + elevation_margin, profile.maximum_z + half_width,
            best ? best->ray_distance : std::numeric_limits<double>::infinity())) {
            continue;
        }
        for (std::size_t index = 1U; index < profile.samples.size(); ++index) {
            const auto& a = profile.samples[index - 1U];
            const auto& b = profile.samples[index];
            const auto dx = b.position.x - a.position.x;
            const auto dz = b.position.y - a.position.y;
            const auto horizontal = std::hypot(dx, dz);
            if (horizontal <= 1.0e-9) continue;
            const auto nx = -dz / horizontal;
            const auto nz = dx / horizontal;
            const Point3 a_left{a.position.x + nx * half_width, a.elevation,
                a.position.y + nz * half_width};
            const Point3 a_right{a.position.x - nx * half_width, a.elevation,
                a.position.y - nz * half_width};
            const Point3 b_left{b.position.x + nx * half_width, b.elevation,
                b.position.y + nz * half_width};
            const Point3 b_right{b.position.x - nx * half_width, b.elevation,
                b.position.y - nz * half_width};
            auto distance = ray_triangle(origin, direction, a_left, a_right, b_right);
            const auto second = ray_triangle(origin, direction, a_left, b_right, b_left);
            if (!distance || (second && *second < *distance)) distance = second;
            if (!distance || (best && *distance > best->ray_distance + 1.0e-8)) continue;

            const Point3 hit{origin[0] + direction[0] * *distance,
                origin[1] + direction[1] * *distance,
                origin[2] + direction[2] * *distance};
            const auto along = std::clamp(((hit[0] - a.position.x) * dx +
                (hit[2] - a.position.y) * dz) / (horizontal * horizontal), 0.0, 1.0);
            auto position = transport::RoadWorldPosition{
                a.position.x + dx * along, a.position.y + dz * along};
            auto elevation = a.elevation + (b.elevation - a.elevation) * along;
            bool at_node = false;
            const auto node_margin = std::max(0.75, magnetic_margin * 1.5);
            if (index == 1U && along * horizontal <= node_margin) {
                position = {profile.samples.front().position.x, profile.samples.front().position.y};
                elevation = profile.samples.front().elevation;
                at_node = true;
            } else if (index + 1U == profile.samples.size() &&
                (1.0 - along) * horizontal <= node_margin) {
                position = {profile.samples.back().position.x, profile.samples.back().position.y};
                elevation = profile.samples.back().elevation;
                at_node = true;
            }
            if (!best || *distance < best->ray_distance - 1.0e-8 ||
                (std::abs(*distance - best->ray_distance) <= 1.0e-8 &&
                    segment.id < best->segment_id)) {
                best = RoadRayHit{segment.id, position, elevation, *distance, at_node};
            }
        }
    }
    return best;
}

void RoadTerrainDependencyIndex::set_profile(transport::RoadSegmentId id, RoadElevationProfile profile) {
    remove_segment(id);
    for (const auto page : profile.dependencies) reverse_[page].insert(id);
    profiles_[id] = std::move(profile);
}

void RoadTerrainDependencyIndex::rebuild(const TerrainHeightfield& terrain, const transport::RoadNetworkSource& source) {
    profiles_.clear(); reverse_.clear();
    for (const auto& segment : source.segments()) set_profile(segment.id, build_road_elevation_profile(terrain, source, segment));
}

void RoadTerrainDependencyIndex::update_segment(const TerrainHeightfield& terrain,
    const transport::RoadNetworkSource& source, transport::RoadSegmentId id) {
    const auto* segment = source.find_segment(id);
    if (segment == nullptr) { remove_segment(id); return; }
    set_profile(id, build_road_elevation_profile(terrain, source, *segment));
}

void RoadTerrainDependencyIndex::remove_segment(transport::RoadSegmentId id) {
    const auto found = profiles_.find(id);
    if (found == profiles_.end()) return;
    for (const auto page : found->second.dependencies) {
        const auto reverse = reverse_.find(page);
        if (reverse == reverse_.end()) continue;
        reverse->second.erase(id);
        if (reverse->second.empty()) reverse_.erase(reverse);
    }
    profiles_.erase(found);
}

std::vector<transport::RoadSegmentId> RoadTerrainDependencyIndex::dependent_roads(
    std::span<const TerrainPageCoord> pages) const {
    std::unordered_set<transport::RoadSegmentId> unique;
    for (const auto page : pages) {
        const auto found = reverse_.find(page);
        if (found != reverse_.end()) unique.insert(found->second.begin(), found->second.end());
    }
    std::vector<transport::RoadSegmentId> result(unique.begin(), unique.end());
    std::sort(result.begin(), result.end());
    return result;
}

const RoadTerrainRefreshMetrics& RoadTerrainDependencyIndex::refresh(const TerrainHeightfield& terrain,
    const transport::RoadNetworkSource& source, std::span<const TerrainPageCoord> pages, transport::RoadNetwork* routing) {
    metrics_ = {};
    const auto lookup_start = std::chrono::steady_clock::now();
    const auto roads = dependent_roads(pages);
    metrics_.dependency_lookup_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - lookup_start).count();
    metrics_.affected_roads = roads.size();
    std::vector<transport::RoadSegmentCostUpdate> costs;
    costs.reserve(roads.size());
    const auto elevation_start = std::chrono::steady_clock::now();
    for (const auto id : roads) {
        const auto* segment = source.find_segment(id);
        if (segment == nullptr) { remove_segment(id); continue; }
        auto refreshed = build_road_elevation_profile(terrain, source, *segment);
        metrics_.height_samples += refreshed.terrain_queries;
        if (refreshed.complete && refreshed.horizontal_length > 0.0) {
            costs.push_back({id, refreshed.spatial_length,
                segment->free_flow_cost * refreshed.spatial_length / refreshed.horizontal_length});
        }
        set_profile(id, std::move(refreshed));
    }
    metrics_.elevation_refresh_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - elevation_start).count();
    const auto routing_start = std::chrono::steady_clock::now();
    if (routing != nullptr) metrics_.routing_cost_updates = routing->update_segment_costs(costs);
    metrics_.routing_cost_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - routing_start).count();
    return metrics_;
}

const RoadElevationProfile* RoadTerrainDependencyIndex::profile(transport::RoadSegmentId id) const noexcept {
    const auto found = profiles_.find(id); return found == profiles_.end() ? nullptr : &found->second;
}

bool RoadTerrainDependencyIndex::validate() const noexcept {
    for (const auto& [id, profile_value] : profiles_) for (const auto page : profile_value.dependencies) {
        const auto found = reverse_.find(page);
        if (found == reverse_.end() || !found->second.contains(id)) return false;
    }
    for (const auto& [page, ids] : reverse_) for (const auto id : ids) {
        const auto found = profiles_.find(id);
        if (found == profiles_.end() || std::find(found->second.dependencies.begin(), found->second.dependencies.end(), page) == found->second.dependencies.end()) return false;
    }
    return true;
}

} // namespace metroplex::terrain
