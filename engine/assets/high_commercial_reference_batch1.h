#pragma once
#include "engine/assets/asset_builder.h"
#include "engine/assets/commercial_reference_geometry.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <utility>

// Reference successors only. Published generators and their save identities stay frozen.
namespace metroplex::assets::high_commercial::reference_batch1 {
using Point=std::array<float,3>;
using commercial_reference_geometry::shallow_panel;
inline AssetObject& box(AssetDocument& d,std::string name,Point p,Point size,unsigned material){
 AssetObject o;o.id=std::uint32_t(d.objects.size()+1);o.name=std::move(name);o.position=p;o.dimensions=size;o.face_materials.fill(std::uint16_t(material));d.objects.push_back(std::move(o));return d.objects.back();
}
inline void palette(AssetDocument& d){
 if(d.materials.size()>15U && d.materials[15].name=="Protected Flash reference navy sign")return;
 if(d.materials.size()>15U)d.materials.resize(15U);
 for(const auto& [name,tint]:std::array<std::pair<const char*,std::array<float,4>>,7>{{
 {"navy sign",{.025F,.045F,.105F,1}}, {"gold lettering",{.84F,.72F,.37F,1}},
 {"red sale sign",{.68F,.025F,.018F,1}}, {"yellow sale sign",{.95F,.76F,.08F,1}},
 {"dark pictogram",{.025F,.035F,.035F,1}}, {"white sign paper",{.88F,.87F,.79F,1}},
 {"glazed blue window",{.12F,.19F,.20F,1}}}}){
 auto m=d.materials[7];m.name=std::string("Protected Flash reference ")+name;m.base_color=tint;m.roughness=.74F;m.emission=0;d.materials.push_back(m);
 }
}
inline void coherent_appearances(AssetDocument& d){
 for(auto& a:d.appearances){for(auto& override:a.overrides)if(override.slot<d.materials.size())override.material=d.materials[override.slot];}
}
inline void rail(AssetDocument& d,float x,float z,float width,bool side,float top){
 box(d,"Detail Flash roof safety rail",{x,top+1.F,z},side?Point{.055F,.055F,width}:Point{width,.055F,.055F},4);
 auto& posts=box(d,"Detail Flash roof safety balusters",{x-(side?0:width*.5F),top+.60F,z-(side?width*.5F:0)}, {.045F,.8F,.045F},4);
 posts.array_count=side?std::array<std::uint32_t,3>{1,1,unsigned(width/.8F)+1}:std::array<std::uint32_t,3>{unsigned(width/.8F)+1,1,1};posts.array_spacing=side?Point{0,0,.8F}:Point{.8F,0,0};
}
inline void roof_fans(AssetDocument& d,float top,float back,float center=0){
 for(float offset:{-5.F,-1.5F,2.F}){const float x=center+offset;
  auto& fan=box(d,"Detail Flash rooftop condenser fan",{x,top+2.27F,back+4},{1.20F,.035F,1.20F},19);fan.kind=AssetObjectKind::Cylinder;fan.segments=12;
  for(float dx:{-.34F,0.F,.34F})box(d,"Detail Flash condenser grille",{x+dx,top+2.30F,back+4},{.035F,.025F,1.1F},9);
 }
 box(d,"Detail Flash roof supported service pipe",{center-2,top+.38F,back+2},{16,.13F,.13F},9);
 for(float offset:{-5.F,-1.5F,2.F})box(d,"Detail Flash roof condenser pipe branches",{center+offset,top+.38F,back+3},{.13F,.13F,2},9);
}
inline void department(AssetDocument& d,bool far){
 d.materials[0].base_color={.88F,.82F,.70F,1};d.materials[0].name="Protected Flash reference warm limestone panels";d.materials[0].texture="";
 d.materials[1].base_color={.065F,.085F,.12F,1};d.materials[3].base_color={.83F,.82F,.77F,1};d.materials[3].texture="";d.materials[11].base_color={.025F,.045F,.105F,1};d.materials[7].base_color={.93F,.90F,.77F,1};
 for(auto& o:d.objects){
  if(o.name=="Roof parapet and coping"){o.position[1]=35.05F;o.dimensions[1]=.30F;}
  if(o.name=="Department tall limestone fin" || o.name=="Department wraparound cornice")o.face_materials.fill(3);
  if(o.name=="Grand department identity supported casing" || o.name=="Grand department upper crest supported casing")o.face_materials.fill(16);
  if(o.name=="Entrance deep cantilever canopy"){o.dimensions[2]=1.20F;o.position[2]=8.65F;}
  if(o.name=="Entrance canopy bearing pier")o.position[2]=9.10F;
 }
 if(far)return;
 // Shallow opaque shop pockets replace the previously blank central sales facade.
 for(int floor=0;floor<5;++floor)for(int bay=0;bay<6;++bay){
  const float x=-10.75F+4.30F*float(bay),y=6.98F+4.10F*float(floor);
  box(d,"Opening Flash department sales sash",{x,y,8.39F},{3.78F,3.30F,.16F},4);
  box(d,"Department sales room proxy [retail:task] [hours:day]",{x,y,8.49F},{3.50F,3.02F,.025F},(floor+bay)%7==0?12:21);
  box(d,"Detail Flash department sash mullion",{x,y,8.53F},{.055F,3.02F,.05F},9);
  box(d,"Detail Flash department sash transom",{x,y-.55F,8.53F},{3.5F,.055F,.05F},9);
  if((floor+bay)%3==1)for(int blind=0;blind<6;++blind)box(d,"Detail Flash department lowered blind slat",{x,y+.78F-.17F*float(blind),8.54F},{3.38F,.045F,.025F},9);
 }
 for(auto& o:d.objects)if(o.name.starts_with("Restaurant room proxy")){o.face_materials.fill(5);}
 for(int bay=0;bay<7;++bay){const float x=-16.2857F+5.42857F*float(bay);
  box(d,"Detail Flash department restaurant warm room backing",{x,32.4F,6.65F},{4.55F,3.5F,.035F},12);
  box(d,"Detail Flash department restaurant real table",{x,31.1F,7.2F},{2.2F,.14F,.8F},8);
  auto& chairs=box(d,"Detail Flash department restaurant chair back",{x-1.55F,31.4F,7.25F},{.48F,.65F,.14F},8);chairs.array_count={2,1,1};chairs.array_spacing={3.1F,0,0};
  box(d,"Detail Flash department restaurant divided sash",{x,32.45F,8.10F},{.07F,3.7F,.05F},4);
 }
 for(float z:{-11.25F,-5.75F,-.25F,5.25F}){
  box(d,"Detail Flash department side restaurant warm backing",{-17.65F,32.4F,z},{.035F,3.5F,4.7F},12);
  box(d,"Detail Flash department side restaurant real table",{-18.2F,31.1F,z},{.8F,.14F,2.2F},8);
 }
 for(float z:{7.94F,-13.94F})rail(d,0,z,37.5F,false,34.8F);
 for(float x:{-18.94F,18.94F})rail(d,x,-3,21.5F,true,34.8F);
 roof_fans(d,34.8F,-14.F);
 for(float x:{-16.F,15.F}){
  box(d,"Detail Flash department entrance planter",{x,.48F,9.6F},{4.5F,.66F,1.05F},3);
  box(d,"Detail Flash department entrance low greenery",{x,.99F,9.6F},{4.15F,.44F,.85F},14);
  box(d,"Detail Flash department street directory",{x*1.12F,1.7F,9.65F},{.65F,2.65F,.12F},15);
 }
 for(float x:{-15.F,0.F,15.F}){
  box(d,"Detail Flash department pedestrian guard",{x,.49F,16.5F},{1.85F,.10F,.10F},9);
  for(float dx:{-.8F,.8F})box(d,"Detail Flash department guard ground posts",{x+dx,.31F,16.5F},{.10F,.45F,.10F},9);
 }
 for(float y:{3.65F,4.45F})box(d,"Detail Flash department gold fascia pinstripe",{0,y,8.67F},{22.5F,.035F,.025F},16);
 for(const auto& tint:std::array<std::array<float,4>,3>{{{.80F,.79F,.74F,1},{.74F,.74F,.71F,1},{.85F,.84F,.79F,1}}}){auto paving=d.materials[3];paving.name="Protected Flash reference pale street paving "+std::to_string(d.materials.size());paving.base_color=tint;d.materials.push_back(paving);}
 for(unsigned phase=0;phase<3;++phase){
  for(unsigned front=0;front<2;++front){
   auto& slab=box(d,"Detail Flash department pale street paving panels",{-21.F+2.F*float(phase),.123F,front?9.F:-17.F},{1.96F,.01F,1.96F},22U+phase);slab.kind=AssetObjectKind::Plane;
   slab.array_count={(24U-phase)/3U,1U,front?5U:2U};slab.array_spacing={6.F,0,2.F};
  }
  for(float x:{-21.F,21.F}){auto& slab=box(d,"Detail Flash department pale side street paving panels",{x,.123F,-13.F+2.F*float(phase)},{1.96F,.01F,1.96F},22U+phase);slab.kind=AssetObjectKind::Plane;slab.array_count={1U,1U,(13U-phase)/3U};slab.array_spacing={0,0,6.F};}
 }
 for(float x:{-13.8F,5.8F,13.8F}){
  box(d,"Detail Flash department street display backing",{x,1.65F,7.65F},{3.9F,2.1F,.04F},20);
  box(d,"Detail Flash department street display counter",{x,.75F,7.8F},{3.7F,.18F,.36F},8);
  for(float dx:{-1.1F,0.F,1.1F})box(d,"Detail Flash department street display goods",{x+dx,1.3F,7.88F},{.6F,.8F,.25F},dx==0?16:20);
 }
 auto limestone=d.materials[0];limestone.name="Protected Flash reference subtle warm side limestone band";limestone.base_color={.73F,.70F,.63F,1};d.materials.push_back(limestone);
 auto& bands=box(d,"Department side alternating warm limestone panels",{-19.03F,6.975F,-3.F},{.025F,3.85F,22.F},25);bands.array_count={1,3,1};bands.array_spacing={0,8.2F,0};shallow_panel(bands,2);
}
inline void electronics(AssetDocument& d,bool far){
 d.materials[0].base_color={.67F,.68F,.63F,1};d.materials[0].name="Protected Flash reference electronics concrete";
 d.materials[1].base_color={.69F,.025F,.018F,1};d.materials[11].base_color={.68F,.025F,.018F,1};d.materials[3].base_color={.72F,.72F,.69F,1};d.materials[4].base_color={.38F,.42F,.42F,1};
 d.materials[5].reflectivity=.10F;d.materials[5].roughness=.08F;
 if(far)return;
 for(auto& o:d.objects){
  if(o.name=="Hikari large primary identity face [retail:sign]" || o.name=="Hikari product directory face [retail:sign]")o.face_materials.fill(17);
  if(o.name=="Hikari large primary identity supported casing" || o.name=="Hikari product directory supported casing")o.face_materials.fill(20);
  if(o.name=="Hikari closed sales block"){o.position[1]=24.35F;o.dimensions[1]=23.5F;}
  if(o.name=="Detail rooftop air handling unit" && o.position[0]==2.F){o.position[1]=38.0F;o.dimensions={3.8F,3.2F,3.2F};}
  if(o.name=="Detail rooftop intake grille" && o.position[0]==2.F){o.position[1]=39.62F;o.dimensions={3.5F,.04F,2.9F};}
  if(o.name.find("stair")!=std::string::npos && o.name.find("glass")==std::string::npos && o.name.find("mullion")==std::string::npos && o.position[0]>9.F && o.position[0]<12.F)o.position[2]+=5.F;
 }
 // Distinctive red/white/yellow retailer advertisements remain separate from the shell.
 box(d,"Hikari primary white product strip",{-1.5F,26.3F,8.73F},{18.8F,2.6F,.025F},20);
 box(d,"Hikari primary yellow camera badge",{6.0F,26.7F,8.77F},{3.3F,2.6F,.025F},18);
 box(d,"Hikari secondary white product strip",{-1.5F,16.3F,8.73F},{18.8F,3.3F,.025F},20);
 box(d,"Hikari secondary yellow offer badge",{4.3F,16.3F,8.77F},{5.7F,3.25F,.025F},18);
 box(d,"Hikari sales floor sash",{-1.5F,10.7F,8.36F},{18.4F,3.65F,.20F},4);
 auto& clear_sales=box(d,"Hikari sales floor clear glazing [retail:task] [hours:day]",{-1.5F,10.7F,8.49F},{18.05F,3.3F,.025F},5);shallow_panel(clear_sales);
 for(float x:{-9.F,-5.25F,-1.5F,2.25F,6.F}){
  box(d,"Detail Flash electronics sales sash mullion",{x,10.7F,8.54F},{.08F,3.3F,.06F},9);
 }
 box(d,"Hikari lower sales bearing block",{-1.5F,6.65F,-1.F},{21.F,3.7F,18.F},0);
 box(d,"Hikari showroom rear weather wall",{-1.5F,10.55F,-9.85F},{21.F,4.1F,.30F},0);
 for(float x:{-11.35F,8.35F})box(d,"Hikari showroom structural wall pier",{x,10.55F,-1.F},{1.3F,4.1F,18.F},0);
 box(d,"Hikari showroom lower spandrel",{-1.5F,8.68F,8.F},{21.F,.36F,.28F},0);
 box(d,"Hikari showroom supported sales floor",{-1.5F,8.60F,-1.F},{20.4F,.16F,17.4F},3);
 box(d,"Hikari dedicated showroom bright back wall",{-1.5F,10.55F,3.6F},{18.4F,3.6F,.10F},20);
 auto& gondolas=box(d,"Detail Flash electronics dedicated showroom gondola",{-8.3F,9.8F,6.1F},{3.1F,2.F,.70F},20);gondolas.array_count={4,1,2};gondolas.array_spacing={4.5F,0,1.7F};
 for(float dx:{-1.F,0.F,1.F}){
  auto& television=box(d,"Detail Flash electronics dedicated showroom television",{-8.3F+dx,11.2F,6.1F},{.78F,.90F,.13F},19);television.array_count={4,1,2};television.array_spacing={4.5F,0,1.7F};
  auto& screen=box(d,"Detail Flash electronics dedicated showroom screen",{-8.3F+dx,11.2F,6.18F},{.65F,.75F,.025F},21);screen.array_count={4,1,2};screen.array_spacing={4.5F,0,1.7F};
 }
 box(d,"Hikari sale entrance fascia",{-1.5F,6.4F,8.55F},{21.0F,2.15F,.18F},17);
 box(d,"Hikari sale yellow headline",{-1.5F,6.4F,8.66F},{6.6F,2.0F,.03F},18);
 for(float y:{14.9F,20.F,24.6F,31.6F})for(float x:{-9.F,-4.F,1.F,6.F}){
  box(d,"Detail Flash electronics sign floodlight arm",{x,y+.2F,9.25F},{.10F,.10F,1.1F},9);
  box(d,"Detail Flash electronics sign floodlight",{x,y+.30F,9.75F},{.55F,.24F,.32F},20);
 }
 // The street equipment follows the original side facade and keeps the public entry clear.
 for(float y:{7.F,14.8F,22.6F,30.4F}){
  box(d,"Detail Flash electronics side window frame",{-12.04F,y,-2},{.10F,2.1F,2.7F},4);
  box(d,"Detail Flash electronics side window",{-12.11F,y,-2},{.025F,1.8F,2.4F},21);
  auto& vent=box(d,"Detail Flash electronics wall ventilation",{-12.12F,y+1.5F,2},{.28F,.55F,.55F},9);vent.kind=AssetObjectKind::Cylinder;vent.rotation_degrees[2]=90;vent.segments=8;
 }
 box(d,"Detail Flash electronics side drainage riser",{-12.13F,18.3F,-7.4F},{.13F,35.4F,.13F},9);
 for(float z:{-8.F,-7.3F})box(d,"Detail Flash electronics roof access ladder rail",{-12.22F,20.F,z},{.09F,33.F,.09F},9);
 auto& rung=box(d,"Detail Flash electronics roof access ladder rungs",{-12.22F,4.F,-7.65F},{.09F,.055F,.7F},9);rung.array_count={1,61,1};rung.array_spacing={0,.55F,0};
 for(float x:{-10.8F,10.8F}){
  box(d,"Detail Flash electronics sale street board",{x,1.30F,11.3F},{1.05F,2.3F,.22F},17);
  box(d,"Detail Flash electronics board yellow edge",{x,1.30F,11.43F},{.90F,2.12F,.025F},18);
 }
 roof_fans(d,36.1F,-10.F);
 for(auto& o:d.objects)if(o.name=="Detail Flash rooftop condenser fan" && o.position[0]==2.F){o.position[0]=.9F;o.position[1]=39.70F;}
 auto& second_fan=box(d,"Detail Flash electronics large rooftop plant second fan",{3.1F,39.70F,-6.F},{1.20F,.035F,1.20F},19);second_fan.kind=AssetObjectKind::Cylinder;second_fan.segments=12;
 box(d,"Detail Flash electronics large rooftop plant front intake",{2.F,38.0F,-4.36F},{3.5F,1.9F,.025F},19);
 auto& blades=box(d,"Detail Flash electronics large plant intake blades",{.45F,38.F,-4.33F},{.065F,1.85F,.025F},9);blades.array_count={10,1,1};blades.array_spacing={.34F,0,0};
 for(float z:{-1.5F,4.8F})box(d,"Detail Flash electronics visible side conduit riser",{-12.30F,18.4F,z},{.18F,35.5F,.18F},9);
 box(d,"Detail Flash electronics street vending machine",{-13.3F,1.4F,4.8F},{1.2F,2.5F,.85F},17);
 auto& product_window=box(d,"Detail Flash electronics vending machine product window",{-13.95F,1.65F,4.8F},{.025F,1.3F,.68F},20);shallow_panel(product_window,2);
 box(d,"Detail Flash electronics street sale wagon",{2.F,.80F,10.8F},{3.8F,1.25F,1.2F},18);
 for(float x:{.5F,1.5F,2.5F,3.5F})box(d,"Detail Flash electronics wagon sale cartons",{x,1.55F,10.8F},{.8F,.35F,.9F},20);
 for(float x:{-1.F,7.F}){
  box(d,"Detail Flash electronics sale nobori grounded pole",{x,1.9F,11.7F},{.065F,3.5F,.065F},9);
  box(d,"Detail Flash electronics red sale nobori",{x+.48F,2.2F,11.7F},{.85F,2.55F,.025F},17);
 }
 auto& ground_stands=box(d,"Detail Flash electronics ground shop display stand",{2.F,.72F,7.8F},{3.F,.95F,.6F},20);ground_stands.array_count={2,1,1};ground_stands.array_spacing={4.F,0,0};
 auto& ground_tv=box(d,"Detail Flash electronics ground shop display television",{2.F,1.85F,7.85F},{2.7F,1.4F,.13F},19);ground_tv.array_count={2,1,1};ground_tv.array_spacing={4.F,0,0};
 auto& ground_screen=box(d,"Detail Flash electronics ground shop display screen",{2.F,1.85F,7.93F},{2.4F,1.1F,.025F},21);ground_screen.array_count={2,1,1};ground_screen.array_spacing={4.F,0,0};
 auto& capsule_base=box(d,"Detail Flash electronics capsule toy machine base",{8.6F,.65F,9.3F},{.65F,.95F,.65F},17);capsule_base.array_count={2,1,1};capsule_base.array_spacing={.9F,0,0};
 auto& capsule_head=box(d,"Detail Flash electronics capsule toy machine dome",{8.6F,1.43F,9.3F},{.62F,.66F,.62F},20);capsule_head.kind=AssetObjectKind::Sphere;capsule_head.segments=8;capsule_head.array_count={2,1,1};capsule_head.array_spacing={.9F,0,0};
 auto& capsule_coin=box(d,"Detail Flash electronics capsule machine coin panel",{8.6F,.8F,9.64F},{.35F,.2F,.025F},19);capsule_coin.array_count={2,1,1};capsule_coin.array_spacing={.9F,0,0};
}
inline void showa(AssetDocument& d,bool far){
 d.materials[0].base_color={1.F,1.F,.98F,1};d.materials[0].name="Commercial repeating texture: Showa small ceramic tile";d.materials[0].texture="commercial_square_tile_offwhite_v01";d.materials[0].texture_scale_m=4.F;
 d.materials[1].base_color={.37F,.19F,.14F,1};d.materials[1].name="Protected Flash reference Showa oxidised red panels";
 d.materials[3].base_color={.68F,.67F,.60F,1};d.materials[4].base_color={.20F,.22F,.20F,1};d.materials[11].base_color={.18F,.19F,.17F,1};d.materials[7].base_color={.89F,.85F,.68F,1};
 if(far)return;
 d.objects.erase(std::remove_if(d.objects.begin(),d.objects.end(),[](const auto& o){return o.name.starts_with("Detail Showa tank") || o.name=="Detail Showa supported water tank" || o.name.starts_with("Showa department landmark plaque");}),d.objects.end());
 for(auto& o:d.objects){
  if(o.name=="Showa main projecting horizontal cornice" || o.name=="Showa main west return cornice"){o.dimensions[1]=.12F;}
  if(o.name=="Showa tiled facade narrow vertical pilaster")o.face_materials.fill(4);
  if(o.name=="Showa annex shallow recessed ribbon frame"){o.dimensions[0]=11.8F;o.face_materials.fill(4);}
  if(o.name.starts_with("Showa annex retail room proxy"))o.face_materials.fill(21);
  if(o.name=="Showa annex supported horizontal visor"){o.dimensions[2]=.3F;o.dimensions[1]=.10F;}
  if(o.name=="Entrance deep cantilever canopy"){o.position={-7.F,3.4F,8.55F};o.dimensions={24.F,.08F,.3F};o.face_materials.fill(1);}
  if(o.name=="Entrance canopy bearing pier")o.position[2]=8.8F;
  if(o.name.starts_with("Showa restaurant floor identity")){o.position[1]=35.8F;o.position[2]=7.8F;o.dimensions[1]=o.name.find("face")!=std::string::npos?2.5F:2.7F;o.face_materials.fill(o.name.find("face")!=std::string::npos?20:4);}
  if(o.name.starts_with("Showa department entrance identity") && o.name.find("face")!=std::string::npos){o.position={-7.F,3.45F,10.33F};o.dimensions={23.6F,.9F,.035F};o.face_materials.fill(1);}
  if(o.name.starts_with("Showa department entrance identity") && o.name.find("casing")!=std::string::npos){o.position={-7.F,3.45F,10.3F};o.dimensions={24.F,1.1F,.12F};o.face_materials.fill(1);}
  if(o.name=="Roof parapet and coping" && o.position[1]>30.F){o.position[1]=34.4F;o.dimensions[1]=.3F;}
 }
 // A framed continuous department-store window grid distinguishes the old main wing.
 for(int floor=0;floor<6;++floor)for(int bay=0;bay<5;++bay){
  const float x=-16.55F+4.25F*float(bay),y=7.0F+4.20F*float(floor);
  box(d,"Opening Flash Showa main sash",{x,y,8.40F},{3.65F,3.68F,.16F},4);
  box(d,"Showa main sales room proxy [retail:task] [hours:day]",{x,y,8.50F},{3.35F,3.38F,.025F},21);
  box(d,"Detail Flash Showa narrow bronze mullion",{x,y,8.54F},{.07F,3.38F,.045F},9);
 }
 for(int floor=0;floor<6;++floor)for(int bay=0;bay<4;++bay){
  const float y=7.0F+4.20F*float(floor),z=-10.9F+5.2F*float(bay);
  box(d,"Opening Flash Showa side sash",{-19.40F,y,z},{.16F,3.68F,4.55F},4);
  box(d,"Showa side sales room proxy [retail:task] [hours:day]",{-19.50F,y,z},{.025F,3.38F,4.25F},21);
  box(d,"Detail Flash Showa side bronze mullion",{-19.54F,y,z},{.045F,3.38F,.07F},9);
 }
 for(int floor=0;floor<5;++floor)for(float x:{8.3F,12.F,15.7F})box(d,"Detail Flash Showa annex sash mullion",{x,6.9F+4.2F*float(floor),8.37F},{.075F,1.85F,.04F},9);
 for(const auto& [x,width]:std::array<std::pair<float,float>,4>{{{6.675F,1.05F},{10.15F,1.5F},{13.85F,1.5F},{17.325F,1.05F}}}){auto& infill=box(d,"Detail Flash Showa annex red window separation",{x,6.9F,8.40F},{width,1.86F,.025F},1);infill.array_count={1,5,1};infill.array_spacing={0,4.2F,0};shallow_panel(infill);}
 for(float x:{-17.65F,-15.45F}){auto& mullion=box(d,"Detail Flash Showa fine bronze front grid",{x,7.F,8.56F},{.065F,3.38F,.025F},9);mullion.array_count={5,6,1};mullion.array_spacing={4.25F,4.2F,0};shallow_panel(mullion);}
 for(float z:{-12.3F,-9.5F}){auto& mullion=box(d,"Detail Flash Showa fine bronze side grid",{-19.56F,7.F,z},{.025F,3.38F,.065F},9);mullion.array_count={1,6,4};mullion.array_spacing={0,4.2F,5.2F};shallow_panel(mullion,2);}
 for(float x:{-18.1F,4.1F}){auto& edge=box(d,"Showa white tiled perimeter facade pier",{x,17.7F,8.61F},{1.6F,25.8F,.05F},0);shallow_panel(edge);}
 auto& crown=box(d,"Showa white tiled solid crown frieze",{-7.F,32.45F,8.61F},{24.F,3.5F,.05F},0);shallow_panel(crown);
 auto& side_crown=box(d,"Showa white tiled side crown frieze",{-19.61F,32.45F,-3.F},{.05F,3.5F,22.F},0);shallow_panel(side_crown,2);
 box(d,"Showa vertical gold rim directory",{-16.3F,21.9F,8.63F},{2.65F,14.2F,.24F},16);
 box(d,"Showa vertical charcoal directory face",{-16.3F,21.9F,8.78F},{2.42F,13.95F,.035F},19);
 box(d,"Showa gold rim central crest",{-7.F,28.0F,8.65F},{2.8F,3.1F,.25F},16);
 box(d,"Showa charcoal central crest face",{-7.F,28.0F,8.81F},{2.5F,2.8F,.035F},19);
 box(d,"Showa side supported white campaign banner",{-19.60F,22.F,-10.5F},{.18F,17.F,2.6F},20);
 auto& side_crest=box(d,"Detail Flash Showa side landmark crest",{-19.67F,28.F,-.4F},{.14F,3.0F,2.8F},19);shallow_panel(side_crest,2);
 for(float z:{7.94F,-13.94F})rail(d,-7,z,23.5F,false,34.2F);
 for(float x:{-18.94F,4.94F})rail(d,x,-3,21.5F,true,34.2F);
 for(float x:{.1F,.8F})box(d,"Detail Flash Showa roof headhouse ladder rail",{x,35.9F,-6.73F},{.075F,3.3F,.075F},9);
 auto& ladder=box(d,"Detail Flash Showa roof headhouse ladder rungs",{.45F,34.5F,-6.73F},{.70F,.055F,.075F},9);ladder.array_count={1,10,1};ladder.array_spacing={0,.30F,0};
 for(float y:{.65F,2.2F})for(float x:{-14.F,.5F})box(d,"Detail Flash Showa shop display shelf",{x,y,8.10F},{5.0F,.08F,.05F},8);
 for(float x:{-14.F,.5F})for(float dx:{-1.6F,-.8F,0.F,.8F,1.6F})box(d,"Detail Flash Showa shop display goods",{x+dx,1.1F,8.14F},{.55F,.65F,.08F},20);
 for(float y:{8.F,18.F,28.F})box(d,"Detail Flash Showa facade drain brackets",{-18.7F,y,8.60F},{.35F,.12F,.10F},9);
 box(d,"Detail Flash Showa facade drainage pipe",{-18.65F,17.6F,8.62F},{.12F,33.5F,.12F},9);
 for(float x:{-12.F,-3.F}){box(d,"Detail Flash Showa shop pavement menu",{x,1.1F,10.8F},{.75F,1.7F,.18F},20);}
 for(auto& o:d.objects)o.id=std::uint32_t(&o-d.objects.data()+1);
}
inline void galleria(AssetDocument& d,bool far){
 d.materials[0].base_color={1.F,1.F,.98F,1};d.materials[0].name="Commercial repeating texture: Galleria ceramic tile";d.materials[0].texture="commercial_square_tile_offwhite_v01";d.materials[0].texture_scale_m=4.F;
 d.materials[1].base_color={.24F,.28F,.27F,1};d.materials[3].base_color={.77F,.77F,.73F,1};d.materials[11].base_color={.10F,.17F,.14F,1};d.materials[4].base_color={.39F,.42F,.41F,1};
 if(far)return;
 for(auto& o:d.objects)if(o.name=="Roof parapet and coping"){o.position[1]=61.5F;o.dimensions[1]=.30F;}
 auto& mullions=box(d,"Detail Flash Galleria front split sash",{-6.75F,16.F,5.24F},{.065F,2.03F,.05F},9);mullions.array_count={4,11,1};mullions.array_spacing={4.5F,3.5F,0};
 auto& side_mullions=box(d,"Detail Flash Galleria side split sash",{-9.24F,16.F,-8.33F},{.05F,2.03F,.065F},9);side_mullions.array_count={1,11,3};side_mullions.array_spacing={0,3.5F,5.33F};
 for(float x:{-10.6F,10.6F}){
  box(d,"Detail Flash Galleria entrance planter",{x,.44F,10.4F},{2.1F,.58F,.85F},3);
  box(d,"Detail Flash Galleria entrance shrubs",{x,.85F,10.4F},{1.90F,.36F,.70F},14);
 }
 for(float y:{22.7F,29.7F,36.7F})box(d,"Galleria street facing vertical tenant directory",{9.35F,y,5.6F},{1.0F,4.7F,.32F},y>30?1:11);
 box(d,"Galleria side restaurant directory",{-9.40F,27.5F,-7.F},{.22F,8.5F,2.2F},11);
 box(d,"Galleria side restaurant directory white insert",{-9.55F,28.1F,-7.F},{.035F,2.8F,1.95F},20);
 for(float x:{-6.75F,2.25F})for(float y:{19.5F,40.5F,55.1F}){
  box(d,"Detail Flash Galleria visible store display shelf",{x,y-.60F,5.14F},{3.5F,.09F,.035F},8);
  for(float dx:{-.9F,0.F,.9F})box(d,"Detail Flash Galleria display merchandise",{x+dx,y-.3F,5.16F},{.52F,.48F,.035F},20);
 }
 for(float z:{4.94F,-10.94F})rail(d,0,z,17.5F,false,61.3F);
 for(float x:{-8.94F,8.94F})rail(d,x,-3,15.5F,true,61.3F);
 for(float z:{7.93F,-11.93F})rail(d,0,z,23.5F,false,13.8F);
 roof_fans(d,61.3F,-11.F);
 for(float z:{-6.F,-3.2F,-.4F}){
  box(d,"Detail Flash Galleria terrace condenser",{-10.5F,14.7F,z},{1.0F,1.45F,2.0F},20);
  auto& fan=box(d,"Detail Flash Galleria terrace condenser fan",{-11.03F,14.7F,z},{.04F,.92F,.92F},19);fan.kind=AssetObjectKind::Cylinder;fan.rotation_degrees[2]=90;fan.segments=10;
 }
 box(d,"Detail Flash Galleria entrance screen",{-10.5F,1.4F,11.2F},{1.4F,2.35F,.25F},19);
 box(d,"Detail Flash Galleria entrance screen face",{-10.5F,1.4F,11.35F},{1.18F,2.1F,.025F},20);
 box(d,"Detail Flash Galleria tactile entrance strip",{-5,.16F,11.7F},{.70F,.025F,5.2F},18);
 box(d,"Detail Flash Galleria corner electric sign casing",{-11.8F,7.8F,8.65F},{1.35F,7.2F,.30F},4);
 auto& electric=box(d,"Detail Flash Galleria corner electric sign face",{-11.8F,7.8F,8.83F},{1.15F,7.0F,.025F},10);shallow_panel(electric);
 auto& guide=box(d,"Detail Flash Galleria podium tenant guide panel",{-6.8F,7.8F,8.47F},{3.4F,2.4F,.08F},11);shallow_panel(guide);
 for(float x:{-10.6F,10.6F})for(float dx:{-.55F,0.F,.55F}){auto& shrub=box(d,"Detail Flash Galleria leafy entrance shrub [shared:foliage]",{x+dx,1.0F,10.4F},{.8F,.7F,.7F},14);shrub.kind=AssetObjectKind::Sphere;shrub.segments=6;}
}
inline void hotel(AssetDocument& d,bool far){
 d.materials[0].base_color={.72F,.69F,.59F,1};d.materials[0].name="Protected Flash reference hotel beige tile";d.materials[0].texture="wall_tile_beige_01";
 d.materials[1].base_color={.21F,.20F,.17F,1};d.materials[3].base_color={.62F,.61F,.56F,1};d.materials[11].base_color={.16F,.15F,.11F,1};d.materials[12].base_color={.52F,.40F,.22F,1};d.materials[4].base_color={.24F,.26F,.24F,1};
 auto bronze=d.materials[1];bronze.name="Protected Flash reference hotel dedicated bronze podium";bronze.base_color={.22F,.21F,.18F,1};d.materials.push_back(bronze);
 if(far){for(auto& o:d.objects)if(o.name=="Hotel banquet podium")o.face_materials.fill(22);return;}
 d.objects.erase(std::remove_if(d.objects.begin(),d.objects.end(),[](const auto& o){return o.name=="Hotel banquet window reveal" || o.name.starts_with("Hotel banquet room proxy");}),d.objects.end());
 for(auto& o:d.objects){
  if(o.name.starts_with("Hotel slab crown identity")){o.position[1]=65.75F;o.dimensions[1]=o.name.find("face")!=std::string::npos?2.6F:2.8F;}
  if(o.name.starts_with("Hotel entry identity"))o.position[1]=4.05F;
  if(o.position[1]<13.1F && o.face_materials[0]==0)o.face_materials.fill(22);
  if(o.name=="Hotel banquet hall supported podium"){o.position[1]=6.075F;o.dimensions[1]=2.55F;}
  if(o.name=="Roof parapet and coping" && o.position[1]>60.F){o.position[1]=67.4F;o.dimensions[1]=.3F;}
  if(o.name=="Hotel arrival canopy ground column")o.face_materials.fill(22);
 }
 for(float x:{-14.F,-5.F,4.F,13.F}){
  box(d,"Opening Flash hotel broad banquet frame",{x,9.2F,8.30F},{8.2F,3.65F,.18F},19);
  box(d,"Hotel banquet room proxy [retail:task] [hours:extended]",{x,9.2F,8.42F},{7.85F,3.30F,.025F},5);
  box(d,"Detail Flash hotel banquet divided sash",{x,9.2F,8.47F},{.10F,3.3F,.05F},9);
  auto& backing=box(d,"Detail Flash hotel banquet warm interior backing",{x,9.2F,6.90F},{7.85F,3.3F,.035F},12);shallow_panel(backing);
  box(d,"Detail Flash hotel banquet real interior table",{x,8.35F,7.65F},{5.2F,.14F,.65F},8);
  auto& chairs=box(d,"Detail Flash hotel banquet real chair backs",{x-1.7F,8.65F,7.65F},{.55F,.6F,.12F},8);chairs.array_count={3,1,1};chairs.array_spacing={1.7F,0,0};shallow_panel(chairs);
 }
 for(float z:{-8.F,-2.F,4.F}){
  box(d,"Opening Flash hotel broad side banquet frame",{-19.20F,9.2F,z},{.18F,3.65F,5.4F},19);
  box(d,"Hotel side banquet room proxy [retail:task] [hours:extended]",{-19.32F,9.2F,z},{.025F,3.3F,5.0F},5);
  box(d,"Detail Flash hotel side banquet divided sash",{-19.36F,9.2F,z},{.05F,3.3F,.10F},9);
  auto& backing=box(d,"Detail Flash hotel side banquet warm backing",{-17.9F,9.2F,z},{.035F,3.3F,5.0F},12);shallow_panel(backing,2);
  box(d,"Detail Flash hotel side banquet real interior table",{-18.6F,8.35F,z},{.65F,.14F,3.4F},8);
 }
 box(d,"Hotel banquet upper bearing shell",{0,12.025F,-2.F},{38.F,1.95F,20.F},22);
 box(d,"Hotel banquet rear bearing wall",{0,9.2F,-11.85F},{38.F,3.7F,.30F},22);
 box(d,"Hotel banquet supported floor",{0,7.35F,-2.F},{37.5F,.15F,19.5F},3);
 for(float x:{-18.55F,-9.5F,-.5F,8.5F,18.55F})box(d,"Hotel banquet front structural aperture pier",{x,9.2F,8.F},{.8F,3.7F,.30F},22);
 for(float z:{-11.6F,-5.F,1.F,7.5F})box(d,"Hotel banquet side structural aperture pier",{-18.85F,9.2F,z},{.30F,3.7F,.7F},22);
 auto& louvers=box(d,"Detail Flash hotel Japanese timber dining louvers",{-17.65F,9.2F,8.53F},{.09F,3.3F,.06F},8);louvers.array_count={18,1,1};louvers.array_spacing={.43F,0,0};shallow_panel(louvers);
 for(float z:{5.94F,-9.94F})rail(d,4,z,21.5F,false,67.2F);
 for(float x:{-6.94F,14.94F})rail(d,x,-2,15.5F,true,67.2F);
 roof_fans(d,67.2F,-10.F,4.F);
 for(float y:{1.5F,3.1F,4.7F}){
  box(d,"Detail Flash hotel side service condenser",{-19.4F,y,-8.F},{.7F,1.2F,1.35F},20);
  auto& fan=box(d,"Detail Flash hotel service condenser fan",{-19.78F,y,-8.F},{.04F,.76F,.76F},19);fan.kind=AssetObjectKind::Cylinder;fan.rotation_degrees[2]=90;fan.segments=10;
 }
 for(float x:{-17.F,-15.8F,-14.6F}){
  box(d,"Detail Flash hotel street vending machine",{x,1.35F,9.1F},{1.F,2.4F,.65F},x>-16?20:17);
  box(d,"Detail Flash hotel vending product window",{x,1.6F,9.46F},{.77F,1.1F,.025F},21);
 }
 box(d,"Detail Flash hotel entrance blue noren",{-5,2.7F,10.7F},{3.6F,.60F,.08F},15);
 box(d,"Detail Flash hotel arrival canopy identity fascia",{8,3.95F,15.01F},{17,.95F,.08F},11);
 box(d,"Detail Flash hotel entrance information stand",{-11.5F,1.4F,10.1F},{1.2F,2.2F,.25F},19);
 box(d,"Detail Flash hotel entrance information paper",{-11.5F,1.4F,10.25F},{1.F,1.95F,.025F},20);
 box(d,"Detail Flash hotel tactile entrance strip",{-5,.16F,12.2F},{.65F,.025F,6.0F},18);
 auto& antenna=box(d,"Detail Flash hotel roof antenna mast",{12.F,69.4F,-8.F},{.08F,4.3F,.08F},9);(void)antenna;
 box(d,"Detail Flash hotel roof lightning conductor",{-5.F,69.2F,3.F},{.07F,3.9F,.07F},9);
 for(float z:{-6.F,-2.F,2.F}){
  box(d,"Detail Flash hotel terrace dedicated condenser",{-14.5F,14.3F,z},{1.45F,1.9F,1.6F},20);
  auto& fan=box(d,"Detail Flash hotel terrace dedicated condenser fan",{-15.25F,14.3F,z},{.04F,1.05F,1.05F},19);fan.kind=AssetObjectKind::Cylinder;fan.rotation_degrees[2]=90;fan.segments=8;
 }
 auto& emblem=box(d,"Detail Flash hotel dedicated podium emblem",{17.F,10.3F,8.52F},{2.5F,2.4F,.10F},22);shallow_panel(emblem);
 auto& corner=box(d,"Detail Flash hotel Japanese corner welcome sign",{-18.6F,9.2F,8.55F},{.85F,3.5F,.10F},22);shallow_panel(corner);
 for(auto& o:d.objects)o.id=std::uint32_t(&o-d.objects.data()+1);
}
inline void entertainment(AssetDocument& d,bool far){
 d.materials[0].base_color={.54F,.60F,.61F,1};d.materials[0].name="Commercial repeating texture: entertainment grey ceramic tile";d.materials[0].texture="commercial_square_tile_offwhite_v01";d.materials[0].texture_scale_m=4.F;
 d.materials[1].base_color={.34F,.36F,.35F,1};d.materials[11].base_color={.04F,.19F,.10F,1};d.materials[4].base_color={.20F,.24F,.24F,1};
 if(far)return;
 const std::array<unsigned,12> colors{20,17,20,20,18,18,20,17,11,17,18,15};
 for(auto& o:d.objects){
  if(o.name.starts_with("Koyo floor directory")){o.position[0]=6.45F;o.dimensions[0]=o.name.find("face")!=std::string::npos?10.4F:10.6F;if(o.name.find("face")!=std::string::npos){const int floor=std::clamp(int(std::lround((o.position[1]-6.9F)/4.2F)),0,11);o.face_materials.fill(std::uint16_t(colors[std::size_t(floor)]));}}
  if(o.name.starts_with("Koyo crown karaoke identity")){const bool face=o.name.find("face")!=std::string::npos;o.position={0,57.2F,face?8.96F:8.8F};o.dimensions[0]=21.0F;o.dimensions[1]=face?3.6F:3.8F;o.face_materials.fill(15);}
  if(o.name.starts_with("Koyo entrance shared directory") && o.name.find("face")!=std::string::npos)o.face_materials.fill(20);
 }
 d.objects.erase(std::remove_if(d.objects.begin(),d.objects.end(),[](const auto& o){return o.position[2]>7.8F && o.position[0]<5.0F && (o.name=="Opening Koyo shallow sash" || o.name.starts_with("Koyo karaoke room proxy") || o.name.starts_with("Koyo restaurant room proxy"));}),d.objects.end());
 auto tile=d.materials[0];tile.name="Commercial repeating texture: entertainment beige front tile";tile.base_color={.88F,.80F,.65F,1};d.materials.push_back(tile);
 box(d,"Koyo lower front beige tile wall",{-5.7F,18.5F,8.15F},{12.4F,27.4F,.13F},22);
 for(int floor=0;floor<12;++floor){const float y=6.9F+4.2F*float(floor);
  box(d,"Opening Flash Koyo paired front sash",{-5.8F,y,8.35F},{7.F,2.95F,.16F},4);
  box(d,floor>=7?"Koyo karaoke room proxy [retail:task] [hours:night]":"Koyo restaurant room proxy [retail:task] [hours:extended]",{-5.8F,y,8.46F},{6.7F,2.65F,.025F},floor%3==0?13:21);
  box(d,"Detail Flash Koyo paired window mullion",{-5.8F,y,8.50F},{.075F,2.65F,.05F},9);
 }
 for(int floor=0;floor<12;++floor)box(d,"Koyo projecting side tenant directory",{12.65F,6.9F+4.2F*float(floor),8.65F},{1.45F,3.85F,.30F},colors[std::size_t(floor)]);
 for(int floor=0;floor<6;++floor){const float y=7.2F+8.4F*float(floor);
  box(d,"Detail Flash Koyo side condenser",{-12.30F,y,-.5F},{.55F,1.5F,1.65F},20);
  auto& fan=box(d,"Detail Flash Koyo side condenser fan",{-12.61F,y,-.5F},{.04F,.95F,.95F},19);fan.kind=AssetObjectKind::Cylinder;fan.rotation_degrees[2]=90;fan.segments=10;
  auto& vent=box(d,"Detail Flash Koyo side kitchen exhaust",{-12.3F,y+1.3F,4.7F},{.5F,.6F,.6F},9);vent.kind=AssetObjectKind::Cylinder;vent.rotation_degrees[2]=90;vent.segments=8;
 }
 box(d,"Detail Flash Koyo side exhaust riser",{-12.35F,28.F,-7.4F},{.65F,54.F,.65F},9);
 for(float z:{3.2F,-4.3F})box(d,"Detail Flash Koyo side utility conduit",{-12.25F,27.F,z},{.10F,52.F,.10F},9);
 // A supported escape stair runs beside the rear wall, inside the original lot.
 for(int floor=0;floor<12;++floor){const float base=.15F+4.2F*float(floor);
  box(d,"Detail Flash Koyo rear escape landing",{-13.6F,base,-8.3F},{2.4F,.16F,2.4F},9);
  for(int step=0;step<8;++step)box(d,"Detail Flash Koyo rear supported stair tread",{-13.6F,base+.525F*float(step+1),-7.2F+.41F*float(step)},{2.0F,.15F,.44F},9);
  auto& guard=box(d,"Detail Flash Koyo rear diagonal safety guard",{-14.7F,base+2.65F,-5.75F},{.06F,5.5F,.06F},4);guard.rotation_degrees[0]=38.F;
 }
 for(float z:{-9.4F,-3.9F})box(d,"Detail Flash Koyo grounded stair bearing post",{-14.7F,25.4F,z},{.14F,50.5F,.14F},4);
 roof_fans(d,55.2F,-10.F);
 for(float x:{-9.8F,1.5F,9.8F}){
  box(d,"Detail Flash Koyo pavement menu stand",{x,1.2F,10.1F},{1.1F,1.9F,.22F},19);
  box(d,"Detail Flash Koyo pavement menu paper",{x,1.2F,10.24F},{.92F,1.7F,.025F},20);
 }
 auto& noren=box(d,"Detail Flash Koyo shared lobby blue noren",{-6.2F,2.6F,10.7F},{1.1F,.6F,.035F},15);noren.array_count={3,1,1};noren.array_spacing={1.2F,0,0};shallow_panel(noren);
 box(d,"Detail Flash Koyo street vending machine",{-13.4F,1.4F,6.F},{1.1F,2.5F,.8F},20);
 auto& vending=box(d,"Detail Flash Koyo vending product display",{-13.98F,1.65F,6.F},{.025F,1.25F,.63F},21);shallow_panel(vending,2);
 for(auto& o:d.objects)o.id=std::uint32_t(&o-d.objects.data()+1);
}
inline void cinema(AssetDocument& d,bool far){
 d.materials[0].base_color={1.F,1.F,.98F,1};d.materials[0].name="Commercial repeating texture: cinema pale ceramic tile";d.materials[0].texture="commercial_square_tile_offwhite_v01";d.materials[0].texture_scale_m=4.F;
 d.materials[1].base_color={.17F,.19F,.28F,1};d.materials[1].name="Protected Flash reference cinema blue purple cladding";
 d.materials[11].base_color={.075F,.18F,.19F,1};d.materials[3].base_color={.65F,.65F,.61F,1};d.materials[4].base_color={.20F,.24F,.25F,1};
 if(far)return;
 auto neon=d.materials[7];neon.name="Metropolitan continuous emission protected cinema neon";neon.base_color={.32F,.85F,.76F,1};neon.emission=.35F;d.materials.push_back(neon);
 auto brown=d.materials[0];brown.name="Commercial repeating texture: cinema lower brown tile";brown.base_color={.55F,.42F,.28F,1};d.materials.push_back(brown);
 d.objects.erase(std::remove_if(d.objects.begin(),d.objects.end(),[](const auto& o){return o.name=="Hoshi cinema shallow acoustic facade rib" || o.name=="Cinema original abstract poster art";}),d.objects.end());
 for(auto& o:d.objects){
  if(o.name.starts_with("Hoshi department entry identity"))o.face_materials.fill(o.name.find("face")!=std::string::npos?11:4);
  if(o.name.starts_with("Hoshi cinema upper identity"))o.face_materials.fill(o.name.find("face")!=std::string::npos?11:4);
  if(o.name.starts_with("Cinema original poster frame"))o.face_materials.fill(o.name.find("face")!=std::string::npos?19:4);
  if(o.name=="Cinema poster title band")o.face_materials.fill(11);
  if(o.name=="Roof parapet and coping" && o.position[1]>36.8F){o.position[1]=36.8F;o.dimensions[1]=.3F;}
  if(o.name.starts_with("Detail bicycle ") || o.name=="Detail cycle rack grounded"){
   const int cycle=int(std::lround((o.position[0]-8.5F)/.65F));if(cycle>=0 && cycle<4){o.position[0]=cycle<2?15.5F+.65F*float(cycle):-16.2F+.65F*float(cycle-2);o.position[1]*=1.2F;for(auto& size:o.dimensions)size*=1.2F;}
  }
 }
 for(unsigned cell=0;cell<3;++cell){auto photograph=d.materials[7];photograph.name="Commercial photograph: Hoshi dedicated film artwork [atlas:3:1:"+std::to_string(cell)+"]";photograph.texture="hc76_cinema_movie_art_v01";photograph.base_color={1,1,1,1};photograph.emission=0;photograph.roughness=.7F;d.materials.push_back(photograph);
  auto& art=box(d,"Detail Flash cinema dedicated photographic film poster",{-12.F+9.F*float(cell),12.6F,8.79F},{4.75F,.01F,4.15F},24U+cell);art.kind=AssetObjectKind::Plane;art.rotation_degrees[0]=90;
 }
 for(int i=0;i<18;++i){
  auto& rib=box(d,"Detail Flash cinema acoustic facade rib",{-17.5F+2.F*float(i),28.F,8.26F},{.09F,.01F,10.8F},4);rib.kind=AssetObjectKind::Plane;rib.rotation_degrees[0]=90;
 }
 for(float x:{-15.F,-10.F,-5.F,0.F,5.F,10.F,15.F}){
  box(d,"Detail Flash cinema foyer split sash",{x,20.1F,8.43F},{.065F,2.8F,.04F},9);
  box(d,"Detail Flash cinema foyer horizontal sash",{x,19.55F,8.43F},{3.85F,.065F,.04F},9);
 }
 auto& front_tile=box(d,"Cinema lower brown tile fascia",{0,6.9F,8.02F},{36.F,4.15F,.025F},23);shallow_panel(front_tile);
 auto& side_tile=box(d,"Cinema lower brown side tile fascia",{-18.02F,6.9F,-2.5F},{.025F,4.15F,21.F},23);shallow_panel(side_tile,2);
 auto& schedule=box(d,"Cinema front supported timetable",{-7.5F,25.7F,8.48F},{12.4F,2.5F,.08F},20);shallow_panel(schedule);
 auto& side_board=box(d,"Cinema side screening information panel",{-18.25F,28.3F,-2.5F},{.15F,2.7F,16.5F},11);shallow_panel(side_board,2);
 for(int side=0;side<2;++side){
  box(d,"Detail Flash cinema upper roof safety rail",side?Point{-17.95F,37.55F,-2.5F}:Point{-7.5F,37.55F,7.95F},side?Point{.05F,.05F,20.5F}:Point{20.5F,.05F,.05F},4);
  auto& posts=box(d,"Detail Flash cinema upper roof safety posts",side?Point{-17.95F,37.05F,-12.75F}:Point{-17.75F,37.05F,7.95F},{.045F,1.F,.045F},4);
  posts.array_count=side?std::array<std::uint32_t,3>{1,1,13}:std::array<std::uint32_t,3>{13,1,1};posts.array_spacing=side?Point{0,0,1.6F}:Point{1.6F,0,0};shallow_panel(posts,side?2U:0U);
 }
 box(d,"Detail Flash cinema upper roof service pipe",{-7.5F,36.95F,-11.F},{16,.13F,.13F},9);
 for(float x:{-12.5F,-9.F,-5.5F})box(d,"Detail Flash cinema upper roof pipe branch",{x,36.95F,-10.F},{.13F,.13F,2.F},9);
 for(float x:{-12.F,-3.F,6.F}){
  box(d,"Detail Flash cinema poster lamp arm",{x,15.2F,8.9F},{.06F,.06F,.50F},9);
  box(d,"Detail Flash cinema poster lamp head",{x,15.2F,9.15F},{.35F,.18F,.22F},19);
 }
 for(float y:{7.F,15.5F})for(float z:{-9.F,-3.F,3.F}){
  box(d,"Opening Flash cinema side sash",{-18.22F,y,z},{.12F,2.1F,2.4F},4);
  box(d,"Cinema side room proxy [retail:task] [hours:day]",{-18.30F,y,z},{.025F,1.85F,2.15F},21);
 }
 for(float x:{-14.F,12.F}){
  box(d,"Detail Flash cinema street planter",{x,.47F,9.7F},{3.F,.64F,.85F},1);
  box(d,"Detail Flash cinema street planter shrubs",{x,.93F,9.7F},{2.8F,.42F,.70F},14);
  box(d,"Detail Flash cinema pavement menu",{x,1.2F,10.9F},{1.1F,1.9F,.18F},19);
  box(d,"Detail Flash cinema pavement menu paper",{x,1.2F,11.01F},{.92F,1.7F,.025F},20);
 }
 box(d,"Detail Flash cinema recessed entrance noren",{-5,2.7F,8.5F},{3.6F,.65F,.08F},15);
 box(d,"Detail Flash cinema street nobori grounded pole",{-14.5F,1.85F,11.7F},{.065F,3.4F,.065F},9);
 auto& flag=box(d,"Detail Flash cinema street sale nobori",{-14.1F,2.1F,11.7F},{.75F,2.5F,.025F},17);shallow_panel(flag);
 box(d,"Detail Flash cinema side drainage riser",{-18.2F,17.5F,-11.5F},{.12F,34.5F,.12F},9);
 for(const auto& [x,top]:std::array<std::pair<float,float>,2>{{{.6F,36.6F},{15.6F,33.6F}}})box(d,"Detail Flash cinema headhouse service conduit",{x+1.6F,top+1.4F,-9.5F},{.11F,2.8F,.11F},9);
 for(auto& o:d.objects)o.id=std::uint32_t(&o-d.objects.data()+1);
}
inline void refine(AssetDocument& d,std::size_t slot,bool far){
 if(slot!=14 && slot!=60 && slot!=69 && slot!=32 && slot!=13 && slot!=74 && slot!=76)return;
 palette(d);
 if(slot==14)department(d,far);else if(slot==60)electronics(d,far);else if(slot==69)showa(d,far);else if(slot==32)galleria(d,far);else if(slot==13)hotel(d,far);else if(slot==74)entertainment(d,far);else cinema(d,far);
 if(!far && (slot==32 || slot==13 || slot==69 || slot==74 || slot==76))for(auto& o:d.objects){
  const bool room=o.name.find("room proxy")!=std::string::npos;
  const bool opening=(slot==69 || slot==74 || slot==76) && o.name.starts_with("Opening ");
  const bool slim69=slot==69 && (o.name=="Detail Flash Showa narrow bronze mullion" || o.name=="Detail Flash Showa side bronze mullion" || o.name=="Detail Flash roof safety balusters");
  const bool poster76=slot==76 && (o.name.starts_with("Cinema original poster frame") || o.name=="Cinema poster protected paper" || o.name=="Cinema poster title band");
  const bool cinema76=slot==76 && (o.name=="Hoshi department horizontal cornice" || o.name=="Hoshi department side floor band" || o.name.starts_with("Hoshi department entry identity") || o.name.starts_with("Hoshi cinema upper identity") || o.name.starts_with("Detail Flash cinema foyer ") || o.name.starts_with("Detail Flash cinema pavement menu"));
  if(room || opening || slim69 || poster76 || cinema76){const bool side=o.rotation_degrees[1]==0 && ((o.dimensions[0]<=.25F && o.dimensions[2]>.25F) || o.name=="Detail Flash Showa side bronze mullion" || (o.name=="Detail Flash roof safety balusters" && o.array_count[2]>1));shallow_panel(o,side?(o.position[0]>0?3U:2U):0U);}
 }
 coherent_appearances(d);
 d.provenance+="; Flash HIGH fixed Japanese reference batch1";
 if(!far)d.mesh_path="models/high_commercial/"+std::to_string(slot)+"_letters_flash_v3.obj";
}
}
