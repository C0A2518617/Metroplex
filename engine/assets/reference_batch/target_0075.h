#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <string_view>
namespace metroplex::assets::reference_batch::target_0075 {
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
 // Strongest mismatch is the upper body: warm plaster, with brown floor bands.
 paint(d,0,{.93F,.89F,.78F,1},"wall_sprayed_plaster_smallshop_02");
 paint(d,1,{.28F,.25F,.22F,1});
 paint(d,2,{.52F,.53F,.51F,1});
 paint(d,15,{.16F,.15F,.29F,1});
 // Separate ground-base charcoal from upper plaster without changing apertures.
 const auto base=std::uint16_t(d.materials.size());
 AssetMaterialSlot m=d.materials[0];m.name="B107 target75 grounded charcoal";
 m.texture.clear();m.base_color={.14F,.16F,.18F,1};d.materials.push_back(m);
 const auto directory=std::uint16_t(d.materials.size());
 m=d.materials[11];m.name+=" B107 muted olive directory";m.base_color={.43F,.40F,.28F,1};d.materials.push_back(m);
 for(auto& a:d.appearances)for(std::size_t i=0,n=a.overrides.size();i<n;++i)if(a.overrides[i].slot==11){
  auto v=a.overrides[i];v.slot=directory;v.material.name=m.name;v.material.base_color=m.base_color;a.overrides.push_back(v);break;
 }
 (void)distant;
 for(auto& o:d.objects){
  if(o.name=="Broad ground side wall" || o.name=="Broad ground rear service wall" || o.name=="Broad ground supported header")o.face_materials.fill(base);
  if(o.name=="Arcade directory [retail:sales] [hours:day] protected face" || o.name=="Karaoke directory [retail:sales] [hours:extended] protected face")o.face_materials[0]=directory;
 }
 // Keep existing white outline glyphs/fictional tenant names and pink crown sign.
}
}

