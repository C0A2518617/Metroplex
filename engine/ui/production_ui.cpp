#include "engine/ui/production_ui.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>

namespace metroplex::ui {
namespace {

constexpr WidgetId TopStatus{1U};
constexpr WidgetId ToolRail{2U};
constexpr WidgetId ToolOptions{3U};
constexpr WidgetId Inspector{4U};
constexpr WidgetId BottomStatus{5U};
constexpr WidgetId NotificationStack{6U};
constexpr WidgetId ModalLayer{7U};

const Widget* hit_test(const ProductionUiLayout& layout, float x, float y) noexcept {
    const Widget* hit = nullptr;
    for (const auto& widget : layout.widgets) {
        if (!widget.visible || !widget.enabled || !widget.captures_pointer || !widget.bounds.contains(x, y)) continue;
        if (hit == nullptr || widget.layer >= hit->layer) hit = &widget;
    }
    return hit;
}

void add_widget(ProductionUiLayout& layout, WidgetId id, WidgetKind kind, UiRect bounds,
    std::string_view label, bool focusable = false, std::int32_t layer = 0) {
    layout.widgets.push_back({id, kind, bounds, label, true, true, focusable, true, layer});
}

std::string format_scaled(double value, bool currency) {
    const auto magnitude = std::abs(value);
    const char* suffix = "";
    double display = value;
    if (magnitude >= 1.0e12) { display /= 1.0e12; suffix = "T"; }
    else if (magnitude >= 1.0e9) { display /= 1.0e9; suffix = "B"; }
    else if (magnitude >= 1.0e6) { display /= 1.0e6; suffix = "M"; }
    else if (magnitude >= 1.0e3) { display /= 1.0e3; suffix = "K"; }
    const auto sign = currency && display < 0.0 ? "-" : "";
    display = std::abs(display);
    const auto body = suffix[0] == '\0' ? std::format("{:.0f}", display) :
        (display >= 100.0 ? std::format("{:.0f}{}", display, suffix) : std::format("{:.1f}{}", display, suffix));
    return std::string(sign) + body;
}

} // namespace

bool ProductionUiLayout::valid(std::uint32_t width, std::uint32_t height) const noexcept {
    if (width == 0U || height == 0U || widgets.empty()) return false;
    return std::all_of(widgets.begin(), widgets.end(), [width, height](const Widget& widget) {
        return !widget.visible || widget.bounds.inside(static_cast<float>(width), static_cast<float>(height));
    });
}

const Widget* ProductionUiLayout::find(WidgetId id) const noexcept {
    const auto found = std::find_if(widgets.begin(), widgets.end(), [id](const Widget& widget) { return widget.id == id; });
    return found == widgets.end() ? nullptr : &*found;
}

ProductionUiLayout build_production_ui_layout(std::uint32_t width, std::uint32_t height, UiScreen screen, bool inspector_open) {
    ProductionUiLayout layout{};
    if (width == 0U || height == 0U) return layout;
    const float w = static_cast<float>(width);
    const float h = static_cast<float>(height);
    layout.scale = std::clamp(std::min(w / 1920.0F, h / 1080.0F), 0.667F, 2.0F);
    const float s = layout.scale;
    const float margin = 12.0F * s;
    const float top_height = 48.0F * s;
    const float bottom_height = 90.0F * s;
    const float rail_width = 68.0F * s;
    const float inspector_width = std::min(390.0F * s, w * 0.32F);
    layout.top_status = {margin, margin, w - 2.0F * margin, top_height};
    layout.tool_rail = {margin, layout.top_status.y + top_height + margin, rail_width,
        h - top_height - bottom_height - 4.0F * margin};
    layout.bottom_status = {margin, h - bottom_height - margin, w - 2.0F * margin, bottom_height};
    layout.tool_options = {layout.tool_rail.x + rail_width + margin, layout.bottom_status.y - 184.0F * s,
        std::min(440.0F * s, w * 0.42F), 172.0F * s};
    layout.inspector = {w - inspector_width - margin, layout.top_status.y + top_height + margin,
        inspector_width, layout.bottom_status.y - layout.top_status.y - top_height - 2.0F * margin};
    layout.notification_stack = {w - std::min(380.0F * s, w * 0.36F) - margin,
        layout.top_status.y + top_height + margin, std::min(380.0F * s, w * 0.36F), 200.0F * s};
    layout.modal_layer = {w * 0.18F, h * 0.12F, w * 0.64F, h * 0.72F};

    add_widget(layout, TopStatus, WidgetKind::Panel, layout.top_status, "ui.status");
    add_widget(layout, ToolRail, WidgetKind::Panel, layout.tool_rail, "ui.tools");
    add_widget(layout, ToolOptions, WidgetKind::Panel, layout.tool_options, "ui.options");
    add_widget(layout, BottomStatus, WidgetKind::Panel, layout.bottom_status, "ui.time");
    add_widget(layout, NotificationStack, WidgetKind::Notification, layout.notification_stack, "ui.notifications", true, 2);
    if (inspector_open) add_widget(layout, Inspector, WidgetKind::ScrollView, layout.inspector, "ui.inspector", true, 3);
    if (screen != UiScreen::City) add_widget(layout, ModalLayer, WidgetKind::Modal, layout.modal_layer, "ui.management", true, 10);
    if (screen == UiScreen::Settings) {
        constexpr std::array<std::string_view, 5> labels{"settings.master_volume", "settings.ui_volume", "settings.effects_volume", "settings.ambient_volume", "settings.music_volume"};
        for (std::uint32_t index = 0U; index < labels.size(); ++index) {
            add_widget(layout, {300U + index}, WidgetKind::Slider,
                {layout.modal_layer.x + 32.0F * s, layout.modal_layer.y + (52.0F + static_cast<float>(index) * 62.0F) * s,
                 layout.modal_layer.width - 64.0F * s, 36.0F * s}, labels[index], true, 11);
        }
        add_widget(layout, {305U}, WidgetKind::Toggle,
            {layout.modal_layer.x + 32.0F * s, layout.modal_layer.y + 370.0F * s, 240.0F * s, 36.0F * s}, "settings.muted", true, 11);
    }

    const float button = 48.0F * s;
    const float gap = 7.0F * s;
    for (std::uint32_t index = 0U; index < 11U; ++index) {
        const UiRect bounds{layout.tool_rail.x + 10.0F * s,
            layout.tool_rail.y + 10.0F * s + static_cast<float>(index) * (button + gap), button, button};
        if (bounds.y + bounds.height <= layout.tool_rail.y + layout.tool_rail.height) {
            add_widget(layout, {100U + index}, WidgetKind::Button, bounds, "ui.tool", true, 1);
        }
    }
    const float tab_width = std::min(108.0F * s, std::max(24.0F * s, (layout.top_status.width - 24.0F * s) / 7.0F - 8.0F * s));
    const float tab_step = tab_width + 8.0F * s;
    for (std::uint32_t index = 0U; index < 7U; ++index) {
        add_widget(layout, {200U + index}, WidgetKind::Tab,
            {layout.top_status.x + 12.0F * s + static_cast<float>(index) * tab_step,
                layout.top_status.y + 8.0F * s, tab_width, 32.0F * s}, "ui.screen", true, 1);
    }
    return layout;
}

UiInputResult UiInputRouter::route(const ProductionUiLayout& layout, const UiInputFrame& input) noexcept {
    UiInputResult result{};
    const Widget* hit = hit_test(layout, input.pointer_x, input.pointer_y);
    if (hit != nullptr) result.hovered = hit->id;
    result.consumes_world_pointer = hit != nullptr || capture_.has_value();
    result.cancel_requested = input.right_pressed || input.escape_pressed;
    if (result.cancel_requested) {
        capture_.reset();
        return result;
    }
    if (input.left_pressed && hit != nullptr) {
        capture_ = hit->id;
        press_x_ = input.pointer_x;
        press_y_ = input.pointer_y;
        result.pressed = hit->id;
        if (hit->focusable) focus_ = hit->id;
    }
    if (capture_.has_value()) {
        const float travel = std::hypot(input.pointer_x - press_x_, input.pointer_y - press_y_);
        if (travel >= 3.0F || input.pointer_delta_x != 0.0F || input.pointer_delta_y != 0.0F) result.dragging = capture_;
    }
    if (input.wheel_delta != 0.0F && hit != nullptr) {
        result.scrolled = hit->id;
        result.wheel_delta = input.wheel_delta;
    }
    if (input.left_released && capture_.has_value()) {
        if (hit != nullptr && hit->id == *capture_) {
            result.clicked = capture_;
            if (last_click_ == capture_ && input.timestamp_seconds - last_click_time_ <= 0.35) result.double_clicked = capture_;
            last_click_ = capture_;
            last_click_time_ = input.timestamp_seconds;
        }
        capture_.reset();
    }
    return result;
}

void UiInputRouter::clear() noexcept {
    capture_.reset(); focus_.reset(); last_click_.reset(); last_click_time_ = -10.0;
}

bool validate_ui_persistent_state(const UiPersistentState& state) noexcept {
    const auto valid_volume = [](float value) { return std::isfinite(value) && value >= 0.0F && value <= 1.0F; };
    return state.version == 1U && static_cast<std::uint8_t>(state.screen) <= static_cast<std::uint8_t>(UiScreen::DemoEnding) &&
        static_cast<std::uint8_t>(state.tool) <= static_cast<std::uint8_t>(ToolMode::DataView) && state.data_metric <= 32U &&
        std::isfinite(state.interface_scale) && state.interface_scale >= 0.667F && state.interface_scale <= 2.0F &&
        valid_volume(state.audio_master_volume) && valid_volume(state.audio_ui_volume) && valid_volume(state.audio_effects_volume) &&
        valid_volume(state.audio_ambient_volume) && valid_volume(state.audio_music_volume);
}

void ToolSession::activate(ToolMode next, std::uint32_t next_option) noexcept {
    if (mode == next && option == next_option) return;
    mode = next; option = next_option; gesture_active = false; preview = {}; ++generation;
}

void ToolSession::begin_gesture() noexcept { gesture_active = true; preview.active = true; }

void ToolSession::update_preview(bool valid, double cost, std::string_view reason_key) {
    preview.active = true;
    preview.valid = valid;
    preview.estimated_cost = std::max(0.0, cost);
    preview.reason_key.assign(reason_key);
}

void ToolSession::finish_gesture() noexcept { gesture_active = false; preview = {}; ++generation; }

bool ToolSession::cancel() noexcept {
    const bool changed = mode != ToolMode::None || gesture_active || preview.active;
    mode = ToolMode::None; option = 0U; gesture_active = false; preview = {}; if (changed) ++generation;
    return changed;
}

std::string_view tool_mode_name(ToolMode mode) noexcept {
    constexpr std::array names{"None", "Road", "Rail", "Station", "Depot", "Zone", "Utility", "Civic", "Demolish", "Inspect", "DataView"};
    const auto index = static_cast<std::size_t>(mode);
    return index < names.size() ? names[index] : names.front();
}

std::string_view localize(std::string_view key, std::string_view locale) noexcept {
    struct Text { std::string_view key; std::string_view ja; std::string_view en; };
    static constexpr std::array values{
        Text{"ui.status", "都市状態", "City Status"}, Text{"ui.tools", "建設ツール", "Build Tools"},
        Text{"ui.options", "ツール設定", "Tool Options"}, Text{"ui.time", "シミュレーション時刻", "Simulation Time"},
        Text{"ui.notifications", "通知", "Notifications"}, Text{"ui.inspector", "インスペクター", "Inspector"},
        Text{"ui.management", "都市運営", "City Management"}, Text{"ui.tool", "ツール", "Tool"},
        Text{"ui.screen", "画面", "Screen"},
        Text{"reason.insufficient_funds", "資金が不足しています", "Insufficient funds"},
        Text{"reason.invalid_location", "建設できない場所です", "Invalid location"},
        Text{"reason.not_connected", "未接続です", "Not connected"},
        Text{"reason.capacity", "容量の上限に達しています", "Capacity constraint"}
    };
    const bool ja = locale.empty() || locale == "ja" || locale.starts_with("ja-");
    const auto found = std::find_if(values.begin(), values.end(), [key](const Text& value) { return value.key == key; });
    return found == values.end() ? key : (ja ? found->ja : found->en);
}

std::string format_compact_number(double value) { return format_scaled(value, false); }
std::string format_money(double value) { return format_yen(value, false); }
std::string format_money(double value, bool english) { return format_yen(value, english); }
std::string format_precise_number(double value, unsigned decimals) {
    decimals = std::min(decimals, 6U);
    return std::vformat("{:.{}f}", std::make_format_args(value, decimals));
}

} // namespace metroplex::ui
