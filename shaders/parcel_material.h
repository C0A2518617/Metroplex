#ifndef METROPLEX_PARCEL_MATERIAL_H
#define METROPLEX_PARCEL_MATERIAL_H
// assetMaterial is a tagged union: bit30 is ground ONLY on civil/authored
// surfaces. Moving and parked actors use it for road-light segment parity.
#ifdef __cplusplus
#include <cstdint>
namespace metroplex::graphics {
using ParcelMaterialWord = std::uint32_t;
#define PM_FUNCTION inline constexpr
#else
#define ParcelMaterialWord uint
#define PM_FUNCTION
#endif
PM_FUNCTION bool is_parcel_ground_surface(ParcelMaterialWord traffic,
    ParcelMaterialWord profile, ParcelMaterialWord material) {
    return profile == 0U && (traffic == 254U || traffic == 21U ||
        traffic == 29U || traffic == 30U) && (material & 0x40000000U) != 0U;
}
#undef PM_FUNCTION
#ifdef __cplusplus
}
#else
#undef ParcelMaterialWord
#endif
#endif
