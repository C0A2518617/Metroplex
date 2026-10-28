#pragma once
#include "engine/graphics/virtual_material_atlas.h"
#include "engine/graphics/virtual_material_local_dry.h"
#include "engine/graphics/virtual_material_seam_graph.h"
#include "engine/graphics/dx12/terrain_small_noise_prefix_resources.h"
#include <d3d12.h>
#include <wrl/client.h>
#include <array>
#include <cstring>
#include <stdexcept>
#include <utility>
namespace metroplex::graphics::dx12 {
struct VirtualMaterialAtlasResources {
    template<class T>using Ptr=Microsoft::WRL::ComPtr<T>;
    using Layout=virtual_material_atlas::Layout;
    static constexpr UINT extent=Layout::extent,slots_count=Layout::slot_count,
        mips=Layout::mips,table_side=Layout::metadata_extent;
    static constexpr UINT descriptor_count=3+slots_count*6;
    static constexpr std::uint64_t allocation_bytes=virtual_material_atlas::Layout::allocation_bytes+
        std::uint64_t(extent)*extent*8+2ULL*(slots_count+3)*256+2ULL*3*table_side*table_side*4;
    // Immutable for the process: PSO formats and later lazy allocations agree.
    static bool compact() {
        static const bool enabled=[] {wchar_t value[3]{};
            return !(GetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_VIRTUAL_MATERIAL_COMPACT",value,3)==1U && value[0]==L'0');}();
        return enabled;
    }
    static bool packed_normal() {
        static const bool enabled=[] {wchar_t value[3]{};
            return !(GetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_VIRTUAL_MATERIAL_PACKED_NORMAL",value,3)==1 && value[0]==L'0');}();
        return enabled;
    }
    static DXGI_FORMAT format(unsigned target) {
        if(compact())return target==0 ? DXGI_FORMAT_R11G11B10_FLOAT : DXGI_FORMAT_R8G8B8A8_UNORM;
        return target==1 && packed_normal() ? DXGI_FORMAT_R8G8B8A8_UNORM : DXGI_FORMAT_R16G16B16A16_FLOAT;
    }
    static unsigned fill_budget() {
        static const unsigned budget=[] {
            wchar_t value[3]{};
            return GetEnvironmentVariableW(L"METROPLEX_VIRTUAL_MATERIAL_FILL_BUDGET",value,3)==1U &&
                value[0]==L'2' ? 2U : 1U;
        }();
        return budget;
    }
    static std::uint64_t color_bytes() {
        return virtual_material_atlas::Layout::allocation_bytes*(compact()?2:packed_normal()?3:4)/4;
    }
    static std::uint64_t storage_bytes() {
        return allocation_bytes-virtual_material_atlas::Layout::allocation_bytes+color_bytes();
    }
    virtual_material_atlas::Atlas plan;
    std::unique_ptr<TerrainSmallNoisePrefixResources> small_noise;
    virtual_material_cache::SeamGraphCache seam_graph;
    LocalDryProof local_dry;
    std::uint64_t local_dry_hash=0;
    std::array<Ptr<ID3D12Resource>,2> colors,constants,metadata;
    Ptr<ID3D12Resource> depth;
    std::array<Ptr<ID3D12DescriptorHeap>,2> srv;
    Ptr<ID3D12DescriptorHeap> rtv,dsv;
    UINT rtv_stride=0,srv_stride=0;
    std::vector<std::uint64_t> material_key;
    static void check(HRESULT h){if(FAILED(h))throw std::runtime_error("virtual atlas allocation/map failure");}
    void create(ID3D12Device* device) {
        // Initial allocation only, before any command can reference these objects.
        // Partial failure releases local ComPtrs; CPU plan/keys/noise stay intact.
        if(colors[0])throw std::logic_error("virtual atlas resources already created");
        std::array<Ptr<ID3D12Resource>,2> staged_colors,staged_constants,staged_metadata;
        Ptr<ID3D12Resource> staged_depth;
        std::array<Ptr<ID3D12DescriptorHeap>,2> staged_srv;
        Ptr<ID3D12DescriptorHeap> staged_rtv,staged_dsv;
        UINT staged_rtv_stride=0,staged_srv_stride=0;
        D3D12_DESCRIPTOR_HEAP_DESC hd{};hd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;hd.NumDescriptors=slots_count*6;
        check(device->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&staged_rtv)));
        hd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;hd.NumDescriptors=descriptor_count;
        for(auto& heap:staged_srv)check(device->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&heap)));
        hd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_DSV;hd.NumDescriptors=1;
        check(device->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&staged_dsv)));
        staged_rtv_stride=device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        staged_srv_stride=device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        D3D12_HEAP_PROPERTIES hp{};hp.Type=D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC rd{};rd.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        rd.Width=extent;rd.Height=extent;rd.DepthOrArraySize=slots_count;rd.MipLevels=3;rd.SampleDesc.Count=1;
        rd.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;rd.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        for(unsigned c=0;c<2;++c) {
            rd.Format=format(c);
            check(device->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&rd,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,nullptr,IID_PPV_ARGS(&staged_colors[c])));
            for(unsigned slot=0;slot<slots_count;++slot)for(unsigned m=0;m<3;++m) {
                D3D12_RENDER_TARGET_VIEW_DESC rv{};rv.Format=rd.Format;rv.ViewDimension=D3D12_RTV_DIMENSION_TEXTURE2DARRAY;
                rv.Texture2DArray.MipSlice=m;rv.Texture2DArray.FirstArraySlice=slot;rv.Texture2DArray.ArraySize=1;
                auto target=staged_rtv->GetCPUDescriptorHandleForHeapStart();
                target.ptr+=SIZE_T((slot*3+m)*2+c)*staged_rtv_stride;
                device->CreateRenderTargetView(staged_colors[c].Get(),&rv,target);
            }
            for(unsigned frame=0;frame<2;++frame) {
                D3D12_SHADER_RESOURCE_VIEW_DESC sv{};sv.Format=rd.Format;sv.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
                sv.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                sv.Texture2DArray.MipLevels=3;sv.Texture2DArray.ArraySize=slots_count;
                auto sh=staged_srv[frame]->GetCPUDescriptorHandleForHeapStart();sh.ptr+=SIZE_T(c)*staged_srv_stride;
                device->CreateShaderResourceView(staged_colors[c].Get(),&sv,sh);
                for(unsigned slot=0;slot<slots_count;++slot)for(unsigned m=0;m<2;++m) {
                    sv.Texture2DArray.MostDetailedMip=m;sv.Texture2DArray.MipLevels=1;
                    sv.Texture2DArray.FirstArraySlice=slot;sv.Texture2DArray.ArraySize=1;
                    sh=staged_srv[frame]->GetCPUDescriptorHandleForHeapStart();sh.ptr+=SIZE_T(3+(slot*2+m)*3+c)*staged_srv_stride;
                    device->CreateShaderResourceView(staged_colors[c].Get(),&sv,sh);
                }
            }
        }
        rd.DepthOrArraySize=1;rd.MipLevels=1;rd.Format=DXGI_FORMAT_D32_FLOAT_S8X24_UINT;rd.Flags=D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
        D3D12_CLEAR_VALUE clear{};clear.Format=rd.Format;clear.DepthStencil.Depth=1;
        check(device->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&rd,D3D12_RESOURCE_STATE_DEPTH_WRITE,&clear,IID_PPV_ARGS(&staged_depth)));
        device->CreateDepthStencilView(staged_depth.Get(),nullptr,staged_dsv->GetCPUDescriptorHandleForHeapStart());
        hp.Type=D3D12_HEAP_TYPE_UPLOAD;rd={};rd.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        rd.Height=1;rd.DepthOrArraySize=1;rd.MipLevels=1;rd.SampleDesc.Count=1;rd.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        for(unsigned frame=0;frame<2;++frame) {
            rd.Width=UINT64(slots_count+3)*256;
            check(device->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&rd,D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&staged_constants[frame])));
            rd.Width=3*table_side*table_side*4;
            check(device->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&rd,D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&staged_metadata[frame])));
            D3D12_SHADER_RESOURCE_VIEW_DESC sv{};sv.Format=DXGI_FORMAT_R32_TYPELESS;sv.ViewDimension=D3D12_SRV_DIMENSION_BUFFER;
            sv.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;sv.Buffer.NumElements=3*table_side*table_side;
            sv.Buffer.Flags=D3D12_BUFFER_SRV_FLAG_RAW;
            auto sh=staged_srv[frame]->GetCPUDescriptorHandleForHeapStart();sh.ptr+=2*staged_srv_stride;
            device->CreateShaderResourceView(staged_metadata[frame].Get(),&sv,sh);
            for(unsigned i=0;i<slots_count*2;++i) {
                sh=staged_srv[frame]->GetCPUDescriptorHandleForHeapStart();sh.ptr+=SIZE_T(3+i*3+2)*staged_srv_stride;
                device->CreateShaderResourceView(nullptr,&sv,sh);
            }
        }
        // All allocations succeeded. ComPtr moves cannot fail.
        colors=std::move(staged_colors);
        constants=std::move(staged_constants);
        metadata=std::move(staged_metadata);
        depth=std::move(staged_depth);
        srv=std::move(staged_srv);
        rtv=std::move(staged_rtv);
        dsv=std::move(staged_dsv);
        rtv_stride=staged_rtv_stride;
        srv_stride=staged_srv_stride;

    }
    std::array<D3D12_CPU_DESCRIPTOR_HANDLE,2> targets(unsigned slot,unsigned mip) const {
        auto h=rtv->GetCPUDescriptorHandleForHeapStart();h.ptr+=SIZE_T((slot*3+mip)*2)*rtv_stride;return {h,{h.ptr+rtv_stride}};
    }
    void transition(ID3D12GraphicsCommandList* list,unsigned slot,unsigned mip,bool write) {
        std::array<D3D12_RESOURCE_BARRIER,2> b{};
        for(unsigned i=0;i<2;++i) {b[i].Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            b[i].Transition={colors[i].Get(),slot*3+mip,write?D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE:D3D12_RESOURCE_STATE_RENDER_TARGET,
                write?D3D12_RESOURCE_STATE_RENDER_TARGET:D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};}
        list->ResourceBarrier(2,b.data());
    }
    // Call only after current frame fence completion and after all CPU slot
    // invalidations. This snapshot is immutable until that frame completes.
    void prepare(unsigned frame,double camera_x,double camera_z) {
        void* data=nullptr;const D3D12_RANGE nr{0,0};check(constants[frame]->Map(0,&nr,&data));
        std::memset(data,0,SIZE_T(slots_count+3)*256);
        for(unsigned level=0;level<3;++level) {
            const float metres=float(plan.metres(level));
            auto* f=reinterpret_cast<float*>(static_cast<unsigned char*>(data)+level*256);
            f[0]=float(std::floor(camera_x/metres)-32)*metres;
            f[1]=float(std::floor(camera_z/metres)-32)*metres;
            f[2]=metres;f[3]=float(extent);f[4]=-65536;f[5]=65536;
            auto* u=reinterpret_cast<std::uint32_t*>(f+8);u[0]=level*table_side*table_side;u[1]=table_side;
        }
        for(unsigned i=0;i<slots_count;++i) {
            const auto& slot=plan.slots[i];if(!slot.assigned)continue;
            const float metres=float(plan.metres(slot.tile.level)),texel=metres/256.F;
            auto* f=reinterpret_cast<float*>(static_cast<unsigned char*>(data)+(i+3)*256);
            f[0]=float(slot.tile.x)*metres-32*texel;f[1]=float(slot.tile.z)*metres-32*texel;
            f[2]=metres+64*texel;f[3]=.5F/extent;f[4]=-65536;f[5]=65536;
        }
        constants[frame]->Unmap(0,nullptr);
        check(metadata[frame]->Map(0,&nr,&data));
        for(unsigned level=0;level<3;++level) {
            const auto words=plan.metadata(level,camera_x,camera_z);
            std::memcpy(static_cast<std::uint32_t*>(data)+level*table_side*table_side,words.data(),words.size()*4);
        }
        metadata[frame]->Unmap(0,nullptr);
    }
};
}
