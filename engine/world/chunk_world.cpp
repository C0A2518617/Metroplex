#include "engine/world/chunk_world.h"

#include <limits>
#include <stdexcept>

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
    aggregate.child_population = population * 20ULL / 100ULL;
    aggregate.working_age_population = population * 65ULL / 100ULL;
    aggregate.senior_population = population - aggregate.child_population - aggregate.working_age_population;
    aggregate.employed = aggregate.working_age_population * 60ULL / 100ULL;
    aggregate.unemployed = aggregate.working_age_population - aggregate.employed;
    aggregate.households = (population + 2ULL) / 3ULL;
    aggregate.low_income = population * 50ULL / 100ULL;
    aggregate.middle_income = population * 35ULL / 100ULL;
    aggregate.high_income = population - aggregate.low_income - aggregate.middle_income;
    return aggregate;
}

void remove_one(PopulationAggregate& aggregate) noexcept {
    if (aggregate.population == 0) return;
    --aggregate.population;
    if (aggregate.child_population > 0) --aggregate.child_population;
    else if (aggregate.working_age_population > 0) {
        --aggregate.working_age_population;
        if (aggregate.employed > 0) --aggregate.employed;
        else if (aggregate.unemployed > 0) --aggregate.unemployed;
    } else if (aggregate.senior_population > 0) {
        --aggregate.senior_population;
    }
    if (aggregate.low_income > 0) --aggregate.low_income;
    else if (aggregate.middle_income > 0) --aggregate.middle_income;
    else if (aggregate.high_income > 0) --aggregate.high_income;
    aggregate.households = (aggregate.population + 2ULL) / 3ULL;
}

void add_one(PopulationAggregate& aggregate, std::uint64_t seed) noexcept {
    ++aggregate.population;
    const auto bucket = splitmix64(seed) % 100ULL;
    if (bucket < 20ULL) ++aggregate.child_population;
    else if (bucket < 85ULL) ++aggregate.working_age_population;
    else ++aggregate.senior_population;
    if (bucket < 50ULL) ++aggregate.low_income;
    else if (bucket < 85ULL) ++aggregate.middle_income;
    else ++aggregate.high_income;
    if (bucket >= 20ULL && bucket < 85ULL) {
        if (bucket % 3ULL == 0) ++aggregate.employed;
        else ++aggregate.unemployed;
    }
    aggregate.households = (aggregate.population + 2ULL) / 3ULL;
}

void add_record(PopulationAggregate& aggregate, const PopulationRecord& record) noexcept {
    ++aggregate.population;
    if (record.age_band == 0U) ++aggregate.child_population;
    else if (record.age_band == 1U) ++aggregate.working_age_population;
    else ++aggregate.senior_population;
    if (record.age_band == 1U) {
        if (record.employed) ++aggregate.employed;
        else ++aggregate.unemployed;
    }
    if (record.income_band == 0U) ++aggregate.low_income;
    else if (record.income_band == 1U) ++aggregate.middle_income;
    else ++aggregate.high_income;
    aggregate.households = (aggregate.population + 2ULL) / 3ULL;
}

void remove_record(PopulationAggregate& aggregate, const PopulationRecord& record) noexcept {
    if (aggregate.population == 0) return;
    --aggregate.population;
    if (record.age_band == 0U && aggregate.child_population > 0) --aggregate.child_population;
    else if (record.age_band == 1U && aggregate.working_age_population > 0) --aggregate.working_age_population;
    else if (record.age_band == 2U && aggregate.senior_population > 0) --aggregate.senior_population;
    if (record.age_band == 1U) {
        if (record.employed && aggregate.employed > 0) --aggregate.employed;
        else if (!record.employed && aggregate.unemployed > 0) --aggregate.unemployed;
    }
    if (record.income_band == 0U && aggregate.low_income > 0) --aggregate.low_income;
    else if (record.income_band == 1U && aggregate.middle_income > 0) --aggregate.middle_income;
    else if (record.income_band == 2U && aggregate.high_income > 0) --aggregate.high_income;
    aggregate.households = (aggregate.population + 2ULL) / 3ULL;
}

