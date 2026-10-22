#pragma once
#include "engine/assets/grocery_merchandising.h"
#include "engine/assets/grocery_market_lettering.h"

namespace metroplex::assets::grocery_market_finish {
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
 // Whole reference mtpx-japan-20261015-0008-v1.jpg inspected directly.
 // Keep the v6 prefix: the existing lettering and lot classifiers depend on it.
 // Hidden elevations and all dimensions remain authored, not surveyed evidence.
 d.provenance="Metroplex grocery market finish v6; Japanese reference finish 2026-10-16; whole 0008-v1 and selected detail roof-v2/front-entry-v2/visible-left-v1 inspected; pass2 aligned roof UV and calibrated exterior wood tint; authored dimensions and inferred hidden elevations; preserved retail operation and circulation";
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
 // Reference finish is local to this generator; historic rebuild/operations/
 // wear/merchandising documents retain their original materials and geometry.
 auto finishMaterial=[&](std::uint16_t source,const char* name,P rgb,const char* texture){
  auto m=d.materials[source];m.name=name;m.base_color={rgb[0],rgb[1],rgb[2],1};
  m.texture=texture;m.roughness=.86F;m.reflectivity=.025F;m.emission=0;
  const auto index=std::uint16_t(d.materials.size());d.materials.push_back(std::move(m));return index;
 };
 const auto timber=slot("Protected display timber"),roof=slot("Architectural folded metal roof");
 // Slots are created in this same order for Near and simplified rebuilding.
 const auto boards=finishMaterial(timber,"Grocery reference weathered brown exterior boards",{.62F,.48F,.34F},"wooddeck_used");
 const auto frame=finishMaterial(timber,"Grocery reference dark timber joinery",{.46F,.33F,.23F},"wooddeck_used");
 const auto patina=finishMaterial(roof,"Grocery reference blue green corrugated metal",{.43F,.63F,.62F},"roof_metal_faded_corrugated_01");
 const auto rib=finishMaterial(metal,"Grocery reference rounded corrugation crest",{.43F,.62F,.60F},"");
 const auto cap=finishMaterial(metal,"Grocery reference graphite roof edging",{.21F,.24F,.24F},"");
 const auto cream=finishMaterial(metal,"Grocery reference unbleached canvas",{.88F,.85F,.73F},"");
 const auto green=finishMaterial(metal,"Grocery reference green canvas stripe",{.31F,.54F,.36F},"");
 const auto slate=finishMaterial(metal,"Grocery reference blue canvas stripe",{.32F,.48F,.59F},"");
 const auto mortar=finishMaterial(metal,"Grocery reference paving joint",{.36F,.37F,.34F},"");
 // Grey paving is visible in the whole reference. Retain its semantic wear
 // slot for the existing runtime wear treatment rather than adding a slab.
 auto& paving=d.materials[slot("Grocery beige tiled floor wear v6")];
 paving.base_color={.62F,.62F,.57F,1};paving.texture="concrete001";paving.texture_scale_m=1.3F;
 // Exterior wood is a photographed grey albedo multiplied by this tint.
 // The first-pass .35/.265/.19 coat crushed its diffuse reflectance in shade;
 // raise only board/joinery tint, retaining grain, roughness and emission0.
 // Interior lighting remains a separate renderer/integration concern.
 // Reference-specific palette slots are not part of the old plaster/awning
 // appearance overrides; every palette therefore keeps this coherent finish.
 for(auto& o:d.objects){
  const auto& n=o.name;
  if(n=="Grocery side wall below window" || n=="Grocery side wall above window" ||
     n=="Grocery side rear window pier" || n=="Grocery side front window pier")o.face_materials[o.position[0]<0?2:3]=boards;
  if(n=="Grocery front timber loadbearing post" || n=="Grocery storefront structural timber beam")o.face_materials.fill(frame);
  if(n=="Grocery shallow metal roof slope"){
   o.face_materials.fill(patina);
   // The photograph's corrugation runs along texture V. Original box UVs
   // placed V along the ridge, across our ridge-to-eave crests: a checker.
   // Swap the in-plane axes then yaw90 before the original pitch. This keeps
   // the exact roof volume but aligns texture V and the existing long crests.
   std::swap(o.dimensions[0],o.dimensions[2]);o.rotation_degrees[1]=90.F;
  }
  if(n=="Grocery folded roof fascia" || n=="Grocery connected eaves gutter")o.face_materials.fill(cap);
  if(n=="Grocery sloped canvas awning" || n=="Grocery awning front hem")o.face_materials.fill(cream);
  if(n.starts_with("Grocery canvas subdued woven stripe") || n.starts_with("Grocery canvas valance accent")){
   o.dimensions[0]=.30F;o.face_materials.fill(o.position[0]<-.25F?green:slate);
   // Exposed faces lie on the existing canvas, so stripe boxes add no useful
   // silhouette. Keep the exact outward surface and free 240 Near vertices.
   if(n.starts_with("Grocery canvas subdued woven stripe")){
    constexpr float a=8.F*.01745329251994329577F;
    o.position[1]+=std::cos(a)*.002F;o.position[2]+=std::sin(a)*.002F;
   }else{
    o.position[2]+=.002F;o.dimensions={o.dimensions[0],.01F,.16F};o.rotation_degrees={90,0,0};
   }
   o.kind=AssetObjectKind::Plane;o.dimensions[1]=.01F;
  }
  if(n.starts_with("Grocery Aoba four-to-one shop sign")){
   const auto face=o.face_materials[0];o.face_materials.fill(frame);o.face_materials[0]=face;
  }
  // These tiny photographic subtrays already lie on continuous timber backing.
  // Keep their exact visible top, UV extent and tilt, omit five hidden faces.
  // Savings fund the Near roof/wood detail without increasing the old budget.
  if(n.starts_with("Grocery photographic produce square subtray")){
   constexpr float radians=.01745329251994329577F;
   const float a=o.rotation_degrees[0]*radians,offset=o.dimensions[1]*.5F;
   o.position[1]+=std::cos(a)*offset;o.position[2]+=std::sin(a)*offset;
   const auto face=o.face_materials[4];o.face_materials.fill(face);
   // Box photo faces force unit UVs; planes use metric scale. Each product's
   // squares have one size, so preserve the full photograph on every square.
   d.materials[face].texture_scale_m=o.dimensions[0];
   o.kind=AssetObjectKind::Plane;o.dimensions[1]=.01F;
  }
 }
 // Replace the square ridge with one continuous low-poly curved cap. The
 // sealed roof planes, rise, gables, gutters and footprint stay unchanged.
 std::erase_if(d.objects,[](const auto& o){return o.name=="Grocery continuous weather ridge cap";});
 auto& ridge=box("Grocery reference continuous rounded ridge cap",{-.25F,3.39F,-.25F},{.14F,3.98F,.09F},cap);
 ridge.kind=AssetObjectKind::Cylinder;ridge.segments=8;ridge.rotation_degrees[0]=90.F;
 // Decorative detail uses single exposed faces on physical backing. No new
 // meshes/bitmaps or shared render rules are needed. Grocery loose is the
 // existing streamed NearDetails prefix: Compact omits these faces too.
 if(!simplified){
  auto top=[&](std::string name,P p,P dimensions,std::uint16_t material,P rotation=P{})->AssetObject&{
   auto& o=box(std::move(name),p,dimensions,material);o.kind=AssetObjectKind::Plane;o.rotation_degrees=rotation;return o;
  };
  auto front=[&](std::string name,P p,float width,float height,std::uint16_t material)->AssetObject&{
   return top(std::move(name),p,{width,.01F,height},material,{90,0,0});
  };
  // Selected front-entry-v2 confirms narrow cream stitching across the coloured
  // cloth panels. Continue each seam over the hem; no extra curtain or opening.
  // Six slope seams plus six hem seams cost only 48 streamed vertices.
  constexpr float awningAngle=8.F*.01745329251994329577F;
  for(int i=0;i<6;++i){
   const float x=-1.73F+float(i)*.60F;
   top("Grocery loose reference canvas stitched seam",
       {x,2.632F+std::cos(awningAngle)*.003F,2.04F+std::sin(awningAngle)*.003F},
       {.012F,.01F,.80F},cream,{8,0,0});
   front("Grocery loose reference canvas hem stitched seam",{x,2.48F,2.458F},.012F,.16F,cream);
  }
  constexpr float half=1.71F,overhang=.11F;
  const float pitch=std::atan2(.30F,half),slope=half+overhang;
  const float roofY=3.32F-std::tan(pitch)*slope*.5F+.04F/std::cos(pitch);
  for(float side:{-1.F,1.F}){
   // Two exposed folds catch light above the finer texture corrugation.
   // 21 crests/side, 2 quads each = 168 triangles, 336 vertices.
   // Leave clear strips at fascia and beneath the ridge to avoid intersections.
   for(float face:{-1.F,1.F}){
    const float dz=face*.00318F,dy=.00318F;
    auto& crest=top("Grocery loose reference corrugation exposed fold",
      {-.25F+side*slope*.5F+side*std::sin(pitch)*(.04F+dy),roofY+std::cos(pitch)*(.04F+dy),-2.12F+dz},
      {slope/std::cos(pitch)-.10F,.01F,.009F},rib,{-face*45.F,0,-side*pitch*57.2957795F});
    crest.array_count={1,1,21};crest.array_spacing={0,0,.186F};
   }
  }
  // Vertical narrow board joints, interrupted at the real side-window opening.
  // Only the left elevation is directly visible in the reference; the right
  // repeats the construction language as a deliberate inference.
  for(float side:{-1.F,1.F}){
   const float x=(side<0?-1.90F:1.40F)+side*.061F;
   auto sidePanel=[&](std::string name,float y,float z,float height,float width,std::uint16_t material)->AssetObject&{
    return top(std::move(name),{x,y,z},{width,.01F,height},material,{90,side<0?270.F:90.F,0});
   };
   for(float y:{.69F,2.59F}){
    auto& joints=sidePanel("Grocery loose reference vertical board joint",y,-1.94F,y<1.F?1.14F:.86F,.012F,frame);
    joints.array_count={1,1,9};joints.array_spacing={0,0,.405F};
   }
   for(float z:{-1.80F,-1.40F,.70F,1.10F})sidePanel("Grocery loose reference pier board joint",1.71F,z,.90F,.012F,frame);
   for(float z:{-1.99F,1.43F})sidePanel("Grocery loose reference side timber corner stile",1.57F,z,2.90F,.085F,frame);
   for(float y:{.18F,1.23F,2.19F,2.94F})sidePanel("Grocery loose reference side horizontal timber rail",y,-.28F,.055F,3.54F,frame);
  }
  // A shallow wood border touches the original sign, without covering its
  // lettering face or enlarging it beyond the existing lamp supports.
  for(float x:{-1.065F,.565F})front("Grocery loose reference sign side frame",{x,2.92F,1.672F},.03F,.40F,frame);
  for(float y:{2.735F,3.105F})front("Grocery loose reference sign horizontal frame",{-.25F,y,1.672F},1.60F,.03F,frame);
  // Coarse slab joints on the open apron; their plane rests 1mm above floor.
  auto& joints=top("Grocery loose reference apron paving joint",{0,.121F,2.07F},{4.30F,.01F,.012F},mortar);
  joints.array_count={1,1,3};joints.array_spacing={0,0,.39F};
 }
 grocery_market_lettering::prepare_document(d);
}
inline AssetDocument document(){AssetDocument d;d.id=id();d.name="Corner Grocery";rebuild(d);return d;}
inline AssetDocument distant_document(const AssetDocument& source){if(!owns_lot(source))return source;auto d=source;rebuild(d,true);d.materials=source.materials;d.appearances.clear();return d;}
inline AssetDocument compact_document(const AssetDocument& source){return distant_document(source);}
}
