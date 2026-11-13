#pragma once

#include "engine/app/population_city_fixture.h"
#include "engine/corridor/corridor_save.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/graphics/growable_building_mesh.h"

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

// Render-only Far pages; never replaces authoritative road topology/cache.
struct HachiyoRoadPackage {
    std::vector<graphics::RoadRenderPage> pages;
    std::vector<const graphics::RoadRenderPage*> views;
    void rebuild_views();
};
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

} // namespace metroplex::app
