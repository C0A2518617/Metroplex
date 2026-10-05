#ifndef METROPLEX_STATION_LIGHTING_H
#define METROPLEX_STATION_LIGHTING_H
// Shared by fixture geometry and its inexpensive floor illumination. Modes:
// 0 uninterrupted canopy, 1 civic well, 2 paid-local well.
#ifdef __cplusplus
#include <algorithm>
#include <cmath>
namespace metroplex::graphics {
#define SL_INLINE inline
#define SL_MAX std::max
#define SL_MIN std::min
#define SL_CEIL std::ceil
#define SL_ABS std::abs
#define SL_UINT unsigned
#else
#define SL_INLINE
#define SL_MAX max
#define SL_MIN min
#define SL_CEIL ceil
#define SL_ABS abs
#define SL_UINT uint
#endif
SL_INLINE bool is_station_fixture_bounce(SL_UINT traffic,SL_UINT profile,SL_UINT flags,SL_UINT material) {
    const SL_UINT surface=(flags>>16U)&255U;
    return traffic==29U && profile==0U && (flags&0x80000000U)==0U &&
        (material&0x40000000U)==0U && (flags&(1U<<26U))!=0U &&
        (material&((1U<<16U)|(1U<<4U)))==0U &&
        (surface==9U || surface==10U || surface==17U || surface==20U);
}
SL_INLINE float station_light_canopy(float length, SL_UINT mode) {
    return SL_MIN(length - 4.0f, length * (mode == 1U ? .72f : .62f));
}
SL_INLINE SL_UINT station_light_span_count(float span) {
    return span > 0.0f ? SL_UINT(SL_MAX(1.0f, SL_CEIL(span / 12.0f))) : 0U;
}
SL_INLINE SL_UINT station_light_count(float roof, SL_UINT mode) {
    if (mode == 2U)
        return station_light_span_count(SL_MAX(0.0f, roof * .5f - 17.85f)) +
            station_light_span_count(roof * .5f - SL_MAX(-roof * .5f, -5.0f));
    return SL_UINT(SL_MAX(4.0f, SL_CEIL(roof / 12.0f)));
}
SL_INLINE float station_light_position(float roof, SL_UINT mode, SL_UINT index) {
    if (mode == 2U) {
        const float firstSpan = SL_MAX(0.0f, roof * .5f - 17.85f);
        const SL_UINT firstCount = station_light_span_count(firstSpan);
        if (index < firstCount)
            return -roof * .5f + firstSpan * (float(index) + .5f) / float(firstCount);
        const float start = SL_MAX(-roof * .5f, -5.0f);
        const float span = roof * .5f - start;
        return start + span * (float(index - firstCount) + .5f) /
            float(SL_MAX(1U, station_light_span_count(span)));
    }
    const SL_UINT count = station_light_count(roof, mode);
    return count == 4U ? roof * .88f * ((float(index) + .5f) / float(count) - .5f) :
        (roof - 16.0f) * (float(index) / float(count - 1U) - .5f);
}
SL_INLINE bool station_light_present(float position, SL_UINT mode) {
    if (mode == 2U) return position + .96f <= -17.85f || position - .96f >= -5.0f;
    return mode != 1U || position + .96f <= -8.9f || position - .96f >= 2.6f;
}
SL_INLINE float station_light_falloff(float distance, float core, float edge) {
    const float t = SL_MIN(1.0f, SL_MAX(0.0f, (distance - core) / (edge - core)));
    return 1.0f - t * t * (3.0f - 2.0f * t);
}
SL_INLINE float station_platform_light_pool(float along, float across, float length, SL_UINT mode) {
    const float roof = station_light_canopy(length, mode);
    const SL_UINT count = station_light_count(roof, mode);
    float nearest = 10000.0f;
    for (SL_UINT index = 0U; index < count; ++index) {
        const float position = station_light_position(roof, mode, index);
        if (station_light_present(position, mode))
            nearest = SL_MIN(nearest, SL_ABS(along - position));
    }
    return station_light_falloff(nearest, .70f, 5.0f) *
        station_light_falloff(SL_ABS(across - .57f), .25f, 1.8f);
}
// Weak reflected fixture light for platform furniture/structure only. This
// is baked at mesh construction, then enabled at night by the pixel shader.
SL_INLINE float station_platform_fixture_bounce(float along,float across,float height,
    float length,SL_UINT mode) {
    const float roof=station_light_canopy(length,mode);
    const SL_UINT count=station_light_count(roof,mode);
    float nearest=10000.0f;
    for(SL_UINT index=0U;index<count;++index) {
        const float position=station_light_position(roof,mode,index);
        if(station_light_present(position,mode))nearest=SL_MIN(nearest,SL_ABS(along-position));
    }
    const float drop=mode==2U||count>4U ? .08f : 0.0f;
    return .18f * station_light_falloff(nearest,.5f,5.5f) *
        station_light_falloff(SL_ABS(across-.57f),.25f,2.1f) *
        station_light_falloff(SL_ABS(height-(3.006f-drop)),.3f,3.2f);
}
#undef SL_INLINE
#undef SL_MAX
#undef SL_MIN
#undef SL_CEIL
#undef SL_ABS
#undef SL_UINT
#ifdef __cplusplus
}
#endif
#endif
