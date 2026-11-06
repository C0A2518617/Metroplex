#pragma once

#include "engine/building/parcel_building.h"
#include "engine/civic/civic_services.h"
#include "engine/economy/aggregate_economy.h"
#include "engine/land_use/residential_housing.h"
#include "engine/land_use/zoning_placement.h"
#include "engine/terrain/japanese_coast.h"
#include "engine/world/chunk_world.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <unordered_set>
#include <vector>

namespace metroplex::app {

struct MatsuzakiSite { double x, z; };
inline double matsuzaki_village_side(const terrain::TerrainConfig& config) {
    auto full = config;
    full.map_content = terrain::TerrainMapContent::Settlements;
    const auto fields = terrain::japanese_coast_generate_farmland(full);
    if (fields.size() < 8) return 1.0;
    // The paired central paddies lie on opposite sides of their field street.
    // Put the built-up area on the other side of the coastal access road.
    const auto midpoint = [](const auto& field) { return (field.minimum_z + field.maximum_z) * .5; };
    return midpoint(fields[6]) + midpoint(fields[7]) >= 0 ? -1.0 : 1.0;
}
inline std::array<MatsuzakiSite, 4> matsuzaki_civic_sites(const terrain::TerrainConfig& config) {
    const double side = matsuzaki_village_side(config);
    return {{{0, side * 120}, {0, side * 240}, {0, side * 360}, {0, side * 480}}};
}
inline std::array<MatsuzakiSite, 3> matsuzaki_utility_sites(const terrain::TerrainConfig& config) {
    const double side = matsuzaki_village_side(config);
    return {{{413, side * 120}, {420, side * 240}, {420, side * 360}}};
}

struct MatsuzakiZoning {
    std::vector<land_use::ZoningRect> residential, commercial, industrial;
};

// Reuse the player-facing curb lattice, so lots have real frontage and later
// edits rebuild the same parcels instead of replacing a decorative fixture.
inline MatsuzakiZoning matsuzaki_zoning(const transport::RoadNetworkSource& roads,
    const terrain::TerrainConfig& terrain_config) {
    land_use::RoadsideZoningGridConfig config;
    config.cell_size = 1.0;
    config.frontage_depth = 1.0;
    config.query_half_width = 205.0;
    config.query_half_depth = 260.0;
    config.maximum_cells = 16'000;
    const double side = matsuzaki_village_side(terrain_config);
    auto cells = land_use::build_roadside_zoning_grid(roads, 210.0, side * 300.0, config);
    const auto civic_sites = matsuzaki_civic_sites(terrain_config);
    const auto utility_sites = matsuzaki_utility_sites(terrain_config);
    MatsuzakiZoning result;
    for (const auto& cell : cells) {
        const auto p = land_use::zoning_rect_center(cell);
        const auto reserved = [&](const auto& sites) {
            return std::any_of(sites.begin(), sites.end(), [&](const auto& site) {
                return std::hypot(site.x - p.x, site.z - p.z) < 46.0;
            });
        };
        if (reserved(civic_sites) || reserved(utility_sites)) continue;
        if (terrain::japanese_coast_farmland_contains(terrain_config, p.x, p.z)) continue;
        if (std::abs(p.z - side * 300.0) < 20.0 && p.x > 50.0 && p.x < 370.0)
            result.commercial.push_back(cell);
        else if (p.x > 355.0 && p.z * side > 420.0)
            result.industrial.push_back(cell);
        else result.residential.push_back(cell);
    }
    return result;
}

struct MatsuzakiSettlementCounts {
    std::size_t houses = 0, workplaces = 0;
    std::uint64_t people = 0;
    double homes = 0, jobs = 0;
};

// Seed ordinary saved aggregates and completed parcel buildings. Homes are
// dwelling units, not people; population is assigned only to chunks with homes.
inline MatsuzakiSettlementCounts populate_matsuzaki_settlement(
    world::ChunkWorld& world, building::ParcelBuildingSystem& buildings,
    std::uint64_t seed) {
    std::vector<std::vector<const building::ParcelRecord*>> candidates(world.chunks().size());
    std::vector<std::size_t> houses_by_chunk(world.chunks().size());
    MatsuzakiSettlementCounts result;
    for (const auto& parcel : buildings.parcels()) {
        if (parcel.chunk_index >= houses_by_chunk.size()) continue;
        if (parcel.land_use == building::BuildingUse::Residential) {
            ++houses_by_chunk[parcel.chunk_index];
            ++result.houses;
            candidates[parcel.chunk_index].push_back(&parcel);
        } else if (parcel.land_use == building::BuildingUse::Commercial ||
                   parcel.land_use == building::BuildingUse::Industrial) ++result.workplaces;
    }
    if (result.houses < 200 || result.workplaces < 4)
        throw std::runtime_error("Matsuzaki settlement lacks buildable homes or workplaces");
    constexpr std::uint64_t population = 1000;
    std::uint64_t assigned = 0;
    std::size_t last = 0;
    for (std::size_t i = 0; i < houses_by_chunk.size(); ++i) {
        if (!houses_by_chunk[i]) continue;
        last = i;
        const auto share = population * houses_by_chunk[i] / result.houses;
        if (!world.set_chunk_population(world.chunks()[i].coord(), share))
            throw std::runtime_error("Matsuzaki population chunk is missing");
        assigned += share;
    }
    if (assigned < population) {
        const auto& chunk = world.chunks()[last];
        if (!world.set_chunk_population(chunk.coord(), chunk.aggregate().population + population - assigned))
            throw std::runtime_error("Matsuzaki population remainder failed");
    }
    result.people = world.total_population();
    // Leave a small, useful housing vacancy without instantly drawing another
    // town's worth of residents before the initial workplaces can serve them.
    // Rank sites by a stable seed to avoid a uniform half-empty street wall.
    const auto site_rank = [seed](std::uint64_t value) {
        value ^= seed + 0x9E3779B97F4A7C15ULL;
        value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
        value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
        return value ^ (value >> 31U);
    };
    std::unordered_set<building::ParcelId> occupied_sites;
    result.houses = 0;
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        auto& sites = candidates[i];
        if (sites.empty()) continue;
        std::sort(sites.begin(), sites.end(), [&](const auto* a, const auto* b) {
            const auto ar = site_rank(a->id), br = site_rank(b->id);
            return ar == br ? a->id < b->id : ar < br;
        });
        const auto wanted = static_cast<std::size_t>(std::ceil(
            static_cast<double>(world.chunks()[i].aggregate().households) * 1.08));
        houses_by_chunk[i] = std::min(sites.size(), std::max<std::size_t>(1, wanted));
        for (std::size_t n = 0; n < houses_by_chunk[i]; ++n) occupied_sites.insert(sites[n]->id);
        result.houses += houses_by_chunk[i];
    }
    std::vector<building::BuildingCreationRequest> requests;
    requests.reserve(buildings.parcels().size());
    for (const auto& parcel : buildings.parcels()) {
        if (parcel.chunk_index >= houses_by_chunk.size()) continue;
        building::BuildingEntity body;
        body.land_use = parcel.land_use;
        // Leave fallback archetype choice to its stable site seed when no
        // authored building fits, instead of forcing every home to asset 1.
        body.asset_id = 0x10000U;
        body.use_shares.fill(0.0);
        body.use_shares[static_cast<std::size_t>(body.land_use)] = 1.0;
        body.lifecycle = building::BuildingLifecycleState::Active;
        body.variation_seed = seed ^ ((requests.size() + 1U) * 0x9E3779B97F4A7C15ULL);
        if (parcel.land_use == building::BuildingUse::Residential) {
            if (!occupied_sites.contains(parcel.id)) continue;
            const auto residents = houses_by_chunk[parcel.chunk_index];
            body.residential_occupancy = static_cast<double>(world.chunks()[parcel.chunk_index].aggregate().households) /
                static_cast<double>(residents);
            body.residential_capacity = std::max(1.0, std::ceil(body.residential_occupancy));
            body.floor_count = body.residential_capacity > 1.0 ? 3 : 2;
            result.homes += body.residential_capacity;
        } else if (parcel.land_use == building::BuildingUse::Commercial ||
                   parcel.land_use == building::BuildingUse::Industrial) {
            body.floor_count = 2;
            body.employment_capacity = std::max(4.0, std::ceil(440.0 / result.workplaces));
            body.employment_occupancy = body.employment_capacity * 0.85;
            if (parcel.land_use == building::BuildingUse::Commercial) {
                body.commercial_capacity = body.employment_capacity;
                body.commercial_occupancy = body.employment_occupancy;
            } else {
                body.industrial_capacity = body.employment_capacity;
                body.industrial_occupancy = body.employment_occupancy;
            }
            result.jobs += body.employment_capacity;
        } else continue;
        body.floor_area = parcel.area * 0.72 * static_cast<double>(body.floor_count);
        body.tax_base_contribution = body.floor_area * 0.5;
        requests.push_back({{parcel.id, parcel.generation}, body});
    }
    const auto created = buildings.create_buildings(requests);
    if (created.size() != requests.size() || std::any_of(created.begin(), created.end(),
            [](const auto& ref) { return ref.id == 0; }))
        throw std::runtime_error("Matsuzaki buildings could not be created");
    return result;
}

// Match the regular simulation's completed-building inputs before the first
// frame as well, so a paused new town already has a real housing/labor market.
inline void initialize_matsuzaki_markets(const world::ChunkWorld& world,
    const building::ParcelBuildingSystem& buildings, economy::AggregateEconomy& economy,
    land_use::ResidentialHousingSystem& housing) {
    const auto capacity = buildings.completed_capacities_by_chunk();
    if (!housing.set_residential_capacities(capacity.residential))
        throw std::runtime_error("Matsuzaki housing capacity does not match districts");
    std::vector<economy::JobCapacityInput> jobs(capacity.jobs.size());
    for (std::size_t i = 0; i < jobs.size(); ++i) {
        jobs[i].chunk = world.chunks()[i].coord();
        jobs[i].commercial = capacity.jobs[i].commercial;
        jobs[i].industrial = capacity.jobs[i].industrial;
        jobs[i].office = capacity.jobs[i].office;
    }
    economy.set_job_capacity_inputs(jobs);
    (void)economy.tick(0, economy::EconomyMode::Lod);
    (void)housing.update(0, economy);
}

} // namespace metroplex::app
