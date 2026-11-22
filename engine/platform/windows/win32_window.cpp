#include "engine/platform/windows/win32_window.h"

#include "engine/core/log.h"

#include <algorithm>
#include <chrono>
#include <exception>
#include <imm.h>
#include <string>
#include <windowsx.h>

namespace metroplex::platform::windows {
namespace {
constexpr wchar_t window_class_name[] = L"MetroplexWindowClass";
}

Win32Window::~Win32Window() { destroy(); }

bool Win32Window::create(const wchar_t* title, std::uint32_t width, std::uint32_t height,
    ResizeCallback on_resize, bool borderless, bool fullscreen) {
    if (!SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2) &&
        GetLastError() != ERROR_ACCESS_DENIED) {
        core::log(core::LogLevel::Warning, "Per-monitor DPI awareness could not be enabled");
    }
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSEXW window_class{};
    window_class.cbSize = sizeof(window_class);
    window_class.hInstance = instance;
    window_class.lpfnWndProc = &Win32Window::window_proc;
    window_class.lpszClassName = window_class_name;
    window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    window_class.style = CS_HREDRAW | CS_VREDRAW;
    if (!RegisterClassExW(&window_class) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        core::log(core::LogLevel::Error, "RegisterClassExW failed");
        return false;
    }

    const std::uint32_t requested_width = width;
    const std::uint32_t requested_height = height;
    borderless = borderless || fullscreen;
    int window_x = CW_USEDEFAULT;
    int window_y = CW_USEDEFAULT;
    if (fullscreen) {
        MONITORINFO monitor_info{};
        monitor_info.cbSize = sizeof(monitor_info);
        const POINT primary_point{0, 0};
        const HMONITOR monitor = MonitorFromPoint(primary_point,
            MONITOR_DEFAULTTOPRIMARY);
        if (!GetMonitorInfoW(monitor, &monitor_info)) {
            core::log(core::LogLevel::Error,
                "Could not query the primary monitor for borderless fullscreen");
            return false;
        }
        window_x = monitor_info.rcMonitor.left;
        window_y = monitor_info.rcMonitor.top;
        width = static_cast<std::uint32_t>(
            monitor_info.rcMonitor.right - monitor_info.rcMonitor.left);
        height = static_cast<std::uint32_t>(
            monitor_info.rcMonitor.bottom - monitor_info.rcMonitor.top);
    }
    const DWORD window_style = borderless ? WS_POPUP : WS_OVERLAPPEDWINDOW;
    RECT rectangle{0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
    if (!fullscreen) {
        const UINT dpi = GetDpiForSystem();
        if (!AdjustWindowRectExForDpi(&rectangle, window_style, FALSE, 0, dpi)) {
            AdjustWindowRect(&rectangle, window_style, FALSE);
        }
    }
    width_ = width;
    height_ = height;
    on_resize_ = std::move(on_resize);
    fullscreen_ = fullscreen;
    hwnd_ = CreateWindowExW(0, window_class_name, title, window_style,
        window_x, window_y, rectangle.right - rectangle.left, rectangle.bottom - rectangle.top,
        nullptr, nullptr, instance, this);
    if (!hwnd_) {
        core::log(core::LogLevel::Error, "CreateWindowExW failed");
        return false;
    }
    if (fullscreen_) {
        windowed_style_ = WS_OVERLAPPEDWINDOW;
        RECT windowed_rect{0, 0, static_cast<LONG>(requested_width),
            static_cast<LONG>(requested_height)};
        const UINT dpi = GetDpiForWindow(hwnd_);
        if (!AdjustWindowRectExForDpi(&windowed_rect,
                static_cast<DWORD>(windowed_style_), FALSE, 0, dpi)) {
            AdjustWindowRectEx(&windowed_rect,
                static_cast<DWORD>(windowed_style_), FALSE, 0);
        }
        const LONG fallback_width = windowed_rect.right - windowed_rect.left;
        const LONG fallback_height = windowed_rect.bottom - windowed_rect.top;
        windowed_placement_.showCmd = SW_SHOWNORMAL;
        windowed_placement_.rcNormalPosition = {
            100, 100, 100 + fallback_width, 100 + fallback_height};
        MONITORINFO monitor_info{};
        monitor_info.cbSize = sizeof(monitor_info);
        const HMONITOR monitor = MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST);
        if (GetMonitorInfoW(monitor, &monitor_info)) {
            const LONG windowed_width = windowed_rect.right - windowed_rect.left;
            const LONG windowed_height = windowed_rect.bottom - windowed_rect.top;
            const LONG work_width = monitor_info.rcWork.right - monitor_info.rcWork.left;
            const LONG work_height = monitor_info.rcWork.bottom - monitor_info.rcWork.top;
            const LONG left = monitor_info.rcWork.left + std::max(0L, (work_width - windowed_width) / 2L);
            const LONG top = monitor_info.rcWork.top + std::max(0L, (work_height - windowed_height) / 2L);
            windowed_placement_.rcNormalPosition = {
                left, top, left + windowed_width, top + windowed_height};
        }
    } else {
        windowed_style_ = GetWindowLongPtrW(hwnd_, GWL_STYLE);
        windowed_placement_.length = sizeof(windowed_placement_);
        (void)GetWindowPlacement(hwnd_, &windowed_placement_);
    }
    return true;
}

