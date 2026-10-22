#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <cstdint>
namespace metroplex::assets::reference_batch::target_0007 {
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
    material(0,"wall_tile_beige_01",{.87F,.81F,.70F,1},.90F,.04F);
    material(1,"",{.73F,.73F,.69F,1},.86F,.04F);
    material(3,"",{.31F,.32F,.30F,1},.58F,.10F);
    // Separate thin frosted balcony infill from the concrete structural material.
    const auto infill=static_cast<std::uint16_t>(d.materials.size());
    AssetMaterialSlot m=d.materials[1];m.name="Reference frosted balcony infill";m.texture="";m.base_color={.58F,.62F,.61F,1};m.roughness=.62F;d.materials.push_back(m);
    if(distant)return;
    for(auto& o:d.objects)if(o.name=="Site balcony opaque guard"&&o.position[2]>4.5F) {
        o.face_materials.fill(infill);o.dimensions[2]=.045F;
    }
    box("Reference front balcony infill mullions",{-8.99F,3.85F,4.69F},{.036F,.84F,.045F},3,{8,10,1},{2.225714F,3.05F,0});
    box("Reference continuous facade balcony posts",{-8.99F,18.4F,4.70F},{.11F,30.4F,.11F},3,{4,1,1},{5.2F,0,0});

}
}
