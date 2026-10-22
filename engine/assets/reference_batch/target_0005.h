#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0005 {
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
    // The texture itself is a neutral beige tile; remove the second brown tint.
    recolor(0,{.94F,.86F,.73F,1});document.materials[0].texture_scale_m=.46F;
    for(auto& a:document.appearances)for(auto& v:a.overrides)if(v.slot==0)v.material.texture_scale_m=.46F;
    recolor(3,{.26F,.23F,.20F,1});recolor(6,{.19F,.22F,.24F,1});
    recolor(4,{.17F,.18F,.17F,1});document.materials[4].roughness=.40F;
    const auto frosted=add_material("Reference frosted balcony infill",{.53F,.54F,.51F,1},.68F);
    const auto slab=add_material("Reference warm balcony slab edge",{.68F,.63F,.53F,1});
    for(auto& o:document.objects) {
        if(o.name=="Balcony solid parapet") {
            // Three tile piers leave two fully guarded frosted panel zones.
            o.position[0]=-3.80F;o.dimensions[0]=1.40F;o.array_count[0]=3;o.array_spacing[0]=5.F;
        }
        if(o.name=="Balcony cantilever floor" || o.name=="Top balcony supported eave")o.face_materials.fill(slab);
        if(o.name=="Balcony parapet metal coping")o.face_materials.fill(3);
    }
    std::uint32_t next_id=1;for(const auto& o:document.objects)next_id=std::max(next_id,o.id+1);
    AssetObject panel;panel.id=next_id++;panel.name="Reference Garden frosted balcony guards";
    panel.position={-1.30F,.71F,4.73F};panel.dimensions={3.60F,1.02F,.10F};panel.face_materials.fill(frosted);
    panel.array_count={2,4,1};panel.array_spacing={5.F,2.95F,0};document.objects.push_back(panel);
    // Retain the whole coarse guard at distance; no rooftop detail in far.
    if(distant)return;
    AssetObject tank;tank.id=next_id++;tank.name="Domestic reference Garden roof tank";
    tank.position={4.90F,12.94F,-2.80F};tank.dimensions={1.02F,1.05F,1.02F};tank.face_materials.fill(11);document.objects.push_back(tank);
    AssetObject legs;legs.id=next_id++;legs.name="Domestic reference Garden roof tank legs";
    legs.position={4.48F,12.21F,-3.22F};legs.dimensions={.08F,.42F,.08F};legs.face_materials.fill(6);legs.array_count={2,1,2};legs.array_spacing={.84F,0,.84F};document.objects.push_back(legs);
    AssetObject lid;lid.id=next_id++;lid.name="Domestic reference Garden roof tank lid";
    lid.position={4.90F,13.49F,-2.80F};lid.dimensions={1.08F,.05F,1.08F};lid.face_materials.fill(11);document.objects.push_back(lid);

}
}
