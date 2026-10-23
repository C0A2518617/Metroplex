#include "engine/graphics/lod_quality.h"
#include "engine/graphics/building_body_handoff.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <limits>
int main(){
    using namespace metroplex::graphics;
    const BuildingBodyProof compact{42,7,1,true};
    const BuildingProxyRange proxy{0,6,true};
    const auto owns=[&](BuildingBodyProof wanted,BuildingBodyProof resident,bool complete,int visual=3,int metro=2){
        return resident_building_body_owner(metro,visual,true,true,complete,true,true,
            proxy,6,{},wanted,resident);
    };
    assert(owns(compact,compact,true)); // Far must retain the ready Compact shell.
    assert(owns(compact,compact,true,4)); // facade subpixels must not erase the city
    assert(owns(compact,compact,true,4,3)); // City keeps the same resident skyline
    assert(!owns(compact,compact,true,4,4)); // regional aggregation remains bounded
    assert(!owns(compact,compact,true,4,0)); // close-view ownership is unchanged
    assert(!owns(compact,compact,true,5));
    assert(!owns(compact,compact,false));
    auto stale=compact;++stale.request;assert(!owns(compact,stale,true));
    auto coarse=compact;coarse.layer=4;
    assert(owns(coarse,coarse,true));
    assert(!owns(coarse,coarse,true,2)); // no coarse body at a closer band
    assert(!owns(compact,coarse,true));
    const LodQualityCertificate proof{1,2,3,4,true};
    assert(use_certified_lod(proof,1,2,3,3,false,true));
    assert(!use_certified_lod(proof,1,2,3,3.9,false,true));
    assert(use_certified_lod(proof,1,2,3,3.9,true,true));
    assert(!use_certified_lod(proof,1,2,3,4.01,true,true));
    assert(!use_certified_lod(proof,9,2,3,0,true,true));
    assert(!use_certified_lod(proof,1,9,3,0,true,true));
    assert(!use_certified_lod(proof,1,2,9,0,true,true));
    assert(!use_certified_lod(proof,1,2,3,0,true,false));
    assert(!use_certified_lod({},1,2,3,0,true,true));
    assert(!use_certified_lod(proof,1,2,3,NAN,true,true));
    assert(lod_pixels_per_metre(1080,1,540,false,1,0,1)==2);
    assert(lod_pixels_per_metre(2160,1,540,false,1,0,1)==4);
    assert(std::isinf(lod_pixels_per_metre(1080,1,540,true,1,0,1)));
    assert(std::isinf(lod_pixels_per_metre(1080,1,0,false,1,0,1)));
    assert(lod_pixels_per_metre(1080,1,540,true,100,80,2)>
           lod_pixels_per_metre(1080,1,540,true,100,0,2));
}
