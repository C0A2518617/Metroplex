#include "engine/transport/road_editing.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <limits>
#include <numeric>
#include <unordered_set>

namespace metroplex::transport {
namespace {

using Point = RoadGeometryPoint;

double distance_squared(Point a, Point b) noexcept {
    const auto dx = a.x - b.x;
    const auto dy = a.y - b.y;
    return dx * dx + dy * dy;
}

bool finite_point(Point point) noexcept { return std::isfinite(point.x) && std::isfinite(point.y); }
bool near(Point a, Point b, double tolerance) noexcept { return distance_squared(a, b) <= tolerance * tolerance; }

bool valid_profile(RoadProfile profile) noexcept {
    return profile == RoadProfile::Local || profile == RoadProfile::Arterial || profile == RoadProfile::HighCapacity ||
        profile == RoadProfile::Collector;
}

bool valid_directionality(RoadDirectionality directionality) noexcept {
    return directionality == RoadDirectionality::TwoWay || directionality == RoadDirectionality::OneWay;
}

bool valid_grade(RoadGrade grade) noexcept { return grade == RoadGrade::AtGrade || grade == RoadGrade::GradeSeparated; }
bool valid_elevation_mode(RoadElevationMode mode) noexcept {
    return mode == RoadElevationMode::FollowTerrain || mode == RoadElevationMode::Fixed;
}

bool valid_geometry_config(const RoadGeometryConfig& config) noexcept {
    return std::isfinite(config.minimum_segment_length) && config.minimum_segment_length > 0.0 &&
        std::isfinite(config.node_snap_tolerance) && config.node_snap_tolerance >= 0.0 &&
        std::isfinite(config.segment_snap_tolerance) && config.segment_snap_tolerance >= 0.0 &&
        std::isfinite(config.intersection_tolerance) && config.intersection_tolerance > 0.0 &&
        std::isfinite(config.curve_tolerance) && config.curve_tolerance > 0.0 &&
        config.curve_max_depth > 0U && config.curve_max_depth <= 16U;
}

bool finite_curve(const RoadCubicBezier& curve) noexcept {
    return finite_point(curve.p0) && finite_point(curve.p1) && finite_point(curve.p2) && finite_point(curve.p3);
}

struct Projection {
    bool valid = false;
    Point point{};
    double distance_squared = std::numeric_limits<double>::infinity();
    double along = 0.0;
    double total_length = 0.0;
    std::size_t piece = 0;
    double t = 0.0;
};

Projection project_to_polyline(std::span<const Point> polyline, Point query) noexcept {
    Projection best{};
    for (std::size_t index = 1; index < polyline.size(); ++index) {
        const auto a = polyline[index - 1U];
        const auto b = polyline[index];
        const auto dx = b.x - a.x;
        const auto dy = b.y - a.y;
        const auto length_squared = dx * dx + dy * dy;
        const auto length = std::sqrt(length_squared);
        if (length <= 1.0e-12) continue;
        const auto t = std::clamp(((query.x - a.x) * dx + (query.y - a.y) * dy) / length_squared, 0.0, 1.0);
        const Point candidate{a.x + dx * t, a.y + dy * t};
        const auto candidate_distance = distance_squared(candidate, query);
        if (!best.valid || candidate_distance < best.distance_squared ||
            (candidate_distance == best.distance_squared && index < best.piece)) {
            best = {true, candidate, candidate_distance, best.total_length, 0.0, index - 1U, t};
        }
        best.total_length += length;
    }
    if (best.valid) {
        double along = 0.0;
        for (std::size_t index = 0; index < best.piece; ++index) {
            along += std::hypot(polyline[index + 1U].x - polyline[index].x, polyline[index + 1U].y - polyline[index].y);
        }
        along += std::hypot(polyline[best.piece + 1U].x - polyline[best.piece].x,
            polyline[best.piece + 1U].y - polyline[best.piece].y) * best.t;
        best.along = along;
        best.total_length = polyline_length(polyline);
    }
    return best;
}

struct NodeMatch {
    RoadSourceNodeId id = 0;
    Point point{};
    double distance_squared = std::numeric_limits<double>::infinity();
};

NodeMatch nearest_node(const RoadNetworkSource& source, Point point, double tolerance) {
    NodeMatch best{};
    const auto candidates = source.nodes_in_bounds(
        {point.x - tolerance, point.y - tolerance}, {point.x + tolerance, point.y + tolerance});
    for (const auto node_id : candidates) {
        const auto* node = source.find_node(node_id);
        if (node == nullptr) continue;
        const Point candidate{node->position.x, node->position.y};
        const auto distance = distance_squared(candidate, point);
        if (distance > tolerance * tolerance) continue;
        if (best.id == 0 || distance < best.distance_squared ||
            (distance == best.distance_squared && node->id < best.id)) {
            best = {node->id, candidate, distance};
        }
    }
    return best;
}

RoadSegmentId next_segment_id(const RoadNetworkSource& source, double* elapsed_ms = nullptr) noexcept {
    const auto start = std::chrono::steady_clock::now();
    const auto result = source.next_segment_id();
    if (elapsed_ms) *elapsed_ms += std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - start).count();
    return result;
}

RoadSourceNodeId next_node_id(const RoadNetworkSource& source, double* elapsed_ms = nullptr) noexcept {
    const auto start = std::chrono::steady_clock::now();
    const auto result = source.next_node_id();
    if (elapsed_ms) *elapsed_ms += std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - start).count();
    return result;
}

