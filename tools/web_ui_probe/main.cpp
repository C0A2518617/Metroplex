#include "engine/core/log.h"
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

    platform::windows::WebView2Host web_ui;
    platform::windows::Win32Window window;
    if (!window.create(L"Metroplex Web UI Probe", 1600U, 900U,
        [&web_ui](std::uint32_t width, std::uint32_t height) { web_ui.resize(width, height); })) {
        return 1;
    }

    const auto document = executable_directory() / L"web_ui" / L"final.html";
    const bool self_test = command_line != nullptr &&
        std::wstring_view(command_line).find(L"--self-test") != std::wstring_view::npos;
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
    if (!web_ui.initialize(window.native_handle(), document, user_data, true,
        [](std::string_view message) {
            core::log_format(core::LogLevel::Info, "Web UI message: {}", message);
        })) {
        const std::wstring diagnostic(web_ui.error().begin(), web_ui.error().end());
        if (!self_test)
            MessageBoxW(window.native_handle(), diagnostic.c_str(), L"Metroplex Web UI Probe", MB_ICONERROR);
        return 1;
    }

    if (!self_test) window.show(command);
    while (window.pump_messages()) {
        web_ui.update(std::chrono::steady_clock::now());
        if (self_test && web_ui.status() ==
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
