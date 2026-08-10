#pragma once

#include <atomic>
#include <cstddef>
#include <memory>

namespace metroplex::memory {

struct AllocationStats {
    std::atomic<std::size_t> live_bytes{0};
    std::atomic<std::size_t> peak_bytes{0};
    std::atomic<std::size_t> allocation_count{0};
};

AllocationStats& allocation_stats() noexcept;

template <typename T, typename... Args>
std::unique_ptr<T> make_owned(Args&&... args) {
    return std::make_unique<T>(std::forward<Args>(args)...);
}

} // namespace metroplex::memory
