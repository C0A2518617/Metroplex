#include "engine/economy/aggregate_economy.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>

namespace metroplex::economy {
namespace {
double positive(double value) noexcept {
    return std::isfinite(value) ? std::max(0.0, value) : 0.0;
}
}

PrivateUtilityAssetState advance_private_utility_asset(
    const PrivateUtilityAssetState& previous,
    const PrivateUtilityAssetInput& input) noexcept {
    auto next = previous;
    next.last_capex = 0.0;
    next.last_maintenance = 0.0;
    next.last_materials_used = 0.0;
    next.last_construction_labor = 0.0;
    next.last_operating_capacity = 0.0;
    if (next.pending_capacity > 0.0 &&
        input.tick >= next.pending_ready_tick) {
        next.installed_capacity += next.pending_capacity;
        next.pending_capacity = 0.0;
        next.pending_ready_tick = 0U;
    }
    next.installed_capacity *= 0.99;
    const auto floor_capacity = positive(input.floor_area) * 0.50;
    const auto staffed_capacity = positive(input.staffed_jobs) * 4.0;
    const auto maximum_capacity = std::min(floor_capacity, staffed_capacity);
    const auto credit_limit = positive(input.staffed_jobs) * 100.0 *
        std::clamp(positive(input.external_capital_availability), 0.0, 2.0);
    auto available_credit = std::max(0.0,
        credit_limit - positive(next.capital_debt));
    auto available_cash = std::max(0.0,
        positive(input.firm_revenue) - positive(input.firm_operating_cost));
    const auto maintenance_due = next.installed_capacity * 0.04 +
        next.capital_debt * std::clamp(positive(input.interest_rate),
            0.0, 1.0) / 12.0;
    next.last_maintenance = std::min(maintenance_due,
        available_cash + available_credit);
    const auto cash_maintenance = std::min(available_cash,
        next.last_maintenance);
    available_cash -= cash_maintenance;
    const auto borrowed_maintenance = next.last_maintenance - cash_maintenance;
    next.capital_debt += borrowed_maintenance;
    available_credit = std::max(0.0,
        available_credit - borrowed_maintenance);
    const auto service_factor = maintenance_due > 0.0 ?
        next.last_maintenance / maintenance_due : 1.0;
    next.last_operating_capacity = std::min(next.installed_capacity,
        maximum_capacity) * service_factor *
        std::clamp(positive(input.power_reliability), 0.0, 1.0);
    const auto repay = std::min(available_cash,
        next.capital_debt * 0.05);
    next.capital_debt -= repay;
    available_cash -= repay;
    const auto desired_capacity = std::min(
        positive(input.unmet_demand) * 0.50,
        std::max(0.0, maximum_capacity - next.installed_capacity -
            next.pending_capacity));
    constexpr double cost_per_capacity = 20.0;
    constexpr double labor_per_capacity = 0.10;
    const auto material_price = std::max(0.01,
        positive(input.manufacturing_price));
    next.last_capex = std::min({desired_capacity * cost_per_capacity,
        positive(input.manufacturing_inventory) * material_price,
        positive(input.unemployed_labor) /
            labor_per_capacity * cost_per_capacity,
        available_cash + available_credit});
    const auto equity = std::min(available_cash, next.last_capex);
    next.capital_debt += next.last_capex - equity;
    next.last_materials_used = next.last_capex / material_price;
    next.last_construction_labor = next.last_capex /
        cost_per_capacity * labor_per_capacity;
    if (next.last_capex > 0.0) {
        next.pending_capacity += next.last_capex / cost_per_capacity;
        next.pending_ready_tick = input.tick + 2'400U;
    }
    return next;
}

void AggregateEconomy::update_private_utility_assets() noexcept {
    private_utility_maintenance_by_chunk_.assign(states_.size(), {});
    business_solar_capacity_by_chunk_.assign(states_.size(), 0.0);
    std::vector<PrivateUtilityAssetState> updated;
    updated.reserve(private_utility_assets_.size() +
        building_tenants_.size() * 3U);
    std::vector<double> remaining_materials(states_.size());
    std::vector<double> remaining_labor(states_.size());
    // A chunk industry's operating surplus belongs to all of its tenants.
    // Employment snapshots can lag current firms, so cap the total share too.
    std::vector<std::array<double, 2>> remaining_cash_share(
        states_.size(), std::array<double, 2>{1.0, 1.0});
    for (std::size_t chunk = 0; chunk < states_.size(); ++chunk) {
        remaining_materials[chunk] = states_[chunk].sectors[
            static_cast<std::size_t>(Sector::Manufacturing)].inventory;
        for (const auto& cohort : states_[chunk].household_cohorts)
            remaining_labor[chunk] += cohort.unemployed;
    }
    std::size_t old_index = 0U;
    for (const auto& tenant : building_tenants_) {
        for (std::size_t kind = 0; kind < 3U; ++kind) {
            const auto solar = kind == 2U;
            const auto industry = kind == 0U ? FirmIndustry::PrivateWater :
                FirmIndustry::PrivateSanitation;
            const auto industry_index = static_cast<std::size_t>(industry);
            const auto utility_kind = static_cast<PrivateUtilityKind>(kind);
            while (old_index < private_utility_assets_.size() &&
                (private_utility_assets_[old_index].building_id <
                    tenant.building_id ||
                 (private_utility_assets_[old_index].building_id ==
                    tenant.building_id &&
                  private_utility_assets_[old_index].kind < utility_kind))) {
                auto stranded = private_utility_assets_[old_index++];
                stranded.installed_capacity *= 0.98;
                stranded.last_operating_capacity = 0.0;
                stranded.last_capex = 0.0;
                stranded.last_maintenance = 0.0;
                stranded.last_materials_used = 0.0;
                stranded.last_construction_labor = 0.0;
                updated.push_back(stranded);
            }
            const auto floor_area = solar ?
                std::accumulate(tenant.floor_area.begin(),
                    tenant.floor_area.end(), 0.0) :
                tenant.floor_area[industry_index];
            const auto staffed_jobs = solar ?
                std::accumulate(tenant.employment.begin(),
                    tenant.employment.end(), 0.0) :
                tenant.employment[industry_index];
            if (floor_area <= 0.0 || staffed_jobs <= 0.0) continue;
            PrivateUtilityAssetState asset{};
            if (old_index < private_utility_assets_.size() &&
                private_utility_assets_[old_index].building_id ==
                    tenant.building_id &&
                private_utility_assets_[old_index].kind == utility_kind)
                asset = private_utility_assets_[old_index++];
            asset.building_id = tenant.building_id;
            asset.chunk_index = tenant.chunk_index;
            asset.kind = utility_kind;
            const auto chunk = static_cast<std::size_t>(tenant.chunk_index);
            const auto service = solar ?
                static_cast<std::size_t>(EssentialService::Power) :
                kind == 0U ?
                static_cast<std::size_t>(EssentialService::PotableWater) :
                static_cast<std::size_t>(EssentialService::Sanitation);
            const auto& firm = states_[chunk].firms[industry_index];
            double capital_share = 0.0;
            if (!solar) {
                auto& remaining_share = remaining_cash_share[chunk][kind];
                const auto current_jobs = positive(firm.jobs_filled);
                capital_share = current_jobs > 0.0 ? std::min(remaining_share,
                    positive(staffed_jobs) / current_jobs) : 0.0;
                remaining_share = std::max(0.0, remaining_share - capital_share);
            }
            const auto& manufacturing = states_[chunk].sectors[
                static_cast<std::size_t>(Sector::Manufacturing)];
            PrivateUtilityAssetInput input{};
            input.floor_area = floor_area;
            input.staffed_jobs = staffed_jobs;
            input.unmet_demand = solar ?
                residual_service_inputs_[chunk].business_power_demand *
                    (1.0 - infrastructure_services_[chunk].power_service_ratio) *
                    staffed_jobs / std::max(1.0, states_[chunk].jobs_filled) :
                std::max(0.0, residual_service_inputs_[chunk].demand[service] -
                    residual_service_inputs_[chunk].public_capacity[service]);
            // Rooftop generation plus local storage is available even when
            // the grid fails; 0.65 is a bounded monthly capacity factor.
            input.power_reliability = solar ? 0.65 :
                infrastructure_services_[chunk].power_service_ratio;
            input.firm_revenue = solar ?
                std::accumulate(tenant.revenue.begin(),
                    tenant.revenue.end(), 0.0) :
                positive(firm.revenue) * capital_share;
            input.firm_operating_cost = solar ?
                input.firm_revenue * std::clamp(
                    states_[chunk].firm_costs /
                        std::max(1.0, states_[chunk].firm_revenue),
                    0.0, 2.0) :
                positive(firm.operating_cost) * capital_share;
            input.external_capital_availability =
                external_economy_.capital_availability;
            input.interest_rate = external_economy_.interest_rate;
            input.manufacturing_inventory = remaining_materials[chunk];
            input.manufacturing_price = manufacturing.price;
            input.unemployed_labor = remaining_labor[chunk];
            input.tick = cycle_.last_period_tick;
            asset = advance_private_utility_asset(asset, input);
            remaining_materials[chunk] = std::max(0.0,
                remaining_materials[chunk] - asset.last_materials_used);
            remaining_labor[chunk] = std::max(0.0,
                remaining_labor[chunk] - asset.last_construction_labor);
            if (!solar)
                residual_service_inputs_[chunk].private_capacity[service] +=
                    asset.last_operating_capacity;
            if (kind == 0U)
                residual_service_inputs_[chunk].treatment_capacity +=
                    asset.last_operating_capacity;
            if (solar)
                business_solar_capacity_by_chunk_[chunk] +=
                    asset.last_operating_capacity;
            private_utility_maintenance_by_chunk_[chunk][kind] +=
                asset.last_maintenance;
            updated.push_back(asset);
        }
    }
    while (old_index < private_utility_assets_.size()) {
        auto stranded = private_utility_assets_[old_index++];
        stranded.installed_capacity *= 0.98;
        stranded.last_operating_capacity = 0.0;
        stranded.last_capex = 0.0;
        stranded.last_maintenance = 0.0;
        stranded.last_materials_used = 0.0;
        stranded.last_construction_labor = 0.0;
        updated.push_back(stranded);
    }
    for (std::size_t chunk = 0; chunk < states_.size(); ++chunk)
        states_[chunk].sectors[static_cast<std::size_t>(
            Sector::Manufacturing)].inventory = remaining_materials[chunk];
    private_utility_assets_ = std::move(updated);
}

} // namespace metroplex::economy
