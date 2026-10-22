#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <cstdint>
namespace metroplex::assets::reference_batch::target_0037 {
inline void apply(AssetDocument& d,bool distant) {
    // Frozen baseline input only; preserve runtime identity, provenance and markers.
    const auto material=[&](std::size_t i,const char* texture,std::array<float,4> color,float rough,float refl) {
        if(i>=d.materials.size())return;
        auto edit=[&](AssetMaterialSlot& m){m.texture=texture;m.base_color=color;m.roughness=rough;m.reflectivity=refl;};
        edit(d.materials[i]);
        // Existing appearance overrides remain intact and reachable.
    };
    const auto box=[&](const char* name,std::array<float,3> p,std::array<float,3> s,std::uint16_t m,std::array<std::uint32_t,3> n={1,1,1},std::array<float,3> spacing={0,0,0}) {
        if(d.objects.size()>=512||m>=d.materials.size())return;
        AssetObject o;for(const auto& v:d.objects)o.id=std::max(o.id,v.id+1);
        o.name=name;o.position=p;o.dimensions=s;o.face_materials.fill(m);o.array_count=n;o.array_spacing=spacing;
        d.objects.push_back(o);
    };
    material(0,"",{.84F,.81F,.72F,1},.90F,.04F);
    material(6,"japan_house_refine_door_oak_v01",{.69F,.53F,.38F,1},.85F,.04F);
    material(7,"japan_house_refine_door_oak_v01",{.76F,.59F,.43F,1},.85F,.04F);
    material(13,"",{.25F,.29F,.32F,1},.70F,.06F);
    for(auto& o:d.objects) {
        if(o.name=="Broad grass forecourt")o.face_materials.fill(3);
        if(o.name=="Broad ground left end pier"||o.name=="Broad entry living room pier"||o.name=="Broad entrance overhead wall")o.face_materials.fill(6);
        if(o.name=="Domestic broad roof standing seam")o.dimensions[1]=.018F;
    }
    if(distant)return;
    box("Reference narrow grass paving joints",{-1.45F,.107F,4.70F},{.045F,.014F,3.80F},5,{2,1,1},{2.8F,0,0});
    box("Reference transverse grass paving joint",{.72F,.107F,4.70F},{6.80F,.014F,.045F},5);

}
}
