#pragma once

#include <cstdint>

namespace metroplex::graphics {

// Road-only texture/element identities. The supplied Japanese stop glyphs and
// sign art are packaged by scripts/import_japanese_road_art.py, preserving alpha.
// Unassigned speed digits still emit no blank regulatory signs or numerals.
inline constexpr std::uint32_t road_stop_word_texture_slice = 17U;
inline constexpr std::uint32_t road_speed_digits_texture_slice = 18U;
inline constexpr std::uint32_t road_speed_sign_digit_element = 18U;
inline constexpr std::uint32_t road_stop_word_element = 19U;
inline constexpr std::uint32_t road_speed_lane_digit_element = 20U;
inline constexpr std::uint32_t road_japanese_sign_element = 21U;
inline constexpr std::uint32_t road_japanese_sign_texture_slice = 22U;
inline constexpr std::uint32_t road_japanese_sign_back_marker = 1U << 2U;
inline constexpr bool road_stop_word_art_assigned = true;
inline constexpr bool road_japanese_sign_art_assigned = true;
inline constexpr bool road_speed_digit_art_assigned = false;

// Full RGBA image includes 20 cm transparent margins. Do not shorten the
// three vertically stretched glyphs to fit a short junction approach.
inline constexpr double road_stop_word_width = 1.2;
inline constexpr double road_stop_word_length = 9.6;
inline constexpr double road_stop_word_line_gap = 1.2;

} // namespace metroplex::graphics
