#pragma once

#include "engine/graphics/rail_render.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <span>

namespace metroplex::graphics::station_photo {

using Point = std::array<double,3>; // Along, height, lateral, in station metres.
using Color = std::array<float,4>;
inline constexpr Color steel{.30F,.34F,.33F,1}, black{.075F,.085F,.08F,1};
inline constexpr Color concrete{.53F,.54F,.51F,1}, timber{.39F,.25F,.14F,1};
inline constexpr Color pale{.73F,.75F,.69F,1}, yellow{.91F,.69F,.12F,1};

// Station geometry uses derivative normals. Do not use the actor packed-normal
// bit here: traffic=29 intentionally has no packed-normal decoding path.
struct Builder {
    RoadRenderMesh& mesh;
    double x, y, z, heading;
    std::uint32_t marker=rail_station_equipment_marker;
    void face(std::array<Point,4> points,Color color,std::uint32_t surface,
        std::array<std::array<double,2>,4> uv={}) const {
        const auto first=static_cast<std::uint32_t>(mesh.vertices.size());
        const double c=std::cos(heading),s=std::sin(heading);
        for(unsigned i=0;i<4;++i) {
            RoadRenderVertex v{};
            v.position[0]=static_cast<float>(x+points[i][0]*c-points[i][2]*s);
            v.position[1]=static_cast<float>(y+points[i][1]);
            v.position[2]=static_cast<float>(z+points[i][0]*s+points[i][2]*c);
            std::copy(color.begin(),color.end(),v.color);
            v.road_coordinates[0]=static_cast<float>(uv[i][0]);
            v.road_coordinates[1]=static_cast<float>(uv[i][1]);
            v.road_flags=surface<<road_render_surface_shift;
            v.asset_material=marker;
            mesh.vertices.push_back(v);mesh.structural_values.push_back(rail_station_visual_code);
        }
        // A tapering Far stair face can have a triangular end. Keep only
        // real-area triangles instead of emitting a zero-area second half.
        for(const auto tri:std::array<std::array<unsigned,3>,2>{{{0,1,2},{0,2,3}}}) {
            const auto&a=points[tri[0]],&p=points[tri[1]],&q=points[tri[2]];
            const Point u{p[0]-a[0],p[1]-a[1],p[2]-a[2]},v{q[0]-a[0],q[1]-a[1],q[2]-a[2]};
            const Point n{u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]};
            if(n[0]*n[0]+n[1]*n[1]+n[2]*n[2]>1.e-18)
                mesh.indices.insert(mesh.indices.end(),{first+tri[0],first+tri[1],first+tri[2]});
        }
    }
    void box(double u,double v,double h,double length,double width,double height,
        Color color,std::uint32_t surface=rail_station_painted_metal_surface) const {
        if(surface==rail_station_wood_surface) {
            // Timber needs distinct face coordinates: seat tops use the plank
            // width, while backrests use height across the grain. Shared box
            // corners otherwise collapse the entire vertical face to one row.
            std::array<Point,8> corners{};
            for(unsigned upper=0;upper<2;++upper)for(unsigned corner=0;corner<4;++corner)
                corners[upper*4+corner]={u+((corner==0||corner==3)?-.5:.5)*length,
                    h+upper*height,v+(corner<2?-.5:.5)*width};
            constexpr std::array<std::array<unsigned,4>,6> faces{{
                {0,1,2,3},{4,7,6,5},{0,4,5,1},{1,5,6,2},{2,6,7,3},{3,7,4,0}}};
            for(unsigned side=0;side<faces.size();++side) {
                std::array<Point,4> points{};
                std::array<std::array<double,2>,4> uv{};
                for(unsigned i=0;i<4;++i) {
                    points[i]=corners[faces[side][i]];
                    const auto& p=points[i];
                    uv[i]=side<2 ? std::array<double,2>{p[0],p[2]} :
                        std::array<double,2>{side==3||side==5 ? p[2] : p[0],p[1]};
                }
                face(points,color,surface,uv);
            }
            return;
        }
        const auto first=static_cast<std::uint32_t>(mesh.vertices.size());
        const double c=std::cos(heading),s=std::sin(heading);
        for(unsigned upper=0;upper<2;++upper)for(unsigned corner=0;corner<4;++corner) {
            const double a=u+((corner==0||corner==3)?-.5:.5)*length;
            const double b=v+(corner<2?-.5:.5)*width;
            RoadRenderVertex vert{};
            vert.position[0]=static_cast<float>(x+a*c-b*s);
            vert.position[1]=static_cast<float>(y+h+upper*height);
            vert.position[2]=static_cast<float>(z+a*s+b*c);
            std::copy(color.begin(),color.end(),vert.color);
            vert.road_coordinates[0]=static_cast<float>(a);
            vert.road_coordinates[1]=static_cast<float>(b);
            vert.road_flags=surface<<road_render_surface_shift;vert.asset_material=marker;
            mesh.vertices.push_back(vert);mesh.structural_values.push_back(rail_station_visual_code);
        }
        constexpr unsigned faces[]{0,1,2,0,2,3,4,6,5,4,7,6,0,4,5,0,5,1,
            1,5,6,1,6,2,2,6,7,2,7,3,3,7,4,3,4,0};
        for(auto i:faces)mesh.indices.push_back(first+i);
    }
    // A true round tube, including vertical runs. Six sides suffice for tiny
    // conduits/arms and are reduced to four sides at Medium.
    void tube(Point a,Point b,double radius,Color color,unsigned sides=6) const {
        Point axis{b[0]-a[0],b[1]-a[1],b[2]-a[2]};
        const double length=std::sqrt(axis[0]*axis[0]+axis[1]*axis[1]+axis[2]*axis[2]);
        if(length<1e-7)return;
        for(auto& n:axis)n/=length;
        Point cross=std::abs(axis[1])<.9?Point{-axis[2],0,axis[0]}:Point{axis[1],-axis[0],0};
        const double norm=std::sqrt(cross[0]*cross[0]+cross[1]*cross[1]+cross[2]*cross[2]);
        for(auto& n:cross)n/=norm;
        const Point other{axis[1]*cross[2]-axis[2]*cross[1],axis[2]*cross[0]-axis[0]*cross[2],axis[0]*cross[1]-axis[1]*cross[0]};
        const auto ring=[&](Point p,unsigned i){const double theta=2*std::numbers::pi*i/sides;
            for(unsigned k=0;k<3;++k)p[k]+=radius*(cross[k]*std::cos(theta)+other[k]*std::sin(theta));
            return p;
        };
        for(unsigned i=0;i<sides;++i)face({ring(a,i),ring(a,i+1),ring(b,i+1),ring(b,i)},color,rail_station_painted_metal_surface);
    }
    void path(std::span<const Point> points,double radius,Color color,unsigned sides=6) const {
        for(std::size_t i=1;i<points.size();++i)tube(points[i-1],points[i],radius,color,sides);
    }
};

