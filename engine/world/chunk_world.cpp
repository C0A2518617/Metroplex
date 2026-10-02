#include "engine/world/chunk_world.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace metroplex::world {

std::uint64_t estimated_households(const PopulationAggregate& population) noexcept {
    if (population.population == 0U) return 0U;
    const auto adults = population.working_age_population;
    const auto seniors = population.senior_population;
    const auto parents = std::min(adults, population.child_population);
    // Two adults commonly share a dwelling; families share more often than
    // adults without dependants, while many elderly residents live alone.
    const auto demand = static_cast<long double>(adults) * 0.50L -
        static_cast<long double>(parents) * 0.15L + static_cast<long double>(seniors) * 0.70L;
    return std::min(population.population,
        std::max<std::uint64_t>(1U, static_cast<std::uint64_t>(std::ceil(demand))));
}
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
    aggregate.households = estimated_households(aggregate);
    aggregate.low_income = population * 50ULL / 100ULL;
    aggregate.middle_income = population * 35ULL / 100ULL;
    aggregate.high_income = population - aggregate.low_income - aggregate.middle_income;
    return aggregate;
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
    aggregate.households = estimated_households(aggregate);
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
    aggregate.households = estimated_households(aggregate);
}

PopulationRecord take_aggregate_record(PopulationAggregate& aggregate, std::uint64_t seed) noexcept {
    PopulationRecord record{};
    record.id = splitmix64(seed);
    if (aggregate.child_population > 0) {
        record.age_band = 0;
        --aggregate.child_population;
    } else if (aggregate.working_age_population > 0) {
        record.age_band = 1;
        --aggregate.working_age_population;
        record.employed = aggregate.employed > 0;
        if (record.employed) --aggregate.employed;
        else if (aggregate.unemployed > 0) --aggregate.unemployed;
    } else {
        record.age_band = 2;
        if (aggregate.senior_population > 0) --aggregate.senior_population;
    }
    record.working_age = record.age_band == 1U;
    if (aggregate.low_income > 0) {
        record.income_band = 0;
        --aggregate.low_income;
    } else if (aggregate.middle_income > 0) {
        record.income_band = 1;
        --aggregate.middle_income;
    } else {
        record.income_band = 2;
        if (aggregate.high_income > 0) --aggregate.high_income;
    }
    if (aggregate.population > 0) --aggregate.population;
    aggregate.households = estimated_households(aggregate);
    return record;
}

