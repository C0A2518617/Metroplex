#pragma once
#include "engine/assets/asset_builder.h"
namespace metroplex::assets::reference_batch::target_0074 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.name!="Koyo Dining & Entertainment Tower" || document.materials.size()<23U) return;
    // Local albedo corrections; preserve texture identity, emission and semantic names.
    const auto finish=[](AssetMaterialSlot& material,std::size_t slot) {
        switch(slot) {
        case 0U: material.base_color={0.66F,0.63F,0.56F,1.0F}; break;
        case 2U: material.base_color={0.56F,0.54F,0.49F,1.0F}; break;
        case 17U: material.base_color={0.3F,0.13F,0.17F,1.0F}; break;
        case 18U: material.base_color={0.6F,0.53F,0.39F,1.0F}; break;
        case 22U: material.base_color={0.72F,0.66F,0.55F,1.0F}; break;
        default: break;
        }
    };
    for(std::size_t slot=0;slot<document.materials.size();++slot) finish(document.materials[slot],slot);
    for(auto& appearance:document.appearances)
        for(auto& entry:appearance.overrides) finish(entry.material,entry.slot);
    (void)distant;
    // Pass05 bounded reference detail.
    if(distant)return;
    if(document.objects.size()+5U>512U)return;
    std::uint32_t detail_id=1U;
    for(const auto& o:document.objects) if(o.id>=detail_id) detail_id=o.id+1U;
    auto detail_box=[&](const char* label,std::array<float,3> p,std::array<float,3> size,std::uint16_t mat)->AssetObject& {
        AssetObject o;o.id=detail_id++;o.name=label;o.position=p;o.dimensions=size;o.face_materials.fill(mat);
        document.objects.push_back(o);return document.objects.back();
    };
    // Timber wraps existing returns only; the 3.68m central opening is kept clear.
    for(float x:{-7.64F,-3.02F}){
        auto& slat=detail_box("Detail Pass05 Koyo entry return warm timber battens",{x,1.60F,8.175F},{.045F,2.74F,.045F},8);
        slat.array_count={5U,1U,1U};slat.array_spacing={.145F,0,0};
    }
    auto& canopy=detail_box("Detail Pass05 Koyo entry canopy timber comb",{-8.38F,3.305F,9.24F},{.055F,.14F,2.83F},8);
    canopy.array_count={39U,1U,1U};canopy.array_spacing={.178F,0,0};
    auto& fascia=detail_box("Detail Pass05 Koyo canopy timber front edge",{-5.F,3.23F,10.665F},{7.15F,.15F,.07F},8);
    (void)fascia;

}
}
