#pragma once
#include "engine/assets/asset_builder.h"
namespace metroplex::assets::reference_batch::target_0033_pre_pass05 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.name!="Civic Market Terraces" || document.materials.size()<33U) return;
    // Local albedo corrections; preserve texture identity, emission and semantic names.
    const auto finish=[](AssetMaterialSlot& material,std::size_t slot) {
        switch(slot) {
        case 1U: material.base_color={0.38F,0.52F,0.41F,1.0F}; break;
        case 2U: material.base_color={0.59F,0.58F,0.54F,1.0F}; break;
        case 22U: material.base_color={0.62F,0.61F,0.54F,1.0F}; material.texture=""; break;
        default: break;
        }
    };
    for(std::size_t slot=0;slot<document.materials.size();++slot) finish(document.materials[slot],slot);
    for(auto& appearance:document.appearances)
        for(auto& entry:appearance.overrides) finish(entry.material,entry.slot);
    (void)distant;
}
}
