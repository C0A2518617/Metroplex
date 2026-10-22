#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0019 {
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

    // Reference front roof sign: reuse the approved logistics identity unchanged.
    // Only +Z receives its artwork, as on the original office plate; edges stay metal.
    auto& roof_sign=box("Reference freight roof mounted logistics nameplate",{-2.F,8.15F,.20F},{6.4F,1.6F,.10F},2);
    roof_sign.face_materials[0]=19;
    for(float x:{-4.5F,.5F})
        box("Reference freight roof nameplate mounting post",{x,7.42F,.16F},{.075F,.40F,.09F},2);

    // The original reference shows two paired high windows on the left wall.
    // Use the existing nonemissive glazing without touching photographic interiors.
    for(float z:{-8.8F,-3.2F}) {
        box("Reference freight left high window glazing",{-11.53F,5.F,z},{.045F,1.F,1.86F},3);
        for(float y:{4.47F,5.53F})
            box("Reference freight left high window horizontal frame",{-11.565F,y,z},{.085F,.065F,2.F},2);
        for(float dz:{-1.F,0.F,1.F})
            box("Reference freight left high window stile",{-11.565F,5.F,z+dz},{.085F,1.12F,.055F},2);
    }
    if(!distant) {
        // Pale vertical folded wall ribs: restrict front ribs to existing solid piers.
        // No component is inserted across a loading opening or the staff route.
        for(float x:{-10.6F,-5.F,1.F,6.6F}) {
            const float width=(x==-5.F || x==1.F)?2.6F:1.8F;
            for(float dx=-width*.5F+.15F;dx<width*.5F;dx+=.30F)
                box("Reference freight front pier corrugation",{x+dx,2.64F,.035F},{.022F,2.98F,.035F},0);
        }
        for(int i=0;i<27;++i) {
            const float z=-11.75F+.44F*float(i);
            const bool at_window=(z>-9.88F && z<-7.72F)||(z>-4.28F && z<-2.12F);
            if(at_window) {
                box("Reference freight side rib below high window",{-11.525F,2.75F,z},{.035F,3.36F,.022F},0);
                box("Reference freight side rib above high window",{-11.525F,6.10F,z},{.035F,1.02F,.022F},0);
            } else box("Reference freight side corrugation",{-11.525F,3.85F,z},{.035F,5.52F,.022F},0);
        }
        auto& canopy_ribs=box("Reference freight canopy narrow raised folds",{-11.55F,5.04F,1.98F},{.026F,.035F,3.96F},2);
        canopy_ribs.array_count[0]=45;canopy_ribs.array_spacing[0]=.435F;
        auto& hood_ribs=box("Reference freight office hood raised folds",{10.19F,2.608F,1.45F},{.025F,.032F,1.07F},6);
        hood_ribs.array_count[0]=8;hood_ribs.array_spacing[0]=.20F;
    }

}
}
