#include "engine/simulation/disasters.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <tuple>

using namespace metroplex;
namespace {
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }


void require_same_meltdown_state(const simulation::DisasterPersistentState& expected,
    const simulation::DisasterPersistentState& actual) {
    require(std::tie(expected.next_event_id, expected.next_event_cursor, expected.fire_cursor,
        expected.response_cursor) == std::tie(actual.next_event_id, actual.next_event_cursor,
        actual.fire_cursor, actual.response_cursor), "meltdown save changed system cursors");
    require(expected.events.size() == actual.events.size(), "meltdown save changed event count");
    const auto event_values = [](const simulation::DisasterEvent& e) {
        return std::tie(e.id, e.kind, e.x, e.z, e.radius, e.severity, e.started_tick, e.duration_ticks,
            e.building_cursor, e.road_cursor, e.rail_cursor, e.power_cursor,
            e.epidemic.susceptible, e.epidemic.exposed, e.epidemic.infectious, e.epidemic.recovered,
            e.epidemic.hospitalized, e.epidemic.cumulative_cases, e.epidemic.last_update_tick,
            e.coastal_chunk_cursor, e.coastal_parcel_cursor, e.coastal_buildings_done,
            e.coastal_roads_initialized, e.legacy_spatial_scan, e.source_generator_id);
    };
    for (std::size_t i = 0; i < expected.events.size(); ++i) {
        require(event_values(expected.events[i]) == event_values(actual.events[i]),
            "meltdown save changed event fields");
        require(expected.events[i].pending_targets.empty() && actual.events[i].pending_targets.empty() &&
            expected.events[i].coastal_road_candidates == actual.events[i].coastal_road_candidates,
            "meltdown acquired tsunami targets");
    }
    require(expected.disabled_generators.size() == actual.disabled_generators.size(),
        "meltdown save changed outage count");
    for (std::size_t i = 0; i < expected.disabled_generators.size(); ++i)
        require(expected.disabled_generators[i].id == actual.disabled_generators[i].id &&
            expected.disabled_generators[i].formerly_enabled == actual.disabled_generators[i].formerly_enabled,
            "meltdown save changed outage ledger");
    require(expected.closed_roads.size() == actual.closed_roads.size(), "meltdown save changed road count");
    for (std::size_t i = 0; i < expected.closed_roads.size(); ++i)
        require(std::tie(expected.closed_roads[i].id, expected.closed_roads[i].former_capacity,
            expected.closed_roads[i].former_cost) == std::tie(actual.closed_roads[i].id,
            actual.closed_roads[i].former_capacity, actual.closed_roads[i].former_cost),
            "meltdown save changed road closure");
    require(expected.stopped_services.empty() && actual.stopped_services.empty() &&
        expected.rubble.empty() && actual.rubble.empty() && expected.exploded_buildings.empty() &&
        actual.exploded_buildings.empty(), "unexpected meltdown fixture side effects");
}

