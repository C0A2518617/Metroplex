#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0066 {
inline void apply(AssetDocument& d,bool distant) {
    if(d.materials.size()<27) return;
    [[maybe_unused]] auto color=[&](unsigned s,std::array<float,4> c) {
        const auto old=d.materials[s].base_color;d.materials[s].base_color=c;
        for(auto& a:d.appearances) for(auto& v:a.overrides) if(v.slot==s) {
            for(unsigned i=0;i<3;++i) v.material.base_color[i]=old[i]>.00001F?std::clamp(v.material.base_color[i]*c[i]/old[i],0.F,1.F):c[i];
            v.material.base_color[3]=c[3];
        }
    };
    [[maybe_unused]] auto texture=[&](unsigned s,const char* name,float scale) {
        d.materials[s].texture=name;d.materials[s].texture_scale_m=scale;
        for(auto& a:d.appearances) for(auto& v:a.overrides) if(v.slot==s) {v.material.texture=name;v.material.texture_scale_m=scale;}
    };
    std::uint32_t next=1;for(const auto& a:d.objects) next=std::max(next,a.id+1);
    [[maybe_unused]] auto box=[&](const char* n,std::array<float,3> p,std::array<float,3> s,std::uint16_t mat,std::array<std::uint32_t,3> count=std::array<std::uint32_t,3>{1,1,1},std::array<float,3> pitch=std::array<float,3>{0,0,0})->AssetObject& {
        AssetObject a;a.id=next++;a.name=n;a.position=p;a.dimensions=s;a.face_materials.fill(mat);a.array_count=count;a.array_spacing=pitch;d.objects.push_back(a);return d.objects.back();
    };
    color(0,{.88F,.85F,.75F,1});
    color(1,{.34F,.36F,.35F,1});texture(1,"",2.F);
    color(3,{.34F,.27F,.20F,1});
    color(17,{.95F,.81F,.60F,1});
    for(auto& a:d.objects) {
        if(a.name=="Drugstore raised service roof") {
            a.position[2]=-1.825F;a.dimensions[2]=5.F;
        }
        if(a.name=="Store roof bearing slab") a.face_materials[4]=1;
        if(a.name=="Reference flat roof parapet" || a.name=="Reference flat roof transverse parapet") {
            a.dimensions[2]=.045F;a.position[1]=a.position[2]>3.F?3.635F:3.81F;
            if(a.name=="Reference flat roof parapet") {a.dimensions[0]=5.F;a.position[2]=-1.825F;}
        }
        if(a.name=="Drugstore green sign cornice") a.face_materials.fill(0);
        if(a.name=="Hikari pharmacy protected sign") {a.face_materials.fill(17);a.dimensions[0]=3.80F;}
        if(a.name=="Pharmacy cross horizontal" || a.name=="Pharmacy cross vertical") {
            a.position[0]=-3.12F;a.face_materials.fill(22);
        }
        // First product row moves close to the display, not into the doorway at x2.65.
        if((a.name.find("Retail fixture")==0 || a.name.find("Detail assorted packaged goods")==0) && a.position[2]>-.4F && a.position[2]<0 && a.position[0]<1.8F)
            a.position[2]+=2.30F;
    }
    box("Hikari lower front roof sheet",{0,3.55F,2.F},{8.2F,.14F,2.65F},1);
    // Smooth plaster is the corresponding side-wall finish; remove only
    // five decorative joint planes, preserving the structural wall beneath.
    d.objects.erase(std::remove_if(d.objects.begin(),d.objects.end(),[](const AssetObject& o) {
        return o.name=="Reference pharmacy side siding joint";
    }),d.objects.end());
    texture(0,"wall_sprayed_plaster_smallshop_02",.45F);
    texture(1,"roof_metal_folded_smallshop_02",3.F);
    if(distant) return;
    box("Detail Hikari long upper roof standing joints",{-2.46F,3.811F,-1.825F},{.016F,.020F,5.F},23,{4,1,1},{1.64F,0,0});
    box("Detail Hikari long lower roof standing joints",{-2.46F,3.631F,2.F},{.016F,.020F,2.65F},23,{4,1,1},{1.64F,0,0});

}
}
