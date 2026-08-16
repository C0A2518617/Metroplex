#include "engine/ui/inspection.h"

#include "engine/ui/production_ui.h"

#include <algorithm>
#include <format>

namespace metroplex::ui {
namespace {

std::string_view building_use_name(building::BuildingUse use) noexcept {
    switch (use) {
    case building::BuildingUse::Residential: return "Residential";
    case building::BuildingUse::Commercial: return "Commercial";
    case building::BuildingUse::Industrial: return "Industrial";
    case building::BuildingUse::Mixed: return "Mixed Use";
    case building::BuildingUse::Office: return "Office";
    }
    return "Unknown";
}

std::string_view lifecycle_name(building::BuildingLifecycleState state) noexcept {
    using enum building::BuildingLifecycleState;
    switch (state) {
    case Vacant: return "Vacant"; case Planned: return "Planned"; case UnderConstruction: return "Under Construction";
    case Active: return "Active"; case Declining: return "Declining"; case Abandoned: return "Abandoned";
    case RedevelopmentCandidate: return "Redevelopment Candidate"; case Demolished: return "Demolished";
    }
    return "Unknown";
}

std::string percent(double value) { return std::format("{:.1f}%", value * 100.0); }
void row(InspectionModel& model, std::string_view label, std::string value) { model.rows.push_back({std::string(label), std::move(value)}); }

} // namespace

void SelectionState::select(SelectionRef selection) noexcept {
    if (current_ == selection) return;
    current_ = selection; ++revision_;
}

void SelectionState::clear() noexcept { if (current_) { current_ = {}; ++revision_; } }

bool SelectionState::validate(const building::ParcelBuildingSystem& buildings,
    const transport::RoadNetworkSource& roads, const rail::RailNetwork& rail_network) noexcept {
    bool valid = true;
    switch (current_.kind) {
    case SelectionKind::None: return false;
    case SelectionKind::Building: valid = buildings.find(building::BuildingReference{current_.id, current_.generation}) != nullptr; break;
    case SelectionKind::Parcel: valid = buildings.find(building::ParcelReference{current_.id, current_.generation}) != nullptr; break;
    case SelectionKind::Road: valid = roads.find_segment(current_.id) != nullptr; break;
    case SelectionKind::RailTrack: valid = std::any_of(rail_network.edges().begin(), rail_network.edges().end(), [this](const auto& value) { return value.id == current_.id; }); break;
    case SelectionKind::Station: valid = std::any_of(rail_network.stations().begin(), rail_network.stations().end(), [this](const auto& value) { return value.id == current_.id; }); break;
    case SelectionKind::Depot: valid = std::any_of(rail_network.depots().begin(), rail_network.depots().end(), [this](const auto& value) { return value.id == current_.id; }); break;
    case SelectionKind::Service: valid = std::any_of(rail_network.services().begin(), rail_network.services().end(), [this](const auto& value) { return value.id == current_.id; }); break;
    case SelectionKind::Utility: case SelectionKind::Civic: case SelectionKind::Municipality: valid = current_.id != 0U; break;
    }
    if (!valid) clear();
    return valid;
}

InspectionModel inspect_building(const building::BuildingEntity& entity, const building::ParcelRecord* parcel,
    const building::ParcelDevelopmentInput* environment) {
    InspectionModel result{{SelectionKind::Building, entity.id, entity.generation},
        "Building " + std::to_string(entity.id), std::string(building_use_name(entity.land_use)), {}, {}, true};
    row(result, "Lifecycle", std::string(lifecycle_name(entity.lifecycle)));
    row(result, "Floors", std::to_string(entity.floor_count));
    row(result, "Floor area", format_compact_number(entity.floor_area));
    row(result, "Residential", format_compact_number(entity.residential_occupancy) + " / " + format_compact_number(entity.residential_capacity));
    row(result, "Employment", format_compact_number(entity.employment_occupancy) + " / " + format_compact_number(entity.employment_capacity));
    row(result, "Condition", percent(entity.condition));
    row(result, "Tax base", format_money(entity.tax_base_contribution));
    row(result, "Age", format_compact_number(static_cast<double>(entity.age_ticks)) + " ticks");
    if (parcel != nullptr) {
        row(result, "Parcel", std::to_string(parcel->id));
        row(result, "Road access", percent(parcel->road_access));
    }
    if (entity.lifecycle == building::BuildingLifecycleState::Declining || entity.lifecycle == building::BuildingLifecycleState::Abandoned) {
        result.reasons.push_back({"Building viability is falling", "Low occupancy or poor condition", "Improve access and services, or allow redevelopment", NotificationSeverity::Warning});
    }
    if (environment != nullptr) {
        const auto minimum_utility = *std::min_element(environment->utility_service.begin(), environment->utility_service.end());
        row(result, "Utility service", percent(minimum_utility));
        row(result, "Accessibility", percent(environment->accessibility));
        row(result, "Land value", percent(environment->land_value));
        if (minimum_utility < 0.35) result.reasons.push_back({"Development is constrained", "Utility service is below the development threshold", "Expand utility coverage or capacity", NotificationSeverity::Critical});
        if (environment->accessibility < 0.25) result.reasons.push_back({"Occupancy demand is weak", "The parcel has poor transport accessibility", "Connect the parcel to roads or rail", NotificationSeverity::Warning});
    }
    return result;
}

InspectionModel inspect_parcel(const building::ParcelRecord& parcel) {
    InspectionModel result{{SelectionKind::Parcel, parcel.id, parcel.generation}, "Parcel " + std::to_string(parcel.id),
        std::string(building_use_name(parcel.land_use)), {}, {}, true};
    row(result, "Area", format_precise_number(parcel.area, 1U));
    row(result, "Road access", percent(parcel.road_access));
    row(result, "Terrain suitability", percent(parcel.terrain_suitability));
    row(result, "Water exclusion", percent(parcel.water_exclusion));
    row(result, "Road", parcel.road_id == 0U ? "None" : std::to_string(parcel.road_id));
    if (parcel.road_access < 0.10) result.reasons.push_back({"Parcel cannot develop", "No usable road frontage", "Build a road along the parcel", NotificationSeverity::Warning});
    if (parcel.water_exclusion > 0.50) result.reasons.push_back({"Parcel cannot develop", "Too much of the parcel is water", "Choose another site", NotificationSeverity::Warning});
    return result;
}

InspectionModel inspect_road(const transport::RoadSourceSegment& segment, double length, double passenger_flow,
    double freight_flow, double volume_capacity) {
    InspectionModel result{{SelectionKind::Road, segment.id, 0U}, "Road " + std::to_string(segment.id), "Road segment", {}, {}, true};
    row(result, "Profile", segment.profile == transport::RoadProfile::Local ? "Local" : segment.profile == transport::RoadProfile::Collector ? "Collector" : segment.profile == transport::RoadProfile::Arterial ? "Arterial" : "Highway");
    row(result, "Length", format_precise_number(length, 1U)); row(result, "Capacity", format_compact_number(segment.capacity));
    row(result, "Passenger flow", format_compact_number(passenger_flow)); row(result, "Freight flow", format_compact_number(freight_flow));
    row(result, "Volume / capacity", percent(volume_capacity));
    if (volume_capacity > 1.0) result.reasons.push_back({"Road is congested", "Traffic demand exceeds practical capacity", "Add capacity or provide an alternate route", NotificationSeverity::Critical});
    return result;
}

InspectionModel inspect_station(const rail::RailStation& station, std::span<const rail::RailService> services) {
    InspectionModel result{{SelectionKind::Station, station.id, 0U}, station.name, "Rail station", {}, {}, true};
    row(result, "Platforms", std::to_string(station.platforms)); row(result, "Access", percent(station.access));
    row(result, "Usage / hour", format_compact_number(station.usage)); row(result, "Waiting passengers", format_compact_number(station.waiting_passengers));
    const auto calls = std::count_if(services.begin(), services.end(), [&station](const auto& service) { return std::find(service.stops.begin(), service.stops.end(), station.id) != service.stops.end(); });
    row(result, "Services", std::to_string(calls));
    if (station.waiting_passengers > station.passenger_capacity) result.reasons.push_back({"Station is over capacity", "Waiting passengers exceed platform throughput", "Increase service frequency or station capacity", NotificationSeverity::Critical});
    return result;
}

InspectionModel inspect_depot(const rail::RailDepot& depot, std::span<const rail::RailService> services) {
    InspectionModel result{{SelectionKind::Depot, depot.id, 0U}, "Depot " + std::to_string(depot.id), "Rail depot", {}, {}, true};
    row(result, "Trainset capacity", std::to_string(depot.trainset_capacity)); row(result, "Available trainsets", std::to_string(depot.trainset_capacity - std::min(depot.trainset_capacity, depot.assigned_trainsets)));
    row(result, "Assigned services", std::to_string(std::count_if(services.begin(), services.end(), [&depot](const auto& service) { return service.depot_id == depot.id; })));
    return result;
}

InspectionModel inspect_service(const rail::RailService& service) {
    InspectionModel result{{SelectionKind::Service, service.id, 0U}, service.name, "Rail service", {}, {}, true};
    row(result, "Pattern", service.type == rail::RailServiceType::Rapid ? "Rapid" : service.type == rail::RailServiceType::Express ? "Express" : service.type == rail::RailServiceType::Freight ? "Freight" : "Local");
    row(result, "Stops", std::to_string(service.stops.size())); row(result, "Trainsets", std::to_string(service.assigned_trainsets));
    row(result, "Headway", format_precise_number(service.headway_minutes, 1U) + " min"); row(result, "Frequency", format_precise_number(service.frequency_per_hour, 1U) + " / hr");
    row(result, "Capacity", format_compact_number(service.capacity_per_hour)); row(result, "Ridership", format_compact_number(service.ridership_per_hour));
    row(result, "Load", percent(service.load_factor)); row(result, "Operating cost", format_money(service.operating_cost_per_hour) + " / hr");
    if (service.load_factor > 1.0) result.reasons.push_back({"Passengers are left behind", "Service demand exceeds assigned capacity", "Assign more trainsets or use a faster pattern", NotificationSeverity::Critical});
    return result;
}

InspectionModel inspect_municipality(const regional::MunicipalityDefinition& municipality, const regional::MunicipalityDiagnostics* diagnostics) {
    const std::string name(municipality.name.data());
    InspectionModel result{{SelectionKind::Municipality, municipality.id, 0U}, name, "Municipality", {}, {}, true};
    row(result, "Property tax", percent(municipality.property_tax_rate)); row(result, "Income tax", percent(municipality.income_tax_rate)); row(result, "Sales tax", percent(municipality.sales_tax_rate));
    if (diagnostics != nullptr) {
        row(result, "Population", format_compact_number(static_cast<double>(diagnostics->population))); row(result, "Employment", format_compact_number(diagnostics->employment));
        row(result, "Unemployment", percent(diagnostics->unemployment)); row(result, "Fiscal balance", format_money(diagnostics->fiscal_balance));
        row(result, "Accessibility", percent(diagnostics->accessibility));
        if (diagnostics->fiscal_balance < 0.0) result.reasons.push_back({"Municipality is running a deficit", "Expenditure exceeds revenue", "Review tax rates and service budgets", NotificationSeverity::Warning});
    }
    return result;
}

} // namespace metroplex::ui
