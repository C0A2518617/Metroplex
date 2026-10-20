#pragma once
#include <cmath>
#include <cstdint>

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
    NonMonotonicTick, NonSequentialMonth, WrongMonthBoundary, HoldPopulationLost
};

struct RunConfig {
    std::uint64_t world_seed = seed;
    WorldPreset preset = WorldPreset::Standard;
    Difficulty difficulty = Difficulty::Normal;
    // Adapter must derive these from the real NewGame path and initial world.
    bool from_normal_new_game = false;
    bool initially_blank = false;
};

struct Sample {
    std::uint64_t tick = 0;
    std::uint32_t month = 0; // Number of completed 2400-tick months.
    double population = 0;
    double completed_housing_people_capacity = 0;
    double cash = 0;
    double monthly_balance = 0;
    std::uint64_t road_commands = 0;
    std::uint64_t zone_commands = 0;
    std::uint64_t forbidden_commands = 0;
    std::uint64_t public_player_facilities = 0;
    bool input_complete = false;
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
        if (state_.phase == Phase::Growth) {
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
    std::uint64_t input_road_commands_ = 0;
    std::uint64_t input_zone_commands_ = 0;
    [[nodiscard]] Error common_error(const Sample& sample) const noexcept {
        if (!std::isfinite(sample.population) || !std::isfinite(sample.completed_housing_people_capacity) ||
            !std::isfinite(sample.cash) || !std::isfinite(sample.monthly_balance)) return Error::NonFinite;
        if (sample.population < 0 || sample.completed_housing_people_capacity < 0)
            return Error::NegativePopulationOrCapacity;
        if (sample.population > sample.completed_housing_people_capacity) return Error::HousingCapacityExceeded;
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
