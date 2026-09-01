#include "engine/finance/municipal_finance.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <limits>

namespace metroplex::finance {
namespace {
double clamp01(double value, double fallback = 0.0) noexcept { return std::isfinite(value) ? std::clamp(value, 0.0, 1.0) : fallback; }
double nonnegative(double value) noexcept { return std::isfinite(value) ? std::max(0.0, value) : 0.0; }
std::uint64_t bits(double value) noexcept { return std::bit_cast<std::uint64_t>(value); }
std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept { hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U); return hash * 0x100000001B3ULL; }
}

MunicipalFinanceSystem::MunicipalFinanceSystem(std::size_t chunk_count, MunicipalFinanceConfig config)
    : config_(config), tax_bases_(chunk_count), cash_balance_(config.initial_cash), reserve_balance_(config.initial_reserve),
      outstanding_debt_(std::max(0.0, config.initial_debt)), interest_rate_(config.base_interest_rate),
      tax_rates_(config.tax_rates), civic_funding_(config.civic_funding),
      effective_tax_rates_(config.tax_rates), effective_civic_funding_(config.civic_funding) {
    config_.accounting_period_ticks = std::max(1U, config_.accounting_period_ticks);
    config_.annual_period_ticks = std::max(config_.accounting_period_ticks, config_.annual_period_ticks);
    for (auto& rate : tax_rates_) rate = std::clamp(std::isfinite(rate) ? rate : 0.01, 0.0, 0.20);
    for (auto& funding : civic_funding_) funding = std::clamp(std::isfinite(funding) ? funding : 1.0, 0.0, 2.0);
    effective_tax_rates_ = tax_rates_;
    effective_civic_funding_ = civic_funding_;
    config_.collection_efficiency = clamp01(config_.collection_efficiency, 0.94);
    config_.income_tax_rate = std::clamp(std::isfinite(config_.income_tax_rate) ? config_.income_tax_rate : 0.006, 0.0, 0.20);
    config_.sales_tax_rate = std::clamp(std::isfinite(config_.sales_tax_rate) ? config_.sales_tax_rate : 0.004, 0.0, 0.20);
    config_.high_rate_base_decay = std::clamp(std::isfinite(config_.high_rate_base_decay) ? config_.high_rate_base_decay : 0.55, 0.0, 0.95);
    config_.burden_smoothing = clamp01(config_.burden_smoothing, 0.20);
    config_.tax_feedback_smoothing = clamp01(config_.tax_feedback_smoothing, 0.15);
    config_.reserve_allocation_rate = clamp01(config_.reserve_allocation_rate, 0.10);
    config_.fiscal_stress_smoothing = clamp01(config_.fiscal_stress_smoothing, 0.20);
    config_.base_interest_rate = std::clamp(std::isfinite(config_.base_interest_rate) ? config_.base_interest_rate : 0.035, 0.0, 1.0);
    config_.risk_premium = std::clamp(std::isfinite(config_.risk_premium) ? config_.risk_premium : 0.035, 0.0, 1.0);
    config_.debt_ceiling_revenue_ratio = std::max(0.0, config_.debt_ceiling_revenue_ratio);
    config_.debt_service_revenue_ratio = clamp01(config_.debt_service_revenue_ratio, 0.35);
    config_.maximum_borrowing_per_period = nonnegative(config_.maximum_borrowing_per_period);
    config_.principal_repayment_rate = clamp01(config_.principal_repayment_rate, 0.04);
    config_.tax_burden_scale = std::max(0.0, config_.tax_burden_scale);
    config_.policy_period_ticks = std::max(1U, config_.policy_period_ticks);
    config_.policy_response_rate = clamp01(config_.policy_response_rate, 0.50);
    recompute_hash();
}

bool MunicipalFinanceSystem::policy_transition_active() const noexcept {
    constexpr double epsilon = 1.0e-6;
    for (std::size_t index = 0U; index < tax_rates_.size(); ++index) {
        if (std::abs(tax_rates_[index] - effective_tax_rates_[index]) > epsilon ||
            std::abs(civic_funding_[index] - effective_civic_funding_[index]) > epsilon)
            return true;
    }
    return false;
}

