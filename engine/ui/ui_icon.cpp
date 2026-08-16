#include "engine/ui/ui_icon.h"

#include "engine/assets/runtime_asset.h"
#include "engine/core/log.h"
#include "engine/shipping/runtime_paths.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <tuple>
#include <unordered_set>

namespace metroplex::ui {
namespace {

constexpr std::uint32_t atlas_payload_magic = 0x4149554DU; // "MUIA" little-endian
constexpr std::uint16_t atlas_payload_version = 1U;
constexpr std::uint16_t atlas_payload_header_size = 32U;
constexpr std::uint16_t atlas_payload_entry_size = 16U;
constexpr std::uint16_t atlas_pixel_format_r8 = 1U;
constexpr std::uint32_t maximum_atlas_dimension = 8192U;
constexpr std::uint16_t maximum_atlas_pages = 64U;
constexpr std::uint64_t maximum_atlas_pixel_bytes = 256ULL * 1024ULL * 1024ULL;

bool fail(std::string* error, std::string message) {
    if (error != nullptr) *error = std::move(message);
    return false;
}

std::uint64_t fnv1a(std::span<const std::byte> bytes) noexcept {
    std::uint64_t hash = 1469598103934665603ULL;
    for (const auto value : bytes) {
        hash ^= std::to_integer<std::uint8_t>(value);
        hash *= 1099511628211ULL;
    }
    return hash;
}

bool checked_pixel_count(const UiIconAtlas& atlas, std::uint64_t& result) noexcept {
    if (atlas.width == 0U || atlas.height == 0U || atlas.page_count == 0U ||
        atlas.width > maximum_atlas_dimension || atlas.height > maximum_atlas_dimension ||
        atlas.page_count > maximum_atlas_pages) {
        return false;
    }
    const auto area = static_cast<std::uint64_t>(atlas.width) * atlas.height;
    if (area > maximum_atlas_pixel_bytes / atlas.page_count) return false;
    result = area * atlas.page_count;
    return result <= maximum_atlas_pixel_bytes &&
        result <= static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max());
}

bool approximately(float lhs, float rhs) noexcept {
    return std::abs(lhs - rhs) <= 0.000001F;
}

bool validate_compiled_coverage(const UiIconAtlas& atlas, std::string* error) {
    const auto icon_count = static_cast<std::size_t>(UiIcon::Count);
    const auto expected = (icon_count - 1U) * ui_icon_raster_sizes.size();
    if (atlas.entries.size() != expected) {
        return fail(error, "UI icon atlas does not contain exactly five raster sizes for every semantic icon");
    }
    std::vector<bool> seen(icon_count * ui_icon_raster_sizes.size(), false);
    for (const auto& entry : atlas.entries) {
        const auto raw = static_cast<std::size_t>(entry.icon);
        const auto size = std::max(entry.pixel_width, entry.pixel_height);
        const auto found = std::find(ui_icon_raster_sizes.begin(), ui_icon_raster_sizes.end(), size);
        if (found == ui_icon_raster_sizes.end() || entry.pixel_width != size || entry.pixel_height != size) {
            return fail(error, "UI icon atlas contains an unsupported raster size");
        }
        const auto size_index = static_cast<std::size_t>(std::distance(ui_icon_raster_sizes.begin(), found));
        const auto index = raw * ui_icon_raster_sizes.size() + size_index;
        if (index >= seen.size() || seen[index]) return fail(error, "UI icon atlas contains duplicate semantic/resolution metadata");
        seen[index] = true;
    }
    for (std::size_t icon = 1U; icon < icon_count; ++icon) {
        for (std::size_t size = 0U; size < ui_icon_raster_sizes.size(); ++size) {
            if (!seen[icon * ui_icon_raster_sizes.size() + size]) {
                return fail(error, "UI icon atlas is missing a semantic/resolution entry");
            }
        }
    }
    return true;
}

class LittleEndianWriter final {
public:
    void u16(std::uint16_t value) {
        bytes_.push_back(static_cast<std::byte>(value & 0xffU));
        bytes_.push_back(static_cast<std::byte>((value >> 8U) & 0xffU));
    }
    void u32(std::uint32_t value) {
        u16(static_cast<std::uint16_t>(value & 0xffffU));
        u16(static_cast<std::uint16_t>((value >> 16U) & 0xffffU));
    }
    void u64(std::uint64_t value) {
        u32(static_cast<std::uint32_t>(value & 0xffffffffULL));
        u32(static_cast<std::uint32_t>((value >> 32U) & 0xffffffffULL));
    }
    void raw(std::span<const std::uint8_t> values) {
        const auto old_size = bytes_.size();
        bytes_.resize(old_size + values.size());
        if (!values.empty()) std::memcpy(bytes_.data() + old_size, values.data(), values.size());
    }
    [[nodiscard]] std::vector<std::byte> take() { return std::move(bytes_); }

private:
    std::vector<std::byte> bytes_;
};

class LittleEndianReader final {
public:
    explicit LittleEndianReader(std::span<const std::byte> bytes) : bytes_(bytes) {}

