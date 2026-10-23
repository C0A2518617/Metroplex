#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <span>
#include <stdexcept>

namespace metroplex::graphics {
// Keep 0xffff out of the narrow representation (also safe for strip-cut APIs).
// Only the storage changes: vertex numbering and triangle order stay exact.
[[nodiscard]] inline std::size_t index_storage_stride(
    std::span<const std::uint32_t> indices, bool compact = true) noexcept {
    return compact && std::all_of(indices.begin(), indices.end(),
        [](auto index) { return index < 0xffffU; }) ? 2U : 4U;
}

inline void write_index_storage(std::span<std::byte> destination,
    std::span<const std::uint32_t> indices, std::size_t stride) {
    if ((stride != 2U && stride != 4U) ||
        indices.size() > std::numeric_limits<std::size_t>::max() / stride ||
        destination.size() != indices.size() * stride)
        throw std::invalid_argument("invalid index storage extent");
    if (stride == 4U) {
        if (!indices.empty()) std::memcpy(destination.data(), indices.data(), destination.size());
        return;
    }
    if (index_storage_stride(indices) != 2U)
        throw std::invalid_argument("index does not fit lossless 16-bit storage");
    for (std::size_t i = 0; i < indices.size(); ++i) {
        const auto value = static_cast<std::uint16_t>(indices[i]);
        std::memcpy(destination.data() + i * stride, &value, sizeof(value));
    }
}
} // namespace metroplex::graphics
