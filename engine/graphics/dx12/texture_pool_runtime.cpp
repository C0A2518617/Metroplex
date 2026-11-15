#include "engine/graphics/dx12/texture_pool_runtime.h"
#include "engine/assets/bc7_image.h"
#include "engine/graphics/color_space.h"
#include "engine/core/log.h"
#include <wincodec.h>
#include <algorithm>
#include <bit>
#include <chrono>
#include <cstring>
#include <stdexcept>
#include <string>

namespace metroplex::graphics::dx12 {
namespace {
void checked(HRESULT result, const char* operation) {
    if (FAILED(result)) throw std::runtime_error(operation);
}
D3D12_RESOURCE_DESC texture_description(std::uint32_t pool, std::uint32_t capacity) {
    const auto format = assets::texture_pool_format(pool);
    D3D12_RESOURCE_DESC result{};
    result.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    result.Width = result.Height = format.dimension;
    result.DepthOrArraySize = static_cast<UINT16>(capacity);
    result.MipLevels = static_cast<UINT16>(std::bit_width(format.dimension));
    result.Format = format.compressed ? DXGI_FORMAT_BC7_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    result.SampleDesc.Count = 1;
    return result;
}
TexturePoolRuntime::Ptr<ID3D12Resource> upload_buffer(ID3D12Device* device, std::uint64_t bytes) {
    D3D12_HEAP_PROPERTIES heap{}; heap.Type = D3D12_HEAP_TYPE_UPLOAD;
    D3D12_RESOURCE_DESC description{};
    description.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    description.Width = bytes; description.Height = 1; description.DepthOrArraySize = 1;
    description.MipLevels = 1; description.SampleDesc.Count = 1;
    description.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    TexturePoolRuntime::Ptr<ID3D12Resource> result;
    checked(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &description,
        D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&result)), "texture pool upload allocation");
    return result;
}
void transition(ID3D12GraphicsCommandList* commands, ID3D12Resource* resource,
    D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, before, after};
    commands->ResourceBarrier(1, &barrier);
}
}

TexturePoolRuntime::TexturePoolRuntime(ID3D12Device* device, const std::filesystem::path& root,
    const assets::TextureRegistry& registry, std::span<const std::uint32_t> legacy_redirects,
    std::uint64_t pool_budget) : root_(root), legacy_redirects_(legacy_redirects.begin(), legacy_redirects.end()),
        cache_(pool_budget) {
    std::uint32_t ordinal = 0;
    for (const auto& texture : registry.definitions()) {
        if (texture.id == assets::fallback_texture_id) continue;
        if (texture.id > UINT32_MAX) {
            core::log(core::LogLevel::Warning, "authored texture ID exceeds the GPU's uint32 ID: " + texture.name);
            ++ordinal; continue;
        }
        Source source{texture, ordinal++};
        source.dimension = texture.resident_dimension;
        sources_.push_back(std::move(source));
    }
    std::sort(sources_.begin(), sources_.end(), [](const auto& a, const auto& b) { return a.texture.id < b.texture.id; });
    // Fixed prefix preserves the built-in shader's historical material meaning.
    // Sparse/new IDs live in the sorted tail and never renumber that prefix.
    for (std::uint32_t id = 1; id <= assets::legacy_texture_count; ++id)
        references_.push_back({id, 0, id - 1, 1});
    for (const auto& source : sources_) if (source.texture.id > assets::legacy_texture_count)
        references_.push_back({static_cast<std::uint32_t>(source.texture.id), assets::missing_texture_pool, 0, 0});
    for (auto& table : tables_) table = upload_buffer(device, references_.size() * sizeof(assets::TexturePoolReference));
    for (std::uint32_t frame = 0; frame < frames; ++frame) update_table(frame);
    metrics_.budget_bytes = pool_budget;
}

