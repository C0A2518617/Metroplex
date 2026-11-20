#pragma once

#include "engine/audio/audio_runtime.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace metroplex::audio {

enum class AudioEventType : std::uint8_t {
    UiConfirm, UiCancel, UiOpen, UiClose,
    RoadBuilt, RailBuilt, CivicBuilt, UtilityBuilt, Demolition,
    NotificationInfo, NotificationWarning, NotificationCritical,
    MilestoneReached, RailServiceCreated, TrainPass, FiscalWarning, UtilityCrisis,
    MenuEnter, GameEnter, Pause, Resume,
};

enum class AudioPriority : std::uint8_t { Low, Normal, High, Critical };
enum class MusicState : std::uint8_t { MainMenu, CalmCity, GrowingCity, BusyCity, Stress, Crisis };
enum class AudioAssetId : std::uint32_t {
    None = 0,
    UiConfirm = 1, UiCancel, UiOpen, UiClose,
    RoadBuilt, RailBuilt, CivicBuilt, UtilityBuilt, Demolition,
    NotificationInfo, NotificationWarning, NotificationCritical,
    MilestoneReached, RailServiceCreated, TrainPass, FiscalWarning, UtilityCrisis,
    MenuEnter, GameEnter, Pause, Resume,
    MusicMainMenu, MusicCalmCity, MusicGrowingCity, MusicBusyCity, MusicStress, MusicCrisis,
    AmbientResidential, AmbientCityRoad, AmbientMetropolis, AmbientIndustrial,
    AmbientWaterfront, AmbientRailStation, LevelCrossing, TrainRailJoint,
    TrainRunningBed, TrainBridgeBed,
    RailNotice, RailApproachChime,
    RailMelody01, RailMelody02, RailMelody03, RailMelody04, RailMelody05,
    RailMelody06, RailMelody07, RailMelody08, RailMelody09,
    RailDoorMoving, RailDoorLock, TrainClickety,
    RailVoiceApproach, RailVoiceBoarding, RailVoiceDoorClosing,
    TrafficBed, CarIdle, CarPass1, CarPass2, CarPassFast, CarHorn, CarHornDouble,
    SelectResidential, SelectCommercial, SelectIndustrial, SelectCivic, SelectStation, SelectPark,
};

struct AudioWorldPosition { float x = 0.0F; float y = 0.0F; float z = 0.0F; };

struct AudioEvent {
    AudioEventType type = AudioEventType::UiConfirm;
    AudioCategory category = AudioCategory::UI;
    AudioPriority priority = AudioPriority::Normal;
    float gain = 1.0F;
    float pitch = 1.0F;
    bool spatial = false;
    std::optional<AudioWorldPosition> world_position;
    std::uint64_t source_tick = 0;
    std::uint64_t deduplication_key = 0;
};

[[nodiscard]] AudioEvent make_audio_event(AudioEventType type, std::uint64_t source_tick = 0) noexcept;

class AudioEventQueue {
public:
    explicit AudioEventQueue(std::size_t capacity = 256U);
    bool push(AudioEvent event);
    [[nodiscard]] std::vector<AudioEvent> consume();
    [[nodiscard]] std::size_t size() const noexcept { return events_.size(); }
    [[nodiscard]] bool empty() const noexcept { return events_.empty(); }
    [[nodiscard]] std::size_t capacity() const noexcept { return capacity_; }
    [[nodiscard]] std::size_t dropped_events() const noexcept { return dropped_events_; }
private:
    std::size_t capacity_ = 256U;
    std::size_t dropped_events_ = 0U;
    std::vector<AudioEvent> events_;
};

struct AudioPlaybackRequest {
    AudioAssetId asset = AudioAssetId::None;
    AudioEvent event{};
    float effective_gain = 1.0F;
};

struct MusicTransition { std::uint32_t fade_out_ms = 800; std::uint32_t fade_in_ms = 1200; bool crossfade = true; float gain = 1.0F; };
struct AmbientMix { float density = 0.0F; float industrial = 0.0F; float waterfront = 0.0F; float rail = 0.0F; float traffic = 0.0F; };

