#pragma once

#include "engine/game/game_session.h"

#include <filesystem>
#include <string>

namespace metroplex::game {

bool save_game_session(const std::filesystem::path& path, const GameSessionPersistentState& state, std::string* error = nullptr);
bool load_game_session(const std::filesystem::path& path, GameSessionPersistentState& state, std::string* error = nullptr);

} // namespace metroplex::game
