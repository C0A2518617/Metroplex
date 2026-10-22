#pragma once
#include "engine/assets/asset_builder.h"
namespace metroplex::assets::reference_priority_pass08::target_0038 {
inline void apply(AssetDocument& d,bool distant){
    (void)distant;
    if(d.id!=make_test_asset_uuid(0x47524F5741424C45ULL+38U)||d.name!="White Loggia Charcoal House"||d.materials.size()!=19U)return;
    auto& roof=d.materials[14];
    if(roof.name!="Graphite roof and rail enamel / architectural roof"||!roof.texture.empty())return;
    // Keep existing X-running seams. A generic folded atlas would cross them
    // under the existing top-face UV mapping; no new grid or UV edit is added.
    const auto edit=[](AssetMaterialSlot& m){m.base_color={.12F,.14F,.16F,1};m.roughness=.88F;m.reflectivity=.03F;};
    edit(roof);
    for(auto& a:d.appearances)for(auto& o:a.overrides)if(o.slot==14U)edit(o.material);
}
}
