#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0009_pass08_v2 {
// Incremental P8 v1: only the two existing exterior dado clones change RGB.
inline void brighten(AssetMaterialSlot& m){constexpr std::array<float,3> average{.48555253F,.44547200F,.39482348F};for(unsigned i=0;i<3;++i)m.base_color[i]=std::min(1.F,m.base_color[i]/average[i]);}
inline void apply(AssetDocument&d,bool distant){
 if(d.id.words!=std::array<std::uint32_t,4>{0x41424c4eU,0x47524f57U,0x07bc025eU,0x820e0504U}||d.name!="Neighborhood Cafe"||d.materials.size()!=(distant?40U:39U))return;
 const auto base=static_cast<std::uint16_t>(distant?37U:36U);
 constexpr std::array<std::uint16_t,2> source{6,25};
 for(unsigned g=0;g<2;++g){const auto&m=d.materials[base+g];if(m.name!="pass08 0009 exterior fine oak "+std::to_string(g)||m.texture!="japan_house_refine_door_oak_v01"||m.texture_scale_m!=1.F||m.emission!=0.F||m.base_color!=d.materials[source[g]].base_color)return;}
 for(const auto&a:d.appearances)for(unsigned g=0;g<2;++g){auto old=d.materials[source[g]].base_color;for(const auto&v:a.overrides)if(v.slot==source[g])old=v.material.base_color;for(const auto&v:a.overrides)if(v.slot==base+g&&v.material.base_color!=old)return;}
 for(unsigned g=0;g<2;++g)brighten(d.materials[base+g]);
 for(auto&a:d.appearances)for(auto&v:a.overrides)if(v.slot==base||v.slot==base+1U)brighten(v.material);
}
}
