// A2 candidate: frozen baseline successor, target 0036 only.
#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0036 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.materials.size()<13)return;
    document.materials[0].texture.clear();document.materials[0].base_color={.90F,.88F,.80F,1.F};
    document.materials[0].roughness=.92F;
    // Broad standing seams below replace the densely repeated factory-roof
    // photograph; a single grey sheet must not show cross-direction stripes.
    document.materials[1].texture.clear();document.materials[1].base_color={.25F,.29F,.33F,1.F};
    document.materials[1].roughness=.81F;document.materials[1].reflectivity=.055F;
    document.materials[2].texture.clear();document.materials[2].base_color={.49F,.33F,.20F,1.F};
    document.materials[3].texture.clear();document.materials[3].base_color={.29F,.23F,.18F,1.F};
    document.materials[4].base_color={.35F,.40F,.41F,1.F};document.materials[4].roughness=.35F;
    document.materials[6].texture.clear();document.materials[6].base_color={.73F,.74F,.70F,1.F};
    const auto foundation=static_cast<std::uint16_t>(document.materials.size());
    auto m=document.materials[6];m.name="0036 grey concrete foundation";m.base_color={.37F,.40F,.40F,1.F};document.materials.push_back(m);
    // The reference has no tall red tree in front of the louver. These nine
    // explicitly decorative objects are not lights/entry/operation markers.
    std::erase_if(document.objects,[](const auto& o){return o.name.starts_with("Maple tree ") || o.name.starts_with("Maple branch ");});
    for(auto& o:document.objects) {
        const auto& n=o.name;
        if(n=="Foundation")o.face_materials.fill(foundation);
        if(n.starts_with("Left upper window") || n.starts_with("Right upper window")) {
            // The baseline helper authored these as front-facing panes at a
            // side-wall coordinate. Rotate the complete frame into the hole.
            const bool left=n.starts_with("Left");
            const float dx=o.position[0]-(left?-4.39F:4.39F), dz=o.position[2]+2.3F;
            o.position[0]=(left?-4.4F:4.4F)+(left?-dz:dz);
            o.position[2]=-2.3F+dx;std::swap(o.dimensions[0],o.dimensions[2]);
        }
        if(n=="Upper architectural timber slats")o.dimensions[0]=.045F;
    }
    std::uint32_t next=1;for(const auto& o:document.objects)next=std::max(next,o.id+1);
    const auto box=[&](const char* name,std::array<float,3> p,std::array<float,3> size,std::uint16_t slot)->AssetObject& {
        AssetObject o;o.id=next++;o.name=name;o.position=p;o.dimensions=size;o.face_materials.fill(slot);document.objects.push_back(o);return document.objects.back();
    };
    // Missing ground-side glazing: same real 1.6 x 1.1 opening, no resizing.
    box("0036 left ground window glass",{-4.41F,1.85F,-2.3F},{.025F,1.06F,1.56F},4);
    if(!distant) {
        box("0036 left ground window curtain",{-4.32F,1.85F,-2.3F},{.025F,1.02F,1.50F},5);
        auto& jamb=box("0036 left ground window jambs",{-4.45F,1.85F,-3.10F},{.10F,1.16F,.05F},3);
        jamb.array_count[2]=2;jamb.array_spacing[2]=1.6F;
        auto& rail=box("0036 left ground window rails",{-4.45F,1.30F,-2.3F},{.10F,.05F,1.65F},3);
        rail.array_count[1]=2;rail.array_spacing[1]=1.1F;
        box("0036 left ground window meeting stile",{-4.46F,1.85F,-2.3F},{.06F,1.1F,.035F},3);
        auto& seams=box("0036 main roof standing seams",{-4.5F,6.11F,-2.3F},{.023F,.035F,6.56F},1);
        seams.array_count[0]=24;seams.array_spacing[0]=9.F/23.F;
        auto& eave=box("0036 lower eave standing seams",{-4.55F,3.37F,1.55F},{.023F,.025F,1.71F},1);
        eave.array_count[0]=16;eave.array_spacing[0]=5.8F/15.F;
    }
}
}
