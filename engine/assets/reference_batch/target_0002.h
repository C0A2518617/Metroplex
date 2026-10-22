// A2 candidate: frozen baseline successor, target 0002 only.
#pragma once
#include "engine/assets/asset_builder.h"
namespace metroplex::assets::reference_batch::target_0002 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.materials.size()<13) return;
    // Off-white horizontal siding must not be multiplied by grey masonry.
    auto& siding=document.materials[0];
    siding.texture="wall_siding_masonry_white_01";
    siding.base_color={.92F,.91F,.85F,1.F}; siding.roughness=.86F;
    auto& stone=document.materials[1];stone.texture.clear();
    stone.base_color={.84F,.81F,.72F,1.F};stone.roughness=.84F;
    auto& roof=document.materials[2];roof.texture.clear();
    roof.base_color={.24F,.28F,.30F,1.F};roof.roughness=.79F;roof.reflectivity=.04F;
    document.materials[3].base_color={.12F,.115F,.10F,1.F};
    document.materials[3].roughness=.68F;document.materials[3].reflectivity=.08F;
    document.materials[4].base_color={.36F,.47F,.49F,1.F};
    document.materials[4].roughness=.32F;document.materials[4].reflectivity=.18F;
    document.materials[6].texture.clear();document.materials[6].base_color={.73F,.72F,.67F,1.F};
    document.materials[12].base_color={.79F,.79F,.75F,1.F};
    const auto add=[&](const char* name,std::array<float,4> color,float rough) {
        const auto slot=static_cast<std::uint16_t>(document.materials.size());
        AssetMaterialSlot m;m.name=name;m.base_color=color;m.roughness=rough;m.reflectivity=.04F;
        document.materials.push_back(m);return slot;
    };
    const auto steel=add("0002 charcoal square portico steel",{.22F,.25F,.26F,1.F},.76F);
    const auto timber=add("0002 warm exposed timber trim",{.47F,.32F,.21F,1.F},.88F);
    const auto frost=add("0002 pale frosted balcony infill",{.66F,.71F,.68F,1.F},.72F);
    for(auto& o:document.objects) {
        const auto& n=o.name;
        if(n=="Colonnade monumental column") {
            o.kind=AssetObjectKind::Box;o.dimensions[0]=.49F;o.dimensions[2]=.49F;
            o.face_materials.fill(steel);
        }
        if(n=="Colonnade column capital" || n=="Colonnade balcony tie" || n=="Balcony architrave beam" ||
           n.starts_with("Loggia side ") || n.starts_with("Storey belt course"))o.face_materials.fill(steel);
        if(n=="Colonnade entablature beam" || n=="Loggia facade engaged pilaster" ||
           n.starts_with("Main building ") && n.ends_with(" corner pier") ||
           n.starts_with("Roof crown cornice") || n.ends_with(" parapet coping") ||
           n=="Grand entrance door frame" || n=="Entrance door double leaf")o.face_materials.fill(timber);
        if(n.ends_with(" architrave jambs") || n.ends_with(" architrave head") ||
           n.ends_with(" pediment cornice") || n.ends_with(" stone sill") || n.ends_with(" mullion"))
            o.face_materials.fill(3);
        // Reuse the three solid scroll sheets as pale glass panels and reduce
        // their dense baluster array to the sparse metal panel divisions.
        if(n=="Balcony wrought iron scroll motif") {o.face_materials.fill(frost);o.dimensions[2]=.025F;}
        if(n=="Balcony vertical baluster bars") {o.array_count[0]=14;o.array_spacing[0]=.8F;o.dimensions[0]=.035F;}
        if(n=="Balcony return vertical balusters") {o.array_count[2]=4;o.array_spacing[2]=.62F;}
        if(n=="Balcony return scroll motif")o.face_materials.fill(frost);
        if(n=="Perimeter fence iron panel") {
            o.position[1]=.61F;o.dimensions[1]=.055F;
            o.array_count[1]=14;o.array_spacing[1]=.10F;
        }
        if(n=="Entrance wrought iron arch motif") {
            o.dimensions[0]=.065F;o.dimensions[1]=1.9F;o.position[1]=1.8F;
            o.position[0]=-.36F;o.array_count[0]=2;o.array_spacing[0]=.72F;o.face_materials.fill(timber);
        }
        // The rear/side window topology, entry route, service equipment and
        // night markers remain the frozen baseline. No distant detail added.
    }
    // Share the original masonry only with its original parcel roles.
    // Clone AFTER the old steel/timber/frost slots so their stable indices stay 13/14/15.
    const auto house_siding=static_cast<std::uint16_t>(document.materials.size());
    auto house=document.materials[0];
    house.name="0002 house-only horizontal lap siding";
    house.texture="wall_siding_lap_white_01";house.texture_scale_m=2.F;
    document.materials.push_back(house);
    for(auto& a:document.appearances) {
        const auto previous=a.overrides;
        for(auto v:previous)if(v.slot==0) {
            v.slot=house_siding;v.material.name=house.name;
            v.material.texture=house.texture;v.material.texture_scale_m=house.texture_scale_m;
            a.overrides.push_back(v);
        }
    }
    for(auto& o:document.objects) {
        const auto& n=o.name;
        const bool house_wall=n=="Ground front ashlar wall" || n=="Ground rear wall" ||
            n=="Ground left wall" || n=="Ground right wall" ||
            n=="Upper front ashlar wall" || n=="Upper rear wall" ||
            n=="Upper left wall" || n=="Upper right wall";
        if(house_wall)for(auto& face:o.face_materials)if(face==0)face=house_siding;
    }
    (void)distant;
}
}
