#pragma once
#include "engine/assets/asset_builder.h"
#include "engine/assets/commercial_reference_geometry.h"
#include <algorithm>
#include <cmath>
#include <string_view>

// Reference-derived successors. Existing daily/grocery/cafe generators stay
// immutable; these changes are applied only when publishing the next revision.
namespace metroplex::assets::low_commercial_refinement {
using P=std::array<float,3>;
using C=std::array<float,4>;
struct Builder {
 AssetDocument& d;
 explicit Builder(AssetDocument& document):d(document){}
 std::uint16_t material(std::string name,C color,const char* texture=""){
  const auto slot=std::uint16_t(d.materials.size());d.materials.push_back({std::move(name),texture,.04F,.82F,0,color,1});return slot;
 }
 void paint(unsigned slot,C color,const char* texture=nullptr){
  const auto old=d.materials[slot].base_color;d.materials[slot].base_color=color;
  if(texture)d.materials[slot].texture=texture;
  for(auto& appearance:d.appearances)for(auto& v:appearance.overrides)if(v.slot==slot){
   for(unsigned axis=0;axis<3;++axis)v.material.base_color[axis]=std::clamp(color[axis]+(v.material.base_color[axis]-old[axis])*.35F,0.F,1.F);
   if(texture)v.material.texture=texture;
  }
 }
 AssetObject& box(std::string name,P p,P size,std::uint16_t mat){
  AssetObject o;o.id=std::uint32_t(d.objects.size()+1);o.name=std::move(name);o.position=p;o.dimensions=size;o.face_materials.fill(mat);d.objects.push_back(std::move(o));return d.objects.back();
 }
 AssetObject& plane(std::string name,P p,float w,float h,std::uint16_t mat,float yaw=0){
  auto& o=box(std::move(name),p,{w,.01F,h},mat);o.kind=AssetObjectKind::Plane;o.rotation_degrees={90,yaw,0};return o;
 }
 void repeat(unsigned count,P spacing){d.objects.back().array_count={spacing[0]!=0?count:1U,spacing[1]!=0?count:1U,spacing[2]!=0?count:1U};d.objects.back().array_spacing=spacing;}
 void remove(std::string_view name){std::erase_if(d.objects,[&](const auto& o){return o.name==name;});}
 void assign(std::string_view name,std::uint16_t mat){for(auto& o:d.objects)if(o.name.starts_with(name))o.face_materials.fill(mat);}
 void frame(P p,float w,float h,std::uint16_t mat){
  for(float s:{-1.F,1.F})box("Reference supported window jamb",{p[0]+s*w*.5F,p[1],p[2]},{.055F,h,.07F},mat);
  for(float s:{-1.F,1.F})box("Reference supported window rail",{p[0],p[1]+s*h*.5F,p[2]},{w,.055F,.07F},mat);
 }
 void side_window(float half,float front,float back,float eave,float center,float w,float h,std::uint16_t wall,std::uint16_t glass,std::uint16_t trim){
  std::erase_if(d.objects,[&](const auto& o){return o.name=="Side supported wall" && o.position[0]<0;});
  const float bottom=center-h*.5F,top=center+h*.5F,z=(back+front)*.5F;
  box("Reference side wall below display",{-half+.08F,(bottom+.15F)*.5F,z},{.16F,bottom-.15F,front-back},wall);
  box("Reference side wall above display",{-half+.08F,(top+eave)*.5F,z},{.16F,eave-top,front-back},wall);
  for(float s:{-1.F,1.F})box("Reference side display end pier",{-half+.08F,center,z+s*((front-back+w)*.25F)},{.16F,h,(front-back-w)*.5F},wall);
  plane("Reference clear side display",{-half-.012F,center,z},w,h,glass,-90);
  for(float y:{bottom,top})box("Reference side window rail",{-half-.04F,y,z},{.08F,.06F,w+.08F},trim);
  for(float zz:{z-w*.5F,z,z+w*.5F})box("Reference side window jamb",{-half-.04F,center,zz},{.08F,h+.06F,.06F},trim);
 }
 void side_cladding(float half,float back,float front,float height,std::uint16_t wood){
  for(float side:{-1.F,1.F}){
   plane("Reference vertical timber dado",{side*(half+.025F),.15F+height*.5F,(back+front)*.5F},front-back,height,wood,side*90.F);
   box("Reference timber dado cap",{side*(half+.045F),.15F+height,(front+back)*.5F},{.085F,.09F,front-back},wood);
  }
 }
 void planter(float x,float z,float width,std::uint16_t pot,std::uint16_t leaves){
  box("Detail reference grounded planter",{x,.23F,z},{width,.22F,.30F},pot);
  auto& crown=box("Detail reference planted foliage",{x,.43F,z},{width*.86F,.26F,.29F},leaves);crown.kind=AssetObjectKind::Sphere;crown.segments=6;
 }
 void board(float x,float z,float w,float height,std::uint16_t wood,std::uint16_t ink){
  auto& face=box("Reference shop A board",{x,height*.5F+.18F,z},{w,height,.055F},ink);face.rotation_degrees[0]=-5;
  for(float s:{-1.F,1.F})box("Reference A board supported leg",{x+s*(w*.5F+.035F),height*.5F+.09F,z},{.055F,height+.18F,.08F},wood);
 }
 void condenser(float x,float y,float z,std::uint16_t enamel,std::uint16_t dark,std::uint16_t metal){
  box("Detail reference air conditioner",{x,y,z},{.75F,.53F,.33F},enamel);
  auto& fan=box("Detail reference air conditioner fan",{x,y,z+.17F},{.36F,.02F,.36F},dark);fan.kind=AssetObjectKind::Cylinder;fan.rotation_degrees[0]=90;fan.segments=12;
  box("Detail reference condenser guard",{x-.25F,y-.18F,z+.19F},{.50F,.014F,.018F},metal);d.objects.back().array_count={1,8,1};d.objects.back().array_spacing={0,.05F,0};
 }
 void parapet(float half,float back,float front,float roof,float height,std::uint16_t mat){
  for(float side:{-1.F,1.F})box("Reference flat roof parapet",{side*(half+.05F),roof+height*.5F,(back+front)*.5F},{.12F,height,front-back+.20F},mat);
  for(float z:{back-.05F,front+.05F})box("Reference flat roof transverse parapet",{0,roof+height*.5F,z},{2*half+.20F,height,.12F},mat);
 }
 void cowl(float x,float roof,float z,std::uint16_t mat,std::uint16_t dark){
  box("Detail reference ventilation grounded curb",{x,roof+.08F,z},{.47F,.16F,.48F},mat);
  auto& hood=box("Detail reference curved ventilation cowl",{x,roof+.26F,z},{.43F,.38F,.43F},mat);hood.kind=AssetObjectKind::Cylinder;hood.segments=8;hood.rotation_degrees[0]=90;
  plane("Detail reference ventilation mouth",{x,roof+.23F,z+.20F},.31F,.19F,dark);
 }
 void umbrella(float x,float z,std::uint16_t mat,std::uint16_t dark){
  box("Detail reference umbrella stand foot",{x,.22F,z},{.28F,.14F,.27F},mat);
  for(float dx:{-.13F,.13F})box("Detail reference umbrella stand open side",{x+dx,.40F,z},{.02F,.37F,.25F},mat);
  for(float dx:{-.07F,.07F})box("Detail reference umbrella handle",{x+dx,.61F,z},{.025F,.57F,.025F},dark);
 }
 void display_case(std::string name,P p,float w,float h,float depth,std::uint16_t wood,std::uint16_t glass){
  const auto prefix="Detail reference "+name;
  plane(prefix+" open cabinet back",{p[0],p[1],p[2]-depth*.5F+.015F},w,h,wood);
  for(float side:{-1.F,1.F}){
   plane(prefix+" cabinet side",{p[0]+side*w*.5F,p[1],p[2]},depth,h,wood,side*90.F);
   for(float z:{p[2]-depth*.5F,p[2]+depth*.5F})box(prefix+" cabinet corner post",{p[0]+side*(w*.5F-.025F),p[1],z},{.05F,h,.05F},wood);
  }
  for(float y:{p[1]-h*.5F,p[1]+h*.5F}){
   auto& top=box(prefix+" cabinet closure",{p[0],y,p[2]},{w,.025F,depth},wood);commercial_reference_geometry::top_panel(top);
  }
  plane(prefix+" cabinet clear front",{p[0],p[1],p[2]+depth*.5F+.006F},w-.08F,h-.06F,glass);
 }
 void seal_ids(){for(std::size_t i=0;i<d.objects.size();++i)d.objects[i].id=std::uint32_t(i+1);}
};

inline void rebuild(AssetDocument& d,std::size_t slot){
 Builder b(d);
 const auto wood=b.material("Reference aged timber joinery",{.85F,.75F,.60F,1},"wooddeck_used");
 const auto lightwood=b.material("Reference sign natural timber",{.76F,.58F,.35F,1},"wooddeck_used");
 const auto cream=b.material("Reference protected ivory",{.91F,.87F,.75F,1});
 const auto dark=b.material("Reference protected graphite",{.12F,.15F,.15F,1});
 const auto green=b.material("Reference protected planting",{.20F,.36F,.15F,1});
 const auto red=b.material("Reference protected red enamel",{.65F,.10F,.065F,1});
 const auto blue=b.material("Reference protected indigo",{.035F,.09F,.19F,1});
 const auto metal=b.material("Reference satin service metal",{.36F,.40F,.39F,1});
 const auto glass=b.material("Reference clear glazing",{.70F,.80F,.84F,.10F});
 const auto pale=b.material("Reference protected white sign",{.96F,.95F,.89F,1});
 const auto graphic_name="commercial_low_"+std::to_string(slot)+"_signs_v1";
 const auto graphic=b.material("Commercial graphic: low commercial "+std::to_string(slot)+" signs v1",{1,1,1,1},graphic_name.c_str());
 d.materials[graphic].alpha_mode=AssetAlphaMode::Mask;d.materials[graphic].alpha_cutoff=.5F;
 if(slot==56||slot==59||slot==67||slot==93){const char* photo=slot==56?"commercial_mugi_bread_display_v01":slot==93?"commercial_chuka_food_samples_v01":"commercial_family_food_samples_v01";b.material("Commercial photograph: low commercial "+std::to_string(slot)+" food samples v1",{1,1,1,1},photo);}
 // Fixed slots supply generated outline colours across all eleven files.
 // Generator reads the document's base material count from the known table.
 d.provenance+="; Gemini Japanese commercial reference successor v1";
 d.mesh_path="models/daily_shops/reference_"+std::to_string(slot)+".obj";
 if(slot==8){
  b.paint(0,{1.F,.97F,.83F,1},"wooddeck_used");b.paint(1,{.39F,.53F,.49F,1},"roof_metal_faded_corrugated_01");
  for(unsigned i=0;i<d.materials.size();++i)if(d.materials[i].name=="Grocery restrained wall wear v4")b.paint(i,{1.F,.97F,.83F,1},"wooddeck_used");
  b.paint(2,{.045F,.15F,.08F,1});b.paint(3,{.05F,.16F,.09F,1});
  const auto gable=b.material("Reference corrugated grocery gable",{.66F,.77F,.73F,1},"roof_metal_faded_corrugated_01");
  b.assign("Grocery sealed triangular gable",gable);b.assign("Grocery Aoba four-to-one shop sign",lightwood);
  b.side_cladding(1.90F,-2.04F,1.52F,1.08F,wood);
  for(float z:{-1.95F,-.325F,1.47F})b.box("Reference grocery wall timber post",{-1.965F,1.55F,z},{.10F,2.84F,.10F},wood);
  for(float y:{.36F,.91F,2.22F,2.81F})b.box("Reference grocery side horizontal board",{-1.976F,y,-.25F},{.045F,.14F,3.52F},wood);
  b.box("Reference grocery dark noren valance",{-.25F,2.36F,2.48F},{3.48F,.22F,.025F},blue);
  b.board(1.78F,2.82F,.47F,.88F,wood,dark);
  for(auto& o:d.objects)if(o.name.starts_with("Grocery Aoba four-to-one shop sign"))o.dimensions[0]=2.50F;
  b.box("Reference grocery extra blue crate",{.98F,.26F,2.03F},{.54F,.28F,.48F},blue);
  for(float z:{-2.F,1.46F})b.box("Reference grocery side vertical battens",{-1.973F,1.52F,z},{.05F,2.80F,.07F},wood);
  b.box("Reference grocery metal panel",{-1.99F,1.58F,1.12F},{.08F,.36F,.22F},metal);
  b.box("Reference grocery green hanging banner",{1.84F,1.57F,2.39F},{.035F,1.37F,.025F},metal);
  b.plane("Reference grocery direct-produce banner",{1.68F,1.57F,2.405F},.28F,1.20F,green);
  for(float x:{.76F,.98F,1.20F}){auto& daikon=b.box("Grocery loose reference white daikon",{x,.57F,2.47F},{.105F,.40F,.105F},cream);daikon.kind=AssetObjectKind::Cylinder;daikon.segments=6;daikon.rotation_degrees[0]=38;b.box("Grocery loose reference daikon leaves",{x,.78F,2.34F},{.15F,.18F,.12F},green);}
 }else if(slot==9){
  b.paint(0,{.91F,.87F,.75F,1});b.paint(1,{.38F,.41F,.40F,1});b.paint(6,{.32F,.23F,.16F,1},"wooddeck_used");b.paint(8,{.43F,.24F,.22F,1});
  b.assign("Komorebi timber sign housing",lightwood);
  b.side_cladding(2.40F,-3.03F,3.03F,.93F,wood);
  for(float x:{-2.19F,-1.59F,-1.F,-.41F,.18F})b.box("Reference cafe front glazing timber bars",{x,1.55F,3.144F},{.035F,1.52F,.035F},wood);
  b.box("Reference cafe front glazing centre rail",{-1.F,1.55F,3.145F},{2.52F,.035F,.035F},wood);
  for(float z:{-.40F,.30F,1.F})b.box("Reference cafe side glazing timber bars",{-2.43F,1.75F,z},{.035F,1.35F,.035F},wood);
  b.box("Reference cafe side glazing centre rail",{-2.43F,1.75F,.465F},{.035F,.035F,2.05F},wood);
  for(float x:{-1.80F,-.80F}){b.box("Reference cafe green striped canopy",{x,2.355F,3.34F},{.40F,.015F,.60F},green);b.box("Reference cafe green canopy valance",{x,2.23F,3.64F},{.40F,.18F,.018F},green);}
  b.board(-.14F,3.76F,.43F,.74F,wood,dark);b.planter(-.79F,3.77F,.34F,lightwood,green);
  for(float x:{1.08F,1.59F})b.box("Reference cafe doorway split noren",{x,2.51F,3.43F},{.48F,.16F,.02F},wood);
  b.box("Detail reference cafe roof extraction riser",{.9F,3.46F,-2.30F},{.23F,.50F,.23F},metal);
  b.box("Detail reference cafe roof extraction cowl",{.9F,3.71F,-2.30F},{.39F,.09F,.35F},metal);
  for(int i=-6;i<=6;++i){const float x=float(i)*.35F;b.box("Reference cafe standing roof seam",{x,3.245F-std::abs(x)*.075F,0},{.023F,.028F,6.14F},metal);}
 }else if(slot==10){
  b.paint(0,{.86F,.79F,.63F,1});b.paint(1,{.47F,.49F,.47F,1},"roof_waterproof_japan_02");b.paint(3,{.40F,.37F,.28F,1});
  b.side_cladding(4,-3.8F,3.2F,1.04F,wood);
  b.remove("Koharu raised sign letter");
  b.box("Reference Koharu broad red green Japanese sign",{0,2.98F,3.745F},{7.10F,.56F,.045F},pale);
  for(float y:{2.73F,3.23F})b.box("Reference Koharu sign coloured border",{0,y,3.777F},{7.05F,.04F,.015F},y>3.F?green:red);
  b.box("Reference Koharu timber window waist",{-1.09F,.49F,3.29F},{5.52F,.65F,.11F},wood);
  b.box("Reference Koharu glazing meeting rail",{-1.09F,1.54F,3.24F},{5.55F,.055F,.07F},metal);
  for(float x:{-2.95F,-1.10F,.75F})b.box("Reference Koharu window separate sash",{x,1.54F,3.24F},{.055F,1.73F,.07F},metal);
  b.plane("Reference Koharu red tobacco panel",{.33F,2.16F,3.28F},.62F,.35F,red);
  b.box("Reference Koharu red letter box",{-4.40F,.73F,4.01F},{.50F,.74F,.38F},red);
  for(float x:{-1.70F,3.77F}){b.box("Reference Koharu banner grounded foot",{x,.17F,4.19F},{.43F,.12F,.35F},cream);b.box("Reference Koharu banner pole",{x,1.16F,4.19F},{.035F,2.03F,.035F},metal);b.plane("Reference Koharu red sales banner",{x,1.38F,4.20F},.39F,1.42F,red);}
 }else if(slot==56){
  b.paint(0,{.88F,.84F,.73F,1});b.paint(3,{.48F,.33F,.21F,1});b.paint(1,{.42F,.48F,.45F,1});b.paint(8,{.45F,.30F,.23F,1});
  b.side_cladding(2.7F,-3.4F,2.8F,1.03F,wood);
  b.assign("Bakery Mugi protected sign face",lightwood);
  for(float x:{-2.63F,2.63F})b.box("Reference bakery corner timber post",{x,1.56F,2.89F},{.14F,2.82F,.14F},wood);
  for(float x:{-1.93F,-.65F,.63F})b.box("Reference bakery display timber mullion",{x,1.47F,2.87F},{.045F,1.81F,.055F},wood);
  b.box("Reference bakery display timber rail",{-.65F,1.47F,2.88F},{3.76F,.045F,.055F},wood);
  b.box("Reference bakery window timber waist",{-.65F,.43F,2.90F},{3.78F,.54F,.085F},wood);
  for(float x:{1.47F,2.03F})b.box("Reference bakery doorway cream noren",{x,2.34F,3.28F},{.52F,.31F,.025F},cream);
  b.planter(-.27F,3.54F,.64F,lightwood,green);b.planter(.30F,3.53F,.28F,cream,green);b.board(-2.23F,3.65F,.47F,.80F,wood,dark);
  b.box("Reference bakery red mail box",{-2.65F,1.01F,3.06F},{.38F,.38F,.25F},red);
  std::erase_if(d.objects,[](const auto& o){return o.name.starts_with("Bread display ")||o.name=="Detail small baked oval loaf";});
  b.display_case("Mugi bread",{-.65F,.98F,1.75F},3.15F,1.62F,.65F,wood,glass);
  for(float y:{.42F,.80F,1.18F})b.box("Detail reference bakery visible bread shelf",{-.65F,y,1.75F},{3.07F,.025F,.61F},lightwood);
  b.side_window(2.7F,2.8F,-3.4F,3.0F,1.83F,3.2F,1.20F,0,glass,wood);
  for(float z:{-1.9F,-.70F}){b.box("Reference bakery wall ventilation hood",{-2.84F,2.62F,z},{.22F,.29F,.37F},metal);b.plane("Detail reference bakery ventilation mouth",{-2.96F,2.55F,z},.30F,.14F,dark,-90);}
  for(float z:{-1.90F,-.70F,.50F})b.box("Reference bakery side timber framing",{-2.76F,1.98F,z},{.06F,1.60F,.07F},wood);
 }else if(slot==59){
  b.paint(0,{.83F,.78F,.64F,1});b.paint(1,{.14F,.15F,.14F,1},"roof_waterproof_japan_02");
  b.assign("Hoshino family restaurant sign",lightwood);b.assign("Restaurant roadside sign housing",cream);
  const auto brick=b.material("Reference restaurant brick dado",{.60F,.34F,.24F,1},"wall_brick_narrow_warm_03");
  b.side_cladding(7,-7,3,.78F,brick);
  b.box("Reference restaurant front brick dado",{-1.05F,.50F,3.115F},{11.58F,.72F,.075F},brick);
  for(float x:{-6.70F,-2.9F,.90F,3.75F})b.box("Reference restaurant timber window post",{x,1.58F,3.15F},{.10F,2.50F,.09F},wood);
  b.box("Reference restaurant continuous glazing rail",{-.90F,2.16F,3.15F},{11.55F,.065F,.08F},wood);
  b.assign("Restaurant sheltered entry roof",metal);
  b.assign("Restaurant entry portico column",metal);
  b.display_case("Hoshino food",{3.34F,.94F,3.82F},1.26F,1.62F,.54F,wood,glass);
  for(float y:{.46F,.88F,1.30F})b.box("Detail reference restaurant food sample shelf",{3.34F,y,3.82F},{1.15F,.035F,.48F},cream);
  b.board(2.35F,4.06F,.52F,.98F,wood,dark);
  b.box("Reference restaurant drinks vending machine",{7.58F,1.06F,8.22F},{.94F,1.84F,.68F},cream);
  b.plane("Reference restaurant vending product window",{7.58F,1.28F,8.57F},.75F,1.04F,blue);
  for(float y:{.99F,1.28F,1.57F}){b.box("Detail reference vending bottle row",{7.30F,y,8.59F},{.11F,.16F,.018F},green);b.repeat(5,{.14F,0,0});}
  for(float x:{2.9F,6.82F})b.planter(x,3.88F,.43F,lightwood,green);
  b.box("Reference restaurant yellow entry guidance",{5.50F,.153F,6.05F},{.30F,.025F,3.9F},lightwood);
  b.box("Reference restaurant yellow pavement guidance",{1.95F,.153F,8.13F},{7.4F,.025F,.30F},lightwood);
 }else if(slot==66){
  b.paint(0,{.89F,.88F,.80F,1},"wall_sprayed_plaster_smallshop_02");b.paint(1,{.28F,.33F,.35F,1});b.paint(3,{.35F,.38F,.37F,1});b.paint(8,{.17F,.46F,.36F,1});
  b.paint(0,{1.F,1.F,.94F,1},"");
  b.assign("Hikari pharmacy protected sign",pale);
  b.remove("Drugstore raised service roof");b.remove("Drugstore lower front canopy roof");
  b.box("Drugstore raised service roof",{0,3.73F,-.50F},{8.20F,.14F,7.65F},1);b.parapet(4.05F,-4.23F,3.23F,3.80F,.27F,metal);
  b.assign("Drugstore green sign cornice",pale);
  for(auto& o:d.objects){
   if(o.name=="Drugstore green sign cornice"){o.position[1]=3.33F;o.dimensions[1]=.90F;}
   if(o.name=="Hikari pharmacy protected sign"){o.position[1]=3.35F;o.dimensions[0]=5.80F;o.dimensions[1]=.71F;}
   if(o.name.starts_with("Pharmacy cross")){o.position[0]=3.12F;o.position[1]=3.35F;o.face_materials.fill(8);}
   if(o.name.starts_with("Entrance") && (o.name.find("leaf")!=std::string::npos||o.name.find("stile")!=std::string::npos))o.position[2]-=.40F;
  }
  for(float x:{1.91F,3.44F})b.box("Reference pharmacy recessed timber entrance return",{x,1.38F,2.95F},{.25F,2.42F,.48F},wood);
  b.box("Reference pharmacy white upper fascia",{0,3.48F,3.11F},{7.40F,.47F,.16F},0);
  b.box("Reference pharmacy recessed entry transom",{2.65F,2.48F,2.79F},{1.28F,.07F,.08F},metal);
  b.remove("Drugstore paper goods pallet");std::erase_if(d.objects,[](const auto& o){return o.name.starts_with("Detail drugstore wrapped paper goods");});
  for(float y:{.55F,1.25F,1.95F,2.65F,3.36F})b.box("Reference pharmacy side siding joint",{-4.095F,y,-.5F},{.014F,.018F,7.10F},metal);
  b.box("Reference pharmacy opaque green lower glazing",{-1.10F,.90F,3.20F},{5.5F,.68F,.025F},8);
  b.box("Reference pharmacy white lower glazing legend",{-1.10F,1.22F,3.218F},{5.5F,.33F,.015F},pale);
  b.box("Reference pharmacy upper transom rail",{-1.10F,2.11F,3.20F},{5.5F,.055F,.07F},metal);
  for(float x:{-2.93F,-1.10F,.73F})b.box("Reference pharmacy separate display sash",{x,1.45F,3.20F},{.055F,1.76F,.07F},metal);
  for(float x:{-2.65F,-1.60F,-.55F})b.plane("Reference pharmacy window health poster",{x,1.78F,3.25F},.65F,.56F,x< -2?lightwood:x< -1?blue:green);
  b.box("Reference pharmacy covered entry mat",{2.65F,.16F,3.85F},{1.55F,.035F,.65F},wood);
  b.box("Reference pharmacy prescription sign plinth",{-4.20F,.19F,4.16F},{.53F,.15F,.48F},metal);
  b.box("Reference pharmacy prescription sign board",{-4.20F,.88F,4.16F},{.43F,1.22F,.16F},pale);
  for(float z:{-2.60F,-1.6F})b.cowl(-1.8F,3.80F,z,metal,dark);
  b.condenser(-3.70F,.65F,3.91F,cream,dark,metal);
  b.box("Reference pharmacy front rainwater pipe",{-4.15F,1.98F,3.08F},{.065F,3.60F,.065F},metal);
  b.umbrella(3.68F,3.82F,metal,dark);
 }else if(slot==67){
  b.paint(0,{.76F,.72F,.61F,1});b.paint(1,{.61F,.63F,.61F,1});
  for(float x:{-5.5F,-.70F,4.1F})b.condenser(x,3.61F,2.07F,cream,dark,metal);
  for(float center:{-4.8F,0.F,4.8F}){
   for(float x:{center-.68F,center+.68F})b.box("Reference row residential curtain",{x,4.72F,1.855F},{.39F,1.34F,.012F},cream);
   b.box("Reference row upper meeting sash",{center,4.73F,1.90F},{.035F,1.44F,.045F},metal);
  }
  b.box("Reference row drinks vending machine",{2.34F,1.11F,3.90F},{.81F,1.96F,.68F},red);
  b.plane("Reference row vending goods window",{2.34F,1.30F,4.25F},.66F,1.10F,blue);
  b.box("Reference row small red capsule machine",{2.85F,.79F,4.55F},{.38F,1.32F,.40F},red);
  b.plane("Reference row diner dark noren",{1.16F,2.28F,3.68F},1.18F,.40F,blue);
  for(float x:{3.55F,4.85F,6.15F}){
   b.box("Reference row produce crate",{x,.40F,3.93F},{1.05F,.54F,.62F},lightwood);
   auto& stock=b.box("Detail reference row produce",{x-.32F,.73F,3.93F},{.20F,.18F,.22F},green);stock.kind=AssetObjectKind::Sphere;stock.segments=6;b.repeat(4,{.22F,0,0});
  }
  b.display_case("Minato row food",{-1.73F,.94F,3.91F},.97F,1.62F,.53F,wood,glass);
  b.board(-.75F,4.02F,.44F,.85F,wood,dark);
  for(float x:{-6.3F,-5.3F,-4.3F})for(float y:{.89F,1.38F,1.87F})b.plane("Reference row realtor listing",{x,y,3.38F},.71F,.39F,pale);
 }else if(slot==82){
  b.paint(1,{.14F,.31F,.32F,1});
  for(auto& m:d.materials)if(m.name=="Dark weathered roof"){m.base_color={.20F,.23F,.24F,1};m.texture="roof_metal_folded_smallshop_02";}
  b.assign("Site broad faded cyan sign fascia",blue);
  b.box("Reference teal cafe timber sign frame",{-.50F,2.84F,3.25F},{5.70F,.70F,.10F},wood);
  b.box("Reference teal cafe indigo sign face",{-.50F,2.84F,3.31F},{5.53F,.54F,.025F},blue);
  for(float x:{-3.07F,-2.59F,-2.11F,-1.63F,-1.15F})b.box("Reference teal wooden display lattice",{x,1.35F,2.925F},{.04F,2.14F,.04F},wood);
  for(float y:{.46F,.95F,1.44F,1.93F})b.box("Reference teal wooden display meeting rail",{-2.09F,y,2.93F},{2.14F,.045F,.045F},wood);
  b.box("Reference teal timber display dado",{-2.09F,.48F,2.92F},{2.22F,.66F,.075F},wood);
  for(float x:{-3.4F,-.88F,1.52F})b.box("Reference teal storefront timber post",{x,1.38F,2.98F},{.12F,2.48F,.12F},wood);
  b.plane("Reference teal split cafe noren",{.47F,2.21F,3.04F},1.18F,.35F,green);
  b.board(-1.02F,3.43F,.42F,.84F,wood,dark);b.planter(-2.40F,3.51F,.53F,lightwood,green);
  for(float y:{3.23F,6.23F}){
   b.box("Reference teal side balcony slab",{-3.78F,y,-.85F},{.55F,.13F,5.40F},metal);
   for(float z:{-3.55F,1.85F})b.box("Reference teal side balcony end",{-3.80F,y+.55F,z},{.50F,1.0F,.055F},dark);
   b.box("Reference teal side balcony upper rail",{-4.06F,y+1.03F,-.85F},{.045F,.055F,5.40F},dark);
   b.box("Reference teal side balcony baluster",{-4.06F,y+.55F,-3.48F},{.03F,.94F,.03F},dark);b.repeat(24,{0,0,.23F});
  }
  for(unsigned step=0;step<14;++step)b.box("Reference teal external stair tread",{-3.90F,.22F+float(step)*.215F,-1.03F-float(step)*.22F},{.56F,.20F,.25F},metal);
  b.box("Reference teal external stair landing",{-3.90F,3.17F,-3.90F},{.56F,.12F,.44F},metal);
  auto& handrail=b.box("Reference teal external stair handrail",{-4.22F,2.58F,-2.46F},{.035F,4.15F,.035F},dark);handrail.rotation_degrees[0]=-43.64F;
  for(unsigned step:{0U,6U,13U})b.box("Reference teal external stair railing post",{-4.22F,.67F+float(step)*.215F,-1.03F-float(step)*.22F},{.035F,1.F,.035F},dark);
  for(auto& o:d.objects)if(o.name.starts_with("Domestic storm shutter rib"))o.face_materials.fill(wood);
 }else if(slot==91){
  b.paint(0,{.80F,.74F,.61F,1},"wall_sprayed_plaster_smallshop_02");b.paint(1,{.25F,.28F,.29F,1});b.paint(8,{.38F,.28F,.20F,1});
  b.assign("Nakamura barber sign",pale);
  b.side_cladding(2.4F,-3.2F,2.6F,.96F,wood);
  for(float x:{-2.32F,0.F,2.32F})b.box("Reference barber residence framing",{x,4.35F,1.975F},{.08F,2.52F,.065F},metal);
  for(float y:{3.15F,5.43F})b.box("Reference barber residence horizontal framing",{0,y,1.976F},{4.74F,.08F,.06F},metal);
  auto& roof=b.box("Reference barber deep folded canopy",{0,3.01F,2.50F},{5.02F,.09F,1.34F},metal);roof.rotation_degrees[0]=10;
  b.box("Reference barber timber display waist",{-.48F,.48F,2.70F},{2.92F,.66F,.09F},wood);
  b.box("Reference barber shop glazing horizontal bar",{-.48F,1.44F,2.70F},{2.90F,.045F,.055F},wood);
  b.box("Reference barber shop glazing central stile",{-.48F,1.44F,2.70F},{.045F,1.80F,.055F},wood);
  for(float x:{-1.1F,1.1F}){auto& hood=b.box("Reference barber upper window hood",{x,5.24F,2.14F},{1.75F,.06F,.46F},wood);hood.rotation_degrees[0]=8;}
  b.planter(-1.80F,3.22F,.56F,lightwood,green);b.planter(2.50F,3.13F,.33F,lightwood,green);
  b.box("Reference barber mail box",{2.16F,1.20F,2.78F},{.31F,.27F,.21F},red);
  b.box("Detail reference barber rooftop condenser",{1.35F,5.96F,-1.85F},{.66F,.45F,.42F},cream);
  b.box("Detail reference barber television antenna mast",{-1.40F,6.24F,-2.2F},{.025F,1.05F,.025F},metal);
  b.box("Detail reference barber television aerial",{-1.40F,6.66F,-2.2F},{.83F,.018F,.018F},metal);
 }else if(slot==92){
  b.paint(0,{.86F,.83F,.72F,1});b.paint(1,{.30F,.37F,.40F,1});b.paint(8,{.10F,.31F,.45F,1});
  b.paint(0,{1.F,.98F,.91F,1},"");b.parapet(2.32F,-3.05F,2.65F,3.38F,.25F,metal);
  b.remove("Protected raised business lettering");b.assign("Cleaner supported blue sign band",pale);
  b.box("Reference cleaner blue sign underline",{0,2.61F,2.907F},{4.48F,.14F,.025F},blue);
  b.side_window(2.25F,2.5F,-2.9F,3.2F,1.52F,3.1F,1.66F,0,glass,metal);
  for(float y:{.31F,.68F,2.47F,2.90F})b.box("Reference cleaner siding seam",{-2.345F,y,-.2F},{.015F,.016F,5.30F},metal);
  for(float x:{-1.95F,-.5F,.78F})b.box("Reference cleaner frontage separate sash",{x,1.45F,2.60F},{.045F,1.86F,.06F},metal);
  b.box("Reference cleaner frontage rail",{-.60F,1.34F,2.60F},{2.90F,.045F,.06F},metal);
  b.planter(-2.34F,3.12F,.47F,lightwood,green);
  b.box("Reference cleaner banner footing",{2.49F,.20F,3.20F},{.46F,.16F,.37F},cream);
  b.box("Reference cleaner banner pole",{2.49F,1.25F,3.20F},{.035F,2.20F,.035F},metal);
  b.plane("Reference cleaner blue Japanese banner",{2.49F,1.49F,3.22F},.42F,1.45F,blue);
  b.cowl(-.85F,3.38F,-1.85F,metal,dark);
  auto& seam=b.box("Reference cleaner folded roof seam",{-2.15F,3.39F,-.20F},{.018F,.01F,5.65F},metal);seam.kind=AssetObjectKind::Plane;b.repeat(11,{.43F,0,0});
  b.box("Reference cleaner front rainwater downpipe",{-2.39F,1.77F,2.45F},{.06F,3.20F,.06F},metal);
  b.box("Reference cleaner wall ventilator",{-2.35F,2.65F,-2.10F},{.19F,.28F,.30F},metal);
  b.frame({1.35F,1.285F,2.535F},1.21F,2.27F,metal);b.umbrella(2.12F,3.03F,metal,dark);
  for(float x:{-.45F,.22F}){b.plane("Reference cleaner glass service notice",{x,1.69F,2.66F},.43F,.48F,pale);for(float y:{1.55F,1.66F,1.77F})b.plane("Detail reference cleaner notice ink",{x,y,2.675F},.29F,.022F,blue);}
 }else if(slot==93){
  b.paint(0,{.85F,.79F,.64F,1},"wall_sprayed_plaster_smallshop_02");b.paint(8,{.65F,.11F,.07F,1});b.paint(1,{.27F,.30F,.31F,1});
  b.remove("Protected raised business lettering");b.remove("Chinese diner original kanji sign stroke");
  b.box("Reference diner roof raised standing seam",{-2.65F,3.545F,-.30F},{.025F,.035F,6.80F},metal);b.repeat(19,{.295F,0,0});
  const auto brick=b.material("Reference diner warm brick dado",{.54F,.25F,.14F,1},"wall_brick_narrow_warm_03");
  b.side_window(2.7F,2.9F,-3.5F,3.25F,1.54F,3.35F,1.55F,0,glass,wood);
  b.side_cladding(2.7F,-3.5F,2.9F,.64F,brick);
  b.box("Reference diner front brick waist",{-.65F,.46F,2.99F},{3.78F,.62F,.08F},brick);
  for(float x:{1.18F,1.56F,1.94F,2.32F})b.box("Reference diner entrance timber lattice [retail:closed]",{x,1.31F,2.98F},{.035F,2.1F,.035F},wood);
  for(float y:{.46F,.98F,1.5F,2.02F})b.box("Reference diner entrance cross rail [retail:closed]",{1.75F,y,2.99F},{1.18F,.035F,.035F},wood);
  b.display_case("Chuka Minato food",{-1.86F,.94F,3.49F},.86F,1.62F,.48F,wood,glass);
  for(float y:{.46F,.88F,1.30F})b.box("Detail reference diner food model shelf",{-1.86F,y,3.50F},{.74F,.035F,.43F},cream);
  auto& lantern=b.box("Reference diner red paper lantern",{-2.47F,2.04F,3.34F},{.33F,.54F,.33F},red);lantern.kind=AssetObjectKind::Cylinder;lantern.segments=12;
  for(float y:{1.75F,2.33F})b.box("Reference diner lantern dark cap",{-2.47F,y,3.34F},{.27F,.055F,.27F},dark);
  b.board(-2.72F,3.97F,.33F,.68F,metal,red);
 }
 // Actual business registration plaques preserve the existing fictional
 // identity used by inspection titles after replacing the main typeset face.
 for(std::size_t i=0;i<d.materials.size();++i){const auto& t=d.materials[i].texture;
  const bool plaque=(slot==8&&t=="sign_grocery_aoba")||(slot==9&&t=="sign_cafe_komorebi")||(slot==56&&t=="sign_bakery_mugi")||(slot==59&&t=="sign_family_hoshino")||(slot==66&&t=="sign_pharmacy_hikari")||(slot==91&&t=="sign_barber_nakamura");
  if(plaque){const float back=slot==8?-2.05F:slot==9?-3.03F:slot==56?-3.4F:slot==59?-7.F:slot==66?-4.1F:-3.2F;b.plane("Detail reference business registration plaque",{0,2.45F,back+.105F},.34F,.085F,std::uint16_t(i));break;}
 }
 // Trim bears against the already-authored wall/glazing. Keep the visible face
 // and preserve every position, spacing and colour, dropping hidden backs.
 for(auto& o:d.objects){
  if(!o.name.starts_with("Reference ") && !o.name.starts_with("Detail reference"))continue;
  const auto& n=o.name;
  const bool free=n.find("post")!=std::string::npos||n.find("leg")!=std::string::npos||n.find("balcony")!=std::string::npos||n.find("pole")!=std::string::npos||n.find("pipe")!=std::string::npos||n.find("curb")!=std::string::npos||n.find("hood")!=std::string::npos||n.find("cowl")!=std::string::npos;
  if(free)continue;
  const bool roofline=n.find("roof seam")!=std::string::npos||n.find("standing seam")!=std::string::npos;
  if(o.dimensions[1]<=.05F && o.rotation_degrees==P{} && ((o.dimensions[0]>.15F && o.dimensions[2]>.15F)||roofline)){commercial_reference_geometry::top_panel(o);continue;}
  if(n.find("side")!=std::string::npos && o.dimensions[0]<=.12F)commercial_reference_geometry::shallow_panel(o,o.position[0]<0?2U:3U);
  else if(o.dimensions[2]<=.16F && o.dimensions[1]>.001F)commercial_reference_geometry::shallow_panel(o);
  else if(o.dimensions[0]<=.12F && o.dimensions[2]>.25F)commercial_reference_geometry::shallow_panel(o,o.position[0]<0?2U:3U);
 }
 b.seal_ids();
}
} // namespace metroplex::assets::low_commercial_refinement
