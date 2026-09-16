#include "engine/shipping/settings.h"
#include "engine/core/atomic_file.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <string_view>

namespace metroplex::shipping {
namespace {
bool fail(std::string* error, const char* message) { if (error != nullptr) *error = message; return false; }
bool finite(float value) noexcept { return std::isfinite(value); }
bool parse_bool(std::string_view value, bool& target) { if (value == "1" || value == "true") target = true; else if (value == "0" || value == "false") target = false; else return false; return true; }
}

bool SettingsState::valid() const noexcept {
    return width >= 640U && height >= 360U && width <= 7680U && height <= 4320U &&
        frame_rate_limit >= 30U && frame_rate_limit <= 240U &&
        static_cast<std::uint8_t>(graphics) <= static_cast<std::uint8_t>(GraphicsPreset::Cinematic) &&
        finite(pan_speed) && finite(zoom_speed) && pan_speed >= 0.35F && pan_speed <= 2.5F &&
        zoom_speed >= 0.35F && zoom_speed <= 2.5F &&
        finite(master_volume) && finite(ui_volume) && finite(effects_volume) && finite(ambient_volume) && finite(music_volume) &&
        master_volume >= 0.0F && master_volume <= 1.0F && ui_volume >= 0.0F && ui_volume <= 1.0F && effects_volume >= 0.0F && effects_volume <= 1.0F && ambient_volume >= 0.0F && ambient_volume <= 1.0F && music_volume >= 0.0F && music_volume <= 1.0F &&
        (autosave_interval_seconds == 0U ||
            (autosave_interval_seconds >= 15U && autosave_interval_seconds <= 3600U));
}

SettingsState default_settings() noexcept { return {}; }

bool save_settings(const std::filesystem::path& path, const SettingsState& settings, std::string* error) {
    if (!settings.valid()) return fail(error, "invalid settings");
    std::error_code directory_error; if (!path.parent_path().empty()) std::filesystem::create_directories(path.parent_path(), directory_error);
    if (directory_error) return fail(error, "cannot create settings directory");
    const auto temp = path.string() + ".tmp";
    std::ofstream out(temp, std::ios::trunc);
    if (!out) return fail(error, "cannot open settings temp file");
    out << "version=1\nwidth=" << settings.width << "\nheight=" << settings.height << "\nfullscreen=" << settings.fullscreen << "\nvsync=" << settings.vsync << "\nframe_rate_limit=" << settings.frame_rate_limit << "\ngraphics=" << static_cast<int>(settings.graphics) << "\npan_speed=" << settings.pan_speed << "\nzoom_speed=" << settings.zoom_speed << "\nedge_scroll=" << settings.edge_scroll << "\nperformance_overlay=" << settings.performance_overlay << "\nmaster_volume=" << settings.master_volume << "\nui_volume=" << settings.ui_volume << "\neffects_volume=" << settings.effects_volume << "\nambient_volume=" << settings.ambient_volume << "\nmusic_volume=" << settings.music_volume << "\nmuted=" << settings.muted << "\ntutorial_hints=" << settings.tutorial_hints << "\nautosave_interval_seconds=" << settings.autosave_interval_seconds << "\n";
    out << "cinematic_lens=" << settings.cinematic_lens << '\n';
    out.flush(); if (!out) { std::filesystem::remove(temp); return fail(error, "cannot write settings"); }
    out.close();
    return core::replace_file_atomically(temp, path, error);
}

bool load_settings(const std::filesystem::path& path, SettingsState& settings, std::string* error) {
    std::ifstream in(path);
    if (!in) { settings = default_settings(); return true; }
    const auto invalid = [&settings, error](const char* message) {
        settings = default_settings();
        return fail(error, message);
    };
    SettingsState loaded = default_settings(); std::string line;
    while (std::getline(in, line)) {
        const auto separator = line.find('='); if (separator == std::string::npos) continue;
        const auto key = std::string_view(line).substr(0U, separator); const auto value = std::string_view(line).substr(separator + 1U);
        try {
            if (key == "width") loaded.width = static_cast<std::uint32_t>(std::stoul(std::string(value)));
            else if (key == "height") loaded.height = static_cast<std::uint32_t>(std::stoul(std::string(value)));
            else if (key == "fullscreen") { if (!parse_bool(value, loaded.fullscreen)) return invalid("invalid settings boolean"); }
            else if (key == "vsync") { if (!parse_bool(value, loaded.vsync)) return invalid("invalid settings boolean"); }
            else if (key == "frame_rate_limit") loaded.frame_rate_limit = static_cast<std::uint32_t>(std::stoul(std::string(value)));
            else if (key == "graphics") loaded.graphics = static_cast<GraphicsPreset>(std::stoul(std::string(value)));
            else if (key == "pan_speed") loaded.pan_speed = std::stof(std::string(value));
            else if (key == "zoom_speed") loaded.zoom_speed = std::stof(std::string(value));
            else if (key == "edge_scroll") { if (!parse_bool(value, loaded.edge_scroll)) return invalid("invalid settings boolean"); }
            else if (key == "cinematic_lens") { if (!parse_bool(value, loaded.cinematic_lens)) return invalid("invalid settings boolean"); }
            else if (key == "performance_overlay") { if (!parse_bool(value, loaded.performance_overlay)) return invalid("invalid settings boolean"); }
            else if (key == "master_volume") loaded.master_volume = std::stof(std::string(value));
            else if (key == "ui_volume") loaded.ui_volume = std::stof(std::string(value));
            else if (key == "effects_volume") loaded.effects_volume = std::stof(std::string(value));
            else if (key == "ambient_volume") loaded.ambient_volume = std::stof(std::string(value));
            else if (key == "music_volume") loaded.music_volume = std::stof(std::string(value));
            else if (key == "muted") { if (!parse_bool(value, loaded.muted)) return invalid("invalid settings boolean"); }
            else if (key == "tutorial_hints") { if (!parse_bool(value, loaded.tutorial_hints)) return invalid("invalid settings boolean"); }
            else if (key == "autosave_interval_seconds") loaded.autosave_interval_seconds = static_cast<std::uint32_t>(std::stoul(std::string(value)));
        } catch (...) { return invalid("invalid settings value"); }
    }
    if (!loaded.valid()) return invalid("settings are out of range");
    settings = loaded; return true;
}
}
