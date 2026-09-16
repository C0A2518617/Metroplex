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
    CHECK(save_game_session(path,programmes.capture_persistent_state(),&error));
    GameSessionPersistentState loaded; SaveMetadata metadata;
    CHECK(load_game_session(path,loaded,&error,&metadata) && metadata.save_version==7);
    GameSession restored; CHECK(restored.restore_persistent_state(loaded,&error));
    CHECK(restored.achievements_eligible() && restored.achievements_earned()==programmes.achievements_earned());
    loaded.achievements_earned|=1ULL<<63;
    CHECK(!restored.restore_persistent_state(loaded,&error));
    loaded=programmes.capture_persistent_state(); loaded.achievements_eligible=false;
    CHECK(!restored.restore_persistent_state(loaded,&error));

    // v6 is exactly the v7 layout without the new trailing fields.
    std::ifstream in(path,std::ios::binary);
    std::string bytes((std::istreambuf_iterator<char>(in)),{}); in.close();
    bytes.resize(bytes.size()-sizeof(bool)-sizeof(std::uint64_t));
    const std::uint32_t v6=6;
    std::memcpy(bytes.data()+8,&v6,sizeof(v6));
    std::uint32_t build_length=0; std::memcpy(&build_length,bytes.data()+14,sizeof(build_length));
    std::memcpy(bytes.data()+18+build_length,&v6,sizeof(v6));
    const auto legacy=dir/"legacy-v6.session";
    std::ofstream out(legacy,std::ios::binary); out.write(bytes.data(),bytes.size()); out.close();
    CHECK(load_game_session(legacy,loaded,&error,&metadata) && metadata.save_version==6);
    CHECK(!loaded.achievements_eligible && loaded.achievements_earned==0);
    CHECK(restored.restore_persistent_state(loaded,&error));
    restored.tick(100,metrics); CHECK(restored.achievements_earned()==0);
    // Truncated new fields must not be silently treated as a legacy save.
    const std::uint32_t v7=7;
    std::memcpy(bytes.data()+8,&v7,sizeof(v7));
    const auto truncated=dir/"truncated.session";
    std::ofstream bad(truncated,std::ios::binary); bad.write(bytes.data(),bytes.size()); bad.close();
    CHECK(!load_game_session(truncated,loaded,&error));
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
