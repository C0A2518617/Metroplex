#include "engine/audio/audio_runtime.h"
#include "engine/audio/audio_system.h"
#include "engine/platform/windows/xaudio2_backend.h"

#include <array>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <thread>

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: metroplex_audio_probe <asset-root>\n";
        return 2;
    }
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
