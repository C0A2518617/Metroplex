#include "engine/ui/player_ui_render.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <format>
#include <string>
#include <utility>

namespace metroplex::ui {
namespace {

using Color = std::array<float, 4>;

// The reference uses restrained, dark acrylic surfaces. The mesh renderer has
// no blur pass, so translucency, a faint rim, and layered shadows carry the
// same hierarchy without turning the HUD into opaque desktop chrome.
constexpr Color hud{0.039F, 0.063F, 0.090F, 0.70F};
constexpr Color dense{0.059F, 0.090F, 0.129F, 0.88F};
constexpr Color modal{0.031F, 0.055F, 0.082F, 0.96F};
constexpr Color button{0.067F, 0.102F, 0.141F, 0.76F};
constexpr Color button_hover{0.114F, 0.161F, 0.216F, 0.92F};
constexpr Color line{1.0F, 1.0F, 1.0F, 0.11F};
constexpr Color line_soft{1.0F, 1.0F, 1.0F, 0.07F};
constexpr Color text{0.929F, 0.957F, 0.984F, 1.0F};
constexpr Color muted{0.624F, 0.690F, 0.761F, 1.0F};
constexpr Color accent{0.216F, 0.780F, 1.0F, 1.0F};
constexpr Color warn{1.0F, 0.702F, 0.278F, 1.0F};
constexpr Color danger{1.0F, 0.353F, 0.396F, 1.0F};
constexpr Color ok{0.435F, 0.820F, 0.549F, 1.0F};
constexpr Color accent_fill{0.216F, 0.780F, 1.0F, 0.16F};
constexpr Color shadow_far{0.0F, 0.0F, 0.0F, 0.10F};
constexpr Color shadow_near{0.0F, 0.0F, 0.0F, 0.22F};

struct ScreenPoint { float x = 0.0F; float y = 0.0F; };

struct Canvas {
    PlayerUiMesh mesh;
    float width = 1.0F;
    float height = 1.0F;
    float ui_scale = 1.0F;
    std::size_t glyphs = 0U;
    std::size_t icons_drawn = 0U;
    UiFontSystem& fonts = UiFontSystem::instance();
    UiIconSystem& icon_system = UiIconSystem::instance();

    [[nodiscard]] UiRenderVertex point(float x, float y, Color color) const noexcept {
        return {{x * 2.0F / width - 1.0F, 1.0F - y * 2.0F / height},
            {color[0], color[1], color[2], color[3]}, {0.0F, 0.0F}, 0.0F, 0.0F};
    }

    void free_quad(const std::array<ScreenPoint, 4>& points, Color color) {
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        for (const auto& value : points) mesh.vertices.push_back(point(value.x, value.y, color));
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    }

    void quad(UiRect rect, Color color) {
        if (rect.width <= 0.0F || rect.height <= 0.0F) return;
        free_quad({{{rect.x, rect.y}, {rect.x + rect.width, rect.y},
            {rect.x + rect.width, rect.y + rect.height}, {rect.x, rect.y + rect.height}}}, color);
    }

    // A seven-band rounded rectangle. Every band is still an ordinary quad,
    // preserving the six-indices-per-primitive contract.
    void rounded(UiRect rect, float radius, Color color) {
        if (rect.width <= 0.0F || rect.height <= 0.0F) return;
        const float r = std::clamp(radius, 0.0F, std::min(rect.width, rect.height) * 0.5F);
        if (r < 1.0F) {
            quad(rect, color);
            return;
        }
        const float quarter = r * 0.25F;
        const float middle = r * 0.30F;
        const float shoulder = r - quarter - middle;
        quad({rect.x + r * 0.67F, rect.y, rect.width - r * 1.34F, quarter}, color);
        quad({rect.x + r * 0.30F, rect.y + quarter, rect.width - r * 0.60F, middle}, color);
        quad({rect.x + r * 0.10F, rect.y + quarter + middle,
            rect.width - r * 0.20F, shoulder}, color);
        quad({rect.x, rect.y + r, rect.width, rect.height - r * 2.0F}, color);
        quad({rect.x + r * 0.10F, rect.y + rect.height - r,
            rect.width - r * 0.20F, shoulder}, color);
        quad({rect.x + r * 0.30F, rect.y + rect.height - quarter - middle,
            rect.width - r * 0.60F, middle}, color);
        quad({rect.x + r * 0.67F, rect.y + rect.height - quarter,
            rect.width - r * 1.34F, quarter}, color);
    }

    void outline(UiRect rect, float thickness, Color color) {
        if (rect.width <= 0.0F || rect.height <= 0.0F || thickness <= 0.0F) return;
        quad({rect.x, rect.y, rect.width, thickness}, color);
        quad({rect.x, rect.y + rect.height - thickness, rect.width, thickness}, color);
        quad({rect.x, rect.y, thickness, rect.height}, color);
        quad({rect.x + rect.width - thickness, rect.y, thickness, rect.height}, color);
    }

    void segment(float x1, float y1, float x2, float y2, float thickness, Color color) {
        const float dx = x2 - x1;
        const float dy = y2 - y1;
        const float length = std::sqrt(dx * dx + dy * dy);
        if (length <= 0.001F || thickness <= 0.0F) return;
        const float nx = -dy / length * thickness * 0.5F;
        const float ny = dx / length * thickness * 0.5F;
        free_quad({{{x1 + nx, y1 + ny}, {x2 + nx, y2 + ny},
            {x2 - nx, y2 - ny}, {x1 - nx, y1 - ny}}}, color);
    }

    void textured_quad(UiRect rect, float u0, float v0, float u1, float v1, Color color,
        float texture_mode = 1.0F, float texture_layer = 0.0F) {
        if (rect.width <= 0.0F || rect.height <= 0.0F) return;
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        const auto make = [this, color, texture_mode, texture_layer](float x, float y, float u, float v) {
            auto result = point(x, y, color);
            result.texcoord[0] = u;
            result.texcoord[1] = v;
            result.texture_mode = texture_mode;
            result.texture_layer = texture_layer;
            return result;
        };
        mesh.vertices.push_back(make(rect.x, rect.y, u0, v0));
        mesh.vertices.push_back(make(rect.x + rect.width, rect.y, u1, v0));
        mesh.vertices.push_back(make(rect.x + rect.width, rect.y + rect.height, u1, v1));
        mesh.vertices.push_back(make(rect.x, rect.y + rect.height, u0, v1));
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    }

