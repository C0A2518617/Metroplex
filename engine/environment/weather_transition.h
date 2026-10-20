#pragma once

#include <algorithm>
#include <cmath>

namespace metroplex::environment {

// Local presentation state, not a meteorological model or persisted city state.
// The caller owns the local rainfall target and elapsed-time authority. No
// camera/GPU/shader, pollution-field, save-schema or global clock dependency.
struct WeatherTransitionConfig {
    double rain_response_seconds = 5.0;
    double wetting_response_seconds = 30.0;
    double drying_response_seconds = 180.0;
};

class WeatherTransition {
public:
    explicit WeatherTransition(WeatherTransitionConfig config = {}) noexcept
        : config_{positive_or(config.rain_response_seconds, 5.0),
              positive_or(config.wetting_response_seconds, 30.0),
              positive_or(config.drying_response_seconds, 180.0)} {}

    [[nodiscard]] double rain_amount() const noexcept { return rain_; }
    [[nodiscard]] double surface_wetness() const noexcept { return wetness_; }
    [[nodiscard]] const WeatherTransitionConfig& config() const noexcept { return config_; }

    // Explicit initialization/scene transition. Invalid input leaves BOTH
    // channels untouched. Finite values outside the normalized range saturate.
    [[nodiscard]] bool reset(double rain, double wetness) noexcept {
        if (!std::isfinite(rain) || !std::isfinite(wetness)) return false;
        rain_ = std::clamp(rain, 0.0, 1.0);
        wetness_ = std::clamp(wetness, 0.0, 1.0);
        return true;
    }

    // Exact exponential response to a target held constant for elapsed_seconds.
    // The normalized rainfall target drives two independent response channels:
    // rain presentation reacts quickly; surface moisture wets more slowly and
    // retains a longer drying tail. Moisture is an artistic normalized index,
    // not conserved water depth. It intentionally follows the local target,
    // rather than integrating the already filtered rain signal a second time.
    // Splitting a constant-target interval changes only rounding error.
    // Pause passes elapsed=0. Invalid time/target changes no state. Never apply
    // a hidden frame-time cap: callers own suspension/resume time policy.
    [[nodiscard]] bool advance(double elapsed_seconds, double rainfall_target) noexcept {
        if (!std::isfinite(elapsed_seconds) || elapsed_seconds < 0.0 ||
            !std::isfinite(rainfall_target)) return false;
        if (elapsed_seconds == 0.0) return true;
        const double target = std::clamp(rainfall_target, 0.0, 1.0);
        const double moisture_response = target > wetness_ ?
            config_.wetting_response_seconds : config_.drying_response_seconds;
        rain_ = response(rain_, target, elapsed_seconds, config_.rain_response_seconds);
        wetness_ = response(wetness_, target, elapsed_seconds, moisture_response);
        return true;
    }

private:
    static double positive_or(double value, double fallback) noexcept {
        return std::isfinite(value) && value > 0.0 ? value : fallback;
    }
    static double response(double value, double target, double elapsed, double tau) noexcept {
        // expm1 preserves tiny-time increments. A finite elapsed/tau overflow
        // becomes +infinity, which correctly settles to target without NaN.
        const double blend = -std::expm1(-elapsed / tau);
        return std::clamp(value + (target - value) * blend, 0.0, 1.0);
    }

    WeatherTransitionConfig config_;
    double rain_ = 0.0;
    double wetness_ = 0.0;
};

} // namespace metroplex::environment
