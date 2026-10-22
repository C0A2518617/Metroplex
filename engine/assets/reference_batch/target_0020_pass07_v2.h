#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <cmath>
namespace metroplex::assets::reference_priority_pass07_v2::target_0020 {
inline void apply(AssetDocument& document,bool distant) {
    (void)distant;
    if(document.name!="Metro Foundry" || document.materials.size()!=25U) return;
    if(std::any_of(document.objects.begin(),document.objects.end(),[](const AssetObject& o){return o.name.starts_with("Detail Pass07 foundry");}))return;
    if(document.objects.size()+8U>512U)return;
    // Require the exact existing board/cross before any modification; partial/wrong inputs fail closed.
    const auto near_equal=[](float a,float b){return std::abs(a-b)<.00002F;};
    AssetObject* plate=nullptr;AssetObject* vertical=nullptr;AssetObject* horizontal=nullptr;
    unsigned found=0U;
    for(auto& o:document.objects){
        if(o.name=="Foundry reference enamel safety notice beside loading jamb"){plate=&o;++found;}
        if(o.name=="Foundry reference safety cross vertical"){vertical=&o;++found;}
        if(o.name=="Foundry reference safety cross horizontal"){horizontal=&o;++found;}
    }
    if(found!=3U||!plate||!vertical||!horizontal)return;
    if(plate->kind!=AssetObjectKind::Box||vertical->kind!=AssetObjectKind::Box||horizontal->kind!=AssetObjectKind::Box)return;
    if(!near_equal(plate->position[0],.08F)||!near_equal(plate->position[1],2.68F)||!near_equal(plate->position[2],7.65F)||
       !near_equal(plate->dimensions[0],.92F)||!near_equal(plate->dimensions[1],.73F)||!near_equal(plate->dimensions[2],.045F))return;
    if(!near_equal(vertical->position[0],.08F)||!near_equal(vertical->position[1],2.83F)||
       !near_equal(horizontal->position[0],.08F)||!near_equal(horizontal->position[1],2.83F)||
       !near_equal(vertical->dimensions[0],.075F)||!near_equal(vertical->dimensions[1],.28F)||
       !near_equal(horizontal->dimensions[0],.28F)||!near_equal(horizontal->dimensions[1],.075F))return;
    vertical->dimensions[0]=.09F;vertical->dimensions[1]=.34F;
    horizontal->dimensions[0]=.34F;horizontal->dimensions[1]=.09F;
    std::uint32_t next_id=1U;
    for(const auto& o:document.objects)next_id=std::max(next_id,o.id+1U);
    const auto add=[&](const char* label,std::array<float,3> position,std::array<float,3> dimensions)->AssetObject& {
        AssetObject o;o.id=next_id++;o.name=label;o.position=position;o.dimensions=dimensions;
        o.face_materials.fill(10U);document.objects.push_back(o);return document.objects.back();
    };
    // Reference green open boundary, confined to existing side/rear curb footprints.
    // The whole front edge and all process/vehicle/personnel approaches stay unchanged.
    auto& side_posts=add("Detail Pass07 foundry boundary side posts",{-13.85F,.76F,-13.55F},{.065F,.96F,.065F});
    side_posts.array_count={2U,1U,10U};side_posts.array_spacing={27.7F,0,2.84F};
    auto& side_rails=add("Detail Pass07 foundry boundary open side rails",{-13.85F,.72F,-.75F},{.055F,.055F,25.8F});
    side_rails.array_count={2U,2U,1U};side_rails.array_spacing={27.7F,.43F,0};
    auto& rear_posts=add("Detail Pass07 foundry boundary rear posts",{-13.25F,.76F,-13.85F},{.065F,.96F,.065F});
    rear_posts.array_count={11U,1U,1U};rear_posts.array_spacing={2.65F,0,0};
    auto& rear_rails=add("Detail Pass07 foundry boundary open rear rails",{0,.72F,-13.85F},{27.2F,.055F,.055F});
    rear_rails.array_count={1U,2U,1U};rear_rails.array_spacing={0,.43F,0};
    // Four crisp dark-steel strips remain INSIDE the old board outline x[-.38,.54], y[2.315,3.045].
    // Their back face z7.677 clears the old enamel face7.6725; no coplanar overlay.
    const auto trim=[&](const char* label,std::array<float,3> position,std::array<float,3> dimensions){
        auto& o=add(label,position,dimensions);o.face_materials.fill(3U);
    };
    trim("Detail Pass07 foundry safety board inset top trim",{.08F,3.0325F,7.686F},{.92F,.025F,.018F});
    trim("Detail Pass07 foundry safety board inset bottom trim",{.08F,2.3275F,7.686F},{.92F,.025F,.018F});
    trim("Detail Pass07 foundry safety board inset left trim",{-.3675F,2.68F,7.686F},{.025F,.68F,.018F});
    trim("Detail Pass07 foundry safety board inset right trim",{.5275F,2.68F,7.686F},{.025F,.68F,.018F});

}
}
