#pragma once

#include "engine/civic/civic_services.h"
#include "engine/building/parcel_building.h"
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
#include <string_view>
#include <vector>

namespace metroplex::finance {

enum class StandardNeedMode { Population, Holdings };

enum class RevenueCategory : std::uint8_t { ResidentialProperty = 0, CommercialProperty = 1, IndustrialProperty = 2, Income = 3, Sales = 4, Other = 5, OfficeProperty = 6, LocalAllocationTax = 7 };
enum class OperatingCategory : std::uint8_t { Education = 0, Healthcare = 1, Police = 2, Fire = 3, Roads = 4, Utilities = 5, Other = 6 };
inline constexpr std::size_t RevenueCategoryCount = 8;
inline constexpr std::size_t OperatingCategoryCount = 7;
enum class IncomeTier : std::uint8_t { Low = 0, Middle = 1, High = 2 };
inline constexpr std::size_t IncomeTierCount = 3;
enum class CashTransactionKind : std::uint8_t {
    Construction = 0,
    Borrowing = 1,
    DebtRepayment = 2,
    ReserveTransfer = 3,
    AssetSale = 4,
    AssetPurchase = 5
};

// Recurring revenue/expense, maintenance and support amounts are per city-month.
// Capital costs and balances are stocks; interest rates are annual fractions.
struct MunicipalFinanceConfig {
    bool enabled = true;
    bool local_allocation_enabled = true;
    bool capital_subsidy_enabled = true;
    std::uint32_t accounting_period_ticks = 8;
    std::uint32_t annual_period_ticks = 96; // Legacy save slot; normalized to 12 months.
    // Annual rates on assessed property value, like Japan's 1.4% property tax.
    std::array<double, 4> tax_rates{0.014, 0.014, 0.014, 0.014};
    double income_tax_rate = 0.06;
    double sales_tax_rate = 0.01;
    double collection_efficiency = 0.94;
    double high_rate_base_decay = 0.55;
    double burden_smoothing = 0.20;
    std::array<double, 4> civic_funding{1.0, 1.0, 1.0, 1.0};
    std::array<double, 4> civic_cost_per_capacity{0.14, 0.17, 0.11, 0.12};
    double road_maintenance_per_segment = 0.2;
    double road_maintenance_per_capacity = 0.001;
    double utility_cost_per_chunk = 2.0;
    double utility_cost_per_person = 0.015;
    double other_operating_cost = 20.0;
    // Cost of corridor::road_construction_reference_length_metres. The
    // persisted numeric slot is retained for save compatibility.
    double capital_cost_per_road_reference_length = 20.0;
    double capital_cost_per_civic_capacity = 2.0;
    double reserve_target = 5000.0;
    double reserve_allocation_rate = 0.10;
    double initial_cash = 10000.0;
    double initial_reserve = 5000.0;
    double initial_debt = 0.0;
    double base_interest_rate = 0.035;
    double risk_premium = 0.035;
    double debt_ceiling_revenue_ratio = 2.5; // Years of annualized recurring revenue.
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
    // A 100% healthcare fee recovers the current cost per delivered visit
    // when demand is unchanged. Actual revenue falls when residents defer care.
    std::array<double, IncomeTierCount> healthcare_fee_elasticity{0.50, 0.25, 0.10};
    std::uint64_t government_id = 1;
    std::uint64_t seed = 0xF15CA1ULL;
};

struct CitizenPolicyState {
    std::array<std::uint64_t, IncomeTierCount> population{};
    std::array<double, IncomeTierCount> healthcare_access{};
    std::array<double, IncomeTierCount> healthcare_visits{};
    std::array<double, IncomeTierCount> healthcare_avoided_visits{};
    double baseline_healthcare_visits = 0.0;
    double realized_healthcare_visits = 0.0;
    double healthcare_fee_revenue = 0.0;
    double household_support_expense = 0.0;
    double net_revenue = 0.0;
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

struct LocalAllocationMetrics {
    double local_allocation_amount = 0.0;
    double local_allocation_standard_expenditure = 0.0;
    double local_allocation_standard_revenue_counted = 0.0;
};

struct FacilitySubsidyMetrics {
    double facility_subsidy = 0.0; // Most recent successful facility placement.
    double facility_subsidy_total = 0.0;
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

struct MunicipalBondState {
    std::uint64_t id = 0;
    double principal = 0.0;
    double annual_interest_rate = 0.0;
    std::uint64_t issued_fiscal_period = 0;
    std::uint32_t term_years = 10;
    // Exact contractual date. Zero in pre-v8 saves means issued + term.
    std::uint64_t maturity_fiscal_period = 0;
};
using CitizenPolicyMetrics = CitizenPolicyState;

enum class MunicipalCreditPhase : std::uint8_t {
    Normal, Watch, Default, Restructuring, Recovery
};

struct MunicipalCreditState {
    double gross_product = 0.0; // City-month flow; preserved save slot. Debt/GDP uses annualize().
    double growth = 0.0;
    double score = 0.65;
    double debt_to_product = 0.0;
    double maturity_due_next_year = 0.0;
    double annual_refinancing_need = 0.0;
    double cumulative_haircut = 0.0;
    double land_sale_proceeds = 0.0;
    std::uint32_t on_time_periods = 0;
    std::uint32_t recovery_periods = 0;
    MunicipalCreditPhase phase = MunicipalCreditPhase::Normal;
};

struct CashTransactionState {
    std::uint64_t id = 0;
    CashTransactionKind kind = CashTransactionKind::Construction;
    std::string label;
    double amount = 0.0; // Signed cash movement: inflows are positive.
};

struct MonthlyCashFlowState {
    std::uint64_t fiscal_period = 0;
    double opening_cash = 0.0;
    double closing_cash = 0.0;
    double recurring_revenue = 0.0;
    double operating_expenditure = 0.0;
    double debt_service = 0.0;
    double capital_expenditure = 0.0;
    double borrowing = 0.0;
    double debt_repayment = 0.0;
    double reserve_transfer = 0.0;
    std::vector<CashTransactionState> transactions;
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
    std::vector<MunicipalBondState> bonds;
    std::uint64_t next_bond_id = 1;
    std::array<double, IncomeTierCount> healthcare_user_fee_rates{0.50, 1.00, 1.50};
    std::array<double, IncomeTierCount> household_support_per_resident{};
    std::array<double, IncomeTierCount> effective_healthcare_user_fee_rates{0.50, 1.00, 1.50};
    std::array<double, IncomeTierCount> effective_household_support_per_resident{};
    CitizenPolicyState citizen_policy{};
    MonthlyCashFlowState current_cash_flow{};
    MonthlyCashFlowState previous_cash_flow{};
    std::uint64_t next_cash_transaction_id = 1;
    MunicipalCreditState credit{};
    bool construction_frozen = false;
    bool local_allocation_enabled = false;
    bool capital_subsidy_enabled = false;
};

class MunicipalFinanceSystem {
public:
    MunicipalFinanceSystem(std::size_t chunk_count, MunicipalFinanceConfig config = {});

