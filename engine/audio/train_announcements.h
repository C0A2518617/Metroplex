#pragma once

#include "engine/audio/audio_system.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace metroplex::audio {

struct TrainAnnouncementObservation {
    std::uint64_t key = 0U;
    AudioWorldPosition position{};
    std::uint64_t next_station_id = 0U;
    double distance_to_next_station_metres = 0.0;
    std::uint64_t dwelling_station_id = 0U;
    double dwell_remaining_seconds = 0.0;
    bool dwelling = false;
};

struct TrainAnnouncementCue {
    AudioAssetId asset = AudioAssetId::None;
    AudioWorldPosition position{};
    std::uint64_t key = 0U;
};

struct TrainApproachChime {
    std::uint64_t key = 0U;
    AudioWorldPosition position{};
};

// Presentation state only: the saved vehicle state, not audio playback, is the
// authority for approach, dwell and departure. A station is announced once per
// approach, even if rendering publishes many frames between fixed ticks.
class TrainAnnouncementScheduler {
public:
    void clear() noexcept { states_.clear(); cues_.clear(); chimes_.clear(); }

    void update(std::span<const TrainAnnouncementObservation> observations,
        double simulation_seconds, bool audible = true) {
        cues_.clear();
        chimes_.clear();
        if (!std::isfinite(simulation_seconds) || simulation_seconds < 0.0)
            simulation_seconds = 0.0;
        simulation_seconds = std::min(simulation_seconds, 1.0);
        std::unordered_set<std::uint64_t> present;
        present.reserve(observations.size());
        for (const auto& observation : observations) {
            if (observation.key == 0U || !std::isfinite(observation.position.x) ||
                !std::isfinite(observation.position.y) ||
                !std::isfinite(observation.position.z)) continue;
            present.insert(observation.key);
            auto& state = states_[observation.key];
            const auto cue = [&](AudioAssetId asset) {
                if (audible)
                    cues_.push_back({asset, observation.position, observation.key});
            };
            if (observation.dwelling && observation.dwelling_station_id != 0U) {
                if (state.dwell_station != observation.dwelling_station_id) {
                    state.dwell_station = observation.dwelling_station_id;
                    state.approach_station = 0U;
                    state.approach_elapsed = 0.0;
                    state.approach_voice_played = false;
                    state.chime_started = false;
                    state.boarding_elapsed = 0.0;
                    state.melody_played = false;
                    state.closing_played = false;
                    state.door_moving_played = false;
                    state.door_lock_played = false;
                    cue(AudioAssetId::RailVoiceBoarding);
                } else {
                    state.boarding_elapsed += simulation_seconds;
                }
                if (!state.melody_played && state.boarding_elapsed >= 2.5) {
                    const auto index = static_cast<std::uint32_t>(
                        (observation.dwelling_station_id ^ observation.key) % 9U);
                    cue(static_cast<AudioAssetId>(
                        static_cast<std::uint32_t>(AudioAssetId::RailMelody01) + index));
                    state.melody_played = true;
                }
                if (!state.closing_played && observation.dwell_remaining_seconds <= 5.0) {
                    cue(AudioAssetId::RailVoiceDoorClosing);
                    state.closing_played = true;
                }
                // The spoken warning lasts 2.68 s. With a 20 s dwell,
                // starting door movement at 2.3 s remaining keeps it after
                // that warning; the 1.77 s movement then precedes the lock.
                if (!state.door_moving_played && observation.dwell_remaining_seconds <= 2.3) {
                    cue(AudioAssetId::RailDoorMoving);
                    state.door_moving_played = true;
                }
                if (!state.door_lock_played && observation.dwell_remaining_seconds <= 0.5) {
                    cue(AudioAssetId::RailDoorLock);
                    state.door_lock_played = true;
                }
                continue;
            }
            state.dwell_station = 0U;
            if (observation.next_station_id != 0U &&
                observation.next_station_id == state.approach_station &&
                observation.distance_to_next_station_metres < 10.0 &&
                observation.distance_to_next_station_metres >= 0.0 &&
                state.chime_started) {
                if (audible) chimes_.push_back({observation.key, observation.position});
                continue;
            }
            if (observation.next_station_id == 0U ||
                !std::isfinite(observation.distance_to_next_station_metres) ||
                observation.distance_to_next_station_metres < 10.0 ||
                observation.distance_to_next_station_metres > 400.0) {
                if (state.approach_station != observation.next_station_id)
                    state.approach_station = 0U;
                continue;
            }
            if (state.approach_station != observation.next_station_id) {
                state.approach_station = observation.next_station_id;
                state.approach_elapsed = 0.0;
                state.approach_voice_played = false;
                state.chime_started = false;
                cue(AudioAssetId::RailNotice);
            } else {
                state.approach_elapsed += simulation_seconds;
            }
            if (!state.approach_voice_played && state.approach_elapsed >= 1.6) {
                cue(AudioAssetId::RailVoiceApproach);
                state.approach_voice_played = true;
            }
            // The 8.1 s VOICEVOX warning starts at 1.6 s; let it finish
            // before the looped approach melody begins.
            if (!state.chime_started && state.approach_elapsed >= 10.0)
                state.chime_started = true;
            if (state.chime_started && audible)
                chimes_.push_back({observation.key, observation.position});
        }
        for (auto it = states_.begin(); it != states_.end();) {
            if (!present.contains(it->first)) it = states_.erase(it);
            else ++it;
        }
    }

    [[nodiscard]] std::span<const TrainAnnouncementCue> cues() const noexcept {
        return cues_;
    }
    [[nodiscard]] std::span<const TrainApproachChime> chimes() const noexcept {
        return chimes_;
    }

private:
    struct State {
        std::uint64_t approach_station = 0U;
        std::uint64_t dwell_station = 0U;
        double approach_elapsed = 0.0;
        double boarding_elapsed = 0.0;
        bool approach_voice_played = false;
        bool chime_started = false;
        bool melody_played = false;
        bool closing_played = false;
        bool door_moving_played = false;
        bool door_lock_played = false;
    };
    std::unordered_map<std::uint64_t, State> states_;
    std::vector<TrainAnnouncementCue> cues_;
    std::vector<TrainApproachChime> chimes_;
};

} // namespace metroplex::audio
