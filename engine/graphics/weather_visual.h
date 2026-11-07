#pragma once

#include <algorithm>
#include <cstdint>
#include <string_view>

namespace metroplex::graphics {

enum class WeatherState : std::uint8_t { Clear, Rain, Snow };

struct WeatherVisualProfile {
    float wetness = 0.0F;
    float atmospheric_haze = 0.0F;
    float reflection_gain = 0.0F;
    float surface_darkening = 0.0F;
};

[[nodiscard]] inline const char* weather_state_name(WeatherState state) noexcept {
    return state == WeatherState::Snow ? "snow" :
        state == WeatherState::Rain ? "rain" : "clear";
}

[[nodiscard]] inline bool parse_weather_state(std::string_view name,
    WeatherState& state) noexcept {
    if (name == "clear" || name == "sunny") {
        state = WeatherState::Clear;
        return true;
    }
    if (name == "rain" || name == "wet") {
        state = WeatherState::Rain;
        return true;
    }
    if (name == "snow") {
        state = WeatherState::Snow;
        return true;
    }
    return false;
}

[[nodiscard]] inline WeatherVisualProfile weather_visual_profile(
    WeatherState state) noexcept {
    return state == WeatherState::Rain ?
        WeatherVisualProfile{1.0F, 0.24F, 0.32F, 0.18F} : WeatherVisualProfile{};
}

// The scene root signature is already at the DX12 64-DWORD limit. Pack the
// binary wetness (+2) and Cinematic (+4) above the ordinary 0..1 information
// strength. Every scene shader must decode modulo two (including instancing).
[[nodiscard]] inline float pack_information_weather(float information_strength,
    WeatherState state, bool cinematic = false) noexcept {
    return std::clamp(information_strength, 0.0F, 1.0F) +
        (state == WeatherState::Rain ? 2.0F : 0.0F) + (cinematic ? 4.0F : 0.0F);
}

} // namespace metroplex::graphics
