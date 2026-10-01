#include "engine/audio/music_player.h"
#include "engine/ui/web_message_contract.h"
#include "engine/shipping/settings.h"
#include <iostream>
#include <stdexcept>

namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
struct Backend final : metroplex::audio::IAudioBackend {
    bool paused = false;
    unsigned transitions = 0;
    metroplex::audio::AudioAssetId asset{};
    bool play(const metroplex::audio::AudioPlaybackRequest&, std::string*) override { return true; }
    bool transition_music(metroplex::audio::AudioAssetId selected,
        const metroplex::audio::MusicTransition&, std::string*) override {
        asset = selected; ++transitions; paused = false; return true;
    }
    void set_music_paused(bool value) noexcept override { paused = value; }
    void set_ambient_mix(const metroplex::audio::AmbientMix&) noexcept override {}
    std::size_t active_voice_count() const noexcept override { return 0; }
    std::size_t active_voice_count(metroplex::audio::AudioAssetId) const noexcept override { return 0; }
};
}
int main() {
    using namespace metroplex;
    try {
        Backend backend; audio::AudioSystem system(backend); audio::MusicPlayer player(system);
        check(player.is_automatic(), "default music should follow city");
        check(!player.select(99) && player.is_automatic(), "invalid selection changed mode");
        check(player.select(0) && !player.is_automatic(), "manual selection failed");
        check(player.next(-1) && system.diagnostics().music_state == audio::MusicState::Crisis, "previous did not wrap");
        system.set_music_paused(true);
        check(player.next(1) && backend.paused, "changing track resumed a paused player");
        auto settings = system.settings(); settings.muted = true; system.set_settings(settings);
        const auto transitions = backend.transitions;
        check(player.select(3) && backend.transitions == transitions, "muted selection started a voice");
        settings.muted = false; system.set_settings(settings);
        check(backend.transitions == transitions + 1 && backend.paused, "unmute lost selection/pause state");
        system.set_music_paused(false); check(!backend.paused, "resume did not reach backend");
        player.automatic(); check(player.is_automatic(), "automatic selection not restored");
        auto saved_settings = shipping::default_settings();
        saved_settings.music_automatic = false;
        saved_settings.music_paused = true;
        saved_settings.music_track = 5;
        const auto settings_path = std::filesystem::temp_directory_path() / "metroplex-music-player-test.ini";
        check(shipping::save_settings(settings_path, saved_settings), "music preferences could not be saved");
        shipping::SettingsState restored_settings;
        check(shipping::load_settings(settings_path, restored_settings), "music preferences could not be restored");
        check(!restored_settings.music_automatic && restored_settings.music_paused && restored_settings.music_track == 5,
            "music preferences changed during save and load");
        std::filesystem::remove(settings_path);
        saved_settings.music_track = 6;
        check(!saved_settings.valid(), "unknown saved music track accepted");
        check(ui::validate_web_message(R"({"type":"musicPlayer","action":"select","track":5})").accepted, "music boundary rejected valid track");
        check(!ui::validate_web_message(R"({"type":"musicPlayer","action":"select","track":1.5})").accepted, "fractional track accepted");
        check(!ui::validate_web_message(R"({"type":"musicPlayer","action":"select"})").accepted, "missing track accepted");
        check(ui::validate_web_message(R"({"type":"zoneAuto","preset":"RCO","roadside":true})").accepted, "Auto zone rejected");
        check(!ui::validate_web_message(R"({"type":"zoneAuto","preset":"invalid","roadside":true})").accepted, "invalid Auto zone accepted");
        check(ui::validate_web_message(R"({"type":"financeDebt","action":"restructure","haircut":0.2,"termYears":5})").accepted, "restructuring rejected");
        check(!ui::validate_web_message(R"({"type":"financeDebt","action":"restructure","haircut":0.9,"termYears":5})").accepted, "unbounded debt relief accepted");
        std::cout << "Music player, pause, mute and new gameplay command boundaries passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
