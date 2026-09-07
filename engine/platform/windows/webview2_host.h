#pragma once

#include <Windows.h>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace metroplex::platform::windows {

class WebView2Host final {
public:
    using MessageCallback = std::function<void(std::string_view)>;

    struct PreviewCaptureResult {
        bool success = false;
        std::filesystem::path path;
        std::string error;
    };

    WebView2Host();
    ~WebView2Host();

    WebView2Host(const WebView2Host&) = delete;
    WebView2Host& operator=(const WebView2Host&) = delete;

    // Starts asynchronous WebView2 creation. The caller must keep pumping the
    // parent window's STA message loop until ready() becomes true.
    bool initialize(HWND parent, const std::filesystem::path& document,
        const std::filesystem::path& user_data_folder, bool transparent,
        MessageCallback on_message = {},
        std::wstring_view query = {});
    void resize(std::uint32_t width, std::uint32_t height) noexcept;
    bool post_json(std::string_view json) noexcept;
    void set_visible(bool visible) noexcept;
    [[nodiscard]] bool request_preview_capture(
        const std::filesystem::path& path) noexcept;
    [[nodiscard]] std::optional<PreviewCaptureResult>
        take_preview_capture_result() noexcept;
    bool exercise_test_control(std::uint32_t index) noexcept;
    // Strictly bounded selectors used by the opt-in construction acceptance
    // scenario. This still clicks the shipped Web UI; it does not post native
    // controls or mutate gameplay state directly.
    bool exercise_test_construction_control(std::uint32_t index) noexcept;
    void close() noexcept;

    [[nodiscard]] bool ready() const noexcept;
    [[nodiscard]] bool visible() const noexcept;
    [[nodiscard]] std::string_view error() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace metroplex::platform::windows