inline bool enabled(const rail::RailStation& station) {
    return station.layout==rail::RailStationLayout::LocalThreeCar && !station.document_revision.bound() &&
        station.elevation_mode==rail::RailElevationMode::Surface && !rail::rail_station_has_civic_concourse(station);
}

inline bool central_enabled(const rail::RailStation& station) {
    return station.layout==rail::RailStationLayout::CentralTenCar && !station.document_revision.bound() &&
        station.elevation_mode==rail::RailElevationMode::Surface;
}

inline void far_platform_slab(Builder b,double offset,double length,double half_width,double deck) {
    // One closed box, independently coloured wall/top faces. No overlay,
    // fine finish UVs or open structural bay survives at city distance.
    b.marker=rail_station_boarding_deck_marker;
    const double a=-length*.5,c=length*.5,d=offset-half_width,e=offset+half_width;
    constexpr auto surface=rail_station_concrete_surface;
    b.face({Point{a,-.04,d},{c,-.04,d},{c,-.04,e},{a,-.04,e}},concrete,surface);
    b.face({Point{a,deck,d},{a,deck,e},{c,deck,e},{c,deck,d}},{.40F,.41F,.39F,1},surface);
    b.face({Point{a,-.04,d},{a,deck,d},{c,deck,d},{c,-.04,d}},concrete,surface);
    b.face({Point{a,-.04,e},{c,-.04,e},{c,deck,e},{a,deck,e}},concrete,surface);
    b.face({Point{a,-.04,d},{a,-.04,e},{a,deck,e},{a,deck,d}},concrete,surface);
    b.face({Point{c,-.04,d},{c,deck,d},{c,deck,e},{c,-.04,e}},concrete,surface);
}

