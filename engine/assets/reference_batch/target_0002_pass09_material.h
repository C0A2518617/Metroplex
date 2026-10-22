#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0002_pass09_material {
// P8 final Near/public-Far input only. Never reapply old generators.
// Authoring reflectivity is NOT metalness; .14 maps to dielectric F0~.03994.
struct Binding{bool distant;std::uint32_t id;AssetObjectKind kind;const char* name;std::array<float,3> position,rotation,dimensions;std::array<std::uint32_t,3> count;std::array<float,3> spacing;std::uint32_t segments;};
inline constexpr Binding bindings[]={
{false,274U,AssetObjectKind(0),"Colonnade monumental column",{-4.80000019F,3.6500001F,2.25F},{0.F,0.F,0.F},{0.49000001F,5.5999999F,0.49000001F},{1U,1U,1U},{0.F,0.F,0.F},8U},
{false,275U,AssetObjectKind(0),"Colonnade column capital",{-4.80000019F,6.48000002F,2.25F},{0.F,0.F,0.F},{0.720000029F,0.239999995F,0.720000029F},{1U,1U,1U},{0.F,0.F,0.F},12U},
{false,276U,AssetObjectKind(0),"Colonnade balcony tie",{-4.80000019F,3.57999992F,2.25F},{0.F,0.F,0.F},{0.680000007F,0.200000003F,0.680000007F},{1U,1U,1U},{0.F,0.F,0.F},12U},
{false,278U,AssetObjectKind(0),"Colonnade monumental column",{-1.60000002F,3.6500001F,2.25F},{0.F,0.F,0.F},{0.49000001F,5.5999999F,0.49000001F},{1U,1U,1U},{0.F,0.F,0.F},8U},
{false,279U,AssetObjectKind(0),"Colonnade column capital",{-1.60000002F,6.48000002F,2.25F},{0.F,0.F,0.F},{0.720000029F,0.239999995F,0.720000029F},{1U,1U,1U},{0.F,0.F,0.F},12U},
{false,280U,AssetObjectKind(0),"Colonnade balcony tie",{-1.60000002F,3.57999992F,2.25F},{0.F,0.F,0.F},{0.680000007F,0.200000003F,0.680000007F},{1U,1U,1U},{0.F,0.F,0.F},12U},
{false,282U,AssetObjectKind(0),"Colonnade monumental column",{1.60000002F,3.6500001F,2.25F},{0.F,0.F,0.F},{0.49000001F,5.5999999F,0.49000001F},{1U,1U,1U},{0.F,0.F,0.F},8U},
{false,283U,AssetObjectKind(0),"Colonnade column capital",{1.60000002F,6.48000002F,2.25F},{0.F,0.F,0.F},{0.720000029F,0.239999995F,0.720000029F},{1U,1U,1U},{0.F,0.F,0.F},12U},
{false,284U,AssetObjectKind(0),"Colonnade balcony tie",{1.60000002F,3.57999992F,2.25F},{0.F,0.F,0.F},{0.680000007F,0.200000003F,0.680000007F},{1U,1U,1U},{0.F,0.F,0.F},12U},
{false,286U,AssetObjectKind(0),"Colonnade monumental column",{4.80000019F,3.6500001F,2.25F},{0.F,0.F,0.F},{0.49000001F,5.5999999F,0.49000001F},{1U,1U,1U},{0.F,0.F,0.F},8U},
{false,287U,AssetObjectKind(0),"Colonnade column capital",{4.80000019F,6.48000002F,2.25F},{0.F,0.F,0.F},{0.720000029F,0.239999995F,0.720000029F},{1U,1U,1U},{0.F,0.F,0.F},12U},
{false,288U,AssetObjectKind(0),"Colonnade balcony tie",{4.80000019F,3.57999992F,2.25F},{0.F,0.F,0.F},{0.680000007F,0.200000003F,0.680000007F},{1U,1U,1U},{0.F,0.F,0.F},12U},
{false,289U,AssetObjectKind(0),"Balcony architrave beam",{0.F,3.57999992F,2.25F},{0.F,0.F,0.F},{10.3999996F,0.180000007F,0.449999988F},{1U,1U,1U},{0.F,0.F,0.F},12U},
{true,116U,AssetObjectKind(0),"Colonnade monumental column",{-4.80000019F,3.6500001F,2.25F},{0.F,0.F,0.F},{0.49000001F,5.5999999F,0.49000001F},{1U,1U,1U},{0.F,0.F,0.F},8U},
{true,117U,AssetObjectKind(0),"Colonnade column capital",{-4.80000019F,6.48000002F,2.25F},{0.F,0.F,0.F},{0.720000029F,0.239999995F,0.720000029F},{1U,1U,1U},{0.F,0.F,0.F},12U},
{true,118U,AssetObjectKind(0),"Colonnade balcony tie",{-4.80000019F,3.57999992F,2.25F},{0.F,0.F,0.F},{0.680000007F,0.200000003F,0.680000007F},{1U,1U,1U},{0.F,0.F,0.F},12U},
{true,120U,AssetObjectKind(0),"Colonnade monumental column",{-1.60000002F,3.6500001F,2.25F},{0.F,0.F,0.F},{0.49000001F,5.5999999F,0.49000001F},{1U,1U,1U},{0.F,0.F,0.F},8U},
{true,121U,AssetObjectKind(0),"Colonnade column capital",{-1.60000002F,6.48000002F,2.25F},{0.F,0.F,0.F},{0.720000029F,0.239999995F,0.720000029F},{1U,1U,1U},{0.F,0.F,0.F},12U},
{true,122U,AssetObjectKind(0),"Colonnade balcony tie",{-1.60000002F,3.57999992F,2.25F},{0.F,0.F,0.F},{0.680000007F,0.200000003F,0.680000007F},{1U,1U,1U},{0.F,0.F,0.F},12U},
{true,124U,AssetObjectKind(0),"Colonnade monumental column",{1.60000002F,3.6500001F,2.25F},{0.F,0.F,0.F},{0.49000001F,5.5999999F,0.49000001F},{1U,1U,1U},{0.F,0.F,0.F},8U},
{true,125U,AssetObjectKind(0),"Colonnade column capital",{1.60000002F,6.48000002F,2.25F},{0.F,0.F,0.F},{0.720000029F,0.239999995F,0.720000029F},{1U,1U,1U},{0.F,0.F,0.F},12U},
{true,126U,AssetObjectKind(0),"Colonnade balcony tie",{1.60000002F,3.57999992F,2.25F},{0.F,0.F,0.F},{0.680000007F,0.200000003F,0.680000007F},{1U,1U,1U},{0.F,0.F,0.F},12U},
{true,128U,AssetObjectKind(0),"Colonnade monumental column",{4.80000019F,3.6500001F,2.25F},{0.F,0.F,0.F},{0.49000001F,5.5999999F,0.49000001F},{1U,1U,1U},{0.F,0.F,0.F},8U},
{true,129U,AssetObjectKind(0),"Colonnade column capital",{4.80000019F,6.48000002F,2.25F},{0.F,0.F,0.F},{0.720000029F,0.239999995F,0.720000029F},{1U,1U,1U},{0.F,0.F,0.F},12U},
{true,130U,AssetObjectKind(0),"Colonnade balcony tie",{4.80000019F,3.57999992F,2.25F},{0.F,0.F,0.F},{0.680000007F,0.200000003F,0.680000007F},{1U,1U,1U},{0.F,0.F,0.F},12U}
};
inline const Binding* binding(const AssetObject&o,bool distant){for(const auto&b:bindings)if(b.distant==distant&&b.id==o.id)return &b;return nullptr;}
inline bool exact(const AssetObject&o,const Binding&b){return o.kind==b.kind&&o.name==b.name&&o.position==b.position&&o.rotation_degrees==b.rotation&&o.dimensions==b.dimensions&&o.array_count==b.count&&o.array_spacing==b.spacing&&o.segments==b.segments&&o.face_materials==std::array<std::uint16_t,6>{13,13,13,13,13,13};}
inline void apply(AssetDocument&d,bool distant,float roughness,float reflectivity){
 // Only the two measured-plan candidates are permitted; no arbitrary tuning.
 const bool restrained=roughness==.64F&&reflectivity==.04F;
 const bool stronger=roughness==.56F&&reflectivity==.14F;
 if(!restrained&&!stronger)return;
 if(d.id.words!=std::array<std::uint32_t,4>{0x41424c47U,0x47524f57U,0xb437ae4fU,0x820e0504U}||d.name!="Colonnade Wave Villa"||d.materials.size()!=19U)return;
 const auto&m=d.materials[13];
 if(m.name!="0002 charcoal square portico steel"||!m.texture.empty()||m.reflectivity!=.04F||m.roughness!=.76F||m.emission!=0.F||m.base_color[3]!=1.F||m.alpha_mode!=AssetAlphaMode::Opaque)return;
 unsigned required=0;
 for(const auto&b:bindings)if(b.distant==distant){++required;unsigned count=0;for(const auto&o:d.objects)if(o.id==b.id){if(!exact(o,b))return;++count;}if(count!=1)return;}
 if(required==0)return;
 auto coating=m;coating.name=restrained?"P9 0002 restrained portico dielectric coating":"P9 0002 slightly stronger portico dielectric coating";coating.roughness=roughness;coating.reflectivity=reflectivity;
 d.materials.push_back(coating);
 for(auto&a:d.appearances){const auto old=a.overrides;for(auto v:old)if(v.slot==13U){v.slot=19U;v.material.name=coating.name;v.material.roughness=roughness;v.material.reflectivity=reflectivity;a.overrides.push_back(v);}}
 for(auto&o:d.objects)if(binding(o,distant))o.face_materials.fill(19U);
}
inline void apply_restrained(AssetDocument&d,bool distant){apply(d,distant,.64F,.04F);}
inline void apply_stronger(AssetDocument&d,bool distant){apply(d,distant,.56F,.14F);}
}
