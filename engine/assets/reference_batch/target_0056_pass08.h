#pragma once
#include "engine/assets/asset_builder.h"
namespace metroplex::assets::reference_batch::target_0056_pass08 {
inline void apply(AssetDocument& d,bool distant) {
    const AssetUuid expected{{0x41424c7dU,0x47524f57U,0x13eb5b55U,0x820e0504U}};
    if(d.id!=expected||d.materials.size()<29U||d.materials[1].texture!="roof_kawara_weathered_japan_02")return;
    // Near cap is28; inherited Far opaque storefront is28 and Far cap is29.
    // Resolve the cap semantically instead of recoloring Far storefront by index.
    std::size_t cap=d.materials.size();
    for(std::size_t i=0;i<d.materials.size();++i)
        if(d.materials[i].name=="Reference Mugi rounded ridge ceramic"){if(cap!=d.materials.size())return;cap=i;}
    if(cap==d.materials.size())return;
    bool owns=false;
    for(const auto& o:d.objects)if(o.name=="Bakery ridge cap")
        for(const auto slot:o.face_materials)if(slot==cap)owns=true;
    if(!owns)return;
    const auto finish=[](AssetMaterialSlot& m,const AssetMaterialSlot& roof){
        m.texture=roof.texture;m.texture_scale_m=roof.texture_scale_m;
        for(unsigned c=0;c<3U;++c)m.base_color[c]=roof.base_color[c];
    };
    finish(d.materials[cap],d.materials[1]);
    for(auto& a:d.appearances){
        const AssetMaterialSlot* roof=&d.materials[1];
        for(const auto& v:a.overrides)if(v.slot==1U)roof=&v.material;
        for(auto& v:a.overrides)if(v.slot==cap)finish(v.material,*roof);
    }
    // All original geometry, cylinder UV, alpha/emission and material semantics stay.
    (void)distant;
}
}
