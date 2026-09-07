#pragma once

#include "engine/game/game_session.h"

#include <filesystem>
#include <cstdint>
#include <string>

namespace metroplex::game {

enum class ProductEdition : std::uint8_t { Full, Demo };

struct SaveMetadata {
    ProductEdition product_edition = ProductEdition::Full;
    GameMode game_mode = GameMode::Standard;
    std::string build_version = "1.0.0";
    std::uint32_t save_version = 5U;
};

bool save_game_session(const std::filesystem::path& path, const GameSessionPersistentState& state,
    std::string* error, const SaveMetadata& metadata);
bool load_game_session(const std::filesystem::path& path, GameSessionPersistentState& state,
    std::string* error, SaveMetadata* metadata);
bool save_game_session(const std::filesystem::path& path, const GameSessionPersistentState& state, std::string* error);
bool load_game_session(const std::filesystem::path& path, GameSessionPersistentState& state, std::string* error);

} // namespace metroplex::game
