#pragma once
#include "engine/economy/aggregate_economy.h"
#include <iomanip>
#include <sstream>

namespace metroplex::app {
inline std::string industry_snapshot_json(const economy::AggregateEconomy& aggregate,
    std::array<double, economy::FirmSectorCount> business_taxes) {
    const auto data = aggregate.industry_dependency_statistics(business_taxes);
    const auto& cycle = aggregate.cycle_state();
    double gpu_price_value = 0.0, gpu_price_weight = 0.0;
    double gpu_supply = 0.0, gpu_inventory = 0.0, gpu_investment = 0.0;
    for (const auto& market : aggregate.gpu_markets()) {
        if (!market.initialized) continue;
        const double weight = market.demand + market.gpu_output;
        gpu_price_value += market.price * weight;
        gpu_price_weight += weight;
        gpu_supply += market.gpu_output;
        gpu_inventory += market.gpu_inventory;
        gpu_investment += market.investment_spending;
    }
    std::ostringstream out;
    out << "{\"phase\":" << static_cast<unsigned>(cycle.phase)
        << ",\"growth\":" << cycle.growth << ",\"demand\":" << cycle.demand_multiplier
        << ",\"localProcurement\":" << cycle.local_procurement_share
        << ",\"publicConstruction\":" << cycle.realized_public_construction
        << ",\"privateConstruction\":" << cycle.realized_private_construction
        << ",\"gpuMarket\":{\"price\":" << (gpu_price_weight > 0.0 ? gpu_price_value / gpu_price_weight : 1.0)
        << ",\"supply\":" << gpu_supply << ",\"inventory\":" << gpu_inventory
        << ",\"investment\":" << gpu_investment << '}'
        << ",\"totals\":[" << data.city_gross_product << ',' << data.city_employment << ','
        << data.city_business_tax_revenue << ',' << data.city_exports << "],\"industries\":[";
    for (std::size_t i = 0; i < economy::FirmIndustryCount; ++i) {
        if (i) out << ',';
        out << "{\"name\":" << std::quoted(std::string(economy::firm_industry_name(static_cast<economy::FirmIndustry>(i))))
            << ",\"values\":[" << data.gross_product[i] << ',' << data.employment[i] << ','
            << data.business_tax_revenue[i] << ',' << data.exports[i] << "]}";
    }
    out << "]}";
    return out.str();
}
}
