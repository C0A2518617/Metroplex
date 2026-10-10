#include "engine/assets/medium_residences.h"
#include <algorithm>
#include <stdexcept>

namespace metroplex::assets::medium_residences {
namespace {
using P=std::array<float,3>;
constexpr float floor_height=2.95F, ground=.18F;
struct Opening {float x,w,bottom,top; bool door=false;};
struct Builder {
    AssetDocument doc; bool far;
    std::uint16_t wall, concrete, roof, frame, glass, door, rail, wood, paving, soil, leaf, equipment;
    explicit Builder(std::size_t slot,bool distant):far(distant) {
        const auto it=std::find(indices.begin(),indices.end(),slot);
        if(it==indices.end())throw std::out_of_range("medium residence slot");
        const auto i=static_cast<std::size_t>(it-indices.begin());
        constexpr std::array<const char*,6> names{"Garden Court","Alley Court Flats","Neighbourhood Court Block",
            "Canal Balcony Slab","Garden L Apartments","Open Court Apartments"};
        doc.id=id(slot);doc.name=names[i];doc.provenance="Metroplex residential medium v2; "+doc.name+
            "; original editable geometry; Japanese housing typology brief; assumed plans and dimensions; no external photograph inspected";
        doc.growable={true,GrowableBuildingUse::Residential,GrowableBuildingDensity::Medium,2,
            float(footprints[i][0]),float(footprints[i][1]),float(footprints[i][0]),1,1,"japan"};
        wall=mat("Exterior wall",{.86F,.85F,.79F,1},"wall_sprayed_mortar_japan_02",1.8F);
        if(slot==5)doc.materials[wall]={"Brown small ceramic tile","wall_small_tile_japan_02",.08F,.72F,0,{.57F,.39F,.28F,1},.90F};
        if(slot==40)doc.materials[wall].base_color={.68F,.66F,.61F,1};
        if(slot==55)doc.materials[wall].base_color={.86F,.84F,.71F,1};
        if(slot==61)doc.materials[wall].base_color={.96F,.97F,.93F,1};
        if(slot==62)doc.materials[wall]={"Beige horizontal fibre siding","japan_house_refine_siding_warmwhite_v01",.02F,.9F,0,{.84F,.77F,.62F,1},1.82F};
        if(slot==63)doc.materials[wall]={"Board formed pale concrete","concrete001",.02F,.92F,0,{.82F,.82F,.77F,1},2.8F};
        concrete=mat("Exposed structure and thresholds",{.63F,.64F,.60F,1},"wall_mortar_light_01",2);
        roof=mat("Waterproof roof membrane",{.38F,.41F,.40F,1},"roof_waterproof_japan_02",4);
        frame=mat("Satin aluminium sash",{.38F,.41F,.40F,1});
        glass=mat("Recessed residential glass",{.16F,.24F,.27F,1});doc.materials[glass].roughness=.24F;
        door=mat("Individual dwelling doors",{.27F,.24F,.20F,1});
        rail=mat("Painted balcony steel",slot==61?std::array<float,4>{.53F,.67F,.72F,1}:std::array<float,4>{.39F,.43F,.43F,1});
        wood=mat("Warm timber boards",{.59F,.43F,.28F,1},"japan_house_refine_door_oak_v01",1);
        paving=mat("Shared walk and entry paving",{.64F,.64F,.60F,1},"concrete001",3);
        soil=mat("Planted bed earth",{.45F,.39F,.29F,1},"ground_weedy_soil_01",1.5F);
        leaf=mat("Garden broadleaf",{.34F,.46F,.24F,1});
        equipment=mat("Service enamel",{.78F,.79F,.73F,1});
    }
    std::uint16_t mat(const char* name,std::array<float,4> color,const char* texture="",float scale=1) {
        auto m=static_cast<std::uint16_t>(doc.materials.size());
        doc.materials.push_back({name,texture,.025F,.85F,0,color,scale});return m;
    }
    AssetObject& box(std::string name,P p,P size,std::uint16_t m) {
        AssetObject o;o.id=static_cast<std::uint32_t>(doc.objects.size()+1);o.name=std::move(name);
        o.position=p;o.dimensions=size;o.face_materials.fill(m);doc.objects.push_back(std::move(o));return doc.objects.back();
    }
    void repeat(std::size_t start,unsigned count,float step=floor_height) {
        for(std::size_t i=start;i<doc.objects.size();++i){doc.objects[i].array_count[1]=count;doc.objects[i].array_spacing[1]=step;}
    }
    void rod(const char* name,P a,P z,float width,std::uint16_t m) {
        const float dx=z[0]-a[0],dy=z[1]-a[1],dz=z[2]-a[2];
        auto& o=box(name,{(a[0]+z[0])*.5F,(a[1]+z[1])*.5F,(a[2]+z[2])*.5F},
            {width,std::sqrt(dx*dx+dy*dy+dz*dz),width},m);
        o.rotation_degrees[0]=std::atan2(dz,std::hypot(dx,dy))*57.2957795F;
        o.rotation_degrees[2]=std::atan2(-dx,dy)*57.2957795F;
    }
    // Apply a right-angle rotation to a complete local component. Explicit
    // dimensions are swapped, so arrays remain axis aligned and bounds exact.
    void move(std::size_t start,float x,float z,int quarter=0) {
        for(std::size_t i=start;i<doc.objects.size();++i) {
            auto& o=doc.objects[i];
            for(int q=0;q<quarter;++q) {
                const float px=o.position[0];o.position[0]=o.position[2];o.position[2]=-px;
                const float sx=o.array_spacing[0];o.array_spacing[0]=o.array_spacing[2];o.array_spacing[2]=-sx;
                std::swap(o.array_count[0],o.array_count[2]);
                o.rotation_degrees[1]+=90;
            }
            o.position[0]+=x;o.position[2]+=z;
        }
    }
    void site() {
        const float w=doc.growable.footprint_width,d=doc.growable.footprint_depth;
        box("Shared site concrete apron",{0,.045F,0},{w-.16F,.09F,d-.16F},paving);
        box("Site rear low boundary",{0,.30F,-d*.5F+.12F},{w-.24F,.42F,.12F},concrete);
        for(float x:{-w*.5F+.12F,w*.5F-.12F})box("Site side low boundary",{x,.30F,-.8F},{.12F,.42F,d-1.84F},concrete);
    }
    void plant(float x,float z,float w,float d,bool tree=false) {
        box("Garden planted bed",{x,.13F,z},{w,.08F,d},soil);
        for(float sx:{x-w*.5F,x+w*.5F})box("Garden bed stone edge",{sx,.18F,z},{.08F,.18F,d+.08F},concrete);
        for(float sz:{z-d*.5F,z+d*.5F})box("Garden bed stone edge",{x,.18F,sz},{w,.18F,.08F},concrete);
        auto& crown=box("Garden shrub crown",{x,tree?2.5F:.56F,z},{tree?1.65F:w*.83F,tree?1.6F:.60F,tree?1.65F:d*.84F},leaf);
        crown.kind=AssetObjectKind::Sphere;crown.segments=far?6:8;
        if(tree)box("Garden tree trunk",{x,1.35F,z},{.15F,2.4F,.15F},wood);
    }
    void rail_line(float x,float y,float z,float width,bool solid=false,std::uint16_t fill=65535) {
        if(solid){box("Balcony solid parapet",{x,y+.53F,z},{width,1.02F,.14F},fill==65535?wall:fill);
            box("Balcony parapet metal coping",{x,y+1.055F,z},{width+.025F,.045F,.17F},rail);return;}
        box("Gallery continuous top rail",{x,y+1.08F,z},{width,.055F,.055F},rail);
        if(!far)box("Gallery lower rail",{x,y+.15F,z},{width,.045F,.045F},rail);
        if(!far)for(float height:{.38F,.62F,.86F})box("Gallery horizontal steel guard rail",{x,y+height,z},{width,.035F,.035F},rail);
        const unsigned count=far?static_cast<unsigned>(width/3.F)+1:static_cast<unsigned>(width/1.4F)+1;
        auto& posts=box("Gallery supported vertical rails",{x-width*.5F+.045F,y+.60F,z},{far?.045F:.028F,.96F,.045F},rail);
        posts.array_count[0]=std::max(2U,count);posts.array_spacing[0]=(width-.09F)/float(posts.array_count[0]-1);
    }
    // The exterior wall is split into horizontal bands and pier intervals.
    // Glazing and door leaves occupy only the aperture, never a facade core.
    void facade(float width,float z,float base,const std::vector<Opening>& holes,bool outward=true) {
        std::vector<float> ys{base,base+floor_height-.18F};
        for(const auto& h:holes){ys.push_back(base+h.bottom);ys.push_back(base+h.top);}
        std::sort(ys.begin(),ys.end());ys.erase(std::unique(ys.begin(),ys.end()),ys.end());
        for(std::size_t iy=1;iy<ys.size();++iy){const float y0=ys[iy-1],y1=ys[iy],mid=(y0+y1)*.5F;
            float start=-width*.5F;
            for(const auto& h:holes)if(mid>base+h.bottom && mid<base+h.top){
                if(h.x-h.w*.5F>start+.001F)box("Aperture wall pier",{(start+h.x-h.w*.5F)*.5F,mid,z},{h.x-h.w*.5F-start,y1-y0,.20F},wall);
                start=h.x+h.w*.5F;
            }
            if(start<width*.5F-.001F)box("Aperture wall band",{(start+width*.5F)*.5F,mid,z},{width*.5F-start,y1-y0,.20F},wall);
        }
        const float sign=outward?1.F:-1.F;
        for(const auto& h:holes){const float cy=base+(h.bottom+h.top)*.5F,hh=h.top-h.bottom;
            box(h.door?"Dwelling individual entrance door":"Dwelling recessed window glazing",{h.x,cy,z-sign*.025F},{h.w-.055F,hh-.055F,.035F},h.door?door:glass);
            if(far)continue;
            auto& jamb=box("Aperture separate jambs",{h.x-h.w*.5F+.022F,cy,z+sign*.055F},{.045F,hh,.09F},frame);
            jamb.array_count[0]=2;jamb.array_spacing[0]=h.w-.044F;
            auto& head=box("Aperture separate head and sill",{h.x,base+h.bottom+.022F,z+sign*.055F},{h.w-.09F,.044F,.12F},frame);
            head.array_count[1]=2;head.array_spacing[1]=hh-.044F;
            // Floor duplication is applied after this function, so paired
            // head/sill cannot share the vertical array axis.
            head.array_count[1]=1;
            box("Aperture separate head",{h.x,base+h.top-.022F,z+sign*.055F},{h.w-.09F,.044F,.12F},frame);
            if(!h.door)box("Window sliding meeting stile",{h.x,cy,z+sign*.065F},{.035F,hh-.08F,.075F},frame);
            else {
                box("Domestic entrance handle",{h.x+h.w*.30F,base+1.02F,z+sign*.09F},{.025F,.24F,.055F},frame);
                box("Domestic entrance intercom",{h.x+h.w*.5F+.16F,base+1.38F,z+sign*.12F},{.10F,.18F,.065F},equipment);
            }
        }
    }
    // A 2.70 x 4.80 m dog-leg stair, 1.20 m clear flights and landings.
    // Nine treads per half-storey, 164 mm rise, 267 mm going; stacked
    // stringers/treads leave >2.6 m headroom. Upper exit is at local +Z.
    void stair(float x,float z,unsigned floors,int rotation=0,bool enclosure=false) {
        const std::size_t begin=doc.objects.size();
        box("Stair ground entry landing",{0,ground-.09F,1.8F},{2.70F,.18F,1.2F},concrete);
        const std::size_t parts=doc.objects.size();
        constexpr float run=2.4F,half=floor_height*.5F;
        if(!far)for(int i=0;i<9;++i){const float t=float(i+1)/9.F;
            box("Stair ascending tread",{-.68F,ground+t*half-.045F,1.2F-(float(i)+.5F)*run/9.F},{1.22F,.09F,run/9.F+.01F},concrete);
            box("Stair returning tread",{.68F,ground+half+t*half-.045F,-1.2F+(float(i)+.5F)*run/9.F},{1.22F,.09F,run/9.F+.01F},concrete);
        }
        // Thin sloping concrete undersides also remain in Far.
        for(float sx:{-.68F,.68F}) {
            auto& ramp=box("Stair supported sloping waist",{sx,ground+(sx<0?half*.5F:half*1.5F)-.08F,0},{1.22F,.18F,std::hypot(run,half)},concrete);
            ramp.rotation_degrees[0]=(sx<0?1.F:-1.F)*std::atan2(half,run)*57.2957795F;
        }
        box("Stair full half landing",{0,ground+half-.09F,-1.8F},{2.70F,.18F,1.2F},concrete);
        box("Stair upper exit landing",{0,ground+floor_height-.09F,1.8F},{2.70F,.18F,1.2F},concrete);
        rail_line(0,ground+half,-2.36F,2.7F);
        for(float sx:{-1.30F,1.30F}) {
            rod("Stair inclined handrail",{sx,ground+(sx<0?1.05F:half+1.05F),sx<0?1.2F:-1.2F},
                {sx,ground+(sx<0?half+1.05F:floor_height+1.05F),sx<0?-1.2F:1.2F},.055F,rail);
            if(!far)for(int i=0;i<4;++i){const float t=float(i)/3;
                box("Stair guard upright",{sx,ground+(sx<0?t*half:half+t*half)+.53F,sx<0?1.2F-t*run:-1.2F+t*run},{.04F,1.05F,.04F},rail);}
        }
        repeat(parts,floors-1);
        for(float sx:{-1.25F,1.25F})for(float sz:{-2.25F,2.25F})box("Stair landing support column",{sx,ground+(floors-1)*floor_height*.5F,sz},{.17F,(floors-1)*floor_height,.17F},concrete);
        if(enclosure){
            // Stop at the inner edge of the upper landing: both side exits
            // stay open so each landing actually reaches its two doorways.
            for(float sx:{-1.43F,1.43F})box("Danchi stair bay side wall",{sx,ground+floors*floor_height*.5F,-.6F},{.20F,floors*floor_height,3.6F},wall);
            box("Danchi stair bay flat roof",{0,ground+floors*floor_height+.06F,0},{3.12F,.18F,5.1F},roof);
        }
        move(begin,x,z,rotation);
    }
    // Rectangular dwelling wing with an exterior gallery. All access faces
    // local -Z, all living/balcony faces +Z; turns create L/U plans.
    void wing(float x,float z,float width,float depth,unsigned floors,unsigned units,
              bool solid_balcony=true,int turn=0,bool balconies=true,bool gallery=true,
              float gallery_left_trim=0,float gallery_right_trim=0,std::vector<std::array<float,2>> gallery_gaps={}) {
        const auto start=doc.objects.size();const float unit=width/float(units);
        const auto floor_start=doc.objects.size();
        box("Dwelling continuous floor slab",{0,ground-.09F,0},{width,.18F,depth},concrete);
        std::vector<Opening> living,entries;
        for(unsigned n=0;n<units;++n){float u=-width*.5F+unit*(float(n)+.5F);
            const bool varied=doc.name=="Open Court Apartments";
            const float ww=varied?(n%3==0?1.55F:n%3==1?2.35F:1.85F):std::min(2.35F,unit-1.35F);
            living.push_back({u-.25F,ww,varied && n%2==0?.65F:.12F,2.22F});
            if(doc.name=="Garden Court")living.push_back({u+unit*.30F,1.05F,1.F,2.22F});
            entries.push_back({u-unit*.20F,.96F,0,2.12F,true});
            if(unit>3.2F && !far)entries.push_back({u+unit*.27F,.58F,1.48F,2.10F});
        }
        std::sort(entries.begin(),entries.end(),[](const auto&a,const auto&b){return a.x<b.x;});
        facade(width,depth*.5F,ground,living,true);
        facade(width,-depth*.5F,ground,entries,false);
        for(float sx:{-width*.5F+.10F,width*.5F-.10F}){
            if(doc.name=="Garden L Apartments" || doc.name=="Open Court Apartments")
                box("Dwelling gable bearing wall",{sx,ground+(floor_height-.18F)*.5F,0},{.20F,floor_height-.18F,depth-.20F},wall);
            else {
                const auto side=doc.objects.size();
                facade(depth-.20F,0,ground,{{0,.95F,1.20F,2.05F}},true);
                move(side,sx,0,sx>0?1:3);
            }
        }
        if(balconies){
            box("Balcony cantilever floor",{0,ground-.075F,depth*.5F+.75F},{width,.15F,1.70F},concrete);
            rail_line(0,ground,depth*.5F+1.53F,width,solid_balcony);
            for(unsigned n=0;n<=units;++n)if(!far || n==0 || n==units)box("Balcony side cheek and privacy screen",{-width*.5F+unit*float(n),ground+.62F,depth*.5F+.8F},{.10F,1.24F,1.5F},wall);
        }
        if(gallery){
            box("Shared access gallery deck",{0,ground-.09F,-depth*.5F-.70F},{width,.18F,1.6F},concrete);
            const float lo=-width*.5F+gallery_left_trim,hi=width*.5F-gallery_right_trim;
            const auto guard=[&](float a,float c){if(c-a>.1F)rail_line((a+c)*.5F,ground,-depth*.5F-1.42F,c-a,false);};
            std::sort(gallery_gaps.begin(),gallery_gaps.end());float cursor=lo;
            for(const auto& gap:gallery_gaps){guard(cursor,std::clamp(gap[0],lo,hi));cursor=std::max(cursor,std::clamp(gap[1],lo,hi));}
            guard(cursor,hi);
        }
        repeat(floor_start,floors);
        const float top=ground+float(floors)*floor_height;
        box("Main roof waterproof slab",{0,top-.08F,0},{width+.18F,.20F,depth+.18F},roof);
        for(float sz:{-depth*.5F,depth*.5F})box("Roof perimeter parapet",{0,top+.19F,sz},{width+.2F,.42F,.16F},wall);
        for(float sx:{-width*.5F,width*.5F})box("Roof perimeter return parapet",{sx,top+.19F,0},{.16F,.42F,depth-.10F},wall);
        if(balconies)box("Top balcony supported eave",{0,top-.10F,depth*.5F+.7F},{width+.1F,.16F,1.65F},concrete);
        if(gallery)box("Top access gallery canopy",{0,top-.10F,-depth*.5F-.7F},{width+.1F,.16F,1.60F},concrete);
        if(gallery)for(float sx:{-width*.5F+.15F,width*.5F-.15F})box("Gallery outer support post",{sx,ground+floors*floor_height*.5F,-depth*.5F-1.34F},{.15F,floors*floor_height,.15F},concrete);
        // Small fixtures only in streamed Domestic layer, on blank piers.
        if(!far){
            box("Domestic roof maintenance hatch",{width*.25F,top+.05F,-depth*.22F},{.80F,.12F,.80F},frame);
            box("Domestic roof ventilation curb",{-width*.25F,top+.18F,-depth*.20F},{.42F,.42F,.42F},concrete);
            box("Domestic roof ventilation rain cap",{-width*.25F,top+.42F,-depth*.20F},{.58F,.06F,.58F},rail);
            box("Domestic connected roof downpipe",{width*.5F+.075F,top*.5F,depth*.5F-.20F},{.065F,top-.12F,.065F},rail);
            for(unsigned n=0;n<units;++n){const float u=-width*.5F+unit*(float(n)+.5F)+unit*.34F;
                const auto small=doc.objects.size();
                if(balconies){
                    box("Domestic balcony condenser feet",{u,ground+.065F,depth*.5F+.52F},{.55F,.13F,.33F},concrete);
                    box("Domestic balcony condenser casing",{u,ground+.39F,depth*.5F+.52F},{.63F,.52F,.30F},equipment);
                    box("Domestic condenser grille",{u,ground+.39F,depth*.5F+.677F},{.45F,.36F,.012F},frame);
                    box("Domestic condenser wall connection",{u,ground+.26F,depth*.5F+.23F},{.07F,.07F,.40F},equipment);
                    rod("Domestic washing pole",{u-unit*.63F,ground+1.87F,depth*.5F+1.14F},{u-.35F,ground+1.87F,depth*.5F+1.14F},.025F,frame);
                    for(float uu:{u-unit*.63F,u-.35F})box("Domestic washing pole floor support",{uu,ground+.94F,depth*.5F+1.14F},{.025F,1.88F,.025F},rail);
                }
                if(gallery)box("Domestic service meter cabinet",{u,ground+1.47F,-depth*.5F-.17F},{.24F,.43F,.13F},equipment);
                repeat(small,floors);
            }
        }
        move(start,x,z,turn);
    }
    void mail(float x,float z,unsigned homes) {
        box("Shared mailbox support",{x,.65F,z},{.13F,1.15F,.15F},rail);
        box("Shared mailbox cabinet",{x,1.22F,z},{std::min(2.4F,float(homes)*.22F),.65F,.26F},equipment);
        if(!far){auto& slots=box("Domestic mailbox letter slots",{x-std::min(2.4F,float(homes)*.22F)*.5F+.15F,1.28F,z+.136F},{.20F,.025F,.012F},frame);
            slots.array_count={std::min(8U,homes),2,1};slots.array_spacing={.28F,.23F,0};}
    }
    void bicycle(float x,float z) {
        if(far)return;
        const auto start=doc.objects.size();
        for(float zz:{-.5F,.5F}){
            auto& wheel=box("Domestic parked bicycle wheel",{0,.43F,zz},{.62F,.045F,.62F},frame);
            wheel.kind=AssetObjectKind::Cylinder;wheel.rotation_degrees[2]=90;wheel.segments=12;
        }
        rod("Domestic bicycle down tube",{0,.43F,-.5F},{0,.78F,.25F},.038F,rail);
        rod("Domestic bicycle seat tube",{0,.43F,-.1F},{0,.91F,-.24F},.038F,rail);
        rod("Domestic bicycle upper tube",{0,.83F,-.24F},{0,.78F,.25F},.036F,rail);
        rod("Domestic bicycle rear fork",{0,.43F,-.5F},{0,.91F,-.24F},.027F,rail);
        rod("Domestic bicycle front fork",{0,.43F,.5F},{0,1.02F,.28F},.030F,rail);
        box("Domestic bicycle handlebar",{0,1.03F,.28F},{.50F,.035F,.035F},frame);
        box("Domestic bicycle saddle",{0,.94F,-.24F},{.20F,.07F,.26F},door);
        rod("Domestic bicycle kickstand",{0,.43F,-.10F},{-.16F,.10F,-.25F},.02F,frame);
        move(start,x,z);
    }
};

AssetDocument make(std::size_t slot,bool far) {
    Builder b(slot,far);b.site();
    if(slot==5){
        // Eight compact family dwellings (5.7 x 7.4m per bay), with distinct
        // living and bedroom openings behind deep solid tiled balconies.
        b.wing(1.2F,-.5F,11.4F,7.4F,4,2,true);
        b.stair(-5.95F,-3.30F,4,2);
        const auto joins=b.doc.objects.size();
        b.box("Garden stair gallery connection",{-4.54F,ground-.09F,-5.08F},{.32F,.18F,1.20F},b.concrete);b.repeat(joins,4);
        b.plant(-5.8F,5.65F,2.7F,2.2F,true);b.plant(5.25F,5.8F,3.25F,1.7F);
        b.box("Garden Court entry canopy",{-5.25F,2.67F,1.3F},{3.4F,.16F,1.6F},b.wall);
        for(float x:{-6.65F,-3.90F})b.box("Garden Court entry canopy pier",{x,1.42F,1.95F},{.23F,2.56F,.23F},b.wall);
        b.mail(-3.75F,4.9F,8);b.bicycle(-6.65F,3.9F);b.bicycle(-5.95F,3.9F);
    } else if(slot==40){
        // Eight compact studios; street windows and individual compact balconies.
        b.wing(1.10F,-.40F,5.0F,6.0F,4,2,false);
        b.stair(-2.87F,-2.60F,4,2);
        const auto join=b.doc.objects.size();
        b.box("Alley stair gallery connection",{-1.46F,ground-.09F,-4.40F},{.32F,.18F,1.20F},b.concrete);b.repeat(join,4);
        b.mail(-2.80F,3.45F,8);b.bicycle(.15F,4.80F);b.bicycle(.88F,4.80F);
        b.plant(3.55F,5.75F,1.05F,1.4F);
        b.box("Alley entry shelter",{-2.75F,2.60F,2.00F},{2.65F,.10F,1.6F},b.roof);
        for(float x:{-3.85F,-1.65F})b.box("Alley shelter slim post",{x,1.35F,2.68F},{.085F,2.5F,.085F},b.rail);
    } else if(slot==55){
        // Staircase-access danchi: two doors per landing, not a hotel corridor.
        // Four 5.3m family bays; rear door positions align with the two stairs.
        const float width=23.6F,depth=6.8F;
        b.wing(0,-.35F,width,depth,5,4,true,0,true,false);
        // Rear entries differ from the generic gallery layout: regenerate the
        // rear aperture strip with paired doors clustered around each stair.
        std::erase_if(b.doc.objects,[](const AssetObject& o){return o.position[2]<-3.55F &&
            (o.name.starts_with("Aperture ") || o.name.starts_with("Dwelling individual") ||
             o.name.starts_with("Dwelling recessed") || o.name.starts_with("Window sliding") ||
             o.name.starts_with("Domestic entrance"));});
        const auto rear=b.doc.objects.size();
        b.facade(width,-3.75F,ground,{{-8.60F,.96F,0,2.12F,true},{-5.25F,.96F,0,2.12F,true},
            {5.25F,.96F,0,2.12F,true},{8.60F,.96F,0,2.12F,true}},false);
        b.repeat(rear,5);
        for(float x:{-6.92F,6.92F}){
            b.stair(x,-6.10F,5,0,true);
            const auto landing=b.doc.objects.size();
            b.box("Danchi paired dwelling entry landing",{x,ground-.09F,-4.32F},{4.80F,.18F,1.33F},b.concrete);
            b.repeat(landing,5);
        }
        // Stair footprints finish at -8.5; move the complete building 1.1m
        // forward so the public rear boundary stays inside the 16m parcel.
        for(auto& o:b.doc.objects)if(!o.name.starts_with("Site ") && !o.name.starts_with("Shared site"))o.position[2]+=1.20F;
        b.plant(-10.3F,6.15F,3.5F,1.9F,true);b.plant(10.3F,6.15F,3.5F,1.9F,true);
        b.mail(-6.92F,6.5F,10);b.mail(6.92F,6.5F,10);
        b.bicycle(-2.0F,6.4F);b.bicycle(-1.25F,6.4F);b.bicycle(-.50F,6.4F);
    } else if(slot==61){
        // +Z remains the street: turn the whole wing so the living balconies
        // face the river (-Z), while the road sees doors and a shared gallery.
        b.wing(.45F,-.1F,15.1F,6.6F,5,4,false,2);
        b.stair(-8.5F,2.35F,5,0);
        const auto join=b.doc.objects.size();
        b.box("Canal stair gallery connection",{-7.125F,ground-.09F,4.15F},{.28F,.18F,1.20F},b.concrete);b.repeat(join,5);
        b.plant(6.60F,5.85F,4.0F,1.75F);b.mail(-4.90F,5.85F,20);
        b.bicycle(-1.80F,5.80F);b.bicycle(-1.0F,5.80F);
        b.box("Riverside entry canopy",{-5.35F,2.7F,4.65F},{3.6F,.13F,1.65F},b.concrete);
        b.box("Riverside canopy supporting pier",{-6.93F,1.42F,5.26F},{.20F,2.56F,.20F},b.concrete);
    } else if(slot==62){
        // Timber L: rear wing and west wing have doors toward the inner garden.
        b.wing(1.15F,-4.45F,13.1F,4.3F,3,3,false,2,false,true,0,0,{{-7.15F,-4.35F},{2.65F,4.45F}});
        b.wing(-5.25F,2.05F,8.65F,4.1F,3,2,false,3,false,true,1.6F);
        b.stair(6.90F,.5F,3,2);
        // The east end stair exits onto the rear-wing gallery; a short
        // orthogonal landing connects, with no bridge over the garden centre.
        const auto bridge=b.doc.objects.size();
        b.box("L garden gallery corner link",{6.9F,ground-.09F,-1.90F},{2.7F,.18F,1.35F},b.concrete);b.repeat(bridge,3);
        b.plant(.50F,3.20F,4.4F,3.7F,true);b.plant(5.2F,5.85F,2.5F,1.6F);
        b.mail(4.85F,7.0F,15);b.bicycle(-6.9F,7.15F);b.bicycle(-6.15F,7.15F);
        // Timber fascia distinguishes the light three-storey rental from RC.
        for(auto& o:b.doc.objects)if(o.name.find("parapet")!=std::string::npos){o.position[1]-=.13F;o.dimensions[1]=.16F;o.face_materials.fill(b.wood);}
    } else {
        // Open cooperative court: three inhabited wings, the entire +Z mouth
        // and 7.6m-wide central sky opening remain empty above the garden.
        b.wing(0,-6.3F,20.8F,4.8F,3,4,false,2,false,true,0,0,{{-5.5F,-.9F},{3.7F,5.5F}});
        // Daylight slots separate the wing ends from the rear dwellings;
        // two short access bridges cross them. Rear doors retain a full
        // 1.4m clear gallery instead of opening into a perpendicular wing.
        b.wing(-7.85F,3.20F,10.1F,4.9F,3,2,false,3,false,true);
        b.wing(7.85F,3.20F,10.1F,4.9F,3,2,false,1,false,true);
        for(float x:{-4.6F,4.6F}) {
            const auto bridges=b.doc.objects.size();
            b.box("Court daylight-slot access bridge",{x,ground-.09F,-2.3F},{1.6F,.18F,2.0F},b.concrete);
            for(float sx:{x-.76F,x+.76F}) {
                b.box("Court access bridge top rail",{sx,ground+1.08F,-2.05F},{.045F,.055F,1.1F},b.rail);
                b.box("Court access bridge guard post",{sx,ground+.56F,-1.7F},{.045F,1.08F,.045F},b.rail);
            }
            b.repeat(bridges,3);
            for(float sx:{x-.68F,x+.68F})b.box("Court bridge support column",{sx,ground+floor_height,-2.0F},{.14F,2*floor_height,.14F},b.concrete);
        }
        b.stair(2.3F,-.55F,3,2);
        const auto link=b.doc.objects.size();
        b.box("Court stair to rear gallery link",{2.3F,ground-.09F,-3.15F},{2.70F,.18F,1.10F},b.concrete);b.repeat(link,3);
        b.plant(-1.9F,1.9F,3.2F,3.7F,true);b.plant(1.95F,5.85F,3.1F,1.45F);
        b.mail(-3.05F,7.70F,24);b.bicycle(-7.70F,9.55F);b.bicycle(-6.95F,9.55F);
        b.box("Court shared timber bench",{-.80F,.51F,5.00F},{2.25F,.09F,.46F},b.wood);
        for(float x:{-1.70F,.10F})b.box("Court bench concrete foot",{x,.30F,5.0F},{.16F,.40F,.40F},b.concrete);
        // Warm timber appears on concrete gallery soffits and selected solid
        // panels, never across glazing or the open central court.
        for(auto& o:b.doc.objects)if(o.name=="Top access gallery canopy")o.face_materials.fill(b.wood);
    }
    for(std::size_t i=0;i<b.doc.objects.size();++i)b.doc.objects[i].id=static_cast<std::uint32_t>(i+1);
    return b.doc;
}
} // namespace
AssetDocument document(std::size_t slot){return make(slot,false);}
AssetDocument distant_document(const AssetDocument& source){
    const int slot=index(source);if(slot<0)return source;
    auto result=make(static_cast<std::size_t>(slot),true);
    // Resolved paint/appearance materials and document identity stay intact.
    result.materials=source.materials;result.id=source.id;result.revision=source.revision;
    result.name=source.name;result.provenance=source.provenance;result.growable=source.growable;
    result.transform=source.transform;result.appearances.clear();return result;
}
} // namespace metroplex::assets::medium_residences
