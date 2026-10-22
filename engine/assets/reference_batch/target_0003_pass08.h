#pragma once
#include "engine/assets/asset_builder.h"
namespace metroplex::assets::reference_priority_pass08::target_0003 {
inline void apply(AssetDocument& d,bool distant){
    (void)distant;
    if(d.id!=make_test_asset_uuid(0x47524F5741424C45ULL+3U)||d.name!="Modern Eaves Court Villa"||d.materials.size()!=16U)return;
    auto& roof=d.materials[14];
    if(roof.name!="Waterproof concrete roof bed"||!roof.texture.empty())return;
    // Existing geometric standing seams run along local Z. This atlas's long
    // folds run in the same top-face UV direction; no geometry/UV rotation.
    roof.texture="roof_metal_folded_smallshop_02";roof.texture_scale_m=4.6F;
    for(auto& a:d.appearances)for(auto& o:a.overrides)if(o.slot==14U){
        o.material.texture=roof.texture;o.material.texture_scale_m=roof.texture_scale_m;
    }
}
}
