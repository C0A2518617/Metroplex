#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <array>
#include <optional>
#include <stdexcept>
#include <string_view>

namespace metroplex::assets::grocery_hybrid {
inline constexpr std::string_view produce_texture="grocery_produce_atlas_v01";
inline constexpr std::string_view interior_texture="grocery_interior_daynight_v01";
inline constexpr unsigned produce_encoded_texture=144U,interior_encoded_texture=145U;
inline constexpr float cell_inset=.03F;
inline constexpr std::array<std::string_view,6> produce_names{
 "Grocery photographic produce: komatsuna","Grocery photographic produce: carrot",
 "Grocery photographic produce: cabbage","Grocery photographic produce: tomato",
 "Grocery photographic produce: mikan","Grocery photographic produce: potato"};
inline std::optional<unsigned> produce_cell(const AssetMaterialSlot& m) noexcept {
 if(m.texture!=produce_texture||m.alpha_mode!=AssetAlphaMode::Opaque||m.base_color[3]<.999F)return {};
 auto i=std::find(produce_names.begin(),produce_names.end(),m.name);
 return i==produce_names.end()?std::optional<unsigned>{}:unsigned(i-produce_names.begin());
}
inline std::optional<unsigned> interior_column(const AssetMaterialSlot& m) noexcept {
 if(m.texture!=interior_texture||m.alpha_mode!=AssetAlphaMode::Opaque||m.base_color[3]<.999F)return {};
 if(m.name=="Grocery photographic interior: left")return 0U;
 if(m.name=="Grocery photographic interior: right")return 1U;
 return {};
}
inline bool photographic(const AssetMaterialSlot& m) noexcept {return produce_cell(m).has_value()||interior_column(m).has_value();}
inline std::array<float,2> produce_uv(unsigned cell,float u,float v) noexcept {
 return {(float(cell%3U)+cell_inset+std::clamp(u,0.F,1.F)*(1-2*cell_inset))/3.F,
         (float(cell/3U)+cell_inset+std::clamp(v,0.F,1.F)*(1-2*cell_inset))/2.F};
}
inline AssetMaterialSlot produce_material(std::size_t cell){
 if(cell>=produce_names.size())throw std::out_of_range("grocery produce atlas cell");
 return {std::string(produce_names[cell]),std::string(produce_texture),.025F,.84F,0,{1,1,1,1},1};
}
inline AssetMaterialSlot interior_material(bool right=false){
 return {right?"Grocery photographic interior: right":"Grocery photographic interior: left",
  std::string(interior_texture),.025F,.86F,.38F,{1,1,1,1},1};
}
}
