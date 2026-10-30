#include "engine/terrain/terrain_blueprint.h"
#include "engine/terrain/terrain_blueprint_diagnostics.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/terrain/terrain_geomorphology.h"
#include "engine/terrain/hachiyo_region.h"
#include "engine/terrain/terrain_world_preview.h"
#include "engine/terrain/hydrology.h"
#include "engine/terrain/water_geography.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <numbers>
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
    CHECK(start.land_cover != TerrainLandCover::Forest);
    CHECK(start.land_cover != TerrainLandCover::SparseForest);
    CHECK(std::isfinite(start.design_height));

    // Ecology is seeded in world space, not inferred from camera distance or
    // fixed river bands. A broad sample must contain connected forest cores,
    // sparse edges and open land while preserving the accessible start plain.
    std::size_t forest_samples = 0U, sparse_samples = 0U, open_samples = 0U;
    std::size_t adjacent_forest_samples = 0U;
    constexpr int ecology_grid = 49;
    constexpr double ecology_step = 220.0;
    std::array<bool, ecology_grid * ecology_grid> forest_mask{};
    for (int z = 0; z < ecology_grid; ++z) {
        for (int x = 0; x < ecology_grid; ++x) {
            const auto sample = first.sample_preview(
                first.start_site().center.x + (x - ecology_grid / 2) * ecology_step,
                first.start_site().center.z + (z - ecology_grid / 2) * ecology_step);
            const auto index = static_cast<std::size_t>(z * ecology_grid + x);
            forest_mask[index] = sample.land_cover == TerrainLandCover::Forest;
            forest_samples += forest_mask[index] ? 1U : 0U;
            sparse_samples += sample.land_cover == TerrainLandCover::SparseForest ? 1U : 0U;
            open_samples += sample.land_cover == TerrainLandCover::OpenLand ||
                sample.land_cover == TerrainLandCover::Grassland ? 1U : 0U;
        }
    }
    for (int z = 1; z + 1 < ecology_grid; ++z) {
        for (int x = 1; x + 1 < ecology_grid; ++x) {
            const auto index = static_cast<std::size_t>(z * ecology_grid + x);
            if (!forest_mask[index]) continue;
            const bool neighbor = forest_mask[index - 1U] || forest_mask[index + 1U] ||
                forest_mask[index - ecology_grid] || forest_mask[index + ecology_grid];
            adjacent_forest_samples += neighbor ? 1U : 0U;
        }
    }
    CHECK(forest_samples > 20U);
    CHECK(sparse_samples > 20U);
    CHECK(open_samples > 100U);
    CHECK(adjacent_forest_samples * 2U > forest_samples);

    auto revised_ecology_config=config;
    revised_ecology_config.blueprint_version=2U;
    const auto revised_ecology=TerrainBlueprint::generate(revised_ecology_config);
    std::size_t revised_scarps=0U,wooded_scarps=0U,open_scarps=0U;
    for(int z=-64;z<=64;++z) for(int x=-64;x<=64;++x) {
        const double px=first.start_site().center.x+x*64.0;
        const double pz=first.start_site().center.z+z*64.0;
        const auto legacy=first.sample_preview(px,pz);
        if(legacy.landform==TerrainLandform::TerraceScarp)
            CHECK(legacy.land_cover==TerrainLandCover::Forest ||
                legacy.land_cover==TerrainLandCover::RiparianForest);
        const auto revised=revised_ecology.sample_preview(px,pz);
        if(revised.landform!=TerrainLandform::TerraceScarp) continue;
        ++revised_scarps;
        wooded_scarps+=(revised.land_cover==TerrainLandCover::Forest ||
            revised.land_cover==TerrainLandCover::RiparianForest) ? 1U : 0U;
        open_scarps+=(revised.land_cover==TerrainLandCover::Grassland ||
            revised.land_cover==TerrainLandCover::SparseForest) ? 1U : 0U;
    }
    CHECK(revised_scarps>20U);
    CHECK(wooded_scarps>5U && open_scarps>5U);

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