    void icon(UiIcon icon_id, UiRect rect, Color color) {
        if (icon_id == UiIcon::None || rect.width <= 0.0F || rect.height <= 0.0F) return;
        const auto entry = icon_system.resolve(icon_id, std::max(rect.width, rect.height));
        if (entry.icon == UiIcon::None || entry.pixel_width == 0U || entry.pixel_height == 0U) return;
        const float fit = std::min(rect.width / static_cast<float>(entry.pixel_width),
            rect.height / static_cast<float>(entry.pixel_height));
        const float width_px = static_cast<float>(entry.pixel_width) * fit;
        const float height_px = static_cast<float>(entry.pixel_height) * fit;
        const UiRect fitted{rect.x + (rect.width - width_px) * 0.5F,
            rect.y + (rect.height - height_px) * 0.5F, width_px, height_px};
        textured_quad(fitted, entry.u0, entry.v0, entry.u1, entry.v1, color,
            2.0F, static_cast<float>(entry.page));
        ++icons_drawn;
    }
};

[[nodiscard]] UiRect inset(UiRect rect, float amount) noexcept {
    return {rect.x + amount, rect.y + amount,
        std::max(0.0F, rect.width - amount * 2.0F),
        std::max(0.0F, rect.height - amount * 2.0F)};
}

void surface(Canvas& canvas, UiRect rect, Color fill, float radius, float scale,
    Color edge = line, bool shadow = true) {
    if (rect.width <= 0.0F || rect.height <= 0.0F) return;
    if (shadow) {
        canvas.rounded({rect.x - 3.0F * scale, rect.y + 7.0F * scale,
            rect.width + 6.0F * scale, rect.height + 3.0F * scale},
            radius + 3.0F * scale, shadow_far);
        canvas.rounded({rect.x - 1.0F * scale, rect.y + 3.0F * scale,
            rect.width + 2.0F * scale, rect.height + 1.0F * scale},
            radius + scale, shadow_near);
    }
    canvas.rounded(rect, radius, edge);
    const float rim = std::max(1.0F, scale);
    canvas.rounded(inset(rect, rim), std::max(0.0F, radius - rim), fill);
}

[[nodiscard]] float text_font_size(float pixel, float ui_scale) noexcept {
    // `pixel` already includes the layout scale at call sites. Keep the
    // typography floor proportional to that same scale so a 720p HUD does not
    // receive 1080p-sized glyphs in a narrower panel.
    return std::max(14.0F * ui_scale, pixel * 13.0F);
}

void label(Canvas& canvas, float x, float y, std::string_view value, float pixel, Color color) {
    if (pixel <= 0.0F) return;
    // Existing call sites pass the legacy screen scale. Convert that scale into a
    // real logical font size while enforcing the typography minimum from the
    // reference: body text starts at 14px at 1080p/100% DPI and scales with
    // the layout at other resolutions.
    const float font_size = text_font_size(pixel, canvas.ui_scale);
    canvas.fonts.ensure_text(value);
    const auto atlas = canvas.fonts.atlas();
    const float scale = font_size / atlas->canonical_size;
    for (const auto codepoint : utf8_to_codepoints(value)) {
        const auto* glyph = canvas.fonts.find(codepoint);
        if (glyph == nullptr) continue;
        if (glyph->drawable) {
            canvas.textured_quad({x + glyph->bearing_x * scale, y + glyph->bearing_y * scale,
                glyph->width * scale, glyph->height * scale}, glyph->u0, glyph->v0, glyph->u1, glyph->v1, color);
            ++canvas.glyphs;
        }
        x += glyph->advance * scale;
    }
    canvas.fonts.note_text_draw();
}

[[nodiscard]] std::string ascii_text(std::string_view value, std::size_t maximum) {
    const auto codepoints = utf8_to_codepoints(value);
    const auto count = std::min(maximum, codepoints.size());
    return codepoints_to_utf8(std::span<const std::uint32_t>(codepoints.data(), count));
}

[[nodiscard]] float label_width(std::string_view value, float pixel, float ui_scale = 1.0F) {
    const float font_size = text_font_size(pixel, ui_scale);
    return UiFontSystem::instance().measure(value, font_size).width;
}

void centered_label(Canvas& canvas, UiRect rect, std::string_view value,
    float pixel, Color color) {
    const float x = rect.x + std::max(0.0F,
        (rect.width - label_width(value, pixel, canvas.ui_scale)) * 0.5F);
    const float font_size = text_font_size(pixel, canvas.ui_scale);
    const auto metrics = UiFontSystem::instance().measure(value, font_size);
    const float y = rect.y + std::max(0.0F, (rect.height - metrics.line_height) * 0.5F);
    label(canvas, x, y, value, pixel, color);
}

[[nodiscard]] std::string fit_text(std::string_view value, float max_width,
    float pixel, float ui_scale) {
    if (max_width <= 0.0F) return {};
    const auto source = utf8_to_codepoints(value);
    if (label_width(value, pixel, ui_scale) <= max_width) return std::string(value);
    constexpr std::string_view ellipsis = "...";
    for (std::size_t count = source.size(); count > 0U; --count) {
        auto candidate = codepoints_to_utf8(
            std::span<const std::uint32_t>(source.data(), count));
        candidate += ellipsis;
        if (label_width(candidate, pixel, ui_scale) <= max_width) return candidate;
    }
    return label_width(ellipsis, pixel, ui_scale) <= max_width ?
        std::string(ellipsis) : std::string{};
}

void fit_label(Canvas& canvas, UiRect rect, std::string_view value,
    float pixel, Color color, float horizontal_padding = 0.0F) {
    const float available = std::max(0.0F, rect.width - horizontal_padding * 2.0F);
    const auto fitted = fit_text(value, available, pixel, canvas.ui_scale);
    if (fitted.empty()) return;
    const float x = rect.x + horizontal_padding;
    const float y = rect.y + std::max(0.0F,
        (rect.height - text_font_size(pixel, canvas.ui_scale)) * 0.5F);
    label(canvas, x, y, fitted, pixel, color);
}

[[nodiscard]] UiIcon status_icon(const HudStatus& status) noexcept {
    if (status.icon != UiIcon::None) return status.icon;
    if (status.short_label == "PWR") return UiIcon::Electricity;
    if (status.short_label == "WTR") return UiIcon::Water;
    if (status.short_label == "SEW") return UiIcon::WaterSewage;
    if (status.short_label == "FIR") return UiIcon::Fire;
    if (status.short_label == "POL") return UiIcon::Police;
    if (status.short_label == "MED") return UiIcon::Healthcare;
    if (status.short_label == "EDU") return UiIcon::Education;
    if (status.short_label == "RD") return UiIcon::Roads;
    if (status.short_label == "HSE") return UiIcon::Buildings;
    if (status.short_label == "JOB") return UiIcon::Employment;
    if (status.short_label == "FIN") return UiIcon::Budget;
    if (status.short_label == "RAIL") return UiIcon::Rail;
    return UiIcon::None;
}

[[nodiscard]] UiIcon category_icon(BuildCategory category) noexcept {
    switch (category) {
    case BuildCategory::Roads: return UiIcon::Roads;
    case BuildCategory::Rail: return UiIcon::Transport;
    case BuildCategory::Zoning: return UiIcon::Zoning;
    case BuildCategory::Utilities: return UiIcon::WaterSewage;
    case BuildCategory::Civic: return UiIcon::CivicServices;
    case BuildCategory::Demolition: return UiIcon::Bulldozer;
    case BuildCategory::Data: return UiIcon::StatusInfoViews;
    }
    return UiIcon::Information;
}

[[nodiscard]] std::string compact_number(double value, bool currency = false) {
    const char* suffix = "";
    double display = value;
    if (std::abs(display) >= 1.0e9) { display /= 1.0e9; suffix = "B"; }
    else if (std::abs(display) >= 1.0e6) { display /= 1.0e6; suffix = "M"; }
    else if (std::abs(display) >= 1.0e3) { display /= 1.0e3; suffix = "K"; }
    const auto body = suffix[0] == '\0' ? std::format("{:.0f}", display) :
        std::format("{:.1f}{}", display, suffix);
    return currency ? "$" + body : body;
}

[[nodiscard]] std::string_view category_title(BuildCategory category) noexcept {
    switch (category) {
    case BuildCategory::Roads: return "ROAD CONSTRUCTION";
    case BuildCategory::Rail: return "RAIL TRANSIT";
    case BuildCategory::Zoning: return "ZONING";
    case BuildCategory::Utilities: return "UTILITY NETWORKS";
    case BuildCategory::Civic: return "CIVIC SERVICES";
    case BuildCategory::Demolition: return "DEMOLITION";
    case BuildCategory::Data: return "DATA VIEW";
    }
    return "TOOLS";
}

[[nodiscard]] Color category_color(BuildCategory category) noexcept {
    switch (category) {
    case BuildCategory::Roads: return accent;
    case BuildCategory::Rail: return warn;
    case BuildCategory::Zoning: return ok;
    case BuildCategory::Utilities: return {0.561F, 0.667F, 1.0F, 1.0F};
    case BuildCategory::Civic: return {0.929F, 0.655F, 0.286F, 1.0F};
    case BuildCategory::Demolition: return danger;
    case BuildCategory::Data: return accent;
    }
    return accent;
}

[[nodiscard]] Color severity_color(NotificationSeverity severity) noexcept {
    switch (severity) {
    case NotificationSeverity::Critical: return danger;
    case NotificationSeverity::Warning: return warn;
    case NotificationSeverity::Notice: return ok;
    case NotificationSeverity::Info: return accent;
    }
    return muted;
}

[[nodiscard]] Color quality_color(double quality) noexcept {
    if (!std::isfinite(quality)) return muted;
    if (quality >= 0.80) return ok;
    if (quality >= 0.55) return warn;
    return danger;
}

enum class ControlLook : std::uint8_t { Icon, Dock, Wide, Speed, Modal, Menu, Tutorial };

void draw_control(Canvas& canvas, const UiControl& control, float scale,
    BuildCategory category, ControlLook look) {
    const Color active_color = category_color(category);
    Color fill = control.selected ? accent_fill : control.hovered ? button_hover :
        (look == ControlLook::Menu ? Color{1.0F, 1.0F, 1.0F, 0.04F} : button);
    Color edge = control.selected ? active_color : control.hovered ?
        Color{accent[0], accent[1], accent[2], 0.56F} :
        (look == ControlLook::Menu ? Color{1.0F, 1.0F, 1.0F, 0.035F} : line_soft);
    if (!control.enabled) {
        fill[3] *= 0.38F;
        edge[3] *= 0.38F;
    }
    const float radius = (look == ControlLook::Speed ? 8.0F : 9.0F) * scale;
    const bool with_shadow = control.enabled &&
        (look == ControlLook::Icon || look == ControlLook::Menu);
    surface(canvas, control.bounds, fill, radius, scale, edge, with_shadow);
    if (control.selected) {
        Color indicator = active_color;
        if (!control.enabled) indicator[3] *= 0.38F;
        canvas.rounded({control.bounds.x + 4.0F * scale,
            control.bounds.y + control.bounds.height - 3.0F * scale,
            control.bounds.width - 8.0F * scale, 2.0F * scale}, scale, indicator);
    }

    const Color label_color = control.enabled ? (control.selected ? text : muted) :
        Color{muted[0], muted[1], muted[2], 0.38F};
    const Color icon_color = control.enabled ?
        (control.selected ? text : control.hovered ? text : muted) :
        Color{muted[0], muted[1], muted[2], 0.38F};
    if (look == ControlLook::Menu) {
        if (control.icon != UiIcon::None) {
            canvas.icon(control.icon,
                {control.bounds.x + 11.0F * scale,
                    control.bounds.y + (control.bounds.height - 20.0F * scale) * 0.5F,
                    20.0F * scale, 20.0F * scale}, icon_color);
        }
        fit_label(canvas,
            {control.bounds.x + (control.icon != UiIcon::None ? 40.0F : 12.0F) * scale,
                control.bounds.y,
                std::max(0.0F, control.bounds.width -
                    (control.icon != UiIcon::None ? 52.0F : 24.0F) * scale),
                control.bounds.height},
            ascii_text(control.label, 27U), 1.05F * scale, label_color);
    } else if (look == ControlLook::Wide) {
        if (control.icon != UiIcon::None) {
            canvas.icon(control.icon, {control.bounds.x + 8.0F * scale,
                control.bounds.y + (control.bounds.height - 18.0F * scale) * 0.5F,
                18.0F * scale, 18.0F * scale}, icon_color);
        } else {
            const auto short_text = ascii_text(control.short_label, 3U);
            label(canvas, control.bounds.x + 9.0F * scale,
                control.bounds.y + (control.bounds.height - 9.1F * scale) * 0.5F,
                short_text, 1.30F * scale, icon_color);
        }
        label(canvas, control.bounds.x + 34.0F * scale,
            control.bounds.y + (control.bounds.height - 7.7F * scale) * 0.5F,
            ascii_text(control.label, 22U), 1.10F * scale, label_color);
    } else if (look == ControlLook::Modal) {
        if (control.bounds.width <= 34.0F * scale) {
            centered_label(canvas, control.bounds,
                ascii_text(control.short_label, 2U),
                1.05F * scale, label_color);
        } else {
            centered_label(canvas, control.bounds,
                ascii_text(control.label, 12U),
                0.88F * scale, label_color);
        }
    } else if (look == ControlLook::Tutorial) {
        centered_label(canvas, control.bounds, "SKIP", 1.0F * scale, label_color);
    } else if (control.icon != UiIcon::None) {
        const float desired = (look == ControlLook::Speed ? 17.0F : 24.0F) * scale;
        const float available = std::max(0.0F,
            std::min(control.bounds.width, control.bounds.height) - 10.0F * scale);
        const float icon_size = std::min(desired, available);
        canvas.icon(control.icon, {control.bounds.x + (control.bounds.width - icon_size) * 0.5F,
            control.bounds.y + (control.bounds.height - icon_size) * 0.5F,
            icon_size, icon_size}, icon_color);
    } else {
        const auto short_text = ascii_text(control.short_label, 4U);
        const float pixel = (look == ControlLook::Dock ? 1.75F :
            look == ControlLook::Speed ? 1.35F : 1.85F) * scale;
        centered_label(canvas, control.bounds, short_text, pixel, label_color);
    }
}

void draw_hover_tooltip(Canvas& canvas, const PlayerUiLayout& layout, float scale) {
    const UiControl* hovered = nullptr;
    for (auto it = layout.controls.rbegin(); it != layout.controls.rend(); ++it) {
        if (it->enabled && it->hovered && !it->label.empty()) {
            hovered = &*it;
            break;
        }
    }
    if (hovered == nullptr) return;

    const auto content = ascii_text(ui_control_tooltip(hovered->id), 28U);
    const float pixel = 0.82F * scale;
    const float margin = 10.0F * scale;
    const float width = std::min(canvas.width - margin * 2.0F,
        std::max(86.0F * scale, label_width(content, pixel, scale) + 18.0F * scale));
    const float height = 25.0F * scale;
    float x = hovered->bounds.x + (hovered->bounds.width - width) * 0.5F;
    x = std::clamp(x, margin, std::max(margin, canvas.width - width - margin));
    float y = hovered->bounds.y - height - 8.0F * scale;
    if (y < margin) y = hovered->bounds.y + hovered->bounds.height + 8.0F * scale;
    y = std::clamp(y, margin, std::max(margin, canvas.height - height - margin));
    const UiRect tooltip{x, y, width, height};
    surface(canvas, tooltip, modal, 7.0F * scale, scale,
        {accent[0], accent[1], accent[2], 0.42F}, true);
    centered_label(canvas, tooltip, content, pixel, text);
}

[[nodiscard]] bool is_corner_control(UiControlId id) noexcept {
    return id == UiControlId::ToggleDataPanel || id == UiControlId::Overview || id == UiControlId::CityCenter ||
        id == UiControlId::QuickSave || id == UiControlId::OpenMenu;
}

[[nodiscard]] bool is_dock_control(UiControlId id) noexcept {
    switch (id) {
    case UiControlId::Roads: case UiControlId::Zoning: case UiControlId::Civic:
    case UiControlId::Rail: case UiControlId::Utilities: case UiControlId::Demolition:
    case UiControlId::FinanceScreen: case UiControlId::StatisticsScreen:
    case UiControlId::RailServicesScreen: case UiControlId::MunicipalitiesScreen: return true;
    default: return false;
    }
}

[[nodiscard]] bool is_speed_control(UiControlId id) noexcept {
    return id == UiControlId::Pause || id == UiControlId::SpeedOne ||
        id == UiControlId::SpeedTwo || id == UiControlId::SpeedFour;
}

[[nodiscard]] bool is_data_control(UiControlId id) noexcept {
    return (id >= UiControlId::DataDevelopment && id <= UiControlId::DataEconomy) || is_environment_view(id);
}

[[nodiscard]] bool is_context_control(UiControlId id) noexcept {
    return id == UiControlId::CloseContext ||
        (id >= UiControlId::RoadLocal && id <= UiControlId::DataEconomy);
}

struct DrawnControls {
    std::array<bool, 256> values{};

