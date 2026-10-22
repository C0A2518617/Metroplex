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
  if(o.name=="Fashion wing closed sales volume")o.name="Fashion wing open sales volume [interior aperture +Z]";
  if(o.name=="Detail Minamo shallow display floor"){o.position[2]=6.46F;o.dimensions[2]=3.02F;}
  if(o.name=="Detail Minamo recessed window side wall"){o.position[2]=6.55F;o.dimensions[0]=3.20F;}
  if(o.name=="Minamo individual apparel window display"){
   const bool right=o.position[0]>0;
   const float center=right?10.5F:-10.5F;
   const int bay=int(std::lround((o.position[0]-center)/4.333F))+1;
   const int floor=int(std::lround((o.position[1]-7.25F)/4.4F));
   o.position[0]=center+float(bay-1)*4.333F;o.dimensions[0]=3.55F;
   o.position[2]=4.95F; // physical department backdrop at the rear of a deeper bay
   o.face_materials.fill(std::uint16_t(41+departments[unsigned(floor+(right?4:0))][unsigned(bay)]));
  }
  if(o.name=="Entrance supported door return")o.face_materials.fill(portal_material);
  if(o.name=="Detail Minamo canopy horizontal metal frame")o.face_materials.fill(portal_material);
  if(o.name=="Common entrance low security light"){
   o.dimensions[0]=4.2F;o.dimensions[2]=.12F;
  }
 }
 // Real interior ceilings stop high noon sun entering the rear of the shallow
 // display bays. Keep facade/glazing positions and the existing floor albedo.
 auto ceiling_material=d.materials[36];
 ceiling_material.name="Protected Minamo interior ceiling matte plaster";
 ceiling_material.texture="";ceiling_material.base_color={.64F,.63F,.59F,1};
 ceiling_material.reflectivity=.02F;ceiling_material.roughness=.93F;ceiling_material.emission=0;
 const auto ceiling_slot=std::uint16_t(d.materials.size());d.materials.push_back(ceiling_material);
 for(int wing=0;wing<2;++wing){
  AssetObject ceiling;ceiling.name="Detail Minamo recessed display ceiling";
  ceiling.position={(wing?10.5F:-10.5F)-4.333F,8.66F,6.50F};
  ceiling.dimensions={3.55F,.08F,3.30F};ceiling.face_materials.fill(ceiling_slot);
  ceiling.array_count={3U,unsigned(wing?3:4),1U};ceiling.array_spacing={4.333F,4.4F,0};
  d.objects.push_back(std::move(ceiling));
 }
 // These are floor finishes, independent of the atrium wall plaster.
 // A coherent finish spans each department level; no lighting masks or
 // per-window brightness multipliers are used.
 const auto finish_first=std::uint16_t(d.materials.size());
 for(const auto& [name,rgb]:std::array<std::pair<const char*,std::array<float,4>>,3>{{
  {"stone",{.60F,.61F,.60F,1}}, {"light oak",{.65F,.56F,.43F,1}}, {"warm terrazzo",{.69F,.65F,.57F,1}}
 }}){auto m=d.materials[36];m.name=std::string("Protected Minamo department floor ")+name;m.texture="";m.base_color=rgb;m.reflectivity=.025F;m.roughness=.86F;m.emission=0;d.materials.push_back(std::move(m));}
 std::vector<AssetObject> upper_floors;
 for(auto& o:d.objects)if(o.name=="Detail Minamo shallow display floor"){
  const auto levels=o.array_count[1];const bool right=o.position[0]>0;
  constexpr unsigned left_finish[4]{0,1,2,0},right_finish[3]{2,0,1};
  o.array_count[1]=1;
  for(unsigned level=0;level<levels;++level){auto layer=o;layer.position[1]+=4.4F*float(level);layer.face_materials.fill(std::uint16_t(finish_first+(right?right_finish[level]:left_finish[level])));
   if(level==0)o.face_materials=layer.face_materials;else upper_floors.push_back(std::move(layer));
  }
 }
 d.objects.insert(d.objects.end(),upper_floors.begin(),upper_floors.end());
 // Coated equipment uses its own paint; the lettering material stays exact.
 auto equipment=d.materials[7];equipment.name="Protected Minamo rooftop powder coat";
 equipment.base_color={.86F,.88F,.86F,1};equipment.roughness=.34F;equipment.reflectivity=.07F;
 const auto equipment_slot=std::uint16_t(d.materials.size());d.materials.push_back(equipment);
 d.materials[37].name="Architectural bare metal: Minamo brushed duct and escalator steel";
 d.materials[37].base_color={.55F,.58F,.59F,1};d.materials[37].roughness=.37F;
 for(auto& o:d.objects)if(o.name=="Detail rooftop air handling unit")
  for(auto& face:o.face_materials)if(face==7)face=equipment_slot;
 // Connect the existing retail roles: task lamps remain during cleaning,
 // sales/sign lamps turn off at closing, and the common entry stays safe.
 auto lamp=d.materials[10];lamp.name="Metropolitan continuous emission Minamo warm fixture";
 lamp.base_color={1.F,.88F,.65F,1};lamp.emission=.65F;lamp.double_sided=true;
 const auto lamp_slot=std::uint16_t(d.materials.size());d.materials.push_back(lamp);
 const auto add_lamp=[&](std::string name,std::array<float,3> p,std::array<float,3> size){
  AssetObject v;v.name=std::move(name);v.position=p;v.dimensions=size;v.kind=AssetObjectKind::Plane;v.face_materials.fill(lamp_slot);d.objects.push_back(std::move(v));
 };
 for(int wing=0;wing<2;++wing)for(int floor=0;floor<(wing?5:6);++floor)for(int bay=-1;bay<=1;++bay)
  add_lamp(bay==0?"Detail Minamo ceiling work light [retail:task]":"Detail Minamo ceiling sales light [retail:sales]",
   {(wing?10.5F:-10.5F)+4.333F*float(bay),8.43F+4.4F*float(floor),6.50F},{1.35F,.045F,.14F});
 for(int floor=0;floor<6;++floor)add_lamp("Detail Minamo atrium landing light [retail:task]",
  {0,8.50F+4.4F*float(floor),5.25F},{2.2F,.055F,.18F});
 add_lamp("Detail Minamo front poster washer [retail:sales]",{-12.5F,23.92F,8.94F},{5.7F,.075F,.16F});
 add_lamp("Detail Minamo side poster washer [retail:sales]",{-17.38F,23.16F,-1.6F},{.16F,.075F,10.8F});
 add_lamp("Detail Minamo fascia washer [retail:sales]",{1.F,4.68F,8.85F},{24.F,.065F,.12F});
 for(auto& v:d.objects){
  if(v.name.starts_with("Detail Minamo entrance visible parked glass leaf") ||
     v.name.starts_with("Detail Minamo entrance parked leaf bottom bar") ||
     v.name.starts_with("Detail Minamo entrance parked door handle"))v.name+=" [retail:trading]";
  if(v.name.starts_with("Detail Minamo A-frame directory"))v.name+=" [retail:trading]";
 }
 for(std::size_t i=0;i<d.objects.size();++i)d.objects[i].id=std::uint32_t(i+1);
}
}