bool TexturePoolRuntime::load(Source& source, Image& image) {
    const auto id = static_cast<std::uint32_t>(source.texture.id);
    image.id = id;
    const auto levels = std::bit_width(source.dimension);
    std::string diagnostic;
    const auto compressed = root_ / "textures/bc7/buildings" / (std::to_string(source.ordinal) + ".dds");
    if (source.pool < 0 || assets::texture_pool_format(static_cast<std::uint32_t>(source.pool)).compressed) {
        if (assets::load_bc7_image(compressed, source.dimension, source.dimension, levels, image.mips, &diagnostic)) {
            source.pool = static_cast<int>(assets::texture_pool_index(source.dimension, true,
                source.texture.usage == assets::TextureUsage::Emissive));
            image.pool = static_cast<std::uint32_t>(source.pool);
            return true;
        }
        // A corrupt or absent sidecar affects this source only. Original artwork
        // stays available for an independent RGBA pool; other slices stay BC7.
        source.pool = static_cast<int>(assets::texture_pool_index(source.dimension, false,
            source.texture.usage == assets::TextureUsage::Emissive));
        core::log(core::LogLevel::Warning, "local texture RGBA fallback id=" + std::to_string(id) + ": " + diagnostic);
    }
    image.pool = static_cast<std::uint32_t>(source.pool);
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    struct ComScope { bool owned; ~ComScope() { if (owned) CoUninitialize(); } } scope{SUCCEEDED(com)};
    Ptr<IWICImagingFactory> factory;
    Ptr<IWICBitmapDecoder> decoder;
    Ptr<IWICBitmapFrameDecode> frame;
    Ptr<IWICBitmapScaler> scaler;
    Ptr<IWICFormatConverter> converter;
    bool good = SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&factory))) &&
        SUCCEEDED(factory->CreateDecoderFromFilename(source.texture.source_path.c_str(), nullptr,
            GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder)) &&
        SUCCEEDED(decoder->GetFrame(0, &frame)) && SUCCEEDED(factory->CreateBitmapScaler(&scaler)) &&
        SUCCEEDED(scaler->Initialize(frame.Get(), source.dimension, source.dimension, WICBitmapInterpolationModeFant)) &&
        SUCCEEDED(factory->CreateFormatConverter(&converter)) &&
        SUCCEEDED(converter->Initialize(scaler.Get(), GUID_WICPixelFormat32bppRGBA,
            WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom));
    if (!good) { source.failed = true; return false; }
    image.mips.clear();
    image.mips.emplace_back(std::size_t(source.dimension) * source.dimension * 4);
    if (FAILED(converter->CopyPixels(nullptr, source.dimension * 4, static_cast<UINT>(image.mips[0].size()),
        reinterpret_cast<BYTE*>(image.mips[0].data())))) { source.failed = true; return false; }
    auto width = source.dimension;
    while (width > 1) {
        const auto next = width / 2;
        std::vector<std::byte> mip(std::size_t(next) * next * 4);
        for (std::uint32_t y = 0; y < next; ++y) for (std::uint32_t x = 0; x < next; ++x)
            for (std::uint32_t channel = 0; channel < 4; ++channel) {
                std::array<unsigned, 4> samples{};
                for (std::uint32_t dy = 0; dy < 2; ++dy) for (std::uint32_t dx = 0; dx < 2; ++dx)
                    samples[dy * 2 + dx] = std::to_integer<unsigned>(image.mips.back()[
                        (std::size_t(y * 2 + dy) * width + x * 2 + dx) * 4 + channel]);
                mip[(std::size_t(y) * next + x) * 4 + channel] =
                    std::byte{colour_mip_average(samples, channel == 3)};
            }
        image.mips.push_back(std::move(mip)); width = next;
    }
    if (id == 56U && image.mips.back().size() == 4U) {
        const auto terminal = alpha_weighted_terminal_mip(image.mips.front());
        for (std::size_t channel = 0; channel < 4; ++channel)
            image.mips.back()[channel] = std::byte{terminal[channel]};
    }
    return true;
}

