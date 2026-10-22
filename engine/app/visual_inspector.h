#pragma once

#include "engine/core/atomic_file.h"
#include "engine/graphics/visual_tuning.h"
#include "engine/shipping/settings.h"

#include <charconv>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>

namespace metroplex::app {

// The explicit preset action changes only quality and purpose. Legacy/manual
// controls and stored custom values keep their existing independent semantics.
inline bool apply_visual_render_preset(unsigned purpose, shipping::SettingsState& settings,
    graphics::VisualTuningValues& values) {
    if (purpose < 1U || purpose > 3U) return false;
    if (!values.set("renderPurpose", static_cast<float>(purpose))) return false;
    settings.graphics = purpose == 1U ? shipping::GraphicsPreset::Low : shipping::GraphicsPreset::Cinematic;
    return true;
}

inline bool load_visual_inspector(const std::filesystem::path& path,
    graphics::VisualTuningValues& values) {
    std::ifstream input(path);
    std::error_code error;
    if (!input) return !std::filesystem::exists(path, error) && !error;
    if (std::filesystem::file_size(path, error) > 65536U || error) return false;
    graphics::VisualTuningValues candidate;
    std::string line;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto separator = line.find('=');
        if (separator == std::string::npos || line.starts_with('#')) continue;
        const std::string_view key(line.data(), separator);
        if (!graphics::find_visual_tuning(key)) continue;
        float value = 0;
        const auto* begin = line.data() + separator + 1U;
        const auto* end = line.data() + line.size();
        const auto result = std::from_chars(begin, end, value);
        if (result.ec != std::errc{} || result.ptr != end || !candidate.set(key, value))
            return false;
    }
    if (input.bad()) return false;
    values = candidate;
    return true;
}

inline bool save_visual_inspector(const std::filesystem::path& path,
    const graphics::VisualTuningValues& values, std::string* error) {
    std::error_code directory_error;
    std::filesystem::create_directories(path.parent_path(), directory_error);
    if (directory_error) { if (error) *error = directory_error.message(); return false; }
    auto staging = path;
    staging += ".tmp";
    std::ofstream output(staging, std::ios::trunc);
    output << "# Metroplex visual Inspector; values do not alter city simulation\n";
    output << std::setprecision(9);
    for (const auto& descriptor : graphics::visual_tuning_descriptors())
        output << descriptor.key << '=' << values.get(descriptor.id) << '\n';
    output.flush();
    const bool written = static_cast<bool>(output);
    output.close();
    if (!written) {
        std::filesystem::remove(staging, directory_error);
        if (error) *error = "Unable to write visual Inspector settings";
        return false;
    }
    return core::replace_file_atomically(staging, path, error);
}

inline std::string visual_inspector_json(const graphics::VisualTuningValues& values,
    std::uint64_t revision, std::uint64_t request_id, std::string_view status,
    const graphics::VisualTuningValues* effective = nullptr,
    std::string_view graphics_preset = {}) {
    const auto escaped = [](std::string_view input) {
        std::string output;
        for (const auto ch : input) {
            if (ch == '\\' || ch == '"') output += '\\';
            if (static_cast<unsigned char>(ch) >= 32U) output += ch;
        }
        return output;
    };
    std::ostringstream out;
    out << "{\"revision\":" << revision << ",\"requestId\":" << request_id
        << ",\"status\":\"" << escaped(status) << "\",\"graphicsPreset\":\""
        << escaped(graphics_preset) << "\",\"controls\":[";
    bool first = true;
    for (const auto& descriptor : graphics::visual_tuning_descriptors()) {
        if (!first) out << ',';
        first = false;
        out << "{\"key\":\"" << escaped(descriptor.key)
            << "\",\"group\":\"" << escaped(descriptor.group)
            << "\",\"label\":\"" << escaped(descriptor.label)
            << "\",\"minimum\":" << descriptor.minimum
            << ",\"maximum\":" << descriptor.maximum
            << ",\"step\":" << descriptor.step
            << ",\"defaultValue\":" << descriptor.default_value
            << ",\"value\":" << values.get(descriptor.id)
            << ",\"effectiveValue\":" << (effective ? effective->get(descriptor.id) : values.get(descriptor.id)) << '}';
    }
    out << "]}";
    return out.str();
}

} // namespace metroplex::app
