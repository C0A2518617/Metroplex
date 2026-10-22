#pragma once
#include "engine/assets/asset_builder.h"
#include "engine/assets/commercial_reference_geometry.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0020 {
inline void apply_previous(AssetDocument& document,bool distant) {
    // Receives the frozen B-current near/far document, never another candidate.
    auto finish=[](AssetMaterialSlot& m,std::array<float,4> color) {
        m.texture.clear();m.base_color=color;m.roughness=.82F;m.reflectivity=.03F;
    };
    if(document.name!="Metro Foundry" || document.materials.size()<17)return;
    finish(document.materials[0],{.65F,.69F,.68F,1});
    for(auto& a:document.appearances)for(auto& o:a.overrides)if(o.slot==0)
        finish(o.material,a.id=="warm"?std::array<float,4>{.68F,.69F,.65F,1}:a.id=="mineral"?std::array<float,4>{.63F,.68F,.69F,1}:std::array<float,4>{.65F,.69F,.68F,1});
    const auto batch_original_roof_texture=document.materials[1].texture;
    finish(document.materials[1],{.38F,.42F,.43F,1});
    document.materials[1].texture=batch_original_roof_texture;
    const auto rib=static_cast<std::uint16_t>(document.materials.size());
    AssetMaterialSlot m;m.name="Reference 0020 soft galvanized fold";m.base_color={.47F,.51F,.51F,1};m.roughness=.84F;document.materials.push_back(m);
    const auto teal=static_cast<std::uint16_t>(document.materials.size());
    m.name="Reference 0020 weathered teal monitor roof";m.base_color={.34F,.49F,.51F,1};document.materials.push_back(m);
    const auto oxide=static_cast<std::uint16_t>(document.materials.size());
    m.name="Reference 0020 muted oxidized roof sheets";m.base_color={.43F,.31F,.28F,1};document.materials.push_back(m);
    const auto sign=static_cast<std::uint16_t>(document.materials.size());
    m.name="Reference 0020 registered foundry business fascia";m.texture="sign_industry_foundry";m.base_color={1,1,1,1};document.materials.push_back(m);
    for(auto& o:document.objects){
        if(o.name=="Roof monitor rain cap")o.face_materials.fill(teal);
        if(o.name=="Fine window mullions")commercial_reference_geometry::shallow_panel(o);
    }
    std::uint32_t next=1;for(const auto& o:document.objects)next=std::max(next,o.id+1);
    auto box=[&](const char* name,std::array<float,3> p,std::array<float,3> size,std::uint16_t mat)->AssetObject&{
        AssetObject o;o.id=next++;o.name=name;o.position=p;o.dimensions=size;o.face_materials.fill(mat);document.objects.push_back(o);return document.objects.back();
    };
    auto& fascia=box("Reference 0020 company fascia above loading canopy",{-3.F,6.10F,7.65F},{8.F,1.04F,.07F},3);
    fascia.face_materials[0]=sign;
    if(distant)return;
    // Broad weathered sheets under narrow strips: no globally tiled square roof texture.
    auto& patch=box("Reference 0020 oxidized hall sheet courses",{-7.95F,7.845F,-2.20F},{7.05F,.01F,7.4F},oxide);
    patch.kind=AssetObjectKind::Plane;patch.array_count={2,1,1};patch.array_spacing={9.95F,0,0};
    auto& roof=box("Reference 0020 transverse hall roof corrugation",{-3.F,7.86F,-12.50F},{17.38F,.01F,.033F},rib);
    roof.kind=AssetObjectKind::Plane;roof.array_count={1,1,53};roof.array_spacing={0,0,.385F};
    auto& monitor=box("Reference 0020 monitor roof fine folds",{-3.F,9.027F,-10.95F},{5.12F,.01F,.03F},rib);
    monitor.kind=AssetObjectKind::Plane;monitor.array_count={1,1,42};monitor.array_spacing={0,0,.385F};
    auto& side=box("Reference 0020 left lower wall standing seams",{-11.508F,2.72F,-12.15F},{.018F,5.05F,.026F},rib);
    side.array_count={1,1,64};side.array_spacing={0,0,.30F};commercial_reference_geometry::shallow_panel(side,2);
    // Upper front band stays above all window apertures; loading and pedestrian bays stay open.
    auto& front=box("Reference 0020 upper front standing seams",{-11.25F,7.02F,7.608F},{.022F,1.15F,.018F},rib);
    front.array_count={56,1,1};front.array_spacing={.30F,0,0};commercial_reference_geometry::shallow_panel(front);
    // Retain the exact attached roof planes and follow their fall direction on the annex.
    for(float s:{-1.F,1.F}){
        auto& fold=box("Reference 0020 annex roof fall folds",{9.30F+s*1.575F,5.305F,.38F},{3.27F,.01F,.027F},rib);
        fold.kind=AssetObjectKind::Plane;fold.rotation_degrees[2]=-s*13.392498F;fold.array_count={1,1,17};fold.array_spacing={0,0,.385F};
    }

}

inline void apply(AssetDocument& document,bool distant) {
    if(document.materials.size()<17U)return;
    apply_previous(document,distant);
    if(document.name!="Metro Foundry")return;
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

    const auto frame=detail_material("Foundry reference aged dark steel window frames",{.28F,.32F,.32F,1});
    const auto wood=detail_material("Foundry reference unlettered timber trade plaque",{.68F,.53F,.34F,1},"japan_house_refine_door_oak_v01");
    const auto enamel=detail_material("Foundry reference safety notice enamel",{.86F,.86F,.79F,1});
    const auto green=detail_material("Foundry reference geometric safety cross",{.13F,.39F,.26F,1});
    for(auto& o:document.objects)if(o.position[1]>5.F&&(o.rotation_degrees[1]==0.F||o.rotation_degrees[1]==270.F)&&
       (o.name=="Fine window mullions"||o.name=="Opening jamb pair"||o.name=="Opening sill or head"))o.face_materials.fill(frame);
    detail_box("Foundry reference timber trade plaque beside loading jamb",{-5.66F,2.34F,7.65F},{.34F,1.43F,.055F},wood);
    detail_box("Foundry reference enamel safety notice beside loading jamb",{.08F,2.68F,7.65F},{.92F,.73F,.045F},enamel);
    detail_box("Foundry reference safety cross vertical",{.08F,2.83F,7.68F},{.075F,.28F,.012F},green);
    detail_box("Foundry reference safety cross horizontal",{.08F,2.83F,7.681F},{.28F,.075F,.012F},green);

    document.objects.insert(document.objects.end(),details.begin(),details.end());
}

}
