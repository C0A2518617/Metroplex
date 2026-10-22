#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0027 {
inline void apply_worker_v1(AssetDocument& document,bool distant) {
    // Runtime UUID verified against frozen source and TARGET; exported project UUID is not used.
    if(document.id!=make_test_asset_uuid(0x47524F5741424C45ULL+27ULL))return;
    const auto before_materials=document.materials;
    // Frozen target near/far input only; retain IDs, names, provenance and semantic material names.
    if(document.materials.size()>0U) document.materials[0].base_color={0.98F,0.96F,0.88F,1.0F};
    if(document.materials.size()>1U) document.materials[1].base_color={0.56F,0.48F,0.43F,1.0F};
    if(document.materials.size()>2U) document.materials[2].base_color={0.76F,0.89F,0.82F,1.0F};
    if(document.materials.size()>3U) document.materials[3].base_color={0.24F,0.22F,0.2F,1.0F};
    if(document.materials.size()>4U) document.materials[4].base_color={0.52F,0.68F,0.68F,1.0F};
    if(document.materials.size()>0U) document.materials[0].texture="commercial_square_tile_offwhite_v01";
    if(document.materials.size()>0U) document.materials[0].texture_scale_m=1.5F;
    // Preserve each appearance's RGB offset while applying the target correction.
    // Window textures, alpha, emission and semantic names remain intact.
    for(auto& appearance:document.appearances)for(auto& override_material:appearance.overrides) {
        const auto slot=override_material.slot;
        if(slot>=before_materials.size() || slot>=document.materials.size())continue;
        const auto& before=before_materials[slot];const auto& after=document.materials[slot];
        for(std::size_t channel=0;channel<3U;++channel)
            override_material.material.base_color[channel]=std::clamp(
                override_material.material.base_color[channel]+after.base_color[channel]-before.base_color[channel],0.0F,1.0F);
        if(before.texture!=after.texture)override_material.material.texture=after.texture;
        if(before.texture_scale_m!=after.texture_scale_m)override_material.material.texture_scale_m=after.texture_scale_m;
    }
    (void)distant;
}
}

// Integrator correction: extended repeating tiles use the renderer's explicit
// material family. Preserve original material slots/names and appearance IDs;
// remap the changed facade into new correctly classified slots, not a limit change.
namespace metroplex::assets::reference_batch::target_0027 {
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
