#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <string_view>
namespace metroplex::assets::reference_batch::target_0059 {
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
 // Reference restaurant: charcoal painted upper walls and warm timber dado.
 paint(d,0,{.15F,.17F,.19F,1},"");
 paint(d,1,{.80F,.82F,.84F,1},"roof_kawara_weathered_japan_02");
 paint(d,8,{.12F,.14F,.17F,1});
 paint(d,17,{.88F,.73F,.54F,1},"wooddeck_used");
 paint(d,29,{.88F,.73F,.54F,1},"wooddeck_used");
 paint(d,3,{.35F,.28F,.21F,1});
 // Keep the existing timber dado/window posts; use smooth milled grain.
 // The old wooddeck_used image is a coarse weathered outdoor deck.
 for(unsigned slot:{17U,29U}) if(slot<d.materials.size()) {
  d.materials[slot].texture="japan_house_refine_door_oak_v01";
  d.materials[slot].texture_scale_m=1.5F;
  for(auto& a:d.appearances)for(auto& v:a.overrides)if(v.slot==slot) {
   v.material.texture="japan_house_refine_door_oak_v01";
   v.material.texture_scale_m=1.5F;
  }
 }
 if(d.materials.size()>1)d.materials[1].texture_scale_m=1.2F;
 for(auto& a:d.appearances)for(auto& v:a.overrides)if(v.slot==1)v.material.texture_scale_m=1.2F;
 (void)distant;
 // Existing window posts/dado are reused; no extra geometric tile grid.
 // Preserve Hoshino authored identity instead of the reference's invented business.
}
}
