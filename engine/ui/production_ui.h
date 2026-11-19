#pragma once

#include "engine/ui/money_format.h"
#include "engine/ui/player_ui.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace metroplex::ui {

enum class WidgetKind : std::uint8_t {
    Panel, Button, Toggle, Tab, Label, Icon, Tooltip, Slider, NumericInput,
    Dropdown, ScrollView, List, ProgressBar, Graph, Legend, Modal, Notification
};

enum class ToolMode : std::uint8_t {
    None, Road, Rail, Station, Depot, Zone, Utility, Civic, Demolish, Inspect, DataView
};
enum class PointerButton : std::uint8_t { None, Left, Right, Middle };

struct WidgetId {
    std::uint32_t value = 0;
    friend bool operator==(WidgetId, WidgetId) = default;
    [[nodiscard]] explicit operator bool() const noexcept { return value != 0U; }
};

struct Widget {
    WidgetId id{};
    WidgetKind kind = WidgetKind::Panel;
    UiRect bounds{};
    std::string_view label_key;
    bool visible = true;
    bool enabled = true;
    bool focusable = false;
    bool captures_pointer = true;
    std::int32_t layer = 0;
};

struct ProductionUiLayout {
    float scale = 1.0F;
    UiRect top_status{};
    UiRect tool_rail{};
    UiRect tool_options{};
    UiRect inspector{};
    UiRect bottom_status{};
    UiRect notification_stack{};
    UiRect modal_layer{};
    std::vector<Widget> widgets;

    [[nodiscard]] bool valid(std::uint32_t width, std::uint32_t height) const noexcept;
    [[nodiscard]] const Widget* find(WidgetId id) const noexcept;
};

[[nodiscard]] ProductionUiLayout build_production_ui_layout(
    std::uint32_t width, std::uint32_t height, UiScreen screen = UiScreen::City, bool inspector_open = false);

struct UiInputFrame {
    float pointer_x = 0.0F;
    float pointer_y = 0.0F;
    float pointer_delta_x = 0.0F;
    float pointer_delta_y = 0.0F;
    float wheel_delta = 0.0F;
    bool left_pressed = false;
    bool left_released = false;
    bool right_pressed = false;
    bool escape_pressed = false;
    bool shift = false;
    bool control = false;
    bool alt = false;
    double timestamp_seconds = 0.0;
};

struct UiInputResult {
    std::optional<WidgetId> hovered;
    std::optional<WidgetId> pressed;
    std::optional<WidgetId> clicked;
    std::optional<WidgetId> double_clicked;
    std::optional<WidgetId> dragging;
    std::optional<WidgetId> scrolled;
    bool consumes_world_pointer = false;
    bool cancel_requested = false;
    float wheel_delta = 0.0F;
};

class UiInputRouter {
public:
    [[nodiscard]] UiInputResult route(const ProductionUiLayout& layout, const UiInputFrame& input) noexcept;
    void clear() noexcept;
    [[nodiscard]] std::optional<WidgetId> capture() const noexcept { return capture_; }
    [[nodiscard]] std::optional<WidgetId> focus() const noexcept { return focus_; }

private:
    std::optional<WidgetId> capture_;
    std::optional<WidgetId> focus_;
    std::optional<WidgetId> last_click_;
    double last_click_time_ = -10.0;
    float press_x_ = 0.0F;
    float press_y_ = 0.0F;
};

struct UiPersistentState {
    std::uint32_t version = 1U;
    UiScreen screen = UiScreen::City;
    ToolMode tool = ToolMode::None;
    std::uint32_t tool_option = 0U;
    std::uint8_t data_metric = 0U;
    float interface_scale = 1.0F;
    bool inspector_open = false;
    bool notification_panel_open = true;
    float audio_master_volume = 1.0F;
    float audio_ui_volume = 1.0F;
    float audio_effects_volume = 1.0F;
    float audio_ambient_volume = 1.0F;
    float audio_music_volume = 1.0F;
    bool audio_muted = false;
};

[[nodiscard]] bool validate_ui_persistent_state(const UiPersistentState& state) noexcept;

struct ToolPreview {
    bool active = false;
    bool valid = false;
    double estimated_cost = 0.0;
    std::string reason_key;
};

struct ToolSession {
    ToolMode mode = ToolMode::None;
    std::uint32_t option = 0;
    bool gesture_active = false;
    std::uint64_t generation = 0;
    ToolPreview preview{};

    void activate(ToolMode next, std::uint32_t next_option = 0U) noexcept;
    void begin_gesture() noexcept;
    void update_preview(bool valid, double cost, std::string_view reason_key);
    void finish_gesture() noexcept;
    [[nodiscard]] bool cancel() noexcept;
};

[[nodiscard]] std::string_view tool_mode_name(ToolMode mode) noexcept;
[[nodiscard]] std::string_view localize(std::string_view key, std::string_view locale = "en-US") noexcept;
[[nodiscard]] std::string format_compact_number(double value);
[[nodiscard]] std::string format_money(double value);
[[nodiscard]] std::string format_money(double value, bool english);
[[nodiscard]] std::string format_precise_number(double value, unsigned decimals = 2U);

} // namespace metroplex::ui
