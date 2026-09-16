#include "engine/graphics/product_geometry.h"
#include "engine/graphics/pedestrian_geometry.h"
#include "engine/graphics/road_activity.h"
#include "engine/graphics/rail_render.h"
#include "engine/graphics/industrial_smoke.h"
#include "engine/graphics/terrain_vegetation.h"
#include "engine/graphics/street_lighting.h"
#include "engine/assets/growable_buildings.h"
#include "engine/terrain/terrain_heightfield.h"
#include <cstring>
#include <iostream>
#include <stdexcept>

using namespace metroplex;
namespace {
void require(bool value,const char* message) { if(!value) throw std::runtime_error(message); }
void valid(const graphics::RoadRenderMesh& mesh) {
    require(mesh.vertices.size()==mesh.structural_values.size(),"semantic stream size");
    require(mesh.indices.size()%3==0,"triangle count");
    for(auto index:mesh.indices) require(index<mesh.vertices.size(),"index bounds");
    for(const auto& v:mesh.vertices) for(float p:v.position) require(std::isfinite(p),"finite vertex");
}
}
int main() {
    for(unsigned seed=17;seed<21;++seed) {
        const auto tree=graphics::build_terrain_tree_specimen(seed);
        valid(tree);
        require(tree.vertices.size()==588,"open foliage keeps the 588 vertex budget");
        const auto repeat=graphics::build_terrain_tree_specimen(seed);
        require(tree.indices==repeat.indices && std::memcmp(tree.vertices.data(),repeat.vertices.data(),
            tree.vertices.size()*sizeof(graphics::RoadRenderVertex))==0,"deterministic foliage");
    }
    graphics::RoadRenderMesh lamp;
    for(unsigned i=0;i<8;++i) {
        graphics::RoadRenderVertex v{};v.road_profile=1;v.road_flags=graphics::RoadRenderLampHead;
        v.position[0]=10+(i&1)*.6F;v.position[1]=6+((i>>1)&1)*.1F;v.position[2]=20+((i>>2)&1)*.4F;
        lamp.vertices.push_back(v);
    }
    const auto light=graphics::collect_street_lamp_positions(lamp);
    require(light.size()==1 && std::abs(light[0][0]-10.3F)<.001F &&
        std::abs(light[0][1]-5.96F)<.001F && std::abs(light[0][2]-20.2F)<.001F,"lamp underside centre");
    transport::RoadNetworkSource lighting_road;
    (void)lighting_road.add_node({1,{-80,0},{}});(void)lighting_road.add_node({2,{80,0},{}});
    (void)lighting_road.add_segment({7,1,2,transport::RoadProfile::Local,
        transport::RoadDirectionality::TwoWay,128,1,{}});
    const auto near_lights=graphics::collect_street_lamp_positions(graphics::build_road_segment_mesh(
        lighting_road,*lighting_road.find_segment(7),nullptr,nullptr,nullptr,graphics::CorridorRenderLod::Near));
    const auto medium_lights=graphics::collect_street_lamp_positions(graphics::build_road_segment_mesh(
        lighting_road,*lighting_road.find_segment(7),nullptr,nullptr,nullptr,graphics::CorridorRenderLod::Medium));
    require(!near_lights.empty() && near_lights.size()==medium_lights.size(),"LOD preserves lamp count");
    for(std::size_t i=0;i<near_lights.size();++i) for(unsigned c=0;c<3;++c)
        require(std::abs(near_lights[i][c]-medium_lights[i][c])<.01F,"LOD preserves lamp position");
    try {
        namespace p=graphics::product;
        for(const bool right : {false,true}) {
            const double metres=right ? p::pedestrian_stride*.6 : p::pedestrian_stride*.1;
            const auto a=p::walking_foot(metres,right),b=p::walking_foot(metres+.10,right);
            require(a.lift==0 && b.lift==0,"stance feet remain grounded");
            require(std::abs((metres+a.x)-(metres+.10+b.x))<1e-10,"stance foot world position does not slide");
        }
        graphics::RoadRenderMesh last_person;
        for(unsigned frame=0;frame<20;++frame) {
            graphics::RoadRenderMesh person,repeat;
            p::Builder b{person,0,0,0,0,50,5,0x81234567U,.8F,12};
            p::Builder c{repeat,0,0,0,0,50,5,0x81234567U,.8F,12};
            const p::Color shirt{.2F,.4F,.5F,.75F};
            p::append_pedestrian(b,frame*.075,17,shirt);
            p::append_pedestrian(c,frame*.075,17,shirt);
            valid(person);
            require(person.vertices.size()>800 && person.vertices.size()<1600,"bounded rounded pedestrian");
            require(person.vertices.size()==repeat.vertices.size() && std::memcmp(person.vertices.data(),
                repeat.vertices.data(),person.vertices.size()*sizeof(graphics::RoadRenderVertex))==0,"paused pedestrian identical");
            if(!last_person.vertices.empty()) require(std::memcmp(person.vertices.data(),last_person.vertices.data(),
                person.vertices.size()*sizeof(graphics::RoadRenderVertex))!=0,"walking pose changes with distance");
            for(const auto& v:person.vertices) {
                require(v.position[1]>=-1e-6F && v.position[1]<1.80F,"pedestrian grounded and human scale");
                require(v.color[3]==.75F && v.asset_material==0x81234567U &&
                    v.road_flags==(5U|p::smooth_normal_flag),"pedestrian preserves fade/road light; no vehicle material");
            }
            for(std::size_t i=0;i<person.indices.size();i+=3) {
                const auto& a=person.vertices[person.indices[i]];
                const auto& b2=person.vertices[person.indices[i+1]];
                const auto& c2=person.vertices[person.indices[i+2]];
                p::Point u{},v{};
                for(unsigned k=0;k<3;++k){u[k]=b2.position[k]-a.position[k];v[k]=c2.position[k]-a.position[k];}
                const auto n=p::unit({u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]});
                double dot=0;for(unsigned k=0;k<3;++k) dot+=n[k]*(((a.road_profile>>(k*10U))&1023U)*2.0/1023-1);
                require(dot>0,"pedestrian outward winding and smooth normals");
            }
            last_person=std::move(person);
        }
        using namespace graphics;
        constexpr std::uint32_t lighting_and_normal=5U|(1U<<8U)|p::smooth_normal_flag;
        for(const auto material : {vehicle_material_paint,vehicle_material_glass,
                vehicle_material_rubber,vehicle_material_plastic,vehicle_material_metal}) {
            const auto flags=vehicle_material_with(lighting_and_normal|(1U<<9U),material);
            require((flags&lighting_and_normal)==lighting_and_normal,"material preserves lighting and normals");
            require(vehicle_material_from(flags)==material,"explicit material round trip");
            require((flags&(1U<<9U))==0,"legacy glass bit cleared");
        }
        require(vehicle_material_from(1U<<9U)==vehicle_material_glass,"legacy glass fallback");
        require(vehicle_material_roughness(vehicle_material_rubber)>
            vehicle_material_roughness(vehicle_material_plastic) &&
            vehicle_material_roughness(vehicle_material_plastic)>
            vehicle_material_roughness(vehicle_material_paint),"material roughness independent of paint RGB");
        require(vehicle_material_f0(vehicle_material_metal)>.7F &&
            vehicle_material_f0(vehicle_material_paint)<.05F,"metal and dielectric reflectivity separated");
        for(const auto n: {p::Point{1,0,0},p::Point{0,-1,0},p::Point{.3,.8,-.4}}) {
            const auto encoded=p::pack_normal(n);
            const auto normalized=p::unit(n);
            const auto decode=[&](unsigned shift) { return ((encoded>>shift)&1023U)*2.0/1023.0-1; };
            require(decode(0)*normalized[0]+decode(10)*normalized[1]+decode(20)*normalized[2]>.998,"packed normal");
        }
        graphics::RoadRenderMesh loft;
        p::Builder builder{loft,0,0,0,0,50};
        const std::array<p::Section,3> sections{{{-2,.2,.6,.8},{0,.2,.8,.9},{2,.2,.6,.8}}};
        p::loft(builder,sections,{.3F,.4F,.5F,1}); valid(loft);
        // Every triangle faces the same hemisphere as its vertex normals,
        // including the duplicated flat caps (a previous fan winding hazard).
        for(std::size_t i=0;i<loft.indices.size();i+=3) {
            const auto& a=loft.vertices[loft.indices[i]];const auto& b=loft.vertices[loft.indices[i+1]];
            const auto& c=loft.vertices[loft.indices[i+2]];
            p::Point u{},v{};
            for(unsigned j=0;j<3;++j) {u[j]=b.position[j]-a.position[j];v[j]=c.position[j]-a.position[j];}
            const auto normal=p::unit({u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]});
            double dot=0;
            for(unsigned j=0;j<3;++j) dot+=normal[j]*(((a.road_profile>>(j*10))&1023U)*2.0/1023.0-1);
            require(dot>0,"outward loft winding");
        }
        graphics::RoadRenderMesh wheel,rotated,paused,steered;
        p::Builder{wheel,0,0,0,0,50}.wheel(0,0,.3,.2,0,0);
        p::Builder{rotated,0,0,0,0,50}.wheel(0,0,.3,.2,.11,0);
        p::Builder{paused,0,0,0,0,50}.wheel(0,0,.3,.2,.11,0);
        p::Builder{steered,0,0,0,0,50}.wheel(0,0,.3,.2,.11,.3);
        valid(wheel);valid(rotated);valid(steered);
        require(wheel.vertices.size()==rotated.vertices.size() && wheel.vertices.size()<800,"bounded wheel with machined rim");
        const auto bytes=wheel.vertices.size()*sizeof(graphics::RoadRenderVertex);
        require(std::memcmp(wheel.vertices.data(),rotated.vertices.data(),bytes)!=0,"wheel spokes rotate");
        require(std::memcmp(rotated.vertices.data(),paused.vertices.data(),bytes)==0,"paused wheel stable");
        require(std::memcmp(rotated.vertices.data(),steered.vertices.data(),bytes)!=0,"front steering");
        for(const auto& v:wheel.vertices) require(v.position[1]>=-1e-6F && v.position[1]<=.60001F,"tyre contact");
        std::size_t rubber_vertices=0,metal_vertices=0;
        for(const auto& v:wheel.vertices) {
            const auto material=vehicle_material_from(v.road_flags);
            if(material==vehicle_material_rubber) ++rubber_vertices;
            else if(material==vehicle_material_metal) ++metal_vertices;
            else require(false,"wheel contains only rubber and metal");
        }
        require(rubber_vertices>100 && metal_vertices>100,"both wheel materials authored");
        graphics::RoadRenderMesh rail_wheel;
        p::Builder{rail_wheel,0,0,0,0,31,3}.wheel(0,0,.3,.2,0,0);
        for(const auto& v:rail_wheel.vertices)
            require(v.road_flags==(3U|p::smooth_normal_flag),"rail flags not rewritten by road material contract");
        transport::RoadNetworkSource road;
        require(road.add_node({1U,{0,0},{}}) && road.add_node({2U,{120,0},{}}),"material fixture nodes");
        require(road.add_segment({7U,1U,2U,transport::RoadProfile::Local,
            transport::RoadDirectionality::TwoWay,128,1,{}}),"material fixture road");
        const std::array stats{transport::RoadSegmentTrafficStats{7U,2U,48,36,84,.38,.29,.67}};
        const auto actors=graphics::build_representative_road_activity(road,stats,12);
        std::array<unsigned,6> materials{};
        for(std::size_t i=0;i<actors.vertices.size();++i) {
            const auto flags=actors.vertices[i].road_flags;
            if(actors.structural_values[i]!=50U || (flags&(1U<<8U))==0U) continue;
            const auto id=(flags&vehicle_material_mask)>>10U;
            require(id>=1U && id<=5U,"every vehicle part has an explicit material");
            ++materials[id];
        }
        for(unsigned id=1;id<=5;++id) require(materials[id]>0,"all five materials reach live actor mesh");
        const auto assets=assets::make_builtin_growable_buildings();
        unsigned references=0;
        for(const auto& asset:assets) {
            const auto& doc=asset.document;std::string error;
            require(assets::validate(doc,&error),error.c_str());
            if(doc.provenance.find("reference detailing")==std::string::npos) continue;
            ++references;
            require(std::count_if(doc.objects.begin(),doc.objects.end(),[](const auto& o){return o.name.starts_with("Reference ");})>=15,"reference detailing missing");
        }
        require(references==3,"exactly three reference buildings");
        terrain::TerrainConfig config; config.fixture=terrain::TerrainFixture::Flat;
        config.water_level=-100;
        terrain::TerrainHeightfield ground(config);
        (void)ground.update_residency(0,0,8);
        rail::RailNetwork network;
        require(network.build_track({-100,0,100,0},ground).success(),"test track");
        const auto station=network.add_station(0,0,"Reference station",ground);
        require(station!=0,"test station");
        auto stored=network.capture_persistent_state();
        stored.stations[0].usage=120; stored.stations[0].waiting_passengers=40;
        require(network.restore_persistent_state(stored),"station demand");
        rail::RailVehicleState state; state.status=rail::RailVehicleStatus::Dwelling;
        state.dwelling_station_id=station;
        rail::RailVehiclePose pose; pose.valid=true;pose.dwelling=true;pose.z=-1.75;
        for(const auto pair : {std::array<double,2>{20,0},{19.4,.5},{18,1},{.6,.5},{0,0}}) {
            state.dwell_remaining_seconds=pair[0];
            const auto door=graphics::rail_door_visual(network,state,pose,20);
            require(std::abs(door.opening-pair[1])<1e-9,"door opening/dwell/closing curve");
            require(std::abs(door.side)==1,"single platform side");
        }
        state.dwell_remaining_seconds=17;
        graphics::RoadRenderMesh exchange,exchange_repeat;
        graphics::append_rail_platform_exchange(exchange,network,state,pose,19.35,20);
        graphics::append_rail_platform_exchange(exchange_repeat,network,state,pose,19.35,20);
        valid(exchange);
        require(!exchange.vertices.empty() && exchange.vertices.size()<=4*80,"bounded alighting");
        require(exchange.vertices.size()==exchange_repeat.vertices.size() &&
            std::memcmp(exchange.vertices.data(),exchange_repeat.vertices.data(),
                exchange.vertices.size()*sizeof(graphics::RoadRenderVertex))==0,"paused exchange stable");
        for(const auto status : {rail::RailVehicleStatus::Running,rail::RailVehicleStatus::SignalHeld}) {
            state.status=status;
            require(graphics::rail_door_visual(network,state,pose,20).opening==0,"moving/held doors closed");
            graphics::RoadRenderMesh empty;
            graphics::append_rail_platform_exchange(empty,network,state,pose,19.35,20);
            require(empty.vertices.empty(),"no exchange away from dwell");
        }
        state.status=rail::RailVehicleStatus::Dwelling;
        stored.stations[0].usage=0;stored.stations[0].waiting_passengers=0;
        require(network.restore_persistent_state(stored),"empty station");
        graphics::RoadRenderMesh empty;
        graphics::append_rail_platform_exchange(empty,network,state,pose,19.35,20);
        require(empty.vertices.empty(),"no invented passengers at empty station");
        graphics::RoadRenderMesh smoke;
        graphics::append_industrial_smoke(smoke,20,10,30,71,0);
        require(smoke.vertices.empty(),"inactive plant has no smoke");
        graphics::append_industrial_smoke(smoke,20,10,30,71,1000);
        require(smoke.vertices.size()==48 && smoke.indices.size()==72,"bounded smoke particles");
        const auto ranges=graphics::industrial_smoke_ranges(smoke.vertices,smoke.indices);
        require(ranges.size()==1 && ranges[0].count==72 && ranges[0].minimum[1]<=2 &&
            ranges[0].maximum[1]>=18,"animated emitter culling envelope");
        smoke.vertices[0].asset_material=0;
        const auto filtered=graphics::industrial_smoke_ranges(smoke.vertices,smoke.indices);
        std::uint32_t particle_indices=0;
        for(const auto& r:filtered) particle_indices+=r.count;
        require(particle_indices==66,"opaque triangles excluded from transparent replay");
        std::cout<<"Product geometry: normals, winding, wheels, reference buildings, dwell doors and demand-based exchange passed\n";
        return 0;
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n';return 1; }
}
