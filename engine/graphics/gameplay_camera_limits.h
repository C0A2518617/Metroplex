#pragma once
#include <algorithm>
#include <cmath>
#include <numbers>

namespace metroplex::graphics {
// Gameplay camera limits, in metres and radians. Pitch is measured from vertical.
inline constexpr double gameplay_camera_minimum_world_height = 40.0;
inline constexpr double gameplay_camera_minimum_eye_height = 15.0;
struct GameplayCameraLimits { double world_height; double pitch; double eye_height; };
inline GameplayCameraLimits limit_gameplay_camera(double world_height, double pitch, double eye_height, bool enabled) noexcept {
    if (!enabled) return {world_height, pitch, eye_height};
    world_height = std::max(world_height, gameplay_camera_minimum_world_height);
    const double t = std::clamp((world_height - gameplay_camera_minimum_world_height) /
        (120.0 - gameplay_camera_minimum_world_height), 0.0, 1.0);
    const double smooth = t * t * (3.0 - 2.0 * t);
    const double minimum_angle = (20.0 - 10.0 * smooth) * std::numbers::pi_v<double> / 180.0;
    return {world_height, std::min(pitch, std::numbers::pi_v<double> / 2.0 - minimum_angle),
        std::max(eye_height, gameplay_camera_minimum_eye_height)};
}
inline double gameplay_zoom_scale(double world_height) noexcept {
    const double t = std::clamp((world_height - gameplay_camera_minimum_world_height) /
        (gameplay_camera_minimum_world_height * 0.5), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}
}
