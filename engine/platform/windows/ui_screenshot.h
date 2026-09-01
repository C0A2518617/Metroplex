#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

namespace metroplex::platform::windows {

struct UiScreenshotCompositeResult {
    bool success = false;
    std::uint32_t width = 0U;
    std::uint32_t height = 0U;
    std::uint64_t pixel_hash = 0U;
    std::string error;
};

// Combines the renderer-owned city frame with WebView2's transparent preview.
// Neither source contains desktop windows or the mouse cursor, so the output is
// suitable for a UI-inclusive product screenshot without screen scraping.
[[nodiscard]] UiScreenshotCompositeResult composite_ui_screenshot(
    const std::filesystem::path& city_bmp,
    const std::filesystem::path& web_ui_png,
    const std::filesystem::path& output_png,
    std::uint32_t output_width = 1920U,
    std::uint32_t output_height = 1080U) noexcept;

} // namespace metroplex::platform::windows
