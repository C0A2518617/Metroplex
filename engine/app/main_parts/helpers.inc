
namespace {
struct StartupCancelled {};

bool is_civic_visual_capture_mode(std::wstring_view mode) noexcept {
    return mode == L"civic" || mode == L"school" ||
        mode == L"civic-fire" || mode == L"civic-police" ||
        mode == L"civic-healthcare" || mode == L"civic-education" ||
        mode == L"civic-police-small" || mode == L"civic-healthcare-small" ||
        mode == L"civic-fire-small" || mode == L"civic-education-small" ||
        mode == L"civic-police-major" || mode == L"civic-fire-major" ||
        mode == L"civic-healthcare-major" || mode == L"civic-education-major";
}

bool is_road_visual_capture_mode(std::wstring_view mode) noexcept {
    return mode == L"roads" || mode == L"road-sections" ||
        mode == L"road-alignments" || mode == L"road-junctions";
}

metroplex::civic::CivicServiceType civic_visual_capture_service(
    std::wstring_view mode) noexcept {
    if (mode == L"civic-police" || mode == L"civic-police-small" || mode == L"civic-police-major")
        return metroplex::civic::CivicServiceType::Police;
    if (mode == L"civic-healthcare" || mode == L"civic-healthcare-small" || mode == L"civic-healthcare-major")
        return metroplex::civic::CivicServiceType::Healthcare;
    if (mode == L"school" || mode == L"civic-education" || mode == L"civic-education-small" || mode == L"civic-education-major")
        return metroplex::civic::CivicServiceType::Education;
    return metroplex::civic::CivicServiceType::Fire;
}

metroplex::ui::UiControlId civic_visual_capture_control(
    metroplex::civic::CivicServiceType service) noexcept {
    switch (service) {
    case metroplex::civic::CivicServiceType::Fire:
        return metroplex::ui::UiControlId::CivicFire;
    case metroplex::civic::CivicServiceType::Police:
        return metroplex::ui::UiControlId::CivicPolice;
    case metroplex::civic::CivicServiceType::Healthcare:
        return metroplex::ui::UiControlId::CivicHealthcare;
    case metroplex::civic::CivicServiceType::Education:
        return metroplex::ui::UiControlId::CivicEducation;
    }
    return metroplex::ui::UiControlId::CivicFire;
}

bool is_utility_visual_capture_mode(std::wstring_view mode) noexcept {
    return mode == L"utility" || mode == L"utility-power" ||
        mode == L"utility-solar" || mode == L"utility-nuclear" ||
        mode == L"utility-wind" || mode == L"utility-wind-large" ||
        mode == L"utility-water" || mode == L"utility-sewage" || mode == L"utility-sewage-compact" ||
        mode == L"utility-tower-small" || mode == L"utility-tower-medium" || mode == L"utility-tower-large" ||
        mode == L"utility-intake" || mode == L"utility-well" ||
        mode == L"utility-outfall" || mode == L"utility-lift" ||
        mode == L"utility-landfill" || mode == L"utility-incinerator" || mode == L"utility-recycling" ||
        mode == L"utility-park" || mode == L"utility-plaza" || mode == L"utility-district-park" ||
        mode == L"utility-disaster-park" || mode == L"utility-radio" ||
        mode == L"utility-telecom" || mode == L"utility-serverfarm";
}

metroplex::ui::UtilityFacilityKind utility_visual_capture_kind(
    std::wstring_view mode) noexcept {
    if (mode == L"utility-intake") return metroplex::ui::UtilityFacilityKind::WaterIntakePump;
    if (mode == L"utility-well") return metroplex::ui::UtilityFacilityKind::WellPump;
    if (mode == L"utility-outfall") return metroplex::ui::UtilityFacilityKind::SewageOutfall;
    if (mode == L"utility-tower-small") return metroplex::ui::UtilityFacilityKind::WaterTowerSmall;
    if (mode == L"utility-tower-medium") return metroplex::ui::UtilityFacilityKind::WaterTowerMedium;
    if (mode == L"utility-tower-large") return metroplex::ui::UtilityFacilityKind::WaterTowerLarge;
    if (mode == L"utility-sewage-compact") return metroplex::ui::UtilityFacilityKind::SewagePlantCompact;
    if (mode == L"utility-lift") return metroplex::ui::UtilityFacilityKind::SewageLiftStation;
    if (mode == L"utility-water")
        return metroplex::ui::UtilityFacilityKind::WaterPlant;
    if (mode == L"utility-sewage")
        return metroplex::ui::UtilityFacilityKind::SewagePlant;
    if (mode == L"utility-landfill")
        return metroplex::ui::UtilityFacilityKind::Landfill;
    if (mode == L"utility-recycling")
        return metroplex::ui::UtilityFacilityKind::RecyclingCenter;
    if (mode == L"utility-incinerator")
        return metroplex::ui::UtilityFacilityKind::WasteIncinerator;
    if (mode == L"utility-solar")
        return metroplex::ui::UtilityFacilityKind::MegaSolar;
    if (mode == L"utility-wind")
        return metroplex::ui::UtilityFacilityKind::WindTurbine;
    if (mode == L"utility-nuclear")
        return metroplex::ui::UtilityFacilityKind::NuclearPowerPlant;
    if (mode == L"utility-wind-large")
        return metroplex::ui::UtilityFacilityKind::LargeWindTurbine;
    if (mode == L"utility-park") return metroplex::ui::UtilityFacilityKind::PocketPark;
    if (mode == L"utility-plaza") return metroplex::ui::UtilityFacilityKind::StationPlaza;
    if (mode == L"utility-district-park") return metroplex::ui::UtilityFacilityKind::DistrictPark;
    if (mode == L"utility-disaster-park") return metroplex::ui::UtilityFacilityKind::DisasterPark;
    if (mode == L"utility-radio") return metroplex::ui::UtilityFacilityKind::RadioMast;
    if (mode == L"utility-telecom") return metroplex::ui::UtilityFacilityKind::TelecomTower;
    if (mode == L"utility-serverfarm") return metroplex::ui::UtilityFacilityKind::ServerFarm;
    return metroplex::ui::UtilityFacilityKind::OilPowerPlant;
}
enum class TerrainToolMode : std::uint8_t {
    None,
    Raise,
    Lower,
    Level,
    Smooth,
    Slope
};

std::string_view terrain_tool_mode_name(TerrainToolMode mode) noexcept {
    switch (mode) {
    case TerrainToolMode::Raise: return "Raise";
    case TerrainToolMode::Lower: return "Lower";
    case TerrainToolMode::Level: return "Level";
    case TerrainToolMode::Smooth: return "Smooth";
    case TerrainToolMode::Slope: return "Slope";
    case TerrainToolMode::None: return "None";
    }
    return "None";
}

using RailWorldPoint = metroplex::transport::RoadWorldPosition;

constexpr double rail_auto_curve_maximum_angle_degrees = 52.0;
constexpr double rail_station_port_snap_minimum_radius = 1.75;
constexpr double rail_station_port_snap_maximum_radius = 4.0;
constexpr double civic_facility_cost = 1000.0;
constexpr double civic_facility_capacity = 500.0;
constexpr double utility_facility_construction_cost = 5000.0;
// Utility operating expenses are demand-driven by the network simulation, not
// a flat per-building charge. Keep placement metadata at zero so the UI does
// not present a fictional recurring bill.
constexpr double utility_facility_upkeep = 0.0;
constexpr double utility_facility_capacity = 2500.0;
constexpr double utility_trunk_capacity = 10000.0;
struct UtilityFacilityGameplaySpec {
    double construction_cost = utility_facility_construction_cost;
    double upkeep = utility_facility_upkeep;
    double capacity = utility_facility_capacity;
    bool utility_network = true;
};

constexpr UtilityFacilityGameplaySpec utility_facility_gameplay_spec(
    metroplex::ui::UtilityFacilityKind kind) noexcept {
    using enum metroplex::ui::UtilityFacilityKind;
    switch (kind) {
    case WaterIntakePump: return {2'500.0, 2.0, 2'500.0, true};
    case WellPump: return {1'250.0, 1.0, 500.0, true};
    case SewageOutfall: return {2'500.0, 1.0, 2'500.0, true};
    case SewageLiftStation: return {1'250.0, .5, 2'500.0, true};
    case WaterPlant: return {5'000.0, 4.0, 2'500.0, true};
    case SewagePlant: return {5'000.0, 2.0, 2'500.0, true};
    case SewagePlantCompact: return {2'600.0, 1.0, 1'000.0, true};
    case WaterTowerSmall: return {800.0, .4, 1.0, true};
    case WaterTowerMedium: return {1'650.0, .8, 1.0, true};
    case WaterTowerLarge: return {2'750.0, 1.2, 1.0, true};
    case OilPowerPlant: return {5'000.0, 2.0, 2'500.0, true};
    case NuclearPowerPlant: return {60'000.0, 14.0, 20'000.0, true};
    case MegaSolar: return {12'000.0, 2.0, 3'000.0, true};
    case WindTurbine: return {8'000.0, 4.0, 1'600.0, true};
    case LargeWindTurbine: return {24'000.0, 9.0, 6'000.0, true};
    case Landfill: return {3'500.0, 55.0, 3'000.0, false};
    case WasteIncinerator: return {9'500.0, 180.0, 10'000.0, false};
    case RecyclingCenter: return {4'750.0, 90.0, 5'000.0, false};
    case PocketPark: return {600.0, 20.0, metroplex::ui::park_amenity(kind).civic_quality, false};
    case StationPlaza: return {900.0, 12.0, 0.12, false};
    case DistrictPark: return {950.0, 27.0, metroplex::ui::park_amenity(kind).civic_quality, false};
    case DisasterPark: return {2'400.0, 55.0, metroplex::ui::park_amenity(kind).civic_quality, false};
    case RadioMast: return {1'800.0, 18.0, 2'000.0, false};
    case TelecomTower: return {9'000.0, 75.0, 12'000.0, false};
    case ServerFarm: return {18'000.0, 180.0, 10'000.0, false};
    }
    return {};
}
constexpr double rail_local_station_construction_cost = 2400.0;
constexpr double rail_central_station_construction_cost = 12000.0;
constexpr double rail_depot_construction_cost = 3600.0;
constexpr double rail_depot_site_length = metroplex::rail::rail_depot_site_length;
constexpr double rail_depot_site_width = metroplex::rail::rail_depot_site_width;
constexpr double rail_depot_site_center_from_throat = metroplex::rail::rail_depot_site_center_from_throat;

constexpr metroplex::rail::RailStationLayout rail_station_layout_for_control(
    metroplex::ui::UiControlId control) noexcept {
    return control == metroplex::ui::UiControlId::RailStationCentral ?
        metroplex::rail::RailStationLayout::CentralTenCar :
        control == metroplex::ui::UiControlId::RailStationIsland ?
        metroplex::rail::RailStationLayout::IslandTwoTrack :
        metroplex::rail::RailStationLayout::LocalThreeCar;
}

constexpr double rail_station_cost_for_layout(
    metroplex::rail::RailStationLayout layout, double platform_length_metres = 0.0) noexcept {
    if (layout == metroplex::rail::RailStationLayout::IslandTwoTrack)
        return metroplex::app::island_station_construction_cost(rail_local_station_construction_cost,
            platform_length_metres == 0.0 ? 65.0 : platform_length_metres);
    return layout == metroplex::rail::RailStationLayout::CentralTenCar ?
        rail_central_station_construction_cost :
        rail_local_station_construction_cost;
}

metroplex::finance::MunicipalFinanceConfig finance_config_for_difficulty(
    metroplex::game::Difficulty difficulty, double starting_cash) {
    metroplex::finance::MunicipalFinanceConfig config{};
    const auto tuning = metroplex::game::GameSession::difficulty_config_for(difficulty);
    config.accounting_period_ticks = metroplex::game::realtime_ticks_per_city_month;
    config.annual_period_ticks = metroplex::game::realtime_ticks_per_city_month * 12U;
    config.policy_period_ticks = metroplex::game::realtime_ticks_per_city_month;
    config.tax_rates = {0.036, 0.036, 0.036, 0.036};
    config.income_tax_rate = 0.08;
    config.sales_tax_rate = 0.05;
    config.initial_cash = starting_cash;
    config.initial_reserve = starting_cash * 0.10;
    for (auto& value : config.civic_cost_per_capacity)
        value *= tuning.maintenance_cost_multiplier;
    config.road_maintenance_per_segment *= tuning.maintenance_cost_multiplier;
    config.road_maintenance_per_capacity *= tuning.maintenance_cost_multiplier;
    config.utility_cost_per_chunk *= tuning.maintenance_cost_multiplier;
    config.utility_cost_per_person *= tuning.maintenance_cost_multiplier;
    config.other_operating_cost *= tuning.maintenance_cost_multiplier;
    config.tax_burden_scale /= std::max(0.10, tuning.tax_tolerance);
    config.base_interest_rate *= tuning.interest_multiplier;
    config.risk_premium *= tuning.interest_multiplier;
    config.debt_ceiling_revenue_ratio *= tuning.borrowing_multiplier;
    config.debt_service_revenue_ratio = std::clamp(
        config.debt_service_revenue_ratio * tuning.borrowing_multiplier, 0.0, 1.0);
    config.maximum_borrowing_per_period *= tuning.borrowing_multiplier;
    return config;
}

std::pair<double, double> civic_facility_dimensions(
    metroplex::civic::CivicServiceType service,
    metroplex::civic::CivicFacilityArchetype archetype = metroplex::civic::CivicFacilityArchetype::Standard) noexcept {
    using metroplex::civic::CivicServiceType;
    if (archetype == metroplex::civic::CivicFacilityArchetype::Small) {
        switch (service) {
        case CivicServiceType::Police: return {12.0, 12.0};
        case CivicServiceType::Fire: return {25.0, 20.0};
        case CivicServiceType::Healthcare: return {28.0, 22.0};
        case CivicServiceType::Education: return {40.0, 30.0};
        }
    }
    if (archetype == metroplex::civic::CivicFacilityArchetype::Major) {
        switch (service) {
        case CivicServiceType::Police: return {80.0, 60.0};
        case CivicServiceType::Fire: return {70.0, 50.0};
        case CivicServiceType::Healthcare: return {150.0, 110.0};
        case CivicServiceType::Education: return {160.0, 130.0};
        }
    }
    switch (service) {
    case CivicServiceType::Police: return {40.0, 32.0};
    case CivicServiceType::Fire: return {45.0, 35.0};
    case CivicServiceType::Healthcare: return {90.0, 70.0};
    case CivicServiceType::Education: return {120.0, 90.0};
    }
    return {40.0, 32.0};
}

constexpr double civic_facility_base_upkeep(
    metroplex::civic::CivicServiceType service) noexcept {
    using metroplex::civic::CivicServiceType;
    switch (service) {
    case CivicServiceType::Fire: return civic_facility_capacity * 0.14;
    case CivicServiceType::Police: return civic_facility_capacity * 0.17;
    case CivicServiceType::Healthcare: return civic_facility_capacity * 0.11;
    case CivicServiceType::Education: return civic_facility_capacity * 0.12;
    }
    return 0.0;
}

struct RailDepotSite {
    metroplex::building::ParcelFootprint footprint{};
    double heading = 0.0;
};

RailDepotSite rail_depot_site(double throat_x, double throat_z,
    double heading = 0.0) noexcept {
    RailDepotSite result{};
    result.heading = heading;
    result.footprint = metroplex::rail::rail_depot_site_footprint(
        throat_x, throat_z, result.heading);
    return result;
}

bool terrain_supports_parcel_facility(const metroplex::terrain::TerrainHeightfield& terrain,
    const metroplex::building::ParcelFootprint& footprint,
    double maximum_relief = 2.5) noexcept {
    return metroplex::terrain::terrain_supports_facility(terrain,
        {footprint.center_x, footprint.center_z, footprint.width,
            footprint.depth, footprint.rotation}, maximum_relief);
}

bool footprint_intersects_surface_road(
    const metroplex::transport::RoadNetworkSource& roads,
    const metroplex::building::ParcelFootprint& footprint) {
    for (const auto& segment : roads.segments()) {
        if (segment.grade != metroplex::transport::RoadGrade::AtGrade) continue;
        const auto* from = roads.find_node(segment.from_node);
        const auto* to = roads.find_node(segment.to_node);
        if (from == nullptr || to == nullptr) continue;
        const auto centerline = metroplex::transport::segment_centerline(
            segment, from->position, to->position);
        const double half_width = metroplex::transport::road_corridor_type(
            segment.profile).total_width * 0.5;
        for (std::size_t point = 1U; point < centerline.size(); ++point) {
            if (metroplex::building::parcel_footprint_intersects_segment(
                    footprint, centerline[point - 1U].x, centerline[point - 1U].y,
                    centerline[point].x, centerline[point].y, half_width))
                return true;
        }
    }
    return false;
}

bool footprint_intersects_surface_rail(
    const metroplex::rail::RailNetwork& rails,
    const metroplex::building::ParcelFootprint& footprint,
    std::optional<metroplex::rail::RailNodeId> connected_node = std::nullopt) {
    for (const auto& edge : rails.edges()) {
        if (!edge.enabled || edge.station_internal ||
            edge.elevation_mode != metroplex::rail::RailElevationMode::Surface ||
            (connected_node && (edge.from == *connected_node || edge.to == *connected_node)))
            continue;
        const auto from = std::find_if(rails.nodes().begin(), rails.nodes().end(),
            [&edge](const auto& node) { return node.id == edge.from; });
        const auto to = std::find_if(rails.nodes().begin(), rails.nodes().end(),
            [&edge](const auto& node) { return node.id == edge.to; });
        if (from != rails.nodes().end() && to != rails.nodes().end() &&
            metroplex::building::parcel_footprint_intersects_segment(
                footprint, from->x, from->z, to->x, to->z, 1.70))
            return true;
    }
    return false;
}

double rail_path_length(std::span<const RailWorldPoint> points) noexcept {
    double result = 0.0;
    for (std::size_t index = 1U; index < points.size(); ++index)
        result += std::hypot(points[index].x - points[index - 1U].x,
            points[index].y - points[index - 1U].y);
    return result;
}

std::vector<RailWorldPoint> rail_sample_quadratic(const RailWorldPoint& start,
    const RailWorldPoint& control, const RailWorldPoint& end) {
    const double control_length = std::hypot(control.x - start.x, control.y - start.y) +
        std::hypot(end.x - control.x, end.y - control.y);
    const auto segment_count = static_cast<std::size_t>(std::clamp(
        static_cast<int>(std::ceil(control_length / 2.5)), 1, 32));
    std::vector<RailWorldPoint> result;
    result.reserve(segment_count + 1U);
    result.push_back(start);
    for (std::size_t segment = 1U; segment <= segment_count; ++segment) {
        const double t = static_cast<double>(segment) / static_cast<double>(segment_count);
        const double inverse = 1.0 - t;
        result.push_back({inverse * inverse * start.x + 2.0 * inverse * t * control.x + t * t * end.x,
            inverse * inverse * start.y + 2.0 * inverse * t * control.y + t * t * end.y});
    }
    return result;
}

std::vector<RailWorldPoint> rail_sample_cubic(const RailWorldPoint& start,
    const RailWorldPoint& start_handle, const RailWorldPoint& end_handle,
    const RailWorldPoint& end) {
    const double control_length = std::hypot(start_handle.x - start.x, start_handle.y - start.y) +
        std::hypot(end_handle.x - start_handle.x, end_handle.y - start_handle.y) +
        std::hypot(end.x - end_handle.x, end.y - end_handle.y);
    const auto segment_count = static_cast<std::size_t>(std::clamp(
        static_cast<int>(std::ceil(control_length / 2.5)), 1, 32));
    std::vector<RailWorldPoint> result;
    result.reserve(segment_count + 1U);
    result.push_back(start);
    for (std::size_t segment = 1U; segment <= segment_count; ++segment) {
        const double t = static_cast<double>(segment) / static_cast<double>(segment_count);
        const double inverse = 1.0 - t;
        result.push_back({
            inverse * inverse * inverse * start.x + 3.0 * inverse * inverse * t * start_handle.x +
                3.0 * inverse * t * t * end_handle.x + t * t * t * end.x,
            inverse * inverse * inverse * start.y + 3.0 * inverse * inverse * t * start_handle.y +
                3.0 * inverse * t * t * end_handle.y + t * t * t * end.y});
    }
    return result;
}

std::vector<RailWorldPoint> rail_offset_path(std::span<const RailWorldPoint> points,
    double offset) {
    std::vector<RailWorldPoint> result;
    if (points.size() < 2U) return result;
    result.reserve(points.size());
    const auto direction_at = [&points](std::size_t first, std::size_t second) {
        const double dx = points[second].x - points[first].x;
        const double dz = points[second].y - points[first].y;
        const double length = std::hypot(dx, dz);
        return std::array<double, 2U>{length > 1.0e-8 ? dx / length : 0.0,
            length > 1.0e-8 ? dz / length : 0.0};
    };
    for (std::size_t index = 0U; index < points.size(); ++index) {
        const auto previous = index == 0U ? direction_at(0U, 1U) : direction_at(index - 1U, index);
        const auto next = index + 1U == points.size() ? previous : direction_at(index, index + 1U);
        double tangent_x = previous[0] + next[0];
        double tangent_z = previous[1] + next[1];
        const double tangent_length = std::hypot(tangent_x, tangent_z);
        if (tangent_length <= 1.0e-8) {
            tangent_x = next[0];
            tangent_z = next[1];
        } else {
            tangent_x /= tangent_length;
            tangent_z /= tangent_length;
        }
        const double normal_x = -tangent_z;
        const double normal_z = tangent_x;
        const double segment_normal_x = -previous[1];
        const double segment_normal_z = previous[0];
        const double denominator = normal_x * segment_normal_x + normal_z * segment_normal_z;
        const double miter = std::clamp(offset / (std::abs(denominator) > 0.45 ? denominator :
            (denominator < 0.0 ? -0.45 : 0.45)), -std::abs(offset) * 2.2, std::abs(offset) * 2.2);
        result.push_back({points[index].x + normal_x * miter, points[index].y + normal_z * miter});
    }
    return result;
}

// A double-track build that starts or ends on a station port cannot use the
// usual normal offset: that would move the endpoint away from the other real
// station rail.  Instead, carry the resolved port displacement along the
// already-sampled path.  With today's fixed station orientation both endpoint
// displacements are equal, but interpolating them also keeps a future rotated
// station pair smooth and deterministic.
std::vector<RailWorldPoint> rail_paired_station_path(std::span<const RailWorldPoint> primary,
    const std::optional<RailWorldPoint>& paired_start,
    const std::optional<RailWorldPoint>& paired_end) {
    std::vector<RailWorldPoint> result;
    if (primary.size() < 2U || (!paired_start && !paired_end)) return result;
    const auto length = rail_path_length(primary);
    if (!std::isfinite(length) || length <= 1.0e-8) return result;

    const RailWorldPoint start_delta = paired_start ? RailWorldPoint{
        paired_start->x - primary.front().x, paired_start->y - primary.front().y} :
        RailWorldPoint{paired_end->x - primary.back().x, paired_end->y - primary.back().y};
    const RailWorldPoint end_delta = paired_end ? RailWorldPoint{
        paired_end->x - primary.back().x, paired_end->y - primary.back().y} : start_delta;
    if (!std::isfinite(start_delta.x) || !std::isfinite(start_delta.y) ||
        !std::isfinite(end_delta.x) || !std::isfinite(end_delta.y)) return result;

    result.reserve(primary.size());
    double travelled = 0.0;
    for (std::size_t index = 0U; index < primary.size(); ++index) {
        if (index > 0U) travelled += std::hypot(primary[index].x - primary[index - 1U].x,
            primary[index].y - primary[index - 1U].y);
        const auto t = std::clamp(travelled / length, 0.0, 1.0);
        result.push_back({primary[index].x + start_delta.x + (end_delta.x - start_delta.x) * t,
            primary[index].y + start_delta.y + (end_delta.y - start_delta.y) * t});
    }
    if (paired_start) result.front() = *paired_start;
    if (paired_end) result.back() = *paired_end;
    return result;
}

bool rail_path_has_constructible_segments(std::span<const RailWorldPoint> points) noexcept {
    if (points.size() < 2U) return false;
    for (std::size_t index = 1U; index < points.size(); ++index) {
        const auto length = std::hypot(points[index].x - points[index - 1U].x,
            points[index].y - points[index - 1U].y);
        if (!std::isfinite(length) || length < 0.5) return false;
    }
    return true;
}

double rail_path_minimum_curve_radius(std::span<const RailWorldPoint> points) {
    std::vector<metroplex::rail::RailAlignmentPoint> alignment;
    alignment.reserve(points.size());
    for (const auto& point : points) alignment.push_back({point.x, point.y});
    return metroplex::rail::rail_alignment_minimum_curve_radius(alignment);
}

bool append_rail_preview_mesh(metroplex::graphics::RoadRenderMesh& destination,
    const metroplex::graphics::RoadRenderMesh& source) {
    const auto maximum_vertices = static_cast<std::size_t>(
        std::numeric_limits<std::uint32_t>::max());
    if (source.vertices.size() > maximum_vertices - destination.vertices.size()) return false;
    if (destination.structural_values.size() != destination.vertices.size())
        destination.structural_values.resize(destination.vertices.size(), 0U);
    const auto base = static_cast<std::uint32_t>(destination.vertices.size());
    destination.vertices.insert(destination.vertices.end(), source.vertices.begin(), source.vertices.end());
    // Incremental parcel appends must not reallocate the whole city on every lot.
    const auto required_indices = destination.indices.size() + source.indices.size();
    if (required_indices > destination.indices.capacity())
        destination.indices.reserve(std::max(required_indices, destination.indices.capacity() + destination.indices.capacity() / 2U));
    for (const auto index : source.indices) destination.indices.push_back(base + index);
    if (source.structural_values.size() == source.vertices.size()) {
        destination.structural_values.insert(destination.structural_values.end(),
            source.structural_values.begin(), source.structural_values.end());
    } else {
        destination.structural_values.insert(destination.structural_values.end(),
            source.vertices.size(), 0U);
    }
    destination.bridge_deck_vertices += source.bridge_deck_vertices;
    destination.pier_count += source.pier_count;
    destination.cantilever_pier_count += source.cantilever_pier_count;
    destination.portal_pier_count += source.portal_pier_count;
    destination.tunnel_portal_count += source.tunnel_portal_count;
    destination.guardrail_sections += source.guardrail_sections;
    destination.fence_sections += source.fence_sections;
    destination.streetlight_count += source.streetlight_count;
    destination.speed_sign_count += source.speed_sign_count;
    destination.traffic_signal_count += source.traffic_signal_count;
    destination.pedestrian_signal_count += source.pedestrian_signal_count;
    destination.bollard_count += source.bollard_count;
    destination.hydrant_count += source.hydrant_count;
    destination.rail_cut_slope_sections += source.rail_cut_slope_sections;
    destination.rail_fill_slope_sections += source.rail_fill_slope_sections;
    destination.rail_retaining_wall_sections += source.rail_retaining_wall_sections;
    destination.rail_drainage_sections += source.rail_drainage_sections;
    destination.curve_mirror_count += source.curve_mirror_count;
    destination.roadside_marking_count += source.roadside_marking_count;
    destination.utility_pole_count += source.utility_pole_count;
    destination.ground_equipment_count += source.ground_equipment_count;
    destination.cut_slope_sections += source.cut_slope_sections;
    destination.fill_slope_sections += source.fill_slope_sections;
    destination.retaining_wall_sections += source.retaining_wall_sections;
    destination.drainage_sections += source.drainage_sections;
    return true;
}

metroplex::graphics::RoadRenderMesh quality_actor_ground_pad(float center_x,
    float center_z, float width, float depth) {
    metroplex::graphics::RoadRenderMesh mesh;
    const float half_width=std::max(3.2F,width*.82F);
    const float half_depth=std::max(3.2F,depth*.82F);
    constexpr float surface_y=.018F;
    constexpr std::array<float,4> neutral_concrete{.34F,.345F,.335F,1.0F};
    constexpr std::uint32_t reflectivity=8U;
    constexpr std::uint32_t roughness=230U;
    for (const auto& position:std::array<std::array<float,3>,4>{{
            {center_x-half_width,surface_y,center_z-half_depth},
            {center_x-half_width,surface_y,center_z+half_depth},
            {center_x+half_width,surface_y,center_z+half_depth},
            {center_x+half_width,surface_y,center_z-half_depth}}}) {
        metroplex::graphics::RoadRenderVertex vertex{};
        std::copy(position.begin(),position.end(),vertex.position);
        std::copy(neutral_concrete.begin(),neutral_concrete.end(),vertex.color);
        vertex.road_flags=reflectivity|(roughness<<8U);
        vertex.asset_material=
            metroplex::graphics::parcel_life_ground_material_marker|
            metroplex::graphics::parcel_life_ground_concrete_texture;
        mesh.vertices.push_back(vertex);
        // The shared basic shader recognizes parcel ground only on the
        // authored semantic route. Keep the validation pad out of road paint
        // and rail shading without altering the specimen's own bytes.
        mesh.structural_values.push_back(254U);
    }
    mesh.indices={0U,1U,2U,0U,2U,3U};
    return mesh;
}

std::vector<metroplex::graphics::TerrainRenderCutout> tunnel_terrain_cutouts(
    const metroplex::transport::RoadNetworkSource& source,
    const metroplex::terrain::TerrainHeightfield& terrain) {
    std::vector<metroplex::graphics::TerrainRenderCutout> result;
    for (const auto& segment : source.segments()) {
        if (segment.elevation_mode != metroplex::transport::RoadElevationMode::Fixed &&
            segment.grade != metroplex::transport::RoadGrade::GradeSeparated) continue;
        const auto elevation = metroplex::terrain::build_road_elevation_profile(terrain, source, segment);
        if (!elevation.complete) continue;
        const auto alignment = metroplex::terrain::build_road_infrastructure_alignment(
            terrain, source, segment, elevation);
        for (const auto& portal : metroplex::transport::build_tunnel_portals(alignment)) {
            const auto tunnel_direction = portal.enters_tunnel ? 1.0 : -1.0;
            // Keep this opening shorter and narrower than the opaque shell
            // generated by road_render.cpp. Every removed terrain triangle is
            // therefore backed by concrete or the dark tunnel mouth.
            constexpr double outside_reveal = 0.40;
            constexpr double inside_reveal = 2.20;
            const auto half_length = (outside_reveal + inside_reveal) * 0.5;
            const auto center_offset = (inside_reveal - outside_reveal) * 0.5;
            result.push_back({
                portal.x + portal.tangent_x * tunnel_direction * center_offset,
                portal.z + portal.tangent_z * tunnel_direction * center_offset,
                portal.tangent_x * tunnel_direction,
                portal.tangent_z * tunnel_direction,
                half_length,
                portal.opening_width * 0.5 + 0.45,
                // Only remove terrain up to the portal crown.  A very large
                // sentinel here cuts unrelated hillside triangles and leaves
                // an oversized void around the entrance; the opaque portal
                // shell remains responsible for the actual opening.
                portal.elevation + portal.opening_height + 0.50});
        }
    }
    return result;
}

metroplex::graphics::RoadRenderMesh upgrade_strip_mesh(
    std::span<const metroplex::rail::RailUpgradePoint> path, double width, bool valid) {
    metroplex::graphics::RoadRenderMesh mesh;
    const auto color = valid ? std::array{0.10F, 0.85F, 1.0F, 0.65F} :
        std::array{1.0F, 0.12F, 0.10F, 0.65F};
    for (std::size_t i = 1U; i < path.size(); ++i) {
        const auto& a = path[i - 1U];
        const auto& b = path[i];
        const auto length = std::hypot(b.x - a.x, b.z - a.z);
        if (length < 1.0e-6) continue;
        const auto nx = -(b.z - a.z) / length * width * 0.5;
        const auto nz = (b.x - a.x) / length * width * 0.5;
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        for (const auto& p : std::array<metroplex::rail::RailUpgradePoint, 4>{{
                 {a.x + nx, a.z + nz, a.elevation}, {b.x + nx, b.z + nz, b.elevation},
                 {b.x - nx, b.z - nz, b.elevation}, {a.x - nx, a.z - nz, a.elevation}}}) {
            metroplex::graphics::RoadRenderVertex v{};
            v.position[0] = static_cast<float>(p.x);
            v.position[1] = static_cast<float>(p.elevation + 0.32);
            v.position[2] = static_cast<float>(p.z);
            std::copy(color.begin(), color.end(), v.color);
            v.asset_material = metroplex::graphics::data_overlay_material_marker;
            mesh.vertices.push_back(v);
            mesh.structural_values.push_back(0U);
        }
        for (const auto index : {0U, 1U, 2U, 0U, 2U, 3U}) mesh.indices.push_back(base + index);
    }
    return mesh;
}

constexpr double road_detailed_preview_limit_m = 320.0;

struct RoadPreviewMeshKey {
    metroplex::transport::RoadPlacementRequest request;
    std::vector<metroplex::transport::RoadWorldPosition> snapped_points;
    std::vector<metroplex::transport::RoadWorldPosition> intersections;
    metroplex::transport::RoadSnapSettings snap_settings;
    std::string error;
    metroplex::transport::RoadSourceNodeId snap_node;
    metroplex::transport::RoadSegmentId snap_segment;
    std::uint64_t road_stamp;
    std::uint64_t terrain_revision;
    double corridor_width;
    double corridor_left_extent;
    double corridor_right_extent;
    double camera_height;
    bool valid;
    std::array<float, 4> theme_color;
    std::array<float, 4> theme_accent_color;
    bool operator==(const RoadPreviewMeshKey&) const = default;
};

metroplex::graphics::RoadRenderMesh preview_mesh(const metroplex::transport::RoadPlacementPreview& placement,
    const metroplex::terrain::TerrainHeightfield* terrain,
    const metroplex::corridor::RuntimeCorridorType* runtime = nullptr,
    const metroplex::transport::RoadSnapSettings* snap_settings = nullptr,
    bool show_frontage_grid = true,
    double camera_world_height = 120.0,
    std::span<const metroplex::transport::RoadSegmentCorridorBinding> bindings = {},
    const std::array<float, 4>& theme_color = {0.15F, 0.85F, 1.0F, 1.0F},
    const std::array<float, 4>& theme_accent_color = {0.83F, 0.97F, 1.0F, 1.0F}) {
    using namespace metroplex::transport;
    const auto& request = placement.request;
    if (request.points.size() < 2U) return {};
    if (placement.edit.error == "RoadTooLong") return {};
    RoadNetworkSource preview;
    preview.add_node({1, request.points.front(), {}});
    preview.add_node({2, request.points.back(), {}});
    RoadSourceSegment segment{1, 1, 2, request.profile, request.directionality, request.capacity,
        request.free_flow_cost, {}, request.grade, request.curve, request.elevation_mode, request.fixed_elevation,
        request.linear_vertical_profile, request.fixed_elevation_end};
    if (!request.curve && request.points.size()>2)
        for(std::size_t i=1;i+1<request.points.size();++i)
            segment.geometry.push_back({request.points[i].x,request.points[i].y});
    preview.add_segment(segment);
    // A full road render constructs every lane band, marking and roadside
    // object, even though the ghost immediately recolours all of them.  Keep
    // the detailed junctions for short placements, and draw a sampled deck
    // for long drags.  Validation and the committed road still use the full
    // geometry; only this temporary display is simplified.
    const bool long_preview = placement.distance > road_detailed_preview_limit_m;
    // The coarse terrain drawn at overview zoom can sit slightly above the
    // authoritative surface. Lift the ghost enough to keep the route legible.
    const double long_surface_lift = std::clamp(camera_world_height * 0.0006, 0.14, 1.3);
    metroplex::graphics::RoadRenderMesh mesh;
    if (!long_preview) {
        mesh = placement.edit.success && !placement.edit.preview_nodes.empty() ?
            metroplex::graphics::build_road_construction_preview(placement.edit,terrain,runtime,bindings) :
            preview.find_segment(1) ? metroplex::graphics::build_road_segment_mesh(
                preview, *preview.find_segment(1), nullptr, terrain, runtime) : metroplex::graphics::RoadRenderMesh{};
    } else if (preview.find_segment(1) != nullptr) {
        const auto centreline = segment_centerline(segment, request.points.front(), request.points.back());
        double path_length = 0.0;
        for (std::size_t i = 1U; i < centreline.size(); ++i)
            path_length += std::hypot(centreline[i].x - centreline[i - 1U].x,
                centreline[i].y - centreline[i - 1U].y);
        const auto& corridor = runtime != nullptr ? *runtime : road_corridor_type(request.profile);
        const auto width = corridor.total_width;
        const auto terrain_span = std::max(2.0, path_length / 1024.0);
        const bool terrain_following = terrain != nullptr &&
            request.elevation_mode == RoadElevationMode::FollowTerrain &&
            request.grade == RoadGrade::AtGrade;
        const auto across_sections = terrain_following ? std::clamp<std::size_t>(
            static_cast<std::size_t>(std::ceil(width / 2.0)), 1U, 32U) : 1U;
        const auto support_spacing = std::clamp(width * 1.35, 8.0, 24.0);
        const auto deck_depth = std::clamp(width * 0.028, 0.14, 0.48);
        std::optional<metroplex::terrain::TerrainHeightfield::RenderSampler> terrain_samples;
        if (terrain != nullptr) terrain_samples.emplace(*terrain);
        const auto height_at = [&request, &terrain_samples](RoadWorldPosition point, double along) {
            double height = 0.0;
            if (request.elevation_mode == RoadElevationMode::Fixed) {
                height = request.fixed_elevation;
                if (request.linear_vertical_profile)
                    height += (request.fixed_elevation_end - request.fixed_elevation) *
                        road_vertical_profile_blend(std::clamp(along, 0.0, 1.0));
            } else if (terrain_samples) {
                height = terrain_samples->sample(point.x, point.y);
            }
            return height + (request.grade == RoadGrade::GradeSeparated ? 0.18 : 0.0);
        };
        const auto add_deck_vertex = [&mesh](RoadWorldPosition p, double height) {
            metroplex::graphics::RoadRenderVertex vertex{};
            vertex.position[0] = static_cast<float>(p.x);
            vertex.position[1] = static_cast<float>(height);
            vertex.position[2] = static_cast<float>(p.y);
            mesh.vertices.push_back(vertex);
            mesh.structural_values.push_back(0U);
        };
        double travelled = 0.0;
        for (std::size_t i = 1U; i < centreline.size(); ++i) {
            const auto a = centreline[i - 1U];
            const auto b = centreline[i];
            const auto dx = b.x - a.x;
            const auto dz = b.y - a.y;
            const auto length = std::hypot(dx, dz);
            if (length <= 1.0e-8) continue;
            const auto nx = -dz / length;
            const auto nz = dx / length;
            const auto sections = std::max<std::size_t>(1U,
                static_cast<std::size_t>(std::ceil(length / terrain_span)));
            const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
            for (std::size_t section = 0U; section <= sections; ++section) {
                const auto t = static_cast<double>(section) / static_cast<double>(sections);
                const RoadWorldPosition point{a.x + dx * t, a.y + dz * t};
                const auto height = terrain_following ? 0.0 :
                    height_at(point, (travelled + length * t) / path_length) + 0.04;
                const auto stride = static_cast<std::uint32_t>(across_sections + 1U);
                const auto row = base + static_cast<std::uint32_t>(section) * stride;
                for (std::size_t across = 0U; across <= across_sections; ++across) {
                    const auto offset = corridor.right_extent -
                        (corridor.right_extent + corridor.left_extent) *
                        static_cast<double>(across) / static_cast<double>(across_sections);
                    const RoadWorldPosition edge{point.x + nx * offset, point.y + nz * offset};
                    const auto edge_height = terrain_following ?
                        static_cast<double>(terrain_samples->sample(edge.x, edge.y)) + long_surface_lift : height;
                    add_deck_vertex(edge, edge_height);
                    if (section != 0U && across != 0U) {
                        const auto current = row + static_cast<std::uint32_t>(across);
                        const auto previous = current - stride;
                        mesh.indices.insert(mesh.indices.end(), {previous - 1U, previous, current,
                            previous - 1U, current, current - 1U});
                    }
                }
            }
            if (terrain != nullptr && (request.elevation_mode == RoadElevationMode::Fixed ||
                request.grade == RoadGrade::GradeSeparated)) {
                auto support = (std::floor(travelled / support_spacing) + 0.5) * support_spacing;
                if (support < travelled) support += support_spacing;
                for (; support < travelled + length; support += support_spacing) {
                    const auto t = (support - travelled) / length;
                    const RoadWorldPosition point{a.x + dx * t, a.y + dz * t};
                    const auto ground = static_cast<double>(terrain_samples->sample(point.x, point.y));
                    const auto deck = height_at(point, support / path_length);
                    // Match the bridge classification threshold used by the
                    // normal road renderer before adding a visible support.
                    if (deck - ground < 1.4) continue;
                    metroplex::graphics::append_bridge_pier(mesh,
                        width >= 11.0 ? metroplex::graphics::BridgePierStyle::Portal :
                            metroplex::graphics::BridgePierStyle::Cantilever,
                        {point.x, point.y}, {dx / length, dz / length}, ground,
                        deck - deck_depth, std::max(corridor.left_extent, corridor.right_extent) * 1.02, true);
                }
            }
            travelled += length;
        }
    }
    const auto color = placement.valid ?
        std::array{theme_color[0], theme_color[1], theme_color[2], 0.90F} :
        std::array{1.0F, 0.12F, 0.12F, 0.94F};
    metroplex::graphics::style_road_construction_preview(mesh, color);

    const auto preview_height = [&request, terrain, long_preview, long_surface_lift](metroplex::transport::RoadWorldPosition point,
        double along) {
        double height = 0.0;
        if (request.elevation_mode == RoadElevationMode::Fixed) {
            height = request.fixed_elevation;
            if (request.linear_vertical_profile) {
                height += (request.fixed_elevation_end - request.fixed_elevation) *
                    road_vertical_profile_blend(std::clamp(along, 0.0, 1.0));
            }
        } else if (terrain != nullptr) {
            height = terrain->sample_height(point.x, point.y).height;
        }
        if (request.grade == RoadGrade::GradeSeparated) height += 0.18;
        const bool lifted = long_preview && request.elevation_mode == RoadElevationMode::FollowTerrain &&
            request.grade == RoadGrade::AtGrade;
        return height + (lifted ? long_surface_lift : 0.0) + 0.28;
    };
    const auto add_vertex = [&mesh](RoadWorldPosition point, double height,
        std::array<float, 4> vertex_color) {
        metroplex::graphics::RoadRenderVertex vertex{};
        vertex.position[0] = static_cast<float>(point.x);
        vertex.position[1] = static_cast<float>(height);
        vertex.position[2] = static_cast<float>(point.y);
        for (std::size_t channel = 0U; channel < vertex_color.size(); ++channel)
            vertex.color[channel] = vertex_color[channel];
        mesh.vertices.push_back(vertex);
        mesh.structural_values.push_back(0U);
    };
    const auto line = [&mesh, &add_vertex](RoadWorldPosition from, RoadWorldPosition to,
        double from_height, double to_height, double width, std::array<float, 4> line_color) {
        const auto dx = to.x - from.x;
        const auto dz = to.y - from.y;
        const auto length = std::hypot(dx, dz);
        if (length <= 1.0e-8) return;
        const auto nx = -dz / length * width * 0.5;
        const auto nz = dx / length * width * 0.5;
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        add_vertex({from.x + nx, from.y + nz}, from_height, line_color);
        add_vertex({from.x - nx, from.y - nz}, from_height, line_color);
        add_vertex({to.x - nx, to.y - nz}, to_height, line_color);
        add_vertex({to.x + nx, to.y + nz}, to_height, line_color);
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U,
            base, base + 2U, base + 3U});
    };
    const auto dashed_line = [&line](RoadWorldPosition from, RoadWorldPosition to,
        double from_height, double to_height, double width, std::array<float, 4> line_color,
        double dash = 0.75, double gap = 0.55) {
        const auto dx = to.x - from.x;
        const auto dz = to.y - from.y;
        const auto length = std::hypot(dx, dz);
        if (length <= 1.0e-8) return;
        for (double distance = 0.0; distance < length; distance += dash + gap) {
            const auto end_distance = std::min(length, distance + dash);
            const auto a = distance / length;
            const auto b = end_distance / length;
            line({from.x + dx * a, from.y + dz * a}, {from.x + dx * b, from.y + dz * b},
                from_height + (to_height - from_height) * a,
                from_height + (to_height - from_height) * b, width, line_color);
        }
    };
    const auto ring = [&line](RoadWorldPosition centre, double height, double radius,
        std::array<float, 4> ring_color, bool dotted = false) {
        constexpr std::size_t sections = 32U;
        constexpr double tau = 6.28318530717958647692;
        for (std::size_t index = 0U; index < sections; ++index) {
            if (dotted && index % 2U != 0U) continue;
            const auto a = tau * static_cast<double>(index) / static_cast<double>(sections);
            const auto b = tau * static_cast<double>(index + 1U) / static_cast<double>(sections);
            line({centre.x + std::cos(a) * radius, centre.y + std::sin(a) * radius},
                {centre.x + std::cos(b) * radius, centre.y + std::sin(b) * radius},
                height, height, 0.10, ring_color);
        }
    };
    const auto marker = [&mesh, &add_vertex, &preview_height](RoadWorldPosition point,
        double along, std::array<float, 4> marker_color) {
        constexpr float radius = 0.20F;
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        const auto height = preview_height(point, along);
        add_vertex({point.x - radius, point.y - radius}, height, marker_color);
        add_vertex({point.x + radius, point.y - radius}, height, marker_color);
        add_vertex({point.x + radius, point.y + radius}, height, marker_color);
        add_vertex({point.x - radius, point.y + radius}, height, marker_color);
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    };
    const auto start = request.points.front();
    const auto endpoint = request.points.back();
    const auto start_height = preview_height(start, 0.0);
    const auto end_height = preview_height(endpoint, 1.0);
    const auto dx = endpoint.x - start.x;
    const auto dz = endpoint.y - start.y;
    const auto length = std::hypot(dx, dz);
    const std::array<float, 4> guide_color{theme_accent_color[0], theme_accent_color[1], theme_accent_color[2], 0.84F};
    const std::array<float, 4> grid_color{theme_accent_color[0], theme_accent_color[1], theme_accent_color[2], 0.42F};
    // Show the land that this still-uncommitted road will make developable.
    // The translucent frontage ribbon remains legible at city scale, while
    // the grid itself becomes coarser as individual metre cells approach a
    // pixel. Elevated roads and highways do not provide ordinary frontage.
    const bool frontage_grid_visible = show_frontage_grid && terrain != nullptr &&
        request.profile != RoadProfile::HighCapacity &&
        request.grade == RoadGrade::AtGrade && length > 1.0e-8;
    if (frontage_grid_visible) {
        const auto centreline = segment_centerline(segment, start, endpoint);
        constexpr double frontage_depth = 10.0;
        const auto corridor_width = runtime != nullptr ? runtime->total_width :
            road_corridor_type(request.profile).total_width;
        const auto road_edge = corridor_width * 0.5 + 0.35;
        double total_length = 0.0;
        for (std::size_t index = 1U; index < centreline.size(); ++index)
            total_length += std::hypot(centreline[index].x - centreline[index - 1U].x,
                centreline[index].y - centreline[index - 1U].y);
        const auto finite_camera_height = std::isfinite(camera_world_height) ?
            std::max(1.0, camera_world_height) : 120.0;
        const auto camera_detail_step = finite_camera_height <= 130.0 ? 1.0 :
            (finite_camera_height <= 320.0 ? 2.0 :
            (finite_camera_height <= 720.0 ? 5.0 : 10.0));
        // Long drags retain metre-scale terrain samples but draw fewer grid
        // lines.  Otherwise every longitudinal line repeats the same terrain
        // tessellation for kilometres on every cursor update.
        const auto detail_step = long_preview ? std::max(2.0, camera_detail_step) : camera_detail_step;
        // Keep long drags bounded as well as screen-space stable.
        const auto cross_step = std::max(detail_step,
            std::ceil(total_length / 320.0 / detail_step) * detail_step);
        const auto minor_width = std::clamp(finite_camera_height * 0.00065, 0.070, 0.24);
        const auto major_width = std::clamp(minor_width * 1.65, 0.12, 0.34);
        const auto ground_height = [terrain](RoadWorldPosition point) {
            return static_cast<double>(terrain->sample_render_height(point.x, point.y)) + 0.34;
        };
        // A single quad whose two end heights span a long drag is a chord, not
        // a terrain-following line.  On even gentle rolling terrain that chord
        // repeatedly falls below the depth buffer, producing the broken,
        // flickering grid seen at both close and distant camera heights.  Keep
        // every frontage primitive close to the sampled terrain instead.
        const auto terrain_span = std::clamp(detail_step, 1.0, 2.0);
        const auto terrain_line = [&line, &ground_height, terrain_span](
            RoadWorldPosition from, RoadWorldPosition to, double width,
            std::array<float, 4> color) {
            const auto distance = std::hypot(to.x - from.x, to.y - from.y);
            const auto sections = std::clamp<std::size_t>(
                static_cast<std::size_t>(std::ceil(distance / terrain_span)),
                1U, 1024U);
            auto previous_height = ground_height(from);
            for (std::size_t section = 0U; section < sections; ++section) {
                const auto t0 = static_cast<double>(section) /
                    static_cast<double>(sections);
                const auto t1 = static_cast<double>(section + 1U) /
                    static_cast<double>(sections);
                const RoadWorldPosition a{
                    from.x + (to.x - from.x) * t0,
                    from.y + (to.y - from.y) * t0};
                const RoadWorldPosition b{
                    from.x + (to.x - from.x) * t1,
                    from.y + (to.y - from.y) * t1};
                const auto next_height = ground_height(b);
                line(a, b, previous_height, next_height, width, color);
                previous_height = next_height;
            }
        };
        double travelled = 0.0;
        for (std::size_t index = 1U; index < centreline.size(); ++index) {
            const auto a = centreline[index - 1U];
            const auto b = centreline[index];
            const auto section_dx = b.x - a.x;
            const auto section_dz = b.y - a.y;
            const auto section_length = std::hypot(section_dx, section_dz);
            if (section_length <= 1.0e-8) continue;
            const RoadWorldPosition normal{-section_dz / section_length,
                section_dx / section_length};
            for (const auto side : {-1.0, 1.0}) {
                const auto along_sections = std::clamp<std::size_t>(
                    static_cast<std::size_t>(std::ceil(section_length / terrain_span)),
                    1U, 1024U);
                const auto depth_sections = std::clamp<std::size_t>(
                    static_cast<std::size_t>(std::ceil(frontage_depth / terrain_span)),
                    1U, 10U);
                (void)metroplex::graphics::append_road_frontage_ribbon(mesh, *terrain,
                    {a.x, a.y}, {b.x, b.y}, normal, side, road_edge, frontage_depth,
                    along_sections, depth_sections, {0.10F, 0.68F, 0.47F, 0.105F});

                for (double depth = 0.0; depth <= frontage_depth + 1.0e-8;
                    depth += detail_step) {
                    const auto offset = side * (road_edge + depth);
                    const RoadWorldPosition from{a.x + normal.x * offset,
                        a.y + normal.y * offset};
                    const RoadWorldPosition to{b.x + normal.x * offset,
                        b.y + normal.y * offset};
                    const auto row = static_cast<int>(std::lround(depth));
                    const bool major = depth < 1.0e-8 ||
                        std::abs(depth - frontage_depth) < 1.0e-8 || row % 5 == 0;
                    terrain_line(from, to,
                        major ? major_width : minor_width,
                        major ? std::array<float, 4>{0.22F, 0.96F, 0.70F, 0.66F} :
                            std::array<float, 4>{0.26F, 0.86F, 0.64F, 0.34F});
                }
                auto next_cross = std::ceil((travelled - 1.0e-8) / cross_step) * cross_step;
                if (next_cross < travelled + 1.0e-8) next_cross += cross_step;
                for (; next_cross < travelled + section_length - 1.0e-8;
                    next_cross += cross_step) {
                    const auto fraction = (next_cross - travelled) / section_length;
                    const RoadWorldPosition centre{a.x + section_dx * fraction,
                        a.y + section_dz * fraction};
                    const RoadWorldPosition inner{centre.x + normal.x * side * road_edge,
                        centre.y + normal.y * side * road_edge};
                    const RoadWorldPosition outer{centre.x + normal.x * side *
                            (road_edge + frontage_depth),
                        centre.y + normal.y * side * (road_edge + frontage_depth)};
                    const auto metre = static_cast<int>(std::lround(next_cross));
                    const bool major = metre % 5 == 0;
                    terrain_line(inner, outer,
                        major ? major_width : minor_width,
                        major ? std::array<float, 4>{0.22F, 0.94F, 0.70F, 0.54F} :
                            std::array<float, 4>{0.26F, 0.86F, 0.64F, 0.32F});
                }
            }
            travelled += section_length;
        }
    }
    if (snap_settings != nullptr && snap_settings->enabled) {
        if ((snap_settings->guideline || snap_settings->orthogonal) && length > 1.0e-8) {
            const auto ux = dx / length;
            const auto uz = dz / length;
            dashed_line({start.x - ux * 20.0, start.y - uz * 20.0}, start,
                start_height, start_height, 0.09, guide_color);
            dashed_line(endpoint, {endpoint.x + ux * 28.0, endpoint.y + uz * 28.0},
                end_height, end_height, 0.09, guide_color);
        }
        if (snap_settings->grid && snap_settings->grid_size > 0.0 && !frontage_grid_visible) {
            const auto spacing = std::max(0.5, snap_settings->grid_size);
            const auto extent = std::max(5.0, spacing * 5.0);
            const auto centre_x = std::round(endpoint.x / spacing) * spacing;
            const auto centre_z = std::round(endpoint.y / spacing) * spacing;
            for (double offset = -extent; offset <= extent + 1.0e-8; offset += spacing) {
                dashed_line({centre_x - extent, centre_z + offset},
                    {centre_x + extent, centre_z + offset}, end_height, end_height,
                    0.045, grid_color, 0.28, 0.42);
                dashed_line({centre_x + offset, centre_z - extent},
                    {centre_x + offset, centre_z + extent}, end_height, end_height,
                    0.045, grid_color, 0.28, 0.42);
            }
        }
        if (snap_settings->length && length > 1.0e-8)
            ring(start, start_height, length, grid_color, true);
    }
    if (placement.edit.snapped_points.size() >= 2U) {
        const auto snap_color = placement.edit.snap_node != 0U ?
            std::array<float, 4>{0.20F, 1.0F, 0.38F, 0.92F} :
            std::array<float, 4>{0.25F, 0.72F, 1.0F, 0.92F};
        marker(placement.edit.snapped_points.front(), 0.0, snap_color);
        marker(placement.edit.snapped_points.back(), 1.0, snap_color);
        if (placement.edit.snap_node != 0U || placement.edit.snap_segment != 0U) {
            ring(placement.edit.snapped_points.back(), end_height,
                placement.edit.snap_node != 0U ? 0.85 : 0.62, snap_color);
            ring(placement.edit.snapped_points.back(), end_height,
                placement.edit.snap_node != 0U ? 1.18 : 0.92, snap_color, true);
        }
    }
    for (const auto point : placement.edit.intersection_points)
        marker(point, 0.5, {1.0F, 0.86F, 0.18F, 0.95F});
    return mesh;
}

void append_road_cursor(metroplex::graphics::RoadRenderMesh& mesh,
    metroplex::transport::RoadWorldPosition centre, double elevation,
    double radius, bool snapped, bool valid) {
    using metroplex::graphics::RoadRenderVertex;
    constexpr std::size_t sections = 48U;
    constexpr double tau = 6.28318530717958647692;
    const auto color = !valid ? std::array<float, 4>{1.0F, 0.14F, 0.14F, 0.96F} :
        snapped ? std::array<float, 4>{0.22F, 1.0F, 0.46F, 0.98F} :
        std::array<float, 4>{0.10F, 0.80F, 1.0F, 0.94F};
    const auto inner = radius * 0.80;
    const auto height = elevation + 0.32;
    const auto add_vertex = [&mesh, &color, height](double x, double z) {
        RoadRenderVertex vertex{};
        vertex.position[0] = static_cast<float>(x);
        vertex.position[1] = static_cast<float>(height);
        vertex.position[2] = static_cast<float>(z);
        for (std::size_t channel = 0U; channel < color.size(); ++channel)
            vertex.color[channel] = color[channel];
        mesh.vertices.push_back(vertex);
        mesh.structural_values.push_back(0U);
    };
    for (std::size_t index = 0U; index < sections; ++index) {
        const auto a = tau * static_cast<double>(index) / static_cast<double>(sections);
        const auto b = tau * static_cast<double>(index + 1U) / static_cast<double>(sections);
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        add_vertex(centre.x + std::cos(a) * inner, centre.y + std::sin(a) * inner);
        add_vertex(centre.x + std::cos(a) * radius, centre.y + std::sin(a) * radius);
        add_vertex(centre.x + std::cos(b) * radius, centre.y + std::sin(b) * radius);
        add_vertex(centre.x + std::cos(b) * inner, centre.y + std::sin(b) * inner);
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U,
            base, base + 2U, base + 3U});
    }
    // A small centre disc makes the exact snap point readable even when the
    // surrounding road surface has similar colours.
    const auto centre_base = static_cast<std::uint32_t>(mesh.vertices.size());
    add_vertex(centre.x, centre.y);
    constexpr double dot_radius_scale = 0.13;
    for (std::size_t index = 0U; index <= sections; ++index) {
        const auto angle = tau * static_cast<double>(index) / static_cast<double>(sections);
        add_vertex(centre.x + std::cos(angle) * radius * dot_radius_scale,
            centre.y + std::sin(angle) * radius * dot_radius_scale);
    }
    for (std::size_t index = 0U; index < sections; ++index) {
        mesh.indices.insert(mesh.indices.end(), {centre_base,
            centre_base + static_cast<std::uint32_t>(index) + 1U,
            centre_base + static_cast<std::uint32_t>(index) + 2U});
    }
}

void append_utility_overlay_link(metroplex::graphics::RoadRenderMesh& mesh,
    metroplex::transport::RoadWorldPosition start,
    metroplex::transport::RoadWorldPosition end,
    const metroplex::terrain::TerrainHeightfield& terrain,
    std::array<float, 4> color, double width) {
    using metroplex::graphics::RoadRenderVertex;
    const auto dx = end.x - start.x;
    const auto dz = end.y - start.y;
    const auto distance = std::hypot(dx, dz);
    if (distance <= 1.0e-6) return;
    const auto nx = -dz / distance * width * 0.5;
    const auto nz = dx / distance * width * 0.5;
    const auto sections = std::clamp<std::size_t>(
        static_cast<std::size_t>(std::ceil(distance / 4.0)), 1U, 256U);
    const auto add_vertex = [&](double x, double z) {
        RoadRenderVertex vertex{};
        vertex.position[0] = static_cast<float>(x);
        vertex.position[1] = terrain.sample_render_height(x, z) + 0.28F;
        vertex.position[2] = static_cast<float>(z);
        for (std::size_t channel = 0U; channel < color.size(); ++channel)
            vertex.color[channel] = color[channel];
        mesh.vertices.push_back(vertex);
        mesh.structural_values.push_back(0U);
    };
    for (std::size_t section = 0U; section < sections; ++section) {
        const auto a = static_cast<double>(section) / static_cast<double>(sections);
        const auto b = static_cast<double>(section + 1U) / static_cast<double>(sections);
        const auto ax = start.x + dx * a;
        const auto az = start.y + dz * a;
        const auto bx = start.x + dx * b;
        const auto bz = start.y + dz * b;
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        add_vertex(ax + nx, az + nz);
        add_vertex(ax - nx, az - nz);
        add_vertex(bx - nx, bz - nz);
        add_vertex(bx + nx, bz + nz);
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U,
            base, base + 2U, base + 3U});
    }
}

