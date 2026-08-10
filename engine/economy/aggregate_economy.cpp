#include "engine/economy/aggregate_economy.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <limits>

namespace metroplex::economy {
namespace {

constexpr std::array<double, SectorCount> kLaborShares{0.38, 0.32, 0.30};
constexpr std::array<double, SectorCount> kProductivity{1.15, 1.0, 0.85};
constexpr std::array<double, SectorCount> kDemandShares{1.0, 0.62, 0.78};
constexpr double kMinimumPrice = 0.25;
constexpr double kMaximumPrice = 4.0;
constexpr double kMinimumProductivity = 0.25;
constexpr double kMaximumProductivity = 2.5;

double clamp_finite(double value, double minimum, double maximum, double fallback) noexcept {
    if (!std::isfinite(value)) return fallback;
    return std::clamp(value, minimum, maximum);
}

double safe_ratio(double numerator, double denominator, double fallback = 0.0) noexcept {
    if (!std::isfinite(numerator) || !std::isfinite(denominator) || denominator <= 0.0) return fallback;
    return numerator / denominator;
}

std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash * 0x100000001B3ULL;
}

std::uint64_t double_bits(double value) noexcept {
    return std::bit_cast<std::uint64_t>(value);
}

double coordinate_factor(world::ChunkCoord coord) noexcept {
    const auto x = static_cast<std::uint32_t>(coord.x);
    const auto y = static_cast<std::uint32_t>(coord.y);
    const auto value = (static_cast<std::uint64_t>(x) * 0x9E3779B97F4A7C15ULL) ^
        (static_cast<std::uint64_t>(y) * 0xBF58476D1CE4E5B9ULL);
    return 0.65 + static_cast<double>(value % 81ULL) / 100.0;
}

} // namespace

AggregateEconomy::AggregateEconomy(const world::ChunkWorld& world, EconomyConfig config)
    : world_(world), config_(config), states_(world.chunks().size()), last_local_tick_(world.chunks().size(), std::numeric_limits<std::uint64_t>::max()) {
    config_.warm_period = std::max<std::uint32_t>(1, config_.warm_period);
    config_.cold_period = std::max(config_.warm_period, std::max<std::uint32_t>(1, config_.cold_period));

    for (std::size_t chunk_index = 0; chunk_index < states_.size(); ++chunk_index) {
        const auto& aggregate = world_.chunks()[chunk_index].aggregate();
        const auto factor = coordinate_factor(world_.chunks()[chunk_index].coord());
        for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
            auto& sector = states_[chunk_index].sectors[sector_index];
            sector.productivity = clamp_finite(factor * (0.95 + static_cast<double>(sector_index) * 0.025), kMinimumProductivity, kMaximumProductivity, 1.0);
            sector.price = 1.0;
            sector.inventory = static_cast<double>(aggregate.households) * kDemandShares[sector_index] * 0.15 * factor;
        }
    }
}

bool AggregateEconomy::local_update_due(std::size_t chunk_index, std::uint64_t tick, EconomyMode mode) const noexcept {
    if (mode == EconomyMode::AllHotReference) return true;
    const auto state = world_.chunks()[chunk_index].state();
    if (state == world::ChunkState::Hot) return true;
    if (state == world::ChunkState::Warm) return tick % config_.warm_period == 0;
    return tick % config_.cold_period == 0;
}

double AggregateEconomy::shock_multiplier(
    const EconomyShock& shock,
    std::size_t chunk_index,
    Sector sector,
    std::uint64_t tick) const noexcept {
    if (shock.kind == ShockKind::None || shock.chunk_index != chunk_index || shock.sector != sector ||
        tick < shock.first_tick || tick > shock.last_tick) return 1.0;
    return clamp_finite(shock.multiplier, 0.0, 4.0, 1.0);
}