void MunicipalFinanceSystem::advance_policy(std::uint64_t tick) noexcept {
    const auto next_period = tick / std::max<std::uint64_t>(1U, config_.policy_period_ticks);
    if (!has_policy_period_) {
        policy_period_ = next_period;
        has_policy_period_ = true;
        return;
    }
    if (next_period <= policy_period_) return;
    const auto elapsed = std::min<std::uint64_t>(next_period - policy_period_, 120U);
    const double retention = std::pow(1.0 - config_.policy_response_rate,
        static_cast<double>(elapsed));
    for (std::size_t index = 0U; index < tax_rates_.size(); ++index) {
        effective_tax_rates_[index] = tax_rates_[index] +
            (effective_tax_rates_[index] - tax_rates_[index]) * retention;
        effective_civic_funding_[index] = civic_funding_[index] +
            (effective_civic_funding_[index] - civic_funding_[index]) * retention;
        if (std::abs(effective_tax_rates_[index] - tax_rates_[index]) < 1.0e-9)
            effective_tax_rates_[index] = tax_rates_[index];
        if (std::abs(effective_civic_funding_[index] - civic_funding_[index]) < 1.0e-9)
            effective_civic_funding_[index] = civic_funding_[index];
    }
    policy_period_ = next_period;
}

bool MunicipalFinanceSystem::set_tax_rate(RevenueCategory category, double rate) noexcept {
    const auto index = static_cast<std::size_t>(category);
    if (index > static_cast<std::size_t>(RevenueCategory::OfficeProperty) || !std::isfinite(rate) || rate < 0.0 || rate > 0.20) return false;
    if (index <= static_cast<std::size_t>(RevenueCategory::IndustrialProperty)) tax_rates_[index] = rate;
    else if (index == static_cast<std::size_t>(RevenueCategory::Income)) config_.income_tax_rate = rate;
    else if (index == static_cast<std::size_t>(RevenueCategory::Sales)) config_.sales_tax_rate = rate;
    else if (index == static_cast<std::size_t>(RevenueCategory::OfficeProperty)) tax_rates_[3] = rate;
    recompute_hash();
    return true;
}

bool MunicipalFinanceSystem::set_civic_funding(civic::CivicServiceType service, double funding) noexcept {
    const auto index = static_cast<std::size_t>(service);
    if (index >= civic_funding_.size() || !std::isfinite(funding) || funding < 0.0 || funding > 2.0) return false;
    civic_funding_[index] = funding;
    recompute_hash();
    return true;
}

bool MunicipalFinanceSystem::borrow(double amount) noexcept {
    if (!std::isfinite(amount) || amount <= 0.0) return false;
    const auto annual_revenue = std::max(1.0, metrics_.annualized_revenue);
    const auto ceiling = annual_revenue * config_.debt_ceiling_revenue_ratio;
    const auto room = std::max(0.0, ceiling - outstanding_debt_);
    const auto service_ceiling = annual_revenue * config_.debt_service_revenue_ratio;
    const auto interest_per_debt = std::max(config_.base_interest_rate, interest_rate_);
    const auto service_room = interest_per_debt > 1.0e-9 ?
        std::max(0.0, service_ceiling - outstanding_debt_ * interest_per_debt) / interest_per_debt : room;
    const auto accepted = std::min({amount, config_.maximum_borrowing_per_period, room, service_room});
    if (accepted <= 0.0) return false;
    outstanding_debt_ += accepted;
    cash_balance_ += accepted;
    recompute_hash();
    return true;
}

bool MunicipalFinanceSystem::repay(double amount) noexcept {
    if (!std::isfinite(amount) || amount <= 0.0 || cash_balance_ <= 0.0) return false;
    const auto accepted = std::min({amount, cash_balance_, outstanding_debt_});
    outstanding_debt_ -= accepted;
    cash_balance_ -= accepted;
    recompute_hash();
    return accepted > 0.0;
}

