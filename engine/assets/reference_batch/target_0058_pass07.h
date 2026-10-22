#pragma once
#include "engine/assets/asset_builder.h"
namespace metroplex::assets::reference_batch::target_0058_pass07 {
inline void apply(AssetDocument& d,bool distant) {
    const AssetUuid expected{{0x41424c7fU,0x47524f57U,0x505a4ec7U,0x820e0504U}};
    if(d.id!=expected || d.name!="Mitsuba Department Store" || d.materials.size()<27U)return;
    // Delta on the frozen pass06 document; never reapply the previous leaf.
    for(const auto& o:d.objects)if(o.name=="Pass07 department side sale poster frame")return;
    std::uint64_t expanded=0;
    std::uint32_t next=1;
    for(const auto& o:d.objects){
        expanded+=std::uint64_t(o.array_count[0])*o.array_count[1]*o.array_count[2];
        if(o.id>=next)next=o.id+1;
    }
    if(d.objects.size()+2U>512U || expanded+4U>4096U)return;
    auto panel=[&](const char* label,float x,std::array<float,3> size,std::uint16_t material){
        AssetObject o;o.id=next++;o.name=label;o.position={x,9.525F,-2.10F};o.dimensions=size;
        o.face_materials.fill(material);o.array_count={1U,1U,2U};o.array_spacing={0,0,4.20F};
        d.objects.push_back(o);
    };
    // The reference's two small red posters occupy the central portions of the
    // third-floor side apertures, not the complete window or its meeting stile.
    // Retain the original glass/room proxy and all existing sign/OBJ text.
    panel("Pass07 department side sale poster frame",-10.035F,{.10F,1.30F,2.70F},21U);
    panel("Pass07 department side sale poster red face",-10.095F,{.016F,1.20F,2.60F},15U);
    // Identical small poster silhouettes persist on the existing public Far mass.
    // Both LODs reuse the same original 27 material slots, with no new emission.
    (void)distant;
}
}
