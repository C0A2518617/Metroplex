#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <cstdint>
namespace metroplex::assets::reference_batch::target_0003 {
inline void apply(AssetDocument& d,bool distant) {
    // Frozen baseline input only; preserve runtime identity, provenance and markers.
    const auto material=[&](std::size_t i,const char* texture,std::array<float,4> color,float rough,float refl) {
        if(i>=d.materials.size())return;
        auto edit=[&](AssetMaterialSlot& m){m.texture=texture;m.base_color=color;m.roughness=rough;m.reflectivity=refl;};
        edit(d.materials[i]);
        for(auto& a:d.appearances)for(auto& o:a.overrides)if(o.slot==i)edit(o.material);
    };
    const auto box=[&](const char* name,std::array<float,3> p,std::array<float,3> s,std::uint16_t m,std::array<std::uint32_t,3> n={1,1,1},std::array<float,3> spacing={0,0,0}) {
        if(d.objects.size()>=512||m>=d.materials.size())return;
        AssetObject o;for(const auto& v:d.objects)o.id=std::max(o.id,v.id+1);
        o.name=name;o.position=p;o.dimensions=s;o.face_materials.fill(m);o.array_count=n;o.array_spacing=spacing;
        d.objects.push_back(o);
    };
    material(0,"",{.76F,.74F,.69F,1},.88F,.03F);
    material(1,"",{.91F,.89F,.83F,1},.87F,.03F);
    material(2,"",{.21F,.25F,.28F,1},.78F,.04F);
    material(3,"japan_house_refine_door_oak_v01",{.81F,.69F,.51F,1},.78F,.03F);
    material(14,"",{.30F,.34F,.38F,1},.66F,.10F);
    if(distant)return;
    // Long standing seams follow the roof fall, never a cross-hatched tile grid.
    for(const auto& o:std::vector<AssetObject>(d.objects)) {
        if(o.name=="Upper roof slab"||o.name=="Left wing roof slab"||o.name=="Atrium roof slab"||o.name=="Entrance canopy roof slab") {
            const auto count=static_cast<std::uint32_t>(o.dimensions[0]/.46F);
            box("Reference standing seam",{o.position[0]-o.dimensions[0]*.5F+.23F,o.position[1]+o.dimensions[1]*.5F+.012F,o.position[2]},
                {.018F,.024F,o.dimensions[2]-.06F},14,{count,1,1},{.46F,0,0});
        }
    }
    box("Reference upper timber lattice",{-1.78F,4.77F,1.86F},{.034F,2.18F,.065F},3,{27,1,1},{.137F,0,0});
    box("Reference lower timber lattice",{-1.78F,1.78F,1.87F},{.034F,2.18F,.065F},3,{27,1,1},{.137F,0,0});
    box("Reference lattice strong stiles",{-1.86F,4.77F,1.90F},{.075F,2.28F,.09F},3,{4,1,1},{1.24F,0,0});
    box("Reference lattice midrail",{0,4.77F,1.91F},{3.80F,.065F,.09F},3);

}
}
