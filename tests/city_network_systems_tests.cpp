#include "engine/simulation/city_network_systems.h"
#include "engine/ui/management_ui.h"

#include <cmath>
#include <iostream>
#include <limits>
#include <optional>

namespace {
using namespace metroplex;
#define CHECK(expression) do { if (!(expression)) { \
    std::cerr << "city networks check failed line " << __LINE__ << ": " << #expression << '\n'; return 1; \
} } while (false)

rail::RailNetwork playable_rail() {
    terrain::TerrainConfig config;
    config.fixture = terrain::TerrainFixture::Flat;
    config.water_level = -100.0;
    terrain::TerrainHeightfield terrain(config);
    (void)terrain.update_residency(120.0, 0.0, 8U);
    rail::RailNetwork network;
    const auto first = network.add_station(0.0, 0.0, "West", terrain, 2U,
        rail::RailElevationMode::Surface, {}, rail::RailStationLayout::LocalThreeCar);
    const auto second = network.add_station(240.0, 0.0, "East", terrain, 2U,
        rail::RailElevationMode::Surface, {}, rail::RailStationLayout::LocalThreeCar);
    const auto start = network.station_port(first, 0U, 1U), end = network.station_port(second, 0U, 0U);
    if (!start || !end) return network;
    const auto track = network.build_track({start->x, start->z, end->x, end->z}, terrain);
    if (!track.success()) return network;
    const auto depot = network.add_depot(start->x, start->z, terrain, 8U);
    const auto first_stop = network.station_stop(first, 0U), second_stop = network.station_stop(second, 0U);
    if (!first_stop || !second_stop) return network;
    const std::vector<rail::RailServiceStop> stops{
        {first, first_stop->node_id, 0U, first_stop->track_index},
        {second, second_stop->node_id, 0U, second_stop->track_index}};
    const std::vector<rail::RailEdgeId> route{track.edge};
    const auto service = network.create_service("East-West", rail::RailServiceType::Local, stops, route);
    (void)network.assign_depot(service, depot);
    (void)network.assign_trainsets(service, 1U);
    (void)network.set_service_state(service, rail::RailOperatingState::Active);
    (void)network.set_service_fare(service, 1.0);
    network.tick(1U);
    const std::vector<rail::RailDemandLocation> demand{
        {0.0, 0.0, 1000.0, 500.0, 0.0, 0.0, 0U},
        {240.0, 0.0, 0.0, 0.0, 800.0, 200.0, 1U}};
    network.update_passenger_demand(demand, 2U);
    return network;
}
}

