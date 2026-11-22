#pragma once

#include "engine/core/log.h"
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <filesystem>
#include <fstream>
#include <source_location>
#include <span>
#include <unordered_map>
#include <vector>

namespace metroplex::graphics::dx12 {

// Optional driver cache only: every failure falls back to the original PSO
// creation. The file name hash is an index, never proof of key equality.
class Dx12PipelineCache {
    friend struct Dx12PipelineCacheTestAccess;
public:
    void clear() noexcept {
        roots_.clear();
        adapter_key_.clear();
        directory_.clear();
        initialized_ = false;
        initialized_luid_ = {};
        initialized_device_ = nullptr;
    }
private:
    using Bytes=std::vector<std::byte>;
    std::unordered_map<ID3D12RootSignature*,Bytes> roots_;
    Bytes adapter_key_;
    std::filesystem::path directory_;
    bool initialized_=false;
    LUID initialized_luid_{};
    ID3D12Device* initialized_device_=nullptr;
    static constexpr std::uint64_t maximum_file_bytes=64U*1024U*1024U;

    // Persist driver-specific PSOs by default; a rejected blob retries normal
    // creation. Shader/root/adapter/driver identities invalidate old entries.
    static bool enabled_by_flags(std::wstring_view enable,std::wstring_view disable) noexcept {
        return enable!=L"0" && disable!=L"1";
    }


    static void append(Bytes& out,const void* data,std::size_t size) {
        if(!size)return;
        const auto* first=static_cast<const std::byte*>(data);
        out.insert(out.end(),first,first+size);
    }
    template<class T> static void append(Bytes& out,const T& value) {
        append(out,&value,sizeof(value));
    }
    static std::uint64_t hash(std::span<const std::byte> bytes) noexcept {
        std::uint64_t value=14695981039346656037ULL;
        for(const auto byte:bytes) {value^=std::to_integer<unsigned char>(byte);value*=1099511628211ULL;}
        return value;
    }
    void initialize(ID3D12Device* device) {
        const auto luid=device->GetAdapterLuid();
        if(initialized_ && initialized_device_==device &&
            initialized_luid_.LowPart==luid.LowPart && initialized_luid_.HighPart==luid.HighPart)return;
        initialized_=true;initialized_device_=device;initialized_luid_=luid;
        adapter_key_.clear();directory_.clear();
        Microsoft::WRL::ComPtr<IDXGIFactory4> factory;
        Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
        if(FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) ||
            FAILED(factory->EnumAdapterByLuid(device->GetAdapterLuid(),IID_PPV_ARGS(&adapter))))return;
        DXGI_ADAPTER_DESC1 description{};
        LARGE_INTEGER driver{};
        if(FAILED(adapter->GetDesc1(&description)) ||
            FAILED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice),&driver)))return;
        append(adapter_key_,description.VendorId);append(adapter_key_,description.DeviceId);
        append(adapter_key_,description.SubSysId);append(adapter_key_,description.Revision);
        append(adapter_key_,description.AdapterLuid);append(adapter_key_,driver.QuadPart);
        std::array<wchar_t,32768> local{};
        const auto count=GetEnvironmentVariableW(L"LOCALAPPDATA",local.data(),static_cast<DWORD>(local.size()));
        if(!count || count>=local.size())return;
        directory_=std::filesystem::path(local.data())/L"Metroplex"/L"PipelineCacheV1";
        std::error_code error;
        std::filesystem::create_directories(directory_,error);
        if(error)directory_.clear();
    }
    Bytes key(const D3D12_GRAPHICS_PIPELINE_STATE_DESC& source) const {
        const auto root=roots_.find(source.pRootSignature);
        if(root==roots_.end() || root->second.empty())return {};
        Bytes result=adapter_key_;
        const std::uint32_t version=1U;append(result,version);
        append(result,root->second.size());append(result,root->second.data(),root->second.size());
        auto desc=source;
        desc.pRootSignature=nullptr;
        desc.VS.pShaderBytecode=desc.PS.pShaderBytecode=desc.DS.pShaderBytecode=
            desc.HS.pShaderBytecode=desc.GS.pShaderBytecode=nullptr;
        desc.InputLayout.pInputElementDescs=nullptr;
        desc.StreamOutput.pSODeclaration=nullptr;desc.StreamOutput.pBufferStrides=nullptr;
        desc.CachedPSO={};
        append(result,desc);
        for(const auto& shader:{source.VS,source.PS,source.DS,source.HS,source.GS})
            append(result,shader.pShaderBytecode,shader.BytecodeLength);
        for(UINT i=0;i<source.InputLayout.NumElements;++i) {
            auto element=source.InputLayout.pInputElementDescs[i];
            const auto* name=element.SemanticName; element.SemanticName=nullptr;
            append(result,element);
            const auto size=name?std::strlen(name)+1U:0U;
            append(result,size);append(result,name,size);
        }
        for(UINT i=0;i<source.StreamOutput.NumEntries;++i) {
            auto element=source.StreamOutput.pSODeclaration[i];
            const auto* name=element.SemanticName;element.SemanticName=nullptr;
            append(result,element);
            const auto size=name?std::strlen(name)+1U:0U;
            append(result,size);append(result,name,size);
        }
        append(result,source.StreamOutput.pBufferStrides,source.StreamOutput.NumStrides*sizeof(UINT));
        return result;
    }
    static Bytes read(const std::filesystem::path& path,const Bytes& key) {
        std::ifstream stream(path,std::ios::binary|std::ios::ate);
        if(!stream)return {};
        const auto size=stream.tellg();
        if(size<32 || static_cast<std::uint64_t>(size)>maximum_file_bytes)return {};
        stream.seekg(0);
        std::array<std::uint64_t,4> header{};
        stream.read(reinterpret_cast<char*>(header.data()),sizeof(header));
        if(!stream || header[0]!=0x3150435852544dULL || header[1]!=key.size() ||
            header[2]==0U || header[2]>maximum_file_bytes ||
            header[1]+header[2]+sizeof(header)!=static_cast<std::uint64_t>(size))return {};
        Bytes stored_key(key.size()),blob(static_cast<std::size_t>(header[2]));
        stream.read(reinterpret_cast<char*>(stored_key.data()),stored_key.size());
        if(!stream || stored_key!=key)return {};
        stream.read(reinterpret_cast<char*>(blob.data()),blob.size());
        if(!stream || hash(blob)!=header[3])return {};
        return blob;
    }
    static void write(const std::filesystem::path& path,const Bytes& key,ID3D12PipelineState* pso) {
        Microsoft::WRL::ComPtr<ID3DBlob> blob;
        if(FAILED(pso->GetCachedBlob(&blob)) || !blob || !blob->GetBufferSize() ||
            key.size()+blob->GetBufferSize()+32U>maximum_file_bytes)return;
        const auto bytes=std::span(static_cast<const std::byte*>(blob->GetBufferPointer()),blob->GetBufferSize());
        const std::array<std::uint64_t,4> header{0x3150435852544dULL,key.size(),bytes.size(),hash(bytes)};
        auto temporary=path;temporary+=L"."+std::to_wstring(GetCurrentProcessId())+L".tmp";
        std::ofstream stream(temporary,std::ios::binary|std::ios::trunc);
        if(!stream)return;
        stream.write(reinterpret_cast<const char*>(header.data()),sizeof(header));
        stream.write(reinterpret_cast<const char*>(key.data()),key.size());
        stream.write(reinterpret_cast<const char*>(bytes.data()),bytes.size());
        stream.close();
        if(stream)MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
        std::error_code ignored;std::filesystem::remove(temporary,ignored);
    }
