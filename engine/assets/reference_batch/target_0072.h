#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0072 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.id.words!=std::array<std::uint32_t,4>{0x41424c8dU,0x47524f57U,0xf762f6e5U,0x820e0504U}) return;
    if(document.materials.size()!=14U) return;
    // All LODs receive the same albedo correction; keep textures and existing night emission.
    const auto baseline_materials=document.materials;
    document.materials[0].base_color={0.7F,0.7F,0.64F,document.materials[0].base_color[3]};
    document.materials[1].base_color={0.51F,0.52F,0.48F,document.materials[1].base_color[3]};
    document.materials[2].base_color={0.24F,0.28F,0.28F,document.materials[2].base_color[3]};
    document.materials[3].base_color={0.43F,0.45F,0.43F,document.materials[3].base_color[3]};
    document.materials[4].base_color={0.23F,0.36F,0.39F,document.materials[4].base_color[3]};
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
    auto copper=document.materials[7];
    copper.name="Reference 0072 aged copper canopy and crown";
    copper.texture.clear(); copper.base_color={.49F,.30F,.22F,1};
    copper.reflectivity=.20F; copper.roughness=.67F; copper.emission=0;
    const auto copper_slot=static_cast<std::uint16_t>(document.materials.size());
    document.materials.push_back(copper);
    for(auto& object:document.objects) {
        const bool entrance=object.name=="Street entrance cantilever canopy" || object.name=="Canopy ground to soffit support";
        const bool crown=(object.name=="Roof side metal coping" || object.name=="Roof end metal coping") && object.position[1]>30;
        if(entrance || crown || object.name=="Roof mechanical room waterproof cap") object.face_materials.fill(copper_slot);
    }
    if(distant) return; // small reference fittings omitted from distant document
    std::uint32_t next_id=1;
    for(const auto& object:document.objects) next_id=std::max(next_id,object.id+1U);
    const auto add=[&](const char* name,std::array<float,3> position,std::array<float,3> dimensions,std::uint16_t material) -> AssetObject& {
        AssetObject object; object.id=next_id++; object.name=name; object.position=position; object.dimensions=dimensions;
        object.face_materials.fill(material); document.objects.push_back(object); return document.objects.back();
    };
    if(document.objects.size()>509U) return;
    auto& main=add("Reference 0072 lintel supported identity plaque",{0,4.15F,1.16F},{3.6F,.9F,.035F},8U);
    main.face_materials[0]=9U;
    for(float x:{-8.0F,8.0F}) {
        auto& kiosk=add("Reference 0072 kiosk opaque band identity plaque",{x,3.93F,9.16F},{2.8F,.7F,.035F},8U);
        kiosk.face_materials[0]=9U;
    }
}
}
