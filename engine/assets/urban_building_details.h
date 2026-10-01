#pragma once

#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <string>

// Internal authoring components for the built-in catalogue. Positions are
// metres, +Z is the street. No additional runtime catalogue or renderer.
namespace metroplex::assets {
// Applied after catalogue-specific rebuilding. Medium-density side walls
// retain their original body, roof and opening count; a bounded architectural
// treatment makes each use legible without hanging roof machinery on it.
inline void detail_urban_sidewalls(AssetDocument& doc,std::size_t variant) {
    if(doc.growable.density!=GrowableBuildingDensity::Medium ||
        doc.growable.use==GrowableBuildingUse::Industrial)return;
    const auto masses=doc.objects;
    std::uint32_t next_id=1;
    for(const auto& object:masses)next_id=std::max(next_id,object.id+1U);
    const auto add=[&](const char* name,std::array<float,3> p,std::array<float,3> size,
        std::uint16_t material,std::uint32_t rows=1,float pitch=0) {
        AssetObject object;object.id=next_id++;
        object.name=name;object.position=p;object.dimensions=size;object.face_materials.fill(material);
        object.array_count={1,rows,1};object.array_spacing={0,pitch,0};doc.objects.push_back(std::move(object));
    };
    const auto service_material=static_cast<std::uint16_t>(doc.materials.size());
    auto service=doc.materials[5];service.name="Sidewall service render";
    service.texture="wall_mortar_light_01";service.texture_scale_m=2.4F;
    for(unsigned c=0;c<3;++c)service.base_color[c]*=.84F;
    doc.materials.push_back(service);
    std::size_t mass_index=0;
    for(const auto& mass:masses) {
        if(mass.kind!=AssetObjectKind::Box || mass.dimensions[1]<6 ||
            mass.dimensions[0]<2.5F || mass.dimensions[2]<3.5F)continue;
        const float bottom=mass.position[1]-mass.dimensions[1]*.5F;
        const float top=mass.position[1]+mass.dimensions[1]*.5F;
        const float height=top-bottom-.30F;
        for(unsigned side=0;side<2;++side) {
            const float sign=side==0?-1.F:1.F;
            const unsigned grammar=static_cast<unsigned>((variant+side+mass_index)%3);
            const float x=mass.position[0]+sign*(mass.dimensions[0]*.5F+.042F);
            const float z=mass.position[2]-mass.dimensions[2]*(grammar==1?.34F:.30F);
            if(grammar==0) {
                add("Sidewall service spine",{x,bottom+height*.5F+.15F,z},{.075F,height,.78F},service_material);
                add("Sidewall rainwater leader",{x+sign*.075F,bottom+height*.5F+.12F,z-.23F},
                    {.085F,height,.085F},7);
                add("Sidewall pipe clips",{x+sign*.075F,bottom+height*.22F,z-.23F},
                    {.14F,.065F,.15F},7,2,height*.52F);
            } else if(grammar==1) {
                add("Sidewall vertical construction joint",{x,bottom+height*.5F+.15F,z},
                    {.026F,height,.035F},service_material);
                const auto rows=static_cast<std::uint32_t>(std::clamp(std::floor(height/5.6F),1.F,3.F));
                add("Sidewall floor construction joints",{x,bottom+2.85F,mass.position[2]},
                    {.027F,.025F,mass.dimensions[2]*.94F},service_material,rows,5.6F);
            } else {
                add("Sidewall utility reveal",{x,bottom+height*.5F+.15F,z},
                    {.060F,height,.38F},service_material);
                add("Sidewall utility head",{x+sign*.025F,top-.32F,z},
                    {.11F,.11F,.58F},7);
                add("Sidewall utility access panel",{x+sign*.025F,bottom+1.12F,z},
                    {.10F,.65F,.34F},7);
            }
        }
        ++mass_index;
    }
}

inline void detail_industrial_building(AssetDocument& doc) {
    doc.growable.theme = "japan";
    doc.provenance = "Metroplex Japanese industrial set v12; supported services and opaque process walls";
    if (doc.materials.size()==7U) doc.materials.push_back({});
    doc.materials[7] = {"Galvanized frames", "", .25F,.55F,0,
        {.38F,.42F,.42F,1},1.0F};
    doc.materials[0] = {"Factory cladding","wall_corrugated_zinc_bluegrey_02",
        .12F,.75F,0,{.80F,.83F,.82F,1},1.0F};
    doc.materials[6] = {"Daytime glazing","window01_dark",.22F,.35F,.25F,
        {.76F,.83F,.85F,1},1.2F};
    doc.materials[5] = {"Secondary facade","wall_concrete_stained_01",.06F,.82F,0,
        {.78F,.77F,.72F,1},3.0F};
    doc.materials[3] = {"Factory identification","sign_factory",0,.85F,0,{1,1,1,1},1};
    // Sheet metal, not black glass, on the service and processing masses.
    for (auto& o : doc.objects) {
        if (o.name=="Processing block" || o.name=="Service annex") {
            for (unsigned face=0;face<4U;++face) o.face_materials[face]=5U;
        }
        if (o.name=="Production hall" && (doc.name=="Local Warehouse" || doc.name=="Freight Processing"))
            for (unsigned face=0;face<4U;++face) o.face_materials[face]=5U;
        if (o.name=="Loading bay door row") o.face_materials.fill(7U);
    }
    const auto originals=doc.objects;
    const auto add=[&](std::string name, std::array<float,3> p,
        std::array<float,3> size, std::uint16_t mat,
        std::array<std::uint32_t,3> count= {1,1,1},
        std::array<float,3> spacing= {0,0,0}) {
        AssetObject o; o.id=static_cast<std::uint32_t>(doc.objects.size()+1);
        o.name=std::move(name); o.position=p; o.dimensions=size;
        o.face_materials.fill(mat); o.array_count=count; o.array_spacing=spacing;
        doc.objects.push_back(std::move(o));
    };
    for (const auto& o: originals) {
        if (o.name=="Service annex") {
            const float front=o.position[2]+o.dimensions[2]*.5F;
            add("Factory staff entrance",{o.position[0]+o.dimensions[0]*.25F,1.05F,front+.045F},
                {.80F,2.1F,.09F},7);
            add("Factory office window frame",{o.position[0]-o.dimensions[0]*.23F,1.65F,front+.045F},
                {o.dimensions[0]*.35F,.90F,.09F},7);
            add("Factory office window",{o.position[0]-o.dimensions[0]*.23F,1.65F,front+.10F},
                {o.dimensions[0]*.35F-.14F,.72F,.025F},6);
        }
        if (o.name=="Loading canopy") {
            const float bottom=o.position[1]-o.dimensions[1]*.5F;
            add("Factory canopy posts",{o.position[0]-o.dimensions[0]*.5F+.08F,
                bottom*.5F,o.position[2]+o.dimensions[2]*.5F-.12F},
                {.12F,bottom,.12F},7,{2,1,1},{o.dimensions[0]-.16F,0,0});
        }
        if (o.name=="Loading bay door row") {
            auto p=o.position; p[1]=.28F; p[2]+=.11F;
            auto count=o.array_count; count[1]=9;
            auto spacing=o.array_spacing; spacing[1]=.26F;
            add("Factory shutter slats",p,{o.dimensions[0]-.12F,.018F,.018F},4,count,spacing);
            p[1]=1.34F; p[0]-=o.dimensions[0]*.5F;
            add("Factory dock jambs",p,{.10F,2.68F,.12F},7,o.array_count,o.array_spacing);
            p[0]+=o.dimensions[0];
            add("Factory dock opposite jambs",p,{.10F,2.68F,.12F},7,o.array_count,o.array_spacing);
            if (doc.name=="Local Warehouse" || doc.name=="Freight Processing") {
                p=o.position;p[1]=.30F;p[2]+=.16F;p[0]-=o.dimensions[0]*.42F;
                add("Factory freight dock bumpers",p,{.16F,.60F,.20F},4,o.array_count,o.array_spacing);
            }
        }
        if (o.name=="Production hall") {
            const float side=o.position[0]-o.dimensions[0]*.5F;
            const float top=o.position[1]+o.dimensions[1]*.5F;
            add("Factory high window frames",{side-.04F,top-1.0F,-o.dimensions[2]*.28F},
                {.10F,.85F,1.2F},7,{1,1,3},{0,0,o.dimensions[2]*.28F});
            add("Factory high glazing",{side-.10F,top-1.0F,-o.dimensions[2]*.28F},
                {.025F,.65F,1.0F},6,{1,1,3},{0,0,o.dimensions[2]*.28F});
            add("Factory rear service door",{o.position[0],1.05F,-o.dimensions[2]*.5F-.04F},
                {.85F,2.1F,.08F},7);
            add("Factory ventilation slats",{o.position[0]+1.1F,2.7F,-o.dimensions[2]*.5F-.08F},
                {1.3F,.06F,.10F},7,{1,5,1},{0,.16F,0});
            const float opposite=o.position[0]+o.dimensions[0]*.5F;
            add("Factory side ventilation frames",{opposite+.04F,top-1.0F,o.dimensions[2]*.15F},
                {.08F,.80F,1.3F},7,{1,1,2},{0,0,o.dimensions[2]*.22F});
            add("Factory side ventilation blades",{opposite+.09F,top-1.30F,o.dimensions[2]*.15F},
                {.04F,.04F,1.14F},4,{1,5,2},{0,.15F,o.dimensions[2]*.22F});
            add("Factory rainwater pipe",{side-.09F,top*.5F,-o.dimensions[2]*.46F},
                {.10F,top,.10F},7);
            add("Factory entrance sign backing",{o.position[0],3.15F,o.dimensions[2]*.5F+.07F},
                {2.1F,.38F,.12F},7);
            doc.objects.back().face_materials[0]=3;
        }
        if (o.name=="Processing block") {
            const float top=o.position[1]+o.dimensions[1]*.5F;
            const float rear=o.position[2]-o.dimensions[2]*.5F;
            const float width=std::min(2.4F,o.dimensions[0]*.45F);
            // One authored, fully supported service unit replaces runtime lot-wide
            // panels/rails. Its footprint is derived from this roof, not the lot.
            add("Factory roof service plinth",{o.position[0],top+.10F,o.position[2]},
                {width+.24F,.20F,1.44F},7);
            add("Factory roof extraction unit",{o.position[0],top+.55F,o.position[2]},
                {width,.70F,1.20F},0);
            add("Factory extraction grille",{o.position[0],top+.31F,o.position[2]+.62F},
                {width-.16F,.04F,.04F},7,{1,4,1},{0,.15F,0});
            add("Factory process rear louvers",{o.position[0],top-1.6F,rear-.05F},
                {o.dimensions[0]*.58F,.07F,.10F},7,{1,6,1},{0,.19F,0});
            add("Factory process side louvers",{o.position[0]-o.dimensions[0]*.5F-.05F,top-1.6F,o.position[2]},
                {.10F,.07F,o.dimensions[2]*.5F},7,{1,6,1},{0,.19F,0});
        }
    }
}
inline void detail_urban_building(AssetDocument& doc, std::size_t variant) {
    const auto use = doc.growable.use;
    const bool industrial = use == GrowableBuildingUse::Industrial;
    const bool residential = use == GrowableBuildingUse::Residential;
    const bool commercial = use == GrowableBuildingUse::Commercial;
    const bool low = doc.growable.density == GrowableBuildingDensity::Low;
    // Calm mid-rise elevations are read as colour masses in the city portrait.
    // Reserve the busy photographed openings for residential/landmark families.
    const bool street_block = (variant >= 45U && variant <= 52U) ||
        (!residential && !industrial && doc.growable.density == GrowableBuildingDensity::Medium);
    const float w = doc.growable.footprint_width, d = doc.growable.footprint_depth;
    const auto box = [&](std::string name, std::array<float,3> p,
        std::array<float,3> size, std::uint16_t mat,
        std::array<std::uint32_t,3> count = {1,1,1},
        std::array<float,3> spacing = {0,0,0}) {
        AssetObject o;
        o.id = static_cast<std::uint32_t>(doc.objects.size()+1);
        o.name = std::move(name); o.position=p; o.dimensions=size;
        o.face_materials.fill(mat); o.array_count=count; o.array_spacing=spacing;
        doc.objects.push_back(std::move(o));
    };
    doc.growable.theme = "japan";
    doc.materials.push_back({"Sash and equipment", "", .22F,.52F,0.0F,
        {.42F,.46F,.47F,1},1.0F});
    doc.materials[6] = {"Daytime glazing","window01_dark",.18F,.35F,.65F,
        {.78F,.84F,.88F,1},1.2F};
    if (street_block) {
        // Quiet, blue-grey office ribbon panes contrast with the legacy
        // individually photographed windows. No emissive wall-sized texture.
        doc.materials[6] = {"Daytime glazing","",.32F,.28F,.16F,
            {.30F,.42F,.48F,1},1.2F};
    }
    if (industrial) {
        // Automated Plant: wall-sized interior photographs are not windows.
        doc.materials[0] = {"Facade","wall_corrugated_zinc_bluegrey_02",
            .12F,.72F,0.0F,{.76F,.80F,.81F,1},2.0F};
        box("Factory clerestory frames",{-w*.32F,8.4F,d*.48F+.025F},
            {1.35F,.88F,.10F},7,{5,1,1},{w*.12F,0,0});
        box("Factory clerestory glazing",{-w*.32F,8.4F,d*.48F+.083F},
            {1.18F,.68F,.025F},6,{5,1,1},{w*.12F,0,0});
        box("Factory administration window frames",{w*.31F,2.7F,d*.50F+.04F},
            {2.4F,1.1F,.12F},7);
        box("Factory administration glazing",{w*.31F,2.7F,d*.50F+.11F},
            {2.2F,.9F,.025F},6);
        return;
    }
    doc.provenance = "Metroplex Japanese urban set v10; shared facade and roof components";
    // Opaque massing; the window materials belong only to individual openings.
    doc.materials[0] = doc.materials[5]; doc.materials[0].name = "Facade";
    if (residential) {
        doc.provenance = "Metroplex Japanese apartment slabs v14; human-scale openings and sparse balcony life";
        doc.materials.push_back({"Balcony ceramic", "",0,.90F,0,{.43F,.29F,.21F,1},1});
        doc.materials.push_back({"Balcony foliage", "",0,.95F,0,{.25F,.36F,.20F,1},1});
        doc.materials.push_back({"Balcony linen", "",0,.95F,0,{.71F,.76F,.77F,1},1});
        // Fine plaster is quieter than strong horizontal siding at street scale.
        doc.materials[5].texture = variant%2==0 ? "wall_mortar_light_01" : "wall_microtile_warm_02";
        doc.materials[5].texture_scale_m = 2.0F;
        doc.materials[0] = doc.materials[5]; doc.materials[0].name="Facade";
        doc.materials[7].base_color = {.43F,.46F,.46F,1};
        doc.materials[6].reflectivity = .48F;
        doc.materials[6].roughness = .24F;
    }
    doc.materials[4].texture = commercial ? "wooddeck_used" : "wall_microtile_warm_02";
    doc.materials[4].texture_scale_m = 1.2F;
    // Keep the original massing; all broad vertical faces are opaque.
    for (auto& o : doc.objects) {
        if (o.dimensions[1]>3.0F && o.dimensions[0]>.8F && o.dimensions[2]>.8F) {
            for (std::size_t face=0;face<4;++face) o.face_materials[face]=5;
        }
    }
    // A crown must sit on a real tier, rather than hovering over its notch.
    for (auto& crown : doc.objects) {
        if (crown.name.find("crown")==std::string::npos) continue;
        const AssetObject* support=nullptr;
        const float bottom=crown.position[1]-crown.dimensions[1]*.5F;
        for (const auto& mass : doc.objects) {
            if (&mass==&crown || mass.kind!=AssetObjectKind::Box ||
                mass.dimensions[0]<1 || mass.dimensions[2]<1) continue;
            const float top=mass.position[1]+mass.dimensions[1]*.5F;
            if (std::abs(top-bottom)<.05F &&
                (!support || mass.dimensions[0]*mass.dimensions[2]>
                    support->dimensions[0]*support->dimensions[2])) support=&mass;
        }
        if (support) {
            crown.position[0]=support->position[0]; crown.position[2]=support->position[2];
            crown.dimensions[0]=std::min(crown.dimensions[0],support->dimensions[0]);
            crown.dimensions[2]=std::min(crown.dimensions[2],support->dimensions[2]);
        }
    }
    const auto masses=doc.objects;
    // Repeated framed openings on all four elevations of every rectangular
    // wing/tier, not just the first tower. Arrays keep authoring size bounded.
    for (const auto& mass : masses) {
        if (mass.kind!=AssetObjectKind::Box || mass.dimensions[1]<3.1F ||
            mass.dimensions[0]<1.4F || mass.dimensions[2]<1.4F) continue;
        const float base=mass.position[1]-mass.dimensions[1]*.5F;
        const float start=base<.1F ? 3.15F : base+.65F;
        const float available=base+mass.dimensions[1]-start-.35F;
        if (available<1.0F) continue;
        const auto rows=static_cast<std::uint32_t>(std::max(1.0F,std::floor(available/2.8F)));
        const float pitch=available/static_cast<float>(rows);
        const float wh=std::min(residential ? 1.50F : 1.85F,pitch-.45F);
        for (int face=0;face<4;++face) {
            const bool side=face>=2; const float sign=face%2==0 ? 1.0F : -1.0F;
            const float span=mass.dimensions[side ? 2 : 0];
            const bool ribbon=street_block && !side;
            const auto cols=static_cast<std::uint32_t>(std::max(1.0F,std::floor(span/(residential ? (side ? 4.8F : 3.0F) : ribbon ? 3.2F : 2.1F))));
            const float spacing=span/static_cast<float>(cols);
            const bool balcony_opening=residential && face==0;
            const float opening_height=balcony_opening ? std::min(2.1F,pitch-.45F) : wh;
            const float ww=ribbon ? spacing-.22F : std::min(balcony_opening ? 2.5F : residential && side ? .75F : 1.65F,spacing-.50F);
            const float along=-span*.5F+spacing*.5F;
            std::array<float,3> p=mass.position;
            p[1]=start+opening_height*.5F;
            p[side ? 2 : 0]+=along;
            p[side ? 0 : 2]+=sign*(mass.dimensions[side ? 0 : 2]*.5F+.035F);
            std::array<std::uint32_t,3> count=side ?
                std::array<std::uint32_t,3>{1,rows,cols} : std::array<std::uint32_t,3>{cols,rows,1};
            std::array<float,3> step=side ? std::array<float,3>{0,pitch,spacing} :
                std::array<float,3>{spacing,pitch,0};
            // A 7 cm border repeated around every opening reads as a bright
            // ladder from the city camera. Keep ordinary aluminium sashes at
            // 3--4 cm; use actual wall piers for the broad facade rhythm.
            const float frame_border = ribbon ? .06F : .08F;
            box("Urban window frames "+mass.name,p,
                side ? std::array<float,3>{.10F,opening_height+frame_border,ww+frame_border} :
                    std::array<float,3>{ww+frame_border,opening_height+frame_border,.10F},7,count,step);
            p[side ? 0 : 2]+=sign*.066F;
            box("Urban window glazing "+mass.name,p,
                side ? std::array<float,3>{.025F,opening_height,ww} :
                    std::array<float,3>{ww,opening_height,.025F},6,count,step);
            p[side ? 0 : 2]+=sign*.023F;
            box("Urban sash mullions "+mass.name,p,
                side ? std::array<float,3>{.035F,opening_height,.045F} :
                    std::array<float,3>{.045F,opening_height,.035F},7,count,step);
            if (residential && face==0) {
                p[0]=mass.position[0]; p[1]-=opening_height*.5F+.13F;
                p[2]=mass.position[2]+mass.dimensions[2]*.5F+.45F;
                const std::array<std::uint32_t,3> bands{1,rows,1};
                const std::array<float,3> band_step{0,pitch,0};
                box("Apartment balcony slabs",p,{span,.12F,.95F},2,bands,band_step);
                p[1]+=.53F; p[2]+=.43F;
                box("Apartment balcony guards",p,{span,.88F,.09F},5,bands,band_step);
                // End cheeks make the continuous balcony visibly attached.
                p[0]-=span*.5F-.055F; p[2]-=.40F;
                box("Apartment balcony end cheeks",p,{.11F,.88F,.88F},5,
                    {2,rows,1},{span-.11F,pitch,0});
                const float floor=start-.07F;
                const float wall=mass.position[2]+mass.dimensions[2]*.5F;
                // Broad continuous balconies remain calm. Only actual multiple
                // bays get party screens; never subdivide a single small flat.
                if (cols>1) box("Balcony party screens",
                    {mass.position[0]-span*.5F+spacing,floor+.85F,wall+.43F},
                    {.035F,1.7F,.68F},7,{cols-1,rows,1},{spacing,pitch,0});
                // Three floor cohorts, one deliberately empty. Bounded arrays
                // keep high rises cheap, with different sides per catalogue seed.
                for (unsigned cohort=0;cohort<2 && cohort<rows;++cohort) {
                    const unsigned first=(cohort+variant)%3;
                    if (first>=rows) continue;
                    const std::array<std::uint32_t,3> repeat{1,1+(rows-1-first)/3,1};
                    const std::array<float,3> stride{0,pitch*3,0};
                    const float y=floor+pitch*first;
                    const float x=mass.position[0]+((variant+cohort)%2 ? -1.F:1.F)*(span*.5F-.53F);
                    if (cohort==0) {
                        box("Balcony AC feet",{x,y+.06F,wall+.32F},{.72F,.12F,.38F},7,repeat,stride);
                        box("Balcony AC cabinet",{x,y+.39F,wall+.32F},{.68F,.54F,.32F},7,repeat,stride);
                        box("Balcony AC grille",{x,y+.40F,wall+.49F},{.48F,.32F,.02F},4,repeat,stride);
                        const float cx=mass.position[0]-span*.16F;
                        box("Balcony clothes bracket left",{cx-.50F,y+1.65F,wall+.31F},{.04F,.06F,.58F},7,repeat,stride);
                        box("Balcony clothes bracket right",{cx+.50F,y+1.65F,wall+.31F},{.04F,.06F,.58F},7,repeat,stride);
                        box("Balcony clothes pole",{cx,y+1.69F,wall+.57F},{1.18F,.035F,.035F},7,repeat,stride);
                        box("Balcony hanging towel",{cx-.28F,y+1.37F,wall+.57F},{.30F,.61F,.018F},10,repeat,stride);
                        box("Balcony hanging linen",{cx+.21F,y+1.44F,wall+.57F},{.36F,.47F,.018F},10,repeat,stride);
                    } else {
                        box("Balcony planter",{x,y+.16F,wall+.40F},{.42F,.32F,.38F},8,repeat,stride);
                        box("Balcony plant",{x,y+.71F,wall+.40F},{.34F,.78F,.30F},9,repeat,stride);
                        doc.objects.back().kind=AssetObjectKind::Cylinder;
                        doc.objects.back().segments=7;
                    }
                }
                // A single small receiver on selected buildings, not every flat.
                if (variant%3==1) {
                    const float x=mass.position[0]+span*.5F-.28F;
                    box("Balcony dish mount",{x,floor+1.01F,wall+.72F},{.04F,.42F,.04F},7);
                    box("Balcony satellite dish",{x,floor+1.20F,wall+.72F},{.40F,.07F,.40F},7);
                    auto& dish=doc.objects.back();dish.kind=AssetObjectKind::Cylinder;
                    dish.segments=10;dish.rotation_degrees={60,0,0};
                }
            }
        }
    }
    // Split the first-floor photo into human-scale bays with structural piers.
    for (auto& o : doc.objects) {
        if (o.name=="Shopfront" || o.name=="Continuous shopfront" ||
            o.name=="Office lobby" || o.name=="Residential entrance bay") {
            o.position[1]=1.35F; o.dimensions[1]=2.4F;
            o.face_materials[0]=6;
        }
    }
    const float front=d*.5F;
    const float frontage=w*(commercial ? .90F : .50F);
    const auto bays=static_cast<std::uint32_t>(std::max(2.0F,std::floor(frontage/1.7F)));
    const float spacing=frontage/static_cast<float>(bays);
    box("Street frontage piers",{-frontage*.5F,1.4F,front+.17F},
        {.12F,2.8F,.18F},7,{bays+1,1,1},{spacing,0,0});
    box("Street frontage transom",{0,2.55F,front+.18F},{frontage,.12F,.16F},7);
    box("Street frontage sill",{0,.22F,front+.18F},{frontage,.16F,.18F},2);
    if (commercial && !low) {
        // Separate tenants at human scale, with an entrance and contrasting
        // sign/awning for each bay. All fittings attach to the real +Z wall.
        const auto sign_material=static_cast<std::uint16_t>(doc.materials.size());
        doc.materials.push_back({"Tenant identification","sign_shop",0,.70F,.12F,
            {.92F,.90F,.80F,1},1});
        const auto awning_material=static_cast<std::uint16_t>(doc.materials.size());
        constexpr std::array<std::array<float,4>,4> awning_colors{{
            {.20F,.34F,.30F,1},{.46F,.23F,.19F,1},
            {.24F,.32F,.43F,1},{.53F,.46F,.32F,1}}};
        doc.materials.push_back({"Tenant canvas","",0,.93F,0,
            awning_colors[variant%4U],1});
        const auto shutter_material=static_cast<std::uint16_t>(doc.materials.size());
        doc.materials.push_back({"Tenant shutter","",.12F,.72F,0,
            {.44F,.46F,.44F,1},1});
        const auto tenants=static_cast<std::uint32_t>(std::clamp(std::floor(w/4.0F),2.0F,4.0F));
        const float tenant_pitch=w*.90F/static_cast<float>(tenants);
        // Keep the named entrance canopy, but use it for the first tenant.
        for (auto& o:doc.objects) if (o.name=="Entrance canopy") {
            o.position={-w*.45F+tenant_pitch*.5F,2.90F,front+.42F};
            o.dimensions={tenant_pitch-.14F,.13F,.82F};
            o.face_materials.fill(4U);
        }
        for (std::uint32_t tenant=0;tenant<tenants;++tenant) {
            const float x=-w*.45F+tenant_pitch*(static_cast<float>(tenant)+.5F);
            const float sign_width=std::min(tenant_pitch-.42F,3.36F);
            const float sign_height=sign_width*.25F;
            box("Tenant sign backing",{x,3.02F+sign_height*.5F,front+.21F},
                {sign_width+.08F,sign_height+.06F,.12F},awning_material);
            box("Tenant sign face",{x,3.02F+sign_height*.5F,front+.278F},
                {sign_width,sign_height,.018F},sign_material);
            if (tenant>0) {
                box("Tenant awning",{x,2.88F,front+.43F},
                    {tenant_pitch-.16F,.12F,.84F},awning_material);
                box("Tenant awning valance",{x,2.77F,front+.84F},
                    {tenant_pitch-.16F,.17F,.035F},awning_material);
            }
            const bool shutter=(variant%3U==0U && tenant+1U==tenants);
            if (shutter) {
                box("Tenant closed shutter",{x,1.36F,front+.30F},
                    {tenant_pitch-.30F,2.22F,.06F},shutter_material);
                box("Tenant shutter seams",{x,.36F,front+.337F},
                    {tenant_pitch-.32F,.025F,.014F},7,{1,12,1},{0,.17F,0});
            } else {
                const float door_x=x-tenant_pitch*.22F;
                box("Tenant door jambs",{door_x-.38F,1.30F,front+.31F},
                    {.065F,2.20F,.065F},7,{2,1,1},{.76F,0,0});
                box("Tenant door handle",{door_x+.25F,1.18F,front+.37F},
                    {.035F,.36F,.055F},7);
            }
        }
    }
    box("Ground side window frames",{-w*.5F-.035F,1.55F,d*.22F},
        {.10F,1.6F,1.8F},7,{2,1,1},{w+.07F,0,0});
    box("Ground side window glazing",{-w*.5F-.10F,1.55F,d*.22F},
        {.025F,1.42F,1.62F},6,{2,1,1},{w+.20F,0,0});
    box("Street entrance door frame",{-w*.20F,1.25F,front+.25F},{.92F,2.4F,.09F},7);
    box("Street entrance door glass",{-w*.20F,1.25F,front+.305F},{.76F,2.22F,.025F},6);
    box("Street entrance door handle",{-w*.20F+.27F,1.20F,front+.34F},{.035F,.4F,.05F},7);
    box("Street entrance threshold",{-w*.20F,.09F,front+.32F},{1.05F,.18F,.6F},2);
    box("Tenant directory mounting",{w*.32F,1.6F,front+.16F},{.4F,.68F,.12F},7);
    box("Tenant directory plates",{w*.32F,1.4F,front+.23F},{.32F,.12F,.025F},4,{1,3,1},{0,.18F,0});
    box("Rear service door",{-w*.2F,1.15F,-d*.5F-.04F},{.85F,2.3F,.08F},7);
    // Equipment is anchored to the highest solid roof, with a visible plinth.
    const AssetObject* roof=nullptr;
    for (const auto& mass : masses) {
        if (mass.kind!=AssetObjectKind::Box || mass.dimensions[1]<1.0F ||
            mass.dimensions[0]<1.4F || mass.dimensions[2]<1.4F) continue;
        if (!roof || mass.position[1]+mass.dimensions[1]*.5F>
            roof->position[1]+roof->dimensions[1]*.5F) roof=&mass;
    }
    if (roof) {
        const float top=roof->position[1]+roof->dimensions[1]*.5F;
        // A roof is its own mineral/waterproof surface, never the facade tint.
        // Keep real-world UV scale while varying membrane colour by building.
        if (!low) {
            constexpr std::array<std::array<float,4>,4> membranes{{
                {.50F,.55F,.53F,1}, {.60F,.60F,.55F,1},
                {.43F,.49F,.51F,1}, {.63F,.62F,.58F,1}}};
            doc.materials[1]={"Roof","roof_waterproof_concrete_01",.03F,.93F,0,
                membranes[variant%membranes.size()],2.4F};
        }
        const float rw=std::min(1.6F,roof->dimensions[0]*.42F);
        const float rd=std::min(1.3F,roof->dimensions[2]*.40F);
        const float plant_x=roof->position[0]+(!low ? roof->dimensions[0]*
            (residential && variant%3==0 ? -.20F : variant%2 ? .19F : -.17F) : 0);
        const float plant_z=roof->position[2]+(!low ? roof->dimensions[2]*.13F : 0);
        for (auto& o : doc.objects) if (o.name=="Roof equipment") {
            o.position={plant_x,top+.55F,plant_z};
            o.dimensions={rw,.70F,rd}; o.face_materials.fill(7);
        }
        box("Urban roof service plinth",{plant_x,top+.10F,plant_z},
            {rw+.15F,.20F,rd+.15F},2);
        box("Urban roof service louvers",{plant_x,top+.32F,plant_z+rd*.5F+.015F},
            {rw*.8F,.035F,.03F},4,{1,5,1},{0,.10F,0});
        if (!low) {
            // A compact service cluster leaves readable roof space between
            // access, plant and parapets instead of repeating a single HVAC box.
            const float sx = roof->dimensions[0];
            const float sz = roof->dimensions[2];
            const float cx = roof->position[0];
            const float cz = roof->position[2];
            if (sx > 5.0F && sz > 5.0F) {
                const float ax = cx + sx * (variant%2 ? -.28F : .28F);
                const float az = cz - sz * .25F;
                box("Roof stair access house",{ax,top+.95F,az},{1.35F,1.90F,1.65F},2);
                box("Roof access cap",{ax,top+1.95F,az},{1.48F,.12F,1.78F},7);
                box("Roof access steel door",{ax,top+.84F,az+.837F},{.72F,1.65F,.035F},7);
                // Office plant is compact; residential roofs need plumbing
                // vents and a tank, not the same disconnected factory duct.
                const float vent_x=cx+sx*(variant%2 ? .29F : -.29F);
                box("Roof exhaust stems",{vent_x,top+.28F,cz-sz*.23F},
                    {.16F,.56F,.16F},7);
                box("Roof exhaust rain caps",{vent_x,top+.60F,cz-sz*.23F},
                    {.29F,.08F,.29F},7);
                if (residential && variant % 3 == 0) {
                    box("Roof water tank legs",{cx+sx*.24F-.40F,top+.25F,cz+sz*.24F-.32F},
                        {.10F,.50F,.10F},7,{2,1,2},{.80F,0,.64F});
                    box("Roof water tank",{cx+sx*.24F,top+.93F,cz+sz*.24F},
                        {1.05F,.95F,.90F},2);
                    box("Roof water tank lid",{cx+sx*.24F,top+1.43F,cz+sz*.24F},
                        {1.12F,.08F,.97F},7);
                }
            }
            box("Urban roof coping front rear",{roof->position[0],top+.10F,
                roof->position[2]-roof->dimensions[2]*.5F+.06F},
                {roof->dimensions[0],.20F,.12F},7,{1,1,2},{0,0,roof->dimensions[2]-.12F});
            box("Urban roof coping sides",{roof->position[0]-roof->dimensions[0]*.5F+.06F,
                top+.10F,roof->position[2]},
                {.12F,.20F,roof->dimensions[2]-.24F},7,{2,1,1},{roof->dimensions[0]-.12F,0,0});
        }
    }
    if (low && commercial) {
        // Low shop roofs and all four elevations dominate the station portrait.
        // Distinct, quiet material families avoid a row of identical brown boxes;
        // the shop front remains attached to its real +Z entrance.
        constexpr std::array<std::array<float,4>,4> shop_walls{{
            {.84F,.80F,.68F,1}, {.63F,.73F,.71F,1},
            {.73F,.59F,.49F,1}, {.76F,.78F,.73F,1}}};
        constexpr std::array<std::array<float,4>,4> shop_canvas{{
            {.24F,.38F,.31F,1}, {.42F,.23F,.18F,1},
            {.22F,.31F,.43F,1}, {.44F,.37F,.25F,1}}};
        const auto shop_variant=variant%4U;
        doc.materials[5].texture=shop_variant==2U ? "wall_microtile_warm_02" : "wall_mortar_light_01";
        doc.materials[5].base_color=shop_walls[shop_variant];
        doc.materials[0]=doc.materials[5]; doc.materials[0].name="Facade";
        doc.materials[4].texture="";
        doc.materials[4].base_color=shop_canvas[shop_variant];
        box("Shop canvas awning",{0,2.96F,front+.44F},{w*.88F,.12F,.88F},4);
        box("Shop canvas valance",{0,2.81F,front+.875F},{w*.88F,.24F,.035F},4);
        // Rear upper openings matter in an orbiting camera: no fake shopfront
        // or door leading into the neighbouring lot. Keep ground service access.
        const auto rear_bays=static_cast<std::uint32_t>(w>=7.0F ? 3U:2U);
        const float rear_pitch=w*.50F/static_cast<float>(rear_bays-1U);
        box("Shop rear window frames",{-w*.25F,4.02F,-d*.5F-.045F},
            {.82F,.96F,.09F},7,{rear_bays,1,1},{rear_pitch,0,0});
        box("Shop rear window glazing",{-w*.25F,4.02F,-d*.5F-.10F},
            {.67F,.80F,.025F},6,{rear_bays,1,1},{rear_pitch,0,0});
        box("Shop rear service door",{w*.28F,1.02F,-d*.5F-.045F},
            {.78F,2.04F,.08F},7);
        box("Shop rear service canopy",{w*.28F,2.22F,-d*.5F-.27F},
            {1.08F,.10F,.54F},1);
        const float fascia_width=std::min(w*.80F,3.6F);
        const float fascia_height=fascia_width*.25F;
        box("Shop sign backing",{0,3.14F+fascia_height*.5F,front+.09F},
            {fascia_width,fascia_height,.13F},4);
        doc.materials.push_back({"Shop identification","sign_shop",0,.85F,0,{1,1,1,1},1});
        doc.objects.back().face_materials[0]=static_cast<std::uint16_t>(doc.materials.size()-1);
        if (variant==8) {
            box("Grocery produce bins",{w*.23F,.40F,front+.45F},{.40F,.55F,.44F},4,{2,1,1},{.48F,0,0});
            box("Grocery produce trays",{w*.23F,.70F,front+.45F},{.35F,.10F,.38F},7,{2,1,1},{.48F,0,0});
        } else if (variant==9) {
            box("Cafe menu frame",{w*.28F,.70F,front+.5F},{.45F,1.05F,.12F},4);
            box("Cafe menu inset",{w*.28F,.75F,front+.57F},{.35F,.72F,.025F},7);
            box("Cafe bench seat",{-w*.35F,.48F,front+.43F},{.64F,.10F,.38F},4);
            box("Cafe bench legs",{-w*.40F,.23F,front+.43F},{.07F,.46F,.3F},7,{2,1,1},{.5F,0,0});
        } else {
            box("Arcade canopy columns",{-w*.43F,1.45F,front+.62F},{.13F,2.9F,.13F},7,{3,1,1},{w*.43F,0,0});
            box("Arcade tenant sign divisions",{-w*.28F,3.36F,front+.18F},{.07F,.45F,.04F},7,{3,1,1},{w*.28F,0,0});
        }
    } else if (low) {
        doc.materials.push_back({"Office identification","sign_office",0,.85F,0,{1,1,1,1},1});
        box("Office entrance nameplate",{0,3.10F,front+.78F},{1.25F,.32F,.06F},7);
        doc.objects.back().face_materials[0]=static_cast<std::uint16_t>(doc.materials.size()-1);
        if (variant==22) box("Studio timber entry fins",{w*.28F,1.5F,front+.25F},
            {.065F,2.7F,.18F},4,{4,1,1},{.12F,0,0});
        if (variant==23) box("Accountants stone portal lintel",{-w*.20F,2.7F,front+.30F},{1.2F,.18F,.24F},4);
        if (variant==24) box("Design studio brise soleil",{w*.20F,2.9F,front+.35F},{w*.35F,.045F,.06F},7,{1,1,5},{0,0,.10F});
    }
    for (std::size_t i=0;i<doc.objects.size();++i) doc.objects[i].id=static_cast<std::uint32_t>(i+1);
}
} // namespace metroplex::assets
