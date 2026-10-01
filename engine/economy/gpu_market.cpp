#include "engine/economy/aggregate_economy.h"

#include <algorithm>
#include <cmath>

namespace metroplex::economy {
namespace {
double positive(double value) noexcept {
    return std::isfinite(value) ? std::max(0.0, value) : 0.0;
}
double ratio(double value) noexcept {
    return std::clamp(positive(value), 0.0, 2.0);
}
}

GpuMarketState advance_gpu_market(const GpuMarketState& previous,
    const GpuMarketInput& input) noexcept {
    GpuMarketState next{};
    next.initialized = true;
    const auto power = std::clamp(ratio(input.power_ratio), 0.0, 1.0);
    const auto water = std::clamp(ratio(input.water_ratio), 0.0, 1.0);
    const auto skill = std::clamp(ratio(input.high_skill_ratio), 0.0, 1.0);
    const auto utilities = std::min(power, water);
    const auto research_yield = 1.0 + std::min(0.30,
        (positive(input.research_jobs) +
            positive(input.neighboring_research_jobs) * 0.25) /
            std::max(1.0, input.manufacturing_jobs) * 0.15) * skill;
    next.installed_capacity = std::max(0.0, previous.installed_capacity * 0.99 +
        previous.pending_capacity);
    next.component_output = positive(input.component_jobs) * 0.50 * utilities;
    next.component_imports = positive(input.component_imports);
    const auto components_available = positive(previous.component_inventory) * 0.97 +
        next.component_output + next.component_imports;
    const auto staffed_capacity = positive(input.manufacturing_jobs) * 0.25 * utilities;
    const auto equipment_capacity = positive(input.manufacturing_jobs) * 0.15 +
        next.installed_capacity;
    next.gpu_output = std::min({components_available / 2.0,
        staffed_capacity, equipment_capacity}) * research_yield;
    next.component_inventory = std::max(0.0,
        components_available - next.gpu_output * 2.0 / research_yield);
    const auto inventory_available = positive(previous.gpu_inventory) * 0.95 +
        next.gpu_output;
    next.demand = (positive(input.retail_jobs) * 0.18 +
        positive(input.data_center_jobs) * 0.35 +
        positive(input.office_jobs) * 0.025) *
        std::clamp(ratio(input.demand_index), 0.0, 2.0);
    next.sales = std::min(inventory_available, next.demand);
    next.gpu_inventory = std::max(0.0, inventory_available - next.sales);
    const auto pressure = (next.demand - inventory_available) /
        std::max(1.0, next.demand + inventory_available);
    next.price = std::clamp(positive(previous.price) *
        std::exp(std::clamp(pressure, -1.0, 1.0) * 0.16), 0.4, 5.0);
    const auto served = next.demand > 0.0 ? next.sales / next.demand : 0.0;
    next.operating_surplus = positive(input.manufacturing_base_revenue) *
        next.price * served - positive(input.manufacturing_operating_cost);
    const auto finance_factor = std::clamp(ratio(input.capital_availability) /
        (1.0 + positive(input.interest_rate) * 4.0), 0.0, 2.0);
    const auto material_price = std::max(0.01,
        positive(input.manufacturing_material_price));
    next.investment_spending = std::min(
        positive(next.operating_surplus) * 0.30 * finance_factor,
        positive(input.manufacturing_materials_available) * material_price);
    next.manufacturing_materials_used = next.investment_spending / material_price;
    // Equipment ordered now only raises next month's capacity. Persistent
    // inventory and equipment depreciation make a boom reversible.
    next.pending_capacity = next.investment_spending / 12.0;
    return next;
}

} // namespace metroplex::economy
