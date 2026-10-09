#include "engine/assets/photo_house_4.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace metroplex::assets::photo_house_4::revision2 {
// Reference: user-supplied daytime photograph (grand Japanese luxury estate
// with scratch-brick tile retaining wall, cobblestone base, traditional dark
// kawara tile gatehouse, ornate bronze double gates, 2-car built-in garages,
// manicured Japanese black pine trees, and elevated 2-storey main villa with
// wide balcony), inspected 2026-10-09. Dimensions, side/rear fenestration,
// and domestic service equipment authored according to docs/make_building.md.
// +Z faces the front street.
AssetDocument document() {
    AssetDocument d;d.id=id();d.name="Yamate Tile Gate Estate";
    d.provenance="Metroplex photo yamate tile gate estate v2; user photo inspected 2026-10-09; docs/make_building.md compliant";
    d.growable={true,GrowableBuildingUse::Residential,GrowableBuildingDensity::Low,1,
        lot_width,lot_depth,lot_width,1,1,"japan"};

    const auto material=[&](const char* name,const char* texture,std::array<float,4> color,float rough=.8F) {
        const auto slot=static_cast<std::uint16_t>(d.materials.size());
        d.materials.push_back({name,texture,.03F,rough,0,color,2.F});return slot;
    };
    const auto brick_tile=material("Warm scratch-brick retaining wall tile","wall_brick_narrow_warm_03",{.66F,.52F,.36F,1},.78F);
    const auto stone_base=material("Cobblestone retaining wall masonry base","wall_concrete_stained_01",{.36F,.34F,.32F,1},.92F);
    const auto kawara_roof=material("Traditional Japanese dark kawara roof tile","roof_kawara_weathered_japan_02",{.24F,.26F,.28F,1},.55F);
    d.materials[kawara_roof].reflectivity=.15F;
    const auto granite_gate=material("Polished dark granite gatehouse piers","wall_mortar_light_01",{.16F,.17F,.18F,1},.35F);
    d.materials[granite_gate].reflectivity=.25F;
    const auto bronze_grille=material("Ornamental bronze filigree gate and grilles","",{.52F,.36F,.22F,1},.40F);
    d.materials[bronze_grille].reflectivity=.40F;
    const auto garage_shutter=material("Dark brown ribbed rolling garage shutter","",{.32F,.25F,.20F,1},.50F);
    d.materials[garage_shutter].reflectivity=.15F;
    const auto plaster_wall=material("Warm cream stucco exterior wall","wall_mortar_light_01",{.88F,.86F,.80F,1},.80F);
    const auto wood_trim=material("Dark stained architectural wood trim","japan_house_refine_door_oak_v01",{.36F,.26F,.18F,1},.70F);
    const auto balcony_rail=material("Architectural white balcony railing","",{.94F,.94F,.94F,1},.35F);
    const auto glass=material("Reflective blue architectural glass","",{.18F,.26F,.30F,1},.15F);
    d.materials[glass].reflectivity=.45F;
    const auto curtain=material("Warm interior linen curtain","",{.85F,.82F,.75F,1},.85F);
    const auto concrete_pavement=material("Concrete driveway and steps","wall_mortar_light_01",{.72F,.71F,.69F,1},.80F);
    const auto garden_soil=material("Elevated garden ground and gravel","ground_gravel_mixed_02",{.38F,.34F,.30F,1},.90F);
    const auto pine_foliage=material("Sculpted Japanese black pine foliage","",{.14F,.28F,.14F,1},.85F);
    const auto azalea=material("Manicured garden shrubbery","",{.22F,.35F,.16F,1},.85F);
    const auto metal_trim=material("Dark aluminum window sashes and gutters","",{.18F,.19F,.20F,1},.50F);
    const auto enamel=material("Domestic service equipment enamel","",{.80F,.80F,.78F,1},.60F);
    const auto warm_light=material("Gate lantern and porch illumination","",{1.0F,.85F,.50F,1});
    d.materials[warm_light].emission=.95F;
    const auto terrace_net=material("Roof terrace practice green netting","",{.12F,.28F,.18F,1},.85F);

    const auto box=[&](std::string name,std::array<float,3> p,std::array<float,3> size,std::uint16_t slot)->AssetObject& {
        AssetObject o;o.id=static_cast<std::uint32_t>(d.objects.size()+1);o.name=std::move(name);
        o.position=p;o.dimensions=size;o.face_materials.fill(slot);d.objects.push_back(std::move(o));return d.objects.back();
    };
    const auto cylinder=[&](std::string name,std::array<float,3> p,float diameter,float length,std::uint16_t slot)->AssetObject& {
        auto& o=box(std::move(name),p,{diameter,length,diameter},slot);
        o.kind=AssetObjectKind::Cylinder;o.segments=8;return o;
    };

    // 1. Lot Ground Allocations
    box("Site base soil",{0,.02F,0},{14.56F,.04F,12.96F},garden_soil);
    // Street driveway apron and ramp in front of garages
    box("Garage apron pavement",{4.50F,.04F,5.90F},{5.20F,.04F,1.20F},concrete_pavement);
    box("Gate entry approach steps",{0.20F,.06F,5.90F},{2.60F,.06F,1.20F},concrete_pavement);
    // Elevated Garden Court behind front retaining wall (Y = 1.95m)
    box("Elevated garden ground",{0,1.90F,-0.50F},{14.2F,.20F,8.80F},garden_soil);
    // Side service walkways
    box("Left garden path",{-6.20F,2.02F,-1.20F},{1.20F,.04F,7.40F},concrete_pavement);
    box("Right terrace deck",{5.20F,2.02F,-1.20F},{3.20F,.04F,7.40F},concrete_pavement);

    // 2. High Front Retaining Wall & Built-in Garages (Defining Feature from Photo)
    // Front cobblestone base plinth along street (Z = 5.30F)
    box("Front stone masonry base plinth",{-2.80F,.28F,5.28F},{8.80F,.56F,.46F},stone_base);
    // Textured natural ishigaki masonry course blocks along street
    for(float sx:{-6.4F,-5.2F,-4.0F,-2.8F,-1.6F,-0.6F}) {
        box("Ishigaki stone boulder block",{sx,.28F,5.32F},{1.05F,.50F,.46F},stone_base);
    }

    // Scratch-Brick Retaining Wall (Left section, X: -7.2 to -1.3, Y: 0.56 to 3.00, Z: 5.30F)
    box("Front brick retaining wall left",{-4.25F,1.78F,5.28F},{5.90F,2.44F,.40F},brick_tile);
    box("Front retaining wall coping left",{-4.25F,3.03F,5.28F},{5.98F,.06F,.48F},brick_tile);

    // Decorative openwork bronze relief vents embedded in the left brick wall
    for(float vx:{-6.4F,-5.3F,-4.2F,-3.1F,-2.0F}) {
        box("Wall grille frame stone",{vx,2.30F,5.28F},{.46F,.66F,.42F},wood_trim);
        box("Wall bronze ornamental grille",{vx,2.30F,5.28F},{.34F,.54F,.44F},bronze_grille);
        box("Wall grille bronze bar",{vx,2.30F,5.29F},{.04F,.50F,.45F},bronze_grille);
    }

    // Built-in Garages (Right section, X: 1.8 to 7.1, Z: 5.28F)
    // Garage frame walls in scratch brick
    box("Garage lintel spandrel wall",{4.50F,2.75F,5.28F},{5.40F,.50F,.40F},brick_tile);
    box("Garage right corner wall",{7.05F,1.50F,5.28F},{.30F,3.00F,.40F},brick_tile);
    box("Garage center dividing pier",{4.50F,1.25F,5.28F},{.40F,2.50F,.40F},brick_tile);
    box("Garage left dividing wall",{1.85F,1.25F,5.28F},{.30F,2.50F,.40F},brick_tile);
    box("Garage coping right",{4.50F,3.03F,5.28F},{5.48F,.06F,.48F},brick_tile);

    // Two Garage Bays with ribbed brown roll-up shutters
    box("Garage shutter housing left",{3.15F,2.42F,5.24F},{2.30F,.18F,.26F},wood_trim);
    box("Garage shutter housing right",{5.80F,2.42F,5.24F},{2.30F,.18F,.26F},wood_trim);
    box("Garage shutter left",{3.15F,1.20F,5.18F},{2.26F,2.30F,.08F},garage_shutter);
    box("Garage shutter right",{5.80F,1.20F,5.18F},{2.26F,2.30F,.08F},garage_shutter);
    for(float gy:{.60F,1.10F,1.60F,2.10F}) {
        box("Garage shutter rib left",{3.15F,gy,5.23F},{2.24F,.03F,.03F},wood_trim);
        box("Garage shutter rib right",{5.80F,gy,5.23F},{2.24F,.03F,.03F},wood_trim);
    }
    // Garage interior depth
    box("Garage floor concrete",{4.50F,.08F,3.80F},{5.20F,.08F,2.60F},concrete_pavement);
    box("Garage roof concrete slab",{4.50F,2.50F,3.80F},{5.40F,.14F,2.80F},concrete_pavement);

    // 3. Traditional Nagayamon Gatehouse (Center-left, X: -1.4 to 1.8, Z: 5.28F)
    // Dark polished granite gate piers
    box("Gatehouse left granite pier",{-1.15F,1.55F,5.28F},{.45F,3.10F,.55F},granite_gate);
    box("Gatehouse right granite pier",{1.55F,1.55F,5.28F},{.45F,3.10F,.55F},granite_gate);
    box("Gatehouse lintel beam",{0.20F,2.95F,5.28F},{2.60F,.30F,.50F},wood_trim);

    // Authentic dark kawara tile roof over the gatehouse (Prominent overhang)
    box("Gatehouse kawara roof eaves",{0.20F,3.25F,5.28F},{3.80F,.20F,1.60F},kawara_roof);
    box("Gatehouse kawara roof slope",{0.20F,3.50F,5.28F},{3.40F,.28F,1.25F},kawara_roof);
    box("Gatehouse roof ridge cap",{0.20F,3.70F,5.28F},{3.46F,.10F,.26F},kawara_roof);
    box("Gatehouse onigawara left",{-1.52F,3.70F,5.28F},{.14F,.24F,.28F},kawara_roof);
    box("Gatehouse onigawara right",{1.92F,3.70F,5.28F},{.14F,.24F,.28F},kawara_roof);

    // Ornate double openwork bronze/copper gates (open filigree lattice with arched stiles)
    box("Double bronze gate left frame",{-0.35F,1.15F,5.25F},{1.02F,2.18F,.05F},bronze_grille);
    box("Double bronze gate right frame",{0.75F,1.15F,5.25F},{1.02F,2.18F,.05F},bronze_grille);
    box("Bronze gate lock stile",{0.20F,1.15F,5.27F},{.06F,2.18F,.06F},bronze_grille);
    box("Gate left filigree bar",{-0.35F,1.15F,5.26F},{.03F,2.00F,.03F},bronze_grille);
    box("Gate right filigree bar",{0.75F,1.15F,5.26F},{.03F,2.00F,.03F},bronze_grille);
    box("Gate bronze transom screen",{0.20F,2.50F,5.25F},{2.20F,.50F,.06F},bronze_grille);

    // Granite entrance steps up into the garden court
    for(std::size_t i=0;i<4;++i) {
        const float sy=.25F+static_cast<float>(i)*.40F;
        const float sz=5.70F-static_cast<float>(i)*.50F;
        box("Gate granite entrance step",{0.20F,sy*.5F,sz},{2.10F,.18F,.50F},concrete_pavement);
    }
    // Street-side traditional Japanese stone lantern / nameplate beside gate
    box("Gate stone nameplate lantern",{-1.55F,.45F,5.55F},{.30F,.85F,.30F},granite_gate);
    box("Nameplate lantern light",{-1.55F,.75F,5.55F},{.16F,.16F,.16F},warm_light);
    box("Gate stone relief plaque",{-1.55F,.50F,5.40F},{.34F,.60F,.08F},brick_tile);

    // Left/Right/Rear boundary walls
    box("Left property wall",{-7.15F,2.40F,-0.50F},{.25F,1.00F,11.6F},brick_tile);
    box("Right property wall",{7.15F,2.40F,-0.50F},{.25F,1.00F,11.6F},brick_tile);
    box("Rear property wall",{0,2.40F,-6.35F},{14.4F,1.00F,.25F},brick_tile);

    // 4. Manicured Japanese Black Pine Trees (Rising above the front wall as in photo)
    // Iconic shaped black pine #1 (Behind left wall, X: -4.5F, Z: 3.4F)
    cylinder("Black pine #1 trunk",{-4.5F,2.80F,3.4F},.24F,2.2F,wood_trim);
    cylinder("Black pine #1 branch",{-4.0F,3.60F,3.6F},.16F,1.4F,wood_trim);
    for(const auto p:std::array<std::array<float,3>,3>{{ {-4.5F,4.2F,3.4F},{-3.8F,3.8F,3.9F},{-5.1F,3.6F,3.2F} }}) {
        auto& fol=box("Black pine needle cloud",p,{1.40F,.55F,1.25F},pine_foliage);
        fol.kind=AssetObjectKind::Sphere;fol.segments=7;
    }
    // Shaped black pine #2 (Near gate, X: -2.2F, Z: 3.6F)
    cylinder("Black pine #2 trunk",{-2.2F,2.70F,3.6F},.20F,2.0F,wood_trim);
    for(const auto p:std::array<std::array<float,3>,2>{{ {-2.2F,3.7F,3.6F},{-1.7F,3.4F,4.1F} }}) {
        auto& fol=box("Black pine needle cloud",p,{1.20F,.50F,1.10F},pine_foliage);
        fol.kind=AssetObjectKind::Sphere;fol.segments=7;
    }
    // Azalea shrubs along garden edge
    for(float ax:{-6.0F,-5.0F,-3.4F,-1.0F}) {
        auto& az=box("Garden azalea shrub",{ax,2.15F,4.8F},{.65F,.45F,.60F},azalea);
        az.kind=AssetObjectKind::Sphere;az.segments=6;
    }

    // Right roof terrace practice net above garage (Open-faced wireframe cage as in photo)
    cylinder("Terrace net pole front right",{6.8F,3.90F,5.0F},.06F,2.6F,metal_trim);
    cylinder("Terrace net pole front left",{2.4F,3.90F,5.0F},.06F,2.6F,metal_trim);
    cylinder("Terrace net pole rear right",{6.8F,3.90F,2.6F},.06F,2.6F,metal_trim);
    cylinder("Terrace net pole rear left",{2.4F,3.90F,2.6F},.06F,2.6F,metal_trim);
    box("Terrace net top pipe front",{4.6F,5.20F,5.0F},{4.40F,.04F,.04F},metal_trim);
    box("Terrace net top pipe rear",{4.6F,5.20F,2.6F},{4.40F,.04F,.04F},metal_trim);
    box("Terrace net top pipe left",{2.4F,5.20F,3.8F},{.04F,.04F,2.40F},metal_trim);
    box("Terrace net top pipe right",{6.8F,5.20F,3.8F},{.04F,.04F,2.40F},metal_trim);
    box("Terrace net mesh rear",{4.6F,3.90F,2.62F},{4.32F,2.50F,.02F},terrace_net);
    box("Terrace net mesh left",{2.42F,3.90F,3.80F},{.02F,2.50F,2.34F},terrace_net);
    box("Terrace net mesh right",{6.78F,3.90F,3.80F},{.02F,2.50F,2.34F},terrace_net);
    box("Terrace net mesh top",{4.6F,5.18F,3.80F},{4.32F,.02F,2.34F},terrace_net);

    // 5. Main 2-Storey Residence (Elevated Behind Garden, Z = -4.8 to 1.8, Y = 2.0 to 7.4)
    // Foundation plinth
    box("Main house foundation plinth",{-0.50F,2.15F,-1.50F},{11.4F,.30F,6.60F},concrete_pavement);
    box("Main house ground floor slab",{-0.50F,2.35F,-1.50F},{11.2F,.10F,6.40F},concrete_pavement);
    box("Main house upper floor slab",{-0.50F,4.75F,-1.50F},{11.2F,.14F,6.40F},concrete_pavement);

    // Wall with Openings Helper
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
                    side?std::array<float,3>{.20F,top-bottom,pier_w}:
                    std::array<float,3>{pier_w,top-bottom,.20F},slot);
            }
            if(h.bottom>bottom+.01F) {
                const float spandrel_h=h.bottom-bottom;
                box(name,side?std::array<float,3>{fixed,(bottom+h.bottom)*.5F,h.pos}:
                    std::array<float,3>{h.pos,(bottom+h.bottom)*.5F,fixed},
                    side?std::array<float,3>{.20F,spandrel_h,h.width}:
                    std::array<float,3>{h.width,spandrel_h,.20F},slot);
            }
            const float h_top=h.bottom+h.height;
            if(top>h_top+.01F) {
                const float spandrel_h=top-h_top;
                box(name,side?std::array<float,3>{fixed,(h_top+top)*.5F,h.pos}:
                    std::array<float,3>{h.pos,(h_top+top)*.5F,fixed},
                    side?std::array<float,3>{.20F,spandrel_h,h.width}:
                    std::array<float,3>{h.width,spandrel_h,.20F},slot);
            }
            curr=right;
        }
        if(hi>curr+.01F) {
            const float pier_w=hi-curr;
            const float pier_center=(curr+hi)*.5F;
            box(name,side?std::array<float,3>{fixed,(bottom+top)*.5F,pier_center}:
                std::array<float,3>{pier_center,(bottom+top)*.5F,fixed},
                side?std::array<float,3>{.20F,top-bottom,pier_w}:
                std::array<float,3>{pier_w,top-bottom,.20F},slot);
        }
    };

    // Ground Floor Walls (Y: 2.40 to 4.70, Z: 1.60F)
    wall_with_openings("Main house ground front wall",-6.0F,5.0F,2.40F,4.70F,1.60F,false,
        {{-3.2F,2.6F,2.40F,2.10F},{0.8F,1.8F,2.40F,2.10F},{3.6F,2.0F,2.80F,1.40F}},plaster_wall);
    wall_with_openings("Main house ground rear wall",-6.0F,5.0F,2.40F,4.70F,-4.60F,false,
        {{-3.0F,2.4F,2.40F,2.10F},{1.0F,2.4F,2.40F,2.10F},{3.6F,1.6F,2.80F,1.40F}},plaster_wall);
    wall_with_openings("Main house ground left wall",-4.60F,1.60F,2.40F,4.70F,-6.00F,true,
        {{-2.4F,1.0F,2.40F,2.10F},{-0.4F,1.6F,3.20F,1.10F}},plaster_wall);
    wall_with_openings("Main house ground right wall",-4.60F,1.60F,2.40F,4.70F,5.00F,true,
        {{-2.4F,1.4F,3.20F,1.10F},{-0.4F,1.4F,3.20F,1.10F}},plaster_wall);

    // Upper Floor Walls (Y: 4.80 to 7.00, Z: 1.00F front, set back behind balcony)
    wall_with_openings("Main house upper front wall",-6.0F,5.0F,4.80F,7.00F,1.00F,false,
        {{-3.2F,2.8F,4.80F,2.00F},{0.8F,2.8F,4.80F,2.00F},{3.6F,1.8F,5.20F,1.40F}},plaster_wall);
    wall_with_openings("Main house upper rear wall",-6.0F,5.0F,4.80F,7.00F,-4.60F,false,
        {{-3.0F,2.4F,5.20F,1.40F},{1.0F,2.4F,5.20F,1.40F},{3.6F,1.6F,5.20F,1.40F}},plaster_wall);
    wall_with_openings("Main house upper left wall",-4.60F,1.00F,4.80F,7.00F,-6.00F,true,
        {{-2.4F,1.2F,5.20F,1.40F},{-0.4F,1.2F,5.20F,1.40F}},plaster_wall);
    wall_with_openings("Main house upper right wall",-4.60F,1.00F,4.80F,7.00F,5.00F,true,
        {{-2.4F,1.2F,5.20F,1.40F},{-0.4F,1.2F,5.20F,1.40F}},plaster_wall);

    // 6. Upper Floor Front Balcony (Prominent feature from photo)
    box("Upper panoramic balcony slab",{-0.50F,4.75F,1.40F},{11.2F,.12F,.80F},concrete_pavement);
    box("Balcony white handrail",{-0.50F,5.70F,1.75F},{11.1F,.06F,.06F},balcony_rail);
    // 3 horizontal white safety rail bars (light and elegant, revealing doors behind)
    for(float ry:{4.98F,5.22F,5.46F}) {
        box("Balcony safety rail bar",{-0.50F,ry,1.75F},{11.0F,.025F,.025F},balcony_rail);
    }
    for(float rx:{-5.8F,-4.0F,-2.2F,-0.4F,1.4F,3.2F,4.8F}) {
        box("Balcony vertical post",{rx,5.22F,1.75F},{.04F,.92F,.04F},balcony_rail);
    }
    box("Balcony left handrail",{-6.00F,5.70F,1.40F},{.06F,.06F,.70F},balcony_rail);
    box("Balcony right handrail",{5.00F,5.70F,1.40F},{.06F,.06F,.70F},balcony_rail);

    // 7. Traditional Japanese Kawara Roofs (Deep Hips/Gables)
    // 1st Floor Eaves (Over ground floor front terrace, X: -6.4 to 5.4, Z: 1.80 to 2.20, Y: 4.60)
    box("Ground kawara eave",{ -0.50F,4.60F,1.80F},{11.6F,.18F,.60F},kawara_roof);

    // Main 2-Storey Roof (Traditional Japanese Dark Kawara, Y: 7.00 to 7.85)
    box("Main roof kawara eaves",{ -0.50F,7.05F,-1.80F},{11.8F,.20F,6.40F},kawara_roof);
    box("Main roof kawara slope",{ -0.50F,7.35F,-1.80F},{10.8F,.38F,5.60F},kawara_roof);
    box("Main roof ridge beam",{ -0.50F,7.65F,-1.80F},{9.60F,.18F,1.20F},kawara_roof);
    box("Main roof ridge cap",{ -0.50F,7.78F,-1.80F},{9.70F,.08F,.35F},kawara_roof);
    box("Roof onigawara left",{-5.35F,7.75F,-1.80F},{.16F,.24F,.35F},kawara_roof);
    box("Roof onigawara right",{4.35F,7.75F,-1.80F},{.16F,.24F,.35F},kawara_roof);

    // 8. Windows & Glass Openings
    // Upper Floor Sliding Balcony Doors
    for(float bx:{-3.2F,0.8F}) {
        box("Balcony sliding door glass",{bx,5.75F,1.00F},{2.70F,1.90F,.04F},glass);
        box("Balcony sliding door curtain",{bx,5.75F,.90F},{2.60F,1.80F,.08F},curtain);
        box("Balcony door sash frame",{bx,5.75F,1.04F},{2.80F,1.98F,.06F},metal_trim);
    }
    // Upper Right Window
    box("Upper right window glass",{3.6F,5.90F,1.00F},{1.70F,1.30F,.04F},glass);
    box("Upper right window frame",{3.6F,5.90F,1.04F},{1.80F,1.38F,.06F},metal_trim);

    // Ground Floor Sliding Doors & Shutter Box
    box("Ground front sliding door glass",{-3.2F,3.40F,1.60F},{2.50F,2.00F,.04F},glass);
    box("Ground front sliding door frame",{-3.2F,3.40F,1.64F},{2.60F,2.08F,.06F},metal_trim);
    // Storm Shutter Box & Side Guide Rails
    box("Ground living window shutter box",{-3.2F,4.48F,1.68F},{2.66F,.18F,.14F},metal_trim);
    box("Ground living shutter guide left",{-4.51F,3.40F,1.66F},{.035F,1.98F,.05F},metal_trim);
    box("Ground living shutter guide right",{-1.89F,3.40F,1.66F},{.035F,1.98F,.05F},metal_trim);
    box("Ground front entrance door",{0.8F,3.40F,1.60F},{1.70F,2.00F,.06F},wood_trim);

    // Rear Windows
    for(float rx:{-3.0F,1.0F}) {
        box("Rear window glass",{rx,3.40F,-4.52F},{2.30F,2.00F,.04F},glass);
        box("Rear window frame",{rx,3.40F,-4.56F},{2.40F,2.08F,.06F},metal_trim);
        box("Upper rear window glass",{rx,5.90F,-4.52F},{2.30F,1.30F,.04F},glass);
        box("Upper rear window frame",{rx,5.90F,-4.56F},{2.40F,1.38F,.06F},metal_trim);
    }

    // 9. Domestic Services & Equipment (docs/make_building.md compliance & realistic architectural trimmings)
    // Foundation Water Table Z-Flashing (土台水切り金物)
    box("Main house front foundation drip edge",{-0.50F,2.39F,1.82F},{11.24F,.035F,.045F},metal_trim);
    box("Main house rear foundation drip edge",{-0.50F,2.39F,-4.62F},{11.24F,.035F,.045F},metal_trim);
    box("Main house left foundation drip edge",{-6.12F,2.39F,-1.40F},{.045F,.035F,6.48F},metal_trim);
    box("Main house right foundation drip edge",{5.12F,2.39F,-1.40F},{.045F,.035F,6.48F},metal_trim);

    // Left service zone: Heat pump water heater & electric meter
    box("Water heater concrete pad",{-6.35F,2.05F,-2.40F},{.60F,.10F,1.10F},concrete_pavement);
    box("Heat pump water tank",{-6.35F,3.10F,-2.65F},{.44F,2.00F,.48F},enamel);
    box("Heat pump compressor",{-6.35F,2.45F,-2.05F},{.36F,.74F,.60F},enamel);
    cylinder("Heat pump fan grille",{-6.54F,2.45F,-2.05F},.40F,.02F,metal_trim);
    // Heat pump connection insulated pipes & wall penetration hood
    box("Heat pump insulated pipes",{-6.12F,2.50F,-2.40F},{.035F,.65F,.24F},enamel);
    box("Heat pump wall inlet hood",{-6.12F,2.88F,-2.40F},{.08F,.12F,.28F},enamel);
    box("Electric meter box",{-6.12F,3.60F,-1.20F},{.10F,.38F,.26F},enamel);
    box("Electric meter conduit pipe",{-6.12F,2.80F,-1.20F},{.025F,1.40F,.025F},metal_trim);

    // Right service zone: AC outdoor units & gas meter
    box("AC condenser concrete pad",{5.25F,2.05F,-2.40F},{.60F,.10F,1.40F},concrete_pavement);
    for(float cz:{-2.80F,-1.90F}) {
        box("AC outdoor unit",{5.25F,2.42F,cz},{.38F,.66F,.72F},enamel);
        cylinder("AC fan grille",{5.45F,2.42F,cz},.42F,.02F,metal_trim);
        // Vertical AC slim duct trunking cover running up to 2nd floor
        box("AC vertical slim duct",{5.12F,3.85F,cz},{.065F,2.70F,.065F},enamel);
        box("AC wall inlet hood",{5.12F,5.22F,cz},{.10F,.14F,.12F},enamel);
        box("AC condenser connected elbow",{5.25F,2.75F,cz},{.24F,.05F,.05F},enamel);
    }
    box("Gas meter",{5.12F,2.80F,-1.20F},{.10F,.30F,.24F},enamel);
    box("Gas meter riser pipe",{5.12F,2.35F,-1.20F},{.025F,.75F,.025F},metal_trim);

    // Domestic Kitchen & Sanitary Deep Ventilation Hoods
    box("Kitchen exhaust vent hood",{-6.14F,4.20F,-0.80F},{.16F,.22F,.26F},metal_trim);
    box("Bathroom ventilation louvre",{5.14F,4.20F,-0.80F},{.14F,.18F,.20F},metal_trim);

    // Rainwater Downpipes & Hopper Heads (Corners)
    for(const auto p:std::array<std::array<float,2>,2>{{ {-5.95F,-4.55F},{4.95F,-4.55F} }}) {
        cylinder("Rainwater downpipe",{p[0],4.70F,p[1]},.07F,4.6F,metal_trim);
        box("Rainwater hopper head",{p[0],6.95F,p[1]},{.14F,.16F,.14F},metal_trim);
        box("Rain shoe",{p[0],2.10F,p[1]},{.14F,.08F,.18F},metal_trim);
        // Cleanout cover next to downpipe on elevated terrace
        box("Elevated terrace stormwater cover",{p[0],2.025F,p[1]+.25F},{.20F,.02F,.20F},metal_trim);
    }
    // Garage apron street trench drain grating
    box("Garage driveway trench drain",{4.50F,.045F,6.35F},{5.20F,.02F,.18F},metal_trim);

    return d;
}

