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
    : world_(world), config_(config), states_(world.chunks().size()), last_local_tick_(world.chunks().size(), std::numeric_limits<std::uint64_t>::max()),
      infrastructure_services_(world.chunks().size()), outcome_modifiers_(world.chunks().size()) {
    config_.warm_period = std::max<std::uint32_t>(1, config_.warm_period);
    config_.cold_period = std::max(config_.warm_period, std::max<std::uint32_t>(1, config_.cold_period));
    config_.warm_substeps = std::max<std::uint32_t>(1, config_.warm_substeps);
    config_.cold_substeps = std::max(config_.warm_substeps, std::max<std::uint32_t>(1, config_.cold_substeps));
    config_.infrastructure_feedback.minimum_productivity = std::clamp(
        clamp_finite(config_.infrastructure_feedback.minimum_productivity, 0.01, 1.0, 0.40), 0.01, 1.0);
    config_.infrastructure_feedback.degradation_rate = std::clamp(
        clamp_finite(config_.infrastructure_feedback.degradation_rate, 0.0, 1.0, 0.12), 0.0, 1.0);
    config_.infrastructure_feedback.recovery_rate = std::clamp(
        clamp_finite(config_.infrastructure_feedback.recovery_rate, 0.0, 1.0, 0.05), 0.0, 1.0);
    config_.infrastructure_feedback.power_weight = std::max(
        0.0, clamp_finite(config_.infrastructure_feedback.power_weight, 0.0, 1.0, 0.50));
    config_.infrastructure_feedback.water_weight = std::max(
        0.0, clamp_finite(config_.infrastructure_feedback.water_weight, 0.0, 1.0, 0.30));
    config_.infrastructure_feedback.sewage_weight = std::max(
        0.0, clamp_finite(config_.infrastructure_feedback.sewage_weight, 0.0, 1.0, 0.20));
    const auto weight_total = config_.infrastructure_feedback.power_weight +
        config_.infrastructure_feedback.water_weight + config_.infrastructure_feedback.sewage_weight;
    if (weight_total <= 0.0) {
        config_.infrastructure_feedback.power_weight = 0.50;
        config_.infrastructure_feedback.water_weight = 0.30;
        config_.infrastructure_feedback.sewage_weight = 0.20;
    } else {
        config_.infrastructure_feedback.power_weight /= weight_total;
        config_.infrastructure_feedback.water_weight /= weight_total;
        config_.infrastructure_feedback.sewage_weight /= weight_total;
    }
    for (auto& sensitivity : config_.infrastructure_feedback.sector_sensitivity) {
        sensitivity = std::clamp(clamp_finite(sensitivity, 0.0, 1.0, 0.5), 0.0, 1.0);
    }

    for (std::size_t chunk_index = 0; chunk_index < states_.size(); ++chunk_index) {
        const auto& aggregate = world_.chunks()[chunk_index].aggregate();
        infrastructure_services_[chunk_index].chunk = world_.chunks()[chunk_index].coord();
        outcome_modifiers_[chunk_index].chunk = world_.chunks()[chunk_index].coord();
        const auto factor = coordinate_factor(world_.chunks()[chunk_index].coord());
        for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
            auto& sector = states_[chunk_index].sectors[sector_index];
            sector.productivity = clamp_finite(factor * (0.95 + static_cast<double>(sector_index) * 0.025), kMinimumProductivity, kMaximumProductivity, 1.0);
            sector.effective_productivity = sector.productivity;
            sector.price = 1.0;
            sector.inventory = static_cast<double>(aggregate.households) * kDemandShares[sector_index] * 0.15 * factor;
        }
    }
}

