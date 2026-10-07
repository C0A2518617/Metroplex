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
inline bool townhouse_overlap(TownhouseLotRect a,TownhouseLotRect b,double gap=0) {
    return a.x0<b.x1+gap && a.x1>b.x0-gap && a.z0<b.z1+gap && a.z1>b.z0-gap;
}
struct TownhouseLotBoundary { TownhouseLotRect area; bool fence=false; };
struct TownhouseLotPlan {
    std::optional<TownhouseLotRect> approach, parking, shed, shed_access;
    std::vector<TownhouseLotRect> gravel, planting;
    std::vector<TownhouseLotBoundary> boundaries;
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
    const double dx=(f.center_x-parcel.footprint.center_x)*c+(f.center_z-parcel.footprint.center_z)*s;
    const double street=parcel.footprint.depth*.5-dz;
    const double rear=-parcel.footprint.depth*.5-dz;
    const double left_edge=-parcel.footprint.width*.5-dx,right_edge=parcel.footprint.width*.5-dx;
    // Clip the END of a frontage strip against the production convex property.
    // In particular, retain its intentional 35 mm road separation. Never relax
    // contains() or let a side/rear obstacle expand the legal property.
    const auto front_limit=[&](double x0,double x1) {
        double end=street;
        for(std::size_t i=0;i<context.ground_boundary.size();++i) {
            const auto a=context.ground_boundary[i],b=context.ground_boundary[(i+1)%context.ground_boundary.size()];
            const double ax=(a[0]-f.center_x)*c+(a[1]-f.center_z)*s;
            const double az=-(a[0]-f.center_x)*s+(a[1]-f.center_z)*c;
            const double bx=(b[0]-f.center_x)*c+(b[1]-f.center_z)*s;
            const double bz=-(b[0]-f.center_x)*s+(b[1]-f.center_z)*c;
            if(bx-ax<-.000001)for(double x:{x0,x1})
                end=std::min(end,az+(bz-az)*(x-ax)/(bx-ax));
        }
        return end;
    };
    TownhouseLotRect path{(-1.092-.58)*scale,3.59*scale,(-1.092+.58)*scale,street};
    path.z1=front_limit(path.x0,path.x1);
    if(path.z1>path.z0+.01 && safe(path))plan.approach=path;
    // 2.7 x 5.4 m supports a 1.85 x 4.7 m car, mirrors and door clearance.
    // The full-width open mouth reaches the road edge: no front wall, wheel
    // stop, rack or decorative car occupies its straight reverse-in approach.
    const double left=2.3*scale+.30;
    const double bay_front=front_limit(left,left+2.85);
    TownhouseLotRect bay{left,bay_front-5.4,left+2.7,bay_front};
    auto setback=bay;setback.x1+=.15;setback.z0-=.15;
    if(context.townhouse_vehicle_access && plan.approach && safe(setback))plan.parking=bay;
    // Shed: only a roomy left side can supply an independent 0.95 m door
    // apron AND a 0.9 m walking aisle all the way to the open street frontage.
    // No shed is inserted in the narrow rear utility clearance.
    TownhouseLotRect shed{left_edge+.26,rear+.28,left_edge+1.76,rear+1.13};
    TownhouseLotRect apron{shed.x0,shed.z1,shed.x1,shed.z1+.95};
    TownhouseLotRect aisle{shed.x1+.08,shed.z0,shed.x1+.98,front_limit(shed.x1+.08,shed.x1+.98)-.04};
    const TownhouseLotRect services{-2.3*scale-.20,-3.7*scale-.35,2.3*scale+.20,3.7*scale};
    if(safe(shed)&&safe(apron)&&safe(aisle) && !townhouse_overlap(shed,services) &&
        !townhouse_overlap(apron,services) && !townhouse_overlap(aisle,services)) {
        plan.shed=shed;plan.shed_access=apron;
    }
    // Modest side/rear boundary runs; the entire front remains open. Tiny
    // left-side equipment clearances are not filled with a new wall.
    const auto boundary_run=[&](TownhouseLotRect r,bool fence) {
        const bool along_z=r.z1-r.z0>r.x1-r.x0;
        const double length=along_z?r.z1-r.z0:r.x1-r.x0;
        if(length<.5)return;
        const int pieces=std::min(5,static_cast<int>(std::ceil(length/2.4)));
        for(int i=0;i<pieces;++i) {
            auto segment=r;
            if(along_z){segment.z0=r.z0+length*i/pieces;segment.z1=r.z0+length*(i+1)/pieces;}
            else {segment.x0=r.x0+length*i/pieces;segment.x1=r.x0+length*(i+1)/pieces;}
            if(safe(segment))plan.boundaries.push_back({segment,fence});
        }
    };
    const double fence_front=std::min(2.85*scale,street-.85);
    if(right_edge>=2.3*scale-.001)
        boundary_run({right_edge-.16,rear+.12,right_edge-.04,fence_front},right_edge-2.3*scale>.6);
    if(left_edge< -2.3*scale-.6)
        boundary_run({left_edge+.04,rear+.12,left_edge+.16,fence_front},true);
    if(rear< -3.7*scale-.65)
        boundary_run({left_edge+.16,rear+.04,right_edge-.16,rear+.16},true);
    // Drainage gravel occupies bounded spare strips, not one raised lot slab.
    const auto gravel=[&](TownhouseLotRect r) {
        if(r.x1-r.x0<.12 || r.z1-r.z0<.12 || !safe(r))return;
        std::vector<TownhouseLotRect> pieces{r};
        for(const auto obstacle:{plan.parking,plan.shed})if(obstacle) {
            std::vector<TownhouseLotRect> next;
            for(const auto q:pieces) {
                const auto b=*obstacle;
                if(!townhouse_overlap(q,b)){next.push_back(q);continue;}
                const double x0=std::max(q.x0,b.x0),x1=std::min(q.x1,b.x1);
                for(const auto part:{TownhouseLotRect{q.x0,q.z0,x0,q.z1},
                    {x1,q.z0,q.x1,q.z1},{x0,q.z0,x1,std::max(q.z0,b.z0)},
                    {x0,std::min(q.z1,b.z1),x1,q.z1}})
                    if(part.x1-part.x0>.01 && part.z1-part.z0>.01)next.push_back(part);
            }
            pieces=std::move(next);
        }
        plan.gravel.insert(plan.gravel.end(),pieces.begin(),pieces.end());
    };
    gravel({left_edge+.18,rear+.18,right_edge-.18,-3.75*scale});
    gravel({left_edge+.18,-3.75*scale,-2.32*scale,2.85*scale});
    gravel({2.32*scale,-3.75*scale,right_edge-.18,2.85*scale});
    // One small right-rear planted bed only when clear of equipment, parking
    // and the shed route. No arbitrary seeds change occupancy or accessibility.
    TownhouseLotRect bed{right_edge-.90,rear+.28,right_edge-.28,rear+1.05};
    if(safe(bed)&&!townhouse_overlap(bed,services,.15)&&
        (!plan.parking||!townhouse_overlap(bed,*plan.parking,.20)) &&
        (!plan.shed||!townhouse_overlap(bed,*plan.shed,.95)))plan.planting.push_back(bed);
    return plan;
}
// Eight shared vertices / twelve triangles per box, authored material flags.
// Permanent paved geometry survives the surface-only LOD; no new save state.
inline std::size_t append_townhouse_lot(RoadRenderMesh& mesh,const building::ParcelRecord& parcel,
    const ParcelLifeDressingContext& context,float ground_y,std::uint64_t seed=0) {
    const auto plan=plan_townhouse_lot(parcel,context);
    if(!context.building_occupancy)return 0;
    const auto& f=*context.building_occupancy;
    const double c=std::cos(f.rotation),s=std::sin(f.rotation);
    std::size_t parts=0;
    const auto box=[&](TownhouseLotRect r,float bottom,float height,std::array<float,4> color,std::uint32_t texture=0) {
        ++parts;
        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
        for(unsigned upper=0;upper<2;++upper)for(unsigned corner=0;corner<4;++corner) {
            const double x=(corner==0||corner==3)?r.x0:r.x1,z=corner<2?r.z0:r.z1;
            RoadRenderVertex v{};
            v.position[0]=static_cast<float>(f.center_x+x*c-z*s);
            v.position[2]=static_cast<float>(f.center_z+x*s+z*c);
            const float y=context.sample_ground_height?context.sample_ground_height(v.position[0],v.position[2]):ground_y;
            v.position[1]=y+bottom+static_cast<float>(upper)*height;
            std::copy(color.begin(),color.end(),v.color);
            v.road_flags=0x8000e605U | (texture<<24U);
            v.road_coordinates[0]=static_cast<float>(x/.65);v.road_coordinates[1]=static_cast<float>(z/.65); // low reflectivity, rough concrete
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
    const std::array<float,4> concrete{.48F,.49F,.46F,1},metal{.24F,.28F,.27F,1};
    for(const auto r:plan.gravel)box(r,.005F,.022F,{.70F,.71F,.66F,1},42U);
    for(const auto boundary:plan.boundaries) {
        const auto r=boundary.area;
        box(r,0,.24F,concrete);
        box(r,.24F,.035F,{.56F,.57F,.53F,1});
        if(!context.surface_only&&boundary.fence) {
            const bool along_z=r.z1-r.z0>r.x1-r.x0;
            const double x=(r.x0+r.x1)*.5,z=(r.z0+r.z1)*.5;
            for(float y:{.32F,.80F})box(along_z?TownhouseLotRect{x-.015,r.z0,x+.015,r.z1}:
                TownhouseLotRect{r.x0,z-.015,r.x1,z+.015},y,.025F,metal);
            for(int i=0;i<7;++i) {
                const double t=(i+.3)/7.;
                const double px=along_z?x:r.x0+(r.x1-r.x0)*t;
                const double pz=along_z?r.z0+(r.z1-r.z0)*t:z;
                box({px-.015,pz-.015,px+.015,pz+.015},.275F,.55F,metal);
            }
        }
    }
    if(plan.shed) {
        const auto r=*plan.shed;
        const bool warm=(seed%3U)==0;
        const std::array<float,4> enamel=warm?std::array<float,4>{.47F,.44F,.36F,1}:
            std::array<float,4>{.42F,.48F,.47F,1};
        box(r,.04F,.08F,concrete);
        box({r.x0+.04,r.z0+.04,r.x1-.04,r.z1-.04},.12F,1.40F,enamel);
        box(r,1.52F,.055F,metal);
        // Sliding double doors need an approach apron, not an invented swing.
        box({r.x0+.12,r.z1-.025,r.x1-.12,r.z1-.012},.16F,1.29F,{.55F,.58F,.53F,1});
        if(!context.surface_only) {
            for(int i=1;i<9;++i) {
                const double x=r.x0+.12+(r.x1-r.x0-.24)*i/9.;
                box({x-.009,r.z1-.009,x+.009,r.z1},.17F,1.26F,enamel);
            }
            const double mid=(r.x0+r.x1)*.5;
            box({mid-.008,r.z1-.012,mid+.008,r.z1},.16F,1.29F,metal);
            box({mid+.055,r.z1-.022,mid+.08,r.z1},.68F,.16F,metal);
        }
        const auto a=*plan.shed_access;
        for(int i=0;i<2;++i)box({a.x0+.16,a.z0+.10+i*.40,a.x1-.16,a.z0+.40+i*.40},.028F,.022F,concrete);
    }
    for(const auto r:plan.planting) {
        box(r,.027F,.06F,{.25F,.29F,.20F,1});
        if(!context.surface_only) {
            const int count=2+static_cast<int>((seed>>3U)%2U);
            for(int i=0;i<count;++i) {
                const double x=r.x0+.14+(r.x1-r.x0-.28)*i/std::max(1,count-1);
                const double z=(r.z0+r.z1)*.5;
                ++parts;
                const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
                for(unsigned ring=0;ring<2;++ring)for(unsigned j=0;j<8;++j) {
                    const double angle=j*6.283185307179586/8.;
                    const double px=x+std::cos(angle)*(ring?.10:.13),pz=z+std::sin(angle)*(ring?.12:.16);
                    RoadRenderVertex v{};v.position[0]=static_cast<float>(f.center_x+px*c-pz*s);
                    v.position[2]=static_cast<float>(f.center_z+px*s+pz*c);
                    const float y=context.sample_ground_height?context.sample_ground_height(v.position[0],v.position[2]):ground_y;
                    v.position[1]=y+(ring?.34F:.16F);v.color[0]=ring?.28F:.20F;v.color[1]=ring?.40F:.32F;v.color[2]=.17F;v.color[3]=1;
                    v.road_flags=0x8000f002U;mesh.vertices.push_back(v);mesh.structural_values.push_back(0);
                }
                for(unsigned cap=0;cap<2;++cap) {
                    auto v=mesh.vertices[base];v.position[0]=static_cast<float>(f.center_x+x*c-z*s);v.position[2]=static_cast<float>(f.center_z+x*s+z*c);
                    v.position[1]+=(cap?.27F:-.07F);mesh.vertices.push_back(v);mesh.structural_values.push_back(0);
                }
                for(unsigned j=0;j<8;++j) {
                    const unsigned k=(j+1)%8;
                    for(unsigned index:{j,j+8,k,k,j+8,k+8,16U,j,k,17U,k+8,j+8})mesh.indices.push_back(base+index);
                }
            }
        }
    }

    return parts;
}
} // namespace metroplex::graphics
