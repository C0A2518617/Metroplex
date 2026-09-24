#pragma once

#include "engine/finance/municipal_finance.h"
#include "engine/rail/rail_network.h"
#include "engine/regional/regional_system.h"
#include "engine/ui/inspection.h"
#include "engine/ui/player_ui.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <variant>
#include <vector>

namespace metroplex::ui {

struct BudgetLine { std::string name; double amount = 0.0; double share = 0.0; };
struct FinanceModel {
    double cash = 0.0;
    double revenue = 0.0;
    double operating_expenses = 0.0;
    double capital_expenses = 0.0;
    double interest = 0.0;
    double operating_balance = 0.0;
    double total_balance = 0.0;
    double debt = 0.0;
    double reserve = 0.0;
    double stress = 0.0;
    std::array<double, 4> tax_rates{};
    std::array<double, 4> civic_funding{};
    std::vector<BudgetLine> revenue_lines;
    std::vector<BudgetLine> expense_lines;
};

[[nodiscard]] FinanceModel build_finance_model(const finance::MunicipalFinanceSystem& finance);
[[nodiscard]] SetTaxRateCommand make_tax_command(finance::RevenueCategory category, double percent) noexcept;
[[nodiscard]] SetFundingCommand make_funding_command(civic::CivicServiceType service, double percent) noexcept;

struct DemandIndicator {
    std::string name;
    double value = 0.0;
    std::string explanation;
    NotificationSeverity severity = NotificationSeverity::Info;
};

[[nodiscard]] std::array<DemandIndicator, 4> build_demand_indicators(
    double residential, double commercial, double industrial, double office,
    double vacancy, double unemployment, double freight_access, double utility_service);
[[nodiscard]] std::array<DemandIndicator, 3> build_demand_indicators(
    double residential, double commercial, double industrial,
    double vacancy, double unemployment, double freight_access, double utility_service);

struct RailServiceModel {
    rail::RailServiceId id = 0;
    std::uint64_t line_id = 0;
    std::string name;
    std::string display_name;
    rail::RailServiceType type = rail::RailServiceType::Local;
    double color_r = 0.25, color_g = 0.75, color_b = 1.0;
    rail::RailOperatingState state = rail::RailOperatingState::Suspended;
    rail::RailDepotId depot = 0;
    std::uint32_t trainsets = 0;
    std::vector<rail::RailStationId> stops;
    std::vector<std::uint8_t> stopping_pattern;
    double headway_minutes = 0.0;
    double frequency_per_hour = 0.0;
    double capacity_per_hour = 0.0;
    double ridership_per_hour = 0.0;
    double unmet_demand = 0.0;
    double load_factor = 0.0;
    double fare = 2.5;
};

[[nodiscard]] std::vector<RailServiceModel> build_rail_service_models(const rail::RailNetwork& network);

struct CreateRailServiceEdit { std::string name; rail::RailServiceType type = rail::RailServiceType::Local; std::vector<rail::RailStationId> stops; std::vector<rail::RailEdgeId> route; };
struct SetRailNameEdit { rail::RailServiceId service = 0; std::string name; };
struct SetRailDisplayNameEdit { rail::RailServiceId service = 0; std::string name; };
struct SetRailColorEdit { rail::RailServiceId service = 0; double red = 0.0, green = 0.0, blue = 0.0; };
struct SetRailLineNameEdit { std::uint64_t line = 0; std::string name; };
struct SetRailPatternEdit { rail::RailServiceId service = 0; std::vector<std::uint8_t> pattern; };
struct SetRailFareEdit { rail::RailServiceId service = 0; double fare = 2.5; };
struct SetRailDepotEdit { rail::RailServiceId service = 0; rail::RailDepotId depot = 0; };
struct SetRailTrainsetsEdit { rail::RailServiceId service = 0; std::uint32_t trainsets = 0; };
struct SetRailStateEdit { rail::RailServiceId service = 0; rail::RailOperatingState state = rail::RailOperatingState::Suspended; };
struct AddRailServiceVariantEdit { rail::RailServiceId source = 0; rail::RailServiceType type = rail::RailServiceType::Rapid; };
struct RemoveRailServiceEdit { rail::RailServiceId service = 0; };
struct RemoveRailLineEdit { std::uint64_t line = 0; };
using RailServiceEdit = std::variant<CreateRailServiceEdit, SetRailNameEdit,
    SetRailDisplayNameEdit, SetRailColorEdit,
    SetRailLineNameEdit, SetRailPatternEdit, SetRailFareEdit, SetRailDepotEdit,
    SetRailTrainsetsEdit, SetRailStateEdit, AddRailServiceVariantEdit,
    RemoveRailServiceEdit, RemoveRailLineEdit>;

struct ManagementResult { bool success = false; std::uint64_t entity_id = 0; std::string message; };
[[nodiscard]] ManagementResult apply_rail_service_edit(rail::RailNetwork& network, const RailServiceEdit& edit);
// Cities-style convenience: select a connected depot with enough capacity,
// allocate a default formation, and open the line as one atomic UI action.
[[nodiscard]] ManagementResult auto_commission_rail_service(rail::RailNetwork& network,
    rail::RailServiceId service, std::uint32_t minimum_trainsets = 1U);

struct MunicipalityModel {
    regional::MunicipalityId id = 0;
    std::string name;
    std::uint64_t population = 0;
    double employment = 0.0;
    double unemployment = 0.0;
    double fiscal_balance = 0.0;
    double inbound_commuters = 0.0;
    double outbound_commuters = 0.0;
    double imports = 0.0;
    double exports = 0.0;
    double accessibility = 0.0;
};

[[nodiscard]] std::vector<MunicipalityModel> build_municipality_models(const regional::RegionalSystem& regional);

} // namespace metroplex::ui
