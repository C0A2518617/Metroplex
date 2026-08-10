#include "engine/simulation/population_lod.h"

#include "engine/core/profiling.h"
#include "engine/simulation/simulation_utils.h"
#include <algorithm>
#include <chrono>
#include <memory>
#include <span>
#include <thread>
#include <vector>

namespace metroplex::simulation {
namespace {

using Clock = std::chrono::steady_clock;

struct BatchResult {
    std::uint64_t chunks_updated = 0;
    std::uint64_t detailed_records = 0;
    std::uint64_t aggregate_records = 0;
};

BatchResult update_batch_without_zone(
    world::ChunkWorld& world,
    std::span<const std::size_t> indices,
    world::ChunkState state,
    std::uint64_t tick,
    bool parallel,
    jobs::JobSystem* job_system) {
    if (indices.empty()) return {};

    const auto update_range = [&world, &indices, state, tick](std::size_t begin, std::size_t end) {
        BatchResult result{};
        auto chunks = world.chunks();
        for (std::size_t offset = begin; offset < end; ++offset) {
            auto& chunk = chunks[indices[offset]];
            if (state == world::ChunkState::Hot) {
                chunk.update_hot(tick, world.config().seed);
                result.detailed_records += chunk.detail().size();
            } else {
                chunk.update_aggregate(tick);
                result.aggregate_records += 1;
            }
            ++result.chunks_updated;
        }
        return result;
    };

    if (!parallel || job_system == nullptr || indices.size() < 2) return update_range(0, indices.size());
    const auto workers = std::min(job_system->worker_count(), indices.size());
    if (workers < 2) return update_range(0, indices.size());

    std::vector<BatchResult> partials(workers);
    const auto batch_size = (indices.size() + workers - 1) / workers;
    for (std::size_t worker = 0; worker < workers; ++worker) {
        const auto begin = worker * batch_size;
        const auto end = std::min(indices.size(), begin + batch_size);
        if (begin < end) {
            job_system->submit([&, worker, begin, end] { partials[worker] = update_range(begin, end); });
        }
    }
    job_system->wait_idle();

    BatchResult total{};
    for (const auto& partial : partials) {
        total.chunks_updated += partial.chunks_updated;
        total.detailed_records += partial.detailed_records;
        total.aggregate_records += partial.aggregate_records;
    }
    return total;
}

BatchResult update_batch(
    world::ChunkWorld& world,
    std::span<const std::size_t> indices,
    world::ChunkState state,
    std::uint64_t tick,
    bool parallel,
    jobs::JobSystem* job_system) {
    if (state == world::ChunkState::Hot) {
        METROPLEX_ZONE_SCOPED("Chunk Hot Update");
        return update_batch_without_zone(world, indices, state, tick, parallel, job_system);
    }
    if (state == world::ChunkState::Warm) {
        METROPLEX_ZONE_SCOPED("Chunk Warm Update");
        return update_batch_without_zone(world, indices, state, tick, parallel, job_system);
    }
    METROPLEX_ZONE_SCOPED("Chunk Cold Update");
    return update_batch_without_zone(world, indices, state, tick, parallel, job_system);
}

double milliseconds(const Clock::time_point begin, const Clock::time_point end) noexcept {
    return std::chrono::duration<double, std::milli>(end - begin).count();
}

} // namespace

PopulationTickMetrics PopulationScheduler::update(std::uint64_t tick, bool parallel, std::size_t worker_count) {
    const auto world_begin = Clock::now();
    std::vector<std::size_t> hot_indices;
    std::vector<std::size_t> warm_indices;
    std::vector<std::size_t> cold_indices;
    const auto chunks = world_.chunks();
    hot_indices.reserve(chunks.size());
    warm_indices.reserve(chunks.size());
    cold_indices.reserve(chunks.size());
    for (std::size_t index = 0; index < chunks.size(); ++index) {
        const auto state = chunks[index].state();
        if (state == world::ChunkState::Hot && should_update(tick, SimulationLod::Hot)) hot_indices.push_back(index);
        if (state == world::ChunkState::Warm && should_update(tick, SimulationLod::Warm)) warm_indices.push_back(index);
        if (state == world::ChunkState::Cold && should_update(tick, SimulationLod::Cold)) cold_indices.push_back(index);
    }

    std::size_t workers = worker_count;
    if (workers == 0) workers = std::max(1U, std::thread::hardware_concurrency());
    const bool use_parallel = parallel && workers > 1;
    if (use_parallel && (jobs_ == nullptr || worker_count_ != workers)) {
        jobs_ = std::make_unique<jobs::JobSystem>(workers);
        worker_count_ = workers;
    }

    PopulationTickMetrics metrics{};
    auto begin = Clock::now();
    const auto hot = update_batch(world_, hot_indices, world::ChunkState::Hot, tick, use_parallel, jobs_.get());
    metrics.hot_update_ms = milliseconds(begin, Clock::now());
    begin = Clock::now();
    const auto warm = update_batch(world_, warm_indices, world::ChunkState::Warm, tick, use_parallel, jobs_.get());
    metrics.warm_update_ms = milliseconds(begin, Clock::now());
    begin = Clock::now();
    const auto cold = update_batch(world_, cold_indices, world::ChunkState::Cold, tick, use_parallel, jobs_.get());
    metrics.cold_update_ms = milliseconds(begin, Clock::now());
    metrics.world_tick_ms = milliseconds(world_begin, Clock::now());
    metrics.hot_chunks_updated = hot.chunks_updated;
    metrics.warm_chunks_updated = warm.chunks_updated;
    metrics.cold_chunks_updated = cold.chunks_updated;
    metrics.detailed_records_processed = hot.detailed_records;
    metrics.aggregate_records_processed = warm.aggregate_records + cold.aggregate_records;
    return metrics;
}

} // namespace metroplex::simulation
