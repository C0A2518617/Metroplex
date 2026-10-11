#include "engine/assets/high_office_c.h"
#include <algorithm>
#include <stdexcept>
namespace metroplex::assets::high_office_c {
namespace {
using P=std::array<float,3>;using C=std::array<float,4>;
struct Hole{float x,w,lo,hi;bool door=false;bool opaque=false;};
struct Builder{
 AssetDocument d;bool far;std::size_t slot;
 std::uint16_t wall,accent,trim,roof,glass,concrete,paving,metal,equipment,sign,lamp,wood;
 Builder(std::size_t s,bool f):far(f),slot(s){
  auto it=std::find(indices.begin(),indices.end(),s);if(it==indices.end())throw std::out_of_range("high office C slot");auto i=std::size_t(it-indices.begin());
  d.id=id(s);d.name=s==72?"Business Garden Court":s==77?"Aster Blade Offices":s==78?"Nami Crown Offices":"Mirai Exchange";
  d.provenance="Metroplex high offices v2; original Japanese office design; authored assumed dimensions; no external photographic claim";
  d.growable={true,GrowableBuildingUse::Office,GrowableBuildingDensity::High,3,float(footprints[i][0]),float(footprints[i][1]),float(footprints[i][0]),1,1,"japan"};
  wall=mat("Architectural ceramic tile and mineral wall",s==72?C{.66F,.70F,.68F,1}:s==77?C{.79F,.75F,.66F,1}:C{.79F,.80F,.74F,1},s==72?"wall_mortar_light_01":"wall_precast_concrete_cool_03",2.5F);
  accent=mat("Architectural entry and spandrel cladding",s==72?C{.27F,.36F,.35F,1}:s==77?C{.39F,.34F,.29F,1}:C{.48F,.57F,.54F,1});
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
   if(!h.opaque)box(h.door?"Entrance closed glass sliding doors":"Office recessed glass",{h.x,cy,z-.065F},{h.w-.14F,hh-.14F,.025F},glass);
   if(!far&&!h.opaque){box("Slender window meeting stile",{h.x,cy,z+.04F},{.035F,hh-.14F,.09F},trim);if(h.door)box("Entrance pull handle",{h.x+.15F,1.12F,z+.12F},{.035F,.40F,.04F},metal);}
   cur=r;
  }
  if(cur<w/2-.001F)box("Opening end structural pier",{(cur+w/2)/2,(lo+hi)/2,z},{w/2-cur,hi-lo,.26F},wall);
 }
 void elevation(float x,float z,int q,float w,float lo,float hi,std::vector<Hole> holes,int n=1,float rise=3.25F){auto st=d.objects.size();facade(w,0,lo,hi,std::move(holes));repeat(st,n,rise);turn(st,x,z,q);}
 std::vector<Hole> windows(float w,int n,float lo,float hi){std::vector<Hole> h;float pitch=w/float(n);for(int k=0;k<n;++k)h.push_back({-w/2+pitch*(float(k)+.5F),pitch-.60F,lo,hi});return h;}
 std::vector<Hole> entry_windows(float w,int n,bool left){auto h=windows(w,n,.75F,2.7F);auto& edge=left?h.back():h.front();edge.w-=.75F;edge.x+=left?-.375F:.375F;return h;}
 void roofdeck(float x,float z,float w,float dep,float y){
  box("Roof continuous supported waterproof deck",{x,y,z},{w-.02F,.20F,dep-.02F},roof);
  for(float xx:{x-w/2+.12F,x+w/2-.12F}){box("Roof side parapet",{xx,y+.375F,z},{.24F,.55F,dep},wall);box("Roof side metal coping",{xx,y+.665F,z},{.30F,.04F,dep+.06F},trim);}
  for(float zz:{z-dep/2+.12F,z+dep/2-.12F}){box("Roof end parapet",{x,y+.375F,zz},{w-.48F,.55F,.24F},wall);box("Roof end metal coping",{x,y+.665F,zz},{w-.54F,.04F,.30F},trim);}
 }
 void hvac(float x,float z,float y){box("HVAC roof bearing curb",{x,y+.20F,z},{1.60F,.20F,1.1F},concrete);box("HVAC cabinet",{x,y+.78F,z},{1.40F,.96F,.87F},equipment);if(!far){auto&o=box("HVAC outward louvers",{x,y+.43F,z+.453F},{1.15F,.045F,.025F},metal);o.array_count[1]=9;o.array_spacing[1]=.083F;}}
 void drain(float x,float z,float h){if(far)return;box("Continuous rainwater downpipe",{x,h/2+.04F,z},{.09F,h-.08F,.09F},metal);box("Downpipe connected ground gully",{x,.065F,z},{.32F,.03F,.32F},metal);}
 void entry(float x,float front,float recess,float width){
  elevation(x,front-recess,0,width-.52F,.08F,3.15F,{{0,1.8F,.08F,2.6F,true}});
  for(float xx:{x-width/2+.13F,x+width/2-.13F})box("Deep entrance side reveal",{xx,1.61F,front-recess/2},{.26F,3.06F,recess+.26F},accent);
  box("Entry supported ceiling",{x,3.06F,front-recess/2+.13F},{width-.52F,.18F,recess},accent);
  box("Entry ceiling downlight",{x,2.9525F,front-recess*.5F},{.8F,.035F,.18F},lamp);
  box("Tenant directory wall backing",{x-width/2-.36F,1.62F,front+.165F},{.55F,.96F,.08F},equipment);
  box("Tenant directory landscape tenant plaque",{x-width/2-.36F,1.89F,front+.208F},{.49F,.1225F,.006F},equipment).face_materials[0]=sign;
  if(!far){for(int k=0;k<3;++k)box("Tenant directory recessed separator",{x-width/2-.36F,1.29F+float(k)*.21F,front+.211F},{.49F,.014F,.016F},metal);
   box("Shared mail cabinet",{x+width/2+.38F,1.1F,front+.19F},{.55F,.48F,.15F},metal);}
  // Lobby is the only furnished interior; upper offices have structural floors, no fitout.
  box("Lobby reception grounded cabinet",{x+.85F,.65F,front-recess-1.1F},{1.3F,1.14F,.55F},wood);
  box("Lobby reception worktop",{x+.85F,1.25F,front-recess-1.1F},{1.4F,.07F,.62F},equipment);
 }
 void site(){float w=d.growable.footprint_width,dep=d.growable.footprint_depth;box("Complete grounded paved office lot",{0,.04F,0},{w-.12F,.08F,dep-.12F},paving);for(float x:{-w/2+.14F,w/2-.14F})box("Low side site boundary",{x,.20F,-1},{.12F,.24F,dep-2.5F},concrete);box("Rear site boundary",{0,.20F,-dep/2+.14F},{w-.16F,.24F,.12F},concrete);}
 void shell(float x,float z,float w,float dep,float base,int floors,float rise,bool fins=false){
  float h=float(floors)*rise,top=base+h;
  // No opaque full-block core behind glazing: four separate elevation skins around floors.
  for(int q=0;q<4;++q){float sw=q%2?dep-.28F:w;float sx=x+(q==1?w/2:q==3?-w/2:0),sz=z+(q==0?dep/2:q==2?-dep/2:0);
   auto st=d.objects.size();
   box("Tower opaque insulated spandrel",{0,base+.43F,0},{sw,.86F,.28F},accent);
   box("Tower continuous recessed glass ribbon",{0,base+(rise+.86F)/2,-.075F},{sw-.24F,rise-.86F,.035F},glass);
   box("Tower upper window rail",{0,base+rise-.035F,.03F},{sw-.20F,.07F,.20F},trim);
   repeat(st,floors,rise);turn(st,sx,sz,q);
   st=d.objects.size();int bays=std::max(2,int(sw/2.5F));
   auto&o=box(fins?"Blade full height projecting vertical fins":"Continuous curtain wall vertical mullions",{-sw/2+.12F,base+(h-.08F)/2,.045F},{fins?.18F:.09F,h-.08F,fins?.62F:.22F},fins?wall:trim);
   o.array_count[0]=std::uint16_t(bays+1);o.array_spacing[0]=(sw-.24F)/float(bays);turn(st,sx,sz,q);
  }
  auto st=d.objects.size();box("Tower recessed load bearing storey plates",{x,base+.10F,z},{w-.32F,.20F,dep-.32F},concrete);repeat(st,floors,rise);
  // Continuous compact core establishes support; it does not fill perimeter office glazing.
  box("Tower structural lift and service core",{x,base+h/2,z-dep*.12F},{w*.28F,h,dep*.33F},wall);
  roofdeck(x,z,w,dep,top);
 }
 void podium(float w,float dep,float front,float h){
  float back=front-dep,cz=(front+back)/2;
  float side=(w-4.F)/2;
  auto left=entry_windows(side,2,true);for(auto&v:left)v.hi=h-.6F;
  elevation(-2-side/2,front,0,side,.08F,h,left);
  auto right=entry_windows(side,2,false);for(auto&v:right)v.hi=h-.6F;
  elevation(2+side/2,front,0,side,.08F,h,right);
  entry(0,front,1.4F,4);
  if(slot==79){
   box("Public lobby transom lower beam",{0,3.25F,front},{4,.20F,.28F},accent);
   box("Public lobby transom upper beam",{0,h-.125F,front},{4,.25F,.28F},accent);
   for(float x:{-1.9F,1.9F})box("Public lobby transom structural jamb",{x,(3.35F+h-.25F)/2,front},{.20F,h-.25F-3.35F,.28F},trim);
   box("Public lobby tall transom glazing",{0,(3.35F+h-.25F)/2,front-.065F},{3.60F,h-.25F-3.35F,.025F},glass);
  }else box("Main lobby high structural lintel",{0,(h+3.15F)/2,front},{4,h-3.15F,.28F},accent);
  for(float x:{-w/2+.02F,w/2-.02F})elevation(x,cz,x>0?1:3,dep-.26F,.08F,h,windows(dep-.26F,3,.8F,h-.65F));
  auto rear=windows(w,3,1.0F,h-.65F);
  // q=2 reverses local X: this aperture reaches the ground at world X=+w*.33.
  rear.front()={-w*.33F,1.20F,.08F,2.24F,true,true};
  elevation(0,back,2,w,.08F,h,rear);
  box("Public lobby continuous ceiling",{0,h-.10F,cz},{w-.30F,.20F,dep-.30F},concrete);
  box("Lobby rear structural service core",{0,h/2,back+2},{3,h-.16F,3},wall);
  float canopy_width=slot==79?8.4F:slot==77?5.2F:6.2F;
  box("Street entrance cantilever canopy",{0,3.48F,front+.85F},{canopy_width,.24F,2.1F},trim);
  float post=canopy_width/2-.25F;
  for(float x:{-post,post})box("Canopy ground to soffit support",{x,1.72F,front+1.65F},{.20F,3.28F,.20F},trim);
  box("Service rear flush door",{w*.33F,1.16F,back-.025F},{1.06F,2.02F,.05F},equipment);
  box("Rear electrical cabinet wall mounted",{-w/6.F,1.3F,back-.22F},{.50F,1.1F,.20F},equipment);
  if(!far)box("Rear electrical connected ground conduit",{-w/6.F,.45F,back-.2F},{.06F,.74F,.06F},metal);
 }
 void plant(float x,float z,float y,float w=3.2F){
  box("Roof mechanical room supported walls",{x,y+1.7F,z},{w,3.20F,3.F},wall);
  box("Roof mechanical room waterproof cap",{x,y+3.38F,z},{w+.20F,.16F,3.20F},roof);
  box("Roof mechanical room access door",{x,y+1.16F,z+1.52F},{.95F,2.12F,.04F},equipment);
  hvac(x-w/2-2.1F,z,y);hvac(x+w/2+2.1F,z,y);
  box("Mechanical horizontal duct connecting cabinets",{x,y+.30F,z-.65F},{w+4.2F,.20F,.24F},equipment);
  box("Mechanical main duct through roof",{x,y+.30F,z-.65F},{.34F,.40F,.34F},metal);
  for(float xx:{x-w/2-2.1F,x+w/2+2.1F}){
   box("Mechanical connected cabinet branch",{xx,y+.42F,z-.54F},{.24F,.20F,.38F},equipment);
   box("Mechanical branch bearing curb",{xx,y+.21F,z-.65F},{.32F,.22F,.28F},concrete);
  }
 }
 void palettes(){d.appearances.push_back({"original","Original mineral palette",.60F,{{wall,d.materials[wall]}}});
  auto add=[&](const char*key,const char*name,float weight,C wc,C ac,C tc){AssetAppearanceVariant v{key,name,weight,{}};for(auto [m,c]:std::array<std::pair<std::uint16_t,C>,3>{{{wall,wc},{accent,ac},{trim,tc}}}){auto a=d.materials[m];a.base_color=c;v.overrides.push_back({m,a});}d.appearances.push_back(std::move(v));};
  if(slot==72){add("pearl-slate","Pearl tile and slate",.25F,{.79F,.80F,.77F,1},{.31F,.36F,.42F,1},{.31F,.34F,.37F,1});add("sand-bronze","Sand tile and bronze",.15F,{.72F,.66F,.55F,1},{.40F,.35F,.29F,1},{.34F,.29F,.24F,1});}
  else if(slot==77){add("chalk-olive","Chalk and olive",.25F,{.83F,.83F,.75F,1},{.40F,.45F,.34F,1},{.29F,.32F,.26F,1});add("clay-graphite","Clay and graphite",.15F,{.65F,.59F,.54F,1},{.28F,.29F,.31F,1},{.31F,.32F,.33F,1});}
  else{add("limestone-umber","Limestone and umber",.25F,{.78F,.75F,.64F,1},{.52F,.46F,.37F,1},{.36F,.32F,.27F,1});add("chalk-blue","Chalk and blue grey",.15F,{.84F,.85F,.81F,1},{.42F,.50F,.59F,1},{.31F,.36F,.42F,1});}
 }
};
AssetDocument make(std::size_t slot,bool far){Builder b(slot,far);b.site();
 if(slot==72){
  // Public court, two low wings, and a genuinely tall rear office bar.
  b.podium(20,11,1,4.8F);b.shell(0,-4.5F,20,11,4.8F,10,3.4F);
  for(float x:{-8.F,8.F}){b.shell(x,5.6F,4,6.8F,.08F,2,3.4F);}
  b.plant(0,-6,38.8F,4);
  for(float x:{-4.4F,4.4F}){
   b.box("Court bench continuous timber seat",{x,.53F,6.F},{.6F,.14F,3.F},b.wood);
   for(float z:{5.F,7.F})b.box("Court bench grounded bearing",{x,.285F,z},{.48F,.41F,.28F},b.concrete);
  }
  auto soil=b.mat("Protected garden bed soil",{.25F,.22F,.17F,1});
  auto leaf=b.mat("Protected evergreen courtyard shrubs",{.23F,.35F,.24F,1});
  for(float x:{-3.5F,3.5F}){
   b.box("Court planter ground bearing base",{x,.18F,9.F},{2.4F,.20F,1.6F},b.concrete);
   b.box("Court planter supported growing medium",{x,.40F,9.F},{2.16F,.24F,1.36F},soil);
   for(float xx:{x-1.14F,x+1.14F})b.box("Court planter end curb",{xx,.43F,9.F},{.12F,.30F,1.6F},b.wall);
   for(float z:{8.26F,9.74F})b.box("Court planter side curb",{x,.43F,z},{2.16F,.30F,.12F},b.wall);
   for(float xx:{x-.70F,x,x+.70F}){
    b.box("Evergreen shrub grounded stem",{xx,.70F,9.F},{.09F,.36F,.09F},b.wood);
    auto&o=b.box("Evergreen shrub bounded crown",{xx,.98F,9.F},{.90F,.65F,.95F},leaf);o.kind=AssetObjectKind::Sphere;o.segments=far?6:8;
   }
  }
  b.box("Garden court rainwater trench",{0,.09F,10.5F},{10,.02F,.16F},b.metal);
 }else if(slot==77){
  b.podium(12,15,6,5.2F);b.roofdeck(0,-1.5F,12,15,5.2F);b.shell(0,-1.5F,11,14,5.2F,15,3.35F,true);
  // Off-centre stone service blade continues from podium to roof, not a floating fin.
  b.box("Aster continuous service spine",{-4.7F,28.8F,-1.5F},{1.25F,57.44F,13.7F},b.wall);
  b.plant(1,-3,55.45F,2.8F);
  b.box("Aster restrained rooftop blade",{-4.7F,58.65F,-1.5F},{1.25F,2.26F,13.7F},b.wall);
 }else if(slot==78){
  b.podium(18,16,6,5.4F);b.roofdeck(0,-2,18,16,5.4F);b.shell(0,-2,17,15,5.4F,12,3.4F);
  b.shell(0,-2.5F,13,12,46.2F,2,3.4F);
  b.shell(0,-3,9,9,53.F,2,3.4F);
  b.plant(0,-3.5F,59.8F,2.6F);
 }else{
  b.podium(22,18,7,6.4F);b.roofdeck(0,-2,22,18,6.4F);b.shell(-2,-2,17,15,6.4F,10,3.6F);
  b.shell(-3,-3,13,12,42.4F,2,3.6F);b.plant(-3,-4,49.6F,3.4F);
  // A lower east annex makes the ground-level exchange and asymmetric terrace readable.
  b.shell(8.8F,-2,3.6F,15,6.4F,3,3.6F);
  b.box("Exchange public lobby external transom",{0,4.7F,7.19F},{21.5F,.20F,.20F},b.trim);
 }
 b.palettes();return b.d;
}
}
AssetDocument document(std::size_t slot){return make(slot,false);}
AssetDocument distant_document(const AssetDocument& source){int slot=index(source);if(slot<0)return source;auto d=make(std::size_t(slot),true);d.materials=source.materials;d.id=source.id;d.revision=source.revision;d.name=source.name;d.provenance=source.provenance;d.growable=source.growable;d.transform=source.transform;d.appearances.clear();return d;}
}
