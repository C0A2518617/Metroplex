#pragma once
#include "engine/assets/asset_builder.h"
namespace metroplex::assets::reference_batch::target_0056_pass08_v2 {
inline void apply(AssetDocument& d,bool distant) {
    const AssetUuid expected{{0x41424c7dU,0x47524f57U,0x13eb5b55U,0x820e0504U}};
    if(d.id!=expected||d.materials.size()<29U)return;
    std::size_t cap=d.materials.size();
    for(std::size_t i=0;i<d.materials.size();++i)
        if(d.materials[i].name=="Reference Mugi rounded ridge ceramic"){if(cap!=d.materials.size())return;cap=i;}
    if(cap==d.materials.size())return;
    bool owns=false;for(const auto& o:d.objects)if(o.name=="Bakery ridge cap")
        for(const auto slot:o.face_materials)if(slot==cap)owns=true;
    if(!owns)return;
    const auto finish=[](AssetMaterialSlot& m){
        // Tile-image multiplication made v1 a dark line against the roof slopes.
        // Keep cylinder UV/shape and use a measured, neutral untextured cap finish.
        m.texture.clear();m.base_color[0]=.19F;m.base_color[1]=.21F;m.base_color[2]=.24F;
    };
    finish(d.materials[cap]);
    for(auto& a:d.appearances)for(auto& v:a.overrides)if(v.slot==cap)finish(v.material);
    (void)distant;
}
}
