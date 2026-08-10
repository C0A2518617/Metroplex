#include "engine/world/chunk_world.h"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <unordered_map>

namespace metroplex::world {
namespace {

std::uint64_t splitmix64(std::uint64_t value) noexcept {
    value += 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}

std::uint64_t population_id(std::uint64_t seed, ChunkCoord coord, std::uint64_t local_index) noexcept {
    const auto x = static_cast<std::uint64_t>(static_cast<std::uint32_t>(coord.x));
    const auto y = static_cast<std::uint64_t>(static_cast<std::uint32_t>(coord.y));
    return splitmix64(seed ^ (x * 0xD6E8FEB86659FD93ULL) ^ (y * 0xA5A3564E27F1D1A9ULL) ^ local_index);
}

PopulationAggregate make_aggregate(std::uint64_t population) noexcept {
    PopulationAggregate aggregate{};
    aggregate.population = population;
    aggregate.working_age_population = population * 65ULL / 100ULL;
    aggregate.employed = aggregate.working_age_population * 60ULL / 100ULL;
    aggregate.unemployed = aggregate.working_age_population - aggregate.employed;
    aggregate.households = (population + 2ULL) / 3ULL;
    return aggregate;
}

} // namespace

void Chunk::materialize(std::uint64_t seed) {
    if (!resident_ || !detail_.empty()) return;
    seed_ = seed;
    if (aggregate_.population > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max())) {
        throw std::overflow_error("chunk population does not fit in addressable memory");
    }
    detail_.reserve(static_cast<std::size_t>(aggregate_.population));
    for (std::uint64_t index = 0; index < aggregate_.population; ++index) {
        PopulationRecord record{};
        record.id = population_id(seed, coord_, index);
        record.home_chunk = coord_;
        record.aggregate_generation = static_cast<std::uint32_t>(aggregate_.generation);
        record.working_age = index < aggregate_.working_age_population;
        record.employed = index < aggregate_.employed;
        detail_.push_back(record);
    }
}

void Chunk::dematerialize() {
    if (!detail_.empty()) rebuild_aggregate();
    std::vector<PopulationRecord>().swap(detail_);
}

void Chunk::rebuild_aggregate() {
    PopulationAggregate aggregate{};
    aggregate.population = detail_.size();
    for (const auto& record : detail_) {
        aggregate.working_age_population += record.working_age ? 1ULL : 0ULL;
        aggregate.employed += record.employed ? 1ULL : 0ULL;
    }
    aggregate.unemployed = aggregate.working_age_population - aggregate.employed;
    aggregate.households = (aggregate.population + 2ULL) / 3ULL;
    aggregate.generation = aggregate_.generation;
    aggregate_ = aggregate;
}

void Chunk::update_hot(std::uint64_t tick, std::uint64_t seed) {
    if (resident_) {
        materialize(seed);
        for (auto& record : detail_) {
            record.aggregate_generation = static_cast<std::uint32_t>(tick);
        }
    }
    ++hot_update_count_;
}

void Chunk::update_aggregate(std::uint64_t tick) noexcept {
    aggregate_.generation = tick;
    ++aggregate_update_count_;
}

ChunkWorld::ChunkWorld(WorldConfig config) : config_(config) {
    if (config_.chunk_count == 0) throw std::invalid_argument("ChunkWorld requires at least one chunk");
    if (config_.chunk_count > static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max())) {
        throw std::invalid_argument("chunk count exceeds coordinate range");
    }

    chunks_.reserve(config_.chunk_count);
    const auto base_population = config_.population / config_.chunk_count;
    const auto remainder = config_.population % config_.chunk_count;
    for (std::uint32_t index = 0; index < config_.chunk_count; ++index) {
        const ChunkCoord coord{
            static_cast<std::int32_t>(index % 2048U),
            static_cast<std::int32_t>(index / 2048U),
        };
        const auto population = base_population + (index < remainder ? 1ULL : 0ULL);
        chunks_.emplace_back(coord, ChunkState::Cold, true, make_aggregate(population));
    }
}

Chunk* ChunkWorld::find(ChunkCoord coord) noexcept {
    const auto found = std::find_if(chunks_.begin(), chunks_.end(), [coord](const Chunk& chunk) { return chunk.coord() == coord; });
    return found == chunks_.end() ? nullptr : &*found;
}

const Chunk* ChunkWorld::find(ChunkCoord coord) const noexcept {
    const auto found = std::find_if(chunks_.begin(), chunks_.end(), [coord](const Chunk& chunk) { return chunk.coord() == coord; });
    return found == chunks_.end() ? nullptr : &*found;
}

bool ChunkWorld::set_state(ChunkCoord coord, ChunkState state) {
    if (!is_valid_chunk_state(state)) return false;
    auto* chunk = find(coord);
    if (chunk == nullptr) return false;
    if (chunk->state_ == state) return true;

    if (chunk->state_ == ChunkState::Hot) chunk->dematerialize();
    chunk->state_ = state;
    if (state == ChunkState::Hot) {
        if (!chunk->resident_) chunk->resident_ = true;
        chunk->materialize(config_.seed);
    }
    ++transition_count_;
    return true;
}

bool ChunkWorld::set_resident(ChunkCoord coord, bool resident) {
    auto* chunk = find(coord);
    if (chunk == nullptr) return false;
    if (chunk->resident_ == resident) return true;
    chunk->resident_ = resident;
    if (!resident) {
        chunk->dematerialize();
    } else if (chunk->state_ == ChunkState::Hot) {
        chunk->materialize(config_.seed);
    }
    return true;
}

std::uint64_t ChunkWorld::total_population() const noexcept {
    std::uint64_t total = 0;
    for (const auto& chunk : chunks_) total += chunk.aggregate_.population;
    return total;
}

bool ChunkWorld::validate_invariants() const noexcept {
    if (total_population() != config_.population) return false;
    for (const auto& chunk : chunks_) {
        const auto& aggregate = chunk.aggregate_;
        if (aggregate.working_age_population > aggregate.population) return false;
        if (aggregate.employed > aggregate.working_age_population) return false;
        if (aggregate.unemployed != aggregate.working_age_population - aggregate.employed) return false;
        if (chunk.state_ == ChunkState::Hot && chunk.resident_ && chunk.detail_.size() != aggregate.population) return false;
        if (chunk.state_ != ChunkState::Hot && !chunk.detail_.empty()) return false;
    }
    return true;
}

MemoryBreakdown ChunkWorld::memory_breakdown() const noexcept {
    MemoryBreakdown breakdown{};
    for (const auto& chunk : chunks_) {
        breakdown.population_detail_bytes += static_cast<std::uint64_t>(chunk.detail_.capacity() * sizeof(PopulationRecord));
    }
    breakdown.population_aggregate_bytes = static_cast<std::uint64_t>(chunks_.size() * sizeof(PopulationAggregate));
    breakdown.chunk_metadata_bytes = static_cast<std::uint64_t>(chunks_.size() * (sizeof(Chunk) - sizeof(PopulationAggregate)));
    breakdown.world_manager_bytes = sizeof(ChunkWorld);
    breakdown.working_set_bytes = breakdown.population_detail_bytes + breakdown.population_aggregate_bytes + breakdown.chunk_metadata_bytes + breakdown.world_manager_bytes;
    return breakdown;
}

} // namespace metroplex::world