    [[nodiscard]] const MunicipalFinanceConfig& config() const noexcept { return config_; }
    [[nodiscard]] std::span<const FiscalTaxBaseState> tax_bases() const noexcept { return tax_bases_; }
    [[nodiscard]] const FiscalRevenueState& revenue() const noexcept { return revenue_; }
    [[nodiscard]] const FiscalExpenditureState& expenditure() const noexcept { return expenditure_; }
    [[nodiscard]] const FiscalMetrics& metrics() const noexcept { return metrics_; }
    [[nodiscard]] const LocalAllocationMetrics& local_allocation_metrics() const noexcept { return local_allocation_metrics_; }
    [[nodiscard]] bool local_allocation_enabled() const noexcept { return local_allocation_enabled_; }
    void set_local_allocation_enabled(bool enabled) noexcept { local_allocation_enabled_ = enabled; config_.local_allocation_enabled = enabled; }
    [[nodiscard]] bool capital_subsidy_enabled() const noexcept { return capital_subsidy_enabled_; }
    void set_capital_subsidy_enabled(bool enabled) noexcept { capital_subsidy_enabled_ = enabled; config_.capital_subsidy_enabled = enabled; }
    [[nodiscard]] const FacilitySubsidyMetrics& facility_subsidy_metrics() const noexcept { return facility_subsidy_metrics_; }
    void record_facility_subsidy(double amount) noexcept {
        facility_subsidy_metrics_.facility_subsidy = amount;
        facility_subsidy_metrics_.facility_subsidy_total += amount;
    }
    // Infrastructure undo/rollback is not a save-game load.
    bool restore_persistent_state_preserving_capital_subsidy(const MunicipalFinancePersistentState& state, std::string* error = nullptr);
    [[nodiscard]] StandardNeedMode local_allocation_mode() const noexcept { return local_allocation_mode_; }
    void set_local_allocation_mode(StandardNeedMode mode) noexcept { local_allocation_mode_ = mode; }
    [[nodiscard]] double cash_balance() const noexcept { return cash_balance_; }
    [[nodiscard]] double pending_capital_expenditure() const noexcept {
        return pending_capital_expenditure_;
    }
    [[nodiscard]] double available_construction_cash() const noexcept {
        return construction_frozen_ ? 0.0 : cash_balance_;
    }
    [[nodiscard]] bool construction_frozen() const noexcept {
        return construction_frozen_;
    }
    void set_construction_frozen(bool frozen) noexcept;
    // Cash never falls below infinite_cash_level while enabled. This is a
    // runtime switch supplied by the game rules (GameRules::infinite_funds),
    // so it is not part of the finance save state.
    static constexpr double infinite_cash_level = 1.0e9;
    void set_infinite_funds(bool enabled) noexcept;
    [[nodiscard]] bool infinite_funds() const noexcept { return infinite_funds_; }
    [[nodiscard]] double reserve_balance() const noexcept { return reserve_balance_; }
    [[nodiscard]] double outstanding_debt() const noexcept { return outstanding_debt_; }
    // Derived from live bonds, so manual repayment and save/load need no new save slot.
    [[nodiscard]] double overdue_principal() const noexcept;
    [[nodiscard]] double interest_rate() const noexcept { return interest_rate_; }
    [[nodiscard]] std::span<const MunicipalBondState> bonds() const noexcept { return bonds_; }
    [[nodiscard]] const MunicipalCreditState& credit_state() const noexcept { return credit_; }
    void set_macro_economy(double monthly_gross_product, double growth) noexcept;
    bool begin_restructuring() noexcept;
    // Proceeds must be zero; actual land sale cash enters via sell_parcel.
    bool restructure_debt(double principal_haircut_fraction,
        std::uint32_t extension_years, double land_sale_proceeds) noexcept;
    [[nodiscard]] double debt_ceiling() const noexcept;
    [[nodiscard]] double borrowing_capacity(std::uint32_t term_years = 10) const noexcept;
    [[nodiscard]] double offered_bond_rate(std::uint32_t term_years) const noexcept;
    [[nodiscard]] double fiscal_surplus_deficit() const noexcept { return fiscal_surplus_deficit_; }
    [[nodiscard]] double fiscal_stress_index() const noexcept { return fiscal_stress_index_; }
    [[nodiscard]] std::array<double, 4> tax_rates() const noexcept { return tax_rates_; }
    [[nodiscard]] std::array<double, 4> civic_funding() const noexcept { return civic_funding_; }
    [[nodiscard]] std::array<double, 4> effective_tax_rates() const noexcept { return effective_tax_rates_; }
    [[nodiscard]] std::array<double, 4> effective_civic_funding() const noexcept { return effective_civic_funding_; }
    [[nodiscard]] bool policy_transition_active() const noexcept;
    [[nodiscard]] std::uint64_t policy_period() const noexcept { return policy_period_; }
    [[nodiscard]] std::array<double, IncomeTierCount> healthcare_user_fee_rates() const noexcept { return healthcare_user_fee_rates_; }
    [[nodiscard]] std::array<double, IncomeTierCount> household_support_per_resident() const noexcept { return household_support_per_resident_; }
    [[nodiscard]] std::array<double, IncomeTierCount> effective_healthcare_user_fee_rates() const noexcept { return effective_healthcare_user_fee_rates_; }
    [[nodiscard]] std::array<double, IncomeTierCount> effective_household_support_per_resident() const noexcept { return effective_household_support_per_resident_; }
    [[nodiscard]] const CitizenPolicyState& citizen_policy() const noexcept { return citizen_policy_; }
    // Runtime baseline supplied from the current world/civic snapshots. This
    // is a read-only preview input, not an adopted policy or save state.
    void set_citizen_policy_preview_baseline(
        std::array<std::uint64_t, IncomeTierCount> population,
        double baseline_healthcare_visits, double healthcare_cost) noexcept;
    [[nodiscard]] CitizenPolicyMetrics preview_citizen_policy(
        std::array<double, IncomeTierCount> healthcare_fees,
        std::array<double, IncomeTierCount> household_supports) const noexcept;
    [[nodiscard]] const MonthlyCashFlowState& current_cash_flow() const noexcept { return current_cash_flow_; }
    [[nodiscard]] const MonthlyCashFlowState& previous_cash_flow() const noexcept { return previous_cash_flow_; }
    [[nodiscard]] std::uint64_t state_hash() const noexcept { return metrics_.state_hash; }
    [[nodiscard]] bool validate_invariants() const noexcept;

