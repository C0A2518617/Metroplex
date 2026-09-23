#include "engine/audio/audio_system.h"
#include "engine/ui/notification_center.h"

#include <algorithm>
#include <array>
#include <iostream>
#include <string>
#include <vector>

namespace {

#define CHECK(expression) do { if (!(expression)) { \
    std::cerr << "interaction experience check failed: " << #expression << '\n'; return 1; \
} } while (false)

class RecordingAudioBackend final : public metroplex::audio::IAudioBackend {
public:
    bool play(const metroplex::audio::AudioPlaybackRequest& request,
        std::string* = nullptr) override {
        requests.push_back(request);
        return true;
    }
    bool transition_music(metroplex::audio::AudioAssetId,
        const metroplex::audio::MusicTransition&, std::string* = nullptr) override {
        return true;
    }
    void set_ambient_mix(const metroplex::audio::AmbientMix&) noexcept override {}
    [[nodiscard]] std::size_t active_voice_count() const noexcept override { return 0U; }
    [[nodiscard]] std::size_t active_voice_count(
        metroplex::audio::AudioAssetId) const noexcept override { return 0U; }

    std::vector<metroplex::audio::AudioPlaybackRequest> requests;
};

const metroplex::ui::AdvisorNotification* find_key(
    const metroplex::ui::NotificationCenter& center, const std::string& key) {
    const auto found = std::find_if(center.history().begin(), center.history().end(),
        [&key](const auto& notification) { return notification.signal.key == key; });
    return found == center.history().end() ? nullptr : &*found;
}

} // namespace

