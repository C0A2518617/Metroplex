#pragma once

#include "engine/shipping/build_info.h"

#include "engine/ui/player_ui.h"
#include "engine/ui/tutorial.h"
#include "engine/ui/font.h"

#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace metroplex::ui {

struct UiRenderVertex {
    float position[2]{};
    float color[4]{};
    float texcoord[2]{};
    float texture_mode = 0.0F;
    float texture_layer = 0.0F;
};

// Optional premultiplied RGBA atlas for retained UI renderers (images and font
// glyphs). Existing native HUD font/icon atlases keep their original formats.
struct UiRgbaAtlas {
    std::uint32_t width = 0, height = 0;
    std::uint64_t generation = 0;
    std::vector<std::uint8_t> pixels;
};

struct PlayerUiMesh {
    std::vector<UiRenderVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::shared_ptr<const UiFontAtlas> font_atlas;
    std::shared_ptr<const UiIconAtlas> icon_atlas;
    std::shared_ptr<const UiRgbaAtlas> rgba_atlas;
};

struct UiTextRow { std::string_view label; std::string_view value; };

struct HudStatus {
    std::string_view short_label;
    std::string_view label;
    double quality = 1.0;
    UiIcon icon = UiIcon::None;
};

struct UiFeedItem {
    std::string_view title;
    std::string_view detail;
    NotificationSeverity severity = NotificationSeverity::Info;
};

struct FramePerfOverlay {
    double fps = 0.0;
    double cpu_ms = 0.0;
    double gpu_ms = 0.0;
    double simulation_ms = 0.0;
    double effective_speed = 0.0, speed_percent = 0.0;
    bool speed_ready = false;
    std::size_t draw_calls = 0;
    std::size_t triangles = 0;
    std::size_t instances = 0;
    std::size_t resident_instances = 0;
    std::size_t instance_draws = 0;
    std::size_t culled_instances = 0;
    std::size_t upload_bytes = 0;
    std::size_t visible_terrain_pages = 0;
    std::size_t visible_road_pages = 0;
    std::size_t visible_building_pages = 0;
    std::string_view zoom_band = "CLOSE";
    double visible_width_km = 0.0;
    double world_height = 16.0;
    double camera_distance = 8.0;
    double target_height = 0.0;
    double zoom_factor = 1.0;
    double camera_x = 0.0;
    double camera_y = 0.0;
    double camera_z = 0.0;
    double target_x = 0.0;
    double target_z = 0.0;
    bool visible = true;
};

struct PlayerUiPresentation {
    PlayerHudSnapshot hud{};
    FramePerfOverlay perf{};
    std::span<const Notification> notifications;
    std::string_view feedback = "READY";
    double estimated_cost = 0.0;
    bool preview_active = false;
    bool preview_valid = true;
    std::string_view management_title;
    std::string_view station_extension_feedback;
    double station_extension_cost = 0.0;
    std::span<const UiTextRow> management_rows;
    std::string_view legend_title;
    std::array<double, 5> legend_values{};
    std::uint8_t legend_value_count = 0U;
    std::span<const double> graph_values;
    std::string_view build_version = shipping::build_version;
    std::string_view product_label = "METROPLEX";
    std::string_view city_name = "METROPLEX";
    std::uint64_t calendar_year = 1950U;
    std::uint8_t calendar_month = 1U;
    std::uint8_t clock_hour = 8U;
    std::uint8_t clock_minute = 0U;
    std::string_view day_phase = "朝";
    std::array<double, 4> demand_values{};
    std::array<HudStatus, 12> city_status{};
    std::uint8_t city_status_count = 0U;
    std::span<const UiFeedItem> city_feed;
    TutorialSnapshot tutorial{};
    bool context_panel_visible = true;
};

struct PlayerUiBuildMetrics {
    double cpu_ms = 0.0;
    std::size_t vertices = 0;
    std::size_t indices = 0;
    std::size_t glyphs = 0;
    std::size_t missing_glyphs = 0;
    std::size_t atlas_pages = 0;
    std::size_t text_draws = 0;
    std::size_t icons = 0;
    std::size_t icon_atlas_pages = 0;
    std::size_t icon_atlas_bytes = 0;
};

[[nodiscard]] PlayerUiMesh build_player_ui_mesh(std::uint32_t width, std::uint32_t height,
    const PlayerUiState& state, const PlayerUiPresentation& presentation,
    PlayerUiBuildMetrics* metrics = nullptr);

} // namespace metroplex::ui
