#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0025 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.id.words!=std::array<std::uint32_t,4>{0x41424c5eU,0x47524f57U,0xeb339deeU,0x820e0504U}) return;
    if(document.materials.size()!=11U) return;
    // All LODs receive the same albedo correction; keep textures and existing night emission.
    const auto baseline_materials=document.materials;
    document.materials[0].base_color={0.9F,0.87F,0.79F,document.materials[0].base_color[3]};
    document.materials[1].base_color={0.49F,0.51F,0.5F,document.materials[1].base_color[3]};
    document.materials[2].base_color={0.43F,0.45F,0.44F,document.materials[2].base_color[3]};
    document.materials[3].base_color={0.29F,0.26F,0.23F,document.materials[3].base_color[3]};
    document.materials[4].base_color={0.57F,0.65F,0.66F,document.materials[4].base_color[3]};
    // Apply the same RGB delta to each authored palette, keeping its relative variation.
    for(auto& appearance:document.appearances) for(auto& entry:appearance.overrides) {
        const auto slot=entry.slot;
        if(slot>=baseline_materials.size()) continue;
        for(std::size_t channel=0;channel<3;++channel)
            entry.material.base_color[channel]=std::clamp(entry.material.base_color[channel]
                +document.materials[slot].base_color[channel]-baseline_materials[slot].base_color[channel],0.0F,1.0F);
    }
    document.materials[4].roughness=.26F;
    document.materials[4].reflectivity=.28F;
    if(distant) return; // small reference fittings omitted from distant document
    std::uint32_t next_id=1;
    for(const auto& object:document.objects) next_id=std::max(next_id,object.id+1U);
    const auto add=[&](const char* name,std::array<float,3> position,std::array<float,3> dimensions,std::uint16_t material) -> AssetObject& {
        AssetObject object; object.id=next_id++; object.name=name; object.position=position; object.dimensions=dimensions;
        object.face_materials.fill(material); document.objects.push_back(object); return document.objects.back();
    };
    if(document.objects.size()>503U) return;
    auto& fascia=add("Reference 0025 supported entrance identity fascia",{2.9F,3.32F,3.16F},{2.8F,.70F,.04F},3U);
    fascia.face_materials[0]=9U; // original 4:1 office directory atlas; only exterior face
    // Guard rail sits on existing coping; coarse spacing avoids rooftop detail explosion.
    for(float z:{-7.0F,3.0F}) {
        add("Reference 0025 roof guard top rail",{0,18.08F,z},{11.8F,.06F,.06F},3U);
        auto& posts=add("Reference 0025 roof guard post array",{-5.9F,17.59F,z},{.06F,.98F,.06F},3U);
        posts.array_count={9U,1U,1U}; posts.array_spacing={1.475F,0,0};
    }
    for(float x:{-5.9F,5.9F}) {
        add("Reference 0025 roof side guard top rail",{x,18.08F,-2},{.06F,.06F,10.0F},3U);
        auto& posts=add("Reference 0025 roof side guard post array",{x,17.59F,-5.6F},{.06F,.98F,.06F},3U);
        posts.array_count={5U,1U,1U}; posts.array_spacing={0,0,1.8F};
    }
}
}