void AggregateEconomy::set_outcome_modifiers(
    std::span<const OutcomeModifierInput> modifiers,
    std::uint64_t generation,
    std::uint64_t state_age) {
    const auto default_input = OutcomeModifierInput{};
    std::fill(outcome_modifiers_.begin(), outcome_modifiers_.end(), default_input);
    for (std::size_t index = 0; index < outcome_modifiers_.size(); ++index) {
        outcome_modifiers_[index].chunk = world_.chunks()[index].coord();
    }
    if (modifiers.size() == outcome_modifiers_.size()) {
        for (std::size_t index = 0; index < modifiers.size(); ++index) {
            outcome_modifiers_[index] = modifiers[index];
            outcome_modifiers_[index].chunk = world_.chunks()[index].coord();
        }
    } else {
        for (const auto& input : modifiers) {
            for (std::size_t index = 0; index < world_.chunks().size(); ++index) {
                if (world_.chunks()[index].coord() != input.chunk) continue;
                outcome_modifiers_[index] = input;
                outcome_modifiers_[index].chunk = world_.chunks()[index].coord();
                break;
            }
        }
    }
    for (auto& input : outcome_modifiers_) {
        for (auto& modifier : input.human_capital_modifier) modifier = std::clamp(clamp_finite(modifier, 0.50, 1.50, 1.0), 0.50, 1.50);
        input.health_modifier = std::clamp(clamp_finite(input.health_modifier, 0.50, 1.50, 1.0), 0.50, 1.50);
    }
    outcome_input_generation_ = generation;
    outcome_state_age_ = state_age;
}

void AggregateEconomy::set_infrastructure_services(
    std::span<const InfrastructureServiceInput> services,
    std::uint64_t generation,
    std::uint64_t service_age) {
    const auto default_input = InfrastructureServiceInput{};
    std::fill(infrastructure_services_.begin(), infrastructure_services_.end(), default_input);
    if (services.size() == infrastructure_services_.size()) {
        for (std::size_t index = 0; index < services.size(); ++index) {
            infrastructure_services_[index] = services[index];
            infrastructure_services_[index].chunk = world_.chunks()[index].coord();
        }
    } else {
        for (const auto& input : services) {
            for (std::size_t index = 0; index < world_.chunks().size(); ++index) {
                if (world_.chunks()[index].coord() != input.chunk) continue;
                infrastructure_services_[index] = input;
                break;
            }
        }
    }
    for (auto& input : infrastructure_services_) {
        input.power_service_ratio = std::clamp(clamp_finite(input.power_service_ratio, 0.0, 1.0, 1.0), 0.0, 1.0);
        input.water_service_ratio = std::clamp(clamp_finite(input.water_service_ratio, 0.0, 1.0, 1.0), 0.0, 1.0);
        input.sewage_service_ratio = std::clamp(clamp_finite(input.sewage_service_ratio, 0.0, 1.0, 1.0), 0.0, 1.0);
    }
    infrastructure_input_generation_ = generation;
    infrastructure_service_age_ = service_age;
}

