// Shared scalar air-column integration. The raster pass and CPU regressions
// use the same world-metre model; no zoom, city bounds or screen-Y input.
#ifndef METROPLEX_ATMOSPHERE_H
#define METROPLEX_ATMOSPHERE_H
#ifdef __cplusplus
#include <algorithm>
#include <cmath>
namespace metroplex::graphics {
#define ATM_INLINE inline
#define ATM_CLAMP std::clamp
#define ATM_MIN std::min
#define ATM_MAX std::max
#define ATM_ABS std::abs
#define ATM_EXP std::exp
#else
#define ATM_INLINE
#define ATM_CLAMP clamp
#define ATM_MIN min
#define ATM_MAX max
#define ATM_ABS abs
#define ATM_EXP exp
#endif

// Both scattering layers traverse the same clipped ray. Prepare its endpoints
// and in-atmosphere distance once, preserving the original multiplication order.
struct AtmosphereHeightSegment {
    float start;
    float end;
    float distanceInAir;
};
ATM_INLINE AtmosphereHeightSegment atmosphere_height_segment(float distanceMetres,
    float eyeHeight,float surfaceHeight) {
    AtmosphereHeightSegment segment;
    segment.start=ATM_CLAMP(eyeHeight,-100.0f,12000.0f);
    segment.end=ATM_CLAMP(surfaceHeight,-100.0f,12000.0f);
    const float fullHeightSpan=ATM_ABS(surfaceHeight-eyeHeight);
    // Empty space above the 12 km atmosphere cannot add optical depth.
    const float airFraction=fullHeightSpan>0.001f ?
        ATM_CLAMP(ATM_ABS(segment.end-segment.start)/fullHeightSpan,0.0f,1.0f):1.0f;
    segment.distanceInAir=ATM_MAX(distanceMetres,0.0f)*airFraction;
    return segment;
}
ATM_INLINE float atmosphere_segment_optical_length(AtmosphereHeightSegment segment,
    float scaleHeight) {
    const float scale=ATM_MAX(scaleHeight,1.0f);
    const float delta=ATM_ABS(segment.end-segment.start)/scale;
    // The symmetric form avoids cancellation/overflow when looking down.
    const float averageDensity=delta<0.001f ?
        ATM_EXP(-(segment.start+segment.end)*0.5f/scale):
        ATM_EXP(-ATM_MIN(segment.start,segment.end)/scale)*(1.0f-ATM_EXP(-delta))/delta;
    return segment.distanceInAir*averageDensity;
}
ATM_INLINE float atmosphere_height_optical_length(float distanceMetres,
    float eyeHeight,float surfaceHeight,float scaleHeight) {
    return atmosphere_segment_optical_length(
        atmosphere_height_segment(distanceMetres,eyeHeight,surfaceHeight),scaleHeight);
}

struct AtmosphereOpticalDepth {
    float molecular;
    float aerosol;
};

ATM_INLINE AtmosphereOpticalDepth atmosphere_optical_depth(float distanceMetres,
    float eyeHeight, float surfaceHeight, float strength, float rain) {
    AtmosphereOpticalDepth result;
    const float air = ATM_CLAMP(strength, 0.0f, 1.0f);
    const float wet = ATM_CLAMP(rain, 0.0f, 1.0f);
    // Molecular scattering remains aloft; low aerosols collect in valleys.
    // Rain increases the low layer without painting nearby roofs with fog.
    // Keep remote ridgelines separated even on a clear day; most of the
    // added air is molecular and therefore does not obscure nearby streets.
    const AtmosphereHeightSegment segment=atmosphere_height_segment(distanceMetres,eyeHeight,surfaceHeight);
    result.molecular = atmosphere_segment_optical_length(segment,8000.0f) * (0.000010f + air * 0.000007f);
    result.aerosol = atmosphere_segment_optical_length(segment,420.0f + wet * 380.0f) *
        (0.000029f + air * 0.000027f + wet * 0.000190f);
    return result;
}

#ifndef __cplusplus
// Shared by visible sky and reflected sky, in linear radiance.
static const float3 SKY_BLUE_HOUR_ZENITH = float3(.012f,.035f,.105f);
static const float3 SKY_BLUE_HOUR_HORIZON = float3(.35f,.115f,.075f);
static const float3 NIGHT_URBAN_HORIZON = float3(.065f,.026f,.012f);
// The visible sky and both water LODs use the same directional radiance. Keep
// this inexpensive: the post pass can add its volumetric clouds on top.
float3 atmosphere_moon_direction(float3 sun) {
    return normalize(float3(-sun.x, max(.32f, sun.y), -sun.z));
}
float atmosphere_solar_disk_visibility(float3 sun) {
    // The shared shadow direction clamps at .035 below the horizon.
    return smoothstep(.0355f,.065f,sun.y);
}

float3 atmosphere_sky_base(float3 ray, float3 sun, float day, float twilight,
    float morning) {
    const float elevation=max(0.0f,ray.y);
    const float horizon=exp2(-elevation*8.8f);
    const float lowHorizon=exp2(-elevation*22.0f);
    const float sunCos=saturate(dot(ray,sun));
    const float facingSun=pow(sunCos,4.5f);
    const float broadSun=pow(sunCos,1.6f);
    float3 zenith=lerp(float3(.007f,.015f,.040f),float3(.036f,.175f,.455f),day);
    zenith=lerp(zenith,lerp(float3(.13f,.088f,.25f),
        float3(.048f,.088f,.20f),morning),twilight*.68f);
    float3 horizonColor=lerp(float3(.026f,.042f,.078f),
        float3(.42f,.61f,.79f),day);
    // Warm Mie forward scatter along the solar horizon in daylight
    horizonColor+=float3(.22f,.15f,.07f)*(0.35f*broadSun+0.65f*facingSun)*day;
    const float3 twilightHorizon=lerp(float3(.92f,.36f,.15f),
        float3(.70f,.40f,.34f),morning);
    horizonColor=lerp(horizonColor,twilightHorizon,
        twilight*(.54f+.44f*facingSun));
    float3 sky=lerp(zenith,horizonColor,horizon);
    sky+=float3(.14f,.09f,.04f)*lowHorizon*broadSun*day;
    // Modest constant urban skyglow; fades above roughly 15 degrees.
    sky+=NIGHT_URBAN_HORIZON*exp2(-elevation*8.0f)*(1.0f-day);
    // Sunset print palette shared by visible sky, cached sky and reflections.
    // Angular bands keep the orange/pink/indigo gradient in a shallow view;
    // the anti-solar side retains a cooler rose horizon.
    const float3 duskHorizon=lerp(float3(.32f,.16f,.22f),
        float3(1.05f,.34f,.085f),.18f+.82f*broadSun);
    const float3 duskRose=lerp(float3(.22f,.15f,.27f),
        float3(.55f,.235f,.26f),.25f+.75f*broadSun);
    float3 duskSky=lerp(duskHorizon,duskRose,smoothstep(0.0f,.10f,elevation));
    duskSky=lerp(duskSky,float3(.035f,.055f,.13f),smoothstep(.07f,.30f,elevation));
    sky=lerp(sky,duskSky,twilight*(1.0f-morning)*.88f);
    // The last light persists as a narrow warm band while the upper sky
    // deepens to blue. The same model is sampled by water reflections.
    const float blueHour=twilight*(1.0f-smoothstep(.12f,.42f,day));
    const float3 blueSky=lerp(SKY_BLUE_HOUR_ZENITH,
        SKY_BLUE_HOUR_HORIZON*(.35f+.65f*broadSun),exp2(-elevation*13.0f));
    sky=lerp(sky,blueSky,blueHour*.55f);
    return sky;
}

float3 atmosphere_celestial_radiance(float3 ray,float3 sun,float day,
    float night,float cloudCoverage) {
    const float visibility=1.0f-saturate(cloudCoverage)*.82f;
    const float sunDot=saturate(dot(ray,sun));
    const float sunDisk=1.0f-smoothstep(.0092f,.0120f,length(ray-sun));
    // Multi-lobe solar aureole: broad warm atmospheric halo + tight corona + disk
    float3 radiance=float3(1.0f,.68f,.34f)*pow(sunDot,14.0f)*day*.16f;
    radiance+=float3(1.0f,.74f,.42f)*pow(sunDot,72.0f)*day*.38f;
    // A hot HDR disc; screen glare supplies the bloom the sky never gets.
    radiance+=float3(9.0f,7.0f,4.6f)*sunDisk*day*visibility*
        atmosphere_solar_disk_visibility(sun);
    if (night>.01f) {
        const float3 moon=atmosphere_moon_direction(sun);
        // Tangent-plane coordinates alone also match the antipodal ray.
        if (dot(ray,moon)>0.0f) {
            const float3 axis=abs(moon.y)>.95f ? float3(0,0,1) : float3(0,1,0);
            const float3 east=normalize(cross(axis,moon));
            const float3 north=normalize(cross(moon,east));
            const float2 moonUv=float2(dot(ray,east),dot(ray,north))/.012f;
            const float moonDisk=1.0f-smoothstep(.86f,1.02f,length(moonUv));
            const float moonHalo=exp(-dot(moonUv,moonUv)*.18f);
            radiance+=float3(.18f,.24f,.36f)*moonHalo*saturate(night)*visibility*.22f;
            if (moonDisk>0.0f) {
                const float phase=smoothstep(-.25f,.20f,moonUv.x+.26f);
                const float mottling=.80f+.11f*sin(moonUv.x*18.0f+moonUv.y*9.0f)*
                    sin(moonUv.y*21.0f-moonUv.x*7.0f);
                radiance+=float3(.72f,.82f,.96f)*moonDisk*phase*mottling*
                    saturate(night)*visibility;
            }
        }
    }
    return radiance;
}
#endif

#undef ATM_INLINE
#undef ATM_CLAMP
#undef ATM_MIN
#undef ATM_MAX
#undef ATM_ABS
#undef ATM_EXP
#ifdef __cplusplus
}
#endif
#endif
