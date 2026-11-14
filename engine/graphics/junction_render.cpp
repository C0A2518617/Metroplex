#include "engine/graphics/road_render.h"
#include "engine/graphics/road_art_contract.h"
#include "engine/graphics/junction_traffic_control.h"

#include "engine/terrain/terrain_heightfield.h"
#include "engine/transport/road_corridor.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <utility>

namespace metroplex::graphics {
namespace {

constexpr double junction_epsilon = 1.0e-8;
constexpr double parallel_cross_limit = 1.0e-4;
constexpr double minimum_cutback_limit = 2.0;
constexpr double maximum_cutback_limit = 32.0;

double junction_surface_height(const terrain::TerrainHeightfield* terrain,
    std::optional<double> deck_elevation, transport::RoadGeometryPoint point,
    double render_offset) noexcept {
    if (deck_elevation) return *deck_elevation + render_offset;
    return (terrain == nullptr ? 0.0 :
        static_cast<double>(terrain->sample_render_height(point.x, point.y))) + render_offset;
}

double segment_endpoint_elevation(const transport::RoadSourceSegment& segment,
    bool at_from, transport::RoadGeometryPoint point,
    const terrain::TerrainHeightfield* terrain) noexcept {
    double elevation = terrain == nullptr ? 0.0 :
        static_cast<double>(terrain->sample_render_height(point.x, point.y));
    if (segment.elevation_mode == transport::RoadElevationMode::Fixed) {
        elevation = at_from || !segment.linear_vertical_profile ?
            segment.fixed_elevation : segment.fixed_elevation_end;
    }
    if (segment.grade == transport::RoadGrade::GradeSeparated) elevation += 0.18;
    return elevation;
}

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
    double clockwise_walk_height = 0.0;
    double counter_clockwise_walk_height = 0.0;
    double endpoint_elevation = 0.0;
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

void append_junction_barrier_box(RoadRenderMesh& mesh,
    transport::RoadGeometryPoint first, transport::RoadGeometryPoint second,
    double base_y, double width, double height, std::uint32_t profile_code,
    corridor::RoadAppearance appearance) {
    const auto dx = second.x - first.x;
    const auto dz = second.y - first.y;
    const auto length = std::hypot(dx, dz);
    if (length <= junction_epsilon || width <= junction_epsilon || height <= junction_epsilon) return;
    const auto tx = dx / length;
    const auto tz = dz / length;
    const auto nx = -tz;
    const auto nz = tx;
    const auto half_width = width * 0.5;
    const auto flags = static_cast<std::uint32_t>(RoadRenderCorridorBand |
        RoadRenderPedestrianFence) |
        (static_cast<std::uint32_t>(corridor::CorridorElementType::Separator) <<
            road_render_element_shift) |
        (static_cast<std::uint32_t>(corridor::CorridorSurface::Concrete) <<
            road_render_surface_shift) | road_appearance_flags(appearance);
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    for (const auto y : {base_y, base_y + height}) {
        for (const auto [point, side] : std::array<std::pair<transport::RoadGeometryPoint, double>, 4U>{
            std::pair{first, -half_width}, std::pair{second, -half_width},
            std::pair{second, half_width}, std::pair{first, half_width}}) {
            RoadRenderVertex vertex{{static_cast<float>(point.x + nx * side),
                static_cast<float>(y), static_cast<float>(point.y + nz * side)},
                {0.48F, 0.50F, 0.50F, 1.0F}};
            vertex.road_profile = profile_code;
            vertex.road_flags = flags;
            mesh.vertices.push_back(vertex);
            mesh.structural_values.push_back(0U);
        }
    }
    constexpr std::uint32_t faces[] = {0,1,2, 0,2,3, 4,6,5, 4,7,6,
        0,4,5, 0,5,1, 1,5,6, 1,6,2, 2,6,7, 2,7,3, 3,7,4, 3,4,0};
    for (const auto index : faces) mesh.indices.push_back(base + index);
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

std::vector<transport::RoadGeometryPoint> rounded_boundary(
    transport::RoadGeometryPoint start, transport::RoadGeometryPoint end,
    transport::RoadGeometryPoint first_direction, transport::RoadGeometryPoint second_direction,
    double limit, double radius, unsigned subdivisions) {
    transport::RoadGeometryPoint corner{};
    if (!bounded_line_intersection(start, first_direction, end, second_direction, limit, corner))
        return {start, end};
    const double a = std::hypot(start.x-corner.x, start.y-corner.y);
    const double b = std::hypot(end.x-corner.x, end.y-corner.y);
    if (a <= junction_epsilon || b <= junction_epsilon) return {start, corner, end};
    // Round only the corner, not the entire approach. A full-mouth Bezier
    // pulls the outside sidewalk across traffic on widely cut-back junctions.
    const double trim = std::min({a*.5, b*.5, radius});
    const auto p = add_scaled(corner, subtract(start, corner), trim/a);
    const auto q = add_scaled(corner, subtract(end, corner), trim/b);
    std::vector<transport::RoadGeometryPoint> points{start};
    subdivisions=std::clamp(subdivisions,4U,48U);
    for (unsigned step = 0; step <= subdivisions; ++step) {
        const double t = static_cast<double>(step)/subdivisions, s = 1-t;
        points.push_back({s*s*p.x+2*s*t*corner.x+t*t*q.x,
            s*s*p.y+2*s*t*corner.y+t*t*q.y});
    }
    points.push_back(end);
    return points;
}

// Derive the walking band's inner edge from its outer edge. Independently
// rounding two offset lines can choose different bevels/trim lengths, making
// a narrow concave band fold or vanish at irregular joins.
std::vector<transport::RoadGeometryPoint> inset_sidewalk_boundary(
    std::span<const transport::RoadGeometryPoint> outer, double start_width, double end_width,
    transport::RoadGeometryPoint start, transport::RoadGeometryPoint end) {
    if (outer.size() < 2U) return {};
    std::vector<double> distances(outer.size(), 0.0);
    for (std::size_t i=1; i<outer.size(); ++i)
        distances[i]=distances[i-1]+std::sqrt(distance_squared(outer[i-1],outer[i]));
    if (distances.back() <= junction_epsilon) return {};
    std::vector<transport::RoadGeometryPoint> inner;
    inner.reserve(outer.size());
    inner.push_back(start);
    for (std::size_t i=1; i+1<outer.size(); ++i) {
        const auto incoming=subtract(outer[i],outer[i-1]);
        const auto outgoing=subtract(outer[i+1],outer[i]);
        const auto a=std::hypot(incoming.x,incoming.y), b=std::hypot(outgoing.x,outgoing.y);
        if (a<=junction_epsilon || b<=junction_epsilon) return {};
        const transport::RoadGeometryPoint n1{-incoming.y/a,incoming.x/a};
        const transport::RoadGeometryPoint n2{-outgoing.y/b,outgoing.x/b};
        const auto denominator=1.0+n1.x*n2.x+n1.y*n2.y;
        const auto width=std::lerp(start_width,end_width,distances[i]/distances.back());
        // Bounded offset miters keep a near reversal from producing a needle.
        const auto scale=width/std::max(denominator,0.5);
        inner.push_back({outer[i].x+(n1.x+n2.x)*scale,
            outer[i].y+(n1.y+n2.y)*scale});
    }
    inner.push_back(end);
    return inner;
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

const corridor::RuntimeCorridorBand* outer_walking_band(
    const corridor::RuntimeCorridorType& runtime, bool authored_minimum) noexcept {
    const auto boundary = authored_minimum ? -runtime.left_extent : runtime.right_extent;
    for (const auto& band : runtime.bands) {
        if (band.type != corridor::CorridorElementType::Sidewalk &&
            !(band.type == corridor::CorridorElementType::Shoulder &&
              (band.allowed_modes & corridor::mode_mask(corridor::CorridorMode::Pedestrian)))) continue;
        const auto edge = authored_minimum ? band.minimum_offset : band.maximum_offset;
        if (std::abs(edge - boundary) <= junction_epsilon) {
            return &band;
        }
    }
    return nullptr;
}

double outer_sidewalk_width(const corridor::RuntimeCorridorType& runtime, bool authored_minimum) noexcept {
    const auto* band=outer_walking_band(runtime,authored_minimum);
    return band?std::max(0.0,band->maximum_offset-band->minimum_offset):0.0;
}

double outer_walk_height(const corridor::RuntimeCorridorType& runtime, bool authored_minimum) noexcept {
    const auto* band=outer_walking_band(runtime,authored_minimum);
    return !band?0.0:band->type==corridor::CorridorElementType::Sidewalk?
        road_sidewalk_render_height(runtime.total_width):road_shoulder_render_offset;
}

std::uint32_t approach_walk_surface_flags(const ApproachWork& approach, bool clockwise) noexcept {
    const bool authored_minimum = clockwise == approach.output.at_from_node;
    const auto* band = outer_walking_band(*approach.runtime, authored_minimum);
    return road_walk_surface_flags(*approach.runtime, approach.segment->id,
        band ? band->surface : corridor::CorridorSurface::Paving);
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

std::vector<RoadCarriagewayExclusion> local_carriageways(
    const transport::RoadNetworkSource& source, const transport::RoadSourceNode& node,
    std::span<const ApproachWork> approaches, const RoadCorridorRuntimeMap* bindings,
    const terrain::TerrainHeightfield* terrain, double widest_width,
    std::span<const double> cutbacks) {
    std::vector<std::pair<transport::RoadSegmentId, transport::RoadSourceNodeId>> spokes;
    for (const auto& approach : approaches) spokes.emplace_back(approach.segment->id, node.id);
    // A small connector can make two separate T nodes occupy one visual
    // intersection. Include the next node's arms so its pavement cannot leave
    // a concrete tongue across the first node's entering lane.
    for (const auto& approach : approaches) {
        if (approach.length > widest_width * 2.0) continue;
        const auto other_id = approach.output.at_from_node ? approach.segment->to_node :
            approach.segment->from_node;
        const auto* other = source.find_node(other_id);
        if (other == nullptr) continue;
        const auto other_elevation = segment_endpoint_elevation(*approach.segment,
            !approach.output.at_from_node, {other->position.x, other->position.y}, terrain);
        if (std::abs(other_elevation - approach.endpoint_elevation) > 0.5) continue;
        for (const auto segment_id : other->connected_segments) {
            if (std::none_of(spokes.begin(), spokes.end(), [segment_id](const auto& spoke) {
                return spoke.first == segment_id;
            })) spokes.emplace_back(segment_id, other_id);
        }
    }
    std::sort(spokes.begin(), spokes.end());
    std::vector<RoadCarriagewayExclusion> result;
    for (const auto [segment_id, origin_id] : spokes) {
        const auto* segment = source.find_segment(segment_id);
        const auto* origin = source.find_node(origin_id);
        if (segment == nullptr || origin == nullptr) continue;
        const auto* runtime = runtime_for(*segment, bindings);
        const bool at_from = segment->from_node == origin_id;
        const auto points = outward_centerline(source, *origin, *segment, at_from);
        const auto minimum = -runtime->left_extent + outer_sidewalk_width(*runtime, true);
        const auto maximum = runtime->right_extent - outer_sidewalk_width(*runtime, false);
        // Keep the existing curb face exactly on its own carriageway boundary.
        // The millimetre inset only removes genuine overlaps, not shared edges.
        const auto low = (at_from ? minimum : -maximum) + 0.001;
        const auto high = (at_from ? maximum : -minimum) - 0.001;
        if (high <= low) continue;
        double remaining = std::max(widest_width, runtime->total_width) * 4.0;
        double skip = 0.0;
        // At a two-road bend the node replaces the cut-away ribbon. At a
        // multi-arm junction the through movements still need that corridor
        // kept clear (especially overlapping staggered T junctions).
        if (origin_id == node.id && approaches.size() == 2U) {
            for (std::size_t index = 0; index < approaches.size(); ++index)
                if (approaches[index].segment->id == segment_id) skip = cutbacks[index];
        }
        for (std::size_t index = 1U; index < points.size() && remaining > junction_epsilon; ++index) {
            auto first = points[index - 1U];
            const auto delta = subtract(points[index], first);
            auto length = std::hypot(delta.x, delta.y);
            if (length <= junction_epsilon) continue;
            const transport::RoadGeometryPoint direction{delta.x / length, delta.y / length};
            if (skip >= length) { skip -= length; continue; }
            first = add_scaled(first, direction, skip);
            length -= skip;
            skip = 0.0;
            const transport::RoadGeometryPoint normal{-direction.y, direction.x};
            const auto second = add_scaled(first, direction, std::min(length, remaining));
            result.push_back({add_scaled(first, normal, low), add_scaled(second, normal, low),
                add_scaled(second, normal, high), add_scaled(first, normal, high)});
            remaining -= length;
        }
    }
    return result;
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

double visual_miter_limit(const ApproachWork& first, const ApproachWork& second) noexcept {
    const auto maximum_extent = std::max({first.output.clockwise_extent,
        first.output.counter_clockwise_extent, second.output.clockwise_extent,
        second.output.counter_clockwise_extent});
    // A mathematically exact miter becomes a long knife shape when two road
    // segments differ by only a shallow angle. Keep 90-degree corners intact,
    // but fall back to a compact bevel before the join exceeds its road width.
    // The intersection helper measures from the clipped mouth, not the node.
    // Include that cutback or even an ordinary right-angle outer curb exceeds
    // the limit (two half-widths) and is incorrectly replaced by a diagonal.
    const auto local_limit = std::min(std::max(first.cutback_limit, second.cutback_limit),
        maximum_extent * 1.75);
    // A connector shorter than one corridor width is shared with the next
    // junction. Keep its compact bevel: expanding its miter would move the
    // walking band away from the only strip outside that neighbour's lanes.
    if (std::min(first.length, second.length) <
        std::max(first.runtime->total_width, second.runtime->total_width)) return local_limit;
    return std::max(first.output.cutback.distance, second.output.cutback.distance) + local_limit;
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

bool polygon_contains(std::span<const transport::RoadGeometryPoint> polygon,
    transport::RoadGeometryPoint point) noexcept {
    bool inside = false;
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        const auto a = polygon[i], b = polygon[(i + 1U) % polygon.size()];
        if (std::abs(orientation(a, b, point)) <= junction_epsilon &&
            point.x >= std::min(a.x, b.x) - junction_epsilon &&
            point.x <= std::max(a.x, b.x) + junction_epsilon &&
            point.y >= std::min(a.y, b.y) - junction_epsilon &&
            point.y <= std::max(a.y, b.y) + junction_epsilon) return true;
        if ((a.y > point.y) != (b.y > point.y) &&
            point.x < a.x + (point.y - a.y) * (b.x - a.x) / (b.y - a.y)) inside = !inside;
    }
    return inside;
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

void append_marking_quad(RoadRenderMesh& mesh, std::array<transport::RoadGeometryPoint, 4U> points,
    const terrain::TerrainHeightfield* terrain, std::optional<double> deck_elevation,
    std::uint32_t profile_code, std::uint32_t special_flag) {
    if (polygon_area(points) < 0.0) std::swap(points[1], points[3]);
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    const auto flags = static_cast<std::uint32_t>(RoadRenderJunction | RoadRenderCorridorBand |
        RoadRenderLaneMarking) |
        special_flag |
        (static_cast<std::uint32_t>(corridor::CorridorElementType::VehicleLane) << road_render_element_shift) |
        (static_cast<std::uint32_t>(corridor::CorridorSurface::Asphalt) << road_render_surface_shift);
    for (const auto point : points) {
        const auto height = junction_surface_height(terrain, deck_elevation, point,
            road_surface_render_offset + road_lane_marking_render_offset);
        const bool crosswalk = (special_flag & RoadRenderCrosswalk) != 0U;
        RoadRenderVertex vertex{{static_cast<float>(point.x), static_cast<float>(height),
            static_cast<float>(point.y)}, {crosswalk ? 0.72F : 0.78F,
                crosswalk ? 0.73F : 0.79F, crosswalk ? 0.70F : 0.76F, 1.0F}};
        vertex.road_profile = profile_code;
        vertex.road_flags = flags;
        mesh.vertices.push_back(vertex);
        mesh.structural_values.push_back(0U);
    }
    mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U,
        base, base + 2U, base + 3U});
}

void append_stop_text_decal(RoadRenderMesh& mesh,
    std::array<transport::RoadGeometryPoint, 4U> points,
    const terrain::TerrainHeightfield* terrain, std::optional<double> deck_elevation,
    std::uint32_t profile_code) {
    if (!road_stop_word_art_assigned) return;
    std::array<std::array<float, 2U>, 4U> uv{{{0.0F, 0.0F}, {0.0F, 1.0F},
        {1.0F, 1.0F}, {1.0F, 0.0F}}};
    if (polygon_area(points) < 0.0) {
        std::swap(points[1], points[3]);
        std::swap(uv[1], uv[3]);
    }
    const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
    for (std::size_t i = 0; i < points.size(); ++i) {
        const auto height = junction_surface_height(terrain, deck_elevation, points[i],
            road_surface_render_offset + road_lane_marking_render_offset + 0.002);
        RoadRenderVertex vertex{{static_cast<float>(points[i].x),
            static_cast<float>(height), static_cast<float>(points[i].y)},
            {0.84F, 0.85F, 0.82F, 1.0F}};
        vertex.road_coordinates[0] = uv[i][0];
        vertex.road_coordinates[1] = uv[i][1];
        vertex.road_profile = profile_code;
        vertex.road_flags = RoadRenderJunction | RoadRenderCorridorBand |
            RoadRenderLaneMarking | (road_stop_word_element << road_render_element_shift);
        mesh.vertices.push_back(vertex);
        mesh.structural_values.push_back(0U);
    }
    mesh.indices.insert(mesh.indices.end(), {first, first + 1U, first + 2U,
        first, first + 2U, first + 3U});
}

void append_crosswalk_quad(RoadRenderMesh& mesh,
    std::array<transport::RoadGeometryPoint, 4U> points,
    std::array<float, 4U> stripe_coordinates, float stripe_duty,
    const terrain::TerrainHeightfield* terrain, std::optional<double> deck_elevation,
    std::uint32_t profile_code, corridor::RoadAppearance appearance,
    corridor::CorridorSurface floor_surface) {
    if (polygon_area(points) < 0.0) {
        std::swap(points[1], points[3]);
        std::swap(stripe_coordinates[1], stripe_coordinates[3]);
    }
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    const auto flags = static_cast<std::uint32_t>(RoadRenderJunction |
        RoadRenderCorridorBand | RoadRenderLaneMarking | RoadRenderCrosswalk) |
        (static_cast<std::uint32_t>(corridor::CorridorElementType::VehicleLane) <<
            road_render_element_shift) |
        (static_cast<std::uint32_t>(floor_surface) << road_render_surface_shift) |
        road_appearance_flags(appearance);
    for (std::size_t index = 0U; index < points.size(); ++index) {
        const auto point = points[index];
        const auto height = junction_surface_height(terrain, deck_elevation, point,
            road_surface_render_offset + road_crosswalk_render_offset);
        // Alpha zero asks the junction shader to retain its neutral asphalt in
        // the gaps. road_coordinates.x carries stripe phase and .y the duty
        // cycle, allowing derivative antialiasing without dozens of tiny
        // coplanar quads.
        RoadRenderVertex vertex{{static_cast<float>(point.x), static_cast<float>(height),
            static_cast<float>(point.y)}, {0.0F, 0.0F, 0.0F, 0.0F}};
        vertex.road_coordinates[0] = stripe_coordinates[index];
        vertex.road_coordinates[1] = stripe_duty;
        vertex.road_profile = profile_code;
        vertex.road_flags = flags;
        mesh.vertices.push_back(vertex);
        mesh.structural_values.push_back(0U);
    }
    mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U,
        base, base + 2U, base + 3U});
}

void append_crossing_infill_quad(RoadRenderMesh& mesh,
    std::array<transport::RoadGeometryPoint, 4U> points,
    const terrain::TerrainHeightfield* terrain, std::optional<double> deck_elevation,
    std::uint32_t profile_code, const corridor::CorridorVisualStyle& style) {
    if (polygon_area(points) < 0.0) std::swap(points[1], points[3]);
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    const auto flags = static_cast<std::uint32_t>(RoadRenderJunction | RoadRenderCorridorBand |
        RoadRenderCurbRamp) |
        (static_cast<std::uint32_t>(corridor::CorridorElementType::VehicleLane) << road_render_element_shift) |
        (static_cast<std::uint32_t>(style.surface) << road_render_surface_shift) |
        road_appearance_flags(style.road_appearance);
    for (const auto point : points) {
        const auto height = junction_surface_height(terrain, deck_elevation, point,
            road_surface_render_offset + 0.002);
        RoadRenderVertex vertex{{static_cast<float>(point.x), static_cast<float>(height),
            static_cast<float>(point.y)}, {0.32F, 0.33F, 0.34F, 1.0F}};
        vertex.road_profile = profile_code;
        vertex.road_flags = flags;
        mesh.vertices.push_back(vertex);
        mesh.structural_values.push_back(0U);
    }
    mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U,
        base, base + 2U, base + 3U});
}

void append_pedestrian_quad(RoadRenderMesh& mesh,
    std::array<transport::RoadGeometryPoint, 4U> points, std::array<double, 4U> height_offsets,
    const terrain::TerrainHeightfield* terrain, std::optional<double> deck_elevation,
    std::uint32_t profile_code,
    std::uint32_t special_flag, corridor::RoadAppearance appearance) {
    if (polygon_area(points) < 0.0) {
        std::swap(points[1], points[3]);
        std::swap(height_offsets[1], height_offsets[3]);
    }
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    const auto flags = static_cast<std::uint32_t>(RoadRenderJunction | RoadRenderCorridorBand) |
        special_flag | road_appearance_flags(appearance) |
        (static_cast<std::uint32_t>(corridor::CorridorElementType::Sidewalk) << road_render_element_shift) |
        (static_cast<std::uint32_t>(corridor::CorridorSurface::Paving) << road_render_surface_shift);
    for (std::size_t index = 0U; index < points.size(); ++index) {
        const auto point = points[index];
        const auto height = junction_surface_height(terrain, deck_elevation, point,
            road_surface_render_offset + height_offsets[index]);
        const bool tactile = (special_flag & RoadRenderTactilePaving) != 0U;
        RoadRenderVertex vertex{{static_cast<float>(point.x), static_cast<float>(height),
            static_cast<float>(point.y)}, {}};
        vertex.color[0] = tactile ? 0.86F : 0.43F;
        vertex.color[1] = tactile ? 0.72F : 0.44F;
        vertex.color[2] = tactile ? 0.12F : 0.42F;
        vertex.color[3] = 1.0F;
        vertex.road_profile = profile_code;
        vertex.road_flags = flags;
        mesh.vertices.push_back(vertex);
        mesh.structural_values.push_back(0U);
    }
    mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U,
        base, base + 2U, base + 3U});
}

