#pragma once
#include "engine/assets/high_commercial_reference_batch1.h"

namespace metroplex::assets::high_commercial::minamo_detail {
using reference_batch1::box;
inline void refine(AssetDocument& d,bool far){
 d.materials[0].name="Commercial repeating texture: Minamo ivory square ceramic grid";
 d.materials[0].texture="commercial_square_tile_offwhite_v01";
 d.materials[0].texture_scale_m=3.2F;d.materials[0].base_color={.87F,.85F,.76F,1};
 if(far)return;
 // Preserve visible glazing, rather than exposing saturated interior artwork directly.
 d.materials[5].base_color={.66F,.76F,.79F,.22F};d.materials[5].reflectivity=.32F;d.materials[5].roughness=.16F;
 d.materials[39].base_color={.70F,.80F,.83F,.18F};d.materials[39].reflectivity=.30F;d.materials[39].roughness=.13F;
 auto material=[&](AssetMaterialSlot m){auto index=unsigned(d.materials.size());d.materials.push_back(std::move(m));return index;};
 auto room=d.materials[7];room.name="Protected Minamo quiet upper sales interior";room.texture="";room.base_color={.35F,.43F,.44F,1};room.emission=.02F;const auto quiet=material(room);
 const auto apparel=unsigned(d.materials.size());
 for(unsigned cell=0;cell<6;++cell){auto m=d.materials[12];m.name="Commercial photograph: Minamo varied apparel display [atlas:3:2:"+std::to_string(cell)+"]";m.texture="commercial_minamo_apparel_v2";m.base_color={.84F,.87F,.88F,1};m.emission=0;material(m);}
 auto brick=d.materials[0];brick.name="Protected Minamo terracotta planter brick";brick.texture="wall_brick_narrow_warm_03";brick.texture_scale_m=1.4F;brick.base_color={.64F,.43F,.31F,1};const auto brick_id=material(brick);
 auto burgundy=d.materials[4];burgundy.name="Protected Minamo slender burgundy canopy framing";burgundy.base_color={.27F,.085F,.115F,1};const auto canopy_frame=material(burgundy);
 const auto banner=unsigned(d.materials.size());
 for(unsigned cell=0;cell<2;++cell){auto m=d.materials[7];m.name="Commercial photograph: Minamo spring banner artwork [atlas:2:1:"+std::to_string(cell)+"]";m.texture="commercial_minamo_spring_banners_v1";m.base_color={.94F,.94F,.94F,1};m.emission=0;material(m);}
 for(const char* texture:{"commercial_minamo_identity_v2","commercial_minamo_banner_type_v2"}){auto m=d.materials[32];m.name=std::string("Commercial graphic: Minamo dedicated legible typography ")+texture;m.texture=texture;material(m);}
 auto pane=[&](std::string name,float x,float y,float z,float w,float h,unsigned m){auto&o=box(d,std::move(name),{x,y,z},{w,.01F,h},m);o.kind=AssetObjectKind::Plane;o.rotation_degrees={90,0,0};};
 std::erase_if(d.objects,[](const auto&o){return (o.name.find("room proxy")!=std::string::npos && o.position[1]>4.8F) || o.name=="Detail reference Minamo individual ground shop plaque" || o.name=="Detail reference Minamo real sales glazing" || o.name=="Detail reference shrub woody branch" || o.name=="Detail Flash rooftop condenser fan" || o.name=="Detail Minamo rear condenser visible circular face fan" || o.name=="Detail Flash condenser grille" || o.name=="Detail rooftop intake grille";});
 unsigned left_shrub=0;
 // Existing lower fixtures are behind the opaque tenant directory. Their
 // visible replacements are the right-hand display mannequins and near OBJ.
 std::erase_if(d.objects,[](const auto&o){return o.name=="Interior supported display plinth" || o.name=="Interior display merchandise" || o.name=="Interior service counter" || o.name=="Interior service counter top";});
 for(auto&o:d.objects){
  if(o.name=="Detail reference fashion sidewalk planter"){o.face_materials.fill(std::uint16_t(brick_id));o.dimensions[1]=.48F;o.position[1]=.37F;if(o.position[0]>0){o.position[0]=16.5F;o.dimensions[0]=1.8F;}}
  if(o.name=="Detail reference sidewalk shrub [shared:foliage]"){o.position[1]=.79F;o.dimensions[1]=.46F;o.dimensions[2]=1.7F;if(o.position[0]>0){const auto index=left_shrub++;o.position[0]=index==0?16.5F:2.4F+2.1F*float(index-1);o.dimensions[0]=index==0?1.70F:2.65F;}else o.dimensions[0]=1.65F;}
  if(o.name=="Detail reference shrub [shared:foliage]"){o.position[1]=28.10F;o.dimensions[1]=.46F;o.dimensions[0]*=1.13F;}
  // Sleeves need only their visible top face; retain all full duct volumes.
  if(o.name=="Detail Minamo roof horizontal duct seam sleeve" || o.name=="Detail Minamo roof return duct seam sleeve")commercial_reference_geometry::top_panel(o);
  if(o.name=="Fashion wing closed sales volume"){o.position[2]=-2.35F;o.dimensions[2]=17.3F;}
  if(o.name=="Opening jamb" && o.position[1]>4.8F){o.dimensions[0]=.16F;o.position[2]=8.14F;}
  if(o.name=="Opening sill head" && o.position[1]>4.8F){o.dimensions[1]=.16F;o.position[2]=8.14F;}
  if(o.name=="Detail bicycle wheel")o.segments=8;
  // Reuse the four original bikes in a dense right-hand parking row.
  if(o.name.starts_with("Detail bicycle ") || o.name=="Detail cycle rack grounded"){
   const int bicycle=int(std::lround((o.position[0]-8.5F)/.65F));o.position[0]=-12.8F-.9F*float(bicycle);o.position[2]-=1.5F;
  }
  if(o.name=="Detail reference Minamo parked cycle [shared:bicycle]"){o.array_spacing[0]=-.9F;}
  // Move the rear equipment assemblies together, clear of both headhouse doors.
  if((o.name=="Detail plant bearing curb" || o.name=="Detail rooftop air handling unit") && o.position[2]<0)o.position[2]+=3.5F;
  if(o.name=="Detail Flash roof condenser pipe branches" && o.position[2]<0){o.position[2]+=1.75F;o.dimensions[2]+=3.5F;}
  if(o.name=="Detail reference atrium hanging seasonal banner"){o.position[2]=7.70F;o.face_materials.fill(std::uint16_t(banner+(o.position[0]<0?1:0)));commercial_reference_geometry::shallow_panel(o);}
  if(o.name=="Detail reference fashion spring banner pole" && o.position[0]>0)o.position[0]=17.F;
  if(o.name=="Detail reference fashion spring banner" && o.position[0]>0)o.position[0]=17.45F;
  if(o.name=="Interior fashion display mannequin head" || o.name=="Interior fashion display garment"){
   const int index=int(std::lround(o.position[0]/4.F));o.position[0]=-10.1F-2.45F*float(index);o.position[2]=7.72F;
   if(o.name=="Interior fashion display garment"){o.position[1]=1.28F;o.dimensions[1]=1.17F;o.face_materials.fill(std::uint16_t(index==0?7:index==1?22:24));}
  }
  if(o.name=="Entrance deep cantilever canopy"){o.face_materials.fill(5);o.dimensions[1]=.045F;commercial_reference_geometry::top_panel(o);}
  if(o.name=="Entrance canopy bearing pier"){o.face_materials.fill(std::uint16_t(canopy_frame));o.dimensions[0]=.12F;o.dimensions[2]=.12F;}
  if(o.position[0]>0 && o.name.starts_with("Detail Minamo roof ") &&
     (o.name.find("duct")!=std::string::npos || o.name.find("elbow")!=std::string::npos || o.name.find("ventilation transition")!=std::string::npos))o.position[2]-=4.5F;
  if(o.name=="Detail reference Minamo coloured window tenant sign"){o.position[2]=7.94F;o.dimensions[0]=3.42F;if(o.face_materials[0]==19)o.face_materials.fill(std::uint16_t(quiet));}
 }
 box(d,"Detail Minamo central tenant-front brick planter",{4.5F,.37F,12.6F},{6.3F,.48F,1.8F},brick_id);
 for(int bay=0;bay<4;++bay)pane("Minamo ground apparel display backdrop",-15.5F+1.7F*float(bay),1.65F,7.65F,1.70F,2.10F,apparel+unsigned(bay%6));
 // Two portrait displays fill each lower bay without stretching mannequins horizontally.
 for(int wing=0;wing<2;++wing)for(int floor=0;floor<(wing?5:6);++floor)for(int bay=0;bay<3;++bay){
  const float x=(wing?10.5F:-10.5F)-4.333F+4.333F*float(bay),y=7.25F+4.4F*float(floor);
  if(floor>=(wing?3:4))pane("Minamo calm upper window backing",x,y,7.79F,3.55F,2.94F,quiet);
  else for(int half=0;half<2;++half)pane("Minamo individual apparel window display",x+(half? .8875F:-.8875F),y,6.35F,1.775F,2.94F,apparel+unsigned((floor*3+bay*2+half+wing)%6));
 }
 // Shared arrays retain every pane and mullion while respecting the object budget.
 for(int wing=0;wing<2;++wing){
  const float x=(wing?10.5F:-10.5F)-4.333F;
  pane("Detail Minamo window central sliding sash",x,7.25F,8.29F,.12F,2.98F,4);
  d.objects.back().array_count={3,unsigned(wing?5:6),1};d.objects.back().array_spacing={4.333F,4.4F,0};
  const auto room_floors=unsigned(wing?3:4);
  auto& floor=box(d,"Detail Minamo shallow display floor",{x,5.79F,7.16F},{3.55F,.01F,1.62F},36);floor.kind=AssetObjectKind::Plane;floor.array_count={3,room_floors,1};floor.array_spacing={4.333F,4.4F,0};
  for(float side:{-1.77F,1.77F}){auto& reveal=box(d,"Detail Minamo recessed window side wall",{x+side,7.25F,7.16F},{1.62F,.01F,2.94F},36);reveal.kind=AssetObjectKind::Plane;reveal.rotation_degrees={90,side<0?90.F:-90.F,0};reveal.array_count={3,room_floors,1};reveal.array_spacing={4.333F,4.4F,0};}
  pane("Detail reference Minamo real sales glazing",x,7.25F,8.15F,3.55F,2.9F,5);
  d.objects.back().array_count={3,unsigned(wing?5:6),1};d.objects.back().array_spacing={4.333F,4.4F,0};
 }
 // Second row of sale stickers is glued to the same front glazing as the first.
 pane("Detail Minamo upper red sale window sticker",-6.167F,24.85F,7.94F,3.2F,1.85F,17);
 // Six individual tenant panels on the charcoal wall, with exact text in the atlas.
 for(int col=0;col<2;++col)for(int row=0;row<3;++row){
  const float x=5.8F-4.3F*float(col),y=2.8F-.73F*float(row);
  pane("Detail Minamo individual tenant directory rim",x,y,8.71F,3.95F,.67F,7);
  pane("Detail Minamo individual tenant directory colour",x,y,8.72F,3.78F,.53F,unsigned(col==0?(row==0?8:row==1?17:22):(row==0?15:row==1?24:20)));
 }
 // Glazed entrance canopy: separate slender perimeter and crossmembers.
 for(float z:{7.85F,10.55F})box(d,"Detail Minamo canopy horizontal metal frame",{-5.F,3.17F,z},{7.2F,.10F,.09F},canopy_frame);
 for(float x:{-8.55F,-6.2F,-3.8F,-1.45F})box(d,"Detail Minamo canopy glass support rib",{x,3.17F,9.2F},{.085F,.10F,2.7F},canopy_frame);
 for(float x:{-6.85F,-3.15F})pane("Detail Minamo entrance automatic parked door sash",x,1.61F,8.12F,.12F,2.8F,9);
 for(float x:{-8.0F,-2.0F})pane("Detail Minamo entrance outer parked door sash",x,1.61F,8.12F,.12F,2.8F,9);
 for(float x:{-7.425F,-2.575F}){pane("Detail Minamo entrance visible parked glass leaf",x,1.61F,8.10F,1.15F,2.8F,5);pane("Detail Minamo entrance parked leaf bottom bar",x,.25F,8.13F,1.15F,.09F,9);}
 pane("Detail Minamo entrance automatic door upper rail",-5.F,2.98F,8.12F,3.78F,.085F,4);
 pane("Detail Minamo entrance flush door floor track",-5.F,.17F,8.12F,3.78F,.03F,9);
 for(float x:{-6.75F,-3.25F})pane("Detail Minamo entrance parked door handle",x,1.43F,8.14F,.055F,.55F,9);
 // Anchored cycle stands sit underneath the reused full-size bicycles.
 for(int i=0;i<4;++i){const float x=-9.2F-.9F*float(i);
  box(d,"Detail Minamo cycle rack grounded rail",{x,.22F,10.1F},{.10F,.13F,1.4F},9);
  box(d,"Detail Minamo cycle rack wheel support",{x,.63F,10.6F},{.12F,.90F,.10F},9);
 }
 box(d,"Detail Minamo cycle rack continuous horizontal rail",{-12.15F,1.04F,10.6F},{6.3F,.09F,.09F},9);
 // Independent horizontal map in front of the wall directory.
 box(d,"Detail Minamo freestanding map ivory case",{13.15F,1.70F,9.35F},{2.55F,1.70F,.12F},7);
 pane("Detail Minamo freestanding map printed plan",13.15F,1.70F,9.42F,2.37F,1.52F,28);
 for(float x:{12.15F,14.15F})pane("Detail Minamo freestanding map support leg",x,.54F,9.36F,.12F,.86F,9);
 // A-frame wayfinding beside the directory, outside the main pedestrian path.
 box(d,"Detail Minamo A-frame directory face",{8.8F,1.15F,10.1F},{1.2F,1.85F,.10F},4);
 pane("Detail Minamo A-frame directory printed insert",8.8F,1.15F,10.16F,1.03F,1.67F,19);
 for(float x:{8.35F,9.25F}){auto&o=box(d,"Detail Minamo A-frame directory rear leg",{x,.63F,9.73F},{.055F,1.18F,.055F},4);o.rotation_degrees[0]=23.F;}
}
}
