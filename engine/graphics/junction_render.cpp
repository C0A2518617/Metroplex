#include "engine/graphics/road_render.h"

#include "engine/terrain/terrain_heightfield.h"
#include "engine/transport/road_corridor.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <numeric>
#include <stdexcept>

namespace metroplex::graphics {
namespace {

constexpr double junction_epsilon = 1.0e-8;
constexpr double parallel_cross_limit = 1.0e-4;
constexpr double minimum_cutback_limit = 2.0;
constexpr double maximum_cutback_limit = 32.0;

struct ApproachWork {
    RoadJunctionApproach output{};
    const transport::RoadSourceSegment* segment = nullptr;
    const corridor::RuntimeCorridorType* runtime = nullptr;
    std::vector<transport::RoadGeometryPoint> outward_centerline;
    transport::RoadGeometryPoint direction{};
    transport::RoadGeometryPoint normal{};
    double length = 0.0;
    double cutback_limit = 0.0;
    double clockwise_sidewalk_width = 0.0;
    double counter_clockwise_sidewalk_width = 0.0;
};

double cross(transport::RoadGeometryPoint left, transport::RoadGeometryPoint right) noexcept {
    return left.x * right.y - left.y * right.x;
}

transport::RoadGeometryPoint subtract(
    transport::RoadGeometryPoint left, transport::RoadGeometryPoint right) noexcept {
    return {left.x - right.x, left.y - right.y};
}

transport::RoadGeometryPoint add_scaled(
    transport::RoadGeometryPoint point, transport::RoadGeometryPoint direction, double scale) noexcept {
    return {point.x + direction.x * scale, point.y + direction.y * scale};
}

double distance_squared(transport::RoadGeometryPoint left, transport::RoadGeometryPoint right) noexcept {
    const auto delta = subtract(left, right);
    return delta.x * delta.x + delta.y * delta.y;
}

bool bounded_line_intersection(transport::RoadGeometryPoint first_origin,
    transport::RoadGeometryPoint first_direction, transport::RoadGeometryPoint second_origin,
    transport::RoadGeometryPoint second_direction, double distance_limit,
    transport::RoadGeometryPoint& intersection) noexcept {
    const auto denominator = cross(first_direction, second_direction);
    if (std::abs(denominator) <= parallel_cross_limit) return false;
    const auto delta = subtract(second_origin, first_origin);
    const auto first_distance = cross(delta, second_direction) / denominator;
    const auto second_distance = cross(delta, first_direction) / denominator;
    if (!std::isfinite(first_distance) || !std::isfinite(second_distance) ||
        std::abs(first_distance) > distance_limit || std::abs(second_distance) > distance_limit) return false;
    intersection = add_scaled(first_origin, first_direction, first_distance);
    return std::isfinite(intersection.x) && std::isfinite(intersection.y);
}

void append_unique(std::vector<transport::RoadGeometryPoint>& points,
    transport::RoadGeometryPoint point) {
    if (points.empty() || distance_squared(points.back(), point) > junction_epsilon * junction_epsilon) {
        points.push_back(point);
    }
}

const corridor::RuntimeCorridorType* runtime_for(
    const transport::RoadSourceSegment& segment, const RoadCorridorRuntimeMap* bindings) noexcept {
    if (bindings != nullptr) {
        const auto found = bindings->find(segment.id);
        if (found != bindings->end() && found->second != nullptr &&
            found->second->domain == corridor::CorridorDomain::Road && found->second->content_hash != 0U) {
            return found->second;
        }
    }
    return &transport::road_corridor_type(segment.profile);
}

double outer_sidewalk_width(const corridor::RuntimeCorridorType& runtime, bool authored_minimum) noexcept {
    const auto boundary = authored_minimum ? -runtime.left_extent : runtime.right_extent;
    for (const auto& band : runtime.bands) {
        if (band.type != corridor::CorridorElementType::Sidewalk) continue;
        const auto edge = authored_minimum ? band.minimum_offset : band.maximum_offset;
        if (std::abs(edge - boundary) <= junction_epsilon) {
            return std::max(0.0, band.maximum_offset - band.minimum_offset);
        }
    }
    return 0.0;
}

std::vector<transport::RoadGeometryPoint> outward_centerline(
    const transport::RoadNetworkSource& source, const transport::RoadSourceNode& node,
    const transport::RoadSourceSegment& segment, bool at_from) {
    const auto* from = source.find_node(segment.from_node);
    const auto* to = source.find_node(segment.to_node);
    if (from == nullptr || to == nullptr) return {};
    auto points = transport::segment_centerline(segment, from->position, to->position);
    if (!at_from) std::reverse(points.begin(), points.end());
    if (!points.empty()) points.front() = {node.position.x, node.position.y};
    return points;
}

bool first_direction(std::span<const transport::RoadGeometryPoint> points,
    transport::RoadGeometryPoint& direction, double& length) noexcept {
    length = transport::polyline_length(points);
    for (std::size_t index = 1U; index < points.size(); ++index) {
        const auto delta = subtract(points[index], points[index - 1U]);
        const auto magnitude = std::hypot(delta.x, delta.y);
        if (magnitude <= junction_epsilon) continue;
        direction = {delta.x / magnitude, delta.y / magnitude};
        return true;
    }
    return false;
}

void sample_outward(std::span<const transport::RoadGeometryPoint> points, double distance,
    transport::RoadGeometryPoint& position, transport::RoadGeometryPoint& direction) noexcept {
    if (points.empty()) return;
    position = points.front();
    double walked = 0.0;
    for (std::size_t index = 1U; index < points.size(); ++index) {
        const auto delta = subtract(points[index], points[index - 1U]);
        const auto length = std::hypot(delta.x, delta.y);
        if (length <= junction_epsilon) continue;
        direction = {delta.x / length, delta.y / length};
        if (walked + length >= distance - junction_epsilon) {
            const auto local = std::clamp(distance - walked, 0.0, length);
            position = add_scaled(points[index - 1U], direction, local);
            return;
        }
        walked += length;
        position = points[index];
    }
}

double bounded_corner_cutback(const ApproachWork& clockwise, const ApproachWork& counter_clockwise,
    bool& used_fallback) noexcept {
    const auto node = clockwise.outward_centerline.front();
    const auto clockwise_boundary = add_scaled(node, clockwise.normal,
        clockwise.output.counter_clockwise_extent);
    const auto counter_clockwise_boundary = add_scaled(node, counter_clockwise.normal,
        -counter_clockwise.output.clockwise_extent);
    const auto denominator = cross(clockwise.direction, counter_clockwise.direction);
    const auto dot = clockwise.direction.x * counter_clockwise.direction.x +
        clockwise.direction.y * counter_clockwise.direction.y;
    double first_distance = 0.0;
    double second_distance = 0.0;
    if (std::abs(denominator) > parallel_cross_limit) {
        const auto delta = subtract(counter_clockwise_boundary, clockwise_boundary);
        first_distance = cross(delta, counter_clockwise.direction) / denominator;
        second_distance = cross(delta, clockwise.direction) / denominator;
        if (!std::isfinite(first_distance) || !std::isfinite(second_distance) ||
            first_distance < -junction_epsilon || second_distance < -junction_epsilon) {
            used_fallback = true;
            first_distance = second_distance = 0.0;
        }
    } else if (dot > 0.0) {
        // Coincident/nearly parallel approaches have no stable boundary
        // intersection. Keep their mouths local instead of allowing an
        // unbounded miter.
        used_fallback = true;
        first_distance = std::max(clockwise.output.clockwise_extent,
            clockwise.output.counter_clockwise_extent);
        second_distance = std::max(counter_clockwise.output.clockwise_extent,
            counter_clockwise.output.counter_clockwise_extent);
    }
    // Opposing approaches intentionally use zero for their shared back edge
    // (the 180-degree side of a T junction).
    if (first_distance > clockwise.cutback_limit + junction_epsilon ||
        second_distance > counter_clockwise.cutback_limit + junction_epsilon) used_fallback = true;
    first_distance = std::clamp(first_distance, 0.0, clockwise.cutback_limit);
    second_distance = std::clamp(second_distance, 0.0, counter_clockwise.cutback_limit);
    return std::max(first_distance / std::max(clockwise.cutback_limit, junction_epsilon),
        second_distance / std::max(counter_clockwise.cutback_limit, junction_epsilon));
}

double orientation(transport::RoadGeometryPoint a, transport::RoadGeometryPoint b,
    transport::RoadGeometryPoint c) noexcept {
    return cross(subtract(b, a), subtract(c, a));
}

bool proper_intersection(transport::RoadGeometryPoint a, transport::RoadGeometryPoint b,
    transport::RoadGeometryPoint c, transport::RoadGeometryPoint d) noexcept {
    const auto ab_c = orientation(a, b, c);
    const auto ab_d = orientation(a, b, d);
    const auto cd_a = orientation(c, d, a);
    const auto cd_b = orientation(c, d, b);
    return ((ab_c > junction_epsilon && ab_d < -junction_epsilon) ||
            (ab_c < -junction_epsilon && ab_d > junction_epsilon)) &&
        ((cd_a > junction_epsilon && cd_b < -junction_epsilon) ||
            (cd_a < -junction_epsilon && cd_b > junction_epsilon));
}

bool self_intersects(std::span<const transport::RoadGeometryPoint> polygon) noexcept {
    if (polygon.size() < 4U) return false;
    for (std::size_t first = 0U; first < polygon.size(); ++first) {
        const auto first_next = (first + 1U) % polygon.size();
        for (std::size_t second = first + 1U; second < polygon.size(); ++second) {
            const auto second_next = (second + 1U) % polygon.size();
            if (first == second || first_next == second || second_next == first) continue;
            if (proper_intersection(polygon[first], polygon[first_next],
                polygon[second], polygon[second_next])) return true;
        }
    }
    return false;
}

std::vector<transport::RoadGeometryPoint> convex_hull(
    std::vector<transport::RoadGeometryPoint> points) {
    std::sort(points.begin(), points.end(), [](const auto& left, const auto& right) {
        return left.x != right.x ? left.x < right.x : left.y < right.y;
    });
    points.erase(std::unique(points.begin(), points.end(), [](const auto& left, const auto& right) {
        return distance_squared(left, right) <= junction_epsilon * junction_epsilon;
    }), points.end());
    if (points.size() < 3U) return points;
    std::vector<transport::RoadGeometryPoint> hull;
    hull.reserve(points.size() * 2U);
    for (const auto point : points) {
        while (hull.size() >= 2U && orientation(hull[hull.size() - 2U], hull.back(), point) <= junction_epsilon) {
            hull.pop_back();
        }
        hull.push_back(point);
    }
    const auto lower_size = hull.size();
    for (std::size_t index = points.size() - 1U; index-- > 0U;) {
        const auto point = points[index];
        while (hull.size() > lower_size && orientation(hull[hull.size() - 2U], hull.back(), point) <= junction_epsilon) {
            hull.pop_back();
        }
        hull.push_back(point);
    }
    hull.pop_back();
    return hull;
}

double polygon_area(std::span<const transport::RoadGeometryPoint> polygon) noexcept {
    double area = 0.0;
    for (std::size_t index = 0U; index < polygon.size(); ++index) {
        area += cross(polygon[index], polygon[(index + 1U) % polygon.size()]);
    }
    return area * 0.5;
}

bool point_in_triangle(transport::RoadGeometryPoint point, transport::RoadGeometryPoint a,
    transport::RoadGeometryPoint b, transport::RoadGeometryPoint c) noexcept {
    const auto ab = orientation(a, b, point);
    const auto bc = orientation(b, c, point);
    const auto ca = orientation(c, a, point);
    return ab >= -junction_epsilon && bc >= -junction_epsilon && ca >= -junction_epsilon;
}

std::vector<std::uint32_t> triangulate(std::vector<transport::RoadGeometryPoint>& polygon,
    bool& used_hull) {
    if (polygon_area(polygon) < 0.0) std::reverse(polygon.begin(), polygon.end());
    std::vector<std::uint32_t> remaining(polygon.size());
    std::iota(remaining.begin(), remaining.end(), 0U);
    std::vector<std::uint32_t> indices;
    indices.reserve((polygon.size() - 2U) * 3U);
    while (remaining.size() > 3U) {
        bool clipped = false;
        for (std::size_t cursor = 0U; cursor < remaining.size(); ++cursor) {
            const auto previous = remaining[(cursor + remaining.size() - 1U) % remaining.size()];
            const auto current = remaining[cursor];
            const auto next = remaining[(cursor + 1U) % remaining.size()];
            if (orientation(polygon[previous], polygon[current], polygon[next]) <= junction_epsilon) continue;
            bool contains = false;
            for (const auto candidate : remaining) {
                if (candidate == previous || candidate == current || candidate == next) continue;
                if (point_in_triangle(polygon[candidate], polygon[previous], polygon[current], polygon[next])) {
                    contains = true;
                    break;
                }
            }
            if (contains) continue;
            indices.insert(indices.end(), {previous, current, next});
            remaining.erase(remaining.begin() + static_cast<std::ptrdiff_t>(cursor));
            clipped = true;
            break;
        }
        if (!clipped) {
            polygon = convex_hull(std::move(polygon));
            used_hull = true;
            indices.clear();
            if (polygon.size() < 3U) return indices;
            for (std::uint32_t index = 1U; index + 1U < polygon.size(); ++index) {
                indices.insert(indices.end(), {0U, index, index + 1U});
            }
            return indices;
        }
    }
    if (remaining.size() == 3U) indices.insert(indices.end(), remaining.begin(), remaining.end());
    return indices;
}

} // namespace

RoadJunctionGeometry build_road_junction_geometry(const transport::RoadNetworkSource& source,
    const transport::RoadSourceNode& node, const terrain::TerrainHeightfield* terrain,
    const RoadCorridorRuntimeMap* corridor_bindings) {
    RoadJunctionGeometry result{};
    result.node_id = node.id;
    std::vector<ApproachWork> approaches;
    approaches.reserve(node.connected_segments.size());
    double widest_width = 0.0;
    transport::RoadSegmentId widest_segment = std::numeric_limits<transport::RoadSegmentId>::max();
    std::uint32_t profile_code = 1U;
    for (const auto segment_id : node.connected_segments) {
        const auto* segment = source.find_segment(segment_id);
        if (segment == nullptr || segment->grade != transport::RoadGrade::AtGrade ||
            (segment->from_node != node.id && segment->to_node != node.id)) continue;
        const bool at_from = segment->from_node == node.id;
        const auto* runtime = runtime_for(*segment, corridor_bindings);
        if (runtime == nullptr || runtime->total_width <= junction_epsilon) continue;
        ApproachWork work{};
        work.segment = segment;
        work.runtime = runtime;
        work.outward_centerline = outward_centerline(source, node, *segment, at_from);
        if (!first_direction(work.outward_centerline, work.direction, work.length) ||
            work.length <= junction_epsilon) continue;
        work.normal = {-work.direction.y, work.direction.x};
        work.output.segment_id = segment_id;
        work.output.at_from_node = at_from;
        work.output.angle = std::atan2(work.direction.y, work.direction.x);
        work.output.clockwise_extent = at_from ? runtime->left_extent : runtime->right_extent;
        work.output.counter_clockwise_extent = at_from ? runtime->right_extent : runtime->left_extent;
        work.clockwise_sidewalk_width = outer_sidewalk_width(*runtime, at_from);
        work.counter_clockwise_sidewalk_width = outer_sidewalk_width(*runtime, !at_from);
        const auto width_limit = std::clamp(runtime->total_width * 2.0,
            minimum_cutback_limit, maximum_cutback_limit);
        work.cutback_limit = std::min(width_limit, work.length * 0.45);
        if (runtime->total_width > widest_width + junction_epsilon ||
            (std::abs(runtime->total_width - widest_width) <= junction_epsilon && segment_id < widest_segment)) {
            widest_width = runtime->total_width;
            widest_segment = segment_id;
            profile_code = runtime->visual_style.legacy_profile_code;
        }
        approaches.push_back(std::move(work));
    }
    if (approaches.size() < 2U) return result;
    std::sort(approaches.begin(), approaches.end(), [](const auto& left, const auto& right) {
        if (std::abs(left.output.angle - right.output.angle) > junction_epsilon) {
            return left.output.angle < right.output.angle;
        }
        return left.output.segment_id < right.output.segment_id;
    });

    std::vector<double> cutbacks(approaches.size(), 0.0);
    for (std::size_t index = 0U; index < approaches.size(); ++index) {
        const auto next = (index + 1U) % approaches.size();
        bool fallback = false;
        const auto normalized = bounded_corner_cutback(approaches[index], approaches[next], fallback);
        result.used_bounded_fallback = result.used_bounded_fallback || fallback;
        // Re-evaluate the stable boundary intersection for each approach so
        // different segment-length limits remain independent.
        const auto& first = approaches[index];
        const auto& second = approaches[next];
        const auto first_boundary = add_scaled(first.outward_centerline.front(), first.normal,
            first.output.counter_clockwise_extent);
        const auto second_boundary = add_scaled(second.outward_centerline.front(), second.normal,
            -second.output.clockwise_extent);
        const auto denominator = cross(first.direction, second.direction);
        double first_distance = normalized * first.cutback_limit;
        double second_distance = normalized * second.cutback_limit;
        if (std::abs(denominator) > parallel_cross_limit) {
            const auto delta = subtract(second_boundary, first_boundary);
            const auto candidate_first = cross(delta, second.direction) / denominator;
            const auto candidate_second = cross(delta, first.direction) / denominator;
            if (std::isfinite(candidate_first) && candidate_first >= 0.0 &&
                std::isfinite(candidate_second) && candidate_second >= 0.0) {
                first_distance = candidate_first;
                second_distance = candidate_second;
            }
        }
        cutbacks[index] = std::max(cutbacks[index], std::clamp(first_distance, 0.0, first.cutback_limit));
        cutbacks[next] = std::max(cutbacks[next], std::clamp(second_distance, 0.0, second.cutback_limit));
    }

    result.footprint.reserve(approaches.size() * 2U);
    for (std::size_t index = 0U; index < approaches.size(); ++index) {
        auto& work = approaches[index];
        transport::RoadGeometryPoint center = work.outward_centerline.front();
        auto tangent = work.direction;
        sample_outward(work.outward_centerline, cutbacks[index], center, tangent);
        const transport::RoadGeometryPoint normal{-tangent.y, tangent.x};
        work.direction = tangent;
        work.normal = normal;
        work.output.cutback.node_id = node.id;
        work.output.cutback.distance = cutbacks[index];
        work.output.cutback.center = center;
        work.output.cutback.clockwise_edge = add_scaled(center, normal, -work.output.clockwise_extent);
        work.output.cutback.counter_clockwise_edge = add_scaled(center, normal,
            work.output.counter_clockwise_extent);
        result.footprint.push_back(work.output.cutback.clockwise_edge);
        result.footprint.push_back(work.output.cutback.counter_clockwise_edge);

        for (const auto& band : work.runtime->bands) {
            if (band.type != corridor::CorridorElementType::VehicleLane) continue;
            const auto authored_offset = (band.minimum_offset + band.maximum_offset) * 0.5;
            const auto outward_offset = work.output.at_from_node ? authored_offset : -authored_offset;
            RoadJunctionLaneEndpoint endpoint{};
            endpoint.segment_id = work.segment->id;
            endpoint.element_id = band.element_id;
            endpoint.position = add_scaled(center, normal, outward_offset);
            endpoint.angle = work.output.angle;
            switch (band.direction) {
            case corridor::CorridorDirection::Forward:
                endpoint.inbound = !work.output.at_from_node;
                endpoint.outbound = work.output.at_from_node;
                break;
            case corridor::CorridorDirection::Backward:
                endpoint.inbound = work.output.at_from_node;
                endpoint.outbound = !work.output.at_from_node;
                break;
            case corridor::CorridorDirection::None:
            case corridor::CorridorDirection::Bidirectional:
                endpoint.inbound = true;
                endpoint.outbound = true;
                break;
            }
            result.lane_endpoints.push_back(endpoint);
        }
        result.approaches.push_back(work.output);
    }

    // A two-segment bend is not a traffic junction, but its swept ribbons
    // still need a proper join. Add the bounded intersections of the outer
    // boundary lines so a 90-degree bend keeps its full width instead of
    // collapsing into a diagonal triangle. Near-parallel or extreme miters
    // deliberately fall back to a bevel.
    if (approaches.size() == 2U) {
        result.footprint.clear();
        result.footprint.reserve(6U);
        for (std::size_t index = 0U; index < approaches.size(); ++index) {
            const auto next = (index + 1U) % approaches.size();
            const auto& first = approaches[index];
            const auto& second = approaches[next];
            append_unique(result.footprint, first.output.cutback.clockwise_edge);
            append_unique(result.footprint, first.output.cutback.counter_clockwise_edge);
            transport::RoadGeometryPoint corner{};
            const auto miter_limit = std::max(first.cutback_limit, second.cutback_limit);
            if (bounded_line_intersection(first.output.cutback.counter_clockwise_edge, first.direction,
                second.output.cutback.clockwise_edge, second.direction, miter_limit, corner)) {
                append_unique(result.footprint, corner);
            } else {
                result.used_bounded_fallback = true;
            }
        }
        if (result.footprint.size() > 1U && distance_squared(result.footprint.front(),
            result.footprint.back()) <= junction_epsilon * junction_epsilon) result.footprint.pop_back();
    }

    if (self_intersects(result.footprint) || std::abs(polygon_area(result.footprint)) <= junction_epsilon) {
        result.footprint = convex_hull(std::move(result.footprint));
        result.used_convex_hull_fallback = true;
    }
    if (result.footprint.size() < 3U) return result;
    auto triangles = triangulate(result.footprint, result.used_convex_hull_fallback);
    if (triangles.empty()) return result;
    result.mesh.vertices.reserve(result.footprint.size());
    result.mesh.structural_values.reserve(result.footprint.size());
    for (const auto point : result.footprint) {
        const auto height = terrain == nullptr ? road_junction_render_offset :
            static_cast<double>(terrain->sample_render_height(point.x, point.y)) + road_junction_render_offset;
        RoadRenderVertex vertex{{static_cast<float>(point.x), static_cast<float>(height),
            static_cast<float>(point.y)}, {0.20F, 0.72F, 0.38F, 1.0F}};
        vertex.road_profile = profile_code;
        vertex.road_flags = RoadRenderJunction;
        result.mesh.vertices.push_back(vertex);
        result.mesh.structural_values.push_back(0U);
    }
    result.mesh.indices = std::move(triangles);

    // Restore the outer pedestrian bands between adjacent mouths. The
    // 180-degree sector of a T junction becomes one continuous back-side
    // sidewalk, while a four-way junction naturally produces four corners.
    for (std::size_t index = 0U; index < approaches.size(); ++index) {
        const auto next = (index + 1U) % approaches.size();
        const auto& first = approaches[index];
        const auto& second = approaches[next];
        if (first.counter_clockwise_sidewalk_width <= junction_epsilon ||
            second.clockwise_sidewalk_width <= junction_epsilon) continue;
        const auto first_inner_extent = std::max(0.0,
            first.output.counter_clockwise_extent - first.counter_clockwise_sidewalk_width);
        const auto second_inner_extent = std::max(0.0,
            second.output.clockwise_extent - second.clockwise_sidewalk_width);
        const auto first_inner = add_scaled(first.output.cutback.center, first.normal, first_inner_extent);
        const auto second_inner = add_scaled(second.output.cutback.center, second.normal, -second_inner_extent);
        std::vector<transport::RoadGeometryPoint> patch;
        if (approaches.size() == 2U) {
            patch.reserve(6U);
            append_unique(patch, first.output.cutback.counter_clockwise_edge);
            transport::RoadGeometryPoint outer_corner{};
            const auto miter_limit = std::max(first.cutback_limit, second.cutback_limit);
            if (bounded_line_intersection(first.output.cutback.counter_clockwise_edge, first.direction,
                second.output.cutback.clockwise_edge, second.direction, miter_limit, outer_corner)) {
                append_unique(patch, outer_corner);
            }
            append_unique(patch, second.output.cutback.clockwise_edge);
            append_unique(patch, second_inner);
            transport::RoadGeometryPoint inner_corner{};
            if (bounded_line_intersection(second_inner, second.direction, first_inner, first.direction,
                miter_limit, inner_corner)) append_unique(patch, inner_corner);
            append_unique(patch, first_inner);
        } else {
            patch = {first.output.cutback.counter_clockwise_edge, first_inner,
                second_inner, second.output.cutback.clockwise_edge};
        }
        patch.erase(std::unique(patch.begin(), patch.end(), [](const auto& left, const auto& right) {
            return distance_squared(left, right) <= junction_epsilon * junction_epsilon;
        }), patch.end());
        if (patch.size() > 1U && distance_squared(patch.front(), patch.back()) <=
            junction_epsilon * junction_epsilon) patch.pop_back();
        if (patch.size() < 3U || std::abs(polygon_area(patch)) <= junction_epsilon) continue;
        bool patch_hull = false;
        auto patch_indices = triangulate(patch, patch_hull);
        if (patch_indices.empty()) continue;
        result.used_convex_hull_fallback = result.used_convex_hull_fallback || patch_hull;
        const auto base = static_cast<std::uint32_t>(result.mesh.vertices.size());
        const auto flags = static_cast<std::uint32_t>(RoadRenderJunction | RoadRenderCorridorBand) |
            (static_cast<std::uint32_t>(corridor::CorridorElementType::Sidewalk) << road_render_element_shift) |
            (static_cast<std::uint32_t>(corridor::CorridorSurface::Paving) << road_render_surface_shift);
        for (const auto point : patch) {
            const auto height = terrain == nullptr ?
                road_surface_render_offset + road_element_boundary_render_offset :
                static_cast<double>(terrain->sample_render_height(point.x, point.y)) +
                    road_surface_render_offset + road_element_boundary_render_offset;
            RoadRenderVertex vertex{{static_cast<float>(point.x), static_cast<float>(height),
                static_cast<float>(point.y)}, {0.43F, 0.44F, 0.42F, 1.0F}};
            vertex.road_profile = profile_code;
            vertex.road_flags = flags;
            result.mesh.vertices.push_back(vertex);
            result.mesh.structural_values.push_back(0U);
        }
        for (const auto patch_index : patch_indices) result.mesh.indices.push_back(base + patch_index);
        ++result.sidewalk_corner_patches;
    }
    for (std::uint32_t inbound = 0U; inbound < result.lane_endpoints.size(); ++inbound) {
        if (!result.lane_endpoints[inbound].inbound) continue;
        for (std::uint32_t outbound = 0U; outbound < result.lane_endpoints.size(); ++outbound) {
            if (!result.lane_endpoints[outbound].outbound ||
                result.lane_endpoints[inbound].segment_id == result.lane_endpoints[outbound].segment_id) continue;
            result.movements.push_back({inbound, outbound});
        }
    }
    return result;
}

void RoadNodeRenderCache::set_corridor_bindings(
    std::span<const transport::RoadSegmentCorridorBinding> bindings) {
    RoadCorridorRuntimeMap next;
    std::unordered_map<transport::RoadSegmentId, std::uint64_t> next_hashes;
    next.reserve(bindings.size());
    next_hashes.reserve(bindings.size());
    for (const auto& binding : bindings) {
        if (binding.segment_id == 0U || binding.runtime == nullptr ||
            binding.runtime->domain != corridor::CorridorDomain::Road || binding.runtime->content_hash == 0U ||
            !next.emplace(binding.segment_id, binding.runtime).second) {
            throw std::invalid_argument("road node render corridor binding is invalid or duplicated");
        }
        next_hashes.emplace(binding.segment_id, binding.runtime->content_hash);
    }
    for (const auto& [segment, hash] : corridor_binding_hashes_) {
        const auto found = next_hashes.find(segment);
        if (found == next_hashes.end() || found->second != hash) pending_segments_.insert(segment);
    }
    for (const auto& [segment, hash] : next_hashes) {
        const auto found = corridor_binding_hashes_.find(segment);
        if (found == corridor_binding_hashes_.end() || found->second != hash) {
            pending_segments_.insert(segment);
        }
    }
    corridor_bindings_ = std::move(next);
    corridor_binding_hashes_ = std::move(next_hashes);
}

void RoadNodeRenderCache::mark_segment_created(transport::RoadSegmentId segment) {
    pending_segments_.insert(segment);
}

void RoadNodeRenderCache::mark_segment_modified(transport::RoadSegmentId segment) {
    pending_segments_.insert(segment);
}

void RoadNodeRenderCache::mark_segment_removed(transport::RoadSegmentId segment) {
    pending_segments_.insert(segment);
}

void RoadNodeRenderCache::mark_all_dirty(const transport::RoadNetworkSource& source) {
    for (const auto& node : source.nodes()) dirty_nodes_.insert(node.id);
    for (const auto& segment : source.segments()) {
        pending_segments_.insert(segment.id);
        segment_nodes_[segment.id] = {segment.from_node, segment.to_node};
    }
    for (const auto& [node, geometry] : junctions_) {
        (void)geometry;
        if (source.find_node(node) == nullptr) dirty_nodes_.insert(node);
    }
}

const RoadNodeRenderMetrics& RoadNodeRenderCache::rebuild(const transport::RoadNetworkSource& source) {
    const auto start = std::chrono::steady_clock::now();
    updated_nodes_.clear();
    removed_nodes_.clear();
    affected_segments_.clear();
    for (const auto segment_id : pending_segments_) {
        const auto previous = segment_nodes_.find(segment_id);
        if (previous != segment_nodes_.end()) {
            dirty_nodes_.insert(previous->second[0]);
            dirty_nodes_.insert(previous->second[1]);
        }
        const auto* segment = source.find_segment(segment_id);
        if (segment != nullptr) {
            segment_nodes_[segment_id] = {segment->from_node, segment->to_node};
            dirty_nodes_.insert(segment->from_node);
            dirty_nodes_.insert(segment->to_node);
        } else {
            segment_nodes_.erase(segment_id);
            segment_cutbacks_.erase(segment_id);
        }
    }
    pending_segments_.clear();
    std::vector<transport::RoadSourceNodeId> nodes(dirty_nodes_.begin(), dirty_nodes_.end());
    std::sort(nodes.begin(), nodes.end());
    metrics_ = {};
    metrics_.dirty_nodes = nodes.size();
    for (const auto node_id : nodes) {
        ++metrics_.rebuilt_nodes;
        std::vector<transport::RoadSegmentId> previously_connected;
        const auto old = junctions_.find(node_id);
        if (old != junctions_.end()) {
            for (const auto& approach : old->second.approaches) {
                previously_connected.push_back(approach.segment_id);
                auto cutback = segment_cutbacks_.find(approach.segment_id);
                if (cutback == segment_cutbacks_.end()) continue;
                if (approach.at_from_node) cutback->second.from.reset();
                else cutback->second.to.reset();
            }
        }
        const auto* node = source.find_node(node_id);
        RoadJunctionGeometry geometry{};
        if (node != nullptr) geometry = build_road_junction_geometry(source, *node, terrain_, &corridor_bindings_);
        if (!geometry.mesh.indices.empty()) {
            for (const auto& approach : geometry.approaches) {
                auto& cutback = segment_cutbacks_[approach.segment_id];
                if (approach.at_from_node) cutback.from = approach.cutback;
                else cutback.to = approach.cutback;
                affected_segments_.push_back(approach.segment_id);
            }
            junctions_[node_id] = std::move(geometry);
            updated_nodes_.push_back(node_id);
        } else {
            if (old != junctions_.end()) {
                junctions_.erase(old);
                removed_nodes_.push_back(node_id);
            }
        }
        affected_segments_.insert(affected_segments_.end(), previously_connected.begin(), previously_connected.end());
    }
    dirty_nodes_.clear();
    for (auto iterator = segment_cutbacks_.begin(); iterator != segment_cutbacks_.end();) {
        if (!iterator->second.from && !iterator->second.to) iterator = segment_cutbacks_.erase(iterator);
        else ++iterator;
    }
    std::sort(affected_segments_.begin(), affected_segments_.end());
    affected_segments_.erase(std::unique(affected_segments_.begin(), affected_segments_.end()), affected_segments_.end());
    metrics_.junctions = junctions_.size();
    for (const auto& [node_id, junction] : junctions_) {
        (void)node_id;
        metrics_.vertices += junction.mesh.vertices.size();
        metrics_.indices += junction.mesh.indices.size();
    }
    metrics_.cpu_mesh_build_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - start).count();
    return metrics_;
}

const RoadJunctionGeometry* RoadNodeRenderCache::find(transport::RoadSourceNodeId node) const noexcept {
    const auto found = junctions_.find(node);
    return found == junctions_.end() ? nullptr : &found->second;
}

const RoadSegmentCutbacks* RoadNodeRenderCache::find_segment_cutbacks(
    transport::RoadSegmentId segment) const noexcept {
    const auto found = segment_cutbacks_.find(segment);
    return found == segment_cutbacks_.end() ? nullptr : &found->second;
}

} // namespace metroplex::graphics
