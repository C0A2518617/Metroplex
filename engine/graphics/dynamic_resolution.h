#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace metroplex::graphics {

// Sole owner of adaptive scene resolution. CPU/fence/VSync waits are not GPU
// work. Shadow maps and full-resolution UI are fixed costs, not pixel savings.
class DynamicResolutionController {
public:
    static constexpr float step = .05F;
    static constexpr std::uint32_t over_frames = 30U;
    static constexpr std::uint32_t under_frames = 90U;
    static constexpr std::uint32_t settle_frames = 30U;
    static constexpr float minimum_scale = .65F;

    [[nodiscard]] static float automatic_target_ms(unsigned fps) noexcept {
        return 1000.F / std::clamp(fps, 30U, 240U) * .92F;
    }

    // Returns true when scale() changed.
    bool observe(float gpu_ms, float target_ms, float minimum, float maximum,
        float fixed_gpu_ms = 0.F, float interval_ms = 1000.F / 60.F) noexcept {
        maximum = std::clamp(maximum, minimum_scale, 1.F);
        minimum = std::clamp(minimum, minimum_scale, maximum);
        const float previous = scale_;
        if (!(target_ms > 0.F) || !std::isfinite(target_ms)) {
            reset();
            scale_ = maximum;
            return std::abs(scale_ - previous) >= 1.e-4F;
        }
        scale_ = std::clamp(scale_, minimum, maximum);
        if (target_ms != target_ms_ || minimum != minimum_ || maximum != maximum_) {
            target_ms_ = target_ms; minimum_ = minimum; maximum_ = maximum;
            restart();
        }
        if (std::abs(scale_ - previous) >= 1.e-4F) return true;
        // Idle gaps determine elapsed time only; they never enter the cost.
        const float elapsed = std::isfinite(interval_ms) ? std::clamp(interval_ms, 1.F, 100.F) : 1000.F / 60.F;
        // Frames rendered before a resize still report the old cost.
        if (settle_ms_ > .1F) { settle_ms_ -= elapsed; return false; }
        // A single huge sample (a stall, a device reset) is not a load measurement, but a scene that really costs
        // several hundred milliseconds per frame is exactly when the resolution must drop. Only samples far beyond
        // anything a heavily loaded frame can take are ignored.
        if (!(gpu_ms > 0.F) || !std::isfinite(gpu_ms) || gpu_ms > 2000.F) {
            over_ms_ = under_ms_ = 0.F;
            return false;
        }
        costs_[sample_index_] = gpu_ms;
        fixed_costs_[sample_index_] = std::isfinite(fixed_gpu_ms) ? std::clamp(fixed_gpu_ms, 0.F, gpu_ms) : 0.F;
        sample_index_ = (sample_index_ + 1U) % costs_.size();
        samples_ = std::min(samples_ + 1U, costs_.size());
        if (samples_ < costs_.size()) return false;
        auto sorted = costs_, fixed_sorted = fixed_costs_;
        std::sort(sorted.begin(), sorted.end());
        std::sort(fixed_sorted.begin(), fixed_sorted.end());
        const float median = sorted[sorted.size() / 2U];
        const float fixed_median = fixed_sorted[fixed_sorted.size() / 2U];
        const float weight = 1.F - std::exp2(-elapsed / 250.F);
        ema_ms_ = measured_ ? std::lerp(ema_ms_, median, weight) : median;
        fixed_ms_ = measured_ ? std::lerp(fixed_ms_, fixed_median, weight) : fixed_median;
        measured_ = true;
        const float variable = std::max(.1F, ema_ms_ - fixed_ms_);
        if (ema_ms_ > target_ms * 1.06F && median > target_ms * 1.02F) {
            under_ms_ = 0.F;
            over_ms_ += elapsed;
            // Scene pixels cannot repair a budget consumed by shadows/UI.
            if (over_ms_ + .1F >= over_frames * (1000.F / 60.F) &&
                scale_ > minimum + 1.e-4F && fixed_ms_ < target_ms * .95F) {
                const float estimate = scale_ * std::sqrt(std::max(.1F, target_ms * .97F - fixed_ms_) / variable);
                const float stepped = std::floor(estimate / step + 1.0e-4F) * step;
                const float maximum_drop = ema_ms_ > target_ms * 1.5F ? .10F : step;
                scale_ = std::clamp(stepped, std::max(minimum, scale_ - maximum_drop),
                    std::max(minimum, scale_ - step));
            }
        } else {
            over_ms_ = 0.F;
            const float next = std::min(maximum, scale_ + step);
            const float predicted = fixed_ms_ + variable * (next * next) / (scale_ * scale_);
            if (scale_ < maximum && predicted < target_ms * .94F && median < target_ms) {
                under_ms_ += elapsed;
                if (under_ms_ + .1F >= under_frames * (1000.F / 60.F)) scale_ = next;
            } else under_ms_ = 0.F;
        }
        // Sub-step float differences never justify replacing targets.
        if (std::abs(scale_ - previous) < 1.0e-4F) { scale_ = previous; return false; }
        restart();
        return true;
    }

    void reset() noexcept {
        scale_ = 1.F;
        target_ms_ = minimum_ = maximum_ = 0.F;
        restart();
    }

    [[nodiscard]] float scale() const noexcept { return scale_; }
    [[nodiscard]] float ema_ms() const noexcept { return ema_ms_; }

private:
    void restart() noexcept {
        ema_ms_ = fixed_ms_ = 0.F;
        measured_ = false;
        sample_index_ = samples_ = 0U;
        over_ms_ = under_ms_ = 0.F;
        settle_ms_ = settle_frames * (1000.F / 60.F);
    }

    float scale_ = 1.F;
    float ema_ms_ = 0.F;
    float fixed_ms_ = 0.F;
    float target_ms_ = 0.F, minimum_ = 0.F, maximum_ = 0.F;
    float over_ms_ = 0.F, under_ms_ = 0.F, settle_ms_ = 0.F;
    bool measured_ = false;
    std::array<float, 5U> costs_{}, fixed_costs_{};
    std::size_t sample_index_ = 0U, samples_ = 0U;
};

}  // namespace metroplex::graphics
