#pragma once

#include "engine/world/chunk_world.h"
#include "engine/jobs/job_system.h"

#include <cstddef>
#include <cstdint>
#include <memory>

namespace metroplex::simulation {

struct PopulationTickMetrics {
    double hot_update_ms = 0.0;
    double warm_update_ms = 0.0;
    double cold_update_ms = 0.0;
    double world_tick_ms = 0.0;
    std::uint64_t hot_chunks_updated = 0;
    std::uint64_t warm_chunks_updated = 0;
    std::uint64_t cold_chunks_updated = 0;
    std::uint64_t detailed_records_processed = 0;
    std::uint64_t aggregate_records_processed = 0;
};

class PopulationScheduler {
public:
    explicit PopulationScheduler(world::ChunkWorld& world) noexcept : world_(world) {}

    [[nodiscard]] PopulationTickMetrics update(
        std::uint64_t tick,
        bool parallel = false,
        std::size_t worker_count = 1);

private:
    world::ChunkWorld& world_;
    std::unique_ptr<jobs::JobSystem> jobs_;
    std::size_t worker_count_ = 0;
};

} // namespace metroplex::simulation
