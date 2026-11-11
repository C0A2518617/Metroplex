#pragma once

#include "engine/ui/notification_center.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace metroplex::ui {

using AdvisorMessageId = std::uint64_t;
using NewsItemId = std::uint64_t;
using IssueKey = std::string;

enum class AdvisorCategory : std::uint8_t {
    CityPlanning, Finance, Transportation, Utilities, CivicServices, Economy, RailLogistics
};
enum class AdvisorTrend : std::uint8_t { Improving, Stable, Worsening, Unknown };
enum class NavigationTargetKind : std::uint8_t {
    None, OpenFinance, OpenStatistics, OpenServices, OpenRail, OpenDataView,
    FocusChunk, FocusRoadSegment, FocusStation, FocusCivicFacility, FocusMunicipality
};

struct AdvisorNavigationTarget {
    NavigationTargetKind kind = NavigationTargetKind::None;
    NotificationTarget destination{};
};

struct RelatedEntity {
    SelectionRef selection{};
    std::optional<world::ChunkCoord> chunk;
    std::string name;
};

struct AdvisorIssue {
    IssueKey issue_key;
    AdvisorCategory category = AdvisorCategory::CityPlanning;
    NotificationSeverity severity = NotificationSeverity::Info;
    std::string problem;
    std::vector<std::string> causes;
    std::string recommended_action;
    AdvisorNavigationTarget navigation_target{};
    RelatedEntity related_entity{};
    double score = 0.0; // Normalized badness. Presentation-only; never feeds simulation.
};

struct AdvisorMessage {
    AdvisorMessageId id = 0;
    AdvisorCategory category = AdvisorCategory::CityPlanning;
    NotificationSeverity severity = NotificationSeverity::Info;
    IssueKey issue_key;
    std::string headline;
    std::string body;
    std::string cause;
    std::string recommended_action;
    AdvisorNavigationTarget navigation_target{};
    RelatedEntity related_entity{};
    std::uint64_t created_tick = 0;
    std::uint64_t updated_tick = 0;
    AdvisorTrend trend = AdvisorTrend::Unknown;
    // Observation at publication/update, never reconstructed from a later city.
    std::vector<std::pair<std::string, double>> facts;
};

struct AdvisorSnapshot {
    std::uint64_t tick = 0;
    std::vector<AdvisorMessage> messages;
};

