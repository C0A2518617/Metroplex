#pragma once
#include "engine/world/chunk_world.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <numeric>

namespace metroplex::economy::detail {
using HouseholdCounts = std::array<std::uint64_t,3>;
struct CountQuotient { std::uint64_t whole=0,remainder=0; };
// Exact (count*weight)/denominator without a potentially overflowing product.
inline CountQuotient count_quotient(std::uint64_t count,std::uint64_t weight,
    std::uint64_t denominator) noexcept {
    if (count==0 || weight==0 || denominator==0) return {};
    if (count<=std::numeric_limits<std::uint64_t>::max()/weight) {
        const auto product=count*weight;
        return {product/denominator,product%denominator};
    }
    CountQuotient value{};
    for (int bit=63;bit>=0;--bit) {
        value.whole*=2U;
        if (value.remainder>=denominator-value.remainder) {
            value.remainder-=denominator-value.remainder; ++value.whole;
        } else value.remainder+=value.remainder;
        if ((count>>bit)&1U) {
            if (value.remainder>=denominator-weight) {
                value.remainder-=denominator-weight; ++value.whole;
            } else value.remainder+=weight;
        }
    }
    return value;
}
inline HouseholdCounts apportion_household_count(std::uint64_t count,
    const HouseholdCounts& weights) noexcept {
    const auto total=std::accumulate(weights.begin(),weights.end(),std::uint64_t{0});
    if (total==0 || count==0) return {};
    HouseholdCounts allocated{},remainders{};
    std::uint64_t used=0;
    for (std::size_t i=0;i<allocated.size();++i) {
        const auto part=count_quotient(count,weights[i],total);
        allocated[i]=part.whole; remainders[i]=part.remainder; used+=part.whole;
    }
    std::array<std::size_t,3> order{0,1,2};
    std::sort(order.begin(),order.end(),[&](auto a,auto b) {
        return remainders[a]!=remainders[b] ? remainders[a]>remainders[b] : a<b;
    });
    // Exact integer remainders leave fewer than three unassigned people.
    for (std::size_t i=0;used<count;++i,++used) ++allocated[order[i]];
    return allocated;
}
struct HouseholdCohortCounts { HouseholdCounts population{},working_age{}; };
inline HouseholdCohortCounts household_cohort_counts(
    const world::PopulationAggregate& aggregate) noexcept {
    HouseholdCohortCounts counts;
    counts.population={aggregate.low_income,aggregate.middle_income,aggregate.high_income};
    auto total=std::accumulate(counts.population.begin(),counts.population.end(),std::uint64_t{0});
    if (total==0) {
        // Legacy aggregate-only input retains the existing 50/35/15 fallback,
        // but applies it once to the whole population, never to an empty class.
        counts.population=apportion_household_count(aggregate.population,{50,35,15});
        total=aggregate.population;
    }
    counts.working_age=apportion_household_count(
        std::min(aggregate.working_age_population,total),counts.population);
    return counts;
}
} // namespace metroplex::economy::detail