class IAudioBackend {
public:
    virtual ~IAudioBackend() = default;
    virtual bool play(const AudioPlaybackRequest& request, std::string* error = nullptr) = 0;
    virtual bool transition_music(AudioAssetId asset, const MusicTransition& transition, std::string* error = nullptr) = 0;
    virtual void set_ambient_mix(const AmbientMix& mix) noexcept = 0;
    virtual void set_settings(const AudioSettings&) noexcept {}
    virtual void set_music_gain(float) noexcept {}
    virtual void set_music_paused(bool) noexcept {}
    [[nodiscard]] virtual std::size_t active_voice_count() const noexcept = 0;
    [[nodiscard]] virtual std::size_t active_voice_count(AudioAssetId asset) const noexcept = 0;
};

class NullAudioBackend final : public IAudioBackend {
public:
    bool play(const AudioPlaybackRequest&, std::string* = nullptr) override { return true; }
    bool transition_music(AudioAssetId, const MusicTransition&, std::string* = nullptr) override { return true; }
    void set_ambient_mix(const AmbientMix&) noexcept override {}
    [[nodiscard]] std::size_t active_voice_count() const noexcept override { return 0; }
    [[nodiscard]] std::size_t active_voice_count(AudioAssetId) const noexcept override { return 0; }
};

class AudioRuntimeBackend final : public IAudioBackend {
public:
    explicit AudioRuntimeBackend(AudioRuntime& runtime) noexcept : runtime_(runtime) {}
    bool play(const AudioPlaybackRequest& request, std::string* error = nullptr) override;
    bool transition_music(AudioAssetId asset, const MusicTransition& transition, std::string* error = nullptr) override;
    void set_ambient_mix(const AmbientMix& mix) noexcept override { ambient_ = mix; }
    [[nodiscard]] std::size_t active_voice_count() const noexcept override;
    [[nodiscard]] std::size_t active_voice_count(AudioAssetId asset) const noexcept override;
private:
    AudioRuntime& runtime_;
    AmbientMix ambient_{};
    AudioEmitterId music_emitter_ = 0;
};

class AudioAssetCatalog {
public:
    void map(AudioEventType event, AudioAssetId asset) noexcept;
    void map(MusicState state, AudioAssetId asset) noexcept;
    [[nodiscard]] AudioAssetId resolve(AudioEventType event) const noexcept;
    [[nodiscard]] AudioAssetId resolve(MusicState state) const noexcept;
    [[nodiscard]] static AudioAssetCatalog semantic_defaults() noexcept;
private:
    std::unordered_map<AudioEventType, AudioAssetId> event_assets_;
    std::unordered_map<MusicState, AudioAssetId> music_assets_;
};

struct AudioSuppressionPolicy { std::uint64_t cooldown_ticks = 0; std::size_t max_simultaneous = 8; };

struct AudioDiagnostics {
    std::optional<AudioEvent> last_event;
    std::size_t queued_events = 0;
    std::size_t active_voice_count = 0;
    std::size_t played_events = 0;
    std::size_t suppressed_events = 0;
    std::size_t queue_dropped_events = 0;
    std::size_t missing_assets = 0;
    MusicState music_state = MusicState::MainMenu;
    float master_volume = 1.0F;
};

