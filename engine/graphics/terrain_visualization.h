#ifndef METROPLEX_TERRAIN_VISUALIZATION_H
#define METROPLEX_TERRAIN_VISUALIZATION_H

// Shared CPU/shader presentation contract. Heights are world-space metres,
// relative to world zero, never camera depth or an assumed water surface.
#ifdef __cplusplus
#include <algorithm>
#include <cmath>
#include <cstdint>
namespace metroplex::graphics {
enum class TerrainVisualizationMode : std::uint32_t { None = 0, Contours = 1, Heatmap = 2 };
#define TV_FN inline
#define TV_ABS std::abs
#define TV_FLOOR std::floor
#define TV_MIN std::min
#define TV_MAX std::max
#else
#define TV_FN
#define TV_ABS abs
#define TV_FLOOR floor
#define TV_MIN min
#define TV_MAX max
#endif

struct TerrainElevationColor { float r; float g; float b; };

TV_FN float terrain_visualization_saturate(float x) {
    return TV_MIN(1.0f, TV_MAX(0.0f, x));
}
TV_FN float terrain_visualization_smooth(float a, float b, float x) {
    const float t = terrain_visualization_saturate((x - a) / (b - a));
    return t * t * (3.0f - 2.0f * t);
}
TV_FN TerrainElevationColor terrain_elevation_color(float elevation) {
    // Fixed legend: -50 / 0 / 50 / 200 / 500 / 1500 metres. Keep water's
    // normal rendering: a surface elevation is not a riverbed-depth sample.
    TerrainElevationColor a, b;
    float t;
    if (elevation < 0.0f) {
        a.r = 22.0f; a.g = 52.0f; a.b = 79.0f;
        b.r = 36.0f; b.g = 110.0f; b.b = 112.0f;
        t = terrain_visualization_saturate((elevation + 50.0f) / 50.0f);
    } else if (elevation < 50.0f) {
        a.r = 36.0f; a.g = 110.0f; a.b = 112.0f;
        b.r = 101.0f; b.g = 139.0f; b.b = 73.0f;
        t = elevation / 50.0f;
    } else if (elevation < 200.0f) {
        a.r = 101.0f; a.g = 139.0f; a.b = 73.0f;
        b.r = 182.0f; b.g = 155.0f; b.b = 80.0f;
        t = (elevation - 50.0f) / 150.0f;
    } else if (elevation < 500.0f) {
        a.r = 182.0f; a.g = 155.0f; a.b = 80.0f;
        b.r = 163.0f; b.g = 97.0f; b.b = 62.0f;
        t = (elevation - 200.0f) / 300.0f;
    } else {
        a.r = 163.0f; a.g = 97.0f; a.b = 62.0f;
        b.r = 216.0f; b.g = 210.0f; b.b = 186.0f;
        t = terrain_visualization_saturate((elevation - 500.0f) / 1000.0f);
    }
    TerrainElevationColor result;
    result.r = (a.r + (b.r - a.r) * t) / 255.0f;
    result.g = (a.g + (b.g - a.g) * t) / 255.0f;
    result.b = (a.b + (b.b - a.b) * t) / 255.0f;
    return result;
}
TV_FN float terrain_contour_line(float elevation, float interval, float pixel_height) {
    const float coordinate = elevation / interval + 0.5f;
    const float distance = TV_ABS(coordinate - TV_FLOOR(coordinate) - 0.5f) * interval;
    const float width = TV_MAX(0.002f, pixel_height);
    // An exactly flat plane at a contour elevation must not turn solid ink.
    const float flat_guard = terrain_visualization_smooth(0.0001f, 0.002f, pixel_height);
    // Fade lines before their spacing becomes smaller than a few pixels.
    const float sparse = 1.0f - terrain_visualization_smooth(0.12f, 0.30f, pixel_height / interval);
    return (1.0f - terrain_visualization_smooth(width * 0.35f, width * 1.35f, distance)) *
        flat_guard * sparse;
}
TV_FN float terrain_contour_coverage(float elevation, float pixel_height) {
    const float minor = terrain_contour_line(elevation, 5.0f, pixel_height) * 0.48f;
    const float major = terrain_contour_line(elevation, 25.0f, pixel_height) * 0.76f;
    const float distant = terrain_contour_line(elevation, 125.0f, pixel_height) * 0.84f;
    const float regional = terrain_contour_line(elevation, 625.0f, pixel_height) * 0.90f;
    return TV_MAX(TV_MAX(minor, major), TV_MAX(distant, regional));
}

#undef TV_FN
#undef TV_ABS
#undef TV_FLOOR
#undef TV_MIN
#undef TV_MAX
#ifdef __cplusplus
} // namespace metroplex::graphics
#endif
#endif
