#include "engine/ui/inspection.h"
#include "engine/ui/locale_catalog.h"
#include "engine/assets/business_identity.h"
#include "engine/rail/station_island_concourse.h"

#include "engine/ui/production_ui.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <format>
#include <numbers>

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
void advanced_row(InspectionModel& model, std::string_view label, std::string value) {
    model.advanced_rows.push_back({std::string(label), std::move(value)});
}

std::uint64_t name_mix(std::uint64_t value) noexcept {
    value += 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}

} // namespace

std::string display_district_name(double x, double z,
    regional::MunicipalityId municipality) {
    static constexpr std::array<std::string_view, 14> names{
        "大町", "桜丘", "青葉台", "若葉", "新川", "高砂", "港町",
        "東雲", "西原", "南町", "北町", "松原", "旭町", "中央"};
    const auto grid_x = static_cast<std::int64_t>(std::floor(x / 420.0));
    const auto grid_z = static_cast<std::int64_t>(std::floor(z / 420.0));
    const auto seed = name_mix(static_cast<std::uint64_t>(grid_x) ^
        std::rotl(static_cast<std::uint64_t>(grid_z), 23) ^
        std::rotl(static_cast<std::uint64_t>(municipality), 41));
    return std::string(names[seed % names.size()]);
}

std::string display_road_name(const transport::RoadSourceSegment& segment,
    const transport::RoadNetworkSource& roads) {
    static constexpr std::array<std::string_view, 18> stems{
        "金満", "青葉", "桜", "若葉", "朝日", "けやき", "新川", "高砂", "松風",
        "山手", "港", "銀座", "中央", "大町", "すずらん", "白樺", "希望", "みどり"};
    const auto* from = roads.find_node(segment.from_node);
    const auto* to = roads.find_node(segment.to_node);
    std::uint64_t seed = name_mix(segment.id);
    if (from != nullptr && to != nullptr) {
        double dx = to->position.x - from->position.x;
        double dz = to->position.y - from->position.y;
        const double length = std::hypot(dx, dz);
        if (length > 0.001) {
            if (dx < 0.0 || (std::abs(dx) < 0.001 && dz < 0.0)) {
                dx = -dx;
                dz = -dz;
            }
            const double direction = std::atan2(dz, dx);
            const double normalized = direction < 0.0 ?
                direction + std::numbers::pi : direction;
            const auto direction_bucket = static_cast<std::int64_t>(std::llround(
                normalized / std::numbers::pi * 12.0)) % 12;
            const double middle_x = (from->position.x + to->position.x) * 0.5;
            const double middle_z = (from->position.y + to->position.y) * 0.5;
            const double normal_x = -dz / length;
            const double normal_z = dx / length;
            const auto offset_bucket = static_cast<std::int64_t>(std::llround(
                (middle_x * normal_x + middle_z * normal_z) / 24.0));
            seed = name_mix(static_cast<std::uint64_t>(direction_bucket) ^
                std::rotl(static_cast<std::uint64_t>(offset_bucket), 29));
        }
    }
    const auto suffix = segment.profile == transport::RoadProfile::HighCapacity ?
        std::string_view{"バイパス"} :
        segment.profile == transport::RoadProfile::Arterial ?
            std::string_view{"大通り"} :
            segment.profile == transport::RoadProfile::Collector ?
                std::string_view{"街道"} : std::string_view{"通り"};
    return std::string(stems[seed % stems.size()]) + std::string(suffix);
}

