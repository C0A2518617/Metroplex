#pragma once

#include <compare>
#include <cstdint>
#include <functional>

namespace metroplex::world {

struct ChunkCoord {
    std::int32_t x{};
    std::int32_t y{};

    auto operator<=>(const ChunkCoord&) const = default;
};

struct ChunkCoordHash {
    std::size_t operator()(ChunkCoord value) const noexcept;
};

} // namespace metroplex::world
