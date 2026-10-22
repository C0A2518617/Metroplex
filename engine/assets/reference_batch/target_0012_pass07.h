#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <cmath>
namespace metroplex::assets::reference_batch::target_0012_pass07 {
inline void apply(AssetDocument& d,bool distant){
    if(d.id.words!=std::array<std::uint32_t,4>{0x41424c51U,0x47524f57U,0xe2626f89U,0x820e0504U}
       ||d.name!="Minato Station Plaza"||d.materials.size()!=28U)return;
    // Preserve the existing Far slots exactly; Near-only finish relief
    // has no corresponding Far-owned sign rims or canopy in the frozen route.
    if(distant)return;
    for(const auto& o:d.objects)if(o.name=="Pass07 Minato folded canopy front lip")return;
    std::size_t rims=0,canopies=0;
    for(const auto& o:d.objects){
        if(o.name.find("Detail Pass04 Minato printed panel ")==0U)++rims;
        if(o.name=="Reference batch Minato navy storefront canopy")++canopies;
    }
    if(rims!=8U||canopies!=1U)return;
    // Existing four perimeter strips per sign family, never cover the print.
    // Their inner edge is held exact: add 0.01m outward width and 0.02m relief.
    for(auto& o:d.objects)if(o.name.find("Detail Pass04 Minato printed panel ")==0U){
        if(o.name.find("top rim")!=std::string::npos){o.position[1]+=.005F;o.dimensions[1]+=.01F;}
        if(o.name.find("bottom rim")!=std::string::npos){o.position[1]-=.005F;o.dimensions[1]+=.01F;}
        if(o.name.find("left rim")!=std::string::npos){o.position[0]-=.005F;o.dimensions[0]+=.01F;}
        if(o.name.find("right rim")!=std::string::npos){o.position[0]+=.005F;o.dimensions[0]+=.01F;}
        o.position[2]+=.01F;o.dimensions[2]+=.02F;
    }
    std::uint32_t next=1U;for(const auto& o:d.objects)next=std::max(next,o.id+1U);
    const float c=std::cos(7.F*.01745329252F),s=std::sin(7.F*.01745329252F);
    auto fold=[&](const char* name,float x,float localZ,std::array<float,3> size){
        AssetObject o;o.id=next++;o.name=name;o.rotation_degrees[0]=-7.F;
        o.position={x,2.9F-.07F*c+localZ*s,8.85F+.07F*s+localZ*c};
        o.dimensions=size;o.face_materials.fill(1U);d.objects.push_back(o);
    };
    // Small folded edges on the already-present navy canopy only. No header,
    // retail fixture, door leaf, task envelope, glass or sign identity changes.
    fold("Pass07 Minato folded canopy front lip",7.F,.84F,{10.10F,.10F,.035F});
    fold("Pass07 Minato folded canopy left return",1.97F,0.F,{.04F,.10F,1.70F});
    fold("Pass07 Minato folded canopy right return",12.03F,0.F,{.04F,.10F,1.70F});
}
}
