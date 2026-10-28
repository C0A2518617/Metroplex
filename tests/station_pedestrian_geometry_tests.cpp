#include "engine/graphics/road_render.h"
#include "engine/rail/station_pedestrian_routes.h"
#include "engine/rail/station_boarding_marks.h"
#include "station_geometry_probe.h"
#include "station_pedestrian_test_fixture.h"

#include <iostream>
#include <numbers>

using namespace metroplex;
namespace {
using namespace station_geometry_test;
Point local(rail::StationPedestrianPoint p,const rail::RailStation& station,double angle) {
    const double x=p.x-station.x,z=p.z-station.z;
    return {x*std::cos(angle)+z*std::sin(angle),p.y-station.elevation,
        -x*std::sin(angle)+z*std::cos(angle)};
}
void supported_route(const MeshProbe& probe,const rail::StationPedestrianPath& path,
    const rail::RailStation& station,double angle,graphics::CorridorRenderLod lod) {
    require(path.valid(),"missing paid route");
    require(path.kinds.size()+1==path.points.size(),"path segment metadata mismatch");
    bool gate=false;
    for(std::size_t edge=0;edge<path.kinds.size();++edge) {
        const auto kind=path.kinds[edge];
        require(kind!=rail::StationPedestrianEdgeKind::Elevator,"static lift became a vertical route");
        gate|=kind==rail::StationPedestrianEdgeKind::Gate;
        const auto a=local(path.points[edge],station,angle),b=local(path.points[edge+1],station,angle);
        const auto distance=std::sqrt(dot(minus(b,a),minus(b,a)));
        const unsigned samples=std::max(1U,static_cast<unsigned>(std::ceil(distance/.10)));
        for(unsigned i=0;i<=samples;++i) {
            const double t=double(i)/samples;
            const Point p{std::lerp(a[0],b[0],t),std::lerp(a[1],b[1],t),std::lerp(a[2],b[2],t)};
            const bool stairs=kind==rail::StationPedestrianEdgeKind::Stairs;
            const bool stair_transition=stairs||
                (edge>0&&path.kinds[edge-1]==rail::StationPedestrianEdgeKind::Stairs&&t*distance<.26)||
                (edge+1<path.kinds.size()&&path.kinds[edge+1]==rail::StationPedestrianEdgeKind::Stairs&&(1.-t)*distance<.26);
            // Near/Medium stair animation interpolates over individual risers.
            // Its sole may differ from the nearest tread by at most one real
            // 180 mm riser; there may never be an unsupported gap or shaft.
            const double allowance=stairs?.19:.027;
            const double support=probe.floor(p[0],p[2],p[1]+(stairs?.19:0));
            require(std::abs(support-p[1])<allowance,
                "route lacks supporting triangles at u="+std::to_string(p[0])+
                " y="+std::to_string(p[1])+" v="+std::to_string(p[2])+" support="+std::to_string(support));
            const double bottom=std::max(support,p[1])+(stair_transition?.23:.045);
            probe.clear({{p[0]-.23,bottom,p[2]-.23},{p[0]+.23,std::max(support,p[1])+2.10,p[2]+.23}},
                "route torso/head clearance");
            const double run=std::hypot(b[0]-a[0],b[2]-a[2]);
            if(run>.001) {
                const double along=std::abs((b[0]-a[0])/run),across=std::abs((b[2]-a[2])/run);
                // Bounds measured from all ten shared citizen appearances
                // across eight actual gait meshes, not a nominal capsule.
                const double half_u=along*.525+across*.347;
                const double half_v=along*.347+across*.525;
                const bool gait_stair_transition=stairs||
                    (edge>0&&path.kinds[edge-1]==rail::StationPedestrianEdgeKind::Stairs&&t*distance<.55)||
                    (edge+1<path.kinds.size()&&path.kinds[edge+1]==rail::StationPedestrianEdgeKind::Stairs&&(1.-t)*distance<.55);
                probe.clear({{p[0]-half_u,std::max(support,p[1])+(gait_stair_transition?.60:.045),p[2]-half_v},
                    {p[0]+half_u,std::max(support,p[1])+1.858,p[2]+half_v}},"actual appearance envelope above stair legs");
            }
            if(p[1]<5.5)for(unsigned track=0;track<2;++track) {
                const double centre=rail::rail_station_track_offset(station.layout,track);
                require(std::abs(p[2]-centre)>1.50,"route crossed operating track below bridge");
            }
        }
    }
    require(gate,"street-to-platform route skipped IC gate");
    (void)lod;
}
void test_case(double length,double angle,unsigned parity,bool modules,graphics::CorridorRenderLod lod) {
    station_pedestrian_test::Fixture fixture(length,angle,parity,modules);
    const auto& station=fixture.network.stations().front();
    context="pedestrian geometry length="+std::to_string(length)+" angle="+std::to_string(angle)+
        " parity="+std::to_string(parity)+" modules="+std::to_string(modules)+" lod="+std::to_string(int(lod));
    const auto definition=rail::make_surface_local_station_pedestrian_routes(station);
    std::string error;
    require(rail::validate_station_pedestrian_routes(definition,&error),"invalid authored routes: "+error);
    require(definition.sidewalk_ports.size()==1,"stock station requires one paid entrance");
    require(definition.queue_regions.size()==2,"both physical platforms need authored destinations");
    const rail::StationPedestrianTransform transform{station.x,station.z,station.elevation,angle};
    const auto mesh=graphics::build_rail_mesh(fixture.network,0,&fixture.terrain,&fixture.bounds,nullptr,lod,false);
    const MeshProbe probe(mesh,station,angle);
    unsigned queued=0;
    for(const auto& region:definition.queue_regions) {
        const auto path=rail::resolve_station_pedestrian_path(definition,transform,
            definition.sidewalk_ports.front(),region.platform_node);
        supported_route(probe,path,station,angle,lod);
        const auto exit=rail::resolve_station_pedestrian_path(definition,transform,
            region.platform_node,definition.sidewalk_ports.front());
        supported_route(probe,exit,station,angle,lod);
        const double pitch=rail::generic_commuter_car_length_metres+rail::train_coupling_gap_metres;
        for(unsigned car=0;car<3;++car)for(double door:rail::commuter_door_offsets_metres) {
            const double along=(double(car)-1.)*pitch+door;
            for(unsigned slot=0;slot<8;++slot) {
                rail::StationPedestrianPoint p;
                if(!rail::station_pedestrian_queue_point(definition,region.track_index,along,slot,p))continue;
                ++queued;
                probe.walk(p.x,p.z,p.y,"queue capsule on actual platform",.25,.25);
                // Local tactile strip is at |v|4.05..4.35; preserve it and the
                // separate stair-side passing aisle centred at |v|4.55.
                require(std::abs(p.z)-.25>4.95,"queue blocks tactile strip or narrow passing aisle");
                require(std::abs(p.z)+.25<6.65,"queue extends beyond platform boundary");
                require(std::abs(p.x)+.25<length*.5,"queue extends beyond platform end");
            }
        }
    }
    require(queued>0,"all safe queue capacity disappeared");
    std::cout<<context<<" valid_queue_slots="<<queued<<" actual_triangles="<<probe.triangles.size()<<'\n';
}
void sidewalk_triangles() {
    unsigned cases=0;
    for(double angle:{0.,.63})for(unsigned parity:{1U,2U})for(unsigned modules:{0U,1U,2U,3U})for(double gap:{0.,1.70}) {
        station_pedestrian_test::Fixture fixture(65,angle,parity);
        if(modules&1U)require(fixture.network.add_station_module(fixture.a,rail::RailStationModuleKind::Shop,
            rail::rail_station_shop_slot).success(),"sidewalk shop fixture");
        if(modules&2U)require(fixture.network.add_station_module(fixture.a,rail::RailStationModuleKind::ElevatorSet,
            rail::rail_station_elevator_slot).success(),"sidewalk lift fixture");
        fixture.connect_sidewalk(gap);
        const auto& station=fixture.network.stations().front();
        const auto routes=rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),station,angle,station.elevation,
            &fixture.roads,&fixture.terrain,{}, {},&fixture.network);
        require(routes.sidewalk.connected(),"physical sidewalk fixture disconnected");
        auto combined=graphics::build_rail_mesh(fixture.network,0,&fixture.terrain,&fixture.bounds);
        const auto road=graphics::build_road_segment_mesh(fixture.roads,fixture.roads.segments().front(),nullptr,&fixture.terrain);
        const auto offset=static_cast<std::uint32_t>(combined.vertices.size());
        combined.vertices.insert(combined.vertices.end(),road.vertices.begin(),road.vertices.end());
        for(auto index:road.indices)combined.indices.push_back(offset+index);
        // Only the test's semantic filter changes. Actual sidewalk triangles,
        // elevations, curbs and their source-world positions remain unchanged.
        combined.structural_values.insert(combined.structural_values.end(),road.vertices.size(),graphics::rail_station_visual_code);
        MeshProbe probe(combined,station,angle);
        context="actual sidewalk angle="+std::to_string(angle)+" parity="+std::to_string(parity)+
            " modules="+std::to_string(modules)+" gap="+std::to_string(gap);
        const auto& path=routes.sidewalk.path;
        for(std::size_t i=1;i<path.points.size();++i) {
            const auto a=local(path.points[i-1],station,angle),b=local(path.points[i],station,angle);
            const bool curb=path.kinds[i-1]==rail::StationPedestrianEdgeKind::CurbStep;
            for(unsigned j=0;j<=10;++j) {
                const double t=double(j)/10.;const Point p{std::lerp(a[0],b[0],t),std::lerp(a[1],b[1],t),std::lerp(a[2],b[2],t)};
                const double run=std::hypot(b[0]-a[0],b[2]-a[2]);
                bool curb_transition=curb||
                    (i>1&&path.kinds[i-2]==rail::StationPedestrianEdgeKind::CurbStep&&t*run<.26)||
                    (i<path.kinds.size()&&path.kinds[i]==rail::StationPedestrianEdgeKind::CurbStep&&(1.-t)*run<.26);
                for(std::size_t edge=0;edge<path.kinds.size()&&!curb_transition;++edge)
                    if(path.kinds[edge]==rail::StationPedestrianEdgeKind::CurbStep) {
                        const auto step=local(path.points[edge],station,angle);
                        curb_transition=std::hypot(p[0]-step[0],p[2]-step[2])<.26;
                    }
                auto support=probe.floor(p[0],p[2],p[1]+(curb?.225:.055));
                if(support<-100&&routes.sidewalk.unpaved_approach) {
                    const auto world=fixture.world(p[0],p[2]);
                    support=fixture.terrain.sample_render_height(world[0],world[1])-station.elevation;
                }
                // The real outer sidewalk is 5 cm above the apron. This is
                // one curb step. Normal-placement ground and existing module
                // paving must keep their real terrain/triangle provenance.
                require(std::abs(support-p[1])<=(curb?.226:.056),"sidewalk ingress lacks real floor");
                probe.clear({{p[0]-.23,std::max(support,p[1])+(curb_transition?.24:.045),p[2]-.23},
                    {p[0]+.23,std::max(support,p[1])+1.95,p[2]+.23}},"sidewalk body clearance at "+
                    std::to_string(p[0])+","+std::to_string(p[1])+","+std::to_string(p[2]));
                require(std::abs(p[2])>=10.79,"sidewalk route entered carriageway or station rear");
            }
        }
        ++cases;
    }
    std::cout<<"Actual road-sidewalk/apron/module triangle support, normal ground provenance and body clearance passed cases="<<cases<<'\n';
}
}
int main(int argc,char** argv) {
    try {
        const bool quick=argc>1&&std::string(argv[1])=="--quick";
        sidewalk_triangles();
        for(double length:{65.,165.,205.,245.,305.}) {
            if(quick&&length!=65)continue;
            for(double angle:{0.,.63})for(unsigned parity:{1U,2U})for(bool modules:{false,true}) {
                if(quick&&(angle!=0||parity!=1||!modules))continue;
                for(auto lod:{graphics::CorridorRenderLod::Near,graphics::CorridorRenderLod::Medium,graphics::CorridorRenderLod::Far})
                    test_case(length,angle,parity,modules,lod);
            }
        }
        std::cout<<"Pedestrian route/queue actual-triangle geometry passed\n";
    } catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
}
