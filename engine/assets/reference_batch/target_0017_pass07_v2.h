#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0017_pass07_v2 {
// Delta on the frozen pass06 Near or public Far, never reapply target_0017.
inline void apply(AssetDocument& d, bool distant) {
    (void)distant;
    if(d.id.words!=std::array<std::uint32_t,4>{0x41424c56U,0x47524f57U,0xf977d026U,0x820e0504U}
       ||d.name!="Local Warehouse"||d.materials.size()!=24U)return;
    if(d.materials[22].name!="Warehouse reference staff notice enamel"
       ||d.materials[23].name!="Warehouse reference staff notice green band")return;
    const char* names[]={"Warehouse reference staff safety notice","Warehouse reference staff notice green header"};
    std::array<std::size_t,2> indices{};
    for(std::size_t n=0;n<2;++n){
        std::size_t count=0;
        for(std::size_t i=0;i<d.objects.size();++i)if(d.objects[i].name==names[n]){indices[n]=i;++count;}
        if(count!=1U||d.objects[indices[n]].position[0]!=5.12F)return;
    }
    const char* signNames[]={"Warehouse Japanese company plate","Warehouse reference thin fascia sign surround"};
    std::array<std::size_t,2> signIndices{};
    for(std::size_t n=0;n<2;++n){std::size_t count=0;
        for(std::size_t i=0;i<d.objects.size();++i)if(d.objects[i].name==signNames[n]){signIndices[n]=i;++count;}
        if(count!=1U)return;
    }
    if(d.objects[signIndices[0]].dimensions!=std::array<float,3>{10.2F,.52F,.045F}
       ||d.objects[signIndices[1]].dimensions!=std::array<float,3>{10.3F,.62F,.035F})return;
    // Existing 1024x256 artwork is mapped to unit UVs over the whole face.
    // 10.2/.52 stretches it 4.904x horizontally; 2.08/.52 restores 4:1.
    // Keep height, center, depth, texture/UV and literal identity unchanged.
    d.objects[signIndices[0]].dimensions[0]=2.08F;
    d.objects[signIndices[1]].dimensions[0]=2.18F; // Same .05m edge surround.
    // Reference: green emergency plate over THIS staff opening. Keep the
    // operating leaf parked behind the wall, the aperture and the track exact.
    auto& panel=d.objects[indices[0]];panel.position[0]=7.10F;panel.face_materials.fill(23U);
    auto& top=d.objects[indices[1]];top.position={7.10F,2.82F,3.56F};
    top.dimensions={.59F,.025F,.012F};top.face_materials.fill(22U);
    // White perimeter only. The original reference glyphs have no registered
    // matching texture; do not replace them with invented words or symbols.
    std::uint32_t next=1U;for(const auto& o:d.objects)next=std::max(next,o.id+1U);
    auto border=[&](const char* name,std::array<float,3> p,std::array<float,3> size){
        AssetObject o;o.id=next++;o.name=name;o.position=p;o.dimensions=size;
        o.face_materials.fill(22U);d.objects.push_back(o);
    };
    border("Pass07 warehouse emergency plate lower border",{7.10F,2.52F,3.56F},{.59F,.025F,.012F});
    border("Pass07 warehouse emergency plate left border",{6.8175F,2.67F,3.56F},{.025F,.30F,.012F});
    border("Pass07 warehouse emergency plate right border",{7.3825F,2.67F,3.56F},{.025F,.30F,.012F});
    // Lowest plate point y=2.495 > existing door-head top 2.30: 0.195m clear.
}
}