int main() {
    using namespace metroplex;
    using namespace metroplex::ui;

    const NotificationTarget traffic_target{.data_view = DataMetric::Congestion};
    NotificationSignal congestion{"traffic.congestion", NotificationCategory::Traffic,
        NotificationSeverity::Warning, "Congestion", "Road demand exceeds capacity",
        "Add capacity or open transit", traffic_target};
    NotificationCenter lifecycle(16U, 4U, 8U);

    auto metrics = lifecycle.evaluate(1U, std::span<const NotificationSignal>{&congestion, 1U});
    CHECK(metrics.created == 1U && lifecycle.history().size() == 1U);
    const auto incident_id = lifecycle.history().front().id;
    CHECK(lifecycle.acknowledge(incident_id));

    // Acknowledgement hides the current incident but does not start a timer
    // that creates duplicates while the same problem remains unresolved.
    metrics = lifecycle.evaluate(2U, std::span<const NotificationSignal>{&congestion, 1U});
    CHECK(metrics.updated == 1U && metrics.created == 0U &&
        lifecycle.history().size() == 1U);
    metrics = lifecycle.evaluate(200U, std::span<const NotificationSignal>{&congestion, 1U});
    CHECK(metrics.updated == 1U && metrics.created == 0U &&
        lifecycle.find(incident_id)->state == NotificationState::Acknowledged);

    // Severity reductions update the live record. A later worsening is a new
    // fact, so it reactivates the same row instead of appending a duplicate.
    congestion.severity = NotificationSeverity::Notice;
    metrics = lifecycle.evaluate(201U, std::span<const NotificationSignal>{&congestion, 1U});
    CHECK(metrics.updated == 1U &&
        lifecycle.find(incident_id)->signal.severity == NotificationSeverity::Notice &&
        lifecycle.find(incident_id)->state == NotificationState::Acknowledged);
    congestion.severity = NotificationSeverity::Critical;
    congestion.problem = "Gridlock";
    metrics = lifecycle.evaluate(202U, std::span<const NotificationSignal>{&congestion, 1U});
    CHECK(metrics.updated == 1U && lifecycle.history().size() == 1U);
    CHECK(lifecycle.find(incident_id)->state == NotificationState::Active &&
        lifecycle.find(incident_id)->escalated &&
        lifecycle.find(incident_id)->signal.problem == "Gridlock");

    metrics = lifecycle.evaluate(203U, {});
    CHECK(metrics.resolved == 1U &&
        lifecycle.find(incident_id)->state == NotificationState::Resolved);
    metrics = lifecycle.evaluate(210U, std::span<const NotificationSignal>{&congestion, 1U});
    CHECK(metrics.suppressed == 1U && lifecycle.history().size() == 1U);
    metrics = lifecycle.evaluate(219U, std::span<const NotificationSignal>{&congestion, 1U});
    CHECK(metrics.created == 1U && lifecycle.history().size() == 2U &&
        lifecycle.history().back().id != incident_id);
    congestion.severity = NotificationSeverity::Info;
    metrics = lifecycle.evaluate(220U, std::span<const NotificationSignal>{&congestion, 1U});
    CHECK(metrics.updated == 1U && lifecycle.history().back().state ==
        NotificationState::Active && lifecycle.history().back().signal.severity ==
        NotificationSeverity::Info);

    // History pressure removes low-priority active information before an
    // actionable warning or critical incident, even when the latter is older.
    NotificationCenter bounded(0U, 4U, 4U);
    const NotificationTarget general_target{};
    std::array<NotificationSignal, 6U> pressure{{
        {"critical", NotificationCategory::Utilities, NotificationSeverity::Critical,
            "Power failure", "No supply", "Restore generation", general_target},
        {"warning", NotificationCategory::Finance, NotificationSeverity::Warning,
            "Deficit", "Costs exceed revenue", "Review the budget", general_target},
        {"info.1", NotificationCategory::General, NotificationSeverity::Info,
            "Info 1", "", "", general_target},
        {"info.2", NotificationCategory::General, NotificationSeverity::Info,
            "Info 2", "", "", general_target},
        {"info.3", NotificationCategory::General, NotificationSeverity::Info,
            "Info 3", "", "", general_target},
        {"info.4", NotificationCategory::General, NotificationSeverity::Info,
            "Info 4", "", "", general_target},
    }};
    metrics = bounded.evaluate(1U, pressure);
    CHECK(metrics.created == pressure.size() && bounded.history().size() == 4U);
    CHECK(find_key(bounded, "critical") != nullptr &&
        find_key(bounded, "warning") != nullptr);
    CHECK(find_key(bounded, "critical")->state == NotificationState::Active &&
        find_key(bounded, "warning")->state == NotificationState::Active);

    using namespace metroplex::audio;
    RecordingAudioBackend backend;
    AudioSystem audio(backend);
    AudioPresentationBridge bridge(audio);

    bridge.command_succeeded(PlayerAudioAction::Road, 50U);
    audio.update();
    CHECK(backend.requests.size() == 1U);
    CHECK(backend.requests.back().event.type == AudioEventType::RoadBuilt &&
        backend.requests.back().event.category == AudioCategory::Construction &&
        !backend.requests.back().event.spatial);

    bridge.command_failed(PlayerAudioAction::Road, 50U);
    audio.update();
    CHECK(backend.requests.size() == 2U &&
        backend.requests.back().event.type == AudioEventType::UiCancel &&
        backend.requests.back().event.category == AudioCategory::UI);
    bridge.command_failed(PlayerAudioAction::Rail, 5'000U);
    audio.update();
    CHECK(backend.requests.size() == 2U);
    for (int frame = 0; frame < 8; ++frame) audio.update();
    bridge.command_failed(PlayerAudioAction::Civic, 5'000U);
    audio.update();
    CHECK(backend.requests.size() == 3U);

    // Cooldown advances in presentation frames. Large or frozen simulation
    // source ticks therefore cannot make repeated sounds fire sooner.
    audio.set_suppression_policy(AudioEventType::NotificationWarning, {3U, 1U});
    auto warning_sound = make_audio_event(AudioEventType::NotificationWarning, 7U);
    warning_sound.deduplication_key = 77U;
    audio.emit(warning_sound);
    audio.update();
    const auto after_warning = backend.requests.size();
    warning_sound.source_tick = 9'000'000U;
    audio.emit(warning_sound);
    audio.update();
    CHECK(backend.requests.size() == after_warning);
    audio.update();
    audio.update();
    audio.emit(warning_sound);
    audio.update();
    CHECK(backend.requests.size() == after_warning + 1U);

    const std::array<AudioNotification, 1U> critical{{
        {"utility.power", AudioNotificationSeverity::Critical}}};
    bridge.update_notifications(critical, 8U);
    audio.update();
    CHECK(backend.requests.back().event.type == AudioEventType::NotificationCritical &&
        backend.requests.back().event.category == AudioCategory::Notification &&
        backend.requests.back().event.priority == AudioPriority::Critical);
    const auto after_critical = backend.requests.size();
    bridge.update_notifications(critical, 9U);
    audio.update();
    CHECK(backend.requests.size() == after_critical);

    return 0;
}
