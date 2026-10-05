#include "engine/rail/rail_network.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>

using namespace metroplex;
#define CHECK(condition) do { if (!(condition)) { std::cerr << "station module check " << __LINE__ << ": " << #condition << '\n'; return 1; } } while (false)
namespace {
bool near(double a, double b) { return std::abs(a - b) < 1e-8; }
terrain::TerrainHeightfield terrain_fixture() {
    terrain::TerrainConfig config;
    config.fixture = terrain::TerrainFixture::Flat;
    config.amplitude = 0.0;
    config.water_level = -100.0;
    terrain::TerrainHeightfield terrain(config);
    (void)terrain.update_residency(0.0, 0.0, 12U);
    return terrain;
}
rail::RailStationId add(rail::RailNetwork& network, const terrain::TerrainHeightfield& terrain,
    double heading = 0.0) {
    return network.add_station(0.0, 0.0, "Local", terrain, 2U,
        rail::RailElevationMode::Surface, {}, rail::RailStationLayout::LocalThreeCar, heading);
}
}
int main() {
    using Kind = rail::RailStationModuleKind;
    using Status = rail::RailStationModuleStatus;
    const auto terrain = terrain_fixture();
    const auto definitions = rail::rail_station_module_definitions();
    CHECK(definitions.size() == 2U);
    for (const auto& definition : definitions) CHECK(rail::rail_station_valid_module_definition(definition));
    // A real custom author-data validation seam. Installation still requires a
    // registered stock template; arbitrary imports are deliberately not implied.
    auto custom = definitions.front();
    custom.key = "custom.neighbourhood-kiosk";
    custom.revision = 7U;
    std::array<rail::RailStationModuleLocalPart, 1U> parts{{
        {rail::RailStationModulePartRole::ShopShell, 0.0, 0.0, 8.0, 4.0,
            0.2, rail::RailStationModuleAccess::Unpaid, 0.16, 3.0, true}}};
    custom.length_metres = 8.0; custom.depth_metres = 4.0; custom.parts = parts;
    CHECK(rail::rail_station_valid_module_definition(custom));
    rail::RailStationModuleSlot custom_slot{9U, Kind::Shop, 12.0, 15.0, 0.6,
        "custom-public-bay", custom.key, 7U, 8.0, 4.0, rail::RailStationModuleAccess::Unpaid};
    CHECK(rail::rail_station_valid_module_slot(custom_slot, custom));
    rail::RailStation author_station{}; author_station.id = 1U;
    const auto custom_layout = rail::rail_station_resolve_module_layout(author_station, 0.2, custom, custom_slot);
    CHECK(custom_layout.component_count == 1U);
    CHECK(near(custom_layout.components.front().footprint.rotation, 0.8));
    CHECK(near(custom_layout.components.front().protected_footprint.width, 8.4));
    custom_slot.length_metres = 7.9;
    CHECK(!rail::rail_station_valid_module_slot(custom_slot, custom));
    custom_slot.length_metres = 8.0; custom_slot.definition_revision = 6U;
    CHECK(!rail::rail_station_valid_module_slot(custom_slot, custom));
    custom_slot.definition_revision = 7U; custom_slot.access = rail::RailStationModuleAccess::Paid;
    CHECK(!rail::rail_station_valid_module_slot(custom_slot, custom));
    parts[0].along_metres = std::numeric_limits<double>::quiet_NaN();
    CHECK(!rail::rail_station_valid_module_definition(custom));
    parts[0].along_metres = 0.0; parts[0].access = rail::RailStationModuleAccess::Paid;
    CHECK(!rail::rail_station_valid_module_definition(custom));

    for (const double heading : {0.0, 0.63, std::numbers::pi * 0.5}) {
        for (const std::uint64_t first_id : {1U, 2U}) {
            rail::RailNetwork network;
            auto seed = network.capture_persistent_state(); seed.next_station_id = first_id;
            CHECK(network.restore_persistent_state(seed));
            const auto id = add(network, terrain, heading);
            CHECK(id == first_id);
            const auto before = network.capture_persistent_state();
            const auto slots = rail::rail_station_module_slots(network.stations().front());
            CHECK(slots.size() == 2U);
            for (const auto& slot : slots)
                CHECK(rail::rail_station_valid_module_slot(slot, definitions[static_cast<std::size_t>(slot.kind)]));
            const auto old_site = rail::rail_station_site_layout(network.stations().front(), heading);
            const double side = first_id == 1U ? 1.0 : -1.0;
            const auto world = [&](double u, double v) {
                return std::array{std::cos(heading) * u - std::sin(heading) * v,
                    std::sin(heading) * u + std::cos(heading) * v};
            };
            const auto empty = world(-9.9, side * 8.9);
            const auto old_blanket = world(22.0, side * 9.0);
            const auto future = world(70.0, 5.2);
            CHECK(!rail::rail_station_site_contains_point(old_site, empty[0], empty[1]));
            CHECK(!rail::rail_station_site_contains_point(old_site, old_blanket[0], old_blanket[1]));
            CHECK(!rail::rail_station_site_contains_point(old_site, future[0], future[1]));
            const auto preview = network.preview_station_module_add(id, Kind::Shop, rail::rail_station_shop_slot);
            CHECK(preview.success() && preview.candidate && preview.module_id == 1U);
            CHECK(network.state_hash() == before.metrics.state_hash && network.stations().front().modules.empty());
            CHECK(network.preview_station_module_add(id, Kind::Shop, rail::rail_station_elevator_slot).status == Status::InvalidSlot);
            CHECK(network.preview_station_module_add(id, static_cast<Kind>(255U), 1U).status == Status::UnknownDefinition);
            CHECK(network.add_station_module(id, Kind::Shop, rail::rail_station_shop_slot).success());
            CHECK(network.state_hash() != before.metrics.state_hash && network.validate_invariants());
            CHECK(network.add_station_module(id, Kind::Shop, rail::rail_station_shop_slot).status == Status::SlotOccupied);
            CHECK(network.add_station_module(id, Kind::ElevatorSet, rail::rail_station_elevator_slot).success());
            const auto installed = network.capture_persistent_state();
            CHECK(network.add_station_module(id, Kind::ElevatorSet, rail::rail_station_elevator_slot).status == Status::UniqueAlreadyInstalled);
            CHECK(network.state_hash() == installed.metrics.state_hash);
            const auto& station = network.stations().front();
            CHECK(station.platform_capacity == before.stations.front().platform_capacity &&
                station.passenger_capacity == before.stations.front().passenger_capacity &&
                station.access == before.stations.front().access);
            CHECK(network.nodes().size() == before.nodes.size() && network.edges().size() == before.edges.size());
            for (std::size_t i = 0; i < before.nodes.size(); ++i)
                CHECK(network.nodes()[i].id == before.nodes[i].id && network.nodes()[i].x == before.nodes[i].x && network.nodes()[i].z == before.nodes[i].z);
            const auto installed_site = rail::rail_station_site_layout(station, heading);
            CHECK(rail::rail_station_site_contains_point(installed_site, empty[0], empty[1]));
            CHECK(installed_site.reservation_count == old_site.reservation_count + 13U);
            const auto shop = rail::rail_station_module_layout(station, heading, station.modules.front());
            CHECK(shop.component_count == 3U);
            const auto shell_center=world(-9.9,side*8.9);
            CHECK(near(shop.components[0].footprint.center_x,shell_center[0]) &&
                near(shop.components[0].footprint.center_z,shell_center[1]));
            CHECK(near(shop.components[0].footprint.width,10.0) &&
                near(shop.components[0].footprint.depth,3.5) &&
                near(shop.components[0].base_height_metres,.16));
            const auto lifts = rail::rail_station_module_layout(station, heading, station.modules.back());
            CHECK(std::count_if(lifts.parts().begin(), lifts.parts().end(), [](const auto& part) {
                return part.role == rail::RailStationModulePartRole::PlatformLift;
            }) == 2);
            CHECK(std::count_if(lifts.parts().begin(), lifts.parts().end(), [](const auto& part) {
                return part.role == rail::RailStationModulePartRole::EntranceLift;
            }) == 1);
            CHECK(network.extend_station(id, 305.0).success());
            CHECK(network.stations().front().modules == installed.stations.front().modules);
            const auto grown_shop = rail::rail_station_module_layout(network.stations().front(), heading, station.modules.front());
            for (std::size_t i = 0; i < shop.component_count; ++i) {
                CHECK(near(shop.components[i].footprint.center_x, grown_shop.components[i].footprint.center_x));
                CHECK(near(shop.components[i].footprint.center_z, grown_shop.components[i].footprint.center_z));
            }
            CHECK(network.preview_station_module_remove(id, 1U).success());
            CHECK(network.stations().front().modules.size() == 2U);
            CHECK(network.remove_station_module(id, 1U).success());
            CHECK(network.stations().front().next_module_id == 3U);
            CHECK(network.remove_station_module(id, 1U).status == Status::ModuleMissing);
            const auto reinstalled = network.add_station_module(id, Kind::Shop, 1U);
            CHECK(reinstalled.success() && reinstalled.module_id == 3U);
            const auto valid = network.capture_persistent_state();
            for (unsigned corruption = 0U; corruption < 6U; ++corruption) {
                auto bad = valid;
                auto& value = bad.stations.front();
                if (corruption == 0U) value.modules.front().definition_revision = 2U;
                if (corruption == 1U) value.modules.front().kind = static_cast<Kind>(255U);
                if (corruption == 2U) value.modules.front().slot_id = 99U;
                if (corruption == 3U) value.modules.back().id = value.modules.front().id;
                if (corruption == 4U) value.next_module_id = value.modules.back().id;
                if (corruption == 5U) value.civic_concourse = true;
                CHECK(!network.restore_persistent_state(bad));
                CHECK(network.state_hash() == valid.metrics.state_hash);
            }
            CHECK(network.remove_station_module(id, 2U).success());
            CHECK(network.remove_station_module(id, 3U).success());
            auto exhausted = network.capture_persistent_state();
            exhausted.stations.front().next_module_id = std::numeric_limits<rail::RailStationModuleId>::max();
            CHECK(network.restore_persistent_state(exhausted));
            CHECK(network.add_station_module(id, Kind::Shop, 1U).status == Status::IdExhausted);
        }
    }
    rail::RailNetwork unsupported;
    const auto id = unsupported.add_station(0.0, 0.0, "Central", terrain, 2U,
        rail::RailElevationMode::Surface, {}, rail::RailStationLayout::CentralTenCar);
    CHECK(unsupported.add_station_module(id, Kind::Shop, 1U).status == Status::UnsupportedStation);
    CHECK(unsupported.preview_station_module_add(999U, Kind::Shop, 1U).status == Status::StationMissing);
    std::cout << "Station module authoring, transactions and occupied-union tests passed\n";
}
