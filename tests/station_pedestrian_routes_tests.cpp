#include "engine/rail/station_pedestrian_routes.h"
#include "engine/rail/station_static_equipment.h"
#include "engine/transport/road_corridor.h"
#include "engine/graphics/road_render.h"
#include <chrono>

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>
#include <stdexcept>

using namespace metroplex;
namespace {
unsigned physical_query_calls = 0U;
transport::RoadPedestrianObstacles counted_physical_query(const transport::RoadNetworkSource& source,
    const transport::RoadSourceSegment& segment,const terrain::TerrainHeightfield* terrain,
    std::span<const transport::RoadSegmentCorridorBinding> bindings,
    std::span<const transport::RoadDrivewayAccess> driveways) {
    ++physical_query_calls;
    return graphics::query_road_pedestrian_obstacles(source,segment,terrain,bindings,driveways);
}
transport::RoadPedestrianObstacles unavailable_physical_query(const transport::RoadNetworkSource&,
    const transport::RoadSourceSegment&,const terrain::TerrainHeightfield*,
    std::span<const transport::RoadSegmentCorridorBinding>,std::span<const transport::RoadDrivewayAccess>) {
    return {};
}
void require(bool condition,const char* message){if(!condition)throw std::runtime_error(message);}
bool near(double a,double b){return std::abs(a-b)<1.e-7;}
terrain::TerrainHeightfield make_terrain() {
    terrain::TerrainConfig config;config.fixture=terrain::TerrainFixture::Flat;config.amplitude=0.;config.water_level=-100.;
    terrain::TerrainHeightfield result(config);(void)result.update_residency(0.,0.,12);return result;
}
rail::RailStation stock(unsigned id=1,unsigned cars=3) {
    rail::RailStation s;s.id=id;s.layout=rail::RailStationLayout::LocalThreeCar;s.platforms=2;
    s.platform_length_metres=rail::rail_station_platform_length_for_cars(cars);return s;
}
transport::RoadNetworkSource road_at(const rail::StationPedestrianTransform& transform,double lateral,
    transport::RoadProfile profile=transport::RoadProfile::Local) {
    transport::RoadNetworkSource roads;
    const auto a=rail::station_pedestrian_world_point({-60,0,lateral},transform);
    const auto b=rail::station_pedestrian_world_point({60,0,lateral},transform);
    require(roads.add_node({1,{a.x,a.z},{}}),"road node A");require(roads.add_node({2,{b.x,b.z},{}}),"road node B");
    transport::RoadSourceSegment segment;segment.id=1;segment.from_node=1;segment.to_node=2;segment.profile=profile;
    require(roads.add_segment(segment),"road segment");return roads;
}
void graph_tests() {
    for(const auto cars:{3U,8U,10U,12U,15U})for(const auto id:{1U,2U}) {
        auto station=stock(id,cars);const auto d=rail::make_surface_local_station_pedestrian_routes(station);
        std::string error;require(rail::validate_station_pedestrian_routes(d,&error),error.c_str());
        for(const double angle:{0.,.63,std::numbers::pi*.5,2.71}) {
            const rail::StationPedestrianTransform transform{45.,-70.,12.,angle};
            for(const auto& region:d.queue_regions) {
                const auto path=rail::resolve_station_pedestrian_path(d,transform,d.sidewalk_ports.front(),region.platform_node);
                require(path.valid()&&path.gate_distance_metres>0.,"platform route missing paid gate");
                require(std::count(path.kinds.begin(),path.kinds.end(),rail::StationPedestrianEdgeKind::Gate)==1,"multiple inbound gates");
                const unsigned hall_track=id&1U?1U:0U;
                require((std::find(path.kinds.begin(),path.kinds.end(),rail::StationPedestrianEdgeKind::Bridge)!=path.kinds.end())==(region.track_index!=hall_track),"far platform must use bridge");
                for(const auto kind:path.kinds)require(kind!=rail::StationPedestrianEdgeKind::Elevator,"stationary lift is traversed");
                const auto exit=rail::resolve_station_pedestrian_path(d,transform,region.platform_node,d.sidewalk_ports.front());
                require(exit.valid()&&exit.gate_distance_metres>0.,"platform has no controlled exit");
                unsigned slots=0;
                for(unsigned car=0;car<3;++car)for(const double offset:rail::commuter_door_offsets_metres)for(unsigned slot=0;slot<3;++slot) {
                    const double door=(static_cast<double>(car)-1.)*(rail::generic_commuter_car_length_metres+rail::train_coupling_gap_metres)+offset;
                    rail::StationPedestrianPoint p;
                    if(!rail::station_pedestrian_queue_point(d,region.track_index,door,slot,p))continue;
                    ++slots;require(std::abs(p.z)>.26+3.75&&std::abs(p.z)<6.65-.26,"queue escaped narrow platform");
                    require(p.x-.26>=region.first_along&&p.x+.26<=region.last_along,"queue escaped platform end");
                    require(!(p.x> -18.35-.26&&p.x< -4.5+.26),"queue enters stairwell");
                    require(near(p.y,1.24),"queue floor differs from platform floor");
                }
                require(slots>4,"over-conservative graph suppresses every queue");
            }
        }
        station.modules={{1,rail::RailStationModuleKind::Shop,rail::rail_station_shop_slot},
            {2,rail::RailStationModuleKind::ElevatorSet,rail::rail_station_elevator_slot}};
        const auto modules=rail::make_surface_local_station_pedestrian_routes(station);
        require(modules.nodes.size()==d.nodes.size()&&modules.edges.size()==d.edges.size(),"access modules break the paid walking graph");
        for(std::size_t n=0;n<d.nodes.size();++n)if(d.nodes[n].kind!=rail::StationPedestrianNodeKind::Entrance)
            require(modules.nodes[n].position==d.nodes[n].position,"module moved the paid walking graph");
    }
    auto d=rail::make_surface_local_station_pedestrian_routes(stock());
    auto bad=d;bad.nodes.front().position.x=std::numeric_limits<double>::quiet_NaN();require(!rail::validate_station_pedestrian_routes(bad),"NaN graph accepted");
    bad=d;bad.edges.front().to=9999;require(!rail::validate_station_pedestrian_routes(bad),"missing edge target accepted");
    bad=d;bad.edges.front().width_metres=.3;require(!rail::validate_station_pedestrian_routes(bad),"narrow route accepted");
    bad=d;bad.edges.front().headroom_metres=1.9;require(!rail::validate_station_pedestrian_routes(bad),"low headroom accepted");
    bad=d;bad.edges.push_back({d.sidewalk_ports.front(),d.queue_regions.front().platform_node});require(!rail::validate_station_pedestrian_routes(bad),"unpaid bypass accepted");
    bad=d;for(auto& e:bad.edges)if(e.kind==rail::StationPedestrianEdgeKind::Stairs)e.kind=rail::StationPedestrianEdgeKind::Elevator;
    require(!rail::validate_station_pedestrian_routes(bad),"static lift became a valid entrance");
    bad=d;bad.key="custom.station.routes";bad.revision=8;require(rail::validate_station_pedestrian_routes(bad),"custom author key rejected");
    auto unsupported=stock();unsupported.layout=rail::RailStationLayout::CentralTenCar;
    unsupported.elevation_mode=rail::RailElevationMode::Elevated;
    require(rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),unsupported,0,0,nullptr).sidewalk.status==rail::StationSidewalkStatus::UnsupportedStation,"unsupported station invented graph");
    for(const auto id:{1U,2U})for(const double heading:{0.,.63}) {
        auto island=stock(id);island.layout=rail::RailStationLayout::IslandTwoTrack;island.platforms=1;
        const auto terrain=make_terrain();
        const double side=id&1U?1.:-1.;
        const auto roads=road_at({0.,0.,0.,heading},side*14.05);
        const auto routes=rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),island,heading,0,&roads,&terrain);
        std::string error;
        require(rail::validate_station_pedestrian_routes(routes.definition,&error),error.c_str());
        require(routes.sidewalk.connected(),"island sidewalk disconnected");
        require(!rail::station_static_equipment::layout(island).empty(),"island crossing equipment missing");
        const auto site=rail::rail_station_site_layout(island,heading);
        for(unsigned track=0;track<2;++track) {
            const auto path=rail::station_pedestrian_inbound_path(routes,track,0.);
            require(path.valid(),"island boarding path missing");
            require(rail::station_pedestrian_outbound_path(routes,track,0.).valid(),"island exit path missing");
            require(rail::rail_station_site_contains_point(site,path.points.back().x,path.points.back().z),"island queue outside reservation");
            const auto& region=routes.definition.queue_regions[track];
            const auto internal=rail::resolve_station_pedestrian_path(routes.definition,routes.transform,routes.sidewalk.entrance_node,region.platform_node);
            for(const auto point:internal.points)
                require(rail::rail_station_site_contains_point(site,point.x,point.z),"island route outside reservation");
        }
    }
    auto medium=stock(1U,8U);
    medium.layout=rail::RailStationLayout::IslandTwoTrack;
    medium.platforms=1U;
    const auto legacy_site=rail::rail_station_site_layout(medium,0.);
    const auto legacy_graph=rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),
        medium,0.,0.,nullptr).definition;
    require(near(legacy_site.footprint.depth,22.) && legacy_graph.sidewalk_ports.size()==1U,
        "old long island station moved its public entrance");
    require(legacy_graph.queue_regions.front().last_along>81.,"old long island queue clipped to three cars");

    medium.civic_concourse=true;
    const auto definition=rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),
        medium,0.,0.,nullptr).definition;
    std::string error;
    require(rail::validate_station_pedestrian_routes(definition,&error),error.c_str());
    require(definition.sidewalk_ports.size()==2U,"medium island station lacks its opposite entrance");
    const auto site=rail::rail_station_site_layout(medium,.63);
    require(near(site.footprint.width,238.) && near(site.footprint.depth,24.8),
        "medium island forecourt reservation is incomplete");
    const rail::StationPedestrianTransform transform{0.,0.,0.,.63};
    const auto public_path=rail::resolve_station_pedestrian_path(definition,transform,
        definition.sidewalk_ports.front(),definition.sidewalk_ports.back());
    require(public_path.valid() && public_path.gate_distance_metres<0.,"island public passage crosses a fare gate");
    const auto ground=make_terrain();
    for(double side:{-1.,1.}) {
        const auto roads=road_at(transform,side*15.65);
        const auto routes=rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),
            medium,transform.heading,0.,&roads,&ground);
        require(routes.sidewalk.connected(),"medium island sidewalk approach disconnected");
        for(unsigned track=0;track<2;++track) {
            const auto path=rail::station_pedestrian_inbound_path(routes,track,-60.);
            require(path.valid() && path.gate_distance_metres>0.,"medium island path lacks paid access");
            require(rail::station_pedestrian_outbound_path(routes,track,60.).valid(),"medium island exit path missing");
            const auto& region=definition.queue_regions[track];
            const auto inside=rail::resolve_station_pedestrian_path(definition,transform,
                routes.sidewalk.entrance_node,region.platform_node);
            for(const auto point:inside.points)
                require(rail::rail_station_site_contains_point(site,point.x,point.z),"island bridge route outside reserve");
        }
    }
}
void road_tests() {
    const auto terrain=make_terrain();
    for(const auto id:{1U,2U})for(const double heading:{0.,.63,std::numbers::pi*.5}) {
        const auto s=stock(id);const double side=id&1U?1.:-1.;const rail::StationPedestrianTransform transform{0,0,0,heading};
        auto roads=road_at(transform,side*14.05);const auto original=roads.state_hash();
        const auto routes=rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),s,heading,0,&roads,&terrain);
        require(routes.sidewalk.connected(),"touching real sidewalk not found");
        auto injected = graphics::road_pedestrian_access_query();
        injected.obstacles = counted_physical_query;
        physical_query_calls = 0U;
        const auto through_contract=rail::make_station_pedestrian_routes(injected,s,heading,0,&roads,&terrain);
        require(physical_query_calls>0U && through_contract.signature==routes.signature,
            "injected physical producer changed real obstacle/route identity or was bypassed");
        injected.obstacles = unavailable_physical_query;
        require(!rail::make_station_pedestrian_routes(injected,s,heading,0,&roads,&terrain).sidewalk.connected(),
            "incomplete injected physical metadata manufactured a safe sidewalk");
        require(rail::make_station_pedestrian_routes({},s,heading,0,&roads,&terrain).sidewalk.status==
            rail::StationSidewalkStatus::InvalidDefinition,"missing physical producer was accepted");
        require(routes.sidewalk.segment_id==1&&routes.sidewalk.path.valid(),"connection lacks authoritative road identity");
        require(roads.state_hash()==original,"route discovery changed road authority");
        for(unsigned track=0;track<2;++track) {
            unsigned routes_found=0;
            for(const double door:{-26.22,-21.92,-17.62,-13.32,-6.45,-2.15,2.15,6.45,13.32,17.62,21.92,26.22}) {
                const auto path=rail::station_pedestrian_inbound_path(routes,track,door);
                if(!path.valid())continue;
                ++routes_found;require(path.gate_distance_metres>routes.sidewalk.path.length_metres,"inbound gate before station entrance");
                require(path.points.size()==path.kinds.size()+1,"path semantic span count");
                const auto exit=rail::station_pedestrian_outbound_path(routes,track,door);
                require(exit.valid()&&exit.gate_distance_metres>0,"outbound path absent");
                const auto p=exit.points.front();const double x=p.x*std::cos(heading)+p.z*std::sin(heading);
                require(near(x,door),"alighter is detoured into occupied queue");
            }
            require(routes_found>2,"no useful actual door routes");
        }
        auto distant_edit=roads;
        require(distant_edit.add_node({3,{10000,10000},{}})&&distant_edit.add_node({4,{10100,10000},{}}),"distant road nodes");
        transport::RoadSourceSegment far;far.id=2;far.from_node=3;far.to_node=4;
        require(distant_edit.add_segment(far),"distant road segment");
        auto unrelated=transport::road_corridor_type(transport::RoadProfile::Arterial);
        const std::array<transport::RoadSegmentCorridorBinding,1> unrelated_binding{{{2,&unrelated,true}}};
        require(rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),s,heading,0,&distant_edit,&terrain,unrelated_binding).signature==routes.signature,"distant road or binding edit changed local route identity");
        const auto away=road_at(transform,side*16.10);
        require(rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),s,heading,0,&away,&terrain).sidewalk.status==rail::StationSidewalkStatus::NoTouchingSidewalk,"over-limit gap manufactured a ground connector");
        const auto normal=road_at(transform,side*15.75);
        const auto approach=rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),s,heading,0,&normal,&terrain);
        require(approach.sidewalk.connected()&&approach.sidewalk.ground_approach&&approach.sidewalk.unpaved_approach&&near(approach.sidewalk.ground_approach_metres,1.7),"normal placement ground approach not resolved honestly");
        require(!routes.sidewalk.ground_approach&&routes.sidewalk.ground_approach_metres==0.,"touching sidewalk mislabeled as ground");
        unsigned ground_points=0,steps=0;
        for(std::size_t i=0;i<approach.sidewalk.path.kinds.size();++i) {
            const auto kind=approach.sidewalk.path.kinds[i];
            if(kind==rail::StationPedestrianEdgeKind::GroundApproach) {
                ++ground_points;require(near(approach.sidewalk.path.points[i].y,0.)&&near(approach.sidewalk.path.points[i+1].y,0.),"ground approach floated at apron or curb height");
            }
            if(kind==rail::StationPedestrianEdgeKind::CurbStep){++steps;require(std::abs(approach.sidewalk.path.points[i+1].y-approach.sidewalk.path.points[i].y)<=.221,"unsafe boundary step");}
        }
        require(ground_points>=10&&steps==2,"ground approach lacks sampled floor and explicit curb/apron steps");
        auto author=routes.definition;author.nodes[author.sidewalk_ports.front()].maximum_ground_approach_metres=0.;
        require(!rail::discover_station_sidewalk_connection(graphics::road_pedestrian_access_query(),author,transform,normal,&terrain).connected(),"custom port gained unrequested ground access");
        const auto middle=rail::station_pedestrian_world_point({11.4,0,side*11.65},transform);
        const std::array<building::ParcelFootprint,1> ground_block{{{middle.x,middle.z,.2,.2,heading}}};
        require(rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),s,heading,0,&normal,&terrain,{},ground_block).sidewalk.status==rail::StationSidewalkStatus::Blocked,"ground approach crossed obstacle");
        auto shop=s;shop.modules={{1,rail::RailStationModuleKind::Shop,rail::rail_station_shop_slot}};
        const auto paved=rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),shop,heading,0,&normal,&terrain);
        require(paved.sidewalk.connected()&&paved.sidewalk.ground_approach&&paved.sidewalk.unpaved_approach,"attached shop changed the existing bounded terrain ingress");
        require(near(paved.definition.nodes[paved.sidewalk.entrance_node].position.x,11.4),"attached shop diverted the existing station entrance");
        for(std::size_t i=0;i<paved.sidewalk.path.kinds.size();++i)if(paved.sidewalk.path.kinds[i]==rail::StationPedestrianEdgeKind::GroundApproach)
            require(near(paved.sidewalk.path.points[i].y,0.)&&near(paved.sidewalk.path.points[i+1].y,0.),"station terrain ingress floated to the separate shop frontage");
        require(rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),shop,heading,0,&roads,&terrain).sidewalk.connected(),"raised module apron blocked already supported sidewalk route");
        shop.modules.push_back({2,rail::RailStationModuleKind::ElevatorSet,rail::rail_station_elevator_slot});
        const auto both_modules=rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),shop,heading,0,&normal,&terrain);
        require(both_modules.sidewalk.connected()&&!both_modules.sidewalk.unpaved_approach,"entrance lift's authored approach did not support the shared public ingress");
        auto steep=make_terrain();
        const auto edit=terrain::apply_terrain_brush(steep,{terrain::TerrainEditOperation::Raise,middle.x,middle.z,1.,.5,0.,terrain::TerrainBrushFalloff::Smooth});
        require(edit.success,"uneven ground edit fixture failed");
        require(!rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),s,heading,0,&normal,&steep).sidewalk.connected(),"steep ground approach accepted");
        const auto other=road_at(transform,-side*14.05);
        require(!rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),s,heading,0,&other,&terrain).sidewalk.connected(),"opposite sidewalk crossed station rails");
        const auto obstacle=rail::station_pedestrian_world_point({11.4,0,side*10.8},transform);
        const std::array<building::ParcelFootprint,1> obstacles{{{obstacle.x,obstacle.z,3.,3.,heading}}};
        require(rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),s,heading,0,&roads,&terrain,{},obstacles).sidewalk.status==rail::StationSidewalkStatus::Blocked,"building ignored at entrance");
        auto elevated=roads.capture_persistent_state();elevated.segments.front().elevation_mode=transport::RoadElevationMode::Fixed;
        elevated.segments.front().fixed_elevation=5;elevated.segments.front().fixed_elevation_end=5;
        transport::RoadNetworkSource raised;require(raised.restore_persistent_state(elevated),"restore raised fixture");
        require(rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),s,heading,0,&raised,&terrain).sidewalk.status==rail::StationSidewalkStatus::Blocked,"raised sidewalk teleport allowed");
        elevated.segments.front().grade=transport::RoadGrade::GradeSeparated;require(raised.restore_persistent_state(elevated),"restore separated fixture");
        require(!rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),s,heading,0,&raised,&terrain).sidewalk.connected(),"grade-separated road grants ground access");
        // An authored corridor binding is authoritative, including removal of
        // pedestrian bands; built-in visual offsets must not override it.
        auto no_walk=transport::road_corridor_type(transport::RoadProfile::Local);
        no_walk.bands.erase(std::remove_if(no_walk.bands.begin(),no_walk.bands.end(),[](const auto& b){return b.type==corridor::CorridorElementType::Sidewalk;}),no_walk.bands.end());
        const std::array<transport::RoadSegmentCorridorBinding,1> binding{{{1,&no_walk,true}}};
        require(!rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),s,heading,0,&roads,&terrain,binding).sidewalk.connected(),"corridor with no walk bands gained a sidewalk");
        auto moved=s;moved.modules={{1,rail::RailStationModuleKind::ElevatorSet,rail::rail_station_elevator_slot}};
        require(rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),moved,heading,0,&roads,&terrain).signature!=routes.signature,"module edits did not invalidate routes");
    }
    // Construction overrides cannot create pedestrian exceptions through a
    // building in the paid hall or an extra running rail across an aisle.
    {
        const auto station=stock();const auto roads=road_at({},14.05);
        rail::RailNetwork own_island;
        const auto own_id=own_island.add_station(0.,0.,"Own island",terrain,1U,rail::RailElevationMode::Surface,{},rail::RailStationLayout::IslandTwoTrack);
        require(own_id!=0U,"own island fixture");
        const auto& own_station=own_island.stations().front();
        const auto own_routes=rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),own_station,0,0,&roads,&terrain,{}, {},&own_island);
        require(own_routes.sidewalk.connected() && rail::station_pedestrian_inbound_path(own_routes,0,0.).valid() &&
            rail::station_pedestrian_inbound_path(own_routes,1,0.).valid(),"own island tracks blocked their crossing");
        rail::RailNetwork island_network;
        require(island_network.add_station(80.,0.,"Island",terrain,1U,rail::RailElevationMode::Surface,{},rail::RailStationLayout::IslandTwoTrack)!=0U,"island fixture");
        auto island=stock(2);island.layout=rail::RailStationLayout::IslandTwoTrack;island.platforms=1;
        const auto island_road=road_at({},-14.05);
        require(rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),island,0,0,&island_road,&terrain,{}, {},&island_network).sidewalk.status==rail::StationSidewalkStatus::Blocked,
            "island path ignored another station reservation");
        const auto island_routes=rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),stock(2),0,0,&roads,&terrain,{}, {},&island_network);
        require(std::any_of(island_routes.obstacles.begin(),island_routes.obstacles.end(),[](const auto& obstacle){return near(obstacle.footprint.width,138.0) && near(obstacle.footprint.depth,22.0);}),"island reservation missing from pedestrian obstacles");
        std::vector<building::ParcelFootprint> distant(2000);
        for(std::size_t i=0;i<distant.size();++i)distant[i]={10000.+static_cast<double>(i)*20.,10000.,10.,10.,0.};
        const auto bounded=rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),station,0,0,&roads,&terrain,{},distant);
        require(bounded.sidewalk.connected()&&bounded.obstacles.size()==rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),station,0,0,&roads,&terrain).obstacles.size(),"each station retained unrelated city obstacles");
        const std::array<building::ParcelFootprint,1> hall_block{{{-2.5,8.25,1.,1.,0.}}};
        require(rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),station,0,0,&roads,&terrain,{},hall_block).sidewalk.status==rail::StationSidewalkStatus::Blocked,"internal hall obstacle ignored");
        rail::RailNetwork crossing;
        require(crossing.build_track({-30.,8.25,30.,8.25},terrain).success(),"crossing rail fixture");
        require(rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),station,0,0,&roads,&terrain,{}, {},&crossing).sidewalk.status==rail::StationSidewalkStatus::Blocked,"internal route crosses another running rail");
        rail::RailNetwork beneath_bridge;
        require(beneath_bridge.build_track({-16.5,-20.,-16.5,20.},terrain).success(),"under-bridge rail fixture");
        const auto bridge=rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),station,0,0,&roads,&terrain,{}, {},&beneath_bridge);
        require(bridge.sidewalk.connected(),"safe elevated bridge was incorrectly blocked by rail below");
        require(!rail::station_pedestrian_inbound_path(bridge,0,-26.22).valid(),"queue aisle crossed unrelated rail outside fixed graph");
    }
    {
        auto roads=road_at({},15.75);
        require(roads.add_node({3,{-60,8},{}})&&roads.add_node({4,{60,8},{}}),"overlapping road nodes");
        transport::RoadSourceSegment other;other.id=2;other.from_node=3;other.to_node=4;
        require(roads.add_segment(other),"overlapping road segment");
        auto carriageway=transport::road_corridor_type(transport::RoadProfile::Local);
        carriageway.bands.erase(std::remove_if(carriageway.bands.begin(),carriageway.bands.end(),[](const auto& band){return band.type==corridor::CorridorElementType::Sidewalk;}),carriageway.bands.end());
        const std::array<transport::RoadSegmentCorridorBinding,1> binding{{{2,&carriageway,true}}};
        require(!rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),stock(),0,0,&roads,&terrain,binding).sidewalk.connected(),"nearby carriageway reached into ground route outside centerline query");
    }
    {
        terrain::TerrainConfig config;config.fixture=terrain::TerrainFixture::Coastal;config.amplitude=0.;config.water_level=10000.;
        terrain::TerrainHeightfield wet(config);(void)wet.update_residency(0,0,12);
        const auto roads=road_at({},15.75);
        require(!rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),stock(),0,0,&roads,&wet).sidewalk.connected(),"wet ground approach accepted");
        require(!rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),stock(),0,.5,&roads,&terrain).sidewalk.connected(),"oversized apron step accepted");
    }
    transport::RoadNetworkSource none;
    const auto r=rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),stock(),0,0,&none,&terrain);
    require(!r.definition.nodes.empty()&&!r.sidewalk.connected(),"unconnected station lost its author data");
}
void road_furniture_tests() {
    auto terrain=make_terrain();auto roads=road_at({},14.05);
    auto state=roads.capture_persistent_state();state.nodes[0].position.x=-40;state.nodes[1].position.x=50;
    require(roads.restore_persistent_state(state),"road furniture fixture");
    const auto start=std::chrono::steady_clock::now();
    const auto props=graphics::query_road_pedestrian_obstacles(roads,roads.segments().front(),&terrain);
    const auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    require(props.complete&&!props.cache_hit&&!props.obstacles.empty(),"actual road furniture unavailable");
    const auto cached=graphics::query_road_pedestrian_obstacles(roads,roads.segments().front(),&terrain);
    require(cached.complete&&cached.cache_hit&&cached.obstacles.size()==props.obstacles.size(),"road prop cache did not retain bounded metadata");
    const auto detached=roads.segments().front();
    require(!graphics::query_road_pedestrian_obstacles(roads,detached,&terrain).complete,"detached segment borrowed an authoritative cache entry");
    const auto mesh=graphics::build_road_segment_mesh(roads,roads.segments().front(),nullptr,&terrain);
    constexpr unsigned flags=graphics::RoadRenderGuardrail|graphics::RoadRenderPedestrianFence|
        graphics::RoadRenderStreetLight|graphics::RoadRenderTrafficSignal|graphics::RoadRenderRoadsideProp;
    for(const auto& v:mesh.vertices)if(v.road_flags&flags) {
        bool contained=false;
        for(const auto& obstacle:props.obstacles) {
            bool inside=true;for(unsigned axis=0;axis<3;++axis)inside&=v.position[axis]>=obstacle.minimum[axis]-1.e-5&&v.position[axis]<=obstacle.maximum[axis]+1.e-5;
            contained|=inside;
        }
        require(contained,"actual road prop vertex omitted from physical metadata");
    }
    auto station=stock();station.modules={{1,rail::RailStationModuleKind::Shop,rail::rail_station_shop_slot},
        {2,rail::RailStationModuleKind::ElevatorSet,rail::rail_station_elevator_slot}};
    const auto routes=rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),station,0,0,&roads,&terrain);
    require(routes.sidewalk.connected(),"pole-blocked long approach did not select clear short candidate");
    for(std::size_t i=1;i<routes.sidewalk.path.points.size();++i) {
        const auto a=routes.sidewalk.path.points[i-1],b=routes.sidewalk.path.points[i];
        const unsigned steps=std::max(1U,static_cast<unsigned>(std::ceil(std::hypot(b.x-a.x,b.z-a.z)/.05)));
        for(unsigned j=0;j<=steps;++j) {
            const double t=double(j)/steps,x=std::lerp(a.x,b.x,t),y=std::lerp(a.y,b.y,t),z=std::lerp(a.z,b.z,t);
            for(const auto& obstacle:props.obstacles)if(y+.04<obstacle.maximum[1]&&y+2.1>obstacle.minimum[1])
                require(x+.35<=obstacle.minimum[0]||x-.35>=obstacle.maximum[0]||z+.35<=obstacle.minimum[2]||z-.35>=obstacle.maximum[2],"selected sidewalk clips actual pole/cabinet/railing envelope");
        }
    }
    const std::array<graphics::RoadDrivewayAccess,1> driveway{{{1,{14.72,11.0},3.0}}};
    const auto shifted=graphics::query_road_pedestrian_obstacles(roads,roads.segments().front(),&terrain,{},driveway);
    require(shifted.complete&&!shifted.cache_hit,"driveway furniture edits used stale cached geometry");
    const std::array<graphics::RoadDrivewayAccess,1> blocking_driveway{{{1,{11.4,11.0},3.0}}};
    const auto ramp=graphics::query_road_pedestrian_obstacles(roads,roads.segments().front(),&terrain,{},blocking_driveway);
    require(ramp.complete&&ramp.driveway_ramps.size()==1&&near(ramp.driveway_ramps.front().first_station_metres,49.25)&&
        near(ramp.driveway_ramps.front().last_station_metres,53.55)&&ramp.driveway_ramps.front().side<0.,"query lost exact producer-accepted driveway ramp interval");
    require(rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),stock(),0,0,&roads,&terrain,{}, {},nullptr,blocking_driveway).sidewalk.status==rail::StationSidewalkStatus::Blocked,"normal-curb path floated over lowered driveway");
    const std::array<graphics::RoadDrivewayAccess,1> opposite_driveway{{{1,{11.4,17.1},3.0}}};
    require(rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),stock(),0,0,&roads,&terrain,{}, {},nullptr,opposite_driveway).sidewalk.connected(),"opposite-side driveway wrongly blocked supported sidewalk");
    auto slope_terrain=make_terrain();terrain::TerrainBrush slope;
    slope.operation=terrain::TerrainEditOperation::Slope;slope.center_x=0;slope.center_z=0;slope.end_x=0;slope.end_z=30;
    slope.target_height=0;slope.end_height=.15;slope.radius=100;slope.inner_radius=100;slope.strength=1;slope.falloff=terrain::TerrainBrushFalloff::Constant;
    require(terrain::apply_terrain_brush(slope_terrain,slope).success,"cross-slope fixture failed");
    const auto slope_route=rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),stock(),0,.1,&roads,&slope_terrain);
    require(slope_route.sidewalk.connected(),"mild cross-slope lost physical sidewalk");
    const auto feet=slope_route.sidewalk.path.points.front();
    const auto skin=graphics::road_surface_render_offset+graphics::road_sidewalk_render_height(6.5);
    require(near(feet.y,slope_terrain.sample_render_height(feet.x,feet.z)+skin),"sidewalk feet sampled centerline instead of actual edge terrain");
    require(std::abs(feet.y-(slope_terrain.sample_render_height(feet.x,14.05)+skin))>.01,"cross-slope test did not distinguish edge from centerline");
    const auto old_stamp=roads.change_stamp();require(roads.remove_segment(1),"remove physical road fixture");
    require(roads.change_stamp()!=old_stamp,"road removal did not invalidate physical cache key");
    state.nodes[0].position.x=-300;state.nodes[1].position.x=300;
    require(roads.restore_persistent_state(state),"long road fixture");
    require(!graphics::query_road_pedestrian_obstacles(roads,roads.segments().front(),&terrain).complete,"oversized road silently returned incomplete clear street");
    transport::RoadNetworkSource junction_roads;
    require(junction_roads.add_node({1,{0,14.05},{}})&&junction_roads.add_node({2,{50,14.05},{}})&&
        junction_roads.add_node({3,{-50,14.05},{}})&&junction_roads.add_node({4,{0,60},{}}),"junction obstacle nodes");
    for(const auto ends:std::array<std::array<transport::RoadSourceNodeId,2>,3>{{{1,2},{3,1},{1,4}}}) {
        transport::RoadSourceSegment segment;segment.id=junction_roads.segments().size()+1;segment.from_node=ends[0];segment.to_node=ends[1];
        require(junction_roads.add_segment(segment),"junction obstacle segment");
    }
    const auto physical=graphics::query_road_pedestrian_obstacles(junction_roads,junction_roads.segments().front(),&terrain);
    const auto native=graphics::build_road_junction_geometry(junction_roads,*junction_roads.find_node(1),&terrain);
    const auto approach=std::find_if(native.approaches.begin(),native.approaches.end(),[](const auto& a){return a.segment_id==1;});
    require(physical.complete&&approach!=native.approaches.end()&&near(physical.minimum_station_metres,approach->cutback.distance),"furniture query departed from native junction cutback");
    std::cout<<"Road furniture cold query "<<elapsed<<"ms, "<<props.obstacles.size()<<" bounds from "<<props.source_vertices<<" actual vertices; cache hit verified\n";
}
void rotated_road_furniture_tests() {
    const auto terrain=make_terrain();
    for(const auto id:{1U,2U})for(const double angle:{.63,.63+std::numbers::pi}) {
        const double side=id&1U?1.:-1.;
        const rail::StationPedestrianTransform transform{0,0,0,angle};
        auto roads=road_at(transform,side*22.6,transport::RoadProfile::Arterial);
        auto state=roads.capture_persistent_state();
        const auto first=rail::station_pedestrian_world_point({-120,0,side*22.6},transform);
        const auto last=rail::station_pedestrian_world_point({120,0,side*22.6},transform);
        state.nodes[0].position={first.x,first.z};state.nodes[1].position={last.x,last.z};
        require(roads.restore_persistent_state(state),"rotated arterial source fixture");
        const auto props=graphics::query_road_pedestrian_obstacles(roads,roads.segments().front(),&terrain);
        require(props.complete,"rotated actual road props incomplete");
        bool preserved_thin_fence=false;
        for(const auto& prop:props.obstacles) {
            const double broad=(prop.maximum[0]-prop.minimum[0])*(prop.maximum[2]-prop.minimum[2]);
            if(std::max(prop.width,prop.depth)>5. && std::min(prop.width,prop.depth)<.15 &&
                broad>prop.width*prop.depth*8.)preserved_thin_fence=true;
        }
        require(preserved_thin_fence,"long thin fence lost actual orientation");
        const auto mesh=graphics::build_road_segment_mesh(roads,roads.segments().front(),nullptr,&terrain);
        constexpr unsigned flags=graphics::RoadRenderGuardrail|graphics::RoadRenderPedestrianFence|
            graphics::RoadRenderStreetLight|graphics::RoadRenderTrafficSignal|graphics::RoadRenderRoadsideProp;
        for(const auto& vertex:mesh.vertices)if(vertex.road_flags&flags) {
            bool contained=false;
            for(const auto& prop:props.obstacles) {
                if(vertex.position[1]<prop.minimum[1]-1.e-5 || vertex.position[1]>prop.maximum[1]+1.e-5)continue;
                const double c=std::cos(prop.rotation),s=std::sin(prop.rotation);
                const double x=vertex.position[0]-prop.center_x,z=vertex.position[2]-prop.center_z;
                contained|=std::abs(x*c+z*s)<=prop.width*.5+1.e-5 && std::abs(-x*s+z*c)<=prop.depth*.5+1.e-5;
            }
            require(contained,"orientation-preserving bounds dropped a real prop vertex");
        }
        const auto routes=rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),stock(id),angle,0,&roads,&terrain);
        require(routes.sidewalk.connected()&&near(routes.sidewalk.ground_approach_metres,1.7),"safe rotated arterial sidewalk falsely blocked by long fence world AABB");
        for(std::size_t i=1;i<routes.sidewalk.path.points.size();++i) {
            const auto a=routes.sidewalk.path.points[i-1],b=routes.sidewalk.path.points[i];
            for(unsigned j=0;j<=20;++j) {
                const double t=double(j)/20.;const rail::StationPedestrianPoint p{std::lerp(a.x,b.x,t),std::lerp(a.y,b.y,t),std::lerp(a.z,b.z,t)};
                for(const auto& prop:props.obstacles)if(p.y+.04<prop.maximum[1]&&p.y+2.1>prop.minimum[1]) {
                    const double c=std::cos(prop.rotation),s=std::sin(prop.rotation),x=p.x-prop.center_x,z=p.z-prop.center_z;
                    require(std::abs(x*c+z*s)>=prop.width*.5+.36 || std::abs(-x*s+z*c)>=prop.depth*.5+.36,"rotated prop clearance was weakened");
                }
            }
        }
    }
    std::cout<<"Rotated arterial thin-fence bounds retain every actual vertex and unchanged .36m clearance\n";
}
}
int main(){try{graph_tests();road_tests();road_furniture_tests();rotated_road_furniture_tests();std::cout<<"Station pedestrian route authoring and real sidewalk tests passed\n";}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
