#include "engine/graphics/dx12/dx12_pipeline_cache.h"
#include <iostream>

namespace metroplex::graphics::dx12 {
struct Dx12PipelineCacheTestAccess {
    static int run() {
        struct FlagCase {std::wstring_view enable,disable;bool expected;};
        const FlagCase flags[]{
            {L"",L"",false}, {L"0",L"",false}, {L"1",L"",true},
            {L"",L"1",false}, {L"1",L"1",false}, {L"1",L"0",true},
            {L"true",L"",false}, {L"01",L"",false}, {L"1 ",L"",false},
            {L"1",L"true",true}};
        for(const auto& test:flags)
            if(Dx12PipelineCache::enabled_by_flags(test.enable,test.disable)!=test.expected)return 12;
        Dx12PipelineCache cache;
        auto* root=reinterpret_cast<ID3D12RootSignature*>(std::uintptr_t{1});
        cache.roots_[root]={std::byte{1},std::byte{2}};
        cache.adapter_key_={std::byte{3}};
        std::array<std::byte,3> shader{std::byte{4},std::byte{5},std::byte{6}};
        D3D12_INPUT_ELEMENT_DESC element{"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0,
            D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0};
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature=root;desc.VS={shader.data(),shader.size()};
        desc.InputLayout={&element,1};desc.SampleDesc.Count=1;
        const auto key=cache.key(desc);
        // Relocating immutable shader/layout/semantic memory is not a miss.
        auto moved_shader=shader;
        std::string moved_semantic="POSITION";
        auto moved_element=element;moved_element.SemanticName=moved_semantic.c_str();
        auto moved=desc;moved.VS.pShaderBytecode=moved_shader.data();moved.InputLayout.pInputElementDescs=&moved_element;
        if(cache.key(moved)!=key)return 1;
        moved_shader[0]=std::byte{7};if(cache.key(moved)==key)return 2;
        moved_shader=shader;moved_element.SemanticIndex=1;if(cache.key(moved)==key)return 3;
        moved_element.SemanticIndex=0;moved.DepthStencilState.DepthFunc=D3D12_COMPARISON_FUNC_ALWAYS;
        if(cache.key(moved)==key)return 4;
        cache.roots_[root][0]=std::byte{8};if(cache.key(desc)==key)return 5;
        cache.roots_[root][0]=std::byte{1};cache.adapter_key_[0]=std::byte{9};
        if(cache.key(desc)==key)return 6;
        const auto path=std::filesystem::temp_directory_path()/
            (L"metroplex-pso-contract-"+std::to_wstring(GetCurrentProcessId())+L".bin");
        const std::vector<std::byte> blob{std::byte{10},std::byte{11}};
        const auto save=[&](std::uint64_t checksum,bool truncate=false) {
            std::ofstream out(path,std::ios::binary|std::ios::trunc);
            const std::array<std::uint64_t,4> header{0x3150435852544dULL,key.size(),blob.size(),checksum};
            out.write(reinterpret_cast<const char*>(header.data()),sizeof(header));
            out.write(reinterpret_cast<const char*>(key.data()),key.size());
            if(!truncate)out.write(reinterpret_cast<const char*>(blob.data()),blob.size());
        };
        save(cache.hash(blob));
        if(cache.read(path,key)!=blob)return 7;
        auto wrong_key=key;wrong_key.back()^=std::byte{1};
        if(!cache.read(path,wrong_key).empty())return 8;
        save(cache.hash(blob)^1U);if(!cache.read(path,key).empty())return 9;
        save(cache.hash(blob),true);if(!cache.read(path,key).empty())return 10;
        std::error_code ignored;std::filesystem::remove(path,ignored);
        if(!cache.read(path,key).empty())return 11;
        return 0;
    }
};
}
int main() {
    const auto result=metroplex::graphics::dx12::Dx12PipelineCacheTestAccess::run();
    if(result)std::cerr<<"pipeline cache contract failed: "<<result<<'\n';
    return result;
}
