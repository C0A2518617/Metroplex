#include "engine/simulation/migration_feedback.h"

#include "engine/game/game_session.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <numeric>

namespace metroplex::simulation {
namespace {

double clamp01(double value) noexcept {
    return std::clamp(value, 0.0, 1.0);
}

double clamp01(double value, double fallback) noexcept {
    return std::isfinite(value) ? clamp01(value) : fallback;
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

double expected_positive_advantage(double gap) noexcept {
    // Households do not all have identical preferences. Integrate positive
    // utility gains over a bounded +/-4-point preference variation. This
    // permits modest turnover near regional parity without admitting a
    // severely uncompetitive city or rounding every district up to one person.
    constexpr double variation = 0.04;
    if (gap <= -variation) return 0.0;
    if (gap >= variation) return gap;
    return (gap + variation) * (gap + variation) / (4.0 * variation);
}

} // namespace

MigrationAttractivenessConfig standard_city_migration_config() noexcept {
    MigrationAttractivenessConfig config{};
    config.enabled = true;
    config.update_period = std::max<std::uint32_t>(1U,
        game::realtime_ticks_per_city_month / 12U);
    config.candidate_radius = 3U;
    // Fractions are applied once per decision interval above. They must not be
    // evaluated at the engine's 20 Hz fixed-tick cadence: doing so compounds a
    // ten-million-person city by almost ten percent in ten seconds.
    config.external_in_migration_rate = 0.002;
    config.external_out_migration_rate = 0.001;
    // External scores now compare to the region's neutral 0.5 benchmark.
    // A two-point friction band allows a viable starter town to compete;
    // the old eight-point band was calibrated against zero for arrivals.
    config.external_attractiveness_threshold = 0.02;
    return config;
}

MigrationAttractivenessSystem::MigrationAttractivenessSystem(
    std::size_t chunk_count,
    MigrationAttractivenessConfig config)
    : config_(config), states_(chunk_count), last_destination_desired_(chunk_count),
      last_destination_realized_(chunk_count), last_destination_housing_blocked_(chunk_count),
      residential_inputs_(chunk_count), external_out_carries_(chunk_count) {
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
    config_.external_in_migration_rate = clamp01(config_.external_in_migration_rate);
    config_.external_out_migration_rate = clamp01(config_.external_out_migration_rate);
    config_.external_attractiveness_threshold = clamp01(config_.external_attractiveness_threshold);
    config_.relocation_rate = clamp01(config_.relocation_rate);
    config_.commute_burden_weight = clamp01(config_.commute_burden_weight);
    config_.housing_affordability_weight = clamp01(config_.housing_affordability_weight);
    config_.housing_vacancy_weight = clamp01(config_.housing_vacancy_weight);
    config_.civic_outcome_weight = clamp01(config_.civic_outcome_weight);
    config_.land_value_weight = clamp01(config_.land_value_weight);
    for (std::size_t index = 0; index < residential_inputs_.size(); ++index) {
        residential_inputs_[index].chunk = {static_cast<std::int32_t>(index), 0};
    }
}

void MigrationAttractivenessSystem::set_residential_inputs(std::span<const MigrationResidentialInput> inputs) {
    if (inputs.size() != residential_inputs_.size()) return;
    residential_inputs_.assign(inputs.begin(), inputs.end());
    for (std::size_t index = 0; index < residential_inputs_.size(); ++index) {
        auto& input = residential_inputs_[index];
        input.housing_affordability = clamp01(input.housing_affordability, 0.5);
        input.housing_vacancy = clamp01(input.housing_vacancy, 0.5);
        input.residential_capacity = std::max(0.0, std::isfinite(input.residential_capacity) ? input.residential_capacity : 0.0);
        input.residential_land_value = clamp01(input.residential_land_value, 0.5);
        input.employment_accessibility = clamp01(input.employment_accessibility, 0.5);
        input.commute_burden = clamp01(input.commute_burden, 0.5);
        input.civic_outcome = clamp01(input.civic_outcome, 0.5);
        input.local_economic_condition = clamp01(input.local_economic_condition, 0.5);
    }
    has_residential_inputs_ = true;
}

double MigrationAttractivenessSystem::score_chunk(
    std::size_t index,
    const world::ChunkWorld& world,
    const economy::AggregateEconomy& economy,
    double mean_income) const noexcept {
    const auto& aggregate = world.chunks()[index].aggregate();
    const auto& economy_chunk = economy.chunk_at(index);
    double labor = 0.0;
    double employment = 0.0;
    for (const auto& cohort : economy_chunk.household_cohorts) {
        labor += std::max(0.0, cohort.labor_force);
        employment += std::max(0.0, cohort.employed);
    }
    const auto employment_signal = labor > 0.0 ? clamp01(employment / labor) : 0.5;
    const auto households = static_cast<double>(std::max<std::uint64_t>(1ULL, aggregate.households));
    const auto local_income = std::max(0.0, economy_chunk.household_income) / households;
    double income_signal = 0.5;
    if (mean_income > 0.0) {
        income_signal = clamp01(0.5 + 0.5 * (local_income / mean_income - 1.0));
    }
    const auto infrastructure_signal = clamp01(economy_chunk.infrastructure_condition);
    const auto base = config_.employment_weight * employment_signal +
        config_.income_weight * income_signal + config_.infrastructure_weight * infrastructure_signal;
    if (!has_residential_inputs_ || index >= residential_inputs_.size()) return clamp01(base);
    const auto& input = residential_inputs_[index];
    const auto residential_weight_sum = std::max(1.0e-9,
        config_.housing_affordability_weight + config_.housing_vacancy_weight +
        config_.civic_outcome_weight + config_.land_value_weight + config_.commute_burden_weight);
    const auto residential_signal = (
        config_.housing_affordability_weight * input.housing_affordability +
        config_.housing_vacancy_weight * input.housing_vacancy +
        config_.civic_outcome_weight * input.civic_outcome +
        config_.land_value_weight * input.residential_land_value +
        config_.commute_burden_weight * (1.0 - input.commute_burden)) / residential_weight_sum;
    return clamp01(0.55 * base + 0.25 * residential_signal +
        0.10 * input.employment_accessibility + 0.10 * input.local_economic_condition);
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
    const auto clear_destination_feedback = [this]() {
        std::fill(last_destination_desired_.begin(), last_destination_desired_.end(), 0);
        std::fill(last_destination_realized_.begin(), last_destination_realized_.end(), 0);
        std::fill(last_destination_housing_blocked_.begin(),
            last_destination_housing_blocked_.end(), 0);
    };
    if (!config_.enabled || config_.update_period == 0U ||
        states_.size() != world.chunks().size() ||
        economy.chunk_count() != world.chunks().size() ||
        (!housing_capacity_people.empty() && housing_capacity_people.size() != world.chunks().size())) {
        clear_destination_feedback();
        return last_metrics_;
    }
    // Destination demand is an input to the housing market on every engine
    // tick. Between migration decisions retain the preceding decision's
    // feedback; only the per-tick metrics and flows above are idle/empty.
    if (tick_value % config_.update_period != 0U) return last_metrics_;
    clear_destination_feedback();
    const bool housing_constraint_active = !housing_capacity_people.empty();

    const auto generation_start = std::chrono::steady_clock::now();
    double income_total = 0.0;
    double household_total = 0.0;
    for (std::size_t index = 0; index < world.chunks().size(); ++index) {
        const auto households = static_cast<double>(world.chunks()[index].aggregate().households);
        income_total += std::max(0.0, economy.chunk_at(index).household_income);
        household_total += households;
    }
    const auto mean_income = household_total > 0.0 ? income_total / household_total : 0.0;
    for (std::size_t index = 0; index < states_.size(); ++index) {
        auto& state = states_[index];
        state.desired_in_migration = 0.0;
        state.desired_out_migration = 0.0;
        state.realized_in_migration = 0.0;
        state.realized_out_migration = 0.0;
        state.blocked_in_migration = 0.0;
        state.net_migration = 0.0;
        state.housing_constraint = 0.0;
        state.employment_accessibility = has_residential_inputs_ ? residential_inputs_[index].employment_accessibility : 0.5;
        const auto housing = has_residential_inputs_ ? residential_inputs_[index].residential_capacity : 0.0;
        state.jobs_to_housing_ratio = housing > 0.0 ?
            std::accumulate(economy.chunk_at(index).sectors.begin(), economy.chunk_at(index).sectors.end(), 0.0,
                [](double total, const auto& sector) { return total + std::max(0.0, sector.employment); }) / housing : 0.0;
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
    std::vector<std::uint64_t> internal_outgoing(world.chunks().size(), 0);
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
    // Flows are emitted in origin order. Index those ranges so churn diagnostics
    // inspect only reverse-origin candidates, not every pair of city-wide flows.
    std::vector<std::size_t> flow_begin_by_origin(world.chunks().size() + 1U);
    for (std::size_t origin = 0; origin < world.chunks().size(); ++origin) {
        flow_begin_by_origin[origin] = last_flows_.size();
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
                config_.maximum_outbound_fraction * config_.relocation_rate * std::min(1.0, candidate.utility));
            const auto rate_limited = std::min(desired, outbound_remaining[origin]);
            const auto amount = std::min(rate_limited, inbound_remaining[candidate.index]);
            last_metrics_.desired_population += rate_limited;
            last_destination_desired_[candidate.index] += rate_limited;
            states_[origin].desired_out_migration += static_cast<double>(rate_limited);
            states_[candidate.index].desired_in_migration += static_cast<double>(rate_limited);
            if (housing_constraint_active) {
                const auto blocked = rate_limited - amount;
                last_metrics_.housing_blocked_population += blocked;
                last_destination_housing_blocked_[candidate.index] += blocked;
                states_[candidate.index].blocked_in_migration +=
                    static_cast<double>(blocked);
            }
            if (amount == 0) continue;
            last_flows_.push_back({static_cast<std::uint32_t>(origin), static_cast<std::uint32_t>(candidate.index), amount});
            outbound_remaining[origin] -= amount;
            internal_outgoing[origin] += amount;
            inbound_remaining[candidate.index] -= amount;
            ++accepted;
        }
    }

