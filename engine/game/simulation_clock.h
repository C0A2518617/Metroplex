#pragma once
#include <algorithm>
#include <cmath>
namespace metroplex::game {
// Camera smoothing may clamp elapsed time, but the simulation must retain real
// elapsed time up to its bounded catch-up capacity. Pause clears queued work.
inline double simulation_time_budget(double pending, double wall_seconds, unsigned speed,
    double tick_seconds, unsigned maximum_steps) noexcept {
    if (speed == 0 || !std::isfinite(wall_seconds) || wall_seconds < 0) return 0;
    return std::min(pending + wall_seconds * speed, tick_seconds * maximum_steps);
}
}
