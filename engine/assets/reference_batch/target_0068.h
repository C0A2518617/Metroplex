#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <string_view>
namespace metroplex::assets::reference_batch::target_0068 {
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
 // Age/roughness comes from an existing neutral plaster texture, not emission.
 paint(d,0,{.96F,.95F,.89F,1},"wall_sprayed_plaster_smallshop_02");
 paint(d,2,{.53F,.54F,.51F,1});
 // Original electronic/furniture business text stays, on a quieter timber fascia.
 paint(d,11,{.83F,.74F,.62F,1},"wooddeck_used");
 paint(d,21,{.43F,.42F,.37F,1});
 (void)distant;
 // Reference invents apartment branding: retain shop fixtures, promotions and doors.
}
}
