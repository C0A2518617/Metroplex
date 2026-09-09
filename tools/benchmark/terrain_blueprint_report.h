#pragma once

#include "engine/terrain/terrain_blueprint_diagnostics.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace metroplex::benchmark {

struct TerrainBlueprintBatchOptions {
    std::uint32_t seed_count = 16U;
    std::uint64_t first_seed = 1'000U;
    std::string preset = "river-terrace";
    double extent = 8'192.0;
    std::uint32_t map_resolution = 256U;
    std::filesystem::path output_directory = "build/terrain-blueprint-audit";
};

struct TerrainBlueprintSeedReport {
    std::uint64_t seed = 0U;
    double generation_ms = 0.0;
    double raster_ms = 0.0;
    terrain::TerrainBlueprintDiagnostics diagnostics{};
    bool hard_pass = false;
    std::filesystem::path map_path;
};

struct TerrainBlueprintBatchReport {
    TerrainBlueprintBatchOptions options{};
    std::vector<TerrainBlueprintSeedReport> seeds;
    std::filesystem::path html_path;
    std::filesystem::path json_path;
    std::filesystem::path csv_path;
    bool hard_pass = false;
};

[[nodiscard]] TerrainBlueprintBatchReport run_terrain_blueprint_batch(
    const TerrainBlueprintBatchOptions& options);
void print_terrain_blueprint_batch(const TerrainBlueprintBatchReport& report, bool json);

} // namespace metroplex::benchmark
