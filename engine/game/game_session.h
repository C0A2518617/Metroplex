#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#include <chrono>

namespace metroplex::game {

inline constexpr std::uint32_t realtime_simulation_ticks_per_second = 20U;
inline constexpr std::uint32_t realtime_seconds_per_city_month = 120U;
inline constexpr std::uint32_t realtime_ticks_per_city_month =
    realtime_simulation_ticks_per_second * realtime_seconds_per_city_month;
inline constexpr std::uint64_t demo_play_limit_microseconds = 60ULL * 60ULL * 1'000'000ULL;

enum class GameMode : std::uint8_t { Standard, Sandbox, Demo };
enum class DemoState : std::uint8_t { NotApplicable, Active, Ending, Ended };
enum class Difficulty : std::uint8_t { Easy, Normal, Hard };
enum class TutorialCourse : std::uint8_t { FirstSteps, CityFoundation, FirstCity };
enum class FailureState : std::uint8_t { Healthy, Warning, FiscalDistress, Critical, FailureCandidate, Failed };
enum class CrisisCause : std::uint8_t { None, Insolvency, ExcessiveDebt, PopulationLoss };
enum class MilestoneId : std::uint8_t { Settlement, Town, City, RegionalCenter, Metropolis };
enum class UnlockId : std::uint8_t {
    LocalStreet, Residential, Commercial, BasicElectricity, BasicWater, BasicSewage,
    Collector, Arterial, Industrial, CivicServices, Rail, Highway, RapidRail,
    AdvancedUtilities, AdvancedCivic, RegionalTools, Count
};
enum class EventCategory : std::uint8_t { Economic, Demographic, Infrastructure, PublicService, Transport, Regional, Disaster, PositiveOpportunity };
enum class EventType : std::uint8_t {
    RegionalRecession, IndustrialBoom, CommercialDemandShift, UtilityIncident, RailDisruption,
    MajorRoadDisruption, MigrationSurge, PopulationDecline, InvestmentBoom, TradeOpportunity, RegionalInflow
};
enum class TutorialStepId : std::uint8_t {
    Camera, Road, Zoning, Electricity, Water, Sewage, Residents, Inspection, DataViews, Finance, Civic, Rail, Complete
};
enum class TutorialAction : std::uint8_t {
    CameraPan, CameraZoom, CameraRotate,
    RoadPreview, RoadCancelled, RoadBuilt,
    ZoneAppliedResidential, ZoneAppliedOther,
    ElectricityFacilityBuilt, ElectricityLineBuilt,
    WaterFacilityBuilt, WaterLineBuilt,
    SewageFacilityBuilt, SewageLineBuilt,
    SimulationStarted, SimulationSpeedChanged,
    EntityInspected, InvalidInspection,
    DataViewOpened, FinanceOpened, FinanceTaxViewed, FinanceMaintenanceViewed,
    FinanceDebtViewed, FinanceClosed, CivicFacilityBuilt,
    RailTrackBuilt, RailStationBuilt, RailDepotBuilt, RailServiceCreated,
    ElectricityViewOpened, WaterViewOpened, SewageViewOpened,
    Unrelated
};
enum class ObjectiveType : std::uint8_t { ReachPopulation, MaintainBudget, ReachEmployment, ProvideServiceCoverage, ReachTransitRidership, ReduceCongestion };
enum class ProgressionTrack : std::uint8_t { Milestone, Objective, FreeBuild };

struct DifficultyConfig {
    // Product-scale values.  This is the single source of truth used by both
    // GameSession and MunicipalFinance when a new city is created.
    double starting_cash = 33'333.0;  // 100億円 at 300,000 yen per unit
    double construction_cost_multiplier = 1.0;
    double maintenance_cost_multiplier = 1.0;
    double tax_tolerance = 1.0;
    double demand_sensitivity = 1.0;
    double borrowing_multiplier = 1.0;
    double interest_multiplier = 1.0;
    double event_severity = 1.0;
    double recovery_assistance = 1.0;
    double milestone_multiplier = 1.0;
    // Consecutive simulation ticks in distress before the city fails.
    std::uint32_t failure_grace_period = realtime_ticks_per_city_month * 4U;
};

struct GameRules {
    GameMode mode = GameMode::Standard;
    Difficulty difficulty = Difficulty::Normal;
    // Stable identity for the city across renames and save generations.
    // Legacy saves leave this empty and receive an identity when imported.
    std::string city_id;
    std::string city_name = "Metroplex";
    std::string region_name = "Metroplex Region";
    std::uint64_t seed = 0x4D4554524F504C58ULL;
    std::uint64_t start_year = 1'950;
    // A city month lasts two real minutes at 1x. Simulation speed still
    // accelerates the city calendar, while the presentation-only solar clock
    // remains independent from 2x/4x.
    std::uint32_t ticks_per_month = realtime_ticks_per_city_month;
    std::uint32_t months_per_year = 12;
    std::uint32_t maximum_game_year = 0;
    std::uint64_t maximum_elapsed_ticks = 0;
    bool auto_pause_critical = true;
    bool tutorial_enabled = true;
    TutorialCourse tutorial_course = TutorialCourse::FirstCity;
    bool events_enabled = true;
    // World-creation options. unlock_all makes every player-facing unlock
    // available from the start; infinite_funds keeps municipal cash topped up.
    bool infinite_funds = false;
    bool unlock_all = false;
};

[[nodiscard]] constexpr std::size_t tutorial_step_count(TutorialCourse course) noexcept {
    switch (course) {
    case TutorialCourse::FirstSteps: return 3U;
    case TutorialCourse::CityFoundation: return 7U;
    case TutorialCourse::FirstCity: return 12U;
    }
    return 12U;
}

struct StartConfiguration {
    double starting_cash_override = -1.0;
    double initial_road_budget = 1'500.0;
    double initial_utility_budget = 1'500.0;
    double initial_zone_budget = 500.0;
    double initial_civic_budget = 500.0;
    bool external_connection_access = true;
};

struct ProgressMetrics {
    std::uint64_t population = 0;
    double developed_floor_area = 0.0;
    double residential_capacity = 0.0;
    std::uint64_t residential_construction_starts = 0;
    double municipal_revenue = 0.0;
    double employment = 0.0;
    double service_coverage = 0.0;
    double utility_coverage = 0.0;
    double rail_ridership = 0.0;
    double congestion = 0.0;
    double cash = 0.0;
    double debt = 0.0;
    double fiscal_stress = 0.0;
    double unfunded_expenditure = 0.0;
    double unemployment = 0.0;
    double freight_access = 0.0;
    double infrastructure_scale = 0.0;
    std::uint64_t road_segments = 0;
    std::uint64_t residential_zones = 0;
    std::uint64_t power_facilities = 0;
    std::uint64_t power_lines = 0;
    bool power_network_connected = false;
    bool power_external_supply_available = false;
    std::uint64_t water_facilities = 0;
    std::uint64_t water_lines = 0;
    bool water_network_connected = false;
    bool water_external_supply_available = false;
    std::uint64_t sewage_facilities = 0;
    std::uint64_t sewage_lines = 0;
    bool sewage_network_connected = false;
    bool sewage_external_treatment_available = false;
    std::uint64_t civic_facilities = 0;
    std::uint64_t rail_tracks = 0;
    std::uint64_t rail_stations = 0;
    std::uint64_t rail_depots = 0;
    std::uint64_t rail_services = 0;
};

struct EventModifier {
    double demand = 0.0;
    double export_capacity = 0.0;
    double unemployment = 0.0;
    double construction_cost = 0.0;
    double maintenance_cost = 0.0;
};

struct MilestoneState {
    MilestoneId id = MilestoneId::Settlement;
    bool completed = false;
    std::uint64_t completion_tick = 0;
    double progress = 0.0;
};

struct EventState {
    EventType type = EventType::RegionalRecession;
    EventCategory category = EventCategory::Economic;
    std::uint64_t id = 0;
    std::uint64_t start_tick = 0;
    std::uint64_t end_tick = 0;
    std::uint32_t severity = 1;
    EventModifier modifier{};
    bool resolved = false;
    // The metric value and threshold that caused this event are captured so
    // presentation can explain why it happened instead of showing a random
    // penalty. Recovery ticks count consecutive time after its cause clears.
    double trigger_value = 0.0;
    double trigger_threshold = 0.0;
    std::uint64_t recovery_ticks = 0;
};

struct EventHistoryEntry {
    EventState event{};
    std::uint64_t resolved_tick = 0;
};

struct ObjectiveState {
    ObjectiveType type = ObjectiveType::ReachPopulation;
    double target = 0.0;
    double progress = 0.0;
    bool completed = false;
    // Midgame programmes use a real sustained interval rather than a
    // one-frame threshold.  Legacy objectives leave both values at zero.
    std::uint64_t required_sustained_ticks = 0;
    std::uint64_t sustained_ticks = 0;
    std::uint64_t completed_tick = 0;
};

struct ProgressionStatus {
    ProgressionTrack track = ProgressionTrack::Milestone;
    MilestoneId milestone = MilestoneId::Settlement;
    ObjectiveType objective = ObjectiveType::ReachPopulation;
    double progress = 0.0;
    std::size_t completed_objectives = 0U;
    std::size_t total_objectives = 0U;
    bool all_milestones_completed = false;
    bool all_objectives_completed = false;
};

struct CrisisStatus {
    FailureState state = FailureState::Healthy;
    CrisisCause cause = CrisisCause::None;
    double severity = 0.0;
    bool recovering = false;
    bool terminal = false;
    std::uint32_t distress_ticks = 0U;
    std::uint32_t grace_ticks = 0U;
    std::uint32_t ticks_until_failure = 0U;
};

struct TutorialState {
    TutorialStepId current = TutorialStepId::Camera;
    std::uint32_t substep = 0;
    bool enabled = true;
    bool active = true;
    bool skipped = false;
    bool completed = false;
    std::uint64_t started_tick = 0;
    std::uint64_t completed_tick = 0;
    std::array<bool, 12> completed_steps{};
    std::uint32_t progress_flags = 0;
    std::uint8_t rail_stations_built = 0;
    // Non-world UI observations are remembered even when the player performs
    // them before their card is shown. Construction is reconciled from live
    // product counts instead, so demolished objects are never credited.
    std::uint64_t observed_actions = 0;
};

struct GameCalendar {
    std::uint64_t elapsed_ticks = 0;
    std::uint64_t year = 1'950;
    std::uint8_t month = 1;
};

struct GameSessionPersistentState {
    GameRules rules{};
    StartConfiguration start{};
    DifficultyConfig difficulty_config{};
    GameCalendar calendar{};
    std::uint64_t last_tick = 0;
    std::uint64_t event_sequence = 1;
    std::uint64_t rng_state = 0;
    std::vector<MilestoneState> milestones;
    std::vector<UnlockId> unlocked;
    std::vector<EventState> active_events;
    std::vector<EventHistoryEntry> event_history;
    std::vector<ObjectiveState> objectives;
    TutorialState tutorial{};
    FailureState failure_state = FailureState::Healthy;
    std::uint32_t failure_ticks = 0;
    bool paused_for_critical = false;
    DemoState demo_state = DemoState::NotApplicable;
    bool started = false;
    bool achievements_eligible = false;
    std::uint64_t achievements_earned = 0;
    CrisisCause failure_cause = CrisisCause::None;
    std::uint64_t peak_population = 0U;
    bool crisis_recovering = false;
    std::uint64_t demo_play_microseconds = 0;
};

class GameSession {
public:
    explicit GameSession(GameRules rules = {}, StartConfiguration start = {});

