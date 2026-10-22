#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0065 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.materials.empty()) return;
    const auto add_material=[&](const char* name,std::array<float,4> color,float rough=.85F) {
        AssetMaterialSlot m;m.name=name;m.base_color=color;m.roughness=rough;m.reflectivity=.025F;
        document.materials.push_back(m);return static_cast<std::uint16_t>(document.materials.size()-1);
    };
    if(document.materials.size()<13)return;
    const auto recolor=[&](std::uint16_t slot,std::array<float,4> color) {
        const auto old=document.materials[slot].base_color;
        document.materials[slot].base_color=color;
        for(auto& a:document.appearances)for(auto& v:a.overrides)if(v.slot==slot) {
            for(int c=0;c<3;++c)v.material.base_color[c]=std::clamp(color[c]*v.material.base_color[c]/std::max(.001F,old[c]),0.F,1.F);
        }
    };
    // Reference is white render over charcoal ground stone, not full-height red brick.
    recolor(0,{.89F,.89F,.86F,1});recolor(1,{.88F,.88F,.84F,1});
    for(auto slot:{0,1}) {
        document.materials[slot].texture.clear();
        for(auto& a:document.appearances)for(auto& v:a.overrides)if(v.slot==slot)v.material.texture.clear();
    }
    const auto stone=add_material("Reference Station charcoal ground stone",{.39F,.40F,.38F,1},.94F);
    const auto cedar=add_material("Reference Station gate cedar",{.32F,.24F,.18F,1});
    // Explicit milled wood keeps this opaque gate out of the organic-bark path.
    // Retain the existing open gate, all timber tint and all lighting/glass slots.
    document.materials[cedar].texture="japan_house_refine_door_oak_v01";
    document.materials[cedar].texture_scale_m=1.5F;
    for(auto& a:document.appearances)for(auto& v:a.overrides)if(v.slot==cedar) {
        v.material.texture="japan_house_refine_door_oak_v01";
        v.material.texture_scale_m=1.5F;
    }
    std::uint32_t next_id=1;for(const auto& o:document.objects)next_id=std::max(next_id,o.id+1);
    std::vector<AssetObject> bases;
    for(auto& o:document.objects) {
        bool tile=false;for(auto m:o.face_materials)if(m==1)tile=true;
        const float bottom=o.position[1]-o.dimensions[1]*.5F,top=o.position[1]+o.dimensions[1]*.5F;
        // Split existing tall wall piers exactly at ground head band, no overlay/z fighting.
        if(tile && o.array_count[1]==1 && o.dimensions[1]>20.F && bottom<2.5F) {
            auto base=o;base.id=next_id++;base.name+=" / reference ground stone";
            base.position[1]=(bottom+2.5F)*.5F;base.dimensions[1]=2.5F-bottom;base.face_materials.fill(stone);bases.push_back(base);
            o.position[1]=(top+2.5F)*.5F;o.dimensions[1]=top-2.5F;
        } else if(tile && o.array_count[1]==1 && top<2.51F) o.face_materials.fill(stone);
        if(o.name=="Station low front boundary" || o.name=="Station screened refuse enclosure")o.face_materials.fill(stone);
        if(o.name=="Station gate tiled pier") {o.face_materials.fill(cedar);o.dimensions[0]=.70F;}
        if(o.name=="Station entry open gate canopy")o.face_materials.fill(cedar);
    }
    document.objects.insert(document.objects.end(),bases.begin(),bases.end());
    // Keep the entire existing2.7m gate-to-lobby path open. Only pier faces are timber.
    if(distant)return;
    AssetObject slats;slats.id=next_id++;slats.name="Domestic reference Station gate pier vertical slats";
    slats.position={-2.48F,1.39F,10.667F};slats.dimensions={.025F,2.40F,.027F};slats.face_materials.fill(3);
    slats.array_count={8,1,1};slats.array_spacing={.08F,0,0};document.objects.push_back(slats);
    slats.id=next_id++;slats.position[0]=1.92F;document.objects.push_back(slats);

}
}
