#pragma once

#include <Windows.h>

#include <cstdint>
#include <functional>

namespace metroplex::platform::windows {

class Win32Window {
public:
    using ResizeCallback = std::function<void(std::uint32_t, std::uint32_t)>;

    Win32Window() = default;
    ~Win32Window();

    Win32Window(const Win32Window&) = delete;
    Win32Window& operator=(const Win32Window&) = delete;

    bool create(const wchar_t* title, std::uint32_t width, std::uint32_t height, ResizeCallback on_resize = {});
    void destroy() noexcept;
    [[nodiscard]] bool pump_messages();
    void show(int command = SW_SHOW);

    [[nodiscard]] HWND native_handle() const noexcept { return hwnd_; }
    [[nodiscard]] std::uint32_t width() const noexcept { return width_; }
    [[nodiscard]] std::uint32_t height() const noexcept { return height_; }

private:
    static LRESULT CALLBACK window_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);
    LRESULT handle_message(UINT message, WPARAM wparam, LPARAM lparam);

    HWND hwnd_ = nullptr;
    std::uint32_t width_ = 0;
    std::uint32_t height_ = 0;
    ResizeCallback on_resize_;
};

} // namespace metroplex::platform::windows