    [[nodiscard]] bool take(UiControlId id) noexcept {
        const auto index = static_cast<std::size_t>(static_cast<std::uint8_t>(id));
        if (values[index]) return false;
        values[index] = true;
        return true;
    }
};

[[nodiscard]] bool center_inside(const UiControl& control, UiRect rect) noexcept {
    return rect.contains(control.bounds.x + control.bounds.width * 0.5F,
        control.bounds.y + control.bounds.height * 0.5F);
}

void draw_top_status(Canvas& canvas, const PlayerUiLayout& layout,
    const PlayerUiPresentation& presentation, float scale) {
    const std::size_t count = std::min<std::size_t>(presentation.city_status_count,
        presentation.city_status.size());
    const float padding = 7.0F * scale;
    const float gap = 6.0F * scale;
    const float pill = 38.0F * scale;
    const float desired = count == 0U ? 132.0F * scale :
        padding * 2.0F + pill * static_cast<float>(count) +
            gap * static_cast<float>(count - 1U);
    const float tray_width = std::min(layout.top_nav.width, desired);
    const UiRect tray{layout.top_nav.x + (layout.top_nav.width - tray_width) * 0.5F,
        layout.top_nav.y, tray_width, layout.top_nav.height};
    surface(canvas, tray, {hud[0], hud[1], hud[2], 0.54F}, 12.0F * scale,
        scale, {1.0F, 1.0F, 1.0F, 0.08F});
    if (count == 0U) {
        centered_label(canvas, tray, "CITY SYSTEMS", 1.05F * scale, muted);
        return;
    }

    float x = tray.x + padding;
    for (std::size_t index = 0U; index < count; ++index) {
        const auto& status = presentation.city_status[index];
        const UiRect status_rect{x, tray.y + 7.0F * scale, pill, pill};
        surface(canvas, status_rect, {0.106F, 0.149F, 0.196F, 0.74F},
            10.0F * scale, scale, line_soft, false);
        const Color state_color = quality_color(status.quality);
        canvas.rounded({status_rect.x + 4.0F * scale,
            status_rect.y + status_rect.height - 4.0F * scale,
            status_rect.width - 8.0F * scale, 3.0F * scale},
            1.5F * scale, state_color);
        const double finite_quality = std::isfinite(status.quality) ?
            std::clamp(status.quality, 0.0, 1.0) : 0.0;
        const auto percent = std::format("{:.0f}%", finite_quality * 100.0);
        const float icon_size = std::max(0.0F, std::min({18.0F * scale,
            status_rect.width - 8.0F * scale, 17.0F * scale}));
        if (const auto icon = status_icon(status); icon != UiIcon::None) {
            canvas.icon(icon, {status_rect.x + (status_rect.width - icon_size) * 0.5F,
                status_rect.y + 2.0F * scale, icon_size, icon_size}, text);
        } else {
            centered_label(canvas, {status_rect.x, status_rect.y + 2.0F * scale,
                status_rect.width, 15.0F * scale},
                ascii_text(status.short_label, 4U), 0.72F * scale, text);
        }
        centered_label(canvas, {status_rect.x, status_rect.y + 19.0F * scale,
            status_rect.width, 10.0F * scale}, percent,
            0.62F * scale, state_color);
        x += pill + gap;
    }
}

void draw_legend(Canvas& canvas, UiRect rect,
    const PlayerUiPresentation& presentation, float scale, bool show_title) {
    if (rect.width <= 0.0F || rect.height <= 0.0F) return;
    if (show_title) {
        label(canvas, rect.x, rect.y,
            ascii_text(presentation.legend_title.empty() ?
                std::string_view{"DATA SCALE"} : presentation.legend_title, 22U),
            0.92F * scale, muted);
    }
    const float bar_y = rect.y + (show_title ? 12.0F * scale : 0.0F);
    const float label_space = 27.0F * scale;
    const float bar_x = rect.x + label_space;
    const float bar_width = std::max(12.0F * scale,
        rect.width - label_space * 2.0F);
    label(canvas, rect.x, bar_y + 1.0F * scale, "LOW", 0.70F * scale, muted);
    constexpr std::array<Color, 6> ramp{{
        {0.067F, 0.251F, 0.337F, 0.95F}, {0.106F, 0.424F, 0.557F, 0.95F},
        {0.216F, 0.780F, 1.0F, 0.95F}, {0.435F, 0.820F, 0.549F, 0.95F},
        {1.0F, 0.702F, 0.278F, 0.95F}, {1.0F, 0.353F, 0.396F, 0.95F}}};
    const float part = bar_width / static_cast<float>(ramp.size());
    for (std::size_t index = 0U; index < ramp.size(); ++index) {
        canvas.quad({bar_x + part * static_cast<float>(index), bar_y,
            part + 0.5F * scale, 7.0F * scale}, ramp[index]);
    }
    label(canvas, bar_x + bar_width + 5.0F * scale,
        bar_y + 1.0F * scale, "HIGH", 0.70F * scale, text);
    if (presentation.legend_value_count >= 2U &&
        rect.height >= 28.0F * scale) {
        label(canvas, bar_x, bar_y + 11.0F * scale,
            compact_number(presentation.legend_values.front()),
            0.68F * scale, muted);
        const auto maximum = compact_number(
            presentation.legend_values[presentation.legend_value_count - 1U]);
        label(canvas, bar_x + bar_width -
            label_width(maximum, 0.68F * scale, scale),
            bar_y + 11.0F * scale, maximum, 0.68F * scale, text);
    }
}

void draw_corner_controls(Canvas& canvas, const PlayerUiLayout& layout,
    const PlayerUiState& state, float scale, DrawnControls& drawn) {
    for (const auto& control : layout.controls) {
        if (!is_corner_control(control.id) || !drawn.take(control.id)) continue;
        draw_control(canvas, control, scale, state.category, ControlLook::Icon);
    }
}

void draw_data_panel(Canvas& canvas, const PlayerUiLayout& layout,
    const PlayerUiState& state, const PlayerUiPresentation& presentation,
    float scale, DrawnControls& drawn) {
    if (!state.data_panel_open || layout.data_panel.width <= 0.0F) return;
    surface(canvas, layout.data_panel, dense, 11.0F * scale, scale);
    label(canvas, layout.data_panel.x + 12.0F * scale,
        layout.data_panel.y + 11.0F * scale,
        "DATA VIEWS", 1.15F * scale, text);
    canvas.quad({layout.data_panel.x + 1.0F * scale,
        layout.data_panel.y + 34.0F * scale,
        layout.data_panel.width - 2.0F * scale, std::max(1.0F, scale)}, line);
    for (const auto& control : layout.controls) {
        if (!is_data_control(control.id) ||
            !center_inside(control, layout.data_panel) ||
            !drawn.take(control.id)) continue;
        draw_control(canvas, control, scale, state.category, ControlLook::Wide);
    }
    if (state.category == BuildCategory::Data) {
        draw_legend(canvas, {layout.data_panel.x + 10.0F * scale,
            layout.data_panel.y + layout.data_panel.height - 27.0F * scale,
            layout.data_panel.width - 20.0F * scale, 24.0F * scale},
            presentation, scale, false);
    }
}

void draw_bottom_hud(Canvas& canvas, const PlayerUiLayout& layout,
    const PlayerUiState& state, const PlayerUiPresentation& presentation,
    float scale, DrawnControls& drawn) {
    for (const auto& block_rect : layout.bottom_blocks)
        surface(canvas, block_rect, hud, 11.0F * scale, scale);

    const auto& city = layout.bottom_blocks[0];
    canvas.icon(UiIcon::Overview,
        {city.x + 11.0F * scale, city.y + 11.0F * scale,
            24.0F * scale, 24.0F * scale}, accent);
    fit_label(canvas,
        {city.x + 42.0F * scale, city.y + 8.0F * scale,
            std::max(0.0F, city.width - 76.0F * scale), 24.0F * scale},
        ascii_text(presentation.city_name.empty() ?
            std::string_view{"METROPLEX"} : presentation.city_name, 24U),
        1.35F * scale, text);
    canvas.icon(UiIcon::Buildings,
        {city.x + 12.0F * scale, city.y + 40.0F * scale,
            14.0F * scale, 14.0F * scale}, muted);
    fit_label(canvas,
        {city.x + 31.0F * scale, city.y + 39.0F * scale,
            std::max(0.0F, city.width - 66.0F * scale), 15.0F * scale},
        "CITY ADMINISTRATION", 0.72F * scale, muted);
    for (const auto& control : layout.controls) {
        if (control.id != UiControlId::InspectTool ||
            !drawn.take(control.id)) continue;
        draw_control(canvas, control, scale, state.category,
            ControlLook::Speed);
    }

    const auto& demand = layout.bottom_blocks[1];
    canvas.icon(UiIcon::Demand,
        {demand.x + 9.0F * scale, demand.y + 6.0F * scale,
            15.0F * scale, 15.0F * scale}, muted);
    constexpr std::array<UiIcon, 4> demand_icons{
        UiIcon::Residential, UiIcon::Commercial, UiIcon::Industrial, UiIcon::Office};
    constexpr std::array<Color, 4> demand_colors{{
        {0.314F, 0.831F, 0.482F, 1.0F}, ok,
        {0.663F, 0.902F, 0.373F, 1.0F}, {0.78F, 0.46F, 1.0F, 1.0F}}};
    for (std::size_t index = 0U; index < demand_icons.size(); ++index) {
        const float row_y = demand.y +
            (22.0F + 15.0F * static_cast<float>(index)) * scale;
        canvas.icon(demand_icons[index],
            {demand.x + 10.0F * scale, row_y - 2.0F * scale,
                13.0F * scale, 13.0F * scale}, text);
        const UiRect track{demand.x + 29.0F * scale, row_y,
            std::max(8.0F * scale, demand.width - 40.0F * scale),
            6.0F * scale};
        canvas.rounded(track, 3.0F * scale,
            {1.0F, 1.0F, 1.0F, 0.08F});
        const double finite_value =
            std::isfinite(presentation.demand_values[index]) ?
                presentation.demand_values[index] : 0.0;
        const float ratio = static_cast<float>(
            std::clamp(finite_value, 0.0, 1.0));
        if (ratio > 0.0F) {
            canvas.rounded({track.x, track.y,
                track.width * ratio, track.height},
                std::min(3.0F * scale, track.width * ratio * 0.5F),
                demand_colors[index]);
        }
    }

    const auto& vitals = layout.bottom_blocks[2];
    const float half = vitals.width * 0.5F;
    const double balance = presentation.hud.revenue -
        presentation.hud.expenses;
    const auto draw_vital = [&](float x, float y, UiIcon icon,
                                const std::string& value,
                                Color value_color) {
        canvas.icon(icon, {x, y + 1.0F * scale,
            13.0F * scale, 13.0F * scale}, muted);
        fit_label(canvas, {x + 18.0F * scale, y,
            std::max(0.0F, half - 22.0F * scale), 25.0F * scale},
            ascii_text(value, 12U), 1.00F * scale, value_color);
    };
    draw_vital(vitals.x + 10.0F * scale, vitals.y + 7.0F * scale,
        UiIcon::Population, compact_number(
            static_cast<double>(presentation.hud.population)), text);
    draw_vital(vitals.x + half, vitals.y + 7.0F * scale,
        UiIcon::Budget, compact_number(presentation.hud.municipal_cash, true), text);
    draw_vital(vitals.x + 10.0F * scale, vitals.y + 39.0F * scale,
        UiIcon::Statistics, (balance >= 0.0 ? "+" : "") + compact_number(balance, true),
        balance >= 0.0 ? ok : danger);
    draw_vital(vitals.x + half, vitals.y + 39.0F * scale,
        UiIcon::Warning, std::to_string(presentation.hud.warning_count),
        presentation.hud.warning_count == 0U ? muted : warn);

    const auto& tools = layout.bottom_blocks[3];
    canvas.icon(category_icon(state.category),
        {tools.x + 9.0F * scale, tools.y + 3.0F * scale,
            15.0F * scale, 15.0F * scale}, category_color(state.category));
    const auto active_tool =
        ascii_text(tool_name(presentation.hud.active_tool), 14U);
    fit_label(canvas,
        {tools.x + 29.0F * scale, tools.y + 2.0F * scale,
            std::max(0.0F, tools.width - 42.0F * scale), 17.0F * scale},
        active_tool, 0.70F * scale, accent);
    const UiControl* build_end = nullptr;
    const UiControl* management_start = nullptr;
    for (const auto& control : layout.controls) {
        if (control.id == UiControlId::Demolition) build_end = &control;
        if (control.id == UiControlId::FinanceScreen) management_start = &control;
    }
    if (build_end != nullptr && management_start != nullptr) {
        const float divider_x = (build_end->bounds.x + build_end->bounds.width +
            management_start->bounds.x) * 0.5F;
        canvas.quad({divider_x, tools.y + 25.0F * scale,
            std::max(1.0F, scale), tools.height - 32.0F * scale}, line);
    }
    for (const auto& control : layout.controls) {
        if (!is_dock_control(control.id) || !drawn.take(control.id)) continue;
        draw_control(canvas, control, scale, state.category, ControlLook::Dock);
    }

    const auto& speed = layout.bottom_blocks[4];
    const auto date = std::format("{:04}/{:02}  {:02}:{:02}  {}",
        presentation.calendar_year,
        static_cast<unsigned int>(presentation.calendar_month),
        static_cast<unsigned int>(presentation.clock_hour),
        static_cast<unsigned int>(presentation.clock_minute), presentation.day_phase);
    centered_label(canvas, {speed.x, speed.y + 5.0F * scale,
        speed.width, 15.0F * scale}, date, 0.92F * scale, muted);
    for (const auto& control : layout.controls) {
        if (!is_speed_control(control.id) || !drawn.take(control.id)) continue;
        draw_control(canvas, control, scale, state.category, ControlLook::Speed);
    }
}

void draw_context_panel(Canvas& canvas, const PlayerUiLayout& layout,
    const PlayerUiState& state, const PlayerUiPresentation& presentation,
    float scale, DrawnControls& drawn) {
    if (!state.context_panel_open || !presentation.context_panel_visible ||
        layout.context_panel.width <= 0.0F ||
        layout.context_panel.height <= 0.0F) return;
    const Color category = category_color(state.category);
    surface(canvas, layout.context_panel, dense, 11.0F * scale, scale,
        {category[0], category[1], category[2], 0.38F});
    canvas.icon(category_icon(state.category),
        {layout.context_panel.x + 12.0F * scale,
            layout.context_panel.y + 9.0F * scale,
            20.0F * scale, 20.0F * scale}, category);
    fit_label(canvas,
        {layout.context_panel.x + 39.0F * scale,
            layout.context_panel.y + 7.0F * scale,
            std::max(0.0F, layout.context_panel.width - 190.0F * scale),
            25.0F * scale},
        category_title(state.category), 1.02F * scale, text);
    if (presentation.preview_active) {
        const auto cost =
            "COST " + compact_number(presentation.estimated_cost, true);
        label(canvas, layout.context_panel.x + layout.context_panel.width -
            label_width(cost, 0.82F * scale, scale) - 43.0F * scale,
            layout.context_panel.y + 13.0F * scale, cost,
            0.82F * scale,
            presentation.preview_valid ? warn : danger);
    }
    canvas.quad({layout.context_panel.x + 1.0F * scale,
        layout.context_panel.y + 34.0F * scale,
        layout.context_panel.width - 2.0F * scale,
        std::max(1.0F, scale)}, line);

    for (const auto& control : layout.controls) {
        if (!is_context_control(control.id) || !drawn.take(control.id)) continue;
        draw_control(canvas, control, scale, state.category,
            control.id == UiControlId::CloseContext ?
                ControlLook::Icon : ControlLook::Wide);
    }

    if (state.category == BuildCategory::Data && state.data_panel_open) {
        draw_legend(canvas, {layout.context_panel.x + 18.0F * scale,
            layout.context_panel.y + 49.0F * scale,
            layout.context_panel.width - 36.0F * scale, 42.0F * scale},
            presentation, scale, true);
    } else if (state.category == BuildCategory::Demolition) {
        label(canvas, layout.context_panel.x + 16.0F * scale,
            layout.context_panel.y + 53.0F * scale,
            "SELECT A CITY ASSET TO REMOVE", 1.0F * scale, warn);
    }
    if (!presentation.feedback.empty()) {
        label(canvas, layout.context_panel.x + 14.0F * scale,
            layout.context_panel.y + layout.context_panel.height -
                14.0F * scale,
            ascii_text(presentation.feedback, 54U), 0.75F * scale,
            presentation.preview_active && !presentation.preview_valid ?
                danger : muted);
    }
}

void draw_news(Canvas& canvas, const PlayerUiLayout& layout,
    const PlayerUiPresentation& presentation, float scale,
    DrawnControls& drawn) {
    surface(canvas, layout.news_dock,
        {0.043F, 0.071F, 0.098F, 0.76F},
        12.0F * scale, scale);
    canvas.icon(UiIcon::Advisor,
        {layout.news_dock.x + 10.0F * scale,
            layout.news_dock.y + 8.0F * scale,
            17.0F * scale, 17.0F * scale}, accent);
    const std::size_t feed_count = !presentation.city_feed.empty() ?
        presentation.city_feed.size() : presentation.notifications.size();
    const auto count_text =
        std::to_string(std::min<std::size_t>(feed_count, 99U));
    const UiRect badge{
        layout.news_dock.x + layout.news_dock.width - 29.0F * scale,
        layout.news_dock.y + 7.0F * scale,
        22.0F * scale, 20.0F * scale};
    canvas.rounded(badge, 10.0F * scale,
        feed_count == 0U ? button_hover : danger);
    centered_label(canvas, badge, count_text, 0.75F * scale, text);
    for (const auto& control : layout.controls) {
        if (control.id == UiControlId::NotificationsScreen) {
            (void)drawn.take(control.id);
            break;
        }
    }

    const std::size_t shown = std::min<std::size_t>(feed_count, 3U);
    if (shown == 0U) return;
    const float gap = 5.0F * scale;
    const float item_height = (layout.notification_panel.height -
        gap * static_cast<float>(shown - 1U)) /
        static_cast<float>(shown);
    for (std::size_t index = 0U; index < shown; ++index) {
        std::string title_value;
        std::string detail_value;
        NotificationSeverity severity = NotificationSeverity::Info;
        if (!presentation.city_feed.empty()) {
            const auto& item = presentation.city_feed[index];
            title_value = ascii_text(item.title, 31U);
            detail_value = ascii_text(item.detail, 27U);
            severity = item.severity;
        } else {
            const auto source_index =
                presentation.notifications.size() - shown + index;
            const auto& item = presentation.notifications[source_index];
            title_value = ascii_text(item.message_key, 31U);
            detail_value = "CITY ALERT";
            severity = item.severity;
        }
        const UiRect item_rect{
            layout.notification_panel.x,
            layout.notification_panel.y +
                (item_height + gap) * static_cast<float>(index),
            layout.notification_panel.width, item_height};
        const Color tier = severity_color(severity);
        surface(canvas, item_rect,
            {0.043F, 0.071F, 0.098F, 0.88F},
            10.0F * scale, scale,
            {tier[0], tier[1], tier[2], 0.42F});
        fit_label(canvas,
            {item_rect.x + 10.0F * scale, item_rect.y + 3.0F * scale,
                std::max(0.0F, item_rect.width - 20.0F * scale),
                std::max(0.0F, item_height * 0.5F)},
            title_value, 0.82F * scale, text);
        fit_label(canvas,
            {item_rect.x + 10.0F * scale,
                item_rect.y + item_rect.height * 0.5F,
                std::max(0.0F, item_rect.width - 20.0F * scale),
                std::max(0.0F, item_height * 0.5F - 3.0F * scale)},
            detail_value, 0.62F * scale, tier);
    }
}

void draw_inspector(Canvas& canvas, const PlayerUiLayout& layout, const PlayerUiState& state,
    const PlayerUiPresentation& presentation, float scale, DrawnControls& drawn) {
    if (presentation.management_rows.empty()) return;
    const UiRect inspector{
        canvas.width - 350.0F * scale, 76.0F * scale,
        330.0F * scale,
        std::min(430.0F * scale,
            canvas.height - 250.0F * scale)};
    surface(canvas, inspector, dense, 12.0F * scale, scale,
        {accent[0], accent[1], accent[2], 0.30F});
    label(canvas, inspector.x + 14.0F * scale,
        inspector.y + 11.0F * scale,
        "INSPECTOR", 0.74F * scale, muted);
    label(canvas, inspector.x + 14.0F * scale,
        inspector.y + 27.0F * scale,
        ascii_text(presentation.management_title.empty() ?
            std::string_view{"SELECTION"} :
            presentation.management_title, 34U),
        1.18F * scale, text);
    canvas.quad({
        inspector.x + 1.0F * scale,
        inspector.y + 47.0F * scale,
        inspector.width - 2.0F * scale,
        std::max(1.0F, scale)}, line);
    const std::size_t shown =
        std::min<std::size_t>(presentation.management_rows.size(), state.station_extension_available ? 8U : 11U);
    for (std::size_t index = 0U; index < shown; ++index) {
        const float row_y = inspector.y +
            (57.0F + 31.0F * static_cast<float>(index)) * scale;
        if ((index % 2U) == 0U) {
            canvas.rounded({
                inspector.x + 9.0F * scale,
                row_y - 6.0F * scale,
                inspector.width - 18.0F * scale,
                26.0F * scale},
                6.0F * scale,
                {1.0F, 1.0F, 1.0F, 0.035F});
        }
        label(canvas, inspector.x + 14.0F * scale, row_y,
            ascii_text(presentation.management_rows[index].label, 20U),
            0.85F * scale, muted);
        label(canvas, inspector.x + 151.0F * scale, row_y,
            ascii_text(presentation.management_rows[index].value, 22U),
            0.88F * scale, text);
    }
    if (state.station_extension_available) {
        for (const auto& control : layout.controls) {
            if (control.id < UiControlId::StationExtend3 || control.id > UiControlId::StationExtendCancel ||
                !drawn.take(control.id)) continue;
            draw_control(canvas, control, scale, state.category, ControlLook::Wide);
        }
        const auto cost = state.station_extension_active ?
            "EXTEND " + compact_number(presentation.station_extension_cost, true) : "PREVIEW LENGTH (CARS)";
        label(canvas, inspector.x + 14.0F * scale,
            inspector.y + inspector.height - 121.0F * scale, cost, 0.74F * scale, muted);
        const auto feedback = ascii_text(presentation.station_extension_feedback, 88U);
        label(canvas, inspector.x + 12.0F * scale,
            inspector.y + inspector.height - 41.0F * scale, feedback.substr(0U, 44U), 0.64F * scale,
            state.station_extension_active && !state.station_extension_valid ? warn : muted);
        if (feedback.size() > 44U) label(canvas, inspector.x + 12.0F * scale,
            inspector.y + inspector.height - 25.0F * scale, feedback.substr(44U), 0.64F * scale, muted);
    }

}

void draw_tutorial(Canvas& canvas, const PlayerUiLayout& layout,
    const PlayerUiState& state,
    const PlayerUiPresentation& presentation, float scale,
    DrawnControls& drawn) {
    if (!presentation.tutorial.visible) return;
    const float tutorial_width =
        std::min(660.0F * scale, canvas.width - 300.0F * scale);
    const UiRect tutorial{
        (canvas.width - tutorial_width) * 0.5F,
        76.0F * scale,
        tutorial_width, 112.0F * scale};
    surface(canvas, tutorial, dense, 12.0F * scale, scale,
        {accent[0], accent[1], accent[2], 0.42F});
    label(canvas, tutorial.x + 14.0F * scale,
        tutorial.y + 12.0F * scale,
        ascii_text(presentation.tutorial.title, 46U),
        1.12F * scale, accent);
    label(canvas, tutorial.x + 14.0F * scale,
        tutorial.y + 39.0F * scale,
        ascii_text(presentation.tutorial.instruction, 78U),
        0.85F * scale, text);
    if (!presentation.tutorial.hint.empty()) {
        label(canvas, tutorial.x + 14.0F * scale,
            tutorial.y + 61.0F * scale,
            ascii_text(presentation.tutorial.hint, 78U),
            0.78F * scale, warn);
    }
    const UiRect progress{
        tutorial.x + 14.0F * scale,
        tutorial.y + tutorial.height - 15.0F * scale,
        tutorial.width - 28.0F * scale, 6.0F * scale};
    canvas.rounded(progress, 3.0F * scale,
        {1.0F, 1.0F, 1.0F, 0.08F});
    const float amount =
        std::clamp(presentation.tutorial.progress, 0.0F, 1.0F);
    if (amount > 0.0F) {
        canvas.rounded({
            progress.x, progress.y,
            progress.width * amount, progress.height},
            std::min(3.0F * scale,
                progress.width * amount * 0.5F), accent);
    }

    for (const auto& control : layout.controls) {
        if (control.id != UiControlId::TutorialSkip ||
            !drawn.take(control.id)) continue;
        draw_control(canvas, control, scale, state.category,
            ControlLook::Tutorial);
    }
    if (const auto target =
        tutorial_highlight_control(presentation.tutorial.highlight, state)) {
        const auto found = std::find_if(
            layout.controls.begin(), layout.controls.end(),
            [target](const UiControl& control) {
                return control.id == *target;
            });
        if (found != layout.controls.end() &&
            (presentation.context_panel_visible ||
                !is_context_control(found->id))) {
            canvas.outline({
                found->bounds.x - 3.0F * scale,
                found->bounds.y - 3.0F * scale,
                found->bounds.width + 6.0F * scale,
                found->bounds.height + 6.0F * scale},
                2.0F * scale, warn);
        }
    }
}

void draw_perf(Canvas& canvas,
    const PlayerUiPresentation& presentation, float scale) {
    if (!presentation.perf.visible) return;
    const UiRect perf{
        canvas.width - 264.0F * scale, 61.0F * scale,
        252.0F * scale, 24.0F * scale};
    surface(canvas, perf,
        {hud[0], hud[1], hud[2], 0.58F},
        8.0F * scale, scale, line_soft, false);
    const auto summary = presentation.perf.fps > 0.0 ?
        std::format("{:.0f} FPS  {}  CPU {:.1f}  GPU {:.1f}",
            presentation.perf.fps,
            presentation.perf.speed_ready ? std::format("x{:.1f}({:.0f}%)",
                presentation.perf.effective_speed,presentation.perf.speed_percent) : "x--(--%)",
            presentation.perf.cpu_ms,
            presentation.perf.gpu_ms) :
        std::string{"FPS --"};
    label(canvas, perf.x + 8.0F * scale,
        perf.y + 8.0F * scale,
        summary, 0.72F * scale, muted);
}

void draw_city_shell(Canvas& canvas, const PlayerUiLayout& layout,
    const PlayerUiState& state,
    const PlayerUiPresentation& presentation, float scale,
    DrawnControls& drawn, bool allow_inspector) {
    if (state.overview_active && layout.overview_backdrop.width > 0.0F) {
        const UiRect overview_label{
            (canvas.width - 330.0F * scale) * 0.5F,
            72.0F * scale,
            330.0F * scale, 30.0F * scale};
        surface(canvas, overview_label,
            {hud[0], hud[1], hud[2], 0.75F},
            10.0F * scale, scale, line_soft, false);
        centered_label(canvas, overview_label,
            "METRO OVERVIEW / CLICK MAP TO RETURN",
            0.76F * scale, text);
    }
    draw_top_status(canvas, layout, presentation, scale);
    draw_corner_controls(canvas, layout, state, scale, drawn);
    draw_data_panel(canvas, layout, state, presentation, scale, drawn);
    draw_bottom_hud(canvas, layout, state, presentation, scale, drawn);
    draw_context_panel(canvas, layout, state, presentation, scale, drawn);
    draw_news(canvas, layout, presentation, scale, drawn);
    if (allow_inspector) draw_inspector(canvas, layout, state, presentation, scale, drawn);
    draw_tutorial(canvas, layout, state, presentation, scale, drawn);
    draw_perf(canvas, presentation, scale);
}

[[nodiscard]] std::string_view management_kicker(UiScreen screen) noexcept {
    switch (screen) {
    case UiScreen::Statistics: return "CITY ANALYTICS";
    case UiScreen::Finance: return "CITY FINANCE";
    case UiScreen::Municipalities: return "REGIONAL ADMINISTRATION";
    case UiScreen::RailServices: return "TRANSIT OPERATIONS";
    case UiScreen::Notifications: return "ADVISORY BOARD";
    case UiScreen::Settings: return "SYSTEM SETTINGS";
    case UiScreen::NewGameSetup: return "NEW CITY";
    default: return "CITY MANAGEMENT";
    }
}

void draw_graph(Canvas& canvas, UiRect graph,
    std::span<const double> values, float scale) {
    surface(canvas, graph,
        {0.020F, 0.039F, 0.055F, 0.92F},
        10.0F * scale, scale, line_soft, false);
    for (std::size_t index = 1U; index < 4U; ++index) {
        const float y = graph.y +
            graph.height * static_cast<float>(index) / 4.0F;
        canvas.quad({
            graph.x + 10.0F * scale, y,
            graph.width - 20.0F * scale,
            std::max(0.6F, 0.7F * scale)},
            {1.0F, 1.0F, 1.0F, 0.055F});
    }
    if (values.size() < 2U) {
        centered_label(canvas, graph,
            "NO HISTORY SAMPLES", 0.92F * scale, muted);
        return;
    }
    const auto [minimum, maximum] =
        std::minmax_element(values.begin(), values.end());
    const double range =
        *maximum > *minimum ? *maximum - *minimum : 1.0;
    const std::size_t count =
        std::min<std::size_t>(values.size(), 128U);
    const std::size_t offset = values.size() - count;
    const float left = graph.x + 12.0F * scale;
    const float top = graph.y + 13.0F * scale;
    const float plot_width = graph.width - 24.0F * scale;
    const float plot_height = graph.height - 27.0F * scale;
    float previous_x = left;
    float previous_y = top + plot_height;
    for (std::size_t index = 0U; index < count; ++index) {
        const float ratio_x = static_cast<float>(index) /
            static_cast<float>(count - 1U);
        const float ratio_y = static_cast<float>(
            (values[offset + index] - *minimum) / range);
        const float x = left + ratio_x * plot_width;
        const float y = top + plot_height - ratio_y * plot_height;
        if (index != 0U) {
            canvas.segment(previous_x, previous_y, x, y,
                std::max(1.2F, 1.8F * scale), accent);
        }
        previous_x = x;
        previous_y = y;
    }
    label(canvas, graph.x + 9.0F * scale,
        graph.y + 7.0F * scale,
        compact_number(*maximum), 0.68F * scale, muted);
    label(canvas, graph.x + 9.0F * scale,
        graph.y + graph.height - 11.0F * scale,
        compact_number(*minimum), 0.68F * scale, muted);
}

void draw_finance_content(Canvas& canvas, UiRect window,
    const PlayerUiPresentation& presentation, float scale) {
    const float content_x = window.x + 164.0F * scale;
    const float label_x = content_x;
    const float value_x = content_x + 140.0F * scale;
    const std::size_t shown =
        std::min<std::size_t>(presentation.management_rows.size(), 14U);
    for (std::size_t index = 0U; index < shown; ++index) {
        float row_y = window.y + 72.0F * scale;
        if (index < 3U) {
            row_y += static_cast<float>(index) * 31.0F * scale;
        } else if (index == 3U) {
            row_y += 98.0F * scale;
        } else if (index < 8U) {
            row_y += (108.0F +
                static_cast<float>(index - 4U) * 31.0F) * scale;
        } else {
            row_y += (244.0F +
                static_cast<float>(index - 8U) * 25.0F) * scale;
        }
        if ((index % 2U) == 0U) {
            canvas.rounded({
                content_x - 8.0F * scale,
                row_y - 7.0F * scale,
                std::min(420.0F * scale,
                    window.x + window.width - content_x -
                        18.0F * scale),
                25.0F * scale},
                6.0F * scale,
                {1.0F, 1.0F, 1.0F, 0.032F});
        }
        label(canvas, label_x, row_y,
            ascii_text(
                presentation.management_rows[index].label, 21U),
            0.88F * scale, muted);
        label(canvas, value_x, row_y,
            ascii_text(
                presentation.management_rows[index].value, 25U),
            0.92F * scale, text);
    }

    const UiRect finance_summary{
        window.x + window.width - 190.0F * scale,
        window.y + 68.0F * scale,
        168.0F * scale,
        window.height - 91.0F * scale};
    surface(canvas, finance_summary,
        {1.0F, 1.0F, 1.0F, 0.025F},
        10.0F * scale, scale, line_soft, false);
    label(canvas,
        finance_summary.x + 11.0F * scale,
        finance_summary.y + 12.0F * scale,
        "MONTHLY FLOW", 0.80F * scale, muted);
    const double revenue =
        std::max(0.0, presentation.hud.revenue);
    const double expenses =
        std::max(0.0, presentation.hud.expenses);
    const double maximum = std::max({revenue, expenses, 1.0});
    const float chart_bottom =
        finance_summary.y + finance_summary.height -
            50.0F * scale;
    const float chart_height = std::max(
        20.0F * scale,
        finance_summary.height - 105.0F * scale);
    const float revenue_height =
        chart_height * static_cast<float>(revenue / maximum);
    const float expense_height =
        chart_height * static_cast<float>(expenses / maximum);
    canvas.rounded({
        finance_summary.x + 25.0F * scale,
        chart_bottom - revenue_height,
        44.0F * scale, revenue_height},
        6.0F * scale, ok);
    canvas.rounded({
        finance_summary.x + 96.0F * scale,
        chart_bottom - expense_height,
        44.0F * scale, expense_height},
        6.0F * scale, warn);
    label(canvas,
        finance_summary.x + 23.0F * scale,
        chart_bottom + 9.0F * scale,
        "INCOME", 0.70F * scale, ok);
    label(canvas,
        finance_summary.x + 94.0F * scale,
        chart_bottom + 9.0F * scale,
        "COST", 0.70F * scale, warn);
    const double balance =
        presentation.hud.revenue - presentation.hud.expenses;
    label(canvas,
        finance_summary.x + 11.0F * scale,
        finance_summary.y + finance_summary.height -
            20.0F * scale,
        "NET " +
            (balance >= 0.0 ? std::string{"+"} : std::string{}) +
            compact_number(balance, true),
        0.80F * scale,
        balance >= 0.0 ? ok : danger);
}

void draw_statistics_content(Canvas& canvas, UiRect window,
    const PlayerUiPresentation& presentation, float scale) {
    const float content_x = window.x + 174.0F * scale;
    const float content_width =
        window.x + window.width - content_x - 20.0F * scale;
    const std::size_t shown =
        std::min<std::size_t>(
            presentation.management_rows.size(), 8U);
    const std::size_t kpi_count =
        std::min<std::size_t>(shown, 4U);
    const float gap = 8.0F * scale;
    const float card_width = kpi_count == 0U ?
        content_width :
        (content_width -
            gap * static_cast<float>(kpi_count - 1U)) /
            static_cast<float>(kpi_count);
    for (std::size_t index = 0U;
        index < kpi_count; ++index) {
        const UiRect card{
            content_x +
                (card_width + gap) * static_cast<float>(index),
            window.y + 68.0F * scale,
            card_width, 55.0F * scale};
        surface(canvas, card,
            {1.0F, 1.0F, 1.0F, 0.035F},
            9.0F * scale, scale, line_soft, false);
        label(canvas,
            card.x + 9.0F * scale,
            card.y + 9.0F * scale,
            ascii_text(
                presentation.management_rows[index].label, 16U),
            0.70F * scale, muted);
        label(canvas,
            card.x + 9.0F * scale,
            card.y + 29.0F * scale,
            ascii_text(
                presentation.management_rows[index].value, 15U),
            1.05F * scale, text);
    }
    const UiRect graph{
        content_x,
        window.y + 137.0F * scale,
        content_width,
        window.height - 190.0F * scale};
    draw_graph(canvas, graph, presentation.graph_values, scale);
    for (std::size_t index = 4U; index < shown; ++index) {
        const float x = content_x +
            static_cast<float>(index - 4U) * content_width /
            static_cast<float>(
                std::max<std::size_t>(1U, shown - 4U));
        label(canvas, x,
            window.y + window.height - 36.0F * scale,
            ascii_text(
                presentation.management_rows[index].label, 13U),
            0.66F * scale, muted);
        label(canvas, x,
            window.y + window.height - 23.0F * scale,
            ascii_text(
                presentation.management_rows[index].value, 12U),
            0.82F * scale, text);
    }
}

void draw_generic_management_content(Canvas& canvas, UiRect window,
    UiScreen screen, const PlayerUiPresentation& presentation,
    float scale) {
    const bool actions_on_left =
        screen == UiScreen::Settings ||
        screen == UiScreen::NewGameSetup;
    const float content_x = window.x +
        (actions_on_left ? 340.0F : 174.0F) * scale;
    const float content_width =
        window.x + window.width - content_x - 20.0F * scale;
    const std::size_t shown =
        std::min<std::size_t>(
            presentation.management_rows.size(), 14U);
    for (std::size_t index = 0U; index < shown; ++index) {
        const bool two_columns = shown > 10U;
        const std::size_t row =
            two_columns ? index % 7U : index;
        const std::size_t column =
            two_columns ? index / 7U : 0U;
        const float column_gap = 10.0F * scale;
        const float column_width = two_columns ?
            (content_width - column_gap) * 0.5F :
            content_width;
        const float row_x = content_x +
            static_cast<float>(column) *
                (column_width + column_gap);
        const float row_y = window.y +
            (73.0F + 29.0F * static_cast<float>(row)) * scale;
        if ((index % 2U) == 0U) {
            canvas.rounded({
                row_x - 8.0F * scale,
                row_y - 8.0F * scale,
                column_width + 8.0F * scale,
                26.0F * scale},
                6.0F * scale,
                {1.0F, 1.0F, 1.0F, 0.035F});
        }
        label(canvas, row_x, row_y,
            ascii_text(
                presentation.management_rows[index].label,
                two_columns ? 16U : 29U),
            0.86F * scale, muted);
        label(canvas,
            row_x + column_width * 0.52F, row_y,
            ascii_text(
                presentation.management_rows[index].value,
                two_columns ? 17U : 34U),
            0.90F * scale, text);
    }
    if (shown == 0U) {
        centered_label(canvas, {
            content_x,
            window.y + 80.0F * scale,
            content_width, 180.0F * scale},
            "NO DATA AVAILABLE", 1.0F * scale, muted);
    }
}

void draw_management_modal(Canvas& canvas,
    const PlayerUiLayout& layout,
    const PlayerUiState& state,
    const PlayerUiPresentation& presentation,
    float scale, DrawnControls& drawn) {
    canvas.quad({0.0F, 0.0F, canvas.width, canvas.height},
        {0.016F, 0.031F, 0.047F, 0.48F});
    const UiRect window{
        canvas.width * 0.18F,
        canvas.height * 0.13F,
        canvas.width * 0.64F,
        canvas.height * 0.66F};
    surface(canvas, window, modal, 16.0F * scale, scale);
    label(canvas,
        window.x + 16.0F * scale,
        window.y + 10.0F * scale,
        management_kicker(state.screen),
        0.73F * scale, muted);
    label(canvas,
        window.x + 16.0F * scale,
        window.y + 27.0F * scale,
        ascii_text(
            presentation.management_title.empty() ?
                std::string_view{"CITY MANAGEMENT"} :
                presentation.management_title,
            46U),
        1.35F * scale, text);
    canvas.quad({
        window.x + 1.0F * scale,
        window.y + 54.0F * scale,
        window.width - 2.0F * scale,
        std::max(1.0F, scale)}, line);

    const float side_width = 150.0F * scale;
    canvas.quad({
        window.x + side_width,
        window.y + 55.0F * scale,
        std::max(1.0F, scale),
        window.height - 56.0F * scale}, line);
    label(canvas,
        window.x + 14.0F * scale,
        window.y + 76.0F * scale,
        "OVERVIEW", 0.82F * scale, accent);
    label(canvas,
        window.x + 14.0F * scale,
        window.y + 105.0F * scale,
        state.screen == UiScreen::Finance ?
            "POLICY" : "DETAILS",
        0.78F * scale, muted);
    label(canvas,
        window.x + 14.0F * scale,
        window.y + 134.0F * scale,
        state.screen == UiScreen::Statistics ?
            "HISTORY" : "OPERATIONS",
        0.78F * scale, muted);
    label(canvas,
        window.x + 14.0F * scale,
        window.y + window.height - 26.0F * scale,
        "LIVE CITY DATA", 0.68F * scale, muted);

    if (state.screen == UiScreen::Statistics) {
        draw_statistics_content(
            canvas, window, presentation, scale);
    } else if (state.screen == UiScreen::Finance) {
        draw_finance_content(
            canvas, window, presentation, scale);
    } else {
        draw_generic_management_content(
            canvas, window, state.screen, presentation, scale);
    }

    // Layout owns which actions exist. Geometric membership also catches the
    // CityScreen close button whose enum value precedes finance controls.
    for (const auto& control : layout.controls) {
        if (!center_inside(control, window) ||
            !drawn.take(control.id)) continue;
        draw_control(canvas, control, scale,
            state.category, ControlLook::Modal);
    }
}

void draw_menu(Canvas& canvas,
    const PlayerUiLayout& layout,
    const PlayerUiState& state,
    const PlayerUiPresentation& presentation,
    float scale, DrawnControls& drawn) {
    const Color backdrop =
        state.screen == UiScreen::MainMenu ?
            Color{0.016F, 0.031F, 0.047F, 0.96F} :
            Color{0.016F, 0.031F, 0.047F, 0.68F};
    canvas.quad({0.0F, 0.0F, canvas.width, canvas.height},
        backdrop);

    UiRect content{};
    bool first = true;
    for (const auto& control : layout.controls) {
        if (first) {
            content = control.bounds;
            first = false;
        } else {
            const float right = std::max(
                content.x + content.width,
                control.bounds.x + control.bounds.width);
            const float bottom = std::max(
                content.y + content.height,
                control.bounds.y + control.bounds.height);
            content.x = std::min(content.x, control.bounds.x);
            content.y = std::min(content.y, control.bounds.y);
            content.width = right - content.x;
            content.height = bottom - content.y;
        }
    }
    if (first) return;
    const UiRect menu{
        content.x - 16.0F * scale,
        content.y - 92.0F * scale,
        content.width + 32.0F * scale,
        content.height + 129.0F * scale};
    surface(canvas, menu, modal, 16.0F * scale, scale);
    const std::string_view kicker =
        state.screen == UiScreen::PauseMenu ? "PAUSED" :
        state.screen == UiScreen::ExitMenu ? "EXIT GAME" :
        state.screen == UiScreen::DemoEnding ?
            "DEMO COMPLETE" :
            "METROPOLITAN CITY BUILDER";
    label(canvas,
        menu.x + 17.0F * scale,
        menu.y + 17.0F * scale,
        kicker, 0.78F * scale,
        state.screen == UiScreen::DemoEnding ? ok : muted);
    const auto title =
        state.screen == UiScreen::MainMenu ?
            presentation.product_label :
        state.screen == UiScreen::PauseMenu || state.screen == UiScreen::ExitMenu ?
            presentation.city_name :
            std::string_view{"CITY SAVE READY"};
    label(canvas,
        menu.x + 17.0F * scale,
        menu.y + 39.0F * scale,
        ascii_text(title, 34U),
        1.60F * scale, text);
    label(canvas,
        menu.x + 17.0F * scale,
        menu.y + 67.0F * scale,
        "BUILD " +
            ascii_text(presentation.build_version, 16U),
        0.75F * scale, muted);
    for (const auto& control : layout.controls) {
        if (!drawn.take(control.id)) continue;
        draw_control(canvas, control, scale,
            state.category, ControlLook::Menu);
    }
    if (state.screen == UiScreen::DemoEnding) {
        label(canvas,
            menu.x + 17.0F * scale,
            menu.y + menu.height - 19.0F * scale,
            "LOAD THIS CITY IN THE FULL VERSION",
            0.76F * scale, ok);
    }
}

void update_metrics(PlayerUiBuildMetrics* metrics,
    const Canvas& canvas,
    std::chrono::steady_clock::time_point start) {
    if (metrics == nullptr) return;
    metrics->cpu_ms =
        std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - start).count();
    metrics->vertices = canvas.mesh.vertices.size();
    metrics->indices = canvas.mesh.indices.size();
    metrics->glyphs = canvas.glyphs;
    const auto diagnostics = canvas.fonts.diagnostics();
    metrics->missing_glyphs = diagnostics.missing_glyphs;
    metrics->atlas_pages = diagnostics.atlas_pages;
    metrics->text_draws = diagnostics.text_draws;
    metrics->icons = canvas.icons_drawn;
    const auto icon_atlas = canvas.icon_system.atlas();
    metrics->icon_atlas_pages = icon_atlas ? icon_atlas->page_count : 0U;
    metrics->icon_atlas_bytes = icon_atlas ? icon_atlas->pixels.size() : 0U;
}

} // namespace

