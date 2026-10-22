#include "engine/assets/first4_baseline/photo_house_0.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace metroplex::assets::first4_baseline_house {
// Reference: user-supplied front photograph, inspected 2026-10-08. Dimensions,
// rear/side openings and service positions are authored game-scale assumptions.
// +Z faces the street; roofs have their ridgelines along X.
AssetDocument document() {
    AssetDocument d;d.id=id();d.name="Shirakabe Kawara House";
    d.provenance="Metroplex photo kawara v2; user front photo inspected 2026-10-08; original editable geometry; assumed dimensions and hidden elevations";
    d.growable={true,GrowableBuildingUse::Residential,GrowableBuildingDensity::Low,1,
        lot_width,lot_depth,lot_width,1,1,"japan"};
    const auto material=[&](const char* name,const char* texture,std::array<float,4> color,float rough=.8F) {
        const auto slot=static_cast<std::uint16_t>(d.materials.size());
        d.materials.push_back({name,texture,.03F,rough,0,color,2.F});return slot;
    };
    const auto wall=material("Warm white lime plaster","wall_mortar_light_01",{.94F,.90F,.80F,1});
    const auto wood=material("Dark stained structural timber","",{.16F,.085F,.046F,1});
    const auto board=material("Vertical timber boarding","japan_house_refine_door_oak_v01",{.28F,.18F,.11F,1});
    const auto tile=material("Glazed silver charcoal kawara","",{.12F,.15F,.18F,1},.38F);
    d.materials[tile].reflectivity=.18F;
    const auto glass=material("Recessed blue grey glass","",{.24F,.32F,.34F,1},.22F);
    d.materials[glass].reflectivity=.25F;
    const auto curtain=material("Warm interior curtains","",{.50F,.48F,.40F,1});
    const auto concrete=material("Concrete plinth and paving","wall_mortar_light_01",{.73F,.74F,.70F,1});
    const auto gravel=material("Dark garden gravel","ground_gravel_mixed_01",{.33F,.34F,.30F,1});
    const auto metal=material("Dark rainwater and equipment metal","",{.12F,.14F,.14F,1},.5F);
    const auto enamel=material("Service equipment enamel","",{.70F,.70F,.62F,1});
    const auto leaf=material("Garden tree leaves","",{.39F,.48F,.16F,1});
    const auto light=material("Entrance warm lamp","",{1.F,.76F,.43F,1});
    d.materials[light].emission=.65F;
    const auto tile_surface=material("Kawara ceramic course surface","roof_kawara_weathered_japan_02",{.95F,.97F,1.F,1},.40F);
    d.materials[tile_surface].texture_scale_m=1.68F;
    d.materials[tile_surface].reflectivity=.18F;
    const auto box=[&](std::string name,std::array<float,3> p,std::array<float,3> size,std::uint16_t slot)->AssetObject& {
        AssetObject o;o.id=static_cast<std::uint32_t>(d.objects.size()+1);o.name=std::move(name);
        o.position=p;o.dimensions=size;o.face_materials.fill(slot);d.objects.push_back(std::move(o));return d.objects.back();
    };
    const auto cylinder=[&](std::string name,std::array<float,3> p,float diameter,float length,std::uint16_t slot)->AssetObject& {
        auto& o=box(std::move(name),p,{diameter,length,diameter},slot);
        o.kind=AssetObjectKind::Cylinder;o.segments=8;return o;
    };
    box("Complete gravel site",{0,.035F,0},{12.56F,.07F,13.76F},gravel);
    box("Open two car concrete forecourt",{-1.95F,.09F,4.80F},{7.7F,.04F,3.90F},concrete);
    box("Separate entry approach",{5.36F,.09F,4.87F},{1.22F,.04F,3.84F},concrete);
    for(float x:{-4.F,.1F})box("Domestic paving expansion joint",{x,.112F,4.8F},{.025F,.004F,3.9F},gravel);
    box("Foundation",{0,.29F,-.55F},{10.F,.42F,6.9F},concrete);
    box("Ground floor",{0,.515F,-.55F},{9.8F,.03F,6.7F},board);
    box("Upper floor",{0,4.21F,-1.65F},{9.4F,.14F,4.4F},board);
    // Wall strips are split around actual apertures. The circular front opening
    // has its own tessellated surround; no opaque core crosses the glass.
    struct Opening {float x,w,b,h;};
    const auto shell=[&](const char* name,float lo,float hi,float bottom,float top,float fixed,bool side,
        std::initializer_list<Opening> holes,std::uint16_t slot) {
        std::vector<float> xs{lo,hi},ys{bottom,top};
        for(auto h:holes){xs.push_back(h.x-h.w*.5F);xs.push_back(h.x+h.w*.5F);ys.push_back(h.b);ys.push_back(h.b+h.h);}
        std::sort(xs.begin(),xs.end());xs.erase(std::unique(xs.begin(),xs.end()),xs.end());
        std::sort(ys.begin(),ys.end());ys.erase(std::unique(ys.begin(),ys.end()),ys.end());
        for(std::size_t i=1;i<xs.size();++i)for(std::size_t j=1;j<ys.size();++j) {
            const float x=(xs[i-1]+xs[i])*.5F,y=(ys[j-1]+ys[j])*.5F;
            bool hole=false;for(auto h:holes)hole|=x>h.x-h.w*.5F && x<h.x+h.w*.5F && y>h.b && y<h.b+h.h;
            if(!hole)box(name,side?std::array<float,3>{fixed,y,x}:std::array<float,3>{x,y,fixed},
                side?std::array<float,3>{.18F,ys[j]-ys[j-1],xs[i]-xs[i-1]}:
                std::array<float,3>{xs[i]-xs[i-1],ys[j]-ys[j-1],.18F},slot);
        }
    };
    shell("Front plaster infill",-5,5,.53F,3.55F,2.81F,false,
        {{-3.87F,1.65F,.53F,2.24F},{-1.68F,1.90F,.53F,2.24F},{1.05F,2.30F,1.37F,1.40F},{3.91F,1.14F,1.60F,1.14F}},wall);
    // Right entrance is recessed at the side of the front wall.
    shell("Right wall",-3.9F,2.9F,.53F,3.55F,4.91F,true,
        {{1.95F,1.34F,.53F,2.20F},{-2.3F,1.1F,1.45F,.85F}},wall);
    shell("Left wall",-3.9F,2.9F,.53F,3.55F,-4.91F,true,{{-1.7F,1.5F,1.2F,1.2F}},wall);
    shell("Rear wall",-5,5,.53F,3.55F,-3.91F,false,{{-2.7F,1.5F,1.3F,1.0F},{2.4F,1.3F,1.5F,.8F}},wall);
    const auto window=[&](std::string name,float x,float y,float z,float w,float h,int panes,bool back=false) {
        const float out=back?-1.F:1.F;
        box(name+" curtain",{x,y,z-out*.07F},{w-.10F,h-.10F,.025F},curtain);
        box(name+" glass",{x,y,z},{w-.07F,h-.07F,.025F},glass);
        for(float xx:{x-w*.5F,x+w*.5F})box(name+" jamb",{xx,y,z+out*.06F},{.065F,h+.09F,.17F},wood);
        for(float yy:{y-h*.5F,y+h*.5F})box(name+" rail",{x,yy,z+out*.052F},{w+.09F,.065F,.154F},wood);
        if(panes>1) {
            auto& o=box(name+" mullion",{x-w*.5F+w/float(panes),y,z+out*.08F},{.045F,h,.07F},wood);
            o.array_count[0]=static_cast<std::uint32_t>(panes-1);o.array_spacing[0]=w/float(panes);
        }
    };
    window("Left sliding doors",-3.87F,1.65F,2.80F,1.65F,2.24F,2);
    window("Lattice room doors",-1.68F,1.65F,2.80F,1.90F,2.24F,2);
    window("Living room window",1.05F,2.07F,2.80F,2.30F,1.40F,2);
    window("Rear kitchen",-2.7F,1.8F,-3.91F,1.5F,1,2,true);
    window("Rear utility",2.4F,1.9F,-3.91F,1.3F,.8F,2,true);
    for(const auto p:std::array<std::array<float,4>,2>{{{-4.91F,1.8F,-1.7F,1.5F},{4.91F,1.875F,-2.3F,1.1F}}}) {
        const float sign=p[0]>0?1.F:-1.F,height=p[0]>0?.85F:1.2F;
        box("Side recessed glass",{p[0],p[1],p[2]},{.025F,height-.06F,p[3]-.06F},glass);
        for(float z:{p[2]-p[3]*.5F,p[2]+p[3]*.5F})box("Side sash jamb",{p[0]+sign*.08F,p[1],z},{.14F,height+.05F,.05F},wood);
        for(float y:{p[1]-height*.5F,p[1]+height*.5F})box("Side sash rail",{p[0]+sign*.08F,y,p[2]},{.14F,.05F,p[3]+.05F},wood);
    }
    // Low timber wainscot stops at the ground-floor doors and entrance.
    for(const auto span:std::array<std::array<float,2>,4>{{{1.05F,2.66F},{3.91F,2.16F},{-4.9F,.16F},{-2.77F,.42F}}})
        box("Front timber wainscot",{span[0],.95F,2.92F},{span[1],.84F,.055F},board);
    box("Left timber wainscot",{-5.025F,.95F,-.55F},{.055F,.84F,6.9F},board);
    box("Rear timber wainscot",{0,.95F,-4.025F},{10.F,.84F,.055F},board);
    for(float x:{-4.95F,-2.92F,-.55F,2.38F,4.95F})box("Front structural post",{x,2.03F,2.97F},{.15F,3.02F,.19F},wood);
    for(float y:{.53F,1.36F,3.50F})box("Front timber beam",{0,y,2.955F},{10.1F,.13F,.18F},wood);
    // Lattice screen is supported by the plinth and overhead beam; the actual
    // entrance is on its right, so the screen does not obstruct the entry route.
    box("Lattice canopy beam",{-1.68F,2.96F,3.15F},{2.35F,.18F,.38F},wood);
    for(float x:{-2.77F,-.59F})box("Lattice frame post",{x,1.70F,3.15F},{.14F,2.61F,.16F},wood);
    auto& slats=box("Domestic entrance lattice slats",{-2.65F,1.69F,3.20F},{.035F,2.36F,.045F},wood);
    slats.array_count[0]=19;slats.array_spacing[0]=.108F;
    for(float y:{.53F,1.47F,2.80F})box("Lattice cross rail",{-1.68F,y,3.20F},{2.10F,.055F,.06F},wood);
    // Circular aperture: exact circle discretized into narrow vertical infill
    // strips, with a closed annular frame assembled from tangent members.
    constexpr float cx=3.91F,cy=2.17F,r=.57F;
    for(int i=0;i<16;++i) {
        const float a=-r+2*r*float(i)/16,b=-r+2*r*float(i+1)/16;
        const float edge=std::min(std::abs(a),std::abs(b));
        const float hh=std::sqrt(r*r-edge*edge),height=r-hh;
        if(height>.0001F)for(float s:{-1.F,1.F})
            box("Round window plaster surround",{cx+(a+b)*.5F,cy+s*(r+hh)*.5F,2.81F},{b-a,height,.18F},wall);
    }
    auto& disc=cylinder("Round window glass",{cx,cy,2.80F},1.12F,.025F,glass);
    disc.segments=32;disc.rotation_degrees[0]=90;
    for(int i=0;i<32;++i) {
        const float a=6.2831853F*(float(i)+.5F)/32;
        auto& o=box("Round window timber ring",{cx+r*std::cos(a),cy+r*std::sin(a),2.925F},{.046F,.119F,.10F},wood);
        o.rotation_degrees[2]=a*57.29578F;
    }
    box("Round window centre stile",{cx,cy,2.85F},{.025F,1.07F,.035F},wood);
    // Lower roof wraps a broad single-storey volume. Two smaller upper volumes
    // rise out of it, the right one 500mm taller and 1.1m farther forward.
    shell("Left upper front",-4.8F,1.35F,3.55F,6.30F,.55F,false,
        {{-3.F,.88F,4.55F,1.02F},{-1.7F,.88F,4.55F,1.02F},{-.4F,.88F,4.55F,1.02F}},wall);
    for(float x:{-3.F,-1.7F,-.4F})window("Upper small sash",x,5.06F,.54F,.88F,1.02F,1);
    shell("Right upper front",1.35F,4.8F,3.55F,6.80F,1.65F,false,{{3.05F,2.18F,4.48F,1.82F}},wall);
    window("Balcony sliding doors",3.05F,5.39F,1.64F,2.18F,1.82F,2);
    shell("Upper rear",-4.8F,4.8F,3.55F,6.30F,-3.75F,false,{{-2.3F,1.3F,4.8F,.9F},{2.8F,1.3F,4.8F,.9F}},wall);
    for(float x:{-2.3F,2.8F})window("Upper rear sash",x,5.25F,-3.75F,1.3F,.9F,2,true);
    box("Left upper side",{-4.71F,4.925F,-1.60F},{.18F,2.75F,4.3F},wall);
    box("Right upper side",{4.71F,5.175F,-1.05F},{.18F,3.25F,5.4F},wall);
    box("Upper step return",{1.44F,5.175F,1.10F},{.18F,3.25F,1.10F},wall);
    box("Right upper rear header",{3.075F,6.55F,-3.75F},{3.45F,.50F,.18F},wall);
    for(float x:{-4.73F,-3.64F,-2.35F,-1.05F,.22F,1.38F})box("Upper timber post",{x,5.29F,.67F},{.12F,2.10F,.15F},wood);
    for(float y:{4.32F,5.68F,6.26F})box("Upper left timber beam",{-1.72F,y,.655F},{6.20F,.12F,.14F},wood);
    for(float x:{1.44F,4.71F})box("Balcony structural post",{x,5.52F,1.77F},{.16F,2.61F,.18F},wood);
    for(float y:{4.32F,6.72F})box("Upper right timber beam",{3.075F,y,1.755F},{3.44F,.14F,.16F},wood);
    box("Balcony supported floor",{3.075F,4.32F,2.04F},{3.44F,.16F,.73F},wood);
    for(float x:{1.44F,4.71F})box("Balcony floor bracket",{x,4.14F,1.97F},{.14F,.22F,.60F},wood);
    for(float y:{4.48F,5.20F})box("Balcony front rail",{3.075F,y,2.39F},{3.44F,.08F,.085F},wood);
    auto& balusters=box("Balcony timber balusters",{1.58F,4.84F,2.39F},{.055F,.68F,.055F},wood);
    balusters.array_count[0]=15;balusters.array_spacing[0]=.213F;
    for(float x:{1.44F,4.71F})box("Balcony side rail",{x,5.20F,2.05F},{.075F,.08F,.75F},wood);
    // Continuous roof beds carry the repeated convex tile rolls. All cylinders
    // follow the actual slope; row joints are shared arrays, never flat decals.
    const auto roof=[&](std::string name,float x,float z,float width,float depth,float eave,float rise) {
        const float half=depth*.5F,len=std::sqrt(half*half+rise*rise),angle=std::atan2(rise,half)*57.29578F;
        for(float side:{-1.F,1.F}) {
            auto& bed=box(name+" roof bed",{x,eave+rise*.5F,z+side*half*.5F},{width,.105F,len},tile_surface);
            bed.rotation_degrees[0]=side*angle;
            auto& soffit=box(name+" timber soffit",{x,eave+rise*.5F-.09F,z+side*half*.5F},{width-.08F,.07F,len-.06F},wood);
            soffit.rotation_degrees[0]=side*angle;
            auto& rolls=cylinder("Domestic "+name+" convex tile rolls",{x-width*.5F+.13F,eave+rise*.5F+.063F,z+side*half*.5F},.065F,len,tile);
            rolls.rotation_degrees[0]=90.F+side*angle;
            rolls.array_count[0]=static_cast<std::uint32_t>(std::floor(width/.28F));rolls.array_spacing[0]=.28F;
            for(int row=1;row<=10;++row) {
                const float t=float(row)/11;
                box("Domestic "+name+" tile row lips",{x,eave+rise*(1-t)+.063F,z+side*half*t},{width,.012F,.022F},tile);
            }
            box(name+" eave fascia",{x,eave-.07F,z+side*half},{width,.17F,.11F},wood);
            box(name+" gutter",{x,eave-.095F,z+side*(half+.085F)},{width+.06F,.10F,.105F},metal);
        }
        box(name+" ridge base",{x,eave+rise+.10F,z},{width,.16F,.23F},tile);
        auto& cap=cylinder(name+" rounded ridge cap",{x,eave+rise+.20F,z},.20F,width,tile);cap.rotation_degrees[2]=90;
        // Side gable infill uses small stair steps buried inside the roof bed.
        const float wall_width=name=="Lower broad"?10.F:name=="Left upper"?6.15F:3.45F;
        const float wall_center=name=="Left upper"?-1.725F:x;
        for(float end:{-1.F,1.F})for(int i=0;i<8;++i) {
            const float h=rise/8,yy=eave+h*(float(i)+.5F),dd=depth*(1-float(i+1)/9);
            box(name+" gable infill",{wall_center+end*(wall_width*.5F-.09F),yy-.04F,z},{.18F,h,dd},wall);
        }
    };
    roof("Lower broad",0,-.60F,11.30F,8.40F,3.59F,1.24F);
    roof("Left upper",-1.75F,-1.60F,6.75F,5.52F,6.34F,.82F);
    roof("Right upper",3.075F,-1.05F,4.10F,6.60F,6.84F,.95F);
    // Downpipes connect the lower gutters to drainage on the side gravel.
    for(float x:{-5.45F,5.45F})for(float z:{-4.86F,3.66F}) {
        if(x>0 && z>0)continue; // the front gutter falls toward its left outlet
        cylinder("Domestic lower downpipe",{x,1.82F,z},.075F,3.40F,metal);
        box("Domestic gutter outlet",{x,3.49F,z-.04F},{.085F,.15F,.19F},metal);
        box("Domestic rain drain shoe",{x,.15F,z},{.12F,.075F,.25F},metal);
        for(float y:{.55F,1.8F,3.15F})box("Domestic downpipe wall clip",{x,y,z-.15F},{.10F,.035F,.35F},metal);
    }
    for(const auto p:std::array<std::array<float,3>,2>{{{-4.90F,6.22F,1.24F},{4.90F,6.72F,2.34F}}}) {
        cylinder("Domestic upper downpipe",{p[0],(p[1]+3.72F)*.5F,p[2]},.07F,p[1]-3.72F,metal);
        box("Domestic upper gutter outlet",{p[0],p[1],p[2]-.06F},{.10F,.12F,.26F},metal);
    }
    // Recessed right-side entry, usable door threshold and two supported steps.
    box("Entry landing",{5.36F,.31F,2.0F},{1.22F,.44F,1.60F},concrete);
    box("Entry upper step",{5.36F,.24F,3.07F},{1.22F,.30F,.52F},concrete);
    box("Entry lower step",{5.36F,.165F,3.59F},{1.22F,.15F,.52F},concrete);
    box("Recessed side timber door",{4.62F,1.63F,1.96F},{.075F,2.20F,1.21F},board);
    for(float z:{1.30F,2.62F})box("Entry door jamb",{4.78F,1.63F,z},{.26F,2.20F,.08F},wood);
    box("Entry door head",{4.78F,2.77F,1.96F},{.26F,.08F,1.40F},wood);
    box("Domestic door pull",{4.83F,1.55F,2.38F},{.055F,.32F,.025F},metal);
    box("Domestic entry intercom",{4.45F,1.58F,2.94F},{.12F,.18F,.06F},metal);
    box("Entry wall lamp",{2.85F,1.10F,2.99F},{.24F,.35F,.11F},light);
    box("Domestic AC support pad",{-5.52F,.15F,-2.20F},{.55F,.12F,1.0F},concrete);
    box("Domestic AC feet",{-5.52F,.25F,-2.20F},{.38F,.08F,.72F},metal);
    box("Domestic AC condenser",{-5.52F,.58F,-2.20F},{.37F,.58F,.87F},enamel);
    box("Domestic AC grille",{-5.715F,.58F,-2.20F},{.02F,.44F,.68F},metal);
    box("Domestic AC connected duct",{-5.12F,.85F,-2.20F},{.42F,.07F,.07F},enamel);
    box("Domestic rear water heater",{1.F,1.9F,-4.15F},{.52F,.74F,.22F},enamel);
    for(float x:{.86F,1.14F})cylinder("Domestic heater connected pipe",{x,.96F,-4.12F},.035F,1.15F,metal);
    // Front garden and low side fence keep the door route and parking open.
    for(float x:{-6.06F,6.06F}) {
        box("Side boundary base",{x,.22F,-.65F},{.14F,.28F,11.9F},concrete);
        box("Side fence top rail",{x,.98F,-.65F},{.07F,.06F,11.9F},wood);
        auto& posts=box("Domestic side fence pickets",{x,.65F,-6.45F},{.045F,.64F,.045F},wood);
        posts.array_count[2]=50;posts.array_spacing[2]=.236F;
    }
    cylinder("Garden tree trunk",{2.76F,1.15F,4.68F},.10F,2.16F,board);
    for(const auto p:std::array<std::array<float,3>,5>{{{2.76F,2.12F,4.68F},{2.38F,1.72F,4.55F},{3.10F,1.94F,4.74F},{2.73F,2.57F,4.65F},{2.93F,1.46F,4.55F}}}) {
        auto& o=box("Garden tree crown",p,{.72F,.88F,.67F},leaf);o.kind=AssetObjectKind::Sphere;o.segments=8;
    }
    return d;
}
AssetDocument distant_document(const AssetDocument& source) {
    auto d=source;
    std::erase_if(d.objects,[](const auto& o) {
        const auto& n=o.name;
        return !(n=="Complete gravel site" || n=="Open two car concrete forecourt" ||
            n=="Separate entry approach" || n=="Foundation" || n.starts_with("Entry ") ||
            n=="Recessed side timber door" || n=="Front plaster infill" ||
            n=="Left upper front" || n=="Right upper front" || n=="Upper step return" ||
            n=="Front timber wainscot" || n=="Front structural post" || n=="Front timber beam" ||
            n=="Upper timber post" || n.starts_with("Upper left timber") || n.starts_with("Upper right timber") ||
            n=="Balcony structural post" || n=="Balcony supported floor" || n=="Balcony front rail" ||
            n=="Round window glass" || n.ends_with(" glass") || n.ends_with(" rail") ||
            n.ends_with(" roof bed") || n.ends_with(" ridge base") || n.ends_with(" rounded ridge cap") ||
            n.ends_with(" eave fascia") || n.ends_with(" gable infill") ||
            n=="Garden tree trunk" || n=="Garden tree crown" || n=="Side boundary base");
    });
    const auto core=[&](const char* name,std::array<float,3> p,std::array<float,3> size) {
        AssetObject o;o.name=name;o.position=p;o.dimensions=size;o.face_materials.fill(0);d.objects.push_back(o);
    };
    // Closed back/side silhouettes stop behind the front recessed glazing.
    core("Far ground interior",{-.36F,2.04F,-.55F},{9.08F,3.02F,6.36F});
    core("Far right rear interior",{4.54F,2.04F,-1.25F},{.72F,3.02F,4.80F});
    core("Far left upper interior",{-1.725F,4.925F,-1.65F},{6.15F,2.75F,4.10F});
    core("Far right upper interior",{3.075F,5.175F,-1.10F},{3.45F,3.25F,5.18F});
    // Keep the circular opening readable with a single dark disk in Far.
    for(std::size_t i=0;i<d.objects.size();++i)d.objects[i].id=static_cast<std::uint32_t>(i+1);
    return d;
}
} // namespace metroplex::assets::first4_baseline_house
