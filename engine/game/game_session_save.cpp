#include "engine/game/game_session_save.h"
#include "engine/core/path_suffix.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <limits>
#include <filesystem>
#include <utility>
#ifdef _WIN32
#include <Windows.h>
#endif

namespace metroplex::game {
namespace {
constexpr std::uint32_t kVersion = 12U;
constexpr std::array<char, 8> kMagic{'M', 'P', 'G', 'A', 'M', 'E', 'S', '1'};

template <typename T> bool write(std::ostream& out, const T& value) { out.write(reinterpret_cast<const char*>(&value), sizeof(value)); return static_cast<bool>(out); }
template <typename T> bool read(std::istream& in, T& value) { in.read(reinterpret_cast<char*>(&value), sizeof(value)); return static_cast<bool>(in); }
bool read(std::istream& in, bool& value) {
    static_assert(sizeof(bool) == sizeof(std::uint8_t), "session save bool layout changed");
    std::uint8_t raw{};
    if (!read(in, raw) || raw > 1U) return false;
    value = raw != 0U;
    return true;
}
bool write_string(std::ostream& out, const std::string& value) { if (value.size() > 4096U) return false; const auto size = static_cast<std::uint32_t>(value.size()); return write(out, size) && (out.write(value.data(), size), static_cast<bool>(out)); }
bool read_string(std::istream& in, std::string& value) { std::uint32_t size{}; if (!read(in, size) || size > 4096U) return false; value.resize(size); in.read(value.data(), size); return static_cast<bool>(in); }
template <typename E> bool write_enum(std::ostream& out, E value) { return write(out, static_cast<std::uint8_t>(value)); }
template <typename E> bool read_enum(std::istream& in, E& value) { std::uint8_t raw{}; if (!read(in, raw)) return false; value = static_cast<E>(raw); return true; }
bool write_modifier(std::ostream& out, const EventModifier& m) { return write(out, m.demand) && write(out, m.export_capacity) && write(out, m.unemployment) && write(out, m.construction_cost) && write(out, m.maintenance_cost); }
bool read_modifier(std::istream& in, EventModifier& m) { return read(in, m.demand) && read(in, m.export_capacity) && read(in, m.unemployment) && read(in, m.construction_cost) && read(in, m.maintenance_cost); }
bool write_event(std::ostream& out, const EventState& e) { return write_enum(out, e.type) && write_enum(out, e.category) && write(out, e.id) && write(out, e.start_tick) && write(out, e.end_tick) && write(out, e.severity) && write_modifier(out, e.modifier) && write(out, e.resolved) && write(out, e.trigger_value) && write(out, e.trigger_threshold) && write(out, e.recovery_ticks); }
bool read_event(std::istream& in, EventState& e, std::uint32_t version) {
    if (!(read_enum(in, e.type) && read_enum(in, e.category) && read(in, e.id) &&
        read(in, e.start_tick) && read(in, e.end_tick) && read(in, e.severity) &&
        read_modifier(in, e.modifier) && read(in, e.resolved))) return false;
    return version < 9U || (read(in, e.trigger_value) && read(in, e.trigger_threshold) &&
        read(in, e.recovery_ticks));
}
template <typename T, typename F> bool write_vector(std::ostream& out, const std::vector<T>& values, F fn) { if (values.size() > 256U) return false; const auto size = static_cast<std::uint32_t>(values.size()); if (!write(out, size)) return false; for (const auto& value : values) if (!fn(out, value)) return false; return true; }
template <typename T, typename F> bool read_vector(std::istream& in, std::vector<T>& values, F fn) { std::uint32_t size{}; if (!read(in, size) || size > 256U) return false; values.clear(); values.resize(size); for (auto& value : values) if (!fn(in, value)) return false; return true; }
bool fail(std::string* error, const char* message) { if (error != nullptr) *error = message; return false; }

bool write_metadata(std::ostream& out, const SaveMetadata& metadata) {
    return write_enum(out, metadata.product_edition) && write_enum(out, metadata.game_mode) &&
        write_string(out, metadata.build_version) && write(out, metadata.save_version);
}

bool read_metadata(std::istream& in, SaveMetadata& metadata) {
    return read_enum(in, metadata.product_edition) && read_enum(in, metadata.game_mode) &&
        read_string(in, metadata.build_version) && read(in, metadata.save_version);
}

bool atomic_replace(const std::filesystem::path& temporary, const std::filesystem::path& destination,
    const std::filesystem::path& backup, std::string* error) {
    std::error_code fs_error;
    const bool had_destination = std::filesystem::exists(destination, fs_error);
    fs_error.clear();
    if (!destination.parent_path().empty()) std::filesystem::create_directories(destination.parent_path(), fs_error);
    fs_error.clear();
    const auto valid_session = [](const std::filesystem::path& path) {
        GameSessionPersistentState state{};
        return load_game_session(path, state, nullptr, nullptr);
    };
    const bool destination_valid = had_destination && valid_session(destination);
    const bool backup_valid = !destination_valid && valid_session(backup);
    if (destination_valid || !backup_valid) {
        fs_error.clear();
        std::filesystem::copy_file(destination_valid ? destination : temporary, backup,
            std::filesystem::copy_options::overwrite_existing, fs_error);
        if (fs_error || !valid_session(backup)) return fail(error, "cannot create save backup");
    }
#ifdef _WIN32
    if (!MoveFileExW(temporary.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        std::filesystem::remove(temporary, fs_error);
        return fail(error, "cannot atomically replace save");
    }
#else
    fs_error.clear();
    std::filesystem::rename(temporary, destination, fs_error);
    if (fs_error) { std::filesystem::remove(temporary); return fail(error, "cannot atomically replace save"); }
#endif
    return true;
}
}

bool write_game_session(std::ostream& out, const GameSessionPersistentState& s, const SaveMetadata& supplied, std::string* error) {
    SaveMetadata metadata = supplied;
    metadata.game_mode = s.rules.mode;
    metadata.product_edition = s.rules.mode == GameMode::Demo ? ProductEdition::Demo : ProductEdition::Full;
    metadata.save_version = kVersion;
    if (!out.write(kMagic.data(), kMagic.size()) || !write(out, kVersion) || !write_metadata(out, metadata) || !write_enum(out, s.rules.mode) || !write_enum(out, s.rules.difficulty) || !write_string(out, s.rules.city_id) || !write_string(out, s.rules.city_name) || !write_string(out, s.rules.region_name) || !write(out, s.rules.seed) || !write(out, s.rules.start_year) || !write(out, s.rules.ticks_per_month) || !write(out, s.rules.months_per_year) || !write(out, s.rules.maximum_game_year) || !write(out, s.rules.maximum_elapsed_ticks) || !write(out, s.rules.auto_pause_critical) || !write(out, s.rules.tutorial_enabled) || !write_enum(out, s.rules.tutorial_course) || !write(out, s.rules.events_enabled)) return fail(error, "cannot write session rules");
    if (!write(out, s.start.starting_cash_override) || !write(out, s.start.initial_road_budget) || !write(out, s.start.initial_utility_budget) || !write(out, s.start.initial_zone_budget) || !write(out, s.start.initial_civic_budget) || !write(out, s.start.external_connection_access)) return fail(error, "cannot write start configuration");
    const double difficulty_values[] = {s.difficulty_config.starting_cash, s.difficulty_config.construction_cost_multiplier, s.difficulty_config.maintenance_cost_multiplier, s.difficulty_config.tax_tolerance, s.difficulty_config.demand_sensitivity, s.difficulty_config.borrowing_multiplier, s.difficulty_config.interest_multiplier, s.difficulty_config.event_severity, s.difficulty_config.recovery_assistance, s.difficulty_config.milestone_multiplier};
    for (const auto value : difficulty_values) if (!write(out, value)) return fail(error, "cannot write difficulty"); if (!write(out, s.difficulty_config.failure_grace_period)) return fail(error, "cannot write difficulty");
    if (!write(out, s.calendar.elapsed_ticks) || !write(out, s.calendar.year) || !write(out, s.calendar.month) || !write(out, s.last_tick) || !write(out, s.event_sequence) || !write(out, s.rng_state)) return fail(error, "cannot write calendar");
    if (!write_vector(out, s.milestones, [](auto& o, const MilestoneState& m) { return write_enum(o, m.id) && write(o, m.completed) && write(o, m.completion_tick) && write(o, m.progress); })) return fail(error, "cannot write milestones");
    if (!write_vector(out, s.unlocked, [](auto& o, UnlockId id) { return write_enum(o, id); })) return fail(error, "cannot write unlocks");
    if (!write_vector(out, s.active_events, write_event)) return fail(error, "cannot write events");
    if (!write_vector(out, s.event_history, [](auto& o, const EventHistoryEntry& h) { return write_event(o, h.event) && write(o, h.resolved_tick); })) return fail(error, "cannot write history");
    if (!write_vector(out, s.objectives, [](auto& o, const ObjectiveState& objective) { return write_enum(o, objective.type) && write(o, objective.target) && write(o, objective.progress) && write(o, objective.completed) && write(o, objective.required_sustained_ticks) && write(o, objective.sustained_ticks) && write(o, objective.completed_tick); })) return fail(error, "cannot write objectives");
    if (!write_enum(out, s.tutorial.current) || !write(out, s.tutorial.enabled) || !write(out, s.tutorial.skipped) || !write(out, s.tutorial.completed) || !write(out, s.tutorial.started_tick) || !write(out, s.tutorial.completed_tick)) return fail(error, "cannot write tutorial");
    for (const auto value : s.tutorial.completed_steps) if (!write(out, value)) return fail(error, "cannot write tutorial steps");
    if (!write(out, s.tutorial.substep) || !write(out, s.tutorial.active) || !write(out, s.tutorial.progress_flags) || !write(out, s.tutorial.rail_stations_built) || !write(out, s.tutorial.observed_actions)) return fail(error, "cannot write tutorial progress");
    // Keep the v11 tail byte for compatibility; the removed pacing mode is
    // always written as the original speed and no longer affects game rules.
    return write_enum(out, s.failure_state) && write(out, s.failure_ticks) && write(out, s.paused_for_critical) && write_enum(out, s.demo_state) && write(out, s.started) && write(out,s.achievements_eligible) && write(out,s.achievements_earned) && write_enum(out, s.failure_cause) && write(out, s.peak_population) && write(out, s.crisis_recovering) && write(out, s.demo_play_microseconds) && write(out, std::uint8_t{0}) && write(out, s.rules.infinite_funds) && write(out, s.rules.unlock_all);
}

bool save_game_session(std::ostream& out, const GameSessionPersistentState& state, std::string* error, const SaveMetadata& metadata) {
    GameSession validator;
    if (!validator.restore_persistent_state(state, error)) return false;
    return write_game_session(out, state, metadata, error);
}

bool save_game_session(const std::filesystem::path& path, const GameSessionPersistentState& state, std::string* error, const SaveMetadata& metadata) {
    GameSession validator;
    if (!validator.restore_persistent_state(state, error)) return false;
    std::error_code directory_error;
    if (!path.parent_path().empty()) std::filesystem::create_directories(path.parent_path(), directory_error);
    if (directory_error) return fail(error, "cannot create save directory");
    const auto temporary = core::path_with_suffix(path, ".tmp");
    const auto backup = core::path_with_suffix(path, ".bak");
    std::error_code fs_error; std::filesystem::remove(temporary, fs_error);
    bool written = false;
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        written = out && write_game_session(out, state, metadata, error);
        out.flush(); out.close();
        written = written && static_cast<bool>(out);
    }
    if (!written) { std::filesystem::remove(temporary, fs_error); return fail(error, "cannot write session save"); }
    GameSessionPersistentState round_trip{}; SaveMetadata ignored{};
    if (!load_game_session(temporary, round_trip, error, &ignored)) { std::filesystem::remove(temporary, fs_error); return false; }
    return atomic_replace(temporary, path, backup, error);
}

bool load_game_session(const std::filesystem::path& path, GameSessionPersistentState& s, std::string* error, SaveMetadata* metadata_out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return fail(error, "cannot open session save");
    return load_game_session(in, s, error, metadata_out);
}

bool load_game_session(std::istream& in, GameSessionPersistentState& destination, std::string* error, SaveMetadata* metadata_out) {
    // Decode and validate in isolation; neither a truncated stream nor an
    // invalid enum may partially overwrite the caller's current session.
    GameSessionPersistentState s{};
    std::array<char, 8> magic{}; std::uint32_t version{};
    if (!in.read(magic.data(), magic.size()) || magic != kMagic)
        return fail(error, "invalid session save header");
    if (!read(in, version)) return fail(error, "truncated session save version");
    if (version < 1U || version > kVersion)
        return fail(error, "unsupported session save version");
    SaveMetadata metadata{};
    if (version >= 2U && !read_metadata(in, metadata)) return fail(error, "invalid save metadata");
    if (version == 1U) { metadata.save_version = 1U; metadata.build_version = "legacy"; }
    if (!read_enum(in, s.rules.mode) || !read_enum(in, s.rules.difficulty) ||
        (version >= 4U && !read_string(in, s.rules.city_id)) ||
        !read_string(in, s.rules.city_name) || !read_string(in, s.rules.region_name) || !read(in, s.rules.seed) || !read(in, s.rules.start_year) || !read(in, s.rules.ticks_per_month) || !read(in, s.rules.months_per_year) || !read(in, s.rules.maximum_game_year) || (version >= 2U && !read(in, s.rules.maximum_elapsed_ticks)) || !read(in, s.rules.auto_pause_critical) || !read(in, s.rules.tutorial_enabled)) return fail(error, "invalid session rules");
    if (version >= 5U) {
        if (!read_enum(in, s.rules.tutorial_course)) return fail(error, "invalid tutorial course");
    } else {
        s.rules.tutorial_course = TutorialCourse::FirstCity;
    }
    if (!read(in, s.rules.events_enabled)) return fail(error, "invalid session rules");
    if (!read(in, s.start.starting_cash_override) || !read(in, s.start.initial_road_budget) || !read(in, s.start.initial_utility_budget) || !read(in, s.start.initial_zone_budget) || !read(in, s.start.initial_civic_budget) || !read(in, s.start.external_connection_access)) return fail(error, "invalid start configuration");
    double* difficulty_values[] = {&s.difficulty_config.starting_cash, &s.difficulty_config.construction_cost_multiplier, &s.difficulty_config.maintenance_cost_multiplier, &s.difficulty_config.tax_tolerance, &s.difficulty_config.demand_sensitivity, &s.difficulty_config.borrowing_multiplier, &s.difficulty_config.interest_multiplier, &s.difficulty_config.event_severity, &s.difficulty_config.recovery_assistance, &s.difficulty_config.milestone_multiplier};
    for (auto* value : difficulty_values) if (!read(in, *value)) return fail(error, "invalid difficulty"); if (!read(in, s.difficulty_config.failure_grace_period)) return fail(error, "invalid difficulty");
    if (!read(in, s.calendar.elapsed_ticks) || !read(in, s.calendar.year) || !read(in, s.calendar.month) || !read(in, s.last_tick) || !read(in, s.event_sequence) || !read(in, s.rng_state)) return fail(error, "invalid calendar");
    if (!read_vector(in, s.milestones, [](auto& i, MilestoneState& m) { return read_enum(i, m.id) && read(i, m.completed) && read(i, m.completion_tick) && read(i, m.progress); })) return fail(error, "invalid milestones");
    if (!read_vector(in, s.unlocked, [](auto& i, UnlockId& id) { return read_enum(i, id); })) return fail(error, "invalid unlocks");
    if (!read_vector(in, s.active_events, [version](auto& i, EventState& event) { return read_event(i, event, version); })) return fail(error, "invalid events");
    if (!read_vector(in, s.event_history, [version](auto& i, EventHistoryEntry& h) { return read_event(i, h.event, version) && read(i, h.resolved_tick); })) return fail(error, "invalid history");
    if (!read_vector(in, s.objectives, [version](auto& i, ObjectiveState& objective) {
            if (!(read_enum(i, objective.type) && read(i, objective.target) && read(i, objective.progress) && read(i, objective.completed))) return false;
            return version < 6U || (read(i, objective.required_sustained_ticks) && read(i, objective.sustained_ticks) && read(i, objective.completed_tick));
        })) return fail(error, "invalid objectives");
    if (version < 6U) {
        for (auto& objective : s.objectives) {
            // Older builds could persist a completed objective with its last
            // sampled progress below 1.0. Version 6 validates completion and
            // adds sustained programme state, so normalize that legacy shape
            // before GameSession validates the migrated save.
            if (objective.completed) objective.progress = 1.0;
            else if (objective.progress < 0.0) objective.progress = 0.0;
            else if (objective.progress > 1.0) objective.progress = 1.0;
            if (objective.type == ObjectiveType::ProvideServiceCoverage ||
                objective.type == ObjectiveType::ReachTransitRidership ||
                objective.type == ObjectiveType::ReduceCongestion) {
                objective.required_sustained_ticks = s.rules.ticks_per_month * 3ULL;
                objective.sustained_ticks = objective.completed ?
                    objective.required_sustained_ticks : 0U;
                objective.completed_tick = objective.completed ? s.last_tick : 0U;
            }
        }
    }
    if (version < 9U) {
        for (auto& objective : s.objectives) {
            if (objective.type != ObjectiveType::MaintainBudget) continue;
            objective.required_sustained_ticks =
                static_cast<std::uint64_t>((std::max)(1U, s.rules.ticks_per_month)) * 3ULL;
            objective.sustained_ticks = objective.completed ?
                objective.required_sustained_ticks : 0U;
            if (objective.completed && objective.completed_tick == 0U)
                objective.completed_tick = s.last_tick;
        }
    }
    if (!read_enum(in, s.tutorial.current) || !read(in, s.tutorial.enabled) || !read(in, s.tutorial.skipped) || !read(in, s.tutorial.completed) || !read(in, s.tutorial.started_tick) || !read(in, s.tutorial.completed_tick)) return fail(error, "invalid tutorial");
    for (auto& value : s.tutorial.completed_steps) if (!read(in, value)) return fail(error, "invalid tutorial steps");
    if (version >= 3U) {
        if (!read(in, s.tutorial.substep) || !read(in, s.tutorial.active) || !read(in, s.tutorial.progress_flags) || !read(in, s.tutorial.rail_stations_built)) return fail(error, "invalid tutorial progress");
    } else {
        s.tutorial.substep = 0U;
        s.tutorial.active = s.tutorial.enabled && !s.tutorial.completed && !s.tutorial.skipped;
        s.tutorial.progress_flags = 0U;
        s.tutorial.rail_stations_built = 0U;
    }
    if (version >= 8U) {
        if (!read(in, s.tutorial.observed_actions)) return fail(error, "invalid tutorial action history");
    } else {
        s.tutorial.observed_actions = 0U;
    }
    if (!read_enum(in, s.failure_state) || !read(in, s.failure_ticks) || !read(in, s.paused_for_critical) || (version >= 2U ? !read_enum(in, s.demo_state) : (s.demo_state = s.rules.mode == GameMode::Demo ? DemoState::Active : DemoState::NotApplicable, false)) || !read(in, s.started)) return fail(error, "invalid failure state");
    s.achievements_eligible=false; s.achievements_earned=0;
    if(version>=7U && (!read(in,s.achievements_eligible) || !read(in,s.achievements_earned))) return fail(error,"invalid achievement state");
    s.failure_cause = FailureState::Healthy == s.failure_state ? CrisisCause::None : CrisisCause::Insolvency;
    s.peak_population = 0U;
    s.crisis_recovering = false;
    if (version >= 9U && (!read_enum(in, s.failure_cause) || !read(in, s.peak_population) ||
        !read(in, s.crisis_recovering))) return fail(error, "invalid crisis state");
    if (version >= 10U) {
        if (!read(in, s.demo_play_microseconds)) return fail(error, "invalid demo play time");
    } else if (s.rules.mode == GameMode::Demo) {
        // Earlier saves only recorded accelerated city ticks. Preserve their
        // already-consumed fraction; the original wall-clock time is unknowable.
        const auto old_limit = s.rules.maximum_elapsed_ticks != 0U ?
            s.rules.maximum_elapsed_ticks :
            static_cast<std::uint64_t>(realtime_simulation_ticks_per_second) * 60U * 60U;
        const auto consumed = (std::min)(s.calendar.elapsed_ticks, old_limit);
        s.demo_play_microseconds = s.demo_state == DemoState::Active ?
            static_cast<std::uint64_t>(static_cast<long double>(consumed) /
                static_cast<long double>(old_limit) * demo_play_limit_microseconds) :
            demo_play_limit_microseconds;
        if (s.demo_play_microseconds >= demo_play_limit_microseconds &&
            s.demo_state == DemoState::Active) s.demo_state = DemoState::Ending;
    } else {
        s.demo_play_microseconds = 0U;
    }
    // Accept either historical v11 mode, then discard it. Every loaded city
    // uses only the player's speed buttons, including saves made in city mode.
    std::uint8_t legacy_time_mode{};
    if (version >= 11U && (!read(in, legacy_time_mode) || legacy_time_mode > 1U))
        return fail(error, "invalid legacy time simulation mode");
    s.rules.infinite_funds = false; s.rules.unlock_all = false;
    if (version >= 12U && (!read(in, s.rules.infinite_funds) || !read(in, s.rules.unlock_all)))
        return fail(error, "invalid world options");
    GameSession validator;
    if (!validator.restore_persistent_state(s, error)) return false;
    if (metadata_out != nullptr) { metadata.game_mode = s.rules.mode; metadata.product_edition = s.rules.mode == GameMode::Demo ? ProductEdition::Demo : ProductEdition::Full; *metadata_out = metadata; }
    destination = std::move(s);
    return true;
}

bool save_game_session(const std::filesystem::path& path, const GameSessionPersistentState& state, std::string* error) {
    return save_game_session(path, state, error, SaveMetadata{});
}

bool load_game_session(const std::filesystem::path& path, GameSessionPersistentState& state, std::string* error) {
    return load_game_session(path, state, error, nullptr);
}
} // namespace metroplex::game
