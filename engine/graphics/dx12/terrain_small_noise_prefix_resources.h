#pragma once
#include "engine/graphics/terrain_small_noise_prefix.h"
#include <d3d12.h>
#include <wrl/client.h>
#include <stdexcept>
#include <cstring>
#include <unordered_map>
#include <utility>
namespace metroplex::graphics::dx12 {
struct TerrainSmallNoisePrefixResources {
    template<class T>using Ptr=Microsoft::WRL::ComPtr<T>;
    TerrainSmallNoisePrefixPolicy policy;
    bool enabled=false;
    std::unordered_map<ID3D12PipelineState*,Ptr<ID3D12PipelineState>> pipelines;
    Ptr<ID3D12PipelineState> generate;
    static bool requested() {
        wchar_t value[3]{};
        return !(GetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_SMALL_NOISE_PREFIX",value,3)==1U && value[0]==L'0');
    }
    std::array<Ptr<ID3D12Resource>,2> targets,constants;
    Ptr<ID3D12DescriptorHeap> srv,rtv;
    static void check(HRESULT hr){if(FAILED(hr))throw std::runtime_error("terrain noise prefix resource failure");}
    void create(ID3D12Device* device) {
        // Keep PSOs/policy untouched and publish only complete, unsubmitted resources.
        if(targets[0])throw std::logic_error("terrain noise resources already created");
        std::array<Ptr<ID3D12Resource>,2> staged_targets,staged_constants;
        Ptr<ID3D12DescriptorHeap> staged_srv,staged_rtv;
        D3D12_DESCRIPTOR_HEAP_DESC heap{};heap.NumDescriptors=2;heap.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        check(device->CreateDescriptorHeap(&heap,IID_PPV_ARGS(&staged_rtv)));
        heap.NumDescriptors=3;heap.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        check(device->CreateDescriptorHeap(&heap,IID_PPV_ARGS(&staged_srv)));
        D3D12_HEAP_PROPERTIES props{};props.Type=D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC desc{};desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width=policy.extent;desc.Height=policy.extent;desc.DepthOrArraySize=1;desc.MipLevels=1;
        desc.SampleDesc.Count=1;desc.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        D3D12_SHADER_RESOURCE_VIEW_DESC view{};view.Format=desc.Format;view.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
        view.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;view.Texture2D.MipLevels=1;
        auto rh=staged_rtv->GetCPUDescriptorHandleForHeapStart();auto sh=staged_srv->GetCPUDescriptorHandleForHeapStart();
        for(auto& target:staged_targets) {
            check(device->CreateCommittedResource(&props,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                nullptr,IID_PPV_ARGS(&target)));
            device->CreateRenderTargetView(target.Get(),nullptr,rh);device->CreateShaderResourceView(target.Get(),&view,sh);
            rh.ptr+=device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
            sh.ptr+=device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        }
        // root10 spans three descriptors; the unused third entry is defined.
        device->CreateShaderResourceView(nullptr,&view,sh);
        props.Type=D3D12_HEAP_TYPE_UPLOAD;desc={};desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width=256;desc.Height=1;desc.DepthOrArraySize=1;desc.MipLevels=1;desc.SampleDesc.Count=1;desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        for(auto& cb:staged_constants)check(device->CreateCommittedResource(&props,D3D12_HEAP_FLAG_NONE,&desc,
            D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&cb)));
        // Failure before here destroys only the local partial allocation.
        targets=std::move(staged_targets);
        constants=std::move(staged_constants);
        srv=std::move(staged_srv);
        rtv=std::move(staged_rtv);

    }
    void prepare(unsigned frame) {
        struct Constants {float grid[4];std::uint32_t address[4];};
        const Constants data{{policy.origin[0],policy.origin[1],policy.spacing,float(policy.extent)},
            {std::uint32_t(policy.seed)^std::uint32_t(policy.seed>>32),1U,0U,0U}};
        const D3D12_RANGE no_read{0,0};void* mapped=nullptr;
        check(constants.at(frame)->Map(0,&no_read,&mapped));std::memcpy(mapped,&data,sizeof(data));constants[frame]->Unmap(0,nullptr);
    }
    void transition(ID3D12GraphicsCommandList* list,bool write) {
        std::array<D3D12_RESOURCE_BARRIER,2> barriers{};
        for(unsigned i=0;i<2;++i) {
            auto& b=barriers[i];b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            b.Transition={targets[i].Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                write?D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE:D3D12_RESOURCE_STATE_RENDER_TARGET,
                write?D3D12_RESOURCE_STATE_RENDER_TARGET:D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
        }
        list->ResourceBarrier(2,barriers.data());
    }
};
}
