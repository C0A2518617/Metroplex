#include "engine/transport/road_geometry.h"

#include <algorithm>
#include <cmath>
#include <span>

namespace metroplex::transport {
namespace {

RoadGeometryPoint midpoint(RoadGeometryPoint a, RoadGeometryPoint b) noexcept {
    return {(a.x + b.x) * 0.5, (a.y + b.y) * 0.5};
}

double distance_squared(RoadGeometryPoint a, RoadGeometryPoint b) noexcept {
    const auto dx = a.x - b.x;
    const auto dy = a.y - b.y;
    return dx * dx + dy * dy;
}

double point_line_distance(RoadGeometryPoint point, RoadGeometryPoint a, RoadGeometryPoint b) noexcept {
    const auto dx = b.x - a.x;
    const auto dy = b.y - a.y;
    const auto length_squared = dx * dx + dy * dy;
    if (length_squared <= 1.0e-24) return std::sqrt(distance_squared(point, a));
    const auto cross = std::abs((point.x - a.x) * dy - (point.y - a.y) * dx);
    return cross / std::sqrt(length_squared);
}

void tessellate_recursive(
    const RoadCubicBezier& curve,
    double tolerance,
    std::uint32_t depth,
    std::uint32_t max_depth,
    std::vector<RoadGeometryPoint>& output) {
    const auto flatness = std::max(
        point_line_distance(curve.p1, curve.p0, curve.p3),
        point_line_distance(curve.p2, curve.p0, curve.p3));
    if (depth >= max_depth || flatness <= tolerance) {
        output.push_back(curve.p3);
        return;
    }
    const auto p01 = midpoint(curve.p0, curve.p1);
    const auto p12 = midpoint(curve.p1, curve.p2);
    const auto p23 = midpoint(curve.p2, curve.p3);
    const auto p012 = midpoint(p01, p12);
    const auto p123 = midpoint(p12, p23);
    const auto center = midpoint(p012, p123);
    tessellate_recursive({curve.p0, p01, p012, center}, tolerance, depth + 1U, max_depth, output);
    tessellate_recursive({center, p123, p23, curve.p3}, tolerance, depth + 1U, max_depth, output);
}

} // namespace

std::vector<RoadGeometryPoint> tessellate_curve(const RoadCubicBezier& curve, const RoadGeometryConfig& config) {
    std::vector<RoadGeometryPoint> points;
    points.reserve(std::size_t{1} << std::min<std::uint32_t>(config.curve_max_depth, 12U));
    points.push_back(curve.p0);
    const auto tolerance = std::isfinite(config.curve_tolerance) && config.curve_tolerance > 0.0 ? config.curve_tolerance : 0.05;
    tessellate_recursive(curve, tolerance, 0, std::min<std::uint32_t>(config.curve_max_depth, 16U), points);
    return points;
}

std::vector<RoadGeometryPoint> segment_centerline(
    const RoadSourceSegment& segment,
    RoadWorldPosition from,
    RoadWorldPosition to,
    const RoadGeometryConfig& config) {
    if (segment.curve.has_value()) return tessellate_curve(*segment.curve, config);
    std::vector<RoadGeometryPoint> points;
    points.reserve(segment.geometry.size() + 2U);
    points.push_back({from.x, from.y});
    points.insert(points.end(), segment.geometry.begin(), segment.geometry.end());
    points.push_back({to.x, to.y});
    return points;
}

double polyline_length(std::span<const RoadGeometryPoint> points) noexcept {
    double length = 0.0;
    for (std::size_t index = 1; index < points.size(); ++index) {
        length += std::hypot(points[index].x - points[index - 1U].x, points[index].y - points[index - 1U].y);
    }
    return length;
}

double road_vertical_profile_blend(double t) noexcept {
    t = std::clamp(t, 0.0, 1.0);
    // Use short C2 vertical curves at the ends and a constant grade through
    // the middle, as a real ramp would. Applying smootherstep to the entire
    // run made its peak grade 1.875 times the average and forced even a 2 m
    // rise to consume an unnecessarily long distance. This profile peaks at
    // only 1.25 times the average while still meeting level decks smoothly.
    constexpr double transition = 0.20;
    constexpr double peak_gradient = 1.0 / (1.0 - transition);
    const auto integrated_smootherstep = [](double u) noexcept {
        const auto u2 = u * u;
        const auto u4 = u2 * u2;
        return u4 * (u2 - 3.0 * u + 2.5);
    };
    if (t < transition) {
        return peak_gradient * transition * integrated_smootherstep(t / transition);
    }
    if (t > 1.0 - transition) {
        return 1.0 - peak_gradient * transition *
            integrated_smootherstep((1.0 - t) / transition);
    }
    return peak_gradient * (t - transition * 0.5);
}

} // namespace metroplex::transport
