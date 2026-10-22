// A2 candidate: frozen baseline successor, target 0043 only.
#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0043 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.materials.size()<17)return;
    // Preserve all curated palette IDs/weights. The main photo palette follows
    // this reference's ivory siding; alternatives remain umber and blue-grey.
    auto wall=document.materials[0];wall.texture="japan_house_refine_siding_warmwhite_v01";
    wall.base_color={.93F,.90F,.82F,1.F};wall.roughness=.88F;document.materials[0]=wall;
    const auto roof=[](AssetMaterialSlot& m){m.base_color={.23F,.27F,.30F,1.F};m.roughness=.80F;m.reflectivity=.055F;};
    roof(document.materials[1]);roof(document.materials[15]);roof(document.materials[16]);
    document.materials[2].base_color={.26F,.22F,.16F,1.F};document.materials[2].roughness=.72F;
    document.materials[14].base_color=document.materials[2].base_color;
    document.materials[4].texture.clear();document.materials[4].base_color={.73F,.73F,.68F,1.F};
    const auto cladding=static_cast<std::uint16_t>(document.materials.size());
    const auto wood_finish=[](AssetMaterialSlot& m) {
        m.name="0043 horizontal timber siding";m.texture="japan_house_refine_siding_warmwhite_v01";
        m.base_color[0]*=.55F/.69F;m.base_color[1]*=.38F/.53F;m.base_color[2]*=.23F/.34F;
        for(unsigned c=0;c<3;++c)m.base_color[c]=std::clamp(m.base_color[c],0.F,1.F);
        m.roughness=.88F;
    };
    auto clad=document.materials[5];wood_finish(clad);document.materials.push_back(clad);
    for(auto& a:document.appearances) {
        const auto before=a.overrides;
        for(auto& v:a.overrides) {
            if(v.slot==0) {
                v.material.texture=wall.texture;v.material.roughness=wall.roughness;
                if(a.id=="photo-charcoal-43")v.material.base_color=wall.base_color;
                else if(a.id=="lantern-umber-gray")v.material.base_color={.79F,.75F,.67F,1.F};
                else if(a.id=="lantern-midnight-blue")v.material.base_color={.57F,.64F,.70F,1.F};
            }
            if(v.slot==15 || v.slot==16) {
                const bool blue=a.id=="lantern-midnight-blue";
                v.material.base_color=blue?std::array<float,4>{.18F,.23F,.29F,1.F}:std::array<float,4>{.25F,.24F,.22F,1.F};
                v.material.roughness=.80F;v.material.reflectivity=.055F;
            }
        }
        for(const auto& v:before)if(v.slot==5){auto c=v;c.slot=cladding;wood_finish(c.material);a.overrides.push_back(c);}
    }
    for(auto& o:document.objects) {
        const auto& n=o.name;
        if(n=="Lantern ground solid front left wall" || n=="Lantern porch east support pier" || n=="Lantern porch front beam")o.face_materials.fill(cladding);
    }
    std::uint32_t next=1;for(const auto& o:document.objects)next=std::max(next,o.id+1);
    const auto box=[&](const char* name,std::array<float,3> p,std::array<float,3> size,std::uint16_t slot)->AssetObject& {
        AssetObject o;o.id=next++;o.name=name;o.position=p;o.dimensions=size;o.face_materials.fill(slot);document.objects.push_back(o);return document.objects.back();
    };
    // Thin left-side timber strip leaves all three actual window holes open.
    for(const auto span:std::array<std::array<float,2>,4>{{{.24F,1.62F},{2.29F,4.57F},{5.24F,7.38F},{8.05F,8.80F}}})
        box("0043 left timber strip spandrel",{-2.223F,(span[0]+span[1])*.5F,-1.84F},{.018F,span[1]-span[0],.94F},cladding);
    for(float z:{-2.25F,-1.43F})box("0043 left timber strip jamb",{-2.223F,4.52F,z},{.018F,8.56F,.12F},cladding);
    if(!distant) {
        auto& rails=box("0043 upper shoji horizontal rails",{-.63F,6.81F,3.56F},{1.84F,.015F,.022F},5);
        rails.array_count[1]=5;rails.array_spacing[1]=.33F;
        auto& bars=box("0043 upper shoji fine verticals",{-1.2467F,7.47F,3.56F},{.014F,1.90F,.022F},5);
        bars.array_count[0]=3;bars.array_spacing[0]=.6167F;
    }
}
}
