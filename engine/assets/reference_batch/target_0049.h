#pragma once
#include "engine/assets/asset_builder.h"
namespace metroplex::assets::reference_batch::target_0049 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.name!="Sakura Shotengai Residences" || document.materials.size()<27U) return;
    // Local albedo corrections; preserve texture identity, emission and semantic names.
    const auto finish=[](AssetMaterialSlot& material,std::size_t slot) {
        switch(slot) {
        case 0U: material.base_color={0.93F,0.9F,0.82F,1.0F}; break;
        case 23U: material.base_color={0.71F,0.72F,0.69F,1.0F}; material.texture="wall_small_tile_japan_02"; material.texture_scale_m=1.2F; break;
        case 2U: material.base_color={0.59F,0.59F,0.56F,1.0F}; break;
        case 24U: material.base_color={0.48F,0.37F,0.44F,1.0F}; break;
        default: break;
        }
    };
    for(std::size_t slot=0;slot<document.materials.size();++slot) finish(document.materials[slot],slot);
    for(auto& appearance:document.appearances)
        for(auto& entry:appearance.overrides) finish(entry.material,entry.slot);
    for(auto& item:document.objects) if(item.name=="Shop deep supported fabric canopy") { item.face_materials={26U,26U,26U,26U,26U,26U}; }
    for(auto& item:document.objects) if(item.name=="Residential solid balcony parapet") { item.face_materials={23U,23U,23U,23U,23U,23U}; }
    const auto ceramic=static_cast<std::uint16_t>(document.materials.size());
    auto fine_tile=document.materials[23];
    fine_tile.name="Commercial repeating texture: Sakura fine cool balcony ceramic";
    fine_tile.texture="commercial_square_tile_offwhite_v01";fine_tile.texture_scale_m=1.28F;
    fine_tile.base_color={.66F,.69F,.72F,1.F};fine_tile.roughness=.76F;
    document.materials.push_back(fine_tile);
    for(auto& item:document.objects)if(item.name=="Residential solid balcony parapet")item.face_materials[0]=ceramic;
    for(auto& appearance:document.appearances){
        AssetAppearanceMaterialOverride entry;entry.slot=ceramic;entry.material=fine_tile;
        appearance.overrides.push_back(entry);
    }
    if(distant) return;
    if(document.objects.size()+1U>512U) return;
    std::uint32_t next_id=1U;
    for(const auto& item:document.objects) if(item.id>=next_id) next_id=item.id+1U;
    // Near-only reference silhouette details, clear of all public/service approaches.
    { AssetObject item; item.id=next_id++;
      item.name="Detail Reference batch Sakura split fabric valance"; item.kind=AssetObjectKind::Box;
      item.position={-4.24F,2.28F,6.16F}; item.dimensions={1.09F,0.46F,0.018F};
      item.rotation_degrees={0.0F,0.0F,0.0F};
      item.face_materials={24U,24U,24U,24U,24U,24U};
      item.array_count={5U,1U,1U};
      item.array_spacing={1.16F,0.0F,0.0F}; item.segments=12U;
      document.objects.push_back(item); }
    // Pass05 bounded reference detail.
    if(document.objects.size()+1U>512U)return;
    for(auto& item:document.objects){
        if(item.name=="Detail roof safety railing post"){item.array_count={33U,1U,1U};item.array_spacing={.30625F,0,0};}
        if(item.name=="Detail roof safety railing side post"){item.array_count={1U,1U,27U};item.array_spacing={0,0,.30714F};item.position[2]=-4.59F;}
    }

}
}