std::string display_building_name(const building::BuildingEntity& building,
    std::string_view district, const assets::AssetDocument* authored) {
    if(authored && authored->provenance.starts_with("Metroplex metropolitan architecture"))
        return authored->name;
    if (authored && building.land_use != building::BuildingUse::Residential) {
        const auto signed_name = assets::signed_building_name(*authored);
        if (!signed_name.empty()) return signed_name;
    }
    const auto seed = name_mix(building.variation_seed != 0U ?
        building.variation_seed : building.id);
    const std::string place{district};
    using building::BuildingUse;
    switch (building.land_use) {
    case BuildingUse::Residential:
        if (building.floor_count >= 6U) {
            switch ((seed >> 11U) % 7U) {
            case 0U: return "ニューパレス" + place;
            case 1U: return place + "レジデンス";
            case 2U: return place + "タワー";
            case 3U: return "グランド" + place;
            case 4U: return "パークサイド" + place;
            case 5U: return place + "ガーデンズ";
            default: return place + "シティ";
            }
        }
        switch ((seed >> 11U) % 7U) {
        case 0U: return place + "ハイツ";
        case 1U: return "メゾン" + place;
        case 2U: return place + "コーポ";
        case 3U: return place + "荘";
        case 4U: return place + "ヴィラ";
        case 5U: return "ニューパレス" + place;
        default: return place + "レジデンス";
        }
    case BuildingUse::Commercial:
        switch ((seed >> 11U) % 6U) {
        case 0U: return place + "プラザ";
        case 1U: return place + "モール";
        case 2U: return place + "商店街";
        case 3U: return place + "マート";
        case 4U: return place + "スクエア";
        default: return "セントラル" + place;
        }
    case BuildingUse::Industrial:
        switch ((seed >> 11U) % 6U) {
        case 0U: return place + "製作所";
        case 1U: return place + "物流センター";
        case 2U: return "東都" + place + "工業";
        case 3U: return place + "テクノ";
        case 4U: return place + "倉庫";
        default: return "メトロ" + place + "工場";
        }
    case BuildingUse::Office:
        switch ((seed >> 11U) % 6U) {
        case 0U: return place + "センタービル";
        case 1U: return place + "スクエア";
        case 2U: return "メトロ" + place + "ビル";
        case 3U: return place + "オフィス";
        case 4U: return place + "ゲート";
        default: return "セントラル" + place;
        }
    case BuildingUse::Mixed:
        switch ((seed >> 11U) % 6U) {
        case 0U: return place + "テラス";
        case 1U: return place + "ゲート";
        case 2U: return place + "スクエア";
        case 3U: return place + "コート";
        case 4U: return place + "プレイス";
        default: return "グランド" + place;
        }
    }
    return "建物" + std::to_string(building.id);
}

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
    case SelectionKind::Building: {
        const auto* entity=buildings.find(building::BuildingReference{current_.id, current_.generation});
        valid=entity && entity->lifecycle!=building::BuildingLifecycleState::Demolished &&
            entity->lifecycle!=building::BuildingLifecycleState::Vacant &&
            entity->lifecycle!=building::BuildingLifecycleState::Planned;
        break;
    }
    case SelectionKind::Parcel: valid = buildings.find(building::ParcelReference{current_.id, current_.generation}) != nullptr; break;
    case SelectionKind::Road: valid = roads.find_segment(current_.id) != nullptr; break;
    case SelectionKind::RailTrack: valid = std::any_of(rail_network.edges().begin(), rail_network.edges().end(), [this](const auto& value) { return value.id == current_.id; }); break;
    case SelectionKind::Station: valid = std::any_of(rail_network.stations().begin(), rail_network.stations().end(), [this](const auto& value) { return value.id == current_.id; }); break;
    case SelectionKind::Depot: valid = std::any_of(rail_network.depots().begin(), rail_network.depots().end(), [this](const auto& value) { return value.id == current_.id; }); break;
    case SelectionKind::Service: valid = std::any_of(rail_network.services().begin(), rail_network.services().end(), [this](const auto& value) { return value.id == current_.id; }); break;
    case SelectionKind::Utility: case SelectionKind::Civic: case SelectionKind::Municipality:
    case SelectionKind::Vehicle: case SelectionKind::Pedestrian: case SelectionKind::Tree: valid = current_.id != 0U; break;
    }
    if (!valid) clear();
    return valid;
}

