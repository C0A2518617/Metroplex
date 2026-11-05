#pragma once
#include <algorithm>
#include <cstddef>
#include <cstring>
#include <limits>
#include <span>
#include <vector>

namespace metroplex::graphics {
struct UploadRange { std::size_t offset = 0, bytes = 0; };

// Pure CPU plan: compare exact bytes in 4 KiB blocks and merge copies separated
// by at most 16 KiB. The caller forces a full copy when its destination changes.
[[nodiscard]] inline std::vector<UploadRange> plan_upload_delta_ranges(
    std::span<const std::byte> previous, std::span<const std::byte> data,
    bool full_upload = false,
    std::size_t maximum_ranges = std::numeric_limits<std::size_t>::max()) {
    if (data.empty()) return {};
    if (full_upload) return {{0U, data.size()}};
    constexpr std::size_t block = 4096U, merge_gap = 16384U;
    std::vector<UploadRange> ranges;
    for (std::size_t offset = 0; offset < data.size(); offset += block) {
        const auto size = std::min(block, data.size() - offset);
        if (offset + size <= previous.size() &&
            std::memcmp(data.data() + offset, previous.data() + offset, size) == 0) continue;
        if (!ranges.empty() && offset - (ranges.back().offset + ranges.back().bytes) <= merge_gap)
            ranges.back().bytes = offset + size - ranges.back().offset;
        else {
            ranges.push_back({offset, size});
            if (ranges.size() > maximum_ranges) return {{0U, data.size()}};
        }
    }
    return ranges;
}

// Exact byte comparisons, not hashes: cached state describes the latest queued
// contents. Callers must preserve earlier queued deltas until submission.
class UploadDeltaTracker {
public:
    UploadRange update(std::span<const std::byte> data, bool replaced = false) {
        std::size_t first = 0, last = data.size();
        if (!replaced) {
            const auto common = std::min(data.size(), previous_.size());
            constexpr std::size_t block = 4096;
            while (common - first >= block &&
                std::memcmp(data.data() + first, previous_.data() + first, block) == 0)
                first += block;
            while (first < common && data[first] == previous_[first]) ++first;
            if (data.size() == previous_.size()) {
                while (last - first >= block &&
                    std::memcmp(data.data() + last - block, previous_.data() + last - block, block) == 0)
                    last -= block;
                while (last > first && data[last - 1] == previous_[last - 1]) --last;
            } else if (first == data.size()) last = first;
        }
        previous_.resize(data.size());
        if (last > first) std::memcpy(previous_.data() + first, data.data() + first, last - first);
        return {first, last - first};
    }
    // Separate distant edits, but merge nearby copies to bound command overhead.
    std::vector<UploadRange> update_ranges(std::span<const std::byte> data, bool replaced = false,
        std::size_t maximum_ranges = std::numeric_limits<std::size_t>::max()) {
        const auto ranges = plan_upload_delta_ranges(previous_, data, replaced, maximum_ranges);
        previous_.resize(data.size());
        for (const auto& range : ranges)
            std::memcpy(previous_.data() + range.offset, data.data() + range.offset, range.bytes);
        return ranges;
    }
    void clear() { std::vector<std::byte>().swap(previous_); }
    [[nodiscard]] std::span<const std::byte> contents() const { return previous_; }
private:
    std::vector<std::byte> previous_;
};
}
