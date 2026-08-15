#include "engine/ui/player_ui_render.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <format>
#include <string>

namespace metroplex::ui {
namespace {

using Color = std::array<float, 4>;
constexpr Color panel{0.055F, 0.105F, 0.16F, 0.91F};
constexpr Color panel_light{0.09F, 0.17F, 0.24F, 0.94F};
constexpr Color border{0.26F, 0.72F, 0.77F, 0.95F};
constexpr Color text{0.88F, 0.96F, 0.97F, 1.0F};
constexpr Color muted{0.52F, 0.66F, 0.70F, 1.0F};
constexpr Color accent{0.15F, 0.83F, 0.74F, 1.0F};
constexpr Color selected{0.10F, 0.48F, 0.50F, 0.98F};
constexpr Color warning{1.0F, 0.66F, 0.16F, 1.0F};
constexpr Color critical{0.96F, 0.24F, 0.22F, 1.0F};

struct Canvas {
    PlayerUiMesh mesh;
    float width = 1.0F;
    float height = 1.0F;
    std::size_t glyphs = 0U;

    void quad(UiRect rect, Color color) {
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        const auto point = [this](float x, float y, Color c) {
            return UiRenderVertex{{x * 2.0F / width - 1.0F, 1.0F - y * 2.0F / height}, {c[0], c[1], c[2], c[3]}};
        };
        mesh.vertices.push_back(point(rect.x, rect.y, color));
        mesh.vertices.push_back(point(rect.x + rect.width, rect.y, color));
        mesh.vertices.push_back(point(rect.x + rect.width, rect.y + rect.height, color));
        mesh.vertices.push_back(point(rect.x, rect.y + rect.height, color));
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    }

