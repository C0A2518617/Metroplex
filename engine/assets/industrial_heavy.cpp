#include "engine/assets/industrial_heavy.h"
#include "engine/assets/industrial_interiors.h"
#include <algorithm>
#include <optional>
#include <stdexcept>

namespace metroplex::assets::industrial_heavy {
namespace {
using P=std::array<float,3>;
constexpr float ground=.14F;
// All coordinates are metres, lot centre is (0,0), road is +Z.
// Aperture type 0 is glass, 1 an open pedestrian doorway, 2 an open truck bay.
struct Hole{float x,w,b,t;int type=0;};
struct Builder {
    AssetDocument doc;bool far;
    std::uint16_t wall,roof,concrete,steel,glass,door,equipment,paving,mark,earth,leaf;
    Builder(std::size_t slot,bool distant):far(distant){
        const auto it=std::find(indices.begin(),indices.end(),slot);
        if(it==indices.end())throw std::out_of_range("industrial heavy slot");
        const auto i=static_cast<std::size_t>(it-indices.begin());
        constexpr std::array names{"Metro Foundry","Automated Plant","Urban Printing Works","Coatings Chemical Works","Metal Recovery Works"};
        doc.id=id(slot);doc.name=names[i];
        doc.provenance="Metroplex industrial heavy v2; "+doc.name+"; original complete-site geometry; Japanese industrial typology; assumed site plans and metre dimensions; reference observations documented in docs/industrial-heavy-2026-10-09.md";
        doc.growable={true,GrowableBuildingUse::Industrial,slot==88?GrowableBuildingDensity::Medium:GrowableBuildingDensity::High,
            static_cast<std::uint8_t>(slot==88?2:3),float(footprints[i][0]),float(footprints[i][1]),float(footprints[i][0]),1,1,"japan"};
        wall=mat("Industrial exterior cladding",{.77F,.78F,.74F,1},"wall_corrugated_metal_galvanized_01",3);
        roof=mat("Folded metal process hall roof",{.50F,.55F,.56F,1},"roof_metal_folded_factory_01",3);
        concrete=mat("Concrete plinth and equipment foundations",{.57F,.59F,.56F,1},"concrete001",3);
        steel=mat("Protected structural steel and sash",{.28F,.33F,.34F,1});
        glass=mat("Protected industrial glazing",{.20F,.31F,.34F,1});doc.materials[glass].roughness=.22F;doc.materials[glass].reflectivity=.24F;
        door=mat("Factory door enamel",{.29F,.45F,.48F,1});
        equipment=mat("Protected process equipment galvanised steel",{.67F,.72F,.73F,1});doc.materials[equipment].reflectivity=.24F;
        paving=mat("Concrete service yard",{.47F,.49F,.48F,1},"concrete001",4);
        mark=mat("Protected safety yellow and road marks",{.90F,.70F,.18F,1});
        earth=mat("Site planted soil",{.34F,.31F,.24F,1},"ground_weedy_soil_01",2);
        leaf=mat("Protected site planting",{.29F,.40F,.24F,1});
        if(slot==20){doc.materials[wall].base_color={.62F,.65F,.62F,1};doc.materials[roof].base_color={.34F,.40F,.40F,1};}
        if(slot==21){doc.materials[wall].base_color={.92F,.93F,.89F,1};doc.materials[door].base_color={.85F,.35F,.12F,1};}
        if(slot==88){doc.materials[wall].base_color={.68F,.65F,.57F,1};doc.materials[door].base_color={.26F,.38F,.44F,1};}
        if(slot==89){doc.materials[wall].base_color={.89F,.91F,.86F,1};doc.materials[door].base_color={.37F,.56F,.62F,1};}
        if(slot==90){doc.materials[wall].base_color={.57F,.67F,.65F,1};doc.materials[roof].base_color={.36F,.47F,.48F,1};}
        if(slot==21 || slot==89)doc.materials[wall].texture="japan_house_refine_siding_warmwhite_v01";
        if(slot==88)doc.materials[wall].texture="wall_precast_concrete_cool_03";
    }
    std::uint16_t mat(const char* name,std::array<float,4> color,const char* texture="",float scale=1){
        const auto n=static_cast<std::uint16_t>(doc.materials.size());
        doc.materials.push_back({name,texture,.025F,.83F,0,color,scale});return n;
    }
    AssetObject& box(std::string name,P pos,P size,std::uint16_t m){
        AssetObject o;o.id=static_cast<std::uint32_t>(doc.objects.size()+1);o.name=std::move(name);o.position=pos;o.dimensions=size;o.face_materials.fill(m);
        doc.objects.push_back(std::move(o));return doc.objects.back();
    }
    void cylinder(const char* name,P pos,P size,std::uint16_t m){auto& o=box(name,pos,size,m);o.kind=AssetObjectKind::Cylinder;o.segments=far?8:16;}
    void move(std::size_t start,float x,float z,int q=0){
        for(std::size_t i=start;i<doc.objects.size();++i){auto& o=doc.objects[i];
            for(int n=0;n<q;++n){const float px=o.position[0];o.position[0]=o.position[2];o.position[2]=-px;
                const float sx=o.array_spacing[0];o.array_spacing[0]=o.array_spacing[2];o.array_spacing[2]=-sx;
                std::swap(o.array_count[0],o.array_count[2]);o.rotation_degrees[1]+=90;}
            o.position[0]+=x;o.position[2]+=z;}
    }
    void site(){
        const float w=doc.growable.footprint_width,d=doc.growable.footprint_depth;
        box("Complete industrial site pavement",{0,ground*.5F,0},{w-.12F,ground,d-.12F},paving);
        box("Rear site boundary curb",{0,.28F,-d*.5F+.15F},{w-.30F,.28F,.16F},concrete);
        for(float x:{-w*.5F+.15F,w*.5F-.15F})box("Side boundary curb",{x,.28F,-.75F},{.16F,.28F,d-1.8F},concrete);
    }
    // Horizontal strips and sorted apertures avoid a solid core behind glass.
    void facade(float width,float height,float z,std::vector<Hole> holes){
        std::sort(holes.begin(),holes.end(),[](const auto&a,const auto&b){return a.x<b.x;});
        std::vector<float> levels{ground,ground+height};
        for(const auto& h:holes){levels.push_back(ground+h.b);levels.push_back(ground+h.t);}
        std::sort(levels.begin(),levels.end());levels.erase(std::unique(levels.begin(),levels.end()),levels.end());
        for(std::size_t n=1;n<levels.size();++n){const float lo=levels[n-1],hi=levels[n],mid=(lo+hi)*.5F;float start=-width*.5F;
            for(const auto& h:holes)if(mid>ground+h.b && mid<ground+h.t){const float edge=h.x-h.w*.5F;
                if(edge>start+.001F)box("Split industrial wall pier",{(start+edge)*.5F,mid,z},{edge-start,hi-lo,.20F},wall);
                start=h.x+h.w*.5F;}
            if(start<width*.5F-.001F)box("Split industrial wall band",{(start+width*.5F)*.5F,mid,z},{width*.5F-start,hi-lo,.20F},wall);
        }
        for(const auto& h:holes){const float cy=ground+(h.b+h.t)*.5F,hh=h.t-h.b;
            if(h.type==0)box("Recessed industrial glazing",{h.x,cy,z-.015F},{h.w-.10F,hh-.10F,.045F},glass);
            // Four separate members surround the opening even in Far.
            auto& jamb=box("Opening jamb pair",{h.x-h.w*.5F+.045F,cy,z+.04F},{.09F,hh,.24F},steel);jamb.array_count[0]=2;jamb.array_spacing[0]=h.w-.09F;
            for(float y:{ground+h.b+.025F,ground+h.t-.045F})box("Opening sill or head",{h.x,y,z+.04F},{h.w-.18F,y<ground+.1F?.035F:.09F,.24F},steel);
            if(h.type==2){
                box("Raised roller door hood",{h.x,ground+h.t+.25F,z+.20F},{h.w+.28F,.45F,.50F},door);
                if(!far){auto& bumper=box("Loading jamb safety guard",{h.x-h.w*.5F-.26F,ground+.55F,z+.38F},{.15F,1.1F,.20F},mark);bumper.array_count[0]=2;bumper.array_spacing[0]=h.w+.52F;}
            }else if(h.type==1){
                // Door leaf parked flat against inside return, clear width >1m.
                box("Pedestrian door open against return",{h.x-h.w*.5F+.09F,ground+1.02F,z-.48F},{.055F,2.04F,.88F},door);
            }else if(!far){auto& mull=box("Fine window mullions",{h.x-h.w*.25F,cy,z+.06F},{.035F,hh-.13F,.08F},steel);mull.array_count[0]=3;mull.array_spacing[0]=h.w*.25F;}
        }
    }
    void hall(float x,float z,float w,float d,float h,std::vector<Hole> holes,bool gabled=false,float rise=1.2F,bool rear_entry=false){
        const auto start=doc.objects.size();
        box("Industrial continuous ground floor",{0,.12F,0},{w,.04F,d},concrete);
        facade(w,h,d*.5F,std::move(holes));
        for(int q:{1,2,3}){const auto side=doc.objects.size();
            const float sw=q==2?w:d-.2F;
            std::vector<Hole> windows;
            if(q==2 && rear_entry)windows.push_back({0,1.3F,0,2.2F,1});
            if(h>5.5F)for(int i=0;i<3;++i)windows.push_back({sw*(float(i)-1)*.28F,std::min(2.5F,sw*.18F),h-2.0F,h-.9F});
            facade(sw,h,0,windows);move(side,q==1?w*.5F-.1F:q==3?-w*.5F+.1F:0,q==2?-d*.5F:0,q);
        }
        // Portal columns are at the two side walls; nothing spans a truck bay below eaves.
        for(float sx:{-w*.5F+.25F,w*.5F-.25F}){
            auto& col=box("Portal steel side columns",{sx,ground+h*.5F,-d*.5F+.35F},{.22F,h,.22F},steel);col.array_count[2]=4;col.array_spacing[2]=(d-.7F)/3;
            box("Supported longitudinal eaves girder",{sx,ground+h-.22F,0},{.24F,.32F,d-.3F},steel);
        }
        auto& beams=box("Portal roof transverse beam",{0,ground+h-.30F,-d*.5F+.35F},{w-.5F,.24F,.18F},steel);beams.array_count[2]=4;beams.array_spacing[2]=(d-.7F)/3;
        if(gabled){
            const float half=w*.5F+.25F,slope=std::atan2(rise,half)*57.2957795F;
            for(float sign:{-1.F,1.F}){auto& r=box("Pitched metal roof plane",{sign*half*.5F,ground+h+rise*.5F,0},{std::hypot(half,rise)+.04F,.16F,d+.5F},roof);r.rotation_degrees[2]=-sign*slope;}
            box("Continuous raised ridge cap",{0,ground+h+rise+.06F,0},{.22F,.14F,d+.55F},roof);
            // Thin stepped gable infill beneath the slope, hidden by roof edges.
            const unsigned count=far?6:12;
            for(unsigned i=0;i<count;++i){const float xx=-w*.5F+w*(float(i)+.5F)/float(count),hh=rise*(1-std::abs(xx)/(w*.5F));
                for(float zz:{-d*.5F,d*.5F})box("Gable wall infill",{xx,ground+h+hh*.5F,zz},{w/float(count)+.002F,hh,.18F},wall);}
        }else box("Supported folded metal hall roof",{0,ground+h+.10F,0},{w+.40F,.20F,d+.40F},roof);
        for(float sx:{-w*.5F-.08F,w*.5F+.08F}){
            box("Continuous eaves gutter",{sx,ground+h-.04F,0},{.17F,.16F,d+.25F},steel);
            if(!far){box("Rainwater downpipe to yard",{sx,ground+h*.5F,-d*.5F+.35F},{.09F,h,.09F},equipment);box("Downpipe ground drain",{sx,ground+.025F,-d*.5F+.35F},{.32F,.035F,.32F},steel);}
        }
        move(start,x,z);
    }
    void entry(float x,float front,float road,float canopy=2.4F){
        box("Separate pedestrian approach",{x,ground+.008F,(road+front)*.5F},{1.55F,.016F,road-front},concrete);
        box("Supported employee entrance canopy",{x,ground+2.65F,front+.6F},{canopy,.15F,1.55F},roof);
        for(float xx:{x-canopy*.5F+.1F,x+canopy*.5F-.1F})box("Entrance canopy side support",{xx,ground+1.30F,front+1.12F},{.10F,2.60F,.10F},steel);
        if(!far)box("Employee entrance light",{x+.8F,ground+2.22F,front+.16F},{.24F,.12F,.12F},equipment);
    }
    void route(float x,float front,float road){
        if(!far)for(float sx:{x-2.F,x+2.F})box("Truck apron edge marking",{sx,ground+.008F,(road+front)*.5F},{.075F,.012F,road-front},mark);
    }
    void office(float x,float z,float w,float d,unsigned floors,bool rear_entry=false){
        const auto start=doc.objects.size();const float h=3.1F*float(floors);
        std::vector<Hole> holes{{0,1.3F,0,2.2F,1}};
        if(w>5.5F){holes.push_back({-w*.32F,1.3F,.9F,2.2F});holes.push_back({w*.32F,1.3F,.9F,2.2F});}
        for(unsigned n=1;n<floors;++n)for(float xx:{-w*.25F,w*.25F})holes.push_back({xx,1.6F,float(n)*3.1F+.8F,float(n)*3.1F+2.2F});
        hall(0,0,w,d,h,holes,false,1.2F,rear_entry);
        for(unsigned n=1;n<floors;++n)box("Office upper floor slab",{0,ground+float(n)*3.1F-.07F,0},{w-.4F,.14F,d-.4F},concrete);
        box("Office roof parapet front",{0,ground+h+.36F,d*.5F},{w+.2F,.34F,.18F},wall);
        box("Office roof parapet rear",{0,ground+h+.36F,-d*.5F},{w+.2F,.34F,.18F},wall);
        for(float sx:{-w*.5F,w*.5F})box("Office roof parapet return",{sx,ground+h+.36F,0},{.18F,.34F,d},wall);
        move(start,x,z);
    }
    void monitor(float x,float z,float base,float w,float d){
        // Monitor sits directly on hall roof; long sides are actual glazed openings.
        box("Roof monitor end front",{x,base+.50F,z+d*.5F},{w,1,.15F},wall);
        box("Roof monitor end rear",{x,base+.50F,z-d*.5F},{w,1,.15F},wall);
        for(float sx:{x-w*.5F,x+w*.5F}){
            box("Roof monitor clerestory glazing",{sx,base+.50F,z},{.08F,.76F,d-.18F},glass);
            for(float y:{base+.08F,base+.94F})box("Roof monitor glazing horizontal frame",{sx,y,z},{.16F,.12F,d},steel);
            auto& post=box("Roof monitor vertical frame",{sx,base+.5F,z-d*.5F},{.13F,1,.13F},steel);post.array_count[2]=4;post.array_spacing[2]=d/3;
        }
        box("Roof monitor rain cap",{x,base+1.09F,z},{w+.35F,.18F,d+.3F},roof);
    }
    void hvac(float x,float z,float roof_y,float w=2.2F){
        for(float sx:{x-w*.34F,x+w*.34F})box("Roof equipment supported sleepers",{sx,roof_y+.13F,z},{.18F,.26F,1.3F},concrete);
        box("Roof mechanical air handling unit",{x,roof_y+.65F,z},{w,.8F,1.2F},equipment);
        box("HVAC connected roof duct",{x,roof_y+.35F,z+.85F},{.65F,.70F,.5F},steel);
        if(!far)for(float sx:{x-w*.23F,x+w*.23F})cylinder("HVAC top fan housing",{sx,roof_y+1.10F,z},{.60F,.10F,.60F},steel);
    }
    void planter(float x,float z,float w,float d){
        box("Low planted buffer curb",{x,.25F,z},{w,.22F,d},concrete);
        box("Buffer planter earth",{x,.37F,z},{w-.16F,.06F,d-.16F},earth);
        box("Maintained site hedge",{x,.67F,z},{w-.28F,.60F,d-.28F},leaf);
    }
    void tank(float x,float z,float diameter,float height){
        box("Closed vessel concrete pad",{x,ground+.12F,z},{diameter+.6F,.24F,diameter+.6F},concrete);
        cylinder("Closed process vessel",{x,ground+.24F+height*.5F,z},{diameter,height,diameter},equipment);
        cylinder("Closed process vessel top cap",{x,ground+.24F+height,z},{diameter+.08F,.18F,diameter+.08F},equipment);
        cylinder("Process vessel connected top vent",{x,ground+height+.64F,z},{.18F,.60F,.18F},steel);
        if(!far)for(float y:{ground+.7F,ground+height-.3F})cylinder("Vessel reinforcing band",{x,y,z},{diameter+.04F,.07F,diameter+.04F},steel);
    }
    void bin(float x,float z,float w,float d){
        box("Recovery bin supported base",{x,ground+.10F,z},{w,.20F,d},steel);
        for(float sx:{x-w*.5F,x+w*.5F})box("Open recovery bin side",{sx,ground+.85F,z},{.12F,1.5F,d},door);
        box("Open recovery bin rear",{x,ground+.85F,z-d*.5F},{w,1.5F,.12F},door);
        box("Recovery bin front lip",{x,ground+.45F,z+d*.5F},{w,.70F,.12F},door);
        // Sorted metal bundles remain within the bin, never in a manoeuvring lane.
        auto& bundle=box("Sorted metal recovery bundle",{x-w*.25F,ground+.57F,z},{w*.40F,.65F,d*.66F},equipment);bundle.array_count[0]=2;bundle.array_spacing[0]=w*.5F;
    }
};

AssetDocument make(std::size_t slot,bool far){
    Builder b(slot,far);b.site();
    if(slot==20){
        b.hall(-3,-2.5F,17,20,7.5F,{{-5.8F,1.3F,0,2.2F,1},{0,4.4F,0,4.5F,2},{5.7F,2.5F,4.8F,6.2F}});
        b.monitor(-3,-3,7.84F,4.8F,16);
        b.entry(-8.8F,7.5F,13.9F);b.route(-3,7.5F,13.9F);
        b.hall(9.3F,3.5F,5.8F,6,4.7F,{{0,3.7F,0,3.8F,2}},true,.75F);
        b.tank(9.2F,-8.5F,3.3F,6.6F);
        b.box("Foundry dust filter support pad",{9.2F,.27F,-3.8F},{4.2F,.26F,3.2F},b.concrete);
        for(float sx:{7.7F,10.7F})b.box("Dust filter structural support leg",{sx,1.8F,-3.8F},{.22F,3.1F,.22F},b.steel);
        b.box("Foundry enclosed baghouse filter",{9.2F,4.6F,-3.8F},{3.6F,3.3F,2.8F},b.equipment);
        b.box("Foundry process extraction duct to filter",{6.7F,6.45F,-3.8F},{5.5F,.7F,.7F},b.equipment);
        b.box("Baghouse stack connected riser",{10.1F,7.55F,-3.8F},{.58F,3.1F,.58F},b.steel);
        b.box("Baghouse rain cowl",{10.1F,9.15F,-3.8F},{.92F,.12F,.92F},b.equipment);
        b.box("Sand reclamation enclosed transfer",{9.2F,5.5F,-6.1F},{.65F,.65F,2.5F},b.equipment);
        b.bin(10.1F,11.2F,3.8F,3.5F);b.planter(-11.8F,11.6F,1.2F,4.2F);
    }else if(slot==21){
        b.hall(0,-4,26,17,7.2F,{{-9.3F,1.3F,0,2.2F,1},{3.6F,5.2F,0,4.7F,2},
            {-9,3.1F,5.6F,6.5F},{-3,3.1F,5.6F,6.5F},{3,3.1F,5.6F,6.5F},{9,3.1F,5.6F,6.5F}});
        b.office(-9.3F,8.1F,6,5.4F,1,true);b.entry(-9.3F,10.8F,13.9F);b.route(3.6F,4.5F,13.9F);
        // Door colour occupies parked side panels, preserving the entire 5m opening.
        for(float x:{.62F,6.58F})b.box("Orange parked loading door panel",{x,2.4F,4.7F},{.55F,4.55F,.16F},b.door);
        b.box("Robot hall sheltered employee link roof",{-9.3F,2.95F,5.35F},{2.4F,.14F,1.8F},b.roof);
        for(float x:{-7.F,0.F,7.F})b.hvac(x,-7.2F,7.54F,3.2F);
        b.planter(10.7F,11.6F,4.5F,1.5F);
        b.box("Robot components sheltered rack canopy",{10.5F,3.7F,7.5F},{3.8F,.16F,3.5F},b.roof);
        for(float x:{8.8F,12.2F})for(float z:{6.F,9.F})b.box("Component canopy supported post",{x,1.9F,z},{.14F,3.5F,.14F},b.steel);
        if(!far)b.box("Packed robot components on pallet",{10.5F,.9F,7.5F},{2.4F,1.5F,1.8F},b.equipment);
    }else if(slot==88){
        b.hall(0,-3,15,14,10.5F,{{-5.4F,1.3F,0,2.2F,1},{3,4.2F,0,3.9F,2},
            {-4.5F,3.5F,4.9F,6.3F},{1.5F,3.5F,4.9F,6.3F},{-4.5F,3.5F,8.F,9.4F},{1.5F,3.5F,8.F,9.4F}});
        // Production slabs begin above the loading clearance, giving a tall press floor.
        for(float y:{4.3F,7.4F})b.box("Printing production upper floor",{0,y,-3},{14.6F,.22F,13.6F},b.concrete);
        for(float y:{4.3F,7.4F,10.6F})b.box("Printing facade concrete floor band",{0,y,4.14F},{15.18F,.16F,.18F},b.concrete);
        b.entry(-5.4F,4,10.9F);b.route(3,4,10.9F);
        b.box("Printing goods lift roof overrun",{5.7F,12.F,-7.7F},{3.F,2.55F,3.8F},b.wall);
        b.box("Lift overrun waterproof roof",{5.7F,13.34F,-7.7F},{3.25F,.16F,4.05F},b.roof);
        b.hvac(-4,-6,10.84F,2.6F);b.hvac(-.5F,-6,10.84F,2.6F);
        b.box("Printing ventilation rooftop duct",{-2.25F,11.12F,-3.8F},{6.4F,.56F,.7F},b.equipment);
        b.box("Paper loading canopy above truck",{3,4.5F,4.8F},{5.4F,.18F,2.F},b.roof);
        if(!far){
            b.box("Paper bale temporary storage plinth",{-1.F,.26F,7.5F},{1.6F,.24F,1.8F},b.concrete);
            b.box("Weather protected bundled paper",{-1.F,.9F,7.5F},{1.4F,1.F,1.6F},b.equipment);
        }
        b.planter(-7.7F,8.1F,1.F,3.8F);
    }else if(slot==89){
        b.hall(-5,-3,14,18,12.4F,{{-5.3F,1.3F,0,2.2F,1},{0,4.4F,0,4.4F,2},{-4.5F,2.4F,5.9F,7.1F},{0,2.4F,5.9F,7.1F},{4.5F,2.4F,5.9F,7.1F},
            {-4.5F,2.4F,9.7F,10.9F},{0,2.4F,9.7F,10.9F},{4.5F,2.4F,9.7F,10.9F}});
        for(float y:{4.9F,8.8F})b.box("Chemical process deck supported slab",{-5,y,-3},{13.6F,.24F,17.6F},b.concrete);
        b.office(-10.3F,10.F,6.F,5.F,2,true);b.entry(-10.3F,12.5F,13.9F);b.route(-5,6,13.9F);
        b.box("Chemical separated staff walkway",{-10.3F,ground+.008F,6.75F},{1.55F,.016F,1.5F},b.concrete);
        b.box("Chemical supported staff link canopy",{-10.3F,2.85F,6.75F},{2.4F,.14F,1.7F},b.roof);
        for(float x:{-11.4F,-9.2F})b.box("Chemical staff canopy side support",{x,1.51F,6.8F},{.1F,2.74F,.1F},b.steel);
        b.hall(9.5F,3.5F,7,8,4.5F,{{0,3.8F,0,3.8F,2}},true,.55F);
        b.route(9.5F,7.5F,13.9F);
        // Closed tanks are within a real concrete containment apron, service space between vessels.
        b.box("Chemical contained equipment yard floor",{9.1F,.28F,-7.4F},{8.3F,.28F,8.8F},b.concrete);
        for(float x:{5.0F,13.2F})b.box("Containment bund side",{x,.6F,-7.4F},{.18F,.65F,8.8F},b.concrete);
        for(float z:{-11.8F,-3.F})b.box("Containment bund end",{9.1F,.6F,z},{8.3F,.65F,.18F},b.concrete);
        b.tank(7.1F,-8.7F,2.8F,5.6F);b.tank(11.F,-8.7F,2.8F,5.6F);
        b.box("Closed transfer pipe from manufacturing",{4.6F,3.7F,-5.2F},{5.5F,.25F,.25F},b.equipment);
        b.box("Contained process manifold",{9.1F,3.7F,-5.2F},{4.8F,.25F,.25F},b.equipment);
        for(float x:{7.1F,11.F}){
            b.box("Vessel feed connection",{x,3.7F,-6.4F},{.25F,.25F,2.4F},b.equipment);
            b.box("Pipe manifold independent support",{x,1.95F,-5.2F},{.13F,3.5F,.13F},b.steel);
        }
        b.hvac(-7,-7,12.74F,3.F);b.hvac(-2,-7,12.74F,3.F);
        b.box("Process air scrubber on roof footing",{-5,13.7F,-1},{3.F,1.8F,2.F},b.equipment);
        b.box("Scrubber concrete support curb",{-5,12.87F,-1},{3.2F,.26F,2.2F},b.concrete);
        b.cylinder("Closed scrubber exhaust stack",{-5,15.2F,-1},{.65F,1.4F,.65F},b.equipment);
        b.planter(2.4F,12.7F,2.F,2.5F);
    }else{
        b.hall(-6.4F,-5.F,9.5F,15,6.5F,{{0,5.4F,0,4.9F,2}},true,1.2F);
        b.hall(4.2F,-5.F,9.5F,15,6.F,{{0,5.F,0,4.7F,2},{3.5F,1.3F,0,2.2F,1}},true,1.1F);
        b.office(10.F,8.5F,6.F,6.F,2,true);b.entry(10.F,11.5F,13.9F);b.route(-6.4F,2.5F,13.9F);
        b.box("Recovery staff office exit walkway",{10.F,ground+.008F,4.75F},{1.55F,.016F,1.5F},b.concrete);
        b.box("Recovery staff walkway corner",{8.85F,ground+.009F,4.F},{3.85F,.018F,1.55F},b.concrete);
        b.box("Recovery separate sorting hall approach",{7.7F,ground+.008F,3.25F},{1.55F,.016F,1.5F},b.concrete);
        b.box("Recovery personnel door canopy",{7.7F,2.8F,3.F},{2.1F,.14F,1.4F},b.roof);
        for(float x:{6.7F,8.7F})b.box("Recovery staff canopy side support",{x,1.49F,3.45F},{.1F,2.7F,.1F},b.steel);
        b.box("Flush lorry weighing deck",{-6.4F,.148F,8.2F},{3.4F,.016F,9.F},b.steel);
        if(!far)for(float x:{-8.0F,-4.8F})b.box("Weighbridge edge stripe",{x,.16F,8.2F},{.075F,.014F,9.F},b.mark);
        b.bin(-1.F,10.F,3.5F,4.F);b.bin(3.1F,10.F,3.5F,4.F);
        b.box("Sorting dust filter foundation",{11.5F,.27F,-7.2F},{2.8F,.26F,4.F},b.concrete);
        b.box("Enclosed metal sorting dust filter",{11.5F,2.9F,-7.2F},{2.3F,5.F,3.5F},b.equipment);
        b.box("Sorting hall extraction duct",{10.1F,5.2F,-7.2F},{3.4F,.55F,.55F},b.equipment);
        b.box("Sorting filter stack",{11.5F,6.3F,-7.2F},{.45F,1.8F,.45F},b.steel);
        b.box("Sorting filter rain cap",{11.5F,7.26F,-7.2F},{.8F,.12F,.8F},b.equipment);
        // Long-span crane runway remains above the 4.9m loading portal.
        for(float x:{-10.5F,-2.3F})b.box("Recovery shed crane runway",{x,5.65F,-5.F},{.24F,.3F,13.5F},b.mark);
        b.box("Recovery overhead travelling beam",{-6.4F,5.8F,-8.F},{8.4F,.36F,.4F},b.mark);
        b.planter(-12.F,10.5F,1.3F,4.5F);
    }
    return b.doc;
}
// Kept outside make(): published v2 geometry is reproduced exactly for old saves.
void polish(AssetDocument& d,std::size_t slot,bool far){
    namespace rooms=industrial_interiors;
    const auto m=rooms::add_materials(d,slot);
    for(auto& o:d.objects){
        if(o.name!="Recessed industrial glazing")continue;
        const bool office=(slot==21 && o.position[2]>5.3F) ||
            (slot==89 && o.position[2]>7.3F) || (slot==90 && o.position[2]>5.3F) ||
            (slot==88 && o.position[0]<0 && o.position[1]>7.5F && o.position[2]>3.8F);
        o.face_materials.fill(office?m.office:m.production);
    }
    // The four original protected material slots remain shared with the exterior.
    constexpr std::uint16_t concrete=2,steel=3,equipment=6,mark=8;
    const auto enamel=static_cast<std::uint16_t>(d.materials.size());
    std::array<float,4> machine_color{.25F,.39F,.35F,1};
    if(slot==21)machine_color={.80F,.34F,.14F,1};
    if(slot==88)machine_color={.24F,.34F,.42F,1};
    if(slot==89)machine_color={.65F,.75F,.73F,1};
    if(slot==90)machine_color={.37F,.49F,.40F,1};
    d.materials.push_back({"Protected interior process machine enamel","",.08F,.66F,0,machine_color,1});
    const auto paper=static_cast<std::uint16_t>(d.materials.size());
    d.materials.push_back({"Protected interior pallets and packed stock","",.01F,.9F,0,{.65F,.58F,.43F,1},1});
    const auto box=[&](const char* name,P p,P size,std::uint16_t material)->AssetObject&{
        return rooms::box(d,name,p,size,material);
    };
    const auto rear=[&](float x,float z,float width,float height,std::optional<float> focal_x=std::nullopt){
        // Keep a single room behind the loading aperture. Only the residual
        // side spans repeat; a perspective seam must not bisect the open bay.
        // Touching panels preserve the exact closure bounds and prevent gaps.
        const auto span=[&](float left,float right){
            if(right<=left)return;
            const int count=static_cast<int>(std::ceil((right-left)/6.F));
            const float part=(right-left)/static_cast<float>(count);
            for(int i=0;i<count;++i)
                rooms::rear(d,{left+part*(static_cast<float>(i)+.5F),ground+.02F+height*.5F,z},
                    {part,height,.035F},m);
        };
        if(width<=7.F){
            rooms::rear(d,{x,ground+.02F+height*.5F,z},{width,height,.035F},m);
            return;
        }
        const float left=x-width*.5F,right=x+width*.5F;
        const float focal=std::clamp(focal_x.value_or(x),left+3.F,right-3.F);
        span(left,focal-3.F);
        rooms::rear(d,{focal,ground+.02F+height*.5F,z},{6.F,height,.035F},m);
        span(focal+3.F,right);
    };
    // Each paired stem is symmetric about the gabled hall ridge. Evaluate the
    // sloped roof underside at its actual X, then overlap the roof by 2 cm.
    const auto gable_attachment=[](float eaves,float half,float rise,float light_width){
        const float slope=rise/half;
        return eaves+rise*(1.F-light_width*.35F/half)-.08F*std::sqrt(1.F+slope*slope)+.02F;
    };
    // Fixtures are attached to the existing roof, and stay above each full bay.
    const auto lamp=[&](float x,float z,float roof_y,float light_y,float width){
        auto& stems=box("Interior task lamp suspension pair",{x-width*.35F,(roof_y+light_y)*.5F,z},
            {.045F,roof_y-light_y,.045F},steel);
        stems.array_count[0]=2;stems.array_spacing[0]=width*.7F;
        box("Interior task lamp supported housing",{x,light_y,z},{width,.12F,.30F},steel);
        box("Interior task lamp diffuser",{x,light_y-.071F,z},{width-.12F,.022F,.22F},m.lamp);
    };
    const auto bench=[&](float x,float z,float width,float depth){
        box("Interior fabrication bench working top",{x,1.04F,z},{width,.14F,depth},equipment);
        for(float zz:{z-depth*.36F,z+depth*.36F}){
            auto& legs=box("Interior fabrication bench supported legs",{x-width*.41F,.555F,zz},
                {.12F,.83F,.12F},steel);legs.array_count[0]=2;legs.array_spacing[0]=width*.82F;
        }
        box("Interior bench lower shelf",{x,.40F,z},{width-.20F,.09F,depth-.18F},steel);
    };
    if(slot==20){
        // Main lorry sweep ends at Z=1; photo closure is over 11 m farther back.
        rear(-3,-11.65F,16.3F,6.8F);rear(9.3F,.74F,5.1F,4.05F);
        lamp(-3,5.3F,7.66F,6.25F,3.7F);lamp(9.3F,4.8F,gable_attachment(4.84F,3.15F,.75F,2.8F),4.28F,2.8F);
        bench(1.55F,3.6F,3.1F,1.25F);
        box("Foundry moulding station grounded plinth",{1.25F,.26F,.25F},{3.2F,.24F,2.35F},concrete);
        box("Foundry enclosed mould preparation machine",{1.25F,1.18F,.25F},{2.8F,1.6F,2.F},enamel);
        box("Foundry moulding machine upper ram",{1.25F,2.26F,.25F},{1.7F,.55F,1.35F},equipment);
        if(!far){
            box("Foundry bench closed mould flask",{1.55F,1.38F,3.6F},{1.15F,.54F,.85F},steel);
            box("Foundry machine control cabinet",{3.0F,1.0F,.25F},{.48F,1.72F,.7F},equipment);
        }
    }else if(slot==21){
        rear(0,-11.65F,25.25F,6.45F,3.6F);lamp(3.6F,2.45F,7.36F,5.65F,4.2F);
        bench(-2.0F,.1F,3.4F,2.F);
        box("Robot assembly cell pedestal",{-2.F,.34F,.1F},{1.3F,.40F,1.3F},steel);
        box("Robot assembly cell grounded arm column",{-2.F,1.5F,.1F},{.48F,1.92F,.48F},enamel);
        auto& arm=box("Robot assembly articulated upper arm",{-1.64F,2.52F,.1F},{1.25F,.29F,.32F},enamel);arm.rotation_degrees[2]=-28;
        box("Robot assembly downward tooling head",{-1.1F,2.06F,.1F},{.25F,.65F,.27F},steel);
        box("Robot cell controller supported cabinet",{-4.35F,1.14F,-.3F},{.85F,2.F,1.1F},equipment);
        if(!far){
            box("Robot precision assembly work fixture",{-1.1F,1.22F,.1F},{.65F,.22F,.65F},steel);
            box("Robot components pallet base",{8.3F,.25F,-.5F},{2.1F,.22F,1.6F},paper);
            box("Robot components enclosed shipping case",{8.3F,.95F,-.5F},{1.8F,1.18F,1.3F},equipment);
        }
    }else if(slot==88){
        rear(0,-9.1F,14.2F,3.8F,3.F);lamp(3,2.2F,4.21F,4.05F,3.35F);
        box("Printing press continuous supported chassis",{-.75F,.36F,-.3F},{2.7F,.44F,4.5F},steel);
        auto& press=box("Printing press enclosed colour units",{-.75F,1.42F,-1.7F},{2.55F,1.68F,1.05F},enamel);
        press.array_count[2]=3;press.array_spacing[2]=1.4F;
        auto& top=box("Printing press roller safety covers",{-.75F,2.38F,-1.7F},{2.25F,.24F,.85F},equipment);
        top.array_count[2]=3;top.array_spacing[2]=1.4F;
        if(!far){
            box("Printing press delivery stock pallet",{-.75F,.24F,2.6F},{2.0F,.20F,1.0F},paper);
            box("Printing press stacked cut paper",{-.75F,.76F,2.6F},{1.85F,.84F,.9F},equipment);
            box("Printing press operator console",{-2.5F,1.20F,1.3F},{.55F,2.12F,.65F},equipment);
        }
    }else if(slot==89){
        rear(-5,-11.15F,13.25F,4.3F);rear(9.5F,-.24F,6.25F,4.05F);
        lamp(-5,3.65F,4.80F,4.65F,3.6F);lamp(9.5F,5.6F,gable_attachment(4.64F,3.75F,.55F,3.05F),4.18F,3.05F);
        box("Coatings closed blending cell containment plinth",{-.45F,.26F,2.0F},{2.7F,.24F,2.7F},concrete);
        for(float x:{-1.72F,.82F})box("Coatings blending cell containment side",{x,.46F,2.F},{.16F,.25F,2.7F},concrete);
        box("Coatings blending cell containment front",{-.45F,.46F,3.27F},{2.7F,.25F,.16F},concrete);
        auto& vessel=box("Coatings sealed blending vessel",{-.45F,1.48F,2.F},{1.85F,2.2F,1.85F},enamel);
        vessel.kind=AssetObjectKind::Cylinder;vessel.segments=far?8:16;
        auto& lid=box("Coatings sealed blending lid",{-.45F,2.62F,2.F},{1.94F,.16F,1.94F},equipment);
        lid.kind=AssetObjectKind::Cylinder;lid.segments=far?8:16;
        box("Coatings blending mixer mounted drive",{-.45F,2.99F,2.F},{.56F,.58F,.56F},steel);
        box("Coatings closed transfer from blending cell",{-.45F,1.4F,.72F},{.17F,.17F,1.2F},equipment);
        if(!far)box("Coatings blending cell control cabinet",{-2.3F,1.04F,2.F},{.64F,1.8F,.8F},equipment);
    }else if(slot==90){
        rear(-6.4F,-11.6F,8.75F,5.6F);rear(4.2F,-11.6F,8.75F,5.3F);
        lamp(-6.4F,.55F,gable_attachment(6.64F,5.F,1.2F,4.35F),5.42F,4.35F);
        lamp(4.2F,.55F,gable_attachment(6.14F,5.F,1.1F,4.F),5.12F,4.F);
        box("Recovery sorting rack grounded base",{-9.55F,.25F,-.5F},{1.5F,.22F,3.F},steel);
        for(float z:{-1.92F,.92F}){
            auto& posts=box("Recovery sorting rack uprights",{-10.23F,1.38F,z},{.12F,2.25F,.12F},enamel);
            posts.array_count[0]=2;posts.array_spacing[0]=1.36F;
        }
        for(float y:{.49F,1.49F,2.45F})box("Recovery sorting rack supported shelf",{-9.55F,y,-.5F},{1.5F,.13F,3.F},steel);
        bench(4.2F,-8.7F,3.5F,1.6F);
        if(!far){
            auto& bundles=box("Recovery rack sorted metal stock",{-9.55F,.94F,-1.2F},{1.16F,.77F,1.05F},equipment);
            bundles.array_count[2]=2;bundles.array_spacing[2]=1.4F;
            box("Recovery rear inspection enclosed scale",{4.2F,1.31F,-8.7F},{1.1F,.40F,1.F},mark);
        }
    }
}
}
AssetDocument previous_document(std::size_t slot){return make(slot,false);}
AssetDocument document(std::size_t slot){auto d=make(slot,false);polish(d,slot,false);return d;}
AssetDocument distant_document(const AssetDocument& source){
    const int slot=index(source);if(slot<0)return source;
    auto d=make(static_cast<std::size_t>(slot),true);
    if(industrial_interiors::active(source))polish(d,static_cast<std::size_t>(slot),true);
    d.materials=source.materials;d.id=source.id;d.revision=source.revision;
    d.name=source.name;d.provenance=source.provenance;d.growable=source.growable;d.transform=source.transform;d.appearances.clear();return d;
}
}
