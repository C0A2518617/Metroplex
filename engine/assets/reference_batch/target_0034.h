#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0034 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.id!=make_test_asset_uuid(0x47524F5741424C45ULL+34ULL))return;
    if(document.materials.size()<11U)return;
    const auto finish=[](AssetMaterialSlot& m,std::uint16_t slot){
        if(slot==0U){m.base_color={.86F,.85F,.80F,1};m.texture_scale_m=4.F;}
        if(slot==1U){m.base_color={.43F,.39F,.35F,1};}
        if(slot==2U){m.base_color={.43F,.45F,.44F,1};}
        if(slot==3U){m.base_color={.46F,.52F,.54F,1};}
        if(slot==4U){m.base_color={.40F,.41F,.40F,1};}
    };
    const auto original_materials=document.materials;
    for(std::uint16_t i=0;i<11U;++i)finish(document.materials[i],i);
    for(auto& a:document.appearances)for(auto& o:a.overrides){
        const auto before=o.material.base_color;finish(o.material,o.slot);
        if(o.slot<original_materials.size())for(std::size_t c=0;c<3;++c)
            o.material.base_color[c]=std::clamp(o.material.base_color[c]+before[c]-original_materials[o.slot].base_color[c],0.F,1.F);
    }
    // Lightweight safety rail silhouette on the two setback terraces and top roof.
    // Near-only posts; continuous top bars retained in the independently frozen far document.
    std::uint32_t id=1;for(const auto& o:document.objects)id=std::max(id,o.id+1);
    const auto add=[&](float x,float y,float z,float w,float h,float d,
                       std::uint32_t count,float dx,float dz){
        AssetObject o;o.id=id++;o.name="Reference setback safety rail";o.position={x,y,z};
        o.dimensions={w,h,d};o.face_materials.fill(2U);o.array_count={count,1,1};
        o.array_spacing={dx,0,dz};document.objects.push_back(o);
    };
    for(const auto& tier:std::array<std::array<float,4>,3>{{{26.7F,15.5F,-1.F,29.72F},{22.7F,11.9F,-2.8F,47.72F},{17.7F,8.3F,-4.6F,58.52F}}}){
        const auto w=tier[0],d=tier[1],z=tier[2],y=tier[3];
        for(float sign:{-1.F,1.F}){
            add(0,y+1.05F,z+sign*d/2,w,.05F,.05F,1,0,0);
            add(sign*w/2,y+1.05F,z,.05F,.05F,d,1,0,0);
            if(!distant){
                add(-w/2,y+.52F,z+sign*d/2,.045F,1.05F,.045F,11,w/10,0);
                add(sign*w/2,y+.52F,z-d/2,.045F,1.05F,.045F,7,0,d/6);
            }
        }
    }
}
}