std::array<std::uint64_t, 3> proportional_counts(
    std::uint64_t total,
    std::uint64_t amount,
    std::array<std::uint64_t, 3> counts) noexcept {
    std::array<std::uint64_t, 3> result{};
    if (total == 0 || amount == 0) return result;

    std::uint64_t assigned = 0;
    std::array<long double, 3> remainders{};
    for (std::size_t index = 0; index < counts.size(); ++index) {
        const auto exact = static_cast<long double>(amount) * static_cast<long double>(counts[index]) /
            static_cast<long double>(total);
        const auto base = static_cast<std::uint64_t>(exact);
        result[index] = std::min(base, counts[index]);
        assigned += result[index];
        remainders[index] = exact - static_cast<long double>(base);
    }

    while (assigned < amount) {
        std::size_t best = counts.size();
        for (std::size_t index = 0; index < counts.size(); ++index) {
            if (result[index] >= counts[index]) continue;
            if (best == counts.size() || remainders[index] > remainders[best] ||
                (remainders[index] == remainders[best] && index < best)) best = index;
        }
        if (best == counts.size()) break;
        ++result[best];
        remainders[best] = -1.0L;
        ++assigned;
    }
    return result;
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
    aggregate.households = estimated_households(aggregate);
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

void Chunk::reconcile_aggregate() noexcept {
    if (!detail_.empty()) {
        rebuild_aggregate();
        return;
    }
    const auto age_total = aggregate_.child_population + aggregate_.working_age_population + aggregate_.senior_population;
    if (age_total < aggregate_.population) aggregate_.senior_population += aggregate_.population - age_total;
    else if (age_total > aggregate_.population) {
        const auto excess = age_total - aggregate_.population;
        aggregate_.senior_population = aggregate_.senior_population > excess ? aggregate_.senior_population - excess : 0;
    }
    const auto income_total = aggregate_.low_income + aggregate_.middle_income + aggregate_.high_income;
    if (income_total < aggregate_.population) aggregate_.high_income += aggregate_.population - income_total;
    else if (income_total > aggregate_.population) {
        const auto excess = income_total - aggregate_.population;
        aggregate_.high_income = aggregate_.high_income > excess ? aggregate_.high_income - excess : 0;
    }
    aggregate_.employed = std::min(aggregate_.employed, aggregate_.working_age_population);
    aggregate_.unemployed = aggregate_.working_age_population - aggregate_.employed;
    aggregate_.households = estimated_households(aggregate_);
}

void Chunk::migrate_population_to(Chunk& destination, std::uint64_t amount, std::uint64_t seed) {
    if (amount == 0) return;
    if (amount > aggregate_.population) throw std::invalid_argument("migration exceeds source population");

    if (!destination.detail_.empty()) {
        if (amount > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max() - destination.detail_.size())) {
            throw std::overflow_error("migration detail exceeds addressable memory");
        }
        destination.detail_.reserve(destination.detail_.size() + static_cast<std::size_t>(amount));
    }

    if (detail_.empty() && destination.detail_.empty()) {
        const auto moved_age = proportional_counts(
            aggregate_.population,
            amount,
            {aggregate_.child_population, aggregate_.working_age_population, aggregate_.senior_population});
        const auto moved_income = proportional_counts(
            aggregate_.population,
            amount,
            {aggregate_.low_income, aggregate_.middle_income, aggregate_.high_income});
        const auto moved_working = moved_age[1];
        const auto moved_employed = proportional_counts(
            aggregate_.working_age_population,
            moved_working,
            {aggregate_.employed, aggregate_.unemployed, 0})[0];

        aggregate_.population -= amount;
        aggregate_.child_population -= moved_age[0];
        aggregate_.working_age_population -= moved_age[1];
        aggregate_.senior_population -= moved_age[2];
        aggregate_.employed -= moved_employed;
        aggregate_.unemployed -= moved_working - moved_employed;
        aggregate_.low_income -= moved_income[0];
        aggregate_.middle_income -= moved_income[1];
        aggregate_.high_income -= moved_income[2];
        aggregate_.households = estimated_households(aggregate_);

        destination.aggregate_.population += amount;
        destination.aggregate_.child_population += moved_age[0];
        destination.aggregate_.working_age_population += moved_age[1];
        destination.aggregate_.senior_population += moved_age[2];
        destination.aggregate_.employed += moved_employed;
        destination.aggregate_.unemployed += moved_working - moved_employed;
        destination.aggregate_.low_income += moved_income[0];
        destination.aggregate_.middle_income += moved_income[1];
        destination.aggregate_.high_income += moved_income[2];
        destination.aggregate_.households = estimated_households(destination.aggregate_);
        return;
    }

    for (std::uint64_t index = 0; index < amount; ++index) {
        PopulationRecord record{};
        if (detail_.empty()) {
            record = take_aggregate_record(aggregate_, seed ^ index);
        } else {
            record = detail_.back();
            detail_.pop_back();
            remove_record_from_aggregate(record);
        }
        record.home_chunk = destination.coord_;
        if (!destination.detail_.empty()) destination.detail_.push_back(record);
        destination.add_record_to_aggregate(record);
    }
}

