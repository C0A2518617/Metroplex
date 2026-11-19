#include "engine/shipping/settings.h"
#include "engine/ui/locale_catalog.h"
#include "engine/core/atomic_file.h"
#include "engine/core/path_suffix.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>
#include <string_view>

#ifdef _WIN32
#include <Windows.h>
#endif

namespace metroplex::shipping {
namespace {
constexpr std::uint32_t current_settings_version = 2U;
bool fail(std::string* error, const char* message) { if (error != nullptr) *error = message; return false; }
bool finite(float value) noexcept { return std::isfinite(value); }
bool parse_bool(std::string_view value, bool& target) { if (value == "1" || value == "true") target = true; else if (value == "0" || value == "false") target = false; else return false; return true; }
bool parse_u32(std::string_view value, std::uint32_t& target) {
    try {
        std::size_t consumed = 0U;
        const auto parsed = std::stoull(std::string(value), &consumed);
        if (consumed != value.size() || parsed > std::numeric_limits<std::uint32_t>::max())
            return false;
        target = static_cast<std::uint32_t>(parsed);
        return true;
    } catch (...) { return false; }
}
bool parse_float(std::string_view value, float& target) {
    try {
        std::size_t consumed = 0U;
        const auto parsed = std::stof(std::string(value), &consumed);
        if (consumed != value.size()) return false;
        target = parsed;
        return true;
    } catch (...) { return false; }
}
}

bool SettingsState::valid() const noexcept {
    return width >= 640U && height >= 360U && width <= 7680U && height <= 4320U &&
        frame_rate_limit >= 30U && frame_rate_limit <= 240U &&
        static_cast<std::uint8_t>(graphics) <= static_cast<std::uint8_t>(GraphicsPreset::Cinematic) &&
        finite(pan_speed) && finite(zoom_speed) && pan_speed >= 0.35F && pan_speed <= 2.5F &&
        zoom_speed >= 0.35F && zoom_speed <= 2.5F &&
        finite(info_overlay_opacity) && info_overlay_opacity >= 0.25F && info_overlay_opacity <= 1.5F &&
        finite(master_volume) && finite(ui_volume) && finite(effects_volume) && finite(ambient_volume) && finite(music_volume) &&
        master_volume >= 0.0F && master_volume <= 1.0F && ui_volume >= 0.0F && ui_volume <= 1.0F && effects_volume >= 0.0F && effects_volume <= 1.0F && ambient_volume >= 0.0F && ambient_volume <= 1.0F && music_volume >= 0.0F && music_volume <= 1.0F &&
        (autosave_interval_seconds == 0U ||
            (autosave_interval_seconds >= 15U && autosave_interval_seconds <= 3600U)) &&
        music_track < 6U && metroplex::ui::is_supported_language(language) &&
        key_bindings.valid();
}

SettingsState default_settings() noexcept {
    SettingsState settings{};
#ifdef _WIN32
    const LANGID ui_lang = GetUserDefaultUILanguage();
    settings.language = PRIMARYLANGID(ui_lang) == LANG_JAPANESE ? "ja" : "en";
#endif
    return settings;
}

bool save_settings(const std::filesystem::path& path, const SettingsState& settings, std::string* error) {
    if (!settings.valid()) return fail(error, "invalid settings");
    std::error_code directory_error; if (!path.parent_path().empty()) std::filesystem::create_directories(path.parent_path(), directory_error);
    if (directory_error) return fail(error, "cannot create settings directory");
    const auto temp = core::path_with_suffix(path, ".tmp");
    std::ofstream out(temp, std::ios::trunc);
    if (!out) return fail(error, "cannot open settings temp file");
    out << "version=" << current_settings_version << "\nwidth=" << settings.width << "\nheight=" << settings.height << "\nfullscreen=" << settings.fullscreen << "\nvsync=" << settings.vsync << "\nframe_rate_limit=" << settings.frame_rate_limit << "\ngraphics=" << static_cast<int>(settings.graphics) << "\npan_speed=" << settings.pan_speed << "\nzoom_speed=" << settings.zoom_speed << "\nedge_scroll=" << settings.edge_scroll << "\nperformance_overlay=" << settings.performance_overlay << "\nmaster_volume=" << settings.master_volume << "\nui_volume=" << settings.ui_volume << "\neffects_volume=" << settings.effects_volume << "\nambient_volume=" << settings.ambient_volume << "\nmusic_volume=" << settings.music_volume << "\nmuted=" << settings.muted << "\ntutorial_hints=" << settings.tutorial_hints << "\nautosave_interval_seconds=" << settings.autosave_interval_seconds << "\nlanguage=" << settings.language << "\n";
    out << "camera_distance_limit=" << settings.camera_distance_limit << '\n';
    out << "cinematic_lens=" << settings.cinematic_lens << '\n';
    out << "info_overlay_opacity=" << settings.info_overlay_opacity << '\n';
    out << "music_automatic=" << settings.music_automatic << "\nmusic_paused=" << settings.music_paused
        << "\nmusic_track=" << settings.music_track << '\n';
    out << "key_move_forward=" << static_cast<unsigned>(settings.key_bindings.move_forward)
        << "\nkey_move_backward=" << static_cast<unsigned>(settings.key_bindings.move_backward)
        << "\nkey_move_left=" << static_cast<unsigned>(settings.key_bindings.move_left)
        << "\nkey_move_right=" << static_cast<unsigned>(settings.key_bindings.move_right)
        << "\nkey_rotate_left=" << static_cast<unsigned>(settings.key_bindings.rotate_left)
        << "\nkey_rotate_right=" << static_cast<unsigned>(settings.key_bindings.rotate_right)
        << "\nkey_pitch_up=" << static_cast<unsigned>(settings.key_bindings.pitch_up)
        << "\nkey_pitch_down=" << static_cast<unsigned>(settings.key_bindings.pitch_down) << '\n';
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
    std::uint32_t file_version = 1U;
    bool version_seen = false;
    while (std::getline(in, line)) {
        const auto separator = line.find('='); if (separator == std::string::npos) continue;
        const auto key = std::string_view(line).substr(0U, separator); const auto value = std::string_view(line).substr(separator + 1U);
        {
            if (key == "version") {
                if (version_seen || !parse_u32(value, file_version))
                    return invalid("invalid settings version");
                version_seen = true;
                if (file_version == 0U || file_version > current_settings_version)
                    return invalid("unsupported settings version");
            }
            else if (key == "width") { if (!parse_u32(value, loaded.width)) return invalid("invalid settings value"); }
            else if (key == "height") { if (!parse_u32(value, loaded.height)) return invalid("invalid settings value"); }
            else if (key == "fullscreen") { if (!parse_bool(value, loaded.fullscreen)) return invalid("invalid settings boolean"); }
            else if (key == "vsync") { if (!parse_bool(value, loaded.vsync)) return invalid("invalid settings boolean"); }
            else if (key == "frame_rate_limit") { if (!parse_u32(value, loaded.frame_rate_limit)) return invalid("invalid settings value"); }
            else if (key == "graphics") { std::uint32_t raw{}; if (!parse_u32(value, raw)) return invalid("invalid settings value"); loaded.graphics = static_cast<GraphicsPreset>(raw); }
            else if (key == "pan_speed") { if (!parse_float(value, loaded.pan_speed)) return invalid("invalid settings value"); }
            else if (key == "camera_distance_limit") { if (!parse_bool(value, loaded.camera_distance_limit)) return invalid("invalid settings boolean"); }
            else if (key == "zoom_speed") { if (!parse_float(value, loaded.zoom_speed)) return invalid("invalid settings value"); }
            else if (key == "edge_scroll") { if (!parse_bool(value, loaded.edge_scroll)) return invalid("invalid settings boolean"); }
            else if (key == "info_overlay_opacity") { if (!parse_float(value, loaded.info_overlay_opacity)) return invalid("invalid settings value"); }
            else if (key == "cinematic_lens") { if (!parse_bool(value, loaded.cinematic_lens)) return invalid("invalid settings boolean"); }
            else if (key == "performance_overlay") { if (!parse_bool(value, loaded.performance_overlay)) return invalid("invalid settings boolean"); }
            else if (key == "master_volume") { if (!parse_float(value, loaded.master_volume)) return invalid("invalid settings value"); }
            else if (key == "ui_volume") { if (!parse_float(value, loaded.ui_volume)) return invalid("invalid settings value"); }
            else if (key == "effects_volume") { if (!parse_float(value, loaded.effects_volume)) return invalid("invalid settings value"); }
            else if (key == "ambient_volume") { if (!parse_float(value, loaded.ambient_volume)) return invalid("invalid settings value"); }
            else if (key == "music_volume") { if (!parse_float(value, loaded.music_volume)) return invalid("invalid settings value"); }
            else if (key == "muted") { if (!parse_bool(value, loaded.muted)) return invalid("invalid settings boolean"); }
            else if (key == "music_automatic") { if (!parse_bool(value, loaded.music_automatic)) return invalid("invalid settings boolean"); }
            else if (key == "music_paused") { if (!parse_bool(value, loaded.music_paused)) return invalid("invalid settings boolean"); }
            else if (key == "music_track") { if (!parse_u32(value, loaded.music_track)) return invalid("invalid settings value"); }
            else if (key == "tutorial_hints") { if (!parse_bool(value, loaded.tutorial_hints)) return invalid("invalid settings boolean"); }
            else if (key == "autosave_interval_seconds") { if (!parse_u32(value, loaded.autosave_interval_seconds)) return invalid("invalid settings value"); }
            else if (key == "language") loaded.language = std::string(value);
            else if (key == "key_move_forward" || key == "key_move_backward" ||
                     key == "key_move_left" || key == "key_move_right" ||
                     key == "key_rotate_left" || key == "key_rotate_right" ||
                     key == "key_pitch_up" || key == "key_pitch_down") {
                std::uint32_t raw{};
                if (!parse_u32(value, raw) || raw == 0U || raw >= 255U) return invalid("invalid key binding");
                const auto code = static_cast<std::uint8_t>(raw);
                if (key == "key_move_forward") loaded.key_bindings.move_forward = code;
                else if (key == "key_move_backward") loaded.key_bindings.move_backward = code;
                else if (key == "key_move_left") loaded.key_bindings.move_left = code;
                else if (key == "key_move_right") loaded.key_bindings.move_right = code;
                else if (key == "key_rotate_left") loaded.key_bindings.rotate_left = code;
                else if (key == "key_rotate_right") loaded.key_bindings.rotate_right = code;
                else if (key == "key_pitch_up") loaded.key_bindings.pitch_up = code;
                else loaded.key_bindings.pitch_down = code;
            }
        }
    }
    if (!loaded.valid()) return invalid("settings are out of range");
    settings = loaded; return true;
}
}
