#include "shaders/retail_surface_wear.h"
#include "shaders/retail_operations.h"
#include <cmath>
#include <iostream>
#define CHECK(x) do{if(!(x)){std::cerr<<"wear test line "<<__LINE__<<": "<<#x<<'\n';return 1;}}while(false)
int main(){using namespace metroplex::graphics;
    for(unsigned semantic:{1U,2U}){const unsigned profile=0x30000000U|(semantic<<23U)|0x00312345U;
        CHECK(retail_wear_profile(profile,0x80000000U));CHECK(!retail_wear_profile(profile,0));CHECK(retail_wear_semantic(profile)==semantic);
        CHECK(retail_profile(profile,0x80000000U));CHECK(retail_role(profile)==0);
        for(unsigned state=0;state<3;++state)CHECK(retail_role_visible(retail_role(profile),state));}
    CHECK(!retail_wear_profile(0x10000000U,0x80000000U));CHECK(!retail_wear_profile(0,0x80000000U));
    bool floor_varies=false,wall_varies=false;
    for(int ix=0;ix<=90;++ix)for(int iz=0;iz<=120;++iz)for(float footprint:{0.F,.02F,.1F}){
        const float x=-2.25F+float(ix)*.05F,z=-3.F+float(iz)*.05F;
        auto floor=retail_surface_wear(1,x,.12F,z,0,1,0,footprint);
        CHECK(std::isfinite(floor.gain) && floor.gain>=.88F && floor.gain<=1.025F && std::abs(floor.roughness_delta)<=.04F);
        floor_varies|=std::abs(floor.gain-1.F)>.02F;
        auto wall=retail_surface_wear(2,-1.96F,.08F+float(ix)/90.F*1.2F,z,-1,0,0,footprint);
        CHECK(std::isfinite(wall.gain) && wall.gain>=.88F && wall.gain<=1.F && wall.roughness_delta>=0 && wall.roughness_delta<=.04F);
        wall_varies|=wall.gain<.97F;
        for(auto neutral:{retail_surface_wear(0,x,.12F,z,0,1,0,footprint),retail_surface_wear(1,x,.12F,z,0,-1,0,footprint),retail_surface_wear(2,x,2.F,z,-1,0,0,footprint),retail_surface_wear(2,x,.2F,z,0,1,0,footprint)})CHECK(neutral.gain==1 && neutral.roughness_delta==0);
    }
    CHECK(floor_varies && wall_varies);
    const auto foot_near=retail_surface_wear(1,-1.73F,.12F,2.29F,0,1,0,0);
    const auto foot_far=retail_surface_wear(1,-1.73F,.12F,2.29F,0,1,0,.1F);
    CHECK(foot_near.gain<.97F && foot_far.gain>foot_near.gain && foot_far.roughness_delta<foot_near.roughness_delta);
    const auto clean_upper=retail_surface_wear(2,-1.96F,1.4F,-1.96F,-1,0,0,0);
    CHECK(clean_upper.gain==1 && clean_upper.roughness_delta==0);
    // Tile semantic adds only authored paving modulation; older semantics stay bounded above.
    const auto tile_joint=retail_surface_wear(3,-2.24F,.12F,-2.88F,0,1,0,0);
    const auto tile_center=retail_surface_wear(3,-2.16F,.12F,-2.88F,0,1,0,0);
    CHECK(tile_joint.gain<tile_center.gain*.65F);
    CHECK(tile_joint.roughness_delta>tile_center.roughness_delta);
    for(int i=0;i<160;++i){const float x=-2.24F+i*.003F;
        auto near=retail_surface_wear(3,x,.12F,0,0,1,0,.003F);
        auto far=retail_surface_wear(3,x,.12F,0,0,1,0,.2F);
        auto old=retail_surface_wear(1,x,.12F,0,0,1,0,.2F);
        CHECK(near.gain>.40F && near.gain<1.06F);
        CHECK(std::abs(far.gain/old.gain-(1.F-.5F*.0975F))<.00001F);
    }
    CHECK(retail_surface_wear(3,0,.12F,0,0,-1,0,0).gain==1);
    for(int i=0;i<64;++i){
        const float x=-31.F+float(i),y=float(i)*2.F,z=31.F-float(i);
        const auto broad=retail_surface_wear(7,x,y,z,1,0,0,.04F);
        CHECK(std::isfinite(broad.gain) && broad.gain>=.45F && broad.gain<=1.15F);
    }
    CHECK(retail_surface_wear(7,0,129,0,1,0,0,.02F).gain==1);
    std::cout<<"PASS restrained floor/wall wear bounds, semantic isolation, normals, distance fading and operation visibility\n";
}