metroplex::graphics::RoadRenderMesh terrain_brush_mesh(
    const metroplex::terrain::TerrainHeightfield& terrain,
    const metroplex::terrain::TerrainBrush& brush,
    TerrainToolMode mode,
    bool slope_start_pending) {
    using metroplex::graphics::RoadRenderMesh;
    using metroplex::graphics::RoadRenderVertex;
    RoadRenderMesh mesh;
    constexpr std::size_t sections = 64U;
    constexpr double tau = 6.28318530717958647692;
    const auto main_color = mode == TerrainToolMode::Lower ?
        std::array<float, 4>{1.0F, 0.44F, 0.18F, 0.90F} :
        mode == TerrainToolMode::Level ? std::array<float, 4>{0.40F, 0.82F, 1.0F, 0.90F} :
        mode == TerrainToolMode::Smooth ? std::array<float, 4>{0.72F, 0.48F, 1.0F, 0.90F} :
        mode == TerrainToolMode::Slope ? std::array<float, 4>{1.0F, 0.82F, 0.22F, 0.92F} :
        std::array<float, 4>{0.20F, 1.0F, 0.48F, 0.90F};
    const auto add_vertex = [&mesh](double x, double y, double z,
        const std::array<float, 4>& color) {
        RoadRenderVertex vertex{};
        vertex.position[0] = static_cast<float>(x);
        vertex.position[1] = static_cast<float>(y);
        vertex.position[2] = static_cast<float>(z);
        std::copy(color.begin(), color.end(), vertex.color);
        mesh.vertices.push_back(vertex);
        mesh.structural_values.push_back(0U);
    };
    const auto surface_height = [&terrain](double x, double z) {
        return static_cast<double>(terrain.sample_render_height(x, z)) + 0.24;
    };
    const auto append_ring = [&](double cx, double cz, double radius, double width,
        std::array<float, 4> color, bool dotted) {
        const auto inner = std::max(0.01, radius - width);
        for (std::size_t index = 0U; index < sections; ++index) {
            if (dotted && index % 2U != 0U) continue;
            const auto a = tau * static_cast<double>(index) / static_cast<double>(sections);
            const auto b = tau * static_cast<double>(index + 1U) / static_cast<double>(sections);
            const auto ax0 = cx + std::cos(a) * inner;
            const auto az0 = cz + std::sin(a) * inner;
            const auto ax1 = cx + std::cos(a) * radius;
            const auto az1 = cz + std::sin(a) * radius;
            const auto bx1 = cx + std::cos(b) * radius;
            const auto bz1 = cz + std::sin(b) * radius;
            const auto bx0 = cx + std::cos(b) * inner;
            const auto bz0 = cz + std::sin(b) * inner;
            const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
            add_vertex(ax0, surface_height(ax0, az0), az0, color);
            add_vertex(ax1, surface_height(ax1, az1), az1, color);
            add_vertex(bx1, surface_height(bx1, bz1), bz1, color);
            add_vertex(bx0, surface_height(bx0, bz0), bz0, color);
            mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U,
                base, base + 2U, base + 3U});
        }
    };
    const auto append_disc = [&](double cx, double cz, double radius,
        std::array<float, 4> color) {
        color[3] = 0.13F;
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        add_vertex(cx, surface_height(cx, cz), cz, color);
        for (std::size_t index = 0U; index <= sections; ++index) {
            const auto angle = tau * static_cast<double>(index) / static_cast<double>(sections);
            const auto x = cx + std::cos(angle) * radius;
            const auto z = cz + std::sin(angle) * radius;
            add_vertex(x, surface_height(x, z), z, color);
        }
        for (std::size_t index = 0U; index < sections; ++index)
            mesh.indices.insert(mesh.indices.end(), {base, base + static_cast<std::uint32_t>(index) + 1U,
                base + static_cast<std::uint32_t>(index) + 2U});
    };
    const auto append_line = [&](double ax, double az, double bx, double bz,
        double width, std::array<float, 4> color) {
        const auto dx = bx - ax;
        const auto dz = bz - az;
        const auto length = std::hypot(dx, dz);
        if (length <= 1.0e-6) return;
        const auto nx = -dz / length * width * 0.5;
        const auto nz = dx / length * width * 0.5;
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        add_vertex(ax + nx, surface_height(ax + nx, az + nz), az + nz, color);
        add_vertex(ax - nx, surface_height(ax - nx, az - nz), az - nz, color);
        add_vertex(bx - nx, surface_height(bx - nx, bz - nz), bz - nz, color);
        add_vertex(bx + nx, surface_height(bx + nx, bz + nz), bz + nz, color);
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U,
            base, base + 2U, base + 3U});
    };

    append_disc(brush.center_x, brush.center_z, brush.radius, main_color);
    append_ring(brush.center_x, brush.center_z, brush.radius,
        std::clamp(brush.radius * 0.055, 0.08, 0.35), main_color, false);
    append_ring(brush.center_x, brush.center_z, brush.radius * 0.58,
        std::clamp(brush.radius * 0.025, 0.04, 0.16), main_color, true);
    if (mode == TerrainToolMode::Slope && slope_start_pending) {
        append_line(brush.center_x, brush.center_z, brush.end_x, brush.end_z,
            std::clamp(brush.radius * 0.06, 0.10, 0.42), main_color);
        append_ring(brush.end_x, brush.end_z,
            std::clamp(brush.radius * 0.22, 0.32, 1.20), 0.10, main_color, false);
    }
    return mesh;
}

