#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace metroplex::graphics {

// Presentation-only seasonal climate for clear weather around 35 degrees N.
// Summer: high sun, humid white haze, warm light. Winter: low sun and long
// shadows, dry air that keeps distant ridges legible, cooler sky fill.
// year_phase is 0 at 1 January and 1 at the next 1 January.
struct SeasonalEnvironment {
    // Sine of the noon solar elevation. evaluate_solar_lighting's historic
    // constant was .88 (about 62 degrees) for every date.
    float noon_elevation = .88F;
    // 0 = dry winter air, 1 = humid summer air.
    float humidity = .5F;
    // Multiplier for the post-process aerial perspective strength.
    float haze_scale = 1.0F;
    std::array<float, 3> sun_tint{1.0F, 1.0F, 1.0F};
    std::array<float, 3> ambient_tint{1.0F, 1.0F, 1.0F};
    // Turf: 1 = dormant winter straw (Dec-Feb), 0 = growing season.
    float dormancy = 0.0F;
    // Short golden window around late October.
    float autumn = 0.0F;
};

// Weekly steps keep the sun matrix (and every cached shadow map) stable for
// days at a time; a one-step change moves noon elevation by under a degree.
[[nodiscard]] inline float quantized_year_phase(float year_phase) noexcept {
    if (!std::isfinite(year_phase)) return .25F;
    year_phase -= std::floor(year_phase);
    return std::round(year_phase * 52.0F) / 52.0F;
}

[[nodiscard]] inline SeasonalEnvironment seasonal_environment(float year_phase) noexcept {
    constexpr float pi = std::numbers::pi_v<float>;
    if (!std::isfinite(year_phase)) year_phase = .25F;
    year_phase -= std::floor(year_phase);
    SeasonalEnvironment result;
    // Solar declination peaks on the June solstice (phase ~.47).
    constexpr float latitude = 35.0F * pi / 180.0F;
    const float declination = -23.44F * pi / 180.0F * std::cos(2.0F * pi * (year_phase + 10.0F / 365.0F));
    result.noon_elevation = std::clamp(std::sin(pi * .5F - latitude + declination), .25F, .985F);
    // Japanese humidity peaks after the solstice (late July/August).
    const float summer = .5F + .5F * std::cos(2.0F * pi * (year_phase - .60F));
    const float smooth_summer = summer * summer * (3.0F - 2.0F * summer);
    result.humidity = smooth_summer;
    result.haze_scale = .45F + 2.15F * smooth_summer;
    const float winter = .5F + .5F * std::cos(2.0F * pi * (year_phase - .04F));
    // Lowland turf browns from mid-November; late October stays green.
    const float dormant = std::clamp((winter - .55F) / .40F, 0.0F, 1.0F);
    result.dormancy = dormant * dormant * (3.0F - 2.0F * dormant);
    // Autumn adds a short golden window around late October.
    const float autumn_offset = (year_phase - .80F) / .07F;
    const float autumn = std::exp(-autumn_offset * autumn_offset);
    result.autumn = autumn;
    const std::array<float, 3> winter_sun{.99F, 1.0F, 1.03F};
    const std::array<float, 3> summer_sun{1.03F, 1.0F, .93F};
    const std::array<float, 3> autumn_sun{.04F, .0F, -.07F};
    // Shadows are lit by the sky: bluer in dry winter air, near-neutral in
    // humid summer when the sky itself is paler.
    const std::array<float, 3> winter_fill{.90F, .99F, 1.16F};
    const std::array<float, 3> summer_fill{.99F, 1.0F, 1.03F};
    for (std::size_t i = 0; i < 3U; ++i) {
        result.sun_tint[i] = std::lerp(winter_sun[i], summer_sun[i], smooth_summer) + autumn * autumn_sun[i];
        result.ambient_tint[i] = std::lerp(winter_fill[i], summer_fill[i], smooth_summer);
    }
    return result;
}

} // namespace metroplex::graphics
