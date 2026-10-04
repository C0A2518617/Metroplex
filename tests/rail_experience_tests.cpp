#include "engine/economy/aggregate_economy.h"
#include "engine/economy/flow_units.h"
#include "engine/finance/municipal_finance.h"
#include "engine/rail/rail_network.h"
#include "engine/rail/rail_vehicle_runtime.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/transport/multimodal_transport.h"
#include "engine/world/chunk_world.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace {

#define CHECK(expression) do { if (!(expression)) { \
    std::cerr << "rail experience check failed: " << #expression << '\n'; return 1; \
} } while (false)

using namespace metroplex;

terrain::TerrainHeightfield make_flat_terrain() {
    terrain::TerrainConfig config{};
    config.fixture = terrain::TerrainFixture::Flat;
    config.water_level = -100.0;
    config.sample_spacing = 1.0;
    terrain::TerrainHeightfield result(config);
    (void)result.update_residency(120.0, 60.0, 8U);
    return result;
}

struct PlayableLine {
    rail::RailNetwork network;
    rail::RailStationId first_station = 0U;
    rail::RailStationId second_station = 0U;
    rail::RailDepotId depot = 0U;
    rail::RailServiceId service = 0U;
    rail::RailEdgeId public_edge = 0U;
    rail::RailStationPort first_port{};
    rail::RailStationPort second_port{};
};

PlayableLine make_playable_line(const terrain::TerrainHeightfield& terrain) {
    PlayableLine result{};
    result.first_station = result.network.add_station(0.0, 0.0, "西駅", terrain,
        2U, rail::RailElevationMode::Surface, {},
        rail::RailStationLayout::LocalThreeCar);
    result.second_station = result.network.add_station(240.0, 0.0, "東駅", terrain,
        2U, rail::RailElevationMode::Surface, {},
        rail::RailStationLayout::LocalThreeCar);
    const auto first = result.network.station_port(result.first_station, 0U, 1U);
    const auto second = result.network.station_port(result.second_station, 0U, 0U);
    if (!first || !second) return result;
    result.first_port = *first;
    result.second_port = *second;
    const auto track = result.network.build_track({first->x, first->z,
        second->x, second->z}, terrain);
    if (!track.success()) return result;
    result.public_edge = track.edge;
    result.depot = result.network.add_depot(first->x, first->z, terrain, 8U);
    const auto first_stop = result.network.station_stop(result.first_station, 0U);
    const auto second_stop = result.network.station_stop(result.second_station, 0U);
    if (!first_stop || !second_stop) return result;
    const std::vector<rail::RailServiceStop> stops{
        {first_stop->station_id, first_stop->node_id, 0U, first_stop->track_index},
        {second_stop->station_id, second_stop->node_id, 0U, second_stop->track_index},
    };
    const std::vector<rail::RailEdgeId> route{track.edge};
    result.service = result.network.create_service("東西線",
        rail::RailServiceType::Local, stops, route);
    if (result.service == 0U ||
        !result.network.assign_depot(result.service, result.depot) ||
        !result.network.assign_trainsets(result.service, 1U)) return result;
    (void)result.network.set_service_state(result.service,
        rail::RailOperatingState::Active);
    result.network.tick(1U);
    return result;
}

const rail::RailService* find_service(const rail::RailNetwork& network,
    rail::RailServiceId id) {
    const auto found = std::find_if(network.services().begin(), network.services().end(),
        [id](const auto& service) { return service.id == id; });
    return found == network.services().end() ? nullptr : &*found;
}

} // namespace