void AggregateEconomy::update_infrastructure_feedback(std::uint64_t tick_value, EconomyTickMetrics& metrics) noexcept {
    if (last_infrastructure_update_tick_ == tick_value) return;
    const auto start = std::chrono::steady_clock::now();
    const auto& feedback = config_.infrastructure_feedback;
    for (std::size_t chunk_index = 0; chunk_index < states_.size(); ++chunk_index) {
        auto& chunk = states_[chunk_index];
        const auto& input = infrastructure_services_[chunk_index];
        if (!feedback.enabled) {
            chunk.infrastructure_condition = 1.0;
            chunk.infrastructure_target.fill(1.0);
            chunk.infrastructure_modifier.fill(1.0);
            ++metrics.infrastructure_chunks_processed;
            continue;
        }
        const auto weighted = feedback.power_weight * input.power_service_ratio +
            feedback.water_weight * input.water_service_ratio + feedback.sewage_weight * input.sewage_service_ratio;
        const auto critical = std::min({input.power_service_ratio, input.water_service_ratio, input.sewage_service_ratio});
        const auto condition = std::clamp(std::min(weighted, 0.35 + 0.65 * critical), 0.0, 1.0);
        chunk.infrastructure_condition = condition;
        for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
            const auto target = std::clamp(
                1.0 - feedback.sector_sensitivity[sector_index] * (1.0 - condition),
                feedback.minimum_productivity, 1.0);
            const auto previous = std::clamp(chunk.infrastructure_modifier[sector_index], feedback.minimum_productivity, 1.0);
            const auto rate = target < previous ? feedback.degradation_rate : feedback.recovery_rate;
            chunk.infrastructure_target[sector_index] = target;
            chunk.infrastructure_modifier[sector_index] = std::clamp(previous + (target - previous) * rate,
                feedback.minimum_productivity, 1.0);
        }
        ++metrics.infrastructure_chunks_processed;
    }
    last_infrastructure_update_tick_ = tick_value;
    metrics.infrastructure_input_generation = infrastructure_input_generation_;
    metrics.infrastructure_service_age = infrastructure_service_age_;
    metrics.infrastructure_feedback_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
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
    update_infrastructure_feedback(tick_value, metrics);
    const auto chunk_count = states_.size();
    std::vector<bool> due(chunk_count, false);
    std::vector<std::uint64_t> deltas(chunk_count, 1);
    std::vector<std::uint32_t> substeps(chunk_count, 1);
    std::uint32_t maximum_substeps = 1;
    for (std::size_t chunk_index = 0; chunk_index < chunk_count; ++chunk_index) {
        due[chunk_index] = local_update_due(chunk_index, tick_value, mode);
        if (due[chunk_index]) {
            const auto previous = last_local_tick_[chunk_index];
            deltas[chunk_index] = previous == std::numeric_limits<std::uint64_t>::max() || tick_value <= previous ?
                1ULL : std::max<std::uint64_t>(1, tick_value - previous);
            if (mode == EconomyMode::AllHotReference) {
                substeps[chunk_index] = 1;
            } else {
                const auto state = world_.chunks()[chunk_index].state();
                const auto requested = state == world::ChunkState::Warm ? config_.warm_substeps : config_.cold_substeps;
                substeps[chunk_index] = std::min<std::uint32_t>(requested, static_cast<std::uint32_t>(std::min<std::uint64_t>(deltas[chunk_index], std::numeric_limits<std::uint32_t>::max())));
                substeps[chunk_index] = std::max<std::uint32_t>(1, substeps[chunk_index]);
            }
            maximum_substeps = std::max(maximum_substeps, substeps[chunk_index]);
        }
        if (due[chunk_index]) {
            ++metrics.local_chunks_processed;
            metrics.sectors_processed += SectorCount;
        }
    }

    for (std::uint32_t substep = 0; substep < maximum_substeps; ++substep) {
        auto phase_start = std::chrono::steady_clock::now();
        for (std::size_t chunk_index = 0; chunk_index < chunk_count; ++chunk_index) {
            if (!due[chunk_index] || substep >= substeps[chunk_index]) continue;
            const auto& aggregate = world_.chunks()[chunk_index].aggregate();
            const auto labor = static_cast<double>(aggregate.working_age_population);
            const auto employed = std::min(labor, static_cast<double>(aggregate.employed));
            double signal_total = 0.0;
            for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
                const auto& sector = states_[chunk_index].sectors[sector_index];
                const auto inventory = config_.enable_inventory_feedback ? sector.inventory : sector.demand;
                signal_total += safe_ratio(sector.demand + 1.0, inventory + 1.0, 1.0);
            }
            const auto market_signal = std::clamp(signal_total / static_cast<double>(SectorCount), 0.25, 2.0);
            const auto desired_employment = std::min(labor, employed * std::clamp(0.88 + market_signal * 0.06, 0.88, 1.0));
            for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
                auto& sector = states_[chunk_index].sectors[sector_index];
                sector.labor_supply = labor * kLaborShares[sector_index];
                const auto inventory = config_.enable_inventory_feedback ? sector.inventory : sector.demand;
                const auto sector_signal = std::clamp(safe_ratio(sector.demand + 1.0, inventory + 1.0, 1.0), 0.25, 2.0);
                const auto request = desired_employment * kLaborShares[sector_index] * std::clamp(0.80 + sector_signal * 0.10, 0.80, 1.0);
                sector.employment = std::min(sector.labor_supply, std::max(0.0, request));
            }
        }
        metrics.labor_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - phase_start).count();
        if (config_.diagnostic_tick == tick_value + 1U) { capture_stage(EconomyStage::LaborAllocation); }

        phase_start = std::chrono::steady_clock::now();
        for (std::size_t chunk_index = 0; chunk_index < chunk_count; ++chunk_index) {
            if (!due[chunk_index] || substep >= substeps[chunk_index]) continue;
            const auto delta = static_cast<double>(deltas[chunk_index]) / static_cast<double>(substeps[chunk_index]);
            for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
                auto& sector = states_[chunk_index].sectors[sector_index];
                const auto pressure = config_.enable_inventory_feedback ?
                    std::clamp(safe_ratio(sector.demand - sector.inventory, sector.demand + sector.inventory + 1.0), -1.0, 1.0) : 0.0;
                if (config_.enable_production_response) {
                    const auto target_productivity = std::clamp(sector.productivity * (1.0 + pressure * 0.18), kMinimumProductivity, kMaximumProductivity);
                    const auto adjustment = 1.0 - std::exp(-0.08 * delta);
                    sector.productivity = clamp_finite(sector.productivity + (target_productivity - sector.productivity) * adjustment, kMinimumProductivity, kMaximumProductivity, 1.0);
                }
                sector.effective_productivity = clamp_finite(
                    sector.productivity * states_[chunk_index].infrastructure_modifier[sector_index] *
                        outcome_modifiers_[chunk_index].human_capital_modifier[sector_index] * outcome_modifiers_[chunk_index].health_modifier,
                    0.0, kMaximumProductivity, 1.0);
                const auto supply_multiplier = shock_multiplier(shock, chunk_index, static_cast<Sector>(sector_index), tick_value);
                const auto production_batch = sector.employment * sector.effective_productivity * kProductivity[sector_index] * delta * supply_multiplier;
                sector.production = clamp_finite(production_batch / std::max(1.0, delta), 0.0, 1.0e15, 0.0);
            }
        }
        metrics.production_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - phase_start).count();
        if (config_.diagnostic_tick == tick_value + 1U) { capture_stage(EconomyStage::ProductionTarget); }

        phase_start = std::chrono::steady_clock::now();
        for (std::size_t chunk_index = 0; chunk_index < chunk_count; ++chunk_index) {
            if (substep != 0U) continue;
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
                const auto delta = 1.0;
                const auto demand_batch = households * kDemandShares[sector_index] * income_factor * price_factor * delta * demand_multiplier;
                sector.demand = clamp_finite(demand_batch / std::max(1.0, delta), 0.0, 1.0e15, 0.0);
                chunk.household_demand += sector.demand;
            }
        }
        metrics.demand_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - phase_start).count();
        if (config_.diagnostic_tick == tick_value + 1U) {
            capture_stage(EconomyStage::Income);
            capture_stage(EconomyStage::Demand);
        }

        phase_start = std::chrono::steady_clock::now();
        for (std::size_t chunk_index = 0; chunk_index < chunk_count; ++chunk_index) {
            if (substep != 0U) continue;
            for (auto& sector : states_[chunk_index].sectors) {
                sector.exports = 0.0;
                sector.imports = 0.0;
                const auto delta = 1.0;
                const auto available = sector.inventory + sector.production * delta;
                const auto demand_batch = sector.demand * delta;
                const auto sales_batch = std::min(available, demand_batch);
                sector.sales = sales_batch / std::max(1.0, delta);
                sector.pending_surplus = std::max(0.0, available - sales_batch);
                sector.pending_deficit = std::max(0.0, demand_batch - sales_batch);
                sector.inventory = sector.pending_surplus;
            }
        }
        metrics.market_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - phase_start).count();
        if (config_.diagnostic_tick == tick_value + 1U) { capture_stage(EconomyStage::Sales); }
        capture_stage(EconomyStage::Inventory);

        phase_start = std::chrono::steady_clock::now();
        if (config_.enable_price_feedback) {
            for (std::size_t chunk_index = 0; chunk_index < chunk_count; ++chunk_index) {
                if (substep != 0U) continue;
                for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
                    auto& sector = states_[chunk_index].sectors[sector_index];
                    const auto delta = 1.0;
                    const auto available = sector.inventory + sector.sales * delta;
                    const auto pressure = std::clamp(safe_ratio(sector.demand - available, sector.demand + available + 1.0), -1.0, 1.0);
                    const auto response = 1.0 - std::exp(-0.06 * delta);
                    const auto raw_price = sector.price * std::exp(response * pressure);
                    if (raw_price < kMinimumPrice) ++clamp_stats_.price_floor_hits[sector_index];
                    if (raw_price > kMaximumPrice) ++clamp_stats_.price_ceiling_hits[sector_index];
                    ++clamp_stats_.price_update_events[sector_index];
                    sector.price = clamp_finite(raw_price, kMinimumPrice, kMaximumPrice, 1.0);
                }
            }
        }
        metrics.market_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - phase_start).count();
        if (config_.diagnostic_tick == tick_value + 1U) { capture_stage(EconomyStage::Price); }

        phase_start = std::chrono::steady_clock::now();
        const auto trade_metrics = exchange_trade();
        metrics.trade_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - phase_start).count();
        metrics.trade_conservation_error = std::max(metrics.trade_conservation_error, trade_metrics.trade_conservation_error);
        if (config_.diagnostic_tick == tick_value + 1U) { capture_stage(EconomyStage::Trade); }
    }
    for (std::size_t chunk_index = 0; chunk_index < chunk_count; ++chunk_index) {
        if (!due[chunk_index]) continue;
        ++states_[chunk_index].local_update_count;
        last_local_tick_[chunk_index] = tick_value;
    }

    auto phase_start = std::chrono::steady_clock::now();
    apply_lod_market_signal(mode);
    metrics.market_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - phase_start).count();
    if (config_.diagnostic_tick == tick_value + 1U) { capture_stage(EconomyStage::Price); }

    phase_start = std::chrono::steady_clock::now();
    metrics.stable = validate_invariants();
    metrics.reconciliation_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - phase_start).count();
    metrics.total_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - total_start).count();
    return metrics;
}

