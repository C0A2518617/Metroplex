#include "engine/terrain/terrain_blueprint.h"
#include "engine/terrain/terrain_blueprint_diagnostics.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/terrain/terrain_world_preview.h"
#include "engine/terrain/hydrology.h"
#include "engine/terrain/water_geography.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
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
    CHECK(first.mountains().size() == 12U);
    CHECK(first.ridges().size() == 2U);
    CHECK(first.valleys().size() == 13U);
    CHECK(first.rivers().size() == 1U);
    CHECK(first.terraces().size() == 4U);
    CHECK(first.basins().size() == 1U);
    CHECK(first.plains().size() == 1U);
    CHECK(first.boundaries().size() >= 6U);
    CHECK(first.coastlines().empty());
    CHECK(first.config().macro_region_radius == 1U);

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

    auto mountain_config = config;
    mountain_config.preset = TerrainBlueprintPreset::MountainBasin;
    const auto mountain = TerrainBlueprint::generate(mountain_config);
    CHECK(mountain.validate(&error));
    CHECK(error.empty());
    CHECK(mountain.state_hash() != first.state_hash());
    CHECK(mountain.mountains().size() == first.mountains().size());
    CHECK(std::all_of(mountain.mountains().begin(), mountain.mountains().end(),
        [](const TerrainMountainMass& value) { return value.summit_height >= 650.0; }));
    const auto mountain_start = mountain.sample_preview(
        mountain.start_site().center.x, mountain.start_site().center.z);
    CHECK(!mountain_start.water);
    CHECK(mountain_start.landform == TerrainLandform::Terrace);

    auto lakeside_config = config;
    lakeside_config.preset = TerrainBlueprintPreset::LakesideBasin;
    const auto lakeside = TerrainBlueprint::generate(lakeside_config);
    CHECK(lakeside.validate(&error));
    CHECK(error.empty());
    CHECK(lakeside.state_hash() != mountain.state_hash());
    CHECK(lakeside.lakes().size() == 1U);
    const auto lake_center = lakeside.sample_preview(
        lakeside.lakes().front().center.x, lakeside.lakes().front().center.z);
    CHECK(lake_center.water);
    CHECK(lake_center.water_kind == TerrainWaterKind::Lake);
    CHECK(lake_center.landform == TerrainLandform::Lake);
    CHECK(lake_center.water_surface > lake_center.design_height);
    CHECK(first.lakes().empty());
    CHECK(mountain.lakes().empty());

    auto primary_only_config = config;
    primary_only_config.macro_region_radius = 0U;
    const auto primary_only = TerrainBlueprint::generate(primary_only_config);
    // Extending the authored atlas must not re-roll the established start
    // region. Catmull-Rom segments, profile salts and central features retain
    // their original control points.
    for (const auto point : {TerrainPoint{-4'000.0, -2'000.0}, TerrainPoint{0.0, 0.0},
             TerrainPoint{3'500.0, 2'800.0}}) {
        CHECK(std::abs(first.sample_preview(point.x, point.z).design_height -
            primary_only.sample_preview(point.x, point.z).design_height) < 1.0e-9);
    }
    const auto& expanded_river = first.rivers().front();
    CHECK(expanded_river.centerline.front().longitudinal < -30'000.0);
    CHECK(expanded_river.centerline.back().longitudinal > 30'000.0);
    const auto& outer_channel = expanded_river.centerline[expanded_river.centerline.size() - 8U];
    CHECK(first.sample_preview(outer_channel.position.x, outer_channel.position.z).water);

    std::size_t paired_internal_contracts = 0U;
    for (const auto& boundary : first.boundaries()) {
        CHECK(boundary.contract_seed == terrain_macro_boundary_seed(config.seed, boundary.key));
        CHECK(boundary.river_portals.size() == 1U);
        CHECK(boundary.valley_portals.size() == 1U);
        if (boundary.river_portals.empty()) continue;
        const auto& portal = boundary.river_portals.front();
        const double boundary_coordinate =
            (static_cast<double>(boundary.key.line) - 0.5) * config.macro_region_size;
        if (boundary.key.axis == TerrainMacroBoundaryAxis::Vertical) {
            CHECK(std::abs(portal.position.x - boundary_coordinate) < 1.0e-8);
        } else {
            CHECK(std::abs(portal.position.z - boundary_coordinate) < 1.0e-8);
        }

        const auto pair = std::find_if(first.boundaries().begin(), first.boundaries().end(),
            [&](const TerrainBoundaryContract& candidate) {
                return candidate.key == boundary.key && candidate.owner != boundary.owner;
            });
        if (pair == first.boundaries().end()) continue;
        ++paired_internal_contracts;
        CHECK(pair->contract_seed == boundary.contract_seed);
        CHECK(pair->edge == opposite_terrain_macro_edge(boundary.edge));
        CHECK(pair->river_portals.size() == 1U);
        if (pair->river_portals.empty()) continue;
        const auto& paired_portal = pair->river_portals.front();
        CHECK(paired_portal.feature_id == portal.feature_id);
        CHECK(paired_portal.position.x == portal.position.x);
        CHECK(paired_portal.position.z == portal.position.z);
        CHECK(paired_portal.elevation == portal.elevation);
        CHECK(paired_portal.width == portal.width);
        CHECK(paired_portal.inlet != portal.inlet);
        if (boundary.key.axis == TerrainMacroBoundaryAxis::Vertical) {
            CHECK(std::abs(pair->owner.x - boundary.owner.x) == 1);
            CHECK(pair->owner.z == boundary.owner.z);
        } else {
            CHECK(std::abs(pair->owner.z - boundary.owner.z) == 1);
            CHECK(pair->owner.x == boundary.owner.x);
        }
    }
    // Each internal crossing is represented once for either neighboring
    // owner, so the count is deliberately even.
    CHECK(paired_internal_contracts >= 4U);
    CHECK(paired_internal_contracts % 2U == 0U);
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

void macro_addressing_tests() {
    using namespace metroplex::terrain;
    constexpr double size = 16'384.0;
    CHECK((terrain_macro_coord(0.0, 0.0, size) == TerrainMacroCoord{0, 0}));
    CHECK((terrain_macro_coord(size * 0.5 - 0.01, size * 0.5 - 0.01, size) == TerrainMacroCoord{0, 0}));
    CHECK((terrain_macro_coord(size * 0.5, size * 0.5, size) == TerrainMacroCoord{1, 1}));
    CHECK((terrain_macro_coord(-size * 0.5 - 0.01, -size * 0.5 - 0.01, size) == TerrainMacroCoord{-1, -1}));

    constexpr TerrainMacroCoord center{0, 0};
    constexpr TerrainMacroCoord east{1, 0};
    constexpr TerrainMacroCoord south{0, 1};
    const auto east_key = terrain_macro_boundary_key(center, TerrainMacroEdge::East);
    const auto west_key = terrain_macro_boundary_key(east, TerrainMacroEdge::West);
    const auto south_key = terrain_macro_boundary_key(center, TerrainMacroEdge::South);
    const auto north_key = terrain_macro_boundary_key(south, TerrainMacroEdge::North);
    CHECK(east_key == west_key);
    CHECK(south_key == north_key);
    CHECK(terrain_macro_boundary_seed(1'000U, east_key) ==
        terrain_macro_boundary_seed(1'000U, west_key));
    CHECK(terrain_macro_boundary_seed(1'000U, south_key) ==
        terrain_macro_boundary_seed(1'000U, north_key));
    CHECK(terrain_macro_seed(1'000U, center) != terrain_macro_seed(1'000U, east));
    CHECK(opposite_terrain_macro_edge(TerrainMacroEdge::West) == TerrainMacroEdge::East);
    CHECK(opposite_terrain_macro_edge(TerrainMacroEdge::North) == TerrainMacroEdge::South);
}

void compatibility_boundary_tests() {
    using namespace metroplex::terrain;
    // The type-level default stays on V3 for old fixtures and callers. Product
    // New World explicitly selects V6 without mutating this compatibility
    // boundary.
    CHECK(terrain_generator_current_version == 3U);
    CHECK(terrain_generator_max_supported_version == terrain_generator_blueprint_version);
    CHECK(terrain_generator_blueprint_version == 6U);
    TerrainConfig obsolete{};
    obsolete.generator_version = 4U;
    bool rejected_v4 = false;
    try { TerrainHeightfield invalid(obsolete); }
    catch (const std::invalid_argument&) { rejected_v4 = true; }
    CHECK(rejected_v4);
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

void world_preview_tests() {
    using namespace metroplex::terrain;
    TerrainConfig config{};
    config.fixture = TerrainFixture::RiverValley;
    config.seed = 1'000U;
    config.generator_version = terrain_generator_blueprint_version;
    const auto preview = build_terrain_world_preview(config);
    const auto repeated = build_terrain_world_preview(config);
    CHECK(preview.width == 96U);
    CHECK(preview.height == 54U);
    CHECK(preview.encoded_cells.size() ==
        static_cast<std::size_t>(preview.width) * preview.height);
    CHECK(preview.state_hash == repeated.state_hash);
    CHECK(preview.encoded_cells == repeated.encoded_cells);
    CHECK(preview.start_u >= 0.0 && preview.start_u <= 1.0);
    CHECK(preview.start_v >= 0.0 && preview.start_v <= 1.0);
    CHECK(preview.relief > 40.0);
    CHECK(preview.water_fraction > 0.0);
    CHECK(preview.buildable_fraction > 0.0);
    CHECK(std::abs(preview.water_fraction + preview.buildable_fraction +
        preview.challenging_fraction + preview.steep_fraction - 1.0) < 1.0e-9);
    CHECK(preview.encoded_cells.find_first_not_of(
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_") ==
        std::string::npos);

    config.seed = 1'001U;
    const auto another_seed = build_terrain_world_preview(config);
    CHECK(another_seed.state_hash != preview.state_hash);
    CHECK(another_seed.encoded_cells != preview.encoded_cells);

    config.blueprint_preset = TerrainBlueprintPreset::MountainBasin;
    const auto mountain_basin = build_terrain_world_preview(config);
    CHECK(mountain_basin.relief > 600.0);
    CHECK(mountain_basin.encoded_cells != another_seed.encoded_cells);
    CHECK(mountain_basin.state_hash != another_seed.state_hash);
    TerrainHeightfield mountain_field(config);
    CHECK(mountain_field.config().blueprint_preset ==
        TerrainBlueprintPreset::MountainBasin);
    const auto mountain_blueprint = TerrainBlueprint::generate({1U, config.seed,
        TerrainBlueprintPreset::MountainBasin, 16'384.0});
    const auto& mountain_peak = mountain_blueprint.mountains().front();
    CHECK(mountain_field.sample_generated_height(
        mountain_peak.center.x - mountain_blueprint.start_site().center.x,
        mountain_peak.center.z - mountain_blueprint.start_site().center.z) > 500.0F);
    CHECK(mountain_field.suggested_start().available);

    config.blueprint_preset = TerrainBlueprintPreset::LakesideBasin;
    const auto lakeside_basin = build_terrain_world_preview(config);
    CHECK(lakeside_basin.relief > 600.0);
    CHECK(lakeside_basin.water_fraction > mountain_basin.water_fraction);
    CHECK(lakeside_basin.encoded_cells != mountain_basin.encoded_cells);
    CHECK(lakeside_basin.state_hash != mountain_basin.state_hash);

    TerrainConfig rolling{};
    rolling.fixture = TerrainFixture::Rolling;
    rolling.seed = 1'000U;
    const auto legacy_preview = build_terrain_world_preview(rolling);
    CHECK(legacy_preview.encoded_cells.size() == 96U * 54U);
    CHECK(legacy_preview.relief > 0.0);

    bool rejected = false;
    try {
        [[maybe_unused]] const auto invalid = build_terrain_world_preview(config, 8U, 8U);
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    CHECK(rejected);

    rejected = false;
    try {
        auto invalid = config;
        invalid.generator_version = terrain_generator_legacy_version;
        invalid.blueprint_preset = TerrainBlueprintPreset::MountainBasin;
        [[maybe_unused]] TerrainHeightfield unsupported(invalid);
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    CHECK(rejected);
}

void heightfield_v6_tests() {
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
        const auto expected = static_cast<float>(blueprint.sample_preview(
            x + blueprint.start_site().center.x,
            z + blueprint.start_site().center.z).design_height);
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

    const auto suggested = field.suggested_start();
    CHECK(suggested.available);
    CHECK(suggested.world_x == 0.0);
    CHECK(suggested.world_z == 0.0);
    const auto start_surface = field.sample_authored_surface(0.0, 0.0);
    CHECK(start_surface.available);
    CHECK(!start_surface.water);
    CHECK(std::abs(start_surface.terrain_height - suggested.elevation) < 4.0);
    CHECK(start_surface.moisture >= 0.0 && start_surface.moisture <= 1.0);
    CHECK(start_surface.land_cover != TerrainLandCover::Water);

    const auto& river = blueprint.rivers().front();
    const auto& canonical_river = river.centerline[river.centerline.size() / 2U];
    const double river_x = canonical_river.position.x - blueprint.start_site().center.x;
    const double river_z = canonical_river.position.z - blueprint.start_site().center.z;
    const auto river_surface = field.sample_authored_surface(river_x, river_z);
    CHECK(river_surface.available);
    CHECK(river_surface.water);
    CHECK(river_surface.water_kind == TerrainWaterKind::River);
    CHECK(river_surface.water_surface > river_surface.terrain_height);
    CHECK(river_surface.landform == TerrainLandform::River);
    CHECK(river_surface.land_cover == TerrainLandCover::Water);
    // V6 has one continuous physical/presentation shore, including after edits.
    bool graded_bank = false;
    const auto before_landscape_hash = field.state_hash();
    for (int probe = 0; probe < 4096 && !graded_bank; ++probe) {
        const double angle = (probe % 128) * 6.283185307179586 / 128.0;
        const double radius = -river_surface.river_bank_distance + (probe / 128) * 0.5;
        const double x = river_x + std::cos(angle) * radius;
        const double z = river_z + std::sin(angle) * radius;
        const auto physical = field.sample_overview_surface(x, z);
        if (physical.authored.water || physical.authored.river_bank_distance < 0.1 ||
            physical.authored.river_bank_distance > 2.0 ||
            physical.authored.landform != TerrainLandform::Floodplain) continue;
        const auto visual = field.sample_landscape_surface(x, z);
        CHECK(visual.height == field.sample_render_height(x, z));
        CHECK(physical.authored.terrain_height - physical.authored.water_surface < 0.05);
        CHECK(field.state_hash() == before_landscape_hash);
        auto& edited_bank = field.ensure_resident(field.page_coord(x, z));
        edited_bank.edited = true;
        CHECK(field.sample_landscape_surface(x, z).height ==
            field.sample_overview_surface(x, z).height);
        field.release(edited_bank.coord);
        CHECK(field.sample_landscape_surface(x, z).height ==
            field.sample_overview_surface(x, z).height);
        graded_bank = true;
        break;
    }
    CHECK(graded_bank);
    const auto classified = classify_water_sample(field, river_x, river_z,
        field.sample_render_height(river_x, river_z), 0U,
        std::numeric_limits<std::uint64_t>::max(), 0);
    CHECK(classified.water);
    CHECK(classified.type == WaterBodyType::River);
    CHECK(std::abs(static_cast<double>(classified.surface_level) -
        (river_surface.water_surface + 0.02)) < 0.001);

    const auto& tributary = blueprint.valleys()[1U];
    const auto& tributary_point = tributary.centerline[tributary.centerline.size() / 2U];
    const auto tributary_surface = field.sample_authored_surface(
        tributary_point.position.x - blueprint.start_site().center.x,
        tributary_point.position.z - blueprint.start_site().center.z);
    CHECK(tributary_surface.available);
    CHECK(tributary_surface.water);
    CHECK(tributary_surface.water_kind == TerrainWaterKind::River);
    CHECK(tributary_surface.landform == TerrainLandform::River);
    CHECK(tributary_surface.water_surface > tributary_surface.terrain_height);
    const auto waterways = field.authored_waterways();
    CHECK(waterways.size() == blueprint.valleys().size());
    CHECK(waterways.front().main_channel);
    CHECK(std::all_of(std::next(waterways.begin()), waterways.end(),
        [](const TerrainAuthoredWaterway& value) { return !value.main_channel; }));

    const double authored_half = blueprint.config().macro_region_size *
        (static_cast<double>(blueprint.config().macro_region_radius) + 0.5);
    const double authored_east_world = authored_half - blueprint.start_site().center.x;
    const auto boundary_surface = field.sample_authored_surface(authored_east_world, 0.0);
    const auto outside_surface = field.sample_authored_surface(authored_east_world + 1.0, 0.0);
    CHECK(boundary_surface.available);
    CHECK(!outside_surface.available);
    const float boundary_height = field.sample_generated_height(authored_east_world, 0.0);
    const float outside_height = field.sample_generated_height(authored_east_world + 1.0, 0.0);
    CHECK(std::isfinite(boundary_height));
    CHECK(std::isfinite(outside_height));
    CHECK(std::abs(outside_height - boundary_height) < 0.1F);

    const auto river_page = field.page_coord(river_x, river_z);
    for (std::int32_t z = river_page.z - 1; z <= river_page.z + 1; ++z) {
        for (std::int32_t x = river_page.x - 1; x <= river_page.x + 1; ++x) {
            field.ensure_resident({x, z});
        }
    }
    const auto hydrology = HydrologySnapshot::build(field);
    const auto water = WaterGeographySnapshot::build(field, hydrology);
    CHECK(hydrology.validate());
    CHECK(water.validate());
    CHECK(water.metrics().river_cells > 0U);
    CHECK(water.metrics().lake_cells == 0U);
    CHECK(water.metrics().ocean_cells == 0U);

    auto lakeside_config = config;
    lakeside_config.blueprint_preset = TerrainBlueprintPreset::LakesideBasin;
    TerrainHeightfield lakeside_field(lakeside_config);
    const auto lakeside_blueprint = TerrainBlueprint::generate({1U, config.seed,
        TerrainBlueprintPreset::LakesideBasin, 16'384.0});
    const auto& lake = lakeside_blueprint.lakes().front();
    const double lake_x = lake.center.x - lakeside_blueprint.start_site().center.x;
    const double lake_z = lake.center.z - lakeside_blueprint.start_site().center.z;
    const auto lake_surface = lakeside_field.sample_authored_surface(lake_x, lake_z);
    CHECK(lake_surface.available);
    CHECK(lake_surface.water);
    CHECK(lake_surface.water_kind == TerrainWaterKind::Lake);
    CHECK(lake_surface.landform == TerrainLandform::Lake);
    // Both ends of the shore grading must join continuously. The old shelf
    // met water but jumped tens of metres at its outer edge (a visible wall).
    std::size_t checked_lake_sections = 0U;
    for (int direction = 0; direction < 24; ++direction) {
        const double angle = direction * 6.283185307179586 / 24.0;
        const auto sample_at = [&](double distance) {
            const double q = 1.0 + distance / lake.minor_radius;
            const double lx = std::cos(angle) * lake.major_radius * q;
            const double lz = std::sin(angle) * lake.minor_radius * q;
            return lakeside_blueprint.sample_preview(
                lake.center.x + lx * lake.major_axis.x - lz * lake.major_axis.z,
                lake.center.z + lx * lake.major_axis.z + lz * lake.major_axis.x);
        };
        for (const double boundary : {0.0, lake.shoreline_width * .42, lake.shoreline_width}) {
            const auto before = sample_at(boundary - .01);
            const auto after = sample_at(boundary + .01);
            // River confluences have their own water course profile.
            if (before.water_kind == TerrainWaterKind::River || after.water_kind == TerrainWaterKind::River) continue;
            CHECK(std::abs(before.design_height - after.design_height) < .10);
            ++checked_lake_sections;
        }
        const auto low = sample_at(1.0), high = sample_at(20.0);
        if (!low.water && !high.water) {
            CHECK(std::abs(high.design_height - low.design_height) / 19.0 < .10);
        }
    }
    CHECK(checked_lake_sections >= 48U);
    const auto classified_lake = classify_water_sample(lakeside_field, lake_x, lake_z,
        lakeside_field.sample_render_height(lake_x, lake_z), 0U,
        std::numeric_limits<std::uint64_t>::max(), 0);
    CHECK(classified_lake.water);
    CHECK(classified_lake.type == WaterBodyType::Lake);
    const auto lake_page = lakeside_field.page_coord(lake_x, lake_z);
    for (std::int32_t z = lake_page.z - 1; z <= lake_page.z + 1; ++z) {
        for (std::int32_t x = lake_page.x - 1; x <= lake_page.x + 1; ++x) {
            lakeside_field.ensure_resident({x, z});
        }
    }
    const auto lake_hydrology = HydrologySnapshot::build(lakeside_field);
    const auto lake_water = WaterGeographySnapshot::build(lakeside_field, lake_hydrology);
    CHECK(lake_water.validate());
    CHECK(lake_water.metrics().lake_cells > 0U);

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
    macro_addressing_tests();
    compatibility_boundary_tests();
    world_preview_tests();
    heightfield_v6_tests();
    if (failures == 0) std::cout << "metroplex_terrain_blueprint_tests: all checks passed\n";
    else std::cout << "metroplex_terrain_blueprint_tests: " << failures << " failure(s)\n";
    return failures == 0 ? 0 : 1;
}