void Chunk::update_approximate_aggregate(std::uint64_t tick, std::uint64_t seed, bool enable_employment, bool enable_income) noexcept {
    aggregate_.generation = tick;
    const auto phase = splitmix64(seed ^ population_id(seed, coord_, tick)) % 9ULL;
    const auto rate = 56ULL + phase;
    if (enable_employment) aggregate_.employed = aggregate_.working_age_population * rate / 100ULL;
    aggregate_.unemployed = aggregate_.working_age_population - aggregate_.employed;
    if (enable_income && phase == 0ULL && aggregate_.middle_income > 0) {
        --aggregate_.middle_income;
        ++aggregate_.high_income;
    } else if (enable_income && phase == 1ULL && aggregate_.high_income > 0) {
        --aggregate_.high_income;
        ++aggregate_.middle_income;
    }
    ++aggregate_update_count_;
}

ChunkWorld::ChunkWorld(WorldConfig config) : ChunkWorld(config, {}) {}

ChunkWorld::ChunkWorld(WorldConfig config, std::span<const ChunkCoord> coordinates) : config_(config) {
    if (config_.chunk_count == 0) throw std::invalid_argument("ChunkWorld requires at least one chunk");
    if (config_.chunk_count > static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max())) {
        throw std::invalid_argument("chunk count exceeds coordinate range");
    }
    if (!coordinates.empty() && coordinates.size() != config_.chunk_count)
        throw std::invalid_argument("ChunkWorld coordinate count mismatch");

    chunks_.reserve(config_.chunk_count);
    index_.reserve(config_.chunk_count);
    const auto base_population = config_.population / config_.chunk_count;
    const auto remainder = config_.population % config_.chunk_count;
    for (std::uint32_t index = 0; index < config_.chunk_count; ++index) {
        const ChunkCoord default_coord{
            static_cast<std::int32_t>(index % 2048U),
            static_cast<std::int32_t>(index / 2048U),
        };
        const auto coord = coordinates.empty() ? default_coord : coordinates[index];
        const auto population = base_population + (index < remainder ? 1ULL : 0ULL);
        chunks_.emplace_back(coord, ChunkState::Cold, true, make_aggregate(population));
        if (!index_.emplace(coord, static_cast<ChunkIndex>(index)).second)
            throw std::invalid_argument("ChunkWorld duplicate coordinate");
    }
}

ChunkWorld ChunkWorld::aggregate_snapshot() const {
    ChunkWorld result(config_);
    result.chunks_.clear();
    result.index_.clear();
    for (const auto& chunk : chunks_) {
        result.index_.emplace(chunk.coord_, static_cast<ChunkIndex>(result.chunks_.size()));
        result.chunks_.emplace_back(chunk.coord_, ChunkState::Cold, chunk.resident_, chunk.aggregate_);
    }
    return result;
}

Chunk* ChunkWorld::find(ChunkCoord coord) noexcept {
    const auto found = index_.find(coord);
    return found == index_.end() ? nullptr : &chunks_[found->second];
}

const Chunk* ChunkWorld::find(ChunkCoord coord) const noexcept {
    const auto found = index_.find(coord);
    return found == index_.end() ? nullptr : &chunks_[found->second];
}