struct AdvisorInputs {
    std::vector<std::pair<std::string, double>> facts;
    std::uint64_t population = 0;
    std::array<double, 5> utility_service{1.0, 1.0, 1.0, 1.0, 1.0};
    std::array<double, 5> utility_reliability{1.0, 1.0, 1.0, 1.0, 1.0};
    std::array<bool, 5> utility_has_demand{true, true, true, true, true};
    // Per-kind connectivity keeps an isolated pipe from being described as a
    // city-wide capacity shortage (power, water, sewage, waste, telecom).
    std::array<std::size_t, 5> utility_disconnected_by_kind{};
    std::size_t utility_disconnected_areas = 0;
    bool external_utility_import_enabled = false;
    double external_utility_import_monthly_cost = 0.0;
    std::size_t owned_core_utility_facilities = 0;
    bool external_connection = true;
    double completed_housing_capacity = 0.0;
    double available_housing_capacity = 0.0;
    std::uint64_t housing_under_construction = 0;
    double desired_in_migration = 0.0;
    double blocked_in_migration = 0.0;
    double residential_air_exposure = 0.0;
    double residential_noise_exposure = 0.0;
    double drinking_water_quality = 1.0;
    std::string water_pollution_detail;
    double maximum_road_volume_capacity = 0.0;
    double accessibility = 1.0;
    double commuting_burden = 0.0;
    std::size_t overloaded_rail_services = 0;
    std::size_t overloaded_rail_stations = 0;
    double rail_frequency_adequacy = 1.0;
    double rail_unmet_demand = 0.0;
    std::size_t disconnected_rail_assets = 0;
    double unemployment = 0.0;
    double labor_shortage = 0.0;
    double industrial_strength = 1.0;
    double commercial_strength = 1.0;
    double office_strength = 1.0;
    double office_demand = 0.0;
    double office_vacancy = 0.0;
    double office_tax_burden = 0.0;
    std::array<double, 4> tax_burden{}; // residential, commercial, industrial, office
    std::array<double, 4> target_civic_funding{1.0, 1.0, 1.0, 1.0};
    std::array<double, 4> effective_civic_funding{1.0, 1.0, 1.0, 1.0};
    std::array<double, 4> target_tax_rates{};
    std::array<double, 4> effective_tax_rates{};
    bool policy_transition_active = false;
    std::uint64_t policy_ticks_until_next_step = 0;
    double health_outcome = 1.0;
    double human_capital_outcome = 1.0;
    double public_safety_outcome = 1.0;
    double logistics_constraint = 0.0;
    double vacancy = 0.0;
    std::array<double, 4> development_blocked{}; // residential, commercial, industrial, office
    double zoning_mismatch = 0.0;
    double development_infrastructure_shortage = 0.0;
    double industrial_freight_constraint = 0.0;
    std::array<double, 4> civic_coverage{1.0, 1.0, 1.0, 1.0};
    std::array<double, 4> civic_capacity{1.0, 1.0, 1.0, 1.0};
    std::array<bool, 4> civic_has_demand{true, true, true, true};
    bool civic_unlocked = true;
    // Delivered demand divided by currently accessible funded capacity.
    // This differs from civic_capacity, which is the resident service ratio.
    std::array<double, 4> civic_utilization{1.0, 1.0, 1.0, 1.0};
    double operating_balance = 0.0;
    double cash = 0.0;
    double reserve_ratio = 1.0;
    // A ratio cannot be diagnosed until an accounting period has closed.
    bool reserve_ratio_available = true;
    double debt_ratio = 0.0;
    double debt_service_stress = 0.0;
    double fiscal_stress = 0.0;
    int business_cycle_phase = -1; // -1 for callers without authoritative observations.
    double gross_product_growth = 0.0;
};

[[nodiscard]] std::vector<AdvisorIssue> diagnose_advisor_issues(const AdvisorInputs& inputs);
[[nodiscard]] std::vector<NotificationSignal> notification_signals(std::span<const AdvisorMessage> messages);

class AdvisorSystem {
public:
    explicit AdvisorSystem(std::uint64_t cooldown_ticks = 64U) : cooldown_ticks_(cooldown_ticks) {}
    [[nodiscard]] AdvisorSnapshot evaluate(std::uint64_t tick, const AdvisorInputs& inputs);
    [[nodiscard]] const AdvisorSnapshot& snapshot() const noexcept { return snapshot_; }

private:
    struct IssueState {
        AdvisorMessage message{};
        double smoothed_score = 0.0;
        std::uint64_t resolved_tick = 0;
        std::uint8_t missing_evaluations = 0;
        bool active = false;
    };
    std::uint64_t cooldown_ticks_ = 64;
    AdvisorMessageId next_id_ = 1;
    std::unordered_map<std::string, IssueState> states_;
    AdvisorSnapshot snapshot_{};
};

enum class NewsCategory : std::uint8_t {
    Economy, Development, Transportation, Rail, Utilities, Civic, Finance, Milestone, Event, General
};

struct NewsEventState {
    std::uint64_t id = 0;
    std::string name;
};

