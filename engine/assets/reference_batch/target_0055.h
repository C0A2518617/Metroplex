#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0055 {
inline void apply(AssetDocument& d,bool distant){
    if(d.materials.size()<12)return;
    d.materials[0].texture="wall_tile_beige_01";d.materials[0].base_color={.83F,.79F,.69F,1};d.materials[0].texture_scale_m=1.8F;
    d.materials[1].texture.clear();d.materials[1].base_color={.75F,.74F,.68F,1};
    d.materials[4].base_color={.24F,.29F,.30F,1};d.materials[4].reflectivity=.15F;
    const auto clone=[&](std::uint16_t from,const char* name){auto slot=static_cast<std::uint16_t>(d.materials.size());auto m=d.materials[from];m.name=name;d.materials.push_back(m);
        for(auto& a:d.appearances){auto copy=a.overrides;for(auto o:copy)if(o.slot==from){o.slot=slot;o.material.name=name;a.overrides.push_back(o);}}return slot;};
    const auto panel=clone(6,"Court smoky balcony safety panels");d.materials[panel].base_color={.34F,.38F,.38F,1};d.materials[panel].roughness=.4F;
    const auto stone=clone(1,"Court dark ground stone surround");d.materials[stone].texture="wall_concrete_stained_01";d.materials[stone].base_color={.46F,.45F,.42F,1};
    const auto tank=clone(11,"Court muted blue roof water tank");d.materials[tank].base_color={.31F,.44F,.51F,1};
    std::uint32_t id=0;for(const auto& o:d.objects)id=std::max(id,o.id);
    std::vector<AssetObject> ground;
    for(auto& o:d.objects){const auto& n=o.name;
        // Existing ground openings remain; only their solid surrounds receive stone.
        if((n=="Aperture wall band"||n=="Aperture wall pier")&&o.position[2]>4.F&&o.array_count[1]==5){
            auto g=o;g.id=++id;g.array_count[1]=1;g.face_materials.fill(stone);ground.push_back(g);
            o.position[1]+=2.95F;o.array_count[1]=4;
        }
        if(n=="Balcony solid parapet"){
            o.position[0]=-7.65F;o.dimensions[0]=3.5F;o.face_materials.fill(1);
            o.array_count[0]=4;o.array_spacing[0]=5.9F;
            o.position[1]+=2.95F;o.array_count[1]=4;
        }
        if(n=="Balcony parapet metal coping"){o.position[1]+=2.95F;o.array_count[1]=4;}
    }
    d.objects.insert(d.objects.end(),ground.begin(),ground.end());
    const auto box=[&](const char* n,std::array<float,3> p,std::array<float,3> size,std::uint16_t m,std::array<std::uint32_t,3> count=std::array<std::uint32_t,3>{1,1,1},std::array<float,3> spacing=std::array<float,3>{0,0,0}) -> AssetObject& {
        AssetObject o;o.id=++id;o.name=n;o.position=p;o.dimensions=size;o.face_materials.fill(m);o.array_count=count;o.array_spacing=spacing;d.objects.push_back(o);return d.objects.back();
    };
    box("Court smoky balcony panel inserts",{-10.6F,3.66F,5.78F},{2.38F,1.02F,.05F},panel,{4,4,1},{5.9F,2.95F,0});
    // New common entry uses the existing ground window aperture; original rear doors stay intact.
    box("Court common entry stone canopy",{2.7F,2.56F,4.82F},{3.1F,.14F,1.3F},1);
    box("Court common entry slim jamb",{1.51F,1.36F,4.36F},{.075F,2.14F,.12F},3,{2,1,1},{2.38F,0,0});
    box("Court roof tank support deck",{6.5F,16.65F,-1.0F},{1.8F,.12F,1.8F},6);
    box("Court roof tank steel legs",{5.76F,15.8F,-1.74F},{.09F,1.65F,.09F},6,{2,1,2},{1.48F,0,1.48F});
    auto& water=box("Court cylindrical roof water tank",{6.5F,17.43F,-1.0F},{1.32F,1.48F,1.32F},tank);
    water.kind=AssetObjectKind::Cylinder;water.segments=distant?8:12;
    if(!distant){
        box("Domestic court balcony panel mullions",{-11.78F,3.66F,5.82F},{.035F,1.06F,.055F},6,{8,4,1},{2.95F,2.95F,0});
        box("Domestic court tank hatch",{6.5F,18.21F,-1.0F},{.46F,.08F,.46F},tank);
        box("Domestic court roof rear guard uprights",{-11.6F,15.86F,-2.49F},{.035F,1.12F,.035F},6,{30,1,1},{.8F,0,0});
        box("Domestic court roof rear guard top",{0,16.42F,-2.49F},{23.3F,.045F,.045F},6);
    }
}
}
