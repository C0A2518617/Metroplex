#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <string_view>
namespace metroplex::assets::reference_batch::target_0050 {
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
 // Fine warm ceramic field and quieter warm-grey canopy, preserving apertures.
 paint(d,0,{.95F,.92F,.84F,1});
 paint(d,1,{.59F,.53F,.47F,1});
 paint(d,2,{.51F,.52F,.50F,1});
 paint(d,18,{.25F,.43F,.34F,1});
 paint(d,23,{.88F,.86F,.77F,1});
 (void)distant;
 for(auto& o:d.objects){
  if(o.name=="Clinic projecting white floor ribbon")o.face_materials.fill(16);
 }
}
}
