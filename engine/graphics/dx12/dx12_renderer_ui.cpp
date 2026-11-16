#include "engine/graphics/dx12/dx12_renderer.h"
#include "engine/core/log.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <span>

namespace metroplex::graphics::dx12 {
using Microsoft::WRL::ComPtr;

void Dx12Renderer::upload_ui_rgba_atlas(const ui::UiRgbaAtlas& atlas) {
    if (!device_ || !atlas.width || !atlas.height ||
        atlas.pixels.size() != static_cast<std::size_t>(atlas.width) * atlas.height * 4U) return;
    wait_idle();
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D; desc.Width=atlas.width; desc.Height=atlas.height;
    desc.DepthOrArraySize=1; desc.MipLevels=1; desc.Format=DXGI_FORMAT_R8G8B8A8_UNORM; desc.SampleDesc.Count=1;
    D3D12_HEAP_PROPERTIES heap{}; heap.Type=D3D12_HEAP_TYPE_DEFAULT;
    ComPtr<ID3D12Resource> texture,upload;
    throw_if_failed(device_->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,
        D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&texture)),"Create retained UI atlas");
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{}; UINT rows=0; UINT64 row_size=0,bytes=0;
    device_->GetCopyableFootprints(&desc,0,1,0,&footprint,&rows,&row_size,&bytes);
    D3D12_RESOURCE_DESC buffer{}; buffer.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER; buffer.Width=bytes;
    buffer.Height=1; buffer.DepthOrArraySize=1; buffer.MipLevels=1; buffer.SampleDesc.Count=1; buffer.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    heap.Type=D3D12_HEAP_TYPE_UPLOAD;
    throw_if_failed(device_->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&buffer,
        D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&upload)),"Create retained UI upload");
    std::byte* mapped=nullptr; D3D12_RANGE no_read{0,0};
    throw_if_failed(upload->Map(0,&no_read,reinterpret_cast<void**>(&mapped)),"Map retained UI atlas");
    const auto pitch=static_cast<std::size_t>(atlas.width)*4U;
    for(UINT row=0;row<rows;++row)
        std::memcpy(mapped+footprint.Offset+static_cast<std::size_t>(row)*footprint.Footprint.RowPitch,
            atlas.pixels.data()+static_cast<std::size_t>(row)*pitch,pitch);
    upload->Unmap(0,nullptr);
    throw_if_failed(command_allocators_[frame_index_]->Reset(),"Reset retained UI allocator");
    throw_if_failed(command_list_->Reset(command_allocators_[frame_index_].Get(),nullptr),"Reset retained UI upload list");
    D3D12_TEXTURE_COPY_LOCATION destination{},source{};
    destination.pResource=texture.Get(); destination.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    source.pResource=upload.Get(); source.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; source.PlacedFootprint=footprint;
    command_list_->CopyTextureRegion(&destination,0,0,0,&source,nullptr);
    D3D12_RESOURCE_BARRIER barrier{}; barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource=texture.Get(); barrier.Transition.StateBefore=D3D12_RESOURCE_STATE_COPY_DEST;
    barrier.Transition.StateAfter=D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE; barrier.Transition.Subresource=D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    command_list_->ResourceBarrier(1,&barrier);
    throw_if_failed(command_list_->Close(),"Close retained UI upload");
    ID3D12CommandList* lists[]{command_list_.Get()}; command_queue_->ExecuteCommandLists(1,lists); wait_idle();
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{}; srv.Format=desc.Format; srv.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
    srv.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; srv.Texture2D.MipLevels=1;
    auto handle=ui_texture_heap_->GetCPUDescriptorHandleForHeapStart(); handle.ptr+=2U*ui_srv_descriptor_size_;
    device_->CreateShaderResourceView(texture.Get(),&srv,handle);
    ui_rgba_texture_=std::move(texture); ui_rgba_generation_=atlas.generation; ++frame_metrics_.resource_creations_ui;
}

