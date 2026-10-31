#ifndef METROPLEX_TERRAIN_SURFACE_CONTRACT_H
#define METROPLEX_TERRAIN_SURFACE_CONTRACT_H
// Scalar material rules shared by HLSL and portable regression tests.
#ifdef __cplusplus
namespace metroplex::graphics {
#define TERRAIN_SURFACE_FN inline constexpr
#define TERRAIN_SURFACE_UINT unsigned
#define TERRAIN_SURFACE_CONST inline constexpr
#else
#define TERRAIN_SURFACE_FN
#define TERRAIN_SURFACE_UINT uint
#define TERRAIN_SURFACE_CONST static const
#endif
TERRAIN_SURFACE_FN float terrain_surface_unit(float v) {
    return v > 0.0f ? (v < 1.0f ? v : 1.0f) : 0.0f;
}
// Interpolate one-hot membership, never the ordinal water ID. Ties are
// deterministic (dry, ocean, lake, river); zero-weight kinds cannot win.
TERRAIN_SURFACE_FN TERRAIN_SURFACE_UINT terrain_surface_water_kind(
    float dry, float ocean, float lake, float river) {
    TERRAIN_SURFACE_UINT kind = 0;
    float best = dry > 0.0f ? dry : 0.0f;
    if (ocean > best) { best = ocean; kind = 1; }
    if (lake > best) { best = lake; kind = 2; }
    if (river > best) { kind = 3; }
    return kind;
}
// Samples may be skipped below one percent coverage. Their contribution
// reaches zero with zero slope before the guard changes, not at 50%.
TERRAIN_SURFACE_FN float terrain_surface_photo_weight(float coverage) {
    const float t = terrain_surface_unit((coverage - 0.01f) / 0.11f);
    return t * t * (3.0f - 2.0f * t);
}
TERRAIN_SURFACE_FN float terrain_surface_shore_darkening(float wetness) {
    return 1.0f - 0.18f * terrain_surface_unit(wetness);
}
// An ecological approximation, not a second baked sun shadow.
TERRAIN_SURFACE_FN float terrain_surface_forest_visibility(float shelter) {
    return 1.0f - 0.24f * terrain_surface_unit(shelter);
}
TERRAIN_SURFACE_CONST float terrain_surface_shore_patch_metres = 1.2f;
TERRAIN_SURFACE_CONST float terrain_surface_shore_relief_metres = 0.018f;
#undef TERRAIN_SURFACE_CONST
#undef TERRAIN_SURFACE_UINT
#undef TERRAIN_SURFACE_FN
#ifdef __cplusplus
} // namespace metroplex::graphics
#endif
#endif
