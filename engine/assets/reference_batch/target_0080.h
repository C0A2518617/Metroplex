// A2 candidate: frozen baseline successor, target 0080 only.
#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <cmath>
namespace metroplex::assets::reference_batch::target_0080 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.materials.size()<13)return;
    const auto plaster=[](AssetMaterialSlot& m) {
        m.texture.clear();m.roughness=.92F;
        m.base_color[0]*=.86F/.93F;m.base_color[1]*=.80F/.94F;m.base_color[2]*=.67F/.92F;
        for(unsigned c=0;c<3;++c)m.base_color[c]=std::clamp(m.base_color[c],0.F,1.F);
    };
    plaster(document.materials[0]);
    for(auto& a:document.appearances)for(auto& v:a.overrides)if(v.slot==0)plaster(v.material);
    document.materials[1].texture="japan_house_refine_door_oak_v01";
    document.materials[1].base_color={.80F,.66F,.49F,1.F};document.materials[1].texture_scale_m=1.2F;
    document.materials[2].texture.clear();document.materials[2].base_color={.78F,.73F,.62F,1.F};
    document.materials[3].base_color={.30F,.23F,.18F,1.F};document.materials[3].roughness=.73F;
    document.materials[5].base_color={.67F,.60F,.50F,1.F};
    document.materials[7].base_color={.78F,.78F,.73F,1.F};
    const auto wood=static_cast<std::uint16_t>(document.materials.size());
    const auto timber=[](AssetMaterialSlot& m){
        m.name="0080 mid facade timber boards";m.texture="japan_house_refine_door_oak_v01";m.texture_scale_m=1.2F;
        m.base_color[0]*=.86F/.86F;m.base_color[1]*=.71F/.80F;m.base_color[2]*=.53F/.67F;m.roughness=.90F;
    };
    auto w=document.materials[0];timber(w);document.materials.push_back(w);
    for(auto& a:document.appearances){const auto before=a.overrides;for(const auto& v:before)if(v.slot==0){auto c=v;c.slot=wood;timber(c.material);a.overrides.push_back(c);}}
    const auto bronze=static_cast<std::uint16_t>(document.materials.size());
    auto b=document.materials[4];b.name="Architectural clear glazing / 0080 bronze balcony";
    b.base_color={.55F,.43F,.32F,.32F};b.roughness=.40F;b.reflectivity=.13F;document.materials.push_back(b);
    const auto tile=static_cast<std::uint16_t>(document.materials.size());
    AssetMaterialSlot t;t.name="0080 matte charcoal tile perimeter caps";t.base_color={.19F,.22F,.25F,1.F};t.roughness=.90F;t.reflectivity=.025F;document.materials.push_back(t);
    std::uint32_t next=1;for(const auto& o:document.objects)next=std::max(next,o.id+1);
    std::vector<AssetObject> caps;
    for(auto& o:document.objects) {
        const auto& n=o.name;
        const bool front_wall=n.starts_with("Sora terrace room sliders") &&
            (n.ends_with("end pier") || n.ends_with("dwelling piers") || n.ends_with("sill band") || n.ends_with("spandrel") || n.ends_with("head band"));
        if(front_wall && o.position[1]>12.5F && o.position[1]<25.F)o.face_materials.fill(wood);
        if(n=="Sora inner circulation gallery parapet" || n=="Sora inner circulation gallery end return" ||
           n=="Sora entrance canopy" || n=="Core front recessed lobby aperture interstorey spandrel" ||
           n=="Core front recessed lobby aperture roof head band")o.face_materials.fill(wood);
        if(n=="Sora front room balcony parapet" && o.face_materials[0]==4)o.face_materials.fill(bronze);
        // Keep the existing continuous waterproof coping, then articulate only
        // the top roof perimeter with shallow, low-contrast tile cap joints.
        if((n=="Domestic Sora inhabited terrace wing long coping" || n=="Domestic Sora inhabited terrace wing return coping") && o.position[1]>34.F) {
            o.face_materials.fill(tile);
            if(!distant) {
                auto c=o;c.id=next++;c.name="0080 roof perimeter shallow cap joints";
                const unsigned axis=o.dimensions[0]>o.dimensions[2]?0U:2U;
                const float length=o.dimensions[axis];const auto count=static_cast<std::uint32_t>(std::floor(length/.32F));
                c.position[axis]-=length*.5F-.10F;c.position[1]+=.04F;
                c.dimensions[axis]=.035F;c.dimensions[1]=.035F;
                c.array_count[axis]=std::max(1U,count);c.array_spacing[axis]=.32F;
                caps.push_back(c);
            }
        }
    }
    document.objects.insert(document.objects.end(),caps.begin(),caps.end());
}
}