void authoritative_channel_shape_tests() {
    using namespace metroplex::terrain;
    constexpr std::array seeds{1'000ULL, 2'731ULL, 9'001ULL,
        16'231'986'488'583'229'752ULL};
    for (const auto seed : seeds) {
        TerrainBlueprintConfig config{};
        config.seed = seed;
        config.blueprint_version = 6U;
        const auto blueprint = TerrainBlueprint::generate(config);
        std::string error;
        CHECK(blueprint.validate(&error));
        const auto& river = blueprint.rivers().front();
        const auto& valley = blueprint.valleys().front();
        CHECK(river.centerline.size() == valley.centerline.size());

        double minimum_width = std::numeric_limits<double>::infinity();
        double maximum_width = 0.0;
        double maximum_migration = 0.0;
        bool migration_changes_side = false;
        double previous_migration = 0.0;
        std::size_t asymmetric_sections = 0U;
        std::size_t contrasting_banks = 0U;
        std::size_t continuous_shores = 0U;
        for (std::size_t index = 2U; index + 2U < river.centerline.size(); index += 7U) {
            const auto& point = river.centerline[index];
            minimum_width = std::min(minimum_width, point.width);
            maximum_width = std::max(maximum_width, point.width);
            const auto& guide = valley.centerline[index];
            const auto& before = valley.centerline[index - 1U].position;
            const auto& after = valley.centerline[index + 1U].position;
            const double dx = after.x - before.x, dz = after.z - before.z;
            const double tangent_length = std::max(1.0, std::hypot(dx, dz));
            const double nx = -dz / tangent_length, nz = dx / tangent_length;
            const double migration = (point.position.x - guide.position.x) * nx +
                (point.position.z - guide.position.z) * nz;
            maximum_migration = std::max(maximum_migration, std::abs(migration));
            migration_changes_side |= migration * previous_migration < -1.0;
            if (std::abs(migration) > 1.0) previous_migration = migration;

            const auto sample_lateral = [&](double scale) {
                return blueprint.sample_preview(point.position.x + nx * point.width * scale,
                    point.position.z + nz * point.width * scale);
            };
            const auto left = sample_lateral(0.31);
            const auto right = sample_lateral(-0.31);
            if (left.water && right.water &&
                std::abs(left.design_height - right.design_height) > 0.08) {
                ++asymmetric_sections;
            }
            const auto left_bank = sample_lateral(0.5 + 16.0 / point.width);
            const auto right_bank = sample_lateral(-0.5 - 16.0 / point.width);
            if (!left_bank.water && !right_bank.water &&
                std::abs((left_bank.design_height - left_bank.water_surface) -
                    (right_bank.design_height - right_bank.water_surface)) > 0.18) {
                ++contrasting_banks;
            }
            const auto left_edge_in = sample_lateral(0.4999);
            const auto left_edge_out = sample_lateral(0.5001);
            const auto right_edge_in = sample_lateral(-0.4999);
            const auto right_edge_out = sample_lateral(-0.5001);
            if (std::abs(left_edge_in.design_height - left_edge_out.design_height) < 0.10 &&
                std::abs(right_edge_in.design_height - right_edge_out.design_height) < 0.10) {
                ++continuous_shores;
            }
        }
        CHECK(maximum_width - minimum_width > 24.0);
        CHECK(maximum_migration > 7.0);
        CHECK(maximum_migration / maximum_width > 0.18);
        CHECK(migration_changes_side);
        CHECK(asymmetric_sections > 8U);
        CHECK(contrasting_banks > 8U);
        CHECK(continuous_shores > 30U);

        // The final dry-bank pass must remain authoritative even where a
        // mountain or ridge overlaps the channel.  Exercise both banks across
        // many longitudinal sections, including the originally reported seed.
        // Near-water slopes are intentionally strict; the outer-apron checks
        // guard both blend joins against a discontinuous retaining wall.
        std::size_t graded_sections = 0U;
        for (std::size_t index = 3U; index + 3U < river.centerline.size(); index += 11U) {
            const auto& point = river.centerline[index];
            const auto& before = river.centerline[index - 1U].position;
            const auto& after = river.centerline[index + 1U].position;
            const double dx = after.x - before.x, dz = after.z - before.z;
            const double length = std::max(1.0, std::hypot(dx, dz));
            const double nx = -dz / length, nz = dx / length;
            for (const double side : {-1.0, 1.0}) {
                const auto sample_bank = [&](double dry_distance) {
                    const double offset = point.width * 0.5 + dry_distance;
                    return blueprint.sample_preview(point.position.x + nx * side * offset,
                        point.position.z + nz * side * offset);
                };
                const auto edge = sample_bank(0.05);
                const auto near = sample_bank(2.05);
                const auto inner = sample_bank(18.05);
                if (edge.water || near.water || inner.water) continue;
                CHECK(std::abs(edge.design_height - edge.water_surface) < 0.08);
                CHECK(std::abs(near.design_height - edge.design_height) / 2.0 < 0.12);
                CHECK(std::abs(inner.design_height - near.design_height) / 16.0 < 0.20);

                // Sampling either side of the nominal minimum apron and of
                // the local shelf end catches jumps independently of noise.
                for (const double boundary : {96.0, 144.0}) {
                    const auto lhs = sample_bank(boundary - 0.02);
                    const auto rhs = sample_bank(boundary + 0.02);
                    CHECK(std::abs(lhs.design_height - rhs.design_height) < 0.25);
                }
                ++graded_sections;
            }
        }
        CHECK(graded_sections > 45U);

        // Tributaries must curve without losing their exact, wet confluence.
        for (std::size_t valley_index = 1U; valley_index < blueprint.valleys().size(); ++valley_index) {
            const auto& tributary = blueprint.valleys()[valley_index].centerline;
            double accumulated_turn = 0.0;
            for (std::size_t index = 2U; index < tributary.size(); ++index) {
                const double ax = tributary[index - 1U].position.x - tributary[index - 2U].position.x;
                const double az = tributary[index - 1U].position.z - tributary[index - 2U].position.z;
                const double bx = tributary[index].position.x - tributary[index - 1U].position.x;
                const double bz = tributary[index].position.z - tributary[index - 1U].position.z;
                accumulated_turn += std::abs(ax * bz - az * bx) /
                    std::max(1.0, std::hypot(ax, az) * std::hypot(bx, bz));
            }
            CHECK(accumulated_turn > 0.08);
            const auto mouth = blueprint.sample_preview(tributary.back().position.x,
                tributary.back().position.z);
            CHECK(mouth.water);
            CHECK(mouth.water_kind == TerrainWaterKind::River);
        }
    }
}

