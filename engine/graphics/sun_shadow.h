#pragma once

#include "engine/graphics/road_render.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace metroplex::graphics {

inline constexpr std::size_t sun_shadow_cascade_count = 3;

// Nested light-space cascades, selected by receiver coverage rather than a
// camera-height switch. The small map keeps curb/pole contact, the other two
// retain district silhouettes. No simulation/residency radius is changed.
inline std::array<RoadCamera, sun_shadow_cascade_count> sun_shadow_cameras(
    const RoadCamera& view, const std::array<float, 3>& sun,
    unsigned resolution = 2048, double spread = 3.0) noexcept {
    std::array<RoadCamera, sun_shadow_cascade_count> result{};
    const double height = std::isfinite(view.world_height) ?
        std::max(1.0, view.world_height) : 80.0;
    const double requested = std::clamp(height * .95, 96.0, 2048.0);
    const double span = 96.0 * std::pow(1.125,
        std::ceil(std::log(requested / 96.0) / std::log(1.125)));
    spread = std::clamp(spread, 2.0, 4.0);
    const double factors[3]{1.0, spread, spread * spread};
    for (std::size_t index = 0; index < result.size(); ++index) {
        auto& camera = result[index];
        camera.center_x = std::isfinite(view.center_x) ? view.center_x : 0;
        camera.center_y = std::isfinite(view.center_y) ? view.center_y : 0;
        camera.target_height = std::isfinite(view.target_height) ? view.target_height : 0;
        camera.world_height = span * factors[index];
        camera.distance = camera.world_height * 1.5;
        camera.projection = CameraProjection::Orthographic;
        camera.allow_horizon = true;
        camera.pitch = std::acos(std::clamp(static_cast<double>(sun[1]), .035, .999));
        camera.yaw = std::atan2(-static_cast<double>(sun[0]), -static_cast<double>(sun[2]));
        // Snap in LIGHT space, not world XZ. A world-space grid is not aligned
        // to shadow texels except at one sun angle and crawls during a pan.
        const auto rows = camera.clip_rows(1.0);
        const double rx = rows[0], rz = rows[2], ux = rows[4], uz = rows[6];
        const double determinant = rx * uz - rz * ux;
        const double step = 2.0 / std::max(1U, resolution);
        const double x = rx * camera.center_x + rz * camera.center_y;
        const double y = ux * camera.center_x + uz * camera.center_y - rows[7];
        const double snapped_x = std::round(x / step) * step;
        const double snapped_y = std::round(y / step) * step + rows[7];
        if (std::abs(determinant) > 1.e-12) {
            // Reconstruct from the integer texel cell directly. Applying a
            // cancelling delta to the unsnapped centre retained its low bits,
            // so two positions in the same cell produced unequal cache keys.
            camera.center_x = (snapped_x * uz - rz * snapped_y) / determinant;
            camera.center_y = (rx * snapped_y - snapped_x * ux) / determinant;
        }
    }
    return result;
}

} // namespace metroplex::graphics
