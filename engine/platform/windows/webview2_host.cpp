#include "engine/platform/windows/webview2_host.h"

#include "engine/core/log.h"
#include "engine/ui/web_message_contract.h"

#include <wrl.h>
#include <WebView2.h>

#include <algorithm>
#include <cstddef>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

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
    std::filesystem::path user_data_folder;
    std::wstring query;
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
    bool preview_capture_pending = false;
    std::filesystem::path preview_capture_path;
    ComPtr<IStream> preview_capture_stream;
    std::optional<WebView2Host::PreviewCaptureResult> preview_capture_result;
    WebView2Host::Status status = WebView2Host::Status::Idle;
    std::chrono::steady_clock::time_point started_at{};

    void fail(std::string message) {
        if (status == WebView2Host::Status::Closed) return;
        error = std::move(message);
        status = WebView2Host::Status::Failed;
        if (controller) controller->put_IsVisible(FALSE);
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

        EventRegistrationToken navigation_starting_token{};
        const auto navigation_starting = Callback<ICoreWebView2NavigationStartingEventHandler>(
            [](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT {
                if (args == nullptr) return S_OK;
                wchar_t* uri = nullptr;
                if (FAILED(args->get_Uri(&uri)) || uri == nullptr) return S_OK;
                const std::wstring_view value(uri);
                const bool trusted = value.starts_with(web_ui_origin);
                CoTaskMemFree(uri);
                if (!trusted) {
                    args->put_Cancel(TRUE);
                    core::log(core::LogLevel::Warning,
                        "Web UI blocked navigation outside metroplex.local");
                }
                return S_OK;
            });
        webview->add_NavigationStarting(navigation_starting.Get(),
            &navigation_starting_token);

        EventRegistrationToken navigation_completed_token{};
        const auto navigation_completed = Callback<ICoreWebView2NavigationCompletedEventHandler>(
            [this](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs* args) -> HRESULT {
                if (closing || args == nullptr) return S_OK;
                BOOL succeeded = FALSE;
                if (FAILED(args->get_IsSuccess(&succeeded)) || !succeeded) {
                    COREWEBVIEW2_WEB_ERROR_STATUS status_code{};
                    (void)args->get_WebErrorStatus(&status_code);
                    fail("Document navigation failed (WebView2 status " +
                        std::to_string(static_cast<unsigned>(status_code)) + ")");
                }
                return S_OK;
            });
        webview->add_NavigationCompleted(navigation_completed.Get(),
            &navigation_completed_token);

        EventRegistrationToken new_window_token{};
        const auto new_window = Callback<ICoreWebView2NewWindowRequestedEventHandler>(
            [](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) -> HRESULT {
                if (args != nullptr) args->put_Handled(TRUE);
                core::log(core::LogLevel::Warning,
                    "Web UI blocked a new-window request");
                return S_OK;
            });
        webview->add_NewWindowRequested(new_window.Get(), &new_window_token);

        EventRegistrationToken token{};
        const auto message_handler = Callback<ICoreWebView2WebMessageReceivedEventHandler>(
            [this](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                if (closing || args == nullptr) return S_OK;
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
                const auto validation = ui::validate_web_message(utf8);
                if (!validation.accepted) {
                    core::log_format(core::LogLevel::Warning,
                        "Web UI rejected message: {}", validation.error);
                    return S_OK;
                }
                if (validation.type == "ready" && status == WebView2Host::Status::Starting) {
                    status = WebView2Host::Status::Ready;
                    error.clear();
                }
                if (on_message) on_message(validation.canonical_json);
                return S_OK;
            });
        webview->add_WebMessageReceived(message_handler.Get(), &token);

        apply_bounds();
        controller->put_IsVisible(visible ? TRUE : FALSE);
        auto uri = std::wstring(web_ui_origin) + document.filename().wstring();
        if (transparent) uri += L"?native=1";
        if (!query.empty()) {
            uri += transparent ? L'&' : L'?';
            uri += query;
        }
        const HRESULT navigation = webview->Navigate(uri.c_str());
        if (FAILED(navigation)) fail("Navigation failed: " + result_text(navigation));
        else core::log_format(core::LogLevel::Info, "Web UI loaded {}", document.string());
        return S_OK;
    }
};

WebView2Host::WebView2Host() : impl_(std::make_unique<Impl>()) {}
WebView2Host::~WebView2Host() { close(); }

