#include "engine/simulation/migration_feedback.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>

namespace metroplex::simulation {
namespace {

double clamp01(double value) noexcept {
    return std::clamp(value, 0.0, 1.0);
}

double normalized_weight(double value) noexcept {
    return std::isfinite(value) && value > 0.0 ? value : 0.0;
}

std::uint64_t bounded_population(double population, double fraction) noexcept {
    if (!std::isfinite(population) || !std::isfinite(fraction) || population <= 0.0 || fraction <= 0.0) return 0;
    const auto bounded = population * fraction;
    if (bounded >= static_cast<double>(std::numeric_limits<std::uint64_t>::max())) {
        return std::numeric_limits<std::uint64_t>::max();
    }
    return static_cast<std::uint64_t>(bounded);
}

struct Candidate {
    std::size_t index = 0;
    std::uint32_t distance = 0;
    double utility = 0.0;
};

} // namespace

MigrationAttractivenessSystem::MigrationAttractivenessSystem(
    std::size_t chunk_count,
    MigrationAttractivenessConfig config)
    : config_(config), states_(chunk_count), last_destination_desired_(chunk_count),
      last_destination_realized_(chunk_count), last_destination_housing_blocked_(chunk_count) {
    config_.update_period = std::max(1U, config_.update_period);
    config_.candidate_radius = std::clamp(config_.candidate_radius, 1U, 64U);
    config_.maximum_destinations = std::clamp(config_.maximum_destinations, 1U, 64U);
    config_.global_candidates = std::min(config_.global_candidates, 256U);
    const auto total_weight = normalized_weight(config_.employment_weight) +
        normalized_weight(config_.income_weight) + normalized_weight(config_.infrastructure_weight);
    if (total_weight <= 0.0) {
        config_.employment_weight = 1.0;
        config_.income_weight = 0.0;
        config_.infrastructure_weight = 0.0;
    } else {
        config_.employment_weight = normalized_weight(config_.employment_weight) / total_weight;
        config_.income_weight = normalized_weight(config_.income_weight) / total_weight;
        config_.infrastructure_weight = normalized_weight(config_.infrastructure_weight) / total_weight;
    }
    config_.smoothing_rate = clamp01(config_.smoothing_rate);
    config_.recovery_rate = clamp01(config_.recovery_rate);
    config_.degradation_rate = clamp01(config_.degradation_rate);
    config_.hysteresis_threshold = clamp01(config_.hysteresis_threshold);
    config_.migration_threshold = clamp01(config_.migration_threshold);
    config_.maximum_outbound_fraction = clamp01(config_.maximum_outbound_fraction);
    config_.maximum_inbound_fraction = clamp01(config_.maximum_inbound_fraction);
    config_.working_capacity_fraction = clamp01(config_.working_capacity_fraction);
    config_.distance_decay = std::max(0.0, config_.distance_decay);
}

double MigrationAttractivenessSystem::score_chunk(
    std::size_t index,
    const world::ChunkWorld& world,
    const economy::AggregateEconomy& economy,
    double mean_income) const noexcept {
    const auto& aggregate = world.chunks()[index].aggregate();
    const auto& economy_chunk = economy.chunks()[index];
    double labor = 0.0;
    double employment = 0.0;
    for (const auto& sector : economy_chunk.sectors) {
        labor += std::max(0.0, sector.labor_supply);
        employment += std::max(0.0, sector.employment);
    }
    const auto employment_signal = labor > 0.0 ? clamp01(employment / labor) : 0.5;
    const auto households = static_cast<double>(std::max<std::uint64_t>(1ULL, aggregate.households));
    const auto local_income = std::max(0.0, economy_chunk.household_income) / households;
    double income_signal = 0.5;
    if (mean_income > 0.0) {
        income_signal = clamp01(0.5 + 0.5 * (local_income / mean_income - 1.0));
    }
    const auto infrastructure_signal = clamp01(economy_chunk.infrastructure_condition);
    return clamp01(config_.employment_weight * employment_signal +
        config_.income_weight * income_signal + config_.infrastructure_weight * infrastructure_signal);
}

MigrationTickMetrics MigrationAttractivenessSystem::tick(
    std::uint64_t tick_value,
    world::ChunkWorld& world,
    const economy::AggregateEconomy& economy) {
    return tick(tick_value, world, economy, {});
}

MigrationTickMetrics MigrationAttractivenessSystem::tick(
    std::uint64_t tick_value,
    world::ChunkWorld& world,
    const economy::AggregateEconomy& economy,
    std::span<const std::uint64_t> housing_capacity_people) {
    last_metrics_ = {};
    last_flows_.clear();
    std::fill(last_destination_desired_.begin(), last_destination_desired_.end(), 0);
    std::fill(last_destination_realized_.begin(), last_destination_realized_.end(), 0);
    std::fill(last_destination_housing_blocked_.begin(), last_destination_housing_blocked_.end(), 0);
    if (!config_.enabled || tick_value % config_.update_period != 0 || states_.size() != world.chunks().size() ||
        economy.chunks().size() != world.chunks().size() ||
        (!housing_capacity_people.empty() && housing_capacity_people.size() != world.chunks().size())) {
        return last_metrics_;
    }
    const bool housing_constraint_active = !housing_capacity_people.empty();

    const auto generation_start = std::chrono::steady_clock::now();
    double income_total = 0.0;
    double household_total = 0.0;
    for (std::size_t index = 0; index < world.chunks().size(); ++index) {
        const auto households = static_cast<double>(world.chunks()[index].aggregate().households);
        income_total += std::max(0.0, economy.chunks()[index].household_income);
        household_total += households;
    }
    const auto mean_income = household_total > 0.0 ? income_total / household_total : 0.0;
    for (std::size_t index = 0; index < states_.size(); ++index) {
        auto& state = states_[index];
        state.raw_attractiveness = score_chunk(index, world, economy, mean_income);
        const auto delta = state.raw_attractiveness - state.smoothed_attractiveness;
        if (std::abs(delta) >= config_.hysteresis_threshold) {
            const auto rate = delta >= 0.0 ? config_.recovery_rate : config_.degradation_rate;
            state.smoothed_attractiveness = clamp01(state.smoothed_attractiveness + rate * delta);
        }
    }

    std::vector<std::size_t> global_candidates(world.chunks().size());
    for (std::size_t index = 0; index < global_candidates.size(); ++index) global_candidates[index] = index;
    const auto global_count = std::min<std::size_t>(config_.global_candidates, global_candidates.size());
    std::partial_sort(global_candidates.begin(), global_candidates.begin() + static_cast<std::ptrdiff_t>(global_count), global_candidates.end(),
        [this](std::size_t left, std::size_t right) {
            if (states_[left].smoothed_attractiveness != states_[right].smoothed_attractiveness) {
                return states_[left].smoothed_attractiveness > states_[right].smoothed_attractiveness;
            }
            return left < right;
        });

    std::vector<std::uint64_t> outbound_remaining(world.chunks().size(), 0);
    std::vector<std::uint64_t> inbound_remaining(world.chunks().size(), 0);
    for (std::size_t index = 0; index < world.chunks().size(); ++index) {
        outbound_remaining[index] = bounded_population(
            static_cast<double>(world.chunks()[index].aggregate().population), config_.maximum_outbound_fraction);
        if (housing_constraint_active) {
            inbound_remaining[index] = housing_capacity_people[index];
        } else {
            const auto& aggregate = world.chunks()[index].aggregate();
            const auto capacity = bounded_population(static_cast<double>(aggregate.population), config_.maximum_inbound_fraction) +
                bounded_population(static_cast<double>(aggregate.working_age_population), config_.working_capacity_fraction);
            inbound_remaining[index] = std::max<std::uint64_t>(1ULL, capacity);
        }
    }

    std::uint64_t candidate_pairs = 0;
    for (std::size_t origin = 0; origin < world.chunks().size(); ++origin) {
        if (outbound_remaining[origin] == 0) continue;
        const auto origin_coord = world.chunks()[origin].coord();
        std::vector<Candidate> candidates;
        const auto radius = static_cast<std::int32_t>(config_.candidate_radius);
        for (std::int32_t dy = -radius; dy <= radius; ++dy) {
            for (std::int32_t dx = -radius; dx <= radius; ++dx) {
                const auto distance = static_cast<std::uint32_t>(std::abs(dx) + std::abs(dy));
                if (distance == 0 || distance > config_.candidate_radius) continue;
                const auto* destination = world.find({origin_coord.x + dx, origin_coord.y + dy});
                if (destination == nullptr) continue;
                const auto destination_index = static_cast<std::size_t>(destination - world.chunks().data());
                candidates.push_back({destination_index, distance, 0.0});
            }
        }
        for (std::size_t candidate_index = 0; candidate_index < global_count; ++candidate_index) {
            const auto destination_index = global_candidates[candidate_index];
            if (destination_index == origin) continue;
            const auto dx = std::abs(origin_coord.x - world.chunks()[destination_index].coord().x);
            const auto dy = std::abs(origin_coord.y - world.chunks()[destination_index].coord().y);
            candidates.push_back({destination_index, static_cast<std::uint32_t>(dx + dy), 0.0});
        }
        std::sort(candidates.begin(), candidates.end(), [](const Candidate& left, const Candidate& right) {
            if (left.index != right.index) return left.index < right.index;
            return left.distance < right.distance;
        });
        candidates.erase(std::unique(candidates.begin(), candidates.end(), [](const Candidate& left, const Candidate& right) {
            return left.index == right.index;
        }), candidates.end());
        for (auto& candidate : candidates) {
            const auto score_delta = states_[candidate.index].smoothed_attractiveness - states_[origin].smoothed_attractiveness;
            if (score_delta <= config_.migration_threshold || (!housing_constraint_active && inbound_remaining[candidate.index] == 0)) continue;
            candidate.utility = (score_delta - config_.migration_threshold) *
                std::exp(-config_.distance_decay * static_cast<double>(candidate.distance));
        }
        std::sort(candidates.begin(), candidates.end(), [](const Candidate& left, const Candidate& right) {
            if (left.utility != right.utility) return left.utility > right.utility;
            return left.index < right.index;
        });
        std::size_t accepted = 0;
        for (const auto& candidate : candidates) {
            if (accepted >= config_.maximum_destinations || candidate.utility <= 0.0 || outbound_remaining[origin] == 0) break;
            ++candidate_pairs;
            const auto origin_population = static_cast<double>(world.chunks()[origin].aggregate().population);
            const auto desired = bounded_population(origin_population,
                config_.maximum_outbound_fraction * std::min(1.0, candidate.utility));
            const auto rate_limited = std::min(desired, outbound_remaining[origin]);
            const auto amount = std::min(rate_limited, inbound_remaining[candidate.index]);
            last_metrics_.desired_population += rate_limited;
            last_destination_desired_[candidate.index] += rate_limited;
            if (housing_constraint_active) {
                const auto blocked = rate_limited - amount;
                last_metrics_.housing_blocked_population += blocked;
                last_destination_housing_blocked_[candidate.index] += blocked;
            }
            if (amount == 0) continue;
            last_flows_.push_back({static_cast<std::uint32_t>(origin), static_cast<std::uint32_t>(candidate.index), amount});
            outbound_remaining[origin] -= amount;
            inbound_remaining[candidate.index] -= amount;
            ++accepted;
        }
    }

    const auto generation_end = std::chrono::steady_clock::now();
    last_metrics_.generation_ms = std::chrono::duration<double, std::milli>(generation_end - generation_start).count();
    last_metrics_.updated = true;
    last_metrics_.chunks_scored = states_.size();
    last_metrics_.candidate_pairs_evaluated = candidate_pairs;
    last_metrics_.flows_generated = last_flows_.size();
    for (const auto& flow : last_flows_) {
        last_metrics_.outbound_population += flow.population;
        last_metrics_.inbound_population += flow.population;
        last_destination_realized_[flow.destination_index] += flow.population;
    }

    const auto application_start = std::chrono::steady_clock::now();
    const auto result = world.apply_internal_migration(last_flows_);
    const auto application_end = std::chrono::steady_clock::now();
    last_metrics_.application_ms = std::chrono::duration<double, std::milli>(application_end - application_start).count();
    last_metrics_.realized_population = result.applied_population;
    last_metrics_.population_conserved = result.valid && result.population_before == result.population_after;
    for (std::size_t left = 0; left < last_flows_.size(); ++left) {
        for (std::size_t right = left + 1; right < last_flows_.size(); ++right) {
            if (last_flows_[left].origin_index == last_flows_[right].destination_index &&
                last_flows_[left].destination_index == last_flows_[right].origin_index) {
                last_metrics_.bidirectional_churn += std::min(last_flows_[left].population, last_flows_[right].population);
            }
        }
    }
    return last_metrics_;
}

std::uint64_t MigrationAttractivenessSystem::state_hash() const noexcept {
    std::uint64_t hash = 1469598103934665603ULL;
    const auto mix = [&hash](std::uint64_t value) {
        hash ^= value;
        hash *= 1099511628211ULL;
    };
    for (const auto& state : states_) {
        mix(static_cast<std::uint64_t>(std::llround(state.raw_attractiveness * 1.0e9)));
        mix(static_cast<std::uint64_t>(std::llround(state.smoothed_attractiveness * 1.0e9)));
    }
    for (const auto& flow : last_flows_) {
        mix(flow.origin_index);
        mix(flow.destination_index);
        mix(flow.population);
    }
    return hash;
}

MigrationAttractivenessPersistentState MigrationAttractivenessSystem::capture_persistent_state() const {
    auto persistent_metrics = last_metrics_;
    // Profiling durations are diagnostics, not continuation state.
    persistent_metrics.generation_ms = 0.0;
    persistent_metrics.application_ms = 0.0;
    return {config_, states_, last_flows_, last_destination_desired_, last_destination_realized_, last_destination_housing_blocked_, persistent_metrics};
}

bool MigrationAttractivenessSystem::restore_persistent_state(const MigrationAttractivenessPersistentState& state, std::string* error) {
    const auto fail = [error](const char* message) {
        if (error != nullptr) *error = message;
        return false;
    };
    const auto count = states_.size();
    if (state.states.size() != count || state.last_destination_desired.size() != count ||
        state.last_destination_realized.size() != count || state.last_destination_housing_blocked.size() != count) return fail("migration state size mismatch");
    for (const auto& value : state.states) if (!std::isfinite(value.raw_attractiveness) || !std::isfinite(value.smoothed_attractiveness)) return fail("invalid migration state");
    config_ = state.config;
    states_ = state.states;
    last_flows_ = state.last_flows;
    last_destination_desired_ = state.last_destination_desired;
    last_destination_realized_ = state.last_destination_realized;
    last_destination_housing_blocked_ = state.last_destination_housing_blocked;
    last_metrics_ = state.last_metrics;
    return true;
}

} // namespace metroplex::simulation
