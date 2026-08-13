#pragma once

#include "engine/assets/material_runtime.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace metroplex::assets {

using AssetId = std::uint64_t;

enum class BuildingArchetype : std::uint8_t {
    DetachedHouse, Apartment, Office, Retail, Factory, Warehouse, Civic,
};

struct MtxLodDefinition {
    std::string near_mesh;
    std::string medium_mesh;
    std::string far_mesh;
    float near_distance = 120.0F;
    float medium_distance = 420.0F;
};

struct MtxBuildingAsset {
    AssetId id = 0;
    std::string name;
    BuildingArchetype archetype = BuildingArchetype::DetachedHouse;
    MtxLodDefinition lod;
    MaterialId wall_material = 0;
    MaterialId roof_material = 0;
    MaterialId window_material = 0;
    float footprint_width = 10.0F;
    float footprint_depth = 10.0F;
    std::uint16_t minimum_floors = 1;
    std::uint16_t maximum_floors = 1;
    std::vector<std::string> attachment_slots;
    std::vector<std::string> tags;
    AssetProvenance provenance;
};

struct AssetRegistryMetrics {
    std::size_t building_assets = 0;
    std::size_t attachment_slots = 0;
    std::size_t unique_mesh_lods = 0;
};

bool write_mtx(const std::filesystem::path& path, const MtxBuildingAsset& asset, std::string* error = nullptr);
bool read_mtx(const std::filesystem::path& path, MtxBuildingAsset& asset, std::string* error = nullptr);

class AssetRuntimeRegistry {
public:
    bool load_directory(const std::filesystem::path& directory, const MaterialRegistry& materials, std::string* error = nullptr);
    bool register_asset(MtxBuildingAsset asset, const MaterialRegistry& materials, std::string* error = nullptr);
    const MtxBuildingAsset* find(AssetId id) const noexcept;
    const MtxBuildingAsset* find(const std::string& name) const noexcept;
    const std::vector<MtxBuildingAsset>& building_assets() const noexcept { return building_assets_; }
    const AssetRegistryMetrics& metrics() const noexcept { return metrics_; }

private:
    void refresh_metrics();
    std::vector<MtxBuildingAsset> building_assets_;
    AssetRegistryMetrics metrics_{};
};

} // namespace metroplex::assets
