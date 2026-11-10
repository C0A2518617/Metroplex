#pragma once
#include "engine/app/mv_camera_path.h"
#include "engine/assets/json_value.h"
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>

namespace metroplex::app {
enum class MvLayer { All, Train, Road, Building };
enum class MvBackground { Scene, Green, Transparent };
enum class MvPreview { Off, Fast };
struct MvPath {
    MvLayer layer = MvLayer::All;
    MvBackground background = MvBackground::Scene;
    MvPreview preview = MvPreview::Off;
    unsigned fps = 60, width = 2560, height = 1440, settle_frames = 90, frame_step = 1;
    double start_hour = 17, hour_per_second = 0, sim_speed = 1;
    bool hide_ui = true, ease = false;
    std::filesystem::path output_dir, build_script;
    MvInterpolation interpolation = MvInterpolation::CatmullRom;
    std::vector<MvCameraKey> keys;
    std::uint64_t frame_count = 0;
};
inline MvPath read_mv_path(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("MV: cannot open JSON file");
    std::string text((std::istreambuf_iterator<char>(file)), {});
    if (text.size() >= 3 && text.compare(0, 3, "\xef\xbb\xbf") == 0) text.erase(0, 3);
    assets::json::JsonValue root;
    std::string error;
    if (!assets::json::JsonParser(text).parse(root, &error)) throw std::runtime_error("MV JSON: " + error);
    const auto field = [](const assets::json::JsonValue& object, const char* name) -> const assets::json::JsonValue* {
        if (const auto* fields = object.object()) for (const auto& entry : *fields) if (entry.first == name) return &entry.second;
        return nullptr;
    };
    if (!root.object()) throw std::runtime_error("MV: root must be an object");
    const auto number = [&](const assets::json::JsonValue& object, const char* name, double fallback, bool required = false) {
        const auto* value = field(object, name);
        if (!value) { if (required) throw std::runtime_error(std::string("MV: missing ") + name); return fallback; }
        if (!value->number()) throw std::runtime_error(std::string("MV: expected number for ") + name);
        return *value->number();
    };
    const auto integer = [&](const char* name, unsigned fallback, unsigned low, unsigned high) {
        const double value = number(root, name, fallback);
        if (value < low || value > high || std::floor(value) != value) throw std::runtime_error(std::string("MV: invalid ") + name);
        return static_cast<unsigned>(value);
    };
    MvPath result;
    const auto choice = [&](const char* name, const char* fallback) {
        const auto* value = field(root, name);
        if (!value) return std::string(fallback);
        if (!value->string()) throw std::runtime_error(std::string("MV: expected string for ") + name);
        return *value->string();
    };
    const auto layer = choice("layer", "all");
    if (layer == "train") result.layer = MvLayer::Train;
    else if (layer == "road") result.layer = MvLayer::Road;
    else if (layer == "building") result.layer = MvLayer::Building;
    else if (layer != "all") throw std::runtime_error("MV: invalid layer");
    const auto background = choice("background", result.layer == MvLayer::All ? "scene" : "green");
    if (background == "green") result.background = MvBackground::Green;
    else if (background == "transparent") result.background = MvBackground::Transparent;
    else if (background != "scene") throw std::runtime_error("MV: invalid background");
    const auto preview = choice("preview", "off");
    if (preview == "fast") result.preview = MvPreview::Fast;
    else if (preview != "off") throw std::runtime_error("MV: invalid preview");
    result.fps = integer("fps", 60, 1, 240);
    result.width = integer("width", 2560, 64, 8192);
    result.height = integer("height", 1440, 64, 8192);
    result.settle_frames = integer("settle_frames", 90, 0, 100000);
    result.frame_step = integer("frame_step", 1, 1, 999999);
    result.start_hour = number(root, "start_hour", 17);
    result.hour_per_second = number(root, "hour_per_second", 0);
    result.sim_speed = number(root, "sim_speed", 1);
    if (result.start_hour < 0 || result.start_hour >= 24 || result.hour_per_second < 0 || result.hour_per_second > 24 || result.sim_speed < 0 || result.sim_speed > 1000)
        throw std::runtime_error("MV: invalid start_hour, hour_per_second or sim_speed");
    if (const auto* value = field(root, "hide_ui")) {
        const auto* boolean = std::get_if<bool>(&value->value);
        if (!boolean) throw std::runtime_error("MV: hide_ui must be boolean");
        result.hide_ui = *boolean;
    }
    if (const auto* script = field(root, "build_script")) {
        if (!script->string() || script->string()->empty()) throw std::runtime_error("MV: build_script must be a nonempty string");
        const auto& utf8 = *script->string();
        result.build_script = std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
    }
    const auto* output = field(root, "output_dir");
    if (!output || !output->string() || output->string()->empty()) throw std::runtime_error("MV: output_dir must be a nonempty string");
    const auto& output_utf8 = *output->string();
    result.output_dir = std::filesystem::path(std::u8string(output_utf8.begin(), output_utf8.end()));
    const auto normalized = result.output_dir.lexically_normal();
    if (normalized.is_absolute() || normalized.empty() || *normalized.begin() != "out" || normalized == "out")
        throw std::runtime_error("MV: output_dir must be a directory below out/");
    if (const auto* value = field(root, "interp")) {
        if (!value->string()) throw std::runtime_error("MV: interp must be a string");
        if (*value->string() == "linear") result.interpolation = MvInterpolation::Linear;
        else if (*value->string() == "smoothstep") result.interpolation = MvInterpolation::Smoothstep;
        else if (*value->string() != "catmull-rom") throw std::runtime_error("MV: unknown interpolation");
    }
    if (const auto* value = field(root, "ease")) {
        if (!value->string() || (*value->string() != "in-out" && *value->string() != "none")) throw std::runtime_error("MV: ease must be in-out or none");
        result.ease = *value->string() == "in-out";
    }
    const auto* keys = field(root, "keys");
    if (!keys || !keys->array() || keys->array()->size() < 2) throw std::runtime_error("MV: at least two keys are required");
    constexpr const char* names[] = {"x", "z", "height", "pitch", "yaw", "target_height", "fov"};
    for (const auto& item : *keys->array()) {
        if (!item.object()) throw std::runtime_error("MV: key must be an object");
        MvCameraKey key;
        key.t = number(item, "t", 0, true);
        for (std::size_t i = 0; i < key.values.size(); ++i) key.values[i] = number(item, names[i], 0, true);
        if ((result.keys.empty() && key.t != 0) || (!result.keys.empty() && key.t <= result.keys.back().t)) throw std::runtime_error("MV: keys must start at t=0 and increase strictly");
        if (key.values[2] < 2 || key.values[2] > 250000 || key.values[3] < 0 ||
            key.values[3] > 1.5707963267948966 || key.values[6] < 0.5235987755982988 ||
            key.values[6] > 1.3962634015954636)
            throw std::runtime_error("MV: height, pitch or fov is outside the camera range");
        result.keys.push_back(key);
    }
    const double count = result.keys.back().t * result.fps;
    if (count < 1 || count > 999999 || std::abs(count - std::round(count)) > 1e-7) throw std::runtime_error("MV: duration * fps must be an integer from 1 to 999999");
    result.frame_count = static_cast<std::uint64_t>(std::llround(count));
    return result;
}
} // namespace metroplex::app