EconomyTickMetrics AggregateEconomy::exchange_trade() noexcept {
    EconomyTickMetrics result{};
    if (!config_.enable_trade) {
        for (auto& chunk : states_) {
            for (auto& sector : chunk.sectors) {
                sector.exports = 0.0;
                sector.imports = 0.0;
                sector.unmet_demand = std::max(0.0, sector.pending_deficit);
                sector.pending_surplus = 0.0;
                sector.pending_deficit = 0.0;
            }
            ++chunk.trade_update_count;
        }
        return result;
    }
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

void AggregateEconomy::apply_lod_market_signal(EconomyMode mode) noexcept {
    if (mode == EconomyMode::AllHotReference || !config_.enable_macro_price_feedback || !config_.enable_price_feedback) return;
    std::array<double, SectorCount> demand{};
    std::array<double, SectorCount> supply{};
    for (const auto& chunk : states_) {
        for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
            const auto& sector = chunk.sectors[sector_index];
            demand[sector_index] += sector.demand;
            supply[sector_index] += sector.production + sector.inventory;
        }
    }
    for (auto& chunk : states_) {
        if (world_.chunks()[static_cast<std::size_t>(&chunk - states_.data())].state() == world::ChunkState::Hot) continue;
        for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
            auto& sector = chunk.sectors[sector_index];
            const auto pressure = std::clamp(safe_ratio(demand[sector_index] - supply[sector_index], demand[sector_index] + supply[sector_index] + 1.0), -1.0, 1.0);
            const auto raw_price = sector.price * std::exp(0.50 * pressure);
            if (raw_price < kMinimumPrice) ++clamp_stats_.price_floor_hits[sector_index];
            if (raw_price > kMaximumPrice) ++clamp_stats_.price_ceiling_hits[sector_index];
            ++clamp_stats_.price_update_events[sector_index];
            sector.price = clamp_finite(raw_price, kMinimumPrice, kMaximumPrice, 1.0);
        }
    }
}

