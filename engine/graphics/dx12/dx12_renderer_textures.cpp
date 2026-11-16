#include "engine/graphics/dx12/dx12_renderer.h"
#include "engine/assets/bc7_image.h"
#include "engine/assets/material_runtime.h"
#include "engine/core/log.h"
#include "engine/graphics/dx12/texture_pool_runtime.h"
#include "engine/graphics/dx12/virtual_material_atlas_resources.h"
#include "engine/graphics/forest_impostor.h"
#include "engine/graphics/road_art_contract.h"
#include "engine/shipping/runtime_paths.h"

#include <wincodec.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace metroplex::graphics::dx12 {
using Microsoft::WRL::ComPtr;

void Dx12Renderer::create_building_textures() {
    static_assert(TexturePoolRuntime::frames == frame_count);
    constexpr std::uint32_t width = 512U, height = 512U, mip_levels = 10U;
    constexpr bool use_bc7 = true;
    constexpr auto texture_format = DXGI_FORMAT_BC7_UNORM_SRGB;
    assets::TextureRegistry registry;
    std::string error;
    const auto root = shipping::RuntimePaths::from_process().asset_root;
    const bool manifest_loaded = registry.load_manifest(root / "textures/buildings/textures.manifest", &error);
    std::unordered_map<std::uint32_t, std::uint32_t> ordinals;
    std::uint32_t ordinal = 0, legacy_count = manifest_loaded ? assets::legacy_texture_count : 1U;
    for (const auto& texture : registry.definitions()) {
        if (texture.id == assets::fallback_texture_id) continue;
        if (texture.id <= UINT32_MAX) ordinals.emplace(static_cast<std::uint32_t>(texture.id), ordinal);
        ++ordinal;
        // Private offline-certified bake atlases retain their historical slots.
        if (texture.id >= 177U && texture.id <= 182U &&
            (texture.name.starts_with("certified_lod_") || texture.name.starts_with("probe_")))
            legacy_count = std::max(legacy_count, static_cast<std::uint32_t>(texture.id));
    }
    // Valid mode-6 BC7 neutral blocks stand in for damaged legacy slices until
    // the original image reaches its independent RGBA pool. The array never
    // falls back wholesale, nor grows with the source catalog.
    std::array<std::byte, 16> neutral{};
    const auto bits = [&](unsigned offset, unsigned count, unsigned value) {
        for (unsigned bit = 0; bit < count; ++bit) if ((value >> bit) & 1U)
            neutral[(offset + bit) / 8] |= std::byte(1U << ((offset + bit) % 8));
    };
    bits(6, 1, 1); // mode 6: one subset, RGBA endpoints, four-bit indices
    for (unsigned channel = 0; channel < 4; ++channel) {
        bits(7 + channel * 14, 7, channel == 3 ? 127 : 64);
        bits(14 + channel * 14, 7, channel == 3 ? 127 : 64);
    }
    bits(63, 2, 3);
    const auto fallback = [&] {
        std::vector<std::vector<std::byte>> chain;
        for (unsigned mip = 0; mip < mip_levels; ++mip) {
            const auto dimension = std::max(1U, width >> mip);
            auto& data = chain.emplace_back(std::size_t(std::max(1U, (dimension + 3U) / 4U)) *
                std::max(1U, (dimension + 3U) / 4U) * 16U);
            for (std::size_t offset = 0; offset < data.size(); offset += 16)
                std::copy(neutral.begin(), neutral.end(), data.begin() + offset);
        }
        return chain;
    };
    std::vector<std::vector<std::vector<std::byte>>> images;
    std::vector<std::uint32_t> legacy_redirects;
    for (std::uint32_t slice = 0; slice < legacy_count; ++slice) {
        std::vector<std::vector<std::byte>> image;
        const auto found = ordinals.find(slice + 1U);
        const bool valid = found != ordinals.end() && assets::load_bc7_image(
            root / "textures/bc7/buildings" / (std::to_string(found->second) + ".dds"),
            width, height, mip_levels, image, &error);
        if (!valid) {
            image = fallback();
            if (found != ordinals.end() && slice < assets::legacy_texture_count)
                legacy_redirects.push_back(slice + 1U);
        }
        images.push_back(std::move(image));
    }
    building_texture_slices_ = static_cast<std::uint32_t>(images.size());
    building_texture_bytes_ = 0U;
    for (const auto& image : images) {
        for (const auto& mip : image) building_texture_bytes_ += mip.size();
    }

    D3D12_HEAP_PROPERTIES default_heap{}; default_heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC texture_desc{}; texture_desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; texture_desc.Width = width; texture_desc.Height = height; texture_desc.DepthOrArraySize = static_cast<UINT16>(images.size()); texture_desc.MipLevels = static_cast<UINT16>(mip_levels); texture_desc.Format = texture_format; texture_desc.SampleDesc.Count = 1; texture_desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    throw_if_failed(device_->CreateCommittedResource(&default_heap, D3D12_HEAP_FLAG_NONE, &texture_desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&building_texture_array_)), "CreateCommittedResource(building texture array)");
    const auto subresource_count = static_cast<UINT>(images.size() * mip_levels);
    std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> layouts(subresource_count); std::vector<UINT> row_counts(subresource_count); std::vector<UINT64> row_sizes(subresource_count); UINT64 upload_size = 0;
    device_->GetCopyableFootprints(&texture_desc, 0, subresource_count, 0, layouts.data(), row_counts.data(), row_sizes.data(), &upload_size);
    D3D12_HEAP_PROPERTIES upload_heap{}; upload_heap.Type = D3D12_HEAP_TYPE_UPLOAD; D3D12_RESOURCE_DESC upload_desc{}; upload_desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; upload_desc.Width = upload_size; upload_desc.Height = 1; upload_desc.DepthOrArraySize = 1; upload_desc.MipLevels = 1; upload_desc.SampleDesc.Count = 1; upload_desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> upload; throw_if_failed(device_->CreateCommittedResource(&upload_heap, D3D12_HEAP_FLAG_NONE, &upload_desc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&upload)), "CreateCommittedResource(building texture upload)");
    std::byte* mapped = nullptr; D3D12_RANGE no_read{0, 0}; throw_if_failed(upload->Map(0, &no_read, reinterpret_cast<void**>(&mapped)), "Map(building texture upload)");
    for (std::size_t slice = 0U; slice < images.size(); ++slice) {
        for (std::uint32_t mip = 0U; mip < mip_levels; ++mip) {
            const auto subresource = static_cast<std::size_t>(slice * mip_levels + mip);
            const auto mip_height = std::max(1U, height >> mip);
            for (std::uint32_t row = 0U; row < (use_bc7 ? std::max(1U, (mip_height+3U)/4U) : mip_height); ++row) {
                std::memcpy(
                    mapped + layouts[subresource].Offset +
                        static_cast<std::size_t>(row) * layouts[subresource].Footprint.RowPitch,
                    images[slice][mip].data() +
                        static_cast<std::size_t>(row) * static_cast<std::size_t>(row_sizes[subresource]),
                    static_cast<std::size_t>(row_sizes[subresource]));
            }
        }
    }
    upload->Unmap(0, nullptr);
    throw_if_failed(command_allocators_[0]->Reset(), "Reset texture command allocator"); throw_if_failed(command_list_->Reset(command_allocators_[0].Get(), nullptr), "Reset texture command list");
    for (std::size_t slice = 0U; slice < images.size(); ++slice) {
        for (std::uint32_t mip = 0U; mip < mip_levels; ++mip) {
            const auto subresource = static_cast<UINT>(slice * mip_levels + mip);
            D3D12_TEXTURE_COPY_LOCATION destination{}; destination.pResource = building_texture_array_.Get(); destination.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; destination.SubresourceIndex = subresource; D3D12_TEXTURE_COPY_LOCATION source{}; source.pResource = upload.Get(); source.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; source.PlacedFootprint = layouts[subresource]; command_list_->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);
        }
    }
    D3D12_RESOURCE_BARRIER barrier{}; barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; barrier.Transition.pResource = building_texture_array_.Get(); barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST; barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE; barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES; command_list_->ResourceBarrier(1, &barrier);
    throw_if_failed(command_list_->Close(), "Close texture command list"); ID3D12CommandList* lists[]{command_list_.Get()}; command_queue_->ExecuteCommandLists(1, lists); wait_idle();
    D3D12_DESCRIPTOR_HEAP_DESC heap_desc{}; heap_desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV; heap_desc.NumDescriptors = 9 + TexturePoolRuntime::descriptor_count; heap_desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE; throw_if_failed(device_->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&building_texture_heap_)), "CreateDescriptorHeap(building textures)");
    const auto descriptor_stride = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    auto impostor_destination = building_texture_heap_->GetCPUDescriptorHandleForHeapStart();
    auto impostor_source = road_texture_heap_->GetCPUDescriptorHandleForHeapStart();
    const auto impostor_offset = static_cast<SIZE_T>(8U + TexturePoolRuntime::descriptor_count) * descriptor_stride;
    impostor_destination.ptr += impostor_offset;
    impostor_source.ptr += impostor_offset;
    device_->CopyDescriptorsSimple(1U,impostor_destination,impostor_source,D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{}; srv.Format = texture_format; srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY; srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; srv.Texture2DArray.MipLevels = mip_levels; srv.Texture2DArray.ArraySize = building_texture_slices_; device_->CreateShaderResourceView(building_texture_array_.Get(), &srv, building_texture_heap_->GetCPUDescriptorHandleForHeapStart());
    auto shadow_descriptor = building_texture_heap_->GetCPUDescriptorHandleForHeapStart();
    shadow_descriptor.ptr += device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    D3D12_SHADER_RESOURCE_VIEW_DESC shadow_srv{}; shadow_srv.Format = DXGI_FORMAT_R32_FLOAT;
    shadow_srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY; shadow_srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    shadow_srv.Texture2DArray.MipLevels = 1U; shadow_srv.Texture2DArray.ArraySize = shadow_cascade_count_;
    device_->CreateShaderResourceView(shadow_map_.Get(), &shadow_srv, shadow_descriptor);
    std::uint64_t pool_budget = 256ULL * 1024U * 1024U;
    wchar_t budget_text[32]{};
    if (GetEnvironmentVariableW(L"METROPLEX_TEXTURE_POOL_BUDGET_MB", budget_text, 32) > 0) {
        wchar_t* end = nullptr;
        const auto mb = std::wcstoull(budget_text, &end, 10);
        if (end && *end == 0 && mb >= 1 && mb <= 4096) pool_budget = mb * 1024ULL * 1024ULL;
    }
    texture_pool_runtime_ = std::make_unique<TexturePoolRuntime>(device_.Get(),
        shipping::RuntimePaths::from_process().asset_root, registry, legacy_redirects, pool_budget);
    for (auto* heap : {road_texture_heap_.Get(), building_texture_heap_.Get()}) {
        texture_pool_runtime_->write_descriptors(device_.Get(), heap, 8U, frame_index_);
        write_prop_atlas_fallback(heap);
    }
    write_scene_sampling_descriptors();
    // One road-array slice is exposed independently at t9 in both heaps.
    // Public-space tiles also contain authored building/ground materials, so
    // their sign artwork cannot assume that the interchangeable t0 is roads.
    if (road_texture_array_ && road_texture_slices_ > road_japanese_sign_texture_slice) {
        D3D12_SHADER_RESOURCE_VIEW_DESC sign_atlas{};
        sign_atlas.Format = road_texture_array_->GetDesc().Format;
        sign_atlas.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
        sign_atlas.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        sign_atlas.Texture2DArray.MipLevels = road_texture_array_->GetDesc().MipLevels;
        sign_atlas.Texture2DArray.FirstArraySlice = road_japanese_sign_texture_slice;
        sign_atlas.Texture2DArray.ArraySize = 1U;
        const auto descriptor_step = device_->GetDescriptorHandleIncrementSize(
            D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        for (auto* heap : {road_texture_heap_.Get(), building_texture_heap_.Get()}) {
            if (!heap) continue;
            auto handle = heap->GetCPUDescriptorHandleForHeapStart();
            handle.ptr += static_cast<SIZE_T>(6U) * descriptor_step;
            device_->CreateShaderResourceView(road_texture_array_.Get(), &sign_atlas, handle);
        }
    }
    core::log(core::LogLevel::Info, "pinned legacy BC7 array and bounded material pools initialized");
}

void Dx12Renderer::create_road_textures() {
    terrain_material_cache_policy_.reset();
    if(virtual_atlas_) {
        for(unsigned i=0;i<virtual_atlas_->plan.slots.size();++i)virtual_atlas_->plan.invalidate(i);
        virtual_atlas_->material_key.clear();
        virtual_atlas_->seam_graph.clear();
    }

    const HRESULT com_result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool uninitialize_com = SUCCEEDED(com_result);
    ComPtr<IWICImagingFactory> factory;
    throw_if_failed(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&factory)), "CoCreateInstance(WIC road textures)");
    constexpr std::uint32_t width = 1024U;
    constexpr std::uint32_t height = 1024U;
    constexpr std::uint32_t bytes_per_pixel = 4U;
    constexpr std::uint32_t mip_levels = 11U;
    const auto fallback = [](std::size_t slice) {
        std::vector<std::byte> pixels(static_cast<std::size_t>(width) * height * bytes_per_pixel);
        // Reserved road art stays transparent until explicitly assigned. A
        // missing approved texture must never produce an opaque grey decal.
        if (slice == 17U || slice == 18U || slice == road_japanese_sign_texture_slice || slice == 26U || slice == 27U || slice == 28U) return pixels;
        for (std::uint32_t y = 0U; y < height; ++y) {
            for (std::uint32_t x = 0U; x < width; ++x) {
                const auto hash = (x * 1664525U + y * 1013904223U +
                    static_cast<std::uint32_t>(slice) * 2246822519U) ^ (x * y);
                const auto noise = static_cast<unsigned char>((hash >> 25U) & 0x1fU);
                unsigned char red = 48U, green = 49U, blue = 50U;
                if (slice == 1U) { red = 91U; green = 70U; blue = 47U; }
                if (slice == 2U) { red = 222U; green = 222U; blue = 214U; }
                if (slice == 3U) { red = 174U; green = 174U; blue = 170U; }
                if (slice == 4U) { red = 158U; green = 159U; blue = 156U; }
                if (slice == 5U) { red = 70U; green = 103U; blue = 42U; }
                if (slice == 6U || slice == 7U) { red = 210U; green = 168U; blue = 28U; }
                // Procedural terrain material slices. Their variation is
                // deliberately broad and low contrast: high-frequency random
                // pixels were the source of the former dirty/noisy facades and
                // ground close-ups. Alpha stores perceptual roughness.
                if (slice == 8U) { red = 74U; green = 112U; blue = 48U; }
                if (slice == 9U) { red = 116U; green = 105U; blue = 58U; }
                if (slice == 10U) { red = 105U; green = 77U; blue = 47U; }
                if (slice == 11U) { red = 105U; green = 108U; blue = 104U; }
                if (slice == 12U) { red = 160U; green = 143U; blue = 96U; }
                if (slice == 15U) { red = 90U; green = 65U; blue = 48U; }
                if (slice == 16U) { red = 120U; green = 112U; blue = 104U; }
                const auto offset = (static_cast<std::size_t>(y) * width + x) * bytes_per_pixel;
                const double broad = std::sin(static_cast<double>(x) * 0.031 +
                    static_cast<double>(slice)) * 0.55 +
                    std::cos(static_cast<double>(y) * 0.027 - static_cast<double>(slice)) * 0.45;
                const auto variation = slice >= 8U ?
                    static_cast<int>(std::round(broad * 7.0)) : static_cast<int>(noise) - 15;
                pixels[offset] = std::byte{static_cast<unsigned char>(std::clamp(static_cast<int>(red) + variation, 0, 255))};
                pixels[offset + 1U] = std::byte{static_cast<unsigned char>(std::clamp(static_cast<int>(green) + variation, 0, 255))};
                pixels[offset + 2U] = std::byte{static_cast<unsigned char>(std::clamp(static_cast<int>(blue) + variation, 0, 255))};
                // These synthetic terrain coefficients were authored as linear
                // values. Store RGB encoded, just like decoded colour images.
                if (slice >= 8U) for (unsigned channel = 0; channel < 3U; ++channel)
                    pixels[offset + channel] = std::byte{linear_to_srgb_byte(
                        std::to_integer<unsigned>(pixels[offset + channel]) / 255.0F)};
                const unsigned char roughness = slice == 11U ? 176U :
                    slice == 12U ? 218U : slice >= 8U ? 228U : 255U;
                pixels[offset + 3U] = std::byte{roughness};
            }
        }
        return pixels;
    };
    const auto decode = [&](const std::filesystem::path& path, std::vector<std::byte>& pixels) {
        ComPtr<IWICBitmapDecoder> decoder;
        if (FAILED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
            WICDecodeMetadataCacheOnDemand, &decoder))) return false;
        ComPtr<IWICBitmapFrameDecode> frame;
        if (FAILED(decoder->GetFrame(0U, &frame))) return false;
        ComPtr<IWICBitmapScaler> scaler;
        if (FAILED(factory->CreateBitmapScaler(&scaler)) || FAILED(scaler->Initialize(
            frame.Get(), width, height, WICBitmapInterpolationModeFant))) return false;
        ComPtr<IWICFormatConverter> converter;
        if (FAILED(factory->CreateFormatConverter(&converter)) || FAILED(converter->Initialize(
            scaler.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone,
            nullptr, 0.0, WICBitmapPaletteTypeCustom))) return false;
        pixels.resize(static_cast<std::size_t>(width) * height * bytes_per_pixel);
        return SUCCEEDED(converter->CopyPixels(nullptr, width * bytes_per_pixel,
            static_cast<UINT>(pixels.size()), reinterpret_cast<BYTE*>(pixels.data())));
    };
    const auto make_mip_chain = [=](std::vector<std::byte> base) {
        std::vector<std::vector<std::byte>> chain;
        chain.reserve(mip_levels);
        chain.push_back(std::move(base));
        auto source_width = width;
        auto source_height = height;
        for (std::uint32_t mip = 1U; mip < mip_levels; ++mip) {
            const auto destination_width = std::max(1U, source_width / 2U);
            const auto destination_height = std::max(1U, source_height / 2U);
            std::vector<std::byte> destination(
                static_cast<std::size_t>(destination_width) * destination_height * bytes_per_pixel);
            const auto& source = chain.back();
            for (std::uint32_t y = 0U; y < destination_height; ++y) {
                for (std::uint32_t x = 0U; x < destination_width; ++x) {
                    for (std::uint32_t channel = 0U; channel < bytes_per_pixel; ++channel) {
                        std::array<unsigned, 4> samples{};
                        for (std::uint32_t offset_y = 0U; offset_y < 2U; ++offset_y) {
                            for (std::uint32_t offset_x = 0U; offset_x < 2U; ++offset_x) {
                                const auto source_x = std::min(source_width - 1U, x * 2U + offset_x);
                                const auto source_y = std::min(source_height - 1U, y * 2U + offset_y);
                                samples[offset_y * 2U + offset_x] = std::to_integer<unsigned>(source[
                                    (static_cast<std::size_t>(source_y) * source_width + source_x) *
                                        bytes_per_pixel + channel]);
                            }
                        }
                        destination[(static_cast<std::size_t>(y) * destination_width + x) *
                            bytes_per_pixel + channel] =
                            std::byte{colour_mip_average(samples, channel == 3U)};
                    }
                }
            }
            chain.push_back(std::move(destination));
            source_width = destination_width;
            source_height = destination_height;
        }
        return chain;
    };
    const auto texture_root = shipping::RuntimePaths::from_process().asset_root / "textures/roads";
    // Keep slice identities stable: the higher fidelity sources replace only
    // the pixels behind the established asphalt/concrete-paver slots.
    const std::array<std::filesystem::path, 29> paths{texture_root / "asphalt_fine_japan_02.png", texture_root / "dirt.png",
        texture_root / "white_line.png", texture_root / "concrete.png",
        texture_root / "pavement_concrete_japan_02.png", texture_root / "grass.png",
        texture_root / "tenji_circle.png", texture_root / "tenji_stripe.png",
        texture_root / "terrain_meadow_lowland_03.png", texture_root / "terrain_dry_grass_01.png",
        texture_root / "terrain_soil_hillside_01.png", texture_root / "terrain_rock_weathered_01.png",
        texture_root / "terrain_shore_alluvium_02.png",
        texture_root / "foliage_broadleaf_spray_02.png", texture_root / "bark_zelkova_01.png",
        texture_root / "terrain_forest_floor_01.png", texture_root / "terrain_scree_angular_01.png",
        road_stop_word_art_assigned ? texture_root / "marking_tomare_01.png" : std::filesystem::path{},
        road_speed_digit_art_assigned ? texture_root / "sign_speed_digits_01.png" : std::filesystem::path{},
        texture_root / "decals/asphalt_patch_atlas_01.png",
        texture_root / "masks/asphalt_wheel_wear_01.png",
        texture_root / "masks/road_marking_chipping_01.png",
        texture_root / "japanese_road_signs_01.png",
        texture_root / "station_equipment_atlas_01.png",
        texture_root / "terrain_japanese_beach_sand_01.png",
        texture_root / "foliage_black_pine_spray_01.png",
        texture_root / "../rail/ballast_brown_01.png",
        texture_root / "../rail/sleeper_concrete_02.png",
        texture_root / "../rail/concrete_viaduct_01.png"};
    std::vector<std::vector<std::vector<std::byte>>> images;
    const auto load_array = [&](std::size_t count) {
        if (!count) return false;
        const auto root = shipping::RuntimePaths::from_process().asset_root / "textures/bc7/roads";
        std::vector<std::vector<std::vector<std::byte>>> encoded;
        for (std::size_t slice=0; slice<count; ++slice) {
            std::vector<std::vector<std::byte>> image;
            const auto path=root / (std::to_string(slice)+".dds");
            std::string diagnostic;
            if (!assets::load_bc7_image(path,width,height,mip_levels,image,&diagnostic)) {
                core::log(core::LogLevel::Warning,"BC7 array falls back to PNG/RGBA8: " + path.string() + ": " + diagnostic);
                return false;
            }
            encoded.push_back(std::move(image));
        }
        images=std::move(encoded);
        return true;
    };
    images.reserve(paths.size());
    const bool use_bc7 = load_array(paths.size());
    if (!use_bc7)
    for (std::size_t slice = 0U; slice < paths.size(); ++slice) {
        std::vector<std::byte> pixels;
        if (slice >= 8U && paths[slice].empty()) {
            pixels = fallback(slice);
        } else if (!decode(paths[slice], pixels)) {
            pixels = fallback(slice);
            core::log(core::LogLevel::Warning,
                std::format("road texture decode failed for {}; using generated fallback", paths[slice].string()));
        }
        auto chain=make_mip_chain(std::move(pixels));
        if ((slice==13U || slice==25U) && chain.back().size()==4U) {
            const auto terminal=alpha_weighted_terminal_mip(
                std::span<const std::byte>{chain.front()});
            for (std::size_t channel=0U;channel<4U;++channel)
                chain.back()[channel]=std::byte{terminal[channel]};
        }
        images.push_back(std::move(chain));
    }
    if (!use_bc7) core::log(core::LogLevel::Warning,"BC7 road cache unavailable; using RGBA8 fallback");
    const auto texture_format = use_bc7 ? DXGI_FORMAT_BC7_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    road_texture_slices_ = static_cast<std::uint32_t>(images.size());
    road_texture_bytes_ = 0U;
    for (const auto& image : images) for (const auto& mip : image)
        road_texture_bytes_ += mip.size();

    D3D12_HEAP_PROPERTIES default_heap{};
    default_heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC texture_desc{};
    texture_desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    texture_desc.Width = width;
    texture_desc.Height = height;
    texture_desc.DepthOrArraySize = static_cast<UINT16>(images.size());
    texture_desc.MipLevels = static_cast<UINT16>(mip_levels);
    texture_desc.Format = texture_format;
    texture_desc.SampleDesc.Count = 1U;
    texture_desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    throw_if_failed(device_->CreateCommittedResource(&default_heap, D3D12_HEAP_FLAG_NONE,
        &texture_desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
        IID_PPV_ARGS(&road_texture_array_)), "CreateCommittedResource(road texture array)");
    const auto subresource_count = static_cast<UINT>(images.size() * mip_levels);
    std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> layouts(subresource_count);
    std::vector<UINT> row_counts(subresource_count);
    std::vector<UINT64> row_sizes(subresource_count);
    UINT64 upload_size = 0U;
    device_->GetCopyableFootprints(&texture_desc, 0U, subresource_count, 0U,
        layouts.data(), row_counts.data(), row_sizes.data(), &upload_size);
    D3D12_HEAP_PROPERTIES upload_heap{};
    upload_heap.Type = D3D12_HEAP_TYPE_UPLOAD;
    D3D12_RESOURCE_DESC upload_desc{};
    upload_desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    upload_desc.Width = upload_size;
    upload_desc.Height = 1U;
    upload_desc.DepthOrArraySize = 1U;
    upload_desc.MipLevels = 1U;
    upload_desc.SampleDesc.Count = 1U;
    upload_desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> upload;
    throw_if_failed(device_->CreateCommittedResource(&upload_heap, D3D12_HEAP_FLAG_NONE,
        &upload_desc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
        IID_PPV_ARGS(&upload)), "CreateCommittedResource(road texture upload)");
    std::byte* mapped = nullptr;
    D3D12_RANGE no_read{0U, 0U};
    throw_if_failed(upload->Map(0U, &no_read, reinterpret_cast<void**>(&mapped)),
        "Map(road texture upload)");
    for (std::size_t slice = 0U; slice < images.size(); ++slice) {
        for (std::uint32_t mip = 0U; mip < mip_levels; ++mip) {
            const auto subresource = static_cast<std::size_t>(slice * mip_levels + mip);
            const auto mip_height = std::max(1U, height >> mip);
            for (std::uint32_t row = 0U; row < (use_bc7 ? std::max(1U, (mip_height+3U)/4U) : mip_height); ++row) {
                std::memcpy(mapped + layouts[subresource].Offset +
                    static_cast<std::size_t>(row) * layouts[subresource].Footprint.RowPitch,
                    images[slice][mip].data() +
                        static_cast<std::size_t>(row) * static_cast<std::size_t>(row_sizes[subresource]),
                    static_cast<std::size_t>(row_sizes[subresource]));
            }
        }
    }
    upload->Unmap(0U, nullptr);
    throw_if_failed(command_allocators_[0]->Reset(), "Reset road texture command allocator");
    throw_if_failed(command_list_->Reset(command_allocators_[0].Get(), nullptr),
        "Reset road texture command list");
    for (std::size_t slice = 0U; slice < images.size(); ++slice) {
        for (std::uint32_t mip = 0U; mip < mip_levels; ++mip) {
            const auto subresource = static_cast<UINT>(slice * mip_levels + mip);
            D3D12_TEXTURE_COPY_LOCATION destination{};
            destination.pResource = road_texture_array_.Get();
            destination.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            destination.SubresourceIndex = subresource;
            D3D12_TEXTURE_COPY_LOCATION source{};
            source.pResource = upload.Get();
            source.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            source.PlacedFootprint = layouts[subresource];
            command_list_->CopyTextureRegion(&destination, 0U, 0U, 0U, &source, nullptr);
        }
    }
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = road_texture_array_.Get();
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    command_list_->ResourceBarrier(1U, &barrier);
    throw_if_failed(command_list_->Close(), "Close road texture command list");
    ID3D12CommandList* lists[]{command_list_.Get()};
    command_queue_->ExecuteCommandLists(1U, lists);
    wait_idle();

    D3D12_DESCRIPTOR_HEAP_DESC heap_desc{};
    heap_desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    heap_desc.NumDescriptors = 9U + TexturePoolRuntime::descriptor_count;
    heap_desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    throw_if_failed(device_->CreateDescriptorHeap(&heap_desc,
        IID_PPV_ARGS(&road_texture_heap_)), "CreateDescriptorHeap(road textures)");
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
    srv.Format = texture_format;
    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Texture2DArray.MipLevels = mip_levels;
    srv.Texture2DArray.ArraySize = road_texture_slices_;
    device_->CreateShaderResourceView(road_texture_array_.Get(), &srv,
        road_texture_heap_->GetCPUDescriptorHandleForHeapStart());
    auto shadow_descriptor = road_texture_heap_->GetCPUDescriptorHandleForHeapStart();
    shadow_descriptor.ptr += device_->GetDescriptorHandleIncrementSize(
        D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    D3D12_SHADER_RESOURCE_VIEW_DESC shadow_srv{};
    shadow_srv.Format = DXGI_FORMAT_R32_FLOAT;
    shadow_srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
    shadow_srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    shadow_srv.Texture2DArray.MipLevels = 1U;
    shadow_srv.Texture2DArray.ArraySize = shadow_cascade_count_;
    device_->CreateShaderResourceView(shadow_map_.Get(), &shadow_srv, shadow_descriptor);
    write_scene_sampling_descriptors();
    std::vector<std::byte> broadleaf, pine;
    if (!decode(paths[13], broadleaf)) broadleaf = fallback(13);
    if (!decode(paths[25], pine)) pine = broadleaf;
    create_forest_impostors(broadleaf, pine, width);
    factory.Reset();
    if (uninitialize_com) CoUninitialize();
    core::log(core::LogLevel::Info,
        "Japanese road presentation textures uploaded to a shared DX12 texture array");
}

