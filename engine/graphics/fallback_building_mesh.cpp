#include "engine/graphics/fallback_building_mesh.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <string_view>

namespace metroplex::graphics {
namespace {

constexpr float pi = 3.14159265358979323846F;

struct LocalMesh {
    std::vector<FallbackBuildingMeshVertex> vertices;
    std::vector<std::uint32_t> indices;
};

using Surface = FallbackBuildingSurface;

std::uint32_t surface_value(Surface surface) noexcept {
    return static_cast<std::uint32_t>(surface);
}

void append_quad(LocalMesh& mesh,
    const std::array<float, 3U>& a, const std::array<float, 3U>& b,
    const std::array<float, 3U>& c, const std::array<float, 3U>& d,
    Surface surface) {
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.vertices.push_back({a, {0.0F, 1.0F}, surface_value(surface)});
    mesh.vertices.push_back({b, {1.0F, 1.0F}, surface_value(surface)});
    mesh.vertices.push_back({c, {1.0F, 0.0F}, surface_value(surface)});
    mesh.vertices.push_back({d, {0.0F, 0.0F}, surface_value(surface)});
    mesh.indices.insert(mesh.indices.end(),
        {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
}

void append_triangle(LocalMesh& mesh,
    const std::array<float, 3U>& a, const std::array<float, 3U>& b,
    const std::array<float, 3U>& c, Surface surface) {
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.vertices.push_back({a, {0.0F, 1.0F}, surface_value(surface)});
    mesh.vertices.push_back({b, {1.0F, 1.0F}, surface_value(surface)});
    mesh.vertices.push_back({c, {0.5F, 0.0F}, surface_value(surface)});
    mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U});
}

void append_box(LocalMesh& mesh, float x0, float y0, float z0,
    float x1, float y1, float z1, Surface surface) {
    append_quad(mesh, {x0,y0,z0}, {x1,y0,z0}, {x1,y1,z0}, {x0,y1,z0}, surface);
    append_quad(mesh, {x1,y0,z1}, {x0,y0,z1}, {x0,y1,z1}, {x1,y1,z1}, surface);
    append_quad(mesh, {x0,y0,z1}, {x0,y0,z0}, {x0,y1,z0}, {x0,y1,z1}, surface);
    append_quad(mesh, {x1,y0,z0}, {x1,y0,z1}, {x1,y1,z1}, {x1,y1,z0}, surface);
    append_quad(mesh, {x0,y1,z0}, {x1,y1,z0}, {x1,y1,z1}, {x0,y1,z1}, surface);
    append_quad(mesh, {x0,y0,z1}, {x1,y0,z1}, {x1,y0,z0}, {x0,y0,z0}, surface);
}

void append_cylinder(LocalMesh& mesh, float center_x, float bottom_y,
    float center_z, float radius, float height, std::uint32_t sides,
    Surface surface) {
    sides = std::max(5U, sides);
    for (std::uint32_t side = 0U; side < sides; ++side) {
        const auto next = (side + 1U) % sides;
        const float angle0 = 2.0F * pi * static_cast<float>(side) /
            static_cast<float>(sides);
        const float angle1 = 2.0F * pi * static_cast<float>(next) /
            static_cast<float>(sides);
        const float x0 = center_x + std::cos(angle0) * radius;
        const float z0 = center_z + std::sin(angle0) * radius;
        const float x1 = center_x + std::cos(angle1) * radius;
        const float z1 = center_z + std::sin(angle1) * radius;
        append_quad(mesh, {x0,bottom_y,z0}, {x1,bottom_y,z1},
            {x1,bottom_y + height,z1}, {x0,bottom_y + height,z0}, surface);
        append_triangle(mesh, {center_x,bottom_y + height,center_z},
            {x0,bottom_y + height,z0}, {x1,bottom_y + height,z1}, surface);
    }
}

std::uint32_t density_rank(const BuildingArchetype& asset) noexcept {
    const auto low = static_cast<std::uint8_t>(BuildingDensityMask::Low);
    const auto medium = static_cast<std::uint8_t>(BuildingDensityMask::Medium);
    const auto high = static_cast<std::uint8_t>(BuildingDensityMask::High);
    if ((asset.density_mask & high) != 0U &&
        ((asset.density_mask & medium) == 0U || asset.height >= 24.0F)) return 2U;
    if ((asset.density_mask & medium) != 0U) return 1U;
    return (asset.density_mask & low) != 0U ? 0U : 1U;
}

float body_top(const BuildingArchetype& asset) noexcept {
    if (asset.roof == BuildingRoofFamily::Pitched ||
        asset.roof == BuildingRoofFamily::Tile) return 0.74F;
    if (asset.roof == BuildingRoofFamily::Industrial) return 0.86F;
    return 0.93F;
}

void append_foundation(LocalMesh& mesh) {
    append_box(mesh, -0.50F, -1.0F, -0.50F, 0.50F, 0.0F, 0.50F,
        Surface::Foundation);
}

void append_massing(LocalMesh& mesh, const BuildingArchetype& asset) {
    const float top = body_top(asset);
    const float profile = static_cast<float>(asset.id % 3U) * 0.012F;
    switch (asset.shape) {
    case BuildingShapeFamily::Rectangle:
        append_box(mesh, -0.46F + profile, 0.0F, -0.44F,
            0.46F - profile, top, 0.44F, Surface::Wall);
        break;
    case BuildingShapeFamily::LShape:
        // Local +Z is the road edge. Keep the full-width wing on that edge so
        // the entrance/window contract and the silhouette describe the same L.
        append_box(mesh, -0.47F, 0.0F, 0.05F, 0.47F, top, 0.45F,
            Surface::Wall);
        append_box(mesh, -0.47F, 0.0F, -0.44F, -0.06F + profile,
            top * 0.94F, 0.05F, Surface::Wall);
        break;
    case BuildingShapeFamily::Stepped:
        append_box(mesh, -0.47F, 0.0F, -0.45F, 0.47F, top * 0.42F,
            0.45F, Surface::Wall);
        append_box(mesh, -0.40F, top * 0.42F, -0.38F, 0.40F,
            top * 0.73F, 0.38F, Surface::Wall);
        append_box(mesh, -0.32F + profile, top * 0.73F, -0.31F,
            0.32F - profile, top, 0.31F, Surface::Wall);
        break;
    case BuildingShapeFamily::PodiumTower:
        append_box(mesh, -0.49F, 0.0F, -0.47F, 0.49F, 0.22F,
            0.47F, Surface::Wall);
        append_box(mesh, -0.31F + profile, 0.22F, -0.33F,
            0.31F - profile, top, 0.33F, Surface::Wall);
        break;
    case BuildingShapeFamily::TwinBlock:
        append_box(mesh, -0.46F, 0.0F, -0.40F, -0.05F,
            top * 0.96F, 0.40F, Surface::Wall);
        append_box(mesh, 0.05F, 0.0F, -0.40F, 0.46F,
            top, 0.40F, Surface::Wall);
        append_box(mesh, -0.11F, 0.0F, -0.18F, 0.11F,
            top * 0.30F, 0.18F, Surface::Wall);
        break;
    case BuildingShapeFamily::ShallowWarehouse:
        append_box(mesh, -0.49F, 0.0F, -0.46F, 0.49F, top,
            0.46F, Surface::Wall);
        break;
    case BuildingShapeFamily::PitchedHouse:
        append_box(mesh, -0.44F + profile, 0.0F, -0.41F,
            0.44F - profile, top, 0.41F, Surface::Wall);
        break;
    }
}

void append_roof_slab(LocalMesh& mesh, float x0, float y, float z0,
    float x1, float z1, Surface surface = Surface::Roof) {
    append_box(mesh, x0, y, z0, x1, y + 0.025F, z1, surface);
}

void append_flat_roof(LocalMesh& mesh, const BuildingArchetype& asset,
    bool detailed) {
    const float top = body_top(asset);
    const float profile = static_cast<float>(asset.id % 3U) * 0.012F;
    float half_x = 0.47F;
    float half_z = 0.45F;
    switch (asset.shape) {
    case BuildingShapeFamily::LShape:
        append_roof_slab(mesh, -0.48F, top, 0.04F, 0.48F, 0.46F);
        append_roof_slab(mesh, -0.48F, top * 0.94F, -0.45F,
            -0.05F + profile, 0.05F);
        return;
    case BuildingShapeFamily::Stepped:
        // All three exposed terraces are roof surfaces; the upper masses hide
        // the covered center of each lower slab.
        append_roof_slab(mesh, -0.48F, top * 0.42F, -0.46F, 0.48F, 0.46F);
        append_roof_slab(mesh, -0.41F, top * 0.73F, -0.39F, 0.41F, 0.39F);
        append_roof_slab(mesh, -0.33F + profile, top, -0.32F,
            0.33F - profile, 0.32F);
        return;
    case BuildingShapeFamily::PodiumTower:
        append_roof_slab(mesh, -0.50F, 0.22F, -0.48F, 0.50F, 0.48F);
        append_roof_slab(mesh, -0.32F + profile, top, -0.34F,
            0.32F - profile, 0.34F);
        return;
    case BuildingShapeFamily::TwinBlock:
        append_roof_slab(mesh, -0.47F, top * 0.96F, -0.41F, -0.04F, 0.41F);
        append_roof_slab(mesh, 0.04F, top, -0.41F, 0.47F, 0.41F);
        append_roof_slab(mesh, -0.12F, top * 0.30F, -0.19F, 0.12F, 0.19F);
        return;
    case BuildingShapeFamily::ShallowWarehouse:
        half_x = 0.50F;
        half_z = 0.47F;
        break;
    case BuildingShapeFamily::PitchedHouse:
        half_x = 0.45F;
        half_z = 0.42F;
        break;
    case BuildingShapeFamily::Rectangle:
        break;
    }
    append_roof_slab(mesh, -half_x, top, -half_z, half_x, half_z);
    if (!detailed) return;
    constexpr float parapet_height = 0.035F;
    constexpr float parapet_width = 0.018F;
    append_box(mesh, -half_x, top + 0.025F, -half_z, half_x,
        top + 0.025F + parapet_height, -half_z + parapet_width, Surface::Roof);
    append_box(mesh, -half_x, top + 0.025F, half_z - parapet_width, half_x,
        top + 0.025F + parapet_height, half_z, Surface::Roof);
    append_box(mesh, -half_x, top + 0.025F, -half_z, -half_x + parapet_width,
        top + 0.025F + parapet_height, half_z, Surface::Roof);
    append_box(mesh, half_x - parapet_width, top + 0.025F, -half_z, half_x,
        top + 0.025F + parapet_height, half_z, Surface::Roof);
}

void append_gable_roof(LocalMesh& mesh, const BuildingArchetype& asset) {
    const float eave = body_top(asset);
    const float half_x = asset.shape == BuildingShapeFamily::PitchedHouse ? 0.47F : 0.49F;
    const float half_z = asset.shape == BuildingShapeFamily::PitchedHouse ? 0.44F : 0.47F;
    append_quad(mesh, {-half_x,eave,-half_z}, {0.0F,1.03F,-half_z},
        {0.0F,1.03F,half_z}, {-half_x,eave,half_z}, Surface::TileRoof);
    append_quad(mesh, {0.0F,1.03F,-half_z}, {half_x,eave,-half_z},
        {half_x,eave,half_z}, {0.0F,1.03F,half_z}, Surface::TileRoof);
    append_triangle(mesh, {-half_x,eave,-half_z}, {half_x,eave,-half_z},
        {0.0F,1.03F,-half_z}, Surface::Wall);
    append_triangle(mesh, {half_x,eave,half_z}, {-half_x,eave,half_z},
        {0.0F,1.03F,half_z}, Surface::Wall);
}

void append_hip_section(LocalMesh& mesh, float x0, float x1, float z0,
    float z1, float eave, float peak) {
    const float center_x = (x0 + x1) * 0.5F;
    const float center_z = (z0 + z1) * 0.5F;
    const float ridge_half = (z1 - z0) * 0.18F;
    append_triangle(mesh, {x0,eave,z0}, {x1,eave,z0},
        {center_x,peak,center_z - ridge_half}, Surface::TileRoof);
    append_triangle(mesh, {x1,eave,z1}, {x0,eave,z1},
        {center_x,peak,center_z + ridge_half}, Surface::TileRoof);
    append_quad(mesh, {x0,eave,z1}, {x0,eave,z0},
        {center_x,peak,center_z - ridge_half},
        {center_x,peak,center_z + ridge_half}, Surface::TileRoof);
    append_quad(mesh, {x1,eave,z0}, {x1,eave,z1},
        {center_x,peak,center_z + ridge_half},
        {center_x,peak,center_z - ridge_half}, Surface::TileRoof);
}

void append_hip_roof(LocalMesh& mesh, const BuildingArchetype& asset) {
    const float eave = body_top(asset);
    if (asset.shape == BuildingShapeFamily::LShape) {
        const float profile = static_cast<float>(asset.id % 3U) * 0.012F;
        append_hip_section(mesh, -0.49F, 0.49F, 0.03F, 0.47F,
            eave, 1.02F);
        append_hip_section(mesh, -0.49F, -0.04F + profile, -0.46F,
            0.04F, eave * 0.94F, eave * 0.94F + 0.20F);
        return;
    }
    append_hip_section(mesh, -0.49F, 0.49F, -0.46F, 0.46F,
        eave, 1.02F);
}

void append_industrial_bays(LocalMesh& mesh, const BuildingArchetype& asset,
    float x_min, float x_max, float z_min, float z_max, float eave,
    std::uint32_t bay_count, bool /*detailed*/) {
    const float width = (x_max - x_min) / static_cast<float>(bay_count);
    for (std::uint32_t bay = 0U; bay < bay_count; ++bay) {
        const float x0 = x_min + width * static_cast<float>(bay);
        const float x1 = x0 + width;
        const float ridge = (x0 + x1) * 0.5F;
        const float ridge_y = 0.97F + static_cast<float>((bay + asset.id) & 1U) * 0.025F;
        append_quad(mesh, {x0,eave,z_min}, {ridge,ridge_y,z_min},
            {ridge,ridge_y,z_max}, {x0,eave,z_max}, Surface::MetalRoof);
        append_quad(mesh, {ridge,ridge_y,z_min}, {x1,eave,z_min},
            {x1,eave,z_max}, {ridge,ridge_y,z_max}, Surface::MetalRoof);
        append_triangle(mesh, {x0,eave,z_min}, {x1,eave,z_min},
            {ridge,ridge_y,z_min}, Surface::Wall);
        append_triangle(mesh, {x1,eave,z_max}, {x0,eave,z_max},
            {ridge,ridge_y,z_max}, Surface::Wall);
    }
}

void append_industrial_roof(LocalMesh& mesh, const BuildingArchetype& asset,
    bool detailed) {
    const float eave = body_top(asset);
    if (asset.shape == BuildingShapeFamily::TwinBlock) {
        append_industrial_bays(mesh, asset, -0.47F, -0.04F, -0.41F,
            0.41F, eave * 0.96F, 2U, detailed);
        append_industrial_bays(mesh, asset, 0.04F, 0.47F, -0.41F,
            0.41F, eave, 2U, detailed);
        append_roof_slab(mesh, -0.12F, eave * 0.30F, -0.19F, 0.12F,
            0.19F, Surface::MetalRoof);
        return;
    }
    const std::uint32_t bay_count = std::clamp<std::uint32_t>(
        2U + static_cast<std::uint32_t>(asset.id % 3U), 2U, 4U);
    append_industrial_bays(mesh, asset, -0.49F, 0.49F, -0.47F,
        0.47F, eave, bay_count, detailed);
}

void append_roof(LocalMesh& mesh, const BuildingArchetype& asset,
    bool detailed) {
    switch (asset.roof) {
    case BuildingRoofFamily::Flat: append_flat_roof(mesh, asset, detailed); break;
    case BuildingRoofFamily::Pitched: append_gable_roof(mesh, asset); break;
    case BuildingRoofFamily::Industrial: append_industrial_roof(mesh, asset, detailed); break;
    case BuildingRoofFamily::Tile: append_hip_roof(mesh, asset); break;
    }
}

struct Frontage {
    float center_x = 0.0F;
    float half_width = 0.42F;
    float z = 0.445F;
};

Frontage frontage_at(const BuildingArchetype& asset, float y) noexcept {
    switch (asset.shape) {
    case BuildingShapeFamily::Stepped:
        if (y > 0.68F) return {0.0F, 0.28F, 0.315F};
        if (y > 0.38F) return {0.0F, 0.36F, 0.385F};
        return {0.0F, 0.43F, 0.455F};
    case BuildingShapeFamily::PodiumTower:
        return y > 0.20F ? Frontage{0.0F,0.27F,0.335F} :
            Frontage{0.0F,0.45F,0.475F};
    case BuildingShapeFamily::ShallowWarehouse:
        return {0.0F,0.46F,0.465F};
    case BuildingShapeFamily::PitchedHouse:
        return {0.0F,0.39F,0.415F};
    case BuildingShapeFamily::TwinBlock:
        return {0.0F,0.42F,0.405F};
    case BuildingShapeFamily::LShape:
        return {0.0F,0.43F,0.455F};
    case BuildingShapeFamily::Rectangle:
        return {0.0F,0.42F,0.445F};
    }
    return {};
}

void append_panel(LocalMesh& mesh, float x, float y, float z,
    float half_width, float half_height, Surface surface) {
    append_box(mesh, x - half_width, y - half_height, z,
        x + half_width, y + half_height, z + 0.006F, surface);
}

void append_window_row(LocalMesh& mesh, const BuildingArchetype& asset,
    float y, std::uint32_t columns, float height_scale = 1.0F) {
    const auto frontage = frontage_at(asset, y);
    if (asset.shape == BuildingShapeFamily::TwinBlock) {
        for (const float center : {-0.255F, 0.255F}) {
            const std::uint32_t local_columns = std::max(1U, columns / 2U);
            const float step = 0.30F / static_cast<float>(local_columns);
            for (std::uint32_t column = 0U; column < local_columns; ++column) {
                const float x = center - 0.15F + step *
                    (static_cast<float>(column) + 0.5F);
                append_panel(mesh, x, y, frontage.z, step * 0.31F,
                    0.026F * height_scale, Surface::Window);
            }
        }
        return;
    }
    const float usable = frontage.half_width * 2.0F;
    const float step = usable / static_cast<float>(columns);
    for (std::uint32_t column = 0U; column < columns; ++column) {
        const float x = frontage.center_x - frontage.half_width + step *
            (static_cast<float>(column) + 0.5F);
        append_panel(mesh, x, y, frontage.z, step * 0.31F,
            0.026F * height_scale, Surface::Window);
    }
}

void append_entrance(LocalMesh& mesh, const BuildingArchetype& asset,
    float x = 0.0F, float width = 0.085F, float height = 0.16F) {
    const auto frontage = frontage_at(asset, height * 0.5F);
    append_panel(mesh, x, height * 0.5F, frontage.z + 0.002F,
        width, height * 0.5F, Surface::Entrance);
}

void append_storefront(LocalMesh& mesh, const BuildingArchetype& asset,
    bool medium) {
    const auto frontage = frontage_at(asset, 0.13F);
    const std::uint32_t bays = medium ? 2U : 3U + static_cast<std::uint32_t>(asset.id & 1U);
    const float step = frontage.half_width * 2.0F / static_cast<float>(bays);
    for (std::uint32_t bay = 0U; bay < bays; ++bay) {
        const float x = -frontage.half_width + step *
            (static_cast<float>(bay) + 0.5F);
        const bool door = bay == bays / 2U;
        append_panel(mesh, x, 0.13F, frontage.z + 0.003F,
            step * (door ? 0.27F : 0.39F), door ? 0.13F : 0.09F,
            door ? Surface::Entrance : Surface::Window);
    }
}

void append_residential_facade(LocalMesh& mesh, const BuildingArchetype& asset,
    bool medium) {
    const auto floors = std::clamp<std::uint32_t>(static_cast<std::uint32_t>(
        std::lround(asset.height / std::max(2.4F, asset.floor_height))), 1U, 10U);
    const auto rows = medium ? std::min(2U, floors) : std::min(8U, floors);
    const auto columns = medium ? 2U : 2U + density_rank(asset) +
        static_cast<std::uint32_t>(asset.id & 1U);
    const float top = body_top(asset) - 0.07F;
    for (std::uint32_t row = 0U; row < rows; ++row) {
        const float y = 0.12F + (top - 0.12F) *
            (static_cast<float>(row) + 0.5F) / static_cast<float>(rows);
        append_window_row(mesh, asset, y, columns, medium ? 1.35F : 1.0F);
    }
    append_entrance(mesh, asset, asset.shape == BuildingShapeFamily::TwinBlock ?
        -0.255F : 0.0F);
}

void append_office_facade(LocalMesh& mesh, const BuildingArchetype& asset,
    bool medium) {
    const auto floors = std::clamp<std::uint32_t>(static_cast<std::uint32_t>(
        std::lround(asset.height / std::max(2.6F, asset.floor_height))), 2U, 12U);
    const auto rows = medium ? 2U : std::min(9U, floors);
    const auto columns = medium ? 2U : 3U + density_rank(asset) +
        static_cast<std::uint32_t>((asset.id >> 1U) & 1U);
    const float bottom = asset.shape == BuildingShapeFamily::PodiumTower ? 0.25F : 0.13F;
    const float top = body_top(asset) - 0.055F;
    for (std::uint32_t row = 0U; row < rows; ++row) {
        const float y = bottom + (top - bottom) *
            (static_cast<float>(row) + 0.5F) / static_cast<float>(rows);
        append_window_row(mesh, asset, y, columns, medium ? 1.4F : 0.88F);
    }
    append_entrance(mesh, asset, 0.0F, medium ? 0.09F : 0.075F, 0.18F);
}

void append_industrial_facade(LocalMesh& mesh, const BuildingArchetype& asset,
    bool medium) {
    const auto doors = medium ? 1U : 1U + static_cast<std::uint32_t>(asset.id % 3U);
    const auto frontage = frontage_at(asset, 0.22F);
    const float spacing = 0.56F / static_cast<float>(doors);
    for (std::uint32_t door = 0U; door < doors; ++door) {
        const float x = -0.28F + spacing * (static_cast<float>(door) + 0.5F);
        append_panel(mesh, x, 0.18F, frontage.z + 0.003F,
            std::min(0.11F, spacing * 0.34F), 0.18F, Surface::Entrance);
    }
    const auto clerestories = medium ? 2U : 3U +
        static_cast<std::uint32_t>(asset.id % 4U);
    append_window_row(mesh, asset, body_top(asset) * 0.69F,
        clerestories, 0.72F);
}

void append_mixed_facade(LocalMesh& mesh, const BuildingArchetype& asset,
    bool medium) {
    append_storefront(mesh, asset, medium);
    const auto rows = medium ? 1U : std::clamp<std::uint32_t>(
        static_cast<std::uint32_t>(std::lround(asset.height /
            std::max(2.7F, asset.floor_height))) - 1U, 1U, 7U);
    const auto columns = medium ? 2U : 3U + density_rank(asset);
    const float top = body_top(asset) - 0.06F;
    for (std::uint32_t row = 0U; row < rows; ++row) {
        const float y = 0.31F + (top - 0.31F) *
            (static_cast<float>(row) + 0.5F) / static_cast<float>(rows);
        append_window_row(mesh, asset, y, columns);
    }
}

void append_facade(LocalMesh& mesh, const BuildingArchetype& asset,
    bool medium) {
    if (asset.roof==BuildingRoofFamily::Industrial) {
        // Rear service openings and side clerestories follow the existing mass.
        // TwinBlock's rear opening belongs on a wing, never across its void.
        const bool warehouse=asset.shape==BuildingShapeFamily::ShallowWarehouse;
        const bool twin=asset.shape==BuildingShapeFamily::TwinBlock;
        const float profile=static_cast<float>(asset.id%3U)*.012F;
        const float x=warehouse ? .49F : twin ? .46F : .46F-profile;
        const float z=warehouse ? .46F : twin ? .40F : .44F;
        const float y=body_top(asset)*.62F;
        for (const float side : {-1.0F,1.0F}) {
            for (unsigned i=0; i<(medium ? 1U : 3U); ++i) {
                const float center=medium ? 0.0F : -.25F+static_cast<float>(i)*.25F;
                append_box(mesh,side*x-.004F,y,center-.065F,
                    side*x+.004F,y+.10F,center+.065F,Surface::Window);
            }
        }
        const float rear_x=twin ? -.25F : .18F;
        append_box(mesh,rear_x-.055F,.01F,-z-.004F,rear_x+.055F,.28F,-z+.004F,
            Surface::Attachment);
        if (!medium) {
            for (unsigned i=0; i<4U; ++i) {
                const float h=.40F+static_cast<float>(i)*.025F;
                append_box(mesh,-.33F,h,-z-.006F,-.16F,h+.008F,-z+.002F,
                    Surface::Attachment);
            }
        }
    }
    switch (asset.facade) {
    case BuildingFacadeFamily::Residential:
        append_residential_facade(mesh, asset, medium);
        break;
    case BuildingFacadeFamily::OfficeGrid:
        append_office_facade(mesh, asset, medium);
        break;
    case BuildingFacadeFamily::Storefront:
        append_storefront(mesh, asset, medium);
        if (!medium && asset.height > 7.0F)
            append_window_row(mesh, asset, 0.55F, 3U + density_rank(asset));
        break;
    case BuildingFacadeFamily::IndustrialSparse:
        append_industrial_facade(mesh, asset, medium);
        break;
    case BuildingFacadeFamily::MixedUse:
        append_mixed_facade(mesh, asset, medium);
        break;
    }
}

void append_balconies(LocalMesh& mesh, const BuildingArchetype& asset) {
    const auto floors = std::clamp<std::uint32_t>(static_cast<std::uint32_t>(
        std::lround(asset.height / std::max(2.4F, asset.floor_height))), 2U, 8U);
    const auto count = std::min(4U, floors - 1U);
    for (std::uint32_t balcony = 0U; balcony < count; ++balcony) {
        const float y = 0.24F + 0.56F * static_cast<float>(balcony) /
            static_cast<float>(std::max(1U, count - 1U));
        const auto frontage = frontage_at(asset, y);
        const float half_width = std::min(frontage.half_width * 0.72F, 0.25F);
        const float front = frontage.z + 0.055F;
        append_box(mesh, -half_width, y, frontage.z, half_width,
            y + 0.016F, front, Surface::Attachment);
        append_box(mesh, -half_width, y + 0.016F, front - 0.005F,
            half_width, y + 0.050F, front + 0.006F, Surface::Attachment);
    }
}

float sawtooth_height(const BuildingArchetype& asset, float x, float x_min,
    float x_max, float eave, std::uint32_t bay_count) noexcept {
    const float width = (x_max - x_min) / static_cast<float>(bay_count);
    const float bounded_x = std::clamp(x, x_min, x_max - 0.0001F);
    const auto bay = std::min(bay_count - 1U, static_cast<std::uint32_t>(
        (bounded_x - x_min) / width));
    const float x0 = x_min + width * static_cast<float>(bay);
    const float ridge = x0 + width * 0.5F;
    const float ridge_y = 0.97F +
        static_cast<float>((bay + asset.id) & 1U) * 0.025F;
    const float blend = std::clamp(std::abs(bounded_x - ridge) /
        (width * 0.5F), 0.0F, 1.0F);
    return ridge_y + (eave - ridge_y) * blend;
}

float flat_roof_height_at(const BuildingArchetype& asset, float x,
    float z) noexcept {
    const float top = body_top(asset);
    const float profile = static_cast<float>(asset.id % 3U) * 0.012F;
    switch (asset.shape) {
    case BuildingShapeFamily::LShape:
        if (z >= 0.04F) return top + 0.025F;
        if (x <= -0.05F + profile) return top * 0.94F + 0.025F;
        return top + 0.025F;
    case BuildingShapeFamily::Stepped:
        if (std::abs(x) <= 0.33F - profile && std::abs(z) <= 0.32F)
            return top + 0.025F;
        if (std::abs(x) <= 0.41F && std::abs(z) <= 0.39F)
            return top * 0.73F + 0.025F;
        return top * 0.42F + 0.025F;
    case BuildingShapeFamily::PodiumTower:
        if (std::abs(x) <= 0.32F - profile && std::abs(z) <= 0.34F)
            return top + 0.025F;
        return 0.245F;
    case BuildingShapeFamily::TwinBlock:
        if (x < -0.04F) return top * 0.96F + 0.025F;
        if (x > 0.04F) return top + 0.025F;
        if (std::abs(z) <= 0.19F) return top * 0.30F + 0.025F;
        return top + 0.025F;
    case BuildingShapeFamily::Rectangle:
    case BuildingShapeFamily::ShallowWarehouse:
    case BuildingShapeFamily::PitchedHouse:
        return top + 0.025F;
    }
    return top + 0.025F;
}

float roof_height_at(const BuildingArchetype& asset, float x, float z) noexcept {
    const float eave = body_top(asset);
    switch (asset.roof) {
    case BuildingRoofFamily::Flat:
        return flat_roof_height_at(asset, x, z);
    case BuildingRoofFamily::Pitched: {
        const float half_x = asset.shape == BuildingShapeFamily::PitchedHouse ?
            0.47F : 0.49F;
        return eave + (1.03F - eave) *
            (1.0F - std::clamp(std::abs(x) / half_x, 0.0F, 1.0F));
    }
    case BuildingRoofFamily::Tile:
        // Tile roofs currently receive no rooftop plant, but retaining a
        // conservative hip-plane sample keeps future mounts grounded.
        return eave + (1.02F - eave) * (1.0F - std::clamp(
            std::max(std::abs(x) / 0.49F, std::abs(z) / 0.46F), 0.0F, 1.0F));
    case BuildingRoofFamily::Industrial:
        if (asset.shape == BuildingShapeFamily::TwinBlock) {
            if (x < -0.04F) return sawtooth_height(asset, x, -0.47F,
                -0.04F, eave * 0.96F, 2U);
            if (x > 0.04F) return sawtooth_height(asset, x, 0.04F,
                0.47F, eave, 2U);
            return eave * 0.30F + 0.025F;
        }
        return sawtooth_height(asset, x, -0.49F, 0.49F, eave,
            std::clamp<std::uint32_t>(2U + static_cast<std::uint32_t>(
                asset.id % 3U), 2U, 4U));
    }
    return eave;
}

void append_roof_fitted_panel(LocalMesh& mesh, const BuildingArchetype& asset,
    float x0, float z0, float x1, float z1) {
    constexpr float bottom_offset = 0.006F;
    constexpr float top_offset = 0.018F;
    const float h00 = roof_height_at(asset, x0, z0);
    const float h10 = roof_height_at(asset, x1, z0);
    const float h11 = roof_height_at(asset, x1, z1);
    const float h01 = roof_height_at(asset, x0, z1);
    append_quad(mesh, {x0,h00 + top_offset,z0}, {x1,h10 + top_offset,z0},
        {x1,h11 + top_offset,z1}, {x0,h01 + top_offset,z1},
        Surface::SolarPanel);
    append_quad(mesh, {x1,h10 + bottom_offset,z0}, {x0,h00 + bottom_offset,z0},
        {x0,h01 + bottom_offset,z1}, {x1,h11 + bottom_offset,z1},
        Surface::SolarPanel);
    append_quad(mesh, {x0,h00 + bottom_offset,z0}, {x1,h10 + bottom_offset,z0},
        {x1,h10 + top_offset,z0}, {x0,h00 + top_offset,z0},
        Surface::SolarPanel);
    append_quad(mesh, {x1,h11 + bottom_offset,z1}, {x0,h01 + bottom_offset,z1},
        {x0,h01 + top_offset,z1}, {x1,h11 + top_offset,z1},
        Surface::SolarPanel);
}

void append_attachments(LocalMesh& mesh, const BuildingArchetype& asset) {
    const auto mask = asset.attachment_mask;
    if ((mask & AttachmentAc) != 0U) {
        const float bottom = std::min(0.62F, body_top(asset) * 0.54F);
        const float top = std::min(0.70F, bottom + 0.08F);
        const auto frontage = frontage_at(asset, (bottom + top) * 0.5F);
        const float right = frontage.center_x + frontage.half_width - 0.025F;
        append_box(mesh, right - 0.09F, bottom, frontage.z + 0.003F,
            right, top, frontage.z + 0.027F, Surface::Attachment);
    }
    if ((mask & AttachmentHvac) != 0U) {
        const std::uint32_t count = asset.height > 20.0F ? 2U : 1U;
        for (std::uint32_t index = 0U; index < count; ++index) {
            const float x = asset.shape == BuildingShapeFamily::TwinBlock ?
                (-0.25F + static_cast<float>(index) * 0.50F) :
                (-0.16F + static_cast<float>(index) * 0.28F);
            const float roof_y = roof_height_at(asset, x, -0.01F) + 0.004F;
            append_box(mesh, x - 0.075F, roof_y, -0.08F, x + 0.075F,
                roof_y + 0.075F, 0.07F, Surface::Attachment);
        }
    }
    if ((mask & AttachmentAntenna) != 0U) {
        const float x = asset.shape == BuildingShapeFamily::TwinBlock ? 0.25F : 0.0F;
        const float roof_y = roof_height_at(asset, x, 0.0F) + 0.004F;
        append_box(mesh, x - 0.018F, roof_y, -0.018F, x + 0.018F,
            roof_y + 0.22F, 0.018F, Surface::Attachment);
        append_box(mesh, x - 0.10F, roof_y + 0.15F, -0.012F, x + 0.10F,
            roof_y + 0.17F, 0.012F, Surface::Attachment);
    }
    if ((mask & AttachmentTank) != 0U) {
        const float roof_y = roof_height_at(asset, 0.25F, 0.13F) + 0.004F;
        append_cylinder(mesh, 0.25F, roof_y, 0.13F, 0.075F,
            0.14F, 8U, Surface::Attachment);
    }
    if ((mask & AttachmentAwning) != 0U) {
        const auto frontage = frontage_at(asset, 0.24F);
        append_box(mesh, -frontage.half_width * 0.82F, 0.235F,
            frontage.z + 0.005F, frontage.half_width * 0.82F, 0.255F,
            frontage.z + 0.075F, Surface::MetalRoof);
    }
    if ((mask & AttachmentSign) != 0U) {
        const auto frontage = frontage_at(asset, 0.30F);
        const float sign_x = (asset.id & 1U) != 0U ?
            -frontage.half_width * 0.63F : frontage.half_width * 0.63F;
        append_panel(mesh, sign_x, 0.31F, frontage.z + 0.013F,
            0.12F, 0.035F, Surface::Signage);
    }
    if ((mask & AttachmentChimney) != 0U) {
        const float roof_y = roof_height_at(asset, -0.215F, 0.14F) + 0.004F;
        append_box(mesh, -0.25F, roof_y - 0.03F, 0.10F, -0.18F,
            roof_y + 0.17F, 0.18F, Surface::Attachment);
    }
    if ((mask & AttachmentBalcony) != 0U) append_balconies(mesh, asset);
    if ((mask & AttachmentSolar) != 0U) {
        if (asset.roof == BuildingRoofFamily::Industrial) {
            // Stay within one face of a sawtooth bay at every supported bay count.
            append_roof_fitted_panel(mesh, asset, -0.47F, -0.20F, -0.39F, 0.04F);
            append_roof_fitted_panel(mesh, asset, 0.02F, -0.20F, 0.10F, 0.04F);
        } else if (asset.roof == BuildingRoofFamily::Pitched) {
            append_roof_fitted_panel(mesh, asset, -0.36F, -0.22F, -0.06F, 0.05F);
            append_roof_fitted_panel(mesh, asset, 0.06F, -0.22F, 0.36F, 0.05F);
        } else {
            append_roof_fitted_panel(mesh, asset, -0.27F, -0.20F, -0.03F, 0.04F);
            append_roof_fitted_panel(mesh, asset, 0.03F, -0.20F, 0.27F, 0.04F);
        }
    }
}

LocalMesh build_lod(const BuildingArchetype& asset, std::uint8_t lod) {
    LocalMesh mesh;
    mesh.vertices.reserve(lod == 0U ? 640U : lod == 1U ? 220U : 96U);
    mesh.indices.reserve(lod == 0U ? 960U : lod == 1U ? 330U : 144U);
    append_foundation(mesh);
    append_massing(mesh, asset);
    append_roof(mesh, asset, lod == 0U);
    if (lod <= 1U) append_facade(mesh, asset, lod == 1U);
    if (lod == 0U) append_attachments(mesh, asset);
    return mesh;
}

bool valid_local_mesh(const LocalMesh& mesh) noexcept {
    if (mesh.vertices.empty() || mesh.indices.empty() ||
        mesh.indices.size() % 3U != 0U || mesh.indices.size() > 4096U) return false;
    for (const auto& vertex : mesh.vertices) {
        if (!std::isfinite(vertex.position[0]) || !std::isfinite(vertex.position[1]) ||
            !std::isfinite(vertex.position[2]) || std::abs(vertex.position[0]) > 0.56F ||
            std::abs(vertex.position[2]) > 0.56F || vertex.position[1] < -1.001F ||
            vertex.position[1] > 1.36F ||
            vertex.surface >= surface_value(Surface::Count))
            return false;
    }
    return std::all_of(mesh.indices.begin(), mesh.indices.end(),
        [&mesh](std::uint32_t index) { return index < mesh.vertices.size(); });
}

void set_error(std::string* error, std::string_view message) {
    if (error != nullptr) *error = std::string(message);
}

std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash * 0x100000001B3ULL;
}

} // namespace

