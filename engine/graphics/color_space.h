#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>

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

// Produces a terminal RGBA texel whose RGB is premultiplied in linear space.
// Sampling an sRGB texture decodes RGB back to that premultiplied value, so a
// shader can divide by A to recover the alpha-weighted visible source colour.
// Transparent RGB is intentionally ignored instead of bleeding into proxies.
inline std::array<std::uint8_t,4> alpha_weighted_terminal_mip(
    std::span<const std::byte> rgba) noexcept {
    if (rgba.empty() || rgba.size()%4U!=0U) return {};
    const auto& decode=srgb_byte_decode_table();
    const auto pixels=rgba.size()/4U;
    std::array<double,3> premultiplied{};
    double alpha_sum=0.0;
    for (std::size_t pixel=0U;pixel<pixels;++pixel) {
        const auto offset=pixel*4U;
        const auto alpha=static_cast<double>(std::to_integer<unsigned>(rgba[offset+3U]))/255.0;
        alpha_sum+=alpha;
        for (std::size_t channel=0U;channel<3U;++channel)
            premultiplied[channel]+=static_cast<double>(decode[
                std::to_integer<unsigned>(rgba[offset+channel])])*alpha;
    }
    const auto inverse_count=1.0/static_cast<double>(pixels);
    return {linear_to_srgb_byte(static_cast<float>(premultiplied[0]*inverse_count)),
        linear_to_srgb_byte(static_cast<float>(premultiplied[1]*inverse_count)),
        linear_to_srgb_byte(static_cast<float>(premultiplied[2]*inverse_count)),
        static_cast<std::uint8_t>(std::lround(std::clamp(alpha_sum*inverse_count,
            0.0,1.0)*255.0))};
}

} // namespace metroplex::graphics