void Dx12Renderer::create_forest_impostors(std::span<const std::byte> broadleaf,
    std::span<const std::byte> pine, unsigned leaf_size) {
    constexpr unsigned directions = forest_impostor_azimuths * forest_impostor_elevations;
    constexpr UINT slices = forest_tree_lod_variants * directions;
    constexpr UINT subresources = slices * forest_impostor_mips;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = desc.Height = forest_impostor_size;
    desc.DepthOrArraySize = slices;
    desc.MipLevels = forest_impostor_mips;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    desc.SampleDesc.Count = 1U;
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    throw_if_failed(device_->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,
        D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&forest_impostor_array_)),
        "Create forest impostor array");

    std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> layout(subresources);
    UINT64 upload_size = 0;
    device_->GetCopyableFootprints(&desc,0,subresources,0,layout.data(),nullptr,nullptr,&upload_size);
    std::vector<std::byte> packed(static_cast<std::size_t>(upload_size));
    for (unsigned species = 0; species < forest_tree_lod_variants; ++species) {
        const auto tree = build_terrain_tree_mid_prototype(species);
        const auto profile = forest_billboard_profile(species);
        const bool needles = species == 0U || species == 7U;
        for (unsigned elevation = 0; elevation < forest_impostor_elevations; ++elevation)
            for (unsigned azimuth = 0; azimuth < forest_impostor_azimuths; ++azimuth) {
                const auto slices_mips = bake_forest_impostor(tree,profile,azimuth,elevation,
                    needles ? pine : broadleaf,leaf_size,needles);
                const unsigned slice = species * directions + elevation * forest_impostor_azimuths + azimuth;
                for (unsigned mip = 0; mip < forest_impostor_mips; ++mip) {
                    const auto& footprint = layout[slice * forest_impostor_mips + mip];
                    const unsigned pitch = footprint.Footprint.Width * 4U;
                    for (unsigned y = 0; y < footprint.Footprint.Height; ++y)
                        std::memcpy(packed.data()+footprint.Offset+y*footprint.Footprint.RowPitch,
                            slices_mips[mip].data()+y*pitch,pitch);
                }
            }
    }
    const auto upload = create_buffer({packed.size(),true},packed);
    const auto* dx_upload = static_cast<const Dx12Buffer*>(upload.get());
    throw_if_failed(command_allocators_[0]->Reset(),"Reset forest impostor allocator");
    throw_if_failed(command_list_->Reset(command_allocators_[0].Get(),nullptr),"Reset forest impostor upload");
    for (UINT index = 0; index < subresources; ++index) {
        D3D12_TEXTURE_COPY_LOCATION source{}, destination{};
        source.pResource = dx_upload->native_resource();
        source.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        source.PlacedFootprint = layout[index];
        destination.pResource = forest_impostor_array_.Get();
        destination.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        destination.SubresourceIndex = index;
        command_list_->CopyTextureRegion(&destination,0,0,0,&source,nullptr);
    }
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {forest_impostor_array_.Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
        D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
    command_list_->ResourceBarrier(1,&barrier);
    throw_if_failed(command_list_->Close(),"Close forest impostor upload");
    ID3D12CommandList* lists[]{command_list_.Get()};
    command_queue_->ExecuteCommandLists(1,lists);
    wait_idle();

    D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
    srv.Format = desc.Format;
    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Texture2DArray.MipLevels = desc.MipLevels;
    srv.Texture2DArray.ArraySize = desc.DepthOrArraySize;
    auto handle = road_texture_heap_->GetCPUDescriptorHandleForHeapStart();
    handle.ptr += static_cast<SIZE_T>(8U + TexturePoolRuntime::descriptor_count) *
        device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    device_->CreateShaderResourceView(forest_impostor_array_.Get(), &srv, handle);
}

