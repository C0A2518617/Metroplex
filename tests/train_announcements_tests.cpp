#include "engine/audio/train_announcements.h"

#include <array>
#include <iostream>

using namespace metroplex::audio;

#define CHECK(condition) do { if (!(condition)) { \
    std::cerr << "FAIL " << __LINE__ << ": " << #condition << '\n'; return 1; \
} } while (false)

int main() {
    TrainAnnouncementScheduler scheduler;
    TrainAnnouncementObservation train{};
    train.key = 17U;
    train.next_station_id = 42U;
    train.distance_to_next_station_metres = 399.0;
    const auto step = [&](double seconds) {
        const std::array observations{train};
        scheduler.update(observations, seconds);
    };

    step(0.05);
    CHECK(scheduler.cues().size() == 1U);
    CHECK(scheduler.cues().front().asset == AudioAssetId::RailNotice);
    TrainAnnouncementScheduler fast_forward;
    {
        const std::array observations{train};
        fast_forward.update(observations, 0.05, false);
        fast_forward.update(observations, 1.0, false);
        fast_forward.update(observations, 1.0, false);
        CHECK(fast_forward.cues().empty());
        CHECK(fast_forward.chimes().empty());
        fast_forward.update(observations, 0.05, true);
        CHECK(fast_forward.cues().empty());
    }
    step(0.05);
    CHECK(scheduler.cues().empty());
    step(1.0);
    CHECK(scheduler.cues().empty());
    step(1.0);
    CHECK(scheduler.cues().size() == 1U);
    CHECK(scheduler.cues().front().asset == AudioAssetId::RailVoiceApproach);
    CHECK(scheduler.chimes().empty());
    for (int index = 0; index < 8; ++index) step(1.0);
    CHECK(scheduler.chimes().size() == 1U);
    CHECK(scheduler.cues().empty());
    train.distance_to_next_station_metres = 5.0;
    step(0.5);
    CHECK(scheduler.chimes().size() == 1U);

    train.dwelling = true;
    train.dwelling_station_id = 42U;
    train.dwell_remaining_seconds = 20.0;
    step(0.05);
    CHECK(scheduler.chimes().empty());
    CHECK(scheduler.cues().size() == 1U);
    CHECK(scheduler.cues().front().asset == AudioAssetId::RailVoiceBoarding);
    for (int index = 0; index < 3; ++index) step(1.0);
    CHECK(scheduler.cues().size() == 1U);
    const auto melody = static_cast<unsigned>(scheduler.cues().front().asset);
    CHECK(melody >= static_cast<unsigned>(AudioAssetId::RailMelody01));
    CHECK(melody <= static_cast<unsigned>(AudioAssetId::RailMelody09));

    train.dwell_remaining_seconds = 6.25;
    step(1.0);
    CHECK(scheduler.cues().size() == 1U);
    CHECK(scheduler.cues().front().asset == AudioAssetId::RailVoiceDoorClosing);
    train.dwell_remaining_seconds = 3.0;
    step(1.0);
    CHECK(scheduler.cues().empty());
    train.dwell_remaining_seconds = 2.45;
    step(0.7);
    CHECK(scheduler.cues().size() == 1U);
    CHECK(scheduler.cues().front().asset == AudioAssetId::RailDoorMoving);
    train.dwell_remaining_seconds = 1.25;
    step(1.0);
    CHECK(scheduler.cues().size() == 1U);
    CHECK(scheduler.cues().front().asset == AudioAssetId::RailDoorLock);
    step(0.0);
    CHECK(scheduler.cues().empty());

    train.dwelling = false;
    train.dwelling_station_id = 0U;
    train.next_station_id = 81U;
    train.distance_to_next_station_metres = 600.0;
    step(1.0);
    CHECK(scheduler.cues().empty());
    train.distance_to_next_station_metres = 390.0;
    step(0.05);
    CHECK(scheduler.cues().size() == 1U);
    CHECK(scheduler.cues().front().asset == AudioAssetId::RailNotice);
    std::cout << "train announcement sequence passed\n";
}