const FallbackBuildingMeshPrototype* FallbackBuildingMeshAtlas::find(
    std::uint16_t asset_id) const noexcept {
    const auto found = std::find_if(prototypes.begin(), prototypes.end(),
        [asset_id](const auto& prototype) { return prototype.asset_id == asset_id; });
    return found == prototypes.end() ? nullptr : &*found;
}

std::uint64_t fallback_building_range_hash(const FallbackBuildingMeshAtlas& atlas,
    const FallbackBuildingMeshRange& range) noexcept {
    if (range.index_count == 0U || range.first_index > atlas.indices.size() ||
        range.index_count > atlas.indices.size() - range.first_index) return 0U;
    std::uint32_t vertex_base = std::numeric_limits<std::uint32_t>::max();
    for (std::uint32_t offset = 0U; offset < range.index_count; ++offset)
        vertex_base = std::min(vertex_base, atlas.indices[range.first_index + offset]);
    std::uint64_t hash = 0x46414C4C4241434BULL;
    for (std::uint32_t offset = 0U; offset < range.index_count; ++offset) {
        const auto index = atlas.indices[range.first_index + offset];
        if (index >= atlas.vertices.size()) return 0U;
        const auto& vertex = atlas.vertices[index];
        hash = mix(hash, index - vertex_base);
        for (const auto value : vertex.position)
            hash = mix(hash, std::bit_cast<std::uint32_t>(value));
        for (const auto value : vertex.uv)
            hash = mix(hash, std::bit_cast<std::uint32_t>(value));
        hash = mix(hash, vertex.surface);
    }
    return hash;
}

