#include "engine/assets/high_commercial.h"
#include "engine/assets/high_commercial_reference_batch1.h"
#include "engine/assets/high_commercial_reference_batch2.h"
#include "engine/assets/minamo_storefront_polish.h"
#include "engine/assets/gojo_tenant_polish.h"
#include <stdexcept>
namespace metroplex::assets::high_commercial {
namespace {
using P=std::array<float,3>;
struct Builder {
 AssetDocument d;int slot;bool far;
 enum:unsigned{Wall,Accent,Roof,Stone,Frame,Glass,Dark,White,Wood,Metal,Lamp,Sign,Lit,Dim,Green};
 Builder(int s,bool f):slot(s),far(f){
  d.id=id(std::size_t(s));d.name=s==33?"Civic Market Terraces":s==45?"Ekimae Narrow Tenant Tower":s==69?"Showa Department Court":s==74?"Koyo Dining & Entertainment Tower":s==13?"Commerce Plaza Hotel":s==46?"Shopping Street Fashion Block":s==76?"Hoshi Department & Cinema":s==14?"Grand Terminal Department":s==32?"Railway Galleria":"Hikari Camera & Electronics";
  d.provenance="Metroplex high commercial v2; metre-authored complete site; station deck and tenant uses visual only";
  auto size=footprints[std::size_t(std::find(indices.begin(),indices.end(),std::size_t(s))-indices.begin())];
  d.growable={true,GrowableBuildingUse::Commercial,GrowableBuildingDensity::High,3,float(size[0]),float(size[1]),float(size[0]),1,1,"japan"};
  d.materials={
   {"Architectural wall finish",s==14?"wall_tile_beige_01":"wall_sprayed_mortar_japan_02",.03F,.84F,0,s==14?std::array<float,4>{.71F,.63F,.49F,1}:std::array<float,4>{.75F,.78F,.76F,1},2},
   {"Architectural accent","",.08F,.65F,0,s==60?std::array<float,4>{.52F,.075F,.035F,1}:s==32?std::array<float,4>{.16F,.31F,.34F,1}:std::array<float,4>{.30F,.23F,.18F,1},1},
   {"Protected waterproof roof","roof_waterproof_japan_02",.03F,.92F,0,{.36F,.38F,.37F,1},2},
   {"Protected grounded concrete","concrete001",.02F,.9F,0,{.61F,.60F,.56F,1},2},
   {"Protected sash and reveal","",.28F,.48F,0,{.23F,.27F,.26F,1},1},
   {"Architectural clear glazing","",.24F,.18F,0,{.70F,.80F,.84F,.10F},1},
   {"Protected dark service metal","",.08F,.8F,0,{.12F,.16F,.17F,1},1},
   {"Protected lettering and equipment","",.06F,.7F,0,{.90F,.88F,.79F,1},1},
   {"Protected interior timber","cafe_refine_walnut_v01",.02F,.75F,0,{.69F,.53F,.34F,1},1},
   {"Protected equipment metal","",.3F,.45F,0,{.53F,.57F,.57F,1},1},
   {"Metropolitan continuous emission entrance luminaire","",.02F,.6F,.42F,{1,.86F,.64F,1},1},
   {"Metropolitan continuous emission protected fictional sign","",.02F,.7F,.10F,s==60?std::array<float,4>{.45F,.035F,.015F,1}:std::array<float,4>{.075F,.18F,.19F,1},1},
   {"Metropolitan continuous emission occupied room proxy","",.06F,.6F,.14F,{.32F,.28F,.18F,1},1},
   {"Protected unlit room proxy","",.08F,.5F,0,{.19F,.27F,.28F,1},1},
   {"Protected garden foliage","",.01F,.92F,0,{.19F,.30F,.13F,1},1}};
  if(s==33){d.materials[Wall].base_color={.78F,.77F,.68F,1};d.materials[Accent].base_color={.18F,.30F,.22F,1};}
  if(s==45){d.materials[Wall].texture="wall_microtile_warm_02";d.materials[Wall].base_color={.66F,.59F,.48F,1};d.materials[Accent].base_color={.23F,.18F,.16F,1};}
  if(s==69){d.materials[Wall].texture="wall_tile_beige_01";d.materials[Wall].base_color={.72F,.63F,.48F,1};d.materials[Accent].base_color={.35F,.22F,.17F,1};}
  if(s==74){d.materials[Wall].base_color={.42F,.44F,.46F,1};d.materials[Accent].base_color={.23F,.12F,.20F,1};}
  if(s==74){
   for(const auto tint:std::array<std::array<float,4>,3>{{{.28F,.12F,.045F,1},{.22F,.065F,.18F,1},{.045F,.19F,.24F,1}}}){
    auto tenant=d.materials[Sign];tenant.name="Metropolitan continuous emission protected tenant directory "+std::to_string(d.materials.size());tenant.base_color=tint;tenant.emission=.18F;d.materials.push_back(tenant);
   }
  }
  if(s==13){d.materials[Wall].base_color={.76F,.73F,.64F,1};d.materials[Accent].base_color={.19F,.22F,.25F,1};}
  if(s==46){d.materials[Wall].base_color={.82F,.80F,.76F,1};d.materials[Accent].base_color={.33F,.14F,.20F,1};}
  if(s==76){d.materials[Wall].base_color={.55F,.59F,.61F,1};d.materials[Accent].base_color={.17F,.19F,.28F,1};}
 }
 AssetObject& box(std::string n,P p,P z,unsigned m){AssetObject o;o.id=std::uint32_t(d.objects.size()+1);o.name=std::move(n);o.position=p;o.dimensions=z;o.face_materials.fill(std::uint16_t(m));d.objects.push_back(std::move(o));return d.objects.back();}
 void repeat(unsigned n,P spacing){d.objects.back().array_count[0]=n;d.objects.back().array_spacing=spacing;}
 void pane(std::string n,P p,float w,float h,unsigned m){auto&o=box(std::move(n),p,{w,.01F,h},m);o.kind=AssetObjectKind::Plane;o.rotation_degrees[0]=90;}
 void frame(float x,float y,float z,float w,float h){
  box("Opening jamb",{x-w/2-.04F,y,z},{.08F,h+.16F,.22F},Frame);repeat(2,{w+.08F,0,0});
  auto&o=box("Opening sill head",{x,y-h/2-.04F,z},{w,.08F,.24F},Frame);o.array_count={1,2,1};o.array_spacing={0,h+.08F,0};
 }
 void sign(std::string n,float x,float y,float z,float w,float h){box(n+" supported casing",{x,y,z},{w+.20F,h+.20F,.25F},Frame);box(n+" face [retail:sign]",{x,y,z+.14F},{w,h,.03F},Sign);}
 void rotate_from(std::size_t first,int q,float x,float z){for(auto i=first;i<d.objects.size();++i){auto&o=d.objects[i];for(int k=0;k<q;++k){float v=o.position[0];o.position[0]=o.position[2];o.position[2]=-v;o.rotation_degrees[1]+=90;float sp=o.array_spacing[0];o.array_spacing[0]=o.array_spacing[2];o.array_spacing[2]=-sp;std::swap(o.array_count[0],o.array_count[2]);}o.position[0]+=x;o.position[2]+=z;}}
 // Recessed opaque window pockets behind genuine wall apertures. Only visible bays, no whole-floor furniture.
 void elevation(float width,float base,float fh,int floors,int bays,bool restaurant=false){
  float pitch=width/float(bays),ww=pitch-.6F,wh=fh-1.3F;
  const auto grid=[&](unsigned nx,float dx){auto&o=d.objects.back();o.array_count={nx,unsigned(floors),1};o.array_spacing={dx,fh,0};};
  box("Upper bearing sill band",{0,base+.45F,0},{width,.9F,.30F},Wall);grid(1,0);
  box("Upper bearing lintel band",{0,base+fh-.20F,0},{width,.40F,.30F},Wall);grid(1,0);
  for(float x:{-width/2+.15F,width/2-.15F})box("Upper continuous edge pier",{x,base+fh*float(floors)/2,(slot==46||slot==69||slot==74||slot==33)?-.03F:0.F},{.3F,fh*float(floors),.30F},Wall);
  box("Upper continuous aperture pier",{-width/2+pitch,base+fh*float(floors)/2,(slot==46||slot==69||slot==74||slot==33)?-.03F:0.F},{.6F,fh*float(floors),.30F},Wall);repeat(unsigned(bays-1),{pitch,0,0});
  float first=-width/2+pitch/2,hh=wh-.16F,w=ww-.16F,cy=base+.9F+wh/2;
  for(float dx:{-w/2-.04F,w/2+.04F}){box("Opening jamb",{first+dx,cy,.02F},{.08F,hh+.16F,.22F},Frame);grid(unsigned(bays),pitch);}
  for(float dy:{-hh/2-.04F,hh/2+.04F}){box("Opening sill head",{first,cy+dy,.02F},{w,.08F,.24F},Frame);grid(unsigned(bays),pitch);}
  for(int i=0;i<bays;++i){box(restaurant?"Restaurant room proxy [retail:task] [hours:extended]":"Retail room proxy [retail:task] [hours:day]",{first+float(i)*pitch,cy,-.24F},{w,hh,.035F},i%3==0?Dim:Lit);grid(1,0);}
 }

