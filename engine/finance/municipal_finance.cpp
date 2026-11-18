#include "engine/finance/local_allocation.h"
#include "engine/finance/municipal_finance.h"
#include "engine/economy/flow_units.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <limits>
#include <numeric>
#include <unordered_set>

namespace metroplex::finance {
namespace {
double clamp01(double value, double fallback = 0.0) noexcept { return std::isfinite(value) ? std::clamp(value, 0.0, 1.0) : fallback; }
double nonnegative(double value) noexcept { return std::isfinite(value) ? std::max(0.0, value) : 0.0; }
std::uint64_t bits(double value) noexcept { return std::bit_cast<std::uint64_t>(value); }
std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept { hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U); return hash * 0x100000001B3ULL; }
std::uint64_t bond_maturity(const MunicipalBondState& bond,
    std::uint64_t periods_per_year) noexcept {
    return bond.maturity_fiscal_period != 0U ? bond.maturity_fiscal_period :
        bond.issued_fiscal_period +
            static_cast<std::uint64_t>(bond.term_years) * periods_per_year;
}
CitizenPolicyMetrics calculate_citizen_policy(
    const MunicipalFinanceConfig& config,
    std::array<std::uint64_t, IncomeTierCount> population,
    double baseline_visits, double healthcare_cost,
    std::array<double, IncomeTierCount> fees,
    std::array<double, IncomeTierCount> supports) noexcept {
    CitizenPolicyMetrics result{};
    result.population = population;
    result.baseline_healthcare_visits = nonnegative(baseline_visits);
    const auto total_population = std::accumulate(population.begin(),
        population.end(), std::uint64_t{0});
    const auto unit_cost = nonnegative(healthcare_cost) /
        std::max(1.0, result.baseline_healthcare_visits);
    for (std::size_t tier = 0U; tier < IncomeTierCount; ++tier) {
        const auto rate = std::clamp(std::isfinite(fees[tier]) ? fees[tier] : 0.0,
            0.0, 2.0);
        const auto support = std::clamp(std::isfinite(supports[tier]) ?
            supports[tier] : 0.0, 0.0, 500.0);
        const auto share = total_population > 0U ?
            static_cast<double>(population[tier]) /
                static_cast<double>(total_population) : 0.0;
        const auto baseline = result.baseline_healthcare_visits * share;
        const auto access = std::clamp(std::exp(-config.healthcare_fee_elasticity[tier] *
            rate), 0.15, 1.0);
        const auto visits = baseline * access;
        result.healthcare_access[tier] = access;
        result.healthcare_visits[tier] = visits;
        result.healthcare_avoided_visits[tier] = std::max(0.0, baseline - visits);
        result.realized_healthcare_visits += visits;
        result.healthcare_fee_revenue += visits * unit_cost * rate *
            config.collection_efficiency;
        result.household_support_expense +=
            static_cast<double>(population[tier]) * support;
    }
    result.net_revenue = result.healthcare_fee_revenue -
        result.household_support_expense;
    return result;
}
}

MunicipalFinanceSystem::MunicipalFinanceSystem(std::size_t chunk_count, MunicipalFinanceConfig config)
    : capital_subsidy_enabled_(config.capital_subsidy_enabled),
      local_allocation_enabled_(config.local_allocation_enabled),
      config_(config), tax_bases_(chunk_count), cash_balance_(config.initial_cash), reserve_balance_(config.initial_reserve),
      outstanding_debt_(std::max(0.0, config.initial_debt)), interest_rate_(config.base_interest_rate),
      tax_rates_(config.tax_rates), civic_funding_(config.civic_funding),
      effective_tax_rates_(config.tax_rates), effective_civic_funding_(config.civic_funding) {
    config_.accounting_period_ticks = std::clamp(config_.accounting_period_ticks, 1U,
        std::numeric_limits<std::uint32_t>::max() / economy::city_months_per_year);
    // One accounting period is always a city-month, independent of tick speed.
    config_.annual_period_ticks = config_.accounting_period_ticks * economy::city_months_per_year;
    for (auto& rate : tax_rates_) rate = std::clamp(std::isfinite(rate) ? rate : 0.01, 0.0, 0.20);
    for (auto& funding : civic_funding_) funding = std::clamp(std::isfinite(funding) ? funding : 1.0, 0.0, 2.0);
    effective_tax_rates_ = tax_rates_;
    effective_civic_funding_ = civic_funding_;
    config_.collection_efficiency = clamp01(config_.collection_efficiency, 0.94);
    config_.income_tax_rate = std::clamp(std::isfinite(config_.income_tax_rate) ? config_.income_tax_rate : 0.06, 0.0, 0.20);
    config_.sales_tax_rate = std::clamp(std::isfinite(config_.sales_tax_rate) ? config_.sales_tax_rate : 0.01, 0.0, 0.20);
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
    for (auto& elasticity : config_.healthcare_fee_elasticity)
        elasticity = std::clamp(std::isfinite(elasticity) ? elasticity : 0.25, 0.0, 2.0);
    if (outstanding_debt_ > 0.0)
        add_bond(outstanding_debt_, 10U, config_.base_interest_rate);
    current_cash_flow_.fiscal_period = 1U;
    current_cash_flow_.opening_cash = cash_balance_;
    current_cash_flow_.closing_cash = cash_balance_;
    recompute_hash();
}

