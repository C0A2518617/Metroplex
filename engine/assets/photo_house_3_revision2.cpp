#include "engine/assets/photo_house_3.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace metroplex::assets::photo_house_3::revision2 {
// Reference: user-supplied dusk/night photograph (contemporary luxury villa
// with deep horizontal eaves, warm wood-paneled soffits, recessed downlights,
// central 2-storey glass atrium, dark slate upper wing, and dark stone privacy
// retaining walls), inspected 2026-10-09. Dimensions, side/rear fenestration,
// and domestic service equipment authored according to docs/make_building.md.
// +Z faces the front street.
AssetDocument document() {
    AssetDocument d;d.id=id();d.name="Modern Eaves Court Villa";
    d.provenance="Metroplex photo modern eaves villa v2; user photo inspected 2026-10-09; docs/make_building.md compliant";
    d.growable={true,GrowableBuildingUse::Residential,GrowableBuildingDensity::Low,1,
        lot_width,lot_depth,lot_width,1,1,"japan"};

    const auto material=[&](const char* name,const char* texture,std::array<float,4> color,float rough=.8F) {
        const auto slot=static_cast<std::uint16_t>(d.materials.size());
        d.materials.push_back({name,texture,.03F,rough,0,color,2.F});return slot;
    };
    const auto dark_stone=material("Dark textured granite privacy wall","granite_brown",{.20F,.21F,.23F,1},.85F);
    const auto light_wall=material("Light sprayed plaster lower wall","wall_sprayed_mortar_japan_02",{.88F,.86F,.82F,1},.80F);
    const auto slate_wall=material("Dark slate upper facade siding","japan_house_refine_siding_charcoal_v01",{.22F,.24F,.27F,1},.70F);
    const auto wood_soffit=material("Warm natural timber eaves soffit","japan_house_refine_door_oak_v01",{.85F,.64F,.38F,1},.60F);
    const auto fascia_metal=material("Thin architectural roof fascia metal","",{.12F,.13F,.15F,1},.40F);
    d.materials[fascia_metal].reflectivity=.20F;
    const auto glass=material("Recessed blue architectural glass","",{.22F,.30F,.34F,1},.15F);
    d.materials[glass].reflectivity=.40F;
    const auto interior_glow=material("Warm glowing evening interior","",{.95F,.88F,.72F,1},.90F);
    const auto paver=material("Precision concrete motor court pavers","wall_mortar_light_01",{.76F,.75F,.73F,1},.85F);
    const auto mulch=material("Dark landscape gravel and mulch","ground_gravel_mixed_01",{.28F,.27F,.25F,1},.90F);
    const auto boulder=material("Natural landscape granite boulder","granite_brown",{.38F,.39F,.40F,1},.85F);
    const auto foliage=material("Japanese garden black pine foliage","",{.22F,.34F,.16F,1},.85F);
    const auto metal_trim=material("Dark architectural aluminum trim","",{.16F,.17F,.18F,1},.50F);
    const auto enamel=material("Domestic service equipment enamel","",{.80F,.80F,.78F,1},.60F);
    const auto warm_light=material("Warm golden recessed LED illumination","",{1.0F,.85F,.52F,1});
    d.materials[warm_light].emission=.95F;
    const auto flat_roof=material("Waterproof concrete roof bed","roof_waterproof_concrete_01",{.48F,.49F,.50F,1},.80F);

    const auto box=[&](std::string name,std::array<float,3> p,std::array<float,3> size,std::uint16_t slot)->AssetObject& {
        AssetObject o;o.id=static_cast<std::uint32_t>(d.objects.size()+1);o.name=std::move(name);
        o.position=p;o.dimensions=size;o.face_materials.fill(slot);d.objects.push_back(std::move(o));return d.objects.back();
    };
    const auto cylinder=[&](std::string name,std::array<float,3> p,float diameter,float length,std::uint16_t slot)->AssetObject& {
        auto& o=box(std::move(name),p,{diameter,length,diameter},slot);
        o.kind=AssetObjectKind::Cylinder;o.segments=8;return o;
    };

    // 1. Lot Ground & Approaches
    box("Site base soil",{0,.02F,0},{14.96F,.04F,12.96F},mulch);
    // Large front motor court / forecourt pavers
    box("Motor court pavement",{0,.06F,3.80F},{8.60F,.04F,5.00F},paver);
    box("Street apron ramp",{0,.03F,6.35F},{8.60F,.02F,.30F},paver);
    // Rear garden terrace
    box("Rear garden terrace",{0,.12F,-5.30F},{9.60F,.12F,1.80F},paver);
    // Left service walkway
    box("Left service walkway",{-6.30F,.08F,-1.20F},{1.60F,.04F,7.40F},paver);
    // Right utility yard
    box("Right utility walkway",{6.30F,.08F,-1.20F},{1.60F,.04F,7.40F},paver);

    // Front left landscape planting bed with natural mulch and boulders
    box("Front landscape mulch bed",{-5.60F,.08F,4.40F},{2.80F,.04F,3.80F},mulch);
    for(const auto p:std::array<std::array<float,3>,2>{{ {-5.8F,.35F,5.1F},{-4.9F,.30F,4.2F} }}) {
        auto& b=box("Landscape granite boulder",p,{1.10F,.55F,.95F},boulder);
        b.kind=AssetObjectKind::Sphere;b.segments=7;
    }
    // Conifer / Black pine tree in front garden bed
    cylinder("Garden pine trunk",{-5.4F,1.40F,3.4F},.22F,2.4F,metal_trim);
    for(const auto p:std::array<std::array<float,3>,3>{{ {-5.4F,2.6F,3.4F},{-5.1F,2.2F,3.7F},{-5.7F,2.0F,3.1F} }}) {
        auto& fol=box("Garden pine foliage cloud",p,{1.20F,.65F,1.10F},foliage);
        fol.kind=AssetObjectKind::Sphere;fol.segments=7;
    }

    // 2. Front Privacy Retaining & Gate Walls (Dark Textured Granite as in photo)
    // Left privacy wall
    box("Left front stone wall",{-5.45F,.68F,3.25F},{3.10F,1.36F,.40F},dark_stone);
    box("Left wall coping",{-5.45F,1.38F,3.25F},{3.18F,.06F,.46F},dark_stone);
    // Right privacy & address wall
    box("Right front stone wall",{5.45F,.68F,3.25F},{3.10F,1.36F,.40F},dark_stone);
    box("Right wall coping",{5.45F,1.38F,3.25F},{3.18F,.06F,.46F},dark_stone);
    // Projected address pier on the right of the motor court
    box("Right address pier",{3.70F,.75F,4.00F},{.80F,1.50F,1.20F},dark_stone);
    box("Address pier coping",{3.70F,1.52F,4.00F},{.88F,.06F,1.28F},dark_stone);
    box("Bronze house nameplate",{3.28F,.95F,4.00F},{.03F,.24F,.45F},metal_trim);
    box("Nameplate light fixture",{3.26F,1.15F,4.00F},{.06F,.05F,.30F},warm_light);

    // Left/Right/Rear site boundary walls
    box("Left boundary wall",{-7.35F,.70F,-1.20F},{.25F,1.40F,10.2F},dark_stone);
    box("Right boundary wall",{7.35F,.70F,-1.20F},{.25F,1.40F,10.2F},dark_stone);
    box("Rear boundary wall",{0,.70F,-6.35F},{14.8F,1.40F,.25F},dark_stone);

    // 3. Plinth & Foundations
    box("Main building foundation plinth",{0,.20F,-1.40F},{13.6F,.36F,7.2F},paver);
    box("Ground floor base slab",{0,.40F,-1.40F},{13.4F,.08F,7.0F},paver);
    box("Upper floor intermediate slab",{4.4F,3.48F,-1.40F},{4.8F,.16F,6.6F},light_wall);

    // 4. Wall Openings Helper
    struct Hole {float pos,width,bottom,height;};
    const auto wall_with_openings=[&](const char* name,float lo,float hi,float bottom,float top,float fixed,bool side,
        std::vector<Hole> holes,std::uint16_t slot) {
        std::sort(holes.begin(),holes.end(),[](const auto& a,const auto& b){return a.pos<b.pos;});
        float curr=lo;
        for(const auto& h:holes) {
            const float left=h.pos-h.width*.5F;
            const float right=h.pos+h.width*.5F;
            if(left>curr+.01F) {
                const float pier_w=left-curr;
                const float pier_center=(curr+left)*.5F;
                box(name,side?std::array<float,3>{fixed,(bottom+top)*.5F,pier_center}:
                    std::array<float,3>{pier_center,(bottom+top)*.5F,fixed},
                    side?std::array<float,3>{.22F,top-bottom,pier_w}:
                    std::array<float,3>{pier_w,top-bottom,.22F},slot);
            }
            if(h.bottom>bottom+.01F) {
                const float spandrel_h=h.bottom-bottom;
                box(name,side?std::array<float,3>{fixed,(bottom+h.bottom)*.5F,h.pos}:
                    std::array<float,3>{h.pos,(bottom+h.bottom)*.5F,fixed},
                    side?std::array<float,3>{.22F,spandrel_h,h.width}:
                    std::array<float,3>{h.width,spandrel_h,.22F},slot);
            }
            const float h_top=h.bottom+h.height;
            if(top>h_top+.01F) {
                const float spandrel_h=top-h_top;
                box(name,side?std::array<float,3>{fixed,(h_top+top)*.5F,h.pos}:
                    std::array<float,3>{h.pos,(h_top+top)*.5F,fixed},
                    side?std::array<float,3>{.22F,spandrel_h,h.width}:
                    std::array<float,3>{h.width,spandrel_h,.22F},slot);
            }
            curr=right;
        }
        if(hi>curr+.01F) {
            const float pier_w=hi-curr;
            const float pier_center=(curr+hi)*.5F;
            box(name,side?std::array<float,3>{fixed,(bottom+top)*.5F,pier_center}:
                std::array<float,3>{pier_center,(bottom+top)*.5F,fixed},
                side?std::array<float,3>{.22F,top-bottom,pier_w}:
                std::array<float,3>{pier_w,top-bottom,.22F},slot);
        }
    };

    // 5. Exterior Walls
    // Ground Floor Front:
    // Left Wing (X: -6.6 to -2.0, Z=1.8): horizontal window
    wall_with_openings("Ground front left wall",-6.6F,-2.0F,.44F,3.40F,1.80F,false,
        {{-4.3F,2.4F,1.20F,1.40F}},light_wall);
    // Center Atrium Front (X: -2.0 to 2.0, Z=1.8): massive double height glass curtain
    wall_with_openings("Ground front center wall",-2.0F,2.0F,.44F,3.40F,1.80F,false,
        {{0.0F,3.8F,.44F,2.96F}},light_wall);
    // Right Wing Front (X: 2.0 to 6.6, Z=1.8): front porch / entrance door and side window
    wall_with_openings("Ground front right wall",2.0F,6.6F,.44F,3.40F,1.80F,false,
        {{2.8F,1.4F,.44F,2.40F},{5.0F,2.0F,1.20F,1.40F}},light_wall);

    // Ground Floor Rear (Z = -4.60F):
    wall_with_openings("Ground rear wall",-6.6F,6.6F,.44F,3.40F,-4.60F,false,
        {{-4.2F,2.6F,.44F,2.40F},{0.0F,3.4F,.44F,2.40F},{4.2F,2.6F,.44F,2.40F}},light_wall);

    // Ground Floor Left (X = -6.60F):
    wall_with_openings("Ground left wall",-4.60F,1.80F,.44F,3.40F,-6.60F,true,
        {{-2.4F,1.0F,.44F,2.20F},{-0.4F,1.6F,1.40F,1.20F}},light_wall);

    // Ground Floor Right (X = 6.60F):
    wall_with_openings("Ground right wall",-4.60F,1.80F,.44F,3.40F,6.60F,true,
        {{-2.4F,1.6F,1.50F,1.10F},{-0.4F,1.6F,1.50F,1.10F}},light_wall);

    // Upper Floor (Right Wing & Center Atrium, Y: 3.56 to 6.20):
    // Center Atrium Upper Front (X: -2.0 to 2.0, Z=1.8): upper half of glass curtain
    wall_with_openings("Upper front center wall",-2.0F,2.0F,3.56F,6.00F,1.80F,false,
        {{0.0F,3.8F,3.56F,2.30F}},light_wall);
    // Right Wing Upper Front (X: 2.0 to 6.6, Z=1.8): 3 rhythmically placed vertical slit windows!
    wall_with_openings("Upper front right slate wall",2.0F,6.6F,3.56F,6.00F,1.80F,false,
        {{3.0F,0.55F,4.20F,1.40F},{4.4F,0.55F,4.20F,1.40F},{5.8F,0.55F,4.20F,1.40F}},slate_wall);
    // Upper Floor Rear (Right Wing, X: 1.8 to 6.6, Z = -4.60F):
    wall_with_openings("Upper rear right slate wall",1.8F,6.6F,3.56F,6.00F,-4.60F,false,
        {{3.2F,1.8F,4.20F,1.40F},{5.2F,1.8F,4.20F,1.40F}},slate_wall);
    // Upper Floor Left (Atrium link, X = 1.80F):
    box("Upper atrium right dividing wall",{1.80F,4.78F,-1.40F},{.22F,2.44F,6.4F},light_wall);
    // Upper Floor Right (X = 6.60F):
    wall_with_openings("Upper right slate wall",-4.60F,1.80F,3.56F,6.00F,6.60F,true,
        {{-2.4F,1.2F,4.40F,1.10F},{-0.4F,1.2F,4.40F,1.10F}},slate_wall);

    // 6. Deep Floating Horizontal Eaves & Roofs (Defining Characteristic)
    // 6. Deep Floating Horizontal Eaves & Roofs (Defining Characteristic)
    // A. Continuous Lower Floating Eave & Porte-Cochère Canopy (Spans full facade at Y: 3.25-3.32, Z: 1.6 to 4.4)
    // Center porte-cochere canopy
    box("Entrance canopy wood soffit",{0.60F,3.22F,3.00F},{6.80F,.08F,2.60F},wood_soffit);
    box("Entrance canopy roof slab",{0.60F,3.32F,3.00F},{6.90F,.12F,2.70F},flat_roof);
    box("Entrance canopy fascia front",{0.60F,3.32F,4.38F},{6.94F,.16F,.06F},fascia_metal);
    box("Entrance canopy fascia left",{-2.87F,3.32F,3.00F},{.06F,.16F,2.70F},fascia_metal);
    box("Entrance canopy fascia right",{4.07F,3.32F,3.00F},{.06F,.16F,2.70F},fascia_metal);

    // Left wing front eave continuity
    box("Left wing front eave soffit",{-4.70F,3.22F,2.80F},{4.40F,.08F,1.60F},wood_soffit);
    box("Left wing front eave slab",{-4.70F,3.32F,2.80F},{4.46F,.12F,1.66F},flat_roof);
    box("Left wing front fascia",{-4.70F,3.32F,3.65F},{4.50F,.16F,.06F},fascia_metal);

    // Right wing front eave continuity
    box("Right wing front eave soffit",{5.35F,3.22F,2.80F},{2.50F,.08F,1.60F},wood_soffit);
    box("Right wing front eave slab",{5.35F,3.32F,2.80F},{2.56F,.12F,1.66F},flat_roof);
    box("Right wing front fascia",{5.35F,3.32F,3.65F},{2.60F,.16F,.06F},fascia_metal);

    // B. Left Wing 1-Story Flat Roof Bed (X: -6.9 to -1.7, Z: -5.0 to 2.2, Y: 3.50)
    box("Left wing roof wood soffit",{-4.30F,3.48F,-1.40F},{5.40F,.08F,7.40F},wood_soffit);
    box("Left wing roof slab",{-4.30F,3.58F,-1.40F},{5.50F,.12F,7.50F},flat_roof);
    box("Left wing fascia rear",{-4.30F,3.58F,-5.18F},{5.54F,.16F,.06F},fascia_metal);
    box("Left wing fascia left",{-7.08F,3.58F,-1.40F},{.06F,.16F,7.54F},fascia_metal);

    // C. Upper Floor Grand Deep Floating Roof Eaves (X: 1.5 to 7.0, Z: -5.0 to 2.4, Y: 6.15)
    box("Upper roof wood soffit",{4.25F,6.10F,-1.30F},{5.80F,.08F,7.60F},wood_soffit);
    box("Upper roof slab",{4.25F,6.22F,-1.30F},{5.90F,.16F,7.70F},flat_roof);
    box("Upper roof fascia front",{4.25F,6.22F,2.58F},{5.94F,.20F,.06F},fascia_metal);
    box("Upper roof fascia rear",{4.25F,6.22F,-5.18F},{5.94F,.20F,.06F},fascia_metal);
    box("Upper roof fascia right",{7.22F,6.22F,-1.30F},{.06F,.20F,7.74F},fascia_metal);
    box("Upper roof fascia left",{1.28F,6.22F,-1.30F},{.06F,.20F,7.74F},fascia_metal);

    // D. Central Atrium Glass Canopy Roof (X: -2.0 to 1.8, Z: -4.8 to 2.0, Y: 5.95)
    box("Atrium roof slab",{-0.10F,5.98F,-1.40F},{4.00F,.10F,6.80F},flat_roof);
    box("Atrium fascia front",{-0.10F,5.98F,2.02F},{4.04F,.14F,.06F},fascia_metal);

    // 7. Windows & Glazing
    // Central 2-Storey Grand Atrium: Double-Height Volume with Floating Illuminated Staircase
    box("Atrium interior rear wall",{0.0F,3.15F,-0.10F},{3.76F,5.20F,.20F},light_wall);
    box("Atrium interior warm feature wash",{0.0F,3.15F,0.02F},{3.60F,5.00F,.04F},warm_light);

    // Architectural floating open-tread staircase ascending from ground to upper bridge
    for(std::size_t s=0;s<7;++s) {
        const float t=static_cast<float>(s)/6.0F;
        const float sx=-1.20F+2.40F*t;
        const float sy=0.70F+2.60F*t;
        const float sz=1.35F-0.85F*t;
        box("Atrium stair oak tread",{sx,sy,sz},{.80F,.07F,.32F},wood_soffit);
        box("Atrium stair step LED light",{sx,sy-.02F,sz},{.70F,.02F,.24F},warm_light);
    }
    // Upper atrium bridge connecting left and right upper wings
    box("Atrium upper bridge walkway",{0.0F,3.48F,0.50F},{3.60F,.12F,.90F},wood_soffit);
    box("Atrium bridge glass balustrade",{0.0F,3.95F,0.92F},{3.60F,.80F,.03F},glass);
    box("Atrium bridge bronze handrail",{0.0F,4.36F,0.92F},{3.60F,.04F,.06F},metal_trim);

    // Exterior Glass Curtain Wall (Z = 1.72F)
    box("Atrium glass curtain",{0.0F,3.15F,1.72F},{3.76F,5.20F,.04F},glass);
    for(float mx:{-1.25F,0.0F,1.25F})
        box("Atrium vertical mullion",{mx,3.15F,1.76F},{.07F,5.30F,.08F},metal_trim);
    for(float my:{1.80F,3.48F,4.80F})
        box("Atrium horizontal transom",{0.0F,my,1.76F},{3.80F,.07F,.08F},metal_trim);

    // Front Left Horizontal Window
    box("Ground left window glass",{-4.3F,1.90F,1.72F},{2.36F,1.36F,.04F},glass);
    box("Ground left window glow",{-4.3F,1.90F,1.60F},{2.20F,1.20F,.08F},warm_light);
    box("Ground left window frame",{-4.3F,1.90F,1.76F},{2.42F,1.42F,.06F},metal_trim);

    // Front Right Ground Window
    box("Ground right window glass",{5.0F,1.90F,1.72F},{1.96F,1.36F,.04F},glass);
    box("Ground right window glow",{5.0F,1.90F,1.60F},{1.80F,1.20F,.08F},warm_light);
    box("Ground right window frame",{5.0F,1.90F,1.76F},{2.02F,1.42F,.06F},metal_trim);

    // Front Entrance Door (Under the deep canopy)
    box("Grand entrance oak door",{2.8F,1.60F,1.74F},{1.36F,2.32F,.08F},wood_soffit);
    box("Door brass vertical handle",{2.3F,1.50F,1.80F},{.04F,.80F,.06F},metal_trim);

    // Upper Right 3 Vertical Slit Windows (Distinctive rhythm from photo with warm illumination)
    for(float wx:{3.0F,4.4F,5.8F}) {
        box("Upper slit window frame reveal",{wx,4.90F,1.70F},{.62F,1.48F,.12F},wood_soffit);
        box("Upper slit window glass",{wx,4.90F,1.74F},{.48F,1.34F,.04F},glass);
        box("Upper slit window warm glow",{wx,4.90F,1.66F},{.44F,1.30F,.04F},warm_light);
        box("Upper slit window frame",{wx,4.90F,1.76F},{.54F,1.40F,.06F},metal_trim);
    }

    // Rear French Sliding Glass Doors (3 bays)
    for(float rx:{-4.2F,0.0F,4.2F}) {
        box("Rear sliding door glass",{rx,1.60F,-4.52F},{rx==0.0F?3.36F:2.56F,2.32F,.04F},glass);
        box("Rear sliding door glow",{rx,1.60F,-4.40F},{rx==0.0F?3.20F:2.40F,2.20F,.08F},interior_glow);
        box("Rear sliding door frame",{rx,1.60F,-4.56F},{rx==0.0F?3.42F:2.62F,2.38F,.06F},metal_trim);
    }

    // 8. Lighting Design (Warm Recessed Spotlights & Sconces - Defining Look)
    // Continuous row of recessed downlights along the wood soffits
    for(float lx:{-6.0F,-4.4F,-2.8F,-1.2F,0.4F,2.0F,3.6F,5.2F}) {
        auto& dl=box("Continuous eave recessed light",{lx,3.20F,2.80F},{.16F,.04F,.16F},warm_light);
        dl.kind=AssetObjectKind::Cylinder;dl.segments=8;
    }
    // Recessed downlights under left wing roof eave
    for(float lx:{-6.0F,-4.6F,-3.2F}) {
        auto& dl=box("Left eave recessed light",{lx,3.46F,2.00F},{.16F,.04F,.16F},warm_light);
        dl.kind=AssetObjectKind::Cylinder;dl.segments=8;
    }
    // In-ground motor court LED up-lights
    for(float gx:{-2.4F,0.0F,2.4F}) {
        for(float gz:{3.0F,5.0F}) {
            auto& up=box("Pavement ground up-light",{gx,.07F,gz},{.14F,.03F,.14F},warm_light);
            up.kind=AssetObjectKind::Cylinder;up.segments=8;
        }
    }
    // Wall sconces on dark stone privacy walls
    box("Left stone wall sconce",{-4.20F,1.10F,3.48F},{.12F,.20F,.10F},warm_light);
    box("Right stone wall sconce",{4.80F,1.10F,3.48F},{.12F,.20F,.10F},warm_light);

    // 9. Domestic Services & Equipment (docs/make_building.md compliance & realistic architectural trimmings)
    // Foundation Water Table Z-Flashing (土台水切り金物)
    box("Foundation front drip edge",{0,.435F,2.12F},{13.44F,.035F,.045F},metal_trim);
    box("Foundation rear drip edge",{0,.435F,-4.95F},{13.44F,.035F,.045F},metal_trim);
    box("Foundation left drip edge",{-6.72F,.435F,-1.415F},{.045F,.035F,7.07F},metal_trim);
    box("Foundation right drip edge",{6.72F,.435F,-1.415F},{.045F,.035F,7.07F},metal_trim);

    // Left side service area (Z = -2.4m): EcoCute heat pump water heater
    box("Water heater concrete pad",{-6.35F,.10F,-2.40F},{.60F,.10F,1.10F},paver);
    box("Heat pump water tank",{-6.35F,1.15F,-2.65F},{.44F,2.00F,.48F},enamel);
    box("Heat pump compressor",{-6.35F,.52F,-2.05F},{.36F,.74F,.60F},enamel);
    cylinder("Heat pump fan grille",{-6.54F,.52F,-2.05F},.40F,.02F,metal_trim);
    // Heat pump connection insulated pipes & foundation elbows
    box("Heat pump insulated pipes",{-6.72F,.52F,-2.40F},{.035F,.65F,.24F},enamel);
    box("Heat pump wall inlet hood",{-6.72F,.88F,-2.40F},{.08F,.12F,.28F},enamel);
    box("Service door step",{-6.60F,.20F,-0.40F},{.60F,.20F,1.00F},paver);
    box("Electric meter box",{-6.72F,1.75F,-1.20F},{.10F,.38F,.26F},enamel);
    box("Electric meter conduit pipe",{-6.72F,.88F,-1.20F},{.025F,1.38F,.025F},metal_trim);

    // Right side utility area (Z = -2.4m): Multi-split AC outdoor units
    box("AC condenser concrete pad",{6.35F,.10F,-2.40F},{.60F,.10F,1.40F},paver);
    for(float cz:{-2.80F,-1.90F}) {
        box("AC outdoor unit",{6.35F,.48F,cz},{.38F,.66F,.72F},enamel);
        cylinder("AC fan grille",{6.55F,.48F,cz},.42F,.02F,metal_trim);
        // Vertical AC slim duct trunking cover running up to 2nd floor
        box("AC vertical slim duct",{6.72F,2.15F,cz},{.065F,2.70F,.065F},enamel);
        box("AC wall inlet hood",{6.72F,3.52F,cz},{.10F,.14F,.12F},enamel);
        box("AC condenser connected elbow",{6.54F,.72F,cz},{.32F,.05F,.05F},enamel);
    }
    box("Gas meter",{6.72F,1.20F,-1.20F},{.10F,.30F,.24F},enamel);
    box("Gas meter riser pipe",{6.72F,.58F,-1.20F},{.025F,.94F,.025F},metal_trim);

    // Domestic Kitchen & Sanitary Deep Ventilation Hoods
    box("Kitchen exhaust vent hood",{-6.73F,2.60F,-0.80F},{.16F,.22F,.26F},metal_trim);
    box("Bathroom ventilation louvre",{6.73F,2.60F,-0.80F},{.14F,.18F,.20F},metal_trim);

    // Rainwater Downpipes & Hopper Heads (Building corners)
    for(const auto p:std::array<std::array<float,2>,2>{{ {-6.55F,-4.55F},{6.55F,-4.55F} }}) {
        cylinder("Rainwater downpipe",{p[0],3.10F,p[1]},.07F,6.0F,metal_trim);
        box("Rainwater hopper head",{p[0],6.12F,p[1]},{.14F,.16F,.14F},metal_trim);
        box("Rain shoe",{p[0],.14F,p[1]},{.14F,.08F,.18F},metal_trim);
        // Stormwater cleanout cover next to downpipe
        box("Ground stormwater cleanout cover",{p[0],.085F,p[1]+.25F},{.20F,.02F,.20F},metal_trim);
    }
    // Front motor court stormwater slot drain
    box("Motor court stormwater drain",{0,.065F,6.10F},{.80F,.02F,.22F},metal_trim);

    return d;
}

