#pragma once
#include "engine/game/achievement_catalog.h"
#include <cstdint>

namespace metroplex::platform::steam {
// SDK-independent outbox. The city save owns durable intent; this object owns
// only this process's acknowledgements. Tests use a fake backend, never Steam.
class AchievementSync {
public:
    void submit(std::uint64_t earned) { wanted_ |= earned & game::achievement_mask; }
    [[nodiscard]] std::uint64_t confirmed() const { return confirmed_; }
    [[nodiscard]] std::uint64_t pending() const { return wanted_ & ~confirmed_; }
    [[nodiscard]] bool awaiting_ack() const { return inflight_ != 0; }

    // Backend: ensure(name) returns false for unknown/unavailable definitions;
    // store() requests persistence. Neither success is an acknowledgement.
    template<class Backend> void pump(double now, Backend& backend) {
        if (inflight_ || now < retry_at_ || !pending()) return;
        retry_at_ = now + 30.0;
        std::uint64_t batch = 0;
        for (std::size_t i=0; i<game::achievement_catalog.size(); ++i) {
            const auto bit = 1ULL << i;
            if ((pending() & bit) && backend.ensure(game::achievement_catalog[i].api_name)) batch |= bit;
        }
        if (batch && backend.store()) inflight_ = batch;
    }
    void acknowledge(bool success) {
        if (success) confirmed_ |= inflight_;
        inflight_ = 0;
    }
private:
    std::uint64_t wanted_=0, confirmed_=0, inflight_=0;
    double retry_at_=0;
    // Steam's callback has no request ID. Never time out and launch another
    // batch: a late callback could incorrectly acknowledge newer unlocks.
    // If no callback arrives, the saved intent is replayed next launch.
};
}
