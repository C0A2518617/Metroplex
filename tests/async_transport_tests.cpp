#include "engine/transport/transport_demand.h"
#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <thread>

using namespace metroplex;
namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
void drain(transport::AggregateTransportDemand& demand, transport::RoadNetwork& network,
    std::uint64_t tick) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
    while (demand.async_metrics().pending) {
        (void)demand.poll_async(network, tick);
        require(std::chrono::steady_clock::now() < deadline, "transport job timeout");
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
}
void equal_network(const transport::RoadNetwork& a, const transport::RoadNetwork& b) {
    require(a.edges().size() == b.edges().size(), "edge count");
    for (std::size_t i = 0; i < a.edges().size(); ++i) {
        const auto& x = a.edges()[i]; const auto& y = b.edges()[i];
        require(x.congested_cost == y.congested_cost && x.passenger_flow == y.passenger_flow &&
            x.freight_flow == y.freight_flow &&
            x.passenger_road_equivalent_flow == y.passenger_road_equivalent_flow &&
            x.freight_road_equivalent_flow == y.freight_road_equivalent_flow, "published edge flow differs");
    }
}
}
int main() {
    try {
        world::ChunkWorld world({24'000, 16, 0x7D3A});
        require(world.set_state(world.chunks()[0].coord(), world::ChunkState::Hot), "hot chunk");
        const auto snapshot = world.aggregate_snapshot();
        require(snapshot.total_population() == world.total_population(), "snapshot population");
        for (std::size_t i = 0; i < world.chunks().size(); ++i) {
            require(snapshot.chunks()[i].detail().empty(), "snapshot materialized population");
            require(snapshot.chunks()[i].coord() == world.chunks()[i].coord(), "snapshot coordinates");
            require(snapshot.chunks()[i].aggregate().employed == world.chunks()[i].aggregate().employed,
                "snapshot changed aggregate");
        }
        economy::AggregateEconomy economy(world);
        for (std::uint64_t tick = 0; tick < 16; ++tick)
            require(economy.tick(tick, economy::EconomyMode::AllHotReference).stable, "economy stable");
        // A large building-level economy must produce the exact same transport
        // result as the live reference, without being copied into worker inputs.
        std::vector<economy::BuildingTenantInput> tenants;
        for (std::uint64_t id = 1; id <= 20'000; ++id)
            tenants.push_back({id, static_cast<std::uint32_t>(id % 16),
                100.0 + static_cast<double>(id % 13), {0.2,0.3,0.1,0.0,0.4}});
        economy.reconcile_building_tenants(tenants);
        require(economy.building_tenants().size() == tenants.size(), "tenant fixture");
        transport::TransportDemandConfig config{};
        config.update_period = 1;
        config.congestion.threads = 2;
        config.congestion.max_iterations = 3;
        auto network = transport::RoadNetwork::make_grid(4, 4, 0x7D3A);
        auto reference_network = network;
        const auto mapping = transport::map_chunks_to_network(world, network);
        transport::AggregateTransportDemand reference(16, config), async(16, config);
        const std::vector<double> rail_shares(16, 0.25);
        reference.set_rail_shares(rail_shares); async.set_rail_shares(rail_shares);
        const auto world_hash = world.state_hash();
        const auto economy_hash = economy.state_hash();
        std::vector<transport::FreightODFlow> freight{{1, 2, economy::Sector::Food, 53.0, 0.0}};
        reference.tick(0, world, economy, reference_network, mapping, freight);
        async.set_async_enabled(true);
        require(!async.tick(0, world, economy, network, mapping, freight).updated, "enqueue published prematurely");
        require(async.async_metrics().submitted == 1 && async.async_metrics().pending, "job not dispatched");
        // Owner changes after submission must not leak into the private job.
        async.set_rail_shares(std::vector<double>(16, 0.9));
        freight.clear();
        const auto ready_deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
        while (!async.can_advance_async(1)) {
            require(std::chrono::steady_clock::now() < ready_deadline, "publication barrier timeout");
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        require(!async.poll_async(network, 0), "fast worker published on input tick");
        drain(async, network, 4);
        require(async.async_metrics().completed == 1 && async.async_metrics().max_age_ticks == 4, "publication age");
        require(reference.state_hash() == async.state_hash(), "async differs from synchronous solver");
        equal_network(reference_network, network);
        require(world.state_hash() == world_hash && economy.state_hash() == economy_hash, "job changed source world");
        require(async.validate_invariants(), "async invariants");
        require(async.metrics().total_freight_road_equivalent_volume > 0.0, "freight snapshot lost");
        require(!async.poll_async(network, 5) && !async.metrics().updated, "duplicate publication");

        // Cached second solve must smooth from the committed, not speculative, state.
        async.set_rail_shares(rail_shares);
        reference.apply_economy_feedback(economy);
        const auto expected_access = economy.firm_inputs()[0].accessibility;
        auto mixed_inputs = std::vector<economy::FirmInput>(economy.firm_inputs().begin(), economy.firm_inputs().end());
        mixed_inputs[0].accessibility = 0.0;
        economy.set_firm_inputs(mixed_inputs);
        require(!async.metrics().updated, "expected non-publication tick");
        require(async.feedback_available(), "latest feedback unavailable between publications");
        async.apply_economy_feedback(economy);
        require(economy.firm_inputs()[0].accessibility == expected_access,
            "committed accessibility lost between publications");
        reference.tick(8, world, economy, reference_network, mapping);
        async.tick(8, world, economy, network, mapping);
        drain(async, network, 9);
        require(reference.state_hash() == async.state_hash(), "cached second solve differs");
        equal_network(reference_network, network);

        // No polling means one running job plus only the newest queued snapshot,
        // regardless of whether the worker already finished in wall time.
        async.tick(10, world, economy, network, mapping);
        async.tick(11, world, economy, network, mapping);
        async.tick(12, world, economy, network, mapping);
        async.tick(13, world, economy, network, mapping);
        require(async.async_metrics().coalesced == 2, "unbounded/stale queued requests");
        drain(async, network, 20);
        require(async.async_metrics().input_tick == 13 && async.async_metrics().completed == 4,
            "latest queued snapshot not published");
        reference.tick(10, world, economy, reference_network, mapping);
        reference.tick(13, world, economy, reference_network, mapping);
        require(reference.state_hash() == async.state_hash(), "coalesced smoothing used unpublished state");
        equal_network(reference_network, network);

        const auto committed = async.capture_persistent_state();
        auto discarded = async.async_metrics().discarded;
        async.tick(21, world, economy, network, mapping);
        require(network.set_capacity(0, network.edges()[0].capacity * 0.5), "capacity edit");
        const auto edited_network = network;
        drain(async, network, 22);
        require(async.async_metrics().discarded == ++discarded, "old capacity result published");
        equal_network(edited_network, network);
        require(async.state_hash() == committed.metrics.state_hash, "discard modified authority");

        async.tick(23, world, economy, network, mapping);
        network.remove_edge(0);
        drain(async, network, 24);
        require(async.async_metrics().discarded == ++discarded, "old topology result published");

        // Restore invalidates even when topology revisions/count happen to match.
        async.tick(25, world, economy, network, mapping);
        require(async.restore_persistent_state(committed), "restore failed");
        drain(async, network, 26);
        require(async.async_metrics().discarded == ++discarded, "pre-load result published");
        require(async.state_hash() == committed.metrics.state_hash, "load state overwritten");

        async.tick(27, world, economy, network, mapping);
        async.set_async_enabled(false);
        drain(async, network, 28);
        require(async.async_metrics().discarded == ++discarded, "disabled job published");
        require(async.tick(29, world, economy, network, mapping).updated, "synchronous fallback broken");

        // Invalidation requests an off-cadence refresh; subsequent ordinary
        // ticks must retain the configured low-frequency cadence.
        config.update_period = 128;
        transport::AggregateTransportDemand slow(16, config);
        slow.set_async_enabled(true);
        slow.tick(3, world, economy, network, mapping);
        require(slow.async_metrics().submitted == 1, "off-cadence refresh missing");
        drain(slow, network, 4);
        slow.tick(5, world, economy, network, mapping);
        require(slow.async_metrics().submitted == 1, "cadence bypass persisted");
        slow.invalidate_async();
        slow.tick(6, world, economy, network, mapping);
        drain(slow, network, 7);
        require(slow.async_metrics().completed == 2, "invalidated job did not refresh");

        // Pipeline one complete transport interval. Even a completed worker
        // cannot publish early, and ordinary ticks never have to wait for it.
        auto pipelined_network = transport::RoadNetwork::make_grid(4, 4, 0x7D3A);
        auto pipelined_reference_network = pipelined_network;
        const auto pipelined_mapping = transport::map_chunks_to_network(world, pipelined_network);
        transport::AggregateTransportDemand pipelined(16, config), pipelined_reference(16, config);
        pipelined.set_async_enabled(true, 128);
        pipelined_reference.tick(128, world, economy, pipelined_reference_network, pipelined_mapping);
        const auto before_pipeline = pipelined.state_hash();
        pipelined.tick(128, world, economy, pipelined_network, pipelined_mapping);
        for (std::uint64_t tick = 129; tick < 256; ++tick) {
            require(pipelined.can_advance_async(tick), "pipeline blocked before its deadline");
            require(!pipelined.poll_async(pipelined_network, tick), "pipeline published early");
            require(pipelined.state_hash() == before_pipeline, "unpublished job changed state");
        }
        const auto pipeline_deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
        while (!pipelined.can_advance_async(256)) {
            require(std::chrono::steady_clock::now() < pipeline_deadline, "pipeline job timeout");
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        require(!pipelined.poll_async(pipelined_network, 255), "ready worker published before deadline");
        // The app enqueues the next interval before polling the previous one.
        pipelined.tick(256, world, economy, pipelined_network, pipelined_mapping);
        require(pipelined.poll_async(pipelined_network, 256), "pipeline deadline not published");
        require(pipelined.state_hash() == pipelined_reference.state_hash(), "pipeline snapshot differs");
        equal_network(pipelined_network, pipelined_reference_network);
        require(pipelined.async_metrics().submitted == 2 && pipelined.async_metrics().pending,
            "next pipeline interval missing");
        require(pipelined.async_metrics().max_age_ticks == 128, "pipeline publication age");
        require(pipelined.feedback_available(), "pipeline lost committed feedback");
        pipelined_reference.tick(256, world, economy, pipelined_reference_network, pipelined_mapping);
        for (std::uint64_t tick = 257; tick < 384; ++tick) {
            require(pipelined.can_advance_async(tick), "second interval blocked early");
            require(!pipelined.poll_async(pipelined_network, tick), "second interval published early");
        }
        drain(pipelined, pipelined_network, 384);
        require(pipelined.state_hash() == pipelined_reference.state_hash(), "pipeline smoothing differs");
        equal_network(pipelined_network, pipelined_reference_network);
        require(pipelined.validate_invariants(), "pipeline invariants");

        // Long-delay jobs obey the same edit/load epoch guards as next-tick jobs.
        const auto pipelined_committed = pipelined.capture_persistent_state();
        pipelined.tick(512, world, economy, pipelined_network, pipelined_mapping);
        require(pipelined_network.set_capacity(0, pipelined_network.edges()[0].capacity * 0.5),
            "pipeline capacity edit");
        const auto pipeline_edited_network = pipelined_network;
        drain(pipelined, pipelined_network, 640);
        require(pipelined.async_metrics().discarded == 1, "pipeline published stale capacity");
        equal_network(pipeline_edited_network, pipelined_network);
        pipelined.tick(641, world, economy, pipelined_network, pipelined_mapping);
        require(pipelined.restore_persistent_state(pipelined_committed), "pipeline restore failed");
        require(pipelined.can_advance_async(769), "invalidated pipeline blocked loaded world");
        drain(pipelined, pipelined_network, 642);
        require(pipelined.async_metrics().discarded == 2, "pipeline load accepted old result");
        require(pipelined.state_hash() == pipelined_committed.metrics.state_hash, "pipeline load overwritten");
        pipelined.tick(643, world, economy, pipelined_network, pipelined_mapping);
        pipelined.set_async_enabled(true, 0); // Policy change invalidates; zero means at least one tick.
        require(pipelined.async_publication_delay_ticks() == 1, "zero-delay publication allowed");
        drain(pipelined, pipelined_network, 644);
        require(pipelined.async_metrics().discarded == 3, "old policy job survived policy change");
        std::cout << "asynchronous transport snapshot/publication/cadence tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
