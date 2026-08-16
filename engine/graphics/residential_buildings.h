#pragma once

#include "engine/land_use/residential_housing.h"
#include "engine/land_use/generalized_land_use.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/transport/road_network_source.h"
#include "engine/world/chunk_world.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace metroplex::building { class BuildingDevelopmentSystem; }

namespace metroplex::graphics {

enum class BuildingDensityMask : std::uint8_t {
    Low = 1U,
    Medium = 2U,
    High = 4U,
    Any = 7U,
};

enum class BuildingUse : std::uint8_t {
    Residential = 1U,
    Commercial = 2U,
    Industrial = 4U,
    Mixed = 8U,
    Civic = 16U,
    Office = 32U,
};

enum class BuildingUseMask : std::uint8_t {
    Residential = static_cast<std::uint8_t>(BuildingUse::Residential),
    Any = static_cast<std::uint8_t>(BuildingUse::Residential) |
        static_cast<std::uint8_t>(BuildingUse::Commercial) |
        static_cast<std::uint8_t>(BuildingUse::Industrial) |
        static_cast<std::uint8_t>(BuildingUse::Mixed) |
        static_cast<std::uint8_t>(BuildingUse::Civic) |
        static_cast<std::uint8_t>(BuildingUse::Office),
};

enum class BuildingVisualLod : std::uint8_t {
    Near = 0,
    Medium = 1,
    Far = 2,
    Cluster = 3,
};

enum class BuildingShapeFamily : std::uint8_t { Rectangle, LShape, Stepped, PodiumTower, TwinBlock, ShallowWarehouse, PitchedHouse };
enum class BuildingRoofFamily : std::uint8_t { Flat, Pitched, Industrial, Tile };
enum class BuildingFacadeFamily : std::uint8_t { Residential, OfficeGrid, Storefront, IndustrialSparse, MixedUse };

enum BuildingAttachmentMask : std::uint16_t {
    AttachmentNone = 0,
    AttachmentAc = 1U << 0U,
    AttachmentHvac = 1U << 1U,
    AttachmentAntenna = 1U << 2U,
    AttachmentTank = 1U << 3U,
    AttachmentAwning = 1U << 4U,
    AttachmentSign = 1U << 5U,
    AttachmentChimney = 1U << 6U,
    AttachmentBalcony = 1U << 7U,
    AttachmentSolar = 1U << 8U,
};

struct BuildingArchetype {
    std::uint16_t id = 0;
    const char* name = "";
    std::uint8_t density_mask = static_cast<std::uint8_t>(BuildingDensityMask::Any);
    std::uint8_t usage_mask = static_cast<std::uint8_t>(BuildingUseMask::Residential);
    float visual_capacity = 1.0F;
    float footprint_width = 1.0F;
    float footprint_depth = 1.0F;
    float height = 1.0F;
    std::uint16_t material_id = 0;
    std::uint16_t triangle_count = 12;
    float residential_visual_capacity = 0.0F;
    float commercial_visual_capacity = 0.0F;
    float industrial_visual_capacity = 0.0F;
    float civic_visual_capacity = 0.0F;
    std::uint8_t lod_mask = 0x07U;
    std::uint8_t material_variant_count = 1U;
    BuildingShapeFamily shape = BuildingShapeFamily::Rectangle;
    BuildingRoofFamily roof = BuildingRoofFamily::Flat;
    BuildingFacadeFamily facade = BuildingFacadeFamily::Residential;
    std::uint16_t attachment_mask = AttachmentNone;
    float floor_height = 3.0F;
    float world_scale = 1.0F;
};

class BuildingAssetCatalog {
public:
    [[nodiscard]] static BuildingAssetCatalog make_procedural_residential();
    [[nodiscard]] static BuildingAssetCatalog make_procedural_generalized();
    [[nodiscard]] std::span<const BuildingArchetype> archetypes() const noexcept { return archetypes_; }
    [[nodiscard]] const BuildingArchetype* find(std::uint16_t id) const noexcept;
    [[nodiscard]] bool validate() const noexcept;
    [[nodiscard]] std::uint64_t state_hash() const noexcept;
    [[nodiscard]] std::size_t shared_mesh_bytes() const noexcept;

private:
    std::vector<BuildingArchetype> archetypes_;
};

struct BuildingInstance {
    std::uint64_t stable_id = 0;
    std::uint64_t visual_seed = 0;
    std::uint32_t chunk_index = 0;
    std::uint32_t candidate_index = 0;
    std::uint16_t asset_id = 0;
    std::uint16_t flags = 0;
    std::uint8_t lod = static_cast<std::uint8_t>(BuildingVisualLod::Near);
    std::uint8_t value_class = 0;
    std::uint8_t age_class = 0;
    std::uint8_t condition_class = 0;
    std::uint8_t material_variant = 0;
    std::uint8_t roof_variant = 0;
    std::uint8_t window_variant = 0;
    std::uint8_t prop_variant = 0;
    float position_x = 0.0F;
    float position_y = 0.0F;
    float position_z = 0.0F;
    float rotation = 0.0F;
    float scale = 1.0F;
    float residential_capacity = 0.0F;
    float commercial_capacity = 0.0F;
    float industrial_capacity = 0.0F;
    float civic_capacity = 0.0F;
    float foundation_depth = 0.18F;
};

struct BuildingGroundingSample {
    bool valid = false;
    float placement_height = 0.0F;
    float minimum_height = 0.0F;
    float maximum_height = 0.0F;
    float foundation_depth = 0.18F;
    double footprint_slope = 0.0;
};

[[nodiscard]] BuildingGroundingSample sample_building_grounding(
    const terrain::TerrainHeightfield* terrain,
    double center_x, double center_z, double rotation,
    double footprint_width, double footprint_depth) noexcept;

struct BuildingVisualPage {
    std::uint32_t chunk_index = 0;
    world::ChunkCoord coord{};
    bool resident = false;
    std::uint64_t input_hash = 0;
    std::uint64_t placement_hash = 0;
    std::uint64_t projection_hash = 0;
    std::uint64_t target_capacity = 0;
    std::uint64_t visual_capacity = 0;
    std::array<double, land_use::LandUseComponentCount> target_use_capacity{};
    std::array<double, land_use::LandUseComponentCount> visual_use_capacity{};
    std::uint64_t rejected_slope = 0;
    std::uint64_t rejected_overlap = 0;
    std::uint64_t rejected_intersection = 0;
    std::uint64_t rejected_grade_separated = 0;
    double minimum_x = 0.0;
    double minimum_z = 0.0;
    double maximum_x = 0.0;
    double maximum_z = 0.0;
    std::vector<BuildingInstance> instances;
};

struct BuildingGpuInstance {
    float position_x = 0.0F;
    float position_y = 0.0F;
    float position_z = 0.0F;
    float rotation = 0.0F;
    float scale = 1.0F;
    float size_x = 1.0F;
    float size_y = 1.0F;
    float size_z = 1.0F;
    std::uint32_t asset_id = 0;
    std::uint32_t visual_flags = 0;
    float foundation_depth = 0.18F;
    float padding = 0.0F;
};
static_assert(sizeof(BuildingGpuInstance) == 48U);

struct BuildingBatchKey {
    std::uint16_t asset_id = 0;
    std::uint16_t material_id = 0;
    std::uint8_t lod = 0;
};

struct BuildingInstanceBatch {
    BuildingBatchKey key{};
    std::uint32_t instance_count = 0;
};

[[nodiscard]] std::uint32_t pack_building_visual_flags(const BuildingInstance& instance) noexcept;

[[nodiscard]] std::vector<BuildingInstanceBatch> build_building_batches(
    std::span<const BuildingVisualPage> pages,
    const BuildingAssetCatalog& assets);

struct ResidentialVisualProjectionConfig {
    bool enabled = true;
    std::uint64_t seed = 0x4D4554524F504C58ULL;
    std::uint64_t asset_version = 1;
    double units_per_building = 9.0;
    double chunk_world_size = 128.0;
    double minimum_spacing = 3.0;
    double road_width = 6.0;
    double road_setback = 2.0;
    double intersection_exclusion_radius = 8.0;
    double maximum_slope = 0.30;
    std::uint32_t candidate_grid_side = 24;
    std::uint32_t maximum_candidates_per_page = 2048;
    std::uint32_t candidate_retry_multiplier = 4;
};

struct ResidentialVisualProjectionMetrics {
    std::uint64_t target_capacity = 0;
    std::uint64_t visual_capacity = 0;
    std::uint64_t building_instances = 0;
    std::uint64_t resident_buildings = 0;
    std::uint64_t projected_pages = 0;
    std::uint64_t dirty_pages = 0;
    std::uint64_t rejected_slope = 0;
    std::uint64_t rejected_overlap = 0;
    std::uint64_t rejected_intersection = 0;
    std::uint64_t rejected_grade_separated = 0;
    std::size_t cpu_instance_bytes = 0;
    std::size_t gpu_instance_bytes = 0;
    std::size_t upload_bytes = 0;
    std::size_t draw_count = 0;
    double projection_ms = 0.0;
    double mean_capacity_error = 0.0;
    double median_capacity_error = 0.0;
    double p95_capacity_error = 0.0;
    double maximum_capacity_error = 0.0;
};

class ResidentialVisualProjection {
public:
    ResidentialVisualProjection(
        const world::ChunkWorld& world,
        const land_use::ResidentialHousingSystem& housing,
        ResidentialVisualProjectionConfig config = {},
        BuildingAssetCatalog assets = BuildingAssetCatalog::make_procedural_residential());

