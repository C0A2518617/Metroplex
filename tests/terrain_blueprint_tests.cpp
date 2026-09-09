#include "engine/terrain/terrain_blueprint.h"
#include "engine/terrain/terrain_blueprint_diagnostics.h"
#include "engine/terrain/terrain_heightfield.h"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <stdexcept>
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
    // V4B is opt-in. New worlds remain on V3 until hydrology and cross-macro
    // contracts are ready for adoption.
    CHECK(terrain_generator_current_version == 3U);
    CHECK(terrain_generator_max_supported_version == 4U);
    TerrainConfig config{};
    CHECK(config.generator_version == 3U);

    struct CompatibilityCase {
        TerrainFixture fixture;
        std::uint64_t expected_hash;
    };
    constexpr CompatibilityCase cases[] = {
        {TerrainFixture::Flat, 0x87880b5d75e6fcefULL},
        {TerrainFixture::Rolling, 0x8efc32ea2487ad47ULL},
        {TerrainFixture::Ridge, 0x70c9eb9a7265e761ULL},
        {TerrainFixture::Coastal, 0x24e38aaa44903f84ULL},
        {TerrainFixture::RiverValley, 0x23498a738e61d8ebULL},
    };
    for (const auto& entry : cases) {
        TerrainConfig legacy_config{};
        legacy_config.fixture = entry.fixture;
        legacy_config.seed = 12'345U;
        TerrainHeightfield field(legacy_config);
        for (std::int32_t index = 0; index < 100; ++index) {
            field.ensure_resident({index, 100});
        }
        CHECK(field.state_hash() == entry.expected_hash);
    }
}

void heightfield_v4_tests() {
    using namespace metroplex::terrain;
    TerrainConfig config{};
    config.resolution = 33U;
    config.sample_spacing = 16.0;
    config.fixture = TerrainFixture::RiverValley;
    config.seed = 1'000U;
    config.generator_version = terrain_generator_blueprint_version;

    TerrainHeightfield field(config);
    const auto horizontal_left = field.generate_page_copy({-1, 0});
    const auto horizontal_right = field.generate_page_copy({0, 0});
    const auto vertical_top = field.generate_page_copy({0, -1});
    const auto vertical_bottom = field.generate_page_copy({0, 0});
    CHECK(horizontal_left.validate());
    CHECK(horizontal_right.validate());
    CHECK(vertical_top.validate());
    CHECK(vertical_bottom.validate());
    for (std::uint32_t index = 0; index < config.resolution; ++index) {
        CHECK(horizontal_left.heights[static_cast<std::size_t>(index) * config.resolution +
            (config.resolution - 1U)] ==
            horizontal_right.heights[static_cast<std::size_t>(index) * config.resolution]);
        CHECK(vertical_top.heights[static_cast<std::size_t>(config.resolution - 1U) *
            config.resolution + index] == vertical_bottom.heights[index]);
    }

    const auto blueprint = TerrainBlueprint::generate({1U, config.seed,
        TerrainBlueprintPreset::RiverTerrace, 16'384.0});
    for (const auto [x, z] : {TerrainPoint{-8'000.0, -7'504.0}, TerrainPoint{-2'048.0, 512.0},
             TerrainPoint{0.0, 0.0}, TerrainPoint{2'560.0, -1'024.0},
             TerrainPoint{7'504.0, 8'000.0}}) {
        const auto expected = static_cast<float>(blueprint.sample_preview(x, z).design_height);
        CHECK(field.sample_generated_height(x, z) == expected);
        CHECK(procedural_height(config, x, z) == expected);
        CHECK(overview_height(config, x, z) == expected);
    }

    field.ensure_resident({0, 0});
    const auto captured = field.capture_persistent_state();
    CHECK(captured.config.generator_version == terrain_generator_blueprint_version);
    TerrainHeightfield restored;
    std::string error;
    CHECK(restored.restore_persistent_state(captured, &error));
    CHECK(error.empty());
    CHECK(restored.config().generator_version == terrain_generator_blueprint_version);
    CHECK(restored.sample_generated_height(512.0, 256.0) ==
        field.sample_generated_height(512.0, 256.0));

    bool rejected = false;
    try {
        auto invalid = config;
        invalid.fixture = TerrainFixture::Rolling;
        [[maybe_unused]] TerrainHeightfield unsupported(invalid);
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    CHECK(rejected);
}

} // namespace

int main() {
    deterministic_feature_tests();
    diagnostic_tests();
    compatibility_boundary_tests();
    heightfield_v4_tests();
    if (failures == 0) std::cout << "metroplex_terrain_blueprint_tests: all checks passed\n";
    else std::cout << "metroplex_terrain_blueprint_tests: " << failures << " failure(s)\n";
    return failures == 0 ? 0 : 1;
}
