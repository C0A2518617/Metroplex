#pragma once

#include "engine/world/chunk_coords.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace metroplex::world {

enum class ChunkState : std::uint8_t {
    Hot,
    Warm,
    Cold,
};

[[nodiscard]] constexpr bool is_valid_chunk_state(ChunkState state) noexcept {
    return state == ChunkState::Hot || state == ChunkState::Warm || state == ChunkState::Cold;
}

struct PopulationRecord {
    std::uint64_t id = 0;
    ChunkCoord home_chunk{};
    std::uint32_t aggregate_generation = 0;
    bool working_age = false;
    bool employed = false;

    auto operator<=>(const PopulationRecord&) const = default;
};

struct PopulationAggregate {
    std::uint64_t population = 0;
    std::uint64_t working_age_population = 0;
    std::uint64_t employed = 0;
    std::uint64_t unemployed = 0;
    std::uint64_t households = 0;
    std::uint64_t generation = 0;
};

struct WorldConfig {
    std::uint64_t population = 0;
    std::uint32_t chunk_count = 0;
    std::uint64_t seed = 0;
};

struct MemoryBreakdown {
    std::uint64_t population_detail_bytes = 0;
    std::uint64_t population_aggregate_bytes = 0;
    std::uint64_t chunk_metadata_bytes = 0;
    std::uint64_t world_manager_bytes = 0;
    std::uint64_t working_set_bytes = 0;
};

class Chunk {
public:
    Chunk(ChunkCoord coord, ChunkState state, bool resident, PopulationAggregate aggregate)
        : coord_(coord), state_(state), resident_(resident), aggregate_(aggregate) {}

    [[nodiscard]] ChunkCoord coord() const noexcept { return coord_; }
    [[nodiscard]] ChunkState state() const noexcept { return state_; }
    [[nodiscard]] bool resident() const noexcept { return resident_; }
    [[nodiscard]] const PopulationAggregate& aggregate() const noexcept { return aggregate_; }
    [[nodiscard]] std::span<const PopulationRecord> detail() const noexcept { return detail_; }
    [[nodiscard]] std::uint64_t hot_update_count() const noexcept { return hot_update_count_; }
    [[nodiscard]] std::uint64_t aggregate_update_count() const noexcept { return aggregate_update_count_; }

    // Called by the simulation scheduler; state transitions remain owned by ChunkWorld.
    void update_hot(std::uint64_t tick, std::uint64_t seed);
    void update_aggregate(std::uint64_t tick) noexcept;

private:
    friend class ChunkWorld;

    void materialize(std::uint64_t seed);
    void dematerialize();
    void rebuild_aggregate();
    ChunkCoord coord_{};
    ChunkState state_ = ChunkState::Cold;
    bool resident_ = true;
    PopulationAggregate aggregate_{};
    std::vector<PopulationRecord> detail_;
    std::uint64_t hot_update_count_ = 0;
    std::uint64_t aggregate_update_count_ = 0;
    std::uint64_t seed_ = 0;
};

class ChunkWorld {
public:
    explicit ChunkWorld(WorldConfig config);

    [[nodiscard]] const WorldConfig& config() const noexcept { return config_; }
    [[nodiscard]] std::span<Chunk> chunks() noexcept { return chunks_; }
    [[nodiscard]] std::span<const Chunk> chunks() const noexcept { return chunks_; }
    [[nodiscard]] Chunk* find(ChunkCoord coord) noexcept;
    [[nodiscard]] const Chunk* find(ChunkCoord coord) const noexcept;

    bool set_state(ChunkCoord coord, ChunkState state);
    bool set_resident(ChunkCoord coord, bool resident);
    [[nodiscard]] std::uint64_t total_population() const noexcept;
    [[nodiscard]] bool validate_invariants() const noexcept;
    [[nodiscard]] std::uint64_t transition_count() const noexcept { return transition_count_; }
    [[nodiscard]] MemoryBreakdown memory_breakdown() const noexcept;

private:
    WorldConfig config_{};
    std::vector<Chunk> chunks_;
    std::uint64_t transition_count_ = 0;
};

} // namespace metroplex::world
