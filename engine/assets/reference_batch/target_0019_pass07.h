#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_priority_pass07::target_0019 {
inline void apply(AssetDocument& document,bool distant) {
    (void)distant;
    if(document.name!="Freight Processing" || document.materials.size()!=20U) return;
    if(std::any_of(document.objects.begin(),document.objects.end(),[](const AssetObject& o){return o.name.starts_with("Detail Pass07 freight");}))return;
    if(document.objects.size()+4U>512U)return;
    std::uint32_t next_id=1U;
    for(const auto& o:document.objects)next_id=std::max(next_id,o.id+1U);
    const auto add=[&](const char* label,std::array<float,3> position,std::array<float,3> dimensions)->AssetObject& {
        AssetObject o;o.id=next_id++;o.name=label;o.position=position;o.dimensions=dimensions;
        o.face_materials.fill(15U);document.objects.push_back(o);return document.objects.back();
    };
    // Reference open green boundary cue; all additions sit on existing side/rear plinths.
    // No front fence, gate, loading lip, personnel approach or original object is changed.
    auto& side_posts=add("Detail Pass07 freight boundary side posts",{-14.88F,.72F,-13.58F},{.065F,1.02F,.065F});
    side_posts.array_count={2U,1U,10U};side_posts.array_spacing={29.76F,0,2.56F};
    auto& side_rails=add("Detail Pass07 freight boundary open side rails",{-14.88F,.66F,-2.F},{.055F,.055F,23.2F});
    side_rails.array_count={2U,2U,1U};side_rails.array_spacing={29.76F,.46F,0};
    auto& rear_posts=add("Detail Pass07 freight boundary rear posts",{-14.28F,.72F,-13.88F},{.065F,1.02F,.065F});
    rear_posts.array_count={11U,1U,1U};rear_posts.array_spacing={2.856F,0,0};
    auto& rear_rails=add("Detail Pass07 freight boundary open rear rails",{0,.66F,-13.88F},{29.4F,.055F,.055F});
    rear_rails.array_count={1U,2U,1U};rear_rails.array_spacing={0,.46F,0};
}
}