bool MunicipalFinanceSystem::policy_transition_active() const noexcept {
    constexpr double epsilon = 1.0e-6;
    for (std::size_t index = 0U; index < tax_rates_.size(); ++index) {
        if (std::abs(tax_rates_[index] - effective_tax_rates_[index]) > epsilon ||
            std::abs(civic_funding_[index] - effective_civic_funding_[index]) > epsilon)
            return true;
    }
    for (std::size_t index = 0U; index < IncomeTierCount; ++index) {
        if (std::abs(healthcare_user_fee_rates_[index] - effective_healthcare_user_fee_rates_[index]) > epsilon ||
            std::abs(household_support_per_resident_[index] - effective_household_support_per_resident_[index]) > epsilon)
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
    for (std::size_t index = 0U; index < IncomeTierCount; ++index) {
        effective_healthcare_user_fee_rates_[index] = healthcare_user_fee_rates_[index] +
            (effective_healthcare_user_fee_rates_[index] - healthcare_user_fee_rates_[index]) * retention;
        effective_household_support_per_resident_[index] = household_support_per_resident_[index] +
            (effective_household_support_per_resident_[index] - household_support_per_resident_[index]) * retention;
        if (std::abs(effective_healthcare_user_fee_rates_[index] - healthcare_user_fee_rates_[index]) < 1.0e-9)
            effective_healthcare_user_fee_rates_[index] = healthcare_user_fee_rates_[index];
        if (std::abs(effective_household_support_per_resident_[index] - household_support_per_resident_[index]) < 1.0e-9)
            effective_household_support_per_resident_[index] = household_support_per_resident_[index];
    }
    policy_period_ = next_period;
}

bool MunicipalFinanceSystem::set_regional_tax_deltas(std::span<const std::array<double,3>> deltas) {
    if (!deltas.empty() && deltas.size() != tax_bases_.size()) return false;
    bool any = false;
    for (const auto& chunk : deltas) for (const double value : chunk) {
        if (!std::isfinite(value) || value < -.25 || value > .25) return false;
        any = any || value != 0.0;
    }
    if (any) regional_tax_deltas_.assign(deltas.begin(),deltas.end());
    else regional_tax_deltas_.clear();
    return true;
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

bool MunicipalFinanceSystem::set_healthcare_user_fee(IncomeTier tier, double rate) noexcept {
    const auto index = static_cast<std::size_t>(tier);
    if (index >= IncomeTierCount || !std::isfinite(rate) || rate < 0.0 || rate > 2.0) return false;
    healthcare_user_fee_rates_[index] = rate;
    recompute_hash();
    return true;
}

bool MunicipalFinanceSystem::set_household_support(IncomeTier tier, double amount_per_resident) noexcept {
    const auto index = static_cast<std::size_t>(tier);
    if (index >= IncomeTierCount || !std::isfinite(amount_per_resident) ||
        amount_per_resident < 0.0 || amount_per_resident > 500.0) return false;
    household_support_per_resident_[index] = amount_per_resident;
    recompute_hash();
    return true;
}

double MunicipalFinanceSystem::overdue_principal() const noexcept {
    const auto periods_per_year = std::max<std::uint64_t>(1U,
        config_.annual_period_ticks / config_.accounting_period_ticks);
    return std::accumulate(bonds_.begin(), bonds_.end(), 0.0,
        [this, periods_per_year](double total, const MunicipalBondState& bond) {
            return total + (bond_maturity(bond, periods_per_year) <= fiscal_period_ ?
                bond.principal : 0.0);
        });
}

double MunicipalFinanceSystem::debt_ceiling() const noexcept {
    const auto revenue_ceiling = std::max(1.0, metrics_.annualized_revenue) *
        config_.debt_ceiling_revenue_ratio;
    if (credit_.gross_product <= 0.0) return revenue_ceiling;
    return std::min(revenue_ceiling, economy::annualize(credit_.gross_product) *
        std::clamp(0.15 + credit_.score * 0.60, 0.15, 0.75));
}

void MunicipalFinanceSystem::set_citizen_policy_preview_baseline(
    std::array<std::uint64_t, IncomeTierCount> population,
    double baseline_healthcare_visits, double healthcare_cost) noexcept {
    preview_policy_population_ = population;
    preview_baseline_healthcare_visits_ = nonnegative(baseline_healthcare_visits);
    preview_healthcare_cost_ = nonnegative(healthcare_cost);
    has_preview_policy_baseline_ = true;
}

CitizenPolicyMetrics MunicipalFinanceSystem::preview_citizen_policy(
    std::array<double, IncomeTierCount> healthcare_fees,
    std::array<double, IncomeTierCount> household_supports) const noexcept {
    return calculate_citizen_policy(config_,
        has_preview_policy_baseline_ ? preview_policy_population_ :
            citizen_policy_.population,
        has_preview_policy_baseline_ ? preview_baseline_healthcare_visits_ :
            citizen_policy_.baseline_healthcare_visits,
        has_preview_policy_baseline_ ? preview_healthcare_cost_ :
            expenditure_.operating[static_cast<std::size_t>(OperatingCategory::Healthcare)],
        healthcare_fees, household_supports);
}

double MunicipalFinanceSystem::offered_bond_rate(std::uint32_t term_years) const noexcept {
    if (term_years == 0U || term_years > 50U) return 0.0;
    const auto debt_ratio = outstanding_debt_ / std::max(1.0, metrics_.annualized_revenue);
    const auto term_premium = (static_cast<double>(term_years) - 10.0) * 0.0005;
    const auto credit_premium = credit_.gross_product > 0.0 ?
        (1.0 - credit_.score) * 0.04 : 0.0;
    return std::clamp(config_.base_interest_rate + config_.risk_premium * clamp01(debt_ratio) +
        term_premium + credit_premium, 0.0, 1.0);
}

double MunicipalFinanceSystem::borrowing_capacity(std::uint32_t term_years) const noexcept {
    if (credit_.phase == MunicipalCreditPhase::Default ||
        credit_.phase == MunicipalCreditPhase::Restructuring) return 0.0;
    const auto room = std::max(0.0, debt_ceiling() - outstanding_debt_);
    const auto annual_revenue = std::max(1.0, metrics_.annualized_revenue);
    const auto service_ceiling = annual_revenue * config_.debt_service_revenue_ratio;
    const auto offered_rate = offered_bond_rate(term_years);
    const auto current_interest = bonds_.empty() ? outstanding_debt_ * interest_rate_ :
        std::accumulate(bonds_.begin(), bonds_.end(), 0.0,
            [](double total, const MunicipalBondState& bond) {
                return total + bond.principal * bond.annual_interest_rate;
            });
    if (term_years == 0U || term_years > 50U) return 0.0;
    // Reserve annual principal as well as coupon capacity for a bullet bond.
    // This prevents long/zero-rate loans bypassing the debt-service constraint.
    const auto principal_reserve = std::accumulate(bonds_.begin(), bonds_.end(), 0.0,
        [](double total, const MunicipalBondState& bond) {
            return total + bond.principal / std::max(1U, bond.term_years);
        });
    const auto service_room = std::max(0.0,
        service_ceiling - current_interest - principal_reserve) /
        (offered_rate + 1.0 / term_years);
    return std::max(0.0, std::min({config_.maximum_borrowing_per_period, room, service_room}));
}

void MunicipalFinanceSystem::set_macro_economy(double monthly_gross_product,
    double growth) noexcept {
    credit_.gross_product = std::isfinite(monthly_gross_product) ?
        std::clamp(monthly_gross_product, 0.0, 1.0e15) : 0.0;
    credit_.debt_to_product = outstanding_debt_ /
        std::max(1.0, economy::annualize(credit_.gross_product));
    credit_.growth = std::isfinite(growth) ?
        std::clamp(growth, -0.50, 0.50) : 0.0;
    recompute_hash();
}

bool MunicipalFinanceSystem::begin_restructuring() noexcept {
    if (credit_.phase != MunicipalCreditPhase::Default) return false;
    credit_.phase = MunicipalCreditPhase::Restructuring;
    recompute_hash();
    return true;
}

bool MunicipalFinanceSystem::restructure_debt(double principal_haircut_fraction,
    std::uint32_t extension_years, double land_sale_proceeds) noexcept {
    if (credit_.phase != MunicipalCreditPhase::Default &&
        credit_.phase != MunicipalCreditPhase::Restructuring) return false;
    if (!std::isfinite(principal_haircut_fraction) ||
        principal_haircut_fraction < 0.0 || principal_haircut_fraction > 0.50 ||
        extension_years > 30U || !std::isfinite(land_sale_proceeds) ||
        land_sale_proceeds != 0.0) return false;
    const auto before = outstanding_debt_;
    const auto rescheduled_overdue_principal = overdue_principal();
    const auto periods_per_year = std::max<std::uint64_t>(1U,
        config_.annual_period_ticks / config_.accounting_period_ticks);
    for (auto& bond : bonds_) {
        const auto old_maturity = bond_maturity(bond, periods_per_year);
        const auto maximum_maturity = fiscal_period_ + 50U * periods_per_year;
        const auto extended = old_maturity +
            static_cast<std::uint64_t>(extension_years) * periods_per_year;
        bond.principal *= 1.0 - principal_haircut_fraction;
        bond.maturity_fiscal_period = std::max(fiscal_period_ + 1U,
            std::min(maximum_maturity, extended));
        const auto remaining = bond.maturity_fiscal_period > fiscal_period_ ?
            bond.maturity_fiscal_period - fiscal_period_ : 1U;
        bond.term_years = static_cast<std::uint32_t>(std::clamp<std::uint64_t>(
            (remaining + periods_per_year - 1U) / periods_per_year, 1U, 50U));
        bond.issued_fiscal_period = fiscal_period_;
        bond.annual_interest_rate = std::clamp(
            std::max(bond.annual_interest_rate,
                offered_bond_rate(bond.term_years)) + 0.03, 0.0, 1.0);
    }
    std::erase_if(bonds_, [](const MunicipalBondState& bond) {
        return bond.principal <= 1.0e-9;
    });
    refresh_debt_totals();
    credit_.cumulative_haircut += before - outstanding_debt_;
    metrics_.unfunded_expenditure = std::max(0.0,
        metrics_.unfunded_expenditure - rescheduled_overdue_principal);
    credit_.phase = MunicipalCreditPhase::Recovery;
    credit_.recovery_periods = 0;
    recompute_hash();
    return true;
}

void MunicipalFinanceSystem::add_bond(double principal, std::uint32_t term_years,
    double annual_rate) noexcept {
    if (principal <= 0.0) return;
    const auto periods_per_year = std::max<std::uint64_t>(1U,
        config_.annual_period_ticks / config_.accounting_period_ticks);
    bonds_.push_back({next_bond_id_++, principal, annual_rate, fiscal_period_,
        term_years, fiscal_period_ + static_cast<std::uint64_t>(term_years) * periods_per_year});
    refresh_debt_totals();
}

void MunicipalFinanceSystem::refresh_debt_totals() noexcept {
    outstanding_debt_ = 0.0;
    double annual_interest = 0.0;
    for (const auto& bond : bonds_) {
        outstanding_debt_ += bond.principal;
        annual_interest += bond.principal * bond.annual_interest_rate;
    }
    credit_.debt_to_product = outstanding_debt_ /
        std::max(1.0, economy::annualize(credit_.gross_product));
    interest_rate_ = outstanding_debt_ > 1.0e-9 ? annual_interest / outstanding_debt_ :
        offered_bond_rate(10U);
}

void MunicipalFinanceSystem::reduce_bonds(double amount) noexcept {
    auto remaining = std::max(0.0, amount);
    std::stable_sort(bonds_.begin(), bonds_.end(), [this](const auto& left, const auto& right) {
        const auto periods_per_year = std::max<std::uint64_t>(1U,
            config_.annual_period_ticks / config_.accounting_period_ticks);
        const auto left_maturity = bond_maturity(left, periods_per_year);
        const auto right_maturity = bond_maturity(right, periods_per_year);
        return left_maturity < right_maturity;
    });
    for (auto& bond : bonds_) {
        const auto payment = std::min(bond.principal, remaining);
        bond.principal -= payment;
        remaining -= payment;
        if (remaining <= 1.0e-9) break;
    }
    std::erase_if(bonds_, [](const MunicipalBondState& bond) { return bond.principal <= 1.0e-9; });
    refresh_debt_totals();
}

bool MunicipalFinanceSystem::borrow(double amount) noexcept {
    if (!std::isfinite(amount) || amount <= 0.0) return false;
    const auto accepted = std::min(amount, borrowing_capacity(10U));
    if (accepted <= 0.0) return false;
    add_bond(accepted, 10U, offered_bond_rate(10U));
    cash_balance_ += accepted;
    record_cash_transaction(CashTransactionKind::Borrowing, "Automatic borrowing", accepted);
    recompute_hash();
    return true;
}

bool MunicipalFinanceSystem::repay(double amount) noexcept {
    if (!std::isfinite(amount) || amount <= 0.0 || cash_balance_ <= 0.0) return false;
    const auto accepted = std::min({amount, cash_balance_, outstanding_debt_});
    const auto overdue_payment = std::min(accepted, overdue_principal());
    cash_balance_ -= accepted;
    top_up_infinite_cash();
    reduce_bonds(accepted);
    metrics_.unfunded_expenditure = std::max(0.0,
        metrics_.unfunded_expenditure - overdue_payment);
    record_cash_transaction(CashTransactionKind::DebtRepayment, "Debt repayment", -accepted);
    recompute_hash();
    return accepted > 0.0;
}

bool MunicipalFinanceSystem::issue_bond(double amount, std::uint32_t term_years) noexcept {
    if (!std::isfinite(amount) || amount <= 0.0 || term_years == 0U || term_years > 50U ||
        amount > borrowing_capacity(term_years) + 1.0e-6) return false;
    add_bond(amount, term_years, offered_bond_rate(term_years));
    cash_balance_ += amount;
    record_cash_transaction(CashTransactionKind::Borrowing, "Municipal bond issuance", amount);
    recompute_hash();
    return true;
}

bool MunicipalFinanceSystem::redeem_bond(std::uint64_t bond_id, double amount) noexcept {
    const auto found = std::find_if(bonds_.begin(), bonds_.end(), [bond_id](const auto& bond) {
        return bond.id == bond_id;
    });
    if (found == bonds_.end() || !std::isfinite(amount) || amount <= 0.0 ||
        amount > found->principal + 1.0e-6 || amount > cash_balance_ + 1.0e-6) return false;
    const auto periods_per_year = std::max<std::uint64_t>(1U,
        config_.annual_period_ticks / config_.accounting_period_ticks);
    if (bond_maturity(*found, periods_per_year) <= fiscal_period_)
        metrics_.unfunded_expenditure = std::max(0.0,
            metrics_.unfunded_expenditure - amount);
    found->principal = std::max(0.0, found->principal - amount);
    cash_balance_ -= amount;
    top_up_infinite_cash();
    record_cash_transaction(CashTransactionKind::DebtRepayment, "Early bond redemption", -amount);
    std::erase_if(bonds_, [](const MunicipalBondState& bond) { return bond.principal <= 1.0e-9; });
    refresh_debt_totals();
    recompute_hash();
    return true;
}

bool MunicipalFinanceSystem::refinance_bond(std::uint64_t bond_id,
    std::uint32_t term_years) noexcept {
    if (term_years == 0U || term_years > 50U) return false;
    const auto found = std::find_if(bonds_.begin(), bonds_.end(), [bond_id](const auto& bond) {
        return bond.id == bond_id;
    });
    if (found == bonds_.end()) return false;
    const auto new_rate = offered_bond_rate(term_years);
    if (found->term_years == term_years &&
        std::abs(found->annual_interest_rate - new_rate) <= 1.0e-12) return false;
    const auto old_periods_per_year = std::max<std::uint64_t>(1U,
        config_.annual_period_ticks / config_.accounting_period_ticks);
    if (bond_maturity(*found, old_periods_per_year) <= fiscal_period_)
        metrics_.unfunded_expenditure = std::max(0.0,
            metrics_.unfunded_expenditure - found->principal);
    found->annual_interest_rate = new_rate;
    found->term_years = term_years;
    found->issued_fiscal_period = fiscal_period_;
    const auto periods_per_year = std::max<std::uint64_t>(1U,
        config_.annual_period_ticks / config_.accounting_period_ticks);
    found->maturity_fiscal_period = fiscal_period_ +
        static_cast<std::uint64_t>(term_years) * periods_per_year;
    refresh_debt_totals();
    recompute_hash();
    return true;
}

void MunicipalFinanceSystem::record_cash_transaction(CashTransactionKind kind,
    std::string_view label, double amount) noexcept {
    if (!std::isfinite(amount) || std::abs(amount) <= 1.0e-9) return;
    constexpr std::size_t maximum_transactions = 128U;
    if (current_cash_flow_.transactions.size() >= maximum_transactions)
        current_cash_flow_.transactions.erase(current_cash_flow_.transactions.begin());
    CashTransactionState transaction{};
    transaction.id = next_cash_transaction_id_++;
    if (next_cash_transaction_id_ == 0U) next_cash_transaction_id_ = 1U;
    transaction.kind = kind;
    transaction.label = label.empty() ? "Transaction" : std::string(label);
    transaction.amount = amount;
    current_cash_flow_.transactions.push_back(std::move(transaction));
    switch (kind) {
    case CashTransactionKind::Construction:
        current_cash_flow_.capital_expenditure += std::max(0.0, -amount);
        break;
    case CashTransactionKind::Borrowing:
        current_cash_flow_.borrowing += std::max(0.0, amount);
        break;
    case CashTransactionKind::DebtRepayment:
        current_cash_flow_.debt_repayment += std::max(0.0, -amount);
        break;
    case CashTransactionKind::ReserveTransfer:
        current_cash_flow_.reserve_transfer += amount;
        break;
    case CashTransactionKind::AssetSale:
    case CashTransactionKind::AssetPurchase:
        break;
    }
    current_cash_flow_.closing_cash = cash_balance_;
}

bool MunicipalFinanceSystem::record_capital_expenditure(double amount,
    std::string_view label, bool restoration) noexcept {
    if (construction_frozen_ && !restoration) return false;
    if (!std::isfinite(amount) || amount < 0.0 || amount > cash_balance_ + 1.0e-6)
        return false;
    if (amount <= 1.0e-9) return true;
    cash_balance_ = std::max(0.0, cash_balance_ - amount);
    top_up_infinite_cash();
    pending_capital_expenditure_ = std::min(std::numeric_limits<double>::max() / 4.0, pending_capital_expenditure_ + amount);
    record_cash_transaction(CashTransactionKind::Construction, label, -amount);
    recompute_hash();
    return true;
}

bool MunicipalFinanceSystem::receive_grant(double amount, std::string_view label) noexcept {
    if (!std::isfinite(amount) || amount <= 0.0) return false;
    cash_balance_ = std::min(std::numeric_limits<double>::max() / 4.0, cash_balance_ + amount);
    top_up_infinite_cash();
    record_cash_transaction(CashTransactionKind::AssetSale,
        label.empty() ? "都市開発交付金" : label, amount);
    recompute_hash();
    return true;
}

bool MunicipalFinanceSystem::replay_edit_cash(const MunicipalFinancePersistentState& from,
    const MunicipalFinancePersistentState& to, std::string_view label) {
    if (metrics_.state_hash == from.metrics.state_hash) return restore_persistent_state_preserving_capital_subsidy(to);
    const auto change = to.cash_balance - from.cash_balance;
    if (!std::isfinite(change)) return false;
    if (change < -1.0e-9) return record_capital_expenditure(-change, label);
    if (change <= 1.0e-9) return true;
    cash_balance_ = std::min(std::numeric_limits<double>::max() / 4.0, cash_balance_ + change);
    pending_capital_expenditure_ = std::max(0.0, pending_capital_expenditure_ - change);
    current_cash_flow_.capital_expenditure = std::max(0.0, current_cash_flow_.capital_expenditure - change);
    record_cash_transaction(CashTransactionKind::Construction, label, change);
    recompute_hash();
    return true;
}

bool MunicipalFinanceSystem::purchase_parcel(
    building::ParcelBuildingSystem& parcels,
    building::ParcelReference reference, double price_per_square_metre,
    std::uint64_t tick) {
    if (!parcels.can_purchase_municipal_land(reference)) return false;
    const auto cost = parcels.municipal_land_value(reference,
        price_per_square_metre);
    if (cost <= 0.0 || cost > cash_balance_ + 1.0e-6 ||
        !parcels.purchase_municipal_land(reference, cost, tick)) return false;
    cash_balance_ = std::max(0.0, cash_balance_ - cost);
    top_up_infinite_cash();
    record_cash_transaction(CashTransactionKind::AssetPurchase,
        "Municipal land acquisition", -cost);
    recompute_hash();
    return true;
}

bool MunicipalFinanceSystem::sell_parcel(
    building::ParcelBuildingSystem& parcels,
    building::ParcelReference reference,
    double price_per_square_metre) noexcept {
    if (!parcels.can_sell_municipal_land(reference)) return false;
    const auto proceeds = parcels.municipal_land_value(reference,
        price_per_square_metre);
    if (proceeds <= 0.0 || proceeds > 1.0e12 ||
        cash_balance_ > 1.0e12 - proceeds ||
        credit_.land_sale_proceeds > 1.0e12 - proceeds ||
        !parcels.sell_municipal_land(reference)) return false;
    cash_balance_ += proceeds;
    credit_.land_sale_proceeds += proceeds;
    record_cash_transaction(CashTransactionKind::AssetSale,
        "Municipal land sale", proceeds);
    recompute_hash();
    return true;
}

void MunicipalFinanceSystem::set_rail_cash_flow(double fares, double costs) noexcept {
    rail_fares_ = nonnegative(fares); rail_costs_ = nonnegative(costs);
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
    const auto total_population = std::accumulate(citizen_policy_.population.begin(),
        citizen_policy_.population.end(), std::uint64_t{0});
    const auto baseline_visits_per_resident = citizen_policy_.baseline_healthcare_visits /
        std::max(1.0, static_cast<double>(total_population));
    const auto healthcare_cost = expenditure_.operating[static_cast<std::size_t>(OperatingCategory::Healthcare)];
    const auto unit_cost = healthcare_cost /
        std::max(1.0, citizen_policy_.baseline_healthcare_visits);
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
        for (std::size_t tier = 0U; tier < IncomeTierCount; ++tier) {
            const auto access = citizen_policy_.healthcare_access[tier];
            firm_inputs[i].household_support_per_resident[tier] =
                effective_household_support_per_resident_[tier];
            firm_inputs[i].healthcare_fee_per_resident[tier] = baseline_visits_per_resident *
                access * unit_cost * effective_healthcare_user_fee_rates_[tier] *
                config_.collection_efficiency;
        }
    }
    economy.set_firm_inputs(firm_inputs);
    housing.set_market_inputs(housing_inputs);
    land_use.set_logistics_inputs(land_inputs);
}

FiscalMetrics MunicipalFinanceSystem::tick(std::uint64_t tick_value, const world::ChunkWorld& world, economy::AggregateEconomy& economy,
    land_use::ResidentialHousingSystem& housing, land_use::GeneralizedLandUseSystem& land_use, civic::CivicServiceSystem& civic,
    const transport::RoadNetworkSource& roads) {
    const auto previous = metrics_;
    // Unpaid obligations are not silently forgiven. They are carried into the
    // next monthly posting and paid before the city can report a surplus.
    // Overdue principal remains on its bond and is billed by maturity below.
    // Carry only non-principal arrears into Other, avoiding a second charge.
    const double carried_unpaid_obligations = std::max(0.0,
        nonnegative(previous.unfunded_expenditure) - overdue_principal());
    metrics_ = {};
    metrics_.tick = tick_value;
    if (!config_.enabled || (has_update_tick_ && tick_value <= last_update_tick_) || tick_value % config_.accounting_period_ticks != 0U || world.chunks().size() != tax_bases_.size() ||
        economy.chunk_count() != tax_bases_.size() || housing.chunks().size() != tax_bases_.size() || land_use.chunks().size() != tax_bases_.size()) {
        metrics_ = previous; metrics_.tick = tick_value; metrics_.updated = false; return metrics_;
    }
    const auto start = std::chrono::steady_clock::now();
    advance_policy(tick_value);
    for (std::size_t service = 0; service < effective_civic_funding_.size(); ++service) {
        (void)civic.set_funding_level(static_cast<civic::CivicServiceType>(service), effective_civic_funding_[service]);
    }
    std::uint64_t total_population = 0;
    citizen_policy_ = {};
    for (const auto& chunk : world.chunks()) {
        total_population += chunk.aggregate().population;
        citizen_policy_.population[0] += chunk.aggregate().low_income;
        citizen_policy_.population[1] += chunk.aggregate().middle_income;
        citizen_policy_.population[2] += chunk.aggregate().high_income;
    }
    revenue_ = {};
    expenditure_ = {};
    for (std::size_t i = 0; i < tax_bases_.size(); ++i) {
        auto& base = tax_bases_[i];
        const auto& h = housing.chunks()[i];
        const auto& p = land_use.chunks()[i];
        const auto& e = economy.chunk_at(i);
        const auto delta = regional_tax_deltas_.empty() ? std::array<double,3>{} : regional_tax_deltas_[i];
        auto rates = effective_tax_rates_;
        for (auto& rate : rates) rate = std::clamp(rate + delta[0],0.0,.25);
        const double income_rate = std::clamp(config_.income_tax_rate + delta[1],0.0,.25);
        const double sales_rate = std::clamp(config_.sales_tax_rate + delta[2],0.0,.25);
        const double income_difference = income_rate - config_.income_tax_rate;
        const double sales_difference = sales_rate - config_.sales_tax_rate;
        base.residential = static_cast<double>(h.occupied_units) * (80.0 * h.housing_price_index + 40.0 * h.rent_index);
        base.commercial = nonnegative(p.commercial.occupied_space) * (90.0 * p.commercial.rent_index) + nonnegative(p.commercial.realized_employment) * 35.0;
        base.industrial = nonnegative(p.industrial.occupied_space) * (75.0 * p.industrial.rent_index) + nonnegative(p.industrial.realized_employment) * 28.0;
        base.office = nonnegative(p.office.occupied_space) * (105.0 * p.office.rent_index) + nonnegative(p.office.realized_employment) * 52.0;
        base.income = nonnegative(e.household_income);
        base.sales = nonnegative(e.household_demand) + nonnegative(e.sectors[static_cast<std::size_t>(economy::Sector::Services)].sales);
        base.total = base.residential + base.commercial + base.industrial + base.office + base.income + base.sales;
        const auto capacity = std::max(1.0, static_cast<double>(world.chunks()[i].aggregate().population) * 100.0 + base.residential);
        // Preserve the normal/default calibration while actually applying the
        // configured tax tolerance (Easy/Hard adjust this scale). Apply once,
        // before smoothing, so every downstream market sees the same burden.
        const double burden_factor = 12.0 * config_.tax_burden_scale / 0.08;
        base.residential_burden += (std::clamp((rates[0] / 12.0 * base.residential + income_difference * base.income + sales_difference * nonnegative(e.household_demand)) / capacity * burden_factor, 0.0, 1.0) - base.residential_burden) * config_.burden_smoothing;
        base.commercial_burden += (std::clamp((rates[1] / 12.0 * base.commercial + sales_difference * nonnegative(e.sectors[static_cast<std::size_t>(economy::Sector::Services)].sales)) / std::max(1.0, base.commercial + base.income) * burden_factor, 0.0, 1.0) - base.commercial_burden) * config_.burden_smoothing;
        base.industrial_burden += (std::clamp(rates[2] / 12.0 * base.industrial / std::max(1.0, base.industrial + base.income) * burden_factor, 0.0, 1.0) - base.industrial_burden) * config_.burden_smoothing;
        base.office_burden += (std::clamp(rates[3] / 12.0 * base.office / std::max(1.0, base.office + base.income) * burden_factor, 0.0, 1.0) - base.office_burden) * config_.burden_smoothing;
        const auto rate_factor = [&](double rate) { return config_.collection_efficiency * std::max(0.10, 1.0 - config_.high_rate_base_decay * std::pow(rate / 0.20, 1.4)); };
        revenue_.categories[0] += rates[0] / 12.0 * base.residential * rate_factor(rates[0]);
        revenue_.categories[1] += rates[1] / 12.0 * base.commercial * rate_factor(rates[1]);
        revenue_.categories[2] += rates[2] / 12.0 * base.industrial * rate_factor(rates[2]);
        revenue_.categories[6] += rates[3] / 12.0 * base.office * rate_factor(rates[3]);
        revenue_.categories[3] += income_rate * base.income * rate_factor(income_rate);
        revenue_.categories[4] += sales_rate * base.sales * rate_factor(sales_rate);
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
    LocalAllocationInput allocation_input{};
    for (const auto& facility : civic.facilities()) {
        const auto service = static_cast<std::size_t>(facility.service);
        constexpr std::array operating_category_by_civic_service{
            OperatingCategory::Fire, OperatingCategory::Police,
            OperatingCategory::Healthcare, OperatingCategory::Education};
        if (service < operating_category_by_civic_service.size() && facility.enabled) {
            if (local_allocation_enabled_ && local_allocation_mode_ == StandardNeedMode::Holdings) allocation_input.civic_capacity[service] += facility.capacity;
            const auto category = static_cast<std::size_t>(
                operating_category_by_civic_service[service]);
            expenditure_.operating[category] += facility.capacity *
                config_.civic_cost_per_capacity[service] *
                effective_civic_funding_[service];
        }
    }
    const auto healthcare_index = static_cast<std::size_t>(civic::CivicServiceType::Healthcare);
    const auto& healthcare = civic.services()[healthcare_index];
    const auto baseline_visits = nonnegative(healthcare.total_delivered);
    const auto healthcare_cost = expenditure_.operating[static_cast<std::size_t>(OperatingCategory::Healthcare)];
    set_citizen_policy_preview_baseline(citizen_policy_.population,
        baseline_visits, healthcare_cost);
    citizen_policy_ = calculate_citizen_policy(config_, citizen_policy_.population,
        baseline_visits, healthcare_cost, effective_healthcare_user_fee_rates_,
        effective_household_support_per_resident_);
    revenue_.categories[5] = 0.01 * (revenue_.categories[0] + revenue_.categories[1] + revenue_.categories[2] + revenue_.categories[6]) +
        citizen_policy_.healthcare_fee_revenue + rail_fares_;
    expenditure_.operating[static_cast<std::size_t>(OperatingCategory::Other)] += citizen_policy_.household_support_expense;
    expenditure_.operating[static_cast<std::size_t>(OperatingCategory::Roads)] = roads.segments().size() * config_.road_maintenance_per_segment;
    for (const auto& segment : roads.segments()) {
        expenditure_.operating[static_cast<std::size_t>(OperatingCategory::Roads)] += nonnegative(segment.capacity) * config_.road_maintenance_per_capacity;
        if (local_allocation_enabled_ && local_allocation_mode_ == StandardNeedMode::Holdings) allocation_input.road_capacity += nonnegative(segment.capacity);
    }
    // Unbuilt map area is not municipal infrastructure. Physical pipes and
    // facilities have their own explicit operating cost below.
    std::size_t developed_chunks = 0;
    for (std::size_t i = 0; i < tax_bases_.size(); ++i) {
        const auto& land = land_use.chunks()[i];
        if (world.chunks()[i].aggregate().population > 0 || housing.chunks()[i].residential_capacity > 0 ||
            land.commercial.floor_space > 0 || land.industrial.floor_space > 0 || land.office.floor_space > 0)
            ++developed_chunks;
    }
    local_allocation_metrics_ = {};
    if (local_allocation_enabled_) {
        allocation_input.population = static_cast<double>(total_population);
        allocation_input.tax_bases = tax_bases_;
        if (local_allocation_mode_ == StandardNeedMode::Holdings) {
            allocation_input.road_segment_count = static_cast<double>(roads.segments().size());
            allocation_input.developed_chunk_count = static_cast<double>(developed_chunks);
        }
        LocalAllocationConfig allocation_config{};
        allocation_config.standard_need_mode = local_allocation_mode_;
        const auto allocation = calculate_local_allocation(allocation_input, allocation_config);
        local_allocation_metrics_ = {allocation.allocation, allocation.standard_expenditure.total,
            allocation.standard_revenue_counted};
        revenue_.categories[static_cast<std::size_t>(RevenueCategory::LocalAllocationTax)] += allocation.allocation;
    }
    for (const auto value : revenue_.categories) revenue_.total += value;
    expenditure_.operating[static_cast<std::size_t>(OperatingCategory::Utilities)] = developed_chunks * config_.utility_cost_per_chunk +
        static_cast<double>(total_population) * config_.utility_cost_per_person + utility_operating_cost_;
    expenditure_.operating[static_cast<std::size_t>(OperatingCategory::Other)] +=
        config_.other_operating_cost + carried_unpaid_obligations + rail_costs_;
    for (const auto value : expenditure_.operating) expenditure_.operating_total += value;
    expenditure_.capital_total = pending_capital_expenditure_;
    pending_capital_expenditure_ = 0.0;
    metrics_.annualized_revenue = economy::annualize(revenue_.total);
    refresh_debt_totals();
    const auto periods_per_year = std::max<std::uint64_t>(1U,
        config_.annual_period_ticks / config_.accounting_period_ticks);
    const auto posting_period = fiscal_period_ + 1U;
    const auto matured_principal = std::accumulate(bonds_.begin(), bonds_.end(), 0.0,
        [posting_period, periods_per_year](double total, const MunicipalBondState& bond) {
            const auto maturity = bond_maturity(bond, periods_per_year);
            return total + (maturity <= posting_period ? bond.principal : 0.0);
        });
    const auto annual_interest = std::accumulate(bonds_.begin(), bonds_.end(), 0.0,
        [](double total, const MunicipalBondState& bond) {
            return total + bond.principal * bond.annual_interest_rate;
        });
    expenditure_.interest = economy::monthly_from_annual(annual_interest);
    // Voluntary amortization uses surplus after coupon, never unpaid principal.
    const auto scheduled_principal = std::max(0.0,
        revenue_.total - expenditure_.operating_total - expenditure_.interest) *
        config_.principal_repayment_rate;
    expenditure_.principal_repayment = std::min(outstanding_debt_,
        std::max(matured_principal, scheduled_principal));
    expenditure_.debt_service = expenditure_.interest + expenditure_.principal_repayment;
    // Construction is paid at placement time. The monthly budget contains
    // recurring operations and scheduled debt service only.
    expenditure_.total = expenditure_.operating_total + expenditure_.debt_service;
    fiscal_surplus_deficit_ = revenue_.total - expenditure_.total;
    current_cash_flow_.recurring_revenue = revenue_.total;
    current_cash_flow_.operating_expenditure = expenditure_.operating_total;
    current_cash_flow_.debt_service = expenditure_.debt_service;
    cash_balance_ += fiscal_surplus_deficit_;
    top_up_infinite_cash();
    if (cash_balance_ < 0.0 && reserve_balance_ > 0.0) {
        const auto transfer = std::min(reserve_balance_, -cash_balance_);
        reserve_balance_ -= transfer;
        cash_balance_ += transfer;
        record_cash_transaction(CashTransactionKind::ReserveTransfer,
            "Reserve withdrawal", transfer);
    }
    metrics_.annualized_operating_expenditure = economy::annualize(expenditure_.operating_total);
    metrics_.annualized_capital_expenditure = economy::annualize(expenditure_.capital_total);
    if (cash_balance_ < 0.0) { const auto need = -cash_balance_; const auto before = outstanding_debt_; (void)borrow(need); metrics_.new_borrowing = outstanding_debt_ - before; cash_balance_ = std::max(0.0, cash_balance_); metrics_.unfunded_expenditure = need - metrics_.new_borrowing; }
    // Pay operating obligations, then coupon, then principal. Shortfalls do not
    // redeem bonds or create artificial borrowing headroom. Principal is retried
    // via its original maturity, retaining its contractual interest rate.
    const auto unpaid_principal = std::min(expenditure_.principal_repayment,
        metrics_.unfunded_expenditure);
    const auto unpaid_interest = std::min(expenditure_.interest,
        std::max(0.0, metrics_.unfunded_expenditure - unpaid_principal));
    const auto unpaid_operating = std::max(0.0,
        metrics_.unfunded_expenditure - unpaid_principal - unpaid_interest);
    reduce_bonds(expenditure_.principal_repayment - unpaid_principal);
    // Budget totals are obligations due; the cash ledger records payments made.
    current_cash_flow_.operating_expenditure -= unpaid_operating;
    current_cash_flow_.debt_service -= unpaid_principal + unpaid_interest;
    if (fiscal_surplus_deficit_ > 0.0 && reserve_balance_ < config_.reserve_target) {
        const auto transfer = std::min(fiscal_surplus_deficit_ * config_.reserve_allocation_rate,
            config_.reserve_target - reserve_balance_);
        reserve_balance_ += transfer;
        cash_balance_ = std::max(0.0, cash_balance_ - transfer);
        top_up_infinite_cash();
        record_cash_transaction(CashTransactionKind::ReserveTransfer,
            "Reserve allocation", -transfer);
    }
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
    update_credit();
    current_cash_flow_.fiscal_period = fiscal_period_;
    current_cash_flow_.closing_cash = cash_balance_;
    previous_cash_flow_ = std::move(current_cash_flow_);
    current_cash_flow_ = {};
    current_cash_flow_.fiscal_period = fiscal_period_ + 1U;
    current_cash_flow_.opening_cash = cash_balance_;
    current_cash_flow_.closing_cash = cash_balance_;
    metrics_.updated = true; metrics_.stable = validate_invariants(); metrics_.chunks_processed = tax_bases_.size(); metrics_.update_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    apply_feedback(economy, housing, land_use);
    last_update_tick_ = tick_value; has_update_tick_ = true; recompute_hash();
    return metrics_;
}

void MunicipalFinanceSystem::top_up_infinite_cash() noexcept {
    if (!infinite_funds_ || cash_balance_ >= infinite_cash_level) return;
    cash_balance_ = infinite_cash_level;
    current_cash_flow_.closing_cash = cash_balance_;
}

void MunicipalFinanceSystem::set_infinite_funds(bool enabled) noexcept {
    if (infinite_funds_ == enabled) return;
    infinite_funds_ = enabled;
    if (!enabled) return;
    top_up_infinite_cash();
    construction_frozen_ = false;
    recompute_hash();
}

void MunicipalFinanceSystem::set_construction_frozen(bool frozen) noexcept {
    if (construction_frozen_ == frozen) return;
    construction_frozen_ = frozen;
    recompute_hash();
}

void MunicipalFinanceSystem::update_credit() noexcept {
    const auto periods_per_year = std::max<std::uint64_t>(1U,
        config_.annual_period_ticks / config_.accounting_period_ticks);
    credit_.maturity_due_next_year = 0.0;
    for (const auto& bond : bonds_) {
        const auto maturity = bond_maturity(bond, periods_per_year);
        if (maturity <= fiscal_period_ + periods_per_year)
            credit_.maturity_due_next_year += bond.principal;
    }
    credit_.annual_refinancing_need = std::max(0.0,
        credit_.maturity_due_next_year - cash_balance_ - reserve_balance_);
    credit_.debt_to_product = outstanding_debt_ /
        std::max(1.0, economy::annualize(credit_.gross_product));
    const auto coverage = metrics_.annualized_revenue /
        std::max(1.0, metrics_.annualized_operating_expenditure +
            outstanding_debt_ * interest_rate_);
    const auto target = std::clamp(0.55 + 0.12 * credit_.growth +
        0.12 * (coverage - 1.0) - 0.25 * credit_.debt_to_product -
        0.12 * (credit_.annual_refinancing_need /
            std::max(1.0, metrics_.annualized_revenue)) +
        0.08 * std::min<std::uint32_t>(credit_.on_time_periods, 24U) / 24.0,
        0.0, 1.0);
    credit_.score = std::clamp(credit_.score * 0.8 + target * 0.2,
        0.0, 1.0);
    if (credit_.phase != MunicipalCreditPhase::Restructuring &&
        (metrics_.unfunded_expenditure > 1.0e-6 ||
        (credit_.phase != MunicipalCreditPhase::Recovery &&
         credit_.annual_refinancing_need > borrowing_capacity(10U) + 1.0e-6 &&
         credit_.maturity_due_next_year > 0.0))) {
        credit_.phase = MunicipalCreditPhase::Default;
        credit_.on_time_periods = 0;
        credit_.recovery_periods = 0;
    } else if (credit_.phase == MunicipalCreditPhase::Recovery) {
        ++credit_.recovery_periods;
        if (credit_.recovery_periods >= 24U && credit_.score >= 0.45)
            credit_.phase = MunicipalCreditPhase::Normal;
    } else if (credit_.phase != MunicipalCreditPhase::Default &&
        credit_.phase != MunicipalCreditPhase::Restructuring) {
        credit_.on_time_periods = std::min<std::uint32_t>(
            credit_.on_time_periods + 1U, 1'000U);
        credit_.phase = credit_.score < 0.35 ?
            MunicipalCreditPhase::Watch : MunicipalCreditPhase::Normal;
    }
}

void MunicipalFinanceSystem::recompute_hash() noexcept {
    std::uint64_t hash = config_.seed;
    // These policies live outside tax_rates_ but must invalidate the exact
    // snapshot shortcut used by construction undo/redo just like property tax.
    hash = mix(hash, bits(config_.income_tax_rate));
    hash = mix(hash, bits(config_.sales_tax_rate));
    for (const auto& base : tax_bases_) for (const auto value : {base.residential, base.commercial, base.industrial, base.office, base.income, base.sales, base.total, base.residential_burden, base.commercial_burden, base.industrial_burden, base.office_burden}) hash = mix(hash, bits(value));
    for (const auto value : revenue_.categories) hash = mix(hash, bits(value));
    for (const auto value : expenditure_.operating) hash = mix(hash, bits(value));
    for (const auto value : {cash_balance_, reserve_balance_, outstanding_debt_, interest_rate_, fiscal_surplus_deficit_, fiscal_stress_index_, pending_capital_expenditure_, utility_operating_cost_}) hash = mix(hash, bits(value));
    for (const auto value : tax_rates_) hash = mix(hash, bits(value)); for (const auto value : civic_funding_) hash = mix(hash, bits(value));
    for (const auto value : effective_tax_rates_) hash = mix(hash, bits(value));
    for (const auto value : effective_civic_funding_) hash = mix(hash, bits(value));
    for (const auto value : smoothed_tax_burden_) hash = mix(hash, bits(value));
    for (const auto value : healthcare_user_fee_rates_) hash = mix(hash, bits(value));
    for (const auto value : household_support_per_resident_) hash = mix(hash, bits(value));
    for (const auto value : effective_healthcare_user_fee_rates_) hash = mix(hash, bits(value));
    for (const auto value : effective_household_support_per_resident_) hash = mix(hash, bits(value));
    for (const auto value : citizen_policy_.healthcare_access) hash = mix(hash, bits(value));
    for (const auto value : citizen_policy_.healthcare_visits) hash = mix(hash, bits(value));
    for (const auto value : citizen_policy_.healthcare_avoided_visits) hash = mix(hash, bits(value));
    for (const auto value : citizen_policy_.population) hash = mix(hash, value);
    for (const auto value : {citizen_policy_.baseline_healthcare_visits, citizen_policy_.realized_healthcare_visits,
        citizen_policy_.healthcare_fee_revenue, citizen_policy_.household_support_expense, citizen_policy_.net_revenue}) hash = mix(hash, bits(value));
    for (const auto& bond : bonds_) {
        hash = mix(hash, bond.id);
        hash = mix(hash, bits(bond.principal));
        hash = mix(hash, bits(bond.annual_interest_rate));
        hash = mix(hash, bond.issued_fiscal_period);
        hash = mix(hash, bond.term_years);
        hash = mix(hash, bond.maturity_fiscal_period);
    }
    hash = mix(hash, next_bond_id_);
    const auto hash_cash_flow = [&](const MonthlyCashFlowState& flow) {
        hash = mix(hash, flow.fiscal_period);
        for (const auto value : {flow.opening_cash, flow.closing_cash,
            flow.recurring_revenue, flow.operating_expenditure, flow.debt_service,
            flow.capital_expenditure, flow.borrowing, flow.debt_repayment,
            flow.reserve_transfer}) hash = mix(hash, bits(value));
        for (const auto& transaction : flow.transactions) {
            hash = mix(hash, transaction.id);
            hash = mix(hash, static_cast<std::uint8_t>(transaction.kind));
            for (const auto byte : transaction.label)
                hash = mix(hash, static_cast<unsigned char>(byte));
            hash = mix(hash, bits(transaction.amount));
        }
    };
    hash_cash_flow(current_cash_flow_);
    hash_cash_flow(previous_cash_flow_);
    hash = mix(hash, next_cash_transaction_id_);
    for (const auto value : {credit_.gross_product, credit_.growth, credit_.score,
        credit_.debt_to_product, credit_.maturity_due_next_year,
        credit_.annual_refinancing_need, credit_.cumulative_haircut,
        credit_.land_sale_proceeds}) hash = mix(hash, bits(value));
    hash = mix(hash, credit_.on_time_periods);
    hash = mix(hash, credit_.recovery_periods);
    hash = mix(hash, static_cast<std::uint8_t>(credit_.phase));
    hash = mix(hash, construction_frozen_ ? 1U : 0U);
    hash = mix(hash, fiscal_period_); hash = mix(hash, fiscal_year_); hash = mix(hash, last_update_tick_);
    hash = mix(hash, policy_period_); hash = mix(hash, has_policy_period_ ? 1U : 0U); metrics_.state_hash = hash;
}

bool MunicipalFinanceSystem::validate_invariants() const noexcept {
    for (const auto value : {credit_.gross_product, credit_.growth, credit_.score,
        credit_.debt_to_product, credit_.maturity_due_next_year,
        credit_.annual_refinancing_need, credit_.cumulative_haircut,
        credit_.land_sale_proceeds}) if (!std::isfinite(value)) return false;
    if (credit_.gross_product < 0.0 || credit_.growth < -0.50 ||
        credit_.growth > 0.50 || credit_.score < 0.0 || credit_.score > 1.0 ||
        credit_.debt_to_product < 0.0 || credit_.maturity_due_next_year < 0.0 ||
        credit_.annual_refinancing_need < 0.0 || credit_.cumulative_haircut < 0.0 ||
        credit_.land_sale_proceeds < 0.0 ||
        static_cast<std::uint8_t>(credit_.phase) >
            static_cast<std::uint8_t>(MunicipalCreditPhase::Recovery)) return false;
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
    for (const auto elasticity : config_.healthcare_fee_elasticity) if (!std::isfinite(elasticity) || elasticity < 0.0 || elasticity > 2.0) return false;
    for (const auto rate : healthcare_user_fee_rates_) if (!std::isfinite(rate) || rate < 0.0 || rate > 2.0) return false;
    for (const auto rate : effective_healthcare_user_fee_rates_) if (!std::isfinite(rate) || rate < 0.0 || rate > 2.0) return false;
    for (const auto amount : household_support_per_resident_) if (!std::isfinite(amount) || amount < 0.0 || amount > 500.0) return false;
    for (const auto amount : effective_household_support_per_resident_) if (!std::isfinite(amount) || amount < 0.0 || amount > 500.0) return false;
    for (const auto value : citizen_policy_.healthcare_access) if (!std::isfinite(value) || value < 0.0 || value > 1.0) return false;
    for (const auto value : citizen_policy_.healthcare_visits) if (!std::isfinite(value) || value < 0.0) return false;
    for (const auto value : citizen_policy_.healthcare_avoided_visits) if (!std::isfinite(value) || value < 0.0) return false;
    for (const auto value : {citizen_policy_.baseline_healthcare_visits,
        citizen_policy_.realized_healthcare_visits, citizen_policy_.healthcare_fee_revenue,
        citizen_policy_.household_support_expense})
        if (!std::isfinite(value) || value < 0.0) return false;
    if (!std::isfinite(citizen_policy_.net_revenue) ||
        citizen_policy_.realized_healthcare_visits > citizen_policy_.baseline_healthcare_visits + 1.0e-6)
        return false;
    for (const auto value : {cash_balance_, reserve_balance_, outstanding_debt_, interest_rate_, fiscal_stress_index_, pending_capital_expenditure_, utility_operating_cost_}) if (!std::isfinite(value) || value < 0.0) return false;
    double bond_principal = 0.0;
    std::uint64_t greatest_bond_id = 0U;
    std::unordered_set<std::uint64_t> bond_ids;
    for (const auto& bond : bonds_) {
        if (bond.id == 0U || !bond_ids.insert(bond.id).second || !std::isfinite(bond.principal) ||
            bond.principal <= 0.0 || !std::isfinite(bond.annual_interest_rate) ||
            bond.annual_interest_rate < 0.0 || bond.annual_interest_rate > 1.0 ||
            bond.term_years == 0U || bond.term_years > 50U ||
            (bond.maturity_fiscal_period != 0U &&
                bond.maturity_fiscal_period <= bond.issued_fiscal_period)) return false;
        greatest_bond_id = std::max(greatest_bond_id, bond.id);
        bond_principal += bond.principal;
    }
    if (next_bond_id_ == 0U || next_bond_id_ <= greatest_bond_id ||
        std::abs(bond_principal - outstanding_debt_) >
            1.0e-6 * std::max(1.0, outstanding_debt_)) return false;
    const auto valid_cash_flow = [](const MonthlyCashFlowState& flow) {
        if (flow.transactions.size() > 128U) return false;
        for (const auto value : {flow.opening_cash, flow.closing_cash,
            flow.recurring_revenue, flow.operating_expenditure, flow.debt_service,
            flow.capital_expenditure, flow.borrowing, flow.debt_repayment})
            if (!std::isfinite(value) || value < 0.0) return false;
        if (!std::isfinite(flow.reserve_transfer)) return false;
        std::unordered_set<std::uint64_t> ids;
        for (const auto& transaction : flow.transactions) {
            if (transaction.id == 0U || !ids.insert(transaction.id).second ||
                transaction.label.size() > 256U || !std::isfinite(transaction.amount) ||
                static_cast<std::uint8_t>(transaction.kind) >
                    static_cast<std::uint8_t>(CashTransactionKind::AssetPurchase)) return false;
        }
        return true;
    };
    if (next_cash_transaction_id_ == 0U || !valid_cash_flow(current_cash_flow_) ||
        !valid_cash_flow(previous_cash_flow_) ||
        std::abs(current_cash_flow_.closing_cash - cash_balance_) >
            1.0e-6 * std::max(1.0, cash_balance_)) return false;
    return std::isfinite(fiscal_surplus_deficit_) && std::isfinite(revenue_.total) && revenue_.total >= 0.0 && std::isfinite(expenditure_.total) && expenditure_.total >= 0.0;
}

MunicipalFinancePersistentState MunicipalFinanceSystem::capture_persistent_state() const {
    auto m = metrics_; m.update_ms = 0.0;
    auto state = MunicipalFinancePersistentState{config_, tax_bases_, revenue_, expenditure_, m, cash_balance_, reserve_balance_, outstanding_debt_, interest_rate_, fiscal_surplus_deficit_, fiscal_stress_index_, pending_capital_expenditure_, tax_rates_, civic_funding_, smoothed_tax_burden_, fiscal_period_, fiscal_year_, last_update_tick_, has_update_tick_, utility_operating_cost_, effective_tax_rates_, effective_civic_funding_, policy_period_, has_policy_period_, bonds_, next_bond_id_, healthcare_user_fee_rates_, household_support_per_resident_, effective_healthcare_user_fee_rates_, effective_household_support_per_resident_, citizen_policy_, current_cash_flow_, previous_cash_flow_, next_cash_transaction_id_};
    state.credit = credit_;
    state.construction_frozen = construction_frozen_;
    state.local_allocation_enabled = local_allocation_enabled_;
    state.capital_subsidy_enabled = capital_subsidy_enabled_;
    return state;
}

bool MunicipalFinanceSystem::restore_persistent_state_preserving_capital_subsidy(
    const MunicipalFinancePersistentState& state, std::string* error) {
    const auto enabled = capital_subsidy_enabled_;
    const auto metrics = facility_subsidy_metrics_;
    const bool restored = restore_persistent_state(state, error);
    set_capital_subsidy_enabled(enabled);
    facility_subsidy_metrics_ = metrics;
    return restored;
}

bool MunicipalFinanceSystem::restore_persistent_state(const MunicipalFinancePersistentState& state, std::string* error) {
    const auto fail = [error](const char* message) { if (error) *error = message; return false; };
    regional_tax_deltas_.clear();
    capital_subsidy_enabled_ = state.capital_subsidy_enabled;
    facility_subsidy_metrics_ = {};
    local_allocation_enabled_ = state.local_allocation_enabled;
    local_allocation_mode_ = StandardNeedMode::Population;
    local_allocation_metrics_ = {};
    config_ = state.config;
    config_.local_allocation_enabled = local_allocation_enabled_;
    config_.capital_subsidy_enabled = capital_subsidy_enabled_;
    tax_bases_ = state.tax_bases; revenue_ = state.revenue; expenditure_ = state.expenditure; metrics_ = state.metrics;
    cash_balance_ = state.cash_balance; reserve_balance_ = state.reserve_balance; outstanding_debt_ = state.outstanding_debt; interest_rate_ = state.interest_rate; fiscal_surplus_deficit_ = state.fiscal_surplus_deficit; fiscal_stress_index_ = state.fiscal_stress_index; pending_capital_expenditure_ = state.pending_capital_expenditure; tax_rates_ = state.tax_rates; civic_funding_ = state.civic_funding; effective_tax_rates_ = state.effective_tax_rates; effective_civic_funding_ = state.effective_civic_funding; smoothed_tax_burden_ = state.smoothed_tax_burden; fiscal_period_ = state.fiscal_period; fiscal_year_ = state.fiscal_year; last_update_tick_ = state.last_update_tick; has_update_tick_ = state.has_update_tick; utility_operating_cost_ = state.utility_operating_cost; policy_period_ = state.policy_period; has_policy_period_ = state.has_policy_period; bonds_ = state.bonds; next_bond_id_ = state.next_bond_id; healthcare_user_fee_rates_ = state.healthcare_user_fee_rates; household_support_per_resident_ = state.household_support_per_resident; effective_healthcare_user_fee_rates_ = state.effective_healthcare_user_fee_rates; effective_household_support_per_resident_ = state.effective_household_support_per_resident; citizen_policy_ = state.citizen_policy; current_cash_flow_ = state.current_cash_flow; previous_cash_flow_ = state.previous_cash_flow; next_cash_transaction_id_ = state.next_cash_transaction_id;
    if (config_.accounting_period_ticks == 0U || config_.accounting_period_ticks >
        std::numeric_limits<std::uint32_t>::max() / economy::city_months_per_year)
        return fail("invalid finance city-month tick period");
    config_.annual_period_ticks = config_.accounting_period_ticks * economy::city_months_per_year;
    credit_ = state.credit;
    // Migrate the derived ratio in old saves without rescaling their GDP or stocks.
    credit_.debt_to_product = outstanding_debt_ /
        std::max(1.0, economy::annualize(credit_.gross_product));
    construction_frozen_ = state.construction_frozen;
    has_preview_policy_baseline_ = false;
    preview_policy_population_ = {};
    preview_baseline_healthcare_visits_ = 0.0;
    preview_healthcare_cost_ = 0.0;
    if (current_cash_flow_.fiscal_period == 0U) {
        current_cash_flow_.fiscal_period = fiscal_period_ + 1U;
        current_cash_flow_.opening_cash = cash_balance_;
        current_cash_flow_.closing_cash = cash_balance_;
    }
    if (bonds_.empty() && outstanding_debt_ > 0.0) {
        bonds_.push_back({1U, outstanding_debt_, interest_rate_, fiscal_period_, 10U});
        next_bond_id_ = 2U;
    }
    if (!validate_invariants()) return fail("finance invariant failure");
    recompute_hash();
    return true;
}

} // namespace metroplex::finance
