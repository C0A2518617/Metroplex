#pragma once
#include "engine/assets/asset_builder.h"

namespace metroplex::assets {
// Three compact, fictional Japanese retail anchors. Geometry is authored in
// metres inside the selection footprint; no separate exhibition-only mesh.
inline AssetDocument make_japan_commercial_anchor(std::size_t index) {
    const bool restaurant=index==59U,electronics=index==60U;
    const float width=restaurant?12.F:electronics?13.F:14.F;
    const float height=restaurant?4.5F:electronics?17.F:13.5F;
    AssetDocument doc;
    doc.id=make_test_asset_uuid(0x47524F5741424C45ULL+index);
    doc.name=restaurant?"Family Restaurant Hoshino":electronics?"Hikari Camera & Electronics":"Mitsuba Department Store";
    doc.provenance="Metroplex original Japanese commercial anchors v1";
    doc.asset_type=AssetBuilderType::Building;
    doc.growable={true,GrowableBuildingUse::Commercial,
        restaurant?GrowableBuildingDensity::Low:electronics?GrowableBuildingDensity::High:GrowableBuildingDensity::Medium,
        static_cast<std::uint8_t>(restaurant?1:electronics?3:2),width,10.F,width,restaurant?.85F:.80F,1.15F,"japan"};
    doc.materials={
        {"Facade","wall_mortar_light_01",.02F,.82F,0,{.82F,.80F,.73F,1},1.3F},
        {"Roof",restaurant?"terracotta_tile_dark":"roof_waterproof_concrete_01",.05F,.80F,0,{.68F,.58F,.48F,1},1.2F},
        {"Foundation","concrete001",.02F,.91F,0,{.67F,.66F,.62F,1},1.2F},
        {"Road frontage","wall_mortar_light_01",.02F,.84F,0,{.80F,.79F,.74F,1},1.3F},
        {"Architectural accent","iron_plate",.12F,.58F,0,electronics?std::array<float,4>{.58F,.065F,.045F,1}:
            restaurant?std::array<float,4>{.48F,.21F,.12F,1}:std::array<float,4>{.36F,.33F,.27F,1},1},
        {"Secondary facade","wall_tile_beige_01",.06F,.77F,0,{.85F,.82F,.72F,1},1.6F},
        {"Daytime glazing","",.25F,.30F,.12F,{.65F,.75F,.80F,1},1},
        {"Window frame","iron_plate",.22F,.49F,0,{.23F,.25F,.24F,1},1},
        {"Anchor sign",restaurant?"sign_family_hoshino":electronics?"sign_electronics_hikari":"sign_department_mitsuba",0,.8F,0,{1,1,1,1},1},
        {"Anchor sleeve","sign_vertical_electronics_hikari",0,.8F,0,{1,1,1,1},1},
        {restaurant?"Storefront glazing: cafe":"Storefront glazing: retail","",.25F,.30F,.12F,{.78F,.84F,.88F,1},1},
        {"Parking surface","asphalt001",.01F,.92F,0,{.55F,.56F,.55F,1},2},
        {"Parking lines","wall_mortar_light_01",0,.9F,0,{.96F,.94F,.83F,1},1}
    };
    const auto box=[&](const char* name,std::array<float,3> p,std::array<float,3> size,std::uint16_t material) {
        AssetObject part;part.id=static_cast<std::uint32_t>(doc.objects.size()+1);
        part.name=name;part.position=p;part.dimensions=size;part.face_materials.fill(material);
        doc.objects.push_back(part);
    };
    const auto pane=[&](const char* name,float x,float y,float z,float w,float h,bool display) {
        box(name,{x,y,z},{w,h,.045F},6);
        if(display) doc.objects.back().face_materials[0]=10;
        for(float edge:{x-w*.5F,x+w*.5F}) box("Anchor glazing jamb",{edge,y,z+.035F},{.055F,h+.08F,.08F},7);
        box("Anchor glazing head",{x,y+h*.5F+.025F,z+.035F},{w,.05F,.08F},7);
    };
    const auto sign=[&](float x,float y,float z,float w) {
        box("Anchor horizontal sign",{x,y,z},{w,w*.25F,.10F},4);
        doc.objects.back().face_materials[0]=8;
    };
    if(restaurant) {
        // Seating occupies the back half; the front half is a real two-bay
        // forecourt. The right-hand pedestrian route stays outside both bays.
        box("Restaurant rear room",{0,1.85F,-2.85F},{11.5F,3.4F,3.50F},0);
        box("Restaurant front waist",{-1.65F,.48F,-.87F},{8.20F,.64F,.40F},5);
        box("Restaurant front header",{0,3.03F,-.87F},{11.5F,.84F,.40F},0);
        for(float x:{-5.55F,5.55F}) box("Restaurant front pier",{x,1.82F,-.87F},{.40F,2.04F,.40F},5);
        for(float x:{-3.65F,-.55F}) pane("Continuous shopfront",x,1.75F,-.64F,2.80F,1.75F,true);
        pane("Restaurant entrance leaf",3.58F,1.32F,-.68F,1.35F,2.28F,false);
        box("Reference shopfront floor",{3.58F,.10F,-.27F},{2.1F,.20F,.84F},2);
        box("Restaurant porch canopy",{3.58F,2.65F,-.18F},{2.1F,.12F,1.02F},4);
        for(float x:{2.61F,4.55F}) box("Restaurant porch post",{x,1.34F,.22F},{.07F,2.62F,.07F},7);
        for(float side:{-1.F,1.F}) {
            box("Restaurant low pitched roof",{0,3.88F,-2.65F+side*1.10F},{11.8F,.12F,2.26F},1);
            doc.objects.back().rotation_degrees[0]=side*12.F;
        }
        box("Restaurant ridge cap",{0,4.13F,-2.65F},{11.80F,.10F,.12F},4);
        sign(-.60F,3.07F,-.60F,3.2F);
        box("Restaurant parking apron",{-2.25F,.045F,2.47F},{5.6F,.05F,4.86F},11);
        for(float x:{-4.70F,-2.35F,0.F}) box("Restaurant parking bay stripe",{x,.078F,2.47F},{.075F,.012F,4.70F},12);
        for(float x:{-3.52F,-1.17F}) for(float wheel:{-.55F,.55F})
            box("Restaurant parking wheel stop",{x+wheel,.13F,.46F},{.55F,.10F,.16F},2);
        box("Restaurant pedestrian approach",{3.58F,.06F,2.55F},{1.45F,.12F,4.70F},2);
        box("Urban roof service plinth",{-4.55F,3.59F,-3.65F},{.85F,.12F,.70F},2);
    } else {
        const float roof_level=height-.80F;
        box("Anchor ground room",{0,1.75F,-.35F},{width-.40F,3.10F,8.50F},0);
        box("Anchor upper sales floors",{0,(3.30F+roof_level)*.5F,-.15F},
            {width-.40F,roof_level-3.30F,9.10F},electronics?0:5);
        doc.objects.back().face_materials[4]=1;
        box("Reference shopfront floor",{0,.10F,4.35F},{width-.45F,.20F,.85F},2);
        const float display_width=(width-4.20F)*.5F;
        for(float side:{-1.F,1.F}) {
            const float x=side*(2.F+display_width*.5F);
            pane("Continuous shopfront",x,1.65F,4.08F,display_width-.15F,2.65F,true);
            box("Anchor ground pier",{side*(width*.5F-.30F),1.75F,4.15F},{.20F,3.10F,.45F},5);
        }
        pane("Anchor entrance doors",0,1.50F,4.02F,2.70F,2.60F,false);
        box("Anchor entrance meeting stile",{0,1.50F,4.065F},{.045F,2.60F,.08F},7);
        for(float x:{-.16F,.16F}) box("Anchor entrance pull",{x,1.24F,4.13F},{.025F,.40F,.04F},7);
        box("Anchor entrance canopy",{0,3.10F,4.32F},{3.50F,.15F,1.10F},4);
        sign(0,4.10F,4.47F,5.6F);
        if(electronics) {
            box("Electronics continuous red fascia",{0,4.10F,4.42F},{width-.40F,1.60F,.08F},4);
            box("Electronics upper red band",{0,roof_level-.65F,4.44F},{width-.40F,.42F,.10F},4);
            box("Electronics projecting sleeve",{width*.5F-.30F,7.1F,4.45F},{.16F,2.F,.50F},4);
            doc.objects.back().face_materials[2]=9;doc.objects.back().face_materials[3]=9;
            for(float y:{6.38F,7.82F}) box("Electronics sleeve bracket",{width*.5F-.30F,y,4.20F},{.07F,.07F,.50F},7);
        } else {
            // Broad shallow panel joints and a few high clerestories, not an
            // apartment window grid pasted across the department-store floors.
            for(float x:{-width*.32F,0.F,width*.32F}) box("Department stone pier",{x,8.35F,4.44F},{.20F,6.8F,.12F},0);
            for(float y:{6.10F,9.40F}) box("Department stone course",{0,y,4.43F},{width-.4F,.12F,.10F},0);
            for(float x:{-width*.24F,width*.24F}) pane("Department clerestory",x,11.50F,4.44F,2.20F,.60F,false);
        }
        for(float x:{-width*.5F+.25F,width*.5F-.25F}) box("Anchor roof side parapet",{x,roof_level+.40F,-.15F},{.20F,.80F,9.1F},0);
        for(float z:{-4.60F,4.30F}) box("Anchor roof end parapet",{0,roof_level+.40F,z},{width-.40F,.80F,.20F},0);
        box("Urban roof service plinth",{0,roof_level+.08F,-1.6F},{2.60F,.16F,1.90F},2);
        box("Anchor screened roof plant",{0,roof_level+.38F,-1.6F},{2.20F,.44F,1.50F},7);
    }
    return doc;
}
} // namespace metroplex::assets
