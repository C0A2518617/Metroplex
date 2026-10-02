#include "engine/simulation/population_demography.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace metroplex::simulation {
namespace {

bool valid_config(const PopulationDemographyConfig& config) noexcept {
    const auto rate = [](double value, double maximum) {
        return std::isfinite(value) && value >= 0.0 && value <= maximum;
    };
    return config.ticks_per_month > 0U &&
        rate(config.births_per_working_age_resident, 0.05) &&
        rate(config.child_death_rate, 0.10) &&
        rate(config.working_age_death_rate, 0.10) &&
        rate(config.senior_death_rate, 0.10);
}

std::uint64_t month_for_tick(std::uint64_t tick, std::uint32_t period) noexcept {
    return (tick == 0U ? 0U : tick - 1U) / period;
}

bool add_count(std::uint64_t& value, std::uint64_t addition) noexcept {
    if (addition > std::numeric_limits<std::uint64_t>::max() - value) return false;
    value += addition;
    return true;
}

std::uint64_t monthly_count(std::uint64_t cohort, double rate, double& fraction) noexcept {
    if (cohort == 0U) { fraction = 0.0; return 0U; }
    // Config bounds keep this strictly below uint64_t's conversion limit.
    const auto expected = static_cast<double>(cohort) * rate + fraction;
    // Avoid postponing an exact accumulated whole resident by a month merely
    // because repeated decimal-rate additions ended a few ulps below 1.
    const auto integral = std::floor(expected + 1.0e-12);
    fraction = std::clamp(expected - integral, 0.0, std::nextafter(1.0, 0.0));
    return std::min(cohort, static_cast<std::uint64_t>(integral));
}

template<class Unit>
std::vector<std::uint64_t> housing_capacity(std::span<const Unit> units, double residents_per_unit) {
    const auto household_size = std::isfinite(residents_per_unit) ? std::max(1.0, residents_per_unit) : 1.0;
    constexpr auto maximum = static_cast<double>(std::numeric_limits<std::uint64_t>::max());
    std::vector<std::uint64_t> result;
    result.reserve(units.size());
    for (const auto count : units) {
        const auto dwellings = static_cast<double>(count);
        if (!std::isfinite(dwellings) || dwellings <= 0.0) result.push_back(0U);
        else if (dwellings >= maximum / household_size) result.push_back(std::numeric_limits<std::uint64_t>::max());
        else {
            const auto capacity = std::ceil(dwellings * household_size);
            // The multiply may round up to 2^64 even after the division guard.
            result.push_back(capacity >= maximum ? std::numeric_limits<std::uint64_t>::max() :
                static_cast<std::uint64_t>(capacity));
        }
    }
    return result;
}

} // namespace

std::vector<std::uint64_t> completed_housing_population_capacity(
    std::span<const std::uint64_t> completed_dwelling_units, double residents_per_unit) {
    return housing_capacity(completed_dwelling_units, residents_per_unit);
}

std::vector<std::uint64_t> completed_housing_population_capacity(
    std::span<const double> completed_dwelling_units, double residents_per_unit) {
    return housing_capacity(completed_dwelling_units, residents_per_unit);
}

bool population_flow_reconciles(const PopulationMonthFlow& flow) noexcept {
    // Cancellation preserves exact uint64 arithmetic even when summing all
    // arrivals/departures directly would overflow.
    std::array<std::uint64_t, 3> left{flow.population_before, flow.births, flow.in_migration};
    std::array<std::uint64_t, 3> right{flow.population_after, flow.deaths, flow.out_migration};
    for (auto& positive : left) {
        for (auto& negative : right) {
            const auto cancelled = std::min(positive, negative);
            positive -= cancelled;
            negative -= cancelled;
        }
    }
    return std::all_of(left.begin(), left.end(), [](auto count) { return count == 0U; }) &&
        std::all_of(right.begin(), right.end(), [](auto count) { return count == 0U; });
}

PopulationDemographySystem::PopulationDemographySystem(std::size_t chunk_count,
    PopulationDemographyConfig config) {
    if (chunk_count == 0U || chunk_count > std::numeric_limits<std::uint32_t>::max() || !valid_config(config))
        throw std::invalid_argument("invalid population demography configuration");
    state_.config = config;
    state_.carries.resize(chunk_count);
}

