#include "engine/assets/daily_shops.h"
#include "engine/assets/raised_lettering.h"
#include "engine/assets/older_neighborhood.h"
#include "engine/assets/low_commercial_refinement.h"
#include <cmath>
#include <stdexcept>

namespace metroplex::assets::daily_shops {
namespace {
using P=std::array<float,3>;
struct Shop {
 AssetDocument d;
 enum : unsigned {Wall,Roof,Stone,Frame,Glass,Wood,Metal,White,Accent,Floor,Dark,Gold,Paper,Red,Lamp,Sign};
 Shop(std::size_t slot,const char* name,float w,float depth,const char* sign){
  d.id=id(slot);d.name=name;d.provenance="Metroplex daily shops v2; original metre-authored complete site";
  d.growable={true,GrowableBuildingUse::Commercial,GrowableBuildingDensity::Low,1,w,depth,w,1,1,"japan"};
  d.materials={
   {"Protected plaster finish","wall_sprayed_plaster_smallshop_02",.02F,.89F,0,{.87F,.84F,.76F,1},1.8F},
   {"Painted folded roof","roof_metal_folded_smallshop_02",.10F,.75F,0,{.36F,.40F,.38F,1},2.5F},
   {"Grounded concrete apron","concrete001",.02F,.92F,0,{.65F,.65F,.60F,1},1.3F},
   {"Painted joinery","",.25F,.50F,0,{.26F,.30F,.29F,1},1},
   {"Architectural clear glazing","",.25F,.18F,0,{.70F,.80F,.84F,.10F},1},
   {"Counter walnut","cafe_refine_walnut_v01",.05F,.64F,0,{.75F,.63F,.47F,1},1},
   {"Service stainless steel","",.38F,.42F,0,{.55F,.60F,.60F,1},1},
   {"Protected warm enamel","",.10F,.68F,0,{.92F,.90F,.82F,1},1},
   {"Store painted accent","",.05F,.76F,0,{.18F,.38F,.32F,1},1},
   {"Cleanable shop floor","cafe_refine_floor_v01",.06F,.74F,0,{.82F,.81F,.75F,1},1.2F},
   {"Protected recess","",.01F,.96F,0,{.12F,.14F,.13F,1},1},
   {"Baked bread crust","",.02F,.85F,0,{.72F,.43F,.18F,1},1},
   {"Product cream packaging","",.01F,.89F,0,{.91F,.85F,.63F,1},1},
   {"Product tomato packaging","",.01F,.86F,0,{.64F,.21F,.13F,1},1},
   {"Metropolitan continuous emission shop lamp","",.02F,.62F,.50F,{1,.87F,.68F,1},1},
   {"Protected fictional business sign",sign,.03F,.79F,0,{1,1,1,1},1}};
  box("Site continuous pavement",{0,.06F,0},{w,.12F,depth},Stone);
 }
 AssetObject& box(std::string n,P p,P s,unsigned m){AssetObject o;o.id=std::uint32_t(d.objects.size()+1);o.name=std::move(n);o.position=p;o.dimensions=s;o.face_materials.fill(std::uint16_t(m));d.objects.push_back(std::move(o));return d.objects.back();}
 void repeat(unsigned x,unsigned y,unsigned z,P spacing){d.objects.back().array_count={x,y,z};d.objects.back().array_spacing=spacing;}
 void pane(const char* n,P p,float w,float h,unsigned m){auto& o=box(n,p,{w,.01F,h},m);o.kind=AssetObjectKind::Plane;o.rotation_degrees[0]=90;}
 void frame(float x,float y,float z,float w,float h,unsigned m=Frame){for(float side:{-1.F,1.F})box("Store opening vertical jamb",{x+side*(w*.5F+.025F),y,z},{.05F,h+.10F,.10F},m);for(float side:{-1.F,1.F})box("Store opening horizontal rail",{x,y+side*(h*.5F+.025F),z},{w,.05F,.10F},m);}
 void shell(float half,float back,float front,float eave,float entry){
  box("Interior continuous floor",{0,.135F,(front+back)*.5F},{2*half,.03F,front-back},Floor);
  box("Rear service wall",{0,(eave+.15F)*.5F,back},{2*half,eave-.15F,.16F},Wall);
  for(float side:{-1.F,1.F})box("Side supported wall",{side*(half-.08F),(eave+.15F)*.5F,(front+back)*.5F},{.16F,eave-.15F,front-back},Wall);
  box("Store roof bearing slab",{0,eave,(front+back)*.5F},{2*half,.16F,front-back},Wall);
  box("Storefront continuous header",{0,(eave+2.45F)*.5F,front},{2*half,eave-2.45F,.16F},Wall);
  const float edge=entry-.68F,left=-half+.18F;
  const float mid=(edge+left)*.5F,width=edge-left-.08F;
  box("Storefront low supported sill",{mid,.34F,front},{width+.08F,.38F,.16F},Wall);
  pane("Storefront transparent display",{mid,1.45F,front-.015F},width,1.8F,Glass);frame(mid,1.45F,front,width,1.8F);
  const float right=entry+.70F;
  if(half-right>.02F)box("Entrance right pier",{(half+right)*.5F,1.30F,front},{half-right,2.30F,.16F},Wall);
  frame(entry,1.285F,front,1.20F,2.27F);
  pane("Entrance closed leaf [retail:closed]",{entry,1.285F,front+.01F},1.18F,2.25F,Glass);
  box("Entrance closed meeting stile [retail:closed]",{entry,1.285F,front+.03F},{.04F,2.25F,.055F},Frame);
  // Sliding leaf parks behind the display, leaving a continuous 1.2m route.
  pane("Entrance parked sliding leaf [retail:trading]",{entry-1.22F,1.285F,front-.10F},1.18F,2.25F,Glass);
  box("Entrance sheltered flush approach",{entry,.135F,(front+d.growable.footprint_depth*.5F)*.5F},{1.30F,.03F,d.growable.footprint_depth*.5F-front},Stone);
 }
 void service(float half,float back){
  box("Rear flush service door",{half-1.F,1.20F,back-.09F},{.88F,2.10F,.04F},Frame);
  box("Detail service door pull",{half-.70F,1.14F,back-.13F},{.035F,.28F,.055F},Metal);
  box("Rear condenser plinth",{-half+.72F,.19F,back-.40F},{.95F,.14F,.54F},Stone);
  box("Rear condenser enclosure",{-half+.72F,.56F,back-.40F},{.85F,.60F,.42F},White);
  box("Rear condenser grille",{-half+.72F,.56F,back-.62F},{.67F,.43F,.015F},Dark);
  box("Detail condenser horizontal fin",{-half+1.F,.38F,back-.634F},{.53F,.012F,.012F},Metal);repeat(1,9,1,{0,.045F,0});
  box("Rear rain downpipe",{half-.19F,1.60F,back-.14F},{.065F,2.96F,.065F},Metal);
  box("Localized downpipe splash stain",{half-.19F,.122F,back-.35F},{.25F,.003F,.38F},Dark);
 }
 void shelf(float x,float z,float width){
  box("Retail fixture shelf backing",{x,1.04F,z},{width,1.78F,.09F},White);
  for(float h:{.40F,.88F,1.36F}){
   box("Retail fixture supported shelf",{x,h,z+.19F},{width,.045F,.45F},White);
   for(unsigned i=0;i<4;++i){box("Detail assorted packaged goods",{x-width*.38F+float(i)*width*.25F,h+.13F,z+.19F},{width*.17F,.22F,.22F},i%2?Paper:Red);}
  }
  for(float side:{-1.F,1.F})box("Retail fixture upright",{x+side*(width*.5F-.04F),1.04F,z+.18F},{.06F,1.78F,.38F},Metal);
 }
 AssetDocument finish(){
  for(std::size_t i=0;i<d.objects.size();++i)d.objects[i].id=std::uint32_t(i+1);
  for(unsigned palette=0;palette<3;++palette){auto wall=d.materials[Wall],accent=d.materials[Accent];
   if(palette==1){wall.base_color={.82F,.84F,.79F,1};accent.base_color={.24F,.33F,.37F,1};}
   if(palette==2){wall.base_color={.88F,.80F,.69F,1};accent.base_color={.38F,.29F,.20F,1};}
   d.appearances.push_back({"finish-"+std::to_string(palette),"Authored wall and trim "+std::to_string(palette),palette==0?6.F:1.F,{{Wall,wall},{Accent,accent}}});
  }return std::move(d);
 }
};
AssetDocument convenience(){
 Shop b(10,"Koharu Corner Mart",10,10,"");
 b.d.materials[Shop::Floor].texture.clear();b.d.materials[Shop::Floor].base_color={.72F,.74F,.72F,1};

 b.shell(4,-3.8F,3.2F,3.1F,2.6F);b.service(4,-3.8F);
 // The corner facade turns onto the side lane. Wall bands frame a real opening.
 std::erase_if(b.d.objects,[](const auto& o){return o.name=="Side supported wall" && o.position[0]>0;});
 b.box("Corner side rear wall",{3.92F,1.625F,-1.9F},{.16F,2.95F,3.8F},Shop::Wall);
 b.box("Corner side window sill wall",{3.92F,.35F,1.6F},{.16F,.40F,3.2F},Shop::Wall);
 b.box("Corner side window header wall",{3.92F,2.745F,1.6F},{.16F,.71F,3.2F},Shop::Wall);
 auto& side=b.box("Corner side clear display window",{3.92F,1.45F,1.6F},{3.08F,.01F,1.80F},Shop::Glass);side.kind=AssetObjectKind::Plane;side.rotation_degrees={90,90,0};
 for(float z:{.03F,1.60F,3.17F})b.box("Corner side window vertical jamb",{3.95F,1.45F,z},{.10F,1.90F,.06F},Shop::Frame);
 for(float y:{.525F,2.375F})b.box("Corner side window horizontal rail",{3.95F,y,1.6F},{.10F,.05F,3.20F},Shop::Frame);

 b.box("Flat waterproof roof with raised edge",{0,3.23F,-.3F},{8.24F,.12F,7.24F},Shop::Roof);
 for(float edge:{-1.F,1.F})b.box("Side continuous parapet coping",{edge*4.08F,3.38F,-.3F},{.10F,.18F,7.30F},Shop::Metal);
 for(float z:{-3.90F,3.30F})b.box("Front rear parapet coping",{0,3.38F,z},{8.26F,.18F,.10F},Shop::Metal);
 b.box("Corner mart broad white sign fascia",{0,2.98F,3.47F},{8.24F,.62F,.46F},Shop::White);
 auto sign_light=b.d.materials[Shop::White];sign_light.name="Metropolitan continuous emission mart sign face";sign_light.emission=.16F;
 const auto sign_face=unsigned(b.d.materials.size());b.d.materials.push_back(sign_light);
 auto& fascia=b.box("Mart backlit sign face [retail:sales]",{0,2.98F,3.71F},{8.18F,.55F,.01F},Shop::White);fascia.face_materials[0]=std::uint16_t(sign_face);
 b.box("Corner mart restrained green identity band",{0,2.68F,3.705F},{8.24F,.09F,.025F},Shop::Accent);
 // Original vector lettering: one physical face per stroke, not a bitmap.
 const std::string name="KOHARU";const float height=.33F,pitch=.30F;
 for(std::size_t i=0;i<name.size();++i)for(const auto& s:raised_lettering::glyph(name[i])){
  const float dx=(s.x0-s.x1)*height,dy=(s.y1-s.y0)*height;
  auto& o=b.box("Koharu raised sign letter",{.90F-float(i)*pitch-(s.x0+s.x1)*height*.5F,3.01F+(s.y0+s.y1-1)*height*.5F,3.732F},{.025F,std::hypot(dx,dy)+.015F,.018F},Shop::Accent);o.rotation_degrees[2]=-std::atan2(dx,dy)*57.29578F;
 }
 b.box("Store canopy sales light [retail:sales]",{0,2.645F,3.40F},{7.8F,.025F,.18F},Shop::Lamp);
 for(float x:{-2.7F,-.4F})b.shelf(x,-1.F,1.5F);
 b.shelf(-2.1F,-3.25F,2.6F);
 b.box("Chilled drinks case insulated body",{-.15F,1.18F,-3.25F},{1.40F,2.06F,.65F},Shop::White);
 b.pane("Chilled drinks case clear doors",{-.15F,1.18F,-2.915F},1.26F,1.83F,Shop::Glass);
 b.box("Detail chilled bottle group",{-.58F,.63F,-2.99F},{.12F,.25F,.10F},Shop::Accent);b.repeat(5,3,1,{.20F,.48F,0});
 b.box("Checkout solid plinth",{1.05F,.64F,-1.85F},{.95F,.98F,1.50F},Shop::White);
 b.box("Checkout durable top",{1.05F,1.16F,-1.85F},{1.05F,.06F,1.60F},Shop::Wood);
 b.box("Detail checkout payment terminal",{1.15F,1.32F,-1.60F},{.28F,.24F,.23F},Shop::Dark);
 b.box("Detail countertop parcel shelf",{1.05F,1.23F,-2.25F},{.60F,.08F,.35F},Shop::Paper);
 for(float x:{-2.6F,0.F,2.6F})b.box("Interior ceiling task light [retail:task]",{x,2.96F,-.4F},{.17F,.04F,3.0F},Shop::Lamp);
 // Bins belong beside the shopfront, outside the complete arrival corridor.
 for(float x:{-3.55F,-2.95F}){
  b.box("Front recycling cabinet",{x,.61F,3.90F},{.48F,.98F,.52F},Shop::White);
  b.box("Detail recycling intake",{x,.91F,4.167F},{.27F,.10F,.015F},Shop::Dark);
 }
 return b.finish();
}
AssetDocument bakery(){
 Shop b(56,"Bakery Mugi",7,9,"sign_bakery_mugi");
 b.d.materials[Shop::Accent].base_color={.42F,.28F,.17F,1};
 b.shell(2.7F,-3.4F,2.8F,3.0F,1.75F);b.service(2.7F,-3.4F);
 // Shallow pitched roof with a closed triangular end, not a paper awning.
 for(float side:{-1.F,1.F}){auto& o=b.box("Bakery pitched standing seam roof",{side*1.47F,3.42F,-.30F},{3.05F,.10F,6.64F},Shop::Roof);o.rotation_degrees[2]=-side*15.F;}
 b.d.mesh_path="models/daily_shops/mugi_gable_v2.obj";
 auto& gable=b.box("Bakery closed triangular gable prism",{0,3.3975F,-.30F},{5.36F,.725F,6.16F},Shop::Wall);gable.kind=AssetObjectKind::ImportedMesh;
 b.box("Bakery ridge cap",{0,3.86F,-.30F},{.16F,.10F,6.65F},Shop::Metal);
 b.box("Bakery supported timber sign housing",{-.65F,2.74F,3.04F},{3.2F,.58F,.24F},Shop::Wood);
 auto& sign=b.box("Bakery Mugi protected sign face",{-.65F,2.74F,3.166F},{2.90F,.45F,.012F},Shop::Wood);sign.face_materials[0]=Shop::Sign;
 b.box("Bakery cloth window awning",{-.65F,2.39F,3.23F},{3.40F,.08F,.76F},Shop::Accent);
 for(float x:{-2.21F,.90F})b.box("Bakery awning wall bracket",{x,2.28F,3.12F},{.04F,.18F,.45F},Shop::Metal);
 b.box("Bakery entrance flat canopy",{1.75F,2.60F,3.15F},{1.50F,.08F,.80F},Shop::Wood);
 b.box("Bakery entrance light [retail:sales]",{1.75F,2.54F,3.10F},{.38F,.035F,.12F},Shop::Lamp);
 b.box("Bread display supported base",{-1.12F,.60F,1.65F},{2.30F,.90F,.73F},Shop::Wood);
 for(float h:{.83F,1.24F}){
  b.box("Bread display tray shelf",{-1.12F,h,1.65F},{2.24F,.045F,.70F},Shop::Wood);
  for(unsigned i=0;i<6;++i){auto& o=b.box("Detail small baked oval loaf",{-2.02F+float(i)*.36F,h+.09F,1.65F},{.24F,.14F,.33F},Shop::Gold);o.kind=AssetObjectKind::Sphere;o.segments=8;}
 }
 b.pane("Bread display front glazing",{-1.12F,1.05F,2.025F},2.30F,.95F,Shop::Glass);
 b.box("Bread display top",{-1.12F,1.55F,1.65F},{2.40F,.05F,.80F},Shop::Wood);
 b.box("Bakery checkout counter",{.17F,.66F,-1.90F},{1.24F,1.02F,1.15F},Shop::Wood);
 b.box("Bakery checkout stone top",{.17F,1.20F,-1.90F},{1.32F,.06F,1.22F},Shop::White);
 b.box("Detail bakery register",{.32F,1.36F,-1.9F},{.30F,.25F,.25F},Shop::Dark);
 b.box("Bakery rear oven enclosure",{-1.5F,.99F,-2.70F},{1.35F,1.68F,.83F},Shop::Metal);
 for(float h:{.55F,1.13F}){
  b.box("Bakery oven black door",{-1.5F,h,-2.271F},{1.12F,.43F,.03F},Shop::Dark);
  b.box("Bakery oven handle",{-1.5F,h+.13F,-2.225F},{.85F,.035F,.055F},Shop::Metal);
 }
 b.box("Bakery extraction hood",{-1.5F,2.38F,-2.74F},{1.52F,.25F,1.04F},Shop::Metal);
 b.box("Bakery supported exhaust riser",{-1.5F,2.67F,-3.10F},{.27F,.45F,.27F},Shop::Metal);
 b.shelf(-1.50F,-.75F,1.3F);
 b.box("Bakery interior task light [retail:task]",{.65F,2.89F,-1.0F},{.12F,.04F,2.1F},Shop::Lamp);
 b.box("Bakery after-hours blind [retail:closed]",{-.63F,1.45F,2.70F},{3.70F,1.80F,.025F},Shop::Paper);
 return b.finish();
}
AssetDocument pharmacy(){
 Shop b(66,"Hikari Neighborhood Drugstore",10,11,"sign_pharmacy_hikari");
 b.d.materials[Shop::Wall].texture="wall_microtile_warm_02";b.d.materials[Shop::Wall].base_color={.89F,.89F,.83F,1};
 b.d.materials[Shop::Floor].texture.clear();b.d.materials[Shop::Floor].base_color={.77F,.79F,.76F,1};
 b.shell(4,-4.1F,3.1F,3.50F,2.65F);b.service(4,-4.1F);
 b.box("Drugstore raised service roof",{0,3.73F,-2.0F},{8.20F,.20F,4.5F},Shop::Roof);
 b.box("Drugstore lower front canopy roof",{0,3.57F,1.75F},{8.50F,.12F,3.05F},Shop::Roof);
 b.box("Drugstore deep tiled portal left pier",{-3.80F,1.77F,3.35F},{.40F,3.25F,.52F},Shop::Wall);
 b.box("Drugstore deep tiled portal right pier",{3.80F,1.77F,3.35F},{.40F,3.25F,.52F},Shop::Wall);
 b.box("Drugstore green sign cornice",{0,3.03F,3.37F},{7.40F,.74F,.48F},Shop::Accent);
 auto& sign=b.box("Hikari pharmacy protected sign",{-.60F,3.04F,3.617F},{4.80F,.58F,.012F},Shop::Accent);sign.face_materials[0]=Shop::Sign;
 b.box("Pharmacy cross horizontal",{2.70F,3.04F,3.64F},{.47F,.13F,.02F},Shop::White);
 b.box("Pharmacy cross vertical",{2.70F,3.04F,3.64F},{.13F,.47F,.022F},Shop::White);
 b.box("Drugstore covered approach light [retail:sales]",{2.65F,2.61F,3.38F},{.50F,.03F,.14F},Shop::Lamp);
 for(float x:{-2.65F,-.65F}){b.shelf(x,-.30F,1.30F);b.shelf(x,-2.30F,1.30F);}
 b.box("Pharmacy consultation counter",{.87F,.65F,-2.9F},{1.28F,1.0F,1.15F},Shop::White);
 b.box("Pharmacy consultation counter top",{.87F,1.18F,-2.9F},{1.40F,.06F,1.25F},Shop::Wood);
 b.box("Detail pharmacy payment display",{1.08F,1.36F,-2.70F},{.30F,.28F,.23F},Shop::Dark);
 b.shelf(-1.35F,-3.60F,3.5F);
 b.box("Pharmacy interior ceiling task light [retail:task]",{.5F,3.30F,-.8F},{.18F,.05F,3.6F},Shop::Lamp);
 // A modest supported outside display, away from the right-hand approach.
 b.box("Drugstore paper goods pallet",{-2.6F,.23F,3.80F},{1.40F,.16F,.58F},Shop::Wood);
 b.box("Detail drugstore wrapped paper goods [retail:open]",{-3.06F,.53F,3.80F},{.40F,.44F,.42F},Shop::Paper);b.repeat(3,1,1,{.45F,0,0});
 b.box("Drugstore rolled shutter casing",{0,2.48F,3.24F},{7.30F,.18F,.21F},Shop::Metal);
 b.box("Drugstore after-hours rolling grille [retail:closed]",{0,1.34F,3.24F},{7.30F,2.18F,.035F},Shop::White);
 return b.finish();
}
AssetDocument shop_row(){
 Shop b(67,"Sakura Three Shop Row",16,10,"sign_shop");
 b.d.materials[Shop::Wall].base_color={.81F,.77F,.65F,1};
 b.d.materials[Shop::Accent].base_color={.25F,.34F,.31F,1};
 b.box("Row continuous interior floor",{0,.135F,-.2F},{14.4F,.03F,7.0F},Shop::Floor);
 b.box("Row continuous rear wall",{0,3.10F,-3.70F},{14.4F,5.90F,.18F},Shop::Wall);
 for(float x:{-7.12F,-2.4F,2.4F,7.12F})b.box("Row party wall",{x,1.70F,-.20F},{.16F,3.10F,7.0F},Shop::Wall);
 b.box("Row supported upper floor",{0,3.24F,-.20F},{14.4F,.18F,7.0F},Shop::Stone);
 b.box("Row upper rear rooms",{0,4.77F,-.95F},{14.4F,2.90F,5.5F},Shop::Wall);
 b.box("Row upper projecting eave",{0,6.31F,-.20F},{14.8F,.16F,7.45F},Shop::Roof);
 b.box("Row rooftop rear raised strip",{0,6.44F,-3.75F},{14.8F,.12F,.24F},Shop::Metal);
 for(float side:{-1.F,1.F})b.box("Row side coping",{side*7.30F,6.40F,-.20F},{.14F,.13F,7.45F},Shop::Metal);
 const std::array<const char*,3> signs{"sign_realtor_machi","sign_diner_minato","sign_shop"};
 for(unsigned unit=0;unit<3;++unit){const float center=-4.8F+4.8F*float(unit),entry=center+1.2F;
  b.box("Row supported shop header",{center,2.80F,3.30F},{4.60F,.60F,.20F},Shop::Wall);
  b.box("Row low shop sill",{center-.80F,.36F,3.30F},{2.25F,.42F,.18F},Shop::Stone);
  b.pane("Row shopfront glass",{center-.80F,1.50F,3.30F},2.20F,1.82F,Shop::Glass);b.frame(center-.80F,1.50F,3.31F,2.20F,1.82F);
  b.frame(entry,1.285F,3.30F,1.20F,2.27F);
  b.pane("Row closed shop door [retail:closed]",{entry,1.285F,3.31F},1.18F,2.25F,Shop::Glass);
  b.pane("Row parked shop door [retail:trading]",{entry-1.24F,1.285F,3.17F},1.18F,2.25F,Shop::Glass);
  b.box("Row individual canopy",{center,2.56F,3.70F},{4.60F,.10F,.95F},unit==1?Shop::Wood:Shop::Accent);
  auto sm=b.d.materials[Shop::Sign];sm.texture=signs[unit];sm.name="Protected row tenant "+std::to_string(unit);const auto mat=unsigned(b.d.materials.size());b.d.materials.push_back(sm);
  auto& sign=b.box("Row separate supported tenant sign",{center,2.96F,3.46F},{3.7F,.40F,.12F},Shop::Frame);sign.face_materials[0]=std::uint16_t(mat);
  b.box("Row tenant entrance light [retail:sales]",{entry,2.49F,3.63F},{.25F,.03F,.18F},Shop::Lamp);
  b.box("Row upper recessed window",{center,4.73F,1.82F},{2.10F,1.44F,.025F},Shop::Dark);
  b.box("Row upper aluminum sill",{center,3.96F,1.88F},{2.20F,.07F,.18F},Shop::Metal);
  for(float x:{center-1.08F,center,center+1.08F})b.box("Row upper sash upright",{x,4.73F,1.86F},{.05F,1.54F,.07F},Shop::Metal);
  b.box("Row upper sun hood",{center,5.55F,2.05F},{2.4F,.07F,.48F},Shop::Roof);
  b.box("Row tenant rear counter",{center-.65F,.65F,-1.7F},{1.7F,1.0F,.70F},Shop::Wood);
  b.box("Row tenant ceiling light [retail:task]",{center+.70F,3.02F,-.5F},{.16F,.04F,2.F},Shop::Lamp);
  if(unit!=1)b.shelf(center-1.2F,-2.80F,1.50F);
  else {b.box("Diner two-place table",{center-1.F,.89F,.55F},{1.1F,.06F,.65F},Shop::Wood);b.box("Diner table pedestal",{center-1.F,.50F,.55F},{.12F,.72F,.12F},Shop::Metal);for(float z:{-.06F,1.16F}){b.box("Diner chair seat",{center-1.F,.59F,z},{.48F,.08F,.45F},Shop::Accent);b.box("Diner chair support",{center-1.F,.35F,z},{.34F,.40F,.30F},Shop::Wood);}}
 }
 for(float x:{-4.8F,0.F,4.8F}){
  b.box("Row rear service door",{x,1.18F,-3.805F},{.86F,2.04F,.03F},Shop::Frame);
  b.box("Detail row rear door handle",{x+.30F,1.15F,-3.85F},{.03F,.23F,.04F},Shop::Metal);
  b.box("Row rear condenser plinth",{x-1.1F,.20F,-4.09F},{.86F,.16F,.51F},Shop::Stone);
  b.box("Row rear condenser housing",{x-1.1F,.57F,-4.09F},{.76F,.58F,.40F},Shop::White);
  b.box("Row rear condenser grille",{x-1.1F,.57F,-4.301F},{.61F,.42F,.015F},Shop::Dark);
  b.box("Row upper rear frosted window frame",{x,4.72F,-3.815F},{1.43F,.95F,.05F},Shop::Frame);
  b.box("Row upper rear opaque frosted pane",{x,4.72F,-3.845F},{1.29F,.81F,.018F},Shop::Metal);
  b.box("Row upper rear sill",{x,4.20F,-3.86F},{1.54F,.07F,.18F},Shop::Stone);
 }
 // Main row visit belongs to the middle diner; other doors remain usable geometry.
 b.box("Row continuous flush arcade walk",{0,.135F,4.17F},{14.4F,.03F,1.66F},Shop::Stone);
 for(float x:{-7.15F,7.15F})b.box("Row rainwater downpipe",{x,3.17F,-3.87F},{.08F,6.10F,.08F},Shop::Metal);
 return b.finish();
}
void raised_name(Shop& b,const std::string& text,float x,float y,float z,float height,unsigned material){
 const float pitch=height*.91F;
 for(std::size_t i=0;i<text.size();++i)for(const auto& s:raised_lettering::glyph(text[i])){
  const float dx=(s.x0-s.x1)*height,dy=(s.y1-s.y0)*height;
  auto& o=b.box("Protected raised business lettering",{x-float(i)*pitch-(s.x0+s.x1)*height*.5F,y+(s.y0+s.y1-1)*height*.5F,z},{height*.07F,std::hypot(dx,dy)+.012F,.018F},material);o.rotation_degrees[2]=-std::atan2(dx,dy)*57.29578F;
 }
}
AssetDocument barber(){
 Shop b(91,"Nakamura Neighborhood Barber",6.4F,8.4F,"sign_barber_nakamura");
 b.d.materials[Shop::Wall].texture="wall_microtile_warm_02";b.d.materials[Shop::Accent].base_color={.17F,.29F,.36F,1};
 b.d.materials[Shop::Floor].texture.clear();b.d.materials[Shop::Floor].base_color={.59F,.64F,.63F,1};
 b.shell(2.4F,-3.2F,2.6F,3.0F,1.45F);b.service(2.4F,-3.2F);
 for(auto& o:b.d.objects)if(o.name=="Rear rain downpipe"){o.position[1]=2.84F;o.dimensions[1]=5.44F;}
 auto pole_blue=b.d.materials[Shop::Accent];pole_blue.name="Protected barber pole blue";pole_blue.base_color={.08F,.20F,.48F,1};const auto blue=unsigned(b.d.materials.size());b.d.materials.push_back(pole_blue);
 b.box("Barber residence rear window frame",{0,4.35F,-3.215F},{1.9F,1.12F,.05F},Shop::Frame);
 b.box("Barber residence rear frosted pane",{0,4.35F,-3.245F},{1.76F,.98F,.02F},Shop::Metal);
 b.box("Barber residence rear sill",{0,3.73F,-3.28F},{2.04F,.07F,.18F},Shop::Stone);
 b.box("Barber upper residence volume",{0,4.35F,-.65F},{4.8F,2.55F,5.10F},Shop::Wall);
 b.box("Barber residence flat roof",{0,5.68F,-.65F},{5.12F,.13F,5.45F},Shop::Roof);
 for(float x:{-1.05F,1.05F}){
  b.box("Barber upper window dark recess",{x,4.47F,1.914F},{1.45F,1.37F,.025F},Shop::Dark);
  b.frame(x,4.47F,1.94F,1.45F,1.37F);
  b.box("Barber upper sash centre",{x,4.47F,1.97F},{.04F,1.37F,.05F},Shop::Metal);
  b.box("Barber upper window sill",{x,3.74F,1.98F},{1.60F,.07F,.20F},Shop::Stone);
 }
 b.box("Barber supported blue fascia",{0,2.75F,2.78F},{4.85F,.56F,.34F},Shop::Accent);
 auto& sign=b.box("Nakamura barber sign",{-.20F,2.76F,2.958F},{3.70F,.39F,.012F},Shop::Accent);sign.face_materials[0]=Shop::Sign;
 b.box("Barber entrance canopy",{1.45F,2.45F,2.97F},{1.55F,.09F,.80F},Shop::Metal);
 // A fixed barber pole, with modest red/white/blue rings and wall brackets.
 for(float y:{1.18F,2.24F})b.box("Barber pole bracket",{-2.16F,y,2.86F},{.12F,.07F,.40F},Shop::Metal);
 for(unsigned i=0;i<9;++i){auto& o=b.box("Barber pole colored ring",{-2.16F,1.30F+float(i)*.10F,3.02F},{.19F,.10F,.19F},i%3==0?Shop::Red:i%3==1?Shop::White:blue);o.kind=AssetObjectKind::Cylinder;o.segments=10;}
 for(float y:{1.22F,2.20F}){auto& o=b.box("Barber pole capped end",{-2.16F,y,3.02F},{.23F,.11F,.23F},Shop::Metal);o.kind=AssetObjectKind::Cylinder;o.segments=10;}
 for(float z:{.85F,-1.05F}){
  b.box("Barber chair weighted foot",{-.85F,.22F,z},{.66F,.14F,.66F},Shop::Metal);
  b.box("Barber chair hydraulic column",{-.85F,.44F,z},{.20F,.32F,.20F},Shop::Metal);
  b.box("Barber chair padded seat",{-.85F,.69F,z},{.68F,.18F,.70F},Shop::Accent);
  b.box("Barber chair padded back",{-.49F,.98F,z},{.15F,.62F,.70F},Shop::Accent);
  for(float side:{-1.F,1.F})b.box("Barber chair armrest",{-.85F,.92F,z+side*.39F},{.58F,.10F,.10F},Shop::Metal);
  b.box("Barber wall workstation cabinet",{-2.03F,.66F,z},{.43F,1.02F,.98F},Shop::Wood);
  b.box("Barber wall mirror frame",{-2.11F,1.83F,z},{.10F,1.03F,.85F},Shop::Metal);
  b.box("Barber mirror reflective face",{-2.05F,1.83F,z},{.015F,.91F,.73F},Shop::Glass);
  b.box("Detail barber folded towel",{-1.99F,1.23F,z+.21F},{.25F,.09F,.28F},Shop::White);
 }
 b.box("Barber reception till counter",{.30F,.66F,-2.40F},{1.12F,1.02F,.55F},Shop::Wood);
 b.box("Detail barber cash terminal",{.37F,1.29F,-2.39F},{.27F,.21F,.22F},Shop::Dark);
 b.box("Barber interior task light [retail:task]",{.6F,2.86F,-.4F},{.16F,.04F,2.8F},Shop::Lamp);
 b.box("Barber after-hours privacy blind [retail:closed]",{-.5F,1.45F,2.50F},{2.82F,1.80F,.025F},Shop::Paper);
 return b.finish();
}
AssetDocument cleaner(){
 Shop b(92,"Sora Neighborhood Dry Cleaner",6,8,"");
 b.d.materials[Shop::Wall].base_color={.83F,.85F,.81F,1};b.d.materials[Shop::Accent].base_color={.23F,.39F,.45F,1};
 b.d.materials[Shop::Floor].texture.clear();b.d.materials[Shop::Floor].base_color={.71F,.72F,.66F,1};
 b.shell(2.25F,-2.9F,2.5F,3.20F,1.35F);b.service(2.25F,-2.9F);
 b.box("Cleaner folded shallow roof",{0,3.31F,-.20F},{4.85F,.14F,5.80F},Shop::Roof);
 b.box("Cleaner supported blue sign band",{0,2.83F,2.73F},{4.65F,.65F,.32F},Shop::Accent);
 raised_name(b,"SORA CLEAN",1.64F,2.87F,2.905F,.31F,Shop::White);
 b.box("Cleaner receipt counter",{-.78F,.70F,.15F},{1.95F,1.10F,.74F},Shop::White);
 b.box("Cleaner durable counter surface",{-.78F,1.28F,.15F},{2.05F,.06F,.80F},Shop::Wood);
 b.box("Detail cleaner till terminal",{-.13F,1.43F,.15F},{.26F,.24F,.25F},Shop::Dark);
 // Actual hanging garments behind the service counter; no public laundry machines.
 for(float x:{-1.83F,.03F})b.box("Cleaner garment rack post",{x,1.26F,-1.40F},{.055F,2.20F,.055F},Shop::Metal);
 b.box("Cleaner garment hanging rail",{-.9F,2.34F,-1.4F},{1.92F,.05F,.05F},Shop::Metal);
 for(unsigned i=0;i<5;++i){const float x=-1.63F+float(i)*.36F;const auto cloth=i%3==0?Shop::Accent:i%3==1?Shop::White:Shop::Paper;
  b.box("Cleaner hanging garment body",{x,1.59F,-1.40F},{.29F,.88F,.075F},cloth);
  b.box("Cleaner garment shoulder",{x,2.07F,-1.40F},{.35F,.12F,.08F},cloth);
  for(float side:{-1.F,1.F}){auto& sleeve=b.box("Cleaner garment hanging sleeve",{x+side*.17F,1.82F,-1.40F},{.08F,.47F,.075F},cloth);sleeve.rotation_degrees[2]=side*8.F;}
  b.box("Detail cleaner hanger neck",{x,2.25F,-1.40F},{.018F,.16F,.02F},Shop::Metal);
 }

 b.box("Cleaner packaging cabinet",{-1.38F,.73F,-2.47F},{1.45F,1.16F,.52F},Shop::Wood);
 b.box("Detail cleaner folded garment parcels",{-1.78F,1.43F,-2.45F},{.41F,.18F,.42F},Shop::Paper);b.repeat(3,1,1,{.46F,0,0});
 b.box("Cleaner interior task light [retail:task]",{.60F,3.06F,-.65F},{.15F,.04F,2.40F},Shop::Lamp);
 b.box("Cleaner rolled security shutter housing",{0,2.42F,2.65F},{4.13F,.15F,.18F},Shop::Metal);
 b.box("Cleaner closed security shutter [retail:closed]",{0,1.29F,2.65F},{4.13F,2.10F,.028F},Shop::Metal);
 return b.finish();
}
void dining_booth(Shop& b,float x,float z){
 b.box("Restaurant booth table top",{x,.90F,z},{1.15F,.06F,.72F},Shop::Wood);
 b.box("Restaurant booth table pedestal",{x,.52F,z},{.14F,.70F,.14F},Shop::Metal);
 for(float side:{-1.F,1.F}){
  b.box("Restaurant booth upholstered bench",{x,.62F,z+side*.66F},{1.20F,.16F,.49F},Shop::Accent);
  b.box("Restaurant booth supported seat base",{x,.36F,z+side*.66F},{1.12F,.36F,.42F},Shop::Wood);
  b.box("Restaurant booth upholstered back",{x,.95F,z+side*.89F},{1.22F,.77F,.13F},Shop::Accent);
 }
 b.box("Detail restaurant table menu stand",{x,.995F,z+.12F},{.12F,.16F,.08F},Shop::Paper);
}
AssetDocument family_restaurant(){
 Shop b(59,"Family Restaurant Hoshino",18,20,"sign_family_hoshino");
 const auto foliage=unsigned(b.d.materials.size());auto green=b.d.materials[Shop::Accent];green.name="Protected maintained hedge green";green.base_color={.22F,.32F,.19F,1};b.d.materials.push_back(green);
 b.d.materials[Shop::Wall].base_color={.85F,.77F,.63F,1};b.d.materials[Shop::Accent].base_color={.38F,.19F,.13F,1};
 b.shell(7,-7.F,3.F,3.75F,5.5F);b.service(7,-7.F);
 b.box("Restaurant wide upper roof",{0,3.97F,-2.F},{14.70F,.28F,10.65F},Shop::Roof);
 for(float side:{-1.F,1.F})b.box("Restaurant deep side roof fascia",{side*7.25F,3.75F,-2.F},{.17F,.45F,10.65F},Shop::Accent);
 b.box("Restaurant deep front roof fascia",{0,3.75F,3.28F},{14.70F,.45F,.18F},Shop::Accent);
 b.box("Restaurant supported entrance gable sign",{4.72F,3.64F,3.45F},{4.12F,.82F,.32F},Shop::Wood);
 auto& sign=b.box("Hoshino family restaurant sign",{4.72F,3.64F,3.618F},{3.90F,.67F,.012F},Shop::Wood);sign.face_materials[0]=Shop::Sign;
 b.box("Restaurant sheltered entry roof",{5.5F,2.85F,3.85F},{2.4F,.16F,1.90F},Shop::Accent);
 for(float x:{4.43F,6.57F})b.box("Restaurant entry portico column",{x,1.45F,4.68F},{.15F,2.65F,.15F},Shop::Wood);
 b.box("Restaurant entry lamp [retail:sales]",{5.5F,2.75F,3.96F},{.60F,.025F,.28F},Shop::Lamp);
 // Public aisle remains at x=5.5; the dining room occupies the left-hand bays.
 for(float x:{-5.4F,-2.6F,.2F})for(float z:{1.2F,-1.35F})dining_booth(b,x,z);
 b.box("Restaurant kitchen separation wall",{-1.0F,1.85F,-3.70F},{11.80F,3.40F,.13F},Shop::Wall);
 b.box("Restaurant server counter",{3.80F,.68F,-2.0F},{1.38F,1.06F,1.9F},Shop::Wood);
 b.box("Restaurant server counter worktop",{3.80F,1.25F,-2.0F},{1.48F,.08F,2.F},Shop::Stone);
 b.box("Detail restaurant drink machine",{3.80F,1.60F,-2.3F},{.62F,.61F,.55F},Shop::Metal);
 b.box("Restaurant kitchen stainless preparation run",{-3.8F,.70F,-6.35F},{4.6F,1.10F,.72F},Shop::Metal);
 b.box("Restaurant kitchen cooking range",{.3F,.70F,-6.35F},{2.30F,1.10F,.72F},Shop::Metal);
 b.box("Restaurant kitchen extraction canopy",{.3F,2.80F,-6.35F},{2.50F,.30F,.90F},Shop::Metal);
 b.box("Restaurant kitchen tall cold storage",{3.8F,1.25F,-6.18F},{1.20F,2.20F,1.F},Shop::White);
 b.box("Restaurant kitchen exhaust roof curb",{-3.2F,4.25F,-5.30F},{1.25F,.30F,.85F},Shop::Stone);
 b.box("Restaurant kitchen exhaust fan hood",{-3.2F,4.68F,-5.30F},{1.05F,.50F,.66F},Shop::Metal);
 for(float x:{-4.2F,0.F,4.2F})b.box("Restaurant ceiling task light [retail:task]",{x,3.56F,-.6F},{.80F,.05F,.50F},Shop::Lamp);
 // Finished forecourt: three marked parking bays and a separate level walk.
 b.box("Restaurant forecourt asphalt parking",{-2.0F,.123F,6.65F},{9.1F,.006F,5.20F},Shop::Dark);
 for(float x:{-6.4F,-3.5F,-.6F,2.3F})b.box("Parking durable bay stripe",{x,.130F,6.65F},{.085F,.006F,5.10F},Shop::White);
 for(float x:{-4.95F,-2.05F,.85F})b.box("Parking grounded wheel stop",{x,.205F,4.62F},{1.60F,.15F,.16F},Shop::Stone);
 b.box("Restaurant roadside low planting bed",{-7.65F,.29F,6.0F},{.58F,.32F,5.8F},Shop::Stone);
 b.box("Restaurant maintained low hedge",{-7.65F,.66F,6.0F},{.46F,.42F,5.66F},foliage);
 b.box("Restaurant roadside sign grounded post",{7.65F,1.51F,6.40F},{.18F,2.78F,.18F},Shop::Wood);
 auto& roadside=b.box("Restaurant roadside sign housing",{7.65F,3.34F,6.40F},{1.82F,.88F,.18F},Shop::Wood);roadside.face_materials[0]=Shop::Sign;
 b.box("Restaurant after-hours window blind [retail:closed]",{-.90F,1.45F,2.90F},{11.50F,1.80F,.026F},Shop::Paper);
 return b.finish();
}
AssetDocument chinese_diner(){
 Shop b(93,"Minato Neighborhood Chinese Diner",7,9,"");
 b.d.materials[Shop::Wall].texture="wall_microtile_warm_02";b.d.materials[Shop::Wall].base_color={.81F,.78F,.66F,1};
 b.d.materials[Shop::Accent].base_color={.49F,.15F,.10F,1};
 b.shell(2.7F,-3.5F,2.9F,3.25F,1.75F);b.service(2.7F,-3.5F);
 b.box("Chinese diner folded flat roof",{0,3.43F,-.30F},{5.80F,.20F,6.85F},Shop::Roof);
 b.box("Chinese diner red deep sign housing",{0,2.86F,3.14F},{5.55F,.61F,.32F},Shop::Accent);
 raised_name(b,"MINATO",.08F,2.88F,3.314F,.31F,Shop::Paper);
 // Original geometric kanji '中華', independently drawn strokes (no brand artwork).
 auto stroke=[&](float x,float y,float w,float h){b.box("Chinese diner original kanji sign stroke",{x,y,3.314F},{w,h,.018F},Shop::Paper);};
 for(float x:{1.76F,2.22F})stroke(x,2.88F,.027F,.24F);for(float y:{2.76F,3.F})stroke(1.99F,y,.48F,.027F);stroke(1.99F,2.87F,.029F,.46F);
 for(float y:{2.73F,2.83F,2.94F,3.04F})stroke(1.23F,y,.44F,.022F);stroke(1.23F,2.88F,.026F,.42F);for(float x:{1.10F,1.36F}){stroke(x,3.01F,.022F,.13F);stroke(x,2.82F,.022F,.18F);}
 b.box("Chinese diner red window awning",{-.65F,2.45F,3.35F},{3.7F,.10F,.79F},Shop::Accent);
 for(float x:{1.35F,1.75F,2.15F})b.box("Chinese diner split noren [retail:open]",{x,2.34F,3.10F},{.37F,.18F,.025F},Shop::Accent);
 b.box("Chinese diner kitchen counter",{-.85F,.66F,-1.05F},{2.95F,1.02F,.68F},Shop::Metal);
 b.box("Chinese diner counter laminate top",{-.85F,1.20F,-1.05F},{3.02F,.06F,.76F},Shop::Wood);
 for(float x:{-1.95F,-1.08F,-.21F}){
  b.box("Chinese diner stool pedestal",{x,.42F,-.26F},{.13F,.55F,.13F},Shop::Metal);
  auto& seat=b.box("Chinese diner round stool seat",{x,.73F,-.26F},{.43F,.08F,.43F},Shop::Accent);seat.kind=AssetObjectKind::Cylinder;seat.segments=10;
  b.box("Chinese diner stool grounded foot",{x,.18F,-.26F},{.36F,.06F,.36F},Shop::Metal);
 }
 dining_booth(b,-1.14F,1.31F);
 b.box("Chinese diner stove enclosure",{-1.0F,.76F,-2.70F},{2.70F,1.22F,.76F},Shop::Metal);
 b.box("Chinese diner kitchen extraction hood",{-1.F,2.55F,-2.70F},{2.95F,.30F,.95F},Shop::Metal);
 b.box("Chinese diner outside exhaust riser",{-.90F,2.70F,-3.71F},{.39F,5.05F,.39F},Shop::Metal);
 b.box("Chinese diner flue rain cowl",{-.90F,5.29F,-3.71F},{.64F,.12F,.64F},Shop::Metal);
 b.box("Chinese diner kitchen task light [retail:task]",{.65F,3.09F,-.80F},{.15F,.04F,2.60F},Shop::Lamp);
 b.box("Chinese diner shutter housing",{0,2.45F,3.02F},{5.F,.17F,.19F},Shop::Metal);
 b.box("Chinese diner closed shutter [retail:closed]",{0,1.31F,3.025F},{5.F,2.15F,.03F},Shop::Metal);
 auto d=b.finish();d.appearances[1].overrides[1].material.base_color={.43F,.21F,.15F,1};d.appearances[2].overrides[1].material.base_color={.40F,.18F,.14F,1};return d;
}
AssetDocument teal_operations(){
 auto d=older_neighborhood::document(82);
 d.provenance="Metroplex daily shops v2; teal original exterior preserved; ground-floor operation and assumed interior only";
 for(auto& o:d.objects)if(o.name=="Site closed beige roller shutter" || o.name=="Domestic roller shutter corrugation" || o.name=="Site shutter bottom rail" || o.name=="Domestic shutter recessed handle")o.name+=" [retail:closed]";
 auto material=[&](const char* name){for(unsigned i=0;i<d.materials.size();++i)if(d.materials[i].name==name)return i;throw std::runtime_error("teal material absent");};
 const auto wood=material("Dark stained timber"),metal=material("Satin aged aluminum"),enamel=material("Service appliance warm enamel"),floor=material("Worn swept concrete");
 const auto glass=unsigned(d.materials.size());d.materials.push_back({"Architectural clear glazing","",.25F,.18F,0,{.70F,.80F,.84F,.10F},1});
 const auto lamp=unsigned(d.materials.size());d.materials.push_back({"Metropolitan continuous emission teal task light","",.02F,.62F,.5F,{1,.87F,.68F,1},1});
 auto box=[&](std::string n,P p,P size,unsigned m)->AssetObject&{AssetObject o;o.id=std::uint32_t(d.objects.size()+1);o.name=n;o.position=p;o.dimensions=size;o.face_materials.fill(std::uint16_t(m));d.objects.push_back(o);return d.objects.back();};
 auto pane=[&](const char* n,P p,float w,float h){auto& o=box(n,p,{w,.01F,h},glass);o.kind=AssetObjectKind::Plane;o.rotation_degrees[0]=90;};
 // Original closed shutters roll into their existing header; keep every external
 // authored wall, tile, roof and piece of street equipment at its original size.
 pane("Teal old shop display clear panel",{-2.09F,1.31F,2.85F},2.20F,2.27F);
 for(float x:{-3.19F,-2.09F,-.99F})box("Teal display slim mullion",{x,1.31F,2.865F},{.035F,2.27F,.055F},metal);
 for(float x:{-.38F,1.32F})pane("Teal doorway fixed sidelight",{x,1.30F,2.85F},.40F,2.24F);
 for(float x:{-.16F,1.10F})box("Teal doorway jamb",{x,1.30F,2.86F},{.04F,2.30F,.06F},metal);
 pane("Teal door closed leaf [retail:closed]",{.47F,1.30F,2.85F},1.20F,2.24F);
 pane("Teal parked door leaf [retail:trading]",{-.81F,1.30F,2.73F},1.20F,2.24F);
 box("Teal flush entry walk",{.47F,.10F,3.645F},{1.35F,.04F,1.29F},floor);
 box("Teal shop old wooden counter",{-1.0F,.63F,-1.40F},{1.55F,1.02F,.65F},wood);
 box("Teal shop worn counter worktop",{-1.0F,1.17F,-1.40F},{1.65F,.06F,.72F},enamel);
 for(float h:{.44F,.98F,1.52F}){
  box("Teal shop rear goods shelf",{-1.6F,h,-2.8F},{2.4F,.045F,.48F},wood);
  for(unsigned i=0;i<6;++i)box("Detail teal household goods",{-2.58F+float(i)*.38F,h+.14F,-2.79F},{.27F,.25F,.26F},enamel);
 }
 for(float x:{-2.8F,-.4F})box("Teal shop shelf upright",{x,1.F,-2.8F},{.055F,1.76F,.48F},wood);
 box("Teal interior light [retail:task]",{.40F,2.91F,-.50F},{.15F,.04F,2.2F},lamp);
 return d;
}
AssetDocument teal_far(const AssetDocument& source){
 auto d=source;d.objects.clear();d.appearances.clear();
 auto mat=[&](const char* name){for(unsigned i=0;i<d.materials.size();++i)if(d.materials[i].name==name)return i;throw std::runtime_error("teal Far material absent");};
 auto box=[&](std::string n,P p,P size,unsigned m){AssetObject o;o.id=std::uint32_t(d.objects.size()+1);o.name=n;o.position=p;o.dimensions=size;o.face_materials.fill(std::uint16_t(m));d.objects.push_back(o);};
 box("Far ground mass",{0,1.62F,-.34F},{7.F,3.F,6.28F},mat("Maintained mineral plaster"));
 box("Far teal middle mass",{0,4.62F,-.34F},{7.F,3.F,6.28F},mat("Glazed teal square tile"));
 box("Far ivory upper mass",{0,7.62F,-.34F},{7.F,3.F,6.28F},mat("Maintained mineral plaster"));
 for(unsigned row=0;row<3;++row){const float t=float(row)/3.F;box("Far stepped hip roof",{0,9.16F+t*.84F,-.30F},{7.92F-5.6F*t,.30F,7.52F*(1-t)+.13F},mat("Dark weathered roof"));}
 for(const auto& o:source.objects)if(o.name=="Site swept concrete apron" || o.name=="Site broad faded cyan sign fascia" || o.name=="Site right entrance short awning" || (o.name.find("glazing")!=std::string::npos && o.position[2]>2.9F && o.position[1]>3.F)){auto copy=o;if(o.name.find("glazing")!=std::string::npos){copy.kind=AssetObjectKind::Plane;copy.position[2]+=o.dimensions[2]*.5F;copy.dimensions={o.dimensions[0],.01F,o.dimensions[1]};copy.rotation_degrees={90,0,0};}copy.id=std::uint32_t(d.objects.size()+1);d.objects.push_back(copy);}
 const auto opaque=mat("Dark stained timber");
 for(float x:{-2.09F,.47F}){box("Far opaque open storefront [retail:trading]",{x,1.30F,2.915F},{2.30F,.01F,2.36F},opaque);d.objects.back().kind=AssetObjectKind::Plane;d.objects.back().rotation_degrees[0]=90;
 box("Far opaque closed frontage [retail:closed]",{x,1.30F,2.915F},{2.30F,.01F,2.36F},mat("Sand beige rolling shutter"));d.objects.back().kind=AssetObjectKind::Plane;d.objects.back().rotation_degrees[0]=90;}
 return d;
}
}
AssetDocument previous_document(std::size_t slot){if(slot==10)return convenience();if(slot==56)return bakery();if(slot==66)return pharmacy();if(slot==67)return shop_row();if(slot==91)return barber();if(slot==92)return cleaner();if(slot==59)return family_restaurant();if(slot==93)return chinese_diner();if(slot==82)return teal_operations();throw std::invalid_argument("unknown daily shop");}
AssetDocument document(std::size_t slot){auto d=previous_document(slot);low_commercial_refinement::rebuild(d,slot);return d;}
AssetDocument distant_document(const AssetDocument& source){
 const int slot=index(source);if(slot<0)return source;if(slot==82){auto d=teal_far(source);d.mesh_path.clear();return d;}auto d=source;d.objects.clear();d.appearances.clear();
 if(source.mesh_path.starts_with("models/daily_shops/reference_"))d.mesh_path=slot==56?"models/daily_shops/mugi_gable_v2.obj":"";
 const auto room=layout(slot);const float half=room.half,back=room.back,front=room.front,height=room.eave;
 auto add=[&](AssetObject o){o.id=std::uint32_t(d.objects.size()+1);d.objects.push_back(std::move(o));};
 AssetObject body;body.name="Daily shop Far sealed body";body.position={0,(height+.12F)*.5F,(back+front)*.5F};body.dimensions={half*2,height-.12F,front-back};body.face_materials.fill(Shop::Wall);add(body);
 for(const auto& o:source.objects)if(o.name=="Site continuous pavement" || o.name=="Entrance sheltered flush approach" ||
  o.name=="Flat waterproof roof with raised edge" || o.name=="Side continuous parapet coping" || o.name=="Front rear parapet coping" ||
  o.name=="Corner mart broad white sign fascia" || o.name=="Corner mart restrained green identity band" ||
  o.name=="Bakery pitched standing seam roof" || o.name=="Bakery ridge cap" || o.name=="Bakery supported timber sign housing" ||
  o.name=="Bakery cloth window awning" || o.name=="Bakery entrance flat canopy" ||
  o.name=="Drugstore raised service roof" || o.name=="Drugstore lower front canopy roof" || o.name=="Drugstore green sign cornice" ||
  o.name=="Row upper rear rooms" || o.name=="Row upper projecting eave" || o.name=="Row individual canopy" || o.name=="Row separate supported tenant sign" ||
  o.name=="Barber upper residence volume" || o.name=="Barber residence flat roof" || o.name=="Barber supported blue fascia" || o.name=="Barber entrance canopy" ||
  o.name=="Cleaner folded shallow roof" || o.name=="Cleaner supported blue sign band" ||
  o.name=="Restaurant roadside sign grounded post" || o.name=="Restaurant roadside sign housing" || o.name=="Restaurant wide upper roof" || o.name=="Restaurant deep front roof fascia" || o.name=="Restaurant supported entrance gable sign" || o.name=="Restaurant sheltered entry roof" || o.name=="Restaurant forecourt asphalt parking" || o.name=="Parking durable bay stripe" ||
  o.name=="Chinese diner folded flat roof" || o.name=="Chinese diner red deep sign housing" || o.name=="Chinese diner red window awning"){auto copy=o;if(o.name=="Parking durable bay stripe"){copy.kind=AssetObjectKind::Plane;copy.dimensions={o.dimensions[0],.01F,o.dimensions[2]};}add(copy);}
 auto opaque=d.materials[Shop::Dark];opaque.name="Far opaque storefront";opaque.texture.clear();opaque.emission=0;opaque.base_color={.24F,.29F,.27F,1};const auto mat=std::uint16_t(d.materials.size());d.materials.push_back(opaque);
 AssetObject window;window.name="Far opaque shopfront";window.kind=AssetObjectKind::Plane;window.position={0,1.45F,front+.005F};window.dimensions={half*2-.36F,.01F,1.8F};window.rotation_degrees={90,0,0};window.face_materials.fill(mat);add(window);return d;
}
}
