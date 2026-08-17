#pragma once

#include <Windows.h>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace metroplex::platform::windows {

class WebView2Host final {
public:
    using MessageCallback = std::function<void(std::string_view)>;

    WebView2Host();
    ~WebView2Host();

    WebView2Host(const WebView2Host&) = delete;
    WebView2Host& operator=(const WebView2Host&) = delete;

    // Starts asynchronous WebView2 creation. The caller must keep pumping the
    // parent window's STA message loop until ready() becomes true.
    bool initialize(HWND parent, const std::filesystem::path& document,
        bool transparent, MessageCallback on_message = {});
    void resize(std::uint32_t width, std::uint32_t height) noexcept;
    bool post_json(std::string_view json) noexcept;
    void set_visible(bool visible) noexcept;
    void close() noexcept;

    [[nodiscard]] bool ready() const noexcept;
    [[nodiscard]] bool visible() const noexcept;
    [[nodiscard]] std::string_view error() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace metroplex::platform::windows
