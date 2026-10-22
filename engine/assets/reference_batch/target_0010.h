#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <cstdint>
namespace metroplex::assets::reference_batch::target_0010 {
inline void apply(AssetDocument& document, bool distant) {
    // Frozen BATCH107 baseline only; runtime identity, mesh lettering and semantics remain intact.
    auto paint=[&](std::size_t slot,std::array<float,4> color,const char* texture) {
        if(slot>=document.materials.size())return;
        auto update=[&](AssetMaterialSlot& m){m.base_color=color;if(texture)m.texture=texture;};
        update(document.materials[slot]);
        for(auto& a:document.appearances)for(auto& v:a.overrides)if(v.slot==slot)update(v.material);
    };
    auto box=[&](const char* name,std::array<float,3> p,std::array<float,3> size,std::uint16_t mat){
        std::uint32_t id=0;for(const auto& o:document.objects)id=std::max(id,o.id);
        AssetObject o;o.id=id+1;o.name=name;o.position=p;o.dimensions=size;o.face_materials.fill(mat);
        document.objects.push_back(o);
    };

    paint(0,{.82F,.81F,.76F,1.F},nullptr);
    paint(1,{.66F,.63F,.59F,1.F},nullptr);
    paint(3,{.30F,.32F,.32F,1.F},nullptr);
    // The baseline timber overlays contradict the reference's pale ceramic waist.
    paint(17,{.79F,.76F,.67F,1.F},"");
    paint(21,{.08F,.40F,.25F,1.F},nullptr);
    for(auto& o:document.objects){
        if(o.name=="Reference vertical timber dado"){o.position[1]=.375F;o.dimensions[2]=.45F;}
        if(o.name=="Reference timber dado cap")o.position[1]=.61F;
        if(o.name=="Reference Koharu timber window waist"){o.position[1]=.365F;o.dimensions[2]=.38F;}
        if(o.name=="Reference Koharu sign coloured border"){
            // Narrow red perimeter rules. The green is a broad field in the wings.
            o.face_materials.fill(22);o.dimensions[0]=8.15F;
        }
    }
    // Keep imported alpha-mask Japanese lettering: do not map its whole atlas to a fascia.
    for(float x:{-2.77F,2.77F}){
        box("Batch107 Koharu green sign wing",{x,2.98F,3.772F},{2.36F,.27F,.012F},21);
    }
    if(distant)return;
    // Thin horizontal cladding joints visible on both side walls, no diagonal roof seams.
    for(float x:{-4.013F,4.013F})for(float y:{.85F,1.31F,1.77F,2.23F,2.69F}){
        box("Detail Batch107 Koharu siding joint",{x,y,-1.95F},{.012F,.012F,3.55F},24);
    }

}
}
