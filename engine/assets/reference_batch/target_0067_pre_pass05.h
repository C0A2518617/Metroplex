#pragma once
#include "engine/assets/asset_builder.h"
namespace metroplex::assets::reference_batch::target_0067_pre_pass05 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.name!="Sakura Three Shop Row" || document.materials.size()<31U) return;
    // Local albedo corrections; preserve texture identity, emission and semantic names.
    const auto finish=[](AssetMaterialSlot& material,std::size_t slot) {
        switch(slot) {
        case 0U: material.base_color={0.98F,0.77F,0.52F,1.0F}; material.texture="wooddeck_used"; material.texture_scale_m=1.2F; break;
        case 1U: material.base_color={0.51F,0.49F,0.48F,1.0F}; material.texture_scale_m=4.4F; break;
        case 22U: material.base_color={0.28F,0.29F,0.28F,1.0F}; material.texture="wooddeck_used"; material.texture_scale_m=1.3F; break;
        case 19U: material.base_color={0.88F,0.69F,0.47F,1.0F}; break;
        default: break;
        }
    };
    for(std::size_t slot=0;slot<document.materials.size();++slot) finish(document.materials[slot],slot);
    for(auto& appearance:document.appearances)
        for(auto& entry:appearance.overrides) finish(entry.material,entry.slot);
    for(auto& item:document.objects) if(item.name=="Row upper rear rooms") { item.face_materials={22U,22U,22U,22U,22U,22U}; }
    for(auto& item:document.objects) if(item.name=="Row upper aluminum sill") { item.face_materials={19U,19U,19U,19U,19U,19U}; }
    for(auto& item:document.objects) if(item.name=="Row upper sash upright") { item.face_materials={19U,19U,19U,19U,19U,19U}; }
    (void)distant;
}
}