    [[nodiscard]] bool u16(std::uint16_t& value) noexcept {
        if (remaining() < 2U) return false;
        value = static_cast<std::uint16_t>(byte(0U)) |
            static_cast<std::uint16_t>(byte(1U) << 8U);
        offset_ += 2U;
        return true;
    }
    [[nodiscard]] bool u32(std::uint32_t& value) noexcept {
        if (remaining() < 4U) return false;
        value = static_cast<std::uint32_t>(byte(0U)) |
            (static_cast<std::uint32_t>(byte(1U)) << 8U) |
            (static_cast<std::uint32_t>(byte(2U)) << 16U) |
            (static_cast<std::uint32_t>(byte(3U)) << 24U);
        offset_ += 4U;
        return true;
    }
    [[nodiscard]] bool u64(std::uint64_t& value) noexcept {
        std::uint32_t low = 0U;
        std::uint32_t high = 0U;
        if (!u32(low) || !u32(high)) return false;
        value = static_cast<std::uint64_t>(low) | (static_cast<std::uint64_t>(high) << 32U);
        return true;
    }
    [[nodiscard]] std::span<const std::byte> raw(std::size_t size) noexcept {
        if (remaining() < size) return {};
        const auto result = bytes_.subspan(offset_, size);
        offset_ += size;
        return result;
    }
    [[nodiscard]] std::size_t remaining() const noexcept { return bytes_.size() - offset_; }

private:
    [[nodiscard]] std::uint8_t byte(std::size_t relative) const noexcept {
        return std::to_integer<std::uint8_t>(bytes_[offset_ + relative]);
    }
    std::span<const std::byte> bytes_;
    std::size_t offset_ = 0U;
};

UiIconAtlas make_builtin_fallback() {
    UiIconAtlas atlas{};
    atlas.width = 64U;
    atlas.height = 64U;
    atlas.page_count = 1U;
    atlas.pixels.assign(static_cast<std::size_t>(atlas.width) * atlas.height, 0U);
    constexpr std::uint32_t origin = 8U;
    constexpr std::uint16_t size = 48U;
    for (std::uint32_t y = 0U; y < size; ++y) {
        for (std::uint32_t x = 0U; x < size; ++x) {
            const bool frame = x < 3U || y < 3U || x + 3U >= size || y + 3U >= size;
            const auto dx = x > y ? x - y : y - x;
            const auto opposite = x + y;
            const bool cross = (dx <= 2U || (opposite >= size - 3U && opposite <= size + 1U)) &&
                x >= 10U && y >= 10U && x + 10U < size && y + 10U < size;
            if (frame || cross) {
                atlas.pixels[static_cast<std::size_t>(origin + y) * atlas.width + origin + x] = 224U;
            }
        }
    }
    atlas.entries.push_back({UiIcon::Missing, 0U, size, size, origin, origin,
        static_cast<float>(origin) / atlas.width,
        static_cast<float>(origin) / atlas.height,
        static_cast<float>(origin + size) / atlas.width,
        static_cast<float>(origin + size) / atlas.height});
    std::string ignored;
    const auto payload = encode_ui_icon_atlas_payload(atlas, &ignored);
    atlas.content_hash = fnv1a(payload);
    return atlas;
}

} // namespace

bool is_valid_ui_icon(UiIcon icon) noexcept {
    const auto raw = static_cast<std::uint16_t>(icon);
    return raw > static_cast<std::uint16_t>(UiIcon::None) &&
        raw < static_cast<std::uint16_t>(UiIcon::Count);
}

std::string_view ui_icon_name(UiIcon icon) noexcept {
    switch (icon) {
    case UiIcon::None: return "None";
#define METROPLEX_UI_ICON(symbol, source, tooltip) case UiIcon::symbol: return #symbol;
#include "assets_source/ui/icons/icon_manifest.inc"
#undef METROPLEX_UI_ICON
    case UiIcon::Count: return "Count";
    }
    return "Unknown";
}

std::string_view ui_icon_tooltip(UiIcon icon) noexcept {
    switch (icon) {
    case UiIcon::None: return {};
#define METROPLEX_UI_ICON(symbol, source, tooltip) case UiIcon::symbol: return tooltip;
#include "assets_source/ui/icons/icon_manifest.inc"
#undef METROPLEX_UI_ICON
    case UiIcon::Count: return {};
    }
    return "Missing icon";
}