    flow_begin_by_origin.back() = last_flows_.size();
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
        states_[flow.origin_index].realized_out_migration += static_cast<double>(flow.population);
        states_[flow.destination_index].realized_in_migration += static_cast<double>(flow.population);
        states_[flow.origin_index].net_migration -= static_cast<double>(flow.population);
        states_[flow.destination_index].net_migration += static_cast<double>(flow.population);
        const auto origin_coord = world.chunks()[flow.origin_index].coord();
        const auto destination_coord = world.chunks()[flow.destination_index].coord();
        const auto distance = static_cast<double>(std::abs(origin_coord.x - destination_coord.x) + std::abs(origin_coord.y - destination_coord.y));
        last_metrics_.total_distance_proxy += distance * static_cast<double>(flow.population);
        if ((origin_coord.x / 4 == destination_coord.x / 4) && (origin_coord.y / 4 == destination_coord.y / 4)) {
            last_metrics_.internal_same_region_population += flow.population;
        } else {
            last_metrics_.internal_cross_region_population += flow.population;
        }
    }

    const auto application_start = std::chrono::steady_clock::now();
    const auto result = world.apply_internal_migration(last_flows_);
    const auto application_end = std::chrono::steady_clock::now();
    last_metrics_.application_ms = std::chrono::duration<double, std::milli>(application_end - application_start).count();
    last_metrics_.realized_population = result.applied_population;
    last_metrics_.population_conserved = result.valid && result.population_before == result.population_after;
    for (std::size_t left = 0; left < last_flows_.size(); ++left) {
        const auto reverse_origin = last_flows_[left].destination_index;
        for (std::size_t right = std::max(left + 1U, flow_begin_by_origin[reverse_origin]);
             right < flow_begin_by_origin[reverse_origin + 1U]; ++right) {
            if (last_flows_[left].origin_index == last_flows_[right].destination_index &&
                last_flows_[left].destination_index == last_flows_[right].origin_index) {
                last_metrics_.bidirectional_churn += std::min(last_flows_[left].population, last_flows_[right].population);
            }
        }
    }
    std::vector<world::PopulationExternalMigration> external_changes;
    external_changes.reserve(world.chunks().size());
    std::vector<std::uint64_t> external_in(states_.size(), 0U);
    std::vector<std::uint64_t> external_out(states_.size(), 0U);

