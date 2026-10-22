#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0004 {
inline void apply(AssetDocument& d,bool distant) {
    // Frozen revision 3 only. Preserve runtime metadata, marker names and palette slots.
    if(d.materials.size()<19) return;
    d.materials[2].base_color={.55F,.57F,.58F,1};
    d.materials[2].reflectivity=.05F;d.materials[2].roughness=.82F;
    d.materials[3].texture.clear();d.materials[3].base_color={.43F,.30F,.20F,1};
    d.materials[3].reflectivity=.03F;d.materials[3].roughness=.80F;
    d.materials[4].base_color={.48F,.33F,.21F,1};
    d.materials[4].reflectivity=.04F;d.materials[4].roughness=.76F;
    d.materials[5].base_color={.69F,.68F,.61F,1};d.materials[5].roughness=.8F;
    d.materials[6].texture.clear();
    // Three coherent appended roles; inherit any original-role appearance override.
    const auto clone=[&](std::uint16_t from,const char* name) {
        const auto slot=static_cast<std::uint16_t>(d.materials.size());
        auto m=d.materials[from];m.name=name;d.materials.push_back(m);
        for(auto& a:d.appearances) { auto copy=a.overrides;
            for(auto o:copy)if(o.slot==from){o.slot=slot;o.material.name=name;a.overrides.push_back(o);}}
        return slot;
    };
    const auto boards=clone(7,"Yamate first-floor timber cladding");
    const auto guard=clone(7,"Yamate warm timber balcony slats");
    d.materials[guard].texture.clear();d.materials[guard].base_color={.48F,.35F,.24F,1};
    const auto membrane=clone(11,"Yamate pale flat roof membrane");
    d.materials[membrane].texture.clear();d.materials[membrane].base_color={.79F,.78F,.73F,1};
    // The reference has a flat parapeted main roof, not the revision 3 pitched gable.
    std::erase_if(d.objects,[](const AssetObject& o){const auto& n=o.name;
        return n.starts_with("Main roof ") || n.starts_with("Domestic Main roof ") || n.starts_with("Roof onigawara");});
    for(auto& o:d.objects) {
        const auto& n=o.name;
        if(n.starts_with("Main house ground ") && n.ends_with("wall"))o.face_materials.fill(boards);
        if(n=="Balcony white handrail" || n=="Balcony safety rail bar") {
            // Left half is open pale metal; the right half is a dense timber screen.
            o.position[0]=-3.25F;o.dimensions[0]=5.5F;
        }
        if((n=="Balcony vertical post" && o.position[0]>.0F)||n=="Balcony right handrail")o.face_materials.fill(guard);
        if(n.find("Gatehouse roof tile row")!=std::string::npos)o.dimensions[1]=.010F;
    }
    std::uint32_t id=0;for(const auto& o:d.objects)id=std::max(id,o.id);
    const auto box=[&](const char* n,std::array<float,3> p,std::array<float,3> size,std::uint16_t m,
                       std::array<std::uint32_t,3> count=std::array<std::uint32_t,3>{1,1,1},
                       std::array<float,3> spacing=std::array<float,3>{0,0,0}) {
        AssetObject o;o.id=++id;o.name=n;o.position=p;o.dimensions=size;o.face_materials.fill(m);
        o.array_count=count;o.array_spacing=spacing;d.objects.push_back(o);
    };
    box("Yamate flat main roof deck",{-.5F,7.05F,-1.8F},{12.3F,.14F,7.3F},membrane);
    box("Yamate flat roof long parapet",{-.5F,7.26F,-5.18F},{11.95F,.34F,.18F},15,{1,1,2},{0,0,6.76F});
    box("Yamate flat roof side parapet",{-6.39F,7.26F,-1.8F},{.18F,.34F,6.8F},15,{2,1,1},{11.78F,0,0});
    box("Yamate paired roof central beam",{-.5F,7.22F,-2.03F},{10.95F,.26F,.13F},15,{1,1,2},{0,0,.46F});
    box("Yamate timber balcony slats",{2.45F,4.98F,1.79F},{5.05F,.105F,.055F},guard,{1,6,1},{0,.135F,0});
    if(!distant) {
        box("Domestic Yamate front rear eave tiles",{-6.5F,7.15F,-5.39F},{.255F,.045F,.42F},2,{45,1,2},{.27F,0,7.18F});
        box("Domestic Yamate side eave tiles",{-6.54F,7.15F,-5.12F},{.28F,.045F,.255F},2,{2,1,25},{12.08F,0,.27F});
    }
}
}
