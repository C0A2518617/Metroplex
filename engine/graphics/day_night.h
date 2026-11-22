#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <string_view>

#include "engine/graphics/seasonal_environment.h"

namespace metroplex::graphics {

inline constexpr std::uint64_t simulation_ticks_per_hour = 600U;
inline constexpr std::uint64_t simulation_ticks_per_day = simulation_ticks_per_hour * 24U;
inline constexpr double simulation_start_hour = 8.0;
inline constexpr double real_seconds_per_solar_day = 120.0 * 60.0;

enum class DayPhase : std::uint8_t { Night, Morning, Day, Evening };

struct SimulationTimeOfDay {
    float hour = static_cast<float>(simulation_start_hour);
    std::uint8_t display_hour = 8U;
    std::uint8_t minute = 0U;
    DayPhase phase = DayPhase::Morning;
};

struct SolarLighting {
    std::array<float, 3> direction{-0.35F, 0.82F, -0.42F};
    std::array<float, 3> sun_color{1.0F, 0.96F, 0.84F};
    std::array<float, 3> ambient_color{0.38F, 0.42F, 0.48F};
    std::array<float, 3> sky_color{0.15F, 0.22F, 0.32F};
    float daylight = 1.0F;
    float night = 0.0F;
    float exposure = 1.04F;
    bool casts_shadows = true;
};

[[nodiscard]] inline float wrap_hour(float hour) noexcept {
    if (!std::isfinite(hour)) return static_cast<float>(simulation_start_hour);
    hour = std::fmod(hour, 24.0F);
    return hour < 0.0F ? hour + 24.0F : hour;
}

// Presentation clock: one full visual day is two real hours. It advances from
// wall time only while the city is running, so 2x/4x never cause lighting to
// jump or flicker and pause produces a stable frame.
struct SolarClock {
    double hour = simulation_start_hour;

