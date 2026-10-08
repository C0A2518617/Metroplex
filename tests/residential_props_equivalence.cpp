// Run with python3 scripts/verify_residential_props_equivalence.py.
#include "engine/graphics/townhouse_household.h"
#include "baseline_household.h" // Supplied in a temporary directory by the Python runner.
#include <cstring>
#include <iostream>
#include <stdexcept>
using namespace metroplex;
int main() {
    std::size_t scenarios=0,vertices=0;
    for(double rotation:{0.,.37,1.5707963267948966,3.141592653589793})
    for(float density:{0.F,.5F,.75F,1.F})
    for(unsigned seed=0;seed<128;++seed)
    for(int terrain=0;terrain<5;++terrain) {
        building::ParcelRecord parcel{};parcel.footprint={10,-7,8.2,8.2,rotation};
        graphics::ParcelLifeDressingContext ctx;
        ctx.building_occupancy=building::ParcelFootprint{10-1.15*std::cos(rotation)-.4*std::sin(rotation),-7-1.15*std::sin(rotation)+.4*std::cos(rotation),4.6,7.4,rotation};
        ctx.detail_density=density;
        if(terrain) {
            ctx.sample_ground_height=[=](double x,double z){return terrain==1?3.F:terrain==2?.2F:static_cast<float>(.0001*x+.0001*z);};
            if(terrain!=4)ctx.townhouse_house_height=terrain==1?3.F:terrain==2?.7F:0.F;
        }
        // Alternate support availability without adding another matrix axis.
        const auto shed=seed%2?std::optional<std::array<double,4>>{{2.65,-3.59,4.25,-2.4}}:std::nullopt;
        const auto before=graphics::baseline_household::plan(parcel,ctx,seed,shed);
        const auto after=graphics::townhouse_household::plan(parcel,ctx,seed,shed);
        if(before.size()!=after.size())throw std::runtime_error("plan size");
        // Placement doubles intentionally use numerical equality, not memcmp.
        for(std::size_t i=0;i<before.size();++i) {
            const auto& a=before[i];const auto& b=after[i];
            if(static_cast<int>(a.kind)!=static_cast<int>(b.kind)||a.origin!=b.origin||a.lo!=b.lo||a.hi!=b.hi||a.anchor!=b.anchor||a.support!=b.support)throw std::runtime_error("plan");
        }
        graphics::RoadRenderMesh a,b;
        auto na=graphics::baseline_household::append(a,parcel,ctx,0,seed,shed);
        auto nb=graphics::townhouse_household::append(b,parcel,ctx,0,seed,shed);
        if(na!=nb||a.indices!=b.indices||a.structural_values!=b.structural_values||a.vertices.size()!=b.vertices.size())throw std::runtime_error("mesh sizes");
        // Compare fields, never struct padding. Float arrays must be bit-exact.
        for(std::size_t i=0;i<a.vertices.size();++i) {
            const auto& av=a.vertices[i];const auto& bv=b.vertices[i];
            if(std::memcmp(av.position,bv.position,sizeof(av.position))!=0||std::memcmp(av.color,bv.color,sizeof(av.color))!=0||std::memcmp(av.road_coordinates,bv.road_coordinates,sizeof(av.road_coordinates))!=0||av.road_profile!=bv.road_profile||av.road_flags!=bv.road_flags||av.asset_material!=bv.asset_material)throw std::runtime_error("mesh value");
        }
        ++scenarios;vertices+=a.vertices.size();
    }
    std::cout<<"PASS bit-exact vertex attributes before/after: "<<scenarios<<" scenarios, "<<vertices<<" vertices\n";
}
