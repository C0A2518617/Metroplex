#pragma once
#include <cmath>
#include <cstdint>
#include <array>
#include <algorithm>

// Observation only. This header has no access to game state or command dispatch.
namespace metroplex::tenk_gate {
inline constexpr std::uint64_t seed = 0x54454E4B4E4F524DULL;
inline constexpr std::uint32_t target_population = 10000;
inline constexpr std::uint32_t growth_budget_months = 120;
inline constexpr std::uint32_t required_hold_months = 12;
inline constexpr std::uint64_t ticks_per_month = 2400;
inline constexpr std::uint64_t progress_tick_interval = 240;

enum class WorldPreset { Standard, Other };
enum class Difficulty { Normal, Other };
enum class Phase { NotStarted, Input, Growth, Hold, Finished };
enum class Verdict { Running, Pass, Fail, NotReached };
enum class Error {
    None, AlreadyStarted, NotStarted, AfterTerminal, Configuration,
    InitialNotBlank, InputNotComplete, InputAlreadyComplete, InputTimeAdvanced,
    MissingRoadsOrZones, NonFinite, NegativePopulationOrCapacity,
    HousingCapacityExceeded, PlayerFacility, ForbiddenCommand, CounterRollback, PostInputCommand,
    NonMonotonicTick, NonSequentialMonth, WrongMonthBoundary, HoldPopulationLost, PopulationFlowInvalid
};

struct RunConfig {
    std::uint64_t world_seed = seed;
    WorldPreset preset = WorldPreset::Standard;
    Difficulty difficulty = Difficulty::Normal;
    // Adapter must derive these from the real NewGame path and initial world.
    bool from_normal_new_game = false;
    bool initially_blank = false;
    bool require_population_flow = false;
    // Expansion diagnostics retain validation but do not use the fixed gate deadline.
    bool diagnostic = false;
};

// Authoritative monthly demographic ledger, observed without changing it.
struct PopulationFlow {
    std::uint64_t month_index = 0, population_before = 0, population_after = 0;
    std::uint64_t births = 0, deaths = 0, in_migration = 0, out_migration = 0;
    bool reconciled = true, fully_tracked = true;
};

struct Sample {
    std::uint64_t tick = 0;
    std::uint32_t month = 0; // Number of completed 2400-tick months.
    double population = 0;
    double completed_housing_people_capacity = 0;
    double cash = 0;
    double monthly_balance = 0;
    bool capital_subsidy_enabled = false;
    double facility_subsidy_total = 0;
    bool local_allocation_enabled = false;
    bool local_allocation_holdings = false;
    double local_allocation_amount = 0;
    double local_allocation_standard_expenditure = 0;
    double local_allocation_standard_revenue_counted = 0;
    std::uint64_t road_commands = 0;
    std::uint64_t zone_commands = 0;
    std::uint64_t forbidden_commands = 0;
    std::uint64_t public_player_facilities = 0;
    bool input_complete = false;
    bool population_flow_tracked = false;
    PopulationFlow population_flow{};
};

struct Checkpoint {
    Phase phase = Phase::NotStarted;
    Verdict verdict = Verdict::Running;
    Error error = Error::None;
    std::uint64_t last_tick = 0;
    std::uint32_t completed_months = 0;
    std::uint32_t reached_month = 0; // 0 means never reached on a monthly sample.
    std::uint32_t held_months = 0;
    std::uint32_t growth_months = 0;
    Sample last_accepted_sample{};
};

struct Result {
    bool accepted = false;
    bool emit_progress = false;
    bool write_checkpoint = false;
    Checkpoint checkpoint{};
};

class Controller {
public:
    [[nodiscard]] const Checkpoint& checkpoint() const noexcept { return state_; }

    [[nodiscard]] Result start(const RunConfig& config, const Sample& initial) noexcept {
        if (state_.phase != Phase::NotStarted) return reject(Error::AlreadyStarted);
        if (config.world_seed != seed || config.preset != WorldPreset::Standard ||
            config.difficulty != Difficulty::Normal || !config.from_normal_new_game ||
            !config.initially_blank) return reject(Error::Configuration);
        population_flow_required_ = config.require_population_flow || initial.population_flow_tracked;
        diagnostic_ = config.diagnostic;
        if (const auto error = common_error(initial); error != Error::None) return reject(error);
        if (initial.tick != 0 || initial.month != 0 || initial.population != 0 ||
            initial.completed_housing_people_capacity != 0 || initial.road_commands != 0 ||
            initial.zone_commands != 0 || initial.input_complete) return reject(Error::InitialNotBlank);
        state_.phase = Phase::Input;
        accept_sample(initial);
        return accepted(true, true);
    }

