#include "engine/ui/money_format.h"
#include "engine/ui/advisor_news.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <numeric>
#include <sstream>
#include <utility>

namespace metroplex::ui {
namespace {

constexpr std::array utility_names{"Electricity", "Water", "Sewage", "Waste", "Telecommunications"};
constexpr std::array utility_keys{"utility.electricity", "utility.water", "utility.sewage", "utility.waste", "utility.telecommunications"};
constexpr std::array utility_metrics{DataMetric::PowerStress, DataMetric::WaterStress, DataMetric::SewageStress, DataMetric::WasteStress, DataMetric::TelecomStress};
constexpr std::array civic_names{"Fire", "Police", "Healthcare", "Education"};
constexpr std::array civic_keys{"civic.fire", "civic.police", "civic.healthcare", "civic.education"};
constexpr std::array civic_coverage_metrics{DataMetric::FireCoverage, DataMetric::PoliceCoverage, DataMetric::HealthcareCoverage, DataMetric::EducationCoverage};
constexpr std::array civic_capacity_metrics{DataMetric::FireCapacity, DataMetric::PoliceCapacity, DataMetric::HealthcareCapacity, DataMetric::EducationCapacity};

int severity_rank(NotificationSeverity value) noexcept { return static_cast<int>(value); }

AdvisorNavigationTarget data_target(DataMetric metric) {
    return {NavigationTargetKind::OpenDataView, {.data_view = metric}};
}
AdvisorNavigationTarget screen_target(NavigationTargetKind kind, UiScreen screen) {
    return {kind, {.screen = screen}};
}

void add(std::vector<AdvisorIssue>& out, std::string key, AdvisorCategory category, NotificationSeverity severity,
    std::string problem, std::vector<std::string> causes, std::string action, AdvisorNavigationTarget navigation, double score) {
    out.push_back({std::move(key), category, severity, std::move(problem), std::move(causes), std::move(action),
        std::move(navigation), {}, std::clamp(score, 0.0, 2.0)});
}

std::string join_causes(std::span<const std::string> causes) {
    std::string result;
    const auto count = std::min<std::size_t>(causes.size(), 3U);
    for (std::size_t index = 0; index < count; ++index) {
        if (!result.empty()) result += index + 1U == count ? "; and " : "; ";
        result += causes[index];
    }
    return result;
}

std::size_t severity_index(NotificationSeverity severity) noexcept {
    if (severity == NotificationSeverity::Critical) return 2U;
    if (severity == NotificationSeverity::Warning) return 1U;
    return 0U;
}

std::string headline_for(const AdvisorIssue& issue) {
    const auto select = [&](std::array<std::string_view, 3> copy) {
        return std::string{copy[severity_index(issue.severity)]};
    };
    if (issue.issue_key == "transport.road_congestion") return select({
        "Road congestion is increasing",
        "Road capacity is under pressure",
        "Severe road network overload"});
    if (issue.issue_key == "transport.commuting_burden") return select({
        "Commute times are increasing",
        "Commuting burden is high",
        "Commuting burden is critical"});
    if (issue.issue_key == "rail.capacity" ||
        issue.issue_key == "rail.unmet_demand") return select({
        "Rail capacity is nearing its limit",
        "Rail capacity is overloaded",
        "Rail demand greatly exceeds capacity"});
    if (issue.issue_key == "rail.frequency") return select({
        "Rail frequency is below demand",
        "Rail waiting times are excessive",
        "Rail service frequency is critically low"});
    if (issue.issue_key == "economy.labor_shortage") return select({
        "Employers face a labor shortage",
        "Labor shortage is constraining businesses",
        "Severe labor shortage is disrupting the economy"});
    if (issue.issue_key == "finance.operating_deficit" ||
        issue.issue_key == "finance.fiscal_distress") return select({
        "Operating costs exceed revenue",
        "The city is under severe fiscal pressure",
        "The city is in a fiscal emergency"});
    if (issue.issue_key.starts_with("utility.electricity.")) return select({
        "Electricity supply is below demand",
        "Power shortages are affecting the city",
        "Critical power failure"});
    if (issue.issue_key.starts_with("utility.sewage.")) return select({
        "Sewage capacity is below demand",
        "Sewage service is severely constrained",
        "Critical sewage service failure"});
    if (issue.issue_key.starts_with("utility.waste.")) return select({
        "Waste collection is below demand",
        "Waste processing capacity is overloaded",
        "Critical waste service failure"});
    if (issue.issue_key.starts_with("civic.healthcare.")) return select({
        "Healthcare capacity is under pressure",
        "Healthcare demand exceeds capacity",
        "Critical healthcare capacity shortage"});
    if (issue.issue_key.starts_with("civic.education.")) return select({
        "Education capacity is under pressure",
        "Education demand exceeds capacity",
        "Critical education capacity shortage"});
    return issue.problem;
}

std::string body_for(const AdvisorIssue& issue) {
    auto body = join_causes(issue.causes);
    if (body.empty()) body = issue.problem;
    if (!body.empty() && body.back() != '.') body += '.';
    return body + " Recommended action: " + issue.recommended_action;
}

NotificationCategory notification_category(AdvisorCategory category) noexcept {
    switch (category) {
    case AdvisorCategory::Finance: return NotificationCategory::Finance;
    case AdvisorCategory::Transportation: return NotificationCategory::Traffic;
    case AdvisorCategory::Utilities: return NotificationCategory::Utilities;
    case AdvisorCategory::CivicServices: return NotificationCategory::General;
    case AdvisorCategory::Economy: return NotificationCategory::Employment;
    case AdvisorCategory::RailLogistics: return NotificationCategory::Rail;
    case AdvisorCategory::CityPlanning: return NotificationCategory::Development;
    }
    return NotificationCategory::General;
}

NotificationSeverity ratio_severity(double value, double warning, double critical, bool low_is_bad = false) noexcept {
    if (low_is_bad) return value < critical ? NotificationSeverity::Critical : value < warning ? NotificationSeverity::Warning : NotificationSeverity::Notice;
    return value > critical ? NotificationSeverity::Critical : value > warning ? NotificationSeverity::Warning : NotificationSeverity::Notice;
}

std::uint8_t high_stage(double value, double strained, double severe,
    double collapse) noexcept {
    return value >= collapse ? 3U : value >= severe ? 2U :
        value >= strained ? 1U : 0U;
}

std::uint8_t low_stage(double value, double strained, double severe,
    double collapse) noexcept {
    return value <= collapse ? 3U : value <= severe ? 2U :
        value <= strained ? 1U : 0U;
}

NotificationSeverity stage_severity(std::uint8_t level) noexcept {
    return level >= 3U ? NotificationSeverity::Critical :
        level >= 2U ? NotificationSeverity::Warning :
        level >= 1U ? NotificationSeverity::Notice : NotificationSeverity::Info;
}

std::string percent(double value, int precision = 0) {
    std::ostringstream stream;
    stream << std::fixed << std::setprecision(precision) << value * 100.0 << '%';
    return stream.str();
}

} // namespace

std::vector<AdvisorIssue> diagnose_advisor_issues(const AdvisorInputs& in) {
    std::vector<AdvisorIssue> out;
    for (std::size_t index = 0; index < in.utility_service.size(); ++index) {
        if (!in.utility_has_demand[index]) continue;
        const bool disconnected = in.utility_disconnected_by_kind[index] > 0U;
        if (disconnected || in.utility_service[index] < 0.85) {
            add(out, utility_keys[index] + std::string{
                    disconnected ? ".disconnected" : ".shortage"},
                AdvisorCategory::Utilities,
                disconnected ?
                    (in.utility_service[index] < 0.55 ?
                        NotificationSeverity::Critical :
                        NotificationSeverity::Warning) :
                    ratio_severity(in.utility_service[index], 0.85, 0.55, true),
                std::string{utility_names[index]} +
                    (disconnected ? " network is disconnected" : " capacity is insufficient"),
                {disconnected ?
                    std::to_string(in.utility_disconnected_by_kind[index]) +
                        " demand area(s) cannot reach the network" :
                    "Connected supply capacity is below demand",
                 "Service ratio is " + std::to_string(static_cast<int>(
                    std::llround(in.utility_service[index] * 100.0))) + "%"},
                disconnected ? "Connect the isolated area to the utility network" :
                    "Add capacity reachable from the stressed network",
                data_target(utility_metrics[index]), 1.0 - in.utility_service[index]);
        }
        if (in.utility_reliability[index] < 0.80) add(out, utility_keys[index] + std::string{".reliability"}, AdvisorCategory::Utilities,
            ratio_severity(in.utility_reliability[index], 0.80, 0.50, true), std::string{utility_names[index]} + " reliability is low",
            {"Network reliability is below the viable threshold"}, "Inspect disconnected components and redundant capacity",
            data_target(utility_metrics[index]), 1.0 - in.utility_reliability[index]);
    }
    const auto diagnosed_disconnections = std::accumulate(
        in.utility_disconnected_by_kind.begin(), in.utility_disconnected_by_kind.end(),
        std::size_t{0});
    if (in.utility_disconnected_areas > diagnosed_disconnections) add(out, "utility.disconnected", AdvisorCategory::Utilities, NotificationSeverity::Warning,
        "Utility service is disconnected", {std::to_string(in.utility_disconnected_areas) + " area(s) cannot reach a utility network"},
        "Inspect utility coverage and connect isolated areas", data_target(DataMetric::PowerCoverage), 0.5 + 0.1 * static_cast<double>(in.utility_disconnected_areas));
    if (in.external_utility_import_enabled) {
        std::vector<std::string> causes{
            "The regional starter contract costs " +
                std::to_string(static_cast<std::uint64_t>(std::llround(
                    std::max(0.0, in.external_utility_import_monthly_cost)))) +
                " per city month"};
        if (in.owned_core_utility_facilities > 0U)
            causes.push_back(std::to_string(in.owned_core_utility_facilities) +
                " owned power, water, or sewage facility(s) are placed alongside it");
        add(out, "utility.external_supply", AdvisorCategory::Utilities,
            NotificationSeverity::Notice, "External utility supply is active",
            std::move(causes),
            in.owned_core_utility_facilities == 0U ?
                "Build connected power, water, and sewage capacity before ending the contract" :
                "Verify local capacity and connectivity, then disable the contract to remove its fee",
            screen_target(NavigationTargetKind::OpenFinance, UiScreen::Finance), 0.20);
    }

    // Growth blockers are ordered by prerequisites. This makes the first-city
    // advice actionable instead of reporting generic weak demand while the
    // actual gate is a missing gateway or a home that is still being built.
    if (!in.external_connection) {
        add(out, "growth.external_connection", AdvisorCategory::CityPlanning,
            NotificationSeverity::Warning, "New residents cannot reach the city",
            {"There is no active connection to the regional market"},
            "Build a road to activate the starter external connection",
            data_target(DataMetric::Accessibility), 1.0);
    } else if (in.available_housing_capacity <= 0.0 &&
        in.housing_under_construction > 0U) {
        add(out, "growth.housing_construction", AdvisorCategory::CityPlanning,
            NotificationSeverity::Notice, "Homes are still under construction",
            {std::to_string(in.housing_under_construction) +
                " residential project(s) are not ready for occupancy",
             "Migration can begin when completed homes have spare capacity"},
            "Let construction finish, then check housing vacancy",
            data_target(DataMetric::DevelopmentPressure), 0.25);
    } else if (in.available_housing_capacity <= 0.0 &&
        (in.blocked_in_migration > 0.0 || in.desired_in_migration > 0.0)) {
        add(out, "growth.housing_shortage", AdvisorCategory::CityPlanning,
            NotificationSeverity::Warning, "New residents need completed housing",
            {"There is no completed vacant housing capacity",
             std::to_string(static_cast<std::uint64_t>(std::llround(
                std::max(0.0, in.blocked_in_migration)))) +
                " prospective resident(s) were blocked in the latest update"},
            "Zone serviced residential land and allow construction to complete",
            data_target(DataMetric::Vacancy),
            in.completed_housing_capacity <= 0.0 ? 1.0 : 0.7);
    }

    if (in.population > 0U && in.residential_air_exposure > 0.35) {
        add(out, "environment.air_exposure", AdvisorCategory::CityPlanning,
            ratio_severity(in.residential_air_exposure, 0.35, 0.65),
            "Residents are exposed to air pollution",
            {"Residential air-pollution exposure is " +
                percent(in.residential_air_exposure),
             "Pollution falls gradually with distance downwind from its source",
             "Exposure is recalculated within 100 simulation ticks after sources change"},
            "Inspect air pollution and separate homes from emitters to the east",
            data_target(DataMetric::AirPollution), in.residential_air_exposure);
    }
    if (in.population > 0U && in.residential_noise_exposure > 0.35) {
        add(out, "environment.noise_exposure", AdvisorCategory::CityPlanning,
            ratio_severity(in.residential_noise_exposure, 0.35, 0.65),
            "Residents are exposed to excessive noise",
            {"Residential noise exposure is " +
                percent(in.residential_noise_exposure),
             "Noise falls with distance from roads, rail, and noisy facilities",
             "Exposure is recalculated within 100 simulation ticks after sources change"},
            "Inspect noise and add distance between homes and the source",
            data_target(DataMetric::NoisePollution), in.residential_noise_exposure);
    }
    if (in.population > 0U && in.drinking_water_quality < 0.85) {
        add(out, "environment.drinking_water", AdvisorCategory::Utilities,
            ratio_severity(in.drinking_water_quality, 0.85, 0.55, true),
            "Drinking-water quality is poor",
            {"Delivered drinking-water quality is " +
                percent(in.drinking_water_quality),
             in.water_pollution_detail.empty()?"Surface pollution follows the terrain toward downstream intakes":in.water_pollution_detail,
             "Quality updates after the environment refresh and next utility solve"},
            "Inspect water pollution, move intake upstream, or remove the source",
            data_target(DataMetric::WaterPollution), 1.0 - in.drinking_water_quality);
    }

    if (in.maximum_road_volume_capacity > 0.90) add(out, "transport.road_congestion", AdvisorCategory::Transportation,
        ratio_severity(in.maximum_road_volume_capacity, 0.90, 1.10), in.maximum_road_volume_capacity > 1.10 ? "Severe road capacity overload" : "Road congestion is rising",
        {"The busiest corridor is operating at " + std::to_string(static_cast<int>(std::llround(in.maximum_road_volume_capacity * 100.0))) + "% of practical capacity"},
        "Inspect the congestion view and provide an alternate route", data_target(DataMetric::Congestion), in.maximum_road_volume_capacity - 0.75);
    if (in.accessibility < 0.65) add(out, "transport.accessibility", AdvisorCategory::Transportation,
        ratio_severity(in.accessibility, 0.65, 0.40, true), "Accessibility has degraded", {"Residents and businesses cannot reach enough destinations"},
        "Inspect accessibility gaps and network connectivity", data_target(DataMetric::Accessibility), 1.0 - in.accessibility);
    if (in.commuting_burden > 0.65) add(out, "transport.commuting_burden", AdvisorCategory::Transportation,
        ratio_severity(in.commuting_burden, 0.65, 0.85), "Commuting burden is excessive", {"Travel time and network delay are reducing effective access"},
        "Review major origin-destination corridors", data_target(DataMetric::TrafficVolume), in.commuting_burden);

    if (in.overloaded_rail_services > 0U || in.overloaded_rail_stations > 0U) add(out, "rail.capacity", AdvisorCategory::RailLogistics, NotificationSeverity::Critical,
        "Rail capacity is overloaded", {std::to_string(in.overloaded_rail_services) + " service(s) overloaded", std::to_string(in.overloaded_rail_stations) + " station(s) overloaded"},
        "Open Rail Services and add trainsets or station capacity", screen_target(NavigationTargetKind::OpenRail, UiScreen::RailServices),
        0.6 + 0.1 * static_cast<double>(in.overloaded_rail_services + in.overloaded_rail_stations));
    if (in.rail_frequency_adequacy < 0.65) add(out, "rail.frequency", AdvisorCategory::RailLogistics, NotificationSeverity::Warning,
        "Rail frequency is insufficient", {"Scheduled frequency is below passenger demand"}, "Assign trainsets and review service patterns",
        screen_target(NavigationTargetKind::OpenRail, UiScreen::RailServices), 1.0 - in.rail_frequency_adequacy);
    if (in.rail_unmet_demand > 0.10) add(out, "rail.unmet_demand", AdvisorCategory::RailLogistics,
        ratio_severity(in.rail_unmet_demand, 0.10, 0.30), "Rail demand is unmet", {"Passenger demand exceeds available service capacity"},
        "Inspect ridership and increase service capacity", data_target(DataMetric::RailRidership), in.rail_unmet_demand);
    if (in.disconnected_rail_assets > 0U) add(out, "rail.disconnected", AdvisorCategory::RailLogistics, NotificationSeverity::Warning,
        "Rail assets are disconnected", {std::to_string(in.disconnected_rail_assets) + " station, depot, or service connection(s) are incomplete"},
        "Open Rail Services and connect the affected assets", screen_target(NavigationTargetKind::OpenRail, UiScreen::RailServices), 0.6);

    if (in.business_cycle_phase >= 0 && in.business_cycle_phase < 5) {
        constexpr std::array names{"Economic expansion", "Economic peak", "Economic contraction", "Economic trough", "Economic recovery"};
        constexpr std::array advice{
            "Match construction to occupied demand and retain a fiscal reserve",
            "Check vacancies and borrowing exposure before expanding capacity",
            "Review household income, employment and essential service access",
            "Prioritize maintenance and affordable services while demand stabilizes",
            "Restore investment gradually as employment and occupancy recover"};
        const auto phase = static_cast<std::size_t>(in.business_cycle_phase);
        add(out, "economy.cycle." + std::to_string(phase), AdvisorCategory::Economy,
            NotificationSeverity::Info, names[phase],
            {"Based on measured production growth, demand and delayed investment"},
            advice[phase], {NavigationTargetKind::OpenStatistics, {}}, 0.1);
    }
    if (in.unemployment > 0.12) {
        std::vector<std::string> causes{"Job growth is below the available workforce"};
        if (*std::max_element(in.tax_burden.begin(), in.tax_burden.end()) > 0.35)
            causes.push_back("Property tax burden is suppressing business or household demand");
        if (in.maximum_road_volume_capacity > 0.90)
            causes.push_back("Congestion is reducing access to available jobs");
        add(out, "economy.unemployment", AdvisorCategory::Economy,
            ratio_severity(in.unemployment, 0.12, 0.22), "Unemployment is high", std::move(causes),
            "Review job capacity, tax burden, and commuting access", data_target(DataMetric::Unemployment), in.unemployment);
    }
    if (in.labor_shortage > 0.12) add(out, "economy.labor_shortage", AdvisorCategory::Economy,
        ratio_severity(in.labor_shortage, 0.12, 0.25), "Employers face a labor shortage", {"Available workers do not meet job demand"},
        "Inspect employment access, housing, and education", data_target(DataMetric::Employment), in.labor_shortage);
    if (in.industrial_strength < 0.45) add(out, "economy.industrial_weakness", AdvisorCategory::Economy, NotificationSeverity::Warning,
        "Industrial activity is weak", {"Industrial output is below a viable level"}, "Inspect industrial demand, freight access, and utilities",
        data_target(DataMetric::IndustrialActivity), 1.0 - in.industrial_strength);
    if (in.commercial_strength < 0.45) add(out, "economy.commercial_weakness", AdvisorCategory::Economy, NotificationSeverity::Warning,
        "Commercial activity is weak", {"Commercial demand and customer access are low"}, "Inspect commercial demand and accessibility",
        data_target(DataMetric::CommercialActivity), 1.0 - in.commercial_strength);
    if (in.office_strength < 0.45 && in.office_demand > 0.45) add(out, "economy.office_weakness", AdvisorCategory::Economy, NotificationSeverity::Warning,
        "Office activity is weak", {"High-skill service demand is not becoming viable office employment", "Access, utilities, land cost or taxation may be limiting offices"},
        "Inspect office demand, transit access, utilities, and the office tax rate", data_target(DataMetric::Employment), 1.0 - in.office_strength);
    if (in.office_demand > 0.70 && in.office_vacancy > 0.45) add(out, "economy.office_vacancy", AdvisorCategory::Economy, NotificationSeverity::Warning,
        "Office capacity is underused", {"Office demand exists, but a large share of office floor space is vacant"},
        "Improve access and education compatibility before zoning more offices", data_target(DataMetric::Vacancy), in.office_vacancy);
    constexpr std::array tax_use_keys{"residential", "commercial", "industrial", "office"};
    constexpr std::array tax_use_names{"Residential", "Commercial", "Industrial", "Office"};
    for (std::size_t index = 0U; index < in.tax_burden.size(); ++index) {
        if (in.tax_burden[index] <= 0.45) continue;
        add(out, std::string{"economy."} + tax_use_keys[index] + ".tax_burden",
            AdvisorCategory::Finance, ratio_severity(in.tax_burden[index], 0.45, 0.70),
            std::string{tax_use_names[index]} + " taxation is constraining growth",
            {std::string{tax_use_names[index]} + " tax burden is reducing occupancy, demand, or expansion"},
            "Open Finance and review the property tax rate",
            screen_target(NavigationTargetKind::OpenFinance, UiScreen::Finance), in.tax_burden[index]);
    }
    if (in.logistics_constraint > 0.15) add(out, "freight.logistics_constraint", AdvisorCategory::RailLogistics,
        ratio_severity(in.logistics_constraint, 0.15, 0.35), "Logistics capacity is constraining the economy", {"Freight demand exceeds reachable network capacity"},
        "Inspect freight bottlenecks and gateway access", data_target(DataMetric::FreightBottleneck), in.logistics_constraint);
    if (in.vacancy > 0.18) add(out, "economy.vacancy", AdvisorCategory::Economy,
        ratio_severity(in.vacancy, 0.18, 0.30), "Vacancy is excessive", {"Developed capacity is growing faster than occupancy"},
        "Review demand, accessibility, and new zoning", data_target(DataMetric::Vacancy), in.vacancy);

    constexpr std::array development_names{"Residential", "Commercial", "Industrial", "Office"};
    constexpr std::array development_keys{"development.residential_blocked", "development.commercial_blocked", "development.industrial_blocked", "development.office_blocked"};
    for (std::size_t index = 0; index < in.development_blocked.size(); ++index) if (in.development_blocked[index] > 0.60) {
        std::vector<std::string> causes{"Development pressure exists, but viable projects are failing"};
        if (in.development_infrastructure_shortage > 0.25) causes.push_back("Infrastructure service is below the viable threshold");
        if (index == 2U && in.industrial_freight_constraint > 0.20) causes.push_back("Freight accessibility is restricting industrial sites");
        if (index == 3U && in.office_tax_burden > 0.35) causes.push_back("Office taxation is reducing site viability");
        add(out, development_keys[index], AdvisorCategory::CityPlanning, ratio_severity(in.development_blocked[index], 0.60, 0.85),
            std::string{development_names[index]} + " development has stalled", std::move(causes),
            index == 2U ? "Inspect freight congestion, zoning, and utility coverage" : index == 3U ? "Inspect transit access, education outcomes, zoning, and office taxation" : "Inspect zoning, land value, and infrastructure coverage",
            data_target(DataMetric::DevelopmentPressure), in.development_blocked[index]);
    }
    if (in.zoning_mismatch > 0.25) add(out, "development.zoning_mismatch", AdvisorCategory::CityPlanning, NotificationSeverity::Warning,
        "Zoning does not match current demand", {"Available zoning differs from viable development demand"}, "Review zoning distribution and accessibility",
        data_target(DataMetric::DevelopmentPressure), in.zoning_mismatch);
    if (in.development_infrastructure_shortage > 0.25) add(out, "development.infrastructure_shortage", AdvisorCategory::CityPlanning, NotificationSeverity::Warning,
        "Infrastructure shortage is blocking development", {"Otherwise viable sites lack sufficient service"}, "Inspect utility and transport coverage in blocked districts",
        data_target(DataMetric::DevelopmentPressure), in.development_infrastructure_shortage);
    if (in.industrial_freight_constraint > 0.20) add(out, "development.freight_constraint", AdvisorCategory::RailLogistics, NotificationSeverity::Warning,
        "Freight access is blocking industrial development", {"Industrial sites cannot move enough goods"}, "Inspect freight congestion and gateway access",
        data_target(DataMetric::FreightBottleneck), in.industrial_freight_constraint);

    // An empty city has no residents to cover. Reporting every civic service as
    // critical before the first home exists hides the actual growth blocker.
    for (std::size_t index = 0; in.population > 0U && in.civic_unlocked &&
        index < in.civic_coverage.size(); ++index) {
        if (!in.civic_has_demand[index]) continue;
        if (in.civic_coverage[index] < 0.75) add(out, civic_keys[index] + std::string{".coverage"}, AdvisorCategory::CivicServices,
            ratio_severity(in.civic_coverage[index], 0.75, 0.45, true), std::string{civic_names[index]} + " coverage is insufficient",
            {"Some residents are outside effective service coverage"}, "Inspect coverage and place a reachable facility",
            data_target(civic_coverage_metrics[index]), 1.0 - in.civic_coverage[index]);
        else if (in.civic_capacity[index] < 0.75) add(out, civic_keys[index] + std::string{".capacity"}, AdvisorCategory::CivicServices,
            ratio_severity(in.civic_capacity[index], 0.75, 0.45, true), std::string{civic_names[index]} + " capacity is insufficient",
            {"Coverage exists, but reachable facilities cannot serve current demand"}, "Inspect capacity and expand or fund existing facilities",
            data_target(civic_capacity_metrics[index]), 1.0 - in.civic_capacity[index]);
    }

    if (in.population > 0U && in.public_safety_outcome < 0.68) add(out,
        "civic.public_safety.outcome", AdvisorCategory::CivicServices,
        ratio_severity(in.public_safety_outcome, 0.68, 0.48, true),
        "Public safety outcomes are deteriorating",
        {"Public safety is " + percent(in.public_safety_outcome),
         "Effective fire/police budgets are " + percent(in.effective_civic_funding[0]) + " / " +
            percent(in.effective_civic_funding[1])},
        "Review the policy outcome graph, fire coverage, and police coverage",
        screen_target(NavigationTargetKind::OpenStatistics, UiScreen::Statistics),
        1.0 - in.public_safety_outcome);
    if (in.population > 0U && in.health_outcome < 0.65) add(out,
        "civic.health.outcome", AdvisorCategory::CivicServices,
        ratio_severity(in.health_outcome, 0.65, 0.45, true),
        "Population health is deteriorating",
        {"Health outcome is " + percent(in.health_outcome),
         "Effective healthcare budget is " + percent(in.effective_civic_funding[2])},
        "Review healthcare capacity, utilities, and the policy outcome graph",
        screen_target(NavigationTargetKind::OpenStatistics, UiScreen::Statistics),
        1.0 - in.health_outcome);
    if (in.population > 0U && in.human_capital_outcome < 0.55) add(out,
        "civic.education.outcome", AdvisorCategory::CivicServices,
        ratio_severity(in.human_capital_outcome, 0.55, 0.38, true),
        "Human capital is deteriorating",
        {"Human capital is " + percent(in.human_capital_outcome),
         "Effective education budget is " + percent(in.effective_civic_funding[3])},
        "Review education capacity and compare the policy outcome history",
        screen_target(NavigationTargetKind::OpenStatistics, UiScreen::Statistics),
        1.0 - in.human_capital_outcome);

    constexpr std::array funding_keys{"fire", "police", "healthcare", "education"};
    constexpr std::array funding_names{"Fire", "Police", "Healthcare", "Education"};
    for (std::size_t index = 0U; index < in.effective_civic_funding.size(); ++index) {
        if (in.population == 0U || in.effective_civic_funding[index] >= 0.75) continue;
        std::vector<std::string> causes{
            std::string{funding_names[index]} + " effective funding is below 75%"};
        if (std::abs(in.target_civic_funding[index] - in.effective_civic_funding[index]) > 0.01)
            causes.push_back("A recent budget decision is still phasing into service capacity");
        add(out, std::string{"finance."} + funding_keys[index] + ".underfunded",
            AdvisorCategory::Finance,
            ratio_severity(in.effective_civic_funding[index], 0.75, 0.45, true),
            std::string{funding_names[index]} + " service is underfunded", std::move(causes),
            "Open Finance and review the public-service budget",
            screen_target(NavigationTargetKind::OpenFinance, UiScreen::Finance),
            1.0 - in.effective_civic_funding[index] / 0.75);
    }
    if (in.policy_transition_active) {
        constexpr std::array tax_names{"Residential tax", "Commercial tax", "Industrial tax", "Office tax"};
        constexpr std::array budget_names{"Fire budget", "Police budget", "Healthcare budget", "Education budget"};
        double largest_gap = -1.0;
        std::string transition_detail;
        for (std::size_t index = 0U; index < in.target_tax_rates.size(); ++index) {
            const auto gap = std::abs(in.target_tax_rates[index] - in.effective_tax_rates[index]);
            if (gap > largest_gap) {
                largest_gap = gap;
                transition_detail = std::string{tax_names[index]} + ": target " +
                    percent(in.target_tax_rates[index], 1) + ", effective " +
                    percent(in.effective_tax_rates[index], 1);
            }
        }
        for (std::size_t index = 0U; index < in.target_civic_funding.size(); ++index) {
            const auto gap = std::abs(in.target_civic_funding[index] - in.effective_civic_funding[index]);
            if (gap > largest_gap) {
                largest_gap = gap;
                transition_detail = std::string{budget_names[index]} + ": target " +
                    percent(in.target_civic_funding[index], 1) + ", effective " +
                    percent(in.effective_civic_funding[index], 1);
            }
        }
        add(out, "finance.policy_transition", AdvisorCategory::Finance, NotificationSeverity::Notice,
            "Recent policy changes are still phasing in",
            {transition_detail, "Next 50% phase step in " +
                std::to_string(in.policy_ticks_until_next_step) + " simulation ticks"},
            "Use the graph annotations and effective values before changing policy again",
            screen_target(NavigationTargetKind::OpenStatistics, UiScreen::Statistics), 0.25);
    }

    if (in.operating_balance < 0.0 && in.population > 0U &&
        in.civic_utilization[0] < 0.35 && in.effective_civic_funding[0] > 0.30) {
        add(out, "finance.fire.low_utilization", AdvisorCategory::Finance,
            NotificationSeverity::Notice,
            "Fire service has substantial unused funded capacity",
            {"Only " + percent(in.civic_utilization[0]) +
                " of accessible Fire capacity is serving current demand",
             "The operating budget is in deficit"},
            "The operating budget is in deficit, while current demand uses less than 35% of accessible Fire capacity.",
            screen_target(NavigationTargetKind::OpenFinance, UiScreen::Finance),
            1.0 - in.civic_utilization[0]);
    }
    if (in.operating_balance < 0.0) add(out, "finance.operating_deficit", AdvisorCategory::Finance,
        in.operating_balance < -1000.0 ? NotificationSeverity::Critical : NotificationSeverity::Warning, "The operating budget is in deficit",
        {"Recurring expenditure exceeds recurring revenue"}, "Open Finance and review taxes and service budgets",
        screen_target(NavigationTargetKind::OpenFinance, UiScreen::Finance), std::min(2.0, -in.operating_balance / 1000.0));
    if (in.cash < 0.0) add(out, "finance.low_cash", AdvisorCategory::Finance, NotificationSeverity::Critical, "Cash reserves are depleted",
        {"Current obligations exceed available cash"}, "Pause capital construction and open Finance",
        screen_target(NavigationTargetKind::OpenFinance, UiScreen::Finance), 1.0 + std::min(1.0, -in.cash / 10000.0));
    else if (in.reserve_ratio_available && in.reserve_ratio < 0.20) add(out, "finance.reserve_depletion", AdvisorCategory::Finance, NotificationSeverity::Warning, "Financial reserves are low",
        {"Available cash covers too little of expected expenditure"}, "Build reserves and defer nonessential capital work",
        screen_target(NavigationTargetKind::OpenFinance, UiScreen::Finance), 1.0 - in.reserve_ratio);
    if (in.debt_ratio > 0.75) add(out, "finance.high_debt", AdvisorCategory::Finance,
        ratio_severity(in.debt_ratio, 0.75, 1.0), "Municipal debt is high", {"Outstanding debt is large relative to the revenue base"},
        "Open Finance and review borrowing and repayment", screen_target(NavigationTargetKind::OpenFinance, UiScreen::Finance), in.debt_ratio);
    if (in.debt_service_stress > 0.65) add(out, "finance.debt_service", AdvisorCategory::Finance,
        ratio_severity(in.debt_service_stress, 0.65, 0.85), "Debt service is stressing the budget", {"Debt payments are crowding out operating services"},
        "Review refinancing, expenditure, and new borrowing", screen_target(NavigationTargetKind::OpenFinance, UiScreen::Finance), in.debt_service_stress);
    if (in.fiscal_stress > 0.65) add(out, "finance.fiscal_distress", AdvisorCategory::Finance,
        ratio_severity(in.fiscal_stress, 0.65, 0.85), "Fiscal distress is progressing", {"Cash, debt service, and operating results have crossed the distress threshold"},
        "Open Finance and stabilize the operating balance", screen_target(NavigationTargetKind::OpenFinance, UiScreen::Finance), in.fiscal_stress);

    return out;
}

std::vector<NotificationSignal> notification_signals(std::span<const AdvisorMessage> messages) {
    std::vector<NotificationSignal> result;
    result.reserve(messages.size());
    for (const auto& message : messages) result.push_back({message.issue_key, notification_category(message.category), message.severity,
        message.headline, message.cause, message.recommended_action, message.navigation_target.destination, true});
    return result;
}

AdvisorSnapshot AdvisorSystem::evaluate(std::uint64_t tick, const AdvisorInputs& inputs) {
    const auto issues = diagnose_advisor_issues(inputs);
    std::unordered_set<std::string> observed;
    observed.reserve(issues.size());
    for (const auto& issue : issues) {
        observed.insert(issue.issue_key);
        auto [iterator, inserted] = states_.try_emplace(issue.issue_key);
        auto& state = iterator->second;
        if (!inserted && !state.active && tick >= state.resolved_tick && tick - state.resolved_tick < cooldown_ticks_) continue;
        if (inserted || !state.active) {
            state = {};
            state.active = true;
            state.smoothed_score = issue.score;
            state.message.id = next_id_++;
            state.message.created_tick = tick;
            state.message.trend = AdvisorTrend::Unknown;
        } else {
            const double next = state.smoothed_score * 0.75 + issue.score * 0.25;
            const double delta = next - state.smoothed_score;
            state.message.trend = delta > 0.015 ? AdvisorTrend::Worsening : delta < -0.015 ? AdvisorTrend::Improving : AdvisorTrend::Stable;
            state.smoothed_score = next;
        }
        state.missing_evaluations = 0;
        auto& message = state.message;
        message.category = issue.category;
        message.severity = issue.severity;
        message.issue_key = issue.issue_key;
        message.headline = headline_for(issue);
        message.body = body_for(issue);
        message.cause = join_causes(issue.causes);
        message.recommended_action = issue.recommended_action;
        message.navigation_target = issue.navigation_target;
        message.related_entity = issue.related_entity;
        message.updated_tick = tick;
        message.facts = inputs.facts;
    }
    constexpr std::uint8_t resolution_grace_evaluations = 2U;
    for (auto& [key, state] : states_) if (state.active && !observed.contains(key)) {
        if (++state.missing_evaluations < resolution_grace_evaluations) continue;
        state.active = false; state.resolved_tick = tick; state.missing_evaluations = 0;
    }
    snapshot_.tick = tick;
    snapshot_.messages.clear();
    for (const auto& [key, state] : states_) {
        (void)key;
        if (state.active) snapshot_.messages.push_back(state.message);
    }
    std::stable_sort(snapshot_.messages.begin(), snapshot_.messages.end(), [](const auto& left, const auto& right) {
        if (severity_rank(left.severity) != severity_rank(right.severity)) return severity_rank(left.severity) > severity_rank(right.severity);
        return left.issue_key < right.issue_key;
    });
    return snapshot_;
}

NewsFeed::NewsFeed(std::size_t history_limit, std::uint64_t lifetime_ticks)
    : history_limit_(std::max<std::size_t>(1U, history_limit)), lifetime_ticks_(std::max<std::uint64_t>(1U, lifetime_ticks)) {
    history_.reserve(history_limit_);
}

void NewsFeed::publish(std::uint64_t tick, NewsCategory category, NotificationSeverity importance,
    std::string key, std::string headline, std::string summary) {
    history_.push_back({next_id_++, category, std::move(headline), std::move(summary), importance, std::move(key), {}, tick, tick + lifetime_ticks_});
    history_.back().facts = current_facts_;
    if (history_.size() > history_limit_) history_.erase(history_.begin(), history_.begin() + static_cast<std::ptrdiff_t>(history_.size() - history_limit_));
}

void NewsFeed::threshold(std::uint64_t tick, std::string key, double previous, double current, double value,
    NewsCategory category, std::string headline, std::string summary) {
    if (previous < value && current >= value && one_shot_keys_.insert(key).second)
        publish(tick, category, NotificationSeverity::Notice, std::move(key), std::move(headline), std::move(summary));
}

NewsSnapshot NewsFeed::evaluate(std::uint64_t tick, const NewsInputs& inputs) {
    current_facts_ = inputs.facts;
    const auto fact = [&](std::string key,double value) {
        if(std::isfinite(value) && std::none_of(current_facts_.begin(),current_facts_.end(),[&](const auto& f){return f.first==key;}))
            current_facts_.emplace_back(std::move(key),value);
    };
    fact("population",static_cast<double>(inputs.population)); fact("employed",inputs.employment);
    fact("industrial",inputs.industrial_activity); fact("commercial",inputs.commercial_activity);
    fact("roadVC",inputs.maximum_road_volume_capacity); fact("railServices",static_cast<double>(inputs.rail_service_count));
    fact("railTrips",inputs.rail_ridership); fact("railUnmet",inputs.rail_unmet_demand);
    fact("utilityService",inputs.minimum_utility_service); fact("fiscalStress",inputs.fiscal_stress);
    fact("development",inputs.development_activity); fact("vacancy",inputs.vacancy);
    fact("commute",inputs.commuting_burden); fact("healthcare",inputs.healthcare_capacity); fact("education",inputs.education_capacity);
    if (inputs.business_cycle_phase >= 0 && inputs.business_cycle_phase < 5) {
        fact("businessCyclePhase", static_cast<double>(inputs.business_cycle_phase));
        fact("grossProductGrowth", inputs.gross_product_growth);
        if (!initialized_ || inputs.business_cycle_phase != previous_.business_cycle_phase) {
            constexpr std::array names{"Expansion", "Peak", "Contraction", "Trough", "Recovery"};
            constexpr std::array names_ja{"拡大", "過熱", "後退", "底入れ", "回復"};
            const auto phase = static_cast<std::size_t>(inputs.business_cycle_phase);
            std::ostringstream growth;
            growth << std::fixed << std::setprecision(1) << inputs.gross_product_growth * 100.0;
            publish_report(tick, "economy.cycle", NewsCategory::Economy,
                std::string{"Business cycle: "} + names[phase],
                "Measured production growth is " + growth.str() + "%. Review industry employment, vacancies and construction before changing policy.",
                std::string{"都市の景況: "} + names_ja[phase],
                "生産の成長率は " + growth.str() + "% です。業種別雇用・空室・建設需要を確認して政策を判断してください。");
        }
    }
    if(inputs.journal_enabled) {
        fact("cash",inputs.cash); fact("debt",inputs.debt); fact("monthlyBalance",inputs.last_month_balance);
        fact("fiscalPeriod",static_cast<double>(inputs.fiscal_period)); fact("feeRevenue",inputs.fee_revenue);
        fact("supportExpense",inputs.support_expense); fact("avoidedVisits",inputs.avoided_visits);
        fact("borrowing",inputs.borrowed_this_period);
    }
    if (inputs.journal_enabled) journal(tick, inputs);
    if (inputs.city_desk_enabled) city_desk(tick, inputs);
    if (!initialized_) {
        previous_ = inputs;
        previous_.active_events = {};
        if (inputs.population >= 1'000U) one_shot_keys_.insert("milestone.population.1000");
        if (inputs.population >= 10'000U) one_shot_keys_.insert("milestone.population.10000");
        if (inputs.population >= 100'000U) one_shot_keys_.insert("milestone.population.100000");
        if (inputs.employment >= 10'000.0) one_shot_keys_.insert("milestone.employment.10000");
        if (inputs.industrial_activity >= 0.80) one_shot_keys_.insert("economy.industrial_boom");
        if (inputs.commercial_activity >= 0.80) one_shot_keys_.insert("economy.commercial_boom");
        if (inputs.development_activity >= 0.75) one_shot_keys_.insert("development.wave");
        if (inputs.rail_ridership >= 10'000.0) one_shot_keys_.insert("rail.ridership.10000");
        for (std::uint32_t bit = 0; bit < 64U; ++bit) if ((inputs.achieved_milestone_mask & (std::uint64_t{1} << bit)) != 0U)
            one_shot_keys_.insert("milestone.game." + std::to_string(bit));
        congestion_level_ = high_stage(inputs.maximum_road_volume_capacity,
            0.90, 1.10, 1.35);
        utility_level_ = low_stage(inputs.minimum_utility_service,
            0.85, 0.55, 0.25);
        fiscal_level_ = high_stage(inputs.fiscal_stress, 0.65, 0.85, 0.97);
        vacancy_level_ = high_stage(inputs.vacancy, 0.18, 0.30, 0.45);
        rail_crowding_level_ = high_stage(inputs.rail_unmet_demand,
            0.10, 0.30, 0.55);
        labor_shortage_level_ = high_stage(inputs.labor_shortage,
            0.12, 0.25, 0.45);
        commuting_level_ = high_stage(inputs.commuting_burden,
            0.65, 0.85, 0.95);
        healthcare_level_ = inputs.healthcare_available ? low_stage(inputs.healthcare_capacity,
            0.75, 0.45, 0.20) : 0;
        education_level_ = inputs.education_available ? low_stage(inputs.education_capacity,
            0.75, 0.45, 0.20) : 0;
        recession_ = inputs.employment > 0.0 && inputs.commercial_activity < 0.35 && inputs.industrial_activity < 0.35;
        for (const auto& event : inputs.active_events) {
            active_events_[event.id] = event.name;
        }
        initialized_ = true;
        snapshot_.tick = tick;
        snapshot_.items.clear();
        for (auto it=history_.rbegin(); it!=history_.rend(); ++it)
            if (it->expires_tick>tick) snapshot_.items.push_back(*it);
        return snapshot_;
    }
    threshold(tick, "milestone.population.1000", static_cast<double>(previous_.population), static_cast<double>(inputs.population), 1'000.0,
        NewsCategory::Milestone, "Population Reaches 1,000", "The growing settlement has welcomed its thousandth resident.");
    threshold(tick, "milestone.population.10000", static_cast<double>(previous_.population), static_cast<double>(inputs.population), 10'000.0,
        NewsCategory::Milestone, "Population Reaches 10,000", "Metroplex has grown into a substantial urban community.");
    threshold(tick, "milestone.population.100000", static_cast<double>(previous_.population), static_cast<double>(inputs.population), 100'000.0,
        NewsCategory::Milestone, "Population Reaches 100,000", "A major population milestone confirms the city's regional importance.");
    threshold(tick, "milestone.employment.10000", previous_.employment, inputs.employment, 10'000.0, NewsCategory::Milestone,
        "Employment Reaches 10,000", "The city now supports ten thousand jobs across its economy.");
    threshold(tick, "economy.industrial_boom", previous_.industrial_activity, inputs.industrial_activity, 0.80, NewsCategory::Economy,
        "Industrial Expansion Accelerates", "Manufacturing activity is surging, increasing pressure on utilities and freight routes.");
    threshold(tick, "economy.commercial_boom", previous_.commercial_activity, inputs.commercial_activity, 0.80, NewsCategory::Economy,
        "Commercial Districts Report Strong Growth", "Retail and office activity are expanding across the city.");
    threshold(tick, "development.wave", previous_.development_activity, inputs.development_activity, 0.75, NewsCategory::Development,
        "Major Development Wave Reshapes City", "A broad surge of construction is adding new homes and workplaces.");
    threshold(tick, "rail.ridership.10000", previous_.rail_ridership, inputs.rail_ridership, 10'000.0, NewsCategory::Rail,
        "Rail Ridership Reaches 10,000", "Passenger rail has passed a major ridership milestone.");

    const auto new_milestones = inputs.achieved_milestone_mask & ~previous_.achieved_milestone_mask;
    for (std::uint32_t bit = 0; bit < 64U; ++bit) if ((new_milestones & (std::uint64_t{1} << bit)) != 0U) {
        const auto key = "milestone.game." + std::to_string(bit);
        if (one_shot_keys_.insert(key).second) publish(tick, NewsCategory::Milestone, NotificationSeverity::Notice, key,
            (bit < 5U ? std::string{std::array{"Settlement", "Town", "City", "Regional Center", "Metropolis"}[bit]} :
                "City Milestone " + std::to_string(bit + 1U)) + " Reached",
            "A new stage of city growth has unlocked additional planning options.");
    }
    if (inputs.rail_service_count > previous_.rail_service_count) publish(tick, NewsCategory::Rail, NotificationSeverity::Notice,
        "rail.new_service." + std::to_string(inputs.rail_service_count), "New Rail Service Begins Operation", "A new passenger service has joined the city rail network.");

    const auto update_stage = [&](std::uint8_t& stored_level,
        std::uint8_t next_level, NewsCategory category, std::string key,
        std::array<std::string_view, 3> headlines,
        std::array<std::string_view, 3> summaries,
        std::string_view recovery_headline, std::string_view recovery_summary) {
        if (next_level > stored_level) {
            const auto index = static_cast<std::size_t>(next_level - 1U);
            publish(tick, category, stage_severity(next_level), std::move(key),
                std::string{headlines[index]}, std::string{summaries[index]});
        } else if (next_level == 0U && stored_level != 0U) {
            publish(tick, category, NotificationSeverity::Info, std::move(key),
                std::string{recovery_headline}, std::string{recovery_summary});
        }
        stored_level = next_level;
    };
    update_stage(congestion_level_, high_stage(inputs.maximum_road_volume_capacity,
        0.90, 1.10, 1.35), NewsCategory::Transportation,
        "transport.road_congestion",
        {"Road Congestion Detected",
         "Road Network Over Capacity",
         "Severe Road Network Overload"},
        {"The busiest corridors are approaching practical capacity and travel times are increasing.",
         "Several corridors are over practical capacity, causing widespread delays.",
         "The road network is severely overloaded and traffic is close to stationary."},
        "Road Congestion Eases",
        "Traffic has returned to a sustainable level and journey times are recovering.");
    update_stage(utility_level_, low_stage(inputs.minimum_utility_service,
        0.85, 0.55, 0.25), NewsCategory::Utilities, "utility.crisis",
        {"Utility Supply Below Demand",
         "Widespread Utility Shortage",
         "Critical Utility Service Failure"},
        {"At least one utility network is no longer meeting current demand.",
         "Utility capacity or connectivity is failing across a substantial part of the city.",
         "A utility service has fallen to a critical level and requires immediate intervention."},
        "Utility Service Restored",
        "Capacity and connectivity have returned utility service to a sustainable level.");
    update_stage(fiscal_level_, high_stage(inputs.fiscal_stress, 0.65, 0.85,
        0.97), NewsCategory::Finance, "finance.fiscal_distress",
        {"Operating Deficit Detected",
         "Severe Fiscal Pressure",
         "Fiscal Emergency"},
        {"Recurring expenditure is growing faster than available revenue.",
         "Debt service and operating costs are placing severe pressure on the budget.",
         "Available funds can no longer sustain current services without immediate changes."},
        "Fiscal Recovery Takes Hold",
        "The operating balance and reserves have returned to a sustainable range.");
    update_stage(vacancy_level_, std::min<std::uint8_t>(2U, high_stage(inputs.vacancy, 0.18, 0.30, 0.45)),
        NewsCategory::Development, "economy.vacancy",
        {"Vacancy Is Increasing",
         "High Vacancy Across the City",
         "Severe Vacancy Crisis"},
        {"Completed floor space is growing faster than occupancy.",
         "Development has substantially outpaced demand, leaving many buildings unused.",
         "Nearly half of developed capacity is empty, weakening land value and new development."},
        "Vacancy Returns to a Sustainable Level",
        "Occupancy has recovered and the share of empty buildings is no longer excessive.");
    update_stage(rail_crowding_level_, high_stage(inputs.rail_unmet_demand,
        0.10, 0.30, 0.55), NewsCategory::Rail, "rail.overcrowding",
        {"Rail Demand Exceeds Available Capacity",
         "Severe Rail Overcrowding",
         "Critical Rail Capacity Shortage"},
        {"Some passenger demand cannot be served with the current timetable and train allocation.",
         "Rail crowding is causing long waits and leaving passengers behind.",
         "More than half of rail demand is unmet and immediate capacity increases are required."},
        "Rail Crowding Eases",
        "Service capacity and passenger demand have returned to a manageable balance.");
    update_stage(labor_shortage_level_, high_stage(inputs.labor_shortage,
        0.12, 0.25, 0.45), NewsCategory::Economy, "economy.labor_shortage",
        {"Labor Shortage Emerging",
         "Labor Shortage Constrains Businesses",
         "Severe Labor Shortage"},
        {"Available workers are no longer keeping pace with job growth.",
         "Long-running vacancies are reducing business output and expansion.",
         "A severe lack of workers is disrupting economic activity across the city."},
        "Labor Shortage Eases",
        "The available workforce is once again keeping pace with job demand.");
    update_stage(commuting_level_, high_stage(inputs.commuting_burden,
        0.65, 0.85, 0.95), NewsCategory::Transportation,
        "transport.commuting_burden",
        {"Commute Times Are Increasing",
         "Commuting Burden Is High",
         "Commuting Burden Is Critical"},
        {"Longer trips between homes and workplaces are reducing effective access to jobs.",
         "Travel times are severely limiting access between residential and employment areas.",
         "Most practical journey time is being consumed by commuting and the network needs immediate changes."},
        "Commute Times Improve",
        "Travel burden has eased and access between homes and workplaces is recovering.");
    if (inputs.healthcare_available) update_stage(healthcare_level_, low_stage(inputs.healthcare_capacity,
        0.75, 0.45, 0.20), NewsCategory::Civic,
        "civic.healthcare.capacity",
        {"Healthcare Capacity Is Tight",
         "Healthcare Demand Exceeds Capacity",
         "Critical Healthcare Capacity Shortage"},
        {"Available healthcare capacity is close to its limit.",
         "Long waits are preventing facilities from serving current demand effectively.",
         "Most healthcare demand cannot be served and additional capacity is needed immediately."},
        "Healthcare Capacity Recovers",
        "Available healthcare capacity has returned to a sustainable level.");
    if (inputs.education_available) update_stage(education_level_, low_stage(inputs.education_capacity,
        0.75, 0.45, 0.20), NewsCategory::Civic,
        "civic.education.capacity",
        {"Education Capacity Is Tight",
         "Education Demand Exceeds Capacity",
         "Critical Education Capacity Shortage"},
        {"Available classroom capacity is close to its limit.",
         "School capacity is insufficient for current education demand.",
         "Most education demand cannot be served and additional capacity is needed immediately."},
        "Education Capacity Recovers",
        "Available education capacity has returned to a sustainable level.");
    if (!recession_ && inputs.employment > 0.0 && inputs.commercial_activity < 0.35 && inputs.industrial_activity < 0.35) {
        recession_ = true;
        publish(tick, NewsCategory::Economy, NotificationSeverity::Warning, "economy.recession", "City Economy Enters a Downturn", "Industrial and commercial activity have both fallen sharply.");
    } else if (recession_ && (inputs.commercial_activity > 0.55 || inputs.industrial_activity > 0.55)) {
        recession_ = false;
        publish(tick, NewsCategory::Economy, NotificationSeverity::Notice, "economy.recession", "Economic Recovery Broadens", "Business activity is recovering from the recent downturn.");
    }
    std::unordered_map<std::uint64_t, std::string> current_events;
    for (const auto& event : inputs.active_events) {
        current_events[event.id] = event.name;
        if (!active_events_.contains(event.id)) {
            const auto utility_incident = event.name == "Utility Capacity Incident";
            publish(tick, utility_incident ? NewsCategory::Utilities : NewsCategory::Event,
                utility_incident ? NotificationSeverity::Warning : NotificationSeverity::Notice,
                "event." + std::to_string(event.id), event.name + " Begins",
                utility_incident ?
                    "At least one developed area is receiving under 55% of required water or sewage service. Open the Utilities data view, then connect the affected area to a water supply and sewage treatment network." :
                    "The event is now affecting conditions across the city.");
        }
    }
    for (const auto& [id, name] : active_events_) if (!current_events.contains(id)) {
        publish(tick, NewsCategory::Event, NotificationSeverity::Info, "event." + std::to_string(id), name + " Ends", "Conditions associated with the event have returned to normal.");
    }
    active_events_ = std::move(current_events);

    previous_ = inputs;
    previous_.active_events = {};
    initialized_ = true;
    snapshot_.tick = tick;
    snapshot_.items.clear();
    for (auto iterator = history_.rbegin(); iterator != history_.rend(); ++iterator) if (iterator->expires_tick > tick) snapshot_.items.push_back(*iterator);
    return snapshot_;
}

void NewsFeed::publish_report(std::uint64_t tick, std::string key, NewsCategory category,
    std::string title, std::string body, std::string title_ja, std::string body_ja) {
    // Slider drags are one developing story, not twenty breaking headlines.
    auto existing=std::find_if(history_.rbegin(),history_.rend(),[&](const auto& item) {
        return key=="journal.policy" && item.related_issue_key==key &&
            tick>=item.created_tick && tick-item.created_tick<=20U;
    });
    if (existing!=history_.rend()) {
        existing->headline=std::move(title); existing->summary=std::move(body);
        existing->headline_ja=std::move(title_ja); existing->summary_ja=std::move(body_ja);
        existing->expires_tick=tick+lifetime_ticks_;
        existing->facts=current_facts_;
        return;
    }
    publish(tick,category,NotificationSeverity::Info,std::move(key),std::move(title),std::move(body));
    history_.back().headline_ja=std::move(title_ja);
    history_.back().summary_ja=std::move(body_ja);
}

void NewsFeed::journal(std::uint64_t tick, const NewsInputs& in) {
    const auto number=[](double value, int decimals=0) {
        std::ostringstream out; out << std::fixed << std::setprecision(decimals) << value;
        auto text=out.str(); const auto dot=text.find('.');
        auto end=dot==std::string::npos?text.size():dot;
        const std::size_t start=!text.empty() && text[0]=='-'?1U:0U;
        while (end>start+3U) {end-=3U;text.insert(end,",");}
        return text;
    };
    const auto rates=[&](const auto& values, double scale, int decimals) {
        std::string result;
        for (const auto value:values) {if (!result.empty()) result+=" / ";result+=number(value*scale,decimals);}
        return result;
    };
    const auto policy_text=[&](bool ja) {
        return (ja ? "税率（住宅／商業／工業／オフィス、%）: " : "Tax targets (residential/commercial/industrial/office, %): ")+
            rates(in.target_taxes,100,1)+
            (ja ? "。公共予算（消防／警察／医療／教育、%）: " : ". Service funding targets (fire/police/health/education, %): ")+rates(in.target_funding,100,0)+
            (ja ? "。医療費負担（低／中／高所得、%）: " : ". Healthcare fee targets (low/middle/high income, %): ")+rates(in.target_fees,100,0)+
            (ja ? "。一人あたり月額給付（同順、内部単位）: " : ". Monthly support per resident (same order, internal units): ")+rates(in.target_support,1,1)+
            (ja ? "。これは設定目標です。実効値への反映には時間がかかります。決裁印の方が、現場より足が速いようです。" :
                ". These are targets; effective rates take time to catch up. The paperwork has a head start on the real world.");
    };
    const auto changed=[](const auto& a,const auto& b) {
        for (std::size_t i=0;i<a.size();++i) if (std::abs(a[i]-b[i])>.000001) return true;
        return false;
    };
    const bool pending=changed(in.target_taxes,in.effective_taxes)||changed(in.target_funding,in.effective_funding)||
        changed(in.target_fees,in.effective_fees)||changed(in.target_support,in.effective_support);
    if (!journal_initialized_) {
        publish_report(tick,"journal.welcome",NewsCategory::General,
            "Hello, city. We brought a notebook.",
            "Population: "+number(static_cast<double>(in.population))+". Employment: "+number(in.employment)+
            ". Cash: "+format_yen(in.cash,true)+". Busiest road volume/capacity: "+number(in.maximum_road_volume_capacity*100,1)+
            "%. This is our opening snapshot, not today's growth. Even the press office cannot take credit for everything.",
            "こんにちは、街のみなさん。市政取材、始めます。",
            "人口 "+number(static_cast<double>(in.population))+"人、就業者 "+number(in.employment)+
            "人。手元資金 "+format_yen(in.cash,false)+"、最大道路混雑率（交通量／容量） "+number(in.maximum_road_volume_capacity*100,1)+
            "%です。これは取材開始時点の概況で、今日の増加分ではありません。さすがの広報課も、全部を今日の実績にはできません。" );
        journal_initialized_=true;
    } else {
        const auto& prev=journal_previous_;
        if (changed(in.target_taxes,prev.target_taxes)||changed(in.target_funding,prev.target_funding)||
            changed(in.target_fees,prev.target_fees)||changed(in.target_support,prev.target_support)) {
            publish_report(tick,"journal.policy",NewsCategory::Finance,
                "New policy, fresh paperwork",policy_text(false),"方針変更。市役所のプリンターが働き始めました。",policy_text(true));
        }
        if (in.fiscal_period>prev.fiscal_period) {
            publish_report(tick,"journal.month."+std::to_string(in.fiscal_period),NewsCategory::Economy,
                "City desk: the monthly numbers are in",
                "Accounting period "+std::to_string(in.fiscal_period)+" has opened. Last month's recurring balance: "+format_yen(in.last_month_balance,true)+
                ". Current population: "+number(static_cast<double>(in.population))+". Cash: "+format_yen(in.cash,true)+
                ". Debt: "+format_yen(in.debt,true)+". "+(in.last_month_balance>=0?"A surplus is welcome. It is not a magic road-repair crew.":"The ledger is in the red. Redecorating the spreadsheet will not fix it."),
                "月次市政だより。数字は今日も正直です。",
                "会計期 "+std::to_string(in.fiscal_period)+"が始まりました。前月の経常収支は "+format_yen(in.last_month_balance,false)+
                "。現在の人口は "+number(static_cast<double>(in.population))+"人、手元資金 "+format_yen(in.cash,false)+
                "、債務残高 "+format_yen(in.debt,false)+"です。"+(in.last_month_balance>=0?"黒字は何より。でも帳簿だけでは道路の穴は埋まりません。":"赤字です。表計算の文字色を変えても、残念ながら解決しません。"));
        }
        if (in.fiscal_period==prev.fiscal_period && in.borrowed_this_period>prev.borrowed_this_period+.01) {
            const auto amount=in.borrowed_this_period-prev.borrowed_this_period;
            publish_report(tick,"journal.borrowing",NewsCategory::Finance,
                "Borrowing recorded. Future budgets have been informed.",
                format_yen(amount,true)+" of borrowing was recorded. Outstanding debt: "+format_yen(in.debt,true)+
                ". Borrowing adds cash, not recurring revenue. Future budgets would like that distinction on the record.",
                "借入を計上。未来の予算にも連絡しておきます。",
                format_yen(amount,false)+"の借入を計上しました。債務残高は "+format_yen(in.debt,false)+
                "。資金は増えますが、経常収入が増えたわけではありません。未来の予算担当者からも『そこは忘れないで』とのことです。" );
        }
        if (policy_pending_ && !pending) {
            publish_report(tick,"journal.policy.applied",NewsCategory::Civic,
                "Policy settings have reached the street",
                "Effective rates now match the targets. Current model estimates per month: healthcare fee revenue "+format_yen(in.fee_revenue,true)+
                ", household support "+format_yen(in.support_expense,true)+", deferred visits "+number(in.avoided_visits,1)+
                ". These are current estimates, not proof that this policy alone caused the outcome. Even a good headline needs that footnote.",
                "新しい設定、現場に届きました。",
                "実効値が設定目標に追いつきました。現在の月あたりモデル推計は、医療費収入 "+format_yen(in.fee_revenue,false)+
                "、家計給付 "+format_yen(in.support_expense,false)+"、受診控え "+number(in.avoided_visits,1)+
                "件です。これは現時点の推計で、この政策だけの効果を証明する数字ではありません。見出しにも、たまには脚注が必要です。" );
        }
    }
    policy_pending_=pending;
    journal_previous_=in;
    journal_previous_.active_events={};
}

} // namespace metroplex::ui
