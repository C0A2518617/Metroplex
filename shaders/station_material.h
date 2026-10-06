#ifndef METROPLEX_STATION_MATERIAL_H
#define METROPLEX_STATION_MATERIAL_H
// Presentation-only station finishes. Shared scalar math lets CPU tests check
// physical bounds and filtering; it is not a replacement for DX12 visual QA.
#ifdef __cplusplus
#include <algorithm>
#include <cmath>
#include <cstdint>
namespace metroplex::graphics {
using StationMaterialWord = std::uint32_t;
#define SM_INLINE inline
#define SM_CONST inline constexpr
#define SM_MIN std::min
#define SM_MAX std::max
#define SM_ABS std::abs
#define SM_FLOOR std::floor
#define SM_SIN std::sin
#else
#define StationMaterialWord uint
#define SM_INLINE
#define SM_CONST static const
#define SM_MIN min
#define SM_MAX max
#define SM_ABS abs
#define SM_FLOOR floor
#define SM_SIN sin
#endif

SM_CONST StationMaterialWord station_material_edge_plate = 12U;
SM_CONST StationMaterialWord station_material_weathered_concrete = 13U;
SM_CONST StationMaterialWord station_material_asphalt = 14U;
SM_CONST StationMaterialWord station_material_mirror = 15U;
SM_CONST StationMaterialWord station_material_roof_panel = 16U;
SM_CONST StationMaterialWord station_material_corrugated_steel = 17U;
SM_CONST StationMaterialWord station_material_brushed_metal = 20U;
// Dynamic departure lettering only; coordinates are integer LED cells.
SM_CONST StationMaterialWord station_material_led_matrix = 21U;

SM_INLINE bool is_station_photo_material(StationMaterialWord traffic,
    StationMaterialWord profile, StationMaterialWord flags, StationMaterialWord material) {
    const StationMaterialWord surface = (flags >> 16U) & 0xffU;
    return traffic == 29U && profile == 0U && (flags & 0x80000000U) == 0U &&
        (material & 0x40000000U) == 0U &&
        (surface == 9U || surface == 10U || surface == station_material_brushed_metal ||
            (surface >= station_material_edge_plate && surface <= station_material_corrugated_steel));
}

SM_INLINE float station_material_saturate(float value) {
    return SM_MIN(1.0f, SM_MAX(0.0f, value));
}
SM_INLINE float station_material_smooth(float low, float high, float value) {
    const float t = station_material_saturate((value - low) / SM_MAX(high - low, .00001f));
    return t * t * (3.0f - 2.0f * t);
}
SM_INLINE float station_material_fraction(float value) {
    return value - SM_FLOOR(value);
}
SM_INLINE float station_material_detail_fade(float footprint, float period) {
    return 1.0f - station_material_smooth(period * .15f, period * .70f, footprint);
}
SM_INLINE float station_material_pulse_integral(float position, float spacing, float halfWidth) {
    const float cycle = (position + halfWidth) / spacing;
    return SM_FLOOR(cycle) * (halfWidth * 2.0f) +
        SM_MIN(station_material_fraction(cycle) * spacing, halfWidth * 2.0f);
}
// Exact box-filtered coverage of a periodic joint/groove. Unlike a widened
// smoothstep, this preserves average coverage as the detail becomes subpixel.
SM_INLINE float station_material_band(float metres, float spacing, float halfWidth, float footprint) {
    const float period = SM_MAX(spacing, .001f);
    const float width = SM_MIN(SM_MAX(halfWidth, 0.0f), period * .5f);
    const float aa = SM_MAX(SM_ABS(footprint), .0004f);
    if (aa >= period) return width * 2.0f / period;
    const float phase = station_material_fraction(metres / period) * period;
    return station_material_saturate((
        station_material_pulse_integral(phase + aa * .5f, period, width) -
        station_material_pulse_integral(phase - aa * .5f, period, width)) / aa);
}
// Square diode apertures occupy 72% of each axis. Exact box integration
// preserves 0.5184 average coverage instead of shimmering at subpixel scale.
// Shared with CPU checks/previews; these do not validate DX12 rasterization.
SM_INLINE float station_led_cell_coverage(float u,float v,float du,float dv) {
    return station_material_band(u-.5f,1.f,.36f,du)*
        station_material_band(v-.5f,1.f,.36f,dv);
}


// Stable lattice values interpolated with zero slope at cell boundaries.
// Integer hashing avoids a repeated sine/checker rhythm in coarse aggregate.
SM_INLINE float station_material_hash(int x, int y) {
    StationMaterialWord word = StationMaterialWord(x) * 0x9e3779b9U ^
        StationMaterialWord(y) * 0x85ebca6bU;
    word ^= word >> 16U;
    word *= 0x7feb352dU;
    word ^= word >> 15U;
    word *= 0x846ca68bU;
    word ^= word >> 16U;
    return float(word & 0x00ffffffU) / 16777215.0f;
}
SM_INLINE float station_material_noise(float along, float across) {
    const int x = int(SM_FLOOR(along)), y = int(SM_FLOOR(across));
    const float a = station_material_fraction(along), b = station_material_fraction(across);
    const float u = a*a*(3.0f-2.0f*a), v = b*b*(3.0f-2.0f*b);
    const float lower = station_material_hash(x,y)*(1.0f-u) + station_material_hash(x+1,y)*u;
    const float upper = station_material_hash(x,y+1)*(1.0f-u) + station_material_hash(x+1,y+1)*u;
    return lower*(1.0f-v)+upper*v;
}

SM_INLINE float station_tactile_relief(StationMaterialWord surface, float along, float across,
    float alongFootprint, float acrossFootprint) {
    const float x=(station_material_fraction(along/.06f)-.5f)*.06f;
    const float y=(station_material_fraction(across/.06f)-.5f)*.06f;
    const float roundedDot=1.0f-station_material_smooth(.000036f,.000144f,x*x+y*y);
    const float roundedBar=1.0f-station_material_smooth(.006f,.011f,SM_ABS(y));
    const float fade=station_material_detail_fade(SM_MAX(SM_ABS(alongFootprint),SM_ABS(acrossFootprint)),.06f);
    return (surface==3U ? roundedDot : roundedBar)*.002f*fade;
}

struct StationMaterialSample {
    float albedoScale;
    float roughness;
    float reliefMetres;
};

// along/across are construction-local metres, never screen or global height.
// Weathered concrete instead takes across=distance BELOW its own coping.
// Footprints are supplied by pixel derivatives, keeping this scalar contract
// executable in C++ without pretending CPU tests exercise a rasterizer.
SM_INLINE StationMaterialSample station_material_sample(StationMaterialWord surface,
    float along, float across, float alongFootprint, float acrossFootprint, float normalY) {
    StationMaterialSample result;
    result.albedoScale = 1.0f;
    result.roughness = .88f;
    result.reliefMetres = 0.0f;
    const float footprint = SM_MAX(SM_ABS(alongFootprint), SM_ABS(acrossFootprint));
    if (surface == 9U) {
        // Ageing painted steel remains a dielectric satin coat, not bare metal.
        result.roughness = .46f;
    } else if (surface == station_material_brushed_metal) {
        // Mild satin highlight on stair nosings, with tiny brushed relief.
        const float grain = (station_material_noise(along/.035f,across/.0025f)-.5f) *
            station_material_detail_fade(footprint,.006f);
        result.albedoScale = 1.0f + grain * .025f;
        result.roughness = .40f;
        result.reliefMetres = grain*.000025f;
    } else if (surface == 10U) {
        const float grainFade = station_material_detail_fade(footprint, .025f);
        const float grain = SM_SIN(across * 251.3274f + SM_SIN(along * 3.1f) * .32f) * grainFade;
        const float growth = SM_SIN(across * 53.0f + SM_SIN(along * 1.7f) * .65f) *
            station_material_detail_fade(footprint, .12f);
        result.albedoScale = 1.0f + grain * .055f + growth * .07f;
        result.roughness = .74f + grain * .025f;
        result.reliefMetres = grain * .00012f;
    } else if (surface == station_material_edge_plate) {
        const float slots = station_material_band(along, .065f, .007f, alongFootprint) *
            station_material_band(across + .15f, .30f, .11f, acrossFootprint);
        const float joints = station_material_band(along, .60f, .0025f, alongFootprint);
        result.albedoScale = 1.0f - slots * .24f - joints * .14f;
        result.roughness = .49f + slots * .09f;
        result.reliefMetres = -(slots * .0012f + joints * .0005f) *
            station_material_detail_fade(footprint, .065f);
    } else if (surface == station_material_weathered_concrete) {
        // Deposits start at coping joints and taper down the vertical fascia.
        // No random dirt field, world-height staining, animation, or rain sim.
        const float wall = 1.0f - station_material_smooth(.15f, .50f, SM_ABS(normalY));
        const float depth = SM_MAX(across, 0.0f);
        const float belowCoping = station_material_smooth(.015f, .10f, across);
        const float taper = 1.0f - station_material_smooth(.16f, 1.20f, depth);
        const float streak = station_material_band(along + .17f, 1.80f,
            .032f + .025f / (1.0f + depth * 4.0f), alongFootprint);
        const float shoulder = station_material_band(along + .17f, 1.80f, .18f, alongFootprint);
        const float nearCoping = 1.0f - station_material_smooth(.08f, .42f, depth);
        const float deposit = wall * belowCoping * (streak * .14f * taper +
            shoulder * .035f * taper + nearCoping * .025f);
        result.albedoScale = 1.0f - deposit;
        result.roughness = .87f + deposit * .30f;
    } else if (surface == station_material_asphalt) {
        // A bounded repair rectangle every long platform bay, with occasional
        // saw-cut joints. This has a construction scale, not blanket noise.
        const float patch = station_material_band(along + 2.1f, 11.7f, 1.05f, alongFootprint) *
            station_material_band(across + .28f, 4.4f, .42f, acrossFootprint);
        const float joint = station_material_band(along + .8f, 5.85f, .004f, alongFootprint);
        result.albedoScale = 1.0f - patch * .075f - joint * .08f;
        result.roughness = .92f - patch * .035f;
        const float aggregate = ((station_material_noise(along/.047f, across/.047f)*.65f +
            station_material_noise(along/.023f+17.3f, across/.023f-9.1f)*.35f)-.5f) * 2.0f *
            station_material_detail_fade(footprint, .045f);
        result.albedoScale += aggregate * .055f;
        result.reliefMetres = (aggregate * .0003f - joint * .0007f) *
            station_material_detail_fade(footprint, .055f);
    } else if (surface == station_material_mirror) {
        // The renderer supplies an analytic sky tint, never a baked train or
        // platform image masquerading as a live safety/dispatch mirror.
        result.roughness = .18f;
    } else if (surface == station_material_roof_panel) {
        const float rib = station_material_band(across, .075f, .004f, acrossFootprint);
        const float seam = station_material_band(along, 1.20f, .005f, alongFootprint);
        result.albedoScale = 1.0f - rib * .055f - seam * .10f;
        result.roughness = .62f + rib * .04f;
        result.reliefMetres = rib * .0007f * station_material_detail_fade(footprint, .075f);
    } else if (surface == station_material_corrugated_steel) {
        // Galvanised canopy sheets: 75 mm rolled ribs run down the roof slope.
        const float wave = SM_SIN(along * 83.7758f) * station_material_detail_fade(footprint, .075f);
        const float lap = station_material_band(along, .90f, .008f, alongFootprint);
        result.albedoScale = 1.0f + wave * .075f - lap * .13f;
        result.roughness = .57f;
        result.reliefMetres = wave * .0015f;
    }
    return result;
}

#undef SM_INLINE
#undef SM_CONST
#undef SM_MIN
#undef SM_MAX
#undef SM_ABS
#undef SM_FLOOR
#undef SM_SIN
#ifdef __cplusplus
}
#else
#undef StationMaterialWord
#endif
#endif
