#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0082 {
inline void apply(AssetDocument& d,bool distant) {
    if(d.materials.size()<31) return;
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
    // Reference palette: mineral plaster/wood rather than turquoise tile.
    color(0,{.91F,.87F,.75F,1});
    color(1,{.87F,.83F,.72F,1});
    color(14,{.87F,.83F,.72F,1});
    color(2,{.94F,.98F,.87F,1});texture(2,"roof_kawara_weathered_japan_02",1.80F);
    color(3,{.30F,.25F,.19F,1});
    color(4,{.40F,.31F,.22F,1});
    color(6,{.43F,.30F,.19F,1});
    color(8,{.57F,.48F,.35F,1});
    color(12,{.79F,.76F,.65F,1});
    color(13,{.38F,.32F,.26F,1});
    color(15,{.40F,.29F,.23F,1});
    color(26,{.30F,.26F,.21F,1});
    AssetMaterialSlot timber=d.materials[20];timber.name="Reference shutter house horizontal timber side";
    timber.base_color={.89F,.76F,.57F,1};timber.texture_scale_m=2.F;
    auto tm=static_cast<std::uint16_t>(d.materials.size());d.materials.push_back(timber);
    AssetMaterialSlot cap=d.materials[2];cap.name="Reference shutter house rounded ridge ceramic";cap.texture.clear();cap.base_color={.46F,.49F,.40F,1};
    auto cm=static_cast<std::uint16_t>(d.materials.size());d.materials.push_back(cap);
    for(auto& a:d.objects) {
        if(a.name=="Site side aperture wall" && a.position[1]>3.2F && a.position[1]<6.1F)
            for(auto& f:a.face_materials) if(f==1) f=tm;
        if(a.name.find("Domestic teal")!=std::string::npos && (a.position[0]<-3.5F || a.position[0]>3.5F)) a.face_materials.fill(tm);
        // Existing hipped roof courses already slope in local Z, tile V down slope.
        if(a.name=="Site dark hip seam cap") {
            a.kind=AssetObjectKind::Cylinder;a.dimensions[0]=.18F;a.dimensions[2]=.18F;a.segments=8;a.face_materials.fill(cm);
        }
        if(a.name=="Site dark hip ridge cap") {
            a.kind=AssetObjectKind::Cylinder;a.dimensions={.20F,2.42F,.20F};a.rotation_degrees={0,0,90.F};a.segments=8;a.face_materials.fill(cm);
        }
    }
    (void)distant; // Material and existing silhouette changes apply coherently to either frozen input.

}
}
