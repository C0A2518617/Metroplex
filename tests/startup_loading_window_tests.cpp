#include "engine/platform/windows/startup_loading_window.h"

#include <Windows.h>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <thread>

namespace {
constexpr wchar_t loading_class[] = L"MetroplexStartupLoadingWindow";

bool check(bool condition, const char* message) {
    if (!condition) std::fprintf(stderr, "FAILED: %s\n", message);
    return condition;
}

HWND wait_for_window(DWORD timeout_ms = 2000) {
    const ULONGLONG deadline = GetTickCount64() + timeout_ms;
    do {
        if (HWND window = FindWindowW(loading_class, nullptr)) return window;
        Sleep(10);
    } while (GetTickCount64() < deadline);
    return nullptr;
}

bool wait_until_gone(DWORD timeout_ms = 2000) {
    const ULONGLONG deadline = GetTickCount64() + timeout_ms;
    do {
        if (!FindWindowW(loading_class, nullptr)) return true;
        Sleep(10);
    } while (GetTickCount64() < deadline);
    return false;
}

bool capture_client_bmp(HWND window, const std::filesystem::path& output) {
    RECT client{};
    if (!GetClientRect(window, &client) || client.right <= 0 || client.bottom <= 0)
        return check(false, "capture client size should be valid");
    const LONG width = client.right;
    const LONG height = client.bottom;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height; // top-down pixels, matching the client
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;

    HDC screen = GetDC(nullptr);
    HDC memory = screen ? CreateCompatibleDC(screen) : nullptr;
    void* pixels = nullptr;
    HBITMAP bitmap = memory ? CreateDIBSection(memory, &info, DIB_RGB_COLORS,
        &pixels, nullptr, 0) : nullptr;
    if (screen) ReleaseDC(nullptr, screen);
    if (!memory || !bitmap || !pixels) {
        if (bitmap) DeleteObject(bitmap);
        if (memory) DeleteDC(memory);
        return check(false, "capture DIB should be created");
    }
    HGDIOBJ previous = SelectObject(memory, bitmap);
    DWORD_PTR ignored = 0;
    const LRESULT printed = SendMessageTimeoutW(window, WM_PRINTCLIENT,
        reinterpret_cast<WPARAM>(memory), PRF_CLIENT,
        SMTO_ABORTIFHUNG | SMTO_BLOCK, 2000, &ignored);

    const DWORD pixel_bytes = static_cast<DWORD>(width * height * 4LL);
    BITMAPFILEHEADER file{};
    file.bfType = 0x4D42;
    file.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
    file.bfSize = file.bfOffBits + pixel_bytes;
    std::ofstream stream(output, std::ios::binary | std::ios::trunc);
    if (printed && stream) {
        stream.write(reinterpret_cast<const char*>(&file), sizeof(file));
        stream.write(reinterpret_cast<const char*>(&info.bmiHeader), sizeof(info.bmiHeader));
        stream.write(static_cast<const char*>(pixels), pixel_bytes);
    }
    const bool saved = printed != 0 && stream.good();
    stream.close();
    SelectObject(memory, previous);
    DeleteObject(bitmap);
    DeleteDC(memory);
    return check(saved, "WM_PRINTCLIENT capture should write a valid BMP");
}

bool capture_visual_fixture(const std::filesystem::path& output) {
    metroplex::platform::windows::StartupLoadingWindow loading;
    if (!check(output.is_absolute(), "--capture path must be absolute")) return false;
    if (!check(loading.start(1920, 1080, L"Metroplex", L"八葉 / HACHIYO · 80M", true),
            "visual fixture start should succeed")) return false;
    HWND window = wait_for_window();
    if (!check(window != nullptr, "visual fixture HWND should exist")) return false;
    loading.set_progress(.48F, L"道路・敷地・緑地を整えています",
        L"準備が整うと自動で街に移ります。読み込み中は都市の時間が進みません。");
    // Let the posted snapshot invalidation reach the loader's message queue.
    DWORD_PTR ignored = 0;
    SendMessageTimeoutW(window, WM_NULL, 0, 0, SMTO_BLOCK, 1000, &ignored);
    const bool captured = capture_client_bmp(window, output);
    loading.finish();
    return captured;
}

bool test_responsive_while_owner_busy() {
    metroplex::platform::windows::StartupLoadingWindow loading;
    if (!check(loading.start(960, 540, L"Metroplex startup test", L"Test City", false),
            "start should create the loading window")) return false;
    HWND window = wait_for_window();
    if (!check(window != nullptr, "loading HWND should be discoverable")) return false;

    loading.set_progress(.37F, L"Loading networks", L"Building rail topology");
    // Simulate bootstrap work which does not pump messages on the owner thread.
    std::this_thread::sleep_for(std::chrono::milliseconds(180));
    DWORD_PTR result = 0;
    const LRESULT sent = SendMessageTimeoutW(window, WM_NULL, 0, 0,
        SMTO_ABORTIFHUNG | SMTO_BLOCK, 500, &result);
    const bool responsive = check(sent != 0, "UI thread should answer while owner is busy");
    loading.finish();
    return responsive && check(wait_until_gone(), "finish should close and join the window");
}

bool test_close_requests_cancel_without_destroying() {
    metroplex::platform::windows::StartupLoadingWindow loading;
    if (!check(loading.start(800, 480, L"Metroplex cancel test", L"東京", true),
            "cancel test start should succeed")) return false;
    HWND window = wait_for_window();
    if (!check(window != nullptr, "cancel test HWND should exist")) return false;
    PostMessageW(window, WM_CLOSE, 0, 0);

    const ULONGLONG deadline = GetTickCount64() + 1000;
    while (!loading.cancelled() && GetTickCount64() < deadline) Sleep(10);
    const bool flagged = check(loading.cancelled(), "WM_CLOSE should set cancellation flag");
    const bool retained = check(IsWindow(window) != FALSE,
        "cancel should retain presentation until owner calls finish");
    loading.finish();
    return flagged && retained && check(wait_until_gone(), "cancelled window should finish cleanly");
}

bool test_repeated_start_finish_and_gdi_resources() {
    // Prime process-wide GDI font/theme caches at the target window scale before
    // measuring per-iteration handle growth.
    {
        metroplex::platform::windows::StartupLoadingWindow warmup;
        if (!check(warmup.start(720, 420, L"Metroplex repeat test", L"Warmup", false),
                "warmup start should succeed")) return false;
        warmup.set_progress(1.0F, L"Ready", L"");
        std::this_thread::sleep_for(std::chrono::milliseconds(45));
        warmup.finish();
        if (!check(wait_until_gone(), "warmup finish should remove HWND")) return false;
    }
    const DWORD before = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    bool passed = true;
    for (int iteration = 0; iteration < 6; ++iteration) {
        metroplex::platform::windows::StartupLoadingWindow loading;
        passed &= check(loading.start(720, 420, L"Metroplex repeat test",
            L"Iteration " + std::to_wstring(iteration + 1), false),
            "repeated start should succeed");
        if (!passed) break;
        loading.set_progress(1.0F, L"Ready", L"");
        std::this_thread::sleep_for(std::chrono::milliseconds(45));
        loading.finish();
        passed &= check(wait_until_gone(), "repeated finish should remove HWND");
    }
    // USER/GDI caches can retain a small fixed number of process-wide objects;
    // a per-iteration leak would exceed this allowance after six cycles.
    const DWORD after = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    passed &= check(after <= before + 3, "startup window should not leak GDI objects per cycle");
    return passed;
}
} // namespace

int wmain(int argc, wchar_t** argv) {
    // Match the loader thread when querying client pixels. Otherwise a 150%
    // desktop virtualizes GetClientRect and crops the offscreen DIB to 2/3 size.
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (argc == 2 && std::wstring_view(argv[1]).starts_with(L"--capture=")) {
        const std::filesystem::path output{std::wstring_view(argv[1]).substr(10)};
        const bool passed = capture_visual_fixture(output);
        if (passed) std::wprintf(L"startup_loading_window_tests: captured %ls\n",
            output.c_str());
        return passed ? 0 : 1;
    }
    bool passed = true;
    passed &= test_responsive_while_owner_busy();
    passed &= test_close_requests_cancel_without_destroying();
    passed &= test_repeated_start_finish_and_gdi_resources();
    if (passed) std::puts("startup_loading_window_tests: PASS");
    return passed ? 0 : 1;
}
