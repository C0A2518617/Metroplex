#pragma once
#include "engine/assets/asset_builder.h"
namespace metroplex::assets::reference_batch::target_0074_pre_pass05 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.name!="Koyo Dining & Entertainment Tower" || document.materials.size()<23U) return;
    // Local albedo corrections; preserve texture identity, emission and semantic names.
    const auto finish=[](AssetMaterialSlot& material,std::size_t slot) {
        switch(slot) {
        case 0U: material.base_color={0.66F,0.63F,0.56F,1.0F}; break;
        case 2U: material.base_color={0.56F,0.54F,0.49F,1.0F}; break;
        case 17U: material.base_color={0.3F,0.13F,0.17F,1.0F}; break;
        case 18U: material.base_color={0.6F,0.53F,0.39F,1.0F}; break;
        case 22U: material.base_color={0.72F,0.66F,0.55F,1.0F}; break;
        default: break;
        }
    };
    for(std::size_t slot=0;slot<document.materials.size();++slot) finish(document.materials[slot],slot);
    for(auto& appearance:document.appearances)
        for(auto& entry:appearance.overrides) finish(entry.material,entry.slot);
    (void)distant;
}
}
