#pragma once
// Presentation-only decay band shared by the authored mesh path (D) and the
// crevice-grass/lot weeds (E). See engine/assets/procgen/procgen_contract.h.

#include "engine/building/parcel_building.h"

#include <cstdint>

namespace metroplex::graphics {

[[nodiscard]] inline std::uint8_t building_condition_band(
    const building::BuildingEntity& building) noexcept {
    using L = building::BuildingLifecycleState;
    if (building.lifecycle == L::Abandoned) return building.condition < 0.08 ? 3U : 2U;
    if (building.lifecycle == L::Declining || building.condition < 0.55) return 1U;
    return 0U;
}

// Stable 0..255 weathering age seed for one building (independent of the band).
[[nodiscard]] inline std::uint8_t building_weathering_seed(
    const building::BuildingEntity& building) noexcept {
    std::uint64_t value = building.variation_seed ^ 0x9e3779b97f4a7c15ULL;
    value ^= value >> 33U; value *= 0xff51afd7ed558ccdULL; value ^= value >> 33U;
    return static_cast<std::uint8_t>(value & 0xffU);
}

} // namespace metroplex::graphics
