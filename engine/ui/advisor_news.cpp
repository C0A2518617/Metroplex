#include "engine/ui/advisor_news.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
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

std::uint64_t stable_hash(std::string_view value) noexcept {
    std::uint64_t hash = 1469598103934665603ULL;
    for (const unsigned char byte : value) { hash ^= byte; hash *= 1099511628211ULL; }
    return hash;
}

std::size_t spin_index(NotificationSeverity severity) noexcept {
    if (severity == NotificationSeverity::Critical) return 2U;
    if (severity == NotificationSeverity::Warning) return 1U;
    return 0U;
}

std::string headline_for(const AdvisorIssue& issue) {
    const auto select = [&](std::array<std::string_view, 3> copy) {
        return std::string{copy[spin_index(issue.severity)]};
    };
    if (issue.issue_key == "transport.road_congestion") return select({
        "Road use remains impressively popular",
        "Drivers have been given more time to admire the city",
        "Congestion measures are unnecessary while traffic is stationary"});
    if (issue.issue_key == "transport.commuting_burden") return select({
        "The metropolitan area is becoming more connected",
        "Long commutes are strengthening regional integration",
        "Housing and employment are now connected by a daily endurance event"});
    if (issue.issue_key == "rail.capacity" ||
        issue.issue_key == "rail.unmet_demand") return select({
        "Public transport is receiving enthusiastic support",
        "Rail is loved beyond its designed capacity",
        "Passenger demand is being regulated at the platform entrance"});
    if (issue.issue_key == "rail.frequency") return select({
        "Passengers are learning the value of anticipation",
        "The timetable offers generous reflection time",
        "Service frequency has made waiting the main part of the journey"});
    if (issue.issue_key == "economy.labor_shortage") return select({
        "Employers are enjoying an active recruitment market",
        "Job vacancies are performing exceptionally well",
        "The labor market has achieved full employment of recruitment staff"});
    if (issue.issue_key == "finance.operating_deficit" ||
        issue.issue_key == "finance.fiscal_distress") return select({
        "The budget is investing confidently in the future",
        "Revenue has been given an opportunity to catch up with expenditure",
        "The administration remains fully funded to explain why services are not"});
    if (issue.issue_key.starts_with("utility.electricity.")) return select({
        "Electricity demand is being successfully moderated",
        "The city is advancing toward accidental energy conservation",
        "Blackouts have delivered the strongest demand response on record"});
    if (issue.issue_key.starts_with("utility.sewage.")) return select({
        "Private sanitation initiative is expanding",
        "Residents are pioneering alternatives to sewer capacity",
        "Water-quality indicators have declined to endorse the innovation"});
    if (issue.issue_key.starts_with("utility.waste.")) return select({
        "Resident participation in waste management is increasing",
        "Public collection is being supplemented by private initiative",
        "Unlicensed disposal has achieved the missing service capacity"});
    if (issue.issue_key.starts_with("civic.healthcare.")) return select({
        "Healthcare demand is encouraging preventive behavior",
        "Full hospitals are raising public health awareness",
        "Waiting time is now the city's most effective health incentive"});
    if (issue.issue_key.starts_with("civic.education.")) return select({
        "Education demand is promoting independent study",
        "Classroom shortages are developing student self-reliance",
        "Education demand is beginning to adjust through family departures"});
    switch (stable_hash(issue.issue_key) % 3U) {
    case 0U: return issue.problem;
    case 1U: return issue.problem + " Requires Attention";
    default: return issue.problem + " Detected";
    }
}

