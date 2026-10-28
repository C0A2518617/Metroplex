#pragma once

#include "engine/ui/web_message_contract.h"

#include <Windows.h>

#include <cstdint>
#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace metroplex::platform::windows {

class WebView2Host final {
public:
    using MessageCallback = std::function<void(ui::ValidatedWebCommand)>;

    enum class Status : std::uint8_t { Idle, Starting, Ready, Failed, Closed };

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
    // Asynchronous document-only toggle; never hide the controller or move
    // native focus while the DX12 swapchain is presenting underneath it.
    bool set_hud_hidden(bool hidden) noexcept;
    // Fixed Web UI regression actions, not a general script execution API.
    bool exercise_hud_key_for_test(bool repeat = false) noexcept;
    bool exercise_escape_key_for_test() noexcept;
    bool exercise_renderer_failure_for_test() noexcept;
    [[nodiscard]] bool failed_and_hidden_for_test() const noexcept;
    bool check_hud_for_test(bool hidden, std::function<void(bool)> completed) noexcept;
    bool check_news_feed_for_test(std::function<void(bool)> completed) noexcept;
    bool release_news_feed_for_test(std::function<void(bool)> completed) noexcept;
    bool simulation_priority_for_test(unsigned stage, std::function<void(bool)> completed) noexcept;
    // One request at a time through both capture and file writing. COM stays
    // on the UI thread; a bounded worker writes owned PNG bytes. Results are
    // published only after close/write succeeds, and close() joins that writer.
    [[nodiscard]] bool request_preview_capture(
        const std::filesystem::path& path) noexcept;
    [[nodiscard]] std::optional<PreviewCaptureResult>
        take_preview_capture_result() noexcept;
    bool exercise_test_control(std::uint32_t index) noexcept;
    // Strictly bounded selectors used by the opt-in construction acceptance
    // scenario. This still clicks the shipped Web UI; it does not post native
    // controls or mutate gameplay state directly.
    bool exercise_test_construction_control(std::uint32_t index) noexcept;
    bool exercise_photo_controls_for_test(std::uint32_t stage) noexcept;
    // Completes the startup handshake after the modular entry posts {type:"ready"}.
    void mark_document_ready() noexcept;
    // Advances the startup watchdog. A stalled navigation/JS load becomes a
    // recoverable Failed state instead of hiding the native UI forever.
    void update(std::chrono::steady_clock::time_point now) noexcept;
    void close() noexcept;

    [[nodiscard]] bool ready() const noexcept;
    // True only after a native snapshot has committed the React HUD.
    [[nodiscard]] bool hud_ready() const noexcept;
    [[nodiscard]] Status status() const noexcept;
    [[nodiscard]] bool visible() const noexcept;
    [[nodiscard]] std::string_view error() const noexcept;

private:
    struct Impl;
    std::shared_ptr<Impl> impl_;
};

} // namespace metroplex::platform::windows