    // An empty city cannot bootstrap external migration from a percentage of its
    // current population. Once completed housing provides real spare capacity,
    // admit one small starter household into the most attractive eligible chunk.
    bool admitted_starter_household = false;
    if (external_access_ && housing_constraint_active && world.total_population() == 0U &&
        config_.external_in_migration_rate > 0.0) {
        std::size_t destination = states_.size();
        for (std::size_t index = 0; index < states_.size(); ++index) {
            if (inbound_remaining[index] == 0U) continue;
            if (destination == states_.size() ||
                states_[index].smoothed_attractiveness > states_[destination].smoothed_attractiveness) {
                destination = index;
            }
        }
        if (destination < states_.size()) {
            const auto seed_population = std::min({std::uint64_t{3U}, inbound_remaining[destination], regional_population_});
            external_in[destination] += seed_population;
            inbound_remaining[destination] -= seed_population;
            last_metrics_.desired_population += seed_population;
            last_destination_desired_[destination] += seed_population;
            states_[destination].desired_in_migration += static_cast<double>(seed_population);
            admitted_starter_household = seed_population > 0U;
        }
    }

    // External demand is city-wide. The old per-chunk percentage made a
    // neighbourhood with zero residents mathematically unable to receive its
    // first resident, even when it contained completed vacant homes. Compute a
    // single budget from a finite regional pool, then allocate it to the most
    // attractive chunks that still have housing room.
    if (external_access_ && !admitted_starter_household && !states_.empty() &&
        config_.external_in_migration_rate > 0.0) {
        std::vector<std::size_t> destinations(states_.size());
        std::iota(destinations.begin(), destinations.end(), 0U);
        std::sort(destinations.begin(), destinations.end(), [&](std::size_t left,
            std::size_t right) {
            if (states_[left].smoothed_attractiveness !=
                states_[right].smoothed_attractiveness) {
                return states_[left].smoothed_attractiveness >
                    states_[right].smoothed_attractiveness;
            }
            return left < right;
        });
        double weighted_attractiveness = 0.0, weight = 0.0;
        for (const auto destination : destinations) {
            const auto supply = has_residential_inputs_ ? residential_inputs_[destination].residential_capacity :
                static_cast<double>(world.chunks()[destination].aggregate().population);
            weighted_attractiveness += supply * states_[destination].smoothed_attractiveness;
            weight += supply;
        }
        const auto market_attractiveness = weight > 0.0 ? weighted_attractiveness / weight : 0.0;
        constexpr double outside_attractiveness = 0.50;
        const auto expected = external_in_carry_ + static_cast<double>(regional_population_) *
            config_.external_in_migration_rate * expected_positive_advantage(
                market_attractiveness - outside_attractiveness - config_.external_attractiveness_threshold);
        last_metrics_.external_market_attractiveness = market_attractiveness;
        last_metrics_.external_expected_arrivals = expected;
        auto remaining = std::min(regional_population_, static_cast<std::uint64_t>(std::floor(expected)));
        external_in_carry_ = expected - std::floor(expected);
        const auto desired_external_in = remaining;
        last_metrics_.desired_population += desired_external_in;
        for (const auto destination : destinations) {
            if (remaining == 0U) break;
            const auto amount = std::min(remaining, inbound_remaining[destination]);
            if (amount == 0U) continue;
            external_in[destination] += amount;
            inbound_remaining[destination] -= amount;
            remaining -= amount;
            last_destination_desired_[destination] += amount;
            states_[destination].desired_in_migration += static_cast<double>(amount);
        }
        if (remaining > 0U) {
            // Preserve unmet regional demand as a housing-market signal. It is
            // fed back into next tick's development pressure instead of simply
            // disappearing when every completed dwelling is full.
            const auto destination = destinations.front();
            last_metrics_.external_in_blocked_population += remaining;
            last_destination_desired_[destination] += remaining;
            last_destination_housing_blocked_[destination] += remaining;
            states_[destination].desired_in_migration += static_cast<double>(remaining);
            states_[destination].blocked_in_migration += static_cast<double>(remaining);
        }
    }

