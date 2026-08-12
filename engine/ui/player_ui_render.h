#pragma once

#include "engine/ui/player_ui.h"

#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace metroplex::ui {

struct UiRenderVertex {
    float position[2]{};
    float color[4]{};
};

struct PlayerUiMesh {
    std::vector<UiRenderVertex> vertices;
    std::vector<std::uint32_t> indices;
};

struct PlayerUiPresentation {
    PlayerHudSnapshot hud{};
    std::span<const Notification> notifications;
    std::string_view feedback = "READY";
    double estimated_cost = 0.0;
    bool preview_active = false;
    bool preview_valid = true;
};

struct PlayerUiBuildMetrics {
    double cpu_ms = 0.0;
    std::size_t vertices = 0;
    std::size_t indices = 0;
    std::size_t glyphs = 0;
};

[[nodiscard]] PlayerUiMesh build_player_ui_mesh(std::uint32_t width, std::uint32_t height,
    const PlayerUiState& state, const PlayerUiPresentation& presentation,
    PlayerUiBuildMetrics* metrics = nullptr);

} // namespace metroplex::ui