 void roof(float half,float back,float front,float top,bool garden){
  float cz=(front+back)/2,depth=front-back;
  box("Roof closed waterproof deck",{0,top+.10F,cz},{half*2,.20F,depth},Roof);
  for(float z:{front,back})box("Roof parapet and coping",{0,top+.75F,z},{half*2+.3F,1.1F,.30F},Wall);
  for(float x:{-half,half})box("Roof parapet and coping",{x,top+.75F,cz},{.30F,1.1F,depth-.30F},Wall);
  box("Roof lift headhouse",{half-2.4F,top+1.6F,back+3},{3.8F,3.F,4.2F},Wall);
  box("Roof lift headhouse cap",{half-2.4F,top+3.16F,back+3},{4.F,.12F,4.4F},Roof);
  if(far)return;
  box("Detail roof service door",{half-2.4F,top+1.25F,back+5.13F},{1.F,2.3F,.04F},Frame);
  for(float x:{-5.F,-1.5F,2.F}){box("Detail plant bearing curb",{x,top+.25F,back+4},{2.6F,.3F,2.8F},Stone);box("Detail rooftop air handling unit",{x,top+1.3F,back+4},{2.3F,1.8F,2.4F},White);box("Detail rooftop intake grille",{x,top+2.22F,back+4},{1.9F,.04F,1.8F},Dark);}
  if(garden){
   box("Garden supported paved terrace",{0,top+.23F,3.3F},{33,.06F,6.6F},Stone);
   for(float x:{-11.F,11.F}){auto&t=box("Detail garden tree trunk",{x,top+1.9F,5},{.22F,2.8F,.22F},Wood);t.kind=AssetObjectKind::Cylinder;t.segments=8;auto&c=box("Garden tree crown",{x,top+3.7F,5},{2.8F,2.5F,2.8F},Green);c.kind=AssetObjectKind::Sphere;c.segments=8;}
  }
  if(garden){for(float x:{-11.F,0.F,11.F}){box("Garden supported planter",{x,top+.5F,front-3},{4.6F,.8F,2.5F},Stone);box("Garden low shrub crown",{x,top+1.15F,front-3},{4.1F,.7F,2.F},Green);box("Detail garden bench seat",{x,top+.65F,front-5.2F},{2.7F,.12F,.5F},Wood);for(float dx:{-1.F,1.F})box("Detail garden bench support",{x+dx,top+.37F,front-5.2F},{.12F,.44F,.4F},Metal);}}
 }
 void ground(){auto r=layout(slot);float cz=(r.back+r.front)/2,depth=r.front-r.back;
  box("Site continuous supported pavement",{0,.06F,0},{d.growable.footprint_width,.12F,d.growable.footprint_depth},Stone);
  box("Interior flush ground floor",{0,.135F,cz},{2*r.half,.03F,depth},Stone);
  for(float x:{-r.half+((slot==69||slot==74||slot==33)?.18F:.15F),r.half-((slot==69||slot==74||slot==33)?.18F:.15F)})box("Ground structural side wall",{x,2.475F,cz},{.30F,4.65F,depth},Wall);
  // Rear loading door is an opening, with a recessed opaque shutter and lintel.
  const float staff=-r.half+1.4F;
  box("Rear staff outer pier",{-r.half+.45F,2.475F,r.back},{.9F,4.65F,.30F},Wall);
  box("Rear staff and loading separation wall",{(staff+.5F+1)/2,2.475F,r.back},{1-(staff+.5F),4.65F,.30F},Wall);
  box("Rear staff supported lintel",{staff,3.575F,r.back},{1.F,2.45F,.30F},Wall);
  box("Rear service wall right",{(5+r.half)/2,2.475F,r.back},{r.half-5,4.65F,.30F},Wall);
  box("Rear loading lintel",{3,4.35F,r.back},{4,.9F,.30F},Wall);
  box("Rear recessed loading shutter",{3,2.F,r.back+.22F},{4,3.7F,.08F},Metal);
  box("Rear supported loading shelter",{3,4.1F,r.back-1.F},{5,.16F,2.3F},Accent);
  box("Detail loading bollard",{.6F,.66F,r.back-1.8F},{.16F,1.08F,.16F},Metal);repeat(2,{4.8F,0,0});
  box("Rear staff doorway",{staff,1.25F,r.back+.06F},{1.F,2.2F,.04F},Frame);
  box("Ground supported upper floor",{0,4.7F,cz},{2*r.half-.60F,.20F,depth-.30F},Stone);
  box("Ground deep stone fascia",{0,3.9F,r.front},{2*r.half,1.8F,.45F},Wall);
  // Multiple display bays flank a generous principal entry. The bounded route uses its centre.
  for(float x:{-r.half+.3F,-8.F,-2.F,r.half-.3F})box("Ground monumental pier",{x,1.575F,r.front},{.60F,2.85F,.65F},Wall);
  for(float x:{-7.315F,-2.685F})box("Entrance supported door return",{x,1.575F,r.front},{.77F,2.85F,.30F},Wall);
  frame(-5,1.575F,r.front,3.7F,2.85F);
  pane("Entrance parked sliding leaf [retail:trading]",{-7.65F,1.575F,r.front-.2F},1.8F,2.80F,Glass);
  pane("Entrance closed sliding leaves [retail:closed]",{-5,1.575F,r.front-.05F},3.68F,2.80F,Glass);
  for(auto range:std::array<std::array<float,2>,2>{{{-r.half+.6F,-8.3F},{-1.7F,r.half-.6F}}}){
   float w=range[1]-range[0],x=(range[0]+range[1])/2;
   box("Display stone sill",{x,.40F,r.front},{w,.5F,.30F},Wall);frame(x,1.82F,r.front,w-.16F,2.16F);pane("Display clear glazing",{x,1.82F,r.front-.05F},w-.16F,2.16F,Glass);
   box("Display lowered blind [retail:closed]",{x,1.82F,r.front-.30F},{w-.16F,2.16F,.035F},White);
  }
  box("Entrance deep cantilever canopy",{-5,3.15F,r.front+1.2F},{7.2F,.24F,2.9F},Accent);
  for(float x:{-8.3F,-1.7F})box("Entrance canopy bearing pier",{x,1.64F,r.front+2.25F},{.26F,3.0F,.26F},Stone);
  box("Common entrance low security light",{-5,3.01F,r.front+1.4F},{1.6F,.035F,.18F},Lamp);
  box("Ground continuous flush approach",{-5,.135F,(r.front+d.growable.footprint_depth/2)/2},{4.0F,.03F,d.growable.footprint_depth/2-r.front},Stone);
  box(slot==13?"Interior task fixture [retail:task] [hours:always]":"Interior task fixture [retail:task]",{-5,3.4F,6},{.22F,.06F,1.6F},Lamp);
  box(slot==13?"Interior hotel reception counter [hours:always]":"Interior service counter",{-7,.72F,-1.5F},{1.7F,1.14F,1.2F},Wood);
  box("Interior service counter top",{-7,1.31F,-1.5F},{1.85F,.05F,1.3F},Stone);
  for(float x:{0.F,4.F,8.F}){if(slot==13 || slot==74){box(slot==74?"Interior Koyo waiting sofa base [hours:night]":"Interior hotel lounge sofa base [hours:always]",{x,.36F,5.8F},{2.7F,.42F,1.2F},Wood);box(slot==74?"Interior Koyo waiting sofa backrest [hours:night]":"Interior hotel lounge backrest [hours:always]",{x,.91F,5.25F},{2.7F,.7F,.17F},Accent);}else{box("Interior supported display plinth",{x,.6F,5.8F},{2.7F,.9F,1.2F},Stone);box("Interior display merchandise",{x,1.38F,5.8F},{1.5F,.65F,.70F},slot==60?Dark:Accent);}}
  if(slot==60)for(float x:{0.F,4.F,8.F})box("Interior display television screen [retail:sales]",{x,1.38F,6.16F},{1.36F,.51F,.015F},Lit);
  box("Interior limited sales backing",{3.5F,1.6F,2.5F},{12,2.9F,.18F},White);
  for(int i=0;i<4;++i){float x=(slot==13?-15.F:8.5F)+float(i)*.65F,z=r.front+3.6F;
   box("Detail cycle rack grounded",{x,.22F,z},{.12F,.20F,1.6F},Metal);
   for(float dz:{-.5F,.5F}){auto&o=box("Detail bicycle wheel",{x,.49F,z+dz},{.62F,.06F,.62F},Dark);o.kind=AssetObjectKind::Cylinder;o.rotation_degrees[2]=90;o.segments=12;}
   auto&o=box("Detail bicycle diagonal frame",{x,.67F,z},{.045F,.7F,.045F},Accent);o.rotation_degrees[0]=45;
   box("Detail bicycle handlebar",{x,1.1F,z+.45F},{.42F,.035F,.035F},Metal);
  }
  float coreTop=slot==33?17.4F:slot==69?34.2F:slot==74?55.2F:slot==13?67.2F:slot==46?31.2F:slot==76?36.6F:slot==32?61.3F:slot==60?36.1F:34.8F;
  box(slot==32?"Rear grounded service riser":"Rear grounded escape core",{slot==13?14.F:slot==69?-2.F:r.half-2,(coreTop+.15F)/2,slot==13?r.back+.2F:(slot==46||slot==76||slot==69||slot==74||slot==33)?r.back-.65F:r.back-.8F},{3,coreTop-.15F,slot==13?4.F:(slot==46||slot==76||slot==69||slot==74||slot==33)?1.6F:1.3F},Wall);
  box(slot==32?"Detail rear service access":"Detail rear escape exit",{slot==13?14.F:slot==69?-2.F:r.half-2,1.25F,slot==13?r.back-1.82F:r.back-1.48F},{1.05F,2.2F,.035F},Frame);
 }
 AssetDocument finish(){for(unsigned p=0;p<3;++p){auto w=d.materials[Wall],a=d.materials[Accent];if(p==1){w.base_color={.77F,.78F,.71F,1};a.base_color={.27F,.35F,.40F,1};}if(p==2){w.base_color={.74F,.66F,.53F,1};a.base_color={.40F,.26F,.19F,1};}d.appearances.push_back({"finish-"+std::to_string(p),"Wall and architectural accent "+std::to_string(p),p?1.F:6.F,{{Wall,w},{Accent,a}}});}return std::move(d);}
};
void department(Builder& b){
 if(!b.far)b.ground();
 if(b.far){b.box("Department sealed retail mass",{0,16.7F,-3},{38,33.1F,22},Builder::Wall);b.box("Department stone base",{0,2.5F,-3},{38.3F,4.7F,22.3F},Builder::Accent);b.box("Department restaurant crown",{0,33.F,-3},{34,4.F,20},Builder::Accent);b.box("Garden silhouette",{0,35.5F,4},{27,1,2},Builder::Green);b.box("Department roof",{0,35.15F,-3},{38,.3F,22},Builder::Roof);b.box("Department headhouse",{13,36.7F,-9},{4,3,4},Builder::Wall);for(float x:{-11.F,11.F})b.box("Garden tree silhouette",{x,37.5F,5},{2.8F,4.5F,2.8F},Builder::Green);return;}
 // Six opaque sales floors; only mezzanine and restaurant need window pockets.
 b.box("Department deep sales block",{0,17.1F,-3},{38,24.6F,22},Builder::Wall);
 for(float y:{5.F,9.1F,13.2F,17.3F,21.4F,25.5F,29.6F}){
  for(float z:{8.22F,-14.22F})b.box("Department wraparound cornice",{0,y,z},{38.4F,.24F,.48F},Builder::Stone);
  for(float x:{-19.22F,19.22F})b.box("Department wraparound cornice",{x,y,-3},{.48F,.24F,22.F},Builder::Stone);
 }
 for(float x:{-17.F,-12.8F,-8.6F,-4.3F,0.F,4.3F,8.6F,12.8F,17.F})b.box("Department tall limestone fin",{x,17.1F,8.32F},{.5F,24.2F,.38F},Builder::Stone);
 for(int q=0;q<4;++q){auto start=b.d.objects.size();b.elevation(q%2?22.F:38.F,29.6F,5.2F,1,q%2?4:7,true);b.rotate_from(start,q,q==1?19.F:q==3?-19.F:0.F,q==0?8.F:q==2?-14.F:-3.F);}
 b.box("Department restaurant supported floor",{0,29.5F,-3},{37.4F,.2F,21.4F},Builder::Stone);
 b.roof(19,-14,8,34.8F,true);
 b.sign("Grand department identity",0,4.05F,8.48F,23.F,1.1F);
 b.sign("Grand department upper crest",0,26.7F,8.65F,13.F,1.5F);
}
void tower(Builder& b){
 if(b.far){b.box("Galleria sealed podium",{0,7.F,-2},{24,13.7F,20},Builder::Wall);b.box("Galleria stepped upper tower",{0,36.8F,-3},{18,46,16},Builder::Wall);b.box("Galleria restaurant crown",{0,59.4F,-3},{18,3.8F,16},Builder::Accent);b.box("Galleria enclosed deck",{13,6.4F,2},{5,3.2F,4},Builder::Accent);b.box("Galleria roof",{0,61.4F,-3},{18,.2F,16},Builder::Roof);b.box("Galleria headhouse",{6.6F,62.9F,-8},{3.8F,3,4},Builder::Wall);return;}
 b.ground();
 b.box("Galleria closed lower sales volume",{0,9.3F,-2},{24,9.F,20},Builder::Wall);
 for(float y:{5.F,9.4F,13.8F}){for(float z:{8.2F,-12.2F})b.box("Galleria podium belt",{0,y,z},{24.4F,.25F,.45F},Builder::Accent);for(float x:{-12.2F,12.2F})b.box("Galleria podium belt",{x,y,-2},{.45F,.25F,20},Builder::Accent);}
 // 13 upper levels: office-like retail bays, final two are restaurant circuit.
 for(int q=0;q<4;++q){auto start=b.d.objects.size();b.elevation(q%2?16.F:18.F,14.F,3.5F,11,q%2?3:4);b.elevation(q%2?16.F:18.F,52.5F,4.4F,2,q%2?3:4,true);b.rotate_from(start,q,q==1?9.F:q==3?-9.F:0.F,q==0?5.F:q==2?-11.F:-3.F);}
 b.roof(9,-11,5,61.3F,false);
 b.box("Galleria terrace floor",{0,13.92F,6.6F},{24,.24F,2.9F},Builder::Roof);
 b.box("Galleria terrace guard",{0,14.6F,8.05F},{24,1.2F,.18F},Builder::Accent);
 // Closed viewing deck within owned lot: no cross-parcel attachment or station navigation.
 b.box("Galleria deck supported floor",{13.5F,4.95F,2},{4.6F,.3F,4},Builder::Stone);
 b.box("Galleria deck roof",{13.5F,8.F,2},{4.6F,.22F,4},Builder::Roof);
 for(float z:{.1F,3.9F}){b.box("Galleria deck sill",{13.5F,5.55F,z},{4.6F,.9F,.20F},Builder::Accent);b.box("Galleria deck glass",{13.5F,6.9F,z},{4.6F,1.8F,.025F},Builder::Glass);}
 b.box("Galleria deck safe closed end",{15.7F,6.5F,2},{.18F,2.9F,4},Builder::Glass);
 for(float z:{.25F,3.75F})b.box("Galleria deck ground bearing column",{14.8F,2.55F,z},{.35F,4.8F,.35F},Builder::Stone);
 b.sign("Galleria identity",1.8F,10.8F,8.48F,16.F,1.8F);
 b.sign("Galleria restaurant directory [hours:extended]",0,58.6F,5.38F,13.F,1.2F);
}
void electronics(Builder& b){
 if(b.far){b.box("Hikari sealed retail mass",{-1,18.2F,-1},{22,36.1F,18},Builder::Wall);b.box("Hikari red advertising fascia",{-1,23,8.2F},{20,12,.3F},Builder::Accent);b.box("Hikari stair tower",{10.5F,18.2F,-1},{3,36.1F,18},Builder::Accent);b.box("Hikari roof",{0,36.4F,-1},{24,.3F,18},Builder::Roof);b.box("Hikari headhouse",{7,38,-6},{4,3,4},Builder::Wall);return;}
 b.ground();
 b.box("Hikari closed sales block",{-1.5F,20.45F,-1},{21,31.3F,18},Builder::Wall);
 for(float y:{4.8F,8.7F,12.6F,16.5F,20.4F,24.3F,28.2F,32.1F,36.F}){
  b.box("Hikari horizontal floor expression",{-1.5F,y,8.22F},{21.2F,.20F,.44F},Builder::Stone);
  b.box("Hikari stair supported landing",{10.5F,y-.09F,-1.55F},{2.8F,.18F,1.F},Builder::Stone);
 }
 for(int flight=0;flight<2;++flight){float x=flight?11.2F:9.8F;for(int j=0;j<12;++j){float z=flight?2.1F-float(j)*.30F:-1.2F+float(j)*.30F;float y=.15F+.19375F*float(j+1)+float(flight)*2.325F;b.box("Detail stair ground supported tread",{x,y-.09F,z},{1.15F,.18F,.32F},Builder::Stone);}}
 b.box("Hikari stair ground half landing",{10.5F,2.385F,2.6F},{2.8F,.18F,1.F},Builder::Stone);
 // Side glazed escape stair has supported treads, continuous landings and guard rails.
 for(int f=0;f<8;++f){float base=4.8F+3.9F*float(f);
  for(int flight=0;flight<2;++flight){float x=flight?11.2F:9.8F;for(int j=0;j<10;++j){float z=flight?1.8F-float(j)*.30F:-.9F+float(j)*.30F;float y=base+.195F*float(j+1)+float(flight)*1.95F;b.box("Detail stair supported tread",{x,y-.09F,z},{1.15F,.18F,.32F},Builder::Stone);}
   auto&o=b.box("Detail stair bearing stringer",{x,base+.975F+float(flight)*1.95F,.45F},{.12F,3.65F,.18F},Builder::Metal);o.rotation_degrees[0]=flight?-57.F:57.F;
  }
  b.box("Hikari stair half landing",{10.5F,base+1.86F,2.3F},{2.8F,.18F,1.0F},Builder::Stone);
  b.box("Hikari stair glass front",{10.5F,base+2.F,8},{2.8F,3.6F,.025F},Builder::Glass);
  b.box("Hikari stair glass side",{11.9F,base+2.F,-1},{.025F,3.6F,18},Builder::Glass);
  b.box("Hikari stair safety guard",{10.5F,base+2.8F,2.77F},{2.8F,1.F,.08F},Builder::Frame);
 }
 for(float x:{9.1F,11.9F})b.box("Hikari stair continuous bearing mullion",{x,20.45F,8},{.14F,31.3F,.2F},Builder::Frame);
 b.roof(12,-10,8,36.1F,false);
 b.sign("Hikari large primary identity",-1.5F,28.F,8.55F,19.F,7.F);
 b.sign("Hikari product directory",-1.5F,17.F,8.55F,19.F,5.F);
 b.sign("Hikari entrance identity",0,4.F,8.48F,20.F,1.F);
}
// Batch2 uses fewer repeated solids: opaque shallow room pockets and bearing bands,
// not full guest-room interiors. Published batch1 builders above remain frozen.
void hotel(Builder& b){
 if(b.far){
  b.box("Hotel banquet podium",{0,6.4F,-2},{38,12.5F,20},Builder::Wall);
  b.box("Hotel guest slab",{4,39.8F,-2},{22,54.8F,16},Builder::Wall);
  b.box("Hotel vertical end accents",{-7.15F,40,-2},{.3F,54.4F,16},Builder::Accent);
  b.box("Hotel supported arrival canopy",{8,3.9F,12},{17,.3F,6},Builder::Accent);
  b.box("Hotel slab roof",{4,67.3F,-2},{22,.2F,16},Builder::Roof);
  b.box("Hotel headhouse",{10,68.7F,-6},{4,2.8F,4},Builder::Wall);return;
 }
 b.ground();
 b.box("Hotel banquet hall supported podium",{0,8.9F,-2},{38,8.2F,20},Builder::Wall);
 b.box("Hotel banquet projecting band",{0,12.77F,-2},{38.4F,.4F,20.4F},Builder::Accent);
 b.box("Hotel podium continuous waterproof roof",{0,13.06F,-2},{38,.12F,20},Builder::Roof);
 for(float x:{-15.F,-11.F,-7.F,-3.F,1.F,5.F,9.F,13.F,17.F}){
  b.box("Hotel banquet window reveal",{x,9.2F,8.22F},{2.5F,3.5F,.20F},Builder::Frame);
  b.box("Hotel banquet room proxy [retail:task] [hours:extended]",{x,9.2F,8.34F},{2.18F,3.16F,.025F},int(x)%3?Builder::Dim:Builder::Lit);
 }
 b.box("Hotel guest slab bearing volume",{4,40.1F,-2},{21.8F,54.2F,15.8F},Builder::Wall);
 for(int q=0;q<4;++q){auto first=b.d.objects.size();float width=q%2?16.F:22.F;int bays=q%2?4:6;float pitch=width/float(bays);
  auto&frame=b.box("Opening hotel recessed frame",{-width/2+pitch/2,14.8F,0},{2.1F,2.2F,.16F},Builder::Frame);
  frame.array_count={unsigned(bays),15,1};frame.array_spacing={pitch,3.6F,0};
  auto&sill=b.box("Opening hotel supported sill",{-width/2+pitch/2,13.65F,.10F},{2.3F,.14F,.35F},Builder::Stone);
  sill.array_count={unsigned(bays),15,1};sill.array_spacing={pitch,3.6F,0};
  for(int phase=0;phase<3;++phase)for(int j=0;j<bays;++j){float x=-width/2+pitch*(float(j)+.5F);int occupied=(j*7+phase*3+q)%9;
   auto&room=b.box(occupied==0?"Hotel room proxy [retail:task] [hours:always]":"Hotel room proxy [retail:task] [hours:night]",{x,14.8F+3.6F*float(phase),.095F},{1.80F,1.95F,.025F},occupied<4?Builder::Lit:Builder::Dim);
   room.array_count={1,5,1};room.array_spacing={0,10.8F,0};
  }
  b.rotate_from(first,q,q==1?15.F:q==3?-7.F:4.F,q==0?6.F:q==2?-10.F:-2.F);
 }
 for(float x:{-7.2F,15.2F})for(float z:{-10.1F,6.1F})b.box("Hotel continuous slab corner pier",{x,40.1F,z},{.4F,54.2F,.4F},Builder::Accent);
 auto roofstart=b.d.objects.size();b.roof(11,-10,6,67.2F,false);b.rotate_from(roofstart,0,4,0);
 b.box("Hotel banquet terrace waterproof deck",{-13.15F,13.15F,-2},{11.2F,.2F,20},Builder::Roof);
 for(float z:{-11.9F,7.9F})b.box("Hotel banquet terrace safe parapet",{-13.15F,13.75F,z},{11.2F,1,.22F},Builder::Accent);
 b.box("Hotel banquet terrace outer parapet",{-18.65F,13.75F,-2},{.22F,1,20},Builder::Accent);
 for(float z:{-6.F,3.F}){b.box("Hotel terrace supported planter",{-13,13.6F,z},{6,.7F,2.4F},Builder::Stone);b.box("Hotel terrace low shrubs",{-13,14.25F,z},{5.6F,.6F,2},Builder::Green);}
 // Arrival lane stays on the right of the public x=-5 aisle; columns never enter it.
 b.box("Hotel port cochere roof",{8,3.95F,12},{17,.3F,6},Builder::Accent);
 for(float x:{.2F,15.8F})for(float z:{10.F,14.F})b.box("Hotel arrival canopy ground column",{x,2.0F,z},{.34F,3.7F,.34F},Builder::Stone);
 b.box("Hotel arrival lane contrasting pavement",{8,.125F,12.8F},{17,.01F,7.4F},Builder::Dark);
 b.box("Common hotel canopy downlight [hours:always]",{8,3.78F,12},{5,.03F,.2F},Builder::Lamp);
 b.sign("Hotel entry identity [hours:always]",-5,4,8.48F,14,1.05F);
 b.sign("Hotel slab crown identity [hours:always]",4,65.9F,6.35F,17,1.1F);
}
void fashion(Builder& b){
 if(b.far){
  b.box("Fashion complete retail base",{0,2.5F,-1.5F},{34,4.7F,19},Builder::Wall);
  b.box("Fashion tall west wing",{-10.5F,18.F,-1.5F},{13,26.4F,19},Builder::Wall);
  b.box("Fashion stepped east wing",{10.5F,15.8F,-1.5F},{13,22,19},Builder::Wall);
  b.box("Fashion opaque atrium silhouette",{0,18,-1.5F},{8,26.4F,19},Builder::Accent);
  b.box("Fashion west roof",{-10.5F,31.3F,-1.5F},{13,.2F,19},Builder::Roof);
  b.box("Fashion east roof",{10.5F,26.9F,-1.5F},{13,.2F,19},Builder::Roof);
  b.box("Fashion parapet crown",{-10.5F,31.8F,-1.5F},{13.3F,1,19.3F},Builder::Accent);
  b.box("Fashion advert panel mass",{-12.5F,19,8.2F},{6.3F,10,.2F},Builder::Accent);return;
 }
 b.ground();
 for(float x:{0.F,4.F,8.F}){auto&head=b.box("Interior fashion display mannequin head",{x,1.99F,5.8F},{.28F,.34F,.28F},Builder::White);head.kind=AssetObjectKind::Sphere;head.segments=8;b.box("Interior fashion display garment",{x,1.57F,5.8F},{.60F,.65F,.35F},Builder::Wood);}
 for(int wing=0;wing<2;++wing){float x=wing?10.5F:-10.5F,top=wing?26.8F:31.2F;int floors=wing?5:6;
  b.box("Fashion wing closed sales volume",{x,(top+4.8F)/2,-1.8F},{13,top-4.8F,18.4F},Builder::Wall);
  auto first=b.d.objects.size();b.elevation(13,4.8F,4.4F,floors,3);b.rotate_from(first,0,x,8);
  first=b.d.objects.size();b.roof(6.5F,-11,8,top,false);b.rotate_from(first,0,x,0);
 }
 b.box("Fashion atrium back wall",{0,18,3.7F},{8,26.4F,.2F},Builder::Dark);
 b.box("Fashion atrium side return",{-3.9F,18,5.9F},{.2F,26.4F,4.4F},Builder::Accent);
 b.box("Fashion atrium side return",{3.9F,18,5.9F},{.2F,26.4F,4.4F},Builder::Accent);
 b.box("Fashion supported atrium roof",{0,31.3F,5.9F},{8.2F,.2F,4.6F},Builder::Roof);
 b.box("Fashion atrium clear front",{0,18,8.10F},{7.7F,26.4F,.025F},Builder::Glass);
 for(float x:{-3.8F,0.F,3.8F})b.box("Fashion atrium continuous mullion",{x,18,8.18F},{.13F,26.4F,.18F},Builder::Frame);
 for(int f=0;f<7;++f){float y=4.8F+4.4F*float(f);b.box("Fashion atrium transom",{0,y,8.18F},{8,.13F,.18F},Builder::Frame);}
 // Only two shallow bridge hints and one supported escalator, no all-floor interiors.
 for(float y:{4.8F,9.2F})b.box("Interior fashion atrium bridge",{0,y-.12F,4.9F},{7.6F,.24F,1.3F},Builder::Stone);
 auto&o=b.box("Interior fashion escalator supported diagonal",{0,6.9F,6.2F},{6.7F,.45F,1.3F},Builder::Metal);o.rotation_degrees[2]=39;
 auto&rail=b.box("Interior fashion escalator side guard",{0,7.45F,6.85F},{6.7F,.8F,.05F},Builder::Frame);rail.rotation_degrees[2]=39;
 b.box("Detail fashion escalator bearing pedestal",{-2.5F,5.3F,6.2F},{.5F,1,.9F},Builder::Stone);
 b.box("Fashion atrium subtle wash [retail:task] [hours:day]",{0,15.F,3.83F},{2.5F,8.F,.025F},Builder::Lit);
 b.sign("Fashion front primary identity",0,4,8.48F,26,1.1F);
 b.sign("Fashion seasonal advertising",-12.5F,19,8.55F,6.3F,10);
 // Original graphic poster built from simple protected color shapes, no external brand bitmap.
 b.box("Fashion poster cream field",{-12.5F,19,8.71F},{5.8F,9.5F,.02F},Builder::White);
 b.box("Fashion poster title band",{-12.5F,16.2F,8.75F},{5.2F,1.6F,.02F},Builder::Dark);
 b.box("Fashion poster inset original graphic",{-12.5F,20.5F,8.735F},{4.3F,4.3F,.02F},Builder::Sign);
 b.box("Fashion east roof garden planter",{10.5F,27.4F,5.5F},{8,1,2},Builder::Stone);
 b.box("Fashion east roof low greenery",{10.5F,28.1F,5.5F},{7.6F,.7F,1.6F},Builder::Green);
}
void cinema(Builder& b){
 if(b.far){
  b.box("Hoshi department lower sales block",{0,11.3F,-2.5F},{36,22.3F,21},Builder::Wall);
  b.box("Hoshi cinema screen one opaque volume",{-7.5F,29.5F,-2.5F},{21,14.2F,21},Builder::Accent);
  b.box("Hoshi cinema screen two opaque volume",{10.5F,28,-2.5F},{15,11.2F,21},Builder::Accent);
  b.box("Hoshi cinema roof one",{-7.5F,36.7F,-2.5F},{21,.2F,21},Builder::Roof);
  b.box("Hoshi cinema roof two",{10.5F,33.7F,-2.5F},{15,.2F,21},Builder::Roof);
  b.box("Hoshi marquee silhouette",{-5,3.8F,9.4F},{12,.5F,3.2F},Builder::Accent);
  b.box("Hoshi front poster rhythm",{-3,12,8.2F},{25,6,.2F},Builder::Accent);return;
 }
 b.ground();
 b.box("Hoshi department deep sales floors",{0,13.6F,-2.5F},{36,17.6F,21},Builder::Wall);
 for(float y:{5.F,9.2F,13.6F,18.F,22.4F}){b.box("Hoshi department horizontal cornice",{0,y,8.23F},{36.4F,.23F,.45F},Builder::Stone);for(float x:{-18.12F,18.12F})b.box("Hoshi department side floor band",{x,y,-2.5F},{.25F,.23F,21},Builder::Stone);}
 // Cinema foyer band below two opaque acoustic halls; lower department remains a department store.
 for(float x:{-15.F,-10.F,-5.F,0.F,5.F,10.F,15.F}){
  b.box("Opening cinema foyer frame",{x,20.1F,8.27F},{4.2F,3.1F,.16F},Builder::Frame);
  b.box("Cinema foyer room proxy [retail:task] [hours:extended]",{x,20.1F,8.38F},{3.85F,2.8F,.02F},int(x)%3?Builder::Lit:Builder::Dim);
 }
 b.box("Hoshi cinema acoustically closed screen one",{-7.5F,29.5F,-2.5F},{21,14.2F,21},Builder::Accent);
 b.box("Hoshi cinema acoustically closed screen two",{10.5F,28,-2.5F},{15,11.2F,21},Builder::Accent);
 for(int j=0;j<18;++j)b.box("Hoshi cinema shallow acoustic facade rib",{-17.5F+2.F*float(j),28.F,8.12F},{.09F,10.8F,.24F},Builder::Frame);
 auto first=b.d.objects.size();b.roof(10.5F,-13,8,36.6F,false);b.rotate_from(first,0,-7.5F,0);
 first=b.d.objects.size();b.roof(7.5F,-13,8,33.6F,false);b.rotate_from(first,0,10.5F,0);
 b.sign("Hoshi department entry identity [hours:day]",2,4,8.48F,28,1.1F);
 b.sign("Hoshi cinema upper identity [hours:extended]",-7.5F,29.8F,8.42F,17,2.4F);
 b.box("Cinema entrance marquee supported cap",{-5,3.8F,9.45F},{12,.4F,3.4F},Builder::Accent);
 b.box("Cinema evening entrance marquee [retail:sign] [hours:extended]",{-5,3.82F,11.18F},{11.5F,.3F,.04F},Builder::Lamp);
 for(int j=0;j<3;++j){float x=-12.F+9.F*float(j);b.sign("Cinema original poster frame [hours:extended]",x,12,8.55F,5.5F,6);
  b.box("Cinema poster protected paper",{x,12,8.71F},{5.15F,5.65F,.02F},Builder::White);
  b.box("Cinema poster title band",{x,10.1F,8.75F},{4.9F,1.2F,.02F},Builder::Dark);
  auto&o=b.box("Cinema original abstract poster art",{x,12.8F,8.735F},{3.5F,2.8F,.02F},j==1?Builder::Sign:Builder::Dark);o.rotation_degrees[2]=float(j-1)*12;
 }
}

// Batch3: the department keeps a stepped rear court, and the entertainment
// tower combines separately timed shallow room pockets, not whole-floor interiors.
void showa_department(Builder& b){
 if(b.far){
  b.box("Showa department grounded base",{0,2.475F,-3},{38,4.65F,22},Builder::Wall);
  b.box("Showa original main block",{-7,19.5F,-3},{24,29.4F,22},Builder::Wall);
  b.box("Showa later annex",{12,15.3F,.5F},{14,21,15},Builder::Accent);
  b.box("Showa main waterproof crown",{-7,34.3F,-3},{24,.2F,22},Builder::Roof);
  b.box("Showa annex waterproof crown",{12,25.9F,.5F},{14,.2F,15},Builder::Roof);
  b.box("Showa rear court roof",{12,4.9F,-10.5F},{14,.2F,7},Builder::Roof);
  b.box("Showa main headhouse",{-.5F,35.8F,-9},{4,3,4},Builder::Wall);
  b.box("Showa annex headhouse",{15,27.3F,-3},{3,2.8F,3},Builder::Accent);return;
 }
 b.ground();
 b.box("Showa tiled main sales block",{-7,17.4F,-3},{24,25.2F,22},Builder::Wall);
 b.box("Showa later annex opaque sales block",{12,15.3F,.5F},{14,21,15},Builder::Accent);
 for(int f=0;f<=6;++f){float y=4.8F+4.2F*float(f);
  b.box("Showa main projecting horizontal cornice",{-7,y,8.25F},{24,.24F,.48F},Builder::Stone);
  b.box("Showa main rear cornice",{-7,y,-14.24F},{24,.24F,.46F},Builder::Stone);
  b.box("Showa main west return cornice",{-19.24F,y,-3},{.46F,.24F,22},Builder::Stone);
 }
 for(float x:{-17.8F,-13.8F,-9.8F,-5.8F,-1.8F,3.F})b.box("Showa tiled facade narrow vertical pilaster",{x,17.4F,8.12F},{.32F,24.9F,.23F},Builder::Accent);
 // Main restaurant floor has actual apertures; closed retail below stays economical.
 for(int q=0;q<4;++q){auto first=b.d.objects.size();b.elevation(q%2?22.F:24.F,30.F,4.2F,1,q%2?4:5,true);b.rotate_from(first,q,q==1?5.F:q==3?-19.F:-7.F,q==0?8.F:q==2?-14.F:-3.F);}
 for(int f=0;f<5;++f){float y=6.9F+4.2F*float(f);
  b.box("Showa annex shallow recessed ribbon frame",{12,y,8.21F},{12,2.1F,.14F},Builder::Frame);
  b.box("Showa annex retail room proxy [retail:task] [hours:day]",{12,y,8.3F},{11.7F,1.85F,.025F},f%2?Builder::Dim:Builder::Lit);
  b.box("Showa annex supported horizontal visor",{12,y+1.18F,8.42F},{13,.16F,.9F},Builder::Stone);
 }
 // Ground-level court forecourt keeps a public open area in the successor lot.
 for(float x:{5.F,15.F}){b.box("Showa court grounded planter",{x,.55F,15},{5,.8F,2.5F},Builder::Stone);b.box("Showa court low greenery",{x,1.2F,15},{4.5F,.6F,2},Builder::Green);}
 b.box("Detail Showa court bench seat",{10,.58F,13.6F},{3,.12F,.55F},Builder::Wood);
 for(float x:{8.8F,11.2F})b.box("Detail Showa court bench support",{x,.335F,13.6F},{.15F,.37F,.45F},Builder::Metal);
 b.box("Showa annex distinct expansion joint",{5.12F,15.3F,8.35F},{.16F,21,.2F},Builder::Dark);
 auto first=b.d.objects.size();b.roof(12,-14,8,34.2F,false);b.rotate_from(first,0,-7,0);
 first=b.d.objects.size();b.roof(7,-7,8,25.8F,false);b.rotate_from(first,0,12,0);
 b.box("Showa rear court continuous roof",{12,4.9F,-10.5F},{14,.2F,7},Builder::Roof);
 b.box("Showa rear court safe back parapet",{12,5.6F,-13.85F},{14,1.2F,.3F},Builder::Wall);
 b.box("Showa rear court safe side parapet",{18.85F,5.6F,-10.5F},{.3F,1.2F,7},Builder::Wall);
 // Supported rooftop water tank and screened plant identify a long-lived store.
 b.box("Detail Showa tank bearing plinth",{-12,34.5F,-7},{4.2F,.4F,4.2F},Builder::Stone);
 for(float x:{-13.5F,-10.5F})for(float z:{-8.5F,-5.5F})b.box("Detail Showa tank steel support",{x,35.55F,z},{.18F,1.7F,.18F},Builder::Metal);
 b.box("Detail Showa supported water tank",{-12,37.5F,-7},{3.7F,2.2F,3.7F},Builder::White);
 b.box("Detail Showa tank safe top cap",{-12,38.64F,-7},{3.8F,.08F,3.8F},Builder::Metal);
 b.sign("Showa department entrance identity [hours:day]",-5,4,8.48F,22,1.05F);
 b.sign("Showa department landmark plaque [hours:day]",-7,22.F,8.48F,16,3.4F);
 b.sign("Showa restaurant floor identity [hours:extended]",-7,32.3F,8.50F,18,1.F);
}
void entertainment(Builder& b){
 if(b.far){
  b.box("Koyo grounded lobby podium",{0,2.475F,-1},{24,4.65F,18},Builder::Wall);
  b.box("Koyo tenant tower sealed mass",{0,30.F,-1},{24,50.4F,18},Builder::Wall);
  b.box("Koyo vertical directory mass",{8.7F,30.F,8.35F},{4.9F,49.8F,.4F},Builder::Sign);
  b.box("Koyo upper entertainment crown",{0,53.F,-1},{24.3F,4.4F,18.3F},Builder::Accent);
  b.box("Koyo waterproof roof",{0,55.35F,-1},{24,.2F,18},Builder::Roof);
  b.box("Koyo lift headhouse",{8,56.8F,-6},{4,3,4},Builder::Wall);return;
 }
 b.ground();
 b.box("Koyo closed deep tenant floors",{0,30.F,-1.2F},{23.8F,50.4F,17.6F},Builder::Wall);
 // Front and left room pockets: each floor retains a dark bay and independent hours.
 for(int f=0;f<12;++f){float y=6.9F+4.2F*float(f);bool late=f>=7;
  b.box("Koyo projecting supported floor band",{0,y-2.1F,8.25F},{24,.20F,.50F},Builder::Stone);
  for(int q:{0,3}){auto first=b.d.objects.size();int bays=q?3:4;float width=q?18.F:17.F;
   for(int j=0;j<bays;++j){float x=-width/2+(float(j)+.5F)*width/float(bays);
    b.box("Opening Koyo shallow sash",{x,y,0},{width/float(bays)-.45F,2.85F,.16F},Builder::Frame);
    b.box(late?"Koyo karaoke room proxy [retail:task] [hours:night]":"Koyo restaurant room proxy [retail:task] [hours:extended]",{x,y,.10F},{width/float(bays)-.7F,2.58F,.025F},(j+f)%4==0?Builder::Dim:Builder::Lit);
   }b.rotate_from(first,q,q?-12.F:-3.F,q?-1.F:8.08F);
  }
  b.sign(late?"Koyo floor directory [hours:night]":"Koyo floor directory [hours:extended]",8.7F,y,8.6F,4.6F,2.95F);
  b.d.objects.back().face_materials.fill(std::uint16_t(15+f%3));
 }
 // One shopfront proxy through the ground glazing; all upper floors remain shallow.
 b.box("Interior Koyo menu stand",{3,1.F,6.2F},{.6F,1.7F,.25F},Builder::Frame);
 b.roof(12,-10,8,55.2F,false);
 b.sign("Koyo entrance shared directory [hours:night]",0,4,8.48F,21,1.05F);
 b.sign("Koyo crown karaoke identity [hours:night]",-3,53.1F,8.6F,16,2.7F);
 // Small grounded tenant directory stays clear of the x=-5 reserved entrance path.
 b.box("Detail Koyo pavement directory support",{-10.6F,.9F,11.6F},{.14F,1.5F,.14F},Builder::Metal);
 b.sign("Detail Koyo pavement directory [hours:night]",-10.6F,1.5F,11.6F,1.7F,1.2F);
}
// Final pair: market terraces and a dedicated narrow lot; no stretched broad-shop ground floor.
void civic_market(Builder& b){
 if(b.far){
  b.box("Civic market podium",{0,8.775F,-3},{40,17.25F,22},Builder::Wall);
  b.box("Civic second terrace mass",{-3,25.8F,-3},{30,16.8F,18},Builder::Wall);
  b.box("Civic upper terrace mass",{-6,40.5F,-3},{20,12.6F,14},Builder::Wall);
  b.box("Civic podium terrace roof",{0,17.5F,-3},{40,.2F,22},Builder::Roof);
  b.box("Civic second terrace roof",{-3,34.3F,-3},{30,.2F,18},Builder::Roof);
  b.box("Civic upper roof",{-6,46.9F,-3},{20,.2F,14},Builder::Roof);
  b.box("Civic lift headhouse",{.5F,48.4F,-7},{4,3,4},Builder::Wall);
  b.box("Civic plaza canopy",{10,3.4F,13},{12,.25F,4},Builder::Accent);
  b.box("Civic terrace planting silhouette",{16,18.1F,2},{5,1,3},Builder::Green);return;
 }
 b.ground();
 b.box("Civic podium closed market floors",{0,11.1F,-3},{40,12.6F,22},Builder::Wall);
 for(float y:{4.8F,9.F,13.2F,17.4F})b.box("Civic podium supported cornice",{0,y,8.24F},{40,.2F,.48F},Builder::Stone);
 for(float x:{-17.F,-12.F,-7.F,-2.F,3.F,8.F,13.F,18.F}){
  b.box("Opening Civic market mezzanine frame",{x,7.0F,8.24F},{4.1F,2.8F,.16F},Builder::Frame);
  b.box("Civic market room proxy [retail:task] [hours:day]",{x,7.0F,8.34F},{3.8F,2.5F,.02F},int(x)%3?Builder::Lit:Builder::Dim);
 }
 for(int tier=0;tier<2;++tier){float half=tier?10.F:15.F,cx=tier?-6.F:-3.F,base=tier?34.2F:17.4F,back=tier?-10.F:-12.F,front=tier?4.F:6.F;int floors=tier?3:4;
  // Only shallow apertures around the upper volume; no interior floor fit-out.
  for(int q=0;q<4;++q){auto first=b.d.objects.size();b.elevation(q%2?front-back:half*2,base,4.2F,floors,q%2?3:tier?4:6,true);b.rotate_from(first,q,q==1?cx+half:q==3?cx-half:cx,q==0?front:q==2?back:-3);}
  auto first=b.d.objects.size();b.roof(half,back,front,base+4.2F*float(floors),false);b.rotate_from(first,0,cx,0);
  if(tier==0){b.d.objects.erase(std::remove_if(b.d.objects.begin()+std::ptrdiff_t(first),b.d.objects.end(),[](const auto&o){return o.name=="Detail plant bearing curb" || o.name=="Detail rooftop air handling unit" || o.name=="Detail rooftop intake grille";}),b.d.objects.end());for(std::size_t i=0;i<b.d.objects.size();++i)b.d.objects[i].id=std::uint32_t(i+1);}
 }
 b.box("Civic podium waterproof terrace",{0,17.5F,-3},{40,.2F,22},Builder::Roof);
 for(float z:{-13.9F,7.9F})b.box("Civic podium terrace safe parapet",{0,18.1F,z},{40,1,.22F},Builder::Stone);
 for(float x:{-19.9F,19.9F})b.box("Civic podium terrace side parapet",{x,18.1F,-3},{.22F,1,22},Builder::Stone);
 for(float y:{17.4F,34.2F}){float x=y<20?16.F:8.F;
  b.box("Civic terrace supported planter",{x,y+.55F,2},{5,.7F,3},Builder::Stone);b.box("Civic terrace low shrub crown",{x,y+1.2F,2},{4.6F,.6F,2.6F},Builder::Green);
 }
 // Public market forecourt stays on the right of the x=-5 indoor approach.
 b.box("Civic plaza supported market canopy",{10,3.4F,13},{12,.25F,4},Builder::Accent);
 for(float x:{4.3F,15.7F})for(float z:{11.3F,14.7F})b.box("Civic plaza canopy column",{x,1.7F,z},{.20F,3.16F,.20F},Builder::Stone);
 for(float x:{6.F,10.F,14.F}){b.box("Detail Civic market stall grounded table",{x,.65F,12},{2.5F,1.06F,1.2F},Builder::Wood);b.box("Detail Civic daytime produce crate [retail:trading] [hours:day]",{x,1.32F,12},{2,.28F,.9F},Builder::Green);}
 b.box("Civic plaza low planting bed",{15,.52F,19},{10,.8F,2.3F},Builder::Stone);b.box("Civic plaza low planting crown",{15,1.15F,19},{9.6F,.6F,1.9F},Builder::Green);
 b.box("Detail Civic plaza bench seat",{2,.58F,18},{3,.12F,.55F},Builder::Wood);for(float x:{.8F,3.2F})b.box("Detail Civic plaza bench grounded support",{x,.32F,18},{.15F,.40F,.45F},Builder::Metal);
 b.sign("Civic market main identity [hours:day]",0,4,8.48F,27,1.05F);
 b.sign("Civic upper dining identity [hours:extended]",-6,45.F,4.4F,17,1.1F);
 b.sign("Civic market hall identity [hours:day]",2,14.6F,8.5F,25,1.8F);
}
void narrow_tenant(Builder& b){
 if(b.far){
  b.box("Ekimae narrow sealed tower",{0,21.675F,-1},{8,43.05F,12},Builder::Wall);
  b.box("Ekimae external stair silhouette",{5.2F,21.675F,-2.6F},{2.25F,43.05F,4.7F},Builder::Dark);
  b.box("Ekimae blade directory silhouette",{4.3F,22,5.65F},{.3F,34,1.2F},Builder::Sign);
  b.box("Ekimae narrow roof",{0,43.3F,-1},{8,.2F,12},Builder::Roof);
  b.box("Ekimae headhouse",{1.6F,44.6F,-4},{3,2.8F,3},Builder::Wall);
  b.box("Ekimae entrance canopy",{-1,2.9F,5.8F},{2.5F,.18F,1.7F},Builder::Accent);return;
 }
 b.box("Site continuous supported pavement",{0,.06F,0},{14,.12F,20},Builder::Stone);
 b.box("Interior flush ground floor",{0,.135F,-1},{8,.03F,12},Builder::Stone);
 for(float x:{-3.82F,3.82F})b.box("Ground narrow side wall",{x,1.875F,-1},{.30F,3.45F,12},Builder::Wall);
 b.box("Ground narrow left entry wall",{-2.95F,1.475F,5},{2.1F,2.65F,.3F},Builder::Wall);
 b.box("Ground narrow entry return",{.05F,1.475F,5},{.30F,2.65F,.3F},Builder::Wall);
 b.box("Ground narrow east pier",{3.8F,1.475F,5},{.35F,2.65F,.35F},Builder::Wall);
 b.box("Ground narrow fascia",{0,3.2F,5},{8,.8F,.35F},Builder::Wall);
 b.frame(-1,1.475F,5,1.8F,2.65F);
 b.pane("Entrance narrow parked leaf [retail:trading]",{-2.4F,1.475F,4.8F},.85F,2.6F,Builder::Glass);
 b.pane("Entrance narrow closed leaves [retail:closed]",{-1,1.475F,4.96F},1.78F,2.6F,Builder::Glass);
 b.box("Display narrow stone sill",{1.95F,.40F,5},{3.5F,.5F,.3F},Builder::Wall);
 b.frame(1.95F,1.78F,5,3.25F,2.05F);b.pane("Display narrow clear glazing",{1.95F,1.78F,4.94F},3.25F,2.05F,Builder::Glass);
 b.box("Display narrow closed blind [retail:closed]",{1.95F,1.78F,4.75F},{3.25F,2.05F,.025F},Builder::White);
 b.box("Ground narrow flush approach",{-1,.135F,7.5F},{2.1F,.03F,5},Builder::Stone);
 b.box("Entrance narrow cantilever canopy",{-1,2.95F,5.8F},{2.5F,.18F,1.7F},Builder::Accent);
 b.box("Common narrow security luminaire",{-1,2.84F,5.5F},{.7F,.025F,.13F},Builder::Lamp);
 b.box("Interior narrow task fixture [retail:task]",{-1,2.85F,0},{.25F,.06F,.8F},Builder::Lamp);
 b.box("Interior narrow service counter",{-2.7F,.72F,-1.5F},{1.2F,1.14F,.9F},Builder::Wood);
 b.box("Interior narrow counter top",{-2.7F,1.31F,-1.5F},{1.3F,.05F,1.F},Builder::Stone);
 b.box("Interior narrow shop display",{2,1.05F,3.5F},{1.3F,1.8F,.6F},Builder::Wood);
 // Clear rear delivery and staff ports; small lot uses hand-cart deliveries, not a truck bay.
 for(auto r:std::array<std::array<float,2>,3>{{{-4,-3.15F},{-2.25F,1},{3,4}}})b.box("Rear narrow service wall",{(r[0]+r[1])/2,1.875F,-7},{r[1]-r[0],3.45F,.3F},Builder::Wall);
 b.box("Rear narrow supported lintel",{0,3.F,-7},{8,1.2F,.3F},Builder::Wall);
 b.box("Rear narrow staff doorway",{-2.7F,1.25F,-6.92F},{.9F,2.2F,.04F},Builder::Frame);
 b.box("Rear narrow loading shutter",{2,1.3F,-6.9F},{2,2.3F,.05F},Builder::Metal);
 b.box("Rear narrow loading shelter",{2,2.7F,-7.5F},{2.3F,.15F,1.3F},Builder::Accent);
 b.box("Ekimae narrow bearing volume",{0,23.4F,-1.1F},{7.8F,39.6F,11.7F},Builder::Wall);
 for(int f=0;f<11;++f){float y=5.4F+3.6F*float(f);bool late=f>=7;
  b.box("Ekimae front supported floor band",{0,y-1.8F,5.18F},{8,.18F,.40F},Builder::Stone);
  for(float x:{-2.F,1.7F}){b.box("Opening narrow tenant sash",{x,y,5.02F},{3.1F,2.35F,.16F},Builder::Frame);b.box(late?"Ekimae upper bar room proxy [retail:task] [hours:night]":"Ekimae tenant room proxy [retail:task] [hours:extended]",{x,y,5.12F},{2.85F,2.1F,.025F},(f+int(x))%3==0?Builder::Dim:Builder::Lit);}
  b.sign(late?"Ekimae floor board [hours:night]":"Ekimae floor board [hours:extended]",0,y+1.35F,5.35F,6.7F,.70F);
 }
 // Supported two-flight steel stair, 0.95m tread width; Near treads/strings,
 // Compact keeps landings, outer guard planes and continuous bearing columns.
 for(float x:{4.15F,6.28F})for(float z:{-4.9F,-.3F})b.box("Ekimae exterior stair bearing column",{x,21.66F,z},{.16F,43.08F,.16F},Builder::Metal);
 for(int f=0;f<12;++f){float base=f?3.6F*float(f):.15F,rise=f?3.6F:3.45F;
  for(int flight=0;flight<2;++flight){float x=flight?5.76F:4.67F;
   for(int j=0;j<10;++j){float z=flight?-1.15F-.30F*float(j):-3.85F+.30F*float(j);float top=base+rise*.5F*float(flight)+rise*.05F*float(j+1);b.box("Detail Ekimae supported stair tread",{x,top-.08F,z},{.95F,.16F,.31F},Builder::Stone);}
   auto&o=b.box("Detail Ekimae stair bearing stringer",{x,base+rise*(flight?.75F:.25F),-2.5F},{.10F,3.5F,.16F},Builder::Metal);o.rotation_degrees[0]=flight?-59.F:59.F;
  }
  b.box("Ekimae stair supported half landing",{5.2F,base+rise*.5F-.08F,-.65F},{2.1F,.16F,.9F},Builder::Stone);
  b.box("Ekimae stair supported floor landing",{5.06F,base+rise-.08F,-4.4F},{2.44F,.16F,.9F},Builder::Stone);
  for(int flight=0;flight<2;++flight){auto& rail=b.box("Detail Ekimae stair continuous handrail",{flight?6.29F:4.13F,base+rise*(flight?.75F:.25F)+1.05F,-2.5F},{.06F,3.5F,.06F},Builder::Frame);rail.rotation_degrees[0]=flight?-59.F:59.F;}
  b.box("Detail Ekimae stair supported baluster",{6.29F,base+rise*.55F+.55F,-1.15F},{.06F,1.1F,.06F},Builder::Frame);b.repeat(3,{0,rise*.225F,-1.35F});
  for(float z:{-.16F,-4.87F})b.box("Ekimae landing safety guard",{5.2F,base+(z>-1?rise*.5F:rise)+.55F,z},{2.1F,1.1F,.06F},Builder::Frame);
  b.box("Detail Ekimae stair access doorway",{f?3.92F:3.99F,base+1.1F,-4.4F},{.04F,2.2F,.9F},Builder::Frame);
 }
 b.box("Ekimae narrow roof",{0,43.3F,-1},{8,.2F,12},Builder::Roof);
 for(float z:{-7.F,5.F})b.box("Ekimae narrow parapet",{0,43.95F,z},{8.25F,1.1F,.22F},Builder::Wall);
 for(float x:{-4.F,4.F})b.box("Ekimae narrow parapet",{x,43.95F,-1},{.22F,1.1F,12},Builder::Wall);
 b.box("Ekimae headhouse",{1.6F,44.6F,-4},{3,2.8F,3},Builder::Wall);
 b.box("Detail Ekimae plant support",{-2,43.55F,-3},{1.8F,.3F,2},Builder::Stone);b.box("Detail Ekimae supported roof plant",{-2,44.3F,-3},{1.6F,1.2F,1.8F},Builder::White);
 // Blade sign brackets bolt to the east facade; lot retains a narrow service gap.
 for(float y:{10.F,26.F,39.F})b.box("Detail Ekimae blade bracket",{4.2F,y,5.65F},{.55F,.12F,1.2F},Builder::Metal);
 b.box("Ekimae blade sign casing",{4.4F,24.F,5.75F},{.22F,32.F,1.3F},Builder::Frame);
 b.box("Ekimae blade sign face [retail:sign] [hours:extended]",{4.4F,24.F,6.42F},{.24F,31.5F,.04F},Builder::Sign);
 for(float x:{4.28F,4.52F})b.box("Ekimae illuminated blade broad face [retail:sign] [hours:extended]",{x,24,5.75F},{.02F,31.5F,1.1F},Builder::Sign);
 b.sign("Ekimae shared entrance identity [hours:extended]",0,3.23F,5.24F,7.5F,.58F);
 b.box("Detail Ekimae grounded cycle rack",{-3.1F,.22F,7.5F},{.18F,.20F,1.6F},Builder::Metal);
 for(float z:{7.F,8.F}){auto& wheel=b.box("Detail Ekimae parked bicycle wheel",{-3.1F,.43F,z},{.62F,.06F,.62F},Builder::Dark);wheel.kind=AssetObjectKind::Cylinder;wheel.rotation_degrees[2]=90;wheel.segments=12;}
 auto& bike=b.box("Detail Ekimae bicycle frame",{-3.1F,.62F,7.5F},{.045F,.7F,.045F},Builder::Metal);bike.rotation_degrees[0]=45;
 b.box("Detail Ekimae bicycle handlebar",{-3.1F,1.F,7.95F},{.42F,.035F,.035F},Builder::Metal);
}

AssetDocument build(int slot,bool far){Builder b(slot,far);if(far)b.box("Site continuous pavement",{0,.06F,0},{b.d.growable.footprint_width,.12F,b.d.growable.footprint_depth},Builder::Stone);if(slot==33)civic_market(b);else if(slot==45)narrow_tenant(b);else if(slot==69)showa_department(b);else if(slot==74)entertainment(b);else if(slot==13)hotel(b);else if(slot==46)fashion(b);else if(slot==76)cinema(b);else if(slot==14)department(b);else if(slot==32)tower(b);else electronics(b);if(!far)b.d.mesh_path="models/high_commercial/"+std::to_string(slot)+"_letters_v2.obj";return b.finish();}
}
// Reference-driven successor. Keep build()/narrow_tenant() frozen for saved rev2.
AssetDocument ekimae_revision3(bool far){
 Builder b(45,far);
 b.d.provenance+="; revision3 Showa tenant reference; six storeys; coloured tenant boards";
 b.d.name="Gojo Japanese Tenant Building";
 b.d.materials[Builder::Wall].texture="wall_brick_narrow_warm_03";
 b.d.materials[Builder::Wall].base_color={.80F,.76F,.69F,1};
 b.d.materials[Builder::Wall].texture_scale_m=3;
 b.d.materials[Builder::Accent].base_color={.19F,.34F,.29F,1};
 b.d.materials[Builder::Accent].texture="wall_sprayed_mortar_japan_02";
 b.d.materials[Builder::Accent].texture_scale_m=2;
 b.d.materials[Builder::Frame].base_color={.15F,.20F,.19F,1};
 b.d.materials[Builder::Lit].emission=.025F;
 b.d.materials[Builder::Lit].base_color={.105F,.135F,.115F,1};
 b.d.materials[Builder::Dim].base_color={.08F,.12F,.13F,1};
 const auto sign_material=[&](std::array<float,4> c){auto m=b.d.materials[Builder::Sign];m.name="Metropolitan continuous emission tenant colour "+std::to_string(b.d.materials.size());m.base_color=c;m.emission=.22F;b.d.materials.push_back(m);return unsigned(b.d.materials.size()-1);};
 const unsigned navy=sign_material({.025F,.09F,.16F,1}),red=sign_material({.58F,.035F,.018F,1}),yellow=sign_material({.62F,.38F,.025F,1}),amber=sign_material({.52F,.16F,.015F,1});
 // Stable slots19..22 are also used by the coloured vector lettering OBJ.
 const unsigned ivory=sign_material({.90F,.87F,.76F,1});
 const unsigned red_ink=sign_material({.60F,.025F,.018F,1});
 const unsigned dark_ink=sign_material({.035F,.026F,.018F,1});
 const unsigned neon_ink=sign_material({1.F,.28F,.025F,1});
 b.d.materials[red_ink].emission=.02F;b.d.materials[dark_ink].emission=0;b.d.materials[neon_ink].emission=.75F;
 b.d.materials[yellow].base_color={.90F,.72F,.10F,1};
 b.d.materials[amber].base_color={.90F,.35F,.055F,1};
 constexpr float top=26.4F;
 if(far){
  b.box("Site continuous pavement",{0,.06F,0},{14,.12F,20},Builder::Stone);
  b.box("Ekimae sealed brick mass",{0,13.275F,-1},{8,26.25F,12},Builder::Wall);
  b.box("Ekimae roof coping silhouette",{0,top+.3F,-1},{8.3F,.6F,12.3F},Builder::Accent);
  b.box("Ekimae roof tank silhouette",{-1.5F,top+2.5F,-3},{1.8F,3.4F,1.8F},Builder::White);
  b.box("Ekimae vertical sign silhouette",{3.1F,16,5.65F},{1.65F,14,.4F},navy);
  b.box("Ekimae upper title silhouette",{0,25.1F,5.3F},{7.3F,1.8F,.25F},navy);
  b.box("Ekimae middle sign silhouette",{0,16.4F,5.3F},{7.3F,1.55F,.25F},yellow);
 }else{
  // Retain the working, unobstructed ground entrance and service doors.
  narrow_tenant(b);
  b.d.objects.erase(std::find_if(b.d.objects.begin(),b.d.objects.end(),[](const auto&o){return o.name=="Ekimae narrow bearing volume";}),b.d.objects.end());
  for(auto&o:b.d.objects)if(o.name.starts_with("Ground narrow ") && o.name!="Ground narrow flush approach")o.face_materials.fill(Builder::Stone);
  b.box("Ekimae brick bearing volume",{0,15,-1.12F},{7.8F,22.8F,11.7F},Builder::Wall);
  // Individual ceramic faces carry deterministic firing/age variation.
  // Their inset joints remain real silhouettes under grazing light; Near only.
  std::array<unsigned,7> clay{};
  constexpr std::array<std::array<float,4>,7> colours{{{.53F,.27F,.14F,1},{.62F,.34F,.20F,1},{.43F,.22F,.13F,1},{.69F,.39F,.23F,1},{.50F,.29F,.19F,1},{.24F,.19F,.12F,1},{.20F,.26F,.19F,1}}};
  for(unsigned i=0;i<clay.size();++i){auto m=b.d.materials[Builder::Wall];m.name="Protected Ekimae fired ceramic "+std::to_string(i);m.texture="";m.base_color=colours[i];clay[i]=unsigned(b.d.materials.size());b.d.materials.push_back(m);}
  for(float side:{-1.F,1.F})for(unsigned row=0;row<5;++row)for(unsigned col=0;col<5;++col){
   const unsigned hash=(row*73856093U)^(col*19349663U);const unsigned shade=hash%5;
   b.pane("Detail Ekimae weathered ceramic tile",{side*3.911F,3.88F+.56F*float(row),-6.60F+.72F*float(col)},.698F,.538F,clay[shade]);
   b.d.objects.back().rotation_degrees[1]=side*90.F;
   b.d.objects.back().array_count={1,8,(15-col)/5+1};b.d.objects.back().array_spacing={0,2.8F,3.6F};
  }
  for(float side:{-1.F,1.F})for(unsigned drip=0;drip<7;++drip){
   const float height=.35F+.16F*float((drip*7)%5);
   b.pane("Detail Ekimae parapet weather streak",{side*3.914F,26.25F-height*.5F,-6.4F+1.6F*float(drip)},.07F,height,clay[drip%3?5:6]);
   b.d.objects.back().rotation_degrees[1]=side*90.F;
  }
  auto tank_finish=b.d.materials[Builder::Stone];tank_finish.name="Protected Ekimae weathered tank coating";tank_finish.base_color={.78F,.72F,.60F,1};tank_finish.texture_scale_m=.8F;
  const unsigned aged_tank=unsigned(b.d.materials.size());b.d.materials.push_back(tank_finish);
  b.d.materials[Builder::White].base_color={.66F,.66F,.57F,1};
  b.d.materials[Builder::Metal].base_color={.31F,.35F,.32F,1};
  auto rust_finish=b.d.materials[Builder::Metal];rust_finish.name="Protected Ekimae rusted seams";rust_finish.base_color={.37F,.14F,.055F,1};rust_finish.roughness=.9F;
  const unsigned rust=unsigned(b.d.materials.size());b.d.materials.push_back(rust_finish);
  auto tube=b.d.materials[Builder::Lamp];tube.name="Metropolitan continuous emission Ekimae blue neon";tube.base_color={.25F,.62F,.88F,1};tube.emission=1.2F;
  const unsigned blue_neon=unsigned(b.d.materials.size());b.d.materials.push_back(tube);
  auto paper=b.d.materials[Builder::Lamp];paper.name="Metropolitan continuous emission Ekimae lantern paper";paper.base_color={.96F,.38F,.12F,1};paper.emission=.35F;
  const unsigned lantern_paper=unsigned(b.d.materials.size());b.d.materials.push_back(paper);
  for(int f=0;f<5;++f){float y=5.9F+4.2F*float(f);
   for(float x:{-2.F,1.65F}){
    b.box("Opening tenant deep sash",{x,y+.2F,5.04F},{3.1F,1.75F,.24F},Builder::Frame);
    b.box(f>2?"Ekimae tenant room proxy [retail:task] [hours:night]":"Ekimae tenant room proxy [retail:task] [hours:extended]",{x,y+.2F,5.18F},{2.86F,1.48F,.025F},f%3?Builder::Lit:Builder::Dim);
    b.box("Opening tenant central mullion",{x,y+.2F,5.23F},{.07F,1.50F,.07F},Builder::Metal);
    b.pane("Detail Ekimae tenant clear glazing",{x,y+.2F,5.225F},2.86F,1.48F,Builder::Glass);
    b.box("Detail Ekimae oxidised lower sash",{x,y-.58F,5.245F},{2.86F,.07F,.035F},rust);
    b.box("Detail Ekimae independent window sill",{x,y-.72F,5.21F},{3.30F,.12F,.40F},Builder::Metal);
    b.box("Detail Ekimae old tenant blind",{x+(f%2?.4F:-.4F),y+.25F,5.205F},{.85F,1.1F,.025F},f%2?Builder::Dim:Builder::Lit);
   }
   const unsigned m=f==4?red:f==3?yellow:f==2?amber:f==1?ivory:navy;
   b.box("Ekimae coloured tenant sign casing",{0,y-2.1F,5.29F},{7.55F,1.85F,.32F},Builder::Frame);
   b.box("Ekimae coloured tenant face [retail:sign] [hours:extended]",{0,y-2.1F,5.47F},{7.25F,1.57F,.035F},m);
   b.box("Ekimae green floor trim",{0,y+1.38F,5.23F},{8.1F,.15F,.48F},Builder::Accent);
  }
  b.box("Ekimae main roof title casing",{0,25.1F,5.31F},{7.6F,2.1F,.35F},Builder::Frame);
  b.box("Ekimae main roof title face [retail:sign] [hours:extended]",{0,25.1F,5.51F},{7.3F,1.8F,.04F},navy);
  for(float y:{24.29F,25.91F})b.box("Ekimae title neon tube [retail:sign]",{0,y,5.55F},{7.12F,.055F,.035F},blue_neon);
  for(float x:{-3.56F,3.56F})b.box("Ekimae title neon tube [retail:sign]",{x,25.1F,5.55F},{.055F,1.66F,.035F},blue_neon);
  b.box("Ekimae roof waterproof deck",{0,top+.10F,-1},{8,.2F,12},Builder::Roof);
  for(float z:{-7.F,5.F})b.box("Ekimae green copper parapet",{0,top+.45F,z},{8.3F,.7F,.3F},Builder::Accent);
  for(float x:{-4.F,4.F})b.box("Ekimae green copper parapet",{x,top+.45F,-1},{.3F,.7F,12},Builder::Accent);
  const auto roof_begin=b.d.objects.size();
  b.box("Ekimae rooftop brick stair headhouse",{-1,top+1.1F,-3.8F},{2.8F,2.2F,3.0F},Builder::Wall);
  b.box("Ekimae headhouse cap",{-1,top+2.25F,-3.8F},{3,.1F,3.2F},Builder::Roof);
  for(float x:{.8F,2.2F})for(float z:{-3.7F,-2.3F})b.box("Detail Ekimae tank steel bearing leg",{x,top+.85F,z},{.12F,1.5F,.12F},Builder::Frame);
  b.box("Detail Ekimae tank bearing platform",{1.5F,top+1.53F,-3},{1.85F,.12F,1.85F},Builder::Frame);
  for(float x:{.8F,2.2F})for(float tilt:{-43.F,43.F}){auto&brace=b.box("Detail Ekimae tank X frame brace",{x,top+.86F,-3},{.07F,1.95F,.07F},Builder::Frame);brace.rotation_degrees[0]=tilt;}
  for(float z:{-3.7F,-2.3F})for(float tilt:{-43.F,43.F}){auto&brace=b.box("Detail Ekimae tank X frame brace",{1.5F,top+.86F,z},{.07F,1.95F,.07F},Builder::Frame);brace.rotation_degrees[2]=tilt;}
  auto&tank=b.box("Detail Ekimae cylindrical rooftop water tank",{1.5F,top+2.55F,-3},{1.95F,2.2F,1.95F},aged_tank);tank.kind=AssetObjectKind::Cylinder;tank.segments=16;
  auto&lid=b.box("Detail Ekimae water tank lid",{1.5F,top+3.68F,-3},{2.05F,.10F,2.05F},Builder::Metal);lid.kind=AssetObjectKind::Cylinder;lid.segments=16;
  for(float y:{top+1.52F,top+2.55F,top+3.58F}){auto&ring=b.box("Detail Ekimae tank weathered horizontal seam",{1.5F,y,-3},{1.98F,.055F,1.98F},rust);ring.kind=AssetObjectKind::Cylinder;ring.segments=16;}
  for(float x:{1.22F,1.78F})b.box("Detail Ekimae tank access ladder rail",{x,top+2.05F,-1.55F},{.08F,3.5F,.08F},Builder::Frame);
  b.box("Detail Ekimae tank access ladder rung",{1.5F,top+.5F,-1.55F},{.64F,.08F,.08F},rust);b.repeat(10,{0,.32F,0});
  b.box("Detail Ekimae roof headhouse service door",{-1,top+.92F,-2.27F},{.85F,1.7F,.04F},Builder::Accent);
  b.box("Detail Ekimae roof AC bearing curb",{-2.7F,top+.3F,1},{1.5F,.4F,1.6F},Builder::Stone);
  b.box("Detail Ekimae roof AC",{-2.7F,top+.9F,1},{1.3F,.8F,1.4F},Builder::White);
  b.box("Detail Ekimae roof AC vent",{-2.7F,top+.9F,1.71F},{1.08F,.045F,.025F},Builder::Dark);b.repeat(5,{0,.11F,0});
  b.box("Detail Ekimae roof utility cabinet",{.2F,top+.6F,-.5F},{.9F,1.1F,.9F},aged_tank);
  b.box("Detail Ekimae roof cabinet oxidised base",{.2F,top+.15F,-.5F},{1.F,.12F,1.F},rust);
  b.box("Detail Ekimae roof tank supply riser",{.5F,top+1.22F,-3},{.10F,2.2F,.10F},rust);
  b.box("Detail Ekimae roof tank supply run",{.5F,top+.24F,-1.25F},{.10F,.10F,3.5F},rust);
  for(float x:{-1.8F,-.2F}){
   auto& dish=b.box("Detail Ekimae satellite dish",{x,top+1.1F,2.9F},{1.2F,.2F,1.2F},Builder::Metal);dish.kind=AssetObjectKind::Sphere;dish.segments=12;dish.rotation_degrees[0]=55;
   b.box("Detail Ekimae satellite support",{x,top+.5F,2.9F},{.1F,.8F,.1F},Builder::Frame);
  }
  for(auto i=roof_begin;i<b.d.objects.size();++i){b.d.objects[i].position[0]*=-1;b.d.objects[i].rotation_degrees[2]*=-1;}
  for(float y:{10.F,16.F,22.F})b.box("Detail Ekimae vertical sign wall bracket",{3.1F,y,5.52F},{1.9F,.12F,.9F},Builder::Metal);
  b.box("Ekimae vertical sign casing",{3.1F,16,5.84F},{1.85F,14.5F,.45F},Builder::Frame);
  b.box("Ekimae vertical sign cream rim",{3.1F,16,6.09F},{1.7F,14.3F,.035F},Builder::White);
  b.box("Ekimae vertical sign face [retail:sign] [hours:night]",{3.1F,16,6.12F},{1.53F,14.1F,.035F},navy);
  for(auto&o:b.d.objects)if(o.name.starts_with("Ekimae vertical sign") || o.name.starts_with("Detail Ekimae vertical sign")){o.position[0]-=7.85F;o.position[2]-=1.30F;}
  for(float y:{8.98F,23.02F})b.box("Ekimae blade neon border [retail:sign]",{-4.75F,y,4.94F},{1.52F,.055F,.035F},blue_neon);
  for(float x:{-5.51F,-3.99F})b.box("Ekimae blade neon border [retail:sign]",{x,16,4.94F},{.055F,14.1F,.035F},blue_neon);
  // Lanterns and menu stay outside the reserved x=-1 entry route.
  for(float x:{-2.8F,2.9F}){auto&lantern=b.box("Detail Ekimae red entrance lantern [retail:sign]",{x,2.05F,5.75F},{.66F,1.10F,.66F},lantern_paper);lantern.kind=AssetObjectKind::Cylinder;lantern.segments=12;b.box("Detail Ekimae lantern support",{x,2.7F,5.5F},{.08F,.08F,.65F},Builder::Frame);}
  b.box("Detail Ekimae pavement menu base",{2.7F,.19F,7},{.9F,.14F,.75F},Builder::Frame);
  b.box("Detail Ekimae pavement menu",{2.7F,.8F,7},{.7F,1.1F,.10F},Builder::Dark);
  for(float y:{.54F,.72F,.90F,1.08F})b.box("Detail Ekimae chalk menu line",{2.7F,y,7.06F},{.52F,.025F,.012F},Builder::White);
  b.box("Detail Ekimae pavement lantern case",{-3.15F,.72F,6.8F},{.75F,1.15F,.75F},Builder::Wood);
  b.box("Detail Ekimae pavement lantern lit face [retail:sign]",{-3.15F,.72F,7.19F},{.61F,.92F,.025F},Builder::Lamp);
  for(float x:{-2.8F,2.9F}){
   for(float y:{1.47F,2.63F}){auto&cap=b.box("Detail Ekimae lantern black cap",{x,y,5.75F},{.70F,.10F,.70F},Builder::Frame);cap.kind=AssetObjectKind::Cylinder;cap.segments=12;}
   for(float y:{1.72F,2.05F,2.38F}){auto&rib=b.box("Detail Ekimae lantern rib",{x,y,5.75F},{.67F,.025F,.67F},Builder::Wood);rib.kind=AssetObjectKind::Cylinder;rib.segments=12;}
  }
  auto&pub_lantern=b.box("Detail Ekimae izakaya paper lantern [retail:sign]",{-2.9F,12.2F,5.96F},{.62F,1.18F,.62F},lantern_paper);pub_lantern.kind=AssetObjectKind::Cylinder;pub_lantern.segments=12;
  for(float y:{11.58F,12.82F})b.box("Detail Ekimae izakaya lantern cap",{-2.9F,y,5.96F},{.64F,.07F,.64F},Builder::Frame);
  b.box("Detail Ekimae izakaya lantern bearing",{-2.9F,12.92F,5.6F},{.08F,.08F,.9F},rust);
  b.box("Detail Ekimae old timber entry surround",{-2.95F,1.49F,5.18F},{1.95F,2.6F,.045F},Builder::Wood);
  b.box("Detail Ekimae dark shop window recess",{1.95F,1.78F,4.63F},{3.23F,2.03F,.035F},Builder::Dark);
  for(float x:{-1.9F,-1.45F,-1.F,-.55F,-.1F})b.box("Detail Ekimae old striped entry awning",{x,3.05F,5.8F},{.22F,.025F,1.5F},Builder::White);
  for(float y:{1.15F,1.75F,2.30F})b.pane("Detail Ekimae faded wall menu card",{-3.1F,y,5.23F},.35F,.42F,ivory);
  b.box("Detail Ekimae entry curtain rail",{-1,2.82F,5.55F},{1.95F,.05F,.07F},Builder::Frame);
  for(float x:{-1.68F,-1.23F,-.78F,-.33F})b.box("Detail Ekimae indigo entry noren",{x,2.62F,5.55F},{.40F,.38F,.025F},navy);
  for(float x:{.55F,1.2F,1.85F,2.5F,3.15F})b.box("Detail Ekimae storefront wood lattice",{x,1.66F,5.02F},{.045F,1.92F,.07F},Builder::Wood);
  for(float y:{.85F,1.55F,2.25F})b.box("Detail Ekimae shop handwritten poster",{-2.92F,y,5.245F},{.66F,.44F,.02F},ivory);
  b.box("Detail Ekimae tenant directory panel",{3.55F,1.77F,5.22F},{.38F,1.62F,.06F},Builder::Frame);
  for(int i=0;i<5;++i)b.box("Detail Ekimae tenant directory label",{3.55F,1.15F+.29F*float(i),5.26F},{.30F,.21F,.012F},i%2?ivory:amber);
  b.box("Detail Ekimae shop threshold stone",{-1,.155F,5.4F},{1.78F,.015F,.8F},Builder::Dark);
  b.box("Detail Ekimae entrance timber jamb",{-.02F,1.48F,5.30F},{.14F,2.62F,.16F},Builder::Wood);
  b.box("Detail Ekimae entrance timber lintel",{-1,2.83F,5.30F},{2.1F,.15F,.16F},Builder::Wood);
  b.box("Detail Ekimae entrance timber return",{-1.99F,1.48F,5.30F},{.14F,2.62F,.16F},Builder::Wood);
  b.box("Detail Ekimae menu slate frame",{2.7F,.8F,7.F},{.82F,1.25F,.09F},Builder::Wood);
  b.box("Detail Ekimae menu slate face",{2.7F,.8F,7.06F},{.68F,1.08F,.02F},Builder::Dark);
  b.box("Detail Ekimae slate hand lettering",{2.7F,.94F,7.08F},{.43F,.035F,.012F},ivory);b.repeat(4,{0,-.17F,0});
  auto&drain=b.box("Detail Ekimae side service pipe",{4.15F,13.4F,5.50F},{.30F,26.F,.30F},Builder::Accent);drain.kind=AssetObjectKind::Cylinder;drain.segments=12;
  b.box("Detail Ekimae green drain bracket",{4.15F,4.4F,5.45F},{.44F,.08F,.42F},rust);b.repeat(5,{0,4.2F,0});
  for(float y:{8.8F,9.1F})b.box("Detail Ekimae side conduit run",{-3.96F,y,-1},{.12F,.12F,11.2F},Builder::Accent);
  b.box("Detail Ekimae side conduit riser",{-3.96F,11.7F,-6.5F},{.12F,5.4F,.12F},Builder::Accent);
  b.d.mesh_path="models/high_commercial/45_letters_v3.obj";
 }
 // The reference has a shallower side elevation. Keep the entrance at z=5
 // and the owned pavement/route fixed; preserve round rooftop equipment.
 for(auto&o:b.d.objects){
  if(o.name.starts_with("Site ") || o.name=="Ground narrow flush approach")continue;
  o.position[2]=5.F+(o.position[2]-5.F)*.78F;
  o.array_spacing[2]*=.78F;
  if(o.kind==AssetObjectKind::Plane && std::abs(o.rotation_degrees[1])==90.F)o.dimensions[0]*=.78F;
  else if(o.kind==AssetObjectKind::Plane && o.rotation_degrees[0]==90.F)o.dimensions[1]*=.78F;
  else if(o.kind==AssetObjectKind::Box || o.kind==AssetObjectKind::Plane)o.dimensions[2]*=.78F;
 }
 for(std::size_t i=0;i<b.d.objects.size();++i)b.d.objects[i].id=std::uint32_t(i+1);
 auto d=b.finish();
 // All variations retain the reference's warm brick/green trim identity.
 for(unsigned i=0;i<d.appearances.size();++i){d.appearances[i].overrides[0].material.base_color=i==1?std::array<float,4>{.72F,.67F,.59F,1}:i==2?std::array<float,4>{.87F,.81F,.72F,1}:d.materials[Builder::Wall].base_color;d.appearances[i].overrides[1].material=d.materials[Builder::Accent];}
 return d;
}
AssetDocument revision2_document(std::size_t slot){if(!contains(slot))throw std::invalid_argument("unsupported high commercial slot");return build(int(slot),false);}
AssetDocument previous_document(std::size_t slot){if(slot==45)return ekimae_revision3(false);auto d=revision2_document(slot);if(slot==32){
 d.provenance+="; revision3 facade joints separated";
 // Keep the published revision2 generator frozen. Move only the continuous
 // piers 3cm inward, along each facade normal; dimensions and materials stay exact.
 for(auto&o:d.objects)if(o.name.starts_with("Upper continuous ")){
  const int q=(int(o.rotation_degrees[1]/90.F)%4+4)%4;
  o.position[0]-=q==1?.03F:q==3?-.03F:0.F;
  o.position[2]-=q==0?.03F:q==2?-.03F:0.F;
 }
}return d;}
AssetDocument reference_document(std::size_t slot){auto d=previous_document(slot);if(reference_improved(slot)){d.provenance+="; Commercial Gemini reference v1;";reference_batch1::refine(d,slot,false);reference_batch2::refine(d,slot,false);}return d;}
AssetDocument document(std::size_t slot){auto d=reference_document(slot);if(slot==46)minamo_storefront_polish::refine(d);if(slot==45)gojo_tenant_polish::refine(d);return d;}
AssetDocument distant_document(const AssetDocument& source){int s=index(source);if(s<0)return source;auto d=s==45 && (source.mesh_path=="models/high_commercial/45_letters_v3.obj" || source.mesh_path=="models/high_commercial/45_letters_polish_v4.obj")?ekimae_revision3(true):build(s,true);if(source.provenance.find("Commercial Gemini reference v1;")!=std::string::npos){d.provenance+="; Commercial Gemini reference v1;";reference_batch1::refine(d,std::size_t(s),true);reference_batch2::refine(d,std::size_t(s),true);}if(s==45 && source.mesh_path=="models/high_commercial/45_letters_polish_v4.obj")gojo_tenant_polish::refine_far(d);d.materials=source.materials;d.appearances=source.appearances;return d;}
}
