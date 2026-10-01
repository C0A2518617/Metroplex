#include "engine/simulation/disasters.h"

#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace metroplex;
namespace {
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
}

int main() {
    try {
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
        std::cout << "Generator ageing and disaster progression PASS\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
