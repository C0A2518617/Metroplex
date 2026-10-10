#include "engine/assets/industrial_medium.h"
#include "engine/assets/industrial_interiors.h"
#include <algorithm>
#include <stdexcept>

namespace metroplex::assets::industrial_medium {
namespace {
using P=std::array<float,3>;
struct Opening {float x,w,b,t;bool door=false;bool loading=false;};
struct Builder {
    AssetDocument doc;bool far;
    std::uint16_t wall,roof,steel,glass,concrete,paving,blue,equipment,dark,timber,mark;
    Builder(std::size_t slot,bool distant):far(distant) {
        const auto it=std::find(indices.begin(),indices.end(),slot);
        if(it==indices.end())throw std::out_of_range("industrial medium slot");
        const auto i=static_cast<std::size_t>(it-indices.begin());
        constexpr std::array<const char*,5> names{"Assembly Works","Freight Processing","Prepared Food Factory","Refrigerated Distribution Depot","Timber Processing Yard"};
        doc.id=id(slot);doc.name=names[i];
        doc.provenance="Metroplex industrial medium v2; "+doc.name+"; original complete Japanese industrial site; reference observations and dimensional assumptions in docs/industrial-medium-2026-10-09.md";
        doc.growable={true,GrowableBuildingUse::Industrial,slot==87?GrowableBuildingDensity::Low:GrowableBuildingDensity::Medium,
            static_cast<std::uint8_t>(slot==87?1:2),float(footprints[i][0]),float(footprints[i][1]),float(footprints[i][0]),1,1,"japan"};
        wall=mat("Industrial exterior panel",{.76F,.78F,.76F,1},"wall_mortar_light_01",3);
        roof=mat("Factory standing seam roof",{.30F,.36F,.38F,1},"roof_metal_folded_factory_01",2);
        steel=mat("Galvanized structural steel and opening frames",{.40F,.45F,.47F,1});
        glass=mat("Recessed industrial glazing",{.13F,.22F,.26F,1});doc.materials[glass].roughness=.22F;
        concrete=mat("Concrete dock slab and foundation",{.57F,.58F,.54F,1},"concrete001",3);
        paving=mat("Industrial asphalt yard",{.31F,.33F,.32F,1},"asphalt001",4);
        blue=mat("Factory blue fascia and doors",{.16F,.34F,.46F,1});
        equipment=mat("Protected service equipment enamel",{.78F,.80F,.77F,1});
        dark=mat("Dock rubber seals and interior",{.12F,.14F,.14F,1});
        timber=mat("Stored construction timber",{.61F,.43F,.24F,1},"japan_house_refine_door_oak_v01",1.5F);
        mark=mat("Yard safety paint",{.83F,.73F,.36F,1});
        if(slot==18||slot==19||slot==87)doc.materials[wall].texture="wall_corrugated_metal_galvanized_01";
        if(slot==85||slot==86) {
            doc.materials[wall].base_color={.90F,.92F,.88F,1};
            doc.materials[wall].texture="japan_house_refine_siding_warmwhite_v01";
        }
        if(slot==87){doc.materials[wall].base_color={.52F,.56F,.51F,1};doc.materials[roof].base_color={.37F,.43F,.38F,1};}
    }
    std::uint16_t mat(const char* name,std::array<float,4> color,const char* tex="",float scale=1) {
        const auto m=static_cast<std::uint16_t>(doc.materials.size());doc.materials.push_back({name,tex,.03F,.82F,0,color,scale});return m;
    }
    AssetObject& box(std::string name,P p,P s,std::uint16_t m) {
        AssetObject o;o.id=static_cast<std::uint32_t>(doc.objects.size()+1);o.name=std::move(name);o.position=p;o.dimensions=s;o.face_materials.fill(m);
        doc.objects.push_back(std::move(o));return doc.objects.back();
    }
    void rod(const char* name,P a,P b,float w,std::uint16_t m) {
        const float dx=b[0]-a[0],dy=b[1]-a[1],dz=b[2]-a[2];
        auto& o=box(name,{(a[0]+b[0])*.5F,(a[1]+b[1])*.5F,(a[2]+b[2])*.5F},{w,std::sqrt(dx*dx+dy*dy+dz*dz),w},m);
        o.rotation_degrees[0]=std::atan2(dz,std::hypot(dx,dy))*57.2957795F;
        o.rotation_degrees[2]=std::atan2(-dx,dy)*57.2957795F;
    }
    void site(float walkx,float entryz) {
        const float w=doc.growable.footprint_width,d=doc.growable.footprint_depth;
        box("Complete site asphalt pavement top zero",{0,-.10F,0},{w-.10F,.20F,d-.10F},paving);
        box("Continuous pedestrian strip to road",{walkx,-.017F,(d*.5F+entryz)*.5F},{1.7F,.07F,d*.5F-entryz-.08F},concrete);
        box("Rear site boundary plinth",{0,.18F,-d*.5F+.12F},{w-.24F,.36F,.16F},concrete);
        for(float x:{-w*.5F+.12F,w*.5F-.12F})box("Side site boundary plinth",{x,.18F,-2.0F},{.16F,.36F,d-4.24F},concrete);
        if(!far){
            box("Pedestrian separation paint",{walkx-.91F,.008F,(d*.5F+entryz)*.5F},{.09F,.016F,d*.5F-entryz-.12F},mark);
            box("Front apron linear drain",{0,.006F,d*.5F-.65F},{w-3,.012F,.11F},steel);
        }
    }
    // Strip-split exterior: no opaque core behind windows or vehicle bays.
    void front(float x,float z,float w,float h,std::vector<Opening> holes,float floor=0) {
        std::sort(holes.begin(),holes.end(),[](const auto&a,const auto&b){return a.x<b.x;});
        std::vector<float> levels{floor,floor+h};for(const auto& a:holes){levels.push_back(a.b);levels.push_back(a.t);}
        std::sort(levels.begin(),levels.end());levels.erase(std::unique(levels.begin(),levels.end()),levels.end());
        for(std::size_t j=1;j<levels.size();++j){const float lo=levels[j-1],hi=levels[j],y=(hi+lo)*.5F;float left=-w*.5F;
            for(const auto& a:holes)if(y>a.b&&y<a.t){const float edge=a.x-a.w*.5F;
                if(edge>left+.001F)box("Aperture wall pier or spandrel",{x+(left+edge)*.5F,y,z},{edge-left,hi-lo,.22F},wall);
                left=a.x+a.w*.5F;}
            if(left<w*.5F-.001F)box("Aperture wall pier or spandrel",{x+(left+w*.5F)*.5F,y,z},{w*.5F-left,hi-lo,.22F},wall);
        }
        for(const auto& a:holes){const float cx=x+a.x,cy=(a.b+a.t)*.5F,hh=a.t-a.b;
            if(!a.loading)box(a.door?"Recessed personnel door":"Recessed glazing in true wall aperture",{cx,cy,z-.04F},{a.w-.09F,hh-.09F,.045F},a.door?blue:glass);
            auto& jamb=box("Opening separate vertical jambs",{cx-a.w*.5F+.035F,cy,z+.04F},{.07F,hh,.18F},steel);jamb.array_count[0]=2;jamb.array_spacing[0]=a.w-.07F;
            auto& sill=box("Opening separate threshold and head",{cx,a.b+.025F,z+.04F},{a.w-.14F,.05F,.18F},steel);sill.array_count[1]=2;sill.array_spacing[1]=hh-.05F;
            if(a.loading){
                box("Open loading bay ceiling soffit",{cx,a.t-.08F,z-1.1F},{a.w,.12F,2.2F},concrete);
                // Dark close-out is 2.2 m behind the real opening.
                box("Loading bay recessed interior closeout",{cx,cy,z-2.2F},{a.w,hh,.12F},dark);
                for(float sx:{cx-a.w*.5F-.07F,cx+a.w*.5F+.07F})box("Loading bay reveal side wall",{sx,cy,z-1.05F},{.14F,hh,2.1F},wall);
                if(!far)box("Raised roller shutter coil housing",{cx,a.t+.20F,z+.10F},{a.w+.18F,.32F,.32F},steel);
            }else if(!far&&!a.door)box("Window meeting stile",{cx,cy,z+.08F},{.035F,hh-.12F,.07F},steel);
        }
    }
    void shell(float x,float z,float w,float d,float h,const std::vector<Opening>& holes,float floor=0) {
        // Raised loading floors need a continuous platform down to paving,
        // rather than a thin slab suspended above an empty ground-level gap.
        // Only the two raised warehouses use a positive floor elevation.
        if(floor>.18F)box("Raised warehouse continuous foundation platform",{x,(floor-.18F)*.5F,z},{w,floor-.18F,d},concrete);
        box("Factory ground floor concrete slab",{x,floor-.08F,z},{w,.20F,d},concrete);
        for(float sx:{x-w*.5F+.11F,x+w*.5F-.11F})box("Factory side panel wall",{sx,floor+h*.5F,z},{.22F,h,d},wall);
        box("Factory rear panel wall",{x,floor+h*.5F,z-d*.5F+.11F},{w-.44F,h,.22F},wall);
        front(x,z+d*.5F-.11F,w,h,holes,floor);
        if(!far)for(float sx:{x-w*.5F+.05F,x+w*.5F-.05F}){
            auto& ribs=box("Side wall expressed cladding seam",{sx,floor+h*.5F,z-d*.5F+.6F},{.05F,h-.18F,.045F},steel);
            ribs.array_count[2]=static_cast<unsigned>(d/1.25F);ribs.array_spacing[2]=(d-1.2F)/float(ribs.array_count[2]-1);}
    }
    void flat(float x,float z,float w,float d,float y) {
        box("Flat roof waterproof deck",{x,y+.10F,z},{w+.16F,.20F,d+.16F},roof);
        for(float sx:{x-w*.5F,x+w*.5F})box("Roof perimeter side coping",{sx,y+.32F,z},{.17F,.28F,d+.17F},wall);
        for(float sz:{z-d*.5F,z+d*.5F})box("Roof perimeter front rear coping",{x,y+.32F,sz},{w,.28F,.17F},wall);
        drain(x-w*.5F-.10F,z-d*.5F+.35F,y);
    }
    void drain(float x,float z,float h) {
        box("Connected rainwater downpipe",{x,h*.5F,z},{.10F,h,.10F},steel);
        if(!far)box("Rainwater ground gully",{x,.016F,z},{.32F,.032F,.32F},dark);
    }
    void gable(float x,float z,float w,float d,float eave,float rise,bool closed=true) {
        const float run=w*.5F+.22F,angle=std::atan2(rise,run)*57.2957795F;
        for(float side:{-1.F,1.F}){
            auto& slope=box("Pitched metal roof plane",{x+side*run*.5F,eave+rise*.5F,z},{std::hypot(run,rise),.16F,d+.44F},roof);slope.rotation_degrees[2]=-side*angle;
            box("Roof continuous eaves gutter",{x+side*run,eave-.015F,z},{.16F,.16F,d+.44F},steel);
            drain(x+side*(run+.02F),z-d*.5F+.2F,eave);
        }
        box("Roof continuous ridge cap",{x,eave+rise+.07F,z},{.22F,.14F,d+.50F},steel);
        if(closed){const unsigned bands=far?6:12;
            for(unsigned j=0;j<bands;++j){const float lo=rise*float(j)/float(bands),hi=rise*float(j+1)/float(bands);
                for(float sz:{z-d*.5F+.11F,z+d*.5F-.11F})box("Gable end infill within roof pitch",{x,eave+(lo+hi)*.5F-.04F,sz},{w*(1-(lo+hi)*.5F/rise),hi-lo+.015F,.22F},wall);}}
        for(float sz:{z-d*.5F+.45F,z,z+d*.5F-.45F}) {
            box("Roof truss bottom tie",{x,eave-.20F,sz},{w,.18F,.16F},steel);
            for(float side:{-1.F,1.F})rod("Roof truss diagonal",{x,eave+rise-.1F,sz},{x+side*(w*.5F-.18F),eave-.20F,sz},.10F,steel);
        }
    }
    void canopy(float x,float facez,float w,float depth,float height) {
        box("Supported loading canopy roof",{x,height+.11F,facez+depth*.5F},{w,.22F,depth},roof);
        for(float sx:{x-w*.5F+.18F,x+w*.5F-.18F}){
            box("Loading canopy outer column",{sx,height*.5F,facez+depth-.18F},{.18F,height,.18F},steel);
            box("Loading canopy longitudinal beam",{sx,height-.16F,facez+depth*.5F},{.15F,.30F,depth},steel);
            if(!far)rod("Loading canopy knee brace",{sx,height-1,facez+depth-.18F},{sx,height-.20F,facez+depth-1.1F},.10F,steel);
        }
        box("Canopy outer transverse beam",{x,height-.16F,facez+depth-.18F},{w,.30F,.17F},steel);
        box("Canopy external gutter",{x,height+.04F,facez+depth+.06F},{w,.14F,.15F},steel);
        drain(x-w*.5F+.18F,facez+depth-.18F,height);
    }
    void plant(float x,float z,float y,float w=1.5F) {
        box("Mechanical equipment concrete curb",{x,y+.13F,z},{w+.18F,.26F,1.18F},concrete);
        box("Air handling equipment cabinet",{x,y+.77F,z},{w,1.02F,1},equipment);
        box("Service air intake grille",{x,y+.79F,z+.511F},{w-.20F,.70F,.025F},dark);
        if(!far){auto& slats=box("Air grille louvers",{x,y+.49F,z+.53F},{w-.22F,.025F,.04F},steel);slats.array_count[1]=7;slats.array_spacing[1]=.10F;}
        box("Service equipment connected pipe",{x+w*.5F+.10F,y+.55F,z-.22F},{.12F,1.1F,.12F},steel);
        // Overlap both the cabinet side and the riser; the riser must not
        // merely stand beside the cabinet with an air gap at its connection.
        box("Service equipment cabinet connection elbow",{x+w*.5F+.04F,y+1.02F,z-.22F},{.22F,.12F,.12F},steel);
        box("Service pipe cabinet support saddle",{x+w*.5F+.04F,y+.52F,z-.22F},{.20F,.07F,.20F},steel);
    }
    void office(float x,float z,float w,float d) {
        shell(x,z,w,d,3.05F,{{-w*.24F,1.05F,0,2.20F,true},{w*.22F,1.5F,.85F,2.20F}});
        flat(x,z,w,d,3.05F);
        box("Staff doorway rain hood",{x-w*.24F,2.53F,z+d*.5F+.45F},{1.55F,.12F,1.1F},blue);
    }
    void dock(float x,float z,float width) {
        for(float sx:{x-width*.5F-.12F,x+width*.5F+.12F})box("Dock vertical rubber seal",{sx,2.75F,z+.19F},{.23F,3.0F,.38F},dark);
        box("Dock upper rubber seal",{x,4.28F,z+.19F},{width+.46F,.26F,.38F},dark);
        box("Dock leveller platform",{x,.96F,z+.28F},{width,.12F,.65F},steel);
        for(float sx:{x-width*.5F+.18F,x+width*.5F-.18F})box("Dock impact buffer",{sx,.58F,z+.27F},{.24F,.60F,.28F},dark);
    }
    void stacks(float x,float z,float width,float depth,unsigned layers=4) {
        for(float sx:{x-width*.35F,x+width*.35F})box("Timber stack ground bearer",{sx,.12F,z},{.20F,.24F,depth},timber);
        if(far){box("Timber bundle silhouette",{x,.75F,z},{width,1.15F,depth},timber);return;}
        auto& boards=box("Layered sawn timber pack",{x,.34F,z},{width,.17F,depth},timber);boards.array_count[1]=layers;boards.array_spacing[1]=.25F;
        for(float sx:{x-width*.35F,x+width*.35F}){auto& fillets=box("Timber drying spacer fillets",{sx,.455F,z},{.10F,.055F,depth},dark);fillets.array_count[1]=layers-1;fillets.array_spacing[1]=.25F;}
        for(float sz:{z-depth*.35F,z+depth*.35F})box("Timber bundle retaining strap",{x,.26F+float(layers)*.125F,sz},{width+.025F,float(layers)*.25F,.035F},steel);
    }
};

AssetDocument make(std::size_t slot,bool far) {
    Builder b(slot,far);
    if(slot==18) {
        b.site(8.18F,1.0F);
        // Two independently supported 7 m production bays, ridge along Z.
        b.shell(-2.1F,-5.F,14,12,5.4F,{{-3.5F,3.5F,0,3.9F,false,true},{3.5F,3.5F,0,3.9F,false,true}});
        for(float x:{-5.6F,1.4F})b.gable(x,-5.F,7,12,5.4F,1.45F);
        b.box("Production central load-bearing spine",{-2.1F,2.7F,-5.F},{.20F,5.4F,12},b.steel);
        b.office(8.9F,-2.F,3.9F,6);
        b.box("Assembly door lintel identification panel",{-2.1F,4.70F,1.03F},{4.2F,.46F,.10F},b.blue);
        b.plant(8.9F,-7.5F,0);
        b.stacks(-10.1F,-7.F,1.1F,3,3);
        b.canopy(-2.1F,.95F,12,1.6F,4.45F);
    } else if(slot==19) {
        b.site(11.2F,1.0F);
        b.shell(-2.0F,-6,19,12,5.7F,{{-6,3.4F,1,4.15F,false,true},{0,3.4F,1,4.15F,false,true},{6,3.4F,1,4.15F,false,true}},1);
        b.gable(-2,-6,19,12,6.7F,.70F);
        // Long low warehouse canopy: 4 m projection, rigid-truck clearance.
        b.canopy(-2,-.02F,19.5F,4,4.8F);
        for(float x:{-8.F,-2.F,4.F})b.dock(x,-.11F,3.4F);
        b.office(11.9F,-2.F,4.2F,6);
        b.plant(11.6F,-8.4F,0,1.7F);
        if(!far)for(float x:{-9.9F,-6.1F,-3.9F,-.1F,2.1F,5.9F})b.box("Rigid truck bay painted guide",{x,.008F,7.8F},{.08F,.016F,7.2F},b.mark);
    } else if(slot==85) {
        b.site(7.2F,1.0F);
        b.shell(0,-4.8F,19,11.6F,6.9F,{{-5.1F,3.2F,0,3.5F,false,true},{1.2F,1.8F,4.9F,6.1F},{6.8F,1.1F,0,2.2F,true}});
        b.box("Food factory supported intermediate floor",{0,3.67F,-4.8F},{18.6F,.18F,11.2F},b.concrete);
        b.flat(0,-4.8F,19,11.6F,6.9F);
        b.box("Clean blue upper factory fascia",{0,6.50F,1.04F},{19,.32F,.14F},b.blue);
        for(float sx:{-9.51F,9.51F})b.box("Continuous blue side fascia",{sx,6.50F,-4.8F},{.12F,.32F,11.6F},b.blue);
        b.box("Continuous blue rear fascia",{0,6.50F,-10.61F},{19,.32F,.12F},b.blue);
        b.canopy(-5.1F,1.02F,4.8F,2.5F,3.95F);
        b.box("Clean staff entry supported wall hood",{6.8F,2.6F,1.48F},{1.8F,.14F,1.2F},b.blue);
        for(float x:{-5.F,0.F,5.F})b.plant(x,-7.F,7.10F,2.3F);
        b.box("Rooftop equipment service walkway",{0,7.23F,-4.6F},{15,.08F,1.2F},b.concrete);
        b.plant(10.6F,-6.F,0,1.1F);
        b.box("Food process roof exhaust curb",{2.4F,7.37F,-1.8F},{1.10F,.55F,1.1F},b.steel);
        b.box("Food process roof exhaust riser",{2.4F,8.30F,-1.8F},{.60F,1.35F,.60F},b.equipment);
        b.box("Supported exhaust weather hood",{2.4F,9.01F,-1.8F},{1.0F,.15F,1.0F},b.steel);
    } else if(slot==86) {
        b.site(10.3F,1.0F);
        b.shell(-2,-5.6F,18,13.2F,7.4F,{{-4.6F,3.2F,1,4.15F,false,true},{1.7F,3.2F,1,4.15F,false,true}},1);
        b.flat(-2,-5.6F,18,13.2F,8.4F);
        for(float x:{-6.6F,-.3F})b.dock(x,.89F,3.2F);
        b.canopy(-3.4F,.9F,12.6F,2.5F,4.85F);
        b.office(10.9F,-2.0F,3.8F,6);
        // Refrigeration compound has a 1.4 m service aisle facing +Z.
        for(float z:{-7.F,-10.F})b.plant(10.4F,z,0,2.3F);
        b.box("Refrigeration pipe bridge support",{8.4F,1.4F,-8.5F},{.12F,2.8F,.12F},b.steel);
        b.box("Insulated refrigeration connected supply",{8.4F,2.8F,-8.5F},{3.0F,.24F,.24F},b.equipment);
        // The bridge penetrates the cold-store wall at x=7 and connects to
        // an overhead header. Branch drops penetrate both compressor tops.
        // The header underside is 2.68 m above the maintenance standing area.
        b.box("Insulated refrigeration overhead branch header",{9.9F,2.8F,-8.5F},{.24F,.24F,3.24F},b.equipment);
        for(float z:{-7.F,-10.F}) {
            b.box("Refrigeration branch drop into compressor",{9.9F,1.95F,z},{.24F,1.70F,.24F},b.equipment);
            b.box("Compressor pipe support bracket",{9.55F,1.45F,z},{.16F,.48F,.16F},b.steel);
            b.box("Compressor branch clamp support arm",{9.76F,1.66F,z},{.52F,.10F,.16F},b.steel);
        }
        b.box("Cold storage blue upper name band",{-2,7.40F,1.06F},{18,.40F,.12F},b.blue);
        if(!far)for(float x:{-8.5F,-4.7F,-2.2F,1.6F})b.box("Cold distribution truck guide",{x,.008F,8.F},{.08F,.016F,8},b.mark);
    } else {
        b.site(9.5F,3.2F);
        // An actual open-sided timber shelter with expressed columns/trusses.
        constexpr float cx=-3.9F,cz=-5.1F,w=14.F,d=14.F,h=4.8F;
        b.box("Timber shelter concrete work pad",{cx,-.06F,cz},{w,.16F,d},b.concrete);
        for(float x:{cx-w*.5F+.20F,cx,cx+w*.5F-.20F})for(float z:{cz-d*.5F+.25F,cz,cz+d*.5F-.25F})
            b.box("Open timber shed structural column",{x,h*.5F,z},{.22F,h,.22F},b.steel);
        b.gable(cx,cz,w,d,h,1.35F,false);
        b.box("Timber shelter weather rear panel",{cx,2.4F,cz-d*.5F+.08F},{w,4.8F,.16F},b.wall);
        for(float x:{-8.F,-.3F})for(float z:{-8.F,-3.9F})b.stacks(x,z,3.5F,2.4F,5);
        b.office(10.0F,.2F,3.8F,6);
        b.plant(10.0F,-5.F,0,1.2F);
        // Two orderly log stacks leave the centre/front forklift apron empty.
        for(float x:{5.0F,6.1F})for(unsigned k=0;k<(far?2U:3U);++k){
            auto& log=b.box("Round log stock supported on ground bearers",{x,.40F+float(k)*.53F,-8.5F},{.56F,5.2F,.56F},b.timber);
            log.kind=AssetObjectKind::Cylinder;log.rotation_degrees[0]=90;log.segments=far?6:10;
        }
        for(float z:{-10.2F,-6.8F})b.box("Log stock retaining ground bearer",{5.55F,.12F,z},{2.1F,.24F,.25F},b.timber);
    }
    return b.doc;
}

void photographic_interiors(AssetDocument& doc,std::size_t slot) {
    using namespace industrial_interiors;
    const auto rooms=add_materials(doc,slot);
    const auto material=[&](const char* name,std::array<float,4> color,const char* texture="") {
        const auto index=static_cast<std::uint16_t>(doc.materials.size());
        doc.materials.push_back({name,texture,.03F,.78F,0,color,1});return index;
    };
    const auto walk=material("Protected industrial staff route green",{.28F,.43F,.36F,1});
    const auto edge=material("Protected industrial pedestrian white edge",{.84F,.86F,.80F,1});
    const auto bins=material("Protected industrial returnable containers",slot==85||slot==86?
        std::array<float,4>{.40F,.62F,.71F,1}:std::array<float,4>{.61F,.39F,.19F,1});
    const auto bench=material("Protected industrial work surface",slot==85||slot==86?
        std::array<float,4>{.72F,.78F,.78F,1}:std::array<float,4>{.38F,.46F,.42F,1});
    if(slot==85||slot==86)doc.materials[rooms.lamp].base_color={.83F,.93F,1.F,1};
    struct Bay {P position,dimensions;};
    std::vector<Bay> bays;
    for(auto& object:doc.objects) {
        if(object.name=="Recessed glazing in true wall aperture")
            object.face_materials.fill(slot==85?rooms.production:rooms.office);
        if(object.name=="Loading bay recessed interior closeout") {
            // This is the original physical rear wall, 2.2 m behind the
            // aperture. Its face remains beyond the entire loading sweep.
            bays.push_back({object.position,object.dimensions});
            object.name="Industrial photographic rear wall [face +Z]";
            object.face_materials.fill(rooms.rear);
        }
        if(object.name=="Continuous pedestrian strip to road")object.face_materials.fill(walk);
        if(object.name=="Pedestrian separation paint")object.face_materials.fill(edge);
    }
    for(const auto& bay:bays) {
        const float x=bay.position[0],back=bay.position[2];
        const float floor=bay.position[1]-bay.dimensions[1]*.5F+.02F;
        const float top=bay.position[1]+bay.dimensions[1]*.5F;
        // The shallow supported fittings are against the rear wall. Their
        // frontmost face is back+.52, clear even of the dock recess sweeps
        // (freight ends at -1.65, refrigeration at -.65).
        const float z=back+.34F,w=bay.dimensions[0]-.48F;
        if(slot==18||slot==85) {
            box(doc,slot==85?"Washable stainless packing table top":"Assembly inspection workbench top",
                {x,floor+.88F,z},{w,.10F,.34F},bench);
            for(float sx:{x-w*.5F+.09F,x+w*.5F-.09F})for(float sz:{z-.11F,z+.11F})
                box(doc,"Rear workbench supported steel leg",{sx,floor+.415F,sz},{.065F,.83F,.065F},2);
            box(doc,"Rear workbench lower shelf",{x,floor+.23F,z},{w-.10F,.045F,.30F},bench);
            box(doc,slot==85?"Food clean packing tray":"Assembly component tray",
                {x-.45F,floor+1.005F,z},{.62F,.15F,.26F},bins);
            box(doc,slot==85?"Food clean lidded returnable crate":"Assembly parts returnable crate",
                {x+.48F,floor+.43F,z},{.65F,.35F,.28F},bins);
            if(slot==18) {
                box(doc,"Assembly bench mounted vise base",{x+.62F,floor+.98F,z},{.25F,.10F,.25F},2);
                box(doc,"Assembly bench vise jaws",{x+.62F,floor+1.08F,z},{.28F,.10F,.12F},2);
            }
        } else {
            for(float sx:{x-w*.5F+.06F,x+w*.5F-.06F})for(float sz:{z-.12F,z+.12F})
                box(doc,"Rear dock shelving floor supported upright",{sx,floor+.93F,sz},{.06F,1.86F,.06F},2);
            for(float level:{.18F,.80F,1.42F}) {
                box(doc,"Rear dock shelving cross shelf",{x,floor+level,z},{w,.065F,.34F},bench);
                for(float dx:{-.60F,.30F})box(doc,slot==86?"Cold chain sealed food tote":"Freight sorted dispatch carton",
                    {x+dx,floor+level+.205F,z},{.62F,.345F,.28F},bins);
            }
        }
        box(doc,"Loading bay soffit mounted task light",{x,top-.17F,back+1.30F},{1.35F,.06F,.20F},rooms.lamp);
        // Steel drain lies below the sweep's floor+.08 clearance plane.
        box(doc,"Loading bay flush threshold drain",{x,floor+.006F,back+2.25F},
            {bay.dimensions[0]-.20F,.012F,.13F},2);
    }
    if(slot==87) {
        // The image is fixed to the genuine opaque rear weather panel. The
        // open shed and its full-length forklift aisle remain physical space.
        for(float x:{-7.4F,-.4F})rear(doc,{x,2.26F,-11.92F},{6.40F,4.45F,.018F},rooms);
        box(doc,"Timber rear cutting bench supported top",{-8.0F,1.00F,-10.80F},{3.3F,.12F,.62F},9);
        for(float x:{-9.4F,-6.6F})for(float z:{-11.02F,-10.58F})
            box(doc,"Timber cutting bench anchored leg",{x,.48F,z},{.10F,.92F,.10F},2);
        box(doc,"Timber rear cutting bench vise base",{-8.8F,1.11F,-10.70F},{.33F,.10F,.32F},2);
        box(doc,"Timber cutting bench vise jaws",{-8.8F,1.21F,-10.70F},{.34F,.10F,.12F},2);
        for(float x:{-7.4F,-.4F}) {
            for(float sx:{x-.70F,x+.70F})box(doc,"Timber roof tie lamp suspension",
                {sx,4.36F,-11.65F},{.035F,.32F,.035F},2);
            box(doc,"Timber roof tie suspended task light",{x,4.16F,-11.65F},{1.5F,.08F,.18F},rooms.lamp);
        }
    }
    // Reuse only names that fit the trade. Food and timber keep their
    // architectural fascia instead of acquiring an unrelated company name.
    if(slot==18||slot==19||slot==86) {
        const auto sign=material("Protected industrial Japanese company nameplate",{1,1,1,1},
            slot==18?"sign_industry_workshop":"sign_industry_logistics");
        if(slot==18) {
            for(auto& object:doc.objects)if(object.name=="Assembly door lintel identification panel")
                object.face_materials[0]=sign;
        } else {
            auto& plate=box(doc,"Warehouse office Japanese company nameplate",
                {slot==19?11.9F:10.9F,2.64F,1.135F},{2.1F,.36F,.05F},2);
            plate.face_materials[0]=sign;
        }
    }
}
}
AssetDocument previous_document(std::size_t slot){return make(slot,false);}
AssetDocument document(std::size_t slot){auto result=make(slot,false);photographic_interiors(result,slot);return result;}
AssetDocument distant_document(const AssetDocument& source){
    const int slot=index(source);if(slot<0)return source;
    auto result=make(static_cast<std::size_t>(slot),true);
    if(industrial_interiors::active(source))photographic_interiors(result,static_cast<std::size_t>(slot));
    result.materials=source.materials;
    result.id=source.id;result.revision=source.revision;result.name=source.name;result.provenance=source.provenance;
    result.growable=source.growable;result.transform=source.transform;result.appearances.clear();return result;
}
}
