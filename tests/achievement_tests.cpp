#include "engine/game/game_session_save.h"
#include "engine/game/achievement_catalog.h"
#include "engine/platform/steam/achievement_sync.h"
#include <chrono>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

#define CHECK(x) do { if (!(x)) throw std::runtime_error("line " + std::to_string(__LINE__) + ": " #x); } while(false)
using namespace metroplex::game;

struct FakeSteam {
    std::uint64_t available=achievement_mask, allowed=achievement_mask;
    bool accept_store=true;
    unsigned stores=0, ensures=0;
    bool ensure(std::string_view name) {
        ++ensures;
        for(std::size_t i=0;i<achievement_catalog.size();++i)
            if(achievement_catalog[i].api_name==name) return (available & allowed & (1ULL<<i))!=0;
        return false;
    }
    bool store() { ++stores; return accept_store; }
};

constexpr std::size_t serialized_observed_actions_size = sizeof(std::uint64_t);
constexpr std::size_t serialized_failure_state_size = sizeof(std::uint8_t) +
    sizeof(std::uint32_t) + sizeof(bool) + sizeof(std::uint8_t) + sizeof(bool);
constexpr std::size_t serialized_achievement_state_size =
    sizeof(bool) + sizeof(std::uint64_t);
constexpr std::size_t serialized_crisis_state_size =
    sizeof(std::uint8_t) + sizeof(std::uint64_t) + sizeof(bool);

void patch_save_version(std::string& bytes, std::uint32_t version) {
    CHECK(bytes.size() >= 22U);
    std::memcpy(bytes.data() + 8U, &version, sizeof(version));
    std::uint32_t build_length = 0U;
    std::memcpy(&build_length, bytes.data() + 14U, sizeof(build_length));
    const auto metadata_version_offset = 18U + static_cast<std::size_t>(build_length);
    CHECK(metadata_version_offset + sizeof(version) <= bytes.size());
    std::memcpy(bytes.data() + metadata_version_offset, &version, sizeof(version));
}

std::string session_fixture_for_version(const std::string& version_nine,
                                        std::uint32_t version) {
    CHECK(version >= 6U && version <= 9U);
    constexpr auto complete_tail_size = serialized_observed_actions_size +
        serialized_failure_state_size + serialized_achievement_state_size +
        serialized_crisis_state_size;
    CHECK(version_nine.size() >= complete_tail_size);
    const auto tail = version_nine.size() - complete_tail_size;
    std::string fixture = version_nine.substr(0U, tail);
    if (version >= 8U)
        fixture.append(version_nine, tail, serialized_observed_actions_size);
    const auto failure = tail + serialized_observed_actions_size;
    fixture.append(version_nine, failure, serialized_failure_state_size);
    if (version >= 7U) {
        const auto achievements = failure + serialized_failure_state_size;
        fixture.append(version_nine, achievements,
            serialized_achievement_state_size);
    }
    if (version >= 9U) {
        const auto crisis = failure + serialized_failure_state_size +
            serialized_achievement_state_size;
        fixture.append(version_nine, crisis, serialized_crisis_state_size);
    }
    patch_save_version(fixture, version);
    return fixture;
}

void write_bytes(const std::filesystem::path& path, const std::string& bytes) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    CHECK(static_cast<bool>(stream));
    stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    CHECK(static_cast<bool>(stream));
}

