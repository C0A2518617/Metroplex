#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0061 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.materials.empty()) return;
    const auto add_material=[&](const char* name,std::array<float,4> color,float rough=.85F) {
        AssetMaterialSlot m;m.name=name;m.base_color=color;m.roughness=rough;m.reflectivity=.025F;
        document.materials.push_back(m);return static_cast<std::uint16_t>(document.materials.size()-1);
    };
    if(document.materials.size()<12)return;
    const auto recolor=[&](std::uint16_t slot,std::array<float,4> color) {
        const auto old=document.materials[slot].base_color;
        document.materials[slot].base_color=color;
        for(auto& a:document.appearances)for(auto& v:a.overrides)if(v.slot==slot) {
            for(int c=0;c<3;++c)v.material.base_color[c]=std::clamp(color[c]*v.material.base_color[c]/std::max(.001F,old[c]),0.F,1.F);
        }
    };
    recolor(0,{.88F,.85F,.76F,1});recolor(6,{.66F,.70F,.69F,1});
    recolor(5,{.36F,.32F,.27F,1});
    const auto cedar=add_material("Reference Canal entry cedar",{.46F,.32F,.20F,1});
    for(auto& o:document.objects) {
        const auto& n=o.name;
        // Reuse the complete supported appliance assemblies rather than adding20 new units.
        if(n=="Domestic balcony condenser casing" || n=="Domestic condenser grille" || n=="Domestic condenser wall connection" || n=="Domestic balcony condenser feet") {
            o.position[2]=-o.position[2]-.50F;o.rotation_degrees[1]=0;
            o.position[1]+=1.30F;
            // Wall brackets remain on the facade side, leaving the shared gallery clear.
        }
        if(n=="Domestic service meter cabinet")o.position[0]+=.55F;
        if(n=="Riverside entry canopy") {o.face_materials.fill(cedar);o.dimensions[1]=.11F;}
        if(n=="Riverside canopy supporting pier")o.face_materials.fill(cedar);
    }
    if(distant) return;
    std::uint32_t next_id=1;for(const auto& o:document.objects)next_id=std::max(next_id,o.id+1);
    const auto box=[&](const char* name,std::array<float,3> p,std::array<float,3> size,std::uint16_t m) {
        AssetObject o;o.id=next_id++;o.name=name;o.position=p;o.dimensions=size;o.face_materials.fill(m);document.objects.push_back(o);
    };
    // Slats on the outer canopy flank, never across the entrance or gallery.
    box("Domestic reference Canal entry slat screen",{-6.93F,1.40F,4.04F},{.045F,2.45F,.045F},cedar);
    document.objects.back().array_count={1,1,8};document.objects.back().array_spacing={0,0,.15F};

}
}
