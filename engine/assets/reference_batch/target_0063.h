#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <cstdint>
namespace metroplex::assets::reference_batch::target_0063 {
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
    material(0,"concrete001",{.96F,.94F,.88F,1},.93F,.02F);
    material(1,"",{.79F,.80F,.76F,1},.90F,.03F);
    material(6,"",{.60F,.64F,.64F,1},.74F,.08F);
    material(5,"",{.54F,.49F,.39F,1},.87F,.03F);
    // Same gallery canopy surface as the reference pale concrete; retain timber elsewhere.
    for(auto& o:d.objects)if(o.name=="Top access gallery canopy")
        for(auto& face:o.face_materials)if(face==7)face=0;
    if(distant)return;
    // The reference galleries use vertical infill. Reuse one existing middle
    // rail per run as an array; do not duplicate full new railing systems.
    for(auto& o:d.objects)if(o.name=="Gallery horizontal steel guard rail") {
        const float localY=o.position[1];
        if((localY>.55F&&localY<.57F) || (localY>2.02F&&localY<2.05F)) {
            const float length=o.dimensions[0];
            const auto n=static_cast<std::uint32_t>(length/.45F);
            const float half=(static_cast<float>(n)-1)*.225F;
            const bool side=o.rotation_degrees[1]>225.F|| (o.rotation_degrees[1]>45.F&&o.rotation_degrees[1]<135.F);
            o.position[1]+=.22F;o.dimensions={.022F,.90F,.028F};
            if(side) {o.position[2]-=half;o.array_count[2]=n;o.array_spacing[2]=.45F;}
            else {o.position[0]-=half;o.array_count[0]=n;o.array_spacing[0]=.45F;}
        }
    }

}
}
