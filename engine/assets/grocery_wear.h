#pragma once
#include "engine/assets/grocery_operations.h"

namespace metroplex::assets::grocery_wear {
inline AssetUuid id(){return grocery_operations::id();}
inline bool owns_lot(const AssetDocument& d){
 return d.asset_type==AssetBuilderType::Building && d.id==id() &&
 d.provenance.starts_with("Metroplex grocery wear v4;") && d.growable.enabled &&
 d.growable.use==GrowableBuildingUse::Commercial && d.growable.density==GrowableBuildingDensity::Low &&
 d.growable.level==1 && d.growable.footprint_width==4.5F && d.growable.footprint_depth==6.F &&
 d.growable.road_frontage==4.5F && d.growable.minimum_scale==1 && d.growable.maximum_scale==1 &&
 d.transform.size==1 && d.transform.ground_offset==0 && d.transform.orientation_degrees==0;
}
inline void rebuild(AssetDocument& d,bool simplified=false){
 grocery_operations::rebuild(d,simplified);
 d.provenance="Metroplex grocery wear v4; restrained local floor traffic and exterior plaster moisture marks; unchanged revision3 geometry, palettes, produce, hours and lighting";
 // Semantic copies preserve every physical material value and texture coordinate.
 // They affect only the lot top and two exposed lower sidewall faces: equipment,
 // wall interiors, upper plaster, glass, stock and all other surfaces stay clean.
 const auto clone=[&](std::uint16_t source,const char* name){
  auto material=d.materials[source];material.name=name;
  const auto index=std::uint16_t(d.materials.size());d.materials.push_back(material);
  for(auto& appearance:d.appearances){
   const auto it=std::find_if(appearance.overrides.begin(),appearance.overrides.end(),
    [&](const auto& value){return value.slot==source;});
   if(it!=appearance.overrides.end()){
    auto override=*it;override.slot=index;override.material.name=name;
    appearance.overrides.push_back(std::move(override));
   }
  }
  return index;
 };
 const auto slot=[&](const char* name){return std::uint16_t(std::distance(d.materials.begin(),
  std::find_if(d.materials.begin(),d.materials.end(),[&](const auto& m){return m.name==name;})));};
 const auto floor=clone(slot("Protected washable concrete floor"),"Grocery restrained floor wear v4");
 const auto wall=clone(slot("Architectural fine plaster walls"),"Grocery restrained wall wear v4");
 for(auto& object:d.objects){
  if(object.name=="Grocery complete original-scale paved lot")object.face_materials[4]=floor;
  if(object.name=="Grocery side wall below window")object.face_materials[object.position[0]<0?2:3]=wall;
 }
}
inline AssetDocument document(){AssetDocument d;d.id=id();d.name="Corner Grocery";rebuild(d);return d;}
inline AssetDocument distant_document(const AssetDocument& source){
 if(!owns_lot(source))return source;
 auto d=source;rebuild(d,true);d.materials=source.materials;d.appearances.clear();return d;
}
inline AssetDocument compact_document(const AssetDocument& source){return distant_document(source);}
}
