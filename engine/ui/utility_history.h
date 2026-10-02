#pragma once
#include "engine/ui/data_visualization.h"
#include "engine/power/power_utility.h"
#include "engine/water/water_utility.h"
#include "engine/simulation/solid_waste.h"
#include <algorithm>

namespace metroplex::ui {
// Snapshot the same solved networks and resident-equivalent waste model used
// by gameplay. Values are instantaneous monthly samples, not monthly totals;
// power capacity/dispatch include any external import source in the network.
inline void record_utility_diagnostics(
    std::array<double, HistoryMetricCount>& history,
    const power::PowerServiceMetrics& p, const water::WaterServiceMetrics& w,
    const water::SewageMetrics& s, std::span<const water::SewageTreatment> treatments,
    double population, double landfill, double incinerator,
    const simulation::SolidWasteState* waste = nullptr) {
    double residential = 0.0, services = 0.0, industrial = 0.0;
    for (const auto& demand : p.demand_services) {
        residential += demand.residential;
        services += demand.services;
        industrial += demand.manufacturing;
    }
    double collection = 0.0, treatment = 0.0;
    for (const auto& facility : treatments) {
        if (!facility.active) continue;
        collection += std::max(0.0, facility.collection_capacity >= 0.0 ?
            facility.collection_capacity : facility.capacity);
        treatment += std::max(0.0, facility.treatment_capacity >= 0.0 ?
            facility.treatment_capacity : facility.capacity);
    }
    const auto fulfillment = [](double supplied, double demand) {
        return demand > 0.0 ? std::clamp(supplied / demand, 0.0, 1.0) * 100.0 : 100.0;
    };
    history[static_cast<std::size_t>(HistoryMetric::PowerCapacity)] = p.available_generation;
    history[static_cast<std::size_t>(HistoryMetric::PowerGeneration)] = p.dispatched_generation;
    history[static_cast<std::size_t>(HistoryMetric::PowerConsumption)] = p.delivered;
    history[static_cast<std::size_t>(HistoryMetric::PowerDemand)] = p.total_demand;
    history[static_cast<std::size_t>(HistoryMetric::PowerShortage)] = p.unserved;
    history[static_cast<std::size_t>(HistoryMetric::PowerUnused)] = p.unused_generation;
    history[static_cast<std::size_t>(HistoryMetric::PowerResidentialDemand)] = residential;
    history[static_cast<std::size_t>(HistoryMetric::PowerServicesDemand)] = services;
    history[static_cast<std::size_t>(HistoryMetric::PowerIndustrialDemand)] = industrial;
    history[static_cast<std::size_t>(HistoryMetric::WaterCapacity)] = w.available_supply;
    history[static_cast<std::size_t>(HistoryMetric::WaterConsumption)] = w.delivered;
    history[static_cast<std::size_t>(HistoryMetric::WaterDemand)] = w.total_demand;
    history[static_cast<std::size_t>(HistoryMetric::WaterShortage)] = w.unmet_demand;
    history[static_cast<std::size_t>(HistoryMetric::WaterSourceCapacity)] = w.raw_source_capacity;
    history[static_cast<std::size_t>(HistoryMetric::WaterTreatmentCapacity)] = w.treatment_capacity;
    history[static_cast<std::size_t>(HistoryMetric::SewageGenerated)] = s.generated;
    history[static_cast<std::size_t>(HistoryMetric::SewageCollected)] = s.collected;
    history[static_cast<std::size_t>(HistoryMetric::SewageTreated)] = s.treated;
    history[static_cast<std::size_t>(HistoryMetric::SewageUnhandled)] = s.unhandled;
    history[static_cast<std::size_t>(HistoryMetric::SewageCollectionCapacity)] = collection;
    history[static_cast<std::size_t>(HistoryMetric::SewageTreatmentCapacity)] = treatment;
    history[static_cast<std::size_t>(HistoryMetric::WasteGenerated)] = population;
    history[static_cast<std::size_t>(HistoryMetric::WasteCapacity)] = landfill + incinerator;
    history[static_cast<std::size_t>(HistoryMetric::WasteProcessed)] = std::min(population, landfill + incinerator);
    history[static_cast<std::size_t>(HistoryMetric::WasteUnprocessed)] = std::max(0.0, population - landfill - incinerator);
    history[static_cast<std::size_t>(HistoryMetric::WasteLandfillCapacity)] = landfill;
    history[static_cast<std::size_t>(HistoryMetric::WasteIncineratorCapacity)] = incinerator;
    history[static_cast<std::size_t>(HistoryMetric::PowerServiceRate)] = fulfillment(p.delivered, p.total_demand);
    history[static_cast<std::size_t>(HistoryMetric::WaterServiceRate)] = fulfillment(w.delivered, w.total_demand);
    history[static_cast<std::size_t>(HistoryMetric::SewageServiceRate)] = fulfillment(s.treated, s.generated);
    history[static_cast<std::size_t>(HistoryMetric::WasteServiceRate)] = fulfillment(landfill + incinerator, population);
    history[static_cast<std::size_t>(HistoryMetric::PowerLineLoad)] = p.max_line_utilization * 100.0;
    history[static_cast<std::size_t>(HistoryMetric::WaterPipeLoad)] = w.max_pipe_utilization * 100.0;
    history[static_cast<std::size_t>(HistoryMetric::PowerUnservedPopulation)] = static_cast<double>(p.unserved_population);
    history[static_cast<std::size_t>(HistoryMetric::WaterUnservedPopulation)] = static_cast<double>(w.unserved_population);
    if (waste) {
        if (!waste->initialized) {
            // No solved interval exists yet. Zero would claim that a populated
            // city generated no waste or had a measured 100% disposal rate.
            constexpr std::array missing{HistoryMetric::WasteGenerated, HistoryMetric::WasteCapacity,
                HistoryMetric::WasteProcessed, HistoryMetric::WasteUnprocessed, HistoryMetric::WasteLandfillCapacity,
                HistoryMetric::WasteIncineratorCapacity, HistoryMetric::WasteServiceRate,
                HistoryMetric::WasteBacklog, HistoryMetric::WasteLandfillRemaining};
            for (const auto metric : missing) history[static_cast<std::size_t>(metric)] = -1.0;
            return;
        }
        constexpr auto scale = 1.0 / simulation::waste_tonnes_per_resident_day;
        history[static_cast<std::size_t>(HistoryMetric::WasteGenerated)] = waste->generated_per_day * scale;
        history[static_cast<std::size_t>(HistoryMetric::WasteCapacity)] = (waste->landfill_per_day + waste->incinerator_per_day) * scale;
        history[static_cast<std::size_t>(HistoryMetric::WasteProcessed)] = waste->disposed_per_day * scale;
        history[static_cast<std::size_t>(HistoryMetric::WasteUnprocessed)] = std::max(0.0, waste->generated_per_day - waste->disposed_per_day) * scale;
        history[static_cast<std::size_t>(HistoryMetric::WasteLandfillCapacity)] = waste->landfill_per_day * scale;
        history[static_cast<std::size_t>(HistoryMetric::WasteIncineratorCapacity)] = waste->incinerator_per_day * scale;
        history[static_cast<std::size_t>(HistoryMetric::WasteServiceRate)] = fulfillment(waste->disposed_per_day, waste->generated_per_day);
        history[static_cast<std::size_t>(HistoryMetric::WasteBacklog)] = waste->uncollected_tonnes + waste->collected_stock_tonnes + waste->ash_tonnes;
        history[static_cast<std::size_t>(HistoryMetric::WasteLandfillRemaining)] = waste->landfill_remaining_tonnes;
    }
}
} // namespace metroplex::ui

