#pragma once
#include "engine/assets/asset_builder.h"
namespace metroplex::assets::reference_batch::target_0033 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.name!="Civic Market Terraces" || document.materials.size()<33U) return;
    // Local albedo corrections; preserve texture identity, emission and semantic names.
    const auto finish=[](AssetMaterialSlot& material,std::size_t slot) {
        switch(slot) {
        case 1U: material.base_color={0.38F,0.52F,0.41F,1.0F}; break;
        case 2U: material.base_color={0.59F,0.58F,0.54F,1.0F}; break;
        case 22U: material.base_color={0.62F,0.61F,0.54F,1.0F}; material.texture=""; break;
        default: break;
        }
    };
    for(std::size_t slot=0;slot<document.materials.size();++slot) finish(document.materials[slot],slot);
    for(auto& appearance:document.appearances)
        for(auto& entry:appearance.overrides) finish(entry.material,entry.slot);
    (void)distant;
    if(distant)return;
    // Snapshot the original proxies: new perimeter bars cannot recursively match themselves.
    const auto source_objects=document.objects;
    if(document.objects.size()+60U>512U)return;
    std::uint32_t detail_id=1U;
    for(const auto& o:document.objects) if(o.id>=detail_id) detail_id=o.id+1U;
    auto detail_box=[&](const char* label,std::array<float,3> p,std::array<float,3> size,std::uint16_t mat)->AssetObject& {
        AssetObject o;o.id=detail_id++;o.name=label;o.position=p;o.dimensions=size;o.face_materials.fill(mat);
        document.objects.push_back(o);return document.objects.back();
    };
    for(const auto& src:source_objects){
        if(src.name!="Restaurant room proxy [retail:task] [hours:extended]" || src.position[2]<0.F || src.rotation_degrees[1]!=0.F)continue;
        const float width=src.dimensions[0],height=src.dimensions[2];
        for(float sign:{-1.F,1.F}){
            auto& horizontal=detail_box("Detail Pass05 market upper thin window perimeter horizontal",{src.position[0],src.position[1]+sign*height*.5F,src.position[2]+.025F},{width+.08F,.06F,.045F},4);
            horizontal.array_count=src.array_count;horizontal.array_spacing=src.array_spacing;
            auto& vertical=detail_box("Detail Pass05 market upper thin window perimeter vertical",{src.position[0]+sign*width*.5F,src.position[1],src.position[2]+.025F},{.06F,height,.045F},4);
            vertical.array_count=src.array_count;vertical.array_spacing=src.array_spacing;
        }
    }
    for(const auto& src:source_objects){
        if(src.name!="Civic upper dining identity [hours:extended] face [retail:sign]" && src.name!="Civic market hall identity [hours:day] face [retail:sign]")continue;
        auto& edge=detail_box("Detail Pass05 market approved board thin perimeter",{src.position[0],src.position[1]+src.dimensions[1]*.5F+.035F,src.position[2]+.025F},{src.dimensions[0]+.14F,.055F,.045F},4);
        edge.array_count={1U,2U,1U};edge.array_spacing={0,-src.dimensions[1]-.07F,0};
        auto& stile=detail_box("Detail Pass05 market approved board edge returns",{src.position[0]-src.dimensions[0]*.5F-.045F,src.position[1],src.position[2]+.025F},{.055F,src.dimensions[1]+.12F,.045F},4);
        stile.array_count={2U,1U,1U};stile.array_spacing={src.dimensions[0]+.09F,0,0};
    }

}
}
