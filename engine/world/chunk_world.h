#pragma once

#include "engine/world/chunk_coords.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <unordered_map>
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
    std::uint8_t age_band = 0;
    std::uint8_t income_band = 0;
    bool working_age = false;
    bool employed = false;

    auto operator<=>(const PopulationRecord&) const = default;
};

struct PopulationAggregate {
    std::uint64_t population = 0;
    std::uint64_t child_population = 0;
    std::uint64_t working_age_population = 0;
    std::uint64_t senior_population = 0;
    std::uint64_t employed = 0;
    std::uint64_t unemployed = 0;
    std::uint64_t households = 0;
    std::uint64_t low_income = 0;
    std::uint64_t middle_income = 0;
    std::uint64_t high_income = 0;
    std::uint64_t generation = 0;

    auto operator<=>(const PopulationAggregate&) const = default;
};

// Household demand follows adult composition rather than assigning every
// three unrelated residents to one household. Children share adult homes;
// elderly households have a higher single-person share.
[[nodiscard]] std::uint64_t estimated_households(const PopulationAggregate& population) noexcept;

struct WorldConfig {
    std::uint64_t population = 0;
    std::uint32_t chunk_count = 0;
    std::uint64_t seed = 0;
};

struct MemoryBreakdown {
    std::uint64_t population_detail_bytes = 0;
    std::uint64_t population_aggregate_bytes = 0;
    std::uint64_t chunk_metadata_bytes = 0;
    std::uint64_t chunk_index_bytes = 0;
    std::uint64_t world_manager_bytes = 0;
    std::uint64_t working_set_bytes = 0;
};

struct PopulationEventCounts {
    std::uint64_t aging = 0;
    std::uint64_t employment = 0;
    std::uint64_t income = 0;
    std::uint64_t migration = 0;
};

struct PopulationMigrationFlow {
    std::uint32_t origin_index = 0;
    std::uint32_t destination_index = 0;
    std::uint64_t population = 0;
};

struct PopulationMigrationResult {
    bool valid = false;
    std::uint64_t requested_population = 0;
    std::uint64_t applied_population = 0;
    std::uint64_t population_before = 0;
    std::uint64_t population_after = 0;
};

struct PopulationExternalMigration {
    std::uint32_t chunk_index = 0;
    std::uint64_t in_population = 0;
    std::uint64_t out_population = 0;
};

struct PopulationExternalMigrationResult {
    bool valid = false;
    std::uint64_t requested_in_population = 0;
    std::uint64_t requested_out_population = 0;
    std::uint64_t applied_in_population = 0;
    std::uint64_t applied_out_population = 0;
    std::uint64_t population_before = 0;
    std::uint64_t population_after = 0;
};

// Natural population changes have a distinct authority path: newborns are
// children, and deaths remove members of the requested age cohort. They must
// never be represented as external migration, which has a different age mix.
struct PopulationDemographicChange {
    std::uint32_t chunk_index = 0;
    std::uint64_t births = 0;
    std::uint64_t child_deaths = 0;
    std::uint64_t working_age_deaths = 0;
    std::uint64_t senior_deaths = 0;
};

struct PopulationDemographicResult {
    bool valid = false;
    std::uint64_t requested_births = 0;
    std::uint64_t requested_deaths = 0;
    std::uint64_t applied_births = 0;
    std::uint64_t applied_deaths = 0;
    std::uint64_t population_before = 0;
    std::uint64_t population_after = 0;
};

struct ChunkPersistentState {
    ChunkCoord coord{};
    ChunkState state = ChunkState::Cold;
    bool resident = true;
    PopulationAggregate aggregate{};
    std::vector<PopulationRecord> detail;
    std::uint64_t hot_update_count = 0;
    std::uint64_t aggregate_update_count = 0;
    std::uint64_t seed = 0;
};

