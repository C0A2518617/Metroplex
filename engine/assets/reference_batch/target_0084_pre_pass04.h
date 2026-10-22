#pragma once
#include "engine/assets/asset_builder.h"
namespace metroplex::assets::reference_batch::target_0084_pre_pass04 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.name!="Sawtooth Textile Works"||document.materials.size()<18)return;
    // Neutral white lap texture provides horizontal joints, with weathered timber tint.
    document.materials[0].base_color={.56F,.49F,.40F,1};
    document.materials[0].texture_scale_m=2.4F;
    document.materials[1].base_color={.46F,.47F,.45F,1};
    document.materials[2].base_color={.30F,.29F,.26F,1};
    auto end=document.materials[1];end.name="Textile reference gray sawtooth end";end.base_color={.38F,.39F,.37F,1};
    const auto gray=static_cast<std::uint16_t>(document.materials.size());document.materials.push_back(end);
    auto glass=document.materials[3];glass.name="Textile reference dark northlight";glass.base_color={.12F,.15F,.16F,1};
    const auto north=static_cast<std::uint16_t>(document.materials.size());document.materials.push_back(glass);
    auto timber=document.materials[7];timber.texture.clear();timber.name="Textile reference sign timber";timber.base_color={.55F,.43F,.29F,1};
    const auto wood=static_cast<std::uint16_t>(document.materials.size());document.materials.push_back(timber);
    for(auto& appearance:document.appearances)for(auto& change:appearance.overrides)if(change.slot==0) {
        change.material.base_color[0]*=.56F/.79F;change.material.base_color[1]*=.49F/.76F;change.material.base_color[2]*=.40F/.65F;
    }
    for(auto& o:document.objects) {
        if(o.name=="Sawtooth end infill")o.face_materials.fill(gray);
        if(o.name=="Sawtooth vertical northlight glazing")o.face_materials.fill(north);
        if(o.name=="Supported entrance metal canopy"&&o.position[0]>0)o.face_materials.fill(wood);
        if(o.name=="Textile Japanese company plate") {o.position={-5.5F,3.64F,4.44F};o.dimensions={2.5F,.42F,.045F};}
    }
    std::uint32_t next=1;for(const auto& o:document.objects)if(o.id>=next)next=o.id+1;
    auto box=[&](const char* name,std::array<float,3> pos,std::array<float,3> dim,std::uint16_t mat)->AssetObject& {
        AssetObject o;o.id=next++;o.name=name;o.position=pos;o.dimensions=dim;o.face_materials.fill(mat);document.objects.push_back(o);return document.objects.back();
    };
    box("Textile reference timber nameboard awaiting reviewed lettering",{-5.5F,3.64F,4.38F},{2.5F,.42F,.10F},wood);
    if(distant)return;
    const auto source=document.objects;
    for(const auto& o:source) {
        if(o.name=="Sawtooth long rust-red metal roof plane") {
            auto& seam=box("Textile reference shallow downslope sheet joints",{o.position[0],o.position[1]+.095F,-8.45F},{4.70F,.01F,.022F},gray);
            seam.kind=AssetObjectKind::Plane;seam.rotation_degrees=o.rotation_degrees;
            seam.array_count={1,1,13};seam.array_spacing={0,0,1.05F};
        }
        if(o.name=="Recessed factory glazing"&&o.position[2]>4) {
            const float width=o.dimensions[0],height=o.dimensions[1];
            auto& vertical=box("Textile reference outward timber window lattice vertical",{o.position[0]-width*.25F,o.position[1],4.28F},{.032F,.01F,height},2);
            vertical.kind=AssetObjectKind::Plane;vertical.rotation_degrees[0]=90;vertical.array_count={3,1,1};vertical.array_spacing={width*.25F,0,0};
            auto& horizontal=box("Textile reference outward timber window lattice horizontal",{o.position[0],o.position[1]-height*.25F,4.282F},{width,.01F,.032F},2);
            horizontal.kind=AssetObjectKind::Plane;horizontal.rotation_degrees[0]=90;horizontal.array_count={1,3,1};horizontal.array_spacing={0,height*.25F,0};
        }
    }
}
}
