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
inline constexpr LookGrade look_day{{.0F,.001F,.002F}, {-.074F,-.070F,-.066F},
    {1.035F,1.025F,1.00F}, 1.08F, 1.25F, .83F};
inline constexpr LookGrade look_dawn{{.017F,.019F,.024F}, {.072F,.056F,.046F},
    {1.105F,1.035F,.990F}, 1.04F, 1.03F, 1.52F};
inline constexpr LookGrade look_evening{{.002F,.003F,.005F}, {-.052F,-.080F,-.081F},
    {1.190F,1.010F,.895F}, 1.23F, 1.14F, 1.01F};
inline constexpr LookGrade look_blue_hour{{.001F,.003F,.009F}, {.006F,.013F,.022F},
    {1.025F,1.035F,1.070F}, 1.07F, 1.08F, 1.04F};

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
    const float twilight=look_twilight(hour);
    const auto warm=blend_look_grades(look_day,solar_grade,
        hour<12.F ? twilight : std::max(twilight,evening_light_weight(hour)));
    const float elevation=solar_elevation_wave(hour);
    const float blue_hour=(1.F-look_smooth(-.22F,-.055F,elevation))*
        look_smooth(-.45F,-.27F,elevation);
    return hour<12.F ? warm : blend_look_grades(warm,look_blue_hour,blue_hour);
}
} // namespace metroplex::graphics
