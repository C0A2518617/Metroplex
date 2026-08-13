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

struct UiTextRow { std::string_view label; std::string_view value; };

struct PlayerUiPresentation {
    PlayerHudSnapshot hud{};
    std::span<const Notification> notifications;
    std::string_view feedback = "READY";
    double estimated_cost = 0.0;
    bool preview_active = false;
    bool preview_valid = true;
    std::string_view management_title;
    std::span<const UiTextRow> management_rows;
    std::string_view legend_title;
    std::array<double, 5> legend_values{};
    std::uint8_t legend_value_count = 0U;
    std::span<const double> graph_values;
    std::string_view build_version = "1.0.0";
    std::string_view product_label = "METROPLEX";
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
