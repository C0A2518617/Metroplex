#include "engine/platform/windows/webview2_host.h"

#include "engine/core/log.h"

#include <wrl.h>
#include <WebView2.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <string_view>
#include <utility>

namespace metroplex::platform::windows {
namespace {

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

constexpr std::wstring_view web_ui_host = L"metroplex.local";
constexpr std::wstring_view web_ui_origin = L"https://metroplex.local/";

std::string result_text(HRESULT result) {
    char buffer[32]{};
    const int length = std::snprintf(buffer, sizeof(buffer), "HRESULT 0x%08lX",
        static_cast<unsigned long>(result));
    return length > 0 ? std::string(buffer, static_cast<std::size_t>(length)) :
        std::string{"WebView2 operation failed"};
}

} // namespace

struct WebView2Host::Impl {
    HWND parent = nullptr;
    std::filesystem::path document;
    MessageCallback on_message;
    ComPtr<ICoreWebView2Environment> environment;
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2> webview;
    std::string error;
    std::uint32_t width = 1U;
    std::uint32_t height = 1U;
    bool transparent = false;
    bool visible = true;
    bool owns_com_apartment = false;
    bool closing = false;

    void fail(std::string message) {
        error = std::move(message);
        core::log_format(core::LogLevel::Error, "Web UI: {}", error);
    }

    void apply_bounds() noexcept {
        if (!controller) return;
        const RECT bounds{0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
        if (FAILED(controller->put_Bounds(bounds)))
            core::log(core::LogLevel::Error, "Web UI: could not resize the WebView2 controller");
    }

    HRESULT controller_created(HRESULT result, ICoreWebView2Controller* created) {
        if (closing) return S_OK;
        if (FAILED(result) || created == nullptr) {
            fail("Controller creation failed: " + result_text(result));
            return S_OK;
        }
        controller = created;
        if (FAILED(controller->get_CoreWebView2(&webview)) || !webview) {
            fail("The WebView2 controller did not expose a web view");
            return S_OK;
        }

        ComPtr<ICoreWebView2Settings> settings;
        if (SUCCEEDED(webview->get_Settings(&settings)) && settings) {
            settings->put_IsStatusBarEnabled(FALSE);
            settings->put_IsZoomControlEnabled(FALSE);
            settings->put_AreDefaultContextMenusEnabled(FALSE);
#if defined(METROPLEX_DEBUG_BUILD)
            settings->put_AreDevToolsEnabled(TRUE);
#else
            settings->put_AreDevToolsEnabled(FALSE);
#endif
        }
        if (transparent) {
            ComPtr<ICoreWebView2Controller2> controller2;
            if (SUCCEEDED(controller.As(&controller2)) && controller2) {
                controller2->put_DefaultBackgroundColor(COREWEBVIEW2_COLOR{0U, 0U, 0U, 0U});
            }
        }

        ComPtr<ICoreWebView2_3> webview3;
        if (FAILED(webview.As(&webview3)) || !webview3) {
            fail("The installed WebView2 Runtime does not support local virtual hosts");
            return S_OK;
        }
        const auto content_root = std::filesystem::absolute(document.parent_path()).wstring();
        const HRESULT mapping = webview3->SetVirtualHostNameToFolderMapping(
            web_ui_host.data(), content_root.c_str(), COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_DENY_CORS);
        if (FAILED(mapping)) {
            fail("Could not map the local Web UI content: " + result_text(mapping));
            return S_OK;
        }

        EventRegistrationToken token{};
        const auto message_handler = Callback<ICoreWebView2WebMessageReceivedEventHandler>(
            [this](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                if (closing || args == nullptr || !on_message) return S_OK;
                wchar_t* source = nullptr;
                if (FAILED(args->get_Source(&source)) || source == nullptr) return S_OK;
                const std::wstring_view source_view(source);
                const bool trusted = source_view.starts_with(web_ui_origin);
                CoTaskMemFree(source);
                if (!trusted) return S_OK;
                wchar_t* json = nullptr;
                if (FAILED(args->get_WebMessageAsJson(&json)) || json == nullptr) return S_OK;
                const int count = WideCharToMultiByte(CP_UTF8, 0, json, -1, nullptr, 0, nullptr, nullptr);
                std::string utf8;
                if (count > 1) {
                    utf8.resize(static_cast<std::size_t>(count));
                    WideCharToMultiByte(CP_UTF8, 0, json, -1, utf8.data(), count, nullptr, nullptr);
                    utf8.pop_back();
                }
                CoTaskMemFree(json);
                on_message(utf8);
                return S_OK;
            });
        webview->add_WebMessageReceived(message_handler.Get(), &token);

        apply_bounds();
        controller->put_IsVisible(visible ? TRUE : FALSE);
        auto uri = std::wstring(web_ui_origin) + document.filename().wstring();
        if (transparent) uri += L"?native=1";
        const HRESULT navigation = webview->Navigate(uri.c_str());
        if (FAILED(navigation)) fail("Navigation failed: " + result_text(navigation));
        else core::log_format(core::LogLevel::Info, "Web UI loaded {}", document.string());
        return S_OK;
    }
};

WebView2Host::WebView2Host() : impl_(std::make_unique<Impl>()) {}
WebView2Host::~WebView2Host() { close(); }

bool WebView2Host::initialize(HWND parent, const std::filesystem::path& document,
    bool transparent, MessageCallback on_message) {
    if (parent == nullptr || !std::filesystem::is_regular_file(document)) {
        impl_->fail("A valid parent window and HTML document are required");
        return false;
    }
    if (impl_->environment || impl_->controller) {
        impl_->fail("The WebView2 host was already initialized");
        return false;
    }
    impl_->parent = parent;
    impl_->document = document;
    impl_->transparent = transparent;
    impl_->on_message = std::move(on_message);
    const HRESULT apartment = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(apartment)) {
        impl_->fail(apartment == RPC_E_CHANGED_MODE ?
            "WebView2 requires the window thread to use an STA COM apartment" :
            "Could not initialize the COM apartment: " + result_text(apartment));
        return false;
    }
    impl_->owns_com_apartment = true;
    RECT bounds{};
    if (GetClientRect(parent, &bounds)) {
        impl_->width = static_cast<std::uint32_t>(std::max<LONG>(1, bounds.right));
        impl_->height = static_cast<std::uint32_t>(std::max<LONG>(1, bounds.bottom));
    }