    for (std::size_t index = 0; index < states_.size(); ++index) {
        const auto population = world.chunks()[index].aggregate().population;
        const auto disadvantage = 0.50 - states_[index].smoothed_attractiveness;
        // The external gateway is a physical prerequisite in both directions.
        // A disconnected district cannot silently lose residents to the same
        // regional market that it cannot receive arrivals from.
        // A small background departure propensity represents family and
        // personal moves that aggregate economic utility cannot explain.
        const auto expected = external_out_carries_[index] + (external_access_ ?
            static_cast<double>(population) * config_.external_out_migration_rate *
                (0.01 + expected_positive_advantage(
                    disadvantage - config_.external_attractiveness_threshold)) : 0.0);
        const auto desired_external_out = static_cast<std::uint64_t>(std::floor(expected));
        external_out_carries_[index] = expected - std::floor(expected);
        external_out[index] = std::min(desired_external_out,
            population > internal_outgoing[index] ? population - internal_outgoing[index] : std::uint64_t{0});
        states_[index].desired_out_migration += static_cast<double>(desired_external_out);
        if (external_in[index] > 0U || external_out[index] > 0U) {
            external_changes.push_back({static_cast<std::uint32_t>(index),
                external_in[index], external_out[index]});
        }
    }
    const auto external_result = world.apply_external_migration(external_changes);
    last_metrics_.population_conserved = last_metrics_.population_conserved && external_result.valid;
    last_metrics_.external_in_population = external_result.applied_in_population;
    last_metrics_.external_out_population = external_result.applied_out_population;
    regional_population_ -= std::min(regional_population_, external_result.applied_in_population);
    regional_population_ += std::min(external_result.applied_out_population,
        std::numeric_limits<std::uint64_t>::max() - regional_population_);
    for (const auto& change : external_changes) {
        states_[change.chunk_index].realized_in_migration += static_cast<double>(change.in_population);
        states_[change.chunk_index].realized_out_migration += static_cast<double>(change.out_population);
        states_[change.chunk_index].net_migration += static_cast<double>(change.in_population) - static_cast<double>(change.out_population);
    }
    for (auto& state : states_) {
        const auto desired = state.desired_in_migration;
        state.housing_constraint = desired > 0.0 ? clamp01(state.blocked_in_migration / desired) : 0.0;
    }
    return last_metrics_;
}

