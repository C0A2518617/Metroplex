#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0085_pre_pass05 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.name!="Prepared Food Factory" || document.id.words!=std::array<std::uint32_t,4>{0x41424c9aU,0x47524f57U,0x0034254aU,0x820e0504U}) return;
    if(document.materials.size()<19) return;
    auto finish=[](AssetMaterialSlot& m,std::array<float,4> c){m.texture.clear();m.base_color=c;m.emission=0.0F;m.roughness=.82F;};
    auto box=[&](const char* name,std::array<float,3> p,std::array<float,3> d,std::uint16_t mat)->AssetObject& {
        AssetObject o; o.id=1; for(const auto& a:document.objects)o.id=std::max(o.id,a.id+1);
        o.name=name;o.position=p;o.dimensions=d;o.face_materials.fill(mat);document.objects.push_back(o);return document.objects.back();
    };
    finish(document.materials[0],{.69F,.66F,.60F,1});
    const auto batch_original_roof_texture=document.materials[1].texture;
    finish(document.materials[1],{.43F,.44F,.43F,1});
    document.materials[1].texture=batch_original_roof_texture;
    finish(document.materials[6],{.31F,.46F,.55F,1});
    for(auto& a:document.appearances)for(auto& o:a.overrides)
        if(o.slot==0)finish(o.material,{.69F,.66F,.60F,1});
    const auto plinth=static_cast<std::uint16_t>(document.materials.size());
    auto p=document.materials[2];p.name="Reference food factory charcoal plinth";finish(p,{.19F,.21F,.23F,1});document.materials.push_back(p);
    const auto canopy=static_cast<std::uint16_t>(document.materials.size());
    auto c=document.materials[2];c.name="Reference food factory brown entrance hood";finish(c,{.34F,.31F,.26F,1});document.materials.push_back(c);
    for(auto& o:document.objects){
        if(o.name=="Clean blue upper factory fascia" || o.name=="Continuous blue side fascia" || o.name=="Continuous blue rear fascia"){
            o.position[1]=7.10F;o.dimensions[1]=.52F;
        }
        if(o.name.find("Roof perimeter")==0)o.face_materials.fill(6);
        if(o.name=="Supported loading canopy roof")o.face_materials.fill(canopy);
    }
    // Plinth stops at the exact loading and staff door jambs, so thresholds remain clear.
    box("Reference food left plinth",{-9.515F,.40F,-4.8F},{.035F,.80F,11.6F},plinth);
    box("Reference food right plinth",{9.515F,.40F,-4.8F},{.035F,.80F,11.6F},plinth);
    box("Reference food rear plinth",{0,.40F,-10.615F},{19,.80F,.035F},plinth);
    box("Reference food front west plinth",{-8.10F,.40F,1.015F},{2.80F,.80F,.035F},plinth);
    box("Reference food front middle plinth",{1.375F,.40F,1.015F},{9.75F,.80F,.035F},plinth);
    box("Reference food front east plinth",{8.425F,.40F,1.015F},{2.15F,.80F,.035F},plinth);
    (void)distant;

}
}
