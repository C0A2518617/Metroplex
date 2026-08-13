#pragma once

#include "engine/game/game_session_save.h"
#include "engine/shipping/runtime_paths.h"
#include "engine/shipping/city_save.h"

#include <chrono>
#include <filesystem>
#include <optional>
#include <string>

namespace metroplex::shipping {

enum class SaveSlot : unsigned char { Autosave, QuickSave, ManualSave };

struct SaveLoadReport {
    bool recovered_backup = false;
    game::SaveMetadata metadata{};
    std::string user_message;
    std::string diagnostic;
};

class SaveManager {
public:
    explicit SaveManager(RuntimePaths paths);

    [[nodiscard]] const RuntimePaths& paths() const noexcept { return paths_; }
    [[nodiscard]] std::filesystem::path slot_path(SaveSlot slot) const;
    [[nodiscard]] std::filesystem::path backup_path(SaveSlot slot) const;
    bool save(SaveSlot slot, const game::GameSessionPersistentState& state, const game::SaveMetadata& metadata = {}, std::string* error = nullptr);
    bool load(SaveSlot slot, game::GameSessionPersistentState& state, SaveLoadReport* report = nullptr);
    bool save(SaveSlot slot, const CitySaveState& state, const game::SaveMetadata& metadata = {}, std::string* error = nullptr);
    bool load(SaveSlot slot, CitySaveState& state, SaveLoadReport* report = nullptr);
    [[nodiscard]] bool has_save(SaveSlot slot) const;
    [[nodiscard]] std::optional<SaveSlot> continue_slot() const;

    void set_autosave_interval(std::chrono::seconds interval) noexcept;
    [[nodiscard]] bool autosave_due(std::chrono::steady_clock::time_point now) const noexcept;
    void mark_autosave(std::chrono::steady_clock::time_point now) noexcept;

private:
    RuntimePaths paths_;
    std::chrono::seconds autosave_interval_{120};
    std::chrono::steady_clock::time_point last_autosave_{};
};

} // namespace metroplex::shipping