int main() {
    using namespace metroplex;
    world::ChunkWorld world({1000U, 2U, 73U});
    economy::AggregateEconomy economy(world);
    // Independent commodity storage must neither duplicate inventory on each
    // update nor manufacture extra supply through the gateway.
    freight::LogisticsSystem storage(2U);
    auto state = storage.capture_persistent_state();
    state.config.population_demand.fill(0.0);
    state.config.industrial_demand.fill(0.0);
    state.config.production_multiplier.fill(0.0);
    state.chunks[0].inventory[0] = 100.0;
    state.metrics.state_hash = 0U;
    CHECK(storage.restore_persistent_state(state));
    CHECK(storage.tick(0U, world, economy).stable);
    CHECK(std::abs(storage.chunks()[0].inventory[0] - 98.0) < 1e-9);
    CHECK(storage.metrics().conservation_residual < 1e-9);
    CHECK(!storage.tick(0U, world, economy).updated);
    CHECK(storage.tick(8U, world, economy).stable);
    CHECK(std::abs(storage.chunks()[0].inventory[0] - 96.04) < 1e-9);
    CHECK(storage.metrics().conservation_residual < 1e-9);
    CHECK(!storage.tick(1U, world, economy).updated);

    auto roads = transport::RoadNetwork::make_grid(2U, 1U, 14U);
    const auto mapping = transport::map_chunks_to_network(world, roads);
    rail::RailNetwork empty_rail;
    const std::vector<transport::GoodsGateway> gateways{
        {1U, 0U, 10000.0, 10000.0, 10000.0, 10000.0, 1.0, 1.0, true}};
    simulation::CityNetworkSystems connected(2U);
    CHECK(connected.tick(0U, world, economy, empty_rail, roads, mapping, gateways, 0.0));
    CHECK(connected.validate_invariants());
    CHECK(connected.logistics().metrics().external_throughput > 0.0);
    CHECK(connected.rail_shares()[0] == 0.0 && connected.rail_shares()[1] == 0.0);
    const auto first_hash = connected.logistics().state_hash();
    CHECK(!connected.tick(0U, world, economy, empty_rail, roads, mapping, gateways, 0.0));
    CHECK(connected.logistics().state_hash() == first_hash);
    CHECK(!connected.tick(119U, world, economy, empty_rail, roads, mapping, gateways, 0.0));
    CHECK(connected.tick(120U, world, economy, empty_rail, roads, mapping, gateways, 0.0));

    // External gateway modes come from physical infrastructure, by ID rather
    // than input order. The logistics forecast must not post a second trade
    // to the authoritative economy, and a disconnected rail link cannot be
    // used as if it were a road.
    {
        const std::vector<transport::GoodsGateway> physical_gateways{
            {14U, 0U, 5000.0, 5000.0, 5000.0, 5000.0, 1.0, 1.0, true},
            {11U, 0U, 5000.0, 5000.0, 5000.0, 5000.0, 1.0, 1.0, true},
            {13U, 1U, 5000.0, 5000.0, 5000.0, 5000.0, 1.0, 1.0, true},
            {12U, 1U, 5000.0, 5000.0, 5000.0, 5000.0, 1.0, 1.0, true},
            {15U, 0U, 5000.0, 5000.0, 5000.0, 5000.0, 1.0, 1.0, false}};
        const std::vector<std::pair<std::uint64_t, freight::ConnectionMode>> modes{
            {13U, freight::ConnectionMode::Port}, {12U, freight::ConnectionMode::Rail},
            {14U, freight::ConnectionMode::Airport}};
        simulation::CityNetworkSystems regional(2U);
        regional.set_gateway_modes(modes);
        const auto economy_before = economy.totals();
        CHECK(regional.tick(0U, world, economy, empty_rail, roads, mapping, physical_gateways));
        const auto economy_after = economy.totals();
        CHECK(economy_after.imports == economy_before.imports);
        CHECK(economy_after.exports == economy_before.exports);
        CHECK(economy_after.cumulative_trade == economy_before.cumulative_trade);
        CHECK(economy_after.inventory == economy_before.inventory);
        CHECK(economy_after.tax_base == economy_before.tax_base);
        CHECK(regional.logistics().metrics().external_throughput > 0.0);
        CHECK(regional.logistics().metrics().conservation_residual < 1.0e-9);
        const auto check_modes = [&](const simulation::CityNetworkSystems& systems) {
            const auto actual = systems.logistics().connections();
            if (actual.size() != physical_gateways.size()) return false;
            const auto mode_of = [&](std::uint64_t id) -> std::optional<freight::ConnectionMode> {
                const auto found = std::find_if(actual.begin(), actual.end(),
                    [id](const auto& value) { return value.id == id; });
                return found == actual.end() ? std::nullopt : std::optional{found->mode};
            };
            return mode_of(11U) == freight::ConnectionMode::Road &&
                mode_of(12U) == freight::ConnectionMode::Rail &&
                mode_of(13U) == freight::ConnectionMode::Port &&
                mode_of(14U) == freight::ConnectionMode::Airport;
        };
        CHECK(check_modes(regional));
        const auto disabled = std::find_if(regional.logistics().connections().begin(),
            regional.logistics().connections().end(), [](const auto& value) { return value.id == 15U; });
        CHECK(disabled != regional.logistics().connections().end() && !disabled->enabled);

        simulation::CityNetworkSystems restored_modes(0U);
        std::string restore_error;
        CHECK(restored_modes.restore_persistent_state(regional.capture_persistent_state(), &restore_error));
        CHECK(check_modes(restored_modes)); // Saved logistics retains physical mode before the next tick.
        restored_modes.set_gateway_modes(modes); // Re-derived from the restored physical network.
        CHECK(restored_modes.tick(120U, world, economy, empty_rail, roads, mapping, physical_gateways));
        CHECK(check_modes(restored_modes));
        CHECK(restored_modes.validate_invariants());

        simulation::CityNetworkSystems rail_only(2U);
        rail_only.set_gateway_modes({{12U, freight::ConnectionMode::Rail}});
        CHECK(rail_only.tick(0U, world, economy, empty_rail, roads, mapping,
            std::span<const transport::GoodsGateway>(&physical_gateways[3], 1U)));
        CHECK(rail_only.logistics().metrics().external_throughput == 0.0);
        CHECK(rail_only.logistics().metrics().rail_freight == 0.0);
    }

    // Restoring continuation must retain policy, carried stocks, smoothing and
    // cadence; route caches are derived and may be rebuilt independently.
    simulation::CityNetworkSystems resumed(0U);
    std::string error;
    CHECK(resumed.restore_persistent_state(connected.capture_persistent_state(), &error));
    for (std::uint64_t tick = 121U; tick <= 600U; ++tick) {
        CHECK(connected.tick(tick, world, economy, empty_rail, roads, mapping, gateways, 0.7) ==
            resumed.tick(tick, world, economy, empty_rail, roads, mapping, gateways, 0.7));
        CHECK(connected.logistics().state_hash() == resumed.logistics().state_hash());
        CHECK(connected.multimodal().state_hash() == resumed.multimodal().state_hash());
    }
    CHECK(!resumed.tick(1U, world, economy, empty_rail, roads, mapping, gateways, 0.0));
    CHECK(!resumed.set_policy({-1.0, 0.5}));
    CHECK(!resumed.set_policy({0.5, std::numeric_limits<double>::quiet_NaN()}));
    auto invalid = resumed.capture_persistent_state();
    invalid.rail_shares[0] = 1.1;
    const auto intact = resumed.logistics().state_hash();
    CHECK(!resumed.restore_persistent_state(invalid, &error));
    CHECK(resumed.logistics().state_hash() == intact);

    // Reserving zero capacity is a real bottleneck. No implicit connection or
    // passenger train can silently satisfy it.
    simulation::CityNetworkSystems zero_capacity(2U);
    CHECK(zero_capacity.set_policy({0.0, 1.0}));
    CHECK(zero_capacity.tick(0U, world, economy, empty_rail, roads, mapping, gateways));
    CHECK(zero_capacity.logistics().metrics().external_throughput == 0.0);
    CHECK(zero_capacity.logistics().metrics().rail_freight == 0.0);
    CHECK(zero_capacity.logistics().metrics().shortages[0] > connected.logistics().metrics().shortages[0]);
    std::vector<land_use::LandUseLogisticsInput> inputs(2U);
    zero_capacity.merge_logistics_inputs(inputs);
    const auto availability = inputs[0].commercial_goods_accessibility;
    zero_capacity.merge_logistics_inputs(inputs);
    CHECK(inputs[0].commercial_goods_accessibility == availability);
    CHECK(availability < 1.0);
    const auto original_external = economy.external_economy();
    auto closed_external = original_external; closed_external.import_capacity = 0.0;
    economy.set_external_economy(closed_external);
    simulation::CityNetworkSystems border_closed(2U);
    CHECK(border_closed.tick(0U, world, economy, empty_rail, roads, mapping, gateways));
    for (const auto quantity : border_closed.logistics().metrics().imports) CHECK(quantity == 0.0);
    economy.set_external_economy(original_external);

    // Directed reachability is respected: gateway zero cannot ship to chunk
    // one after its outbound link is removed.
    auto isolated_roads = roads;
    const auto gateway_node = mapping.access_nodes[0];
    const auto destination_node = mapping.access_nodes[1];
    CHECK(gateway_node != destination_node);
    const auto edge = isolated_roads.find_edge(gateway_node, destination_node);
    CHECK(isolated_roads.remove_edge(edge));
    simulation::CityNetworkSystems isolated(2U);
    CHECK(isolated.tick(0U, world, economy, empty_rail, isolated_roads, mapping, gateways));
    for (const auto& flow : isolated.logistics().flows())
        CHECK(!(flow.external && flow.origin_chunk == 0U && flow.destination_chunk == 1U));

    auto rail = playable_rail();
    CHECK(rail.validate_invariants());
    CHECK(!rail.services().empty());
    CHECK(rail.demand().served > 0.0);
    simulation::CityNetworkSystems cheap(2U);
    CHECK(cheap.tick(0U, world, economy, rail, roads, mapping, gateways));
    const auto cheap_riders = cheap.multimodal().metrics().rail_ridership;
    CHECK(cheap_riders > 0.0);
    CHECK(cheap.rail_shares()[0] <= rail.demand().chunk_share[0]);
    CHECK(cheap.logistics().metrics().rail_freight == 0.0); // It is a passenger service.
    const auto service = rail.services().front().id;
    CHECK(rail.set_service_fare(service, 50.0));
    const std::vector<rail::RailDemandLocation> actual_demand{
        {0.0, 0.0, 1000.0, 500.0, 0.0, 0.0, 0U},
        {240.0, 0.0, 0.0, 0.0, 800.0, 200.0, 1U}};
    rail.update_passenger_demand(actual_demand, 2U);
    simulation::CityNetworkSystems expensive(2U);
    CHECK(expensive.tick(0U, world, economy, rail, roads, mapping, gateways));
    CHECK(expensive.multimodal().metrics().rail_ridership < cheap_riders);
    CHECK(expensive.rail_shares()[0] < cheap.rail_shares()[0]);
    CHECK(rail.set_service_state(service, rail::RailOperatingState::Suspended));
    rail.tick(2U);
    simulation::CityNetworkSystems suspended(2U);
    CHECK(suspended.tick(0U, world, economy, rail, roads, mapping, gateways));
    CHECK(suspended.rail_shares()[0] == 0.0 && suspended.rail_shares()[1] == 0.0);
    CHECK(suspended.multimodal().metrics().rail_ridership == 0.0);

    // The ordinary line-management action adds a separately commissioned
    // freight service on the existing route. It must never mint a trainset,
    // clone freight into passenger service, or produce passenger fare income.
    const auto before_variant = rail.services().size();
    const auto freight_variant = ui::apply_rail_service_edit(rail,
        ui::AddRailServiceVariantEdit{service, rail::RailServiceType::Freight});
    CHECK(freight_variant.success && freight_variant.entity_id != 0U);
    const auto freight_id = freight_variant.entity_id;
    const auto find_freight = [&]() {
        return std::find_if(rail.services().begin(), rail.services().end(),
            [freight_id](const auto& candidate) { return candidate.id == freight_id; });
    };
    CHECK(rail.services().size() == before_variant + 1U);
    CHECK(find_freight()->type == rail::RailServiceType::Freight);
    CHECK(find_freight()->state == rail::RailOperatingState::Suspended);
    CHECK(find_freight()->assigned_trainsets == 0U && find_freight()->depot_id == 0U);
    CHECK(find_freight()->line_id == rail.services().front().line_id);
    CHECK(find_freight()->route_edges == rail.services().front().route_edges);
    CHECK(find_freight()->stop_points == rail.services().front().stop_points);
    CHECK(!ui::apply_rail_service_edit(rail,
        ui::AddRailServiceVariantEdit{service, rail::RailServiceType::Freight}).success);
    CHECK(!ui::apply_rail_service_edit(rail,
        ui::AddRailServiceVariantEdit{freight_id, rail::RailServiceType::Custom}).success);
    CHECK(rail.services().size() == before_variant + 1U);
    CHECK(ui::auto_commission_rail_service(rail, freight_id).success);
    rail.tick(3U);
    CHECK(find_freight()->state == rail::RailOperatingState::Active);
    CHECK(find_freight()->assigned_trainsets == 1U && find_freight()->capacity_per_hour > 0.0);
    CHECK(rail.service_opening_status(freight_id).ready());
    rail.update_passenger_demand(actual_demand, 2U);
    CHECK(rail.demand().served == 0.0 && rail.demand().fare_per_hour == 0.0);
    CHECK(rail.demand().operating_per_hour > 0.0);
    economy.chunk_at(0U).industrial_activity = 1000.0;
    economy.chunk_at(0U).sectors[0].production = 1000.0;
    economy.chunk_at(1U).industrial_activity = 0.0;
    economy.chunk_at(1U).sectors[0].production = 0.0;
    simulation::CityNetworkSystems actual_freight(2U);
    CHECK(actual_freight.set_policy({0.0, 1.0}));
    CHECK(actual_freight.tick(0U, world, economy, rail, roads, mapping, gateways));
    CHECK(actual_freight.logistics().metrics().rail_freight > 0.0);
    CHECK(actual_freight.logistics().metrics().road_freight == 0.0);
    CHECK(actual_freight.multimodal().metrics().rail_ridership == 0.0);
    CHECK(actual_freight.validate_invariants());
    rail::RailNetwork freight_reloaded;
    CHECK(freight_reloaded.restore_persistent_state(rail.capture_persistent_state()));
    const auto restored_freight = std::find_if(freight_reloaded.services().begin(), freight_reloaded.services().end(),
        [freight_id](const auto& candidate) { return candidate.id == freight_id; });
    CHECK(restored_freight != freight_reloaded.services().end());
    CHECK(restored_freight->type == rail::RailServiceType::Freight && restored_freight->assigned_trainsets == 1U);
    CHECK(freight_reloaded.validate_invariants());
    return 0;
}