void Dx12Renderer::upload_ui_font_atlas(const ui::UiFontAtlas& atlas) {
    if (!device_ || atlas.width == 0U || atlas.height == 0U || atlas.pixels.empty()) return;
    wait_idle();
    D3D12_RESOURCE_DESC texture_desc{};
    texture_desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    texture_desc.Width = atlas.width;
    texture_desc.Height = atlas.height;
    texture_desc.DepthOrArraySize = 1U;
    texture_desc.MipLevels = 1U;
    texture_desc.Format = DXGI_FORMAT_R8_UNORM;
    texture_desc.SampleDesc.Count = 1U;
    texture_desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    D3D12_HEAP_PROPERTIES default_heap{}; default_heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    Microsoft::WRL::ComPtr<ID3D12Resource> texture;
    throw_if_failed(device_->CreateCommittedResource(&default_heap, D3D12_HEAP_FLAG_NONE, &texture_desc,
        D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&texture)), "CreateCommittedResource(UI font)");
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    UINT rows = 0U; UINT64 row_size = 0U; UINT64 upload_size = 0U;
    device_->GetCopyableFootprints(&texture_desc, 0U, 1U, 0U, &footprint, &rows, &row_size, &upload_size);
    D3D12_HEAP_PROPERTIES upload_heap{}; upload_heap.Type = D3D12_HEAP_TYPE_UPLOAD;
    D3D12_RESOURCE_DESC upload_desc{}; upload_desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    upload_desc.Width = upload_size; upload_desc.Height = 1U; upload_desc.DepthOrArraySize = 1U;
    upload_desc.MipLevels = 1U; upload_desc.SampleDesc.Count = 1U; upload_desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    Microsoft::WRL::ComPtr<ID3D12Resource> upload;
    throw_if_failed(device_->CreateCommittedResource(&upload_heap, D3D12_HEAP_FLAG_NONE, &upload_desc,
        D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&upload)), "CreateCommittedResource(UI font upload)");
    std::byte* mapped = nullptr; D3D12_RANGE no_read{0, 0};
    throw_if_failed(upload->Map(0U, &no_read, reinterpret_cast<void**>(&mapped)), "Map(UI font upload)");
    const auto source_pitch = static_cast<std::size_t>(atlas.width);
    for (UINT row = 0U; row < rows; ++row) {
        const auto source_offset = static_cast<std::size_t>(row) * source_pitch;
        const auto destination_offset = static_cast<std::size_t>(footprint.Offset) +
            static_cast<std::size_t>(row) * footprint.Footprint.RowPitch;
        std::memcpy(mapped + destination_offset, atlas.pixels.data() + source_offset, source_pitch);
    }
    upload->Unmap(0U, nullptr);
    throw_if_failed(command_allocators_[frame_index_]->Reset(), "Reset UI font allocator");
    throw_if_failed(command_list_->Reset(command_allocators_[frame_index_].Get(), nullptr), "Reset UI font command list");
    D3D12_TEXTURE_COPY_LOCATION destination{}; destination.pResource = texture.Get();
    destination.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; destination.SubresourceIndex = 0U;
    D3D12_TEXTURE_COPY_LOCATION source{}; source.pResource = upload.Get();
    source.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; source.PlacedFootprint = footprint;
    command_list_->CopyTextureRegion(&destination, 0U, 0U, 0U, &source, nullptr);
    D3D12_RESOURCE_BARRIER barrier{}; barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = texture.Get(); barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    command_list_->ResourceBarrier(1U, &barrier);
    throw_if_failed(command_list_->Close(), "Close UI font command list");
    ID3D12CommandList* lists[]{command_list_.Get()}; command_queue_->ExecuteCommandLists(1U, lists); wait_idle();
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{}; srv.Format = DXGI_FORMAT_R8_UNORM;
    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D; srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Texture2D.MipLevels = 1U;
    device_->CreateShaderResourceView(texture.Get(), &srv,
        ui_texture_heap_->GetCPUDescriptorHandleForHeapStart());
    ui_font_texture_ = std::move(texture); ui_font_generation_ = atlas.generation;
    ++frame_metrics_.resource_creations_ui;
}

