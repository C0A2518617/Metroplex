#include "engine/game/game_session.h"
#include "engine/game/achievement_catalog.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <utility>

namespace metroplex::game {
namespace {

std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash * 0x100000001B3ULL;
}

std::uint64_t bits(double value) noexcept { std::uint64_t raw{}; std::memcpy(&raw, &value, sizeof(raw)); return raw; }
bool finite(double value) noexcept { return std::isfinite(value); }

constexpr std::size_t maximum_event_history = 256U;
static_assert(static_cast<std::uint8_t>(TutorialAction::Unrelated) < 64U);

constexpr std::uint64_t tutorial_action_bit(TutorialAction action) noexcept {
    const auto index = static_cast<std::uint8_t>(action);
    return index < 64U ? (std::uint64_t{1} << index) : 0U;
}

bool observed(const TutorialState& state, TutorialAction action) noexcept {
    return (state.observed_actions & tutorial_action_bit(action)) != 0U;
}

bool tutorial_action_survives_world_changes(TutorialAction action) noexcept {
    switch (action) {
    case TutorialAction::CameraPan:
    case TutorialAction::CameraZoom:
    case TutorialAction::CameraRotate:
    case TutorialAction::SimulationStarted:
    case TutorialAction::SimulationSpeedChanged:
    case TutorialAction::EntityInspected:
    case TutorialAction::DataViewOpened:
    case TutorialAction::FinanceOpened:
    case TutorialAction::FinanceTaxViewed:
    case TutorialAction::FinanceMaintenanceViewed:
    case TutorialAction::FinanceDebtViewed:
    case TutorialAction::FinanceClosed:
    case TutorialAction::ElectricityViewOpened:
    case TutorialAction::WaterViewOpened:
    case TutorialAction::SewageViewOpened:
        return true;
    default:
        // Construction is deliberately derived from the live world.  If a
        // player builds and then demolishes something before its card, the
        // tutorial must not claim that the required infrastructure exists.
        return false;
    }
}

template <typename T>
bool contains(std::span<const T> values, T value) noexcept { return std::find(values.begin(), values.end(), value) != values.end(); }

std::vector<ObjectiveState> default_objectives(std::uint32_t ticks_per_month) {
    const auto sustained = static_cast<std::uint64_t>(std::max(1U, ticks_per_month)) * 3ULL;
    return {{ObjectiveType::ReachPopulation, 5'000.0},
        {ObjectiveType::MaintainBudget, 0.0, 0.0, false, sustained},
        {ObjectiveType::ReachEmployment, 2'500.0},
        {ObjectiveType::ProvideServiceCoverage, 0.80, 0.0, false, sustained},
        {ObjectiveType::ReachTransitRidership, 500.0, 0.0, false, sustained},
        {ObjectiveType::ReduceCongestion, 0.70, 0.0, false, sustained}};
}

bool adverse_category(EventCategory category) noexcept {
    return category != EventCategory::PositiveOpportunity;
}

} // namespace

GameSession::GameSession(GameRules rules, StartConfiguration start)
    : rules_(std::move(rules)), start_(start), difficulty_config_(difficulty_config_for(rules_.difficulty)), rng_state_(rules_.seed) {
    calendar_.year = rules_.start_year;
    tutorial_.enabled = rules_.tutorial_enabled && (rules_.mode == GameMode::Standard || rules_.mode == GameMode::Demo);
    tutorial_.active = tutorial_.enabled;
    demo_state_ = rules_.mode == GameMode::Demo ? DemoState::Active : DemoState::NotApplicable;
    milestones_ = {{MilestoneId::Settlement}, {MilestoneId::Town}, {MilestoneId::City}, {MilestoneId::RegionalCenter}, {MilestoneId::Metropolis}};
    objectives_ = default_objectives(rules_.ticks_per_month);
}

void GameSession::start_new_game() {
    achievements_eligible_=false; achievements_earned_=0;
    calendar_ = {0, rules_.start_year, 1}; last_tick_ = 0; event_sequence_ = 1; rng_state_ = rules_.seed;
    active_events_.clear(); event_history_.clear(); unlocked_.clear(); failure_state_ = FailureState::Healthy; failure_cause_ = CrisisCause::None; failure_ticks_ = 0; peak_population_ = 0U; crisis_recovering_ = false; paused_for_critical_ = false; demo_state_ = rules_.mode == GameMode::Demo ? DemoState::Active : DemoState::NotApplicable; demo_play_microseconds_ = 0; started_ = true;
    milestones_.assign({{MilestoneId::Settlement}, {MilestoneId::Town}, {MilestoneId::City}, {MilestoneId::RegionalCenter}, {MilestoneId::Metropolis}});
    objectives_ = default_objectives(rules_.ticks_per_month);
    tutorial_ = {}; tutorial_.enabled = rules_.tutorial_enabled && (rules_.mode == GameMode::Standard || rules_.mode == GameMode::Demo); tutorial_.active = tutorial_.enabled; tutorial_.started_tick = 0;
    unlocked_ = {UnlockId::LocalStreet, UnlockId::Residential, UnlockId::Commercial, UnlockId::BasicElectricity, UnlockId::BasicWater, UnlockId::BasicSewage};
    if (rules_.mode == GameMode::Sandbox || rules_.unlock_all) {
        unlocked_.clear();
        for (std::size_t i = 0U; i < static_cast<std::size_t>(UnlockId::Count); ++i) {
            const auto id = static_cast<UnlockId>(i);
            if (unlock_has_player_facing_feature(id)) unlocked_.push_back(id);
        }
    }
}

void GameSession::enable_achievements_for_new_city() {
    if(started_ && last_tick_==0 && calendar_.elapsed_ticks==0 && rules_.mode==GameMode::Standard &&
        !rules_.infinite_funds && !rules_.unlock_all && start_.starting_cash_override<0)
        achievements_eligible_=true;
}
bool GameSession::set_city_name(std::string name, std::string* error) {
    const auto fail = [error](const char* message) {
        if (error != nullptr) *error = message;
        return false;
    };
    if (name.empty()) return fail("city name cannot be empty");
    if (name.size() > 96U) return fail("city name is too long");
    if (std::any_of(name.begin(), name.end(), [](unsigned char value) {
            return value < 0x20U || value == 0x7FU;
        })) return fail("city name contains a control character");
    rules_.city_name = std::move(name);
    return true;
}

DifficultyConfig GameSession::difficulty_config_for(Difficulty difficulty) noexcept {
    switch (difficulty) {
    case Difficulty::Easy: return {43'333.0, 0.85, 0.85, 1.20, 0.80, 1.20, 0.80, 0.70, 1.50, 0.85,
        realtime_ticks_per_city_month * 6U};
    case Difficulty::Hard: return {26'667.0, 1.20, 1.25, 0.85, 1.20, 0.80, 1.25, 1.35, 0.65, 1.20,
        realtime_ticks_per_city_month * 3U};
    case Difficulty::Normal: return {};
    }
    return {};
}

double GameSession::month_progress() const noexcept {
    const auto duration = std::max<std::uint32_t>(rules_.ticks_per_month, 1U);
    return static_cast<double>(calendar_.elapsed_ticks % duration) / duration;
}

void GameSession::update_calendar(std::uint64_t simulation_tick) {
    if (simulation_tick < last_tick_) return;
    calendar_.elapsed_ticks = simulation_tick;
    const auto months = simulation_tick / std::max<std::uint32_t>(rules_.ticks_per_month, 1U);
    calendar_.year = rules_.start_year + months / std::max<std::uint32_t>(rules_.months_per_year, 1U);
    calendar_.month = static_cast<std::uint8_t>(months % std::max<std::uint32_t>(rules_.months_per_year, 1U) + 1U);
}

void GameSession::update_milestones(std::uint64_t tick, const ProgressMetrics& metrics) {
    const auto requirement = [&](MilestoneId id) {
        const auto multiplier = difficulty_config_.milestone_multiplier;
        switch (id) {
        case MilestoneId::Settlement: return std::clamp(std::max(static_cast<double>(metrics.population) / (1'000.0 * multiplier), metrics.developed_floor_area / (500.0 * multiplier)), 0.0, 1.0);
        case MilestoneId::Town: return std::clamp(std::min(static_cast<double>(metrics.population) / (5'000.0 * multiplier), metrics.municipal_revenue / (250.0 * multiplier)), 0.0, 1.0);
        case MilestoneId::City: return std::clamp(std::min({static_cast<double>(metrics.population) / (20'000.0 * multiplier), metrics.municipal_revenue / (1'000.0 * multiplier), metrics.service_coverage / 0.60}), 0.0, 1.0);
        case MilestoneId::RegionalCenter: return std::clamp(std::min({static_cast<double>(metrics.population) / (50'000.0 * multiplier), metrics.rail_ridership / 500.0, metrics.freight_access / 0.60}), 0.0, 1.0);
        case MilestoneId::Metropolis: return std::clamp(std::min({static_cast<double>(metrics.population) / (100'000.0 * multiplier), metrics.employment / (80'000.0 * multiplier), metrics.rail_ridership / 2'000.0}), 0.0, 1.0);
        }
        return 0.0;
    };
    // Milestones are a progression, not five independent achievements.  Only
    // the first incomplete milestone is allowed to advance on a tick.
    for (auto& milestone : milestones_) if (!milestone.completed) {
        milestone.progress = requirement(milestone.id);
        if (milestone.progress >= 1.0) { milestone.completed = true; milestone.completion_tick = tick; unlock_for(milestone.id); }
        break;
    }
}

void GameSession::unlock_for(MilestoneId milestone) {
    constexpr std::array settlement_rewards{UnlockId::Collector, UnlockId::Arterial,
        UnlockId::Industrial, UnlockId::CivicServices, UnlockId::Rail};
    // These are the two Town rewards that have actual construction/service
    // entries. AdvancedUtilities, AdvancedCivic and RegionalTools remain enum
    // values only for old-save compatibility and must never be advertised as
    // unlocks until matching player-facing features exist.
    constexpr std::array town_rewards{UnlockId::Highway, UnlockId::RapidRail};
    const std::span<const UnlockId> rewards = milestone == MilestoneId::Settlement ?
        std::span<const UnlockId>{settlement_rewards} : milestone == MilestoneId::Town ?
            std::span<const UnlockId>{town_rewards} : std::span<const UnlockId>{};
    for (const auto reward : rewards) if (!unlock_exists(reward)) unlocked_.push_back(reward);
    if (rules_.mode != GameMode::Sandbox) {
        pending_milestone_grant_ += milestone_grant_amount(milestone);
    }
}

bool GameSession::unlock_exists(UnlockId id) const noexcept { return contains<UnlockId>(unlocked_, id); }

bool GameSession::objective_available(ObjectiveType type) const noexcept {
    const auto reached = [&](MilestoneId id) {
        return std::any_of(milestones_.begin(), milestones_.end(), [id](const auto& milestone) {
            return milestone.id == id && milestone.completed;
        });
    };
    switch (type) {
    case ObjectiveType::ReachPopulation:
    case ObjectiveType::MaintainBudget:
    case ObjectiveType::ReachEmployment:
        return reached(MilestoneId::Town);
    case ObjectiveType::ProvideServiceCoverage:
    case ObjectiveType::ReachTransitRidership:
    case ObjectiveType::ReduceCongestion:
        return reached(MilestoneId::City);
    }
    return false;
}

ProgressionStatus GameSession::progression_status() const noexcept {
    ProgressionStatus status{};
    status.total_objectives = objectives_.size();
    status.completed_objectives = static_cast<std::size_t>(std::count_if(
        objectives_.begin(), objectives_.end(), [](const auto& objective) { return objective.completed; }));
    status.all_milestones_completed = std::all_of(milestones_.begin(), milestones_.end(),
        [](const auto& milestone) { return milestone.completed; });
    status.all_objectives_completed = status.completed_objectives == status.total_objectives;
    const auto objective = std::find_if(objectives_.begin(), objectives_.end(), [&](const auto& value) {
        return !value.completed && objective_available(value.type);
    });
    if (objective != objectives_.end()) {
        status.track = ProgressionTrack::Objective;
        status.objective = objective->type;
        status.progress = objective->progress;
        return status;
    }
    const auto milestone = std::find_if(milestones_.begin(), milestones_.end(),
        [](const auto& value) { return !value.completed; });
    if (milestone != milestones_.end()) {
        status.track = ProgressionTrack::Milestone;
        status.milestone = milestone->id;
        status.progress = milestone->progress;
        return status;
    }
    status.track = ProgressionTrack::FreeBuild;
    status.progress = 1.0;
    return status;
}

void GameSession::update_objectives(std::uint64_t tick, const ProgressMetrics& metrics) {
    const auto elapsed = tick > last_tick_ ? tick - last_tick_ : 0U;
    for (auto& objective : objectives_) {
        if (!objective_available(objective.type)) {
            if (!objective.completed) {
                objective.progress = 0.0;
                objective.sustained_ticks = 0U;
            }
            continue;
        }
        double threshold_progress = 0.0;
        switch (objective.type) {
        case ObjectiveType::ReachPopulation: threshold_progress = objective.target > 0.0 ? static_cast<double>(metrics.population) / objective.target : 0.0; break;
        case ObjectiveType::MaintainBudget: threshold_progress = metrics.cash >= 0.0 && metrics.fiscal_stress < 0.65 ? 1.0 : 0.0; break;
        case ObjectiveType::ReachEmployment: threshold_progress = objective.target > 0.0 ? metrics.employment / objective.target : 0.0; break;
        case ObjectiveType::ProvideServiceCoverage: threshold_progress = objective.target > 0.0 ? metrics.service_coverage / objective.target : 0.0; break;
        case ObjectiveType::ReachTransitRidership: threshold_progress = objective.target > 0.0 ? metrics.rail_ridership / objective.target : 0.0; break;
        case ObjectiveType::ReduceCongestion: threshold_progress = (objective.target > 0.0 && objective.target < 1.0) ?
            (1.0 - metrics.congestion) / (1.0 - objective.target) : 0.0; break;
        }
        threshold_progress = std::clamp(threshold_progress, 0.0, 1.0);
        if (objective.completed) { objective.progress = 1.0; continue; }
        if (objective.required_sustained_ticks == 0U) {
            objective.progress = threshold_progress;
        } else {
            // Every programme also requires a sustainable operating budget.
            // A broken threshold resets the clock so a single lucky frame can
            // never award a permanent city bonus.
            const bool sustainable = threshold_progress >= 1.0 && metrics.cash >= 0.0 &&
                metrics.fiscal_stress < 0.65 && metrics.unfunded_expenditure <= 0.0;
            objective.sustained_ticks = sustainable ?
                std::min(objective.required_sustained_ticks,
                    objective.sustained_ticks + elapsed) : 0U;
            const auto duration_progress = static_cast<double>(objective.sustained_ticks) /
                static_cast<double>(objective.required_sustained_ticks);
            objective.progress = std::min(threshold_progress,
                std::clamp(duration_progress, 0.0, 1.0));
        }
        if (objective.progress >= 1.0) {
            objective.completed = true;
            objective.completed_tick = tick;
        }
    }
}

void GameSession::update_events(std::uint64_t tick, const ProgressMetrics& metrics) {
    const auto elapsed = tick > last_tick_ ? tick - last_tick_ : 0U;
    const auto city_month = std::max<std::uint64_t>(1U, rules_.ticks_per_month);
    const auto recovery_period = std::max<std::uint64_t>(1U, city_month / 4U);
    const auto cause_cleared = [&](EventType type) {
        switch (type) {
        case EventType::RegionalRecession: return metrics.unemployment <= 0.10;
        case EventType::UtilityIncident: return metrics.utility_coverage >= 0.75;
        case EventType::MajorRoadDisruption: return metrics.congestion <= 0.85;
        default: return false;
        }
    };
    for (auto& event : active_events_) if (!event.resolved) {
        if (event_is_adverse(event.type)) {
            event.recovery_ticks = cause_cleared(event.type) ?
                std::min(recovery_period, event.recovery_ticks + elapsed) : 0U;
        }
        if (tick >= event.end_tick || event.recovery_ticks >= recovery_period) {
            event.resolved = true;
            event_history_.push_back({event, tick});
        }
    }
    if (event_history_.size() > maximum_event_history) {
        event_history_.erase(event_history_.begin(),
            event_history_.begin() + static_cast<std::ptrdiff_t>(
                event_history_.size() - maximum_event_history));
    }
    active_events_.erase(std::remove_if(active_events_.begin(), active_events_.end(), [](const auto& event) { return event.resolved; }), active_events_.end());
    const auto event_check_period = std::max<std::uint64_t>(1U, rules_.ticks_per_month / 4U);
    const auto event_repeat_cooldown_ticks = city_month * 6U;
    if (!rules_.events_enabled || rules_.mode == GameMode::Sandbox || tick % event_check_period != 0U) return;
    const auto active = [&](EventType type) { return std::any_of(active_events_.begin(), active_events_.end(), [type](const auto& event) { return event.type == type; }); };
    const auto cooling_down = [&](EventType type) {
        return std::any_of(event_history_.rbegin(), event_history_.rend(), [&](const auto& entry) {
            return entry.event.type == type && tick >= entry.resolved_tick &&
                tick - entry.resolved_tick < event_repeat_cooldown_ticks;
        });
    };
    const auto spawn = [&](EventType type, EventCategory category, std::uint32_t severity,
                           std::uint64_t duration, EventModifier modifier,
                           double trigger_value, double trigger_threshold) {
        if (active(type) || cooling_down(type)) return;
        active_events_.push_back({type, category, event_sequence_++, tick, tick + duration,
            severity, modifier, false, trigger_value, trigger_threshold, 0U});
    };
    const bool adverse_active = std::any_of(active_events_.begin(), active_events_.end(),
        [](const auto& event) { return adverse_category(event.category); });
    const bool opportunity_active = std::any_of(active_events_.begin(), active_events_.end(),
        [](const auto& event) { return !adverse_category(event.category); });
    const bool established = std::any_of(milestones_.begin(), milestones_.end(),
        [](const auto& milestone) { return milestone.id == MilestoneId::Settlement && milestone.completed; });

    // A city receives at most one adverse event at a time. Pick the strongest
    // normalized trigger so one bad quarter cannot stack recession, outage and
    // traffic penalties into an unrecoverable spiral.
    if (established && !adverse_active) {
        const double recession_pressure = metrics.unemployment > 0.14 ? metrics.unemployment / 0.14 : 0.0;
        const double utility_pressure = metrics.utility_coverage < 0.55 ?
            0.55 / std::max(0.01, metrics.utility_coverage) : 0.0;
        const double road_pressure = metrics.congestion > 1.10 ? metrics.congestion / 1.10 : 0.0;
        if (utility_pressure >= recession_pressure && utility_pressure >= road_pressure && utility_pressure > 0.0) {
            spawn(EventType::UtilityIncident, EventCategory::Infrastructure, 1, city_month,
                {-0.04, 0.0, 0.05, 0.08 * difficulty_config_.event_severity,
                    0.12 * difficulty_config_.event_severity}, metrics.utility_coverage, 0.55);
        } else if (recession_pressure >= road_pressure && recession_pressure > 0.0) {
            spawn(EventType::RegionalRecession, EventCategory::Economic, 1, city_month * 3U,
                {-0.12 * difficulty_config_.event_severity, -0.10, 0.08, 0.0, 0.05},
                metrics.unemployment, 0.14);
        } else if (road_pressure > 0.0) {
            spawn(EventType::MajorRoadDisruption, EventCategory::Transport, 1, city_month,
                {-0.03, 0.0, 0.03, 0.0, 0.15 * difficulty_config_.event_severity},
                metrics.congestion, 1.10);
        }
    }
    if (established && !opportunity_active) {
        if (metrics.rail_ridership > 500.0 && metrics.congestion < 0.80) {
            spawn(EventType::TradeOpportunity, EventCategory::PositiveOpportunity, 1,
                city_month * 2U, {0.05, 0.15, -0.03, 0.0, 0.0},
                metrics.rail_ridership, 500.0);
        } else if (metrics.employment > 2'000.0 && metrics.unemployment < 0.06) {
            spawn(EventType::IndustrialBoom, EventCategory::PositiveOpportunity, 1,
                city_month * 2U, {0.10, 0.12, -0.04, 0.0, 0.0},
                metrics.employment, 2'000.0);
        }
    }
}

void GameSession::update_failure(std::uint64_t tick, const ProgressMetrics& metrics) {
    const auto previous_failure_state = failure_state_;
    peak_population_ = std::max(peak_population_, metrics.population);
    const bool insolvency = (metrics.cash < 0.0 || metrics.unfunded_expenditure > 0.0) &&
        metrics.fiscal_stress > 0.80;
    // This crisis buffer is four city-months of revenue; credit ceilings use
    // annual revenue separately in MunicipalFinanceSystem.
    constexpr double crisis_revenue_buffer_months = 4.0;
    const bool impossible_debt = metrics.debt > std::max(1'000.0,
        metrics.municipal_revenue * crisis_revenue_buffer_months) && metrics.fiscal_stress > 0.90;
    // A blank New Game intentionally starts with zero population.  Treat an
    // empty map as healthy until the player has created developed floor area;
    // otherwise the normal critical-failure auto-pause makes the requested
    // build-from-scratch opening unplayable.
    // A finished empty building before the first household is not a failed
    // city. Population collapse only becomes a failure path after a real town
    // has existed, which also prevents a one-person synthetic spike from
    // manufacturing evidence of normal growth.
    const bool no_population = metrics.population == 0U && peak_population_ >= 25U &&
        metrics.developed_floor_area > 0.0;
    if (rules_.mode == GameMode::Sandbox) { failure_state_ = FailureState::Healthy; failure_cause_ = CrisisCause::None; failure_ticks_ = 0; crisis_recovering_ = false; return; }
    // Financial default is managed by the municipal credit/restructuring model.
    // Preserve terminal population loss, but allow older fiscal-failure saves
    // to continue operating and work their way back into the bond market.
    if (failure_state_ == FailureState::Failed &&
        failure_cause_ == CrisisCause::PopulationLoss) return;
    if (insolvency || impossible_debt || no_population) {
        crisis_recovering_ = false;
        if (no_population) failure_cause_ = CrisisCause::PopulationLoss;
        else if (impossible_debt) failure_cause_ = CrisisCause::ExcessiveDebt;
        else failure_cause_ = CrisisCause::Insolvency;
        if (failure_ticks_ < std::numeric_limits<std::uint32_t>::max()) ++failure_ticks_;
    } else if (failure_ticks_ > 0U) {
        crisis_recovering_ = true;
        const auto recovery = std::max(0.10, difficulty_config_.recovery_assistance);
        if (recovery >= 1.0) {
            failure_ticks_ -= std::min(failure_ticks_,
                static_cast<std::uint32_t>(std::floor(recovery)));
        } else {
            const auto cadence = static_cast<std::uint64_t>(std::ceil(1.0 / recovery));
            if (tick % cadence == 0U) --failure_ticks_;
        }
    }
    const auto grace = std::max<std::uint32_t>(difficulty_config_.failure_grace_period, 1U);
    if (failure_cause_ != CrisisCause::PopulationLoss) {
        failure_ticks_ = std::min(failure_ticks_, grace);
    }
    if (failure_ticks_ == 0U) {
        failure_state_ = FailureState::Healthy;
        failure_cause_ = CrisisCause::None;
        crisis_recovering_ = false;
    }
    else if (failure_ticks_ < grace / 4U) failure_state_ = FailureState::Warning;
    else if (failure_ticks_ < grace / 2U) failure_state_ = FailureState::FiscalDistress;
    else if (failure_ticks_ < grace * 3U / 4U) failure_state_ = FailureState::Critical;
    else if (failure_ticks_ < grace) failure_state_ = FailureState::FailureCandidate;
    else failure_state_ = FailureState::Failed;
    if (failure_cause_ != CrisisCause::PopulationLoss &&
        (failure_state_ == FailureState::FailureCandidate || failure_state_ == FailureState::Failed))
        failure_state_ = FailureState::Critical;
    if (rules_.auto_pause_critical && !crisis_recovering_ &&
        failure_state_ == FailureState::Critical &&
        previous_failure_state < FailureState::Critical) {
        paused_for_critical_ = true;
    }
}

CrisisStatus GameSession::crisis_status() const noexcept {
    const auto grace = std::max<std::uint32_t>(difficulty_config_.failure_grace_period, 1U);
    CrisisStatus result{};
    result.state = failure_state_;
    result.cause = failure_cause_;
    result.distress_ticks = failure_ticks_;
    result.grace_ticks = grace;
    result.severity = std::clamp(static_cast<double>(failure_ticks_) /
        static_cast<double>(grace), 0.0, 1.0);
    result.recovering = crisis_recovering_ && failure_state_ != FailureState::Failed;
    result.terminal = failure_state_ == FailureState::Failed;
    result.ticks_until_failure = failure_cause_ != CrisisCause::PopulationLoss ||
        failure_ticks_ >= grace ? 0U : grace - failure_ticks_;
    return result;
}

void GameSession::tick(std::uint64_t simulation_tick, const ProgressMetrics& metrics) {
    if (!started_) start_new_game();
    if (demo_state_ == DemoState::Ended) return;
    if (demo_state_ == DemoState::Ending) { demo_state_ = DemoState::Ended; return; }
    if (started_ && simulation_tick <= last_tick_) return;
    update_calendar(simulation_tick); update_milestones(simulation_tick, metrics); update_objectives(simulation_tick, metrics); update_events(simulation_tick, metrics); update_failure(simulation_tick, metrics); update_tutorial(simulation_tick, metrics); last_tick_ = simulation_tick;
    if(achievements_eligible()) {
        for(std::size_t i=0;i<7;++i) if(metrics.population>=achievement_catalog[i].population) achievements_earned_|=1ULL<<i;
        for(const auto& objective:objectives_) if(objective.completed && objective.required_sustained_ticks>=rules_.ticks_per_month*3ULL && objective.sustained_ticks>=objective.required_sustained_ticks) {
            if(objective.type==ObjectiveType::ProvideServiceCoverage) achievements_earned_|=1ULL<<7;
            if(objective.type==ObjectiveType::ReachTransitRidership) achievements_earned_|=1ULL<<8;
            if(objective.type==ObjectiveType::ReduceCongestion) achievements_earned_|=1ULL<<9;
        }
    }
    if (rules_.maximum_game_year != 0U && calendar_.year >= rules_.maximum_game_year) paused_for_critical_ = true;
    if (rules_.mode == GameMode::Demo && rules_.maximum_game_year != 0U &&
        calendar_.year >= rules_.maximum_game_year) {
        demo_state_ = DemoState::Ending;
        paused_for_critical_ = true;
    }
}

void GameSession::advance_demo_play_time(std::chrono::microseconds elapsed) noexcept {
    if (rules_.mode != GameMode::Demo || demo_state_ != DemoState::Active || !started_ ||
        elapsed.count() <= 0) return;
    const auto remaining = demo_play_limit_microseconds - demo_play_microseconds_;
    demo_play_microseconds_ += (std::min)(remaining,
        static_cast<std::uint64_t>(elapsed.count()));
    if (demo_play_microseconds_ == demo_play_limit_microseconds) {
        demo_state_ = DemoState::Ending;
        paused_for_critical_ = true;
    }
}

std::uint64_t GameSession::demo_remaining_seconds() const noexcept {
    if (rules_.mode != GameMode::Demo) return 0;
    return (demo_play_limit_microseconds - demo_play_microseconds_ + 999'999ULL) /
        1'000'000ULL;
}

void GameSession::update_tutorial(std::uint64_t tick, const ProgressMetrics& metrics) {
    if (!tutorial_.enabled || !tutorial_.active || tutorial_.completed || tutorial_.skipped) return;
    reconcile_tutorial(tick, &metrics);
}

void GameSession::reconcile_tutorial(std::uint64_t tick, const ProgressMetrics* metrics) {
    if (!tutorial_.enabled || !tutorial_.active || tutorial_.completed || tutorial_.skipped) return;
    // One input or one restored world may satisfy several consecutive cards.
    // Bound the loop to the course length so corrupt state cannot spin.
    for (std::size_t pass = 0U; pass < tutorial_step_count(rules_.tutorial_course); ++pass) {
        const auto before = tutorial_.current;
        const auto update_utility = [&](std::size_t step, std::uint64_t facilities,
                                        std::uint64_t lines, bool connected,
                                        bool external_supply_available,
                                        TutorialAction view_action) {
            // A standard new city deliberately begins with limited external
            // service at its first road.  That is a valid foundation outcome;
            // legacy cities without it retain the hands-on facility workflow,
            // and players who still build their own facility + line can also pass.
            if (external_supply_available && observed(tutorial_, view_action)) {
                complete_tutorial_step(step, tick);
                return;
            }
            if (external_supply_available && facilities == 0U && lines == 0U) {
                return;
            }
            if (facilities > 0U) tutorial_.progress_flags |= 1U;
            if (lines > 0U) tutorial_.progress_flags |= 2U;
            if (connected) tutorial_.progress_flags |= 4U;
            tutorial_.substep = (tutorial_.progress_flags & 1U) == 0U ? 0U :
                (tutorial_.progress_flags & 2U) == 0U ? 1U :
                (tutorial_.progress_flags & 4U) == 0U ? 2U : 3U;
            if ((tutorial_.progress_flags & 7U) == 7U) complete_tutorial_step(step, tick);
        };
        switch (tutorial_.current) {
        case TutorialStepId::Camera:
            if (observed(tutorial_, TutorialAction::CameraPan)) tutorial_.progress_flags |= 1U;
            if (observed(tutorial_, TutorialAction::CameraZoom)) tutorial_.progress_flags |= 2U;
            tutorial_.substep = (tutorial_.progress_flags & 1U) == 0U ? 0U :
                (tutorial_.progress_flags & 2U) == 0U ? 1U : 2U;
            if ((tutorial_.progress_flags & 3U) == 3U) complete_tutorial_step(0U, tick);
            break;
        case TutorialStepId::Road:
            if (metrics != nullptr && metrics->road_segments > 0U)
                complete_tutorial_step(1U, tick);
            break;
        case TutorialStepId::Zoning:
            if (metrics != nullptr && metrics->residential_zones > 0U)
                complete_tutorial_step(2U, tick);
            break;
        case TutorialStepId::Electricity:
            update_utility(3U,
                metrics != nullptr ? metrics->power_facilities : 0U,
                metrics != nullptr ? metrics->power_lines : 0U,
                metrics != nullptr && metrics->power_network_connected,
                metrics != nullptr && metrics->power_external_supply_available,
                TutorialAction::ElectricityViewOpened);
            break;
        case TutorialStepId::Water:
            update_utility(4U,
                metrics != nullptr ? metrics->water_facilities : 0U,
                metrics != nullptr ? metrics->water_lines : 0U,
                metrics != nullptr && metrics->water_network_connected,
                metrics != nullptr && metrics->water_external_supply_available,
                TutorialAction::WaterViewOpened);
            break;
        case TutorialStepId::Sewage:
            update_utility(5U,
                metrics != nullptr ? metrics->sewage_facilities : 0U,
                metrics != nullptr ? metrics->sewage_lines : 0U,
                metrics != nullptr && metrics->sewage_network_connected,
                metrics != nullptr && metrics->sewage_external_treatment_available,
                TutorialAction::SewageViewOpened);
            break;
        case TutorialStepId::Residents:
            if (metrics != nullptr) {
                if (metrics->residential_construction_starts > 0U ||
                    metrics->residential_capacity > 0.0 || metrics->population > 0U)
                    tutorial_.progress_flags |= 1U;
                if (metrics->residential_capacity > 0.0 || metrics->population > 0U)
                    tutorial_.progress_flags |= 2U;
                if (metrics->population > 0U) tutorial_.progress_flags |= 4U;
            }
            tutorial_.substep = (tutorial_.progress_flags & 1U) == 0U ? 0U :
                (tutorial_.progress_flags & 2U) == 0U ? 1U :
                (tutorial_.progress_flags & 4U) == 0U ? 2U : 3U;
            if ((tutorial_.progress_flags & 7U) == 7U) complete_tutorial_step(6U, tick);
            break;
        case TutorialStepId::Inspection:
            if (observed(tutorial_, TutorialAction::EntityInspected))
                complete_tutorial_step(7U, tick);
            break;
        case TutorialStepId::DataViews:
            if (observed(tutorial_, TutorialAction::DataViewOpened))
                complete_tutorial_step(8U, tick);
            break;
        case TutorialStepId::Finance:
            if (observed(tutorial_, TutorialAction::FinanceOpened)) tutorial_.progress_flags |= 1U;
            if (observed(tutorial_, TutorialAction::FinanceTaxViewed)) tutorial_.progress_flags |= 2U;
            if (observed(tutorial_, TutorialAction::FinanceMaintenanceViewed)) tutorial_.progress_flags |= 4U;
            if (observed(tutorial_, TutorialAction::FinanceDebtViewed)) tutorial_.progress_flags |= 8U;
            if (observed(tutorial_, TutorialAction::FinanceClosed)) tutorial_.progress_flags |= 16U;
            tutorial_.substep = (tutorial_.progress_flags & 1U) == 0U ? 0U :
                (tutorial_.progress_flags & 2U) == 0U ? 1U :
                (tutorial_.progress_flags & 4U) == 0U ? 2U :
                (tutorial_.progress_flags & 8U) == 0U ? 3U : 4U;
            if ((tutorial_.progress_flags & 31U) == 31U) complete_tutorial_step(9U, tick);
            break;
        case TutorialStepId::Civic:
            if (metrics != nullptr && metrics->civic_facilities > 0U)
                complete_tutorial_step(10U, tick);
            break;
        case TutorialStepId::Rail:
            if (metrics != nullptr && metrics->rail_tracks > 0U) tutorial_.progress_flags |= 1U;
            if (metrics != nullptr && metrics->rail_depots > 0U) tutorial_.progress_flags |= 2U;
            if (metrics != nullptr && metrics->rail_services > 0U) tutorial_.progress_flags |= 4U;
            if (metrics != nullptr) tutorial_.rail_stations_built = static_cast<std::uint8_t>(
                std::min<std::uint64_t>(2U, metrics->rail_stations));
            tutorial_.substep = tutorial_.rail_stations_built < 2U ? 0U :
                (tutorial_.progress_flags & 2U) == 0U ? 1U :
                (tutorial_.progress_flags & 1U) == 0U ? 2U :
                (tutorial_.progress_flags & 4U) == 0U ? 3U : 4U;
            if ((tutorial_.progress_flags & 7U) == 7U && tutorial_.rail_stations_built >= 2U)
                complete_tutorial_step(11U, tick);
            break;
        case TutorialStepId::Complete: return;
        }
        if (tutorial_.current == before) return;
    }
}

void GameSession::complete_tutorial_step(std::size_t index, std::uint64_t tick) {
    if (!tutorial_.enabled || !tutorial_.active || tutorial_.completed || index >= tutorial_.completed_steps.size() ||
        index != static_cast<std::size_t>(tutorial_.current)) return;
    tutorial_.completed_steps[index] = true;
    const bool course_complete = index + 1U >= tutorial_step_count(rules_.tutorial_course);
    tutorial_.current = course_complete ? TutorialStepId::Complete :
        static_cast<TutorialStepId>(index + 1U);
    tutorial_.substep = 0U;
    tutorial_.progress_flags = 0U;
    tutorial_.rail_stations_built = 0U;
    if (course_complete) {
        tutorial_.completed = true;
        tutorial_.active = false;
        tutorial_.completed_tick = tick;
    }
}

bool GameSession::record_action(TutorialAction action, std::uint64_t simulation_tick, bool successful) {
    if (!successful || !tutorial_.enabled || !tutorial_.active || tutorial_.completed || tutorial_.skipped) return false;
    const auto before = tutorial_.current;
    const auto before_substep = tutorial_.substep;
    const auto before_flags = tutorial_.progress_flags;
    const auto before_stations = tutorial_.rail_stations_built;
    const auto before_observed = tutorial_.observed_actions;
    if (tutorial_action_survives_world_changes(action))
        tutorial_.observed_actions |= tutorial_action_bit(action);
    switch (tutorial_.current) {
    case TutorialStepId::Camera:
        if (action == TutorialAction::CameraPan) tutorial_.progress_flags |= 1U;
        else if (action == TutorialAction::CameraZoom) tutorial_.progress_flags |= 2U;
        else if (action == TutorialAction::CameraRotate) tutorial_.progress_flags |= 4U;
        tutorial_.substep = (tutorial_.progress_flags & 1U) == 0U ? 0U : (tutorial_.progress_flags & 2U) == 0U ? 1U : 2U;
        if ((tutorial_.progress_flags & 3U) == 3U) complete_tutorial_step(0U, simulation_tick);
        break;
    case TutorialStepId::Road:
        if (action == TutorialAction::RoadBuilt) complete_tutorial_step(1U, simulation_tick);
        break;
    case TutorialStepId::Zoning:
        if (action == TutorialAction::ZoneAppliedResidential) complete_tutorial_step(2U, simulation_tick);
        break;
    case TutorialStepId::Electricity:
        if (action == TutorialAction::ElectricityFacilityBuilt) tutorial_.progress_flags |= 1U;
        else if (action == TutorialAction::ElectricityLineBuilt) tutorial_.progress_flags |= 2U;
        tutorial_.substep = (tutorial_.progress_flags & 1U) == 0U ? 0U :
            (tutorial_.progress_flags & 2U) == 0U ? 1U : 2U;
        break;
    case TutorialStepId::Water:
        if (action == TutorialAction::WaterFacilityBuilt) tutorial_.progress_flags |= 1U;
        else if (action == TutorialAction::WaterLineBuilt) tutorial_.progress_flags |= 2U;
        tutorial_.substep = (tutorial_.progress_flags & 1U) == 0U ? 0U :
            (tutorial_.progress_flags & 2U) == 0U ? 1U : 2U;
        break;
    case TutorialStepId::Sewage:
        if (action == TutorialAction::SewageFacilityBuilt) tutorial_.progress_flags |= 1U;
        else if (action == TutorialAction::SewageLineBuilt) tutorial_.progress_flags |= 2U;
        tutorial_.substep = (tutorial_.progress_flags & 1U) == 0U ? 0U :
            (tutorial_.progress_flags & 2U) == 0U ? 1U : 2U;
        break;
    case TutorialStepId::Residents:
        if (action == TutorialAction::SimulationStarted || action == TutorialAction::SimulationSpeedChanged)
            tutorial_.progress_flags |= 8U;
        break;
    case TutorialStepId::Inspection:
        if (action == TutorialAction::EntityInspected) complete_tutorial_step(7U, simulation_tick);
        break;
    case TutorialStepId::DataViews:
        if (action == TutorialAction::DataViewOpened) complete_tutorial_step(8U, simulation_tick);
        break;
    case TutorialStepId::Finance:
        if (action == TutorialAction::FinanceOpened) tutorial_.progress_flags |= 1U;
        else if (action == TutorialAction::FinanceTaxViewed) tutorial_.progress_flags |= 2U;
        else if (action == TutorialAction::FinanceMaintenanceViewed) tutorial_.progress_flags |= 4U;
        else if (action == TutorialAction::FinanceDebtViewed) tutorial_.progress_flags |= 8U;
        else if (action == TutorialAction::FinanceClosed) tutorial_.progress_flags |= 16U;
        tutorial_.substep = (tutorial_.progress_flags & 1U) == 0U ? 0U :
            (tutorial_.progress_flags & 2U) == 0U ? 1U :
            (tutorial_.progress_flags & 4U) == 0U ? 2U :
            (tutorial_.progress_flags & 8U) == 0U ? 3U : 4U;
        break;
    case TutorialStepId::Civic:
        if (action == TutorialAction::CivicFacilityBuilt) complete_tutorial_step(10U, simulation_tick);
        break;
    case TutorialStepId::Rail:
        if (action == TutorialAction::RailTrackBuilt) tutorial_.progress_flags |= 1U;
        else if (action == TutorialAction::RailStationBuilt) tutorial_.rail_stations_built =
            static_cast<std::uint8_t>(std::min<std::uint32_t>(2U, static_cast<std::uint32_t>(tutorial_.rail_stations_built) + 1U));
        else if (action == TutorialAction::RailDepotBuilt) tutorial_.progress_flags |= 2U;
        else if (action == TutorialAction::RailServiceCreated && (tutorial_.progress_flags & 3U) == 3U && tutorial_.rail_stations_built >= 2U)
            tutorial_.progress_flags |= 4U;
        tutorial_.substep = tutorial_.rail_stations_built < 2U ? 0U :
            (tutorial_.progress_flags & 2U) == 0U ? 1U :
            (tutorial_.progress_flags & 1U) == 0U ? 2U :
            (tutorial_.progress_flags & 4U) == 0U ? 3U : 4U;
        if ((tutorial_.progress_flags & 7U) == 7U && tutorial_.rail_stations_built >= 2U)
            complete_tutorial_step(11U, simulation_tick);
        break;
    case TutorialStepId::Complete: break;
    }
    reconcile_tutorial(simulation_tick, nullptr);
    return tutorial_.current != before || tutorial_.substep != before_substep ||
        tutorial_.progress_flags != before_flags || tutorial_.rail_stations_built != before_stations ||
        tutorial_.observed_actions != before_observed;
}

void GameSession::skip_tutorial() noexcept {
    tutorial_.skipped = true;
    tutorial_.completed = true;
    tutorial_.active = false;
    tutorial_.current = TutorialStepId::Complete;
    tutorial_.completed_tick = last_tick_;
}

void GameSession::restart_tutorial(TutorialCourse course) noexcept {
    if (tutorial_.active) return;
    rules_.tutorial_enabled = true;
    rules_.tutorial_course = course;
    tutorial_ = {};
    tutorial_.enabled = true;
    tutorial_.active = true;
    tutorial_.started_tick = last_tick_;
}

EventModifier GameSession::effective_modifiers() const noexcept {
    EventModifier result{};
    for (const auto& event : active_events_) { result.demand += event.modifier.demand; result.export_capacity += event.modifier.export_capacity; result.unemployment += event.modifier.unemployment; result.construction_cost += event.modifier.construction_cost; result.maintenance_cost += event.modifier.maintenance_cost; }
    for (const auto& objective : objectives_) {
        if (!objective.completed || objective.required_sustained_ticks == 0U) continue;
        if (objective.type == ObjectiveType::ReachTransitRidership) result.demand += 0.05;
        else if (objective.type == ObjectiveType::ProvideServiceCoverage) result.construction_cost -= 0.08;
        else if (objective.type == ObjectiveType::ReduceCongestion) result.export_capacity += 0.08;
    }
    return result;
}

std::uint64_t GameSession::state_hash() const noexcept {
    std::uint64_t hash = 0xC0DE6A9EULL;
    hash=mix(hash,achievements_eligible_); hash=mix(hash,achievements_earned_);
    hash = mix(hash, static_cast<std::uint8_t>(rules_.mode)); hash = mix(hash, static_cast<std::uint8_t>(rules_.difficulty)); hash = mix(hash, calendar_.elapsed_ticks); hash = mix(hash, calendar_.year); hash = mix(hash, calendar_.month); hash = mix(hash, static_cast<std::uint8_t>(failure_state_)); hash = mix(hash, static_cast<std::uint8_t>(failure_cause_)); hash = mix(hash, failure_ticks_); hash = mix(hash, peak_population_); hash = mix(hash, crisis_recovering_); hash = mix(hash, event_sequence_); hash = mix(hash, static_cast<std::uint8_t>(demo_state_)); hash = mix(hash, demo_play_microseconds_);
    for (const auto& milestone : milestones_) { hash = mix(hash, static_cast<std::uint8_t>(milestone.id)); hash = mix(hash, milestone.completed); hash = mix(hash, milestone.completion_tick); }
    for (const auto unlock : unlocked_) hash = mix(hash, static_cast<std::uint8_t>(unlock));
    for (const auto& event : active_events_) { hash = mix(hash, event.id); hash = mix(hash, static_cast<std::uint8_t>(event.type)); hash = mix(hash, event.end_tick); hash = mix(hash, bits(event.modifier.demand)); hash = mix(hash, bits(event.trigger_value)); hash = mix(hash, bits(event.trigger_threshold)); hash = mix(hash, event.recovery_ticks); }
    for (const auto& objective : objectives_) { hash = mix(hash, static_cast<std::uint8_t>(objective.type)); hash = mix(hash, bits(objective.progress)); hash = mix(hash, objective.completed); hash = mix(hash, objective.sustained_ticks); hash = mix(hash, objective.completed_tick); }
    return hash;
}

GameSessionPersistentState GameSession::capture_persistent_state() const {
    return {rules_, start_, difficulty_config_, calendar_, last_tick_, event_sequence_, rng_state_, milestones_, unlocked_, active_events_, event_history_, objectives_, tutorial_, failure_state_, failure_ticks_, paused_for_critical_, demo_state_, started_, achievements_eligible_, achievements_earned_, failure_cause_, peak_population_, crisis_recovering_, demo_play_microseconds_};
}

bool GameSession::valid_state(std::string* error) const {
    const auto fail = [error](const char* message) { if (error != nullptr) *error = message; return false; };
    if ((achievements_earned_ & ~achievement_mask) != 0 ||
        (!achievements_eligible_ && achievements_earned_ != 0) ||
        (achievements_eligible_ && (rules_.mode != GameMode::Standard ||
            rules_.infinite_funds || rules_.unlock_all || start_.starting_cash_override >= 0.0)))
        return fail("invalid achievement state");
    if (static_cast<std::uint8_t>(rules_.mode) > static_cast<std::uint8_t>(GameMode::Demo) || static_cast<std::uint8_t>(rules_.difficulty) > static_cast<std::uint8_t>(Difficulty::Hard) || static_cast<std::uint8_t>(rules_.tutorial_course) > static_cast<std::uint8_t>(TutorialCourse::FirstCity)) return fail("invalid game mode, difficulty, or tutorial course");
    if (rules_.city_name.empty() || rules_.city_name.size() > 96U ||
        std::any_of(rules_.city_name.begin(), rules_.city_name.end(), [](unsigned char value) {
            return value < 0x20U || value == 0x7FU;
        })) return fail("invalid city name");
    if (rules_.ticks_per_month == 0U || rules_.months_per_year == 0U || calendar_.month == 0U || calendar_.month > rules_.months_per_year) return fail("invalid game calendar");
    if (milestones_.size() != 5U || objectives_.size() != 6U || active_events_.size() > 8U || event_history_.size() > maximum_event_history) return fail("invalid session collection size");
    for (const auto& milestone : milestones_) {
        if (static_cast<std::uint8_t>(milestone.id) > static_cast<std::uint8_t>(MilestoneId::Metropolis) ||
            !finite(milestone.progress) || milestone.progress < 0.0 || milestone.progress > 1.0)
            return fail("invalid milestone state");
    }
    const auto valid_event = [](const EventState& event) {
        return static_cast<std::uint8_t>(event.type) <= static_cast<std::uint8_t>(EventType::RegionalInflow) &&
            static_cast<std::uint8_t>(event.category) <= static_cast<std::uint8_t>(EventCategory::PositiveOpportunity) &&
            event.end_tick >= event.start_tick &&
            finite(event.modifier.demand) && finite(event.modifier.export_capacity) &&
            finite(event.modifier.unemployment) && finite(event.modifier.construction_cost) &&
            finite(event.modifier.maintenance_cost) && finite(event.trigger_value) &&
            finite(event.trigger_threshold);
    };
    for (const auto& event : active_events_) if (!valid_event(event)) return fail("invalid event state");
    for (const auto& entry : event_history_) if (!valid_event(entry.event)) return fail("invalid event history state");
    if (std::count_if(active_events_.begin(), active_events_.end(), [](const auto& event) {
            return adverse_category(event.category);
        }) > 1 || std::count_if(active_events_.begin(), active_events_.end(), [](const auto& event) {
            return !adverse_category(event.category);
        }) > 1) return fail("invalid simultaneous event state");
    if (std::any_of(unlocked_.begin(), unlocked_.end(), [](UnlockId id) {
            return !unlock_has_player_facing_feature(id);
        })) return fail("unlock has no player-facing feature");
    const double difficulty_values[]{difficulty_config_.starting_cash,
        difficulty_config_.construction_cost_multiplier, difficulty_config_.maintenance_cost_multiplier,
        difficulty_config_.tax_tolerance, difficulty_config_.demand_sensitivity,
        difficulty_config_.borrowing_multiplier, difficulty_config_.interest_multiplier,
        difficulty_config_.event_severity, difficulty_config_.recovery_assistance,
        difficulty_config_.milestone_multiplier};
    if (std::any_of(std::begin(difficulty_values),std::end(difficulty_values),
            [](double value) { return !finite(value); }) ||
        difficulty_config_.starting_cash < 0.0 || difficulty_config_.construction_cost_multiplier <= 0.0 ||
        difficulty_config_.maintenance_cost_multiplier <= 0.0 || difficulty_config_.event_severity < 0.0 ||
        difficulty_config_.recovery_assistance < 0.0) return fail("invalid difficulty configuration");
    if (static_cast<std::uint8_t>(failure_state_) > static_cast<std::uint8_t>(FailureState::Failed) || static_cast<std::uint8_t>(failure_cause_) > static_cast<std::uint8_t>(CrisisCause::PopulationLoss) || static_cast<std::uint8_t>(tutorial_.current) > static_cast<std::uint8_t>(TutorialStepId::Complete) || static_cast<std::uint8_t>(demo_state_) > static_cast<std::uint8_t>(DemoState::Ended)) return fail("invalid failure, tutorial, or demo state");
    if (demo_play_microseconds_ > demo_play_limit_microseconds ||
        (rules_.mode != GameMode::Demo && demo_play_microseconds_ != 0) ||
        (rules_.mode == GameMode::Demo && demo_state_ == DemoState::Active &&
            demo_play_microseconds_ == demo_play_limit_microseconds)) return fail("invalid demo play time");
    if (tutorial_.substep > 4U || tutorial_.rail_stations_built > 2U ||
        (tutorial_.completed && tutorial_.current != TutorialStepId::Complete) ||
        (tutorial_.active && (!tutorial_.enabled || tutorial_.completed || tutorial_.skipped))) return fail("invalid tutorial progress");
    for (const auto& objective : objectives_) {
        if (static_cast<std::uint8_t>(objective.type) >
                static_cast<std::uint8_t>(ObjectiveType::ReduceCongestion) ||
            !finite(objective.target) || !finite(objective.progress) ||
            (objective.type != ObjectiveType::MaintainBudget && objective.target <= 0.0) ||
            (objective.type == ObjectiveType::ReduceCongestion && objective.target >= 1.0) ||
            objective.progress < 0.0 || objective.progress > 1.0 ||
            objective.sustained_ticks > objective.required_sustained_ticks ||
            (objective.completed && objective.progress < 1.0))
            return fail("invalid objective state");
    }
    return true;
}

bool GameSession::restore_persistent_state(const GameSessionPersistentState& state, std::string* error) {
    auto restored = GameSession{state.rules, state.start}; restored.difficulty_config_ = state.difficulty_config; restored.calendar_ = state.calendar; restored.last_tick_ = state.last_tick; restored.event_sequence_ = state.event_sequence; restored.rng_state_ = state.rng_state; restored.milestones_ = state.milestones; restored.unlocked_ = state.unlocked; restored.unlocked_.erase(std::remove_if(restored.unlocked_.begin(), restored.unlocked_.end(), [](UnlockId id) { return !unlock_has_player_facing_feature(id); }), restored.unlocked_.end()); restored.active_events_ = state.active_events; restored.event_history_ = state.event_history; restored.objectives_ = state.objectives; restored.tutorial_ = state.tutorial; restored.failure_state_ = state.failure_state; restored.failure_cause_ = state.failure_cause; restored.failure_ticks_ = state.failure_ticks; restored.peak_population_ = state.peak_population; restored.crisis_recovering_ = state.crisis_recovering; restored.paused_for_critical_ = state.paused_for_critical; restored.demo_state_ = state.demo_state; restored.demo_play_microseconds_ = state.demo_play_microseconds; restored.started_ = state.started;
    bool kept_adverse = false;
    bool kept_opportunity = false;
    restored.active_events_.erase(std::remove_if(restored.active_events_.begin(),
        restored.active_events_.end(), [&](const EventState& event) {
            auto& kept = adverse_category(event.category) ? kept_adverse : kept_opportunity;
            if (kept) return true;
            kept = true;
            return false;
        }), restored.active_events_.end());
    restored.achievements_eligible_=state.achievements_eligible;
    restored.achievements_earned_=state.achievements_earned;
    if (!restored.valid_state(error)) return false;
    *this = std::move(restored); return true;
}

std::string_view GameSession::milestone_name(MilestoneId id) noexcept { constexpr std::array names{"Settlement", "Town", "City", "Regional Center", "Metropolis"}; return names[static_cast<std::size_t>(id)]; }
std::string_view GameSession::unlock_name(UnlockId id) noexcept { constexpr std::array names{"Local Street", "Residential", "Commercial", "Basic Electricity", "Basic Water", "Basic Sewage", "Collector", "Arterial", "Industrial", "Civic Services", "Rail", "Highway", "Rapid Rail", "Reserved (not available)", "Reserved (not available)", "Reserved (not available)", "Count"}; return names[static_cast<std::size_t>(id)]; }
bool GameSession::unlock_has_player_facing_feature(UnlockId id) noexcept {
    return static_cast<std::uint8_t>(id) <= static_cast<std::uint8_t>(UnlockId::RapidRail);
}
std::string_view GameSession::objective_name(ObjectiveType type) noexcept { constexpr std::array names{"Reach 5,000 residents", "Maintain healthy finances for 3 months", "Reach 2,500 jobs", "Maintain 80% service coverage for 3 months", "Maintain 500 rail riders per hour for 3 months", "Keep maximum road congestion at or below 70% for 3 months"}; return names[static_cast<std::size_t>(type)]; }
std::string_view GameSession::crisis_cause_name(CrisisCause cause) noexcept { constexpr std::array names{"No active crisis", "Fiscal stress exceeds 80% while cash is negative or expenditure is unfunded", "Debt exceeds four times revenue or 300M yen while fiscal stress exceeds 90%", "A developed city that reached 25 residents has fallen to zero population"}; return names[static_cast<std::size_t>(cause)]; }
std::string_view GameSession::crisis_response(CrisisCause cause) noexcept { constexpr std::array responses{"Continue monitoring finances, services and migration.", "Bring fiscal stress to at most 80%, or restore nonnegative cash with fully funded expenditure.", "Repay debt to the supported limit or bring fiscal stress to at most 90%.", "Check external access, vacant housing, reachable jobs and utility service, then restore population."}; return responses[static_cast<std::size_t>(cause)]; }
std::string_view GameSession::event_name(EventType type) noexcept { constexpr std::array names{"Regional Recession", "Industrial Boom", "Commercial Demand Shift", "Utility Capacity Incident", "Rail Disruption", "Major Road Disruption", "Migration Surge", "Population Decline", "Investment Boom", "Trade Opportunity", "Regional Migration Inflow"}; return names[static_cast<std::size_t>(type)]; }
bool GameSession::event_is_adverse(EventType type) noexcept {
    return type != EventType::IndustrialBoom && type != EventType::MigrationSurge &&
        type != EventType::InvestmentBoom && type != EventType::TradeOpportunity &&
        type != EventType::RegionalInflow;
}
std::string_view GameSession::event_cause(EventType type) noexcept {
    constexpr std::array causes{
        "Unemployment exceeded 14% at one of four event checks per city month.",
        "Employment exceeded 2,000 while unemployment stayed below 6%.",
        "Reserved event; the current simulation does not spawn it.",
        "Utility coverage fell below 55% in an established city.",
        "Reserved event; the current simulation does not spawn it.",
        "Maximum road volume/capacity exceeded 110%.",
        "Reserved event; the current simulation does not spawn it.",
        "Reserved event; the current simulation does not spawn it.",
        "Reserved event; the current simulation does not spawn it.",
        "Rail ridership exceeded 500 while road congestion stayed below 80%.",
        "Reserved event; the current simulation does not spawn it."};
    return causes[static_cast<std::size_t>(type)];
}
std::string_view GameSession::event_response(EventType type) noexcept {
    constexpr std::array responses{
        "Create reachable jobs; the event clears after unemployment is at most 10% for 0.25 city months.",
        "Use the temporary demand and export boost; it expires automatically.",
        "No current gameplay response is required.",
        "Reconnect or add utility capacity; the event clears after coverage reaches 75% for 0.25 city months.",
        "No current gameplay response is required.",
        "Add capacity or alternatives; the event clears after maximum congestion is at most 85% for 0.25 city months.",
        "No current gameplay response is required.",
        "No current gameplay response is required.",
        "No current gameplay response is required.",
        "Maintain the rail service to use the temporary trade boost; it expires automatically.",
        "No current gameplay response is required."};
    return responses[static_cast<std::size_t>(type)];
}
std::string_view GameSession::tutorial_instruction(TutorialStepId id) noexcept { constexpr std::array names{"Move the camera to survey the map", "Build a road", "Apply a zone", "Connect an electricity facility and line", "Connect a water facility and pipe", "Connect a sewage facility and pipe", "Wait for the first home and resident", "Inspect a building or road", "Open a Data View", "Open Finance", "Place a civic service", "Build rail and a station", "Tutorial complete"}; return names[static_cast<std::size_t>(id)]; }

} // namespace metroplex::game
