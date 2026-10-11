#pragma once
#include "engine/assets/grocery_market_lettering_data.h"
#include "engine/assets/asset_builder.h"
#include "engine/graphics/asset_preview.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>
#include <vector>
namespace metroplex::assets::grocery_market_lettering {
using P=std::array<float,3>;
using C=std::array<float,4>;
inline constexpr std::array<std::string_view,6> texture_names{"sign_price_komatsuna","sign_price_ninjin","sign_price_cabbage","sign_price_tomato","sign_price_mikan","sign_price_potato"};
inline constexpr std::array<std::u32string_view,6> product_names{U"小松菜",U"にんじん",U"キャベツ",U"トマト",U"みかん",U"じゃがいも"};
inline constexpr std::array<std::u32string_view,6> price_names{U"120円",U"180円",U"250円",U"198円",U"298円",U"199円"};
inline constexpr std::u32string_view banner_title=U"旬の野菜",shop_name=U"青葉青果";
inline bool owns(const AssetDocument& d){return d.id==make_test_asset_uuid(0x47524F5741424C45ULL+8)&&d.provenance.starts_with("Metroplex grocery market finish v6;");}
inline unsigned role(std::string_view name){return name.find("[retail:open]")!=std::string_view::npos?1U:name.find("[retail:trading]")!=std::string_view::npos?2U:0U;}
inline void prepare_document(AssetDocument& d){
 if(!owns(d))return;
 for(auto& o:d.objects){
  if(!o.name.starts_with("Grocery Japanese matched produce price"))continue;
  const auto original=o.face_materials[0];
  if(original>=d.materials.size())continue;
  for(unsigned cell=0;cell<texture_names.size();++cell)if(d.materials[original].texture==texture_names[cell]){
   auto paper=d.materials[original];paper.name="Grocery market plain price paper "+std::to_string(cell);paper.texture.clear();paper.reflectivity=.015F;paper.roughness=.88F;paper.emission=0;
   // White and yellow paper remain their original authored protected colours.
   o.face_materials[0]=static_cast<std::uint16_t>(d.materials.size());d.materials.push_back(std::move(paper));break;
  }
 }
 // Remove the unrelated copied images and stripe; the supported cloth stays.
 std::erase_if(d.objects,[](const auto& o){return o.name.starts_with("Grocery merchandising banner fresh greens badge")||o.name.starts_with("Grocery merchandising banner shop badge")||o.name.starts_with("Grocery merchandising banner lower green accent");});
}
struct Label {
 std::u32string_view text;
 P origin{},rotation{}; // Paper-local label centre, then object's transform.
 P object_position{};
 float width=0,height=0;
 unsigned operational_role=0,source_object_id=0;
 C ink{};
};
inline std::vector<Label> labels(const AssetDocument& d){
 std::vector<Label> out;if(!owns(d))return out;
 for(const auto& o:d.objects){
  if(o.name.starts_with("Grocery Japanese matched produce price")){
   const auto& name=d.materials[o.face_materials[0]].name;
   for(unsigned cell=0;cell<product_names.size();++cell)if(name=="Grocery market plain price paper "+std::to_string(cell)){
    const auto add=[&](std::u32string_view text,float cy,float w,float h,C ink){out.push_back({text,{0,cy,o.dimensions[2]*.5F+.001F},o.rotation_degrees,o.position,w,h,role(o.name),o.id,ink});};
    add(product_names[cell],o.dimensions[1]*.285F,o.dimensions[0]*.87F,o.dimensions[1]*.245F,{.14F,.20F,.13F,1});
    add(price_names[cell],-o.dimensions[1]*.15F,o.dimensions[0]*.90F,o.dimensions[1]*.48F,{.68F,.055F,.035F,1});
    break;
   }
  }
  if(o.name.starts_with("Grocery merchandising connected banner cloth")){
   for(unsigned i=0;i<banner_title.size();++i)out.push_back({banner_title.substr(i,1),{0,.36F-float(i)*.24F,o.dimensions[2]*.5F+.001F},o.rotation_degrees,o.position,.215F,.195F,role(o.name),o.id,{.12F,.29F,.13F,1}});
   out.push_back({shop_name,{0,-.535F,o.dimensions[2]*.5F+.001F},o.rotation_degrees,o.position,.265F,.051F,role(o.name),o.id,{.20F,.29F,.15F,1}});
  }
 }
 return out;
}
inline const Glyph* glyph(char32_t c){auto i=std::find_if(glyphs.begin(),glyphs.end(),[&](const auto&g){return g.codepoint==c;});return i==glyphs.end()?nullptr:&*i;}
inline std::size_t quad_count(const Label& label){std::size_t count=0;for(auto c:label.text)if(auto g=glyph(c))count+=g->count;return count;}
inline P rotate(P p,P degrees){
 constexpr float rad=.01745329251994329577F;
 for(unsigned axis=0;axis<3;++axis){const float c=std::cos(degrees[axis]*rad),s=std::sin(degrees[axis]*rad);const unsigned a=(axis+1)%3,b=(axis+2)%3;const float first=p[a]*c-p[b]*s;p[b]=p[a]*s+p[b]*c;p[a]=first;}return p;
}
inline P native_point(const Label& label,float right,float up){
 // Front +Z reads towards native -X, matching the runtime frontage basis.
 P p=rotate({label.origin[0]-right,label.origin[1]+up,label.origin[2]},label.rotation);
 for(unsigned a=0;a<3;++a) p[a]+=label.object_position[a];
 return p;
}
inline std::uint32_t profile(P p,unsigned operational_role){
 const auto q=[](float x,float offset,float range,float maximum){return static_cast<std::uint32_t>(std::lround(std::clamp((x+offset)/range,0.F,1.F)*maximum));};
 return 0x10000000U|(operational_role<<23U)|q(p[0],8,16,255)|(q(p[1],0,8,127)<<8U)|(q(p[2],8,16,255)<<15U);
}
inline bool append(const AssetDocument& d,graphics::RoadRenderMesh& mesh,
 const graphics::AssetPreviewLimits& limits,std::string* error=nullptr){
 if(!owns(d)||limits.facade_detail_only)return true;
 const bool structural=!mesh.structural_values.empty();
 const auto layout=labels(d);std::size_t total=0;for(const auto& label:layout)total+=quad_count(label);
 if(mesh.vertices.size()+total*4>limits.max_vertices||mesh.indices.size()+total*6>limits.max_indices){if(error)*error="grocery lettering exceeds production mesh limits";return false;}
 for(const auto& label:layout){
  float advance=0,minx=1e6F,miny=1e6F,maxx=-1e6F,maxy=-1e6F;
  for(auto c:label.text)if(auto g=glyph(c)){for(unsigned i=0;i<g->count;++i){const auto r=glyph_runs[g->first+i];minx=std::min(minx,advance+float(r.x));maxx=std::max(maxx,advance+float(r.x+r.width));miny=std::min(miny,float(r.y));maxy=std::max(maxy,float(r.y+r.height));}advance+=g->advance;}
  if(maxx<=minx||maxy<=miny)continue;
  const float scale=std::min(label.width/(maxx-minx),label.height/(maxy-miny)),cx=(minx+maxx)*.5F,cy=(miny+maxy)*.5F;
  advance=0;
  for(auto c:label.text)if(auto g=glyph(c)){
   for(unsigned i=0;i<g->count;++i){const auto r=glyph_runs[g->first+i];const float x=(advance+float(r.x)-cx)*scale,y=(float(r.y)-cy)*scale,w=float(r.width)*scale,h=float(r.height)*scale;
    const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
    for(const auto& uv:std::array<std::array<float,2>,4>{{{x,y},{x+w,y},{x+w,y+h},{x,y+h}}}){
     const auto local=native_point(label,uv[0],uv[1]);auto world=rotate(local,{0,-d.transform.orientation_degrees,0});for(auto& v:world)v*=d.transform.size;world[1]+=d.transform.ground_offset;
     mesh.vertices.push_back({{world[0],world[1],world[2]},{label.ink[0],label.ink[1],label.ink[2],1},{0,0},profile(local,label.operational_role),0x80000000U|(210U<<8U),graphics::architectural_lighting_material_marker|(128U<<8U)});
    }
    mesh.indices.insert(mesh.indices.end(),{base,base+2,base+1,base,base+3,base+2});
   }
   advance+=g->advance;
  }
 }
 if(structural)mesh.structural_values.resize(mesh.vertices.size(),0U);
 return true;
}
} // namespace metroplex::assets::grocery_market_lettering
