#pragma once
#include "engine/assets/photo_building_sites.h"
#include "engine/graphics/parcel_life_dressing.h"
#include "engine/graphics/parcel_ground_plan.h"
#include "engine/graphics/residential_props.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <span>
#include <vector>

namespace metroplex::graphics::photo_detached_lot {
namespace rp=residential_props;
struct Item { rp::Kind kind;rp::P origin;double heading; };
// Full-size shared fixtures stand on authored level slabs or attach to the
// corresponding house walls. These are fixed layout coordinates, not geometry
// copies. Origins are relative to the exact body grounding used by the renderer.
// Shared Water has its reel foot .0525m above origin; .0475 places that
// foot on the .10m side slab while the tap stays fixed to the wall.
inline constexpr std::array<Item,4> broad_house{{
    {rp::Kind::Water,{-3.80,.0475,-2.80},rp::tau*.5},
    {rp::Kind::Delivery,{-1.95,.44,1.91},0},
    {rp::Kind::Pot,{-3.88,.08,3.08},0},
    {rp::Kind::Outlet,{3.80,.72,-.80},0},
}};
inline constexpr std::array<Item,3> stair_house{{
    {rp::Kind::Pot,{-.62,.08,2.20},0},
    {rp::Kind::Pot,{.18,.08,2.27},0},
    {rp::Kind::Outlet,{-2.58,1.55,-1.00},rp::tau*.5},
}};
inline constexpr std::array<Item,2> balcony_house{{
    {rp::Kind::Bicycle,{2.40,.086,.20},rp::tau*.25},
    {rp::Kind::Pot,{-1.64,3.30,2.11},0},
}};
inline constexpr std::array<Item,3> gable_house{{
    {rp::Kind::Delivery,{-1.86,.10,4.17},0},
    {rp::Kind::Pot,{-1.12,.10,4.16},0},
    {rp::Kind::Umbrella,{1.48,.24,2.80},0},
}};
inline constexpr std::array<Item,2> teal_house{{
    {rp::Kind::Pot,{-3.86,.08,3.65},0},
    {rp::Kind::Umbrella,{1.91,.08,3.06},0},
}};
inline constexpr std::array<Item,2> ochre_house{{
    {rp::Kind::Pot,{4.18,.08,3.38},0},
    {rp::Kind::Cleaning,{.81,.08,2.98},0},
}};
inline constexpr std::array<Item,1> kawara_house{{
    {rp::Kind::Pot,{3.85,.07,5.65},0},
}};
inline constexpr std::array<Item,1> colonnade_villa{{
    {rp::Kind::Pot,{4.6,.08,4.2},0},
}};
inline constexpr std::array<Item,1> ochre_louver_house{{
    {rp::Kind::Pot,{-3.8,.08,4.2},0},
}};
inline constexpr std::array<Item,3> modern_eaves_villa{{
    {rp::Kind::Pot,{3.4,.44,2.0},0},
    {rp::Kind::Delivery,{4.30,.06,3.60},0},
    {rp::Kind::Water,{-6.72,.0475,-0.60},0},
}};
inline constexpr std::array<Item,3> yamate_tile_estate{{
    {rp::Kind::Pot,{-0.5,2.02,2.8},0},
    {rp::Kind::Delivery,{1.95,.06,5.75},0},
    {rp::Kind::Cleaning,{-1.85,.06,5.75},0},
}};
// Offices own these original-scale pads and the clear routes around them.
// Shared shapes are reused; each placement is authored for this site's support.
inline constexpr std::array<Item,2> startup_studio{{
    {rp::Kind::Bicycle,{-3.65,.14,4.7},0},
    {rp::Kind::Pot,{-1.0,.10,4.8},0},
}};
inline constexpr std::array<Item,2> civic_accountants{{
    {rp::Kind::Bicycle,{-3.65,.14,5.0},0},
    {rp::Kind::Pot,{2.2,.10,5.2},0},
}};
inline constexpr std::array<Item,2> design_house{{
    {rp::Kind::Bicycle,{-3.5,.08,4.7},0},
    {rp::Kind::Pot,{-.6,.08,3.6},0},
}};
inline constexpr std::array<Item,2> neighbourhood_clinic{{
    {rp::Kind::Bicycle,{-4.3,.08,5.7},0},
    {rp::Kind::Pot,{4.6,.08,3.3},0},
}};
inline constexpr std::array<Item,2> medium_office_25{{
    {rp::Kind::Bicycle,{-4,0.16,5.1},0},
    {rp::Kind::Pot,{-6.5,0.12,4.2},0},
}};
inline constexpr std::array<Item,2> medium_office_26{{
    {rp::Kind::Bicycle,{2.8,0.16,5.1},0},
    {rp::Kind::Pot,{-5.8,0.12,4.5},0},
}};
inline constexpr std::array<Item,2> medium_office_27{{
    {rp::Kind::Bicycle,{-4,0.16,5.1},0},
    {rp::Kind::Pot,{-8.5,0.12,4},0},
}};
inline constexpr std::array<Item,2> medium_office_54{{
    {rp::Kind::Bicycle,{-5.6,0.08,5.2},0},
    {rp::Kind::Pot,{5.3,0.08,4.7},0},
}};
inline constexpr std::array<Item,2> medium_office_70{{
    {rp::Kind::Bicycle,{-7.4,0.08,4.4},0},
    {rp::Kind::Pot,{7.8,0.08,4.5},0},
}};
inline constexpr std::array<Item,2> medium_office_71{{
    {rp::Kind::Bicycle,{6.8,0.08,6.8},0},
    {rp::Kind::Pot,{1,0.08,5.8},0},
}};
inline constexpr std::array<Item,4> medium_office_42{{
    {rp::Kind::Bicycle,{-6.1,.08,6.5},rp::tau*.25},
    {rp::Kind::Bicycle,{-4.9,.08,6.5},rp::tau*.25},
    {rp::Kind::Pot,{-2.1,.08,6.9},0},
    {rp::Kind::Pot,{2.1,.08,6.9},0},
}};
inline constexpr std::array<Item,3> medium_office_51{{
    {rp::Kind::Bicycle,{-3.3,.08,5.3},rp::tau*.25},
    {rp::Kind::Bicycle,{-2.1,.08,5.3},rp::tau*.25},
    {rp::Kind::Pot,{0.5,.08,5.4},0},
}};
inline constexpr std::array<Item,3> medium_office_52{{
    {rp::Kind::Bicycle,{-4.2,.08,7.8},rp::tau*.25},
    {rp::Kind::Bicycle,{-3,.08,7.8},rp::tau*.25},
    {rp::Kind::Pot,{1.2,.08,7.9},0},
}};
// High offices: ground-level bicycle bays and planters outside clear entrance routes.
inline constexpr std::array<Item,2> high_office_28{{
    {rp::Kind::Bicycle,{-10,0.18,10},0},
    {rp::Kind::Pot,{10,0.12,10},0},
}};
inline constexpr std::array<Item,2> high_office_29{{
    {rp::Kind::Bicycle,{-8,0.18,10},0},
    {rp::Kind::Pot,{8,0.12,10},0},
}};
inline constexpr std::array<Item,2> high_office_34{{
    {rp::Kind::Bicycle,{-13,0.18,12},0},
    {rp::Kind::Pot,{13,0.12,12},0},
}};
inline constexpr std::array<Item,2> high_office_35{{
    {rp::Kind::Bicycle,{-12,0.08,10.8},0},
    {rp::Kind::Pot,{10,0.08,11.2},0},
}};
inline constexpr std::array<Item,2> high_office_47{{
    {rp::Kind::Bicycle,{-6.8,0.08,8.8},0},
    {rp::Kind::Pot,{6.8,0.08,8.8},0},
}};
inline constexpr std::array<Item,2> high_office_48{{
    {rp::Kind::Bicycle,{-12,0.08,9.5},0},
    {rp::Kind::Pot,{12,0.08,9.5},0},
}};
inline constexpr std::array<Item,2> high_office_72{{
    {rp::Kind::Bicycle,{-10.8,0.08,10.5},0},
    {rp::Kind::Pot,{8.8,0.08,9},0},
}};
inline constexpr std::array<Item,2> high_office_77{{
    {rp::Kind::Bicycle,{-6.8,0.08,9},0},
    {rp::Kind::Pot,{5.5,0.08,9},0},
}};
inline constexpr std::array<Item,2> high_office_78{{
    {rp::Kind::Bicycle,{-9.5,0.08,10.5},0},
    {rp::Kind::Pot,{8.5,0.08,10},0},
}};
inline constexpr std::array<Item,2> high_office_79{{
    {rp::Kind::Bicycle,{-11.8,0.08,11},0},
    {rp::Kind::Pot,{10,0.08,11},0},
}};
// A shop broom is supported by the authored floor and clipped to the rear-side wall.
inline constexpr std::array<Item,1> grocery_8{{
    {rp::Kind::Cleaning,{-1.735,.1075,-.78},rp::tau*.5},
}};
inline std::span<const Item> layout(int index) {
    switch(index) {
    case 8:return grocery_8;
    case 28:return high_office_28;
    case 29:return high_office_29;
    case 34:return high_office_34;
    case 35:return high_office_35;
    case 47:return high_office_47;
    case 48:return high_office_48;
    case 72:return high_office_72;
    case 77:return high_office_77;
    case 78:return high_office_78;
    case 79:return high_office_79;

    case 42:return medium_office_42;
    case 51:return medium_office_51;
    case 52:return medium_office_52;

    case 25:return medium_office_25;
    case 26:return medium_office_26;
    case 27:return medium_office_27;
    case 54:return medium_office_54;
    case 70:return medium_office_70;
    case 71:return medium_office_71;

    case 22:return startup_studio;
    case 23:return civic_accountants;
    case 24:return design_house;
    case 57:return neighbourhood_clinic;
    case 0:return kawara_house;
    case 2:return colonnade_villa;
    case 36:return ochre_louver_house;
    case 3:return modern_eaves_villa;
    case 4:return yamate_tile_estate;
    case 37:return broad_house;
    case 1:return stair_house;
    case 38:return balcony_house;
    case 43:return gable_house;
    case 82:return teal_house;
    case 83:return ochre_house;
    default:return {};
    }
}
struct Placement { Item item;rp::P lo,hi;double anchor; };
inline std::vector<Placement> plan(const building::ParcelRecord& parcel,
    const ParcelLifeDressingContext& context,float ground_y) {
    std::vector<Placement> result;
    const auto items=layout(context.photo_detached_index);
    if(items.empty() || !context.building_mesh_present || context.surface_only ||
        !std::isfinite(context.detail_density) || context.detail_density<=0 ||
        !context.building_occupancy || !std::isfinite(ground_y))return result;
    const auto& f=*context.building_occupancy;
    const auto finite_frame=[](const building::ParcelFootprint& frame) {
        return std::isfinite(frame.center_x)&&std::isfinite(frame.center_z)&&
            std::isfinite(frame.rotation)&&std::isfinite(frame.width)&&std::isfinite(frame.depth)&&
            frame.width>0&&frame.depth>0;
    };
    if(!finite_frame(f)||!finite_frame(parcel.footprint))return result;
    // The mesh stores float positions even though parcel coordinates are
    // doubles; a finite but unrepresentable world position is not drawable.
    if(std::abs(f.center_x)>std::numeric_limits<float>::max() ||
        std::abs(f.center_z)>std::numeric_limits<float>::max())return result;
    const auto& indices=assets::photo_building_sites::indices;
    const auto found=std::find(indices.begin(),indices.end(),static_cast<std::size_t>(context.photo_detached_index));
    if(found==indices.end())return result;
    const auto dimensions=assets::photo_building_sites::footprints[static_cast<std::size_t>(found-indices.begin())];
    if(std::abs(f.width-dimensions[0])>.001 || std::abs(f.depth-dimensions[1])>.001)return result;
    if(context.sample_ground_height && !context.photo_detached_house_height)return result;
    const double support=context.photo_detached_house_height.value_or(ground_y);
    if(!std::isfinite(support))return result;
    if(!context.ground_boundary.empty() && context.ground_boundary.size()<3)return result;
    for(const auto p:context.ground_boundary)
        if(!std::isfinite(p[0])||!std::isfinite(p[1]))return result;
    const double c=std::cos(f.rotation),s=std::sin(f.rotation);
    const auto boundary=parcel_ground::corners(parcel.footprint);
    for(const auto p:boundary)if(!std::isfinite(p[0])||!std::isfinite(p[1]))return result;
    const auto supported=[&](double x,double z) {
        const parcel_ground::Point p{f.center_x+x*c-z*s,f.center_z+x*s+z*c};
        if(!parcel_ground::contains(boundary,p) || (!context.ground_boundary.empty() &&
            !parcel_ground::contains(context.ground_boundary,p)))return false;
        if(context.sample_ground_height) {
            const double y=context.sample_ground_height(p[0],p[1]);
            if(!std::isfinite(y)||std::abs(y-support)>.035)return false;
        }
        return true;
    };
    // The entire authored site (including circulation and fixture supports)
    // must fit the parcel and clipped ground boundary. At most .75m sampling
    // conservatively suppresses furniture on non-flat sites; the slabs remain
    // rigid and no furniture is warped onto the terrain. This is sampled
    // support checking, not a continuous terrain or building-code guarantee.
    const double width=f.width-.04,depth=f.depth-.04;
    const auto nx=static_cast<unsigned>(std::ceil(width/.75));
    const auto nz=static_cast<unsigned>(std::ceil(depth/.75));
    for(unsigned iz=0;iz<=nz;++iz)for(unsigned ix=0;ix<=nx;++ix)
        if(!supported(-width*.5+width*ix/nx,-depth*.5+depth*iz/nz))return result;
    for(const auto& item:items) {
        const auto bounds=rp::bounds(item.kind);
        const double ci=std::cos(item.heading),si=std::sin(item.heading);
        rp::P lo{std::numeric_limits<double>::infinity(),std::numeric_limits<double>::infinity(),std::numeric_limits<double>::infinity()};
        rp::P hi{-lo[0],-lo[1],-lo[2]};
        // Rotate all eight corners before clipping the complete prop envelope.
        for(unsigned corner=0;corner<8;++corner) {
            const double x=(corner&1)?bounds.hi[0]:bounds.lo[0];
            const double y=(corner&2)?bounds.hi[1]:bounds.lo[1];
            const double z=(corner&4)?bounds.hi[2]:bounds.lo[2];
            const rp::P p{item.origin[0]+x*ci-z*si,item.origin[1]+y,item.origin[2]+x*si+z*ci};
            for(unsigned axis=0;axis<3;++axis){lo[axis]=std::min(lo[axis],p[axis]);hi[axis]=std::max(hi[axis],p[axis]);}
        }
        bool fits=lo[0]>=-f.width*.5 && hi[0]<=f.width*.5 && lo[2]>=-f.depth*.5 && hi[2]<=f.depth*.5;
        for(unsigned iz=0;iz<=4&&fits;++iz)for(unsigned ix=0;ix<=4&&fits;++ix)
            fits=supported(lo[0]+(hi[0]-lo[0])*ix/4.,lo[2]+(hi[2]-lo[2])*iz/4.);
        if(fits)result.push_back({item,lo,hi,support});
    }
    return result;
}
inline std::size_t append(RoadRenderMesh& mesh,const building::ParcelRecord& parcel,
    const ParcelLifeDressingContext& context,float ground_y,std::uint64_t seed) {
    const auto placements=plan(parcel,context,ground_y);
    if(placements.empty())return 0;
    mesh.structural_values.resize(mesh.vertices.size(),0);
    rp::Builder b{mesh,*context.building_occupancy,0,{},0,context.detail_density>=.75F};
    for(const auto& placement:placements) {
        b.ground=placement.anchor;b.origin=placement.item.origin;b.heading=placement.item.heading;
        // The Water wall fitting and reel share one authored slab reference.
        rp::append(b,placement.item.kind,placement.anchor,seed%3==1);
    }
    return b.parts;
}
} // namespace metroplex::graphics::photo_detached_lot
