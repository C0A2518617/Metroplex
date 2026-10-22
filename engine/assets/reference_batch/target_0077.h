#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0077 {
inline void apply_worker_v1(AssetDocument& document,bool distant) {
    if(document.id!=make_test_asset_uuid(0x47524F5741424C45ULL+77ULL))return;
    if(document.materials.size()<12U)return;
    const auto finish=[](AssetMaterialSlot& m,std::uint16_t slot){
        if(slot==0U){m.texture="commercial_square_tile_offwhite_v01";m.base_color={.90F,.88F,.81F,1};m.texture_scale_m=3.2F;}
        if(slot==1U){m.base_color={.50F,.44F,.37F,1};}
        if(slot==2U){m.base_color={.34F,.32F,.28F,1};}
        if(slot==3U){m.base_color={.44F,.45F,.44F,1};}
        if(slot==4U){m.base_color={.28F,.39F,.42F,m.base_color[3]};}
    };
    const auto original_materials=document.materials;
    for(std::uint16_t i=0;i<12U;++i)finish(document.materials[i],i);
    for(auto& a:document.appearances)for(auto& o:a.overrides){
        const auto before=o.material.base_color;finish(o.material,o.slot);
        if(o.slot<original_materials.size())for(std::size_t c=0;c<3;++c)
            o.material.base_color[c]=std::clamp(o.material.base_color[c]+before[c]-original_materials[o.slot].base_color[c],0.F,1.F);
    }
    // Existing fictional tenant identity promoted above the entry, clear of all apertures.
    // The original small directory remains. Do not invent reference name/tenant wording.
    std::uint32_t id=1;for(const auto& o:document.objects)id=std::max(id,o.id+1);
    AssetObject nameplate;nameplate.id=id;nameplate.name="Reference entry tenant identity";
    nameplate.position={0,4.2F,6.165F};nameplate.dimensions={3.5F,.875F,.025F};
    nameplate.face_materials.fill(1U);nameplate.face_materials[0]=9U;
    document.objects.push_back(nameplate);
    (void)distant;
}
}

// Target-only explicit family for extended repeating tile; original slots,
// names and appearance overrides retained via clone/remap. No shared limits.
namespace metroplex::assets::reference_batch::target_0077 {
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