void Win32Window::destroy() noexcept {
    on_resize_ = {};
    on_close_request_ = {};
    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
}

bool Win32Window::pump_messages() {
    if (message_diagnostics_enabled_) {
        // Diagnostic captures only: separate sent-message/OS work inside Peek
        // from dispatched callbacks. Never drop, defer or reorder input.
        using Clock = std::chrono::steady_clock;
        const auto started = Clock::now();
        double peek_ms = 0.0, dispatch_ms = 0.0, longest_dispatch_ms = 0.0;
        unsigned count = 0U, longest_message = 0U;
        wchar_t longest_class[128]{};
        for (;;) {
            MSG message{};
            const auto before_peek = Clock::now();
            const auto available = PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE);
            const auto after_peek = Clock::now();
            peek_ms += std::chrono::duration<double, std::milli>(after_peek - before_peek).count();
            if (!available) break;
            if (message.message == WM_QUIT) return false;
            TranslateMessage(&message);
            DispatchMessageW(&message);
            const auto elapsed = std::chrono::duration<double, std::milli>(Clock::now() - after_peek).count();
            dispatch_ms += elapsed;
            ++count;
            if (elapsed > longest_dispatch_ms) {
                longest_dispatch_ms = elapsed;
                longest_message = message.message;
                longest_class[0] = L'\0';
                if (elapsed > 4.0 && message.hwnd)
                    (void)GetClassNameW(message.hwnd, longest_class, 128);
            }
        }
        const auto total_ms = std::chrono::duration<double, std::milli>(Clock::now() - started).count();
        if (total_ms > 8.0) {
            char window_class[256]{};
            (void)WideCharToMultiByte(CP_UTF8, 0, longest_class, -1,
                window_class, 256, nullptr, nullptr);
            core::log_format(core::LogLevel::Info,
                "Slow message pump total_ms={} peek_ms={} dispatch_ms={} count={} longest_ms={} message={} class={}",
                total_ms, peek_ms, dispatch_ms, count, longest_dispatch_ms,
                longest_message, window_class);
        }
        return true;
    }
    MSG message{};
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        if (message.message == WM_QUIT) return false;
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return true;
}

void Win32Window::show(int command) { ShowWindow(hwnd_, command); UpdateWindow(hwnd_); }

void Win32Window::set_close_request_callback(CloseRequestCallback callback) {
    on_close_request_ = std::move(callback);
}