void physical_relief_tests() {
    using namespace metroplex::terrain;
    constexpr std::array seeds{1'000ULL,2'731ULL,9'001ULL};
    constexpr std::array presets{TerrainBlueprintPreset::RiverTerrace,
        TerrainBlueprintPreset::MountainBasin,TerrainBlueprintPreset::LakesideBasin};
    for(const auto seed:seeds) for(const auto preset:presets) {
        TerrainBlueprintConfig config{};config.seed=seed;config.preset=preset;
        const auto blueprint=TerrainBlueprint::generate(config);
        const auto repeat=TerrainBlueprint::generate(config);
        CHECK(blueprint.state_hash()==repeat.state_hash());

        double start_min=std::numeric_limits<double>::infinity();
        double start_max=-std::numeric_limits<double>::infinity();
        double start_min_x=0.0,start_min_z=0.0,start_max_x=0.0,start_max_z=0.0;
        TerrainLandform start_min_landform{},start_max_landform{};
        for(int z=-2;z<=2;++z) for(int x=-2;x<=2;++x) {
            const double wx=blueprint.start_site().center.x+x*80.0;
            const double wz=blueprint.start_site().center.z+z*80.0;
            const auto sample=blueprint.sample_preview(wx,wz);
            CHECK(!sample.water);
            if(sample.design_height<start_min) {start_min=sample.design_height;
                start_min_x=wx;start_min_z=wz;start_min_landform=sample.landform;}
            if(sample.design_height>start_max) {start_max=sample.design_height;
                start_max_x=wx;start_max_z=wz;start_max_landform=sample.landform;}
        }
        // The new relief mask is exactly zero across the central buildable pad.
        if(!(start_max-start_min<2.5)) std::cerr<<"start relief seed="<<seed<<
            " preset="<<static_cast<int>(preset)<<" min="<<start_min<<
            " at "<<start_min_x<<','<<start_min_z<<" landform="<<
            static_cast<int>(start_min_landform)<<" max="<<start_max<<" at "<<
            start_max_x<<','<<start_max_z<<" landform="<<
            static_cast<int>(start_max_landform)<<'\n';
        CHECK(start_max-start_min<2.5);

        std::size_t protected_dry=0U,curved_plain=0U;
        constexpr double step=96.0;
        for(int z=-42;z<=42;z+=2) for(int x=-42;x<=42;x+=2) {
            const double wx=blueprint.start_site().center.x+x*step;
            const double wz=blueprint.start_site().center.z+z*step;
            const auto center=blueprint.sample_preview(wx,wz);
            const auto east=blueprint.sample_preview(wx+step,wz);
            const auto west=blueprint.sample_preview(wx-step,wz);
            const auto north=blueprint.sample_preview(wx,wz-step);
            const auto south=blueprint.sample_preview(wx,wz+step);
            for(const auto& sample:{center,east,west,north,south}) if(!sample.water) {
                CHECK(sample.design_height>=sample.water_surface+0.009);
                ++protected_dry;
            }
            const bool plain=center.landform==TerrainLandform::Floodplain ||
                center.landform==TerrainLandform::Terrace ||
                center.landform==TerrainLandform::Foothill;
            const auto same_plain=[&](const TerrainBlueprintSample& sample) {
                return !sample.water && (sample.landform==TerrainLandform::Floodplain ||
                    sample.landform==TerrainLandform::Terrace ||
                    sample.landform==TerrainLandform::Foothill);
            };
            if(!center.water && plain && same_plain(east)&&same_plain(west)&&
                same_plain(north)&&same_plain(south)&&center.river_bank_distance>450.0) {
                const double slope=std::max({std::abs(east.design_height-west.design_height),
                    std::abs(north.design_height-south.design_height)})/(2.0*step);
                if(!(slope<0.65)) std::cerr<<"plain slope seed="<<seed<<
                    " preset="<<static_cast<int>(preset)<<" x="<<wx<<" z="<<wz<<
                    " h="<<center.design_height<<" e="<<east.design_height<<
                    " w="<<west.design_height<<" n="<<north.design_height<<
                    " s="<<south.design_height<<" landform="<<
                    static_cast<int>(center.landform)<<" neighborLandforms="<<
                    static_cast<int>(east.landform)<<','<<static_cast<int>(west.landform)<<','<<
                    static_cast<int>(north.landform)<<','<<static_cast<int>(south.landform)<<
                    " slope="<<slope<<'\n';
                CHECK(slope<0.65);
                const double curvature=std::abs(east.design_height+west.design_height+
                    north.design_height+south.design_height-4.0*center.design_height);
                curved_plain+=curvature>0.08?1U:0U;
            }
        }
        CHECK(protected_dry>500U);
        CHECK(curved_plain>20U);

        const auto& mountain=blueprint.mountains().front();
        double radial_min=std::numeric_limits<double>::infinity();
        double radial_max=-std::numeric_limits<double>::infinity();
        for(int direction=0;direction<16;++direction) {
            const double angle=direction*6.283185307179586/16.0;
            const double local_x=std::cos(angle)*mountain.major_radius*.58;
            const double local_z=std::sin(angle)*mountain.minor_radius*.58;
            const double c=std::cos(mountain.rotation),s=std::sin(mountain.rotation);
            const auto sample=blueprint.sample_preview(mountain.center.x+local_x*c-local_z*s,
                mountain.center.z+local_x*s+local_z*c);
            radial_min=std::min(radial_min,sample.design_height);
            radial_max=std::max(radial_max,sample.design_height);
        }
        CHECK(radial_max-radial_min>4.0);
    }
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
    CHECK(terrain_generator_new200k_version == 16U);
    CHECK(terrain_generator_natural_version == 17U);
    CHECK(terrain_generator_dramatic_blueprint_version == 18U);
    CHECK(terrain_generator_max_supported_version == terrain_generator_dramatic_blueprint_version);
    CHECK(terrain_generator_is_blueprint(18U) && terrain_generator_is_expansive(18U) &&
        terrain_generator_is_expansive(13U) && !terrain_generator_is_expansive(12U));
    CHECK(terrain_blueprint_recipe_version(18U) == 7U && terrain_blueprint_recipe_version(13U) == 6U &&
        terrain_blueprint_recipe_version(12U) == 5U && terrain_blueprint_recipe_version(6U) == 1U);
    CHECK(terrain_generator_alpine_blueprint_version == 9U);
    CHECK(terrain_generator_alpine_hachiyo_version == 10U);
    CHECK(terrain_generator_confluence_blueprint_version == 11U);
    CHECK(terrain_generator_erosion_blueprint_version == 12U);
    CHECK(terrain_generator_expansive_blueprint_version == 13U);
    CHECK(terrain_generator_japan_dem_version == 14U);
    CHECK(terrain_generator_japan_full_version == 15U);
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
    if(!(std::abs(outside_height-boundary_height)<0.1F))
        std::cerr<<"atlas boundary seed="<<config.seed<<" preset="<<
            static_cast<int>(config.blueprint_preset)<<" x="<<authored_east_world<<
            " boundary="<<boundary_height<<" outside="<<outside_height<<'\n';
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

void connected_drainage_tests() {
    using namespace metroplex::terrain;
    constexpr double phase = 0.42;
    for (int index=0;index<5;++index) for (int side : {-1,1}) {
        const double parent = radial_parent_angle(index,0.72,phase);
        CHECK(std::abs(drainage_angular_distance(
            radial_branch_angle(index,side,0.72,phase),parent)) < 1e-12);
        CHECK(std::abs(drainage_angular_distance(
            radial_tertiary_angle(index,side,0.43,phase),
            radial_branch_angle(index,side,0.43,phase))) < 1e-12);
        const auto upstream = radial_drainage(0.50,
            radial_branch_angle(index,side,0.50,phase),phase,850.0);
        CHECK(upstream.incision > 0.05);
        const auto left = radial_drainage(0.72-1e-5,
            radial_branch_angle(index,side,0.72-1e-5,phase),phase,850.0);
        const auto right = radial_drainage(0.72+1e-5,
            radial_parent_angle(index,0.72+1e-5,phase),phase,850.0);
        CHECK(std::abs(left.incision-right.incision) < 0.01);
    }
    for (int index=0;index<5;++index) for (int side : {-1,1}) {
        const double parent=radial_parent_angle(index,0.80,phase,true);
        CHECK(std::abs(drainage_angular_distance(
            radial_branch_angle(index,side,0.80,phase,true),parent)) < 1e-12);
        const auto tributary=radial_drainage(0.50,
            radial_branch_angle(index,side,0.50,phase,true),phase,850.0,true);
        CHECK(tributary.incision > 0.15);
    }
    CHECK(std::abs(radial_parent_angle(0,0.50,phase,true)-
        radial_parent_angle(0,0.50,phase,false)) > 0.001);
    const auto fan = radial_drainage(1.0,radial_parent_angle(0,1.0,phase),phase,850.0);
    CHECK(fan.deposition > 0.1);
    const auto hachiyo_parent = linear_parent_center(2,0.77,121.0,670.0);
    CHECK(std::abs(linear_branch_center(2,1,0.77,121.0,670.0)-hachiyo_parent)<1e-10);
    const auto hachiyo_fan=linear_drainage(1.0,
        linear_parent_center(2,1.0,121.0,670.0),121.0,670.0);
    CHECK(hachiyo_fan.deposition > 0.1);
}

void terrace_shadow_continuity_tests() {
    using namespace metroplex::terrain;
    const auto profile_at = [](const std::vector<TerrainProfilePoint>& profile,
                                double longitudinal) {
        if (longitudinal <= profile.front().distance) return profile.front().value;
        for (std::size_t index = 1U; index < profile.size(); ++index) {
            if (longitudinal > profile[index].distance) continue;
            const auto& a = profile[index - 1U];
            const auto& b = profile[index];
            const double t = (longitudinal - a.distance) / (b.distance - a.distance);
            return a.value + (b.value - a.value) * t;
        }
        return profile.back().value;
    };
    for (const auto seed : {1'000ULL, 2'731ULL, 9'001ULL,
             5'933'006'331'412'893'383ULL}) {
        TerrainBlueprintConfig config{};
        config.seed = seed;
        config.blueprint_version = 6U;
        const auto blueprint = TerrainBlueprint::generate(config);
        const auto& river = blueprint.rivers().front();
        for (const auto numerator : {1U, 2U, 3U}) {
            const auto index = river.centerline.size() * numerator / 4U;
            const auto& point = river.centerline[index];
            const auto& before = river.centerline[index - 1U].position;
            const auto& after = river.centerline[index + 1U].position;
            const double dx = after.x - before.x, dz = after.z - before.z;
            const double tangent_length = std::hypot(dx, dz);
            const double nx = -dz / tangent_length, nz = dx / tangent_length;
            for (const auto side : {-1.0, 1.0}) {
                const auto bank = side > 0.0 ? TerrainRiverBank::Left : TerrainRiverBank::Right;
                const auto* first = static_cast<const TerrainTerrace*>(nullptr);
                const auto* second = static_cast<const TerrainTerrace*>(nullptr);
                for (const auto& terrace : blueprint.terraces()) {
                    if (terrace.river_id != river.id || terrace.bank != bank) continue;
                    if (terrace.level == 1U) first = &terrace;
                    if (terrace.level == 2U) second = &terrace;
                }
                CHECK(first != nullptr && second != nullptr);
                if (first == nullptr || second == nullptr) continue;
                const double s = point.longitudinal;
                const double first_inner = profile_at(first->inner_offset, s);
                const double first_scarp_end = first_inner + profile_at(first->scarp_width, s);
                const double second_inner = profile_at(second->inner_offset, s);
                const double second_scarp_end = second_inner + profile_at(second->scarp_width, s);
                const double second_outer = profile_at(second->outer_offset, s);
                // Sweep across every terrace material boundary, including the
                // floodplain seam that previously cast a long jagged shadow.
                for (const double boundary : {first_inner, first_scarp_end,
                         second_inner, second_scarp_end, second_outer}) {
                    double previous_height = 0.0;
                    for (int step = -25; step <= 25; ++step) {
                        const double offset = boundary + static_cast<double>(step) * 0.2;
                        const auto sample = blueprint.sample_preview(
                            point.position.x + nx * side * offset,
                            point.position.z + nz * side * offset);
                        if (step > -25) {
                            CHECK(std::abs(sample.design_height - previous_height) < 0.5);
                        }
                        previous_height = sample.design_height;
                    }
                }
            }
        }
    }
}

void dramatic_world_tests() {
    using namespace metroplex::terrain;
    // V18 keeps the buildable start and the V13 river layout, but replaces
    // the elliptical fan mountains and smooth outer biome with ridged ranges.
    TerrainConfig config{};
    config.fixture = TerrainFixture::RiverValley;
    config.seed = 1701U;
    config.generator_version = terrain_generator_dramatic_blueprint_version;
    TerrainHeightfield dramatic(config);
    TerrainHeightfield repeat(config);
    config.generator_version = terrain_generator_expansive_blueprint_version;
    TerrainHeightfield expansive(config);
    CHECK(dramatic.sample_generated_height(0.0, 0.0) ==
        expansive.sample_generated_height(0.0, 0.0));
    float dramatic_peak = -1.0e9F, expansive_peak = -1.0e9F;
    for (int z = -40; z <= 40; ++z) for (int x = -40; x <= 40; ++x) {
        const double wx = x * 800.0, wz = z * 800.0;
        const float a = dramatic.sample_generated_height(wx, wz);
        CHECK(std::isfinite(a) && a == repeat.sample_generated_height(wx, wz));
        dramatic_peak = std::max(dramatic_peak, a);
        expansive_peak = std::max(expansive_peak, expansive.sample_generated_height(wx, wz));
    }
    CHECK(dramatic_peak > expansive_peak + 200.0F);
    // Ridged crests stay continuous: no metre-step seams between samples.
    for (int i = 0; i < 2'000; ++i) {
        const double wx = 30'000.0 + i * 2.0;
        CHECK(std::abs(dramatic.sample_generated_height(wx, 9'000.0) -
            dramatic.sample_generated_height(wx + 1.0, 9'000.0)) < 6.0F);
    }
    CHECK(terrain_gradient_noise(7U, 12.5, -3.25, 100.0) ==
        terrain_gradient_noise(7U, 12.5, -3.25, 100.0));
    const double ridged = terrain_ridged_noise(7U, 1'234.0, -567.0, 1'000.0, 8U);
    CHECK(ridged >= 0.0 && ridged <= 1.0);
}

void expansive_world_tests() {
    using namespace metroplex::terrain;
    TerrainConfig config{};
    config.fixture = TerrainFixture::RiverValley;
    config.seed = 1701U;
    config.generator_version = terrain_generator_expansive_blueprint_version;
    TerrainHeightfield expanded(config);
    TerrainHeightfield same_seed(config);
    config.generator_version = terrain_generator_erosion_blueprint_version;
    TerrainHeightfield legacy(config);
    CHECK(expanded.sample_generated_height(0.0, 0.0) ==
        legacy.sample_generated_height(0.0, 0.0));
    const auto blueprint = TerrainBlueprint::generate({6U, config.seed,
        TerrainBlueprintPreset::RiverTerrace, 16'384.0});
    const double edge = 24'576.0 - blueprint.start_site().center.x;
    CHECK(legacy.sample_authored_surface(edge + 1.0, 0.0).available == false);
    CHECK(expanded.sample_authored_surface(edge + 1.0, 0.0).available);
    CHECK(std::abs(expanded.sample_generated_height(edge, 0.0) -
        expanded.sample_generated_height(edge + 1.0, 0.0)) < 0.1F);
    CHECK(std::abs(expanded.sample_generated_height(edge + 8'191.0, 0.0) -
        expanded.sample_generated_height(edge + 8'193.0, 0.0)) < 1.0F);

    bool mountain = false, forest = false, open = false;
    bool seed_difference = false, legacy_difference = false;
    config.generator_version = terrain_generator_expansive_blueprint_version;
    config.seed = 1702U;
    TerrainHeightfield other_seed(config);
    for (int z = -6; z <= 6; ++z) for (int x = 0; x <= 12; ++x) {
        const double wx = edge + 8'192.0 + x * 8'192.0;
        const double wz = z * 8'192.0;
        const auto a = expanded.sample_authored_surface(wx, wz);
        const auto b = same_seed.sample_authored_surface(wx, wz);
        CHECK(a.available && b.available);
        CHECK(a.land_cover == b.land_cover && a.landform == b.landform);
        CHECK(expanded.sample_generated_height(wx, wz) ==
            same_seed.sample_generated_height(wx, wz));
        mountain |= a.landform == TerrainLandform::Mountain;
        forest |= a.land_cover == TerrainLandCover::Forest;
        open |= a.land_cover == TerrainLandCover::OpenLand ||
            a.land_cover == TerrainLandCover::Grassland;
        seed_difference |= std::abs(expanded.sample_generated_height(wx, wz) -
            other_seed.sample_generated_height(wx, wz)) > 1.0F;
        legacy_difference |= std::abs(expanded.sample_generated_height(wx, wz) -
            legacy.sample_generated_height(wx, wz)) > 50.0F;
    }
    CHECK(mountain && forest && open && seed_difference && legacy_difference);
    // The fixed camera footprint repeatedly reads the same generated lattice
    // vertices. Cached fallback samples must survive interleaved world seeds,
    // and resident or edited page authority must still win over that cache.
    constexpr double camera_x = 3312.3, camera_z = 1641.0;
    const auto uncached_height = expanded.sample_render_height(camera_x, camera_z);
    for (int repeat = 0; repeat < 4; ++repeat) {
        (void)other_seed.sample_render_height(camera_x, camera_z);
        CHECK(expanded.sample_render_height(camera_x, camera_z) == uncached_height);
        CHECK(same_seed.sample_render_height(camera_x, camera_z) == uncached_height);
    }
    const auto camera_page = expanded.page_coord(camera_x, camera_z);
    auto& authoritative_page = expanded.ensure_resident(camera_page);
    CHECK(std::abs(expanded.sample_render_height(camera_x, camera_z) - uncached_height) < 1.0e-4F);
    std::fill(authoritative_page.heights.begin(), authoritative_page.heights.end(),
        uncached_height + 80.0F);
    authoritative_page.edited = true;
    CHECK(std::abs(expanded.sample_render_height(camera_x, camera_z) -
        (uncached_height + 80.0F)) < 1.0e-4F);
    CHECK(expanded.release(camera_page));
    CHECK(std::abs(expanded.sample_render_height(camera_x, camera_z) -
        (uncached_height + 80.0F)) < 1.0e-4F);
    const auto left = expanded.generate_page_copy({2'000, -1'000});
    const auto right = expanded.generate_page_copy({2'001, -1'000});
    for (std::uint32_t row = 0U; row < config.resolution; ++row) {
        CHECK(left.heights[static_cast<std::size_t>(row) * config.resolution +
            config.resolution - 1U] ==
            right.heights[static_cast<std::size_t>(row) * config.resolution]);
    }
    std::string error;
    TerrainHeightfield loaded;
    CHECK(loaded.restore_persistent_state(expanded.capture_persistent_state(), &error));
    CHECK(loaded.config().generator_version == terrain_generator_expansive_blueprint_version);
    CHECK(loaded.sample_generated_height(edge + 40'000.0, 0.0) ==
        expanded.sample_generated_height(edge + 40'000.0, 0.0));
}

void hierarchical_mountain_tests() {
    using namespace metroplex::terrain;
    constexpr double phase = 0.31;
    constexpr double q = 0.55;
    constexpr double radius = 3'200.0;
    const double trunk = phase + 0.105 * std::sin(phase) +
        0.085 * std::sin(q * 3.7);
    const double split = (0.24 + 0.045 * std::sin(phase)) *
        (1.0 - drainage_ramp(0.90 + 0.05 * std::sin(phase) - 0.32,
            0.90 + 0.05 * std::sin(phase), q));
    const double branch = trunk + split +
        split * 0.14 * std::sin(q * 8.0 + 1.0);
    const auto old_branch = alpine_radial_drainage(q, branch, phase, radius);
    const auto new_branch = alpine_radial_drainage(q, branch, phase, radius, true);
    CHECK(new_branch.incision > old_branch.incision + 0.10);
    CHECK(new_branch.incision <= 1.0);
    // Preserve the old V9/V11 analytic geometry exactly when hierarchy is off.
    CHECK(old_branch.incision ==
        alpine_radial_drainage(q, branch, phase, radius, false).incision);
    CHECK(alpine_radial_drainage(1.30, branch, phase, radius, true).incision == 0.0);
    // Sharp upper catchments must return to a broad receiving valley before
    // reaching the buildable foothill and alluvial bank.
    for (const double outlet_q : {0.90, 1.00}) {
        for (int i = 0; i < 64; ++i) {
            const double angle = 2.0 * std::numbers::pi * i / 64.0;
            CHECK(alpine_radial_drainage(outlet_q, angle, phase, radius, true).incision ==
                alpine_radial_drainage(outlet_q, angle, phase, radius).incision);
        }
    }

    for (const auto preset : {TerrainBlueprintPreset::RiverTerrace,
             TerrainBlueprintPreset::MountainBasin,
             TerrainBlueprintPreset::LakesideBasin}) {
        TerrainBlueprintConfig config{};
        config.seed = 1'701U;
        config.preset = preset;
        config.blueprint_version = 4U;
        const auto before = TerrainBlueprint::generate(config);
        config.blueprint_version = 5U;
        const auto after = TerrainBlueprint::generate(config);
        CHECK(after.validate());
        CHECK(before.start_site().center == after.start_site().center);
        const auto start = before.start_site().center;
        CHECK(std::abs(before.sample_preview(start.x, start.z).design_height -
            after.sample_preview(start.x, start.z).design_height) < 1.0e-6);
        CHECK(before.state_hash() != after.state_hash());
        config.blueprint_version = 6U;
        const auto new_world = TerrainBlueprint::generate(config);
        CHECK(new_world.validate());
        CHECK(after.start_site().center == new_world.start_site().center);
        CHECK(after.start_site().elevation == new_world.start_site().elevation);
        CHECK(after.state_hash() != new_world.state_hash());
    }
}

void landform_version_tests() {
    using namespace metroplex::terrain;
    TerrainBlueprintConfig legacy_config{};
    legacy_config.seed = 1701U;
    const auto legacy = TerrainBlueprint::generate(legacy_config);
    legacy_config.blueprint_version = 2U;
    const auto revised = TerrainBlueprint::generate(legacy_config);
    CHECK(revised.validate());
    CHECK(revised.state_hash() != legacy.state_hash());
    legacy_config.blueprint_version = 3U;
    const auto alpine = TerrainBlueprint::generate(legacy_config);
    CHECK(alpine.validate());
    CHECK(alpine.state_hash() != revised.state_hash());
    const double trunk_angle = 0.31 + 0.105 * std::sin(0.31) +
        0.085 * std::sin(0.55 * 3.7);
    const auto trunk = alpine_radial_drainage(0.55, trunk_angle, 0.31, 3200.0);
    const auto interfluve = alpine_radial_drainage(0.55, trunk_angle + 0.33, 0.31, 3200.0);
    CHECK(trunk.incision > interfluve.incision);
    CHECK(trunk.incision > 0.2);
    // V9 watershed sections must remain broad enough for a continuous
    // mountainside at the 32 m near mesh spacing. This isolates the erosion
    // contribution from the pre-existing mountain slope.
    for (double q : {0.20, 0.35, 0.55, 0.75, 0.95}) {
        const double radius = q * 3200.0;
        double preceding = 0.0;
        for (int i = 0; i <= 448; ++i) {
            const double angle = 0.31 - 0.70 + i * 0.003125;
            const double incision = 92.0 *
                alpine_radial_drainage(q, angle, 0.31, 3200.0).incision;
            CHECK(incision <= 92.01);
            if (i != 0) CHECK(std::abs(incision - preceding) /
                (radius * 0.003125) < 0.50);
            preceding = incision;
        }
    }
    std::array<double,1024> tributary_section{};
    for (int i = 0; i < 1024; ++i) {
        const double angle = 2.0 * std::numbers::pi * i / 1024.0;
        tributary_section[i] = 92.0 *
            alpine_radial_drainage(0.55, angle, 0.31, 3200.0).incision;
    }
    int resolved_valleys = 0;
    for (int i = 0; i < 1024; ++i) {
        const auto at = [&](int offset) {
            return tributary_section[(i + offset + 1024) % 1024];
        };
        if (at(0) > at(-1) && at(0) >= at(1) &&
            at(0) > at(-12) + 8.0 && at(0) > at(12) + 8.0)
            ++resolved_valleys;
    }
    CHECK(resolved_valleys >= 20);
    const auto& mountain = revised.mountains().front();
    CHECK(alpine.sample_preview(mountain.center.x, mountain.center.z).design_height >=
        revised.sample_preview(mountain.center.x, mountain.center.z).design_height - 50.0);
    double largest_difference = 0.0;
    double alpine_difference = 0.0;
    for (const auto& mass : revised.mountains()) {
        for (const double q : {0.42, 0.65, 0.90}) {
            for (int i = 0; i < 32; ++i) {
                const double angle = static_cast<double>(i) * 6.283185307179586 / 32.0;
                const double local_x = q * mass.major_radius * std::cos(angle);
                const double local_z = q * mass.minor_radius * std::sin(angle);
                const double x = mass.center.x + local_x * std::cos(mass.rotation) -
                    local_z * std::sin(mass.rotation);
                const double z = mass.center.z + local_x * std::sin(mass.rotation) +
                    local_z * std::cos(mass.rotation);
                largest_difference = std::max(largest_difference,
                    std::abs(revised.sample_preview(x, z).design_height -
                        legacy.sample_preview(x, z).design_height));
                alpine_difference = std::max(alpine_difference,
                    std::abs(alpine.sample_preview(x, z).design_height -
                        revised.sample_preview(x, z).design_height));
            }
        }
    }
    CHECK(largest_difference > 1.0);
    CHECK(alpine_difference > 10.0);
    auto basin_config = legacy_config;
    basin_config.preset = TerrainBlueprintPreset::MountainBasin;
    const auto alpine_basin = TerrainBlueprint::generate(basin_config);
    basin_config.blueprint_version = 2U;
    const auto prior_basin = TerrainBlueprint::generate(basin_config);
    const auto& diagnostic_mountain = *std::max_element(
        alpine_basin.mountains().begin(), alpine_basin.mountains().end(),
        [](const auto& a, const auto& b) {
            return a.summit_height < b.summit_height;
        });
    const auto prior_mountain = std::find_if(prior_basin.mountains().begin(),
        prior_basin.mountains().end(), [&](const auto& mass) {
            return mass.id == diagnostic_mountain.id;
        });
    CHECK(prior_mountain != prior_basin.mountains().end());
    if (prior_mountain != prior_basin.mountains().end()) {
        CHECK(std::abs(diagnostic_mountain.summit_height /
            prior_mountain->summit_height - 1.30) < 1.0e-12);
        CHECK(diagnostic_mountain.shoulder_height == prior_mountain->shoulder_height);
        const auto sample_on_slope = [&](const TerrainBlueprint& blueprint, double q) {
            const double x = q * diagnostic_mountain.major_radius;
            const double wx = diagnostic_mountain.center.x +
                x * std::cos(diagnostic_mountain.rotation);
            const double wz = diagnostic_mountain.center.z +
                x * std::sin(diagnostic_mountain.rotation);
            return blueprint.sample_preview(wx, wz).design_height;
        };
        const double summit_gain = sample_on_slope(alpine_basin, 0.0) -
            sample_on_slope(prior_basin, 0.0);
        const double upper_gain = sample_on_slope(alpine_basin, 0.30) -
            sample_on_slope(prior_basin, 0.30);
        // At q=1.32 this mass's summit profile and both drainage envelopes
        // have ended. Choose a clear azimuth: the +major-axis toe overlaps a
        // neighboring mountain and measures that peak's intentional increase.
        bool isolated_toe_found = false;
        double toe_gain = 0.0;
        for (int i = 0; i < 128 && !isolated_toe_found; ++i) {
            const double angle = 2.0 * std::numbers::pi * i / 128.0;
            const double x = 1.32 * diagnostic_mountain.major_radius * std::cos(angle);
            const double z = 1.32 * diagnostic_mountain.minor_radius * std::sin(angle);
            const double wx = diagnostic_mountain.center.x +
                x * std::cos(diagnostic_mountain.rotation) -
                z * std::sin(diagnostic_mountain.rotation);
            const double wz = diagnostic_mountain.center.z +
                x * std::sin(diagnostic_mountain.rotation) +
                z * std::cos(diagnostic_mountain.rotation);
            bool clear = true;
            for (const auto& other : alpine_basin.mountains()) {
                if (other.id == diagnostic_mountain.id) continue;
                const double dx = wx - other.center.x;
                const double dz = wz - other.center.z;
                const double local_x = dx * std::cos(other.rotation) +
                    dz * std::sin(other.rotation);
                const double local_z = -dx * std::sin(other.rotation) +
                    dz * std::cos(other.rotation);
                if (std::hypot(local_x / other.major_radius,
                    local_z / other.minor_radius) < 1.35) {
                    clear = false;
                    break;
                }
            }
            if (!clear) continue;
            isolated_toe_found = true;
            toe_gain = alpine_basin.sample_preview(wx, wz).design_height -
                prior_basin.sample_preview(wx, wz).design_height;
        }
        std::cout << "Alpine peak revision summit=" << summit_gain <<
            " upper=" << upper_gain << " toe=" << toe_gain << '\n';
        CHECK(summit_gain > 100.0);
        CHECK(upper_gain > 15.0);
        CHECK(isolated_toe_found);
        CHECK(std::abs(toe_gain) < 1.0e-6);
    }
    // Inspect the complete authored height after mountain/ridge composition,
    // drainage, bank protection and landform blending. The diagnostic is
    // sampled in world coordinates at roughly 30-50 m spacing, matching the
    // near mountain mesh rather than only testing the analytic incision term.
    for (const double q : {0.48, 0.66}) {
        constexpr int sections = 256;
        std::array<double,sections> heights{};
        std::array<bool,sections> exposed{};
        double minimum = std::numeric_limits<double>::infinity();
        double maximum = -std::numeric_limits<double>::infinity();
        double maximum_grade = 0.0;
        int valleys = 0;
        int valid_samples = 0;
        for (int i = 0; i < sections; ++i) {
            const double angle = 2.0 * std::numbers::pi * i / sections;
            const double x = q * diagnostic_mountain.major_radius * std::cos(angle);
            const double z = q * diagnostic_mountain.minor_radius * std::sin(angle);
            const double wx = diagnostic_mountain.center.x +
                x * std::cos(diagnostic_mountain.rotation) -
                z * std::sin(diagnostic_mountain.rotation);
            const double wz = diagnostic_mountain.center.z +
                x * std::sin(diagnostic_mountain.rotation) +
                z * std::cos(diagnostic_mountain.rotation);
            const auto sample = alpine_basin.sample_preview(wx, wz);
            heights[i] = sample.design_height;
            exposed[i] = !sample.water && sample.river_bank_distance > 250.0 &&
                sample.design_height > sample.water_surface + 90.0;
            if (exposed[i]) {
                ++valid_samples;
                minimum = std::min(minimum, heights[i]);
                maximum = std::max(maximum, heights[i]);
            }
            CHECK(std::isfinite(heights[i]));
        }
        for (int i = 0; i < sections; ++i) {
            const int before = (i + sections - 1) % sections;
            const int after = (i + 1) % sections;
            if (!exposed[i] || !exposed[before] || !exposed[after]) continue;
            const double angle = 2.0 * std::numbers::pi * i / sections;
            const double next_angle = 2.0 * std::numbers::pi * after / sections;
            const double dx = q * diagnostic_mountain.major_radius *
                (std::cos(next_angle) - std::cos(angle));
            const double dz = q * diagnostic_mountain.minor_radius *
                (std::sin(next_angle) - std::sin(angle));
            maximum_grade = std::max(maximum_grade,
                std::abs(heights[after] - heights[i]) / std::hypot(dx, dz));
            const int flank_left = (i + sections - 4) % sections;
            const int flank_right = (i + 4) % sections;
            if (exposed[flank_left] && exposed[flank_right] &&
                heights[i] < heights[before] && heights[i] <= heights[after] &&
                heights[i] + 8.0 < heights[flank_left] &&
                heights[i] + 8.0 < heights[flank_right]) ++valleys;
        }
        std::cout << "Alpine final cross section q=" << q <<
            " min=" << minimum << " max=" << maximum <<
            " grade=" << maximum_grade << " gullies=" << valleys <<
            " valid=" << valid_samples << '\n';
        CHECK(std::isfinite(minimum) && std::isfinite(maximum));
        CHECK(valid_samples >= sections / 4);
        CHECK(maximum - minimum > 80.0);
        CHECK(valleys >= 12);
        CHECK(maximum_grade < 1.5);
    }
    TerrainConfig old_map{};
    old_map.fixture = TerrainFixture::RiverValley;
    old_map.seed = 1701U;
    old_map.generator_version = terrain_generator_blueprint_version;
    TerrainConfig new_map = old_map;
    new_map.generator_version = terrain_generator_landform_blueprint_version;
    const auto old_height = procedural_height(old_map, mountain.center.x, mountain.center.z);
    const auto new_height = procedural_height(new_map, mountain.center.x, mountain.center.z);
    CHECK(std::isfinite(old_height) && std::isfinite(new_height));
    CHECK(hachiyo_landform_height(3000.0, 3000.0) == hachiyo_height(3000.0, 3000.0));
    CHECK(std::abs(hachiyo_landform_height(120.0, 1500.0) -
        hachiyo_height(120.0, 1500.0)) > 0.1);
    CHECK(hachiyo_alpine_height(3000.0, 3000.0) == hachiyo_height(3000.0, 3000.0));
    CHECK(std::abs(hachiyo_alpine_height(120.0, 1500.0) -
        hachiyo_landform_height(120.0, 1500.0)) > 0.1);
    // The western and northern drainage systems overlap in the northwest.
    // Probe the west==north line from both sides at sub-metre separation;
    // a hard orientation switch would create a height step here.
    for (const double x : {200.0,300.0,400.0}) {
        const double z=440.0-760.0*(660.0-x)/900.0;
        const double west_side=hachiyo_landform_height(x-0.01,z);
        const double north_side=hachiyo_landform_height(x+0.01,z);
        CHECK(std::isfinite(west_side) && std::isfinite(north_side));
        CHECK(std::abs(west_side-north_side)<0.1);
    }
    for (const auto version : {terrain_generator_hachiyo_version,
             terrain_generator_landform_hachiyo_version,
             terrain_generator_alpine_hachiyo_version}) {
        TerrainConfig hachiyo_config{};
        hachiyo_config.fixture = TerrainFixture::RiverValley;
        hachiyo_config.generator_version = version;
        TerrainHeightfield source(hachiyo_config);
        const float expected = version == terrain_generator_hachiyo_version ?
            static_cast<float>(hachiyo_height(120.0, 1500.0)) :
            version == terrain_generator_landform_hachiyo_version ?
            static_cast<float>(hachiyo_landform_height(120.0, 1500.0)) :
            static_cast<float>(hachiyo_alpine_height(120.0, 1500.0));
        CHECK(source.sample_generated_height(120.0, 1500.0) == expected);
        // Dry western hills must not inherit the zero-distance shoreline
        // default. Both geographic banks cross zero at the actual waterline.
        const auto hill_bank=source.sample_authored_surface(-2000.0,1500.0);
        CHECK(hill_bank.available && !hill_bank.water);
        CHECK(hill_bank.river_bank_distance>1000.0);
        const double river_edge=hachiyo_river_x(1500.0)+hachiyo_river_water_bank_radius;
        const auto river_inner=source.sample_authored_surface(river_edge-1.0,1500.0);
        const auto river_outer=source.sample_authored_surface(river_edge+1.0,1500.0);
        CHECK(river_inner.water && !river_outer.water);
        CHECK(river_inner.river_bank_distance<0.0 && river_outer.river_bank_distance>0.0);
        CHECK(std::abs(source.sample_authored_surface(river_edge,1500.0).river_bank_distance)<1.0e-8);
        const double coast_edge=hachiyo_coast_x(1500.0)-hachiyo_coast_water_bank_offset;
        const auto coast_inner=source.sample_authored_surface(coast_edge+1.0,1500.0);
        const auto coast_outer=source.sample_authored_surface(coast_edge-1.0,1500.0);
        CHECK(coast_inner.water && !coast_outer.water);
        CHECK(coast_inner.river_bank_distance<0.0 && coast_outer.river_bank_distance>0.0);
        CHECK(std::abs(source.sample_authored_surface(coast_edge,1500.0).river_bank_distance)<1.0e-8);
        TerrainHeightfield restored;
        const auto saved = source.capture_persistent_state();
        std::string error;
        CHECK(restored.restore_persistent_state(saved, &error));
        CHECK(restored.config().generator_version == version);
        CHECK(restored.sample_generated_height(120.0, 1500.0) == expected);
    }
    for (const auto version : {terrain_generator_blueprint_version,
             terrain_generator_landform_blueprint_version,
             terrain_generator_alpine_blueprint_version,
             terrain_generator_confluence_blueprint_version,
             terrain_generator_erosion_blueprint_version}) {
        TerrainConfig blueprint_config{};
        blueprint_config.fixture = TerrainFixture::RiverValley;
        blueprint_config.seed = 1701U;
        blueprint_config.generator_version = version;
        TerrainHeightfield source(blueprint_config), restored;
        const auto before = source.sample_generated_height(900.0, 1200.0);
        std::string error;
        CHECK(restored.restore_persistent_state(source.capture_persistent_state(), &error));
        CHECK(restored.config().generator_version == version);
        CHECK(restored.sample_generated_height(900.0, 1200.0) == before);
        CHECK(overview_height(restored.config(), 900.0, 1200.0) ==
            overview_height(blueprint_config, 900.0, 1200.0));
    }
}

} // namespace

int main() {
    deterministic_feature_tests();
    authoritative_channel_shape_tests();
    terrace_shadow_continuity_tests();
    physical_relief_tests();
    diagnostic_tests();
    macro_addressing_tests();
    compatibility_boundary_tests();
    expansive_world_tests();
    dramatic_world_tests();
    world_preview_tests();
    heightfield_v6_tests();
    connected_drainage_tests();
    hierarchical_mountain_tests();
    landform_version_tests();
    if (failures == 0) std::cout << "metroplex_terrain_blueprint_tests: all checks passed\n";
    else std::cout << "metroplex_terrain_blueprint_tests: " << failures << " failure(s)\n";
    return failures == 0 ? 0 : 1;
}
