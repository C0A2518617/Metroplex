#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0011 {
inline void apply(AssetDocument& d,bool distant) {
    if(d.materials.size()<27) return;
    // Existing glyph-only OBJ and every operation/night marker remain intact.
    auto color=[&](unsigned s,std::array<float,4> c) {
        d.materials[s].base_color=c;
        for(auto& a:d.appearances) for(auto& v:a.overrides) if(v.slot==s) v.material.base_color=c;
    };
    color(0,{.82F,.80F,.73F,1}); // warm aged plaster, no dark texture multiplication
    color(1,{.49F,.50F,.47F,1}); // remove broad navy bands
    color(4,{.33F,.33F,.29F,1});
    color(23,{.65F,.53F,.43F,1});
    AssetMaterialSlot rail=d.materials[9];rail.name="Reference B3 Aoba weathered brown iron";
    rail.texture.clear();rail.base_color={.28F,.22F,.18F,1};rail.emission=0;
    const auto rm=static_cast<std::uint16_t>(d.materials.size());d.materials.push_back(rail);
    std::uint32_t next=1;for(const auto& v:d.objects) next=std::max(next,v.id+1);
    auto box=[&](const char* n,std::array<float,3> p,std::array<float,3> s,unsigned count=1,float dx=0,float dz=0) {
        AssetObject a;a.id=next++;a.name=n;a.position=p;a.dimensions=s;a.face_materials.fill(rm);
        a.array_count=dz!=0?std::array<std::uint32_t,3>{1,1,count}:std::array<std::uint32_t,3>{count,1,1};a.array_spacing={dx,0,dz};d.objects.push_back(a);
    };
    for(auto& a:d.objects) {
        if(a.name=="Far seminar lower podium") a.face_materials[0]=23;
        // Front podium gets ceramic; sides and upper body keep plaster.
        if(a.position[2]>4.3F && a.position[1]<9.0F && a.rotation_degrees[1]==0)
            for(auto& f:a.face_materials) if(f==0) f=23;
        if(a.name=="Seminar blue floor fascia") a.dimensions[1]=.16F;
        if(a.name=="Seminar lower facade fin" || a.name=="Seminar setback upper facade fin") {
            a.dimensions[0]=.075F;a.dimensions[2]=.12F;a.face_materials.fill(9);
        }
        if(a.name=="Setback continuous protective parapet") {
            a.position[1]=10.14F;a.dimensions={8.F,.055F,.055F};a.face_materials.fill(rm);
        }
        if(a.name=="Setback terrace side return") {
            a.position[1]=10.14F;a.dimensions={.055F,.055F,1.20F};a.face_materials.fill(rm);
        }
        // Preserve a low concrete curb; open railing rises above it.
        if(a.name=="Roof parapet supported wall" || a.name=="Roof side parapet") {
            a.position[1]=15.40F;a.dimensions[1]=.20F;
        }
        if(a.name=="Roof coping front rear" || a.name=="Roof side coping") a.position[1]=15.53F;
    }
    if(distant) return;
    // Twelve array objects, 148 low-cost boxes; no interior/entry changes.
    box("Detail Reference Aoba balcony balusters",{-3.9F,9.70F,4.50F},{.035F,.88F,.035F},27,.30F);
    box("Detail Reference Aoba balcony bottom rail",{0,9.30F,4.50F},{8.F,.04F,.04F});
    for(float x:{-3.94F,3.94F}) box("Detail Reference Aoba balcony return balusters",{x,9.70F,3.35F},{.035F,.88F,.035F},5,0,.28F);
    for(float z:{3.30F,-4.50F}) {
        box("Detail Reference Aoba roof rail",{0,16.30F,z},{8.F,.05F,.05F});
        box("Detail Reference Aoba roof balusters",{-3.9F,15.92F,z},{.035F,.76F,.035F},27,.30F);
    }
    for(float x:{-4.F,4.F}) {
        box("Detail Reference Aoba roof return rail",{x,16.30F,-.60F},{.05F,.05F,7.80F});
        box("Detail Reference Aoba roof return balusters",{x,15.92F,-4.35F},{.035F,.76F,.035F},26,0,.30F);
    }
}
}
