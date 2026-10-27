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
static const float vegetation_resident_maximum_distance_squared = 12128.0f * 12128.0f;

VEGETATION_LOD_FUNCTION bool vegetation_shadow_instance_selected(VegetationLodWord landCover) {
    const VegetationLodWord lod = (landCover >> 8U) & 3U;
    const VegetationLodWord ready = (landCover >> 16U) & 3U;
    // Retain the existing Near/Mid caster footprint, with one source record
    // per tree even in overlapping residency rings. Geometry LOD is chosen
    // separately from shadow texel size, never from the colour annulus.
    if (ready == 0U) return lod < 2U; // Legacy raw records.
    return lod == ((ready & 1U) != 0U ? 0U : 1U);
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
    return distanceSquared <= vegetation_resident_maximum_distance_squared &&
        (vegetation_ready_draw_mask_squared(distanceSquared / (safeScale * safeScale),
            readyMask) & (1U << lod)) != 0U;
}

VEGETATION_LOD_FUNCTION bool vegetation_resident_instance_selected(
    VegetationLodWord marker, float distanceSquared, VegetationLodWord landCover) {
    return vegetation_resident_instance_selected(marker,distanceSquared,landCover,1.0f);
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
    return (1U + ((landCover >> 8U) & 3U)) | (readyMask << 8U);
}

#undef VEGETATION_LOD_FUNCTION
#ifdef __cplusplus
}
#else
#undef VegetationLodWord
#endif
#endif
