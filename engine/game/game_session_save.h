#pragma once

#include "engine/shipping/build_info.h"

#include "engine/game/game_session.h"

#include <filesystem>
#include <iosfwd>
#include <cstdint>
#include <string>

namespace metroplex::game {

enum class ProductEdition : std::uint8_t { Full, Demo };

struct SaveMetadata {
    ProductEdition product_edition = ProductEdition::Full;
    GameMode game_mode = GameMode::Standard;
    std::string build_version = std::string(shipping::build_version);
    std::uint32_t save_version = 11U;
};

// Container writers own durability and atomic replacement. These stream paths
// use the exact same versioned codec without creating component files.
bool save_game_session(std::ostream& out, const GameSessionPersistentState& state,
    std::string* error, const SaveMetadata& metadata);
bool load_game_session(std::istream& in, GameSessionPersistentState& state,
    std::string* error, SaveMetadata* metadata);

bool save_game_session(const std::filesystem::path& path, const GameSessionPersistentState& state,
    std::string* error, const SaveMetadata& metadata);
bool load_game_session(const std::filesystem::path& path, GameSessionPersistentState& state,
    std::string* error, SaveMetadata* metadata);
bool save_game_session(const std::filesystem::path& path, const GameSessionPersistentState& state, std::string* error);
bool load_game_session(const std::filesystem::path& path, GameSessionPersistentState& state, std::string* error);

} // namespace metroplex::game