bool MunicipalFinanceSystem::record_capital_expenditure(double amount) noexcept {
    if (!std::isfinite(amount) || amount < 0.0) return false;
    pending_capital_expenditure_ = std::min(std::numeric_limits<double>::max() / 4.0, pending_capital_expenditure_ + amount);
    recompute_hash();
    return true;
}

void MunicipalFinanceSystem::set_utility_operating_cost(double amount) noexcept {
    utility_operating_cost_ = nonnegative(amount);
    recompute_hash();
}

void MunicipalFinanceSystem::apply_feedback(economy::AggregateEconomy& economy,
    land_use::ResidentialHousingSystem& housing, land_use::GeneralizedLandUseSystem& land_use) const {
    std::vector<land_use::HousingMarketInput> housing_inputs(housing.market_inputs().begin(), housing.market_inputs().end());
    std::vector<land_use::LandUseLogisticsInput> land_inputs(land_use.chunks().size());
    std::vector<economy::FirmInput> firm_inputs(economy.firm_inputs().begin(), economy.firm_inputs().end());
    if (firm_inputs.size() != tax_bases_.size()) firm_inputs.assign(tax_bases_.size(), {});
    const auto land_state = land_use.capture_persistent_state();
    for (std::size_t i = 0; i < tax_bases_.size(); ++i) {
        housing_inputs[i].property_tax_burden = tax_bases_[i].residential_burden;
        const auto logistics = i < land_state.logistics_inputs.size() ? land_state.logistics_inputs[i] : land_use::LandUseLogisticsInput{};
        land_inputs[i] = logistics;
        land_inputs[i].commercial_tax_burden = std::clamp(tax_bases_[i].commercial_burden, 0.0, 1.0);
        land_inputs[i].industrial_tax_burden = std::clamp(tax_bases_[i].industrial_burden, 0.0, 1.0);
        land_inputs[i].office_tax_burden = std::clamp(tax_bases_[i].office_burden, 0.0, 1.0);
        firm_inputs[i].residential_tax_burden = std::clamp(tax_bases_[i].residential_burden, 0.0, 1.0);
        firm_inputs[i].commercial_tax_burden = std::clamp(tax_bases_[i].commercial_burden, 0.0, 1.0);
        firm_inputs[i].industrial_tax_burden = std::clamp(tax_bases_[i].industrial_burden, 0.0, 1.0);
        firm_inputs[i].office_tax_burden = std::clamp(tax_bases_[i].office_burden, 0.0, 1.0);
        firm_inputs[i].tax_burden = 0.0;
    }
    economy.set_firm_inputs(firm_inputs);
    housing.set_market_inputs(housing_inputs);
    land_use.set_logistics_inputs(land_inputs);
}

