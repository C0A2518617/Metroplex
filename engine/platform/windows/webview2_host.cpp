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
#include <exception>
#include <fstream>
#include <future>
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
    std::wstring news_test_coordinates;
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
    std::future<WebView2Host::PreviewCaptureResult> preview_write;
    WebView2Host::Status status = WebView2Host::Status::Idle;
    std::chrono::steady_clock::time_point started_at{};

    void finish_preview_write(bool wait = false) noexcept {
        if (!preview_write.valid() || (!wait && preview_write.wait_for(
                std::chrono::seconds{0}) != std::future_status::ready)) return;
        try { preview_capture_result = preview_write.get(); }
        catch (const std::exception& failure) {
            preview_capture_result = PreviewCaptureResult{
                false, preview_capture_path, failure.what()};
        }
        preview_capture_pending = false;
    }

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
    impl_->finish_preview_write();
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
            if (impl_->closing) return S_OK;
            const auto completed_started = std::chrono::steady_clock::now();
            PreviewCaptureResult capture{};
            capture.path = impl_->preview_capture_path;
            if (SUCCEEDED(result) && impl_->preview_capture_stream) {
                LARGE_INTEGER zero{};
                STATSTG statistics{};
                const bool readable = SUCCEEDED(impl_->preview_capture_stream->Seek(
                        zero, STREAM_SEEK_SET, nullptr)) &&
                    SUCCEEDED(impl_->preview_capture_stream->Stat(
                        &statistics, STATFLAG_NONAME)) &&
                    statistics.cbSize.QuadPart > 0 &&
                    statistics.cbSize.QuadPart <= 64U * 1024U * 1024U;
                if (readable) {
                    const auto size = static_cast<std::size_t>(
                        statistics.cbSize.QuadPart);
                    std::vector<std::byte> bytes(size);
                    ULONG read = 0U;
                    if (SUCCEEDED(impl_->preview_capture_stream->Read(
                            bytes.data(), static_cast<ULONG>(bytes.size()), &read)) &&
                        read == bytes.size()) {
                        // COM and the HGLOBAL stream stay on their owner STA.
                        // The one bounded writer owns only copied bytes/path;
                        // filesystem/antivirus latency must not stall DispatchMessage.
                        try {
                            impl_->preview_write = std::async(std::launch::async,
                                [path = capture.path, bytes = std::move(bytes)] {
                                    PreviewCaptureResult written{false, path, {}};
                                    std::error_code directory_error;
                                    if (!path.parent_path().empty())
                                        std::filesystem::create_directories(path.parent_path(), directory_error);
                                    if (!directory_error) {
                                        std::ofstream output(path, std::ios::binary | std::ios::trunc);
                                        if (output) {
                                            output.write(reinterpret_cast<const char*>(bytes.data()),
                                                static_cast<std::streamsize>(bytes.size()));
                                            output.close();
                                            written.success = static_cast<bool>(output);
                                        }
                                    }
                                    if (!written.success) written.error = directory_error ?
                                        "could not create the WebView preview directory: " + directory_error.message() :
                                        "could not write the WebView preview PNG";
                                    return written;
                                });
                        } catch (const std::exception& failure) {
                            capture.error = std::string("could not start WebView preview writer: ") + failure.what();
                        }
                    } else {
                        capture.error = "could not read the WebView preview stream";
                    }
                } else {
                    capture.error = "the WebView preview stream was empty or exceeded 64 MiB";
                }
            } else {
                capture.error = "WebView CapturePreview failed: " +
                    result_text(result);
            }
            if (!impl_->preview_write.valid()) {
                impl_->preview_capture_result = std::move(capture);
                impl_->preview_capture_pending = false;
            }
            impl_->preview_capture_stream.Reset();
            const auto completed_ms = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - completed_started).count();
            if (completed_ms > 4.0) core::log_format(core::LogLevel::Info,
                "Slow Web UI preview completion ms={}", completed_ms);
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
    impl_->finish_preview_write();
    if (!impl_->preview_capture_result) return std::nullopt;
    auto result = std::move(impl_->preview_capture_result);
    impl_->preview_capture_result.reset();
    return result;
}

