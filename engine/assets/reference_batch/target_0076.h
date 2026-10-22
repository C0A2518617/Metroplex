#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <cstdint>
namespace metroplex::assets::reference_batch::target_0076 {
inline void apply_worker_v1(AssetDocument& document, bool distant) {
    // Frozen BATCH107 baseline only; runtime identity, mesh lettering and semantics remain intact.
    auto paint=[&](std::size_t slot,std::array<float,4> color,const char* texture) {
        if(slot>=document.materials.size())return;
        auto update=[&](AssetMaterialSlot& m){m.base_color=color;if(texture)m.texture=texture;};
        update(document.materials[slot]);
        for(auto& a:document.appearances)for(auto& v:a.overrides)if(v.slot==slot)update(v.material);
    };
    auto box=[&](const char* name,std::array<float,3> p,std::array<float,3> size,std::uint16_t mat){
        std::uint32_t id=0;for(const auto& o:document.objects)id=std::max(id,o.id);
        AssetObject o;o.id=id+1;o.name=name;o.position=p;o.dimensions=size;o.face_materials.fill(mat);
        document.objects.push_back(o);
    };

    paint(0,{.87F,.84F,.74F,1.F},"");
    paint(23,{.80F,.77F,.69F,1.F},nullptr);
    const auto blue=static_cast<std::uint16_t>(document.materials.size());
    AssetMaterialSlot tile=document.materials[1];tile.name="Batch107 Hoshi blue ceramic";tile.texture="commercial_square_tile_offwhite_v01";tile.base_color={.23F,.28F,.42F,1.F};tile.texture_scale_m=8.F;document.materials.push_back(tile);
    const auto timber=static_cast<std::uint16_t>(document.materials.size());
    AssetMaterialSlot wood=document.materials[8];wood.name="Batch107 Hoshi dark timber";wood.texture="wooddeck_used";wood.base_color={.62F,.49F,.36F,1.F};wood.texture_scale_m=4.F;document.materials.push_back(wood);
    // Preserve the title face's original night emission/state material behavior.
    const auto title=static_cast<std::uint16_t>(document.materials.size());
    AssetMaterialSlot titlewood=document.materials[11];titlewood.name="Metropolitan continuous emission Batch107 Hoshi timber title state face";titlewood.texture.clear();titlewood.base_color={.62F,.49F,.36F,1.F};titlewood.texture_scale_m=4.F;document.materials.push_back(titlewood);
    for(auto& o:document.objects){
        if(o.name.starts_with("Hoshi cinema acoustically closed screen"))o.face_materials.fill(blue);
        if(o.name=="Roof parapet and coping")o.face_materials.fill(timber);
        if(o.name=="Hoshi cinema upper identity [hours:extended] face [retail:sign]")o.face_materials.fill(title);
    }
    box("Batch107 Hoshi timber identity field",{-7.5F,29.5F,8.40F},{18.F,.01F,13.8F},timber);
    auto& field=document.objects.back();field.kind=AssetObjectKind::Plane;field.rotation_degrees={90.F,0.F,0.F};
    (void)distant;

}
}

// Target-only explicit family for extended repeating tile; original slots,
// names and appearance overrides retained via clone/remap. No shared limits.
namespace metroplex::assets::reference_batch::target_0076 {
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
