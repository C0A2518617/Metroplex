#pragma once

#include "engine/graphics/residential_buildings.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace metroplex::graphics {

struct VisualLot {
    std::uint64_t stable_id = 0;
    std::uint32_t chunk_index = 0;
    std::uint32_t interval_index = 0;
    transport::RoadSegmentId road_id = 0;
    double frontage_start = 0.0;
    double frontage_end = 0.0;
    double frontage_width = 0.0;
    double depth = 0.0;
    double setback = 0.0;
    double orientation = 0.0;
    double center_x = 0.0;
    double center_z = 0.0;
    std::uint8_t allowed_use_mask = static_cast<std::uint8_t>(BuildingUseMask::Any);
    std::uint64_t stable_seed = 0;
};

struct VisualLotConfig {
    double minimum_frontage = 12.0;
    double maximum_frontage = 32.0;
    double lot_depth = 30.0;
    double residential_setback = 4.0;
    double commercial_setback = 3.0;
    double industrial_setback = 6.0;
    double intersection_exclusion_radius = 10.0;
    double road_width = 6.0;
    double maximum_slope = 0.65;
    std::uint64_t seed = 0x56495355414C4C4FULL;
};

struct GeneralizedVisualProjectionConfig {
    bool enabled = true;
    std::uint64_t seed = 0x4D4554524F504C58ULL;
    std::uint64_t asset_version = 2;
    double chunk_world_size = 128.0;
    double minimum_spacing = 2.0;
    std::uint32_t maximum_lots_per_page = 2048;
    std::uint32_t maximum_buildings_per_page = 2048;
    VisualLotConfig lots{};
};

struct GeneralizedVisualProjectionMetrics {
    std::array<std::uint64_t, land_use::LandUseComponentCount> target_capacity{};
    std::array<std::uint64_t, land_use::LandUseComponentCount> visual_capacity{};
    std::uint64_t lots = 0;
    std::uint64_t building_instances = 0;
    std::uint64_t rejected_slope = 0;
    std::uint64_t rejected_overlap = 0;
    std::uint64_t rejected_intersection = 0;
    std::uint64_t rejected_grade_separated = 0;
    std::size_t cpu_instance_bytes = 0;
    std::size_t lot_bytes = 0;
    std::size_t gpu_instance_bytes = 0;
    std::size_t draw_count = 0;
    double projection_ms = 0.0;
};

class GeneralizedLandUseVisualProjection {
public:
    GeneralizedLandUseVisualProjection(
        const world::ChunkWorld& world,
        const land_use::GeneralizedLandUseSystem& land_use,
        GeneralizedVisualProjectionConfig config = {},
        BuildingAssetCatalog assets = BuildingAssetCatalog::make_procedural_generalized());
    GeneralizedLandUseVisualProjection(
        const world::ChunkWorld& world,
        const land_use::GeneralizedLandUseSystem& land_use,
        GeneralizedVisualProjectionConfig config,
        BuildingAssetCatalog assets,
        const building::BuildingDevelopmentSystem* development);

    void set_road_source(const transport::RoadNetworkSource* roads) noexcept;
    void set_terrain(const terrain::TerrainHeightfield* terrain) noexcept;
    void project_all();
    bool project_chunk(std::size_t chunk_index);
    bool mark_chunk_dirty(std::size_t chunk_index) noexcept;
    bool evict_chunk(std::size_t chunk_index) noexcept;
    bool reload_chunk(std::size_t chunk_index);
    void synchronize();

    [[nodiscard]] const GeneralizedVisualProjectionConfig& config() const noexcept { return config_; }
    [[nodiscard]] const BuildingAssetCatalog& assets() const noexcept { return assets_; }
    [[nodiscard]] std::span<const BuildingVisualPage> pages() const noexcept { return pages_; }
    [[nodiscard]] const BuildingVisualPage* page(std::size_t chunk_index) const noexcept;
    [[nodiscard]] std::span<const VisualLot> lots(std::size_t chunk_index) const noexcept;
    [[nodiscard]] GeneralizedVisualProjectionMetrics metrics() const;
    [[nodiscard]] std::uint64_t state_hash() const noexcept;
    [[nodiscard]] std::size_t resident_page_count() const noexcept;

private:
    [[nodiscard]] std::uint64_t input_hash(std::size_t chunk_index) const noexcept;
    [[nodiscard]] std::uint64_t placement_hash(std::size_t chunk_index) const noexcept;
    [[nodiscard]] std::uint64_t projection_hash(const BuildingVisualPage& page) const noexcept;
    void generate_lots(std::size_t chunk_index, std::vector<VisualLot>& output,
        std::uint64_t& rejected_intersection, std::uint64_t& rejected_grade_separated) const;

    const world::ChunkWorld& world_;
    const land_use::GeneralizedLandUseSystem& land_use_;
    GeneralizedVisualProjectionConfig config_{};
    BuildingAssetCatalog assets_{};
    const building::BuildingDevelopmentSystem* development_ = nullptr;
    const transport::RoadNetworkSource* roads_ = nullptr;
    const terrain::TerrainHeightfield* terrain_ = nullptr;
    std::vector<BuildingVisualPage> pages_;
    std::vector<std::vector<VisualLot>> lots_;
};

} // namespace metroplex::graphics
