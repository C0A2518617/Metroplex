#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0032 {
inline void apply_worker_v1(AssetDocument& d,bool distant) {
    if(d.materials.size()<22) return;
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
    // Existing offwhite tile remains on tower structure; append brown tile only for reference spandrels.
    AssetMaterialSlot tile=d.materials[0];tile.name="Reference Galleria brown ceramic spandrel";
    tile.base_color={.57F,.49F,.43F,1};tile.texture_scale_m=1.20F;
    const auto brown=static_cast<std::uint16_t>(d.materials.size());d.materials.push_back(tile);
    AssetMaterialSlot sign=d.materials[11];sign.name+=" / Reference Galleria upper blue identity";
    sign.base_color={.13F,.32F,.44F,1};const auto blue=static_cast<std::uint16_t>(d.materials.size());d.materials.push_back(sign);
    color(1,{.43F,.46F,.45F,1});
    for(auto& a:d.objects) {
        if(a.name=="Ground deep stone fascia" || (a.name.find("Galleria podium")!=std::string::npos && a.name.find("belt")==std::string::npos && a.position[2]>7.7F))
            for(auto& f:a.face_materials) if(f==0) f=brown;
        if(a.name=="Galleria restaurant directory [hours:extended] face [retail:sign]") a.face_materials.fill(blue);
    }
    if(distant) return;
    // Two shallow face arrays over the existing bearing band, clear of window openings.
    for(float x:{-6.75F,6.75F})
        box("Galleria brown window spandrel",{x,14.45F,5.158F},{3.80F,.88F,.016F},brown,{1,11,1},{0,3.5F,0});

}
}

// Integrator correction: extended repeating tiles use the renderer's explicit
// material family. Preserve original material slots/names and appearance IDs;
// remap the changed facade into new correctly classified slots, not a limit change.
namespace metroplex::assets::reference_batch::target_0032 {
inline void apply(AssetDocument& d,bool distant) {
 const auto base_materials=d.materials;const auto base_appearances=d.appearances;
 apply_worker_v1(d,distant);
 for(std::size_t k=base_materials.size();k<d.materials.size();++k)
  if(d.materials[k].texture=="commercial_square_tile_offwhite_v01" && !d.materials[k].name.starts_with("Commercial repeating texture: "))
   d.materials[k].name="Commercial repeating texture: "+d.materials[k].name;
}
}
