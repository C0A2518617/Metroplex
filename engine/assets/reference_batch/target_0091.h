#pragma once
#include "engine/assets/asset_builder.h"
namespace metroplex::assets::reference_batch::target_0091 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.name!="Nakamura Neighborhood Barber" || document.materials.size()<28U) return;
    // Local albedo corrections; preserve texture identity, emission and semantic names.
    const auto finish=[](AssetMaterialSlot& material,std::size_t slot) {
        switch(slot) {
        case 0U: material.base_color={0.92F,0.83F,0.68F,1.0F}; break;
        case 1U: material.base_color={0.23F,0.26F,0.27F,1.0F}; break;
        case 17U: material.base_color={.57F,.43F,.29F,1.F}; material.texture.clear(); material.roughness=.70F; break;
        case 20U: material.base_color={0.29F,0.33F,0.35F,1.0F}; material.texture.clear(); material.texture_scale_m=1.8F; break;
        default: break;
        }
    };
    for(std::size_t slot=0;slot<document.materials.size();++slot) finish(document.materials[slot],slot);
    for(auto& appearance:document.appearances)
        for(auto& entry:appearance.overrides) finish(entry.material,entry.slot);
    for(auto& item:document.objects) if(item.name=="Barber upper residence volume") { item.face_materials={20U,20U,20U,20U,20U,20U}; }
    for(auto& item:document.objects) if(item.name=="Reference barber residence framing") { item.face_materials={20U,20U,20U,20U,20U,20U}; }
    for(auto& item:document.objects) if(item.name=="Reference barber residence horizontal framing") { item.face_materials={20U,20U,20U,20U,20U,20U}; }
    if(distant) return;
    if(document.objects.size()+1U>512U) return;
    std::uint32_t next_id=1U;
    for(const auto& item:document.objects) if(item.id>=next_id) next_id=item.id+1U;
    // Near-only reference silhouette details, clear of all public/service approaches.
    { AssetObject item; item.id=next_id++;
      item.name="Detail Reference batch Nakamura supported timber sign surround"; item.kind=AssetObjectKind::Box;
      item.position={-0.2F,2.76F,2.9F}; item.dimensions={3.91F,0.57F,0.06F};
      item.rotation_degrees={0.0F,0.0F,0.0F};
      item.face_materials={18U,18U,18U,18U,18U,18U};
      item.array_count={1U,1U,1U};
      item.array_spacing={0.0F,0.0F,0.0F}; item.segments=12U;
      document.objects.push_back(item); }
    // Pass05: reference-supported surface relief; no unseen room or identity changes.
    if(distant)return;
    if(document.objects.size()+11U>512U)return;
    std::uint32_t detail_id=1U;
    for(const auto& o:document.objects) if(o.id>=detail_id) detail_id=o.id+1U;
    auto detail_box=[&](const char* label,std::array<float,3> p,std::array<float,3> size,std::uint16_t mat)->AssetObject& {
        AssetObject o;o.id=detail_id++;o.name=label;o.position=p;o.dimensions=size;o.face_materials.fill(mat);
        document.objects.push_back(o);return document.objects.back();
    };
    // Front stripes occupy only solid wall strips; upper glass and the photo UV remain intact.
    for(float x:{-2.29F,-.24F,2.02F}){
        auto& rib=detail_box("Detail Pass05 barber charcoal vertical joints",{x,4.35F,1.914F},{.012F,2.48F,.018F},3);
        rib.array_count={3U,1U,1U};rib.array_spacing={.13F,0,0};
    }
    auto& flank=detail_box("Detail Pass05 barber visible side corrugations",{-2.412F,4.35F,-3.12F},{.018F,2.48F,.016F},3);
    flank.array_count={1U,1U,39U};flank.array_spacing={0,0,.13F};
    // The retained printed board gets raised timber edges; no generated replacement text.
    auto& edge=detail_box("Detail Pass05 barber sign frame horizontal",{-.2F,2.76F+.233F,2.983F},{3.85F,.044F,.035F},18);
    edge.array_count={1U,2U,1U};edge.array_spacing={0,-.466F,0};
    auto& stile=detail_box("Detail Pass05 barber sign frame vertical",{-2.11F,2.76F,2.983F},{.044F,.51F,.035F},18);
    stile.array_count={2U,1U,1U};stile.array_spacing={3.82F,0,0};
    auto& dado=detail_box("Detail Pass05 barber shop waist vertical timber joints",{-1.9F,.48F,2.764F},{.014F,.63F,.025F},18);
    dado.array_count={23U,1U,1U};dado.array_spacing={.13F,0,0};

}
}
