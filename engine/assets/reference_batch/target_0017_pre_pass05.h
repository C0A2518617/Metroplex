#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <cmath>
namespace metroplex::assets::reference_batch::target_0017_pre_pass05 {
// Successor receives a fresh frozen near/far Local Warehouse document.
inline void apply(AssetDocument& document,bool distant) {
    if(document.name!="Local Warehouse" || document.materials.size()<18U)return;
    document.materials.reserve(document.materials.size()+2U);
    auto& wall=document.materials[0];
    wall.texture.clear();wall.base_color={.76F,.75F,.67F,1.F};wall.roughness=.85F;
    // Existing named appearance variants keep their identity and coherent ivory finish.
    for(auto& a:document.appearances)for(auto& o:a.overrides)if(o.slot==0U){
        o.material=wall;
        if(a.id=="mineral")o.material.base_color={.73F,.74F,.69F,1.F};
        if(a.id=="warm")o.material.base_color={.79F,.76F,.67F,1.F};
    }
    auto& roof=document.materials[1];roof.base_color={.66F,.68F,.67F,1.F};roof.roughness=.78F;
    document.materials[2].base_color={.73F,.74F,.71F,1.F};
    document.materials[9].base_color={.73F,.75F,.73F,1.F};
    const auto rib=static_cast<std::uint16_t>(document.materials.size());
    auto seam=wall;seam.name="Reference 0017 shallow zinc folds";seam.base_color={.65F,.65F,.59F,1.F};document.materials.push_back(seam);
    const auto roofrib=static_cast<std::uint16_t>(document.materials.size());
    seam=roof;seam.name="Reference 0017 silver roof folds";seam.base_color={.76F,.77F,.74F,1.F};document.materials.push_back(seam);
    std::uint32_t next=1U;for(const auto& o:document.objects)next=std::max(next,o.id+1U);
    std::vector<AssetObject> extra;
    for(auto& o:document.objects){
        if(o.name=="Side site boundary curb"){
            o.position[1]=.81F;o.dimensions[1]=1.46F;
        }
        if(o.name=="Warehouse Japanese company plate"){
            // Reuse existing authored Japanese logistics texture; no fabricated glyphs.
            o.position={-.5F,6.02F,3.52F};o.dimensions={10.2F,.52F,.045F};
        }
        if(distant)continue;
        if(o.name=="Long span metal roof slope"){
            auto fold=o;fold.id=next++;fold.name="Reference 0017 ridge-to-eave roof corrugation";
            fold.position[1]+=.082F;fold.position[2]-=6.43F;
            fold.kind=AssetObjectKind::Plane;fold.dimensions={o.dimensions[0],.01F,.055F};fold.face_materials.fill(roofrib);
            fold.array_count={1U,1U,44U};fold.array_spacing={0.F,0.F,.299F};extra.push_back(fold);
        }
        if(o.name=="Wall aperture pier" || o.name=="Wall aperture band"){
            const auto n=std::min(64U,static_cast<std::uint32_t>(o.dimensions[0]/.28F));
            if(n<1U)continue;
            const float yaw=o.rotation_degrees[1]*.01745329252F;
            const float c=std::cos(yaw),s=std::sin(yaw),spacing=o.dimensions[0]/float(n);
            auto fold=o;fold.id=next++;fold.name="Reference 0017 shallow vertical wall corrugation";fold.kind=AssetObjectKind::Plane;
            const float start=-o.dimensions[0]*.5F+spacing*.5F;
            fold.position[0]+=c*start+s*.102F;fold.position[2]+=-s*start+c*.102F;
            fold.rotation_degrees={90.F,o.rotation_degrees[1],0.F};
            fold.dimensions={.023F,.01F,o.dimensions[1]};fold.face_materials.fill(rib);
            if(std::fabs(c)>.5F){fold.array_count={n,1U,1U};fold.array_spacing={c*spacing,0.F,0.F};}
            else {fold.array_count={1U,1U,n};fold.array_spacing={0.F,0.F,-s*spacing};}
            extra.push_back(fold);
        }
    }
    document.objects.insert(document.objects.end(),extra.begin(),extra.end());
}
}
