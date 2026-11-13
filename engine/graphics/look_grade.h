#pragma once

#include <algorithm>
#include <array>

#include "engine/graphics/day_night.h"

namespace metroplex::graphics {

// SDR-linear grades evaluated once per frame.
// A quadratic gamma approximation avoids a LUT, texture fetches and pow().
struct LookGrade {
    std::array<float, 3> lift;
    std::array<float, 3> gamma;
    std::array<float, 3> gain;
    float saturation;
    float contrast;
    float exposure;
};
inline constexpr LookGrade look_day{{.001F,.003F,.006F}, {-.040F,-.036F,-.032F},
    {1.035F,1.015F,.985F}, 1.08F, 1.14F, 1.F};
inline constexpr LookGrade look_dawn{{.024F,.022F,.027F}, {.105F,.066F,.050F},
    {1.110F,1.025F,.975F}, 1.04F, 1.01F, 1.46F};
inline constexpr LookGrade look_evening{{.003F,.005F,.010F}, {-.034F,-.062F,-.074F},
    {1.180F,1.000F,.855F}, 1.22F, 1.12F, .97F};
inline constexpr LookGrade look_blue_hour{{.002F,.005F,.015F}, {.003F,.012F,.028F},
    {1.005F,1.030F,1.105F}, 1.09F, 1.07F, 1.03F};

inline float look_smooth(float low, float high, float value) noexcept {
    const float t=std::clamp((value-low)/(high-low),0.F,1.F);
    return t*t*(3.F-2.F*t);
}
inline float look_twilight(float hour) noexcept {
    const float elevation=solar_elevation_wave(hour);
    return (1.F-look_smooth(.15F,.61F,elevation))*
        look_smooth(-.43F,-.15F,elevation);
}
inline LookGrade blend_look_grades(const LookGrade& a,const LookGrade& b,float weight) noexcept {
    LookGrade grade{};
    for (unsigned i=0;i<3U;++i) {
        grade.lift[i]=std::lerp(a.lift[i],b.lift[i],weight);
        grade.gamma[i]=std::lerp(a.gamma[i],b.gamma[i],weight);
        grade.gain[i]=std::lerp(a.gain[i],b.gain[i],weight);
    }
    grade.saturation=std::lerp(a.saturation,b.saturation,weight);
    grade.contrast=std::lerp(a.contrast,b.contrast,weight);
    grade.exposure=std::lerp(a.exposure,b.exposure,weight);
    return grade;
}
inline LookGrade evaluate_look_grade(float hour) noexcept {
    hour=wrap_hour(hour);
    const auto& solar_grade=hour<12.F ? look_dawn : look_evening;
    const auto warm=blend_look_grades(look_day,solar_grade,look_twilight(hour));
    const float elevation=solar_elevation_wave(hour);
    const float blue_hour=(1.F-look_smooth(-.22F,-.055F,elevation))*
        look_smooth(-.45F,-.27F,elevation);
    return hour<12.F ? warm : blend_look_grades(warm,look_blue_hour,blue_hour);
}
} // namespace metroplex::graphics
