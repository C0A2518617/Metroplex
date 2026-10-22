#pragma once
#include "engine/assets/asset_builder.h"
namespace metroplex::assets::reference_batch::target_0092_pass08_v2 {
inline void apply(AssetDocument& d,bool distant) {
    const AssetUuid expected{{0x41424ca1U,0x47524f57U,0x53b87959U,0x820e0504U}};
    if(d.id!=expected||d.materials.size()<27U||d.materials[16].name!="Reference aged timber joinery"||
        d.materials[16].texture!="japan_house_refine_door_oak_v01")return;
    unsigned fascia=0;for(const auto& o:d.objects)if(o.name.starts_with("B107 cleaner upper timber "))++fascia;
    if(fascia!=4U)return;
    const auto finish=[](AssetMaterialSlot& m){
        // Fixed values derived from the two source images' linear RGB means.
        // No repeated gain: every application gives the same bounded tint.
        m.base_color[0]=1.F;m.base_color[1]=1.F;m.base_color[2]=.85F;
    };
    finish(d.materials[16]);
    for(auto& a:d.appearances)for(auto& v:a.overrides)if(v.slot==16U)finish(v.material);
    (void)distant;
}
}