void Dx12Renderer::create_material_normal_maps() {
    core::log(core::LogLevel::Info, "normal maps: begin WIC setup");
    constexpr UINT width = 512U, height = 512U, mip_levels = 10U;
    constexpr std::size_t bytes_per_pixel = 4U;
    const HRESULT com_result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool uninitialize_com = SUCCEEDED(com_result);
    ComPtr<IWICImagingFactory> factory;
    throw_if_failed(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&factory)), "CoCreateInstance(normal-map WIC)");
    const auto root = shipping::RuntimePaths::from_process().asset_root / "textures";
    const auto upload_one = [&](const std::filesystem::path& path,
        ComPtr<ID3D12Resource>& texture, ID3D12DescriptorHeap* heap) {
        core::log(core::LogLevel::Info,
            std::format("normal maps: begin {}", path.filename().string()));
        std::vector<std::byte> base(static_cast<std::size_t>(width) * height * bytes_per_pixel);
        for (std::size_t offset = 0; offset < base.size(); offset += bytes_per_pixel) {
            base[offset] = std::byte{128}; base[offset + 1U] = std::byte{128};
            base[offset + 2U] = std::byte{255}; base[offset + 3U] = std::byte{255};
        }
        ComPtr<IWICBitmapDecoder> decoder;
        if (SUCCEEDED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                WICDecodeMetadataCacheOnDemand, &decoder))) {
            ComPtr<IWICBitmapFrameDecode> frame;
            UINT source_width = 0U, source_height = 0U;
            if (SUCCEEDED(decoder->GetFrame(0U, &frame)) &&
                SUCCEEDED(frame->GetSize(&source_width, &source_height)) &&
                source_width && source_height) {
                IWICBitmapSource* source = frame.Get();
                ComPtr<IWICBitmapScaler> scaler;
                if (source_width != width || source_height != height) {
                    if (SUCCEEDED(factory->CreateBitmapScaler(&scaler)) &&
                        SUCCEEDED(scaler->Initialize(source, width, height,
                            WICBitmapInterpolationModeFant))) source = scaler.Get();
                    else source = nullptr;
                }
                ComPtr<IWICFormatConverter> converter;
                if (source && SUCCEEDED(factory->CreateFormatConverter(&converter)) &&
                    SUCCEEDED(converter->Initialize(source, GUID_WICPixelFormat32bppRGBA,
                        WICBitmapDitherTypeNone, nullptr, 0.0,
                        WICBitmapPaletteTypeCustom)))
                    (void)converter->CopyPixels(nullptr, width * bytes_per_pixel,
                        static_cast<UINT>(base.size()), reinterpret_cast<BYTE*>(base.data()));
            }
        } else {
            core::log(core::LogLevel::Warning,
                std::format("normal map unavailable: {}; using flat normal", path.string()));
        }
        core::log(core::LogLevel::Info, "normal maps: source decoded or flat fallback");
        // The source is RGB normal data. Alpha records mean normal length
        // for filtered specular, independently of the PNG's alpha channel.
        for (std::size_t alpha = 3U; alpha < base.size(); alpha += bytes_per_pixel)
            base[alpha] = std::byte{255};
        std::array<std::vector<std::byte>, mip_levels> mips{};
        mips[0] = std::move(base);
        for (UINT level = 1U; level < mip_levels; ++level) {
            const UINT source_width = width >> (level - 1U);
            const UINT destination_width = width >> level;
            const UINT destination_height = height >> level;
            auto& destination = mips[level];
            const auto& source = mips[level - 1U];
            destination.resize(static_cast<std::size_t>(destination_width) *
                destination_height * bytes_per_pixel);
            for (UINT y = 0U; y < destination_height; ++y)
                for (UINT x = 0U; x < destination_width; ++x) {
                    std::array<float, 3> normal{};
                    for (UINT oy = 0U; oy < 2U; ++oy)
                        for (UINT ox = 0U; ox < 2U; ++ox) {
                            const auto source_offset =
                                (static_cast<std::size_t>(2U * y + oy) * source_width +
                                    2U * x + ox) * bytes_per_pixel;
                            const float mean_length = std::to_integer<unsigned>(
                                source[source_offset + 3U]) / 255.0F;
                            for (UINT channel = 0U; channel < 3U; ++channel)
                                normal[channel] += mean_length * (std::to_integer<unsigned>(
                                    source[source_offset + channel]) / 255.0F * 2.0F - 1.0F);
                        }
                    const float length = std::sqrt(normal[0] * normal[0] +
                        normal[1] * normal[1] + normal[2] * normal[2]);
                    if (length > 1.0e-6F) for (auto& component : normal) component /= length;
                    else normal = {0.0F, 0.0F, 1.0F};
                    const auto offset = (static_cast<std::size_t>(y) * destination_width + x) *
                        bytes_per_pixel;
                    for (UINT channel = 0U; channel < 3U; ++channel)
                        destination[offset + channel] = std::byte{static_cast<unsigned char>(
                            std::clamp(std::round((normal[channel] * .5F + .5F) * 255.0F),
                                0.0F, 255.0F))};
                    destination[offset + 3U] = std::byte{static_cast<unsigned char>(
                        std::clamp(std::round(length * (255.0F / 4.0F)), 0.0F, 255.0F))};
                }
        }
        core::log(core::LogLevel::Info, "normal maps: normalized mip chain complete");
        D3D12_HEAP_PROPERTIES default_heap{};
        default_heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC description{};
        description.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        description.Width = width; description.Height = height;
        description.DepthOrArraySize = 1U; description.MipLevels = mip_levels;
        description.Format = DXGI_FORMAT_R8G8B8A8_UNORM; // normals are linear data
        description.SampleDesc.Count = 1U;
        description.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        throw_if_failed(device_->CreateCommittedResource(&default_heap, D3D12_HEAP_FLAG_NONE,
            &description, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
            IID_PPV_ARGS(&texture)), "CreateCommittedResource(normal map)");
        core::log(core::LogLevel::Info, "normal maps: default resource allocated");
        std::array<D3D12_PLACED_SUBRESOURCE_FOOTPRINT, mip_levels> layouts{};
        std::array<UINT, mip_levels> row_counts{};
        std::array<UINT64, mip_levels> row_sizes{};
        UINT64 upload_size = 0U;
        device_->GetCopyableFootprints(&description, 0U, mip_levels, 0U,
            layouts.data(), row_counts.data(), row_sizes.data(), &upload_size);
        D3D12_HEAP_PROPERTIES upload_heap{};
        upload_heap.Type = D3D12_HEAP_TYPE_UPLOAD;
        D3D12_RESOURCE_DESC upload_description{};
        upload_description.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        upload_description.Width = upload_size;
        upload_description.Height = 1U; upload_description.DepthOrArraySize = 1U;
        upload_description.MipLevels = 1U; upload_description.SampleDesc.Count = 1U;
        upload_description.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        ComPtr<ID3D12Resource> upload;
        throw_if_failed(device_->CreateCommittedResource(&upload_heap, D3D12_HEAP_FLAG_NONE,
            &upload_description, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
            IID_PPV_ARGS(&upload)), "CreateCommittedResource(normal map upload)");
        std::byte* mapped = nullptr;
        D3D12_RANGE no_read{0U, 0U};
        throw_if_failed(upload->Map(0U, &no_read, reinterpret_cast<void**>(&mapped)),
            "Map(normal map upload)");
        core::log(core::LogLevel::Info, "normal maps: upload resource mapped");
        for (UINT level = 0U; level < mip_levels; ++level) {
            const UINT mip_width = width >> level, mip_height = height >> level;
            for (UINT y = 0U; y < mip_height; ++y)
                std::memcpy(mapped + layouts[level].Offset +
                    static_cast<std::size_t>(y) * layouts[level].Footprint.RowPitch,
                    mips[level].data() + static_cast<std::size_t>(y) * mip_width *
                        bytes_per_pixel,
                    static_cast<std::size_t>(mip_width) * bytes_per_pixel);
        }
        upload->Unmap(0U, nullptr);
        throw_if_failed(command_allocators_[0]->Reset(), "Reset normal map allocator");
        throw_if_failed(command_list_->Reset(command_allocators_[0].Get(), nullptr),
            "Reset normal map command list");
        for (UINT level = 0U; level < mip_levels; ++level) {
            D3D12_TEXTURE_COPY_LOCATION destination{};
            destination.pResource = texture.Get();
            destination.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            destination.SubresourceIndex = level;
            D3D12_TEXTURE_COPY_LOCATION source{};
            source.pResource = upload.Get();
            source.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            source.PlacedFootprint = layouts[level];
            command_list_->CopyTextureRegion(&destination, 0U, 0U, 0U, &source, nullptr);
        }
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = texture.Get();
        barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
        barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        command_list_->ResourceBarrier(1U, &barrier);
        throw_if_failed(command_list_->Close(), "Close normal map command list");
        ID3D12CommandList* lists[]{command_list_.Get()};
        command_queue_->ExecuteCommandLists(1U, lists);
        core::log(core::LogLevel::Info, "normal maps: copy submitted");
        wait_idle();
        core::log(core::LogLevel::Info, "normal maps: copy fence completed");
        D3D12_SHADER_RESOURCE_VIEW_DESC view{};
        view.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        view.Texture2D.MipLevels = mip_levels;
        auto handle = heap->GetCPUDescriptorHandleForHeapStart();
        handle.ptr += static_cast<SIZE_T>(4U) *
            device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        device_->CreateShaderResourceView(texture.Get(), &view, handle);
        core::log(core::LogLevel::Info, "normal maps: SRV created");
    };
    upload_one(root / "roads/normal_asphalt_fine_japan_02.png", road_normal_map_,
        road_texture_heap_.Get());
    upload_one(root / "buildings/normal_concrete_fine_01.png", building_normal_map_,
        building_texture_heap_.Get());
    core::log(core::LogLevel::Info, "normal maps: both textures ready");
    // WIC interfaces must be released while this apartment is still active.
    // The existing colour-texture paths do the same before CoUninitialize.
    factory.Reset();
    if (uninitialize_com) CoUninitialize();
}

} // namespace metroplex::graphics::dx12
