#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace metroplex::audio {

using AudioClipId = std::uint32_t;
using AudioEmitterId = std::uint64_t;

enum class AudioCategory : std::uint8_t { UI, Construction, Notification, Transport, Ambient, Music };
enum class AudioLoadedState : std::uint8_t { Unloaded, Loaded, Missing, Failed };

struct AudioClipDefinition {
    AudioClipId id = 0;
    std::string name;
    std::filesystem::path source_path;
    AudioCategory category = AudioCategory::UI;
    float volume = 1.0F;
    float pitch = 1.0F;
    bool loop = false;
    bool spatial = false;
    std::uint8_t priority = 128;
    AudioLoadedState state = AudioLoadedState::Unloaded;
};

struct AudioSettings {
    float master = 1.0F;
    float ui = 1.0F;
    float effects = 1.0F;
    float ambient = 1.0F;
    float music = 1.0F;
    bool muted = false;
};

struct AudioEmitter {
    AudioEmitterId id = 0;
    AudioClipId clip = 0;
    float x = 0.0F;
    float y = 0.0F;
    float z = 0.0F;
    float gain = 1.0F;
    bool playing = false;
};

struct AudioRuntimeMetrics {
    std::size_t registered_clips = 0;
    std::size_t loaded_clips = 0;
    std::size_t missing_clips = 0;
    std::size_t active_emitters = 0;
    std::size_t dropped_plays = 0;
};

class AudioRuntime {
public:
    bool register_clip(AudioClipDefinition clip, std::string* error = nullptr);
    bool register_builtin_clip(AudioClipDefinition clip, std::string* error = nullptr);
    bool load_clip(AudioClipId id, std::string* error = nullptr);
    AudioEmitterId play(AudioClipId clip, float x = 0.0F, float y = 0.0F, float z = 0.0F, float gain = 1.0F, std::string* error = nullptr);
    bool set_emitter_gain(AudioEmitterId id, float gain) noexcept;
    bool stop(AudioEmitterId id) noexcept;
    void stop_category(AudioCategory category) noexcept;
    void update_listener(float x, float y, float z) noexcept;
    [[nodiscard]] float effective_volume(const AudioClipDefinition& clip) const noexcept;
    [[nodiscard]] const AudioClipDefinition* find(AudioClipId id) const noexcept;
    [[nodiscard]] std::span<const AudioClipDefinition> clips() const noexcept { return clips_; }
    [[nodiscard]] std::span<const AudioEmitter> emitters() const noexcept { return emitters_; }
    [[nodiscard]] const AudioSettings& settings() const noexcept { return settings_; }
    void set_settings(AudioSettings settings) noexcept;
    [[nodiscard]] const AudioRuntimeMetrics& metrics() const noexcept { return metrics_; }

private:
    void refresh_metrics() noexcept;
    std::vector<AudioClipDefinition> clips_;
    std::vector<AudioEmitter> emitters_;
    AudioSettings settings_{};
    AudioRuntimeMetrics metrics_{};
    AudioEmitterId next_emitter_id_ = 1;
    float listener_x_ = 0.0F;
    float listener_y_ = 0.0F;
    float listener_z_ = 0.0F;
};

} // namespace metroplex::audio