inline void platform_slab(Builder b,double offset,double length,double half_width,double deck) {
    // Continuous load-bearing solid, with independent face materials. The
    // weathered vertical skin never replaces the slab or its boarding datum.
    b.marker=rail_station_boarding_deck_marker;
    const double a=-length*.5,c=length*.5,d=offset-half_width,e=offset+half_width;
    const double central_first=a+6.,central_last=c-6.,underside=deck-.22;
    // Terminal cantilever-deck bays reveal actual foundations, piers and
    // bracing. The central retaining body and complete top slab stay solid.
    b.box(0,offset,-.04,length-12.,half_width*2.-.004,underside+.04,concrete,rail_station_concrete_surface);
    for(double end:{-1.,1.}) {
        const double bay_u=end*(length*.5-3.0);
        for(double rail:{-1.,1.}) {
            const double rail_v=offset+rail*(half_width-.16);
            b.box(bay_u,rail_v,deck-.48,6.0,.32,.26,steel);
            for(double local:{-2.6,0.,2.6}) {
                b.box(bay_u+local,rail_v,-.04,.48,.30,.17,concrete,rail_station_concrete_surface);
                b.box(bay_u+local,rail_v,.13,.15,.15,deck-.61,steel);
            }
            for(double sign:{-1.,1.})
                b.tube({bay_u+sign*2.55,.18,rail_v},{bay_u+sign*.05,deck-.48,rail_v},.028,steel,6);
        }
        for(double local:{-2.6,0.,2.6})b.box(bay_u+local,offset,deck-.30,.17,half_width*2.-.16,.08,steel);
    }
    // Asphalt deck remains a continuous load-bearing 220 mm slab. Side
    // concrete beneath it is retained only in the central filled portion.
    const auto retaining_side=[&](double v,bool reverse) {
        std::array<Point,4> points{Point{central_first,-.04,v},{central_first,underside,v},
            {central_last,underside,v},{central_last,-.04,v}};
        std::array<std::array<double,2>,4> uv{{{central_first,deck+.04},{central_first,.22},
            {central_last,.22},{central_last,deck+.04}}};
        if(reverse){std::reverse(points.begin(),points.end());std::reverse(uv.begin(),uv.end());}
        b.face(points,concrete,rail_station_weathered_concrete_surface,uv);
    };
    retaining_side(d,false);retaining_side(e,true);
    b.face({Point{a,underside,d},{c,underside,d},{c,underside,e},{a,underside,e}},concrete,rail_station_concrete_surface);
    for(double side:{-1.,1.}) {
        const double v=offset+side*half_width;
        std::array<Point,4> points{Point{a,underside,v},{a,deck,v},{c,deck,v},{c,underside,v}};
        std::array<std::array<double,2>,4> uv{{{a,.22},{a,0},{c,0},{c,.22}}};
        if(side>0){std::reverse(points.begin(),points.end());std::reverse(uv.begin(),uv.end());}
        b.face(points,concrete,rail_station_weathered_concrete_surface,uv);
    }
    for(double u:{a,c}) {
        std::array<Point,4> points{Point{u,underside,d},{u,underside,e},{u,deck,e},{u,deck,d}};
        std::array<std::array<double,2>,4> uv{{{d,.22},{e,.22},{e,0},{d,0}}};
        if(u==c){std::reverse(points.begin(),points.end());std::reverse(uv.begin(),uv.end());}
        b.face(points,concrete,rail_station_weathered_concrete_surface,uv);
    }
    b.marker|=rail_station_light_pool_marker;
    b.face({Point{a,deck,d},{a,deck,e},{c,deck,e},{c,deck,d}},
        {.40F,.41F,.39F,1},rail_station_asphalt_surface,
        {{{-half_width,0},{half_width,0},{half_width,length},{-half_width,length}}});
}