bool split_polyline(
    std::span<const Point> centerline,
    double along,
    Point split_point,
    std::vector<Point>& first,
    std::vector<Point>& second,
    const RoadGeometryConfig& config) {
    const auto total = polyline_length(centerline);
    if (centerline.size() < 2U || along <= config.minimum_segment_length ||
        total - along <= config.minimum_segment_length) return false;
    first.clear();
    second.clear();
    first.push_back(centerline.front());
    second.push_back(split_point);
    double traversed = 0.0;
    bool inserted = false;
    for (std::size_t index = 1; index < centerline.size(); ++index) {
        const auto piece = std::hypot(centerline[index].x - centerline[index - 1U].x,
            centerline[index].y - centerline[index - 1U].y);
        if (!inserted && traversed + piece > along) {
            first.push_back(split_point);
            inserted = true;
        }
        traversed += piece;
        if (traversed < along - config.intersection_tolerance) first.push_back(centerline[index]);
        else if (traversed > along + config.intersection_tolerance) second.push_back(centerline[index]);
    }
    if (!inserted) first.push_back(split_point);
    if (!near(first.back(), split_point, config.intersection_tolerance)) first.push_back(split_point);
    if (!near(second.back(), centerline.back(), config.intersection_tolerance)) second.push_back(centerline.back());
    if (first.size() < 2U || second.size() < 2U) return false;
    return polyline_length(first) >= config.minimum_segment_length && polyline_length(second) >= config.minimum_segment_length;
}

RoadEditResult split_impl(
    RoadNetworkSource& source,
    RoadSegmentId segment_id,
    Point position,
    const RoadGeometryConfig& config) {
    RoadEditResult result{};
    const auto* segment_ptr = source.find_segment(segment_id);
    if (segment_ptr == nullptr) { result.error = "segment not found"; return result; }
    const auto segment = *segment_ptr;
    const auto* from_node = source.find_node(segment.from_node);
    const auto* to_node = source.find_node(segment.to_node);
    if (from_node == nullptr || to_node == nullptr) { result.error = "segment endpoint missing"; return result; }
    const auto centerline = segment_centerline(segment,
        {from_node->position.x, from_node->position.y}, {to_node->position.x, to_node->position.y}, config);
    const auto projection = project_to_polyline(centerline, {position.x, position.y});
    if (!projection.valid || projection.distance_squared > config.segment_snap_tolerance * config.segment_snap_tolerance) {
        result.error = "split position is outside segment tolerance";
        return result;
    }
    if (projection.along <= config.minimum_segment_length ||
        projection.total_length - projection.along <= config.minimum_segment_length) {
        result.error = "split would create a short endpoint segment";
        return result;
    }
    std::vector<Point> first_geometry;
    std::vector<Point> second_geometry;
    if (!split_polyline(centerline, projection.along, projection.point, first_geometry, second_geometry, config)) {
        result.error = "split would create a geometry sliver";
        return result;
    }
    const auto new_node_id = next_node_id(source, &result.stable_id_ms);
    auto first_id = next_segment_id(source, &result.stable_id_ms);
    if (new_node_id == 0 || first_id == 0 || first_id == std::numeric_limits<RoadSegmentId>::max()) {
        result.error = "stable ID space exhausted";
        return result;
    }
    const auto second_id = first_id + 1U;
    if (second_id == 0 || second_id == std::numeric_limits<RoadSegmentId>::max()) {
        result.error = "stable segment ID space exhausted";
        return result;
    }
    if (!source.remove_segment(segment_id) || !source.add_node({new_node_id, {projection.point.x, projection.point.y}, {}})) {
        result.error = "failed to stage split replacement";
        return result;
    }
    const auto split_ratio = projection.total_length <= 1.0e-12 ? 0.5 :
        projection.along / projection.total_length;
    const auto profile_t = segment.linear_vertical_profile ? split_ratio :
        road_vertical_profile_blend(split_ratio);
    const auto split_elevation = std::lerp(segment.fixed_elevation, segment.fixed_elevation_end, profile_t);
    const auto make_segment = [&](RoadSegmentId id, RoadSourceNodeId from, RoadSourceNodeId to,
        const std::vector<Point>& line, double elevation_start, double elevation_end) {
        std::vector<RoadGeometryPoint> interior;
        if (line.size() > 2U) interior.assign(line.begin() + 1, line.end() - 1);
        return RoadSourceSegment{id, from, to, segment.profile, segment.directionality, segment.capacity, segment.free_flow_cost,
            std::move(interior), segment.grade, std::nullopt, segment.elevation_mode, elevation_start,
            segment.linear_vertical_profile && elevation_start != elevation_end, elevation_end};
    };
    if (!source.add_segment(make_segment(first_id, segment.from_node, new_node_id, first_geometry,
            segment.fixed_elevation, split_elevation)) ||
        !source.add_segment(make_segment(second_id, new_node_id, segment.to_node, second_geometry,
            split_elevation, segment.fixed_elevation_end))) {
        result.error = "failed to create split segments";
        return result;
    }
    result.success = true;
    result.created_nodes.push_back(new_node_id);
    result.created_segments = {first_id, second_id};
    result.removed_segments.push_back(segment_id);
    result.replaced_segments.push_back(segment_id);
    result.replacement_map.push_back({segment_id, result.created_segments});
    return result;
}

struct LineIntersection {
    bool hit = false;
    bool overlap = false;
    Point point{};
    double new_along = 0.0;
};

