#pragma once
#include "engine/assets/asset_builder.h"
namespace metroplex::assets::reference_batch::target_0067 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.name!="Sakura Three Shop Row" || document.materials.size()<31U) return;
    // Local albedo corrections; preserve texture identity, emission and semantic names.
    const auto finish=[](AssetMaterialSlot& material,std::size_t slot) {
        switch(slot) {
        case 0U: material.base_color={0.70F,0.50F,0.31F,1.0F}; material.texture.clear(); material.texture_scale_m=1.2F; material.roughness=.70F; break;
        case 1U: material.base_color={0.51F,0.49F,0.48F,1.0F}; material.texture_scale_m=4.4F; break;
        case 22U: material.base_color={0.30F,0.32F,0.30F,1.0F}; material.texture.clear(); material.texture_scale_m=1.3F; break;
        case 19U: material.base_color={0.88F,0.69F,0.47F,1.0F}; break;
        default: break;
        }
    };
    for(std::size_t slot=0;slot<document.materials.size();++slot) finish(document.materials[slot],slot);
    for(auto& appearance:document.appearances)
        for(auto& entry:appearance.overrides) finish(entry.material,entry.slot);
    for(auto& item:document.objects) if(item.name=="Row upper rear rooms") { item.face_materials={22U,22U,22U,22U,22U,22U}; }
    for(auto& item:document.objects) if(item.name=="Row upper aluminum sill") { item.face_materials={19U,19U,19U,19U,19U,19U}; }
    for(auto& item:document.objects) if(item.name=="Row upper sash upright") { item.face_materials={19U,19U,19U,19U,19U,19U}; }
    (void)distant;
    // Pass05: reference-supported surface relief; no unseen room or identity changes.
    if(distant)return;
    if(document.objects.size()+17U>512U)return;
    std::uint32_t detail_id=1U;
    for(const auto& o:document.objects) if(o.id>=detail_id) detail_id=o.id+1U;
    auto detail_box=[&](const char* label,std::array<float,3> p,std::array<float,3> size,std::uint16_t mat)->AssetObject& {
        AssetObject o;o.id=detail_id++;o.name=label;o.position=p;o.dimensions=size;o.face_materials.fill(mat);
        document.objects.push_back(o);return document.objects.back();
    };
    auto& seam=detail_box("Detail Pass05 standing seam roof rolls",{-7.15F,6.412F,-.20F},{.026F,.045F,7.15F},26);
    seam.array_count={30U,1U,1U};seam.array_spacing={.49F,0,0};
    for(const auto& span:std::array<std::array<float,2>,4>{{{-7.08F,8},{-3.62F,17},{1.16F,17},{5.96F,8}}}){
        auto& rib=detail_box("Detail Pass05 charcoal board front joints",{span[0],4.77F,1.813F},{.014F,2.87F,.018F},3);
        rib.array_count={static_cast<std::uint32_t>(span[1]),1U,1U};rib.array_spacing={.145F,0,0};
    }
    auto& flank=detail_box("Detail Pass05 visible charcoal side board joints",{-7.213F,4.77F,-3.58F},{.018F,2.87F,.014F},3);
    flank.array_count={1U,1U,37U};flank.array_spacing={0,0,.145F};
    for(float x:{-5.60F,-.80F,4.F}){
        auto& lattice=detail_box("Detail Pass05 glazed shop panel timber lattice",{x-1.F,1.50F,3.342F},{.032F,1.78F,.035F},19);
        lattice.array_count={13U,1U,1U};lattice.array_spacing={.167F,0,0};
        auto& rail=detail_box("Detail Pass05 glazed shop lattice crossrail",{x,1.32F,3.36F},{2.12F,.04F,.035F},19);
        rail.array_count={1U,2U,1U};rail.array_spacing={0,.57F,0};
    }
    for(float x:{-4.8F,0.F,4.8F})detail_box("Detail Pass05 upper meeting sash crossrail",{x,4.73F,1.935F},{2.08F,.04F,.035F},19);

}
}