void nuclear_meltdown_tests() {
    static_assert(static_cast<std::uint8_t>(power::PowerGeneratorType::Nuclear) == 3);
    static_assert(static_cast<std::uint8_t>(simulation::DisasterKind::NuclearMeltdown) == 6);
    constexpr double center = 256.0;
    constexpr std::uint64_t started = 100;
    constexpr std::uint64_t duration = static_cast<std::uint64_t>(game::realtime_ticks_per_city_month) * 6ULL;
    power::PowerNetwork network;
    require(network.add_node({1, center, center}) && network.add_node({2, center + 2000, center}),
        "reactor fixture nodes");
    require(network.add_generator({1, 1, power::PowerGeneratorType::Nuclear, 100, true}) &&
        network.add_generator({2, 2, power::PowerGeneratorType::Baseload, 80, true}), "reactor fixture generators");
    require(network.add_demand({1, 1, 100, 100, 0, 0, 100}) &&
        network.add_demand({2, 2, 80, 80, 0, 0, 80}), "reactor fixture demands");
    require(network.validate() && network.solve().delivered == 180.0, "nuclear generator must supply power");
    const auto invalid_type = static_cast<power::PowerGeneratorType>(4);
    require(!network.add_generator({3, 1, invalid_type, 100, true}), "unknown generator type accepted");
    auto invalid_power = network.capture_persistent_state();
    invalid_power.generators[0].type = invalid_type;
    require(!network.restore_persistent_state(invalid_power) && network.solve().delivered == 180.0 &&
        network.generators()[0].type == power::PowerGeneratorType::Nuclear,
        "invalid generator restore accepted or modified live power");

    simulation::DisasterSystem disaster;
    const auto initial_generation = network.network_generation();
    require(!disaster.trigger(simulation::DisasterKind::NuclearMeltdown, center, center, 1000, 1, started),
        "generic trigger accepted source-free meltdown");
    require(!disaster.trigger_meltdown(999, 1, started, network) &&
        !disaster.trigger_meltdown(2, 1, started, network), "meltdown accepted missing or non-nuclear generator");
    for (const double severity : {0.0, -0.1, 1.01, std::numeric_limits<double>::quiet_NaN(),
            std::numeric_limits<double>::infinity()})
        require(!disaster.trigger_meltdown(1, severity, started, network), "invalid meltdown severity accepted");
    auto unusable = network;
    require(unusable.set_generator_enabled(1, false) &&
        !disaster.trigger_meltdown(1, 1, started, unusable), "disabled reactor accepted");
    unusable = network;
    require(unusable.set_generator_capacity(1, 0) &&
        !disaster.trigger_meltdown(1, 1, started, unusable), "zero-capacity reactor accepted");
    unusable = network;
    require(unusable.fail_generator(1) && !disaster.trigger_meltdown(1, 1, started, unusable),
        "already failed reactor accepted");
    require(disaster.events().empty() && disaster.disabled_generators().empty() &&
        disaster.capture_persistent_state().next_event_id == 1 && network.network_generation() == initial_generation,
        "rejected meltdown mutated state");

    require(disaster.trigger_meltdown(1, 1, started, network), "nuclear meltdown trigger");
    const auto event = disaster.events()[0];
    require(event.kind == simulation::DisasterKind::NuclearMeltdown && event.source_generator_id == 1 &&
        event.x == center && event.z == center && event.radius == 1000.0 &&
        event.started_tick == started && event.duration_ticks == duration, "meltdown source, center, or duration");
    require(!network.generators()[0].enabled && network.generators()[0].failed &&
        network.generators()[0].condition == 0.0 && network.solve().demand_services[0].delivered == 0.0 &&
        network.solve().delivered == 80.0, "reactor must fail and stop output immediately");
    require(disaster.disabled_generators().size() == 1 && disaster.disabled_generators()[0].id == 1 &&
        disaster.disabled_generators()[0].formerly_enabled, "reactor outage ledger missing");
    const auto triggered_state = disaster.capture_persistent_state();
    require(!disaster.trigger_meltdown(1, 1, started + 1, network), "reactor received duplicate meltdown");
    require(disaster.power_repair_blocked(1) && !disaster.power_repair_blocked(2) &&
        !disaster.repair_power(1, network), "active meltdown allowed reactor repair");
    require_same_meltdown_state(triggered_state, disaster.capture_persistent_state());

    require(disaster.health_stress_at(center, center, started - 1) == 0.0 &&
        disaster.healthcare_load_at(center, center, started - 1) == 0.0, "fallout predates meltdown");
    require(disaster.health_stress_at(center, center, started) == 1.0 &&
        disaster.health_stress_at(center + 500, center, started) == 0.5 &&
        disaster.health_stress_at(center + 300, center + 400, started) == 0.5,
        "fallout must decay radially from reactor");
    require(disaster.health_stress_at(center + 1000, center, started) == 0.0 &&
        disaster.health_stress_at(center + 1001, center, started) == 0.0 &&
        disaster.healthcare_load_at(center + 1001, center, started) == 0.0, "fallout escaped bounded radius");
    double previous_stress = 2.0, previous_load = 2.0;
    for (std::uint64_t month = 0; month <= 6; ++month) {
        const auto tick = started + month * game::realtime_ticks_per_city_month;
        const double stress = disaster.health_stress_at(center, center, tick);
        const double load = disaster.healthcare_load_at(center, center, tick);
        require(stress >= 0.0 && stress <= 1.0 && stress < previous_stress &&
            load >= 0.0 && load <= 1.0 && load < previous_load && std::abs(load - 0.65 * stress) < 1.0e-12,
            "six-month fallout or healthcare load did not decay monotonically");
        previous_stress = stress; previous_load = load;
    }
    require(previous_stress == 0.0 && previous_load == 0.0 &&
        disaster.health_stress_at(center, center, started + duration + 1) == 0.0,
        "fallout persists beyond six city months");

    // More than one building batch proves cursors survive a mid-scan save.
    building::ParcelBuildingSystem buildings(1);
    std::array<building::ParcelFormationInput, 1> formation;
    formation[0].use_explicit_candidates = true;
    for (unsigned z = 0; z < 6; ++z) for (unsigned x = 0; x < 6; ++x)
        formation[0].candidates.push_back({{center - 40 + 16 * x, center - 40 + 16 * z, 12, 12, 0},
            1, building::BuildingUse::Residential, 1, 1, 1, 0});
    for (const double offset : {120.0, 500.0, 2000.0})
        formation[0].candidates.push_back({{center + offset, center, 12, 12, 0},
            1, building::BuildingUse::Residential, 1, 1, 1, 0});
    require(buildings.rebuild_dirty(formation) == 1 && buildings.parcels().size() == 39,
        "meltdown building fixture parcels");
    for (const auto& parcel : buildings.parcels()) {
        building::BuildingEntity prototype;
        prototype.asset_id = 1;
        prototype.floor_area = 144;
        prototype.lifecycle = building::BuildingLifecycleState::Active;
        require(buildings.create_building({parcel.id, parcel.generation}, prototype).id != 0,
            "meltdown building fixture creation");
    }
    terrain::TerrainConfig terrain_config;
    terrain_config.fixture = terrain::TerrainFixture::Flat;
    terrain::TerrainHeightfield terrain(terrain_config);
    transport::RoadNetworkSource roads;
    require(roads.add_node({1, {center - 10, center}, {}}) &&
        roads.add_node({2, {center + 10, center}, {}}) &&
        roads.add_node({3, {center + 1990, center}, {}}) &&
        roads.add_node({4, {center + 2010, center}, {}}), "meltdown road fixture nodes");
    transport::RoadSourceSegment near_segment, far_segment;
    near_segment.id = 1; near_segment.from_node = 1; near_segment.to_node = 2;
    far_segment.id = 2; far_segment.from_node = 3; far_segment.to_node = 4;
    require(roads.add_segment(near_segment) && roads.add_segment(far_segment), "meltdown road fixture segments");
    const auto far_road = *roads.find_segment(2);
    rail::RailNetwork rail;
    const auto first = disaster.advance(started + 1, buildings, roads, rail, network, terrain);
    require(first.buildings_damaged == 32 && disaster.events()[0].building_cursor == 32 &&
        first.roads_closed == 1, "meltdown damage was not bounded to one scan batch");
    const double first_condition = buildings.buildings()[0].condition;
    require(first_condition < 1.0 && first_condition > 0.0, "nearby building was not damaged");
    const auto saved = disaster.capture_persistent_state();
    simulation::DisasterSystem resumed;
    power::PowerNetwork resumed_power;
    building::ParcelBuildingSystem resumed_buildings(0);
    transport::RoadNetworkSource resumed_roads;
    require(resumed.restore_persistent_state(saved) &&
        resumed_power.restore_persistent_state(network.capture_persistent_state()) &&
        resumed_buildings.restore_persistent_state(buildings.capture_persistent_state()) &&
        resumed_roads.restore_persistent_state(roads.capture_persistent_state()), "restore mid-meltdown city state");
    require_same_meltdown_state(saved, resumed.capture_persistent_state());
    require(resumed_power.generators()[0].type == power::PowerGeneratorType::Nuclear &&
        resumed_power.generators()[0].failed && !resumed_power.generators()[0].enabled &&
        resumed_power.solve().delivered == network.solve().delivered && !resumed.repair_power(1, resumed_power),
        "restored reactor lost failure or active repair lock");
    for (const auto tick : {started + 2, started + duration / 2}) {
        const auto before = disaster.advance(tick, buildings, roads, rail, network, terrain);
        const auto after = resumed.advance(tick, resumed_buildings, resumed_roads, rail, resumed_power, terrain);
        require(before.buildings_damaged == after.buildings_damaged && before.roads_closed == after.roads_closed &&
            before.generators_disabled == after.generators_disabled, "restored meltdown changed mutation counts");
        require_same_meltdown_state(disaster.capture_persistent_state(), resumed.capture_persistent_state());
        require(disaster.health_stress_at(center + 300, center + 400, tick) ==
            resumed.health_stress_at(center + 300, center + 400, tick) &&
            disaster.healthcare_load_at(center, center, tick) == resumed.healthcare_load_at(center, center, tick),
            "restored meltdown changed fallout continuation");
        for (std::size_t i = 0; i < buildings.buildings().size(); ++i)
            require(buildings.buildings()[i].condition == resumed_buildings.buildings()[i].condition,
                "restored meltdown changed building damage");
    }
    require(buildings.buildings()[0].condition == first_condition, "same meltdown damaged building twice");
    for (std::size_t i = 0; i < buildings.buildings().size(); ++i) {
        const auto& value = buildings.buildings()[i];
        const auto* parcel = static_cast<const building::ParcelBuildingSystem&>(buildings).find(value.parcel);
        const double distance = std::hypot(parcel->footprint.center_x - center, parcel->footprint.center_z - center);
        const double expected_damage = 0.65 * std::max(0.0, 1.0 - distance / 120.0);
        require(std::abs(value.condition - (1.0 - expected_damage)) < 1.0e-12,
            "meltdown building damage escaped 120 m radius or repeated");
    }
    require(roads.find_segment(2)->capacity == far_road.capacity &&
        roads.find_segment(2)->free_flow_cost == far_road.free_flow_cost && network.generators()[1].enabled &&
        !network.generators()[1].failed && network.solve().demand_services[1].delivered == 80.0,
        "meltdown changed distant infrastructure");

    const auto reject_state = [&](simulation::DisasterPersistentState invalid, const char* message) {
        require(!resumed.restore_persistent_state(invalid), message);
        require_same_meltdown_state(disaster.capture_persistent_state(), resumed.capture_persistent_state());
    };
    auto invalid = saved;
    invalid.events[0].source_generator_id = 0;
    reject_state(invalid, "meltdown accepted zero source id");
    invalid = saved;
    invalid.events[0].kind = simulation::DisasterKind::Earthquake;
    reject_state(invalid, "non-meltdown accepted reactor source");
    invalid = saved;
    invalid.events.push_back(invalid.events[0]);
    invalid.events.back().id = invalid.next_event_id++;
    reject_state(invalid, "duplicate meltdown source accepted");
    invalid = saved;
    invalid.disabled_generators.clear();
    reject_state(invalid, "meltdown source missing from disabled ledger accepted");
    invalid = saved;
    invalid.disabled_generators[0].id = 2;
    reject_state(invalid, "unrelated outage satisfied meltdown source ledger");
    invalid = saved;
    invalid.disabled_generators.push_back(invalid.disabled_generators[0]);
    reject_state(invalid, "duplicate disabled generator accepted");
    invalid = saved;
    invalid.events[0].kind = static_cast<simulation::DisasterKind>(7);
    reject_state(invalid, "unknown disaster kind accepted");
    invalid = saved;
    invalid.events[0].radius = 1001;
    reject_state(invalid, "unbounded meltdown radius accepted");
    invalid = saved;
    --invalid.events[0].duration_ticks;
    reject_state(invalid, "invalid meltdown duration accepted");

    require(disaster.power_repair_blocked(1) && !disaster.repair_power(1, network),
        "reactor repair unlocked before event retirement");
    disaster.advance(started + duration, buildings, roads, rail, network, terrain);
    resumed.advance(started + duration, resumed_buildings, resumed_roads, rail, resumed_power, terrain);
    require(disaster.events().empty() && resumed.events().empty() && !disaster.power_repair_blocked(1) &&
        network.generators()[0].failed && !network.generators()[0].enabled && network.solve().delivered == 80.0,
        "fallout expiry must retire event without automatically repairing reactor");
    require(disaster.repair_power(1, network) && resumed.repair_power(1, resumed_power) &&
        network.generators()[0].enabled && !network.generators()[0].failed &&
        network.generators()[0].condition == 1.0 && network.solve().delivered == 180.0 &&
        resumed_power.solve().delivered == 180.0 && disaster.disabled_generators().empty(),
        "retired meltdown repair did not restore failed reactor output");
    require_same_meltdown_state(disaster.capture_persistent_state(), resumed.capture_persistent_state());
}