double cross(Point a, Point b, Point c) noexcept {
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

LineIntersection intersect_lines(Point a, Point b, Point c, Point d, double tolerance) noexcept {
    const auto r = Point{b.x - a.x, b.y - a.y};
    const auto s = Point{d.x - c.x, d.y - c.y};
    const auto denominator = r.x * s.y - r.y * s.x;
    const auto q_minus_p = Point{c.x - a.x, c.y - a.y};
    if (std::abs(denominator) <= tolerance) {
        if (std::abs(cross(a, b, c)) > tolerance || std::abs(cross(a, b, d)) > tolerance) return {};
        const auto rr = r.x * r.x + r.y * r.y;
        if (rr <= tolerance * tolerance) return {};
        const auto t0 = (q_minus_p.x * r.x + q_minus_p.y * r.y) / rr;
        const auto t1 = ((d.x - a.x) * r.x + (d.y - a.y) * r.y) / rr;
        const auto overlap_start = std::max(0.0, std::min(t0, t1));
        const auto overlap_end = std::min(1.0, std::max(t0, t1));
        if (overlap_end - overlap_start > tolerance) return {false, true, {}, 0.0};
        return {};
    }
    const auto t = (q_minus_p.x * s.y - q_minus_p.y * s.x) / denominator;
    const auto u = (q_minus_p.x * r.y - q_minus_p.y * r.x) / denominator;
    if (t < -tolerance || t > 1.0 + tolerance || u < -tolerance || u > 1.0 + tolerance) return {};
    return {true, false, {a.x + r.x * std::clamp(t, 0.0, 1.0), a.y + r.y * std::clamp(t, 0.0, 1.0)}, 0.0};
}

RoadSourceNodeId node_at_or_create(RoadNetworkSource& source, Point point, RoadEditResult& result, const RoadGeometryConfig& config) {
    const auto match = nearest_node(source, point, config.intersection_tolerance * 10.0);
    if (match.id != 0) return match.id;
    const auto id = next_node_id(source, &result.stable_id_ms);
    if (id == 0 || !source.add_node({id, {point.x, point.y}, {}})) return 0;
    result.created_nodes.push_back(id);
    return id;
}

struct SegmentMatch {
    RoadSegmentId id = 0;
    Projection projection{};
};

SegmentMatch nearest_segment(const RoadNetworkSource& source, Point point, double tolerance, RoadGeometryConfig config) {
    const auto candidates = source.segments_in_bounds(
        RoadWorldPosition{point.x - tolerance, point.y - tolerance},
        RoadWorldPosition{point.x + tolerance, point.y + tolerance});
    SegmentMatch best{};
    const auto consider = [&](RoadSegmentId id, SegmentMatch& current) {
        const auto* segment = source.find_segment(id);
        if (segment == nullptr) return;
        const auto* from = source.find_node(segment->from_node);
        const auto* to = source.find_node(segment->to_node);
        if (from == nullptr || to == nullptr) return;
        const auto line = segment_centerline(*segment, {from->position.x, from->position.y}, {to->position.x, to->position.y}, config);
        const auto projection = project_to_polyline(line, point);
        if (!projection.valid || projection.distance_squared > tolerance * tolerance) return;
        if (current.id == 0 || projection.distance_squared < current.projection.distance_squared ||
            (projection.distance_squared == current.projection.distance_squared && id < current.id)) current = {id, projection};
    };
    for (const auto id : candidates) consider(id, best);
    return best;
}

void append_unique(std::vector<RoadSegmentId>& values, std::span<const RoadSegmentId> additions) {
    values.insert(values.end(), additions.begin(), additions.end());
    std::sort(values.begin(), values.end());
    values.erase(std::unique(values.begin(), values.end()), values.end());
}

} // namespace

