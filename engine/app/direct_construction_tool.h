#pragma once
#include "engine/ui/player_ui.h"
#include <cmath>
#include <numbers>

namespace metroplex::app {
// Called after clear_player_views(). InspectTool intentionally retains the old
// category/option, so direct placement must initialize all three tool fields.
inline void activate_direct_construction_tool(ui::PlayerUiState& state,
    bool& civic_placement_mode, double& rotation, bool& preview_dirty) noexcept {
    state.screen = ui::UiScreen::City;
    state.category = ui::BuildCategory::Civic;
    state.tool = ui::PlayerTool::Civic;
    state.active_option = ui::UiControlId::CaptureOnly;
    state.context_panel_open = false;
    state.data_panel_open = false;
    civic_placement_mode = true;
    rotation = 0;
    preview_dirty = true;
}
// The button, R and right-drag all change the same angle consumed by the
// direct placement solver and transformed model ghost.
inline void rotate_direct_construction(double delta, double& rotation,
    bool& preview_dirty) noexcept {
    rotation = std::remainder(rotation + delta, std::numbers::pi_v<double> * 2);
    preview_dirty = true;
}
} // namespace metroplex::app
