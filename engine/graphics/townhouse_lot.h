#pragma once
#include "engine/graphics/parcel_life_dressing.h"
#include "engine/graphics/parcel_ground_plan.h"
#include "engine/assets/asset_builder.h"

namespace metroplex::graphics {
inline bool owns_townhouse_lot(const assets::AssetDocument& doc) {
    return doc.id==assets::make_test_asset_uuid(0x47524F5741424C45ULL+44ULL) &&
        doc.provenance.find("townhouse frontage v1")!=std::string::npos;
}
struct TownhouseLotRect { double x0,z0,x1,z1; };
struct TownhouseLotPlan {
    std::optional<TownhouseLotRect> approach, parking;
};
// Local to the fitted house, +Z towards the road. Never use inferred property
// extensions: a bay must fit BOTH the authoritative lot and clipped property.
inline TownhouseLotPlan plan_townhouse_lot(const building::ParcelRecord& parcel,
    const ParcelLifeDressingContext& context) {
    TownhouseLotPlan plan;
    if(!context.building_occupancy || !context.building_mesh_present)return plan;
    const auto& f=*context.building_occupancy;
    const double scale=f.width/4.6;
    if(!std::isfinite(scale)||scale<.75||scale>1.25||std::abs(f.depth-7.4*scale)>.01)return plan;
    const double c=std::cos(f.rotation),s=std::sin(f.rotation);
    const auto world=[&](double x,double z) {return parcel_ground::Point{f.center_x+x*c-z*s,f.center_z+x*s+z*c};};
    const auto boundary=parcel_ground::corners(parcel.footprint);
    const auto safe=[&](TownhouseLotRect rect) {
        double low=1e30,high=-1e30;
        for(int iz=0;iz<=8;++iz)for(int ix=0;ix<=4;++ix) {
            const auto p=world(rect.x0+(rect.x1-rect.x0)*ix/4.,rect.z0+(rect.z1-rect.z0)*iz/8.);
            if(!parcel_ground::contains(boundary,p) ||
                (!context.ground_boundary.empty()&&!parcel_ground::contains(context.ground_boundary,p)))return false;
            if(context.sample_ground_height) {
                const double y=context.sample_ground_height(p[0],p[1]);
                if(!std::isfinite(y))return false;
                low=std::min(low,y);high=std::max(high,y);
            }
        }
        // A conservatively flat fixed prototype, no invented engineered ramp.
        return !context.sample_ground_height || high-low<=.08;
    };
    const double dz=-(f.center_x-parcel.footprint.center_x)*s+(f.center_z-parcel.footprint.center_z)*c;
    const double street=parcel.footprint.depth*.5-dz;
    TownhouseLotRect path{(-1.092-.58)*scale,3.59*scale,(-1.092+.58)*scale,street};
    if(path.z1>path.z0+.01 && safe(path))plan.approach=path;
    // 2.7 x 5.4 m supports a 1.85 x 4.7 m car, mirrors and door clearance.
    // The full-width open mouth reaches the road edge: no front wall, wheel
    // stop, rack or decorative car occupies its straight reverse-in approach.
    const double left=2.3*scale+.30;
    TownhouseLotRect bay{left,street-5.4,left+2.7,street};
    auto setback=bay;setback.x1+=.15;setback.z0-=.15;
    if(context.townhouse_vehicle_access && plan.approach && safe(setback))plan.parking=bay;
    return plan;
}
// Eight shared vertices / twelve triangles per box, authored material flags.
// Permanent paved geometry survives the surface-only LOD; no new save state.
inline void append_townhouse_lot(RoadRenderMesh& mesh,const building::ParcelRecord& parcel,
    const ParcelLifeDressingContext& context,float ground_y) {
    const auto plan=plan_townhouse_lot(parcel,context);
    if(!context.building_occupancy)return;
    const auto& f=*context.building_occupancy;
    const double c=std::cos(f.rotation),s=std::sin(f.rotation);
    const auto box=[&](TownhouseLotRect r,float bottom,float height,std::array<float,4> color) {
        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
        for(unsigned upper=0;upper<2;++upper)for(unsigned corner=0;corner<4;++corner) {
            const double x=(corner==0||corner==3)?r.x0:r.x1,z=corner<2?r.z0:r.z1;
            RoadRenderVertex v{};
            v.position[0]=static_cast<float>(f.center_x+x*c-z*s);
            v.position[2]=static_cast<float>(f.center_z+x*s+z*c);
            const float y=context.sample_ground_height?context.sample_ground_height(v.position[0],v.position[2]):ground_y;
            v.position[1]=y+bottom+static_cast<float>(upper)*height;
            std::copy(color.begin(),color.end(),v.color);
            v.road_flags=0x8000e605U; // low reflectivity, rough concrete
            mesh.vertices.push_back(v);mesh.structural_values.push_back(0);
        }
        constexpr unsigned faces[]{0,1,2,0,2,3,4,6,5,4,7,6,0,4,5,0,5,1,1,5,6,1,6,2,2,6,7,2,7,3,3,7,4,3,4,0};
        for(auto i:faces)mesh.indices.push_back(base+i);
    };
    if(plan.approach)box(*plan.approach,.005F,.075F,{.55F,.55F,.51F,1});
    if(plan.parking) {
        const auto r=*plan.parking;
        box(r,.005F,.075F,{.49F,.50F,.47F,1});
        // A central expansion/drainage strip and two modest rear wheel stops.
        box({r.x0+1.33,r.z0,r.x0+1.37,r.z1},.081F,.006F,{.25F,.28F,.26F,1});
        if(!context.surface_only)for(double x:{r.x0+.40,r.x1-.90})
            box({x,r.z0+.35,x+.50,r.z0+.50},.08F,.08F,{.57F,.57F,.54F,1});
    }
}
} // namespace metroplex::graphics
