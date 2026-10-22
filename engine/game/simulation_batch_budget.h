#pragma once
#include <algorithm>
#include <cmath>

namespace metroplex::game {
// Bounded wall-clock scheduling allowance only. Tick duration/count/debt and
// authoritative publication/command semantics remain the caller's responsibility.
// A delayed GPU measurement is a hint; unavailable/nonfinite readings stay8ms.
inline double simulation_batch_wall_budget_ms(bool priority_mode,
    unsigned requested_speed, double delayed_gpu_ms) noexcept {
    if (priority_mode) return 20.0;
    if (requested_speed < 10U || !std::isfinite(delayed_gpu_ms) || delayed_gpu_ms <= 33.0)
        return 8.0;
    return 8.0 + std::clamp((delayed_gpu_ms - 33.0) / 16.5, 0.0, 4.0);
}
}
