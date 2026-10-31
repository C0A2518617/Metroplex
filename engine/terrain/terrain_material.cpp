#include "engine/terrain/terrain_material.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace metroplex::terrain {
namespace {
float saturate(float value) noexcept { return std::clamp(value, 0.0F, 1.0F); }

float smoothstep(float edge0, float edge1, float value) noexcept {
    const float span = edge1 - edge0;
    const float t = saturate(span == 0.0F ? 0.0F : (value - edge0) / span);
    return t * t * (3.0F - 2.0F * t);
}

void mix_rgb(float dest[3], const float a[3], const float b[3], float t) noexcept {
    dest[0] = a[0] + (b[0] - a[0]) * t;
    dest[1] = a[1] + (b[1] - a[1]) * t;
    dest[2] = a[2] + (b[2] - a[2]) * t;
}

void scale_rgb(float dest[3], float scale) noexcept {
    dest[0] *= scale;
    dest[1] *= scale;
    dest[2] *= scale;
}

std::uint32_t hash_u32(std::uint32_t value) noexcept {
    value ^= value >> 16U;
    value *= 0x7FEB352DU;
    value ^= value >> 15U;
    value *= 0x846CA68BU;
    value ^= value >> 16U;
    return value;
}

float hash_corner(int x, int z, std::uint32_t seed) noexcept {
    auto h = hash_u32(static_cast<std::uint32_t>(x) ^ seed);
    h = hash_u32(h ^ static_cast<std::uint32_t>(z) * 0x9E3779B9U);
    return static_cast<float>(h) * (1.0F / 4294967295.0F);
}
} // namespace

TerrainMaterialPreset terrain_material_preset(TerrainFixture fixture) noexcept {
    TerrainMaterialPreset preset{};
    if (fixture == TerrainFixture::Coastal || terrain_fixture_is_japan(fixture) || fixture == TerrainFixture::Natural) {
        preset.grass[0] = 0.32F; preset.grass[1] = 0.46F; preset.grass[2] = 0.22F;
        preset.ocean_shore_width = 100.0F;
        preset.lake_shore_width = 10.0F;
        preset.lowland_darken = 0.14F;
        preset.rock_slope_start_deg = 26.0F;
        preset.rock_slope_full_deg = 48.0F;
    } else if (fixture == TerrainFixture::RiverValley) {
        preset.grass[0] = 0.22F; preset.grass[1] = 0.34F; preset.grass[2] = 0.16F;
        preset.wet[0] = 0.14F; preset.wet[1] = 0.22F; preset.wet[2] = 0.12F;
        preset.river_shore_width = 7.0F;
        preset.lowland_darken = 0.16F;
        preset.macro_strength = 0.06F;
    } else if (fixture == TerrainFixture::Ridge) {
        preset.grass[0] = 0.24F; preset.grass[1] = 0.32F; preset.grass[2] = 0.16F;
        preset.rock_slope_start_deg = 16.0F;
        preset.rock_slope_full_deg = 36.0F;
        preset.soil_slope_start_deg = 8.0F;
        preset.soil_slope_full_deg = 22.0F;
        preset.highland_desaturate = 0.34F;
        preset.highland_rock = 0.32F;
        preset.macro_strength = 0.10F;
    } else if (fixture == TerrainFixture::Rolling) {
        preset.rock_slope_start_deg = 18.0F;
        preset.rock_slope_full_deg = 40.0F;
        preset.soil_slope_start_deg = 8.0F;
        preset.soil_slope_full_deg = 24.0F;
        preset.highland_rock = 0.22F;
    } else if (fixture == TerrainFixture::Flat) {
        preset.rock_slope_start_deg = 40.0F;
        preset.rock_slope_full_deg = 60.0F;
        preset.macro_strength = 0.05F;
        preset.medium_strength = 0.03F;
    }
    return preset;
}

float terrain_shore_width(TerrainFixture fixture, WaterBodyType type) noexcept {
    const auto preset=terrain_material_preset(fixture);
    return type==WaterBodyType::Ocean ? preset.ocean_shore_width :
        type==WaterBodyType::River ? preset.river_shore_width : preset.lake_shore_width;
}

float terrain_shore_elevation_proximity(float height, float water_level,
    WaterBodyType type) noexcept {
    if (!std::isfinite(height) || !std::isfinite(water_level)) return 1.F;
    const float rise=type==WaterBodyType::Ocean?6.5F:type==WaterBodyType::Lake?3.F:2.F;
    return saturate((height-water_level-.35F)/(rise-.35F));
}