InspectionModel inspect_building(const building::BuildingEntity& entity, const building::ParcelRecord* parcel,
    const building::ParcelDevelopmentInput* environment, std::uint8_t utility_access, std::array<double,3> utility_rates,
    std::string_view language) {
    const bool english = !is_japanese_language(language);
    building::ParcelDevelopmentInput connected_environment{};
    if (environment && (utility_access != 7 || utility_rates[0]>=0)) {
        connected_environment = *environment;
        if (utility_rates[0]>=0) for(unsigned i=0;i<3;++i) connected_environment.utility_service[i]=utility_rates[i];
        for (unsigned i = 0; i < 3; ++i) if (!(utility_access & (1U << i))) connected_environment.utility_service[i] = 0;
        connected_environment.utility_capacity=std::min({connected_environment.utility_service[0],
            connected_environment.utility_service[1],connected_environment.utility_service[2]});
        environment = &connected_environment;
    }
    InspectionModel result{{SelectionKind::Building, entity.id, entity.generation},
        "Building " + std::to_string(entity.id), std::string(building_use_name(entity.land_use)), {}, {}, true};
    row(result, "Lifecycle", std::string(lifecycle_name(entity.lifecycle)));
    row(result, "Floors", std::to_string(entity.floor_count));
    row(result, "Floor area", format_compact_number(entity.floor_area));
    row(result, "Residential", format_compact_number(entity.residential_occupancy) + " / " + format_compact_number(entity.residential_capacity));
    row(result, "Employment", format_compact_number(entity.employment_occupancy) + " / " + format_compact_number(entity.employment_capacity));
    row(result, "Condition", percent(entity.condition));
    row(result, "Tax base", format_money(entity.tax_base_contribution, english));
    row(result, "Age", format_compact_number(static_cast<double>(entity.age_ticks)) + " ticks");
    if (parcel != nullptr) {
        row(result, "Parcel", std::to_string(parcel->id));
        row(result, "Road access", percent(parcel->road_access));
        row(result, "Zoning density limit", parcel->maximum_density == building::DevelopmentDensity::Low ? "Low" :
            parcel->maximum_density == building::DevelopmentDensity::Medium ? "Medium" : "High");
        if (entity.development_level < parcel->maximum_density)
            result.reasons.push_back({"Higher density is permitted, not guaranteed", "Demand, land value and access determine development", "Improve demand and access, then allow time for redevelopment", NotificationSeverity::Info});
        if (entity.development_level > parcel->maximum_density)
            result.reasons.push_back({"Existing building exceeds the new zoning limit", "Repainting does not demolish occupied buildings", "The new density limit applies to future development", NotificationSeverity::Info});
    }
    if (entity.lifecycle == building::BuildingLifecycleState::Declining || entity.lifecycle == building::BuildingLifecycleState::Abandoned) {
        result.reasons.push_back({"Building viability is falling", "Low occupancy or poor condition", "Improve access and services, or allow redevelopment", NotificationSeverity::Warning});
    }
    if (environment != nullptr) {
        const auto minimum_utility = *std::min_element(environment->utility_service.begin(), environment->utility_service.end());
        row(result, "Utility service", percent(minimum_utility));
        row(result, "Accessibility", percent(environment->accessibility));
        row(result, "Land value", percent(environment->land_value_for(entity.land_use)));
        const auto use = std::min(static_cast<std::size_t>(entity.land_use),
            building::BuildingUseCount - 1U);
        advanced_row(result, "Demand", percent(environment->demand[use]));
        advanced_row(result, "Area vacancy", percent(environment->vacancy[use]));
        advanced_row(result, "Committed vacancy", percent(environment->committed_vacancy[use]));
        if (parcel != nullptr)
            advanced_row(result, "Development pressure", percent(parcel->development_pressure[use]));
        advanced_row(result, "Operating viability", percent(entity.operating_viability));
        advanced_row(result, "Passenger accessibility", percent(environment->accessibility));
        advanced_row(result, "Rail accessibility", percent(environment->rail_accessibility));
        advanced_row(result, "Freight accessibility", percent(environment->freight_accessibility));
        advanced_row(result, "Power reliability", percent(environment->utility_service[0]));
        advanced_row(result, "Water reliability", percent(environment->utility_service[1]));
        advanced_row(result, "Sewage reliability", percent(environment->utility_service[2]));
        advanced_row(result, "Utility capacity", percent(environment->utility_capacity));
        advanced_row(result, "Civic quality", percent(environment->civic_quality));
        advanced_row(result, "Tax burden", percent(environment->tax_burden_for(entity.land_use)));
        advanced_row(result, "Available floor space",
            format_compact_number(environment->available_floor_space[use]));
        if (minimum_utility < 0.35) result.reasons.push_back({"Development is constrained", "Utility service is below the development threshold", "Expand utility coverage or capacity", NotificationSeverity::Critical});
        if (environment->accessibility < 0.25) result.reasons.push_back({"Occupancy demand is weak", "The parcel has poor transport accessibility", "Connect the parcel to roads or rail", NotificationSeverity::Warning});
    }
    // A drawn utility line is not proof of service at the selected road.
    // Use the same road mask/rates as development; report unknown data honestly.
    constexpr std::array<std::pair<std::string_view, std::string_view>, 3> utility_names{
        {{"電気", "Power"}, {"上水", "Water"}, {"下水", "Sewage"}}
    };
    for (unsigned kind = 0; kind < utility_names.size(); ++kind) {
        const std::string name{english ? utility_names[kind].second : utility_names[kind].first};
        if (parcel == nullptr) {
            row(result, name, english ? "Connection & supply unverified (no road data)" : "接続・供給率未確認（道路情報なし）");
        } else if (!(utility_access & (1U << kind))) {
            row(result, name, english ? "Disconnected / District supply 0%" : "未接続 / 地区供給率 0%");
            result.reasons.push_back({english ? name + " is disconnected" : name + "が未接続です",
                english ? "No valid utility path reaches this road district" : "この道路地区へ有効な供給経路が届いていません",
                english ? "Connect to a serviced road district or run a trunk from an active producer to this road. Sewage also requires a collection path."
                    : "供給済みの道路地区につなぐか、稼働中の供給源から幹線の端点をこの道路につないでください。下水も別途必要です",
                NotificationSeverity::Critical});
        } else if (environment == nullptr ||
            !std::isfinite(environment->utility_service[kind]) ||
            environment->utility_service[kind] < 0.0 || environment->utility_service[kind] > 1.0) {
            row(result, name, english ? "Connected / District supply unverified" : "接続経路あり / 地区供給率未確認");
        } else {
            const double service = environment->utility_service[kind];
            row(result, name, (english ? "Connected / District supply " : "接続済み / 地区供給率 ") + percent(service));
            if (service < 0.99999) {
                result.reasons.push_back({english ? name + " supply is insufficient" : name + "の供給が不足しています",
                    english ? "Connected, but district supply coverage is " + percent(service)
                        : "接続経路はありますが、地区への供給率は " + percent(service) + " です",
                    english ? "Check producer capacity and trunk bottlenecks. Water requires treatment capacity; sewage requires treatment plants."
                        : "供給源の稼働と容量、幹線の容量を確認してください。上水は浄水能力、下水は処理能力も必要です",
                    service < 0.35 ? NotificationSeverity::Critical : NotificationSeverity::Warning});
            }
        }
    }
    if (parcel != nullptr && (utility_access & 7U) != 7U)
        row(result, english ? "Utilities required for growth" : "発展に必要な供給",
            english ? "Power, water, and sewage are all required" : "電気・上水・下水の3系統すべてが必要です");
    advanced_row(result, "Construction cost", format_money(entity.construction_cost, english));
    advanced_row(result, "Asset ID", std::to_string(entity.asset_id));
    advanced_row(result, "Building generation", std::to_string(entity.generation));
    advanced_row(result, "Variation seed", std::to_string(entity.variation_seed));
    return result;
}