    bool set_tax_rate(RevenueCategory category, double rate) noexcept;
    // Derived from persisted municipality policy/territory. Columns are
    // property, income and sales rate offsets; empty restores citywide rates.
    // Not independently persisted or hashed: callers rebuild after loading.
    bool set_regional_tax_deltas(std::span<const std::array<double,3>> deltas);
    bool set_civic_funding(civic::CivicServiceType service, double funding) noexcept;
    bool set_healthcare_user_fee(IncomeTier tier, double rate) noexcept;
    bool set_household_support(IncomeTier tier, double amount_per_resident) noexcept;
    bool borrow(double amount) noexcept;
    bool repay(double amount) noexcept;
    bool issue_bond(double amount, std::uint32_t term_years) noexcept;
    bool redeem_bond(std::uint64_t bond_id, double amount) noexcept;
    bool refinance_bond(std::uint64_t bond_id, std::uint32_t term_years) noexcept;
    bool record_capital_expenditure(double amount, std::string_view label = {},
        bool restoration = false) noexcept;
    bool receive_grant(double amount, std::string_view label = {}) noexcept;
    // Undo/redo of a recorded edit. While the ledger still matches `from`, the
    // `to` snapshot is restored exactly; otherwise only the edit's own cash
    // (to - from) is refunded or charged so later ledger activity is kept.
    bool replay_edit_cash(const MunicipalFinancePersistentState& from,
        const MunicipalFinancePersistentState& to, std::string_view label);
    bool purchase_parcel(building::ParcelBuildingSystem& parcels,
        building::ParcelReference reference, double price_per_square_metre,
        std::uint64_t tick);
    bool sell_parcel(building::ParcelBuildingSystem& parcels,
        building::ParcelReference reference, double price_per_square_metre) noexcept;
    void set_utility_operating_cost(double amount) noexcept;
    // Inputs are already converted to city-month amounts by the transport boundary.
    void set_rail_cash_flow(double monthly_fares, double monthly_costs) noexcept;

