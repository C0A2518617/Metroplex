#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace metroplex::graphics {

// Colour images are sRGB; vertex/material constants and lighting are linear.
// Alpha is coverage/roughness data and must never receive a colour transform.
inline float srgb_to_linear(float value) noexcept {
    value = std::clamp(value, 0.0F, 1.0F);
    return value <= 0.04045F ? value / 12.92F :
        std::pow((value + 0.055F) / 1.055F, 2.4F);
}

inline float linear_to_srgb(float value) noexcept {
    value = std::clamp(value, 0.0F, 1.0F);
    return value <= 0.0031308F ? value * 12.92F :
        1.055F * std::pow(value, 1.0F / 2.4F) - 0.055F;
}

// Tables avoid millions of pow() calls during startup mip generation.
inline const std::array<float, 256>& srgb_byte_decode_table() {
    static const auto table = [] {
        std::array<float, 256> values{};
        for (unsigned i = 0; i < values.size(); ++i)
            values[i] = srgb_to_linear(static_cast<float>(i) / 255.0F);
        return values;
    }();
    return table;
}

inline std::uint8_t linear_to_srgb_byte(float value) {
    static const auto table = [] {
        std::array<std::uint8_t, 4097> values{};
        for (unsigned i = 0; i < values.size(); ++i)
            values[i] = static_cast<std::uint8_t>(std::lround(
                linear_to_srgb(static_cast<float>(i) / 4096.0F) * 255.0F));
        return values;
    }();
    return table[static_cast<unsigned>(std::lround(std::clamp(value, 0.0F, 1.0F) * 4096.0F))];
}

inline std::uint8_t colour_mip_average(const std::array<unsigned, 4>& values, bool alpha) {
    if (alpha) return static_cast<std::uint8_t>((values[0] + values[1] + values[2] + values[3] + 2U) / 4U);
    const auto& decode = srgb_byte_decode_table();
    return linear_to_srgb_byte((decode[values[0]] + decode[values[1]] +
        decode[values[2]] + decode[values[3]]) * 0.25F);
}

} // namespace metroplex::graphics
