#pragma once

#include "engine/terrain/terrain_heightfield.h"
#include "engine/terrain/water_geography.h"

#include <cstdint>
#include <string_view>

namespace metroplex::terrain {

enum class TerrainMaterialDebugMode : std::uint8_t {
    None = 0,
    BaseMaterial,
    Height,
    Slope,
    Normal,
    RockFactor,
    WaterProximity,
    MaterialLod,
    MacroNoise,
    Curvature,
    SurfaceAlbedo,
    ShadowVisibility,
    SceneLighting,
    Representation,
    SceneDepth,
    AmbientOcclusion,
    PostStages,
    LocalLampOcclusion,
    SurfaceMaterial,
    GlazingRadiance,
    SurfaceComponents,
    OverviewAlbedo,
    Count
};

enum class TerrainSurfaceClass : std::uint8_t { Grass, Soil, Rock, Shore };

struct TerrainMaterialPreset {
    float grass[3]{0.27F, 0.38F, 0.18F};
    float soil[3]{0.36F, 0.27F, 0.16F};
    float rock[3]{0.38F, 0.37F, 0.36F};
    float shore[3]{0.62F, 0.54F, 0.34F};
    float wet[3]{0.18F, 0.24F, 0.14F};
    float rock_slope_start_deg = 22.0F;
    float rock_slope_full_deg = 44.0F;
    float soil_slope_start_deg = 12.0F;
    float soil_slope_full_deg = 28.0F;
    float ocean_shore_width = 14.0F;
    float lake_shore_width = 8.0F;
    float river_shore_width = 4.5F;
    float lowland_darken = 0.08F;
    float highland_desaturate = 0.22F;
    float highland_rock = 0.18F;
    float macro_strength = 0.08F;
    float medium_strength = 0.05F;
};

struct TerrainMaterialSample {
    float grass = 1.0F;
    float soil = 0.0F;
    float rock = 0.0F;
    float shore = 0.0F;
    float slope_degrees = 0.0F;
    float altitude = 0.0F;
    float macro_noise = 0.5F;
    float medium_noise = 0.5F;
    float lod = 0.0F;
    float curvature = 0.5F;
    float water_proximity = 1.0F;
    float albedo[3]{0.27F, 0.38F, 0.18F};
    float lit[3]{0.27F, 0.38F, 0.18F};
    float debug[3]{0.27F, 0.38F, 0.18F};
    TerrainSurfaceClass surface = TerrainSurfaceClass::Grass;
};

struct TerrainMaterialInput {
    float world_x = 0.0F;
    float world_z = 0.0F;
    float height = 0.0F;
    float normal_x = 0.0F;
    float normal_y = 1.0F;
    float normal_z = 0.0F;
    float water_level = 0.0F;
    float water_proximity = 1.0F;
    float curvature = 0.5F;
    WaterBodyType water_type = WaterBodyType::Lake;
    bool near_water = false;
    TerrainFixture fixture = TerrainFixture::Rolling;
    std::uint64_t seed = 0;
    float camera_world_height = 32.0F;
    TerrainMaterialDebugMode debug = TerrainMaterialDebugMode::None;
};

[[nodiscard]] TerrainMaterialPreset terrain_material_preset(TerrainFixture fixture) noexcept;
[[nodiscard]] TerrainMaterialDebugMode parse_terrain_debug_mode(std::string_view name) noexcept;
[[nodiscard]] const char* terrain_debug_mode_name(TerrainMaterialDebugMode mode) noexcept;

[[nodiscard]] std::uint8_t pack_terrain_visual(bool near_water, WaterBodyType type, float proximity01,
    float curvature01) noexcept;
// Dry vertices do not need water proximity, so V4 uses those three bits for
// authored land cover. Legacy callers retain the all-ones neutral code.
[[nodiscard]] std::uint8_t pack_terrain_visual_land_cover(TerrainLandCover land_cover,
    float curvature01) noexcept;
void unpack_terrain_visual(std::uint8_t packed, bool& near_water, WaterBodyType& type, float& proximity01,
    float& curvature01) noexcept;
[[nodiscard]] bool unpack_terrain_visual_land_cover(std::uint8_t packed,
    TerrainLandCover& land_cover) noexcept;

// Shared CPU/render packing contract. Width is horizontal metres; elevation
// eligibility is relative to the actual adjacent water body, including lakes.
[[nodiscard]] float terrain_shore_width(TerrainFixture fixture, WaterBodyType type) noexcept;
[[nodiscard]] float terrain_shore_elevation_proximity(float height, float water_level,
    WaterBodyType type) noexcept;

[[nodiscard]] float terrain_hash01(float world_x, float world_z, std::uint64_t seed, float scale) noexcept;
[[nodiscard]] float terrain_slope_degrees(float normal_x, float normal_y, float normal_z) noexcept;
[[nodiscard]] float terrain_material_lod(float camera_world_height) noexcept;
[[nodiscard]] TerrainMaterialSample evaluate_terrain_material(const TerrainMaterialInput& input) noexcept;

inline constexpr std::size_t terrain_material_texture_bytes = 0;

} // namespace metroplex::terrain
