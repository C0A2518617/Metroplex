#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0009_pass08 {
struct Binding {bool distant;std::uint32_t id;const char* name;unsigned group;std::array<float,3> position,dimensions;};
inline constexpr Binding bindings[]={
{false,10U,"Cafe rear green dado left",0U,{-0.779999971F,0.550000012F,-3.11999989F},{3.03999996F,0.949999988F,0.0179999992F}},
{false,11U,"Cafe rear green dado right",0U,{2.08999991F,0.550000012F,-3.11999989F},{0.419999987F,0.949999988F,0.0179999992F}},
{false,16U,"Cafe side deep-green dado",0U,{-2.39299989F,0.550000012F,0.F},{0.0179999992F,0.949999988F,6.03999996F}},
{false,29U,"Cafe side deep-green dado",0U,{2.39299989F,0.550000012F,0.F},{0.0179999992F,0.949999988F,6.03999996F}},
{false,38U,"Cafe front mosaic waist wall",1U,{-1.F,0.430000007F,3.01999998F},{2.61999989F,0.660000026F,0.159999996F}},
{false,100U,"Komorebi timber sign housing",2U,{-1.F,2.68000007F,3.13000011F},{2.55999994F,0.639999986F,0.0900000036F}},
{false,233U,"Reference vertical timber dado",1U,{-2.42500019F,0.61500001F,0.F},{6.05999994F,0.00999999978F,0.930000007F}},
{false,234U,"Reference timber dado cap",1U,{-2.48750019F,1.08000004F,0.F},{6.05999994F,0.00999999978F,0.0900000036F}},
{false,235U,"Reference vertical timber dado",1U,{2.42500019F,0.61500001F,0.F},{6.05999994F,0.00999999978F,0.930000007F}},
{false,236U,"Reference timber dado cap",1U,{2.48750019F,1.08000004F,0.F},{6.05999994F,0.00999999978F,0.0900000036F}},
{false,237U,"Reference cafe front glazing timber bars",1U,{-2.19000006F,1.54999995F,3.16149998F},{0.0350000001F,0.00999999978F,1.51999998F}},
{false,238U,"Reference cafe front glazing timber bars",1U,{-1.59000003F,1.54999995F,3.16149998F},{0.0350000001F,0.00999999978F,1.51999998F}},
{false,239U,"Reference cafe front glazing timber bars",1U,{-1.F,1.54999995F,3.16149998F},{0.0350000001F,0.00999999978F,1.51999998F}},
{false,240U,"Reference cafe front glazing timber bars",1U,{-0.409999996F,1.54999995F,3.16149998F},{0.0350000001F,0.00999999978F,1.51999998F}},
{false,241U,"Reference cafe front glazing timber bars",1U,{0.180000007F,1.54999995F,3.16149998F},{0.0350000001F,0.00999999978F,1.51999998F}},
{false,242U,"Reference cafe front glazing centre rail",1U,{-1.F,1.54999995F,3.1624999F},{2.51999998F,0.00999999978F,0.0350000001F}},
{false,243U,"Reference cafe side glazing timber bars",1U,{-2.44749999F,1.75F,-0.400000006F},{0.0350000001F,0.00999999978F,1.35000002F}},
{false,244U,"Reference cafe side glazing timber bars",1U,{-2.44749999F,1.75F,0.300000012F},{0.0350000001F,0.00999999978F,1.35000002F}},
{false,245U,"Reference cafe side glazing timber bars",1U,{-2.44749999F,1.75F,1.F},{0.0350000001F,0.00999999978F,1.35000002F}},
{false,246U,"Reference cafe side glazing centre rail",1U,{-2.44749999F,1.75F,0.465000004F},{2.04999995F,0.00999999978F,0.0350000001F}},
{true,8U,"Cafe Far Komorebi timber sign housing",2U,{-1.F,2.68000007F,3.13000011F},{2.55999994F,0.639999986F,0.0900000036F}},
{true,14U,"Cafe Far side dado",0U,{-2.39599991F,0.550000012F,0.F},{6.03999996F,0.00999999978F,0.949999988F}},
{true,16U,"Cafe Far side dado",0U,{2.39599991F,0.550000012F,0.F},{6.03999996F,0.00999999978F,0.949999988F}},
{true,17U,"Cafe Far rear dado",0U,{0.F,0.550000012F,-3.08599997F},{4.5999999F,0.00999999978F,0.949999988F}}
};
inline constexpr std::array<std::uint16_t,3> source_slots={6U,25U,26U};
inline const Binding* binding(const AssetObject& o,bool distant){for(const auto& b:bindings)if(b.distant==distant&&b.id==o.id)return &b;return nullptr;}
inline AssetMaterialSlot fine(AssetMaterialSlot m,unsigned group){m.name="pass08 0009 exterior fine oak "+std::to_string(group);m.texture="japan_house_refine_door_oak_v01";m.texture_scale_m=1.F;return m;}
inline void apply(AssetDocument& d,bool distant){
 if(d.id.words!=std::array<std::uint32_t,4>{0x41424c4eU,0x47524f57U,0x07bc025eU,0x820e0504U}||d.name!="Neighborhood Cafe"||d.materials.size()!=(distant?37U:36U))return;
 for(unsigned g=0;g<source_slots.size();++g){const auto& m=d.materials[source_slots[g]];if(m.name!=std::array<const char*,3>{"Deep green painted dado","Reference aged timber joinery","Reference sign natural timber"}[g]||m.texture!=std::array<const char*,3>{"wooddeck_used","wooddeck_used","wooddeck_used"}[g]||m.emission!=0.F)return;}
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
