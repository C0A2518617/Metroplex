// Scalar particle contract shared by the shipped vertex shader and native
// regressions. Time is the existing presentation clock, never a simulation tick.
#ifndef METROPLEX_COMBUSTION_EFFECTS_H
#define METROPLEX_COMBUSTION_EFFECTS_H
#ifdef __cplusplus
#include <algorithm>
#include <cmath>
namespace metroplex::graphics {
#define FIRE_INLINE inline
#define FIRE_CLAMP std::clamp
#define FIRE_FLOOR std::floor
#else
#define FIRE_INLINE
#define FIRE_CLAMP clamp
#define FIRE_FLOOR floor
#endif

FIRE_INLINE float combustion_smooth(float lo, float hi, float value) {
    const float t = FIRE_CLAMP((value - lo) / (hi - lo), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

FIRE_INLINE float combustion_age(float time, float phase, float lifetime) {
    const float cycle = time / lifetime + phase;
    return cycle - FIRE_FLOOR(cycle);
}

FIRE_INLINE float combustion_smoke_life(float age) {
    // Both ends reach zero with zero slope. Each source has equally spaced
    // ages across ONE full life, so particles never respawn halfway up a plume.
    return combustion_smooth(0.0f, .055f, age) *
        (1.0f - combustion_smooth(.48f, 1.0f, age));
}

FIRE_INLINE float combustion_smoke_rise(float age) {
    return age * (.28f + .72f * age);
}

FIRE_INLINE float combustion_smoke_growth(float age) {
    return .72f + 2.15f * combustion_smooth(0.0f, 1.0f, age);
}

FIRE_INLINE float combustion_attached_half_height(float radius, float plumeHeight) {
    // Three full-life puffs leave the youngest at age <1/3. This low-opacity
    // attached column overlaps its birth band even at the worst phase offset.
    return radius > plumeHeight * .14f ? radius : plumeHeight * .14f;
}

FIRE_INLINE float combustion_industrial_rise(float age) {
    return age * age;
}

FIRE_INLINE float combustion_industrial_radius(float age) {
    return .16f + age * .95f;
}

FIRE_INLINE float combustion_distance_fade(float distanceMetres, float end) {
    return 1.0f - combustion_smooth(end * .78f, end, distanceMetres);
}

FIRE_INLINE float combustion_detail(float quality, float distanceMetres, float footprint) {
    // UV derivatives remove unresolved octaves before distant/faint particles
    // pay for them. Low is one octave; other presets add at most one normally.
    return FIRE_CLAMP(quality, 0.0f, 1.0f) *
        (1.0f - combustion_smooth(120.0f, 360.0f, distanceMetres)) *
        (1.0f - combustion_smooth(.055f, .18f, footprint));
}

#ifdef __cplusplus
} // namespace metroplex::graphics
#endif
#undef FIRE_INLINE
#undef FIRE_CLAMP
#undef FIRE_FLOOR
#endif