    wchar_t* runtime_version = nullptr;
    const HRESULT runtime = GetAvailableCoreWebView2BrowserVersionString(nullptr, &runtime_version);
    if (FAILED(runtime) || runtime_version == nullptr) {
        impl_->fail("Microsoft Edge WebView2 Runtime is not installed");
        if (runtime_version != nullptr) CoTaskMemFree(runtime_version);
        return false;
    }
    core::log_format(core::LogLevel::Info, "WebView2 Runtime available");
    CoTaskMemFree(runtime_version);

    const auto environment_handler = Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
        [this](HRESULT result, ICoreWebView2Environment* environment) -> HRESULT {
            if (impl_->closing) return S_OK;
            if (FAILED(result) || environment == nullptr) {
                impl_->fail("Environment creation failed: " + result_text(result));
                return S_OK;
            }
            impl_->environment = environment;
            const auto controller_handler = Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                [this](HRESULT controller_result, ICoreWebView2Controller* controller) -> HRESULT {
                    return impl_->controller_created(controller_result, controller);
                });
            const HRESULT creation = impl_->environment->CreateCoreWebView2Controller(
                impl_->parent, controller_handler.Get());
            if (FAILED(creation)) impl_->fail("Could not request controller creation: " + result_text(creation));
            return S_OK;
        });
    const HRESULT creation = CreateCoreWebView2EnvironmentWithOptions(
        nullptr, nullptr, nullptr, environment_handler.Get());
    if (FAILED(creation)) {
        impl_->fail("Could not request environment creation: " + result_text(creation));
        return false;
    }
    return true;
}

void WebView2Host::resize(std::uint32_t width, std::uint32_t height) noexcept {
    impl_->width = std::max(1U, width);
    impl_->height = std::max(1U, height);
    impl_->apply_bounds();
}

bool WebView2Host::post_json(std::string_view json) noexcept {
    if (!impl_->webview) return false;
    const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, json.data(),
        static_cast<int>(json.size()), nullptr, 0);
    if (count <= 0) return false;
    std::wstring wide(static_cast<std::size_t>(count), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, json.data(),
        static_cast<int>(json.size()), wide.data(), count);
    return SUCCEEDED(impl_->webview->PostWebMessageAsJson(wide.c_str()));
}

void WebView2Host::set_visible(bool visible) noexcept {
    impl_->visible = visible;
    if (!impl_->controller) return;
    impl_->controller->put_IsVisible(visible ? TRUE : FALSE);
    if (visible) {
        impl_->controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
    } else if (impl_->parent != nullptr) {
        SetFocus(impl_->parent);
    }
}

void WebView2Host::close() noexcept {
    if (!impl_ || impl_->closing) return;
    impl_->closing = true;
    if (impl_->controller) impl_->controller->Close();
    impl_->webview.Reset();
    impl_->controller.Reset();
    impl_->environment.Reset();
    if (impl_->owns_com_apartment) {
        CoUninitialize();
        impl_->owns_com_apartment = false;
    }
}

bool WebView2Host::ready() const noexcept { return impl_->webview != nullptr; }
bool WebView2Host::visible() const noexcept { return impl_->visible; }
std::string_view WebView2Host::error() const noexcept { return impl_->error; }

} // namespace metroplex::platform::windows
