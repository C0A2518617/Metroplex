#pragma once
#include "engine/assets/asset_builder.h"
namespace metroplex::assets::reference_batch::target_0016_pass07 {
// Delta on the frozen pass06 Near or public Far, never the pristine factory.
inline void apply(AssetDocument& d, bool distant) {
    (void)distant;
    if(d.id.words!=std::array<std::uint32_t,4>{0x41424c55U,0x47524f57U,0x5b40566dU,0x820e0504U}
       ||d.name!="Light Fabrication"||d.materials.size()!=24U)return;
    const char* names[]={"Fabrication reference staff safety panel",
        "Fabrication reference safety cross vertical","Fabrication reference safety cross horizontal"};
    std::array<std::size_t,3> indices{};
    for(std::size_t n=0;n<3;++n){
        std::size_t count=0;
        for(std::size_t i=0;i<d.objects.size();++i)if(d.objects[i].name==names[n]){indices[n]=i;++count;}
        if(count!=1U||d.objects[indices[n]].position[0]!=5.16F)return;
    }
    // The open staff portal is x=4.05..5.15. The complete panel now occupies
    // x=5.32..5.80 on its solid 5.15..5.90 right pier, with no aperture overlap.
    for(auto i:indices)d.objects[i].position[0]=5.56F;
    // Timber plaque unchanged: diagonal darkening is consistent with the
    // adjacent canopy shadow; a material defect has not been established.
}
}
