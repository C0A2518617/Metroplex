#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

namespace metroplex::shipping {

enum class GraphicsPreset : std::uint8_t { Low, Medium, High, Cinematic };

[[nodiscard]] constexpr const char* graphics_preset_name(GraphicsPreset preset) noexcept {
    switch (preset) {
    case GraphicsPreset::Low: return "Low";
    case GraphicsPreset::Medium: return "Medium";
    case GraphicsPreset::High: return "High";
    case GraphicsPreset::Cinematic: return "Cinematic";
    }
    return "Medium";
}

struct SettingsState {
    std::uint32_t width = 1280;
    std::uint32_t height = 720;
    bool fullscreen = false;
    bool vsync = true;
    std::uint32_t frame_rate_limit = 60;
    GraphicsPreset graphics = GraphicsPreset::Medium;
    bool cinematic_lens = false;
    float pan_speed = 1.0F;
    bool camera_distance_limit = true;
    float zoom_speed = 1.0F;
    bool edge_scroll = false;
    bool performance_overlay = false;
    // Player multiplier for info-view overlays: the colour and how far the
    // city fades behind it. 1 keeps each view's own designed strength.
    float info_overlay_opacity = 1.0F;
    float master_volume = 1.0F;
    float ui_volume = 1.0F;
    float effects_volume = 1.0F;
    float ambient_volume = 0.8F;
    float music_volume = 0.6F;
    bool muted = false;
    bool music_automatic = true;
    bool music_paused = false;
    std::uint32_t music_track = 0;
    bool tutorial_hints = true;
    std::uint32_t autosave_interval_seconds = 120;
    // Persisted independently from the web UI so language survives a full
    // process restart and does not depend on WebView localStorage.
    std::string language = "ja";

    [[nodiscard]] bool valid() const noexcept;
};

[[nodiscard]] SettingsState default_settings() noexcept;
bool save_settings(const std::filesystem::path& path, const SettingsState& settings, std::string* error = nullptr);
bool load_settings(const std::filesystem::path& path, SettingsState& settings, std::string* error = nullptr);

} // namespace metroplex::shipping
