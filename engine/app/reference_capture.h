#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

namespace metroplex::app {
struct ReferenceCaptureResolution {
    std::uint32_t width;
    std::uint32_t height;
};

// Explicitly supported photo sizes keep composition at 16:9 and bound memory.
// This does not read or mutate normal player/desktop settings.
inline std::optional<ReferenceCaptureResolution> reference_capture_resolution(
    std::wstring_view value, bool reference_capture) noexcept {
    if (!reference_capture) return std::nullopt;
    if (value == L"1920x1080") return ReferenceCaptureResolution{1920U,1080U};
    if (value == L"2560x1440") return ReferenceCaptureResolution{2560U,1440U};
    return std::nullopt;
}
} // namespace metroplex::app
