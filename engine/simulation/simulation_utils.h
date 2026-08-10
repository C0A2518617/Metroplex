#pragma once

#include <cstdint>

namespace metroplex::simulation {

enum class SimulationLod : std::uint8_t { Hot, Warm, Cold };

constexpr std::uint32_t update_divisor(SimulationLod lod) noexcept {
    switch (lod) {
    case SimulationLod::Hot: return 1;
    case SimulationLod::Warm: return 4;
    case SimulationLod::Cold: return 16;
    }
    return 1;
}

constexpr bool should_update(std::uint64_t tick, SimulationLod lod) noexcept {
    return tick % update_divisor(lod) == 0;
}

} // namespace metroplex::simulation
