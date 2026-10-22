#pragma once
#include "engine/assets/asset_builder.h"
namespace metroplex::assets::reference_batch::target_0066_pass08 {
inline void apply(AssetDocument& d,bool distant){
 if(d.id.words!=std::array<std::uint32_t,4>{0x41424c87U,0x47524f57U,0x42161c8fU,0x820e0504U}
    ||d.name!="Hikari Neighborhood Drugstore"||d.materials.size()!=(distant?28U:27U))return;
 if(d.materials[16].texture!="wooddeck_used")return;
 std::size_t count=0;for(const auto& o:d.objects)if(o.name=="Reference pharmacy recessed timber entrance return"){
  ++count;for(auto slot:o.face_materials)if(slot!=16U)return;
 }
 if(!distant&&count!=2U)return;
 // Shared slot16 also serves the mat; slot17 also serves the health poster.
 // Preserve BOTH original slots. Clone only the two existing return surfaces.
 auto clone=[](AssetMaterialSlot m){m.name="Pass08 Hikari milled entrance return timber";
  m.texture="japan_house_refine_door_oak_v01";m.texture_scale_m=1.5F;return m;};
 const auto slot=static_cast<std::uint16_t>(d.materials.size());d.materials.push_back(clone(d.materials[16]));
 for(auto& a:d.appearances){auto source=d.materials[16];for(const auto& v:a.overrides)if(v.slot==16U)source=v.material;
  a.overrides.push_back({slot,clone(source)});
 }
 for(auto& o:d.objects)if(o.name=="Reference pharmacy recessed timber entrance return")o.face_materials[0]=slot;
 // No geometry/position/UV/door/route changes, no sign17 or original mat edits.
}
}
