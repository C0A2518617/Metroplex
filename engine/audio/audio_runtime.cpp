#include "engine/audio/audio_runtime.h"

#include <algorithm>
#include <cmath>
#include <fstream>

namespace metroplex::audio {
namespace {
bool fail(std::string* error, const char* message) { if (error != nullptr) *error = message; return false; }
bool finite(float value) noexcept { return std::isfinite(value); }
float category_volume(AudioCategory category, const AudioSettings& settings) noexcept {
    switch (category) {
    case AudioCategory::UI: return settings.ui;
    case AudioCategory::Construction:
    case AudioCategory::Notification:
    case AudioCategory::Transport: return settings.effects;
    case AudioCategory::Ambient: return settings.ambient;
    case AudioCategory::Music: return settings.music;
    }
    return 1.0F;
}
}

bool AudioRuntime::register_clip(AudioClipDefinition clip, std::string* error) {
    if (clip.id == 0U || clip.name.empty() || find(clip.id) != nullptr || !finite(clip.volume) || clip.volume < 0.0F || !finite(clip.pitch) || clip.pitch <= 0.0F) return fail(error, "invalid or duplicate audio clip");
    const auto ext = clip.source_path.extension().string();
    if (ext != ".wav" && ext != ".WAV" && ext != ".ogg" && ext != ".OGG") return fail(error, "unsupported audio format");
    clips_.push_back(std::move(clip));
    std::sort(clips_.begin(), clips_.end(), [](const auto& left, const auto& right) { return left.id < right.id; });
    refresh_metrics(); return true;
}

bool AudioRuntime::register_builtin_clip(AudioClipDefinition clip, std::string* error) {
    if (clip.id == 0U || clip.name.empty() || find(clip.id) != nullptr || !finite(clip.volume) || clip.volume < 0.0F || !finite(clip.pitch) || clip.pitch <= 0.0F) return fail(error, "invalid or duplicate built-in audio clip");
    clip.source_path.clear();
    clip.state = AudioLoadedState::Loaded;
    clips_.push_back(std::move(clip));
    std::sort(clips_.begin(), clips_.end(), [](const auto& left, const auto& right) { return left.id < right.id; });
    refresh_metrics(); return true;
}

const AudioClipDefinition* AudioRuntime::find(AudioClipId id) const noexcept {
    const auto found = std::find_if(clips_.begin(), clips_.end(), [id](const auto& clip) { return clip.id == id; });
    return found == clips_.end() ? nullptr : &*found;
}

bool AudioRuntime::load_clip(AudioClipId id, std::string* error) {
    auto* clip = const_cast<AudioClipDefinition*>(find(id));
    if (clip == nullptr) return fail(error, "unknown audio clip");
    std::error_code ec;
    if (clip->state == AudioLoadedState::Loaded && clip->source_path.empty()) return true;
    if (clip->source_path.empty() || !std::filesystem::is_regular_file(clip->source_path, ec)) { clip->state = AudioLoadedState::Missing; refresh_metrics(); return fail(error, "audio file missing"); }
    if (std::filesystem::file_size(clip->source_path, ec) == 0U || ec) { clip->state = AudioLoadedState::Failed; refresh_metrics(); return fail(error, "audio file is empty or unreadable"); }
    clip->state = AudioLoadedState::Loaded; refresh_metrics(); return true;
}

AudioEmitterId AudioRuntime::play(AudioClipId clip_id, float x, float y, float z, float gain, std::string* error) {
    const auto* clip = find(clip_id);
    if (clip == nullptr || !finite(gain) || gain < 0.0F) { ++metrics_.dropped_plays; fail(error, "cannot play unknown audio clip"); return 0; }
    if (clip->state != AudioLoadedState::Loaded && !load_clip(clip_id, error)) { ++metrics_.dropped_plays; return 0; }
    constexpr std::size_t max_emitters = 64U;
    if (emitters_.size() >= max_emitters) {
        const auto removable = std::find_if(emitters_.begin(), emitters_.end(), [&](const auto& emitter) {
            const auto* active_clip = find(emitter.clip);
            return active_clip != nullptr && !active_clip->loop;
        });
        if (removable != emitters_.end()) emitters_.erase(removable);
        else { ++metrics_.dropped_plays; return 0; }
    }
    emitters_.push_back({next_emitter_id_++, clip_id, x, y, z, gain, true}); refresh_metrics(); return emitters_.back().id;
}

bool AudioRuntime::set_emitter_gain(AudioEmitterId id, float gain) noexcept {
    if (!finite(gain) || gain < 0.0F) return false;
    for (auto& emitter : emitters_) {
        if (emitter.id == id && emitter.playing) {
            emitter.gain = std::clamp(gain, 0.0F, 1.0F);
            return true;
        }
    }
    return false;
}

bool AudioRuntime::stop(AudioEmitterId id) noexcept {
    const auto old_size = emitters_.size(); emitters_.erase(std::remove_if(emitters_.begin(), emitters_.end(), [id](const auto& emitter) { return emitter.id == id; }), emitters_.end()); refresh_metrics(); return old_size != emitters_.size();
}

void AudioRuntime::stop_category(AudioCategory category) noexcept {
    emitters_.erase(std::remove_if(emitters_.begin(), emitters_.end(), [&](const auto& emitter) { const auto* clip = find(emitter.clip); return clip != nullptr && clip->category == category; }), emitters_.end()); refresh_metrics();
}

void AudioRuntime::update_listener(float x, float y, float z) noexcept { if (finite(x) && finite(y) && finite(z)) { listener_x_ = x; listener_y_ = y; listener_z_ = z; } }

float AudioRuntime::effective_volume(const AudioClipDefinition& clip) const noexcept { return settings_.muted ? 0.0F : std::clamp(clip.volume * settings_.master * category_volume(clip.category, settings_), 0.0F, 1.0F); }

void AudioRuntime::set_settings(AudioSettings settings) noexcept {
    settings.master = finite(settings.master) ? std::clamp(settings.master, 0.0F, 1.0F) : 1.0F;
    settings.ui = finite(settings.ui) ? std::clamp(settings.ui, 0.0F, 1.0F) : 1.0F;
    settings.effects = finite(settings.effects) ? std::clamp(settings.effects, 0.0F, 1.0F) : 1.0F;
    settings.ambient = finite(settings.ambient) ? std::clamp(settings.ambient, 0.0F, 1.0F) : 1.0F;
    settings.music = finite(settings.music) ? std::clamp(settings.music, 0.0F, 1.0F) : 1.0F; settings_ = settings;
}

void AudioRuntime::refresh_metrics() noexcept { metrics_.registered_clips = clips_.size(); metrics_.loaded_clips = 0; metrics_.missing_clips = 0; for (const auto& clip : clips_) { if (clip.state == AudioLoadedState::Loaded) ++metrics_.loaded_clips; if (clip.state == AudioLoadedState::Missing || clip.state == AudioLoadedState::Failed) ++metrics_.missing_clips; } metrics_.active_emitters = emitters_.size(); }

} // namespace metroplex::audio