bool WebView2Host::initialize(HWND parent, const std::filesystem::path& document,
    const std::filesystem::path& user_data_folder, bool transparent,
    MessageCallback on_message, std::wstring_view query) {
    if (parent == nullptr || !std::filesystem::is_regular_file(document) ||
        user_data_folder.empty()) {
        impl_->fail("A valid parent window, HTML document, and user-data folder are required");
        return false;
    }
    if (impl_->environment || impl_->controller) {
        impl_->fail("The WebView2 host was already initialized");
        return false;
    }
    impl_->parent = parent;
    impl_->document = document;
    std::error_code directory_error;
    impl_->user_data_folder = std::filesystem::absolute(user_data_folder);
    std::filesystem::create_directories(impl_->user_data_folder, directory_error);
    if (directory_error || !std::filesystem::is_directory(impl_->user_data_folder)) {
        impl_->fail("Could not create the WebView2 user-data folder");
        return false;
    }
    const auto write_probe = impl_->user_data_folder / ".metroplex-write-test";
    {
        std::ofstream output(write_probe, std::ios::binary | std::ios::trunc);
        output << "ok";
        if (!output) {
            impl_->fail("The WebView2 user-data folder is not writable");
            return false;
        }
    }
    std::filesystem::remove(write_probe, directory_error);
    directory_error.clear();
    impl_->query.assign(query);
    impl_->transparent = transparent;
    impl_->on_message = std::move(on_message);
    impl_->status = Status::Starting;
    impl_->started_at = std::chrono::steady_clock::now();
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
        nullptr, impl_->user_data_folder.c_str(), nullptr, environment_handler.Get());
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

bool WebView2Host::request_preview_capture(
    const std::filesystem::path& path) noexcept {
    if (!impl_->webview || impl_->closing || impl_->preview_capture_pending ||
        path.empty()) return false;
    impl_->preview_capture_result.reset();
    impl_->preview_capture_path = path;
    impl_->preview_capture_stream.Reset();
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE,
            &impl_->preview_capture_stream)) ||
        !impl_->preview_capture_stream) {
        impl_->preview_capture_result = PreviewCaptureResult{
            false, path, "could not create the WebView preview stream"};
        return false;
    }
    impl_->preview_capture_pending = true;
    const auto handler = Callback<ICoreWebView2CapturePreviewCompletedHandler>(
        [this](HRESULT result) -> HRESULT {
            PreviewCaptureResult capture{};
            capture.path = impl_->preview_capture_path;
            if (SUCCEEDED(result) && impl_->preview_capture_stream) {
                LARGE_INTEGER zero{};
                STATSTG statistics{};
                const bool readable = SUCCEEDED(impl_->preview_capture_stream->Seek(
                        zero, STREAM_SEEK_SET, nullptr)) &&
                    SUCCEEDED(impl_->preview_capture_stream->Stat(
                        &statistics, STATFLAG_NONAME)) &&
                    statistics.cbSize.QuadPart > 0;
                if (readable) {
                    const auto size = static_cast<std::size_t>(
                        statistics.cbSize.QuadPart);
                    std::vector<std::byte> bytes(size);
                    ULONG read = 0U;
                    if (SUCCEEDED(impl_->preview_capture_stream->Read(
                            bytes.data(), static_cast<ULONG>(bytes.size()), &read)) &&
                        read == bytes.size()) {
                        std::error_code directory_error;
                        if (!capture.path.parent_path().empty()) {
                            std::filesystem::create_directories(
                                capture.path.parent_path(), directory_error);
                        }
                        std::ofstream output(capture.path,
                            std::ios::binary | std::ios::trunc);
                        if (!directory_error && output) {
                            output.write(reinterpret_cast<const char*>(bytes.data()),
                                static_cast<std::streamsize>(bytes.size()));
                            capture.success = static_cast<bool>(output);
                        }
                        if (!capture.success) {
                            capture.error = directory_error ?
                                "could not create the WebView preview directory: " +
                                    directory_error.message() :
                                "could not write the WebView preview PNG";
                        }
                    } else {
                        capture.error = "could not read the WebView preview stream";
                    }
                } else {
                    capture.error = "the WebView preview stream was empty";
                }
            } else {
                capture.error = "WebView CapturePreview failed: " +
                    result_text(result);
            }
            impl_->preview_capture_result = std::move(capture);
            impl_->preview_capture_stream.Reset();
            impl_->preview_capture_pending = false;
            return S_OK;
        });
    const HRESULT request = impl_->webview->CapturePreview(
        COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT_PNG,
        impl_->preview_capture_stream.Get(), handler.Get());
    if (FAILED(request)) {
        impl_->preview_capture_pending = false;
        impl_->preview_capture_stream.Reset();
        impl_->preview_capture_result = PreviewCaptureResult{
            false, path, "could not request WebView CapturePreview: " +
                result_text(request)};
        return false;
    }
    return true;
}

