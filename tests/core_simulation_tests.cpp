#include "engine/economy/aggregate_economy.h"
#include "engine/app/population_city_fixture.h"
#include "engine/assets/growable_buildings.h"
#include "engine/assets/residential_rebuilds.h"
#include "engine/assets/industrial_rebuilds.h"
#include "engine/building/parcel_building.h"
#include "engine/building/zoned_parcel_bridge.h"
#include "engine/graphics/parcel_buildings.h"
#include "engine/graphics/growable_building_mesh.h"
#include "engine/freight/logistics_system.h"
#include "engine/persistence/core_simulation_save.h"
#include "engine/persistence/building_save.h"
#include "engine/persistence/world_save.h"
#include "engine/regional/regional_system.h"
#include "engine/rail/rail_network.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/land_use/zoning_placement.h"
#include "engine/power/power_utility.h"
#include "engine/transport/multimodal_transport.h"
#include "engine/transport/road_corridor.h"
#include "engine/utilities/starter_utilities.h"
#include "engine/utilities/shared_utility_node.h"
#include "engine/utilities/utility_system.h"
#include "engine/water/water_utility.h"
#include "engine/world/chunk_world.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <string>
#include <tuple>

namespace {

static_assert(metroplex::graphics::growable_combined_body_vertex_budget(1'499U, false) ==
    5'000'000U);
static_assert(metroplex::graphics::growable_combined_body_vertex_budget(1'500U, false) ==
    8'000'000U);
static_assert(metroplex::graphics::growable_combined_body_vertex_budget(1'907U, false) ==
    8'000'000U);
static_assert(metroplex::graphics::growable_combined_body_vertex_budget(1'907U, true) ==
    12'000'000U);
static_assert(metroplex::app::population_city_authored_mesh_budget(99'999U).vertices ==
    std::numeric_limits<std::uint32_t>::max());
static_assert(metroplex::app::population_city_authored_mesh_budget(80'000'000U, 16'000U).indices ==
    std::numeric_limits<std::uint32_t>::max());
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

void shared_utility_node_allocation_tests() {
    using namespace metroplex;
    water::WaterNetwork water;
    water::SewageNetwork sewage;
    power::PowerNetwork power;

    // Chunk (0, 0) owns node 1. This is the exact New Game collision that
    // previously made the first facility mutate the aggregate service anchor.
    CHECK(water::chunk_utility_node_id({0, 0}) == 1U);
    CHECK(water.add_node({1U, 0.0, 0.0}));
    CHECK(sewage.add_node({1U, 0.0, 0.0}));
    CHECK(power.add_node({1U, 0.0, 0.0}));
    CHECK(water.add_node({2U, 2.0, 0.0}));
    CHECK(sewage.add_node({3U, 3.0, 0.0}));
    CHECK(power.add_node({4U, 4.0, 0.0}));

    std::uint64_t cursor = 1U;
    const auto allocated = utilities::add_shared_utility_node(
        water, sewage, power, cursor, 12.0, -4.0);
    CHECK(allocated.has_value());
    CHECK(allocated.value_or(0U) == 5U);
    CHECK(cursor == 6U);
    CHECK(utilities::shared_utility_node_exists(
        water, sewage, power, allocated.value_or(0U)));
    CHECK(utilities::shared_utility_node_exists(water, sewage, power, 1U));

    const auto water_size = water.nodes().size();
    const auto sewage_size = sewage.nodes().size();
    const auto power_size = power.nodes().size();
    const auto cursor_before_rejection = cursor;
    CHECK(!utilities::add_shared_utility_node(water, sewage, power, cursor,
        std::numeric_limits<double>::quiet_NaN(), 0.0));
    CHECK(cursor == cursor_before_rejection);
    CHECK(water.nodes().size() == water_size);
    CHECK(sewage.nodes().size() == sewage_size);
    CHECK(power.nodes().size() == power_size);

    CHECK(power.add_node({std::numeric_limits<std::uint64_t>::max(), 0.0, 0.0}));
    cursor = std::numeric_limits<std::uint64_t>::max();
    CHECK(!utilities::first_unused_shared_utility_node_id(
        water, sewage, power, cursor));
    CHECK(!utilities::add_shared_utility_node(
        water, sewage, power, cursor, 1.0, 1.0));
    CHECK(cursor == std::numeric_limits<std::uint64_t>::max());

    const auto offset = utilities::chunk_utility_node_world_position({3, -2}, 16.0);
    CHECK(offset.x == 48.0);
    CHECK(offset.z == -32.0);
    CHECK(!std::isfinite(utilities::chunk_utility_node_world_position(
        {1, 1}, 0.0).x));

    world::ChunkWorld chunk_world({0U, 3U, 77U});
    water::WaterNetwork legacy_water;
    water::SewageNetwork legacy_sewage;
    power::PowerNetwork legacy_power;
    for (const auto& chunk : chunk_world.chunks()) {
        const auto id = water::chunk_utility_node_id(chunk.coord());
        CHECK(legacy_water.add_node({id, static_cast<double>(chunk.coord().x),
            static_cast<double>(chunk.coord().y)}));
        CHECK(legacy_sewage.add_node({id, static_cast<double>(chunk.coord().x),
            static_cast<double>(chunk.coord().y)}));
        CHECK(legacy_power.add_node({id, static_cast<double>(chunk.coord().x),
            static_cast<double>(chunk.coord().y)}));
    }
    const auto first_id = water::chunk_utility_node_id(
        chunk_world.chunks()[0].coord());
    const auto second_id = water::chunk_utility_node_id(
        chunk_world.chunks()[1].coord());
    CHECK(legacy_water.add_pipe({91U, first_id, second_id, 100.0, true, true}));
    CHECK(legacy_sewage.add_pipe({92U, first_id, second_id, 100.0, true, true}));
    CHECK(legacy_power.add_line({93U, first_id, second_id, 100.0, true, true}));
    const auto water_generation = legacy_water.network_generation();
    const auto sewage_generation = legacy_sewage.network_generation();
    const auto power_generation = legacy_power.network_generation();
    std::string position_error;
    CHECK(utilities::synchronize_aggregate_utility_node_positions(chunk_world,
        16.0, legacy_water, legacy_sewage, legacy_power, &position_error));
    const auto find_node = [second_id](const auto& network) {
        return std::find_if(network.nodes().begin(), network.nodes().end(),
            [second_id](const auto& node) { return node.id == second_id; });
    };
    const auto water_second = find_node(legacy_water);
    const auto sewage_second = find_node(legacy_sewage);
    const auto power_second = find_node(legacy_power);
    CHECK(water_second != legacy_water.nodes().end());
    CHECK(sewage_second != legacy_sewage.nodes().end());
    CHECK(power_second != legacy_power.nodes().end());
    if (water_second != legacy_water.nodes().end()) CHECK(water_second->x == 16.0);
    if (sewage_second != legacy_sewage.nodes().end()) CHECK(sewage_second->x == 16.0);
    if (power_second != legacy_power.nodes().end()) CHECK(power_second->x == 16.0);
    CHECK(legacy_water.pipes().size() == 1U);
    CHECK(legacy_sewage.pipes().size() == 1U);
    CHECK(legacy_power.lines().size() == 1U);
    CHECK(legacy_water.network_generation() == water_generation);
    CHECK(legacy_sewage.network_generation() == sewage_generation);
    CHECK(legacy_power.network_generation() == power_generation);
    CHECK(!utilities::synchronize_aggregate_utility_node_positions(chunk_world,
        0.0, legacy_water, legacy_sewage, legacy_power, &position_error));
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
    terrain_config.generator_version = terrain::terrain_generator_current_version;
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

void spatial_rail_demand_tests() {
    using namespace metroplex;
    auto network = make_rail();
    network.update_passenger_demand({}, 2);
    CHECK(network.demand().served == 0.0);
    CHECK(network.demand().fare_per_hour == 0.0);
    CHECK(network.demand().operating_per_hour > 0.0);
    const std::vector<rail::RailDemandLocation> points{{1,1,1000,600,0,0,0},{15,1,0,0,600,200,1}};
    network.update_passenger_demand(points, 2);
    const double served = network.demand().served;
    CHECK(served > 0.0); CHECK(served <= 800.0);
    CHECK(network.demand().stations.front().boardings > 0.0);
    CHECK(network.demand().stations.back().alightings > 0.0);
    CHECK(network.demand().stations.front().alightings == 0.0);
    CHECK(std::abs(network.demand().fare_per_hour - served * 2.5) < 1.0e-9);
    CHECK(network.demand().chunk_share[0] > 0.0); CHECK(network.demand().chunk_share[1] == 0.0);
    rail::RailNetwork restored; std::string error;
    CHECK(restored.restore_persistent_state(network.capture_persistent_state(), &error));
    restored.tick(1); restored.update_passenger_demand(points, 2);
    CHECK(std::abs(restored.demand().served - served) < 1.0e-9);
    const auto operational_state = network.capture_persistent_state();
    auto disconnected_state = operational_state;
    for (auto& edge : disconnected_state.edges) edge.enabled = false;
    disconnected_state.metrics.state_hash = 0;
    rail::RailNetwork disconnected;
    CHECK(disconnected.restore_persistent_state(disconnected_state, &error));
    disconnected.tick(2); disconnected.update_passenger_demand(points, 2);
    CHECK(disconnected.demand().served == 0.0);
    auto expanded = make_rail();
    const auto local_id = expanded.services().front().id;
    const auto rapid_id = expanded.services().back().id;
    CHECK(expanded.set_service_state(rapid_id, rail::RailOperatingState::Suspended));
    CHECK(expanded.assign_trainsets(local_id, 1));
    expanded.tick(3); expanded.update_passenger_demand(points, 2);
    const auto low_frequency_served = expanded.demand().served;
    CHECK(expanded.assign_trainsets(local_id, 8));
    expanded.tick(4); expanded.update_passenger_demand(points, 2);
    CHECK(expanded.demand().served >= low_frequency_served);
    auto remote = points; remote[1].x = 10000;
    restored.update_passenger_demand(remote, 2);
    CHECK(restored.demand().served == 0.0);
    auto crowded = points; crowded[0].residents *= 10000; crowded[0].workers *= 10000;
    network.update_passenger_demand(crowded, 2);
    CHECK(network.demand().denied > 0.0);
    for (const auto& service : network.services()) CHECK(service.load_factor <= 1.000001);
    std::vector<rail::RailServiceId> ids;
    for (const auto& service : network.services()) ids.push_back(service.id);
    for (auto id : ids) CHECK(network.set_service_state(id, rail::RailOperatingState::Suspended));
    network.tick(2); network.update_passenger_demand(points, 2);
    CHECK(network.demand().served == 0.0); CHECK(network.demand().fare_per_hour == 0.0);
    CHECK(network.demand().operating_per_hour > 0.0);
}

void rail_service_sheet_tests() {
    using namespace metroplex;
    auto network = make_rail();
    const auto local_id = network.services().front().id;
    const auto original_line = network.services().front().line_id;
    CHECK(original_line == local_id);
    CHECK(network.set_service_fare(local_id, 4.5));
    const auto variant = network.create_service_variant(local_id,
        rail::RailServiceType::Rapid);
    CHECK(variant != 0U);
    const auto variant_it = std::find_if(network.services().begin(), network.services().end(),
        [variant](const auto& service) { return service.id == variant; });
    CHECK(variant_it != network.services().end());
    if (variant_it != network.services().end()) {
        CHECK(variant_it->line_id == original_line);
        CHECK(variant_it->fare == 4.5);
        CHECK(variant_it->assigned_trainsets == 0U);
        CHECK(variant_it->stopping_pattern.front());
        CHECK(!variant_it->stopping_pattern[1]);
        CHECK(variant_it->stopping_pattern.back());
    }
    CHECK(network.create_service_variant(local_id, rail::RailServiceType::Rapid) == 0U);
    CHECK(network.set_line_name(original_line, "Metro Line"));
    for (const auto& service : network.services())
        if (service.line_id == original_line) CHECK(service.name == "Metro Line");

    const auto before_pattern = network.services().front().stopping_pattern;
    const std::uint8_t invalid_pattern[]{1U, 0U, 0U};
    CHECK(!network.set_service_pattern(local_id, invalid_pattern));
    CHECK(network.services().front().stopping_pattern == before_pattern);

    rail::RailNetwork restored;
    std::string error;
    CHECK(restored.restore_persistent_state(network.capture_persistent_state(), &error));
    const auto restored_variant = std::find_if(restored.services().begin(), restored.services().end(),
        [variant](const auto& service) { return service.id == variant; });
    CHECK(restored_variant != restored.services().end());
    if (restored_variant != restored.services().end()) {
        CHECK(restored_variant->line_id == original_line);
        CHECK(restored_variant->fare == 4.5);
    }
    CHECK(restored.remove_service(variant));
    CHECK(restored.remove_line(original_line) == 1U);
    CHECK(restored.services().size() == 1U);
    CHECK(restored.validate_invariants());

    // Route sheet: unlimited free-named Custom types, each with its own
    // ordinal label, and 複製 copying the whole column.
    {
        auto sheet = make_rail();
        const auto source = sheet.services().front().id;
        const auto line = sheet.services().front().line_id;
        std::vector<rail::RailServiceId> customs;
        for (int index = 0; index < 5; ++index) {
            const auto id = sheet.create_service_variant(source, rail::RailServiceType::Custom);
            CHECK(id != 0U);
            customs.push_back(id);
        }
        std::vector<std::string> labels;
        for (const auto& service : sheet.services())
            if (service.line_id == line && service.type == rail::RailServiceType::Custom)
                labels.push_back(service.display_name);
        CHECK(labels.size() == 5U);
        for (std::size_t i = 0U; i < labels.size(); ++i) {
            CHECK(labels[i].rfind("種別", 0U) == 0U);
            for (std::size_t j = i + 1U; j < labels.size(); ++j) CHECK(labels[i] != labels[j]);
        }

        CHECK(sheet.set_service_fare(source, 3.25));
        CHECK(sheet.set_service_reservation_factor(source, 7U));
        CHECK(sheet.set_service_vehicle(source, "mtpx_1326", 3U) ==
            rail::RailServiceVehicleStatus::Applied);
        const std::uint8_t skip_middle[]{1U, 0U, 1U};
        CHECK(sheet.set_service_pattern(source, skip_middle));
        const auto* depot = &sheet.depots().front();
        const auto depot_capacity = depot->trainset_capacity;
        const auto copy = sheet.duplicate_service(source);
        CHECK(copy != 0U);
        const auto& copied = *std::find_if(sheet.services().begin(), sheet.services().end(),
            [copy](const auto& service) { return service.id == copy; });
        const auto& original = *std::find_if(sheet.services().begin(), sheet.services().end(),
            [source](const auto& service) { return service.id == source; });
        CHECK(copied.type == rail::RailServiceType::Custom && copied.line_id == line);
        CHECK(copied.stops == original.stops && copied.stop_points == original.stop_points &&
            copied.route_edges == original.route_edges && copied.stopping_pattern == original.stopping_pattern);
        CHECK(copied.fare == 3.25 && copied.reservation_factor == 7U &&
            copied.vehicle_type == "mtpx_1326" && copied.car_count == 3U &&
            copied.vehicle_capacity == original.vehicle_capacity);
        // Trainsets: as many as the source has while the shared depot allows.
        std::uint32_t used = 0U;
        for (const auto& service : sheet.services())
            if (service.depot_id == copied.depot_id) used += service.assigned_trainsets;
        CHECK(copied.assigned_trainsets <= original.assigned_trainsets && used <= depot_capacity);
        CHECK(copied.state != rail::RailOperatingState::Active);
        CHECK(sheet.duplicate_service(9999U) == 0U);
        CHECK(sheet.validate_invariants());

        // Disk round trip of the new route-sheet fields (rail section v18).
        CHECK(sheet.set_service_reservation_factor(copy, 2U));
        auto saved_state = std::make_unique<persistence::WorldSaveState>();
        saved_state->rail = sheet.capture_persistent_state();
        auto& saved_service = *std::find_if(saved_state->rail.services.begin(), saved_state->rail.services.end(),
            [copy](const auto& service) { return service.id == copy; });
        saved_service.circular = true; // exercised by the vehicle runtime tests
        const auto path = std::filesystem::temp_directory_path() / "metroplex-route-sheet-save.save";
        persistence::SaveError save_error;
        CHECK(persistence::save_world(path, *saved_state, nullptr, &save_error));
        auto loaded_state = std::make_unique<persistence::WorldSaveState>();
        CHECK(persistence::load_world(path, *loaded_state, nullptr, &save_error));
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
        const auto& loaded_service = *std::find_if(loaded_state->rail.services.begin(),
            loaded_state->rail.services.end(), [copy](const auto& service) { return service.id == copy; });
        CHECK(loaded_service.circular && loaded_service.reservation_factor == 2U &&
            loaded_service.vehicle_type == "mtpx_1326" && loaded_service.car_count == 3U &&
            loaded_service.fare == 3.25);
        const auto& loaded_source = *std::find_if(loaded_state->rail.services.begin(),
            loaded_state->rail.services.end(), [source](const auto& service) { return service.id == source; });
        CHECK(!loaded_source.circular && loaded_source.reservation_factor == 7U);
    }

    const std::vector<rail::RailDemandLocation> points{
        {1,1,1000,600,0,0,0},{15,1,0,0,600,200,1}};
    auto cheap = make_rail();
    for (const auto& service : cheap.services())
        CHECK(cheap.set_service_fare(service.id, 0.5));
    cheap.tick(1U);
    cheap.update_passenger_demand(points, 2U);
    const auto cheap_riders = cheap.demand().served;
    double expected_revenue = 0.0;
    for (const auto& service : cheap.services())
        expected_revenue += service.ridership_per_hour * service.fare;
    CHECK(std::abs(cheap.demand().fare_per_hour - expected_revenue) < 1.0e-9);

    auto expensive = make_rail();
    for (const auto& service : expensive.services())
        CHECK(expensive.set_service_fare(service.id, 20.0));
    expensive.tick(1U);
    expensive.update_passenger_demand(points, 2U);
    CHECK(expensive.demand().served < cheap_riders);
    CHECK(expensive.demand().fare_per_hour > 0.0);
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

void regional_phase_and_integrated_save_tests() {
    using namespace metroplex;
    world::ChunkWorld world({1'000'000U, 64U, 0x8E610U}); economy::AggregateEconomy economy(world);
    for (std::uint64_t tick = 0; tick < 16U; ++tick) (void)economy.tick(tick, economy::EconomyMode::Lod);
    for (std::size_t i = 0; i < economy.chunk_count(); ++i) economy.chunk_at(i).jobs_available = i % 4U == 0U ? 50'000.0 : 100.0;
    auto utility = make_utilities(world.chunks().size()); (void)utility.tick(0U, world, economy, 5000.0, 1.0);
    auto logistics = make_logistics(world.chunks().size()); (void)logistics.tick(0U, world, economy, 0.5);
    auto rail_network = make_rail(); transport::MultimodalConfig transport_config{}; transport_config.update_period = 1U;
    transport::MultimodalTransportSystem transport_system(world.chunks().size(), transport_config); (void)transport_system.tick(0U, world, economy, rail_network, &logistics);
    regional::RegionalConfig regional_config{}; regional_config.update_period = 1U; regional::RegionalSystem region(world.chunks().size(), regional_config);
    std::vector<regional::MunicipalityId> ids;
    for (int i = 0; i < 4; ++i) ids.push_back(region.create_municipality("Municipality " + std::to_string(i + 1)));
    for (std::uint32_t i = 0; i < world.chunks().size(); ++i) CHECK(region.assign_chunk(i, ids[i % ids.size()]));
    CHECK(region.add_agreement({1U, ids[0], ids[1], regional::SharedServiceKind::Utilities, 0.6, true}));
    const auto metrics = region.tick(0U, world, economy, transport_system, logistics, utility);
    CHECK(metrics.stable); CHECK(metrics.population == world.total_population()); CHECK(region.diagnostics().size() == 4U);
    CHECK(metrics.regional_commuting > 0.0); CHECK(metrics.external_freight > 0.0); CHECK(!region.flows().empty());
    for (const auto& diagnostic : region.diagnostics()) { CHECK(diagnostic.population > 0U); CHECK(std::isfinite(diagnostic.fiscal_balance)); }

    persistence::CoreSimulationSaveState state{0U, utility.capture_persistent_state(), logistics.capture_persistent_state(), transport_system.capture_persistent_state(), region.capture_persistent_state()};
    const auto path = std::filesystem::temp_directory_path() / "metroplex_core_simulation_test.mplxcore";
    const auto bad_path = std::filesystem::temp_directory_path() / "metroplex_core_simulation_test_bad.mplxcore";
    persistence::CoreSaveError save_error{}; CHECK(persistence::save_core_simulation(path, state, &save_error));
    {
        auto blocked=path;
        blocked += ".replace-directory";
        const bool created=std::filesystem::create_directory(blocked);
        CHECK(created);
        if (created) {
            CHECK(!persistence::save_core_simulation(blocked, state, &save_error));
            CHECK(std::filesystem::is_directory(blocked));
            CHECK(std::filesystem::remove(blocked));
        }
    }
    persistence::CoreSimulationSaveState loaded{}; CHECK(persistence::load_core_simulation(path, loaded, &save_error));
    CHECK(persistence::authoritative_core_state_hash(state) == persistence::authoritative_core_state_hash(loaded));
    utilities::UtilitySystem utility_restored(0U); freight::LogisticsSystem logistics_restored(0U); transport::MultimodalTransportSystem transport_restored(0U); regional::RegionalSystem region_restored(0U);
    CHECK(utility_restored.restore_persistent_state(loaded.utilities)); CHECK(logistics_restored.restore_persistent_state(loaded.freight)); CHECK(transport_restored.restore_persistent_state(loaded.transport)); CHECK(region_restored.restore_persistent_state(loaded.regional));
    CHECK(utility_restored.tick(1U, world, economy, 5000.0, 1.0).state_hash == utility.tick(1U, world, economy, 5000.0, 1.0).state_hash);
    CHECK(logistics_restored.tick(1U, world, economy, 0.5).state_hash == logistics.tick(1U, world, economy, 0.5).state_hash);
    CHECK(transport_restored.tick(1U, world, economy, rail_network, &logistics_restored).state_hash == transport_system.tick(1U, world, economy, rail_network, &logistics).state_hash);
    CHECK(region_restored.tick(1U, world, economy, transport_restored, logistics_restored, utility_restored).state_hash == region.tick(1U, world, economy, transport_system, logistics, utility).state_hash);
    std::ifstream input(path, std::ios::binary); std::vector<char> bytes((std::istreambuf_iterator<char>(input)), {}); CHECK(bytes.size() > 40U); bytes.back() ^= 0x55;
    { std::ofstream output(bad_path, std::ios::binary | std::ios::trunc); output.write(bytes.data(), static_cast<std::streamsize>(bytes.size())); }
    CHECK(!persistence::load_core_simulation(bad_path, loaded, &save_error)); CHECK(save_error.code == persistence::CoreSaveErrorCode::ChecksumMismatch);
    auto corrupt_state = state; corrupt_state.regional.chunk_municipality.front() = 999999U; CHECK(!persistence::save_core_simulation(bad_path, corrupt_state, &save_error));
    std::error_code fs_error; std::filesystem::remove(path, fs_error); std::filesystem::remove(bad_path, fs_error);

    // Required deterministic continuation: 1000 ticks, save/load, 1000 ticks equals 2000 continuous ticks.
    world::ChunkWorld continuation_world({100'000U, 16U, 0xC0171U}); economy::AggregateEconomy continuation_economy(continuation_world);
    auto make_utility = [&] { return make_utilities(continuation_world.chunks().size()); };
    auto make_freight = [&] { return make_logistics(continuation_world.chunks().size()); };
    transport::MultimodalConfig continuation_transport_config{}; continuation_transport_config.update_period = 1U; rail::RailNetwork empty_rail;
    regional::RegionalConfig continuation_regional_config{}; continuation_regional_config.update_period = 1U;
    auto split_utility = make_utility(); auto split_freight = make_freight(); transport::MultimodalTransportSystem split_transport(16U, continuation_transport_config); regional::RegionalSystem split_region(16U, continuation_regional_config); split_region.ensure_default_municipality();
    auto continuous_utility = make_utility(); auto continuous_freight = make_freight(); transport::MultimodalTransportSystem continuous_transport(16U, continuation_transport_config); regional::RegionalSystem continuous_region(16U, continuation_regional_config); continuous_region.ensure_default_municipality();
    const auto run_tick = [&](std::uint64_t tick, utilities::UtilitySystem& u, freight::LogisticsSystem& f, transport::MultimodalTransportSystem& t, regional::RegionalSystem& r) { (void)u.tick(tick, continuation_world, continuation_economy); (void)f.tick(tick, continuation_world, continuation_economy, 0.5); (void)t.tick(tick, continuation_world, continuation_economy, empty_rail, &f); (void)r.tick(tick, continuation_world, continuation_economy, t, f, u); };
    for (std::uint64_t tick = 0; tick < 1000U; ++tick) run_tick(tick, split_utility, split_freight, split_transport, split_region);
    const auto continuation_path = std::filesystem::temp_directory_path() / "metroplex_core_continuation_test.mplxcore";
    persistence::CoreSimulationSaveState midpoint{1000U, split_utility.capture_persistent_state(), split_freight.capture_persistent_state(), split_transport.capture_persistent_state(), split_region.capture_persistent_state()};
    CHECK(persistence::save_core_simulation(continuation_path, midpoint, &save_error)); persistence::CoreSimulationSaveState resumed{}; CHECK(persistence::load_core_simulation(continuation_path, resumed, &save_error));
    utilities::UtilitySystem resumed_utility(0U); freight::LogisticsSystem resumed_freight(0U); transport::MultimodalTransportSystem resumed_transport(0U); regional::RegionalSystem resumed_region(0U);
    CHECK(resumed_utility.restore_persistent_state(resumed.utilities)); CHECK(resumed_freight.restore_persistent_state(resumed.freight)); CHECK(resumed_transport.restore_persistent_state(resumed.transport)); CHECK(resumed_region.restore_persistent_state(resumed.regional));
    for (std::uint64_t tick = 1000U; tick < 2000U; ++tick) run_tick(tick, resumed_utility, resumed_freight, resumed_transport, resumed_region);
    for (std::uint64_t tick = 0; tick < 2000U; ++tick) run_tick(tick, continuous_utility, continuous_freight, continuous_transport, continuous_region);
    CHECK(resumed_utility.state_hash() == continuous_utility.state_hash()); CHECK(resumed_freight.state_hash() == continuous_freight.state_hash()); CHECK(resumed_transport.state_hash() == continuous_transport.state_hash()); CHECK(resumed_region.state_hash() == continuous_region.state_hash());
    CHECK(resumed_utility.validate_invariants() && resumed_freight.validate_invariants() && resumed_transport.validate_invariants() && resumed_region.validate_invariants());
    std::filesystem::remove(continuation_path, fs_error);
}

void parcel_building_foundation_tests() {
    using namespace metroplex;
    building::ParcelBuildingSystem first(8U), second(8U);
    std::vector<building::ParcelFormationInput> inputs(8U);
    for (std::size_t i = 0; i < inputs.size(); ++i) inputs[i] = {static_cast<regional::MunicipalityId>(1U + i % 2U), 1.0, static_cast<std::uint64_t>(i + 1U), 0.9, 0.0, static_cast<building::BuildingUse>(i % building::BuildingUseCount), 1.0};
    CHECK(first.rebuild_dirty(inputs) == 8U); CHECK(second.rebuild_dirty(inputs) == 8U);
    CHECK(first.metrics().parcel_count > 0U); CHECK(first.metrics().state_hash == second.metrics().state_hash);
    const auto parcel = first.parcels().front();
    building::BuildingEntity prototype{}; prototype.asset_id = 1U; prototype.floor_count = 3U; prototype.floor_area = 600.0;
    prototype.residential_capacity = 20.0; prototype.residential_occupancy = 10.0; prototype.lifecycle = building::BuildingLifecycleState::Active;
    prototype.land_use = parcel.land_use; prototype.use_shares = {}; prototype.use_shares[static_cast<std::size_t>(parcel.land_use)] = 1.0;
    const auto building = first.create_building({parcel.id, parcel.generation}, prototype); CHECK(building.id != 0U); CHECK(first.validate_invariants());
    // refresh_metrics() computes metrics and the authoritative hash in one
    // traversal, while restore intentionally recomputes the hash through its
    // independent persistence path. Compare them after every mutation even in
    // NDEBUG builds so a field/order drift cannot hide behind assertions.
    std::vector<building::ParcelDevelopmentInput> development(inputs.size());
    for (std::uint64_t tick = 1U; tick <= 32U; ++tick) {
        (void)first.tick(tick, development, true);
        building::ParcelBuildingSystem hash_reference(0U);
        std::string hash_error;
        CHECK(hash_reference.restore_persistent_state(
            first.capture_persistent_state(), &hash_error));
        CHECK(hash_reference.metrics().state_hash == first.metrics().state_hash);
    }
    const auto saved = first.capture_persistent_state(); building::ParcelBuildingSystem restored(0U); std::string error;
    CHECK(restored.restore_persistent_state(saved, &error)); CHECK(restored.metrics().state_hash == first.metrics().state_hash);
    CHECK(restored.find(building) != nullptr);
    CHECK(restored.find(building::BuildingReference{building.id, building.generation + 1U}) == nullptr);
    CHECK(restored.find(building::BuildingReference{0U, 1U}) == nullptr);
    CHECK(restored.find(building::BuildingReference{999999U, 1U}) == nullptr);
    // Sparse imported IDs must take the fallback, with the same generation checks.
    auto sparse = saved;
    sparse.metrics.state_hash = 0U;
    sparse.buildings.front().id = 100U;
    sparse.parcels.front().building.id = 100U;
    sparse.next_building_id = 101U;
    sparse.buildings.front().parcel.id = 200U;
    sparse.parcels.front().id = 200U;
    sparse.next_parcel_id = 201U;
    building::ParcelBuildingSystem sparse_restored(0U);
    CHECK(sparse_restored.restore_persistent_state(sparse, &error));
    CHECK(sparse_restored.find(building::BuildingReference{100U, building.generation}) != nullptr);
    CHECK(sparse_restored.find(building::BuildingReference{100U, building.generation + 1U}) == nullptr);
    CHECK(sparse_restored.find(building::ParcelReference{200U, parcel.generation}) != nullptr);
    CHECK(sparse_restored.find(building::ParcelReference{200U, parcel.generation + 1U}) == nullptr);
    CHECK(sparse_restored.validate_invariants());
    auto reordered = saved;
    reordered.metrics.state_hash = 0U;
    // Reassign parcel IDs while preserving every building-to-parcel link.
    // Development above can create more than the original single building.
    const auto first_parcel_id = reordered.parcels.front().id;
    const auto last_parcel_id = reordered.parcels.back().id;
    std::swap(reordered.parcels.front().id, reordered.parcels.back().id);
    for (auto& entity : reordered.buildings) {
        if (entity.parcel.id == first_parcel_id) entity.parcel.id = last_parcel_id;
        else if (entity.parcel.id == last_parcel_id) entity.parcel.id = first_parcel_id;
    }
    std::swap(reordered.buildings.front(), reordered.buildings.back());
    building::ParcelBuildingSystem reordered_restored(0U);
    CHECK(reordered_restored.restore_persistent_state(reordered, &error));
    // IDs remain valid but no longer correspond to vector offsets.
    // Compare both fast/fallback paths against the actual stored records.
    for (const auto* world : {&first, &sparse_restored, &reordered_restored}) {
        for (const auto& record : world->parcels()) {
            CHECK(world->find(building::ParcelReference{record.id, record.generation}) == &record);
            CHECK(world->find(building::ParcelReference{record.id, record.generation + 1U}) == nullptr);
        }
        for (const auto& record : world->buildings()) {
            CHECK(world->find(building::BuildingReference{record.id, record.generation}) == &record);
            CHECK(world->find(building::BuildingReference{record.id, record.generation + 1U}) == nullptr);
        }
    }
    CHECK(restored.demolish(building)); CHECK(restored.find(building) == nullptr); CHECK(restored.validate_invariants());
    auto corrupted = saved; corrupted.parcels.front().building.id = 999999U; CHECK(!restored.restore_persistent_state(corrupted, &error));
    building::ParcelBuildingSystem excluded(1U); std::vector<building::ParcelFormationInput> excluded_input(1U); excluded_input[0] = {1U, 1.0, 1U, 0.9, 1.0, building::BuildingUse::Residential, 1.0};
    CHECK(excluded.rebuild_dirty(excluded_input) == 1U); CHECK(excluded.parcels().empty());

    // Gameplay infrastructure and fixture generation share this exact parcel
    // occupancy geometry. A real BuildingEntity blocks a road/rail corridor;
    // a vacant or demolished parcel does not reserve the ground forever.
    const building::ParcelFootprint occupied_footprint{20.0, 30.0, 10.0, 12.0, 0.35};
    CHECK(building::parcel_footprints_overlap(occupied_footprint,
        {20.5, 30.0, 2.0, 2.0, 0.0}));
    CHECK(!building::parcel_footprints_overlap(occupied_footprint,
        {40.0, 30.0, 2.0, 2.0, 0.0}));
    CHECK(building::parcel_footprint_intersects_segment(occupied_footprint,
        5.0, 30.0, 35.0, 30.0, 1.0));
    CHECK(!building::parcel_footprint_intersects_segment(occupied_footprint,
        5.0, 50.0, 35.0, 50.0, 1.0));

    building::ParcelBuildingSystem occupancy(1U);
    std::vector<building::ParcelFormationInput> occupancy_formation(1U);
    occupancy_formation[0].use_explicit_candidates = true;
    occupancy_formation[0].candidates.push_back({occupied_footprint, 1U,
        building::BuildingUse::Residential, 1U, 1.0, 1.0, 0.0});
    CHECK(occupancy.rebuild_dirty(occupancy_formation) == 1U);
    CHECK(occupancy.parcels().size() == 1U);
    const std::array<std::array<double, 2U>, 2U> occupied_corridor{{
        {5.0, 30.0}, {35.0, 30.0}}};
    CHECK(!occupancy.occupied_corridor_intersects(occupied_corridor, 1.0));

    // The visible building/plinth can be substantially smaller than its lot.
    // Interactive infrastructure collision uses this fitted envelope so a
    // street may connect along the frontage without requiring Anarchy.
    const building::ParcelFootprint large_lot{0.0, 0.0, 18.0, 10.0, 0.0};
    const auto fitted = building::fitted_building_occupancy_footprint(
        large_lot, 6.0, 5.0, 1.0);
    CHECK(std::abs(fitted.width - 6.0) < 1.0e-9);
    CHECK(std::abs(fitted.depth - 5.0) < 1.0e-9);
    const std::array frontage_connection{
        std::array<double, 2U>{-9.0, 4.7},
        std::array<double, 2U>{9.0, 4.7}};
    CHECK(building::parcel_footprint_intersects_polyline(
        large_lot, frontage_connection, 0.25));
    CHECK(!building::parcel_footprint_intersects_polyline(
        fitted, frontage_connection, 0.25));
    building::BuildingEntity occupancy_building{};
    occupancy_building.asset_id = 7U;
    occupancy_building.floor_count = 2U;
    occupancy_building.floor_area = 180.0;
    occupancy_building.lifecycle = building::BuildingLifecycleState::Active;
    const auto occupied_parcel = occupancy.parcels().front();
    const auto occupancy_reference = occupancy.create_building(
        {occupied_parcel.id, occupied_parcel.generation}, occupancy_building);
    CHECK(occupancy_reference.id != 0U);
    CHECK(occupancy.occupied_corridor_intersects(occupied_corridor, 1.0));
    CHECK(occupancy.occupied_footprint_intersects(
        {20.0, 30.0, 3.0, 3.0, 0.0}));
    CHECK(occupancy.demolish(occupancy_reference));
    CHECK(!occupancy.occupied_corridor_intersects(occupied_corridor, 1.0));

    // Bulk fixture creation must be state-identical to ordinary sequential
    // creation while avoiding a whole-city metric refresh per building.
    std::vector<building::ParcelFormationInput> bulk_formation(1U);
    bulk_formation[0].use_explicit_candidates = true;
    for (std::uint32_t index = 0U; index < 3U; ++index) {
        bulk_formation[0].candidates.push_back({
            {10.0 + static_cast<double>(index) * 16.0, 8.0, 8.0, 10.0, 0.0},
            10U + index, building::BuildingUse::Residential, 1U, 1.0, 1.0, 0.0});
    }
    building::ParcelBuildingSystem sequential(1U), batched(1U);
    CHECK(sequential.rebuild_dirty(bulk_formation) == 1U);
    CHECK(batched.rebuild_dirty(bulk_formation) == 1U);
    std::vector<building::BuildingCreationRequest> requests;
    for (const auto& bulk_parcel : batched.parcels()) {
        building::BuildingEntity bulk_building{};
        bulk_building.asset_id = 1U;
        bulk_building.floor_count = 3U;
        bulk_building.floor_area = 240.0;
        bulk_building.lifecycle = building::BuildingLifecycleState::Active;
        requests.push_back({{bulk_parcel.id, bulk_parcel.generation}, bulk_building});
    }
    for (const auto& request : requests)
        CHECK(sequential.create_building(request.parcel, request.prototype).id != 0U);
    const auto bulk_results = batched.create_buildings(requests);
    CHECK(bulk_results.size() == requests.size());
    CHECK(std::all_of(bulk_results.begin(), bulk_results.end(),
        [](const auto reference) { return reference.id != 0U; }));
    CHECK(batched.metrics().state_hash == sequential.metrics().state_hash);
    CHECK(batched.validate_invariants());
}

// Undoing a demolition revives that building alone, including on the vacant
// lot a zoning refresh re-formed; neighbours keep their later changes.
void demolition_revival_tests() {
    using namespace metroplex;
    std::vector<building::ParcelFormationInput> formation(1U);
    formation[0].use_explicit_candidates = true;
    for (std::uint32_t index = 0U; index < 3U; ++index) {
        formation[0].candidates.push_back({
            {10.0 + static_cast<double>(index) * 16.0, 8.0, 8.0, 10.0, 0.0},
            10U + index, building::BuildingUse::Residential, 1U, 1.0, 1.0, 0.0});
    }
    building::ParcelBuildingConfig config;
    config.minimum_area = 40.0;
    config.minimum_frontage = 4.0;
    config.maximum_frontage = 18.0;
    building::ParcelBuildingSystem city(1U, config);
    CHECK(city.rebuild_dirty(formation) == 1U);
    building::BuildingEntity prototype{};
    prototype.asset_id = 1U;
    prototype.floor_count = 3U;
    prototype.floor_area = 240.0;
    prototype.lifecycle = building::BuildingLifecycleState::Active;
    std::vector<building::BuildingReference> homes;
    for (const auto& parcel : city.parcels())
        homes.push_back(city.create_building({parcel.id, parcel.generation}, prototype));
    CHECK(homes.size() == 3U && std::all_of(homes.begin(), homes.end(),
        [](const auto reference) { return reference.id != 0U; }));
    if (homes.size() != 3U || homes[0].id == 0U || homes[1].id == 0U) return;

    const auto demolition = city.demolition_record(homes[0]);
    CHECK(demolition.has_value());
    if (!demolition) return;
    CHECK(city.demolish(homes[0]));
    CHECK(city.mark_chunk_dirty(0U) && city.rebuild_dirty(formation) == 1U);
    CHECK(std::none_of(city.parcels().begin(), city.parcels().end(),
        [&](const auto& parcel) { return parcel.id == demolition->parcel.id; }));
    CHECK(city.damage(homes[1], 0.25));
    const auto later_condition = city.find(homes[1])->condition;

    CHECK(city.restore_demolished(*demolition));
    const auto* revived = std::as_const(city).find(homes[0]);
    CHECK(revived != nullptr && revived->lifecycle == building::BuildingLifecycleState::Active &&
        revived->floor_area == demolition->building.floor_area);
    if (revived == nullptr) return;
    const auto* revived_lot = std::as_const(city).find(revived->parcel);
    CHECK(revived_lot != nullptr && revived_lot->building.id == homes[0].id);
    CHECK(std::as_const(city).find(homes[1])->condition == later_condition);
    CHECK(city.validate_invariants());
    CHECK(!city.restore_demolished(*demolition));

    // Redo, then build over the lot: the old building can no longer return.
    CHECK(city.demolish(homes[0]));
    const auto lot = std::find_if(city.parcels().begin(), city.parcels().end(),
        [](const auto& parcel) { return parcel.building.id == 0U; });
    CHECK(lot != city.parcels().end());
    if (lot == city.parcels().end()) return;
    CHECK(city.create_building({lot->id, lot->generation}, prototype).id != 0U);
    CHECK(!city.restore_demolished(*demolition));
    CHECK(city.validate_invariants());
}

void local_zoned_parcel_invalidation_tests() {
    using namespace metroplex;
    constexpr std::uint32_t chunk_count = 192U;
    building::ParcelBuildingConfig config;
    config.minimum_area = 40.0;
    config.minimum_frontage = 4.0;
    config.maximum_frontage = 18.0;
    std::vector<building::ParcelFormationInput> formation(chunk_count);
    for (std::uint32_t chunk = 0U; chunk < chunk_count; ++chunk) {
        auto& input = formation[chunk];
        input.use_explicit_candidates = true;
        building::ParcelFormationInput::Candidate candidate;
        candidate.footprint = {128.0 * chunk + 32.0, 32.0, 8.0, 10.0, 0.0};
        candidate.road_id = chunk + 1U;
        input.candidates.push_back(candidate);
    }
    building::ParcelBuildingSystem buildings(chunk_count, config);
    CHECK(buildings.rebuild_dirty(formation, chunk_count) == chunk_count);
    CHECK(buildings.parcels().size() == chunk_count);
    const auto original = buildings.capture_persistent_state();
    const auto initial_hash = buildings.metrics().state_hash;
    CHECK(building::rebuild_changed_zoned_parcels(buildings, formation, formation) == 0U);
    CHECK(buildings.metrics().state_hash == initial_hash);

    // Preserve all authoritative values when comparing against the full path;
    // only regenerated vacant IDs differ intentionally in that reference.
    const auto parcel_values = [](const building::ParcelRecord& parcel) {
        return std::tie(parcel.generation, parcel.chunk_index, parcel.municipality,
            parcel.footprint.center_x, parcel.footprint.center_z, parcel.footprint.width,
            parcel.footprint.depth, parcel.footprint.rotation, parcel.area,
            parcel.road_access, parcel.road_id, parcel.land_use, parcel.development_state,
            parcel.building.id, parcel.building.generation, parcel.development_pressure,
            parcel.terrain_suitability, parcel.water_exclusion, parcel.maximum_density);
    };
    const auto compare_full_rebuild = [&](const auto& next) {
        auto reference = buildings;
        for (std::uint32_t chunk = 0U; chunk < chunk_count; ++chunk)
            CHECK(reference.mark_chunk_dirty(chunk));
        CHECK(reference.rebuild_dirty(next, chunk_count) == chunk_count);
        CHECK(building::rebuild_changed_zoned_parcels(buildings, formation, next) == 1U);
        for (std::uint32_t chunk = 0U; chunk < chunk_count; ++chunk) {
            const auto actual = buildings.parcels_for_chunk(chunk);
            const auto expected = reference.parcels_for_chunk(chunk);
            CHECK(actual.size() == expected.size());
            for (std::size_t index = 0U; index < std::min(actual.size(), expected.size()); ++index)
                CHECK(parcel_values(actual[index]) == parcel_values(expected[index]));
            if (building::same_parcel_formation(formation[chunk], next[chunk])) {
                const auto before = std::find_if(original.parcels.begin(), original.parcels.end(),
                    [chunk](const auto& parcel) { return parcel.chunk_index == chunk; });
                // Only chunks never edited in this scenario retain initial IDs.
                if (chunk != 73U && chunk != 120U && before != original.parcels.end()) {
                    CHECK(actual.size() == 1U);
                    if (!actual.empty()) CHECK(actual.front().id == before->id);
                }
            }
        }
        CHECK(buildings.validate_invariants());
    };
    auto changed = formation;
    changed[73U].candidates.front().footprint.rotation = .4;
    changed[73U].candidates.front().footprint.width = 10.0;
    compare_full_rebuild(changed);
    formation = changed;
    changed[73U].candidates.front().maximum_density = building::DevelopmentDensity::Low;
    compare_full_rebuild(changed);
    formation = changed;
    changed[120U].candidates.clear();
    compare_full_rebuild(changed);
    formation = changed;
    const auto final_hash = buildings.metrics().state_hash;
    CHECK(building::rebuild_changed_zoned_parcels(buildings, formation, formation) == 0U);
    CHECK(buildings.metrics().state_hash == final_hash);

    // The first edit in an authored city compares against its zoning layer,
    // not against the unrelated 192-chunk fixture formation.
    building::ParcelBuildingSystem fixture(chunk_count, config);
    CHECK(fixture.restore_persistent_state(original));
    std::vector<building::ParcelFormationInput> empty_zoning(chunk_count);
    for (auto& input : empty_zoning) input.use_explicit_candidates = true;
    auto first_paint = empty_zoning;
    first_paint[73U] = formation[73U];
    CHECK(building::rebuild_changed_zoned_parcels(fixture, empty_zoning, first_paint) == 1U);
    for (const auto& parcel : fixture.parcels()) if (parcel.chunk_index != 73U)
        CHECK(parcel.id == original.parcels[parcel.chunk_index].id);

    // Real frontage outside the aggregate strip is remapped to its nearest
    // chunk, even though zoning-policy overlap reports zero affected chunks.
    world::ChunkWorld world({0U, chunk_count, 0x10CA1U});
    land_use::ZoningSystem zoning(world);
    transport::RoadNetworkSource roads;
    CHECK(roads.add_node({1U, {-300.0, -220.0}, {}}));
    CHECK(roads.add_node({2U, {-252.0, -220.0}, {}}));
    CHECK(roads.add_segment({1U, 1U, 2U, transport::RoadProfile::Local,
        transport::RoadDirectionality::TwoWay, 128.0, 1.0, {}}));
    const auto cells = land_use::build_roadside_zoning_grid(roads, -276.0, -220.0,
        {.cell_size = 1.0, .frontage_depth = 4.0, .query_radius = 30.0, .maximum_cells = 4096U});
    CHECK(!cells.empty());
    const auto empty = building::build_zoned_parcel_formation(world, zoning, roads);
    building::ParcelBuildingSystem remapped(chunk_count, config);
    CHECK(remapped.rebuild_dirty(empty, chunk_count) == chunk_count);
    zoning.clear_dirty();
    CHECK(!zoning.paint_rectangles(cells, land_use::ZoningDesignationType::Residential, 1).empty());
    CHECK(zoning.last_edit_metrics().affected_chunks == 0U);
    building::ZonedParcelBridgeCache cache;
    const auto cached = building::build_zoned_parcel_formation(world, zoning, roads, {}, nullptr, &cache);
    const auto uncached = building::build_zoned_parcel_formation(world, zoning, roads);
    for (std::size_t chunk = 0U; chunk < cached.size(); ++chunk)
        CHECK(building::same_parcel_formation(cached[chunk], uncached[chunk]));
    CHECK(building::rebuild_changed_zoned_parcels(remapped, empty, cached) == 1U);
    CHECK(!remapped.parcels().empty());
    if (!remapped.parcels().empty()) CHECK(!zoning.dirty(remapped.parcels().front().chunk_index));
    CHECK(building::rebuild_changed_zoned_parcels(remapped, cached, empty) == 1U);
    CHECK(remapped.parcels().empty());
}

void geographic_district_parcel_tests() {
    using namespace metroplex;
    const std::array<world::ChunkCoord, 3> districts{{{-5, -2}, {0, 0}, {4, 0}}};
    world::ChunkWorld world({0U, 3U, 0xD157A1C7U}, districts);
    land_use::ZoningSystem zoning(world, {.chunk_world_size = 4'096.0});
    transport::RoadNetworkSource roads;
    CHECK(roads.add_node({1U, {1'980.0, 20.0}, {}}));
    CHECK(roads.add_node({2U, {2'020.0, 20.0}, {}}));
    CHECK(roads.add_segment({1U, 1U, 2U, transport::RoadProfile::Local,
        transport::RoadDirectionality::TwoWay, 128.0, 1.0, {}}));
    CHECK(roads.add_node({3U, {19'980.0, 20.0}, {}}));
    CHECK(roads.add_node({4U, {20'020.0, 20.0}, {}}));
    CHECK(roads.add_segment({2U, 3U, 4U, transport::RoadProfile::Local,
        transport::RoadDirectionality::TwoWay, 128.0, 1.0, {}}));
    CHECK(roads.add_node({5U, {-20'020.0, -8'000.0}, {}}));
    CHECK(roads.add_node({6U, {-19'980.0, -8'000.0}, {}}));
    CHECK(roads.add_segment({3U, 5U, 6U, transport::RoadProfile::Local,
        transport::RoadDirectionality::TwoWay, 128.0, 1.0, {}}));
    for (const auto site : {std::pair{-20'000.0, -8'000.0},
            std::pair{2'000.0, 20.0}, std::pair{20'000.0, 20.0}}) {
        const auto cells = land_use::build_roadside_zoning_grid(roads, site.first, site.second,
            {.cell_size = 1.0, .frontage_depth = 4.0, .query_radius = 30.0,
                .maximum_cells = 4'096U});
        CHECK(!cells.empty());
        CHECK(!zoning.paint_rectangles(cells,
            land_use::ZoningDesignationType::Residential, 1).empty());
    }
    const auto formation = building::build_zoned_parcel_formation(world, zoning, roads,
        {.chunk_world_size = 4'096.0});
    CHECK(formation.size() == 3U);
    CHECK(!formation[0].candidates.empty());
    CHECK(!formation[1].candidates.empty());
    CHECK(!formation[2].candidates.empty());
    CHECK(world.find_nearest_world_chunk(2'000.0, 20.0, 4'096.0) !=
        world.find_nearest_world_chunk(20'000.0, 20.0, 4'096.0));
    CHECK(world.find_nearest_world_chunk(-20'000.0, -8'000.0, 4'096.0) ==
        world.find(districts[0]));

    world::ChunkWorld restored({0U, 3U, 0xD157A1C7U});
    CHECK(restored.restore_persistent_state(world.capture_persistent_state()));
    CHECK(restored.chunks()[0].coord() == districts[0]);
    CHECK(restored.chunks()[1].coord() == districts[1]);
    CHECK(restored.chunks()[2].coord() == districts[2]);
}

void player_growable_bridge_scenario_tests() {
    using namespace metroplex;
    world::ChunkWorld world({0U, 4U, 0xB81D63U});
    transport::RoadNetworkSource roads;
    CHECK(roads.add_node({1U, {10.0, 20.0}, {}}));
    CHECK(roads.add_node({2U, {58.0, 20.0}, {}}));
    CHECK(roads.add_segment({1U, 1U, 2U, transport::RoadProfile::Local,
        transport::RoadDirectionality::TwoWay, 128.0, 1.0, {}}));
    land_use::ZoningSystem zoning(world, {.chunk_world_size = 128.0});
    const auto cells = land_use::build_roadside_zoning_grid(roads, 34.0, 20.0,
        {.cell_size = 1.0, .frontage_depth = 4.0, .query_radius = 30.0,
            .maximum_cells = 4096U});
    CHECK(!cells.empty());
    const auto zoning_ids = zoning.create_rectangles(cells,
        land_use::ZoningDesignationType::Residential, 1);
    CHECK(zoning_ids.size() == cells.size());
    building::ZonedParcelBridgeMetrics bridge_metrics{};
    auto formation = building::build_zoned_parcel_formation(world, zoning, roads,
        {.chunk_world_size = 128.0, .frontage_cell_size = 1.0,
            .minimum_frontage = 4.0, .maximum_frontage = 8.0,
            .parcel_depth = 10.0}, &bridge_metrics);
    CHECK(bridge_metrics.zoning_cells == cells.size());
    CHECK(bridge_metrics.frontage_cells > 0U);
    CHECK(bridge_metrics.formed_parcels >= 2U);
    {
        building::ZonedParcelBridgeCache cache;
        building::ZonedParcelBridgeMetrics metrics;
        auto cached_roads = roads;
        land_use::ZoningSystem cached_zoning(world);
        CHECK(cached_zoning.restore_persistent_state(zoning.capture_persistent_state()));
        const auto compare_reference = [&](building::ZonedParcelBridgeConfig config = {}) {
            const auto cached = building::build_zoned_parcel_formation(world, cached_zoning, cached_roads, config, &metrics, &cache);
            const auto reference = building::build_zoned_parcel_formation(world, cached_zoning, cached_roads, config);
            CHECK(cached.size() == reference.size());
            for (std::size_t chunk = 0; chunk < cached.size(); ++chunk) {
                CHECK(cached[chunk].candidates.size() == reference[chunk].candidates.size());
                for (std::size_t i = 0; i < std::min(cached[chunk].candidates.size(), reference[chunk].candidates.size()); ++i) {
                    const auto& a = cached[chunk].candidates[i]; const auto& b = reference[chunk].candidates[i];
                    CHECK(a.footprint.center_x == b.footprint.center_x && a.footprint.center_z == b.footprint.center_z);
                    CHECK(a.footprint.width == b.footprint.width && a.footprint.depth == b.footprint.depth && a.footprint.rotation == b.footprint.rotation);
                    CHECK(a.road_id == b.road_id && a.land_use == b.land_use && a.maximum_density == b.maximum_density);
                    CHECK(a.terrain_suitability == b.terrain_suitability && a.water_exclusion == b.water_exclusion);
                }
            }
        };
        compare_reference();
        CHECK(metrics.road_queries == cells.size());
        compare_reference();
        CHECK(metrics.road_queries == 0 && metrics.road_cache_hits == cells.size());
        CHECK(!cached_zoning.paint_rectangles(cells, land_use::ZoningDesignationType::Commercial, 3).empty());
        compare_reference();
        CHECK(metrics.road_queries == 0);
        CHECK(cached_roads.add_node({99, {500,500}, {}}));
        compare_reference();
        CHECK(metrics.road_queries == cells.size());
        compare_reference({.road_search_radius = 8});
        CHECK(metrics.road_queries == cells.size());
        CHECK(cached_zoning.remove(zoning_ids.front()));
        compare_reference({.road_search_radius = 8});
        CHECK(cache.entries.size() == cells.size()-1);
    }
    for (const auto& chunk : formation) {
        for (const auto& candidate : chunk.candidates) {
            const auto front_x = -std::sin(candidate.footprint.rotation);
            const auto front_z = std::cos(candidate.footprint.rotation);
            const auto to_road_z = 20.0 - candidate.footprint.center_z;
            CHECK(candidate.maximum_density == building::DevelopmentDensity::Low);
            CHECK(front_z * to_road_z > 0.0);
            CHECK(std::abs(front_x) < 1.0e-9);
        }
    }
    // Density controls frontage aggregation. Low-density zoning stays on the
    // established <=8 m lots, while high-density zoning may assemble adjacent
    // cells into fewer, wider sites for podium/tower massing.
    land_use::ZoningSystem high_density_zoning(world, {.chunk_world_size = 128.0});
    CHECK(!high_density_zoning.create_rectangles(cells,
        land_use::ZoningDesignationType::Residential, 3).empty());
    building::ZonedParcelBridgeMetrics high_density_metrics{};
    const auto high_density_formation = building::build_zoned_parcel_formation(
        world, high_density_zoning, roads,
        {.chunk_world_size = 128.0, .frontage_cell_size = 1.0,
            .minimum_frontage = 4.0, .maximum_frontage = 18.0,
            .low_density_maximum_frontage = 8.0,
            .medium_density_maximum_frontage = 12.0,
            .parcel_depth = 10.0}, &high_density_metrics);
    CHECK(high_density_metrics.formed_parcels < bridge_metrics.formed_parcels);
    bool saw_assembled_high_density_lot = false;
    for (const auto& chunk : high_density_formation) {
        for (const auto& candidate : chunk.candidates) {
            CHECK(candidate.footprint.width >= 4.0 &&
                candidate.footprint.width <= 18.0);
            CHECK(candidate.maximum_density == building::DevelopmentDensity::High);
            saw_assembled_high_density_lot = saw_assembled_high_density_lot ||
                candidate.footprint.width > 8.0;
        }
    }
    CHECK(saw_assembled_high_density_lot);

    // Deeper high-rise sites are opt-in and require paint over the complete
    // footprint. A narrow painted frontage retains legacy 10 m parcels.
    const building::ZonedParcelBridgeConfig deep_config{
        .chunk_world_size = 128.0, .frontage_cell_size = 1.0,
        .minimum_frontage = 4.0, .maximum_frontage = 36.0,
        .low_density_maximum_frontage = 8.0,
        .medium_density_maximum_frontage = 12.0,
        .parcel_depth = 10.0, .high_density_maximum_depth = 28.0};
    const auto narrow_formation = building::build_zoned_parcel_formation(
        world, high_density_zoning, roads, deep_config);
    for (const auto& chunk : narrow_formation)
        for (const auto& candidate : chunk.candidates)
            CHECK(candidate.footprint.depth == 10.0);

    auto broad_zoning = high_density_zoning;
    const double local_half_width = transport::road_corridor_type(
        transport::RoadProfile::Local).total_width * 0.5;
    CHECK(broad_zoning.create_rectangle({10.0, 20.0 + local_half_width,
        58.0, 20.0 + local_half_width + 30.0},
        land_use::ZoningDesignationType::Residential, 3) != 0U);
    const auto broad_unholed_zoning = broad_zoning;
    const auto broad_formation = building::build_zoned_parcel_formation(
        world, broad_zoning, roads, deep_config);
    const building::ParcelFormationInput::Candidate* deep_site = nullptr;
    for (const auto& chunk : broad_formation)
        for (const auto& candidate : chunk.candidates)
            if (candidate.footprint.depth >= 24.0 &&
                candidate.footprint.center_z > 20.0)
                deep_site = &candidate;
    CHECK(deep_site != nullptr);
    if (deep_site != nullptr) {
        CHECK(deep_site->footprint.width >= 24.0);
        building::ZonedParcelBridgeCache deep_cache;
        const auto cached_broad = building::build_zoned_parcel_formation(
            world, broad_zoning, roads, deep_config, nullptr, &deep_cache);
        for (std::size_t chunk = 0U; chunk < broad_formation.size(); ++chunk)
            CHECK(building::same_parcel_formation(
                broad_formation[chunk], cached_broad[chunk]));

        // A high-priority unbuildable metre at the rear invalidates any site
        // that covers it, while the street frontage can still form a shallow lot.
        const auto hole_x = deep_site->footprint.center_x;
        const auto hole_z = deep_site->footprint.center_z;
        CHECK(broad_zoning.create_rectangle({hole_x - 0.5, hole_z - 0.5,
            hole_x + 0.5, hole_z + 0.5},
            land_use::ZoningDesignationType::NoDevelopment, 4) != 0U);
        const auto holed_formation = building::build_zoned_parcel_formation(
            world, broad_zoning, roads, deep_config, nullptr, &deep_cache);
        const auto holed_reference = building::build_zoned_parcel_formation(
            world, broad_zoning, roads, deep_config);
        bool saw_holed_frontage = false;
        for (std::size_t chunk = 0U; chunk < holed_formation.size(); ++chunk) {
            CHECK(building::same_parcel_formation(
                holed_formation[chunk], holed_reference[chunk]));
            for (const auto& candidate : holed_formation[chunk].candidates)
                if (candidate.road_id == deep_site->road_id &&
                    std::abs(candidate.footprint.center_x - hole_x) < 1.0 &&
                    candidate.footprint.center_z > 20.0) {
                    saw_holed_frontage = true;
                    CHECK(candidate.footprint.depth < 24.0);
                }
        }
        CHECK(saw_holed_frontage);

        auto crossed_roads = roads;
        const double cross_z = 20.0 + local_half_width + 18.0;
        CHECK(crossed_roads.add_node({3U, {8.0, cross_z}, {}}));
        CHECK(crossed_roads.add_node({4U, {60.0, cross_z}, {}}));
        CHECK(crossed_roads.add_segment({2U, 3U, 4U,
            transport::RoadProfile::Local,
            transport::RoadDirectionality::TwoWay, 128.0, 1.0, {}}));
        const auto crossed_formation = building::build_zoned_parcel_formation(
            world, broad_unholed_zoning, crossed_roads, deep_config);
        bool saw_original_frontage = false;
        for (const auto& chunk : crossed_formation)
            for (const auto& candidate : chunk.candidates)
                if (candidate.road_id == 1U && candidate.footprint.center_z > 20.0) {
                    saw_original_frontage = true;
                    CHECK(candidate.footprint.depth < 18.0);
                    CHECK(!building::parcel_footprint_intersects_segment(
                        candidate.footprint, 8.0, cross_z, 60.0, cross_z,
                        local_half_width + 0.05));
                }
        CHECK(saw_original_frontage);
    }

    terrain::TerrainConfig rail_reservation_terrain_config{};
    rail_reservation_terrain_config.fixture = terrain::TerrainFixture::Flat;
    rail_reservation_terrain_config.water_level = -100.0;
    rail_reservation_terrain_config.sample_spacing = 1.0;
    terrain::TerrainHeightfield rail_reservation_terrain(
        rail_reservation_terrain_config);
    rail_reservation_terrain.update_residency(34.0, 20.0, 2U);
    rail::RailNetwork parcel_exclusion_rail;
    CHECK(parcel_exclusion_rail.build_track(
        {34.0, 0.0, 34.0, 40.0}, rail_reservation_terrain).success());
    rail::RailNetwork rear_rail;
    const double rear_rail_z = 20.0 + local_half_width + 18.0;
    CHECK(rear_rail.build_track({8.0, rear_rail_z, 60.0, rear_rail_z},
        rail_reservation_terrain).success());
    auto rail_deep_config = deep_config;
    rail_deep_config.rail = &rear_rail;
    const auto rail_bounded_formation = building::build_zoned_parcel_formation(
        world, broad_unholed_zoning, roads, rail_deep_config);
    bool saw_rail_bounded_frontage = false;
    for (const auto& chunk : rail_bounded_formation)
        for (const auto& candidate : chunk.candidates)
            if (candidate.road_id == 1U && candidate.footprint.center_z > 20.0) {
                saw_rail_bounded_frontage = true;
                CHECK(candidate.footprint.depth < 18.0);
                CHECK(!building::parcel_footprint_intersects_segment(
                    candidate.footprint, 8.0, rear_rail_z,
                    60.0, rear_rail_z, 1.70));
            }
    CHECK(saw_rail_bounded_frontage);
    building::ZonedParcelBridgeMetrics rail_exclusion_metrics{};
    const auto rail_excluded_formation = building::build_zoned_parcel_formation(
        world, zoning, roads, {.rail = &parcel_exclusion_rail},
        &rail_exclusion_metrics);
    CHECK(rail_exclusion_metrics.rail_blocked_parcels > 0U);
    std::size_t rail_excluded_parcels = 0U;
    for (const auto& chunk : rail_excluded_formation) {
        rail_excluded_parcels += chunk.candidates.size();
        for (const auto& candidate : chunk.candidates) {
            CHECK(!building::parcel_footprint_intersects_segment(
                candidate.footprint, 34.0, 0.0, 34.0, 40.0, 1.70));
        }
    }
    CHECK(rail_excluded_parcels < bridge_metrics.formed_parcels);

    // Formation must observe rail removal and restored history, rather than
    // retaining endpoints from the preceding call.
    const auto recorded_rail = parcel_exclusion_rail.capture_persistent_state();
    const auto removed_edge = parcel_exclusion_rail.edges().front().id;
    CHECK(parcel_exclusion_rail.remove_edge(removed_edge));
    building::ZonedParcelBridgeMetrics removed_metrics{};
    const auto removed_formation = building::build_zoned_parcel_formation(
        world, zoning, roads, {.rail = &parcel_exclusion_rail}, &removed_metrics);
    CHECK(removed_metrics.rail_blocked_parcels == 0U);
    CHECK(parcel_exclusion_rail.restore_persistent_state(recorded_rail));
    building::ZonedParcelBridgeMetrics restored_metrics{};
    const auto restored_formation = building::build_zoned_parcel_formation(
        world, zoning, roads, {.rail = &parcel_exclusion_rail}, &restored_metrics);
    CHECK(restored_metrics.rail_blocked_parcels == rail_exclusion_metrics.rail_blocked_parcels);
    CHECK(restored_formation.size() == rail_excluded_formation.size());
    for (std::size_t chunk = 0; chunk < restored_formation.size(); ++chunk)
        CHECK(building::same_parcel_formation(
            restored_formation[chunk], rail_excluded_formation[chunk]));
    CHECK(removed_formation.size() == formation.size());
    for (std::size_t chunk = 0; chunk < removed_formation.size(); ++chunk)
        CHECK(building::same_parcel_formation(removed_formation[chunk], formation[chunk]));

    building::ParcelBuildingConfig legacy_frontage_config{};
    legacy_frontage_config.maximum_frontage = 8.0;
    building::ParcelBuildingSystem legacy_frontage_system(
        world.chunks().size(), legacy_frontage_config);
    auto upgraded_frontage_config = legacy_frontage_config;
    upgraded_frontage_config.maximum_frontage = 18.0;
    building::ParcelBuildingSystem upgraded_frontage_system(
        world.chunks().size(), upgraded_frontage_config);
    CHECK(upgraded_frontage_system.restore_persistent_state(
        legacy_frontage_system.capture_persistent_state()));
    CHECK(upgraded_frontage_system.config().maximum_frontage == 18.0);
    // The playable terrain extends beyond the compact aggregate chunk strip.
    // A road and zone there must still form parcels through the nearest chunk.
    transport::RoadNetworkSource off_world_roads;
    CHECK(off_world_roads.add_node({11U, {-300.0, -220.0}, {}}));
    CHECK(off_world_roads.add_node({12U, {-252.0, -220.0}, {}}));
    CHECK(off_world_roads.add_segment({11U, 11U, 12U, transport::RoadProfile::Local,
        transport::RoadDirectionality::TwoWay, 128.0, 1.0, {}}));
    land_use::ZoningSystem off_world_zoning(world, {.chunk_world_size = 128.0});
    const auto off_world_cells = land_use::build_roadside_zoning_grid(off_world_roads,
        -276.0, -220.0, {.cell_size = 1.0, .frontage_depth = 4.0,
            .query_radius = 30.0, .maximum_cells = 4096U});
    CHECK(!off_world_cells.empty());
    CHECK(!off_world_zoning.create_rectangles(off_world_cells,
        land_use::ZoningDesignationType::Residential, 1).empty());
    CHECK(!building::build_zoned_parcel_formation(world, off_world_zoning,
        off_world_roads).empty());
    building::ParcelBuildingConfig config{};
    config.minimum_area = 40.0;
    config.minimum_frontage = 4.0;
    config.maximum_frontage = 8.0;
    config.usable_depth = 10.0;
    config.update_period = 1U;
    config.maximum_parcel_evaluations = 64U;
    config.maximum_building_evaluations = 64U;
    // This scenario tests formation and lifecycle semantics rather than the
    // product's real-time presentation cadence.
    config.construction_duration_low = 32U;
    config.construction_duration_medium = 64U;
    config.construction_duration_high = 96U;
    building::ParcelBuildingSystem buildings(world.chunks().size(), config);
    assets::GrowableBuildingCatalog catalog;
    catalog.reset_to_builtins(assets::BuiltinBuildingRevisions::Current, assets::GeneratedBuildingMode::Off);
    CHECK(catalog.size() == 94U);

    // Older saves may contain the same rectangular parcel facing 180 degrees
    // away from its road. Rebuilding must migrate the occupied parcel in place,
    // not retain the old one and add a duplicate over it.
    auto legacy_formation = formation;
    constexpr double pi = 3.14159265358979323846;
    for (auto& chunk : legacy_formation)
        for (auto& candidate : chunk.candidates)
            candidate.footprint.rotation += pi;
    building::ParcelBuildingSystem migration_buildings(world.chunks().size(), config);
    CHECK(migration_buildings.rebuild_dirty(legacy_formation,
        static_cast<std::uint32_t>(legacy_formation.size())) == legacy_formation.size());
    CHECK(!migration_buildings.parcels().empty());
    const auto legacy_parcel = migration_buildings.parcels().front();
    building::BuildingEntity legacy_building{};
    legacy_building.asset_id = 1U;
    legacy_building.floor_count = 1U;
    legacy_building.floor_area = 80.0;
    legacy_building.lifecycle = building::BuildingLifecycleState::Active;
    CHECK(migration_buildings.create_building(
        {legacy_parcel.id, legacy_parcel.generation}, legacy_building).id != 0U);
    for (std::uint32_t chunk = 0U; chunk < migration_buildings.chunk_count(); ++chunk)
        CHECK(migration_buildings.mark_chunk_dirty(chunk));
    CHECK(migration_buildings.rebuild_dirty(formation,
        static_cast<std::uint32_t>(formation.size())) == formation.size());
    CHECK(migration_buildings.parcels().size() == bridge_metrics.formed_parcels);
    const auto migrated = std::find_if(migration_buildings.parcels().begin(),
        migration_buildings.parcels().end(), [](const auto& parcel) {
            return parcel.building.id != 0U;
        });
    CHECK(migrated != migration_buildings.parcels().end());
    if (migrated != migration_buildings.parcels().end()) {
        const auto front_z = std::cos(migrated->footprint.rotation);
        CHECK(front_z * (20.0 - migrated->footprint.center_z) > 0.0);
    }

    // Re-parcelling an established low-density street as high density must not
    // add a newly assembled vacant lot on top of occupied legacy parcels.
    auto aggregation_config = config;
    aggregation_config.maximum_frontage = 18.0;
    building::ParcelBuildingSystem aggregation_buildings(
        world.chunks().size(), aggregation_config);
    CHECK(aggregation_buildings.rebuild_dirty(formation,
        static_cast<std::uint32_t>(formation.size())) == formation.size());
    std::size_t seeded_buildings = 0U;
    for (const auto& parcel : aggregation_buildings.parcels()) {
        if (seeded_buildings >= 2U) break;
        building::BuildingEntity established{};
        established.asset_id = 1U;
        established.floor_count = 1U;
        established.floor_area = parcel.area;
        established.lifecycle = building::BuildingLifecycleState::Active;
        if (aggregation_buildings.create_building(
            {parcel.id, parcel.generation}, established).id != 0U)
            ++seeded_buildings;
    }
    CHECK(seeded_buildings == 2U);
    for (std::uint32_t chunk = 0U; chunk < aggregation_buildings.chunk_count(); ++chunk)
        CHECK(aggregation_buildings.mark_chunk_dirty(chunk));
    CHECK(aggregation_buildings.rebuild_dirty(high_density_formation,
        static_cast<std::uint32_t>(high_density_formation.size())) ==
        high_density_formation.size());
    for (const auto& vacant : aggregation_buildings.parcels()) {
        if (vacant.building.id != 0U) continue;
        for (const auto& occupied_parcel : aggregation_buildings.parcels()) {
            if (occupied_parcel.building.id == 0U) continue;
            const auto horizontal_overlap =
                std::abs(vacant.footprint.center_x - occupied_parcel.footprint.center_x) <
                (vacant.footprint.width + occupied_parcel.footprint.width) * 0.5 - 1.0e-5;
            const auto vertical_overlap =
                std::abs(vacant.footprint.center_z - occupied_parcel.footprint.center_z) <
                (vacant.footprint.depth + occupied_parcel.footprint.depth) * 0.5 - 1.0e-5;
            CHECK(!(horizontal_overlap && vertical_overlap));
        }
    }

    buildings.set_growable_asset_catalog(&catalog);
    CHECK(buildings.rebuild_dirty(formation,
        static_cast<std::uint32_t>(formation.size())) == formation.size());
    CHECK(buildings.metrics().parcel_count == bridge_metrics.formed_parcels);
    const auto parcel_center_offset =
        transport::road_corridor_type(transport::RoadProfile::Local).total_width * 0.5 +
        config.usable_depth * 0.5;
    for (const auto& parcel : buildings.parcels()) {
        CHECK(parcel.road_id == 1U);
        CHECK(parcel.land_use == building::BuildingUse::Residential);
        CHECK(parcel.footprint.width >= 4.0 && parcel.footprint.width <= 8.0);
        CHECK(std::abs(parcel.footprint.depth - 10.0) < 1.0e-9);
        CHECK(std::abs(parcel.footprint.center_z - (20.0 - parcel_center_offset)) < 0.25 ||
            std::abs(parcel.footprint.center_z - (20.0 + parcel_center_offset)) < 0.25);
    }
    // Exercise the same empty-city utility path as the product New Game flow.
    // A regression here previously surfaced in the zoning UI as a misleading
    // power/water/sewage hold even though the starter networks existed.
    water::WaterNetwork water_network;
    water::SewageNetwork sewage_network;
    power::PowerNetwork power_network;
    for (const auto& chunk : world.chunks()) {
        const auto node = water::chunk_utility_node_id(chunk.coord());
        CHECK(water_network.add_node({node, static_cast<double>(chunk.coord().x),
            static_cast<double>(chunk.coord().y)}));
        CHECK(sewage_network.add_node({node, static_cast<double>(chunk.coord().x),
            static_cast<double>(chunk.coord().y)}));
        CHECK(power_network.add_node({node, static_cast<double>(chunk.coord().x),
            static_cast<double>(chunk.coord().y)}));
    }
    CHECK(utilities::install_starter_utilities(world, water_network,
        sewage_network, power_network).installed);
    water::PopulationUtilityLoop utility_loop(world, water_network, sewage_network);
    power::PopulationPowerLoop power_loop(world, power_network);
    CHECK(utility_loop.update(0U, true));
    CHECK(power_loop.update(0U, true));
    CHECK(utility_loop.services().size() == world.chunks().size());
    CHECK(power_loop.services().size() == world.chunks().size());

    building::ParcelBuildingSystem bootstrap_buildings(world.chunks().size(), config);
    bootstrap_buildings.set_growable_asset_catalog(&catalog);
    CHECK(bootstrap_buildings.rebuild_dirty(formation,
        static_cast<std::uint32_t>(formation.size())) == formation.size());
    std::vector<building::ParcelDevelopmentInput> bootstrap_development(world.chunks().size());
    for (std::size_t index = 0U; index < bootstrap_development.size(); ++index) {
        auto& input = bootstrap_development[index];
        const auto& utility = utility_loop.services()[index];
        const auto power = power_loop.services()[index].service_ratio;
        input.land_value = 0.0;
        input.demand = {};
        input.utility_service = {power, utility.water_service_reliability,
            utility.sewage_service_reliability, 1.0, 1.0};
        input.utility_capacity = std::min({power, utility.water_service_reliability,
            utility.sewage_service_reliability});
        input.starter_bootstrap = true;
    }
    (void)bootstrap_buildings.tick(0U, bootstrap_development, true);
    CHECK(bootstrap_buildings.metrics().building_count == 1U);
    CHECK(bootstrap_buildings.metrics().buildings_under_construction == 1U);
    CHECK(bootstrap_buildings.metrics().rejected_reasons[static_cast<std::size_t>(
        building::DevelopmentRejectionReason::UtilityShortage)] == 0U);

    std::vector<building::ParcelDevelopmentInput> development(world.chunks().size());
    for (std::size_t index = 0U; index < development.size(); ++index) {
        auto& input = development[index];
        input.demand[0] = 1.0;
        // Competing citywide pressure must not make a specifically residential
        // parcel reject itself as a zoning mismatch.
        input.demand[1] = 1.0;
        input.land_value = 0.65;
        input.accessibility = 0.75;
        input.freight_accessibility = 0.75;
        const auto& utility = utility_loop.services()[index];
        const auto power = power_loop.services()[index].service_ratio;
        input.utility_service = {power, utility.water_service_reliability,
            utility.sewage_service_reliability, 1.0, 1.0};
        input.utility_capacity = std::min({power, utility.water_service_reliability,
            utility.sewage_service_reliability});
        CHECK(input.utility_capacity > 0.99);
    }
    bool saw_under_construction = false;
    for (std::uint64_t tick = 0U; tick < 160U; ++tick) {
        (void)buildings.tick(tick, development, true);
        saw_under_construction = saw_under_construction ||
            buildings.metrics().buildings_under_construction > 0U;
    }
    CHECK(saw_under_construction);
    CHECK(buildings.metrics().construction_starts == buildings.metrics().parcel_count);
    CHECK(buildings.metrics().construction_completions == buildings.metrics().parcel_count);
    CHECK(buildings.metrics().buildings_under_construction == 0U);
    CHECK(buildings.metrics().building_count == buildings.metrics().parcel_count);
    for (const auto& entity : buildings.buildings()) {
        const auto* binding = buildings.asset_binding(entity.id);
        CHECK(entity.lifecycle == building::BuildingLifecycleState::Active);
        CHECK(binding != nullptr);
        CHECK(binding != nullptr && catalog.resolve(binding->revision) != nullptr);
    }
    std::cout << "scenario-json: {\"scenario\":\"road-zone-growable\",\"zoneCells\":"
              << bridge_metrics.zoning_cells << ",\"frontageCells\":"
              << bridge_metrics.frontage_cells << ",\"parcels\":"
              << buildings.metrics().parcel_count << ",\"catalogAssets\":" << catalog.size()
              << ",\"constructionStarts\":" << buildings.metrics().construction_starts
              << ",\"constructionCompletions\":"
              << buildings.metrics().construction_completions
              << ",\"underConstructionObserved\":"
              << (saw_under_construction ? "true" : "false") << "}\n";

    // Removing vacant zoning follows the explicit formation while occupied lots survive
    // as non-conforming stock until a later redevelopment/demolition policy handles them.
    for (const auto id : zoning_ids) CHECK(zoning.remove(id));
    auto empty_formation = building::build_zoned_parcel_formation(world, zoning, roads);
    for (std::uint32_t chunk = 0U; chunk < buildings.chunk_count(); ++chunk)
        CHECK(buildings.mark_chunk_dirty(chunk));
    CHECK(buildings.rebuild_dirty(empty_formation,
        static_cast<std::uint32_t>(empty_formation.size())) == empty_formation.size());
    CHECK(buildings.metrics().building_count > 0U);
    CHECK(buildings.validate_invariants());
}

void starter_utility_scenario_tests() {
    using namespace metroplex;
    world::ChunkWorld world({400U, 4U, 0x571A7U});
    water::WaterNetwork water_network;
    water::SewageNetwork sewage_network;
    power::PowerNetwork power_network;
    for (const auto& chunk : world.chunks()) {
        const auto node = water::chunk_utility_node_id(chunk.coord());
        CHECK(water_network.add_node({node, static_cast<double>(chunk.coord().x),
            static_cast<double>(chunk.coord().y)}));
        CHECK(sewage_network.add_node({node, static_cast<double>(chunk.coord().x),
            static_cast<double>(chunk.coord().y)}));
        CHECK(power_network.add_node({node, static_cast<double>(chunk.coord().x),
            static_cast<double>(chunk.coord().y)}));
    }
    const auto starter = utilities::install_starter_utilities(world, water_network,
        sewage_network, power_network);
    CHECK(starter.installed);
    CHECK(water_network.sources().size() == 1U);
    CHECK(water_network.treatments().size() == 1U);
    CHECK(sewage_network.treatments().size() == 1U);
    CHECK(power_network.generators().size() == 1U);
    CHECK(starter.connections == 9U);
    water::PopulationUtilityLoop utility_loop(world, water_network, sewage_network,
        {.water_per_person = 1.0, .sewage_return_fraction = 0.8, .solve_period_ticks = 1U});
    power::PopulationPowerLoop power_loop(world, power_network);
    CHECK(utility_loop.update(0U, true));
    CHECK(power_loop.update(0U, true));
    for (const auto& service : utility_loop.services()) {
        CHECK(service.water_service_reliability > 0.99);
        CHECK(service.sewage_service_reliability > 0.99);
    }
    for (const auto& service : power_loop.services()) CHECK(service.service_ratio > 0.99);
    std::cout << "scenario-json: {\"scenario\":\"starter-utilities\",\"waterSources\":"
              << water_network.sources().size() << ",\"waterTreatments\":"
              << water_network.treatments().size() << ",\"sewageTreatments\":"
              << sewage_network.treatments().size() << ",\"powerGenerators\":"
              << power_network.generators().size() << ",\"connections\":"
              << starter.connections << ",\"serviceOk\":true}\n";
}

void retained_economy_capacity_tests() {
    using namespace metroplex;
    world::ChunkWorld repeated_world({100'000U, 32U, 0xCACA17U});
    world::ChunkWorld retained_world({100'000U, 32U, 0xCACA17U});
    economy::AggregateEconomy repeated(repeated_world), retained(retained_world);
    std::vector<economy::JobCapacityInput> inputs(repeated_world.chunks().size());
    for (std::size_t i = 0; i < inputs.size(); ++i)
        inputs[i] = {repeated_world.chunks()[i].coord(), 200.0, 300.0, 100.0};
    for (std::uint64_t tick = 0; tick < 128U; ++tick) {
        // A completion/demolition can happen inside a multi-step frame. Update
        // immediately at that boundary, not only at the start of the next batch.
        const bool changed = tick % 11U == 0U;
        if (changed) {
            auto& input = inputs[(tick / 11U) % inputs.size()];
            input.commercial = tick % 22U == 0U ? 0.0 : 800.0;
            input.office += 20.0;
        }
        repeated.set_job_capacity_inputs(inputs);
        if (tick % 5U == 0U || changed) retained.set_job_capacity_inputs(inputs);
        const auto mode = tick % 2U == 0U ? economy::EconomyMode::Lod :
            economy::EconomyMode::AllHotReference;
        CHECK(repeated.tick(tick, mode).stable);
        CHECK(retained.tick(tick, mode).stable);
        CHECK(repeated.state_hash() == retained.state_hash());
        CHECK(repeated_world.state_hash() == retained_world.state_hash());
    }
}

void statistical_development_scenario_tests() {
    using namespace metroplex;
    building::ParcelBuildingConfig config{}; config.update_period = 1U; config.maximum_parcel_evaluations = 64U; config.maximum_building_evaluations = 64U;
    config.construction_duration_low = 32U; config.construction_duration_medium = 64U; config.construction_duration_high = 96U;
    building::ParcelBuildingSystem system(4U, config); std::vector<building::ParcelFormationInput> formation(4U);
    formation[0] = {1U, 1.0, 1U, 0.95, 0.0, building::BuildingUse::Residential, 0.30};
    formation[1] = {1U, 1.0, 2U, 0.95, 0.0, building::BuildingUse::Commercial, 0.30};
    formation[2] = {2U, 1.0, 3U, 0.95, 0.0, building::BuildingUse::Industrial, 0.30};
    formation[3] = {2U, 1.0, 4U, 0.95, 0.0, building::BuildingUse::Mixed, 0.30};
    CHECK(system.rebuild_dirty(formation) == 4U); CHECK(system.parcels().size() == 4U);
    {
        // Dense IDs need not match storage order after chunk sorting, and a
        // sparse imported ID must not cause an allocation proportional to it.
        auto saved = system.capture_persistent_state();
        constexpr std::array<building::ParcelId, 4> ids{6U, 1U, 2U, 1'000'000'000'000ULL};
        for (std::size_t i = 0; i < ids.size(); ++i) saved.parcels[i].id = ids[i];
        saved.next_parcel_id = ids.back() + 1U;
        saved.metrics.state_hash = 0U;
        std::reverse(saved.parcels.begin(), saved.parcels.end());
        building::ParcelBuildingSystem indexed(4U, config);
        std::string error;
        CHECK(indexed.restore_persistent_state(saved, &error));
        CHECK(indexed.validate_invariants());
        for (std::size_t i = 0; i < ids.size(); ++i) {
            const auto* parcel = indexed.find(building::ParcelReference{ids[i], 1U});
            CHECK(parcel != nullptr);
            if (parcel) CHECK(parcel->chunk_index == i);
        }
        CHECK(indexed.find(building::ParcelReference{3U, 1U}) == nullptr);
        auto* changed = indexed.find(building::ParcelReference{1U, 1U});
        CHECK(changed != nullptr);
        if (changed) ++changed->generation;
        CHECK(indexed.find(building::ParcelReference{1U, 1U}) == nullptr);
        CHECK(indexed.find(building::ParcelReference{1U, 2U}) == changed);
        auto duplicate = saved;
        duplicate.parcels[1].id = duplicate.parcels[2].id;
        CHECK(!indexed.restore_persistent_state(duplicate, &error));
        // Failed restore is atomic; a subsequent valid load rebuilds both indexes.
        CHECK(indexed.find(building::ParcelReference{1U, 2U}) == changed);
        CHECK(indexed.restore_persistent_state(system.capture_persistent_state(), &error));
        CHECK(indexed.find(building::ParcelReference{ids.back(), 1U}) == nullptr);
        CHECK(indexed.metrics().state_hash == system.metrics().state_hash);
    }
    std::vector<building::ParcelDevelopmentInput> input(4U);
    for (auto& value : input) { value.land_value = 0.85; value.accessibility = 0.85; value.civic_quality = 0.8; value.freight_accessibility = 0.85; value.municipality_condition = 0.8; value.construction_material_availability = 1.0; }
    input[0].demand[0] = 1.0; input[1].demand[1] = 1.0; input[2].demand[2] = 1.0;
    input[3].demand[0] = 0.95; input[3].demand[1] = 1.0; input[3].demand[3] = 1.0; input[3].rail_accessibility = 0.9;
    for (std::uint64_t tick = 0; tick < 16U; ++tick) (void)system.tick(tick, input, true);
    CHECK(system.metrics().construction_starts == 4U); CHECK(system.metrics().buildings_by_use[0] >= 1U); CHECK(system.metrics().buildings_by_use[1] >= 1U); CHECK(system.metrics().buildings_by_use[2] >= 1U); CHECK(system.metrics().buildings_by_use[3] >= 1U);
    const auto constructing_job_capacity = system.completed_job_capacity_by_chunk();
    CHECK(std::none_of(constructing_job_capacity.begin(), constructing_job_capacity.end(), [](const auto& capacity) {
        return capacity.commercial > 0.0 || capacity.industrial > 0.0 || capacity.office > 0.0;
    }));
    for (std::uint64_t tick = 16U; tick < 128U; ++tick) (void)system.tick(tick, input, true);
    CHECK(std::all_of(system.tick_profile_ms().begin(), system.tick_profile_ms().end(),
        [](double value) { return std::isfinite(value) && value >= 0.0; }));
    const auto profiled_hash = system.metrics().state_hash;
    (void)system.tick(127U, input);
    CHECK(system.metrics().state_hash == profiled_hash);
    CHECK(std::all_of(system.tick_profile_ms().begin(), system.tick_profile_ms().end(),
        [](double value) { return value == 0.0; }));
    CHECK(system.metrics().construction_completions == 4U); CHECK(system.metrics().buildings_under_construction == 0U);
    const auto mixed = std::find_if(system.buildings().begin(), system.buildings().end(), [](const auto& value) { return value.land_use == building::BuildingUse::Mixed; });
    CHECK(mixed != system.buildings().end());
    if (mixed != system.buildings().end()) { CHECK(mixed->residential_capacity > 0.0); CHECK(mixed->commercial_capacity > 0.0); }
    CHECK(system.chunk_aggregates()[0].capacity[0] > 0.0); CHECK(system.municipality_aggregates().size() == 2U);
    const auto completed_residential_capacity = system.completed_residential_capacity_by_chunk();
    CHECK(completed_residential_capacity.size() == system.chunk_count());
    CHECK(completed_residential_capacity[0] > 0U);
    CHECK(completed_residential_capacity[3] > 0U);
    const auto completed_job_capacity = system.completed_job_capacity_by_chunk();
    CHECK(completed_job_capacity.size() == system.chunk_count());
    CHECK(completed_job_capacity[1].commercial > 0.0);
    CHECK(completed_job_capacity[2].industrial > 0.0);
    CHECK(completed_job_capacity[3].commercial > 0.0);
    // The allocation-free uniqueness checks must still reject mutations that
    // bypass normal insertion/index rebuilding, then accept restored state.
    CHECK(system.validate_invariants());
    const auto first_building = system.buildings()[0];
    const auto second_building = system.buildings()[1];
    auto* mutable_building = system.find(building::BuildingReference{
        first_building.id, first_building.generation});
    CHECK(mutable_building != nullptr);
    const auto verify_combined_capacity = [&] {
        const auto combined = system.completed_capacities_by_chunk();
        const auto homes = system.completed_residential_capacity_by_chunk();
        const auto jobs = system.completed_job_capacity_by_chunk();
        CHECK(combined.residential == homes);
        CHECK(combined.jobs.size() == jobs.size());
        for (std::size_t i = 0; i < jobs.size(); ++i) {
            CHECK(combined.jobs[i].commercial == jobs[i].commercial);
            CHECK(combined.jobs[i].industrial == jobs[i].industrial);
            CHECK(combined.jobs[i].office == jobs[i].office);
        }
    };
    verify_combined_capacity();
    for (const auto lifecycle : {building::BuildingLifecycleState::UnderConstruction,
            building::BuildingLifecycleState::Abandoned, building::BuildingLifecycleState::Demolished}) {
        mutable_building->lifecycle = lifecycle;
        verify_combined_capacity();
    }
    mutable_building->lifecycle = first_building.lifecycle;
    // Public mutable references must be observed immediately, not hidden by a cache.
    mutable_building->residential_capacity = 2.6;
    mutable_building->commercial_capacity = 12.25;
    verify_combined_capacity();
    *mutable_building = first_building;
    mutable_building->id = second_building.id;
    CHECK(!system.validate_invariants());
    mutable_building->id = first_building.id;
    CHECK(system.validate_invariants());
    const auto first_parcel = system.parcels()[0];
    const auto second_parcel = system.parcels()[1];
    auto* mutable_parcel = system.find(building::ParcelReference{
        first_parcel.id, first_parcel.generation});
    CHECK(mutable_parcel != nullptr);
    mutable_parcel->id = second_parcel.id;
    CHECK(!system.validate_invariants());
    mutable_parcel->id = first_parcel.id;
    CHECK(system.validate_invariants());
    graphics::ParcelBuildingProjectionMetrics visual_metrics{}; const auto visual_pages = graphics::project_parcel_buildings(system, graphics::BuildingAssetCatalog::make_procedural_generalized(), 128U, &visual_metrics);
    CHECK(visual_metrics.simulation_buildings == system.buildings().size()); CHECK(visual_metrics.visual_buildings == system.metrics().building_count); CHECK(visual_metrics.skipped_missing_asset == 0U); CHECK(visual_pages.size() == system.chunk_count());

    // Cached fallback grounding must preserve the complete visual projection,
    // including fitted asset footprints, mutable edits and terrain replacement.
    graphics::GrowableRevisionCache fallback_cache;
    const auto fallback_assets = graphics::BuildingAssetCatalog::make_procedural_generalized();
    const auto instance_values = [](const graphics::BuildingInstance& a) {
        return std::tuple{a.stable_id, a.visual_seed, a.chunk_index, a.candidate_index,
            a.asset_id, a.flags, a.lod, a.value_class, a.age_class, a.condition_class,
            a.material_variant, a.roof_variant, a.window_variant, a.prop_variant,
            a.position_x, a.position_y, a.position_z, a.rotation, a.scale,
            a.residential_capacity, a.commercial_capacity, a.industrial_capacity,
            a.civic_capacity, a.foundation_depth};
    };
    const auto verify_fallback = [&](const terrain::TerrainHeightfield* ground, std::uint64_t tick) {
        graphics::ParcelBuildingProjectionMetrics cached_metrics, reference_metrics;
        const auto cached = graphics::project_parcel_buildings(system, fallback_assets,
            tick, &cached_metrics, ground, nullptr, &fallback_cache);
        const auto reference = graphics::project_parcel_buildings(system, fallback_assets,
            tick, &reference_metrics, ground);
        CHECK(cached_metrics.visual_buildings == reference_metrics.visual_buildings);
        CHECK(cached_metrics.skipped_steep_terrain == reference_metrics.skipped_steep_terrain);
        CHECK(cached_metrics.skipped_missing_asset == reference_metrics.skipped_missing_asset);
        CHECK(cached.size() == reference.size());
        for (std::size_t i = 0; i < cached.size(); ++i) {
            const auto& a = cached[i]; const auto& b = reference[i];
            CHECK(a.input_hash == b.input_hash && a.placement_hash == b.placement_hash);
            CHECK(a.projection_hash == b.projection_hash && a.target_capacity == b.target_capacity);
            CHECK(a.target_use_capacity == b.target_use_capacity && a.visual_use_capacity == b.visual_use_capacity);
            CHECK(a.instances.size() == b.instances.size());
            for (std::size_t j = 0; j < a.instances.size(); ++j)
                CHECK(instance_values(a.instances[j]) == instance_values(b.instances[j]));
        }
        graphics::PreparedParcelBuildingProjection prepared, repeated;
        graphics::prepare_parcel_buildings(system, fallback_assets, tick, ground,
            nullptr, &fallback_cache, prepared);
        graphics::prepare_parcel_buildings(system, fallback_assets, tick, ground,
            nullptr, &fallback_cache, repeated);
        CHECK(graphics::equivalent_parcel_building_projection(prepared, repeated));
        const auto materialized = graphics::materialize_parcel_buildings(
            prepared, system.metrics().state_hash);
        CHECK(materialized.size() == reference.size());
        for (std::size_t i = 0; i < materialized.size(); ++i) {
            CHECK(materialized[i].target_capacity == reference[i].target_capacity);
            CHECK(materialized[i].target_use_capacity == reference[i].target_use_capacity);
            CHECK(materialized[i].placement_hash == reference[i].placement_hash);
            CHECK(materialized[i].instances.size() == reference[i].instances.size());
            for (std::size_t j = 0; j < materialized[i].instances.size(); ++j)
                CHECK(instance_values(materialized[i].instances[j]) ==
                    instance_values(reference[i].instances[j]));
        }
    };
    verify_fallback(nullptr, 128U);
    verify_fallback(nullptr, 128U);
    graphics::PreparedParcelBuildingProjection exact_base;
    graphics::prepare_parcel_buildings(system, fallback_assets, 128U, nullptr,
        nullptr, &fallback_cache, exact_base);
    CHECK(!exact_base.pages.empty() && !exact_base.pages.front().records.empty());
    const auto expect_projection_change = [&](auto&& mutate) {
        auto changed = exact_base;
        mutate(changed);
        CHECK(!graphics::equivalent_parcel_building_projection(exact_base, changed));
    };
    // Every cache-key field is compared explicitly; these checks prevent a new
    // projected attribute from silently becoming an unsafe cache omission.
    expect_projection_change([](auto& p) { ++p.pages[0].records[0].instance.stable_id; });
    expect_projection_change([](auto& p) { ++p.pages[0].records[0].instance.visual_seed; });
    expect_projection_change([](auto& p) { ++p.pages[0].records[0].instance.chunk_index; });
    expect_projection_change([](auto& p) { ++p.pages[0].records[0].instance.candidate_index; });
    expect_projection_change([](auto& p) { ++p.pages[0].records[0].instance.asset_id; });
    expect_projection_change([](auto& p) { ++p.pages[0].records[0].instance.flags; });
    expect_projection_change([](auto& p) { ++p.pages[0].records[0].instance.lod; });
    expect_projection_change([](auto& p) { ++p.pages[0].records[0].instance.value_class; });
    expect_projection_change([](auto& p) { ++p.pages[0].records[0].instance.age_class; });
    expect_projection_change([](auto& p) { ++p.pages[0].records[0].instance.condition_class; });
    expect_projection_change([](auto& p) { ++p.pages[0].records[0].instance.material_variant; });
    expect_projection_change([](auto& p) { ++p.pages[0].records[0].instance.roof_variant; });
    expect_projection_change([](auto& p) { ++p.pages[0].records[0].instance.window_variant; });
    expect_projection_change([](auto& p) { ++p.pages[0].records[0].instance.prop_variant; });
    expect_projection_change([](auto& p) { p.pages[0].records[0].instance.position_x += 1.0F; });
    expect_projection_change([](auto& p) { p.pages[0].records[0].instance.position_y += 1.0F; });
    expect_projection_change([](auto& p) { p.pages[0].records[0].instance.position_z += 1.0F; });
    expect_projection_change([](auto& p) { p.pages[0].records[0].instance.rotation += 1.0F; });
    expect_projection_change([](auto& p) { p.pages[0].records[0].instance.scale += 1.0F; });
    expect_projection_change([](auto& p) { p.pages[0].records[0].instance.residential_capacity += 1.0F; });
    expect_projection_change([](auto& p) { p.pages[0].records[0].instance.commercial_capacity += 1.0F; });
    expect_projection_change([](auto& p) { p.pages[0].records[0].instance.industrial_capacity += 1.0F; });
    expect_projection_change([](auto& p) { p.pages[0].records[0].instance.civic_capacity += 1.0F; });
    expect_projection_change([](auto& p) { p.pages[0].records[0].instance.foundation_depth += 1.0F; });
    expect_projection_change([](auto& p) { p.pages[0].records[0].residential_capacity += 1.0; });
    expect_projection_change([](auto& p) { p.pages[0].records[0].commercial_capacity += 1.0; });
    expect_projection_change([](auto& p) { p.pages[0].records[0].industrial_capacity += 1.0; });
    expect_projection_change([](auto& p) { p.chunk_size += 1.0; });
    expect_projection_change([](auto& p) { p.pages.emplace_back(); });
    expect_projection_change([](auto& p) { p.pages[0].records.pop_back(); });
    expect_projection_change([](auto& p) { ++p.metrics.simulation_buildings; });
    expect_projection_change([](auto& p) { ++p.metrics.visual_buildings; });
    expect_projection_change([](auto& p) { ++p.metrics.skipped_missing_asset; });
    expect_projection_change([](auto& p) { ++p.metrics.authored_buildings; });
    expect_projection_change([](auto& p) { ++p.metrics.skipped_demolished; });
    expect_projection_change([](auto& p) { ++p.metrics.skipped_steep_terrain; });
    expect_projection_change([](auto& p) { ++p.metrics.lod_counts[0]; });
    expect_projection_change([](auto& p) {
        p.pages[0].records[0].instance.civic_capacity = -0.0F;
    });

    const auto exact_entity = *mutable_building;
    mutable_building->residential_occupancy += 0.375;
    mutable_building->commercial_occupancy += 0.125;
    graphics::PreparedParcelBuildingProjection occupancy_only;
    graphics::prepare_parcel_buildings(system, fallback_assets, 128U, nullptr,
        nullptr, &fallback_cache, occupancy_only);
    CHECK(graphics::equivalent_parcel_building_projection(exact_base, occupancy_only));
    *mutable_building = exact_entity;
    graphics::PreparedParcelBuildingProjection dynamic_base;
    graphics::prepare_parcel_buildings(system, fallback_assets, 8192U, nullptr,
        nullptr, &fallback_cache, dynamic_base);
    const auto expect_system_visual_change = [&](auto&& mutate) {
        mutate(*mutable_building);
        graphics::PreparedParcelBuildingProjection visibly_changed;
        graphics::prepare_parcel_buildings(system, fallback_assets, 8192U, nullptr,
            nullptr, &fallback_cache, visibly_changed);
        CHECK(!graphics::equivalent_parcel_building_projection(
            dynamic_base, visibly_changed));
        *mutable_building = exact_entity;
    };
    expect_system_visual_change([](auto& b) { b.age_ticks = 4095U; });
    expect_system_visual_change([](auto& b) { b.condition = 0.1; });
    expect_system_visual_change([](auto& b) { b.residential_capacity += 17.0; });
    const auto saved_footprint = mutable_parcel->footprint;
    mutable_parcel->footprint.center_x += 7.0;
    mutable_parcel->footprint.width *= 0.5;
    mutable_parcel->footprint.depth *= 1.5;
    mutable_parcel->footprint.rotation += 0.3;
    verify_fallback(nullptr, 256U);
    mutable_parcel->footprint = saved_footprint;
    const auto saved_entity = *mutable_building;
    mutable_building->condition = 0.1;
    mutable_building->age_ticks = 2048U;
    mutable_building->residential_capacity += 17.0;
    verify_fallback(nullptr, 2048U);
    *mutable_building = saved_entity;
    terrain::TerrainConfig fallback_terrain_config;
    fallback_terrain_config.fixture = terrain::TerrainFixture::Flat;
    terrain::TerrainHeightfield fallback_ground(fallback_terrain_config);
    verify_fallback(&fallback_ground, 128U);
    verify_fallback(&fallback_ground, 128U);
    auto& changed_ground = fallback_ground.ensure_resident({0, 0});
    std::fill(changed_ground.heights.begin(), changed_ground.heights.end(), 8.0F);
    changed_ground.edited = true;
    ++changed_ground.version;
    verify_fallback(&fallback_ground, 128U);
    terrain::TerrainHeightfield replacement_ground(fallback_terrain_config);
    verify_fallback(&replacement_ground, 128U);
    verify_fallback(nullptr, 128U);

    // Utility constraint suppresses development without destroying the parcel or city.
    building::ParcelBuildingSystem constrained(1U, config); std::vector<building::ParcelFormationInput> one_formation(1U, formation[0]); CHECK(constrained.rebuild_dirty(one_formation) == 1U);
    std::vector<building::ParcelDevelopmentInput> constrained_input(1U, input[0]); constrained_input[0].utility_service[0] = 0.1;
    for (std::uint64_t tick = 0; tick < 32U; ++tick) (void)constrained.tick(tick, constrained_input, true);
    CHECK(constrained.metrics().building_count == 0U); CHECK(constrained.metrics().rejected_reasons[static_cast<std::size_t>(building::DevelopmentRejectionReason::UtilityShortage)] > 0U);

    // A zoned, serviced empty city must be able to start its first home even
    // after land value and ordinary demand have collapsed. The bootstrap is
    // explicitly residential and still respects utility constraints.
    auto bootstrap_formation = one_formation;
    bootstrap_formation[0].usable_fraction = 1.0;
    building::ParcelBuildingSystem bootstrap(1U, config);
    CHECK(bootstrap.rebuild_dirty(bootstrap_formation) == 1U);
    CHECK(bootstrap.metrics().parcel_count > 1U);
    std::vector<building::ParcelDevelopmentInput> bootstrap_input(1U);
    bootstrap_input[0].land_value = 0.0;
    bootstrap_input[0].demand = {};
    bootstrap_input[0].utility_service = {1.0, 1.0, 1.0, 1.0, 1.0};
    bootstrap_input[0].utility_capacity = 1.0;
    bootstrap_input[0].starter_bootstrap = true;
    (void)bootstrap.tick(0U, bootstrap_input, true);
    CHECK(bootstrap.metrics().building_count == 1U);
    CHECK(bootstrap.metrics().buildings_under_construction == 1U);

    // A building under construction is already committed supply. Keep the
    // rest of the zoning wave out of the permit queue until that capacity has
    // enough projected occupants, then allow growth to resume.
    bootstrap_input[0].starter_bootstrap = false;
    bootstrap_input[0].demand[0] = 1.0;
    bootstrap_input[0].land_value = 1.0;
    bootstrap_input[0].accessibility = 1.0;
    bootstrap_input[0].committed_capacity[0] = 16.0;
    bootstrap_input[0].committed_vacancy[0] = 1.0;
    for (std::uint64_t tick = 1U; tick < 8U; ++tick)
        (void)bootstrap.tick(tick, bootstrap_input, true);
    CHECK(bootstrap.metrics().building_count == 1U);
    bootstrap_input[0].committed_vacancy[0] = 0.0;
    for (std::uint64_t tick = 8U; tick < 16U; ++tick)
        (void)bootstrap.tick(tick, bootstrap_input, true);
    CHECK(bootstrap.metrics().building_count > 1U);

    building::ParcelBuildingSystem unserved_bootstrap(1U, config);
    CHECK(unserved_bootstrap.rebuild_dirty(bootstrap_formation) == 1U);
    bootstrap_input[0].utility_service[0] = 0.0;
    (void)unserved_bootstrap.tick(0U, bootstrap_input, true);
    CHECK(unserved_bootstrap.metrics().building_count == 0U);
    CHECK(unserved_bootstrap.metrics().rejected_reasons[static_cast<std::size_t>(
        building::DevelopmentRejectionReason::UtilityShortage)] > 0U);

    // Transit raises otherwise equal parcel attractiveness.
    building::ParcelBuildingSystem transit(2U, config); std::vector<building::ParcelFormationInput> transit_formation(2U, formation[0]); CHECK(transit.rebuild_dirty(transit_formation) == 2U);
    std::vector<building::ParcelDevelopmentInput> transit_input(2U, input[0]); transit_input[0].rail_accessibility = 0.0; transit_input[1].rail_accessibility = 1.0;
    (void)transit.tick(0U, transit_input, true); CHECK(transit.parcels_for_chunk(1U)[0].development_pressure[0] > transit.parcels_for_chunk(0U)[0].development_pressure[0]);

    // Vacant floor space is use-specific. Empty commercial property must not
    // suppress an otherwise identical residential parcel.
    building::ParcelBuildingSystem floor_space_isolation(2U, config);
    std::vector<building::ParcelFormationInput> floor_space_formation(2U, formation[0]);
    CHECK(floor_space_isolation.rebuild_dirty(floor_space_formation) == 2U);
    std::vector<building::ParcelDevelopmentInput> floor_space_input(2U, input[0]);
    // Keep both lots vacant so this remains a pressure-isolation assertion;
    // otherwise a valid first-tick start makes evaluate_development correctly
    // return an empty result for the now-occupied parcel.
    for (auto& value : floor_space_input) value.development_enabled = false;
    floor_space_input[0].available_floor_space[static_cast<std::size_t>(
        building::BuildingUse::Commercial)] = 1.0e9;
    (void)floor_space_isolation.tick(0U, floor_space_input, true);
    const auto first_pressure = floor_space_isolation.parcels_for_chunk(0U)[0].development_pressure[0];
    const auto second_pressure = floor_space_isolation.parcels_for_chunk(1U)[0].development_pressure[0];
    CHECK(std::abs(first_pressure - second_pressure) < 1.0e-9);
    const auto evaluation = floor_space_isolation.evaluate_development(
        {floor_space_isolation.parcels_for_chunk(0U)[0].id,
            floor_space_isolation.parcels_for_chunk(0U)[0].generation}, floor_space_input[0]);
    CHECK(evaluation.use == building::BuildingUse::Residential);
    CHECK(std::abs(evaluation.pressure - first_pressure) < 1.0e-9);

    // Sustained vacancy causes decline/abandonment; restored demand permits recovery.
    for (auto& value : input) { value.demand = {}; value.vacancy = {1.0, 1.0, 1.0, 1.0}; }
    for (std::uint64_t tick = 128U; tick < 700U; ++tick) (void)system.tick(tick, input, true);
    CHECK(system.metrics().declining_buildings + system.metrics().abandoned_buildings > 0U);
    input[0].demand[0] = 1.0; input[1].demand[1] = 1.0; input[2].demand[2] = 1.0; input[3].demand[0] = 1.0; input[3].demand[1] = 1.0; input[3].demand[3] = 1.0;
    for (auto& value : input) value.vacancy = {};
    for (std::uint64_t tick = 700U; tick < 1100U; ++tick) (void)system.tick(tick, input, true);
    CHECK(system.metrics().abandoned_buildings == 0U); CHECK(system.validate_invariants());
}

void use_specific_parcel_market_tests() {
    using namespace metroplex;
    building::ParcelBuildingConfig config{};
    config.update_period = 1U;
    config.pressure_smoothing = 1.0;
    config.maximum_parcel_evaluations = 64U;
    const std::array formation{building::ParcelFormationInput{
        1U, 0.9, 1U, 0.9, 0.0, building::BuildingUse::Commercial, 0.30}};
    building::ParcelDevelopmentInput market{};
    market.demand.fill(0.5);
    market.accessibility = 0.5;
    market.freight_accessibility = 0.5;
    market.land_value = 0.9;
    market.land_values = std::array<double, building::BuildingUseCount>{0.5, 0.5, 0.5, 0.5, 0.5};
    market.tax_burdens = std::array<double, building::BuildingUseCount>{0.2, 0.2, 0.2, 0.2, 0.2};
    market.development_enabled = false;
    const auto pressures = [&](const building::ParcelDevelopmentInput& input) {
        building::ParcelBuildingSystem system(1U, config);
        CHECK(system.rebuild_dirty(formation) == 1U);
        const std::array inputs{input};
        (void)system.tick(0U, inputs, true);
        return system.parcels_for_chunk(0U)[0].development_pressure;
    };
    const auto baseline = pressures(market);
    for (std::size_t use = 0U; use < building::BuildingUseCount; ++use) {
        auto taxed = market;
        (*taxed.tax_burdens)[use] += 0.3;
        const auto result = pressures(taxed);
        for (std::size_t other = 0U; other < building::BuildingUseCount; ++other)
            CHECK(std::abs(result[other] - baseline[other] + (other == use ? 0.03 : 0.0)) < 1.0e-9);
        auto repriced = market;
        (*repriced.land_values)[use] += 0.3;
        const auto land_result = pressures(repriced);
        for (std::size_t other = 0U; other < building::BuildingUseCount; ++other)
            CHECK(std::abs(land_result[other] - baseline[other] - (other == use ? 0.036 : 0.0)) < 1.0e-9);
    }
    CHECK(std::abs(market.tax_burden_for(building::BuildingUse::Commercial) - 0.2) < 1.0e-9);
    market.development_enabled = true;
    market.demand.fill(0.9);
    (*market.land_values)[static_cast<std::size_t>(building::BuildingUse::Commercial)] = 0.01;
    building::ParcelBuildingSystem rejected(1U, config);
    CHECK(rejected.rebuild_dirty(formation) == 1U);
    const std::array rejected_inputs{market};
    (void)rejected.tick(0U, rejected_inputs, true);
    const auto& parcel = rejected.parcels_for_chunk(0U)[0];
    const auto evaluation = rejected.evaluate_development({parcel.id, parcel.generation}, market);
    CHECK(evaluation.use == building::BuildingUse::Commercial);
    CHECK(evaluation.rejection == building::DevelopmentRejectionReason::LandValueTooLow);
    CHECK(rejected.metrics().building_count == 0U);
    const auto saved = rejected.capture_persistent_state();
    building::ParcelBuildingSystem loaded(1U, config);
    std::string error;
    CHECK(loaded.restore_persistent_state(saved, &error));
    (*market.land_values)[static_cast<std::size_t>(building::BuildingUse::Commercial)] = 0.8;
    const std::array restored_inputs{market};
    (void)rejected.tick(1U, restored_inputs, true);
    (void)loaded.tick(1U, restored_inputs, true);
    CHECK(loaded.metrics().state_hash == rejected.metrics().state_hash);
}

void building_save_continuation_tests() {
    using namespace metroplex;
    constexpr std::size_t chunks = 16U; building::ParcelBuildingConfig config{}; config.update_period = 1U; config.maximum_parcel_evaluations = 64U; config.maximum_building_evaluations = 64U;
    std::vector<building::ParcelFormationInput> formation(chunks); std::vector<building::ParcelDevelopmentInput> input(chunks);
    for (std::size_t index = 0; index < chunks; ++index) {
        const auto use = static_cast<building::BuildingUse>(index % building::BuildingUseCount); formation[index] = {static_cast<regional::MunicipalityId>(1U + index % 4U), 0.9, index + 1U, 0.9, 0.0, use, 0.30};
        input[index].demand[static_cast<std::size_t>(use)] = 0.9; input[index].land_value = 0.75; input[index].accessibility = 0.75; input[index].rail_accessibility = index % 3U == 0U ? 0.8 : 0.1; input[index].freight_accessibility = 0.8;
    }
    const auto make_system = [&] { building::ParcelBuildingSystem system(chunks, config); CHECK(system.rebuild_dirty(formation) == chunks); return system; };
    auto split = make_system(), continuous = make_system();
    for (std::uint64_t tick = 0; tick < 1000U; ++tick) (void)split.tick(tick, input, true);
    const auto path = std::filesystem::temp_directory_path() / "metroplex_building_continuation.mplxbuild"; const auto bad_path = std::filesystem::temp_directory_path() / "metroplex_building_corrupt.mplxbuild";
    persistence::BuildingSaveError error{}; CHECK(persistence::save_buildings(path, split.capture_persistent_state(), &error)); building::ParcelBuildingPersistentState loaded{}; CHECK(persistence::load_buildings(path, loaded, &error));
    {
        auto blocked=path;
        blocked += ".replace-directory";
        const bool created=std::filesystem::create_directory(blocked);
        CHECK(created);
        if (created) {
            CHECK(!persistence::save_buildings(blocked, split.capture_persistent_state(), &error));
            CHECK(std::filesystem::is_directory(blocked));
            CHECK(std::filesystem::remove(blocked));
        }
    }
    building::ParcelBuildingSystem resumed(0U); std::string restore_error; CHECK(resumed.restore_persistent_state(loaded, &restore_error));
    for (std::uint64_t tick = 1000U; tick < 2000U; ++tick) (void)resumed.tick(tick, input, true);
    for (std::uint64_t tick = 0; tick < 2000U; ++tick) (void)continuous.tick(tick, input, true);
    CHECK(resumed.metrics().state_hash == continuous.metrics().state_hash); CHECK(resumed.validate_invariants()); CHECK(resumed.metrics().building_count == continuous.metrics().building_count);
    std::ifstream file(path, std::ios::binary); std::vector<char> bytes((std::istreambuf_iterator<char>(file)), {}); CHECK(bytes.size() > 40U); bytes.back() ^= 0x5a;
    { std::ofstream output(bad_path, std::ios::binary | std::ios::trunc); output.write(bytes.data(), static_cast<std::streamsize>(bytes.size())); }
    CHECK(!persistence::load_buildings(bad_path, loaded, &error)); CHECK(error.code == persistence::BuildingSaveErrorCode::ChecksumMismatch);
    std::error_code fs_error; std::filesystem::remove(path, fs_error); std::filesystem::remove(bad_path, fs_error);
}

void building_fire_save_tests() {
    using namespace metroplex;
    building::ParcelBuildingSystem system(1U);
    building::ParcelFormationInput formation{};
    formation.road_access = 1.0;
    formation.terrain_suitability = 1.0;
    formation.usable_fraction = 1.0;
    CHECK(system.rebuild_dirty(std::span<const building::ParcelFormationInput>(&formation, 1U)) == 1U);
    CHECK(!system.parcels().empty());
    building::BuildingEntity prototype{};
    prototype.asset_id = 1U;
    prototype.lifecycle = building::BuildingLifecycleState::Active;
    prototype.floor_area = 100.0;
    const auto parcel = system.parcels().front();
    const auto reference = system.create_building({parcel.id, parcel.generation}, prototype);
    CHECK(reference.id != 0U);
    CHECK(system.ignite(reference, 100U));
    CHECK(!system.ignite(reference, 100U));
    system.advance_fires(200U);
    system.advance_fires(500U);
    const auto* original = system.fire_state(reference);
    CHECK(original != nullptr);
    CHECK(original->intensity > 0.5F);
    std::vector<std::uint8_t> bytes;
    persistence::BuildingSaveError error{};
    CHECK(persistence::encode_building_state(system.capture_persistent_state(), bytes, &error));
    building::ParcelBuildingPersistentState loaded{};
    CHECK(persistence::decode_building_state(bytes, loaded, &error));
    building::ParcelBuildingSystem restored(0U);
    CHECK(restored.restore_persistent_state(loaded));
    const auto* resumed = restored.fire_state(reference);
    CHECK(resumed != nullptr);
    CHECK(resumed->phase == original->phase);
    CHECK(resumed->intensity == original->intensity);
    CHECK(resumed->phase_ticks == original->phase_ticks);
    CHECK(resumed->last_tick == original->last_tick);
    CHECK(restored.metrics().state_hash == system.metrics().state_hash);
    CHECK(restored.extinguish(reference));
    restored.advance_fires(1000U);
    CHECK(restored.fire_state(reference) == nullptr);
    CHECK(restored.find(reference) != nullptr);
    CHECK(restored.find(reference)->condition > restored.config().abandonment_condition);
    CHECK(restored.find(reference)->lifecycle != building::BuildingLifecycleState::Abandoned);
    building::ParcelBuildingSystem burned(0U);
    CHECK(burned.restore_persistent_state(loaded));
    burned.advance_fires(5000U);
    burned.advance_fires(7600U);
    burned.advance_fires(8200U);
    CHECK(burned.fire_state(reference) != nullptr);
    CHECK(burned.fire_state(reference)->phase == building::BuildingFirePhase::Burned);
    CHECK(burned.find(reference)->condition == 0.0);
    CHECK(restored.demolish(reference));
    CHECK(restored.fires().empty());

    // v4 payloads end before the new sparse fire vector.
    building::ParcelBuildingSystem old_style(0U);
    CHECK(old_style.restore_persistent_state(system.capture_persistent_state()));
    CHECK(old_style.demolish(reference));
    // Assemble the actual v4 POD strides. Truncating the current payload's
    // fire count alone leaves newer building and asset-binding fields in the
    // stream and cannot represent a v4 save.
    const auto old_state = old_style.capture_persistent_state();
    bytes.clear();
    const auto append_pod = [&bytes](const auto& value) {
        const auto* data = reinterpret_cast<const std::uint8_t*>(&value);
        bytes.insert(bytes.end(), data, data + sizeof(value));
    };
    const auto append_vector = [&append_pod](const auto& values) {
        append_pod(static_cast<std::uint64_t>(values.size()));
        for (const auto& value : values) append_pod(value);
    };
    const auto append_legacy_vector = [&append_pod, &bytes](
        const auto& values, std::size_t stride) {
        append_pod(static_cast<std::uint64_t>(values.size()));
        for (const auto& value : values) {
            const auto* data = reinterpret_cast<const std::uint8_t*>(&value);
            bytes.insert(bytes.end(), data, data + stride);
        }
    };
    append_pod(old_state.config);
    append_vector(old_state.parcels);
    append_legacy_vector(old_state.buildings,
        offsetof(building::BuildingEntity, last_tenant_conversion_tick));
    append_vector(old_state.dirty_chunks);
    append_vector(old_state.parcel_begin_by_chunk);
    append_vector(old_state.parcel_count_by_chunk);
    append_pod(old_state.metrics);
    append_pod(old_state.next_parcel_id);
    append_pod(old_state.next_building_id);
    append_vector(old_state.chunk_aggregates);
    append_vector(old_state.municipality_aggregates);
    append_pod(old_state.parcel_cursor);
    append_pod(old_state.building_cursor);
    append_pod(old_state.last_update_tick);
    append_pod(old_state.has_update_tick);
    constexpr auto old_binding_size =
        (offsetof(building::BuildingAssetBinding, offset_x) +
            alignof(building::BuildingAssetBinding) - 1U) /
        alignof(building::BuildingAssetBinding) *
        alignof(building::BuildingAssetBinding);
    append_legacy_vector(old_state.asset_bindings, old_binding_size);
    append_vector(old_state.names);
    CHECK(persistence::decode_building_state(bytes, loaded, &error, 4U));
    CHECK(loaded.fires.empty());
}

void japan_commercial_growth_tests() {
    using namespace metroplex;
    assets::GrowableBuildingCatalog catalog;
    catalog.reset_to_builtins(assets::BuiltinBuildingRevisions::Current, assets::GeneratedBuildingMode::Off);
    CHECK(catalog.size()==94U);
    struct AnchorCase {
        std::size_t catalog_index;
        const char* name;
        assets::GrowableBuildingDensity authored_density;
        building::DevelopmentDensity runtime_density;
        float width;
        float depth;
        double land_value;
        double accessibility;
        double rail_accessibility;
    };
    constexpr std::array anchors{
        AnchorCase{58U,"Mitsuba Department Store",assets::GrowableBuildingDensity::Medium,
            building::DevelopmentDensity::Medium,24.0F,24.0F,.70,.70,.0},
        AnchorCase{59U,"Family Restaurant Hoshino",assets::GrowableBuildingDensity::Low,
            building::DevelopmentDensity::Low,18.0F,20.0F,.20,.20,.0},
        AnchorCase{60U,"Hikari Camera & Electronics",assets::GrowableBuildingDensity::High,
            building::DevelopmentDensity::High,32.0F,30.0F,1.0,1.0,1.0},
    };
    for(const auto& expected:anchors) {
        const auto& published=catalog.assets()[expected.catalog_index];
        const auto& document=published.document;
        CHECK(document.name==expected.name);
        CHECK(document.growable.enabled);
        CHECK(document.growable.use==assets::GrowableBuildingUse::Commercial);
        CHECK(document.growable.density==expected.authored_density);
        CHECK(document.growable.level==static_cast<std::uint8_t>(expected.runtime_density)+1U);
        CHECK(document.growable.footprint_width==expected.width);
        CHECK(document.growable.footprint_depth==expected.depth);
        CHECK(catalog.resolve(published.revision)==&document);

        bool selected_in_runtime=false;
        building::ParcelBuildingPersistentState selected_state{};
        for(std::uint64_t world_seed=1U;world_seed<=4096U && !selected_in_runtime;++world_seed) {
            building::ParcelBuildingConfig config{};
            config.seed=world_seed;
            config.chunk_world_size=expected.catalog_index==60U?128.0:32.0;
            config.minimum_area=20.0;
            config.minimum_frontage=4.0;
            config.maximum_frontage=expected.catalog_index==60U?64.0:
                std::max(16.0, static_cast<double>(expected.width));
            config.usable_depth=expected.catalog_index==60U?64.0:
                std::max(10.0, static_cast<double>(expected.depth));
            building::ParcelBuildingSystem runtime(1U,config);
            runtime.set_growable_asset_catalog(&catalog);
            building::ParcelFormationInput formation;
            formation.use_explicit_candidates=true;
            building::ParcelFormationInput::Candidate candidate{};
            candidate.footprint={32.0,32.0,expected.width,expected.depth,0.0};
            candidate.road_id=1U;
            candidate.municipality=1U;
            candidate.land_use=building::BuildingUse::Commercial;
            candidate.road_access=1.0;
            candidate.terrain_suitability=1.0;
            candidate.water_exclusion=0.0;
            candidate.maximum_density=expected.runtime_density;
            formation.candidates.push_back(candidate);
            if(runtime.rebuild_dirty(std::span{&formation,1})!=1U ||
                runtime.parcels().size()!=1U) continue;
            building::ParcelDevelopmentInput market{};
            market.demand[static_cast<std::size_t>(building::BuildingUse::Commercial)]=1.0;
            market.land_value=expected.land_value;
            market.accessibility=expected.accessibility;
            market.rail_accessibility=expected.rail_accessibility;
            market.freight_accessibility=1.0;
            market.civic_quality=1.0;
            market.municipality_condition=1.0;
            market.utility_service={1.0,1.0,1.0,1.0,1.0};
            // Exercise the normal tick path. force_develop returns before the
            // end-of-tick metric/hash refresh and is intentionally unsuitable
            // as a persistence fixture.
            for(std::uint64_t tick=0U;tick<64U && runtime.buildings().empty();++tick)
                (void)runtime.tick(tick,std::span{&market,1},true);
            if(runtime.buildings().empty()) continue;
            const auto reference=building::BuildingReference{
                runtime.buildings().front().id,runtime.buildings().front().generation};
            const auto* entity=runtime.find(reference);
            const auto* binding=runtime.asset_binding(reference.id);
            if(entity==nullptr || binding==nullptr || binding->revision!=published.revision) continue;
            CHECK(entity->land_use==building::BuildingUse::Commercial);
            CHECK(entity->development_level==expected.runtime_density);
            CHECK(entity->development_level<=runtime.parcels().front().maximum_density);
            CHECK(runtime.authored_asset_available(reference.id));
            selected_state=runtime.capture_persistent_state();
            selected_in_runtime=true;
        }
        if(!selected_in_runtime)
            std::cerr<<"Japanese commercial runtime selection failed: "<<expected.name
                <<" catalogIndex="<<expected.catalog_index<<" site="<<expected.width
                <<'x'<<expected.depth<<'\n';
        CHECK(selected_in_runtime);
        if(!selected_in_runtime) continue;

        const auto path=std::filesystem::temp_directory_path()/
            (std::string("metroplex_japan_commercial_")+
                std::to_string(expected.catalog_index)+".mplxbuild");
        persistence::BuildingSaveError save_error{};
        const bool saved=persistence::save_buildings(path,selected_state,&save_error);
        if(!saved) std::cerr<<"Japanese commercial save failed: "<<expected.name
            <<" code="<<static_cast<unsigned>(save_error.code)
            <<" message="<<save_error.message<<'\n';
        CHECK(saved);
        building::ParcelBuildingPersistentState loaded{};
        const bool loaded_ok=saved&&persistence::load_buildings(path,loaded,&save_error);
        if(!loaded_ok) std::cerr<<"Japanese commercial load failed: "<<expected.name
            <<" code="<<static_cast<unsigned>(save_error.code)
            <<" message="<<save_error.message<<'\n';
        CHECK(loaded_ok);
        building::ParcelBuildingSystem restored(0U);
        std::string restore_error;
        const bool restored_ok=loaded_ok&&restored.restore_persistent_state(loaded,&restore_error);
        if(!restored_ok) std::cerr<<"Japanese commercial restore failed: "<<expected.name
            <<" message="<<restore_error<<'\n';
        CHECK(restored_ok);
        restored.set_growable_asset_catalog(&catalog);
        if(restored.buildings().size()!=1U)
            std::cerr<<"Japanese commercial restored building count: "<<expected.name
                <<" count="<<restored.buildings().size()<<'\n';
        CHECK(restored.buildings().size()==1U);
        if(!restored.buildings().empty()) {
            const auto& entity=restored.buildings().front();
            const auto* binding=restored.asset_binding(entity.id);
            CHECK(entity.development_level==expected.runtime_density);
            CHECK(binding!=nullptr && binding->revision==published.revision);
            CHECK(restored.authored_asset_available(entity.id));
        }
        std::error_code cleanup;
        std::filesystem::remove(path,cleanup);
    }
}

void authored_growable_redevelopment_tests() {
    using namespace metroplex;
    assets::GrowableBuildingCatalog catalog;
    catalog.reset_to_builtins(assets::BuiltinBuildingRevisions::Current, assets::GeneratedBuildingMode::Off);
    building::ParcelBuildingConfig config{};
    // Keep the redevelopment parcel large enough for a genuine high-density
    // authored asset. Otherwise a failed high-density bind can only exercise
    // the procedural fallback path, not the authored rebind assertions below.
    config.chunk_world_size = 32.0;
    config.minimum_area = 20.0;
    config.minimum_frontage = 4.0;
    config.maximum_frontage = 32.0;
    config.usable_depth = 26.0;
    config.update_period = 1U;
    config.maximum_parcel_evaluations = 8U;
    config.maximum_building_evaluations = 8U;
    config.construction_duration_low = 32U;
    config.construction_duration_medium = 64U;
    config.construction_duration_high = 96U;
    building::ParcelBuildingSystem system(1U, config);
    system.set_growable_asset_catalog(&catalog);
    std::vector<building::ParcelFormationInput> formation(1U);
    formation[0] = {1U, 1.0, 1U, 0.95, 0.0,
        building::BuildingUse::Residential, 1.0};
    CHECK(system.rebuild_dirty(formation) == 1U && system.parcels().size() == 1U);
    std::vector<building::ParcelDevelopmentInput> input(1U);
    input[0].demand[0] = 1.0;
    input[0].land_value = 0.20;
    input[0].accessibility = 0.20;
    input[0].civic_quality = 0.5;
    input[0].freight_accessibility = 0.5;
    input[0].municipality_condition = 0.5;
    for (std::uint64_t tick = 0U; tick < 80U; ++tick) (void)system.tick(tick, input, true);
    CHECK(system.buildings().size() == 1U);
    const auto stable_id = system.buildings().front().id;
    const auto* low_binding = system.asset_binding(stable_id);
    CHECK(low_binding != nullptr);
    const auto low_revision = low_binding == nullptr ? assets::AssetRevision{} : low_binding->revision;
    CHECK(system.buildings().front().development_level == building::DevelopmentDensity::Low);

    input[0].land_value = 1.0;
    input[0].accessibility = 1.0;
    input[0].rail_accessibility = 1.0;
    for (std::uint64_t tick = 80U; tick < 700U; ++tick) (void)system.tick(tick, input, true);
    CHECK(system.buildings().front().id == stable_id);
    CHECK(system.buildings().front().development_level == building::DevelopmentDensity::High);
    CHECK(system.metrics().redevelopment_count == 2U);
    const auto* high_binding = system.asset_binding(stable_id);
    CHECK(high_binding != nullptr && high_binding->revision != low_revision);
    if(high_binding==nullptr)return; // Preserve the failed check without dereferencing a missing binding.
    const auto visual_revision = graphics::growable_building_mesh_revision(system, nullptr, 700U);
    for (std::uint64_t tick = 700U; tick < 720U; ++tick) (void)system.tick(tick, input, true);
    CHECK(graphics::growable_building_mesh_revision(system, nullptr, 720U) == visual_revision);
    const auto body_revision = graphics::growable_building_body_revision(system, nullptr, 720U);
    graphics::GrowableRevisionCache revision_cache;
    CHECK(graphics::growable_building_body_revision(system, nullptr, 720U, &revision_cache) == body_revision);
    CHECK(graphics::growable_building_body_revision(system, nullptr, 720U, &revision_cache) == body_revision);
    {
        terrain::TerrainConfig terrain_config;
        terrain_config.fixture = terrain::TerrainFixture::Flat;
        terrain::TerrainHeightfield ground(terrain_config);
        const building::ParcelFootprint footprint{10.0, 10.0, 4.0, 4.0, 0.0};
        revision_cache.prepare(&ground);
        const auto before = revision_cache.sample(&ground, 1U, footprint);
        CHECK(before.placement_height == graphics::sample_building_grounding(&ground, 10, 10, 0, 4, 4).placement_height);
        // A remote page must not change this foundation, while the nearby
        // page and a moved footprint must still follow the authoritative terrain.
        auto& remote = ground.ensure_resident({8, 8});
        std::fill(remote.heights.begin(), remote.heights.end(), 5.0F);
        remote.edited = true;
        ++remote.version;
        revision_cache.prepare(&ground);
        const auto after_remote = revision_cache.sample(&ground, 1U, footprint);
        CHECK(after_remote.placement_height == before.placement_height);
        CHECK(after_remote.placement_height == graphics::sample_building_grounding(&ground, 10, 10, 0, 4, 4).placement_height);
        auto& page = ground.ensure_resident({0, 0});
        std::fill(page.heights.begin(), page.heights.end(), 8.0F);
        page.edited = true;
        ++page.version;
        revision_cache.prepare(&ground);
        const auto after = revision_cache.sample(&ground, 1U, footprint);
        CHECK(after.placement_height != before.placement_height);
        CHECK(after.placement_height == graphics::sample_building_grounding(&ground, 10, 10, 0, 4, 4).placement_height);
        const building::ParcelFootprint moved{40.0, 40.0, 4.0, 4.0, 0.37};
        const auto moved_sample = revision_cache.sample(&ground, 1U, moved);
        CHECK(moved_sample.placement_height == graphics::sample_building_grounding(&ground, 40, 40, .37, 4, 4).placement_height);
        CHECK(revision_cache.sample(&ground, 1U, footprint).placement_height == after.placement_height);
        std::fill(page.heights.begin(), page.heights.end(), 0.0F);
        ++page.version;
        ground.notify_render_content_changed();
        revision_cache.prepare(&ground);
        const auto undone = revision_cache.sample(&ground, 1U, footprint);
        CHECK(undone.placement_height == before.placement_height);
        CHECK(undone.placement_height == graphics::sample_building_grounding(&ground, 10, 10, 0, 4, 4).placement_height);
        const building::ParcelFootprint seam{ground.page_extent() - 0.5, 10.0, 4.0, 4.0, 0.37};
        const auto seam_before = revision_cache.sample(&ground, 2U, seam);
        auto& neighbour = ground.ensure_resident({1, 0});
        std::fill(neighbour.heights.begin(), neighbour.heights.end(), 6.0F);
        neighbour.edited = true;
        ++neighbour.version;
        revision_cache.prepare(&ground);
        const auto seam_after = revision_cache.sample(&ground, 2U, seam);
        CHECK(seam_after.placement_height != seam_before.placement_height);
        CHECK(seam_after.placement_height == graphics::sample_building_grounding(&ground,
            seam.center_x, seam.center_z, seam.rotation, seam.width, seam.depth).placement_height);
        CHECK(graphics::growable_building_body_revision(system, &ground, 720U, &revision_cache) ==
            graphics::growable_building_body_revision(system, &ground, 720U));
        terrain::TerrainHeightfield replacement(terrain_config);
        revision_cache.prepare(&replacement);
        CHECK(revision_cache.sample(&replacement, 1U, footprint).placement_height == before.placement_height);
        revision_cache.prepare(nullptr);
        for (std::uint64_t id = 0U; id < 33000U; ++id)
            (void)revision_cache.sample(nullptr, id, footprint);
        CHECK(revision_cache.size() == 32768U);
        CHECK(revision_cache.sample(nullptr, 1U, footprint).placement_height ==
            graphics::sample_building_grounding(nullptr, 10, 10, 0, 4, 4).placement_height);
    }
    auto* body_entity = system.find(building::BuildingReference{stable_id, system.buildings().front().generation});
    CHECK(body_entity != nullptr);
    if (body_entity != nullptr) {
        const auto original_occupancy = body_entity->residential_occupancy;
        body_entity->residential_occupancy = 0.0;
        CHECK(graphics::growable_building_body_revision(system, nullptr, 720U) == body_revision);
        body_entity->residential_occupancy = original_occupancy;
        ++body_entity->floor_count;
        CHECK(graphics::growable_building_body_revision(system, nullptr, 720U) != body_revision);
        CHECK(graphics::growable_building_body_revision(system, nullptr, 720U, &revision_cache) ==
            graphics::growable_building_body_revision(system, nullptr, 720U));
        --body_entity->floor_count;
        const auto original_lifecycle = body_entity->lifecycle;
        body_entity->lifecycle = building::BuildingLifecycleState::Demolished;
        CHECK(graphics::growable_building_body_revision(system, nullptr, 720U) != body_revision);
        body_entity->lifecycle = original_lifecycle;
        CHECK(graphics::growable_building_body_revision(system, nullptr, 720U) == body_revision);
    }
    graphics::RoadRenderMesh night_mesh;
    graphics::GrowableBuildingMeshMetrics night_metrics{};
    std::string night_mesh_error;
    CHECK(graphics::build_growable_building_mesh(system, catalog,
        std::filesystem::current_path()/"bin"/"assets", nullptr, 720U,
        night_mesh, &night_metrics, &night_mesh_error));
    CHECK(!night_mesh.vertices.empty() && night_metrics.authored_buildings==1U);
    CHECK(night_metrics.rendered_building_ids ==
        std::vector<building::BuildingId>{stable_id});
    CHECK(night_metrics.dressed_props == 1U); // Only the permanent support foundation is added to the authored site.
    graphics::RoadRenderMesh compact_city_mesh;
    graphics::GrowableBuildingMeshMetrics compact_city_metrics;
    CHECK(graphics::build_growable_building_mesh(system, catalog,
        std::filesystem::current_path()/"bin"/"assets", nullptr, 720U,
        compact_city_mesh, &compact_city_metrics, &night_mesh_error,
        {true, 1'000'000.0, 1'000'000.0, 260.0}));
    CHECK(compact_city_metrics.compact_buildings == 1U);
    CHECK(compact_city_metrics.rendered_building_ids == night_metrics.rendered_building_ids);
    CHECK(compact_city_mesh.vertices.size() < night_mesh.vertices.size());
    CHECK(compact_city_metrics.skipped_limits == 0U);
    // Compact templates must never poison the full-detail cache on returning.
    graphics::RoadRenderMesh restored_city_mesh;
    CHECK(graphics::build_growable_building_mesh(system, catalog,
        std::filesystem::current_path()/"bin"/"assets", nullptr, 720U,
        restored_city_mesh, nullptr, &night_mesh_error));
    CHECK(restored_city_mesh.vertices.size() == night_mesh.vertices.size());
    CHECK(restored_city_mesh.indices == night_mesh.indices);
    const auto fallback_catalog=graphics::BuildingAssetCatalog::make_procedural_generalized();
    const std::vector<building::BuildingId> omitted_authored;
    const auto omitted_pages=graphics::project_parcel_buildings(system,
        fallback_catalog,720U,nullptr,nullptr,&omitted_authored);
    const auto emitted_pages=graphics::project_parcel_buildings(system,
        fallback_catalog,720U,nullptr,nullptr,&night_metrics.rendered_building_ids);
    std::size_t omitted_count=0, emitted_count=0;
    for (const auto& page:omitted_pages) omitted_count+=page.instances.size();
    for (const auto& page:emitted_pages) emitted_count+=page.instances.size();
    CHECK(omitted_count==1U && emitted_count==0U);
    const auto rendered_id = night_metrics.rendered_building_ids.front();
    for (const auto ids : {
            std::vector<building::BuildingId>{0U, rendered_id, rendered_id, std::numeric_limits<building::BuildingId>::max()},
            std::vector<building::BuildingId>{std::numeric_limits<building::BuildingId>::max(), rendered_id, 0U, rendered_id}}) {
        const auto pages = graphics::project_parcel_buildings(system,
            fallback_catalog, 720U, nullptr, nullptr, &ids);
        std::size_t count = 0;
        for (const auto& page : pages) count += page.instances.size();
        CHECK(count == emitted_count);
    }
    // The revised catalogue owns these details; adding the old lot-envelope
    // accessories again would float them beside setback/paired upper wings.
    const auto* high_document=catalog.resolve(high_binding->revision);
    CHECK(high_document!=nullptr);
    if (high_document) {
        CHECK(assets::residential_rebuilds::owns_lot(*high_document));
        // New construction binds the current immutable revision; old saves
        // must still resolve the archived revision2 for this same stable UUID.
        const auto current_asset=std::find_if(catalog.assets().begin(),catalog.assets().end(),
            [&](const auto& asset){return asset.revision.id==high_binding->revision.id;});
        CHECK(current_asset!=catalog.assets().end());
        if(current_asset!=catalog.assets().end())
            CHECK(high_binding->revision==current_asset->revision && high_binding->scale==1.F);
        CHECK(catalog.resolve({high_binding->revision.id,2U})!=nullptr);
        // Per-plan openings, stairs, balcony support and roof geometry are
        // verified on the actual meshes by residential_rebuild_review.
        CHECK(std::any_of(high_document->objects.begin(),high_document->objects.end(),
            [](const auto& o){return o.name.starts_with("Domestic ");}));
    }
    CHECK(night_metrics.facade_cornice_props == 0U);
    CHECK(night_metrics.residential_balcony_props == 0U);
    CHECK(std::all_of(night_mesh.vertices.begin(),night_mesh.vertices.end(),
        [](const auto& vertex){return (vertex.asset_material&(1U<<22U))!=0U;}));
    CHECK(night_mesh.vertices.size() <= 1'000'000U &&
        night_mesh.indices.size() <= 3'000'000U);
    std::array<graphics::BuildingDataOverlayChunk, 1U> overlay_colors{};
    for (auto& color : overlay_colors.front())
        color = {0.12F, 0.68F, 0.44F, 0.82F};
    graphics::RoadRenderMesh data_overlay;
    std::string data_overlay_error;
    CHECK(graphics::build_growable_building_data_overlay_mesh(system, catalog,
        std::filesystem::current_path()/"bin"/"assets", nullptr, 720U,
        overlay_colors, std::nullopt, data_overlay, &data_overlay_error));
    CHECK(!data_overlay.vertices.empty() && !data_overlay.indices.empty());
    CHECK(data_overlay.vertices.size() < night_mesh.vertices.size());
    CHECK(std::all_of(data_overlay.vertices.begin(), data_overlay.vertices.end(),
        [](const auto& vertex) {
            return vertex.color[0] == 0.12F && vertex.color[1] == 0.68F &&
                vertex.color[2] == 0.44F && vertex.color[3] == 0.82F &&
                vertex.road_profile == 0U && vertex.road_flags == 0U &&
                vertex.asset_material == graphics::data_overlay_material_marker;
        }));
    // Dressing is derived solely from the building seed, asset revision and
    // parcel geometry. Rebuilding the same world/tick must not reshuffle the
    // service props or alter their index topology.
    graphics::RoadRenderMesh repeat_mesh;
    graphics::GrowableBuildingMeshMetrics repeat_metrics{};
    std::string repeat_mesh_error;
    CHECK(graphics::build_growable_building_mesh(system, catalog,
        std::filesystem::current_path()/"bin"/"assets", nullptr, 720U,
        repeat_mesh, &repeat_metrics, &repeat_mesh_error));
    CHECK(repeat_mesh.vertices.size() == night_mesh.vertices.size());
    CHECK(repeat_mesh.indices.size() == night_mesh.indices.size());
    CHECK(repeat_mesh.indices == night_mesh.indices);
    CHECK(repeat_metrics.facade_cornice_props ==
        night_metrics.facade_cornice_props);
    CHECK(repeat_metrics.roof_coping_props ==
        night_metrics.roof_coping_props);
    CHECK(repeat_metrics.residential_balcony_props ==
        night_metrics.residential_balcony_props);
    CHECK(repeat_metrics.rendered_building_ids ==
        night_metrics.rendered_building_ids);
    CHECK(repeat_mesh.vertices.size() <= 1'000'000U &&
        repeat_mesh.indices.size() <= 3'000'000U);
    // Probe variation seeds: authored details must not acquire duplicate
    // generic rooftop equipment, fences or detached exterior stair flights.
    auto* seeded_building = system.find(building::BuildingReference{
        stable_id, system.buildings().front().generation});
    CHECK(seeded_building != nullptr);
    unsigned phase2_families_seen = 0U;
    if (seeded_building != nullptr) {
        const auto original_seed = seeded_building->variation_seed;
        bool saw_solar = false;
        bool saw_fence = false;
        bool saw_stair = false;
        bool saw_coping = false;
        for (std::uint64_t seed = 1U; seed <= 32U; ++seed) {
            seeded_building->variation_seed = 0x5048415345320000ULL + seed;
            graphics::RoadRenderMesh variant_mesh;
            graphics::GrowableBuildingMeshMetrics variant_metrics{};
            std::string variant_error;
            CHECK(graphics::build_growable_building_mesh(system, catalog,
                std::filesystem::current_path()/"bin"/"assets", nullptr, 720U,
                variant_mesh, &variant_metrics, &variant_error));
            saw_solar = saw_solar || variant_metrics.solar_panel_props > 0U;
            saw_fence = saw_fence || variant_metrics.roof_fence_props > 0U;
            saw_stair = saw_stair || variant_metrics.emergency_stair_props > 0U;
            saw_coping = saw_coping || variant_metrics.roof_coping_props > 0U;
            phase2_families_seen = static_cast<unsigned>(saw_solar) +
                static_cast<unsigned>(saw_fence) + static_cast<unsigned>(saw_stair);
            CHECK(variant_mesh.vertices.size() <= 1'000'000U &&
                variant_mesh.indices.size() <= 3'000'000U);
        }
        CHECK(!saw_coping);
        seeded_building->variation_seed = original_seed;
    }
    CHECK(phase2_families_seen == 0U);

    // Every industrial catalogue model owns its services. Exercise the actual
    // saved binding/runtime path across seeds, not only the preview document.
    for (const auto industrial:assets::industrial_rebuilds::indices) {
        auto fixture=system.capture_persistent_state();
        fixture.metrics.state_hash=0U; // Deliberately synthesized render fixture.
        fixture.asset_bindings.front().revision=catalog.assets()[industrial].revision;
        fixture.asset_bindings.front().scale=1.0F;
        fixture.parcels.front().footprint.width=catalog.assets()[industrial].document.growable.footprint_width;
        fixture.parcels.front().footprint.depth=catalog.assets()[industrial].document.growable.footprint_depth;
        fixture.parcels.front().area=fixture.parcels.front().footprint.width*fixture.parcels.front().footprint.depth;
        fixture.parcels.front().land_use=building::BuildingUse::Industrial;
        fixture.buildings.front().land_use=building::BuildingUse::Industrial;
        fixture.buildings.front().use_shares={0,0,1,0,0};
        fixture.buildings.front().lifecycle=building::BuildingLifecycleState::Active;
        building::ParcelBuildingSystem industrial_system(0U);
        industrial_system.set_growable_asset_catalog(&catalog);
        std::string industrial_error;
        CHECK(industrial_system.restore_persistent_state(fixture,&industrial_error));
        industrial_system.set_growable_asset_catalog(&catalog);
        auto* entity=industrial_system.find(building::BuildingReference{stable_id,fixture.buildings.front().generation});
        CHECK(entity!=nullptr);
        if (entity==nullptr) continue;
        for (std::uint64_t seed=0;seed<32U;++seed) {
            entity->variation_seed=seed;
            graphics::RoadRenderMesh mesh;
            graphics::GrowableBuildingMeshMetrics metrics;
            CHECK(graphics::build_growable_building_mesh(industrial_system,catalog,
                std::filesystem::current_path()/"bin"/"assets",nullptr,720U,mesh,&metrics,&industrial_error));
            CHECK(metrics.authored_buildings==1U && metrics.missing_revisions==0U);
            CHECK(metrics.solar_panel_props==0U && metrics.roof_fence_props==0U &&
                metrics.emergency_stair_props==0U && metrics.roof_coping_props==0U);
        }
    }

    const auto path = std::filesystem::temp_directory_path() /
        "metroplex_authored_growable.mplxbuild";
    persistence::BuildingSaveError save_error{};
    CHECK(system.rename({stable_id, system.buildings().front().generation}, "New Palace"));
    CHECK(!system.rename({stable_id, system.buildings().front().generation}, "\n"));
    CHECK(persistence::save_buildings(path, system.capture_persistent_state(), &save_error));
    building::ParcelBuildingPersistentState loaded{};
    CHECK(persistence::load_buildings(path, loaded, &save_error));
    building::ParcelBuildingSystem restored(0U);
    std::string restore_error;
    CHECK(restored.restore_persistent_state(loaded, &restore_error));
    const auto* restored_binding = restored.asset_binding(stable_id);
    CHECK(restored.custom_name({stable_id, restored.buildings().front().generation}) == "New Palace");
    CHECK(restored_binding != nullptr && high_binding != nullptr &&
        restored_binding->revision == high_binding->revision &&
        restored_binding->scale == high_binding->scale);
    graphics::ParcelBuildingProjectionMetrics fallback_metrics{};
    const auto fallback_pages = graphics::project_parcel_buildings(restored,
        graphics::BuildingAssetCatalog::make_procedural_generalized(), 700U,
        &fallback_metrics);
    CHECK(!restored.authored_asset_available(stable_id) &&
        fallback_metrics.visual_buildings == 1U && !fallback_pages.empty());
    const auto restored_visual_revision =
        graphics::growable_building_mesh_revision(restored, nullptr, 720U);
    CHECK(restored.demolish({restored.buildings().front().id,
        restored.buildings().front().generation}));
    CHECK(graphics::growable_building_mesh_revision(restored, nullptr, 720U) !=
        restored_visual_revision);
    std::error_code cleanup;
    std::filesystem::remove(path, cleanup);
}

void staggered_construction_permit_tests() {
    using namespace metroplex;
    const building::ParcelBuildingConfig current_defaults{};
    CHECK(current_defaults.update_period == 20U);
    CHECK(current_defaults.maximum_starts == 5U);
    CHECK(current_defaults.construction_duration_low == 200U);
    CHECK(current_defaults.construction_duration_medium == 400U);
    CHECK(current_defaults.construction_duration_high == 800U);
    auto legacy_defaults = current_defaults;
    legacy_defaults.update_period = 1U;
    legacy_defaults.maximum_starts = 8U;
    legacy_defaults.construction_duration_low = 32U;
    legacy_defaults.construction_duration_medium = 64U;
    legacy_defaults.construction_duration_high = 96U;
    building::ParcelBuildingSystem legacy(1U, legacy_defaults);
    auto migration_target = current_defaults;
    migration_target.construction_duration_low = 400U;
    migration_target.construction_duration_medium = 800U;
    migration_target.construction_duration_high = 1500U;
    building::ParcelBuildingSystem migrated(1U, migration_target);
    std::string migration_error;
    CHECK(migrated.restore_persistent_state(legacy.capture_persistent_state(),
        &migration_error));
    CHECK(migrated.config().update_period == 20U);
    CHECK(migrated.config().maximum_starts == 5U);
    CHECK(migrated.config().construction_duration_low == migration_target.construction_duration_low);
    CHECK(migrated.config().construction_duration_medium == migration_target.construction_duration_medium);
    CHECK(migrated.config().construction_duration_high == migration_target.construction_duration_high);
    building::ParcelBuildingConfig config{};
    config.minimum_area = 16.0;
    config.minimum_frontage = 4.0;
    config.maximum_frontage = 8.0;
    config.update_period = 1U;
    config.maximum_parcel_evaluations = 256U;
    config.maximum_building_evaluations = 256U;
    // A legacy/custom high value must still be bounded by natural throughput.
    config.maximum_starts = 64U;
    config.construction_duration_low = 1000U;
    building::ParcelBuildingSystem system(1U, config);
    std::vector<building::ParcelFormationInput> formation(1U);
    formation[0].use_explicit_candidates = true;
    for (std::uint32_t index = 0U; index < 64U; ++index) {
        building::ParcelFormationInput::Candidate candidate{};
        candidate.footprint.center_x = static_cast<double>(index % 16U) * 6.0;
        candidate.footprint.center_z = static_cast<double>(index / 16U) * 7.0;
        candidate.footprint.width = 4.0;
        candidate.footprint.depth = 5.0;
        candidate.road_id = 1U;
        candidate.land_use = building::BuildingUse::Residential;
        formation[0].candidates.push_back(candidate);
    }
    CHECK(system.rebuild_dirty(formation) == 1U);
    CHECK(system.parcels().size() == 64U);
    std::vector<building::ParcelDevelopmentInput> inputs(1U);
    inputs[0].demand[0] = 1.0;
    inputs[0].land_value = 1.0;
    inputs[0].accessibility = 1.0;
    inputs[0].civic_quality = 1.0;
    inputs[0].municipality_condition = 1.0;
    std::uint64_t previous_starts = 0U;
    std::uint64_t largest_wave = 0U;
    for (std::uint64_t tick = 0U; tick < 80U; ++tick) {
        const auto result = system.tick(tick, inputs, true);
        const auto wave = result.construction_starts - previous_starts;
        largest_wave = std::max(largest_wave, wave);
        previous_starts = result.construction_starts;
    }
    CHECK(largest_wave <= 2U);
    CHECK(previous_starts == 64U);
    CHECK(system.metrics().buildings_under_construction == 64U);
}
}

int main() {
    std::cout << "core: parcel foundation\n" << std::flush;
    parcel_building_foundation_tests();
    demolition_revival_tests();
    std::cout << "core: player growable bridge\n" << std::flush;
    local_zoned_parcel_invalidation_tests();
    geographic_district_parcel_tests();
    player_growable_bridge_scenario_tests();
    std::cout << "core: starter utilities\n" << std::flush;
    starter_utility_scenario_tests();
    std::cout << "core: development scenarios\n" << std::flush;
    retained_economy_capacity_tests();
    statistical_development_scenario_tests();
    use_specific_parcel_market_tests();
    std::cout << "core: building save continuation\n" << std::flush;
    building_save_continuation_tests();
    building_fire_save_tests();
    std::cout << "core: Japanese commercial growth\n" << std::flush;
    japan_commercial_growth_tests();
    std::cout << "core: authored growable redevelopment\n" << std::flush;
    authored_growable_redevelopment_tests();
    std::cout << "core: staggered construction permits\n" << std::flush;
    staggered_construction_permit_tests();
    std::cout << "core: utilities\n" << std::flush;
    utility_phase_tests();
    std::cout << "core: shared utility node allocation\n" << std::flush;
    shared_utility_node_allocation_tests();
    std::cout << "core: freight\n" << std::flush;
    freight_phase_tests();
    std::cout << "core: transport\n" << std::flush;
    spatial_rail_demand_tests();
    rail_service_sheet_tests();
    transportation_phase_tests();
    std::cout << "core: regional/save\n" << std::flush;
    regional_phase_and_integrated_save_tests();
    if (failures == 0) std::cout << "metroplex_core_simulation_tests: all checks passed\n";
    return failures == 0 ? 0 : 1;
}
