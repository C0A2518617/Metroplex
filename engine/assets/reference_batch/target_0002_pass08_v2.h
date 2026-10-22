#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0002_pass08_v2 {
// Incremental: AFTER P8 v1, not an alternative to the v1 header.
struct Binding{bool distant;std::uint32_t id;const char* name;std::array<float,3> position,dimensions;};
inline constexpr Binding bindings[]={
{false,93U,"Loggia facade engaged pilaster",{-4.80000019F,3.5999999F,0.0500000007F},{0.460000008F,6.F,0.100000001F}},
{false,100U,"Loggia facade engaged pilaster",{4.80000019F,3.5999999F,0.0500000007F},{0.460000008F,6.F,0.100000001F}},
{false,105U,"Main building front corner pier",{-5.51999998F,3.5999999F,0.0199999996F},{0.25999999F,6.0999999F,0.239999995F}},
{false,107U,"Main building rear corner pier",{-5.51999998F,3.5999999F,-4.71999979F},{0.25999999F,6.0999999F,0.239999995F}},
{false,109U,"Main building front corner pier",{5.51999998F,3.5999999F,0.0199999996F},{0.25999999F,6.0999999F,0.239999995F}},
{false,111U,"Main building rear corner pier",{5.51999998F,3.5999999F,-4.71999979F},{0.25999999F,6.0999999F,0.239999995F}},
{false,296U,"Colonnade entablature beam",{0.F,6.55999994F,2.25F},{10.6000004F,0.200000003F,0.550000012F}},
{true,84U,"Main building front corner pier",{-5.51999998F,3.5999999F,0.0199999996F},{0.25999999F,6.0999999F,0.239999995F}},
{true,86U,"Main building rear corner pier",{-5.51999998F,3.5999999F,-4.71999979F},{0.25999999F,6.0999999F,0.239999995F}},
{true,88U,"Main building front corner pier",{5.51999998F,3.5999999F,0.0199999996F},{0.25999999F,6.0999999F,0.239999995F}},
{true,90U,"Main building rear corner pier",{5.51999998F,3.5999999F,-4.71999979F},{0.25999999F,6.0999999F,0.239999995F}},
{true,131U,"Colonnade entablature beam",{0.F,6.55999994F,2.25F},{10.6000004F,0.200000003F,0.550000012F}}
};
inline const Binding* binding(const AssetObject&o,bool distant){for(const auto&b:bindings)if(b.distant==distant&&b.id==o.id)return &b;return nullptr;}
inline AssetMaterialSlot corrected(AssetMaterialSlot m){m.name="pass08 v2 0002 bright structural oak";constexpr std::array<float,3> average{.48555253F,.44547200F,.39482348F};for(unsigned i=0;i<3;++i)m.base_color[i]=std::min(1.F,m.base_color[i]/average[i]);return m;}
inline void apply(AssetDocument&d,bool distant){
 if(d.id.words!=std::array<std::uint32_t,4>{0x41424c47U,0x47524f57U,0xb437ae4fU,0x820e0504U}||d.name!="Colonnade Wave Villa"||d.materials.size()!=18U)return;
 const auto&m=d.materials[17];if(m.name!="pass08 0002 exterior fine oak 0"||m.texture!="japan_house_refine_door_oak_v01"||m.emission!=0.F||m.texture_scale_m!=1.F)return;
 for(const auto&b:bindings)if(b.distant==distant){unsigned count=0;for(const auto&o:d.objects)if(o.id==b.id){if(o.name!=b.name||o.position!=b.position||o.dimensions!=b.dimensions||o.face_materials!=std::array<std::uint16_t,6>{17,17,17,17,17,17})return;++count;}if(count!=1)return;}
 d.materials.push_back(corrected(d.materials[17]));
 for(auto&a:d.appearances){const auto old=a.overrides;for(auto v:old)if(v.slot==17U){v.slot=18U;v.material=corrected(v.material);a.overrides.push_back(v);}}
 for(auto&o:d.objects)if(binding(o,distant))o.face_materials.fill(18U);
}
}
