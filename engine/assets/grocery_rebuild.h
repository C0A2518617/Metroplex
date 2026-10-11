#pragma once
#include "engine/assets/asset_builder.h"
#include "engine/assets/grocery_hybrid_materials.h"
#include <cmath>
namespace metroplex::assets::grocery_rebuild {
inline AssetUuid id(){return make_test_asset_uuid(0x47524F5741424C45ULL+8);}
inline bool owns_lot(const AssetDocument& d){return d.asset_type==AssetBuilderType::Building && d.id==id() && d.provenance.starts_with("Metroplex grocery rebuild v2") && d.growable.enabled && d.growable.use==GrowableBuildingUse::Commercial && d.growable.density==GrowableBuildingDensity::Low && d.growable.level==1 && d.growable.footprint_width==4.5F && d.growable.footprint_depth==6.F && d.growable.road_frontage==4.5F && d.growable.minimum_scale==1 && d.growable.maximum_scale==1 && d.transform.size==1 && d.transform.ground_offset==0 && d.transform.orientation_degrees==0;}
inline void rebuild(AssetDocument& d,bool simplified=false){
 d.objects.clear();d.materials.clear();d.appearances.clear();d.mesh_path.clear();
 d.provenance="Metroplex grocery rebuild v2; original compact Japanese produce shop; authored dimensions; generated photographic material patches are not a surveyed building";
 d.asset_type=AssetBuilderType::Building;d.growable={true,GrowableBuildingUse::Commercial,GrowableBuildingDensity::Low,1,4.5F,6.F,4.5F,1,1,"japan"};
 using P=std::array<float,3>;using C=std::array<float,4>;
 auto mat=[&](const char*n,const char*t,C c,float uv=1.F){auto i=std::uint16_t(d.materials.size());d.materials.push_back({n,t,.025F,.84F,0,c,uv});return i;};
 auto wall=mat("Architectural fine plaster walls","wall_sprayed_plaster_smallshop_02",{.92F,.89F,.80F,1},1.8F);
 auto roof=mat("Architectural folded metal roof","roof_metal_folded_smallshop_02",{.69F,.74F,.72F,1},2.5F);
 auto canvas=mat("Architectural subdued canvas awning","",{.82F,.76F,.62F,1});
 auto stripe=mat("Architectural canvas accent stripe","",{.38F,.48F,.40F,1});
 auto paving=mat("Protected washable concrete floor","concrete001",{.66F,.65F,.60F,1},2);
 auto timber=mat("Protected display timber","wooddeck_used",{.48F,.35F,.22F,1},.7F);
 auto wood=mat("Protected pale crate timber","wooddeck_used",{.72F,.57F,.36F,1},.6F);
 auto metal=mat("Protected shop steel fixtures","",{.28F,.34F,.30F,1});
 auto enamel=mat("Protected washable equipment enamel","",{.80F,.81F,.75F,1});
 auto dark=mat("Protected equipment grille and dial ink","",{.15F,.19F,.17F,1});
 auto glass=mat("Architectural clear glazing","",{.32F,.44F,.43F,.24F});d.materials[glass].roughness=.18F;d.materials[glass].reflectivity=.3F;
 auto lamp=mat("Metropolitan continuous emission: grocery lamp lens","",{1.F,.86F,.65F,1});d.materials[lamp].emission=.65F;
 auto sign=mat("Protected Aoba Japanese shop sign","sign_grocery_aoba",{1,1,1,1});
 std::array<std::uint16_t,6> goods{},prices{};
 const std::array<const char*,6> priceTextures{"sign_price_komatsuna","sign_price_ninjin","sign_price_cabbage","sign_price_tomato","sign_price_mikan","sign_price_potato"};
 for(std::size_t i=0;i<6;++i){goods[i]=std::uint16_t(d.materials.size());d.materials.push_back(grocery_hybrid::produce_material(i));prices[i]=mat(("Protected Japanese produce price card "+std::to_string(i)).c_str(),priceTextures[i],{1,1,1,1});}
 auto interior=std::uint16_t(d.materials.size());d.materials.push_back(grocery_hybrid::interior_material(false));
 auto interiorRight=std::uint16_t(d.materials.size());d.materials.push_back(grocery_hybrid::interior_material(true));
 auto red=mat("Protected natural tomato skin","",{.67F,.16F,.10F,1});auto orange=mat("Protected natural citrus peel","",{.84F,.43F,.10F,1});auto potato=mat("Protected natural potato skin","",{.56F,.43F,.25F,1});auto green=mat("Protected natural green leaves","",{.24F,.42F,.16F,1});auto cabbage=mat("Protected natural cabbage leaves","",{.48F,.60F,.29F,1});
 auto box=[&](std::string n,P p,P s,std::uint16_t m)->AssetObject&{AssetObject o;o.id=std::uint32_t(d.objects.size()+1);o.name=std::move(n);o.position=p;o.dimensions=s;o.face_materials.fill(m);d.objects.push_back(o);return d.objects.back();};
 auto sphere=[&](std::string n,P p,P sz,std::uint16_t m)->AssetObject&{auto&o=box(std::move(n),p,sz,m);o.kind=AssetObjectKind::Sphere;o.segments=6;return o;};
 auto cyl=[&](std::string n,P p,float dia,float h,std::uint16_t m)->AssetObject&{auto&o=box(std::move(n),p,{dia,h,dia},m);o.kind=AssetObjectKind::Cylinder;o.segments=8;return o;};
 // One continuous floor eliminates overlaid threshold faces and supports both access routes.
 box("Grocery complete original-scale paved lot",{0,.06F,0},{4.38F,.12F,5.88F},paving);
 // Side shells are non-overlapping partitions around real 1.5 x .85m window openings.
 for(float x:{-1.90F,1.40F}){
  box("Grocery side wall below window",{x,.69F,-.28F},{.12F,1.14F,3.54F},wall);
  box("Grocery side wall above window",{x,2.59F,-.28F},{.12F,.86F,3.54F},wall);
  box("Grocery side rear window pier",{x,1.71F,-1.60F},{.12F,.90F,.90F},wall);
  box("Grocery side front window pier",{x,1.71F,.995F},{.12F,.90F,.99F},wall);
  box("Grocery side recessed clear glazing",{x,1.71F,-.325F},{.025F,.80F,1.51F},glass);
  for(float z:{-1.10F,.45F})box("Grocery side window vertical jamb",{x,1.71F,z},{.125F,.90F,.10F},metal);
  for(float y:{1.285F,2.135F})box("Grocery side window head and sill",{x,y,-.325F},{.125F,.05F,1.45F},metal);
  box("Grocery side window meeting stile",{x,1.71F,-.325F},{.13F,.80F,.035F},metal);
 }
 // Rear wall leaves a genuine .95m door opening. The rear court is .81m deep.
 box("Grocery rear wall left of service opening",{-.9325F,1.57F,-2.05F},{1.815F,2.90F,.12F},wall);
 box("Grocery rear wall right of service opening",{1.1325F,1.57F,-2.05F},{.415F,2.90F,.12F},wall);
 box("Grocery rear service opening lintel",{.45F,2.62F,-2.05F},{.95F,.80F,.12F},wall);
 box("Grocery rear closed service door",{.45F,1.17F,-2.055F},{.95F,2.10F,.04F},metal);
 for(float x:{.01F,.89F})box("Grocery rear service door jamb",{x,1.17F,-2.085F},{.07F,2.10F,.06F},metal);
 box("Grocery rear service door pull",{.77F,1.15F,-2.13F},{.025F,.24F,.035F},enamel);
 box("Grocery storefront open lintel",{-.25F,2.765F,1.55F},{3.30F,.51F,.12F},wall);
 box("Grocery storefront structural timber beam",{-.25F,2.44F,1.55F},{3.30F,.14F,.16F},timber);
 for(float x:{-1.90F,1.40F})box("Grocery front timber loadbearing post",{x,1.245F,1.55F},{.12F,2.25F,.12F},timber);
 box("Grocery raised shutter housing",{-.25F,2.45F,1.41F},{3.12F,.16F,.12F},metal);
 box("Grocery light internal ceiling",{-.25F,2.98F,-.25F},{3.18F,.08F,3.48F},enamel);
 // Exact triangle: cylinder's cos vertices are +1,-.5,-.5. Its base meets wall top3.02.
 constexpr float half=1.71F,rise=.30F,overhang=.11F;
 for(float z:{-2.05F,1.55F}){auto&o=box("Grocery sealed triangular gable",{-.25F,3.12F,z},{half*2/0.866025404F,.12F,rise*4/3},wall);o.kind=AssetObjectKind::Cylinder;o.segments=3;o.rotation_degrees[0]=-90.F;}
 float pitch=std::atan2(rise,half),slopeHalf=half+overhang,length=slopeHalf/std::cos(pitch),ry=3.32F-std::tan(pitch)*slopeHalf/2+.04F/std::cos(pitch);
 for(float side:{-1.F,1.F}){
  auto&r=box("Grocery shallow metal roof slope",{-.25F+side*slopeHalf/2,ry,-.25F},{length,.08F,3.88F},roof);r.rotation_degrees[2]=-side*pitch*57.2957795F;
  for(float z:{-2.21F,1.71F}){auto&f=box("Grocery folded roof fascia",{-.25F+side*slopeHalf/2,ry,z},{length,.08F,.04F},metal);f.rotation_degrees[2]=-side*pitch*57.2957795F;}
  box("Grocery connected eaves gutter",{-.25F+side*1.83F,2.99F,-.25F},{.07F,.09F,3.84F},metal);
 }
 box("Grocery continuous weather ridge cap",{-.25F,3.39F,-.25F},{.14F,.09F,3.98F},metal);
 cyl("Grocery left downpipe",{-2.08F,1.55F,-1.96F},.05F,2.86F,metal);
 box("Grocery downpipe gutter elbow",{-2.08F,2.975F,-1.96F},{.11F,.05F,.05F},metal);
 box("Grocery rainwater ground gully",{-2.08F,.13F,-1.96F},{.14F,.02F,.20F},dark);
 // Awning is physically held by two wall cantilevers; no poles obstruct the shopping aisle.
 auto&a=box("Grocery sloped canvas awning",{-.25F,2.615F,2.04F},{3.60F,.028F,.80F},canvas);a.rotation_degrees[0]=8.F;
 for(float x:{-1.85F,1.35F}){auto&r=box("Grocery awning wall cantilever",{x,2.575F,2.02F},{.045F,.05F,.88F},metal);r.rotation_degrees[0]=8.F;box("Grocery awning wall bracket",{x,2.58F,1.605F},{.08F,.18F,.09F},metal);}
 box("Grocery awning front hem",{-.25F,2.48F,2.44F},{3.60F,.16F,.025F},canvas);
 for(int i=0;i<6;++i){float x=-1.73F+float(i)*.60F;auto&st=box("Grocery canvas subdued woven stripe [face +Y]",{x,2.632F,2.04F},{.20F,.004F,.80F},stripe);st.rotation_degrees[0]=8.F;box("Grocery canvas valance accent [face +Z]",{x,2.48F,2.455F},{.20F,.16F,.004F},stripe);}
 auto&sg=box("Grocery Aoba four-to-one shop sign",{-.25F,2.92F,1.64F},{1.6F,.40F,.06F},wood);sg.face_materials[0]=sign;
 for(float x:{-1.60F,1.10F}){
  box("Grocery awning strip light housing",{x,2.445F,2.40F},{.44F,.045F,.08F},metal);
  box("Grocery forward warm lamp lens",{x,2.44F,2.445F},{.36F,.028F,.01F},lamp);
 }
 // Local photographic tray surfaces provide the packed stock; only Near adds a few true-scale specimens.
 struct Tray{float x,z,w,dep,base;int cell;};
 const std::array<Tray,6> trays{{{-1.24F,2.54F,1.10F,.62F,.31F,4},{1.01F,2.47F,.86F,.68F,.36F,5},{-1.25F,1.58F,1.08F,.76F,.72F,0},{.99F,1.48F,.66F,.76F,.79F,1},{-1.25F,.54F,1.04F,.86F,.98F,2},{.99F,.44F,.66F,.82F,1.05F,3}}};
 for(const auto&t:trays){
  box("Grocery supported display deck",{t.x,t.base-.025F,t.z},{t.w,.05F,t.dep},wood);
  float legH=t.base-.17F;
  for(float dx:{-.5F,.5F})for(float dz:{-.5F,.5F})box("Grocery timber stand grounded leg",{t.x+dx*(t.w-.12F),.12F+legH/2,t.z+dz*(t.dep-.12F)},{.055F,legH,.055F},timber);
  box("Grocery crate low front lip",{t.x,t.base+.055F,t.z+t.dep/2-.025F},{t.w,.11F,.05F},wood);
  box("Grocery crate supported high rear rim",{t.x,t.base+.14F,t.z-t.dep/2+.025F},{t.w,.28F,.05F},wood);
  for(float dx:{-.5F,.5F})box("Grocery crate side rim butt joined",{t.x+dx*(t.w-.05F),t.base+.105F,t.z},{.05F,.21F,t.dep-.10F},wood);
  const float photoY=t.base+.045F+.171010072F*(t.dep-.10F);
  auto&fill=box("Grocery inclined continuous tray backing",{t.x,photoY,t.z},{t.w-.10F,.025F,t.dep-.10F},wood);fill.rotation_degrees[0]=20.F;
  // Square source photos retain aspect and plausible produce scale; each small patch
  // sits directly on the continuous structural tray, not a floating billboard.
  const int cols=t.cell==4?3:2,rows=(t.cell==0||t.cell==2)?1:2;
  const float patchW=(t.w-.10F)/float(cols),patchD=(t.dep-.10F)/float(rows);
  const float square=std::min(patchW,patchD)-.012F;
  for(int row=0;row<rows;++row)for(int col=0;col<cols;++col){
   const float localX=(float(col)-float(cols-1)*.5F)*patchW,localZ=(float(row)-float(rows-1)*.5F)*patchD;
   auto&photoPatch=box("Grocery photographic produce square subtray [face +Y]",
    {t.x+localX,photoY-.342020143F*localZ+.93969262F*.0155F,t.z+.93969262F*localZ+.342020143F*.0155F},
    {square,.006F,square},wood);
   photoPatch.face_materials[4]=goods[t.cell];photoPatch.rotation_degrees[0]=20.F;
  }
  // Inclined bearers touch the underside; short blocks carry them down to the deck.
  for(float side:{-1.F,1.F}){
   float rx=t.x+side*(t.w-.24F)/2;
   auto&rail=box("Grocery inclined tray underside bearer",{rx,photoY-.025F/.93969262F,t.z},{.055F,.025F,t.dep-.12F},timber);rail.rotation_degrees[0]=20.F;
   for(float dz:{-.15F,.15F}){
    float top=photoY-.363970234F*(dz-.025F)-.0375F/.93969262F;
    box("Grocery tray bearer grounded block",{rx,(t.base+top)/2,t.z+dz},{.055F,top-t.base,.05F},timber);
   }
  }
  float pz=t.z+t.dep/2+.035F,py=t.base+.27F;
  box("Grocery price card clip supported by front rim",{t.x, t.base+.17F,pz-.015F},{.025F,.13F,.025F},metal);
  auto&price=box("Grocery Japanese matched produce price",{t.x,py,pz},{.34F,.17F,.018F},enamel);price.face_materials[0]=prices[t.cell];
  if(!simplified){
   if(t.cell==3 || t.cell==4 || t.cell==5)for(int n=0;n<4;++n){float dx=(n%2?1.F:-1.F)*.10F,dz=(n/2?-.06F:.08F),dia=t.cell==3?.07F:t.cell==4?.065F:.095F;float yy=photoY-std::tan(20.F/57.2957795F)*dz+.014F+(t.cell==5?.0325F:dia*.44F);
    sphere("Grocery loose true-scale round produce",{t.x+dx,yy,t.z+dz},{dia,t.cell==5?.065F:dia*.88F,t.cell==5?.12F:dia},t.cell==3?red:t.cell==4?orange:potato);
    if(t.cell==3)box("Grocery loose tomato calyx",{t.x+dx,yy+dia*.44F,t.z+dz},{.018F,.006F,.018F},green);
   }
   if(t.cell==1)for(float dx:{-.12F,.02F,.14F}){auto&c=sphere("Grocery loose true-scale tapered carrot",{t.x+dx,photoY+.005F,t.z+.08F},{.035F,.034F,.21F},orange);c.rotation_degrees[1]=dx*60.F;box("Grocery loose carrot stem",{t.x+dx,photoY+.047F,t.z-.025F},{.025F,.04F,.035F},green);}
   if(t.cell==2)for(float dx:{-.23F,.17F})sphere("Grocery loose real-size cabbage",{t.x+dx,photoY+.148F,t.z-.12F},{.20F,.18F,.21F},cabbage);
   if(t.cell==0)for(float dx:{-.25F,.19F})for(int n=0;n<3;++n){auto&leaf=sphere("Grocery loose komatsuna leaf",{t.x+dx+float(n-1)*.035F,photoY+.013F+float(n)*.012F,t.z+.05F},{.075F,.025F,.19F},green);leaf.rotation_degrees[1]=float(n-1)*18.F;}
  }
 }
 // Rear furnishing stays out of the continuous central and rear-door approaches.
 box("Grocery cashier grounded cabinet",{.98F,.48F,-.95F},{.64F,.72F,.62F},timber);
 box("Grocery cashier working counter",{.98F,.87F,-.95F},{.70F,.06F,.66F},wood);
 box("Grocery scale supported base",{1.04F,.94F,-.96F},{.23F,.08F,.22F},enamel);
 cyl("Grocery scale weighing pan",{1.04F,1.005F,-.96F},.26F,.05F,metal);
 box("Grocery scale upright",{1.04F,1.08F,-1.055F},{.025F,.20F,.035F},metal);
 auto&dial=cyl("Grocery mechanical scale dial",{1.04F,1.16F,-1.035F},.15F,.025F,enamel);dial.rotation_degrees[0]=90.F;
 box("Grocery scale dial needle",{1.04F,1.16F,-1.015F},{.012F,.07F,.012F},dark);
 box("Grocery cashier register",{.77F,.95F,-.95F},{.18F,.10F,.20F},enamel);
 box("Grocery cashier till display",{.77F,1.04F,-1.01F},{.16F,.08F,.035F},dark);
 box("Grocery rear shelf supported cabinet",{-1.23F,.49F,-1.65F},{1.04F,.74F,.44F},wood);
 box("Grocery rear shelf worktop",{-1.23F,.90F,-1.65F},{1.08F,.08F,.48F},wood);
 auto&photo=box("Grocery photographic rear wall [face +Z]",{-1.17F,1.88F,-1.984F},{1.18F,1.44F,.012F},enamel);photo.face_materials[0]=interior;
 auto&sidePhoto=box("Grocery photographic cashier side wall [face +Z]",{1.334F,1.70F,-1.60F},{.65F,.78F,.012F},enamel);sidePhoto.face_materials[0]=interiorRight;sidePhoto.rotation_degrees[1]=-90.F;
 box("Grocery rear shelf light bracket",{-1.17F,2.64F,-1.92F},{.80F,.07F,.18F},metal);
 box("Grocery rear shelf task lamp",{-1.17F,2.595F,-1.91F},{.68F,.02F,.10F},lamp);
 for(float x:{-.92F,.72F}){box("Grocery ceiling lamp fixing",{x,2.82F,-.25F},{.025F,.24F,.025F},metal);cyl("Grocery ceiling pendant shade",{x,2.68F,-.25F},.24F,.05F,metal);cyl("Grocery ceiling lamp warm lens",{x,2.645F,-.25F},.18F,.02F,lamp);}
 // Rear condenser and pipes stand on an explicit curb, clear of the delivery door and service turn.
 box("Grocery rear condenser grounded plinth",{-1.37F,.17F,-2.42F},{.70F,.10F,.48F},paving);
 box("Grocery rear condenser bearing feet",{-1.37F,.25F,-2.42F},{.56F,.06F,.32F},metal);
 box("Grocery rear condenser cabinet",{-1.37F,.47F,-2.42F},{.64F,.38F,.36F},enamel);
 box("Grocery rear condenser grille",{-1.37F,.47F,-2.605F},{.52F,.28F,.01F},dark);
 box("Grocery condenser wall supply pipe",{-1.70F,.40F,-2.24F},{.045F,.25F,.32F},metal);
 box("Grocery rear service light supported hood",{.45F,2.36F,-2.13F},{.24F,.10F,.12F},metal);
 box("Grocery rear service lamp lens",{.45F,2.325F,-2.195F},{.16F,.035F,.01F},lamp);
 for(int n=0;n<3;++n){auto wa=d.materials[wall],ro=d.materials[roof],ca=d.materials[canvas],st=d.materials[stripe];wa.base_color=n==0?C{.92F,.89F,.80F,1}:n==1?C{.84F,.87F,.81F,1}:C{.89F,.84F,.76F,1};ro.base_color=n==0?C{.69F,.74F,.72F,1}:n==1?C{.55F,.62F,.62F,1}:C{.61F,.58F,.53F,1};ca.base_color=n==2?C{.82F,.73F,.62F,1}:C{.82F,.78F,.66F,1};st.base_color=n==2?C{.50F,.36F,.29F,1}:n==1?C{.34F,.43F,.47F,1}:C{.38F,.48F,.40F,1};d.appearances.push_back({"grocery-natural-"+std::to_string(n),n==0?"Ivory and sage":n==1?"Pearl and slate":"Warm plaster and clay",n==0?50.F:25.F,{{wall,wa},{roof,ro},{canvas,ca},{stripe,st}}});}
}
inline AssetDocument document(){AssetDocument d;d.id=id();d.name="Corner Grocery";rebuild(d);return d;}
inline AssetDocument distant_document(const AssetDocument& source){if(!owns_lot(source))return source;auto d=source;rebuild(d,true);d.materials=source.materials;d.appearances.clear();return d;}
inline AssetDocument compact_document(const AssetDocument& source){return distant_document(source);}
}
