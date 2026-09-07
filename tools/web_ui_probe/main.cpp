#include "engine/core/log.h"
#include "engine/platform/windows/webview2_host.h"
#include "engine/platform/windows/win32_window.h"

#include <Windows.h>
#include <objbase.h>

#include <filesystem>
#include <string>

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

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int command) {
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
    const auto user_data = std::filesystem::temp_directory_path() /
        L"MetroplexWebUiProbe";
    if (!web_ui.initialize(window.native_handle(), document, user_data, false,
        [](std::string_view message) {
            core::log_format(core::LogLevel::Info, "Web UI message: {}", message);
        })) {
        const std::wstring diagnostic(web_ui.error().begin(), web_ui.error().end());
        MessageBoxW(window.native_handle(), diagnostic.c_str(), L"Metroplex Web UI Probe", MB_ICONERROR);
        return 1;
    }

    window.show(command);
    while (window.pump_messages()) WaitMessage();
    web_ui.close();
    return 0;
}
