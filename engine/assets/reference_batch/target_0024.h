#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0024 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.id.words != std::array<std::uint32_t,4>{0x41424c5dU, 0x47524f57U, 0x4cfc2435U, 0x820e0504U}) return;
    const auto refine=[](AssetMaterialSlot& m,std::size_t slot) {
        switch(slot) {
        case 0U:
            m.base_color[0]=std::clamp(m.base_color[0]+(0.0200F),0.0F,1.0F);
            m.base_color[1]=std::clamp(m.base_color[1]+(0.0100F),0.0F,1.0F);
            m.base_color[2]=std::clamp(m.base_color[2]+(-0.0100F),0.0F,1.0F);
            break;
        case 1U:
            m.texture="";
            m.base_color[0]=std::clamp(m.base_color[0]+(0.5500F),0.0F,1.0F);
            m.base_color[1]=std::clamp(m.base_color[1]+(0.5100F),0.0F,1.0F);
            m.base_color[2]=std::clamp(m.base_color[2]+(0.4700F),0.0F,1.0F);
            break;
        case 2U:
            m.base_color[0]=std::clamp(m.base_color[0]+(-0.0900F),0.0F,1.0F);
            m.base_color[1]=std::clamp(m.base_color[1]+(-0.1000F),0.0F,1.0F);
            m.base_color[2]=std::clamp(m.base_color[2]+(-0.1000F),0.0F,1.0F);
            break;
        case 3U:
            m.base_color[0]=std::clamp(m.base_color[0]+(0.0100F),0.0F,1.0F);
            m.base_color[1]=std::clamp(m.base_color[1]+(0.0200F),0.0F,1.0F);
            m.base_color[2]=std::clamp(m.base_color[2]+(0.0200F),0.0F,1.0F);
            break;
        case 4U:
            m.base_color[0]=std::clamp(m.base_color[0]+(0.1000F),0.0F,1.0F);
            m.base_color[1]=std::clamp(m.base_color[1]+(-0.0100F),0.0F,1.0F);
            m.base_color[2]=std::clamp(m.base_color[2]+(-0.0700F),0.0F,1.0F);
            break;
        default: break;
        }
    };
    // Keep each named appearance and its relative palette offsets; apply the same slot correction.
    for(std::size_t slot=0;slot<document.materials.size();++slot) refine(document.materials[slot],slot);
    for(auto& appearance:document.appearances)
        for(auto& value:appearance.overrides) refine(value.material,value.slot);
    // Reuse exact original roof transform: ribs follow local Z downslope, never across the fall.
    if(distant) return;
    if(document.objects.size()+2U>512U || document.materials.size()<4U) return;
    std::uint32_t next_id=1U;
    for(const auto& o:document.objects) next_id=std::max(next_id,o.id+1U);
    for(auto& o:document.objects) {
        if(o.name=="Entry wing outer front pier") o.face_materials.fill(3U);
        if(o.name=="Entrance cedar vertical joint rhythm") {
            o.array_count[0]=7U; o.array_spacing[0]=.12F;
        }
    }
    AssetObject seam;
    seam.id=next_id++; seam.name="Reference refinement: standing seams following roof fall";
    seam.position={-4.48F,4.296F,-1.266F}; seam.rotation_degrees={9.593135F,0,0};
    seam.dimensions={.022F,.028F,7.74F}; seam.face_materials.fill(2U);
    seam.array_count={12U,1U,1U}; seam.array_spacing={.45F,0,0};
    document.objects.push_back(seam);
    AssetObject cedar;
    cedar.id=next_id; cedar.name="Reference refinement: shallow outer cedar front joints";
    cedar.position={4.00F,1.55F,2.42F}; cedar.dimensions={.013F,2.88F,.012F};
    cedar.face_materials.fill(2U); cedar.array_count={5U,1U,1U}; cedar.array_spacing={.11F,0,0};
    document.objects.push_back(cedar);
}
}
