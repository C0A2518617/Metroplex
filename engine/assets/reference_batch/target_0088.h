#pragma once
#include <algorithm>
#include "engine/assets/asset_builder.h"
namespace metroplex::assets::reference_batch::target_0088 {
inline void apply_previous(AssetDocument& document,bool distant) {
    if(document.name!="Urban Printing Works"||document.materials.size()<17)return;
    // Correct texture multiplication locally while retaining concrete weathering.
    document.materials[0].base_color={.95F,.93F,.85F,1};
    document.materials[1].base_color={.47F,.48F,.46F,1};
    for(auto& appearance:document.appearances)for(auto& change:appearance.overrides)if(change.slot==0) {
        change.material.base_color[0]*=.95F/.68F;change.material.base_color[1]*=.93F/.65F;change.material.base_color[2]*=.85F/.57F;
        for(unsigned c=0;c<3;++c)if(change.material.base_color[c]>1)change.material.base_color[c]=1;
    }
    auto band=document.materials[2];band.name="Printing reference cream concrete stringcourse";band.texture.clear();band.base_color={.76F,.76F,.70F,1};
    const auto cream=static_cast<std::uint16_t>(document.materials.size());document.materials.push_back(band);
    auto board=document.materials[2];board.name="Printing reference brass company nameboard";board.texture.clear();board.base_color={.53F,.43F,.25F,1};
    const auto brass=static_cast<std::uint16_t>(document.materials.size());document.materials.push_back(board);
    for(auto& o:document.objects)if(o.name=="Printing facade concrete floor band")o.face_materials.fill(cream);
    std::uint32_t next=1;for(const auto& o:document.objects)if(o.id>=next)next=o.id+1;
    auto box=[&](const char* name,std::array<float,3> pos,std::array<float,3> dim,std::uint16_t mat)->AssetObject& {
        AssetObject o;o.id=next++;o.name=name;o.position=pos;o.dimensions=dim;o.face_materials.fill(mat);document.objects.push_back(o);return document.objects.back();
    };
    // Large continuous side bands are present in the reference and survive far LOD.
    for(float x:{-7.54F,7.54F})for(float y:{4.3F,7.4F,10.6F})
        box("Printing reference side concrete floor bands",{x,y,-3},{.18F,.16F,14.08F},cream);
    box("Printing reference brass entry nameboard awaiting reviewed lettering",{-5.4F,3.14F,4.16F},{2.45F,.46F,.08F},brass);
    if(distant)return;
    // Corrugations are drawn in geometry to avoid world-projected roof UV direction.
    auto& seam=box("Printing reference upward roof corrugation",{-7.48F,10.847F,-3},{.025F,.01F,14.35F},3);
    seam.kind=AssetObjectKind::Plane;seam.array_count={40,1,1};seam.array_spacing={.38F,0,0};
    auto& cap=box("Printing reference upward overrun corrugation",{4.15F,13.427F,-7.7F},{.025F,.01F,4.04F},3);
    cap.kind=AssetObjectKind::Plane;cap.array_count={9,1,1};cap.array_spacing={.38F,0,0};
    // Existing four front window groups have the right count: refine sash depth only.
    for(auto& o:document.objects)if(o.name=="Fine window mullions"&&o.position[2]>4) {
        o.dimensions[0]=.048F;o.position[2]=4.115F;
    }
}

inline void apply(AssetDocument& document,bool distant) {
    if(document.materials.size()<17U)return;
    apply_previous(document,distant);
    if(document.name!="Urban Printing Works")return;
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

    const auto frame=detail_material("Printing reference aged dark steel window frames",{.25F,.28F,.28F,1});
    const auto enamel=detail_material("Printing reference safety notice enamel",{.86F,.86F,.79F,1});
    const auto red=detail_material("Printing reference safety notice red border",{.49F,.18F,.15F,1});
    // The reference has granular old plaster; keep the existing wall palette albedos.
    document.materials[0].texture="wall_sprayed_plaster_smallshop_02";document.materials[0].texture_scale_m=.45F;document.materials[0].roughness=.94F;
    for(auto& a:document.appearances)for(auto& o:a.overrides)if(o.slot==0){o.material.texture=document.materials[0].texture;o.material.texture_scale_m=.45F;o.material.roughness=.94F;}
    // Existing window count, photographic panels and their UV remain unchanged.
    for(auto& o:document.objects){
        if(o.position[1]>4.F&&o.rotation_degrees[1]==0.F&&
           (o.name=="Fine window mullions"||o.name=="Opening jamb pair"||o.name=="Opening sill or head"))o.face_materials.fill(frame);
    }
    detail_box("Printing reference safety notice frame without guessed words",{-3.18F,2.26F,4.14F},{.94F,.64F,.045F},red);
    detail_box("Printing reference inset safety notice face",{-3.18F,2.24F,4.17F},{.84F,.46F,.014F},enamel);
    if(!distant){
        for(const auto& o:document.objects)if(o.name=="Recessed industrial glazing"&&o.rotation_degrees[1]==0.F&&o.position[1]>4.F){
            detail_box("Printing reference thin horizontal sash transom",{o.position[0],o.position[1],4.16F},{o.dimensions[0]-.06F,.035F,.034F},frame);
        }
    }

    document.objects.insert(document.objects.end(),details.begin(),details.end());
}

}
