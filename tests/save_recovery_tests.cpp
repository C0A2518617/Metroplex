#include "engine/game/game_session.h"
#include "engine/shipping/save_manager.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <cstring>
#include <vector>
#include <stdexcept>
#include <string>

namespace {
void require(bool value,const char* message) {
    if (!value) throw std::runtime_error(message);
}

struct TemporaryDirectory {
    std::filesystem::path path;
    bool owned=false;
    TemporaryDirectory() {
        std::error_code error;
        const auto root=std::filesystem::temp_directory_path(error);
        if (error) throw std::runtime_error("temporary root unavailable");
        const auto nonce=std::chrono::steady_clock::now().time_since_epoch().count();
        for (unsigned attempt=0;attempt<128U;++attempt) {
            const auto candidate=root/("metroplex-save-recovery-"+
                std::to_string(nonce)+"-"+std::to_string(attempt));
            error.clear();
            if (std::filesystem::create_directory(candidate,error)) {
                path=candidate;
                owned=true;
                return;
            }
            if (error && error!=std::errc::file_exists)
                throw std::runtime_error("cannot claim temporary directory");
        }
        throw std::runtime_error("cannot claim unique temporary directory");
    }
    ~TemporaryDirectory() {
        if (!owned) return;
        std::error_code error;
        std::filesystem::remove_all(path,error);
    }
};
}

