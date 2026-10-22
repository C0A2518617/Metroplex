#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0022 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.id!=make_test_asset_uuid(0x47524F5741424C45ULL+22ULL))return;
    if(document.materials.size()<12U)return;
    // Local material changes precede LOD branching and preserve protected semantics.
    const auto finish=[](AssetMaterialSlot& m,std::uint16_t slot) {
        if(slot==0U){m.base_color={.86F,.82F,.72F,1};m.texture_scale_m=2.5F;}
        if(slot==1U){m.base_color={.40F,.49F,.60F,1};m.texture_scale_m=1.5F;}
        if(slot==2U){m.texture.clear();m.base_color={.63F,.66F,.70F,1};m.roughness=.88F;}
        if(slot==3U){m.base_color={.22F,.22F,.21F,1};}
        if(slot==4U){m.base_color={.46F,.49F,.51F,1};}
    };
    const auto original_materials=document.materials;
    for(std::uint16_t i=0;i<12U;++i)finish(document.materials[i],i);
    for(auto& a:document.appearances)for(auto& o:a.overrides){
        const auto before=o.material.base_color;finish(o.material,o.slot);
        if(o.slot<original_materials.size())for(std::size_t c=0;c<3;++c)
            o.material.base_color[c]=std::clamp(o.material.base_color[c]+before[c]-original_materials[o.slot].base_color[c],0.F,1.F);
    }
    auto wood=document.materials[9];
    wood.name="Reference lower storey side timber";
    wood.base_color={.32F,.25F,.20F,1};wood.roughness=.87F;wood.emission=0;
    const auto wood_slot=static_cast<std::uint16_t>(document.materials.size());
    document.materials.push_back(wood);
    for(auto& o:document.objects){
        // Structural piers/bands already have correct apertures. Change only their finish.
        if(o.position[1]>3.4F && o.position[1]<6.8F &&
           o.name.find("Exterior aperture")!=std::string::npos &&
           (o.rotation_degrees[1]>89.F && o.rotation_degrees[1]<271.F))
            for(auto& m:o.face_materials)if(m==0U)m=1U;
        if(o.position[1]<3.3F)for(auto& m:o.face_materials)if(m==1U)m=wood_slot;
    }
    // Remove the thirteen exposed seams from a reference-matched smooth flat deck.
    // The existing deck, coping, hatch and downpipes remain at identical positions.
    document.objects.erase(std::remove_if(document.objects.begin(),document.objects.end(),
        [](const AssetObject& o){return o.name=="Standing seam roof raised joints";}),document.objects.end());
    // Corresponding front plaster is fine-grained; lower side is brown board cladding.
    const auto surface=[&](std::uint16_t slot,const char* texture,float scale) {
        document.materials[slot].texture=texture;document.materials[slot].texture_scale_m=scale;
        for(auto& a:document.appearances)for(auto& v:a.overrides)if(v.slot==slot) {
            v.material.texture=texture;v.material.texture_scale_m=scale;
        }
    };
    surface(0,"wall_sprayed_plaster_smallshop_02",.45F);
    // Lower reference flank has vertical boards; retain its pre-cycle05 oak texture.
    (void)distant;
}
}