void PopulationDemographySystem::reset(std::uint64_t tick, std::uint64_t population) noexcept {
    for (auto& carry : state_.carries) carry = {};
    state_.initialized = true;
    state_.last_tick = tick;
    state_.last_demography_tick = (tick / state_.config.ticks_per_month) * state_.config.ticks_per_month;
    state_.current = {};
    state_.current.month_index = month_for_tick(tick, state_.config.ticks_per_month);
    state_.current.population_before = population;
    state_.current.population_after = population;
    state_.current.fully_tracked = tick == 0U;
    state_.has_completed_month = false;
    state_.completed = {};
    pending_ = false;
}

bool PopulationDemographySystem::begin_tick(std::uint64_t tick, std::uint64_t population_before) noexcept {
    if (tick == 0U) return false;
    if (!state_.initialized) reset(tick - 1U, population_before);
    if (tick <= state_.last_tick || (pending_ && tick != pending_tick_)) return false;
    if (pending_) return true;
    const auto month = month_for_tick(tick, state_.config.ticks_per_month);
    if (month != state_.current.month_index) {
        const auto previous_population = state_.current.population_after;
        state_.current = {};
        state_.current.month_index = month;
        // Carry the previous endpoint across month boundaries too; otherwise
        // an unattributed edit on the first tick could disappear into a fresh
        // baseline and make adjacent population/flow samples disagree.
        state_.current.population_before = previous_population;
        state_.current.population_after = population_before;
        state_.current.reconciled = previous_population == population_before;
        state_.current.fully_tracked = (tick - 1U) % state_.config.ticks_per_month == 0U;
    } else if (population_before != state_.current.population_after) {
        // Never invent a migration flow to hide a mutation elsewhere.
        state_.current.reconciled = false;
    }
    if (tick != state_.last_tick + 1U) state_.current.fully_tracked = false;
    pending_ = true;
    pending_tick_ = tick;
    return true;
}

PopulationDemographyTickMetrics PopulationDemographySystem::tick(std::uint64_t tick,
    world::ChunkWorld& world, std::span<const std::uint64_t> housing_capacity_people,
    std::span<const double> health_outcomes, std::uint64_t external_in_population,
    std::uint64_t external_out_population, std::uint64_t other_deaths) {
    PopulationDemographyTickMetrics metrics{};
    if (!pending_ || pending_tick_ != tick || tick <= state_.last_tick ||
        world.chunks().size() != state_.carries.size() ||
        housing_capacity_people.size() != state_.carries.size() ||
        (!health_outcomes.empty() && health_outcomes.size() != state_.carries.size())) return metrics;
    if (std::any_of(health_outcomes.begin(), health_outcomes.end(), [](double value) { return !std::isfinite(value); }))
        return metrics;
    auto next = state_;
    if (!add_count(next.current.in_migration, external_in_population) ||
        !add_count(next.current.out_migration, external_out_population) ||
        !add_count(next.current.deaths, other_deaths)) return metrics;
    const auto due = tick % state_.config.ticks_per_month == 0U && tick > state_.last_demography_tick;
    if (due && state_.config.enabled) {
        std::vector<world::PopulationDemographicChange> changes;
        changes.reserve(world.chunks().size());
        for (std::size_t index = 0U; index < world.chunks().size(); ++index) {
            const auto& population = world.chunks()[index].aggregate();
            auto& fractions = next.carries[index].fractions;
            const auto health = health_outcomes.empty() ? (2.0 / 3.0) : std::clamp(health_outcomes[index], 0.0, 1.0);
            const auto mortality = 1.5 - 0.75 * health;
            world::PopulationDemographicChange change{};
            change.chunk_index = static_cast<std::uint32_t>(index);
            change.births = monthly_count(population.working_age_population,
                state_.config.births_per_working_age_resident, fractions[0]);
            change.child_deaths = monthly_count(population.child_population,
                state_.config.child_death_rate * mortality, fractions[1]);
            change.working_age_deaths = monthly_count(population.working_age_population,
                state_.config.working_age_death_rate * mortality, fractions[2]);
            change.senior_deaths = monthly_count(population.senior_population,
                state_.config.senior_death_rate * mortality, fractions[3]);
            const auto deaths = change.child_deaths + change.working_age_deaths + change.senior_deaths;
            const auto remaining = population.population - deaths;
            const auto room = housing_capacity_people[index] > remaining ? housing_capacity_people[index] - remaining : 0U;
            const auto requested_births = change.births;
            change.births = std::min(change.births, room);
            if (!add_count(metrics.births, change.births) || !add_count(metrics.deaths, deaths) ||
                !add_count(metrics.housing_blocked_births, requested_births - change.births)) return {};
            changes.push_back(change);
        }
        if (!add_count(next.current.births, metrics.births) || !add_count(next.current.deaths, metrics.deaths) ||
            !add_count(next.current.housing_blocked_births, metrics.housing_blocked_births)) return {};
        const auto applied = world.apply_demographic_changes(changes);
        if (!applied.valid) return {};
        // The authority may additionally cap global integer headroom. Record
        // applied counts rather than requested counts in all cases.
        next.current.births -= metrics.births - applied.applied_births;
        next.current.deaths -= metrics.deaths - applied.applied_deaths;
        metrics.births = applied.applied_births;
        metrics.deaths = applied.applied_deaths;
        metrics.updated = true;
    }
    if (due) next.last_demography_tick = tick;
    next.current.population_after = world.total_population();
    next.current.reconciled = next.current.reconciled && population_flow_reconciles(next.current);
    next.last_tick = tick;
    if (tick % next.config.ticks_per_month == 0U) {
        next.completed = next.current;
        next.has_completed_month = true;
        metrics.month_completed = true;
    }
    state_ = std::move(next);
    pending_ = false;
    metrics.valid = true;
    return metrics;
}