std::uint64_t MigrationAttractivenessSystem::state_hash() const noexcept {
    std::uint64_t hash = 1469598103934665603ULL;
    const auto mix = [&hash](std::uint64_t value) {
        hash ^= value;
        hash *= 1099511628211ULL;
    };
    mix(static_cast<std::uint64_t>(std::llround(external_in_carry_ * 1.0e9)));
    mix(regional_population_);
    for (const auto carry : external_out_carries_) mix(static_cast<std::uint64_t>(std::llround(carry * 1.0e9)));
    for (const auto& state : states_) {
        mix(static_cast<std::uint64_t>(std::llround(state.raw_attractiveness * 1.0e9)));
        mix(static_cast<std::uint64_t>(std::llround(state.smoothed_attractiveness * 1.0e9)));
        for (const auto value : {state.desired_in_migration, state.desired_out_migration,
            state.realized_in_migration, state.realized_out_migration, state.blocked_in_migration,
            state.net_migration, state.housing_constraint, state.employment_accessibility,
            state.jobs_to_housing_ratio}) {
            mix(static_cast<std::uint64_t>(std::llround(value * 1.0e6)));
        }
    }
    for (const auto& flow : last_flows_) {
        mix(flow.origin_index);
        mix(flow.destination_index);
        mix(flow.population);
    }
    mix(has_residential_inputs_ ? 1ULL : 0ULL);
    for (const auto& input : residential_inputs_) {
        mix(static_cast<std::uint32_t>(input.chunk.x));
        mix(static_cast<std::uint32_t>(input.chunk.y));
        for (const auto value : {input.housing_affordability, input.housing_vacancy,
            input.residential_capacity, input.residential_land_value, input.employment_accessibility,
            input.commute_burden, input.civic_outcome, input.local_economic_condition}) {
            mix(static_cast<std::uint64_t>(std::llround(value * 1.0e6)));
        }
    }
    return hash;
}