enum class PlacementPreviewStyle : std::uint8_t { Civic, WaterPlant, SewagePlant, OilPowerPlant, Footprint };

metroplex::graphics::RoadRenderMesh placement_preview_mesh(const metroplex::placement::PlacementResult& placement,
    const metroplex::terrain::TerrainHeightfield* terrain,
    PlacementPreviewStyle style = PlacementPreviewStyle::Civic) {
    metroplex::graphics::RoadRenderMesh mesh;
    const auto& footprint = placement.footprint;
    const auto c = std::cos(footprint.rotation);
    const auto s = std::sin(footprint.rotation);
    double height = 0.0;
    if (terrain != nullptr) height = terrain->sample_height(footprint.x, footprint.z).height;
    const auto color = placement.valid ? std::array<float, 4>{0.20F, 0.95F, 0.52F, 0.46F} :
        std::array<float, 4>{1.0F, 0.12F, 0.12F, 0.52F};
    const auto append_box = [&](double local_x, double local_z, double width, double depth,
        double box_height, double base_height, float tint) {
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        const auto half_width = width * 0.5;
        const auto half_depth = depth * 0.5;
        const std::array<std::array<double, 3>, 8> corners{{
            {-half_width, base_height, -half_depth}, {half_width, base_height, -half_depth},
            {half_width, base_height, half_depth}, {-half_width, base_height, half_depth},
            {-half_width, base_height + box_height, -half_depth}, {half_width, base_height + box_height, -half_depth},
            {half_width, base_height + box_height, half_depth}, {-half_width, base_height + box_height, half_depth}}};
        for (const auto& corner : corners) {
            const auto offset_x = local_x + corner[0];
            const auto offset_z = local_z + corner[2];
            metroplex::graphics::RoadRenderVertex vertex{};
            vertex.position[0] = static_cast<float>(footprint.x + offset_x * c - offset_z * s);
            vertex.position[1] = static_cast<float>(height + corner[1]);
            vertex.position[2] = static_cast<float>(footprint.z + offset_x * s + offset_z * c);
            for (std::size_t channel = 0U; channel < 3U; ++channel)
                vertex.color[channel] = std::clamp(color[channel] * tint, 0.0F, 1.0F);
            vertex.color[3] = color[3];
            mesh.vertices.push_back(vertex);
        }
        constexpr std::array<std::uint32_t, 36> indices{{
            0, 2, 1, 0, 3, 2, 4, 5, 6, 4, 6, 7,
            0, 1, 5, 0, 5, 4, 1, 2, 6, 1, 6, 5,
            2, 3, 7, 2, 7, 6, 3, 0, 4, 3, 4, 7}};
        for (const auto index : indices) mesh.indices.push_back(base + index);
    };
    append_box(0.0, 0.0, footprint.width, footprint.depth, 0.18, 0.10, 0.72F);
    if (style == PlacementPreviewStyle::Footprint) return mesh;
    if (style == PlacementPreviewStyle::OilPowerPlant) {
        append_box(-footprint.width * 0.22, 0.0, footprint.width * 0.24, footprint.depth * 0.58, 1.15, 0.28, 0.88F);
        append_box(footprint.width * 0.22, 0.0, footprint.width * 0.24, footprint.depth * 0.58, 1.15, 0.28, 0.88F);
        append_box(0.0, -footprint.depth * 0.34, footprint.width * 0.76, footprint.depth * 0.08, 1.9, 0.28, 1.0F);
    } else if (style == PlacementPreviewStyle::WaterPlant) {
        append_box(-footprint.width * 0.22, 0.0, footprint.width * 0.36, footprint.depth * 0.62, 1.0, 0.28, 0.92F);
        append_box(footprint.width * 0.24, 0.0, footprint.width * 0.30, footprint.depth * 0.46, 1.65, 0.28, 1.0F);
    } else if (style == PlacementPreviewStyle::SewagePlant) {
        append_box(-footprint.width * 0.25, 0.0, footprint.width * 0.30, footprint.depth * 0.52, 0.72, 0.28, 0.84F);
        append_box(0.10, 0.0, footprint.width * 0.24, footprint.depth * 0.52, 0.72, 0.28, 0.84F);
        append_box(footprint.width * 0.31, 0.0, footprint.width * 0.18, footprint.depth * 0.42, 1.55, 0.28, 1.0F);
    } else {
        append_box(0.0, 0.0, footprint.width * 0.74, footprint.depth * 0.70, 1.8, 0.28, 1.0F);
    }
    return mesh;
}

