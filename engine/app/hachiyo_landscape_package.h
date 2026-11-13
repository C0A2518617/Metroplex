#pragma once

#include "engine/app/population_city_fixture.h"
#include "engine/terrain/terrain_heightfield.h"

#include <filesystem>

namespace metroplex::app {

[[nodiscard]] terrain::TerrainConfig hachiyo_landscape_terrain_config();
[[nodiscard]] std::optional<PopulationCityLandscapeResult> load_hachiyo_landscape_package(
    const std::filesystem::path& path, const PopulationCityConfig& city,
    const terrain::TerrainHeightfield& terrain);
[[nodiscard]] bool write_hachiyo_landscape_package(const std::filesystem::path& path,
    const PopulationCityLandscapeResult& landscape);

} // namespace metroplex::app
