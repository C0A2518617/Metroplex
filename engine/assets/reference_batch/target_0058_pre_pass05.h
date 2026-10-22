#pragma once
#include "engine/assets/asset_builder.h"
namespace metroplex::assets::reference_batch::target_0058_pre_pass05 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.name!="Mitsuba Department Store" || document.materials.size()<27U) return;
    // Local albedo corrections; preserve texture identity, emission and semantic names.
    const auto finish=[](AssetMaterialSlot& material,std::size_t slot) {
        switch(slot) {
        case 0U: material.base_color={0.89F,0.83F,0.71F,1.0F}; break;
        case 2U: material.base_color={0.58F,0.58F,0.55F,1.0F}; break;
        case 24U: material.base_color={0.44F,0.3F,0.39F,1.0F}; break;
        default: break;
        }
    };
    for(std::size_t slot=0;slot<document.materials.size();++slot) finish(document.materials[slot],slot);
    for(auto& appearance:document.appearances)
        for(auto& entry:appearance.overrides) finish(entry.material,entry.slot);
    for(auto& item:document.objects) if(item.name=="Detail roof safety railing post") { item.array_count={33U,1U,1U}; item.array_spacing={0.61875F,0.0F,0.0F}; }
    for(auto& item:document.objects) if(item.name=="Detail independent split noren curtain") { item.face_materials={24U,24U,24U,24U,24U,24U}; }
    (void)distant;
}
}
