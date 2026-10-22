#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <cstdint>
namespace metroplex::assets::reference_batch::target_0014 {
inline void apply_worker_v1(AssetDocument& document, bool distant) {
    // Frozen BATCH107 baseline only; runtime identity, mesh lettering and semantics remain intact.
    auto paint=[&](std::size_t slot,std::array<float,4> color,const char* texture) {
        if(slot>=document.materials.size())return;
        auto update=[&](AssetMaterialSlot& m){m.base_color=color;if(texture)m.texture=texture;};
        update(document.materials[slot]);
        for(auto& a:document.appearances)for(auto& v:a.overrides)if(v.slot==slot)update(v.material);
    };

    auto scale=[&](std::size_t slot,float value){
        document.materials[slot].texture_scale_m=value;
        for(auto& a:document.appearances)for(auto& v:a.overrides)if(v.slot==slot)v.material.texture_scale_m=value;
    };

    // Reference facade is fine beige ceramic, not featureless limestone.
    paint(0,{.94F,.88F,.76F,1.F},"commercial_square_tile_offwhite_v01");
    paint(25,{.87F,.83F,.74F,1.F},"commercial_square_tile_offwhite_v01");
    scale(0,4.F);scale(25,4.F);
    // Keep existing pale concrete fins, roof, navy signs and imported lettering.
    (void)distant;

}
}

// Integrator correction: extended repeating tiles use the renderer's explicit
// material family. Preserve original material slots/names and appearance IDs;
// remap the changed facade into new correctly classified slots, not a limit change.
namespace metroplex::assets::reference_batch::target_0014 {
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
 {
 const std::uint16_t old_slot=25;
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
 // Local reference review v2: the sales proxy's blue front material reads as
 // continuous glazing. Preserve the proxy IDs/names/operating markers and the
 // existing slots, but assign its exterior faces the opaque ceramic facade.
 // Ground display glazing and upper restaurant glazing remain untouched.
 const auto ceramic=static_cast<std::uint16_t>(base_materials.size());
 for(auto& o:d.objects)if(o.name.starts_with("Department sales room proxy") &&
     o.position[1]>5.F && o.position[1]<26.F)
  for(auto& face:o.face_materials)if(face==21)face=ceramic;

}
}
