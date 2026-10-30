#ifndef METROPLEX_VEGETATION_TERRAIN_NORMAL_H
#define METROPLEX_VEGETATION_TERRAIN_NORMAL_H
#ifdef __cplusplus
#include <cstdint>
namespace metroplex::graphics {
using VegetationNormalWord = std::uint32_t;
#define VEGETATION_NORMAL_FUNCTION inline constexpr
#else
#define VegetationNormalWord uint
#define VEGETATION_NORMAL_FUNCTION
#endif
// Independent source/proxy bit spaces: the high nine bits of source landCover
// and bits 54..62 of a stand ID (above nine packed six-bit root heights).
static const VegetationNormalWord vegetation_terrain_normal_source_shift=23U;
static const VegetationNormalWord vegetation_terrain_normal_stand_high_shift=22U;
static const VegetationNormalWord vegetation_terrain_normal_mask=511U;
VEGETATION_NORMAL_FUNCTION VegetationNormalWord vegetation_terrain_normal_pack(float x,float z) {
    x=x < -1.0f ? -1.0f : x > 1.0f ? 1.0f : x;
    z=z < -1.0f ? -1.0f : z > 1.0f ? 1.0f : z;
    return 256U | VegetationNormalWord(x*7.0f+7.5f) |
        (VegetationNormalWord(z*7.0f+7.5f)<<4U);
}
VEGETATION_NORMAL_FUNCTION bool vegetation_terrain_normal_valid(VegetationNormalWord word) {
    return (word&256U)!=0U;
}
VEGETATION_NORMAL_FUNCTION float vegetation_terrain_normal_x(VegetationNormalWord word) {
    VegetationNormalWord v=word&15U;
    return (float(v>14U?14U:v)-7.0f)/7.0f;
}
VEGETATION_NORMAL_FUNCTION float vegetation_terrain_normal_z(VegetationNormalWord word) {
    VegetationNormalWord v=(word>>4U)&15U;
    return (float(v>14U?14U:v)-7.0f)/7.0f;
}
#undef VEGETATION_NORMAL_FUNCTION
#ifdef __cplusplus
}
#else
#undef VegetationNormalWord
#endif
#endif
