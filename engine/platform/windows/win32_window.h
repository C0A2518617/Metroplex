#pragma once

#include <Windows.h>

#include <cstdint>
#include <array>
#include <functional>
#include <string>
#include <utility>

namespace metroplex::platform::windows {

class Win32Window {
public:
    using ResizeCallback = std::function<void(std::uint32_t, std::uint32_t)>;
    using CloseRequestCallback = std::function<bool()>;

    Win32Window() = default;
    ~Win32Window();

    Win32Window(const Win32Window&) = delete;
    Win32Window& operator=(const Win32Window&) = delete;

    bool create(const wchar_t* title, std::uint32_t width, std::uint32_t height,
        ResizeCallback on_resize = {}, bool borderless = false,
        bool fullscreen = false);
    void destroy() noexcept;
    [[nodiscard]] bool pump_messages();
    void set_message_diagnostics_enabled(bool enabled) noexcept { message_diagnostics_enabled_ = enabled; }
    void show(int command = SW_SHOW);
    void set_resize_callback(ResizeCallback callback) { on_resize_=std::move(callback); }
    // Return false from the callback to keep the window open. This lets the
    // application finish or cancel a save before WM_CLOSE destroys the window.
    void set_close_request_callback(CloseRequestCallback callback);
    // Fixed visual captures still pump window messages, but must not accept
    // camera/gameplay input from the user's keyboard or mouse.
    void set_input_enabled(bool enabled) noexcept;
    [[nodiscard]] bool input_enabled() const noexcept { return input_enabled_; }
    bool set_fullscreen(bool fullscreen) noexcept;
    [[nodiscard]] bool fullscreen() const noexcept { return fullscreen_; }
    [[nodiscard]] bool consume_left_click() noexcept;
    [[nodiscard]] bool left_button_down() const noexcept { return left_button_down_; }
    [[nodiscard]] bool consume_right_click() noexcept;
    [[nodiscard]] bool consume_key(std::uint8_t virtual_key) noexcept;
    [[nodiscard]] bool key_down(std::uint8_t virtual_key) const noexcept { return down_keys_[virtual_key]; }
    [[nodiscard]] bool consume_right_drag(std::int32_t& delta_x, std::int32_t& delta_y) noexcept;
    [[nodiscard]] bool consume_middle_drag(std::int32_t& delta_x, std::int32_t& delta_y) noexcept;
    [[nodiscard]] float consume_mouse_wheel() noexcept;
    [[nodiscard]] std::string consume_text_input();
    void inject_mouse_move(std::int32_t x, std::int32_t y);
    // Synchronize hover coordinates without manufacturing drag deltas. The
    // transparent WebView can withhold pointermove until it is activated, so
    // the app also samples the OS cursor while no button gesture is active.
    void sync_hover_position(std::int32_t x, std::int32_t y) noexcept;
    void sync_world_pointer_position(std::int32_t x, std::int32_t y) noexcept;
    void inject_mouse_button(std::uint8_t button, bool pressed,
        std::int32_t x, std::int32_t y);
    void inject_mouse_cancel(std::uint8_t button, std::int32_t x, std::int32_t y) noexcept;
    void inject_mouse_wheel(float delta) noexcept;
    void inject_key(std::uint8_t virtual_key, bool pressed);

    [[nodiscard]] HWND native_handle() const noexcept { return hwnd_; }
    [[nodiscard]] std::uint32_t width() const noexcept { return width_; }
    [[nodiscard]] std::uint32_t height() const noexcept { return height_; }
    [[nodiscard]] bool minimized() const noexcept;
    [[nodiscard]] std::int32_t mouse_x() const noexcept { return mouse_x_; }
    [[nodiscard]] std::int32_t mouse_y() const noexcept { return mouse_y_; }

private:
    static LRESULT CALLBACK window_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);
    LRESULT handle_message(UINT message, WPARAM wparam, LPARAM lparam);

    HWND hwnd_ = nullptr;
    std::uint32_t width_ = 0;
    std::uint32_t height_ = 0;
    ResizeCallback on_resize_;
    CloseRequestCallback on_close_request_;
    bool input_enabled_ = true;
    std::array<bool, 256> pressed_keys_{};
    std::array<bool, 256> down_keys_{};
    std::int32_t mouse_x_ = 0;
    std::int32_t mouse_y_ = 0;
    bool left_click_ = false;
    bool left_button_down_ = false;
    bool right_dragging_ = false;
    bool right_click_ = false;
    bool right_moved_ = false;
    std::int32_t drag_delta_x_ = 0;
    std::int32_t drag_delta_y_ = 0;
    bool middle_dragging_ = false;
    std::int32_t middle_drag_delta_x_ = 0;
    std::int32_t middle_drag_delta_y_ = 0;
    float wheel_delta_ = 0.0F;
    std::wstring text_input_;
    WINDOWPLACEMENT windowed_placement_{sizeof(WINDOWPLACEMENT)};
    LONG_PTR windowed_style_ = WS_OVERLAPPEDWINDOW;
    bool fullscreen_ = false;
    bool message_diagnostics_enabled_ = false;
};

} // namespace metroplex::platform::windows
