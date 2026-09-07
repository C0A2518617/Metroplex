#pragma once
#include <cstdint>
#include <stdexcept>

namespace metroplex::persistence {
struct LoadMemoryExceeded : std::runtime_error {
    LoadMemoryExceeded() : std::runtime_error("save load memory budget exceeded (2 GiB default); current city was not changed") {}
};
// Per-load cumulative reservation, not a process RSS limit. Do not refund freed
// buffers: this conservatively covers overlap, vector growth and validation
// copies. The current city's existing memory is outside this additional budget.
class LoadMemoryBudget {
public:
    static constexpr std::uint64_t default_limit = 2ULL * 1024 * 1024 * 1024;
    explicit LoadMemoryBudget(std::uint64_t limit = default_limit) : remaining_(limit) {}
    void bytes(std::uint64_t count, std::uint64_t size = 1) {
        if (size != 0 && count > remaining_ / size) throw LoadMemoryExceeded{};
        remaining_ -= count * size;
    }
    template<class T> void records(std::uint64_t count) {
        // Space for decoded records, transient growth, validator copies and
        // per-record lookup nodes. Nested collections are charged separately.
        bytes(count, 4ULL * sizeof(T) + 128ULL);
    }
    [[nodiscard]] std::uint64_t remaining() const { return remaining_; }
private:
    std::uint64_t remaining_;
};
}
