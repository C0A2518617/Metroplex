#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0002_pass08 {
struct Binding {bool distant;std::uint32_t id;const char* name;unsigned group;std::array<float,3> position,dimensions;};
inline constexpr Binding bindings[]={
{false,16U,"Roof crown cornice left",0U,{-5.61999989F,6.5999999F,-2.3499999F},{0.200000003F,0.200000003F,4.9000001F}},
{false,17U,"Roof crown cornice right",0U,{5.61999989F,6.5999999F,-2.3499999F},{0.200000003F,0.200000003F,4.9000001F}},
{false,18U,"Roof crown cornice rear",0U,{0.F,6.5999999F,-4.82000017F},{11.3999996F,0.200000003F,0.200000003F}},
{false,93U,"Loggia facade engaged pilaster",0U,{-4.80000019F,3.5999999F,0.0500000007F},{0.460000008F,6.F,0.100000001F}},
{false,100U,"Loggia facade engaged pilaster",0U,{4.80000019F,3.5999999F,0.0500000007F},{0.460000008F,6.F,0.100000001F}},
{false,105U,"Main building front corner pier",0U,{-5.51999998F,3.5999999F,0.0199999996F},{0.25999999F,6.0999999F,0.239999995F}},
{false,107U,"Main building rear corner pier",0U,{-5.51999998F,3.5999999F,-4.71999979F},{0.25999999F,6.0999999F,0.239999995F}},
{false,109U,"Main building front corner pier",0U,{5.51999998F,3.5999999F,0.0199999996F},{0.25999999F,6.0999999F,0.239999995F}},
{false,111U,"Main building rear corner pier",0U,{5.51999998F,3.5999999F,-4.71999979F},{0.25999999F,6.0999999F,0.239999995F}},
{false,296U,"Colonnade entablature beam",0U,{0.F,6.55999994F,2.25F},{10.6000004F,0.200000003F,0.550000012F}},
{false,337U,"Roof rear parapet coping",0U,{0.F,7.01999998F,-4.69999981F},{11.0799999F,0.0599999987F,0.280000001F}},
{false,339U,"Roof left parapet coping",0U,{-5.5F,7.01999998F,-2.3499999F},{0.280000001F,0.0599999987F,4.78000021F}},
{false,341U,"Roof right parapet coping",0U,{5.5F,7.01999998F,-2.3499999F},{0.280000001F,0.0599999987F,4.78000021F}},
{true,84U,"Main building front corner pier",0U,{-5.51999998F,3.5999999F,0.0199999996F},{0.25999999F,6.0999999F,0.239999995F}},
{true,86U,"Main building rear corner pier",0U,{-5.51999998F,3.5999999F,-4.71999979F},{0.25999999F,6.0999999F,0.239999995F}},
{true,88U,"Main building front corner pier",0U,{5.51999998F,3.5999999F,0.0199999996F},{0.25999999F,6.0999999F,0.239999995F}},
{true,90U,"Main building rear corner pier",0U,{5.51999998F,3.5999999F,-4.71999979F},{0.25999999F,6.0999999F,0.239999995F}},
{true,131U,"Colonnade entablature beam",0U,{0.F,6.55999994F,2.25F},{10.6000004F,0.200000003F,0.550000012F}}
};
inline constexpr std::array<std::uint16_t,1> source_slots={14U};
inline const Binding* binding(const AssetObject& o,bool distant){for(const auto& b:bindings)if(b.distant==distant&&b.id==o.id)return &b;return nullptr;}
inline AssetMaterialSlot fine(AssetMaterialSlot m,unsigned group){m.name="pass08 0002 exterior fine oak "+std::to_string(group);m.texture="japan_house_refine_door_oak_v01";m.texture_scale_m=1.F;return m;}
inline void apply(AssetDocument& d,bool distant){
 if(d.id.words!=std::array<std::uint32_t,4>{0x41424c47U,0x47524f57U,0xb437ae4fU,0x820e0504U}||d.name!="Colonnade Wave Villa"||d.materials.size()!=(distant?17U:17U))return;
 for(unsigned g=0;g<source_slots.size();++g){const auto& m=d.materials[source_slots[g]];if(m.name!=std::array<const char*,1>{"0002 warm exposed timber trim"}[g]||m.texture!=std::array<const char*,1>{""}[g]||m.emission!=0.F)return;}
 // Validate the exact frozen bindings before appending any clone.
 unsigned count=0,required=0;for(const auto& b:bindings)if(b.distant==distant){++required;if(std::count_if(d.objects.begin(),d.objects.end(),[&](const auto& o){return o.id==b.id;})!=1)return;}
 for(const auto& o:d.objects)if(const auto* b=binding(o,distant)){
   if(o.name!=b->name||o.position!=b->position||o.dimensions!=b->dimensions)return;
   for(auto s:o.face_materials)if(s!=source_slots[b->group])return;
   ++count;
 }
 if(count!=required)return;
 const auto base=static_cast<std::uint16_t>(d.materials.size());
 for(unsigned g=0;g<source_slots.size();++g)d.materials.push_back(fine(d.materials[source_slots[g]],g));
 for(auto& a:d.appearances){const auto old=a.overrides;for(unsigned g=0;g<source_slots.size();++g)for(const auto& v:old)if(v.slot==source_slots[g]){auto copy=v;copy.slot=static_cast<std::uint16_t>(base+g);copy.material=fine(copy.material,g);a.overrides.push_back(copy);}}
 for(auto& o:d.objects)if(const auto* b=binding(o,distant))o.face_materials.fill(static_cast<std::uint16_t>(base+b->group));
}
}
