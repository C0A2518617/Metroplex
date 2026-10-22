#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0079 {
inline void apply_worker_v1(AssetDocument& document,bool distant) {
    if(document.id.words != std::array<std::uint32_t,4>{0x41424c94U, 0x47524f57U, 0x4ae74af4U, 0x820e0504U}) return;
    const auto refine=[](AssetMaterialSlot& m,std::size_t slot) {
        switch(slot) {
        case 0U:
            m.texture="commercial_square_tile_offwhite_v01";
            m.texture_scale_m=2.4F;
            m.base_color[0]=std::clamp(m.base_color[0]+(0.1500F),0.0F,1.0F);
            m.base_color[1]=std::clamp(m.base_color[1]+(0.1200F),0.0F,1.0F);
            m.base_color[2]=std::clamp(m.base_color[2]+(0.1100F),0.0F,1.0F);
            break;
        case 1U:
            m.texture="commercial_square_tile_offwhite_v01";
            m.texture_scale_m=2.4F;
            m.base_color[0]=std::clamp(m.base_color[0]+(0.4300F),0.0F,1.0F);
            m.base_color[1]=std::clamp(m.base_color[1]+(0.3100F),0.0F,1.0F);
            m.base_color[2]=std::clamp(m.base_color[2]+(0.2500F),0.0F,1.0F);
            break;
        case 2U:
            m.base_color[0]=std::clamp(m.base_color[0]+(0.1300F),0.0F,1.0F);
            m.base_color[1]=std::clamp(m.base_color[1]+(0.0700F),0.0F,1.0F);
            m.base_color[2]=std::clamp(m.base_color[2]+(0.0200F),0.0F,1.0F);
            break;
        case 3U:
            m.texture="";
            m.base_color[0]=std::clamp(m.base_color[0]+(0.2400F),0.0F,1.0F);
            m.base_color[1]=std::clamp(m.base_color[1]+(0.2100F),0.0F,1.0F);
            m.base_color[2]=std::clamp(m.base_color[2]+(0.1800F),0.0F,1.0F);
            break;
        case 4U:
            m.base_color[0]=std::clamp(m.base_color[0]+(0.1100F),0.0F,1.0F);
            m.base_color[1]=std::clamp(m.base_color[1]+(0.0000F),0.0F,1.0F);
            m.base_color[2]=std::clamp(m.base_color[2]+(-0.0600F),0.0F,1.0F);
            break;
        default: break;
        }
    };
    // Keep each named appearance and its relative palette offsets; apply the same slot correction.
    for(std::size_t slot=0;slot<document.materials.size();++slot) refine(document.materials[slot],slot);
    for(auto& appearance:document.appearances)
        for(auto& value:appearance.overrides) refine(value.material,value.slot);
    (void)distant; // Material corrections must also precede the immutable distant baseline output.
}
}

// Target-only explicit family for extended repeating tile; original slots,
// names and appearance overrides retained via clone/remap. No shared limits.
namespace metroplex::assets::reference_batch::target_0079 {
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
 // External I1 bounded facade ratio correction: narrow the continuous tower
 // ribbon to1.25m and fill the remaining existing aperture with ceramic.
 // Preserve bay positions, floors, outer envelope, lobby and all window materials.
 std::uint16_t tile=0;
 const auto tile_name="Commercial repeating texture: "+base_materials.at(1).name;
 for(std::size_t k=0;k<d.materials.size();++k)if(d.materials[k].name==tile_name)tile=static_cast<std::uint16_t>(k);
 std::uint32_t next_id=1;for(const auto& o:d.objects)next_id=std::max(next_id,o.id+1);
 std::vector<AssetObject> infill;
 for(auto& o:d.objects)if(o.name=="Tower continuous recessed glass ribbon") {
  const float old_height=o.dimensions[1];if(old_height<=1.25F)continue;
  const float fill_height=(old_height-1.25F)*.5F;o.dimensions[1]=1.25F;
  for(float direction:{-1.F,1.F}) {
   auto panel=o;panel.id=next_id++;panel.name="Reference bounded tower ceramic aperture infill";
   panel.dimensions[1]=fill_height;panel.dimensions[2]=.04F;
   panel.position[1]+=direction*(.625F+fill_height*.5F);panel.face_materials.fill(tile);infill.push_back(panel);
  }
 }
 d.objects.insert(d.objects.end(),infill.begin(),infill.end());

}
}