    // The sole permitted repeated-tick observation: commands are entered while
    // simulation remains paused at tick0. Neither call advances the game.
    [[nodiscard]] Result finish_input(const Sample& input) noexcept {
        if (state_.phase == Phase::NotStarted) return reject(Error::NotStarted);
        if (state_.phase == Phase::Finished) return reject(Error::AfterTerminal);
        if (state_.phase != Phase::Input) return reject(Error::InputAlreadyComplete);
        if (const auto error = common_error(input); error != Error::None) return reject(error);
        if (input.tick != 0 || input.month != 0) return reject(Error::InputTimeAdvanced);
        if (!input.input_complete) return reject(Error::InputNotComplete);
        if (input.population != 0 || input.completed_housing_people_capacity != 0)
            return reject(Error::InitialNotBlank);
        if (input.road_commands == 0 || input.zone_commands == 0)
            return reject(Error::MissingRoadsOrZones);
        input_road_commands_ = input.road_commands;
        input_zone_commands_ = input.zone_commands;
        state_.phase = Phase::Growth;
        accept_sample(input);
        return accepted(true, true);
    }

    // Optional intermediate observations. Boundary ticks must instead be passed
    // once to observe_month, so a tick and month cannot double-count one instant.
    [[nodiscard]] Result observe_tick(const Sample& sample) noexcept {
        if (const auto error = observation_error(sample); error != Error::None) return reject(error);
        if (sample.tick <= state_.last_tick) return reject(Error::NonMonotonicTick);
        if (sample.month != state_.completed_months) return reject(Error::NonSequentialMonth);
        const auto next_boundary = (std::uint64_t(state_.completed_months) + 1) * ticks_per_month;
        if (sample.tick >= next_boundary) return reject(Error::WrongMonthBoundary);
        accept_sample(sample);
        if (state_.phase == Phase::Hold && sample.population < target_population) {
            // Keep the actual valid low-population tick. Later recovery at a
            // month boundary cannot erase a break in continuous observed hold.
            state_.phase = Phase::Finished;
            state_.verdict = Verdict::Fail;
            state_.error = Error::HoldPopulationLost;
            return accepted(true, true);
        }
        return accepted(sample.tick % progress_tick_interval == 0, false);
    }