void append_junction_prop_box(RoadRenderMesh& mesh, double center_x, double base_y,
    double center_z, transport::RoadGeometryPoint tangent, double half_length,
    double half_width, double height, std::uint32_t profile_code,
    std::uint32_t special_flag, corridor::CorridorElementType element_type) {
    const auto magnitude = std::hypot(tangent.x, tangent.y);
    if (magnitude <= junction_epsilon || half_length <= junction_epsilon ||
        half_width <= junction_epsilon || height <= junction_epsilon) return;
    tangent.x /= magnitude;
    tangent.y /= magnitude;
    const transport::RoadGeometryPoint normal{-tangent.y, tangent.x};
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    const auto flags = static_cast<std::uint32_t>(RoadRenderJunction | RoadRenderCorridorBand) |
        special_flag |
        (static_cast<std::uint32_t>(element_type) << road_render_element_shift) |
        (static_cast<std::uint32_t>(corridor::CorridorSurface::Concrete) << road_render_surface_shift);
    for (const double y : {base_y, base_y + height}) {
        for (const auto [along, lateral] : std::array<std::pair<double, double>, 4U>{
            std::pair{-half_length, -half_width}, std::pair{half_length, -half_width},
            std::pair{half_length, half_width}, std::pair{-half_length, half_width}}) {
            const auto x = center_x + tangent.x * along + normal.x * lateral;
            const auto z = center_z + tangent.y * along + normal.y * lateral;
            RoadRenderVertex vertex{{static_cast<float>(x), static_cast<float>(y),
                static_cast<float>(z)}, {0.25F, 0.27F, 0.27F, 1.0F}};
            vertex.road_profile = profile_code;
            vertex.road_flags = flags;
            mesh.vertices.push_back(vertex);
            mesh.structural_values.push_back(0U);
        }
    }
    constexpr std::uint32_t faces[] = {0,1,2, 0,2,3, 4,6,5, 4,7,6, 0,4,5, 0,5,1,
        1,5,6, 1,6,2, 2,6,7, 2,7,3, 3,7,4, 3,4,0};
    for (const auto index : faces) mesh.indices.push_back(base + index);
}

// Original simple standing/walking silhouettes, authored as flat geometry.
// Only these front triangles carry emissive metadata; the housing stays opaque.
void append_pedestrian_signal_symbol(RoadRenderMesh& mesh,
    transport::RoadGeometryPoint center, double height,
    transport::RoadGeometryPoint facing, double scale, std::uint32_t profile,
    corridor::CorridorElementType aspect, transport::RoadSourceNodeId node,
    std::uint32_t kind) {
    const transport::RoadGeometryPoint right{facing.y, -facing.x};
    const auto vertex = [&](double x, double y) {
        RoadRenderVertex v{{static_cast<float>(center.x + right.x*x*scale),
            static_cast<float>(height+y*scale),
            static_cast<float>(center.y+right.y*x*scale)}, {.20F,.22F,.22F,1.F}};
        v.road_profile = profile;
        v.road_flags = RoadRenderJunction | RoadRenderCorridorBand | RoadRenderTrafficSignal |
            (static_cast<std::uint32_t>(aspect) << road_render_element_shift) |
            (static_cast<std::uint32_t>(corridor::CorridorSurface::Concrete) << road_render_surface_shift);
        v.asset_material = junction_signal_material_marker | kind;
        v.road_coordinates[0] = static_cast<float>(junction_signal_offset(node));
        mesh.vertices.push_back(v); mesh.structural_values.push_back(0U);
    };
    const auto stroke = [&](double ax, double ay, double bx, double by, double width) {
        const auto length = std::hypot(bx-ax,by-ay);
        const double nx = -(by-ay)*width*.5/length, ny = (bx-ax)*width*.5/length;
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        vertex(ax+nx,ay+ny); vertex(ax-nx,ay-ny);
        vertex(bx-nx,by-ny); vertex(bx+nx,by+ny);
        mesh.indices.insert(mesh.indices.end(),{base,base+1,base+2,base,base+2,base+3});
    };
    const bool walking = kind == 4U;
    const double head_x = walking ? .07 : 0.;
    const auto head = static_cast<std::uint32_t>(mesh.vertices.size());
    vertex(head_x,.34);
    for (unsigned i=0;i<8;++i) {
        const auto a=6.283185307179586*i/8.;
        vertex(head_x+.09*std::cos(a),.34+.09*std::sin(a));
    }
    for (unsigned i=0;i<8;++i)
        mesh.indices.insert(mesh.indices.end(),{head,head+1+i,head+1+(i+1)%8});
    if (!walking) {
        stroke(0.,.19,0.,-.10,.18);
        stroke(-.14,.17,-.14,-.14,.065); stroke(.14,.17,.14,-.14,.065);
        stroke(-.05,-.08,-.05,-.41,.075); stroke(.05,-.08,.05,-.41,.075);
        stroke(-.05,-.41,-.10,-.41,.07); stroke(.05,-.41,.10,-.41,.07);
    } else {
        stroke(.035,.19,-.025,-.09,.15);
        stroke(.015,.15,-.13,.025,.065); stroke(-.13,.025,-.28,.015,.065);
        stroke(.04,.15,.17,.015,.065); stroke(.17,.015,.27,.09,.065);
        stroke(-.025,-.08,-.16,-.24,.08); stroke(-.16,-.24,-.27,-.41,.08);
        stroke(-.025,-.08,.15,-.24,.08); stroke(.15,-.24,.22,-.41,.08);
    }
}

