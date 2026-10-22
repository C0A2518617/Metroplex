#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0047 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.id.words!=std::array<std::uint32_t,4>{0x41424c74U,0x47524f57U,0x83f813d4U,0x820e0504U}) return;
    if(document.materials.size()!=12U) return;
    // All LODs receive the same albedo correction; keep textures and existing night emission.
    const auto baseline_materials=document.materials;
    document.materials[0].base_color={0.82F,0.77F,0.66F,document.materials[0].base_color[3]};
    document.materials[1].base_color={0.53F,0.51F,0.46F,document.materials[1].base_color[3]};
    document.materials[2].base_color={0.29F,0.32F,0.32F,document.materials[2].base_color[3]};
    document.materials[3].base_color={0.56F,0.57F,0.54F,document.materials[3].base_color[3]};
    document.materials[4].base_color={0.25F,0.36F,0.41F,document.materials[4].base_color[3]};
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
    for(auto& object:document.objects) {
        if(object.name=="Station entrance horizontal tenant fascia") {
            // Existing solid lintel: front plane Z6.14, plaque rear Z6.1425.
            object.position={0,3.82F,6.16F}; object.dimensions={3.0F,.75F,.035F};
        }
    }
    (void)distant;
}
}
