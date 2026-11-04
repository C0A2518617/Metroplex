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
// Presentation state only: a pause freezes the last displayed fraction. On
// resume, cover the remaining fraction before the first new simulation tick.
struct TrainRenderInterpolation {
    double alpha = 1.0;
    double resume_from = 1.0;
    bool waiting_for_tick = true;
};
inline TrainRenderInterpolation train_render_interpolation(TrainRenderInterpolation state,
    bool running, bool tick_completed, double tick_fraction) noexcept {
    if (!running) {
        state.resume_from = state.alpha;
        state.waiting_for_tick = true;
    } else {
        const double fraction = std::isfinite(tick_fraction) ?
            std::clamp(tick_fraction, 0.0, 1.0) : 0.0;
        if (tick_completed) state.waiting_for_tick = false;
        state.alpha = state.waiting_for_tick ?
            state.resume_from + (1.0 - state.resume_from) * fraction : fraction;
    }
    return state;
}

}
