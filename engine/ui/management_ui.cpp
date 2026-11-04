#include "engine/ui/management_ui.h"

#include "engine/rail/rail_vehicle_runtime.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <type_traits>

namespace metroplex::ui {
namespace {

bool validate_service_formation(rail::RailNetwork& network,
    rail::RailServiceId service_id, std::string& message) {
    rail::RailVehicleRuntime validator;
    const auto result = validator.bind_service(network, service_id,
        rail::default_rail_service_motion_spec);
    if (result.success()) return true;
    message = std::string(rail::rail_vehicle_bind_status_message(result.status));
    return false;
}

constexpr std::array RevenueNames{"Residential property", "Commercial property", "Industrial property", "Income", "Sales", "Other", "Office property", "Local allocation grant"};
constexpr std::array ExpenseNames{"Education", "Healthcare", "Police", "Fire", "Roads", "Utilities", "Other"};

template <std::size_t N>
std::vector<BudgetLine> lines(const std::array<double, N>& values, const std::array<const char*, N>& names, double total) {
    std::vector<BudgetLine> result; result.reserve(N);
    for (std::size_t index = 0U; index < N; ++index) result.push_back({names[index], values[index], total > 0.0 ? values[index] / total : 0.0});
    return result;
}

const rail::RailService* find_service(const rail::RailNetwork& network, rail::RailServiceId id) noexcept {
    const auto found = std::find_if(network.services().begin(), network.services().end(), [id](const auto& value) { return value.id == id; });
    return found == network.services().end() ? nullptr : &*found;
}

} // namespace

FinanceModel build_finance_model(const finance::MunicipalFinanceSystem& source) {
    FinanceModel result{};
    result.cash = source.cash_balance(); result.revenue = source.revenue().total;
    result.operating_expenses = source.expenditure().operating_total; result.capital_expenses = source.expenditure().capital_total;
    result.interest = source.expenditure().interest; result.operating_balance = source.revenue().total - source.expenditure().operating_total - source.expenditure().interest;
    result.total_balance = source.fiscal_surplus_deficit(); result.debt = source.outstanding_debt(); result.reserve = source.reserve_balance();
    result.stress = source.fiscal_stress_index(); result.tax_rates = source.tax_rates(); result.civic_funding = source.civic_funding();
    result.revenue_lines = lines(source.revenue().categories, RevenueNames, source.revenue().total);
    result.expense_lines = lines(source.expenditure().operating, ExpenseNames, source.expenditure().operating_total);
    return result;
}

SetTaxRateCommand make_tax_command(finance::RevenueCategory category, double percent) noexcept {
    return {category, std::clamp(percent / 100.0, 0.0, 0.20)};
}
SetFundingCommand make_funding_command(civic::CivicServiceType service, double percent) noexcept {
    return {service, std::clamp(percent / 100.0, 0.0, 2.0)};
}

std::array<DemandIndicator, 4> build_demand_indicators(double residential, double commercial, double industrial, double office,
    double vacancy, double unemployment, double freight_access, double utility_service) {
    auto make = [](std::string name, double value, std::string explanation) {
        return DemandIndicator{std::move(name), std::clamp(value, -1.0, 1.0), std::move(explanation), value < -0.35 ? NotificationSeverity::Warning : NotificationSeverity::Info};
    };
    const auto residential_reason = vacancy > 0.15 ? "Vacancy is suppressing new housing" : utility_service < 0.5 ? "Utility shortages are suppressing housing" : "Households and available capacity drive housing demand";
    const auto commercial_reason = unemployment > 0.12 ? "Weak household employment is suppressing spending" : "Household spending and accessibility drive commercial demand";
    const auto industrial_reason = freight_access < 0.4 ? "Poor freight access is suppressing industrial demand" : utility_service < 0.5 ? "Utility shortages are suppressing industry" : "Freight access and regional trade drive industrial demand";
    const auto office_reason = unemployment > 0.12 ? "Labor availability is limiting office growth" : utility_service < 0.5 ? "Utility shortages are suppressing offices" : "High-skill employment, access and land cost drive office demand";
    return {make("Residential", residential, residential_reason), make("Commercial", commercial, commercial_reason), make("Industrial", industrial, industrial_reason), make("Office", office, office_reason)};
}

std::array<DemandIndicator, 3> build_demand_indicators(double residential, double commercial, double industrial,
    double vacancy, double unemployment, double freight_access, double utility_service) {
    const auto expanded = build_demand_indicators(residential, commercial, industrial, 0.0, vacancy, unemployment, freight_access, utility_service);
    return {expanded[0], expanded[1], expanded[2]};
}

std::vector<RailServiceModel> build_rail_service_models(const rail::RailNetwork& network) {
    std::vector<RailServiceModel> result; result.reserve(network.services().size());
    for (const auto& service : network.services()) {
        RailServiceModel model{}; model.id = service.id; model.line_id = service.line_id;
        model.name = service.name; model.display_name = service.display_name;
        model.type = service.type; model.state = service.state;
        model.color_r = service.color_r; model.color_g = service.color_g;
        model.color_b = service.color_b;
        model.depot = service.depot_id; model.trainsets = service.assigned_trainsets; model.stops = service.stops;
        model.stopping_pattern.reserve(service.stopping_pattern.size()); for (const auto stop : service.stopping_pattern) model.stopping_pattern.push_back(stop ? 1U : 0U);
        model.headway_minutes = service.headway_minutes; model.frequency_per_hour = service.frequency_per_hour;
        model.capacity_per_hour = service.capacity_per_hour; model.ridership_per_hour = service.ridership_per_hour;
        model.unmet_demand = std::max(0.0, service.ridership_per_hour - service.capacity_per_hour);
        model.load_factor = service.load_factor; model.fare = service.fare;
        result.push_back(std::move(model));
    }
    return result;
}

ManagementResult apply_rail_service_edit(rail::RailNetwork& network, const RailServiceEdit& edit) {
    ManagementResult result{};
    std::visit([&](const auto& payload) {
        using T = std::decay_t<decltype(payload)>;
        if constexpr (std::is_same_v<T, CreateRailServiceEdit>) {
            if (payload.name.empty() || payload.stops.size() < 2U || payload.route.empty()) { result.message = "A service needs a name, two stops, and a route"; return; }
            result.entity_id = network.create_service(payload.name, payload.type, payload.stops, payload.route);
            result.success = result.entity_id != 0U;
        } else if constexpr (std::is_same_v<T, SetRailLineNameEdit>) {
            result.entity_id = payload.line;
            result.success = network.set_line_name(payload.line, payload.name);
        } else if constexpr (std::is_same_v<T, AddRailServiceVariantEdit>) {
            result.entity_id = network.create_service_variant(payload.source, payload.type);
            result.success = result.entity_id != 0U;
        } else if constexpr (std::is_same_v<T, RemoveRailServiceEdit>) {
            result.entity_id = payload.service;
            result.success = network.remove_service(payload.service);
        } else if constexpr (std::is_same_v<T, RemoveRailLineEdit>) {
            result.entity_id = payload.line;
            result.success = network.remove_line(payload.line) != 0U;
        } else {
            if (payload.service == 0U || find_service(network, payload.service) == nullptr) { result.message = "Rail service no longer exists"; return; }
            if constexpr (std::is_same_v<T, SetRailNameEdit>) result.success = network.set_service_name(payload.service, payload.name);
            else if constexpr (std::is_same_v<T, SetRailDisplayNameEdit>) result.success = network.set_service_display_name(payload.service, payload.name);
            else if constexpr (std::is_same_v<T, SetRailColorEdit>) result.success = network.set_service_color(payload.service, payload.red, payload.green, payload.blue);
            else if constexpr (std::is_same_v<T, SetRailPatternEdit>) result.success = network.set_service_pattern(payload.service, payload.pattern);
            else if constexpr (std::is_same_v<T, SetRailFareEdit>) result.success = network.set_service_fare(payload.service, payload.fare);
            else if constexpr (std::is_same_v<T, SetRailDepotEdit>) result.success = network.assign_depot(payload.service, payload.depot);
            else if constexpr (std::is_same_v<T, SetRailTrainsetsEdit>) {
                const auto before = network.capture_persistent_state();
                result.success = network.assign_trainsets(payload.service, payload.trainsets);
                if (result.success && payload.trainsets != 0U &&
                    !validate_service_formation(network, payload.service, result.message)) {
                    std::string rollback_error;
                    result.success = false;
                    if (!network.restore_persistent_state(before, &rollback_error))
                        result.message += "; rail service rollback failed: " + rollback_error;
                }
            }
            else if constexpr (std::is_same_v<T, SetRailStateEdit>) result.success = network.set_service_state(payload.service, payload.state);
            result.entity_id = payload.service;
        }
        if (result.message.empty()) result.message = result.success ? "Applied" : "Rail service edit rejected";
    }, edit);
    return result;
}

ManagementResult auto_commission_rail_service(rail::RailNetwork& network,
    rail::RailServiceId service_id, std::uint32_t minimum_trainsets) {
    ManagementResult result{};
    result.entity_id = service_id;
    const auto* service = find_service(network, service_id);
    if (service == nullptr) {
        result.message = "Rail service no longer exists";
        return result;
    }
    const auto desired_trainsets = std::max({1U, minimum_trainsets, service->assigned_trainsets});
    const rail::RailDepot* selected = nullptr;
    bool connected_depot_found = false;
    for (const auto& depot : network.depots()) {
        if (!depot.enabled || !network.depot_has_physical_connection(depot.id)) continue;
        connected_depot_found = true;
        std::uint32_t used = 0U;
        for (const auto& candidate : network.services()) {
            if (candidate.id != service_id && candidate.depot_id == depot.id)
                used += candidate.assigned_trainsets;
        }
        if (desired_trainsets <= depot.trainset_capacity &&
            used <= depot.trainset_capacity - desired_trainsets) {
            if (depot.id == service->depot_id) {
                selected = &depot;
                break;
            }
            if (selected == nullptr) selected = &depot;
        }
    }
    if (selected == nullptr) {
        result.message = connected_depot_found ?
            "Connected rail depots have no free trainset capacity" :
            "Connect a rail depot to the track before starting this service";
        return result;
    }
    const auto before = network.capture_persistent_state();
    result.success = network.assign_depot(service_id, selected->id) &&
        network.assign_trainsets(service_id, desired_trainsets) &&
        network.set_service_state(service_id, rail::RailOperatingState::Active);
    if (result.success && !validate_service_formation(network, service_id, result.message)) {
        std::string rollback_error;
        result.success = false;
        if (!network.restore_persistent_state(before, &rollback_error))
            result.message += "; rail service rollback failed: " + rollback_error;
    }
    result.message = result.success ? "Rail service started automatically" :
        (result.message.empty() ? "Rail service could not be started" : result.message);
    return result;
}

std::vector<MunicipalityModel> build_municipality_models(const regional::RegionalSystem& source) {
    std::vector<MunicipalityModel> result; result.reserve(source.municipalities().size());
    for (const auto& municipality : source.municipalities()) {
        MunicipalityModel model{}; model.id = municipality.id; model.name = municipality.name.data();
        if (const auto* value = source.find_diagnostics(municipality.id)) {
            model.population = value->population; model.employment = value->employment; model.unemployment = value->unemployment;
            model.fiscal_balance = value->fiscal_balance; model.inbound_commuters = value->inbound_commuters; model.outbound_commuters = value->outbound_commuters;
            model.imports = value->imports; model.exports = value->exports; model.accessibility = value->accessibility;
        }
        result.push_back(std::move(model));
    }
    return result;
}

} // namespace metroplex::ui
