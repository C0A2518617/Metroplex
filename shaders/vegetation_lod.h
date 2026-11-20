#ifndef METROPLEX_VEGETATION_LOD_H
#define METROPLEX_VEGETATION_LOD_H

// Shared CPU/shader contract for immutable resident foliage buffers. These
// markers occupy b2 clipPad only while drawing resident instance ranges.
#ifdef __cplusplus
#include <cstdint>
namespace metroplex::graphics {
using VegetationLodWord = std::uint32_t;
#define VEGETATION_LOD_FUNCTION inline constexpr
#else
#define VegetationLodWord uint
#define VEGETATION_LOD_FUNCTION
#endif

static const VegetationLodWord vegetation_resident_colour_marker = 0x56454743U;
static const VegetationLodWord vegetation_resident_shadow_marker = 0x56454753U;
// b2 clipEnabled bit 3 is free while resident foliage draws own this word.
// It identifies the color camera's depth-only pass without changing its LOD
// or cutout decisions (bits 1/2 and 8..15 still carry billboard transitions).
static const VegetationLodWord vegetation_resident_prepass_bit = 1U << 3U;
static const float vegetation_canopy_distance_start = 3350.0f;
static const float vegetation_canopy_distance_end = 4080.0f;
static const float vegetation_resident_maximum_distance_squared =
    vegetation_canopy_distance_end * vegetation_canopy_distance_end;
static const float vegetation_canopy_fade_start_pixels = 0.90f;
static const float vegetation_canopy_fade_end_pixels = 2.15f;

static const VegetationLodWord vegetation_lake_scrub_marker=1U<<15U;

// Scrub is a presentation-only source record. Preserve its root while using
// one vertical transform at every geometric LOD; stands are never scrub.
VEGETATION_LOD_FUNCTION bool vegetation_lake_scrub(VegetationLodWord landCover) {
    return (landCover&vegetation_lake_scrub_marker)!=0U && (landCover&(1U<<20U))==0U;
}
VEGETATION_LOD_FUNCTION float vegetation_height_scale(VegetationLodWord landCover) {
    return vegetation_lake_scrub(landCover) ? .35f : 1.0f;
}

// Forest/sparse and lake scrub crowns share a horizontal 1.25x scale.
// Recognize atlas foliage and the exact opaque foliage-normal marker; wood,
// ordinary riparian vegetation and stand proxies retain their source footprint.
VEGETATION_LOD_FUNCTION bool vegetation_broaden_crown(
    VegetationLodWord landCover,VegetationLodWord material) {
    const VegetationLodWord cover=landCover&255U;
    const bool atlas=(material&0x0c000000U)==0x0c000000U;
    const bool opaque=(material&0x0e000000U)==0x0a000000U;
    return (cover==5U || cover==6U || vegetation_lake_scrub(landCover)) &&
        (landCover&(1U<<20U))==0U && (atlas||opaque);
}

// Nine 6-bit half-metre stand root offsets span the two instance ID words.
// Shared with CPU tests, including the crown that crosses the 32-bit boundary.
VEGETATION_LOD_FUNCTION VegetationLodWord vegetation_stand_height_units(
    VegetationLodWord low, VegetationLodWord high, VegetationLodWord crown) {
    if(crown>=9U) return 0U;
    const VegetationLodWord offset=crown*6U;
    if(offset<32U) {
        VegetationLodWord value=low>>offset;
        if(offset>26U) value|=high<<(32U-offset);
        return value&63U;
    }
    return (high>>(offset-32U))&63U;
}

VEGETATION_LOD_FUNCTION bool vegetation_shadow_instance_selected(VegetationLodWord landCover) {
    const VegetationLodWord lod = (landCover >> 8U) & 3U;
    const VegetationLodWord ready = (landCover >> 16U) & 7U;
    // One source record per tree casts, even in overlapping residency rings:
    // the finest ready one. Geometry LOD is chosen separately from shadow
    // texel size, never from the colour annulus. A Far-only tree (its Near/Mid
    // records still streaming, or beyond the Mid ring) also casts, so tree
    // shadows no longer vanish tile by tile while the camera moves.
    if (ready == 0U) return lod < 2U; // Legacy raw records.
    return lod == ((ready & 1U) != 0U ? 0U : ((ready & 2U) != 0U ? 1U : 2U));
}

// Same inclusive transition bands, ready-only fallback and coarser tie break
// as terrain_vegetation_ready_draw_mask. Squared CENTER distance avoids a sqrt
// for every prototype vertex and does not change ownership across a crown.
VEGETATION_LOD_FUNCTION VegetationLodWord vegetation_ready_draw_mask_squared(
    float distanceSquared, VegetationLodWord readyMask) {
    readyMask &= 7U;
    if (distanceSquared >= 650.0f * 650.0f && distanceSquared <= 950.0f * 950.0f) {
        const VegetationLodWord adjacent = readyMask & 3U;
        if (adjacent != 0U) return adjacent;
    }
    if (distanceSquared >= 2200.0f * 2200.0f && distanceSquared <= 3000.0f * 3000.0f) {
        const VegetationLodWord adjacent = readyMask & 6U;
        if (adjacent != 0U) return adjacent;
    }
    if (distanceSquared < 800.0f * 800.0f)
        return (readyMask & 1U) != 0U ? 1U : ((readyMask & 2U) != 0U ? 2U : (readyMask & 4U));
    if (distanceSquared < 2600.0f * 2600.0f)
        return (readyMask & 2U) != 0U ? 2U : ((readyMask & 4U) != 0U ? 4U : (readyMask & 1U));
    return (readyMask & 4U) != 0U ? 4U : ((readyMask & 2U) != 0U ? 2U : (readyMask & 1U));
}

VEGETATION_LOD_FUNCTION bool vegetation_resident_instance_selected(
    VegetationLodWord marker, float distanceSquared, VegetationLodWord landCover,
    float lodScale) {
    // Off-screen casters survive: shadow ownership depends only on immutable
    // readiness, not camera distance. Nonresident/authored policy is unchanged.
    if (marker == vegetation_resident_shadow_marker)
        return vegetation_shadow_instance_selected(landCover);
    if (marker != vegetation_resident_colour_marker) return true;
    const VegetationLodWord lod = (landCover >> 8U) & 3U;
    const VegetationLodWord readyMask = (landCover >> 16U) & 7U;
    const float safeScale = lodScale > 0.0f ? lodScale : 1.0f;
    const float scaledDistanceSquared=distanceSquared/(safeScale*safeScale);
    if ((landCover & (1U<<20U)) != 0U && scaledDistanceSquared < 2936.0f*2936.0f) return false;
    if ((landCover & (1U<<19U)) != 0U && scaledDistanceSquared > 3440.0f*3440.0f) return false;
    return distanceSquared <= vegetation_resident_maximum_distance_squared &&
        (vegetation_ready_draw_mask_squared(distanceSquared / (safeScale * safeScale),
            readyMask) & (1U << lod)) != 0U;
}

VEGETATION_LOD_FUNCTION bool vegetation_resident_instance_selected(
    VegetationLodWord marker, float distanceSquared, VegetationLodWord landCover) {
    return vegetation_resident_instance_selected(marker,distanceSquared,landCover,1.0f);
}

// Start after the Mid/Far overlap so the stand never races a Mid owner.
VEGETATION_LOD_FUNCTION float vegetation_stand_transition(float distance) {
    if(distance<=3000.0f) return 0.0f;
    if(distance>=3400.0f) return 1.0f;
    const float t=(distance-3000.0f)/400.0f;
    return t*t*(3.0f-2.0f*t);
}

// Near/Mid without an adjacent ready representation can never discard in
// the complementary transition. Far retains its outer fade at every mask.
VEGETATION_LOD_FUNCTION bool vegetation_has_lod_transition(VegetationLodWord data) {
    const VegetationLodWord lod=(data & 255U)-1U;
    const VegetationLodWord ready=(data >> 8U)&7U;
    return lod>=2U || (ready&3U)==3U || (lod==1U && (ready&6U)==6U);
}

VEGETATION_LOD_FUNCTION VegetationLodWord vegetation_lod_transition_data(
    VegetationLodWord marker, VegetationLodWord landCover) {
    // Source ownership is resolved before rasterization; a colour fade cannot
    // transfer shadows between readiness records. Keep each selected crown
    // complete, including when its shadow-only prototype is a coarser LOD.
    const VegetationLodWord readyMask = marker == vegetation_resident_shadow_marker ?
        0U : ((landCover >> 16U) & 7U);
    return (1U + ((landCover >> 8U) & 3U)) | (readyMask << 8U) |
        (marker == vegetation_resident_colour_marker ?
            (((landCover >> 8U) & (3U << 11U)) | (1U << 13U)) : 0U);
}

#undef VEGETATION_LOD_FUNCTION
#ifdef __cplusplus
}
#else
#undef VegetationLodWord
#endif
#endif
