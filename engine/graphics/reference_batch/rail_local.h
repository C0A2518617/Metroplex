#pragma once
namespace batch_rail_local {
inline void apply(RoadRenderMesh& mesh,std::size_t first,std::size_t end,const rail::RailStation& station,double heading,double elevation,CorridorRenderLod lod) {
    if(!rail::local_station_access::enabled(station) || station.layout!=rail::RailStationLayout::LocalThreeCar ||
        station.elevation_mode!=rail::RailElevationMode::Surface || station.document_revision.bound() ||
        first>end || end>mesh.vertices.size())return;
    const double c=std::cos(heading),s=std::sin(heading),side=(station.id&1U)?1.:-1.;
    const auto same=[](const float* a,float r,float g,float b){return std::abs(a[0]-r)<.001F && std::abs(a[1]-g)<.001F && std::abs(a[2]-b)<.001F;};
    for(std::size_t i=first;i<end;++i){
        auto& v=mesh.vertices[i];const double dx=v.position[0]-station.x,dz=v.position[2]-station.z;
        const double u=dx*c+dz*s,w=(-dx*s+dz*c)*side,h=v.position[1]-elevation;
        if(u>=-4.81 && u<=4.81 && w>=6.94 && w<=10.86 && h>=rail::local_station_access::hall_floor-.06 &&
            h<=rail::local_station_access::hall_floor+3.21 && same(v.color,.72F,.68F,.58F) &&
            ((v.road_flags>>road_render_surface_shift)&255U)==rail_station_concrete_surface){
            v.color[0]=.79F;v.color[1]=.77F;v.color[2]=.70F;
        }
        if(same(v.color,.22F,.29F,.31F)){v.color[0]=.12F;v.color[1]=.13F;v.color[2]=.14F;}
        // Every original road_flags/asset_material/structural value and position is preserved.
    }
    // 124 additional vertices maximum in all LODs, with no duplicate station body.
    if((end-first)/5U<56U)return;
    station_photo::Builder b{mesh,station.x,elevation,station.z,heading,rail_station_access_marker};
    const station_photo::Color roof{.12F,.13F,.14F,1},plaster{.79F,.77F,.70F,1},wood{.32F,.24F,.17F,1};
    using P=station_photo::Point;
    const auto cap=[&](double along,double lateral,double half_length,double half_width,double eave,double rise,bool swap){
        const auto point=[&](double a,double h,double w)->P{return swap?P{w,h,a}:P{a,h,w};};
        const double a=along-half_length,z=along+half_length,lo=lateral-half_width,hi=lateral+half_width;
        const auto face=[&](std::array<P,4> p,station_photo::Color tint){if(swap)std::reverse(p.begin(),p.end());b.face(p,tint,rail_station_painted_metal_surface);};
        face({point(a,eave,lo),point(a,eave+rise,lateral),point(z,eave+rise,lateral),point(z,eave,lo)},roof);
        face({point(a,eave+rise,lateral),point(a,eave,hi),point(z,eave,hi),point(z,eave+rise,lateral)},roof);
        face({point(a,eave,lo),point(a,eave,hi),point(a,eave+rise,lateral),point(a,eave,lo)},plaster);
        face({point(z,eave,hi),point(z,eave,lo),point(z,eave+rise,lateral),point(z,eave,hi)},plaster);
    };
    // Original flat deck is retained as the roof underlay; nothing crosses an opening.
    cap(0,side*8.9,4.90,2.0,rail::local_station_access::hall_floor+3.38,1.10,false);
    cap(0,(rail::local_station_access::bridge_first+rail::local_station_access::bridge_last)*.5,
        6.775,1.24,rail::local_station_access::bridge_floor+2.69,.45,true);
    const double low=rail::local_station_access::hall_floor,high=low+.50;
    const auto panel=[&](std::array<P,4> p){if(side<0)std::reverse(p.begin(),p.end());b.face(p,wood,rail_station_painted_metal_surface);};
    // Paint-thin wood-colour faces stay under the glazing and stop at genuine portals.
    panel({P{-4.75,low,side*10.805},P{4.75,low,side*10.805},P{4.75,high,side*10.805},P{-4.75,high,side*10.805}});
    panel({P{-4.755,low,side*7.1},P{-4.755,low,side*10.7},P{-4.755,high,side*10.7},P{-4.755,high,side*7.1}});
    for(auto span:std::array<std::array<double,2>,2>{{{-4.75,rail::local_station_access::paid_exit_first},{rail::local_station_access::paid_exit_last,4.75}}})
        panel({P{span[1],low,side*6.995},P{span[0],low,side*6.995},P{span[0],high,side*6.995},P{span[1],high,side*6.995}});
    for(auto span:std::array<std::array<double,2>,2>{{{7.0,7.5},{10.3,10.8}}})
        panel({P{4.755,low,side*span[1]},P{4.755,low,side*span[0]},P{4.755,high,side*span[0]},P{4.755,high,side*span[1]}});
    if((end-first)/5U<332U)return;
    // Withdraw the additional floating roof grid: actual gable views showed
    // new diagonal/zigzag artifacts. Preserve the original pitched roof verbatim.
    // Keep the existing 332v eligibility threshold so Far gains no new detail.
    const station_photo::Color board_joint{.23F,.18F,.13F,1};
    // Board joints stay on the exterior low panel, below every source window.
    for(unsigned i=0;i<17U;++i){
        // Stay inside the frontage's 10.81 m body-clearance edge. These
        // paint-thin joints used to protrude into the attached shop route.
        const double u=-4.5+double(i)*.56,w=side*10.807;
        std::array<P,4> q{{{u-.01,low+.025,w},{u+.01,low+.025,w},{u+.01,high-.025,w},{u-.01,high-.025,w}}};
        if(side<0)std::reverse(q.begin(),q.end());
        b.face(q,board_joint,rail_station_painted_metal_surface);
    }
    (void)lod;
}
}