int main() {
    try {
        using namespace metroplex;
        TemporaryDirectory temporary;
        shipping::RuntimePaths paths{};
        paths.user_data_root=temporary.path/"user";
        paths.save_root=paths.user_data_root/"saves";
        paths.settings_path=paths.user_data_root/"settings.ini";
        shipping::SaveManager manager(paths);

        game::GameRules rules{};
        rules.city_id="rotation-city";
        rules.city_name="Rotation City";
        rules.seed=0x5245434f56455259ULL;
        auto session=std::make_unique<game::GameSession>(rules);
        session->start_new_game();
        auto city=std::make_unique<shipping::CitySaveState>();
        city->session=session->capture_persistent_state();
        std::string error;

        city->world.simulation_tick=100U;
        require(manager.save_autosave(*city,{},&error),"first autosave");
        city->world.simulation_tick=101U;
        require(manager.save_autosave(*city,{},&error),"second autosave");
        city->world.simulation_tick=102U;
        require(manager.save_autosave(*city,{},&error),"third autosave");

        const auto city_root=paths.save_root/"cities"/rules.city_id;
        const auto newest=city_root/"autosave_0.mplxsave";
        const auto previous=city_root/"autosave_1.mplxsave";
        const auto oldest=city_root/"autosave_2.mplxsave";
        const auto load_tick=[&](const std::filesystem::path& path) {
            auto loaded=std::make_unique<shipping::CitySaveState>();
            require(shipping::load_city(path,*loaded,&error),"load generation");
            return loaded->world.simulation_tick;
        };
        require(load_tick(newest)==102U && load_tick(previous)==101U &&
            load_tick(oldest)==100U,"normal three-generation order");

        // A staging-path I/O failure must not mutate either valid generation.
        const auto protected_save=city_root/"protected.mplxsave";
        city->world.simulation_tick=77U;
        require(shipping::save_city(protected_save,*city,{},&error),
            "protected first generation");
        city->world.simulation_tick=78U;
        require(shipping::save_city(protected_save,*city,{},&error),
            "protected second generation");
        const auto protected_backup=
            std::filesystem::path{protected_save.string()+".bak"};
        const auto blocked_staging=
            std::filesystem::path{protected_save.string()+".rotation.tmp"};
        std::filesystem::create_directory(blocked_staging);
        { std::ofstream sentinel(blocked_staging/"keep"); sentinel<<"block"; }
        require(shipping::rotate_city_save(newest,protected_save,&error)==
            shipping::CitySaveRotationResult::IoFailure,"rotation I/O failure");
        require(load_tick(protected_save)==78U && load_tick(protected_backup)==77U,
            "I/O failure preserves primary and backup");
        std::filesystem::remove_all(blocked_staging);

        {
            std::ofstream corrupt(newest,std::ios::binary|std::ios::trunc);
            corrupt<<"interrupted primary";
        }
        // Simulate a process interruption from an earlier rotation attempt.
        {
            std::ofstream stale(previous.string()+".rotation.tmp",
                std::ios::binary|std::ios::trunc);
            stale<<"partial copy";
        }
        city->world.simulation_tick=103U;
        require(manager.save_autosave(*city,{},&error),
            "backup-backed rotation after corrupt primary");
        require(!std::filesystem::exists(previous.string()+".rotation.tmp"),
            "rotation staging is consumed or cleaned");
        require(load_tick(previous)==101U,
            "verified backup, not corrupt primary, is rotated");

        // If both newest copies are corrupt, rotation must leave the older
        // verified generation intact while the fresh autosave replaces slot 0.
        {
            std::ofstream corrupt(newest,std::ios::binary|std::ios::trunc);
            corrupt<<"bad primary";
            std::ofstream corrupt_backup(newest.string()+".bak",
                std::ios::binary|std::ios::trunc);
            corrupt_backup<<"bad backup";
        }
        city->world.simulation_tick=104U;
        require(manager.save_autosave(*city,{},&error),
            "fresh autosave survives unusable source generation");
        require(load_tick(previous)==101U,
            "older generation content remains stable");
        require(load_tick(newest)==104U,"fresh autosave content");
        // Repeated loads through one manager must not retain decoded state or
        // let a prior recovery report contaminate the next successful load.
        for (unsigned attempt=0;attempt<3U;++attempt) {
            auto recovered=std::make_unique<shipping::CitySaveState>();
            shipping::SaveLoadReport report{};
            require(manager.load_save("city:rotation-city:autosave:0",
                *recovered,&report),"consecutive catalog load");
            require(recovered->world.simulation_tick==104U &&
                !report.recovered_backup && report.diagnostic.empty(),
                "consecutive load state and report isolation");
        }
        // Container streaming keeps byte compatibility with the independently
        // usable component formats, and a component cannot read its neighbour.
        const auto streamed = temporary.path / "streamed.mplxsave";
        shipping::CitySaveReport timing;
        require(shipping::save_city(streamed, *city, {}, &error, &timing), "streamed city save");
        const auto read_bytes = [](const auto& path) {
            std::ifstream input(path, std::ios::binary);
            return std::string(std::istreambuf_iterator<char>(input), {});
        };
        auto envelope = read_bytes(streamed);
        std::uint64_t session_bytes{}, world_bytes{};
        require(envelope.size() >= 28U, "streamed envelope header");
        std::memcpy(&session_bytes, envelope.data()+12, sizeof(session_bytes));
        std::memcpy(&world_bytes, envelope.data()+20, sizeof(world_bytes));
        const auto session_file = temporary.path / "reference.session";
        const auto world_file = temporary.path / "reference.world";
        require(game::save_game_session(session_file, city->session, &error), "reference session save");
        persistence::SaveReport world_report;
        require(persistence::save_world(world_file, city->world, &world_report), "reference world save");
        require(envelope.substr(28, session_bytes) == read_bytes(session_file), "session codec bytes changed");
        require(envelope.substr(28+session_bytes, world_bytes) == read_bytes(world_file), "world codec bytes changed");
        require(world_report.authoritative_hash_before == persistence::authoritative_state_hash(city->world),
            "report hash differs from independently serialized state");
        require(timing.file_bytes == envelope.size() && timing.total_ms >= timing.validation_ms,
            "save phase timing misses the completed envelope");
        auto protected_city = std::make_unique<shipping::CitySaveState>();
        protected_city->world.simulation_tick = 777;
        auto truncated = envelope;
        const auto short_session = session_bytes-1;
        const auto shifted_world = world_bytes+1;
        std::memcpy(truncated.data()+12, &short_session, sizeof(short_session));
        std::memcpy(truncated.data()+20, &shifted_world, sizeof(shifted_world));
        const auto malformed = temporary.path / "bounded.mplxsave";
        { std::ofstream output(malformed, std::ios::binary); output.write(truncated.data(), truncated.size()); }
        require(!shipping::load_city(malformed, *protected_city, &error), "session escaped its envelope boundary");
        require(protected_city->world.simulation_tick == 777, "failed streaming load changed the current city");
        auto extended = envelope;
        extended.insert(28+session_bytes, "EXT");
        const auto extended_session = session_bytes+3;
        std::memcpy(extended.data()+12, &extended_session, sizeof(extended_session));
        { std::ofstream output(malformed, std::ios::binary | std::ios::trunc); output.write(extended.data(), extended.size()); }
        require(shipping::load_city(malformed, *protected_city, &error), "session extension changed world alignment");
        require(protected_city->world.simulation_tick == 104, "streamed world reconstruction");
        std::cout << "city_save_bytes=" << timing.file_bytes << " total_ms=" << timing.total_ms
            << " session_ms=" << timing.session_encode_ms << " world_ms=" << timing.world_encode_ms
            << " flush_ms=" << timing.flush_ms << " validation_ms=" << timing.validation_ms
            << " replacement_ms=" << timing.replacement_ms << '\n';
        return 0;
    } catch (const std::exception& exception) {
        std::cerr<<exception.what()<<'\n';
        return 1;
    }
}
