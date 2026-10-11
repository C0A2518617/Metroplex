#include "engine/assets/medium_office_c.h"
#include <algorithm>
#include <stdexcept>
namespace metroplex::assets::medium_office_c {
namespace {
using P=std::array<float,3>;using C=std::array<float,4>;
struct Hole{float x,w,lo,hi;bool door=false;};
struct Builder{
 AssetDocument d;bool far;std::size_t slot;
 std::uint16_t wall,accent,trim,roof,glass,concrete,paving,metal,equipment,sign,lamp,wood;
 Builder(std::size_t s,bool f):far(f),slot(s){
  auto it=std::find(indices.begin(),indices.end(),s);if(it==indices.end())throw std::out_of_range("medium office C slot");auto i=std::size_t(it-indices.begin());
  d.id=id(s);d.name=s==54?"Canal Office Block":s==70?"Horizontal Office House":"Civic L Offices";
  d.provenance="Metroplex medium offices v2; original Japanese office design; authored assumed dimensions; no external photographic claim";
  d.growable={true,GrowableBuildingUse::Office,GrowableBuildingDensity::Medium,2,float(footprints[i][0]),float(footprints[i][1]),float(footprints[i][0]),1,1,"japan"};
  wall=mat("Architectural ceramic tile and mineral wall",s==54?C{.66F,.70F,.68F,1}:s==70?C{.79F,.75F,.66F,1}:C{.79F,.80F,.74F,1},s==54?"wall_mortar_light_01":"wall_precast_concrete_cool_03",2.5F);
  accent=mat("Architectural entry and spandrel cladding",s==54?C{.27F,.36F,.35F,1}:s==70?C{.39F,.34F,.29F,1}:C{.48F,.57F,.54F,1});
  trim=mat("Architectural anodized window frames",{.26F,.29F,.29F,1});
  roof=mat("Architectural waterproof roof membrane",{.36F,.38F,.36F,1},"roof_waterproof_concrete_01",3);
  glass=mat("Architectural clear glazing",{.20F,.32F,.36F,.24F});d.materials[glass].roughness=.18F;d.materials[glass].reflectivity=.3F;
  concrete=mat("Protected concrete structure",{.58F,.60F,.56F,1},"concrete001",3);
  paving=mat("Protected continuous arrival paving",{.66F,.65F,.60F,1},"concrete001",2);
  metal=mat("Protected service metal",{.22F,.25F,.25F,1});equipment=mat("Protected equipment enamel",{.74F,.76F,.72F,1});
  sign=mat("Protected tenant directory",{1,1,1,1},"sign_office_design",1);
  lamp=mat("Metropolitan continuous emission: entry and office light",{.98F,.89F,.72F,1});d.materials[lamp].emission=.6F;
  wood=mat("Protected lobby timber",{.48F,.36F,.25F,1});
 }
 std::uint16_t mat(const char*n,C c,const char*t="",float scale=1){auto i=std::uint16_t(d.materials.size());d.materials.push_back({n,t,.025F,.8F,0,c,scale});return i;}
 AssetObject& box(std::string n,P p,P size,std::uint16_t m){AssetObject o;o.id=std::uint32_t(d.objects.size()+1);o.name=std::move(n);o.position=p;o.dimensions=size;o.face_materials.fill(m);d.objects.push_back(o);return d.objects.back();}
 void turn(std::size_t start,float x,float z,int q){for(auto i=start;i<d.objects.size();++i){auto&o=d.objects[i];for(int k=0;k<q;++k){float a=o.position[0];o.position[0]=o.position[2];o.position[2]=-a;float t=o.array_spacing[0];o.array_spacing[0]=o.array_spacing[2];o.array_spacing[2]=-t;std::swap(o.array_count[0],o.array_count[2]);o.rotation_degrees[1]+=90;}o.position[0]+=x;o.position[2]+=z;}}
 void repeat(std::size_t start,int floors,float rise){for(auto i=start;i<d.objects.size();++i){d.objects[i].array_count[1]=std::uint16_t(floors);d.objects[i].array_spacing[1]=rise;}}
 void facade(float w,float z,float lo,float hi,std::vector<Hole> holes){
  std::sort(holes.begin(),holes.end(),[](auto a,auto b){return a.x<b.x;});float cur=-w/2;
  for(auto h:holes){float l=h.x-h.w/2,r=h.x+h.w/2,cy=(h.lo+h.hi)/2,hh=h.hi-h.lo;
   if(l>cur+.001F)box("Opening full height structural pier",{(cur+l)/2,(lo+hi)/2,z},{l-cur,hi-lo,.26F},wall);
   if(h.lo>lo)box("Opening lower spandrel",{h.x,(lo+h.lo)/2,z},{h.w,h.lo-lo,.26F},wall);
   if(h.hi<hi)box("Opening upper lintel",{h.x,(hi+h.hi)/2,z},{h.w,hi-h.hi,.26F},wall);
   for(float x:{l+.035F,r-.035F})box("Window jamb [face +Z]",{x,cy,z+.025F},{.07F,hh,.29F},trim);
   for(float y:{h.lo+.035F,h.hi-.035F})box("Window head and sill",{h.x,y,z+.025F},{h.w-.14F,.07F,.29F},trim);
   box(h.door?"Entrance closed glass sliding doors":"Office recessed glass",{h.x,cy,z-.065F},{h.w-.14F,hh-.14F,.025F},glass);
   if(!far){box("Slender window meeting stile",{h.x,cy,z+.04F},{.035F,hh-.14F,.09F},trim);if(h.door)box("Entrance pull handle",{h.x+.15F,1.12F,z+.12F},{.035F,.40F,.04F},metal);}
   cur=r;
  }
  if(cur<w/2-.001F)box("Opening end structural pier",{(cur+w/2)/2,(lo+hi)/2,z},{w/2-cur,hi-lo,.26F},wall);
 }
 void elevation(float x,float z,int q,float w,float lo,float hi,std::vector<Hole> holes,int n=1,float rise=3.25F){auto st=d.objects.size();facade(w,0,lo,hi,std::move(holes));repeat(st,n,rise);turn(st,x,z,q);}
 std::vector<Hole> windows(float w,int n,float lo,float hi){std::vector<Hole> h;float pitch=w/float(n);for(int k=0;k<n;++k)h.push_back({-w/2+pitch*(float(k)+.5F),pitch-.60F,lo,hi});return h;}
 std::vector<Hole> entry_windows(float w,int n,bool left){auto h=windows(w,n,.75F,2.7F);auto& edge=left?h.back():h.front();edge.w-=.75F;edge.x+=left?-.375F:.375F;return h;}
 void roofdeck(float x,float z,float w,float dep,float y){
  box("Roof continuous supported waterproof deck",{x,y,z},{w,.20F,dep},roof);
  for(float xx:{x-w/2+.12F,x+w/2-.12F}){box("Roof side parapet",{xx,y+.37F,z},{.24F,.55F,dep},wall);box("Roof side metal coping",{xx,y+.665F,z},{.30F,.04F,dep+.06F},trim);}
  for(float zz:{z-dep/2+.12F,z+dep/2-.12F}){box("Roof end parapet",{x,y+.37F,zz},{w-.48F,.55F,.24F},wall);box("Roof end metal coping",{x,y+.665F,zz},{w-.54F,.04F,.30F},trim);}
 }
 void hvac(float x,float z,float y){box("HVAC roof bearing curb",{x,y+.20F,z},{1.60F,.20F,1.1F},concrete);box("HVAC cabinet",{x,y+.78F,z},{1.40F,.96F,.87F},equipment);if(!far){auto&o=box("HVAC outward louvers",{x,y+.43F,z+.453F},{1.15F,.045F,.025F},metal);o.array_count[1]=9;o.array_spacing[1]=.083F;box("HVAC refrigerant roof duct",{x+1.25F,y+.25F,z},{1.1F,.14F,.14F},equipment);}}
 void drain(float x,float z,float h){if(far)return;box("Continuous rainwater downpipe",{x,h/2+.04F,z},{.09F,h-.08F,.09F},metal);box("Downpipe connected ground gully",{x,.065F,z},{.32F,.03F,.32F},metal);}
 void entry(float x,float front,float recess,float width){
  elevation(x,front-recess,0,width,.08F,3.15F,{{0,1.8F,.08F,2.6F,true}});
  for(float xx:{x-width/2+.13F,x+width/2-.13F})box("Deep entrance side reveal",{xx,1.61F,front-recess/2},{.26F,3.06F,recess+.26F},accent);
  box("Entry supported ceiling",{x,3.06F,front-recess/2},{width,.18F,recess+.26F},accent);
  box("Entry ceiling downlight",{x,2.9525F,front-recess*.5F},{.8F,.035F,.18F},lamp);
  box("Tenant directory wall backing",{x-width/2-.42F,1.62F,front+.165F},{.62F,.96F,.08F},equipment).face_materials[0]=sign;
  if(!far){for(int k=0;k<4;++k)box("Tenant directory recessed separator",{x-width/2-.42F,1.29F+float(k)*.21F,front+.211F},{.56F,.014F,.016F},metal);
   box("Shared mail cabinet",{x+width/2+.38F,1.1F,front+.19F},{.55F,.48F,.15F},metal);}
  // Lobby is the only furnished interior; upper offices have structural floors, no fitout.
  box("Lobby reception grounded cabinet",{x+.85F,.65F,front-recess-1.1F},{1.3F,1.14F,.55F},wood);
  box("Lobby reception worktop",{x+.85F,1.25F,front-recess-1.1F},{1.4F,.07F,.62F},equipment);
 }
 void site(){float w=d.growable.footprint_width,dep=d.growable.footprint_depth;box("Complete grounded paved office lot",{0,.04F,0},{w-.12F,.08F,dep-.12F},paving);for(float x:{-w/2+.14F,w/2-.14F})box("Low side site boundary",{x,.20F,-1},{.12F,.24F,dep-2.5F},concrete);box("Rear site boundary",{0,.20F,-dep/2+.14F},{w-.16F,.24F,.12F},concrete);}
 void palettes(){d.appearances.push_back({"original","Original mineral palette",.60F,{{wall,d.materials[wall]}}});
  auto add=[&](const char*key,const char*name,float weight,C wc,C ac,C tc){AssetAppearanceVariant v{key,name,weight,{}};for(auto [m,c]:std::array<std::pair<std::uint16_t,C>,3>{{{wall,wc},{accent,ac},{trim,tc}}}){auto a=d.materials[m];a.base_color=c;v.overrides.push_back({m,a});}d.appearances.push_back(std::move(v));};
  if(slot==54){add("pearl-slate","Pearl tile and slate",.25F,{.79F,.80F,.77F,1},{.31F,.36F,.42F,1},{.31F,.34F,.37F,1});add("sand-bronze","Sand tile and bronze",.15F,{.72F,.66F,.55F,1},{.40F,.35F,.29F,1},{.34F,.29F,.24F,1});}
  else if(slot==70){add("chalk-olive","Chalk and olive",.25F,{.83F,.83F,.75F,1},{.40F,.45F,.34F,1},{.29F,.32F,.26F,1});add("clay-graphite","Clay and graphite",.15F,{.65F,.59F,.54F,1},{.28F,.29F,.31F,1},{.31F,.32F,.33F,1});}
  else{add("limestone-umber","Limestone and umber",.25F,{.78F,.75F,.64F,1},{.52F,.46F,.37F,1},{.36F,.32F,.27F,1});add("chalk-blue","Chalk and blue grey",.15F,{.84F,.85F,.81F,1},{.42F,.50F,.59F,1},{.31F,.36F,.42F,1});}
 }
};
AssetDocument make(std::size_t slot,bool far){Builder b(slot,far);b.site();
 if(slot==54 || slot==70){
  const bool canal=slot==54;const float w=canal?12.F:18.F,dep=canal?9.F:7.6F,front=canal?3.F:2.5F,back=front-dep,cz=(front+back)/2,rise=canal?3.25F:3.35F;const int floors=canal?5:3;float top=.18F+float(floors)*rise;
  const float entryx=canal?2.8F:0.F,ew=3.2F,recess=canal?1.F:1.2F;
  float leftwidth=entryx-ew/2+w/2,rightwidth=w/2-entryx-ew/2;
  b.elevation(-w/2+leftwidth/2,front,0,leftwidth,.08F,rise+.08F,b.entry_windows(leftwidth,2,true));
  b.elevation(entryx+ew/2+rightwidth/2,front,0,rightwidth,.08F,rise+.08F,rightwidth>2?b.entry_windows(rightwidth,1,false):std::vector<Hole>{});
  b.entry(entryx,front,recess,ew);
  b.box("Recess spanning structural lintel",{entryx,(3.15F+rise+.08F)/2,front},{ew,rise+.08F-3.15F,.28F},b.accent);
  b.elevation(0,front,0,w,rise+.08F,2*rise+.08F,b.windows(w,canal?4:5,rise+.82F,2*rise-.38F),floors-1,rise);
  b.elevation(0,back,2,w,.08F,rise+.08F,b.windows(w,canal?3:4,1.15F,2.65F),floors,rise);
  for(float x:{-w/2+.02F,w/2-.02F})b.elevation(x,cz,x>0?1:3,dep-.26F,.08F,rise+.08F,b.windows(dep-.26F,canal?2:2,1.05F,2.62F),floors,rise);
  auto st=b.d.objects.size();b.box("Continuous supported office storey slab",{0,rise-.02F,cz},{w-.28F,.20F,dep-.28F},b.concrete);b.repeat(st,floors-1,rise);
  b.roofdeck(0,cz,w,dep,top);
  if(canal){
   auto&o=b.box("Ceramic tile horizontal floor stringcourse",{0,rise+.18F,front+.158F},{w+.04F,.22F,.08F},b.accent);o.array_count[1]=4;o.array_spacing[1]=rise;
   for(float x:{-5.88F,5.88F})b.box("Tile corner vertical border",{x,top/2,front+.151F},{.16F,top-.08F,.065F},b.accent);
   b.box("Entry cantilever supported canopy",{entryx,3.04F,front+.64F},{4.1F,.18F,1.6F},b.trim);
   b.box("Roof access headhouse grounded on roof",{-3.8F,top+1.16F,-3.8F},{2.7F,2.12F,2.65F},b.wall);
   b.box("Headhouse waterproof cap",{-3.8F,top+2.26F,-3.8F},{2.94F,.14F,2.89F},b.roof);
   b.box("Roof access outward door",{-3.8F,top+1.05F,-2.453F},{.90F,1.9F,.04F},b.equipment);
   b.hvac(1.5F,-3.6F,top);b.hvac(3.7F,-3.6F,top);
   b.box("Roof water tank supported curb",{1.8F,top+.24F,-.4F},{2.3F,.28F,1.9F},b.concrete);b.box("Roof sectional water tank",{1.8F,top+1.0F,-.4F},{2.1F,1.24F,1.7F},b.equipment);
   if(!far){b.box("Water tank connected feed riser",{2.97F,top+.82F,-.4F},{.10F,1.45F,.10F},b.metal);b.box("Water tank feed horizontal connection",{2.77F,top+1.5F,-.4F},{.50F,.10F,.10F},b.metal);
    auto&t=b.box("Ceramic spandrel horizontal tile joints",{0,rise+.48F,front+.135F},{w-.3F,.014F,.02F},b.trim);t.array_count[1]=4;t.array_spacing[1]=rise;}
  }else{
   auto&o=b.box("Horizontal projecting concrete brow",{0,rise+.15F,front+.32F},{w+.30F,.24F,.91F},b.accent);o.array_count[1]=2;o.array_spacing[1]=rise;
   b.box("Broad office entrance canopy",{0,2.94F,front+.90F},{5.5F,.20F,2.2F},b.accent);
   for(float x:{-2.55F,2.55F})b.box("Canopy load bearing columns",{x,1.46F,front+1.80F},{.18F,2.76F,.18F},b.trim);
   b.hvac(-4.5F,-2.8F,top);b.hvac(-1.8F,-2.8F,top);
   b.box("Roof low access enclosure",{5.8F,top+1.10F,-2.4F},{3.F,2.F,2.6F},b.wall);b.box("Roof access cap",{5.8F,top+2.18F,-2.4F},{3.2F,.16F,2.8F},b.roof);
   b.box("Roof access outward door",{5.8F,top+1.06F,-1.083F},{.90F,1.9F,.035F},b.equipment);
   if(!far){auto&o2=b.box("Entry timber lining horizontal joints",{-1.45F,1.0F,front-.6F},{.02F,.018F,1.05F},b.wood);o2.array_count[1]=10;o2.array_spacing[1]=.18F;}
  }
  b.drain(-w/2-.11F,back+.2F,top+.3F);b.drain(w/2+.11F,back+.2F,top+.3F);
  b.box("Rear meter cabinet attached to wall",{canal?2.F:4.5F,1.35F,back-.24F},{.38F,.80F,.20F},b.equipment);
  if(!far)b.box("Rear meter grounded conduit",{canal?2.F:4.5F,.57F,back-.22F},{.06F,1.F,.06F},b.metal);
 }else{
  constexpr float rise=3.25F,top=13.18F,back=-6.5F,front=-1.5F;
  // L plan: rear bar x[-8.5,8.5], z[-6.5,-1.5]; left wing x[-8.5,-2.5], z[-1.5,5.5].
  b.elevation(0,back,2,17,.08F,3.33F,b.windows(17,5,1.0F,2.68F),4,rise);
  b.elevation(8.48F,-4.F,1,4.74F,.08F,3.33F,b.windows(4.74F,1,1.F,2.68F),4,rise);
  b.elevation(-8.48F,-.5F,3,11.74F,.08F,3.33F,b.windows(11.74F,3,1.F,2.68F),4,rise);
  b.elevation(-5.5F,5.5F,0,6,.08F,3.33F,b.windows(6,2,.90F,2.7F),4,rise);
  b.elevation(-2.52F,2.F,1,6.74F,.08F,3.33F,b.windows(6.74F,2,.90F,2.7F),4,rise);
  // Court rear wall starts at the inside corner, leaving the left wing connected.
  b.elevation(-.45F,front,0,4.1F,.08F,3.33F,b.entry_windows(4.1F,1,true));
  b.elevation(6.45F,front,0,4.1F,.08F,3.33F,b.entry_windows(4.1F,1,false));
  b.entry(3.F,front,1.F,2.8F);
  b.box("Civic entry structural lintel",{3.F,3.24F,front},{2.8F,.18F,.28F},b.accent);
  b.elevation(3.F,front,0,11.F,3.33F,6.58F,b.windows(11,4,4.1F,6.2F),3,rise);
  auto st=b.d.objects.size();b.box("Rear wing supported structural storey slab",{0,3.23F,-4.F},{16.72F,.20F,4.72F},b.concrete);b.box("Left wing supported structural storey slab",{-5.5F,3.23F,2.F},{5.72F,.20F,7.28F},b.concrete);b.repeat(st,3,rise);
  // Two waterproof decks meet without an internal parapet across the roof walk.
  b.box("L rear continuous waterproof roof",{0,top,-4.F},{17,.20F,5},b.roof);b.box("L left continuous waterproof roof",{-5.5F,top,2.F},{6,.20F,7},b.roof);
  for(auto a:std::array<std::array<float,4>,6>{{{0,back+.12F,16.52F,.24F},{-8.38F,-.5F,.24F,12.F},{8.38F,-4.F,.24F,5.F},{-5.5F,5.38F,5.52F,.24F},{-2.62F,2.F,.24F,7.F},{2.88F,-1.62F,10.76F,.24F}}}){b.box("L roof perimeter parapet",{a[0],top+.38F,a[1]},{a[2],.56F,a[3]},b.wall);b.box("L roof perimeter coping",{a[0],top+.69F,a[1]},{a[2],.06F,a[3]},b.trim);}
  b.box("Court sheltered entrance roof",{3.F,3.02F,.05F},{4.6F,.20F,3.4F},b.accent);
  for(float x:{.9F,5.1F})b.box("Court canopy grounded posts",{x,1.50F,1.5F},{.20F,2.84F,.20F},b.trim);
  auto&o=b.box("Civic wing broad green spandrel band",{-5.5F,3.55F,5.665F},{6,.42F,.09F},b.accent);o.array_count[1]=3;o.array_spacing[1]=rise;
  b.hvac(-5.4F,-4.6F,top);b.hvac(-2.8F,-4.6F,top);
  b.box("Civic roof access stair headhouse",{5.6F,top+1.12F,-4.1F},{3.0F,2.04F,2.6F},b.wall);b.box("Civic access roof cap",{5.6F,top+2.23F,-4.1F},{3.2F,.18F,2.8F},b.roof);b.box("Civic roof access outward door",{5.6F,top+1.05F,-2.783F},{.9F,1.90F,.035F},b.equipment);
  b.drain(-8.64F,-6.2F,top+.4F);b.drain(8.64F,-6.2F,top+.4F);
  b.box("Court bench timber seat",{6.9F,.50F,3.1F},{2.3F,.12F,.5F},b.wood);for(float x:{6.05F,7.75F})b.box("Court bench grounded concrete supports",{x,.29F,3.1F},{.22F,.42F,.46F},b.concrete);
 }
 b.palettes();return b.d;
}
}
AssetDocument document(std::size_t slot){return make(slot,false);}
AssetDocument distant_document(const AssetDocument& source){int slot=index(source);if(slot<0)return source;auto d=make(std::size_t(slot),true);d.materials=source.materials;d.id=source.id;d.revision=source.revision;d.name=source.name;d.provenance=source.provenance;d.growable=source.growable;d.transform=source.transform;d.appearances.clear();return d;}
}
