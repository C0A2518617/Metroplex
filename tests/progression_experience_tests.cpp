#include "engine/game/game_session.h"
#include "engine/game/game_session_save.h"
#include "engine/ui/experience_snapshot.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

#define CHECK(value) do { if (!(value)) throw std::runtime_error( \
    "line " + std::to_string(__LINE__) + ": " #value); } while (false)

namespace {

using namespace metroplex::game;

ProgressMetrics thriving_city() {
    ProgressMetrics metrics{};
    metrics.population = 200'000U;
    metrics.developed_floor_area = 100'000.0;
    metrics.municipal_revenue = 10'000.0;
    metrics.employment = 100'000.0;
    metrics.service_coverage = 0.95;
    metrics.utility_coverage = 0.95;
    metrics.rail_ridership = 5'000.0;
    metrics.congestion = 0.50;
    metrics.cash = 100'000.0;
    metrics.fiscal_stress = 0.10;
    metrics.unemployment = 0.04;
    metrics.freight_access = 1.0;
    return metrics;
}

void truthful_unlock_and_continuation_tests() {
    GameRules rules{};
    rules.events_enabled = false;
    rules.ticks_per_month = 8U;
    GameSession session{rules};
    session.start_new_game();
    CHECK(session.unlocked().size() == 6U);
    const auto initial_json = metroplex::ui::experience_snapshot_members(session);
    CHECK(initial_json.find("\"track\":\"milestone\"") != std::string::npos);
    CHECK(initial_json.find("\"state\":\"Healthy\"") != std::string::npos);
    CHECK(initial_json.find("\"type\":\"MaintainBudget\"") != std::string::npos);
    CHECK(initial_json.find("\"type\":\"ReduceCongestion\"") != std::string::npos);
    CHECK(initial_json.find("\"requiredMonths\":3") != std::string::npos);

    auto metrics = thriving_city();
    session.tick(1U, metrics); // Settlement.
    CHECK(session.is_unlocked(UnlockId::CivicServices));
    CHECK(session.is_unlocked(UnlockId::Rail));
    session.tick(2U, metrics); // Town.
    CHECK(session.is_unlocked(UnlockId::Highway));
    CHECK(session.is_unlocked(UnlockId::RapidRail));
    CHECK(!session.is_unlocked(UnlockId::AdvancedUtilities));
    CHECK(!session.is_unlocked(UnlockId::AdvancedCivic));
    CHECK(!session.is_unlocked(UnlockId::RegionalTools));
    CHECK(session.unlocked().size() == 13U);
    CHECK(!GameSession::unlock_has_player_facing_feature(UnlockId::RegionalTools));
    auto legacy = session.capture_persistent_state();
    legacy.unlocked.push_back(UnlockId::AdvancedCivic);
    legacy.unlocked.push_back(UnlockId::RegionalTools);
    GameSession migrated{rules};
    std::string migrate_error;
    CHECK(migrated.restore_persistent_state(legacy, &migrate_error));
    CHECK(!migrated.is_unlocked(UnlockId::AdvancedCivic));
    CHECK(!migrated.is_unlocked(UnlockId::RegionalTools));

    const auto midgame = session.progression_status();
    CHECK(midgame.track == ProgressionTrack::Objective);
    CHECK(midgame.objective == ObjectiveType::MaintainBudget);
    session.tick(3U, metrics); // City and late programmes become active.
    session.tick(4U, metrics); // Regional Center.
    session.tick(5U, metrics); // Metropolis.
    session.tick(26U, metrics); // Three full city months of sustainable results.
    CHECK(std::all_of(session.objectives().begin(), session.objectives().end(),
        [](const auto& objective) { return objective.completed; }));
    const auto complete = session.progression_status();
    CHECK(complete.track == ProgressionTrack::FreeBuild);
    CHECK(complete.all_milestones_completed);
    CHECK(complete.all_objectives_completed);
}

void fair_event_tests() {
    GameRules rules{};
    rules.ticks_per_month = 100U;
    GameSession session{rules};
    session.start_new_game();
    auto bad = thriving_city();
    bad.population = 2'000U;
    bad.developed_floor_area = 1'000.0;
    bad.unemployment = 0.30;
    bad.utility_coverage = 0.10;
    bad.congestion = 2.0;
    bad.rail_ridership = 0.0;
    session.tick(25U, bad);
    CHECK(std::count_if(session.active_events().begin(), session.active_events().end(),
        [](const auto& event) { return GameSession::event_is_adverse(event.type); }) == 1);
    CHECK(session.active_events().size() == 1U);
    const auto incident = session.active_events().front();
    CHECK(incident.type == EventType::UtilityIncident);
    CHECK(incident.trigger_value == bad.utility_coverage);
    CHECK(incident.trigger_threshold == 0.55);
    CHECK(!GameSession::event_cause(incident.type).empty());
    CHECK(!GameSession::event_response(incident.type).empty());
    CHECK(GameSession::event_cause(EventType::RegionalRecession).find(
        "four event checks per city month") != std::string_view::npos);
    CHECK(GameSession::event_response(EventType::RegionalRecession).find(
        "0.25 city months") != std::string_view::npos);
    CHECK(GameSession::event_response(EventType::UtilityIncident).find(
        "0.25 city months") != std::string_view::npos);
    CHECK(GameSession::event_response(EventType::MajorRoadDisruption).find(
        "0.25 city months") != std::string_view::npos);

    auto recovered = thriving_city();
    session.tick(50U, recovered);
    CHECK(std::none_of(session.active_events().begin(), session.active_events().end(),
        [](const auto& event) { return event.type == EventType::UtilityIncident; }));
    CHECK(!session.event_history().empty());
    session.tick(75U, bad);
    CHECK(std::none_of(session.active_events().begin(), session.active_events().end(),
        [](const auto& event) { return event.type == EventType::UtilityIncident; }));
}

void crisis_recovery_and_save_tests() {
    GameRules rules{};
    rules.events_enabled = false;
    rules.ticks_per_month = 20U;
    GameSession session{rules};
    session.start_new_game();
    auto established = thriving_city();
    established.population = 30U;
    session.tick(1U, established);

    auto insolvent = established;
    insolvent.cash = -1.0;
    insolvent.fiscal_stress = 1.0;
    for (std::uint64_t tick = 2U; tick <= 22U; ++tick) session.tick(tick, insolvent);
    const auto warning = session.crisis_status();
    CHECK(warning.cause == CrisisCause::Insolvency);
    CHECK(!GameSession::crisis_cause_name(warning.cause).empty());
    CHECK(!GameSession::crisis_response(warning.cause).empty());
    CHECK(GameSession::crisis_cause_name(CrisisCause::Insolvency).find(
        "Fiscal stress exceeds 80%") != std::string_view::npos);
    CHECK(GameSession::crisis_cause_name(CrisisCause::ExcessiveDebt).find(
        "four times revenue or 300M yen") != std::string_view::npos);
    CHECK(GameSession::crisis_cause_name(CrisisCause::PopulationLoss).find(
        "reached 25 residents") != std::string_view::npos);
    CHECK(warning.distress_ticks == 21U);
    CHECK(warning.ticks_until_failure == 0U); // Fiscal distress permits continued operation.
    CHECK(!warning.terminal);

    session.tick(23U, established);
    CHECK(session.crisis_status().recovering);
    CHECK(session.crisis_status().distress_ticks < warning.distress_ticks);

    const auto path = std::filesystem::temp_directory_path() /
        "metroplex_progression_experience_v9.bin";
    std::string error;
    CHECK(save_game_session(path, session.capture_persistent_state(), &error));
    GameSessionPersistentState disk{};
    CHECK(load_game_session(path, disk, &error));
    GameSession restored{rules};
    CHECK(restored.restore_persistent_state(disk, &error));
    CHECK(restored.crisis_status().cause == session.crisis_status().cause);
    CHECK(restored.crisis_status().recovering == session.crisis_status().recovering);
    CHECK(restored.crisis_status().distress_ticks == session.crisis_status().distress_ticks);
    for (std::uint64_t tick = 24U; tick <= 43U; ++tick) restored.tick(tick, established);
    CHECK(restored.failure_state() == FailureState::Healthy);
    CHECK(restored.crisis_status().cause == CrisisCause::None);
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    std::filesystem::remove(path.string() + ".bak", ignored);

    GameSession synthetic{rules};
    synthetic.start_new_game();
    auto one_person = established;
    one_person.population = 1U;
    synthetic.tick(1U, one_person);
    one_person.population = 0U;
    synthetic.tick(2U, one_person);
    CHECK(synthetic.crisis_status().cause == CrisisCause::None);
    CHECK(synthetic.failure_state() == FailureState::Healthy);
}

void legacy_pacing_save_and_guide_tests() {
    GameRules rules{};
    rules.mode = GameMode::Sandbox;
    rules.tutorial_enabled = false;
    GameSession session{rules}; session.start_new_game();
    CHECK(!session.tutorial().active);
    session.restart_tutorial(TutorialCourse::CityFoundation);
    CHECK(session.tutorial().active && session.tutorial().enabled);
    session.record_action(TutorialAction::CameraPan, 1U);
    const auto previous = session.tutorial().observed_actions;
    session.restart_tutorial(TutorialCourse::CityFoundation);
    CHECK(session.tutorial().observed_actions == previous);
    session.skip_tutorial();
    session.restart_tutorial(TutorialCourse::CityFoundation);
    CHECK(session.tutorial().active && !session.tutorial().skipped);

    session.tick(600U, thriving_city());
    const auto calendar = session.calendar();
    CHECK(metroplex::ui::experience_snapshot_members(session).find("\"timeSimulation\"") == std::string::npos);
    const auto path = std::filesystem::temp_directory_path() / "metroplex_time_mode_v11.bin";
    std::string error;
    CHECK(save_game_session(path, session.capture_persistent_state(), &error));
    GameSessionPersistentState disk{};
    CHECK(load_game_session(path, disk, &error));
    GameSession restored;
    CHECK(restored.restore_persistent_state(disk, &error));
    CHECK(restored.calendar().elapsed_ticks == calendar.elapsed_ticks);
    CHECK(restored.tutorial().active);
    CHECK(restored.state_hash() == session.state_hash());

    // A v11 save made with the removed city mode must load with the same
    // calendar and game state as one made at the original pace.
    const auto patch_legacy_mode = [&](std::uint8_t mode) {
        std::fstream file(path, std::ios::in | std::ios::out | std::ios::binary);
        // The legacy mode byte precedes the two world-option flags (infinite funds, unlock all).
        file.seekp(-3, std::ios::end);
        file.put(static_cast<char>(mode));
        CHECK(file.good());
    };
    patch_legacy_mode(1U);
    CHECK(load_game_session(path, disk, &error));
    CHECK(restored.restore_persistent_state(disk, &error));
    CHECK(restored.state_hash() == session.state_hash());
    CHECK(restored.calendar().elapsed_ticks == calendar.elapsed_ticks);
    CHECK(restored.calendar().month == calendar.month);
    CHECK(save_game_session(path, restored.capture_persistent_state(), &error));
    {
        std::ifstream file(path, std::ios::binary);
        file.seekg(-3, std::ios::end);
        CHECK(file.get() == 0);
    }
    patch_legacy_mode(255U);
    CHECK(!load_game_session(path, disk, &error));
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    std::filesystem::remove(path.string() + ".bak", ignored);
}

} // namespace

int main() {
    try {
        truthful_unlock_and_continuation_tests();
        fair_event_tests();
        crisis_recovery_and_save_tests();
        legacy_pacing_save_and_guide_tests();
        std::cout << "progression experience tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
