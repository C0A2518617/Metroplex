#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0021_pass07 {
inline void apply(AssetDocument& d,bool distant){
    (void)distant;
    if(d.id.words!=std::array<std::uint32_t,4>{0x41424c5aU,0x47524f57U,0x7255b70aU,0x820e0504U}
       ||d.name!="Automated Plant"||d.materials.size()!=24U)return;
    const char* names[]={"Reference 0021 safety cross backboard","Reference 0021 green safety cross vertical","Reference 0021 green safety cross horizontal"};
    std::array<std::size_t,3> at{};
    for(std::size_t n=0;n<3;++n){std::size_t count=0;
        for(std::size_t i=0;i<d.objects.size();++i)if(d.objects[i].name==names[n]){at[n]=i;++count;}
        if(count!=1U)return;
    }
    if(d.objects[at[1]].dimensions!=std::array<float,3>{.10F,.34F,.012F}
       ||d.objects[at[2]].dimensions!=std::array<float,3>{.34F,.10F,.012F})return;
    if(d.materials[23].name!="Plant reference dark steel high-window sashes and fan guards")return;
    // Keep backboard outline exact: its top5.71 is only .01m below the sill.
    // Enlarged cross .42 high leaves .03m enamel at each end, no text guessed.
    d.objects[at[1]].dimensions={.14F,.42F,.012F};
    d.objects[at[2]].dimensions={.42F,.14F,.012F};
    std::uint32_t next=1U;for(const auto& o:d.objects)next=std::max(next,o.id+1U);
    auto trim=[&](const char* name,std::array<float,3> p,std::array<float,3> size){
        AssetObject o;o.id=next++;o.name=name;o.position=p;o.dimensions=size;
        o.face_materials.fill(23U);d.objects.push_back(o);
    };
    // Crisp existing dark steel perimeter stays entirely WITHIN board bounds
    // x1.40..5.80/y5.23..5.71. Old glazing, opening, board and all mats exact.
    trim("Pass07 plant safety board upper trim",{3.6F,5.70F,4.716F},{4.4F,.02F,.012F});
    trim("Pass07 plant safety board lower trim",{3.6F,5.24F,4.716F},{4.4F,.02F,.012F});
    trim("Pass07 plant safety board left trim",{1.41F,5.47F,4.716F},{.02F,.44F,.012F});
    trim("Pass07 plant safety board right trim",{5.79F,5.47F,4.716F},{.02F,.44F,.012F});
}
}
