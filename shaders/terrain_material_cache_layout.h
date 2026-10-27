#ifndef METROPLEX_TERRAIN_MATERIAL_CACHE_LAYOUT_H
#define METROPLEX_TERRAIN_MATERIAL_CACHE_LAYOUT_H
#ifdef __cplusplus
#include <cstdint>
namespace metroplex::graphics {
using TerrainAuxWord=std::uint32_t;
#define TERRAIN_AUX_CONST constexpr
#else
#define TerrainAuxWord uint
#define TERRAIN_AUX_CONST
#endif
// Positive FP32 [0,1] payloads use only 31 bits. Integer render targets
// preserve all payload bits, including subnormals, without float conversion.
TERRAIN_AUX_CONST TerrainAuxWord terrain_aux_pack(TerrainAuxWord magnitude,TerrainAuxWord type,TerrainAuxWord bit) {
    return (magnitude&0x7fffffffU)|(((type>>bit)&1U)<<31U);
}
TERRAIN_AUX_CONST TerrainAuxWord terrain_aux_magnitude(TerrainAuxWord packed) {return packed&0x7fffffffU;}
TERRAIN_AUX_CONST TerrainAuxWord terrain_aux_type(TerrainAuxWord first,TerrainAuxWord second) {
    return (first>>31U)|((second>>31U)<<1U);
}
#ifdef __cplusplus
}
#else
#undef TerrainAuxWord
#endif
#undef TERRAIN_AUX_CONST
#endif
