#include "engine/land_use/area.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace metroplex::land_use {
namespace {
constexpr double epsilon = 1.0e-8;
double cross(AreaPoint a, AreaPoint b, AreaPoint c) noexcept {
    return (b.x - a.x) * (c.z - a.z) - (b.z - a.z) * (c.x - a.x);
}
double distance_squared(AreaPoint a, AreaPoint b) noexcept {
    const double x = a.x - b.x, z = a.z - b.z;
    return x * x + z * z;
}
double point_segment_distance_squared(AreaPoint p, AreaPoint a, AreaPoint b) noexcept {
    const double dx = b.x - a.x, dz = b.z - a.z;
    const double length = dx * dx + dz * dz;
    if (length <= epsilon * epsilon) return distance_squared(p, a);
    const double t = std::clamp(((p.x - a.x) * dx + (p.z - a.z) * dz) / length, 0.0, 1.0);
    return distance_squared(p, {a.x + t * dx, a.z + t * dz});
}
bool on_segment(AreaPoint p, AreaPoint a, AreaPoint b) noexcept {
    return point_segment_distance_squared(p, a, b) <= epsilon * epsilon;
}
bool segments_intersect(AreaPoint a, AreaPoint b, AreaPoint c, AreaPoint d) noexcept {
    const double ab_c = cross(a, b, c), ab_d = cross(a, b, d);
    const double cd_a = cross(c, d, a), cd_b = cross(c, d, b);
    if (((ab_c > epsilon && ab_d < -epsilon) || (ab_c < -epsilon && ab_d > epsilon)) &&
        ((cd_a > epsilon && cd_b < -epsilon) || (cd_a < -epsilon && cd_b > epsilon))) return true;
    return (std::abs(ab_c) <= epsilon && on_segment(c, a, b)) ||
        (std::abs(ab_d) <= epsilon && on_segment(d, a, b)) ||
        (std::abs(cd_a) <= epsilon && on_segment(a, c, d)) ||
        (std::abs(cd_b) <= epsilon && on_segment(b, c, d));
}
double signed_twice_area(std::span<const AreaPoint> points) noexcept {
    if (points.size() < 3U) return 0.0;
    // Relative coordinates avoid cancellation in maps with large world offsets.
    double result = 0.0;
    for (std::size_t i = 1; i + 1U < points.size(); ++i)
        result += cross(points[0], points[i], points[i + 1U]);
    return result;
}
} // namespace

AreaBounds area_bounds(std::span<const AreaPoint> points) noexcept {
    if (points.empty()) return {};
    AreaBounds result{points[0].x, points[0].z, points[0].x, points[0].z};
    for (const auto p : points) {
        result.min_x = std::min(result.min_x, p.x); result.max_x = std::max(result.max_x, p.x);
        result.min_z = std::min(result.min_z, p.z); result.max_z = std::max(result.max_z, p.z);
    }
    return result;
}

double area_square_metres(std::span<const AreaPoint> points) noexcept {
    return std::abs(signed_twice_area(points)) * 0.5;
}