void Dx12Renderer::upload_ui_icon_atlas(const ui::UiIconAtlas& atlas) {
    const auto page_count = static_cast<std::size_t>(atlas.page_count);
    const auto page_bytes = static_cast<std::size_t>(atlas.width) * atlas.height;
    if (!device_ || !ui_texture_heap_ || atlas.width == 0U || atlas.height == 0U ||
        page_count == 0U || page_count > std::numeric_limits<UINT16>::max() ||
        page_bytes > std::numeric_limits<std::size_t>::max() / page_count ||
        atlas.pixels.size() < page_bytes * page_count) {
        core::log(core::LogLevel::Warning,
            "UI icon atlas is invalid; keeping the safe null icon descriptor");
        return;
    }

    wait_idle();
    D3D12_RESOURCE_DESC texture_desc{};
    texture_desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    texture_desc.Width = atlas.width;
    texture_desc.Height = atlas.height;
    texture_desc.DepthOrArraySize = static_cast<UINT16>(page_count);
    texture_desc.MipLevels = 1U;
    texture_desc.Format = DXGI_FORMAT_R8_UNORM;
    texture_desc.SampleDesc.Count = 1U;
    texture_desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    D3D12_HEAP_PROPERTIES default_heap{};
    default_heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    ComPtr<ID3D12Resource> texture;
    throw_if_failed(device_->CreateCommittedResource(&default_heap, D3D12_HEAP_FLAG_NONE,
        &texture_desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&texture)),
        "CreateCommittedResource(UI icons)");

    std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> footprints(page_count);
    std::vector<UINT> rows(page_count);
    std::vector<UINT64> row_sizes(page_count);
    UINT64 upload_size = 0U;
    device_->GetCopyableFootprints(&texture_desc, 0U, static_cast<UINT>(page_count), 0U,
        footprints.data(), rows.data(), row_sizes.data(), &upload_size);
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
        &upload_desc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&upload)),
        "CreateCommittedResource(UI icon upload)");
    std::byte* mapped = nullptr;
    const D3D12_RANGE no_read{0U, 0U};
    throw_if_failed(upload->Map(0U, &no_read, reinterpret_cast<void**>(&mapped)),
        "Map(UI icon upload)");
    for (std::size_t page = 0U; page < page_count; ++page) {
        for (UINT row = 0U; row < rows[page]; ++row) {
            const auto source_offset = page * page_bytes +
                static_cast<std::size_t>(row) * atlas.width;
            const auto destination_offset = static_cast<std::size_t>(footprints[page].Offset) +
                static_cast<std::size_t>(row) * footprints[page].Footprint.RowPitch;
            std::memcpy(mapped + destination_offset,
                atlas.pixels.data() + source_offset, atlas.width);
        }
    }
    upload->Unmap(0U, nullptr);

    throw_if_failed(command_allocators_[frame_index_]->Reset(), "Reset UI icon allocator");
    throw_if_failed(command_list_->Reset(command_allocators_[frame_index_].Get(), nullptr),
        "Reset UI icon command list");
    for (std::size_t page = 0U; page < page_count; ++page) {
        D3D12_TEXTURE_COPY_LOCATION destination{};
        destination.pResource = texture.Get();
        destination.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        destination.SubresourceIndex = static_cast<UINT>(page);
        D3D12_TEXTURE_COPY_LOCATION source{};
        source.pResource = upload.Get();
        source.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        source.PlacedFootprint = footprints[page];
        command_list_->CopyTextureRegion(&destination, 0U, 0U, 0U, &source, nullptr);
    }
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = texture.Get();
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    command_list_->ResourceBarrier(1U, &barrier);
    throw_if_failed(command_list_->Close(), "Close UI icon command list");
    ID3D12CommandList* lists[]{command_list_.Get()};
    command_queue_->ExecuteCommandLists(1U, lists);
    wait_idle();

    auto descriptor = ui_texture_heap_->GetCPUDescriptorHandleForHeapStart();
    descriptor.ptr += ui_srv_descriptor_size_;
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
    srv.Format = DXGI_FORMAT_R8_UNORM;
    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Texture2DArray.MipLevels = 1U;
    srv.Texture2DArray.ArraySize = static_cast<UINT>(page_count);
    device_->CreateShaderResourceView(texture.Get(), &srv, descriptor);
    ui_icon_texture_ = std::move(texture);
    ui_icon_content_hash_ = atlas.content_hash;
    ui_icon_atlas_pages_ = static_cast<std::uint32_t>(page_count);
    ui_icon_atlas_bytes_ = page_bytes * page_count;
    ++frame_metrics_.resource_creations_ui;
    core::log_format(core::LogLevel::Info,
        "UI icon atlas uploaded: {} pages, {} bytes, one shared descriptor",
        ui_icon_atlas_pages_, ui_icon_atlas_bytes_);
}

} // namespace metroplex::graphics::dx12
