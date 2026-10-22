#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0078 {
inline void apply_worker_v1(AssetDocument& document,bool distant) {
    // Runtime UUID verified against frozen source and TARGET; exported project UUID is not used.
    if(document.id!=make_test_asset_uuid(0x47524F5741424C45ULL+78ULL))return;
    const auto before_materials=document.materials;
    // Frozen target near/far input only; retain IDs, names, provenance and semantic material names.
    if(document.materials.size()>0U) document.materials[0].base_color={0.92F,0.9F,0.86F,1.0F};
    if(document.materials.size()>1U) document.materials[1].base_color={0.78F,0.75F,0.69F,1.0F};
    if(document.materials.size()>2U) document.materials[2].base_color={0.25F,0.23F,0.21F,1.0F};
    if(document.materials.size()>3U) document.materials[3].base_color={0.88F,0.87F,0.83F,1.0F};
    if(document.materials.size()>1U) document.materials[1].texture="wall_mortar_light_01";
    if(document.materials.size()>1U) document.materials[1].texture_scale_m=2.0F;
    if(!document.materials.empty()) {
        const auto slot=static_cast<std::uint16_t>(document.materials.size());
        auto tile=document.materials[0];tile.name="Architectural reference lower warm small tile";
        tile.texture="commercial_square_tile_offwhite_v01";tile.texture_scale_m=2.0F;
        tile.base_color={.84F,.68F,.52F,1.0F};document.materials.push_back(tile);
        for(auto& o:document.objects)if(o.position[1]<5.4F && o.array_count[1]==1U)
            for(auto& face:o.face_materials)if(face==0U)face=slot;
    }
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

// Target-only explicit family for extended repeating tile; original slots,
// names and appearance overrides retained via clone/remap. No shared limits.
namespace metroplex::assets::reference_batch::target_0078 {
inline void apply(AssetDocument& d,bool distant) {
 const auto base_materials=d.materials;const auto base_appearances=d.appearances;
 apply_worker_v1(d,distant);
 const auto worker_count=d.materials.size();
 for(std::size_t k=0;k<worker_count;++k) {
  if(d.materials[k].texture!="commercial_square_tile_offwhite_v01" ||
      d.materials[k].name.starts_with("Commercial repeating texture: "))continue;
  const auto name="Commercial repeating texture: "+d.materials[k].name;
  if(k>=base_materials.size()) {
   d.materials[k].name=name;
   for(auto& a:d.appearances)for(auto& v:a.overrides)if(v.slot==k)v.material.name=name;
   continue;
  }
  auto m=d.materials[k];m.name=name;const auto slot=static_cast<std::uint16_t>(d.materials.size());d.materials.push_back(m);
  d.materials[k]=base_materials[k];
  for(auto& o:d.objects)for(auto& face:o.face_materials)if(face==k)face=slot;
  for(std::size_t a=0;a<d.appearances.size();++a) {
   const auto count=base_appearances.at(a).overrides.size();
   for(std::size_t v=0;v<count;++v)if(d.appearances[a].overrides[v].slot==k) {
    auto copy=d.appearances[a].overrides[v];copy.slot=slot;copy.material.name=name;
    d.appearances[a].overrides[v]=base_appearances[a].overrides[v];d.appearances[a].overrides.push_back(copy);
   }
  }
 }
}
}