EconomyTotals AggregateEconomy::totals() const noexcept {
    EconomyTotals result{};
    result.infrastructure_condition = 0.0;
    result.infrastructure_target.fill(0.0);
    result.infrastructure_modifier.fill(0.0);
    result.effective_productivity.fill(0.0);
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
            result.sales[sector_index] += sector.sales;
            result.unmet_demand[sector_index] += sector.unmet_demand;
            result.price[sector_index] += sector.price;
            result.imports[sector_index] += sector.imports;
            result.exports[sector_index] += sector.exports;
            result.cumulative_trade[sector_index] += sector.cumulative_trade_volume;
            result.trade_volume += sector.cumulative_trade_volume;
            const auto weight = sector.employment;
            result.infrastructure_condition += chunk.infrastructure_condition * weight;
            result.infrastructure_target[sector_index] += chunk.infrastructure_target[sector_index] * weight;
            result.infrastructure_modifier[sector_index] += chunk.infrastructure_modifier[sector_index] * weight;
            result.effective_productivity[sector_index] += sector.effective_productivity * weight;
        }
    }
    const auto labor = static_cast<double>(result.labor_supply);
    result.unemployment_rate = labor > 0.0 ? std::clamp((labor - result.employment) / labor, 0.0, 1.0) : 0.0;
    for (auto& price : result.price) price /= states_.empty() ? 1.0 : static_cast<double>(states_.size());
    double condition_weight = 0.0;
    std::array<double, SectorCount> sector_weights{};
    for (const auto& chunk : states_) {
        for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
            const auto weight = chunk.sectors[sector_index].employment;
            condition_weight += weight;
            sector_weights[sector_index] += weight;
        }
    }
    result.infrastructure_condition = condition_weight > 0.0 ? result.infrastructure_condition / condition_weight : 1.0;
    for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
        const auto weight = sector_weights[sector_index];
        result.infrastructure_target[sector_index] = weight > 0.0 ? result.infrastructure_target[sector_index] / weight : 1.0;
        result.infrastructure_modifier[sector_index] = weight > 0.0 ? result.infrastructure_modifier[sector_index] / weight : 1.0;
        result.effective_productivity[sector_index] = weight > 0.0 ? result.effective_productivity[sector_index] / weight : 1.0;
    }
    return result;
}