void TexturePoolRuntime::update_table(std::uint32_t frame) {
    const auto generation = cache_.reference_generation();
    if (table_generations_[frame] == generation) return;
    if (reference_snapshot_generation_ != generation) {
        for (auto& reference : references_) {
            if (reference.id <= assets::legacy_texture_count &&
                std::find(legacy_redirects_.begin(), legacy_redirects_.end(), reference.id) == legacy_redirects_.end())
                reference = {reference.id, 0, reference.id - 1U, 1};
            else reference = cache_.reference(reference.id);
        }
        reference_snapshot_generation_ = generation;
    }
    void* mapped = nullptr;
    const D3D12_RANGE no_read{};
    checked(tables_[frame]->Map(0, &no_read, &mapped), "texture reference table map");
    std::memcpy(mapped, references_.data(), references_.size() * sizeof(assets::TexturePoolReference));
    tables_[frame]->Unmap(0, nullptr);
    table_generations_[frame] = generation;
}

void TexturePoolRuntime::stage(ID3D12Device* device, ID3D12GraphicsCommandList* commands,
    std::uint32_t frame, std::span<const std::uint32_t> requested, bool requests_changed) {
    if (frame >= frames) throw std::runtime_error("texture pool frame slot out of bounds");
    retained_[frame].clear(); // the caller has waited for this frame's fence
    bool working_set_changed = false;
    if (requests_changed) {
        std::vector<std::uint32_t> required(legacy_redirects_);
        required.insert(required.end(), requested.begin(), requested.end());
        std::erase_if(required, [&](std::uint32_t id) {
            return id <= assets::legacy_texture_count &&
                std::find(legacy_redirects_.begin(), legacy_redirects_.end(), id) == legacy_redirects_.end();
        });
        std::sort(required.begin(), required.end());
        required.erase(std::unique(required.begin(), required.end()), required.end());
        working_set_changed = required != last_required_;
        if (working_set_changed) last_required_ = std::move(required);
    }
    const auto& required = last_required_;
    if (working_set_changed || allocation_blocked_evictions_ != cache_.evictions()) {
        allocation_blocked_.clear();
        allocation_blocked_evictions_ = cache_.evictions();
    }
    // A completely resident working set with no outstanding decode cannot
    // change the mapping. Keep its LRU timestamps and frame-fence retirement,
    // but avoid cloning the resident cache and running allocation planning.
    // Pending or decoded work always takes the normal publication path.
    if (requests_changed) all_resident_cached_ = false;
    const std::uint64_t ref_gen = cache_.reference_generation();
    const bool fast_resident = all_resident_cached_ && resident_check_generation_ == ref_gen &&
        resident_check_evictions_ == cache_.evictions() &&
        cached_requested_count_ == static_cast<std::uint32_t>(required.size());
    if (pending_.empty() && decoded_.empty() && (fast_resident ||
        std::all_of(required.begin(), required.end(), [&](std::uint32_t id) {
            if (cache_.reference(id).resident != 0U) return true;
            if (allocation_blocked_.contains(id)) return true;
            const auto it = std::lower_bound(sources_.begin(), sources_.end(), id,
                [](const Source& source, std::uint32_t key) { return source.texture.id < key; });
            return it == sources_.end() || it->texture.id != id || it->failed;
        }))) {
        if (!fast_resident || (fast_path_ticks_ & 63U) == 0U)
            cache_.begin_frame(required);
        ++fast_path_ticks_;
        update_table(frame);
        metrics_.retired_bytes = 0; metrics_.staging_bytes = 0;
        for (const auto& retained : retained_) for (const auto& item : retained)
            (item.upload ? metrics_.staging_bytes : metrics_.retired_bytes) += item.bytes;
        metrics_.resident = static_cast<std::uint32_t>(cache_.resident_count());
        metrics_.requested = static_cast<std::uint32_t>(required.size());
        metrics_.pending = 0;
        if (!fast_resident) {
            std::uint32_t failed = 0;
            for (const auto& source : sources_) if (source.failed) ++failed;
            std::uint32_t missing_failed = 0;
            for (const auto id : required) {
                if (cache_.reference(id).resident) continue;
                const auto source = std::lower_bound(sources_.begin(), sources_.end(), id,
                    [](const Source& value, std::uint32_t key) { return value.texture.id < key; });
                if (source == sources_.end() || source->texture.id != id) ++missing_failed;
            }
            cached_failed_count_ = failed + missing_failed;
            cached_requested_count_ = metrics_.requested;
            resident_check_generation_ = cache_.reference_generation();
            resident_check_evictions_ = cache_.evictions();
            all_resident_cached_ = true;
        }
        metrics_.failed = cached_failed_count_;
        metrics_.evictions = cache_.evictions(); metrics_.upload_bytes = 0;
        return;
    }
    all_resident_cached_ = false;
    auto planned = cache_;
    planned.begin_frame(required);
    for (auto it = pending_.begin(); it != pending_.end();) {
        if (it->result.wait_for(std::chrono::seconds(0)) != std::future_status::ready) { ++it; continue; }
        Loaded loaded = it->result.get();
        const auto source = std::lower_bound(sources_.begin(), sources_.end(), it->id,
            [](const Source& value, std::uint32_t key) { return value.texture.id < key; });
        if (source != sources_.end() && source->texture.id == it->id) {
            if (source->pool < 0 && loaded.source.pool >= 0 &&
                !assets::texture_pool_format(static_cast<std::uint32_t>(loaded.source.pool)).compressed)
                ++metrics_.fallback_count;
            *source = loaded.source;
        }
        if (loaded.success && std::binary_search(required.begin(), required.end(), it->id))
            decoded_.push_back(std::move(loaded));
        it = pending_.erase(it);
    }
    std::erase_if(decoded_, [&](const Loaded& loaded) {
        return !std::binary_search(required.begin(), required.end(), loaded.image.id);
    });
    const auto fits_allocation_budget = [&](const assets::TexturePoolCache& candidate) {
        std::uint64_t bytes = 0;
        for (std::uint32_t p = 0; p < assets::texture_pool_count; ++p) {
            const auto capacity = candidate.capacity(p);
            if (!capacity) continue;
            if (capacity == pools_[p].capacity) bytes += pools_[p].bytes;
            else {
                const auto desc = texture_description(p, capacity);
                const auto info = device->GetResourceAllocationInfo(0, 1, &desc);
                if (info.SizeInBytes == UINT64_MAX) throw std::runtime_error("invalid texture pool allocation size");
                bytes += info.SizeInBytes;
            }
            if (bytes > cache_.budget()) return false;
        }
        return true;
    };
    std::vector<Image> images;
    std::uint64_t upload_bytes = 0;
    for (const auto id : required) {
        if (planned.reference(id).resident) continue;
        if (allocation_blocked_.contains(id)) continue;
        const auto it = std::lower_bound(sources_.begin(), sources_.end(), id,
            [](const Source& source, std::uint32_t key) { return source.texture.id < key; });
        if (it == sources_.end() || it->texture.id != id || it->failed) continue;
        if (it->texture.usage != assets::TextureUsage::BaseColor && it->texture.usage != assets::TextureUsage::Emissive) {
            it->failed = true; continue; // Never sample linear normal/ORM data as sRGB.
        }
        if (images.size() >= 4 || upload_bytes >= 8ULL * 1024 * 1024) break;
        const auto ready = std::find_if(decoded_.begin(), decoded_.end(),
            [&](const Loaded& loaded) { return loaded.image.id == id; });
        if (ready == decoded_.end()) {
            const bool pending = std::any_of(pending_.begin(), pending_.end(),
                [&](const Pending& item) { return item.id == id; });
            if (!pending && pending_.size() + decoded_.size() < 2) {
                // Preflight only work that can actually start. Waiting futures
                // and a full decode queue never need a copy of the resident map.
                if (it->pool >= 0) {
                    auto candidate = planned;
                    if (!candidate.acquire(id, static_cast<std::uint32_t>(it->pool))) {
                        allocation_blocked_.insert(id);
                        continue;
                    }
                }
                pending_.push_back({id, std::async(std::launch::async, [this, source = *it]() mutable {
                    Loaded loaded; loaded.source = std::move(source);
                    try { loaded.success = load(loaded.source, loaded.image); }
                    catch (const std::exception& error) {
                        loaded.source.failed = true;
                        core::log(core::LogLevel::Warning, std::string("texture decode failed: ") + error.what());
                    }
                    return loaded;
                })});
            }
            continue;
        }
        std::uint64_t image_bytes = 0;
        for (const auto& mip : ready->image.mips) image_bytes += mip.size();
        if (upload_bytes + image_bytes > 8ULL * 1024 * 1024) continue;
        // Use the decoded format: a formerly valid BC7 sidecar may now need
        // its independent RGBA pool. Publish the copy only after GPU staging.
        auto candidate = planned;
        auto reservation = candidate.acquire(id, ready->image.pool);
        bool fits = reservation && fits_allocation_budget(candidate);
        if (reservation && !fits) {
            // Driver alignment may reject growth even when the payload fits.
            // Reusing an unrequested physical slice can still make progress.
            candidate = planned;
            reservation = candidate.acquire(id, ready->image.pool, false);
            fits = reservation && fits_allocation_budget(candidate);
        }
        if (!fits) {
            // Stable requests cannot free a protected slot. Retry when demand
            // or eviction generation changes, and release the preparation slot.
            allocation_blocked_.insert(id);
            decoded_.erase(ready);
            continue;
        }
        Image image = std::move(ready->image);
        decoded_.erase(ready);
        image.slice = reservation->slice;
        for (const auto& mip : image.mips) upload_bytes += mip.size();
        planned = std::move(candidate);
        images.push_back(std::move(image));
    }
    std::uint64_t retired_bytes = 0;
    for (const auto& retained : retained_) for (const auto& item : retained) if (!item.upload) retired_bytes += item.bytes;
    std::array<Pool, assets::texture_pool_count> next = pools_;
    std::uint64_t new_bytes = 0, next_bytes = 0;
    for (std::uint32_t p = 0; p < assets::texture_pool_count; ++p) {
        const auto capacity = planned.capacity(p);
        if (capacity != pools_[p].capacity && capacity) {
            const auto desc = texture_description(p, capacity);
            const auto info = device->GetResourceAllocationInfo(0, 1, &desc);
            if (info.SizeInBytes == UINT64_MAX) throw std::runtime_error("invalid texture pool allocation size");
            new_bytes += info.SizeInBytes; next_bytes += info.SizeInBytes;
        } else if (capacity) next_bytes += pools_[p].bytes;
    }
    std::uint64_t old_bytes = 0;
    for (const auto& pool : pools_) old_bytes += pool.bytes;
    // Resource alignment and deferred destruction are explicitly budgeted too.
    // Retry after old frame slots retire rather than oversubscribe GPU memory.
    if (next_bytes > cache_.budget()) {
        // Allocation alignment can exceed the planner's payload estimate.
        // Do not repeatedly decode the same impossible batch every frame.
        for (const auto& image : images) allocation_blocked_.insert(image.id);
        images.clear(); planned = cache_; upload_bytes = 0;
    } else if (old_bytes + retired_bytes + new_bytes > cache_.budget() * 2) {
        // Retiring a prior frame can unblock this batch without disk I/O.
        for (auto& image : images) {
            const auto source = std::lower_bound(sources_.begin(), sources_.end(), image.id,
                [](const Source& value, std::uint32_t key) { return value.texture.id < key; });
            if (source != sources_.end()) decoded_.push_back({*source, std::move(image), true});
        }
        images.clear(); planned = cache_; upload_bytes = 0;
    }
    if (!images.empty()) {
        // Allocate everything before recording commands or publishing mapping.
        for (std::uint32_t p = 0; p < assets::texture_pool_count; ++p) {
            const auto capacity = planned.capacity(p);
            if (capacity == pools_[p].capacity) continue;
            next[p] = {};
            if (!capacity) continue;
            const auto desc = texture_description(p, capacity);
            D3D12_HEAP_PROPERTIES heap{}; heap.Type = D3D12_HEAP_TYPE_DEFAULT;
            checked(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&next[p].resource)), "texture pool allocation");
            next[p].capacity = capacity;
            next[p].bytes = device->GetResourceAllocationInfo(0, 1, &desc).SizeInBytes;
        }
        struct Upload { Ptr<ID3D12Resource> resource; std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> layouts; };
        std::vector<Upload> uploads;
        for (const auto& image : images) {
            const auto desc = texture_description(image.pool, 1);
            Upload upload;
            upload.layouts.resize(image.mips.size());
            std::vector<UINT> rows(image.mips.size());
            std::vector<UINT64> row_bytes(image.mips.size());
            UINT64 bytes = 0;
            device->GetCopyableFootprints(&desc, 0, static_cast<UINT>(image.mips.size()), 0,
                upload.layouts.data(), rows.data(), row_bytes.data(), &bytes);
            upload.resource = upload_buffer(device, bytes);
            std::byte* mapped = nullptr; const D3D12_RANGE no_read{};
            checked(upload.resource->Map(0, &no_read, reinterpret_cast<void**>(&mapped)), "texture upload map");
            for (std::size_t mip = 0; mip < image.mips.size(); ++mip)
                for (UINT row = 0; row < rows[mip]; ++row)
                    std::memcpy(mapped + upload.layouts[mip].Offset + std::size_t(row) * upload.layouts[mip].Footprint.RowPitch,
                        image.mips[mip].data() + std::size_t(row) * row_bytes[mip], static_cast<std::size_t>(row_bytes[mip]));
            upload.resource->Unmap(0, nullptr);
            uploads.push_back(std::move(upload));
        }
        std::array<bool, assets::texture_pool_count> touched{};
        for (const auto& image : images) touched[image.pool] = true;
        for (std::uint32_t p = 0; p < assets::texture_pool_count; ++p) {
            if (next[p].resource != pools_[p].resource) {
                if (pools_[p].resource && next[p].resource) {
                    transition(commands, pools_[p].resource.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_SOURCE);
                    const auto levels = texture_description(p, 1).MipLevels;
                    for (UINT sub = 0; sub < std::min(pools_[p].capacity, next[p].capacity) * levels; ++sub) {
                        D3D12_TEXTURE_COPY_LOCATION from{}, to{};
                        from.pResource = pools_[p].resource.Get(); from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; from.SubresourceIndex = sub;
                        to.pResource = next[p].resource.Get(); to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; to.SubresourceIndex = sub;
                        commands->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
                    }
                }
                if (pools_[p].resource) retained_[frame].push_back({pools_[p].resource, pools_[p].bytes});
                if (next[p].resource) touched[p] = true;
            } else if (touched[p]) transition(commands, next[p].resource.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
        }
        for (std::size_t i = 0; i < images.size(); ++i) {
            const auto& image = images[i];
            for (UINT mip = 0; mip < image.mips.size(); ++mip) {
                D3D12_TEXTURE_COPY_LOCATION from{}, to{};
                from.pResource = uploads[i].resource.Get(); from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; from.PlacedFootprint = uploads[i].layouts[mip];
                to.pResource = next[image.pool].resource.Get(); to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
                to.SubresourceIndex = image.slice * static_cast<UINT>(image.mips.size()) + mip;
                commands->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
            }
            retained_[frame].push_back({uploads[i].resource, uploads[i].resource->GetDesc().Width, true});
        }
        for (std::uint32_t p = 0; p < assets::texture_pool_count; ++p) if (touched[p])
            transition(commands, next[p].resource.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        for (std::uint32_t p = 0; p < assets::texture_pool_count; ++p) {
            if (pools_[p].resource.Get() == next[p].resource.Get()) continue;
            ++pool_resource_generation_;
            break;
        }
        pools_ = std::move(next);
    }
    cache_ = std::move(planned);
    update_table(frame);
    metrics_.allocated_bytes = 0; metrics_.retired_bytes = 0; metrics_.staging_bytes = 0;
    for (const auto& pool : pools_) metrics_.allocated_bytes += pool.bytes;
    for (const auto& retained : retained_) for (const auto& item : retained)
        (item.upload ? metrics_.staging_bytes : metrics_.retired_bytes) += item.bytes;
    metrics_.resident = static_cast<std::uint32_t>(cache_.resident_count());
    metrics_.requested = static_cast<std::uint32_t>(required.size());
    metrics_.pending = 0; metrics_.failed = 0;
    for (const auto& source : sources_) if (source.failed) ++metrics_.failed;
    for (const auto id : required) if (!cache_.reference(id).resident) {
        const auto source = std::lower_bound(sources_.begin(), sources_.end(), id,
            [](const Source& value, std::uint32_t key) { return value.texture.id < key; });
        if (source == sources_.end() || source->texture.id != id) ++metrics_.failed;
        else if (!source->failed) ++metrics_.pending;
    }
    metrics_.evictions = cache_.evictions(); metrics_.upload_bytes = upload_bytes;
}