InspectionModel inspect_parcel(const building::ParcelRecord& parcel) {
    InspectionModel result{{SelectionKind::Parcel, parcel.id, parcel.generation}, "Parcel " + std::to_string(parcel.id),
        std::string(building_use_name(parcel.land_use)), {}, {}, true};
    row(result, "Area", format_precise_number(parcel.area, 1U));
    row(result, "Zoning density limit", parcel.maximum_density == building::DevelopmentDensity::Low ? "Low" :
        parcel.maximum_density == building::DevelopmentDensity::Medium ? "Medium" : "High");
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
    advanced_row(result, "Directionality", segment.directionality == transport::RoadDirectionality::OneWay ? "One way" : "Two way");
    advanced_row(result, "Structural type", segment.grade == transport::RoadGrade::GradeSeparated ? "Grade separated" : "Surface");
    advanced_row(result, "Free-flow cost", format_precise_number(segment.free_flow_cost, 2U));
    advanced_row(result, "Road ID", std::to_string(segment.id));
    advanced_row(result, "From node", std::to_string(segment.from_node));
    advanced_row(result, "To node", std::to_string(segment.to_node));
    if (volume_capacity > 1.0) result.reasons.push_back({"Road is congested", "Traffic demand exceeds practical capacity", "Add capacity or provide an alternate route", NotificationSeverity::Critical});
    return result;
}

