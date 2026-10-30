#ifndef METROPLEX_WOODLAND_ECOLOGY_H
#define METROPLEX_WOODLAND_ECOLOGY_H
#ifdef __cplusplus
#include <cmath>
#include <cstdint>
namespace metroplex::graphics {
using WoodlandWord = std::uint32_t;
#define WOODLAND_FUNCTION inline
#define WOODLAND_FLOOR std::floor
#else
#define WoodlandWord uint
#define WOODLAND_FUNCTION
#define WOODLAND_FLOOR floor
#endif

// The same world-space openings drive tree acceptance, litter and skylight.
// A separate shader noise left sunny clearings painted as dark forest floor.
WOODLAND_FUNCTION float woodland_corner(int x, int z, WoodlandWord seed) {
    WoodlandWord h = WoodlandWord(x) * 0x9e3779b9U ^ WoodlandWord(z) * 0x85ebca6bU ^ seed;
    h ^= h >> 16U; h *= 0x7feb352dU;
    h ^= h >> 15U; h *= 0x846ca68bU; h ^= h >> 16U;
    return float(h & 0x00ffffffU) / 16777215.0f;
}
WOODLAND_FUNCTION float woodland_canopy(float x, float z, WoodlandWord seed) {
    const float gx = x / 70.0f, gz = z / 70.0f;
    const int ix = int(WOODLAND_FLOOR(gx)), iz = int(WOODLAND_FLOOR(gz));
    float tx = gx - float(ix), tz = gz - float(iz);
    tx = tx * tx * (3.0f - 2.0f * tx);
    tz = tz * tz * (3.0f - 2.0f * tz);
    const float a = woodland_corner(ix, iz, seed ^ 0x47415046U);
    const float b = woodland_corner(ix + 1, iz, seed ^ 0x47415046U);
    const float c = woodland_corner(ix, iz + 1, seed ^ 0x47415046U);
    const float d = woodland_corner(ix + 1, iz + 1, seed ^ 0x47415046U);
    const float field = (a + (b - a) * tx) * (1.0f - tz) + (c + (d - c) * tx) * tz;
    float t = (field - .12f) / .23f;
    t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
    return t * t * (3.0f - 2.0f * t);
}
#undef WOODLAND_FUNCTION
#undef WOODLAND_FLOOR
#ifdef __cplusplus
}
#else
#undef WoodlandWord
#endif
#endif
