#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

namespace metroplex::terrain {

struct RaySegmentClosest {
    double distance;
    double ray_distance;
    double segment_fraction;
};

// Ray distance is measured in world units even if direction is not normalized.
[[nodiscard]] inline std::optional<RaySegmentClosest> closest_ray_segment(
    const double origin[3], const double direction[3],
    const std::array<double, 3>& a, const std::array<double, 3>& b) noexcept {
    if (!origin || !direction) return std::nullopt;
    double length2 = 0.0;
    for (int i = 0; i < 3; ++i) {
        if (!std::isfinite(origin[i]) || !std::isfinite(direction[i]) ||
            !std::isfinite(a[i]) || !std::isfinite(b[i])) return std::nullopt;
        length2 += direction[i] * direction[i];
    }
    if (!std::isfinite(length2) || length2 <= 1.0e-24) return std::nullopt;
    const double length = std::sqrt(length2);
    std::array<double, 3> d{}, v{}, w{};
    double dv = 0.0, dw = 0.0, vv = 0.0, vw = 0.0;
    for (int i = 0; i < 3; ++i) {
        d[i] = direction[i] / length; v[i] = b[i] - a[i]; w[i] = a[i] - origin[i];
        dv += d[i] * v[i]; dw += d[i] * w[i]; vv += v[i] * v[i]; vw += v[i] * w[i];
    }
    if (std::max(dw, dw + dv) < 0.0) return std::nullopt;
    // Restrict the segment to points in front of the ray origin.
    double first = 0.0, last = 1.0;
    if (dw < 0.0) first = std::clamp(-dw / dv, 0.0, 1.0);
    if (dw + dv < 0.0) last = std::clamp(-dw / dv, 0.0, 1.0);
    const double denom = vv - dv * dv;
    double fraction = first;
    if (vv > 1.0e-24 && denom > 1.0e-12 * vv)
        fraction = std::clamp((dv * dw - vw) / denom, first, last);
    const double ray_distance = std::max(0.0, dw + dv * fraction);
    double distance2 = 0.0;
    for (int i = 0; i < 3; ++i) {
        const double delta = w[i] + v[i] * fraction - d[i] * ray_distance;
        distance2 += delta * delta;
    }
    return RaySegmentClosest{std::sqrt(distance2), ray_distance, fraction};
}

[[nodiscard]] inline bool better_ray_pick(const RaySegmentClosest& candidate,
    const std::optional<RaySegmentClosest>& best, double tolerance) noexcept {
    if (!std::isfinite(tolerance) || tolerance < 0.0 || candidate.distance > tolerance) return false;
    if (!best) return true;
    if (std::abs(candidate.distance - best->distance) < 0.3)
        return candidate.ray_distance < best->ray_distance;
    return candidate.distance < best->distance;
}

} // namespace metroplex::terrain
