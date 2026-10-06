#include "engine/graphics/rail_render.h"
#include "engine/rail/station_pedestrian_routes.h"
#include "engine/graphics/rail_station_information_anchor.h"
#include "station_geometry_probe.h"
#include <iostream>
using namespace metroplex;
using namespace station_geometry_test;
int main() { try {
    for(double length:{205.,245.,305.})for(double angle:{0.,.71})
    for(auto lod:{graphics::CorridorRenderLod::Near,graphics::CorridorRenderLod::Medium}) {
        context="Central length="+std::to_string(length)+" angle="+std::to_string(angle);
        terrain::TerrainConfig config{};config.fixture=terrain::TerrainFixture::Flat;config.amplitude=0;config.water_level=-100;
        terrain::TerrainHeightfield terrain(config);(void)terrain.update_residency(0,0,24);
        rail::RailNetwork network;
        auto id=network.add_station(0,0,"Central",terrain,2,rail::RailElevationMode::Surface,{},rail::RailStationLayout::CentralTenCar,angle,205);
        require(id!=0,"station creation");
        if(length!=205)require(network.extend_station(id,length).success(),"extension");
        const auto saved=network.capture_persistent_state();rail::RailNetwork loaded;
        require(loaded.restore_persistent_state(saved),"save restoration");
        const auto& station=loaded.stations().front();
        const graphics::RoadRenderBounds bounds{-200,-200,200,200};
        const auto mesh=graphics::build_rail_mesh(loaded,0,&terrain,&bounds,nullptr,lod,false);
        const MeshProbe probe(mesh,station,angle);
        const auto definition=rail::make_surface_central_station_pedestrian_routes(station);
        std::string error;require(rail::validate_station_pedestrian_routes(definition,&error),error);
        require(definition.queue_regions.size()==4,"Central must own four track queue regions");
        require(definition.sidewalk_ports.size()==2,"both paid entrances need physical routes");
        for(const auto& region:definition.queue_regions)for(const auto entrance:definition.sidewalk_ports) {
            const auto path=rail::resolve_station_pedestrian_path(definition,{},entrance,region.platform_node);
            require(path.valid()&&path.gate_distance_metres>=0,"paid route missing");
            for(std::size_t segment=0;segment<path.kinds.size();++segment) {
                const auto a=path.points[segment],b=path.points[segment+1];
                const bool stairs=path.kinds[segment]==rail::StationPedestrianEdgeKind::Stairs;
                const auto distance=std::hypot(std::hypot(a.x-b.x,a.z-b.z),a.y-b.y);
                const unsigned count=std::max(1U,static_cast<unsigned>(std::ceil(distance/.10)));
                for(unsigned sample=0;sample<=count;++sample) {
                    const double t=double(sample)/count,u=std::lerp(a.x,b.x,t),v=std::lerp(a.z,b.z,t),y=std::lerp(a.y,b.y,t);
                    const double support=probe.floor(u,v,y+(stairs?.19:0.));
                    require(std::abs(support-y)<(stairs?.20:.045),"route unsupported at "+std::to_string(u)+","+std::to_string(y)+","+std::to_string(v));
                    const bool transition=stairs||(segment>0&&path.kinds[segment-1]==rail::StationPedestrianEdgeKind::Stairs&&t*distance<.4)||
                        (segment+1<path.kinds.size()&&path.kinds[segment+1]==rail::StationPedestrianEdgeKind::Stairs&&(1-t)*distance<.4);
                    probe.clear({{u-.23,std::max(y,support)+(transition?.23:.045),v-.23},{u+.23,std::max(y,support)+2.1,v+.23}},"authored route body");
                    const double run=std::hypot(a.x-b.x,a.z-b.z);
                    if(run>1.e-5) {
                        const double along=std::abs(a.x-b.x)/run,across=std::abs(a.z-b.z)/run;
                        const double hu=along*.525+across*.347,hv=along*.347+across*.525;
                        const bool gait_transition=stairs||(segment>0&&path.kinds[segment-1]==rail::StationPedestrianEdgeKind::Stairs&&t*distance<.6)||
                            (segment+1<path.kinds.size()&&path.kinds[segment+1]==rail::StationPedestrianEdgeKind::Stairs&&(1-t)*distance<.6);
                        probe.clear({{u-hu,std::max(y,support)+(gait_transition?.60:.045),v-hv},
                            {u+hu,std::max(y,support)+1.858,v+hv}},"actual walking appearance");
                    }
                }
            }
            const auto start=definition.nodes[region.platform_node].position;
            for(double along:{-80.,-30.,15.,50.,80.}) {
                rail::StationPedestrianPoint queue;
                require(rail::station_pedestrian_queue_point(definition,region.track_index,along,0,queue),"missing four-track queue");
                Point previous{start.x,start.y,start.z};
                if(!region.positive_aisle_via.empty()&&queue.x>=region.positive_aisle_via.back().x) {
                    for(const auto p:region.positive_aisle_via) {
                        probe.path(previous,{p.x,p.y,p.z},"island stair detour",.26,.35);previous={p.x,p.y,p.z};
                    }
                } else {
                    probe.path(previous,{start.x,start.y,region.aisle_lateral},"island aisle join",.26,.35);
                    previous={start.x,start.y,region.aisle_lateral};
                }
                probe.path(previous,{queue.x,queue.y,region.aisle_lateral},"island aisle",.26,.35);
                probe.path({queue.x,queue.y,region.aisle_lateral},{queue.x,queue.y,queue.z},"queue connector",.26,.30);
                probe.walk(queue.x,queue.z,queue.y,"queue body",.26,.30);
            }
        }
        for(const auto& region:definition.queue_regions) {
            const unsigned cars=length>250?15U:length>205?12U:10U;
            unsigned safe_slots=0;
            for(unsigned car=0;car<cars;++car)for(double door:rail::commuter_door_offsets_metres) {
                const double along=(double(car)-(cars-1)*.5)*(rail::generic_commuter_car_length_metres+rail::train_coupling_gap_metres)+door;
                for(unsigned slot=0;slot<3;++slot) {
                    rail::StationPedestrianPoint q;
                    if(!rail::station_pedestrian_queue_point(definition,region.track_index,along,slot,q))continue;
                    ++safe_slots;probe.walk(q.x,q.z,q.y,"10/12/15-car edge queue",.26,.30);
                }
            }
            require(safe_slots>=cars*4,"extended station lost usable queue floor");
        }
        probe.clear_sightline({0.,1.80,20.4},{0.,2.90,17.985},"incoming hall platform guide");
        for(unsigned track=0;track<4;++track) {
            const auto anchor=graphics::rail_station_central_information_anchor(station,track);
            require(anchor.valid,"missing physical track sign");
            const double center=rail::rail_station_platform_offset(station.layout,track/2);
            const double side=track%2?1.:-1.;
            for(double along:{-.8,.8})probe.clear_sightline(
                {anchor.along+along,graphics::rail_station_boarding_height+1.60,center+side*.95},
                {anchor.along+along,graphics::rail_station_boarding_height-.08+2.62,anchor.lateral-side*.185},
                "four-track board readable face");
        }
        const double floor=graphics::rail_station_boarding_height;
        for(double v:{-6.3,6.3}) {
            // Full body, not a ray, through both previously glazed stair mouths.
            probe.path({-1.90,5.74,v},{-1.45,5.74,v},"stair top landing",.26,.34);
            probe.path({-1.45,5.74,v-1.3},{-1.45,5.74,v+1.3},"bridge past lift",.34,.26);
            probe.path({1.65,floor,v},{.40,floor,v},"lower lift entrance",.26,.30);
            require(probe.obstructed({{.70,5.85,v-.30},{.83,7.50,v+.30}}),"static upper lift door must protect shaft");
            require(probe.floor(0,v,5.74)<5.4,"bridge slab still plugs lift shaft");
            for(unsigned step=1;step<25;++step) {
                const double u=-8.82+(step+.5)*6.62/26.;
                const double top=floor+(5.74-floor)*(step+1)/26.;
                probe.walk(u,v,top,"stair tread and headroom",.08,.34);
            }
        }
        probe.path({-1.45,5.74,-10.5},{-1.45,5.74,10.5},"paid bridge aisle",.34,.26);
        probe.path({0,5.74,-12.1},{0,5.74,-10.5},"opposite IC lane",.34,.26);
        for(double u:{-1.60,1.60})require(probe.obstructed({{u-.2,5.8,-11.6},{u+.2,6.6,-11.4}}),"opposite entry bypasses gate");
        for(double u:{-2.90,2.90})require(probe.obstructed({{u-.1,.2,16.70},{u+.1,1.,17.10}}),"hall gate end gap");
    }
    std::cout<<"central access: rotations, 10/12/15-car lengths, extension and restore passed\n";
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;} }
