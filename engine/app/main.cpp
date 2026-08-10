#include "engine/core/log.h"
#include "engine/core/profiling.h"
#include "engine/graphics/dx12/dx12_renderer.h"
#include "engine/platform/windows/win32_window.h"

#include <Windows.h>

#include <exception>
#include <format>
#include <chrono>
#include <cstdint>
#include <thread>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    using namespace metroplex;
    core::initialize_logging();
    try {
        platform::windows::Win32Window window;
        graphics::dx12::Dx12Renderer renderer;
        if (!window.create(L"Metroplex", 1280, 720, [&renderer](std::uint32_t width, std::uint32_t height) {
                renderer.resize(width, height);
            })) {
            core::log(core::LogLevel::Fatal, "Metroplex window creation failed");
            core::shutdown_logging();
            return 1;
        }
        renderer.initialize(window.native_handle(), window.width(), window.height());
        window.show();
        core::log_format(core::LogLevel::Info, "Metroplex started with {} backend", renderer.backend_name());

        while (window.pump_messages()) {
            METROPLEX_ZONE_SCOPED("frame");
            {
                METROPLEX_ZONE_SCOPED("simulation");
                METROPLEX_ZONE_SCOPED("world update");
            }
            {
                METROPLEX_ZONE_SCOPED("rendering");
                renderer.render_frame();
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        renderer.shutdown();
        core::shutdown_logging();
        return 0;
    } catch (const std::exception& error) {
        core::log_format(core::LogLevel::Fatal, "Metroplex terminated with error: {}", error.what());
        core::shutdown_logging();
        return 1;
    }
}
