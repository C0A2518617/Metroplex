#ifndef METROPLEX_VEHICLE_MATERIAL_H
#define METROPLEX_VEHICLE_MATERIAL_H
// Render-only road actor contract. Bits 0..2 retain road lighting, bit 8
// identifies a vehicle and bit 15 identifies packed normals. Never persisted.
#ifdef __cplusplus
#include <cstdint>
namespace metroplex::graphics {
using VehicleMaterialWord = std::uint32_t;
#define VM_FUNCTION inline constexpr
#else
#define VehicleMaterialWord uint
#define VM_FUNCTION
#endif
static const VehicleMaterialWord vehicle_material_mask = 7U << 10U;
static const VehicleMaterialWord vehicle_material_paint = 1U << 10U;
static const VehicleMaterialWord vehicle_material_glass = 2U << 10U;
static const VehicleMaterialWord vehicle_material_rubber = 3U << 10U;
static const VehicleMaterialWord vehicle_material_plastic = 4U << 10U;
static const VehicleMaterialWord vehicle_material_metal = 5U << 10U;
static const VehicleMaterialWord vehicle_material_satin_metal = 6U << 10U;
// Opt-in for a real pane with modeled interior behind it. Legacy vehicle and
// train glass, including reflective mirrors, retain their opaque contract.
static const VehicleMaterialWord vehicle_clear_glazing_flag = 1U << 13U;
// A dielectric coat on authored road-vehicle paint, never inferred from RGB.
// Bit 14 has separate meanings on other traffic tags; the helper gates both.
static const VehicleMaterialWord vehicle_clearcoat_flag = 1U << 14U;
VM_FUNCTION VehicleMaterialWord vehicle_material_with(VehicleMaterialWord flags, VehicleMaterialWord material) {
    const VehicleMaterialWord clear_glazing = material == vehicle_material_glass ?
        0U : vehicle_clear_glazing_flag;
    const VehicleMaterialWord clear_coat = material == vehicle_material_paint ?
        0U : vehicle_clearcoat_flag;
    return (flags & ~(vehicle_material_mask | (1U << 9U) | clear_glazing | clear_coat)) | material;
}
VM_FUNCTION VehicleMaterialWord vehicle_material_from(VehicleMaterialWord flags) {
    const VehicleMaterialWord material = flags & vehicle_material_mask;
    // Compatibility for older, untagged render producers, never infer from RGB.
    return material != 0U ? material : ((flags & (1U << 9U)) != 0U ?
        vehicle_material_glass : vehicle_material_paint);
}
VM_FUNCTION float vehicle_material_roughness(VehicleMaterialWord material) {
    return material == vehicle_material_glass ? .13f :
        material == vehicle_material_rubber ? .88f :
        material == vehicle_material_plastic ? .62f :
        material == vehicle_material_satin_metal ? .62f :
        material == vehicle_material_metal ? .24f : .32f;
}
VM_FUNCTION bool is_vehicle_clear_glazing(VehicleMaterialWord traffic, VehicleMaterialWord flags) {
    return traffic == 50U && (flags & (1U << 8U)) != 0U &&
        (flags & vehicle_clear_glazing_flag) != 0U &&
        vehicle_material_from(flags) == vehicle_material_glass;
}
VM_FUNCTION bool is_vehicle_clearcoat(VehicleMaterialWord traffic, VehicleMaterialWord flags) {
    return traffic == 50U && (flags & (1U << 8U)) != 0U &&
        (flags & vehicle_clearcoat_flag) != 0U &&
        vehicle_material_from(flags) == vehicle_material_paint;
}
VM_FUNCTION float vehicle_material_f0(VehicleMaterialWord material) {
    return material == vehicle_material_metal ? .78f :
        material == vehicle_material_satin_metal ? .35f : .04f;
}
#undef VM_FUNCTION
#ifdef __cplusplus
}
#else
#undef VehicleMaterialWord
#endif
#endif