inline void platform_edge_and_services(Builder b,double offset,double length,double half_width,
    double deck,CorridorRenderLod lod,double boarding_side=0.) {
    if(lod==CorridorRenderLod::Far)return;
    const double side=boarding_side==0.?(offset<0?-1.:1.):boarding_side;
    const double edge=offset-side*half_width;
    const double first=-length*.5+.40,last=length*.5-.40;
    // Edge plates stop before the end gate and lie entirely outboard of the
    // tactile band. Their grooves are metre-local material detail, not bars.
    b.marker=rail_station_platform_furniture_marker;
    std::array<Point,4> plate{Point{first,deck+.006,edge+side*.015},Point{first,deck+.006,edge+side*.27},
        Point{last,deck+.006,edge+side*.27},Point{last,deck+.006,edge+side*.015}};
    std::array<std::array<double,2>,4> plate_uv{{{first,0},{first,.255},{last,.255},{last,0}}};
    if(side<0){std::reverse(plate.begin(),plate.end());std::reverse(plate_uv.begin(),plate_uv.end());}
    b.face(plate,{.61F,.62F,.56F,1},rail_station_edge_plate_surface,plate_uv);
    b.box(0,edge+side*.025,deck+.009,last-first,.035,.008,{.94F,.20F,.095F,1},rail_station_matte_sign_surface);
    b.marker=rail_station_equipment_marker;
    const unsigned bays=std::max(1U,static_cast<unsigned>(std::ceil((length-1.2)/6.0)));
    const double start=-length*.5+.6,pitch=(length-1.2)/bays;
    // Cable remains below the platform nose; clamps mount to the actual
    // concrete wall. No cable or outlet rises into the train body envelope.
    const double cable_v=edge-side*.012;
    for(unsigned bay=0;bay<bays;++bay) {
        const double u=start+bay*pitch;
        const unsigned segments=lod==CorridorRenderLod::Near?5U:2U;
        for(unsigned segment=0;segment<segments;++segment) {
            const double t0=double(segment)/segments,t1=double(segment+1)/segments;
            const auto p=[&](double t){return Point{u+pitch*t,deck-.39-.13*std::sin(std::numbers::pi*t),cable_v};};
            b.tube(p(t0),p(t1),.009,black,lod==CorridorRenderLod::Near?5:4);
        }
        if(lod==CorridorRenderLod::Near)
            b.box(u,edge-side*.012,deck-.45,.055,.032,.14,steel);
    }
    if(lod!=CorridorRenderLod::Near)return;
    b.box(start+bays*pitch,edge-side*.012,deck-.45,.055,.032,.14,steel);
    const unsigned drains=std::max(1U,static_cast<unsigned>(std::ceil(length/24.0)));
    for(unsigned i=0;i<drains;++i) {
        double u=(length-4.0)*((i+.5)/drains-.5);
        // Construction reserves the shared standard-commuter waiting grid
        // before any service exists. Infrastructure must never move when a
        // service changes. Of the five supported lengths, only 205/245 m
        // need this fixed adjustment; other station meshes remain identical.
        constexpr auto clear_zones=[] {
            std::array<double,rail::default_rail_car_count*rail::commuter_door_offsets_metres.size()> result{};
            constexpr double pitch=rail::generic_commuter_car_length_metres+rail::train_coupling_gap_metres;
            for(unsigned car=0;car<rail::default_rail_car_count;++car)
                for(unsigned door=0;door<rail::commuter_door_offsets_metres.size();++door)
                    result[car*rail::commuter_door_offsets_metres.size()+door]=
                        (static_cast<double>(car)-(rail::default_rail_car_count-1U)*.5)*pitch+
                        rail::commuter_door_offsets_metres[door];
            return result;
        }();
        for(const double door:clear_zones)if(std::abs(u-door)<.57) {
            u+=u<door?-.80:.80;
            break;
        }
        // A grate closes the surface drain; a short scupper exits below the
        // coping. No rain particle/waterfall or unsupported hollow floor.
        b.box(u,edge+side*.78,deck+.003,.38,.22,.007,steel);
        for(unsigned slot=0;slot<6;++slot)
            b.box(u-.15+slot*.06,edge+side*.78,deck+.011,.018,.17,.003,black);
        b.box(u,edge-side*.010,deck-.26,.17,.028,.14,concrete,rail_station_concrete_surface);
        b.box(u,edge-side*.026,deck-.225,.105,.006,.072,black);
    }
}

inline void linked_bench(Builder b,double u,double v,double deck,double side,CorridorRenderLod lod) {
    b.marker=rail_station_platform_furniture_marker;
    const bool near_detail=lod==CorridorRenderLod::Near;
    // Two linked seats with shared metal rails. Back is at the rear edge,
    // facing the tracks; the seat is 450 mm above the real boarding slab.
    b.box(u,v,deck+.31,1.85,.055,.09,steel);
    for(double foot:{-.69,.69}) {
        const std::array<Point,5> leg{{{u+foot,deck+.015,v-side*.23},{u+foot,deck+.055,v-side*.08},
            {u+foot,deck+.15,v},{u+foot,deck+.32,v},{u+foot,deck+.40,v+side*.16}}};
        if(near_detail)b.path(leg,.032,steel);
        else b.box(u+foot,v,deck,.075,.18,.42,steel);
        b.box(u+foot,v,deck,.17,.48,.025,steel);
        b.box(u+foot,v,deck+.355,.065,.47,.045,steel);
    }
    const unsigned slats=near_detail?4U:1U;
    for(unsigned slat=0;slat<slats;++slat) {
        const double local=near_detail?-.19+slat*.125:0.;
        b.box(u,v+side*local,deck+.40,1.85,near_detail?.098:.47,.052,timber,rail_station_wood_surface);
    }
    for(double end:{-.85,.85})
        b.tube({u+end,deck+.35,v+side*.19},{u+end,deck+.98,v+side*.29},.025,steel,near_detail?6:4);
    for(unsigned slat=0;slat<(near_detail?3U:1U);++slat)
        b.box(u,v+side*(.24+(near_detail?slat*.018:.018)),deck+(near_detail?.61+slat*.135:.60),
            1.85,.055,near_detail?.105:.38,timber,rail_station_wood_surface);
    for(double arm:{-.91,0.,.91}) {
        const std::array<Point,5> curve{{{u+arm,deck+.42,v-side*.16},{u+arm,deck+.61,v-side*.19},
            {u+arm,deck+.65,v-side*.12},{u+arm,deck+.65,v+side*.14},{u+arm,deck+.58,v+side*.21}}};
        if(near_detail)b.path(curve,.023,steel);
        else b.box(u+arm,v,deck+.60,.05,.37,.06,steel);
    }
}

