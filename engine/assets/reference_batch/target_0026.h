#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0026 {
inline void apply_worker_v1(AssetDocument& document,bool distant) {
    if(document.id!=make_test_asset_uuid(0x47524F5741424C45ULL+26ULL))return;
    if(document.materials.size()<11U)return;
    const auto finish=[](AssetMaterialSlot& m,std::uint16_t slot){
        if(slot==0U){m.texture="commercial_square_tile_offwhite_v01";m.base_color={.88F,.87F,.83F,1};m.texture_scale_m=3.2F;m.roughness=.84F;}
        if(slot==1U){m.base_color={.56F,.43F,.35F,1};}
        if(slot==2U){m.base_color={.39F,.40F,.41F,1};}
        if(slot==3U){m.base_color={.61F,.63F,.61F,1};}
    };
    const auto original_materials=document.materials;
    for(std::uint16_t i=0;i<11U;++i)finish(document.materials[i],i);
    for(auto& a:document.appearances)for(auto& o:a.overrides){
        const auto before=o.material.base_color;finish(o.material,o.slot);
        if(o.slot<original_materials.size())for(std::size_t c=0;c<3;++c)
            o.material.base_color[c]=std::clamp(o.material.base_color[c]+before[c]-original_materials[o.slot].base_color[c],0.F,1.F);
    }
    auto mid=document.materials[0];mid.name="Reference warm middle storey small tile";
    mid.base_color={.77F,.72F,.64F,1};
    const auto mid_slot=static_cast<std::uint16_t>(document.materials.size());document.materials.push_back(mid);
    for(auto& o:document.objects){
        // Preserve all apertures and arrays; only intermediate storeys are warm tile.
        if(o.position[1]>3.4F && o.position[1]<10.F)
            for(auto& m:o.face_materials)if(m==0U)m=mid_slot;
    }
    (void)distant;
}
}

// Integrator correction: extended repeating tiles use the renderer's explicit
// material family. Preserve original material slots/names and appearance IDs;
// remap the changed facade into new correctly classified slots, not a limit change.
namespace metroplex::assets::reference_batch::target_0026 {
inline void apply(AssetDocument& d,bool distant) {
 const auto base_materials=d.materials;const auto base_appearances=d.appearances;
 apply_worker_v1(d,distant);
 for(std::size_t k=base_materials.size();k<d.materials.size();++k)
  if(d.materials[k].texture=="commercial_square_tile_offwhite_v01" && !d.materials[k].name.starts_with("Commercial repeating texture: "))
   d.materials[k].name="Commercial repeating texture: "+d.materials[k].name;
 {
 const std::uint16_t old_slot=0;
 auto m=d.materials.at(old_slot);m.name="Commercial repeating texture: "+m.name;
 const auto new_slot=static_cast<std::uint16_t>(d.materials.size());d.materials.push_back(m);
 d.materials[old_slot]=base_materials.at(old_slot);
 for(auto& object:d.objects)for(auto& face:object.face_materials)if(face==old_slot)face=new_slot;
 for(std::size_t a=0;a<d.appearances.size();++a){
  const auto old_count=base_appearances.at(a).overrides.size();
  for(std::size_t k=0;k<old_count;++k)if(d.appearances[a].overrides[k].slot==old_slot){
   auto v=d.appearances[a].overrides[k];v.slot=new_slot;v.material.name=m.name;
   d.appearances[a].overrides[k]=base_appearances[a].overrides[k];
   d.appearances[a].overrides.push_back(v);
  }
 }
 }
}
}
