#include "engine/assets/industrial_small.h"
#include "engine/assets/industrial_interiors.h"
#include "engine/assets/commercial_reference_geometry.h"
#include <algorithm>
#include <stdexcept>

namespace metroplex::assets::industrial_small {
namespace {
using P=std::array<float,3>;
constexpr float ground=.10F;
struct Hole {float x,w,lo,hi; int kind=0;}; // 0 glass, 1 open personnel door, 2 raised shutter, 3 closed shutter
struct Builder {
    AssetDocument doc; bool far;
    std::uint16_t wall,roof,trim,glass,concrete,steel,equipment,timber,mark,shutter;
    Builder(std::size_t slot,bool distant):far(distant) {
        auto it=std::find(indices.begin(),indices.end(),slot);
        if(it==indices.end())throw std::out_of_range("small industrial slot");
        const auto i=static_cast<std::size_t>(it-indices.begin());
        constexpr std::array<const char*,4> names{"Repair Workshop","Light Fabrication","Local Warehouse","Sawtooth Textile Works"};
        doc.id=id(slot);doc.name=names[i];
        doc.provenance="Metroplex industrial small v2; "+doc.name+
            "; original metre-scale site; exterior photographs inspected 2026-10-09; assumed plan and dimensions";
        doc.growable={true,GrowableBuildingUse::Industrial,GrowableBuildingDensity::Low,1,
            float(footprints[i][0]),float(footprints[i][1]),float(footprints[i][0]),1,1,"japan"};
        wall=mat("Exterior wall",slot==17?std::array<float,4>{.43F,.56F,.62F,1}:std::array<float,4>{.82F,.82F,.75F,1},
            slot==15?"wall_sprayed_mortar_japan_02":"wall_corrugated_zinc_bluegrey_02",2.4F);
        roof=mat("Main roof metal",slot==84?std::array<float,4>{.50F,.25F,.15F,1}:std::array<float,4>{.37F,.43F,.45F,1},"roof_metal_folded_factory_01",2.2F);
        trim=mat("Architectural painted trim",{.65F,.69F,.69F,1});
        glass=mat("Protected glazing",{.17F,.29F,.34F,1});doc.materials[glass].roughness=.20F;doc.materials[glass].reflectivity=.24F;
        concrete=mat("Concrete paving and foundations",{.62F,.63F,.60F,1},"concrete001",3);
        steel=mat("Protected structural steel",{.22F,.25F,.25F,1});
        equipment=mat("Protected equipment enamel",{.63F,.68F,.61F,1});
        timber=mat("Architectural timber",{.41F,.31F,.22F,1},"japan_house_refine_door_oak_v01",1.6F);
        mark=mat("Protected safety markings",{.83F,.70F,.31F,1});
        shutter=mat("Architectural shutters",{.57F,.60F,.60F,1});
        if(slot==16)doc.materials[wall].base_color={.67F,.73F,.65F,1};
        if(slot==84){doc.materials[wall].base_color={.79F,.76F,.65F,1};doc.materials[wall].texture="wall_siding_lap_white_01";}
    }
    std::uint16_t mat(const char* n,std::array<float,4> c,const char* t="",float s=1) {
        const auto i=static_cast<std::uint16_t>(doc.materials.size());doc.materials.push_back({n,t,.03F,.82F,0,c,s});return i;
    }
    AssetObject& box(std::string n,P p,P d,std::uint16_t m) {
        AssetObject o;o.id=static_cast<std::uint32_t>(doc.objects.size()+1);o.name=std::move(n);
        o.position=p;o.dimensions=d;o.face_materials.fill(m);doc.objects.push_back(o);return doc.objects.back();
    }
    void beam(const char* n,P a,P b,float s,std::uint16_t m) {
        const float dx=b[0]-a[0],dy=b[1]-a[1],dz=b[2]-a[2];
        auto& o=box(n,{(a[0]+b[0])/2,(a[1]+b[1])/2,(a[2]+b[2])/2},{s,std::sqrt(dx*dx+dy*dy+dz*dz),s},m);
        o.rotation_degrees[0]=std::atan2(dz,std::hypot(dx,dy))*57.2957795F;
        o.rotation_degrees[2]=std::atan2(-dx,dy)*57.2957795F;
    }
    void turn(std::size_t begin,float x,float z,int q) {
        for(std::size_t i=begin;i<doc.objects.size();++i){auto& o=doc.objects[i];
            for(int k=0;k<q;++k){float p=o.position[0];o.position[0]=o.position[2];o.position[2]=-p;
                float s=o.array_spacing[0];o.array_spacing[0]=o.array_spacing[2];o.array_spacing[2]=-s;
                std::swap(o.array_count[0],o.array_count[2]);o.rotation_degrees[1]+=90;}
            o.position[0]+=x;o.position[2]+=z;}
    }
    // Each rectangular opening removes actual wall intervals. No hall core is emitted.
    void facade(float w,float z,float lo,float hi,std::vector<Hole> holes) {
        std::sort(holes.begin(),holes.end(),[](auto a,auto b){return a.x<b.x;});
        std::vector<float> ys{lo,hi};for(auto h:holes){ys.push_back(h.lo);ys.push_back(h.hi);}
        std::sort(ys.begin(),ys.end());ys.erase(std::unique(ys.begin(),ys.end()),ys.end());
        for(std::size_t j=1;j<ys.size();++j){float y0=ys[j-1],y1=ys[j],mid=(y0+y1)/2,cursor=-w/2;
            for(auto h:holes)if(mid>h.lo && mid<h.hi){float left=h.x-h.w/2;
                if(left>cursor+.001F)box("Wall aperture pier",{(left+cursor)/2,mid,z},{left-cursor,y1-y0,.18F},wall);
                cursor=h.x+h.w/2;}
            if(cursor<w/2-.001F)box("Wall aperture band",{(cursor+w/2)/2,mid,z},{w/2-cursor,y1-y0,.18F},wall);}
        for(auto h:holes){float cy=(h.lo+h.hi)/2,hh=h.hi-h.lo;
            // Retain four frame pieces in Far too: important dark aperture edge.
            auto& jamb=box("Aperture left and right jamb",{h.x-h.w/2+.045F,cy,z+.025F},{.09F,hh,.24F},trim);
            jamb.array_count[0]=2;jamb.array_spacing[0]=h.w-.09F;
            auto& head=box("Aperture head and sill",{h.x,h.lo+.035F,z+.025F},{h.w-.18F,.07F,.24F},trim);
            head.array_count[1]=2;head.array_spacing[1]=hh-.07F;
            if(h.kind==0){box("Recessed factory glazing",{h.x,cy,z-.045F},{h.w-.18F,hh-.14F,.025F},glass);
                if(!far)box("Sliding sash meeting stile",{h.x,cy,z+.025F},{.04F,hh-.14F,.08F},trim);}
            if(h.kind==1){
                // A sliding personnel leaf parked outside the hole, on the interior wall.
                box("Personnel door parked sliding leaf",{h.x-h.w-.03F,cy,z-.18F},{h.w,hh-.08F,.05F},shutter);
                if(!far)box("Personnel door sliding track",{h.x-h.w/2,h.hi+.11F,z-.17F},{h.w*2+.15F,.055F,.09F},steel);
            }
            if(h.kind>=2){box("Roller shutter hood",{h.x,h.hi+.14F,z+.18F},{h.w+.26F,.38F,.45F},shutter);
                const float bottom=h.kind==3?h.lo+.075F:h.hi-.28F;
                box(h.kind==3?"Closed recessed roller shutter":"Raised shutter short curtain",{h.x,(bottom+h.hi)/2,z-.035F},{h.w-.19F,h.hi-bottom,.055F},shutter);
                if(!far){unsigned count=h.kind==3?static_cast<unsigned>((h.hi-bottom)/.13F):2;
                    auto& ribs=box("Shutter horizontal folds",{h.x,bottom+.04F,z+.004F},{h.w-.22F,.025F,.027F},trim);
                    ribs.array_count[1]=count;ribs.array_spacing[1]=.13F;}}
        }
    }
    void site(float walkway) {
        const float w=doc.growable.footprint_width,d=doc.growable.footprint_depth;
        box("Whole site concrete apron",{0,.04F,0},{w-.12F,.08F,d-.12F},concrete);
        box("Separate pedestrian painted approach",{walkway,.087F,d*.25F},{1.25F,.014F,d*.5F-.16F},mark);
        box("Rear site boundary curb",{0,.20F,-d/2+.12F},{w-.24F,.24F,.12F},concrete);
        for(float x:{-w/2+.12F,w/2-.12F})box("Side site boundary curb",{x,.20F,-1.5F},{.12F,.24F,d-3.3F},concrete);
    }
    void hall(float w,float front,float back,float top,const std::vector<Hole>& front_holes,bool side_windows=true) {
        box("Level industrial floor",{0,.06F,(front+back)/2},{w,.08F,front-back},concrete);
        facade(w,front,ground,top,front_holes);
        auto rear=doc.objects.size();facade(w,0,ground,top,{{-w*.26F,1.6F,top-1.65F,top-.55F},{w*.26F,1.6F,top-1.65F,top-.55F}});turn(rear,0,back,2);
        for(float x:{-w/2+.09F,w/2-.09F}){
            auto begin=doc.objects.size();std::vector<Hole> windows;
            if(side_windows)for(float u:{-.27F,.27F})windows.push_back({u*(front-back),1.8F,top-1.7F,top-.60F});
            facade(front-back-.18F,0,ground,top,windows);turn(begin,x,(front+back)/2,x>0?1:3);}
        for(float x:{-w/2+.26F,w/2-.26F}){
            auto& posts=box("Hall structural side columns",{x,(top+ground)/2,back+.30F},{.18F,top-ground,.20F},steel);
            posts.array_count[2]=3;posts.array_spacing[2]=(front-back-.6F)/2;}
    }
    void gable(float w,float front,float back,float eave,float rise) {
        const float run=w/2+.27F,angle=std::atan2(rise,run)*57.2957795F;
        for(float side:{-1.F,1.F}){
            auto& slope=box("Long span metal roof slope",{side*run/2,eave+rise/2,(front+back)/2},{std::hypot(run,rise),.13F,front-back+.55F},roof);
            slope.rotation_degrees[2]=-side*angle;
            box("Roof edge continuous gutter",{side*(run-.04F),eave-.06F,(front+back)/2},{.15F,.16F,front-back+.57F},trim);
            if(!far){box("Connected gutter downpipe",{side*(w/2+.15F),eave/2,back+.22F},{.09F,eave-.16F,.09F},trim);
                box("Downpipe ground drain",{side*(w/2+.15F),.10F,back+.22F},{.36F,.035F,.36F},steel);}}
        box("Continuous ridge cap",{0,eave+rise+.06F,(front+back)/2},{.24F,.13F,front-back+.59F},trim);
        const float inset_rise=rise*w/(2*run);
        for(float z:{front,back}){
            auto& g=box("True triangular gable closure",{0,eave+inset_rise/3,z},{w*1.154701F,.18F,inset_rise*1.333333F},wall);
            g.kind=AssetObjectKind::Cylinder;g.segments=3;g.rotation_degrees={-90,0,0};}
        for(float z:{back+.28F,(front+back)/2,front-.28F}){
            box("Roof truss horizontal tie",{0,eave-.13F,z},{w-.35F,.18F,.16F},steel);
            if(!far){beam("Roof truss supported top chord",{-w/2+.25F,eave-.13F,z},{0,eave+inset_rise-.13F,z},.11F,steel);
                beam("Roof truss supported top chord",{0,eave+inset_rise-.13F,z},{w/2-.25F,eave-.13F,z},.11F,steel);
                box("Roof truss king post",{0,eave+inset_rise/2-.13F,z},{.10F,inset_rise,.10F},steel);}}
    }
    void canopy(float x,float front,float w,float y,float depth=1.1F) {
        box("Supported entrance metal canopy",{x,y,front+depth/2},{w,.13F,depth},roof);
        for(float sx:{x-w/2+.13F,x+w/2-.13F})beam("Canopy wall connected diagonal bracket",{sx,y-.65F,front+.13F},{sx,y-.08F,front+depth-.1F},.07F,steel);
    }
    void service(float x,float z,float wallx) {
        box("Equipment concrete housekeeping pad",{x,.17F,z},{1.0F,.14F,2.2F},concrete);
        box("Compressor supported enclosure",{x,.74F,z-.45F},{.72F,1.0F,.85F},equipment);
        box("Service condenser",{x,.60F,z+.58F},{.78F,.72F,.63F},equipment);
        if(!far){box("Condenser exposed grille",{x,.60F,z+.91F},{.66F,.56F,.025F},steel);
            box("Connected service cable conduit",{(x+wallx)/2,.48F,z},{std::abs(x-wallx),.05F,.055F},equipment);
            box("Equipment wall riser",{wallx,.91F,z},{.075F,.90F,.075F},equipment);
            box("Electrical service wall cabinet",{wallx,1.4F,z},{.16F,.62F,.50F},equipment);}
    }
    void pallet(float x,float z,bool rolls=false) {
        box("Stored freight pallet",{x,.18F,z},{1.15F,.16F,.95F},timber);
        if(rolls){auto& roll=box("Textile roll bundle",{x,.66F,z},{.72F,.92F,.72F},equipment);roll.kind=AssetObjectKind::Cylinder;roll.segments=far?6:10;}
        else box("Strapped freight box",{x,.68F,z},{.97F,.85F,.82F},equipment);
        if(!far)for(float dx:{-.32F,.32F})box("Freight packaging bands",{x+dx,.69F,z+.418F},{.035F,.81F,.016F},steel);
    }
    void machining_interior(float x,float z) {
        box("Machine tool supported base",{x,.39F,z},{1.65F,.58F,.84F},steel);
        box("Machine tool headstock",{x-.5F,1.05F,z},{.48F,.74F,.72F},equipment);
        box("Machine tool bed",{x+.16F,.86F,z},{1.2F,.22F,.59F},equipment);
        if(!far){box("Machine tool spindle housing",{x+.60F,1.11F,z},{.27F,.39F,.41F},steel);
            box("Machine tool splash guard",{x,1.15F,z-.4F},{1.62F,.90F,.05F},equipment);}
    }
};

AssetDocument make(std::size_t slot,bool far) {
    Builder b(slot,far);
    if(slot==15){
        // Compact two-storey machining shop. Open bay is 3.4 x 3.25 m before frames.
        b.site(3.2F);b.hall(9.2F,2.0F,-6.35F,3.55F,{{-.9F,3.4F,.10F,3.35F,2},{3.2F,1.1F,.10F,2.3F,1}});
        b.box("Office intermediate supported slab",{0,3.62F,-2.175F},{9.2F,.14F,8.35F},b.concrete);
        b.facade(9.2F,2.0F,3.69F,6.45F,{{-2.6F,1.85F,4.35F,5.80F},{0,1.85F,4.35F,5.80F},{2.6F,1.85F,4.35F,5.80F}});
        for(float x:{-4.51F,4.51F}){auto s=b.doc.objects.size();b.facade(8.17F,0,3.69F,6.45F,{{-2,1.5F,4.5F,5.7F},{2,1.5F,4.5F,5.7F}});b.turn(s,x,-2.175F,x>0?1:3);}
        auto s=b.doc.objects.size();b.facade(9.2F,0,3.69F,6.45F,{{-2.6F,1.85F,4.35F,5.80F},{2.6F,1.85F,4.35F,5.80F}});b.turn(s,0,-6.35F,2);
        b.box("Office flat metal roof",{0,6.50F,-2.175F},{9.65F,.16F,8.80F},b.roof);
        for(float z:{2.15F,-6.5F})b.box("Flat roof edge flashing",{0,6.60F,z},{9.65F,.13F,.14F},b.trim);
        for(float x:{-4.75F,4.75F})b.box("Flat roof side flashing",{x,6.60F,-2.175F},{.14F,.13F,8.80F},b.trim);
        b.canopy(-.90F,2.1F,3.9F,3.82F,.8F);b.canopy(3.2F,2.1F,1.6F,2.65F,.75F);
        b.service(-5.2F,.6F,-4.61F);b.machining_interior(-2.8F,-3.6F);b.machining_interior(2.8F,-4.2F);
        // Internal straight stair, full 1.10m treads and upper floor opening.
        // The stair reaches a side landing; omit slab above its flight by replacing its solid slab.
        auto slab=std::find_if(b.doc.objects.begin(),b.doc.objects.end(),[](auto& o){return o.name=="Office intermediate supported slab";});
        slab->dimensions[0]=7.9F;slab->position[0]=-.65F;
        b.box("Office stair rear landing",{3.95F,3.62F,-5.5F},{1.3F,.14F,1.70F},b.concrete);
        if(!far)for(int i=0;i<20;++i)b.box("Internal office stair tread",{3.95F,.10F+(i+1)*.1795F-.045F,.7F-(i+.5F)*.2675F},{1.1F,.09F,.28F},b.steel);
        if(far){auto& ramp=b.box("Distant office stair sloping flight",{3.95F,1.855F,-1.975F},{1.10F,.10F,std::hypot(5.35F,3.59F)},b.steel);ramp.rotation_degrees[0]=std::atan2(3.59F,5.35F)*57.2957795F;}
        for(float x:{3.41F,4.49F})b.beam("Office stair sloping stringer",{x,.11F,.7F},{x,3.60F,-4.65F},.09F,b.steel);
        b.beam("Office stair supported handrail",{3.41F,1.16F,.7F},{3.41F,4.75F,-4.65F},.05F,b.steel);
        b.box("Office stair void upper guard rail",{3.30F,4.75F,-1.30F},{.05F,.05F,6.30F},b.steel);
        auto& guard=b.box("Office stair void anchored guard posts",{3.30F,4.22F,-4.40F},{.045F,1.06F,.045F},b.steel);
        guard.array_count[2]=7;guard.array_spacing[2]=1.03F;
        if(!far){auto& middle=b.box("Office stair void middle guard rails",{3.30F,4.05F,-1.30F},{.04F,.04F,6.30F},b.steel);middle.array_count[1]=2;middle.array_spacing[1]=.35F;}
        if(!far){b.box("Workshop wall mounted task lamp",{-3.5F,2.8F,2.18F},{.4F,.11F,.17F},b.equipment);
            b.box("Roof connected rainwater downpipe",{4.7F,3.25F,-6.3F},{.08F,6.30F,.08F},b.trim);}
    }else if(slot==16){
        b.site(4.6F);b.hall(11.8F,2.25F,-7.65F,4.0F,{{-.9F,4.2F,.10F,3.65F,2},{4.6F,1.1F,.10F,2.3F,1}});
        b.gable(11.8F,2.25F,-7.65F,4.0F,1.25F);b.canopy(-.9F,2.35F,5.0F,3.95F,1.5F);
        b.service(-6.7F,.85F,-5.91F);b.machining_interior(-4.3F,-3.8F);b.pallet(4.6F,-6.5F);
        // Sheet-stock rack is at the rear, outside the 3m wide inbound lane.
        b.box("Sheet stock supported rack",{0,.55F,-6.6F},{3.5F,.9F,.65F},b.steel);
        b.box("Sheet stock vertical sheets",{0,1.40F,-6.60F},{3.0F,1.7F,.22F},b.equipment);
        if(!far){auto& ribs=b.box("Shed vertical seam rhythm",{-5.4F,2.10F,-7.76F},{.025F,3.75F,.028F},b.trim);ribs.array_count[0]=20;ribs.array_spacing[0]=.56F;}
    }else if(slot==17){
        b.site(7.1F);b.hall(16.6F,3.4F,-9.5F,5.9F,{{-4.3F,4.8F,.10F,4.9F,2},{1.6F,4.8F,.10F,4.9F,3},{7.1F,1.1F,.10F,2.3F,1}});
        b.gable(16.6F,3.4F,-9.5F,5.9F,1.10F);b.canopy(-1.3F,3.5F,12.0F,5.55F,1.45F);
        b.service(-9.0F,2.0F,-8.31F);
        for(float x:{-5.9F,0.F,5.9F}){b.pallet(x,-7.8F);if(!far)b.pallet(x,-5.6F);}
        b.box("Rear warehouse storage rack upper deck",{0,2.2F,-7.8F},{13.5F,.16F,1.25F},b.steel);
        for(float x:{-6.55F,0.F,6.55F})b.box("Rear storage rack supporting upright",{x,1.25F,-7.8F},{.12F,2.3F,1.1F},b.steel);
        if(!far){auto& ribs=b.box("Warehouse rear vertical rib rhythm",{-7.9F,3.0F,-9.61F},{.03F,5.65F,.035F},b.trim);ribs.array_count[0]=28;ribs.array_spacing[0]=.585F;}
    }else{
        b.site(6.7F);b.hall(17.4F,4.2F,-8.4F,3.55F,{{-5.5F,3.0F,.10F,3.05F,2},{-.7F,2.4F,1.05F,2.7F},{3.0F,1.8F,1.05F,2.7F},{6.7F,1.1F,.10F,2.3F,1}});
        // Four asymmetric sawteeth repeat across the frontage; high glazed faces look -X.
        // The sawtooth profile is closed by narrow overlapping vertical infill strips.
        constexpr float pitch=4.35F,rise=1.55F,top=3.55F;
        for(int n=0;n<4;++n){float left=-8.7F+n*pitch,right=left+pitch;
            auto& slope=b.box("Sawtooth long rust-red metal roof plane",{(left+right)/2,top+rise/2,-2.1F},{std::hypot(pitch,rise)+.10F,.16F,13.2F},b.roof);
            slope.rotation_degrees[2]=-std::atan2(rise,pitch)*57.2957795F;
            // Vertical northlight between high eave and valley; glass has its own protected material.
            b.box("Sawtooth vertical northlight glazing",{left+.025F,top+rise/2,-2.1F},{.055F,rise-.10F,12.65F},b.glass);
            for(float y:{top+.04F,top+rise-.04F})b.box("Northlight horizontal frame",{left,y,-2.1F},{.11F,.08F,12.95F},b.timber);
            auto& mull=b.box("Northlight vertical framing",{left,top+rise/2,-8.4F},{.11F,rise,.09F},b.timber);
            mull.array_count[2]=far?2:8;mull.array_spacing[2]=12.6F/float(mull.array_count[2]-1);
            b.box("Sawtooth valley gutter",{right-.03F,top+.005F,-2.1F},{.15F,.13F,13.22F},b.trim);
            // Infill strip top is beneath the 160mm roof thickness, preventing visible end holes.
            const int slices=far?12:18;float sw=pitch/float(slices);
            for(float z:{4.2F,-8.4F})for(int k=0;k<slices;++k){float x=left+(k+.5F)*sw,h=rise*(1-(k+.5F)/float(slices));
                b.box("Sawtooth end infill",{x,top+h/2,z},{sw+.006F,h,.18F},b.wall);}
            for(float z:{4.32F,-8.52F})b.beam("Sawtooth sloping timber bargeboard",{left,top+rise,z},{right,top,z},.15F,b.timber);
            for(float z:{-8.10F,-2.1F,3.9F}){
                b.box("Textile roof supported tie beam",{(left+right)/2,top-.13F,z},{pitch,.18F,.16F},b.timber);
                b.box("Textile interior column",{left+.08F,(top+ground)/2,z},{.15F,top-ground,.15F},b.timber);}
            if(!far)b.box("Sawtooth connected rear downpipe",{right-.03F,top/2,-8.57F},{.07F,top-.12F,.07F},b.trim);
        }
        b.canopy(-5.5F,4.30F,3.45F,3.32F,.8F);b.canopy(6.7F,4.30F,1.6F,2.65F,.75F);
        b.service(9.65F,2.8F,8.71F);b.pallet(-7.2F,-6.3F,true);b.pallet(6.6F,-6.6F,true);
        for(float x:{-.7F,3.7F}){
            b.box("Loom supported timber frame",{x,.75F,-4.3F},{2.2F,1.3F,1.1F},b.timber);
            b.box("Loom cloth bed",{x,1.12F,-3.8F},{1.8F,.12F,.9F},b.equipment);
            if(!far)b.box("Loom overhead crossbar",{x,1.76F,-4.3F},{2.3F,.13F,.14F},b.timber);}
    }
    for(std::size_t i=0;i<b.doc.objects.size();++i)b.doc.objects[i].id=static_cast<std::uint32_t>(i+1);
    return b.doc;
}
}
namespace {
void photographic_workshop(AssetDocument& doc) {
    // The original v2 assembly stays reproducible for existing saves. Only the
    // new workshop revision receives these room plates and the rear feature wall.
    doc.provenance += "; photographic room proof v1; original ImageGen office/workshop day-night atlas";
    const auto room=[&](const char* name,float emission) {
        const auto slot=static_cast<std::uint16_t>(doc.materials.size());
        doc.materials.push_back({name,"industrial_workshop_interior_daynight_v01",
            .28F,.23F,emission,{1,1,1,1},1});
        return slot;
    };
    const auto office=room("Photographic interior: office",.66F);
    const auto workshop=room("Photographic interior: workshop",.66F);
    const auto rear=room("Photographic interior: workshop rear wall",.55F);
    doc.materials[rear].roughness=.83F;doc.materials[rear].reflectivity=.03F;
    for(auto& object:doc.objects)if(object.name=="Recessed factory glazing")
        object.face_materials.fill(object.position[1]>4.F?office:workshop);
    AssetObject back;
    back.id=static_cast<std::uint32_t>(doc.objects.size()+1);
    back.name="Workshop rear photographic feature wall [face +Z]";
    back.position={-.9F,1.76F,-6.20F};back.dimensions={3.42F,3.13F,.025F};
    back.face_materials.fill(rear);doc.objects.push_back(back);
    // The compact renderer keeps the slab's top face, so a separate thin rim
    // closes its exposed edge at low camera angles without filling the stair void.
    const auto fascia=[&](P position,P dimensions) {
        AssetObject rim;rim.id=static_cast<std::uint32_t>(doc.objects.size()+1);
        rim.name="Office slab perimeter fascia";rim.position=position;rim.dimensions=dimensions;
        rim.face_materials.fill(2);doc.objects.push_back(rim);
    };
    for(float z:{2.04F,-6.39F})fascia({0,3.62F,z},{9.30F,.20F,.10F});
    for(float x:{-4.56F,4.56F})fascia({x,3.62F,-2.175F},{.10F,.20F,8.35F});
    const auto lamp=static_cast<std::uint16_t>(doc.materials.size());
    doc.materials.push_back({"Metropolitan continuous emission: workshop task lamp","",
        .04F,.6F,.65F,{.93F,.83F,.65F,1},1});
    for(auto& object:doc.objects)if(object.name=="Workshop wall mounted task lamp")
        object.face_materials.fill(lamp);
}

// Slot 15 only. The reference shows the front, left flank and roof; the rear
// retains the existing inferred plan. No wall aperture or operational path moves.
void japanese_workshop_finish(AssetDocument& doc,bool far) {
    doc.provenance += "; Japanese repair workshop reference 0015 v1; front-left observed, rear inferred";
    const auto material=[&](const char* name,std::array<float,4> color,const char* texture="") {
        const auto index=static_cast<std::uint16_t>(doc.materials.size());
        doc.materials.push_back({name,texture,.04F,.83F,0,color,1});return index;
    };
    // The blue-grey zinc photograph is multiplied into albedo in the shader.
    // Painted ivory sheet metal uses its authored colour here; shallow folds
    // provide the profile without doubling the photographed corrugation.
    const auto siding=material("Workshop ivory folded siding",{.80F,.78F,.70F,1});
    doc.materials[siding].texture_scale_m=2.4F;
    doc.materials[siding].reflectivity=.025F;doc.materials[siding].roughness=.90F;
    const auto rib=material("Workshop siding raised seam",{.735F,.72F,.65F,1});
    doc.materials[rib].reflectivity=.025F;doc.materials[rib].roughness=.90F;
    const auto metal=material("Workshop galvanized roof and flashing",{.62F,.66F,.67F,1},"roof_metal_folded_factory_01");
    doc.materials[metal].texture_scale_m=2.2F;doc.materials[metal].roughness=.78F;
    const auto bright=material("Workshop galvanized seam highlight",{.50F,.54F,.54F,1});
    doc.materials[bright].reflectivity=.025F;doc.materials[bright].roughness=.84F;
    const auto grime=material("Workshop restrained oxidized drip edge",{.40F,.35F,.28F,1});
    const auto rubber=material("Workshop tyre rubber",{.075F,.082F,.078F,1});
    const auto yellow=material("Workshop yellow personnel approach",{.93F,.83F,.38F,1});
    const auto sign=material("Workshop Japanese trade sign",{1,1,1,1},"sign_industry_workshop");
    const auto red=material("Workshop vermilion tool chest and extinguisher",{.52F,.13F,.09F,1});
    const auto box=[&](const char* name,P p,P d,std::uint16_t m)->AssetObject& {
        AssetObject o;o.id=static_cast<std::uint32_t>(doc.objects.size()+1);
        o.name=name;o.position=p;o.dimensions=d;o.face_materials.fill(m);
        doc.objects.push_back(o);return doc.objects.back();
    };
    const auto cylinder=[&](const char* name,P p,P d,std::uint16_t m)->AssetObject& {
        auto& o=box(name,p,d,m);o.kind=AssetObjectKind::Cylinder;o.segments=far?6:12;return o;
    };
    const auto beam=[&](const char* name,P a,P b,float width,std::uint16_t m) {
        const float dx=b[0]-a[0],dy=b[1]-a[1],dz=b[2]-a[2];
        auto& o=box(name,{(a[0]+b[0])/2,(a[1]+b[1])/2,(a[2]+b[2])/2},
                    {width,std::sqrt(dx*dx+dy*dy+dz*dz),width},m);
        o.rotation_degrees[0]=std::atan2(dz,std::hypot(dx,dy))*57.2957795F;
        o.rotation_degrees[2]=std::atan2(-dx,dy)*57.2957795F;
    };
    // Recolour only this document. The siding ribs below follow each surviving
    // wall interval, so neither the loading bay nor any window is overlaid.
    const auto walls=doc.objects;
    for(auto& o:doc.objects) {
        if(o.name=="Wall aperture pier" || o.name=="Wall aperture band")o.face_materials.fill(siding);
        if(o.name=="Office slab perimeter fascia")o.face_materials.fill(rib);
        if(o.name=="Office flat metal roof" || o.name=="Supported entrance metal canopy")o.face_materials.fill(metal);
        if(o.name=="Separate pedestrian painted approach")o.face_materials.fill(yellow);
        if(o.name=="Workshop Japanese company nameplate") {
            o.position={-.9F,4.015F,2.20F};o.dimensions={4.05F,.53F,.075F};o.face_materials.fill(2);o.face_materials[0]=sign;
        }
    }
    box("Workshop rooftop trade sign framed back",{.65F,7.03F,1.75F},{6.10F,.82F,.13F},2).face_materials[0]=sign;
    for(float x:{-2.30F,3.60F}) {
        box("Workshop roof sign anchored upright",{x,6.79F,1.72F},{.07F,.45F,.07F},5);
        beam("Workshop roof sign rear wind brace",{x,6.59F,.83F},{x,7.28F,1.69F},.055F,5);
    }
    box("Workshop reception sign above personnel canopy",{3.20F,3.15F,2.18F},{1.65F,.57F,.07F},2).face_materials[0]=sign;
    // Roof is the original shallow flat silhouette; seams and perimeter metal
    // provide the reference's scale without inventing a taller pitched roof.
    if(!far) {
        auto& seams=box("Workshop roof standing folded seams [face +Y]",{-4.56F,6.594F,-2.175F},{.018F,.028F,8.55F},bright);
        seams.array_count[0]=39;seams.array_spacing[0]=.24F;
        for(const auto& wall:walls)if(wall.name=="Wall aperture pier" || wall.name=="Wall aperture band") {
            // Fine geometry is authored on the two observed elevations only;
            // the unobserved rear/right use the same paint colour without ribs.
            if(wall.rotation_degrees[1]!=0.F && wall.rotation_degrees[1]!=270.F)continue;
            const float width=wall.dimensions[0],height=wall.dimensions[1];
            const int count=static_cast<int>((width-.08F)/.34F);
            if(count<1)continue;
            const float angle=wall.rotation_degrees[1]*.01745329252F;
                const float local=-width/2+.17F;
                auto& seam=box("Workshop aperture-clipped siding fold [face +Z]",
                    {wall.position[0]+local*std::cos(angle)+.095F*std::sin(angle),wall.position[1],
                     wall.position[2]-local*std::sin(angle)+.095F*std::cos(angle)},
                    {.010F,std::max(.015F,height-.025F),.012F},rib);
                seam.rotation_degrees[1]=wall.rotation_degrees[1];
                // Keep the exact outward face and its relief offset; the
                // hidden sides of each narrow applied rib need no city mesh.
                commercial_reference_geometry::shallow_panel(seam);
                // Arrays step in world axes after object rotation. Retain one
                // authored object per clipped wall interval, not per rib.
                const unsigned axis=wall.rotation_degrees[1]==0.F?0U:2U;
                seam.array_count[axis]=static_cast<unsigned>(count);
                seam.array_spacing[axis]=.34F;
        }
    }
    for(float x:{-4.65F,4.65F}) {
        box("Workshop corner galvanized cover strip",{x,3.27F,2.04F},{.12F,6.33F,.12F},2);
        box("Workshop front rainwater downpipe",{x,3.27F,2.18F},{.075F,6.31F,.075F},2);
        box("Workshop downpipe drain shoe",{x,.16F,2.22F},{.14F,.12F,.22F},5);
        if(!far)for(float y:{.75F,3.4F,6.1F})box("Workshop downpipe fixing clip",{x,y,2.18F},{.12F,.045F,.12F},5);
    }
    box("Workshop front continuous rain gutter",{0,6.48F,2.22F},{9.68F,.15F,.15F},2);
    box("Workshop observed left eave continuous gutter",{-4.80F,6.48F,-2.175F},{.15F,.15F,8.82F},2);
    box("Workshop observed left rear rainwater downpipe",{-4.76F,3.27F,-6.34F},{.075F,6.31F,.075F},2);
    box("Workshop left rear downpipe drain shoe",{-4.79F,.16F,-6.34F},{.20F,.12F,.14F},5);
    beam("Workshop left rear eave pipe elbow",{-4.80F,6.47F,-6.34F},{-4.76F,6.21F,-6.34F},.085F,2);
    beam("Workshop left front gutter pipe elbow",{-4.80F,6.47F,2.18F},{-4.65F,6.21F,2.18F},.085F,2);
    box("Workshop left floor joint cover",{-4.62F,3.63F,-2.175F},{.08F,.065F,8.38F},rib);
    box("Workshop right floor joint cover",{4.62F,3.63F,-2.175F},{.08F,.065F,8.38F},rib);
    for(float z:{2.105F,-6.455F})box("Workshop storey joint flashing",{0,3.63F,z},{9.25F,.065F,.065F},rib);
    // Both canopies keep the original bracket locations and clear opening.
    if(!far)for(float x:{-.9F,3.2F}) {
        const bool bay=x<0;const float width=bay?3.90F:1.60F,y=bay?3.82F:2.65F,depth=bay?.80F:.75F;
        box("Workshop canopy folded front drip",{x,y-.065F,2.1F+depth},{width,.13F,.055F},bright);
        auto& ribs=box("Workshop canopy standing seams [face +Y]",{x-width/2+.10F,y+.079F,2.1F+depth/2},{.022F,.027F,depth-.03F},bright);
        ribs.array_count[0]=bay?17:7;ribs.array_spacing[0]=(width-.20F)/float(ribs.array_count[0]-1);
    }
    if(far)return; // small utilities, ribs and wear vanish in distant/low detail.
    for(float y:{.75F,3.4F,6.1F})box("Workshop left rear downpipe fixing clip",{-4.76F,y,-6.34F},{.12F,.045F,.12F},5);
    // Keep the source condenser in place; the adopted close-up confirms the
    // grille construction, rather than a new service unit or altered plan.
    auto& grille=box("Workshop existing condenser horizontal grille slat [face +Z]",{-5.20F,.36F,1.528F},{.62F,.018F,.015F},2);
    grille.array_count[1]=9;grille.array_spacing[1]=.06F;
    auto& grille_stiles=box("Workshop existing condenser vertical grille wire [face +Z]",{-5.49F,.60F,1.538F},{.012F,.50F,.012F},2);
    grille_stiles.array_count[0]=11;grille_stiles.array_spacing[0]=.058F;
    // Left flank services are observed in the reference. All lie inside the
    // original 12 x 16 m site and outside the interior/bay/personnel clearances.
    box("Workshop side exhaust hood wall throat",{-4.69F,4.88F,-2.1F},{.18F,.48F,.62F},2);
    auto& hood=box("Workshop side exhaust sloped weather hood",{-4.88F,4.94F,-2.1F},{.49F,.45F,.67F},5);hood.rotation_degrees[2]=-18;
    box("Workshop side exhaust downward mouth",{-4.90F,4.69F,-2.1F},{.40F,.035F,.55F},rubber);
    for(float z:{-4.75F,-4.12F}) {
        cylinder("Workshop secured service gas cylinder",{-5.22F,.85F,z},{.43F,1.40F,.43F},6);
        cylinder("Workshop gas bottle shoulder",{-5.22F,1.56F,z},{.29F,.12F,.29F},2);
        box("Workshop gas bottle valve",{-5.22F,1.69F,z},{.08F,.17F,.08F},5);
        box("Workshop gas bottle retaining strap",{-5.22F,1.03F,z+.22F},{.48F,.045F,.035F},5);
        beam("Workshop gas bottle wall restraint",{-5.22F,1.03F,z},{-4.65F,1.03F,z},.035F,5);
    }
    box("Workshop side electrical meter box",{-4.76F,1.95F,-2.95F},{.25F,.43F,.31F},2);
    box("Workshop side meter inspection window",{-4.892F,2.00F,-2.95F},{.015F,.16F,.20F},3);
    box("Workshop side connected horizontal conduit",{-4.73F,2.65F,-3.15F},{.055F,.055F,2.65F},5);
    box("Workshop side conduit riser",{-4.73F,2.18F,-1.825F},{.055F,.94F,.055F},5);
    cylinder("Workshop side fire extinguisher",{-5.03F,.50F,-3.10F},{.22F,.72F,.22F},red);
    box("Workshop extinguisher valve handle",{-5.03F,.90F,-3.10F},{.20F,.07F,.06F},5);
    box("Workshop exterior red service tool chest",{1.52F,.34F,2.42F},{.72F,.45F,.43F},red);
    box("Workshop tool chest lid and handle",{1.52F,.58F,2.42F},{.76F,.045F,.46F},5);
    for(float x:{1.26F,1.78F})box("Workshop tool chest latch",{x,.43F,2.644F},{.055F,.11F,.025F},2);
    // Twelve box segments give tyres a real open centre without an imported
    // mesh or opaque cylinder cap. Two rings sit beside the left bay jamb.
    for(float y:{.235F,.465F})for(int i=0;i<12;++i) {
        const float angle=i*6.283185307F/12.F;
        auto& tread=box("Workshop stacked open-centre tyre tread",{-3.50F+.29F*std::cos(angle),y,2.56F+.29F*std::sin(angle)},
                       {.20F,.22F,.18F},rubber);
        tread.rotation_degrees[1]=-angle*57.2957795F;
    }
    // Restrained thin streaks at existing solid piers, never across glazing.
    for(float x:{-4.24F,-3.56F,1.75F,4.16F}) {
        box("Workshop lower wall rain streak",{x,.67F,2.104F},{.028F,.88F,.008F},grime);
        box("Workshop flashing localized oxidation",{x,3.57F,2.147F},{.31F,.025F,.008F},grime);
    }
    for(float z:{-.2F,-1.7F,-3.2F,-4.7F})box("Workshop side sill runoff stain",{-4.605F,3.27F,z},{.009F,.46F,.035F},grime);
}

void polished_workshop(AssetDocument& doc,bool far=false,bool reference_finish=true) {
    photographic_workshop(doc);
    doc.provenance += "; photographic workshop polish v2; six authored rooms and physical bay furniture";
    constexpr std::array<const char*,3> atlases{"industrial_workshop_rooms_a_v02",
        "industrial_workshop_rooms_b_v02","industrial_workshop_rooms_c_v02"};
    doc.materials[10].texture=atlases[0];doc.materials[11].texture=atlases[0];
    doc.materials[12].texture=atlases[0];
    std::array<std::uint16_t,3> offices{10},workshops{11};
    for(unsigned i=1;i<3;++i) {
        offices[i]=static_cast<std::uint16_t>(doc.materials.size());
        auto office=doc.materials[10];office.texture=atlases[i];
        office.name+=i==1?" / drafting":" / meeting";doc.materials.push_back(office);
        workshops[i]=static_cast<std::uint16_t>(doc.materials.size());
        auto workshop=doc.materials[11];workshop.texture=atlases[i];
        workshop.name+=i==1?" / assembly":" / parts store";doc.materials.push_back(workshop);
    }
    const auto material=[&](const char* name,std::array<float,4> color,const char* texture="",float emission=0) {
        const auto index=static_cast<std::uint16_t>(doc.materials.size());
        doc.materials.push_back({name,texture,.03F,.78F,emission,color,1});return index;
    };
    const auto lower=material("Protected lower workshop wall",{.66F,.70F,.68F,1},"wall_sprayed_mortar_japan_02");
    doc.materials[lower].texture_scale_m=2.4F;
    const auto walk=material("Protected green pedestrian approach",{.32F,.47F,.40F,1});
    const auto edge=material("Protected pedestrian edge paint",{.83F,.84F,.77F,1});
    const auto cabinet=material("Protected red tool cabinet",{.42F,.15F,.12F,1});
    const auto lamp=material("Metropolitan continuous emission: workshop ceiling LED",{.91F,.93F,.89F,1},"",.52F);
    const auto sign=material("Protected workshop company sign",{1,1,1,1},"sign_industry_workshop",.025F);
    unsigned upper=0,ground_window=0;
    for(auto& object:doc.objects) {
        if(object.name=="Recessed factory glazing") {
            const auto room=object.position[1]>4.F?offices[(upper++)%3U]:workshops[(ground_window++)%3U];
            object.face_materials.fill(room);
        }
        if((object.name=="Wall aperture pier" || object.name=="Wall aperture band") && object.position[1]<3.5F)
            object.face_materials.fill(lower);
        if(object.name=="Separate pedestrian painted approach")object.face_materials.fill(walk);
    }
    const auto box=[&](const char* name,P position,P dimensions,std::uint16_t mat)->AssetObject& {
        AssetObject object;object.id=static_cast<std::uint32_t>(doc.objects.size()+1);
        object.name=name;object.position=position;object.dimensions=dimensions;
        object.face_materials.fill(mat);doc.objects.push_back(object);return doc.objects.back();
    };
    for(float x:{2.60F,3.80F})box("Pedestrian approach white edge",{x,.096F,4.F},{.045F,.012F,7.84F},edge);
    box("Workshop side workbench supported top",{-3.95F,.99F,-.60F},{.90F,.12F,2.80F},6);
    for(float x:{-4.30F,-3.60F})for(float z:{-1.90F,.70F})
        box("Workbench anchored steel leg",{x,.52F,z},{.075F,.84F,.075F},5);
    box("Workbench red tool drawer cabinet",{-3.95F,.525F,-.8F},{.75F,.85F,.85F},cabinet);
    for(float y:{.29F,.48F,.67F,.86F}) {
        box("Tool cabinet drawer joint",{-3.566F,y,-.8F},{.018F,.018F,.75F},5);
        box("Tool cabinet steel drawer handle",{-3.545F,y+.065F,-.8F},{.04F,.035F,.25F},2);
    }
    box("Workbench vise base",{-3.90F,1.10F,.25F},{.25F,.10F,.30F},5);
    box("Workbench vise jaws",{-3.90F,1.19F,.25F},{.28F,.08F,.12F},5);
    box("Wall supported workshop tool board",{-4.37F,1.55F,-1.7F},{.04F,.75F,1.10F},6);
    for(float z:{-2.02F,-1.70F,-1.38F})box("Tool board hanging steel tool",{-4.33F,1.54F,z},{.035F,.34F,.045F},5);
    for(float x:{-1.4F,1.4F})box("Workshop ceiling mounted LED strip",{x,3.39F,-.9F},{.08F,.09F,1.7F},lamp);
    box("Loading bay lintel mounted light",{-.9F,3.23F,2.05F},{1.4F,.04F,.08F},lamp);
    auto& plate=box("Workshop Japanese company nameplate",{2.8F,4.F,2.15F},{1.8F,.45F,.045F},2);
    plate.face_materials[0]=sign;
    // Flush drainage lies below the wheel/foot clearance plane.
    box("Loading threshold recessed channel drain",{-.9F,.098F,2.30F},{3.35F,.012F,.18F},5);
    for(unsigned i=0;i<13;++i)box("Threshold drain steel grating bar",
        {-2.45F+.258F*i,.108F,2.30F},{.035F,.010F,.17F},2);
    if(reference_finish)japanese_workshop_finish(doc,far);
}
}
namespace {
void polished_industrial(AssetDocument& doc,std::size_t slot) {
    const auto rooms=industrial_interiors::add_materials(doc,slot);
    constexpr std::uint16_t trim=2,steel=5,enamel=6,timber=7;
    const auto material=[&](const char* name,std::array<float,4> color,const char* texture="") {
        const auto index=static_cast<std::uint16_t>(doc.materials.size());
        doc.materials.push_back({name,texture,.03F,.78F,0,color,1});return index;
    };
    const auto walk=material("Protected industrial green pedestrian paint",{.30F,.44F,.37F,1});
    const auto white=material("Protected industrial pedestrian edge paint",{.82F,.84F,.77F,1});
    const auto cabinet=material("Protected industrial blue tool storage",{.21F,.34F,.40F,1});
    const auto sign=material("Protected industrial company nameplate",{1,1,1,1},
        slot==17?"sign_industry_logistics":"sign_industry_workshop");
    for(auto& object:doc.objects) {
        if(object.name=="Recessed factory glazing") {
            // Fabrication's front-right side window overlooks its office. The
            // textile office occupies the right front window beside the entry.
            // Warehouse high windows retain a view of the storage hall.
            const bool office=(slot==16 && object.position[0]>5.F && object.position[2]>-2.F) ||
                (slot==84 && object.position[0]>2.F && object.position[2]>4.F);
            object.face_materials.fill(office?rooms.office:rooms.production);
        }
        if(object.name=="Separate pedestrian painted approach")object.face_materials.fill(walk);
    }
    // Northlights remain daylight glazing: a 12.65m clerestory is not a room
    // aperture. Applying the room atlas there would stretch desks across a roof.
    const auto box=[&](const char* name,P position,P dimensions,std::uint16_t mat)->AssetObject& {
        return industrial_interiors::box(doc,name,position,dimensions,mat);
    };
    const auto bench=[&](const char* name,float x,float z,float width,float depth,std::uint16_t top) {
        box(name,{x,.98F,z},{width,.12F,depth},top);
        for(float dx:{-width/2+.10F,width/2-.10F})for(float dz:{-depth/2+.10F,depth/2-.10F})
            box("Industrial bench floor-supported leg",{x+dx,.51F,z+dz},{.07F,.82F,.07F},steel);
    };
    const float pedestrian=slot==16?4.6F:slot==17?7.1F:6.7F;
    const float depth=doc.growable.footprint_depth;
    for(float x:{pedestrian-.59F,pedestrian+.59F})
        box("Industrial pedestrian approach white edge",{x,.096F,depth*.25F},{.04F,.012F,depth*.5F-.16F},white);
    if(slot==16) {
        // Inbound van sweep ends at z=-3.0. The photographed machining area
        // starts another 2.7m behind it; all new furniture stays left of x=-2.2.
        industrial_interiors::rear(doc,{-.9F,1.98F,-5.70F},{4.2F,3.70F,.025F},rooms);
        bench("Fabrication machinist bench top",-2.75F,-.45F,.70F,2.50F,enamel);
        box("Fabrication supported blue drawer cabinet",{-2.75F,.51F,-.8F},{.58F,.82F,.80F},cabinet);
        for(float y:{.30F,.52F,.74F})
            box("Fabrication cabinet steel handle",{-2.44F,y,-.8F},{.035F,.035F,.30F},trim);
        box("Fabrication bench vise mounting foot",{-2.75F,1.09F,.25F},{.32F,.10F,.28F},steel);
        box("Fabrication bench vise jaws",{-2.75F,1.19F,.25F},{.30F,.10F,.12F},steel);
        box("Fabrication truss-mounted task light",{-.9F,3.72F,-2.7F},{1.65F,.12F,.12F},rooms.lamp);
        box("Fabrication shutter underside task light",{-.9F,3.33F,2.20F},{1.50F,.08F,.10F},rooms.lamp);
        auto& nameplate=box("Fabrication Japanese company plate",{3.05F,2.94F,2.37F},{1.45F,.48F,.045F},trim);
        nameplate.face_materials[0]=sign;
    }else if(slot==17) {
        // The real pallet rack remains in front of this rear plane and supplies
        // useful occlusion/parallax. The delivery sweep stops at z=-3.5.
        industrial_interiors::rear(doc,{-4.3F,2.55F,-9.28F},{4.80F,4.70F,.025F},rooms);
        // A separate reception view sits behind the personnel route's z=2.4
        // endpoint. No office photo is pasted onto the high warehouse windows.
        auto& reception=industrial_interiors::rear(doc,{7.1F,1.22F,1.20F},{2.0F,2.20F,.025F},rooms);
        reception.name+=" / warehouse reception";reception.face_materials.fill(rooms.office);
        for(float x:{-7.75F,-6.85F})for(float z:{-.80F,1.40F})
            box("Warehouse side rack floor-supported upright",{x,1.45F,z},{.09F,2.70F,.09F},steel);
        for(float y:{.34F,1.42F,2.50F})
            box("Warehouse side rack supported shelf",{-7.30F,y,.30F},{1.0F,.10F,2.30F},cabinet);
        box("Warehouse side rack lower freight carton",{-7.30F,.83F,.72F},{.76F,.88F,.80F},timber);
        box("Warehouse side rack upper freight carton",{-7.30F,1.87F,-.15F},{.74F,.80F,1.1F},enamel);
        bench("Warehouse packing bench supported top",-1.85F,.55F,1.0F,1.70F,timber);
        box("Warehouse packing bench parcel",{-1.85F,1.30F,.30F},{.64F,.52F,.65F},enamel);
        box("Warehouse truss-mounted loading light",{-4.3F,5.62F,-3.05F},{2.10F,.12F,.14F},rooms.lamp);
        box("Warehouse shutter underside task light",{-4.3F,4.58F,3.35F},{1.80F,.08F,.10F},rooms.lamp);
        auto& nameplate=box("Warehouse Japanese company plate",{6.05F,3.28F,3.52F},{2.25F,.60F,.045F},trim);
        nameplate.face_materials[0]=sign;
    }else if(slot==84) {
        // Textile van sweep ends at z=-2.5. Preserve the looms and timber
        // columns in front of a shallow rear-wall photographic room extension.
        industrial_interiors::rear(doc,{-5.5F,1.72F,-8.18F},{3.05F,3.13F,.025F},rooms);
        bench("Textile cutting table supported timber top",-2.65F,1.60F,2.0F,1.35F,timber);
        box("Textile cutting table folded cloth",{-2.65F,1.0625F,1.60F},{1.80F,.045F,1.16F},enamel);
        for(float z:{1.28F,1.88F}) {
            auto& roll=box("Textile cutting table horizontal cloth roll",{-2.65F,1.22F,z},{.27F,1.50F,.27F},enamel);
            roll.kind=AssetObjectKind::Cylinder;roll.segments=10;roll.rotation_degrees[2]=90;
        }
        box("Textile beam-mounted cutting light",{-2.65F,3.27F,3.90F},{1.65F,.12F,.12F},rooms.lamp);
        box("Textile beam-mounted loading light",{-5.5F,3.27F,-2.10F},{1.50F,.12F,.12F},rooms.lamp);
        box("Textile shutter underside task light",{-5.5F,2.73F,4.15F},{1.20F,.08F,.10F},rooms.lamp);
        auto& nameplate=box("Textile Japanese company plate",{3.0F,3.07F,4.32F},{1.80F,.38F,.045F},trim);
        nameplate.face_materials[0]=sign;
    }
}
}
AssetDocument previous_document(std::size_t slot){return make(slot,false);}
AssetDocument revision2_workshop_document(){return make(15,false);}
AssetDocument revision3_workshop_document(){auto result=make(15,false);photographic_workshop(result);return result;}
AssetDocument document(std::size_t slot){auto result=make(slot,false);if(slot==15)polished_workshop(result);else polished_industrial(result,slot);return result;}
AssetDocument distant_document(const AssetDocument& source){
    const int slot=index(source);if(slot<0)return source;
    auto result=make(static_cast<std::size_t>(slot),true);
    if(slot==15 && source.provenance.find("photographic workshop polish v2")!=std::string::npos)
        polished_workshop(result,true,source.provenance.find("Japanese repair workshop reference 0015 v1")!=std::string::npos);
    else if(slot==15 && source.provenance.find("photographic room proof v1")!=std::string::npos)
        photographic_workshop(result);
    else if(slot!=15 && industrial_interiors::active(source))
        polished_industrial(result,static_cast<std::size_t>(slot));
    result.materials=source.materials;result.id=source.id;result.revision=source.revision;
    result.name=source.name;result.provenance=source.provenance;result.growable=source.growable;
    result.transform=source.transform;result.appearances.clear();return result;
}
}