EconomyTickMetrics AggregateEconomy::tick(std::uint64_t tick_value, EconomyMode mode, const EconomyShock& shock) {
    EconomyTickMetrics metrics{};
    const auto total_start = std::chrono::steady_clock::now();
    const auto chunk_count = states_.size();
    std::vector<bool> due(chunk_count, false);
    std::vector<std::uint64_t> deltas(chunk_count, 1);
    for (std::size_t chunk_index = 0; chunk_index < chunk_count; ++chunk_index) {
        due[chunk_index] = local_update_due(chunk_index, tick_value, mode);
        if (due[chunk_index]) {
            const auto previous = last_local_tick_[chunk_index];
            deltas[chunk_index] = previous == std::numeric_limits<std::uint64_t>::max() || tick_value <= previous ?
                1ULL : std::max<std::uint64_t>(1, tick_value - previous);
        }
        if (due[chunk_index]) {
            ++metrics.local_chunks_processed;
            metrics.sectors_processed += SectorCount;
        }
    }

    auto phase_start = std::chrono::steady_clock::now();
    for (std::size_t chunk_index = 0; chunk_index < chunk_count; ++chunk_index) {
        if (!due[chunk_index]) continue;
        const auto& aggregate = world_.chunks()[chunk_index].aggregate();
        const auto labor = static_cast<double>(aggregate.working_age_population);
        const auto employed = std::min(labor, static_cast<double>(aggregate.employed));
        double signal_total = 0.0;
        for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
            const auto& sector = states_[chunk_index].sectors[sector_index];
            signal_total += safe_ratio(sector.demand + 1.0, sector.inventory + 1.0, 1.0);
        }
        const auto market_signal = std::clamp(signal_total / static_cast<double>(SectorCount), 0.25, 2.0);
        const auto desired_employment = std::min(labor, employed * std::clamp(0.88 + market_signal * 0.06, 0.88, 1.0));
        for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
            auto& sector = states_[chunk_index].sectors[sector_index];
            sector.labor_supply = labor * kLaborShares[sector_index];
            const auto sector_signal = std::clamp(safe_ratio(sector.demand + 1.0, sector.inventory + 1.0, 1.0), 0.25, 2.0);
            const auto request = desired_employment * kLaborShares[sector_index] * std::clamp(0.80 + sector_signal * 0.10, 0.80, 1.0);
            sector.employment = std::min(sector.labor_supply, std::max(0.0, request));
        }
    }
    metrics.labor_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - phase_start).count();

    phase_start = std::chrono::steady_clock::now();
    for (std::size_t chunk_index = 0; chunk_index < chunk_count; ++chunk_index) {
        if (!due[chunk_index]) continue;
        const auto delta = static_cast<double>(deltas[chunk_index]);
        for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
            auto& sector = states_[chunk_index].sectors[sector_index];
            const auto pressure = std::clamp(safe_ratio(sector.demand - sector.inventory, sector.demand + sector.inventory + 1.0), -1.0, 1.0);
            const auto target_productivity = std::clamp(sector.productivity * (1.0 + pressure * 0.18), kMinimumProductivity, kMaximumProductivity);
            const auto adjustment = 1.0 - std::exp(-0.08 * delta);
            sector.productivity = clamp_finite(sector.productivity + (target_productivity - sector.productivity) * adjustment, kMinimumProductivity, kMaximumProductivity, 1.0);
            const auto supply_multiplier = shock_multiplier(shock, chunk_index, static_cast<Sector>(sector_index), tick_value);
            const auto production_batch = sector.employment * sector.productivity * kProductivity[sector_index] * delta * supply_multiplier;
            sector.production = clamp_finite(production_batch / std::max(1.0, delta), 0.0, 1.0e15, 0.0);
        }
    }
    metrics.production_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - phase_start).count();

    phase_start = std::chrono::steady_clock::now();
    for (std::size_t chunk_index = 0; chunk_index < chunk_count; ++chunk_index) {
        if (!due[chunk_index]) continue;
        const auto& aggregate = world_.chunks()[chunk_index].aggregate();
        const auto households = static_cast<double>(aggregate.households);
        auto& chunk = states_[chunk_index];
        chunk.household_income = 0.0;
        for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
            auto& sector = chunk.sectors[sector_index];
            chunk.household_income += sector.employment * (0.80 + 0.20 * sector.price);
        }
        const auto income_per_household = safe_ratio(chunk.household_income, households, 1.0);
        chunk.household_demand = 0.0;
        for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
            auto& sector = chunk.sectors[sector_index];
            const auto demand_multiplier = shock.kind == ShockKind::Demand ?
                shock_multiplier(shock, chunk_index, static_cast<Sector>(sector_index), tick_value) : 1.0;
            const auto income_factor = std::clamp(0.75 + income_per_household * 0.25, 0.50, 1.50);
            const auto price_factor = std::clamp(std::pow(std::max(kMinimumPrice, sector.price), -0.35), 0.65, 1.60);
            const auto delta = static_cast<double>(deltas[chunk_index]);
            const auto demand_batch = households * kDemandShares[sector_index] * income_factor * price_factor * delta * demand_multiplier;
            sector.demand = clamp_finite(demand_batch / std::max(1.0, delta), 0.0, 1.0e15, 0.0);
            chunk.household_demand += sector.demand;
        }
    }
    metrics.demand_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - phase_start).count();

    phase_start = std::chrono::steady_clock::now();
    for (std::size_t chunk_index = 0; chunk_index < chunk_count; ++chunk_index) {
        if (!due[chunk_index]) continue;
        for (auto& sector : states_[chunk_index].sectors) {
            sector.exports = 0.0;
            sector.imports = 0.0;
            const auto delta = static_cast<double>(deltas[chunk_index]);
            const auto available = sector.inventory + sector.production * delta;
            const auto demand_batch = sector.demand * delta;
            const auto sales_batch = std::min(available, demand_batch);
            sector.sales = sales_batch / std::max(1.0, delta);
            sector.pending_surplus = std::max(0.0, available - sales_batch);
            sector.pending_deficit = std::max(0.0, demand_batch - sales_batch);
            sector.inventory = sector.pending_surplus;
            const auto pressure = std::clamp(safe_ratio(sector.demand - available, sector.demand + available + 1.0), -1.0, 1.0);
            const auto response = 1.0 - std::exp(-0.06 * delta);
            sector.price = clamp_finite(sector.price * std::exp(response * pressure), kMinimumPrice, kMaximumPrice, 1.0);
        }
        ++states_[chunk_index].local_update_count;
        last_local_tick_[chunk_index] = tick_value;
    }
    metrics.market_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - phase_start).count();

    phase_start = std::chrono::steady_clock::now();
    const auto trade_metrics = exchange_trade();
    metrics.trade_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - phase_start).count();
    metrics.trade_conservation_error = trade_metrics.trade_conservation_error;

    phase_start = std::chrono::steady_clock::now();
    metrics.stable = validate_invariants();
    metrics.reconciliation_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - phase_start).count();
    metrics.total_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - total_start).count();
    return metrics;
}