void sync_tests() {
    using metroplex::platform::steam::AchievementSync;
    FakeSteam backend;
    AchievementSync sync;
    sync.submit(1ULL<<63); sync.pump(0,backend); CHECK(backend.stores==0);
    sync.submit(1); sync.pump(0,backend);
    CHECK(backend.stores==1 && sync.confirmed()==0 && sync.awaiting_ack());
    sync.submit(2); sync.pump(10000,backend);
    CHECK(backend.stores==1); // No timeout can misattribute a late callback.
    sync.acknowledge(true); CHECK(sync.confirmed()==1 && sync.pending()==2);
    sync.pump(10001,backend); CHECK(backend.stores==2);
    sync.acknowledge(false); CHECK(sync.pending()==2);
    sync.pump(10002,backend); CHECK(backend.stores==2);
    sync.pump(10031,backend); CHECK(backend.stores==3);
    sync.acknowledge(true); CHECK(sync.confirmed()==3 && sync.pending()==0);
    sync.submit(3); sync.pump(20000,backend); CHECK(backend.stores==3);

    AchievementSync failures;
    backend={}; backend.available=1; backend.allowed=0;
    failures.submit(3); failures.pump(0,backend); CHECK(backend.stores==0);
    backend.allowed=achievement_mask;
    failures.pump(30,backend); CHECK(backend.stores==1);
    failures.acknowledge(true); CHECK(failures.confirmed()==1 && failures.pending()==2);
    backend.available=achievement_mask; backend.accept_store=false;
    failures.pump(60,backend); CHECK(!failures.awaiting_ack() && failures.pending()==2);
    backend.accept_store=true;
    failures.pump(90,backend); CHECK(failures.awaiting_ack());
    failures.acknowledge(true); CHECK(failures.confirmed()==3);
    // A fresh process replays saved intent, not a volatile success flag.
    AchievementSync restart; restart.submit(3); restart.pump(0,backend);
    CHECK(restart.confirmed()==0 && restart.awaiting_ack());
}