// Civil broadphase bounds are never shown as reserved land: only installed
// platform, access and equipment components contribute to this footprint ghost.
metroplex::graphics::RoadRenderMesh station_occupied_preview_mesh(
    const metroplex::placement::PlacementResult& placement,
    std::span<const metroplex::building::ParcelFootprint> parts,
    const metroplex::terrain::TerrainHeightfield* terrain) {
    metroplex::graphics::RoadRenderMesh result;
    for (const auto& part : parts) {
        auto component = placement;
        component.footprint = {part.center_x, part.center_z, part.width, part.depth, part.rotation};
        if (!append_rail_preview_mesh(result, placement_preview_mesh(component, terrain,
                PlacementPreviewStyle::Footprint))) break;
    }
    return result;
}

using metroplex::graphics::zoning_overlay_mesh;

[[maybe_unused]] metroplex::graphics::RoadRenderMesh land_value_overlay_mesh(
    std::span<const metroplex::building::ParcelRecord> parcels,
    std::span<const metroplex::land_use::LandValueChunkState> states,
    std::optional<metroplex::land_use::LandValueUse> use_override,
    const metroplex::terrain::TerrainHeightfield* terrain) {
    metroplex::graphics::RoadRenderMesh mesh;
    mesh.vertices.reserve(parcels.size() * 4U);
    mesh.indices.reserve(parcels.size() * 6U);
    const auto& definition = metroplex::ui::data_view_definition(
        metroplex::ui::DataMetric::LandValue);
    for (const auto& parcel : parcels) {
        if (parcel.chunk_index >= states.size() || parcel.footprint.width <= 0.0 ||
            parcel.footprint.depth <= 0.0) continue;
        const auto use = use_override.value_or(static_cast<metroplex::land_use::LandValueUse>(
            std::min<std::size_t>(static_cast<std::size_t>(parcel.land_use),
                metroplex::land_use::LandValueUseCount - 1U)));
        const auto price = states[parcel.chunk_index]
            .market_price_index[static_cast<std::size_t>(use)];
        const auto normalized = metroplex::ui::normalize_data_value(definition,
            price * 100.0);
        const auto sampled = metroplex::ui::sample_color_ramp(definition, normalized);
        const std::array color{sampled.red, sampled.green, sampled.blue,
            std::clamp(sampled.alpha * 0.48F, 0.28F, 0.44F)};
        const double cosine = std::cos(parcel.footprint.rotation);
        const double sine = std::sin(parcel.footprint.rotation);
        const double half_width = std::max(0.05, parcel.footprint.width * 0.5 - 0.12);
        const double half_depth = std::max(0.05, parcel.footprint.depth * 0.5 - 0.12);
        const std::array<std::array<double, 2U>, 4U> local_corners{{
            {-half_width, -half_depth}, {half_width, -half_depth},
            {half_width, half_depth}, {-half_width, half_depth}}};
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        for (const auto& local : local_corners) {
            const double x = parcel.footprint.center_x + local[0] * cosine - local[1] * sine;
            const double z = parcel.footprint.center_z + local[0] * sine + local[1] * cosine;
            const double height = terrain == nullptr ? 0.0 : terrain->sample_height(x, z).height;
            mesh.vertices.push_back({{static_cast<float>(x), static_cast<float>(height + 0.16),
                static_cast<float>(z)}, {color[0], color[1], color[2], color[3]}});
            mesh.vertices.back().asset_material =
                metroplex::graphics::data_overlay_material_marker;
        }
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    }
    return mesh;
}