struct NewsInputs {
    std::vector<std::pair<std::string, double>> facts;
    std::uint64_t population = 0;
    double employment = 0.0;
    double industrial_activity = 0.0;
    double commercial_activity = 0.0;
    double maximum_road_volume_capacity = 0.0;
    std::size_t rail_service_count = 0;
    double rail_ridership = 0.0;
    double rail_unmet_demand = 0.0;
    double minimum_utility_service = 1.0;
    double fiscal_stress = 0.0;
    double development_activity = 0.0;
    double vacancy = 0.0;
    double labor_shortage = 0.0;
    double commuting_burden = 0.0;
    double healthcare_capacity = 1.0;
    double education_capacity = 1.0;
    // Locked or demand-free services have no measured capacity ratio.
    bool healthcare_available = true;
    bool education_available = true;
    std::uint64_t achieved_milestone_mask = 0;
    std::span<const NewsEventState> active_events{};
    // Authoritative finance observations; disabled for isolated legacy callers.
    bool journal_enabled = false;
    bool city_desk_enabled = false;
    std::uint64_t fiscal_period = 0;
    double cash = 0.0;
    double last_month_balance = 0.0;
    double borrowed_this_period = 0.0;
    double debt = 0.0;
    std::array<double,4> target_taxes{}, effective_taxes{}, target_funding{}, effective_funding{};
    std::array<double,3> target_fees{}, effective_fees{}, target_support{}, effective_support{};
    double fee_revenue = 0.0, support_expense = 0.0, avoided_visits = 0.0;
    int business_cycle_phase = -1;
    double gross_product_growth = 0.0;
};

struct NewsItem {
    NewsItemId id = 0;
    NewsCategory category = NewsCategory::General;
    std::string headline;
    std::string summary;
    NotificationSeverity importance = NotificationSeverity::Info;
    IssueKey related_issue_key;
    RelatedEntity related_entity{};
    std::uint64_t created_tick = 0;
    std::uint64_t expires_tick = 0;
    std::string headline_ja;
    std::string summary_ja;
    std::vector<std::pair<std::string, double>> facts;
};

struct NewsSnapshot {
    std::uint64_t tick = 0;
    std::vector<NewsItem> items;
};

class NewsFeed {
public:
    explicit NewsFeed(std::size_t history_limit = 256U, std::uint64_t lifetime_ticks = 384U);
    [[nodiscard]] NewsSnapshot evaluate(std::uint64_t tick, const NewsInputs& inputs);
    [[nodiscard]] const NewsSnapshot& snapshot() const noexcept { return snapshot_; }
    [[nodiscard]] std::span<const NewsItem> history() const noexcept { return history_; }

private:
    void journal(std::uint64_t tick, const NewsInputs& inputs);
    void city_desk(std::uint64_t tick, const NewsInputs& inputs);
    struct DeskObservation { std::uint64_t period; std::vector<std::pair<std::string,double>> facts; };
    std::vector<DeskObservation> desk_observations_;
    std::unordered_map<std::string,std::uint64_t> column_periods_;
    std::size_t column_cursor_ = 0;
    std::vector<std::pair<std::string, double>> current_facts_;
    void publish_report(std::uint64_t tick, std::string key, NewsCategory category,
        std::string title, std::string body, std::string title_ja, std::string body_ja);
    void publish(std::uint64_t tick, NewsCategory category, NotificationSeverity importance,
        std::string key, std::string headline, std::string summary);
    void threshold(std::uint64_t tick, std::string key, double previous, double current, double value,
        NewsCategory category, std::string headline, std::string summary);
    std::size_t history_limit_ = 256;
    std::uint64_t lifetime_ticks_ = 384;
    NewsItemId next_id_ = 1;
    bool initialized_ = false;
    bool journal_initialized_ = false;
    bool policy_pending_ = false;
    NewsInputs journal_previous_{};
    NewsInputs previous_{};
    std::unordered_set<std::string> one_shot_keys_;
    std::unordered_map<std::uint64_t, std::string> active_events_;
    std::uint8_t congestion_level_ = 0U;
    std::uint8_t utility_level_ = 0U;
    std::uint8_t fiscal_level_ = 0U;
    std::uint8_t vacancy_level_ = 0U;
    std::uint8_t rail_crowding_level_ = 0U;
    std::uint8_t labor_shortage_level_ = 0U;
    std::uint8_t commuting_level_ = 0U;
    std::uint8_t healthcare_level_ = 0U;
    std::uint8_t education_level_ = 0U;
    bool recession_ = false;
    std::vector<NewsItem> history_;
    NewsSnapshot snapshot_{};
};

} // namespace metroplex::ui
