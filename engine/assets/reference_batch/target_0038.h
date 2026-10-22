#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0038 {
inline void apply(AssetDocument& d,bool distant){
    if(d.materials.size()<15)return;
    // Keep charcoal grain on the ground floor, rather than multiplying every floor by it.
    d.materials[0].base_color={.48F,.49F,.47F,1};
    d.materials[14].base_color={.22F,.25F,.27F,1};d.materials[14].roughness=.76F;d.materials[14].reflectivity=.08F;
    const auto clone=[&](std::uint16_t from,const char* name){auto slot=static_cast<std::uint16_t>(d.materials.size());auto m=d.materials[from];m.name=name;d.materials.push_back(m);
        for(auto& a:d.appearances){auto copy=a.overrides;for(auto o:copy)if(o.slot==from){o.slot=slot;o.material.name=name;a.overrides.push_back(o);}}return slot;};
    const auto upper=clone(1,"Loggia upper cream siding");d.materials[upper].base_color={.90F,.88F,.80F,1};
    const auto middle=clone(0,"Loggia middle brown horizontal siding");d.materials[middle].texture.clear();d.materials[middle].base_color={.32F,.26F,.21F,1};
    const auto glazing=clone(4,"Architectural clear glazing");d.materials[glazing].base_color={.24F,.29F,.28F,.23F};d.materials[glazing].reflectivity=.22F;
    const auto linen=clone(1,"Loggia linen curtain backing");d.materials[linen].base_color={.71F,.72F,.67F,1};
    for(auto& o:d.objects){const auto& n=o.name;
        for(auto& face:o.face_materials)if(face==0){
            if(o.position[1]>6.1F)face=upper;
            else if(o.position[1]>3.25F)face=middle;
        }
        if(n=="Loggia asymmetric roof rear infill [face -Z]" || n=="Loggia asymmetric roof front infill [face +Z]")o.face_materials.fill(upper);
        if(n=="Loggia middle bearing cheek")o.face_materials.fill(middle);
        if(n=="Loggia top white window jamb" || n=="Loggia top white window sill")o.face_materials.fill(3);
        if(n=="Loggia white balcony ceiling"){o.face_materials[4]=8;}
        if(n=="Loggia recessed sliding glass leaf" && !distant)o.face_materials.fill(glazing);
        if(n=="Domestic loggia roof standing seam"){o.dimensions[1]=.018F;o.dimensions[2]=.014F;}
    }
    // Prevent untextured warm-brown siding from selecting organic tree-bark shading.
    d.materials[middle].texture="wall_siding_lap_white_01";
    d.materials[middle].texture_scale_m=2.F;
    for(auto& a:d.appearances)for(auto& v:a.overrides)if(v.slot==middle) {
        v.material.texture=d.materials[middle].texture;v.material.texture_scale_m=2.F;
    }
    // Tiny detail remains omitted in distant documents. Roof/floor/body envelopes unchanged.
    if(distant)return;
    std::uint32_t id=0;for(const auto& o:d.objects)id=std::max(id,o.id);
    const auto box=[&](const char* n,std::array<float,3> p,std::array<float,3> size,std::uint16_t m,std::array<std::uint32_t,3> count=std::array<std::uint32_t,3>{1,1,1},std::array<float,3> spacing=std::array<float,3>{0,0,0}){
        AssetObject o;o.id=++id;o.name=n;o.position=p;o.dimensions=size;o.face_materials.fill(m);o.array_count=count;o.array_spacing=spacing;d.objects.push_back(o);
    };
    box("Domestic loggia linen behind balcony glass",{-.27F,4.365F,.88F},{2.77F,2.04F,.018F},linen);
    box("Domestic loggia canopy folded seams",{-2.04F,6.025F,1.82F},{.018F,.025F,1.77F},3,{8,1,1},{.52F,0,0});
    box("Domestic loggia ground side window hood",{-2.47F,2.5F,-1.66F},{.34F,.065F,.98F},3,{2,1,1},{4.5F,0,0});
    box("Domestic loggia middle side window hood",{-2.47F,5.46F,-1.66F},{.34F,.065F,.98F},3,{2,1,1},{4.5F,0,0});
    box("Domestic loggia upper side window hood",{-2.35F,8.40F,-1.66F},{.34F,.065F,.98F},3,{2,1,1},{4.28F,0,0});
    box("Domestic loggia upper front window safety bars",{-.84F,7.87F,1.95F},{.018F,.93F,.028F},3,{8,1,1},{.114F,0,0});
}
}
