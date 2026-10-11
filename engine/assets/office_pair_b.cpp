#include "engine/assets/office_pair_b.h"
#include <algorithm>
#include <stdexcept>
namespace metroplex::assets::office_pair_b {
namespace {
using P=std::array<float,3>;
using C=std::array<float,4>;
struct Hole {float x,w,lo,hi;bool door=false;};
struct Builder {
    AssetDocument d;bool far;std::size_t slot;
    std::uint16_t wall,roof,trim,wood,glass,foundation,paving,gravel,metal,equipment,sign,lamp,privacy;
    Builder(std::size_t s,bool f):far(f),slot(s){
        const auto it=std::find(indices.begin(),indices.end(),s);
        if(it==indices.end())throw std::out_of_range("office pair B slot");
        auto i=static_cast<std::size_t>(it-indices.begin());
        d.id=id(s);d.name=s==24?"Design House":"Neighbourhood Clinic";
        d.provenance="Metroplex low offices v2; original Japanese small office design; authored assumed dimensions; no external photographic claim";
        d.growable={true,GrowableBuildingUse::Office,GrowableBuildingDensity::Low,1,
          float(footprints[i][0]),float(footprints[i][1]),float(footprints[i][0]),1,1,"japan"};
        wall=mat("Architectural mineral plaster",s==24?C{.76F,.75F,.69F,1}:C{.84F,.84F,.75F,1},"wall_sprayed_mortar_japan_02",2.4F);
        roof=mat("Architectural standing seam roof",s==24?C{.25F,.29F,.29F,1}:C{.35F,.48F,.46F,1},"roof_metal_folded_smallshop_02",2.2F);
        trim=mat("Architectural window and roof trim",s==24?C{.25F,.27F,.25F,1}:C{.54F,.61F,.59F,1});
        wood=mat("Architectural cedar entry lining",s==24?C{.56F,.40F,.26F,1}:C{.66F,.53F,.36F,1},"japan_house_refine_door_oak_v01",1.5F);
        glass=mat("Architectural clear glazing",{.20F,.32F,.36F,.22F});d.materials[glass].roughness=.18F;d.materials[glass].reflectivity=.3F;
        foundation=mat("Protected exposed concrete foundation",{.59F,.60F,.57F,1},"concrete001",3);
        paving=mat("Protected pedestrian paving",s==24?C{.59F,.57F,.52F,1}:C{.72F,.72F,.67F,1},"concrete001",2);
        gravel=mat("Protected permeable stone bed",s==24?C{.35F,.37F,.34F,1}:C{.51F,.53F,.46F,1});
        metal=mat("Protected service metal",{.23F,.26F,.25F,1});
        equipment=mat("Protected equipment enamel",{.72F,.74F,.70F,1});
        sign=mat("Protected office identity sign",{1,1,1,1},s==24?"sign_office_design":"sign_clinic_sakura",1);
        lamp=mat("Metropolitan continuous emission: entry downlight",{.94F,.85F,.68F,1});d.materials[lamp].emission=.60F;
        privacy=mat("Protected frosted clinic glazing",{.49F,.60F,.59F,1});d.materials[privacy].roughness=.42F;
    }
    std::uint16_t mat(const char* n,C c,const char* texture="",float scale=1){
        auto i=static_cast<std::uint16_t>(d.materials.size());d.materials.push_back({n,texture,.025F,.8F,0,c,scale});return i;
    }
    AssetObject& box(std::string n,P p,P size,std::uint16_t m){
        AssetObject o;o.id=static_cast<std::uint32_t>(d.objects.size()+1);o.name=std::move(n);o.position=p;o.dimensions=size;o.face_materials.fill(m);d.objects.push_back(o);return d.objects.back();
    }
    void turn(std::size_t begin,float x,float z,int q){
        for(std::size_t i=begin;i<d.objects.size();++i){auto& o=d.objects[i];
            for(int k=0;k<q;++k){float a=o.position[0];o.position[0]=o.position[2];o.position[2]=-a;
                float t=o.array_spacing[0];o.array_spacing[0]=o.array_spacing[2];o.array_spacing[2]=-t;
                std::swap(o.array_count[0],o.array_count[2]);o.rotation_degrees[1]+=90;}
            o.position[0]+=x;o.position[2]+=z;}
    }
    // Sorted opening intervals produce continuous piers without a hidden solid core.
    void facade(float width,float z,float lo,float hi,std::vector<Hole> holes,bool frosted=false){
        std::sort(holes.begin(),holes.end(),[](auto a,auto b){return a.x<b.x;});
        float cursor=-width/2;
        for(auto h:holes){const float left=h.x-h.w/2,right=h.x+h.w/2;
            if(left>cursor+.001F)box("Wall aperture full height pier",{(cursor+left)/2,(lo+hi)/2,z},{left-cursor,hi-lo,.22F},wall);
            if(h.lo>lo)box("Wall aperture lower spandrel",{h.x,(lo+h.lo)/2,z},{h.w,h.lo-lo,.22F},wall);
            if(h.hi<hi)box("Wall aperture upper spandrel",{h.x,(hi+h.hi)/2,z},{h.w,hi-h.hi,.22F},wall);
            cursor=right;const float cy=(h.lo+h.hi)/2,hh=h.hi-h.lo;
            auto& jamb=box("Four piece opening jambs [face +Z]",{left+.035F,cy,z+.015F},{.07F,hh,.24F},trim);jamb.array_count[0]=2;jamb.array_spacing[0]=h.w-.07F;
            auto& rail=box("Four piece opening head and sill",{h.x,h.lo+.03F,z+.015F},{h.w-.14F,.06F,.24F},trim);rail.array_count[1]=2;rail.array_spacing[1]=hh-.06F;
            box(h.door?"Recessed entrance glass sliding leaf":"Recessed window glass",{h.x,cy,z-.045F},{h.w-.14F,hh-.12F,.025F},frosted&&!h.door?privacy:glass);
            if(!far){box("Window central slender meeting stile",{h.x,cy,z+.02F},{.035F,hh-.12F,.075F},trim);
                if(h.door)box("Entrance door vertical pull",{h.x+.13F,1.1F,z+.075F},{.035F,.40F,.04F},metal);
                else box("Projecting drained window sill",{h.x,h.lo-.015F,z+.10F},{h.w+.10F,.045F,.25F},trim);}
        }
        if(cursor<width/2-.001F)box("Wall aperture end pier",{(cursor+width/2)/2,(lo+hi)/2,z},{width/2-cursor,hi-lo,.22F},wall);
    }
    void side(float x,float z,float depth,float top,std::vector<Hole> holes,bool frosted=false){auto start=d.objects.size();facade(depth,0,.08F,top,std::move(holes),frosted);turn(start,x,z,x>0?1:3);}
    void rear(float width,float z,float top,std::vector<Hole> holes,bool frosted=false){auto start=d.objects.size();facade(width,0,.08F,top,std::move(holes),frosted);turn(start,0,z,2);}
    void site(){const float w=d.growable.footprint_width,dep=d.growable.footprint_depth;
        box("Whole lot grounded permeable bed",{0,.025F,0},{w-.12F,.05F,dep-.12F},gravel);
        const float court_depth=slot==57?5.4F:4.08F;
        box("Continuous pedestrian arrival court",{0,.065F,dep/2-.06F-court_depth/2},{w-.4F,.03F,court_depth},paving);
        for(float x:{-w/2+.14F,w/2-.14F})box("Low side site boundary",{x,.19F,-1.65F},{.12F,.28F,dep-3.7F},foundation);
        box("Low rear site boundary",{0,.19F,-dep/2+.14F},{w-.16F,.28F,.12F},foundation);
    }
    void service(float x,float z,float wallz){
        box("HVAC supported concrete pad",{x,.12F,z},{1.8F,.14F,.90F},foundation);
        box("HVAC enclosure on feet",{x,.63F,z},{1.36F,.78F,.55F},equipment);
        auto& feet=box("HVAC support feet",{x-.48F,.22F,z},{.12F,.12F,.61F},metal);feet.array_count[0]=2;feet.array_spacing[0]=.96F;
        if(!far){auto& ribs=box("HVAC outward ventilating louvers",{x-.58F,.34F,z-.288F},{1.16F,.028F,.035F},metal);ribs.array_count[1]=8;ribs.array_spacing[1]=.075F;ribs.position[0]=x;
            box("HVAC connected refrigerant pipe",{x+.76F,.45F,(z+wallz)/2},{.055F,.055F,std::abs(z-wallz)},equipment);
            box("HVAC wall riser",{x+.76F,.83F,wallz},{.055F,.8F,.07F},equipment);
            box("Electrical wall meter cabinet",{x-1.0F,1.5F,wallz},{.36F,.50F,.16F},equipment);
            box("Meter protected conduit",{x-1, .64F,wallz-.03F},{.035F,1.24F,.035F},metal);}
    }
    void drain(float x,float front,float top){
        if(far)return;
        box("Roof connected downpipe",{x,top/2+.04F,front},{.075F,top-.08F,.075F},trim);
        box("Downpipe grounded drain cover",{x,.065F,front},{.30F,.03F,.30F},metal);
    }
    void palette(){
        d.appearances.push_back({"original",slot==24?"Warm plaster and charcoal":"Ivory and sage",.64F,{{wall,d.materials[wall]}}});
        const auto variant=[&](const char* name,float weight,C wc,C rc,C tc,C timber){
            std::string key=name;for(char& c:key){if(c==' ')c='-';else if(c>='A'&&c<='Z')c=static_cast<char>(c-'A'+'a');}
            AssetAppearanceVariant v{key,name,weight,{}};
            for(auto [m,c]:std::array<std::pair<std::uint16_t,C>,4>{{{wall,wc},{roof,rc},{trim,tc},{wood,timber}}}){auto material=d.materials[m];material.base_color=c;v.overrides.push_back({m,material});}
            d.appearances.push_back(std::move(v));};
        if(slot==24){variant("Clay and ink",.24F,{.64F,.61F,.54F,1},{.20F,.25F,.27F,1},{.25F,.27F,.27F,1},{.49F,.35F,.25F,1});
            variant("Chalk and bronze",.12F,{.84F,.83F,.76F,1},{.38F,.34F,.29F,1},{.35F,.32F,.27F,1},{.58F,.43F,.29F,1});}
        else{variant("Pale stone and blue grey",.26F,{.77F,.80F,.79F,1},{.36F,.43F,.49F,1},{.52F,.59F,.63F,1},{.58F,.47F,.34F,1});
            variant("Sand and olive",.10F,{.82F,.78F,.66F,1},{.42F,.47F,.36F,1},{.54F,.57F,.48F,1},{.64F,.48F,.31F,1});}
    }
};
AssetDocument make(std::size_t slot,bool far){
    Builder b(slot,far);b.site();
    if(slot==24){
        constexpr float front=2.3F,back=-4.8F;
        b.box("Studio continuous foundation floor",{0,.04F,-1.25F},{9,.08F,7.1F},b.foundation);
        // Tall left workroom, lower entrance wing: the roof step is structural.
        auto start=b.d.objects.size();b.facade(5,front,.08F,3.6F,{{-1.2F,1.8F,.65F,2.95F},{1.05F,1.65F,.65F,2.95F}});b.turn(start,-2,0,0);
        b.box("Entry wing front cedar return",{.95F,1.55F,front},{.90F,2.94F,.22F},b.wood);
        b.box("Entry wing outer front pier",{4.23F,1.55F,front},{.54F,2.94F,.22F},b.wall);
        b.box("Recessed porch lintel",{2.72F,2.93F,front},{2.58F,.30F,.22F},b.wood);
        start=b.d.objects.size();b.facade(2.56F,1.25F,.08F,2.78F,{{0,1.48F,.08F,2.38F,true}});b.turn(start,2.70F,0,0);
        for(float x:{1.46F,3.96F})b.box("Deep entrance cedar reveal",{x,1.43F,1.78F},{.22F,2.70F,1.12F},b.wood);
        // Tile the floor, landing, arrival court and east/rear paths at shared boundaries.
        // Their top faces never overlap: CPU/DX rasterizers otherwise z-fight at Y=.08.
        b.box("Recessed entrance continuous level landing",{2.70F,.065F,2.58F},{2.65F,.03F,.56F},b.paving);
        b.side(-4.41F,-1.25F,6.92F,3.6F,{{-1.9F,1.45F,1.1F,2.65F},{1.7F,1.45F,1.1F,2.65F}});
        b.side(4.41F,-1.25F,6.92F,3.12F,{{-1.8F,1.35F,1.3F,2.55F},{1.0F,1.35F,1.3F,2.55F}});
        b.rear(9,back,3.12F,{{-2.2F,1.5F,1.4F,2.55F},{2.3F,1.5F,1.4F,2.55F}});
        // A clerestory faces the lower wing. High roof slopes down to the street.
        b.box("High workroom rear upper wall",{-2,3.95F,back},{5,1.66F,.22F},b.wall);
        for(int k=0;k<14;++k){float z=back+(static_cast<float>(k)+.5F)*7.1F/14;float h=1.2F*(front-z)/7.1F;
            b.box("High roof west tapered closure",{-4.41F,3.6F+h/2,z},{.22F,h+.015F,7.1F/14+.01F},b.wall);}
        start=b.d.objects.size();b.facade(6.92F,0,3.12F,3.6F,{});b.turn(start,.50F,-1.25F,1);
        // Slender glazed clerestory strip follows the tall volume above the lower roof.
        b.box("Clerestory protected glass ribbon",{.50F,3.90F,-2.775F},{.035F,.46F,3.35F},b.glass);
        for(float y:{3.66F,4.14F})b.box("Clerestory horizontal cedar frame",{.5F,y,-2.775F},{.12F,.065F,3.47F},b.wood);
        auto& posts=b.box("Clerestory vertical cedar mullions",{.5F,3.90F,-4.45F},{.12F,.46F,.06F},b.wood);posts.array_count[2]=far?2:5;posts.array_spacing[2]=3.35F/float(posts.array_count[2]-1);
        // Inset the sill from end closures: their outer faces must not share a plane.
        b.box("Clerestory continuous sill upstand",{.47F,3.63F,-2.775F},{.22F,.06F,3.47F},b.wall);
        // Close the sloping end above/beside the clerestory without filling its aperture.
        for(int k=0;k<14;++k){float z=back+(static_cast<float>(k)+.5F)*7.1F/14,top=3.6F+1.2F*(front-z)/7.1F;
            float low=(z>=-4.45F&&z<=-1.1F)?4.16F:3.6F;
            if(top>low)b.box("Clerestory tapered upper closure",{.5F,(top+low)/2,z},{.22F,top-low+.012F,7.1F/14+.01F},b.wall);}
        auto& slope=b.box("Studio long mono pitch standing seam roof",{-2,4.20F,-1.25F},{5.55F,.16F,std::hypot(7.65F,1.293F)},b.roof);slope.rotation_degrees[0]=std::atan2(1.2F,7.1F)*57.2957795F;
        b.box("Entrance wing lower roof",{2.5F,3.15F,-1.25F},{4.30F,.16F,7.6F},b.roof);
        for(float z:{2.49F,-4.99F}){b.box("Lower roof end flashing",{2.5F,3.23F,z},{4.3F,.12F,.22F},b.trim);}
        b.box("Lower roof outer continuous flashing",{4.54F,3.23F,-1.25F},{.22F,.12F,7.26F},b.trim);
        b.box("High roof front continuous gutter",{-2,3.49F,2.61F},{5.6F,.15F,.16F},b.trim);
        b.drain(-4.65F,2.61F,3.49F);b.drain(4.63F,-4.98F,3.23F);
        b.box("Design office modest identity plate",{.95F,1.82F,2.414F},{.64F,.44F,.04F},b.equipment).face_materials[0]=b.sign;
        b.box("Porch ceiling downlight",{2.70F,3.045F,1.82F},{.38F,.045F,.15F},b.lamp);
        b.box("Wall fixed mail receiver",{1.02F,1.08F,2.45F},{.42F,.30F,.16F},b.metal);
        b.box("Mail receiver slot",{1.02F,1.15F,2.536F},{.30F,.018F,.018F},b.equipment);
        b.box("Rear level service paving",{.185F,.065F,-5.6625F},{11.02F,.03F,1.725F},b.paving);
        b.box("East continuous service passage",{5.12F,.065F,-.97F},{1.15F,.03F,7.66F},b.paving);
        b.service(.2F,-5.42F,-4.92F);
        if(!far){auto& seams=b.box("Entrance cedar vertical joint rhythm",{.58F,1.55F,2.402F},{.015F,2.88F,.013F},b.trim);seams.array_count[0]=5;seams.array_spacing[0]=.17F;
            b.box("Street low bench timber seat",{-3.4F,.49F,3.5F},{1.65F,.10F,.43F},b.wood);
            for(float x:{-4.0F,-2.8F})b.box("Bench grounded supports",{x,.275F,3.5F},{.12F,.40F,.35F},b.metal);}
    }else{
        constexpr float front=2.1F,back=-5.3F;
        b.box("Clinic continuous level foundation",{0,.04F,-1.6F},{10.2F,.08F,7.4F},b.foundation);
        // Clinic windows sit high for patient privacy; waiting room has broad front light.
        auto start=b.d.objects.size();b.facade(5.0F,front,.08F,3.35F,{{-.95F,1.35F,.85F,2.55F},{.95F,1.35F,.85F,2.55F}},true);b.turn(start,-2.6F,0,0);
        b.box("Clinic front right wall",{4.13F,1.715F,front},{1.94F,3.27F,.22F},b.wall);
        b.box("Clinic recessed porch beam",{1.55F,2.99F,front},{3.10F,.72F,.22F},b.wall);
        start=b.d.objects.size();b.facade(3.10F,1.15F,.08F,2.63F,{{.30F,1.8F,.08F,2.38F,true}});b.turn(start,1.55F,0,0);
        for(float x:{.03F,3.07F})b.box("Clinic entry recess side reveal",{x,1.36F,1.62F},{.22F,2.56F,1.04F},b.wood);
        b.side(-5.01F,-1.6F,7.22F,3.35F,{{-1.8F,1.6F,1.6F,2.65F},{1.7F,1.6F,1.6F,2.65F}},true);
        b.side(5.01F,-1.6F,7.22F,3.35F,{{-1.8F,1.5F,1.6F,2.65F},{1.7F,1.5F,1.6F,2.65F}},true);
        b.rear(10.2F,back,3.35F,{{-3.65F,1.0F,.08F,2.25F,true},{0,1.3F,1.75F,2.65F},{3.6F,1.3F,1.75F,2.65F}},true);
        b.box("Clinic gently raised low roof",{0,3.40F,-1.6F},{10.75F,.18F,7.95F},b.roof);
        // Four continuous parapet rims protect a shallow functional roof, not a tall box.
        for(float x:{-5.30F,5.30F})b.box("Clinic side roof coping",{x,3.54F,-1.6F},{.22F,.16F,7.64F},b.trim);
        for(float z:{2.33F,-5.53F})b.box("Clinic front rear roof coping",{0,3.54F,z},{10.82F,.16F,.22F},b.trim);
        b.box("Clinic broad arrival canopy",{1.5F,2.83F,2.91F},{5.65F,.18F,1.92F},b.roof);
        b.box("Canopy warm soffit",{1.5F,2.73F,2.91F},{5.5F,.035F,1.78F},b.wood);
        for(float x:{-1.18F,4.18F})b.box("Canopy columns grounded outside arrival",{x,1.41F,3.72F},{.22F,2.66F,.22F},b.trim);
        b.box("Entry continuous level landing",{1.85F,.065F,2.32F},{3.9F,.03F,.44F},b.paving);
        b.box("Clinic name sign fascia",{1.5F,2.92F,3.882F},{3.45F,.34F,.035F},b.equipment).face_materials[0]=b.sign;
        b.box("Clinic entrance downlight",{1.85F,2.6925F,2.10F},{1.10F,.04F,.13F},b.lamp);
        b.box("Clinic arrival information board",{4.10F,1.56F,2.212F},{.72F,.65F,.04F},b.equipment).face_materials[0]=b.sign;
        b.box("Clinic wall mailbox",{3.43F,1.00F,2.27F},{.34F,.28F,.15F},b.trim);
        b.box("Clinic mail slot",{3.43F,1.07F,2.35F},{.25F,.02F,.016F},b.metal);
        b.box("Rear staff service paving",{.2525F,.065F,-6.3925F},{12.605F,.03F,2.185F},b.paving);
        b.box("East public to rear service passage",{5.88F,.065F,-1.38F},{1.35F,.03F,7.84F},b.paving);
        b.service(-1.6F,-5.91F,-5.42F);b.service(1.5F,-5.91F,-5.42F);
        b.drain(-5.25F,-5.55F,3.5F);b.drain(5.25F,2.32F,3.5F);
        if(!far){
            b.box("Clinic roof ventilation curb",{3.35F,3.59F,-3.45F},{.65F,.20F,.65F},b.foundation);
            b.box("Clinic weather hood on curb",{3.35F,3.81F,-3.45F},{.78F,.24F,.78F},b.equipment);
            b.box("Waiting bench timber seat",{-3.55F,.50F,3.15F},{1.85F,.10F,.46F},b.wood);
            for(float x:{-4.24F,-2.86F})b.box("Waiting bench grounded legs",{x,.285F,3.15F},{.13F,.41F,.38F},b.metal);
            b.box("Waiting bench supported back",{-3.55F,.83F,2.97F},{1.85F,.52F,.08F},b.wood);
        }
    }
    // Actual modest interior fittings behind the architectural glass; no photographic backplates.
    if(slot==24){
        for(float z:{.05F,-2.70F}){
            b.box("Studio drafting table top",{-2.1F,.82F,z},{2.35F,.09F,1.15F},b.wood);
            for(float x:{-3.02F,-1.18F})b.box("Drafting table trestle support",{x,.43F,z},{.10F,.70F,.91F},b.metal);
            if(!far){b.box("Drafting table rolled drawing",{-1.65F,.91F,z},{.65F,.065F,.44F},b.equipment);
                b.box("Studio chair seat",{-2.1F,.47F,z-.94F},{.48F,.08F,.46F},b.trim);
                b.box("Studio chair supporting pedestal",{-2.1F,.255F,z-.94F},{.12F,.35F,.12F},b.metal);
                b.box("Studio chair backrest",{-2.1F,.79F,z-1.12F},{.48F,.58F,.07F},b.trim);}
        }
        b.box("Studio ceiling linear work light",{-2.1F,3.49F,-1.55F},{.15F,.06F,3.70F},b.lamp);
        for(float z:{-3.0F,0.F}){const float roof_bottom=4.12F-(z+1.25F)*1.2F/7.1F;
            b.box("Studio lamp roof suspension",{-2.1F,(3.52F+roof_bottom)/2,z},{.024F,roof_bottom-3.52F,.024F},b.metal);}
        b.box("Studio rear sample shelving grounded",{-1.9F,1.13F,-4.43F},{2.5F,2.10F,.40F},b.wood);
        b.box("Entrance wing lobby side partition",{1.05F,1.39F,-1.0F},{.12F,2.62F,3.40F},b.wall);
        b.box("Lobby ceiling light",{2.6F,3.04F,-.55F},{.65F,.055F,.40F},b.lamp);
    }else{
        b.box("Clinic reception supported counter",{.75F,.58F,-.95F},{2.8F,1.0F,.70F},b.wood);
        b.box("Clinic reception countertop",{.75F,1.12F,-.95F},{2.9F,.08F,.80F},b.equipment);
        b.box("Clinic reception rear partition",{.7F,1.58F,-2.30F},{5.9F,3.0F,.13F},b.wall);
        b.box("Clinic waiting ceiling light",{-2.7F,3.2825F,-.1F},{1.3F,.055F,.40F},b.lamp);
        b.box("Clinic reception ceiling light",{1.4F,3.2825F,-.1F},{1.3F,.055F,.40F},b.lamp);
        b.box("Waiting indoor bench seat",{-3.7F,.50F,-.55F},{1.8F,.12F,.54F},b.wood);
        for(float x:{-4.3F,-3.1F})b.box("Waiting indoor bench supports",{x,.26F,-.55F},{.12F,.36F,.40F},b.metal);
    }
    b.palette();return b.d;
}
}
AssetDocument document(std::size_t slot){return make(slot,false);}
AssetDocument distant_document(const AssetDocument& source){
    const int slot=index(source);if(slot<0)return source;
    auto result=make(static_cast<std::size_t>(slot),true);result.materials=source.materials;
    result.id=source.id;result.revision=source.revision;result.name=source.name;result.provenance=source.provenance;
    result.growable=source.growable;result.transform=source.transform;result.appearances.clear();return result;
}
}