EconomyTickMetrics AggregateEconomy::exchange_trade() noexcept {
    EconomyTickMetrics result{};
    std::array<double, SectorCount> total_surplus{};
    std::array<double, SectorCount> total_deficit{};
    for (const auto& chunk : states_) {
        for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
            total_surplus[sector_index] += chunk.sectors[sector_index].pending_surplus;
            total_deficit[sector_index] += chunk.sectors[sector_index].pending_deficit;
        }
    }

    std::array<double, SectorCount> transfer{};
    for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
        transfer[sector_index] = std::min(total_surplus[sector_index], total_deficit[sector_index]);
    }

    std::array<double, SectorCount> exported{};
    std::array<double, SectorCount> imported{};
    for (std::size_t chunk_index = 0; chunk_index < states_.size(); ++chunk_index) {
        auto& chunk = states_[chunk_index];
        for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
            auto& sector = chunk.sectors[sector_index];
            if (total_surplus[sector_index] > 0.0 && transfer[sector_index] > 0.0) {
                sector.exports = sector.pending_surplus * transfer[sector_index] / total_surplus[sector_index];
            }
            if (total_deficit[sector_index] > 0.0 && transfer[sector_index] > 0.0) {
                sector.imports = sector.pending_deficit * transfer[sector_index] / total_deficit[sector_index];
            }
            sector.exports = clamp_finite(sector.exports, 0.0, sector.pending_surplus, 0.0);
            sector.imports = clamp_finite(sector.imports, 0.0, sector.pending_deficit, 0.0);
            sector.inventory = std::max(0.0, sector.inventory - sector.exports + sector.imports);
            sector.unmet_demand = std::max(0.0, sector.pending_deficit - sector.imports);
            exported[sector_index] += sector.exports;
            imported[sector_index] += sector.imports;
            sector.cumulative_trade_volume += sector.exports + sector.imports;
            sector.pending_surplus = 0.0;
            sector.pending_deficit = 0.0;
            ++chunk.trade_update_count;
        }
    }
    for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
        result.trade_conservation_error += std::abs(exported[sector_index] - imported[sector_index]);
    }
    return result;
}

