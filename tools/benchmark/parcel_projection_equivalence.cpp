#include "engine/building/parcel_building.h"
#include "engine/graphics/parcel_buildings.h"
#include "engine/graphics/growable_building_mesh.h"
#include "engine/terrain/terrain_heightfield.h"

#include <bit>
#include <iomanip>
#include <iostream>
#include <limits>
#include <vector>

using namespace metroplex;

template<class T> void bits(T value) {
    if constexpr (sizeof(T) == 4) std::cout << std::hex << std::bit_cast<std::uint32_t>(value);
    else std::cout << std::hex << std::bit_cast<std::uint64_t>(value);
    std::cout << std::dec << ',';
}

void dump(const char* label, const building::ParcelBuildingSystem& system,
    const graphics::BuildingAssetCatalog& assets, std::uint64_t tick,
    const terrain::TerrainHeightfield* terrain,
    const std::vector<building::BuildingId>* rendered = nullptr,
    graphics::GrowableRevisionCache* cache = nullptr) {
    graphics::ParcelBuildingProjectionMetrics m;
    const auto pages = graphics::project_parcel_buildings(system, assets, tick, &m,
        terrain, rendered, cache);
    std::cout << "S," << label << ',' << m.simulation_buildings << ',' << m.visual_buildings
        << ',' << m.skipped_missing_asset << ',' << m.authored_buildings << ','
        << m.skipped_demolished << ',' << m.skipped_steep_terrain << ','
        << m.lod_counts[0] << ',' << m.lod_counts[1] << ',' << m.lod_counts[2] << '\n';
    for (const auto& p : pages) {
        std::cout << "P," << p.chunk_index << ',' << p.coord.x << ',' << p.coord.y << ','
            << p.resident << ',' << p.input_hash << ',' << p.placement_hash << ','
            << p.projection_hash << ',' << p.target_capacity << ',' << p.visual_capacity << ',';
        for (double v : p.target_use_capacity) bits(v);
        for (double v : p.visual_use_capacity) bits(v);
        std::cout << p.rejected_slope << ',' << p.rejected_overlap << ','
            << p.rejected_intersection << ',' << p.rejected_grade_separated << ',';
        bits(p.minimum_x); bits(p.minimum_z); bits(p.maximum_x); bits(p.maximum_z);
        std::cout << p.instances.size() << '\n';
        for (const auto& i : p.instances) {
            std::cout << "I," << i.stable_id << ',' << i.visual_seed << ',' << i.chunk_index
                << ',' << i.candidate_index << ',' << i.asset_id << ',' << i.flags << ','
                << static_cast<unsigned>(i.lod) << ',' << static_cast<unsigned>(i.value_class)
                << ',' << static_cast<unsigned>(i.age_class) << ','
                << static_cast<unsigned>(i.condition_class) << ','
                << static_cast<unsigned>(i.material_variant) << ','
                << static_cast<unsigned>(i.roof_variant) << ','
                << static_cast<unsigned>(i.window_variant) << ','
                << static_cast<unsigned>(i.prop_variant) << ',';
            for (float v : {i.position_x, i.position_y, i.position_z, i.rotation, i.scale,
                    i.residential_capacity, i.commercial_capacity, i.industrial_capacity,
                    i.civic_capacity, i.foundation_depth}) bits(v);
            std::cout << '\n';
        }
    }
}

int main() {
    building::ParcelBuildingConfig config; config.chunk_world_size = 16.0;
    building::ParcelBuildingSystem system(4, config);
    std::vector<building::ParcelFormationInput> formation(4);
    for (std::size_t c = 0; c < formation.size(); ++c)
        formation[c] = {1U + c % 2U, 1.0, c + 1U, 0.9, 0.0,
            static_cast<building::BuildingUse>(c % building::BuildingUseCount), 1.0};
    if (system.rebuild_dirty(formation, std::numeric_limits<std::uint32_t>::max()) != 4) return 2;
    std::vector<building::BuildingCreationRequest> requests;
    for (const auto& parcel : system.parcels()) {
        building::BuildingEntity b; b.asset_id = 1U + static_cast<std::uint64_t>(parcel.land_use) * 10U;
        b.floor_count = 2U + static_cast<std::uint16_t>(parcel.id % 9U);
        b.floor_area = 100.25 + static_cast<double>(parcel.id) * 3.125;
        b.land_use = parcel.land_use; b.use_shares[static_cast<std::size_t>(parcel.land_use)] = 1.0;
        b.residential_capacity = static_cast<double>(parcel.id) + 0.25;
        b.commercial_capacity = static_cast<double>(parcel.id) * 0.5 + 0.125;
        b.industrial_capacity = static_cast<double>(parcel.id) * 0.25 + 0.0625;
        b.employment_capacity = b.commercial_capacity + b.industrial_capacity;
        b.tax_base_contribution = b.floor_area * 0.73; b.lifecycle = building::BuildingLifecycleState::Active;
        b.condition = 0.93; b.age_ticks = static_cast<std::uint64_t>(parcel.id) * 257U;
        b.variation_seed = parcel.id * 0x9E3779B97F4A7C15ULL;
        requests.push_back({{parcel.id, parcel.generation}, b});
    }
    (void)system.create_buildings(requests);
    const auto assets = graphics::BuildingAssetCatalog::make_procedural_generalized();
    graphics::GrowableRevisionCache cache;
    dump("base", system, assets, 2048, nullptr);
    dump("base_cache", system, assets, 2048, nullptr, nullptr, &cache);
    auto* b = system.find(building::BuildingReference{system.buildings()[0].id,
        system.buildings()[0].generation});
    auto* p = system.find(b->parcel);
    b->condition = 0.1; b->age_ticks = 4095; b->residential_capacity += 17.75;
    p->footprint.center_x += 7.0; p->footprint.width *= 0.5; p->footprint.depth *= 1.5;
    p->footprint.rotation += 0.3;
    dump("mutated", system, assets, 8192, nullptr, nullptr, &cache);
    b->lifecycle = building::BuildingLifecycleState::UnderConstruction;
    dump("construction", system, assets, 8192, nullptr);
    b->lifecycle = building::BuildingLifecycleState::Demolished;
    dump("demolished", system, assets, 8192, nullptr);
    terrain::TerrainConfig terrain_config; terrain_config.fixture = terrain::TerrainFixture::Flat;
    terrain::TerrainHeightfield ground(terrain_config);
    b->lifecycle = building::BuildingLifecycleState::Active;
    dump("terrain_flat", system, assets, 8192, &ground, nullptr, &cache);
    auto& changed = ground.ensure_resident({0, 0});
    std::fill(changed.heights.begin(), changed.heights.end(), 8.0F);
    dump("terrain_changed", system, assets, 8192, &ground, nullptr, &cache);
    return 0;
}
