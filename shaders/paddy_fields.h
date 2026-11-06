#ifndef METROPLEX_PADDY_FIELDS_H
#define METROPLEX_PADDY_FIELDS_H
// Shared world-space rice paddy layout (C++ and HLSL). The ground shader
// paints the fields and the tree placement keeps them clear, so both must
// agree on exactly the same cells, levees and farm roads.
//
// Consolidated Japanese paddies (耕地整理) are 30 m x 100 m strips laid out
// inside a settlement's farmland area, aligned with its first edge. Grass
// levees (畦) separate every field, a path runs along the short ends of each
// row so every field is reachable, and farm roads cross the area in blocks.
#ifdef __cplusplus
#include <cmath>
#include <cstdint>
namespace metroplex::graphics {
using PaddyWord = std::uint32_t;
#define PADDY_FUNCTION inline
#define PADDY_FLOOR std::floor
#define PADDY_SQRT std::sqrt
#define PADDY_COS std::cos
#define PADDY_SIN std::sin
#define out_paddy_float float&
#else
#define PaddyWord uint
#define PADDY_FUNCTION
#define PADDY_FLOOR floor
#define PADDY_SQRT sqrt
#define PADDY_COS cos
#define PADDY_SIN sin
#define out_paddy_float out float
#endif

#define PADDY_FIELD_WIDTH 30.0f
#define PADDY_FIELD_LENGTH 96.0f
#define PADDY_LEVEE_HALF_WIDTH 0.45f
#define PADDY_PATH_HALF_WIDTH 1.4f
#define PADDY_ROAD_HALF_WIDTH 2.3f

PADDY_FUNCTION float paddy_hash(int x, int z, PaddyWord seed) {
    PaddyWord h = PaddyWord(x) * 0x8da6b343U ^ PaddyWord(z) * 0xd8163841U ^ seed;
    h ^= h >> 16U; h *= 0x7feb352dU;
    h ^= h >> 15U; h *= 0x846ca68bU; h ^= h >> 16U;
    return float(h & 0x00ffffffU) / 16777215.0f;
}

PADDY_FUNCTION float paddy_min(float a, float b) { return a < b ? a : b; }
PADDY_FUNCTION float paddy_abs(float a) { return a < 0.0f ? -a : a; }

// Layout inside one farmland area. The frame is the area's origin vertex and
// heading: u runs across the fields (30 m), v along them (96 m). Distances are
// metres from the nearest line centre. Every tenth column and third row a farm
// road replaces the levee; `field_draw` is a stable 0..1 value per paddy, and
// the field centre lets the caller drop slivers whose centre lies outside.
PADDY_FUNCTION void paddy_area_layout(float x, float z, float origin_x, float origin_z,
    float c, float s, PaddyWord salt,
    out_paddy_float levee_distance, out_paddy_float path_distance,
    out_paddy_float road_distance, out_paddy_float field_draw,
    out_paddy_float local_across, out_paddy_float center_x, out_paddy_float center_z) {
    const float dx = x - origin_x, dz = z - origin_z;
    const float u = dx * c + dz * s;
    const float v = -dx * s + dz * c;
    const float gx = u / PADDY_FIELD_WIDTH, gz = v / PADDY_FIELD_LENGTH;
    const float cx = PADDY_FLOOR(gx), cz = PADDY_FLOOR(gz);
    const float fx = gx - cx, fz = gz - cz;
    const float across = paddy_min(fx, 1.0f - fx) * PADDY_FIELD_WIDTH;
    const float along = paddy_min(fz, 1.0f - fz) * PADDY_FIELD_LENGTH;
    path_distance = along;
    levee_distance = paddy_min(across, along);
    const float ru = u / (PADDY_FIELD_WIDTH * 10.0f), rv = v / (PADDY_FIELD_LENGTH * 3.0f);
    const float fu = ru - PADDY_FLOOR(ru), fv = rv - PADDY_FLOOR(rv);
    road_distance = paddy_min(paddy_min(fu, 1.0f - fu) * PADDY_FIELD_WIDTH * 10.0f,
        paddy_min(fv, 1.0f - fv) * PADDY_FIELD_LENGTH * 3.0f);
    field_draw = paddy_hash(int(cx), int(cz), salt ^ 0x4649454cU);
    local_across = fx * PADDY_FIELD_WIDTH;
    const float mu = (cx + 0.5f) * PADDY_FIELD_WIDTH, mv = (cz + 0.5f) * PADDY_FIELD_LENGTH;
    center_x = origin_x + mu * c - mv * s;
    center_z = origin_z + mu * s + mv * c;
}

// Where paddies are allowed: flat, low, authored grassland away from water.
// Inputs are shared physical quantities so CPU and GPU decide identically.
PADDY_FUNCTION float paddy_site(float grassland, float slope_degrees,
    float altitude_above_water, float bank_distance) {
    float flat = 1.0f - (slope_degrees - 2.5f) / 4.5f;
    flat = flat < 0.0f ? 0.0f : flat > 1.0f ? 1.0f : flat;
    float low = (altitude_above_water - 0.8f) / 1.2f;
    low = low < 0.0f ? 0.0f : low > 1.0f ? 1.0f : low;
    float high = 1.0f - (altitude_above_water - 70.0f) / 30.0f;
    high = high < 0.0f ? 0.0f : high > 1.0f ? 1.0f : high;
    float bank = (bank_distance - 30.0f) / 25.0f;
    bank = bank < 0.0f ? 0.0f : bank > 1.0f ? 1.0f : bank;
    return grassland * flat * low * high * bank;
}

#undef PADDY_FUNCTION
#undef PADDY_FLOOR
#undef PADDY_SQRT
#undef PADDY_COS
#undef PADDY_SIN
#undef out_paddy_float
#ifdef __cplusplus
}
#else
#undef PaddyWord
#endif
#endif