std::vector<metroplex::graphics::BuildingDataOverlayChunk>
land_value_building_colors(
    std::span<const metroplex::land_use::LandValueChunkState> states) {
    std::vector<metroplex::graphics::BuildingDataOverlayChunk> colors(states.size());
    const auto& definition = metroplex::ui::data_view_definition(
        metroplex::ui::DataMetric::LandValue);
    for (std::size_t chunk = 0U; chunk < states.size(); ++chunk) {
        for (std::size_t use = 0U; use < metroplex::building::BuildingUseCount; ++use) {
            const auto price = states[chunk].market_price_index[use];
            const auto normalized = metroplex::ui::normalize_data_value(
                definition, price * 100.0);
            const auto sampled = metroplex::ui::sample_color_ramp(definition, normalized);
            colors[chunk][use] = {sampled.red, sampled.green, sampled.blue,
                std::clamp(sampled.alpha * 0.82F, 0.54F, 0.74F)};
        }
    }
    return colors;
}

std::vector<metroplex::graphics::BuildingDataOverlayChunk>
chunk_data_overlay_colors(std::span<const double> values,
    metroplex::ui::DataMetric metric) {
    std::vector<metroplex::graphics::BuildingDataOverlayChunk> colors(values.size());
    const auto& definition = metroplex::ui::data_view_definition(metric);
    for (std::size_t chunk = 0U; chunk < values.size(); ++chunk) {
        const auto normalized = metroplex::ui::normalize_data_value(definition, values[chunk]);
        const auto sampled = metroplex::ui::sample_color_ramp(definition, normalized);
        const std::array<float, 4> color{sampled.red, sampled.green, sampled.blue,
            std::clamp(sampled.alpha * 0.82F, 0.54F, 0.74F)};
        colors[chunk].fill(color);
    }
    return colors;
}