AssetDocument distant_document(const AssetDocument& source) {
    auto d=source;
    std::erase_if(d.objects,[](const auto& o) {
        const auto& n=o.name;
        return !(n=="Site base soil" || n=="Elevated garden ground" ||
            n=="Front stone masonry base plinth" ||
            n.starts_with("Front brick retaining wall") ||
            n.starts_with("Garage lintel") || n.starts_with("Garage shutter") ||
            n.starts_with("Gatehouse ") || n.starts_with("Main house ") ||
            n.starts_with("Upper panoramic balcony") ||
            n.starts_with("Main roof ") || n.ends_with(" glass") ||
            n=="Left property wall" || n=="Right property wall" ||
            n=="Rear property wall");
    });
    const auto core=[&](const char* name,std::array<float,3> p,std::array<float,3> size) {
        AssetObject o;o.name=name;o.position=p;o.dimensions=size;o.face_materials.fill(0);d.objects.push_back(o);
    };
    // Solid interior core in Far LOD to eliminate see-through
    core("Far lower interior",{-0.50F,3.50F,-1.50F},{10.8F,2.2F,6.0F});
    core("Far upper interior",{-0.50F,5.90F,-1.50F},{10.8F,2.1F,6.0F});
    for(std::size_t i=0;i<d.objects.size();++i)d.objects[i].id=static_cast<std::uint32_t>(i+1);
    return d;
}
} // namespace metroplex::assets::photo_house_4