bool should_update(ChunkState state, std::uint64_t tick) noexcept {
    if (state == ChunkState::Hot) return true;
    if (state == ChunkState::Warm) return tick % 4ULL == 0;
    return tick % 16ULL == 0;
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
        record.age_band = index < aggregate_.child_population ? 0U :
            (index < aggregate_.child_population + aggregate_.working_age_population ? 1U : 2U);
        record.working_age = record.age_band == 1U;
        if (record.working_age) {
            const auto working_index = index - aggregate_.child_population;
            record.employed = working_index < aggregate_.employed;
        }
        record.income_band = index < aggregate_.low_income ? 0U :
            (index < aggregate_.low_income + aggregate_.middle_income ? 1U : 2U);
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
        if (record.age_band == 0U) ++aggregate.child_population;
        else if (record.age_band == 1U) ++aggregate.working_age_population;
        else ++aggregate.senior_population;
        aggregate.working_age_population += record.working_age ? 1ULL : 0ULL;
        aggregate.employed += record.employed ? 1ULL : 0ULL;
        if (record.income_band == 0U) ++aggregate.low_income;
        else if (record.income_band == 1U) ++aggregate.middle_income;
        else ++aggregate.high_income;
    }
    // The age-band counter is authoritative; working_age is retained as a compact
    // record flag for the hot path and is normalized during reconstruction.
    aggregate.working_age_population = 0;
    for (const auto& record : detail_) aggregate.working_age_population += record.age_band == 1U ? 1ULL : 0ULL;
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

void Chunk::remove_record_from_aggregate(const PopulationRecord& record) noexcept {
    remove_record(aggregate_, record);
}

void Chunk::add_record_to_aggregate(const PopulationRecord& record) noexcept {
    add_record(aggregate_, record);
}

void Chunk::apply_record_change(const PopulationRecord& before, const PopulationRecord& after) noexcept {
    remove_record_from_aggregate(before);
    add_record_to_aggregate(after);
}

void Chunk::update_approximate_aggregate(std::uint64_t tick, std::uint64_t seed) noexcept {
    aggregate_.generation = tick;
    const auto phase = splitmix64(seed ^ population_id(seed, coord_, tick)) % 9ULL;
    const auto rate = 56ULL + phase;
    aggregate_.employed = aggregate_.working_age_population * rate / 100ULL;
    aggregate_.unemployed = aggregate_.working_age_population - aggregate_.employed;
    if (phase == 0ULL && aggregate_.middle_income > 0) {
        --aggregate_.middle_income;
        ++aggregate_.high_income;
    } else if (phase == 1ULL && aggregate_.high_income > 0) {
        --aggregate_.high_income;
        ++aggregate_.middle_income;
    }
    ++aggregate_update_count_;
}

ChunkWorld::ChunkWorld(WorldConfig config) : config_(config) {
    if (config_.chunk_count == 0) throw std::invalid_argument("ChunkWorld requires at least one chunk");
    if (config_.chunk_count > static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max())) {
        throw std::invalid_argument("chunk count exceeds coordinate range");
    }

    chunks_.reserve(config_.chunk_count);
    index_.reserve(config_.chunk_count);
    const auto base_population = config_.population / config_.chunk_count;
    const auto remainder = config_.population % config_.chunk_count;
    for (std::uint32_t index = 0; index < config_.chunk_count; ++index) {
        const ChunkCoord coord{
            static_cast<std::int32_t>(index % 2048U),
            static_cast<std::int32_t>(index / 2048U),
        };
        const auto population = base_population + (index < remainder ? 1ULL : 0ULL);
        chunks_.emplace_back(coord, ChunkState::Cold, true, make_aggregate(population));
        index_.emplace(coord, static_cast<ChunkIndex>(index));
    }
}

Chunk* ChunkWorld::find(ChunkCoord coord) noexcept {
    const auto found = index_.find(coord);
    return found == index_.end() ? nullptr : &chunks_[found->second];
}

const Chunk* ChunkWorld::find(ChunkCoord coord) const noexcept {
    const auto found = index_.find(coord);
    return found == index_.end() ? nullptr : &chunks_[found->second];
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
        if (aggregate.child_population + aggregate.working_age_population + aggregate.senior_population != aggregate.population) return false;
        if (aggregate.low_income + aggregate.middle_income + aggregate.high_income != aggregate.population) return false;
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
    breakdown.chunk_index_bytes = static_cast<std::uint64_t>(index_.size() * (sizeof(ChunkCoord) + sizeof(ChunkIndex) + sizeof(void*))) +
        static_cast<std::uint64_t>(index_.bucket_count() * sizeof(void*));
    breakdown.world_manager_bytes = sizeof(ChunkWorld);
    breakdown.working_set_bytes = breakdown.population_detail_bytes + breakdown.population_aggregate_bytes + breakdown.chunk_metadata_bytes + breakdown.chunk_index_bytes + breakdown.world_manager_bytes;
    return breakdown;
}

std::uint64_t ChunkWorld::state_hash() const noexcept {
    std::uint64_t hash = 1469598103934665603ULL;
    const auto mix = [&hash](std::uint64_t value) {
        hash ^= value;
        hash *= 1099511628211ULL;
    };
    for (const auto& chunk : chunks_) {
        mix(static_cast<std::uint64_t>(static_cast<std::uint32_t>(chunk.coord_.x)));
        mix(static_cast<std::uint64_t>(static_cast<std::uint32_t>(chunk.coord_.y)));
        mix(static_cast<std::uint64_t>(chunk.state_));
        mix(chunk.aggregate_.population);
        mix(chunk.aggregate_.working_age_population);
        mix(chunk.aggregate_.employed);
        mix(chunk.aggregate_.unemployed);
        mix(chunk.aggregate_.households);
        mix(chunk.aggregate_.low_income);
        mix(chunk.aggregate_.middle_income);
        mix(chunk.aggregate_.high_income);
        for (const auto& record : chunk.detail_) {
            mix(record.id);
            mix(record.aggregate_generation);
            mix(record.age_band);
            mix(record.income_band);
            mix(record.working_age ? 1ULL : 0ULL);
            mix(record.employed ? 1ULL : 0ULL);
        }
    }
    return hash;
}

