#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0054 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.id.words!=std::array<std::uint32_t,4>{0x41424c7bU,0x47524f57U,0xd77c67e3U,0x820e0504U}) return;
    if(document.materials.size()!=12U) return;
    // All LODs receive the same albedo correction; keep textures and existing night emission.
    const auto baseline_materials=document.materials;
    document.materials[0].base_color={0.85F,0.82F,0.74F,document.materials[0].base_color[3]};
    document.materials[1].base_color={0.36F,0.55F,0.56F,document.materials[1].base_color[3]};
    document.materials[2].base_color={0.29F,0.3F,0.29F,document.materials[2].base_color[3]};
    document.materials[3].base_color={0.62F,0.63F,0.6F,document.materials[3].base_color[3]};
    document.materials[4].base_color={0.25F,0.37F,0.41F,document.materials[4].base_color[3]};
    // Preserve relative palette differences while applying the same albedo correction.
    for(auto& appearance:document.appearances) for(auto& override_slot:appearance.overrides) {
        const auto slot=override_slot.slot;
        if(slot>=baseline_materials.size()) continue;
        for(std::size_t channel=0;channel<3;++channel)
            override_slot.material.base_color[channel]=std::clamp(override_slot.material.base_color[channel]
                +document.materials[slot].base_color[channel]-baseline_materials[slot].base_color[channel],0.0F,1.0F);
    }
    document.materials[4].roughness=.26F;
    document.materials[4].reflectivity=.28F;
    for(auto& object:document.objects)
        if(object.name=="Entry cantilever supported canopy") object.face_materials.fill(8U);
    (void)distant;
}
}