void WebView2Host::close() noexcept {
    if (!impl_ || impl_->closing) return;
    impl_->closing = true;
    // Joining happens only at shutdown, never on a live rendering frame.
    impl_->finish_preview_write(true);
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
        L"[data-tool=routes]", L"#feedBtn", L"[data-tool=roads]", L"[data-tool=zones]", L"[data-tool=select]",
        L"[data-nav=stats] [data-chart=power]", L"[data-nav=stats] [data-chart=waste]",
        L"[data-nav=stats] [data-chart=utilityReport]",
        L"#feedList [data-feed-id=\"news-2\"]", L"#feedList [data-feed-id=\"news-3\"]"};
    if (index >= std::size(selectors)) return false;
    const std::wstring script = std::wstring(L"(()=>{const b=document.querySelector('") + selectors[index] +
        L"');if(!b||b.disabled)return false;b.click();return true;})()";
    return SUCCEEDED(impl_->webview->ExecuteScript(script.c_str(), nullptr));
}

bool WebView2Host::set_hud_hidden(bool hidden) noexcept {
    return post_json(hidden ? R"({"type":"hudVisibility","hidden":true})" :
        R"({"type":"hudVisibility","hidden":false})");
}

bool WebView2Host::exercise_hud_key_for_test(bool repeat) noexcept {
    if (!impl_->webview || impl_->closing) return false;
    const auto script = repeat ?
        LR"(document.dispatchEvent(new KeyboardEvent('keydown',{key:'F2',keyCode:113,repeat:true,bubbles:true}));)" :
        LR"(document.dispatchEvent(new KeyboardEvent('keydown',{key:'F2',keyCode:113,bubbles:true}));document.dispatchEvent(new KeyboardEvent('keyup',{key:'F2',keyCode:113,bubbles:true}));)";
    return SUCCEEDED(impl_->webview->ExecuteScript(script, nullptr));
}

bool WebView2Host::check_hud_for_test(bool hidden,
    std::function<void(bool)> completed) noexcept {
    if (!impl_->webview || impl_->closing) return false;
    // Assert the actual computed HUD visibility and pointer hit target, not
    // just the CSS class. Both browser input and transparent world input must
    // remain alive through every toggle.
    const auto script = LR"((()=>{
        const hidden=document.documentElement.classList.contains('hud-hidden');
        if(!window.__hudTestDiagnostics) {
            window.__hudTestDiagnostics={};
            window.addEventListener('error',e=>{window.__hudTestDiagnostics.error=e.message;});
            window.chrome.webview.addEventListener('message',e=>{
                if(e.data?.type==='snapshot') {
                    window.__hudTestDiagnostics.feedCount=e.data.cityFeed?.length;
                    window.__hudTestDiagnostics.snapshots=(window.__hudTestDiagnostics.snapshots||0)+1;
                }
            });
        }
        const frame=document.getElementById('frame');
        const button=document.querySelector('[data-tool="select"]');
        if(!frame||!button)return 'invalid';
        const controls=[...frame.children,...document.body.children].filter(e=>e!==frame);
        if(hidden && (!controls.every(e=>getComputedStyle(e).display==='none') ||
            document.elementFromPoint(innerWidth/2,innerHeight/2)!==frame))return 'invalid';
        if(!hidden && button.getClientRects().length===0)return 'invalid';
        return hidden?'hidden':'visible';
    })())";
    const auto handler = Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
        [hidden, completed = std::move(completed)](HRESULT result, LPCWSTR json) -> HRESULT {
            completed(SUCCEEDED(result) && json != nullptr &&
                std::wstring_view(json) == (hidden ? L"\"hidden\"" : L"\"visible\""));
            return S_OK;
        });
    return SUCCEEDED(impl_->webview->ExecuteScript(script, handler.Get()));
}