[[maybe_unused]] metroplex::graphics::RoadRenderMesh parcel_data_overlay_mesh(
    std::span<const metroplex::building::ParcelRecord> parcels,
    std::span<const metroplex::graphics::BuildingDataOverlayChunk> colors,
    const metroplex::terrain::TerrainHeightfield* terrain,
    const metroplex::building::ParcelBuildingSystem* distribution = nullptr,
    std::uint8_t network_mask = 7) {
    metroplex::graphics::RoadRenderMesh mesh;
    mesh.vertices.reserve(parcels.size() * 4U);
    mesh.indices.reserve(parcels.size() * 6U);
    for (const auto& parcel : parcels) {
        if (parcel.chunk_index >= colors.size() || parcel.footprint.width <= 0.0 ||
            parcel.footprint.depth <= 0.0) continue;
        const auto use = std::min<std::size_t>(static_cast<std::size_t>(parcel.land_use),
            metroplex::building::BuildingUseCount - 1U);
        auto color = colors[parcel.chunk_index][use];
        if (distribution) {
            const unsigned kind=network_mask==1 ? 0U : network_mask==2 ? 1U : 2U;
            const auto service=distribution->road_utility_service(parcel.road_id,std::array<double,3>{1,1,1})[kind];
            color=!(distribution->road_utility_access(parcel.road_id)&network_mask) ? std::array<float,4>{.85F,.12F,.20F,.8F} :
                service<.95 ? std::array<float,4>{1.F,.64F,.08F,.8F} : std::array<float,4>{.08F,.83F,.96F,.8F};
        }
        color[3] = std::clamp(color[3] * 0.58F, 0.28F, 0.44F);
        const double cosine = std::cos(parcel.footprint.rotation);
        const double sine = std::sin(parcel.footprint.rotation);
        const double half_width = std::max(0.05, parcel.footprint.width * 0.5 - 0.12);
        const double half_depth = std::max(0.05, parcel.footprint.depth * 0.5 - 0.12);
        const std::array<std::array<double, 2U>, 4U> local_corners{{
            {-half_width, -half_depth}, {half_width, -half_depth},
            {half_width, half_depth}, {-half_width, half_depth}}};
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        for (const auto& local : local_corners) {
            const double x = parcel.footprint.center_x + local[0] * cosine - local[1] * sine;
            const double z = parcel.footprint.center_z + local[0] * sine + local[1] * cosine;
            const double height = terrain == nullptr ? 0.0 : terrain->sample_height(x, z).height;
            mesh.vertices.push_back({{static_cast<float>(x), static_cast<float>(height + 0.16),
                static_cast<float>(z)}, {color[0], color[1], color[2], color[3]}});
            mesh.vertices.back().asset_material =
                metroplex::graphics::data_overlay_material_marker;
        }
        mesh.indices.insert(mesh.indices.end(),
            {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    }
    return mesh;
}

std::array<float, 4> housing_overlay_color(double value) noexcept {
    const auto t = static_cast<float>(std::clamp(value, 0.0, 1.0));
    return {0.18f + 0.78f * t, 0.24f + 0.60f * (1.0f - std::abs(2.0f * t - 1.0f)), 0.92f - 0.68f * t, 0.64f};
}

metroplex::graphics::RoadRenderMesh housing_overlay_mesh(
    std::span<const metroplex::world::Chunk> chunks,
    std::span<const metroplex::land_use::HousingChunkState> states,
    std::uint8_t view,
    const metroplex::terrain::TerrainHeightfield* terrain) {
    metroplex::graphics::RoadRenderMesh mesh;
    const auto count = std::min(chunks.size(), states.size());
    for (std::size_t index = 0; index < count; ++index) {
        const auto& state = states[index];
        double value = 0.0;
        if (view == 0U) value = std::clamp(std::log(std::max(0.25, state.housing_price_index)) / std::log(4.0), 0.0, 1.0);
        else if (view == 1U) value = state.residential_capacity > 0U ?
            static_cast<double>(state.vacant_units) / static_cast<double>(state.residential_capacity) : 0.0;
        else if (view == 2U) value = state.potential_development_pressure;
        else value = state.max_developable_capacity > 0U ?
            static_cast<double>(state.residential_capacity) / static_cast<double>(state.max_developable_capacity) : 0.0;
        const auto coord = chunks[index].coord();
        const auto color = housing_overlay_color(value);
        const auto x = static_cast<double>(coord.x);
        const auto z = static_cast<double>(coord.y);
        double height = 0.0;
        if (terrain != nullptr) height = terrain->sample_height(x + 0.5, z + 0.5).height;
        const auto y = static_cast<float>(height + 0.14);
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back({{static_cast<float>(x), y, static_cast<float>(z)}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{static_cast<float>(x + 1.0), y, static_cast<float>(z)}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{static_cast<float>(x + 1.0), y, static_cast<float>(z + 1.0)}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{static_cast<float>(x), y, static_cast<float>(z + 1.0)}, {color[0], color[1], color[2], color[3]}});
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    }
    return mesh;
}

metroplex::graphics::RoadRenderMesh property_overlay_mesh(
    std::span<const metroplex::world::Chunk> chunks,
    std::span<const metroplex::land_use::GeneralizedLandUseChunkState> states,
    std::uint8_t view,
    const metroplex::terrain::TerrainHeightfield* terrain) {
    metroplex::graphics::RoadRenderMesh mesh;
    const auto count = std::min(chunks.size(), states.size());
    for (std::size_t index = 0; index < count; ++index) {
        const auto& property = view < 3U ? states[index].commercial : states[index].industrial;
        const auto rent_value = std::clamp(std::log(std::max(0.25, property.rent_index)) / std::log(4.0), 0.0, 1.0);
        const auto vacancy_value = property.floor_space > 0.0 ? std::clamp(property.vacant_space / property.floor_space, 0.0, 1.0) : 0.0;
        const auto value = view % 3U == 0U ? rent_value : view % 3U == 1U ? vacancy_value : property.potential_development_pressure;
        const auto color = housing_overlay_color(value);
        const auto coord = chunks[index].coord();
        double height = 0.0;
        if (terrain != nullptr) height = terrain->sample_height(static_cast<double>(coord.x) + 0.5, static_cast<double>(coord.y) + 0.5).height;
        const auto y = static_cast<float>(height + 0.16);
        const auto x = static_cast<float>(coord.x);
        const auto z = static_cast<float>(coord.y);
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back({{x, y, z}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x + 1.0f, y, z}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x + 1.0f, y, z + 1.0f}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x, y, z + 1.0f}, {color[0], color[1], color[2], color[3]}});
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    }
    return mesh;
}

