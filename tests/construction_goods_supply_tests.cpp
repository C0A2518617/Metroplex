#include "engine/transport/goods_flow.h"
#include "engine/transport/physical_road_access.h"
#include "engine/utilities/physical_import.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace metroplex;
using namespace metroplex::transport;
namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
struct Fixture {
    world::ChunkWorld world{{4'000, 4, 0xC05A}};
    economy::AggregateEconomy economy{world};
    land_use::ResidentialHousingSystem housing{world};
    land_use::GeneralizedLandUseSystem land_use{world, housing, economy};
    AggregateTransportDemand transport{4};
    RoadNetwork network = RoadNetwork::make_grid(2, 2, 0xC05B);
    ChunkAccessMapping mapping;
    Fixture() { mapping.access_nodes = {0, 1, 2, 3}; }
};
GoodsFlowConfig config() {
    GoodsFlowConfig c;
    c.update_period = 2;
    c.production_per_industrial_job = 0.0;
    c.commercial_demand_per_job = c.commercial_demand_per_space = 0.0;
    return c;
}
GoodsGateway gateway() {
    GoodsGateway g;
    g.id = 1; g.chunk_index = 0;
    g.import_capacity = 100'000.0;
    g.external_import_demand = 10'000.0;
    return g;
}
void live_budget_and_invalidation() {
    Fixture f;
    AggregateGoodsFlow goods(4, config());
    require(goods.add_gateway(gateway()), "add gateway");
    require(goods.construction_import_headroom(0, f.network) == 0.0, "never-updated budget");
    require(goods.tick(0, f.world, f.economy, f.land_use, f.transport, f.network, f.mapping).updated,
        "live update");
    const auto external = f.economy.external_economy().import_capacity;
    const auto cap = std::min(100'000.0 * external, 10'000.0 * external);
    require(goods.metrics().imports > 0.0, "fixture must allocate consumer imports first");
    const auto expected = std::max(0.0, cap - goods.metrics().imports);
    require(expected > 0.0 && std::abs(goods.construction_import_headroom(0, f.network) - expected) < 1e-8,
        "only unused capped allowance is construction supply");
    require(goods.construction_gateway_reachable(0, 3, f.network, f.mapping), "connected parcel");
    require(!goods.construction_gateway_reachable(0, 4, f.network, f.mapping), "invalid parcel");
    require(goods.construction_import_headroom(2, f.network) == 0.0, "wrong epoch");
    auto bad_mapping = f.mapping; bad_mapping.access_nodes[3] = 999;
    require(!goods.construction_gateway_reachable(0, 3, f.network, bad_mapping), "mapping changed");
    const auto saved = goods.capture_persistent_state();
    AggregateGoodsFlow restored(4, config());
    require(restored.restore_persistent_state(saved), "restore");
    require(restored.construction_import_headroom(0, f.network) == 0.0, "restored cache must not supply");
    require(restored.tick(2, f.world, f.economy, f.land_use, f.transport, f.network, f.mapping).updated &&
        restored.construction_import_headroom(2, f.network) > 0.0, "next live update restores availability");
    require(!goods.tick(1, f.world, f.economy, f.land_use, f.transport, f.network, f.mapping).updated &&
        goods.construction_import_headroom(0, f.network) == 0.0, "skipped tick invalidates prior supply");
    goods.tick(2, f.world, f.economy, f.land_use, f.transport, f.network, f.mapping);
    require(f.network.set_capacity(0, 500.0), "change network capacity");
    require(goods.construction_import_headroom(2, f.network) == 0.0, "network revision mismatch");
    goods.tick(4, f.world, f.economy, f.land_use, f.transport, f.network, f.mapping);
    require(goods.set_gateway_enabled(1, false) &&
        goods.construction_import_headroom(4, f.network) == 0.0, "disabled gateway invalidates supply");
    goods.tick(6, f.world, f.economy, f.land_use, f.transport, f.network, f.mapping);
    require(goods.construction_import_headroom(6, f.network) == 0.0, "disabled gateway remains unavailable");
}
void disabled_and_disconnected() {
    Fixture f;
    auto c = config(); c.enabled = false;
    AggregateGoodsFlow disabled(4, c); disabled.add_gateway(gateway());
    require(!disabled.tick(0, f.world, f.economy, f.land_use, f.transport, f.network, f.mapping).updated &&
        disabled.construction_import_headroom(0, f.network) == 0.0, "disabled goods must not supply");
    AggregateGoodsFlow disconnected(4, config()); disconnected.add_gateway(gateway());
    f.mapping.access_nodes[0] = 999;
    disconnected.tick(0, f.world, f.economy, f.land_use, f.transport, f.network, f.mapping);
    require(disconnected.construction_import_headroom(0, f.network) == 0.0 &&
        !disconnected.construction_gateway_reachable(0, 1, f.network, f.mapping), "invalid gateway access");
    f.mapping.access_nodes[0] = 0;
    // Gateway still has a valid component, but chunk 3 is isolated.
    for (RoadEdgeId edge = 0; edge < f.network.edges().size(); ++edge) {
        if (f.network.edges()[edge].from == 3 || f.network.edges()[edge].to == 3) f.network.remove_edge(edge);
    }
    disconnected.tick(2, f.world, f.economy, f.land_use, f.transport, f.network, f.mapping);
    require(!disconnected.construction_gateway_reachable(2, 3, f.network, f.mapping), "disconnected parcel");
}
void hot_connectivity_matches_cold_restore() {
    Fixture f;
    AggregateGoodsFlow hot(4, config()); hot.add_gateway(gateway());
    for (std::uint64_t tick = 0; tick < 24; tick += 2) {
        if (tick == 4) f.mapping.access_nodes[3] = 2;
        if (tick == 6) hot.set_gateway_chunk(1, 1);
        if (tick == 8) f.network.remove_edge(0);
        if (tick == 10) hot.set_gateway_enabled(1, false);
        if (tick == 12) hot.set_gateway_enabled(1, true);
        if (tick == 14) f.network.set_capacity(2, 100.0);
        AggregateGoodsFlow cold(4, config());
        require(cold.restore_persistent_state(hot.capture_persistent_state()), "cold copy");
        // Disable transport demand mutation: compare exact goods/connectivity
        // results with and without previously populated derived caches.
        TransportDemandConfig tc; tc.enabled = false;
        AggregateTransportDemand a(4, tc), b(4, tc);
        auto other_network = f.network;
        auto other_land = f.land_use;
        hot.tick(tick, f.world, f.economy, f.land_use, a, f.network, f.mapping);
        cold.tick(tick, f.world, f.economy, other_land, b, other_network, f.mapping);
        require(hot.state_hash() == cold.state_hash(), "hot/cold goods state");
        require(hot.construction_import_headroom(tick, f.network) ==
            cold.construction_import_headroom(tick, other_network), "hot/cold allowance");
        for (std::uint32_t chunk = 0; chunk < 4; ++chunk)
            require(hot.construction_gateway_reachable(tick, chunk, f.network, f.mapping) ==
                cold.construction_gateway_reachable(tick, chunk, other_network, f.mapping),
                "hot/cold reachability after mutation");
    }
}
void physical_regional_gateways() {
    Fixture f;
    RoadNetworkSource source;
    require(source.add_node({1,{0,0}}) && source.add_node({2,{100,0}}) &&
        source.add_node({3,{200,0}}) && source.add_node({4,{300,0}}), "physical nodes");
    require(source.add_segment({1,1,2,RoadProfile::Local}) &&
        source.add_segment({2,3,4,RoadProfile::Local}), "separate physical roads");
    auto network = RoadNetwork::compile(source);
    ChunkAccessMapping mapping; mapping.access_nodes = {0,0,0,0};
    AggregateGoodsFlow goods(4,config());
    auto external = gateway(); external.id = 0x40000001ULL;
    require(goods.add_gateway(external),"regional physical gateway");
    goods.set_physical_access({{external.id,1,0.0}},{{0,1,.5,1.0},{0,2,.5,1.0}});
    goods.tick(0,f.world,f.economy,f.land_use,f.transport,network,mapping);
    const double total = goods.chunks()[0].goods_demand;
    require(total > 0 && std::abs(goods.chunks()[0].imported_goods-total*.5)<1e-7,
        "a disconnected road in the same chunk receives no external goods");
    auto frontages = goods.construction_reachable_frontages(0,network);
    require(goods.construction_import_headroom(0,network)>0.0 &&
        goods.construction_gateway_reachable(0,0,network,mapping) &&
        frontages.size()==2 && frontages[0] && !frontages[1],
        "connected frontage can receive construction supplies despite an isolated neighbour");
    const std::array<PhysicalGoodsWeight,2> occupied_isolated{{{0,0},{1,0}}};
    require(goods.set_physical_weights(occupied_isolated),"update occupied frontage");
    goods.tick(2,f.world,f.economy,f.land_use,f.transport,network,mapping);
    require(goods.chunks()[0].imported_goods==0.0,
        "an empty connected lot cannot claim isolated residents' imports");
    const std::array<PhysicalGoodsWeight,2> occupied_both{{{1,0},{1,0}}};
    require(goods.set_physical_weights(occupied_both),"restore occupied frontage");
    require(source.add_segment({3,2,3,RoadProfile::Local}),"reconnect physical roads");
    network = RoadNetwork::compile(source);
    require(goods.construction_reachable_frontages(2,network).empty(),
        "old frontage permissions expire when road routing changes");
    goods.tick(4,f.world,f.economy,f.land_use,f.transport,network,mapping);
    frontages = goods.construction_reachable_frontages(4,network);
    require(std::abs(goods.chunks()[0].imported_goods-goods.chunks()[0].goods_demand)<1e-7 &&
        goods.construction_gateway_reachable(4,0,network,mapping) &&
        frontages.size()==2 && frontages[0] && frontages[1],
        "reconnecting roads restores goods and construction deliveries");
    auto second = external; second.id += 1U;
    require(goods.add_gateway(second),"second physical gateway");
    goods.set_physical_access({{external.id,1,0.0},{second.id,2,1.0}},
        {{0,1,.5,1.0},{0,2,.5,1.0}});
    goods.tick(6,f.world,f.economy,f.land_use,f.transport,network,mapping);
    require(std::abs(goods.chunks()[0].imported_goods-goods.chunks()[0].goods_demand)<1e-7,
        "two physical gateways cannot import the same demand twice");
    goods.set_physical_access({},{{0,1,.5,1.0}});
    goods.tick(8,f.world,f.economy,f.land_use,f.transport,network,mapping);
    require(goods.chunks()[0].imported_goods==0.0 && goods.construction_import_headroom(8,network)==0.0,
        "a gateway without a physical road cannot deliver goods");

    require(source.remove_segment(3),"separate two gateway components");
    network=RoadNetwork::compile(source);
    AggregateGoodsFlow separate(4,config());
    require(separate.add_gateway(external) && separate.add_gateway(second),"two separate gateways");
    separate.set_physical_access({{external.id,1,0.0},{second.id,2,1.0}},
        {{0,1,.5,1.0},{0,2,.5,1.0}});
    separate.tick(0,f.world,f.economy,f.land_use,f.transport,network,mapping);
    frontages = separate.construction_reachable_frontages(0,network);
    require(separate.construction_gateway_reachable(0,0,network,mapping) &&
        frontages.size()==2 && frontages[0] && frontages[1] &&
        separate.construction_import_headroom(0,network)<=10'000.0*f.economy.external_economy().import_capacity,
        "separate gateways serve their own frontages in one chunk without combining capacity");
    require(separate.set_gateway_enabled(second.id,false),"close second gateway");
    require(separate.construction_reachable_frontages(0,network).empty(),"closing a gateway invalidates permissions");
    separate.tick(2,f.world,f.economy,f.land_use,f.transport,network,mapping);
    frontages = separate.construction_reachable_frontages(2,network);
    require(frontages.size()==2 && frontages[0] && !frontages[1],
        "closing one gateway suspends only the inaccessible frontage");
    require(separate.set_gateway_enabled(second.id,true),"reopen second gateway");
    separate.tick(4,f.world,f.economy,f.land_use,f.transport,network,mapping);
    frontages = separate.construction_reachable_frontages(4,network);
    require(frontages.size()==2 && frontages[0] && frontages[1],"reopening restores isolated frontage");
    RoadNetworkSource no_roads;
    network=RoadNetwork::compile(no_roads);
    ChunkAccessMapping missing;
    missing.access_nodes.assign(f.world.chunks().size(),std::numeric_limits<RoadNodeId>::max());
    const auto no_road = separate.tick(6,f.world,f.economy,f.land_use,f.transport,network,missing);
    require(no_road.updated && no_road.stable && no_road.imports==0.0 && no_road.exports==0.0 &&
        separate.construction_import_headroom(6,network)==0.0,
        "removing the last road publishes zero external goods and construction deliveries");

    RoadNetworkSource one_way;
    require(one_way.add_node({1,{0,0}}) && one_way.add_node({2,{100,0}}),"directed road nodes");
    RoadSourceSegment segment{1,1,2,RoadProfile::Local};
    segment.directionality=RoadDirectionality::OneWay;
    require(one_way.add_segment(segment),"directed road");
    network=RoadNetwork::compile(one_way);
    AggregateGoodsFlow directed(4,config());
    require(directed.add_gateway(external),"directed gateway");
    directed.set_physical_access({{external.id,1,.75}},{{0,1,.25,1.0},{0,1,.9,1.0}});
    directed.tick(0,f.world,f.economy,f.land_use,f.transport,network,mapping);
    require(std::abs(directed.chunks()[0].imported_goods-directed.chunks()[0].goods_demand*.5)<1e-7 &&
        !directed.construction_gateway_reachable(0,0,network,mapping),
        "same-road travel obeys one-way direction and round-trip construction");

    require(one_way.add_node({3,{-100,0}}) &&
        one_way.add_segment({2,3,1,RoadProfile::Local}),"two-way frontage joins directed street");
    network=RoadNetwork::compile(one_way);
    directed.set_physical_access({{external.id,2,.5}},{{0,2,.25,0.0},{0,1,.75,0.0}});
    directed.tick(2,f.world,f.economy,f.land_use,f.transport,network,mapping);
    frontages = directed.construction_reachable_frontages(2,network);
    require(frontages.size()==2 && frontages[0] && !frontages[1],
        "one-way dead end cannot receive construction while its connected neighbour can");
    require(one_way.add_segment({3,2,1,RoadProfile::Local}),"add return route");
    network=RoadNetwork::compile(one_way);
    directed.tick(4,f.world,f.economy,f.land_use,f.transport,network,mapping);
    frontages = directed.construction_reachable_frontages(4,network);
    require(frontages.size()==2 && frontages[0] && frontages[1],"return route restores directed frontage");
    require(one_way.remove_segment(3),"cut return route");
    network=RoadNetwork::compile(one_way);
    directed.tick(6,f.world,f.economy,f.land_use,f.transport,network,mapping);
    frontages = directed.construction_reachable_frontages(6,network);
    require(frontages.size()==2 && frontages[0] && !frontages[1],"cutting return route suspends only that frontage");
}

void physical_utility_connectivity() {
    RoadNetworkSource roads;
    require(roads.add_node({1,{0,0}}) && roads.add_node({2,{100,0}}) &&
        roads.add_node({3,{200,0}}) && roads.add_node({4,{300,0}}),"utility road nodes");
    require(roads.add_segment({1,1,2,RoadProfile::Local}) && roads.add_segment({2,3,4,RoadProfile::Local}),
        "utility road components");
    const std::array<OutsideConnection,1> connections{{
        {1,OutsideConnectionKind::Road,{0,0,0},"outside",true}}};
    const utilities::RoadUtilityDistrict district{2,{300,0},{2}};
    bool requested = true;
    utilities::PhysicalUtilityImport disconnected(roads,connections);
    require(!disconnected.can_supply(requested,district,{300,0}),
        "separate road components cannot supply external utilities");
    require(roads.add_segment({3,2,3,RoadProfile::Local}),"utility link");
    utilities::PhysicalUtilityImport connected(roads,connections);
    requested = false;
    require(!connected.can_supply(requested,district,{300,0}) && !requested,
        "restoring a road leaves the disabled player contract disabled");
    requested = true;
    require(connected.can_supply(requested,district,{300,0}),
        "an enabled contract supplies a connected district");
    require(roads.remove_segment(3),"remove utility link");
    utilities::PhysicalUtilityImport severed(roads,connections);
    require(requested && !severed.can_supply(requested,district,{300,0}),
        "cutting the road suspends supply without changing the contract setting");
}
}
int main() {
    try { live_budget_and_invalidation(); disabled_and_disconnected(); hot_connectivity_matches_cold_restore();
        physical_regional_gateways(); physical_utility_connectivity(); }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
    std::cout << "construction goods supply PASS\n";
}