std::optional<WebView2Host::PreviewCaptureResult>
WebView2Host::take_preview_capture_result() noexcept {
    if (!impl_->preview_capture_result) return std::nullopt;
    auto result = std::move(impl_->preview_capture_result);
    impl_->preview_capture_result.reset();
    return result;
}

void WebView2Host::close() noexcept {
    if (!impl_ || impl_->closing) return;
    impl_->closing = true;
    impl_->preview_capture_stream.Reset();
    impl_->preview_capture_pending = false;
    if (impl_->controller) impl_->controller->Close();
    impl_->webview.Reset();
    impl_->controller.Reset();
    impl_->environment.Reset();
    impl_->status = Status::Closed;
    if (impl_->owns_com_apartment) {
        CoUninitialize();
        impl_->owns_com_apartment = false;
    }
}

bool WebView2Host::exercise_test_control(std::uint32_t index) noexcept {
    if (!impl_->webview) return false;
    // Fixed product controls only; used by the isolated UI soak CLI.
    static const wchar_t* selectors[] = {L"[data-tool=select]", L"[data-tool=budget]", L"[data-tool=stats]",
        L"[data-tool=routes]", L"#feedBtn", L"[data-tool=roads]", L"[data-tool=zones]", L"[data-tool=select]"};
    if (index >= 8) return false;
    const std::wstring script = std::wstring(L"(()=>{const b=document.querySelector('") + selectors[index] +
        L"');if(!b||b.disabled)return false;b.click();return true;})()";
    return SUCCEEDED(impl_->webview->ExecuteScript(script.c_str(), nullptr));
}

void WebView2Host::mark_document_ready() noexcept {
    if (impl_->status == Status::Starting && impl_->webview) {
        impl_->status = Status::Ready;
        impl_->error.clear();
    }
}

void WebView2Host::update(std::chrono::steady_clock::time_point now) noexcept {
    if (impl_->status != Status::Starting ||
        impl_->started_at == std::chrono::steady_clock::time_point{}) return;
    if (now - impl_->started_at >= std::chrono::seconds{15})
        impl_->fail("Web UI startup timed out before the JavaScript ready handshake");
}

bool WebView2Host::exercise_test_construction_control(std::uint32_t index) noexcept {
    if (!impl_->webview) return false;
    // Keep this list fixed so the test harness cannot become a general script
    // injection surface. Category buttons exercise React-only tray state;
    // item buttons then cross the normal WebView/native command bridge.
    static const wchar_t* selectors[] = {
        L"[data-tool=roads]",
        L"[data-mp-item-id=\"road.local\"]",
        L"[data-tool=zones]",
        L"[data-mp-item-id=\"zone.residential.2\"]",
        L"[data-tool=build]",
        L"[data-mp-category-id=safety]",
        L"[data-mp-item-id=\"build.fire\"]",
        L"[data-tool=transit]",
        L"[data-mp-category-id=station]",
        L"[data-mp-item-id=\"rail.station.local\"]",
        L"[data-mp-category-id=track]",
        L"[data-mp-item-id=\"rail.track.single\"]",
        L"[data-tool=demolish]",
        L"[data-mp-item-id=\"demolish.any\"]",
    };
    if (index >= std::size(selectors)) return false;
    const std::wstring script = std::wstring(L"(()=>{const b=document.querySelector('") +
        selectors[index] + L"');const found=!!b;const disabled=!!b?.disabled;" +
        L"window.chrome?.webview?.postMessage({type:'constructionExerciseDiagnostic',index:" +
        std::to_wstring(index) +
        L",found,disabled,activeFeature:window.MetroplexUI?.activeFeature?.()??''});" +
        L"if(!b||b.disabled)return false;b.click();return true;})()";
    return SUCCEEDED(impl_->webview->ExecuteScript(script.c_str(), nullptr));
}

bool WebView2Host::ready() const noexcept { return impl_->status == Status::Ready; }
WebView2Host::Status WebView2Host::status() const noexcept { return impl_->status; }
bool WebView2Host::visible() const noexcept { return impl_->visible; }
std::string_view WebView2Host::error() const noexcept { return impl_->error; }

} // namespace metroplex::platform::windows