class AudioSystem {
public:
    explicit AudioSystem(IAudioBackend& backend, AudioAssetCatalog catalog = AudioAssetCatalog::semantic_defaults());
    bool emit(AudioEvent event) { return queue_.push(std::move(event)); }
    // Product-facing update: advances one presentation frame, independent of
    // simulation pause and speed. The explicit-tick overload remains for
    // deterministic tools and tests.
    void update();
    void update(std::uint64_t presentation_tick);
    void set_settings(AudioSettings settings) noexcept;
    [[nodiscard]] const AudioSettings& settings() const noexcept { return settings_; }
    void set_suppression_policy(AudioEventType type, AudioSuppressionPolicy policy) noexcept;
    bool transition_music(MusicState state, MusicTransition transition = {});
    void set_music_paused(bool paused) noexcept { music_paused_ = paused; backend_.set_music_paused(paused); }
    [[nodiscard]] bool music_paused() const noexcept { return music_paused_; }
    void set_ambient_mix(AmbientMix mix) noexcept;
    [[nodiscard]] AudioEventQueue& queue() noexcept { return queue_; }
    [[nodiscard]] const AudioDiagnostics& diagnostics() const noexcept { return diagnostics_; }
private:
    [[nodiscard]] AudioSuppressionPolicy policy_for(AudioEventType type) const noexcept;
    [[nodiscard]] float category_gain(AudioCategory category) const noexcept;
    IAudioBackend& backend_;
    AudioAssetCatalog catalog_;
    AudioEventQueue queue_;
    AudioSettings settings_{};
    AudioDiagnostics diagnostics_{};
    std::unordered_map<AudioEventType, AudioSuppressionPolicy> policies_;
    struct CooldownEntry { std::uint64_t tick = 0; std::uint64_t duration = 0; };
    std::unordered_map<std::uint64_t, CooldownEntry> last_played_ticks_;
    std::uint64_t next_presentation_frame_ = 0U;
    struct PendingMusicTransition {
        MusicState state = MusicState::MainMenu;
        MusicTransition transition{};
    };
    std::optional<PendingMusicTransition> pending_music_transition_;
    float music_transition_gain_ = 1.0F;
    bool music_paused_ = false;
};

enum class PlayerAudioAction : std::uint8_t { Road, Rail, Civic, Utility, Demolition, Other };
enum class AudioNotificationSeverity : std::uint8_t { Info, Warning, Critical };
struct AudioNotification { std::string_view key; AudioNotificationSeverity severity = AudioNotificationSeverity::Info; };

class AudioPresentationBridge {
public:
    explicit AudioPresentationBridge(AudioSystem& system) noexcept : system_(system) {}
    void command_succeeded(PlayerAudioAction action, std::uint64_t tick, std::optional<AudioWorldPosition> position = {});
    void command_failed(PlayerAudioAction action, std::uint64_t tick) noexcept;
    void update_notifications(std::span<const AudioNotification> notifications, std::uint64_t tick);
    void update_milestones(std::uint64_t achieved_mask, std::uint64_t tick);
    void update_rail_service_count(std::size_t count, std::uint64_t tick);
    void reset_presentation_tracking(std::uint64_t achieved_milestones = 0, std::size_t rail_service_count = 0) noexcept;
private:
    AudioSystem& system_;
    std::unordered_map<std::string, AudioNotificationSeverity> active_notifications_;
    std::uint64_t seen_milestones_ = 0;
    std::size_t rail_service_count_ = 0;
};

struct AudioDirectorInput {
    bool main_menu = false;
    bool paused = false;
    std::uint64_t population = 0;
    double fiscal_stress = 0.0;
    bool crisis = false;
};

class AudioDirector {
public:
    explicit AudioDirector(AudioSystem& system, std::uint64_t minimum_hold_ticks = 128) noexcept;
    bool update(const AudioDirectorInput& input, std::uint64_t presentation_tick);
    [[nodiscard]] MusicState state() const noexcept { return state_; }
private:
    [[nodiscard]] MusicState choose(const AudioDirectorInput& input) const noexcept;
    AudioSystem& system_;
    MusicState state_ = MusicState::MainMenu;
    std::uint64_t minimum_hold_ticks_ = 128;
    std::uint64_t last_transition_tick_ = 0;
    bool initialized_ = false;
};

bool register_default_builtin_audio_assets(AudioRuntime& runtime, std::string* error = nullptr);
bool register_shipped_audio_assets(AudioRuntime& runtime,
    const std::filesystem::path& asset_root, std::string* error = nullptr);

} // namespace metroplex::audio