void nuclear_district_exposure_tests() {
    constexpr double size = 4096.0, radius = 1000.0;
    constexpr std::uint64_t started = 100;
    constexpr std::uint64_t duration = static_cast<std::uint64_t>(game::realtime_ticks_per_city_month) * 6ULL;
    power::PowerNetwork power;
    require(power.add_node({1, 0, 0}) &&
        power.add_generator({1, 1, power::PowerGeneratorType::Nuclear, 20'000, true}), "district reactor fixture");
    simulation::DisasterSystem disaster;
    require(disaster.trigger_meltdown(1, 1, started, power), "district reactor meltdown");
    // Standard cities aggregate residents over 4096 m districts. A reactor at
    // (0,0), and nearby occupied residential positions such as (10,10), affect
    // this district even though its center lies entirely outside the fallout.
    require(disaster.health_stress_at(10, 10, started) > 0.0 &&
        disaster.health_stress_at(size * 0.5, size * 0.5, started) == 0.0,
        "district fixture does not reproduce center-sampling miss");
    const double stress = disaster.health_stress_in_area(0, 0, size, size, started);
    const double load = disaster.healthcare_load_in_area(0, 0, size, size, started);
    // Exact integral of a unit radial cone over a quarter disk: pi*r*r/12.
    const double expected = std::acos(-1.0) * radius * radius / (12.0 * size * size);
    require(stress > 0.0 && load > 0.0 && std::abs(stress - expected) < 1.0e-12 &&
        std::abs(load - 0.65 * stress) < 1.0e-12,
        "corner reactor did not contribute area-weighted district health and healthcare effects");
    for (const auto& bounds : std::array{
            std::array{-size, -size, 0.0, 0.0}, std::array{-size, 0.0, 0.0, size},
            std::array{0.0, -size, size, 0.0}})
        require(std::abs(disaster.health_stress_in_area(bounds[0], bounds[1], bounds[2], bounds[3], started) - stress) < 1.0e-12,
            "district exposure changed across reactor quadrants");
    require(std::abs(disaster.health_stress_in_area(-size * 0.5, -size * 0.5, size * 0.5, size * 0.5, started) - 4.0 * stress) < 1.0e-12,
        "district exposure failed full-disk area weighting");
    for (const auto& bounds : std::array{
            std::array{size, 0.0, 2.0 * size, size}, std::array{radius, 0.0, radius + size, size},
            std::array{800.0, 800.0, size, size}}) {
        require(disaster.health_stress_in_area(bounds[0], bounds[1], bounds[2], bounds[3], started) == 0.0 &&
            disaster.healthcare_load_in_area(bounds[0], bounds[1], bounds[2], bounds[3], started) == 0.0,
            "disjoint or tangent district received fallout");
    }
    const double sliver = disaster.health_stress_in_area(radius - 0.001, 0, size, size, started);
    require(std::isfinite(sliver) && sliver > 0.0 && sliver <= 0.001 / radius &&
        disaster.healthcare_load_in_area(radius - 0.001, 0, size, size, started) > 0.0,
        "positive edge sliver fell between area samples");
    require(disaster.health_stress_in_area(0, 0, 1, 1, started) <= 1.0 &&
        disaster.healthcare_load_in_area(0, 0, 1, 1, started) <= 0.65,
        "tiny district exceeded maximum point exposure");
    require(disaster.health_stress_in_area(0, 0, size, size, started - 1) == 0.0 &&
        std::abs(disaster.health_stress_in_area(0, 0, size, size, started + duration / 2) - 0.5 * stress) < 1.0e-12 &&
        std::abs(disaster.healthcare_load_in_area(0, 0, size, size, started + duration / 2) - 0.5 * load) < 1.0e-12 &&
        disaster.health_stress_in_area(0, 0, size, size, started + duration) == 0.0 &&
        disaster.healthcare_load_in_area(0, 0, size, size, started + duration) == 0.0,
        "district fallout did not preserve six-month decay");
    for (const auto& bounds : std::array{
            std::array{0.0, 0.0, 0.0, size}, std::array{size, 0.0, 0.0, size},
            std::array{0.0, 0.0, size, std::numeric_limits<double>::infinity()}})
        require(disaster.health_stress_in_area(bounds[0], bounds[1], bounds[2], bounds[3], started) == 0.0 &&
            disaster.healthcare_load_in_area(bounds[0], bounds[1], bounds[2], bounds[3], started) == 0.0,
            "invalid district bounds accepted");
    simulation::DisasterSystem epidemic;
    require(epidemic.trigger(simulation::DisasterKind::Epidemic, size * 0.5, size * 0.5, radius, 1, started),
        "district epidemic fixture");
    auto saved = epidemic.capture_persistent_state();
    saved.events[0].epidemic.susceptible -= 0.01;
    saved.events[0].epidemic.hospitalized = 0.01;
    require(epidemic.restore_persistent_state(saved) &&
        epidemic.health_stress_in_area(0, 0, size, size, started) == epidemic.health_stress_at(size * 0.5, size * 0.5, started) &&
        epidemic.healthcare_load_in_area(0, 0, size, size, started) == epidemic.healthcare_load_at(size * 0.5, size * 0.5, started),
        "district API changed legacy epidemic center semantics");
}
}

int main() {
    try {
        nuclear_meltdown_tests();
        nuclear_district_exposure_tests();
        power::PowerNetwork network;
        require(network.add_node({1, 0, 0}), "power node");
        require(network.add_generator({1, 1, power::PowerGeneratorType::Baseload, 100, true}), "generator");
        require(network.add_demand({1, 1, 100, 100, 0, 0, 100}), "demand");
        require(std::abs(network.solve().delivered - 100.0) < 1.0e-8, "fresh output");
        require(network.advance_generator_age(500, {1000, 0.35, 0.1}), "age generator");
        require(network.solve().delivered < 100.0 && network.solve().delivered > 60.0,
            "age must reduce delivered power");
        power::PowerNetwork restored_power;
        require(restored_power.restore_persistent_state(network.capture_persistent_state()), "restore aged power");
        require(std::abs(restored_power.solve().delivered - network.solve().delivered) < 1.0e-8,
            "aged output must survive capture/restore");
        require(network.advance_generator_age(500, {1000, 0.35, 0.1}), "age to failure");
        require(network.generators()[0].failed && network.solve().delivered == 0.0, "failed generator supplies power");
        require(network.repair_generator(1) && std::abs(network.solve().delivered - 100.0) < 1.0e-8,
            "repair must restore output");

        terrain::TerrainConfig terrain_config;
        terrain_config.fixture = terrain::TerrainFixture::Flat;
        terrain::TerrainHeightfield terrain(terrain_config);
        simulation::DisasterSystem disaster;
        require(!disaster.trigger(simulation::DisasterKind::Tsunami, 0, 0, 1000, 1, 0, &terrain),
            "tsunami accepted on waterless terrain");
        require(disaster.trigger(simulation::DisasterKind::Epidemic, 0, 0, 100, 0.8, 0, &terrain),
            "epidemic trigger");
        require(disaster.health_stress_at(0, 0, 0) > 0.0 && disaster.health_stress_at(200, 0, 0) == 0.0,
            "epidemic radius");
        require(disaster.trigger(simulation::DisasterKind::Earthquake, 0, 0, 50'000, 1, 0, &terrain),
            "earthquake trigger");
        building::ParcelBuildingSystem buildings(0);
        auto roads = transport::RoadNetworkSource::make_grid(20, 20, 1,
            transport::SyntheticNetworkProfile::Balanced, 1.0);
        rail::RailNetwork rail;
        power::PowerNetwork empty_power;
        disaster.advance(1, buildings, roads, rail, empty_power, terrain);
        auto saved = disaster.capture_persistent_state();
        require(saved.events.size() == 2 && saved.events[1].road_cursor > 0 &&
            saved.events[1].road_cursor < roads.segments().size() && !saved.closed_roads.empty(),
            "disaster must close roads incrementally");
        simulation::DisasterSystem resumed;
        require(resumed.restore_persistent_state(saved), "restore disaster progress");
        auto roads_copy = roads;
        resumed.advance(2, buildings, roads_copy, rail, empty_power, terrain);
        disaster.advance(2, buildings, roads, rail, empty_power, terrain);
        const auto expected = disaster.capture_persistent_state();
        const auto actual = resumed.capture_persistent_state();
        require(actual.events.size() == expected.events.size() &&
            actual.events[1].road_cursor == expected.events[1].road_cursor &&
            actual.closed_roads.size() == expected.closed_roads.size(),
            "save/resume changed disaster progression");
        const auto closure = actual.closed_roads.front();
        require(resumed.repair_road(closure.id, roads_copy), "repair disrupted road");
        const auto* repaired = roads_copy.find_segment(closure.id);
        require(repaired != nullptr && repaired->capacity == closure.former_capacity &&
            repaired->free_flow_cost == closure.former_cost, "repair did not restore road capacity/cost");

        simulation::DisasterSystem low_care, high_care;
        require(low_care.trigger(simulation::DisasterKind::Epidemic, 0, 0, 100, 1, 0), "low-care outbreak");
        require(high_care.trigger(simulation::DisasterKind::Epidemic, 0, 0, 100, 1, 0), "high-care outbreak");
        transport::RoadNetworkSource empty_roads;
        for (std::uint64_t tick = 20; tick <= 1200; tick += 20) {
            low_care.advance(tick, buildings, empty_roads, rail, empty_power, terrain, {},
                [](double, double) { return 0.0; });
            high_care.advance(tick, buildings, empty_roads, rail, empty_power, terrain, {},
                [](double, double) { return 1.0; });
        }
        require(low_care.events()[0].epidemic.cumulative_cases > 0.0 &&
            low_care.events()[0].epidemic.hospitalized > 0.0 &&
            high_care.events()[0].epidemic.hospitalized < low_care.events()[0].epidemic.hospitalized,
            "healthcare capacity did not reduce hospitalization");
        simulation::DisasterSystem restored_epidemic;
        require(restored_epidemic.restore_persistent_state(low_care.capture_persistent_state()),
            "restore epidemic compartments");
        for (std::uint64_t tick = 1220; tick <= 1600; tick += 20) {
            low_care.advance(tick, buildings, empty_roads, rail, empty_power, terrain, {},
                [](double, double) { return 0.0; });
            restored_epidemic.advance(tick, buildings, empty_roads, rail, empty_power, terrain, {},
                [](double, double) { return 0.0; });
        }
        require(restored_epidemic.events()[0].epidemic.infectious == low_care.events()[0].epidemic.infectious &&
            restored_epidemic.healthcare_load_at(0, 0, 1600) == low_care.healthcare_load_at(0, 0, 1600),
            "epidemic continuation changed after restore");

        terrain::TerrainConfig coastal_config;
        coastal_config.fixture = terrain::TerrainFixture::Coastal;
        terrain::TerrainHeightfield coast(coastal_config);
        transport::RoadNetworkSource coast_roads;
        require(coast_roads.add_node({1, {-600, 0}, {}}) &&
            coast_roads.add_node({2, {-590, 0}, {}}), "coastal road nodes");
        require(coast_roads.add_segment({1, 1, 2}), "coastal road segment");
        simulation::DisasterSystem tsunami;
        require(tsunami.trigger(simulation::DisasterKind::Tsunami, -1000, 0, 2000, 1, 0, &coast),
            "coastal tsunami trigger");
        tsunami.advance(1, buildings, coast_roads, rail, empty_power, coast);
        require(tsunami.closed_roads().empty() && !tsunami.events()[0].pending_targets.empty() &&
            tsunami.events()[0].coastal_roads_initialized &&
            tsunami.events()[0].coastal_road_candidates.size() == 1 &&
            simulation::tsunami_wave(tsunami.events()[0], 1).front_radius < 405.0,
            "tsunami damaged road before wavefront arrival");
        simulation::DisasterSystem resumed_tsunami;
        require(resumed_tsunami.restore_persistent_state(tsunami.capture_persistent_state()),
            "restore mid-wave pending targets");
        auto resumed_coast_roads = coast_roads;
        tsunami.advance(100, buildings, coast_roads, rail, empty_power, coast);
        resumed_tsunami.advance(100, buildings, resumed_coast_roads, rail, empty_power, coast);
        require(tsunami.closed_roads().size() == 1 && resumed_tsunami.closed_roads().size() == 1 &&
            tsunami.events()[0].pending_targets.empty() &&
            simulation::tsunami_wave(tsunami.events()[0], 100).front_radius >= 405.0,
            "tsunami wavefront/save continuation did not align with road damage");
        // F-SIM-04: Removing a closed road must allow discarding stale closure records.
        require(coast_roads.remove_segment(1) && tsunami.repair_road(1, coast_roads) &&
            tsunami.closed_roads().empty(),
            "stale closed road record persisted after road removal and repair");
        resumed_tsunami.on_road_removed(1);
        require(resumed_tsunami.closed_roads().empty(),
            "on_road_removed did not clear closed road record");
        std::cout << "Generator ageing, nuclear meltdown and disaster progression PASS\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