    void start_new_game();
    void enable_achievements_for_new_city();
    [[nodiscard]] std::uint64_t achievements_earned() const noexcept { return achievements_eligible() ? achievements_earned_ : 0; }
    [[nodiscard]] bool achievements_eligible() const noexcept { return achievements_eligible_ && rules_.mode==GameMode::Standard; }
    void tick(std::uint64_t simulation_tick, const ProgressMetrics& metrics);
    void advance_demo_play_time(std::chrono::microseconds elapsed) noexcept;
    bool record_action(TutorialAction action, std::uint64_t simulation_tick, bool successful = true);
    void skip_tutorial() noexcept;
    void restart_tutorial(TutorialCourse course) noexcept;
    void acknowledge_critical_pause() noexcept { paused_for_critical_ = false; }
    bool set_city_name(std::string name, std::string* error = nullptr);

    [[nodiscard]] const GameRules& rules() const noexcept { return rules_; }
    [[nodiscard]] const DifficultyConfig& difficulty_config() const noexcept { return difficulty_config_; }
    [[nodiscard]] const GameCalendar& calendar() const noexcept { return calendar_; }
    [[nodiscard]] double month_progress() const noexcept;
    [[nodiscard]] std::span<const MilestoneState> milestones() const noexcept { return milestones_; }
    [[nodiscard]] double consume_milestone_grant() noexcept {
        const double grant = pending_milestone_grant_;
        pending_milestone_grant_ = 0.0;
        return grant;
    }
    [[nodiscard]] static constexpr double milestone_grant_amount(MilestoneId id) noexcept {
        switch (id) {
        case MilestoneId::Settlement: return 0.0;
        case MilestoneId::Town: return 0.0;
        case MilestoneId::City: return 250'000.0;
        case MilestoneId::RegionalCenter: return 600'000.0;
        case MilestoneId::Metropolis: return 1'500'000.0;
        }
        return 0.0;
    }
    [[nodiscard]] std::span<const UnlockId> unlocked() const noexcept { return unlocked_; }
    [[nodiscard]] bool is_unlocked(UnlockId id) const noexcept { return unlock_exists(id); }
    [[nodiscard]] std::span<const EventState> active_events() const noexcept { return active_events_; }
    [[nodiscard]] std::span<const EventHistoryEntry> event_history() const noexcept { return event_history_; }
    [[nodiscard]] std::span<const ObjectiveState> objectives() const noexcept { return objectives_; }
    [[nodiscard]] bool objective_available(ObjectiveType type) const noexcept;
    [[nodiscard]] ProgressionStatus progression_status() const noexcept;
    [[nodiscard]] const TutorialState& tutorial() const noexcept { return tutorial_; }
    [[nodiscard]] FailureState failure_state() const noexcept { return failure_state_; }
    [[nodiscard]] CrisisStatus crisis_status() const noexcept;
    [[nodiscard]] bool paused_for_critical() const noexcept { return paused_for_critical_; }
    [[nodiscard]] DemoState demo_state() const noexcept { return demo_state_; }
    [[nodiscard]] bool demo_limit_reached() const noexcept { return demo_state_ == DemoState::Ending || demo_state_ == DemoState::Ended; }
    [[nodiscard]] std::uint64_t demo_play_microseconds() const noexcept { return demo_play_microseconds_; }
    [[nodiscard]] std::uint64_t demo_remaining_seconds() const noexcept;
    [[nodiscard]] bool started() const noexcept { return started_; }
    [[nodiscard]] EventModifier effective_modifiers() const noexcept;
    [[nodiscard]] double starting_cash() const noexcept {
        return std::isfinite(start_.starting_cash_override) && start_.starting_cash_override >= 0.0 ?
            start_.starting_cash_override : difficulty_config_.starting_cash;
    }
    [[nodiscard]] std::uint64_t state_hash() const noexcept;