void Win32Window::set_input_enabled(bool enabled) noexcept {
    input_enabled_ = enabled;
    if (enabled) return;
    pressed_keys_.fill(false);
    down_keys_.fill(false);
    left_click_ = false;
    left_button_down_ = false;
    right_click_ = false;
    right_dragging_ = false;
    right_moved_ = false;
    middle_dragging_ = false;
    drag_delta_x_ = drag_delta_y_ = 0;
    middle_drag_delta_x_ = middle_drag_delta_y_ = 0;
    wheel_delta_ = 0.0F;
    text_input_.clear();
    if (hwnd_ && GetCapture() == hwnd_) ReleaseCapture();
}

bool Win32Window::set_fullscreen(bool fullscreen) noexcept {
    if (!hwnd_) return false;
    if (fullscreen == fullscreen_) return true;

    if (fullscreen) {
        windowed_style_ = GetWindowLongPtrW(hwnd_, GWL_STYLE);
        windowed_placement_.length = sizeof(windowed_placement_);
        if (!GetWindowPlacement(hwnd_, &windowed_placement_)) return false;

        MONITORINFO monitor_info{};
        monitor_info.cbSize = sizeof(monitor_info);
        const HMONITOR monitor = MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST);
        if (!GetMonitorInfoW(monitor, &monitor_info)) return false;

        SetLastError(ERROR_SUCCESS);
        if (SetWindowLongPtrW(hwnd_, GWL_STYLE, WS_POPUP | WS_VISIBLE) == 0 &&
            GetLastError() != ERROR_SUCCESS) return false;
        if (!SetWindowPos(hwnd_, HWND_TOP,
                monitor_info.rcMonitor.left, monitor_info.rcMonitor.top,
                monitor_info.rcMonitor.right - monitor_info.rcMonitor.left,
                monitor_info.rcMonitor.bottom - monitor_info.rcMonitor.top,
                SWP_FRAMECHANGED | SWP_NOOWNERZORDER)) return false;
    } else {
        SetLastError(ERROR_SUCCESS);
        if (SetWindowLongPtrW(hwnd_, GWL_STYLE, windowed_style_) == 0 &&
            GetLastError() != ERROR_SUCCESS) return false;
        windowed_placement_.length = sizeof(windowed_placement_);
        if (!SetWindowPlacement(hwnd_, &windowed_placement_)) return false;
        if (!SetWindowPos(hwnd_, nullptr, 0, 0, 0, 0,
                SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE |
                    SWP_NOOWNERZORDER | SWP_NOZORDER)) return false;
    }

    fullscreen_ = fullscreen;
    return true;
}