public:
    HRESULT create_root(ID3D12Device* device,UINT node,const void* bytes,SIZE_T size,
        REFIID iid,void** output) {
        const auto result=device->CreateRootSignature(node,bytes,size,iid,output);
        if(SUCCEEDED(result) && output && *output && iid==__uuidof(ID3D12RootSignature)) {
            try {auto& stored=roots_[static_cast<ID3D12RootSignature*>(*output)];stored.clear();append(stored,bytes,size);}
            catch(...) {roots_.erase(static_cast<ID3D12RootSignature*>(*output));}
            // Cache bookkeeping must never block rendering.
        }
        return result;
    }
    HRESULT create_graphics(ID3D12Device* device,const D3D12_GRAPHICS_PIPELINE_STATE_DESC* source,
        REFIID iid,void** output,const std::source_location location=std::source_location::current()) {
        const auto started=std::chrono::steady_clock::now();
        Bytes identity,cached;
        std::filesystem::path path;
        std::array<wchar_t,3> enable_value{},disable_value{};
        const auto enable_size=GetEnvironmentVariableW(L"METROPLEX_ENABLE_PIPELINE_CACHE",
            enable_value.data(),static_cast<DWORD>(enable_value.size()));
        const auto disable_size=GetEnvironmentVariableW(L"METROPLEX_DISABLE_PIPELINE_CACHE",
            disable_value.data(),static_cast<DWORD>(disable_value.size()));
        const bool disabled=!enabled_by_flags(
            enable_size<enable_value.size() ? std::wstring_view(enable_value.data(),enable_size) : std::wstring_view{},
            disable_size<disable_value.size() ? std::wstring_view(disable_value.data(),disable_size) : std::wstring_view{});
        try {
            if(!disabled)initialize(device);
            if(!disabled && !directory_.empty() && source && !source->CachedPSO.CachedBlobSizeInBytes) {
                identity=key(*source);
                if(!identity.empty()) {
                    path=directory_/(std::to_wstring(hash(identity))+L".pso");
                    cached=read(path,identity);
                }
            }
        } catch(...) {cached.clear();identity.clear();path.clear();}
        auto desc=*source;
        if(!cached.empty())desc.CachedPSO={cached.data(),cached.size()};
        const auto create_started=std::chrono::steady_clock::now();
        auto result=device->CreateGraphicsPipelineState(&desc,iid,output);
        const bool retry=FAILED(result) && !cached.empty();
        if(retry)result=device->CreateGraphicsPipelineState(source,iid,output);
        const auto create_finished=std::chrono::steady_clock::now();
        if(SUCCEEDED(result) && (!cached.size() || retry) && !identity.empty() &&
            output && *output && iid==__uuidof(ID3D12PipelineState)) {
            try {write(path,identity,static_cast<ID3D12PipelineState*>(*output));}catch(...) {}
        }
        if (retry || create_finished-create_started>std::chrono::milliseconds(25))
        core::log_format(core::LogLevel::Info,
            "DX12 PSO: line={} key={} disabled={} hit={} retry={} lookup_ms={:.3f} create_ms={:.3f} total_ms={:.3f}",
            location.line(),hash(identity),disabled,!cached.empty()&&!retry,retry,
            std::chrono::duration<double,std::milli>(create_started-started).count(),
            std::chrono::duration<double,std::milli>(create_finished-create_started).count(),
            std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count());
        return result;
    }
};
} // namespace metroplex::graphics::dx12