std::string body_for(const AdvisorIssue& issue) {
    const auto cause = join_causes(issue.causes);
    const auto tone = spin_index(issue.severity);
    const std::array<std::string_view, 3> closing{
        "The figures remain within the range that can still be described positively.",
        "The positive interpretation is becoming increasingly specific.",
        "Further optimism would require revising the measurement method."};
    return cause + ". " + std::string{closing[tone]} +
        " Recommended action: " + issue.recommended_action;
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
        if (in.utility_service[index] < 0.85) add(out, utility_keys[index] + std::string{".shortage"}, AdvisorCategory::Utilities,
            ratio_severity(in.utility_service[index], 0.85, 0.55, true), std::string{utility_names[index]} + " shortage",
            {"Reachable supply is below demand", "Service ratio is " + std::to_string(static_cast<int>(std::llround(in.utility_service[index] * 100.0))) + "%"},
            "Inspect the utility stress view and add reachable capacity", data_target(utility_metrics[index]), 1.0 - in.utility_service[index]);
        if (in.utility_reliability[index] < 0.80) add(out, utility_keys[index] + std::string{".reliability"}, AdvisorCategory::Utilities,
            ratio_severity(in.utility_reliability[index], 0.80, 0.50, true), std::string{utility_names[index]} + " reliability is low",
            {"Network reliability is below the viable threshold"}, "Inspect disconnected components and redundant capacity",
            data_target(utility_metrics[index]), 1.0 - in.utility_reliability[index]);
    }
    if (in.utility_disconnected_areas > 0U) add(out, "utility.disconnected", AdvisorCategory::Utilities, NotificationSeverity::Warning,
        "Utility service is disconnected", {std::to_string(in.utility_disconnected_areas) + " area(s) cannot reach a utility network"},
        "Inspect utility coverage and connect isolated areas", data_target(DataMetric::PowerCoverage), 0.5 + 0.1 * static_cast<double>(in.utility_disconnected_areas));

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
    for (std::size_t index = 0; in.population > 0U && index < in.civic_coverage.size(); ++index) {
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

    if (in.operating_balance < 0.0) add(out, "finance.operating_deficit", AdvisorCategory::Finance,
        in.operating_balance < -1000.0 ? NotificationSeverity::Critical : NotificationSeverity::Warning, "The operating budget is in deficit",
        {"Recurring expenditure exceeds recurring revenue"}, "Open Finance and review taxes and service budgets",
        screen_target(NavigationTargetKind::OpenFinance, UiScreen::Finance), std::min(2.0, -in.operating_balance / 1000.0));
    if (in.cash < 0.0) add(out, "finance.low_cash", AdvisorCategory::Finance, NotificationSeverity::Critical, "Cash reserves are depleted",
        {"Current obligations exceed available cash"}, "Pause capital construction and open Finance",
        screen_target(NavigationTargetKind::OpenFinance, UiScreen::Finance), 1.0 + std::min(1.0, -in.cash / 10000.0));
    else if (in.reserve_ratio < 0.20) add(out, "finance.reserve_depletion", AdvisorCategory::Finance, NotificationSeverity::Warning, "Financial reserves are low",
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
    if (history_.size() > history_limit_) history_.erase(history_.begin(), history_.begin() + static_cast<std::ptrdiff_t>(history_.size() - history_limit_));
}

void NewsFeed::threshold(std::uint64_t tick, std::string key, double previous, double current, double value,
    NewsCategory category, std::string headline, std::string summary) {
    if (previous < value && current >= value && one_shot_keys_.insert(key).second)
        publish(tick, category, NotificationSeverity::Notice, std::move(key), std::move(headline), std::move(summary));
}

NewsSnapshot NewsFeed::evaluate(std::uint64_t tick, const NewsInputs& inputs) {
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
        healthcare_level_ = low_stage(inputs.healthcare_capacity,
            0.75, 0.45, 0.20);
        education_level_ = low_stage(inputs.education_capacity,
            0.75, 0.45, 0.20);
        recession_ = inputs.employment > 0.0 && inputs.commercial_activity < 0.35 && inputs.industrial_activity < 0.35;
        for (const auto& event : inputs.active_events) {
            active_events_[event.id] = event.name;
        }
        initialized_ = true;
        snapshot_.tick = tick;
        snapshot_.items.clear();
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
            "City Milestone Achieved", "A new stage of city growth has unlocked additional planning options.");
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
        {"Road Users Take Time to Admire the City",
         "Traffic Speed Extends the Sightseeing Experience",
         "City Solves Collision Risk by Stopping Traffic"},
        {"The busiest roads are moving slowly enough for drivers to appreciate details previously seen only by pedestrians.",
         "Capacity has been exceeded. The administration notes that nobody can accuse the road network of rushing them.",
         "Traffic is effectively stationary. At least collision speeds have been brought under control."},
        "Road Users Reluctantly Resume Moving",
        "Traffic has returned to ordinary speeds, shortening the time available to admire the streetscape.");
    update_stage(utility_level_, low_stage(inputs.minimum_utility_service,
        0.85, 0.55, 0.25), NewsCategory::Utilities, "utility.crisis",
        {"City Makes Unexpected Progress on Conservation",
         "Utility Shortage Encourages Resident Initiative",
         "Service Demand Falls Wherever Service Has Disappeared"},
        {"Supply is below demand, producing efficiency gains that were not included in the policy plan.",
         "Residents are finding private alternatives to infrastructure that no longer reaches them reliably.",
         "The shortage has reduced consumption by removing access to the service itself."},
        "Utility Service Restored",
        "Capacity and connectivity improvements have ended the involuntary conservation program.");
    update_stage(fiscal_level_, high_stage(inputs.fiscal_stress, 0.65, 0.85,
        0.97), NewsCategory::Finance, "finance.fiscal_distress",
        {"Budget Demonstrates Confidence Beyond Available Revenue",
         "City Hall Remains Optimistic About Arithmetic",
         "Fiscal Crisis Creates Strong Demand for Fiscal-Crisis Analysts"},
        {"Expenditure is growing faster than the funds expected to pay for it.",
         "Debt service and operating pressure are being described as a temporary difference of perspective.",
         "The administration remains fully staffed to explain why other services cannot be."},
        "Fiscal Recovery Takes Hold",
        "The operating balance and reserves have returned to a range compatible with conventional arithmetic.");
    update_stage(vacancy_level_, high_stage(inputs.vacancy, 0.18, 0.30, 0.45),
        NewsCategory::Development, "economy.vacancy",
        {"Housing Supply Gives Residents Plenty of Choice",
         "Empty Buildings Preserve Valuable Indoor Air",
         "Vacancy Problem Solved by Calling It Future Capacity"},
        {"A growing share of completed floor space is available immediately and for the foreseeable future.",
         "Development has outpaced occupancy, leaving entire buildings ready for residents who have not arrived.",
         "Nearly half of developed capacity is empty. Officials emphasize its exceptional readiness."},
        "Residents Begin Using the Buildings Again",
        "Vacancy has returned to a level where empty buildings are no longer the city's largest reserve asset.");
    update_stage(rail_crowding_level_, high_stage(inputs.rail_unmet_demand,
        0.10, 0.30, 0.55), NewsCategory::Rail, "rail.overcrowding",
        {"Rail Remains Extremely Popular",
         "Full Trains Receive Another Vote of Confidence",
         "Rail Capacity Problem Eases as Passengers Fail to Board"},
        {"Some passenger demand cannot be served, confirming that people continue to want trains.",
         "Crowding has reached the point where standing room is now a theoretical unit of capacity.",
         "More than half of rail demand is unmet. Platform access is now regulating ridership on behalf of the timetable."},
        "Rail Passengers Recover Personal Space",
        "Capacity and demand are once again close enough for boarding to be considered part of the journey.");
    update_stage(labor_shortage_level_, high_stage(inputs.labor_shortage,
        0.12, 0.25, 0.45), NewsCategory::Economy, "economy.labor_shortage",
        {"Job Market Thrives, Applicants Remain Optional",
         "Employers Enjoy an Extended Recruitment Season",
         "Vacancies Achieve Record Employment"},
        {"There are plenty of jobs. The smaller issue is finding people able to fill them.",
         "Open positions are remaining open long enough to become established members of the organization.",
         "Recruitment teams have full workloads even where the actual jobs remain empty."},
        "Employers Report Arrival of Employees",
        "The labor shortage has eased and vacancies are returning to their intended temporary role.");
    update_stage(commuting_level_, high_stage(inputs.commuting_burden,
        0.65, 0.85, 0.95), NewsCategory::Transportation,
        "transport.commuting_burden",
        {"Longer Commutes Strengthen Metropolitan Unity",
         "Residents Gain Daily Time to Reflect on Housing Choices",
         "Commuting Becomes the City's Largest Shared Activity"},
        {"Workers are personally connecting distant homes and workplaces every day.",
         "Travel now takes long enough to reconsider why the cheaper home was cheaper.",
         "Almost the entire practical journey budget is consumed by reaching work and returning from it."},
        "Commuters Lose Some Reflection Time",
        "Travel burden has eased, returning part of the day to activities unrelated to transportation.");
    update_stage(healthcare_level_, low_stage(inputs.healthcare_capacity,
        0.75, 0.45, 0.20), NewsCategory::Civic,
        "civic.healthcare.capacity",
        {"Hospital Demand Raises Preventive Awareness",
         "Full Hospitals Encourage Residents Not to Get Sick",
         "Healthcare Waiting Time Becomes Primary Treatment"},
        {"Capacity is tight enough for residents to take prevention more seriously.",
         "Long waits are communicating the importance of personal health with unusual clarity.",
         "Most demand cannot be served. The strongest available intervention is avoiding care altogether."},
        "Hospitals Resume Treating Patients",
        "Available capacity has returned to a level where prevention is no longer the only prompt option.");
    update_stage(education_level_, low_stage(inputs.education_capacity,
        0.75, 0.45, 0.20), NewsCategory::Civic,
        "civic.education.capacity",
        {"School Shortage Expands Independent Study",
         "Classroom Limits Build Student Self-Reliance",
         "Education Demand Begins Correcting Through Departures"},
        {"Some students are receiving an unscheduled opportunity to learn independently.",
         "Education capacity is low enough for family logistics to become part of the curriculum.",
         "Service demand is expected to fall as affected households consider leaving the city."},
        "Schools Find Room for Students",
        "Education capacity has recovered and independent study is optional again.");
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

} // namespace metroplex::ui