std::uint32_t fallback_building_surface_mask(const FallbackBuildingMeshAtlas& atlas,
    const FallbackBuildingMeshRange& range) noexcept {
    if (range.index_count == 0U || range.first_index > atlas.indices.size() ||
        range.index_count > atlas.indices.size() - range.first_index) return 0U;
    std::uint32_t mask = 0U;
    for (std::uint32_t offset = 0U; offset < range.index_count; ++offset) {
        const auto index = atlas.indices[range.first_index + offset];
        if (index >= atlas.vertices.size()) return 0U;
        const auto surface = atlas.vertices[index].surface;
        if (surface < 32U) mask |= 1U << surface;
    }
    return mask;
}

bool build_fallback_building_mesh_atlas(const BuildingAssetCatalog& catalog,
    FallbackBuildingMeshAtlas& output, std::string* error) {
    output = {};
    if (!catalog.validate() || catalog.archetypes().empty()) {
        set_error(error, "invalid or empty fallback building catalog");
        return false;
    }
    output.prototypes.reserve(catalog.archetypes().size());
    for (const auto& asset : catalog.archetypes()) {
        FallbackBuildingMeshPrototype prototype{};
        prototype.asset_id = asset.id;
        for (std::uint8_t lod = 0U; lod < 3U; ++lod) {
            auto local = build_lod(asset, lod);
            if (!valid_local_mesh(local)) {
                set_error(error, "fallback building generated invalid or excessive geometry");
                output = {};
                return false;
            }
            if (output.vertices.size() > std::numeric_limits<std::uint32_t>::max() -
                    local.vertices.size() ||
                output.indices.size() > std::numeric_limits<std::uint32_t>::max() -
                    local.indices.size()) {
                set_error(error, "fallback building mesh atlas exceeds 32-bit limits");
                output = {};
                return false;
            }
            const auto vertex_base = static_cast<std::uint32_t>(output.vertices.size());
            auto& range = prototype.lods[lod];
            range.first_index = static_cast<std::uint32_t>(output.indices.size());
            range.index_count = static_cast<std::uint32_t>(local.indices.size());
            output.vertices.insert(output.vertices.end(), local.vertices.begin(),
                local.vertices.end());
            output.indices.reserve(output.indices.size() + local.indices.size());
            for (const auto index : local.indices)
                output.indices.push_back(vertex_base + index);
        }
        prototype.near_geometry_hash = fallback_building_range_hash(
            output, prototype.lods[0]);
        prototype.near_surface_mask = fallback_building_surface_mask(
            output, prototype.lods[0]);
        if (prototype.near_geometry_hash == 0U) {
            set_error(error, "fallback building produced an empty geometry hash");
            output = {};
            return false;
        }
        output.prototypes.push_back(prototype);
    }
    if (error != nullptr) error->clear();
    return true;
}

} // namespace metroplex::graphics
