#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0057 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.id!=make_test_asset_uuid(0x47524F5741424C45ULL+57ULL))return;
    if(document.materials.size()<13U)return;
    const auto finish=[](AssetMaterialSlot& m,std::uint16_t slot){
        if(slot==0U){m.base_color={.76F,.65F,.53F,1};}
        if(slot==1U){m.texture="roof_waterproof_japan_02";m.base_color={.47F,.48F,.49F,1};m.texture_scale_m=3.F;}
        if(slot==2U){m.base_color={.58F,.59F,.58F,1};}
        if(slot==12U){m.base_color={.55F,.59F,.57F,1};}
    };
    const auto original_materials=document.materials;
    for(std::uint16_t i=0;i<13U;++i)finish(document.materials[i],i);
    for(auto& a:document.appearances)for(auto& o:a.overrides){
        const auto before=o.material.base_color;finish(o.material,o.slot);
        if(o.slot<original_materials.size())for(std::size_t c=0;c<3;++c)
            o.material.base_color[c]=std::clamp(o.material.base_color[c]+before[c]-original_materials[o.slot].base_color[c],0.F,1.F);
    }
    auto band=document.materials[0];band.name="Reference clinic cream upper fascia";
    band.texture.clear();band.base_color={.91F,.88F,.78F,1};
    const auto band_slot=static_cast<std::uint16_t>(document.materials.size());document.materials.push_back(band);
    for(auto& o:document.objects){
        if(o.name=="Clinic name sign fascia"){o.dimensions[0]=4.2F;o.dimensions[1]=.56F;o.position[1]=3.02F;}
    }
    // Continuous shallow fascia clears window heads at2.55 and stays below original roof.
    std::uint32_t id=1;for(const auto& o:document.objects)id=std::max(id,o.id+1);
    const auto add=[&](float x,float z,float w,float d){
        AssetObject o;o.id=id++;o.name="Reference clinic continuous upper fascia";
        o.position={x,2.95F,z};o.dimensions={w,.78F,d};o.face_materials.fill(band_slot);
        document.objects.push_back(o);
    };
    add(0,2.223F,10.2F,.025F);add(0,-5.423F,10.2F,.025F);
    add(-5.123F,-1.6F,.025F,7.4F);add(5.123F,-1.6F,.025F,7.4F);
    (void)distant;
}
}