static RoadEditResult edit_road(RoadNetworkSource& source, const RoadPlacementRequest& request,
    const RoadGeometryConfig& input_config, bool commit) {
    RoadEditResult result{};
    auto config = input_config;
    if (!valid_geometry_config(input_config) || !std::isfinite(request.construction_width) ||
        request.construction_width < 0.0 || request.construction_width > 1024.0) {
        result.error = "invalid road construction width";
        return result;
    }
    const bool construction = request.construction_width > 0.0;
    if (construction) {
        config.minimum_segment_length = std::max(config.minimum_segment_length,
            std::max(2.0, request.construction_width * 0.5));
        config.node_snap_tolerance = std::max(config.node_snap_tolerance, config.minimum_segment_length);
        config.segment_snap_tolerance = std::max(config.segment_snap_tolerance,
            std::min(2.0, request.construction_width * 0.2));
    }
    const auto geometry_start = std::chrono::steady_clock::now();
    if (!valid_geometry_config(config) || request.points.size() < 2U ||
        !valid_profile(request.profile) || !valid_directionality(request.directionality) ||
        !valid_grade(request.grade) || !valid_elevation_mode(request.elevation_mode) || !std::isfinite(request.fixed_elevation) ||
        !std::isfinite(request.fixed_elevation_end) ||
        !std::isfinite(request.capacity) || request.capacity <= 0.0 ||
        !std::isfinite(request.free_flow_cost) || request.free_flow_cost <= 0.0 ||
        (request.curve.has_value() && !finite_curve(*request.curve))) {
        result.error = "invalid road placement request";
        return result;
    }
    if (construction && (request.points.size() > 4096U ||
        std::hypot(request.points.back().x - request.points.front().x,
            request.points.back().y - request.points.front().y) > road_maximum_construction_length_m)) {
        result.error = "RoadTooLong";
        return result;
    }
    std::vector<Point> path;
    path.reserve(request.points.size());
    for (const auto point : request.points) path.push_back({point.x, point.y});
    if (request.curve.has_value()) path = tessellate_curve(*request.curve, config);
    for (const auto point : path) {
        if (!finite_point({point.x, point.y})) { result.error = "road placement contains non-finite coordinates"; return result; }
    }
    for (std::size_t index = 1; index < path.size(); ++index) {
        if (near(path[index - 1U], path[index], config.intersection_tolerance)) {
            result.error = "road placement contains duplicate consecutive points";
            return result;
        }
    }
    const auto path_length = polyline_length(path);
    if (construction && path_length > road_maximum_construction_length_m) {
        result.error = "RoadTooLong";
        return result;
    }
    if (path_length < config.minimum_segment_length) { result.error = construction ? "RoadTooShort" : "road is shorter than minimum length"; return result; }
    result.geometry_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - geometry_start).count();

    const auto transaction_start = std::chrono::steady_clock::now();
    RoadSourceEditTransaction transaction(source);
    RoadNetworkSource& staged = source;
    result.transaction_setup_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - transaction_start).count();
    staged.reset_spatial_update_metrics();
    const auto snap_endpoint = [&](std::size_t index) -> bool {
        const auto point = path[index];
        const auto node = request.snap_to_nodes ? nearest_node(staged, point, config.node_snap_tolerance) : NodeMatch{};
        if (node.id != 0) {
            path[index] = node.point;
            if (result.snap_node == 0) result.snap_node = node.id;
            return true;
        }
        const auto segment = request.snap_to_segments ? nearest_segment(staged, point, config.segment_snap_tolerance, config) : SegmentMatch{};
        if (segment.id == 0) return true;
        const auto* existing = staged.find_segment(segment.id);
        if (existing == nullptr) return false;
        const auto* from = staged.find_node(existing->from_node);
        const auto* to = staged.find_node(existing->to_node);
        if (from == nullptr || to == nullptr) return false;
        if (segment.projection.along <= config.minimum_segment_length) {
            path[index] = {from->position.x, from->position.y};
            if (result.snap_node == 0) result.snap_node = from->id;
            return true;
        }
        if (segment.projection.total_length - segment.projection.along <= config.minimum_segment_length) {
            path[index] = {to->position.x, to->position.y};
            if (result.snap_node == 0) result.snap_node = to->id;
            return true;
        }
        if (existing->grade != request.grade) return true;
        const auto split_start = std::chrono::steady_clock::now();
        const auto split = split_impl(staged, segment.id, segment.projection.point, config);
        result.mutation_ms += std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - split_start).count();
        result.stable_id_ms += split.stable_id_ms;
        if (!split.success || split.created_nodes.empty()) return false;
        append_unique(result.removed_segments, split.removed_segments);
        append_unique(result.replaced_segments, split.replaced_segments);
        result.created_nodes.insert(result.created_nodes.end(), split.created_nodes.begin(), split.created_nodes.end());
        result.created_segments.insert(result.created_segments.end(), split.created_segments.begin(), split.created_segments.end());
        result.replacement_map.insert(result.replacement_map.end(), split.replacement_map.begin(), split.replacement_map.end());
        result.snap_segment = segment.id;
        path[index] = segment.projection.point;
        return true;
    };
    if (!snap_endpoint(0) || !snap_endpoint(path.size() - 1U)) { result.error = construction ? "RoadJunctionTooClose" : "failed to snap placement endpoint"; return result; }
    auto adjusted_curve = request.curve;
    if (adjusted_curve) {
        // Translate the handles with the snapped endpoints, preserving their
        // tangents. Use this same curve for intersections, preview and commit.
        adjusted_curve->p1.x += path.front().x - adjusted_curve->p0.x;
        adjusted_curve->p1.y += path.front().y - adjusted_curve->p0.y;
        adjusted_curve->p2.x += path.back().x - adjusted_curve->p3.x;
        adjusted_curve->p2.y += path.back().y - adjusted_curve->p3.y;
        adjusted_curve->p0 = path.front();
        adjusted_curve->p3 = path.back();
        path = tessellate_curve(*adjusted_curve, config);
    }
    result.snapped_curve = adjusted_curve;
    if(construction && path.size()>4096) { result.error="RoadCurveTooComplex"; return result; }
    result.snapped_points.reserve(path.size());
    for (const auto point : path) result.snapped_points.push_back({point.x, point.y});
    if (polyline_length(path) < config.minimum_segment_length || near(path.front(), path.back(), config.intersection_tolerance)) {
        result.error = construction ? "RoadTooShort" : "road collapses after snapping";
        return result;
    }
    if (construction) {
        for (std::size_t i = 1; i < path.size(); ++i) {
            for (std::size_t j = i + 2; j < path.size(); ++j) {
                const auto hit = intersect_lines(path[i-1], path[i], path[j-1], path[j], config.intersection_tolerance);
                if (hit.hit || hit.overlap) { result.error = "RoadSelfIntersection"; return result; }
            }
            if (i + 1 >= path.size()) continue;
            const auto a = std::hypot(path[i].x-path[i-1].x,path[i].y-path[i-1].y);
            const auto b = std::hypot(path[i+1].x-path[i].x,path[i+1].y-path[i].y);
            const auto c = std::hypot(path[i+1].x-path[i-1].x,path[i+1].y-path[i-1].y);
            const auto turn = std::abs(cross(path[i-1],path[i],path[i+1]));
            const auto dot = (path[i].x-path[i-1].x)*(path[i+1].x-path[i].x) +
                (path[i].y-path[i-1].y)*(path[i+1].y-path[i].y);
            if (a < 1e-8 || b < 1e-8 || dot < -0.99*a*b ||
                (turn > 1e-8 && a*b*c/(2.0*turn) < request.construction_width*0.75)) {
                result.error = "RoadCurveTooTight"; return result;
            }
        }
    }

    const auto spatial_start = std::chrono::steady_clock::now();
    Point minimum = path.front();
    Point maximum = path.front();
    for (const auto point : path) {
        minimum.x = std::min(minimum.x, point.x); minimum.y = std::min(minimum.y, point.y);
        maximum.x = std::max(maximum.x, point.x); maximum.y = std::max(maximum.y, point.y);
    }
    const auto candidate_margin = std::max(config.segment_snap_tolerance, config.intersection_tolerance);
    const auto candidates = staged.segments_in_bounds(
        RoadWorldPosition{minimum.x - candidate_margin, minimum.y - candidate_margin},
        RoadWorldPosition{maximum.x + candidate_margin, maximum.y + candidate_margin});
    result.candidate_segments = candidates.size();
    result.candidate_query_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - spatial_start).count();
    struct Crossing { Point point{}; double along = 0.0; RoadSegmentId segment = 0; };
    std::vector<Crossing> crossings;
    const auto intersection_start = std::chrono::steady_clock::now();
    double new_along = 0.0;
    for (std::size_t new_piece = 1; new_piece < path.size(); ++new_piece) {
        const auto piece_start = path[new_piece - 1U];
        const auto piece_end = path[new_piece];
        const auto piece_length = std::hypot(piece_end.x - piece_start.x, piece_end.y - piece_start.y);
        for (const auto segment_id : candidates) {
            const auto* segment = staged.find_segment(segment_id);
            if (segment == nullptr || segment->grade == RoadGrade::GradeSeparated ||
                !request.connect_at_grade_intersections || request.grade == RoadGrade::GradeSeparated) continue;
            const auto* from = staged.find_node(segment->from_node);
            const auto* to = staged.find_node(segment->to_node);
            if (from == nullptr || to == nullptr) continue;
            const auto existing_line = segment_centerline(*segment, {from->position.x, from->position.y}, {to->position.x, to->position.y}, config);
            for (std::size_t existing_piece = 1; existing_piece < existing_line.size(); ++existing_piece) {
                const auto hit = intersect_lines(piece_start, piece_end, existing_line[existing_piece - 1U], existing_line[existing_piece], config.intersection_tolerance);
                if (construction && hit.hit &&
                    (near(hit.point,path.front(),config.intersection_tolerance*10.0) ||
                     near(hit.point,path.back(),config.intersection_tolerance*10.0)) &&
                    !near(hit.point,{from->position.x,from->position.y},config.intersection_tolerance*10.0) &&
                    !near(hit.point,{to->position.x,to->position.y},config.intersection_tolerance*10.0)) {
                    result.error="RoadUnconnectedOverlap"; return result;
                }
                if (hit.overlap) { result.error = "collinear overlap is ambiguous"; return result; }
                if (hit.hit && !near(hit.point, path.front(), config.intersection_tolerance * 10.0) &&
                    !near(hit.point, path.back(), config.intersection_tolerance * 10.0)) {
                    crossings.push_back({hit.point, new_along + piece_length *
                        (piece_length <= 1.0e-12 ? 0.0 : std::hypot(hit.point.x - piece_start.x, hit.point.y - piece_start.y) / piece_length), segment_id});
                }
            }
        }
        new_along += piece_length;
    }
    std::sort(crossings.begin(), crossings.end(), [](const auto& left, const auto& right) {
        if (left.along != right.along) return left.along < right.along;
        if (left.segment != right.segment) return left.segment < right.segment;
        if (left.point.x != right.point.x) return left.point.x < right.point.x;
        return left.point.y < right.point.y;
    });
    crossings.erase(std::unique(crossings.begin(), crossings.end(), [&](const auto& left, const auto& right) {
        return near(left.point, right.point, config.intersection_tolerance * 10.0);
    }), crossings.end());
    result.intersection_count = crossings.size();
    result.intersection_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - intersection_start).count();

    std::vector<Crossing> applied_crossings;
    for (const auto& crossing : crossings) {
        const auto existing_node = nearest_node(staged, crossing.point, config.intersection_tolerance * 10.0);
        if (existing_node.id != 0) {
            applied_crossings.push_back({existing_node.point, crossing.along, crossing.segment});
            continue;
        }
        const auto match = nearest_segment(staged, crossing.point, config.segment_snap_tolerance * 2.0, config);
        if (match.id == 0) continue;
        const auto split_start = std::chrono::steady_clock::now();
        const auto split = split_impl(staged, match.id, match.projection.point, config);
        result.mutation_ms += std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - split_start).count();
        result.stable_id_ms += split.stable_id_ms;
        if (!split.success || split.created_nodes.empty()) { result.error = construction ? "RoadJunctionTooClose" : "failed to split crossing segment"; return result; }
        result.created_nodes.insert(result.created_nodes.end(), split.created_nodes.begin(), split.created_nodes.end());
        result.created_segments.insert(result.created_segments.end(), split.created_segments.begin(), split.created_segments.end());
        result.replacement_map.insert(result.replacement_map.end(), split.replacement_map.begin(), split.replacement_map.end());
        append_unique(result.removed_segments, split.removed_segments);
        append_unique(result.replaced_segments, split.replaced_segments);
        applied_crossings.push_back({match.projection.point, crossing.along, crossing.segment});
    }
    std::sort(applied_crossings.begin(), applied_crossings.end(), [](const auto& left, const auto& right) { return left.along < right.along; });
    std::vector<Crossing> unique_crossings;
    for (const auto& crossing : applied_crossings) {
        if (unique_crossings.empty() || !near(unique_crossings.back().point, crossing.point, config.intersection_tolerance * 10.0)) unique_crossings.push_back(crossing);
    }
    result.intersection_points.reserve(unique_crossings.size());
    for (const auto& crossing : unique_crossings) result.intersection_points.push_back({crossing.point.x, crossing.point.y});

    std::vector<Crossing> marks;
    marks.push_back({path.front(), 0.0, 0});
    marks.insert(marks.end(), unique_crossings.begin(), unique_crossings.end());
    marks.push_back({path.back(), polyline_length(path), 0});
    std::sort(marks.begin(), marks.end(), [](const auto& left, const auto& right) { return left.along < right.along; });
    std::vector<RoadSourceNodeId> mark_nodes;
    const auto node_mutation_start = std::chrono::steady_clock::now();
    for (const auto& mark : marks) {
        const auto node_id = node_at_or_create(staged, mark.point, result, config);
        if (node_id == 0) { result.error = "failed to create placement node"; return result; }
        mark_nodes.push_back(node_id);
    }
    result.mutation_ms += std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - node_mutation_start).count();
    const auto mutation_start = std::chrono::steady_clock::now();
    auto segment_id = next_segment_id(staged, &result.stable_id_ms);
    if (segment_id == 0) { result.error = "stable segment ID space exhausted"; return result; }
    std::vector<double> vertex_along(path.size(), 0.0);
    for (std::size_t index = 1; index < path.size(); ++index) vertex_along[index] = vertex_along[index - 1U] +
        std::hypot(path[index].x - path[index - 1U].x, path[index].y - path[index - 1U].y);
    for (std::size_t mark_index = 1; mark_index < marks.size(); ++mark_index) {
        const auto& start = marks[mark_index - 1U];
        const auto& end = marks[mark_index];
        if (end.along - start.along < config.minimum_segment_length) { result.error = construction ? "RoadJunctionTooClose" : "placement produced a short segment"; return result; }
        const auto is_single_curve = request.curve.has_value() && unique_crossings.empty() && mark_index == 1U;
        std::vector<Point> interior;
        if (!is_single_curve) {
            for (std::size_t vertex = 1; vertex + 1U < path.size(); ++vertex) {
                if (vertex_along[vertex] > start.along + config.intersection_tolerance &&
                    vertex_along[vertex] < end.along - config.intersection_tolerance) interior.push_back(path[vertex]);
            }
        }
        std::optional<RoadCubicBezier> curve;
        if (is_single_curve) {
            auto adjusted = *adjusted_curve;
            adjusted.p0 = {start.point.x, start.point.y};
            adjusted.p3 = {end.point.x, end.point.y};
            curve = adjusted;
        }
        RoadSourceSegment segment{segment_id++, mark_nodes[mark_index - 1U], mark_nodes[mark_index], request.profile,
            request.directionality, request.capacity, request.free_flow_cost, std::move(interior), request.grade, curve,
            request.elevation_mode, request.fixed_elevation, request.linear_vertical_profile, request.fixed_elevation_end};
        if (!staged.add_segment(std::move(segment))) { result.error = "failed to add placed road segment"; return result; }
        result.created_segments.push_back(segment_id - 1U);
        result.placed_segments.push_back(segment_id - 1U);
    }
    result.mutation_ms += std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - mutation_start).count();
    if (construction) {
        // Check only newly placed approaches. Legacy geometry elsewhere cannot
        // block unrelated construction, and Anarchy cannot bypass these checks.
        std::unordered_set<RoadSourceNodeId> changed_junctions;
        for(const auto id:result.placed_segments) if(const auto* segment=staged.find_segment(id)) {
            changed_junctions.insert(segment->from_node); changed_junctions.insert(segment->to_node);
        }
        for (const auto id : result.created_segments) {
            const auto* placed = staged.find_segment(id);
            if(!placed) continue; // an earlier split was split again in this edit
            double required_length = 0.0;
            for (const auto node_id : {placed->from_node, placed->to_node}) {
                const auto* node = staged.find_node(node_id);
                const auto outward = [&](const RoadSourceSegment& segment) {
                    auto line = segment_centerline(segment, staged.find_node(segment.from_node)->position,
                        staged.find_node(segment.to_node)->position, config);
                    if (segment.to_node == node_id) std::reverse(line.begin(), line.end());
                    const auto dx=line[1].x-line[0].x, dy=line[1].y-line[0].y;
                    const auto length=std::hypot(dx,dy);
                    return Point{dx/std::max(length,1e-12),dy/std::max(length,1e-12)};
                };
                const auto direction = outward(*placed);
                double mouth = 0.0;
                for (const auto other_id : node->connected_segments) {
                    if (other_id == id) continue;
                    const auto other = outward(*staged.find_segment(other_id));
                    const auto cosine = std::clamp(direction.x*other.x+direction.y*other.y,-1.0,1.0);
                    if (cosine > 0.90630778703665 && changed_junctions.contains(node_id)) {
                        result.error = "RoadConnectionTooSharp"; return result;
                    } // 25 degrees
                    const auto tangent = std::sqrt(std::max(0.0,(1.0-cosine)/std::max(1e-12,1.0+cosine)));
                    mouth = std::max(mouth,request.construction_width*0.5/std::max(tangent,1e-12));
                }
                required_length += mouth;
            }
            const auto length = polyline_length(segment_centerline(*placed,
                staged.find_node(placed->from_node)->position, staged.find_node(placed->to_node)->position, config));
            if (length + 1e-6 < required_length) { result.error = "RoadJunctionTooClose"; return result; }
        }
    }
    if (!commit) {
        std::unordered_set<RoadSourceNodeId> node_ids;
        std::unordered_set<RoadSegmentId> segment_ids;
        for (const auto id : result.created_segments) if (const auto* segment=staged.find_segment(id)) {
            node_ids.insert(segment->from_node); node_ids.insert(segment->to_node);
        }
        for (const auto id : node_ids) if (const auto* node=staged.find_node(id))
            segment_ids.insert(node->connected_segments.begin(),node->connected_segments.end());
        for (const auto id : segment_ids) if (const auto* segment=staged.find_segment(id)) {
            result.preview_segments.push_back(*segment);
        }
        // Include endpoints of the adjacent roads, but do not expand across
        // the entire city. Only placed-road junctions are rendered in preview.
        for (const auto& segment : result.preview_segments) {
            node_ids.insert(segment.from_node); node_ids.insert(segment.to_node);
        }
        for (const auto id : node_ids) if (const auto* node=staged.find_node(id)) {
            result.preview_nodes.push_back({id,node->position,{}});
        }
        std::sort(result.preview_nodes.begin(),result.preview_nodes.end(),[](const auto& a,const auto& b){return a.id<b.id;});
        std::sort(result.preview_segments.begin(),result.preview_segments.end(),[](const auto& a,const auto& b){return a.id<b.id;});
    }
    const auto validation_start = std::chrono::steady_clock::now();
    if (!transaction.validate_local(&result.error)) return result;
    result.validation_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - validation_start).count();
    const auto& spatial = staged.spatial_update_metrics();
    result.spatial_index_update_ms = spatial.update_ms;
    result.spatial_buckets_touched = spatial.buckets_touched;
    result.spatial_entries_inserted = spatial.entries_inserted;
    result.spatial_entries_removed = spatial.entries_removed;
    const auto transaction_metrics = transaction.metrics();
    result.journal_creation_ms = transaction_metrics.journal_creation_ms;
    result.copied_source_bytes = transaction_metrics.copied_source_bytes;
    result.rollback_metadata_bytes = transaction_metrics.rollback_metadata_bytes;
    result.journal_entries = transaction_metrics.journal_entries;
    const auto commit_start = std::chrono::steady_clock::now();
    if (commit) transaction.commit();
    else transaction.rollback();
    result.commit_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - commit_start).count();
    result.success = true;
    return result;
}