void append_signal_lens(RoadRenderMesh& mesh, transport::RoadGeometryPoint center,
    double height, transport::RoadGeometryPoint facing, double radius,
    std::uint32_t profile, corridor::CorridorElementType aspect,
    transport::RoadSourceNodeId node, bool priority, std::uint32_t lamp_kind) {
    constexpr unsigned sides=20;
    constexpr double tau=6.283185307179586;
    const transport::RoadGeometryPoint right{-facing.y,facing.x};
    const auto vertex=[&](double x,double y,double z,corridor::CorridorElementType element,
        bool lens = false) {
        RoadRenderVertex v{{static_cast<float>(x),static_cast<float>(y),static_cast<float>(z)},
            {.20F,.22F,.22F,1.F}};
        v.road_profile=profile;
        v.road_flags=RoadRenderJunction|RoadRenderCorridorBand|RoadRenderTrafficSignal|
            (static_cast<std::uint32_t>(element)<<road_render_element_shift)|
            (static_cast<std::uint32_t>(corridor::CorridorSurface::Concrete)<<road_render_surface_shift);
        if (lens) {
            v.asset_material = junction_signal_material_marker | lamp_kind |
                (priority ? junction_signal_priority_bit : 0U);
            v.road_coordinates[0] = static_cast<float>(junction_signal_offset(node));
        }
        mesh.vertices.push_back(v);mesh.structural_values.push_back(0);
    };
    const auto start=static_cast<std::uint32_t>(mesh.vertices.size());
    vertex(center.x,height,center.y,aspect,true);
    for(unsigned i=0;i<sides;++i) {
        const double angle=tau*i/sides;
        vertex(center.x+right.x*std::cos(angle)*radius,height+std::sin(angle)*radius,
            center.y+right.y*std::cos(angle)*radius,aspect,true);
    }
    for(unsigned i=0;i<sides;++i) {
        mesh.indices.insert(mesh.indices.end(),{start,start+1+(i+1)%sides,start+1+i});
        // A projecting upper half visor shields each circular LED aperture.
        if(i>=sides/2)continue;
        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
        for(const double projection:{0.,radius*.95})for(const unsigned edge:{i,i+1}) {
            const double angle=tau*edge/sides;
            vertex(center.x+right.x*std::cos(angle)*radius*1.16+facing.x*projection,
                height+std::sin(angle)*radius*1.16,
                center.y+right.y*std::cos(angle)*radius*1.16+facing.y*projection,
                corridor::CorridorElementType::Separator);
        }
        mesh.indices.insert(mesh.indices.end(),{base,base+1,base+2,base+1,base+3,base+2,
            base+2,base+1,base,base+2,base+3,base+1});
    }
}

bool inbound_vehicle_band(const corridor::RuntimeCorridorBand& band, bool at_from_node) noexcept {
    if (band.type != corridor::CorridorElementType::VehicleLane) return false;
    switch (band.direction) {
    case corridor::CorridorDirection::Forward: return !at_from_node;
    case corridor::CorridorDirection::Backward: return at_from_node;
    case corridor::CorridorDirection::None:
    case corridor::CorridorDirection::Bidirectional: return true;
    }
    return false;
}

struct ApproachMarkingLayout {
    bool metre_scale = false;
    bool supports_crosswalk = false;
    double crosswalk_depth = 0.0;
    double marking_gap = 0.0;
    double stop_depth = 0.0;
    double crossing_minimum = 0.0;
    double crossing_maximum = 0.0;
};

ApproachMarkingLayout approach_marking_layout(const ApproachWork& approach) noexcept {
    ApproachMarkingLayout layout{};
    const auto total_width = std::max(approach.runtime->total_width, junction_epsilon);
    layout.metre_scale = total_width >= 3.0;
    layout.crosswalk_depth = layout.metre_scale ?
        std::clamp(total_width * 0.16, 2.4, 3.0) :
        std::clamp(total_width * 0.85, 0.55, 1.4);
    layout.marking_gap = layout.metre_scale ?
        std::clamp(total_width * 0.04, 0.40, 0.80) :
        std::clamp(total_width * 0.16, 0.10, 0.25);
    layout.stop_depth = layout.metre_scale ?
        std::clamp(total_width * 0.03, 0.30, 0.45) :
        std::clamp(total_width * 0.09, 0.07, 0.14);
    layout.crossing_minimum = -approach.output.clockwise_extent +
        approach.clockwise_sidewalk_width;
    layout.crossing_maximum = approach.output.counter_clockwise_extent -
        approach.counter_clockwise_sidewalk_width;
    layout.supports_crosswalk = approach.clockwise_sidewalk_width > junction_epsilon &&
        approach.counter_clockwise_sidewalk_width > junction_epsilon &&
        layout.crossing_maximum > layout.crossing_minimum + junction_epsilon;
    return layout;
}

struct ApproachPresentationAnchors {
    transport::RoadGeometryPoint crosswalk_center{};
    transport::RoadGeometryPoint stop_line_center{};
    double vehicle_signal_along = 0.0;
    double pedestrian_signal_along = 0.0;
    double bollard_along = 0.0;
};

ApproachPresentationAnchors approach_presentation_anchors(
    const ApproachWork& approach, const ApproachMarkingLayout& layout) noexcept {
    const auto scale = layout.metre_scale ? 1.0 : 0.10;
    const auto crossing_depth = layout.supports_crosswalk ? layout.crosswalk_depth : 0.0;
    ApproachPresentationAnchors anchors{};
    anchors.crosswalk_center = add_scaled(approach.output.cutback.center,
        approach.direction, crossing_depth * 0.5);
    anchors.stop_line_center = add_scaled(approach.output.cutback.center,
        approach.direction, crossing_depth + layout.marking_gap + layout.stop_depth * 0.5);
    anchors.vehicle_signal_along = crossing_depth + layout.marking_gap + scale * 0.55;
    anchors.pedestrian_signal_along = crossing_depth + scale * 0.62;
    anchors.bollard_along = crossing_depth + scale * 0.28;
    return anchors;
}

double angle_separation(double left, double right) noexcept {
    auto difference = std::abs(left - right);
    constexpr auto pi = 3.14159265358979323846;
    while (difference > 2.0 * pi) difference -= 2.0 * pi;
    return difference > pi ? 2.0 * pi - difference : difference;
}

double approach_priority_score(const ApproachWork& approach) noexcept {
    std::size_t vehicle_lanes = 0U;
    double maximum_speed = 0.0;
    for (const auto& band : approach.runtime->bands) {
        if (band.type != corridor::CorridorElementType::VehicleLane) continue;
        ++vehicle_lanes;
        maximum_speed = std::max(maximum_speed, band.maximum_speed_kmh);
    }
    return static_cast<double>(approach.runtime->visual_style.legacy_profile_code) * 1000.0 +
        static_cast<double>(vehicle_lanes) * 50.0 + maximum_speed + approach.runtime->total_width;
}

void assign_junction_control(std::vector<ApproachWork>& approaches, RoadJunctionControl& control) {
    if (approaches.size() < 3U) return;
    const auto presentation_class = [](const ApproachWork& approach) noexcept {
        return road_presentation_profile(*approach.runtime).road_class;
    };
    const auto carries_major_traffic = [&](const ApproachWork& approach) noexcept {
        return presentation_class(approach) >= RoadPresentationClass::Collector;
    };
    const bool all_local = std::all_of(approaches.begin(), approaches.end(), [](const auto& approach) {
        return road_presentation_profile(*approach.runtime).road_class == RoadPresentationClass::Local;
    });
    if (all_local) {
        control = RoadJunctionControl::Uncontrolled;
        for (auto& approach : approaches) {
            approach.output.pedestrian_crossing =
                approach.runtime->visual_style.road_appearance == corridor::RoadAppearance::Station;
        }
        return;
    }

    std::vector<double> scores;
    scores.reserve(approaches.size());
    for (const auto& approach : approaches) scores.push_back(approach_priority_score(approach));

    std::size_t first_priority = 0U;
    std::size_t second_priority = 1U;
    double best_opposition = std::numeric_limits<double>::max();
    double best_pair_score = std::numeric_limits<double>::lowest();
    constexpr auto pi = 3.14159265358979323846;
    for (std::size_t first = 0U; first < approaches.size(); ++first) {
        for (std::size_t second = first + 1U; second < approaches.size(); ++second) {
            const auto opposition = std::abs(pi - angle_separation(
                approaches[first].output.angle, approaches[second].output.angle));
            const auto pair_score = scores[first] + scores[second];
            // Geometry owns the through route.  Classification breaks ties
            // between the two axes of a four-way intersection.
            if (opposition < best_opposition - 0.02 ||
                (std::abs(opposition - best_opposition) <= 0.02 && pair_score > best_pair_score)) {
                best_opposition = opposition;
                best_pair_score = pair_score;
                first_priority = first;
                second_priority = second;
            }
        }
    }

    // Equal-class four-way collector/arterial intersections are presented as
    // signal controlled; the traffic controller itself remains Phase 5B work.
    const auto minimum_code = std::min_element(approaches.begin(), approaches.end(), [](const auto& left,
        const auto& right) {
        return left.runtime->visual_style.legacy_profile_code < right.runtime->visual_style.legacy_profile_code;
    })->runtime->visual_style.legacy_profile_code;
    const auto maximum_code = std::max_element(approaches.begin(), approaches.end(), [](const auto& left,
        const auto& right) {
        return left.runtime->visual_style.legacy_profile_code < right.runtime->visual_style.legacy_profile_code;
    })->runtime->visual_style.legacy_profile_code;
    const auto controlled_approaches = std::count_if(approaches.begin(), approaches.end(), [](const auto& approach) {
        return road_presentation_profile(*approach.runtime).road_class >= RoadPresentationClass::Collector;
    });
    // Signals and zebra markings represent a crossing between substantial
    // streets, not every local mouth along one avenue. Requiring a third major
    // approach keeps all-major T/cross junctions controlled while an ordinary
    // arterial-through-local node remains a quiet priority junction.
    const bool equal_major_cross = approaches.size() >= 4U &&
        minimum_code == maximum_code && maximum_code >= 2U;
    if (equal_major_cross || controlled_approaches >= 3) {
        control = RoadJunctionControl::SignalizedPresentation;
        for (std::size_t index = 0U; index < approaches.size(); ++index) {
            auto& approach = approaches[index];
            // Keep the selected through axis on signalized junctions too.
            // Besides exposing the hierarchy to inspection, this lets the
            // presentation phase follow rotated and multi-arm geometry
            // instead of treating the global east/west axis as permanently
            // green.
            approach.output.priority = index == first_priority ||
                index == second_priority;
            approach.output.stop_control = true;
            // Crosswalks follow the same hierarchy as signals. Local mouths
            // at a signalized arterial junction remain traversable but do
            // not replicate zebra furniture on every neighbourhood leg.
            approach.output.pedestrian_crossing = carries_major_traffic(approach);
        }
        return;
    }

    control = RoadJunctionControl::Priority;
    approaches[first_priority].output.priority = true;
    approaches[second_priority].output.priority = true;
    for (std::size_t index = 0U; index < approaches.size(); ++index) {
        if (index == first_priority || index == second_priority) continue;
        approaches[index].output.stop_control = true;
        approaches[index].output.pedestrian_crossing = carries_major_traffic(approaches[index]);
    }
    // Preserve one purposeful crossing for a terminating or turning major
    // approach. The only suppressed case is a straight major axis through
    // otherwise local streets; repeating a zebra at every such node creates
    // the fixture's former barcode pattern.
    std::vector<const ApproachWork*> major_approaches;
    for (const auto& approach : approaches)
        if (carries_major_traffic(approach)) major_approaches.push_back(&approach);
    const bool straight_major_axis = major_approaches.size() == 2U &&
        std::abs(pi - angle_separation(major_approaches[0]->output.angle,
            major_approaches[1]->output.angle)) <= 0.25;
    if (!straight_major_axis) {
        for (auto& approach : approaches) {
            if (carries_major_traffic(approach)) approach.output.pedestrian_crossing = true;
        }
    }
    for (auto& approach : approaches) {
        if (approach.runtime->visual_style.road_appearance == corridor::RoadAppearance::Station)
            approach.output.pedestrian_crossing = true;
    }
}

} // namespace

bool road_is_embedded_dead_end(const transport::RoadNetworkSource& source,
    const transport::RoadSourceSegment& segment) {
    const auto* from = source.find_node(segment.from_node);
    const auto* to = source.find_node(segment.to_node);
    if (!from || !to || segment.grade == transport::RoadGrade::GradeSeparated ||
        segment.elevation_mode == transport::RoadElevationMode::Fixed) return false;
    const auto* junction = from->connected_segments.size() >= 3U && to->connected_segments.size() == 1U ? from :
        to->connected_segments.size() >= 3U && from->connected_segments.size() == 1U ? to : nullptr;
    if (!junction) return false;
    const auto length = transport::polyline_length(
        transport::segment_centerline(segment, from->position, to->position));
    double radius = std::numeric_limits<double>::max();
    std::size_t neighbours = 0;
    for (const auto id : junction->connected_segments) {
        if (id == segment.id) continue;
        const auto* other = source.find_segment(id);
        if (!other || other->grade != segment.grade || other->elevation_mode != segment.elevation_mode)
            return false;
        // Classification must agree in rendering and traffic even when the
        // caller has only source data. Custom visual corridor widths do not
        // change whether a source edge is traversable.
        const auto* runtime = runtime_for(*other, nullptr);
        // Use the inscribed carriageway radius, not the sidewalk or rounded
        // cap extent. This leaves genuine short access roads/courts visible.
        radius = std::min({radius,
            runtime->left_extent - outer_sidewalk_width(*runtime, true),
            runtime->right_extent - outer_sidewalk_width(*runtime, false)});
        ++neighbours;
    }
    return neighbours >= 2U && radius > junction_epsilon && length < radius * 0.5;
}