std::optional<UiIcon> ui_icon_from_name(std::string_view name) noexcept {
    if (name == "None") return UiIcon::None;
#define METROPLEX_UI_ICON(symbol, source, tooltip) if (name == #symbol) return UiIcon::symbol;
#include "assets_source/ui/icons/icon_manifest.inc"
#undef METROPLEX_UI_ICON
    return std::nullopt;
}

bool validate_ui_icon_atlas(const UiIconAtlas& atlas, std::string* error) {
    std::uint64_t pixel_count = 0U;
    if (!checked_pixel_count(atlas, pixel_count)) return fail(error, "UI icon atlas dimensions/page count are invalid or too large");
    if (pixel_count != atlas.pixels.size()) return fail(error, "UI icon atlas pixel byte count does not match its dimensions");
    if (atlas.entries.empty()) return fail(error, "UI icon atlas has no metadata entries");
    const auto maximum_entries = (static_cast<std::size_t>(UiIcon::Count) - 1U) * ui_icon_raster_sizes.size() * 4U;
    if (atlas.entries.size() > maximum_entries) return fail(error, "UI icon atlas contains too many metadata entries");

    bool has_missing = false;
    std::vector<std::tuple<std::uint16_t, std::uint16_t, std::uint16_t>> keys;
    keys.reserve(atlas.entries.size());
    for (const auto& entry : atlas.entries) {
        if (!is_valid_ui_icon(entry.icon)) return fail(error, "UI icon atlas contains an invalid semantic ID");
        if (entry.icon == UiIcon::Missing) has_missing = true;
        if (entry.page >= atlas.page_count || entry.pixel_width == 0U || entry.pixel_height == 0U ||
            entry.x > atlas.width || entry.y > atlas.height ||
            entry.pixel_width > atlas.width - entry.x || entry.pixel_height > atlas.height - entry.y) {
            return fail(error, "UI icon atlas entry is outside its page bounds");
        }
        const float u0 = static_cast<float>(entry.x) / static_cast<float>(atlas.width);
        const float v0 = static_cast<float>(entry.y) / static_cast<float>(atlas.height);
        const float u1 = static_cast<float>(entry.x + entry.pixel_width) / static_cast<float>(atlas.width);
        const float v1 = static_cast<float>(entry.y + entry.pixel_height) / static_cast<float>(atlas.height);
        if (!std::isfinite(entry.u0) || !std::isfinite(entry.v0) || !std::isfinite(entry.u1) || !std::isfinite(entry.v1) ||
            !approximately(entry.u0, u0) || !approximately(entry.v0, v0) ||
            !approximately(entry.u1, u1) || !approximately(entry.v1, v1)) {
            return fail(error, "UI icon atlas entry UVs do not match its integer rectangle");
        }
        keys.emplace_back(static_cast<std::uint16_t>(entry.icon), entry.pixel_width, entry.pixel_height);
    }
    if (!has_missing) return fail(error, "UI icon atlas does not contain the Missing fallback");
    std::sort(keys.begin(), keys.end());
    if (std::adjacent_find(keys.begin(), keys.end()) != keys.end()) {
        return fail(error, "UI icon atlas contains duplicate semantic/resolution entries");
    }
    return true;
}

bool UiIconAtlas::valid() const noexcept {
    try {
        return validate_ui_icon_atlas(*this, nullptr);
    } catch (...) {
        return false;
    }
}

std::vector<std::byte> encode_ui_icon_atlas_payload(const UiIconAtlas& atlas, std::string* error) {
    if (!validate_ui_icon_atlas(atlas, error)) return {};
    auto entries = atlas.entries;
    std::sort(entries.begin(), entries.end(), [](const auto& lhs, const auto& rhs) {
        return std::tie(lhs.icon, lhs.pixel_width, lhs.pixel_height, lhs.page, lhs.y, lhs.x) <
            std::tie(rhs.icon, rhs.pixel_width, rhs.pixel_height, rhs.page, rhs.y, rhs.x);
    });
    if (entries.size() > std::numeric_limits<std::uint32_t>::max()) {
        fail(error, "UI icon atlas entry count exceeds the payload format");
        return {};
    }
    LittleEndianWriter writer;
    writer.u32(atlas_payload_magic);
    writer.u16(atlas_payload_version);
    writer.u16(atlas_payload_header_size);
    writer.u32(atlas.width);
    writer.u32(atlas.height);
    writer.u16(atlas.page_count);
    writer.u16(atlas_pixel_format_r8);
    writer.u32(static_cast<std::uint32_t>(entries.size()));
    writer.u64(static_cast<std::uint64_t>(atlas.pixels.size()));
    for (const auto& entry : entries) {
        writer.u16(static_cast<std::uint16_t>(entry.icon));
        writer.u16(entry.page);
        writer.u16(entry.pixel_width);
        writer.u16(entry.pixel_height);
        writer.u32(entry.x);
        writer.u32(entry.y);
    }
    writer.raw(atlas.pixels);
    return writer.take();
}

