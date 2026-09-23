#include "engine/audio/audio_runtime.h"
#include "engine/audio/audio_system.h"
#include "engine/platform/windows/xaudio2_backend.h"

#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <vector>

namespace {
class RecordingBackend final : public metroplex::audio::IAudioBackend {
public:
    bool play(const metroplex::audio::AudioPlaybackRequest& request,
        std::string* = nullptr) override {
        if (fail_next_play) { fail_next_play = false; return false; }
        plays.push_back(request);
        return true;
    }
    bool transition_music(metroplex::audio::AudioAssetId asset,
        const metroplex::audio::MusicTransition& transition, std::string* = nullptr) override {
        if (throw_next_music) {
            throw_next_music = false;
            throw std::runtime_error{"injected music transition failure"};
        }
        music.push_back(asset);
        music_transitions.push_back(transition);
        return true;
    }
    void set_ambient_mix(const metroplex::audio::AmbientMix&) noexcept override {}
    std::size_t active_voice_count() const noexcept override { return 0U; }
    std::size_t active_voice_count(metroplex::audio::AudioAssetId) const noexcept override {
        return 0U;
    }
    std::vector<metroplex::audio::AudioPlaybackRequest> plays;
    std::vector<metroplex::audio::AudioAssetId> music;
    std::vector<metroplex::audio::MusicTransition> music_transitions;
    bool fail_next_play = false;
    bool throw_next_music = false;
};

int run_audio_contracts() {
    RecordingBackend recording;
    metroplex::audio::AudioSystem transition_test(recording);
    transition_test.set_settings({0.5F, 1, 1, 1, 0.4F, true});
    if (!transition_test.transition_music(metroplex::audio::MusicState::CalmCity,
            {300U, 500U, false, 0.25F}) ||
            !transition_test.transition_music(metroplex::audio::MusicState::Stress,
            {700U, 900U, true, 0.75F}) ||
            !recording.music.empty()) {
        std::cerr << "muted music transition was not deferred\n";
        return 9;
    }
    transition_test.set_settings({0.5F, 1, 1, 1, 0.4F, false});
    if (recording.music.size() != 1U ||
            recording.music.front() != metroplex::audio::AudioAssetId::MusicStress ||
            recording.music_transitions.front().fade_out_ms != 700U ||
            recording.music_transitions.front().fade_in_ms != 900U ||
            !recording.music_transitions.front().crossfade ||
            std::abs(recording.music_transitions.front().gain - 0.15F) > 0.00001F) {
        std::cerr << "unmute did not restore the final deferred music transition\n";
        return 10;
    }
    transition_test.set_suppression_policy(
        metroplex::audio::AudioEventType::NotificationWarning, {20U, 1U});
    transition_test.set_settings({1, 1, 1, 1, 1, true});
    transition_test.emit(metroplex::audio::make_audio_event(
        metroplex::audio::AudioEventType::NotificationWarning, 100U));
    transition_test.update(100U);
    transition_test.set_settings({1, 1, 1, 1, 1, false});
    recording.fail_next_play = true;
    transition_test.emit(metroplex::audio::make_audio_event(
        metroplex::audio::AudioEventType::NotificationWarning, 101U));
    transition_test.update(101U);
    transition_test.emit(metroplex::audio::make_audio_event(
        metroplex::audio::AudioEventType::NotificationWarning, 102U));
    transition_test.update(102U);
    if (recording.plays.size() != 1U) {
        std::cerr << "muted or failed event incorrectly consumed its cooldown\n";
        return 11;
    }

    // Product audio advances on presentation frames rather than simulation
    // ticks. A paused tick and a fast-forwarded source tick must therefore
    // share the same real interaction cooldown.
    RecordingBackend cadence_recording;
    metroplex::audio::AudioSystem cadence(cadence_recording);
    cadence.set_suppression_policy(
        metroplex::audio::AudioEventType::UiCancel, {3U, 1U});
    metroplex::audio::AudioPresentationBridge cadence_bridge(cadence);
    cadence_bridge.command_failed(metroplex::audio::PlayerAudioAction::Road, 40U);
    cadence.update();
    cadence_bridge.command_failed(metroplex::audio::PlayerAudioAction::Rail, 40U);
    cadence.update();
    cadence_bridge.command_failed(metroplex::audio::PlayerAudioAction::Civic, 4'000U);
    cadence.update();
    if (cadence_recording.plays.size() != 1U) {
        std::cerr << "simulation tick changed presentation-frame cooldown\n";
        return 13;
    }
    cadence_bridge.command_failed(metroplex::audio::PlayerAudioAction::Utility, 4'000U);
    cadence.update();
    if (cadence_recording.plays.size() != 2U ||
            cadence_recording.plays.back().event.type !=
                metroplex::audio::AudioEventType::UiCancel) {
        std::cerr << "failure cue did not recover after presentation cooldown\n";
        return 14;
    }

    // The noexcept settings boundary must retain a pending request even when
    // an injected backend exception prevents the first unmute from playing it.
    transition_test.set_settings({0.5F, 1, 1, 1, 0.4F, true});
    transition_test.transition_music(metroplex::audio::MusicState::Crisis,
        {1100U, 1300U, false, 0.5F});
    recording.throw_next_music = true;
    transition_test.set_settings({0.5F, 1, 1, 1, 0.4F, false});
    const auto music_after_exception = recording.music.size();
    transition_test.set_settings({0.5F, 1, 1, 1, 0.4F, true});
    transition_test.set_settings({0.5F, 1, 1, 1, 0.4F, false});
    if (recording.music.size() != music_after_exception + 1U ||
            recording.music.back() != metroplex::audio::AudioAssetId::MusicCrisis ||
            recording.music_transitions.back().fade_out_ms != 1100U ||
            recording.music_transitions.back().fade_in_ms != 1300U ||
            recording.music_transitions.back().crossfade ||
            std::abs(recording.music_transitions.back().gain - 0.1F) > 0.00001F) {
        std::cerr << "backend exception lost the pending music transition\n";
        return 12;
    }
    return 0;
}
}

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view{argv[1]} == "--contracts-only")
        return run_audio_contracts();
    if (argc != 2) {
        std::cerr << "usage: metroplex_audio_probe <asset-root> | --contracts-only\n";
        return 2;
    }
    if (const auto contract_result = run_audio_contracts(); contract_result != 0)
        return contract_result;
    metroplex::audio::AudioRuntime runtime;
    std::string error;
    if (!metroplex::audio::register_shipped_audio_assets(runtime,
            std::filesystem::path{argv[1]}, &error)) {
        std::cerr << error << '\n';
        return 3;
    }
    metroplex::audio::XAudio2Backend backend(runtime);
    if (!backend.ready()) {
        std::cerr << backend.initialization_error() << '\n';
        return 4;
    }
    metroplex::audio::AudioSystem system(backend);
    system.set_settings({1.0F, 0.5F, 0.5F, 0.45F, 0.0F, false});
    backend.update_listener(0.0F, 2.0F, -4.0F, 0.0F, 1.0F / 60.0F);
    system.emit(metroplex::audio::make_audio_event(
        metroplex::audio::AudioEventType::UiConfirm, 0U));
    system.update(0U);
    for (const auto type : {metroplex::audio::AudioEventType::RoadBuilt,
             metroplex::audio::AudioEventType::RailBuilt, metroplex::audio::AudioEventType::CivicBuilt,
             metroplex::audio::AudioEventType::UtilityBuilt, metroplex::audio::AudioEventType::Demolition}) {
        metroplex::audio::AudioPlaybackRequest request{};
        request.asset = metroplex::audio::AudioAssetCatalog::semantic_defaults().resolve(type);
        request.event = metroplex::audio::make_audio_event(type);
        request.effective_gain = 0.1F;
        if (request.event.spatial || !backend.play(request, &error) ||
            backend.active_voice_count(request.asset) == 0U) {
            std::cerr << "construction/demolition feedback failed: " << error << '\n';
            return 7;
        }
    }
    constexpr std::array ambient_assets{
        metroplex::audio::AudioAssetId::AmbientResidential,
        metroplex::audio::AudioAssetId::AmbientCityRoad,
        metroplex::audio::AudioAssetId::AmbientMetropolis,
        metroplex::audio::AudioAssetId::AmbientIndustrial,
        metroplex::audio::AudioAssetId::AmbientWaterfront,
        metroplex::audio::AudioAssetId::AmbientRailStation};
    for (const auto asset : ambient_assets) {
        metroplex::audio::AudioPlaybackRequest ambient_request{};
        ambient_request.asset = asset;
        ambient_request.event.category = metroplex::audio::AudioCategory::Ambient;
        ambient_request.effective_gain = 0.1F;
        if (!backend.play(ambient_request, &error)) {
            std::cerr << "ambient playback failed for asset " << static_cast<int>(asset)
                      << ": " << error << '\n';
            return 5;
        }
    }
    system.set_ambient_mix({0.5F, 0.25F, 0.25F, 0.25F});
    const metroplex::audio::TrainMotorEmitter train{1U, {0.0F, 0.0F, 6.0F},
        0.0F, 18.0F, 33.3333F, 6U, false, false};
    backend.update_train_motors(std::span{&train, std::size_t{1U}}, 0.05F);
    const metroplex::audio::LevelCrossingAudioEmitter crossing{
        1U, {0.0F, 0.0F, 24.0F}, true};
    backend.update_level_crossings(std::span{&crossing, std::size_t{1U}});
    if (backend.active_voice_count(metroplex::audio::AudioAssetId::LevelCrossing) != 1U) {
        std::cerr << "level-crossing loop did not start\n";
        return 6;
    }
    const auto voices = backend.active_voice_count();
    std::this_thread::sleep_for(std::chrono::milliseconds{250});
    std::cout << "audio_ready=true active_voices=" << voices << '\n';
    return voices >= 12U ? 0 : 7;
}