FiscalMetrics MunicipalFinanceSystem::tick(std::uint64_t tick_value, const world::ChunkWorld& world, economy::AggregateEconomy& economy,
    land_use::ResidentialHousingSystem& housing, land_use::GeneralizedLandUseSystem& land_use, civic::CivicServiceSystem& civic,
    const transport::RoadNetworkSource& roads) {
    const auto previous = metrics_;
    metrics_ = {};
    metrics_.tick = tick_value;
    if (!config_.enabled || tick_value % config_.accounting_period_ticks != 0U || world.chunks().size() != tax_bases_.size() ||
        economy.chunk_count() != tax_bases_.size() || housing.chunks().size() != tax_bases_.size() || land_use.chunks().size() != tax_bases_.size()) {
        metrics_ = previous; metrics_.tick = tick_value; metrics_.updated = false; return metrics_;
    }
    const auto start = std::chrono::steady_clock::now();
    advance_policy(tick_value);
    for (std::size_t service = 0; service < effective_civic_funding_.size(); ++service) {
        (void)civic.set_funding_level(static_cast<civic::CivicServiceType>(service), effective_civic_funding_[service]);
    }
    std::uint64_t total_population = 0;
    for (const auto& chunk : world.chunks()) total_population += chunk.aggregate().population;
    revenue_ = {};
    expenditure_ = {};
    for (std::size_t i = 0; i < tax_bases_.size(); ++i) {
        auto& base = tax_bases_[i];
        const auto& h = housing.chunks()[i];
        const auto& p = land_use.chunks()[i];
        const auto& e = economy.chunk_at(i);
        base.residential = static_cast<double>(h.occupied_units) * (80.0 * h.housing_price_index + 40.0 * h.rent_index);
        base.commercial = nonnegative(p.commercial.occupied_space) * (90.0 * p.commercial.rent_index) + nonnegative(p.commercial.realized_employment) * 35.0;
        base.industrial = nonnegative(p.industrial.occupied_space) * (75.0 * p.industrial.rent_index) + nonnegative(p.industrial.realized_employment) * 28.0;
        base.office = nonnegative(p.office.occupied_space) * (105.0 * p.office.rent_index) + nonnegative(p.office.realized_employment) * 52.0;
        base.income = nonnegative(e.household_income) + nonnegative(e.sectors[static_cast<std::size_t>(economy::Sector::Services)].employment) * 80.0;
        base.sales = nonnegative(e.household_demand) + nonnegative(e.sectors[static_cast<std::size_t>(economy::Sector::Services)].sales);
        base.total = base.residential + base.commercial + base.industrial + base.office + base.income + base.sales;
        const auto capacity = std::max(1.0, static_cast<double>(world.chunks()[i].aggregate().population) * 100.0 + base.residential);
        base.residential_burden += (std::clamp(effective_tax_rates_[0] * base.residential / capacity * 12.0, 0.0, 1.0) - base.residential_burden) * config_.burden_smoothing;
        base.commercial_burden += (std::clamp(effective_tax_rates_[1] * base.commercial / std::max(1.0, base.commercial + base.income) * 12.0, 0.0, 1.0) - base.commercial_burden) * config_.burden_smoothing;
        base.industrial_burden += (std::clamp(effective_tax_rates_[2] * base.industrial / std::max(1.0, base.industrial + base.income) * 12.0, 0.0, 1.0) - base.industrial_burden) * config_.burden_smoothing;
        base.office_burden += (std::clamp(effective_tax_rates_[3] * base.office / std::max(1.0, base.office + base.income) * 12.0, 0.0, 1.0) - base.office_burden) * config_.burden_smoothing;
        const auto rate_factor = [&](double rate) { return config_.collection_efficiency * std::max(0.10, 1.0 - config_.high_rate_base_decay * std::pow(rate / 0.20, 1.4)); };
        revenue_.categories[0] += effective_tax_rates_[0] * base.residential * rate_factor(effective_tax_rates_[0]);
        revenue_.categories[1] += effective_tax_rates_[1] * base.commercial * rate_factor(effective_tax_rates_[1]);
        revenue_.categories[2] += effective_tax_rates_[2] * base.industrial * rate_factor(effective_tax_rates_[2]);
        revenue_.categories[6] += effective_tax_rates_[3] * base.office * rate_factor(effective_tax_rates_[3]);
        revenue_.categories[3] += config_.income_tax_rate * base.income * rate_factor(config_.income_tax_rate);
        revenue_.categories[4] += config_.sales_tax_rate * base.sales * rate_factor(config_.sales_tax_rate);
    }
    if (!tax_bases_.empty()) {
        std::array<double, 4> period_burden{};
        for (const auto& base : tax_bases_) {
            period_burden[0] += base.residential_burden;
            period_burden[1] += base.commercial_burden;
            period_burden[2] += base.industrial_burden;
            period_burden[3] += base.office_burden;
        }
        for (std::size_t category = 0; category < period_burden.size(); ++category) {
            const auto average = period_burden[category] / static_cast<double>(tax_bases_.size());
            smoothed_tax_burden_[category] += (average - smoothed_tax_burden_[category]) * config_.tax_feedback_smoothing;
        }
    }
    revenue_.categories[5] = 0.01 * (revenue_.categories[0] + revenue_.categories[1] + revenue_.categories[2] + revenue_.categories[6]);
    for (const auto value : revenue_.categories) revenue_.total += value;
    for (const auto& facility : civic.facilities()) {
        const auto service = static_cast<std::size_t>(facility.service);
        if (service < 4U && facility.enabled) expenditure_.operating[service] += facility.capacity * config_.civic_cost_per_capacity[service] * effective_civic_funding_[service];
    }
    expenditure_.operating[static_cast<std::size_t>(OperatingCategory::Roads)] = roads.segments().size() * config_.road_maintenance_per_segment;
    for (const auto& segment : roads.segments()) expenditure_.operating[static_cast<std::size_t>(OperatingCategory::Roads)] += nonnegative(segment.capacity) * config_.road_maintenance_per_capacity;
    expenditure_.operating[static_cast<std::size_t>(OperatingCategory::Utilities)] = tax_bases_.size() * config_.utility_cost_per_chunk +
        static_cast<double>(total_population) * config_.utility_cost_per_person + utility_operating_cost_;
    expenditure_.operating[static_cast<std::size_t>(OperatingCategory::Other)] = config_.other_operating_cost;
    for (const auto value : expenditure_.operating) expenditure_.operating_total += value;
    expenditure_.capital_total = pending_capital_expenditure_;
    pending_capital_expenditure_ = 0.0;
    metrics_.annualized_revenue = revenue_.total * static_cast<double>(config_.annual_period_ticks) / config_.accounting_period_ticks;
    interest_rate_ = std::clamp(config_.base_interest_rate + config_.risk_premium * clamp01(outstanding_debt_ / std::max(1.0, metrics_.annualized_revenue)), 0.0, 1.0);
    expenditure_.interest = outstanding_debt_ * interest_rate_ * static_cast<double>(config_.accounting_period_ticks) / static_cast<double>(config_.annual_period_ticks);
    expenditure_.principal_repayment = std::min(outstanding_debt_, std::max(0.0, revenue_.total - expenditure_.operating_total) * config_.principal_repayment_rate);
    expenditure_.debt_service = expenditure_.interest + expenditure_.principal_repayment;
    expenditure_.total = expenditure_.operating_total + expenditure_.capital_total + expenditure_.debt_service;
    fiscal_surplus_deficit_ = revenue_.total - expenditure_.total;
    cash_balance_ += fiscal_surplus_deficit_;
    outstanding_debt_ = std::max(0.0, outstanding_debt_ - expenditure_.principal_repayment);
    if (cash_balance_ < 0.0 && reserve_balance_ > 0.0) { const auto transfer = std::min(reserve_balance_, -cash_balance_); reserve_balance_ -= transfer; cash_balance_ += transfer; }
    metrics_.annualized_operating_expenditure = expenditure_.operating_total * static_cast<double>(config_.annual_period_ticks) / config_.accounting_period_ticks;
    metrics_.annualized_capital_expenditure = expenditure_.capital_total * static_cast<double>(config_.annual_period_ticks) / config_.accounting_period_ticks;
    if (cash_balance_ < 0.0) { const auto need = -cash_balance_; const auto before = outstanding_debt_; (void)borrow(need); metrics_.new_borrowing = outstanding_debt_ - before; cash_balance_ = std::max(0.0, cash_balance_); metrics_.unfunded_expenditure = need - metrics_.new_borrowing; }
    if (fiscal_surplus_deficit_ > 0.0 && reserve_balance_ < config_.reserve_target) { const auto transfer = std::min(fiscal_surplus_deficit_ * config_.reserve_allocation_rate, config_.reserve_target - reserve_balance_); reserve_balance_ += transfer; cash_balance_ = std::max(0.0, cash_balance_ - transfer); }
    metrics_.fiscal_period = ++fiscal_period_; metrics_.fiscal_year = fiscal_year_ = fiscal_period_ / std::max<std::uint64_t>(1U, config_.annual_period_ticks / config_.accounting_period_ticks);
    metrics_.operating_balance = revenue_.total - expenditure_.operating_total;
    metrics_.total_balance = fiscal_surplus_deficit_;
    metrics_.debt_to_revenue_ratio = outstanding_debt_ / std::max(1.0, metrics_.annualized_revenue);
    metrics_.debt_service_to_revenue_ratio = expenditure_.debt_service / std::max(1.0, revenue_.total);
    metrics_.reserve_ratio = reserve_balance_ / std::max(1.0, metrics_.annualized_operating_expenditure);
    const auto raw_stress = std::clamp(0.35 * std::max(0.0, -fiscal_surplus_deficit_) / std::max(1.0, revenue_.total) + 0.35 * std::min(1.0, metrics_.debt_to_revenue_ratio / std::max(0.01, config_.debt_ceiling_revenue_ratio)) + 0.30 * std::clamp(-cash_balance_ / std::max(1.0, metrics_.annualized_revenue), 0.0, 1.0), 0.0, 1.0);
    fiscal_stress_index_ += (raw_stress - fiscal_stress_index_) * config_.fiscal_stress_smoothing;
    metrics_.fiscal_stress_index = fiscal_stress_index_;
    metrics_.revenue_per_capita = revenue_.total / std::max(1.0, static_cast<double>(total_population));
    metrics_.expenditure_per_capita = expenditure_.total / std::max(1.0, static_cast<double>(total_population));
    metrics_.debt_per_capita = outstanding_debt_ / std::max(1.0, static_cast<double>(total_population));
    metrics_.maintenance_cost = expenditure_.operating[static_cast<std::size_t>(OperatingCategory::Roads)] + expenditure_.operating[static_cast<std::size_t>(OperatingCategory::Utilities)];
    metrics_.construction_capital_spending = expenditure_.capital_total;
    metrics_.updated = true; metrics_.stable = validate_invariants(); metrics_.chunks_processed = tax_bases_.size(); metrics_.update_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    apply_feedback(economy, housing, land_use);
    last_update_tick_ = tick_value; has_update_tick_ = true; recompute_hash();
    return metrics_;
}