RoadEditResult place_road(RoadNetworkSource& source, const RoadPlacementRequest& request,
    const RoadGeometryConfig& config) {
    return edit_road(source, request, config, true);
}

RoadEditResult place_straight_road(RoadNetworkSource& source, RoadWorldPosition from, RoadWorldPosition to,
    RoadProfile profile, RoadDirectionality directionality, const RoadGeometryConfig& config) {
    return place_road(source, {{from, to}, profile, directionality}, config);
}

RoadEditFailure road_edit_failure_from_error(std::string_view error) noexcept {
    if (error.empty()) return RoadEditFailure::None;
    if (error.find("capacity") != std::string_view::npos) return RoadEditFailure::CapacityConstraint;
    if (error.find("fund") != std::string_view::npos || error.find("cash") != std::string_view::npos) return RoadEditFailure::InsufficientFunds;
    if (error.find("snap") != std::string_view::npos || error.find("intersection") != std::string_view::npos ||
        error.find("overlap") != std::string_view::npos || error.find("infrastructure") != std::string_view::npos) {
        return RoadEditFailure::InfrastructureConflict;
    }
    return RoadEditFailure::InvalidGeometry;
}

RoadEditResult preview_road(const RoadNetworkSource& source, const RoadPlacementRequest& request,
    const RoadGeometryConfig& config) {
    RoadNetworkSource isolated = source;
    return edit_road(isolated, request, config, false);
}