AssetDocument distant_document(const AssetDocument& source) {
    auto d=source;
    std::erase_if(d.objects,[](const auto& o) {
        const auto& n=o.name;
        return !(n=="Site base soil" || n=="Motor court pavement" ||
            n=="Left front stone wall" || n=="Right front stone wall" ||
            n=="Right address pier" || n=="Left boundary wall" ||
            n=="Right boundary wall" || n=="Rear boundary wall" ||
            n=="Main building foundation plinth" ||
            n=="Ground front left wall" || n=="Ground front center wall" ||
            n=="Ground front right wall" || n=="Ground rear wall" ||
            n=="Ground left wall" || n=="Ground right wall" ||
            n=="Upper front center wall" || n=="Upper front right slate wall" ||
            n=="Upper rear right slate wall" || n=="Upper right slate wall" ||
            n=="Upper atrium right dividing wall" ||
            n.starts_with("Entrance canopy ") || n.starts_with("Left wing ") ||
            n.starts_with("Upper roof ") || n.starts_with("Atrium roof ") ||
            n.ends_with(" glass") || n.ends_with(" curtain"));
    });
    const auto core=[&](const char* name,std::array<float,3> p,std::array<float,3> size) {
        AssetObject o;o.name=name;o.position=p;o.dimensions=size;o.face_materials.fill(0);d.objects.push_back(o);
    };
    // Solid interior core in Far LOD to eliminate see-through
    core("Far lower interior",{0,1.90F,-1.40F},{13.0F,2.8F,6.6F});
    core("Far upper interior",{4.3F,4.75F,-1.40F},{4.8F,2.4F,6.4F});
    for(std::size_t i=0;i<d.objects.size();++i)d.objects[i].id=static_cast<std::uint32_t>(i+1);
    return d;
}
} // namespace metroplex::assets::photo_house_3