void MunicipalFinanceSystem::recompute_hash() noexcept {
    std::uint64_t hash = config_.seed;
    for (const auto& base : tax_bases_) for (const auto value : {base.residential, base.commercial, base.industrial, base.office, base.income, base.sales, base.total, base.residential_burden, base.commercial_burden, base.industrial_burden, base.office_burden}) hash = mix(hash, bits(value));
    for (const auto value : revenue_.categories) hash = mix(hash, bits(value));
    for (const auto value : expenditure_.operating) hash = mix(hash, bits(value));
    for (const auto value : {cash_balance_, reserve_balance_, outstanding_debt_, interest_rate_, fiscal_surplus_deficit_, fiscal_stress_index_, pending_capital_expenditure_, utility_operating_cost_}) hash = mix(hash, bits(value));
    for (const auto value : tax_rates_) hash = mix(hash, bits(value)); for (const auto value : civic_funding_) hash = mix(hash, bits(value));
    for (const auto value : effective_tax_rates_) hash = mix(hash, bits(value));
    for (const auto value : effective_civic_funding_) hash = mix(hash, bits(value));
    for (const auto value : smoothed_tax_burden_) hash = mix(hash, bits(value));
    hash = mix(hash, fiscal_period_); hash = mix(hash, fiscal_year_); hash = mix(hash, last_update_tick_);
    hash = mix(hash, policy_period_); hash = mix(hash, has_policy_period_ ? 1U : 0U); metrics_.state_hash = hash;
}

