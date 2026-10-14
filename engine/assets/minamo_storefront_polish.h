#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <cmath>

namespace metroplex::assets::high_commercial::minamo_storefront_polish {
// Revision 4 overlay only. The completed revision 3 generator and its OBJ,
// campaign photographs and native lettering atlases remain frozen.
inline void refine(AssetDocument& d) {
 d.provenance+="; Minamo department display refinement v4;";
 d.mesh_path="models/high_commercial/46_letters_polish_v4.obj";
 for(unsigned cell=0;cell<6;++cell){
  auto& material=d.materials[41+cell];
  material.name="Commercial photograph: Minamo curated department [atlas:3:2:"+std::to_string(cell)+"]";
  material.texture="commercial_minamo_departments_v3";
  material.base_color={.84F,.87F,.88F,1};
 }
 // Warm timber portal within the existing opening; keep all clear widths.
 auto portal=d.materials[8];portal.name="Protected Minamo warm entrance portal";
 portal.base_color={.78F,.64F,.47F,1};portal.roughness=.66F;
 const auto portal_material=std::uint16_t(d.materials.size());d.materials.push_back(portal);
 d.materials[48].base_color={.36F,.27F,.19F,1}; // restrained bronze canopy frame
 d.materials[48].roughness=.38F;
 // The single common-hours luminaire remains on its existing circuit.
 d.materials[10].base_color={1.F,.90F,.74F,1};d.materials[10].emission=.32F;
 // Quiet supporting banners; the large front and side photographs are untouched.
 d.materials[49].base_color={.78F,.83F,.84F,1};
 d.materials[50].base_color={.84F,.88F,.86F,1};
 std::erase_if(d.objects,[](const auto& o){
  return o.name=="Detail Minamo upper red sale window sticker" ||
   (o.name=="Detail reference Minamo coloured window tenant sign" && o.face_materials[0]==17) ||
   o.name=="Detail reference fashion spring banner pole" ||
   o.name=="Detail reference fashion spring banner";
 });
 // One undistorted backing per bay replaces paired repeated portraits. Each
 // floor has a deliberate department, with a quieter bay between busy displays.
 constexpr std::array<std::array<unsigned,3>,7> departments{{
  {{0,2,0}},{{3,0,3}},{{2,5,2}},{{5,2,5}},
  {{1,3,1}},{{4,2,4}},{{5,1,5}}
 }};
 std::erase_if(d.objects,[](const auto& o){
  if(o.name!="Minamo individual apparel window display")return false;
  const float center=o.position[0]<0?-10.5F:10.5F;
  const float bay=std::round((o.position[0]-center)/4.333F);
  return o.position[0]>center+bay*4.333F;
 });
 for(auto& o:d.objects){
  if(o.name=="Minamo individual apparel window display"){
   const bool right=o.position[0]>0;
   const float center=right?10.5F:-10.5F;
   const int bay=int(std::lround((o.position[0]-center)/4.333F))+1;
   const int floor=int(std::lround((o.position[1]-7.25F)/4.4F));
   o.position[0]=center+float(bay-1)*4.333F;o.dimensions[0]=3.55F;
   o.face_materials.fill(std::uint16_t(41+departments[unsigned(floor+(right?4:0))][unsigned(bay)]));
  }
  if(o.name=="Entrance supported door return")o.face_materials.fill(portal_material);
  if(o.name=="Detail Minamo canopy horizontal metal frame")o.face_materials.fill(portal_material);
  if(o.name=="Common entrance low security light"){
   o.dimensions[0]=4.2F;o.dimensions[2]=.12F;
  }
 }
 for(std::size_t i=0;i<d.objects.size();++i)d.objects[i].id=std::uint32_t(i+1);
}
}
