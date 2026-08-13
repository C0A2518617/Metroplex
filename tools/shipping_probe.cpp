#include "engine/game/game_session_save.h"
#include "engine/shipping/runtime_paths.h"
#include "engine/shipping/save_manager.h"
#include "engine/shipping/settings.h"

#include <filesystem>
#include <iostream>
#include <string>

int main(int argc, char** argv) {
    if (argc < 3) { std::cerr << "usage: metroplex_shipping_probe create-demo|validate <path>\n"; return 2; }
    const std::string command = argv[1]; const std::filesystem::path path = argv[2];
    if (command == "create-demo") {
        metroplex::game::GameRules rules{}; rules.mode = metroplex::game::GameMode::Demo; rules.maximum_elapsed_ticks = 8U; rules.city_name = "Probe Demo";
        metroplex::game::GameSession session(rules); session.start_new_game(); metroplex::game::ProgressMetrics metrics{}; metrics.population = 100U; metrics.cash = 10'000.0; session.tick(8U, metrics);
        metroplex::game::SaveMetadata metadata{}; metadata.build_version = "1.0.0";
        std::string error; if (!metroplex::game::save_game_session(path, session.capture_persistent_state(), &error, metadata)) { std::cerr << error << '\n'; return 1; }
        return 0;
    }
    if (command == "validate") {
        metroplex::game::GameSessionPersistentState state{}; metroplex::game::SaveMetadata metadata{}; std::string error;
        if (!metroplex::game::load_game_session(path, state, &error, &metadata)) { std::cerr << error << '\n'; return 1; }
        std::cout << "validated build=" << metadata.build_version << " mode=" << static_cast<int>(state.rules.mode) << " tick=" << state.calendar.elapsed_ticks << '\n';
        return 0;
    }
    return 2;
}
