#pragma once

#include "engine/terrain/terrain_heightfield.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace metroplex::terrain {

enum class TerrainEditOperation : std::uint8_t { RaiseLower, Flatten, Smooth };
enum class TerrainBrushFalloff : std::uint8_t { Constant, Linear, Smooth };

struct TerrainBrush {
    TerrainEditOperation operation = TerrainEditOperation::RaiseLower;
    double center_x = 0.0;
    double center_z = 0.0;
    double radius = 1.0;
    double strength = 1.0;
    double target_height = 0.0;
    TerrainBrushFalloff falloff = TerrainBrushFalloff::Smooth;
};

struct TerrainEditResult {
    bool success = false;
    std::vector<TerrainPageCoord> changed_pages;
    std::size_t changed_samples = 0;
    std::size_t rollback_bytes = 0;
    double mutation_ms = 0.0;
    double validation_ms = 0.0;
    std::string error;
};

[[nodiscard]] TerrainEditResult apply_terrain_brush(TerrainHeightfield& terrain, const TerrainBrush& brush);
[[nodiscard]] bool validate_terrain_seams(const TerrainHeightfield& terrain) noexcept;

} // namespace metroplex::terrain