    // Required once per month: no interpolation, skipped months or repeated data.
    [[nodiscard]] Result observe_month(const Sample& sample) noexcept {
        if (const auto error = observation_error(sample); error != Error::None) return reject(error);
        if (sample.tick <= state_.last_tick) return reject(Error::NonMonotonicTick);
        if (sample.month != state_.completed_months + 1) return reject(Error::NonSequentialMonth);
        if (sample.tick != std::uint64_t(sample.month) * ticks_per_month)
            return reject(Error::WrongMonthBoundary);
        accept_sample(sample);
        state_.completed_months = sample.month;
        if (diagnostic_) {
            state_.growth_months = sample.month;
        } else if (state_.phase == Phase::Growth) {
            state_.growth_months = sample.month;
            if (sample.population >= target_population) {
                state_.reached_month = sample.month;
                state_.held_months = 0; // Reaching month is not a held month.
                state_.phase = Phase::Hold;
            } else if (sample.month == growth_budget_months) {
                state_.verdict = Verdict::NotReached;
                state_.phase = Phase::Finished;
            }
        } else {
            if (sample.population < target_population) {
                // A well-formed real observation can fail the economic gate.
                // Keep that observed month as evidence, unlike malformed input.
                state_.verdict = Verdict::Fail;
                state_.error = Error::HoldPopulationLost;
                state_.phase = Phase::Finished;
                return accepted(true, true);
            }
            ++state_.held_months;
            if (state_.held_months == required_hold_months) {
                state_.verdict = Verdict::Pass;
                state_.phase = Phase::Finished;
            }
        }
        return accepted(true, true);
    }

private:
    Checkpoint state_{};
    bool population_flow_required_ = false;
    bool diagnostic_ = false;
    static bool reconciles(std::uint64_t before, std::uint64_t after,
        std::uint64_t births, std::uint64_t deaths, std::uint64_t arrivals, std::uint64_t departures) noexcept {
        std::array<std::uint64_t,3> left{before,births,arrivals}, right{after,deaths,departures};
        for (auto& a:left) for (auto& b:right) { const auto n=std::min(a,b);a-=n;b-=n; }
        return std::all_of(left.begin(),left.end(),[](auto n){return n==0;}) &&
            std::all_of(right.begin(),right.end(),[](auto n){return n==0;});
    }
    [[nodiscard]] Error population_error(const Sample& sample) const noexcept {
        if (!sample.population_flow_tracked) {
            if (population_flow_required_ || state_.last_accepted_sample.population_flow_tracked)
                return Error::PopulationFlowInvalid;
            return sample.population > sample.completed_housing_people_capacity ?
                Error::HousingCapacityExceeded : Error::None;
        }
        const auto& flow=sample.population_flow;
        constexpr double exact_integer_limit=9007199254740991.0;
        if (!flow.reconciled || !flow.fully_tracked || sample.population>exact_integer_limit ||
            std::floor(sample.population)!=sample.population ||
            flow.month_index!=(sample.tick==0?0:(sample.tick-1)/ticks_per_month) ||
            static_cast<std::uint64_t>(sample.population)!=flow.population_after ||
            !reconciles(flow.population_before,flow.population_after,flow.births,flow.deaths,
                flow.in_migration,flow.out_migration)) return Error::PopulationFlowInvalid;
        const auto& prior=state_.last_accepted_sample;
        PopulationFlow previous{};
        if (state_.phase==Phase::NotStarted || state_.phase==Phase::Input) {
            if (flow.population_before || flow.population_after || flow.births || flow.deaths ||
                flow.in_migration || flow.out_migration) return Error::PopulationFlowInvalid;
        } else {
            if (!prior.population_flow_tracked) return Error::PopulationFlowInvalid;
            if (flow.month_index==prior.population_flow.month_index) {
                previous=prior.population_flow;
                if (flow.population_before!=previous.population_before) return Error::PopulationFlowInvalid;
            } else if (flow.month_index==prior.population_flow.month_index+1 &&
                prior.tick%ticks_per_month==0 && flow.population_before==prior.population_flow.population_after) {
                previous.population_after=flow.population_before;
            } else return Error::PopulationFlowInvalid;
        }
        if (flow.births<previous.births || flow.deaths<previous.deaths ||
            flow.in_migration<previous.in_migration || flow.out_migration<previous.out_migration)
            return Error::PopulationFlowInvalid;
        const auto births=flow.births-previous.births, deaths=flow.deaths-previous.deaths;
        const auto arrivals=flow.in_migration-previous.in_migration, departures=flow.out_migration-previous.out_migration;
        if (!reconciles(previous.population_after,flow.population_after,births,deaths,arrivals,departures))
            return Error::PopulationFlowInvalid;
        // Only newly recorded births can explain newly observed overcrowding.
        // Existing birth overcrowding may persist; demolitions and arrivals
        // cannot create an extra allowance or spend an old birth a second time.
        const auto old_excess=std::max(0.0,prior.population-prior.completed_housing_people_capacity);
        const auto excess=std::max(0.0,sample.population-sample.completed_housing_people_capacity);
        // An expanding city can have birth overcrowding in one chunk and
        // real vacant homes in another. The adapter supplies the ordinary
        // migration system, which caps arrivals by completed vacant dwellings
        // per chunk. A city-wide count cannot disprove those local vacancies.
        // This diagnostic is not an acceptance certificate: keep the fixed
        // gate's stronger aggregate condition unchanged.
        const auto permitted_increase=static_cast<double>(births) +
            (diagnostic_ ? static_cast<double>(arrivals) : 0.0);
        if (excess>old_excess+permitted_increase ||
            (!diagnostic_ && arrivals>0 && sample.population-static_cast<double>(births)+static_cast<double>(deaths)>sample.completed_housing_people_capacity))
            return Error::HousingCapacityExceeded;
        return Error::None;
    }
    std::uint64_t input_road_commands_ = 0;
    std::uint64_t input_zone_commands_ = 0;
    [[nodiscard]] Error common_error(const Sample& sample) const noexcept {
        if (!std::isfinite(sample.population) || !std::isfinite(sample.completed_housing_people_capacity) ||
            !std::isfinite(sample.cash) || !std::isfinite(sample.monthly_balance)) return Error::NonFinite;
        if (sample.population < 0 || sample.completed_housing_people_capacity < 0)
            return Error::NegativePopulationOrCapacity;
        if (const auto error=population_error(sample);error!=Error::None) return error;
        if (sample.public_player_facilities != 0) return Error::PlayerFacility;
        if (sample.forbidden_commands != 0) return Error::ForbiddenCommand;
        if (sample.road_commands < state_.last_accepted_sample.road_commands ||
            sample.zone_commands < state_.last_accepted_sample.zone_commands) return Error::CounterRollback;
        if ((state_.phase == Phase::Growth || state_.phase == Phase::Hold) &&
            (sample.road_commands != input_road_commands_ || sample.zone_commands != input_zone_commands_))
            return Error::PostInputCommand;
        return Error::None;
    }
    [[nodiscard]] Error observation_error(const Sample& sample) const noexcept {
        if (state_.phase == Phase::NotStarted) return Error::NotStarted;
        if (state_.phase == Phase::Finished) return Error::AfterTerminal;
        if (state_.phase == Phase::Input || !sample.input_complete) return Error::InputNotComplete;
        return common_error(sample);
    }
    void accept_sample(const Sample& sample) noexcept {
        state_.last_tick = sample.tick;
        state_.last_accepted_sample = sample;
    }
    [[nodiscard]] Result accepted(bool progress, bool checkpoint) const noexcept {
        return {true, progress, checkpoint, state_};
    }
    [[nodiscard]] Result reject(Error error) noexcept {
        // An invalid call/sample can never be ignored to recover an acceptance
        // certificate. In particular, data after PASS invalidates that run.
        state_.phase = Phase::Finished;
        state_.verdict = Verdict::Fail;
        state_.error = error;
        return {false, true, true, state_};
    }
};
} // namespace metroplex::tenk_gate
