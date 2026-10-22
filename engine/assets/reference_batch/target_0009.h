#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <string_view>
namespace metroplex::assets::reference_batch::target_0009 {
inline void paint(AssetDocument& d,unsigned slot,std::array<float,4> color,const char* texture=nullptr) {
 if(slot>=d.materials.size())return;
 const auto old=d.materials[slot].base_color;d.materials[slot].base_color=color;
 if(texture)d.materials[slot].texture=texture;
 for(auto& a:d.appearances)for(auto& v:a.overrides)if(v.slot==slot){
  for(unsigned c=0;c<3;++c)v.material.base_color[c]=std::clamp(color[c]+(v.material.base_color[c]-old[c])*.35F,0.F,1.F);
  v.material.base_color[3]=color[3];if(texture)v.material.texture=texture;
 }
}
inline void apply(AssetDocument& document,bool distant) {
 auto& d=document;
 // Smooth folded sheet with explicit long standing seams: no crossed texture lines.
 paint(d,1,{.42F,.45F,.44F,1},"roof_metal_folded_smallshop_02");
 paint(d,6,{.70F,.55F,.39F,1},"wooddeck_used");
 paint(d,25,{.79F,.65F,.48F,1},"wooddeck_used");
 paint(d,26,{.94F,.82F,.62F,1},"wooddeck_used");
 paint(d,8,{.34F,.16F,.14F,1});
 paint(d,31,{.10F,.16F,.18F,1});
 (void)distant; // Identical palette on frozen near/distant inputs; missing details are optional.
 for(auto& o:d.objects){
  if(o.name=="Cafe front mosaic waist wall" || o.name=="Cafe door kick panel [retail:trading]")o.face_materials.fill(25);
  if(o.name=="Cafe thin sign visor")o.face_materials.fill(1);
  if(o.name=="Reference cafe doorway split noren"){
   o.face_materials.fill(31);o.dimensions[2]=.32F;o.position[1]=2.44F;
  }
 }
 // These additions were not present in the supplied reference. Keep real condenser.
 std::erase_if(d.objects,[](const auto& o){return o.name=="Reference cafe green striped canopy" || o.name=="Reference cafe green canopy valance" || o.name=="Detail reference cafe roof extraction riser" || o.name=="Detail reference cafe roof extraction cowl";});
}
}
