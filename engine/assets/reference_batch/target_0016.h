#pragma once
#include "engine/assets/asset_builder.h"
#include "engine/assets/commercial_reference_geometry.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0016 {
inline void apply_previous(AssetDocument& document,bool distant) {
    // Receives the frozen B-current near/far document, never another candidate.
    auto finish=[](AssetMaterialSlot& m,std::array<float,4> color) {
        m.texture.clear();m.base_color=color;m.roughness=.82F;m.reflectivity=.03F;
    };
    if(document.materials.size()<18)return;
    if(document.name!="Light Fabrication")return;
    finish(document.materials[0],{.69F,.72F,.71F,1});
    // Preserve named palette variants while removing the bluegrey texture multiplier.
    for(auto& appearance:document.appearances)for(auto& o:appearance.overrides)
        if(o.slot==0){finish(o.material,
            appearance.id=="warm"?std::array<float,4>{.72F,.72F,.68F,1}:appearance.id=="mineral"?std::array<float,4>{.67F,.72F,.72F,1}:std::array<float,4>{.69F,.72F,.71F,1});}
    const auto batch_original_roof_texture=document.materials[1].texture;
    finish(document.materials[1],{.38F,.41F,.43F,1});
    document.materials[1].texture=batch_original_roof_texture;
    document.materials[2].base_color={.64F,.67F,.67F,1};
    const auto seam=static_cast<std::uint16_t>(document.materials.size());
    AssetMaterialSlot rib;rib.name="Reference 0016 galvanized standing seam";rib.base_color={.47F,.50F,.51F,1};rib.roughness=.80F;
    document.materials.push_back(rib);
    const auto canopy=static_cast<std::uint16_t>(document.materials.size());
    rib.name="Reference 0016 muted blue entrance awning";rib.base_color={.29F,.39F,.49F,1};document.materials.push_back(rib);
    for(auto& o:document.objects){
        if(o.name=="Supported entrance metal canopy")o.face_materials.fill(canopy);
        if(o.name=="Fabrication Japanese company plate"){
            // Keep the existing registered print; improve fascia hierarchy only.
            o.position={-.9F,4.35F,2.40F};o.dimensions={5.F,.65F,.06F};
        }
    }
    if(distant)return;
    std::uint32_t next=1;for(const auto& o:document.objects)next=std::max(next,o.id+1);
    auto box=[&](const char* name,std::array<float,3> p,std::array<float,3> size,std::uint16_t m)->AssetObject&{
        AssetObject o;o.id=next++;o.name=name;o.position=p;o.dimensions=size;o.face_materials.fill(m);document.objects.push_back(o);return document.objects.back();
    };
    // Surface strips follow the fall of each roof, avoiding world-axis roof UV seams.
    for(float side:{-1.F,1.F}){
        auto& s=box("Reference 0016 roof fall corrugation",{side*3.085F,4.697F,-7.70F},{6.29F,.01F,.028F},seam);
        s.kind=AssetObjectKind::Plane;s.rotation_degrees[2]=-side*11.4527254F;
        s.array_count={1,1,35};s.array_spacing={0,0,.294F};
        // Only the uninterrupted lower side cladding is ribbed: windows remain clear.
        auto& wall=box("Reference 0016 lower side fine zinc seams",{side*5.915F,1.16F,-7.3F},{.018F,2.10F,.025F},seam);
        wall.array_count={1,1,38};wall.array_spacing={0,0,.248F};
        commercial_reference_geometry::shallow_panel(wall,side<0?2:3);
    }
    for(const auto& span:std::array<std::array<float,3>,3>{{{-5.72F,2.1F,11},{1.38F,2.1F,10},{5.24F,2.1F,3}}}){
        auto& s=box("Reference 0016 front zinc fine seams",{span[0],1.16F,2.348F},{.018F,span[1],.02F},seam);
        s.array_count={static_cast<std::uint32_t>(span[2]),1,1};s.array_spacing={.248F,0,0};commercial_reference_geometry::shallow_panel(s);
    }
    // No closed shutter or safety props across the functional open loading aperture.

}

inline void apply(AssetDocument& document,bool distant) {
    if(document.materials.size()<18U)return;
    apply_previous(document,distant);
    if(document.name!="Light Fabrication")return;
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

    const auto white=detail_material("Fabrication reference safety enamel",{.86F,.86F,.80F,1});
    const auto green=detail_material("Fabrication reference safety cross green",{.08F,.39F,.24F,1});
    const auto wood=detail_material("Fabrication reference unlettered timber plaque",{.68F,.53F,.34F,1},"japan_house_refine_door_oak_v01");
    const auto oxide=detail_material("Fabrication reference restrained roof seam oxide",{.35F,.24F,.19F,1});
    document.materials[oxide].roughness=.70F; // Oxidised metal/enamel: avoid the existing untextured-brown bark predicate.
    // Both plaques sit on intact wall piers, outside the sliding staff and loading apertures.
    detail_box("Fabrication reference staff safety panel",{5.16F,1.91F,2.40F},{.48F,.58F,.035F},white);
    detail_box("Fabrication reference safety cross vertical",{5.16F,1.99F,2.425F},{.075F,.29F,.012F},green);
    detail_box("Fabrication reference safety cross horizontal",{5.16F,1.99F,2.426F},{.29F,.075F,.012F},green);
    detail_box("Fabrication reference timber name plaque without guessed lettering",{-3.87F,2.54F,2.40F},{.31F,1.05F,.04F},wood);
    if(!distant)for(float side:{-1.F,1.F}){
        auto& rust=detail_box("Fabrication reference sparse oxide at roof lap seams",{side*3.085F,4.706F,-6.85F},{6.27F,.01F,.016F},oxide);
        rust.kind=AssetObjectKind::Plane;rust.rotation_degrees[2]=-side*11.4527254F;
        rust.array_count={1,1,4};rust.array_spacing={0,0,2.36F};
    }

    document.objects.insert(document.objects.end(),details.begin(),details.end());
}

}
