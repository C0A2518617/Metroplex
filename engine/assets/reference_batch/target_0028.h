#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0028 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.id.words != std::array<std::uint32_t,4>{0x41424c61U, 0x47524f57U, 0xc5da0b19U, 0x820e0504U}) return;
    const auto refine=[](AssetMaterialSlot& m,std::size_t slot) {
        switch(slot) {
        case 0U:
            m.base_color[0]=std::clamp(m.base_color[0]+(0.1100F),0.0F,1.0F);
            m.base_color[1]=std::clamp(m.base_color[1]+(0.1100F),0.0F,1.0F);
            m.base_color[2]=std::clamp(m.base_color[2]+(0.1000F),0.0F,1.0F);
            break;
        case 1U:
            m.base_color[0]=std::clamp(m.base_color[0]+(0.3500F),0.0F,1.0F);
            m.base_color[1]=std::clamp(m.base_color[1]+(0.3200F),0.0F,1.0F);
            m.base_color[2]=std::clamp(m.base_color[2]+(0.2900F),0.0F,1.0F);
            break;
        case 3U:
            m.base_color[0]=std::clamp(m.base_color[0]+(0.0200F),0.0F,1.0F);
            m.base_color[1]=std::clamp(m.base_color[1]+(-0.0800F),0.0F,1.0F);
            m.base_color[2]=std::clamp(m.base_color[2]+(-0.1300F),0.0F,1.0F);
            break;
        case 4U:
            m.base_color[0]=std::clamp(m.base_color[0]+(0.1800F),0.0F,1.0F);
            m.base_color[1]=std::clamp(m.base_color[1]+(0.1600F),0.0F,1.0F);
            m.base_color[2]=std::clamp(m.base_color[2]+(0.1400F),0.0F,1.0F);
            break;
        default: break;
        }
    };
    // Keep each named appearance and its relative palette offsets; apply the same slot correction.
    for(std::size_t slot=0;slot<document.materials.size();++slot) refine(document.materials[slot],slot);
    for(auto& appearance:document.appearances)
        for(auto& value:appearance.overrides) refine(value.material,value.slot);
    (void)distant; // Material corrections must also precede the immutable distant baseline output.
}
}