bool WebView2Host::check_news_feed_for_test(std::function<void(bool)> completed) noexcept {
    if (!ready() || !impl_->webview) return false;
    const auto script=LR"((()=>{try{
        const panel=document.getElementById('feedPanel');
        if(!panel.classList.contains('open'))document.getElementById('feedBtn').click();
        document.querySelector('.feed-filter[data-tier="all"]').click();
        const archive=document.getElementById('feedArchiveToggle');
        if(archive.getAttribute('aria-pressed')!=='true')archive.click();
        const article=document.querySelector('[data-feed-id="news-1"]');
        if(!article)return 'opening article missing; '+JSON.stringify(window.__hudTestDiagnostics);
        if(!archive.getClientRects().length||!article.getClientRects().length)return 'archive hidden';
        article.click();
        const body=document.getElementById('articleBody').textContent;
        if(!document.getElementById('articleLayer').classList.contains('open')||body.length<80)return 'article body hidden or empty';
        const original=window.MetroplexI18n.locale;
        for(const locale of ['en-US','ja-JP']) {
            document.getElementById('articleClose').click();
            window.MetroplexI18n.setLocale(locale);
            document.querySelector('[data-feed-id="news-1"]').click();
            const copy=document.getElementById('articleBody').textContent;
            if(!copy.includes(locale==='en-US'?'opening snapshot':'取材開始時点'))return 'article locale mismatch: '+locale;
        }
        document.getElementById('articleClose').click();
        window.MetroplexI18n.setLocale(original);
        const sample={sourceKey:'economy.labor_shortage',tier:'crucial',facts:{jobs:7788023,labor:5100443,employed:5100443,unemployment:0}};
        for(const locale of ['en-US','ja-JP']) {
            window.openLiveCityFeedArticle(window.enrichCityArticle(sample,locale));
            const values=document.querySelectorAll('.article-metric dd');
            if(values.length!==6||values[0].textContent!=='7,788,023')return 'numeric diagnosis missing';
            for(const value of values)if(value.scrollWidth>value.clientWidth+1)return 'diagnostic value overflow';
        }
        const expanded={id:'news-test',sourceKey:'desk.rail.annual',title:'Rail report',summary:'Observed service load',facts:{railLoad:.832,railLoadPreviousYear:.8,railLoadYearChange:.04,railWait:7,railServices:4,railTrips:12000,railUnmet:.12}};
        for(const locale of ['en-US','ja-JP']) {
            window.openLiveCityFeedArticle(window.enrichCityArticle(expanded,locale));
            const values=[...document.querySelectorAll('.article-metric dd')];
            if(!values.some(v=>v.textContent==='+4.0%')||!values.some(v=>v.textContent==='+3.2 pt'))return 'yearly comparison missing';
            for(const value of values)if(value.scrollWidth>value.clientWidth+1)return 'yearly metric overflow';
            if(!document.querySelector('.article-routes [data-view-control="DataRail"]'))return 'rail report route missing';
        }
        window.openLiveCityFeedArticle(window.enrichCityArticle({...expanded,sourceKey:'column.environment.crows',facts:{air:.3,noise:.4}},'ja-JP'));
        if(!document.getElementById('articleKicker').textContent.includes('風刺')||!document.getElementById('articleChain').textContent.includes('架空'))return 'satire disclosure missing';
        window.openLiveCityFeedArticle(window.enrichCityArticle(sample,original));
        const messages=[],post=window.chrome.webview.postMessage;
        try {
            window.chrome.webview.postMessage=message=>messages.push(message);
            document.querySelector('.article-routes [data-view-control="DataTransportation"]').click();
        } finally {window.chrome.webview.postMessage=post;}
        if(!messages.some(m=>m.type==='control'&&m.name==='DataTransportation'))return 'diagnostic route did not reach bridge';
        if(document.getElementById('articleLayer').classList.contains('open')||panel.classList.contains('open'))return 'diagnostic route left modal blocking map';
        document.getElementById('feedBtn').click();
        const target=document.querySelector('[data-feed-id="news-1"]');
        target.scrollIntoView({block:'center'});
        const r=target.getBoundingClientRect();
        const x=r.x+r.width/2,y=r.y+r.height/2;
        if(!target.contains(document.elementFromPoint(x,y)))return 'article is not hittable';
        window.__feedPressTest={target,down:false,clicked:false,snapshots:window.__hudTestDiagnostics.snapshots};
        target.addEventListener('pointerdown',()=>{window.__feedPressTest.down=true;},{once:true});
        target.addEventListener('click',()=>{window.__feedPressTest.clicked=true;},{once:true});
        return [x,y];}catch(error){return String(error);}
    })())";
    const auto handler=Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
        [this,completed=std::move(completed)](HRESULT result,LPCWSTR json)->HRESULT {
            double x=0,y=0;
            const bool passed=SUCCEEDED(result)&&json&&swscanf_s(json,L"[%lf,%lf]",&x,&y)==2;
            if(!passed && json) {
                std::string diagnostic;
                for(auto character:std::wstring_view(json)) diagnostic+=character<128?static_cast<char>(character):'?';
                core::log(core::LogLevel::Warning,"City Feed validation: "+diagnostic);
            }
            if(!passed){completed(false);return S_OK;}
            impl_->news_test_coordinates=L"\"x\":"+std::to_wstring(x)+L",\"y\":"+std::to_wstring(y);
            const auto moved=Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(
                [this,completed](HRESULT move_result,LPCWSTR)->HRESULT {
                    if(FAILED(move_result)){completed(false);return S_OK;}
                    const auto down=Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(
                        [completed](HRESULT down_result,LPCWSTR)->HRESULT {completed(SUCCEEDED(down_result));return S_OK;});
                    const auto params=L"{\"type\":\"mousePressed\",\"button\":\"left\",\"buttons\":1,\"clickCount\":1,"+impl_->news_test_coordinates+L"}";
                    if(FAILED(impl_->webview->CallDevToolsProtocolMethod(L"Input.dispatchMouseEvent",params.c_str(),down.Get())))completed(false);
                    return S_OK;
                });
            const auto params=L"{\"type\":\"mouseMoved\","+impl_->news_test_coordinates+L"}";
            if(FAILED(impl_->webview->CallDevToolsProtocolMethod(L"Input.dispatchMouseEvent",params.c_str(),moved.Get())))completed(false);
            return S_OK;
        });
    return SUCCEEDED(impl_->webview->ExecuteScript(script,handler.Get()));
}

