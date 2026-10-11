#pragma once
#include "engine/assets/grocery_rebuild.h"
#include <algorithm>
#include <string_view>

namespace metroplex::assets::grocery_operations {
inline AssetUuid id(){return grocery_rebuild::id();}
inline bool owns_lot(const AssetDocument& d){
 return d.asset_type==AssetBuilderType::Building && d.id==id() &&
 d.provenance.starts_with("Metroplex grocery operations v3") && d.growable.enabled &&
 d.growable.use==GrowableBuildingUse::Commercial && d.growable.density==GrowableBuildingDensity::Low &&
 d.growable.level==1 && d.growable.footprint_width==4.5F && d.growable.footprint_depth==6.F &&
 d.growable.road_frontage==4.5F && d.growable.minimum_scale==1 && d.growable.maximum_scale==1 &&
 d.transform.size==1 && d.transform.ground_offset==0 && d.transform.orientation_degrees==0;
}
// Preserve production face annotations and the Grocery loose detail prefix.
inline void role(AssetObject& object,std::string_view tag){
 const auto face=object.name.rfind(" [face ");
 object.name.insert(face==std::string::npos?object.name.size():face," "+std::string(tag));
}
inline void rebuild(AssetDocument& d,bool simplified=false){
 grocery_rebuild::rebuild(d,simplified);
 d.provenance="Metroplex grocery operations v3; compact Japanese produce shop; Open 08:00-20:00, Closing 20:00-20:30, Closed otherwise; authored dimensions and generated photographic material patches";
 // The six original display assemblies are consecutive, beginning at each deck.
 // Assign the whole assembly: legs, crate, produce, prices and clips withdraw together.
 bool display=false,front=false;
 for(auto& object:d.objects){
  if(object.name=="Grocery supported display deck"){display=true;front=object.position[2]>2.F;}
  if(object.name=="Grocery cashier grounded cabinet")display=false;
  if(display)role(object,front?"[retail:open]":"[retail:trading]");
  else if(object.name=="Grocery rear service lamp lens")role(object,"[retail:security]");
  else if(object.name=="Grocery forward warm lamp lens" || (object.name=="Grocery ceiling lamp warm lens" && object.position[0]>0))role(object,"[retail:sales]");
  else if(object.name.starts_with("Grocery photographic rear wall") || object.name.starts_with("Grocery photographic cashier side wall") || object.name=="Grocery rear shelf task lamp" || object.name=="Grocery ceiling lamp warm lens")role(object,"[retail:task]");
  else if(object.name=="Grocery Aoba four-to-one shop sign")role(object,"[retail:sign]");
 }
 using P=std::array<float,3>;
 auto material=[&](std::string_view name){
  auto it=std::find_if(d.materials.begin(),d.materials.end(),[&](const auto& m){return m.name==name;});
  return std::uint16_t(std::distance(d.materials.begin(),it));
 };
 const auto metal=material("Protected shop steel fixtures"),wood=material("Protected pale crate timber"),
 timber=material("Protected display timber"),dark=material("Protected equipment grille and dial ink"),
 lamp=material("Metropolitan continuous emission: grocery lamp lens");
 auto shutterMaterial=d.materials[metal];shutterMaterial.name="Protected grocery shutter enamel";
 shutterMaterial.base_color={.65F,.68F,.63F,1.F};shutterMaterial.roughness=.76F;
 const auto shutter=std::uint16_t(d.materials.size());d.materials.push_back(shutterMaterial);
 auto illuminatedSign=d.materials[material("Protected Aoba Japanese shop sign")];
 illuminatedSign.name="Protected grocery operations externally lit shop sign";illuminatedSign.emission=0.F;
 const auto signSlot=std::uint16_t(d.materials.size());d.materials.push_back(illuminatedSign);
 for(auto& object:d.objects)if(object.name.starts_with("Grocery Aoba four-to-one shop sign"))object.face_materials[0]=signSlot;
 auto box=[&](std::string name,P pos,P size,std::uint16_t mat,std::string_view tag={})->AssetObject&{
  AssetObject o;o.id=std::uint32_t(d.objects.size()+1);o.name=std::move(name);o.position=pos;o.dimensions=size;o.face_materials.fill(mat);
  if(!tag.empty()){
   role(o,tag);
  }
  d.objects.push_back(std::move(o));
  return d.objects.back();
 };
 // Tracks contact the rear faces of the original loadbearing posts; the closed
 // curtain meets the housing underside and compressible floor seal without a gap.
 for(float x:{-1.80F,1.30F})box("Grocery operations shutter grounded guide track",{x,1.245F,1.47F},{.08F,2.25F,.12F},metal);
 box("Grocery operations closed shutter curtain",{-.25F,1.2625F,1.425F},{3.10F,2.215F,.055F},shutter,"[retail:closed]");
 box("Grocery operations closed shutter ground seal",{-.25F,.1375F,1.425F},{3.10F,.035F,.06F},dark,"[retail:closed]");
 // Sparse broad horizontal folds, rather than an unbounded collection of tiny slats.
 auto& folds=box("Grocery operations closed shutter shallow folds",{-.25F,.26F,1.459F},{3.02F,.014F,.013F},metal,"[retail:closed]");
 folds.array_count={1,18,1};folds.array_spacing={0,.115F,0};
 box("Grocery operations shutter lifting grip",{-.25F,.45F,1.484F},{.25F,.055F,.037F},metal,"[retail:closed]");
 // Closing leaves the entrance fully raised for staff clearance. The front two
 // portable stands are folded and their empty crates stacked in a separate bay.
 // All storage stays left of x=-.81 and behind the trading displays.
 for(int n=0;n<2;++n){
  const float y=.12F+float(n)*.25F;
  box("Grocery operations stored crate floor",{-1.17F,y+.025F,-.65F},{.72F,.05F,.44F},wood,"[retail:stored]");
  for(float x:{-1.51F,-.83F})box("Grocery operations stored crate side",{x,y+.15F,-.65F},{.04F,.20F,.44F},wood,"[retail:stored]");
  for(float z:{-.85F,-.45F})box("Grocery operations stored crate end",{-1.17F,y+.15F,z},{.64F,.20F,.04F},wood,"[retail:stored]");
 }
 // Two folded front stands remain visible during tidying. Four further folded
 // stands appear only after all trading assemblies have been withdrawn.
 for(int n=0;n<6;++n){
  const float x=-1.52F+float(n)*.10F;
  const auto tag=n<2?"[retail:stored]":"[retail:closed]";
  for(float z:{-.34F,-.10F})box("Grocery operations folded stand grounded leg",{x,.53F,z},{.035F,.82F,.035F},timber,tag);
  box("Grocery operations folded stand hinge rail",{x,.955F,-.22F},{.055F,.03F,.30F},metal,tag);
 }
 // Down-facing supported lenses illuminate the stock and clear aisle during
 // trading; fixture bodies remain in all states while their task emission changes.
 for(float x:{-1.60F,1.10F})box("Grocery operations stock downlight lens",{x,2.4175F,2.40F},{.36F,.010F,.055F},lamp,"[retail:sales]");
 // Sign wash has an explicit wall bracket, arm, housing and downward lamp face.
 for(float x:{-.82F,.32F}){
  box("Grocery operations sign light wall bracket",{x,3.105F,1.62F},{.07F,.12F,.04F},metal);
  box("Grocery operations sign light projecting arm",{x,3.145F,1.72F},{.025F,.025F,.18F},metal);
  box("Grocery operations sign light housing",{x,3.1275F,1.81F},{.23F,.05F,.07F},metal);
  box("Grocery operations sign wash lens",{x,3.0975F,1.81F},{.19F,.01F,.05F},lamp,"[retail:sign]");
 }
}
inline AssetDocument document(){AssetDocument d;d.id=id();d.name="Corner Grocery";rebuild(d);return d;}
inline AssetDocument distant_document(const AssetDocument& source){
 if(!owns_lot(source))return source;
 auto d=source;rebuild(d,true);d.materials=source.materials;d.appearances.clear();return d;
}
inline AssetDocument compact_document(const AssetDocument& source){return distant_document(source);}
}
