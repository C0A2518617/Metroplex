#pragma once
#include <algorithm>
#include "engine/assets/asset_builder.h"
namespace metroplex::assets::reference_batch::target_0018 {
inline void apply_previous(AssetDocument& document,bool distant) {
    if(document.name!="Assembly Works"||document.materials.size()<20) return;
    // Reference: pale green side, warm cream front, two contrasting roof bays.
    document.materials[0].texture.clear();
    document.materials[0].base_color={.65F,.70F,.66F,1};
    for(auto& appearance:document.appearances)for(auto& change:appearance.overrides)if(change.slot==0) {
        change.material.texture.clear();
        change.material.base_color[0]*=.65F/.76F;change.material.base_color[1]*=.70F/.78F;change.material.base_color[2]*=.66F/.76F;
    }
    
    document.materials[1].base_color={.24F,.33F,.39F,1};
    auto front=document.materials[0];front.name="Assembly reference cream front";
    front.base_color={.79F,.77F,.68F,1};
    const auto cream=static_cast<std::uint16_t>(document.materials.size());document.materials.push_back(front);
    auto pale=document.materials[1];pale.name="Assembly reference pale left roof";pale.base_color={.64F,.66F,.63F,1};
    const auto lightRoof=static_cast<std::uint16_t>(document.materials.size());document.materials.push_back(pale);
    auto rib=front;rib.name="Assembly reference subtle seam";rib.base_color={.47F,.52F,.50F,1};
    const auto seamMat=static_cast<std::uint16_t>(document.materials.size());document.materials.push_back(rib);
    std::uint32_t next=1;for(const auto& o:document.objects)if(o.id>=next)next=o.id+1;
    auto box=[&](const char* name,std::array<float,3> pos,std::array<float,3> dim,std::uint16_t mat)->AssetObject& {
        AssetObject o;o.id=next++;o.name=name;o.position=pos;o.dimensions=dim;o.face_materials.fill(mat);document.objects.push_back(o);return document.objects.back();
    };
    for(auto& o:document.objects) {
        if(o.name=="Rear site boundary plinth"||o.name=="Side site boundary plinth") {
            o.position[1]=.675F;o.dimensions[1]=1.35F;
        }
        if((o.name=="Aperture wall pier or spandrel"||o.name=="Gable end infill within roof pitch")&&o.position[2]>0) o.face_materials.fill(cream);
        if(o.name=="Pitched metal roof plane"&&o.position[0]<-2.1F)o.face_materials.fill(lightRoof);
        if(o.name=="Flat roof waterproof deck"||o.name=="Supported loading canopy roof")o.face_materials.fill(lightRoof);
        if(o.name=="Assembly door lintel identification panel") {
            o.position={-5.6F,5.42F,1.04F};o.dimensions={5.5F,1.0F,.10F};
        }
    }
    auto& plate=box("Assembly reference right company nameboard",{1.4F,5.42F,1.04F},{5.5F,1.0F,.10F},2);plate.face_materials[0]=19;
    if(distant)return;
    // Corrugations descend the roof slope: rotation matches each actual roof plane.
    for(float center:{-5.6F,1.4F})for(int side:{-1,1}) {
        auto& seam=box("Assembly reference downslope standing seams",{center+side*1.86F,6.222F,-10.95F},{3.99F,.01F,.025F},seamMat);
        seam.kind=AssetObjectKind::Plane;seam.rotation_degrees[2]=-side*21.29509F;seam.array_count={1,1,24};seam.array_spacing={0,0,.52F};
    }
    auto& ribs=box("Assembly reference left vertical corrugations",{-9.13F,2.7F,-10.70F},{.025F,.01F,5.26F},seamMat);
    ribs.kind=AssetObjectKind::Plane;ribs.rotation_degrees={90,270,0};
    ribs.array_count={1,1,31};ribs.array_spacing={0,0,.38F};
}

inline void apply(AssetDocument& document,bool distant) {
    if(document.materials.size()<20U)return;
    apply_previous(document,distant);
    if(document.name!="Assembly Works")return;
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

    const auto enamel=detail_material("Assembly reference enamel safety notice",{.86F,.86F,.79F,1});
    const auto green=detail_material("Assembly reference safety cross green",{.12F,.39F,.28F,1});
    const auto edge=detail_material("Assembly reference dark sign edge",{.34F,.37F,.34F,1});
    const auto oxide=detail_material("Assembly reference sparse roof lap oxide",{.39F,.28F,.22F,1});
    document.materials[oxide].roughness=.70F; // Oxidised metal/enamel: avoid the existing untextured-brown bark predicate.
    // Centre pier is the shared solid wall between the two existing 5m portals.
    detail_box("Assembly reference centre pier safety notice edge",{-2.10F,3.03F,1.15F},{.78F,.83F,.045F},edge);
    detail_box("Assembly reference centre pier safety notice face",{-2.10F,3.03F,1.18F},{.69F,.74F,.018F},enamel);
    detail_box("Assembly reference safety cross vertical",{-2.10F,3.14F,1.195F},{.075F,.32F,.012F},green);
    detail_box("Assembly reference safety cross horizontal",{-2.10F,3.14F,1.196F},{.32F,.075F,.012F},green);
    // Second white panel is vertically stacked rather than covering either loading opening.
    detail_box("Assembly reference lower centre pier unlettered notice",{-2.10F,2.14F,1.16F},{.65F,.63F,.035F},enamel);
    if(!distant)for(float bay:{-5.6F,1.4F})for(float side:{-1.F,1.F}){
        auto& rust=detail_box("Assembly reference fine oxide roof laps",{bay+side*1.86F,6.233F,-10.20F},{3.97F,.01F,.018F},oxide);
        rust.kind=AssetObjectKind::Plane;rust.rotation_degrees[2]=-side*21.295F;
        rust.array_count={1,1,3};rust.array_spacing={0,0,4.14F};
    }

    document.objects.insert(document.objects.end(),details.begin(),details.end());
}

}