bool MunicipalFinanceSystem::validate_invariants() const noexcept {
    if (config_.policy_period_ticks == 0U || !std::isfinite(config_.policy_response_rate) ||
        config_.policy_response_rate < 0.0 || config_.policy_response_rate > 1.0) return false;
    for (const auto& base : tax_bases_) for (const auto value : {base.residential, base.commercial, base.industrial, base.office, base.income, base.sales, base.total, base.residential_burden, base.commercial_burden, base.industrial_burden, base.office_burden}) if (!std::isfinite(value) || value < 0.0) return false;
    for (const auto rate : tax_rates_) if (!std::isfinite(rate) || rate < 0.0 || rate > 0.20) return false;
    if (!std::isfinite(config_.income_tax_rate) || config_.income_tax_rate < 0.0 || config_.income_tax_rate > 0.20 ||
        !std::isfinite(config_.sales_tax_rate) || config_.sales_tax_rate < 0.0 || config_.sales_tax_rate > 0.20) return false;
    for (const auto funding : civic_funding_) if (!std::isfinite(funding) || funding < 0.0 || funding > 2.0) return false;
    for (const auto rate : effective_tax_rates_) if (!std::isfinite(rate) || rate < 0.0 || rate > 0.20) return false;
    for (const auto funding : effective_civic_funding_) if (!std::isfinite(funding) || funding < 0.0 || funding > 2.0) return false;
    for (const auto burden : smoothed_tax_burden_) if (!std::isfinite(burden) || burden < 0.0 || burden > 1.0) return false;
    for (const auto value : {cash_balance_, reserve_balance_, outstanding_debt_, interest_rate_, fiscal_stress_index_, pending_capital_expenditure_, utility_operating_cost_}) if (!std::isfinite(value) || value < 0.0) return false;
    return std::isfinite(fiscal_surplus_deficit_) && std::isfinite(revenue_.total) && revenue_.total >= 0.0 && std::isfinite(expenditure_.total) && expenditure_.total >= 0.0;
}

