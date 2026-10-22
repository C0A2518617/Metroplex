#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <string_view>
namespace metroplex::assets::reference_batch::target_0092 {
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
 paint(d,0,{.95F,.91F,.82F,1},"wall_sprayed_plaster_smallshop_02");
 paint(d,1,{.38F,.39F,.37F,1},"roof_waterproof_concrete_01");
 paint(d,8,{.16F,.20F,.30F,1});
 paint(d,16,{.79F,.66F,.50F,1},"wooddeck_used");
 (void)distant;
 for(auto& o:d.objects)if(o.name=="Cleaner supported blue sign band")o.face_materials.fill(8);
 // Flat overhanging roof in reference; don't invent a raised parapet or roof vent.
 std::erase_if(d.objects,[](const auto& o){return o.name=="Reference flat roof parapet" || o.name=="Reference flat roof transverse parapet" || o.name=="Reference cleaner folded roof seam" || o.name=="Detail reference ventilation grounded curb" || o.name=="Detail reference curved ventilation cowl" || o.name=="Detail reference ventilation mouth";});
 // Four outward planes fill only the existing upper fascia, no change to height/lot.
 std::uint32_t id=0;for(const auto& o:d.objects)id=std::max(id,o.id);
 auto panel=[&](const char* name,std::array<float,3> p,float w,float h,float yaw){
  AssetObject o;o.id=++id;o.name=name;o.kind=AssetObjectKind::Plane;
  o.position=p;o.dimensions={w,.01F,h};o.rotation_degrees={90,yaw,0};o.face_materials.fill(16);d.objects.push_back(o);
 };
 panel("B107 cleaner upper timber front fascia",{0,3.12F,2.59F},4.5F,.48F,0);
 panel("B107 cleaner upper timber rear fascia",{0,3.12F,-2.99F},4.5F,.48F,180);
 panel("B107 cleaner upper timber left fascia",{-2.26F,3.12F,-.2F},5.4F,.48F,-90);
 panel("B107 cleaner upper timber right fascia",{2.26F,3.12F,-.2F},5.4F,.48F,90);
}
}
