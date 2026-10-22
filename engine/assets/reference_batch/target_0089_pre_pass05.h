#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0089_pre_pass05 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.name!="Coatings Chemical Works" || document.id.words!=std::array<std::uint32_t,4>{0x41424c9eU,0x47524f57U,0x79120c2eU,0x820e0504U}) return;
    if(document.materials.size()<17) return;
    auto finish=[](AssetMaterialSlot& m,std::array<float,4> c){m.texture.clear();m.base_color=c;m.emission=0.0F;m.roughness=.82F;};
    auto box=[&](const char* name,std::array<float,3> p,std::array<float,3> d,std::uint16_t mat)->AssetObject& {
        AssetObject o; o.id=1; for(const auto& a:document.objects)o.id=std::max(o.id,a.id+1);
        o.name=name;o.position=p;o.dimensions=d;o.face_materials.fill(mat);document.objects.push_back(o);return document.objects.back();
    };
    // The visible side is painted metal; front/entry walls are warm exposed concrete.
    finish(document.materials[0],{.55F,.58F,.53F,1});
    const auto batch_original_roof_texture=document.materials[1].texture;
    finish(document.materials[1],{.52F,.54F,.51F,1});
    document.materials[1].texture=batch_original_roof_texture;
    for(auto& a:document.appearances)for(auto& o:a.overrides)
        if(o.slot==0)finish(o.material,{.55F,.58F,.53F,1});
    const auto front=static_cast<std::uint16_t>(document.materials.size());
    auto concrete=document.materials[0];concrete.name="Reference coatings exposed concrete facade";
    finish(concrete,{.74F,.72F,.67F,1});document.materials.push_back(concrete);
    for(auto& o:document.objects){
        // Preserve every genuine opening and all night/interior materials.
        const bool hall_front=o.position[2]>5.85F && o.position[2]<6.15F && o.rotation_degrees[1]==0;
        const bool office_front=o.position[2]>12.35F && o.position[2]<12.65F && o.rotation_degrees[1]==0;
        if((hall_front||office_front)&&o.name.find("Split industrial wall")==0)
            for(auto& mat:o.face_materials)if(mat==0)mat=front;
        // Flat weather decks must not carry a folded-metal roof image. Pitched shed remains same colour.
        if(o.name=="Supported folded metal hall roof" || o.name=="Supported office flat roof")
            o.face_materials.fill(1);
    }
    (void)box;(void)distant;

}
}
