#pragma once
#include <cstdint>

namespace metroplex::graphics {
// City identity is separate from a detail refresh generation. A normal refresh
// may retain completed tiles; a city switch (including reloading the same save)
// must never retain them or accept an old CPU result at the same tile address.
class BuildingDetailPublication {
public:
    void begin_city(std::uint64_t epoch) noexcept { epoch_ = epoch; body_ready_ = false; }
    void publish_body(std::uint64_t epoch) noexcept {
        if (epoch == epoch_) body_ready_ = true;
    }
    [[nodiscard]] bool accepts(std::uint64_t epoch) const noexcept {
        return body_ready_ && epoch == epoch_;
    }
private:
    std::uint64_t epoch_ = 1;
    bool body_ready_ = false;
};
}
