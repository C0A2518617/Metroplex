#include "engine/graphics/rail_render.h"
#include "station_geometry_probe.h"
#include "station_text_probe.h"
#include <tuple>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <map>
#include <numbers>
#include <numeric>
#include <stdexcept>
#include <string>
#include <vector>

using namespace metroplex;
namespace {
using namespace station_geometry_test;

void check_paid_route(const graphics::RoadRenderMesh&mesh,const rail::RailStation&station,double angle,graphics::CorridorRenderLod lod){
    const MeshProbe probe(mesh,station,angle);
    const double side=(station.id&1U)?1.:-1.;
    constexpr double deck=graphics::rail_station_boarding_height;
    constexpr double bridge=6.12;
    // The ground-to-hall approach is the sole public stair. Its final landing
    // does not enter either platform through the old rear fence opening.
    probe.path({11.4,.16,side*8.35},{10.65,.16,side*8.35},"outside approach apron");
    for(unsigned step=0;step<8;++step){
        const double u=10.35-(step+.5)*.35;
        if(lod==graphics::CorridorRenderLod::Far) {
            const double y=.16+(deck-.16)*(step+.5)/8.;
            probe.incline_walk(u,side*8.35,y,-(deck-.16)/2.8,.16,deck,"Far external proxy",.12,.26);
        } else {
            const double y=.16+(deck-.16)*(step+1)/8.;
            probe.walk(u,side*8.35,y,"external stair tread",.12,.26);
        }
    }
    if(lod==graphics::CorridorRenderLod::Far) {
        probe.incline_walk(10.35,side*8.35,.16,-(deck-.16)/2.8,.16,deck,"Far outside lower join",.12,.26);
        probe.incline_walk(7.55,side*8.35,deck,-(deck-.16)/2.8,.16,deck,"Far outside upper join",.12,.26);
    }
    probe.path({7.2,deck,side*8.35},{5.1,deck,side*8.35},"public upper landing");
    probe.path({5.1,deck,side*8.35},{5.1,deck,side*8.9},"entry alignment");
    // A real 0.6 m human-width route must pass the wall opening and one IC
    // gate lane before reaching the shared paid hall. Both lanes are checked.
    for(double lane:{8.25,9.55}){
        probe.path({5.1,deck,side*lane},{-.5,deck,side*lane},"full 1.20 m entrance and IC lane",.26,.60);
    }
    probe.path({-.5,deck,side*8.15},{-2.5,deck,side*8.15},"paid hall interior");
    probe.path({-2.5,deck,side*8.15},{-2.5,deck,side*5.87},"paid exit and supported platform link");
    probe.path({-2.5,deck,side*5.87},{-5.3,deck,side*5.87},"near platform to stair");
    // Twenty-eight equal risers, separated by a full 1.4 m landing. Tread
    // centres and physical supporting faces, not a decorative sloped slab,
    // establish both flights. One riser is under 180 mm, run is 300 mm.
    const double rise=(bridge-deck)/28.;require(rise<=.18,"bridge riser exceeds 180 mm");
    for(double platform_side:{-1.,1.}){
        const double v=platform_side*5.87;
        for(unsigned flight=0;flight<2;++flight)for(unsigned step=0;step<14;++step){
            const double begin=flight==0?-5.6:-11.2;
            const double u=begin-(step+.5)*.3;
            if(lod==graphics::CorridorRenderLod::Far) {
                const double y=deck+rise*(flight*14+step+.5);
                probe.incline_walk(u,v,y,-rise/.3,deck+rise*flight*14,deck+rise*(flight+1)*14,
                    "Far full-width flight proxy");
            } else {
                const double y=deck+rise*(flight*14+step+1);
                probe.walk(u,v,y,"full 1.20 m footbridge stair tread",.115,.60);
            }
        }
        probe.path({-10.08,deck+14*rise,v},{-10.92,deck+14*rise,v},"intermediate stair landing");
        probe.path({lod==graphics::CorridorRenderLod::Far?-15.55:-15.25,bridge,v},
            {-16.5,bridge,v},"straight full 1.20 m top stair mouth",.115,.60);
        if(lod==graphics::CorridorRenderLod::Far)for(unsigned flight=0;flight<2;++flight) {
            const double begin=flight==0?-5.6:-11.2;
            const double low=deck+rise*flight*14,high=deck+rise*(flight+1)*14;
            probe.incline_walk(begin,v,low,-rise/.3,low,high,"Far lower flight join");
            probe.incline_walk(begin-4.2,v,high,-rise/.3,low,high,"Far upper flight join");
        }
        // The platform is 2.90 m wide overall. The separate trackside aisle
        // stays passable while the stair occupies its outboard portion.
        probe.path({-18.2,deck,platform_side*4.55},{-4.4,deck,platform_side*4.55},"trackside passing aisle",.26,.40);
    }
    probe.path({-16.5,bridge,-5.87},{-16.5,bridge,5.87},"cross-track bridge",.65,.26);
    // Complete the paid route down to the far platform rather than assuming
    // that mirroring the visible near stairs produced a second usable exit.
    probe.path({-5.3,deck,-side*5.87},{-3.8,deck,-side*5.87},"far platform arrival");
    // Both former rear entrances now have a continuous barrier. At 1.0 m
    // above deck, wires may leave holes, so test the continuous top rail.
    for(double platform_side:{-1.,1.})for(double u=4.85;u<7.5;u+=.15)
        require(probe.obstructed({{u-.06,deck+1.745,platform_side*6.59-.08},{u+.06,deck+1.835,platform_side*6.59+.08}},graphics::rail_station_boundary_marker),"old unpaid rear entry remains open");
    // No direct ground-to-platform stair can remain opposite the hall.
    require(probe.floor(9.825,-side*8.35,.60)<.3,"opposite public stair remains an unpaid bypass");
    std::array<unsigned,2> reader_body_vertices{};
    std::array<Box,2> reader_bodies;
    for(const auto&vertex:mesh.vertices) {
        if(!(vertex.asset_material&graphics::rail_station_gate_detail_marker))continue;
        if(std::abs(vertex.color[0]-.38F)>1e-5||std::abs(vertex.color[1]-.43F)>1e-5||std::abs(vertex.color[2]-.42F)>1e-5)continue;
        const double x=vertex.position[0]-station.x,z=vertex.position[2]-station.z;
        const Point point{x*std::cos(angle)+z*std::sin(angle),vertex.position[1]-station.elevation,-x*std::sin(angle)+z*std::cos(angle)};
        const unsigned lane=std::abs(point[2])<8.9?0U:1U;
        ++reader_body_vertices[lane];reader_bodies[lane].add(point);
    }
    for(unsigned lane=0;lane<2;++lane) {
        require(reader_body_vertices[lane]>=8U,"missing physical IC reader body faces");
        const auto&body=reader_bodies[lane];
        require(std::abs(body.high[0]-body.low[0]-.38)<epsilon&&std::abs(body.high[2]-body.low[2]-.30)<epsilon&&
            std::abs(body.low[1]-deck)<epsilon&&std::abs(body.high[1]-deck-.98)<epsilon,"IC reader body lost its physical stand dimensions");
    }
    // Reader shells must be closed geometry, with a single physical volume.
    // At Near the 15 mm bevels replace the box instead of wrapping a hidden
    // square core; Medium/Far retain their cheap twelve-triangle stand.
    using Quantized=std::array<long long,3>;
    for(unsigned lane=0;lane<2;++lane) {
        const auto&body=reader_bodies[lane];std::map<std::pair<Quantized,Quantized>,unsigned> edges;
        unsigned faces=0;double volume=0;
        for(const auto&t:probe.triangles) {
            if(!(t.markers&graphics::rail_station_gate_detail_marker)||std::abs(t.color[0]-.38F)>1e-5||std::abs(t.color[1]-.43F)>1e-5||std::abs(t.color[2]-.42F)>1e-5)continue;
            bool inside=true;for(unsigned a=0;a<3;++a)inside&=t.bounds.low[a]>=body.low[a]-epsilon&&t.bounds.high[a]<=body.high[a]+epsilon;
            if(!inside)continue;
            ++faces;volume+=dot(t.p[0],cross(t.p[1],t.p[2]))/6.;
            for(unsigned i=0;i<3;++i){Quantized a{},b{};for(unsigned k=0;k<3;++k){a[k]=std::llround(t.p[i][k]*10000);b[k]=std::llround(t.p[(i+1)%3][k]*10000);}if(b<a)std::swap(a,b);++edges[{a,b}];}
        }
        require(faces==(lod==graphics::CorridorRenderLod::Near?44U:12U),"IC stand has missing bevel faces or an overlapping square core: actual triangles="+std::to_string(faces));
        for(const auto&[edge,count]:edges){(void)edge;require(count==2,"IC body is not a watertight single shell");}
        require(std::abs(volume)>.95*.38*.30*.98&&std::abs(volume)<=.38*.30*.98+epsilon,"IC stand volume is missing or duplicated");
    }
    if(lod==graphics::CorridorRenderLod::Near) {
        // Preserve actual visible IC and direction labels, including their
        // asymmetric source-font strokes, on each approaching viewer's side.
        for(unsigned lane=0;lane<2;++lane) {
            const double face=lane==0?1.:-1.;
            const double centre_v=side*(lane==0?7.48:10.32);
            for(unsigned label=0;label<2;++label) {
                std::vector<Triangle> glyphs;
                const double low=deck+(label==0?.73:.59),high=deck+(label==0?.898:.716);
                for(const auto&t:probe.triangles) {
                    if((t.markers&(graphics::rail_station_gate_detail_marker|graphics::rail_name_text_marker))!=
                        (graphics::rail_station_gate_detail_marker|graphics::rail_name_text_marker))continue;
                    if(std::abs(t.bounds.low[0]-(2.25+.231*face))>.012||t.bounds.low[1]<low-.002||t.bounds.high[1]>high+.002||
                        t.bounds.low[2]<centre_v-.22||t.bounds.high[2]>centre_v+.22)continue;
                    glyphs.push_back(t);
                }
                check_source_text(glyphs,label==0?"IC":lane==0?"IN":"OUT",2,face,
                    label==0?"IC reader label":"reader IN/OUT label");
            }
        }
    }
    const auto site=rail::rail_station_site_layout(station,angle);
    for(std::size_t i=0;i<mesh.vertices.size();++i)if(mesh.structural_values[i]==graphics::rail_station_visual_code)
        require(rail::rail_station_site_contains_point(site,mesh.vertices[i].position[0],mesh.vertices[i].position[2],epsilon),"paid access escaped protected site");
    // Keep every station triangle out of the full running-car/pantograph
    // envelope. Catenary-owned triangles are checked separately by the route.
    for(const auto&t:probe.triangles)if(t.code==graphics::rail_station_visual_code)
        for(unsigned track=0;track<2;++track){const double v=rail::rail_station_track_offset(station.layout,track);
            require(!t.intersects({{-rail::rail_station_spec(station).platform_length*.5,.23,v-1.499},
                {rail::rail_station_spec(station).platform_length*.5,5.30,v+1.499}}),"station structure enters running train/pantograph envelope");}
    std::cout<<context<<" triangles="<<probe.triangles.size()<<" pedestrian_headroom=2.10m bridge_underside=5.90m LOD="<<int(lod)<<'\n';
}
void check_waiting_commuters(const graphics::RoadRenderMesh&station_mesh,const rail::RailNetwork&network,
    const terrain::TerrainHeightfield&terrain,const rail::RailStation&station,double angle,const graphics::RoadRenderBounds&bounds) {
    auto state=network.capture_persistent_state();
    for(auto&saved:state.stations)if(saved.id==station.id)saved.usage=2000.;
    rail::RailNetwork busy;require(busy.restore_persistent_state(state),"demand fixture restore failed");
    rail::RailVehicleRuntime runtime;
    const auto commuters=graphics::build_rail_service_train_visuals(busy,runtime,&terrain,&bounds);
    const MeshProbe probe(station_mesh,station,angle);
    std::vector<std::size_t> parent(commuters.vertices.size());std::iota(parent.begin(),parent.end(),0U);
    const auto root=[&](std::size_t i){while(parent[i]!=i){parent[i]=parent[parent[i]];i=parent[i];}return i;};
    for(std::size_t t=0;t<commuters.indices.size();t+=3){const auto a=commuters.indices[t],b=commuters.indices[t+1],c=commuters.indices[t+2];parent[root(b)]=root(a);parent[root(c)]=root(a);}
    std::map<std::size_t,Box> components;
    for(std::size_t i=0;i<commuters.vertices.size();++i){const auto&v=commuters.vertices[i];if(!(v.asset_material&graphics::rail_station_passenger_marker))continue;
        const double x=v.position[0]-station.x,z=v.position[2]-station.z;
        components[root(i)].add({x*std::cos(angle)+z*std::sin(angle),v.position[1]-station.elevation,-x*std::sin(angle)+z*std::cos(angle)});
    }
    require(!components.empty(),"waiting commuter geometry absent");
    for(auto&[id,box]:components){(void)id;
        for(unsigned a=0;a<3;++a){box.low[a]+=.002;box.high[a]-=.002;}
        box.low[1]=std::max(box.low[1],graphics::rail_station_boarding_height+.04);
        if(box.high[1]>box.low[1])probe.clear(box,"actual waiting commuter body/bag");
    }
}

void check_in_place_extension(const terrain::TerrainHeightfield&terrain) {
    rail::RailNetwork network;
    const auto id=network.add_station(24,16,"Extend paid station",terrain,2,rail::RailElevationMode::Surface,{},rail::RailStationLayout::LocalThreeCar,.63,65.);
    require(id!=0,"in-place fixture failed");
    const auto original_site=rail::rail_station_site_layout(network.stations().front(),.63);
    const auto original_ports=network.station_ports(id);
    using Snapshot=std::vector<std::array<long long,4>>;
    const auto access_snapshot=[](const graphics::RoadRenderMesh&mesh){
        Snapshot result;
        for(std::size_t i=0;i<mesh.vertices.size();++i){const auto&v=mesh.vertices[i];
            if(mesh.structural_values[i]==graphics::rail_station_visual_code&&(v.asset_material&graphics::rail_station_access_marker))
                result.push_back({std::llround(v.position[0]*1000),std::llround(v.position[1]*1000),std::llround(v.position[2]*1000),v.asset_material});
        }
        std::sort(result.begin(),result.end());return result;
    };
    std::array<Snapshot,3> snapshots;
    for(unsigned i=0;i<3;++i)snapshots[i]=access_snapshot(graphics::build_rail_mesh(network,0,&terrain,nullptr,nullptr,static_cast<graphics::CorridorRenderLod>(i)));
    for(double length:{165.,205.,245.,305.}) {
        context="in-place extension length="+std::to_string(length);
        const auto hash=network.state_hash();
        require(network.preview_station_extension(id,length).success(),"valid in-place extension preview rejected");
        require(network.state_hash()==hash,"extension preview mutated network");
        require(network.extend_station(id,length).success(),"in-place extension failed");
        const auto&station=network.stations().front();require(station.id==id,"extension replaced station identity");
        const auto site=rail::rail_station_site_layout(station,.63);
        require(std::abs(site.hall.center_x-original_site.hall.center_x)<epsilon&&std::abs(site.hall.center_z-original_site.hall.center_z)<epsilon&&
            std::abs(site.hall.width-original_site.hall.width)<epsilon&&std::abs(site.hall.depth-original_site.hall.depth)<epsilon,"extension changed hall footprint");
        require(std::abs(site.footprint.width-(length+10.))<epsilon&&std::abs(site.footprint.depth-22.)<epsilon,"extension changed lateral civil reservation");
        const auto ports=network.station_ports(id);require(ports.size()==original_ports.size(),"extension changed port count");
        for(std::size_t i=0;i<ports.size();++i)require(ports[i].node_id==original_ports[i].node_id,"extension replaced port node identity");
        for(unsigned i=0;i<3;++i) {
            const auto lod=static_cast<graphics::CorridorRenderLod>(i);
            const auto mesh=graphics::build_rail_mesh(network,0,&terrain,nullptr,nullptr,lod);
            require(access_snapshot(mesh)==snapshots[i],"extension moved or changed hall/gates/stairs/bridge access geometry");
            check_paid_route(mesh,station,.63,lod);
        }
    }
}

}
int main(){try{
    terrain::TerrainConfig config{};config.fixture=terrain::TerrainFixture::Flat;config.water_level=-100;config.amplitude=0;
    terrain::TerrainHeightfield terrain(config);(void)terrain.update_residency(24,16,12U);
    unsigned cases=0;
    for(double length:{65.,165.,205.,245.,305.})for(double angle:{0.,.63,std::numbers::pi*.5})for(unsigned parity:{1U,2U}){
        rail::RailNetwork network;
        if(parity==2){
            const auto dummy=network.add_station(24,16,"Other",terrain,2,rail::RailElevationMode::Surface,{},rail::RailStationLayout::LocalThreeCar);
            require(dummy!=0&&network.remove_station(dummy),"parity fixture failed");
        }
        const auto id=network.add_station(24,16,"Paid access",terrain,2,rail::RailElevationMode::Surface,{},rail::RailStationLayout::LocalThreeCar,angle,length);
        require(id!=0,"station creation failed");const auto&station=network.stations().back();
        const double reach=length*.5+40;const graphics::RoadRenderBounds bounds{24-reach,16-reach,24+reach,16+reach};
        for(auto lod:{graphics::CorridorRenderLod::Near,graphics::CorridorRenderLod::Medium,graphics::CorridorRenderLod::Far}){
            context="length="+std::to_string(length)+" angle="+std::to_string(angle)+" side="+std::to_string(parity)+" lod="+std::to_string(int(lod));
            const auto hash=network.state_hash();const auto mesh=graphics::build_rail_mesh(network,0,&terrain,&bounds,nullptr,lod);
            check_paid_route(mesh,station,angle,lod);
            check_waiting_commuters(mesh,network,terrain,station,angle,bounds);require(hash==network.state_hash(),"render changed simulation state");++cases;
        }
    }
    check_in_place_extension(terrain);
    std::cout<<"Paid-access geometry tests passed: "<<cases<<" length/rotation/parity/LOD cases. These prove rendered pedestrian geometry, not simulation pathfinding or fare charging.\n";
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