const Chunk* ChunkWorld::find_nearest_world_chunk(
    double world_x, double world_z, double chunk_world_size) const noexcept {
    if (!std::isfinite(world_x) || !std::isfinite(world_z) ||
        !std::isfinite(chunk_world_size) || chunk_world_size <= 0.0 ||
        chunks_.empty()) return nullptr;

    const ChunkCoord target{
        static_cast<std::int32_t>(std::floor(world_x / chunk_world_size)),
        static_cast<std::int32_t>(std::floor(world_z / chunk_world_size))};
    if (const auto* exact = find(target)) return exact;

    const Chunk* nearest = nullptr;
    double nearest_distance = std::numeric_limits<double>::infinity();
    for (const auto& chunk : chunks_) {
        const auto dx = static_cast<double>(chunk.coord().x) -
            static_cast<double>(target.x);
        const auto dz = static_cast<double>(chunk.coord().y) -
            static_cast<double>(target.y);
        const auto distance = dx * dx + dz * dz;
        if (distance < nearest_distance) {
            nearest = &chunk;
            nearest_distance = distance;
        }
    }
    return nearest;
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

bool ChunkWorld::set_chunk_population(ChunkCoord coord, std::uint64_t population) {
    auto* chunk = find(coord);
    if (chunk == nullptr) return false;
    if (!chunk->detail_.empty()) chunk->dematerialize();
    const auto generation = chunk->aggregate_.generation + 1U;
    chunk->aggregate_ = make_aggregate(population);
    chunk->aggregate_.generation = generation;
    config_.population = total_population();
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

ChunkWorldPersistentState ChunkWorld::capture_persistent_state() const {
    ChunkWorldPersistentState result{};
    result.config = config_;
    result.transition_count = transition_count_;
    result.event_counts = event_counts_;
    result.chunks.reserve(chunks_.size());
    for (const auto& chunk : chunks_) {
        result.chunks.push_back({chunk.coord_, chunk.state_, chunk.resident_, chunk.aggregate_, chunk.detail_,
            chunk.hot_update_count_, chunk.aggregate_update_count_, chunk.seed_});
    }
    return result;
}

bool ChunkWorld::restore_persistent_state(const ChunkWorldPersistentState& state, std::string* error) {
    const auto fail = [error](const char* message) {
        if (error != nullptr) *error = message;
        return false;
    };
    if (state.config.chunk_count == 0 || state.chunks.size() != state.config.chunk_count) return fail("world chunk count mismatch");
    if (state.config.chunk_count > static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max())) return fail("world chunk count out of range");
    std::unordered_map<ChunkCoord, std::uint32_t, ChunkCoordHash> seen;
    seen.reserve(state.chunks.size());
    for (const auto& saved : state.chunks) {
        if (!is_valid_chunk_state(saved.state) || saved.aggregate.population == 0 &&
            saved.aggregate.child_population + saved.aggregate.working_age_population + saved.aggregate.senior_population != 0) {
            return fail("invalid world chunk record");
        }
        if (!seen.emplace(saved.coord, 1U).second) return fail("duplicate world chunk coordinate");
        if (saved.detail.size() > saved.aggregate.population) return fail("world detail count exceeds population");
    }
    config_ = state.config;
    chunks_.clear();
    index_.clear();
    chunks_.reserve(state.chunks.size());
    index_.reserve(state.chunks.size());
    for (const auto& saved : state.chunks) {
        auto aggregate = saved.aggregate;
        // Saves produced before cumulative external-migration rounding was
        // fixed can contain hundreds of residents but virtually no children or
        // working-age adults. Repair only the unmistakable aggregate-only
        // signature; detailed population records remain authoritative.
        if (saved.detail.empty() && aggregate.population >= 4U &&
            aggregate.child_population <= aggregate.population / 10U &&
            aggregate.working_age_population <= aggregate.population / 10U) {
            const auto generation = aggregate.generation;
            aggregate = make_aggregate(aggregate.population);
            aggregate.generation = generation;
        }
        chunks_.emplace_back(saved.coord, saved.state, saved.resident, aggregate);
        auto& chunk = chunks_.back();
        chunk.detail_ = saved.detail;
        chunk.hot_update_count_ = saved.hot_update_count;
        chunk.aggregate_update_count_ = saved.aggregate_update_count;
        chunk.seed_ = saved.seed;
        index_.emplace(saved.coord, static_cast<ChunkIndex>(chunks_.size() - 1U));
    }
    transition_count_ = state.transition_count;
    event_counts_ = state.event_counts;
    return validate_invariants() ? true : fail("restored world invariant failure");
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

PopulationMigrationResult ChunkWorld::apply_internal_migration(std::span<const PopulationMigrationFlow> flows) {
    PopulationMigrationResult result{};
    result.population_before = total_population();
    std::vector<std::uint64_t> outgoing(chunks_.size(), 0);
    for (const auto& flow : flows) {
        result.requested_population += flow.population;
        if (flow.origin_index >= chunks_.size() || flow.destination_index >= chunks_.size() ||
            flow.origin_index == flow.destination_index || flow.population == 0) {
            return result;
        }
        if (outgoing[flow.origin_index] > std::numeric_limits<std::uint64_t>::max() - flow.population) {
            return result;
        }
        outgoing[flow.origin_index] += flow.population;
    }
    for (std::size_t index = 0; index < chunks_.size(); ++index) {
        if (outgoing[index] > chunks_[index].aggregate_.population) return result;
    }

    std::vector<std::uint64_t> incoming(chunks_.size(), 0);
    for (const auto& flow : flows) {
        if (incoming[flow.destination_index] > std::numeric_limits<std::uint64_t>::max() - flow.population) {
            return result;
        }
        incoming[flow.destination_index] += flow.population;
    }
    for (std::size_t index = 0; index < chunks_.size(); ++index) {
        if (incoming[index] == 0 || chunks_[index].detail_.empty()) continue;
        if (incoming[index] > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max() - chunks_[index].detail_.size())) {
            return result;
        }
        chunks_[index].detail_.reserve(chunks_[index].detail_.size() + static_cast<std::size_t>(incoming[index]));
    }

    for (const auto& flow : flows) {
        auto& source = chunks_[flow.origin_index];
        auto& destination = chunks_[flow.destination_index];
        source.migrate_population_to(destination, flow.population, config_.seed ^ result.applied_population);
        result.applied_population += flow.population;
    }
    result.population_after = total_population();
    result.valid = result.applied_population == result.requested_population &&
        result.population_before == result.population_after;
    event_counts_.migration += result.applied_population;
    return result;
}

PopulationExternalMigrationResult ChunkWorld::apply_external_migration(
    std::span<const PopulationExternalMigration> changes) {
    PopulationExternalMigrationResult result{};
    result.population_before = total_population();
    std::vector<std::uint64_t> incoming(chunks_.size(), 0);
    std::vector<std::uint64_t> outgoing(chunks_.size(), 0);
    for (const auto& change : changes) {
        if (change.chunk_index >= chunks_.size() ||
            incoming[change.chunk_index] > std::numeric_limits<std::uint64_t>::max() - change.in_population ||
            outgoing[change.chunk_index] > std::numeric_limits<std::uint64_t>::max() - change.out_population ||
            result.requested_in_population > std::numeric_limits<std::uint64_t>::max() - change.in_population ||
            result.requested_out_population > std::numeric_limits<std::uint64_t>::max() - change.out_population) return result;
        incoming[change.chunk_index] += change.in_population;
        outgoing[change.chunk_index] += change.out_population;
        result.requested_in_population += change.in_population;
        result.requested_out_population += change.out_population;
    }
    for (std::size_t index = 0; index < chunks_.size(); ++index) {
        if (outgoing[index] > chunks_[index].aggregate_.population) return result;
        const auto remaining = chunks_[index].aggregate_.population - outgoing[index];
        if (incoming[index] > std::numeric_limits<std::uint64_t>::max() - remaining) return result;
    }
    for (std::size_t index = 0; index < chunks_.size(); ++index) {
        if (incoming[index] == 0 && outgoing[index] == 0) continue;
        auto& chunk = chunks_[index];
        if (!chunk.detail_.empty()) chunk.dematerialize();
        auto& aggregate = chunk.aggregate_;
        const auto remove = [&](std::uint64_t amount) {
            if (amount == 0) return;
            const auto ages = proportional_counts(aggregate.population, amount,
                {aggregate.child_population, aggregate.working_age_population, aggregate.senior_population});
            const auto incomes = proportional_counts(aggregate.population, amount,
                {aggregate.low_income, aggregate.middle_income, aggregate.high_income});
            const auto working = ages[1];
            const auto employed = proportional_counts(aggregate.working_age_population, working,
                {aggregate.employed, aggregate.unemployed, 0})[0];
            aggregate.population -= amount;
            aggregate.child_population -= ages[0];
            aggregate.working_age_population -= ages[1];
            aggregate.senior_population -= ages[2];
            aggregate.employed -= employed;
            aggregate.unemployed -= working - employed;
            aggregate.low_income -= incomes[0];
            aggregate.middle_income -= incomes[1];
            aggregate.high_income -= incomes[2];
        };
        remove(outgoing[index]);
        if (incoming[index] > 0) {
            const auto added = incoming[index];
            // Arrival demographics belong to the regional source population;
            // they must not repair the destination's age/income distribution.
            const auto phase = (event_counts_.migration + result.applied_in_population) % 100U;
            const auto profile = [](std::uint64_t count, bool income) {
                const auto first = income ? count / 2U : count / 5U;
                const auto remaining = count - first;
                const auto second = income ? remaining / 10U * 7U + remaining % 10U * 7U / 10U :
                    remaining / 16U * 13U + remaining % 16U * 13U / 16U;
                return std::array<std::uint64_t, 3>{first, second, remaining - second};
            };
            auto ages = profile(phase + added, false), incomes = profile(phase + added, true);
            const auto previous_ages = profile(phase, false), previous_incomes = profile(phase, true);
            for (std::size_t part = 0; part < 3U; ++part) {
                ages[part] -= previous_ages[part];
                incomes[part] -= previous_incomes[part];
            }
            const auto working = ages[1];
            const auto employed = working * 60U / 100U;
            const std::array<std::uint64_t, 3> employment{employed, working - employed, 0U};
            aggregate.population += added;
            aggregate.child_population += ages[0];
            aggregate.working_age_population += ages[1];
            aggregate.senior_population += ages[2];
            aggregate.employed += employment[0];
            aggregate.unemployed += employment[1];
            aggregate.low_income += incomes[0];
            aggregate.middle_income += incomes[1];
            aggregate.high_income += incomes[2];
        }
        aggregate.households = estimated_households(aggregate);
        aggregate.generation += 1U;
        result.applied_in_population += incoming[index];
        result.applied_out_population += outgoing[index];
    }
    config_.population = total_population();
    result.population_after = total_population();
    result.valid = result.applied_in_population == result.requested_in_population &&
        result.applied_out_population == result.requested_out_population;
    event_counts_.migration += result.applied_in_population + result.applied_out_population;
    return result;
}

bool ChunkWorld::apply_age_transitions(std::size_t index, std::uint64_t adults,
    std::uint64_t retirees) noexcept {
    if (index >= chunks_.size()) return false;
    auto& chunk = chunks_[index];
    auto& aggregate = chunk.aggregate_;
    if (adults > aggregate.child_population || retirees > aggregate.working_age_population)
        return false;
    if (!chunk.detail_.empty()) chunk.dematerialize();
    const auto employed_retirees = proportional_counts(aggregate.working_age_population,
        retirees, {aggregate.employed, aggregate.unemployed, 0U})[0];
    aggregate.child_population -= adults;
    aggregate.working_age_population += adults;
    aggregate.working_age_population -= retirees;
    aggregate.senior_population += retirees;
    aggregate.employed -= employed_retirees;
    aggregate.unemployed = aggregate.working_age_population - aggregate.employed;
    aggregate.households = estimated_households(aggregate);
    ++aggregate.generation;
    event_counts_.aging += adults + retirees;
    if (chunk.state_ == ChunkState::Hot && chunk.resident_) chunk.materialize(config_.seed);
    return true;
}

PopulationDemographicResult ChunkWorld::apply_demographic_changes(
    std::span<const PopulationDemographicChange> changes) {
    PopulationDemographicResult result{};
    result.population_before = total_population();
    result.population_after = result.population_before;
    std::vector<PopulationDemographicChange> totals(chunks_.size());
    const auto add = [](std::uint64_t& total, std::uint64_t amount) {
        if (amount > std::numeric_limits<std::uint64_t>::max() - total) return false;
        total += amount;
        return true;
    };
    for (const auto& change : changes) {
        if (change.chunk_index >= chunks_.size()) return result;
        auto& total = totals[change.chunk_index];
        if (!add(total.births, change.births) ||
            !add(total.child_deaths, change.child_deaths) ||
            !add(total.working_age_deaths, change.working_age_deaths) ||
            !add(total.senior_deaths, change.senior_deaths) ||
            !add(result.requested_births, change.births) ||
            !add(result.requested_deaths, change.child_deaths) ||
            !add(result.requested_deaths, change.working_age_deaths) ||
            !add(result.requested_deaths, change.senior_deaths)) return result;
    }
    std::uint64_t total_deaths = 0U;
    for (std::size_t index = 0; index < chunks_.size(); ++index) {
        auto& change = totals[index];
        const auto& aggregate = chunks_[index].aggregate_;
        change.births = std::min(change.births, aggregate.working_age_population);
        change.child_deaths = std::min(change.child_deaths, aggregate.child_population);
        change.working_age_deaths = std::min(change.working_age_deaths, aggregate.working_age_population);
        change.senior_deaths = std::min(change.senior_deaths, aggregate.senior_population);
        total_deaths += change.child_deaths + change.working_age_deaths + change.senior_deaths;
    }
    auto birth_headroom = std::numeric_limits<std::uint64_t>::max() -
        (result.population_before - total_deaths);
    for (std::size_t index = 0; index < chunks_.size(); ++index) {
        const auto& change = totals[index];
        const auto deaths = change.child_deaths + change.working_age_deaths + change.senior_deaths;
        const auto births = std::min(change.births, birth_headroom);
        birth_headroom -= births;
        if (deaths == 0U && births == 0U) continue;
        auto& chunk = chunks_[index];
        // Invalidate detailed records before the aggregate update, then restore
        // Hot detail immediately so saves and consumers observe a valid world.
        if (!chunk.detail_.empty()) chunk.dematerialize();
        auto& aggregate = chunk.aggregate_;
        const auto removed_income = proportional_counts(aggregate.population, deaths,
            {aggregate.low_income, aggregate.middle_income, aggregate.high_income});
        const auto removed_employed = proportional_counts(aggregate.working_age_population,
            change.working_age_deaths, {aggregate.employed, aggregate.unemployed, 0U})[0];
        // Newborn household-income mix follows the pre-change population,
        // while their age and employment are always child/non-working.
        const auto added_income = proportional_counts(aggregate.population, births,
            {aggregate.low_income, aggregate.middle_income, aggregate.high_income});
        aggregate.population = aggregate.population - deaths + births;
        aggregate.child_population = aggregate.child_population - change.child_deaths + births;
        aggregate.working_age_population -= change.working_age_deaths;
        aggregate.senior_population -= change.senior_deaths;
        aggregate.employed -= removed_employed;
        aggregate.unemployed = aggregate.working_age_population - aggregate.employed;
        aggregate.low_income = aggregate.low_income - removed_income[0] + added_income[0];
        aggregate.middle_income = aggregate.middle_income - removed_income[1] + added_income[1];
        aggregate.high_income = aggregate.high_income - removed_income[2] + added_income[2];
        aggregate.households = estimated_households(aggregate);
        ++aggregate.generation;
        if (chunk.state_ == ChunkState::Hot && chunk.resident_) chunk.materialize(config_.seed);
        result.applied_births += births;
        result.applied_deaths += deaths;
    }
    config_.population = total_population();
    result.population_after = config_.population;
    result.valid = true;
    return result;
}

std::uint64_t ChunkWorld::simulate_reference_tick(std::uint64_t tick, bool enable_migration, bool enable_employment, bool enable_income) {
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
            if (enable_employment && record.working_age) {
                record.employed = splitmix64(record.id ^ config_.seed ^ tick) % 100ULL < 58ULL + (tick % 5ULL);
            } else if (record.age_band != 1U) {
                record.employed = false;
            }
            if (enable_income && splitmix64(record.id ^ (tick / 16ULL)) % 100ULL < 2ULL) {
                record.income_band = static_cast<std::uint8_t>((record.income_band + 1U) % 3U);
            }
            record.aggregate_generation = static_cast<std::uint32_t>(tick);
            event_counts_.aging += before.age_band != record.age_band ? 1ULL : 0ULL;
            event_counts_.employment += before.employed != record.employed ? 1ULL : 0ULL;
            event_counts_.income += before.income_band != record.income_band ? 1ULL : 0ULL;
            chunk.apply_record_change(before, record);
            ++detailed_records;
        }
    }

    if (!enable_migration) return detailed_records;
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
        ++event_counts_.migration;
    }
    return detailed_records;
}

