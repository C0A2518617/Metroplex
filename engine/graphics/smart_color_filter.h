#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace metroplex::graphics {

// Presentation only: calendar and solar-clock authority stay with the caller.
enum class SmartColorFilterMode : std::uint8_t { Off, Standard, Strong };

struct SmartColorFilter {
    std::array<float, 3> gain{1.0F, 1.0F, 1.0F};
    float saturation = 1.0F;
};

[[nodiscard]] inline SmartColorFilter smart_color_filter(float hour, float year_phase,
    SmartColorFilterMode mode = SmartColorFilterMode::Standard) noexcept {
    if (mode == SmartColorFilterMode::Off || !std::isfinite(hour) ||
        !std::isfinite(year_phase)) return {};
    hour = std::fmod(hour, 24.0F);
    if (hour < 0.0F) hour += 24.0F;
    year_phase = std::fmod(year_phase, 1.0F);
    if (year_phase < 0.0F) year_phase += 1.0F;
    // Temperature, saturation delta, brightness delta. Smooth cyclic knots
    // have zero slope at midnight and every seasonal boundary; there is no
    // per-month switch, accumulated adaptation state, or exposure feedback.
    constexpr std::array<float, 7> hours{0, 5, 8, 12, 17.5F, 21, 24};
    constexpr std::array<std::array<float, 3>, 7> daily{{
        {-.013F, -.025F, 0}, {-.007F, -.014F, 0}, {.012F, .003F, 0},
        {0, 0, 0}, {.020F, .004F, 0}, {-.011F, -.021F, 0},
        {-.013F, -.025F, 0}}};
    constexpr std::array<std::array<float, 3>, 5> seasonal{{
        {-.010F, -.013F, 0}, {0, .003F, .004F}, {.009F, .014F, 0},
        {.014F, -.002F, 0}, {-.010F, -.013F, 0}}};
    const auto smooth = [](float t) { return t * t * (3.0F - 2.0F * t); };
    std::size_t day_index = 0;
    while (day_index + 2 < hours.size() && hour >= hours[day_index + 1]) ++day_index;
    const float day_blend = smooth((hour - hours[day_index]) /
        (hours[day_index + 1] - hours[day_index]));
    const float season_position = year_phase * 4.0F;
    const auto season_index = std::min<std::size_t>(3, static_cast<std::size_t>(season_position));
    const float season_blend = smooth(season_position - static_cast<float>(season_index));
    std::array<float, 3> parameters{};
    const float strength = mode == SmartColorFilterMode::Strong ? 1.7F : 1.0F;
    for (std::size_t i = 0; i < parameters.size(); ++i)
        parameters[i] = strength * (std::lerp(daily[day_index][i], daily[day_index + 1][i], day_blend) +
            std::lerp(seasonal[season_index][i], seasonal[season_index + 1][i], season_blend));
    const float temperature = std::clamp(parameters[0], -.055F, .055F);
    SmartColorFilter result;
    result.gain = {1.0F + parameters[2] + temperature,
        1.0F + parameters[2] + temperature * .12F,
        1.0F + parameters[2] - temperature};
    result.saturation = 1.0F + std::clamp(parameters[1], -.065F, .040F);
    return result;
}

// Adaptive pressure may reduce these budgets further, never increase them.
[[nodiscard]] constexpr float environment_post_scale(std::uint32_t visual_quality,
    bool cinematic) noexcept {
    return cinematic ? 1.0F : visual_quality >= 2U ? .80F : visual_quality == 1U ? .60F : .40F;
}

} // namespace metroplex::graphics
