#include "engine/graphics/upload_delta.h"
#include <cstdint>
#include <iostream>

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
    std::cout << "upload delta tests passed\n";
}
