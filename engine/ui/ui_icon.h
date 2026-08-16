#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace metroplex::ui {

// These are Metroplex semantic identifiers. Their numeric values are stable
// for a given manifest and deliberately do not expose upstream Tabler names to
// game/UI call sites.
enum class UiIcon : std::uint16_t {
    None = 0,
#define METROPLEX_UI_ICON(symbol, source, tooltip) symbol,
#include "assets_source/ui/icons/icon_manifest.inc"
#undef METROPLEX_UI_ICON
    Count
};

inline constexpr std::array<std::uint16_t, 5> ui_icon_raster_sizes{16U, 20U, 24U, 32U, 48U};
inline constexpr std::string_view ui_icon_runtime_asset = "ui/icons/metroplex_ui_icons.masset";

struct UiIconAtlasEntry {
    UiIcon icon = UiIcon::None;
    std::uint16_t page = 0U;
    std::uint16_t pixel_width = 0U;
    std::uint16_t pixel_height = 0U;
    std::uint32_t x = 0U;
    std::uint32_t y = 0U;
    float u0 = 0.0F;
    float v0 = 0.0F;
    float u1 = 0.0F;
    float v1 = 0.0F;
};

struct UiIconAtlas {
    std::uint32_t width = 0U;
    std::uint32_t height = 0U;
    std::uint16_t page_count = 0U;
    std::vector<UiIconAtlasEntry> entries;
    // Page-major, tightly packed R8 coverage. Page n starts at
    // n * width * height.
    std::vector<std::uint8_t> pixels;
    std::uint64_t content_hash = 0U;

    [[nodiscard]] bool valid() const noexcept;
};

[[nodiscard]] std::string_view ui_icon_name(UiIcon icon) noexcept;
[[nodiscard]] std::string_view ui_icon_tooltip(UiIcon icon) noexcept;
[[nodiscard]] std::optional<UiIcon> ui_icon_from_name(std::string_view name) noexcept;
[[nodiscard]] bool is_valid_ui_icon(UiIcon icon) noexcept;

[[nodiscard]] bool validate_ui_icon_atlas(const UiIconAtlas& atlas, std::string* error = nullptr);
[[nodiscard]] std::vector<std::byte> encode_ui_icon_atlas_payload(
    const UiIconAtlas& atlas, std::string* error = nullptr);
[[nodiscard]] bool decode_ui_icon_atlas_payload(
    std::span<const std::byte> payload, UiIconAtlas& atlas, std::string* error = nullptr);
[[nodiscard]] bool write_ui_icon_atlas(
    const std::filesystem::path& output, const UiIconAtlas& atlas, std::string* error = nullptr);
[[nodiscard]] bool read_ui_icon_atlas(
    const std::filesystem::path& input, UiIconAtlas& atlas, std::string* error = nullptr);

class UiIconSystem final {
public:
    static UiIconSystem& instance();

    UiIconSystem(const UiIconSystem&) = delete;
    UiIconSystem& operator=(const UiIconSystem&) = delete;

    [[nodiscard]] std::shared_ptr<const UiIconAtlas> atlas() const;
    [[nodiscard]] UiIconAtlasEntry resolve(UiIcon icon, float requested_pixels) const noexcept;
    [[nodiscard]] bool load(const std::filesystem::path& input, std::string* error = nullptr);
    [[nodiscard]] bool load_default(std::string* error = nullptr);

private:
    struct Impl;
    UiIconSystem();
    ~UiIconSystem();
    std::unique_ptr<Impl> impl_;
};

} // namespace metroplex::ui
