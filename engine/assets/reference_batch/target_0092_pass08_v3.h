#pragma once
#include "engine/assets/asset_builder.h"
namespace metroplex::assets::reference_batch::target_0092_pass08_v3 {
inline void apply(AssetDocument& d,bool distant) {
    const AssetUuid expected{{0x41424ca1U,0x47524f57U,0x53b87959U,0x820e0504U}};
    if(d.id!=expected||d.materials.size()<27U||d.materials[16].name!="Reference aged timber joinery")return;
    unsigned fascia=0;
    for(const auto& o:d.objects){
        bool uses=false;for(auto s:o.face_materials)uses|=s==16U;
        if(uses){if(!o.name.starts_with("B107 cleaner upper timber ")||o.kind!=AssetObjectKind::Plane)return;++fascia;}
    }
    if(fascia!=4U)return;
    const auto finish=[](AssetMaterialSlot& m){
        // Restore P7 timber response; twice the original repeat density only on the four owned planes.
        m.texture="wooddeck_used";m.base_color[0]=.79F;m.base_color[1]=.66F;m.base_color[2]=.50F;
        m.texture_scale_m=.5F;
    };
    finish(d.materials[16]);
    for(auto& a:d.appearances)for(auto& v:a.overrides)if(v.slot==16U)finish(v.material);
    (void)distant;
}
}
