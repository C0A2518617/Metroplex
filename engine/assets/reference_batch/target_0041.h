#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <cstdint>
namespace metroplex::assets::reference_batch::target_0041 {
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

    auto scale=[&](std::size_t slot,float value){
        document.materials[slot].texture_scale_m=value;
        for(auto& a:document.appearances)for(auto& v:a.overrides)if(v.slot==slot)v.material.texture_scale_m=value;
    };

    // Restore the small beige hotel tile surface without dark brown double multiplication.
    paint(0,{.89F,.85F,.76F,1.F},"commercial_square_tile_offwhite_v01");scale(0,2.4F);
    for(auto& o:document.objects)if(o.name=="Common hotel supported drop-off canopy"){
        o.kind=AssetObjectKind::Plane;o.dimensions[1]=.01F;o.face_materials.fill(5);
    }
    if(distant)return;
    // Structural canopy perimeter: located in the existing canopy footprint and above clearance.
    for(float x:{-.5F,5.5F})box("Detail Batch107 hotel canopy side frame",{x,3.31F,7.7F},{.06F,.06F,3.4F},9);
    for(float z:{6.F,9.4F})box("Detail Batch107 hotel canopy edge frame",{2.5F,3.31F,z},{6.F,.06F,.06F},9);
    for(float x:{.7F,1.9F,3.1F,4.3F})box("Detail Batch107 hotel canopy glazing bar",{x,3.31F,7.7F},{.045F,.045F,3.4F},9);

}
}

// Target-only explicit family for extended repeating tile; original slots,
// names and appearance overrides retained via clone/remap. No shared limits.
namespace metroplex::assets::reference_batch::target_0041 {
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
