#pragma once

#include "engine/civic/civic_services.h"
#include "engine/economy/aggregate_economy.h"
#include "engine/land_use/generalized_land_use.h"
#include "engine/land_use/residential_housing.h"
#include "engine/transport/road_network_source.h"
#include "engine/world/chunk_world.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace metroplex::finance {

enum class RevenueCategory : std::uint8_t { ResidentialProperty = 0, CommercialProperty = 1, IndustrialProperty = 2, Income = 3, Sales = 4, Other = 5, OfficeProperty = 6 };
enum class OperatingCategory : std::uint8_t { Education = 0, Healthcare = 1, Police = 2, Fire = 3, Roads = 4, Utilities = 5, Other = 6 };
inline constexpr std::size_t RevenueCategoryCount = 7;
inline constexpr std::size_t OperatingCategoryCount = 7;

struct MunicipalFinanceConfig {
    bool enabled = true;
    std::uint32_t accounting_period_ticks = 8;
    std::uint32_t annual_period_ticks = 96;
    std::array<double, 4> tax_rates{0.010, 0.012, 0.010, 0.011};
    double income_tax_rate = 0.006;
    double sales_tax_rate = 0.004;
    double collection_efficiency = 0.94;
    double high_rate_base_decay = 0.55;
    double burden_smoothing = 0.20;
    std::array<double, 4> civic_funding{1.0, 1.0, 1.0, 1.0};
    std::array<double, 4> civic_cost_per_capacity{0.70, 0.85, 0.55, 0.60};
    double road_maintenance_per_segment = 3.0;
    double road_maintenance_per_capacity = 0.015;
    double utility_cost_per_chunk = 18.0;
    double utility_cost_per_person = 0.015;
    double other_operating_cost = 20.0;
    // Cost of corridor::road_construction_reference_length_metres. The
    // persisted numeric slot is retained for save compatibility.
    double capital_cost_per_road_reference_length = 220.0;
    double capital_cost_per_civic_capacity = 2.0;
    double reserve_target = 5000.0;
    double reserve_allocation_rate = 0.10;
    double initial_cash = 10000.0;
    double initial_reserve = 5000.0;
    double initial_debt = 0.0;
    double base_interest_rate = 0.035;
    double risk_premium = 0.035;
    double debt_ceiling_revenue_ratio = 2.5;
    double debt_service_revenue_ratio = 0.35;
    double maximum_borrowing_per_period = 100000.0;
    double principal_repayment_rate = 0.04;
    double fiscal_stress_smoothing = 0.20;
    double tax_feedback_smoothing = 0.15;
    double tax_burden_scale = 0.08;
    // Player policy is adopted immediately, but households, firms and public
    // services react over city months rather than in the command frame.
    std::uint32_t policy_period_ticks = 2'400;
    double policy_response_rate = 0.50;
    std::uint64_t government_id = 1;
    std::uint64_t seed = 0xF15CA1ULL;
};

struct FiscalTaxBaseState {
    double residential = 0.0;
    double commercial = 0.0;
    double industrial = 0.0;
    double office = 0.0;
    double income = 0.0;
    double sales = 0.0;
    double total = 0.0;
    double residential_burden = 0.0;
    double commercial_burden = 0.0;
    double industrial_burden = 0.0;
    double office_burden = 0.0;
};

struct FiscalRevenueState { std::array<double, RevenueCategoryCount> categories{}; double total = 0.0; };
struct FiscalExpenditureState {
    std::array<double, OperatingCategoryCount> operating{};
    double operating_total = 0.0;
    double capital_total = 0.0;
    double interest = 0.0;
    double principal_repayment = 0.0;
    double debt_service = 0.0;
    double total = 0.0;
};

struct FiscalMetrics {
    bool updated = false;
    bool stable = true;
    std::uint64_t tick = 0;
    std::uint64_t fiscal_period = 0;
    std::uint64_t fiscal_year = 0;
    std::uint64_t chunks_processed = 0;
    double annualized_revenue = 0.0;
    double annualized_operating_expenditure = 0.0;
    double annualized_capital_expenditure = 0.0;
    double revenue_per_capita = 0.0;
    double expenditure_per_capita = 0.0;
    double debt_per_capita = 0.0;
    double operating_balance = 0.0;
    double total_balance = 0.0;
    double debt_to_revenue_ratio = 0.0;
    double debt_service_to_revenue_ratio = 0.0;
    double reserve_ratio = 0.0;
    double fiscal_stress_index = 0.0;
    double unfunded_expenditure = 0.0;
    double new_borrowing = 0.0;
    double construction_capital_spending = 0.0;
    double maintenance_cost = 0.0;
    double update_ms = 0.0;
    std::uint64_t state_hash = 0;
};

