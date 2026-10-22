#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <cmath>
namespace metroplex::assets::reference_batch::target_0059_pass08 {
inline void apply(AssetDocument& d,bool distant){
 if(d.id.words!=std::array<std::uint32_t,4>{0x41424c80U,0x47524f57U,0xee91c880U,0x820e0504U}
    ||d.name!="Family Restaurant Hoshino"||d.materials.size()!=(distant?31U:30U))return;
 if(d.materials[29].texture!="japan_house_refine_door_oak_v01")return;
 std::vector<AssetObject> panels;
 for(const auto& o:d.objects)if(o.name=="Reference vertical timber dado"||o.name=="Reference restaurant front brick dado")panels.push_back(o);
 if(!distant&&panels.size()!=3U)return;
 auto clone=[&](const AssetMaterialSlot& source,const char* name,float scale){auto m=source;m.name=name;for(unsigned c=0;c<3;++c)m.base_color[c]=std::clamp(m.base_color[c]*scale,0.F,1.F);return m;};
 const auto seam=static_cast<std::uint16_t>(d.materials.size());
 d.materials.push_back(clone(d.materials[29],"Pass08 Hoshino restrained timber board joint",.84F));
 const auto tone=static_cast<std::uint16_t>(d.materials.size());
 d.materials.push_back(clone(d.materials[29],"Pass08 Hoshino subtle alternate timber board",1.06F));
 for(auto& a:d.appearances){auto source=d.materials[29];for(const auto& v:a.overrides)if(v.slot==29U)source=v.material;
  a.overrides.push_back({seam,clone(source,d.materials[seam].name.c_str(),.84F)});
  a.overrides.push_back({tone,clone(source,d.materials[tone].name.c_str(),1.06F)});
 }
 if(distant)return; // Keep the existing public Far silhouette exact.
 std::uint32_t next=1U;for(const auto& o:d.objects)next=std::max(next,o.id+1U);
 for(const auto& p:panels){
  const auto boards=static_cast<std::uint32_t>(std::floor(p.dimensions[0]/.28F));
  const float pitch=p.dimensions[0]/float(boards),yaw=p.rotation_degrees[1]*.01745329252F;
  const float c=std::cos(yaw),s=std::sin(yaw);
  auto strips=[&](const char* name,float localX,float width,std::uint32_t count,float step,std::uint16_t material){
   auto o=p;o.id=next++;o.name=name;o.position[0]+=c*localX+s*.004F;o.position[2]+=-s*localX+c*.004F;
   o.dimensions={width,.01F,p.dimensions[2]-.02F};o.face_materials.fill(material);
   if(std::fabs(c)>.5F){o.array_count={count,1U,1U};o.array_spacing={c*step,0.F,0.F};}
   else{o.array_count={1U,1U,count};o.array_spacing={0.F,0.F,-s*step};}
   d.objects.push_back(o);
  };
  // Fine .012m seams and6% tonal alternation, never a heavy black grid.
  // All strips are contained by the pre-existing clipped panel perimeter.
  strips("Pass08 Hoshino fine vertical dado board joints",-p.dimensions[0]*.5F+pitch,.012F,boards-1U,pitch,seam);
  strips("Pass08 Hoshino restrained alternate dado boards",-p.dimensions[0]*.5F+pitch*.5F,pitch-.018F,(boards+3U)/4U,pitch*4.F,tone);
 }
}
}
