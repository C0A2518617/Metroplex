#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0035 {
inline void apply(AssetDocument& document,bool distant) {
    // Runtime UUID verified against frozen source and TARGET; exported project UUID is not used.
    if(document.id!=make_test_asset_uuid(0x47524F5741424C45ULL+35ULL))return;
    const auto before_materials=document.materials;
    // Frozen target near/far input only; retain IDs, names, provenance and semantic material names.
    if(document.materials.size()>0U) document.materials[0].base_color={0.9F,0.89F,0.86F,1.0F};
    if(document.materials.size()>1U) document.materials[1].base_color={0.58F,0.59F,0.58F,1.0F};
    if(document.materials.size()>2U) document.materials[2].base_color={0.23F,0.24F,0.24F,1.0F};
    if(document.materials.size()>3U) document.materials[3].base_color={0.68F,0.69F,0.68F,1.0F};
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
    if(distant)return;
    // Only the taller roof has the visible maintenance guard in the reference.
    // Keep whole expanded near mesh bounded; never alter existing opening arrays.
    const auto add=[&](std::uint32_t id,const char* name,std::array<float,3> pos,
                       std::array<float,3> dim,std::array<std::uint32_t,3> count,
                       std::array<float,3> spacing) {
        if(document.objects.size()>=512U)return;
        for(const auto& existing:document.objects)if(existing.id==id)return;
        AssetObject o;o.id=id;o.name=name;o.position=pos;o.dimensions=dim;
        o.face_materials.fill(7U);o.array_count=count;o.array_spacing=spacing;
        document.objects.push_back(o);
    };
    add(35001U,"Detail Reference tall roof guard front back",{-7.7F,51.65F,-8.65F},{10.0F,.055F,.055F},{1U,1U,2U},{0,0,13.3F});
    add(35002U,"Detail Reference tall roof guard sides",{-12.65F,51.65F,-2.0F},{.055F,.055F,13.3F},{2U,1U,1U},{9.9F,0,0});
    add(35003U,"Detail Reference tall roof guard posts front back",{-12.65F,51.05F,-8.65F},{.055F,1.2F,.055F},{6U,1U,2U},{1.98F,0,13.3F});
    add(35004U,"Detail Reference tall roof guard posts side",{-12.65F,51.05F,-6.0F},{.055F,1.2F,.055F},{2U,1U,4U},{9.9F,0,2.65F});
}
}
