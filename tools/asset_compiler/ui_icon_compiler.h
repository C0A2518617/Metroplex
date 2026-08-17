#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>

namespace metroplex::tools::ui_icons {

struct UiIconCompileReport {
    std::size_t icon_count = 0U;
    std::size_t entry_count = 0U;
    std::uint32_t atlas_width = 0U;
    std::uint32_t atlas_height = 0U;
    std::uint16_t page_count = 0U;
    std::size_t pixel_bytes = 0U;
    std::uint64_t content_hash = 0U;
    std::uint64_t asset_bytes = 0U;
};

[[nodiscard]] bool compile_ui_icon_asset(
    const std::filesystem::path& manifest,
    const std::filesystem::path& source_root,
    const std::filesystem::path& output,
    UiIconCompileReport* report = nullptr,
    std::string* error = nullptr);

[[nodiscard]] bool verify_ui_icon_asset(
    const std::filesystem::path& manifest,
    const std::filesystem::path& source_root,
    const std::filesystem::path& existing,
    UiIconCompileReport* report = nullptr,
    std::string* error = nullptr);

[[nodiscard]] bool inspect_ui_icon_asset(
    const std::filesystem::path& input,
    UiIconCompileReport* report = nullptr,
    std::string* error = nullptr);

// Export the already-compiled R8 atlas for WebView consumption. The PNG and
// JavaScript metadata contain no SVG/XML and preserve the native semantic IDs.
[[nodiscard]] bool export_web_ui_icon_assets(
    const std::filesystem::path& input,
    const std::filesystem::path& png_output,
    const std::filesystem::path& metadata_output,
    std::string* error = nullptr);

} // namespace metroplex::tools::ui_icons