bool validate_area(std::span<const AreaPoint> points) noexcept {
    if (points.size() < 3U || points.size() > maximum_area_vertices) return false;
    for (const auto p : points)
        if (!std::isfinite(p.x) || !std::isfinite(p.z) || std::abs(p.x) > 10'000'000.0 ||
            std::abs(p.z) > 10'000'000.0) return false;
    const auto bounds = area_bounds(points);
    if (bounds.max_x - bounds.min_x > 512.0 || bounds.max_z - bounds.min_z > 512.0) return false;
    const double area = area_square_metres(points);
    if (area < 4.0 || area > 65'536.0) return false;
    for (std::size_t i = 0; i < points.size(); ++i) {
        const auto a = points[i], b = points[(i + 1U) % points.size()];
        if (distance_squared(a, b) < 0.25 * 0.25) return false;
        const auto c = points[(i + 2U) % points.size()];
        // A folded-back adjacent edge overlaps even though it shares a vertex.
        if (std::abs(cross(a, b, c)) <= epsilon &&
            (a.x - b.x) * (c.x - b.x) + (a.z - b.z) * (c.z - b.z) > 0.0) return false;
        for (std::size_t j = i + 1U; j < points.size(); ++j) {
            if (j == i + 1U || (i == 0U && j + 1U == points.size())) continue;
            if (segments_intersect(a, b, points[j], points[(j + 1U) % points.size()])) return false;
        }
    }
    return true;
}

std::vector<std::array<std::size_t, 3>> triangulate_area(std::span<const AreaPoint> points) {
    std::vector<std::array<std::size_t, 3>> result;
    if (!validate_area(points)) return result;
    std::vector<std::size_t> remaining;
    remaining.reserve(points.size());
    if (signed_twice_area(points) > 0.0) {
        for (std::size_t i = 0; i < points.size(); ++i) remaining.push_back(i);
    } else {
        for (std::size_t i = points.size(); i > 0U; --i) remaining.push_back(i - 1U);
    }
    // Collinear intermediate points are harmless in the boundary but do not
    // form ears. Remove them without altering the represented polygon.
    for (std::size_t i = 0; remaining.size() > 3U && i < remaining.size();) {
        const auto a = remaining[(i + remaining.size() - 1U) % remaining.size()];
        const auto b = remaining[i];
        const auto c = remaining[(i + 1U) % remaining.size()];
        if (std::abs(cross(points[a], points[b], points[c])) <= epsilon) {
            remaining.erase(remaining.begin() + static_cast<std::ptrdiff_t>(i));
            i = 0U;
        } else ++i;
    }
    while (remaining.size() > 3U) {
        bool clipped = false;
        for (std::size_t i = 0; i < remaining.size(); ++i) {
            const auto a = remaining[(i + remaining.size() - 1U) % remaining.size()];
            const auto b = remaining[i];
            const auto c = remaining[(i + 1U) % remaining.size()];
            if (cross(points[a], points[b], points[c]) <= epsilon) continue;
            bool occupied = false;
            for (const auto p : remaining) {
                if (p == a || p == b || p == c) continue;
                if (cross(points[a], points[b], points[p]) >= -epsilon &&
                    cross(points[b], points[c], points[p]) >= -epsilon &&
                    cross(points[c], points[a], points[p]) >= -epsilon) {
                    occupied = true; break;
                }
            }
            if (occupied) continue;
            result.push_back({a, b, c});
            remaining.erase(remaining.begin() + static_cast<std::ptrdiff_t>(i));
            clipped = true;
            break;
        }
        if (!clipped) return {};
    }
    if (remaining.size() == 3U) result.push_back({remaining[0], remaining[1], remaining[2]});
    return result;
}

bool area_contains_point(std::span<const AreaPoint> points, AreaPoint point) noexcept {
    if (points.size() < 3U || !std::isfinite(point.x) || !std::isfinite(point.z)) return false;
    bool inside = false;
    for (std::size_t i = 0, j = points.size() - 1U; i < points.size(); j = i++) {
        const auto a = points[j], b = points[i];
        if (on_segment(point, a, b)) return true;
        if ((a.z > point.z) != (b.z > point.z) &&
            point.x < (b.x - a.x) * (point.z - a.z) / (b.z - a.z) + a.x) inside = !inside;
    }
    return inside;
}

bool area_intersects_segment(std::span<const AreaPoint> points, AreaPoint from, AreaPoint to,
    double clearance) noexcept {
    if (points.size() < 3U || !std::isfinite(clearance) || clearance < 0.0 ||
        !std::isfinite(from.x) || !std::isfinite(from.z) ||
        !std::isfinite(to.x) || !std::isfinite(to.z)) return false;
    if (area_contains_point(points, from) || area_contains_point(points, to)) return true;
    const double limit = clearance * clearance + epsilon * epsilon;
    for (std::size_t i = 0; i < points.size(); ++i) {
        const auto a = points[i], b = points[(i + 1U) % points.size()];
        if (segments_intersect(from, to, a, b) ||
            point_segment_distance_squared(a, from, to) <= limit ||
            point_segment_distance_squared(b, from, to) <= limit ||
            point_segment_distance_squared(from, a, b) <= limit ||
            point_segment_distance_squared(to, a, b) <= limit) return true;
    }
    return false;
}

bool areas_overlap(std::span<const AreaPoint> a, std::span<const AreaPoint> b) noexcept {
    if (a.size() < 3U || b.size() < 3U) return false;
    const auto x = area_bounds(a), y = area_bounds(b);
    if (x.max_x < y.min_x || y.max_x < x.min_x || x.max_z < y.min_z || y.max_z < x.min_z) return false;
    if (area_contains_point(a, b[0]) || area_contains_point(b, a[0])) return true;
    for (std::size_t i = 0; i < b.size(); ++i)
        if (area_intersects_segment(a, b[i], b[(i + 1U) % b.size()])) return true;
    return false;
}

bool area_intersects_oriented_rect(std::span<const AreaPoint> points, AreaPoint center,
    double width, double depth, double rotation) noexcept {
    if (!(std::isfinite(center.x) && std::isfinite(center.z) && std::isfinite(width) &&
        std::isfinite(depth) && std::isfinite(rotation)) || width <= 0.0 || depth <= 0.0) return false;
    const double c = std::cos(rotation), s = std::sin(rotation), w = width * 0.5, d = depth * 0.5;
    const auto p = [&](double x, double z) { return AreaPoint{center.x + x*c - z*s, center.z + x*s + z*c}; };
    const std::array<AreaPoint, 4> rect{p(-w,-d), p(w,-d), p(w,d), p(-w,d)};
    return areas_overlap(points, rect);
}

double area_construction_cost(AreaKind kind, std::span<const AreaPoint> points) noexcept {
    if (!validate_area(points) || (kind != AreaKind::Parking && kind != AreaKind::Waste))
        return std::numeric_limits<double>::infinity();
    // Internal budget units per square metre. Simple paved sites cost less
    // per square metre than a serviced park or station plaza.
    constexpr double parking_cost_per_square_metre = 1.2;
    constexpr double waste_cost_per_square_metre = 0.9;
    const double rate = kind == AreaKind::Parking ? parking_cost_per_square_metre : waste_cost_per_square_metre;
    return std::ceil(area_square_metres(points) * rate);
}
} // namespace metroplex::land_use
