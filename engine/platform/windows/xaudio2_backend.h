#pragma once

#include "engine/audio/audio_system.h"
#include "engine/audio/train_announcements.h"

#include <cstdint>
#include <memory>
#include <span>
#include <string>

namespace metroplex::audio {

struct TrainMotorEmitter {
    std::uint64_t key = 0U;
    AudioWorldPosition position{};
    float heading_radians = 0.0F;
    float speed_metres_per_second = 0.0F;
    float maximum_speed_metres_per_second = 33.3333F;
    std::uint32_t motor_cars = 1U;
    bool dwelling = false;
    bool signal_held = false;
    bool on_bridge = false;
    float train_length_metres = 60.0F;
};

struct LevelCrossingAudioEmitter {
    std::uint64_t key = 0U;
    AudioWorldPosition position{};
    bool active = false;
};

class XAudio2Backend final : public IAudioBackend {
public:
    explicit XAudio2Backend(AudioRuntime& runtime) noexcept;
    ~XAudio2Backend() override;

    XAudio2Backend(const XAudio2Backend&) = delete;
    XAudio2Backend& operator=(const XAudio2Backend&) = delete;

    bool play(const AudioPlaybackRequest& request, std::string* error = nullptr) override;
    bool transition_music(AudioAssetId asset, const MusicTransition& transition,
        std::string* error = nullptr) override;
    void set_ambient_mix(const AmbientMix& mix) noexcept override;
    void set_settings(const AudioSettings& settings) noexcept override;
    void set_music_gain(float gain) noexcept override;
    void set_music_paused(bool paused) noexcept override;
    [[nodiscard]] std::size_t active_voice_count() const noexcept override;
    [[nodiscard]] std::size_t active_voice_count(AudioAssetId asset) const noexcept override;

    void update_listener(float x, float y, float z, float yaw_radians,
        float frame_delta_seconds, bool physical_listener_motion = false) noexcept;
    void update_train_motors(std::span<const TrainMotorEmitter> emitters,
        float simulation_delta_seconds, float motor_gain = 1.0F) noexcept;
    void update_level_crossings(std::span<const LevelCrossingAudioEmitter> emitters) noexcept;
    void update_train_approach_chimes(std::span<const TrainApproachChime> chimes) noexcept;

    [[nodiscard]] bool ready() const noexcept;
    [[nodiscard]] const std::string& initialization_error() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace metroplex::audio
