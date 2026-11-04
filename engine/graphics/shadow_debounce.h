#pragma once

#include <cstdint>

namespace metroplex::graphics {

// Bits match sun_shadow_dependency_changes: cold, configuration and light
// cannot reuse an old depth slice; the remaining dependency changes can.
enum class ShadowDebounceDecision { reuse, defer, redraw, forced_redraw };

class ShadowDebounce {
public:
    ShadowDebounceDecision update(std::uint32_t reasons, bool pending_key_changed,
        std::uint32_t quiet_frames, std::uint32_t maximum_frames) noexcept {
        if (reasons == 0U) {
            reset();
            return ShadowDebounceDecision::reuse;
        }
        if ((reasons & 7U) != 0U || quiet_frames == 0U) {
            reset();
            return ShadowDebounceDecision::redraw;
        }
        if (!pending_) {
            pending_ = true;
            elapsed_ = 0U;
            stable_ = 0U;
        } else {
            ++elapsed_;
            stable_ = pending_key_changed ? 0U : stable_ + 1U;
        }
        if (elapsed_ >= maximum_frames) {
            reset();
            return ShadowDebounceDecision::forced_redraw;
        }
        if (stable_ >= quiet_frames) {
            reset();
            return ShadowDebounceDecision::redraw;
        }
        return ShadowDebounceDecision::defer;
    }

    [[nodiscard]] bool pending() const noexcept { return pending_; }
    void reset() noexcept { pending_ = false; elapsed_ = stable_ = 0U; }

private:
    bool pending_ = false;
    std::uint32_t elapsed_ = 0U;
    std::uint32_t stable_ = 0U;
};

} // namespace metroplex::graphics