RoadJunctionGeometry build_road_junction_geometry(const transport::RoadNetworkSource& source,
    const transport::RoadSourceNode& node, const terrain::TerrainHeightfield* terrain,
    const RoadCorridorRuntimeMap* corridor_bindings, CorridorRenderLod lod,
    bool traffic_control_only) {
    const CityDetailTuningScope tuning_scope;
    RoadJunctionGeometry result{};
    result.node_id = node.id;
    result.lod = lod;
    std::vector<ApproachWork> approaches;
    approaches.reserve(node.connected_segments.size());
    double widest_width = 0.0;
    transport::RoadSegmentId widest_segment = std::numeric_limits<transport::RoadSegmentId>::max();
    std::uint32_t profile_code = 1U;
    auto floor_surface=corridor::CorridorSurface::Asphalt;
    auto floor_appearance = corridor::RoadAppearance::Standard;
    for (const auto segment_id : node.connected_segments) {
        const auto* segment = source.find_segment(segment_id);
        if (segment == nullptr ||
            (segment->from_node != node.id && segment->to_node != node.id)) continue;
        if (road_is_embedded_dead_end(source, *segment)) continue;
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
        work.clockwise_walk_height = outer_walk_height(*runtime, at_from);
        work.counter_clockwise_walk_height = outer_walk_height(*runtime, !at_from);
        work.endpoint_elevation = segment_endpoint_elevation(*segment, at_from,
            {node.position.x, node.position.y}, terrain);
        const auto width_limit = std::clamp(runtime->total_width * 2.0,
            minimum_cutback_limit, maximum_cutback_limit);
        work.cutback_limit = std::min(width_limit, work.length * 0.45);
        // A terminal approach has no second junction competing for its
        // length. Keep a full corridor width for its end cap and furniture,
        // but let acute forks meet beyond the usual two-width cutback. The
        // shared 45% budget still applies between two actual junctions.
        const auto far_id=at_from?segment->to_node:segment->from_node;
        const auto* far_node=source.find_node(far_id);
        if(far_node && far_node->connected_segments.size()==1U)
            work.cutback_limit=std::max(work.cutback_limit,
                std::min(maximum_cutback_limit,work.length-runtime->total_width));
        if (runtime->total_width > widest_width + junction_epsilon ||
            (std::abs(runtime->total_width - widest_width) <= junction_epsilon && segment_id < widest_segment)) {
            widest_width = runtime->total_width;
            widest_segment = segment_id;
            profile_code = runtime->visual_style.legacy_profile_code;
            floor_appearance = runtime->visual_style.road_appearance;
            // The shared floor belongs to this approach's actual carriageway
            // material. In particular, the built-in Arterial is Concrete;
            // forcing Asphalt here created a dark patch at every junction.
            floor_surface=runtime->visual_style.surface;
            for(const auto& band:runtime->bands)
                if(band.type==corridor::CorridorElementType::VehicleLane) {
                    floor_surface=band.surface;break;
                }
        }
        approaches.push_back(std::move(work));
    }
    if (approaches.size() < 2U) return result;
    const bool structured_junction = std::any_of(approaches.begin(), approaches.end(),
        [](const auto& approach) {
            return approach.segment->grade == transport::RoadGrade::GradeSeparated ||
                approach.segment->elevation_mode == transport::RoadElevationMode::Fixed;
        });
    std::optional<double> junction_deck_elevation;
    if (structured_junction) {
        const auto total_elevation = std::accumulate(approaches.begin(), approaches.end(), 0.0,
            [](double total, const auto& approach) {
                return total + approach.endpoint_elevation;
            });
        junction_deck_elevation = total_elevation / static_cast<double>(approaches.size());
    }
    std::sort(approaches.begin(), approaches.end(), [](const auto& left, const auto& right) {
        if (std::abs(left.output.angle - right.output.angle) > junction_epsilon) {
            return left.output.angle < right.output.angle;
        }
        return left.output.segment_id < right.output.segment_id;
    });
    assign_junction_control(approaches, result.control);

    // Retain the approach profile for markings and furniture. Asphalt's
    // material is selected by CorridorSurface, exactly as on the cutback road.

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
            } else if (approaches.size() == 2U &&
                std::isfinite(candidate_first) && std::isfinite(candidate_second)) {
                // On a width-changing bend the same boundary intersection can
                // lie behind one node ray and ahead of the other. The forward
                // side still needs its own cutback: discarding both distances
                // makes the rounded walking band double back past its mouth.
                first_distance = std::max(0.0, candidate_first);
                second_distance = std::max(0.0, candidate_second);
            }
        }
        cutbacks[index] = std::max(cutbacks[index], std::clamp(first_distance, 0.0, first.cutback_limit));
        cutbacks[next] = std::max(cutbacks[next], std::clamp(second_distance, 0.0, second.cutback_limit));
    }

    // A nearly straight two-road continuation with different widths is a
    // taper, not a traffic junction.  Pull both sweep mouths away from the
    // node and bridge them with the ordinary junction floor/sidewalk bands.
    // Equal-width continuations remain mesh-free as before.
    if (approaches.size() == 2U) {
        constexpr auto pi = 3.14159265358979323846;
        const auto separation = angle_separation(
            approaches[0].output.angle, approaches[1].output.angle);
        const auto clockwise_delta = std::abs(approaches[0].output.clockwise_extent -
            approaches[1].output.counter_clockwise_extent);
        const auto counter_clockwise_delta = std::abs(
            approaches[0].output.counter_clockwise_extent - approaches[1].output.clockwise_extent);
        const auto extent_delta = std::max(clockwise_delta, counter_clockwise_delta);
        const bool metre_scale = std::max(approaches[0].runtime->total_width,
            approaches[1].runtime->total_width) >= 3.0;
        const auto meaningful_delta = metre_scale ? 0.20 : 0.02;
        const auto bend_angle = std::abs(pi - separation);
        if (bend_angle <= pi / 6.0 && extent_delta <= meaningful_delta) {
            // Keep the finite inner-corner cutbacks: forcing these to zero
            // overlaps both swept sidewalks at every shallow curve vertex.
            // The bounded calculation above already limits unstable miters.
            result.used_bounded_fallback = bend_angle > junction_epsilon;
        } else if (bend_angle <= 0.12 && extent_delta > meaningful_delta) {
            const auto total_taper = std::clamp(extent_delta * 4.0,
                metre_scale ? 6.0 : 0.6, metre_scale ? 48.0 : 4.8);
            for (std::size_t index = 0U; index < approaches.size(); ++index) {
                cutbacks[index] = std::max(cutbacks[index],
                    std::min(total_taper * 0.5, approaches[index].cutback_limit));
            }
            result.width_transition = true;
        }
    }

    // Reserve a short ramp when a raised sidewalk meets a flush walking
    // shoulder; coincident miter points cannot carry two different heights.
    std::vector<bool> needs_walk_ramp(approaches.size(),false);
    for(std::size_t i=0;i<approaches.size();++i) {
        const auto next=(i+1)%approaches.size();
        if(approaches[i].counter_clockwise_sidewalk_width>junction_epsilon &&
            approaches[next].clockwise_sidewalk_width>junction_epsilon &&
            std::abs(approaches[i].counter_clockwise_walk_height-
                approaches[next].clockwise_walk_height)>.01)
            needs_walk_ramp[i]=needs_walk_ramp[next]=true;
    }
    for(std::size_t i=0;i<approaches.size();++i)if(needs_walk_ramp[i])
        cutbacks[i]=std::min(approaches[i].cutback_limit,cutbacks[i]+road_driveway_transition_length);

    const auto carriageway_exclusions = traffic_control_only ?
        std::vector<RoadCarriagewayExclusion>{} : local_carriageways(
            source, node, approaches, corridor_bindings, terrain, widest_width, cutbacks);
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
        work.output.cutback.deck_elevation = junction_deck_elevation;
        work.output.cutback.carriageway_exclusions = carriageway_exclusions;
        work.output.cutback.center = center;
        work.output.cutback.clockwise_edge = add_scaled(center, normal, -work.output.clockwise_extent);
        work.output.cutback.counter_clockwise_edge = add_scaled(center, normal,
            work.output.counter_clockwise_extent);
        const auto marking_layout = approach_marking_layout(work);
        const auto anchors = approach_presentation_anchors(work, marking_layout);
        const auto crossing_depth = marking_layout.supports_crosswalk ?
            marking_layout.crosswalk_depth : 0.0;
        work.output.supports_crosswalk = marking_layout.supports_crosswalk;
        work.output.total_width = work.runtime->total_width;
        work.output.outward_direction = tangent;
        work.output.stop_distance_from_node = cutbacks[index] + crossing_depth +
            marking_layout.marking_gap + marking_layout.stop_depth * 0.5;
        work.output.crosswalk_distance_from_node = cutbacks[index] + crossing_depth * 0.5;
        work.output.stop_line_center = anchors.stop_line_center;
        work.output.crosswalk_center = anchors.crosswalk_center;
        work.output.crosswalk_first = add_scaled(anchors.crosswalk_center,
            normal, marking_layout.crossing_minimum);
        work.output.crosswalk_second = add_scaled(anchors.crosswalk_center,
            normal, marking_layout.crossing_maximum);
        if (work.output.pedestrian_crossing && marking_layout.supports_crosswalk) {
            work.output.cutback.marking_clearance = marking_layout.crosswalk_depth + 0.04;
        }
        if (work.output.stop_control) {
            work.output.cutback.marking_clearance = std::max(work.output.cutback.marking_clearance,
                (marking_layout.supports_crosswalk ? marking_layout.crosswalk_depth : 0.0) +
                marking_layout.marking_gap + marking_layout.stop_depth + 0.04);
        }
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

    for (std::uint32_t inbound = 0U; inbound < result.lane_endpoints.size(); ++inbound) {
        if (!result.lane_endpoints[inbound].inbound) continue;
        for (std::uint32_t outbound = 0U; outbound < result.lane_endpoints.size(); ++outbound) {
            if (!result.lane_endpoints[outbound].outbound ||
                result.lane_endpoints[inbound].segment_id ==
                    result.lane_endpoints[outbound].segment_id) continue;
            result.movements.push_back({inbound, outbound});
        }
    }
    if (traffic_control_only) return result;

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
            const auto miter_limit = visual_miter_limit(first, second);
            const auto boundary = rounded_boundary(first.output.cutback.counter_clockwise_edge,
                second.output.cutback.clockwise_edge, first.direction, second.direction,
                miter_limit, widest_width*.5,
                lod==CorridorRenderLod::Near ? static_cast<unsigned>(std::clamp(
                    24.F*city_detail_tuning().road_density,12.F,48.F)) :
                    lod==CorridorRenderLod::Medium ? 8U : 4U);
            for (const auto point : boundary) append_unique(result.footprint, point);
        }
        if (result.footprint.size() > 1U && distance_squared(result.footprint.front(),
            result.footprint.back()) <= junction_epsilon * junction_epsilon) result.footprint.pop_back();
    }

    // Angular ordering alone is insufficient when approach mouths overlap.
    // A short split-off stub can put its mouth inside another road's cutback;
    // the resulting outline is simple, but cuts a triangular bite out of that
    // road. Validate the swept approaches, not only polygon self-intersection.
    // Only exceptional outlines use the hull; ordinary concave junctions keep
    // their existing shape. This changes rendering, never saved road topology.
    bool missing_approach_surface = false;
    for (const auto& approach : approaches) {
        if (approach.output.cutback.distance <= junction_epsilon) continue;
        for (const double fraction : {0.25, 0.5, 0.75}) {
            transport::RoadGeometryPoint center{}, tangent{};
            sample_outward(approach.outward_centerline,
                approach.output.cutback.distance * fraction, center, tangent);
            const transport::RoadGeometryPoint normal{-tangent.y, tangent.x};
            // Sample both traffic halves as well as the centreline. The outer
            // sidewalk corner is allowed to bevel and is not required here.
            for (const double offset : {-approach.output.clockwise_extent * 0.5,
                    0.0, approach.output.counter_clockwise_extent * 0.5})
                missing_approach_surface |= !polygon_contains(result.footprint,
                    add_scaled(center, normal, offset));
        }
    }
    if (missing_approach_surface || self_intersects(result.footprint) ||
        std::abs(polygon_area(result.footprint)) <= junction_epsilon) {
        result.footprint = convex_hull(std::move(result.footprint));
        result.used_convex_hull_fallback = true;
    }
    if (result.footprint.size() < 3U) return result;
    auto triangles = triangulate(result.footprint, result.used_convex_hull_fallback);
    if (triangles.empty()) return result;
    // The fallback color and surface tag describe the approach's material;
    // the shaded path uses precisely the same surface dispatch as corridors.
    const std::array<float,3> floor_color=floor_surface==corridor::CorridorSurface::Concrete ?
        std::array<float,3>{.29F,.30F,.30F} : floor_surface==corridor::CorridorSurface::Paving ?
        std::array<float,3>{.43F,.44F,.42F} : floor_surface==corridor::CorridorSurface::Ballast ?
        std::array<float,3>{.30F,.27F,.24F} : std::array<float,3>{.18F,.19F,.20F};
    result.mesh.vertices.reserve(result.footprint.size() + triangles.size() / 3U);
    result.mesh.structural_values.reserve(result.mesh.vertices.capacity());
    for (const auto point : result.footprint) {
        const auto height = junction_surface_height(terrain, junction_deck_elevation,
            point, road_junction_render_offset);
        // Carry the same VehicleLane/surface semantics as the owning sweep.
        // Profile controls road furniture, never a substitute surface tint.
        RoadRenderVertex vertex{{static_cast<float>(point.x), static_cast<float>(height),
            static_cast<float>(point.y)}, {floor_color[0], floor_color[1],
                floor_color[2], 1.0F}};
        vertex.road_profile = profile_code;
        vertex.road_flags = static_cast<std::uint32_t>(RoadRenderJunction | RoadRenderCorridorBand) |
            (static_cast<std::uint32_t>(corridor::CorridorElementType::VehicleLane) <<
                road_render_element_shift) |
            (static_cast<std::uint32_t>(floor_surface) <<
                road_render_surface_shift) | road_appearance_flags(floor_appearance);
        result.mesh.vertices.push_back(vertex);
        result.mesh.structural_values.push_back(0U);
    }
    // A junction can span several terrain samples, while its outer footprint
    // contains only mouth/corner vertices.  A single planar ear triangle lets
    // convex terrain poke through its centre even though every boundary vertex
    // is above ground.  Split every ear around a terrain-sampled interior
    // vertex.  The outer edges remain untouched, preserving the exact segment
    // mouth seam established by Phase 3B.
    result.mesh.indices.reserve(triangles.size() * 3U);
    for (std::size_t index = 0U; index + 2U < triangles.size(); index += 3U) {
        const auto first = triangles[index];
        const auto second = triangles[index + 1U];
        const auto third = triangles[index + 2U];
        const auto center = transport::RoadGeometryPoint{
            (result.footprint[first].x + result.footprint[second].x + result.footprint[third].x) / 3.0,
            (result.footprint[first].y + result.footprint[second].y + result.footprint[third].y) / 3.0};
        const auto height = junction_surface_height(terrain, junction_deck_elevation,
            center, road_junction_render_offset);
        const auto& first_color = result.mesh.vertices[first].color;
        const auto& second_color = result.mesh.vertices[second].color;
        const auto& third_color = result.mesh.vertices[third].color;
        RoadRenderVertex vertex{{static_cast<float>(center.x), static_cast<float>(height),
            static_cast<float>(center.y)}, {
                (first_color[0] + second_color[0] + third_color[0]) / 3.0F,
                (first_color[1] + second_color[1] + third_color[1]) / 3.0F,
                (first_color[2] + second_color[2] + third_color[2]) / 3.0F, 1.0F}};
        vertex.road_profile = profile_code;
        vertex.road_flags = static_cast<std::uint32_t>(RoadRenderJunction | RoadRenderCorridorBand) |
            (static_cast<std::uint32_t>(corridor::CorridorElementType::VehicleLane) <<
                road_render_element_shift) |
            (static_cast<std::uint32_t>(floor_surface) <<
                road_render_surface_shift) | road_appearance_flags(floor_appearance);
        const auto center_index = static_cast<std::uint32_t>(result.mesh.vertices.size());
        result.mesh.vertices.push_back(vertex);
        result.mesh.structural_values.push_back(0U);
        result.mesh.indices.insert(result.mesh.indices.end(), {
            first, second, center_index,
            second, third, center_index,
            third, first, center_index});
    }

    // An elevated node needs its own continuous slab. Previously only the
    // incoming segment boxes existed, leaving T/curve connections as several
    // overlapping rectangular ends with no shared underside.
    const auto node_ground = terrain == nullptr ? 0.0 :
        static_cast<double>(terrain->sample_render_height(node.position.x, node.position.y));
    const bool elevated_deck = junction_deck_elevation &&
        *junction_deck_elevation - node_ground >= 1.0;
    if (elevated_deck) {
        constexpr std::uint8_t bridge_structural_value = 40U;
        const auto deck_depth = std::clamp(widest_width * 0.028, 0.14, 0.48);
        const auto bottom_y = *junction_deck_elevation - deck_depth;
        const auto bottom_base = static_cast<std::uint32_t>(result.mesh.vertices.size());
        for (const auto point : result.footprint) {
            result.mesh.vertices.push_back({{static_cast<float>(point.x),
                static_cast<float>(bottom_y), static_cast<float>(point.y)}, {}});
            result.mesh.structural_values.push_back(bridge_structural_value);
        }
        for (std::size_t index = 0U; index + 2U < triangles.size(); index += 3U) {
            result.mesh.indices.insert(result.mesh.indices.end(), {
                bottom_base + triangles[index], bottom_base + triangles[index + 2U],
                bottom_base + triangles[index + 1U]});
        }
        for (std::size_t index = 0U; index < result.footprint.size(); ++index) {
            const auto next = (index + 1U) % result.footprint.size();
            const auto& first = result.footprint[index];
            const auto& second = result.footprint[next];
            const auto wall_base = static_cast<std::uint32_t>(result.mesh.vertices.size());
            for (const auto [point, y] : std::array<std::pair<transport::RoadGeometryPoint, double>, 4U>{
                std::pair{first, bottom_y}, std::pair{second, bottom_y},
                std::pair{second, *junction_deck_elevation + road_junction_render_offset},
                std::pair{first, *junction_deck_elevation + road_junction_render_offset}}) {
                result.mesh.vertices.push_back({{static_cast<float>(point.x),
                    static_cast<float>(y), static_cast<float>(point.y)}, {}});
                result.mesh.structural_values.push_back(bridge_structural_value);
            }
            result.mesh.indices.insert(result.mesh.indices.end(), {wall_base, wall_base + 1U,
                wall_base + 2U, wall_base, wall_base + 2U, wall_base + 3U});
        }

        // Segment-side barriers stop at their cutback so they never cross a
        // road mouth. Continue the safety envelope around the exposed outside
        // of the elevated node itself, skipping only those mouth edges.
        const auto same_point = [](transport::RoadGeometryPoint left,
            transport::RoadGeometryPoint right) {
            return distance_squared(left, right) <= 1.0e-6;
        };
        const bool noise_barrier = widest_width >= 16.0;
        const auto barrier_base = *junction_deck_elevation + road_surface_render_offset +
            road_sidewalk_render_height(widest_width);
        const auto barrier_width = noise_barrier ? 0.08 : 0.065;
        for (std::size_t index = 0U; index < result.footprint.size(); ++index) {
            const auto next = (index + 1U) % result.footprint.size();
            const auto first = result.footprint[index];
            const auto second = result.footprint[next];
            const bool road_mouth = std::any_of(approaches.begin(), approaches.end(),
                [first, second, &same_point](const auto& approach) {
                    const auto clockwise = approach.output.cutback.clockwise_edge;
                    const auto counter_clockwise = approach.output.cutback.counter_clockwise_edge;
                    return (same_point(first, clockwise) && same_point(second, counter_clockwise)) ||
                        (same_point(first, counter_clockwise) && same_point(second, clockwise));
                });
            if (road_mouth) continue;
            if (noise_barrier) {
                append_junction_barrier_box(result.mesh, first, second,
                    barrier_base + 0.08, barrier_width, 1.55, profile_code, floor_appearance);
            } else {
                append_junction_barrier_box(result.mesh, first, second,
                    barrier_base + 0.46, barrier_width, 0.07, profile_code, floor_appearance);
                append_junction_barrier_box(result.mesh, first, second,
                    barrier_base + 0.94, barrier_width, 0.07, profile_code, floor_appearance);
            }
            ++result.mesh.fence_sections;
        }
    }

    // Restore the outer pedestrian bands between adjacent mouths. The
    // 180-degree sector of a T junction becomes one continuous back-side
    // sidewalk, while a four-way junction naturally produces four corners.
    // Keep the actual curb/sidewalk join at every LOD. Collapsing it in the
    // far mesh exposed a visibly square asphalt splice until the camera crossed
    // the near-detail threshold. Paint and roadside props may still simplify.
    for (std::size_t index = 0U; index < approaches.size(); ++index) {
        const auto next = (index + 1U) % approaches.size();
        const auto& first = approaches[index];
        const auto& second = approaches[next];
        // A raised sidewalk must taper into the verge of a narrow/shared
        // street. Requiring both mouths to have sidewalks drops the entire
        // corner band and leaves the wider street's curb abruptly cut off.
        if (first.counter_clockwise_sidewalk_width <= junction_epsilon &&
            second.clockwise_sidewalk_width <= junction_epsilon) continue;
        const auto first_inner_extent = std::max(0.0,
            first.output.counter_clockwise_extent - first.counter_clockwise_sidewalk_width);
        const auto second_inner_extent = std::max(0.0,
            second.output.clockwise_extent - second.clockwise_sidewalk_width);
        const auto first_inner = add_scaled(first.output.cutback.center, first.normal, first_inner_extent);
        const auto second_inner = add_scaled(second.output.cutback.center, second.normal, -second_inner_extent);
        // Trace both sidewalk boundaries through the corner. A single quad
        // pinches oblique/T joins, while a single miter makes an angular tip.
        const auto boundary = [&](transport::RoadGeometryPoint start,
                                  transport::RoadGeometryPoint end) {
            return rounded_boundary(start, end, first.direction, second.direction,
                visual_miter_limit(first, second), widest_width*.5,
                lod==CorridorRenderLod::Near ? static_cast<unsigned>(std::clamp(
                    24.F*city_detail_tuning().road_density,12.F,48.F)) :
                    lod==CorridorRenderLod::Medium ? 8U : 4U);
        };
        auto outer_boundary = boundary(first.output.cutback.counter_clockwise_edge,
            second.output.cutback.clockwise_edge);
        outer_boundary.erase(std::unique(outer_boundary.begin(),outer_boundary.end(),
            [](const auto& a,const auto& b) {
                return distance_squared(a,b)<=junction_epsilon*junction_epsilon;
            }),outer_boundary.end());
        auto inner_boundary = inset_sidewalk_boundary(outer_boundary,
            first.counter_clockwise_sidewalk_width,second.clockwise_sidewalk_width,
            first_inner,second_inner);
        const bool paired_strip=!inner_boundary.empty();
        // At an exact inside corner the outer edge is one point. The walking
        // area is its fan to the two mouth edges, not a zero-area ribbon.
        if (!paired_strip) inner_boundary=boundary(first_inner,second_inner);
        std::vector<transport::RoadGeometryPoint> patch = outer_boundary;
        patch.insert(patch.end(), inner_boundary.rbegin(), inner_boundary.rend());
        if (!paired_strip) patch.erase(std::unique(patch.begin(), patch.end(), [](const auto& left, const auto& right) {
            return distance_squared(left, right) <= junction_epsilon * junction_epsilon;
        }), patch.end());
        if (!paired_strip && patch.size() > 1U && distance_squared(patch.front(), patch.back()) <=
            junction_epsilon * junction_epsilon) patch.pop_back();
        if (patch.size() < 3U || (!paired_strip &&
            std::abs(polygon_area(patch)) <= junction_epsilon)) continue;
        bool patch_hull = false;
        std::vector<std::uint32_t> patch_indices;
        if (paired_strip) {
            // Tessellate corresponding edges directly: a convex-hull fallback
            // must never fill the hollow of a curved sidewalk band.
            const auto count=static_cast<std::uint32_t>(outer_boundary.size());
            const auto triangle=[&](std::uint32_t a,std::uint32_t b,std::uint32_t c) {
                const auto area=orientation(patch[a],patch[b],patch[c]);
                if (std::abs(area)<=junction_epsilon) return;
                if (area<0.0) std::swap(b,c);
                patch_indices.insert(patch_indices.end(),{a,b,c});
            };
            for (std::uint32_t i=0;i+1<count;++i) {
                triangle(i,i+1,2*count-1-i);
                triangle(i+1,2*count-2-i,2*count-1-i);
            }
        } else patch_indices=triangulate(patch,patch_hull);
        if (patch_indices.empty()) continue;
        result.used_convex_hull_fallback = result.used_convex_hull_fallback || patch_hull;
        const auto base = static_cast<std::uint32_t>(result.mesh.vertices.size());
        const auto first_height=first.counter_clockwise_walk_height;
        const auto second_height=second.clockwise_walk_height;
        const bool flush_walk=std::max(first_height,second_height)<=road_shoulder_render_offset+junction_epsilon;
        const bool use_first_finish = first.runtime->total_width >= second.runtime->total_width;
        const auto& finish_approach = use_first_finish ? first : second;
        std::vector<double> walk_stations(outer_boundary.size(),0.0);
        for(std::size_t i=1;i<outer_boundary.size();++i)
            walk_stations[i]=walk_stations[i-1]+std::sqrt(distance_squared(outer_boundary[i-1],outer_boundary[i]));
        const auto walk_height=[&](transport::RoadGeometryPoint point) {
            if(paired_strip && walk_stations.back()>junction_epsilon) {
                for(std::size_t i=0;i<outer_boundary.size();++i)
                    if(distance_squared(point,outer_boundary[i])<junction_epsilon ||
                        distance_squared(point,inner_boundary[i])<junction_epsilon)
                        return std::lerp(first_height,second_height,walk_stations[i]/walk_stations.back());
            }
            const auto a=std::sqrt(distance_squared(point,first_inner));
            const auto b=std::sqrt(distance_squared(point,second_inner));
            return std::lerp(first_height,second_height,a+b>junction_epsilon?a/(a+b):.5);
        };
        const auto flags = static_cast<std::uint32_t>(RoadRenderJunction | RoadRenderCorridorBand) |
            ((flush_walk?road_render_pedestrian_shoulder_element:
                static_cast<std::uint32_t>(corridor::CorridorElementType::Sidewalk)) << road_render_element_shift) |
            (flush_walk ? static_cast<std::uint32_t>(corridor::CorridorSurface::Concrete)
                << road_render_surface_shift : approach_walk_surface_flags(finish_approach, !use_first_finish)) |
            road_appearance_flags(finish_approach.runtime->visual_style.road_appearance);
        for (const auto point : patch) {
            const auto height = junction_surface_height(terrain, junction_deck_elevation,
                point, road_surface_render_offset + walk_height(point));
            RoadRenderVertex vertex{{static_cast<float>(point.x), static_cast<float>(height),
                static_cast<float>(point.y)}, {0.43F, 0.44F, 0.42F, 1.0F}};
            vertex.road_profile = profile_code;
            vertex.road_flags = flags;
            result.mesh.vertices.push_back(vertex);
            result.mesh.structural_values.push_back(0U);
        }
        for (const auto patch_index : patch_indices) result.mesh.indices.push_back(base + patch_index);
        // The road-facing edge of a corner patch is a real curb, not a dark
        // line painted on a coplanar sidewalk.  The crossing ramps generated
        // below occupy the mouth edges and therefore remain open.
        if (!flush_walk) {
            const auto curb_flags = static_cast<std::uint32_t>(RoadRenderJunction |
                RoadRenderCorridorBand | RoadRenderCurbFace) |
                (static_cast<std::uint32_t>(corridor::CorridorElementType::Sidewalk) <<
                    road_render_element_shift) |
                (static_cast<std::uint32_t>(corridor::CorridorSurface::Concrete) <<
                    road_render_surface_shift);
            const auto curb_base = static_cast<std::uint32_t>(result.mesh.vertices.size());
            for (const auto point : inner_boundary) {
                const auto road_height = junction_surface_height(terrain, junction_deck_elevation,
                    point, road_surface_render_offset);
                const auto top_height = junction_surface_height(terrain, junction_deck_elevation,
                    point, road_surface_render_offset + walk_height(point));
                for (const auto height : {road_height, top_height}) {
                    RoadRenderVertex vertex{{static_cast<float>(point.x), static_cast<float>(height),
                        static_cast<float>(point.y)}, {0.34F, 0.35F, 0.34F, 1.0F}};
                    vertex.road_profile = profile_code;
                    vertex.road_flags = curb_flags;
                    result.mesh.vertices.push_back(vertex);
                    result.mesh.structural_values.push_back(0U);
                }
            }
            for (std::uint32_t edge = 0; edge + 1 < inner_boundary.size(); ++edge) {
                const auto row = curb_base + edge * 2U;
                result.mesh.indices.insert(result.mesh.indices.end(), {
                    row, row + 1U, row + 2U, row + 1U, row + 3U, row + 2U});
            }
        }
        ++result.sidewalk_corner_patches;
    }

    // Anchor the walking surface to each actual clipped mouth. On acute or
    // unequal-width joins the corner boundary can turn immediately sideways;
    // its offset alone cannot cover the full incoming sidewalk cross-section.
    // A short apron preserves that boundary condition. The same carriageway
    // clipping below removes parts occupied by another arm, so these never
    // form a raised barrier across a live lane.
    for(const auto& approach:approaches) {
        for(const bool clockwise:{false,true}) {
            const double width=clockwise?approach.clockwise_sidewalk_width:
                approach.counter_clockwise_sidewalk_width;
            if(width<=junction_epsilon)continue;
            const double extent=clockwise?-approach.output.clockwise_extent:
                approach.output.counter_clockwise_extent;
            const double inner=extent+(clockwise?width:-width);
            const double walk_height=clockwise?approach.clockwise_walk_height:
                approach.counter_clockwise_walk_height;
            const bool flush_walk=walk_height<=road_shoulder_render_offset+junction_epsilon;
            const double depth=std::min(std::max(width*.5,.08),
                std::max(approach.output.cutback.distance,.08));
            const auto center=approach.output.cutback.center;
            const auto inside=add_scaled(center,approach.direction,-depth);
            std::array<transport::RoadGeometryPoint,4> points{
                add_scaled(center,approach.normal,extent),add_scaled(inside,approach.normal,extent),
                add_scaled(inside,approach.normal,inner),add_scaled(center,approach.normal,inner)};
            if(polygon_area(points)<0.0)std::reverse(points.begin(),points.end());
            const auto base=static_cast<std::uint32_t>(result.mesh.vertices.size());
            const auto flags=static_cast<std::uint32_t>(RoadRenderJunction|RoadRenderCorridorBand)|
                ((flush_walk?road_render_pedestrian_shoulder_element:
                    static_cast<std::uint32_t>(corridor::CorridorElementType::Sidewalk))<<road_render_element_shift)|
                (flush_walk ? static_cast<std::uint32_t>(corridor::CorridorSurface::Concrete)
                    << road_render_surface_shift : approach_walk_surface_flags(approach, clockwise)) |
                road_appearance_flags(approach.runtime->visual_style.road_appearance);
            for(const auto point:points) {
                const auto height=junction_surface_height(terrain,junction_deck_elevation,point,
                    road_surface_render_offset+walk_height);
                RoadRenderVertex vertex{{static_cast<float>(point.x),static_cast<float>(height),
                    static_cast<float>(point.y)},{.43F,.44F,.42F,1.F}};
                vertex.road_flags=flags;vertex.road_profile=profile_code;
                result.mesh.vertices.push_back(vertex);result.mesh.structural_values.push_back(0U);
            }
            result.mesh.indices.insert(result.mesh.indices.end(),{base,base+1U,base+2U,base,base+2U,base+3U});
        }
    }

    // Presentation-only approach markings. They do not create lane movements
    // or alter simulation: stop lines cover inbound vehicle bands, while zebra
    // crossings are emitted only where both outer sidewalk bands exist.
    if (approaches.size() >= 3U && lod != CorridorRenderLod::Far) {
        for (const auto& approach : approaches) {
            const auto& runtime = *approach.runtime;
            // Built-in roads still use the compact legacy city scale, while
            // Road Builder corridors use the Phase 2 metre-based dimensions.
            // Give both families the same readable proportions instead of
            // compressing five hairlines into a few centimetres.
            const auto layout = approach_marking_layout(approach);
            const auto metre_scale = layout.metre_scale;
            const auto crosswalk_depth = layout.crosswalk_depth;
            const auto stop_depth = layout.stop_depth;
            const auto crossing_minimum = layout.crossing_minimum;
            const auto crossing_maximum = layout.crossing_maximum;
            const auto supports_crosswalk = layout.supports_crosswalk;
            const auto anchors = approach_presentation_anchors(approach, layout);

            double inbound_minimum = std::numeric_limits<double>::max();
            double inbound_maximum = std::numeric_limits<double>::lowest();
            for (const auto& band : runtime.bands) {
                if (!inbound_vehicle_band(band, approach.output.at_from_node)) continue;
                const auto minimum = approach.output.at_from_node ? band.minimum_offset : -band.maximum_offset;
                const auto maximum = approach.output.at_from_node ? band.maximum_offset : -band.minimum_offset;
                inbound_minimum = std::min(inbound_minimum, minimum);
                inbound_maximum = std::max(inbound_maximum, maximum);
            }
            if (approach.output.stop_control && inbound_maximum > inbound_minimum + junction_epsilon) {
                const auto center = anchors.stop_line_center;
                append_marking_quad(result.mesh, {
                    add_scaled(add_scaled(center, approach.direction, -stop_depth * 0.5), approach.normal, inbound_minimum),
                    add_scaled(add_scaled(center, approach.direction, stop_depth * 0.5), approach.normal, inbound_minimum),
                    add_scaled(add_scaled(center, approach.direction, stop_depth * 0.5), approach.normal, inbound_maximum),
                    add_scaled(add_scaled(center, approach.direction, -stop_depth * 0.5), approach.normal, inbound_maximum)},
                    terrain, junction_deck_elevation, profile_code, RoadRenderStopLine);
                ++result.stop_lines;
                // A signal's stop bar is not a Japanese STOP control. Word
                // paint and the triangular sign belong only to priority mouths.
                if (lod == CorridorRenderLod::Near && road_stop_word_art_assigned &&
                    result.control == RoadJunctionControl::Priority) {
                    const double scale = metre_scale ? 1.0 : 0.10;
                    const double text_depth = scale * road_stop_word_length;
                    const double text_width = scale * road_stop_word_width;
                    const double start_distance = approach.output.cutback.distance +
                        (supports_crosswalk ? crosswalk_depth : 0.0) + layout.marking_gap +
                        stop_depth + scale * road_stop_word_line_gap;
                    const auto text_left = (inbound_minimum + inbound_maximum - text_width) * .5;
                    const auto text_right = text_left + text_width;
                    // Each end owns half its approach. A full-length marking
                    // that cannot fit is omitted rather than squeezed or painted
                    // across the adjacent node's crossing. Follow curved roads.
                    if (start_distance + text_depth <= approach.length * .5 &&
                        text_width + scale * .3 <= inbound_maximum - inbound_minimum) {
                        transport::RoadGeometryPoint first{}, last{}, first_tangent{}, last_tangent{};
                        sample_outward(approach.outward_centerline, start_distance, first, first_tangent);
                        sample_outward(approach.outward_centerline, start_distance + text_depth,
                            last, last_tangent);
                        const transport::RoadGeometryPoint first_normal{-first_tangent.y, first_tangent.x};
                        const transport::RoadGeometryPoint last_normal{-last_tangent.y, last_tangent.x};
                        if (first_tangent.x * last_tangent.x + first_tangent.y * last_tangent.y > .97) {
                            append_stop_text_decal(result.mesh, {
                                add_scaled(first, first_normal, text_left),
                                add_scaled(last, last_normal, text_left),
                                add_scaled(last, last_normal, text_right),
                                add_scaled(first, first_normal, text_right)},
                                terrain, junction_deck_elevation, profile_code);
                            ++result.mesh.roadside_marking_count;
                        }
                    }
                }
            }

            if (lod == CorridorRenderLod::Near && road_japanese_sign_art_assigned &&
                result.control == RoadJunctionControl::Priority &&
                inbound_maximum > inbound_minimum + junction_epsilon) {
                const double scale = metre_scale ? 1.0 : .10;
                const bool stop_sign = approach.output.stop_control;
                const bool crossing_sign = approach.output.pedestrian_crossing && supports_crosswalk;
                if ((stop_sign || crossing_sign) &&
                    approach.clockwise_sidewalk_width >= scale * .4) {
                    // Arriving traffic keeps left. The pole stays inside its
                    // outer pedestrian band, beyond the tactile crossing ramp.
                    const auto sign_position = add_scaled(add_scaled(anchors.stop_line_center,
                        approach.direction, scale * .45), approach.normal,
                        -approach.output.clockwise_extent +
                            std::min(approach.clockwise_sidewalk_width * .5, scale * .35));
                    const auto ground_y = junction_surface_height(terrain, junction_deck_elevation,
                        sign_position, road_surface_render_offset +
                            approach.clockwise_walk_height);
                    append_japanese_road_sign(result.mesh,
                        stop_sign ? JapaneseRoadSign::Stop : JapaneseRoadSign::Crosswalk,
                        sign_position, ground_y, approach.direction, scale, profile_code);
                }
            }

            if (lod != CorridorRenderLod::Near || !approach.output.pedestrian_crossing ||
                !supports_crosswalk) continue;
            // The crossing as a whole connects the two inner sidewalk edges.
            // Zebra bars run along the road and are repeated laterally across
            // that span; a transverse bar would be indistinguishable from a
            // stack of stop lines. Metre-scale corridors target roughly equal
            // 0.45 m bars/gaps, while compact legacy roads keep four readable
            // bars fitted proportionally into their carriageway.
            const auto crossing_width = crossing_maximum - crossing_minimum;
            const auto appearance = runtime.visual_style.road_appearance;
            const bool station = appearance == corridor::RoadAppearance::Station;
            const bool residential = appearance == corridor::RoadAppearance::Residential;
            const auto target_bar = metre_scale ? (station ? 0.50 : residential ? 0.36 : 0.43) :
                crossing_width / 9.0;
            const auto target_gap = metre_scale ? (station ? 0.40 : 0.50) : target_bar;
            const auto stripe_count = metre_scale ?
                std::clamp<std::size_t>(static_cast<std::size_t>(std::floor(
                    (crossing_width + target_gap) / (target_bar + target_gap))), 3U, 40U) : 4U;
            const auto target_used_width = static_cast<double>(stripe_count) * target_bar +
                static_cast<double>(stripe_count - 1U) * target_gap;
            const auto fitted_bar = target_used_width <= crossing_width ? target_bar :
                crossing_width / static_cast<double>(stripe_count * 2U - 1U);
            const auto fitted_gap = target_used_width <= crossing_width ? target_gap : fitted_bar;
            const auto used_width = static_cast<double>(stripe_count) * fitted_bar +
                static_cast<double>(stripe_count - 1U) * fitted_gap;
            const auto margin = std::max(0.0, (crossing_width - used_width) * 0.5);

            // A raised median is cut back through the zebra crossing and its
            // adjacent stop-line clearance. Keep that entire opening paved at
            // road level so no terrain strip remains before the median resumes.
            for (const auto& band : runtime.bands) {
                if (band.type != corridor::CorridorElementType::Median) continue;
                const auto band_minimum = approach.output.at_from_node ?
                    band.minimum_offset : -band.maximum_offset;
                const auto band_maximum = approach.output.at_from_node ?
                    band.maximum_offset : -band.minimum_offset;
                const auto infill_minimum = std::max(crossing_minimum, band_minimum);
                const auto infill_maximum = std::min(crossing_maximum, band_maximum);
                if (infill_maximum <= infill_minimum + junction_epsilon) continue;
                const auto infill_depth = std::max(crosswalk_depth,
                    approach.output.cutback.marking_clearance);
                const auto center = add_scaled(approach.output.cutback.center,
                    approach.direction, infill_depth * 0.5);
                append_crossing_infill_quad(result.mesh, {
                    add_scaled(add_scaled(center, approach.direction, -infill_depth * 0.5),
                        approach.normal, infill_minimum),
                    add_scaled(add_scaled(center, approach.direction, infill_depth * 0.5),
                        approach.normal, infill_minimum),
                    add_scaled(add_scaled(center, approach.direction, infill_depth * 0.5),
                        approach.normal, infill_maximum),
                    add_scaled(add_scaled(center, approach.direction, -infill_depth * 0.5),
                        approach.normal, infill_maximum)},
                    terrain, junction_deck_elevation, profile_code, runtime.visual_style);
                ++result.median_crossing_infills;
            }

            const auto stripe_period = fitted_bar + fitted_gap;
            const auto stripe_duty = static_cast<float>(fitted_bar / stripe_period);
            const auto stripe_phase_start = (1.0F - stripe_duty) * 0.5F;
            const auto stripe_phase_end = stripe_phase_start +
                static_cast<float>(used_width / stripe_period);
            const auto crossing_start = crossing_minimum + margin;
            const auto crossing_end = crossing_start + used_width;
            const auto center = anchors.crosswalk_center;
            append_crosswalk_quad(result.mesh, {
                add_scaled(add_scaled(center, approach.direction, -crosswalk_depth * 0.5),
                    approach.normal, crossing_start),
                add_scaled(add_scaled(center, approach.direction, crosswalk_depth * 0.5),
                    approach.normal, crossing_start),
                add_scaled(add_scaled(center, approach.direction, crosswalk_depth * 0.5),
                    approach.normal, crossing_end),
                add_scaled(add_scaled(center, approach.direction, -crosswalk_depth * 0.5),
                    approach.normal, crossing_end)},
                {stripe_phase_start, stripe_phase_start, stripe_phase_end, stripe_phase_end},
                stripe_duty, terrain, junction_deck_elevation, profile_code, appearance,
                runtime.visual_style.surface);
            result.crosswalk_stripes += stripe_count;

            // Connect the zebra crossing to both sidewalks.  The ramp's two
            // carriageway-side vertices sit nearly at road level and its outer
            // vertices meet the raised sidewalk; a tactile warning patch is
            // then placed on the level landing behind it.
            const auto ramp_depth = crosswalk_depth;
            const auto add_crossing_landing = [&](double inner_lateral, double sidewalk_width,
                double outward_sign) {
                const auto ramp_width = std::min(sidewalk_width,
                    metre_scale ? 1.2 : std::max(0.045, sidewalk_width * 0.75));
                if (ramp_width <= junction_epsilon) return;
                const auto outer_lateral = inner_lateral + outward_sign * ramp_width;
                const auto center = anchors.crosswalk_center;
                const auto sidewalk_height = inner_lateral<0.0?approach.clockwise_walk_height:
                    approach.counter_clockwise_walk_height;
                if(sidewalk_height<=road_shoulder_render_offset+junction_epsilon)return;
                append_pedestrian_quad(result.mesh, {
                    add_scaled(add_scaled(center, approach.direction, -ramp_depth * 0.5),
                        approach.normal, inner_lateral),
                    add_scaled(add_scaled(center, approach.direction, ramp_depth * 0.5),
                        approach.normal, inner_lateral),
                    add_scaled(add_scaled(center, approach.direction, ramp_depth * 0.5),
                        approach.normal, outer_lateral),
                    add_scaled(add_scaled(center, approach.direction, -ramp_depth * 0.5),
                        approach.normal, outer_lateral)},
                    {0.002, 0.002, sidewalk_height, sidewalk_height},
                    terrain, junction_deck_elevation, profile_code, RoadRenderCurbRamp, appearance);
                ++result.curb_ramps;

                const auto tactile_inner = inner_lateral + outward_sign * ramp_width * 0.64;
                const auto tactile_outer = inner_lateral + outward_sign * ramp_width * 0.94;
                const auto tactile_half_depth = ramp_depth * 0.34;
                append_pedestrian_quad(result.mesh, {
                    add_scaled(add_scaled(center, approach.direction, -tactile_half_depth),
                        approach.normal, tactile_inner),
                    add_scaled(add_scaled(center, approach.direction, tactile_half_depth),
                        approach.normal, tactile_inner),
                    add_scaled(add_scaled(center, approach.direction, tactile_half_depth),
                        approach.normal, tactile_outer),
                    add_scaled(add_scaled(center, approach.direction, -tactile_half_depth),
                        approach.normal, tactile_outer)},
                    {sidewalk_height + 0.002, sidewalk_height + 0.002,
                        sidewalk_height + 0.002, sidewalk_height + 0.002},
                    terrain, junction_deck_elevation, profile_code, RoadRenderTactilePaving, appearance);
                ++result.tactile_patches;
            };
            add_crossing_landing(crossing_minimum, approach.clockwise_sidewalk_width, -1.0);
            add_crossing_landing(crossing_maximum, approach.counter_clockwise_sidewalk_width, 1.0);
        }
    }

    // Allocate all signal supports together. A locally valid sidewalk point
    // may coincide with the next fork's mast or its projecting head/arm.
    struct SignalPlacement {
        transport::RoadGeometryPoint pole{};
        transport::RoadGeometryPoint assembly_center{};
        transport::RoadGeometryPoint direction{}, normal{};
        double scale = 1.0;
    };
    std::vector<SignalPlacement> signal_placements;
    if (lod == CorridorRenderLod::Near &&
        result.control == RoadJunctionControl::SignalizedPresentation) {
        const auto separated = [](const SignalPlacement& a, const SignalPlacement& b) {
            if (distance_squared(a.pole,b.pole) < std::pow(1.5*std::max(a.scale,b.scale),2))
                return false;
            const auto delta=subtract(b.assembly_center,a.assembly_center);
            // Conservative OBB enclosing mast, arm, vehicle and pedestrian
            // heads in plan view. Test all four separating axes, not just
            // centre distances (long arms can cross well-separated bases).
            for (const auto axis : {a.direction,a.normal,b.direction,b.normal}) {
                const auto dot=[axis](auto v){return axis.x*v.x+axis.y*v.y;};
                const auto reach=[&](const SignalPlacement& p) {
                    return p.scale*(.22*std::abs(dot(p.direction))+
                        1.65*std::abs(dot(p.normal))+.10);
                };
                if (std::abs(dot(delta)) >= reach(a)+reach(b)) return true;
            }
            return false;
        };
        for (const auto& approach:approaches) {
            const auto layout=approach_marking_layout(approach);
            const auto anchors=approach_presentation_anchors(approach,layout);
            const double scale=layout.metre_scale?1.0:.10;
            const double width=approach.counter_clockwise_sidewalk_width;
            const double inset=std::min(width*.5,scale*.20);
            const double lateral=width>junction_epsilon?
                approach.output.counter_clockwise_extent-inset:
                approach.output.counter_clockwise_extent+scale*.35;
            // Reconstruct this approach's clipped walking ribbon with the
            // same averaged sample tangents used by the segment renderer.
            // Requiring one complete supporting quad is conservative at a
            // curved sample seam and never accepts a base over a mesh gap.
            std::vector<transport::RoadGeometryPoint> sweep_points{approach.output.cutback.center};
            double walked=0.0;
            for (std::size_t i=1;i<approach.outward_centerline.size();++i) {
                walked+=std::sqrt(distance_squared(approach.outward_centerline[i-1],
                    approach.outward_centerline[i]));
                if (walked>approach.output.cutback.distance+junction_epsilon)
                    sweep_points.push_back(approach.outward_centerline[i]);
            }
            std::vector<RoadCarriagewayExclusion> supporting_walk;
            std::vector<std::pair<transport::RoadGeometryPoint,transport::RoadGeometryPoint>> edges;
            for (std::size_t i=0;i<sweep_points.size();++i) {
                auto d=subtract(sweep_points[std::min(i+1,sweep_points.size()-1)],
                    sweep_points[i==0?0:i-1]);
                const auto length=std::hypot(d.x,d.y);
                if (length<=junction_epsilon) continue;
                const transport::RoadGeometryPoint n{-d.y/length,d.x/length};
                edges.emplace_back(add_scaled(sweep_points[i],n,
                    approach.output.counter_clockwise_extent-width),
                    add_scaled(sweep_points[i],n,approach.output.counter_clockwise_extent));
            }
            if (width>=scale*.22) for (std::size_t i=1;i<edges.size();++i)
                supporting_walk.push_back({edges[i-1].first,edges[i].first,
                    edges[i].second,edges[i-1].second});
            const auto other_id=approach.output.at_from_node?approach.segment->to_node:
                approach.segment->from_node;
            const auto* other=source.find_node(other_id);
            const double far_reserve=other!=nullptr&&other->connected_segments.size()>1?
                approach.cutback_limit:scale*.25;
            SignalPlacement chosen{};
            bool placed=false;
            // The crossing/stop anchors stay authoritative. Only hardware is
            // relocated into a verified bay beyond the crossing, bounded by
            // the actual approach endpoint rather than an arbitrary offset.
            for (double shift=0.0; shift<=12.0*scale+junction_epsilon; shift+=.75*scale) {
                const double station=approach.output.cutback.distance+
                    anchors.vehicle_signal_along+shift;
                if (station+far_reserve>=approach.length) break;
                transport::RoadGeometryPoint center{},direction=approach.direction;
                sample_outward(approach.outward_centerline,station,center,direction);
                const transport::RoadGeometryPoint normal{-direction.y,direction.x};
                SignalPlacement candidate{add_scaled(center,normal,lateral),{},direction,normal,scale};
                candidate.assembly_center=add_scaled(candidate.pole,normal,-scale*1.075);
                RoadCarriagewayExclusion footprint{};
                for (std::size_t corner=0;corner<4;++corner) {
                    constexpr std::array<double,4> alongs{-.11,.11,.11,-.11};
                    constexpr std::array<double,4> acrosses{-.11,-.11,.11,.11};
                    footprint[corner]=add_scaled(add_scaled(candidate.pole,direction,
                        scale*alongs[corner]),normal,scale*acrosses[corner]);
                }
                bool clear=std::any_of(supporting_walk.begin(),supporting_walk.end(),
                    [&](const auto& quad) {
                        return !self_intersects(quad)&&std::all_of(footprint.begin(),footprint.end(),
                            [&](const auto point){return polygon_contains(quad,point);});
                    });
                // Exact polygon overlap, not merely four isolated samples:
                // another road can cross the base without containing a corner.
                for (const auto& exclusion:carriageway_exclusions) {
                    for (const auto point:footprint) if (polygon_contains(exclusion,point)) clear=false;
                    for (const auto point:exclusion) if (polygon_contains(footprint,point)) clear=false;
                    for (std::size_t a=0;a<4;++a) for (std::size_t b=0;b<4;++b)
                        if (proper_intersection(footprint[a],footprint[(a+1)%4],
                            exclusion[b],exclusion[(b+1)%4])) clear=false;
                }
                for (const auto& old:signal_placements) if (!separated(old,candidate)) clear=false;
                if (!clear) continue;
                chosen=candidate;placed=true;break;
            }
            // Extremely short/infeasible approaches retain their required
            // aspect rather than silently losing traffic-control information.
            // Their lack of a feasible bay is exposed for diagnostics/tests.
            if (!placed) {
                chosen={add_scaled(add_scaled(approach.output.cutback.center,
                    approach.direction,anchors.vehicle_signal_along),approach.normal,lateral),{},
                    approach.direction,approach.normal,scale};
                chosen.assembly_center=add_scaled(chosen.pole,chosen.normal,-scale*1.075);
                ++result.unresolved_signal_sites;
            }
            signal_placements.push_back(chosen);
        }
        for (auto& output:result.approaches)
            for (const auto& placement:signal_placements)
                output.cutback.furniture_reservations.push_back({placement.pole,placement.scale*1.5});
    }

    // Presentation-only roadside hardware. Signal heads follow the junction
    // presentation control but do not alter traffic phases; bollards protect
    // the two curb-ramp landings of each generated pedestrian crossing.
    if (lod == CorridorRenderLod::Near) {
        for (std::size_t approach_index=0;approach_index<approaches.size();++approach_index) {
            const auto& approach=approaches[approach_index];
            const auto layout = approach_marking_layout(approach);
            const auto anchors = approach_presentation_anchors(approach, layout);
            const auto scale = layout.metre_scale ? 1.0 : 0.10;
            if (result.control == RoadJunctionControl::SignalizedPresentation) {
                const auto sidewalk_width = approach.counter_clockwise_sidewalk_width;
                const auto& placement=signal_placements[approach_index];
                const auto pole_point=placement.pole;
                const auto base_height = junction_surface_height(terrain, junction_deck_elevation,
                    pole_point, road_surface_render_offset) +
                    (sidewalk_width > junction_epsilon ?
                        approach.counter_clockwise_walk_height : 0.0);
                const auto pole_height = scale * 4.8;
                const auto pole_width = scale * 0.11;
                append_junction_prop_box(result.mesh, pole_point.x, base_height, pole_point.y,
                    placement.direction, pole_width, pole_width, pole_height, profile_code,
                    RoadRenderTrafficSignal, corridor::CorridorElementType::Separator);
                const transport::RoadGeometryPoint inward{-placement.normal.x, -placement.normal.y};
                const auto arm_length = scale * 2.15;
                const auto arm_center = add_scaled(pole_point, inward, arm_length * 0.5);
                append_junction_prop_box(result.mesh, arm_center.x,
                    base_height + pole_height - scale * 0.17, arm_center.y,
                    inward, arm_length * 0.5, pole_width * 0.62, scale * 0.12,
                    profile_code, RoadRenderTrafficSignal,
                    corridor::CorridorElementType::Separator);
                const auto head = add_scaled(pole_point, inward, arm_length);
                append_junction_prop_box(result.mesh, head.x,
                    base_height + pole_height - scale * 0.50, head.y,
                    placement.normal, scale * 0.55, scale * 0.16, scale * 0.34,
                    profile_code, RoadRenderTrafficSignal,
                    corridor::CorridorElementType::ParkingLane);
                // The static semantic palette retains a readable fallback;
                // lens metadata uses the same clock and phase as traffic.
                const bool vehicle_go = approach.output.priority;
                const auto unlit = corridor::CorridorElementType::Separator;
                const std::array signal_elements{
                    vehicle_go ? unlit : corridor::CorridorElementType::BikeLane,
                    unlit,
                    vehicle_go ? corridor::CorridorElementType::Platform : unlit};
                for (std::size_t lamp = 0U; lamp < signal_elements.size(); ++lamp) {
                    // direction points OUT of this near-side junction mouth.
                    // Face arriving drivers (+direction). Their screen-right
                    // is -normal: green(+.34), amber(0), red(-.34).
                    const auto lamp_offset = scale *
                        (-0.34 + static_cast<double>(lamp) * 0.34);
                    const auto face = add_scaled(add_scaled(head, placement.normal, lamp_offset),
                        placement.direction, scale * 0.18);
                    append_signal_lens(result.mesh,face,base_height+pole_height-scale*.33,
                        placement.direction,scale*.095,
                        profile_code,signal_elements[lamp],node.id,
                        approach.output.priority,static_cast<std::uint32_t>(lamp));
                }
                ++result.mesh.traffic_signal_count;
                if (approach.output.pedestrian_crossing && layout.supports_crosswalk) {
                    // One corner mast carries both the vehicle head and the
                    // pedestrian aspect. The old layout added two more full
                    // poles per approach, turning a four-way junction into a
                    // forest of twelve black posts.
                    const auto pedestrian_head = add_scaled(pole_point,
                        placement.direction, -scale * 0.03);
                    append_junction_prop_box(result.mesh, pedestrian_head.x,
                        base_height + scale * 1.68, pedestrian_head.y,
                        placement.direction, scale * 0.20, scale * 0.11, scale * 0.72,
                        profile_code, RoadRenderTrafficSignal,
                        corridor::CorridorElementType::ParkingLane);
                    const auto pedestrian_red = vehicle_go ?
                        corridor::CorridorElementType::BikeLane : unlit;
                    const auto pedestrian_green = vehicle_go ? unlit :
                        corridor::CorridorElementType::Platform;
                    std::uint32_t pedestrian_lamp_kind = 3U;
                    for (const auto [height, element] :
                        std::array<std::pair<double, corridor::CorridorElementType>, 2U>{
                            std::pair{base_height + scale * 2.01, pedestrian_red},
                            std::pair{base_height + scale * 1.68, pedestrian_green}}) {
                        const auto face = add_scaled(pedestrian_head, inward, scale * 0.116);
                        append_pedestrian_signal_symbol(result.mesh, face, height+scale*.09,
                            inward, scale*.18, profile_code, element, node.id, pedestrian_lamp_kind);
                        ++pedestrian_lamp_kind;
                    }
                    ++result.mesh.pedestrian_signal_count;
                }
            }

            if (!approach.output.pedestrian_crossing || !layout.supports_crosswalk) continue;
            // The combined signal mast above already protects the landing.
            // Additional bollards belong only at unsignalized crossings.
            if (result.control == RoadJunctionControl::SignalizedPresentation) continue;
            const auto along = anchors.bollard_along;
            for (const auto lateral : {
                layout.crossing_minimum - scale * 0.14,
                layout.crossing_maximum + scale * 0.14}) {
                const auto point = add_scaled(add_scaled(approach.output.cutback.center,
                    approach.direction, along), approach.normal, lateral);
                const auto base_height = junction_surface_height(terrain, junction_deck_elevation,
                    point, road_surface_render_offset) +
                    (lateral<0.0?approach.clockwise_walk_height:approach.counter_clockwise_walk_height);
                append_junction_prop_box(result.mesh, point.x, base_height, point.y,
                    approach.direction, scale * 0.09, scale * 0.09, scale * 0.82,
                    profile_code, RoadRenderRoadsideProp,
                    corridor::CorridorElementType::Separator);
                append_junction_prop_box(result.mesh, point.x,
                    base_height + scale * 0.62, point.y,
                    approach.direction, scale * 0.105, scale * 0.105, scale * 0.08,
                    profile_code, RoadRenderRoadsideProp,
                    corridor::CorridorElementType::ParkingLane);
                ++result.mesh.bollard_count;
            }
        }
    }
    clip_road_pedestrian_surfaces(result.mesh, carriageway_exclusions);
    // Overlapping acute mouths can clip a corner into a detached concrete
    // island. Keep raised walking components only when they still meet an
    // actual sidewalk mouth; the junction asphalt already covers the rest.
    if (!traffic_control_only && !approaches.empty()) {
        auto& mesh=result.mesh;
        const auto count=mesh.indices.size()/3U;
        std::vector<std::size_t> parent(count);
        std::iota(parent.begin(),parent.end(),0U);
        const auto root=[&](std::size_t i) {
            while(parent[i]!=i) {parent[i]=parent[parent[i]];i=parent[i];}
            return i;
        };
        std::vector<bool> walking(count,false),supported(count,false);
        std::unordered_map<std::uint64_t,std::size_t> at_point;
        for(std::size_t triangle=0;triangle<count;++triangle) {
            const auto flags=mesh.vertices[mesh.indices[triangle*3U]].road_flags;
            const auto element=(flags>>road_render_element_shift)&255U;
            if(element!=static_cast<std::uint32_t>(corridor::CorridorElementType::Sidewalk) ||
               (flags&(RoadRenderRoadsideProp|RoadRenderTrafficSignal|RoadRenderStreetLight|
                    RoadRenderPedestrianFence)))continue;
            walking[triangle]=true;
            for(std::size_t corner=0;corner<3U;++corner) {
                const auto& vertex=mesh.vertices[mesh.indices[triangle*3U+corner]];
                const transport::RoadGeometryPoint point{vertex.position[0],vertex.position[2]};
                const auto x=static_cast<std::int32_t>(std::llround(point.x*100.));
                const auto z=static_cast<std::int32_t>(std::llround(point.y*100.));
                const auto key=(static_cast<std::uint64_t>(static_cast<std::uint32_t>(x))<<32U)|
                    static_cast<std::uint32_t>(z);
                const auto [found,inserted]=at_point.try_emplace(key,triangle);
                if(!inserted)parent[root(triangle)]=root(found->second);
                for(const auto& approach:approaches) {
                    const auto delta=subtract(point,approach.output.cutback.center);
                    if(std::abs(delta.x*approach.direction.x+delta.y*approach.direction.y)>.035)continue;
                    const auto lateral=delta.x*approach.normal.x+delta.y*approach.normal.y;
                    if((approach.clockwise_sidewalk_width>junction_epsilon &&
                        lateral>=-approach.output.clockwise_extent-.035 &&
                        lateral<=-approach.output.clockwise_extent+approach.clockwise_sidewalk_width+.035) ||
                       (approach.counter_clockwise_sidewalk_width>junction_epsilon &&
                        lateral<=approach.output.counter_clockwise_extent+.035 &&
                        lateral>=approach.output.counter_clockwise_extent-approach.counter_clockwise_sidewalk_width-.035))
                        supported[triangle]=true;
                }
            }
        }
        for(std::size_t i=0;i<count;++i)if(supported[i])supported[root(i)]=true;
        std::size_t write=0;
        for(std::size_t i=0;i<count;++i) {
            if(walking[i] && !supported[root(i)])continue;
            for(std::size_t corner=0;corner<3U;++corner)mesh.indices[write++]=mesh.indices[i*3U+corner];
        }
        mesh.indices.resize(write);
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

bool RoadNodeRenderCache::set_detail_level(CorridorRenderLod lod) noexcept {
    if (detail_level_ == lod) return false;
    detail_level_ = lod;
    for (const auto& [node, geometry] : junctions_) {
        (void)geometry;
        dirty_nodes_.insert(node);
    }
    return true;
}

CorridorRenderLod RoadNodeRenderCache::detail_for_node(const transport::RoadSourceNode& node) const noexcept {
    if (!detail_focus_) return detail_level_;
    const auto [x, z, radius] = *detail_focus_;
    const double dx = node.position.x - x;
    const double dz = node.position.y - z;
    return dx * dx + dz * dz <= radius * radius ? detail_level_ : CorridorRenderLod::Far;
}

bool RoadNodeRenderCache::advance_detail_focus(const transport::RoadNetworkSource& source,
    RoadDetailFocus focus, CorridorRenderLod lod, std::size_t node_budget) {
    if (focus != detail_focus_ || lod != detail_level_) {
        detail_focus_ = focus;
        detail_level_ = lod;
        pending_detail_focus_.clear();
        for (const auto& [id, entry] : junctions_) {
            if (const auto* node = source.find_node(id); node && detail_for_node(*node) != entry.lod)
                pending_detail_focus_.push_back(id);
        }
        if (focus) {
            const auto distance = [&](auto id) {
                const auto& position = source.find_node(id)->position;
                const double dx = position.x - (*focus)[0], dz = position.y - (*focus)[1];
                return dx * dx + dz * dz;
            };
            std::sort(pending_detail_focus_.begin(), pending_detail_focus_.end(), [&](auto a, auto b) {
                const auto da = distance(a), db = distance(b);
                return da != db ? da > db : a > b;
            });
        } else {
            std::sort(pending_detail_focus_.begin(), pending_detail_focus_.end(), std::greater<>{});
        }
    }
    bool changed = false;
    while (!pending_detail_focus_.empty() && node_budget > 0U) {
        const auto id = pending_detail_focus_.back();
        pending_detail_focus_.pop_back();
        const auto entry = junctions_.find(id);
        const auto* node = source.find_node(id);
        if (!node || entry == junctions_.end() || detail_for_node(*node) == entry->second.lod) continue;
        if (dirty_nodes_.insert(id).second) {
            --node_budget;
            changed = true;
        }
    }
    return changed;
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
    if(detail_tuning_revision_!=city_detail_tuning_revision()) {
        detail_tuning_revision_=city_detail_tuning_revision(); mark_all_dirty(source);
    }
    const auto start = std::chrono::steady_clock::now();
    updated_nodes_.clear();
    removed_nodes_.clear();
    affected_segments_.clear();
    if (dirty_nodes_.empty() && pending_segments_.empty()) {
        metrics_.dirty_nodes = 0;
        metrics_.rebuilt_nodes = 0;
        metrics_.cpu_mesh_build_ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - start).count();
        return metrics_;
    }
    // Recover endpoint degree changes from the previous segment map before
    // replacing it. Signal bay eligibility depends only on degree > 1, not
    // on arbitrary edits to a distant approach's geometry or presentation.
    std::unordered_map<transport::RoadSourceNodeId,std::ptrdiff_t> degree_delta;
    for (const auto segment_id : pending_segments_) {
        const auto previous = segment_nodes_.find(segment_id);
        if (previous != segment_nodes_.end()) {
            dirty_nodes_.insert(previous->second[0]);
            dirty_nodes_.insert(previous->second[1]);
            --degree_delta[previous->second[0]];
            --degree_delta[previous->second[1]];
        }
        const auto* segment = source.find_segment(segment_id);
        if (segment != nullptr) {
            ++degree_delta[segment->from_node];
            ++degree_delta[segment->to_node];
            segment_nodes_[segment_id] = {segment->from_node, segment->to_node};
            dirty_nodes_.insert(segment->from_node);
            dirty_nodes_.insert(segment->to_node);
        } else {
            segment_nodes_.erase(segment_id);
            segment_cutbacks_.erase(segment_id);
        }
    }
    pending_segments_.clear();
    // Pedestrian clipping depends on the far node of short connectors. Near
    // signal placement and all LOD cutbacks depend on whether a far endpoint is terminal.
    // Propagate that dependency only when degree > 1 changes, preserving
    // local invalidation for ordinary modifications and degree 3 -> 2 edits.
    // Expand only the original dirty set; never flood the connected network.
    const std::vector<transport::RoadSourceNodeId> changed_nodes(dirty_nodes_.begin(), dirty_nodes_.end());
    for (const auto node_id : changed_nodes) {
        const auto* node = source.find_node(node_id);
        if (node == nullptr) continue;
        const auto current_degree=static_cast<std::ptrdiff_t>(node->connected_segments.size());
        const auto previous_degree=current_degree-degree_delta[node_id];
        const bool terminal_changed=(current_degree>1)!=(previous_degree>1);
        double width = 0.0;
        for (const auto segment_id : node->connected_segments) {
            const auto* segment = source.find_segment(segment_id);
            if (segment != nullptr)
                width = std::max(width, runtime_for(*segment, &corridor_bindings_)->total_width);
        }
        if (const auto old = junctions_.find(node_id); old != junctions_.end())
            for (const auto& approach : old->second.approaches)
                width = std::max(width, approach.clockwise_extent + approach.counter_clockwise_extent);
        for (const auto segment_id : node->connected_segments) {
            const auto* segment = source.find_segment(segment_id);
            if (segment == nullptr) continue;
            const auto other_id = segment->from_node == node_id ? segment->to_node : segment->from_node;
            const auto* other = source.find_node(other_id);
            if (other == nullptr) continue;
            auto neighbour_width = width;
            for (const auto adjacent_id : other->connected_segments) {
                const auto* adjacent = source.find_segment(adjacent_id);
                if (adjacent != nullptr)
                    neighbour_width = std::max(neighbour_width,
                        runtime_for(*adjacent, &corridor_bindings_)->total_width);
            }
            const auto points = transport::segment_centerline(*segment,
                source.find_node(segment->from_node)->position, source.find_node(segment->to_node)->position);
            if (terminal_changed ||
                transport::polyline_length(points)<=neighbour_width*2.0)
                dirty_nodes_.insert(other_id);
        }
    }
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
        if (node != nullptr) geometry = build_road_junction_geometry(
            source, *node, terrain_, &corridor_bindings_, detail_for_node(*node));
        for (const auto& approach : geometry.approaches) {
            affected_segments_.push_back(approach.segment_id);
        }
        if (!geometry.mesh.indices.empty() || geometry.approaches.size() >= 2U) {
            for (const auto& approach : geometry.approaches) {
                auto& cutback = segment_cutbacks_[approach.segment_id];
                if (approach.at_from_node) cutback.from = approach.cutback;
                else cutback.to = approach.cutback;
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