    void set_road_source(const transport::RoadNetworkSource* roads) noexcept;
    void set_terrain(const terrain::TerrainHeightfield* terrain) noexcept;
    void project_all();
    bool project_chunk(std::size_t chunk_index);
    bool mark_chunk_dirty(std::size_t chunk_index) noexcept;
    bool evict_chunk(std::size_t chunk_index) noexcept;
    bool reload_chunk(std::size_t chunk_index);
    void synchronize();

    [[nodiscard]] const ResidentialVisualProjectionConfig& config() const noexcept { return config_; }
    [[nodiscard]] const BuildingAssetCatalog& assets() const noexcept { return assets_; }
    [[nodiscard]] std::span<const BuildingVisualPage> pages() const noexcept { return pages_; }
    [[nodiscard]] const BuildingVisualPage* page(std::size_t chunk_index) const noexcept;
    [[nodiscard]] ResidentialVisualProjectionMetrics metrics() const;
    [[nodiscard]] std::uint64_t state_hash() const noexcept;
    [[nodiscard]] std::size_t resident_page_count() const noexcept;

private:
    [[nodiscard]] std::uint64_t page_input_hash(std::size_t chunk_index) const noexcept;
    [[nodiscard]] std::uint64_t page_placement_hash(std::size_t chunk_index) const noexcept;
    [[nodiscard]] std::uint64_t page_projection_hash(const BuildingVisualPage& page) const noexcept;

    const world::ChunkWorld& world_;
    const land_use::ResidentialHousingSystem& housing_;
    ResidentialVisualProjectionConfig config_{};
    BuildingAssetCatalog assets_{};
    const transport::RoadNetworkSource* roads_ = nullptr;
    const terrain::TerrainHeightfield* terrain_ = nullptr;
    std::vector<BuildingVisualPage> pages_;
};

} // namespace metroplex::graphics
