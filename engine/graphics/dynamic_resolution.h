#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace metroplex::graphics {

// Resolution-only GPU-time feedback. Material, post and shadow quality tiers
// stay with VisualGpuBudgetController; this only moves the 3D render scale.
// Every change replaces the scene targets, so overload jumps straight to the
// pixel-proportional estimate and recovery climbs one step after a long calm.
class DynamicResolutionController {
public:
    static constexpr float step = .05F;
    static constexpr std::uint32_t over_frames = 20U;
    static constexpr std::uint32_t under_frames = 150U;
    static constexpr std::uint32_t settle_frames = 45U;

    // Returns true when scale() changed.
    bool observe(float gpu_ms, float target_ms, float minimum, float maximum) noexcept {
        maximum = std::clamp(maximum, .5F, 1.F);
        minimum = std::clamp(minimum, .5F, maximum);
        const float previous = scale_;
        if (!(target_ms > 0.F) || !std::isfinite(target_ms)) {
            reset();
            scale_ = maximum;
            return scale_ != previous;
        }
        scale_ = std::clamp(scale_, minimum, maximum);
        if (std::abs(scale_ - previous) >= 1.0e-4F) { restart(); return true; }
        scale_ = previous;
        // Frames rendered before a resize still report the old cost.
        if (settle_ > 0U) { --settle_; return false; }
        if (!(gpu_ms > 0.F) || !std::isfinite(gpu_ms) || gpu_ms > 250.F) return false;
        ema_ms_ = measured_ ? ema_ms_ * .9F + gpu_ms * .1F : gpu_ms;
        measured_ = true;
        if (ema_ms_ > target_ms * 1.03F) {
            under_ = 0U;
            if (++over_ >= over_frames && scale_ > minimum + 1.0e-4F) {
                const float estimate = scale_ * std::sqrt(target_ms * .95F / ema_ms_);
                const float stepped = std::floor(estimate / step + 1.0e-4F) * step;
                scale_ = std::clamp(std::min(stepped, scale_ - step), minimum, maximum);
            }
        } else if (ema_ms_ < target_ms * .8F && scale_ < maximum) {
            over_ = 0U;
            const float next = std::min(maximum, scale_ + step);
            const float predicted = ema_ms_ * (next * next) / (scale_ * scale_);
            if (!(predicted < target_ms * .92F)) under_ = 0U;
            else if (++under_ >= under_frames) scale_ = next;
        } else {
            over_ = under_ = 0U;
        }
        // Sub-step float differences never justify replacing targets.
        if (std::abs(scale_ - previous) < 1.0e-4F) { scale_ = previous; return false; }
        restart();
        return true;
    }

    void reset() noexcept {
        scale_ = 1.F;
        restart();
    }

    [[nodiscard]] float scale() const noexcept { return scale_; }
    [[nodiscard]] float ema_ms() const noexcept { return ema_ms_; }

private:
    void restart() noexcept {
        ema_ms_ = 0.F;
        measured_ = false;
        over_ = under_ = 0U;
        settle_ = settle_frames;
    }

    float scale_ = 1.F;
    float ema_ms_ = 0.F;
    bool measured_ = false;
    std::uint32_t over_ = 0U;
    std::uint32_t under_ = 0U;
    std::uint32_t settle_ = 0U;
};

}  // namespace metroplex::graphics
