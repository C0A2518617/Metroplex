#include "engine/economy/aggregate_economy.h"
#include "engine/freight/logistics_system.h"
#include "engine/rail/rail_network.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/transport/multimodal_transport.h"
#include "engine/utilities/utility_system.h"
#include "engine/world/chunk_world.h"

#include <cmath>
#include <iostream>
#include <limits>
#include <string>

namespace {
int failures = 0;
void check(bool value, const char* expression) { if (!value) { std::cerr << "FAIL: " << expression << '\n'; ++failures; } }
#define CHECK(value) check((value), #value)

metroplex::utilities::UtilitySystem make_utilities(std::size_t chunks, double capacity_scale = 1.0) {
    using namespace metroplex::utilities;
    UtilitySystem system(chunks, {.update_period = 1U});
    std::uint64_t id = 1U;
    const auto add = [&](UtilityKind kind, double capacity, double secondary = 0.0) {
        CHECK(system.add_facility({id++, kind, 0U, static_cast<std::uint32_t>(chunks), capacity * capacity_scale,
            secondary > 0.0 ? secondary * capacity_scale : 0.0, 1000.0, 10.0, 2.0, true}));
    };
    add(UtilityKind::Electricity, 1.0e9);
    add(UtilityKind::Water, 1.0e9, 1.0e9);
    add(UtilityKind::Sewage, 1.0e9, 1.0e9);
    add(UtilityKind::SolidWaste, 1.0e9, 1.0e9);
    add(UtilityKind::Telecommunications, 1.0e9);
    return system;
}

void utility_phase_tests() {
    using namespace metroplex;
    world::ChunkWorld world({100'000U, 64U, 0xA11CEU});
    economy::EconomyConfig economy_config{}; economy_config.infrastructure_feedback.enabled = true;
    economy::AggregateEconomy economy(world, economy_config);
    (void)economy.tick(0U, economy::EconomyMode::Lod);
    auto first = make_utilities(world.chunks().size());
    auto second = make_utilities(world.chunks().size());
    const auto a = first.tick(0U, world, economy, 5000.0, 1.0);
    const auto b = second.tick(0U, world, economy, 5000.0, 1.0);
    CHECK(a.stable && b.stable);
    CHECK(a.state_hash == b.state_hash);
    CHECK(a.services[static_cast<std::size_t>(utilities::UtilityKind::Electricity)].demand > 0.0);
    CHECK(a.services[static_cast<std::size_t>(utilities::UtilityKind::SolidWaste)].shortage == 0.0);
    CHECK(a.total_operating_cost == 60.0);
    first.apply_economy_feedback(economy);
    CHECK(economy.infrastructure_services().size() == world.chunks().size());

    auto shortage = make_utilities(world.chunks().size(), 0.000001);
    const auto limited = shortage.tick(0U, world, economy, 0.0, 0.25);
    CHECK(limited.stable);
    CHECK(limited.services[static_cast<std::size_t>(utilities::UtilityKind::Water)].shortage > 0.0);
    CHECK(limited.average_economic_modifier >= shortage.config().shortage_penalty_floor);
    CHECK(limited.average_economic_modifier < 1.0);

    const auto saved = first.capture_persistent_state();
    utilities::UtilitySystem restored(0U);
    std::string error;
    CHECK(restored.restore_persistent_state(saved, &error));
    CHECK(restored.state_hash() == first.state_hash());
    CHECK(restored.tick(1U, world, economy, 5000.0, 1.0).state_hash == first.tick(1U, world, economy, 5000.0, 1.0).state_hash);
    auto corrupted = saved;
    corrupted.chunks.front().service_ratio[0] = std::numeric_limits<double>::quiet_NaN();
    CHECK(!restored.restore_persistent_state(corrupted, &error));

    world::ChunkWorld empty_world({0U, 1U, 1U});
    economy::AggregateEconomy empty_economy(empty_world);
    auto empty = make_utilities(1U);
    CHECK(empty.tick(0U, empty_world, empty_economy).stable);
    CHECK(empty.metrics().services[0].demand == 0.0);
}

metroplex::freight::LogisticsSystem make_logistics(std::size_t chunks, double capacity_scale = 1.0) {
    using namespace metroplex::freight;
    LogisticsConfig config{}; config.update_period = 1U; config.road_capacity = 1.0e9; config.rail_capacity = 1.0e9;
    LogisticsSystem system(chunks, config);
    CHECK(system.add_connection({1U, ConnectionMode::Road, 0U, 1.0e9 * capacity_scale, 1.0e9 * capacity_scale, 1.0, 1.0e9, true}));
    CHECK(system.add_connection({2U, ConnectionMode::Rail, static_cast<std::uint32_t>(chunks - 1U), 1.0e9 * capacity_scale, 1.0e9 * capacity_scale, 0.7, 1.0e9, true}));
    return system;
}

void freight_phase_tests() {
    using namespace metroplex;
    world::ChunkWorld world({250'000U, 64U, 0xF8E16U});
    economy::AggregateEconomy economy(world);
    for (std::uint64_t tick = 0; tick < 16U; ++tick) (void)economy.tick(tick, economy::EconomyMode::Lod);
    auto first = make_logistics(world.chunks().size());
    auto second = make_logistics(world.chunks().size());
    const auto a = first.tick(0U, world, economy, 0.25);
    const auto b = second.tick(0U, world, economy, 0.25);
    CHECK(a.stable && b.stable);
    CHECK(a.state_hash == b.state_hash);
    CHECK(a.domestic_production[0] > 0.0);
    CHECK(a.external_throughput > 0.0);
    CHECK(a.conservation_residual < 1.0e-5);
    CHECK(!first.flows().empty());
    CHECK(a.representative_vehicle_units <= 10000.0);
    first.apply_economy_feedback(economy);
    CHECK(economy.external_economy().goods_supply_index >= first.config().shortage_feedback_floor);

    auto bottleneck = make_logistics(world.chunks().size(), 0.0000001);
    const auto limited = bottleneck.tick(0U, world, economy, 4.0);
    double shortage = 0.0; for (const auto value : limited.shortages) shortage += value;
    CHECK(limited.stable);
    CHECK(shortage > 0.0);

    const auto saved = first.capture_persistent_state();
    freight::LogisticsSystem restored(0U);
    std::string error;
    CHECK(restored.restore_persistent_state(saved, &error));
    CHECK(restored.state_hash() == first.state_hash());
    CHECK(restored.tick(1U, world, economy, 0.25).state_hash == first.tick(1U, world, economy, 0.25).state_hash);
    auto corrupted = saved; corrupted.connections.front().chunk_index = 999999U;
    CHECK(!restored.restore_persistent_state(corrupted, &error));
}

metroplex::rail::RailNetwork make_rail() {
    using namespace metroplex;
    terrain::TerrainConfig terrain_config{}; terrain_config.fixture = terrain::TerrainFixture::Flat; terrain_config.water_level = -100.0; terrain_config.sample_spacing = 1.0;
    terrain::TerrainHeightfield terrain(terrain_config); terrain.update_residency(8.0, 4.0, 2U);
    rail::RailNetwork network;
    const auto edge_a = network.build_track({1.0, 1.0, 8.0, 1.0}, terrain).edge;
    const auto edge_b = network.build_track({8.0, 1.0, 15.0, 1.0}, terrain).edge;
    const auto station_a = network.add_station(1.0, 1.0, "A", terrain);
    const auto station_b = network.add_station(8.0, 1.0, "B", terrain);
    const auto station_c = network.add_station(15.0, 1.0, "C", terrain);
    const auto depot = network.add_depot(1.0, 1.0, terrain, 16U);
    const std::vector<rail::RailStationId> stops{station_a, station_b, station_c};
    const std::vector<rail::RailEdgeId> route{edge_a, edge_b};
    const auto local = network.create_service("Local", rail::RailServiceType::Local, stops, route);
    const auto rapid = network.create_service("Rapid", rail::RailServiceType::Rapid, stops, route);
    CHECK(network.assign_depot(local, depot)); CHECK(network.assign_depot(rapid, depot));
    CHECK(network.assign_trainsets(local, 6U)); CHECK(network.assign_trainsets(rapid, 4U));
    const std::uint8_t rapid_pattern[]{1U, 0U, 1U}; CHECK(network.set_service_pattern(rapid, rapid_pattern));
    CHECK(network.set_service_state(local, rail::RailOperatingState::Active)); CHECK(network.set_service_state(rapid, rail::RailOperatingState::Active));
    network.tick(0U); return network;
}

void transportation_phase_tests() {
    using namespace metroplex;
    world::ChunkWorld world({500'000U, 64U, 0x7A45U}); economy::AggregateEconomy economy(world);
    for (std::uint64_t tick = 0; tick < 16U; ++tick) (void)economy.tick(tick, economy::EconomyMode::Lod);
    auto logistics = make_logistics(world.chunks().size()); (void)logistics.tick(0U, world, economy, 0.5);
    auto rail_network = make_rail();
    transport::MultimodalConfig config{}; config.update_period = 1U; config.road_capacity = 50'000.0;
    transport::MultimodalTransportSystem first(world.chunks().size(), config), second(world.chunks().size(), config);
    const auto a = first.tick(0U, world, economy, rail_network, &logistics);
    const auto b = second.tick(0U, world, economy, rail_network, &logistics);
    CHECK(a.stable && b.stable); CHECK(a.state_hash == b.state_hash);
    CHECK(a.trips_by_purpose[0] > 0.0 && a.trips_by_purpose[1] > 0.0 && a.trips_by_purpose[2] > 0.0);
    CHECK(a.rail_ridership > 0.0); CHECK(a.fare_revenue > 0.0); CHECK(a.operating_cost > 0.0);
    CHECK(!first.services().empty() && !first.stations().empty());
    CHECK(first.services()[1].effective_travel_time < first.services()[0].effective_travel_time);
    rail::RailNetwork no_rail;
    transport::MultimodalTransportSystem road_only(world.chunks().size(), config);
    const auto road_result = road_only.tick(0U, world, economy, no_rail, &logistics);
    CHECK(road_result.rail_ridership == 0.0); CHECK(road_result.road_congestion > a.road_congestion);

    const auto saved = first.capture_persistent_state(); transport::MultimodalTransportSystem restored(0U); std::string error;
    CHECK(restored.restore_persistent_state(saved, &error)); CHECK(restored.state_hash() == first.state_hash());
    CHECK(restored.tick(1U, world, economy, rail_network, &logistics).state_hash == first.tick(1U, world, economy, rail_network, &logistics).state_hash);
    auto corrupted = saved; corrupted.zones.front().average_travel_time = -1.0; CHECK(!restored.restore_persistent_state(corrupted, &error));
}
}

int main() {
    utility_phase_tests();
    freight_phase_tests();
    transportation_phase_tests();
    if (failures == 0) std::cout << "metroplex_core_simulation_tests: all checks passed\n";
    return failures == 0 ? 0 : 1;
}
