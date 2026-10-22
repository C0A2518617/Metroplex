#pragma once
#include <cstdint>

namespace metroplex::graphics {
// Positive allowlist from the actual P19 style0 car mesh; no arbitrary material
// can enter a static-bounds certificate merely by carrying the vehicle flag.
// In basic.hlsl these tags reach only rigid compact pose, not SMKE/FIRE/WIRE,
// vegetation or authored-building displacement. New producers fail closed.
[[nodiscard]] inline constexpr bool vehicle_order_stock_vertex_supported(
    std::uint32_t traffic, std::uint32_t flags, std::uint32_t material) noexcept {
    if ((traffic != 50U && traffic != 52U) || material != 0xc0170002U)
        return false;
    switch (flags & ~7U) {
    case 0x8900U: case 0x8d00U: case 0x9100U:
    case 0x9500U: case 0xa900U: case 0xc500U:
        return true; // low3 bits carry the existing road-lighting profile
    default:
        return false;
    }
}
} // namespace metroplex::graphics