TerrainMaterialDebugMode parse_terrain_debug_mode(std::string_view name) noexcept {
    if (name == "material" || name == "base" || name == "base-material") return TerrainMaterialDebugMode::BaseMaterial;
    if (name == "height") return TerrainMaterialDebugMode::Height;
    if (name == "slope") return TerrainMaterialDebugMode::Slope;
    if (name == "normal") return TerrainMaterialDebugMode::Normal;
    if (name == "rock") return TerrainMaterialDebugMode::RockFactor;
    if (name == "water" || name == "shore") return TerrainMaterialDebugMode::WaterProximity;
    if (name == "lod") return TerrainMaterialDebugMode::MaterialLod;
    if (name == "macro" || name == "noise") return TerrainMaterialDebugMode::MacroNoise;
    if (name == "curvature") return TerrainMaterialDebugMode::Curvature;
    if (name == "albedo") return TerrainMaterialDebugMode::SurfaceAlbedo;
    if (name == "shadow") return TerrainMaterialDebugMode::ShadowVisibility;
    if (name == "lighting") return TerrainMaterialDebugMode::SceneLighting;
    if (name == "representation") return TerrainMaterialDebugMode::Representation;
    if (name == "depth") return TerrainMaterialDebugMode::SceneDepth;
    if (name == "ao") return TerrainMaterialDebugMode::AmbientOcclusion;
    if (name == "stages") return TerrainMaterialDebugMode::PostStages;
    if (name == "lamp-occlusion") return TerrainMaterialDebugMode::LocalLampOcclusion;
    if (name == "surface-material") return TerrainMaterialDebugMode::SurfaceMaterial;
    if (name == "glazing-radiance") return TerrainMaterialDebugMode::GlazingRadiance;
    if (name == "surface-components") return TerrainMaterialDebugMode::SurfaceComponents;
    if (name == "overview-albedo") return TerrainMaterialDebugMode::OverviewAlbedo;
    return TerrainMaterialDebugMode::None;
}

const char* terrain_debug_mode_name(TerrainMaterialDebugMode mode) noexcept {
    switch (mode) {
    case TerrainMaterialDebugMode::BaseMaterial: return "material";
    case TerrainMaterialDebugMode::Height: return "height";
    case TerrainMaterialDebugMode::Slope: return "slope";
    case TerrainMaterialDebugMode::Normal: return "normal";
    case TerrainMaterialDebugMode::RockFactor: return "rock";
    case TerrainMaterialDebugMode::WaterProximity: return "water";
    case TerrainMaterialDebugMode::MaterialLod: return "lod";
    case TerrainMaterialDebugMode::MacroNoise: return "macro";
    case TerrainMaterialDebugMode::Curvature: return "curvature";
    case TerrainMaterialDebugMode::SurfaceAlbedo: return "albedo";
    case TerrainMaterialDebugMode::ShadowVisibility: return "shadow";
    case TerrainMaterialDebugMode::SceneLighting: return "lighting";
    case TerrainMaterialDebugMode::Representation: return "representation";
    case TerrainMaterialDebugMode::SceneDepth: return "depth";
    case TerrainMaterialDebugMode::AmbientOcclusion: return "ao";
    case TerrainMaterialDebugMode::PostStages: return "stages";
    case TerrainMaterialDebugMode::LocalLampOcclusion: return "lamp-occlusion";
    case TerrainMaterialDebugMode::SurfaceMaterial: return "surface-material";
    case TerrainMaterialDebugMode::GlazingRadiance: return "glazing-radiance";
    case TerrainMaterialDebugMode::SurfaceComponents: return "surface-components";
    case TerrainMaterialDebugMode::OverviewAlbedo: return "overview-albedo";
    default: return "none";
    }
}

std::uint8_t pack_terrain_visual(bool near_water, WaterBodyType type, float proximity01, float curvature01) noexcept {
    std::uint8_t type_bits = 0;
    if (near_water) {
        if (type == WaterBodyType::Ocean) type_bits = 1;
        else if (type == WaterBodyType::Lake) type_bits = 2;
        else type_bits = 3;
    }
    const auto proximity_q = static_cast<std::uint8_t>(std::lround(static_cast<double>(saturate(proximity01)) * 7.0));
    const auto curvature_q = static_cast<std::uint8_t>(std::lround(static_cast<double>(saturate(curvature01)) * 7.0));
    return static_cast<std::uint8_t>((type_bits << 6) | ((proximity_q & 7U) << 3) | (curvature_q & 7U));
}

