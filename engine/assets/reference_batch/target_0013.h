#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <string_view>
namespace metroplex::assets::reference_batch::target_0013 {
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
 // Warm ceramic tint compensates the existing beige texture multiplication.
 paint(d,0,{.88F,.84F,.73F,1});
 paint(d,2,{.52F,.54F,.52F,1});
 paint(d,22,{.32F,.30F,.26F,1});
 // Clone the original sign, retaining emission/roughness and architectural light marker.
 const auto navy=std::uint16_t(d.materials.size());
 AssetMaterialSlot sign=d.materials[11];sign.name+=" B107 navy crown";
 sign.base_color={.025F,.045F,.105F,1};d.materials.push_back(sign);
 for(auto& a:d.appearances)for(std::size_t i=0,n=a.overrides.size();i<n;++i)if(a.overrides[i].slot==11){
  auto v=a.overrides[i];v.slot=navy;v.material.name=sign.name;v.material.base_color=sign.base_color;a.overrides.push_back(v);break;
 }
 (void)distant;
 for(auto& o:d.objects){
  // The crown is the strongest sign in the reference; retain its existing text OBJ.
  if(o.name=="Hotel slab crown identity [hours:always] face [retail:sign]")o.face_materials.fill(navy);
 }
}
}

