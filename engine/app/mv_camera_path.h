#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace metroplex::app {

// Values are x, z, height, pitch, yaw, target height and field of view.
struct MvCameraKey {
    double t = 0.0;
    std::array<double, 7> values{};
};

enum class MvInterpolation { Linear, Smoothstep, CatmullRom };

inline double mv_smoothstep(double value) {
    const double u = std::clamp(value, 0.0, 1.0);
    return u * u * (3.0 - 2.0 * u);
}

// The caller validates that keys are nonempty and their times strictly increase.
inline std::array<double, 7> mv_camera_at(const std::vector<MvCameraKey>& keys,
    double time, MvInterpolation interpolation, bool ease_in_out) {
    if (keys.empty()) return {};
    if (keys.size() == 1U || time <= keys.front().t) return keys.front().values;
    if (time >= keys.back().t) return keys.back().values;
    if (ease_in_out) {
        const double start = keys.front().t;
        const double duration = keys.back().t - start;
        time = start + duration * mv_smoothstep((time - start) / duration);
    }
    const auto upper = std::upper_bound(keys.begin(), keys.end(), time,
        [](double t, const MvCameraKey& key) { return t < key.t; });
    const auto right = static_cast<std::size_t>(upper - keys.begin());
    const auto left = right - 1U;
    double u = (time - keys[left].t) / (keys[right].t - keys[left].t);
    if (interpolation == MvInterpolation::Smoothstep) u = mv_smoothstep(u);
    std::array<double, 7> result{};
    for (std::size_t i = 0; i < result.size(); ++i) {
        const double a = keys[left].values[i];
        const double b = keys[right].values[i];
        if (interpolation == MvInterpolation::CatmullRom) {
            const double p0 = keys[left == 0U ? left : left - 1U].values[i];
            const double p3 = keys[std::min(right + 1U, keys.size() - 1U)].values[i];
            result[i] = 0.5 * ((2.0 * a) + (-p0 + b) * u +
                (2.0 * p0 - 5.0 * a + 4.0 * b - p3) * u * u +
                (-p0 + 3.0 * a - 3.0 * b + p3) * u * u * u);
        } else {
            result[i] = a + (b - a) * u;
        }
    }
    return result;
}

inline double mv_frame_time(std::uint64_t frame, double fps) {
    return static_cast<double>(frame) / fps;
}

} // namespace metroplex::app
