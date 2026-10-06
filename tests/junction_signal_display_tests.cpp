#include "engine/graphics/junction_traffic_control.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <numbers>
#include <stdexcept>
using namespace metroplex;
namespace {
void require(bool value, const char* why) {if (!value) throw std::runtime_error(why);}
using V = std::array<double,3>;
V minus(V a,V b) {return {a[0]-b[0],a[1]-b[1],a[2]-b[2]};}
V cross(V a,V b) {return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};}
double dot(V a,V b) {return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
V point(const graphics::RoadRenderVertex& v) {return {v.position[0],v.position[1],v.position[2]};}
void phase() {
    using namespace graphics;
    for (double t: {57.999,58.,65.999,66.,66.499,66.5,66.999,67.,71.999,72.,79.999,80.}) {
        const auto state=junction_signal_pedestrian_stage(t);
        require(junction_pedestrian_can_enter(0,t)==(state==2U),"admission/state mismatch");
        require(state == (t>=58. && t<66. ? 2U : t>=66. && t<72. ? 1U : 0U),"stage boundary");
    }
    for (int half=0;half<12;++half) {
        const auto t=66.+half*.5;
        require(junction_signal_pedestrian_green_lit(t)==(half%2==0),"blink edge");
        require(!junction_signal_pedestrian_entry(t),"flashing green admitted entry");
        require(junction_signal_vehicle_stage(t,true)==0 && junction_signal_vehicle_stage(t,false)==0,"blink vehicle conflict");
        require(junction_signal_pedestrian_stage(t)!=0,"red appeared during dark blink half");
    }
    // CPU/HLSL-equivalent clock, slow/paused/fast sampling, negative time and
    // long sessions. Both evaluate simulated time; wall time is never read.
    for (auto node: {0U,1U,37U,1000U}) for(double speed: {0.,.1,1.,8.})
        for(double origin: {-160.,0.,1.e9}) for (int frame=0;frame<20000;++frame) {
            const double time=origin+frame*.05*speed;
            double reduced=std::fmod(time,80.);if(reduced<0) reduced+=80.;
            const float gpu_phase=std::fmod(static_cast<float>(reduced)+static_cast<float>(junction_signal_offset(node)),80.F);
            const double cpu_phase=junction_signal_cycle_position(node,time);
            require(cpu_phase==gpu_phase,"CPU/render clock mismatch");
            const auto state=junction_signal_pedestrian_stage(cpu_phase);
            require(junction_pedestrian_can_enter(node,time)==(state==2),"clock/admission mismatch");
            if(state!=0) require(junction_signal_vehicle_stage(cpu_phase,true)==0 &&
                junction_signal_vehicle_stage(cpu_phase,false)==0,"pedestrian/vehicle conflict");
        }
}
void geometry(unsigned arms, double rotation, bool reversed) {
    transport::RoadNetworkSource roads;
    require(roads.add_node({1,{0,0},{}}),"root");
    for(unsigned i=0;i<arms;++i) {
        const double a=rotation+(arms==3 ? i*std::numbers::pi*.5 : i*2.*std::numbers::pi/arms);
        const transport::RoadGeometryPoint p{120.*std::cos(a),120.*std::sin(a)};
        require(roads.add_node({i+2,{p.x,p.y},{}}),"endpoint");
        require(roads.add_segment({i+101,reversed?i+2:1,reversed?1:i+2,transport::RoadProfile::Collector,
            transport::RoadDirectionality::TwoWay,256.,1.,reversed?std::vector<transport::RoadGeometryPoint>{p,{0,0}}:
            std::vector<transport::RoadGeometryPoint>{{0,0},p}}),"road");
    }
    const auto g=graphics::build_road_junction_geometry(roads,*roads.find_node(1));
    require(g.mesh.traffic_signal_count==arms && g.mesh.pedestrian_signal_count==arms,"head count");
    // Signal metadata is contiguous per front lens/symbol. Housing and visors
    // separate groups; every marked triangle must face its intended viewer.
    struct Lamp {unsigned kind;V center;std::vector<unsigned> ids;};
    std::vector<Lamp> lamps;
    bool in_lamp=false;
    for(unsigned i=0;i<g.mesh.vertices.size();++i) {
        const auto& v=g.mesh.vertices[i];
        if((v.asset_material&0xffff0000U)!=graphics::junction_signal_material_marker) {in_lamp=false;continue;}
        const unsigned kind=v.asset_material&255U;
        if(!in_lamp || lamps.back().kind!=kind) lamps.push_back({kind,{}, {}});
        in_lamp=true;auto& lamp=lamps.back();lamp.ids.push_back(i);
        for(unsigned j=0;j<3;++j)lamp.center[j]+=v.position[j];
    }
    require(lamps.size()==arms*5,"front lamp groups");
    for(auto& lamp:lamps)for(auto& x:lamp.center)x/=static_cast<double>(lamp.ids.size());
    for(unsigned head=0;head<arms;++head) {
        const auto& red=lamps[head*5];const auto& amber=lamps[head*5+1];const auto& green=lamps[head*5+2];
        require(red.kind==0 && amber.kind==1 && green.kind==2,"vehicle metadata");
        const auto owner=std::min_element(g.approaches.begin(),g.approaches.end(),[&](auto& a,auto& b){
            return std::hypot(red.center[0]-a.stop_line_center.x,red.center[2]-a.stop_line_center.y)<
                std::hypot(red.center[0]-b.stop_line_center.x,red.center[2]-b.stop_line_center.y);});
        const auto d=owner->outward_direction;
        const V front{d.x,0,d.y},screen_right{d.y,0,-d.x},ped_front{d.y,0,-d.x};
        require(dot(minus(red.center,amber.center),screen_right)>.3,"red not right of amber");
        require(dot(minus(amber.center,green.center),screen_right)>.3,"green not left of amber");
        const auto& stop=lamps[head*5+3];const auto& walk=lamps[head*5+4];
        require(stop.kind==3 && walk.kind==4 && stop.center[1]-walk.center[1]>.3,"red not above walk");
        require(stop.ids.size()==37 && walk.ids.size()==45,"silhouette topology");
        for(unsigned k=0;k<5;++k) {
            const auto& lamp=lamps[head*5+k];const auto expected=k<3?front:ped_front;
            for(auto id:lamp.ids)require(std::abs(dot(minus(point(g.mesh.vertices[id]),lamp.center),expected))<1.e-5,"emissive sides/back");
            unsigned triangles=0;
            for(std::size_t i=0;i<g.mesh.indices.size();i+=3) {
                const auto id=g.mesh.indices[i];
                if(std::find(lamp.ids.begin(),lamp.ids.end(),id)==lamp.ids.end())continue;
                const auto a=point(g.mesh.vertices[id]);
                const auto b=point(g.mesh.vertices[g.mesh.indices[i+1]]),c=point(g.mesh.vertices[g.mesh.indices[i+2]]);
                require(dot(cross(minus(b,a),minus(c,a)),expected)>1.e-10,"backwards emissive triangle");++triangles;
            }
            require(triangles==(k<3?20U:k==3?22U:26U),"front triangles");
        }
    }
    for(auto lod:{graphics::CorridorRenderLod::Medium,graphics::CorridorRenderLod::Far}) {
        const auto distant=graphics::build_road_junction_geometry(roads,*roads.find_node(1),nullptr,nullptr,lod);
        require(distant.mesh.traffic_signal_count==0 && distant.mesh.pedestrian_signal_count==0,"existing LOD policy changed");
    }
}
}
int main() {
    try {phase();for(unsigned arms:{3U,4U,5U})for(double rotation:{0.,.37,1.8})for(bool reversed:{false,true})geometry(arms,rotation,reversed);
        std::cout<<"signal phases, clock parity and 18 rotated/reversed T/4/5-arm mesh cases passed\n";return 0;
    } catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
