#include "engine/world/chunk_coords.h"

namespace metroplex::world {

std::size_t ChunkCoordHash::operator()(ChunkCoord value) const noexcept {
    const auto x = static_cast<std::uint64_t>(static_cast<std::uint32_t>(value.x));
    const auto y = static_cast<std::uint64_t>(static_cast<std::uint32_t>(value.y));
    return static_cast<std::size_t>((x << 32U) ^ y ^ (x * 0x9E3779B97F4A7C15ULL));
}

} // namespace metroplex::world