    [[nodiscard]] GameSessionPersistentState capture_persistent_state() const;
    bool restore_persistent_state(const GameSessionPersistentState& state, std::string* error = nullptr);
    [[nodiscard]] static DifficultyConfig difficulty_config_for(Difficulty difficulty) noexcept;
    [[nodiscard]] static std::string_view milestone_name(MilestoneId id) noexcept;
    [[nodiscard]] static std::string_view unlock_name(UnlockId id) noexcept;
    [[nodiscard]] static bool unlock_has_player_facing_feature(UnlockId id) noexcept;
    [[nodiscard]] static std::string_view objective_name(ObjectiveType type) noexcept;
    [[nodiscard]] static std::string_view crisis_cause_name(CrisisCause cause) noexcept;
    [[nodiscard]] static std::string_view crisis_response(CrisisCause cause) noexcept;
    [[nodiscard]] static std::string_view event_name(EventType type) noexcept;
    [[nodiscard]] static bool event_is_adverse(EventType type) noexcept;
    [[nodiscard]] static std::string_view event_cause(EventType type) noexcept;
    [[nodiscard]] static std::string_view event_response(EventType type) noexcept;
    [[nodiscard]] static std::string_view tutorial_instruction(TutorialStepId id) noexcept;

private:
    void update_calendar(std::uint64_t simulation_tick);
    void update_milestones(std::uint64_t tick, const ProgressMetrics& metrics);
    void update_objectives(std::uint64_t tick, const ProgressMetrics& metrics);
    void update_events(std::uint64_t tick, const ProgressMetrics& metrics);
    void update_failure(std::uint64_t tick, const ProgressMetrics& metrics);
    void update_tutorial(std::uint64_t tick, const ProgressMetrics& metrics);
    void reconcile_tutorial(std::uint64_t tick, const ProgressMetrics* metrics);
    void complete_tutorial_step(std::size_t index, std::uint64_t tick);
    void unlock_for(MilestoneId milestone);
    [[nodiscard]] bool unlock_exists(UnlockId id) const noexcept;
    [[nodiscard]] bool valid_state(std::string* error) const;
    GameRules rules_{};
    StartConfiguration start_{};
    DifficultyConfig difficulty_config_{};
    GameCalendar calendar_{};
    std::uint64_t last_tick_ = 0;
    std::uint64_t event_sequence_ = 1;
    std::uint64_t rng_state_ = 0;
    std::vector<MilestoneState> milestones_;
    std::vector<UnlockId> unlocked_;
    std::vector<EventState> active_events_;
    std::vector<EventHistoryEntry> event_history_;
    std::vector<ObjectiveState> objectives_;
    TutorialState tutorial_{};
    FailureState failure_state_ = FailureState::Healthy;
    CrisisCause failure_cause_ = CrisisCause::None;
    std::uint32_t failure_ticks_ = 0;
    std::uint64_t peak_population_ = 0U;
    bool crisis_recovering_ = false;
    bool paused_for_critical_ = false;
    DemoState demo_state_ = DemoState::NotApplicable;
    bool started_ = false;
    bool achievements_eligible_ = false;
    std::uint64_t achievements_earned_ = 0;
    std::uint64_t demo_play_microseconds_ = 0;
    double pending_milestone_grant_ = 0.0;
};

} // namespace metroplex::game
