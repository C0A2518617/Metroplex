#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace metroplex::app {
struct SnapshotFieldRange { std::size_t begin{}, end{}; };
struct SnapshotTransportPacket {
    std::string json;
    // Absent means retain the committed domain, including an explicit empty JSON value.
    std::optional<std::string> history, feed;
    bool is_delta = false;
    std::uint64_t bridge_generation{}, city_generation{};
};
// Prepare never changes committed state. Call commit only after post succeeds.
class SnapshotTransportCache {
public:
    [[nodiscard]] SnapshotTransportPacket prepare(std::string_view full,
        SnapshotFieldRange history_range, SnapshotFieldRange feed_range,
        std::string_view history, std::string_view feed,
        std::uint64_t bridge_generation, std::uint64_t city_generation) const;
    void commit(SnapshotTransportPacket&& packet);
    void invalidate() noexcept { valid_ = false; }
private:
    bool valid_ = false;
    std::uint64_t bridge_generation_{}, city_generation_{};
    std::string history_, feed_;
};
}
