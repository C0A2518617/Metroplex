#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0031 {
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
    recolor(0,{.84F,.80F,.70F,1});
    document.materials[0].texture="wall_small_tile_japan_02";document.materials[0].texture_scale_m=.46F;
    for(auto& a:document.appearances)for(auto& v:a.overrides)if(v.slot==0){v.material.texture="wall_small_tile_japan_02";v.material.texture_scale_m=.46F;}
    recolor(4,{.18F,.23F,.25F,1});
    const auto frosted=add_material("Reference Twin satin frosted guard",{.46F,.51F,.51F,1},.64F);
    const auto brown=add_material("Reference Twin lowest bronze guard",{.28F,.23F,.20F,1});
    const auto stone=add_material("Reference Twin ground charcoal stone",{.31F,.32F,.30F,1},.93F);
    std::uint32_t next_id=1;for(const auto& o:document.objects)next_id=std::max(next_id,o.id+1);
    std::vector<AssetObject> lower_guards;
    for(auto& o:document.objects) {
        if(o.name=="Site balcony opaque guard" && o.position[2]>3.7F && o.array_count[1]==8) {
            auto base=o;base.id=next_id++;base.name+=" / reference lowest solid bronze";base.array_count[1]=1;base.face_materials.fill(brown);lower_guards.push_back(base);
            --o.array_count[1];o.position[1]+=o.array_spacing[1];o.face_materials.fill(frosted);
        }
        if(o.name=="Domestic guard rail supports" && o.position[2]>3.7F) {
            o.position[1]-=.45F;o.dimensions[1]=1.10F; // reuse existing posts as full panel mullions
        }
        if(o.name.find("entrance")!=std::string::npos && o.array_count[1]==1 && o.position[1]<3.10F) {
            for(auto& m:o.face_materials)if(m==0 || m==1)m=stone;
        }
        if(o.name=="Site common entrance canopy support") {o.dimensions[0]=.58F;o.dimensions[2]=.52F;o.face_materials.fill(stone);}
        if(o.name=="Site common entry garden canopy") {o.dimensions[1]=.28F;o.face_materials.fill(stone);}
    }
    document.objects.insert(document.objects.end(),lower_guards.begin(),lower_guards.end());
    // Splitting repeated guards changes object count, not expanded mesh count.
    if(distant)return;
    AssetObject tank;tank.id=next_id++;tank.name="Domestic reference Twin roof tank";tank.position={7.8F,29.60F,-2.8F};tank.dimensions={1.75F,1.45F,1.55F};tank.face_materials.fill(10);document.objects.push_back(tank);
    AssetObject legs;legs.id=next_id++;legs.name="Domestic reference Twin roof tank legs";legs.position={7.10F,28.34F,-3.40F};legs.dimensions={.10F,1.07F,.10F};legs.face_materials.fill(3);legs.array_count={2,1,2};legs.array_spacing={1.4F,0,1.2F};document.objects.push_back(legs);
    AssetObject cap;cap.id=next_id++;cap.name="Domestic reference Twin tank cap";cap.position={7.8F,30.36F,-2.8F};cap.dimensions={.48F,.06F,.48F};cap.face_materials.fill(10);document.objects.push_back(cap);

}
}
