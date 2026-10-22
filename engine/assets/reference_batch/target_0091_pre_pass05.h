#pragma once
#include "engine/assets/asset_builder.h"
namespace metroplex::assets::reference_batch::target_0091_pre_pass05 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.name!="Nakamura Neighborhood Barber" || document.materials.size()<28U) return;
    // Local albedo corrections; preserve texture identity, emission and semantic names.
    const auto finish=[](AssetMaterialSlot& material,std::size_t slot) {
        switch(slot) {
        case 0U: material.base_color={0.92F,0.83F,0.68F,1.0F}; break;
        case 1U: material.base_color={0.23F,0.26F,0.27F,1.0F}; break;
        case 20U: material.base_color={0.32F,0.36F,0.38F,1.0F}; material.texture="roof_metal_folded_smallshop_02"; material.texture_scale_m=1.8F; break;
        default: break;
        }
    };
    for(std::size_t slot=0;slot<document.materials.size();++slot) finish(document.materials[slot],slot);
    for(auto& appearance:document.appearances)
        for(auto& entry:appearance.overrides) finish(entry.material,entry.slot);
    for(auto& item:document.objects) if(item.name=="Barber upper residence volume") { item.face_materials={20U,20U,20U,20U,20U,20U}; }
    for(auto& item:document.objects) if(item.name=="Reference barber residence framing") { item.face_materials={20U,20U,20U,20U,20U,20U}; }
    for(auto& item:document.objects) if(item.name=="Reference barber residence horizontal framing") { item.face_materials={20U,20U,20U,20U,20U,20U}; }
    if(distant) return;
    if(document.objects.size()+1U>512U) return;
    std::uint32_t next_id=1U;
    for(const auto& item:document.objects) if(item.id>=next_id) next_id=item.id+1U;
    // Near-only reference silhouette details, clear of all public/service approaches.
    { AssetObject item; item.id=next_id++;
      item.name="Detail Reference batch Nakamura supported timber sign surround"; item.kind=AssetObjectKind::Box;
      item.position={-0.2F,2.76F,2.9F}; item.dimensions={3.91F,0.57F,0.06F};
      item.rotation_degrees={0.0F,0.0F,0.0F};
      item.face_materials={18U,18U,18U,18U,18U,18U};
      item.array_count={1U,1U,1U};
      item.array_spacing={0.0F,0.0F,0.0F}; item.segments=12U;
      document.objects.push_back(item); }
}
}