std::array<float, 4> development_overlay_color(double value) noexcept {
    const auto t = static_cast<float>(std::clamp(value, 0.0, 1.0));
    return {0.96f * t + 0.12f, 0.22f + 0.66f * (1.0f - t), 0.18f + 0.70f * (1.0f - std::abs(2.0f * t - 1.0f)), 0.68f};
}

metroplex::graphics::RoadRenderMesh development_overlay_mesh(
    std::span<const metroplex::world::Chunk> chunks,
    std::span<const metroplex::building::DevelopmentUnitState> units,
    std::span<const metroplex::building::BuildingRecord> buildings,
    std::uint8_t view,
    const metroplex::terrain::TerrainHeightfield* terrain) {
    metroplex::graphics::RoadRenderMesh mesh;
    const auto count = std::min(chunks.size(), units.size());
    for (std::size_t index = 0; index < count; ++index) {
        const auto& unit = units[index];
        double value = 0.0;
        if (view == 0U) {
            value = std::accumulate(unit.pressure.begin(), unit.pressure.begin() + 3, 0.0) / 3.0;
        } else if (view == 1U) {
            value = std::accumulate(unit.viability.begin(), unit.viability.begin() + 3, 0.0) / 3.0;
        } else if (view == 2U) {
            value = std::accumulate(unit.redevelopment_pressure.begin(), unit.redevelopment_pressure.begin() + 3, 0.0) / 3.0;
        } else if (view == 3U) {
            value = std::accumulate(unit.vacancy.begin(), unit.vacancy.begin() + 3, 0.0) / 3.0;
        } else if (view == 4U) {
            value = static_cast<double>(unit.selected_density) / static_cast<double>(metroplex::building::DevelopmentDensity::High);
        } else if (view == 5U) {
            double construction = 0.0;
            const auto offset = index * metroplex::building::BuildingUseCount;
            for (std::size_t use = 0; use < 3 && offset + use < buildings.size(); ++use) construction += buildings[offset + use].under_construction_capacity;
            value = std::clamp(construction / 512.0, 0.0, 1.0);
        } else {
            value = std::clamp(unit.average_condition, 0.0, 1.0);
        }
        const auto coord = chunks[index].coord();
        const auto color = development_overlay_color(value);
        const auto x = static_cast<float>(coord.x);
        const auto z = static_cast<float>(coord.y);
        double height = 0.0;
        if (terrain != nullptr) height = terrain->sample_height(static_cast<double>(coord.x) + 0.5, static_cast<double>(coord.y) + 0.5).height;
        const auto y = static_cast<float>(height + 0.18);
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back({{x, y, z}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x + 1.0f, y, z}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x + 1.0f, y, z + 1.0f}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x, y, z + 1.0f}, {color[0], color[1], color[2], color[3]}});
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    }
    return mesh;
}

metroplex::graphics::RoadRenderMesh migration_overlay_mesh(
    std::span<const metroplex::world::Chunk> chunks,
    std::span<const metroplex::simulation::MigrationChunkState> states,
    std::span<const metroplex::simulation::MigrationResidentialInput> inputs,
    std::uint8_t view,
    const metroplex::terrain::TerrainHeightfield* terrain) {
    metroplex::graphics::RoadRenderMesh mesh;
    const auto count = std::min(chunks.size(), states.size());
    for (std::size_t index = 0; index < count; ++index) {
        const auto& state = states[index];
        double value = state.smoothed_attractiveness;
        if (view == 1U) {
            const auto population = static_cast<double>(std::max<std::uint64_t>(1ULL, chunks[index].aggregate().population));
            value = std::clamp(0.5 + state.net_migration / std::max(1.0, population * 0.02), 0.0, 1.0);
        } else if (view == 2U) {
            value = state.housing_constraint;
        } else if (index < inputs.size()) {
            value = std::clamp(inputs[index].employment_accessibility * (1.0 - inputs[index].commute_burden), 0.0, 1.0);
        } else {
            value = state.employment_accessibility;
        }
        const auto color = housing_overlay_color(value);
        const auto coord = chunks[index].coord();
        double height = 0.0;
        if (terrain != nullptr) height = terrain->sample_height(static_cast<double>(coord.x) + 0.5, static_cast<double>(coord.y) + 0.5).height;
        const auto y = static_cast<float>(height + 0.18);
        const auto x = static_cast<float>(coord.x);
        const auto z = static_cast<float>(coord.y);
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back({{x, y, z}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x + 1.0f, y, z}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x + 1.0f, y, z + 1.0f}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x, y, z + 1.0f}, {color[0], color[1], color[2], color[3]}});
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    }
    return mesh;
}

std::array<float, 4> transport_overlay_color(double value) noexcept {
    const auto t = static_cast<float>(std::clamp(value, 0.0, 1.0));
    return {0.16f + 0.80f * t, 0.24f + 0.58f * (1.0f - std::abs(2.0f * t - 1.0f)), 0.90f - 0.66f * t, 0.64f};
}

metroplex::graphics::RoadRenderMesh transport_overlay_mesh(
    std::span<const metroplex::world::Chunk> chunks,
    std::span<const metroplex::transport::TransportChunkState> states,
    std::uint8_t view,
    const metroplex::terrain::TerrainHeightfield* terrain) {
    metroplex::graphics::RoadRenderMesh mesh;
    const auto count = std::min(chunks.size(), states.size());
    double maximum_traffic = 0.0;
    double maximum_cost = 0.0;
    for (std::size_t index = 0; index < count; ++index) {
        maximum_traffic = std::max(maximum_traffic, states[index].traffic_volume);
        maximum_cost = std::max(maximum_cost, states[index].average_commute_cost);
    }
    for (std::size_t index = 0; index < count; ++index) {
        const auto& state = states[index];
        const auto raw_value = view == 0U ? state.employment_accessibility : view == 1U ? state.worker_accessibility :
            view == 2U ? state.commute_burden : view == 3U ? (maximum_cost > 0.0 ? state.average_commute_cost / maximum_cost : 0.0) :
            view == 4U ? (maximum_traffic > 0.0 ? state.traffic_volume / maximum_traffic : 0.0) :
            view == 5U ? state.congestion_exposure : state.volume_capacity_ratio;
        const auto value = std::clamp(raw_value, 0.0, 1.0);
        const auto color = transport_overlay_color(value);
        const auto coord = chunks[index].coord();
        double height = 0.0;
        if (terrain != nullptr) height = terrain->sample_height(static_cast<double>(coord.x) + 0.5, static_cast<double>(coord.y) + 0.5).height;
        const auto y = static_cast<float>(height + 0.20);
        const auto x = static_cast<float>(coord.x);
        const auto z = static_cast<float>(coord.y);
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back({{x, y, z}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x + 1.0f, y, z}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x + 1.0f, y, z + 1.0f}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x, y, z + 1.0f}, {color[0], color[1], color[2], color[3]}});
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    }
    return mesh;
}

metroplex::graphics::RoadRenderMesh freight_road_overlay_mesh(
    const metroplex::transport::RoadNetworkSource& source,
    const metroplex::transport::RoadNetwork& routing,
    const metroplex::terrain::TerrainHeightfield& terrain) {
    using namespace metroplex;
    graphics::RoadRenderMesh mesh;
    std::unordered_map<transport::RoadSegmentId, std::array<double, 2>> flows;
    for (const auto& edge : routing.edges()) if (edge.enabled) {
        auto& value = flows[edge.source_segment_id];
        value[0] += edge.freight_road_equivalent_flow * edge.length;
        value[1] += edge.length;
    }
    const auto& definition = ui::data_view_definition(ui::DataMetric::FreightFlow);
    for (const auto& [id, flow] : flows) {
        const auto* segment = source.find_segment(id);
        if (!segment || flow[1] <= 0.0) continue;
        const auto* from = source.find_node(segment->from_node);
        const auto* to = source.find_node(segment->to_node);
        if (!from || !to) continue;
        const auto path = transport::segment_centerline(*segment, from->position, to->position);
        const auto volume = flow[0] / flow[1] *
            (segment->directionality == transport::RoadDirectionality::TwoWay ? 2.0 : 1.0);
        const auto color = ui::sample_color_ramp(definition, ui::normalize_data_value(definition, volume));
        const auto half_width = graphics::road_visual_width(segment->profile) * 0.42;
        const auto total_length = transport::polyline_length(path);
        double travelled = 0.0;
        for (std::size_t index = 1; index < path.size(); ++index) {
            const auto& a = path[index - 1U]; const auto& b = path[index];
            const auto length = std::hypot(b.x - a.x, b.y - a.y);
            if (length <= 0.0) continue;
            const auto nx = -(b.y - a.y) / length * half_width, nz = (b.x - a.x) / length * half_width;
            const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
            std::size_t corner = 0U;
            for (const auto& point : std::array<std::array<double, 2>, 4>{{{a.x + nx,a.y + nz}, {b.x + nx,b.y + nz}, {b.x - nx,b.y - nz}, {a.x - nx,a.y - nz}}}) {
                const auto along = travelled + ((corner == 1U || corner == 2U) ? length : 0.0);
                const auto y = segment->elevation_mode == transport::RoadElevationMode::Fixed ?
                    (segment->linear_vertical_profile && total_length > 0.0 ?
                        std::lerp(segment->fixed_elevation, segment->fixed_elevation_end, along / total_length) :
                        segment->fixed_elevation) : terrain.sample_render_height(point[0],point[1]);
                graphics::RoadRenderVertex vertex{{static_cast<float>(point[0]),static_cast<float>(y + 0.20),static_cast<float>(point[1])},
                    {color.red,color.green,color.blue,0.80F}};
                vertex.asset_material = graphics::data_overlay_material_marker;
                mesh.vertices.push_back(vertex);
                ++corner;
            }
            mesh.indices.insert(mesh.indices.end(), {base,base+1U,base+2U,base,base+2U,base+3U});
            travelled += length;
        }
    }
    return mesh;
}

metroplex::graphics::RoadRenderMesh goods_overlay_mesh(
    std::span<const metroplex::world::Chunk> chunks,
    std::span<const metroplex::transport::GoodsChunkState> states,
    std::uint8_t view,
    const metroplex::terrain::TerrainHeightfield* terrain) {
    metroplex::graphics::RoadRenderMesh mesh;
    const auto count = std::min(chunks.size(), states.size());
    double maximum = 0.0;
    for (std::size_t index = 0; index < count; ++index) {
        const auto& state = states[index];
        maximum = std::max(maximum, view == 0U ? state.goods_production : view == 1U ? state.goods_demand :
            view == 2U ? state.goods_unmet_demand : view == 3U ? state.freight_generated + state.freight_received :
            view == 4U ? state.industrial_logistics_accessibility : state.imported_goods + state.exported_goods);
    }
    for (std::size_t index = 0; index < count; ++index) {
        const auto& state = states[index];
        const auto raw = view == 0U ? state.goods_production : view == 1U ? state.goods_demand :
            view == 2U ? state.goods_unmet_demand : view == 3U ? state.freight_generated + state.freight_received :
            view == 4U ? state.industrial_logistics_accessibility : state.imported_goods + state.exported_goods;
        const auto value = maximum > 0.0 ? std::clamp(raw / maximum, 0.0, 1.0) : 0.0;
        const auto color = transport_overlay_color(value);
        const auto coord = chunks[index].coord();
        double height = 0.0;
        if (terrain != nullptr) height = terrain->sample_height(static_cast<double>(coord.x) + 0.5, static_cast<double>(coord.y) + 0.5).height;
        const auto y = static_cast<float>(height + 0.22);
        const auto x = static_cast<float>(coord.x);
        const auto z = static_cast<float>(coord.y);
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back({{x, y, z}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x + 1.0f, y, z}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x + 1.0f, y, z + 1.0f}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x, y, z + 1.0f}, {color[0], color[1], color[2], color[3]}});
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    }
    return mesh;
}

