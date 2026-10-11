#include "engine/assets/medium_office_b.h"
#include <algorithm>
#include <stdexcept>
namespace metroplex::assets::medium_office_b {
namespace {
using P=std::array<float,3>;using C=std::array<float,4>;
struct B {
 AssetDocument d;bool far;std::size_t slot;std::uint16_t wall,accent,trim,roof,glass,concrete,paving,metal,equip,sign,lamp;
 B(std::size_t s,bool f):far(f),slot(s){
 auto it=std::find(indices.begin(),indices.end(),s);if(it==indices.end())throw std::out_of_range("medium office B slot");auto k=std::size_t(it-indices.begin());
 d.id=id(s);d.name=s==42?"Split Atrium Offices":s==51?"Local Business House":"Rail Side Studio";
 d.provenance="Metroplex medium offices v2; original Japanese midrise office design; dimensions are authored assumptions, no photographic reconstruction";
 d.growable={true,GrowableBuildingUse::Office,GrowableBuildingDensity::Medium,2,float(footprints[k][0]),float(footprints[k][1]),float(footprints[k][0]),1,1,"japan"};
 wall=mat("Architectural exterior mineral finish",s==42?C{.76F,.77F,.72F,1}:s==51?C{.68F,.59F,.48F,1}:C{.60F,.65F,.65F,1},s==52?"wall_concrete_stained_01":"wall_mortar_light_01",2.4F);
 accent=mat("Architectural facade accent",s==42?C{.31F,.43F,.41F,1}:s==51?C{.43F,.34F,.28F,1}:C{.29F,.36F,.42F,1});
 trim=mat("Architectural window frames",s==51?C{.43F,.40F,.33F,1}:C{.23F,.28F,.29F,1});
 roof=mat("Architectural roof waterproof membrane",{.38F,.40F,.39F,1},"roof_waterproof_concrete_01",3);
 glass=mat("Architectural clear glazing",{.21F,.33F,.38F,.24F});d.materials[glass].roughness=.18F;d.materials[glass].reflectivity=.3F;
 concrete=mat("Protected structural concrete",{.57F,.57F,.53F,1},"concrete001",3);
 paving=mat("Protected arrival paving",{.66F,.64F,.57F,1},"concrete001",2);
 metal=mat("Protected service steel",{.24F,.27F,.26F,1});equip=mat("Protected equipment enamel",{.74F,.75F,.70F,1});
 sign=mat("Protected tenant identity lettering",{1,1,1,1},s==51?"sign_office_business":"sign_office_design");
 lamp=mat("Metropolitan continuous emission: office lobby ceiling light",{.94F,.85F,.68F,1});d.materials[lamp].emission=.62F;
 }
 std::uint16_t mat(const char*n,C c,const char*t="",float scale=1){auto i=std::uint16_t(d.materials.size());d.materials.push_back({n,t,.025F,.8F,0,c,scale});return i;}
 AssetObject& box(std::string n,P p,P size,std::uint16_t m){AssetObject o;o.id=std::uint32_t(d.objects.size()+1);o.name=std::move(n);o.position=p;o.dimensions=size;o.face_materials.fill(m);d.objects.push_back(o);return d.objects.back();}
 void turn(std::size_t start,float x,float z,int q){for(std::size_t i=start;i<d.objects.size();++i){auto&o=d.objects[i];for(int j=0;j<q;++j){float a=o.position[0];o.position[0]=o.position[2];o.position[2]=-a;std::swap(o.array_count[0],o.array_count[2]);a=o.array_spacing[0];o.array_spacing[0]=o.array_spacing[2];o.array_spacing[2]=-a;o.rotation_degrees[1]+=90;}o.position[0]+=x;o.position[2]+=z;}}
 // Punched facade with repeated storeys. There is no opaque wall behind glass.
 void face(float x,float z,float width,int bays,int floors,float base,int q,bool entry=false){auto start=d.objects.size();float pitch=width/float(bays),ww=pitch-.48F,h=3.2F;
 for(int j=0;j<bays;++j){float cx=-width/2+pitch*(float(j)+.5F);bool door=entry&&j==bays/2;float lo=door?.08F:.88F,hi=door?2.50F:2.66F;
 auto repeat=[&](const char*n,P p,P size,std::uint16_t m)->AssetObject&{auto&o=box(n,p,size,m);o.array_count[1]=floors;o.array_spacing[1]=h;return o;};
 repeat("Aperture side pier",{cx-pitch/2+.12F,base+h/2,0},{.24F,h,.26F},wall);
 repeat("Aperture right pier",{cx+pitch/2-.12F,base+h/2,0},{.24F,h,.26F},wall);
 if(lo>.09F)repeat("Window solid sill spandrel",{cx,base+lo/2,0},{ww,lo,.26F},wall);
 repeat("Window solid head spandrel",{cx,base+(hi+h)/2,0},{ww,h-hi,.26F},wall);
 repeat("Opening left jamb [face +Z]",{cx-ww/2+.04F,base+(lo+hi)/2,.025F},{.08F,hi-lo,.28F},trim);
 repeat("Opening right jamb [face +Z]",{cx+ww/2-.04F,base+(lo+hi)/2,.025F},{.08F,hi-lo,.28F},trim);
 repeat("Opening head frame",{cx,base+hi-.04F,.03F},{ww-.16F,.08F,.27F},trim);
 repeat("Opening lower frame",{cx,base+lo+.04F,.03F},{ww-.16F,.08F,.27F},trim);
 repeat(door?"Closed recessed office door":"Recessed office glazing",{cx,base+(lo+hi)/2,-.065F},{ww-.16F,hi-lo-.16F,.03F},glass);
 if(!far)repeat("Slender window meeting stile",{cx,base+(lo+hi)/2,.045F},{.045F,hi-lo-.16F,.09F},trim);
 }
 turn(start,x,z,q);
 }
 void shell(float x,float z,float w,float dep,int floors,int bays,bool entrance=false){float front=z+dep/2,back=z-dep/2,top=.08F+3.2F*float(floors);
 box("Continuous grounded floor foundation",{x,.04F,z},{w,.08F,dep},concrete);
 face(x,front,w,bays,1,.08F,0,entrance);if(floors>1)face(x,front,w,bays,floors-1,3.28F,0);
 face(x,back,w,bays,floors,.08F,2);face(x-w/2+.08F,z,dep-.26F,slot==42?2:3,floors,.08F,3);face(x+w/2-.08F,z,dep-.26F,slot==42?2:3,floors,.08F,1);
 auto&floor=box("Supported intermediate floor slabs",{x,3.24F,z},{w-.22F,.16F,dep-.22F},concrete);floor.array_count[1]=std::max(1,floors-1);floor.array_spacing[1]=3.2F;
 box("Roof continuous support slab",{x,top+.01F,z},{w+.16F,.20F,dep+.16F},concrete);box("Roof waterproof surface",{x,top+.12F,z},{w-.22F,.035F,dep-.22F},roof);
 for(float zz:{back,front})box("Continuous roof parapet",{x,top+.37F,zz},{w+.18F,.50F,.24F},accent);
 for(float xx:{x-w/2,x+w/2})box("Side roof parapet",{xx,top+.37F,z},{.24F,.50F,dep-.24F},accent);
 if(!far){for(float xx:{x-w/2-.12F,x+w/2+.12F}){box("Roof to ground downpipe",{xx,top/2,back},{.075F,top,.075F},metal);box("Ground drain receiver",{xx,.07F,back},{.27F,.03F,.27F},metal);}}
 hvac(x,top+.14F,z-dep/2+1.6F); // Installed on an actual roof slab.
 }
 void hvac(float x,float base,float z){box("Roof plant concrete curb",{x,base+.10F,z},{1.8F,.20F,1.0F},concrete);box("Roof plant enclosure",{x,base+.66F,z},{1.50F,.90F,.76F},equip);
 auto&feet=box("Roof plant supporting steel feet",{x-.55F,base+.245F,z},{.12F,.09F,.80F},metal);feet.array_count[0]=2;feet.array_spacing[0]=1.10F;
 if(!far){auto&ribs=box("Roof plant outward louvers",{x,base+.31F,z+.395F},{1.30F,.035F,.035F},metal);ribs.array_count[1]=8;ribs.array_spacing[1]=.095F;box("Plant roof connected conduit",{x+1.0F,base+.045F,z},{.65F,.065F,.065F},metal);}}
 void entry(float x,float z,float width){ // back wall and reveals: door is recessed by 1.15 m.
 if(slot!=52)face(x,z-1.15F,width,1,1,.08F,0,true);
 for(float xx:{x-width/2+.10F,x+width/2-.10F})box("Deep entrance side reveal",{xx,1.52F,z-.56F},{.20F,2.88F,1.32F},accent);
 box("Deep entry lintel and canopy",{x,2.96F,z-.30F},{width+.24F,.28F,1.94F},accent);
 box("Entrance unobstructed level paving",{x,.065F,z-.32F},{width-.22F,.03F,1.45F},paving);
 box("Lobby actual ceiling downlight",{x,2.79F,z-.50F},{.75F,.055F,.30F},lamp);
 box("Tenant directory supported backboard",{x-width/2-.34F,1.65F,z+.04F},{.44F,1.00F,.12F},metal);
 auto&plates=box("Tenant directory individually mounted plaques",{x-width/2-.34F,1.37F,z+.115F},{.38F,.18F,.035F},equip);plates.array_count[1]=3;plates.array_spacing[1]=.25F;plates.face_materials[0]=sign;
 }
 void site(){float w=d.growable.footprint_width,dep=d.growable.footprint_depth;box("Completed lot grounded concrete yard",{0,.025F,0},{w-.12F,.05F,dep-.12F},concrete);
 const float frontEdge=dep/2-.10F, innerEdge=slot==42?4.72F:slot==51?3.42F:6.86F;
 box("Street arrival pedestrian paving",{0,.065F,(frontEdge+innerEdge)/2},{w-.40F,.03F,frontEdge-innerEdge},paving);
 for(float x:{-w/2+.14F,w/2-.14F})box("Low side lot boundary",{x,.18F,-1.2F},{.12F,.26F,dep-3.0F},concrete);
 box("Low rear boundary",{0,.18F,-dep/2+.14F},{w-.18F,.26F,.12F},concrete);}
 void palette(){d.appearances.push_back({"original","Original architectural finish",.60F,{{wall,d.materials[wall]}}});
 for(int k=0;k<2;++k){AssetAppearanceVariant v{k==0?"stone-olive":"chalk-graphite",k==0?"Stone and muted olive":"Chalk and graphite",k==0?.27F:.13F,{}};
 C wc=k==0?C{.68F,.68F,.57F,1}:C{.80F,.81F,.78F,1};C ac=k==0?C{.38F,.43F,.32F,1}:C{.30F,.33F,.36F,1};if(slot==51){wc=k==0?C{.66F,.62F,.53F,1}:C{.72F,.73F,.68F,1};ac=k==0?C{.43F,.40F,.31F,1}:C{.35F,.42F,.40F,1};}if(slot==52&&k==0){wc={.67F,.63F,.56F,1};ac={.44F,.34F,.28F,1};}
 for(auto [m,c]:std::array<std::pair<std::uint16_t,C>,3>{{{wall,wc},{accent,ac},{trim,k==0?C{.31F,.33F,.28F,1}:C{.28F,.31F,.32F,1}}}}){auto mat=d.materials[m];mat.base_color=c;v.overrides.push_back({m,mat});}d.appearances.push_back(v);}
 }
};
AssetDocument make(std::size_t slot,bool far){B b(slot,far);b.site();
 if(slot==42){
 b.shell(-4.5F,-1.0F,5.6F,11.0F,4,2);b.shell(4.2F,-1.9F,5.2F,9.2F,3,2);
 // Two independent wings; the open-air court remains open to the sky.
 b.entry(0,-1.0F,3.0F);b.box("Atrium rear lobby roof",{0,3.39F,-4.35F},{3.35F,.22F,4.6F},b.roof);
 b.box("Atrium lobby closed rear wall",{0,1.70F,-6.48F},{3.4F,3.25F,.26F},b.wall);
 b.box("Atrium continuous approach walkway",{0,.065F,2.06F},{2.65F,.03F,5.32F},b.paving);
 b.box("Atrium tall facade identity blade",{-1.61F,6.2F,4.51F},{.24F,4.9F,.26F},b.accent);
 b.box("Atrium street identity panel",{-4.5F,3.13F,4.67F},{2.5F,.32F,.12F},b.equip).face_materials[0]=b.sign;
 }else if(slot==51){
 b.shell(-.65F,-1.5F,6.8F,9.4F,3,2); // street building with separate inset door bay.
 // Replace lower central approach with a small annex entrance, beside the main volume.
 b.entry(3.70F,2.45F,1.65F);
 b.box("Side lobby continuous floor",{3.66F,.04F,-1.78F},{1.68F,.08F,8.30F},b.concrete);
 b.box("Side lobby enclosing east wall",{4.48F,1.68F,-2.0F},{.22F,3.2F,8.0F},b.wall);
 b.box("Side lobby rear closure",{3.68F,1.68F,-6.0F},{1.65F,3.2F,.24F},b.wall);
 b.box("Side entrance lower roof",{3.64F,3.36F,-1.80F},{1.94F,.20F,8.65F},b.roof);
 b.box("Narrow continuous door approach",{3.70F,.065F,3.1375F},{1.62F,.03F,.565F},b.paving);
 auto&belt=b.box("Aged office horizontal tile belt",{-.65F,3.18F,3.34F},{7.04F,.24F,.22F},b.accent);belt.array_count[1]=2;belt.array_spacing[1]=3.2F;
 b.box("Small established business fascia",{-.65F,2.98F,3.48F},{3.80F,.35F,.09F},b.equip).face_materials[0]=b.sign;
 if(!far){auto&slots=b.box("Tenant mail receivers",{2.98F,1.02F,2.55F},{.27F,.22F,.18F},b.metal);slots.array_count[1]=3;slots.array_spacing[1]=.25F;}
 }else{
 b.shell(-1.25F,-1.2F,7.0F,13.0F,4,2);
 b.entry(-1.25F,6.44F,3.0F);
 // Entrance sits forward of existing facade: keep a connecting door aperture in the front wall.
 // Rebuild that ground floor front with a centered two-bay entrance below.
 // Delete original ground facade and replace below via semantic position filtering.
 b.d.objects.erase(std::remove_if(b.d.objects.begin(),b.d.objects.end(),[](const AssetObject&o){return o.position[2]>5.15F&&o.position[2]<5.48F&&o.position[1]<3.25F&&o.name.find("Entrance")==std::string::npos;}),b.d.objects.end());
 b.face(-1.25F,5.3F,7,3,1,.08F,0,true);
 // The stair's full landings connect to real east-wall door apertures.
 b.d.objects.erase(std::remove_if(b.d.objects.begin(),b.d.objects.end(),[](const AssetObject&o){return o.position[0]>2.00F&&o.position[0]<2.34F&&o.rotation_degrees[1]==90.F;}),b.d.objects.end());
 b.face(2.17F,4.065F,2.21F,1,4,.08F,1);
 b.face(2.17F,-3.075F,8.95F,2,4,.08F,1);
 b.face(2.17F,2.14F,1.60F,1,4,.08F,1,true);

 for(auto& o:b.d.objects)if(o.name.starts_with("Roof plant")||o.name=="Plant roof connected conduit")o.position[2]+=2.7F;
 b.box("Studio rooftop service riser enclosure",{-.30F,13.69F,-5.9F},{2.4F,1.62F,2.5F},b.wall);
 b.box("Studio rooftop service riser cap",{-.30F,14.55F,-5.9F},{2.64F,.16F,2.74F},b.accent);
 b.box("Studio bold vertical identity",{-4.87F,5.8F,5.20F},{.22F,3.0F,.80F},b.accent);
 b.box("Studio identity above porch",{-1.25F,3.19F,6.59F},{2.65F,.29F,.10F},b.equip).face_materials[0]=b.sign;
 // Steel switchback stairs: two 1.0 m lanes, 10 x .16 m risers per flight.
 for(int level=0;level<3;++level){float y=.08F+float(level)*3.2F;
 for(int lane=0;lane<2;++lane){float x=3.30F+float(lane)*1.15F;for(int step=0;step<10;++step){float t=float(step);float z=lane==0?1.4F-t*.28F:-1.12F+t*.28F;
 b.box("External stair individually supported tread",{x,y+.16F*(t+1)+1.6F*float(lane)-.04F,z},{1.0F,.08F,.285F},b.metal);}
 auto&stringer=b.box("Inclined continuous stair side stringers",{x-.46F,y+.76F+1.6F*float(lane),.14F},{.08F,.12F,3.23F},b.metal);stringer.rotation_degrees[0]=lane==0?29.75F:-29.75F;stringer.array_count[0]=2;stringer.array_spacing[0]=.92F;
 auto&rail=b.box("Inclined stair outer handrail",{lane==0?2.76F:4.99F,y+1.85F+1.6F*float(lane),.14F},{.06F,.06F,3.23F},b.metal);rail.rotation_degrees[0]=lane==0?29.75F:-29.75F;
 if(!far){for(int k=0;k<5;++k){float z=1.4F-float(k)*.56F;float rise=lane==0?.16F*(1+float(k)*2):1.6F+.16F*(9-float(k)*2);b.box("Stair tread fixed guard post",{lane==0?2.76F:4.99F,y+rise+.49F,z},{.05F,1.02F,.05F},b.metal);}}
 }
 b.box("Stair intermediate turning landing",{3.875F,y+1.56F,-1.95F},{2.15F,.08F,1.40F},b.metal);
 b.box("Intermediate landing rear guard rail",{3.875F,y+2.65F,-2.63F},{2.15F,.06F,.06F},b.metal);
 b.box("Stair full floor landing connecting building",{3.60F,y+3.16F,2.14F},{2.70F,.08F,1.20F},b.metal);
 b.box("Full landing outer end guard rail",{3.60F,y+4.25F,2.70F},{2.70F,.06F,.06F},b.metal);
 b.box("Full landing wall end fixed post",{2.30F,y+3.72F,2.69F},{.055F,1.10F,.055F},b.metal);
 for(float x:{2.76F,4.99F}){for(float z:{-2.58F,-1.30F})b.box("Intermediate landing fixed guard post",{x,y+2.12F,z},{.055F,1.10F,.055F},b.metal);if(x>4.F)for(float z:{1.56F,2.69F})b.box("Full landing fixed guard post",{x,y+3.72F,z},{.055F,1.10F,.055F},b.metal);b.box("Stair landing guard rail",{x,y+2.65F,-1.95F},{.06F,.06F,1.40F},b.metal);if(x>4.F)b.box("Floor landing guard rail",{x,y+4.25F,2.14F},{.06F,.06F,1.20F},b.metal);}
 }
 for(float x:{2.8F,4.96F})for(float z:{-2.58F,2.69F})b.box("Grounded external stair column",{x,4.84F,z},{.14F,9.68F,.14F},b.metal);
 }
 b.palette();for(std::size_t i=0;i<b.d.objects.size();++i)b.d.objects[i].id=std::uint32_t(i+1);return b.d;
}
}
AssetDocument document(std::size_t slot){return make(slot,false);}
AssetDocument distant_document(const AssetDocument&source){auto i=index(source);if(i<0)return source;auto d=make(std::size_t(i),true);d.materials=source.materials;d.id=source.id;d.revision=source.revision;d.name=source.name;d.provenance=source.provenance;d.growable=source.growable;d.transform=source.transform;d.appearances.clear();return d;}
}
