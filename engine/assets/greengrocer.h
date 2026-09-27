#pragma once

#include "engine/assets/asset_builder.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <string>

namespace metroplex::assets {

// Metre-authored, open-front produce shop for the stable built-in index 8.
// +Z is the street. The catalogue document supplies the original UUID and
// growable metadata; only its visual content is replaced here.
inline void rebuild_greengrocer(AssetDocument& doc) {
    doc.objects.clear();
    doc.appearances.clear();
    doc.mesh_path.clear();
    doc.provenance = "Metroplex Aoba greengrocer v5; original metre-authored shop and produce";
    doc.preview.camera = "orbit:32,24,32";
    doc.materials = {
        {"Warm fine sprayed plaster", "wall_sprayed_plaster_smallshop_02", .02F,.88F,0,{.96F,.94F,.90F,1},1.8F}, // 0
        {"Quiet folded metal roof", "roof_metal_folded_smallshop_02", .07F,.78F,0,{.92F,.93F,.91F,1},3.5F}, // 1
        {"Concrete threshold", "concrete001", .02F,.88F,0,{.70F,.68F,.62F,1},1.4F}, // 2
        {"Dark timber", "wooddeck_used", .03F,.82F,0,{.45F,.31F,.19F,1},.8F}, // 3
        {"Pale timber", "wooddeck_used", .02F,.87F,0,{.68F,.51F,.32F,1},.7F}, // 4
        {"Canvas awning", "", .01F,.96F,0,{.81F,.77F,.66F,1},1}, // 5
        {"Painted steel", "", .17F,.63F,0,{.24F,.31F,.29F,1},1}, // 6
        {"Interior cream", "", .01F,.91F,0,{.80F,.75F,.62F,1},1}, // 7
        {"Leafy greens", "", .01F,.90F,0,{.27F,.46F,.18F,1},1}, // 8
        {"Cabbage pale leaves", "", .01F,.91F,0,{.57F,.68F,.31F,1},1}, // 9
        {"Tomato red", "", .01F,.83F,0,{.72F,.18F,.12F,1},1}, // 10
        {"Citrus orange", "", .01F,.88F,0,{.88F,.46F,.12F,1},1}, // 11
        {"Root crop orange", "", .01F,.91F,0,{.72F,.35F,.12F,1},1}, // 12
        {"Daikon white", "", .01F,.91F,0,{.85F,.84F,.70F,1},1}, // 13
        {"Blue returnable crate", "", .03F,.79F,0,{.32F,.45F,.47F,1},1}, // 14
        {"Cardboard", "", .01F,.92F,0,{.64F,.48F,.29F,1},1}, // 15
        {"Price card ivory", "", .01F,.89F,0,{.94F,.89F,.69F,1},1}, // 16
        {"Price ink", "", .01F,.93F,0,{.14F,.18F,.15F,1},1}, // 17
        {"Metropolitan continuous emission greengrocer lamp", "", .04F,.67F,.85F,{1.0F,.82F,.56F,1},1}, // 18
        {"Aoba Japanese shop sign", "sign_grocery_aoba", .01F,.82F,0,{1,1,1,1},1}, // 19
        {"Side window glass", "", .26F,.37F,.10F,{.55F,.66F,.65F,1},1}, // 20
        {"Leafy greens price", "sign_price_komatsuna", .01F,.86F,0,{1,1,1,1},1}, // 21
        {"Carrot price", "sign_price_ninjin", .01F,.86F,0,{1,1,1,1},1}, // 22
        {"Cabbage price", "sign_price_cabbage", .01F,.86F,0,{1,1,1,1},1}, // 23
        {"Potato ochre", "", .01F,.93F,0,{.64F,.48F,.29F,1},1}, // 24
        {"Canvas rust stripe", "", .01F,.96F,0,{.57F,.40F,.33F,1},1}, // 25
        {"Tomato price", "sign_price_tomato", .01F,.86F,0,{1,1,1,1},1}, // 26
        {"Mikan price", "sign_price_mikan", .01F,.86F,0,{1,1,1,1},1}, // 27
        {"Potato price", "sign_price_potato", .01F,.86F,0,{1,1,1,1},1}, // 28
    };

    const auto box = [&](const char* name, float x,float y,float z,
                         float sx,float sy,float sz,std::uint16_t mat) -> AssetObject& {
        AssetObject o;
        o.id=static_cast<std::uint32_t>(doc.objects.size()+1);
        o.name=name; o.position={x,y,z}; o.dimensions={sx,sy,sz};
        o.face_materials.fill(mat);
        doc.objects.push_back(std::move(o));
        return doc.objects.back();
    };
    const auto cylinder = [&](const char* name,float x,float y,float z,
                              float diameter,float height,std::uint16_t mat,
                              std::uint32_t segments=10U) -> AssetObject& {
        auto& o=box(name,x,y,z,diameter,height,diameter,mat);
        o.kind=AssetObjectKind::Cylinder; o.segments=segments;
        return o;
    };
    const auto sphere = [&](const char* name,float x,float y,float z,
                            float sx,float sy,float sz,std::uint16_t mat,
                            std::uint32_t segments=10U) -> AssetObject& {
        auto& o=box(name,x,y,z,sx,sy,sz,mat);
        o.kind=AssetObjectKind::Sphere; o.segments=segments;
        return o;
    };

    // The 4.5 x 6 m site runs from x=-2.25..2.25, z=-3..3. The
    // occupied room is 4.1 m wide, with an actual 4.0 m open street face.
    box("Stone shop floor",0,.08F,-.54F,4.10F,.16F,4.58F,2);
    box("Approach paving",0,.055F,2.38F,4.34F,.11F,1.12F,2);
    auto& joints=box("Forecourt tile joint",-1.72F,.113F,2.40F,
        .018F,.008F,1.00F,6);
    joints.array_count[0]=5;joints.array_spacing[0]=.86F;
    box("Back wall",-.76F,1.66F,-2.82F,2.58F,3.10F,.16F,0);
    box("Back wall right of service door",1.74F,1.66F,-2.82F,.62F,3.10F,.16F,0);
    box("Back door head",.98F,2.72F,-2.82F,.90F,.98F,.16F,0);
    box("Rear delivery door",.98F,1.20F,-2.96F,.90F,2.06F,.07F,3);
    box("Rear door pull",.68F,1.21F,-2.96F,.035F,.30F,.04F,6);
    for(float side : {-1.F,1.F}) {
        const float x=side*2.02F;
        box("Shop side lower wall",x,.67F,-.62F,.16F,1.12F,4.44F,0);
        box("Shop side upper wall",x,2.88F,-.62F,.16F,.65F,4.44F,0);
        box("Shop side front pier",x,1.79F,.94F,.16F,1.58F,1.32F,0);
        box("Shop side rear pier",x,1.79F,-2.20F,.16F,1.58F,1.28F,0);
        box("Side daylight window",x+side*.09F,1.78F,-.63F,.045F,1.08F,1.90F,20);
        box("Side window sash",x+side*.13F,1.78F,-.63F,.055F,1.16F,.055F,6);
        box("Side window sill",x+side*.14F,1.18F,-.63F,.17F,.07F,2.03F,2);
        box("Front timber post",side*1.98F,1.50F,1.66F,.14F,2.88F,.14F,3);
    }
    box("Back room ceiling",0,3.15F,-.56F,4.16F,.16F,4.58F,7);
    box("Washable light interior back wall",-.76F,1.66F,-2.70F,2.58F,3.10F,.025F,7);
    box("Washable light interior return",1.74F,1.66F,-2.70F,.62F,3.10F,.025F,7);
    box("Open storefront header",0,2.85F,1.66F,4.03F,.45F,.16F,0);
    box("Storefront timber beam",0,2.57F,1.69F,4.08F,.12F,.18F,3);

    // The shallow gable keeps the stock, rather than a tall roof, prominent.
    constexpr float roof_half=2.13F, rise=.36F;
    const float pitch=std::atan2(rise,roof_half)*57.2957795F;
    const float slope_length=std::sqrt(roof_half*roof_half+rise*rise);
    for(float side : {-1.F,1.F}) {
        auto& roof=box("Folded metal roof slope",side*roof_half*.5F,3.37F,-.60F,
                       slope_length+.08F,.12F,4.74F,1);
        roof.rotation_degrees[2]=-side*pitch;
        auto& barge=box("Roof front bargeboard",side*roof_half*.5F,3.37F,1.77F,
                        slope_length+.08F,.13F,.065F,6);
        barge.rotation_degrees[2]=-side*pitch;
        box("Rain gutter",side*2.13F,3.16F,-.60F,.10F,.10F,4.74F,6);
        cylinder("Rear downpipe",side*2.13F,1.60F,-2.68F,.075F,3.10F,6,6);
    }
    box("Roof ridge cap",0,3.57F,-.60F,.13F,.075F,4.76F,6);
    for(float z : {-2.82F,1.67F}) {
        auto& end=box("Closed gable end",0,3.28F,z,
                      4.16F*1.154701F,.12F,.36F*1.333333F,0);
        end.kind=AssetObjectKind::Cylinder;end.segments=3;
        end.rotation_degrees[0]=-90.F;
    }

    // A short thin awning shades the front tier without hiding the high stock.
    auto& canopy=box("Sloped canvas weather awning",0,2.60F,2.05F,4.14F,.035F,.82F,5);
    canopy.rotation_degrees[0]=5.F;
    box("Awning front hem",0,2.46F,2.46F,4.14F,.15F,.025F,5);
    auto& cloth=box("Muted canvas woven stripe",-1.63F,2.622F,2.05F,
        .32F,.008F,.82F,25);
    cloth.rotation_degrees[0]=5.F;
    cloth.array_count[0]=5;cloth.array_spacing[0]=.81F;
    auto& striped_hem=box("Awning striped hanging valance",-1.63F,2.46F,2.477F,
        .32F,.15F,.009F,25);
    striped_hem.array_count[0]=5;striped_hem.array_spacing[0]=.81F;
    // Small scallops soften the straight panel without an alpha material.
    for(int phase=0;phase<2;++phase) {
        auto& scallop=box("Canvas valance soft scallop",-1.86F+phase*.413F,
            2.37F,2.487F,.38F,.06F,.018F,phase?5:25);
        scallop.rotation_degrees[2]=phase?3.F:-3.F;
        scallop.array_count[0]=5;scallop.array_spacing[0]=.826F;
    }
    box("Awning steel front rail",0,2.56F,2.43F,4.16F,.045F,.045F,6);
    for(float side : {-1.F,1.F}) {
        auto& brace=box("Awning diagonal support",side*1.82F,2.37F,2.04F,
                        .045F,.045F,.74F,6);
        brace.rotation_degrees[0]=-18.F;
        box("Awning wall bracket",side*1.82F,2.26F,1.66F,.08F,.28F,.07F,6);
    }
    // The sign texture contains legible Japanese text and is only on +Z.
    auto& sign=box("Aoba greengrocer sign",0,2.94F,1.77F,2.16F,.54F,.09F,3);
    sign.face_materials[0]=19;

    // Low street crates, middle stands, and higher inside tables form one
    // rising display on each side of a clear 1.1 m walking route.
    const auto trestle = [&](float x,float z,float width,float depth,float top) {
        box("Display timber deck",x,top,z,width,.075F,depth,4);
        for(float side : {-1.F,1.F}) for(float end : {-1.F,1.F})
            box("Display timber leg",x+side*(width*.5F-.10F),top*.5F,
                z+end*(depth*.5F-.11F),.075F,top-.04F,.075F,3);
        box("Display low front lip",x,top+.07F,z+depth*.5F-.035F,width,.13F,.055F,3);
        box("Display back lip",x,top+.07F,z-depth*.5F+.035F,width,.13F,.055F,3);
    };
    trestle(-1.29F,1.65F,1.46F,.95F,.91F);
    trestle(1.29F,1.65F,1.46F,.95F,.91F);
    trestle(-1.39F,.45F,1.05F,1.35F,1.18F);
    trestle(1.39F,.45F,1.05F,1.35F,1.18F);
    // Packed substrates stay below the rim. Every visible top is produce,
    // rather than a flat green or orange slab with isolated items above it.
    box("Komatsuna concealed packed base",-1.29F,.968F,1.65F,
        1.32F,.07F,.84F,8);
    box("Carrot concealed packed base",1.29F,.968F,1.65F,
        1.32F,.07F,.84F,12);

    const auto low_crate = [&](float x,std::uint16_t goods) {
        box("Street crate open base",x,.245F,2.55F,1.48F,.21F,.60F,14);
        box("Street crate concealed packed base",x,.422F,2.55F,
            1.32F,.16F,.48F,goods);
        for(float edge : {-1.F,1.F}) {
            box("Street crate long upper rim",x,.54F,2.55F+edge*.29F,
                1.48F,.075F,.055F,14);
            box("Street crate side upper rim",x+edge*.71F,.54F,2.55F,
                .055F,.075F,.61F,14);
        }
        auto& lattice=box("Street crate front lattice",x-.58F,.34F,2.866F,
            .046F,.22F,.035F,14);
        lattice.array_count[0]=5;lattice.array_spacing[0]=.29F;
        box("Street crate carrying handle",x,.45F,2.872F,.34F,.075F,.035F,6);
    };
    low_crate(-1.29F,11);
    low_crate(1.29F,24);

    // Dense, uneven bunches overlap in plan and silhouette; leaves point in
    // several directions instead of making a repeated row of little tents.
    for(int row=0;row<4;++row) for(int col=0;col<4;++col) {
        const float x=-1.82F+col*.355F+(row%2?.038F:0.F);
        const float z=1.28F+row*.245F+(col%2?.027F:0.F);
        box("Leaf bunch hidden cut base",x,1.027F,z,.12F,.055F,.11F,9);
        for(int leaf=0;leaf<3;++leaf) {
            auto& blade=box("Overlapping komatsuna leaf",
                x+(leaf-1.F)*.048F,1.225F+(leaf%2)*.035F+(col==2?.013F:0.F),
                z+(leaf%2?-.048F:.048F),.18F,.29F+((row+col+leaf)%3)*.045F,.032F,
                leaf==2?9:8);
            blade.rotation_degrees[2]=(leaf-1.F)*27.F+(row%2?7.F:-5.F)+(col-1)*4.F;
            blade.rotation_degrees[0]=leaf%2?19.F:-15.F;
            blade.rotation_degrees[1]=leaf%2?18.F:-25.F;
        }
    }
    // Two horizontal root sections narrow toward their tips. Green tops sit
    // at the rear, with all three rows matching the carrot price card.
    for(int row=0;row<4;++row) for(int col=0;col<5;++col) {
        const float x=.83F+col*.23F+(row%2?.035F:0.F);
        const float z=1.30F+row*.245F+(col%2?.025F:0.F);
        const float yaw=(row+col)%3==0?8.F:-5.F;
        auto& root=cylinder("Carrot broad root",x,1.057F,z,.16F,.24F,12,6);
        root.rotation_degrees[0]=83.F;root.rotation_degrees[1]=yaw;
        auto& tip=cylinder("Carrot narrow tip",x,1.057F,z+.18F,.09F,.16F,12,6);
        tip.rotation_degrees[0]=83.F;tip.rotation_degrees[1]=yaw;
        auto& green=box("Carrot leafy tops",x,1.08F,z-.15F,.17F,.15F,.035F,8);
        green.rotation_degrees[2]=col%2?18.F:-18.F;
    }
    // Actual low-poly ellipsoids keep a smooth silhouette from the street,
    // unlike stacked cylinders with visibly flat caps.
    for(int row=0;row<4;++row) for(int col=0;col<3;++col) {
        const float x=-1.76F+col*.37F;
        const float z=-.11F+row*.31F;
        sphere("Cabbage curved head",x,1.36F,z,.34F,.33F,.34F,9,8);
        for(float side : {-1.F,1.F}) {
            auto& leaf=box("Cabbage loose wrapper leaf",x+side*.15F,1.31F,z,
                           .045F,.17F,.21F,8);
            leaf.rotation_degrees[2]=side*22.F;
        }
    }
    for(int row=0;row<4;++row) for(int col=0;col<4;++col) {
        const float x=.99F+col*.26F+(row%2?.015F:0.F);
        const float z=-.10F+row*.30F;
        sphere("Tomato curved fruit",x,1.29F,z,.23F,.215F,.23F,10,8);
        box("Tomato green calyx",x,1.405F,z,.095F,.024F,.095F,8);
    }
    for(int row=0;row<2;++row) for(int col=0;col<5;++col) {
        const float left_x=-1.81F+col*.26F+(row?.035F:0.F);
        const float right_x=.77F+col*.26F+(row?.035F:0.F);
        const float z=2.40F+row*.25F;
        sphere("Crate mound mikan",left_x,.61F+(row==1?.025F:0.F),z,
            .265F,.22F,.265F,11,6);
        sphere("Crate mound potatoes",right_x,.61F+(row==1?.025F:0.F),z,
            .265F,.20F,.265F,24,6);
    }
    for(int col=0;col<5;++col) {
        const float x=-1.74F+col*.26F;
        sphere("Crate upper mikan layer",x,.76F,2.53F,
            .24F,.20F,.24F,11,6);
        sphere("Crate upper potato layer",x+2.58F,.75F,2.53F,
            .24F,.19F,.24F,24,6);
    }
    // Three ready-to-carry paper sleeves sit among the loose goods. The
    // contents project above each sleeve and the narrow neck reads as a tie.
    for(int bag=0;bag<3;++bag) {
        const float x=bag==0?-1.87F:bag==1?-.75F:1.85F;
        const float z=bag==1?1.98F:2.02F;
        const bool greens=bag<2;
        box("Filled produce bag paper sleeve",x,1.075F,z,
            .21F,.23F,.21F,15);
        sphere("Produce showing above bag",x,1.26F,z,
            .19F,.20F,.18F,greens?8:12,6);
        for(int leaf=0;leaf<3;++leaf) {
            auto& top=box("Bagged produce leafy top",x+(leaf-1)*.045F,
                1.37F+(leaf%2)*.025F,z+.01F,.10F,.18F,.025F,8);
            top.rotation_degrees[2]=(leaf-1)*22.F;
        }
        box("Produce bag tied neck",x,1.17F,z+.115F,
            .11F,.035F,.025F,3);
    }
    // A few packed cartons and a paper bag add sales activity without alpha
    // transparency, which the opaque building pass cannot sort reliably.
    box("Cardboard delivery carton",-1.39F,.24F,-.97F,.72F,.36F,.61F,15);
    box("Cardboard folded flap",-1.39F,.43F,-.97F,.80F,.025F,.67F,15);
    box("Paper produce bag",-1.70F,.45F,-1.48F,.30F,.57F,.29F,15);
    box("Folded paper bag mouth",-1.70F,.75F,-1.48F,.34F,.055F,.32F,4);
    box("Rear elevated shelf",-1.37F,1.78F,-2.28F,1.18F,.075F,.37F,4);
    for(float x : {-1.77F,-.97F})
        box("Rear shelf wall bracket",x,1.60F,-2.49F,.06F,.35F,.42F,3);
    for(int packet=0;packet<3;++packet)
        box("Back shelf packed goods",-1.73F+packet*.35F,1.94F,-2.28F,
            .28F,.27F,.25F,15);

    // A compact cashier counter is visible at the back right, away from the
    // aisle. The mechanical scale has a weighing pan and a readable dial.
    box("Cashier counter",1.25F,.55F,-1.86F,1.16F,.86F,.60F,3);
    box("Counter pale working top",1.25F,1.01F,-1.86F,1.20F,.065F,.64F,4);
    box("Mechanical scale base",1.51F,1.09F,-1.88F,.28F,.11F,.27F,6);
    cylinder("Scale weighing pan",1.51F,1.17F,-1.88F,.34F,.045F,6,6);
    box("Scale upright",1.51F,1.28F,-2.00F,.045F,.26F,.05F,6);
    cylinder("Scale dial",1.51F,1.41F,-1.99F,.22F,.045F,16,6).rotation_degrees[0]=90.F;
    box("Under counter carton",.97F,.28F,-1.82F,.45F,.45F,.40F,15);
    // Continuous emission is limited to lamp lenses, not the whole building.
    // Light plaster behind the goods supplies readable diffuse surfaces even
    // though this renderer does not cast point lights from emissive meshes.
    for(float x : {-1.35F,1.35F}) {
        box("Pendant cord",x,2.80F,.41F,.025F,.36F,.025F,6);
        cylinder("Pendant shade",x,2.61F,.41F,.35F,.11F,6,6);
        cylinder("Pendant warm lens",x,2.54F,.41F,.27F,.055F,18,6);
        box("Awning local strip lamp",x,2.36F,2.48F,.54F,.045F,.06F,18);
        box("Awning lamp small metal hood",x,2.42F,2.46F,.62F,.07F,.10F,6);
        box("Awning forward warm lens",x,2.42F,2.53F,.45F,.04F,.018F,18);
    }
    for(float x : {-1.22F,1.22F}) {
        box("Sign lamp bracket",x,3.10F,1.79F,.08F,.08F,.25F,6);
        sphere("Sign lamp warm bulb",x,3.08F,1.97F,.14F,.14F,.14F,18,6);
    }
    // Six Japanese tags align with their goods. Clips start at their own
    // selling tier, while a small angle gives the real shop's varied rhythm.
    const auto price = [&](float x,float y,float z,float support,
                           float angle,std::uint16_t material) {
        const float bottom=y-.14F;
        box("Price card steel clip",x,(support+bottom)*.5F,z-.018F,
            .055F,bottom-support+.02F,.055F,6);
        auto& card=box("Japanese produce price placard",x,y,z,.52F,.26F,.025F,16);
        card.face_materials[0]=material;
        card.rotation_degrees[1]=angle;
    };
    price(-1.29F,.85F,2.90F,.57F,-5.F,27); // mikan, low
    price(1.29F,.85F,2.90F,.57F,5.F,28);  // potatoes, low
    price(-1.29F,1.48F,2.16F,.97F,-5.F,21); // komatsuna, middle
    price(1.29F,1.48F,2.16F,.97F,5.F,22);  // carrot, middle
    price(-1.39F,1.73F,.98F,1.22F,-6.F,23); // cabbage, high
    price(1.39F,1.73F,.98F,1.22F,6.F,26);  // tomato, high
}

} // namespace metroplex::assets
