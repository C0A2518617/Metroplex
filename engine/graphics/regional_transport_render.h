#pragma once
#include "engine/graphics/building_surface_texture.h"
#include "engine/graphics/individual_visual.h"
#include "engine/transport/regional_transport.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace metroplex::graphics {
namespace regional_transport_art {
using Color=std::array<float,4>;
using Point=transport::TransportPoint;
constexpr Color ivory{.85F,.86F,.81F,1}, blue{.08F,.33F,.48F,1}, glass{.10F,.19F,.23F,1},
    dark{.075F,.08F,.08F,1}, steel{.42F,.46F,.46F,1}, white{.93F,.93F,.87F,1}, red{.77F,.17F,.12F,1};
struct Finish {
    std::uint32_t texture = 0;
    float repeats_per_metre = .25F;
    unsigned reflectivity = 0, roughness = 230;
    bool enabled = false;
    bool glazing = false;
};
struct Builder {
    RoadRenderMesh& mesh; Point origin; double angle;
    double cosine=std::cos(angle),sine=std::sin(angle);
    Point transform(Point p)const{return {origin.x+p.x*cosine+p.z*sine,origin.y+p.y,origin.z-p.x*sine+p.z*cosine};}
    void face(Point a,Point b,Point c,Point d,Color color,Finish finish = {}){
        const auto first=static_cast<std::uint32_t>(mesh.vertices.size());
        const auto along = Point{b.x-a.x,b.y-a.y,b.z-a.z};
        const auto across = Point{d.x-a.x,d.y-a.y,d.z-a.z};
        const auto u = std::max(.001,std::hypot(along.x,along.y,along.z));
        const auto w = std::max(.001,std::hypot(across.x,across.y,across.z));
        for (const auto local : {a,b,c,d}) {
            const auto p = transform(local);
            RoadRenderVertex vertex{};
            vertex.position[0] = static_cast<float>(p.x);
            vertex.position[1] = static_cast<float>(p.y);
            vertex.position[2] = static_cast<float>(p.z);
            std::copy(color.begin(),color.end(),vertex.color);
            if (finish.enabled) {
                const Point delta{local.x-a.x,local.y-a.y,local.z-a.z};
                vertex.road_coordinates[0] = static_cast<float>((delta.x*along.x+delta.y*along.y+delta.z*along.z)/u)*finish.repeats_per_metre;
                vertex.road_coordinates[1] = static_cast<float>((delta.x*across.x+delta.y*across.y+delta.z*across.z)/w)*finish.repeats_per_metre;
                vertex.road_flags = 0x80000000U | finish.reflectivity | (finish.roughness<<8U);
                vertex.authored_texture_id = finish.glazing ?
                    pack_authored_building_metadata(surface_glass,0U,AuthoredBuildingMaterial::WindowGlass,0U) : finish.texture;
            }
            mesh.vertices.push_back(vertex);
            mesh.structural_values.push_back(0);
        }
        for(auto i:{0U,1U,2U,0U,2U,3U})mesh.indices.push_back(first+i);
    }
    void box(double x,double y,double z,double w,double h,double l,Color color,Finish finish = {}){
        const double a=x-w/2,b=x+w/2,c=z-l/2,d=z+l/2,e=y+h;
        face({a,y,c},{b,y,c},{b,e,c},{a,e,c},color,finish);face({b,y,d},{a,y,d},{a,e,d},{b,e,d},color,finish);
        face({a,y,d},{a,y,c},{a,e,c},{a,e,d},color,finish);face({b,y,c},{b,y,d},{b,e,d},{b,e,c},color,finish);
        face({a,e,c},{b,e,c},{b,e,d},{a,e,d},color,finish);face({a,y,d},{b,y,d},{b,y,c},{a,y,c},color,finish);
    }
    void wheel(double x,double y,double z,double radius,double width){
        for(int i=0;i<12;++i){const auto a=i*std::numbers::pi/6,b=(i+1)*std::numbers::pi/6;
            face({x-width/2,y+std::sin(a)*radius,z+std::cos(a)*radius},{x+width/2,y+std::sin(a)*radius,z+std::cos(a)*radius},{x+width/2,y+std::sin(b)*radius,z+std::cos(b)*radius},{x-width/2,y+std::sin(b)*radius,z+std::cos(b)*radius},dark);
            face({x-width/2,y,z},{x-width/2,y+std::sin(b)*radius,z+std::cos(b)*radius},{x-width/2,y+std::sin(a)*radius,z+std::cos(a)*radius},{x-width/2,y,z},steel);
            face({x+width/2,y,z},{x+width/2,y+std::sin(a)*radius,z+std::cos(a)*radius},{x+width/2,y+std::sin(b)*radius,z+std::cos(b)*radius},{x+width/2,y,z},steel);}
    }
};
inline void bus(Builder& b){
    b.box(0,.52,0,2.45,2.05,10.4,ivory);b.box(0,.7,0,2.47,.5,10.42,blue);b.box(0,2.57,-.3,2.4,.18,9.5,ivory);
    for(int side:{-1,1}){for(int i=0;i<6;++i)b.box(side*1.234,1.55,-3.95+i*1.35,.022,.88,1.17,glass);
        for(double z:{-3.25,3.25})b.wheel(side*1.15,.54,z,.51,.3);}
    b.box(0,1.5,5.22,2.12,.91,.025,glass);b.box(0,2.22,5.24,1.25,.20,.03,dark);
    b.box(0,1.64,-5.22,1.95,.72,.025,glass);b.box(0,2.76,-.5,1.3,.22,1.6,steel);
    for(int side:{-1,1}){b.box(side*.86,.92,5.24,.34,.22,.04,white);b.box(side*.93,.92,-5.24,.18,.28,.04,red);b.box(side*1.4,1.98,4.65,.18,.38,.25,dark);}
    b.box(-1.25,.62,3.5,.04,1.78,1.05,glass);b.box(-1.25,.62,.5,.04,1.78,1.22,glass);
}
inline void ferry(Builder& b){
    b.box(0,-.65,-1,8,1.3,24,blue);
    b.face({-4,-.65,11},{0,-.65,16},{0,.65,16},{-4,.65,11},blue);
    b.face({0,-.65,16},{4,-.65,11},{4,.65,11},{0,.65,16},blue);
    b.face({-4,.65,11},{0,.65,16},{4,.65,11},{4,.65,10},ivory);
    b.box(0,.65,-2,7.6,.22,21,ivory);b.box(0,.87,-2,6.2,2.45,15,white);b.box(0,3.32,-1,6.5,.22,17,ivory);
    b.box(0,3.54,4,5.4,2,5,white);b.box(0,4.18,6.52,4.9,.94,.03,glass);
    for(int side:{-1,1})for(int i=0;i<8;++i)b.box(side*3.12,1.7,-8.2+i*1.8,.03,.95,1.25,glass);
    b.box(0,3.6,-5,1.5,2.2,2.2,blue);b.box(0,5.54,3.5,.16,2.9,.16,steel);
    for(int side:{-1,1})for(int i=0;i<12;++i)b.box(side*3.65,1,-10+i*1.8,.075,.95,.075,white);
    b.box(0,3.65,-1.8,2.1,.65,4.4,red);
}
inline void aircraft(Builder& b){
    // A compact regional turboprop: faceted oval fuselage, swept wings,
    // engines, tailplane and landing gear remain legible at city scale.
    constexpr int sides=12;
    const std::array<double,5> zs{-11,-7,5,9,11},rs{.12,1.25,1.3,.8,.04};
    for(int ring=1;ring<5;++ring)for(int i=0;i<sides;++i){const auto a=i*2*std::numbers::pi/sides,c=(i+1)*2*std::numbers::pi/sides;
        b.face({std::cos(a)*rs[ring-1],2.2+std::sin(a)*rs[ring-1],zs[ring-1]},{std::cos(c)*rs[ring-1],2.2+std::sin(c)*rs[ring-1],zs[ring-1]},{std::cos(c)*rs[ring],2.2+std::sin(c)*rs[ring],zs[ring]},{std::cos(a)*rs[ring],2.2+std::sin(a)*rs[ring],zs[ring]},ivory);}
    for(int sign:{-1,1}){
        b.face({0,2.3,3},{sign*11.5,2.45,-.8},{sign*10.8,2.35,-3.4},{0,2.15,-1},ivory);
        b.face({0,2.15,-1},{sign*10.8,2.35,-3.4},{sign*11.5,2.45,-.8},{0,2.3,3},ivory);
        b.box(sign*3.8,1.25,1.8,1.3,1.3,3.9,blue);b.box(sign*3.8,1.8,3.84,.14,.14,2,dark);
        b.box(sign*3.8,1.1,3.86,.12,2.6,.12,dark);b.box(sign*3.8,2.32,3.86,2.6,.12,.12,dark);
        b.face({0,2.8,-7},{sign*4.8,2.9,-8.7},{sign*4.6,2.8,-10},{0,2.7,-9},blue);
        for(int i=0;i<10;++i)b.box(sign*1.27,2.55,-5+i*1.05,.025,.34,.42,glass);
        b.wheel(sign*1.5,.42,-1,.35,.22);
    }
    b.face({0,2.9,-7},{0,7.1,-9.4},{0,7,-10.6},{0,2.8,-10.4},blue);b.face({.03,2.8,-10.4},{.03,7,-10.6},{.03,7.1,-9.4},{.03,2.9,-7},blue);
    b.box(0,2.75,8.5,1.3,.5,1.4,glass);b.wheel(0,.35,7,.3,.2);
}
inline void bus_stop(Builder& b,transport::BusStopStyle style){
    constexpr Color green{.16F,.36F,.27F,1}, cream{.92F,.90F,.82F,1},
        frame{.24F,.27F,.25F,1}, wood{.43F,.29F,.19F,1}, safety{.82F,.66F,.28F,1};
    const bool shelter=style==transport::BusStopStyle::Shelter;
    const double pole_z=shelter?2.59:0.0;
    const double pole_x=shelter?-.35:0.0;
    constexpr Finish metal{surface_painted_metal,.25F,30,161,true};
    constexpr Finish print{surface_paint,.25F,9,189,true};
    constexpr Finish timber{surface_wood,.25F,12,175,true};
    constexpr Finish panel{surface_glass,.25F,98,74,true,true};
    b.box(pole_x,0,pole_z,.40,.09,.30,steel,metal);
    b.box(pole_x,.09,pole_z,.07,2.30,.07,frame);
    // A shallow round stop plate, with an operator strip and a small two-faced timetable.
    for(unsigned side=0;side<2;++side)for(unsigned i=0;i<12;++i){
        const double a=i*std::numbers::pi/6, c=(i+1)*std::numbers::pi/6;
        const double z=pole_z+(side?.038:-.038);
        const Point center{pole_x,2.25,z};
        const Point p{pole_x+.24*std::cos(a),2.25+.24*std::sin(a),z};
        const Point q{pole_x+.24*std::cos(c),2.25+.24*std::sin(c),z};
        b.face(center,side?q:p,side?p:q,center,cream);
    }
    for(double side:{-1.0,1.0}){
        b.box(pole_x,2.32,pole_z+side*.043,.38,.085,.012,green);
        b.box(pole_x,2.16,pole_z+side*.043,.25,.040,.012,frame);
        b.box(pole_x,1.12,pole_z+side*.047,.38,.44,.035,cream,print);
        b.box(pole_x,1.47,pole_z+side*.067,.35,.073,.012,green);
        for(unsigned row=0;row<5;++row)
            b.box(pole_x,1.18+.048*row,pole_z+side*.068,.30,.011,.009,steel);
    }
    if(!shelter)return;
    b.box(0,.00,0,1.62,.035,5.55,{.49F,.49F,.45F,1});
    for(double z:{-2.33,-.05,2.23})b.box(.65,.035,z,.095,2.43,.095,frame);
    b.box(0,2.42,-.05,1.63,.13,5.45,cream,metal);
    b.box(-.78,2.39,-.05,.065,.165,5.49,green);
    b.box(.72,2.38,-.05,.07,.18,5.49,frame);
    // Low wind screens and narrow opaque stripes keep the shelter legible
    // without adding a separate transparent render pass.
    for(double z:{-1.2,1.1}){
        b.box(.66,.62,z,.042,1.43,2.16,{.38F,.53F,.52F,1},panel);
        b.box(.63,1.36,z,.023,.034,2.14,cream);
        b.box(.63,.72,z,.025,.032,2.14,steel);
    }
    for(double z:{-1.5,1.3})b.box(.20,.035,z,.07,.42,.10,frame);
    for(unsigned i=0;i<3;++i)b.box(.045+i*.13,.44,-.1,.10,.065,3.30,wood,timber);
    b.box(.40,.62,-.1,.065,.16,3.25,wood,timber);
    b.box(-.21,2.385,-1.05,.085,.025,1.75,{.88F,.85F,.66F,1});
    for(unsigned i=0;i<7;++i)b.box(-.67,.037,-.81+.23*i,.23,.013,.09,safety);
}

#include "engine/graphics/regional_transport_terminals.inl"

inline void facility(Builder& b,transport::RegionalTransportKind kind,
    transport::BusStopStyle stop_style=transport::BusStopStyle::LegacyShelter){
    using K=transport::RegionalTransportKind;
    const auto first = b.mesh.vertices.size();
    constexpr Finish concrete{surface_concrete,.25F,12,209,true};
    constexpr Finish asphalt{surface_asphalt,.25F,7,231,true};
    constexpr Finish cladding{surface_tile,.25F,21,186,true};
    constexpr Finish metal_roof{surface_metal_roof,.25F,32,168,true};
    constexpr Finish window{surface_glass,.25F,96,65,true,true};
    if(kind==K::BusStop){
        if(stop_style!=transport::BusStopStyle::LegacyShelter){
            bus_stop(b,stop_style);
            fill_building_surface_images(b.mesh,surface_painted_metal,first);
            return;
        }
        b.box(0,.02,0,2.1,.12,5.5,{.58F,.6F,.58F,1},concrete);
        for(double z:{-2.3,2.3})b.box(.8,.14,z,.09,2.45,.09,steel);
        b.box(0,2.59,0,2.2,.14,5.7,blue,metal_roof);b.box(.8,.55,0,.08,1.7,4.9,{.38F,.53F,.56F,1},window);
        b.box(.2,.58,0,.55,.12,3,ivory);b.box(-.9,0,3.1,.08,2.8,.08,steel);b.box(-.9,2.3,3.1,.55,.65,.08,blue);
    }else if(kind==K::Harbor){
        b.box(0,-1.2,0,28,1.4,36,{.5F,.5F,.45F,1},concrete);
        b.box(0,.2,-7,15,4,10,ivory,cladding);b.box(0,4.2,-7,17,.35,12,blue,metal_roof);
        b.box(0,1.2,-1.98,11,2,.04,glass,window);b.box(0,.22,20,4,.3,20,steel,concrete);
        for(int sign:{-1,1})for(int i=0;i<5;++i)b.box(sign*12.5,.2,-14+i*7,.4,.75,.4,dark);
        b.box(9,.2,4,.15,7,.15,steel);b.box(9,5.9,4,3,.8,.08,blue);
    }else if(kind==K::CargoPort){
        cargo_terminal(b);
    }else if(kind==K::RegionalAirport){
        regional_air_terminal(b);
    }else if(kind==K::Airfield){
        b.box(0,-.05,0,26,.12,320,{.19F,.21F,.22F,1},asphalt);
        for(int i=0;i<20;++i)b.box(0,.08,-143+i*15,.4,.012,7,white);
        for(int sign:{-1,1})for(int i=0;i<5;++i)b.box(sign*(2+i*1.6),.08,-137,1,.012,14,white);
        b.box(30,.05,-45,32,.08,60,{.34F,.35F,.34F,1},concrete);
        b.box(47,.12,-48,16,4.2,26,ivory,cladding);b.box(47,4.32,-48,18,.28,28,blue,metal_roof);
        b.box(38.95,1.2,-48,.06,2.2,20,glass,window);
        b.box(56,.12,-23,6,10,6,ivory,cladding);b.box(56,10.12,-23,8,2.5,8,glass,window);
        b.box(56,12.62,-23,9,.3,9,blue,metal_roof);
        b.box(-20,0,-100,.1,7,.1,steel);b.box(-17.5,6.4,-100,5,.5,.5,red);
        for(int side:{-1,1})for(int i=0;i<17;++i)b.box(side*13.7,.15,-152+i*19,.25,.18,.25,{.83F,.76F,.39F,1});
    }
    fill_building_surface_images(b.mesh,surface_painted_metal,first);
}

// Physical border markers give a player a visible landmark to find when the
// outside connection is selected from the transport panel. The names remain
// authoritative in that panel; sea and air links need no floating structures.
inline void outside_marker(Builder& b,transport::OutsideConnectionKind kind){
    if(kind==transport::OutsideConnectionKind::Road){
        b.box(-1.5,0,0,.16,4.7,.16,steel);b.box(1.5,0,0,.16,4.7,.16,steel);
        b.box(0,3.25,0,3.5,1.35,.16,blue);
        b.box(0,4.25,-.09,3.15,.055,.025,white);
        b.box(-.7,3.65,-.09,1.1,.07,.025,white);
        b.box(.65,3.65,-.09,1.1,.07,.025,white);
    }else if(kind==transport::OutsideConnectionKind::Rail){
        b.box(0,0,0,.18,3.9,.18,steel);
        b.box(0,2.55,-.02,.75,1.05,.16,white);
        b.box(0,3.23,-.11,.56,.12,.03,red);
        b.box(0,2.92,-.11,.46,.07,.03,dark);
    }
}
}

