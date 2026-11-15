#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace metroplex::assets {

// GPU pool numbers are one based; zero remains the immutable legacy array.
// BaseColor/Emissive x 512/1024/2048 x BC7/RGBA8. Normal/ORM need linear pools
// when their shader support is added and must not enter these sRGB pools.
struct TexturePoolFormat {
    std::uint32_t dimension = 512;
    bool compressed = true;
    bool emissive = false;
};
inline constexpr std::uint32_t texture_pool_count = 12;
inline constexpr std::uint32_t legacy_texture_count = 176;
inline constexpr std::uint32_t missing_texture_pool = ~std::uint32_t{};

constexpr TexturePoolFormat texture_pool_format(std::uint32_t pool) noexcept {
    return {pool >= 8U ? 2048U : (pool & 2U) != 0U ? 1024U : 512U,
        (pool & 1U) == 0U, pool >= 8U ? (pool & 2U) != 0U : (pool & 4U) != 0U};
}
constexpr std::uint32_t texture_pool_index(std::uint32_t dimension,
    bool compressed, bool emissive) noexcept {
    if (dimension == 2048U) return 8U | (emissive ? 2U : 0U) | (compressed ? 0U : 1U);
    return (emissive ? 4U : 0U) | (dimension > 512U ? 2U : 0U) |
        (compressed ? 0U : 1U);
}
constexpr std::uint64_t texture_mip_bytes(std::uint32_t dimension,
    bool compressed) noexcept {
    std::uint64_t bytes = 0;
    for (;;) {
        bytes += compressed ? std::uint64_t(std::max(1U, (dimension + 3U) / 4U)) *
            std::max(1U, (dimension + 3U) / 4U) * 16U :
            std::uint64_t(dimension) * dimension * 4U;
        if (dimension <= 1U) return bytes;
        dimension /= 2U;
    }
}

struct TexturePoolReference {
    std::uint32_t id = 0;
    std::uint32_t pool = missing_texture_pool;
    std::uint32_t slice = 0;
    std::uint32_t resident = 0;
};
static_assert(sizeof(TexturePoolReference) == 16);

// CPU planning only. Callers plan on a copy and publish it only after all GPU
// allocation/upload commands have been recorded. The renderer's frame fence
// retains replaced resources; the resident budget does not count retired ones.
class TexturePoolCache {
public:
    struct Slot { std::uint32_t id = 0; std::uint64_t last_used = 0; };
    struct Reservation {
        std::uint32_t pool = 0, slice = 0, evicted_id = 0;
        bool upload = false;
    };
    explicit TexturePoolCache(std::uint64_t budget = 128ULL * 1024 * 1024)
        : budget_(budget) {}

    void begin_frame(std::span<const std::uint32_t> required) {
        ++serial_;
        required_.clear();
        required_.insert(required.begin(), required.end());
        for (const auto id : required) if (const auto it = locations_.find(id);
            it != locations_.end()) pools_[it->second.first][it->second.second].last_used = serial_;
    }
    std::optional<Reservation> acquire(std::uint32_t id, std::uint32_t pool, bool allow_growth = true) {
        if (!id || pool >= texture_pool_count) return {};
        if (const auto it = locations_.find(id); it != locations_.end()) {
            if (it->second.first != pool) return {}; // immutable source format
            pools_[pool][it->second.second].last_used = serial_;
            return Reservation{pool, it->second.second, 0, false};
        }
        auto& slots = pools_[pool];
        std::size_t target = slots.size();
        for (std::size_t i = 0; i < slots.size(); ++i) if (!slots[i].id) { target = i; break; }
        if (target == slots.size()) {
            const auto old_size = slots.size();
            const auto desired = std::min<std::size_t>(2048, std::max<std::size_t>(1, old_size * 2));
            const auto format = texture_pool_format(pool);
            const auto extra = (desired - old_size) * texture_mip_bytes(format.dimension, format.compressed);
            // An unrelated pool may be discarded only when no current mesh
            // requests any of it. Required materials never evict one another.
            if (allow_growth && desired > old_size && allocated_bytes() + extra > budget_)
                release_unused_pools(pool, extra);
            if (allow_growth && desired > old_size && allocated_bytes() + extra <= budget_) {
                slots.resize(desired);
                target = old_size;
            } else {
                std::uint64_t oldest = std::numeric_limits<std::uint64_t>::max();
                for (std::size_t i = 0; i < slots.size(); ++i)
                    if (!required_.contains(slots[i].id) && slots[i].last_used < oldest) {
                        oldest = slots[i].last_used; target = i;
                    }
                if (target == slots.size()) return {};
            }
        }
        const auto previous = slots[target].id;
        if (previous) { locations_.erase(previous); ++evictions_; }
        slots[target] = {id, serial_};
        locations_[id] = {pool, static_cast<std::uint32_t>(target)};
        ++reference_generation_;
        return Reservation{pool, static_cast<std::uint32_t>(target), previous, true};
    }
    TexturePoolReference reference(std::uint32_t id) const noexcept {
        if (const auto it = locations_.find(id); it != locations_.end())
            return {id, it->second.first + 1U, it->second.second, 1U};
        return {id, missing_texture_pool, 0, 0};
    }
    std::uint32_t capacity(std::uint32_t pool) const noexcept {
        return pool < texture_pool_count ? static_cast<std::uint32_t>(pools_[pool].size()) : 0;
    }
    std::uint64_t allocated_bytes() const noexcept {
        std::uint64_t bytes = 0;
        for (std::uint32_t i = 0; i < texture_pool_count; ++i) {
            const auto format = texture_pool_format(i);
            bytes += pools_[i].size() * texture_mip_bytes(format.dimension, format.compressed);
        }
        return bytes;
    }
    std::size_t resident_count() const noexcept { return locations_.size(); }
    std::uint64_t budget() const noexcept { return budget_; }
    std::uint64_t evictions() const noexcept { return evictions_; }
    // Changes only when an ID's published GPU reference can change.
    std::uint64_t reference_generation() const noexcept { return reference_generation_; }

private:
    void release_unused_pools(std::uint32_t keep, std::uint64_t extra) {
        for (std::uint32_t i = 0; i < texture_pool_count && allocated_bytes() + extra > budget_; ++i) {
            if (i == keep || pools_[i].empty()) continue;
            std::size_t retained = 0;
            for (std::size_t slot = 0; slot < pools_[i].size(); ++slot)
                if (pools_[i][slot].id && required_.contains(pools_[i][slot].id)) retained = slot + 1;
            // Shrink a free tail without moving any protected physical slice.
            // This also lets a pinned legacy fallback coexist with a newly
            // requested format after a larger same-format working set leaves.
            std::size_t capacity = retained ? 1 : 0;
            while (capacity < retained) capacity *= 2;
            for (std::size_t slot = capacity; slot < pools_[i].size(); ++slot)
                if (pools_[i][slot].id) { locations_.erase(pools_[i][slot].id); ++evictions_; ++reference_generation_; }
            pools_[i].resize(capacity);
        }
    }
    std::uint64_t budget_ = 0, serial_ = 0, evictions_ = 0, reference_generation_ = 0;
    std::array<std::vector<Slot>, texture_pool_count> pools_;
    std::unordered_map<std::uint32_t, std::pair<std::uint32_t, std::uint32_t>> locations_;
    std::unordered_set<std::uint32_t> required_;
};

} // namespace metroplex::assets
