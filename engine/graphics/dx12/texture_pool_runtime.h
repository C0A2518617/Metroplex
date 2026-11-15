#pragma once

#include "engine/assets/texture_pool_cache.h"
#include "engine/assets/material_runtime.h"
#include <d3d12.h>
#include <wrl/client.h>
#include <array>
#include <filesystem>
#include <future>
#include <limits>
#include <span>
#include <vector>

namespace metroplex::graphics::dx12 {

class TexturePoolRuntime {
    friend struct TexturePoolRuntimeTestAccess;
public:
    template<class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    static constexpr std::uint32_t descriptor_count = 1 + assets::texture_pool_count;
    static constexpr std::uint32_t frames = 2;
    struct Source {
        assets::TextureDefinition texture;
        std::uint32_t ordinal = 0, dimension = 512;
        int pool = -1;
        bool failed = false;
    };
    struct Metrics {
        std::uint64_t allocated_bytes = 0, retired_bytes = 0, upload_bytes = 0, staging_bytes = 0;
        std::uint64_t budget_bytes = 0, evictions = 0, fallback_count = 0;
        std::uint32_t resident = 0, requested = 0, pending = 0, failed = 0;
    };
    TexturePoolRuntime(ID3D12Device* device, const std::filesystem::path& root,
        const assets::TextureRegistry& registry, std::span<const std::uint32_t> legacy_redirects,
        std::uint64_t pool_budget);
    // Called after the selected frame slot's fence, with its command list open.
    // Queued uploads, table changes and descriptor copies belong to that frame.
    void stage(ID3D12Device* device, ID3D12GraphicsCommandList* commands,
        std::uint32_t frame, std::span<const std::uint32_t> requested, bool requests_changed = true);
    void write_descriptors(ID3D12Device* device, ID3D12DescriptorHeap* heap,
        std::uint32_t first, std::uint32_t frame, bool write_pool_views = true);
    bool write_legacy_alias(ID3D12Device* device, ID3D12DescriptorHeap* heap,
        std::uint32_t descriptor, std::uint32_t id);
    bool redirects_legacy() const noexcept { return !legacy_redirects_.empty(); }
    std::uint64_t pool_resource_generation() const noexcept { return pool_resource_generation_; }
    assets::TexturePoolReference reference(std::uint32_t id) const { return cache_.reference(id); }
    const Metrics& metrics() const noexcept { return metrics_; }

private:
    struct Image { std::uint32_t id = 0, pool = 0, slice = 0; std::vector<std::vector<std::byte>> mips; };
    struct Retained { Ptr<ID3D12Resource> resource; std::uint64_t bytes = 0; bool upload = false; };
    struct Pool { Ptr<ID3D12Resource> resource; std::uint32_t capacity = 0; std::uint64_t bytes = 0; };
    bool load(Source& source, Image& image);
    void update_table(std::uint32_t frame);
    std::filesystem::path root_;
    std::vector<Source> sources_;
    std::vector<std::uint32_t> legacy_redirects_;
    assets::TexturePoolCache cache_;
    std::array<Pool, assets::texture_pool_count> pools_;
    std::uint64_t pool_resource_generation_ = 0;
    std::array<Ptr<ID3D12Resource>, frames> tables_;
    std::array<std::vector<Retained>, frames> retained_;
    std::vector<assets::TexturePoolReference> references_;
    std::uint64_t reference_snapshot_generation_ = std::numeric_limits<std::uint64_t>::max();
    std::array<std::uint64_t, frames> table_generations_ = [] {
        std::array<std::uint64_t, frames> values{};
        values.fill(std::numeric_limits<std::uint64_t>::max());
        return values;
    }();
    Metrics metrics_{};
    struct Loaded { Source source; Image image; bool success = false; };
    struct Pending { std::uint32_t id = 0; std::future<Loaded> result; };
    // Destroy futures before source paths/device state. At most two decodes run;
    // render never waits for their disk I/O, WIC work or mip construction.
    std::vector<Pending> pending_;
    std::vector<Loaded> decoded_;
    std::vector<std::uint32_t> last_required_;
    std::unordered_set<std::uint32_t> allocation_blocked_;
    std::uint64_t allocation_blocked_evictions_ = 0;
    bool all_resident_cached_ = false;
    std::uint64_t resident_check_generation_ = std::numeric_limits<std::uint64_t>::max();
    std::uint64_t resident_check_evictions_ = std::numeric_limits<std::uint64_t>::max();
    std::uint32_t cached_requested_count_ = 0;
    std::uint32_t cached_failed_count_ = 0;
    std::uint32_t fast_path_ticks_ = 0;
};

} // namespace metroplex::graphics::dx12
