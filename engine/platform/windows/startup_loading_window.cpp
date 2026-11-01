#include "engine/platform/windows/startup_loading_window.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>
#include <windowsx.h>

namespace metroplex::platform::windows {
namespace {
constexpr wchar_t window_class_name[] = L"MetroplexStartupLoadingWindow";
constexpr UINT finish_message = WM_APP + 0x42;
constexpr UINT_PTR animation_timer = 1;

COLORREF blend(COLORREF a, COLORREF b, float amount) {
    amount = std::clamp(amount, 0.0F, 1.0F);
    const auto channel = [amount](BYTE x, BYTE y) {
        return static_cast<BYTE>(x + (y - x) * amount);
    };
    return RGB(channel(GetRValue(a), GetRValue(b)),
        channel(GetGValue(a), GetGValue(b)),
        channel(GetBValue(a), GetBValue(b)));
}

void fill(HDC dc, const RECT& rect, COLORREF color) {
    HBRUSH brush = CreateSolidBrush(color);
    FillRect(dc, &rect, brush);
    DeleteObject(brush);
}

void line(HDC dc, int x1, int y1, int x2, int y2, COLORREF color, int width = 1) {
    HPEN pen = CreatePen(PS_SOLID, width, color);
    HGDIOBJ old = SelectObject(dc, pen);
    MoveToEx(dc, x1, y1, nullptr);
    LineTo(dc, x2, y2);
    SelectObject(dc, old);
    DeleteObject(pen);
}

HFONT font(int pixels, int weight, const wchar_t* face) {
    return CreateFontW(-pixels, 0, 0, 0, weight, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
}

RECT cancel_button_rect(int width, int height, float scale) {
    const int margin = static_cast<int>(72 * scale);
    const int button_width = static_cast<int>(150 * scale);
    const int button_height = std::max(34, static_cast<int>(40 * scale));
    return {width - margin - button_width, height - margin - button_height,
        width - margin, height - margin};
}

void text(HDC dc, const std::wstring& value, RECT rect, HFONT face,
    COLORREF color, UINT format) {
    HGDIOBJ old = SelectObject(dc, face);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color);
    DrawTextW(dc, value.c_str(), static_cast<int>(value.size()), &rect,
        format | DT_NOPREFIX);
    SelectObject(dc, old);
}
} // namespace

StartupLoadingWindow::~StartupLoadingWindow() { finish(); }

bool StartupLoadingWindow::start(std::uint32_t width, std::uint32_t height,
    std::wstring title, std::wstring city_name, bool japanese, bool fullscreen, HWND parent) {
    std::unique_lock lifecycle_lock(lifecycle_mutex_);
    if (ui_thread_.joinable()) return false;

    cancel_requested_.store(false, std::memory_order_release);
    finishing_.store(false, std::memory_order_release);
    hwnd_.store(nullptr, std::memory_order_release);
    {
        std::lock_guard ready_lock(ready_mutex_);
        ready_ = false;
        creation_succeeded_ = false;
    }
    {
        std::lock_guard snapshot_lock(snapshot_mutex_);
        snapshot_ = {};
        snapshot_.stage = japanese ? L"都市を準備しています" : L"Preparing your city";
    }

    try {
        ui_thread_ = std::thread(&StartupLoadingWindow::thread_main, this,
            std::max(640U, width), std::max(400U, height), std::move(title),
            std::move(city_name), japanese, fullscreen, parent);
    } catch (...) {
        return false;
    }

    lifecycle_lock.unlock();
    std::unique_lock ready_lock(ready_mutex_);
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(4);
    while (!ready_ && std::chrono::steady_clock::now()<deadline) {
        ready_cv_.wait_for(ready_lock,std::chrono::milliseconds(10));
        if (parent) {
            // Cross-thread child creation may synchronously notify its parent.
            // Keep the owning thread pumping until creation is acknowledged.
            ready_lock.unlock();
            MSG message{};
            while (PeekMessageW(&message,nullptr,0,0,PM_REMOVE)) {
                if (message.message==WM_QUIT) {cancel();break;}
                TranslateMessage(&message);DispatchMessageW(&message);
            }
            ready_lock.lock();
        }
    }
    const bool signalled=ready_;
    const bool succeeded = signalled && creation_succeeded_;
    ready_lock.unlock();
    if (!succeeded) finish();
    return succeeded;
}

void StartupLoadingWindow::set_progress(float progress, std::wstring stage,
    std::wstring detail) {
    {
        std::lock_guard lock(snapshot_mutex_);
        snapshot_.progress = std::clamp(progress, 0.0F, 1.0F);
        snapshot_.stage = std::move(stage);
        snapshot_.detail = std::move(detail);
    }
    if (HWND window = hwnd_.load(std::memory_order_acquire)) {
        PostMessageW(window, WM_APP + 1, 0, 0);
    }
}

void StartupLoadingWindow::finish() noexcept {
    std::unique_lock lifecycle_lock(lifecycle_mutex_);
    if (!ui_thread_.joinable()) return;
    finishing_.store(true, std::memory_order_release);
    if (HWND window = hwnd_.load(std::memory_order_acquire)) {
        PostMessageW(window, finish_message, 0, 0);
    } else {
        const DWORD id = GetThreadId(static_cast<HANDLE>(ui_thread_.native_handle()));
        if (id != 0) PostThreadMessageW(id, WM_QUIT, 0, 0);
    }
    std::thread thread = std::move(ui_thread_);
    lifecycle_lock.unlock();
    if (thread.get_id() != std::this_thread::get_id()) thread.join();
    else thread.detach();
}

void StartupLoadingWindow::thread_main(std::uint32_t width, std::uint32_t height,
    std::wstring title, std::wstring city_name, bool japanese, bool fullscreen, HWND parent) noexcept {
    japanese_ = japanese;
    city_name_ = std::move(city_name);
    started_tick_ = GetTickCount64();
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    const HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.hInstance = instance;
    wc.lpfnWndProc = &StartupLoadingWindow::window_proc;
    wc.lpszClassName = window_class_name;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.style = CS_HREDRAW | CS_VREDRAW;
    const bool registered = RegisterClassExW(&wc) != 0 ||
        GetLastError() == ERROR_CLASS_ALREADY_EXISTS;

    HWND window = nullptr;
    if (registered) {
        DWORD style = fullscreen ? WS_POPUP : (WS_OVERLAPPEDWINDOW & ~WS_MAXIMIZEBOX);
        int x = CW_USEDEFAULT, y = CW_USEDEFAULT;
        if (fullscreen) {
            MONITORINFO monitor{sizeof(monitor)};
            GetMonitorInfoW(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), &monitor);
            x = monitor.rcMonitor.left;
            y = monitor.rcMonitor.top;
            width = static_cast<std::uint32_t>(monitor.rcMonitor.right - monitor.rcMonitor.left);
            height = static_cast<std::uint32_t>(monitor.rcMonitor.bottom - monitor.rcMonitor.top);
        } else {
            RECT bounds{0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
            const UINT dpi = GetDpiForSystem();
            AdjustWindowRectExForDpi(&bounds, style, FALSE, 0, dpi);
            const int outer_width = bounds.right - bounds.left;
            const int outer_height = bounds.bottom - bounds.top;
            RECT work{};
            SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
            x = work.left + std::max(0L, (work.right - work.left - outer_width) / 2);
            y = work.top + std::max(0L, (work.bottom - work.top - outer_height) / 2);
            width = static_cast<std::uint32_t>(outer_width);
            height = static_cast<std::uint32_t>(outer_height);
        }
        if (parent) {
            RECT client{};
            GetClientRect(parent,&client);
            style=WS_CHILD | WS_CLIPSIBLINGS;
            x=0; y=0; width=client.right; height=client.bottom;
        }
        window = CreateWindowExW(parent?WS_EX_NOPARENTNOTIFY:WS_EX_APPWINDOW, window_class_name, title.c_str(), style,
            x, y, static_cast<int>(width), static_cast<int>(height),
            parent, nullptr, instance, this);
    }

    const auto acknowledge_ready = [&] {
        std::lock_guard lock(ready_mutex_);
        creation_succeeded_ = window != nullptr;
        ready_ = true;
        ready_cv_.notify_all();
    };
    hwnd_.store(window, std::memory_order_release);
    if (!window) { acknowledge_ready(); return; }

    // Render once while hidden so the compositor never has to present an
    // uninitialised client surface during the first ShowWindow transition.
    RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
    ShowWindow(window, SW_SHOW);
    UpdateWindow(window);
    if (finishing_.load(std::memory_order_acquire)) {
        DestroyWindow(window);
        hwnd_.store(nullptr, std::memory_order_release);
        return;
    }
    SetTimer(window, animation_timer, 33, nullptr);
    // Child activation can synchronously notify the parent. Acknowledge only
    // after it completes while start() still pumps the parent; otherwise heavy
    // PSO creation strands the loading animation at its first paint.
    acknowledge_ready();
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    hwnd_.store(nullptr, std::memory_order_release);
}

LRESULT CALLBACK StartupLoadingWindow::window_proc(HWND hwnd, UINT message,
    WPARAM wparam, LPARAM lparam) {
    StartupLoadingWindow* self = reinterpret_cast<StartupLoadingWindow*>(
        GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<CREATESTRUCTW*>(lparam);
        self = static_cast<StartupLoadingWindow*>(create->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    return self ? self->handle_message(hwnd, message, wparam, lparam)
                : DefWindowProcW(hwnd, message, wparam, lparam);
}

LRESULT StartupLoadingWindow::handle_message(HWND hwnd, UINT message,
    WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(hwnd, &ps);
        paint(hwnd, dc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_PRINTCLIENT:
        // Keep diagnostic captures pixel-identical to the live client. This is
        // intentionally synchronous and does not expose or share HWND ownership.
        paint(hwnd, reinterpret_cast<HDC>(wparam));
        return 0;
    case WM_TIMER:
    case WM_APP + 1:
        if (const auto parent=GetParent(hwnd)) {
            RECT client{}; GetClientRect(parent,&client);
            RECT bounds{}; GetClientRect(hwnd,&bounds);
            if (bounds.right != client.right || bounds.bottom != client.bottom)
                SetWindowPos(hwnd,nullptr,0,0,client.right,client.bottom,SWP_NOACTIVATE | SWP_NOZORDER);
        }
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_KEYDOWN:
        if (wparam == VK_ESCAPE) request_cancel(hwnd);
        return 0;
    case WM_LBUTTONUP: {
        RECT client{};
        GetClientRect(hwnd, &client);
        const float scale = std::clamp(std::min(client.right / 1280.0F,
            client.bottom / 720.0F), 0.65F, 2.2F);
        const RECT button = cancel_button_rect(client.right, client.bottom, scale);
        const POINT point{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        if (PtInRect(&button, point)) request_cancel(hwnd);
        return 0;
    }
    case WM_CLOSE:
        request_cancel(hwnd);
        return 0;
    case WM_GETMINMAXINFO: {
        auto* limits = reinterpret_cast<MINMAXINFO*>(lparam);
        const UINT dpi = GetDpiForWindow(hwnd);
        limits->ptMinTrackSize.x = MulDiv(640, static_cast<int>(dpi), 96);
        limits->ptMinTrackSize.y = MulDiv(400, static_cast<int>(dpi), 96);
        return 0;
    }
    case finish_message:
        DestroyWindow(hwnd);
        return 0;
    case WM_DPICHANGED: {
        if (GetParent(hwnd)) { InvalidateRect(hwnd,nullptr,FALSE); return 0; }
        const RECT* suggested = reinterpret_cast<const RECT*>(lparam);
        SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
            suggested->right - suggested->left, suggested->bottom - suggested->top,
            SWP_NOACTIVATE | SWP_NOZORDER);
        return 0;
    }
    case WM_DESTROY:
        KillTimer(hwnd, animation_timer);
        PostQuitMessage(0);
        return 0;
    default: return DefWindowProcW(hwnd, message, wparam, lparam);
    }
}

void StartupLoadingWindow::request_cancel(HWND hwnd) noexcept {
    cancel_requested_.store(true, std::memory_order_release);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void StartupLoadingWindow::cancel() noexcept {
    cancel_requested_.store(true, std::memory_order_release);
    if (HWND window = hwnd_.load(std::memory_order_acquire))
        PostMessageW(window, WM_APP + 1, 0, 0);
}

void StartupLoadingWindow::paint(HWND hwnd, HDC target) {
    RECT client{};
    GetClientRect(hwnd, &client);
    const int w = client.right;
    const int h = client.bottom;
    if (w <= 0 || h <= 0) return;
    HDC dc = CreateCompatibleDC(target);
    HBITMAP bitmap = CreateCompatibleBitmap(target, w, h);
    HGDIOBJ old_bitmap = SelectObject(dc, bitmap);

    const COLORREF top = RGB(7, 18, 31), bottom = RGB(11, 31, 45);
    for (int y = 0; y < h; y += 4) {
        RECT band{0, y, w, std::min(h, y + 4)};
        fill(dc, band, blend(top, bottom, static_cast<float>(y) / h));
    }
    const float scale = std::clamp(std::min(w / 1280.0F, h / 720.0F), 0.65F, 2.2F);
    const int margin = static_cast<int>(72 * scale);
    const COLORREF teal = RGB(43, 215, 191);
    const COLORREF pale = RGB(220, 235, 239);
    const COLORREF muted = RGB(130, 158, 169);

    // Quiet map grid and a stylised skyline anchor the screen without motion clutter.
    for (int x = margin; x < w; x += static_cast<int>(88 * scale))
        line(dc, x, 0, x, h, RGB(13, 42, 56));
    for (int y = margin; y < h; y += static_cast<int>(72 * scale))
        line(dc, 0, y, w, y, RGB(13, 42, 56));
    const int horizon = static_cast<int>(h * 0.67F);
    for (int i = 0; i < 12; ++i) {
        const int bw = static_cast<int>((32 + (i % 3) * 13) * scale);
        const int bh = static_cast<int>((45 + (i * 29) % 130) * scale);
        const int bx = w - margin - (i + 1) * static_cast<int>(45 * scale);
        fill(dc, {bx, horizon - bh, bx + bw, horizon}, RGB(10, 38, 51));
        line(dc, bx, horizon - bh, bx + bw, horizon - bh, RGB(25, 75, 83));
    }
    POINT rail[]{{0, static_cast<LONG>(h * .76F)},
        {static_cast<LONG>(w * .32F), static_cast<LONG>(h * .67F)},
        {static_cast<LONG>(w * .68F), static_cast<LONG>(h * .72F)},
        {w, static_cast<LONG>(h * .58F)}};
    HPEN rail_pen = CreatePen(PS_SOLID, std::max(2, static_cast<int>(2 * scale)), RGB(25, 91, 96));
    HGDIOBJ old_pen = SelectObject(dc, rail_pen);
    Polyline(dc, rail, 4);
    SelectObject(dc, old_pen);
    DeleteObject(rail_pen);

    const float sweep = std::fmod((GetTickCount64() - started_tick_) / 4200.0F, 1.0F);
    const int sweep_x = static_cast<int>((w + 260 * scale) * sweep - 130 * scale);
    for (int i = 0; i < static_cast<int>(80 * scale); i += 4)
        line(dc, sweep_x + i, 0, sweep_x + i - static_cast<int>(180 * scale), h,
            blend(RGB(9, 30, 43), teal, .10F * (1.0F - i / (80 * scale))));

    Snapshot snap;
    {
        std::lock_guard lock(snapshot_mutex_);
        snap = snapshot_;
    }
    const bool cancelling = cancel_requested_.load(std::memory_order_acquire);
    const auto elapsed = (GetTickCount64() - started_tick_) / 1000;
    const int dots = static_cast<int>((GetTickCount64() / 450) % 4);
    const std::wstring brand = L"METROPLEX";
    const std::wstring city = city_name_.empty()
        ? (japanese_ ? L"新しい都市" : L"NEW CITY") : city_name_;
    std::wstring stage = cancelling
        ? (japanese_ ? L"終了しています" : L"Closing") : snap.stage;
    stage.append(dots, L'.');
    const int brand_size = std::max(24, static_cast<int>(42 * scale));
    HFONT brand_font = font(brand_size, FW_LIGHT, L"Segoe UI");
    HFONT city_font = font(std::max(16, static_cast<int>(22 * scale)), FW_SEMIBOLD,
        japanese_ ? L"Yu Gothic UI" : L"Segoe UI");
    HFONT stage_font = font(std::max(15, static_cast<int>(19 * scale)), FW_NORMAL,
        japanese_ ? L"Yu Gothic UI" : L"Segoe UI");
    HFONT small_font = font(std::max(11, static_cast<int>(13 * scale)), FW_NORMAL,
        japanese_ ? L"Yu Gothic UI" : L"Segoe UI");
    text(dc, brand, {margin, margin, w - margin, margin + brand_size * 2},
        brand_font, pale, DT_LEFT | DT_SINGLELINE);
    text(dc, city, {margin, margin + brand_size + 4, w - margin, margin + brand_size * 2 + 20},
        city_font, teal, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);

    const int content_y = static_cast<int>(h * .47F);
    text(dc, stage, {margin, content_y, w - margin, content_y + static_cast<int>(35 * scale)},
        stage_font, pale, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
    text(dc, snap.detail, {margin, content_y + static_cast<int>(36 * scale), w - margin,
        content_y + static_cast<int>(64 * scale)}, small_font, muted,
        DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);

    const int bar_y = static_cast<int>(h * .62F);
    const int bar_h = std::max(3, static_cast<int>(4 * scale));
    const int bar_w = w - margin * 2;
    fill(dc, {margin, bar_y, margin + bar_w, bar_y + bar_h}, RGB(27, 54, 65));
    const int segment = std::max(1, bar_w / 4);
    const double phase = (1.0 - std::cos((GetTickCount64()-started_tick_) * .0025)) * .5;
    const int offset = static_cast<int>((bar_w-segment)*phase);
    fill(dc, {margin+offset, bar_y, margin+offset+segment, bar_y+bar_h}, teal);
    wchar_t elapsed_text[64]{};
    swprintf_s(elapsed_text, japanese_ ? L"経過 %llu 秒" : L"Elapsed %llu s", elapsed);
    text(dc, elapsed_text, {margin, bar_y + static_cast<int>(17 * scale), w - margin,
        bar_y + static_cast<int>(45 * scale)}, small_font, muted, DT_LEFT | DT_SINGLELINE);
    const std::wstring tip = cancelling
        ? (japanese_ ? L"安全に終了するまで、そのままお待ちください"
                     : L"Please wait while Metroplex closes safely")
        : (japanese_ ? L"データを読み込んでいます"
                     : L"Loading city data");
    text(dc, tip, {margin, h - margin, w / 2, h - 12}, small_font, muted,
        DT_LEFT | DT_BOTTOM | DT_SINGLELINE);
    if (!cancelling) {
        const RECT button = cancel_button_rect(w, h, scale);
        HBRUSH button_brush = CreateSolidBrush(RGB(13, 42, 55));
        HPEN button_pen = CreatePen(PS_SOLID, std::max(1, static_cast<int>(scale)),
            RGB(46, 111, 117));
        HGDIOBJ old_brush = SelectObject(dc, button_brush);
        old_pen = SelectObject(dc, button_pen);
        RoundRect(dc, button.left, button.top, button.right, button.bottom,
            static_cast<int>(8 * scale), static_cast<int>(8 * scale));
        SelectObject(dc, old_pen);
        SelectObject(dc, old_brush);
        DeleteObject(button_pen);
        DeleteObject(button_brush);
        text(dc, japanese_ ? L"キャンセル  Esc" : L"Cancel  Esc", button,
            small_font, pale, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }

    DeleteObject(brand_font);
    DeleteObject(city_font);
    DeleteObject(stage_font);
    DeleteObject(small_font);
    BitBlt(target, 0, 0, w, h, dc, 0, 0, SRCCOPY);
    SelectObject(dc, old_bitmap);
    DeleteObject(bitmap);
    DeleteDC(dc);
}

} // namespace metroplex::platform::windows