InspectionModel inspect_station(const rail::RailStation& station, std::span<const rail::RailService> services, const rail::RailStationDemand* demand) {
    InspectionModel result{{SelectionKind::Station, station.id, 0U}, station.name, "Rail station", {}, {}, true};
    const auto spec = rail::rail_station_spec(station);
    row(result, "Platform length", format_precise_number(spec.platform_length, 0U) + " m");
    row(result, "Length preset", station.layout==rail::RailStationLayout::LegacyCompact &&
        station.platform_length_metres==0.0 ? "Legacy compatibility" : std::to_string(spec.maximum_cars) + " cars");
    row(result, "Layout", station.layout==rail::RailStationLayout::LocalThreeCar ? "Side platforms" :
        station.layout==rail::RailStationLayout::CentralTenCar ? "Island platforms" :
        station.layout==rail::RailStationLayout::CorridorThreeCar ? "Corridor" :
        station.layout==rail::RailStationLayout::IslandTwoTrack ? "Island Station" : "Legacy compact");
    row(result, "Platforms", std::to_string(station.platforms));
    row(result, "Tracks", std::to_string(spec.tracks));
    const bool shared_gate=station.layout==rail::RailStationLayout::LocalThreeCar &&
        station.elevation_mode==rail::RailElevationMode::Surface && !station.document_revision.bound() &&
        !rail::rail_station_has_civic_concourse(station);
    const bool island_bridge=rail::island_concourse::enabled(station);
    row(result, "Gate access", island_bridge ? "Bridge-level gates with two street entrances" :
        shared_gate ? "Shared IC entrance + footbridge" :
        station.document_revision.bound() ? "Authored station access" : "Layout-specific access");
    row(result, "Step-free access", (shared_gate || island_bridge) ? "Not provided (stairs only)" : "Not verified");
    row(result, "Access", percent(station.access));
    if (demand) {
        row(result, "Boardings / hour", format_compact_number(demand->boardings));
        row(result, "Alightings / hour", format_compact_number(demand->alightings));
        row(result, "Denied boardings / hour", format_compact_number(demand->denied_per_hour));
        if (demand->boardings == 0.0 && demand->alightings == 0.0)
            result.reasons.push_back({"No rail demand", "No connected destination demand in the walking catchment", "Connect homes and workplaces with a frequent service", NotificationSeverity::Info});
    }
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
    row(result, "Pattern", !service.display_name.empty() ? service.display_name :
        service.type == rail::RailServiceType::Rapid ? "Rapid" :
        service.type == rail::RailServiceType::Express ? "Express" :
        service.type == rail::RailServiceType::Freight ? "Freight" :
        service.type == rail::RailServiceType::Custom ? "Custom" : "Local");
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
