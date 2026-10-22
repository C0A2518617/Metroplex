#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0085_pass05_v1 {
inline void apply_previous(AssetDocument& document,bool distant) {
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

inline void apply(AssetDocument& document,bool distant) {
    if(document.materials.size()<19U)return;
    if(document.id.words!=std::array<std::uint32_t,4>{0x41424c9aU,0x47524f57U,0x0034254aU,0x820e0504U})return;
    apply_previous(document,distant);
    if(document.name!="Prepared Food Factory")return;
    // Pass05: reference-visible details, preserving the original openings and night materials.
    auto detail_material=[&](const char* name,std::array<float,4> color,const char* texture=""){
        AssetMaterialSlot m;m.name=name;m.base_color=color;m.texture=texture;
        m.roughness=.88F;m.reflectivity=.02F;m.emission=0.F;m.texture_scale_m=1.F;
        const auto slot=static_cast<std::uint16_t>(document.materials.size());document.materials.push_back(m);return slot;
    };
    std::uint32_t detail_id=1;for(const auto& o:document.objects)detail_id=std::max(detail_id,o.id+1);
    std::vector<AssetObject> details;
    auto detail_box=[&](const char* name,std::array<float,3> p,std::array<float,3> size,std::uint16_t m)->AssetObject&{
        AssetObject o;o.id=detail_id++;o.name=name;o.position=p;o.dimensions=size;o.face_materials.fill(m);details.push_back(o);return details.back();
    };

    const auto navy=detail_material("Food reference navy fabric entrance valance",{.10F,.16F,.24F,1});
    const auto wood=detail_material("Food reference timber trade plaque",{.74F,.58F,.37F,1},"japan_house_refine_door_oak_v01");
    const auto joint=detail_material("Food reference warm plaster panel joints",{.51F,.49F,.44F,1});
    auto plaster=[](AssetMaterialSlot& m){m.texture="wall_sprayed_plaster_smallshop_02";m.texture_scale_m=.45F;m.roughness=.91F;};
    plaster(document.materials[0]);document.materials[0].base_color={.88F,.84F,.76F,1};
    for(auto& a:document.appearances)for(auto& o:a.overrides)if(o.slot==0){plaster(o.material);o.material.base_color={.88F,.84F,.76F,1};}
    // The original loading aperture ends at y=3.50. Short fabric stays entirely above it.
    auto& cloth=detail_box("Food reference short split noren above clear loading aperture",{-6.35F,3.73F,1.20F},{.60F,.36F,.022F},navy);
    cloth.array_count={5,1,1};cloth.array_spacing={.625F,0,0};
    detail_box("Food reference unlettered wooden trade plaque",{-2.98F,2.65F,1.035F},{.38F,1.34F,.065F},wood);
    if(!distant){
        // Vertical seams are clipped to genuine front wall polygons, never the loading/staff portals.
        for(const auto& o:document.objects){
            if(o.name!="Aperture wall pier or spandrel")continue;
            const float left=o.position[0]-o.dimensions[0]*.5F,right=o.position[0]+o.dimensions[0]*.5F;
            for(int j=-5;j<=5;++j){float x=float(j)*1.85F;
                if(x>left+.035F&&x<right-.035F)detail_box("Food reference aperture clipped plaster panel seam",{x,o.position[1],1.008F},{.014F,o.dimensions[1]-.035F,.009F},joint);
            }
        }
    }

    document.objects.insert(document.objects.end(),details.begin(),details.end());
}

}
