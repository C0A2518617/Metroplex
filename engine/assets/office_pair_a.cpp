#include "engine/assets/office_pair_a.h"
#include <algorithm>
#include <stdexcept>
namespace metroplex::assets::office_pair_a {
namespace {
using P=std::array<float,3>;
struct Hole{float x,w,lo,hi;bool door=false;};
struct Builder {
    AssetDocument d;bool far;bool old;
    std::uint16_t wall,accent,roof,trim,glass,base,paving,equipment,dark,wood,sign,lamp;
    Builder(std::size_t slot,bool distant):far(distant),old(slot==23){
        if(slot!=22 && slot!=23)throw std::out_of_range("low office pair A slot");
        auto i=slot-22;d.id=id(slot);d.name=old?"Civic Accountants":"Startup Studio";
        d.provenance="Metroplex low offices v2; original Japanese small office design; no photographic reference; metre-scale authored dimensions";
        d.growable={true,GrowableBuildingUse::Office,GrowableBuildingDensity::Low,1,float(footprints[i][0]),float(footprints[i][1]),float(footprints[i][0]),1,1,"japan"};
        wall=mat("Architectural sprayed mortar",old?std::array<float,4>{.79F,.76F,.66F,1}:std::array<float,4>{.83F,.83F,.78F,1},"wall_sprayed_mortar_japan_02",2);
        accent=mat(old?"Architectural warm tiled base":"Architectural blue grey metal siding",old?std::array<float,4>{.44F,.32F,.25F,1}:std::array<float,4>{.27F,.36F,.40F,1},old?"wall_sprayed_mortar_japan_02":"wall_corrugated_zinc_bluegrey_02",1.5F);
        roof=mat("Architectural standing seam roof",old?std::array<float,4>{.26F,.28F,.27F,1}:std::array<float,4>{.32F,.38F,.40F,1},"roof_metal_folded_factory_01",2);
        trim=mat("Architectural sash and flashing",old?std::array<float,4>{.41F,.37F,.30F,1}:std::array<float,4>{.19F,.23F,.24F,1});
        glass=mat("Protected office glazing",{.25F,.34F,.37F,1},"window_office_dim_light_01",1);d.materials[glass].roughness=.23F;d.materials[glass].reflectivity=.22F;d.materials[glass].emission=.16F;
        base=mat("Protected concrete foundation",{.57F,.57F,.54F,1},"concrete001",2);
        paving=mat("Protected pedestrian paving",old?std::array<float,4>{.57F,.53F,.46F,1}:std::array<float,4>{.67F,.67F,.63F,1},"concrete001",2);
        equipment=mat("Protected equipment enamel",{.76F,.77F,.72F,1});
        dark=mat("Protected grille and drainage",{.17F,.19F,.19F,1});
        wood=mat("Architectural entrance oak",{.51F,.38F,.25F,1},"japan_house_refine_door_oak_v01",1);
        sign=mat("Protected Japanese office nameplate",{1,1,1,1},old?"sign_office_business":"sign_office_software",1);
        lamp=mat("Metropolitan continuous emission: office porch light",{.95F,.84F,.64F,1});d.materials[lamp].emission=.65F;
    }
    std::uint16_t mat(const char* n,std::array<float,4> c,const char* tex="",float uv=1){auto i=std::uint16_t(d.materials.size());d.materials.push_back({n,tex,.03F,.8F,0,c,uv});return i;}
    AssetObject& box(std::string n,P p,P s,std::uint16_t m){AssetObject o;o.id=std::uint32_t(d.objects.size()+1);o.name=std::move(n);o.position=p;o.dimensions=s;o.face_materials.fill(m);d.objects.push_back(o);return d.objects.back();}
    void turn(std::size_t start,float x,float z,int q){for(std::size_t i=start;i<d.objects.size();++i){auto& o=d.objects[i];for(int k=0;k<q;++k){float px=o.position[0];o.position[0]=o.position[2];o.position[2]=-px;float s=o.array_spacing[0];o.array_spacing[0]=o.array_spacing[2];o.array_spacing[2]=-s;std::swap(o.array_count[0],o.array_count[2]);o.rotation_degrees[1]+=90;}o.position[0]+=x;o.position[2]+=z;}}
    void facade(float w,float z,float lo,float hi,std::vector<Hole> hs,std::uint16_t finish){
        std::sort(hs.begin(),hs.end(),[](auto a,auto b){return a.x<b.x;});
        // Minimal horizontal bands with true apertures; no opaque interior core.
        std::vector<float> ys{lo,hi};for(auto h:hs){ys.push_back(h.lo);ys.push_back(h.hi);}std::sort(ys.begin(),ys.end());ys.erase(std::unique(ys.begin(),ys.end()),ys.end());
        for(std::size_t j=1;j<ys.size();++j){float a=ys[j-1],b=ys[j],y=(a+b)/2,c=-w/2;for(auto h:hs)if(y>h.lo && y<h.hi){float l=h.x-h.w/2;if(l>c+.001F)box("Exterior aperture pier",{(c+l)/2,y,z},{l-c,b-a,.24F},finish);c=h.x+h.w/2;}if(c<w/2-.001F)box("Exterior aperture band",{(c+w/2)/2,y,z},{w/2-c,b-a,.24F},finish);}
        for(auto h:hs){float cy=(h.lo+h.hi)/2,hh=h.hi-h.lo;
            auto& jamb=box("Opening four-piece frame jambs [face +Z]",{h.x-h.w/2+.035F,cy,z+.025F},{.07F,hh,.26F},trim);jamb.array_count[0]=2;jamb.array_spacing[0]=h.w-.07F;
            auto& sill=box("Opening four-piece frame sill and head",{h.x,h.lo+.025F,z+.025F},{h.w-.14F,.05F,.26F},trim);sill.array_count[1]=2;sill.array_spacing[1]=hh-.05F;
            if(!h.door){box("Recessed protected office window",{h.x,cy,z-.065F},{h.w-.14F,hh-.1F,.025F},glass);
                if(!far){box("Sliding window central meeting stile",{h.x,cy,z+.025F},{.035F,hh-.1F,.08F},trim);box("Window projecting rain sill",{h.x,h.lo-.04F,z+.13F},{h.w+.10F,.055F,.16F},trim);
                    auto& blind=box("Interior venetian blind upper slat group",{h.x,h.hi-.19F,z-.105F},{h.w-.20F,.035F,.028F},equipment);blind.array_count[1]=3;blind.array_spacing[1]=-.10F;}}
        }
    }
    void equipment_area(float x,float z){
        box("Rear service concrete housekeeping pad",{x,.15F,z},{2.4F,.10F,.85F},base);
        for(float dx:{-.6F,.6F}){box("Condenser supported feet",{x+dx,.25F,z},{.68F,.10F,.52F},dark);box("Condenser enamel cabinet",{x+dx,.64F,z},{.86F,.68F,.52F},equipment);
            box("Condenser accessible rear-facing grille",{x+dx,.64F,z-.275F},{.68F,.48F,.025F},dark);
            if(!far){auto& fins=box("Condenser grille louvers",{x+dx,.45F,z-.292F},{.64F,.025F,.018F},equipment);fins.array_count[1]=6;fins.array_spacing[1]=.07F;}}
        box("Rear equipment connected refrigerant riser",{x+1.0F,1.22F,z+.36F},{.065F,2.10F,.065F},equipment);
        box("Equipment pipe wall connection",{x+1.0F,2.24F,z+.51F},{.065F,.065F,.36F},equipment);
        box("Rear electricity meter cabinet",{x-1.40F,1.52F,z+.57F},{.48F,.62F,.17F},equipment);
        if(!far)box("Meter supply conduit to foundation",{x-1.4F,.70F,z+.57F},{.055F,1.05F,.07F},equipment);
    }
};
AssetDocument make(std::size_t slot,bool far){
    Builder b(slot,far);const bool old=slot==23;
    const float w=old?9.4F:7.8F,front=2.8F,back=old?-6.0F:-5.0F,top=old?6.25F:6.75F,entry=old?0.F:2.35F;
    const float depth=front-back,cz=(front+back)/2,fw=b.d.growable.footprint_width,fd=b.d.growable.footprint_depth;
    b.box("Whole finished lot level base",{0,.04F,0},{fw-.12F,.08F,fd-.12F},b.base);
    b.box("Road-connected pedestrian forecourt",{0,.09F,(front+fd/2)/2},{fw-.3F,.02F,fd/2-front-.1F},b.paving);
    b.box("Continuous ground floor slab",{0,.09F,cz},{w,.06F,depth},b.base);
    b.box("Continuous first floor structural slab",{0,3.32F,cz},{w,.18F,depth},b.base);
    b.box("Ground floor inner ceiling",{0,3.18F,cz},{w-.24F,.06F,depth-.24F},b.wall);
    b.box("Roof ceiling supporting deck",{0,top-.06F,cz},{w-.30F,.12F,depth-.10F},b.wall);
    for(float z:{front,back})b.box("Foundation exposed perimeter front rear",{0,.30F,z},{w+.24F,.36F,.22F},b.base);
    // The door opening must start at grade: remove its section of the front plinth.
    b.d.objects.erase(b.d.objects.begin()+6);
    b.box("Front foundation left of entry",{(-w/2-.12F+entry-.85F)/2,.30F,front},{entry-.85F+w/2+.12F,.36F,.22F},b.base);
    b.box("Front foundation right of entry",{(w/2+.12F+entry+.85F)/2,.30F,front},{w/2+.12F-entry-.85F,.36F,.22F},b.base);
    for(float x:{-w/2+.01F,w/2-.01F})b.box("Foundation exposed perimeter side",{x,.30F,cz},{.22F,.36F,depth-.22F},b.base);
    std::vector<Hole> front_holes=old?std::vector<Hole>{{-2.75F,2.2F,.88F,2.45F},{0,1.7F,.12F,2.65F,true},{2.75F,2.2F,.88F,2.45F}}:std::vector<Hole>{{-1.7F,3.35F,.64F,2.75F},{2.35F,1.7F,.12F,2.8F,true}};
    b.facade(w,front,.12F,3.23F,front_holes,old?b.accent:b.wall);
    b.facade(w,front,3.41F,top,old?std::vector<Hole>{{-2.8F,2.2F,4.12F,5.65F},{0,1.7F,4.12F,5.65F},{2.8F,2.2F,4.12F,5.65F}}:std::vector<Hole>{{-1.85F,2.5F,4.04F,6.0F},{1.45F,2.5F,4.04F,6.0F}},b.wall);
    for(float x:{-w/2+.12F,w/2-.12F}){auto begin=b.d.objects.size();
        b.facade(depth-.24F,0,.12F,3.23F,{{-1.6F,1.4F,1.10F,2.35F},{1.6F,1.4F,1.10F,2.35F}},old?b.wall:b.accent);
        b.facade(depth-.24F,0,3.41F,top,{{-1.6F,1.4F,4.25F,5.65F},{1.6F,1.4F,4.25F,5.65F}},b.wall);b.turn(begin,x,cz,x>0?1:3);}
    auto begin=b.d.objects.size();b.facade(w,0,.12F,3.23F,{{-w*.3F,1.1F,1.5F,2.4F}},b.wall);
    b.facade(w,0,3.41F,top,{{-w*.27F,1.5F,4.25F,5.6F},{w*.27F,1.5F,4.25F,5.6F}},b.wall);b.turn(begin,0,back,2);
    // Deep entrance vestibule: separate cheek walls, supported paving and a parked leaf.
    b.box("Recessed entrance continuous paving",{entry,.105F,front-.48F},{1.70F,.03F,1.2F},b.paving);
    for(float x:{entry-.88F,entry+.88F})b.box("Recessed entrance return wall",{x,1.38F,front-.50F},{.08F,2.52F,1.0F},b.wood);
    b.box("Recessed vestibule soffit",{entry,2.76F,front-.5F},{1.8F,.10F,1.1F},b.wood);
    b.box("Entrance open sliding door parked leaf",{entry-1.2F,1.32F,front-1.08F},{.68F,2.36F,.06F},b.glass);
    b.box("Entrance recessed door top track",{entry-.45F,2.55F,front-1.08F},{2.3F,.08F,.10F},b.trim);
    b.box("Entrance sheltered ceiling lamp",{entry,2.685F,front-.55F},{.52F,.025F,.20F},b.lamp);
    b.box("Entrance cantilever canopy connected to wall",{entry,2.96F,front+.43F},{2.32F,.14F,1.15F},b.roof);
    b.box("Entrance canopy wall beam",{entry,2.85F,front+.1F},{2.32F,.14F,.24F},b.trim);
    const float sx=old?1.22F:.98F;
    auto& sign=b.box("Japanese business nameplate front face",{sx,2.13F,front+.14F},{.62F,.72F,.065F},b.trim);sign.face_materials[0]=b.sign;
    if(!far){b.box("Entrance intercom face",{entry+.99F,1.25F,front+.125F},{.12F,.22F,.055F},b.dark);
        b.box("Entrance night light wall bracket",{entry+1.04F,2.48F,front+.17F},{.23F,.08F,.18F},b.lamp);}
    // Continuous perimeter belt ties floor plates and all four elevations together.
    for(float z:{front+.02F,back-.02F})b.box("Continuous storey flashing front rear",{0,3.35F,z},{w+.28F,.16F,.24F},b.trim);
    for(float x:{-w/2-.02F,w/2+.02F})b.box("Continuous storey flashing side",{x,3.35F,cz},{.24F,.16F,depth-.20F},b.trim);
    if(old){const float run=w/2+.40F,rise=1.25F;
        for(float side:{-1.F,1.F}){auto& slope=b.box("Accounting office pitched roof",{side*run/2,top+rise/2,cz},{std::hypot(run,rise),.13F,depth+.8F},b.roof);slope.rotation_degrees[2]=-side*std::atan2(rise,run)*57.2957795F;
            b.box("Pitched roof connected eaves gutter",{side*(run-.04F),top-.055F,cz},{.16F,.14F,depth+.82F},b.trim);}
        b.box("Accounting office ridge cap",{0,top+rise+.055F,cz},{.24F,.14F,depth+.86F},b.roof);
        for(float z:{front,back}){const float r=rise*w/(2*run);auto& g=b.box("Closed triangular gable wall",{0,top+r/3,z},{w*1.154701F,.20F,r*1.333333F},b.wall);g.kind=AssetObjectKind::Cylinder;g.segments=3;g.rotation_degrees={-90,0,0};}
        if(!far){auto& joint=b.box("Tile base vertical grout rhythm",{-w/2+.13F,.70F,front+.111F},{.012F,.38F,.012F},b.paving);joint.array_count[0]=40;joint.array_spacing[0]=.235F;
            // Restrict grout to solid lower spandrels, away from the entrance.
            joint.array_count[0]=15;
            auto& right=b.box("Tile base right grout rhythm",{1.10F,.70F,front+.111F},{.012F,.38F,.012F},b.paving);right.array_count[0]=15;right.array_spacing[0]=.235F;}
    }else{b.box("Startup low flat standing seam roof",{0,top+.07F,cz},{w+.28F,.14F,depth+.28F},b.roof);
        for(float z:{front+.12F,back-.12F})b.box("Flat roof full perimeter coping front rear",{0,top+.19F,z},{w+.48F,.14F,.24F},b.trim);
        for(float x:{-w/2-.12F,w/2+.12F})b.box("Flat roof full perimeter coping sides",{x,top+.19F,cz},{.24F,.14F,depth},b.trim);
        if(!far){auto& seams=b.box("Standing seam roof raised joints",{-w/2+.40F,top+.15F,cz},{.035F,.025F,depth+.18F},b.trim);seams.array_count[0]=13;seams.array_spacing[0]=.56F;}
        b.box("Roof maintenance hatch upstand",{1.2F,top+.22F,back+1.1F},{.90F,.20F,.9F},b.base);
        b.box("Roof maintenance hatch cover",{1.2F,top+.34F,back+1.1F},{.98F,.06F,.98F},b.equipment);
    }
    for(float side:{-1.F,1.F}){float x=side*(w/2+(old?.36F:.12F));b.box("Connected roof rainwater downpipe",{x,top/2,back+.18F},{.075F,top-.12F,.075F},b.trim);
        b.box("Rainwater ground gully",{x,.10F,back+.18F},{.28F,.025F,.28F},b.dark);}
    b.equipment_area(.5F,back-.65F);
    b.box("Rear low boundary curb",{0,.24F,-fd/2+.12F},{fw-.24F,.32F,.14F},b.base);
    for(float x:{-fw/2+.12F,fw/2-.12F})b.box("Side low boundary excludes road entrance",{x,.24F,-.75F},{.14F,.32F,fd-1.75F},b.base);
    // No parking stall: the small frontage stays pedestrian and bicycle-only.
    b.box("Bicycle bay supported paving",{-3.65F,.11F,old?5.0F:4.7F},{2.50F,.06F,2.25F},b.paving);
    if(!far){auto& joints=b.box("Forecourt paving cross joints",{-fw/2+.8F,.102F,front+1.15F},{.018F,.008F,fd/2-front-.35F},b.base);joints.array_count[0]=unsigned((fw-1.6F)/.7F);joints.array_spacing[0]=.7F;
        // Mailbox is built into the entry return; shared props remain reserved separately.
        b.box("Wall-mounted business mailbox enclosure",{entry+.99F,.86F,front+.19F},{.28F,.36F,.20F},b.equipment);
        b.box("Business mailbox mail slot",{entry+.99F,.94F,front+.295F},{.23F,.028F,.016F},b.dark);
        b.box("Rear wall ventilation hood",{-w*.3F,2.76F,back-.16F},{.44F,.24F,.25F},b.equipment);}
    auto alternate=b.d.materials[b.wall];alternate.base_color=old?std::array<float,4>{.71F,.73F,.68F,1}:std::array<float,4>{.77F,.79F,.77F,1};
    auto accent=b.d.materials[b.accent];accent.base_color=old?std::array<float,4>{.39F,.36F,.30F,1}:std::array<float,4>{.35F,.39F,.34F,1};
    b.d.appearances.push_back({old?"accountants-warm-mortar":"startup-blue-grey",old?"Warm mortar and brown tile":"Pearl mortar and blue grey",old?74.F:68.F,{{b.wall,b.d.materials[b.wall]},{b.accent,b.d.materials[b.accent]}}});
    b.d.appearances.push_back({old?"accountants-stone-sage":"startup-sage",old?"Stone mortar and muted olive tile":"Mist mortar and sage metal",old?26.F:32.F,{{b.wall,alternate},{b.accent,accent}}});
    for(std::size_t i=0;i<b.d.objects.size();++i)b.d.objects[i].id=std::uint32_t(i+1);
    return b.d;
}
}
AssetDocument document(std::size_t slot){return make(slot,false);}
AssetDocument distant_document(const AssetDocument& source){int slot=index(source);if(slot<0)return source;auto result=make(std::size_t(slot),true);result.materials=source.materials;result.id=source.id;result.revision=source.revision;result.name=source.name;result.provenance=source.provenance;result.growable=source.growable;result.transform=source.transform;result.appearances.clear();return result;}
}
