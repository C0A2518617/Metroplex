#pragma once

#include <algorithm>
#include <cmath>

namespace metroplex::environment {

// Presentation-only snow cover. Time is real, not simulation time, so the
// photo controls also work while the city is paused. The stored value is a
// normalized visual cover index, rather than a simulated depth of snow.
class SnowCover {
public:
    [[nodiscard]] double amount() const noexcept { return amount_; }

    [[nodiscard]] bool reset(double amount) noexcept {
        if (!std::isfinite(amount)) return false;
        amount_ = std::clamp(amount, 0.0, 1.0);
        return true;
    }

    // An explicit snow selection can be used in any season. After snowfall,
    // rain clears it fastest; clear, cold weather retains it for longer. An
    // exponential response makes held-weather intervals frame-rate independent.
    [[nodiscard]] bool advance(double seconds, bool snowing, bool raining,
        double winter) noexcept {
        if (!std::isfinite(seconds) || seconds < 0.0 || !std::isfinite(winter))
            return false;
        const double target = snowing ? 1.0 : 0.0;
        const double time_constant = snowing ? 24.0 :
            (raining ? 18.0 : std::lerp(40.0, 100.0, std::clamp(winter, 0.0, 1.0)));
        amount_ = std::clamp(amount_ + (target - amount_) *
            -std::expm1(-seconds / time_constant), 0.0, 1.0);
        return true;
    }

private:
    double amount_ = 0.0;
};

} // namespace metroplex::environment