void AggregateEconomy::capture_stage(EconomyStage stage) noexcept {
    if (config_.diagnostic_tick == std::numeric_limits<std::uint64_t>::max()) return;
    const auto index = static_cast<std::size_t>(stage);
    if (index < stage_totals_.size()) {
        stage_totals_[index] = totals();
        stage_totals_valid_ = true;
    }
}

AggregateEconomyPersistentState AggregateEconomy::capture_persistent_state() const {
    return {config_, states_, last_local_tick_, stage_totals_, clamp_stats_, infrastructure_services_,
        infrastructure_input_generation_, infrastructure_service_age_, last_infrastructure_update_tick_, outcome_modifiers_,
        outcome_input_generation_, outcome_state_age_, stage_totals_valid_};
}

bool AggregateEconomy::restore_persistent_state(const AggregateEconomyPersistentState& state, std::string* error) {
    const auto fail = [error](const char* message) {
        if (error != nullptr) *error = message;
        return false;
    };
    if (state.states.size() != world_.chunks().size() || state.last_local_tick.size() != state.states.size() ||
        (!state.infrastructure_services.empty() && state.infrastructure_services.size() != state.states.size()) ||
        (!state.outcome_modifiers.empty() && state.outcome_modifiers.size() != state.states.size())) return fail("economy state size mismatch");
    for (const auto& chunk : state.states) for (const auto& sector : chunk.sectors) {
        if (!std::isfinite(sector.inventory) || !std::isfinite(sector.price) || sector.inventory < 0.0 || sector.price <= 0.0) return fail("invalid economy state");
    }
    config_ = state.config;
    states_ = state.states;
    last_local_tick_ = state.last_local_tick;
    stage_totals_ = state.stage_totals;
    clamp_stats_ = state.clamp_stats;
    infrastructure_services_ = state.infrastructure_services;
    infrastructure_input_generation_ = state.infrastructure_input_generation;
    infrastructure_service_age_ = state.infrastructure_service_age;
    last_infrastructure_update_tick_ = state.last_infrastructure_update_tick;
    outcome_modifiers_ = state.outcome_modifiers;
    if (outcome_modifiers_.empty()) outcome_modifiers_.assign(world_.chunks().size(), {});
    for (std::size_t index = 0; index < outcome_modifiers_.size(); ++index) outcome_modifiers_[index].chunk = world_.chunks()[index].coord();
    outcome_input_generation_ = state.outcome_input_generation;
    outcome_state_age_ = state.outcome_state_age;
    stage_totals_valid_ = state.stage_totals_valid;
    return validate_invariants() ? true : fail("restored economy invariant failure");
}

