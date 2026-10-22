#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0087_pre_pass05 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.name!="Timber Processing Yard" || document.materials.size()<19U)return;
    auto& office=document.materials[0];office.texture.clear();office.base_color={.43F,.46F,.44F,1.F};office.roughness=.88F;
    for(auto& a:document.appearances)for(auto& o:a.overrides)if(o.slot==0U){
        o.material=office;
        if(a.id=="mineral")o.material.base_color={.41F,.46F,.45F,1.F};
        if(a.id=="warm")o.material.base_color={.46F,.46F,.42F,1.F};
    }
    document.materials[1].base_color={.48F,.51F,.46F,1.F};
    document.materials[2].base_color={.29F,.33F,.32F,1.F};
    document.materials[5].texture.clear();document.materials[5].base_color={.70F,.71F,.68F,1.F};
    document.materials[9].base_color={.79F,.67F,.48F,1.F};
    const auto addmat=[&](const char* name,std::array<float,4> color,const char* texture=""){
        AssetMaterialSlot m;m.name=name;m.base_color=color;m.texture=texture;m.texture_scale_m=2.F;m.reflectivity=.02F;m.roughness=.89F;
        const auto i=static_cast<std::uint16_t>(document.materials.size());document.materials.push_back(m);return i;
    };
    const auto wood=addmat("Reference 0087 structural weathered timber",{.70F,.55F,.37F,1.F},"japan_house_refine_door_oak_v01");
    const auto seam=addmat("Reference 0087 fine grey-green roof fold",{.56F,.58F,.52F,1.F});
    const auto joint=addmat("Reference 0087 restrained plank and block joints",{.31F,.32F,.28F,1.F});
    const auto sign=addmat("Reference 0087 existing Japanese workshop identity",{1,1,1,1},"sign_industry_workshop");
    std::uint32_t next=1U;for(const auto& o:document.objects)next=std::max(next,o.id+1U);
    std::vector<AssetObject> extra;
    const auto box=[&](const char* name,std::array<float,3> p,std::array<float,3> d,std::uint16_t m){
        AssetObject o;o.id=next++;o.name=name;o.position=p;o.dimensions=d;o.face_materials.fill(m);extra.push_back(o);
    };
    for(auto& o:document.objects){
        if(o.name=="Open timber shed structural column" || o.name=="Roof truss bottom tie" || o.name=="Roof truss diagonal" || o.name=="Timber shelter weather rear panel")o.face_materials.fill(wood);
        if(distant)continue;
        if(o.name=="Pitched metal roof plane"){
            auto r=o;r.id=next++;r.name="Reference 0087 fine ridge-to-eave roof folds";r.kind=AssetObjectKind::Plane;
            r.position[1]+=.10F;r.position[2]-=6.98F;r.dimensions={o.dimensions[0],.01F,.032F};r.face_materials.fill(seam);
            r.array_count={1U,1U,48U};r.array_spacing={0.F,0.F,.296F};extra.push_back(r);
        }
    }
    // Reference-visible windbreak only; front loading and right shed side remain open.
    box("Reference 0087 left timber weatherboard windbreak",{-10.94F,2.4F,-5.1F},{.16F,4.8F,14.F},wood);
    box("Reference 0087 Japanese timber workshop fascia",{10.F,3.72F,3.24F},{3.24F,.40F,.05F},sign);
    if(!distant){
        AssetObject r;r.id=next++;r.kind=AssetObjectKind::Plane;r.name="Reference 0087 left weatherboard vertical joints";
        r.position={-11.025F,2.4F,-11.94F};r.dimensions={.016F,.01F,4.76F};r.rotation_degrees={90.F,270.F,0.F};r.face_materials.fill(joint);
        r.array_count={1U,1U,56U};r.array_spacing={0.F,0.F,.248F};extra.push_back(r);
        r.id=next++;r.name="Reference 0087 office block horizontal beds";r.position={8.093F,.46F,.2F};
        r.dimensions={5.96F,.01F,.016F};r.array_count={1U,6U,1U};r.array_spacing={0.F,.44F,0.F};extra.push_back(r);
    }
    document.objects.insert(document.objects.end(),extra.begin(),extra.end());
}
}
