#include "engine/shipping/save_manager.h"

#include <algorithm>

namespace metroplex::shipping {

SaveManager::SaveManager(RuntimePaths paths) : paths_(std::move(paths)) {}

std::filesystem::path SaveManager::slot_path(SaveSlot slot) const {
    const auto name = slot == SaveSlot::Autosave ? "autosave" : slot == SaveSlot::QuickSave ? "quick" : "manual";
    return paths_.save_root / (std::string(name) + ".mplxsave");
}

std::filesystem::path SaveManager::backup_path(SaveSlot slot) const { return slot_path(slot).string() + ".bak"; }

bool SaveManager::save(SaveSlot slot, const game::GameSessionPersistentState& state, const game::SaveMetadata& metadata, std::string* error) {
    const bool result = game::save_game_session(slot_path(slot), state, error, metadata);
    // A failed automatic attempt must still consume one cadence interval;
    // otherwise a persistent validation or I/O error retries every fixed tick.
    if (slot == SaveSlot::Autosave) mark_autosave(std::chrono::steady_clock::now());
    return result;
}

bool SaveManager::save(SaveSlot slot, const CitySaveState& state, const game::SaveMetadata& metadata, std::string* error) {
    const bool result = save_city(slot_path(slot), state, metadata, error);
    // City autosaves use this overload in the product loop and need the same
    // failure backoff as the standalone session overload above.
    if (slot == SaveSlot::Autosave) mark_autosave(std::chrono::steady_clock::now());
    return result;
}

bool SaveManager::load(SaveSlot slot, game::GameSessionPersistentState& state, SaveLoadReport* report) {
    SaveLoadReport local{}; auto* target = report != nullptr ? report : &local;
    std::string error;
    if (game::load_game_session(slot_path(slot), state, &error, &target->metadata)) {
        target->user_message.clear(); target->diagnostic.clear(); return true;
    }
    target->diagnostic = error;
    std::string backup_error;
    if (game::load_game_session(backup_path(slot), state, &backup_error, &target->metadata)) {
        target->recovered_backup = true;
        target->user_message = "Loaded backup save after the primary save was corrupted.";
        return true;
    }
    target->user_message = "Unable to load save. Save data is corrupted or incompatible.";
    target->diagnostic += "; backup: " + backup_error;
    return false;
}

bool SaveManager::load(SaveSlot slot, CitySaveState& state, SaveLoadReport* report) {
    SaveLoadReport local{}; auto* target = report != nullptr ? report : &local; std::string error;
    if (load_city(slot_path(slot), state, &error, &target->metadata)) { target->user_message.clear(); target->diagnostic.clear(); return true; }
    target->diagnostic = error; std::string backup_error;
    if (load_city(backup_path(slot), state, &backup_error, &target->metadata)) { target->recovered_backup = true; target->user_message = "Loaded backup save after the primary save was corrupted."; return true; }
    target->user_message = "Unable to load save. Save data is corrupted or incompatible."; target->diagnostic += "; backup: " + backup_error; return false;
}

bool SaveManager::has_save(SaveSlot slot) const { std::error_code ec; return std::filesystem::is_regular_file(slot_path(slot), ec); }

std::optional<SaveSlot> SaveManager::continue_slot() const {
    if (has_save(SaveSlot::ManualSave)) return SaveSlot::ManualSave;
    if (has_save(SaveSlot::QuickSave)) return SaveSlot::QuickSave;
    if (has_save(SaveSlot::Autosave)) return SaveSlot::Autosave;
    return {};
}

void SaveManager::set_autosave_interval(std::chrono::seconds interval) noexcept {
    if (interval < std::chrono::seconds{15}) interval = std::chrono::seconds{15};
    if (interval > std::chrono::seconds{3600}) interval = std::chrono::seconds{3600};
    autosave_interval_ = interval;
}

bool SaveManager::autosave_due(std::chrono::steady_clock::time_point now) const noexcept {
    return last_autosave_ == std::chrono::steady_clock::time_point{} || now - last_autosave_ >= autosave_interval_;
}

void SaveManager::mark_autosave(std::chrono::steady_clock::time_point now) noexcept { last_autosave_ = now; }
}