bool decode_ui_icon_atlas_payload(std::span<const std::byte> payload, UiIconAtlas& atlas, std::string* error) {
    LittleEndianReader reader(payload);
    std::uint32_t magic = 0U;
    std::uint16_t version = 0U;
    std::uint16_t header_size = 0U;
    std::uint16_t pixel_format = 0U;
    std::uint32_t entry_count = 0U;
    std::uint64_t pixel_bytes = 0U;
    UiIconAtlas candidate{};
    if (!reader.u32(magic) || !reader.u16(version) || !reader.u16(header_size) ||
        !reader.u32(candidate.width) || !reader.u32(candidate.height) ||
        !reader.u16(candidate.page_count) || !reader.u16(pixel_format) ||
        !reader.u32(entry_count) || !reader.u64(pixel_bytes)) {
        return fail(error, "UI icon atlas payload header is truncated");
    }
    if (magic != atlas_payload_magic) return fail(error, "UI icon atlas payload magic mismatch");
    if (version != atlas_payload_version) return fail(error, "unsupported UI icon atlas payload version");
    if (header_size != atlas_payload_header_size) return fail(error, "unsupported UI icon atlas payload header size");
    if (pixel_format != atlas_pixel_format_r8) return fail(error, "unsupported UI icon atlas pixel format");
    if (entry_count == 0U || entry_count > (static_cast<std::uint32_t>(UiIcon::Count) - 1U) * ui_icon_raster_sizes.size() * 4U) {
        return fail(error, "UI icon atlas payload entry count is invalid");
    }
    const auto metadata_bytes = static_cast<std::uint64_t>(entry_count) * atlas_payload_entry_size;
    if (pixel_bytes > maximum_atlas_pixel_bytes || metadata_bytes > reader.remaining() ||
        pixel_bytes > static_cast<std::uint64_t>(reader.remaining()) - metadata_bytes ||
        metadata_bytes + pixel_bytes != reader.remaining()) {
        return fail(error, "UI icon atlas payload byte ranges are inconsistent");
    }
    candidate.entries.reserve(entry_count);
    for (std::uint32_t index = 0U; index < entry_count; ++index) {
        std::uint16_t icon = 0U;
        UiIconAtlasEntry entry{};
        if (!reader.u16(icon) || !reader.u16(entry.page) || !reader.u16(entry.pixel_width) ||
            !reader.u16(entry.pixel_height) || !reader.u32(entry.x) || !reader.u32(entry.y)) {
            return fail(error, "UI icon atlas metadata is truncated");
        }
        entry.icon = static_cast<UiIcon>(icon);
        if (candidate.width != 0U && candidate.height != 0U) {
            entry.u0 = static_cast<float>(entry.x) / static_cast<float>(candidate.width);
            entry.v0 = static_cast<float>(entry.y) / static_cast<float>(candidate.height);
            entry.u1 = static_cast<float>(entry.x + entry.pixel_width) / static_cast<float>(candidate.width);
            entry.v1 = static_cast<float>(entry.y + entry.pixel_height) / static_cast<float>(candidate.height);
        }
        candidate.entries.push_back(entry);
    }
    if (pixel_bytes > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max())) {
        return fail(error, "UI icon atlas pixel payload exceeds addressable memory");
    }
    const auto pixel_span = reader.raw(static_cast<std::size_t>(pixel_bytes));
    if (pixel_span.size() != pixel_bytes || reader.remaining() != 0U) return fail(error, "UI icon atlas pixel payload is truncated");
    candidate.pixels.resize(pixel_span.size());
    if (!pixel_span.empty()) std::memcpy(candidate.pixels.data(), pixel_span.data(), pixel_span.size());
    candidate.content_hash = fnv1a(payload);
    if (!validate_ui_icon_atlas(candidate, error) || !validate_compiled_coverage(candidate, error)) return false;
    atlas = std::move(candidate);
    return true;
}

