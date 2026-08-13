#pragma once

#include <algorithm>
#include <cstdint>

namespace metroplex::graphics {

enum class WindowUse : std::uint8_t { Residential, Office, Commercial, Industrial };

struct WindowLightingState {
    bool emissive = false;
    float intensity = 0.0F;
    std::uint8_t pattern = 0;
};

inline WindowLightingState evaluate_window_lighting(std::uint64_t building_id, WindowUse use, float normalized_day) noexcept {
    normalized_day = std::clamp(normalized_day, 0.0F, 1.0F);
    const auto hash = building_id * 0x9E3779B97F4A7C15ULL + 0xD1B54A32D192ED03ULL;
    const auto pattern = static_cast<std::uint8_t>((hash >> 24U) & 0x0FU);
    const bool night = normalized_day < 0.25F || normalized_day > 0.78F;
    bool lit = false;
    switch (use) {
    case WindowUse::Residential: lit = night && (pattern % 3U != 0U); break;
    case WindowUse::Office: lit = normalized_day > 0.23F && normalized_day < 0.76F && (pattern % 4U != 0U); break;
    case WindowUse::Commercial: lit = normalized_day > 0.58F && (pattern % 5U != 0U); break;
    case WindowUse::Industrial: lit = (pattern % 6U == 0U) || (night && pattern % 4U == 1U); break;
    }
    return {lit, lit ? (0.65F + static_cast<float>(pattern % 4U) * 0.1F) : 0.0F, pattern};
}

} // namespace metroplex::graphics
