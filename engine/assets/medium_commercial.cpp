#include "engine/assets/medium_commercial.h"
#include <cmath>
#include <stdexcept>
namespace metroplex::assets::medium_commercial {
namespace {
using P=std::array<float,3>;
struct Builder {
 AssetDocument d; int slot; bool far;
 enum : unsigned {Wall,Accent,Roof,Stone,Frame,Glass,Dark,White,Wood,Metal,Lamp,Sign,Clinic,Lit,Dim};
 Builder(int s,bool f):slot(s),far(f){
  d.id=id(std::size_t(s));d.name=s==49?"Sakura Shotengai Residences":"Sakura Clinic Mall";
  d.provenance="Metroplex medium commercial v2; metre-authored Japanese commercial site; upper housing and medicine are visual only";
  const auto size=footprints[std::size_t(std::find(indices.begin(),indices.end(),std::size_t(s))-indices.begin())];
  d.growable={true,GrowableBuildingUse::Commercial,GrowableBuildingDensity::Medium,2,float(size[0]),float(size[1]),float(size[0]),1,1,"japan"};
  d.materials={
   {"Architectural tile finish","wall_microtile_warm_02",.02F,.86F,0,s==49?std::array<float,4>{.71F,.65F,.52F,1}:std::array<float,4>{.88F,.89F,.84F,1},1.4F},
   {"Architectural accent","",.05F,.72F,0,s==49?std::array<float,4>{.30F,.36F,.29F,1}:std::array<float,4>{.29F,.44F,.46F,1},1},
   {"Protected waterproof roof","roof_waterproof_japan_02",.03F,.92F,0,{.37F,.39F,.37F,1},2},
   {"Protected grounded concrete","concrete001",.02F,.9F,0,{.64F,.63F,.59F,1},2},
   {"Protected sash bronze aluminum","",.28F,.48F,0,{.25F,.28F,.27F,1},1},
   {"Protected clear shop glazing","",.24F,.18F,0,{.70F,.80F,.84F,.10F},1},
   {"Protected deep window reveal","",.01F,.95F,0,{.10F,.13F,.14F,1},1},
   {"Protected equipment enamel","",.06F,.7F,0,{.87F,.87F,.79F,1},1},
   {"Protected interior timber","cafe_refine_walnut_v01",.02F,.75F,0,{.69F,.53F,.34F,1},1},
   {"Protected service metal","",.3F,.45F,0,{.53F,.57F,.57F,1},1},
   {"Metropolitan continuous emission entrance luminaire","",.02F,.6F,.45F,{1,.86F,.64F,1},1},
   {"Protected fictional shop sign",s==49?"sign_shop":"sign_pharmacy_hikari",.02F,.7F,0,{1,1,1,1},1},
   {"Protected fictional clinic directory","sign_clinic_sakura",.02F,.7F,0,{1,1,1,1},1},
   {"Metropolitan continuous emission occupied upper pane","",.06F,.6F,.16F,{.58F,.53F,.37F,1},1},
   {"Protected unlit upper room proxy","",.08F,.5F,0,{.22F,.29F,.30F,1},1}};
  d.materials[Sign].name="Metropolitan continuous emission protected fictional sign";d.materials[Sign].emission=.08F;
  if(s==11 || s==39 || s==73){
   d.name=s==11?"Aoba Seminar and Offices":s==39?"Kohaku Showa Tenants":"Yoimachi Dining Tower";
   d.materials[Wall].base_color=s==11?std::array<float,4>{.68F,.70F,.68F,1}:s==39?std::array<float,4>{.48F,.36F,.27F,1}:std::array<float,4>{.32F,.33F,.34F,1};
   d.materials[Accent].base_color=s==11?std::array<float,4>{.20F,.32F,.38F,1}:s==39?std::array<float,4>{.30F,.26F,.20F,1}:std::array<float,4>{.42F,.10F,.07F,1};
   d.materials[Sign].texture="";d.materials[Sign].base_color=s==73?std::array<float,4>{.40F,.055F,.035F,1}:std::array<float,4>{.12F,.24F,.25F,1};d.materials[Sign].emission=s==73?.28F:s==11?.12F:.04F;
   if(s==39){d.materials[Wall].texture="wall_small_tile_japan_02";d.materials[Wall].texture_scale_m=2.F;}
  }

  if(broad_site(s)){
   d.materials[Glass].name="Architectural clear glazing";
   d.name=s==53?"Minori Community Supermarket":s==58?"Mitsuba Department Store":"Minato Station Plaza";
   d.materials[Wall].texture=s==58?"wall_tile_beige_01":"wall_sprayed_mortar_japan_02";
   d.materials[Wall].base_color=s==53?std::array<float,4>{.76F,.78F,.65F,1}:s==58?std::array<float,4>{.68F,.60F,.47F,1}:std::array<float,4>{.69F,.75F,.76F,1};
   d.materials[Accent].base_color=s==53?std::array<float,4>{.16F,.32F,.20F,1}:s==58?std::array<float,4>{.38F,.22F,.18F,1}:std::array<float,4>{.17F,.34F,.42F,1};
   d.materials[Sign].texture="";d.materials[Sign].base_color=d.materials[Accent].base_color;d.materials[Sign].emission=.12F;
  }

  if(final_site(s)){
   d.name=s==68?"Aoba Electronics and Furniture":s==41?"Minatoji Business Hotel":"Tsukiakari Amusement Hall";
   d.materials[Glass].name="Architectural clear glazing";
   d.materials[Wall].texture=s==41?"wall_small_tile_japan_02":"wall_sprayed_mortar_japan_02";
   d.materials[Wall].base_color=s==75?std::array<float,4>{.19F,.20F,.25F,1}:s==41?std::array<float,4>{.58F,.45F,.34F,1}:std::array<float,4>{.79F,.80F,.76F,1};
   d.materials[Accent].base_color=s==75?std::array<float,4>{.47F,.09F,.28F,1}:s==41?std::array<float,4>{.22F,.26F,.23F,1}:std::array<float,4>{.08F,.25F,.43F,1};
   d.materials[Sign].texture="";d.materials[Sign].base_color=d.materials[Accent].base_color;d.materials[Sign].emission=s==75?.24F:.16F;
  }

 }
 AssetObject& box(std::string n,P p,P z,unsigned m){AssetObject o;o.id=std::uint32_t(d.objects.size()+1);o.name=std::move(n);o.position=p;o.dimensions=z;o.face_materials.fill(std::uint16_t(m));d.objects.push_back(std::move(o));return d.objects.back();}
 void repeat(unsigned n,P spacing){d.objects.back().array_count[0]=n;d.objects.back().array_spacing=spacing;}
 void pane(std::string n,P p,float w,float h,unsigned m){auto&o=box(std::move(n),p,{w,.01F,h},m);o.kind=AssetObjectKind::Plane;o.rotation_degrees[0]=90;}
 void frame(float x,float y,float z,float w,float h){
  box("Recessed opening jamb",{x-w/2-.035F,y,z},{.07F,h+.14F,.20F},Frame);repeat(2,{w+.07F,0,0});
  box("Recessed opening sill head",{x,y-h/2-.035F,z},{w,.07F,.24F},Frame);d.objects.back().array_count={1,2,1};d.objects.back().array_spacing={0,h+.07F,0};
 }
 void sign(std::string name,float x,float y,float z,float w,float h,unsigned mat){
  box(name+" supported housing",{x,y,z},{w+.16F,h+.16F,.20F},Frame);
  auto&o=box(name+" protected face",{x,y,z+.106F},{w,h,.012F},White);o.face_materials[0]=std::uint16_t(mat);
 }
 void rotate_from(std::size_t first,int q,float x,float z){for(auto i=first;i<d.objects.size();++i){auto&o=d.objects[i];for(int k=0;k<q;++k){float v=o.position[0];o.position[0]=o.position[2];o.position[2]=-v;o.rotation_degrees[1]+=90;float sp=o.array_spacing[0];o.array_spacing[0]=o.array_spacing[2];o.array_spacing[2]=-sp;std::swap(o.array_count[0],o.array_count[2]);}o.position[0]+=x;o.position[2]+=z;}}
 // Opaque proxy sits 0.22m inside a real aperture; no full floor interiors.
 void elevation(float width,float y,float floorHeight,int count,int floor,bool balcony=false,bool escape=false){
  float pitch=width/float(count),ww=pitch-.65F,low=balcony||escape?.18F:.85F,hh=floorHeight-low-.40F;
  box("Upper sill wall band",{0,y+low/2,0},{width,low,.22F},Wall);
  box("Upper lintel wall band",{0,y+floorHeight-.20F,0},{width,.40F,.22F},Wall);
  for(int i=0;i<=count;++i){float x=-width/2+float(i)*pitch;float pw=i==0||i==count?.325F:.65F;x+=i==0?.1625F:i==count?-.1625F:0;
   box("Upper aperture bearing pier",{x,y+low+hh/2,0},{pw,hh,.22F},Wall);}
  for(int i=0;i<count;++i){float x=-width/2+(float(i)+.5F)*pitch;
   frame(x,y+low+hh/2,.02F,ww-.14F,hh-.14F);
   const bool lit=(i+floor+(slot==49?1:0))%(slot==49?3:2)==0;
   box(slot==50?"Upper clinic recessed room proxy [retail:task]":slot==49?"Upper residential independent room proxy":slot==73?(floor%2?"Upper dining room proxy [retail:task] [hours:late]":"Upper dining room proxy [retail:task] [hours:extended]"):slot==11?"Upper seminar room proxy [retail:task] [hours:extended]":"Upper older office room proxy [retail:task] [hours:day]",{x,y+low+hh/2,-.22F},{ww-.14F,hh-.14F,.035F},lit?Lit:Dim);
   box("Detail recessed sliding stile",{x,y+low+hh/2,-.04F},{.035F,hh-.14F,.09F},Frame);
   if(balcony)box("Detail interior curtain return",{x-ww*.35F,y+low+hh/2,-.15F},{.19F,hh-.14F,.025F},White);
  }
 }
 void ground(){
  const auto r=layout(slot);float h=r.eave,partition=slot==49?2.8F:3.4F,lobby=slot==49?4.F:5.3F;
  box("Site continuous supported pavement",{0,.06F,0},{d.growable.footprint_width,.12F,d.growable.footprint_depth},Stone);
  box("Interior flush ground floor",{0,.135F,0},{2*r.half,.03F,r.front-r.back},Stone);
  for(float s:{-1.F,1.F})box("Ground side bearing wall",{s*(r.half-.11F),(h+.15F)/2,0},{.22F,h-.15F,r.front-r.back},Wall);
  box("Ground rear service wall",{0,(h+.15F)/2,r.back},{2*r.half,h-.15F,.22F},Wall);
  box("Ground lobby party wall",{partition,(h+.15F)/2,0},{.20F,h-.15F,r.front-r.back},Stone);
  box("Ground supported upper floor",{0,h,0},{2*r.half,.20F,r.front-r.back},Stone);
  box("Ground continuous storefront header",{0,(h+2.5F)/2,r.front},{2*r.half,h-2.5F,.22F},Wall);
  float left=-r.half+.22F,right=r.entry-.70F,mid=(left+right)/2,w=right-left;
  box("Shop low display sill",{mid,.34F,r.front},{w,.38F,.22F},Wall);
  frame(mid,1.49F,r.front,w-.14F,1.78F);pane("Shop display glazing",{mid,1.49F,r.front-.03F},w-.14F,1.78F,Glass);
  for(auto v:std::array<std::array<float,2>,2>{{{r.entry+.70F,lobby-.74F},{lobby+.74F,r.half}}})if(v[1]>v[0])box("Entrance structural pier",{(v[0]+v[1])/2,1.325F,r.front},{v[1]-v[0],2.35F,.22F},Wall);
  frame(r.entry,1.325F,r.front,1.24F,2.35F);
  pane("Shop sliding leaf parked [retail:trading]",{r.entry-1.30F,1.325F,r.front-.12F},1.22F,2.33F,Glass);
  pane("Shop sliding leaf closed [retail:closed]",{r.entry,1.325F,r.front+.01F},1.22F,2.33F,Glass);
  box("Shop closed meeting stile [retail:closed]",{r.entry,1.325F,r.front+.04F},{.04F,2.33F,.05F},Frame);
  frame(lobby,1.325F,r.front,1.35F,2.35F);
  pane("Independent common entrance glazing",{lobby,1.325F,r.front-.05F},1.33F,2.33F,Glass);
  box("Common lobby elevator bank",{lobby,1.30F,-2.6F},{1.42F,2.30F,.22F},Metal);
  box("Common lobby entrance canopy",{lobby,2.68F,r.front+.65F},{2.F,.14F,1.45F},Accent);
  box("Common entrance security light",{lobby,2.59F,r.front+.60F},{.45F,.035F,.20F},Lamp);
  box("Shop deep supported fabric canopy",{mid,2.55F,r.front+.55F},{w+.2F,.13F,1.25F},Accent);
  for(float x:{left+.2F,right-.2F})box("Canopy steel bearing bracket",{x,2.40F,r.front+.25F},{.06F,.25F,.70F},Metal);
  sign("Ground fictional store",mid,h-.34F,r.front+.18F,std::min(w,5.8F),.70F,Sign);
  box("Store afterhours opaque blind [retail:closed]",{mid,1.48F,r.front-.18F},{w-.16F,1.78F,.025F},White);
  for(float x:{r.entry,lobby})box("Flush public approach",{x,.135F,(r.front+d.growable.footprint_depth/2)/2},{1.5F,.03F,d.growable.footprint_depth/2-r.front},Stone);
  box("Interior retail counter",{r.entry-1.35F,.66F,-1.7F},{1.4F,1.02F,.80F},White);
  box("Interior retail counter top",{r.entry-1.35F,1.20F,-1.7F},{1.5F,.06F,.90F},Wood);
  for(float x:{-3.6F,-1.4F}){
   box("Interior merchandise backing",{x,1.15F,-3.5F},{1.6F,2.F,.12F},White);
   for(float y:{.50F,1.05F,1.60F}){box("Interior supported merchandise shelf",{x,y,-3.25F},{1.6F,.045F,.6F},Wood);
    box("Detail boxed merchandise",{x-.55F,y+.14F,-3.25F},{.26F,.23F,.23F},Accent);repeat(4,{.36F,0,0});}}
  box("Shop canopy sales luminaire [retail:sales]",{-.4F,2.46F,r.front+.60F},{2.F,.025F,.14F},Lamp);
  box("Shop bounded ceiling light [retail:task]",{-.4F,h-.16F,-.5F},{.22F,.035F,2.8F},Lamp);
  box("Rear staff door",{r.half-1.1F,1.23F,r.back-.13F},{.92F,2.16F,.04F},Frame);
  box("Detail staff door pull",{r.half-.8F,1.18F,r.back-.17F},{.035F,.28F,.045F},Metal);
  // Bicycles sit in the left frontage, clear of both authored entrances.
  for(int i=0;i<3;++i){float x=-r.half+.65F+float(i)*.62F,z=r.front+1.4F;
   box("Detail cycle rack anchored base",{x,.19F,z},{.10F,.14F,1.45F},Metal);
   for(float dz:{-.48F,.48F}){auto&o=box("Detail parked bicycle wheel",{x,.47F,z+dz},{.58F,.055F,.58F},Dark);o.kind=AssetObjectKind::Cylinder;o.rotation_degrees[2]=90;o.segments=12;}
   auto&o=box("Detail bicycle diagonal frame",{x,.64F,z},{.045F,.65F,.045F},Accent);o.rotation_degrees[0]=45;
   box("Detail bicycle saddle",{x,.90F,z-.10F},{.20F,.07F,.27F},Dark);
   box("Detail bicycle handlebar",{x,1.08F,z+.42F},{.44F,.035F,.035F},Metal);
  }
 }
 void roof(float top,float front){auto r=layout(slot);float cz=(front+r.back)/2,depth=front-r.back;
  box("Roof closed waterproof deck",{0,top+.10F,cz},{2*r.half,.20F,depth},Roof);
  for(float z:{front,r.back}){box("Roof parapet supported wall",{0,top+.43F,z},{2*r.half+.12F,.66F,.24F},Wall);box("Roof coping front rear",{0,top+.79F,z},{2*r.half+.26F,.07F,.36F},Metal);}
  for(float s:{-1.F,1.F}){box("Roof side parapet",{s*r.half,top+.43F,cz},{.24F,.66F,depth-.24F},Wall);box("Roof side coping",{s*r.half,top+.79F,cz},{.36F,.07F,depth-.36F},Metal);}
  box("Roof supported stair headhouse",{r.half-1.45F,top+1.20F,r.back+1.7F},{2.3F,2.2F,2.8F},Wall);
  box("Roof headhouse cap",{r.half-1.45F,top+2.34F,r.back+1.7F},{2.5F,.12F,3.F},Roof);
  box("Roof headhouse service door",{r.half-1.45F,top+1.15F,r.back+3.115F},{.90F,2.10F,.035F},Frame);
  for(float x:{-2.8F,-.8F}){box("Detail roof plant bearing plinth",{x,top+.24F,-2.F},{1.3F,.28F,1.4F},Stone);box("Detail roof condenser unit",{x,top+.88F,-2.F},{1.12F,1.F,1.20F},White);box("Detail roof condenser fan grille",{x,top+1.39F,-2.F},{.85F,.025F,.85F},Dark);}
  box("Detail rear rainwater downpipe",{-r.half+.15F,top/2,r.back-.20F},{.09F,top,.09F},Metal);repeat(2,{2*r.half-.30F,0,0});
 }
 AssetDocument finish(){for(unsigned p=0;p<3;++p){auto wall=d.materials[Wall],accent=d.materials[Accent];if(p==1){wall.base_color={.77F,.78F,.71F,1};accent.base_color={.28F,.35F,.40F,1};}if(p==2){wall.base_color={.79F,.70F,.59F,1};accent.base_color={.43F,.30F,.24F,1};}if(slot==75 && p){wall.base_color=p==1?std::array<float,4>{.25F,.24F,.29F,1}:std::array<float,4>{.26F,.20F,.18F,1};accent.base_color=p==1?std::array<float,4>{.12F,.24F,.48F,1}:std::array<float,4>{.48F,.20F,.07F,1};}d.appearances.push_back({"finish-"+std::to_string(p),"Wall and architectural accent "+std::to_string(p),p?1.F:6.F,{{Wall,wall},{Accent,accent}}});}return std::move(d);}
};
void tenant_ground(Builder& b){
 auto r=layout(b.slot);const float lobby=b.slot==73?3.6F:2.55F,partition=1.6F;
 b.box("Site continuous supported pavement",{0,.06F,0},{b.d.growable.footprint_width,.12F,b.d.growable.footprint_depth},Builder::Stone);
 b.box("Interior flush ground floor",{0,.135F,0},{2*r.half,.03F,9.F},Builder::Stone);
 for(float x:{-r.half+.11F,r.half-.11F})b.box("Ground structural side wall",{x,(r.eave+.15F)/2,0},{.22F,r.eave-.15F,9.F},Builder::Wall);
 b.box("Ground rear service wall",{0,(r.eave+.15F)/2,r.back},{2*r.half,r.eave-.15F,.22F},Builder::Wall);
 b.box("Ground shared stair lobby partition",{partition,(r.eave+.15F)/2,0},{.18F,r.eave-.15F,9.F},Builder::Stone);
 b.box("Ground floor header",{0,(r.eave+2.5F)/2,r.front},{2*r.half,r.eave-2.5F,.22F},Builder::Wall);
 float left=-r.half+.22F,right=r.entry-.70F,mid=(left+right)/2,w=right-left;
 b.box("Ground display base",{mid,.35F,r.front},{w,.40F,.22F},Builder::Wall);
 b.frame(mid,1.5F,r.front,w-.14F,1.76F);b.pane("Ground display glazing",{mid,1.5F,r.front-.06F},w-.14F,1.76F,Builder::Glass);
 b.box("Afterhours shop roll blind [retail:closed]",{mid,1.5F,r.front-.18F},{w-.14F,1.76F,.03F},Builder::Metal);
 b.frame(r.entry,1.325F,r.front,1.24F,2.35F);
 b.pane("Shop sliding leaf parked [retail:trading]",{r.entry-1.30F,1.325F,r.front-.12F},1.22F,2.33F,Builder::Glass);
 b.pane("Shop sliding leaf closed [retail:closed]",{r.entry,1.325F,r.front+.01F},1.22F,2.33F,Builder::Glass);
 b.box("Shop closed meeting stile [retail:closed]",{r.entry,1.325F,r.front+.04F},{.04F,2.33F,.05F},Builder::Frame);
 b.frame(lobby,1.325F,r.front,1.25F,2.35F);b.pane("Independent common entrance",{lobby,1.325F,r.front-.04F},1.23F,2.33F,Builder::Glass);
 for(auto pair:std::array<std::array<float,2>,2>{{{1.35F,lobby-.69F},{lobby+.69F,r.half}}})if(pair[1]>pair[0])b.box("Ground lobby masonry pier",{(pair[0]+pair[1])/2,1.325F,r.front},{pair[1]-pair[0],2.35F,.22F},Builder::Wall);
 b.box("Common recessed elevator door",{lobby,1.25F,-2.F},{1.25F,2.2F,.12F},Builder::Metal);
 b.box("Common independent security luminaire",{lobby,2.43F,4.35F},{.40F,.04F,.15F},Builder::Lamp);
 for(float x:{r.entry,lobby})b.box("Flush approach pavement",{x,.135F,(r.front+b.d.growable.footprint_depth/2)/2},{1.4F,.03F,b.d.growable.footprint_depth/2-r.front},Builder::Stone);
 b.box("Interior retail service counter",{-.80F,.67F,-1.7F},{1.35F,1.04F,.8F},Builder::Wood);
 b.box("Interior retail service counter top",{-.80F,1.22F,-1.7F},{1.45F,.06F,.9F},Builder::Stone);
 b.box("Interior wall display rack",{-r.half+.55F,1.2F,-1.F},{.5F,2.F,3.F},Builder::Wood);
 for(int i=0;i<3;++i){b.box("Detail original boxed stock",{-r.half+.85F,.65F+float(i)*.52F,-1.F},{.14F,.32F,2.6F},Builder::White);}
 b.box("Shop bounded ground fixture [retail:task]",{-1.F,2.85F,0},{.4F,.045F,1.6F},Builder::Lamp);
 b.box("Rear staff metal door",{-2.4F,1.2F,-4.63F},{.90F,2.1F,.04F},Builder::Metal);
 b.box("Rear handcart delivery apron",{-2.2F,.135F,-5.0F},{1.8F,.03F,.9F},Builder::Stone);
 b.box("Ground supported flat awning",{mid,2.60F,4.95F},{w+.2F,.15F,1.F},Builder::Accent);
 b.sign("Ground fictional tenant [retail:sales]",mid,r.eave-.33F,4.70F,w,.52F,Builder::Sign);
 // Compact cycle hoops and two parked bicycles, away from the reserved entry axis.
 for(int i=0;i<2;++i){float x=-r.half+.55F+float(i)*.65F;
  b.box("Detail anchored cycle hoop",{x,.48F,5.75F},{.055F,.7F,.65F},Builder::Metal);
  for(float z:{5.25F,6.15F}){auto&o=b.box("Detail bicycle wheel",{x,.48F,z},{.56F,.055F,.56F},Builder::Dark);o.kind=AssetObjectKind::Cylinder;o.rotation_degrees[2]=90;o.segments=12;}
  auto&o=b.box("Detail parked bicycle frame",{x,.7F,5.7F},{.045F,.65F,.045F},Builder::Accent);o.rotation_degrees[0]=45;
  b.box("Detail bicycle saddle",{x,.93F,5.5F},{.22F,.08F,.27F},Builder::Dark);
 }
}
void showa_escape(Builder& b,float top){
 // Narrow rear escape uses two flights across the frontage, with supported landings.
 const float fh=2.7F;
 for(int f=0;f<4;++f){float y=f?3.1F+float(f-1)*fh:.15F,next=3.1F+float(f)*fh,rise=(next-y)/2;
  for(int flight=0;flight<2;++flight){float z=flight?-6.35F:-5.30F,dir=flight?1.F:-1.F;
   b.box("Rear escape supported tread",{-dir,y+float(flight)*rise+.5F*rise/9,z},{.25F,rise/9,1.F},Builder::Metal);b.repeat(9,{dir*.25F,rise/9,0});
   for(float edge:{-.49F,.49F}){auto& support=b.box("Rear escape inclined load bearing stringer",{0,y+float(flight)*rise+rise/2-.10F,z+edge},{std::hypot(2.25F,rise),.17F,.09F},Builder::Metal);support.rotation_degrees[2]=dir*std::atan2(rise,2.25F)*57.29578F;auto&o=b.box("Rear escape inclined guard rail",{0,y+float(flight)*rise+rise/2+1.F,z+edge},{std::hypot(2.25F,rise),.06F,.05F},Builder::Frame);o.rotation_degrees[2]=dir*std::atan2(rise,2.25F)*57.29578F;
    b.box("Detail rear escape rail baluster",{-dir,y+float(flight)*rise+.5F,z+edge},{.04F,1.F,.04F},Builder::Frame);b.repeat(5,{dir*.5F,rise/4,0});}
  }
  b.box("Rear floor escape landing",{1.85F,next-.075F,-5.82F},{1.5F,.15F,2.1F},Builder::Metal);
  b.box("Rear midway escape landing",{-1.65F,y+rise-.075F,-5.82F},{1.1F,.15F,2.1F},Builder::Metal);
  b.box("Rear floor landing outer guard",{1.85F,next+.5F,-6.86F},{1.5F,1.F,.06F},Builder::Frame);
  b.box("Rear midway landing outer guard",{-1.65F,y+rise+.5F,-6.86F},{1.F,1.F,.06F},Builder::Frame);
  b.box("Rear upper escape door",{1.85F,next+1.14F,-4.65F},{.95F,2.1F,.05F},Builder::Metal);
 }
 for(float x:{-2.13F,2.58F})b.box("Rear escape ground bearing column",{x,(top-2.7F)/2,-6.83F},{.14F,top-2.7F,.14F},Builder::Frame);
}
AssetDocument build_tenant(int slot,bool far){
 Builder b(slot,far);auto r=layout(slot);float fh=slot==39?2.7F:slot==11?3.F:3.15F,top=r.eave+4*fh;
 if(far){
  b.box("Far paved complete site",{0,.06F,0},{b.d.growable.footprint_width,.12F,b.d.growable.footprint_depth},Builder::Stone);
  if(slot==11){
   b.box("Far seminar lower podium",{0,4.6F,0},{8.F,9.2F,9.F},Builder::Wall);
   b.box("Far seminar setback upper mass",{0,12.2F,-.6F},{8.F,6.F,7.8F},Builder::Wall);
  }else b.box("Far sealed tenant building",{0,top/2,0},{2*r.half,top,9.F},Builder::Wall);
  b.box("Far closed flat roof",{0,top+.13F,slot==11?-.6F:0},{2*r.half+.15F,.26F,slot==11?7.95F:9.15F},Builder::Roof);
  b.box("Far rooftop circulation silhouette",{r.half-1.2F,top+1.15F,-2.8F},{2.F,2.3F,2.5F},Builder::Wall);
  b.box("Far ground identity band",{-1.4F,r.eave-.3F,4.65F},{2*r.half-3.F,.6F,.3F},Builder::Accent);
  b.box("Far opaque trading storefront [retail:trading]",{-1.4F,1.45F,4.52F},{2*r.half-3.F,1.7F,.03F},Builder::Dim);
  b.box("Far opaque closed storefront [retail:closed]",{-1.4F,1.45F,4.55F},{2*r.half-3.F,1.7F,.03F},Builder::Metal);
  if(slot==11){b.box("Far vertical blue mullion",{-.8F,4.6F,4.62F},{.30F,9.2F,.28F},Builder::Accent);b.box("Far rooftop water tank silhouette",{-2.F,top+.7F,.7F},{1.8F,1.4F,1.8F},Builder::Metal);}
  if(slot==39)b.box("Far rear escape silhouette",{.3F,(top-2.7F)/2,-5.7F},{4.8F,top-2.7F,2.4F},Builder::Frame);
  if(slot==73){b.box("Far vertical sign tower",{-3.4F,10.F,4.95F},{1.1F,11.F,.8F},Builder::Accent);b.box("Far roof billboard silhouette",{0,top+1.5F,2.8F},{5.5F,2.F,.35F},Builder::Accent);}
  return b.finish();
 }
 tenant_ground(b);
 for(int f=0;f<4;++f){float y=r.eave+float(f)*fh,front=slot==11 && f>=2?3.3F:4.5F;
  b.box("Upper continuous supported slab",{0,y,(front-4.5F)/2},{2*r.half,.20F,front+4.5F},Builder::Stone);
  auto start=b.d.objects.size();b.elevation(2*r.half,y,fh,slot==39?2:3,f);b.rotate_from(start,0,0,front);
  start=b.d.objects.size();b.elevation(2*r.half,y,fh,2,f);b.rotate_from(start,2,0,-4.5F);
  for(int side:{-1,1}){start=b.d.objects.size();b.elevation(front+4.28F,y,fh,slot==73?2:3,f);b.rotate_from(start,side==1?1:3,float(side)*r.half,(front-4.5F)/2);}
  if(slot==11){
   b.box("Seminar blue floor fascia",{0,y+.22F,front+.16F},{8.15F,.42F,.26F},Builder::Accent);
   b.sign("Window tenant advertising [retail:sales] [hours:extended]",-1.9F,y+(f>=2?1.3F:1.02F),front+.16F,3.6F,.59F,Builder::Sign);
   b.box("Office independent narrower stair window",{2.65F,y+1.75F,front+.15F},{.55F,1.55F,.08F},Builder::Dim);
  }else if(slot==39){
   b.box("Aged projecting tile floor lip",{0,y+.12F,4.62F},{6.95F,.16F,.38F},Builder::Accent);
   b.sign("Small stacked Showa tenant [retail:sales]",-.8F,y+.50F,4.76F,3.3F,.48F,Builder::Sign);
   b.box("Detail externally added aircon bearing",{-2.6F,y+.4F,-4.8F},{.85F,.10F,.55F},Builder::Frame);
   b.box("Detail older rear condenser",{-2.6F,y+.7F,-4.8F},{.78F,.50F,.48F},Builder::White);
  }else{
   b.sign(f%2?"Night dining tenant [retail:sales] [hours:late]":"Evening dining tenant [retail:sales] [hours:extended]",.45F,y+.48F,4.76F,5.9F,.62F,Builder::Sign);
   b.box("Dining window dark louver frame",{0,y+fh-.25F,4.78F},{9.55F,.20F,.6F},Builder::Frame);
   b.sign(f%2?"Vertical dining pylon [retail:sales] [hours:late]":"Vertical dining pylon [retail:sales] [hours:extended]",-3.45F,y+1.5F,5.05F,1.05F,2.7F,Builder::Sign);
   b.box("Detail cooking exhaust wall support",{-3.6F,y+1.1F,-4.9F},{.9F,.10F,.9F},Builder::Frame);
  }
 }
 b.roof(top,slot==11?3.3F:4.5F);
 if(slot==11){
  b.box("Seminar lower facade fin",{-.1F,6.2F,4.72F},{.20F,6.F,.32F},Builder::Accent);
  b.box("Seminar setback upper facade fin",{-.1F,12.2F,3.52F},{.20F,6.F,.32F},Builder::Accent);
  b.box("Setback supported waterproof ledge",{0,9.25F,3.95F},{8.F,.10F,1.1F},Builder::Roof);
  b.box("Setback continuous protective parapet",{0,9.72F,4.50F},{8.F,.90F,.14F},Builder::Accent);
  for(float x:{-3.94F,3.94F})b.box("Setback terrace side return",{x,9.72F,3.9F},{.12F,.9F,1.2F},Builder::Accent);
  b.box("Roof water tank supported frame",{-2.F,top+.35F,.7F},{1.9F,.5F,1.9F},Builder::Frame);
  b.box("Roof water tank",{-2.F,top+1.2F,.7F},{1.7F,1.3F,1.7F},Builder::Metal);
  b.d.mesh_path="models/medium_commercial/seminar_tenant_letters_v2.obj";
 }else if(slot==39){
  showa_escape(b,top);
  b.sign("Showa blade tenant [retail:sales]",-3.47F,7.F,4.87F,.7F,4.3F,Builder::Sign);
  b.box("Detail blade steel wall bracket",{-3.1F,5.4F,4.78F},{.75F,.12F,.5F},Builder::Frame);b.repeat(2,{0,3.2F,0});
  b.d.mesh_path="models/medium_commercial/showa_tenant_letters_v2.obj";
 }else{
  b.box("Kitchen supported extraction riser",{-3.6F,(top+1.F)/2,-5.F},{.65F,top+1.F,.65F},Builder::Metal);
  b.box("Kitchen roof extract hood",{-3.6F,top+1.15F,-5.F},{1.F,.4F,1.F},Builder::Metal);
  b.box("Roof billboard steel support",{-1.8F,top+.9F,2.8F},{.18F,1.8F,.18F},Builder::Frame);b.repeat(2,{3.6F,0,0});
  b.sign("Rooftop karaoke identity [retail:sales] [hours:late]",0,top+1.6F,2.8F,5.5F,1.6F,Builder::Sign);
  b.box("Rear evening delivery canopy",{-2.1F,2.65F,-5.F},{2.5F,.14F,1.F},Builder::Accent);
  b.d.mesh_path="models/medium_commercial/dining_tenant_letters_v2.obj";
 }
 return b.finish();
}

void broad_ground(Builder& b,float left,float right,float back,float front,const std::vector<float>& entries){
 const auto r=layout(b.slot);float cx=(left+right)/2,cz=(back+front)/2,width=right-left,depth=front-back;
 b.box("Interior flush ground floor",{cx,.135F,cz},{width,.03F,depth},Builder::Stone);
 for(float x:{left+.11F,right-.11F})b.box("Broad ground side wall",{x,(r.eave+.15F)/2,cz},{.22F,r.eave-.15F,depth},Builder::Wall);
 b.box("Broad ground rear service wall",{cx,(r.eave+.15F)/2,back},{width,r.eave-.15F,.22F},Builder::Wall);
 b.box("Broad ground supported header",{cx,(r.eave+2.65F)/2,front},{width,r.eave-2.65F,.30F},Builder::Wall);
 float cursor=left+.18F;
 auto display=[&](float end){if(end-cursor<.15F)return;float w=end-cursor,x=(cursor+end)/2;
  b.box("Display masonry sill",{x,.32F,front},{w,.34F,.28F},Builder::Stone);
  b.frame(x,1.56F,front,w-.12F,2.12F);
  b.pane("Display clear glass",{x,1.56F,front-.06F},w-.12F,2.12F,Builder::Glass);
  b.box("Display shallow opaque backplane",{x,1.55F,front-1.25F},{w-.12F,2.1F,.04F},Builder::Dim);
  b.box("Closed display roller blind [retail:closed]",{x,1.56F,front-.22F},{w-.12F,2.12F,.035F},Builder::Metal);
 };
 for(float entry:entries){display(entry-.72F);b.frame(entry,1.39F,front,1.3F,2.48F);
  b.pane("Public shop leaf parked [retail:trading]",{entry-1.38F,1.39F,front-.12F},1.28F,2.46F,Builder::Glass);
  b.pane("Public shop leaf closed [retail:closed]",{entry,1.39F,front+.02F},1.28F,2.46F,Builder::Glass);
  b.box("Closed entrance meeting stile [retail:closed]",{entry,1.39F,front+.06F},{.04F,2.46F,.04F},Builder::Frame);
  b.box("Common front entrance security luminaire",{entry,2.82F,front+.18F},{.42F,.07F,.2F},Builder::Lamp);
  b.box("Flush public approach",{entry,.135F,(front+b.d.growable.footprint_depth/2)/2},{1.5F,.03F,b.d.growable.footprint_depth/2-front},Builder::Stone);
  cursor=entry+.72F;
 }
 display(right-.18F);
 b.box("Common rear delivery security luminaire",{cx,2.8F,back-.3F},{.42F,.07F,.2F},Builder::Lamp);
 b.box("Rear delivery door",{cx,1.4F,back-.15F},{2.1F,2.5F,.05F},Builder::Metal);
 b.box("Rear covered delivery apron",{cx,.135F,back-.8F},{3.4F,.03F,1.6F},Builder::Stone);
 b.box("Rear supported loading awning",{cx,2.95F,back-.7F},{3.4F,.12F,1.4F},Builder::Accent);
}
void broad_roof(Builder& b,float left,float right,float back,float front,float top){
 float cx=(left+right)/2,cz=(back+front)/2,w=right-left,d=front-back;
 b.box("Closed roof waterproof slab",{cx,top+.10F,cz},{w,.2F,d},Builder::Roof);
 for(float z:{back,front})b.box("Roof continuous front rear parapet",{cx,top+.46F,z},{w,.72F,.22F},Builder::Stone);
 for(float x:{left,right})b.box("Roof continuous side parapet",{x,top+.46F,cz},{.22F,.72F,d},Builder::Stone);
 b.box("Roof supported service headhouse",{right-1.5F,top+1.2F,back+2.F},{2.4F,2.2F,3.F},Builder::Wall);
 b.box("Roof service headhouse cap",{right-1.5F,top+2.34F,back+2.F},{2.6F,.12F,3.2F},Builder::Roof);
 b.box("Roof service door",{right-1.5F,top+1.15F,back+3.52F},{.9F,2.1F,.04F},Builder::Frame);
 for(float x:{left+2.F,left+4.2F}){
  b.box("Detail roof plant supported plinth",{x,top+.24F,back+3.F},{1.8F,.28F,2.2F},Builder::Stone);
  b.box("Detail roof packaged air handler",{x,top+1.F,back+3.F},{1.6F,1.3F,2.F},Builder::White);
  b.box("Detail roof plant intake grille",{x,top+1.66F,back+3.F},{1.25F,.035F,1.6F},Builder::Dark);
 }
 b.box("Roof supported water tank base",{cx,top+.35F,front-3.F},{2.1F,.5F,2.1F},Builder::Frame);
 b.box("Roof water tank silhouette",{cx,top+1.25F,front-3.F},{1.9F,1.3F,1.9F},Builder::Metal);
 for(float x:{left+.22F,right-.22F})b.box("Detail rear drainage pipe",{x,top/2,back-.24F},{.11F,top,.11F},Builder::Metal);
}
void broad_cycles(Builder& b,float start,int count){
 for(int i=0;i<count;++i){float x=start+float(i)*.64F;
  b.box("Detail cycle parking ground anchor",{x,.19F,10.2F},{.10F,.14F,1.5F},Builder::Metal);
  for(float z:{9.7F,10.7F}){auto&o=b.box("Detail parked cycle wheel",{x,.48F,z},{.58F,.055F,.58F},Builder::Dark);o.kind=AssetObjectKind::Cylinder;o.rotation_degrees[2]=90;o.segments=10;}
  auto&frame=b.box("Detail cycle diagonal tube",{x,.72F,10.2F},{.045F,.72F,.045F},Builder::Accent);frame.rotation_degrees[0]=45;
  b.box("Detail cycle saddle",{x,.96F,10.02F},{.21F,.065F,.25F},Builder::Dark);
 }
}
void broad_sales(Builder& b){
 b.box("Interior service counter",{-6.6F,.69F,-1.7F},{1.4F,1.08F,.85F},Builder::Wood);
 b.box("Interior service counter top",{-6.6F,1.27F,-1.7F},{1.5F,.08F,.95F},Builder::Stone);
 b.box("Shop bounded sales fixture [retail:task]",{-5.F,3.4F,6.F},{.4F,.045F,1.8F},Builder::Lamp);

}
AssetDocument build_broad(int slot,bool far){
 Builder b(slot,far);auto r=layout(slot);const float top=slot==53?16.6F:slot==58?17.8F:16.8F;
 if(far){
  b.box("Far complete paved site",{0,.06F,0},{b.d.growable.footprint_width,.12F,b.d.growable.footprint_depth},Builder::Stone);
  if(slot==12){
   for(float x:{-7.F,7.F}){
    b.box("Far sealed station commercial wing",{x,top/2,-1.F},{10.F,top,18.F},Builder::Wall);
    b.box("Far wing closed roof",{x,top+.18F,-1.F},{10.2F,.36F,18.2F},Builder::Roof);
    b.box("Far wing roof circulation block",{x+2.5F,top+1.2F,-8.F},{2.4F,2.4F,3.F},Builder::Wall);
    b.box("Far opaque shop open frontage [retail:trading]",{x,1.5F,8.03F},{7.F,2.F,.035F},Builder::Dim);
    b.box("Far opaque shop closed frontage [retail:closed]",{x,1.5F,8.06F},{7.F,2.F,.035F},Builder::Metal);
   }
   b.box("Far supported connecting passage above public walk",{0,5.7F,0},{4.F,3.4F,4.F},Builder::Accent);
   b.box("Far public passage canopy",{0,3.4F,8.8F},{4.F,.3F,1.6F},Builder::Accent);
  }else{
   if(slot==53){b.box("Far supermarket broad lower volume",{0,3.8F,-1.F},{20.F,7.6F,18.F},Builder::Wall);b.box("Far supermarket setback upper volume",{0,12.1F,-1.F},{16.F,9.F,18.F},Builder::Wall);}
   else b.box("Far sealed department store",{0,top/2,0},{20.F,top,16.F},Builder::Wall);
   b.box("Far closed retail roof",{0,top+.2F,slot==53?-1.F:0},{slot==53?16.3F:20.3F,.4F,slot==53?18.3F:16.3F},Builder::Roof);
   b.box("Far roof mechanical enclosure",{4.F,top+1.1F,-5.F},{5.F,2.2F,4.F},Builder::Wall);
   b.box("Far broad store identity strip",{0,r.eave-.4F,8.24F},{18.F,.9F,.4F},Builder::Accent);
   b.box("Far opaque display while trading [retail:trading]",{0,1.5F,8.03F},{18.F,2.F,.035F},Builder::Dim);
   b.box("Far opaque closed display [retail:closed]",{0,1.5F,8.06F},{18.F,2.F,.035F},Builder::Metal);
   if(slot==58){for(float x:{-9.6F,-3.3F,3.3F,9.6F})b.box("Far department monumental piers",{x,top/2,8.2F},{.6F,top,.4F},Builder::Stone);}
  }
  return b.finish();
 }
 b.box("Complete paved retail property",{0,.06F,0},{b.d.growable.footprint_width,.12F,b.d.growable.footprint_depth},Builder::Stone);
 if(slot==12){broad_ground(b,-12,-2,-10,8,{-5});broad_ground(b,2,12,-10,8,{5});}
 else broad_ground(b,-10,10,r.back,8,{-5,0,5});
 broad_sales(b);broad_cycles(b,slot==12?-12.5F:-10.7F,slot==53?7:4);
 if(slot==53){
  // Two broad sales floors, with three set-back stock/office levels above.
  for(int f=0;f<4;++f){float y=f==0?3.8F:7.6F+float(f-1)*3.F,h=f==0?3.8F:3.F,half=f==0?10.F:8.F;
   b.box("Supermarket continuous floor slab",{0,y,-1.F},{2*half,.2F,18.F},Builder::Stone);
   auto start=b.d.objects.size();b.elevation(2*half,y,h,4,f);b.rotate_from(start,0,0,8);
   start=b.d.objects.size();b.elevation(2*half,y,h,3,f);b.rotate_from(start,2,0,-10);
   for(int side:{-1,1}){start=b.d.objects.size();b.elevation(17.78F,y,h,3,f);b.rotate_from(start,side==1?1:3,float(side)*half,-1);}
   b.box("Supermarket continuous green floor fascia",{0,y+.22F,8.23F},{2*half+.2F,.44F,.40F},Builder::Accent);
  }
  b.box("Supermarket lower roof side ledge",{-9.F,7.7F,-1.F},{2.F,.2F,18.F},Builder::Roof);b.repeat(2,{18.F,0,0});
  b.box("Supermarket lower roof parapet",{-9.9F,8.12F,-1.F},{.2F,.84F,18.F},Builder::Stone);b.repeat(2,{19.8F,0,0});
  b.sign("Supermarket primary identity [retail:sales]",0,3.28F,8.4F,18.F,.95F,Builder::Sign);
  b.sign("Supermarket second floor goods directory [retail:sales]",0,4.35F,8.4F,7.F,.6F,Builder::Sign);
  for(float x:{-8.F,-2.5F,2.5F,8.F}){
   b.box("Interior supermarket display base",{x,.55F,7.15F},{1.4F,.8F,.55F},Builder::White);
   for(float y:{1.F,1.5F}){b.box("Interior supermarket produce shelf",{x,y,7.15F},{1.45F,.07F,.58F},Builder::White);b.box("Detail grocery packaged goods",{x-.5F,y+.14F,7.15F},{.22F,.22F,.4F},Builder::Accent);b.repeat(4,{.33F,0,0});}
  }
  b.box("Rear delivery dock platform",{0,.38F,-11.1F},{6.F,.52F,2.F},Builder::Stone);
  b.box("Rear delivery shutter",{0,1.55F,-10.16F},{3.2F,2.5F,.06F},Builder::Metal);
  broad_roof(b,-8,8,-10,8,top);b.d.mesh_path="models/medium_commercial/supermarket_letters_v2.obj";
 }else if(slot==58){
  for(int f=0;f<4;++f){float y=4.2F+float(f)*3.4F;
   b.box("Department store supported floor",{0,y,0},{20.F,.24F,16.F},Builder::Stone);
   auto start=b.d.objects.size();b.elevation(20,y,3.4F,4,f);b.rotate_from(start,0,0,8);
   start=b.d.objects.size();b.elevation(20,y,3.4F,3,f);b.rotate_from(start,2,0,-8);
   for(int side:{-1,1}){start=b.d.objects.size();b.elevation(15.78F,y,3.4F,2,f);b.rotate_from(start,side==1?1:3,float(side)*10,0);}
   b.box("Department deep stone cornice",{0,y+.18F,8.35F},{20.4F,.36F,.8F},Builder::Stone);
  }
  for(float x:{-9.6F,-3.3F,3.3F,9.6F}){b.box("Department monumental facade pilaster",{x,9.F,8.5F},{.65F,17.8F,.75F},Builder::Stone);b.box("Department pilaster grounded base",{x,.4F,8.6F},{.9F,.5F,.95F},Builder::Stone);}
  b.box("Department main entrance flat canopy",{0,2.95F,8.85F},{3.4F,.2F,1.9F},Builder::Metal);
  b.sign("Department primary identity [retail:sales]",0,3.55F,8.62F,8.6F,1.F,Builder::Sign);
  for(float x:{-8.F,8.F}){b.box("Interior window display plinth",{x,.5F,7.05F},{1.7F,.3F,.9F},Builder::Stone);auto&o=b.box("Interior window mannequin torso",{x,1.35F,7.05F},{.44F,.68F,.30F},Builder::White);o.kind=AssetObjectKind::Cylinder;o.segments=12;b.box("Interior window mannequin skirt",{x,.93F,7.05F},{.50F,.40F,.35F},Builder::Accent);auto&head=b.box("Interior window mannequin head",{x,1.85F,7.05F},{.24F,.29F,.24F},Builder::White);head.kind=AssetObjectKind::Sphere;head.segments=10;}
  broad_roof(b,-10,10,-8,8,top);
  b.box("Department rooftop enclosed plant room",{-3.2F,top+1.1F,-1.F},{5.F,2.F,4.F},Builder::Wall);
  b.box("Department rooftop plant room cap",{-3.2F,top+2.15F,-1.F},{5.2F,.1F,4.2F},Builder::Roof);
  b.d.mesh_path="models/medium_commercial/department_letters_v2.obj";
 }else{
  for(float cx:{-7.F,7.F}){
   for(int f=0;f<4;++f){float y=4.F+float(f)*3.2F;
    b.box("Station wing continuous floor",{cx,y,-1.F},{10.F,.2F,18.F},Builder::Stone);
    auto start=b.d.objects.size();b.elevation(10,y,3.2F,2,f);b.rotate_from(start,0,cx,8);
    start=b.d.objects.size();b.elevation(10,y,3.2F,2,f);b.rotate_from(start,2,cx,-10);
    start=b.d.objects.size();b.elevation(17.78F,y,3.2F,2,f);b.rotate_from(start,cx>0?1:3,cx+(cx>0?5.F:-5.F),-1);
    const float inner=cx+(cx>0?-4.9F:4.9F);
    if(f==0){
     // A real 2m opening joins the supported bridge to each wing.
     b.box("Station bridge doorway rear bearing wall",{inner,y+1.6F,-5.5F},{.2F,3.2F,9.F},Builder::Wall);
     b.box("Station bridge doorway front bearing wall",{inner,y+1.6F,4.5F},{.2F,3.2F,7.F},Builder::Wall);
     b.box("Station bridge doorway lintel",{inner,y+2.9F,0},{.2F,.6F,2.F},Builder::Wall);
     b.box("Common bridge wing clear entrance",{inner,y+1.3F,0},{.03F,2.6F,1.8F},Builder::Glass);
    }else b.box("Station internal circulation bearing wall",{inner,y+1.6F,-1.F},{.2F,3.2F,18.F},Builder::Wall);
   }
   broad_roof(b,cx-5,cx+5,-10,8,top);
   b.sign("Station wing identity [retail:sales]",cx,3.4F,8.35F,7.8F,.85F,Builder::Sign);
  }
  b.box("Common continuous public passage floor",{0,.135F,0},{4.F,.03F,24.F},Builder::Stone);
  b.box("Common supported cross-wing bridge floor",{0,4.F,0},{4.2F,.26F,4.F},Builder::Stone);
  b.box("Common cross-wing bridge closed roof",{0,7.2F,0},{4.2F,.24F,4.F},Builder::Roof);
  for(float z:{-1.9F,1.9F}){b.box("Common bridge protected glazing proxy",{0,5.6F,z},{4.F,2.9F,.10F},Builder::Dim);b.box("Common bridge window transom",{0,5.6F,z+.06F},{4.F,.10F,.1F},Builder::Frame);}
  for(float x:{-1.85F,1.85F})for(float z:{-1.85F,1.85F})b.box("Common bridge grounded bearing column",{x,2.F,z},{.26F,4.F,.26F},Builder::Stone);
  b.box("Common public passage canopy",{0,3.35F,8.75F},{4.2F,.22F,1.5F},Builder::Accent);
  b.box("Common public passage entry luminaire",{0,3.2F,8.7F},{2.F,.06F,.25F},Builder::Lamp);
  b.box("Common bridge soffit luminaire",{0,3.8F,0},{.4F,.05F,2.F},Builder::Lamp);
  b.d.mesh_path="models/medium_commercial/station_plaza_letters_v2.obj";
 }
 return b.finish();
}

// Small guest-room apertures / acoustically enclosed entertainment windows.
void small_room_elevation(Builder& b,float width,float y,float height,int count,int floor){
 const float pitch=width/float(count),ww=1.15F,low=.85F,hh=height-1.4F;
 b.box("Small room sill wall band",{0,y+low/2,0},{width,low,.24F},Builder::Wall);
 b.box("Small room lintel wall band",{0,y+height-.275F,0},{width,.55F,.24F},Builder::Wall);
 for(int i=0;i<=count;++i){float w=i==0||i==count?(pitch-ww)/2:pitch-ww;float x=-width/2+float(i)*pitch;x+=i==0?w/2:i==count?-w/2:0;b.box("Small room bearing pier",{x,y+low+hh/2,0},{w,hh,.24F},Builder::Wall);}
 for(int i=0;i<count;++i){float x=-width/2+(float(i)+.5F)*pitch;
  b.frame(x,y+low+hh/2,.04F,ww-.14F,hh-.14F);
  const int occupancy=(i+floor*2)%5;
  std::string name=b.slot==41?(occupancy==0?"Common hotel night reader room proxy":occupancy<3?"Upper hotel guest room proxy [hours:late]":"Upper hotel unoccupied room proxy"):b.slot==68?"Upper specialist stockroom proxy [retail:task] [hours:day]":floor==0?"Upper arcade room proxy [retail:task] [hours:day]":"Upper karaoke room proxy [retail:task] [hours:extended]";
  b.box(name,{x,y+low+hh/2,-.22F},{ww-.14F,hh-.14F,.035F},occupancy<3?Builder::Lit:Builder::Dim);
  b.box("Detail small room curtain return",{x-.36F,y+low+hh/2,-.12F},{.13F,hh-.14F,.02F},Builder::White);
 }
}
void final_sales(Builder& b){
 const auto r=layout(b.slot);
 b.box("Interior staffed reception counter",{r.entry-1.5F,.69F,-1.7F},{1.4F,1.08F,.85F},Builder::Wood);
 b.box("Interior reception counter top",{r.entry-1.5F,1.27F,-1.7F},{1.5F,.08F,.95F},Builder::Stone);
 b.box("Shop bounded reception fixture [retail:task]",{r.entry,3.1F,4.F},{.4F,.045F,1.2F},Builder::Lamp);
}
void rear_escape(Builder& b,float x,float back,float top){
 // Grounded enclosed escape stair, with visible emergency exit and roof access.
 b.box("Rear enclosed escape stair grounded core",{x,top/2,back-.8F},{2.2F,top,1.6F},Builder::Stone);
 b.box("Rear escape stair weather cap",{x,top+.15F,back-.8F},{2.4F,.3F,1.8F},Builder::Roof);
 b.box("Common rear emergency exit door",{x,1.35F,back-1.62F},{1.05F,2.4F,.04F},Builder::Metal);
 b.box("Common rear emergency exit luminaire",{x,2.65F,back-1.69F},{.35F,.05F,.13F},Builder::Lamp);
 b.box("Detail rear escape door push bar",{x,1.25F,back-1.67F},{.7F,.06F,.05F},Builder::Frame);
}
AssetDocument build_final(int slot,bool far){
 Builder b(slot,far);const auto r=layout(slot);const float height=slot==68?18.4F:slot==41?15.4F:18.6F;
 if(far){
  b.box("Far complete paved property",{0,.06F,0},{b.d.growable.footprint_width,.12F,b.d.growable.footprint_depth},Builder::Stone);
  b.box("Far sealed use-specific mass",{0,height/2,(r.back+r.front)/2},{2*r.half,height,r.front-r.back},Builder::Wall);
  b.box("Far closed supported roof",{0,height+.18F,(r.back+r.front)/2},{2*r.half+.2F,.36F,r.front-r.back+.2F},Builder::Roof);
  b.box("Far grounded rear circulation core",{r.half-1.5F,(height+.5F)/2,r.back-.8F},{2.2F,height+.5F,1.6F},Builder::Stone);
  if(slot==68){
   b.box("Far large specialist identity panel",{0,6.5F,8.35F},{17.F,2.5F,.3F},Builder::Accent);
   b.box("Far large mechanical enclosure",{4,height+1.2F,-5},{6,2.4F,4},Builder::Metal);
  }else if(slot==41){
   b.box("Far hotel vertical identity",{-6.5F,9.6F,6.45F},{1.F,7.F,.3F},Builder::Accent);
   b.box("Far supported drop-off canopy",{2.5F,3.3F,7.7F},{6.F,.3F,3.4F},Builder::Accent);
   for(float x:{.1F,4.9F})b.box("Far grounded canopy column",{x,1.65F,9.F},{.24F,3.3F,.24F},Builder::Stone);
   b.box("Far hotel roof service head",{4,height+1.3F,-5},{3,2.6F,3},Builder::Wall);
  }else{
   b.box("Far entertainment roof equipment tower",{3,height+1.8F,-4.5F},{3.5F,3.6F,3.5F},Builder::Accent);
   b.box("Far supported roof identity",{0,height+1.1F,5.4F},{9.F,2.2F,.4F},Builder::Accent);
   b.box("Far vertical entertainment sign",{-4.7F,11.F,6.35F},{1.3F,11.6F,.3F},Builder::Accent);
  }
  b.box("Far opaque open frontage [retail:trading]",{0,1.5F,r.front+.03F},{2*r.half-1,2,.035F},Builder::Dim);
  b.box("Far opaque closed frontage [retail:closed]",{0,1.5F,r.front+.06F},{2*r.half-1,2,.035F},Builder::Metal);
  return b.finish();
 }
 b.box("Complete paved authored property",{0,.06F,0},{b.d.growable.footprint_width,.12F,b.d.growable.footprint_depth},Builder::Stone);
 if(slot==68){broad_ground(b,-11,11,-10,8,{-5,5});broad_sales(b);broad_cycles(b,-12.5F,5);}
 else {broad_ground(b,-r.half,r.half,r.back,r.front,slot==41?std::vector<float>{r.entry,2.5F}:std::vector<float>{r.entry});final_sales(b);if(slot==41){const auto first=b.d.objects.size();broad_cycles(b,-7.5F,2);for(auto i=first;i<b.d.objects.size();++i)b.d.objects[i].position[2]-=1.1F;}}
 if(slot==68){
  for(int floor=0;floor<4;++floor){float y=4+3.6F*float(floor);
   b.box("Specialist continuous stockroom floor",{0,y,-1},{21.52F,.22F,18},Builder::Stone);
   if(floor==0)b.box("Specialist opaque advertising front",{0,y+1.8F,8},{22,3.6F,.24F},Builder::Wall);
   else {auto start=b.d.objects.size();small_room_elevation(b,22,y,3.6F,4,floor);b.rotate_from(start,0,0,8);}
   for(float x:{-10.89F,10.89F})b.box("Specialist solid side service wall",{x,y+1.8F,-1},{.22F,3.6F,18},Builder::Wall);
   b.box("Specialist solid rear stockroom wall",{0,y+1.8F,-10},{22,3.6F,.24F},Builder::Wall);
   b.box("Specialist metal front coping band",{0,y+.16F,8.17F},{22.15F,.32F,.28F},Builder::Accent);
  }
  b.sign("Specialist large primary identity [retail:sales]",0,6.3F,8.45F,17.F,2.2F,Builder::Sign);
  b.sign("Specialist service directory [retail:sales]",0,3.35F,8.4F,15.F,.62F,Builder::Sign);
  for(float x:{-8.F,-1.7F,2.1F,8.F}){
   b.box("Interior appliance display plinth",{x,.4F,7.12F},{1.5F,.5F,.65F},Builder::Stone);
   if(x<0){b.box("Interior refrigerator display body",{x,1.25F,7.13F},{.75F,1.5F,.58F},Builder::White);b.box("Detail refrigerator door handle",{x+.25F,1.4F,7.44F},{.04F,.45F,.035F},Builder::Frame);}
   else {b.box("Interior television display cabinet",{x,1.F,7.15F},{1.4F,.9F,.15F},Builder::Frame);b.box("Interior opaque television screen",{x,1.F,7.24F},{1.25F,.72F,.02F},Builder::Dark);}
  }
  b.box("Rear specialist loading platform",{-3.F,.40F,-11.1F},{7.F,.56F,2.F},Builder::Stone);
  b.box("Rear specialist large loading shutter",{-3.F,1.75F,-10.17F},{4.F,3.F,.06F},Builder::Metal);
  b.box("Rear specialist loading canopy",{-3.F,3.4F,-11.F},{7.F,.2F,2.F},Builder::Accent);
  broad_roof(b,-11,11,-10,8,height);rear_escape(b,8.5F,-10,height);
  b.box("Specialist supported main air plant",{3,height+1.2F,-3},{5,2,3.5F},Builder::Metal);
  b.box("Specialist main air plant foundation",{3,height+.3F,-3},{5.2F,.4F,3.7F},Builder::Stone);
  b.d.mesh_path="models/medium_commercial/specialist_letters_v2.obj";
 }else if(slot==41){
  for(int floor=0;floor<4;++floor){float y=3.8F+2.9F*float(floor);
   b.box("Hotel guest floor supported slab",{0,y,-1},{14,.2F,14},Builder::Stone);
   auto start=b.d.objects.size();small_room_elevation(b,14,y,2.9F,5,floor);b.rotate_from(start,0,0,6);
   start=b.d.objects.size();small_room_elevation(b,14,y,2.9F,5,floor+1);b.rotate_from(start,2,0,-8);
   for(int side:{-1,1}){start=b.d.objects.size();small_room_elevation(b,13.78F,y,2.9F,2,floor);b.rotate_from(start,side==1?1:3,float(side)*7,-1);}
  }
  // Widen the existing flush approach instead of stacking a coplanar apron over it.
  for(auto& o:b.d.objects)if(o.name=="Flush public approach" && o.position[0]==2.5F){o.name="Common hotel drop-off paved apron";o.position[2]=8.5F;o.dimensions={7.F,.03F,5.F};}
  b.box("Common hotel supported drop-off canopy",{2.5F,3.3F,7.7F},{6.F,.24F,3.4F},Builder::Accent);
  for(float x:{.1F,4.9F})b.box("Common hotel canopy grounded column",{x,1.72F,9.F},{.24F,3.14F,.24F},Builder::Stone);
  b.box("Common hotel canopy entry luminaire",{2.5F,3.14F,7.7F},{2.F,.04F,.2F},Builder::Lamp);
  b.sign("Common hotel primary identity",0,4.2F,6.35F,12.F,.68F,Builder::Sign);
  b.sign("Common hotel vertical identity",-6.5F,9.6F,6.4F,.82F,7.F,Builder::Sign);
  for(float y:{6.5F,12.7F})b.box("Hotel vertical sign steel bearing bracket",{-6.5F,y,6.18F},{.4F,.16F,.5F},Builder::Metal);
  for(float x:{-.5F,4.9F}){b.box("Interior hotel lobby sofa seat",{x,.58F,5.2F},{1.8F,.35F,.7F},Builder::Accent);b.box("Interior hotel lobby sofa back",{x,1.0F,4.95F},{1.8F,.65F,.15F},Builder::Accent);}
  broad_roof(b,-7,7,-8,6,height);
  for(float x:{-4.F,-2.2F}){b.box("Detail hotel hot water supported plinth",{x,height+.35F,1.F},{1.4F,.5F,1.4F},Builder::Stone);auto&o=b.box("Detail hotel insulated hot water tank",{x,height+1.8F,1.F},{1.1F,2.4F,1.1F},Builder::Metal);o.kind=AssetObjectKind::Cylinder;o.segments=12;}
  rear_escape(b,5.5F,-8,height);b.d.mesh_path="models/medium_commercial/hotel_letters_v2.obj";
 }else{
  for(int floor=0;floor<4;++floor){float y=4.2F+3.6F*float(floor);
   b.box("Amusement acoustic floor",{0,y,-.5F},{11.52F,.25F,13},Builder::Stone);
   b.box("Amusement opaque front cladding",{-2.5F,y+1.8F,6},{7,3.6F,.26F},Builder::Wall);
   auto start=b.d.objects.size();small_room_elevation(b,5,y,3.6F,2,floor);b.rotate_from(start,0,3.5F,6);
   for(float x:{-5.88F,5.88F})b.box("Amusement solid acoustic side wall",{x,y+1.8F,-.5F},{.24F,3.6F,13},Builder::Wall);
   b.box("Amusement solid acoustic rear wall",{0,y+1.8F,-7},{12,3.6F,.24F},Builder::Wall);
   b.box("Amusement supported colored fascia",{0,y+.2F,6.18F},{12.15F,.4F,.3F},Builder::Accent);
   b.sign(floor==0?"Arcade directory [retail:sales] [hours:day]":"Karaoke directory [retail:sales] [hours:extended]",-1.7F,y+1.7F,6.3F,5.6F,1.F,Builder::Sign);
  }
  b.sign("Amusement primary entrance identity [retail:sales]",0,3.6F,6.35F,10.F,.70F,Builder::Sign);
  b.sign("Karaoke vertical identity [retail:sales] [hours:extended]",-4.9F,11.F,6.45F,1.0F,11.F,Builder::Sign);
  for(float y:{6.F,11.F,16.F})b.box("Amusement blade sign bearing bracket",{-4.9F,y,6.23F},{.3F,.17F,.5F},Builder::Metal);
  for(float x:{-.8F,1.1F,3.F,4.7F}){b.box("Interior arcade supported cabinet",{x,.9F,5.15F},{.7F,1.5F,.6F},Builder::Accent);b.box("Interior arcade screen [retail:task] [hours:day]",{x,1.34F,5.47F},{.56F,.48F,.03F},Builder::Lit);}
  broad_roof(b,-6,6,-7,6,height);rear_escape(b,4.2F,-7,height);
  b.box("Amusement roof supported exhaust tower",{2,height+1.8F,-1.F},{3.2F,3.4F,3.2F},Builder::Metal);
  b.box("Amusement roof exhaust tower plinth",{2,height+.2F,-1.F},{3.5F,.4F,3.5F},Builder::Stone);
  for(float x:{-3.F,3.F})b.box("Amusement roof billboard supported leg",{x,height+.7F,5.3F},{.20F,1.2F,.25F},Builder::Metal);
  b.sign("Amusement roof identity [retail:sales]",0,height+1.5F,5.4F,9.F,1.4F,Builder::Sign);
  b.d.mesh_path="models/medium_commercial/amusement_letters_v2.obj";
 }
 return b.finish();
}

AssetDocument build(int slot,bool far){
 if(final_site(slot))return build_final(slot,far);
 if(broad_site(slot))return build_broad(slot,far);
 if(slot==11 || slot==39 || slot==73)return build_tenant(slot,far);
 if(slot!=49 && slot!=50)throw std::out_of_range("medium commercial unpublished slot");
 Builder b(slot,far);auto r=layout(slot);const float fh=slot==49?2.8F:3.1F,front=slot==49?3.8F:6.F,top=r.eave+4*fh;
 if(far){
  b.box("Far complete paved site",{0,.06F,0},{b.d.growable.footprint_width,.12F,b.d.growable.footprint_depth},Builder::Stone);
  b.box("Far sealed commercial podium",{0,r.eave/2,0},{2*r.half,r.eave,r.front-r.back},Builder::Wall);
  b.box("Far sealed upper building",{0,r.eave+2*fh,(front+r.back)/2},{2*r.half,4*fh,front-r.back},Builder::Wall);
  b.box("Far closed roof",{0,top+.20F,(front+r.back)/2},{2*r.half+.24F,.4F,front-r.back+.24F},Builder::Roof);
  b.box("Far roof stair silhouette",{r.half-1.45F,top+1.2F,r.back+1.7F},{2.3F,2.4F,2.8F},Builder::Wall);
  b.box("Far shop identity band",{-1.3F,r.eave-.35F,r.front+.15F},{2*r.half-3.F,.75F,.32F},Builder::Accent);
  b.box("Far opaque storefront [retail:trading]",{-1.3F,1.45F,r.front+.015F},{2*r.half-3.F,1.8F,.025F},Builder::Dim);
  b.box("Far closed facade [retail:closed]",{-1.3F,1.45F,r.front+.04F},{2*r.half-3.F,1.8F,.025F},Builder::White);
  if(slot==49)for(int f=0;f<4;++f)b.box("Far balcony opaque fascia",{0,r.eave+float(f)*fh+.65F,5.F},{10.F,1.F,.15F},Builder::Accent);
  else b.box("Far clinic vertical core",{5.8F,top/2,6.15F},{2.F,top,.32F},Builder::Accent);
  return b.finish();
 }
 b.ground();
 for(int f=0;f<4;++f){float y=r.eave+float(f)*fh;
  b.box("Upper continuous floor slab",{0,y,(front+r.back)/2},{2*r.half,.18F,front-r.back},Builder::Stone);
  auto first=b.d.objects.size();b.elevation(2*r.half,y,fh,slot==49?3:4,f,slot==49);b.rotate_from(first,0,0,front);
  first=b.d.objects.size();b.elevation(2*r.half,y,fh,3,f,false,slot==49);b.rotate_from(first,2,0,r.back);
  for(int side:{-1,1}){first=b.d.objects.size();b.elevation(front-r.back-.22F,y,fh,2,f);b.rotate_from(first,side==1?1:3,float(side)*r.half,(front+r.back)/2);}
  if(slot==49){
   b.box("Residential cantilever balcony slab",{0,y+.12F,4.4F},{10.F,.20F,1.3F},Builder::Stone);
   b.box("Residential solid balcony parapet",{0,y+.68F,5.0F},{10.F,.92F,.13F},Builder::Accent);
   b.box("Residential balcony coping",{0,y+1.17F,5.F},{10.1F,.055F,.18F},Builder::Metal);
   for(float x:{-4.93F,-1.67F,1.67F,4.93F})b.box("Residential balcony privacy return",{x,y+.72F,4.4F},{.10F,1.2F,1.20F},Builder::White);
   b.box("Detail balcony condenser bracket",{-4.2F,y+.27F,4.32F},{.9F,.10F,.42F},Builder::Metal);
   b.box("Detail balcony condenser",{-4.2F,y+.57F,4.32F},{.80F,.50F,.36F},Builder::White);
  }else{
   b.box("Clinic projecting white floor ribbon",{0,y+.17F,6.18F},{14.4F,.22F,.55F},Builder::White);
   b.box("Upper clinic original tenant lettering backing",{-2.6F,y+.60F,6.34F},{4.5F,.70F,.20F},Builder::Accent);
  }
 }
 b.roof(top,front);
 if(slot==49){
  // Two opposing flights, a middle landing and floor landings form the rear escape.
  for(int f=0;f<4;++f){float y=f==0?.15F:r.eave+float(f-1)*fh;
   float next=f==0?r.eave:r.eave+float(f)*fh,step=(next-y)/18.F;
   b.box("Rear emergency floor landing",{3.6F,y-.07F,-6.1F},{1.5F,.14F,2.1F},Builder::Metal);
   b.box("Rear emergency mid landing",{.5F,(y+next)/2-.07F,-6.1F},{1.F,.14F,2.1F},Builder::Metal);
   for(int flight=0;flight<2;++flight){float start=flight==0?2.85F:1.F,sign=flight==0?-1.F:1.F,z=flight==0?-5.55F:-6.65F;
    for(int tread=0;tread<9;++tread)b.box("Rear escape supported tread",{start+sign*.25F*float(tread),y+float(flight)*9*step+(float(tread)+.5F)*step,z},{.25F,step,1.F},Builder::Metal);
    float rise=9*step,len=2.25F,cy=y+float(flight)*rise+rise/2;
    auto&st=b.box("Rear escape inclined stringer",{1.925F,cy,z-.5F},{std::hypot(len,rise),.13F,.10F},Builder::Frame);st.rotation_degrees[2]=sign*std::atan2(rise,len)*57.29578F;
    auto&rail=b.box("Rear escape inclined handrail",{1.925F,cy+1.F,z-.5F},{std::hypot(len,rise),.05F,.05F},Builder::Frame);rail.rotation_degrees[2]=sign*std::atan2(rise,len)*57.29578F;
    for(float x:{1.F,2.85F})b.box("Detail escape railing post",{x,cy+1.F+(x-1.925F)*sign*rise/len-.5F,z-.5F},{.045F,1.F,.045F},Builder::Frame);
   }
  }
  b.box("Rear emergency top floor landing",{3.6F,r.eave+3*fh-.07F,-6.1F},{1.5F,.14F,2.1F},Builder::Metal);
  auto& guard=b.box("Rear escape floor landing outer guard",{3.6F,r.eave+.57F,-7.16F},{1.5F,1.F,.055F},Builder::Frame);guard.array_count={1,4,1};guard.array_spacing={0,fh,0};
  b.box("Rear escape ground landing guard",{3.6F,.72F,-7.16F},{1.5F,1.F,.055F},Builder::Frame);
  auto& midguard=b.box("Rear escape mid landing outer guard",{.5F,r.eave+fh/2+.5F,-7.16F},{1.F,1.F,.055F},Builder::Frame);midguard.array_count={1,3,1};midguard.array_spacing={0,fh,0};
  b.box("Rear escape first mid landing guard",{.5F,(.15F+r.eave)/2+.5F,-7.16F},{1.F,1.F,.055F},Builder::Frame);
  b.box("Rear escape grounded supporting column",{.05F,(r.eave+3*fh)/2,-7.12F},{.14F,r.eave+3*fh,.14F},Builder::Metal);b.repeat(2,{4.25F,0,0});
  auto& escapeDoor=b.box("Rear escape outward door at each upper landing",{3.6F,r.eave+1.15F,-5.14F},{.95F,2.1F,.05F},Builder::Frame);escapeDoor.array_count={1,4,1};escapeDoor.array_spacing={0,fh,0};

 }else{
  b.box("Clinic vertical circulation expressed core",{5.8F,(top+r.eave)/2,6.14F},{1.7F,top-r.eave,.30F},Builder::Accent);
  b.d.mesh_path="models/medium_commercial/clinic_tenant_letters_v2.obj";
  b.sign("Clinic lobby directory",5.3F,3.0F,6.38F,2.2F,.55F,Builder::Clinic);
  b.box("Rear delivery covered awning",{-4.5F,2.8F,-6.65F},{3.4F,.13F,1.45F},Builder::Accent);
  b.box("Rear separated deliveries landing",{-4.5F,.18F,-7.F},{3.5F,.12F,2.F},Builder::Stone);
  b.box("Rear delivery double doors",{-4.5F,1.3F,-6.13F},{1.8F,2.3F,.045F},Builder::Metal);
 }
 return b.finish();
}
}
AssetDocument document(std::size_t slot){return build(int(slot),false);}
AssetDocument distant_document(const AssetDocument& source){auto d=build(index(source),true);d.materials=source.materials;d.appearances=source.appearances;return d;}
}
