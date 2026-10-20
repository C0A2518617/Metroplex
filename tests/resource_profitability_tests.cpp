#include "engine/economy/aggregate_economy.h"
#include "engine/world/chunk_world.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace metroplex;
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
bool near(double a, double b) { return std::abs(a - b) <= 1.e-10; }

int main() try {
    world::ChunkWorld world({1'000U, 1U, 0x575354ULL});
    economy::FirmInput firm_input{};
    firm_input.chunk = world.chunks().front().coord();
    firm_input.tax_burden = 0.02;
    firm_input.commercial_tax_burden = 0.03;
    firm_input.industrial_tax_burden = 0.07;
    firm_input.office_tax_burden = 0.11;
    const std::array firm_inputs{firm_input};
    economy::EconomyConfig config{};
    std::array<std::array<economy::FirmAggregateState, economy::FirmIndustryCount>, 4> results{};
    for (unsigned scenario = 0; scenario < 4U; ++scenario) {
        economy::AggregateEconomy city(world, config);
        city.set_firm_inputs(firm_inputs);
        economy::ExternalEconomyState external{};
        external.regional_wage_reference = 0.25;
        city.set_external_economy(external);
        std::vector<economy::IndustryResourceInput> resources(world.chunks().size());
        resources[0].water_demand_by_category = {0.0, 100.0, 80.0};
        resources[0].water_delivered_by_category = scenario == 2U ?
            std::array<double, 3>{} : resources[0].water_demand_by_category;
        resources[0].solid_waste_handling_capacity = scenario == 3U ? 0.0 : 1.e9;
        if (scenario != 0U) city.set_industry_resource_inputs(resources);
        (void)city.tick(0U, economy::EconomyMode::AllHotReference);
        results[scenario] = city.chunk_at(0U).firms;
        double revenue = 0.0, costs = 0.0;
        for (const auto& firm : results[scenario]) {
            const auto tax = firm.sector == economy::FirmSector::Office ? 0.11 :
                firm.sector == economy::FirmSector::Commercial ? 0.03 : 0.07;
            const auto margin = std::clamp((firm.revenue - firm.operating_cost) /
                std::max(1.0, firm.revenue), -1.0, 1.0);
            require(near(firm.profitability, margin), "final accounts profitability mismatch");
            require(near(firm.viability, std::clamp(0.70 + margin * 0.30 - tax * 0.20 + 0.10,
                0.0, 1.0)), "measured resource losses left stale viability");
            require(near(firm.closure_pressure, std::clamp(-margin * config.firm_closure_rate +
                tax * 0.10, 0.0, 1.0)), "measured resource losses left stale closure pressure");
            require(near(firm.expansion_pressure, std::clamp((margin + 0.20) *
                config.firm_expansion_rate + firm.vacancies / std::max(1.0, firm.jobs_available) *
                0.10, 0.0, 1.0)), "measured resource losses left stale expansion pressure");
            revenue += firm.revenue;
            costs += firm.operating_cost;
        }
        require(near(revenue, city.chunk_at(0U).firm_revenue) &&
            near(costs, city.chunk_at(0U).firm_costs), "accounts aggregated twice or lost");
        require(city.validate_invariants(), "economy invariants");
        // Measured resource inputs are derived runtime inputs. Restore the saved
        // state and reapply the same inputs before comparing the next tick.
        economy::AggregateEconomy resumed(world, config);
        require(resumed.restore_persistent_state(city.capture_persistent_state()), "restore economy");
        if (scenario != 0U) resumed.set_industry_resource_inputs(resources);
        (void)city.tick(1U, economy::EconomyMode::AllHotReference);
        (void)resumed.tick(1U, economy::EconomyMode::AllHotReference);
        require(city.state_hash() == resumed.state_hash(), "resource-account continuation changed hash");
    }
    bool water_has_real_effect = false, waste_has_real_effect = false;
    for (std::size_t i = 0; i < economy::FirmIndustryCount; ++i) {
        const auto& old_path = results[0][i];
        const auto& served = results[1][i];
        require(near(old_path.revenue, served.revenue) &&
            near(old_path.operating_cost, served.operating_cost) &&
            near(old_path.viability, served.viability) &&
            near(old_path.closure_pressure, served.closure_pressure) &&
            near(old_path.expansion_pressure, served.expansion_pressure),
            "fully served resources changed the established economy");
        const auto& dry = results[2][i];
        const auto& dirty = results[3][i];
        water_has_real_effect = water_has_real_effect ||
            (dry.revenue < served.revenue && dry.viability < served.viability);
        waste_has_real_effect = waste_has_real_effect ||
            (dirty.operating_cost > served.operating_cost && dirty.viability < served.viability);
    }
    require(water_has_real_effect, "fixture never exercised water-to-viability causality");
    require(waste_has_real_effect, "fixture never exercised waste-to-viability causality");
    std::cout << "Measured resource final accounts and business signals PASS\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
