#pragma once
#include "engine/graphics/parcel_life_dressing.h"
#include "engine/graphics/parcel_ground_plan.h"
#include "engine/graphics/residential_props.h"

namespace metroplex::graphics::townhouse_household {
using residential_props::P;
using residential_props::Kind;
using residential_props::add;
using residential_props::cross;
struct Placement {Kind kind;P origin,lo,hi;double anchor=0,support=0;};
inline std::vector<Placement> plan(const building::ParcelRecord& parcel,const ParcelLifeDressingContext& ctx,
    std::uint64_t seed,std::optional<std::array<double,4>> shed,float ground_y=0) {
    std::vector<Placement> result;if(!ctx.building_occupancy||!ctx.building_mesh_present||ctx.surface_only||!std::isfinite(ctx.detail_density)||ctx.detail_density<=0)return result;
    const auto& f=*ctx.building_occupancy;
    // Physical-size fixed household study. Do not shrink real bicycles to fit scaled buildings.
    if(std::abs(f.width-4.6)>.01||std::abs(f.depth-7.4)>.01)return result;
    const double c=std::cos(f.rotation),s=std::sin(f.rotation);const auto boundary=parcel_ground::corners(parcel.footprint);
    const auto height=[&](double x,double z) {
        // Match the float world positions used by the actual terrain-following shed boxes.
        return ctx.sample_ground_height ? static_cast<double>(ctx.sample_ground_height(
            static_cast<float>(f.center_x+x*c-z*s),static_cast<float>(f.center_z+x*s+z*c))) : ground_y;
    };
    const double house=ctx.townhouse_house_height.value_or(ground_y);
    // The shed is vertex-grounded. A rigid lock / clip cannot follow a warped wall;
    // require its complete host and the adjacent tool support to be level to 1 mm.
    std::optional<double> shed_height;
    if(shed) {
        const auto r=*shed;double low=1e30,high=-1e30;
        for(int iz=0;iz<=8;++iz)for(int ix=0;ix<=8;++ix) {
            const double y=height(r[0]-.15+(r[2]-r[0]+.15)*ix/8,r[1]+(r[3]-r[1]) * iz/8);
            if(!std::isfinite(y)){low=-1e30;high=1e30;}else{low=std::min(low,y);high=std::max(high,y);}
        }
        if(high-low<=.001)shed_height=height((r[0]+r[2])*.5,r[3]);
    }
    const auto put=[&](Kind kind,P o) {
        const auto [lo,hi]=residential_props::bounds(kind);
        const auto minimum=add(o,lo),maximum=add(o,hi);
        double low=1e30,high=-1e30;
        for(int iz=0;iz<=4;++iz)for(int ix=0;ix<=4;++ix){double x=minimum[0]+(maximum[0]-minimum[0])*ix/4,z=minimum[2]+(maximum[2]-minimum[2])*iz/4;
            parcel_ground::Point p{f.center_x+x*c-z*s,f.center_z+x*s+z*c};
            if(!parcel_ground::contains(boundary,p)||(!ctx.ground_boundary.empty()&&!parcel_ground::contains(ctx.ground_boundary,p)))return;
            if(ctx.sample_ground_height){const double y=height(x,z);if(!std::isfinite(y))return;low=std::min(low,y);high=std::max(high,y);}}
        if(ctx.sample_ground_height&&high-low>.035)return;
        const bool shed_mounted=kind==Kind::Key||kind==Kind::Cleaning;
        const bool ground_standing=kind==Kind::Pot||kind==Kind::Can;
        const double support=height(o[0],o[2]);
        double anchor=house;
        if(shed_mounted) {if(!shed_height)return;anchor=*shed_height;}
        else if(ground_standing) anchor=support;
        else if(ctx.sample_ground_height&&!ctx.townhouse_house_height)return;
        // Rigid ground supports (including the reel) do not conform to slopes.
        if((ground_standing||kind==Kind::Water||kind==Kind::Cleaning)&&ctx.sample_ground_height&&high-low>.001)return;
        if(!std::isfinite(anchor)||!std::isfinite(support))return;
        if(kind==Kind::Cleaning && std::abs(support-anchor)>.001)return;
        // The fixed hose has limited reach; omit this combined fixture on a tall plinth.
        if(kind==Kind::Water && std::abs(support-anchor)>.10)return;
        result.push_back({kind,o,minimum,maximum,anchor,support});
    };
    const auto family=seed%3;
    if(family==0)put(Kind::Bicycle,{.90,.08,3.36});
    if(family!=1)put(Kind::Delivery,{-.30,.08,3.18});
    if(family==0)put(Kind::Umbrella,{-1.82,.08,3.07});
    // Side wall gap is between the two existing windows, below the vent cap.
    if(shed && family!=2) {
        put(Kind::Laundry,{1.95,0,-.30});
        if(family==1)put(Kind::Water,{1.95,0,-.30});
    }
    put(Kind::Outlet,{1.95,.68,.42});
    if(shed) {
        const auto r=*shed;
        put(Kind::Key,{(r[0]+r[2])*.5+.066,.60,r[3]});
        if(family==1){
            put(Kind::Pot,{2.18,.04,-2.85});
            put(Kind::Can,{2.19,.04,-2.30});
            put(Kind::Cleaning,{r[0]-.045,.04,r[1]+.45});
        } else if(family==2)put(Kind::Pot,{2.18,.04,-2.85});
    }
    return result;
}
inline std::size_t append(RoadRenderMesh& mesh,const building::ParcelRecord& parcel,const ParcelLifeDressingContext& ctx,
    float ground_y,std::uint64_t seed,std::optional<std::array<double,4>> shed) {
    const auto placements=plan(parcel,ctx,seed,shed,ground_y);if(placements.empty())return 0;
    const auto& f=*ctx.building_occupancy;
    residential_props::Builder b{mesh,f,0,{},0,ctx.detail_density>=.75F};
    for(const auto& p:placements) {
        b.origin=p.origin;b.ground=p.anchor;
        residential_props::append(b,p.kind,p.support,seed%3==1);
    }
    return b.parts;
}
} // namespace metroplex::graphics::townhouse_household
