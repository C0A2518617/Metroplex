#include "engine/ui/advisor_news.h"

#include <algorithm>
#include <array>
#include <cmath>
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

std::string headline_for(const AdvisorIssue& issue) {
    switch (stable_hash(issue.issue_key) % 3U) {
    case 0U: return issue.problem;
    case 1U: return issue.problem + " Requires Attention";
    default: return issue.problem + " Detected";
    }
}

std::string body_for(const AdvisorIssue& issue) {
    const auto cause = join_causes(issue.causes);
    switch ((stable_hash(issue.issue_key) / 3U) % 3U) {
    case 0U: return cause;
    case 1U: return issue.problem + ". " + cause + ".";
    default: return cause + ". Recommended next step: " + issue.recommended_action;
    }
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

    if (in.unemployment > 0.12) add(out, "economy.unemployment", AdvisorCategory::Economy,
        ratio_severity(in.unemployment, 0.12, 0.22), "Unemployment is high", {"Job growth is below the available workforce"},
        "Review commercial and industrial demand constraints", data_target(DataMetric::Unemployment), in.unemployment);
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
    if (in.office_tax_burden > 0.45) add(out, "economy.office_tax_burden", AdvisorCategory::Finance, NotificationSeverity::Warning,
        "Office taxation is constraining growth", {"The office tax burden is reducing viability and expansion"},
        "Open Finance and review the office property tax rate", screen_target(NavigationTargetKind::OpenFinance, UiScreen::Finance), in.office_tax_burden);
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
        congestion_crisis_ = inputs.maximum_road_volume_capacity >= 1.10;
        utility_crisis_ = inputs.minimum_utility_service < 0.55;
        fiscal_distress_ = inputs.fiscal_stress > 0.85;
        recession_ = inputs.employment > 0.0 && inputs.commercial_activity < 0.35 && inputs.industrial_activity < 0.35;
        high_vacancy_ = inputs.vacancy > 0.22;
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

    if (!congestion_crisis_ && inputs.maximum_road_volume_capacity >= 1.10) {
        congestion_crisis_ = true;
        publish(tick, NewsCategory::Transportation, NotificationSeverity::Warning, "transport.road_congestion", "Major Congestion Emerges on City Roads", "Traffic demand has exceeded practical capacity on a major corridor.");
    } else if (congestion_crisis_ && inputs.maximum_road_volume_capacity < 0.85) {
        congestion_crisis_ = false;
        publish(tick, NewsCategory::Transportation, NotificationSeverity::Notice, "transport.road_congestion", "Major Congestion Has Eased", "Traffic is moving normally again after earlier network pressure.");
    }
    if (!utility_crisis_ && inputs.minimum_utility_service < 0.55) {
        utility_crisis_ = true;
        publish(tick, NewsCategory::Utilities, NotificationSeverity::Critical, "utility.crisis", "Utility Crisis Disrupts City Services", "A severe supply shortfall is leaving parts of the city without reliable service.");
    } else if (utility_crisis_ && inputs.minimum_utility_service > 0.85) {
        utility_crisis_ = false;
        publish(tick, NewsCategory::Utilities, NotificationSeverity::Notice, "utility.crisis", "Utility Service Restored", "Capacity and connectivity improvements have ended the utility crisis.");
    }
    if (!fiscal_distress_ && inputs.fiscal_stress > 0.85) {
        fiscal_distress_ = true;
        publish(tick, NewsCategory::Finance, NotificationSeverity::Critical, "finance.fiscal_distress", "City Finances Enter Severe Distress", "Debt service and operating pressure have pushed the budget into a critical condition.");
    } else if (fiscal_distress_ && inputs.fiscal_stress < 0.50) {
        fiscal_distress_ = false;
        publish(tick, NewsCategory::Finance, NotificationSeverity::Notice, "finance.fiscal_distress", "Fiscal Recovery Takes Hold", "The operating balance and reserves have returned to a more sustainable position.");
    }
    if (!recession_ && inputs.employment > 0.0 && inputs.commercial_activity < 0.35 && inputs.industrial_activity < 0.35) {
        recession_ = true;
        publish(tick, NewsCategory::Economy, NotificationSeverity::Warning, "economy.recession", "City Economy Enters a Downturn", "Industrial and commercial activity have both fallen sharply.");
    } else if (recession_ && (inputs.commercial_activity > 0.55 || inputs.industrial_activity > 0.55)) {
        recession_ = false;
        publish(tick, NewsCategory::Economy, NotificationSeverity::Notice, "economy.recession", "Economic Recovery Broadens", "Business activity is recovering from the recent downturn.");
    }
    if (!high_vacancy_ && inputs.vacancy > 0.22) {
        high_vacancy_ = true;
        publish(tick, NewsCategory::Development, NotificationSeverity::Warning, "economy.vacancy", "Vacancy Rises Across Developed Districts", "A growing share of homes and workplaces is standing empty.");
    } else if (high_vacancy_ && inputs.vacancy < 0.12) high_vacancy_ = false;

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