bool WebView2Host::release_news_feed_for_test(std::function<void(bool)> completed) noexcept {
    if(!ready()||!impl_->webview||impl_->news_test_coordinates.empty())return false;
    const auto released=Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(
        [this,completed](HRESULT result,LPCWSTR)->HRESULT {
            if(FAILED(result)){completed(false);return S_OK;}
            const auto verified=Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
                [completed](HRESULT status,LPCWSTR json)->HRESULT {
                    completed(SUCCEEDED(status)&&json&&std::wstring_view(json)==L"true");return S_OK;
                });
            const auto script=LR"((()=>{
                const p=window.__feedPressTest;
                if(!(p&&p.down&&p.clicked&&p.target.isConnected&&p.target===document.querySelector('[data-feed-id="news-1"]')&&window.__hudTestDiagnostics.snapshots-p.snapshots>=3&&document.getElementById('articleLayer').classList.contains('open')))return false;
                document.getElementById('articleClose').click();
                const archive=document.getElementById('feedArchiveToggle');
                if(archive.getAttribute('aria-pressed')==='true')archive.click();
                const road=[...document.querySelectorAll('#feedList [data-feed-id]')].find(card=>card.liveFeedItem?.routes?.some(route=>route.segmentId>0));
                if(!road)return false;
                road.click();
                const details=document.querySelector('.article-technical');
                const button=document.querySelector('.article-routes [data-focus-road]');
                if(!details||details.open||!button||button.hasAttribute('data-view-control'))return false;
                if([...document.querySelectorAll('.article-metric dt')].some(label=>label.textContent.includes('ID')))return false;
                const r=button.getBoundingClientRect();
                if(!button.contains(document.elementFromPoint(r.x+r.width/2,r.y+r.height/2)))return false;
                button.click(); // Real bridge: the native startup test verifies selection and navigation.
                return !document.getElementById('articleLayer').classList.contains('open')&&!document.getElementById('feedPanel').classList.contains('open');
            })())";
            if(FAILED(impl_->webview->ExecuteScript(script,verified.Get())))completed(false);
            return S_OK;
        });
    const auto params=L"{\"type\":\"mouseReleased\",\"button\":\"left\",\"buttons\":0,\"clickCount\":1,"+impl_->news_test_coordinates+L"}";
    return SUCCEEDED(impl_->webview->CallDevToolsProtocolMethod(L"Input.dispatchMouseEvent",params.c_str(),released.Get()));
}

bool WebView2Host::simulation_priority_for_test(unsigned stage, std::function<void(bool)> completed) noexcept {
    if(!ready()||!impl_->webview)return false;
    const auto script=stage==0U?
        LR"((()=>{document.dispatchEvent(new KeyboardEvent('keydown',{key:'F5',keyCode:116,bubbles:true}));document.dispatchEvent(new KeyboardEvent('keydown',{key:'F5',keyCode:116,repeat:true,bubbles:true}));document.dispatchEvent(new KeyboardEvent('keyup',{key:'F5',keyCode:116,bubbles:true}));return true;})())":stage==1U?
        LR"((()=>{const s=document.getElementById('simulationPriorityScreen');if(!s?.classList.contains('active'))return false;const b=s.querySelector('button'),r=b.getBoundingClientRect();return b.contains(document.elementFromPoint(r.x+r.width/2,r.y+r.height/2))&&[...document.querySelectorAll('[data-demand-value]')].some(e=>Number(e.textContent)>0);})())":
        LR"((()=>{document.querySelector('#simulationPriorityScreen button').click();return true;})())";
    const auto handler=Callback<ICoreWebView2ExecuteScriptCompletedHandler>([completed](HRESULT result,LPCWSTR json)->HRESULT {
        completed(SUCCEEDED(result)&&json&&std::wstring_view(json)==L"true");return S_OK;
    });
    return SUCCEEDED(impl_->webview->ExecuteScript(script,handler.Get()));
}