std::uint64_t ChunkWorld::simulate_approximate_tick(std::uint64_t tick, std::uint32_t warm_period, std::uint32_t cold_period, bool enable_migration, bool enable_employment, bool enable_income) {
    warm_period = std::max(1U, warm_period);
    cold_period = std::max(warm_period, cold_period);
    std::uint64_t aggregate_records = 0;
    for (auto& chunk : chunks_) {
        const auto due = chunk.state_ == ChunkState::Hot ||
            (chunk.state_ == ChunkState::Warm && tick % warm_period == 0) ||
            (chunk.state_ == ChunkState::Cold && tick % cold_period == 0);
        if (!due) continue;
        if (chunk.state_ == ChunkState::Hot && chunk.resident_) {
            chunk.update_hot(tick, config_.seed);
            const auto start = static_cast<std::size_t>(tick % 1024ULL);
            for (std::size_t index = start; index < chunk.detail_.size(); index += 1024U) {
                auto& record = chunk.detail_[index];
                const auto before = record;
                if (enable_employment && record.working_age) record.employed = splitmix64(record.id ^ tick ^ config_.seed) % 100ULL < 60ULL;
                event_counts_.employment += before.employed != record.employed ? 1ULL : 0ULL;
                chunk.apply_record_change(before, record);
            }
        } else {
            const auto before = chunk.aggregate_;
            chunk.update_approximate_aggregate(tick, config_.seed, enable_employment, enable_income);
            const auto difference = [](std::uint64_t left, std::uint64_t right) { return left > right ? left - right : right - left; };
            event_counts_.employment += difference(before.employed, chunk.aggregate_.employed);
            event_counts_.income += (difference(before.low_income, chunk.aggregate_.low_income) +
                difference(before.middle_income, chunk.aggregate_.middle_income) +
                difference(before.high_income, chunk.aggregate_.high_income)) / 2ULL;
            ++aggregate_records;
        }
    }

    if (!enable_migration) return aggregate_records;
    for (std::size_t index = 0; index < chunks_.size(); ++index) {
        auto& source = chunks_[index];
        auto& destination = chunks_[(index + 1U) % chunks_.size()];
        // Migration is an aggregate transition in its own right. The previous
        // implementation skipped transfers whenever either endpoint was not due
        // for a demographic update, which caused long-run distribution drift.
        if (((tick + index + config_.seed) % 4ULL) != 0ULL) continue;
        if (source.detail_.empty()) {
            if (source.aggregate_.population <= 1) continue;
            auto record = take_aggregate_record(source.aggregate_, config_.seed ^ tick ^ index);
            record.home_chunk = destination.coord_;
            if (!destination.detail_.empty()) destination.detail_.push_back(record);
            destination.add_record_to_aggregate(record);
            ++event_counts_.migration;
            aggregate_records += 2;
        } else {
            if (source.detail_.size() <= 1) continue;
            auto record = source.detail_.back();
            source.detail_.pop_back();
            record.home_chunk = destination.coord_;
            source.remove_record_from_aggregate(record);
            if (!destination.detail_.empty()) destination.detail_.push_back(record);
            destination.add_record_to_aggregate(record);
            ++event_counts_.migration;
            ++aggregate_records;
        }
    }
    if (tick % 256ULL == 0ULL) {
        for (auto& chunk : chunks_) chunk.reconcile_aggregate();
        aggregate_records += chunks_.size();
    }
    return aggregate_records;
}

} // namespace metroplex::world