struct MunicipalFinancePersistentState {
    MunicipalFinanceConfig config{};
    std::vector<FiscalTaxBaseState> tax_bases;
    FiscalRevenueState revenue{};
    FiscalExpenditureState expenditure{};
    FiscalMetrics metrics{};
    double cash_balance = 0.0;
    double reserve_balance = 0.0;
    double outstanding_debt = 0.0;
    double interest_rate = 0.0;
    double fiscal_surplus_deficit = 0.0;
    double fiscal_stress_index = 0.0;
    double pending_capital_expenditure = 0.0;
    std::array<double, 4> tax_rates{};
    std::array<double, 4> civic_funding{};
    std::array<double, 4> smoothed_tax_burden{};
    std::uint64_t fiscal_period = 0;
    std::uint64_t fiscal_year = 0;
    std::uint64_t last_update_tick = 0;
    bool has_update_tick = false;
    double utility_operating_cost = 0.0;
    std::array<double, 4> effective_tax_rates{};
    std::array<double, 4> effective_civic_funding{};
    std::uint64_t policy_period = 0;
    bool has_policy_period = false;
};

class MunicipalFinanceSystem {
public:
    MunicipalFinanceSystem(std::size_t chunk_count, MunicipalFinanceConfig config = {});

    [[nodiscard]] const MunicipalFinanceConfig& config() const noexcept { return config_; }
    [[nodiscard]] std::span<const FiscalTaxBaseState> tax_bases() const noexcept { return tax_bases_; }
    [[nodiscard]] const FiscalRevenueState& revenue() const noexcept { return revenue_; }
    [[nodiscard]] const FiscalExpenditureState& expenditure() const noexcept { return expenditure_; }
    [[nodiscard]] const FiscalMetrics& metrics() const noexcept { return metrics_; }
    [[nodiscard]] double cash_balance() const noexcept { return cash_balance_; }
    [[nodiscard]] double pending_capital_expenditure() const noexcept {
        return pending_capital_expenditure_;
    }
    [[nodiscard]] double available_construction_cash() const noexcept {
        return cash_balance_ > pending_capital_expenditure_ ?
            cash_balance_ - pending_capital_expenditure_ : 0.0;
    }
    [[nodiscard]] double reserve_balance() const noexcept { return reserve_balance_; }
    [[nodiscard]] double outstanding_debt() const noexcept { return outstanding_debt_; }
    [[nodiscard]] double fiscal_surplus_deficit() const noexcept { return fiscal_surplus_deficit_; }
    [[nodiscard]] double fiscal_stress_index() const noexcept { return fiscal_stress_index_; }
    [[nodiscard]] std::array<double, 4> tax_rates() const noexcept { return tax_rates_; }
    [[nodiscard]] std::array<double, 4> civic_funding() const noexcept { return civic_funding_; }
    [[nodiscard]] std::array<double, 4> effective_tax_rates() const noexcept { return effective_tax_rates_; }
    [[nodiscard]] std::array<double, 4> effective_civic_funding() const noexcept { return effective_civic_funding_; }
    [[nodiscard]] bool policy_transition_active() const noexcept;
    [[nodiscard]] std::uint64_t policy_period() const noexcept { return policy_period_; }
    [[nodiscard]] std::uint64_t state_hash() const noexcept { return metrics_.state_hash; }
    [[nodiscard]] bool validate_invariants() const noexcept;

    bool set_tax_rate(RevenueCategory category, double rate) noexcept;
    bool set_civic_funding(civic::CivicServiceType service, double funding) noexcept;
    bool borrow(double amount) noexcept;
    bool repay(double amount) noexcept;
    bool record_capital_expenditure(double amount) noexcept;
    void set_utility_operating_cost(double amount) noexcept;

    FiscalMetrics tick(std::uint64_t tick, const world::ChunkWorld& world, economy::AggregateEconomy& economy,
        land_use::ResidentialHousingSystem& housing, land_use::GeneralizedLandUseSystem& land_use,
        civic::CivicServiceSystem& civic, const transport::RoadNetworkSource& roads);

    [[nodiscard]] MunicipalFinancePersistentState capture_persistent_state() const;
    bool restore_persistent_state(const MunicipalFinancePersistentState& state, std::string* error = nullptr);

private:
    void apply_feedback(economy::AggregateEconomy& economy, land_use::ResidentialHousingSystem& housing,
        land_use::GeneralizedLandUseSystem& land_use) const;
    void advance_policy(std::uint64_t tick) noexcept;
    void recompute_hash() noexcept;
    MunicipalFinanceConfig config_{};
    std::vector<FiscalTaxBaseState> tax_bases_;
    FiscalRevenueState revenue_{};
    FiscalExpenditureState expenditure_{};
    FiscalMetrics metrics_{};
    double cash_balance_ = 0.0;
    double reserve_balance_ = 0.0;
    double outstanding_debt_ = 0.0;
    double interest_rate_ = 0.0;
    double fiscal_surplus_deficit_ = 0.0;
    double fiscal_stress_index_ = 0.0;
    double pending_capital_expenditure_ = 0.0;
    std::array<double, 4> tax_rates_{};
    std::array<double, 4> civic_funding_{};
    std::array<double, 4> effective_tax_rates_{};
    std::array<double, 4> effective_civic_funding_{};
    std::array<double, 4> smoothed_tax_burden_{};
    std::uint64_t fiscal_period_ = 0;
    std::uint64_t fiscal_year_ = 0;
    std::uint64_t last_update_tick_ = 0;
    bool has_update_tick_ = false;
    double utility_operating_cost_ = 0.0;
    std::uint64_t policy_period_ = 0;
    bool has_policy_period_ = false;
};

} // namespace metroplex::finance
