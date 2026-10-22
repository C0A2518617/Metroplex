#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <string_view>
namespace metroplex::assets::reference_batch::target_0039 {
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
 // Reference is warm square ceramic, not cool off-white tile.
 paint(d,0,{.94F,.78F,.59F,1});
 paint(d,23,{.89F,.76F,.60F,1});
 paint(d,2,{.55F,.54F,.49F,1});
 paint(d,4,{.30F,.28F,.23F,1});
 // Warm-white sign paper keeps lettering hierarchy without inventing tenants.
 paint(d,16,{.91F,.87F,.75F,1});
 paint(d,21,{.82F,.83F,.76F,1});
 (void)distant;
}
}