MunicipalFinancePersistentState MunicipalFinanceSystem::capture_persistent_state() const {
    auto m = metrics_; m.update_ms = 0.0;
    return {config_, tax_bases_, revenue_, expenditure_, m, cash_balance_, reserve_balance_, outstanding_debt_, interest_rate_, fiscal_surplus_deficit_, fiscal_stress_index_, pending_capital_expenditure_, tax_rates_, civic_funding_, smoothed_tax_burden_, fiscal_period_, fiscal_year_, last_update_tick_, has_update_tick_, utility_operating_cost_, effective_tax_rates_, effective_civic_funding_, policy_period_, has_policy_period_};
}

bool MunicipalFinanceSystem::restore_persistent_state(const MunicipalFinancePersistentState& state, std::string* error) {
    const auto fail = [error](const char* message) { if (error) *error = message; return false; };
    if (state.tax_bases.size() != tax_bases_.size()) return fail("finance chunk count mismatch");
    config_ = state.config; tax_bases_ = state.tax_bases; revenue_ = state.revenue; expenditure_ = state.expenditure; metrics_ = state.metrics;
    cash_balance_ = state.cash_balance; reserve_balance_ = state.reserve_balance; outstanding_debt_ = state.outstanding_debt; interest_rate_ = state.interest_rate; fiscal_surplus_deficit_ = state.fiscal_surplus_deficit; fiscal_stress_index_ = state.fiscal_stress_index; pending_capital_expenditure_ = state.pending_capital_expenditure; tax_rates_ = state.tax_rates; civic_funding_ = state.civic_funding; effective_tax_rates_ = state.effective_tax_rates; effective_civic_funding_ = state.effective_civic_funding; smoothed_tax_burden_ = state.smoothed_tax_burden; fiscal_period_ = state.fiscal_period; fiscal_year_ = state.fiscal_year; last_update_tick_ = state.last_update_tick; has_update_tick_ = state.has_update_tick; utility_operating_cost_ = state.utility_operating_cost; policy_period_ = state.policy_period; has_policy_period_ = state.has_policy_period;
    return validate_invariants() ? true : fail("finance invariant failure");
}

} // namespace metroplex::finance
