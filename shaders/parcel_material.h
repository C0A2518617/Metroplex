#ifndef METROPLEX_PARCEL_MATERIAL_H
#define METROPLEX_PARCEL_MATERIAL_H
// assetMaterial is a tagged union: bit30 is ground ONLY on civil/authored
// surfaces. Clear panes additionally reserve bit7 (outside ground texture bits0..6).
// Moving and parked actors use high bits for road-light segment parity.
#ifdef __cplusplus
#include <cstdint>
namespace metroplex::graphics {
using ParcelMaterialWord = std::uint32_t;
#define PM_FUNCTION inline constexpr
#define PM_CONSTANT inline constexpr
#else
#define ParcelMaterialWord uint
#define PM_FUNCTION
#define PM_CONSTANT static const
#endif
// Authored untextured material only: bit24 without storefront bit23.
// Bits16..22 belong to placed-building lighting; bits3..6 to retail rooms.
PM_CONSTANT ParcelMaterialWord authored_bare_metal_marker = 0x01000000U;
// Untextured Sign class only. These surfaces follow the solar clock and use
// a steady output independent of office/room occupancy.
PM_CONSTANT ParcelMaterialWord authored_sign_light_marker = 0x83000000U;
PM_FUNCTION bool is_authored_sign_light(ParcelMaterialWord material) {
    return (material & 0x83800000U) == authored_sign_light_marker;
}
PM_CONSTANT ParcelMaterialWord optional_city_prop_material_marker = 0x80000040U;
PM_FUNCTION bool is_optional_city_prop(ParcelMaterialWord traffic,
    ParcelMaterialWord profile, ParcelMaterialWord material) {
    return (profile==0U || profile==0xe5000000U) && traffic==254U &&
        (material&optional_city_prop_material_marker)==optional_city_prop_material_marker;
}
PM_FUNCTION bool is_parcel_ground_surface(ParcelMaterialWord traffic,
    ParcelMaterialWord profile, ParcelMaterialWord material) {
    return profile == 0U && (traffic == 254U || traffic == 21U ||
        traffic == 29U || traffic == 30U) && (material & 0x40000080U) == 0x40000000U;
}
PM_FUNCTION bool is_authored_clear_glazing(ParcelMaterialWord traffic,
    ParcelMaterialWord profile, ParcelMaterialWord material) {
    // The cafe retains local coordinates until VS. CPU draw routing sees the
    // packed word, while pixel/shadow passes see zero after VS decoding.
    // Operational retail uses its distinct tag and lighting marker as well.
    return (profile == 0U || ((profile & 0xc0000000U) == 0x80000000U &&
        (material & 0x02000000U) != 0U) || (((profile & 0xf0000000U) == 0x10000000U || ((profile & 0xf0000000U) == 0x50000000U && (material&0x02000004U)==0x02000004U)) &&
        (material & 0x80000000U) != 0U)) && (traffic == 254U || traffic == 29U) &&
        (material & 0x40000080U) == 0x40000080U;
}
#undef PM_FUNCTION
#undef PM_CONSTANT
#ifdef __cplusplus
}
#else
#undef ParcelMaterialWord
#endif
#endif