std::uint8_t pack_terrain_visual_land_cover(TerrainLandCover land_cover,
    float curvature01) noexcept {
    // 7 is deliberately reserved for unclassified legacy terrain. Water is
    // represented by the ordinary wet encoding and must not occur here.
    std::uint8_t cover_bits = 7U;
    switch (land_cover) {
    case TerrainLandCover::Wetland: cover_bits = 0U; break;
    case TerrainLandCover::OpenLand: cover_bits = 1U; break;
    case TerrainLandCover::Grassland: cover_bits = 2U; break;
    case TerrainLandCover::RiparianForest: cover_bits = 3U; break;
    case TerrainLandCover::Forest: cover_bits = 4U; break;
    case TerrainLandCover::SparseForest: cover_bits = 5U; break;
    case TerrainLandCover::Rock: cover_bits = 6U; break;
    default: break;
    }
    const auto curvature_q = static_cast<std::uint8_t>(std::lround(
        static_cast<double>(saturate(curvature01)) * 7.0));
    return static_cast<std::uint8_t>((cover_bits << 3) | (curvature_q & 7U));
}

void unpack_terrain_visual(std::uint8_t packed, bool& near_water, WaterBodyType& type, float& proximity01,
    float& curvature01) noexcept {
    const auto type_bits = static_cast<std::uint8_t>((packed >> 6) & 3U);
    near_water = type_bits != 0U;
    proximity01 = near_water ? static_cast<float>((packed >> 3) & 7U) / 7.0F : 1.0F;
    curvature01 = static_cast<float>(packed & 7U) / 7.0F;
    type = type_bits == 1U ? WaterBodyType::Ocean : type_bits == 2U ? WaterBodyType::Lake : WaterBodyType::River;
}

bool unpack_terrain_visual_land_cover(std::uint8_t packed,
    TerrainLandCover& land_cover) noexcept {
    if (((packed >> 6U) & 3U) != 0U) return false;
    switch ((packed >> 3U) & 7U) {
    case 0U: land_cover = TerrainLandCover::Wetland; return true;
    case 1U: land_cover = TerrainLandCover::OpenLand; return true;
    case 2U: land_cover = TerrainLandCover::Grassland; return true;
    case 3U: land_cover = TerrainLandCover::RiparianForest; return true;
    case 4U: land_cover = TerrainLandCover::Forest; return true;
    case 5U: land_cover = TerrainLandCover::SparseForest; return true;
    case 6U: land_cover = TerrainLandCover::Rock; return true;
    default: return false;
    }
}

float terrain_hash01(float world_x, float world_z, std::uint64_t seed, float scale) noexcept {
    if (!(scale > 0.0F) || !std::isfinite(world_x) || !std::isfinite(world_z)) return 0.5F;
    const float gx = world_x / scale;
    const float gz = world_z / scale;
    const auto ix = static_cast<int>(std::floor(gx));
    const auto iz = static_cast<int>(std::floor(gz));
    const float fx = gx - static_cast<float>(ix);
    const float fz = gz - static_cast<float>(iz);
    const float tx = fx * fx * (3.0F - 2.0F * fx);
    const float tz = fz * fz * (3.0F - 2.0F * fz);
    const auto seed32 = static_cast<std::uint32_t>(seed ^ (seed >> 32U));
    const float a = hash_corner(ix, iz, seed32);
    const float b = hash_corner(ix + 1, iz, seed32);
    const float c = hash_corner(ix, iz + 1, seed32);
    const float d = hash_corner(ix + 1, iz + 1, seed32);
    const float ab = a + (b - a) * tx;
    const float cd = c + (d - c) * tx;
    return ab + (cd - ab) * tz;
}

float terrain_slope_degrees(float normal_x, float normal_y, float normal_z) noexcept {
    const float nlen = std::sqrt(normal_x * normal_x + normal_y * normal_y + normal_z * normal_z);
    if (!(nlen > 1.0e-5F)) return 0.0F;
    const float ny = normal_y / nlen;
    const float horiz = std::sqrt(std::max(0.0F, 1.0F - ny * ny));
    return std::atan2(horiz, std::max(0.0F, ny)) * (180.0F / 3.14159265F);
}

float terrain_material_lod(float camera_world_height) noexcept {
    if (!std::isfinite(camera_world_height) || camera_world_height <= 0.0F) return 0.0F;
    const float medium = smoothstep(18.0F, 48.0F, camera_world_height);
    const float far = smoothstep(48.0F, 140.0F, camera_world_height);
    const float extreme = smoothstep(140.0F, 420.0F, camera_world_height);
    return saturate(medium * 0.35F + far * 0.40F + extreme * 0.25F);
}

