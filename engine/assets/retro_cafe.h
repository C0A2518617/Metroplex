#pragma once

#include "engine/assets/asset_builder.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <utility>

namespace metroplex::assets {

// Built-in 9 keeps the published Neighborhood Cafe identity and 5 x 6.5 m
// selection footprint. +Z faces the street. The 1.16 m right-hand doorway
// and its route to the rear stay free of furniture.
inline void rebuild_retro_cafe(AssetDocument& doc) {
    doc.objects.clear();
    doc.appearances.clear();
    doc.mesh_path.clear();
    doc.provenance="Metroplex Komorebi retro kissaten v5; original metre-authored geometry";
    doc.growable.theme="japan";
    doc.preview.camera="orbit:32,24,32";
    doc.materials={
        {"Warm small-shop sprayed plaster","wall_sprayed_plaster_smallshop_02",.02F,.87F,0,{.96F,.93F,.85F,1},1.8F}, // 0
        {"Muted painted metal roof","roof_metal_folded_smallshop_02",.06F,.77F,0,{.76F,.79F,.72F,1},3.5F}, // 1
        {"Small-shop stone threshold","concrete001",.02F,.92F,0,{.69F,.68F,.62F,1},1.4F}, // 2
        {"Aged walnut joinery","cafe_refine_walnut_v01",.08F,.56F,0,{.92F,.88F,.82F,1},1.F}, // 3
        {"Dark walnut counter","cafe_refine_walnut_v01",.08F,.60F,0,{.82F,.78F,.72F,1},1.F}, // 4
        {"Cream mosaic waist tile","wall_microtile_warm_02",.02F,.88F,0,{.88F,.82F,.72F,1},.82F}, // 5
        {"Deep green painted dado","",.03F,.83F,0,{.20F,.31F,.25F,1},1}, // 6
        {"Interior cream","",.01F,.92F,0,{.98F,.88F,.71F,1},1}, // 7
        {"Burgundy awning cloth","",.01F,.94F,0,{.38F,.19F,.22F,1},1}, // 8
        {"Komorebi Japanese sign","sign_cafe_komorebi",.01F,.84F,0,{1,1,1,1},1}, // 9
        {"Blackboard green","",.02F,.91F,0,{.10F,.17F,.14F,1},1}, // 10
        {"Chalk ivory","",.01F,.96F,0,{.87F,.84F,.71F,1},1}, // 11
        {"Warm cafe brass","",.30F,.49F,0,{.61F,.48F,.24F,1},1}, // 12
        {"Cushion oxblood","",.01F,.94F,0,{.36F,.16F,.18F,1},1}, // 13
        {"Coffee dark","",.01F,.93F,0,{.24F,.13F,.08F,1},1}, // 14
        {"Cream dessert","",.01F,.92F,0,{.91F,.77F,.51F,1},1}, // 15
        {"Fruit red","",.01F,.88F,0,{.66F,.19F,.16F,1},1}, // 16
        {"Metropolitan continuous emission kissaten lamp","",.03F,.68F,.62F,{1.0F,.81F,.54F,1},1}, // 17
        {"Metropolitan continuous emission kissaten shelf niche","",.01F,.90F,.025F,{.97F,.82F,.60F,1},1}, // 18
        {"Architectural clear glazing","",.25F,.18F,0,{.70F,.80F,.84F,.10F},1}, // 19
        {"Metropolitan continuous emission kissaten interior wall","",.01F,.91F,0,
            {.86F,.72F,.53F,1},1}, // 20: actual paint, lit by the local room field
        {"Warm checker vinyl floor","cafe_refine_floor_v01",.10F,.68F,0,{.95F,.93F,.89F,1},1.212F}, // 21
        {"Cafe graphite rainwater metal","",.12F,.68F,0,{.28F,.30F,.28F,1},1}, // 22
        {"Cafe equipment ivory enamel","",.14F,.62F,0,{.70F,.72F,.68F,1},1}, // 23
    };
    const auto box=[&](const char* name,float x,float y,float z,
                       float sx,float sy,float sz,std::uint16_t mat)->AssetObject& {
        AssetObject object;
        object.id=static_cast<std::uint32_t>(doc.objects.size()+1U);
        object.name=name;object.position={x,y,z};object.dimensions={sx,sy,sz};
        object.face_materials.fill(mat);
        doc.objects.push_back(std::move(object));
        return doc.objects.back();
    };
    const auto cylinder=[&](const char* name,float x,float y,float z,
                            float diameter,float height,std::uint16_t mat,
                            std::uint32_t segments=8U)->AssetObject& {
        auto& object=box(name,x,y,z,diameter,height,diameter,mat);
        object.kind=AssetObjectKind::Cylinder;object.segments=segments;
        return object;
    };
    const auto sphere=[&](const char* name,float x,float y,float z,
                          float sx,float sy,float sz,std::uint16_t mat)->AssetObject& {
        auto& object=box(name,x,y,z,sx,sy,sz,mat);
        object.kind=AssetObjectKind::Sphere;object.segments=6U;
        return object;
    };

    // A low, grounded one-storey shell. The front and side window openings
    // are actual voids, so the rear counter remains visible from the street.
    box("Cafe stone floor",0,.075F,0,4.78F,.15F,6.16F,2);
    box("Cafe checker vinyl floor",0,.156F,0,4.44F,.012F,5.90F,21);
    box("Cafe cream ceiling",0,2.972F,0,4.44F,.028F,5.90F,7);
    box("Cafe threshold landing",1.34F,.055F,3.06F,1.18F,.11F,.28F,2);
    box("Cafe back wall left",-.78F,1.55F,-3.03F,3.04F,2.90F,.16F,0);
    box("Cafe back wall door head",1.29F,2.57F,-3.03F,1.10F,.86F,.16F,0);
    box("Cafe back wall right",2.09F,1.55F,-3.03F,.42F,2.90F,.16F,0);
    box("Cafe rear service door",1.29F,1.11F,-3.04F,1.14F,2.08F,.22F,3);
    box("Cafe rear door pull",.97F,1.18F,-3.18F,.035F,.29F,.04F,12);
    box("Cafe rear green dado left",-.78F,.55F,-3.12F,3.04F,.95F,.018F,6);
    box("Cafe rear green dado right",2.09F,.55F,-3.12F,.42F,.95F,.018F,6);
    for(float side:{-1.F,1.F}) {
        const float x=side*2.31F;
        box("Cafe side wall below window",x,.56F,0,.16F,.96F,6.04F,0);
        box("Cafe side wall above window",x,2.73F,0,.16F,.54F,6.04F,0);
        box("Cafe side front pier",x,1.75F,2.26F,.16F,1.42F,1.52F,0);
        box("Cafe side rear pier",x,1.75F,-1.81F,.16F,1.42F,2.42F,0);
        box("Cafe side deep-green dado",x+side*.083F,.55F,0,.018F,.95F,6.04F,6);
        for(float z:{-0.58F,1.51F})
            box("Cafe side timber window jamb",x+side*.09F,1.75F,z,
                .055F,1.46F,.075F,3);
        for(float y:{1.04F,2.46F})
            box("Cafe side timber window rail",x+side*.09F,y,.465F,
                .075F,.06F,2.15F,3);
        box("Cafe side window meeting stile",x+side*.095F,1.75F,.465F,
            .06F,1.42F,.055F,3);
        box("Cafe side window middle rail",x+side*.095F,1.66F,.465F,
            .06F,.045F,2.09F,3);
        box("Cafe side clear glazing",x,1.75F,.465F,.012F,1.38F,2.05F,19);
        box("Cafe rain downpipe",side*2.43F,1.52F,-2.91F,.075F,2.96F,.075F,22);
    }
    // Both openings have separate joinery; the entry has a glazed door leaf.
    box("Cafe front mosaic waist wall",-1.00F,.51F,3.02F,2.62F,.86F,.16F,5);
    box("Cafe front plaster head",-1.00F,2.68F,3.02F,2.62F,.64F,.16F,0);
    box("Cafe front centre pier",.54F,1.55F,3.02F,.45F,2.90F,.16F,0);
    box("Cafe front right pier",2.11F,1.55F,3.02F,.38F,2.90F,.16F,0);
    box("Cafe entrance plaster lintel",1.34F,2.67F,3.02F,1.16F,.66F,.16F,0);
    for(float x:{-2.28F,-1.43F,-.57F,.29F})
        box("Cafe storefront timber window stile",x,1.63F,3.105F,
            .06F,1.46F,.09F,3);
    for(float y:{.94F,1.69F,2.35F})
        box("Cafe storefront timber window rail",-1.00F,y,3.105F,
            2.61F,.06F,.09F,3);
    box("Cafe front clear glazing",-1.00F,1.65F,3.065F,
        2.55F,1.36F,.012F,19);
    for(float x:{.76F,1.92F})
        box("Cafe entrance timber jamb",x,1.18F,3.105F,
            .075F,2.22F,.10F,3);
    box("Cafe entrance head",1.34F,2.30F,3.105F,1.22F,.075F,.10F,3);
    // Closed glazed entry reads as a real door while retaining the clear aisle.
    for(float x:{.815F,1.865F})
        box("Cafe glazed door stile",x,1.18F,3.055F,.065F,2.12F,.065F,3);
    for(float y:{.16F,.80F,2.21F})
        box("Cafe glazed door rail",1.34F,y,3.055F,1.06F,.075F,.065F,3);
    box("Cafe door kick panel",1.34F,.48F,3.055F,.99F,.56F,.045F,6);
    box("Cafe entrance clear glazing",1.34F,1.50F,3.055F,.98F,1.33F,.012F,19);
    box("Cafe door brass pull",.94F,1.17F,3.105F,.025F,.27F,.045F,12);

    // One shallow gable closes the room without the abrupt rear/front roof
    // step. A separate thin sign visor below its front edge defines the shop.
    constexpr float roof_half=2.40F,rise=.18F;
    const float roof_pitch=std::atan2(rise,roof_half)*57.2957795F;
    const float roof_slope=std::sqrt(roof_half*roof_half+rise*rise);
    for(float side:{-1.F,1.F}) {
        auto& roof=box("Cafe painted metal roof slope",side*roof_half*.5F,3.105F,0,
            roof_slope+.025F,.07F,6.16F,1);
        roof.rotation_degrees[2]=-side*roof_pitch;
        auto& barge=box("Cafe timber front roof barge",side*roof_half*.5F,
            3.105F,3.09F,roof_slope+.025F,.075F,.045F,3);
        barge.rotation_degrees[2]=-side*roof_pitch;
        box("Cafe roof gutter",side*2.425F,2.925F,0,.12F,.025F,6.15F,22);
        for(float lip:{2.373F,2.478F})
            box("Cafe gutter upright lip",side*lip,2.97F,0,.014F,.075F,6.15F,22);
        for(float z:{-3.065F,3.065F})
            box("Cafe gutter closed end",side*2.425F,2.97F,z,.12F,.075F,.02F,22);
        box("Cafe rainwater outlet",side*2.43F,2.89F,-2.91F,.10F,.10F,.11F,22);
    }
    box("Cafe roof ridge",0,3.20F,0,.075F,.05F,6.18F,3);
    // A compact condenser stands on individually sized feet over the pitched
    // roof. Keep the service door and the original narrow parcel unobstructed.
    box("Cafe roof condenser cabinet",1.80F,3.49F,-2.20F,.78F,.58F,.32F,23);
    // The street sees the air-intake side, not the exhaust fan: show its
    // finned coil so this elevation also reads as equipment, not a blank box.
    box("Cafe condenser intake coil",1.78F,3.49F,-2.034F,.64F,.43F,.012F,22);
    for(float y:{3.31F,3.38F,3.45F,3.52F,3.59F,3.66F})
        box("Cafe condenser intake guard",1.78F,y,-2.025F,.65F,.013F,.009F,23);
    for(float x:{1.52F,2.08F}) {
        const float roofTop=3.015F+.18F*(1.F-x/2.40F)+.035F;
        box("Cafe roof condenser foot",x,(roofTop+3.20F)*.5F,-2.20F,
            .085F,3.20F-roofTop,.40F,22);
    }
    auto& fan=cylinder("Cafe condenser fan recess",1.72F,3.49F,-2.369F,
        .43F,.018F,22,12);
    fan.rotation_degrees[0]=90.F;
    for(float y:{3.33F,3.41F,3.49F,3.57F,3.65F})
        box("Cafe condenser fan guard",1.72F,y,-2.382F,
            std::abs(y-3.49F)>.12F?.27F:.39F,.012F,.012F,23);
    box("Cafe condenser service panel",2.07F,3.49F,-2.369F,.14F,.49F,.012F,23);
    box("Cafe rooftop insulated pipe cover",2.06F,3.175F,-2.72F,.06F,.06F,.94F,23);
    box("Cafe rear insulated pipe drop",2.06F,2.74F,-3.18F,.06F,.88F,.06F,23);
    box("Cafe pipe wall entry",2.06F,2.30F,-3.14F,.08F,.08F,.14F,23);
    for(float z:{-3.02F,3.02F}) {
        // A 3-sided cylinder spans 1.5 radii vertically after rotation:
        // bottom 2.975 m, apex 3.155 m, safely under the roof underside.
        auto& gable=box("Cafe closed plaster gable",0,3.035F,z,
            4.66F*1.154701F,.12F,rise*1.333333F,0);
        gable.kind=AssetObjectKind::Cylinder;gable.segments=3U;
        gable.rotation_degrees[0]=-90.F;
    }
    box("Cafe thin sign visor",-1.00F,3.045F,3.145F,
        2.86F,.045F,.15F,6);
    box("Cafe sign visor timber edge",-1.00F,3.02F,3.22F,
        2.86F,.025F,.025F,3);
    // Existing 4:1 typeset identity, on the +Z face only.
    auto& sign=box("Komorebi timber sign housing",-1.00F,2.68F,3.13F,
        2.56F,.64F,.09F,3);
    sign.face_materials[0]=9;
    box("Burgundy window awning",-1.01F,2.31F,3.09F,
        2.75F,.04F,.29F,8);
    box("Burgundy awning hanging edge",-1.01F,2.22F,3.234F,
        2.75F,.14F,.025F,8);
    for(float x:{-2.13F,.11F}) {
        box("Cafe awning timber bracket",x,2.23F,3.04F,
            .035F,.19F,.30F,22);
    }
    box("Cafe fixed awning metal front rail",-1.01F,2.14F,3.218F,
        2.75F,.025F,.025F,22);
    box("Cafe entrance brass sconce",1.34F,2.55F,3.13F,
        .20F,.12F,.12F,12);
    sphere("Cafe entrance warm lamp",1.34F,2.47F,3.18F,
        .13F,.13F,.13F,17);
    box("Cafe street stone apron",0,.14F,3.135F,4.88F,.025F,.20F,2);
    box("Cafe rear ventilation hood",-1.35F,2.45F,-3.17F,.32F,.20F,.14F,22);
    box("Cafe rear vent dark opening",-1.35F,2.36F,-3.18F,.25F,.025F,.10F,4);
    box("Cafe rear meter cabinet",-.60F,1.48F,-3.17F,.22F,.36F,.12F,22);
    box("Cafe rear service conduit",-.60F,.67F,-3.165F,.025F,1.24F,.025F,22);

    // Interior finishes receive bounded local diffuse illumination.
    box("Cafe cream interior back wall",-.78F,1.58F,-2.93F,
        3.04F,2.84F,.025F,20);
    box("Cafe interior left return",-2.21F,1.84F,-2.41F,
        .025F,1.89F,1.10F,20);
    box("Cafe interior right return",2.21F,1.85F,-1.84F,
        .025F,1.90F,2.39F,20);
    for(float side:{-1.F,1.F}) {
        box("Cafe interior low timber skirting",side*2.21F,.24F,0,.035F,.15F,5.88F,3);
        box("Cafe interior cream below sill",side*2.219F,.60F,0,.025F,.64F,5.86F,7);
    }
    box("Cafe sign wash lens",-1.00F,3.006F,3.19F,2.3F,.018F,.055F,17);
    box("Cafe deep-green interior dado",-1.08F,.55F,-2.89F,
        2.46F,.90F,.035F,6);
    box("Cafe lit shelf niche",-1.25F,1.91F,-2.90F,
        2.16F,.58F,.025F,18);
    box("Cafe shelf niche walnut upper frame",-1.25F,2.23F,-2.875F,
        2.25F,.055F,.07F,3);
    box("Cafe rear counter body",-1.25F,.59F,-1.90F,
        2.14F,1.00F,.57F,4);
    box("Cafe rear counter walnut top",-1.25F,1.12F,-1.90F,
        2.24F,.065F,.64F,3);
    box("Cafe rear counter brass foot rail",-1.25F,.20F,-1.57F,
        2.15F,.035F,.045F,12);
    box("Cafe counter warm inset face",-1.25F,.69F,-1.603F,
        1.95F,.66F,.022F,5);
    for(float x:{-2.03F,-1.51F,-.99F,-.47F})
        box("Cafe counter walnut face stile",x,.69F,-1.585F,
            .04F,.73F,.035F,3);
    box("Cafe counter underlip warm light",-1.25F,1.053F,-1.585F,
        1.98F,.032F,.028F,17);
    box("Cafe back crockery shelf",-1.22F,1.69F,-2.69F,
        2.20F,.065F,.36F,3);
    for(float x:{-2.10F,-.36F})
        box("Cafe crockery shelf bracket",x,1.52F,-2.85F,
            .055F,.34F,.30F,3);
    for(float x:{-1.83F,-1.35F,-.87F,-.39F}) {
        cylinder("Cafe white cup display",x,1.79F,-2.69F,.15F,.12F,7,6);
    }
    cylinder("Cafe counter coffee urn",-1.68F,1.27F,-1.92F,.26F,.26F,12,8);
    cylinder("Cafe urn dark lid",-1.68F,1.42F,-1.92F,.29F,.035F,4,8);
    for(float x:{-.58F,.24F}) {
        cylinder("Cafe counter stool seat",x,.54F,-1.21F,.34F,.055F,13,6);
        cylinder("Cafe counter stool pedestal",x,.27F,-1.21F,.06F,.49F,12,6);
    }

    const auto table=[&](float x,float z) {
        cylinder("Cafe round walnut table top",x,.76F,z,.78F,.065F,3,10);
        cylinder("Cafe round table brass stem",x,.40F,z,.075F,.69F,12,6);
        cylinder("Cafe round table weighted foot",x,.09F,z,.35F,.055F,4,6);
    };
    table(-1.13F,1.32F);
    table(-1.13F,-.30F);
    const auto chair=[&](float x,float z,bool left) {
        box("Cafe chair cushioned seat",x,.48F,z,.36F,.075F,.37F,13);
        for(float dx:{-.13F,.13F}) for(float dz:{-.13F,.13F})
            box("Cafe chair timber leg",x+dx,.25F,z+dz,
                .047F,.45F,.047F,3);
        box("Cafe chair shaped back",x+(left?-.18F:.18F),.78F,z,
            .055F,.53F,.35F,3);
        box("Cafe chair back cushion",x+(left?-.21F:.21F),.83F,z,
            .018F,.27F,.28F,13);
    };
    for(float z:{1.32F,-.30F}) {
        chair(-1.86F,z,true);
        chair(-.41F,z,false);
    }
    for(float z:{1.32F,-.30F}) {
        cylinder("Cafe white saucer",-1.13F,.815F,z,.22F,.018F,7,6);
        cylinder("Cafe coffee cup",-1.13F,.87F,z,.13F,.10F,14,6);
    }

    // A narrow food-model case and wall-mounted chalkboard signal operating
    // trade without adding a new unreadable text texture.
    box("Cafe sample case base",-.22F,.32F,2.63F,.52F,.48F,.34F,3);
    box("Cafe sample case shelf",-.22F,.60F,2.63F,.55F,.045F,.35F,3);
    for(float x:{-.42F,-.02F})
        box("Cafe sample case post",x,.94F,2.63F,.04F,.65F,.04F,3);
    box("Cafe sample case canopy",-.22F,1.28F,2.63F,.55F,.055F,.35F,3);
    cylinder("Cafe pudding sample plate",-.32F,.65F,2.62F,.20F,.025F,7,6);
    sphere("Cafe pudding food model",-.32F,.75F,2.62F,.16F,.17F,.16F,15);
    sphere("Cafe cherry food model",-.32F,.86F,2.62F,.055F,.055F,.055F,16);
    cylinder("Cafe cream soda food model",-.12F,.76F,2.62F,.13F,.25F,6,6);
    sphere("Cafe soda ice cream scoop",-.12F,.92F,2.62F,.13F,.13F,.13F,15);
    box("Cafe wall menu chalkboard",2.105F,1.43F,3.124F,
        .45F,.78F,.035F,10);
    for(float y:{1.63F,1.47F,1.32F,1.17F})
        box("Cafe chalk menu strokes",2.105F,y,3.148F,
            .29F,.015F,.009F,11);
    for(float x:{-1.86F,-.96F}) {
        box("Cafe front pendant ceiling block",x,3.02F,2.48F,
            .12F,.13F,.12F,3);
        box("Cafe front pendant cord",x,2.58F,2.48F,
            .02F,.78F,.02F,4);
        cylinder("Cafe front pendant brass shade",x,2.16F,2.48F,
            .25F,.09F,12,8);
        sphere("Cafe front pendant warm bulb",x,2.08F,2.48F,
            .145F,.145F,.145F,17);
    }
    box("Cafe counter lamp ceiling block",-1.25F,3.02F,-1.58F,
        .13F,.14F,.13F,3);
    box("Cafe hanging lamp cord",-1.25F,2.62F,-1.58F,
        .022F,.70F,.022F,4);
    cylinder("Cafe hanging brass shade",-1.25F,2.25F,-1.58F,
        .30F,.11F,12,8);
    cylinder("Cafe hanging warm lens",-1.25F,2.17F,-1.58F,
        .24F,.045F,17,8);
}

} // namespace metroplex::assets