bool Win32Window::consume_left_click() noexcept { const bool value = left_click_; left_click_ = false; return value; }
bool Win32Window::consume_right_click() noexcept { const bool value = right_click_; right_click_ = false; return value; }
bool Win32Window::consume_key(std::uint8_t key) noexcept { const bool value = pressed_keys_[key]; pressed_keys_[key] = false; return value; }
float Win32Window::consume_mouse_wheel() noexcept { const float value = wheel_delta_; wheel_delta_ = 0.0F; return value; }
std::string Win32Window::consume_text_input() {
    if (text_input_.empty()) return {};
    const int length = WideCharToMultiByte(CP_UTF8, 0, text_input_.data(),
        static_cast<int>(text_input_.size()), nullptr, 0, nullptr, nullptr);
    if (length <= 0) { text_input_.clear(); return {}; }
    std::string result(static_cast<std::size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text_input_.data(), static_cast<int>(text_input_.size()),
        result.data(), length, nullptr, nullptr);
    text_input_.clear();
    return result;
}
void Win32Window::inject_mouse_move(std::int32_t x, std::int32_t y) {
    (void)handle_message(WM_MOUSEMOVE, 0U, MAKELPARAM(x, y));
}
void Win32Window::sync_hover_position(std::int32_t x, std::int32_t y) noexcept {
    if (!input_enabled_ || left_button_down_ || right_dragging_ || middle_dragging_) return;
    mouse_x_ = x;
    mouse_y_ = y;
}
void Win32Window::sync_world_pointer_position(std::int32_t x, std::int32_t y) noexcept {
    if (!input_enabled_) return;
    // WebView movement callbacks may trail the physical pointer. Accumulate
    // the remaining absolute displacement after processing them; a later
    // callback plus this correction still sums to the latest net movement.
    const auto dx = x - mouse_x_, dy = y - mouse_y_;
    if (right_dragging_) {
        drag_delta_x_ += dx;
        drag_delta_y_ += dy;
        right_moved_ = right_moved_ || dx != 0 || dy != 0;
    }
    if (middle_dragging_) {
        middle_drag_delta_x_ += dx;
        middle_drag_delta_y_ += dy;
    }
    mouse_x_ = x;
    mouse_y_ = y;
}
void Win32Window::inject_mouse_button(std::uint8_t button, bool pressed,
    std::int32_t x, std::int32_t y) {
    if (!input_enabled_) return;
    mouse_x_ = x;
    mouse_y_ = y;
    // WebView2 owns the physical pointer and its capture. Routing an injected
    // down event through handle_message() called SetCapture() on the parent
    // HWND, stealing subsequent move/up events from WebView2. The first road
    // point was therefore accepted while its live preview stayed at that
    // point until camera movement forced a redraw.
    if (button == 0U) {
        if (pressed) left_click_ = true;
        left_button_down_ = pressed;
    } else if (button == 1U) {
        if (pressed) {
            middle_dragging_ = true;
            middle_drag_delta_x_ = 0;
            middle_drag_delta_y_ = 0;
        } else {
            middle_dragging_ = false;
        }
    } else if (button == 2U) {
        if (pressed) {
            right_dragging_ = true;
            right_moved_ = false;
            drag_delta_x_ = 0;
            drag_delta_y_ = 0;
        } else {
            right_dragging_ = false;
            right_click_ = !right_moved_;
        }
    }
}
void Win32Window::inject_mouse_cancel(std::uint8_t button,
    std::int32_t x, std::int32_t y) noexcept {
    if (!input_enabled_) return;
    mouse_x_ = x;
    mouse_y_ = y;
    if (button == 0U) {
        left_button_down_ = false;
        left_click_ = false;
    } else if (button == 1U) {
        middle_dragging_ = false;
        middle_drag_delta_x_ = 0;
        middle_drag_delta_y_ = 0;
    } else if (button == 2U) {
        right_dragging_ = false;
        right_click_ = false;
        right_moved_ = false;
        drag_delta_x_ = 0;
        drag_delta_y_ = 0;
    }
}
void Win32Window::inject_mouse_wheel(float delta) noexcept {
    if (input_enabled_) wheel_delta_ += delta;
}
void Win32Window::inject_key(std::uint8_t virtual_key, bool pressed) {
    const LPARAM repeat_flag = pressed && down_keys_[virtual_key] ?
        static_cast<LPARAM>(1ULL << 30U) : 0U;
    (void)handle_message(pressed ? WM_KEYDOWN : WM_KEYUP,
        static_cast<WPARAM>(virtual_key), repeat_flag);
}
bool Win32Window::consume_right_drag(std::int32_t& delta_x, std::int32_t& delta_y) noexcept {
    delta_x = drag_delta_x_; delta_y = drag_delta_y_; drag_delta_x_ = 0; drag_delta_y_ = 0;
    return delta_x != 0 || delta_y != 0;
}
bool Win32Window::consume_middle_drag(std::int32_t& delta_x, std::int32_t& delta_y) noexcept {
    delta_x = middle_drag_delta_x_; delta_y = middle_drag_delta_y_; middle_drag_delta_x_ = 0; middle_drag_delta_y_ = 0;
    return delta_x != 0 || delta_y != 0;
}

