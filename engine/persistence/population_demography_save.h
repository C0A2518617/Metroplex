#pragma once

#include "engine/simulation/population_demography.h"

#include <cstdint>
#include <utility>

namespace metroplex::persistence {

// Section 27 v1. Templates use world_save.cpp's bounded binary Reader/Writer
// without creating a second serialization format or exposing those internals.
template<class Writer>
void write_population_month_flow(Writer& writer, const simulation::PopulationMonthFlow& flow) {
    for (const auto count : {flow.month_index, flow.population_before, flow.population_after,
        flow.births, flow.deaths, flow.in_migration, flow.out_migration, flow.housing_blocked_births})
        writer.u64(count);
    writer.boolean(flow.reconciled);
    writer.boolean(flow.fully_tracked);
}

template<class Reader>
bool read_population_month_flow(Reader& reader, simulation::PopulationMonthFlow& flow) {
    return reader.u64(flow.month_index) && reader.u64(flow.population_before) && reader.u64(flow.population_after) &&
        reader.u64(flow.births) && reader.u64(flow.deaths) && reader.u64(flow.in_migration) &&
        reader.u64(flow.out_migration) && reader.u64(flow.housing_blocked_births) &&
        reader.boolean(flow.reconciled) && reader.boolean(flow.fully_tracked);
}

template<class Writer>
void write_population_demography(Writer& writer, const simulation::PopulationDemographyPersistentState& state) {
    writer.boolean(state.config.enabled);
    writer.u32(state.config.ticks_per_month);
    for (const auto rate : {state.config.births_per_working_age_resident, state.config.child_death_rate,
        state.config.working_age_death_rate, state.config.senior_death_rate}) writer.f64(rate);
    writer.boolean(state.initialized);
    writer.u64(state.last_tick);
    writer.u64(state.last_demography_tick);
    write_population_month_flow(writer, state.current);
    writer.boolean(state.has_completed_month);
    write_population_month_flow(writer, state.completed);
    writer.u64(static_cast<std::uint64_t>(state.carries.size()));
    for (const auto& carry : state.carries)
        for (const auto fraction : carry.fractions) writer.f64(fraction);
    for (const auto& carry : state.carries) {
        writer.boolean(carry.ages_initialized);
        for (const auto count : carry.ages) writer.u64(count);
    }
}

template<class Reader>
bool read_population_demography(Reader& reader, simulation::PopulationDemographyPersistentState& state,
    std::uint32_t version = 2U) {
    simulation::PopulationDemographyPersistentState next{};
    if (!reader.boolean(next.config.enabled) || !reader.u32(next.config.ticks_per_month) ||
        !reader.f64(next.config.births_per_working_age_resident) || !reader.f64(next.config.child_death_rate) ||
        !reader.f64(next.config.working_age_death_rate) || !reader.f64(next.config.senior_death_rate) ||
        !reader.boolean(next.initialized) || !reader.u64(next.last_tick) || !reader.u64(next.last_demography_tick) ||
        !read_population_month_flow(reader, next.current) || !reader.boolean(next.has_completed_month) ||
        !read_population_month_flow(reader, next.completed)) return false;
    std::uint64_t count = 0U;
    const auto bytes_per_carry = version >= 2U ? 841U : 32U;
    if (!reader.u64(count) || count > 10'000'000U || count > reader.remaining() / bytes_per_carry) return false;
    reader.template reserve_records<simulation::PopulationDemographyCarry>(count);
    for (std::uint64_t index = 0U; index < count; ++index) {
        simulation::PopulationDemographyCarry carry{};
        for (auto& fraction : carry.fractions) if (!reader.f64(fraction)) return false;
        next.carries.push_back(carry);
    }
    if (version >= 2U) for (auto& carry : next.carries) {
        if (!reader.boolean(carry.ages_initialized)) return false;
        for (auto& age_count : carry.ages) if (!reader.u64(age_count)) return false;
    }
    state = std::move(next);
    return true;
}

} // namespace metroplex::persistence