RoadEditResult preview_road(RoadNetworkSource& source, const RoadPlacementRequest& request,
    const RoadGeometryConfig& config) {
    return edit_road(source, request, config, false);
}

RoadEditResult place_polyline_road(RoadNetworkSource& source, std::span<const RoadWorldPosition> points,
    RoadProfile profile, RoadDirectionality directionality, const RoadGeometryConfig& config) {
    RoadPlacementRequest request{};
    request.points.assign(points.begin(), points.end());
    request.profile = profile;
    request.directionality = directionality;
    return place_road(source, request, config);
}

RoadEditResult place_curve_road(RoadNetworkSource& source, const RoadCubicBezier& curve,
    RoadProfile profile, RoadDirectionality directionality, const RoadGeometryConfig& config) {
    RoadPlacementRequest request{};
    request.points = {{curve.p0.x, curve.p0.y}, {curve.p3.x, curve.p3.y}};
    request.profile = profile;
    request.directionality = directionality;
    request.curve = curve;
    return place_road(source, request, config);
}

RoadEditResult split_segment(RoadNetworkSource& source, RoadSegmentId segment_id, RoadWorldPosition position, const RoadGeometryConfig& config) {
    if (!valid_geometry_config(config)) {
        RoadEditResult result{};
        result.error = "invalid road geometry configuration";
        return result;
    }
    const auto transaction_start = std::chrono::steady_clock::now();
    RoadSourceEditTransaction transaction(source);
    RoadNetworkSource& staged = source;
    const auto setup_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - transaction_start).count();
    staged.reset_spatial_update_metrics();
    auto result = split_impl(staged, segment_id, {position.x, position.y}, config);
    result.transaction_setup_ms = setup_ms;
    const auto validation_start = std::chrono::steady_clock::now();
    const auto valid = result.success && transaction.validate_local(&result.error);
    result.validation_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - validation_start).count();
    const auto& spatial = staged.spatial_update_metrics();
    result.spatial_index_update_ms = spatial.update_ms;
    result.spatial_buckets_touched = spatial.buckets_touched;
    result.spatial_entries_inserted = spatial.entries_inserted;
    result.spatial_entries_removed = spatial.entries_removed;
    if (valid) {
        const auto transaction_metrics = transaction.metrics();
        result.journal_creation_ms = transaction_metrics.journal_creation_ms;
        result.copied_source_bytes = transaction_metrics.copied_source_bytes;
        result.rollback_metadata_bytes = transaction_metrics.rollback_metadata_bytes;
        result.journal_entries = transaction_metrics.journal_entries;
        const auto commit_start = std::chrono::steady_clock::now();
        transaction.commit();
        result.commit_ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - commit_start).count();
    } else if (result.success) result.success = false;
    return result;
}