EconomyTotals AggregateEconomy::totals() const noexcept {
    EconomyTotals result{};
    for (std::size_t chunk_index = 0; chunk_index < states_.size(); ++chunk_index) {
        const auto& aggregate = world_.chunks()[chunk_index].aggregate();
        result.population += aggregate.population;
        result.labor_supply += aggregate.working_age_population;
        result.population_employed += aggregate.employed;
        const auto& chunk = states_[chunk_index];
        result.household_income += chunk.household_income;
        for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
            const auto& sector = chunk.sectors[sector_index];
            result.employment += sector.employment;
            result.production[sector_index] += sector.production;
            result.inventory[sector_index] += sector.inventory;
            result.demand[sector_index] += sector.demand;
            result.unmet_demand[sector_index] += sector.unmet_demand;
            result.price[sector_index] += sector.price;
            result.imports[sector_index] += sector.imports;
            result.exports[sector_index] += sector.exports;
            result.trade_volume += sector.cumulative_trade_volume;
        }
    }
    const auto labor = static_cast<double>(result.labor_supply);
    result.unemployment_rate = labor > 0.0 ? std::clamp((labor - result.employment) / labor, 0.0, 1.0) : 0.0;
    for (auto& price : result.price) price /= states_.empty() ? 1.0 : static_cast<double>(states_.size());
    return result;
}

std::uint64_t AggregateEconomy::state_hash() const noexcept {
    std::uint64_t hash = 1469598103934665603ULL;
    for (const auto& chunk : states_) {
        for (const auto& sector : chunk.sectors) {
            hash = mix(hash, double_bits(sector.labor_supply));
            hash = mix(hash, double_bits(sector.employment));
            hash = mix(hash, double_bits(sector.productivity));
            hash = mix(hash, double_bits(sector.production));
            hash = mix(hash, double_bits(sector.inventory));
            hash = mix(hash, double_bits(sector.demand));
            hash = mix(hash, double_bits(sector.price));
            hash = mix(hash, double_bits(sector.sales));
            hash = mix(hash, double_bits(sector.unmet_demand));
            hash = mix(hash, double_bits(sector.exports));
            hash = mix(hash, double_bits(sector.imports));
            hash = mix(hash, double_bits(sector.cumulative_trade_volume));
        }
        hash = mix(hash, double_bits(chunk.household_income));
        hash = mix(hash, double_bits(chunk.household_demand));
        hash = mix(hash, chunk.local_update_count);
        hash = mix(hash, chunk.trade_update_count);
    }
    return hash;
}

bool AggregateEconomy::validate_invariants() const noexcept {
    for (std::size_t chunk_index = 0; chunk_index < states_.size(); ++chunk_index) {
        const auto labor = static_cast<double>(world_.chunks()[chunk_index].aggregate().working_age_population);
        double total_employment = 0.0;
        for (const auto& sector : states_[chunk_index].sectors) {
            if (!std::isfinite(sector.labor_supply) || !std::isfinite(sector.employment) || !std::isfinite(sector.productivity) ||
                !std::isfinite(sector.production) || !std::isfinite(sector.inventory) || !std::isfinite(sector.demand) ||
                !std::isfinite(sector.price) || !std::isfinite(sector.sales) || !std::isfinite(sector.unmet_demand) ||
                !std::isfinite(sector.exports) || !std::isfinite(sector.imports)) return false;
            if (sector.labor_supply < 0.0 || sector.employment < 0.0 || sector.employment > sector.labor_supply ||
                sector.production < 0.0 || sector.inventory < 0.0 || sector.demand < 0.0 || sector.price <= 0.0 ||
                sector.unmet_demand < 0.0 || sector.exports < 0.0 || sector.imports < 0.0) return false;
            total_employment += sector.employment;
        }
        if (!std::isfinite(states_[chunk_index].household_income) || states_[chunk_index].household_income < 0.0 ||
            !std::isfinite(states_[chunk_index].household_demand) || states_[chunk_index].household_demand < 0.0 ||
            total_employment > labor + 1.0e-6) return false;
    }
    return true;
}

} // namespace metroplex::economy
