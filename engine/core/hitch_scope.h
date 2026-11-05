#pragma once

#include "engine/core/log.h"
#include <chrono>
#include <atomic>
#include <cstddef>
#include <string_view>

namespace metroplex::core {

// Shared across translation units, including worker scopes. Startup writes once.
inline std::atomic<double> hitch_threshold_ms{25.0};

class HitchScope {
public:
    HitchScope(std::string_view name, std::string_view detail, std::size_t count)
        : name_(name), detail_(detail), count_(count), started_(Clock::now()) {}
    HitchScope(const HitchScope&) = delete;
    HitchScope& operator=(const HitchScope&) = delete;
    ~HitchScope() {
        const auto ms = std::chrono::duration<double, std::milli>(Clock::now() - started_).count();
        if (ms >= hitch_threshold_ms.load(std::memory_order_relaxed))
            log_format(LogLevel::Info, "Hitch: {} {:.1f} ms ({}={})", name_, ms, detail_, count_);
    }
private:
    using Clock = std::chrono::steady_clock;
    std::string_view name_;
    std::string_view detail_;
    std::size_t count_;
    Clock::time_point started_;
};

} // namespace metroplex::core
