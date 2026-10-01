#pragma once

#include <cstdint>

namespace metroplex::graphics {

// Slots are reserved in the road texture array. They are intentionally not
// marked ready until reviewed, legible artwork has been supplied for both the
// source assets and the packaged runtime assets. A missing assignment emits no
// word, numeral, or blank regulatory sign geometry. Stop lines and crossings
// remain independent geometric road markings.
inline constexpr std::uint32_t road_stop_word_texture_slice = 17U;
inline constexpr std::uint32_t road_speed_digits_texture_slice = 18U;
inline constexpr std::uint32_t road_speed_sign_digit_element = 18U;
inline constexpr std::uint32_t road_stop_word_element = 19U;
inline constexpr std::uint32_t road_speed_lane_digit_element = 20U;
inline constexpr bool road_stop_word_art_assigned = false;
inline constexpr bool road_speed_digit_art_assigned = false;

} // namespace metroplex::graphics
