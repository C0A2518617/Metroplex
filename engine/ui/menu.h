#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

namespace metroplex::ui {

enum class MenuMode : std::uint8_t { Main, Pause, DemoEnding };
enum class MenuAction : std::uint8_t {
    Continue, NewGame, LoadGame, Settings, Credits, Quit,
    Resume, Save, ReturnToMainMenu,
    ContinueToFull, ExitDemo
};

struct MenuItem {
    MenuAction action{};
    std::string_view label;
    bool enabled = true;
};

[[nodiscard]] std::vector<MenuItem> menu_items(MenuMode mode, bool has_continue_save = true) ;
[[nodiscard]] bool menu_action_allowed(MenuMode mode, MenuAction action) noexcept;

} // namespace metroplex::ui
