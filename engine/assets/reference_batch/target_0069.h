#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <cstdint>
namespace metroplex::assets::reference_batch::target_0069 {
inline void apply(AssetDocument& document, bool distant) {
    // Frozen BATCH107 baseline only; runtime identity, mesh lettering and semantics remain intact.

    auto scale=[&](std::size_t slot,float value){document.materials[slot].texture_scale_m=value;for(auto& a:document.appearances)for(auto& v:a.overrides)if(v.slot==slot)v.material.texture_scale_m=value;};

    // Separate the warm timber main facade from pale tile of the annex.
    const auto timber=static_cast<std::uint16_t>(document.materials.size());
    AssetMaterialSlot wood=document.materials[0];wood.name="Batch107 Showa warm timber facade";wood.texture="wooddeck_used";
    wood.base_color={.92F,.82F,.68F,1.F};wood.texture_scale_m=3.F;document.materials.push_back(wood);
    const auto teal=static_cast<std::uint16_t>(document.materials.size());
    AssetMaterialSlot sign=document.materials[11];sign.name="Metropolitan continuous emission Batch107 Showa oxidised teal sign";sign.texture.clear();sign.base_color={.28F,.46F,.46F,1.F};document.materials.push_back(sign);
    // Keep concrete returns, existing glazing and all opening/state proxy records.
    for(auto& o:document.objects){
        if(o.name=="Showa tiled main sales block")o.face_materials[0]=timber;
        if(o.name=="Showa department entrance identity [hours:day] face [retail:sign]")o.face_materials.fill(teal);
        if(o.name=="Showa later annex opaque sales block")o.face_materials.fill(0);
    }
    scale(0,4.F);
    // External I2, bounded material/opening portion only; reference/actual whole
    // front independently checked. Retain IDs/names/hours and original materials.
    // Existing glass/emission slots and ground/restaurant operation are untouched.
    std::uint32_t next_id=1;for(const auto& o:document.objects)next_id=std::max(next_id,o.id+1);
    std::vector<AssetObject> windows;
    for(auto& o:document.objects) {
        if(o.name=="Showa original main block")o.face_materials[0]=timber;
        if(!o.name.starts_with("Showa main sales room proxy"))continue;
        // Opaque timber infill replaces only the former blue exterior proxy.
        for(auto& face:o.face_materials)if(face==21)face=timber;
        // Two small punched windows per visible sales floor, within the existing
        // opening envelope, without moving structural bays or changing floors.
        if(!distant && (std::abs(o.position[0]+12.3F)<.1F || std::abs(o.position[0]+3.8F)<.1F)) {
            auto pane=o;pane.id=next_id++;pane.name="Detail Batch107 Showa bounded punched window";
            pane.dimensions[0]*=.42F;pane.dimensions[2]*=.52F;pane.position[2]+=.018F;
            pane.face_materials.fill(21);windows.push_back(pane);
        }
    }
    document.objects.insert(document.objects.end(),windows.begin(),windows.end());
    (void)distant;

}
}
