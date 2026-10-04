#include "engine/transport/congestion_assignment.h"
#include "engine/transport/traffic_limits.h"
#include "engine/transport/transport_demand.h"
#include "engine/transport/goods_flow.h"
#include "engine/graphics/road_activity.h"
#include "engine/persistence/world_save.h"

#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <limits>
#include <map>
#include <numeric>
#include <stdexcept>

using namespace metroplex;
using namespace metroplex::transport;
namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
ChunkAccessMapping identity_mapping(std::size_t count) {
    ChunkAccessMapping result;
    result.access_nodes.resize(count);
    std::iota(result.access_nodes.begin(), result.access_nodes.end(), 0U);
    return result;
}
void finite_metrics(const CongestionMetrics& m) {
    for (const auto value : {m.max_volume_capacity, m.mean_weighted_volume_capacity,
        m.free_flow_total_cost, m.congested_total_cost, m.travel_cost_index,
        m.passenger_volume, m.freight_volume, m.total_road_equivalent_volume,
        m.max_edge_flow_change, m.mean_weighted_edge_flow_change,
        m.max_edge_cost_change, m.mean_weighted_edge_cost_change,
        m.normalized_convergence_error, m.relative_flow_movement,
        m.cost_clamped_flow, m.vc_p50, m.vc_p75, m.vc_p90, m.vc_p95, m.vc_p99})
        require(std::isfinite(value) && value >= 0.0, "nonfinite congestion metric");
    for (const auto& edge : m.top_congested_edges)
        require(std::isfinite(edge.volume_capacity) &&
            edge.volume_capacity <= maximum_volume_capacity_ratio, "unbounded top-edge V/C");
    for (const auto& iteration : m.iterations)
        require(std::isfinite(iteration.travel_cost_index) &&
            std::isfinite(iteration.mean_weighted_volume_capacity) &&
            std::isfinite(iteration.normalized_convergence_error), "nonfinite iteration");
}
void costs_stay_bounded() {
    RoadEdge edge{};
    edge.enabled = true; edge.capacity = 1.0; edge.free_flow_cost = 1.0;
    CongestionConfig config;
    require(calculate_congested_cost(edge, 2.0, config).cost == 3.4,
        "ordinary BPR formula changed");
    for (const auto capacity : {1.0, 1.0e-200, std::numeric_limits<double>::denorm_min()}) {
        edge.capacity = capacity;
        for (const auto volume : {0.0, 1.0, 1.0e12, 1.0e300}) {
            const auto cost = calculate_congested_cost(edge, volume, config);
            require(std::isfinite(cost.cost) && cost.cost >= edge.free_flow_cost &&
                cost.cost <= config.cost_ceiling, "unbounded congested cost");
            require(std::isfinite(cost.volume_capacity) &&
                cost.volume_capacity <= maximum_volume_capacity_ratio, "unbounded cost V/C");
        }
    }
    for (const auto capacity : {0.0, -1.0, std::numeric_limits<double>::infinity(),
             std::numeric_limits<double>::quiet_NaN()}) {
        edge.capacity = capacity;
        const auto cost = calculate_congested_cost(edge, 1.0e12, config);
        require(cost.invalid_capacity && std::isfinite(cost.cost), "invalid capacity escaped");
    }
    config.max_iterations = std::numeric_limits<std::uint32_t>::max();
    config.threads = 1U;
    AggregateCongestionAssignment capped(config);
    require(capped.config().max_iterations == maximum_congestion_iterations, "unbounded iterations");
    require(bounded_transport_workers(std::numeric_limits<std::size_t>::max()) ==
        maximum_transport_workers, "unbounded worker request");
}
void zero_cost_cycles_are_finite() {
    auto graph = RoadNetwork::make_grid(4, 4, 77U);
    const auto mapping = identity_mapping(graph.nodes().size());
    std::vector<double> zero_costs(graph.edges().size(), 0.0);
    std::vector<PassengerODFlow> trips{{15U, 0U, 20.0, 0.0}, {15U, 3U, 10.0, 0.0}};
    for (const auto strategy : {RoutingStrategy::OriginGrouped, RoutingStrategy::PerOD}) {
        NetworkAssignmentConfig config;
        config.strategy = strategy; config.enable_path_cache = false;
        AggregateNetworkAssignment assignment(config);
        assignment.assign(graph, mapping, trips, {}, zero_costs);
        require(assignment.validate_invariants(graph), "zero-cost cycle failed invariants");
        const auto& m = assignment.metrics();
        require(m.routed_passenger_volume == 30.0 && m.path_reconstruction_failures == 0,
            "zero-cost predecessor cycle lost a reachable trip");
        require(m.nodes_settled <= m.routing_searches * graph.nodes().size() &&
            m.edges_relaxed <= m.routing_searches * graph.edges().size(), "Dijkstra repeated settled work");
    }
}
void jam_preserves_demand_and_recovers() {
    auto graph = RoadNetwork::make_grid(3, 1, 78U);
    const auto mapping = identity_mapping(graph.nodes().size());
    for (RoadEdgeId id = 0U; id < graph.edges().size(); ++id)
        require(graph.set_capacity(id, 2.0), "bottleneck capacity");
    const std::vector<PassengerODFlow> passenger{{0, 2, 80'000'000.0, 0.0}};
    const std::vector<FreightODFlow> freight{{0, 2, economy::Sector::Food, 2'000'000.0, 0.0}};
    AggregateCongestionAssignment assignment;
    assignment.assign(graph, mapping, passenger, freight);
    require(assignment.validate_invariants(graph), "extreme jam invariant failure");
    require(assignment.metrics().routed_passenger_volume == passenger.front().quantity &&
        assignment.metrics().routed_freight_volume == freight.front().quantity, "jam deleted demand");
    require(assignment.metrics().cost_clamped_edges > 0 &&
        assignment.metrics().max_volume_capacity == maximum_volume_capacity_ratio, "jam was hidden");
    finite_metrics(assignment.metrics());
    for (const auto& stats : graph.all_segment_statistics()) {
        require(std::isfinite(stats.combined_vc) && stats.combined_vc <= maximum_volume_capacity_ratio,
            "segment report escaped bounds");
        require(graph.segment_statistics(stats.segment_id).combined_vc == stats.combined_vc,
            "segment report paths disagree");
    }
    // The same valid demand must also survive the smallest positive capacity,
    // which used to overflow the published V/C diagnostic.
    for (RoadEdgeId id = 0U; id < graph.edges().size(); ++id)
        require(graph.set_capacity(id, std::numeric_limits<double>::denorm_min()), "tiny capacity");
    assignment.assign(graph, mapping, passenger, freight);
    require(assignment.validate_invariants(graph), "subnormal capacity jam");
    finite_metrics(assignment.metrics());
    const auto jam_hash = graph.state_hash();
    assignment.assign(graph, mapping, passenger, freight);
    require(graph.state_hash() == jam_hash, "unchanged jam was automatically cleared");
    auto invalid = passenger;
    for (const auto bad : {std::numeric_limits<double>::infinity(),
            std::numeric_limits<double>::quiet_NaN(), -1.0, 1.0e300}) {
        invalid.push_back({1, 2, bad, 0.0});
        assignment.assign(graph, mapping, invalid, freight);
        require(!assignment.metrics().stable && graph.state_hash() == jam_hash,
            "rejected congestion solve partially mutated authority");
        AggregateNetworkAssignment standalone;
        standalone.assign(graph, mapping, invalid, freight);
        require(!standalone.metrics().stable && graph.state_hash() == jam_hash,
            "rejected standalone solve partially mutated authority");
        invalid.pop_back();
    }
    auto bad_mapping = mapping; bad_mapping.access_portals = {{0}, {1}, {999}};
    assignment.assign(graph, bad_mapping, passenger, freight);
    require(!assignment.metrics().stable && graph.state_hash() == jam_hash, "bad portal changed flows");
    const auto road = graph.find_edge(1, 2);
    require(graph.remove_edge(road), "close bottleneck");
    assignment.assign(graph, mapping, passenger, freight);
    require(assignment.metrics().unrouted_passenger_volume == passenger.front().quantity,
        "disconnected demand vanished");
    require(assignment.validate_invariants(graph), "closure corrupted routing state");
    graph = RoadNetwork::make_grid(3, 1, 78U);
    for (RoadEdgeId id = 0; id < graph.edges().size(); ++id)
        require(graph.set_capacity(id, 1.0e10), "repair capacity");
    assignment.assign(graph, mapping, passenger, freight);
    require(assignment.validate_invariants(graph) && assignment.metrics().travel_cost_index < 1.01,
        "repaired capacity did not recover");
}