    void advance(double wall_seconds, bool running) noexcept {
        if (!running || !std::isfinite(wall_seconds) || wall_seconds <= 0.0) return;
        hour = static_cast<double>(wrap_hour(static_cast<float>(hour +
            wall_seconds * 24.0 / real_seconds_per_solar_day)));
    }
};

[[nodiscard]] inline DayPhase day_phase(float hour) noexcept {
    hour = wrap_hour(hour);
    if (hour < 5.0F || hour >= 21.0F) return DayPhase::Night;
    if (hour < 10.0F) return DayPhase::Morning;
    if (hour < 17.0F) return DayPhase::Day;
    return DayPhase::Evening;
}

[[nodiscard]] inline std::string_view day_phase_name_ja(DayPhase phase) noexcept {
    switch (phase) {
    case DayPhase::Night: return "夜";
    case DayPhase::Morning: return "朝";
    case DayPhase::Day: return "昼";
    case DayPhase::Evening: return "夕方";
    }
    return "昼";
}

[[nodiscard]] inline SimulationTimeOfDay simulation_time_of_day(
    std::uint64_t simulation_tick) noexcept {
    const auto tick_in_day = simulation_tick % simulation_ticks_per_day;
    const double elapsed_hours = static_cast<double>(tick_in_day) /
        static_cast<double>(simulation_ticks_per_hour);
    const float hour = wrap_hour(static_cast<float>(simulation_start_hour + elapsed_hours));
    const auto total_minutes = static_cast<std::uint32_t>(hour * 60.0F) % (24U * 60U);
    return {hour, static_cast<std::uint8_t>(total_minutes / 60U),
        static_cast<std::uint8_t>(total_minutes % 60U), day_phase(hour)};
}

[[nodiscard]] inline SimulationTimeOfDay simulation_time_at_hour(float requested_hour) noexcept {
    const float hour = wrap_hour(requested_hour);
    const auto total_minutes = static_cast<std::uint32_t>(hour * 60.0F) % (24U * 60U);
    return {hour, static_cast<std::uint8_t>(total_minutes / 60U),
        static_cast<std::uint8_t>(total_minutes % 60U), day_phase(hour)};
}

[[nodiscard]] inline float solar_elevation_wave(float hour) noexcept {
    hour = wrap_hour(hour);
    // Extend the afternoon arc to sunset at 18:45, keeping noon and dawn fixed.
    const float solar_phase = hour <= 12.F ? (hour - 6.F) * std::numbers::pi_v<float> / 12.F :
        std::numbers::pi_v<float> * .5F + (hour - 12.F) * std::numbers::pi_v<float> / 13.5F;
    return std::sin(solar_phase);
}

[[nodiscard]] inline float evening_light_weight(float hour) noexcept {
    constexpr auto smooth = [](float start, float end, float value) {
        const float t = std::clamp((value - start) / (end - start), 0.0F, 1.0F);
        return t * t * (3.0F - 2.0F * t);
    };
    return smooth(15.75F, 17.35F, hour) * (1.0F - smooth(18.65F, 20.0F, hour));
}

// Relative optical depth of the extra low-sun air column (linear RGB).
// The envelope is exactly zero at high solar elevations, preserving midday.
inline constexpr std::array<float, 3> SKY_LOW_SUN_EXTINCTION{.08F, .32F, .78F};
inline constexpr float SKY_LOW_SUN_ELEVATION_END = .68F;
inline constexpr float SKY_TWILIGHT_EXPOSURE_LIFT = .035F;

[[nodiscard]] inline SolarLighting evaluate_solar_lighting(float hour,
    const SeasonalEnvironment& season = SeasonalEnvironment{}, float azimuth_offset_degrees = 0.F,
    float evening_sun_strength = 1.65F) noexcept {
    hour = wrap_hour(hour);
    const float elevation_wave = solar_elevation_wave(hour);
    const auto smoothstep = [](float minimum, float maximum, float value) {
        const float t = std::clamp((value - minimum) / (maximum - minimum), 0.0F, 1.0F);
        return t * t * (3.0F - 2.0F * t);
    };
    // Skylight arrives before the solar disk. Keep this separate from direct
    // sunlight so blue hour is not indistinguishable from midnight.
    const float daylight = smoothstep(-0.28F, 0.65F, elevation_wave);
    const float twilight_skylight = smoothstep(-.43F, -.14F, elevation_wave) *
        (1.F - smoothstep(.02F, .44F, elevation_wave));
    const float direct_sun = smoothstep(-0.015F, 0.18F, elevation_wave);
    // Season sets the noon height (low winter sun, long shadows); dawn and
    // dusk timing stay on the gameplay clock. The default reproduces .88.
    const float visible_elevation = std::clamp(elevation_wave * season.noon_elevation, 0.035F,
        std::max(0.92F, season.noon_elevation));
    const float horizontal = std::sqrt(std::max(0.0F, 1.0F - visible_elevation * visible_elevation));
    constexpr float noon_azimuth = -2.4468544F;
    const float azimuth = noon_azimuth + (hour - 12.0F) * std::numbers::pi_v<float> / 12.0F +
        azimuth_offset_degrees * std::numbers::pi_v<float> / 180.F;
    const float evening = evening_light_weight(hour);
    const float twilight = daylight * (1.0F - smoothstep(0.12F, 0.58F, elevation_wave));
    const float high_sun = smoothstep(0.08F, 0.90F, elevation_wave);

    const float low_sun_air = 1.F - smoothstep(.04F, SKY_LOW_SUN_ELEVATION_END,
        std::max(0.F, elevation_wave));

    SolarLighting result{};
    result.direction = {std::sin(azimuth) * horizontal, visible_elevation,
        std::cos(azimuth) * horizontal};
    const std::array<float, 3> warm = hour < 12.0F ?
        std::array<float, 3>{1.0F, 0.70F, 0.46F} :
        std::array<float, 3>{1.0F, 0.47F, 0.24F};
    const std::array<float, 3> noon{1.0F, 0.98F, 0.94F};
    // Moonlit nights still need enough hemispheric fill to preserve building
    // silhouettes.  Window and street-light emission supplies the local
    // contrast; ambient light must not reduce the city to a black cut-out.
    const std::array<float, 3> night_ambient{0.120F, 0.135F, 0.170F};
    // Daylight fill is kept below the old flat 0.30/0.36/0.44 so SSAO and
    // the direct sun, not a uniform lift, define facade relief.
    const std::array<float, 3> day_ambient{0.255F, 0.305F, 0.375F};
    const std::array<float, 3> night_sky{0.025F, 0.040F, 0.085F};
    const std::array<float, 3> day_sky{0.15F, 0.22F, 0.32F};
    for (std::size_t index = 0U; index < 3U; ++index) {
        result.sun_color[index] = (warm[index] + (noon[index] - warm[index]) * high_sun) *
            // Shaders already scale direct irradiance by daylight. Avoid
            // attenuating the low sun twice into a nearly unlit evening.
            (0.60F + daylight * 0.40F) * direct_sun;
        result.sun_color[index] = std::lerp(result.sun_color[index],
            std::array<float, 3>{1.F, .40F, .115F}[index] * direct_sun * evening_sun_strength, evening);
        // Relative Beer-Lambert extinction: shorter wavelengths lose more
        // energy along the long atmospheric path. Direct-sun and daylight
        // already control disk visibility and irradiance separately.
        result.sun_color[index] *= std::exp(-SKY_LOW_SUN_EXTINCTION[index] * low_sun_air);
        result.ambient_color[index] = night_ambient[index] +
            (day_ambient[index] - night_ambient[index]) * daylight;
        // Broad cool skylight keeps city masses legible at golden
        // hour; direct sunlight still supplies warm faces and long shadows.
        // This smooth envelope leaves noon and deep night unchanged.
        constexpr std::array<float, 3> twilight_fill{0.045F, 0.070F, 0.105F};
        result.ambient_color[index] += twilight * twilight_fill[index];
        result.sky_color[index] = night_sky[index] +
            (day_sky[index] - night_sky[index]) * daylight;
    }
    for (std::size_t index = 0U; index < 3U; ++index) {
        result.sun_color[index] *= season.sun_tint[index];
        result.ambient_color[index] *= season.ambient_tint[index];
    }
    result.sky_color[0] += twilight * 0.16F;
    result.sky_color[1] += twilight * 0.055F;
    // Distant air still carries sunlight when the disk is below the horizon.
    // Morning diffuse sky opens earlier while direct sun follows its own curve.
    result.daylight = std::min(1.F, daylight +
        twilight_skylight * (hour < 12.F ? .32F : .15F));
    result.night = 1.0F - result.daylight;
    // Daylight is no longer dimmed below the night exposure: the former 1.02
    // left sunlit meadow at about two thirds of a neutral exposure (measured
    // against its albedo), so terrain read murky beside white buildings.
    result.exposure = 1.30F + daylight * 0.12F + SKY_TWILIGHT_EXPOSURE_LIFT * twilight_skylight;
    result.casts_shadows = daylight > 0.12F && elevation_wave > 0.025F;
    return result;
}

} // namespace metroplex::graphics
