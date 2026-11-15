#pragma once

#include "engine/app/population_city_fixture.h"
#include "engine/corridor/corridor_save.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/graphics/growable_building_mesh.h"
#include "engine/graphics/async_building_details.h"

#include <filesystem>
#include <span>

namespace metroplex::app {

[[nodiscard]] terrain::TerrainConfig hachiyo_landscape_terrain_config();
[[nodiscard]] corridor::CorridorSaveState hachiyo_initial_corridors(
    const PopulationCityBlueprint& blueprint, const transport::RoadNetworkSource& roads);
[[nodiscard]] std::optional<PopulationCityLandscapeResult> load_hachiyo_landscape_package(
    const std::filesystem::path& path, const PopulationCityConfig& city,
    const terrain::TerrainHeightfield& terrain);
[[nodiscard]] bool write_hachiyo_landscape_package(const std::filesystem::path& path,
    const PopulationCityLandscapeResult& landscape);

// Render-only pages; the editable road caches own the live road state.
struct HachiyoRoadPackage {
    std::vector<graphics::RoadRenderPage> pages;
    std::vector<const graphics::RoadRenderPage*> views;
    void rebuild_views();
};
inline constexpr double hachiyo_initial_road_x = 3840.0;
inline constexpr double hachiyo_initial_road_z = 3072.0;
inline constexpr double hachiyo_initial_road_radius = 1024.0;
[[nodiscard]] const char* hachiyo_initial_road_package_name(graphics::CorridorRenderLod lod);
[[nodiscard]] std::uint64_t hachiyo_road_package_key(const transport::RoadNetworkSource& roads,
    const terrain::TerrainHeightfield& terrain, std::span<const graphics::RoadDrivewayAccess> driveways,
    std::span<const transport::RoadSegmentCorridorBinding> bindings, double page_size);
[[nodiscard]] bool write_hachiyo_road_package(const std::filesystem::path& path, std::uint64_t key,
    std::span<const graphics::RoadRenderPage* const> pages);
[[nodiscard]] std::optional<HachiyoRoadPackage> load_hachiyo_road_package(
    const std::filesystem::path& path, std::uint64_t key);
[[nodiscard]] bool load_hachiyo_overview_bounds(const std::filesystem::path& path,
    std::uint64_t revision, std::vector<graphics::GrowableBuildingPhysicalBounds>& bounds);
[[nodiscard]] bool write_hachiyo_overview_bounds(const std::filesystem::path& path,
    std::uint64_t revision, std::span<const graphics::GrowableBuildingPhysicalBounds> bounds);

using HachiyoDetailTiles = std::array<std::vector<graphics::BuildingDetailTile>, 2>;
inline constexpr std::array hachiyo_detail_layers{
    graphics::GrowableMeshLayer::NearDetails, graphics::GrowableMeshLayer::MidDetails};
[[nodiscard]] HachiyoDetailTiles hachiyo_initial_detail_tiles(const graphics::RoadCamera& camera,
    unsigned width, unsigned height, const graphics::VisualTuningValues& tuning);
[[nodiscard]] std::optional<std::vector<graphics::BuildingDetailResult>> load_hachiyo_initial_details(
    const std::filesystem::path& path, std::uint64_t key, const HachiyoDetailTiles& wanted);
[[nodiscard]] bool write_hachiyo_initial_details(const std::filesystem::path& path, std::uint64_t key,
    std::span<const graphics::BuildingDetailResult> details);

} // namespace metroplex::app
