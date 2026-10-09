#include "engine/assets/photo_house_2.h"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <string>
#include <vector>

namespace metroplex::assets::photo_house_2 {
// Reference: user-supplied front photograph (Neoclassical white luxury villa
// with wave canopy roof, 4 monumental fluted columns, wrought iron balconies
// and ornate gates), inspected 2026-10-09. Dimensions, rear/side elevations,
// interior fenestration logic, and service equipment are authored game-scale
// assumptions adhering to docs/make_building.md. +Z faces the street.
AssetDocument document() {
    AssetDocument d;d.id=id();d.name="Colonnade Wave Villa";
    d.provenance="Metroplex photo colonnade v2; user front photo inspected 2026-10-09; authored neoclassical side/rear elevations and domestic equipment; docs/make_building.md compliant";
    d.growable={true,GrowableBuildingUse::Residential,GrowableBuildingDensity::Low,1,
        lot_width,lot_depth,lot_width,1,1,"japan"};
    const auto material=[&](const char* name,const char* texture,std::array<float,4> color,float rough=.8F) {
        const auto slot=static_cast<std::uint16_t>(d.materials.size());
        d.materials.push_back({name,texture,.03F,rough,0,color,2.F});return slot;
    };
    const auto ashlar=material("White neoclassical ashlar masonry","wall_siding_masonry_white_01",{.94F,.93F,.90F,1},.75F);
    const auto column_stone=material("Classical fluted column stone","wall_mortar_light_01",{.96F,.95F,.93F,1},.60F);
    const auto canopy=material("Wave canopy plaster and coping","wall_mortar_light_01",{.93F,.92F,.89F,1},.70F);
    const auto iron=material("Wrought iron ornamental grille","",{.08F,.08F,.09F,1},.40F);
    d.materials[iron].reflectivity=.30F;
    const auto glass=material("Recessed warm luxury glass","",{.24F,.32F,.36F,1},.18F);
    d.materials[glass].reflectivity=.35F;
    const auto drapery=material("Warm interior evening drapery","",{.86F,.82F,.72F,1},.85F);
    const auto marble=material("Polished marble forecourt and stairs","wall_mortar_light_01",{.88F,.87F,.84F,1},.65F);
    const auto pebbles=material("Ornamental garden white pebbles","ground_gravel_mixed_01",{.75F,.74F,.71F,1},.90F);
    const auto metal=material("Downpipe and concealed flashings","",{.25F,.26F,.27F,1},.50F);
    const auto enamel=material("Service equipment enamel","",{.82F,.82F,.78F,1},.60F);
    const auto shrub=material("Subtropical garden shrubs","",{.28F,.38F,.16F,1},.85F);
    const auto light=material("Warm facade and lantern illumination","",{1.F,.84F,.52F,1});
    d.materials[light].emission=.85F;
    const auto deck=material("Balcony waterproof deck floor","roof_waterproof_concrete_01",{.62F,.63F,.60F,1},.80F);

    const auto box=[&](std::string name,std::array<float,3> p,std::array<float,3> size,std::uint16_t slot)->AssetObject& {
        AssetObject o;o.id=static_cast<std::uint32_t>(d.objects.size()+1);o.name=std::move(name);
        o.position=p;o.dimensions=size;o.face_materials.fill(slot);d.objects.push_back(std::move(o));return d.objects.back();
    };
    const auto cylinder=[&](std::string name,std::array<float,3> p,float diameter,float length,std::uint16_t slot)->AssetObject& {
        auto& o=box(std::move(name),p,{diameter,length,diameter},slot);
        o.kind=AssetObjectKind::Cylinder;o.segments=8;return o;
    };

    // 1. Lot Base Ground Allocations
    box("Complete garden pebbles",{0,.035F,0},{13.76F,.07F,12.56F},pebbles);
    box("Front entry forecourt",{0,.08F,4.25F},{13.2F,.04F,3.8F},marble);
    box("Rear garden terrace",{0,.16F,-5.35F},{7.6F,.16F,1.5F},marble);
    box("Rear terrace step lower",{0,.08F,-5.90F},{6.4F,.08F,.40F},marble);
    box("Left service walkway",{-6.10F,.08F,-2.40F},{1.0F,.04F,5.0F},marble);

    // 2. Foundation and Floor Slabs
    box("Foundation",{0,.32F,-1.25F},{11.4F,.48F,7.3F},ashlar);
    box("Foundation plinth band left",{-5.60F,.54F,-1.25F},{.16F,.18F,7.3F},column_stone);
    box("Foundation plinth band right",{5.60F,.54F,-1.25F},{.16F,.18F,7.3F},column_stone);
    box("Foundation plinth band rear",{0,.54F,-4.82F},{11.4F,.18F,.16F},column_stone);

    box("Ground floor slab",{0,.58F,-1.25F},{11.2F,.04F,7.1F},marble);
    box("Balcony upper slab",{0,3.58F,.05F},{11.2F,.12F,4.5F},deck);
    box("Upper floor interior slab",{0,3.58F,-3.0F},{11.2F,.12F,3.6F},ashlar);

    // Continuous Neoclassical Inter-Floor Belt Course (Storey Cornice at Y = 3.60m)
    box("Storey belt course left",{-5.62F,3.60F,-2.35F},{.18F,.16F,4.90F},column_stone);
    box("Storey belt course right",{5.62F,3.60F,-2.35F},{.18F,.16F,4.90F},column_stone);
    box("Storey belt course rear",{0,3.60F,-4.82F},{11.4F,.16F,.18F},column_stone);

    // Continuous Neoclassical Parapet Crown Cornice at Y = 6.60m
    box("Roof crown cornice left",{-5.62F,6.60F,-2.35F},{.20F,.20F,4.90F},column_stone);
    box("Roof crown cornice right",{5.62F,6.60F,-2.35F},{.20F,.20F,4.90F},column_stone);
    box("Roof crown cornice rear",{0,6.60F,-4.82F},{11.4F,.20F,.20F},column_stone);

    // 3. Wall Openings (Optimal pier/spandrel decomposition to stay well within object budget)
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

    // Ground floor walls
    wall_with_openings("Ground front ashlar wall",-5.6F,5.6F,.60F,3.58F,0.0F,false,
        {{0.0F,2.2F,.60F,2.70F},{-3.2F,2.4F,.80F,2.30F},{3.2F,2.4F,.80F,2.30F}},ashlar);
    wall_with_openings("Ground rear wall",-5.6F,5.6F,.60F,3.58F,-4.70F,false,
        {{-3.3F,1.6F,1.10F,1.60F},{0.0F,2.4F,.60F,2.35F},{3.3F,1.6F,1.10F,1.60F}},ashlar);
    wall_with_openings("Ground left wall",-4.70F,0.0F,.60F,3.58F,-5.50F,true,
        {{-3.85F,0.95F,.60F,2.15F},{-2.45F,1.20F,1.55F,1.15F},{-0.90F,1.30F,1.10F,1.80F}},ashlar);
    wall_with_openings("Ground right wall",-4.70F,0.0F,.60F,3.58F,5.50F,true,
        {{-3.85F,0.85F,1.75F,0.95F},{-2.45F,1.30F,1.25F,1.45F},{-0.90F,1.30F,1.10F,1.80F}},ashlar);

    // Upper floor walls
    wall_with_openings("Upper front ashlar wall",-5.6F,5.6F,3.70F,6.50F,0.0F,false,
        {{-2.4F,2.6F,3.70F,2.30F},{2.4F,2.6F,3.70F,2.30F}},ashlar);
    wall_with_openings("Upper rear wall",-5.6F,5.6F,3.70F,6.50F,-4.70F,false,
        {{-3.3F,1.8F,4.25F,1.40F},{0.0F,1.4F,4.10F,1.90F},{3.3F,1.8F,4.25F,1.40F}},ashlar);
    wall_with_openings("Upper left wall",-4.70F,0.0F,3.70F,6.50F,-5.50F,true,
        {{-3.85F,1.20F,4.25F,1.40F},{-2.45F,0.90F,4.75F,1.00F},{-0.90F,1.30F,4.25F,1.60F}},ashlar);
    wall_with_openings("Upper right wall",-4.70F,0.0F,3.70F,6.50F,5.50F,true,
        {{-3.85F,0.85F,4.75F,0.95F},{-2.45F,1.30F,4.25F,1.40F},{-0.90F,1.30F,4.25F,1.60F}},ashlar);

    // Side Loggia Framing: Classical Architrave & Entablature Beams linking colonnade to facade
    for(float sx:{-4.80F,4.80F}) {
        // Balcony level side architrave beam (Y=3.58F, Z from 0.0 to 2.25F)
        box("Loggia side balcony architrave",{sx,3.58F,1.125F},{.45F,.18F,2.25F},column_stone);
        // Roof level side entablature beam (Y=6.56F, Z from 0.0 to 2.25F)
        box("Loggia side roof entablature",{sx,6.56F,1.125F},{.45F,.20F,2.25F},column_stone);
        // Engaged wall pilasters at facade wall (Z=0.0F) supporting side beams
        box("Loggia facade engaged pilaster",{sx,3.60F,.05F},{.46F,6.00F,.10F},column_stone);
        // Balcony return wrought iron balustrade (matching front railing)
        box("Balcony return top handrail",{sx,4.60F,1.125F},{.06F,.06F,2.20F},iron);
        box("Balcony return bottom plinth",{sx,3.68F,1.125F},{.08F,.08F,2.20F},iron);
        box("Balcony return scroll motif",{sx,4.14F,1.125F},{.03F,.84F,2.00F},iron);
        auto& side_balusters=box("Balcony return vertical balusters",{sx,4.14F,.20F},{.025F,.84F,.025F},iron);
        side_balusters.array_count[2]=10;side_balusters.array_spacing[2]=.20F;
    }

    // Classical Quoin Corner Pilasters on Main Building Envelope
    for(float cx:{-5.52F,5.52F}) {
        // Front corners at Z = 0.0F
        box("Main building front corner pier",{cx,3.60F,.02F},{.26F,6.10F,.24F},column_stone);
        box("Main building front parapet cap",{cx,7.02F,.02F},{.34F,.10F,.32F},column_stone);
        // Rear corners at Z = -4.70F
        box("Main building rear corner pier",{cx,3.60F,-4.72F},{.26F,6.10F,.24F},column_stone);
        box("Main building rear parapet cap",{cx,7.02F,-4.72F},{.34F,.10F,.32F},column_stone);
    }

    // 4. Classical Architectural Fenestration
    const auto classical_window=[&](std::string name,float x,float y,float z,float w,float h,
        bool side,int panes,bool pediment=false) {
        if(!side) {
            box(name+" stone sill",{x,y-h*.5F-.045F,z+(z>-2.F?.06F:-.06F)},{w+.26F,.09F,.22F},column_stone);
            auto& jambs=box(name+" architrave jambs",{x-w*.5F-.05F,y,z},{.10F,h+.10F,.22F},column_stone);
            jambs.array_count[0]=2;jambs.array_spacing[0]=w+.10F;
            box(name+" architrave head",{x,y+h*.5F+.055F,z},{w+.24F,.11F,.23F},column_stone);
            if(pediment) box(name+" pediment cornice",{x,y+h*.5F+.13F,z+(z>-2.F?.03F:-.03F)},{w+.34F,.07F,.26F},column_stone);
            const float out=z>-2.F?1.F:-1.F;
            box(name+" glass",{x,y,z},{w-.04F,h-.04F,.025F},glass);
            box(name+" drapery",{x,y,z-out*.07F},{w-.10F,h-.08F,.025F},drapery);
            if(panes>1) {
                auto& m=box(name+" mullion",{x-w*.5F+w/float(panes),y,z+out*.03F},{.035F,h,.04F},column_stone);
                m.array_count[0]=static_cast<std::uint32_t>(panes-1);m.array_spacing[0]=w/float(panes);
            }
        } else {
            const float out=x>0.F?1.F:-1.F;
            box(name+" stone sill",{x+out*.06F,y-h*.5F-.045F,z},{.22F,.09F,w+.26F},column_stone);
            auto& jambs=box(name+" architrave jambs",{x,y,z-w*.5F-.05F},{.22F,h+.10F,.10F},column_stone);
            jambs.array_count[2]=2;jambs.array_spacing[2]=w+.10F;
            box(name+" architrave head",{x,y+h*.5F+.055F,z},{.23F,.11F,w+.24F},column_stone);
            if(pediment) box(name+" pediment cornice",{x+out*.03F,y+h*.5F+.13F,z},{.26F,.07F,w+.34F},column_stone);
            box(name+" glass",{x,y,z},{.025F,h-.04F,w-.04F},glass);
            box(name+" drapery",{x-out*.07F,y,z},{.025F,h-.08F,w-.10F},drapery);
            if(panes>1) {
                auto& m=box(name+" mullion",{x+out*.03F,y,z-w*.5F+w/float(panes)},{.04F,h,.035F},column_stone);
                m.array_count[2]=static_cast<std::uint32_t>(panes-1);m.array_spacing[2]=w/float(panes);
            }
        }
    };

    // Front Façade Openings
    box("Grand entrance door frame",{0,1.95F,-.02F},{2.16F,2.66F,.16F},column_stone);
    box("Grand entrance glass",{0,1.95F,-.01F},{1.96F,2.46F,.025F},glass);
    box("Entrance wrought iron arch motif",{0,2.60F,.05F},{1.80F,.80F,.03F},iron);
    box("Entrance door double leaf",{0,1.40F,.02F},{1.90F,1.50F,.05F},iron);
    classical_window("Ground left French window",-3.2F,1.95F,-.02F,2.36F,2.26F,false,2,true);
    classical_window("Ground right French window",3.2F,1.95F,-.02F,2.36F,2.26F,false,2,true);
    classical_window("Upper left balcony glass",-2.4F,4.85F,-.02F,2.56F,2.26F,false,2,true);
    classical_window("Upper right balcony glass",2.4F,4.85F,-.02F,2.56F,2.26F,false,2,true);

    // Left Side Openings
    classical_window("Ground left dining window",-5.50F,2.00F,-0.90F,1.26F,1.76F,true,2,true);
    classical_window("Ground left kitchen window",-5.50F,2.12F,-2.45F,1.16F,1.12F,true,2,false);
    // Service entrance door (勝手口)
    box("Service door architrave",{-5.50F,1.67F,-3.85F},{.22F,2.25F,1.05F},column_stone);
    box("Service door leaf",{-5.48F,1.65F,-3.85F},{.04F,2.10F,.90F},iron);
    box("Service door glass",{-5.48F,2.05F,-3.85F},{.025F,.75F,.65F},glass);
    box("Service door canopy",{-5.68F,2.80F,-3.85F},{.45F,.08F,1.10F},canopy);
    box("Service door stone step",{-5.80F,.18F,-3.85F},{.50F,.18F,1.10F},marble);
    classical_window("Upper left master sitting window",-5.50F,5.05F,-0.90F,1.26F,1.56F,true,2,true);
    classical_window("Upper left master bath window",-5.50F,5.25F,-2.45F,0.86F,0.96F,true,1,false);
    classical_window("Upper left guest bedroom window",-5.50F,4.95F,-3.85F,1.16F,1.36F,true,2,false);

    // Right Side Openings
    classical_window("Ground right living salon window",5.50F,2.00F,-0.90F,1.26F,1.76F,true,2,true);
    classical_window("Ground right library study window",5.50F,1.97F,-2.45F,1.26F,1.42F,true,2,true);
    classical_window("Ground right powder room window",5.50F,2.22F,-3.85F,0.82F,0.92F,true,1,false);
    classical_window("Upper right bedroom side window",5.50F,5.05F,-0.90F,1.26F,1.56F,true,2,true);
    classical_window("Upper right bedroom 2 window",5.50F,4.95F,-2.45F,1.26F,1.36F,true,2,false);
    classical_window("Upper right guest bath window",5.50F,5.22F,-3.85F,0.82F,0.92F,true,1,false);

    // Rear Façade Openings
    classical_window("Ground rear breakfast window",-3.30F,1.90F,-4.70F,1.56F,1.56F,false,2,true);
    // Rear Garden Salon Grand French Double Doors opening onto terrace
    auto& door_jambs=box("Rear garden salon door jambs",{-1.15F,1.80F,-4.70F},{.18F,2.46F,.18F},column_stone);
    door_jambs.array_count[0]=2;door_jambs.array_spacing[0]=2.30F;
    box("Rear garden salon door lintel",{0,2.98F,-4.70F},{2.48F,.18F,.18F},column_stone);
    box("Rear garden salon door threshold",{0,.62F,-4.72F},{2.50F,.10F,.26F},marble);
    box("Rear garden salon door pediment",{0,3.12F,-4.72F},{2.65F,.10F,.26F},column_stone);
    box("Rear garden salon door glass",{0,1.80F,-4.70F},{2.10F,2.20F,.025F},glass);
    box("Rear garden salon door drapery",{0,1.80F,-4.63F},{2.04F,2.14F,.025F},drapery);
    box("Rear garden salon door center stile",{0,1.75F,-4.71F},{.08F,2.15F,.04F},column_stone);
    box("Rear garden salon door bottom kickplate",{0,.85F,-4.71F},{2.10F,.35F,.04F},column_stone);
    box("Rear garden salon door left handle",{-.08F,1.60F,-4.74F},{.03F,.12F,.04F},iron);
    box("Rear garden salon door right handle",{.08F,1.60F,-4.74F},{.03F,.12F,.04F},iron);
    for(float gy:{1.20F,1.60F,2.00F,2.40F}) {
        box("Rear garden salon door glazing bar",{0,gy,-4.71F},{2.06F,.03F,.035F},column_stone);
    }
    for(float gx:{-0.55F,0.55F}) {
        box("Rear garden salon door vertical bar",{gx,1.80F,-4.71F},{.03F,1.60F,.035F},column_stone);
    }
    classical_window("Ground rear study window",3.30F,1.90F,-4.70F,1.56F,1.56F,false,2,true);
    classical_window("Upper rear left master window",-3.30F,4.95F,-4.70F,1.76F,1.36F,false,2,true);
    classical_window("Upper rear center stair window",0.0F,5.05F,-4.70F,1.36F,1.86F,false,2,true);
    classical_window("Upper rear right bedroom window",3.30F,4.95F,-4.70F,1.76F,1.36F,false,2,true);

    // Front corner roof entablature returns linking side parapet to portico entablature
    for(float fx:{-5.16F,5.16F}) {
        box("Front corner frieze return",{fx,6.56F,.02F},{.72F,.20F,.22F},column_stone);
        box("Front corner parapet return",{fx,7.02F,.02F},{.72F,.06F,.28F},column_stone);
    }

    // 5. Monumental Colonnade & Balcony (Z = 2.25F)
    for(float cx:{-4.8F,-1.6F,1.6F,4.8F}) {
        box("Colonnade column base",{cx,.72F,2.25F},{.72F,.28F,.72F},column_stone);
        cylinder("Colonnade monumental column",{cx,3.65F,2.25F},.56F,5.60F,column_stone);
        box("Colonnade column capital",{cx,6.48F,2.25F},{.72F,.24F,.72F},column_stone);
        box("Colonnade balcony tie",{cx,3.58F,2.25F},{.68F,.20F,.68F},column_stone);
    }
    box("Balcony architrave beam",{0,3.58F,2.25F},{10.4F,.18F,.45F},column_stone);
    box("Balcony iron top handrail",{0,4.60F,2.25F},{10.9F,.06F,.08F},iron);
    box("Balcony iron bottom plinth",{0,3.68F,2.25F},{10.9F,.08F,.12F},iron);
    for(float bx:{-3.2F,0.0F,3.2F}) {
        box("Balcony wrought iron scroll motif",{bx,4.14F,2.25F},{2.8F,.84F,.03F},iron);
    }
    auto& balusters=box("Balcony vertical baluster bars",{-5.2F,4.14F,2.25F},{.025F,.84F,.025F},iron);
    balusters.array_count[0]=52;balusters.array_spacing[0]=.20F;

    // 6. Sculptural Wave Canopy (Front projecting crown, seamlessly returned to side parapets)
    box("Colonnade entablature beam",{0,6.56F,2.25F},{10.6F,.20F,.55F},column_stone);
    constexpr int wave_steps=18;
    for(int s=0;s<wave_steps;++s) {
        const float t=float(s)/float(wave_steps-1);
        const float x=-5.6F+11.2F*t;
        const float wave_y=6.75F+0.55F*std::sin(t*std::numbers::pi_v<float>*1.6F-0.5F);
        box("Wave canopy front segment",{x,wave_y,2.35F},{11.2F/float(wave_steps)+.04F,.30F,.35F},canopy);
        box("Wave canopy loggia roof segment",{x,wave_y+.10F,1.75F},{11.2F/float(wave_steps)+.04F,.14F,1.25F},canopy);
    }
    // Classical End Returns / Terminal Blocks connecting wave ends cleanly to side parapets
    box("Canopy left terminal block",{-4.80F,6.66F,1.125F},{.45F,.30F,2.25F},column_stone);
    box("Canopy right terminal block",{4.80F,6.66F,1.125F},{.45F,.30F,2.25F},column_stone);

    // Continuous Main Flat Roof Bed and Parapets
    box("Main flat roof bed",{0,6.55F,-2.35F},{10.8F,.16F,4.70F},deck);
    box("Roof rear parapet",{0,6.80F,-4.70F},{11.0F,.42F,.22F},canopy);
    box("Roof rear parapet coping",{0,7.02F,-4.70F},{11.08F,.06F,.28F},column_stone);
    box("Roof left parapet",{-5.50F,6.80F,-2.35F},{.22F,.42F,4.70F},canopy);
    box("Roof left parapet coping",{-5.50F,7.02F,-2.35F},{.28F,.06F,4.78F},column_stone);
    box("Roof right parapet",{5.50F,6.80F,-2.35F},{.22F,.42F,4.70F},canopy);
    box("Roof right parapet coping",{5.50F,7.02F,-2.35F},{.28F,.06F,4.78F},column_stone);
    // Rooftop functional fixtures
    box("Rooftop access hatch",{3.60F,6.85F,-3.20F},{1.20F,.45F,1.40F},enamel);
    box("Rooftop hatch lid",{3.60F,7.10F,-3.20F},{1.30F,.06F,1.50F},metal);
    cylinder("Roof plumbing vent pipe left",{-4.20F,7.10F,-3.50F},.10F,.80F,metal);
    cylinder("Roof plumbing vent pipe right",{2.20F,7.10F,-4.00F},.10F,.80F,metal);

    // 7. Site Boundary Enclosure Walls (Side & Rear Property Walls)
    box("Left boundary wall",{-6.74F,.45F,-0.30F},{.16F,.75F,11.6F},ashlar);
    box("Left boundary coping",{-6.74F,.85F,-0.30F},{.22F,.07F,11.6F},column_stone);
    box("Right boundary wall",{6.74F,.45F,-0.30F},{.16F,.75F,11.6F},ashlar);
    box("Right boundary coping",{6.74F,.85F,-0.30F},{.22F,.07F,11.6F},column_stone);
    box("Rear boundary wall",{0,.45F,-6.10F},{13.4F,.75F,.16F},ashlar);
    box("Rear boundary coping",{0,.85F,-6.10F},{13.48F,.07F,.22F},column_stone);
    for(float rx:{-6.70F,6.70F}) {
        box("Boundary corner pier",{rx,.55F,-6.08F},{.30F,.95F,.30F},ashlar);
        box("Boundary corner pier cap",{rx,1.05F,-6.08F},{.34F,.10F,.34F},column_stone);
    }

    // 8. Front Gates, Grand Stairs & Forecourt
    for(float gx:{-1.6F,1.6F}) {
        box("Grand entry gatepost",{gx,1.25F,5.60F},{.60F,2.40F,.60F},ashlar);
        box("Gatepost classical cap",{gx,2.50F,5.60F},{.70F,.14F,.70F},ashlar);
        box("Gatepost lantern fixture",{gx,2.75F,5.60F},{.25F,.36F,.25F},light);
    }
    for(float px:{-6.5F,-4.0F,4.0F,6.5F}) {
        box("Perimeter fence post",{px,1.15F,5.60F},{.48F,2.20F,.48F},ashlar);
        box("Perimeter post cap",{px,2.30F,5.60F},{.56F,.12F,.56F},ashlar);
        box("Perimeter post light",{px,2.50F,5.60F},{.20F,.28F,.20F},light);
    }
    box("Grand gate arch frame",{0,2.65F,5.60F},{2.60F,.20F,.06F},iron);
    box("Grand gate left open leaf",{-1.22F,1.30F,5.15F},{.04F,2.20F,.85F},iron);
    box("Grand gate right open leaf",{1.22F,1.30F,5.15F},{.04F,2.20F,.85F},iron);
    box("Grand gate left open scroll",{-1.20F,1.30F,5.15F},{.025F,2.00F,.80F},iron);
    box("Grand gate right open scroll",{1.20F,1.30F,5.15F},{.025F,2.00F,.80F},iron);
    for(float fx:{-5.25F,-2.80F,2.80F,5.25F}) {
        box("Perimeter fence stone plinth",{fx,.30F,5.60F},{2.20F,.55F,.35F},ashlar);
        box("Perimeter fence iron panel",{fx,1.25F,5.60F},{2.10F,1.35F,.04F},iron);
    }
    box("Grand stair lower step",{0,.15F,4.80F},{3.4F,.15F,.80F},marble);
    box("Grand stair middle step",{0,.30F,4.10F},{3.4F,.15F,.80F},marble);
    box("Grand stair upper step",{0,.45F,3.40F},{3.4F,.15F,.80F},marble);
    box("Grand stair landing",{0,.58F,2.40F},{3.4F,.12F,1.20F},marble);
    for(float sy:{.15F,.30F,.45F}) {
        box("Stair riser warm light",{0,sy,4.90F-sy*2.4F},{3.2F,.03F,.03F},light);
    }

    // 9. Garden Landscaping: Subtropical Shrubs
    for(const auto p:std::array<std::array<float,3>,4>{{
        {-3.6F,.35F,4.4F},{3.6F,.35F,4.4F},{-5.0F,.35F,3.6F},{5.0F,.35F,3.6F}}}) {
        auto& sh=box("Garden subtropical shrub",p,{.75F,.65F,.70F},shrub);
        sh.kind=AssetObjectKind::Sphere;sh.segments=7;
    }
    for(const auto p:std::array<std::array<float,3>,2>{{ {-3.0F,.25F,-5.60F},{3.0F,.25F,-5.60F} }}) {
        auto& sh=box("Rear garden shrub",p,{.65F,.55F,.60F},shrub);
        sh.kind=AssetObjectKind::Sphere;sh.segments=7;
    }

    // 10. Architectural Illumination (Night Ambiance)
    box("Entrance portico warm lamp",{0,3.30F,.80F},{.22F,.12F,.22F},light);
    box("Balcony ceiling recessed light left",{-2.8F,6.50F,1.20F},{.20F,.06F,.20F},light);
    box("Balcony ceiling recessed light right",{2.8F,6.70F,1.20F},{.20F,.06F,.20F},light);
    box("Entrance door sconce left",{-1.2F,2.20F,.08F},{.15F,.26F,.15F},light);
    box("Entrance door sconce right",{1.2F,2.20F,.08F},{.15F,.26F,.15F},light);
    box("Rear terrace sconce left",{-1.4F,2.20F,-4.82F},{.15F,.26F,.15F},light);
    box("Rear terrace sconce right",{1.4F,2.20F,-4.82F},{.15F,.26F,.15F},light);
    box("Service door wall light",{-5.68F,2.40F,-3.85F},{.15F,.20F,.15F},light);

    // 11. Complete Services, Utilities & Equipment
    box("AC condenser concrete pad",{-6.15F,.12F,-2.90F},{.70F,.12F,1.80F},marble);
    for(float cz:{-3.45F,-2.35F}) {
        box("Domestic AC outdoor unit",{-6.15F,.52F,cz},{.40F,.66F,.82F},enamel);
        box("Domestic AC grille",{-6.36F,.52F,cz},{.02F,.50F,.65F},metal);
        cylinder("Domestic AC fan motor",{-6.35F,.52F,cz},.42F,.02F,metal);
    }
    box("AC refrigerant line trunking",{-5.62F,2.50F,-2.90F},{.08F,4.20F,.10F},enamel);
    box("AC refrigerant inlet hood",{-5.62F,4.65F,-2.90F},{.14F,.16F,.14F},enamel);

    // Domestic water heater on left service wall (Z=-4.52F, clearing rear garden terrace)
    box("Domestic water heater",{-5.64F,1.85F,-4.52F},{.24F,.76F,.52F},enamel);
    box("Domestic water heater exhaust",{-5.78F,2.15F,-4.52F},{.08F,.16F,.16F},metal);
    cylinder("Domestic heater connection pipe",{-5.62F,.95F,-4.60F},.030F,1.1F,metal);
    cylinder("Domestic heater gas supply pipe",{-5.62F,.95F,-4.44F},.030F,1.1F,metal);

    // Electric service meter and conduits
    box("Domestic electric meter",{-5.62F,1.75F,-4.15F},{.08F,.34F,.26F},enamel);
    cylinder("Domestic electric conduit",{-5.62F,3.10F,-4.15F},.035F,2.5F,metal);

    // Gas meter on right side
    box("Domestic gas meter",{5.62F,1.25F,-4.40F},{.08F,.28F,.24F},enamel);
    cylinder("Domestic gas pipe",{5.62F,.60F,-4.40F},.030F,1.2F,metal);

    // Rainwater Downpipes & Hopper Heads
    for(float sx:{-5.64F,5.64F}) {
        cylinder("Domestic side downpipe",{sx,3.40F,-2.30F},.07F,6.4F,metal);
        box("Domestic downpipe head",{sx,6.58F,-2.30F},{.14F,.18F,.16F},metal);
        box("Domestic rain shoe",{sx,.12F,-2.30F},{.14F,.08F,.20F},metal);
        for(float py:{1.5F,3.5F,5.5F}) box("Domestic downpipe clip",{sx,py,-2.30F},{.09F,.035F,.09F},metal);
    }

    return d;
}

AssetDocument distant_document(const AssetDocument& source) {
    auto d=source;
    std::erase_if(d.objects,[](const auto& o) {
        const auto& n=o.name;
        return !(n=="Complete garden pebbles" || n=="Front entry forecourt" ||
            n=="Foundation" || n=="Ground front ashlar wall" ||
            n=="Ground rear wall" || n=="Ground left wall" || n=="Ground right wall" ||
            n=="Upper front ashlar wall" || n=="Upper rear wall" ||
            n=="Upper left wall" || n=="Upper right wall" ||
            n.starts_with("Loggia side ") || n.starts_with("Main building ") ||
            n=="Balcony upper slab" || n.starts_with("Colonnade ") ||
            n.starts_with("Wave canopy ") || n.starts_with("Grand entry gatepost") ||
            n.starts_with("Perimeter fence post") || n=="Grand stair landing" ||
            n.ends_with(" glass") || n=="Main flat roof bed" ||
            n=="Left boundary wall" || n=="Right boundary wall" || n=="Rear boundary wall" ||
            n.starts_with("Roof ") && n.ends_with(" parapet") ||
            n.starts_with("Storey belt course"));
    });
    const auto core=[&](const char* name,std::array<float,3> p,std::array<float,3> size) {
        AssetObject o;o.name=name;o.position=p;o.dimensions=size;o.face_materials.fill(0);d.objects.push_back(o);
    };
    // Solid interior core behind openings in Far LOD to eliminate see-through
    core("Far ground interior",{0,2.05F,-1.25F},{10.8F,3.0F,6.8F});
    core("Far upper interior",{0,5.10F,-1.25F},{10.8F,2.8F,6.8F});
    for(std::size_t i=0;i<d.objects.size();++i)d.objects[i].id=static_cast<std::uint32_t>(i+1);
    return d;
}
} // namespace metroplex::assets::photo_house_2