namespace metroplex::ui {
inline void record_utility_finance(std::array<double,HistoryMetricCount>& history,
    const power::PowerServiceMetrics& power, std::uint64_t import_id,
    const std::array<double,6>& costs, double billed) {
    double imported=0, import_capacity=0;
    for (const auto& source:power.generator_dispatch) if(source.id==import_id) {
        imported+=source.dispatched; import_capacity+=source.capacity;
    }
    history[static_cast<std::size_t>(HistoryMetric::PowerLocalCapacity)]=std::max(0.0,power.available_generation-import_capacity);
    history[static_cast<std::size_t>(HistoryMetric::PowerImportCapacity)]=import_capacity;
    history[static_cast<std::size_t>(HistoryMetric::PowerLocalGeneration)]=std::max(0.0,power.dispatched_generation-imported);
    history[static_cast<std::size_t>(HistoryMetric::PowerImported)]=imported;
    constexpr std::array metrics{HistoryMetric::PowerOperatingCost,HistoryMetric::WaterOperatingCost,
        HistoryMetric::SewageOperatingCost,HistoryMetric::WasteOperatingCost,HistoryMetric::UtilityParkCost,HistoryMetric::UtilityImportCost};
    for(std::size_t i=0;i<costs.size();++i) history[static_cast<std::size_t>(metrics[i])]=costs[i];
    history[static_cast<std::size_t>(HistoryMetric::UtilityBilledCost)]=billed;
}
}
