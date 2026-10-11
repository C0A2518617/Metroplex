#include "engine/assets/high_office_b.h"
#include <algorithm>
#include <stdexcept>
namespace metroplex::assets::high_office_b {
namespace {
using P=std::array<float,3>;using C=std::array<float,4>;
struct B{
 AssetDocument d;bool far;std::size_t slot;std::uint16_t wall,accent,trim,roof,glass,concrete,paving,metal,equip,sign,lamp,blind;
 B(std::size_t s,bool f):far(f),slot(s){auto it=std::find(indices.begin(),indices.end(),s);if(it==indices.end())throw std::out_of_range("high office B slot");auto k=std::size_t(it-indices.begin());
 d.id=id(s);d.name=s==35?"Gateway Twin Offices":s==47?"Station Side Offices":"Business Street Slab";
 d.provenance="Metroplex high offices v2; original Japanese highrise office design; all dimensions authored, no photographic reconstruction";
 d.growable={true,GrowableBuildingUse::Office,GrowableBuildingDensity::High,3,float(footprints[k][0]),float(footprints[k][1]),float(footprints[k][0]),1,1,"japan"};
 wall=mat("Architectural exterior mineral finish",s==35?C{.73F,.76F,.74F,1}:s==47?C{.69F,.65F,.56F,1}:C{.70F,.68F,.62F,1},"wall_mortar_light_01",4);
 accent=mat("Architectural facade accent",s==35?C{.30F,.39F,.41F,1}:s==47?C{.43F,.40F,.34F,1}:C{.45F,.47F,.43F,1});
 trim=mat("Architectural window frames",{.24F,.28F,.28F,1});
 roof=mat("Architectural roof waterproof membrane",{.38F,.40F,.39F,1},"roof_waterproof_concrete_01",4);
 glass=mat("Architectural clear glazing",{.20F,.31F,.36F,.24F});d.materials[glass].roughness=.18F;d.materials[glass].reflectivity=.30F;
 concrete=mat("Protected structural concrete",{.55F,.56F,.53F,1},"concrete001",3);
 paving=mat("Protected arrival paving",{.67F,.65F,.59F,1},"concrete001",3);
 metal=mat("Protected service steel",{.26F,.29F,.28F,1});equip=mat("Protected equipment enamel",{.75F,.76F,.72F,1});
 sign=mat("Protected tenant identity lettering",{1,1,1,1},"sign_office_business");
 lamp=mat("Metropolitan continuous emission: office lobby ceiling light",{.95F,.86F,.69F,1});d.materials[lamp].emission=.6F;
 blind=mat("Protected neutral office roller blind fabric",{.63F,.64F,.60F,1});
 }
 std::uint16_t mat(const char*n,C c,const char*t="",float scale=1){auto i=std::uint16_t(d.materials.size());d.materials.push_back({n,t,.025F,.8F,0,c,scale});return i;}
 AssetObject& box(std::string n,P p,P size,std::uint16_t m){AssetObject o;o.id=std::uint32_t(d.objects.size()+1);o.name=std::move(n);o.position=p;o.dimensions=size;o.face_materials.fill(m);d.objects.push_back(o);return d.objects.back();}
 void turn(std::size_t start,float x,float z,int q){for(std::size_t i=start;i<d.objects.size();++i){auto&o=d.objects[i];for(int j=0;j<q;++j){float a=o.position[0];o.position[0]=o.position[2];o.position[2]=-a;std::swap(o.array_count[0],o.array_count[2]);a=o.array_spacing[0];o.array_spacing[0]=o.array_spacing[2];o.array_spacing[2]=-a;o.rotation_degrees[1]+=90;}o.position[0]+=x;o.position[2]+=z;}}
 // Full-height glazing divided by true horizontal spandrels and continuous piers.
 // Detail cost grows with floors+bays, never floors*bays. Band ends butt to corner piers.
 void face(float x,float z,float w,int bays,int floors,float base,int q,float story=3.4F){auto first=d.objects.size();float h=story*float(floors),pitch=w/float(bays),band=slot==48?1.02F:.62F,pier=slot==47?.32F:.18F;
 box("Recessed continuous office glazing",{0,base+h/2,-.105F},{w-.24F,h,.035F},glass);
 auto&blinds=box("Ceiling mounted short interior roller blind",{0,base+story-.175F,-.235F},{w-.42F,.35F,.035F},blind);blinds.array_count[1]=floors;blinds.array_spacing[1]=story;
 auto&belt=box("Solid floor spandrel band",{0,base+band/2,0},{w-2*pier,band,.28F},slot==35?accent:wall);belt.array_count[1]=floors;belt.array_spacing[1]=story;
 auto&piers=box("Continuous vertical facade piers",{-w/2+pier/2,base+h/2,.025F},{pier,h,.34F},wall);piers.array_count[0]=bays+1;piers.array_spacing[0]=(w-pier)/float(bays);
 if(!far){auto&sill=box("Window sill projecting metal flashing",{0,base+band+.04F,.07F},{w-2*pier,.08F,.37F},trim);sill.array_count[1]=floors;sill.array_spacing[1]=story;
 auto&m=box("Continuous slender window meeting stile",{-w/2+pitch/2,base+h/2,-.06F},{.055F,h,.10F},trim);m.array_count[0]=bays;m.array_spacing[0]=pitch;}
 turn(first,x,z,q);
 }
 void roofline(float x,float z,float w,float dep,float y){
 box("Roof continuous support slab",{x,y+.10F,z},{w,.20F,dep},concrete);
 box("Roof waterproof surface",{x,y+.2175F,z},{w-.48F,.035F,dep-.48F},roof);
 for(float zz:{z-dep/2+.12F,z+dep/2-.12F})box("Roof perimeter parapet",{x,y+.60F,zz},{w,.80F,.24F},accent);
 for(float xx:{x-w/2+.12F,x+w/2-.12F})box("Roof side parapet butt joint",{xx,y+.60F,z},{.24F,.80F,dep-.48F},accent);
 for(float zz:{z-dep/2+.12F,z+dep/2-.12F})box("Roof parapet metal weather cap",{x,y+1.035F,zz},{w+.08F,.07F,.32F},metal);
 for(float xx:{x-w/2+.12F,x+w/2-.12F})box("Roof side weather cap butt joint",{xx,y+1.035F,z},{.32F,.07F,dep-.56F},metal);
 // The flat membrane ends inside the parapet; no coplanar roof overlays.
 }
 void plant(float x,float z,float y,float w=3.0F){float deck=y+.235F;
 box("Roof equipment structural curb",{x,deck+.12F,z},{w+.4F,.24F,2.2F},concrete);
 auto&feet=box("Roof equipment steel bearing feet",{x-w*.32F,deck+.31F,z},{.16F,.14F,1.95F},metal);feet.array_count[0]=2;feet.array_spacing[0]=w*.64F;
 box("Roof equipment supported air handler",{x,deck+.98F,z},{w,1.20F,1.80F},equip);
 box("Roof equipment top fan housing",{x,deck+1.66F,z},{w-.30F,.16F,1.4F},metal);
 if(!far){auto&l=box("Roof equipment intake louvers",{x,deck+.48F,z+.925F},{w-.24F,.055F,.05F},metal);l.array_count[1]=9;l.array_spacing[1]=.11F;}
 }
 void tower(float x,float z,float w,float dep,int floors,int bays,float base){float top=base+float(floors)*3.4F;
 face(x,z+dep/2,w,bays,floors,base,0);face(x,z-dep/2,w,bays,floors,base,2);
 face(x-w/2+.14F,z,dep-.29F,slot==47?6:4,floors,base,3);face(x+w/2-.14F,z,dep-.29F,slot==47?6:4,floors,base,1);
 auto&slabs=box("Tower intermediate supported floor plates",{x,base+.11F,z},{w-.56F,.22F,dep-.40F},concrete);slabs.array_count[1]=floors;slabs.array_spacing[1]=3.4F;
 box("Continuous internal lift and stair core",{x,base+(top-base)/2,z-1.2F},{2.4F,top-base,3.0F},accent);
 roofline(x,z,w,dep,top);
 box("Roof stair and lift overrunning enclosure",{x,top+1.735F,z-2.3F},{3.6F,3.0F,3.3F},wall);
 box("Roof lift enclosure cap",{x,top+3.30F,z-2.3F},{3.85F,.13F,3.55F},accent);
 box("Roof maintenance door attached to riser",{x,top+1.34F,z-.63F},{.98F,2.2F,.05F},metal);
 plant(x,z+2.3F,top);
 box("Connected rooftop duct to plant",{x+1.25F,top+.735F,z+.11F},{.65F,.65F,2.6F},metal);
 if(slot==47){box("Station tower vertical crown blade",{x-w/2+.40F,top+1.5F,z-1},{.70F,2.6F,dep-2.6F},wall);}
 }
 void lobby(float w,float dep,float z,float h,float front){
 // Three open-facing bays: side glazed wings and central recessed vestibule.
 float back=z-dep/2;
 box("Lobby floor supported foundation",{0,.04F,z},{w,.08F,dep},concrete);
 face(-w/4-1,front,w/2-2,2,1,.08F,0,h-.08F);face(w/4+1,front,w/2-2,2,1,.08F,0,h-.08F);
 for(float side:{-1.F,1.F})face(side*(w+1.40F)/4,back,(w-1.40F)/2,3,1,.08F,2,h-.08F);
 box("Rear service true aperture head",{0,(h+2.32F)/2,back},{1.40F,h-2.32F,.28F},wall);
 for(float x:{-.6375F,.6375F})box("Rear service true aperture jamb",{x,1.20F,back},{.125F,2.24F,.28F},trim);
 face(-w/2+.14F,z,dep-.29F,4,1,.08F,3,h-.08F);face(w/2-.14F,z,dep-.29F,4,1,.08F,1,h-.08F);
 for(float x:{-1.87F,1.87F})box("Entrance deep masonry reveal",{x,1.59F,front-.54F},{.26F,3.02F,1.40F},accent);
 for(float x:{-1.65F,1.65F})box("Vestibule side glazing",{x,1.54F,front-.60F},{.035F,2.92F,1.16F},glass);
 box("Vestibule closed transparent sliding doors",{0,1.54F,front-1.20F},{3.30F,2.92F,.035F},glass);
 for(float x:{-1.65F,0.F,1.65F})box("Vestibule vertical door frames",{x,1.54F,front-1.16F},{.07F,2.92F,.10F},trim);
 box("Vestibule head frame",{0,3.05F,front-1.16F},{3.37F,.10F,.10F},trim);
 box("Deep entry overhead solid lintel",{0,(3.10F+h)/2,front-.45F},{4.0F,h-3.10F,1.4F},wall);
 box("Wall anchored entrance canopy",{0,slot==48?3.29F:3.18F,front+.52F},{slot==47?4.4F:5.2F,slot==48?.40F:.18F,2.65F},slot==48?wall:accent);
 box("Lobby actual ceiling downlight",{0,3.06F,front-.30F},{1.3F,.06F,.42F},lamp);
 box("Directory grounded concrete plinth",{-3.0F,.18F,front+.78F},{.86F,.20F,.50F},concrete);
 box("Directory supported tenant backboard",{-3.0F,1.35F,front+.78F},{.74F,2.14F,.16F},metal);
 auto&plates=box("Directory individual tenant plaque",{-3.0F,.66F,front+.875F},{.62F,.155F,.035F},equip);plates.array_count[1]=5;plates.array_spacing[1]=.32F;plates.face_materials[0]=sign;
 // Foundation top and the front plaza meet at the entrance with no overlaid floor faces.
 // Interior reception set away from sliding door and through route.
 box("Lobby reception supported counter",{3.2F,.72F,front-2.5F},{2.0F,1.28F,.75F},accent);
 box("Podium supported continuous roof",{0,h+.10F,z},{w,.20F,dep},concrete);
 // Service leaf closes a true opening between independent jambs and header.
 box("Rear service level threshold landing",{0,.065F,back-.275F},{1.40F,.03F,.55F},paving);
 box("Rear service closed leaf",{0,1.20F,back-.16F},{1.15F,2.24F,.12F},metal);
 box("Rear service hood wall anchored",{0,2.50F,back-.40F},{1.8F,.12F,.95F},metal);
 }
 void site(float edge){float w=d.growable.footprint_width,dep=d.growable.footprint_depth;
 box("Completed lot grounded concrete yard",{0,.025F,0},{w-.12F,.05F,dep-.12F},concrete);
 box("Street arrival pedestrian paving",{0,.065F,(edge+dep/2-.10F)/2},{w-.40F,.03F,dep/2-.10F-edge},paving);
 for(float x:{-w/2+.16F,w/2-.16F})box("Side low boundary curb",{x,.15F,-1.5F},{.12F,.20F,dep-4},concrete);
 }
 void palettes(){d.appearances.push_back({"original","Original architectural finish",.58F,{{wall,d.materials[wall]}}});
 for(int k=0;k<2;++k){AssetAppearanceVariant v{k==0?"warm-stone-bronze":"pearl-slate",k==0?"Warm stone and bronze":"Pearl and slate",k==0?.27F:.15F,{}};C wc=k==0?C{.73F,.69F,.60F,1}:C{.77F,.79F,.76F,1},ac=k==0?C{.44F,.39F,.31F,1}:C{.32F,.38F,.42F,1};
 for(auto[m,c]:std::array<std::pair<std::uint16_t,C>,3>{{{wall,wc},{accent,ac},{trim,k==0?C{.32F,.30F,.25F,1}:C{.24F,.29F,.31F,1}}}}){auto mm=d.materials[m];mm.base_color=c;v.overrides.push_back({m,mm});}d.appearances.push_back(v);}}
};
AssetDocument make(std::size_t slot,bool far){B b(slot,far);
 if(slot==35){b.site(7.6F);b.lobby(27.0F,18.6F,-1.7F,5.0F,7.6F);b.tower(-7.7F,-2,10.4F,14,13,4,5.2F);b.tower(7.7F,-2,10.4F,14,10,4,5.2F);
 // Exposed podium roof consists only of the uncovered central strip and perimeter strips.
 b.box("Twin low connecting podium visible roof",{0,5.2175F,-1.7F},{4.99F,.035F,18.1F},b.roof);
 for(float x:{-7.7F,7.7F})b.box("Twin podium front terrace membrane",{x,5.2175F,6.2125F},{10.4F,.035F,2.035F},b.roof);
 b.box("Twin central podium roof parapet",{0,5.65F,7.40F},{5,.86F,.20F},b.accent);
 }else if(slot==47){b.site(6.0F);b.lobby(13.6F,16.0F,-2.0F,4.2F,6.0F);b.tower(0,-1.5F,12,14,14,6,4.4F);
 b.box("Station lower roof front flashing",{0,4.4175F,5.75F},{13.15F,.035F,.50F},b.roof);
 // Blade sits on the solid left pier; no sign across occupied glazing.
 b.box("Station entry identity blade",{-6.65F,2.15F,5.98F},{.24F,3.2F,.70F},b.accent);
 b.box("Station entrance horizontal tenant fascia",{0,3.84F,6.265F},{2.4F,.6F,.035F},b.equip).face_materials[0]=b.sign;
 b.box("Station street address grounded monument",{3.2F,.98F,6.65F},{1.2F,1.80F,.34F},b.accent);
 b.box("Station street address inset plaque",{3.2F,1.40F,6.835F},{1.0F,.25F,.035F},b.equip).face_materials[0]=b.sign;
 }else{b.site(6.5F);b.lobby(25.2F,15.0F,-1.0F,4.2F,6.5F);b.tower(0,-1,24,12,12,8,4.4F);
 b.box("Slab forward podium roof membrane",{0,4.4175F,5.73F},{24.7F,.035F,1.20F},b.roof);
 b.box("Slab monumental offset rear service spine",{-9.0F,23.39F,-7.10F},{2.0F,46.62F,.65F},b.accent);
 }
 b.palettes();return b.d;}
}
AssetDocument document(std::size_t slot){return make(slot,false);}
AssetDocument distant_document(const AssetDocument&source){int i=index(source);if(i<0)return source;auto d=make(std::size_t(i),true);d.materials=source.materials;d.id=source.id;d.revision=source.revision;d.name=source.name;d.provenance=source.provenance;d.growable=source.growable;d.transform=source.transform;d.appearances.clear();return d;}
}
