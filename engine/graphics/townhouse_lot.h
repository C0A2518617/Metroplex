#pragma once
#include "engine/graphics/parcel_life_dressing.h"
#include "engine/graphics/parcel_ground_plan.h"
#include "engine/assets/asset_builder.h"
#include "engine/graphics/townhouse_household.h"

namespace metroplex::graphics {
inline bool owns_townhouse_lot(const assets::AssetDocument& doc) {
    return doc.id==assets::make_test_asset_uuid(0x47524F5741424C45ULL+44ULL) &&
        doc.provenance.find("townhouse frontage v1")!=std::string::npos;
}
struct TownhouseLotRect { double x0,z0,x1,z1; };
inline bool townhouse_overlap(TownhouseLotRect a,TownhouseLotRect b,double gap=0) {
    return a.x0<b.x1+gap && a.x1>b.x0-gap && a.z0<b.z1+gap && a.z1>b.z0-gap;
}
struct TownhouseLotBoundary { TownhouseLotRect area; bool full_height=false; };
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
    // Fixed kei-car study: measured production envelope 1.667 x 3.488 m.
    // A 2.5 x 4.2 m bay is NOT a general passenger-car space. Vehicle access
    // remains explicitly gated; existing parcels and saved placement never move.
    const double left=2.3*scale+.30;
    const double bay_front=front_limit(left,left+2.65);
    TownhouseLotRect bay{left,bay_front-4.2,left+2.5,bay_front};
    auto setback=bay;setback.x1+=.15;setback.z0-=.15;
    if(context.townhouse_vehicle_access && plan.approach && safe(setback))plan.parking=bay;
    const TownhouseLotRect services{-2.3*scale-.20,-3.7*scale-.35,2.3*scale+.20,3.7*scale};
    // Rear-aligned storage leaves 350 mm behind the shed beyond the rear wall
    // and consolidates the remaining space into one useful door-side apron.
    // Keep a 0.70 m pedestrian route on the right of a left-aligned kei car.
    TownhouseLotRect shed{left+.05,rear+.51,left+1.55,rear+1.36};
    TownhouseLotRect apron{shed.x0,shed.z1,bay.x1,bay.z0};
    TownhouseLotRect aisle{bay.x1-.70,shed.z1,bay.x1,bay.z1};
    if(plan.approach && apron.z1-apron.z0>=.95 && safe(shed)&&safe(apron)&&safe(aisle) &&
        !townhouse_overlap(shed,services) && !townhouse_overlap(apron,services) &&
        !townhouse_overlap(aisle,services)) {
        plan.shed=shed;plan.shed_access=apron;
    }
    // Modest side/rear boundary runs; the entire front remains open. Tiny
    // left-side equipment clearances are not filled with a new wall.
    const auto boundary_run=[&](TownhouseLotRect r,bool full_height) {
        const bool along_z=r.z1-r.z0>r.x1-r.x0;
        const double length=along_z?r.z1-r.z0:r.x1-r.x0;
        if(length<.5)return;
        const int pieces=std::min(5,static_cast<int>(std::ceil(length/2.4)));
        for(int i=0;i<pieces;++i) {
            auto segment=r;
            if(along_z){segment.z0=r.z0+length*i/pieces;segment.z1=r.z0+length*(i+1)/pieces;}
            else {segment.x0=r.x0+length*i/pieces;segment.x1=r.x0+length*(i+1)/pieces;}
            if(safe(segment))plan.boundaries.push_back({segment,full_height});
        }
    };
    const double wall_front=std::min(2.85*scale,street-.85);
    if(right_edge>=2.3*scale-.001)
        boundary_run({right_edge-.12,rear+.12,right_edge-.04,wall_front},right_edge-2.3*scale>.6);
    if(left_edge< -2.3*scale-.6)
        boundary_run({left_edge+.04,rear+.12,left_edge+.16,wall_front},true);
    if(rear< -3.7*scale-.65)
        boundary_run({left_edge+.16,rear+.04,right_edge-.16,rear+.16},true);
    // Drainage gravel occupies bounded spare strips, not one raised lot slab.
    const auto gravel=[&](TownhouseLotRect r) {
        if(r.x1-r.x0<.12 || r.z1-r.z0<.12 || !safe(r))return;
        std::vector<TownhouseLotRect> pieces{r};
        for(const auto obstacle:{plan.parking,plan.shed,plan.shed_access})if(obstacle) {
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
        // A central expansion/drainage strip.
        box({r.x0+1.23,r.z0,r.x0+1.27,r.z1},.081F,.006F,{.25F,.28F,.26F,1});
        // Kei rear axle -1.26 m, half-track .6525 m (passenger_fleet_profiles).
        // 60 mm stops sit just behind the rear tyres, below the body; neither
        // their ends nor the tyres enter the reserved right-hand 700 mm route.
        if(!context.surface_only) {
            const double axle=r.z0+.35+3.48717*.5-1.26;
            for(double x:{r.x0+.10+1.667*.5-.6525,r.x0+.10+1.667*.5+.6525})
                box({x-.19,axle-.34,x+.19,axle-.19},.08F,.06F,{.57F,.57F,.54F,1});
        }
    }
    const std::array<float,4> concrete{.48F,.49F,.46F,1},metal{.24F,.28F,.27F,1};
    for(const auto r:plan.gravel)box(r,.005F,.022F,{.70F,.71F,.66F,1},42U);
    for(const auto boundary:plan.boundaries) {
        const auto r=boundary.area;
        // Solid low masonry replaces the exposed metal fence. Tight service
        // boundaries retain a 275 mm curb; roomy runs use a modest 825 mm wall.
        const float height=boundary.full_height?.79F:.24F;
        box(r,0,height,concrete);
        box(r,height,.035F,{.56F,.57F,.53F,1});
        if(!context.surface_only && boundary.full_height) {
            // Restrained 400 x 200 mm rectangular block joints on both faces.
            // Thin surface relief, confined to the boundary setback; keep the
            // continuous cap. Stack bond avoids extra per-block mesh topology.
            const bool along_z=r.z1-r.z0>r.x1-r.x0;
            const std::array<float,4> mortar{.33F,.34F,.32F,1};
            for(float y:{.20F,.40F,.60F})
                box({r.x0-.001,r.z0-.001,r.x1+.001,r.z1+.001},y,.008F,mortar);
            const double start=along_z?r.z0:r.x0,end=along_z?r.z1:r.x1;
            for(double t=std::ceil((start+.01)/.4)*.4;t<end-.01;t+=.4)
                box(along_z?TownhouseLotRect{r.x0-.001,t-.004,r.x1+.001,t+.004}:
                    TownhouseLotRect{t-.004,r.z0-.001,t+.004,r.z1+.001},.01F,height-.01F,mortar);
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
        // Continuous flat handling space rather than isolated stepping stones.
        box(a,.005F,.045F,{.52F,.53F,.50F,1});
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

    std::optional<std::array<double,4>> shed;
    if(plan.shed){const auto r=*plan.shed;shed=std::array<double,4>{r.x0,r.z0,r.x1,r.z1};}
    parts+=townhouse_household::append(mesh,parcel,context,ground_y,seed,shed);
    return parts;
}
} // namespace metroplex::graphics
