#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <cmath>
namespace metroplex::assets::reference_batch::target_0021 {
inline void apply_previous(AssetDocument& document,bool distant) {
    if(document.name!="Automated Plant" || document.materials.size()<17U)return;
    auto& wall=document.materials[0];wall.texture.clear();wall.base_color={.61F,.67F,.67F,1.F};wall.roughness=.84F;
    for(auto& a:document.appearances)for(auto& o:a.overrides)if(o.slot==0U){
        o.material=wall;
        if(a.id=="mineral")o.material.base_color={.59F,.66F,.67F,1.F};
        if(a.id=="warm")o.material.base_color={.64F,.67F,.64F,1.F};
    }
    document.materials[1].base_color={.28F,.32F,.33F,1.F};
    document.materials[5].base_color={.51F,.60F,.52F,1.F};
    const auto append_material=[&](const char* name,std::array<float,4> color,const char* texture=""){
        AssetMaterialSlot m;m.name=name;m.base_color=color;m.texture=texture;m.reflectivity=.025F;m.roughness=.84F;m.texture_scale_m=1.F;
        const auto index=static_cast<std::uint16_t>(document.materials.size());document.materials.push_back(m);return index;
    };
    const auto office=append_material("Reference 0021 separate plaster office",{.77F,.76F,.69F,1.F});
    const auto fold=append_material("Reference 0021 shallow galvanised wall fold",{.51F,.58F,.58F,1.F});
    const auto seam=append_material("Reference 0021 standing roof seam",{.47F,.49F,.47F,1.F});
    const auto sign=append_material("Reference 0021 existing Japanese workshop identity",{1,1,1,1},"sign_industry_workshop");
    const auto white=append_material("Reference 0021 safety board enamel",{.85F,.86F,.81F,1.F});
    const auto green=append_material("Reference 0021 safety cross enamel",{.09F,.43F,.23F,1.F});
    std::uint32_t next=1U;for(const auto& o:document.objects)next=std::max(next,o.id+1U);
    std::vector<AssetObject> extra;
    const auto box=[&](const char* name,std::array<float,3> p,std::array<float,3> d,std::uint16_t m){
        AssetObject o;o.id=next++;o.name=name;o.position=p;o.dimensions=d;o.face_materials.fill(m);extra.push_back(o);
    };
    for(auto& o:document.objects){
        // Select the existing office by space/name, not unstable near/far IDs.
        const bool office_piece=(o.position[2]>4.95F && o.position[1]<4.F) || o.name.find("Office roof parapet")==0U;
        if(office_piece)for(auto& m:o.face_materials)if(m==0U)m=office;
        if(o.name=="Supported folded metal hall roof" && o.position[1]<4.F)o.face_materials.fill(office);
        if(distant)continue;
        if(o.name=="Supported folded metal hall roof" && o.position[1]>7.F){
            auto r=o;r.id=next++;r.name="Reference 0021 full-depth standing seam roof";
            r.kind=AssetObjectKind::Plane;r.position[0]=-12.88F;r.position[1]+=.115F;
            r.dimensions={.055F,.01F,17.36F};r.face_materials.fill(seam);
            r.array_count={47U,1U,1U};r.array_spacing={.56F,0.F,0.F};extra.push_back(r);
        }
        const bool main_wall=!office_piece && (o.name=="Split industrial wall pier" || o.name=="Split industrial wall band");
        if(main_wall && (o.rotation_degrees[1]==0.F || o.rotation_degrees[1]==270.F)){
            const auto n=std::min(64U,static_cast<std::uint32_t>(o.dimensions[0]/.33F));if(n<1U)continue;
            const float yaw=o.rotation_degrees[1]*.01745329252F,c=std::cos(yaw),s=std::sin(yaw),pitch=o.dimensions[0]/float(n);
            auto r=o;r.id=next++;r.name="Reference 0021 aperture-clipped vertical cladding folds";r.kind=AssetObjectKind::Plane;
            const float x=-o.dimensions[0]*.5F+pitch*.5F;
            r.position[0]+=c*x+s*.112F;r.position[2]+=-s*x+c*.112F;
            r.rotation_degrees={90.F,o.rotation_degrees[1],0.F};r.dimensions={.022F,.01F,o.dimensions[1]};r.face_materials.fill(fold);
            if(std::fabs(c)>.5F){r.array_count={n,1U,1U};r.array_spacing={c*pitch,0.F,0.F};}
            else {r.array_count={1U,1U,n};r.array_spacing={0.F,0.F,-s*pitch};}
            extra.push_back(r);
        }
    }
    // Existing site-wide road/pedestrian clearances and full portal opening are retained.
    // Text comes only from a known existing identity atlas; the safety cross is geometric.
    box("Reference 0021 Japanese workshop identity board",{-3.7F,3.55F,4.64F},{3.65F,1.F,.055F},sign);
    box("Reference 0021 safety cross backboard",{3.6F,5.47F,4.68F},{4.4F,.48F,.055F},white);
    box("Reference 0021 green safety cross vertical",{3.6F,5.47F,4.716F},{.10F,.34F,.012F},green);
    box("Reference 0021 green safety cross horizontal",{3.6F,5.47F,4.717F},{.34F,.10F,.012F},green);
    document.objects.insert(document.objects.end(),extra.begin(),extra.end());
}

inline void apply(AssetDocument& document,bool distant) {
    if(document.materials.size()<17U)return;
    apply_previous(document,distant);
    if(document.name!="Automated Plant")return;
    // Pass05: reference-visible details, preserving the original openings and night materials.
    auto detail_material=[&](const char* name,std::array<float,4> color,const char* texture=""){
        AssetMaterialSlot m;m.name=name;m.base_color=color;m.texture=texture;
        m.roughness=.88F;m.reflectivity=.02F;m.emission=0.F;m.texture_scale_m=1.F;
        const auto slot=static_cast<std::uint16_t>(document.materials.size());document.materials.push_back(m);return slot;
    };
    std::uint32_t detail_id=1;for(const auto& o:document.objects)detail_id=std::max(detail_id,o.id+1);
    std::vector<AssetObject> details;
    auto detail_box=[&](const char* name,std::array<float,3> p,std::array<float,3> size,std::uint16_t m)->AssetObject&{
        AssetObject o;o.id=detail_id++;o.name=name;o.position=p;o.dimensions=size;o.face_materials.fill(m);details.push_back(o);return details.back();
    };

    const auto dark=detail_material("Plant reference dark steel high-window sashes and fan guards",{.24F,.28F,.28F,1});
    for(auto& o:document.objects)if(o.position[1]>5.F&&o.rotation_degrees[1]==0.F&&
        (o.name=="Fine window mullions"||o.name=="Opening jamb pair"||o.name=="Opening sill or head"))o.face_materials.fill(dark);
    if(!distant){
        for(const auto& o:document.objects){
            if(o.name=="Recessed industrial glazing"&&o.position[1]>5.F&&o.rotation_degrees[1]==0.F)
                detail_box("Plant reference slender high window transom",{o.position[0],o.position[1],4.59F},{o.dimensions[0]-.06F,.032F,.03F},dark);
            if(o.name=="HVAC top fan housing"){
                auto& bars=detail_box("Plant reference existing fan housing protective grille",{o.position[0],o.position[1]+o.dimensions[1]*.5F+.008F,o.position[2]-.18F},{.42F,.016F,.015F},dark);
                bars.array_count={1,1,5};bars.array_spacing={0,0,.09F};
            }
        }
    }

    document.objects.insert(document.objects.end(),details.begin(),details.end());
}

}
