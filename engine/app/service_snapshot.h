#pragma once

#include "engine/civic/civic_services.h"
#include "engine/power/power_utility.h"
#include "engine/water/water_utility.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <span>

namespace metroplex::app {

enum class ServiceAvailability { Locked, NoDemand, Active };

struct DeliveredService {
    double demand = 0.0;
    double delivered = 0.0;
    double reachable_demand = 0.0;
    ServiceAvailability availability = ServiceAvailability::NoDemand;

    [[nodiscard]] double ratio() const noexcept {
        return availability == ServiceAvailability::Active && demand > 0.0 ?
            std::clamp(delivered / demand, 0.0, 1.0) : 0.0;
    }
    [[nodiscard]] double coverage_ratio() const noexcept {
        return availability == ServiceAvailability::Active && demand > 0.0 ?
            std::clamp(reachable_demand / demand, 0.0, 1.0) : 0.0;
    }
};

struct ProductServiceSnapshot {
    std::array<DeliveredService, 3> utilities{};
    std::array<DeliveredService, civic::CivicServiceTypeCount> civic{};

    [[nodiscard]] double utility_coverage() const noexcept {
        double lowest = 1.0;
        for (const auto& service : utilities) lowest = std::min(lowest, service.ratio());
        return lowest;
    }
    [[nodiscard]] double service_coverage() const noexcept {
        double lowest = utility_coverage();
        // Locked services cannot be built yet; they do not fail earlier
        // progression, but their own status remains locked rather than 100%.
        for (const auto& service : civic)
            if (service.availability != ServiceAvailability::Locked)
                lowest = std::min(lowest, service.ratio());
        return lowest;
    }
};

[[nodiscard]] inline ProductServiceSnapshot product_service_snapshot(
    const power::PowerServiceMetrics& power,
    const water::WaterServiceMetrics& water,
    const water::SewageMetrics& sewage,
    const std::array<civic::CivicServiceSummary, civic::CivicServiceTypeCount>& civic_summaries,
    std::span<const civic::CivicChunkServiceState> civic_chunks,
    bool civic_unlocked,
    std::span<const power::ChunkPowerService> resident_power = {},
    std::span<const water::ChunkUtilityService> resident_water = {}) noexcept {
    ProductServiceSnapshot result{};
    const auto supplied = [](double demand, double delivered) {
        const auto valid_demand = std::max(0.0, demand);
        return DeliveredService{valid_demand, std::max(0.0, delivered), 0.0,
            valid_demand > 0.0 ? ServiceAvailability::Active : ServiceAvailability::NoDemand};
    };
    result.utilities[0] = supplied(power.total_demand, power.delivered);
    result.utilities[1] = supplied(water.total_demand, water.delivered);
    result.utilities[2] = supplied(sewage.generated, sewage.treated);
    if (!resident_power.empty()) {
        double demand = 0.0;
        double delivered = 0.0;
        for (const auto& chunk : resident_power) {
            const double residential = std::max(0.0, chunk.residential_demand);
            demand += residential;
            delivered += residential * std::clamp(chunk.service_ratio, 0.0, 1.0);
        }
        result.utilities[0] = supplied(demand, delivered);
    }
    if (!resident_water.empty()) {
        double water_demand = 0.0;
        double water_delivered = 0.0;
        double sewage_demand = 0.0;
        double sewage_treated = 0.0;
        for (const auto& chunk : resident_water) {
            water_demand += std::max(0.0, chunk.water_demand_by_category[0]);
            water_delivered += std::max(0.0, chunk.water_delivered_by_category[0]);
            sewage_demand += std::max(0.0, chunk.sewage_generated_by_category[0]);
            sewage_treated += std::max(0.0, chunk.sewage_treated_by_category[0]);
        }
        result.utilities[1] = supplied(water_demand, water_delivered);
        result.utilities[2] = supplied(sewage_demand, sewage_treated);
    }
    for (std::size_t kind = 0; kind < result.civic.size(); ++kind) {
        auto& service = result.civic[kind];
        service = supplied(civic_summaries[kind].total_demand,
            civic_summaries[kind].total_delivered);
        if (!civic_unlocked) {
            service.availability = ServiceAvailability::Locked;
            continue;
        }
        for (const auto& chunk : civic_chunks) {
            const double demand = std::max(0.0, chunk.demand[kind]);
            service.reachable_demand += demand *
                std::clamp(chunk.coverage_ratio[kind], 0.0, 1.0);
        }
    }
    return result;
}

} // namespace metroplex::app
