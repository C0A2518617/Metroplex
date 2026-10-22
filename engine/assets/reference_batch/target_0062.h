// A2 candidate: frozen baseline successor, target 0062 only.
#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0062 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.materials.size()<12)return;
    // Reference: vertical timber above an exposed concrete ground storey.
    // Reuse inspected, handle-free vertical oak grain, not horizontal siding.
    const auto finish=[](AssetMaterialSlot& m) {
        m.texture="japan_house_refine_door_oak_v01";m.texture_scale_m=1.F;
        m.base_color[0]*=.96F/.84F;m.base_color[1]*=.82F/.77F;m.base_color[2]*=.65F/.62F;
        for(unsigned c=0;c<3;++c)m.base_color[c]=std::clamp(m.base_color[c],0.F,1.F);
        m.roughness=.91F;
    };
    finish(document.materials[0]);
    for(auto& a:document.appearances)for(auto& v:a.overrides)if(v.slot==0)finish(v.material);
    document.materials[1].base_color={.79F,.80F,.76F,1.F};document.materials[1].roughness=.93F;
    document.materials[2].texture.clear();document.materials[2].base_color={.20F,.24F,.29F,1.F};document.materials[2].roughness=.87F;
    document.materials[3].base_color={.75F,.77F,.75F,1.F};
    document.materials[4].base_color={.30F,.38F,.40F,1.F};document.materials[4].roughness=.32F;
    document.materials[5].base_color={.43F,.44F,.41F,1.F};
    document.materials[6].base_color={.59F,.61F,.58F,1.F};document.materials[6].roughness=.74F;
    std::uint32_t next=1;for(const auto& o:document.objects)next=std::max(next,o.id+1);
    std::vector<AssetObject> upper;
    for(auto& o:document.objects) {
        const auto& n=o.name;
        if(n.starts_with("Aperture wall ") && o.array_count[1]==3) {
            auto timber=o;timber.id=next++;timber.name+=" [upper timber run]";
            timber.position[1]+=o.array_spacing[1];timber.array_count[1]=2;
            upper.push_back(timber);o.array_count[1]=1;o.face_materials.fill(1);
        }
        if(n=="Dwelling gable bearing wall")o.face_materials.fill(1);
        if(n=="Roof perimeter parapet" || n=="Roof perimeter return parapet")o.face_materials.fill(2);
    }
    document.objects.insert(document.objects.end(),upper.begin(),upper.end());
    // L footprint, complete stairs, galleries, entry doors, garden, bicycles
    // and mailbox remain in their frozen positions. No near-only detail added.
    (void)distant;
}
}
