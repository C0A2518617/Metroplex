#include "engine/app/render_benchmark_rail_fixture.h"

#include <cstddef>
#include <cmath>
#include <string>
#include <utility>

namespace metroplex::app {

RenderBenchmarkRailFixture make_render_benchmark_rail_fixture(
    const terrain::TerrainConfig& terrain_config) {
    RenderBenchmarkRailFixture fixture;
    auto& state = fixture.persistent_state;
    const auto elevation = [&terrain_config](double x, double z) {
        return static_cast<double>(terrain::overview_height(terrain_config, x, z)) + 0.30;
    };
    const auto add_node = [&](double x, double z) {
        const auto id = state.next_node_id++;
        state.nodes.push_back({id, x, z, elevation(x, z)});
        return id;
    };
    const auto add_edge = [&](rail::RailNodeId from, rail::RailNodeId to,
                              rail::RailElevationMode mode = rail::RailElevationMode::Surface) {
        const auto& first = state.nodes[static_cast<std::size_t>(from - 1U)];
        const auto& second = state.nodes[static_cast<std::size_t>(to - 1U)];
        const double length = std::hypot(second.x - first.x, second.z - first.z);
        const double grade = length > 0.0 ? std::abs(second.elevation - first.elevation) / length : 0.0;
        const auto id = state.next_edge_id++;
        state.edges.push_back({id, from, to, length, grade, 140.0, 30.0,
            mode, mode == rail::RailElevationMode::Bridge, true, 0.0, 0.0});
        return id;
    };
    const auto add_station = [&](rail::RailNodeId node, std::string name, std::uint32_t platforms) {
        const auto& value = state.nodes[static_cast<std::size_t>(node - 1U)];
        const auto id = state.next_station_id++;
        state.stations.push_back({id, std::move(name), value.x, value.z, value.elevation, platforms});
        return id;
    };

    const auto southwest = add_node(-14000.0, -6000.0);
    const auto inner_southwest = add_node(-7000.0, -3000.0);
    const auto west_bank_south = add_node(-60.0, -4.0);
    const auto waterfront_south = add_node(40.0, -4.0);
    const auto west_bank_central = add_node(-60.0, 8.0);
    const auto central = add_node(40.0, 8.0);
    const auto waterfront_north = add_node(40.0, 28.0);
    const auto midtown = add_node(5000.0, 4500.0);
    const auto regional = add_node(12000.0, 9000.0);
    const auto northeast = add_node(22000.0, 18000.0);
    const auto northwest = add_node(-12000.0, 6500.0);
    const auto west = add_node(-6000.0, 3200.0);
    const auto east = add_node(6000.0, -2500.0);
    const auto southeast = add_node(15000.0, -6500.0);
    (void)add_edge(southwest, inner_southwest);
    (void)add_edge(inner_southwest, west_bank_south);
    (void)add_edge(west_bank_south, waterfront_south, rail::RailElevationMode::Bridge);
    (void)add_edge(waterfront_south, central);
    const auto central_to_waterfront_north = add_edge(central, waterfront_north);
    const auto waterfront_north_to_midtown = add_edge(waterfront_north, midtown);
    (void)add_edge(midtown, regional);
    (void)add_edge(regional, northeast);
    (void)add_edge(northwest, west);
    (void)add_edge(west, west_bank_central);
    (void)add_edge(west_bank_central, central, rail::RailElevationMode::Bridge);
    (void)add_edge(central, east);
    (void)add_edge(east, southeast);
    const auto central_station = add_station(central, "River Exchange", 6U);
    (void)add_station(west, "West Junction", 4U);
    const auto midtown_station = add_station(midtown, "Midtown", 4U);
    (void)add_station(regional, "Regional Central", 6U);
    state.stations.back().civic_concourse = true;
    (void)add_station(east, "East Junction", 4U);
    const auto& depot_node = state.nodes[static_cast<std::size_t>(waterfront_south - 1U)];
    fixture.depot_id = state.next_depot_id++;
    state.depots.push_back({fixture.depot_id, depot_node.x, depot_node.z, depot_node.elevation, 12U});

    // One real active service ensures the fixed renderer exercises both
    // RailNetwork::tick and RailVehicleRuntime's fixed 0.25-second motion.
    fixture.service_id = state.next_service_id++;
    fixture.active_trainsets = 1U;
    rail::RailService service{};
    service.id = fixture.service_id;
    service.name = "Fixed Renderer Active Rail";
    service.type = rail::RailServiceType::Local;
    service.state = rail::RailOperatingState::Active;
    service.depot_id = fixture.depot_id;
    service.route_edges = {central_to_waterfront_north, waterfront_north_to_midtown};
    service.stops = {central_station, midtown_station};
    service.stopping_pattern = {true, true};
    service.assigned_trainsets = fixture.active_trainsets;
    service.color_r = 0.95;
    service.color_g = 0.35;
    service.color_b = 0.10;
    state.services.push_back(std::move(service));

    fixture.vehicle_asset.id = assets::make_test_asset_uuid(0x5241494C42454E43ULL);
    fixture.vehicle_asset.name = "Fixed Renderer Rail Commuter";
    fixture.vehicle_asset.mesh_path = "models/fixed_renderer_rail_commuter.glb";
    fixture.vehicle_asset.provenance = "render-benchmark-fixture";
    fixture.vehicle_asset.materials.push_back({"body", "", 0.40F, 0.35F, 0.10F});
    return fixture;
}

} // namespace metroplex::app
