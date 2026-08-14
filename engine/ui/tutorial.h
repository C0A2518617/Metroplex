#pragma once

#include "engine/game/game_session.h"
#include "engine/ui/player_ui.h"

#include <cstdint>
#include <optional>
#include <string_view>

namespace metroplex::ui {

enum class TutorialHighlightTarget : std::uint8_t {
    None, RoadMenu, ZoningMenu, ElectricityTool, WaterTool, SewageTool,
    SimulationControls, InspectTool, DataViewButton, FinanceButton, CivicMenu, RailMenu
};

struct TutorialSnapshot {
    game::TutorialStepId step = game::TutorialStepId::Camera;
    std::uint32_t substep = 0U;
    std::string_view title;
    std::string_view instruction;
    std::string_view hint;
    float progress = 0.0F;
    bool visible = false;
    bool can_skip = false;
    bool waiting_for_simulation = false;
    TutorialHighlightTarget highlight = TutorialHighlightTarget::None;
};

[[nodiscard]] TutorialSnapshot build_tutorial_snapshot(
    const game::TutorialState& state, double step_elapsed_seconds) noexcept;
[[nodiscard]] std::optional<UiControlId> tutorial_highlight_control(
    TutorialHighlightTarget target, const PlayerUiState& state) noexcept;

} // namespace metroplex::ui
