#include "engine/transport/goods_flow.h"

#include <algorithm>
#include <cmath>
#include <iostream>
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
}
int main() {
    try { live_budget_and_invalidation(); disabled_and_disconnected(); }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
    std::cout << "construction goods supply PASS\n";
}
