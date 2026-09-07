#pragma once

#include "engine/graphics/residential_buildings.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace metroplex::graphics {

// Vertex contract consumed by shaders/building.hlsl.  Keeping the procedural
// fallback geometry in the engine (rather than in the DX12 backend) makes the
// complete mesh atlas deterministic and directly regression-testable.
enum class FallbackBuildingSurface : std::uint32_t {
    Wall = 0U,
    Roof = 1U,
    Window = 2U,
    Entrance = 3U,
    Attachment = 4U,
    Foundation = 5U,
    TileRoof = 6U,
    MetalRoof = 7U,
    SolarPanel = 8U,
    Signage = 9U,
    Count = 10U,
};

struct FallbackBuildingMeshVertex {
    std::array<float, 3U> position{};
    std::array<float, 2U> uv{};
    std::uint32_t surface = 0U;
};
static_assert(sizeof(FallbackBuildingMeshVertex) == 24U);

struct FallbackBuildingMeshRange {
    std::uint32_t first_index = 0U;
    std::uint32_t index_count = 0U;
};

struct FallbackBuildingMeshPrototype {
    std::uint16_t asset_id = 0U;
    std::array<FallbackBuildingMeshRange, 3U> lods{};
    std::uint64_t near_geometry_hash = 0U;
    std::uint32_t near_surface_mask = 0U;
};

struct FallbackBuildingMeshAtlas {
    std::vector<FallbackBuildingMeshVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<FallbackBuildingMeshPrototype> prototypes;

    [[nodiscard]] const FallbackBuildingMeshPrototype* find(
        std::uint16_t asset_id) const noexcept;
};

// Builds three bounded LODs for every archetype.  Positions are normalized to
// the per-instance footprint/height; the building vertex shader applies the
// authoritative dimensions carried by BuildingGpuInstance.
[[nodiscard]] bool build_fallback_building_mesh_atlas(
    const BuildingAssetCatalog& catalog,
    FallbackBuildingMeshAtlas& output,
    std::string* error = nullptr);

[[nodiscard]] std::uint64_t fallback_building_range_hash(
    const FallbackBuildingMeshAtlas& atlas,
    const FallbackBuildingMeshRange& range) noexcept;

[[nodiscard]] std::uint32_t fallback_building_surface_mask(
    const FallbackBuildingMeshAtlas& atlas,
    const FallbackBuildingMeshRange& range) noexcept;

} // namespace metroplex::graphics
