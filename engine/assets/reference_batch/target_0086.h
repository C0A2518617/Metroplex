#pragma once
#include "engine/assets/asset_builder.h"
#include "engine/assets/commercial_reference_geometry.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0086 {
inline void apply(AssetDocument& document,bool distant) {
    // Receives the frozen B-current near/far document, never another candidate.
    auto finish=[](AssetMaterialSlot& m,std::array<float,4> color) {
        m.texture.clear();m.base_color=color;m.roughness=.82F;m.reflectivity=.03F;
    };
    if(document.name!="Refrigerated Distribution Depot" || document.materials.size()<20)return;
    finish(document.materials[0],{.80F,.80F,.75F,1});
    for(auto& a:document.appearances)for(auto& o:a.overrides)if(o.slot==0)
        finish(o.material,a.id=="warm"?std::array<float,4>{.82F,.80F,.73F,1}:a.id=="mineral"?std::array<float,4>{.77F,.80F,.77F,1}:std::array<float,4>{.80F,.80F,.75F,1});
    const auto batch_original_roof_texture=document.materials[1].texture;
    finish(document.materials[1],{.43F,.46F,.46F,1});
    document.materials[1].texture=batch_original_roof_texture;
    // Reference has a pale concrete manoeuvring yard, not black asphalt.
    document.materials[5].texture="concrete001";document.materials[5].base_color={.68F,.69F,.65F,1};
    const auto seam=static_cast<std::uint16_t>(document.materials.size());
    AssetMaterialSlot m;m.name="Reference 0086 low contrast insulated panel joints";m.base_color={.66F,.68F,.65F,1};m.roughness=.84F;document.materials.push_back(m);
    const auto fold=static_cast<std::uint16_t>(document.materials.size());
    m.name="Reference 0086 galvanized roof fold";m.base_color={.54F,.57F,.56F,1};document.materials.push_back(m);
    for(auto& o:document.objects){
        if(o.name=="Warehouse office Japanese company nameplate"){
            o.position={-2.F,6.82F,1.14F};o.dimensions={10.F,1.45F,.065F};
        }
        if(o.name=="Side wall expressed cladding seam"){
            const bool hall=o.position[1]>4.F;
            const bool left=hall?o.position[0]<0.F:o.position[0]<11.F;
            o.position[0]=hall?(left?-11.005F:7.005F):(left?8.995F:12.805F);
            o.face_materials.fill(seam);
            if(!distant){o.array_count={1,1,hall?42U:18U};o.array_spacing={0,0,.30F};o.dimensions[2]=.020F;}
            commercial_reference_geometry::shallow_panel(o,left?2:3);
        }
    }
    if(distant)return;
    std::uint32_t next=1;for(const auto& o:document.objects)next=std::max(next,o.id+1);
    auto box=[&](const char* name,std::array<float,3> p,std::array<float,3> size,std::uint16_t mat)->AssetObject&{
        AssetObject o;o.id=next++;o.name=name;o.position=p;o.dimensions=size;o.face_materials.fill(mat);document.objects.push_back(o);return document.objects.back();
    };
    auto& roof=box("Reference 0086 main roof longitudinal folds",{-10.85F,8.61F,-5.6F},{.022F,.01F,13.05F},fold);
    roof.kind=AssetObjectKind::Plane;roof.array_count={60,1,1};roof.array_spacing={.30F,0,0};
    auto& laps=box("Reference 0086 main roof broad sheet lap courses",{-2.F,8.615F,-8.9F},{17.70F,.01F,.016F},fold);
    laps.kind=AssetObjectKind::Plane;laps.array_count={1,1,3};laps.array_spacing={0,0,4.2F};
    auto& office=box("Reference 0086 office roof longitudinal folds",{9.18F,3.26F,-2.F},{.022F,.01F,5.8F},fold);
    office.kind=AssetObjectKind::Plane;office.array_count={12,1,1};office.array_spacing={.30F,0,0};
    auto& canopy=box("Reference 0086 canopy drainage folds",{-9.55F,5.08F,2.15F},{.025F,.01F,2.46F},fold);
    canopy.kind=AssetObjectKind::Plane;canopy.array_count={43,1,1};canopy.array_spacing={.292F,0,0};
    for(const auto& span:std::array<std::array<float,4>,4>{{{-10.80F,2.575F,3.10F,9},{-4.80F,2.575F,3.10F,10},{1.50F,2.575F,3.10F,18},{-10.80F,6.275F,4.18F,59}}}){
        auto& joint=box("Reference 0086 front insulated panel joints",{span[0],span[1],1.009F},{.018F,span[2],.018F},seam);
        joint.array_count={static_cast<std::uint32_t>(span[3]),1,1};joint.array_spacing={.30F,0,0};commercial_reference_geometry::shallow_panel(joint);
    }

    // Pass05 bounded reference detail.
    if(document.objects.size()+9U>512U)return;
    for(auto& item:document.objects)if(item.name=="Side wall expressed cladding seam" && item.position[0]<-10.F){
        item.array_count={1U,1U,64U};item.array_spacing={0,0,.20F};item.dimensions[2]=.012F;
    }
    auto& frame_h=box("Detail Pass05 depot company board silver horizontal border",{-2.F,7.57F,1.182F},{10.12F,.05F,.04F},3);
    frame_h.array_count={1U,2U,1U};frame_h.array_spacing={0,-1.5F,0};
    auto& frame_v=box("Detail Pass05 depot company board silver vertical border",{-7.04F,6.82F,1.182F},{.05F,1.5F,.04F},3);
    frame_v.array_count={2U,1U,1U};frame_v.array_spacing={10.08F,0,0};
    auto& trim=box("Detail Pass05 depot front corner folded metal trim",{-10.91F,4.70F,1.033F},{.11F,7.37F,.065F},3);
    trim.array_count={2U,1U,1U};trim.array_spacing={17.82F,0,0};
    auto& awning=box("Detail Pass05 depot staff hood drainage ribs",{9.27F,2.598F,1.45F},{.025F,.018F,1.08F},6);
    awning.array_count={10U,1U,1U};awning.array_spacing={.16F,0,0};

}
}