bool write_ui_icon_atlas(const std::filesystem::path& output, const UiIconAtlas& atlas, std::string* error) {
    try {
        const auto payload = encode_ui_icon_atlas_payload(atlas, error);
        if (payload.empty()) return false;
        assets::write_runtime_asset(output, assets::AssetType::UiIconAtlas, payload);
        return true;
    } catch (const std::exception& exception) {
        return fail(error, exception.what());
    }
}

bool read_ui_icon_atlas(const std::filesystem::path& input, UiIconAtlas& atlas, std::string* error) {
    try {
        const auto asset = assets::read_runtime_asset(input);
        if (asset.header.type != static_cast<std::uint16_t>(assets::AssetType::UiIconAtlas)) {
            return fail(error, "runtime asset is not a UI icon atlas");
        }
        return decode_ui_icon_atlas_payload(asset.payload, atlas, error);
    } catch (const std::exception& exception) {
        return fail(error, exception.what());
    }
}

struct UiIconSystem::Impl {
    mutable std::mutex mutex;
    std::shared_ptr<const UiIconAtlas> atlas = std::make_shared<UiIconAtlas>(make_builtin_fallback());
#if defined(METROPLEX_DEBUG_BUILD)
    mutable std::unordered_set<std::uint16_t> logged_missing;
#endif
};

UiIconSystem& UiIconSystem::instance() {
    static UiIconSystem system;
    return system;
}

UiIconSystem::UiIconSystem() : impl_(std::make_unique<Impl>()) {
    std::string error;
    if (!load_default(&error)) {
        core::log_format(core::LogLevel::Warning, "UI icon atlas unavailable; using built-in neutral fallback: {}", error);
    }
}

UiIconSystem::~UiIconSystem() = default;

std::shared_ptr<const UiIconAtlas> UiIconSystem::atlas() const {
    std::scoped_lock lock(impl_->mutex);
    return impl_->atlas;
}

UiIconAtlasEntry UiIconSystem::resolve(UiIcon icon, float requested_pixels) const noexcept {
    if (icon == UiIcon::None) return {};
    try {
        auto current = atlas();
        const bool valid_request = is_valid_ui_icon(icon);
        const UiIcon requested = valid_request ? icon : UiIcon::Missing;
        auto find_best = [&](UiIcon candidate) -> const UiIconAtlasEntry* {
            const UiIconAtlasEntry* smallest_larger = nullptr;
            const UiIconAtlasEntry* largest = nullptr;
            const float wanted = std::isfinite(requested_pixels) && requested_pixels > 0.0F ? requested_pixels : 24.0F;
            for (const auto& entry : current->entries) {
                if (entry.icon != candidate) continue;
                const float size = static_cast<float>(std::max(entry.pixel_width, entry.pixel_height));
                if (largest == nullptr || size > static_cast<float>(std::max(largest->pixel_width, largest->pixel_height))) largest = &entry;
                if (size >= wanted && (smallest_larger == nullptr ||
                    size < static_cast<float>(std::max(smallest_larger->pixel_width, smallest_larger->pixel_height)))) {
                    smallest_larger = &entry;
                }
            }
            return smallest_larger != nullptr ? smallest_larger : largest;
        };
        const auto* found = find_best(requested);
#if defined(METROPLEX_DEBUG_BUILD)
        const bool missing = found == nullptr || !valid_request;
#endif
        if (found == nullptr) found = find_best(UiIcon::Missing);
#if defined(METROPLEX_DEBUG_BUILD)
        if ((missing || requested != icon) && icon != UiIcon::Missing) {
            const auto raw = static_cast<std::uint16_t>(icon);
            bool should_log = false;
            {
                std::scoped_lock lock(impl_->mutex);
                should_log = impl_->logged_missing.insert(raw).second;
            }
            if (should_log) core::log_format(core::LogLevel::Warning, "Missing UiIcon: {} ({})", ui_icon_name(icon), raw);
        }
#endif
        return found != nullptr ? *found : UiIconAtlasEntry{};
    } catch (...) {
        return {};
    }
}

bool UiIconSystem::load(const std::filesystem::path& input, std::string* error) {
    UiIconAtlas loaded{};
    if (!read_ui_icon_atlas(input, loaded, error)) return false;
    auto replacement = std::make_shared<UiIconAtlas>(std::move(loaded));
    {
        std::scoped_lock lock(impl_->mutex);
        impl_->atlas = std::move(replacement);
#if defined(METROPLEX_DEBUG_BUILD)
        impl_->logged_missing.clear();
#endif
    }
    return true;
}

bool UiIconSystem::load_default(std::string* error) {
    try {
        return load(shipping::RuntimePaths::from_process().asset_root / ui_icon_runtime_asset, error);
    } catch (const std::exception& exception) {
        return fail(error, exception.what());
    }
}

} // namespace metroplex::ui
