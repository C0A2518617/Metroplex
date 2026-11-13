#ifndef METROPLEX_BUILDING_SURFACE_TEXTURE_H
#define METROPLEX_BUILDING_SURFACE_TEXTURE_H

#ifdef __cplusplus
#include <cstdint>
namespace metroplex::graphics {
using SurfaceTextureWord = std::uint32_t;
#define ST_CONST inline constexpr
#define ST_FUNCTION inline constexpr
#else
#define SurfaceTextureWord uint
#define ST_CONST static const
#define ST_FUNCTION
#endif

// These registered images multiply the authored pigment and use world-space UVs.
// The IDs have a separate range so old glass, lighting and alpha contracts can
// still distinguish their primary image (or lack of one).
ST_CONST SurfaceTextureWord surface_concrete = 1461U;
ST_CONST SurfaceTextureWord surface_asphalt = 1462U;
ST_CONST SurfaceTextureWord surface_steel = 1463U;
ST_CONST SurfaceTextureWord surface_painted_metal = 1464U;
ST_CONST SurfaceTextureWord surface_wood = 1465U;
ST_CONST SurfaceTextureWord surface_tile = 1466U;
ST_CONST SurfaceTextureWord surface_slate = 1467U;
ST_CONST SurfaceTextureWord surface_gravel = 1468U;
ST_CONST SurfaceTextureWord surface_earth = 1469U;
ST_CONST SurfaceTextureWord surface_lawn = 1470U;
ST_CONST SurfaceTextureWord surface_glass = 1471U;
ST_CONST SurfaceTextureWord surface_water = 1472U;
ST_CONST SurfaceTextureWord surface_paint = 1473U;
ST_CONST SurfaceTextureWord surface_plastic = 1474U;
ST_CONST SurfaceTextureWord surface_cardboard = 1475U;
ST_CONST SurfaceTextureWord surface_brick = 1476U;
ST_CONST SurfaceTextureWord surface_metal_roof = 1477U;
ST_CONST SurfaceTextureWord surface_plaster = 1478U;
ST_CONST SurfaceTextureWord surface_ceramic_cell = 1479U;

ST_FUNCTION bool is_building_surface_texture(SurfaceTextureWord id) {
    return id >= surface_concrete && id <= surface_ceramic_cell;
}

#undef ST_FUNCTION
#undef ST_CONST
#ifdef __cplusplus
}
#else
#undef SurfaceTextureWord
#endif
#endif
