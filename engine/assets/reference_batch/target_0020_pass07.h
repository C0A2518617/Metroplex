#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_priority_pass07::target_0020 {
inline void apply(AssetDocument& document,bool distant) {
    (void)distant;
    if(document.name!="Metro Foundry" || document.materials.size()!=25U) return;
    if(std::any_of(document.objects.begin(),document.objects.end(),[](const AssetObject& o){return o.name.starts_with("Detail Pass07 foundry");}))return;
    if(document.objects.size()+4U>512U)return;
    std::uint32_t next_id=1U;
    for(const auto& o:document.objects)next_id=std::max(next_id,o.id+1U);
    const auto add=[&](const char* label,std::array<float,3> position,std::array<float,3> dimensions)->AssetObject& {
        AssetObject o;o.id=next_id++;o.name=label;o.position=position;o.dimensions=dimensions;
        o.face_materials.fill(10U);document.objects.push_back(o);return document.objects.back();
    };
    // Reference green open boundary, confined to existing side/rear curb footprints.
    // The whole front edge and all process/vehicle/personnel approaches stay unchanged.
    auto& side_posts=add("Detail Pass07 foundry boundary side posts",{-13.85F,.76F,-13.55F},{.065F,.96F,.065F});
    side_posts.array_count={2U,1U,10U};side_posts.array_spacing={27.7F,0,2.84F};
    auto& side_rails=add("Detail Pass07 foundry boundary open side rails",{-13.85F,.72F,-.75F},{.055F,.055F,25.8F});
    side_rails.array_count={2U,2U,1U};side_rails.array_spacing={27.7F,.43F,0};
    auto& rear_posts=add("Detail Pass07 foundry boundary rear posts",{-13.25F,.76F,-13.85F},{.065F,.96F,.065F});
    rear_posts.array_count={11U,1U,1U};rear_posts.array_spacing={2.65F,0,0};
    auto& rear_rails=add("Detail Pass07 foundry boundary open rear rails",{0,.72F,-13.85F},{27.2F,.055F,.055F});
    rear_rails.array_count={1U,2U,1U};rear_rails.array_spacing={0,.43F,0};
}
}