bool PopulationDemographySystem::restore_persistent_state(const PopulationDemographyPersistentState& state,
    std::size_t chunk_count, std::string* error) {
    const auto fail = [error](const char* message) { if (error) *error = message; return false; };
    if (!valid_config(state.config) || state.carries.size() != chunk_count || chunk_count == 0U)
        return fail("invalid demography configuration or chunk count");
    for (const auto& carry : state.carries)
        for (const auto fraction : carry.fractions)
            if (!std::isfinite(fraction) || fraction < 0.0 || fraction >= 1.0)
                return fail("invalid demography fractional carry");
    if (state.last_demography_tick > state.last_tick ||
        state.last_demography_tick % state.config.ticks_per_month != 0U ||
        (state.initialized && state.current.month_index != month_for_tick(state.last_tick, state.config.ticks_per_month)) ||
        (state.current.reconciled && !population_flow_reconciles(state.current)) ||
        (state.has_completed_month && (state.completed.month_index > state.current.month_index ||
            (state.completed.reconciled && !population_flow_reconciles(state.completed)))))
        return fail("invalid population flow continuation state");
    state_ = state;
    pending_ = false;
    return true;
}

std::uint64_t PopulationDemographySystem::state_hash() const noexcept {
    std::uint64_t hash = 1469598103934665603ULL;
    const auto mix = [&hash](std::uint64_t value) { hash ^= value; hash *= 1099511628211ULL; };
    mix(state_.config.enabled ? 1U : 0U);
    mix(state_.config.ticks_per_month);
    for (const auto rate : {state_.config.births_per_working_age_resident, state_.config.child_death_rate,
        state_.config.working_age_death_rate, state_.config.senior_death_rate}) mix(std::bit_cast<std::uint64_t>(rate));
    mix(state_.initialized ? 1U : 0U);
    mix(state_.last_tick);
    mix(state_.last_demography_tick);
    const auto flow = [&mix](const PopulationMonthFlow& value) {
        for (const auto count : {value.month_index, value.population_before, value.population_after, value.births,
            value.deaths, value.in_migration, value.out_migration, value.housing_blocked_births}) mix(count);
        mix(value.reconciled ? 1U : 0U);
        mix(value.fully_tracked ? 1U : 0U);
    };
    flow(state_.current);
    mix(state_.has_completed_month ? 1U : 0U);
    flow(state_.completed);
    for (const auto& carry : state_.carries)
        for (const auto fraction : carry.fractions) mix(std::bit_cast<std::uint64_t>(fraction));
    return hash;
}

} // namespace metroplex::simulation
