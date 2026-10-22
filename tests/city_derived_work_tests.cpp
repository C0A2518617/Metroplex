#include "engine/building/parcel_building.h"
#include "engine/building/completed_job_totals_cache.h"
#include "engine/rail/rail_network.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace {
using namespace metroplex;
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

rail::RailNetwork make_rail() {
    terrain::TerrainConfig config{};
    config.fixture = terrain::TerrainFixture::Flat; config.water_level = -100;
    config.sample_spacing = 1;
    config.generator_version = terrain::terrain_generator_current_version;
    terrain::TerrainHeightfield terrain(config); terrain.update_residency(8, 4, 2);
    rail::RailNetwork result;
    const auto a = result.build_track({1, 1, 8, 1}, terrain).edge;
    const auto b = result.build_track({8, 1, 15, 1}, terrain).edge;
    const std::vector<rail::RailStationId> stops{
        result.add_station(1, 1, "A", terrain), result.add_station(8, 1, "B", terrain),
        result.add_station(15, 1, "C", terrain)};
    const auto depot = result.add_depot(1, 1, terrain, 16);
    const std::vector<rail::RailEdgeId> edges{a, b};
    for (const auto name : {"first", "equal-cost second"}) {
        const auto service = result.create_service(name, rail::RailServiceType::Local, stops, edges);
        require(result.assign_depot(service, depot), "depot assignment");
        require(result.assign_trainsets(service, 4), "trainset assignment");
        require(result.set_service_state(service, rail::RailOperatingState::Active), "service activation");
    }
    // Remote stations exercise indexed exclusion, including negative cells.
    for (int i = 0; i < 12; ++i) {
        const double x = -4000.0 - i * 1000;
        // Placement requires resident terrain, even for a flat fixture.
        terrain.update_residency(x, 2000.0, 0U);
        require(result.add_station(x, 2000.0, "remote", terrain) != 0, "remote station");
    }
    result.tick(0);
    return result;
}

void same_demand(const rail::RailNetwork& actual, const rail::RailNetwork& expected) {
    const auto& a = actual.demand(); const auto& b = expected.demand();
    require(std::tie(a.trips, a.served, a.denied, a.fare_per_hour, a.operating_per_hour) ==
        std::tie(b.trips, b.served, b.denied, b.fare_per_hour, b.operating_per_hour), "demand scalar parity");
    require(a.chunk_share == b.chunk_share && a.stations.size() == b.stations.size(), "demand chunk parity");
    for (std::size_t i = 0; i < a.stations.size(); ++i) {
        const auto& x = a.stations[i]; const auto& y = b.stations[i];
        require(std::tie(x.id, x.boardings, x.alightings, x.waiting, x.denied_per_hour) ==
            std::tie(y.id, y.boardings, y.alightings, y.waiting, y.denied_per_hour), "station demand parity");
    }
    require(actual.state_hash() == expected.state_hash(), "rail save hash parity");
    require(actual.services().size() == expected.services().size(), "service count parity");
    for (std::size_t i = 0; i < actual.services().size(); ++i) {
        const auto& x = actual.services()[i]; const auto& y = expected.services()[i];
        require(std::tie(x.ridership_per_hour, x.load_factor) == std::tie(y.ridership_per_hour, y.load_factor),
            "equal-cost service ordering parity");
    }
}