struct ChunkWorldPersistentState {
    WorldConfig config{};
    std::vector<ChunkPersistentState> chunks;
    std::uint64_t transition_count = 0;
    PopulationEventCounts event_counts{};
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
    void remove_record_from_aggregate(const PopulationRecord& record) noexcept;
    void add_record_to_aggregate(const PopulationRecord& record) noexcept;
    void apply_record_change(const PopulationRecord& before, const PopulationRecord& after) noexcept;
    void reconcile_aggregate() noexcept;
    void migrate_population_to(Chunk& destination, std::uint64_t amount, std::uint64_t seed);
    void update_approximate_aggregate(
        std::uint64_t tick,
        std::uint64_t seed,
        bool enable_employment,
        bool enable_income) noexcept;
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
    bool apply_age_transitions(std::size_t chunk_index, std::uint64_t adults,
        std::uint64_t retirees) noexcept;
    explicit ChunkWorld(WorldConfig config);
    ChunkWorld(WorldConfig config, std::span<const ChunkCoord> coordinates);

    // Read-only job input: exact coordinates/aggregates, with no population
    // detail materialization and no legacy save repair. Not an authority save.
    [[nodiscard]] ChunkWorld aggregate_snapshot() const;

    [[nodiscard]] const WorldConfig& config() const noexcept { return config_; }
    [[nodiscard]] std::span<Chunk> chunks() noexcept { return chunks_; }
    [[nodiscard]] std::span<const Chunk> chunks() const noexcept { return chunks_; }
    [[nodiscard]] Chunk* find(ChunkCoord coord) noexcept;
    [[nodiscard]] const Chunk* find(ChunkCoord coord) const noexcept;
    // Gameplay geometry uses world metres while the simulation stores compact
    // aggregate chunk coordinates. Prefer the exact spatial chunk, then fall
    // back to the nearest aggregate chunk when the playable map extends beyond
    // that compact strip.
    [[nodiscard]] const Chunk* find_nearest_world_chunk(
        double world_x, double world_z, double chunk_world_size) const noexcept;

    bool set_state(ChunkCoord coord, ChunkState state);
    bool set_resident(ChunkCoord coord, bool resident);
    bool set_chunk_population(ChunkCoord coord, std::uint64_t population);
    [[nodiscard]] std::uint64_t total_population() const noexcept;
    [[nodiscard]] bool validate_invariants() const noexcept;
    [[nodiscard]] std::uint64_t state_hash() const noexcept;
    [[nodiscard]] std::uint64_t population_distribution_hash() const noexcept;
    [[nodiscard]] PopulationMigrationResult apply_internal_migration(
        std::span<const PopulationMigrationFlow> flows);
    [[nodiscard]] PopulationExternalMigrationResult apply_external_migration(
        std::span<const PopulationExternalMigration> changes);
    // Invalid indices/overflow reject the whole batch. Otherwise deaths are
    // capped by each cohort and births by the pre-change working-age cohort
    // and global integer headroom; applied counts are the ledger authority.
    [[nodiscard]] PopulationDemographicResult apply_demographic_changes(
        std::span<const PopulationDemographicChange> changes);
    [[nodiscard]] PopulationEventCounts event_counts() const noexcept { return event_counts_; }
    [[nodiscard]] std::uint64_t simulate_reference_tick(
        std::uint64_t tick,
        bool enable_migration = true,
        bool enable_employment = true,
        bool enable_income = true);
    [[nodiscard]] std::uint64_t simulate_approximate_tick(
        std::uint64_t tick,
        std::uint32_t warm_period = 4,
        std::uint32_t cold_period = 16,
        bool enable_migration = true,
        bool enable_employment = true,
        bool enable_income = true);
    [[nodiscard]] std::uint64_t transition_count() const noexcept { return transition_count_; }
    [[nodiscard]] MemoryBreakdown memory_breakdown() const noexcept;
    [[nodiscard]] ChunkWorldPersistentState capture_persistent_state() const;
    bool restore_persistent_state(const ChunkWorldPersistentState& state, std::string* error = nullptr);

private:
    WorldConfig config_{};
    std::vector<Chunk> chunks_;
    using ChunkIndex = std::uint32_t;
    std::unordered_map<ChunkCoord, ChunkIndex, ChunkCoordHash> index_;
    std::uint64_t transition_count_ = 0;
    PopulationEventCounts event_counts_{};
};

} // namespace metroplex::world
