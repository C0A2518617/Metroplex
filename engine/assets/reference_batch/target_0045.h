#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0045 {
inline void apply(AssetDocument& d,bool distant) {
    if(d.materials.size()<39) return;
    [[maybe_unused]] auto color=[&](unsigned s,std::array<float,4> c) {
        const auto old=d.materials[s].base_color;d.materials[s].base_color=c;
        for(auto& a:d.appearances) for(auto& v:a.overrides) if(v.slot==s) {
            for(unsigned i=0;i<3;++i) v.material.base_color[i]=old[i]>.00001F?std::clamp(v.material.base_color[i]*c[i]/old[i],0.F,1.F):c[i];
            v.material.base_color[3]=c[3];
        }
    };
    [[maybe_unused]] auto texture=[&](unsigned s,const char* name,float scale) {
        d.materials[s].texture=name;d.materials[s].texture_scale_m=scale;
        for(auto& a:d.appearances) for(auto& v:a.overrides) if(v.slot==s) {v.material.texture=name;v.material.texture_scale_m=scale;}
    };
    std::uint32_t next=1;for(const auto& a:d.objects) next=std::max(next,a.id+1);
    [[maybe_unused]] auto box=[&](const char* n,std::array<float,3> p,std::array<float,3> s,std::uint16_t mat,std::array<std::uint32_t,3> count=std::array<std::uint32_t,3>{1,1,1},std::array<float,3> pitch=std::array<float,3>{0,0,0})->AssetObject& {
        AssetObject a;a.id=next++;a.name=n;a.position=p;a.dimensions=s;a.face_materials.fill(mat);a.array_count=count;a.array_spacing=pitch;d.objects.push_back(a);return d.objects.back();
    };
    // Correct facade separation: small gray ceramic front, dark brown side masonry.
    color(0,{.72F,.74F,.71F,1});texture(0,"wall_small_tile_japan_02",1.20F);
    color(1,{.26F,.34F,.29F,1});
    color(3,{.72F,.71F,.67F,1});
    color(30,{.48F,.62F,.64F,1});texture(30,"",1.F);
    for(unsigned i=23;i<=29;++i) color(i,{.42F,.34F,.29F,1});
    AssetMaterialSlot side=d.materials[0];side.name="Reference Gojo brown side masonry";
    side.texture="wall_brick_narrow_warm_03";side.texture_scale_m=2.F;side.base_color={.48F,.39F,.33F,1};
    auto sm=static_cast<std::uint16_t>(d.materials.size());d.materials.push_back(side);
    AssetMaterialSlot iron=d.materials[4];iron.name="Reference Gojo roof fence iron";iron.texture.clear();iron.base_color={.30F,.34F,.33F,1};
    auto im=static_cast<std::uint16_t>(d.materials.size());d.materials.push_back(iron);
    for(auto& a:d.objects) {
        if(a.name=="Ekimae brick bearing volume" || a.name=="Ekimae sealed brick mass") {a.face_materials[2]=sm;a.face_materials[3]=sm;}
        if((a.position[0]>3.8F || a.position[0]<-3.8F) && a.position[1]>3.5F)
            for(auto& f:a.face_materials) if(f==0) f=sm;
        if(a.name=="Ekimae green copper parapet") {
            a.position[1]=26.72F;a.dimensions[1]=.24F;a.face_materials.fill(3);
        }
        if(a.name=="Ekimae rooftop brick stair headhouse") a.face_materials.fill(3);
    }
    if(distant) return;
    for(float z:{-4.36F,5.F}) {
        box("Detail Gojo rooftop safety toprail",{0,27.62F,z},{8.10F,.045F,.045F},im);
        box("Detail Gojo rooftop safety balusters",{-3.9F,27.20F,z},{.035F,.82F,.035F},im,{27,1,1},{.30F,0,0});
    }
    for(float x:{-4.F,4.F}) {
        box("Detail Gojo rooftop return toprail",{x,27.62F,.32F},{.045F,.045F,9.20F},im);
        box("Detail Gojo rooftop return balusters",{x,27.20F,-4.18F},{.035F,.82F,.035F},im,{1,1,31},{0,0,.30F});
    }

}
}
