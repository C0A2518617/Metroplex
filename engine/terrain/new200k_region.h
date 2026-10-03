#pragma once
#include <algorithm>
#include <cmath>

namespace metroplex::terrain {
// The inherited Kawase centre retains its metre scale and station positions.
inline constexpr double new200k_core_extent = 1280.0;
inline constexpr double new200k_extent = 5120.0;
inline constexpr double new200k_depth = 2560.0;
inline constexpr double new200k_water_level = -1.0;
inline double new200k_river_x(double z) noexcept {
    return 360.0 + 58.0 * std::sin(z / 285.0) + 21.0 * std::sin(z / 113.0);
}
inline double new200k_height(double x, double z) noexcept {
    const double bank = std::abs(x - new200k_river_x(z));
    const double t = std::clamp((bank - 15.0) / 22.0, 0.0, 1.0);
    const double channel = -3.5 * (1.0 - t * t * (3.0 - 2.0 * t));
    // Developed terraces are level; the distant northern wooded ridge gives
    // the town an edge without deforming house foundations or through rails.
    const double ridge = std::max(0.0, (z - 2510.0) / 110.0);
    return channel + std::min(95.0, ridge * ridge * (9.0 + 3.0 * std::sin(x / 155.0)));
}
}
