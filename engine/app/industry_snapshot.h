#pragma once
#include "engine/economy/aggregate_economy.h"
#include <array>
#include <charconv>
#include <cmath>
#include <string>
#include <string_view>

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
    std::string out;
    out.reserve(2048);
    const auto push_double = [&](double value) {
        if (!std::isfinite(value)) { out += '0'; return; }
        char buf[48];
        const auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf), value, std::chars_format::general, 6);
        if (ec == std::errc()) out.append(buf, static_cast<std::size_t>(ptr - buf));
        else out += '0';
    };
    const auto push_uint = [&](unsigned value) {
        char buf[24];
        const auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf), value);
        out.append(buf, static_cast<std::size_t>(ptr - buf));
    };
    const auto push_quoted = [&](std::string_view text) {
        out += '"';
        for (const char c : text) {
            if (c == '"' || c == '\\') out += '\\';
            out += c;
        }
        out += '"';
    };
    out += "{\"phase\":"; push_uint(static_cast<unsigned>(cycle.phase));
    out += ",\"growth\":"; push_double(cycle.growth);
    out += ",\"demand\":"; push_double(cycle.demand_multiplier);
    out += ",\"localProcurement\":"; push_double(cycle.local_procurement_share);
    out += ",\"publicConstruction\":"; push_double(cycle.realized_public_construction);
    out += ",\"privateConstruction\":"; push_double(cycle.realized_private_construction);
    out += ",\"gpuMarket\":{\"price\":"; push_double(gpu_price_weight > 0.0 ? gpu_price_value / gpu_price_weight : 1.0);
    out += ",\"supply\":"; push_double(gpu_supply);
    out += ",\"inventory\":"; push_double(gpu_inventory);
    out += ",\"investment\":"; push_double(gpu_investment);
    out += "},\"totals\":[";
    push_double(data.city_gross_product); out += ',';
    push_double(data.city_employment); out += ',';
    push_double(data.city_business_tax_revenue); out += ',';
    push_double(data.city_exports);
    out += "],\"industries\":[";
    for (std::size_t i = 0; i < economy::FirmIndustryCount; ++i) {
        if (i) out += ',';
        out += "{\"name\":";
        push_quoted(economy::firm_industry_name(static_cast<economy::FirmIndustry>(i)));
        out += ",\"values\":[";
        push_double(data.gross_product[i]); out += ',';
        push_double(data.employment[i]); out += ',';
        push_double(data.business_tax_revenue[i]); out += ',';
        push_double(data.exports[i]);
        out += "]}";
    }
    out += "]}";
    return out;
}
}