bool Win32Window::minimized() const noexcept {
    return width_ == 0U || height_ == 0U || (hwnd_ != nullptr && IsIconic(hwnd_) != FALSE);
}

LRESULT CALLBACK Win32Window::window_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    Win32Window* window = reinterpret_cast<Win32Window*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lparam);
        window = static_cast<Win32Window*>(create->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(window));
        window->hwnd_ = hwnd;
    }
    if (!window) return DefWindowProcW(hwnd, message, wparam, lparam);
    try {
        return window->handle_message(message, wparam, lparam);
    } catch (const std::exception& error) {
        core::log_format(core::LogLevel::Error, "Win32 window callback failed: {}", error.what());
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
        return 0;
    } catch (...) {
        core::log(core::LogLevel::Error, "Win32 window callback failed with an unknown exception");
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
        return 0;
    }
}

LRESULT Win32Window::handle_message(UINT message, WPARAM wparam, LPARAM lparam) {
    if (!input_enabled_) {
        switch (message) {
        case WM_KEYDOWN:
        case WM_KEYUP:
        case WM_CHAR:
        case WM_IME_COMPOSITION:
        case WM_MOUSEMOVE:
        case WM_MOUSEWHEEL:
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
        case WM_RBUTTONDOWN:
        case WM_RBUTTONUP:
        case WM_MBUTTONDOWN:
        case WM_MBUTTONUP:
            return 0;
        default:
            break;
        }
    }
    switch (message) {
    case WM_CLOSE:
        try {
            if (on_close_request_ && !on_close_request_()) return 0;
        } catch (const std::exception& error) {
            core::log_format(core::LogLevel::Error,
                "Close request callback failed: {}", error.what());
            return 0;
        } catch (...) {
            core::log(core::LogLevel::Error,
                "Close request callback failed with an unknown exception");
            return 0;
        }
        DestroyWindow(hwnd_);
        return 0;
    case WM_SIZE:
        width_ = LOWORD(lparam);
        height_ = HIWORD(lparam);
        if (on_resize_ && width_ != 0 && height_ != 0) on_resize_(width_, height_);
        return 0;
    case WM_KEYDOWN:
        if (wparam < pressed_keys_.size()) {
            down_keys_[wparam] = true;
            if ((lparam & (1LL << 30)) == 0) pressed_keys_[wparam] = true;
        }
        return 0;
    case WM_KEYUP:
        if (wparam < down_keys_.size()) down_keys_[wparam] = false;
        return 0;
    case WM_SYSKEYDOWN:
        if (wparam < pressed_keys_.size()) {
            down_keys_[wparam] = true;
            if ((lparam & (1LL << 30)) == 0) pressed_keys_[wparam] = true;
        }
        return DefWindowProcW(hwnd_, message, wparam, lparam);
    case WM_SYSKEYUP:
        if (wparam < down_keys_.size()) down_keys_[wparam] = false;
        return DefWindowProcW(hwnd_, message, wparam, lparam);
    case WM_KILLFOCUS:
    case WM_CANCELMODE:
        down_keys_.fill(false);
        left_button_down_ = false;
        right_dragging_ = false;
        middle_dragging_ = false;
        if (hwnd_ && GetCapture() == hwnd_) ReleaseCapture();
        return 0;
    case WM_CAPTURECHANGED:
        if (reinterpret_cast<HWND>(lparam) != hwnd_) {
            left_button_down_ = false;
            right_dragging_ = false;
            middle_dragging_ = false;
        }
        return 0;
    case WM_CHAR:
        if (wparam >= 0x20U && wparam != 0x7FU) text_input_.push_back(static_cast<wchar_t>(wparam));
        return 0;
    case WM_IME_COMPOSITION:
        if ((lparam & GCS_RESULTSTR) != 0) {
            const HIMC context = ImmGetContext(hwnd_);
            if (context != nullptr) {
                const LONG bytes = ImmGetCompositionStringW(context, GCS_RESULTSTR, nullptr, 0);
                if (bytes > 0) {
                    const auto old_size = text_input_.size();
                    text_input_.resize(old_size + static_cast<std::size_t>(bytes) / sizeof(wchar_t));
                    ImmGetCompositionStringW(context, GCS_RESULTSTR, text_input_.data() + old_size, bytes);
                }
                ImmReleaseContext(hwnd_, context);
            }
            return DefWindowProcW(hwnd_, message, wparam, lparam & ~static_cast<LPARAM>(GCS_RESULTSTR));
        }
        return DefWindowProcW(hwnd_, message, wparam, lparam);
    case WM_DPICHANGED: {
        const auto* suggested = reinterpret_cast<const RECT*>(lparam);
        SetWindowPos(hwnd_, nullptr, suggested->left, suggested->top,
            suggested->right - suggested->left, suggested->bottom - suggested->top,
            SWP_NOACTIVATE | SWP_NOZORDER);
        return 0;
    }
    case WM_MOUSEMOVE:
        if (right_dragging_) {
            const auto delta_x = GET_X_LPARAM(lparam) - mouse_x_;
            const auto delta_y = GET_Y_LPARAM(lparam) - mouse_y_;
            drag_delta_x_ += delta_x;
            drag_delta_y_ += delta_y;
            right_moved_ = right_moved_ || delta_x != 0 || delta_y != 0;
        }
        if (middle_dragging_) {
            middle_drag_delta_x_ += GET_X_LPARAM(lparam) - mouse_x_;
            middle_drag_delta_y_ += GET_Y_LPARAM(lparam) - mouse_y_;
        }
        mouse_x_ = GET_X_LPARAM(lparam);
        mouse_y_ = GET_Y_LPARAM(lparam);
        return 0;
    case WM_MOUSEWHEEL:
        wheel_delta_ += static_cast<float>(GET_WHEEL_DELTA_WPARAM(wparam)) /
            static_cast<float>(WHEEL_DELTA);
        return 0;
    case WM_LBUTTONDOWN:
        mouse_x_ = GET_X_LPARAM(lparam);
        mouse_y_ = GET_Y_LPARAM(lparam);
        left_click_ = true;
        left_button_down_ = true;
        SetCapture(hwnd_);
        return 0;
    case WM_LBUTTONUP:
        mouse_x_ = GET_X_LPARAM(lparam);
        mouse_y_ = GET_Y_LPARAM(lparam);
        left_button_down_ = false;
        if (!right_dragging_ && !middle_dragging_) ReleaseCapture();
        return 0;
    case WM_RBUTTONDOWN:
        mouse_x_ = GET_X_LPARAM(lparam); mouse_y_ = GET_Y_LPARAM(lparam);
        right_dragging_ = true; right_moved_ = false;
        drag_delta_x_ = 0; drag_delta_y_ = 0;
        SetCapture(hwnd_); return 0;
    case WM_RBUTTONUP:
        right_dragging_ = false; right_click_ = !right_moved_; if (!middle_dragging_) ReleaseCapture(); return 0;
    case WM_MBUTTONDOWN:
        mouse_x_ = GET_X_LPARAM(lparam); mouse_y_ = GET_Y_LPARAM(lparam); middle_dragging_ = true;
        middle_drag_delta_x_ = 0; middle_drag_delta_y_ = 0; SetCapture(hwnd_); return 0;
    case WM_MBUTTONUP:
        middle_dragging_ = false; if (!right_dragging_) ReleaseCapture(); return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    case WM_NCDESTROY: {
        const HWND destroyed_window = hwnd_;
        SetWindowLongPtrW(destroyed_window, GWLP_USERDATA, 0);
        hwnd_ = nullptr;
        return DefWindowProcW(destroyed_window, message, wparam, lparam);
    }
    default:
        return DefWindowProcW(hwnd_, message, wparam, lparam);
    }
}

} // namespace metroplex::platform::windows