persistence::WorldSaveState save_fixture(world::ChunkWorld& world,
    economy::AggregateEconomy& economy, const RoadNetworkSource& roads,
    const AggregateTransportDemand& transport) {
    persistence::WorldSaveState state;
    water::WaterNetwork water; water::SewageNetwork sewage; power::PowerNetwork power;
    water::PopulationUtilityLoop water_loop(world, water, sewage);
    power::PopulationPowerLoop power_loop(world, power);
    land_use::ResidentialHousingSystem housing(world);
    land_use::ZoningSystem zoning(world);
    land_use::GeneralizedLandUseSystem land_use(world, housing, economy);
    land_use::LandValueSystem land_value(world, economy, housing);
    civic::CivicServiceSystem civic(world, economy, housing, land_use);
    civic::CivicOutcomeSystem outcomes(world, civic, economy);
    state.world = world.capture_persistent_state(); state.economy = economy.capture_persistent_state();
    state.roads = roads.capture_persistent_state();
    state.terrain = terrain::TerrainHeightfield{}.capture_persistent_state();
    state.housing = housing.capture_persistent_state(); state.zoning = zoning.capture_persistent_state();
    state.land_use = land_use.capture_persistent_state(); state.land_value = land_value.capture_persistent_state();
    state.water = water.capture_persistent_state(); state.sewage = sewage.capture_persistent_state();
    state.power = power.capture_persistent_state(); state.water_loop = water_loop.capture_persistent_state();
    state.power_loop = power_loop.capture_persistent_state();
    state.migration = simulation::MigrationAttractivenessSystem(world.chunks().size()).capture_persistent_state();
    state.civic = civic.capture_persistent_state(); state.outcomes = outcomes.capture_persistent_state();
    state.transport_demand = transport.capture_persistent_state();
    state.goods_flow = AggregateGoodsFlow(world.chunks().size()).capture_persistent_state();
    state.building_development = building::BuildingDevelopmentSystem(world).capture_persistent_state();
    state.municipal_finance = finance::MunicipalFinanceSystem(world.chunks().size()).capture_persistent_state();
    return state;
}
void persistence_and_economy_stay_safe() {
    world::ChunkWorld world({80'000U, 16U, 79U});
    economy::AggregateEconomy economy(world);
    for (std::uint64_t tick = 0; tick < 4; ++tick)
        require(economy.tick(tick, economy::EconomyMode::AllHotReference).stable, "initial economy");
    auto source = RoadNetworkSource::make_grid(4, 4, 79U, SyntheticNetworkProfile::Balanced, 1.0);
    for (const auto& segment : source.segments())
        require(source.update_segment_capacity(segment.id, 1.0e-200), "source capacity");
    auto graph = RoadNetwork::compile(source);
    const auto mapping = map_chunks_to_network(world, graph);
    TransportDemandConfig config; config.update_period = 1; config.congestion.max_iterations = 4U;
    AggregateTransportDemand demand(world.chunks().size(), config);
    const std::vector<FreightODFlow> freight{{0, 15, economy::Sector::Food, 1.0e8, 0.0}};
    for (std::uint64_t tick = 4U; tick < 36U; ++tick) {
        require(demand.tick(tick, world, economy, graph, mapping, freight).stable, "jammed transport");
        require(demand.validate_invariants(), "jammed transport values");
        demand.apply_economy_feedback(economy);
        for (const auto& input : economy.firm_inputs())
            require(std::isfinite(input.accessibility) && input.accessibility >= 0.0 &&
                input.accessibility <= 1.0, "jam escaped into economy");
        require(economy.tick(tick, economy::EconomyMode::AllHotReference).stable &&
            economy.validate_invariants(), "jam corrupted economy");
    }
    const auto saved = demand.capture_persistent_state();
    AggregateTransportDemand restored(0U);
    require(restored.restore_persistent_state(saved) && restored.state_hash() == demand.state_hash(),
        "sane legacy transport state rejected or rewritten");
    const auto check_rejected = [&](const TransportDemandPersistentState& bad) {
        const auto before = restored.capture_persistent_state();
        require(!restored.restore_persistent_state(bad), "malformed save accepted");
        require(restored.state_hash() == before.metrics.state_hash &&
            restored.chunks().front().average_commute_cost == before.chunks.front().average_commute_cost &&
            restored.config().congestion.threads == before.config.congestion.threads,
            "rejected restore partially replaced authority");
    };
    auto bad = saved; bad.chunks.front().net_commuter_flow = std::numeric_limits<double>::quiet_NaN(); check_rejected(bad);
    bad = saved; bad.metrics.network_travel_cost = std::numeric_limits<double>::infinity(); check_rejected(bad);
    bad = saved; bad.config.congestion.threads = std::numeric_limits<std::size_t>::max(); check_rejected(bad);
    bad = saved; bad.config.congestion.max_iterations = std::numeric_limits<std::uint32_t>::max(); check_rejected(bad);
    bad = saved; bad.last_commute_od.push_back({0, 1, 1.0e300, 0.0}); check_rejected(bad);
    const auto graph_hash = graph.state_hash();
    auto invalid_freight = freight; invalid_freight.push_back({1, 2, economy::Sector::Food, 1.0e300, 0.0});
    require(!demand.tick(36U, world, economy, graph, mapping, invalid_freight).stable &&
        graph.state_hash() == graph_hash && demand.state_hash() == saved.metrics.state_hash,
        "rejected tick changed traffic authority");
    require(demand.restore_persistent_state(saved), "restore after rejected tick");

    auto disk_state = save_fixture(world, economy, source, demand);
    const auto directory = std::filesystem::temp_directory_path() /
        ("metroplex_gridlock_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    require(std::filesystem::create_directory(directory), "create save directory");
    struct Cleanup { std::filesystem::path path; ~Cleanup() { std::error_code ec; std::filesystem::remove_all(path, ec); } } cleanup{directory};
    persistence::SaveError error;
    const auto file = directory / "jam.mplxsave";
    if (!persistence::save_world(file, disk_state, nullptr, &error)) throw std::runtime_error("save jam: " + error.message);
    persistence::WorldSaveState loaded;
    if (!persistence::load_world(file, loaded, nullptr, &error)) throw std::runtime_error("load jam: " + error.message);
    require(persistence::authoritative_state_hash(loaded) == persistence::authoritative_state_hash(disk_state),
        "disk round-trip changed authority");
    require(restored.restore_persistent_state(loaded.transport_demand), "restore decoded jam");
    auto resumed_graph = graph;
    require(demand.tick(36U, world, economy, graph, mapping, freight).stable &&
        restored.tick(36U, world, economy, resumed_graph, mapping, freight).stable &&
        demand.state_hash() == restored.state_hash() && graph.state_hash() == resumed_graph.state_hash(),
        "loaded jam continuation diverged");
    AggregateGoodsFlow goods(world.chunks().size()); goods.refresh_transport_metrics(restored, resumed_graph);
    require(std::isfinite(goods.metrics().max_freight_vc_contribution), "freight V/C overflow");
}

void tiny_closed_pedestrian_route_terminates() {
    RoadNetworkSource source;
    require(source.add_node({1U, {0.0, 0.0}, {}}) && source.add_node({2U, {6.0, 0.0}, {}}), "short route nodes");
    RoadSourceSegment segment{};
    segment.id = 1U; segment.from_node = 1U; segment.to_node = 2U;
    segment.profile = RoadProfile::Local; segment.directionality = RoadDirectionality::TwoWay;
    segment.capacity = 300.0; segment.free_flow_cost = 1.0;
    require(source.add_segment(segment), "short route road");
    const std::vector<RoadSegmentTrafficStats> stats{{1U, 2U, 120.0, 120.0, 240.0, 1000.0, 1000.0, 1000.0}};
    graphics::RoadActivityConfig config;
    config.compact_instances = true; config.persistent_local_traffic = true;
    config.maximum_vehicles = 0U; config.minimum_pedestrians_per_origin = 3U;
    config.minimum_visible_flow = 0.0; config.boundary_fade_distance = 0.0;
    graphics::RoadActivityCache cache;
    graphics::RoadRenderBounds bounds{-50.0, -50.0, 50.0, 50.0};
    graphics::RoadActorInstanceScene scene; graphics::RoadActivityMetrics metrics;
    std::vector<std::uint64_t> original;
    for (unsigned step = 0; step < 101U; ++step) {
        static_cast<void>(graphics::build_representative_road_activity(source, stats,
            static_cast<double>(step) * 0.1, nullptr, &bounds, config, &metrics, &cache, &scene));
        require(metrics.pedestrian_count > 0U, "short route did not exercise pedestrians");
        std::vector<std::uint64_t> ids;
        for (const auto& group : scene.groups) for (const auto& actor : group.instances) {
            ids.push_back(actor.stable_id);
            require(std::isfinite(actor.speed_kmh), "invalid short-route motion");
            for (const auto value : actor.position) require(std::isfinite(value), "nonfinite short-route position");
        }
        std::sort(ids.begin(), ids.end());
        if (step == 0U) original = ids;
        else require(ids == original, "short route erased a resident to escape recursion");
    }
}
void legitimate_stopped_traffic_remains() {
    RoadNetworkSource source;
    require(source.add_node({1U, {0.0, 0.0}, {}}) && source.add_node({2U, {180.0, 0.0}, {}}),
        "dead-end nodes");
    RoadSourceSegment segment{};
    segment.id = 1U; segment.from_node = 1U; segment.to_node = 2U;
    segment.profile = RoadProfile::Local; segment.directionality = RoadDirectionality::OneWay;
    segment.capacity = 20.0; segment.free_flow_cost = 1.0;
    require(source.add_segment(segment), "dead-end road");
    const std::vector<RoadSegmentTrafficStats> stats{{1U, 1U, 240.0, 0.0, 240.0, 12.0, 0.0, 12.0}};
    graphics::RoadActivityConfig config;
    config.compact_instances = true; config.persistent_local_traffic = true;
    config.minimum_vehicles_per_origin = 6U; config.maximum_pedestrians = 0U;
    config.minimum_visible_flow = 0.0; config.boundary_fade_distance = 0.0;
    graphics::RoadActivityCache cache;
    graphics::RoadRenderBounds bounds{-50.0, -50.0, 230.0, 50.0};
    graphics::RoadActorInstanceScene scene; graphics::RoadActivityMetrics metrics;
    std::map<std::uint64_t, std::array<float, 3U>> previous;
    std::size_t count = 0U;
    for (unsigned step = 0; step <= 1800U; ++step) {
        static_cast<void>(graphics::build_representative_road_activity(source, stats,
            static_cast<double>(step) * 0.1, nullptr, &bounds, config, &metrics, &cache, &scene));
        if (step == 0U) {
            count = metrics.vehicle_count;
            require(count >= 3U, "dead-end queue did not form");
        }
        require(metrics.vehicle_count == count && metrics.resident_local_actor_count == count,
            "gridlock was cleared by deleting a car");
        std::map<std::uint64_t, std::array<float, 3U>> current;
        for (const auto& group : scene.groups) for (const auto& actor : group.instances) {
            require(std::isfinite(actor.speed_kmh) && actor.speed_kmh >= 0.0F, "nonfinite stopped speed");
            if (step > 0U) {
                const auto old = previous.find(actor.stable_id);
                require(old != previous.end(), "gridlock replaced an identity");
                const auto moved = std::hypot(actor.position[0] - old->second[0], actor.position[2] - old->second[2]);
                require(moved < 2.1, "gridlock teleported a car");
                if (step >= 1200U)
                    require(moved < 1.0e-5, "invalid road design was automatically unjammed");
            }
            current.emplace(actor.stable_id, actor.position);
        }
        previous = std::move(current);
    }
    std::cout << "one-way dead-end retained " << count << " stopped cars and their IDs for 60 seconds\n";
}

void report_bounded_scaling() {
    for (const auto side : {8U, 16U, 32U}) {
        auto graph = RoadNetwork::make_grid(side, side, 80U);
        const auto mapping = identity_mapping(graph.nodes().size());
        const std::size_t origins = 8U;
        std::vector<PassengerODFlow> trips;
        for (std::size_t origin = 0; origin < origins; ++origin)
            trips.push_back({static_cast<ChunkIndex>(origin), static_cast<ChunkIndex>(graph.nodes().size()-1U-origin), 10.0, 0.0});
        CongestionConfig config; config.max_iterations = 4U; config.enable_path_cache = false;
        AggregateCongestionAssignment assignment(config);
        assignment.assign(graph, mapping, trips, {});
        const auto low = assignment.metrics();
        for (auto& trip : trips) trip.quantity = 10'000'000.0;
        for (auto& edge : graph.edges()) edge.capacity = 1.0e-200;
        assignment.assign(graph, mapping, trips, {});
        const auto& high = assignment.metrics();
        require(assignment.validate_invariants(graph), "scaled jam invariant");
        require(high.routing_searches <= origins * config.max_iterations &&
            high.nodes_settled <= high.routing_searches * graph.nodes().size() &&
            high.edges_relaxed <= high.routing_searches * graph.edges().size(), "jam exceeded bounded graph work");
        finite_metrics(high);
        std::cout << "gridlock scaling nodes=" << graph.nodes().size() << " edges=" << graph.edges().size()
            << " low_ms=" << low.total_ms << " jam_ms=" << high.total_ms
            << " searches=" << high.routing_searches << " settled=" << high.nodes_settled
            << " relaxed=" << high.edges_relaxed << '\n';
    }
}
}
int main() {
    try {
        costs_stay_bounded(); zero_cost_cycles_are_finite(); jam_preserves_demand_and_recovers();
        persistence_and_economy_stay_safe(); tiny_closed_pedestrian_route_terminates();
        legitimate_stopped_traffic_remains(); report_bounded_scaling();
        std::cout << "gridlock numerical, bounded-work, persistence, economy and local-route tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n'; return 1;
    }
}
