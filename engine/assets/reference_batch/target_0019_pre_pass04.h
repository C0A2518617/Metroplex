#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0019_pre_pass04 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.name!="Freight Processing" || document.id.words!=std::array<std::uint32_t,4>{0x41424c58U,0x47524f57U,0x35e6c398U,0x820e0504U}) return;
    if(document.materials.size()<20) return;
    auto finish=[](AssetMaterialSlot& m,std::array<float,4> c){m.texture.clear();m.base_color=c;m.emission=0.0F;m.roughness=.82F;};
    auto box=[&](const char* name,std::array<float,3> p,std::array<float,3> d,std::uint16_t mat)->AssetObject& {
        AssetObject o; o.id=1; for(const auto& a:document.objects)o.id=std::max(o.id,a.id+1);
        o.name=name;o.position=p;o.dimensions=d;o.face_materials.fill(mat);document.objects.push_back(o);return document.objects.back();
    };
    // Flat albedo replaces the blue-grey texture multiplier; illumination is untouched.
    finish(document.materials[0],{.80F,.78F,.69F,1});
    const auto batch_original_roof_texture=document.materials[1].texture;
    finish(document.materials[1],{.78F,.76F,.68F,1});
    document.materials[1].texture=batch_original_roof_texture;
    finish(document.materials[2],{.58F,.60F,.59F,1});
    for(auto& a:document.appearances) for(auto& o:a.overrides)
        if(o.slot==0) finish(o.material,{.80F,.78F,.69F,1});
    // Split the opaque upper front band: the three loading apertures remain untouched.
    for(auto& o:document.objects) if(o.name=="Aperture wall pier or spandrel" && o.position[2]>-.2F && o.position[2]<0 && o.dimensions[0]>18 && o.position[1]>5) {
        o.position[1]=4.75F;o.dimensions[1]=1.20F;
    }
    box("Reference freight clerestory recessed glazing",{-2,5.95F,-.11F},{18.56F,1.20F,.045F},3);
    box("Reference freight clerestory upper weather band",{-2,6.625F,-.11F},{19,.15F,.22F},0);
    for(float y:{5.35F,6.55F})box("Reference freight clerestory rail",{-2,y,.015F},{18.7F,.055F,.07F},2);
    if(!distant){
        auto& m=box("Reference freight clerestory sash array",{-11.28F,5.95F,.015F},{.05F,1.20F,.07F},2);
        m.array_count[0]=17;m.array_spacing[0]=1.16F;
        // Geometry follows each existing roof slope. Sparse seams are omitted at distance.
        for(int side:{-1,1})for(int i=0;i<18;++i){
            const float dx=.27F+.54F*float(i);
            auto& r=box("Reference freight roof standing seam",{-2+float(side)*dx,7.48F-.072F*dx,-6},{.028F,.035F,12.42F},1);
            r.kind=AssetObjectKind::Plane;r.dimensions[1]=.01F;
            r.rotation_degrees[2]=-float(side)*4.11912775F;
        }
    }

}
}