std::uint64_t AggregateEconomy::state_hash() const noexcept {
    std::uint64_t hash = 1469598103934665603ULL;
    for (const auto& chunk : states_) {
        for (const auto& sector : chunk.sectors) {
            hash = mix(hash, double_bits(sector.labor_supply));
            hash = mix(hash, double_bits(sector.employment));
            hash = mix(hash, double_bits(sector.productivity));
            hash = mix(hash, double_bits(sector.effective_productivity));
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
        hash = mix(hash, double_bits(chunk.infrastructure_condition));
        for (const auto value : chunk.infrastructure_target) hash = mix(hash, double_bits(value));
        for (const auto value : chunk.infrastructure_modifier) hash = mix(hash, double_bits(value));
        hash = mix(hash, chunk.local_update_count);
        hash = mix(hash, chunk.trade_update_count);
    }
    for (const auto& input : outcome_modifiers_) {
        hash = mix(hash, static_cast<std::uint32_t>(input.chunk.x)); hash = mix(hash, static_cast<std::uint32_t>(input.chunk.y));
        for (const auto value : input.human_capital_modifier) hash = mix(hash, double_bits(value));
        hash = mix(hash, double_bits(input.health_modifier));
    }
    hash = mix(hash, outcome_input_generation_); hash = mix(hash, outcome_state_age_);
    return hash;
}

bool AggregateEconomy::validate_invariants() const noexcept {
    if (outcome_modifiers_.size() != states_.size()) return false;
    for (std::size_t chunk_index = 0; chunk_index < states_.size(); ++chunk_index) {
        const auto labor = static_cast<double>(world_.chunks()[chunk_index].aggregate().working_age_population);
        double total_employment = 0.0;
        for (const auto& sector : states_[chunk_index].sectors) {
            if (!std::isfinite(sector.labor_supply) || !std::isfinite(sector.employment) || !std::isfinite(sector.productivity) ||
                !std::isfinite(sector.effective_productivity) ||
                !std::isfinite(sector.production) || !std::isfinite(sector.inventory) || !std::isfinite(sector.demand) ||
                !std::isfinite(sector.price) || !std::isfinite(sector.sales) || !std::isfinite(sector.unmet_demand) ||
                !std::isfinite(sector.exports) || !std::isfinite(sector.imports)) return false;
            if (sector.labor_supply < 0.0 || sector.employment < 0.0 || sector.employment > sector.labor_supply ||
                sector.effective_productivity < 0.0 || sector.production < 0.0 || sector.inventory < 0.0 || sector.demand < 0.0 || sector.price <= 0.0 ||
                sector.unmet_demand < 0.0 || sector.exports < 0.0 || sector.imports < 0.0) return false;
            total_employment += sector.employment;
        }
        const auto& chunk = states_[chunk_index];
        for (const auto modifier : outcome_modifiers_[chunk_index].human_capital_modifier) {
            if (!std::isfinite(modifier) || modifier < 0.50 || modifier > 1.50) return false;
        }
        if (!std::isfinite(outcome_modifiers_[chunk_index].health_modifier) || outcome_modifiers_[chunk_index].health_modifier < 0.50 || outcome_modifiers_[chunk_index].health_modifier > 1.50) return false;
        if (!std::isfinite(chunk.infrastructure_condition) || chunk.infrastructure_condition < 0.0 || chunk.infrastructure_condition > 1.0) return false;
        for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
            if (!std::isfinite(chunk.infrastructure_target[sector_index]) || !std::isfinite(chunk.infrastructure_modifier[sector_index]) ||
                chunk.infrastructure_target[sector_index] < config_.infrastructure_feedback.minimum_productivity ||
                chunk.infrastructure_target[sector_index] > 1.0 ||
                chunk.infrastructure_modifier[sector_index] < config_.infrastructure_feedback.minimum_productivity ||
                chunk.infrastructure_modifier[sector_index] > 1.0) return false;
        }
        if (!std::isfinite(chunk.household_income) || chunk.household_income < 0.0 ||
            !std::isfinite(chunk.household_demand) || chunk.household_demand < 0.0 ||
            total_employment > labor + 1.0e-6) return false;
    }
    return true;
}

} // namespace metroplex::economy