void WebView2Host::mark_document_ready() noexcept {
    if (impl_->status == Status::Starting && impl_->webview) {
        impl_->status = Status::Ready;
        impl_->error.clear();
    }
}

void WebView2Host::update(std::chrono::steady_clock::time_point now) noexcept {
    impl_->finish_preview_write();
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
        L"[data-mp-category-id=utilities]",
        L"[data-mp-item-id=\"build.power\"]",
        L"[data-mp-item-id=\"build.solar\"]",
        L"[data-mp-item-id=\"build.water\"]",
        L"[data-mp-item-id=\"build.sewage\"]",
        L"[data-tool=select]",
        L"[data-tool=props]",
        L"[data-mp-item-id=\"prop.VendingMachine\"]",
        L"[data-mp-item-id=\"prop.Tree\"]",
        L"[data-mp-item-id=\"prop.Bench\"]",
        L"[data-mp-item-id=\"prop.RecyclingBins\"]",
        L"[data-mp-item-id=\"prop.FlowerBed\"]",
        L"[data-mp-item-id=\"prop.Remove\"]",
        L"#hiResBtn",
        L"[data-mp-prop-mode=\"Row\"]",
        L"[data-mp-prop-mode=\"Single\"]",
        L"[data-mp-prop-rotate]",
        L"#photoModeBtn",
        L"[data-mp-category-id=waste]",
        L"[data-mp-item-id=\"build.landfill\"]",
        L"[data-mp-item-id=\"build.incinerator\"]",
        L"[data-mp-category-id=places]",
        L"[data-mp-item-id=\"build.park\"]",
        L"[data-mp-item-id=\"build.plaza\"]",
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

bool WebView2Host::exercise_photo_controls_for_test(std::uint32_t stage) noexcept {
    if (!ready() || !impl_->webview) return false;
    static const wchar_t* scripts[] = {
        LR"((()=>{document.getElementById('photoModeBtn').dispatchEvent(new MouseEvent('click',{bubbles:true,shiftKey:true}));})())",
        LR"((()=>{const p=document.getElementById('photoSettingsPanel');if(!p||p.hidden||p.getBoundingClientRect().width<200)return;const set=(id,v)=>{const e=document.getElementById(id);if(e.type==='checkbox')e.checked=v;else e.value=v;e.dispatchEvent(new Event('input',{bubbles:true}));};set('photoAutofocus',false);set('photoDepth',345);set('photoRange',72);set('photoBlur',0.65);set('photoGrade',0.4);set('photoHour',5);set('photoMinute',37);set('photoTimeRunning',false);})())",
        LR"((()=>{const a=document.getElementById('photoAutofocus');a.checked=true;a.dispatchEvent(new Event('input',{bubbles:true}));document.getElementById('frame').dispatchEvent(new PointerEvent('pointermove',{bubbles:true,clientX:innerWidth*.25,clientY:innerHeight*.7}));})())",
        LR"((()=>{document.getElementById('photoSettingsPanel').dispatchEvent(new PointerEvent('pointermove',{bubbles:true,clientX:40,clientY:150}));})())",
        LR"((()=>{const e=document.getElementById('photoTimeRunning');e.checked=true;e.dispatchEvent(new Event('input',{bubbles:true}));document.getElementById('photoPanelClose').click();})())"
    };
    if (stage >= std::size(scripts)) return false;
    return SUCCEEDED(impl_->webview->ExecuteScript(scripts[stage],nullptr));
}

bool WebView2Host::ready() const noexcept { return impl_->status == Status::Ready; }
WebView2Host::Status WebView2Host::status() const noexcept { return impl_->status; }
bool WebView2Host::visible() const noexcept { return impl_->visible; }
std::string_view WebView2Host::error() const noexcept { return impl_->error; }

} // namespace metroplex::platform::windows