PlayerUiMesh build_player_ui_mesh(
    std::uint32_t width, std::uint32_t height,
    const PlayerUiState& state,
    const PlayerUiPresentation& presentation,
    PlayerUiBuildMetrics* metrics) {
    const auto start = std::chrono::steady_clock::now();
    Canvas canvas{
        {},
        static_cast<float>(std::max(width, 1U)),
        static_cast<float>(std::max(height, 1U))};
    canvas.mesh.font_atlas = canvas.fonts.atlas();
    canvas.mesh.icon_atlas = canvas.icon_system.atlas();
    const auto layout =
        build_player_ui_layout(width, height, state);
    if (!layout.valid(width, height)) return {};
    const float scale = layout.scale;
    canvas.ui_scale = scale;
    DrawnControls drawn{};

    if (state.screen == UiScreen::MainMenu ||
        state.screen == UiScreen::PauseMenu ||
        state.screen == UiScreen::ExitMenu ||
        state.screen == UiScreen::DemoEnding) {
        draw_menu(
            canvas, layout, state, presentation, scale, drawn);
        canvas.mesh.font_atlas = canvas.fonts.atlas();
        canvas.mesh.icon_atlas = canvas.icon_system.atlas();
        update_metrics(metrics, canvas, start);
        return std::move(canvas.mesh);
    }

    if (state.screen != UiScreen::NewGameSetup) {
        draw_city_shell(
            canvas, layout, state, presentation, scale, drawn,
            state.screen == UiScreen::City);
    }
    if (state.screen != UiScreen::City) {
        draw_management_modal(
            canvas, layout, state, presentation, scale, drawn);
    }

    draw_hover_tooltip(canvas, layout, scale);

    canvas.mesh.font_atlas = canvas.fonts.atlas();
    canvas.mesh.icon_atlas = canvas.icon_system.atlas();
    update_metrics(metrics, canvas, start);
    return std::move(canvas.mesh);
}

} // namespace metroplex::ui