    FiscalMetrics tick(std::uint64_t tick, const world::ChunkWorld& world, economy::AggregateEconomy& economy,
        land_use::ResidentialHousingSystem& housing, land_use::GeneralizedLandUseSystem& land_use,
        civic::CivicServiceSystem& civic, const transport::RoadNetworkSource& roads);

    [[nodiscard]] MunicipalFinancePersistentState capture_persistent_state() const;
    bool restore_persistent_state(const MunicipalFinancePersistentState& state, std::string* error = nullptr);

private:
    void apply_feedback(economy::AggregateEconomy& economy, land_use::ResidentialHousingSystem& housing,
        land_use::GeneralizedLandUseSystem& land_use) const;
    void advance_policy(std::uint64_t tick) noexcept;
    void add_bond(double principal, std::uint32_t term_years, double annual_rate) noexcept;
    void reduce_bonds(double amount) noexcept;
    void refresh_debt_totals() noexcept;
    void record_cash_transaction(CashTransactionKind kind, std::string_view label,
        double amount) noexcept;
    void recompute_hash() noexcept;
    void top_up_infinite_cash() noexcept;
    void update_credit() noexcept;
    bool capital_subsidy_enabled_ = false;
    FacilitySubsidyMetrics facility_subsidy_metrics_{};
    bool local_allocation_enabled_ = false;
    StandardNeedMode local_allocation_mode_ = StandardNeedMode::Population;
    LocalAllocationMetrics local_allocation_metrics_{};
    MunicipalFinanceConfig config_{};
    std::vector<FiscalTaxBaseState> tax_bases_;
    std::vector<std::array<double,3>> regional_tax_deltas_;
    FiscalRevenueState revenue_{};
    FiscalExpenditureState expenditure_{};
    FiscalMetrics metrics_{};
    double cash_balance_ = 0.0;
    bool infinite_funds_ = false;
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
    double rail_fares_ = 0.0, rail_costs_ = 0.0;
    std::uint64_t policy_period_ = 0;
    bool has_policy_period_ = false;
    std::vector<MunicipalBondState> bonds_;
    std::uint64_t next_bond_id_ = 1;
    std::array<double, IncomeTierCount> healthcare_user_fee_rates_{0.50, 1.00, 1.50};
    std::array<double, IncomeTierCount> household_support_per_resident_{};
    std::array<double, IncomeTierCount> effective_healthcare_user_fee_rates_{0.50, 1.00, 1.50};
    std::array<double, IncomeTierCount> effective_household_support_per_resident_{};
    CitizenPolicyState citizen_policy_{};
    std::array<std::uint64_t, IncomeTierCount> preview_policy_population_{};
    double preview_baseline_healthcare_visits_ = 0.0;
    double preview_healthcare_cost_ = 0.0;
    bool has_preview_policy_baseline_ = false;
    MonthlyCashFlowState current_cash_flow_{};
    MonthlyCashFlowState previous_cash_flow_{};
    std::uint64_t next_cash_transaction_id_ = 1;
    MunicipalCreditState credit_{};
    bool construction_frozen_ = false;
};

} // namespace metroplex::finance