inline void end_equipment(Builder b,double offset,double length,double half_width,double deck,
    CorridorRenderLod lod) {
    if(lod==CorridorRenderLod::Far)return;
    const double side=offset<0?-1.:1.;
    // Both objects stand on the rear half of the slab, 1.6 m short of its
    // terminal barrier. They cannot obstruct boarding or become a public exit.
    const double u=side*(length*.5-1.65),v=offset+side*.73;
    b.marker=rail_station_equipment_marker;
    b.box(u,v,deck,.24,.24,.06,steel);
    b.box(u,v,deck+.06,.085,.085,2.10,black);
    // Face back toward the platform/crew sightline. A real cantilever
    // moves the transverse frame rearward while the pole stays off tactile
    // paving; its .61..1.39 m rear envelope clears the central walking aisle.
    const double panel_v=offset+side*1.0;
    const double c=std::cos(b.heading),s=std::sin(b.heading);
    Builder mirror_builder{b.mesh,b.x+c*u-s*panel_v,b.y,b.z+s*u+c*panel_v,
        b.heading-side*std::numbers::pi*.5,b.marker};
    b.box(u,(v+panel_v)*.5,deck+2.10,.12,std::abs(panel_v-v)+.12,.07,steel);
    mirror_builder.box(0,0,deck+2.02,.78,.16,.60,black);
    mirror_builder.face({Point{-.335,deck+2.07,-.081},{-.335,deck+2.56,-.081},
        {.335,deck+2.56,-.081},{.335,deck+2.07,-.081}},
        {.34F,.42F,.43F,1},rail_station_mirror_surface,{{{0,0},{0,.49},{.67,.49},{.67,0}}});
    if(lod==CorridorRenderLod::Near) {
        b.box(u,v,deck+2.10,.16,.16,.07,steel);
        // Painted diagonal bands wrap the four faces of the dark shaft,
        // rather than alternating detached horizontal collars.
        for(unsigned stripe=0;stripe<9;++stripe)for(unsigned face=0;face<4;++face) {
            const double h=deck+.12+stripe*.20+(face%2U?.085:0.);
            constexpr std::array<std::array<double,2>,4> corners{{
                {-.043,-.043},{.043,-.043},{.043,.043},{-.043,.043}}};
            const auto a=corners[face],next_corner=corners[(face+1)%4];
            const double rise=face%2==0?.085:-.085;
            b.face({Point{u+a[0],h,v+a[1]},{u+a[0],h+.09,v+a[1]},
                {u+next_corner[0],h+.09+rise,v+next_corner[1]},
                {u+next_corner[0],h+rise,v+next_corner[1]}},
                yellow,rail_station_matte_sign_surface);
        }
        const double cabinet_u=u-side*.87;
        b.box(cabinet_u,v,deck,.59,.43,.08,concrete,rail_station_concrete_surface);
        b.box(cabinet_u,v,deck+.08,.51,.35,1.03,pale);
        b.box(cabinet_u,v-side*.184,deck+.13,.45,.025,.89,steel);
        b.box(cabinet_u+.15,v-side*.204,deck+.56,.032,.026,.12,black);
        for(unsigned slot=0;slot<4;++slot)
            b.box(cabinet_u,v-side*.20,deck+.79+slot*.045,.30,.012,.012,black);
        const std::array<Point,3> feed{{{cabinet_u,deck+.09,v+side*.11},{cabinet_u,deck-.14,v+side*.11},
            {cabinet_u,deck-.14,offset-side*(half_width+.015)}}};
        // The buried section is an actual connection to the slab; do not draw
        // a horizontal conduit through the publicly visible walking surface.
        b.path(std::span<const Point>(feed.data(),2),.014,black,5);
    } else b.box(u-side*.87,v,deck,.51,.35,1.11,pale);
}

} // namespace metroplex::graphics::station_photo
