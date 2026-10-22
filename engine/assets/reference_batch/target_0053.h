#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <cstdint>
namespace metroplex::assets::reference_batch::target_0053 {
inline void apply(AssetDocument& document, bool distant) {
    // Frozen BATCH107 baseline only; runtime identity, mesh lettering and semantics remain intact.
    auto paint=[&](std::size_t slot,std::array<float,4> color,const char* texture) {
        if(slot>=document.materials.size())return;
        auto update=[&](AssetMaterialSlot& m){m.base_color=color;if(texture)m.texture=texture;};
        update(document.materials[slot]);
        for(auto& a:document.appearances)for(auto& v:a.overrides)if(v.slot==slot)update(v.material);
    };

    auto scale=[&](std::size_t slot,float value){document.materials[slot].texture_scale_m=value;for(auto& a:document.appearances)for(auto& v:a.overrides)if(v.slot==slot)v.material.texture_scale_m=value;};

    // 16 ceramic tiles per texture: .32m repetition created approximately 2cm tiles.
    // The reference uses legible small facade tiles rather than a high-frequency gray wash.
    paint(0,{.94F,.90F,.81F,1.F},nullptr);scale(0,3.2F);
    for(auto& o:document.objects)if(o.name=="Supermarket continuous green floor fascia"){
        // Only ground retail has the green identity field. Upper stories have pale concrete belts.
        o.face_materials.fill(o.position[1]<5.F?18:7);
    }
    (void)distant;

}
}