void TexturePoolRuntime::write_descriptors(ID3D12Device* device, ID3D12DescriptorHeap* heap,
    std::uint32_t first, std::uint32_t frame, bool write_pool_views) {
    if (!heap || frame >= frames) return;
    const auto stride = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    auto handle = heap->GetCPUDescriptorHandleForHeapStart(); handle.ptr += SIZE_T(first) * stride;
    D3D12_SHADER_RESOURCE_VIEW_DESC table{};
    table.Format = DXGI_FORMAT_UNKNOWN; table.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
    table.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    table.Buffer.NumElements = static_cast<UINT>(references_.size());
    table.Buffer.StructureByteStride = sizeof(assets::TexturePoolReference);
    device->CreateShaderResourceView(tables_[frame].Get(), &table, handle);
    if (!write_pool_views) return;
    for (std::uint32_t p = 0; p < assets::texture_pool_count; ++p) {
        handle.ptr += stride;
        const auto desc = texture_description(p, std::max(1U, pools_[p].capacity));
        D3D12_SHADER_RESOURCE_VIEW_DESC view{};
        view.Format = desc.Format; view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
        view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        view.Texture2DArray.MipLevels = desc.MipLevels; view.Texture2DArray.ArraySize = desc.DepthOrArraySize;
        device->CreateShaderResourceView(pools_[p].resource.Get(), &view, handle);
    }
}

bool TexturePoolRuntime::write_legacy_alias(ID3D12Device* device, ID3D12DescriptorHeap* heap,
    std::uint32_t descriptor, std::uint32_t id) {
    const auto reference = cache_.reference(id);
    if (!heap || !reference.resident || !reference.pool || reference.pool > assets::texture_pool_count) return false;
    const auto& pool = pools_[reference.pool - 1];
    if (!pool.resource) return false;
    auto handle = heap->GetCPUDescriptorHandleForHeapStart();
    handle.ptr += SIZE_T(descriptor) * device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    D3D12_SHADER_RESOURCE_VIEW_DESC view{};
    view.Format = pool.resource->GetDesc().Format;
    view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
    view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    view.Texture2DArray.MipLevels = pool.resource->GetDesc().MipLevels;
    view.Texture2DArray.ArraySize = 1;
    view.Texture2DArray.FirstArraySlice = reference.slice;
    device->CreateShaderResourceView(pool.resource.Get(), &view, handle);
    return true;
}
} // namespace metroplex::graphics::dx12
