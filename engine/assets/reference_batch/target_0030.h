#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <cmath>
namespace metroplex::assets::reference_batch::target_0030 {
inline void apply(AssetDocument& d,bool distant) {
    if(d.materials.size()<13)return;
    d.materials[0].base_color={.78F,.70F,.59F,1};d.materials[0].texture_scale_m=1.8F;
    d.materials[1].texture.clear();d.materials[1].base_color={.82F,.81F,.76F,1};
    d.materials[4].base_color={.27F,.33F,.34F,1};d.materials[4].reflectivity=.18F;
    d.materials[6].base_color={.58F,.59F,.58F,1};
    const auto clone=[&](std::uint16_t from,const char* name){
        auto slot=static_cast<std::uint16_t>(d.materials.size());auto m=d.materials[from];m.name=name;d.materials.push_back(m);
        for(auto& a:d.appearances){auto copy=a.overrides;for(auto o:copy)if(o.slot==from){o.slot=slot;o.material.name=name;a.overrides.push_back(o);}}return slot;
    };
    const auto panel=clone(1,"Terrace frosted balcony safety panel");
    d.materials[panel].base_color={.64F,.70F,.69F,1};d.materials[panel].roughness=.42F;
    const auto stone=clone(2,"Terrace ground entrance charcoal stone");
    d.materials[stone].base_color={.43F,.43F,.41F,1};
    // Reference has a vertical apartment stack. Keep the original lot/floors/back access,
    // extend only the recessed upper frontage to the existing ground-floor front line.
    const auto floor_at=[](float y,float first){return std::clamp(int(std::lround((y-first)/3.05F)),0,7);};
    for(auto& o:d.objects){const auto& n=o.name;
        if(n.find("[face +Z]")!=std::string::npos){o.position[2]+=std::clamp(std::round(5.2F-o.position[2]),0.F,7.F);}
        else if(n.find("[face -X]")!=std::string::npos || n.find("[face +X]")!=std::string::npos){
            const auto f=float(floor_at(o.position[1],1.68F));
            const float old_center=-.25F-f*.5F;const bool front_pier=o.position[2]>old_center;
            o.position[2]+=f*.5F;
            if(n.starts_with("Site facade "))o.dimensions[2]+=f;
            if(n=="Site dwelling opening pier [face -X]" || n=="Site dwelling opening pier [face +X]"){
                o.dimensions[2]+=f*.5F;o.position[2]+=(front_pier?1.F:-1.F)*f*.25F;
            }
            // Translate window assemblies intact: never stretch panes or sash thickness.
            if(o.array_count[2]>1)o.array_spacing[2]+=f;
        }
        if(n=="Site terrace continuous supported floor"){
            o.position[2]=-.25F;o.dimensions[2]=10.9F;
        }
        if(n=="Site terrace deep horizontal eave")o.position[2]=5.49F;
        const bool balcony=n=="Site balcony opaque guard" || n=="Domestic balcony top rail" || n=="Domestic guard rail supports" ||
            n=="Domestic emergency breakaway dwelling partition" || n=="Site grounded planter retaining bed" ||
            n=="Site planted soil" || n=="Site evergreen garden planting";
        if(balcony && o.position[1]>3.4F)o.position[2]+=float(floor_at(o.position[1],.99F));
        if(n=="Site cantilever balcony structural slab")o.position[2]+=float(floor_at(o.position[1],.335F));
        if(n=="Domestic terrace waterproof wearing surface" || n=="Domestic terrace side collector to rear rain stack"){
            const float f=float(floor_at(o.position[1],.44F));
            if(n=="Domestic terrace waterproof wearing surface")o.position[2]+=f;
            else {o.position[2]+=f*.5F;o.dimensions[2]+=f;}
        }
        if(n=="Site continuous waterproof roof"){o.position[2]=-.25F;o.dimensions[2]=11.06F;}
        if(n=="Site roof parapet side" || n=="Domestic waterproof coping return") {o.position[2]=-.25F;o.dimensions[2]+=7.F;}
        if((n=="Site roof parapet front rear" || n=="Domestic waterproof coping front rear") && o.position[2]>-3.F)o.position[2]+=7.F;
        if(n=="Site balcony opaque guard"){
            o.face_materials.fill(panel);o.position[1]+=.04F;o.dimensions[1]=.94F;
            if(o.dimensions[0]>10.F){o.dimensions[0]=2.45F;o.position[0]=-7.5F;o.array_count[0]=6;o.array_spacing[0]=2.52F;}
            else o.dimensions[0]=.045F;
            o.dimensions[2]=o.dimensions[2]>.5F?o.dimensions[2]:.045F;
        }
        if(n=="Domestic guard rail supports"){o.position[1]-=.43F;o.dimensions[1]=1.06F;}
        if(n=="Site terrace ground entry pier" || n=="Site terrace entry lintel")o.face_materials.fill(stone);
    }
    std::uint32_t id=0;for(const auto& o:d.objects)id=std::max(id,o.id);
    const auto box=[&](const char* n,std::array<float,3> p,std::array<float,3> size,std::uint16_t m,std::array<std::uint32_t,3> count=std::array<std::uint32_t,3>{1,1,1},std::array<float,3> spacing=std::array<float,3>{0,0,0}){
        AssetObject o;o.id=++id;o.name=n;o.position=p;o.dimensions=size;o.face_materials.fill(m);o.array_count=count;o.array_spacing=spacing;d.objects.push_back(o);
    };
    // Ground entrance stays accessible. Roof equipment is wholly inside the parapet.
    box("Terrace roof tank support deck",{3.8F,26.1F,-3.7F},{2.0F,.12F,1.8F},3);
    box("Terrace roof tank enamel body",{3.8F,27.0F,-3.7F},{1.5F,1.65F,1.4F},10);
    box("Terrace roof tank steel legs",{3.0F,25.6F,-4.4F},{.09F,1.0F,.09F},3,{2,1,2},{1.6F,0,1.4F});
    if(!distant){
        box("Domestic terrace tank bracing",{3.8F,25.6F,-4.4F},{1.7F,.065F,.065F},3,{1,1,2},{0,0,1.4F});
        box("Domestic terrace tank hatch",{3.8F,27.85F,-3.7F},{.48F,.06F,.48F},10);
    }
}
}
