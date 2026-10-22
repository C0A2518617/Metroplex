#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0070 {
inline void apply(AssetDocument& document,bool distant) {
    // Runtime UUID verified against frozen source and TARGET; exported project UUID is not used.
    if(document.id!=make_test_asset_uuid(0x47524F5741424C45ULL+70ULL))return;
    const auto before_materials=document.materials;
    // Frozen target near/far input only; retain IDs, names, provenance and semantic material names.
    if(document.materials.size()>0U) document.materials[0].base_color={0.98F,0.96F,0.9F,1.0F};
    if(document.materials.size()>1U) document.materials[1].base_color={0.93F,0.84F,0.7F,1.0F};
    if(document.materials.size()>2U) document.materials[2].base_color={0.3F,0.29F,0.26F,1.0F};
    if(document.materials.size()>3U) document.materials[3].base_color={0.5F,0.52F,0.5F,1.0F};
    if(document.materials.size()>1U) document.materials[1].texture="wooddeck_grayly";
    if(document.materials.size()>1U) document.materials[1].texture_scale_m=1.5F;
    if(document.materials.size()>3U) {
        const auto slot=static_cast<std::uint16_t>(document.materials.size());
        auto tile=document.materials[3];tile.name="Architectural reference entry kawara";
        tile.texture="roof_kawara_weathered_japan_02";tile.texture_scale_m=2.0F;
        tile.base_color={.86F,.65F,.45F,1.0F};document.materials.push_back(tile);
        for(auto& o:document.objects) {
            if(o.name=="Broad office entrance canopy") {o.face_materials.fill(slot);o.rotation_degrees[0]=8.0F;}
            if(o.name=="Roof low access enclosure" || (o.position[1]<3.4F && o.array_count[1]==1U))
                for(auto& face:o.face_materials)if(face==0U)face=1U;
        }
    }
    // Preserve each appearance's RGB offset while applying the target correction.
    // Window textures, alpha, emission and semantic names remain intact.
    for(auto& appearance:document.appearances)for(auto& override_material:appearance.overrides) {
        const auto slot=override_material.slot;
        if(slot>=before_materials.size() || slot>=document.materials.size())continue;
        const auto& before=before_materials[slot];const auto& after=document.materials[slot];
        for(std::size_t channel=0;channel<3U;++channel)
            override_material.material.base_color[channel]=std::clamp(
                override_material.material.base_color[channel]+after.base_color[channel]-before.base_color[channel],0.0F,1.0F);
        if(before.texture!=after.texture)override_material.material.texture=after.texture;
        if(before.texture_scale_m!=after.texture_scale_m)override_material.material.texture_scale_m=after.texture_scale_m;
    }
    (void)distant;
}
}
