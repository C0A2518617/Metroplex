#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <cmath>
#include <string_view>

namespace metroplex::assets::estate_craft {
// Metre-scale construction shared only by the two authored estates. Arrays
// describe editable repetition; the expanded mesh still pays its full cost.
struct Builder {
    AssetDocument& d;
    AssetObject& box(std::string name,std::array<float,3> p,std::array<float,3> size,std::uint16_t slot) {
        AssetObject o;o.name=std::move(name);o.position=p;o.dimensions=size;o.face_materials.fill(slot);
        d.objects.push_back(std::move(o));return d.objects.back();
    }
    AssetObject& cylinder(std::string name,std::array<float,3> p,float diameter,float length,std::uint16_t slot) {
        auto& o=box(std::move(name),p,{diameter,length,diameter},slot);
        o.kind=AssetObjectKind::Cylinder;o.segments=8;return o;
    }
    std::uint16_t material(std::string_view name) const {
        for(std::size_t i=0;i<d.materials.size();++i)
            if(d.materials[i].name==name)return static_cast<std::uint16_t>(i);
        return 0;
    }
    void frame(std::string name,std::array<float,3> p,float w,float h,float depth,std::uint16_t slot,bool side=false,bool meeting=true) {
        const auto part=[&](std::string suffix,float u,float y,float pw,float ph) {
            box(name+suffix,side?std::array<float,3>{p[0],p[1]+y,p[2]+u}:
                std::array<float,3>{p[0]+u,p[1]+y,p[2]},
                side?std::array<float,3>{depth,ph,pw}:std::array<float,3>{pw,ph,depth},slot);
        };
        const float t=.045F;
        for(float sign:{-1.F,1.F}) {
            part(" jamb",sign*(w-t)*.5F,0,t,h);
            part(" head sill",0,sign*(h-t)*.5F,w-2*t,t);
        }
        if(meeting && w>.85F)part(" meeting stile",0,0,.032F,h-2*t);
    }
    void window(std::string name,std::array<float,3> p,float w,float h,std::uint16_t glass,std::uint16_t metal,
        std::uint16_t lining,bool side=false,float outward=1.F) {
        frame(name,p,w,h,.09F,metal,side);
        auto q=p;q[side?0U:2U]-=outward*.055F;
        box(name+" glass",q,side?std::array<float,3>{.025F,h-.09F,w-.09F}:
            std::array<float,3>{w-.09F,h-.09F,.025F},glass);
        q[side?0U:2U]-=outward*.16F;
        box(name+" interior lining",q,side?std::array<float,3>{.035F,h-.10F,w-.10F}:
            std::array<float,3>{w-.10F,h-.10F,.035F},lining);
    }
    void split_frames() {
        std::vector<AssetObject> old;
        std::erase_if(d.objects,[&](const auto& o) {
            if(o.name.ends_with(" frame") || o.name.ends_with(" frame reveal")) {
                old.push_back(o);return true;
            }
            return false;
        });
        for(const auto& o:old)frame(o.name,o.position,o.dimensions[0],o.dimensions[1],o.dimensions[2],o.face_materials[0]);
    }
    void roof(std::string name,float x,float z,float width,float depth,float eave,float rise,
        float wall_width,std::uint16_t tile,std::uint16_t wood,std::uint16_t wall,std::uint16_t metal) {
        const float half=depth*.5F,len=std::hypot(half,rise),angle=std::atan2(rise,half)*57.29578F;
        for(float side:{-1.F,1.F}) {
            auto& bed=box(name+" pitched bed",{x,eave+rise*.5F,z+side*half*.5F},{width,.12F,len},tile);
            bed.rotation_degrees[0]=side*angle;
            auto& soffit=box(name+" timber soffit",{x,eave+rise*.5F-.095F,z+side*half*.5F},{width-.04F,.06F,len-.04F},wood);
            soffit.rotation_degrees[0]=side*angle;
            auto& rolls=cylinder("Domestic "+name+" tile rolls",{x-width*.5F+.13F,eave+rise*.5F+.080F,z+side*half*.5F},.075F,len,tile);
            rolls.rotation_degrees[0]=90.F+side*angle;
            rolls.array_count[0]=static_cast<std::uint32_t>(std::floor(width/.27F));rolls.array_spacing[0]=.27F;
            const int rows=static_cast<int>(std::ceil(half/.30F));
            for(int i=1;i<rows;++i) {
                const float t=static_cast<float>(i)/static_cast<float>(rows);
                box("Domestic "+name+" tile row",{x,eave+rise*(1-t)+.08F,z+side*half*t},{width,.016F,.025F},tile);
            }
            box(name+" eave fascia",{x,eave-.08F,z+side*half},{width,.16F,.10F},wood);
            box(name+" gutter",{x,eave-.12F,z+side*(half+.06F)},{width,.09F,.10F},metal);
            for(float end:{-1.F,1.F}) {
                auto& barge=box(name+" sloping bargeboard",{x+end*(width*.5F-.025F),eave+rise*.5F-.06F,z+side*half*.5F},{.09F,.17F,len},wood);
                barge.rotation_degrees[0]=side*angle;
            }
        }
        box(name+" ridge bedding",{x,eave+rise+.08F,z},{width,.16F,.21F},tile);
        auto& ridge=cylinder(name+" rounded ridge",{x,eave+rise+.18F,z},.18F,width,tile);
        ridge.rotation_degrees[2]=90;
        // Stepped gable infill is buried behind the continuous roof skins.
        for(float end:{-1.F,1.F})for(int i=0;i<10;++i) {
            const float t=static_cast<float>(i)/10.F;
            box(name+" gable infill",{x+end*(wall_width*.5F-.08F),eave+rise*(t+.05F)-.08F,z},
                {.16F,rise*.1F+.02F,depth*(1-t)-.16F},wall);
        }
    }
    void finish() {for(std::size_t i=0;i<d.objects.size();++i)d.objects[i].id=static_cast<std::uint32_t>(i+1);}
};

inline void refine_yamate(AssetDocument& d) {
    Builder b{d};
    const auto tile=b.material("Traditional Japanese dark kawara roof tile");
    const auto wood=b.material("Dark stained architectural wood trim");
    const auto wall=b.material("Warm cream stucco exterior wall");
    const auto stone=b.material("Cobblestone retaining wall masonry base");
    const auto brick=b.material("Warm scratch-brick retaining wall tile");
    const auto metal=b.material("Dark aluminum window sashes and gutters");
    const auto glass=b.material("Reflective blue architectural glass");
    const auto lining=b.material("Warm interior linen curtain");
    const auto paving=b.material("Concrete driveway and steps");
    const auto bronze=b.material("Ornamental bronze filigree gate and grilles");
    const auto foliage=b.material("Sculpted Japanese black pine foliage");
    d.materials[tile].base_color={.32F,.34F,.35F,1};d.materials[tile].texture_scale_m=2.2F;
    d.materials[wall].base_color={.91F,.87F,.76F,1};
    d.materials[brick].texture="wall_siding_masonry_white_01";
    d.materials[brick].base_color={.77F,.68F,.52F,1};d.materials[brick].texture_scale_m=1.6F;
    d.materials[brick].name="Warm cream horizontal retaining wall tile";
    d.materials[stone].texture="wall_concrete_stained_01";d.materials[stone].base_color={.62F,.61F,.57F,1};
    d.materials[stone].name="Coursed gray retaining masonry and concrete base";
    d.materials[glass].name="Architectural clear glazing";d.materials[glass].base_color={.20F,.25F,.24F,.22F};
    d.materials[glass].reflectivity=.28F;
    d.materials[lining].base_color={.52F,.47F,.36F,1};
    b.split_frames();
    std::erase_if(d.objects,[](const auto& o) {
        const auto& n=o.name;
        return n.starts_with("Main roof ") || n.starts_with("Gatehouse kawara") ||
            n.starts_with("Gatehouse roof") || n.starts_with("Gatehouse onigawara") ||
            n.starts_with("Gate granite entrance step") || n.starts_with("Double bronze gate") ||
            n.starts_with("Gate left filigree") || n.starts_with("Gate right filigree") ||
            n.starts_with("Gate bronze transom") || n.starts_with("Wall grille") ||
            n.starts_with("Wall bronze") || n.starts_with("Terrace net mesh") ||
            n=="Ground kawara eave" || n=="Elevated garden ground" ||
            n.starts_with("Black pine") || n=="Left garden path";
    });
    for(auto& o:d.objects) {
        if(o.name=="AC fan grille" || o.name=="Heat pump fan grille")o.rotation_degrees[2]=90;
        if(o.name=="Rainwater downpipe") {o.position[1]=4.50F;o.position[2]=-4.75F;o.dimensions[1]=4.80F;}
        if(o.name=="Rainwater hopper head") {o.position[1]=6.98F;o.position[2]=-4.75F;}
        if(o.name=="Rain shoe")o.position[2]=-4.75F;
    }
    for(float x:{-5.95F,4.95F}) {
        b.box("Domestic main roof gutter outlet elbow",{x,6.98F,-5.12F},{.09F,.09F,.83F},metal);
        auto& clips=b.box("Domestic main downpipe wall clips",{x,2.8F,-4.72F},{.14F,.04F,.10F},metal);
        clips.array_count[1]=3;clips.array_spacing[1]=1.55F;
    }
    // Retained soil rises from street datum. Leave the stair trench and garage
    // rooms empty, rather than filling an entire lot with an opaque core.
    b.box("Elevated garden ground rear",{0,1.02F,-2.15F},{14.2F,1.96F,8.20F},stone);
    b.box("Elevated garden ground left",{-4.0F,1.02F,3.50F},{6.2F,1.96F,3.10F},stone);
    b.box("Elevated garden ground right return",{1.52F,1.02F,3.50F},{.54F,1.96F,3.10F},stone);
    b.box("Garden gravel left surface",{-4.0F,2.015F,3.50F},{6.05F,.03F,3.05F},b.material("Elevated garden ground and gravel"));
    b.box("Garden gravel rear surface",{0,2.015F,-2.15F},{14.15F,.03F,8.15F},b.material("Elevated garden ground and gravel"));
    for(float x:{-7.15F,7.15F})b.box("Retaining side masonry",{x,.97F,-.50F},{.25F,1.94F,11.60F},stone);
    b.box("Retaining rear masonry",{0,.97F,-6.35F},{14.4F,1.94F,.25F},stone);
    b.box("Garage rear wall",{4.5F,1.25F,2.35F},{5.3F,2.50F,.20F},stone);
    b.box("Garage internal side wall",{1.85F,1.25F,3.85F},{.22F,2.50F,2.80F},stone);
    b.box("Garage upper terrace paving",{4.5F,2.61F,3.80F},{5.30F,.08F,2.80F},paving);
    // Twelve continuous 160 mm risers connect the street gate to the garden.
    for(int i=0;i<12;++i) {
        const float top=.08F+.16F*static_cast<float>(i+1);
        b.box("Gate continuous stair tread",{.20F,top*.5F,4.85F-.25F*static_cast<float>(i)},
            {2.10F,top,.25F},paving);
    }
    b.box("Gate top landing",{.20F,1.94F,1.80F},{2.10F,.12F,.60F},paving);
    for(float x:{-.94F,1.34F}) {
        auto& rail=b.box("Domestic gate stair handrail",{x,1.98F,3.46F},{.045F,.045F,3.25F},metal);
        rail.rotation_degrees[0]=32.62F;
    }
    b.roof("Main roof",-.50F,-1.80F,12.30F,7.30F,7.04F,1.25F,11.0F,tile,wood,wall,metal);
    b.roof("Gatehouse roof",.20F,5.18F,3.80F,1.65F,3.20F,.46F,2.70F,tile,wood,wood,metal);
    // Open bronze gate leaves: only stiles, rails and repeated slim bars.
    for(float x:{-.35F,.75F}) {
        b.frame("Gate bronze open leaf",{x,1.17F,5.25F},1.02F,2.14F,.07F,bronze);
        auto& bars=b.box("Gate bronze vertical grille",{x-.38F,1.17F,5.25F},{.022F,1.98F,.025F},bronze);
        bars.array_count[0]=7;bars.array_spacing[0]=.127F;
        b.box("Gate bronze lower rail",{x,.46F,5.25F},{.95F,.05F,.04F},bronze);
    }
    for(float x:{-6.4F,-5.3F,-4.2F,-3.1F,-2.0F}) {
        b.frame("Wall relief bronze border",{x,2.30F,5.50F},.40F,.58F,.045F,bronze);
        auto& grille=b.box("Domestic wall relief verticals",{x-.11F,2.30F,5.53F},{.02F,.46F,.025F},bronze);
        grille.array_count[0]=3;grille.array_spacing[0]=.11F;
    }
    // The practice enclosure in the reference remains a fine open mesh.
    const auto net=b.material("Roof terrace practice green netting");
    for(float x:{2.42F,6.78F}) {
        auto& vertical=b.box("Domestic terrace net verticals",{x,3.90F,2.68F},{.012F,2.45F,.012F},net);
        vertical.array_count[2]=13;vertical.array_spacing[2]=.17F;
        auto& horizontal=b.box("Domestic terrace net horizontals",{x,2.73F,3.80F},{.012F,.012F,2.24F},net);
        horizontal.array_count[1]=14;horizontal.array_spacing[1]=.17F;
    }
    auto& rear_v=b.box("Domestic terrace net rear verticals",{2.50F,3.90F,2.62F},{.012F,2.45F,.012F},net);
    rear_v.array_count[0]=26;rear_v.array_spacing[0]=.17F;
    auto& rear_h=b.box("Domestic terrace net rear horizontals",{4.6F,2.73F,2.62F},{4.25F,.012F,.012F},net);
    rear_h.array_count[1]=14;rear_h.array_spacing[1]=.17F;
    // Add the missing side and rear sashes in their existing real apertures.
    for(float x:{-6.F,5.F}) {
        const float sign=x<0?-1.F:1.F;
        for(float z:{-2.4F,-.4F})b.window("Upper side sash",{x,5.90F,z},1.20F,1.40F,glass,metal,lining,true,sign);
        if(x<0) {
            b.window("Service door",{x,3.45F,-2.4F},1.F,2.10F,glass,metal,wood,true,sign);
            b.window("Kitchen side sash",{x,3.75F,-.4F},1.60F,1.10F,glass,metal,lining,true,sign);
        } else for(float z:{-2.4F,-.4F})b.window("Ground side sash",{x,3.75F,z},1.40F,1.10F,glass,metal,lining,true,sign);
    }
    b.window("Ground front right sash",{3.6F,3.5F,1.60F},2.F,1.40F,glass,metal,lining);
    b.window("Upper rear right sash",{3.6F,5.9F,-4.60F},1.60F,1.40F,glass,metal,lining,false,-1);
    b.window("Ground rear right sash",{3.6F,3.5F,-4.60F},1.60F,1.40F,glass,metal,lining,false,-1);
    b.box("Entrance sheltered porch",{.8F,2.30F,1.60F},{1.60F,.20F,.25F},paving);
    b.box("Entrance porch lower step",{.8F,2.10F,1.85F},{1.60F,.20F,.25F},paving);
    b.box("Entrance door pull",{1.40F,3.45F,1.68F},{.035F,.55F,.04F},bronze);
    // A broad lower canopy gives the balcony a supported, sheltered edge.
    b.box("Ground terrace timber soffit",{-.5F,4.58F,1.75F},{11.4F,.10F,.90F},wood);
    b.box("Ground terrace metal cover",{-.5F,4.65F,1.75F},{11.50F,.05F,.94F},tile);
    for(float x:{-5.9F,4.9F})b.box("Ground terrace timber post",{x,3.48F,2.05F},{.12F,2.12F,.12F},wood);
    for(float x:{-4.5F,-2.4F}) {
        auto& trunk=b.cylinder("Garden shaped pine trunk",{x,2.95F,3.75F},.17F,1.90F,wood);
        trunk.rotation_degrees[2]=x<-3?9.F:-12.F;
        for(int i=0;i<3;++i) {
            const float sign=i%2==0?1.F:-1.F,yy=3.05F+.42F*static_cast<float>(i);
            auto& branch=b.cylinder("Domestic shaped pine branch",{x+sign*.32F,yy,3.75F},.065F,.85F,wood);
            branch.rotation_degrees[2]=sign*66.F;
            auto& leaves=b.box("Garden pine needle cloud",{x+sign*.52F,yy+.18F,3.75F},{1.08F,.29F,.85F},foliage);
            leaves.kind=AssetObjectKind::Sphere;leaves.segments=9;
        }
    }
    b.finish();
}

inline void refine_modern(AssetDocument& d) {
    Builder b{d};
    const auto wood=b.material("Warm natural timber eaves soffit");
    const auto metal=b.material("Dark architectural aluminum trim");
    const auto glass=b.material("Recessed blue architectural glass");
    const auto wall=b.material("Light sprayed plaster lower wall");
    const auto paving=b.material("Precision concrete motor court pavers");
    const auto lining=b.material("Warm glowing evening interior");
    const auto light=b.material("Warm golden recessed LED illumination");
    const auto slate=b.material("Dark slate upper facade siding");
    const auto stone=b.material("Dark textured granite privacy wall");
    d.materials[stone].texture="wall_concrete_stained_01";
    d.materials[stone].base_color={.40F,.42F,.41F,1};d.materials[stone].texture_scale_m=1.6F;
    d.materials[stone].name="Dark gray textured privacy wall";
    d.materials[wall].base_color={.94F,.91F,.83F,1};d.materials[wall].texture_scale_m=1.8F;
    d.materials[slate].base_color={.62F,.62F,.57F,1};d.materials[slate].texture_scale_m=1.5F;
    d.materials[wood].base_color={.78F,.63F,.44F,1};d.materials[wood].texture_scale_m=1.1F;
    d.materials[glass].name="Architectural clear glazing";d.materials[glass].base_color={.20F,.26F,.25F,.20F};
    d.materials[glass].reflectivity=.28F;
    d.materials[lining].base_color={.50F,.43F,.32F,1};
    b.split_frames();
    std::erase_if(d.objects,[](const auto& o) {
        return o.name=="Atrium interior warm feature wash" || o.name.starts_with("Atrium stair ") ||
            o.name=="Atrium horizontal transom" || o.name=="Atrium vertical mullion" ||
            o.name.ends_with("window glow") || o.name=="Upper slit window warm glow";
    });
    for(auto& o:d.objects) {
        if(o.name=="Atrium interior rear wall") {o.position[2]=-.60F;o.face_materials.fill(wood);}
        if(o.name=="Atrium glass curtain")o.dimensions[2]=.018F;
        if(o.name=="AC fan grille" || o.name=="Heat pump fan grille")o.rotation_degrees[2]=90;
        if(o.name=="Rainwater downpipe") {
            const bool left=o.position[0]<0;
            o.position[0]=left?-6.74F:6.74F;o.position[2]=-4.75F;
            o.position[1]=left?1.80F:3.12F;o.dimensions[1]=left?3.38F:5.95F;
        }
        if(o.name=="Rainwater hopper head") {
            const bool left=o.position[0]<0;
            o.position[0]=left?-6.74F:6.74F;o.position[2]=-4.75F;o.position[1]=left?3.49F:6.095F;
        }
        if(o.name=="Rain shoe") {o.position[0]=o.position[0]<0?-6.74F:6.74F;o.position[2]=-4.75F;}
    }
    for(float x:{-6.74F,6.74F}) {
        const bool left=x<0;const float yy=left?3.49F:6.095F;
        b.box("Domestic flat roof outlet elbow",{x,yy,-4.95F},{.09F,.09F,.50F},metal);
        b.box("Domestic flat roof rear gutter",{left?-4.3F:4.25F,yy,-5.16F},{left?5.5F:5.9F,.09F,.09F},metal);
    }
    b.box("Atrium upper left timber return",{-2.0F,4.77F,-1.40F},{.16F,2.44F,6.40F},wood);
    b.box("Atrium upper rear weather wall",{-.10F,4.70F,-4.60F},{4.0F,2.60F,.22F},wood);
    // Restrained two-storey timber/glass bay. A real staircase is visible
    // through the existing authored-glazing pass, with no emissive wall sheet.
    for(float x:{-1.88F,0.F,1.88F})b.box("Atrium timber mullion",{x,3.15F,1.78F},{.075F,5.35F,.12F},wood);
    for(float y:{.48F,3.48F,5.82F})b.box("Atrium timber transom",{0,y,1.78F},{3.8F,.075F,.12F},wood);
    for(int i=0;i<18;++i) {
        const float x=-1.70F+.20F*static_cast<float>(i),y=.61F+.163F*static_cast<float>(i);
        b.box("Atrium oak stair tread",{x,y,.72F},{.23F,.075F,.85F},wood);
    }
    auto& stringer=b.box("Atrium stair steel stringer",{0,1.94F,.72F},{4.48F,.12F,.10F},metal);
    stringer.rotation_degrees[2]=39.18F;
    for(float x:{-.95F,.95F})b.box("Atrium wall light strip",{x,4.70F,-.47F},{.025F,1.35F,.04F},light);
    // These existing front holes receive recessed sashes instead of full
    // opening-sized frame plates. Rear and side openings have matching units.
    for(float x:{-6.6F,6.6F}) {
        const float sign=x<0?-1.F:1.F;
        if(x<0) {
            b.window("Service side door",{x,1.54F,-2.4F},1.F,2.20F,glass,metal,wood,true,sign);
            b.window("Kitchen side sash",{x,2.F,-.4F},1.60F,1.20F,glass,metal,lining,true,sign);
        } else {
            for(float z:{-2.4F,-.4F}) {
                b.window("Ground side sash",{x,2.05F,z},1.60F,1.10F,glass,metal,lining,true,sign);
                b.window("Upper side sash",{x,4.95F,z},1.20F,1.10F,glass,metal,lining,true,sign);
            }
        }
    }
    for(float x:{3.2F,5.2F})b.window("Upper rear bedroom sash",{x,4.9F,-4.60F},1.80F,1.40F,glass,metal,lining,false,-1);
    // A few visible timber joints establish the scale of the deep soffit.
    auto& boards=b.box("Domestic canopy timber joints",{-2.65F,3.173F,3.0F},{.012F,.012F,2.50F},metal);
    boards.array_count[0]=26;boards.array_spacing[0]=.25F;
    b.box("Entrance genkan upper landing",{2.8F,.36F,2.66F},{1.55F,.16F,1.55F},paving);
    b.box("Entrance genkan middle step",{2.8F,.23F,3.61F},{1.55F,.14F,.34F},paving);
    b.box("Entrance genkan lower step",{2.8F,.12F,3.95F},{1.55F,.08F,.34F},paving);
    b.frame("Entrance oak surround",{2.8F,1.64F,1.84F},1.48F,2.48F,.15F,wood,false,false);
    auto& screen=b.box("Entrance timber privacy screen",{4.0F,1.81F,2.02F},{.055F,2.74F,.12F},wood);
    screen.array_count[2]=9;screen.array_spacing[2]=.13F;
    b.box("Entrance screen lower beam",{4.0F,.46F,2.55F},{.12F,.08F,1.22F},wood);
    b.box("Entrance screen upper beam",{4.0F,3.16F,2.55F},{.12F,.08F,1.22F},wood);
    for(float x:{-6.F,6.F})b.box("Canopy slim structural post",{x,1.65F,3.28F},{.09F,3.14F,.09F},metal);
    // Separate the pedestrian approach from parking with paving joints and
    // a low planted edge; the existing delivery and hose anchors stay valid.
    b.box("Entry approach paving",{2.8F,.085F,5.12F},{1.55F,.03F,2.02F},paving);
    for(float z:{4.35F,4.95F,5.55F})b.box("Domestic entry paving joint",{2.8F,.105F,z},{1.55F,.008F,.018F},metal);
    b.box("Entry gravel margin",{4.0F,.075F,5.12F},{.45F,.03F,2.02F},b.material("Dark landscape gravel and mulch"));
    // Warm linings sit behind the panes rather than glowing across the entire facade.
    for(float x:{3.F,4.4F,5.8F})b.box("Upper slit interior lining",{x,4.90F,1.56F},{.46F,1.30F,.035F},lining);
    for(float x:{-4.3F,5.F})b.box("Front curtain lining",{x,1.90F,1.51F},{x<0?2.20F:1.80F,1.20F,.035F},lining);
    // Opaque smaller residential panes keep their dark depth at city scale;
    // only the double-height atrium needs a furnished transparent interior.
    const auto residential_glass=static_cast<std::uint16_t>(d.materials.size());
    d.materials.push_back({"Residential dark pane","",.35F,.15F,0,{.10F,.16F,.18F,1},2.F});
    for(auto& o:d.objects)if(o.name.find("Atrium")==std::string::npos)
        for(auto& slot:o.face_materials)if(slot==glass)slot=residential_glass;
    b.finish();
}

inline AssetDocument distant(AssetDocument d) {
    std::erase_if(d.objects,[](const auto& o) {
        const auto& n=o.name;
        return n.starts_with("Domestic ") || n.starts_with("Terrace net ") ||
            ((n.ends_with(" jamb") || n.ends_with(" head sill") || n.ends_with(" meeting stile")) &&
                (n.find("window")!=std::string::npos || n.find("sash")!=std::string::npos || n.find("door frame")!=std::string::npos)) ||
            n.starts_with("Atrium oak stair") || n.starts_with("Atrium stair") ||
            n.starts_with("Heat pump") || n.starts_with("Water heater") || n.starts_with("AC ") ||
            n.starts_with("Electric meter") || n.starts_with("Gas meter") ||
            n.starts_with("Rainwater") || n.starts_with("Rain shoe") || n.starts_with("Kitchen exhaust") ||
            n.starts_with("Bathroom ventilation") || n.starts_with("Gate continuous stair") ||
            n.starts_with("Gate bronze vertical") || n.starts_with("Gate top landing");
    });
    for(auto& m:d.materials)if(m.name=="Architectural clear glazing") {
        m.name="Distant opaque glazing";m.base_color={.16F,.20F,.20F,1};
    }
    Builder{d}.finish();return d;
}
} // namespace metroplex::assets::estate_craft
