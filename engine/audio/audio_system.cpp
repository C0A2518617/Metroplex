#include "engine/audio/audio_system.h"

#include "engine/core/log.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <unordered_set>

namespace metroplex::audio {
namespace {

float clamp_volume(float value) noexcept { return std::isfinite(value) ? std::clamp(value, 0.0F, 1.0F) : 1.0F; }

std::uint64_t suppression_key(const AudioEvent& event) noexcept {
    const auto type = static_cast<std::uint64_t>(event.type) + 1U;
    return (type << 56U) ^ event.deduplication_key;
}

AudioEventType notification_type(AudioNotificationSeverity severity) noexcept {
    switch (severity) {
    case AudioNotificationSeverity::Critical: return AudioEventType::NotificationCritical;
    case AudioNotificationSeverity::Warning: return AudioEventType::NotificationWarning;
    case AudioNotificationSeverity::Info: return AudioEventType::NotificationInfo;
    }
    return AudioEventType::NotificationInfo;
}

AudioAssetId music_asset(MusicState state) noexcept {
    return static_cast<AudioAssetId>(static_cast<std::uint32_t>(AudioAssetId::MusicMainMenu) + static_cast<std::uint32_t>(state));
}

} // namespace

AudioEvent make_audio_event(AudioEventType type, std::uint64_t source_tick) noexcept {
    AudioEvent event{.type = type, .source_tick = source_tick};
    switch (type) {
    case AudioEventType::UiConfirm: case AudioEventType::UiCancel: case AudioEventType::UiOpen: case AudioEventType::UiClose:
    case AudioEventType::MenuEnter: case AudioEventType::GameEnter: case AudioEventType::Pause: case AudioEventType::Resume:
        event.category = AudioCategory::UI; break;
    case AudioEventType::RoadBuilt: case AudioEventType::RailBuilt: case AudioEventType::CivicBuilt:
    case AudioEventType::UtilityBuilt: case AudioEventType::Demolition:
        // These are operation confirmations, audible even from an aerial view.
        // World traffic ambience retains its separate spatial emitters.
        event.category = AudioCategory::Construction; event.spatial = false; break;
    case AudioEventType::RailServiceCreated: case AudioEventType::TrainPass:
        event.category = AudioCategory::Transport; event.spatial = type == AudioEventType::TrainPass; break;
    default: event.category = AudioCategory::Notification; break;
    }
    switch (type) {
    case AudioEventType::NotificationCritical: case AudioEventType::UtilityCrisis:
        event.priority = AudioPriority::Critical; break;
    case AudioEventType::NotificationWarning: case AudioEventType::MilestoneReached: case AudioEventType::FiscalWarning:
        event.priority = AudioPriority::High; break;
    case AudioEventType::TrainPass: event.priority = AudioPriority::Low; break;
    default: event.priority = AudioPriority::Normal; break;
    }
    return event;
}

AudioEventQueue::AudioEventQueue(std::size_t capacity) : capacity_(std::max<std::size_t>(capacity, 1U)) { events_.reserve(capacity_); }

bool AudioEventQueue::push(AudioEvent event) {
    if (events_.size() < capacity_) { events_.push_back(std::move(event)); return true; }
    ++dropped_events_;
    const auto replace = std::min_element(events_.begin(), events_.end(), [](const auto& left, const auto& right) {
        return left.priority < right.priority;
    });
    if (replace == events_.end() || event.priority <= replace->priority) return false;
    *replace = std::move(event); return true;
}

std::vector<AudioEvent> AudioEventQueue::consume() {
    auto result = std::move(events_); events_.clear(); events_.reserve(capacity_); return result;
}

bool AudioRuntimeBackend::play(const AudioPlaybackRequest& request, std::string* error) {
    const auto position = request.event.world_position.value_or(AudioWorldPosition{});
    return runtime_.play(static_cast<AudioClipId>(request.asset), position.x, position.y, position.z,
        request.effective_gain, error) != 0U;
}

bool AudioRuntimeBackend::transition_music(AudioAssetId asset, const MusicTransition& transition, std::string* error) {
    const auto clip_id = static_cast<AudioClipId>(asset);
    if (music_emitter_ != 0U) {
        for (const auto& emitter : runtime_.emitters()) {
            if (emitter.id == music_emitter_ && emitter.clip == clip_id && emitter.playing)
                return runtime_.set_emitter_gain(music_emitter_, transition.gain);
        }
        (void)runtime_.stop(music_emitter_);
    }
    music_emitter_ = runtime_.play(clip_id, 0.0F, 0.0F, 0.0F, transition.gain, error);
    return music_emitter_ != 0U;
}

std::size_t AudioRuntimeBackend::active_voice_count() const noexcept { return runtime_.metrics().active_emitters; }
std::size_t AudioRuntimeBackend::active_voice_count(AudioAssetId asset) const noexcept {
    return static_cast<std::size_t>(std::count_if(runtime_.emitters().begin(), runtime_.emitters().end(), [asset](const auto& emitter) {
        return emitter.clip == static_cast<AudioClipId>(asset) && emitter.playing;
    }));
}

void AudioAssetCatalog::map(AudioEventType event, AudioAssetId asset) noexcept { event_assets_[event] = asset; }
void AudioAssetCatalog::map(MusicState state, AudioAssetId asset) noexcept { music_assets_[state] = asset; }
AudioAssetId AudioAssetCatalog::resolve(AudioEventType event) const noexcept {
    const auto found = event_assets_.find(event); return found == event_assets_.end() ? AudioAssetId::None : found->second;
}
AudioAssetId AudioAssetCatalog::resolve(MusicState state) const noexcept {
    const auto found = music_assets_.find(state); return found == music_assets_.end() ? AudioAssetId::None : found->second;
}

AudioAssetCatalog AudioAssetCatalog::semantic_defaults() noexcept {
    AudioAssetCatalog result;
    for (std::uint32_t index = 0; index <= static_cast<std::uint32_t>(AudioEventType::Resume); ++index)
        result.map(static_cast<AudioEventType>(index), static_cast<AudioAssetId>(index + 1U));
    for (std::uint32_t index = 0; index <= static_cast<std::uint32_t>(MusicState::Crisis); ++index)
        result.map(static_cast<MusicState>(index), music_asset(static_cast<MusicState>(index)));
    return result;
}

AudioSystem::AudioSystem(IAudioBackend& backend, AudioAssetCatalog catalog) : backend_(backend), catalog_(std::move(catalog)) {
    set_suppression_policy(AudioEventType::UiCancel, {10, 1});
    set_suppression_policy(AudioEventType::UiOpen, {4, 1});
    set_suppression_policy(AudioEventType::UiClose, {4, 1});
    set_suppression_policy(AudioEventType::RoadBuilt, {6, 2});
    set_suppression_policy(AudioEventType::RailBuilt, {6, 2});
    set_suppression_policy(AudioEventType::CivicBuilt, {6, 2});
    set_suppression_policy(AudioEventType::UtilityBuilt, {6, 2});
    set_suppression_policy(AudioEventType::Demolition, {6, 2});
    set_suppression_policy(AudioEventType::TrainPass, {30, 4});
    set_suppression_policy(AudioEventType::NotificationInfo, {30, 1});
    set_suppression_policy(AudioEventType::NotificationWarning, {60, 1});
    set_suppression_policy(AudioEventType::NotificationCritical, {120, 1});
    set_suppression_policy(AudioEventType::FiscalWarning, {60, 1});
    set_suppression_policy(AudioEventType::UtilityCrisis, {120, 1});
    set_suppression_policy(AudioEventType::MilestoneReached, {30, 1});
    set_suppression_policy(AudioEventType::RailServiceCreated, {30, 1});
}

void AudioSystem::set_settings(AudioSettings settings) noexcept {
    const bool was_muted = settings_.muted;
    settings.master = clamp_volume(settings.master); settings.ui = clamp_volume(settings.ui);
    settings.effects = clamp_volume(settings.effects); settings.ambient = clamp_volume(settings.ambient);
    settings.music = clamp_volume(settings.music); settings_ = settings;
    diagnostics_.master_volume = settings_.master;
    backend_.set_settings(settings_);
    backend_.set_music_gain(std::clamp(music_transition_gain_ *
        settings_.master * settings_.music, 0.0F, 1.0F));
    // A director transition requested while muted records the desired state but
    // deliberately creates no voice.  Start that voice when audio is restored;
    // otherwise the director sees an unchanged state and never retries it.
    if (was_muted && !settings_.muted && pending_music_transition_) {
        const auto pending = *pending_music_transition_;
        pending_music_transition_.reset();
        try {
            (void)transition_music(pending.state, pending.transition);
        } catch (...) {
            // set_settings is an audio-control boundary and must remain noexcept,
            // including when a backend or its diagnostic string allocation fails.
            pending_music_transition_ = pending;
        }
    }
}

void AudioSystem::set_suppression_policy(AudioEventType type, AudioSuppressionPolicy policy) noexcept {
    policy.max_simultaneous = std::max<std::size_t>(policy.max_simultaneous, 1U); policies_[type] = policy;
}

AudioSuppressionPolicy AudioSystem::policy_for(AudioEventType type) const noexcept {
    const auto found = policies_.find(type); return found == policies_.end() ? AudioSuppressionPolicy{} : found->second;
}

float AudioSystem::category_gain(AudioCategory category) const noexcept {
    switch (category) {
    case AudioCategory::UI: return settings_.ui;
    case AudioCategory::Ambient: return settings_.ambient;
    case AudioCategory::Music: return settings_.music;
    case AudioCategory::Construction: case AudioCategory::Notification: case AudioCategory::Transport: return settings_.effects;
    }
    return 1.0F;
}

void AudioSystem::update() {
    update(next_presentation_frame_++);
}

void AudioSystem::update(std::uint64_t presentation_tick) {
    if (presentation_tick != std::numeric_limits<std::uint64_t>::max())
        next_presentation_frame_ = std::max(next_presentation_frame_, presentation_tick + 1U);
    for (auto iterator = last_played_ticks_.begin(); iterator != last_played_ticks_.end();) {
        const auto& entry = iterator->second;
        if (presentation_tick < entry.tick || presentation_tick - entry.tick >= entry.duration) iterator = last_played_ticks_.erase(iterator);
        else ++iterator;
    }
    auto events = queue_.consume(); diagnostics_.queued_events = events.size(); diagnostics_.queue_dropped_events = queue_.dropped_events();
    std::stable_sort(events.begin(), events.end(), [](const auto& left, const auto& right) { return left.priority > right.priority; });
    std::unordered_set<std::uint64_t> frame_dedup;
    for (const auto& event : events) {
        diagnostics_.last_event = event;
        const auto asset = catalog_.resolve(event.type);
        if (asset == AudioAssetId::None) {
            ++diagnostics_.missing_assets;
            core::log_format(core::LogLevel::Warning, "Audio asset mapping missing for event {}", static_cast<unsigned>(event.type));
            continue;
        }
        const auto policy = policy_for(event.type);
        const auto key = suppression_key(event);
        const auto last = last_played_ticks_.find(key);
        const bool in_cooldown = last != last_played_ticks_.end() && presentation_tick >= last->second.tick && presentation_tick - last->second.tick < last->second.duration;
        const bool duplicate = event.deduplication_key != 0U && !frame_dedup.insert(key).second;
        if (in_cooldown || duplicate || backend_.active_voice_count(asset) >= policy.max_simultaneous) { ++diagnostics_.suppressed_events; continue; }
        if (settings_.muted) continue;
        AudioPlaybackRequest request{asset, event, std::clamp(event.gain * settings_.master * category_gain(event.category), 0.0F, 1.0F)};
        std::string error;
        if (backend_.play(request, &error)) {
            ++diagnostics_.played_events;
            if (policy.cooldown_ticks != 0U)
                last_played_ticks_[key] = {presentation_tick, policy.cooldown_ticks};
        }
        else { ++diagnostics_.missing_assets; core::log_format(core::LogLevel::Warning, "Audio playback skipped: {}", error); }
    }
    diagnostics_.active_voice_count = backend_.active_voice_count();
}

bool AudioSystem::transition_music(MusicState state, MusicTransition transition) {
    diagnostics_.music_state = state;
    music_transition_gain_ = transition.gain;
    const auto requested_transition = transition;
    if (settings_.muted) {
        // Preserve the caller's pre-bus transition.  Master/music gain is
        // applied exactly once when the deferred request is actually played.
        pending_music_transition_ = PendingMusicTransition{state, transition};
        return true;
    }
    const auto asset = catalog_.resolve(state);
    if (asset == AudioAssetId::None) { ++diagnostics_.missing_assets; core::log(core::LogLevel::Warning, "Audio music asset mapping missing"); return false; }
    transition.gain = std::clamp(transition.gain * settings_.master * settings_.music, 0.0F, 1.0F);
    std::string error;
    if (backend_.transition_music(asset, transition, &error)) {
        backend_.set_music_paused(music_paused_);
        pending_music_transition_.reset();
        return true;
    }
    pending_music_transition_ = PendingMusicTransition{state, requested_transition};
    ++diagnostics_.missing_assets; core::log_format(core::LogLevel::Warning, "Music transition skipped: {}", error); return false;
}

void AudioSystem::set_ambient_mix(AmbientMix mix) noexcept {
    mix.density = clamp_volume(mix.density); mix.industrial = clamp_volume(mix.industrial);
    mix.waterfront = clamp_volume(mix.waterfront); mix.rail = clamp_volume(mix.rail);
    if (!settings_.muted) backend_.set_ambient_mix(mix);
}

void AudioPresentationBridge::command_succeeded(PlayerAudioAction action, std::uint64_t tick, std::optional<AudioWorldPosition> position) {
    AudioEventType type = AudioEventType::UiConfirm;
    switch (action) {
    case PlayerAudioAction::Road: type = AudioEventType::RoadBuilt; break;
    case PlayerAudioAction::Rail: type = AudioEventType::RailBuilt; break;
    case PlayerAudioAction::Civic: type = AudioEventType::CivicBuilt; break;
    case PlayerAudioAction::Utility: type = AudioEventType::UtilityBuilt; break;
    case PlayerAudioAction::Demolition: type = AudioEventType::Demolition; break;
    case PlayerAudioAction::Other: return;
    }
    auto event = make_audio_event(type, tick); event.world_position = position; system_.emit(std::move(event));
}

void AudioPresentationBridge::command_failed(PlayerAudioAction action,
    std::uint64_t tick) noexcept {
    if (action == PlayerAudioAction::Other) return;
    try {
        auto event = make_audio_event(AudioEventType::UiCancel, tick);
        // All invalid construction clicks share one restrained failure cue.
        // The UI does not need five overlapping copies to explain five tools.
        event.deduplication_key = 0U;
        (void)system_.emit(std::move(event));
    } catch (...) {
        // Audio feedback must never turn a rejected player command into an
        // application failure.
    }
}

void AudioPresentationBridge::update_notifications(std::span<const AudioNotification> notifications, std::uint64_t tick) {
    std::unordered_map<std::string, AudioNotificationSeverity> next;
    for (const auto& notification : notifications) {
        if (notification.key.empty()) continue;
        const auto key = std::string{notification.key};
        const auto found = active_notifications_.find(key);
        if (found == active_notifications_.end() || notification.severity > found->second) {
            auto event = make_audio_event(notification_type(notification.severity), tick);
            event.deduplication_key = std::hash<std::string>{}(key); system_.emit(std::move(event));
        }
        next[key] = notification.severity;
    }
    active_notifications_ = std::move(next);
}

void AudioPresentationBridge::update_milestones(std::uint64_t achieved_mask, std::uint64_t tick) {
    auto newly_achieved = achieved_mask & ~seen_milestones_;
    while (newly_achieved != 0U) {
        const auto bit = static_cast<unsigned>(std::countr_zero(newly_achieved));
        auto event = make_audio_event(AudioEventType::MilestoneReached, tick); event.deduplication_key = bit + 1U; system_.emit(std::move(event));
        newly_achieved &= newly_achieved - 1U;
    }
    seen_milestones_ |= achieved_mask;
}

void AudioPresentationBridge::update_rail_service_count(std::size_t count, std::uint64_t tick) {
    for (auto index = rail_service_count_; index < count; ++index) {
        auto event = make_audio_event(AudioEventType::RailServiceCreated, tick); event.deduplication_key = index + 1U; system_.emit(std::move(event));
    }
    rail_service_count_ = count;
}

void AudioPresentationBridge::reset_presentation_tracking(std::uint64_t achieved_milestones, std::size_t rail_service_count) noexcept {
    active_notifications_.clear(); seen_milestones_ = achieved_milestones; rail_service_count_ = rail_service_count;
}

AudioDirector::AudioDirector(AudioSystem& system, std::uint64_t minimum_hold_ticks) noexcept
    : system_(system), minimum_hold_ticks_(minimum_hold_ticks) {}

MusicState AudioDirector::choose(const AudioDirectorInput& input) const noexcept {
    if (input.main_menu) return MusicState::MainMenu;
    if (input.crisis) return MusicState::Crisis;
    if (input.paused && initialized_) return state_;
    const auto stress_exit = state_ == MusicState::Stress ? 0.60 : 0.72;
    if (input.fiscal_stress >= stress_exit) return MusicState::Stress;
    if (input.population >= 25'000U) return MusicState::BusyCity;
    if (input.population >= 2'500U) return MusicState::GrowingCity;
    return MusicState::CalmCity;
}

bool AudioDirector::update(const AudioDirectorInput& input, std::uint64_t presentation_tick) {
    if (initialized_ && presentation_tick < last_transition_tick_) initialized_ = false;
    const auto next = choose(input);
    if (initialized_ && (next == state_ || presentation_tick - last_transition_tick_ < minimum_hold_ticks_)) return false;
    initialized_ = true; state_ = next; last_transition_tick_ = presentation_tick; return system_.transition_music(state_);
}

bool register_default_builtin_audio_assets(AudioRuntime& runtime, std::string* error) {
    for (std::uint32_t value = 1; value < static_cast<std::uint32_t>(AudioAssetId::MusicMainMenu); ++value) {
        const auto category = make_audio_event(static_cast<AudioEventType>(value - 1U)).category;
        if (!runtime.register_builtin_clip({value, "semantic_audio_" + std::to_string(value), {}, category, 1.0F, 1.0F,
                false, false, 128U}, error)) return false;
    }
    for (std::uint32_t value = static_cast<std::uint32_t>(AudioAssetId::MusicMainMenu);
            value <= static_cast<std::uint32_t>(AudioAssetId::MusicCrisis); ++value) {
        if (!runtime.register_builtin_clip({value, "semantic_music_" + std::to_string(value), {}, AudioCategory::Music,
                1.0F, 1.0F, true, false, 128U}, error)) return false;
    }
    return true;
}

bool register_shipped_audio_assets(AudioRuntime& runtime,
    const std::filesystem::path& asset_root, std::string* error) {
    struct ShippedClip {
        AudioAssetId id;
        const char* name;
        const char* relative_path;
        AudioCategory category;
        float volume;
        bool loop;
        bool spatial;
    };
    // Keep the click sample exclusive to UiConfirm. Semantic events without a
    // suitable source remain valid silent clips until purpose-built audio is supplied.
    constexpr std::array<const char*, 21U> event_files{
        "sfx/click.wav", "sfx/error.wav", nullptr, nullptr,
        "sfx/construction.wav", "sfx/construction.wav", "sfx/construction.wav", "sfx/construction.wav",
        "sfx/demolition.wav", nullptr, "sfx/warning.wav", "sfx/error.wav",
        "sfx/warning.wav", "sfx/train_eruption.wav", "sfx/train_klaxon.wav",
        "sfx/warning.wav", "sfx/error.wav", nullptr, nullptr, nullptr, nullptr,
    };
    bool complete = true;
    std::string first_missing;
    for (std::uint32_t value = 1; value < static_cast<std::uint32_t>(AudioAssetId::MusicMainMenu); ++value) {
        const auto type = static_cast<AudioEventType>(value - 1U);
        const auto category = make_audio_event(type).category;
        const auto* relative_path = event_files[value - 1U];
        if (relative_path == nullptr) {
            if (!runtime.register_builtin_clip({value,
                    "semantic_audio_" + std::to_string(value), {}, category,
                    1.0F, 1.0F, false, false, 128U}, error)) return false;
            continue;
        }
        const auto path = asset_root / "audio" / relative_path;
        if (std::filesystem::is_regular_file(path)) {
            if (!runtime.register_clip({value, "shipped_audio_" + std::to_string(value), path,
                    category, 1.0F, 1.0F, false,
                    type == AudioEventType::TrainPass,
                    128U}, error)) return false;
        } else {
            complete = false;
            if (first_missing.empty()) first_missing = path.string();
            if (!runtime.register_builtin_clip({value, "semantic_audio_" + std::to_string(value), {},
                    category, 1.0F, 1.0F, false, false, 128U}, error)) return false;
        }
    }

    constexpr std::array music_clips{
        ShippedClip{AudioAssetId::MusicMainMenu, "music_main_menu",
            "music/town_theme.wav", AudioCategory::Music, 0.50F, true, false},
        ShippedClip{AudioAssetId::MusicCalmCity, "music_calm_city",
            "music/jrpg4_calm_5.wav", AudioCategory::Music, 0.50F, true, false},
        ShippedClip{AudioAssetId::MusicGrowingCity, "music_growing_city",
            "music/jrpg4_calm_3.wav", AudioCategory::Music, 0.50F, true, false},
        ShippedClip{AudioAssetId::MusicBusyCity, "music_busy_city",
            "music/jrpg4_calm_2.wav", AudioCategory::Music, 0.50F, true, false},
        ShippedClip{AudioAssetId::MusicStress, "music_stress",
            "ambient/industrial.wav", AudioCategory::Music, 0.30F, true, false},
        ShippedClip{AudioAssetId::MusicCrisis, "music_crisis",
            "ambient/nightlife.wav", AudioCategory::Music, 0.34F, true, false},
    };
    for (const auto& shipped : music_clips) {
        const auto path = asset_root / "audio" / shipped.relative_path;
        const auto id = static_cast<AudioClipId>(shipped.id);
        if (std::filesystem::is_regular_file(path)) {
            if (!runtime.register_clip({id, shipped.name, path, shipped.category,
                    shipped.volume, 1.0F, shipped.loop, shipped.spatial, 128U}, error))
                return false;
        } else {
            complete = false;
            if (first_missing.empty()) first_missing = path.string();
            if (!runtime.register_builtin_clip({id, shipped.name, {}, shipped.category,
                    shipped.volume, 1.0F, shipped.loop, shipped.spatial, 128U}, error))
                return false;
        }
    }

    constexpr std::array ambient_clips{
        ShippedClip{AudioAssetId::AmbientResidential, "ambient_residential",
            "ambient/quiet_residential.wav", AudioCategory::Ambient, 0.48F, true, false},
        ShippedClip{AudioAssetId::AmbientCityRoad, "ambient_city_road",
            "ambient/city_road.wav", AudioCategory::Ambient, 0.44F, true, false},
        ShippedClip{AudioAssetId::AmbientMetropolis, "ambient_metropolis",
            "ambient/metropolis.wav", AudioCategory::Ambient, 0.42F, true, false},
        ShippedClip{AudioAssetId::AmbientIndustrial, "ambient_industrial",
            "ambient/industrial.wav", AudioCategory::Ambient, 0.34F, true, false},
        ShippedClip{AudioAssetId::AmbientWaterfront, "ambient_waterfront",
            "ambient/coast_calm_1.wav", AudioCategory::Ambient, 0.38F, true, false},
        ShippedClip{AudioAssetId::AmbientRailStation, "ambient_rail_station",
            "ambient/station_gates.wav", AudioCategory::Ambient, 0.32F, true, false},
        ShippedClip{AudioAssetId::TrafficBed, "traffic_bed",
            "sfx/traffic_bed.wav", AudioCategory::Ambient, 0.50F, true, false},
        ShippedClip{AudioAssetId::CarIdle, "car_idle",
            "sfx/car_idle.wav", AudioCategory::Transport, 0.50F, true, true},
        ShippedClip{AudioAssetId::CarPass1, "car_pass_1",
            "sfx/car_pass_1.wav", AudioCategory::Transport, 0.70F, false, true},
        ShippedClip{AudioAssetId::CarPass2, "car_pass_2",
            "sfx/car_pass_2.wav", AudioCategory::Transport, 0.70F, false, true},
        ShippedClip{AudioAssetId::CarPassFast, "car_pass_fast",
            "sfx/car_pass_fast.wav", AudioCategory::Transport, 0.70F, false, true},
        ShippedClip{AudioAssetId::CarHorn, "car_horn",
            "sfx/car_horn.wav", AudioCategory::Transport, 0.55F, false, true},
        ShippedClip{AudioAssetId::CarHornDouble, "car_horn_double",
            "sfx/car_horn_double.wav", AudioCategory::Transport, 0.55F, false, true},
        ShippedClip{AudioAssetId::SelectResidential, "select_residential",
            "sfx/select_residential.wav", AudioCategory::UI, 0.60F, false, false},
        ShippedClip{AudioAssetId::SelectCommercial, "select_commercial",
            "sfx/select_commercial.wav", AudioCategory::UI, 0.55F, false, false},
        ShippedClip{AudioAssetId::SelectIndustrial, "select_industrial",
            "sfx/select_industrial.wav", AudioCategory::UI, 0.60F, false, false},
        ShippedClip{AudioAssetId::SelectCivic, "select_civic",
            "sfx/select_civic.wav", AudioCategory::UI, 0.60F, false, false},
        ShippedClip{AudioAssetId::SelectStation, "select_station",
            "sfx/select_station.wav", AudioCategory::UI, 0.60F, false, false},
        ShippedClip{AudioAssetId::SelectPark, "select_park",
            "sfx/select_park.wav", AudioCategory::UI, 0.60F, false, false},
        ShippedClip{AudioAssetId::LevelCrossing, "level_crossing",
            "sfx/level_crossing.wav", AudioCategory::Transport, 0.82F, true, true},
        ShippedClip{AudioAssetId::TrainRailJoint, "train_rail_joint",
            "sfx/train_rail_joint.wav", AudioCategory::Transport, 1.0F, true, true},
        ShippedClip{AudioAssetId::TrainRunningBed, "train_running_bed",
            "sfx/train_running_bed.wav", AudioCategory::Transport, 1.0F, true, true},
        ShippedClip{AudioAssetId::TrainBridgeBed, "train_bridge_bed",
            "sfx/train_bridge_bed.wav", AudioCategory::Transport, 1.0F, true, true},
    };
    for (const auto& shipped : ambient_clips) {
        const auto path = asset_root / "audio" / shipped.relative_path;
        const auto id = static_cast<AudioClipId>(shipped.id);
        if (std::filesystem::is_regular_file(path)) {
            if (!runtime.register_clip({id, shipped.name, path, shipped.category, shipped.volume,
                    1.0F, shipped.loop, shipped.spatial, 96U}, error)) return false;
        } else {
            complete = false;
            if (first_missing.empty()) first_missing = path.string();
            if (!runtime.register_builtin_clip({id, shipped.name, {}, shipped.category,
                    shipped.volume, 1.0F, shipped.loop, shipped.spatial, 96U}, error)) return false;
        }
    }
    constexpr std::array rail_cues{
        ShippedClip{AudioAssetId::RailNotice, "rail_notice", "rail/notice_train.wav", AudioCategory::Transport, 0.70F, false, true},
        ShippedClip{AudioAssetId::RailApproachChime, "rail_approach_chime", "rail/approach_chime_3s.wav", AudioCategory::Transport, 0.55F, true, true},
        ShippedClip{AudioAssetId::RailMelody01, "rail_melody_01", "rail/01_central_glide.wav", AudioCategory::Transport, 0.58F, false, true},
        ShippedClip{AudioAssetId::RailMelody02, "rail_melody_02", "rail/02_yokohama_transfer.wav", AudioCategory::Transport, 0.58F, false, true},
        ShippedClip{AudioAssetId::RailMelody03, "rail_melody_03", "rail/03_longline_evening.wav", AudioCategory::Transport, 0.58F, false, true},
        ShippedClip{AudioAssetId::RailMelody04, "rail_melody_04", "rail/04_inner_bay.wav", AudioCategory::Transport, 0.58F, false, true},
        ShippedClip{AudioAssetId::RailMelody05, "rail_melody_05", "rail/05_highland_shift.wav", AudioCategory::Transport, 0.58F, false, true},
        ShippedClip{AudioAssetId::RailMelody06, "rail_melody_06", "rail/06_upper_valley.wav", AudioCategory::Transport, 0.58F, false, true},
        ShippedClip{AudioAssetId::RailMelody07, "rail_melody_07", "rail/07_outer_bay_arpeggio.wav", AudioCategory::Transport, 0.58F, false, true},
        ShippedClip{AudioAssetId::RailMelody08, "rail_melody_08", "rail/08_ryomo_bloom.wav", AudioCategory::Transport, 0.58F, false, true},
        ShippedClip{AudioAssetId::RailMelody09, "rail_melody_09", "rail/09_narita_short.wav", AudioCategory::Transport, 0.58F, false, true},
        ShippedClip{AudioAssetId::RailDoorMoving, "rail_door_moving", "rail/door_moving.wav", AudioCategory::Transport, 0.68F, false, true},
        ShippedClip{AudioAssetId::RailDoorLock, "rail_door_lock", "rail/door_lock.wav", AudioCategory::Transport, 0.70F, false, true},
        ShippedClip{AudioAssetId::TrainClickety, "train_clickety", "rail/clickety-clack01.wav", AudioCategory::Transport, 0.58F, false, true},
        ShippedClip{AudioAssetId::RailVoiceApproach, "rail_voice_approach", "rail/voice_approach.wav", AudioCategory::Transport, 0.88F, false, true},
        ShippedClip{AudioAssetId::RailVoiceBoarding, "rail_voice_boarding", "rail/voice_boarding.wav", AudioCategory::Transport, 0.88F, false, true},
        ShippedClip{AudioAssetId::RailVoiceDoorClosing, "rail_voice_door_closing", "rail/voice_door_closing.wav", AudioCategory::Transport, 0.88F, false, true},
    };
    for (const auto& shipped : rail_cues) {
        const auto path = asset_root / "audio" / shipped.relative_path;
        const auto id = static_cast<AudioClipId>(shipped.id);
        if (std::filesystem::is_regular_file(path)) {
            if (!runtime.register_clip({id, shipped.name, path, shipped.category,
                    shipped.volume, 1.0F, shipped.loop, shipped.spatial, 96U}, error)) return false;
        } else {
            complete = false;
            if (first_missing.empty()) first_missing = path.string();
            if (!runtime.register_builtin_clip({id, shipped.name, {}, shipped.category,
                    shipped.volume, 1.0F, shipped.loop, shipped.spatial, 96U}, error)) return false;
        }
    }
    if (!complete && error != nullptr) *error = "shipped audio file missing: " + first_missing;
    return complete;
}

} // namespace metroplex::audio
