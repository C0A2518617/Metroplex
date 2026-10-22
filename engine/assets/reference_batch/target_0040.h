#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0040 {
inline void apply(AssetDocument& document,bool distant) {
    (void)distant;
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
    recolor(0,{.82F,.78F,.70F,1});
    document.materials[0].texture="wall_small_tile_japan_02";document.materials[0].texture_scale_m=.46F;
    for(auto& a:document.appearances)for(auto& v:a.overrides)if(v.slot==0){v.material.texture="wall_small_tile_japan_02";v.material.texture_scale_m=.46F;}
    recolor(3,{.28F,.27F,.23F,1});recolor(6,{.22F,.23F,.23F,1});
    const auto cream=add_material("Reference Alley warm solid balcony",{.74F,.72F,.64F,1});
    const auto silver=add_material("Reference Alley satin rail",{.56F,.58F,.56F,1},.64F);
    const auto belt=add_material("Reference Alley grey slab band",{.40F,.42F,.41F,1});
    bool has_guard=false;
    for(auto& o:document.objects) {
        if(o.name=="Gallery lower rail" && o.position[2]>4.F) {
            o.position[1]=.65F;o.dimensions={5.F,.88F,.14F};o.face_materials.fill(cream);has_guard=true;
        }
        if(o.name=="Gallery continuous top rail" && o.position[2]>4.F)o.face_materials.fill(silver);
        if(o.name=="Balcony side cheek and privacy screen")o.face_materials.fill(cream);
        if(o.name=="Dwelling continuous floor slab") {for(auto& m:o.face_materials)m=belt;}
        if(o.name=="Balcony cantilever floor" || o.name=="Top balcony supported eave")o.face_materials.fill(belt);
    }
    // Retire only hidden duplicate front guard stock, never stairs/gallery rails.
    std::erase_if(document.objects,[](const AssetObject& o){return o.position[2]>4.F &&
        (o.name=="Gallery horizontal steel guard rail" || o.name=="Gallery supported vertical rails");});
    if(!has_guard) {
        std::uint32_t id=1;for(const auto& o:document.objects)id=std::max(id,o.id+1);
        AssetObject guard;guard.id=id;guard.name="Reference Alley coarse solid balcony guard";
        guard.position={1.10F,.65F,4.13F};guard.dimensions={5.F,.88F,.14F};guard.face_materials.fill(cream);
        guard.array_count={1,4,1};guard.array_spacing={0,2.95F,0};document.objects.push_back(guard);
    }

}
}
