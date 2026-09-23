#pragma once

#include "engine/game/game_session_save.h"
#include "engine/persistence/world_save.h"

#include <filesystem>
#include <string>

namespace metroplex::shipping {

struct CitySaveState {
    game::GameSessionPersistentState session{};
    persistence::WorldSaveState world{};
};

enum class CitySaveRotationResult : unsigned char {
    Rotated,
    NoValidSource,
    IoFailure,
};

bool save_city(const std::filesystem::path& path, const CitySaveState& state,
    const game::SaveMetadata& metadata = {}, std::string* error = nullptr);
bool load_city(const std::filesystem::path& path, CitySaveState& state,
    std::string* error = nullptr, game::SaveMetadata* metadata = nullptr, persistence::LoadMemoryBudget* budget = nullptr);
// Copies one verified generation (or its verified backup) through the same
// atomic replacement and backup-preservation contract as a normal city save.
CitySaveRotationResult rotate_city_save(const std::filesystem::path& source,
    const std::filesystem::path& destination, std::string* error = nullptr);

} // namespace metroplex::shipping
