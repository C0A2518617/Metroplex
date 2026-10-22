#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <cstdint>
namespace metroplex::assets::reference_batch::target_0081 {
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
    material(0,"",{.23F,.27F,.30F,1},.90F,.04F);
    material(2,"",{.29F,.30F,.28F,1},.64F,.10F);
    material(7,"japan_house_refine_door_oak_v01",{.66F,.57F,.47F,1},.86F,.05F);
    material(8,"japan_house_refine_door_oak_v01",{.72F,.63F,.52F,1},.86F,.05F);
    material(9,"japan_house_refine_door_oak_v01",{.60F,.51F,.43F,1},.86F,.05F);
    material(12,"",{.72F,.74F,.73F,1},.90F,.05F);
    // Narrow panel sealant lines were very black against the dark texture;
    // retain joints but reduce them to construction-scale reveals.
    for(auto& o:d.objects)if(o.name=="Domestic piloti vertical cladding joint")o.dimensions[2]=.005F;
    const auto curtain=static_cast<std::uint16_t>(d.materials.size());
    AssetMaterialSlot m=d.materials[5];m.name="Reference upper loggia pale curtain lining";m.texture="";m.base_color={.73F,.76F,.72F,1};m.roughness=.95F;d.materials.push_back(m);
    if(distant)return;
    box("Reference upper loggia curtain panels",{-1.43F,7.38F,2.12F},{.90F,1.91F,.024F},curtain,{4,1,1},{.95F,0,0});
    // Preserve the piloti parking aperture and existing vehicle/door/lighting.
    for(auto& o:d.objects)if(o.name=="Piloti upper horizontal rail")o.dimensions[1]=.025F;

}
}