RoadEditResult remove_segment_edit(RoadNetworkSource& source, RoadSegmentId segment_id) {
    RoadEditResult result{};
    const auto transaction_start = std::chrono::steady_clock::now();
    RoadSourceEditTransaction transaction(source);
    RoadNetworkSource& staged = source;
    result.transaction_setup_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - transaction_start).count();
    staged.reset_spatial_update_metrics();
    const auto* segment = staged.find_segment(segment_id);
    if (segment == nullptr) { result.error = "segment not found"; return result; }
    const auto endpoints = std::array<RoadSourceNodeId, 2>{segment->from_node, segment->to_node};
    const auto mutation_start = std::chrono::steady_clock::now();
    if (!staged.remove_segment(segment_id)) { result.error = "failed to remove segment"; return result; }
    result.removed_segments.push_back(segment_id);
    for (const auto node_id : endpoints) {
        if (staged.node_degree(node_id) == 0U && staged.remove_node(node_id)) result.removed_nodes.push_back(node_id);
    }
    result.mutation_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - mutation_start).count();
    const auto validation_start = std::chrono::steady_clock::now();
    if (!transaction.validate_local(&result.error)) return result;
    result.validation_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - validation_start).count();
    const auto& spatial = staged.spatial_update_metrics();
    result.spatial_index_update_ms = spatial.update_ms;
    result.spatial_buckets_touched = spatial.buckets_touched;
    result.spatial_entries_inserted = spatial.entries_inserted;
    result.spatial_entries_removed = spatial.entries_removed;
    const auto transaction_metrics = transaction.metrics();
    result.journal_creation_ms = transaction_metrics.journal_creation_ms;
    result.copied_source_bytes = transaction_metrics.copied_source_bytes;
    result.rollback_metadata_bytes = transaction_metrics.rollback_metadata_bytes;
    result.journal_entries = transaction_metrics.journal_entries;
    const auto commit_start = std::chrono::steady_clock::now();
    transaction.commit();
    result.commit_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - commit_start).count();
    result.success = true;
    return result;
}

