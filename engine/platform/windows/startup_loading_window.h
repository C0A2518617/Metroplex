#pragma once

#include <Windows.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

namespace metroplex::platform::windows {

// A responsive, independent presentation window for work performed before the
// main game window can pump messages. All HWND operations stay on ui_thread_.
class StartupLoadingWindow {
public:
    StartupLoadingWindow() = default;
    ~StartupLoadingWindow();

    StartupLoadingWindow(const StartupLoadingWindow&) = delete;
    StartupLoadingWindow& operator=(const StartupLoadingWindow&) = delete;

    bool start(std::uint32_t width, std::uint32_t height,
        std::wstring title, std::wstring city_name,
        bool japanese, bool fullscreen = false, HWND parent = nullptr);
    void set_progress(float progress, std::wstring stage, std::wstring detail = {});
    void finish() noexcept;
    void cancel() noexcept;

    [[nodiscard]] bool cancelled() const noexcept {
        return cancel_requested_.load(std::memory_order_acquire);
    }

private:
    struct Snapshot {
        float progress = 0.0F;
        std::wstring stage;
        std::wstring detail;
    };

    static LRESULT CALLBACK window_proc(HWND hwnd, UINT message,
        WPARAM wparam, LPARAM lparam);
    LRESULT handle_message(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);
    void thread_main(std::uint32_t width, std::uint32_t height,
        std::wstring title, std::wstring city_name,
        bool japanese, bool fullscreen, HWND parent) noexcept;
    void paint(HWND hwnd, HDC target);
    void request_cancel(HWND hwnd) noexcept;

    std::thread ui_thread_;
    std::mutex lifecycle_mutex_;
    std::mutex ready_mutex_;
    std::condition_variable ready_cv_;
    bool ready_ = false;
    bool creation_succeeded_ = false;
    std::atomic<HWND> hwnd_{nullptr};
    std::atomic<bool> cancel_requested_{false};
    std::atomic<bool> finishing_{false};

    std::mutex snapshot_mutex_;
    Snapshot snapshot_;
    std::wstring city_name_;
    bool japanese_ = false;
    std::uint64_t started_tick_ = 0;
};

} // namespace metroplex::platform::windows