metroplex::graphics::RoadRenderMesh outcome_overlay_mesh(
    std::span<const metroplex::world::Chunk> chunks,
    std::span<const metroplex::civic::CivicOutcomeChunkState> states,
    bool health_view,
    const metroplex::terrain::TerrainHeightfield* terrain) {
    metroplex::graphics::RoadRenderMesh mesh;
    const auto count = std::min(chunks.size(), states.size());
    for (std::size_t index = 0; index < count; ++index) {
        const auto value = static_cast<float>(std::clamp(health_view ? states[index].health : states[index].human_capital, 0.0, 1.0));
        const auto color = std::array<float, 4>{0.90f - 0.70f * value, 0.20f + 0.70f * value, 0.16f + 0.18f * (1.0f - value), 0.62f};
        const auto coord = chunks[index].coord();
        double height = 0.0;
        if (terrain != nullptr) height = terrain->sample_height(static_cast<double>(coord.x) + 0.5, static_cast<double>(coord.y) + 0.5).height;
        const auto y = static_cast<float>(height + 0.14);
        const auto x = static_cast<float>(coord.x);
        const auto z = static_cast<float>(coord.y);
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back({{x, y, z}, {color[0], color[1], color[2], color[3]}}); mesh.vertices.push_back({{x + 1.0f, y, z}, {color[0], color[1], color[2], color[3]}});
        mesh.vertices.push_back({{x + 1.0f, y, z + 1.0f}, {color[0], color[1], color[2], color[3]}}); mesh.vertices.push_back({{x, y, z + 1.0f}, {color[0], color[1], color[2], color[3]}});
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    }
    return mesh;
}

metroplex::graphics::RoadRenderMesh rail_ridership_overlay_mesh(
    const metroplex::rail::RailNetwork& network,
    const metroplex::terrain::TerrainHeightfield* terrain) {
    metroplex::graphics::RoadRenderMesh mesh;
    const auto& definition = metroplex::ui::data_view_definition(
        metroplex::ui::DataMetric::RailRidership);
    for (const auto& service : network.services()) {
        if (service.route_edges.empty()) continue;
        const auto normalized = metroplex::ui::normalize_data_value(
            definition, service.ridership_per_hour);
        const auto sampled = metroplex::ui::sample_color_ramp(
            definition, normalized);
        const std::array color{sampled.red, sampled.green, sampled.blue,
            std::max(0.62F, sampled.alpha)};
        const auto part = service.stop_points.empty() ?
            metroplex::graphics::build_rail_service_preview_mesh(network,
                service.route_edges, service.stops, color, terrain) :
            metroplex::graphics::build_rail_service_preview_mesh(network,
                service.route_edges, service.stop_points, color, terrain);
        if (!append_rail_preview_mesh(mesh, part)) break;
    }
    for (auto& vertex : mesh.vertices)
        vertex.asset_material = metroplex::graphics::data_overlay_material_marker;
    return mesh;
}

metroplex::transport::RoadNetworkSource make_render_fixture(std::uint64_t count, bool curves) {
    using namespace metroplex::transport;
    RoadNetworkSource source;
    for (std::uint64_t index = 0; index <= count; ++index) source.add_node({index + 1U, {static_cast<double>(index), 0.0}, {}});
    for (std::uint64_t index = 0; index < count; ++index) {
        std::optional<RoadCubicBezier> curve;
        if (curves) curve = RoadCubicBezier{{static_cast<double>(index), 0.0}, {static_cast<double>(index) + 0.33, 0.2},
            {static_cast<double>(index) + 0.66, -0.2}, {static_cast<double>(index + 1U), 0.0}};
        source.add_segment({index + 1U, index + 1U, index + 2U, index % 5U == 0U ? RoadProfile::Arterial : RoadProfile::Local,
            RoadDirectionality::TwoWay, 128.0, 1.0, {}, RoadGrade::AtGrade, curve});
    }
    return source;
}

metroplex::transport::RoadNetworkSource make_road_catalog_showcase_fixture() {
    using namespace metroplex::transport;
    RoadNetworkSource source;
    RoadSourceNodeId next_node = 1U;
    RoadSegmentId next_segment = 1U;
    const auto add_node = [&](double x, double z) {
        const auto id = next_node++;
        if (!source.add_node({id, {x, z}, {}}))
            throw std::runtime_error("road catalog showcase node rejected");
        return id;
    };
    const auto add_segment = [&](RoadSourceNodeId from, RoadSourceNodeId to,
        RoadProfile profile, std::optional<RoadCubicBezier> curve = std::nullopt) {
        const auto definition = road_profile_definition(profile);
        RoadSourceSegment segment{next_segment++, from, to, profile,
            RoadDirectionality::TwoWay, definition.capacity,
            definition.free_flow_cost, {}};
        segment.curve = std::move(curve);
        if (!source.add_segment(std::move(segment)))
            throw std::runtime_error("road catalog showcase segment rejected");
    };
    const auto add_isolated = [&](RoadWorldPosition from, RoadWorldPosition to,
        RoadProfile profile, std::optional<RoadCubicBezier> curve = std::nullopt) {
        const auto first = add_node(from.x, from.y);
        const auto second = add_node(to.x, to.y);
        add_segment(first, second, profile, std::move(curve));
    };
    const auto add_spoke = [&](RoadSourceNodeId center, double x, double z,
        RoadProfile profile) {
        add_segment(center, add_node(x, z), profile);
    };

    // Four isolated swatches form a compact 2x2 hierarchy chart. Their real
    // built-in Corridor definitions expose lane count, median, shoulders,
    // sidewalks, curb faces and the applicable line-marking policy.
    add_isolated({-105.0, 52.0}, {-60.0, 52.0}, RoadProfile::Local);
    add_isolated({-50.0, 52.0}, {-5.0, 52.0}, RoadProfile::Collector);
    add_isolated({-105.0, 25.0}, {-60.0, 25.0}, RoadProfile::Arterial);
    add_isolated({-50.0, 25.0}, {-5.0, 25.0}, RoadProfile::HighCapacity);

    // Curve and dead-end specimens keep their degree-one caps visible. The
    // curved local street also exercises tangent-following curbs, paint and
    // the single reserved convex mirror position.
    add_isolated({15.0, 52.0}, {69.0, 52.0}, RoadProfile::Local,
        RoadCubicBezier{{15.0, 52.0}, {28.0, 28.0},
            {55.0, 28.0}, {69.0, 52.0}});
    add_isolated({79.0, 28.0}, {112.0, 28.0}, RoadProfile::Local);

    // Three independent junctions make topology readable without combining
    // their furniture: an all-collector T, cross and regular five-arm node.
    const auto t_center = add_node(-72.0, -40.0);
    add_spoke(t_center, -94.0, -40.0, RoadProfile::Collector);
    add_spoke(t_center, -50.0, -40.0, RoadProfile::Collector);
    add_spoke(t_center, -72.0, -18.0, RoadProfile::Collector);

    const auto cross_center = add_node(-12.0, -40.0);
    add_spoke(cross_center, -34.0, -40.0, RoadProfile::Collector);
    add_spoke(cross_center, 10.0, -40.0, RoadProfile::Collector);
    add_spoke(cross_center, -12.0, -18.0, RoadProfile::Collector);
    add_spoke(cross_center, -12.0, -62.0, RoadProfile::Collector);

    const auto multi_center = add_node(60.0, -40.0);
    constexpr std::array multi_angles{0.0, 1.2566370614359172,
        2.5132741228718345, 3.7699111843077517, 5.026548245743669};
    for (const auto angle : multi_angles) {
        add_spoke(multi_center, 60.0 + std::cos(angle) * 22.0,
            -40.0 + std::sin(angle) * 22.0, RoadProfile::Collector);
    }

    std::string error;
    if (!source.validate(&error))
        throw std::runtime_error("road catalog showcase invalid: " + error);
    return source;
}

constexpr std::uint32_t population_benchmark_city_side = 32U;
constexpr double population_benchmark_block_spacing = 12.0;

metroplex::transport::RoadNetworkSource make_population_benchmark_road_fixture() {
    using namespace metroplex::transport;
    RoadNetworkSource source;
    constexpr auto node_side = population_benchmark_city_side + 1U;
    std::array<std::array<RoadSourceNodeId, node_side>, node_side> nodes{};
    RoadSourceNodeId next_node = 1U;
    RoadSegmentId next_segment = 1U;
    for (std::uint32_t z = 0U; z < node_side; ++z) {
        for (std::uint32_t x = 0U; x < node_side; ++x) {
            const auto id = next_node++;
            nodes[z][x] = id;
            if (!source.add_node({id,
                    {static_cast<double>(x) * population_benchmark_block_spacing,
                     static_cast<double>(z) * population_benchmark_block_spacing}, {}})) {
                throw std::runtime_error("population benchmark road node rejected");
            }
        }
    }
    const auto add_segment = [&](RoadSourceNodeId from, RoadSourceNodeId to,
                                 RoadProfile profile) {
        const double capacity = profile == RoadProfile::Arterial ? 384.0 :
            profile == RoadProfile::Collector ? 224.0 : 128.0;
        const double cost = profile == RoadProfile::Arterial ? 0.95 :
            profile == RoadProfile::Collector ? 1.15 : 1.45;
        if (!source.add_segment({next_segment++, from, to, profile,
                RoadDirectionality::TwoWay, capacity, cost, {}})) {
            throw std::runtime_error("population benchmark road segment rejected");
        }
    };
    for (std::uint32_t z = 0U; z < node_side; ++z) {
        const auto profile = z % 16U == 0U ? RoadProfile::Arterial :
            z % 8U == 0U ? RoadProfile::Collector : RoadProfile::Local;
        for (std::uint32_t x = 0U; x < population_benchmark_city_side; ++x)
            add_segment(nodes[z][x], nodes[z][x + 1U], profile);
    }
    for (std::uint32_t x = 0U; x < node_side; ++x) {
        const auto profile = x % 16U == 0U ? RoadProfile::Arterial :
            x % 8U == 0U ? RoadProfile::Collector : RoadProfile::Local;
        for (std::uint32_t z = 0U; z < population_benchmark_city_side; ++z)
            add_segment(nodes[z][x], nodes[z + 1U][x], profile);
    }
    std::string error;
    if (!source.validate(&error))
        throw std::runtime_error("population benchmark road fixture invalid: " + error);
    return source;
}

metroplex::transport::RoadNetworkSource make_road_earthwork_showcase_fixture() {
    using namespace metroplex::transport;
    RoadNetworkSource source;
    if (!source.add_node({1U, {-42.0, 0.0}, {}}) ||
        !source.add_node({2U, {42.0, 0.0}, {}}))
        throw std::runtime_error("road earthwork showcase node rejected");
    RoadSourceSegment road{1U, 1U, 2U, RoadProfile::Local};
    road.elevation_mode = RoadElevationMode::Fixed;
    road.fixed_elevation = 0.0;
    if (!source.add_segment(road))
        throw std::runtime_error("road earthwork showcase segment rejected");
    return source;
}

void apply_road_earthwork_showcase_terrain(
    metroplex::terrain::TerrainHeightfield& terrain_heightfield) {
    using namespace metroplex::terrain;
    terrain_heightfield.update_residency(0.0, 0.0, 3U);
    TerrainBrush cut_bank{};
    cut_bank.operation = TerrainEditOperation::Slope;
    cut_bank.center_x = -44.0;
    cut_bank.center_z = 11.0;
    cut_bank.radius = 7.5;
    cut_bank.strength = 1.0;
    cut_bank.target_height = 3.0;
    cut_bank.end_x = 44.0;
    cut_bank.end_z = 11.0;
    cut_bank.end_height = 3.0;
    cut_bank.clamp_to_segment_ends = true;
    if (!apply_terrain_brush(terrain_heightfield, cut_bank).success)
        throw std::runtime_error("road earthwork showcase cut bank failed");
    auto fill_bank = cut_bank;
    fill_bank.center_z = -11.0;
    fill_bank.target_height = -2.4;
    fill_bank.end_z = -11.0;
    fill_bank.end_height = -2.4;
    if (!apply_terrain_brush(terrain_heightfield, fill_bank).success)
        throw std::runtime_error("road earthwork showcase fill bank failed");
}



}

bool append_benchmark_metadata(const std::filesystem::path& path, std::string_view metadata) {
    std::ofstream trailer(path, std::ios::binary | std::ios::app);
    if (!trailer) return false;
    trailer << "\nMETROPLEX_BENCHMARK_META:" << metadata << "\n";
    return static_cast<bool>(trailer);
}

std::string json_escape(std::string_view value) {
    std::string escaped;
    escaped.reserve(value.size());
    for (const char character : value) {
        switch (character) {
        case '\\': escaped += "\\\\"; break;
        case '"': escaped += "\\\""; break;
        case '\n': escaped += "\\n"; break;
        case '\r': escaped += "\\r"; break;
        case '\t': escaped += "\\t"; break;
        default:
            if (static_cast<unsigned char>(character) >= 0x20U) escaped += character;
            break;
        }
    }
    return escaped;
}

std::string corridor_asset_key(metroplex::corridor::CorridorAssetReference reference) {
    return std::format("{:016x}:{:016x}:{}", reference.asset_id.high, reference.asset_id.low, reference.revision);
}