RoadEditResult merge_segments(RoadNetworkSource& source, RoadSegmentId first, RoadSegmentId second, const RoadGeometryConfig& config) {
    RoadEditResult result{};
    if (!valid_geometry_config(config)) { result.error = "invalid road geometry configuration"; return result; }
    const auto transaction_start = std::chrono::steady_clock::now();
    RoadSourceEditTransaction transaction(source);
    RoadNetworkSource& staged = source;
    result.transaction_setup_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - transaction_start).count();
    staged.reset_spatial_update_metrics();
    const auto* first_ptr = staged.find_segment(first);
    const auto* second_ptr = staged.find_segment(second);
    if (first_ptr == nullptr || second_ptr == nullptr || first == second) { result.error = "merge segment not found"; return result; }
    const auto a = *first_ptr;
    const auto b = *second_ptr;
    if (a.profile != b.profile || a.directionality != b.directionality || a.grade != b.grade ||
        a.elevation_mode != b.elevation_mode || a.fixed_elevation != b.fixed_elevation ||
        a.capacity != b.capacity || a.free_flow_cost != b.free_flow_cost) { result.error = "segments are not compatible"; return result; }
    RoadSourceNodeId shared = 0;
    RoadSourceNodeId start = 0;
    RoadSourceNodeId end = 0;
    for (const auto candidate : {a.from_node, a.to_node}) {
        if (candidate == b.from_node || candidate == b.to_node) { shared = candidate; break; }
    }
    if (shared == 0 || staged.node_degree(shared) != 2U) { result.error = "segments do not share a degree-2 node"; return result; }
    start = a.from_node == shared ? a.to_node : a.from_node;
    end = b.from_node == shared ? b.to_node : b.from_node;
    if (a.directionality == RoadDirectionality::OneWay &&
        (a.to_node != shared || b.from_node != shared)) {
        result.error = "one-way segments do not form a continuous directed path";
        return result;
    }
    const auto* start_node = staged.find_node(start);
    const auto* shared_node = staged.find_node(shared);
    const auto* end_node = staged.find_node(end);
    const auto* a_from = staged.find_node(a.from_node);
    const auto* a_to = staged.find_node(a.to_node);
    const auto* b_from = staged.find_node(b.from_node);
    const auto* b_to = staged.find_node(b.to_node);
    if (start_node == nullptr || shared_node == nullptr || end_node == nullptr ||
        a_from == nullptr || a_to == nullptr || b_from == nullptr || b_to == nullptr) {
        result.error = "merge endpoint missing";
        return result;
    }
    const auto line_a = segment_centerline(a, a_from->position, a_to->position, config);
    const auto line_b = segment_centerline(b, b_from->position, b_to->position, config);
    std::vector<Point> merged = line_a;
    if (a.from_node != start) std::reverse(merged.begin(), merged.end());
    std::vector<Point> tail = line_b;
    if (b.from_node != shared) std::reverse(tail.begin(), tail.end());
    merged.insert(merged.end(), tail.begin() + 1, tail.end());
    const auto mutation_start = std::chrono::steady_clock::now();
    const auto new_id = next_segment_id(staged, &result.stable_id_ms);
    if (new_id == 0 || !staged.remove_segment(first) || !staged.remove_segment(second) || !staged.remove_node(shared)) {
        result.error = "failed to stage merge"; return result;
    }
    std::vector<RoadGeometryPoint> interior;
    if (merged.size() > 2U) interior.assign(merged.begin() + 1, merged.end() - 1);
    if (!staged.add_segment({new_id, start, end, a.profile, a.directionality, a.capacity, a.free_flow_cost,
            std::move(interior), a.grade, std::nullopt, a.elevation_mode, a.fixed_elevation,
            a.linear_vertical_profile, a.fixed_elevation_end})) {
        result.error = "failed to add merged segment"; return result;
    }
    result.success = true;
    result.created_segments.push_back(new_id);
    result.removed_segments = {first, second};
    result.replaced_segments = {first, second};
    result.replacement_map = {{first, {new_id}}, {second, {new_id}}};
    result.mutation_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - mutation_start).count();
    const auto validation_start = std::chrono::steady_clock::now();
    if (!transaction.validate_local(&result.error)) { result.success = false; return result; }
    result.validation_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - validation_start).count();
    const auto& spatial = staged.spatial_update_metrics();
    result.spatial_index_update_ms = spatial.update_ms;
    result.spatial_buckets_touched = spatial.buckets_touched;
    result.spatial_entries_inserted = spatial.entries_inserted;
    result.spatial_entries_removed = spatial.entries_removed;
    const auto transaction_metrics = transaction.metrics();
    result.journal_creation_ms = transaction_metrics.journal_creation_ms;
    result.copied_source_bytes = transaction_metrics.copied_source_bytes;
    result.rollback_metadata_bytes = transaction_metrics.rollback_metadata_bytes;
    result.journal_entries = transaction_metrics.journal_entries;
    const auto commit_start = std::chrono::steady_clock::now();
    transaction.commit();
    result.commit_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - commit_start).count();
    return result;
}

} // namespace metroplex::transport