MigrationAttractivenessPersistentState MigrationAttractivenessSystem::capture_persistent_state() const {
    auto persistent_metrics = last_metrics_;
    // Profiling durations are diagnostics, not continuation state.
    persistent_metrics.generation_ms = 0.0;
    persistent_metrics.application_ms = 0.0;
    return {config_, states_, last_flows_, last_destination_desired_, last_destination_realized_,
        last_destination_housing_blocked_, residential_inputs_, has_residential_inputs_, persistent_metrics,
        external_in_carry_, external_out_carries_, regional_population_};
}

bool MigrationAttractivenessSystem::restore_persistent_state(const MigrationAttractivenessPersistentState& state, std::string* error) {
    const auto fail = [error](const char* message) {
        if (error != nullptr) *error = message;
        return false;
    };
    // Restore the incoming city's shape, not the previously loaded city's.
    const auto count = state.states.size();
    if (!std::isfinite(state.external_in_carry) || state.external_in_carry < 0.0 || state.external_in_carry >= 1.0 ||
        (!state.external_out_carries.empty() && state.external_out_carries.size() != count))
        return fail("invalid external migration continuation");
    for (const auto value : state.external_out_carries)
        if (!std::isfinite(value) || value < 0.0 || value >= 1.0) return fail("invalid external migration carry");
    if (state.last_destination_desired.size() != count ||
        state.last_destination_realized.size() != count || state.last_destination_housing_blocked.size() != count ||
        state.residential_inputs.size() != count) return fail("migration state size mismatch");
    for (const auto& flow : state.last_flows)
        if (flow.origin_index >= count || flow.destination_index >= count)
            return fail("invalid migration flow index");
    for (const auto& value : state.states) if (!std::isfinite(value.raw_attractiveness) || !std::isfinite(value.smoothed_attractiveness)) return fail("invalid migration state");
    config_ = state.config;
    states_ = state.states;
    last_flows_ = state.last_flows;
    last_destination_desired_ = state.last_destination_desired;
    last_destination_realized_ = state.last_destination_realized;
    last_destination_housing_blocked_ = state.last_destination_housing_blocked;
    residential_inputs_ = state.residential_inputs;
    has_residential_inputs_ = state.has_residential_inputs;
    last_metrics_ = state.last_metrics;
    external_in_carry_ = state.external_in_carry;
    external_out_carries_ = state.external_out_carries.empty() ? std::vector<double>(count) : state.external_out_carries;
    regional_population_ = state.regional_population;
    return true;
}

} // namespace metroplex::simulation
