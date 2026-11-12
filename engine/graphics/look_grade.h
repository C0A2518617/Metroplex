#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace metroplex::graphics {

// Two SDR-linear print presets. Evaluated once per frame, never per pixel.
// A quadratic gamma approximation avoids a LUT, texture fetches and pow().
struct LookGrade {
    std::array<float, 3> lift;
    std::array<float, 3> gamma;
    std::array<float, 3> gain;
    float saturation;
    float contrast;
    float exposure;
};
inline constexpr LookGrade look_day{{.012F,.011F,.008F}, {.035F,.025F,.005F},
    {1.030F,1.010F,.970F}, .99F, .92F, 1.F};
// Exposure is a linear multiplier: 1.338 is approximately +0.42 EV.
inline constexpr LookGrade look_evening{{.012F,.014F,.028F}, {.105F,.060F,.025F},
    {1.155F,1.045F,.890F}, 1.23F, 1.10F, 1.338F};

inline float look_smooth(float low, float high, float value) noexcept {
    const float t=std::clamp((value-low)/(high-low),0.F,1.F);
    return t*t*(3.F-2.F*t);
}
// Match the shared solar clock, including its pre-sunset skylight. Dawn has
// the same transition; night fades to identity so existing lamps stay intact.
inline float look_twilight(float hour) noexcept {
    const float elevation=std::sin((hour-6.F)*std::numbers::pi_v<float>/12.F);
    return (1.F-look_smooth(.02F,.55F,elevation))*
        look_smooth(-.32F,-.08F,elevation);
}
inline LookGrade evaluate_look_grade(float hour) noexcept {
    const float mix=look_twilight(hour);
    auto grade=look_day;
    for (unsigned i=0;i<3U;++i) {
        grade.lift[i]=std::lerp(look_day.lift[i],look_evening.lift[i],mix);
        grade.gamma[i]=std::lerp(look_day.gamma[i],look_evening.gamma[i],mix);
        grade.gain[i]=std::lerp(look_day.gain[i],look_evening.gain[i],mix);
    }
    grade.saturation=std::lerp(look_day.saturation,look_evening.saturation,mix);
    grade.contrast=std::lerp(look_day.contrast,look_evening.contrast,mix);
    grade.exposure=std::lerp(look_day.exposure,look_evening.exposure,mix);
    return grade;
}
} // namespace metroplex::graphics
