#include "engine/assets/medium_office_a.h"
#include <algorithm>
#include <stdexcept>
namespace metroplex::assets::medium_office_a {
namespace {
using P=std::array<float,3>;
struct Builder {
 AssetDocument d; bool far; std::size_t slot;
 std::uint16_t wall,accent,roof,trim,glass,base,paving,equip,dark,sign,lamp;
 Builder(std::size_t s,bool f):far(f),slot(s){
  if(s<25 || s>27)throw std::out_of_range("medium office A slot");
  d.id=id(s);d.name=s==25?"Metro Business Center":s==26?"Harbor Offices":"Crescent Tech";
  d.provenance="Metroplex medium offices v2; original Japanese office design; no photographic reference; metre-scale authored dimensions";
  d.growable={true,GrowableBuildingUse::Office,GrowableBuildingDensity::Medium,2,float(footprints[s-25][0]),float(footprints[s-25][1]),float(footprints[s-25][0]),1,1,"japan"};
  wall=mat("Architectural rendered office walls",s==25?std::array<float,4>{.74F,.72F,.65F,1}:s==26?std::array<float,4>{.65F,.58F,.47F,1}:std::array<float,4>{.81F,.82F,.78F,1},"wall_sprayed_mortar_japan_02",2);
  accent=mat("Architectural cladding and entry returns",s==25?std::array<float,4>{.32F,.36F,.37F,1}:s==26?std::array<float,4>{.44F,.30F,.23F,1}:std::array<float,4>{.32F,.44F,.42F,1},"wall_sprayed_mortar_japan_02",1.5F);
  roof=mat("Architectural roof membrane and coping",{.28F,.30F,.29F,1},"roof_waterproof_japan_02",2);
  trim=mat("Architectural sash and metalwork",s==26?std::array<float,4>{.42F,.40F,.33F,1}:std::array<float,4>{.22F,.27F,.28F,1});
  glass=mat("Protected office glazing",{.29F,.38F,.40F,1},"window_office_dim_light_01",1);d.materials[glass].roughness=.24F;d.materials[glass].reflectivity=.22F;d.materials[glass].emission=.13F;
  base=mat("Protected structural concrete",{.56F,.57F,.54F,1},"concrete001",2);
  paving=mat("Protected pedestrian paving",{.64F,.63F,.58F,1},"concrete001",2);
  equip=mat("Protected equipment enamel",{.72F,.75F,.73F,1});dark=mat("Protected grille and drainage",{.16F,.18F,.18F,1});
  sign=mat("Protected Japanese tenant directory",{1,1,1,1},s==27?"sign_office_software":"sign_office_business",1);
  lamp=mat("Metropolitan continuous emission: office entrance lamp",{.94F,.83F,.65F,1});d.materials[lamp].emission=.55F;
 }
 std::uint16_t mat(const char*n,std::array<float,4> c,const char*t="",float uv=1){auto i=std::uint16_t(d.materials.size());d.materials.push_back({n,t,.03F,.8F,0,c,uv});return i;}
 AssetObject& box(std::string n,P p,P s,std::uint16_t m){AssetObject o;o.id=std::uint32_t(d.objects.size()+1);o.name=std::move(n);o.position=p;o.dimensions=s;o.face_materials.fill(m);d.objects.push_back(o);return d.objects.back();}
 void repeat(std::string n,P p,P s,std::uint16_t m,unsigned count,float pitch){auto&o=box(n,p,s,m);o.array_count[0]=count;o.array_spacing[0]=pitch;}
 void turn(std::size_t start,float x,float z,int q){for(std::size_t i=start;i<d.objects.size();++i){auto&o=d.objects[i];for(int k=0;k<q;++k){float px=o.position[0];o.position[0]=o.position[2];o.position[2]=-px;float sp=o.array_spacing[0];o.array_spacing[0]=o.array_spacing[2];o.array_spacing[2]=-sp;std::swap(o.array_count[0],o.array_count[2]);o.rotation_degrees[1]+=90;}o.position[0]+=x;o.position[2]+=z;}}
 // Repeated apertures are real holes: sill/head bands and piers, never an opaque core.
 void elevation(float w,float z,float y,float h,int n,float ww,std::uint16_t m){
  float pitch=w/n,x=-w/2+pitch/2,lo=y+.85F,hi=y+h-.48F,hh=hi-lo;
  box("Continuous lower window spandrel",{0,y+.425F,z},{w,.85F,.28F},m);
  box("Continuous window lintel",{0,y+h-.24F,z},{w,.48F,.28F},m);
  if(n>1)repeat("Structural piers between real apertures",{-w/2+pitch,z*0+(lo+hi)/2,z},{pitch-ww,hh,.28F},m,unsigned(n-1),pitch);
  for(float side:{-1.F,1.F})box("Solid corner pier",{side*(w/2-(pitch-ww)/4),(lo+hi)/2,z},{(pitch-ww)/2,hh,.28F},m);
  repeat("Opening frame left jamb [face +Z]",{x-ww/2+.04F,(lo+hi)/2,z+.015F},{.08F,hh,.30F},trim,n,pitch);
  repeat("Opening frame right jamb [face +Z]",{x+ww/2-.04F,(lo+hi)/2,z+.015F},{.08F,hh,.30F},trim,n,pitch);
  repeat("Opening sill",{x,lo+.035F,z+.04F},{ww-.16F,.07F,.34F},trim,n,pitch);
  repeat("Opening head",{x,hi-.035F,z+.015F},{ww-.16F,.07F,.30F},trim,n,pitch);
  repeat("Recessed protected office glazing",{x,(lo+hi)/2,z-.06F},{ww-.16F,hh-.14F,.025F},glass,n,pitch);
  if(!far){repeat("Sliding window meeting stile",{x,(lo+hi)/2,z+.035F},{.04F,hh-.14F,.09F},trim,n,pitch);
   repeat("Interior blind valance only",{x,hi-.20F,z-.11F},{ww-.22F,.18F,.035F},equip,n,pitch);}
 }
 void parapet(float w,float front,float back,float top){float cz=(front+back)/2,dep=front-back;
  box("Supported roof waterproof deck",{0,top,cz},{w-.24F,.20F,dep-.24F},roof);
  for(float z:{front,back}){box("Closed roof parapet front rear",{0,top+.30F,z},{w+.12F,.70F,.24F},wall);box("Parapet weather coping front rear",{0,top+.68F,z},{w+.38F,.08F,.38F},trim);}
  for(float x:{-w/2,w/2}){
   if(slot==26 && x>0){for(auto span:std::array<std::array<float,2>,2>{{{back+.12F,-1.1F},{.24F,front-.12F}}}){float mid=(span[0]+span[1])/2,len=span[1]-span[0];box("Roof service access parapet return",{x,top+.30F,mid},{.24F,.70F,len},wall);float capLo=std::max(span[0],back+.19F),capHi=std::min(span[1],front-.19F);box("Roof service access coping return",{x,top+.68F,(capLo+capHi)/2},{.38F,.08F,capHi-capLo},trim);}}
   else {box("Closed roof parapet side",{x,top+.30F,cz},{.24F,.70F,dep-.24F},wall);box("Parapet weather coping side",{x,top+.68F,cz},{.38F,.08F,dep-.38F},trim);}
  }
 }
 void equipment(float y,float z){
  box("Roof equipment raised concrete plinth",{1.2F,y+.20F,z},{3.4F,.2F,1.4F},base);
  for(float x:{.25F,2.15F}){box("Equipment mounting rails",{x,y+.36F,z},{1.2F,.12F,1.05F},dark);box("Roof condenser cabinet",{x,y+.87F,z},{1.4F,.90F,1.0F},equip);box("Condenser rear accessible grille",{x,y+.87F,z-.51F},{1.20F,.68F,.025F},dark);if(!far){auto&o=box("Condenser grille fins",{x,y+.60F,z-.53F},{1.14F,.035F,.02F},equip);o.array_count[1]=7;o.array_spacing[1]=.08F;}}
  box("Sealed roof pipe upstand",{3.0F,y+.28F,z+.52F},{.3F,.35F,.3F},base);box("Insulated equipment supply pipe",{2.28F,y+.48F,z+.52F},{1.45F,.08F,.08F},equip);
 }
};
AssetDocument make(std::size_t slot,bool far){
 Builder b(slot,far);int floors=slot==25?5:slot==26?4:3;float w=slot==25?11.8F:slot==26?11.F:15.F,front=3.F,back=slot==25?-7.F:-8.F,storey=3.25F,top=.12F+floors*storey;
 float fw=float(footprints[slot-25][0]),fd=float(footprints[slot-25][1]);
 b.box("Whole finished lot supporting base",{0,.04F,0},{fw-.12F,.08F,fd-.12F},b.base);
 b.box("Road connected unobstructed pedestrian forecourt",{0,.10F,(front+fd/2)/2},{fw-.3F,.04F,fd/2-front-.16F},b.paving);
 b.box("Foundation continuous ground slab",{0,.10F,(front+back)/2},{w,.04F,front-back},b.base);
 float entry=slot==25?2.9F:slot==26?-2.7F:4.7F,door=1.9F;
 for(int floor=0;floor<floors;++floor){float y=.12F+floor*storey,ff=front-(slot==27?floor*1.5F:0),dep=ff-back,cz=(ff+back)/2;
  if(floor)b.box("Structural floor plate supporting occupied floor",{0,y-.09F,cz},{w-.56F,.18F,dep-.28F},b.base);
  if(floor)b.elevation(w,ff,y,storey,slot==27?4:3,slot==25?2.6F:slot==26?2.2F:2.9F,b.wall);
  else{
   float left=entry-door/2,right=entry+door/2;
   auto start=b.d.objects.size();float lw=left+w/2;b.elevation(lw,0,y,storey,slot==27?3:slot==25?2:1,slot==26?1.5F:slot==27?2.5F:2.2F,b.accent);b.turn(start,(-w/2+left)/2,ff,0);
   start=b.d.objects.size();float rw=w/2-right;b.elevation(rw,0,y,storey,1,std::max(.35F,rw-.50F),b.accent);b.turn(start,(w/2+right)/2,ff,0);
   b.box("Entrance lintel above clear passage",{entry,2.97F,ff},{door,.8F,.28F},b.accent);
  }
  for(float side:{-1.F,1.F}){auto start=b.d.objects.size();b.elevation(dep-.28F,0,y,storey,3,slot==26?1.6F:1.9F,b.wall);b.turn(start,side*(w/2-.14F),cz,side>0?1:3);}
  auto start=b.d.objects.size();b.elevation(w,0,y,storey,3,slot==27?2.4F:1.5F,b.wall);b.turn(start,0,back,2);
  if(slot==25){for(float x:{-w/2+.28F,w/2-.28F})b.box("Vertical facade pilaster with floor support",{x,y+storey/2,ff+.20F},{.36F,storey,.28F},b.accent);}
  if(slot==26){for(float z:{ff+.05F,back-.05F})b.box("Harbor continuous old concrete floor band",{0,y+storey-.07F,z},{w+.3F,.2F,.30F},b.base);}
  if(slot==27 && floor<2){float ty=y+storey;b.box("Step terrace supporting floor extension",{0,ty-.09F,ff-.75F},{w-.56F,.18F,1.22F},b.base);
   b.box("Step terrace front parapet",{0,ty+.43F,ff},{w,.86F,.24F},b.accent);b.box("Step terrace coping",{0,ty+.90F,ff},{w+.34F,.08F,.34F},b.trim);
   for(float x:{-w/2,w/2}){b.box("Step terrace closed side return",{x,ty+.43F,ff-.81F},{.24F,.86F,1.38F},b.accent);b.box("Step terrace side coping butt joined at front and inset wall",{x,ty+.90F,ff-.765F},{.34F,.08F,1.19F},b.trim);}}
 }
 // The open entrance recess stops at a closed glazed door 1.15m behind the facade.
 b.box("Recessed entrance supported floor",{entry,.115F,front-.55F},{door,.03F,1.22F},b.paving);
 for(float x:{entry-door/2,entry+door/2})b.box("Entrance deep return wall",{x,1.42F,front-.55F},{.12F,2.6F,1.18F},b.accent);
 b.box("Entrance vestibule supported soffit",{entry,2.70F,front-.55F},{door,.12F,1.18F},b.accent);
 b.box("Closed recessed lobby glass door",{entry,1.37F,front-1.16F},{door-.16F,2.5F,.05F},b.glass);
 for(float x:{entry-door/2+.04F,entry+door/2-.04F})b.box("Recessed door frame jamb [face +Z]",{x,1.37F,front-1.16F},{.08F,2.5F,.10F},b.trim);
 b.box("Door head rail",{entry,2.60F,front-1.16F},{door,.08F,.10F},b.trim);
 b.box("Door pull handle",{entry+.23F,1.21F,front-1.11F},{.035F,.55F,.05F},b.equip);
 b.box("Entrance canopy tied to lintel",{entry,2.87F,front+.48F},{door+.85F,.16F,1.32F},b.roof);
 b.box("Canopy wall anchor beam",{entry,2.76F,front+.12F},{door+.85F,.12F,.30F},b.trim);
 b.box("Sheltered entrance light",{entry,2.625F,front-.52F},{.65F,.025F,.22F},b.lamp);
 b.box("Tenant directory freestanding concrete footing",{entry-door/2-.38F,.18F,front+.55F},{.46F,.12F,.42F},b.base);
 b.box("Tenant directory freestanding steel support",{entry-door/2-.38F,.76F,front+.55F},{.08F,1.16F,.08F},b.trim);
 auto& signage=b.box("Japanese tenant directory on supported forecourt post",{entry-door/2-.38F,1.68F,front+.55F},{.52F,.94F,.10F},b.trim);signage.face_materials[0]=b.sign;
 if(!far){b.box("Entrance intercom",{entry+door/2+.15F,1.28F,front+.17F},{.14F,.22F,.08F},b.dark);b.box("Lobby wall business mailboxes",{entry-door/2+.10F,1.20F,front-.55F},{.14F,.80F,.60F},b.equip);}
 float roofFront=front-(slot==27?3.F:0.F);b.parapet(w,roofFront,back,top);b.equipment(top,back+2.1F);
 b.box("Roof access enclosure with supported deck",{-3.2F,top+.90F,back+2.0F},{2.2F,1.6F,2.0F},b.wall);
 b.box("Roof access enclosure metal cap",{-3.2F,top+1.77F,back+2.0F},{2.4F,.14F,2.2F},b.roof);
 b.box("Roof access hatch door",{-3.2F,top+.80F,back+3.025F},{.90F,1.35F,.04F},b.trim);
 for(float x:{-w/2+.15F,w/2-.15F}){b.box("Connected rear roof drainage downpipe",{x,top/2,back-.19F},{.09F,top-.10F,.09F},b.trim);b.box("Downpipe roof outlet elbow",{x,top-.12F,back-.10F},{.09F,.09F,.30F},b.trim);b.box("Rainwater ground drain",{x,.11F,back-.20F},{.32F,.04F,.38F},b.dark);}
 b.box("Rear electrical cabinet attached to solid pier",{w/6.F,1.4F,back-.23F},{.55F,.75F,.24F},b.equip);
 b.box("Rear utility conduit down to foundation",{w/6.F+.18F,.65F,back-.23F},{.06F,1.20F,.06F},b.equip);
 if(slot==26){
  // Side open steel stair: real treads, landings and stringers, independent of the lobby circulation.
  float sx=6.35F;b.box("External stair ground approach pad",{sx,.11F,-.35F},{1.45F,.06F,1.25F},b.base);for(int level=0;level<4;++level){sx=level%2?7.6F:6.35F;float y=.12F+level*storey,z0=level%2?-3.88F:-1.0F,dir=level%2?1.F:-1.F,landing=level%2?-.43F:-4.45F,landingLift=level==3?.10F:0.F;
   b.box("External steel stair landing",{7.F,y+storey+landingLift-.09F,landing},{2.55F,.18F,1.35F},b.trim);
   b.box("Stair landing wall tie",{5.9F,y+storey+landingLift-.16F,landing},{1.45F,.22F,.35F},b.trim);
   for(int i=0;i<18;++i)b.box("External stair supported tread",{sx,y+(i+1)*storey/18,z0+dir*i*.17F},{1.F,.07F,.22F},b.trim);
   for(float dx:{-.50F,.50F}){auto&o=b.box("External stair continuous structural stringer",{sx+dx,y+storey/2-.06F,z0+dir*1.44F},{.10F,4.40F,.14F},b.trim);o.rotation_degrees[0]=dir*42.0F;
    auto&r=b.box("External stair continuous handrail",{sx+dx,y+storey/2+.98F,z0+dir*1.44F},{.05F,4.4F,.05F},b.trim);r.rotation_degrees[0]=dir*42.0F;
    for(int i:{0,8,17})b.box("External stair rail post",{sx+dx,y+(i+1)*storey/18+.5F,z0+dir*i*.17F},{.045F,1.F,.045F},b.trim);
   }
   b.box("Stair landing far edge handrail",{7.F,y+storey+landingLift+1.02F,landing+(level%2?.62F:-.62F)},{2.55F,.05F,.05F},b.trim);
   for(float px:{5.77F,7.F,8.23F})b.box("Stair landing far edge guard post",{px,y+storey+landingLift+.51F,landing+(level%2?.62F:-.62F)},{.05F,1.02F,.05F},b.trim);
   b.box("Stair landing outer guard",{8.25F,y+storey+landingLift+.52F,landing},{.06F,1.04F,1.35F},b.trim);
  }
  b.box("Roof service stair final connecting deck through parapet opening",{5.5525F,top-.025F,-.43F},{.345F,.25F,1.34F},b.trim);
  for(float z:{-1.075F,.215F})b.box("Roof service connecting deck side handrail",{5.9F,top+1.02F,z},{1.0F,.05F,.05F},b.trim);
  for(float z:{-4.8F,-.08F}){sx=8.0F;b.box("Stair landing ground foundation pad",{sx,.17F,z},{.48F,.18F,.48F},b.base);b.box("Stair landing loadbearing steel column",{sx,.31F+storey*2.F,z},{.16F,storey*4+.10F,.16F},b.trim);}
 }
 for(float x:{-fw/2+.12F,fw/2-.12F})b.box("Low side boundary clear of frontage",{x,.25F,-1.F},{.14F,.34F,fd-2.3F},b.base);
 b.box("Rear boundary low curb",{0,.25F,-fd/2+.12F},{fw-.24F,.34F,.14F},b.base);
 // Bicycle and planter geometry is supplied by the shared production lot planner.
 b.box("Bicycle bay supported paving",{slot==26?2.8F:-4.F,.13F,5.1F},{3.F,.06F,2.3F},b.paving);
 const std::array<std::array<float,4>,3> wc=slot==25?std::array<std::array<float,4>,3>{{{.74F,.72F,.65F,1},{.70F,.74F,.72F,1},{.77F,.72F,.68F,1}}}:slot==26?std::array<std::array<float,4>,3>{{{.65F,.58F,.47F,1},{.69F,.68F,.60F,1},{.62F,.65F,.62F,1}}}:std::array<std::array<float,4>,3>{{{.81F,.82F,.78F,1},{.75F,.78F,.79F,1},{.80F,.76F,.69F,1}}};
 const std::array<std::array<float,4>,3> ac=slot==25?std::array<std::array<float,4>,3>{{{.32F,.36F,.37F,1},{.32F,.39F,.37F,1},{.40F,.33F,.30F,1}}}:slot==26?std::array<std::array<float,4>,3>{{{.44F,.30F,.23F,1},{.40F,.38F,.31F,1},{.34F,.38F,.36F,1}}}:std::array<std::array<float,4>,3>{{{.32F,.44F,.42F,1},{.31F,.39F,.46F,1},{.45F,.39F,.31F,1}}};
 for(int i=0;i<3;++i){auto wall=b.d.materials[b.wall],accent=b.d.materials[b.accent];wall.base_color=wc[i];accent.base_color=ac[i];b.d.appearances.push_back({"medium-a-"+std::to_string(slot)+"-"+std::to_string(i),i==0?"Original subdued facade":i==1?"Cool mineral facade":"Warm stone facade",i==0?50.F:25.F,{{b.wall,wall},{b.accent,accent}}});}
 return b.d;
}
}
AssetDocument document(std::size_t slot){return make(slot,false);}
AssetDocument distant_document(const AssetDocument& source){int slot=index(source);if(slot<0)return source;auto result=make(std::size_t(slot),true);result.materials=source.materials;result.id=source.id;result.revision=source.revision;result.name=source.name;result.provenance=source.provenance;result.growable=source.growable;result.transform=source.transform;result.appearances.clear();return result;}
}
