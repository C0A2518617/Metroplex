#pragma once

#include <cstdint>

namespace metroplex::graphics {

// Per frame-slot grace period for dynamic geometry that has become empty.
// A short camera excursion can reuse allocations, but an empty city/overlay
// must not retain its previous peak forever. Nonempty, even paused, geometry
// is never evicted. This policy is not a fence: callers must first wait for
// the slot's readers and retire DEFAULT resources through the normal queue.
class EmptyOverlayRetention {
public:
    static constexpr std::uint64_t grace_frames = 120U;

    [[nodiscard]] bool release_due(bool empty, std::uint64_t frame) noexcept {
        if (!empty) {
            tracking_empty_ = false;
            return false;
        }
        if (!tracking_empty_ || frame < empty_since_) {
            empty_since_ = frame;
            tracking_empty_ = true;
        }
        return frame - empty_since_ >= grace_frames;
    }

private:
    std::uint64_t empty_since_ = 0U;
    bool tracking_empty_ = false;
};

} // namespace metroplex::graphics
