#include "engine/transport/transport_demand.h"
#include "engine/jobs/job_system.h"

#include <algorithm>
#include <chrono>
#include <future>
#include <stdexcept>

namespace metroplex::transport {
namespace {
economy::AggregateEconomyPersistentState transport_economy_snapshot(
    const economy::AggregateEconomy& source) {
    // Mobility and accessibility read only chunk_at()/chunk_count(). This is
    // a private read model, never a save or an economy tick. In particular,
    // do not copy every building tenant into both queued and running jobs.
    economy::AggregateEconomyPersistentState result;
    result.config = source.config();
    result.states.assign(source.chunks().begin(), source.chunks().end());
    result.last_local_tick.resize(result.states.size(), 0U);
    return result;
}
} // namespace

struct AggregateTransportDemand::AsyncState {
    struct Input {
        std::uint64_t generation, tick;
        world::ChunkWorld world;
        economy::AggregateEconomyPersistentState economy;
        RoadNetwork network;
        ChunkAccessMapping mapping;
        std::vector<FreightODFlow> freight;
        std::vector<double> rail_shares;
        TransportDemandPersistentState previous;
    };
    struct Result {
        std::uint64_t generation, tick;
        RoadNetwork network;
        std::shared_ptr<AggregateTransportDemand> solver;
        double solve_ms;
    };
    std::uint64_t generation = 1;
    std::uint64_t running_generation = 0, running_tick = 0;
    std::shared_ptr<Input> queued;
    std::shared_ptr<AggregateTransportDemand> solver;
    std::future<Result> running;
    // Destroy/join the worker before its state. No frame ever calls wait_idle.
    jobs::JobSystem worker{1};
};

void AggregateTransportDemand::set_async_enabled(bool enabled, std::uint32_t publication_delay_ticks) {
    publication_delay_ticks = std::max(1U, publication_delay_ticks);
    if (async_enabled_ == enabled && async_publication_delay_ticks_ == publication_delay_ticks) return;
    invalidate_async();
    async_enabled_ = enabled;
    async_publication_delay_ticks_ = publication_delay_ticks;
    if (enabled && !async_state_) async_state_ = std::make_shared<AsyncState>();
    async_refresh_required_ = enabled;
}

void AggregateTransportDemand::invalidate_async() {
    if (async_state_) {
        ++async_state_->generation;
        async_state_->queued.reset();
        // Keep an in-flight job alive, but it cannot publish into this epoch.
        async_state_->solver.reset();
    }
    async_refresh_required_ = async_enabled_;
}

void AggregateTransportDemand::enqueue_async(std::uint64_t tick,
    const world::ChunkWorld& world, const economy::AggregateEconomy& economy,
    const RoadNetwork& network, const ChunkAccessMapping& mapping,
    std::span<const FreightODFlow> freight) {
    const auto started = std::chrono::steady_clock::now();
    if (!async_state_) async_state_ = std::make_shared<AsyncState>();
    auto& state = *async_state_;
    if (state.queued) ++async_metrics_.coalesced;
    // These are flow-rate/accessibility snapshots, not inventory transactions.
    // At most one solve and the latest waiting request are retained.
    state.queued = std::make_shared<AsyncState::Input>(AsyncState::Input{
        state.generation, tick, world.aggregate_snapshot(), transport_economy_snapshot(economy),
        network, mapping, {freight.begin(), freight.end()}, rail_shares_, capture_persistent_state()});
    async_metrics_.snapshot_ms += std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - started).count();
    launch_async();
}

