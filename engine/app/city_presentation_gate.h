#pragma once
#include <chrono>

namespace metroplex::app {
// Optional facade details are deliberately absent: the load barrier is for
// walls, ground and interface readiness, not the entire streaming working set.
class CityPresentationGate {
public:
    using Clock = std::chrono::steady_clock;
    enum class Result { Waiting, Ready, TimedOut };
    static constexpr auto timeout = std::chrono::minutes{10};
    explicit CityPresentationGate(Clock::time_point now = Clock::now()) : started_(now) {}
    void begin(Clock::time_point now) noexcept { started_ = now; ready_frames_ = 0; }
    [[nodiscard]] bool expired(Clock::time_point now) const noexcept { return now - started_ >= timeout; }
    Result observe(Clock::time_point now, bool scene_ready, bool interface_ready) noexcept {
        if (expired(now)) return Result::TimedOut;
        ready_frames_ = scene_ready && interface_ready ? ready_frames_ + 1U : 0U;
        return ready_frames_ >= 3U ? Result::Ready : Result::Waiting;
    }
    [[nodiscard]] unsigned ready_frames() const noexcept { return ready_frames_; }
private:
    Clock::time_point started_;
    unsigned ready_frames_ = 0;
};
}
