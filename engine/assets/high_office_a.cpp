#include "engine/assets/high_office_a.h"
#include <algorithm>
#include <stdexcept>
namespace metroplex::assets::high_office_a {
namespace {
using P=std::array<float,3>;
struct Builder {
 AssetDocument d;bool far;std::size_t slot;unsigned group;
 std::uint16_t wall,accent,trim,glass,roof,base,paving,equip,dark,sign,lamp;
 Builder(std::size_t s,bool f):far(f),slot(s){
  group=s==28?0:s==29?1:2;if(s!=28&&s!=29&&s!=34)throw std::out_of_range("high office A slot");
  d.id=id(s);d.name=s==28?"Metroplex Tower":s==29?"Aurora Corporate":"Civic Step Offices";
  d.provenance="Metroplex high offices v2; original Japanese high-rise office design; authored dimensions, no photographic reference";
  d.growable={true,GrowableBuildingUse::Office,GrowableBuildingDensity::High,3,float(footprints[group][0]),float(footprints[group][1]),float(footprints[group][0]),1,1,"japan"};
  wall=mat("Architectural mineral stone cladding",{.73F,.72F,.67F,1},"wall_sprayed_mortar_japan_02",3);
  accent=mat("Architectural secondary facade",{.37F,.40F,.39F,1});trim=mat("Protected anodised aluminium frames",{.30F,.34F,.35F,1});
  glass=mat("Protected office glazing",{.26F,.38F,.42F,1},"window_office_dim_light_01",3.5F);d.materials[glass].roughness=.23F;d.materials[glass].reflectivity=.32F;d.materials[glass].emission=.12F;
  roof=mat("Protected waterproof roof membrane",{.28F,.31F,.30F,1},"roof_waterproof_japan_02",3);
  base=mat("Protected concrete structure",{.55F,.56F,.53F,1},"concrete001",3);paving=mat("Protected plaza paving",{.66F,.65F,.60F,1},"concrete001",3);
  equip=mat("Protected mechanical equipment enamel",{.70F,.73F,.71F,1});dark=mat("Protected mechanical grille",{.16F,.20F,.21F,1});
  sign=mat("Protected Japanese tenant directory",{1,1,1,1},"sign_office_business",1);lamp=mat("Metropolitan continuous emission: sheltered entrance light",{.95F,.85F,.69F,1});d.materials[lamp].emission=.65F;
 }
 std::uint16_t mat(const char*n,std::array<float,4> c,const char*t="",float uv=1){auto i=std::uint16_t(d.materials.size());d.materials.push_back({n,t,.05F,.75F,0,c,uv});return i;}
 AssetObject& box(std::string n,P p,P s,std::uint16_t m){AssetObject o;o.id=std::uint32_t(d.objects.size()+1);o.name=std::move(n);o.position=p;o.dimensions=s;o.face_materials.fill(m);d.objects.push_back(o);return d.objects.back();}
 void array(std::string n,P p,P s,std::uint16_t m,unsigned nx,float dx,unsigned ny=1,float dy=0){auto&o=box(n,p,s,m);o.array_count={nx,ny,1};o.array_spacing={dx,dy,0};}
 void turn(std::size_t start,float x,float z,int q){for(std::size_t i=start;i<d.objects.size();++i){auto&o=d.objects[i];for(int k=0;k<q;++k){float px=o.position[0];o.position[0]=o.position[2];o.position[2]=-px;float sp=o.array_spacing[0];o.array_spacing[0]=o.array_spacing[2];o.array_spacing[2]=-sp;std::swap(o.array_count[0],o.array_count[2]);o.rotation_degrees[1]+=90;}o.position[0]+=x;o.position[2]+=z;}}
 // Tall glazing ribbons sit in actual openings; bands and piers are separate solids.
 // One continuous ribbon per bay bounds high-floor geometry, preserving floor rhythms.
 void face(float w,float y,float h,int floors,int bays,bool stone){
  float pitch=w/bays,pier=stone?.48F:.14F,band=stone?.72F:.24F,step=h/floors,openingHeight=h-.20F;
  array("Facade full height structural pier",{-w/2+pitch,y+openingHeight/2,0},{pier,openingHeight,.34F},stone?wall:trim,bays-1,pitch);
  for(float s:{-1.F,1.F})box("Facade corner return pier",{s*(w/2-pier/4),y+openingHeight/2,0},{pier/2,openingHeight,.34F},stone?wall:trim);
  array("Recessed continuous protected glazing bay",{-w/2+pitch/2,y+openingHeight/2,-.11F},{pitch-pier,openingHeight,.045F},glass,bays,pitch);
  array("Solid horizontal floor spandrel",{0,y+band/2,.025F},{w-pier,band,.30F},stone?wall:accent,1,0,floors,step);
  box("Top facade continuous lintel",{0,y+h-.16F,.025F},{w,.08F,.34F},stone?wall:trim);
  if(!far)array("Fine floor transom at opening heads",{0,y+step-.16F,.075F},{w-pier,.055F,.07F},trim,1,0,floors,step);
 }
 void volume(float x,float z,float w,float dep,float y,float h,int floors,int bays,bool stone){
  for(int q=0;q<4;++q){auto start=d.objects.size();face(q%2?dep-.34F:w,y,h,floors,q%2?std::max(3,bays-1):bays,stone);turn(start,x+(q==1?w/2-.17F:q==3?-w/2+.17F:0),z+(q==0?dep/2:q==2?-dep/2:0),q);}
  // Simple internal service core gives a plausible enclosed centre without covering apertures.
  box("Internal lift and stair service core",{x,y+(h-.12F)/2,z-1},{w*.30F,h-.12F,dep*.32F},base);
 }
 void roofdeck(float x,float z,float w,float dep,float y,bool rear=true){
  // A thin supported perimeter cornice covers all facade head joints, not just the hollow interior.
  float edge=slot==28?.40F:slot==29?.28F:.20F;
  box("Supported waterproof roof deck",{x,y-.06F,z},{w+edge*2,.12F,dep+edge*2},roof);
  for(float s:{-1.F,1.F}){
   if(rear || s>0){box("Roof front rear parapet",{x,y+.38F,z+s*dep/2},{w,.76F,.22F},wall);
   box("Roof front rear coping",{x,y+.80F,z+s*dep/2},{w+.14F,.08F,.36F},trim);}
   box("Roof side parapet butt joined",{x+s*(w/2-.11F),y+.38F,z},{.22F,.76F,dep-.22F},wall);
   box("Roof side coping butt joined",{x+s*(w/2-.11F),y+.80F,z},{.36F,.08F,dep-.36F},trim);
  }
 }
 void plant(float x,float z,float y){
  box("Roof plant raised support plinth",{x,y+.15F,z},{4.4F,.30F,2.4F},base);
  for(float s:{-1.F,1.F}){
   box("Plant steel support rail",{x+s*1.1F,y+.37F,z},{1.7F,.14F,2.0F},dark);
   box("Major roof chiller retained at all LOD",{x+s*1.1F,y+1.04F,z},{1.8F,1.20F,1.9F},equip);
   box("Roof chiller intake grille",{x+s*1.1F,y+1.04F,z+.96F},{1.5F,.85F,.035F},dark);
   box("Roof chiller upper fan cover",{x+s*1.1F,y+1.66F,z},{1.35F,.04F,1.4F},dark);
  }
  box("Sealed equipment pipe upstand",{x+2.6F,y+.27F,z-.6F},{.35F,.54F,.35F},base);
  box("Connected equipment insulated pipe",{x+1.9F,y+.55F,z-.6F},{1.5F,.10F,.10F},equip);
 }
 void podium(float w,float back,float front,float h){
  float dep=front-back,z=(front+back)/2;bool stone=slot!=29;auto podiumFinish=slot==29?accent:wall;
  for(int q:{1,3}){auto st=d.objects.size();face(dep-.34F,.12F,h,2,5,stone);turn(st,q==1?w/2-.17F:-w/2+.17F,z,q);}
  for(float side:{-1.F,1.F}){auto st=d.objects.size();face((w-1.5F)/2,.12F,h,2,3,stone);turn(st,side*(w+1.5F)/4,back,2);}
  box("Service entrance real opening overhead lintel",{0,(2.60F+7.20F)/2,back},{1.5F,7.20F-2.60F,.34F},podiumFinish);
  // Front splits around a genuine 3.2m wide entrance passage.
  for(float s:{-1.F,1.F}){auto st=d.objects.size();float width=(w-3.2F)/2;face(width,.12F,h,2,slot==34?2:3,stone);turn(st,s*(w+3.2F)/4,front,0);}
  box("Entrance tall lintel above clear passage",{0,(h+3.5F)/2+.06F,front},{3.2F,h-3.62F,.34F},podiumFinish);
  for(float x:{-1.6F,1.6F})box("Entrance deep stone return",{x,1.79F,front-.7F},{.16F,3.34F,1.4F},podiumFinish);
  box("Entrance vestibule sheltered soffit",{0,3.53F,front-.7F},{3.2F,.14F,1.4F},accent);
  box("Entrance closed recessed glazed door",{0,1.69F,front-1.42F},{3.04F,3.14F,.06F},glass);
  for(float x:{-1.52F,0.F,1.52F})box("Vestibule door aluminium jamb",{x,1.69F,front-1.375F},{.07F,3.14F,.07F},trim);
  box("Vestibule door head",{0,3.30F,front-1.375F},{3.04F,.08F,.07F},trim);
  box("Entrance canopy anchored into facade lintel",{0,3.67F,front+(slot==34?1.2F:.9F)},{slot==34?10.F:6.F,.22F,slot==34?3.F:2.3F},accent);
  if(slot==34)for(float x:{-4.3F,4.3F})box("Civic broad canopy ground to soffit column",{x,1.84F,front+2.3F},{.22F,3.44F,.22F},trim);
  box("Entrance canopy structural wall beam",{0,3.49F,front+.1F},{slot==34?10.F:6.F,.14F,.34F},trim);
  box("Sheltered vestibule strip light",{0,3.447F,front-.7F},{2.2F,.025F,.18F},lamp);
  box("Tenant directory concrete footing",{3.3F,.22F,front+.8F},{1.1F,.20F,.65F},base);
  box("Tenant directory upright support",{3.3F,1.05F,front+.68F},{.12F,1.46F,.12F},trim);
  box("Japanese tenant directory on supported post",{3.3F,1.7F,front+.8F},{1.0F,1.25F,.12F},trim);
  auto&sg=box("Japanese tenant directory correctly proportioned header plaque",{3.3F,2.15F,front+.8725F},{.88F,.22F,.025F},equip);sg.face_materials[0]=sign;
  for(float y:{1.80F,1.58F,1.36F})box("Tenant directory restrained information rule",{3.3F,y,front+.8725F},{.72F,.025F,.025F},equip);
  box("Service entrance closed rear door",{0,1.36F,back-.08F},{1.5F,2.48F,.07F},trim);
  for(float sx:{-.71F,.71F})box("Service opening metal jamb",{sx,1.36F,back-.13F},{.08F,2.48F,.10F},trim);
  box("Rear electrical cabinet supported at solid spandrel",{w/2-1.F,.70F,back-.28F},{.65F,1.10F,.25F},equip);
  box("Rear cabinet grounded support plinth",{w/2-1.F,.135F,back-.28F},{.70F,.03F,.30F},base);
 }
};
AssetDocument make(std::size_t s,bool far){
 Builder b(s,far);float fw=float(footprints[b.group][0]),fd=float(footprints[b.group][1]);float front=s==28?6.F:s==29?5.F:8.F,back=-10.F,w=s==28?25.F:s==29?20.F:28.F;
 b.box("Whole finished lot structural support",{0,.04F,0},{fw-.12F,.08F,fd-.12F},b.base);
 b.box("Continuous pedestrian plaza and service paving",{0,.10F,0},{fw-.20F,.04F,fd-.20F},b.paving);
 b.podium(w,back,front,7.2F);
 float pz=(front+back)/2,pdep=front-back,pTop=7.32F;
 b.roofdeck(0,pz,w,pdep,pTop);
 float top=0,roofW=0,roofD=0,roofZ=0;
 if(s==28){
  roofW=18.F;roofD=13.F;roofZ=-2.5F;top=72.12F;
  b.volume(0,roofZ,roofW,roofD,pTop,64.8F,18,6,true);
  for(float x:{-9.10F,-3.F,3.F,9.10F})b.box("Headquarters monumental vertical stone rib",{x,39.66F,4.14F},{.46F,64.68F,.44F},b.wall);
  b.box("Headquarters upper shadow cornice",{0,top-.5F,roofZ},{18.9F,.48F,13.8F},b.accent);
 }else if(s==29){
  roofW=13.F;roofD=13.F;roofZ=-2.5F;top=90.92F;
  b.volume(0,roofZ,roofW,roofD,pTop,83.6F,22,6,false);
  for(float x:{-6.62F,6.62F})for(float z:{roofZ-6.4F,roofZ+6.4F})b.box("Aurora slender continuous corner blade",{x,49.06F,z},{.24F,83.48F,.5F},b.accent);
  b.box("Asymmetric tall mechanical crown enclosure",{-3.F,top+3.0F,-3.5F},{4.8F,6.F,7.2F},b.accent);
  b.box("Asymmetric crown cap",{-3.F,top+6.08F,-3.5F},{5.1F,.16F,7.5F},b.trim);
  b.box("Crown ventilation grille",{-3.F,top+3.1F,.12F},{4.2F,4.6F,.045F},b.dark);
  if(!far)b.array("Crown louver supported horizontal blades",{-3.F,top+1.0F,.17F},{4.12F,.06F,.10F},b.trim,1,0,15,.30F);
 }else{
  // Three occupied tiers step back to the north, with deep protected roof terraces.
  b.volume(0,-1.0F,27.F,16.F,pTop,21.6F,6,8,true);b.roofdeck(0,-1.F,27.F,16.F,28.92F,false);
  b.volume(0,-2.8F,23.F,12.4F,28.92F,18.F,5,7,true);b.roofdeck(0,-2.8F,23.F,12.4F,46.92F,false);
  b.volume(0,-4.6F,18.F,8.8F,46.92F,10.8F,3,6,true);top=57.72F;roofW=18.F;roofD=8.8F;roofZ=-4.6F;
  for(auto tier:std::array<std::array<float,3>,2>{{{28.92F,7.F,27.F},{46.92F,3.4F,23.F}}}){
   b.box("Civic terrace internal walking strip",{0,tier[0]+.015F,tier[1]-1.5F},{tier[2]-1.F,.03F,2.1F},b.paving);
   b.box("Civic terrace sheltered access door",{0,tier[0]+1.30F,tier[1]-3.56F},{1.25F,2.6F,.06F},b.trim);
  }
 }
 b.roofdeck(0,roofZ,roofW,roofD,top);b.plant(s==29?2.F:2.5F,roofZ-1.2F,top);
 if(s!=29){b.box("Roof stair and lift overrun enclosure",{-4.1F,top+1.55F,roofZ-1.F},{3.5F,3.1F,3.3F},b.wall);b.box("Lift overrun waterproof cap",{-4.1F,top+3.19F,roofZ-1.F},{3.7F,.18F,3.5F},b.roof);b.box("Roof service access closed door",{-4.1F,top+1.15F,roofZ+.67F},{1.F,2.3F,.05F},b.trim);}
 else b.box("Crown roof access closed door",{-.57F,top+1.15F,-1.F},{.05F,2.3F,1.F},b.trim);
 b.box("Roof maintenance connected walkway",{-.5F,top+.02F,roofZ+1.15F},{7.1F,.04F,1.0F},b.paving);
 b.box("Bicycle bay supported paving",{s==28?-10.F:s==29?-8.F:-13.F,.15F,s==34?12.F:10.F},{3.F,.06F,2.5F},b.paving);
 for(float side:{-1.F,1.F})b.box("Low side boundary clear of frontal pedestrian approach",{side*(fw/2-.18F),.25F,-2.F},{.18F,.26F,fd-5.F},b.base);
 b.box("Rear boundary curb",{0,.25F,-fd/2+.18F},{fw-.36F,.26F,.18F},b.base);
 for(int i=0;i<3;++i){auto wa=b.d.materials[b.wall],ac=b.d.materials[b.accent];wa.base_color=i==0?std::array<float,4>{.73F,.72F,.67F,1}:i==1?std::array<float,4>{.68F,.73F,.73F,1}:std::array<float,4>{.78F,.73F,.65F,1};ac.base_color=i==0?std::array<float,4>{.37F,.40F,.39F,1}:i==1?std::array<float,4>{.29F,.36F,.40F,1}:std::array<float,4>{.44F,.39F,.33F,1};b.d.appearances.push_back({"high-a-"+std::to_string(s)+"-"+std::to_string(i),i==0?"Mineral stone":i==1?"Cool slate":"Warm bronze",i==0?50.F:25.F,{{b.wall,wa},{b.accent,ac}}});}
 return b.d;
}
}
AssetDocument document(std::size_t slot){return make(slot,false);}
AssetDocument distant_document(const AssetDocument& source){int s=index(source);if(s<0)return source;auto d=make(std::size_t(s),true);d.materials=source.materials;d.id=source.id;d.revision=source.revision;d.name=source.name;d.provenance=source.provenance;d.growable=source.growable;d.transform=source.transform;d.appearances.clear();return d;}
}
