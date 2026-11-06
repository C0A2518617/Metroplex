#include "engine/app/matsuzaki_region.h"
#include "engine/app/new_world_setup.h"
#include "engine/assets/growable_buildings.h"
#include "engine/building/zoned_parcel_bridge.h"
#include "engine/land_use/zoning.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace metroplex;
namespace {
void require(bool value, const char* why) { if (!value) throw std::runtime_error(why); }
}

int main() { try {
    for (const std::uint64_t seed : {1ULL, 1000ULL, 96321ULL}) {
        terrain::TerrainConfig config;
        require(app::new_world::select_terrain_preset(config, "JapaneseCoast", seed), "coast preset");
        config.map_content = terrain::TerrainMapContent::Connections;
        const auto connected = app::make_matsuzaki_region(config);
        require(connected.connections.size() == 6 && !connected.roads.segments().empty(), "regional links");
        rail::RailNetwork rail;
        std::string error;
        require(rail.restore_persistent_state(connected.railway, &error), "rail links restore");
        require(rail.nodes().size() == 25 && rail.edges().size() == 24, "continuous railway");
        for (const auto& connection : connected.connections) {
            if (connection.kind != transport::OutsideConnectionKind::Road) continue;
            require(transport::RegionalTransport::road_access(connected.roads,
                connection.position.x, connection.position.z, 1.0), "road endpoint reaches its actual road");
        }
        const auto shore = terrain::japanese_coast_x_for_config(config, 0);
        require(terrain::japanese_coast_sample(config, shore - 100, 0).water, "sea endpoint is over water");
        config.map_content = terrain::TerrainMapContent::Wild;
        const auto wild = app::make_matsuzaki_region(config);
        require(wild.connections.size() == connected.connections.size() && wild.roads.segments().empty() &&
            wild.railway.edges.empty(), "wild keeps potential endpoints but removes infrastructure");
        config.map_content = terrain::TerrainMapContent::Settlements;
        const auto village = app::make_matsuzaki_region(config);
        require(village.roads.segments().size() > connected.roads.segments().size(), "village adds streets");
        require(village.railway.edges.size() == connected.railway.edges.size(), "shared backbone");
    }

    terrain::TerrainConfig config;
    require(app::new_world::select_terrain_preset(config, "JapaneseCoast", 1000), "village preset");
    config.map_content = terrain::TerrainMapContent::Settlements;
    const auto region = app::make_matsuzaki_region(config);
    constexpr std::array<world::ChunkCoord, 4> coords{{{-1,-1}, {0,-1}, {-1,0}, {0,0}}};
    world::ChunkWorld world({0, 4, 1000}, coords);
    land_use::ZoningSystem::Config zoning_config;
    zoning_config.chunk_world_size = 4096;
    land_use::ZoningSystem zoning(world, zoning_config);
    const auto zones = app::matsuzaki_zoning(region.roads, config);
    (void)zoning.paint_rectangles(zones.residential, land_use::ZoningDesignationType::Residential, 1);
    (void)zoning.paint_rectangles(zones.commercial, land_use::ZoningDesignationType::Commercial, 1);
    (void)zoning.paint_rectangles(zones.industrial, land_use::ZoningDesignationType::Industrial, 1);
    terrain::TerrainHeightfield terrain(config);
    building::ParcelBuildingConfig parcel_config;
    parcel_config.minimum_area = 40;
    parcel_config.minimum_frontage = 4;
    parcel_config.maximum_frontage = 36;
    parcel_config.usable_depth = 11;
    building::ParcelBuildingSystem buildings(4, parcel_config);
    const auto formation = building::build_zoned_parcel_formation(world, zoning, region.roads,
        {.chunk_world_size=4096, .minimum_frontage=4, .maximum_frontage=36,
         .low_density_maximum_frontage=10, .medium_density_maximum_frontage=12,
         .parcel_depth=11, .terrain=&terrain});
    (void)buildings.rebuild_dirty(formation, 4);
    const auto count = app::populate_matsuzaki_settlement(world, buildings, config.seed);
    require(count.people == 1000 && count.houses >= 200 && count.workplaces >= 4 && count.jobs >= 440,
        "inhabited village and jobs");
    require(world.validate_invariants() && buildings.validate_invariants(), "valid village state");
    double households = 0;
    for (const auto& chunk : world.chunks()) households += chunk.aggregate().households;
    require(count.homes >= households, "homes cover resident households");
    for (const auto& parcel : buildings.parcels())
        require(parcel.road_id && parcel.chunk_index ==
            (app::matsuzaki_village_side(config) < 0 ? 1U : 3U),
            "lots retain frontage and share their service district");
    require(buildings.buildings().size() < buildings.parcels().size(),
        "room for natural infill remains without excessive initial vacancy");
    assets::GrowableBuildingCatalog catalog;
    catalog.reset_to_builtins();
    buildings.set_growable_asset_catalog(&catalog);
    std::vector<assets::AssetUuid> selected_assets;
    for (const auto& binding : buildings.asset_bindings())
        if (std::find(selected_assets.begin(), selected_assets.end(), binding.revision.id) == selected_assets.end())
            selected_assets.push_back(binding.revision.id);
    require(selected_assets.size() >= 2, "starting buildings use varied authored assets");

    economy::AggregateEconomy economy(world);
    land_use::ResidentialHousingSystem housing(world);
    app::initialize_matsuzaki_markets(world, buildings, economy, housing);
    const auto district = app::matsuzaki_village_side(config) < 0 ? 1U : 3U;
    require(housing.chunks()[district].occupied_units == world.chunks()[district].aggregate().households,
        "completed homes house the starting households before unpausing");
    require(economy.totals().population == 1000 && economy.totals().employment > 0 &&
        economy.totals().employment <= count.jobs, "the economy allocates real jobs before unpausing");
    for (std::uint64_t tick = 1; tick <= 20; ++tick) {
        (void)economy.tick(tick, economy::EconomyMode::Lod);
        (void)housing.update(tick, economy);
    }
    require(economy.totals().employment > 0 && housing.chunks()[district].occupied_units > 0,
        "employment and housing persist after simulation starts");

    world::ChunkWorld restored_world({0, 4, 1000}, coords);
    building::ParcelBuildingSystem restored_buildings(4, parcel_config);
    land_use::ZoningSystem restored_zoning(restored_world, zoning_config);
    require(restored_world.restore_persistent_state(world.capture_persistent_state()) &&
        restored_buildings.restore_persistent_state(buildings.capture_persistent_state()) &&
        restored_zoning.restore_persistent_state(zoning.capture_persistent_state()), "settlement restore");
    require(restored_world.total_population() == 1000 &&
        restored_buildings.buildings().size() == buildings.buildings().size() &&
        restored_zoning.designations().size() == zoning.designations().size(), "settlement survives restore");
    std::cout << "Matsuzaki: " << count.houses << " homes, " << count.workplaces << " workplaces\n";
    return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; } }
