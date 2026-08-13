#include "engine/ui/menu.h"

namespace metroplex::ui {

std::vector<MenuItem> menu_items(MenuMode mode, bool has_continue_save) {
    if (mode == MenuMode::Main) return {
        {MenuAction::Continue, "Continue", has_continue_save}, {MenuAction::NewGame, "New Game", true},
        {MenuAction::LoadGame, "Load Game", has_continue_save}, {MenuAction::Settings, "Settings", true},
        {MenuAction::Credits, "Credits", true}, {MenuAction::Quit, "Quit", true}};
    if (mode == MenuMode::Pause) return {
        {MenuAction::Resume, "Resume", true}, {MenuAction::Save, "Save", true},
        {MenuAction::LoadGame, "Load", has_continue_save}, {MenuAction::Settings, "Settings", true},
        {MenuAction::ReturnToMainMenu, "Return to Main Menu", true}, {MenuAction::Quit, "Quit", true}};
    return {{MenuAction::ContinueToFull, "Continue in Full Version", true}, {MenuAction::ExitDemo, "Exit Demo", true}};
}

bool menu_action_allowed(MenuMode mode, MenuAction action) noexcept {
    for (const auto& item : menu_items(mode, true)) if (item.action == action) return item.enabled;
    return false;
}
}
