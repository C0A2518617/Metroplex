#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_priority_pass07::target_0033 {
inline void apply(AssetDocument& document,bool distant) {
    (void)distant;
    if(document.name!="Civic Market Terraces" || document.materials.size()!=33U) return;
    if(std::any_of(document.objects.begin(),document.objects.end(),[](const AssetObject& o){return o.name.starts_with("Detail Pass07 market");}))return;
    if(document.objects.size()+3U>512U)return;
    std::uint32_t next_id=1U;
    for(const auto& o:document.objects)next_id=std::max(next_id,o.id+1U);
    const auto add=[&](const char* label,std::array<float,3> position,std::array<float,3> dimensions)->AssetObject& {
        AssetObject o;o.id=next_id++;o.name=label;o.position=position;o.dimensions=dimensions;
        o.face_materials.fill(9U);document.objects.push_back(o);return document.objects.back();
    };
    // Low tubular guard immediately outside the existing planted bed241, within its forecourt.
    // Existing plant/bench/stall/route layouts are retained; no railing crosses an entrance.
    auto& posts=add("Detail Pass07 market planted bed low guard posts",{9.85F,.58F,20.45F},{.07F,.92F,.07F});
    posts.kind=AssetObjectKind::Cylinder;posts.segments=8U;
    posts.array_count={3U,1U,1U};posts.array_spacing={5.15F,0,0};
    auto& top=add("Detail Pass07 market planted bed low tubular guard",{15.F,1.04F,20.45F},{.07F,10.4F,.07F});
    top.kind=AssetObjectKind::Cylinder;top.segments=8U;top.rotation_degrees[2]=90.F;
    auto& lower=add("Detail Pass07 market planted bed low tubular return",{15.F,.58F,20.45F},{.055F,10.4F,.055F});
    lower.kind=AssetObjectKind::Cylinder;lower.segments=8U;lower.rotation_degrees[2]=90.F;
}
}