int main() {
    auto terrain = make_flat_terrain();
    auto line = make_playable_line(terrain);
    CHECK(line.first_station != 0U && line.second_station != 0U &&
        line.depot != 0U && line.service != 0U && line.public_edge != 0U);
    CHECK(line.network.validate_invariants());
    CHECK(line.network.service_opening_status(line.service).ready());
    CHECK(find_service(line.network, line.service)->state ==
        rail::RailOperatingState::Active);

    // Opening preflight explains a formation/platform mismatch and refuses
    // to start it rather than accepting an active service that cannot stop.
    CHECK(line.network.set_service_state(line.service,
        rail::RailOperatingState::Suspended));
    auto too_long = rail::default_rail_service_motion_spec;
    too_long.train_length_metres = 70.0;
    const auto formation_hash_before = line.network.state_hash();
    CHECK(line.network.set_service_formation(line.service, too_long, 320U));
    CHECK(line.network.state_hash() != formation_hash_before);
    const auto platform_failure = line.network.service_opening_status(line.service);
    CHECK(platform_failure.status ==
        rail::RailServiceOpeningStatus::PlatformTooShortForFormation);
    CHECK(platform_failure.station_id == line.first_station);
    CHECK(platform_failure.available_metres == 65.0 &&
        platform_failure.required_metres == 70.0);
    CHECK(line.network.set_service_formation(line.service,
        rail::default_rail_service_motion_spec,
        rail::default_rail_car_count * rail::default_rail_capacity_per_car));
    CHECK(line.network.service_opening_status(line.service).ready());

    // Demolition invalidates the route without deleting its stations or
    // operating choices. The disconnected state itself is safe to save and
    // restore. Rebuilding the physical gap reconstructs the route, leaves it
    // safely suspended, and permits an explicit restart.
    CHECK(line.network.remove_edge(line.public_edge));
    const auto* disconnected = find_service(line.network, line.service);
    CHECK(disconnected != nullptr && disconnected->route_edges.empty() &&
        disconnected->state == rail::RailOperatingState::Disconnected);
    CHECK(line.network.service_opening_status(line.service).status ==
        rail::RailServiceOpeningStatus::RouteMissing);
    const auto disconnected_save = line.network.capture_persistent_state();
    rail::RailNetwork disconnected_reload;
    std::string error;
    CHECK(disconnected_reload.restore_persistent_state(disconnected_save, &error));
    CHECK(disconnected_reload.validate_invariants());
    CHECK(find_service(disconnected_reload, line.service)->state ==
        rail::RailOperatingState::Disconnected);

    const auto replacement = disconnected_reload.build_track({
        line.first_port.x, line.first_port.z,
        line.second_port.x, line.second_port.z}, terrain);
    CHECK(replacement.success() && replacement.edge != line.public_edge);
    const auto* repaired = find_service(disconnected_reload, line.service);
    CHECK(repaired != nullptr && repaired->route_edges.size() == 1U &&
        repaired->route_edges.front() == replacement.edge &&
        repaired->state == rail::RailOperatingState::Suspended);
    CHECK(disconnected_reload.service_opening_status(line.service).ready());
    CHECK(disconnected_reload.set_service_state(line.service,
        rail::RailOperatingState::Active));
    disconnected_reload.tick(2U);
    CHECK(find_service(disconnected_reload, line.service)->frequency_per_hour > 0.0);

    rail::RailVehicleRuntime runtime;
    CHECK(runtime.bind_service(disconnected_reload, line.service,
        rail::default_rail_service_motion_spec).success());
    CHECK(runtime.tick(disconnected_reload).invalid_vehicles == 0U);

    const auto repaired_save = disconnected_reload.capture_persistent_state();
    rail::RailNetwork repaired_reload;
    CHECK(repaired_reload.restore_persistent_state(repaired_save, &error));
    CHECK(repaired_reload.state_hash() == disconnected_reload.state_hash());
    CHECK(repaired_reload.service_opening_status(line.service).ready());

    // Fare and trainset edits made while trains are running survive a normal
    // save/reload and remain operational rather than resetting the service.
    CHECK(repaired_reload.set_service_fare(line.service, 3.75));
    CHECK(repaired_reload.assign_trainsets(line.service, 2U));
    CHECK(find_service(repaired_reload, line.service)->state ==
        rail::RailOperatingState::Active);
    const auto active_edit_save = repaired_reload.capture_persistent_state();
    rail::RailNetwork active_edit_reload;
    CHECK(active_edit_reload.restore_persistent_state(active_edit_save, &error));
    const auto* active_edit_service = find_service(active_edit_reload, line.service);
    CHECK(active_edit_service != nullptr && active_edit_service->state ==
        rail::RailOperatingState::Active &&
        active_edit_service->assigned_trainsets == 2U &&
        active_edit_service->fare == 3.75);
    active_edit_reload.tick(3U);
    CHECK(find_service(active_edit_reload, line.service)->frequency_per_hour > 0.0);
    repaired_reload = std::move(active_edit_reload);

    // Too many assigned formations on a short corridor produces a distinct,
    // actionable opening reason. Reducing the assignment recovers the line.
    CHECK(repaired_reload.set_service_state(line.service,
        rail::RailOperatingState::Suspended));
    CHECK(repaired_reload.assign_trainsets(line.service, 8U));
    CHECK(repaired_reload.service_opening_status(line.service).status ==
        rail::RailServiceOpeningStatus::RouteTooShortForFormation);
    CHECK(repaired_reload.assign_trainsets(line.service, 2U));
    CHECK(repaired_reload.service_opening_status(line.service).ready());

    // Keep the secondary multimodal projection consistent with each service's
    // actual fare. Product UI and finance use the native demand loop checked
    // below rather than this projection.
    world::ChunkWorld city({200'000U, 16U, 0xA11CEU});
    economy::AggregateEconomy economy(city);
    for (std::uint64_t tick = 0U; tick < 16U; ++tick)
        (void)economy.tick(tick, economy::EconomyMode::Lod);

    CHECK(repaired_reload.assign_trainsets(line.service, 1U));
    CHECK(repaired_reload.set_service_fare(line.service, 1.0));
    CHECK(repaired_reload.set_service_state(line.service,
        rail::RailOperatingState::Active));
    repaired_reload.tick(3U);

    // The product loop feeds live city locations to RailNetwork directly.
    // Its per-service fare is part of route choice and the same native result
    // supplies both the tray's hourly values and municipal rail cash flow.
    const std::vector<rail::RailDemandLocation> native_demand{
        {0.0, 0.0, 1'000.0, 500.0, 0.0, 0.0, 0U},
        {240.0, 0.0, 0.0, 0.0, 800.0, 200.0, 0U},
    };
    repaired_reload.update_passenger_demand(native_demand, 1U);
    const auto native_cheap_riders = repaired_reload.demand().served;
    const auto native_cheap_revenue = repaired_reload.demand().fare_per_hour;
    const auto* native_cheap_service = find_service(repaired_reload, line.service);
    CHECK(native_cheap_riders > 0.0 && native_cheap_revenue > 0.0);
    CHECK(native_cheap_service != nullptr && std::abs(native_cheap_revenue -
        native_cheap_service->ridership_per_hour * native_cheap_service->fare) < 1.0e-6);
    CHECK(std::abs(economy::monthly_from_hourly(repaired_reload.demand().trips) -
        (500.0 * 2.0 + 1000.0 * 0.20) * economy::days_per_city_month) < 1e-6);

    // A live operating line enters the ledger in city-month currency.
    // Compare identical cities over two years, including hourly-to-monthly
    // conversion, to catch repeated posting and explosive budget effects.
    land_use::ResidentialHousingSystem housing(city);
    land_use::GeneralizedLandUseSystem land(city, housing, economy);
    civic::CivicServiceSystem civic(city, economy, housing, land);
    transport::RoadNetworkSource roads;
    finance::MunicipalFinanceConfig finance_config;
    finance_config.accounting_period_ticks = 2400U;
    finance_config.policy_period_ticks = 2400U;
    finance_config.initial_cash = 5'000'000.0;
    finance_config.initial_reserve = 0.0;
    finance::MunicipalFinanceSystem baseline(city.chunks().size(), finance_config);
    finance::MunicipalFinanceSystem with_rail(city.chunks().size(), finance_config);
    const auto monthly_fares = economy::monthly_from_hourly(native_cheap_revenue);
    const auto monthly_costs = economy::monthly_from_hourly(repaired_reload.demand().operating_per_hour);
    with_rail.set_rail_cash_flow(monthly_fares, monthly_costs);
    for (std::uint64_t month = 0; month < 24U; ++month) {
        const auto tick = month * 2400U;
        CHECK(baseline.tick(tick, city, economy, housing, land, civic, roads).stable);
        CHECK(with_rail.tick(tick, city, economy, housing, land, civic, roads).stable);
        if (month == 0U || with_rail.metrics().unfunded_expenditure > 0.0)
            std::cout << "rail ledger month=" << month << " fares=" << monthly_fares << " costs=" << monthly_costs
                      << " revenue=" << baseline.revenue().total << " baseline cost=" << baseline.expenditure().operating_total
                      << " rail cost=" << with_rail.expenditure().operating_total << " cash=" << with_rail.cash_balance() << '\n';
        CHECK(std::abs(with_rail.revenue().total - baseline.revenue().total - monthly_fares) < 1e-6);
        CHECK(std::abs(with_rail.expenditure().operating_total -
            baseline.expenditure().operating_total - monthly_costs) < 1e-6);
        const auto cash = with_rail.cash_balance();
        CHECK(!with_rail.tick(tick, city, economy, housing, land, civic, roads).updated);
        CHECK(cash == with_rail.cash_balance());
        CHECK(with_rail.validate_invariants());
    }
    std::cout << "rail monthly balance: fares=" << monthly_fares << " costs=" << monthly_costs
              << " city revenue=" << baseline.revenue().total << '\n';
    // One short line must not dominate this 200k city's entire economy.
    CHECK(std::max(monthly_fares, monthly_costs) < baseline.revenue().total);
    CHECK(with_rail.outstanding_debt() == 0.0);
    CHECK(with_rail.cash_balance() > 0.0);

    CHECK(repaired_reload.set_service_fare(line.service, 20.0));
    repaired_reload.update_passenger_demand(native_demand, 1U);
    CHECK(repaired_reload.demand().served < native_cheap_riders);
    const auto* native_expensive_service = find_service(repaired_reload, line.service);
    CHECK(native_expensive_service != nullptr && std::abs(
        repaired_reload.demand().fare_per_hour -
        native_expensive_service->ridership_per_hour * native_expensive_service->fare) < 1.0e-6);

    CHECK(repaired_reload.set_service_fare(line.service, 1.0));
    transport::MultimodalConfig transport_config{};
    transport_config.update_period = 1U;
    transport_config.road_capacity = 20'000.0;
    transport::MultimodalTransportSystem cheap(city.chunks().size(), transport_config);
    const auto cheap_metrics = cheap.tick(0U, city, economy, repaired_reload);
    CHECK(cheap_metrics.rail_ridership > 0.0 &&
        cheap_metrics.fare_revenue > 0.0);
    CHECK(std::abs(cheap.services().front().fare_revenue -
        cheap.services().front().passengers) < 1.0e-6);

    CHECK(repaired_reload.set_service_fare(line.service, 20.0));
    transport::MultimodalTransportSystem expensive(city.chunks().size(), transport_config);
    const auto expensive_metrics = expensive.tick(0U, city, economy, repaired_reload);
    CHECK(expensive_metrics.rail_ridership > 0.0);
    CHECK(std::abs(expensive.services().front().fare_revenue -
        expensive.services().front().passengers * 20.0) < 1.0e-6);

    return 0;
}
