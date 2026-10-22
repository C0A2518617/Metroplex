#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <cstdint>
namespace metroplex::assets::reference_batch::target_0044 {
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
    material(1,"",{.90F,.87F,.79F,1},.90F,.02F);
    material(14,"",{.30F,.25F,.21F,1},.89F,.04F);
    material(15,"",{.25F,.28F,.30F,1},.72F,.05F);
    material(4,"",{.20F,.20F,.18F,1},.65F,.10F);
    // Preserve inherited glazing texture, emission and night/occupancy semantics.
    const auto groove=static_cast<std::uint16_t>(d.materials.size());
    AssetMaterialSlot m=d.materials[14];m.name="Reference fine brown siding shadow joints";m.base_color={.19F,.16F,.14F,1};d.materials.push_back(m);
    // Target-only explicit surfaces: untextured warm brown triggered tree bark.
    // Retain all original glass/lighting slots and authored palette variation.
    const auto surface=[&](std::uint16_t slot,const char* texture,float scale) {
        d.materials[slot].texture=texture;d.materials[slot].texture_scale_m=scale;
        for(auto& a:d.appearances)for(auto& v:a.overrides)if(v.slot==slot) {
            v.material.texture=texture;v.material.texture_scale_m=scale;
        }
    };
    surface(14,"wall_siding_lap_white_01",2.F);
    surface(groove,"wall_siding_lap_white_01",2.F);
    // Visible sheet and seams use15; roof0 is the underlying closed shell.
    const auto old_roof=d.materials[15].base_color;
    d.materials[15].base_color={.55F,.56F,.58F,old_roof[3]};
    surface(15,"roof_metal_folded_smallshop_02",3.F);
    for(auto& a:d.appearances)for(auto& v:a.overrides)if(v.slot==15)
        for(std::size_t c=0;c<3;++c)v.material.base_color[c]=std::clamp(v.material.base_color[c]*d.materials[15].base_color[c]/std::max(.001F,old_roof[c]),0.F,1.F);
    if(distant)return;
    for(const auto& o:std::vector<AssetObject>(d.objects)) {
        if(o.name=="Two tone lower front cladding"||o.name=="Two tone lower side cladding") {
            auto p=o.position;auto s=o.dimensions;
            const auto n=static_cast<std::uint32_t>(s[1]/.17F);
            if(n==0)continue;
            p[1]-=s[1]*.5F-.085F;s[1]=.008F;
            if(o.name=="Two tone lower front cladding"){p[2]+=.009F;s[2]=.008F;}
            else {p[0]+=p[0]<0?-.009F:.009F;s[0]=.008F;}
            box("Reference aperture-clipped horizontal siding joints",p,s,groove,{1,n,1},{0,.17F,0});
        }
    }

}
}