    void outline(UiRect rect, float thickness, Color color) {
        quad({rect.x, rect.y, rect.width, thickness}, color);
        quad({rect.x, rect.y + rect.height - thickness, rect.width, thickness}, color);
        quad({rect.x, rect.y, thickness, rect.height}, color);
        quad({rect.x + rect.width - thickness, rect.y, thickness, rect.height}, color);
    }
};

std::array<std::uint8_t, 7> glyph(char value) noexcept {
    switch (value) {
    case 'A': return {14,17,17,31,17,17,17}; case 'B': return {30,17,17,30,17,17,30};
    case 'C': return {14,17,16,16,16,17,14}; case 'D': return {30,17,17,17,17,17,30};
    case 'E': return {31,16,16,30,16,16,31}; case 'F': return {31,16,16,30,16,16,16};
    case 'G': return {14,17,16,23,17,17,14}; case 'H': return {17,17,17,31,17,17,17};
    case 'I': return {31,4,4,4,4,4,31}; case 'J': return {7,2,2,2,18,18,12};
    case 'K': return {17,18,20,24,20,18,17}; case 'L': return {16,16,16,16,16,16,31};
    case 'M': return {17,27,21,21,17,17,17}; case 'N': return {17,25,21,19,17,17,17};
    case 'O': return {14,17,17,17,17,17,14}; case 'P': return {30,17,17,30,16,16,16};
    case 'Q': return {14,17,17,17,21,18,13}; case 'R': return {30,17,17,30,20,18,17};
    case 'S': return {15,16,16,14,1,1,30}; case 'T': return {31,4,4,4,4,4,4};
    case 'U': return {17,17,17,17,17,17,14}; case 'V': return {17,17,17,17,17,10,4};
    case 'W': return {17,17,17,21,21,21,10}; case 'X': return {17,17,10,4,10,17,17};
    case 'Y': return {17,17,10,4,4,4,4}; case 'Z': return {31,1,2,4,8,16,31};
    case '0': return {14,17,19,21,25,17,14}; case '1': return {4,12,4,4,4,4,14};
    case '2': return {14,17,1,2,4,8,31}; case '3': return {30,1,1,14,1,1,30};
    case '4': return {2,6,10,18,31,2,2}; case '5': return {31,16,16,30,1,1,30};
    case '6': return {14,16,16,30,17,17,14}; case '7': return {31,1,2,4,8,8,8};
    case '8': return {14,17,17,14,17,17,14}; case '9': return {14,17,17,15,1,1,14};
    case '$': return {4,15,20,14,5,30,4}; case '%': return {17,2,4,8,16,17,0};
    case '/': return {1,2,2,4,8,8,16}; case '-': return {0,0,0,31,0,0,0};
    case '+': return {0,4,4,31,4,4,0}; case '.': return {0,0,0,0,0,12,12};
    case ':': return {0,12,12,0,12,12,0}; case '!': return {4,4,4,4,4,0,4};
    case '>': return {16,8,4,2,4,8,16}; case '<': return {1,2,4,8,4,2,1};
    case '#': return {10,31,10,10,31,10,0}; case ' ': return {};
    default: return {31,1,2,4,0,4,0};
    }
}

void label(Canvas& canvas, float x, float y, std::string_view value, float pixel, Color color) {
    for (const char raw : value) {
        const char character = raw >= 'a' && raw <= 'z' ? static_cast<char>(raw - 'a' + 'A') : raw;
        const auto rows = glyph(character);
        bool visible = false;
        for (std::size_t row = 0; row < rows.size(); ++row) {
            for (std::size_t column = 0; column < 5U; ++column) {
                if ((rows[row] & (1U << (4U - column))) == 0U) continue;
                canvas.quad({x + static_cast<float>(column) * pixel, y + static_cast<float>(row) * pixel, pixel, pixel}, color);
                visible = true;
            }
        }
        if (visible) ++canvas.glyphs;
        x += pixel * 6.0F;
    }
}

std::string compact_number(double value, bool currency = false) {
    const char* suffix = "";
    double display = value;
    if (std::abs(display) >= 1.0e9) { display /= 1.0e9; suffix = "B"; }
    else if (std::abs(display) >= 1.0e6) { display /= 1.0e6; suffix = "M"; }
    else if (std::abs(display) >= 1.0e3) { display /= 1.0e3; suffix = "K"; }
    const auto body = suffix[0] == '\0' ? std::format("{:.0f}", display) : std::format("{:.1f}{}", display, suffix);
    return currency ? "$" + body : body;
}

std::string_view category_title(BuildCategory category) noexcept {
    switch (category) {
    case BuildCategory::Roads: return "ROAD CONSTRUCTION";
    case BuildCategory::Rail: return "RAIL TRANSIT";
    case BuildCategory::Zoning: return "ZONING BRUSH";
    case BuildCategory::Utilities: return "UTILITY NETWORKS";
    case BuildCategory::Civic: return "CIVIC SERVICES";
    case BuildCategory::Demolition: return "DEMOLITION";
    case BuildCategory::Data: return "DATA VIEWS";
    }
    return "TOOLS";
}

Color category_color(BuildCategory category) noexcept {
    switch (category) {
    case BuildCategory::Roads: return {0.22F, 0.68F, 0.90F, 1.0F};
    case BuildCategory::Rail: return {0.96F, 0.55F, 0.18F, 1.0F};
    case BuildCategory::Zoning: return {0.35F, 0.82F, 0.42F, 1.0F};
    case BuildCategory::Utilities: return {0.68F, 0.52F, 0.95F, 1.0F};
    case BuildCategory::Civic: return {0.94F, 0.65F, 0.18F, 1.0F};
    case BuildCategory::Demolition: return critical;
    case BuildCategory::Data: return {0.24F, 0.78F, 0.88F, 1.0F};
    }
    return accent;
}

void draw_control(Canvas& canvas, const UiControl& control, float scale, BuildCategory category) {
    const Color fill = control.selected ? selected : panel_light;
    canvas.quad(control.bounds, fill);
    canvas.outline(control.bounds, std::max(1.0F, scale), control.selected ? category_color(category) : border);
    const float icon_pixel = std::max(1.25F, 2.1F * scale);
    if (control.bounds.width > 90.0F * scale) {
        label(canvas, control.bounds.x + 10.0F * scale,
            control.bounds.y + (control.bounds.height - icon_pixel * 7.0F) * 0.5F,
            control.short_label, icon_pixel, control.selected ? text : muted);
        label(canvas, control.bounds.x + 31.0F * scale, control.bounds.y + 8.0F * scale,
            control.label, 1.5F * scale, control.selected ? text : muted);
    } else {
        const float label_width = static_cast<float>(control.short_label.size()) * icon_pixel * 6.0F;
        label(canvas, control.bounds.x + (control.bounds.width - label_width) * 0.5F,
            control.bounds.y + (control.bounds.height - icon_pixel * 7.0F) * 0.5F,
            control.short_label, icon_pixel, control.selected ? text : muted);
    }
}

} // namespace

PlayerUiMesh build_player_ui_mesh(std::uint32_t width, std::uint32_t height, const PlayerUiState& state,
    const PlayerUiPresentation& presentation, PlayerUiBuildMetrics* metrics) {
    const auto start = std::chrono::steady_clock::now();
    Canvas canvas{{}, static_cast<float>(std::max(width, 1U)), static_cast<float>(std::max(height, 1U))};
    const auto layout = build_player_ui_layout(width, height, state);
    if (!layout.valid(width, height)) return {};
    const float s = layout.scale;

    if (state.screen == UiScreen::MainMenu || state.screen == UiScreen::PauseMenu || state.screen == UiScreen::DemoEnding) {
        canvas.quad({0.0F, 0.0F, canvas.width, canvas.height}, {0.018F, 0.045F, 0.075F, 1.0F});
        const UiRect panel_rect{canvas.width * 0.25F, canvas.height * 0.12F, canvas.width * 0.50F, canvas.height * 0.78F};
        canvas.quad(panel_rect, panel); canvas.outline(panel_rect, 2.0F * s, accent);
        const auto title = state.screen == UiScreen::MainMenu ? presentation.product_label : state.screen == UiScreen::PauseMenu ? "PAUSED" : "DEMO COMPLETE";
        label(canvas, panel_rect.x + 24.0F * s, panel_rect.y + 24.0F * s, title, 2.6F * s, text);
        label(canvas, panel_rect.x + 24.0F * s, panel_rect.y + 58.0F * s,
            "BUILD " + std::string(presentation.build_version), 1.35F * s, muted);
        if (state.screen == UiScreen::DemoEnding) {
            label(canvas, panel_rect.x + 24.0F * s, panel_rect.y + 90.0F * s, "CITY SAVE RETAINED", 1.35F * s, accent);
            label(canvas, panel_rect.x + 24.0F * s, panel_rect.y + 112.0F * s, "FULL VERSION CONTINUATION READY", 1.25F * s, text);
        }
        for (const auto& control : layout.controls) draw_control(canvas, control, s, state.category);
        if (metrics != nullptr) {
            metrics->cpu_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            metrics->vertices = canvas.mesh.vertices.size(); metrics->indices = canvas.mesh.indices.size(); metrics->glyphs = canvas.glyphs;
        }
        return std::move(canvas.mesh);
    }

    canvas.quad(layout.top_nav, panel);
    canvas.outline(layout.top_nav, 2.0F * s, border);
    if (presentation.perf.visible) {
        const auto fps = presentation.perf.fps > 0.0 ? std::format("{:.0f} FPS", presentation.perf.fps) : "FPS --";
        const auto timing = std::format("CPU {:.1f} GPU {:.1f} SIM {:.1f}",
            presentation.perf.cpu_ms, presentation.perf.gpu_ms, presentation.perf.simulation_ms);
        const auto camera_info = std::format("{} H{:.0f} V{:.1f}KM D{:.0f} T{:.1f}@{:.0f},{:.0f} E{:.0f},{:.0f},{:.0f}",
            presentation.perf.zoom_band, presentation.perf.world_height,
            presentation.perf.visible_width_km, presentation.perf.camera_distance,
            presentation.perf.target_height, presentation.perf.target_x, presentation.perf.target_z,
            presentation.perf.camera_x,
            presentation.perf.camera_y, presentation.perf.camera_z);
        const auto workload = std::format("DRAW {} TRI {} I{}/{} ID{} C{} UP {:.1f}K T{} R{} B{}",
            presentation.perf.draw_calls, presentation.perf.triangles,
            presentation.perf.instances, presentation.perf.resident_instances,
            presentation.perf.instance_draws, presentation.perf.culled_instances,
            static_cast<double>(presentation.perf.upload_bytes) / 1024.0,
            presentation.perf.visible_terrain_pages, presentation.perf.visible_road_pages,
            presentation.perf.visible_building_pages);
        label(canvas, layout.top_nav.x + 10.0F * s, layout.top_nav.y + 34.0F * s, fps, 1.15F * s, accent);
        label(canvas, layout.top_nav.x + 88.0F * s, layout.top_nav.y + 34.0F * s, timing, 1.05F * s, muted);
        label(canvas, layout.top_nav.x + 300.0F * s, layout.top_nav.y + 34.0F * s, camera_info, 1.05F * s, accent);
        label(canvas, layout.top_nav.x + 920.0F * s, layout.top_nav.y + 34.0F * s, workload, 1.05F * s, text);
    }
    canvas.quad(layout.left_rail, panel);
    canvas.outline(layout.left_rail, 2.0F * s, border);
    canvas.quad(layout.bottom_hud, panel);
    canvas.outline(layout.bottom_hud, 2.0F * s, border);
    if (presentation.context_panel_visible) {
        canvas.quad(layout.context_panel, panel);
        canvas.outline(layout.context_panel, 2.0F * s, category_color(state.category));
        canvas.quad({layout.context_panel.x, layout.context_panel.y, layout.context_panel.width, 30.0F * s}, panel_light);
        label(canvas, layout.context_panel.x + 13.0F * s, layout.context_panel.y + 9.0F * s,
            category_title(state.category), 1.65F * s, text);
    }

    if (state.screen != UiScreen::NewGameSetup) {
        for (const auto& control : layout.controls) {
            const bool inside_context = control.bounds.x < layout.context_panel.x + layout.context_panel.width &&
                control.bounds.x + control.bounds.width > layout.context_panel.x &&
                control.bounds.y < layout.context_panel.y + layout.context_panel.height &&
                control.bounds.y + control.bounds.height > layout.context_panel.y;
            if (presentation.context_panel_visible || !inside_context) {
                draw_control(canvas, control, s, state.category);
            }
        }
    }

    const bool tutorial_screen = state.screen != UiScreen::MainMenu && state.screen != UiScreen::PauseMenu &&
        state.screen != UiScreen::DemoEnding && state.screen != UiScreen::NewGameSetup;
    if (presentation.tutorial.visible && tutorial_screen) {
        const float tutorial_width = std::min(720.0F * s, canvas.width - 450.0F * s);
        const UiRect tutorial_panel{90.0F * s, 76.0F * s, tutorial_width, 122.0F * s};
        canvas.quad(tutorial_panel, {0.025F, 0.065F, 0.105F, 0.97F});
        canvas.outline(tutorial_panel, 2.0F * s, accent);
        label(canvas, tutorial_panel.x + 14.0F * s, tutorial_panel.y + 12.0F * s,
            presentation.tutorial.title.substr(0U, 40U), 1.65F * s, accent);
        label(canvas, tutorial_panel.x + 14.0F * s, tutorial_panel.y + 42.0F * s,
            presentation.tutorial.instruction.substr(0U, 86U), 1.25F * s, text);
        if (!presentation.tutorial.hint.empty()) label(canvas, tutorial_panel.x + 14.0F * s, tutorial_panel.y + 67.0F * s,
            presentation.tutorial.hint.substr(0U, 86U), 1.15F * s, warning);
        const UiRect progress{tutorial_panel.x + 14.0F * s, tutorial_panel.y + 99.0F * s, tutorial_panel.width - 28.0F * s, 9.0F * s};
        canvas.quad(progress, {0.07F, 0.13F, 0.18F, 1.0F});
        canvas.quad({progress.x, progress.y, progress.width * std::clamp(presentation.tutorial.progress, 0.0F, 1.0F), progress.height}, accent);
        if (const auto target = tutorial_highlight_control(presentation.tutorial.highlight, state)) {
            const auto found = std::find_if(layout.controls.begin(), layout.controls.end(), [target](const auto& control) { return control.id == *target; });
            if (found != layout.controls.end()) canvas.outline(found->bounds, 3.0F * s, warning);
        }
    }

    const float stats_x = layout.bottom_hud.x + 236.0F * s;
    label(canvas, stats_x, layout.bottom_hud.y + 15.0F * s, "CITY STATUS", 1.5F * s, muted);
    label(canvas, stats_x, layout.bottom_hud.y + 38.0F * s,
        "CASH " + compact_number(presentation.hud.municipal_cash, true), 1.8F * s, text);
    label(canvas, stats_x, layout.bottom_hud.y + 63.0F * s,
        "POP " + compact_number(static_cast<double>(presentation.hud.population)), 1.8F * s, text);
    const double balance = presentation.hud.revenue - presentation.hud.expenses;
    label(canvas, stats_x + 190.0F * s, layout.bottom_hud.y + 38.0F * s,
        "BAL " + compact_number(balance, true), 1.7F * s, balance < 0.0 ? critical : accent);
    label(canvas, stats_x + 190.0F * s, layout.bottom_hud.y + 63.0F * s,
        "WARN " + std::to_string(presentation.hud.warning_count), 1.7F * s,
        presentation.hud.warning_count == 0U ? muted : warning);

    const float ticker_x = layout.bottom_hud.x + 545.0F * s;
    const float ticker_width = std::max(120.0F * s, layout.bottom_hud.width - 560.0F * s);
    canvas.quad({ticker_x, layout.bottom_hud.y + 14.0F * s, ticker_width, 74.0F * s}, panel_light);
    canvas.outline({ticker_x, layout.bottom_hud.y + 14.0F * s, ticker_width, 74.0F * s}, s, border);
    label(canvas, ticker_x + 12.0F * s, layout.bottom_hud.y + 26.0F * s,
        "ACTIVE " + std::string(tool_name(presentation.hud.active_tool)), 1.5F * s, accent);
    const auto feedback_color = presentation.preview_active && !presentation.preview_valid ? critical : text;
    label(canvas, ticker_x + 12.0F * s, layout.bottom_hud.y + 49.0F * s,
        presentation.feedback.substr(0U, 38U), 1.45F * s, feedback_color);
    if (presentation.preview_active) {
        label(canvas, ticker_x + ticker_width - 125.0F * s, layout.bottom_hud.y + 26.0F * s,
            "COST " + compact_number(presentation.estimated_cost, true), 1.35F * s, warning);
    }

    if (state.category == BuildCategory::Data) {
        const float legend_y = layout.context_panel.y + layout.context_panel.height - 33.0F * s;
        label(canvas, layout.context_panel.x + 16.0F * s, legend_y,
            presentation.legend_title.empty() ? "LOW" : presentation.legend_title.substr(0U, 12U), 1.3F * s, muted);
        for (int index = 0; index < 6; ++index) {
            const float t = static_cast<float>(index) / 5.0F;
            canvas.quad({layout.context_panel.x + 72.0F * s + static_cast<float>(index) * 38.0F * s,
                legend_y - 2.0F * s, 38.0F * s, 14.0F * s}, {0.08F + 0.8F * t, 0.72F - 0.4F * t, 0.85F - 0.7F * t, 0.92F});
        }
        label(canvas, layout.context_panel.x + 316.0F * s, legend_y, "HIGH", 1.3F * s, text);
        if (presentation.legend_value_count >= 2U) {
            label(canvas, layout.context_panel.x + 70.0F * s, legend_y + 17.0F * s,
                compact_number(presentation.legend_values.front()), 1.1F * s, muted);
            label(canvas, layout.context_panel.x + 285.0F * s, legend_y + 17.0F * s,
                compact_number(presentation.legend_values[presentation.legend_value_count - 1U]), 1.1F * s, text);
        }
    }

    if (state.screen != UiScreen::City) {
        const UiRect modal{canvas.width * 0.18F, canvas.height * 0.13F, canvas.width * 0.64F, canvas.height * 0.66F};
        canvas.quad(modal, {0.035F, 0.075F, 0.12F, 0.97F});
        canvas.outline(modal, 2.0F * s, accent);
        canvas.quad({modal.x, modal.y, modal.width, 44.0F * s}, panel_light);
        label(canvas, modal.x + 18.0F * s, modal.y + 14.0F * s,
            presentation.management_title.empty() ? "CITY MANAGEMENT" : presentation.management_title.substr(0U, 42U), 2.0F * s, text);
        const auto shown = std::min<std::size_t>(presentation.management_rows.size(), 14U);
        for (std::size_t index = 0U; index < shown; ++index) {
            const float row_y = modal.y + (66.0F + 31.0F * static_cast<float>(index)) * s;
            if (index % 2U == 0U) canvas.quad({modal.x + 14.0F * s, row_y - 8.0F * s, modal.width - 28.0F * s, 27.0F * s}, {0.07F, 0.14F, 0.20F, 0.75F});
            label(canvas, modal.x + 25.0F * s, row_y, presentation.management_rows[index].label.substr(0U, 28U), 1.45F * s, muted);
            label(canvas, modal.x + modal.width * 0.55F, row_y, presentation.management_rows[index].value.substr(0U, 26U), 1.5F * s, text);
        }
        for (const auto& control : layout.controls) {
            if (state.screen == UiScreen::NewGameSetup ||
                static_cast<std::uint8_t>(control.id) >= static_cast<std::uint8_t>(UiControlId::TaxResidentialDown)) {
                draw_control(canvas, control, s, state.category);
            }
        }
        if (state.screen == UiScreen::Statistics && presentation.graph_values.size() >= 2U) {
            const UiRect graph{modal.x + 24.0F * s, modal.y + modal.height - 145.0F * s,
                modal.width - 48.0F * s, 112.0F * s};
            canvas.quad(graph, {0.025F, 0.06F, 0.09F, 0.95F}); canvas.outline(graph, s, border);
            const auto [minimum, maximum] = std::minmax_element(presentation.graph_values.begin(), presentation.graph_values.end());
            const double range = *maximum > *minimum ? *maximum - *minimum : 1.0;
            const auto count = std::min<std::size_t>(presentation.graph_values.size(), 128U);
            const auto offset = presentation.graph_values.size() - count;
            for (std::size_t index = 0U; index < count; ++index) {
                const float x = graph.x + static_cast<float>(index) / static_cast<float>(count - 1U) * (graph.width - 3.0F * s);
                const float normalized = static_cast<float>((presentation.graph_values[offset + index] - *minimum) / range);
                const float y = graph.y + graph.height - 8.0F * s - normalized * (graph.height - 20.0F * s);
                canvas.quad({x, y, std::max(2.0F, 2.0F * s), std::max(2.0F, 2.0F * s)}, accent);
            }
            label(canvas, graph.x + 8.0F * s, graph.y + 8.0F * s, "POPULATION HISTORY", 1.2F * s, muted);
        }
    } else if (!presentation.management_rows.empty()) {
        const UiRect inspector{canvas.width - 350.0F * s, 118.0F * s, 330.0F * s,
            std::min(430.0F * s, canvas.height - 250.0F * s)};
        canvas.quad(inspector, {0.035F, 0.075F, 0.12F, 0.96F});
        canvas.outline(inspector, 2.0F * s, accent);
        canvas.quad({inspector.x, inspector.y, inspector.width, 38.0F * s}, panel_light);
        label(canvas, inspector.x + 14.0F * s, inspector.y + 12.0F * s,
            presentation.management_title.substr(0U, 30U), 1.7F * s, text);
        const auto shown = std::min<std::size_t>(presentation.management_rows.size(), 11U);
        for (std::size_t index = 0U; index < shown; ++index) {
            const float row_y = inspector.y + (55.0F + 31.0F * static_cast<float>(index)) * s;
            label(canvas, inspector.x + 14.0F * s, row_y, presentation.management_rows[index].label.substr(0U, 18U), 1.25F * s, muted);
            label(canvas, inspector.x + 145.0F * s, row_y, presentation.management_rows[index].value.substr(0U, 20U), 1.25F * s, text);
        }
    }

    if (!presentation.notifications.empty()) {
        const std::size_t shown = std::min<std::size_t>(presentation.notifications.size(), 3U);
        UiRect notification = layout.notification_panel;
        notification.height = (24.0F + static_cast<float>(shown) * 22.0F) * s;
        canvas.quad(notification, panel);
        canvas.outline(notification, 2.0F * s, warning);
        label(canvas, notification.x + 11.0F * s, notification.y + 9.0F * s, "CITY ALERTS", 1.4F * s, warning);
        for (std::size_t index = 0; index < shown; ++index) {
            const auto& item = presentation.notifications[presentation.notifications.size() - shown + index];
            const Color item_color = item.severity == NotificationSeverity::Critical ? critical :
                item.severity == NotificationSeverity::Warning ? warning : text;
            label(canvas, notification.x + 11.0F * s, notification.y + (31.0F + 22.0F * static_cast<float>(index)) * s,
                item.message_key.substr(0U, 28U), 1.3F * s, item_color);
        }
    }

    if (metrics != nullptr) {
        metrics->cpu_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        metrics->vertices = canvas.mesh.vertices.size();
        metrics->indices = canvas.mesh.indices.size();
        metrics->glyphs = canvas.glyphs;
    }
    return std::move(canvas.mesh);
}

} // namespace metroplex::ui