std::uint64_t ChunkWorld::population_distribution_hash() const noexcept {
    std::uint64_t hash = 0;
    for (const auto& chunk : chunks_) {
        hash ^= splitmix64(static_cast<std::uint64_t>(static_cast<std::uint32_t>(chunk.coord_.x)) << 32U ^
            static_cast<std::uint32_t>(chunk.coord_.y) ^ chunk.aggregate_.population);
    }
    return hash;
}

std::uint64_t ChunkWorld::simulate_reference_tick(std::uint64_t tick) {
    std::uint64_t detailed_records = 0;
    for (auto& chunk : chunks_) {
        if (!chunk.resident_) chunk.resident_ = true;
        chunk.state_ = ChunkState::Hot;
        chunk.materialize(config_.seed);
        const auto start = static_cast<std::size_t>(tick % 1024ULL);
        for (std::size_t index = start; index < chunk.detail_.size(); index += 1024U) {
            auto& record = chunk.detail_[index];
            const auto before = record;
            if (tick != 0 && tick % 365ULL == 0) {
                if (record.age_band < 2U) ++record.age_band;
                record.working_age = record.age_band == 1U;
            }
            if (record.working_age) {
                record.employed = splitmix64(record.id ^ config_.seed ^ tick) % 100ULL < 58ULL + (tick % 5ULL);
            } else {
                record.employed = false;
            }
            if (splitmix64(record.id ^ (tick / 16ULL)) % 100ULL < 2ULL) {
                record.income_band = static_cast<std::uint8_t>((record.income_band + 1U) % 3U);
            }
            record.aggregate_generation = static_cast<std::uint32_t>(tick);
            chunk.apply_record_change(before, record);
            ++detailed_records;
        }
    }

    for (std::size_t index = 0; index < chunks_.size(); ++index) {
        auto& source = chunks_[index];
        const auto destination_index = (index + 1U) % chunks_.size();
        auto& destination = chunks_[destination_index];
        if (source.detail_.size() <= 1 || ((tick + index + config_.seed) % 4ULL) != 0ULL) continue;
        auto record = source.detail_.back();
        source.detail_.pop_back();
        record.home_chunk = destination.coord_;
        destination.detail_.push_back(record);
        source.remove_record_from_aggregate(record);
        destination.add_record_to_aggregate(record);
    }
    return detailed_records;
}

std::uint64_t ChunkWorld::simulate_approximate_tick(std::uint64_t tick) {
    std::uint64_t aggregate_records = 0;
    for (auto& chunk : chunks_) {
        if (!should_update(chunk.state_, tick)) continue;
        if (chunk.state_ == ChunkState::Hot && chunk.resident_) {
            chunk.update_hot(tick, config_.seed);
            const auto start = static_cast<std::size_t>(tick % 1024ULL);
            for (std::size_t index = start; index < chunk.detail_.size(); index += 1024U) {
                auto& record = chunk.detail_[index];
                const auto before = record;
                if (record.working_age) record.employed = splitmix64(record.id ^ tick ^ config_.seed) % 100ULL < 60ULL;
                chunk.apply_record_change(before, record);
            }
        } else {
            chunk.update_approximate_aggregate(tick, config_.seed);
            ++aggregate_records;
        }
    }

    for (std::size_t index = 0; index < chunks_.size(); ++index) {
        auto& source = chunks_[index];
        auto& destination = chunks_[(index + 1U) % chunks_.size()];
        if (!should_update(source.state_, tick) || !should_update(destination.state_, tick) || ((tick + index + config_.seed) % 4ULL) != 0ULL) continue;
        if (source.detail_.empty() != destination.detail_.empty()) continue;
        if (source.detail_.empty()) {
            if (source.aggregate_.population <= 1) continue;
            remove_one(source.aggregate_);
            add_one(destination.aggregate_, config_.seed ^ tick ^ index);
        } else {
            if (source.detail_.size() <= 1) continue;
            auto record = source.detail_.back();
            source.detail_.pop_back();
            record.home_chunk = destination.coord_;
            destination.detail_.push_back(record);
            source.remove_record_from_aggregate(record);
            destination.add_record_to_aggregate(record);
        }
    }
    return aggregate_records;
}

} // namespace metroplex::world
