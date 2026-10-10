#include "engine/assets/urban_residences.h"
#include <algorithm>
#include <stdexcept>

namespace metroplex::assets::urban_residences {
namespace {
using P=std::array<float,3>;
constexpr float storey=3.05F;
// All components are editable primitives. Arrays repeat real floors and dwelling
// bays; their expanded geometry remains part of the measured mesh budget.
struct Builder {
    AssetDocument d;
    bool far;
    enum Mat : std::uint16_t { Tile, Trim, Concrete, Metal, Glass, Door, Roof, Ground, Leaf, Soil, Service, Light, Lining };
    Builder(std::size_t slot,bool distant):far(distant) {
        const auto it=std::find(indices.begin(),indices.end(),slot);
        if(it==indices.end())throw std::invalid_argument("unknown urban residence slot");
        const auto i=std::size_t(it-indices.begin());
        constexpr const char* names[]{"Metro Residence","Skyline Apartments","Terrace Residence","Twin Court"};
        d.id=id(slot);d.name=names[i];
        d.provenance="Metroplex residential urban v2; original apartment design from written brief; metre-scale assumed plans and rear; no original photograph inspection claim";
        d.growable={true,GrowableBuildingUse::Residential,GrowableBuildingDensity::High,3,
            float(footprints[i][0]),float(footprints[i][1]),float(footprints[i][0]),1,1,"japan"};
        const std::array<std::array<float,4>,4> tile{{{.49F,.52F,.54F,1},{.76F,.70F,.59F,1},{.58F,.46F,.33F,1},{.70F,.66F,.58F,1}}};
        mat("Small format residential tile",tile[i],"wall_tile_beige_01",.90F,1.8F);
        mat("Warm white structural concrete",{.83F,.81F,.75F,1},"wall_mortar_light_01",.9F,2);
        mat("Exposed slab concrete",{.55F,.55F,.51F,1},"concrete001",.96F,2);
        mat("Dark bronze aluminum",{.14F,.16F,.16F,1},"",.43F,1);
        mat("Residential blue grey glazing",{.20F,.28F,.30F,1},"",.23F,1);
        mat("Apartment entry warm enamel",{.34F,.29F,.23F,1},"",.7F,1);
        mat("Roof waterproof membrane",{.42F,.44F,.43F,1},"roof_waterproof_japan_02",.97F,4);
        mat("Paved residential approach",{.62F,.60F,.55F,1},"concrete001",.96F,2);
        mat("Clipped evergreen planting",{.25F,.35F,.17F,1},"hedge_clipped_broadleaf_japan_01",.95F,1);
        mat("Planting soil",{.23F,.19F,.13F,1},"",1,1);
        mat("Service appliance enamel",{.72F,.73F,.67F,1},"",.65F,1);
        mat("Restrained common entry light",{.82F,.71F,.45F,1},"",.5F,1);d.materials.back().emission=.30F;
        mat("Interior shadow and curtains",{.24F,.25F,.23F,1},"",.95F,1);
    }
    void mat(const char* name,std::array<float,4> c,const char* texture,float rough,float scale) {
        d.materials.push_back({name,texture,.04F,rough,0,c,scale});
    }
    AssetObject& box(std::string name,P p,P dim,std::uint16_t m) {
        AssetObject o;o.id=std::uint32_t(d.objects.size()+1);o.name=std::move(name);
        o.position=p;o.dimensions=dim;o.face_materials.fill(m);d.objects.push_back(std::move(o));return d.objects.back();
    }
    void array(unsigned n,float pitch,int axis=1) { d.objects.back().array_count[axis]=n;d.objects.back().array_spacing[axis]=pitch; }
    void stack(std::size_t first,unsigned floors) {
        for(std::size_t i=first;i<d.objects.size();++i){d.objects[i].array_count[1]=floors;d.objects[i].array_spacing[1]=storey;}
    }
    void far_panel(bool side,float outward) {
        if(!far)return;
        auto& o=d.objects.back();const auto old=o.dimensions;
        o.kind=AssetObjectKind::Plane;o.dimensions={side?old[2]:old[0],.01F,old[1]};
        o.rotation_degrees=side?P{90.F,outward*90.F,0}:P{outward*90.F,0,0};
    }
    void frame(bool side,float plane,float u,float y,float w,float h,float outward=1) {
        const auto p=[&](float a,float b,float depth){return side?P{depth,b,a}:P{a,b,depth};};
        const auto s=[&](float a,float b,float depth){return side?P{depth,b,a}:P{a,b,depth};};
        box("Site recessed apartment glazing",p(u,y,plane-outward*.07F),s(w-.06F,h-.06F,.03F),Glass);
        far_panel(side,outward);
        if(far)return;
        for(float sign:{-1.F,1.F}) {
            box("Domestic slim aluminum jamb",p(u+sign*(w-.045F)*.5F,y,plane),s(.045F,h,.11F),Metal);
            box("Domestic slim aluminum head sill",p(u,y+sign*(h-.045F)*.5F,plane),s(w-.09F,.045F,.11F),Metal);
        }
        box("Domestic sliding meeting stile",p(u,y,plane+.02F*outward),s(.035F,h-.09F,.06F),Metal);
    }
    // A true opening bounded by separate wall piers/spandrels. No core box lies
    // behind these openings. Side walls use the identical section rotated 90deg.
    void facade(bool side,float plane,float center,float width,unsigned bays,float floor,unsigned floors,bool entries=false,float outward=1) {
        const auto start=d.objects.size();const float pitch=width/float(bays),open=entries?1.05F:std::min(2.75F,pitch*.65F);
        const float sill=entries?0.F:.18F,height=entries?2.18F:2.12F;
        const auto p=[&](float u,float y){return side?P{plane,y,u}:P{u,y,plane};};
        const auto s=[&](float w,float h){return side?P{.20F,h,w}:P{w,h,.20F};};
        if(sill>0){box("Site facade sill spandrel",p(center,floor+sill*.5F),s(width,sill),Tile);far_panel(side,outward);}
        box("Site facade continuous lintel",p(center,floor+sill+height+(storey-sill-height)*.5F),s(width,storey-sill-height),Tile);
        far_panel(side,outward);
        // Adjacent dwelling piers are combined, avoiding coincident seams and
        // saving expanded vertices without changing the real apertures.
        const float pier=(pitch-open)*.5F;
        for(unsigned boundary=0;boundary<=bays;++boundary) {
            if(boundary>1 && boundary<bays)continue;
            const float u=center-width*.5F+pitch*float(boundary);
            const float pw=(boundary==0 || boundary==bays)?pier:2*pier;
            const float shift=boundary==0?pier*.5F:(boundary==bays?-pier*.5F:0);
            box("Site dwelling opening pier",p(u+shift,floor+sill+height*.5F),s(pw,height),Tile);
            far_panel(side,outward);
            if(boundary==1 && bays>1)array(bays-1,pitch,side?2:0);
        }
        const auto repeated_start=d.objects.size();
        {
            const float u=center-width*.5F+pitch*.5F;
            if(entries) {
                box("Site recessed dwelling door",side?P{plane-outward*.07F,floor+1.09F,u}:P{u,floor+1.09F,plane-outward*.07F},side?P{.055F,2.18F,open}:P{open,2.18F,.055F},Door);
                far_panel(side,outward);
                if(!far) {
                    for(float sign:{-1.F,1.F})box("Domestic entry door jamb",p(u+sign*(open-.05F)*.5F,floor+1.09F),s(.05F,2.18F),Metal);
                    box("Domestic entry door head",p(u,floor+2.155F),s(open,.05F),Metal);
                    box("Domestic entry door threshold",p(u,floor+.025F),s(open,.05F),Metal);
                    box("Domestic entry intercom",side?P{plane+outward*.14F,floor+1.45F,u+.72F}:P{u+.72F,floor+1.45F,plane+outward*.14F},side?P{.05F,.18F,.10F}:P{.10F,.18F,.05F},Service);
                }
            } else frame(side,plane+outward*.015F,u,floor+sill+height*.5F,open,height,outward);
        }
        for(std::size_t i=repeated_start;i<d.objects.size();++i) {
            d.objects[i].array_count[side?2:0]=bays;d.objects[i].array_spacing[side?2:0]=pitch;
        }
        for(std::size_t i=start;i<d.objects.size();++i)d.objects[i].name+=side?
            (outward>0?" [face +X]":" [face -X]"):(outward>0?" [face +Z]":" [face -Z]");
        stack(start,floors);
    }
    void guard(float x,float y,float z,float width,bool side=false) {
        const auto start=d.objects.size();
        box("Site balcony opaque guard",{x,y+.55F,z},side?P{.12F,.84F,width}:P{width,.84F,.12F},Trim);
        if(!far) {
            box("Domestic balcony top rail",{x,y+1.10F,z},side?P{.045F,.045F,width}:P{width,.045F,.045F},Metal);
            const unsigned n=std::max(2U,unsigned(width/2.2F)+1);
            box("Domestic guard rail supports",side?P{x,y+1.01F,z-width*.5F+.06F}:P{x-width*.5F+.06F,y+1.01F,z},P{.045F,.20F,.045F},Metal);
            array(n,(width-.12F)/float(n-1),side?2:0);
        }
        (void)start;
    }
    void balcony(float x,float width,float front,float floor,unsigned floors,unsigned bays,float depth=1.55F) {
        const auto start=d.objects.size();
        box("Site cantilever balcony structural slab",{x,floor-.105F,front+depth*.5F},{width+.12F,.21F,depth+.20F},Concrete);
        guard(x,floor,front+depth,width+.10F);
        if(!far)for(float sign:{-1.F,1.F})guard(x+sign*width*.5F,floor,front+depth*.5F,depth,true);
        if(!far)for(unsigned i=1;i<bays;++i) {
            box("Domestic emergency breakaway dwelling partition",{x-width*.5F+width*float(i)/float(bays),floor+.93F,front+depth*.53F},{.045F,1.78F,depth-.16F},Service);
        }
        stack(start,floors);
    }
    void roof(float x,float z,float w,float depth,float y) {
        box("Site continuous waterproof roof",{x,y+.02F,z},{w+.16F,.12F,depth+.16F},Roof);
        for(float sign:{-1.F,1.F}) {
            box("Site roof parapet front rear",{x,y+.30F,z+sign*depth*.5F},{w+.22F,.50F,.18F},Trim);
            box("Site roof parapet side",{x+sign*w*.5F,y+.30F,z},{.18F,.50F,depth},Trim);
            if(!far) {
                box("Domestic waterproof coping front rear",{x,y+.57F,z+sign*depth*.5F},{w+.28F,.055F,.24F},Metal);
                box("Domestic waterproof coping return",{x+sign*w*.5F,y+.57F,z},{.24F,.055F,depth+.08F},Metal);
            }
        }
        if(!far) {
            box("Domestic roof inspection hatch",{x,y+.12F,z-.6F},{.80F,.08F,.80F},Metal);
            box("Domestic screened roof ventilation cabinet",{x+1.1F,y+.49F,z-.7F},{.65F,.78F,.75F},Service);
            box("Domestic roof ventilation louvres",{x+1.1F,y+.25F,z-.31F},{.55F,.035F,.03F},Metal);array(6,.09F);
            box("Domestic roof equipment screen",{x,y+.63F,z+1.0F},{3.3F,1.1F,.10F},Trim);
            box("Domestic roof equipment screen side",{x-1.6F,y+.63F,z+.2F},{.10F,1.1F,1.7F},Trim);
        }
    }
    void rain(float x,float z,float height) {
        box("Site connected roof rain stack",{x,height*.5F,z},{.10F,height,.10F},Metal);
        if(!far) {
            box("Domestic parapet scupper connector",{x,height-.25F,z+.12F},{.13F,.12F,.34F},Metal);
            box("Domestic rain shoe and drain",{x,.14F,z-.12F},{.19F,.12F,.34F},Metal);
            box("Domestic rain stack saddle",{x,1.0F,z+.04F},{.15F,.04F,.15F},Service);array(unsigned(height/storey),storey);
        }
    }
    void stairs(float x,float back,float floor,unsigned floors) {
        // Two 1.15m flights, 9 rises each, connected by 1.0m landings.
        // Slabs exist only at landings; no full box crosses the stair shaft.
        const auto start=d.objects.size();
        const float half=storey*.5F,rise=half/9.F,run=2.43F;
        box("Site stair full-floor landing",{x,floor-.10F,back-.75F},{2.70F,.20F,1.15F},Concrete);
        box("Site stair intermediate landing",{x,floor+half-.10F,back+2.32F},{2.70F,.20F,1.10F},Concrete);
        if(!far)for(int i=0;i<9;++i) {
            box("Domestic stair outbound tread",{x-.70F,floor+rise*float(i+1)-.045F,back-.25F+.27F*float(i)},{1.20F,.09F,.29F},Concrete);
            box("Domestic stair return tread",{x+.70F,floor+half+rise*float(i+1)-.045F,back+1.91F-.27F*float(i)},{1.20F,.09F,.29F},Concrete);
        }
        for(float sign:{-1.F,1.F}) {
            auto& string=box("Site structural stair flight",{x+sign*.70F,floor+(sign<0?half*.5F:half*1.5F)-.13F,back+.83F},{1.22F,.14F,std::hypot(run,half)},Concrete);
            string.rotation_degrees[0]=sign*std::atan2(half,run)*57.29578F;
            if(!far) {
                auto& rail=box("Domestic sloping stair handrail",{x+sign*1.29F,floor+(sign<0?half*.5F:half*1.5F)+.91F,back+.83F},{.045F,.045F,std::hypot(run,half)},Metal);
                rail.rotation_degrees[0]=sign*std::atan2(half,run)*57.29578F;
                box("Domestic stair handrail posts",{x+sign*1.29F,floor+(sign<0?half:storey)+.46F,back+(sign<0?2.05F:-.40F)},{.045F,.95F,.045F},Metal);
            }
        }
        guard(x,floor+half,back+2.83F,2.70F);
        stack(start,floors-1);
        box("Site top stair full-floor landing",{x,floor+storey*float(floors-1)-.10F,back-.75F},{2.70F,.20F,1.15F},Concrete);
        for(float xx:{x-1.32F,x+1.32F})for(float zz:{back-1.28F,back+2.79F})
            box("Site stair continuous supporting post",{xx,(floor+storey*float(floors))*.5F,zz},{.16F,floor+storey*float(floors),.16F},Trim);
        box("Site stair weather roof",{x,floor+storey*float(floors),back+.75F},{2.90F,.18F,4.55F},Trim);
    }
    void corridor(float x,float width,float back,float floor,unsigned floors) {
        const auto start=d.objects.size();
        box("Site common rear access deck",{x,floor-.10F,back-.76F},{width,.20F,1.54F},Concrete);
        guard(x,floor,back-1.49F,width);
        stack(start,floors);
    }
    void service(float x,float back,float floor,unsigned floors) {
        if(far)return;const auto start=d.objects.size();
        box("Domestic service cupboard on blind pier",{x,floor+1.3F,back-.15F},{.52F,1.65F,.22F},Service);
        box("Domestic service cupboard vent",{x,floor+1.94F,back-.27F},{.39F,.16F,.02F},Metal);
        box("Domestic pipe connection riser",{x+.34F,floor+1.52F,back-.16F},{.065F,3.05F,.065F},Service);
        stack(start,floors);
    }
    void ac(float x,float y,float z) {
        if(far)return;
        box("Domestic balcony condenser casing",{x,y+.39F,z},{.76F,.56F,.36F},Service);
        box("Domestic condenser dark circular fan",{x-.08F,y+.39F,z+.19F},{.40F,.40F,.025F},Metal);
        box("Domestic condenser grille",{x-.08F,y+.23F,z+.21F},{.38F,.025F,.02F},Service);array(6,.06F);
        for(float xx:{x-.26F,x+.26F})box("Domestic condenser feet",{xx,y+.085F,z},{.10F,.13F,.43F},Concrete);
        box("Domestic condenser insulated wall connection",{x+.48F,y+.43F,z-.18F},{.21F,.075F,.08F},Service);
    }
    void entry(float x,float z,float floor,float width=2.3F) {
        // Entry replaces the wall at its bay. This short lobby joins the open
        // ground circulation behind it; the facade method supplies other bays.
        frame(false,z,x,floor+1.12F,width,2.24F);
        box("Site entry threshold",{x,floor-.055F,z+.15F},{width+.14F,.11F,.60F},Concrete);
        box("Site entrance stone canopy",{x,floor+2.63F,z+.73F},{width+1.2F,.18F,1.8F},Trim);
        if(!far) {
            box("Domestic entrance common downlight",{x,floor+2.525F,z+.83F},{.32F,.025F,.16F},Light);
            box("Domestic entry intercom panel",{x+width*.5F+.20F,floor+1.44F,z+.13F},{.15F,.31F,.075F},Metal);
            box("Domestic entrance letterboxes",{x-width*.5F-.32F,floor+1.10F,z+.12F},{.40F,.11F,.16F},Service);array(5,.14F);
        }
    }
    void ground() {
        box("Site complete lot paving",{0,.04F,0},{d.growable.footprint_width-.08F,.08F,d.growable.footprint_depth-.08F},Ground);
        for(float sign:{-1.F,1.F})box("Site low side boundary curb",{sign*(d.growable.footprint_width*.5F-.15F),.16F,0},{.18F,.20F,d.growable.footprint_depth-.24F},Concrete);
        if(!far)box("Domestic street drainage channel",{0,.085F,d.growable.footprint_depth*.5F-.25F},{d.growable.footprint_width-.50F,.01F,.12F},Metal);
    }
    void planter(float x,float z,float w,float depth,float y=.08F) {
        box("Site grounded planter retaining bed",{x,y+.22F,z},{w,.44F,depth},Concrete);
        box("Site planted soil",{x,y+.455F,z},{w-.16F,.04F,depth-.16F},Soil);
        box("Site evergreen garden planting",{x,y+.65F,z},{w-.25F,.37F,depth-.22F},Leaf);
    }
    void approach(float x,float front,float floor) {
        const float edge=d.growable.footprint_depth*.5F-.15F;
        box("Site entrance continuous accessible walk",{x,.105F,(front+edge)*.5F},{2.60F,.05F,edge-front},Ground);
        // Three shallow risers are continuous from street apron to lobby.
        const float rise=(floor-.08F)/3.F;
        for(int i=0;i<3;++i)box("Site entrance approach step",{x,.08F+rise*float(i+1)*.5F,front+.60F-.25F*float(i)},
            {2.65F,rise*float(i+1),.28F},Concrete);
    }
    void finish() {
        // Terrace fronts step in plan, but the rear access elevation repeats
        // vertically. Fold those matching primitives into editable arrays.
        for(std::size_t i=0;i<d.objects.size();++i)for(std::size_t j=i+1;j<d.objects.size();) {
            auto& a=d.objects[i];const auto& q=d.objects[j];
            if(q.array_count[1]==1 && a.name==q.name && a.kind==q.kind && a.dimensions==q.dimensions &&
               a.rotation_degrees==q.rotation_degrees && a.face_materials==q.face_materials &&
               a.array_count[0]==q.array_count[0] && a.array_count[2]==q.array_count[2] &&
               a.array_spacing[0]==q.array_spacing[0] && a.array_spacing[2]==q.array_spacing[2] &&
               std::abs(a.position[0]-q.position[0])<.0001F && std::abs(a.position[2]-q.position[2])<.0001F &&
               std::abs(q.position[1]-a.position[1]-storey*float(a.array_count[1]))<.0001F) {
                a.array_count[1]++;a.array_spacing[1]=storey;d.objects.erase(d.objects.begin()+std::ptrdiff_t(j));
            } else ++j;
        }
        for(std::size_t i=0;i<d.objects.size();++i)d.objects[i].id=std::uint32_t(i+1);
    }
};

void slab_block(Builder& b,float x,float width,float front,float back,unsigned floors,unsigned bays,float floor=.25F) {
    const float height=floor+storey*float(floors);
    b.box("Site grounded dwelling foundation",{x,(floor-.10F)*.5F,(front+back)*.5F},{width,floor-.10F,front-back},Builder::Concrete);
    b.box("Site continuous supported dwelling floors",{x,floor-.10F,(front+back)*.5F},{width,.20F,front-back},Builder::Concrete);b.array(floors,storey);
    b.facade(false,front,x,width,bays,floor+storey,floors-1);
    b.facade(false,back,x,width,bays,floor,floors,true,-1);
    for(float sign:{-1.F,1.F})b.facade(true,x+sign*(width*.5F-.10F),(front+back)*.5F,front-back,1,floor,floors,false,sign);
    b.balcony(x,width,front,floor+storey,floors-1,bays);
    // Ground entrance has true opening plus two side walls. Its opening is 2.3m
    // wide and the head beam stays at 2.49m or higher above the lobby floor.
    for(float sign:{-1.F,1.F})b.box("Site entrance facade side pier",{x+sign*(width+2.3F)*.25F,floor+1.245F,front},
        {(width-2.3F)*.5F,2.49F,.20F},Builder::Tile);
    b.box("Site entry facade lintel",{x,floor+2.77F,front},{width,.56F,.20F},Builder::Tile);
    b.entry(x,front,floor);b.approach(x,front,floor);
    b.roof(x,(front+back)*.5F,width,front-back,height);
    for(float sign:{-1.F,1.F})b.rain(x+sign*(width*.5F-.30F),back-.24F,height+.25F);
    for(unsigned bay=0;bay<bays;++bay)b.service(x-width*.5F+width*(float(bay)+.08F)/float(bays),back,floor,floors);
    if(!b.far) {
        b.ac(x-width*.5F+.60F,floor+storey,front+.40F);
        b.ac(x+width*.5F-.60F,floor+storey*3,front+.40F);
        // Broad shear walls align to the repeated dwelling divisions.
        for(unsigned bay=1;bay<bays;++bay) {
            const float px=x-width*.5F+width*float(bay)/float(bays),base=floor+storey;
            b.box("Site upper dwelling party wall",{px,(height+base)*.5F,(front+back)*.5F},
                {.18F,height-base,front-back-.28F},Builder::Concrete);
            // The shared ground lobby remains traversable below this transfer
            // beam; support piers stand behind the entrance circulation zone.
            b.box("Site party wall ground transfer beam",{px,base-.20F,(front+back)*.5F},{.28F,.28F,front-back-.28F},Builder::Concrete);
            b.box("Site lobby transfer support pier",{px,base*.5F,back+1.15F},{.30F,base,.30F},Builder::Concrete);
        }
    }
}

AssetDocument make(std::size_t slot,bool far) {
    Builder b(slot,far);b.ground();
    if(slot==6 || slot==7) {
        const bool metro=slot==6;
        const float x=metro?-1.50F:-1.20F,width=metro?9.F:15.60F,front=metro?2.6F:3.1F,back=metro?-4.2F:-5.0F;
        const unsigned floors=metro?8:11,bays=metro?2:3;
        slab_block(b,x,width,front,back,floors,bays);
        const float stair=x+width*.5F+1.55F;
        b.stairs(stair,back,.25F,floors);
        b.corridor(x+.72F,width+1.45F,back,.25F,floors);
        b.box("Site stair tower outer tile backing",{stair,(.25F+storey*float(floors))*.5F,back+2.99F},{2.70F,.25F+storey*float(floors),.22F},Builder::Tile);
        // Narrow side tower screen leaves the stair flights visible in profile.
        b.box("Site stair tower outer privacy blade",{stair+1.40F,storey*float(floors)*.5F,back+.70F},{.15F,storey*float(floors),1.00F},Builder::Tile);
        if(!metro)for(float xx:{x-width*.5F,x-width/6.F,x+width/6.F,x+width*.5F})
            b.box("Site skyline continuous vertical structural bay",{xx,(.25F+storey*float(floors))*.5F,front+1.53F},{.24F,.25F+storey*float(floors),.25F},Builder::Trim);
        b.planter(x-width*.5F+.65F,front+2.75F,1.2F,1.3F);
        b.planter(x+width*.5F-.75F,front+2.70F,1.35F,1.20F);
    } else if(slot==30) {
        const float x=-1.20F,width=15.F,back=-5.70F,floor=.44F;
        constexpr unsigned floors=8,bays=3;
        b.box("Site terrace grounded podium",{x,.17F,-.25F},{width,.34F,10.9F},Builder::Concrete);
        for(unsigned f=0;f<floors;++f) {
            const float y=floor+storey*float(f),front=5.20F-1.0F*float(f);
            b.box("Site terrace continuous supported floor",{x,y-.10F,(front+back)*.5F},{width,.20F,front-back},Builder::Concrete);
            if(f==0) {
                for(float sign:{-1.F,1.F})b.box("Site terrace ground entry pier",{x+sign*(width+2.3F)*.25F,y+1.245F,front},{(width-2.3F)*.5F,2.49F,.20F},Builder::Tile);
                b.box("Site terrace entry lintel",{x,y+2.77F,front},{width,.56F,.20F},Builder::Tile);
                b.entry(x,front,y);b.approach(x,front,y);
            } else {
                b.facade(false,front,x,width,bays,y,1);
                b.balcony(x,width,front,y,1,bays,1.65F);
                const auto planter_start=b.d.objects.size();
                b.planter(x-width*.5F+.60F,front+1.03F,.80F,.66F,y);
                for(std::size_t i=planter_start;i<b.d.objects.size();++i) {
                    b.d.objects[i].array_count[0]=2;b.d.objects[i].array_spacing[0]=width-1.20F;
                }
                if(!far) {
                    b.box("Domestic terrace waterproof wearing surface",{x,y+.012F,front+.82F},{width-.08F,.024F,1.56F},Builder::Roof);
                    b.box("Domestic terrace side collector to rear rain stack",{x-width*.5F+.10F,y-.06F,(front+back)*.5F},{.08F,.08F,front-back+.46F},Builder::Metal);
                }
            }
            b.facade(false,back,x,width,bays,y,1,true,-1);
            for(float sign:{-1.F,1.F})b.facade(true,x+sign*(width*.5F-.10F),(front+back)*.5F,front-back,1,y,1,false,sign);
            b.box("Site terrace deep horizontal eave",{x,y+storey-.075F,front+.29F},{width+.20F,.15F,.85F},Builder::Trim);
            if(f==floors-1)b.roof(x,(front+back)*.5F,width,front-back,y+storey);
        }
        b.stairs(7.85F,back,floor,floors);b.corridor(-.45F,16.5F,back,floor,floors);
        for(float xx:{-8.40F,6.0F})b.rain(xx,back-.25F,floor+storey*float(floors)+.25F);
        b.service(-7.95F,back,floor,floors);b.service(5.40F,back,floor,floors);
        b.planter(-6.9F,7.15F,4.0F,1.05F);b.planter(4.5F,7.15F,3.6F,1.05F);
        for(float sign:{-1.F,1.F})b.box("Site flat parcel retaining foundation",{x+sign*(width*.5F-.14F),.22F,-.25F},{.28F,.44F,11.1F},Builder::Concrete);
        b.ac(-7.5F,floor+storey*2,2.35F);
    } else {
        constexpr float width=7.4F,front=3.70F,back=-4.60F,floor=.25F;
        constexpr unsigned floors=9;
        for(float x:{-6.35F,6.35F}) {
            slab_block(b,x,width,front,back,floors,2);
            b.planter(x,front+2.85F,4.5F,1.2F);
        }
        // The core's corridor has an actual stair opening: a full-width deck
        // at the wing front edge would cut through the last returning tread.
        b.corridor(-6.10F,7.90F,back,floor,floors);
        b.corridor(5.30F,9.50F,back,floor,floors);
        b.box("Site shared core rear landing connector",{-.80F,floor-.10F,back-.87F},{2.70F,.20F,1.34F},Builder::Concrete);b.array(floors,storey);
        const auto core_guard=b.d.objects.size();b.guard(-.80F,floor,back-1.49F,2.70F);b.stack(core_guard,floors);
        b.stairs(-.80F,back,floor,floors);
        // Supported common core closes only the rear of the real 5.3m court.
        // Both wings reach the core on the rear deck at every storey.
        const float height=floor+storey*float(floors);
        for(float xx:{-2.58F,2.58F})b.box("Site common core continuous side wall",{xx,height*.5F,-2.20F},{.14F,height,2.9F},Builder::Tile);
        b.facade(false,-.65F,0,5.30F,1,floor+storey,floors-1);
        b.box("Site common core entry head beam",{0,3.025F,-.65F},{5.30F,.55F,.20F},Builder::Tile);
        b.box("Site common core entry left pier",{-.87F,1.375F,-.65F},{3.56F,2.75F,.18F},Builder::Tile);
        b.box("Site common core entry right pier",{2.52F,1.375F,-.65F},{.26F,2.75F,.18F},Builder::Tile);
        b.entry(1.65F,-.65F,floor,1.48F);
        b.box("Site core ground aisle",{1.65F,.15F,-3.F},{1.85F,.20F,5.1F},Builder::Concrete);
        b.roof(0,-2.80F,5.30F,4.45F,height);
        // The rear ends stop before the cross-path to the offset core entry.
        b.planter(-1.65F,3.0F,1.35F,3.0F);b.planter(1.65F,3.0F,1.35F,3.0F);
        b.box("Site garden central pedestrian paving",{0,.105F,3.0F},{1.80F,.05F,10.8F},Builder::Ground);
        // Touch the central paving and entry step at their edges: overlapping
        // coplanar top faces produce a black L-shaped raster/CPU artifact.
        b.box("Site garden entry cross-path",{1.575F,.105F,.70F},{1.35F,.05F,1.0F},Builder::Ground);
        b.box("Site garden core entry approach",{1.65F,.105F,.10F},{1.20F,.05F,.20F},Builder::Ground);
        b.box("Site garden core entry intermediate step",{1.65F,.135F,-.10F},{1.20F,.11F,.20F},Builder::Concrete);
        // A 1.48m core entrance reaches a 1.85m ground aisle beside the stair,
        // then the rear landing; no bridge obstructs the open garden.
        b.box("Site common entry garden canopy",{0,2.9F,5.30F},{5.20F,.16F,1.6F},Builder::Trim);
        for(float xx:{-2.45F,2.45F})b.box("Site common entrance canopy support",{xx,1.45F,5.30F},{.14F,2.9F,.14F},Builder::Metal);
        if(!far) {
            b.box("Domestic garden entry downlight",{0,2.805F,5.3F},{.30F,.02F,.16F},Builder::Light);
            b.box("Domestic garden bench seat",{-1.80F,.52F,0},{1.5F,.11F,.48F},Builder::Door);
            for(float xx:{-2.35F,-1.25F})b.box("Domestic bench feet",{xx,.29F,0},{.11F,.46F,.37F},Builder::Metal);
        }
    }
    b.finish();return std::move(b.d);
}
} // namespace
AssetDocument document(std::size_t slot) { return make(slot,false); }
AssetDocument distant_document(const AssetDocument& source) {
    const int slot=index(source);if(slot<0)return source;
    auto result=make(std::size_t(slot),true);result.id=source.id;result.revision=source.revision;
    result.materials=source.materials;result.appearances=source.appearances;return result;
}
} // namespace metroplex::assets::urban_residences
