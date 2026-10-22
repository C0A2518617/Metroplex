#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0064 {
inline void apply(AssetDocument& d,bool distant){
    if(d.materials.size()<13)return;
    // White stucco wings are separated from the central red small-tile service core.
    d.materials[0].texture.clear();d.materials[0].base_color={.84F,.82F,.75F,1};
    d.materials[1].texture="wall_tile_beige_01";d.materials[1].texture_scale_m=1.65F;
    d.materials[1].base_color={.78F,.41F,.29F,1};
    d.materials[2].texture.clear();d.materials[2].base_color={.77F,.76F,.70F,1};
    d.materials[3].base_color={.25F,.27F,.26F,1};d.materials[3].roughness=.62F;
    for(auto& o:d.objects){const auto& n=o.name;
        if(n=="Park continuous family balcony parapet"){
            o.array_count[1]=6;o.face_materials.fill(2);
        }
        if(n=="Park continuous family balcony end return")o.array_count[1]=6;
        if(n=="Park entry wall address plaque")o.dimensions={1.05F,.3F,.04F};
    }
    std::uint32_t id=0;for(const auto& o:d.objects)id=std::max(id,o.id);
    const auto box=[&](const char* n,std::array<float,3> p,std::array<float,3> size,std::uint16_t m,std::array<std::uint32_t,3> count=std::array<std::uint32_t,3>{1,1,1},std::array<float,3> spacing=std::array<float,3>{0,0,0}){
        AssetObject o;o.id=++id;o.name=n;o.position=p;o.dimensions=size;o.face_materials.fill(m);o.array_count=count;o.array_spacing=spacing;d.objects.push_back(o);
    };
    // Top two levels use open vertical steel guards. Lower six keep opaque parapets.
    const auto posts=distant?10U:34U;const float gap=10.30F/float(posts-1);
    box("Park upper left open balcony guard",{-12.81F,19.31F,4.715F},{.027F,1.02F,.04F},3,{posts,2,1},{gap,3.1F,0});
    box("Park upper right open balcony guard",{2.51F,19.31F,4.715F},{.027F,1.02F,.04F},3,{posts,2,1},{gap,3.1F,0});
    box("Park upper left guard return",{-12.88F,19.31F,3.12F},{.04F,1.02F,.027F},3,{2,2,distant?3U:6U},{10.44F,3.1F,.32F});
    box("Park upper right guard return",{2.44F,19.31F,3.12F},{.04F,1.02F,.027F},3,{2,2,distant?3U:6U},{10.44F,3.1F,.32F});
    if(!distant){
        box("Domestic park upper balcony bottom rail",{-7.66F,18.82F,4.715F},{10.4F,.035F,.04F},3,{2,2,1},{15.32F,3.1F,0});
        box("Domestic park balcony planter box",{-5.1F,19.12F,4.25F},{1.1F,.38F,.42F},6,{2,2,1},{15.32F,3.1F,0});
        box("Domestic park balcony planter foliage",{-5.1F,19.39F,4.25F},{.96F,.23F,.34F},10,{2,2,1},{15.32F,3.1F,0});
    }
}
}