void AggregateTransportDemand::launch_async() {
    auto& state = *async_state_;
    if (state.running.valid() || !state.queued) return;
    auto input = std::move(state.queued);
    state.running_generation = input->generation;
    state.running_tick = input->tick;
    auto solver = std::move(state.solver);
    auto task = std::make_shared<std::packaged_task<AsyncState::Result()>>(
        [input = std::move(input), solver = std::move(solver)]() mutable {
            const auto started = std::chrono::steady_clock::now();
            if (!solver) solver = std::make_shared<AggregateTransportDemand>(
                input->previous.chunks.size(), input->previous.config);
            // Preserve expensive path caches, but smoothing starts from exactly
            // the last published state, never a discarded or speculative solve.
            solver->chunks_ = input->previous.chunks;
            solver->last_commute_od_ = input->previous.last_commute_od;
            solver->metrics_ = input->previous.metrics;
            solver->last_update_tick_ = input->previous.last_update_tick;
            solver->has_update_tick_ = input->previous.has_update_tick;
            solver->rail_shares_ = input->rail_shares;
            economy::AggregateEconomy economy_snapshot(input->world, input->economy.config);
            std::string error;
            if (!economy_snapshot.restore_persistent_state(input->economy, &error))
                throw std::runtime_error("transport economy snapshot: " + error);
            // A topology-triggered request is allowed off cadence. The solver
            // has no asynchronous policy; only this one call bypasses cadence.
            const auto period = solver->config_.update_period;
            solver->config_.update_period = 1;
            solver->tick(input->tick, input->world, economy_snapshot,
                input->network, input->mapping, input->freight);
            solver->config_.update_period = period;
            if (!solver->validate_invariants())
                throw std::runtime_error("asynchronous transport invariant failure");
            return AsyncState::Result{input->generation, input->tick,
                std::move(input->network), std::move(solver),
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count()};
        });
    state.running = task->get_future();
    state.worker.submit_named("aggregate transport solve", [task] { (*task)(); });
    ++async_metrics_.submitted;
    async_metrics_.pending = true;
}

bool AggregateTransportDemand::can_advance_async(std::uint64_t tick) const {
    if (!async_enabled_ || !async_state_) return true;
    const auto& state = *async_state_;
    return !state.running.valid() || state.running_generation != state.generation ||
        tick <= state.running_tick ||
        tick - state.running_tick < async_publication_delay_ticks_ ||
        state.running.wait_for(std::chrono::seconds{0}) == std::future_status::ready;
}

bool AggregateTransportDemand::poll_async(RoadNetwork& network, std::uint64_t tick) {
    if (!async_state_) return false;
    if (async_enabled_) metrics_.updated = false;
    auto& state = *async_state_;
    if (async_enabled_ && state.running_generation == state.generation &&
        (tick <= state.running_tick || tick - state.running_tick < async_publication_delay_ticks_))
        return false; // Never publish early just because this machine finished quickly.
    if (!state.running.valid() ||
        state.running.wait_for(std::chrono::seconds{0}) != std::future_status::ready) return false;
    const auto started = std::chrono::steady_clock::now();
    auto result = state.running.get(); // Already ready; also propagates worker errors.
    async_metrics_.solve_ms += result.solve_ms;
    const bool valid = async_enabled_ && result.generation == state.generation &&
        result.network.revision() == network.revision() &&
        result.network.cost_capacity_revision() == network.cost_capacity_revision() &&
        result.network.edges().size() == network.edges().size();
    if (valid) {
        for (std::size_t i = 0; i < network.edges().size(); ++i) {
            auto& to = network.edges()[i];
            const auto& from = result.network.edges()[i];
            // Never replace topology, capacity, speed, mode or corridor data.
            to.congested_cost = from.congested_cost;
            to.passenger_flow = from.passenger_flow;
            to.freight_flow = from.freight_flow;
            to.passenger_road_equivalent_flow = from.passenger_road_equivalent_flow;
            to.freight_road_equivalent_flow = from.freight_road_equivalent_flow;
        }
        chunks_ = result.solver->chunks_;
        last_commute_od_ = result.solver->last_commute_od_;
        metrics_ = result.solver->metrics_;
        last_update_tick_ = result.tick;
        has_update_tick_ = true;
        async_congestion_metrics_ = result.solver->congestion_metrics();
        async_congestion_valid_ = true;
        ++async_metrics_.completed;
        async_metrics_.input_tick = result.tick;
        async_metrics_.published_tick = tick;
        async_metrics_.max_age_ticks = std::max(async_metrics_.max_age_ticks,
            tick >= result.tick ? tick - result.tick : 0);
        state.solver = std::move(result.solver);
        // A queued request uses the newly published smoothing state.
        if (state.queued) state.queued->previous = capture_persistent_state();
    } else {
        ++async_metrics_.discarded;
        async_refresh_required_ = async_enabled_;
    }
    async_metrics_.pending = false;
    if (async_enabled_) launch_async();
    async_metrics_.publish_ms += std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - started).count();
    return valid;
}

} // namespace metroplex::transport