void rail_tests() {
    auto cached = make_rail(); auto reference = cached;
    std::vector<rail::RailDemandLocation> points{
        {1, 1, 1000, 600, 0, 0, 0}, {15, 1, 50, 25, 800, 200, 1},
        {4.5, 1, 400, 200, 50, 20, 0}, // equal distance: lower station index
        {1, 501, 200, 100, 300, 50, 1}, // exactly 500m must stay excluded
        {-500, -500, 10, 5, 0, 0, 0}};
    const auto check = [&] {
        cached.update_passenger_demand(points, 2);
        reference.update_passenger_demand(points, 2, false);
        same_demand(cached, reference);
    };
    check();
    require(cached.demand_work_metrics().station_distance_tests < reference.demand_work_metrics().station_distance_tests,
        "spatial index must eliminate remote station work");
    check();
    require(cached.demand_work_metrics().station_distance_tests == 0 &&
        cached.demand_work_metrics().location_cache_hits == points.size(), "warm point access reuse");
    require(cached.demand_work_metrics().route_searches == 0 && cached.demand_work_metrics().route_cache_hits > 0,
        "warm path reuse");
    points[0].residents *= 2; points[1].jobs *= 3;
    check();
    require(cached.demand_work_metrics().route_searches == 0, "demand weights do not invalidate routes");
    points[0].x = -499.0; points[0].z = 1.0; // 500m boundary across a grid cell
    check();
    points[0].x = -498.999;
    check();
    const auto first = cached.services().front().id;
    require(cached.set_service_fare(first, 5) && reference.set_service_fare(first, 5), "fare change");
    cached.tick(1); reference.tick(1); check();
    require(cached.demand_work_metrics().route_searches > 0, "fare invalidates routes");
    const std::uint8_t express[]{1, 0, 1};
    require(cached.set_service_pattern(first, express) && reference.set_service_pattern(first, express), "pattern change");
    cached.tick(2); reference.tick(2); check();
    require(cached.assign_trainsets(first, 2) && reference.assign_trainsets(first, 2), "frequency change");
    cached.tick(3); reference.tick(3); check();
    require(cached.set_service_state(first, rail::RailOperatingState::Suspended) &&
        reference.set_service_state(first, rail::RailOperatingState::Suspended), "suspend service");
    cached.tick(4); reference.tick(4); check();
    const auto remote = cached.stations().back().id;
    require(cached.remove_station(remote) && reference.remove_station(remote), "remove station");
    check();
    const auto saved = reference.capture_persistent_state();
    std::string error;
    require(cached.restore_persistent_state(saved, &error), "restore warmed rail");
    check();
    // A value copy must not share mutable caches with a separately edited city.
    auto other = cached;
    auto other_points = points; other_points[0].x = 10000;
    other.update_passenger_demand(other_points, 2);
    check();
    points.clear(); check();
}

void aggregate_reference(const building::ParcelBuildingSystem& system) {
    using namespace building;
    std::vector<ChunkBuildingAggregate> chunks(system.chunk_count());
    std::vector<MunicipalityBuildingAggregate> municipalities;
    // Independent original-order aggregation, without the new metrics loop.
    for (const auto& b : system.buildings()) {
        if (b.lifecycle == BuildingLifecycleState::Demolished) continue;
        const auto* p = system.find(b.parcel); if (!p) continue;
        auto& chunk = chunks[p->chunk_index]; ++chunk.buildings; chunk.tax_base += b.tax_base_contribution;
        const std::array<double, BuildingUseCount> capacity{b.residential_capacity,b.commercial_capacity,b.industrial_capacity,0,b.office_capacity};
        const std::array<double, BuildingUseCount> occupancy{b.residential_occupancy,b.commercial_occupancy,b.industrial_occupancy,0,b.office_occupancy};
        for (std::size_t use = 0; use < BuildingUseCount; ++use) {
            chunk.floor_area[use] += b.floor_area * b.use_shares[use];
            chunk.capacity[use] += capacity[use]; chunk.occupancy[use] += occupancy[use];
            chunk.vacancy[use] = chunk.capacity[use] > 0 ? 1.0 - chunk.occupancy[use] / chunk.capacity[use] : 0;
        }
        auto it = std::find_if(municipalities.begin(), municipalities.end(), [&](const auto& m) { return m.municipality == b.municipality; });
        if (it == municipalities.end()) { municipalities.push_back({b.municipality}); it = std::prev(municipalities.end()); }
        ++it->building_count;
        for (std::size_t use = 0; use < BuildingUseCount; ++use) it->floor_area[use] += b.floor_area * b.use_shares[use];
        const double capacity_sum = b.residential_capacity + b.employment_capacity;
        const double occupancy_sum = b.residential_occupancy + b.employment_occupancy;
        it->vacancy += capacity_sum > 0 ? 1.0 - occupancy_sum / capacity_sum : 0;
        if (b.lifecycle == BuildingLifecycleState::UnderConstruction) it->development_activity += b.floor_area;
    }
    for (auto& m : municipalities) if (m.building_count) m.vacancy /= static_cast<double>(m.building_count);
    std::sort(municipalities.begin(), municipalities.end(), [](const auto& a, const auto& b) { return a.municipality < b.municipality; });
    for (std::size_t i = 0; i < chunks.size(); ++i) {
        const auto& a = chunks[i]; const auto& b = system.chunk_aggregates()[i];
        require(std::tie(a.buildings,a.tax_base,a.floor_area,a.capacity,a.occupancy,a.vacancy) ==
            std::tie(b.buildings,b.tax_base,b.floor_area,b.capacity,b.occupancy,b.vacancy), "exact chunk aggregate parity");
    }
    require(municipalities.size() == system.municipality_aggregates().size(), "municipality count parity");
    for (std::size_t i = 0; i < municipalities.size(); ++i) {
        const auto& a = municipalities[i]; const auto& b = system.municipality_aggregates()[i];
        require(std::tie(a.municipality,a.floor_area,a.vacancy,a.development_activity,a.building_count) ==
            std::tie(b.municipality,b.floor_area,b.vacancy,b.development_activity,b.building_count), "exact municipality aggregate parity");
    }
}

