#pragma once
#include "engine/assets/grocery_merchandising.h"
#include "engine/assets/grocery_market_lettering.h"

namespace metroplex::assets::first4_baseline_grocery {
inline AssetUuid id(){return grocery_merchandising::id();}
inline bool owns_lot(const AssetDocument& d){
 return d.asset_type==AssetBuilderType::Building && d.id==id() &&
 d.provenance.starts_with("Metroplex grocery market finish v6;") && d.growable.enabled &&
 d.growable.use==GrowableBuildingUse::Commercial && d.growable.density==GrowableBuildingDensity::Low &&
 d.growable.level==1 && d.growable.footprint_width==4.5F && d.growable.footprint_depth==6.F &&
 d.growable.road_frontage==4.5F && d.growable.minimum_scale==1 && d.growable.maximum_scale==1 &&
 d.transform.size==1 && d.transform.ground_offset==0 && d.transform.orientation_degrees==0;
}
inline void rebuild(AssetDocument& d,bool simplified=false){
 grocery_merchandising::rebuild(d,simplified);
 // The author has not inspected the source photograph. This is an authored
 // interpretation of the parent's observation notes, not a measured replica.
 d.provenance="Metroplex grocery market finish v6; authored parent-observation interpretation, source photograph not inspected by author; mixed reusable-crate supports, basket trolley and glazed rear service leaf";
 using P=std::array<float,3>;
 auto slot=[&](std::string_view name){return std::uint16_t(std::distance(d.materials.begin(),std::find_if(d.materials.begin(),d.materials.end(),[&](const auto& m){return m.name==name;})));};
 const auto metal=slot("Protected shop steel fixtures"),blue=slot("Protected merchandising blue reusable crate"),
 ochre=slot("Protected merchandising ochre reusable crate"),dark=slot("Protected equipment grille and dial ink"),glass=slot("Architectural clear glazing");
 auto doorMaterial=d.materials[metal];doorMaterial.name="Protected market finish light service door";doorMaterial.base_color={.74F,.77F,.71F,1};
 const auto door=std::uint16_t(d.materials.size());d.materials.push_back(doorMaterial);
 // Revision-six tile treatment reuses only the existing floor-top semantic slot.
 // Wall wear, equipment plinth material and every face binding stay unchanged.
 auto& floor=d.materials[slot("Grocery restrained floor wear v4")];
 floor.name="Grocery beige tiled floor wear v6";floor.texture.clear();
 floor.base_color={.72F,.64F,.49F,1.F};floor.roughness=.72F;
 // Replace only the four feet of the front-left citrus table and right-middle
 // carrot table. All original decks, tray supports, stock meshes and UVs remain.
 std::erase_if(d.objects,[](const auto& o){
  if(!o.name.starts_with("Grocery timber stand grounded leg"))return false;
  return (o.position[0]<-.65F && o.position[2]>2.20F) ||
         (o.position[0]>.65F && o.position[2]>1.10F && o.position[2]<1.85F);
 });
 std::uint32_t nextId=1;for(const auto& o:d.objects)nextId=std::max(nextId,o.id+1);
 auto box=[&](std::string name,P position,P dimensions,std::uint16_t material,std::string_view tag={})->AssetObject&{
  AssetObject o;o.id=nextId++;o.name=std::move(name);o.position=position;o.dimensions=dimensions;o.face_materials.fill(material);
  if(!tag.empty()){grocery_operations::role(o,tag);}
  d.objects.push_back(std::move(o));return d.objects.back();
 };
 auto supportCrate=[&](float x,float z,float bottom,float height,float width,float depth,std::uint16_t color,std::string_view tag){
  box("Grocery market crate loadbearing body",{x,bottom+height/2,z},{width,height,depth},color,tag);
  // Raised ribs have real thickness and contact the container shell. They do
  // not repeat over coplanar outer faces or alter the deck support height.
  for(float side:{-1.F,1.F}){
   auto& ribs=box("Grocery market crate raised vertical ribs",{x-width*.35F,bottom+height/2,z+side*(depth/2+.007F)},
                 {.024F,height-.026F,.014F},metal,tag);
   ribs.array_count={3,1,1};ribs.array_spacing={width*.35F,0,0};
  }
 };
 supportCrate(-1.24F,2.54F,.12F,.14F,.94F,.44F,blue,"[retail:open]");
 constexpr float tier=.62F/3.F;
 for(int n=0;n<3;++n)supportCrate(.99F,1.48F,.12F+float(n)*tier,tier,.50F,.58F,n==1?ochre:blue,"[retail:trading]");
 // Basket trolley occupies the narrow left-front apron, outside the central
 // 1.1m aisle, the right service passage, the produce feet and the banner base.
 for(float x:{-2.105F,-1.855F})for(float z:{1.755F,2.045F}){
  auto& wheel=box("Grocery market basket trolley caster wheel",{x,.165F,z},{.09F,.025F,.09F},dark,"[retail:trading]");
  wheel.kind=AssetObjectKind::Cylinder;wheel.segments=8;wheel.rotation_degrees[2]=90.F;
 }
 box("Grocery market basket trolley supported chassis",{-1.98F,.23F,1.90F},{.36F,.04F,.40F},metal,"[retail:trading]");
 // Three separate open baskets stack rim-to-base, rather than opaque nested
 // solids. Side walls butt the end walls, avoiding coincident corner surfaces.
 for(int n=0;n<3;++n){
  const float base=.25F+float(n)*.17F;
  box("Grocery market stacked basket floor",{-1.98F,base+.0125F,1.90F},{.34F,.025F,.38F},blue,"[retail:trading]");
  for(float x:{-2.1375F,-1.8225F})box("Grocery market stacked basket side",{x,base+.0975F,1.90F},{.025F,.145F,.38F},blue,"[retail:trading]");
  for(float z:{1.7225F,2.0775F})box("Grocery market stacked basket end",{-1.98F,base+.0975F,z},{.29F,.145F,.025F},blue,"[retail:trading]");
  // Exterior rim rails touch the basket outer faces, without overlapping their
  // top faces. End rails butt the side rails. The trolley sits 1cm farther left
  // so its new right rim clears the neighbouring produce deck by 5mm.
  for(float x:{-2.1575F,-1.8025F})box("Grocery market basket exterior side rim",{x,base+.16F,1.90F},{.015F,.02F,.38F},metal,"[retail:trading]");
  for(float z:{1.7025F,2.0975F})box("Grocery market basket exterior end rim",{-1.98F,base+.16F,z},{.37F,.02F,.015F},metal,"[retail:trading]");
 }
 // Keep the door position, rear route, jambs and rear pull. Its previously solid
 // leaf becomes a light lower panel plus stiles/transom around a genuine glazed
 // opening. All components share this prefix for leaf-removal access checks.
 for(auto& o:d.objects)if(o.name=="Grocery rear closed service door"){
  o.position[1]=.47F;o.dimensions[1]=.70F;o.face_materials.fill(door);
 }
 for(float x:{.07F,.83F})box("Grocery rear closed service door glazed stile",{x,1.37F,-2.055F},{.19F,1.10F,.04F},door);
 box("Grocery rear closed service door upper transom",{.45F,2.07F,-2.055F},{.95F,.30F,.04F},door);
 box("Grocery rear closed service door clear pane",{.45F,1.37F,-2.055F},{.57F,1.10F,.020F},glass);
 grocery_market_lettering::prepare_document(d);
}
inline AssetDocument document(){AssetDocument d;d.id=id();d.name="Corner Grocery";rebuild(d);return d;}
inline AssetDocument distant_document(const AssetDocument& source){if(!owns_lot(source))return source;auto d=source;rebuild(d,true);d.materials=source.materials;d.appearances.clear();return d;}
inline AssetDocument compact_document(const AssetDocument& source){return distant_document(source);}
}
