#pragma once
#include "engine/assets/grocery_wear.h"

namespace metroplex::assets::grocery_merchandising {
inline AssetUuid id(){return grocery_wear::id();}
inline bool owns_lot(const AssetDocument& d){
 return d.asset_type==AssetBuilderType::Building && d.id==id() &&
 d.provenance.starts_with("Metroplex grocery merchandising v5;") && d.growable.enabled &&
 d.growable.use==GrowableBuildingUse::Commercial && d.growable.density==GrowableBuildingDensity::Low &&
 d.growable.level==1 && d.growable.footprint_width==4.5F && d.growable.footprint_depth==6.F &&
 d.growable.road_frontage==4.5F && d.growable.minimum_scale==1 && d.growable.maximum_scale==1 &&
 d.transform.size==1 && d.transform.ground_offset==0 && d.transform.orientation_degrees==0;
}
inline void rebuild(AssetDocument& d,bool simplified=false){
 grocery_wear::rebuild(d,simplified);
 // The author has not seen the source photograph. These changes interpret the
 // parent's observation notes; their dimensions and layout are design decisions.
 d.provenance="Metroplex grocery merchandising v5; authored interpretation of parent observation notes, photograph not inspected by author; yellow offers, bagged corner, coloured crates, one banner and deeper rear selling display";
 using P=std::array<float,3>;
 auto slot=[&](std::string_view n){return std::uint16_t(std::distance(d.materials.begin(),std::find_if(d.materials.begin(),d.materials.end(),[&](const auto&m){return m.name==n;})));};
 auto clone=[&](std::uint16_t source,const char* name,std::array<float,4> color){auto m=d.materials[source];m.name=name;m.base_color=color;const auto i=std::uint16_t(d.materials.size());d.materials.push_back(m);return i;};
 const auto wood=slot("Protected pale crate timber"),metal=slot("Protected shop steel fixtures"),glass=slot("Architectural clear glazing");
 const auto yellow=clone(metal,"Protected merchandising yellow card edge",{.96F,.80F,.15F,1});
 const auto blue=clone(metal,"Protected merchandising blue reusable crate",{.18F,.34F,.42F,1});
 const auto ochre=clone(metal,"Protected merchandising ochre reusable crate",{.58F,.41F,.17F,1});
 const auto cloth=clone(wood,"Protected merchandising cream banner cloth",{.93F,.88F,.66F,1});d.materials[cloth].texture.clear();
 const auto plastic=clone(glass,"Protected merchandising clear plastic bag",{.90F,.95F,.93F,.12F});
 // Replace three small tickets rather than overlaying duplicate price signs.
 for(auto& o:d.objects){
  if(o.name.starts_with("Grocery Japanese matched produce price") &&
     ((o.position[0]<0 && o.position[2]>1.9F)||(o.position[0]>0 && o.position[2]<1.F))){
   const auto original=o.face_materials[0];auto m=d.materials[original];
   m.name="Protected merchandising yellow offer "+std::to_string(o.id);m.base_color={1.F,.93F,.35F,1.F};
   const auto offer=std::uint16_t(d.materials.size());d.materials.push_back(m);
   o.dimensions={.49F,.245F,.018F};o.position[1]+=.0275F;o.face_materials.fill(yellow);o.face_materials[0]=offer;
  }
  if((o.name.starts_with("Grocery crate low front lip")||o.name.starts_with("Grocery crate supported high rear rim")||o.name.starts_with("Grocery crate side rim")) && o.position[0]>0 && o.position[2]>1.0F && o.position[2]<1.9F)o.face_materials.fill(blue);
  if(o.name.starts_with("Grocery photographic rear wall")){o.position[0]=-1.F;o.dimensions[0]=1.65F;}
 }
 auto box=[&](std::string name,P p,P size,std::uint16_t material,std::string_view tag)->AssetObject&{
  AssetObject o;o.id=std::uint32_t(d.objects.size()+1);o.name=std::move(name);o.position=p;o.dimensions=size;o.face_materials.fill(material);
  if(!tag.empty()){grocery_operations::role(o,tag);}
  d.objects.push_back(std::move(o));return d.objects.back();
 };
 // Two thin transparent bags wrap the existing citrus pairs. Neither the
 // four original low-poly fruit nor the photographic tray patches are changed.
 // The bottom pole touches the inclined timber backing in the gap between
 // the two square-photo rows (local Z=0); the neck overlaps the bag top.
 const float backingY=.31F+.045F+.171010072F*.52F;
 for(float x:{-1.34F,-1.14F}){
  const float centerY=backingY+.0875F*.93969262F,centerZ=2.54F+.0875F*.342020143F;
  auto& bag=box("Grocery merchandising clear citrus pair bag",{x,centerY,centerZ},{.14F,.15F,.25F},plastic,"[retail:open]");
  bag.kind=AssetObjectKind::Sphere;bag.segments=6;bag.rotation_degrees[0]=20.F;
  auto& neck=box("Grocery merchandising gathered clear bag neck",{x,centerY+.09F*.93969262F,centerZ+.09F*.342020143F},{.038F,.06F,.048F},plastic,"[retail:open]");
  neck.kind=AssetObjectKind::Sphere;neck.segments=6;neck.rotation_degrees[0]=20.F;
 }
 // One portable nobori, removed with the front stalls. Labels use their native
 // horizontal/square aspect; no stretched vertical price image or new bitmap.
 box("Grocery merchandising banner weighted base",{-2.02F,.18F,2.34F},{.30F,.12F,.32F},blue,"[retail:open]");
 box("Grocery merchandising banner mast",{-2.03F,1.28F,2.34F},{.028F,2.08F,.028F},metal,"[retail:open]");
 box("Grocery merchandising banner top arm",{-1.875F,2.185F,2.34F},{.34F,.025F,.025F},metal,"[retail:open]");
 box("Grocery merchandising connected banner cloth",{-1.865F,1.60F,2.348F},{.31F,1.20F,.008F},cloth,"[retail:open]");
 for(float y:{1.04F,2.14F})box("Grocery merchandising banner pole tie",{-2.025F,y,2.348F},{.045F,.025F,.035F},yellow,"[retail:open]");
 auto& badge=box("Grocery merchandising banner fresh greens badge [face +Z]",{-1.865F,1.63F,2.356F},{.278F,.278F,.008F},cloth,"[retail:open]");badge.face_materials[0]=slot("Grocery photographic produce: komatsuna");
 auto& title=box("Grocery merchandising banner shop badge [face +Z]",{-1.865F,1.96F,2.356F},{.284F,.071F,.008F},cloth,"[retail:open]");title.face_materials[0]=slot("Protected Aoba Japanese shop sign");
 box("Grocery merchandising banner lower green accent [face +Z]",{-1.865F,1.15F,2.356F},{.278F,.035F,.008F},slot("Protected natural green leaves"),"[retail:open]");
 // Real shelf depth, stock silhouettes and the wider stock backing direct the
 // eye toward a rear selling bay. The actual service door remains unobstructed.
 for(float x:{-1.68F,-.78F})box("Grocery merchandising rear shelf grounded-on-counter upright",{x,1.41F,-1.77F},{.035F,.94F,.035F},metal,"");
 for(float y:{1.16F,1.76F}){
  box("Grocery merchandising rear selling shelf",{-1.23F,y,-1.64F},{1.02F,.04F,.32F},wood,"");
  for(float x:{-1.48F,-.98F}){
   box("Grocery merchandising rear stocked colour bin",{x,y+.12F,-1.64F},{.40F,.20F,.25F},y<1.5F?blue:ochre,"[retail:trading]");
   auto& stock=box("Grocery merchandising rear stock face [face +Z]",{x,y+.12F,-1.505F},{.18F,.18F,.02F},wood,"[retail:trading]");stock.face_materials[0]=slot(y<1.5F?"Grocery photographic produce: potato":"Grocery photographic produce: tomato");
  }
 }
}
inline AssetDocument document(){AssetDocument d;d.id=id();d.name="Corner Grocery";rebuild(d);return d;}
inline AssetDocument distant_document(const AssetDocument& source){if(!owns_lot(source))return source;auto d=source;rebuild(d,true);d.materials=source.materials;d.appearances.clear();return d;}
inline AssetDocument compact_document(const AssetDocument& source){return distant_document(source);}
}
