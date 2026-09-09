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

struct TerrainBlueprintHeightfieldReport {
    std::uint64_t seed = 0U;
    std::uint64_t sample_count = 0U;
    std::uint32_t generated_pages = 0U;
    double blueprint_generation_ms = 0.0;
    double sample_ms = 0.0;
    double nanoseconds_per_sample = 0.0;
    double page_generation_ms = 0.0;
    double milliseconds_per_page = 0.0;
    double maximum_page_seam_delta = 0.0;
    double maximum_blueprint_delta = 0.0;
    double maximum_generated_page_delta = 0.0;
    std::uint64_t state_hash = 0U;
    bool hard_pass = false;
};

[[nodiscard]] TerrainBlueprintBatchReport run_terrain_blueprint_batch(
    const TerrainBlueprintBatchOptions& options);
void print_terrain_blueprint_batch(const TerrainBlueprintBatchReport& report, bool json);
[[nodiscard]] TerrainBlueprintHeightfieldReport run_terrain_blueprint_heightfield(
    std::uint64_t sample_count, std::uint64_t seed);
void print_terrain_blueprint_heightfield(const TerrainBlueprintHeightfieldReport& report,
    bool json);

} // namespace metroplex::benchmark