struct RegionalBusRoutePreview {
    RoadRenderMesh mesh;
    std::size_t stops_rendered=0,path_sections=0;
};

// Render the already-solved road route, including any valid legs of an
// incomplete draft. No straight line is invented for a disconnected leg.
inline RegionalBusRoutePreview build_regional_bus_route_preview(
    const transport::BusRoute& route,
    std::span<const transport::RegionalTransportFacility> facilities,
    std::span<const std::uint64_t> stops,const transport::TransportHeight& height,
    std::array<float,4> color,std::array<float,4> accent) {
    RegionalBusRoutePreview result;
    auto& mesh=result.mesh;
    color[3]=.90F;accent[3]=.96F;
    const auto add_vertex=[&](double x,double y,double z,const std::array<float,4>& tint) {
        RoadRenderVertex vertex{};
        vertex.position[0]=static_cast<float>(x);vertex.position[1]=static_cast<float>(y);
        vertex.position[2]=static_cast<float>(z);
        std::copy(tint.begin(),tint.end(),vertex.color);
        vertex.asset_material=data_overlay_material_marker;
        mesh.vertices.push_back(vertex);mesh.structural_values.push_back(0U);
    };
    for(const auto& leg:route.legs)for(std::size_t index=1;index<leg.path.size();++index) {
        const auto& from=leg.path[index-1].position;const auto& to=leg.path[index].position;
        const double dx=to.x-from.x,dz=to.z-from.z,length=std::hypot(dx,dz);
        if(!std::isfinite(length)||length<1e-6)continue;
        const double nx=-dz/length,nz=dx/length;
        const auto sections=static_cast<std::size_t>(std::clamp(std::ceil(length/2.0),1.0,2048.0));
        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
        for(std::size_t step=0;step<=sections;++step) {
            const double t=static_cast<double>(step)/sections;
            const double x=std::lerp(from.x,to.x,t),z=std::lerp(from.z,to.z,t);
            const double sample=std::isfinite(from.y)&&std::isfinite(to.y)?std::lerp(from.y,to.y,t):
                height?height(x,z):0.0;
            const double y=(std::isfinite(sample)?sample:0.0)+.45;
            constexpr double half_width=.95;
            add_vertex(x+nx*half_width,y,z+nz*half_width,color);
            add_vertex(x-nx*half_width,y,z-nz*half_width,color);
        }
        for(std::uint32_t step=0;step<sections;++step) {
            const auto a=base+step*2U,b=a+2U;
            mesh.indices.insert(mesh.indices.end(),{a,b,b+1U,a,b+1U,a+1U});
        }
        result.path_sections+=sections;
    }
    for(const auto id:stops) {
        const auto found=std::find_if(facilities.begin(),facilities.end(),[&](const auto& f){
            return f.id==id && f.kind==transport::RegionalTransportKind::BusStop;});
        if(found==facilities.end())continue;
        ++result.stops_rendered;
        // A raised ring remains distinct from the shelter and its approach;
        // a small vertical marker stays legible from oblique cameras.
        constexpr std::uint32_t sides=24U;
        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
        for(std::size_t i=0;i<sides;++i) {
            const double a=2.0*std::numbers::pi*static_cast<double>(i)/sides;
            for(double radius:{4.25,4.85}) {
                const double x=found->position.x+std::cos(a)*radius,z=found->position.z+std::sin(a)*radius;
                const double sample=height?height(x,z):found->position.y;
                add_vertex(x,(std::isfinite(sample)?sample:found->position.y)+.38,z,accent);
            }
        }
        for(std::uint32_t i=0;i<sides;++i) {
            const auto a=base+i*2U,b=base+((i+1U)%sides)*2U;
            mesh.indices.insert(mesh.indices.end(),{a,b,b+1U,a,b+1U,a+1U});
        }
        regional_transport_art::Builder marker{mesh,found->position,0};
        marker.box(0,2.7,0,.35,3.7,.35,accent);
        marker.box(0,5.7,0,1.4,1.4,1.4,accent);
    }
    for(auto& vertex:mesh.vertices)vertex.asset_material=data_overlay_material_marker;
    return result;
}

