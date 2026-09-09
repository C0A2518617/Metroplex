#include "engine/terrain/terrain_blueprint.h"
#include "engine/terrain/terrain_blueprint_diagnostics.h"
#include "engine/terrain/terrain_heightfield.h"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <unordered_set>

namespace {

int failures = 0;

void check(bool condition, const char* expression) {
    if (!condition) {
        std::cerr << "FAIL: " << expression << '\n';
        ++failures;
    }
}

#define CHECK(expression) check((expression), #expression)

void deterministic_feature_tests() {
    using namespace metroplex::terrain;
    TerrainBlueprintConfig config{};
    config.seed = 1'000U;
    const auto first = TerrainBlueprint::generate(config);
    const auto repeat = TerrainBlueprint::generate(config);
    std::string error;
    CHECK(first.validate(&error));
    CHECK(error.empty());
    CHECK(first.state_hash() == repeat.state_hash());
    CHECK(first.state_hash() != TerrainBlueprint::generate({1U, 1'001U,
        TerrainBlueprintPreset::RiverTerrace, 16'384.0}).state_hash());
    CHECK(first.mountains().size() == 4U);
    CHECK(first.ridges().size() == 2U);
    CHECK(first.valleys().size() == 5U);
    CHECK(first.rivers().size() == 1U);
    CHECK(first.terraces().size() == 4U);
    CHECK(first.basins().size() == 1U);
    CHECK(first.plains().size() == 1U);
    CHECK(first.boundaries().size() == 2U);
    CHECK(first.coastlines().empty());

    std::unordered_set<TerrainFeatureId> ids;
    for (const auto& mountain : first.mountains()) CHECK(ids.insert(mountain.id).second);
    for (const auto& ridge : first.ridges()) CHECK(ids.insert(ridge.id).second);
    for (const auto& valley : first.valleys()) CHECK(ids.insert(valley.id).second);
    for (const auto& river : first.rivers()) CHECK(ids.insert(river.id).second);
    for (const auto& basin : first.basins()) CHECK(ids.insert(basin.id).second);
    for (const auto& terrace : first.terraces()) CHECK(ids.insert(terrace.id).second);
    for (const auto& plain : first.plains()) CHECK(ids.insert(plain.id).second);

    const auto& river = first.rivers().front();
    for (std::size_t index = 1U; index < river.centerline.size(); ++index) {
        CHECK(river.centerline[index].longitudinal > river.centerline[index - 1U].longitudinal);
        CHECK(river.centerline[index].elevation < river.centerline[index - 1U].elevation);
    }
    CHECK(first.start_site().river_distance >= 300.0);
    CHECK(first.start_site().river_distance <= 1'000.0);
    CHECK(first.start_site().flood_clearance >= 8.0);
    const auto start = first.sample_preview(first.start_site().center.x, first.start_site().center.z);
    CHECK(!start.water);
    CHECK(start.landform == TerrainLandform::Terrace);
    CHECK(std::isfinite(start.design_height));
}

void diagnostic_tests() {
    using namespace metroplex::terrain;
    for (std::uint64_t seed = 1'000U; seed < 1'008U; ++seed) {
        TerrainBlueprintConfig config{};
        config.seed = seed;
        const auto blueprint = TerrainBlueprint::generate(config);
        const auto raster = rasterize_terrain_blueprint(blueprint, 8'192.0, 128U);
        const auto& diagnostics = raster.diagnostics;
        CHECK(diagnostics.samples == 128U * 128U);
        CHECK(diagnostics.relief > 60.0);
        CHECK(diagnostics.water_fraction > 0.0);
        CHECK(diagnostics.buildable_le_8_fraction > 0.0);
        CHECK(diagnostics.largest_connected_buildable_fraction > 0.0);
        CHECK(diagnostics.start_has_roadable_escape);
        CHECK(diagnostics.river_uphill_segments == 0U);
        CHECK(diagnostics.river_self_intersections == 0U);
        CHECK(diagnostics.state_hash == blueprint.state_hash());
    }
}

void compatibility_boundary_tests() {
    using namespace metroplex::terrain;
    // V4A is deliberately diagnostic-only. Runtime terrain and old save
    // reproduction remain on generator V3 until V4B is explicitly adopted.
    CHECK(terrain_generator_current_version == 3U);
    TerrainConfig config{};
    CHECK(config.generator_version == 3U);
}

} // namespace

int main() {
    deterministic_feature_tests();
    diagnostic_tests();
    compatibility_boundary_tests();
    if (failures == 0) std::cout << "metroplex_terrain_blueprint_tests: all checks passed\n";
    else std::cout << "metroplex_terrain_blueprint_tests: " << failures << " failure(s)\n";
    return failures == 0 ? 0 : 1;
}
