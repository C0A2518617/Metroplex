#include "engine/graphics/upload_delta.h"
#include <cstdint>
#include <iostream>

// CPU-only stand-in for ordered CopyBufferRegion reservations. Retain source
// bytes at queue time, since later source edits must not affect earlier copies.
static bool overview_delta_equivalence(bool conservative_pending) {
    using namespace metroplex::graphics;
    UploadDeltaTracker tracker;
    std::vector<std::byte> desired(400003U, std::byte{3}), device;
    struct Copy { UploadRange range; std::vector<std::byte> bytes; };
    std::vector<Copy> pending;
    const auto equal_bytes = [](auto a, auto b) {
        return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size()) == 0);
    };
    const auto queue = [&](bool replaced = false) {
        const bool full = replaced || tracker.contents().size() != desired.size() ||
            (conservative_pending && !pending.empty());
        const auto plan = plan_upload_delta_ranges(tracker.contents(), desired, full, 32U);
        const auto tracked = tracker.update_ranges(desired, full, 32U);
        if (!equal_bytes(tracker.contents(), desired) || plan.size() != tracked.size()) return false;
        if (replaced) device.clear();
        if (full) pending.clear();
        if (full && !desired.empty() && (plan.size() != 1U || plan[0].offset != 0U ||
            plan[0].bytes != desired.size())) return false;
        std::size_t end = 0U;
        for (std::size_t i = 0U; i < plan.size(); ++i) {
            const auto r = plan[i];
            if (!r.bytes || r.offset < end || r.offset > desired.size() ||
                r.bytes > desired.size() - r.offset || r.offset != tracked[i].offset ||
                r.bytes != tracked[i].bytes) return false;
            end = r.offset + r.bytes;
            pending.push_back({r, {desired.begin() + r.offset, desired.begin() + end}});
        }
        return true;
    };
    const auto flush = [&] {
        for (const auto& copy : pending) {
            device.resize(std::max(device.size(), copy.range.offset + copy.range.bytes));
            std::memcpy(device.data() + copy.range.offset, copy.bytes.data(), copy.bytes.size());
        }
        pending.clear();
        // GPU capacity can exceed the logical array length after a shrink.
        return device.size() >= desired.size() && equal_bytes(
            std::span<const std::byte>(device).first(desired.size()), desired);
    };
    if (!queue(true) || !flush()) return false;
    if (!plan_upload_delta_ranges(desired, desired).empty()) return false;
    desired[4095] ^= std::byte{1}; desired[4096] ^= std::byte{1};
    desired.back() ^= std::byte{1};
    if (!queue()) return false;
    desired[4095] ^= std::byte{1}; // Revert before submission: compare with the latest reservation.
    desired[200000] ^= std::byte{7};
    if (!queue() || !queue() || !flush()) return false;
    std::fill(desired.begin(), desired.end(), std::byte{99});
    if (!queue() || !flush()) return false;
    // Grow/shrink, empty/reappear, forced reallocation with unsubmitted copies.
    for (const auto size : {400000U, 4096U, 0U, 4097U, 600001U}) {
        desired.resize(size, std::byte{17});
        if (!queue() || !queue(true) || !flush()) return false;
    }
    // Bound resource/command overhead by falling back to one complete copy.
    auto fragmented = desired;
    for (std::size_t i = 0; i < fragmented.size(); i += 24576U) fragmented[i] ^= std::byte{1};
    const auto capped = plan_upload_delta_ranges(desired, fragmented, false, 8U);
    if (capped.size() != 1U || capped[0].offset != 0U || capped[0].bytes != desired.size()) return false;
    desired = std::move(fragmented);
    if (!queue() || !flush()) return false;
    std::uint32_t random = 42U;
    for (unsigned step = 0; step < 400U; ++step) {
        random = random * 1664525U + 1013904223U;
        if (step % 13U == 0U) desired.resize(random % 700001U, std::byte{11});
        if (!desired.empty()) desired[random % desired.size()] ^= std::byte{127};
        if (!queue(step % 71U == 0U)) return false;
        if (step % 7U == 0U && !flush()) return false;
    }
    return flush();
}

int main() {
    using namespace metroplex::graphics;
    UploadDeltaTracker tracker;
    std::vector<std::byte> desired(9000, std::byte{3}), device;
    struct Pending { UploadRange range; std::vector<std::byte> bytes; };
    std::vector<Pending> pending;
    const auto queue = [&](bool replaced = false) {
        if (replaced) { device.clear(); pending.clear(); }
        const auto range = tracker.update(desired, replaced);
        if (range.offset + range.bytes > desired.size()) return false;
        pending.push_back({range, {desired.begin() + range.offset,
            desired.begin() + range.offset + range.bytes}});
        return true;
    };
    const auto flush = [&] {
        for (const auto& copy : pending) {
            device.resize(std::max(device.size(), copy.range.offset + copy.range.bytes));
            std::copy(copy.bytes.begin(), copy.bytes.end(), device.begin() + copy.range.offset);
        }
        pending.clear();
        return device.size() >= desired.size() &&
            std::equal(desired.begin(), desired.end(), device.begin());
    };
    if (!queue(true) || !flush()) return 1;
    if (tracker.update(desired).bytes != 0) return 2;
    desired[4500] = std::byte{7};
    auto delta = tracker.update(desired);
    if (delta.offset != 4500 || delta.bytes != 1) return 3;
    // Reset the oracle after the direct range check.
    if (!queue(true) || !flush()) return 4;
    std::uint32_t random = 17;
    for (unsigned step = 0; step < 1000; ++step) {
        random = random * 1664525U + 1013904223U;
        if (step % 9 == 0) desired.resize(random % 16000, std::byte{11});
        if (!desired.empty()) desired[random % desired.size()] = static_cast<std::byte>(step % 256);
        if (!queue(step % 101 == 0)) return 5;
        // Multiple overlapping changes before submission must all survive.
        if (step % 7 == 0 && !flush()) return 6;
    }
    if (!flush()) return 7;
    desired.clear(); tracker.clear();
    if (!queue(true) || !flush()) return 8;
    desired.resize(100, std::byte{4});
    if (!queue() || !flush()) return 9;
    tracker.clear(); device.clear(); pending.clear();
    desired.assign(150000, std::byte{1});
    for (unsigned step=0; step<300; ++step) {
        if (step % 11 == 0) desired.resize(100000 + step*13, std::byte{5});
        desired[(step*997) % desired.size()] = static_cast<std::byte>(step % 256);
        desired[(step*317) % desired.size()] = static_cast<std::byte>(step % 256);
        for (auto range : tracker.update_ranges(desired, step % 97 == 0))
            pending.push_back({range, {desired.begin()+range.offset, desired.begin()+range.offset+range.bytes}});
        if (step % 7 == 0 && !flush()) return 10;
    }
    if (!flush()) return 11;
    desired[0] ^= std::byte{1}; desired.back() ^= std::byte{1};
    const auto separate = tracker.update_ranges(desired);
    if (separate.size() != 2) return 12;
    if (!overview_delta_equivalence(false) || !overview_delta_equivalence(true)) return 13;
    std::cout << "upload delta tests passed\n";
}
