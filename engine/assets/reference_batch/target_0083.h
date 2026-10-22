#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <cmath>
namespace metroplex::assets::reference_batch::target_0083 {
inline void apply(AssetDocument& d,bool distant){
    if(d.materials.size()<17)return;
    // Keep both original appearance palettes and their weights; apply the same gentle
    // plaster adjustment to each override instead of leaving the reference override stale.
    const auto plaster=[](AssetMaterialSlot& m){m.base_color[1]=std::min(1.F,m.base_color[1]+.03F);m.base_color[2]=std::min(1.F,m.base_color[2]+.08F);m.texture_scale_m=2.6F;};
    const auto stain=[](AssetMaterialSlot& m){m.base_color[1]=std::min(1.F,m.base_color[1]+.03F);m.base_color[2]=std::min(1.F,m.base_color[2]+.06F);};
    plaster(d.materials[0]);stain(d.materials[11]);
    for(auto& a:d.appearances)for(auto& o:a.overrides){if(o.slot==0)plaster(o.material);if(o.slot==11)stain(o.material);}
    d.materials[2].base_color={.40F,.205F,.145F,1};d.materials[2].roughness=.88F;d.materials[2].reflectivity=.02F;
    d.materials[14].base_color={.44F,.25F,.18F,1};
    // Preserve the low pitched clay roof. Narrow ribs make overlap courses read first.
    for(auto& o:d.objects)if(o.name=="Domestic clay tile raised roll"){o.dimensions[1]=.027F;o.dimensions[2]=.026F;}
    // Pack exact parallel repeated roof ribs into two Z arrays; same expanded geometry.
    std::vector<std::uint32_t> erase;
    for(float side:{-1.F,1.F}){
        std::vector<std::size_t> indices;
        for(std::size_t i=0;i<d.objects.size();++i)if(d.objects[i].name=="Domestic clay tile raised roll"&&d.objects[i].position[0]*side>0)indices.push_back(i);
        std::sort(indices.begin(),indices.end(),[&](auto a,auto b){return d.objects[a].position[2]<d.objects[b].position[2];});
        if(indices.size()<2)continue;
        auto& first=d.objects[indices[0]];const float step=d.objects[indices[1]].position[2]-first.position[2];bool exact=step>0;
        for(std::size_t j=1;j<indices.size();++j){const auto& o=d.objects[indices[j]];
            exact=exact&&o.kind==first.kind&&o.dimensions==first.dimensions&&o.rotation_degrees==first.rotation_degrees&&o.face_materials==first.face_materials&&o.array_count==std::array<std::uint32_t,3>{1,1,1}&&
                std::abs(o.position[0]-first.position[0])<.00001F&&std::abs(o.position[1]-first.position[1])<.00001F&&std::abs(o.position[2]-(first.position[2]+float(j)*step))<.00001F;
        }
        if(exact){first.array_count[2]=static_cast<std::uint32_t>(indices.size());first.array_spacing[2]=step;
            for(std::size_t j=1;j<indices.size();++j)erase.push_back(d.objects[indices[j]].id);}
    }
    std::erase_if(d.objects,[&](const AssetObject& o){return std::find(erase.begin(),erase.end(),o.id)!=erase.end();});
    const auto board=static_cast<std::uint16_t>(d.materials.size());auto m=d.materials[6];m.name="Ochre workshop vertical timber nameboard";m.base_color={.43F,.31F,.22F,1};d.materials.push_back(m);
    for(auto& a:d.appearances){auto copy=a.overrides;for(auto o:copy)if(o.slot==6){o.slot=board;o.material.name=m.name;a.overrides.push_back(o);}}
    std::uint32_t id=0;for(const auto& o:d.objects)id=std::max(id,o.id);
    const auto box=[&](const char* n,std::array<float,3> p,std::array<float,3> size,std::uint16_t mat)->AssetObject&{
        AssetObject o;o.id=++id;o.name=n;o.position=p;o.dimensions=size;o.face_materials.fill(mat);d.objects.push_back(o);return d.objects.back();};
    box("Ochre workshop left timber nameboard",{.19F,1.48F,2.84F},{.38F,1.02F,.05F},board);
    box("Ochre workshop right timber nameboard",{2.38F,1.48F,2.84F},{.30F,.86F,.05F},board);
    if(!distant){auto& moss=box("Domestic workshop planter rounded foliage",{2.75F,.56F,3.31F},{.48F,.47F,.40F},16);moss.kind=AssetObjectKind::Sphere;moss.segments=8;}
    // Keep accordion gate folded: the original 2.6m+ vehicle opening is functional.
    // Reference generated closed-gate state does not authorize blocking that clearance.
}
}