inline RoadRenderMesh build_regional_transport_static(const transport::RegionalTransport& system,
    const transport::TransportHeight& height) {
    RoadRenderMesh mesh;
    for(const auto& f:system.state().facilities){
        regional_transport_art::Builder b{mesh,f.position,f.rotation};regional_transport_art::facility(b,f.kind,f.bus_curb.style);
    }
    for(const auto& p:system.state().connections){
        if(p.kind!=transport::OutsideConnectionKind::Road && p.kind!=transport::OutsideConnectionKind::Rail)continue;
        const double offset=p.kind==transport::OutsideConnectionKind::Road?14.0:4.0;
        const double x=p.position.x+offset,z=p.position.z+(p.position.z<0?9.0:-9.0);
        const double y=height?height(x,z):p.position.y;
        regional_transport_art::Builder b{mesh,{x,y,z},p.position.z<0?std::numbers::pi:0.0};
        regional_transport_art::outside_marker(b,p.kind);
    }
    return mesh;
}

inline IndividualVisualBatch build_regional_transport_vehicles(const transport::RegionalTransport& system,
    const transport::TransportHeight& height,double center_x,double center_z,double radius=5000) {
    IndividualVisualBatch result;
    for(const auto& v:system.vehicles(height)){if(std::hypot(v.position.x-center_x,v.position.z-center_z)>radius)continue;
        const auto first_vertex=result.mesh.vertices.size(),first_index=result.mesh.indices.size();
        regional_transport_art::Builder b{result.mesh,v.position,v.heading};
        if(v.kind==transport::RegionalTransportKind::BusStop)regional_transport_art::bus(b);
        else if(v.kind==transport::RegionalTransportKind::Harbor)regional_transport_art::ferry(b);
        else if(v.kind==transport::RegionalTransportKind::CargoPort)regional_transport_art::container_ship(b);
        else regional_transport_art::aircraft(b);
        result.vehicles.push_back(make_individual_visual_range(result.mesh,v.id,5,{static_cast<float>(v.position.x),static_cast<float>(v.position.y),static_cast<float>(v.position.z)},first_vertex,first_index));
    }
    return result;
}
} // namespace metroplex::graphics
