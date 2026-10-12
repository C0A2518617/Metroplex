#pragma once
#include "engine/assets/retro_cafe.h"
#include <algorithm>
#include <string_view>

namespace metroplex::assets::cafe_refinement {
inline AssetUuid id(){return make_test_asset_uuid(0x47524F5741424C45ULL+9);}
inline bool owns_lot(const AssetDocument& d){
 return d.id==id() && d.provenance.starts_with("Metroplex Komorebi cafe v2;") &&
 d.asset_type==AssetBuilderType::Building && d.growable.enabled &&
 d.growable.use==GrowableBuildingUse::Commercial && d.growable.density==GrowableBuildingDensity::Low &&
 d.growable.level==1 && d.growable.footprint_width==6.8F && d.growable.footprint_depth==8.6F &&
 d.growable.road_frontage==6.8F && d.growable.minimum_scale==1 && d.growable.maximum_scale==1 &&
 d.transform.size==1 && d.transform.ground_offset==0 && d.transform.orientation_degrees==0;
}
inline void rebuild(AssetDocument& d){
 rebuild_retro_cafe(d); // The published revision1 generator remains immutable.
 d.provenance="Metroplex Komorebi cafe v2; metre-authored kissaten and complete 6.8 x 8.6 m site; open 08:00-22:30, closing until 23:00";
 d.transform={};d.growable.footprint_width=6.8F;d.growable.footprint_depth=8.6F;
 d.growable.road_frontage=6.8F;d.growable.minimum_scale=d.growable.maximum_scale=1;
 d.materials[0].name="Cafe restrained plaster wear v2";
 d.materials[2].name="Cafe restrained threshold wear v2";
 using P=std::array<float,3>;
 auto box=[&](std::string name,P p,P s,std::uint16_t m){AssetObject o;o.name=std::move(name);o.position=p;o.dimensions=s;o.face_materials.fill(m);d.objects.push_back(std::move(o));};
 std::vector<AssetObject> open_door;
 for(auto& o:d.objects){
  const auto& n=o.name;
  // Furniture bottoms bear on the vinyl top; seated heights now use real metres.
  if(n.starts_with("Cafe round ") || n=="Cafe white saucer" || n=="Cafe coffee cup")o.position[1]+=.10F;
  if(n.starts_with("Cafe chair "))o.position[1]+=.1375F;
  if(n=="Cafe counter stool seat")o.position[1]+=.23F;
  if(n=="Cafe counter stool pedestal"){o.position[1]=.4525F;o.dimensions[1]=.58F;}
  if(n.starts_with("Cafe sample case") || n.find("food model")!=std::string::npos || n=="Cafe pudding sample plate")o.position[1]+=.0825F;
  if(n=="Cafe front clear glazing"){o.position[1]=1.55F;o.dimensions[1]=1.54F;}
  if(n=="Cafe storefront timber window stile"){o.position[1]=1.55F;o.dimensions[1]=1.60F;}
  if(n=="Cafe storefront timber window rail" && o.position[1]<1.F)o.position[1]=.76F;
  if(n=="Cafe front mosaic waist wall"){o.position[1]=.43F;o.dimensions[1]=.66F;}
  if(n=="Burgundy window awning"){o.position[2]=3.34F;o.dimensions[2]=.60F;}
  if(n=="Burgundy awning hanging edge")o.position[2]=3.64F;
  if(n=="Cafe awning timber bracket"){o.position[2]=3.30F;o.dimensions[2]=.54F;}
  if(n=="Cafe fixed awning metal front rail")o.position[2]=3.63F;
  const bool leaf=n.starts_with("Cafe glazed door ") || n=="Cafe door kick panel" || n=="Cafe entrance clear glazing" || n=="Cafe door brass pull";
  if(leaf){
   auto opened=o;const float dx=o.position[0]-1.90F,dz=o.position[2]-3.055F;
   opened.position[0]=1.90F-dz;opened.position[2]=3.055F+dx;
   opened.rotation_degrees[1]=-90.F;opened.name+=" [retail:trading]";open_door.push_back(opened);
   o.name+=" [retail:closed]";
  }else if(n=="Cafe sign wash lens" || n=="Cafe entrance warm lamp" || n=="Cafe front pendant warm bulb")o.name+=" [retail:sales]";
  else if(n=="Cafe hanging warm lens" || n=="Cafe counter underlip warm light" || n=="Cafe lit shelf niche")o.name+=" [retail:task]";
 }
 // Two generous panes replace the busy four-pane storefront. Keep the end jambs.
 std::erase_if(d.objects,[](const auto& o){return (o.name=="Cafe storefront timber window stile" && o.position[0]>-2.F && o.position[0]<0) || (o.name=="Cafe storefront timber window rail" && o.position[1]>1.F && o.position[1]<2.F);});
 box("Cafe storefront timber meeting stile",{-1.F,1.55F,3.105F},{.055F,1.60F,.09F},3);
 d.objects.insert(d.objects.end(),open_door.begin(),open_door.end());
 // One continuous grounded site: a flush front arrival, clear right service lane,
 // and rear apron. No generated 10 x12 plinth or random storey compression.
 box("Cafe complete site stone base",{0,.03F,0},{6.8F,.06F,8.6F},2);
 box("Cafe entry approach stone",{1.34F,.095F,3.72F},{1.30F,.07F,1.16F},2);
 box("Cafe entrance canopy",{1.34F,2.66F,3.37F},{1.36F,.045F,.66F},8);
 box("Cafe entrance canopy fascia",{1.34F,2.595F,3.70F},{1.36F,.09F,.035F},8);
 for(float x:{.76F,1.92F})box("Cafe entrance canopy wall bracket",{x,2.60F,3.31F},{.035F,.11F,.50F},22);
 // Curtains sit inside the glass; their rail/rolled fabric stays present in day.
 auto curtain=d.materials[7];curtain.name="Protected cafe linen curtain";curtain.base_color={.74F,.69F,.56F,1};curtain.roughness=.98F;
 auto linen=std::uint16_t(d.materials.size());d.materials.push_back(curtain);
 box("Cafe front curtain rail",{-1.F,2.34F,2.97F},{2.57F,.055F,.065F},3);
 box("Cafe front linen curtain [retail:closed]",{-1.F,1.55F,2.97F},{2.55F,1.54F,.035F},linen);
 box("Cafe door linen curtain [retail:closed]",{1.34F,1.50F,3.015F},{.94F,1.26F,.025F},linen);
 for(float side:{-1.F,1.F}){
  box("Cafe side curtain rail",{side*2.23F,2.45F,.465F},{.055F,.05F,2.05F},3);
  box("Cafe side linen curtain [retail:closed]",{side*2.23F,1.75F,.465F},{.025F,1.38F,2.05F},linen);
 }
 // Semantic palettes deliberately exclude glazing, Japanese sign, walnut,
 // brass, lamps, curtain, floor and all service equipment.
 struct Palette{const char* id;std::array<float,4> wall,roof,awning,dado,seat;};
 for(const auto& p:std::array<Palette,3>{{
  {"komorebi-burgundy",{.96F,.93F,.85F,1},{.66F,.70F,.64F,1},{.38F,.19F,.22F,1},{.20F,.31F,.25F,1},{.36F,.16F,.18F,1}},
  {"komorebi-forest",{.94F,.91F,.80F,1},{.54F,.61F,.56F,1},{.20F,.33F,.28F,1},{.26F,.33F,.27F,1},{.40F,.24F,.18F,1}},
  {"komorebi-ochre",{.95F,.89F,.78F,1},{.58F,.57F,.51F,1},{.48F,.32F,.18F,1},{.28F,.29F,.23F,1},{.38F,.20F,.17F,1}}
 }}){AssetAppearanceVariant v;v.id=p.id;v.name=p.id;v.weight=1;
  for(auto [slot,color]:std::array<std::pair<std::uint16_t,std::array<float,4>>,5>{{{0,p.wall},{1,p.roof},{8,p.awning},{6,p.dado},{13,p.seat}}}){auto m=d.materials[slot];m.base_color=color;v.overrides.push_back({slot,m});}d.appearances.push_back(std::move(v));}
 for(std::size_t i=0;i<d.objects.size();++i)d.objects[i].id=std::uint32_t(i+1);
}
inline AssetDocument distant_document(const AssetDocument& source){
 auto d=source;
 // Retain enclosure, all openings/state geometry, timber identity and service
 // silhouette. Remove tableware, chair parts and fine service grilles only.
 std::erase_if(d.objects,[](const auto& o){
  const auto n=std::string_view(o.name);
  const bool envelope=n.find("floor")!=n.npos || n.find("wall")!=n.npos || n.find("pier")!=n.npos || n.find("gable")!=n.npos ||
   n=="Cafe cream ceiling" || n=="Cafe front plaster head" || n=="Cafe entrance plaster lintel" || n.find("dado")!=n.npos ||
   n.find("roof")!=n.npos || n.find("gutter")!=n.npos || n.find("downpipe")!=n.npos;
  const bool frontage=n.find("window")!=n.npos || n.find("glazing")!=n.npos || n.find("door")!=n.npos || n.find("curtain")!=n.npos ||
   n.find("entrance")!=n.npos || n.find("awning")!=n.npos || n.find("sign")!=n.npos || n.find("apron")!=n.npos ||
   n.find("site")!=n.npos || n.find("approach")!=n.npos || n.find("threshold")!=n.npos;
  const bool depth=n=="Cafe rear counter body" || n=="Cafe rear counter walnut top" || n=="Cafe back crockery shelf" ||
   n.find("[retail:task]")!=n.npos || n.find("[retail:sales]")!=n.npos || n=="Cafe hanging brass shade" || n=="Cafe front pendant brass shade" ||
   n=="Cafe rear ventilation hood" || n=="Cafe rear meter cabinet";
  return !(envelope||frontage||depth) || n.find("guard")!=n.npos || n.find("upright lip")!=n.npos || n.find("closed end")!=n.npos;
 });
 d.appearances.clear();return d;
}
}
