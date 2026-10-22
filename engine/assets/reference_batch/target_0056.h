#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0056 {
inline void apply(AssetDocument& d,bool distant) {
    if(d.materials.size()<28) return;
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
    // Roof sample is real gray kawara, not standing-seam sheet metal.
    color(1,{.94F,.96F,1.F,1});texture(1,"roof_kawara_weathered_japan_02",1.65F);
    color(0,{.91F,.86F,.75F,1});
    color(3,{.53F,.36F,.22F,1});
    color(16,{.94F,.82F,.65F,1});
    color(17,{.94F,.78F,.54F,1});
    // The reference shows milled vertical timber rather than a coarse worn deck.
    // Existing aperture-clipped dado and window posts retain all geometry and colour.
    texture(16,"japan_house_refine_door_oak_v01",1.5F);
    AssetMaterialSlot cap=d.materials[1];cap.name="Reference Mugi rounded ridge ceramic";cap.texture.clear();cap.base_color={.40F,.43F,.46F,1};
    auto cm=static_cast<std::uint16_t>(d.materials.size());d.materials.push_back(cap);
    for(auto& a:d.objects) {
        if(a.name=="Bakery pitched standing seam roof") {
            // Rz(z) box equals Ry(90)*Rx(-z) after X/Z exchange; turns UV only.
            auto z=a.rotation_degrees[2];std::swap(a.dimensions[0],a.dimensions[2]);
            a.rotation_degrees={-z,90.F,0};
        }
        if(a.name=="Bakery ridge cap") {
            a.kind=AssetObjectKind::Cylinder;a.rotation_degrees={90.F,0,0};
            a.dimensions={.20F,6.65F,.20F};a.segments=8;a.face_materials.fill(cm);
        }
        if(a.name=="Bakery cloth window awning" || a.name=="Bakery entrance flat canopy") {
            a.face_materials.fill(1);a.rotation_degrees[0]=-10.F;
        }
    }
    if(distant) return;
    // Board joints on the existing low dado only; keep windows/entry open.
    for(float x:{-2.735F,2.735F})
        box("Detail Mugi vertical dado board joints",{x,.665F,-3.27F},{.012F,1.02F,.012F},3,{1,1,26},{0,0,.24F});

}
}