void session_tests(const std::filesystem::path& dir) {
    GameRules rules; rules.events_enabled=false; rules.tutorial_enabled=false;
    ProgressMetrics metrics; metrics.cash=100000; metrics.municipal_revenue=5000;
    for(std::size_t i=0;i<7;++i) {
        GameSession city(rules); city.start_new_game(); city.enable_achievements_for_new_city();
        CHECK(city.achievements_eligible());
        metrics.population=achievement_catalog[i].population-1;
        city.tick(1,metrics); CHECK((city.achievements_earned() & (1ULL<<i))==0);
        ++metrics.population; city.tick(2,metrics);
        CHECK(city.achievements_earned()==((1ULL<<(i+1))-1));
        metrics.population=0; city.tick(3,metrics);
        CHECK(city.achievements_earned()==((1ULL<<(i+1))-1));
    }
    metrics.population=80000000;
    for(auto mode:{GameMode::Standard,GameMode::Sandbox,GameMode::Demo}) {
        auto excluded_rules=rules; excluded_rules.mode=mode;
        GameSession excluded(excluded_rules); excluded.start_new_game();
        if(mode!=GameMode::Standard) excluded.enable_achievements_for_new_city();
        excluded.tick(1,metrics);
        CHECK(!excluded.achievements_eligible() && excluded.achievements_earned()==0);
        excluded.enable_achievements_for_new_city(); CHECK(!excluded.achievements_eligible());
    }
    StartConfiguration custom; custom.starting_cash_override=1e9;
    GameSession fixture(rules,custom); fixture.start_new_game(); fixture.enable_achievements_for_new_city();
    CHECK(!fixture.achievements_eligible());

    rules.ticks_per_month=10;
    GameSession programmes(rules); programmes.start_new_game(); programmes.enable_achievements_for_new_city();
    metrics.population=200000; metrics.service_coverage=0.8; metrics.rail_ridership=500;
    metrics.congestion=0.7;
    for(unsigned tick=1;tick<=31;++tick) programmes.tick(tick,metrics);
    CHECK((programmes.achievements_earned() & (7ULL<<7))==0);
    programmes.tick(32,metrics);
    CHECK((programmes.achievements_earned() & (7ULL<<7))==(7ULL<<7));

    GameSession reset(rules); reset.start_new_game(); reset.enable_achievements_for_new_city();
    for(unsigned tick=1;tick<=20;++tick) reset.tick(tick,metrics);
    metrics.cash=-1; reset.tick(21,metrics); metrics.cash=100000;
    for(unsigned tick=22;tick<=50;++tick) reset.tick(tick,metrics);
    CHECK((reset.achievements_earned() & (7ULL<<7))==0);
    reset.tick(51,metrics); CHECK((reset.achievements_earned() & (7ULL<<7))==(7ULL<<7));

    const auto path=dir/"achievements.session";
    std::string error;
    auto saved = programmes.capture_persistent_state();
    saved.tutorial.observed_actions = 1ULL <<
        static_cast<std::uint8_t>(TutorialAction::CameraPan);
    CHECK(saved.active_events.empty() && saved.event_history.empty());
    CHECK(save_game_session(path,saved,&error));
    GameSessionPersistentState loaded; SaveMetadata metadata;
    CHECK(load_game_session(path,loaded,&error,&metadata) && metadata.save_version==12);
    GameSession restored; CHECK(restored.restore_persistent_state(loaded,&error));
    CHECK(restored.achievements_eligible() && restored.achievements_earned()==programmes.achievements_earned());
    CHECK(loaded.tutorial.observed_actions==saved.tutorial.observed_actions);
    loaded.achievements_earned|=1ULL<<63;
    CHECK(!restored.restore_persistent_state(loaded,&error));
    loaded=programmes.capture_persistent_state(); loaded.achievements_eligible=false;
    CHECK(!restored.restore_persistent_state(loaded,&error));

    // The versioned tail changed three times: v7 added achievements, v8 added
    // tutorial action history before the failure state, and v9 added event
    // diagnostics plus crisis state.  This fixture has no events, so its
    // pre-tail payload is identical across v6-v9; rebuild each real tail
    // instead of pretending every schema change was a final append.
    std::ifstream in(path,std::ios::binary);
    const std::string version_twelve((std::istreambuf_iterator<char>(in)),{});
    // v12 appended the two world-option flags after the v11 tail byte.
    auto version_eleven = version_twelve.substr(0U, version_twelve.size() - 2U);
    patch_save_version(version_eleven, 11U);
    loaded = {};
    const auto legacy_eleven = dir / "legacy-v11.session";
    write_bytes(legacy_eleven, version_eleven);
    CHECK(load_game_session(legacy_eleven, loaded, &error, &metadata));
    CHECK(metadata.save_version == 11 && !loaded.rules.infinite_funds && !loaded.rules.unlock_all);
    auto version_ten = version_eleven.substr(0U, version_eleven.size() - 1U);
    patch_save_version(version_ten, 10U);
    const auto legacy_ten = dir / "legacy-v10.session";
    write_bytes(legacy_ten, version_ten);
    CHECK(load_game_session(legacy_ten, loaded, &error, &metadata));
    CHECK(metadata.save_version == 10);
    in.close();
    CHECK(version_ten.size() >= sizeof(std::uint64_t));
    auto version_nine = version_ten.substr(0U, version_ten.size() - sizeof(std::uint64_t));
    patch_save_version(version_nine, 9U);
    for (std::uint32_t version = 6U; version <= 9U; ++version) {
        const auto version_bytes = session_fixture_for_version(version_nine, version);
        const auto legacy = dir/("legacy-v"+std::to_string(version)+".session");
        write_bytes(legacy,version_bytes);
        loaded = {};
        CHECK(load_game_session(legacy,loaded,&error,&metadata));
        CHECK(metadata.save_version==version);
        CHECK(loaded.achievements_eligible==(version>=7U));
        CHECK(loaded.achievements_earned==(version>=7U ? saved.achievements_earned : 0U));
        CHECK(loaded.tutorial.observed_actions==(version>=8U ?
            saved.tutorial.observed_actions : 0U));
        CHECK(loaded.failure_cause==CrisisCause::None &&
            loaded.peak_population==(version>=9U ? saved.peak_population : 0U) &&
            !loaded.crisis_recovering);
        GameSession migrated{rules};
        CHECK(migrated.restore_persistent_state(loaded,&error));
        if (version < 7U) {
            migrated.tick(100U,metrics);
            CHECK(migrated.achievements_earned()==0U);
        }

        // Cutting one byte from an otherwise exact fixture removes a required
        // field in every supported schema and must never load successfully.
        auto truncated_bytes = version_bytes;
        truncated_bytes.pop_back();
        const auto truncated = dir/("truncated-v"+
            std::to_string(version)+".session");
        write_bytes(truncated,truncated_bytes);
        loaded = {};
        CHECK(!load_game_session(truncated,loaded,&error));
    }

    auto demo_rules = rules;
    demo_rules.mode = GameMode::Demo;
    demo_rules.maximum_elapsed_ticks = 72'000U;
    GameSession demo(demo_rules);
    demo.start_new_game();
    demo.tick(36'000U, metrics);
    const auto demo_path = dir / "demo-v10.session";
    CHECK(save_game_session(demo_path, demo.capture_persistent_state(), &error));
    std::ifstream demo_stream(demo_path, std::ios::binary);
    const std::string demo_v11((std::istreambuf_iterator<char>(demo_stream)), {});
    // v12 appended two world-option flags after the v11 tail byte.
    auto demo_v10 = demo_v11.substr(0U, demo_v11.size() - 3U);
    patch_save_version(demo_v10, 10U);
    CHECK(demo_v10.size() >= sizeof(std::uint64_t));
    const auto truncated_demo_path = dir / "demo-v10-truncated.session";
    write_bytes(truncated_demo_path, demo_v10.substr(0U, demo_v10.size() - 1U));
    GameSessionPersistentState truncated_demo{};
    CHECK(!load_game_session(truncated_demo_path, truncated_demo, &error));
    auto demo_v9 = demo_v10.substr(0U, demo_v10.size() - sizeof(std::uint64_t));
    patch_save_version(demo_v9, 9U);
    const auto legacy_demo_path = dir / "demo-v9.session";
    write_bytes(legacy_demo_path, demo_v9);
    GameSessionPersistentState legacy_demo{};
    CHECK(load_game_session(legacy_demo_path, legacy_demo, &error, &metadata));
    CHECK(legacy_demo.demo_play_microseconds == demo_play_limit_microseconds / 2U);
    GameSession resumed;
    CHECK(resumed.restore_persistent_state(legacy_demo, &error));
    CHECK(resumed.demo_remaining_seconds() == 30U * 60U);

    // World-creation options: unlock_all opens every player-facing unlock at
    // the start, a plain city does not, and both flags survive save and load.
    GameSession plain(rules);
    plain.start_new_game();
    CHECK(!plain.is_unlocked(UnlockId::Rail) && !plain.is_unlocked(UnlockId::RapidRail));
    auto option_rules = rules;
    option_rules.unlock_all = true;
    option_rules.infinite_funds = true;
    GameSession optioned(option_rules);
    optioned.start_new_game();
    optioned.enable_achievements_for_new_city();
    CHECK(!optioned.achievements_eligible());
    for (std::size_t i = 0U; i < static_cast<std::size_t>(UnlockId::Count); ++i) {
        const auto id = static_cast<UnlockId>(i);
        if (GameSession::unlock_has_player_facing_feature(id)) CHECK(optioned.is_unlocked(id));
    }
    CHECK(optioned.rules().mode == GameMode::Standard);
    const auto options_path = dir / "options.session";
    CHECK(save_game_session(options_path, optioned.capture_persistent_state(), &error));
    GameSessionPersistentState options_loaded{};
    CHECK(load_game_session(options_path, options_loaded, &error, &metadata));
    GameSession options_restored;
    CHECK(options_restored.restore_persistent_state(options_loaded, &error));
    CHECK(options_restored.rules().unlock_all && options_restored.rules().infinite_funds);
    CHECK(options_restored.is_unlocked(UnlockId::Rail) && options_restored.is_unlocked(UnlockId::RapidRail));
}

int main() {
    const auto dir=std::filesystem::temp_directory_path()/
        ("metroplex-achievement-test-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directory(dir);
    try {
        sync_tests(); session_tests(dir);
        std::filesystem::remove_all(dir);
        std::cout<<"Achievement eligibility, thresholds, save migration and Steam outbox passed\n";
        return 0;
    } catch(const std::exception& error) { std::cerr<<error.what()<<"; fixtures: "<<dir<<'\n'; return 1; }
}
