#include "engine/core/log.h"
#include "engine/graphics/dx12/dx12_renderer.h"
#include "engine/ui/player_ui.h"
#include "engine/platform/windows/webview2_host.h"
#include "engine/platform/windows/win32_window.h"

#include <Windows.h>
#include <objbase.h>

#include <filesystem>
#include <chrono>
#include <fstream>
#include <string>
#include <thread>

namespace {

std::filesystem::path executable_directory() {
    std::wstring path(32768U, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    path.resize(length);
    return std::filesystem::path(path).parent_path();
}

class ComApartment final {
public:
    ComApartment() : result_(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)) {}
    ~ComApartment() { if (SUCCEEDED(result_)) CoUninitialize(); }
    [[nodiscard]] bool valid() const noexcept { return SUCCEEDED(result_); }

private:
    HRESULT result_;
};

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR command_line, int command) {
    using namespace metroplex;
    core::initialize_logging(executable_directory() / L"web_ui_probe.log");
    const ComApartment apartment;
    if (!apartment.valid()) {
        MessageBoxW(nullptr, L"WebView2 requires an STA UI thread.", L"Metroplex Web UI Probe", MB_ICONERROR);
        return 1;
    }

    const bool hud_test = command_line != nullptr &&
        std::wstring_view(command_line).find(L"--hud-self-test") != std::wstring_view::npos;
    graphics::dx12::Dx12Renderer renderer;
    platform::windows::WebView2Host web_ui;
    platform::windows::Win32Window window;
    if (!window.create(L"Metroplex Web UI Probe", 1600U, 900U,
        [&](std::uint32_t width, std::uint32_t height) {
            if (hud_test) renderer.resize(width, height);
            web_ui.resize(width, height);
        })) {
        return 1;
    }

    const auto document = executable_directory() / L"web_ui" / L"final.html";
    const bool self_test = hud_test || (command_line != nullptr &&
        std::wstring_view(command_line).find(L"--self-test") != std::wstring_view::npos);
    const auto user_data = std::filesystem::temp_directory_path() /
        (L"MetroplexWebUiProbe-" + std::to_wstring(GetCurrentProcessId()));
    if (self_test) {
        platform::windows::WebView2Host invalid_document;
        if (invalid_document.initialize(window.native_handle(),
                document.parent_path() / L"missing.html", user_data / L"missing", false) ||
            invalid_document.status() != platform::windows::WebView2Host::Status::Failed)
            return 2;
        const auto blocked_path = user_data / L"not-a-directory";
        std::filesystem::create_directories(user_data);
        { std::ofstream blocked(blocked_path); blocked << "file"; }
        platform::windows::WebView2Host invalid_profile;
        if (invalid_profile.initialize(window.native_handle(), document, blocked_path, false) ||
            invalid_profile.status() != platform::windows::WebView2Host::Status::Failed)
            return 3;
    }
    if (hud_test) {
        renderer.initialize(window.native_handle(), window.width(), window.height());
        renderer.set_vsync(false);
    }
    if (!web_ui.initialize(window.native_handle(), document, user_data, true,
        [&](std::string_view message) {
            core::log_format(core::LogLevel::Info, "Web UI message: {}", message);
            // Messages have already been validated/canonicalized by the host.
            if (hud_test && message.find("\"type\":\"key\"") != std::string_view::npos &&
                message.find("\"key\":113") != std::string_view::npos) {
                window.inject_key(VK_F2,
                    message.find("\"phase\":\"down\"") != std::string_view::npos);
            }
        })) {
        const std::wstring diagnostic(web_ui.error().begin(), web_ui.error().end());
        if (!self_test)
            MessageBoxW(window.native_handle(), diagnostic.c_str(), L"Metroplex Web UI Probe", MB_ICONERROR);
        return 1;
    }

    if (!self_test) window.show(command);
    ui::PlayerUiState player_ui;
    player_ui.screen = ui::UiScreen::City;
    unsigned toggles = 0U;
    unsigned cycle = 0U;
    unsigned stage = 0U;
    bool hud_started = false;
    std::optional<bool> hud_check;
    const auto test_started = std::chrono::steady_clock::now();
    auto next_action = test_started;
    while (window.pump_messages()) {
        const auto now = std::chrono::steady_clock::now();
        web_ui.update(now);
        if (hud_test && now - test_started > std::chrono::seconds{25}) return 5;
        if (hud_test && web_ui.ready()) {
            if (!hud_started) {
                if (!web_ui.post_json(R"({"type":"snapshot","uiScreen":"City","population":100000})") ||
                    !web_ui.set_hud_hidden(false)) return 6;
                hud_started = true;
                next_action = now + std::chrono::milliseconds{200};
            }
            if (window.consume_key(VK_F2)) {
                player_ui.toggle_hud_visibility();
                ++toggles;
                if (!web_ui.set_hud_hidden(player_ui.hud_hidden)) return 7;
            }
            if (!web_ui.visible()) return 8;
            if (now >= next_action) {
                switch (stage) {
                case 0:
                    if (!web_ui.exercise_hud_key_for_test()) return 9;
                    stage = 1;
                    break;
                case 1:
                    if (toggles != cycle + 1U) return 10;
                    if (!web_ui.exercise_hud_key_for_test(true)) return 11;
                    stage = 2;
                    break;
                case 2:
                    if (toggles != cycle + 1U) return 12; // Repeat must not toggle.
                    hud_check.reset();
                    if (!web_ui.check_hud_for_test((cycle % 2U) == 0U,
                        [&](bool valid) { hud_check = valid; })) return 13;
                    stage = 3;
                    break;
                case 3:
                    if (!hud_check) break;
                    if (!*hud_check) return 14;
                    ++cycle;
                    stage = 0;
                    if (cycle == 12U) {
                        if (player_ui.hud_hidden || renderer.frame_serial() < 48U) return 15;
                        core::log_format(core::LogLevel::Info,
                            "HUD regression passed: {} F2 toggles, repeats ignored, DOM/hit targets verified, {} DX12 frames",
                            toggles, renderer.frame_serial());
                        renderer.shutdown();
                        web_ui.close();
                        core::shutdown_logging();
                        return 0;
                    }
                    break;
                }
                next_action = now + std::chrono::milliseconds{100};
            }
            renderer.render_frame();
        }
        if (self_test && !hud_test && web_ui.status() ==
                platform::windows::WebView2Host::Status::Ready) {
            web_ui.close();
            std::error_code cleanup;
            std::filesystem::remove_all(user_data, cleanup);
            core::shutdown_logging();
            return 0;
        }
        if (self_test && web_ui.status() ==
                platform::windows::WebView2Host::Status::Failed) {
            core::log_format(core::LogLevel::Error, "Web UI self-test failed: {}",
                web_ui.error());
            web_ui.close();
            core::shutdown_logging();
            return 4;
        }
        if (self_test) std::this_thread::sleep_for(std::chrono::milliseconds{10});
        else WaitMessage();
    }
    web_ui.close();
    return 0;
}
