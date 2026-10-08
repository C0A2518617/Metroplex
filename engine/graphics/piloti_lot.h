#pragma once
#include "engine/assets/piloti_house.h"
#include "engine/graphics/parcel_life_dressing.h"
#include "engine/graphics/parcel_ground_plan.h"
#include "engine/graphics/residential_props.h"

namespace metroplex::graphics::piloti_lot {
namespace rp=residential_props;
struct Item { rp::Kind kind;rp::P origin;double heading; };
// Fixed, full-size household fixtures. Ground items sit on the authored slab;
// laundry/outlet mount on actual walls. No decorative vehicle claims access.
inline constexpr std::array<Item,4> layout{{
    {rp::Kind::Pot,{2.82,.08,4.46},0},
    {rp::Kind::Delivery,{-2.80,.08,3.91},0},
    {rp::Kind::Outlet,{2.54,.70,.80},rp::tau*.5},
    {rp::Kind::Laundry,{-2.55,6.35,3.13},0},
}};
inline std::size_t append(RoadRenderMesh& mesh,const building::ParcelRecord& parcel,
    const ParcelLifeDressingContext& context,float ground_y,std::uint64_t seed) {
    if(!context.building_mesh_present || context.surface_only ||
        !std::isfinite(context.detail_density) || context.detail_density<=0 ||
        !context.building_occupancy || !std::isfinite(ground_y))return 0;
    const auto& f=*context.building_occupancy;
    if(!std::isfinite(f.center_x)||!std::isfinite(f.center_z)||!std::isfinite(f.rotation)||
        std::abs(f.width-assets::piloti_house::lot_width)>.001 ||
        std::abs(f.depth-assets::piloti_house::lot_depth)>.001)return 0;
    if(context.sample_ground_height && !context.piloti_house_height)return 0;
    const double support=context.piloti_house_height.value_or(ground_y);
    if(!std::isfinite(support))return 0;
    const double c=std::cos(f.rotation),s=std::sin(f.rotation);
    const auto boundary=parcel_ground::corners(parcel.footprint);
    // The slab and both routes must be supported inside both property bounds.
    // Fixed furniture is suppressed when the flat-lot assumption does not fit
    // sampled terrain. This is not an engineered slope/ramp solution.
    for(unsigned zi=0;zi<=12;++zi)for(unsigned xi=0;xi<=8;++xi) {
        const double x=-3.08+6.16*xi/8.,z=-5.18+10.36*zi/12.;
        const parcel_ground::Point p{f.center_x+x*c-z*s,f.center_z+x*s+z*c};
        if(!parcel_ground::contains(boundary,p) || (!context.ground_boundary.empty() &&
            !parcel_ground::contains(context.ground_boundary,p)))return 0;
        if(context.sample_ground_height) {
            const double y=context.sample_ground_height(p[0],p[1]);
            if(!std::isfinite(y)||std::abs(y-support)>.035)return 0;
        }
    }
    rp::Builder b{mesh,f,support,{},0,context.detail_density>=.75F};
    for(const auto& item:layout) {
        b.origin=item.origin;b.heading=item.heading;
        rp::append(b,item.kind,support,seed%3==1);
    }
    return b.parts;
}
} // namespace metroplex::graphics::piloti_lot
