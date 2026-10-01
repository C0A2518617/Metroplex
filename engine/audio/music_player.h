#pragma once
#include "engine/audio/audio_system.h"
#include <array>
#include <string_view>

namespace metroplex::audio {
struct MusicTrack { MusicState state; std::string_view album; std::string_view title; };
// The shipped collection contains field recordings. Keep its identity honest;
// composer-made albums can be registered here without changing the UI protocol.
inline constexpr std::array music_tracks{
    MusicTrack{MusicState::MainMenu, "Nature", "Coast"},
    MusicTrack{MusicState::CalmCity, "Nature", "Spring mountain"},
    MusicTrack{MusicState::GrowingCity, "City", "Quiet residential"},
    MusicTrack{MusicState::BusyCity, "City", "Metropolis"},
    MusicTrack{MusicState::Stress, "City", "Industrial"},
    MusicTrack{MusicState::Crisis, "City", "Nightlife"},
};
class MusicPlayer {
public:
    explicit MusicPlayer(AudioSystem& system) : system_(system) {}
    bool select(std::size_t track) {
        if (track >= music_tracks.size()) return false;
        if (!system_.transition_music(music_tracks[track].state)) return false;
        automatic_ = false;
        return true;
    }
    bool next(int direction) {
        const auto current = static_cast<int>(system_.diagnostics().music_state);
        const auto count = static_cast<int>(music_tracks.size());
        return select(static_cast<std::size_t>((current + direction + count) % count));
    }
    void automatic() { automatic_ = true; }
    [[nodiscard]] bool is_automatic() const noexcept { return automatic_; }
private:
    AudioSystem& system_;
    bool automatic_ = true;
};
}
