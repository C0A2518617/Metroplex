#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0029 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.id.words!=std::array<std::uint32_t,4>{0x41424c62U,0x47524f57U,0x641184d2U,0x820e0504U}) return;
    if(document.materials.size()!=11U) return;
    // All LODs receive the same albedo correction; keep textures and existing night emission.
    const auto baseline_materials=document.materials;
    document.materials[0].base_color={0.9F,0.89F,0.85F,document.materials[0].base_color[3]};
    document.materials[1].base_color={0.58F,0.59F,0.57F,document.materials[1].base_color[3]};
    document.materials[2].base_color={0.45F,0.48F,0.48F,document.materials[2].base_color[3]};
    document.materials[3].base_color={0.54F,0.68F,0.74F,document.materials[3].base_color[3]};
    document.materials[4].base_color={0.42F,0.45F,0.44F,document.materials[4].base_color[3]};
    // Apply the same RGB delta to each authored palette, keeping its relative variation.
    for(auto& appearance:document.appearances) for(auto& entry:appearance.overrides) {
        const auto slot=entry.slot;
        if(slot>=baseline_materials.size()) continue;
        for(std::size_t channel=0;channel<3;++channel)
            entry.material.base_color[channel]=std::clamp(entry.material.base_color[channel]
                +document.materials[slot].base_color[channel]-baseline_materials[slot].base_color[channel],0.0F,1.0F);
    }
    document.materials[3].roughness=.26F;
    document.materials[3].reflectivity=.28F;
    if(distant)return;
    // Reference rooftop rails and slender mast; keep plant, crown and envelope.
    const auto box=[&](const char* name,std::array<float,3> p,std::array<float,3> size,
                       std::array<std::uint32_t,3> count=std::array<std::uint32_t,3>{1,1,1},
                       std::array<float,3> spacing=std::array<float,3>{0,0,0}) {
        AssetObject o;for(const auto& v:document.objects)o.id=std::max(o.id,v.id+1);
        o.name=name;o.position=p;o.dimensions=size;o.face_materials.fill(8);
        o.array_count=count;o.array_spacing=spacing;document.objects.push_back(o);
    };
    for(float y:{91.48F,92.F}) {
        for(float z:{-8.8F,3.8F})box("Reference rooftop end guard rail",{0,y,z},{12.2F,.045F,.045F});
        for(float x:{-6.1F,6.1F})box("Reference rooftop side guard rail",{x,y,-2.5F},{.045F,.045F,12.6F});
    }
    for(float z:{-8.8F,3.8F})box("Reference rooftop end guard posts",{-6.1F,91.49F,z},{.045F,1.10F,.045F},{9,1,1},{1.525F,0,0});
    for(float x:{-6.1F,6.1F})box("Reference rooftop side guard posts",{x,91.49F,-7.225F},{.045F,1.10F,.045F},{1,1,7},{0,0,1.575F});
    box("Reference slender rooftop equipment mast",{4.6F,93.0F,-4.3F},{.065F,3.0F,.065F});
}
}
