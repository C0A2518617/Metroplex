#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0073 {
inline void apply(AssetDocument& d,bool distant) {
    if(d.materials.size()<30) return;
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
    // Original OBJ lettering slot7 becomes ink; equipment keeps its existing ivory via append-only clone.
    AssetMaterialSlot equipment=d.materials[7];equipment.name="Reference Yoimachi retained equipment enamel";
    auto eq=static_cast<std::uint16_t>(d.materials.size());d.materials.push_back(equipment);
    color(0,{.78F,.76F,.68F,1});
    color(1,{.28F,.27F,.25F,1});
    color(7,{.085F,.075F,.060F,1});
    color(11,{.90F,.86F,.73F,1});
    color(15,{.12F,.10F,.08F,1});
    color(16,{.90F,.86F,.73F,1});
    color(23,{.48F,.50F,.48F,1});
    for(auto& a:d.objects) {
        for(auto& f:a.face_materials) if(f==7) f=eq;
        if(a.position[1]<3.50F) for(auto& f:a.face_materials) if(f==0) f=23;
        if(a.name.find("protected face")!=std::string::npos && (a.face_materials[0]==15 || a.face_materials[0]==16)) a.face_materials.fill(16);
        if(a.name.find("karaoke rooftop sign")!=std::string::npos) a.face_materials.fill(4);
    }
    if(distant) return;
    // Repeated shallow iron balcony at the central room; all doorway circulation remains below.
    box("Detail Yoimachi balcony bearing slabs",{0,4.55F,4.84F},{3.F,.12F,.64F},4,{1,4,1},{0,3.15F,0});
    box("Detail Yoimachi balcony upper rails",{0,5.50F,5.16F},{3.F,.045F,.045F},4,{1,4,1},{0,3.15F,0});
    box("Detail Yoimachi balcony balusters",{-1.4F,5.03F,5.16F},{.032F,.90F,.032F},4,{15,4,1},{.20F,3.15F,0});

}
}