TerrainMaterialSample evaluate_terrain_material(const TerrainMaterialInput& input) noexcept {
    TerrainMaterialSample sample{};
    const auto preset = terrain_material_preset(input.fixture);
    const float nx = input.normal_x;
    const float ny = input.normal_y;
    const float nz = input.normal_z;
    const float nlen = std::sqrt(nx * nx + ny * ny + nz * nz);
    const float inv = nlen > 1.0e-5F ? 1.0F / nlen : 1.0F;
    const float nxx = nx * inv;
    const float nyy = ny * inv;
    const float nzz = nz * inv;
    sample.slope_degrees = terrain_slope_degrees(nxx, nyy, nzz);
    sample.curvature = saturate(input.curvature);
    sample.water_proximity = saturate(input.water_proximity);
    sample.lod = terrain_material_lod(input.camera_world_height);
    sample.macro_noise = terrain_hash01(input.world_x, input.world_z, input.seed, 160.0F);
    sample.medium_noise = terrain_hash01(input.world_x + 19.0F, input.world_z - 7.0F, input.seed ^ 0xA5A5A5A5ULL, 12.0F);
    const float far_macro = terrain_hash01(input.world_x - 11.0F, input.world_z + 23.0F, input.seed ^ 0xC3C3C3C3ULL, 320.0F);
    sample.altitude = input.height - input.water_level;

    sample.rock = smoothstep(preset.rock_slope_start_deg, preset.rock_slope_full_deg, sample.slope_degrees);
    sample.soil = smoothstep(preset.soil_slope_start_deg, preset.soil_slope_full_deg, sample.slope_degrees) * (1.0F - sample.rock);
    const float highland = smoothstep(6.0F, 18.0F, sample.altitude);
    sample.rock = saturate(sample.rock + highland * preset.highland_rock * (0.75F + sample.lod * 0.35F));
    const bool river=input.water_type==WaterBodyType::River;
    const float shore_patch=terrain_hash01(input.world_x,input.world_z,
        input.seed^0x53484f52ULL,36.F);
    const float shore_grain=terrain_hash01(input.world_x,input.world_z,
        input.seed^0x42454143ULL,9.F);
    const float width_fraction=.66F+.24F*shore_patch+.10F*shore_grain;
    const float distance=std::max(sample.water_proximity,
        terrain_shore_elevation_proximity(input.height,input.water_level,input.water_type));
    const float gentle=1.F-smoothstep(river?10.F:12.F,river?25.F:28.F,sample.slope_degrees);
    // Nearby low elevation alone does not imply a beach. Preserve the same
    // world-space footprint at every LOD, and completely reject steep cliffs.
    const bool ocean=input.water_type==WaterBodyType::Ocean;
    sample.shore=input.near_water ? (1.F-smoothstep(ocean?.32F+.24F*shore_patch:.03F,
        ocean?.90F+.10F*shore_grain:width_fraction,distance))*gentle : 0.F;
    const float soil_apron=input.near_water ? .30F*(1.F-smoothstep(.1F,1.F,distance))*
        gentle*(1.F-sample.shore)*(1.F-sample.rock) : 0.F;
    sample.soil=std::min(1.F-sample.rock,sample.soil+soil_apron);
    if(river) {
        const float deposit=(1.F-smoothstep(7.F,28.F,sample.slope_degrees))*
            (.68F+(.5F-sample.curvature)*.36F);
        sample.shore*=saturate(.38F+deposit*.62F);
    }
    sample.soil = sample.soil * (1.0F - sample.shore);
    sample.rock = sample.rock * (1.0F - sample.shore);
    sample.grass = saturate(1.0F - sample.soil - sample.rock - sample.shore);

    float color[3]{};
    mix_rgb(color, preset.grass, preset.soil, sample.soil / std::max(1.0e-4F, sample.grass + sample.soil));
    mix_rgb(color, color, preset.rock, sample.rock);
    const float alluvium[3]{.39F,.36F,.25F};
    mix_rgb(color, color, river ? alluvium : preset.shore, sample.shore);
    const float wet = sample.shore * (input.water_type == WaterBodyType::River ? 0.65F : 0.45F);
    mix_rgb(color, color, preset.wet, wet);
    const float lowland = (1.0F - smoothstep(0.5F, 4.0F, sample.altitude)) * preset.lowland_darken;
    scale_rgb(color, 1.0F - lowland);
    const float desat = highland * preset.highland_desaturate;
    const float luma = color[0] * 0.30F + color[1] * 0.59F + color[2] * 0.11F;
    color[0] = color[0] + (luma - color[0]) * desat;
    color[1] = color[1] + (luma - color[1]) * desat;
    color[2] = color[2] + (luma - color[2]) * desat;
    const float detail = 1.0F - sample.lod;
    const float macro = 0.92F + sample.macro_noise * (preset.macro_strength * 2.0F) * (1.0F - sample.lod * 0.55F);
    const float regional = 0.94F + far_macro * (preset.macro_strength * 1.6F);
    const float medium = 1.0F + (sample.medium_noise - 0.5F) * preset.medium_strength * 2.0F * detail;
    scale_rgb(color, macro * regional * medium);
    const float valley = (0.78F + sample.curvature * 0.22F) * (1.0F - sample.lod * 0.45F) + sample.lod * 0.45F;
    scale_rgb(color, valley);
    color[0] = saturate(color[0]);
    color[1] = saturate(color[1]);
    color[2] = saturate(color[2]);
    std::memcpy(sample.albedo, color, sizeof(color));

    const float sun_x = -0.35F, sun_y = 0.82F, sun_z = -0.42F;
    const float sun_len = std::sqrt(sun_x * sun_x + sun_y * sun_y + sun_z * sun_z);
    const float ndotl = saturate((nxx * sun_x + nyy * sun_y + nzz * sun_z) / sun_len);
    const float hemi = saturate(nyy * 0.5F + 0.5F);
    const float lighting = 0.30F + hemi * 0.20F + ndotl * 0.68F;
    sample.lit[0] = saturate(color[0] * lighting);
    sample.lit[1] = saturate(color[1] * lighting);
    sample.lit[2] = saturate(color[2] * lighting);

    if (sample.shore >= sample.rock && sample.shore >= sample.soil && sample.shore >= sample.grass) sample.surface = TerrainSurfaceClass::Shore;
    else if (sample.rock >= sample.soil && sample.rock >= sample.grass) sample.surface = TerrainSurfaceClass::Rock;
    else if (sample.soil >= sample.grass) sample.surface = TerrainSurfaceClass::Soil;
    else sample.surface = TerrainSurfaceClass::Grass;

    std::memcpy(sample.debug, sample.lit, sizeof(sample.lit));
    switch (input.debug) {
    case TerrainMaterialDebugMode::BaseMaterial:
        sample.debug[0] = sample.soil * 0.55F + sample.rock * 0.55F + sample.shore * 0.85F;
        sample.debug[1] = sample.grass * 0.75F + sample.soil * 0.35F + sample.shore * 0.70F;
        sample.debug[2] = sample.rock * 0.55F;
        break;
    case TerrainMaterialDebugMode::Height: {
        const float t = saturate((sample.altitude + 8.0F) / 24.0F);
        sample.debug[0] = t; sample.debug[1] = 0.20F + t * 0.55F; sample.debug[2] = 1.0F - t;
        break;
    }
    case TerrainMaterialDebugMode::Slope: {
        const float t = saturate(sample.slope_degrees / 45.0F);
        sample.debug[0] = t; sample.debug[1] = 1.0F - t * 0.65F; sample.debug[2] = 0.08F;
        break;
    }
    case TerrainMaterialDebugMode::Normal:
        sample.debug[0] = nxx * 0.5F + 0.5F;
        sample.debug[1] = nyy * 0.5F + 0.5F;
        sample.debug[2] = nzz * 0.5F + 0.5F;
        break;
    case TerrainMaterialDebugMode::RockFactor:
        sample.debug[0] = sample.debug[1] = sample.debug[2] = sample.rock;
        break;
    case TerrainMaterialDebugMode::WaterProximity: {
        const float t = 1.0F - sample.water_proximity;
        const float shore_t = std::max(t, sample.shore);
        sample.debug[0] = 0.10F + shore_t * 0.20F;
        sample.debug[1] = 0.25F + shore_t * 0.45F;
        sample.debug[2] = 0.35F + shore_t * 0.55F;
        break;
    }
    case TerrainMaterialDebugMode::MaterialLod:
        sample.debug[0] = sample.lod; sample.debug[1] = 1.0F - sample.lod; sample.debug[2] = 0.15F;
        break;
    case TerrainMaterialDebugMode::MacroNoise:
        sample.debug[0] = sample.debug[1] = sample.debug[2] = sample.macro_noise;
        break;
    case TerrainMaterialDebugMode::Curvature:
        sample.debug[0] = sample.curvature; sample.debug[1] = sample.curvature * 0.85F; sample.debug[2] = 0.20F;
        break;
    default:
        break;
    }
    return sample;
}

} // namespace metroplex::terrain