void job_totals_tests() {
    using namespace building;
    ParcelBuildingSystem system(4);
    std::vector<ParcelFormationInput> formation(4);
    for (std::size_t i=0;i<formation.size();++i)
        formation[i]={1,1.0,1U+i,.95,0.0,BuildingUse::Commercial,.30};
    require(system.rebuild_dirty(formation)==4,"job totals parcel formation");
    std::vector<BuildingCreationRequest> requests;
    for (const auto& p:system.parcels()) {
        BuildingEntity b{};b.asset_id=1;b.floor_area=120;b.floor_count=2;b.lifecycle=BuildingLifecycleState::Active;
        b.commercial_capacity=p.id*.12345;b.industrial_capacity=p.id*.56789;b.office_capacity=p.id*.32109;
        requests.push_back({{p.id,p.generation},b});
    }
    const auto ids=system.create_buildings(requests);
    require(ids.size()==requests.size() && ids.size()>1,"job totals fixture buildings");
    CompletedJobTotalsCache cache;
    const auto verify=[&](const auto& model,std::uint64_t edit=0) {
        std::array<double,4> expected{};
        for (const auto& c:model.completed_job_capacity_by_chunk()) {
            expected[1]+=c.commercial;expected[2]+=c.industrial;expected[3]+=c.office;
        }
        const auto& actual=cache.get(model,edit);
        for (std::size_t i=0;i<4;++i)
            require(std::bit_cast<std::uint64_t>(actual[i])==std::bit_cast<std::uint64_t>(expected[i]),
                "cached job totals changed legacy accumulation bits");
    };
    verify(system);verify(system);require(cache.rebuilds()==1,"unchanged jobs were rescanned");
    verify(system,1);require(cache.rebuilds()==2,"edit generation failed to invalidate job totals");
    require(system.demolish(ids.front()),"job totals demolition");verify(system,1);
    require(cache.rebuilds()==3,"demolition retained stale job totals");
    const auto saved=system.capture_persistent_state();std::string error;
    require(system.restore_persistent_state(saved,&error),"job totals restore");verify(system,1);
    require(cache.rebuilds()==4,"restored city retained job totals");
    auto forked=system;require(forked.demolish(ids.back()),"job totals copied-city mutation");verify(forked,1);verify(system,1);
    auto* escaped=system.find(ids.back());require(escaped!=nullptr,"job totals mutable fixture");
    escaped->condition=0;escaped->commercial_capacity+=17;verify(system,1);
    const auto uncached_rebuilds=cache.rebuilds();escaped->office_capacity+=.75;verify(system,1);
    require(cache.rebuilds()==uncached_rebuilds+1,"retained mutable pointer used stale job totals");
    escaped->lifecycle=BuildingLifecycleState::Abandoned;verify(system,1);
}
void building_tests() {
    using namespace building;
    ParcelBuildingConfig config{}; config.update_period = 1; config.maximum_building_evaluations = 7;
    ParcelBuildingSystem system(64, config);
    std::vector<ParcelFormationInput> formation(64);
    for (std::size_t i = 0; i < formation.size(); ++i)
        formation[i] = {static_cast<regional::MunicipalityId>(1U + i % 5), 1.0, 1U + i, 0.95, 0.0, BuildingUse::Residential, 0.30};
    require(system.rebuild_dirty(formation) == 64, "form parcels");
    std::vector<BuildingCreationRequest> requests;
    for (const auto& p : system.parcels()) {
        BuildingEntity b{}; b.asset_id = 1; b.floor_area = 93.125 + p.id * .11;
        b.floor_count = 3; b.residential_capacity = b.floor_area / 45;
        b.residential_occupancy = b.residential_capacity * .5;
        b.lifecycle = BuildingLifecycleState::Active; b.development_level = DevelopmentDensity::High;
        b.tax_base_contribution = b.floor_area * .73;
        requests.push_back({{p.id,p.generation},b});
    }
    const auto ids = system.create_buildings(requests);
    require(ids.size() == requests.size() && !ids.empty(), "create buildings");
    const auto capacity_revision = system.completed_capacity_revision();
    const auto spatial_revision = system.spatial_revision();
    require(capacity_revision && spatial_revision, "internal mutations preserve revision trust");
    std::vector<ParcelDevelopmentInput> inputs(64);
    for (auto& input : inputs) { input.development_enabled = false; input.vacancy.fill(.25); }
    for (unsigned tick = 1; tick <= 20; ++tick) {
        (void)system.tick(tick, inputs, true);
        aggregate_reference(system);
        require(system.validate_invariants() && system.metrics().stable, "full validation remains enabled");
        ParcelBuildingSystem restored(0); std::string error;
        require(restored.restore_persistent_state(system.capture_persistent_state(), &error), "legacy save hash parity");
        require(restored.metrics().state_hash == system.metrics().state_hash, "unchanged hash algorithm");
    }
    require(system.completed_capacity_revision() == capacity_revision, "occupancy/age retain capacity revision");
    require(system.spatial_revision() == spatial_revision, "occupancy/age retain spatial revision");
    const auto utility_revision = system.road_utility_revision();
    system.set_road_utility_access({},false);
    require(system.road_utility_revision() == utility_revision, "unchanged utility revision");
    system.set_road_utility_access({{std::uint64_t{1},std::uint8_t{3}}},true);
    require(system.road_utility_revision() != utility_revision, "utility access invalidation");
    system.set_road_utility_rates({{std::uint64_t{1},{.5,.25,1.0}}});
    const auto rates_revision = system.road_utility_revision();
    system.set_road_utility_rates({{std::uint64_t{1},{.5,.25,1.0}}});
    require(system.road_utility_revision() == rates_revision, "identical utility rates reuse");
    require(system.demolish(ids.front()), "demolish");
    require(system.completed_capacity_revision() != capacity_revision && system.spatial_revision() != spatial_revision,
        "demolition invalidates derived state");
    const auto* vacant = std::as_const(system).find(ParcelReference{requests.front().parcel.id,
        requests.front().parcel.generation + 1U});
    require(vacant != nullptr, "vacant parcel generation");
    auto construction = requests.front().prototype;
    construction.lifecycle = BuildingLifecycleState::UnderConstruction;
    construction.construction_started_tick = 20; construction.construction_duration = 2;
    const auto new_building = system.create_building({vacant->id,vacant->generation},construction);
    require(new_building.id != 0, "construction creation");
    const auto before_completion = system.completed_capacity_revision();
    for (unsigned tick = 21; tick <= 50; ++tick) (void)system.tick(tick,inputs,true);
    require(std::as_const(system).find(new_building)->lifecycle != BuildingLifecycleState::UnderConstruction &&
        system.completed_capacity_revision() != before_completion, "completion invalidates capacity");
    aggregate_reference(system);
    const auto saved = system.capture_persistent_state();
    const auto before_restore = system.spatial_revision();
    std::string error;
    require(system.restore_persistent_state(saved,&error), "restore same identity");
    require(system.spatial_revision() != before_restore, "restore invalidates old indices");
    auto forked = system;
    require(forked.spatial_revision() == system.spatial_revision(), "identical value copy shares revision");
    require(forked.demolish(ids.back()), "mutate copied city");
    require(forked.spatial_revision() != system.spatial_revision(), "independent city copy cannot alias revisions");
    ParcelBuildingSystem replacement(0);
    require(replacement.restore_persistent_state(saved,&error), "replacement city restore");
    require(replacement.spatial_revision() != system.spatial_revision(), "new instance cannot alias revision");
    const auto ref = ids.back();
    auto* escaped = system.find(ref);
    require(escaped != nullptr && !system.completed_capacity_revision() && !system.spatial_revision(), "mutable pointer disables cache");
    escaped->condition = std::numeric_limits<double>::quiet_NaN();
    require(!system.validate_invariants(), "full validation catches externally corrupted record");
    escaped->condition = 1;
    escaped->residential_capacity += 10;
    require(!system.completed_capacity_revision(), "retained pointer cannot make a stale cache trustworthy");
}
}

int main() {
    try { rail_tests(); job_totals_tests(); building_tests(); std::cout << "city derived work tests passed\n"; return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
