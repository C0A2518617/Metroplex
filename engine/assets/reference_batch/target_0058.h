#pragma once
#include "engine/assets/asset_builder.h"
namespace metroplex::assets::reference_batch::target_0058 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.name!="Mitsuba Department Store" || document.materials.size()<27U) return;
    // Local albedo corrections; preserve texture identity, emission and semantic names.
    const auto finish=[](AssetMaterialSlot& material,std::size_t slot) {
        switch(slot) {
        case 0U: material.base_color={0.89F,0.83F,0.71F,1.0F}; material.texture_scale_m=1.28F; break;
        case 2U: material.base_color={0.58F,0.58F,0.55F,1.0F}; break;
        case 24U: material.base_color={0.44F,0.3F,0.39F,1.0F}; break;
        default: break;
        }
    };
    for(std::size_t slot=0;slot<document.materials.size();++slot) finish(document.materials[slot],slot);
    for(auto& appearance:document.appearances)
        for(auto& entry:appearance.overrides) finish(entry.material,entry.slot);
    for(auto& item:document.objects) if(item.name=="Detail roof safety railing post") { item.array_count={33U,1U,1U}; item.array_spacing={0.61875F,0.0F,0.0F}; }
    for(auto& item:document.objects) if(item.name=="Detail independent split noren curtain") { item.face_materials={24U,24U,24U,24U,24U,24U}; }
    (void)distant;
    // Pass05 bounded reference detail.
    if(distant)return;
    if(document.objects.size()+8U>512U)return;
    std::uint32_t detail_id=1U;
    for(const auto& o:document.objects) if(o.id>=detail_id) detail_id=o.id+1U;
    auto detail_box=[&](const char* label,std::array<float,3> p,std::array<float,3> size,std::uint16_t mat)->AssetObject& {
        AssetObject o;o.id=detail_id++;o.name=label;o.position=p;o.dimensions=size;o.face_materials.fill(mat);
        document.objects.push_back(o);return document.objects.back();
    };
    // Two inactive top-front bays receive shallow blinds behind the retained glass.
    for(float x:{-2.5F,7.5F}){
        auto& slat=detail_box("Detail Pass05 department inactive top bay venetian slats",{x,17.20F,7.802F},{4.1F,.025F,.022F},16);
        slat.array_count={1U,15U,1U};slat.array_spacing={0,-.125F,0};
    }
    for(float x:{-8.F,-5.8F}){
        auto& fan=detail_box("Detail Pass05 department outdoor unit round fan",{x,18.78F,-3.985F},{.78F,.035F,.78F},21);
        fan.kind=AssetObjectKind::Cylinder;fan.rotation_degrees[0]=90.F;fan.segments=20U;
        auto& hub=detail_box("Detail Pass05 department fan central hub",{x,18.78F,-3.958F},{.12F,.05F,.12F},9);
        hub.kind=AssetObjectKind::Cylinder;hub.rotation_degrees[0]=90.F;hub.segments=12U;
    }

}
}
