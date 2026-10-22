#include "engine/assets/photo_house_0.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace metroplex::assets::photo_house_0 {
// References: overall Japanese treatment 0000-v1 and roof/front-entry/visible-left
// detail images inspected 2026-10-16. These generated references guide surface
// detail, not new massing or circulation. Dimensions, hidden elevations and the
// retained right-side entrance remain authored game-scale assumptions.
// +Z faces the street; roofs have their ridgelines along X.
AssetDocument document() {
    AssetDocument d;d.id=id();d.name="Shirakabe Kawara House";
    d.provenance="Metroplex photo kawara v2; user front photo inspected 2026-10-08; original editable geometry; Japanese reference detail refinement 2026-10-16; pass2 diffuse plaster and curtain-backed glazing; assumed dimensions and hidden elevations";
    d.growable={true,GrowableBuildingUse::Residential,GrowableBuildingDensity::Low,1,
        lot_width,lot_depth,lot_width,1,1,"japan"};
    const auto material=[&](const char* name,const char* texture,std::array<float,4> color,float rough=.8F) {
        const auto slot=static_cast<std::uint16_t>(d.materials.size());
        d.materials.push_back({name,texture,.03F,rough,0,color,2.F});return slot;
    };
    // The grey mortar photograph multiplied white pigment into grey concrete.
    // Author matte limewash directly; retain the photograph on paving/plinths.
    const auto wall=material("Warm white lime plaster","",{.83F,.825F,.79F,1},.92F);
    const auto wood=material("Dark stained structural timber","",{.18F,.125F,.085F,1});
    const auto board=material("Vertical timber boarding","japan_house_refine_door_oak_v01",{.34F,.28F,.21F,1});
    const auto tile=material("Glazed silver charcoal kawara","",{.22F,.25F,.28F,1},.74F);
    d.materials[tile].reflectivity=.07F;
    // Use the existing renderer's explicit clear-glazing contract, rather than
    // opaque blue paint hiding the authored curtains. No emission is added.
    const auto glass=material("Reference clear glazing","",{.88F,.92F,.90F,1},.25F);
    d.materials[glass].reflectivity=.25F;
    const auto curtain=material("Warm interior curtains","",{.76F,.75F,.69F,1});
    const auto concrete=material("Concrete plinth and paving","wall_mortar_light_01",{.73F,.74F,.70F,1});
    const auto gravel=material("Dark garden gravel","ground_gravel_mixed_01",{.33F,.34F,.30F,1});
    const auto metal=material("Dark rainwater and equipment metal","",{.12F,.14F,.14F,1},.5F);
    const auto enamel=material("Service equipment enamel","",{.70F,.70F,.62F,1});
    const auto leaf=material("Garden tree leaves","",{.39F,.48F,.16F,1});
    const auto light=material("Entrance warm lamp","",{1.F,.76F,.43F,1});
    d.materials[light].emission=.65F;
    const auto tile_surface=material("Kawara ceramic course surface","roof_kawara_weathered_japan_02",{.95F,.97F,1.F,1},.40F);
    // The source image contains roughly 7.5 courses across each repeat;
    // 2.1m brings its period close to the retained .28m physical courses.
    d.materials[tile_surface].texture_scale_m=2.10F;
    d.materials[tile_surface].roughness=.80F;
    d.materials[tile_surface].reflectivity=.055F;
    const auto tile_relief=material("Domestic subdued ceramic overlaps","",{.11F,.135F,.16F,1},.84F);
    d.materials[tile_relief].reflectivity=.035F;
    const auto edge_wood=material("Worn timber edges","",{.24F,.18F,.125F,1});
    const auto mailbox=material("Oxide red domestic post box","",{.34F,.055F,.04F,1},.62F);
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
        box("Side curtain backing",{p[0]-sign*.07F,p[1],p[2]},
            {.025F,height-.08F,p[3]-.08F},curtain);
        for(float z:{p[2]-p[3]*.5F,p[2]+p[3]*.5F})box("Side sash jamb",{p[0]+sign*.08F,p[1],z},{.14F,height+.05F,.05F},wood);
        for(float y:{p[1]-height*.5F,p[1]+height*.5F})box("Side sash rail",{p[0]+sign*.08F,y,p[2]},{.14F,.05F,p[3]+.05F},wood);
    }
    // Low timber wainscot stops at the ground-floor doors and entrance.
    for(const auto span:std::array<std::array<float,2>,4>{{{1.05F,2.66F},{3.91F,2.16F},{-4.9F,.16F},{-2.77F,.42F}}})
        box("Front timber wainscot",{span[0],.95F,2.92F},{span[1],.84F,.055F},board);
    shell("Left timber wainscot",-4.F,2.9F,.53F,1.37F,-4.99F,true,
        {{-1.7F,1.5F,1.20F,.17F}},board);
    shell("Rear timber wainscot",-5.F,5.F,.53F,1.37F,-3.99F,false,
        {{-2.7F,1.5F,1.30F,.07F}},board);
    // Narrow applied battens create board rhythm without duplicating wall cores.
    for(const auto span:std::array<std::array<float,2>,4>{{{1.05F,2.66F},{3.91F,2.16F},{-4.9F,.16F},{-2.77F,.42F}}}) {
        for(float x=span[0]-span[1]*.5F+.08F;x<span[0]+span[1]*.5F-.04F;x+=.16F)
            box("Domestic front boarding joint",{x,.95F,2.956F},{.012F,.80F,.012F},wood);
        box("Domestic front wainscot cap",{span[0],1.345F,2.965F},{span[1],.055F,.075F},edge_wood);
    }
    for(float z=-3.91F;z<2.86F;z+=.16F) {
        const float top=z>-2.47F && z<-.93F?1.185F:1.34F;
        box("Domestic side boarding joint",{-5.087F,(.55F+top)*.5F,z},{.012F,top-.55F,.012F},wood);
    }
    for(const auto span:std::array<std::array<float,2>,3>{{{-3.26F,1.48F},{-1.7F,1.5F},{1.01F,3.78F}}})
        box("Domestic left wainscot cap",{-5.09F,span[0]==-1.7F?1.175F:1.345F,span[0]},
            {.08F,.05F,span[1]},edge_wood);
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
    // A closed paper/frosted backing keeps the circular grille readable even
    // when tiny life-detail layers are omitted; no extra cylinder is needed.
    disc.face_materials.fill(curtain);
    for(int i=0;i<32;++i) {
        const float a=6.2831853F*(float(i)+.5F)/32;
        auto& o=box("Round window timber ring",{cx+r*std::cos(a),cy+r*std::sin(a),2.925F},{.046F,.119F,.10F},wood);
        o.rotation_degrees[2]=a*57.29578F;
    }
    // Each grille member ends inside the circular ring, preserving the aperture.
    for(int i=-2;i<=2;++i) {
        const float off=float(i)*.175F;
        const float chord=2*std::sqrt(.515F*.515F-off*off);
        box("Domestic round aperture vertical grille",{cx+off,cy,2.87F},{.025F,chord,.035F},wood);
        box("Domestic round aperture horizontal grille",{cx,cy+off,2.875F},{chord,.025F,.035F},wood);
    }
    // Lower roof wraps a broad single-storey volume. Two smaller upper volumes
    // rise out of it, the right one 500mm taller and 1.1m farther forward.
    shell("Left upper front",-4.8F,1.35F,3.55F,6.30F,.55F,false,
        {{-3.F,.88F,4.55F,1.02F},{-1.7F,.88F,4.55F,1.02F},{-.4F,.88F,4.55F,1.02F}},wall);
    for(float x:{-3.F,-1.7F,-.4F})window("Upper small sash",x,5.06F,.54F,.88F,1.02F,1);
    shell("Right upper front",1.35F,4.8F,3.55F,6.80F,1.65F,false,{{3.05F,2.18F,4.48F,1.82F}},wall);
    window("Balcony sliding doors",3.05F,5.39F,1.64F,2.18F,1.82F,2);
    auto& paper_rails=box("Domestic balcony shoji paper rails",{2.53F,4.90F,1.60F},{.90F,.018F,.014F},edge_wood);
    paper_rails.array_count[1]=3;paper_rails.array_spacing[1]=.45F;
    auto& paper_stiles=box("Domestic balcony shoji paper stiles",{2.38F,5.39F,1.60F},{.018F,1.68F,.014F},edge_wood);
    paper_stiles.array_count[0]=2;paper_stiles.array_spacing[0]=.30F;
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
    for(float x:{1.44F,4.71F}) {
        for(float y:{4.48F,5.20F})box("Balcony side rail",{x,y,2.05F},{.075F,.08F,.75F},wood);
        for(float z:{1.84F,2.10F})box("Domestic balcony side baluster",{x,4.84F,z},{.055F,.68F,.055F},wood);
    }
    box("Domestic balcony floor edge",{3.075F,4.27F,2.42F},{3.51F,.18F,.08F},edge_wood);
    for(float x:{1.68F,4.47F}) {
        auto& brace=box("Domestic balcony diagonal bracket",{x,4.11F,1.99F},{.10F,.10F,.54F},wood);
        brace.rotation_degrees[0]=-30.F;
    }
    // Continuous roof beds carry the repeated convex tile rolls. All cylinders
    // follow the actual slope; row joints are shared arrays, never flat decals.
    const auto roof=[&](std::string name,float x,float z,float width,float depth,float eave,float rise) {
        const float half=depth*.5F,len=std::sqrt(half*half+rise*rise),angle=std::atan2(rise,half)*57.29578F;
        for(float side:{-1.F,1.F}) {
            auto& bed=box(name+" roof bed",{x,eave+rise*.5F,z+side*half*.5F},{width,.105F,len},tile_surface);
            bed.rotation_degrees[0]=side*angle;
            auto& soffit=box(name+" timber soffit",{x,eave+rise*.5F-.09F,z+side*half*.5F},{width-.08F,.07F,len-.06F},wood);
            soffit.rotation_degrees[0]=side*angle;
            auto& rolls=cylinder("Domestic "+name+" convex tile rolls",{x-width*.5F+.13F,eave+rise*.5F+.057F,z+side*half*.5F},.045F,len,tile_relief);
            rolls.segments=6;
            rolls.rotation_degrees[0]=90.F+side*angle;
            rolls.array_count[0]=static_cast<std::uint32_t>(std::floor(width/.28F));rolls.array_spacing[0]=.28F;
            // Physical course spacing stays consistent on all three roof sizes.
            const int courses=static_cast<int>(std::ceil(len/.28F));
            for(int row=1;row<courses;++row) {
                const float t=float(row)/float(courses);
                auto& lip=box("Domestic "+name+" tile row lips",{x,eave+rise*(1-t)+.056F,z+side*half*t},{width,.008F,.025F},tile_relief);
                lip.rotation_degrees[0]=side*angle;
            }
            for(float end:{-1.F,1.F}) {
                auto& rake=box(name+" rake fascia",{x+end*(width*.5F-.04F),eave+rise*.5F-.055F,z+side*half*.5F},
                    {.12F,.16F,len+.06F},wood);
                rake.rotation_degrees[0]=side*angle;
                auto& verge=box("Domestic "+name+" ceramic verge",{x+end*(width*.5F-.05F),eave+rise*.5F+.07F,z+side*half*.5F},
                    {.14F,.055F,len},tile);
                verge.rotation_degrees[0]=side*angle;
            }
            const auto tails=static_cast<std::uint32_t>(std::floor((width-.24F)/.56F));
            auto& tail=box("Domestic "+name+" exposed rafter tails",{x-width*.5F+.18F,eave-.12F,z+side*(half-.15F)},
                {.07F,.11F,.32F},edge_wood);
            tail.array_count[0]=tails;tail.array_spacing[0]=.56F;
            box(name+" eave fascia",{x,eave-.07F,z+side*half},{width,.17F,.11F},wood);
            box(name+" gutter",{x,eave-.095F,z+side*(half+.085F)},{width+.06F,.10F,.105F},metal);
        }
        box(name+" ridge base",{x,eave+rise+.10F,z},{width,.16F,.23F},tile);
        auto& cap=cylinder(name+" rounded ridge cap",{x,eave+rise+.20F,z},.20F,width,tile);cap.rotation_degrees[2]=90;
        const auto collars=static_cast<std::uint32_t>(std::floor((width-.20F)/.55F));
        auto& collar=cylinder("Domestic "+name+" ridge collar seams",{x-width*.5F+.24F,eave+rise+.20F,z},.225F,.025F,tile);
        collar.segments=6;collar.rotation_degrees[2]=90;
        collar.array_count[0]=collars;collar.array_spacing[0]=.55F;
        for(float end:{-1.F,1.F}) {
            box(name+" ridge end plinth",{x+end*(width*.5F-.08F),eave+rise+.13F,z},{.13F,.15F,.34F},tile);
            auto& finial=cylinder("Domestic "+name+" ridge end disk",{x+end*(width*.5F-.08F),eave+rise+.23F,z},.32F,.085F,tile);
            finial.rotation_degrees[2]=90;
        }
        // Side gable infill uses small stair steps buried inside the roof bed.
        const float wall_width=name=="Lower broad"?10.F:name=="Left upper"?6.15F:3.45F;
        const float wall_center=name=="Left upper"?-1.725F:x;
        // Keep all plaster bands buried inside the roof bed.
        // Midpoint widths and the existing .04m downward offset keep the
        // tops below its centreline: rise/32 <= .03875m on these three roofs.
        for(float end:{-1.F,1.F})for(int i=0;i<16;++i) {
            const float h=rise/16,yy=eave+h*(float(i)+.5F),dd=depth*(1-(float(i)+.5F)/16);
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
    box("Domestic door pull",{4.71F,1.55F,2.38F},{.035F,.32F,.035F},metal);
    for(float y:{1.41F,1.69F})box("Domestic door pull mounting foot",{4.68F,y,2.38F},{.06F,.035F,.035F},metal);
    // Fine entry stiles remain on the recessed door, clear of the 1.22m landing.
    for(float z=1.43F;z<2.55F;z+=.12F)
        box("Domestic side door stile",{4.666F,1.63F,z},{.025F,2.10F,.025F},wood);
    box("Domestic entry intercom",{4.45F,1.58F,2.94F},{.12F,.18F,.06F},metal);
    box("Entry wall lamp",{2.85F,1.10F,2.99F},{.24F,.35F,.11F},light);
    // Visible-left reference supports these small domestic services; their
    // exact placement is authored. Equipment stays outside the side aperture.
    box("Domestic side electricity meter",{-5.12F,1.92F,2.22F},{.20F,.37F,.30F},enamel);
    box("Domestic meter wall bracket",{-5.015F,1.92F,2.22F},{.06F,.22F,.20F},metal);
    box("Domestic meter reading inset",{-5.225F,1.96F,2.22F},{.015F,.12F,.18F},glass);
    cylinder("Domestic meter connected conduit",{-5.12F,2.80F,2.22F},.035F,1.39F,metal);
    for(float y:{2.30F,3.25F})box("Domestic meter conduit wall clamp",{-5.065F,y,2.22F},{.15F,.025F,.06F},metal);
    cylinder("Domestic side gas meter",{-5.17F,.81F,2.22F},.20F,.35F,enamel);
    box("Domestic gas meter wall bracket",{-5.075F,.81F,2.22F},{.17F,.12F,.12F},metal);
    box("Domestic gas meter pipe header",{-5.12F,.96F,2.22F},{.035F,.035F,.312F},enamel);
    for(float z:{2.08F,2.36F}) {
        cylinder("Domestic gas connection",{-5.12F,.55F,z},.032F,.82F,enamel);
        box("Domestic gas pipe return",{-5.07F,.96F,z},{.13F,.035F,.035F},enamel);
    }
    box("Domestic household post box",{4.27F,1.10F,3.06F},{.51F,.35F,.22F},mailbox);
    box("Domestic household letter slot",{4.27F,1.17F,3.177F},{.31F,.035F,.015F},metal);
    box("Domestic lattice frame weather cap",{-1.68F,3.065F,3.16F},{2.49F,.05F,.47F},edge_wood);
    box("Domestic unlettered nameplate",{-.38F,2.19F,2.925F},{.18F,.47F,.055F},board);
    box("Domestic plinth ventilation recess",{.98F,.28F,2.91F},{.48F,.16F,.025F},metal);
    auto& vent=box("Domestic plinth vent bars",{.78F,.28F,2.93F},{.018F,.15F,.018F},enamel);
    vent.array_count[0]=9;vent.array_spacing[0]=.05F;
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
    // Slot-0-only editable repetition packing. Keep material, shape, naming
    // and expanded instances intact while staying below the 512 object limit.
    // Arrays are translated in document axes, as in asset_preview::object_point.
    const auto close=[](float a,float b){return std::abs(a-b)<.00001F;};
    std::size_t previous_count=0;
    do {
    previous_count=d.objects.size();
    for(std::size_t i=0;i<d.objects.size();++i)for(std::size_t j=i+1;j<d.objects.size();) {
        auto& a=d.objects[i];const auto& b=d.objects[j];bool merged=false;
        const bool match=a.name==b.name && a.kind==b.kind &&
            a.dimensions==b.dimensions && a.rotation_degrees==b.rotation_degrees &&
            a.face_materials==b.face_materials && a.segments==b.segments;
        if(match)for(unsigned axis=0;axis<3 && !merged;++axis) {
            bool aligned=true;
            for(unsigned k=0;k<3;++k)if(k!=axis)
                aligned=aligned && close(a.position[k],b.position[k]) &&
                    a.array_count[k]==b.array_count[k] &&
                    (a.array_count[k]==1 || a.array_spacing[k]==b.array_spacing[k]);
            if(!aligned || a.array_count[axis]+b.array_count[axis]>64)continue;
            const float step=a.array_count[axis]>1?a.array_spacing[axis]:
                b.array_count[axis]>1?b.array_spacing[axis]:std::abs(a.position[axis]-b.position[axis]);
            if(step<.001F || (a.array_count[axis]>1 && b.array_count[axis]>1 &&
                a.array_spacing[axis]!=b.array_spacing[axis]))continue;
            if(close(a.position[axis]+step*static_cast<float>(a.array_count[axis]),b.position[axis]) ||
               close(b.position[axis]+step*static_cast<float>(b.array_count[axis]),a.position[axis])) {
                a.position[axis]=std::min(a.position[axis],b.position[axis]);
                a.array_spacing[axis]=step;a.array_count[axis]+=b.array_count[axis];merged=true;
            }
        }
        if(merged)d.objects.erase(d.objects.begin()+static_cast<std::ptrdiff_t>(j));else ++j;
    }
    }while(d.objects.size()!=previous_count);
    for(std::size_t i=0;i<d.objects.size();++i)d.objects[i].id=static_cast<std::uint32_t>(i+1);
    return d;
}
AssetDocument distant_document(const AssetDocument& source) {
    auto d=source;
    // Far has solid interior cores instead of separate curtains; use a closed
    // neutral window composite there rather than transparent holes or glow.
    for(auto& m:d.materials)if(m.name=="Reference clear glazing") {
        m.name="Far curtain backed glazing";m.base_color={.48F,.49F,.46F,1};
        m.roughness=.58F;m.reflectivity=.10F;
    }
    std::erase_if(d.objects,[](const auto& o) {
        const auto& n=o.name;
        if(n.starts_with("Domestic "))return true;
        return !(n=="Complete gravel site" || n=="Open two car concrete forecourt" ||
            n=="Separate entry approach" || n=="Foundation" || n.starts_with("Entry ") ||
            n=="Recessed side timber door" || n=="Front plaster infill" ||
            n=="Left upper front" || n=="Right upper front" || n=="Upper step return" ||
            n=="Front timber wainscot" || n=="Front structural post" || n=="Front timber beam" ||
            n=="Upper timber post" || n.starts_with("Upper left timber") || n.starts_with("Upper right timber") ||
            n=="Balcony structural post" || n=="Balcony supported floor" || n=="Balcony front rail" ||
            n=="Round window glass" || n.ends_with(" glass") || n.ends_with(" rail") ||
            n.ends_with(" roof bed") || n.ends_with(" ridge base") || n.ends_with(" rounded ridge cap") ||
            n.ends_with(" eave fascia") || n.ends_with(" rake fascia") || n.ends_with(" ridge end plinth") || n.ends_with(" gable infill") ||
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
} // namespace metroplex::assets::photo_house_0
