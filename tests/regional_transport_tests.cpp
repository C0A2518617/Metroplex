#include "engine/transport/regional_transport.h"
#include "engine/app/regional_transport_placement.h"
#include "engine/building/parcel_building.h"
#include "engine/building/zoned_parcel_bridge.h"
#include "engine/land_use/zoning_placement.h"
#include "engine/transport/road_geometry.h"
#include "engine/transport/road_corridor.h"
#include "engine/economy/flow_units.h"
#include "engine/graphics/regional_transport_render.h"
#include "engine/graphics/near_grass.h"
#include "engine/graphics/entity_selection.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>
#include <stdexcept>
using namespace metroplex::transport;
namespace {
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
void large_regional_terminals() {
    const RegionalTransportFacility port{0,RegionalTransportKind::CargoPort,{0,1.15,100},0,"コンテナ港"};
    const RegionalTransportFacility airport{0,RegionalTransportKind::RegionalAirport,{0,0,-900},0,"地方空港"};
    const auto port_site=regional_transport_footprint(port);
    const auto air_site=regional_transport_footprint(airport);
    const auto water=[](double,double z)->std::optional<double>{return z>=100 ? std::optional{0.0} : std::nullopt;};
    const auto shallow=[](double,double z)->std::optional<double>{
        return z>=100 && z<150 ? std::optional{0.0} : std::nullopt;
    };
    const TransportPoint sea{420,0,1300};
    const TransportPoint air{600,440,1300};
    require(port_site.width==240 && port_site.depth==90 && air_site.width==175 && air_site.depth==640,
        "large terminals retain their own physical reservations");
    require(cargo_port_water_path(port,sea,water) && !cargo_port_water_path(port,sea,shallow),
        "cargo terminal requires room for the complete ship to turn and leave the quay");
    require(!cargo_port_water_path(port,sea,[](double x,double z)->std::optional<double>{
        return z>=100 && !(x>-125&&x<125&&z>147&&z<170)?std::optional{0.0}:std::nullopt;
    }),"dry patches inside the turning area block cargo service");
    RoadNetworkSource roads;
    require(roads.add_node({1,{-100,0}}) && roads.add_node({2,{110,0}}) &&
        roads.add_node({3,{162,-1100}}) && roads.add_node({4,{162,-700}}) &&
        roads.add_segment({1,1,2,RoadProfile::Local}) &&
        roads.add_segment({2,3,4,RoadProfile::Local}),"gate and airport frontage");
    RegionalTransport system;
    require(system.set_connections({{1,OutsideConnectionKind::Sea,sea,"Sea"},
        {2,OutsideConnectionKind::Air,air,"Air"}}),"large terminal external links");
    const auto port_id=system.add_facility(port);
    const auto airport_id=system.add_facility(airport);
    const auto flat=[](double,double){return 0.0;};
    const std::array<TransportCatchment,1> demand{{{0,0,10000,2000}}};
    system.refresh(roads,demand,flat,water);
    require(port_id && airport_id && system.services().size()==2 &&
        system.services()[0].connected && system.services()[1].connected &&
        system.services()[0].passengers_per_hour==0 && system.services()[1].passengers_per_hour>0,
        "cargo port is a freight gateway while the airport handles passengers");
    bool berth=false,gate=false,taxi=false,runway=false;
    for(int i=0;i<1000;++i) {
        const auto vehicles=system.vehicles(flat);
        require(vehicles.size()==2,"connected terminals dispatch a ship and an aircraft");
        for(const auto& v:vehicles) {
            if(v.service_id==port_id) {
                require(v.position.z>=100,"cargo ship remains in the water");
                berth|=std::abs(v.position.x)<.01 &&
                    std::abs(v.position.z-100-cargo_port_berth_offset)<.01 && v.speed_kmh==0;
            }
            if(v.service_id!=airport_id) continue;
            gate|=std::abs(v.position.x-regional_airport_gate_x)<.01 && v.speed_kmh==0;
            taxi|=std::abs(v.position.x-regional_airport_taxiway_x)<.01 && v.speed_kmh>0;
            runway|=std::abs(v.position.x)<.01 && v.position.y<.5 && v.speed_kmh>90.0;
        }
        system.advance(1.0);
    }
    require(berth&&gate&&taxi&&runway,"vehicle motion reaches the berth, boarding bridge, taxiway and runway");
    const auto mesh=metroplex::graphics::build_regional_transport_static(system,flat);
    require(!mesh.indices.empty() && mesh.vertices.size()==mesh.structural_values.size(),
        "both terminal meshes use the production static renderer");
}
RoadNetworkSource streets(){RoadNetworkSource r;
    require(r.add_node({1,{0,0}})&&r.add_node({2,{400,0}})&&r.add_node({3,{400,400}}),"nodes");
    // Real straight road segments store no geometry; their endpoints belong to nodes.
    RoadSourceSegment a; a.id=1;a.from_node=1;a.to_node=2;
    RoadSourceSegment b=a;b.id=2;b.from_node=2;b.to_node=3;
    require(r.add_segment(a)&&r.add_segment(b),"segments");return r;}
void regional_site_reservations() {
    namespace app=metroplex::app;
    namespace building=metroplex::building;
    namespace land_use=metroplex::land_use;
    namespace placement=metroplex::placement;
    RegionalTransport transport;
    const auto airport=transport.add_facility({0,RegionalTransportKind::Airfield,{10,0,20},
        std::numbers::pi/2,"airport"});
    require(airport!=0,"airport created for physical reservations");
    const auto site=regional_transport_footprint(*transport.facility(airport));
    const std::array<placement::PlacementObstacle,3> existing{{
        {site.center_x+100,site.center_z,8,8,0}, // civic facility on runway
        {site.center_x-90,site.center_z,12,12,0}, // station footprint
        {site.center_x,site.center_z+100,8,8,0}}}; // clear depot
    require(app::regional_site_overlaps_obstacles(site,std::span(existing).subspan(0,1)) &&
        app::regional_site_overlaps_obstacles(site,std::span(existing).subspan(1,1)) &&
        !app::regional_site_overlaps_obstacles(site,std::span(existing).subspan(2,1)),
        "candidate regional facility collides with civic and station footprints only when they overlap");
    std::vector<placement::PlacementObstacle> obstacles;
    app::append_regional_placement_obstacles(transport.state().facilities,obstacles);
    placement::PlacementRequest request{};
    request.x=site.center_x+100;request.z=site.center_z;request.width=8;request.depth=8;
    request.align_to_road=false;request.require_road_connection=false;
    auto roads=streets();
    require(placement::solve(request,roads,obstacles,{false,true}).failure==placement::PlacementFailure::Collision,
        "a later civic, utility, station or depot footprint cannot occupy the runway");
    request.z+=100;
    require(placement::solve(request,roads,obstacles,{false,true}).valid,
        "a separate facility remains placeable");
    const std::array<std::array<double,2>,2> crossing{{
        {{site.center_x-200,site.center_z}},{{site.center_x+200,site.center_z}}}};
    const std::array<std::array<double,2>,2> clear{{
        {{site.center_x-200,site.center_z+100}},{{site.center_x+200,site.center_z+100}}}};
    require(app::regional_facility_intersects_corridor(transport.state().facilities,crossing,2) &&
        !app::regional_facility_intersects_corridor(transport.state().facilities,clear,2),
        "later road or surface rail corridors cannot cross the actual rotated runway");
    const std::array<land_use::ZoningRect,1> zone{{
        app::regional_footprint_zoning_rect(site)}};
    const std::array<land_use::ZoningRect,2> cells{{
        {site.center_x+99,site.center_z-1,site.center_x+101,site.center_z+1,0},
        {site.center_x+99,site.center_z+99,site.center_x+101,site.center_z+101,0}}};
    const auto available=land_use::exclude_zoning_footprints(cells,zone);
    require(available.size()==1 && available.front().minimum_z==cells[1].minimum_z,
        "new zoning excludes the runway while permitting neighbouring land");

    // Start with real player zoning and road frontage, then place and remove
    // a stop on one candidate. Existing designations survive the reservation.
    metroplex::world::ChunkWorld world{{1000,4,0xCAFE}};
    land_use::ZoningSystem zoning(world);
    const auto grid=land_use::build_roadside_zoning_grid(roads,100,0,
        {.cell_size=1,.frontage_depth=4,.query_radius=45,.maximum_cells=4096});
    require(!grid.empty() && !zoning.paint_rectangles(grid,land_use::ZoningDesignationType::Residential,1).empty(),
        "real roadside zoning established");
    const auto original=building::build_zoned_parcel_formation(world,zoning,roads);
    const building::ParcelFormationInput::Candidate* first=nullptr;
    for(const auto& chunk:original)if(!chunk.candidates.empty()){first=&chunk.candidates.front();break;}
    require(first!=nullptr,"zoning formed candidate parcels");
    RegionalTransport local;
    const auto stop=local.add_facility({0,RegionalTransportKind::BusStop,
        {first->footprint.center_x,0,first->footprint.center_z},0,"stop"});
    require(stop!=0,"stop reservation created");
    auto filtered=original;
    const auto removed=app::exclude_regional_facility_parcels(filtered,local.state().facilities);
    require(removed>0,"preexisting zoned candidate beneath stop is excluded");
    const auto zoning_count=zoning.designations().size();
    building::ParcelBuildingConfig config{};config.minimum_area=20;config.minimum_frontage=4;
    building::ParcelBuildingSystem parcels(world.chunks().size(),config);
    (void)parcels.rebuild_dirty(original,static_cast<std::uint32_t>(world.chunks().size()));
    const auto original_count=parcels.parcels().size();
    require(original_count>removed && building::rebuild_changed_zoned_parcels(parcels,original,filtered)>0,
        "placing a stop rebuilds the affected parcel candidates");
    for(const auto& parcel:parcels.parcels())
        require(!app::regional_facility_overlaps(parcel.footprint,local.state().facilities),
            "growth cannot recreate a lot under the stop");
    require(local.remove_facility(stop) &&
        app::exclude_regional_facility_parcels(filtered,local.state().facilities)==0 &&
        building::rebuild_changed_zoned_parcels(parcels,filtered,original)>0 &&
        parcels.parcels().size()==original_count && zoning.designations().size()==zoning_count,
        "removing the stop restores the original zoning and candidate lots");
}
void regional_existing_transport_clearance() {
    namespace app=metroplex::app;
    namespace building=metroplex::building;
    namespace corridor=metroplex::corridor;
    namespace rail=metroplex::rail;
    namespace terrain=metroplex::terrain;
    RegionalTransportFacility airport{1,RegionalTransportKind::Airfield,{0,0,0},0,"airport"};
    const auto runway=regional_transport_footprint(airport);
    RoadNetworkSource arterial;
    require(arterial.add_node({1,{-28,-200}}) && arterial.add_node({2,{-28,200}}) &&
        arterial.add_segment({1,1,2,RoadProfile::Arterial}),"wide road fixture");
    require(app::regional_site_intersects_roads(runway,arterial,{}),
        "road surface, not just centreline, overlaps airport boundary");
    RoadNetworkSource clear_road;
    require(clear_road.add_node({1,{-40,-200}}) && clear_road.add_node({2,{-40,200}}) &&
        clear_road.add_segment({1,1,2,RoadProfile::Arterial}),"clear wide road fixture");
    require(!app::regional_site_intersects_roads(runway,clear_road,{}),
        "separate road surface does not falsely block the airport");

    // A custom road may have the centreline close to one edge. Reversing the
    // actual direction puts the wide side toward the site instead of away.
    auto definition=road_corridor_definition(RoadProfile::Local);
    definition.asset_id={0xC0A5U,7U};definition.name="asymmetric test road";
    definition.elements.front().width+=10.0;
    definition.centerline_offset_from_left=2.0;
    const auto compiled=corridor::compile_corridor_definition(definition);
    require(compiled.success(),"custom asymmetric road compiled");
    const std::array<RoadSegmentCorridorBinding,1> binding{{{1,&compiled.runtime,true}}};
    const building::ParcelFootprint block{0,0,20,20,0};
    RoadNetworkSource asymmetric;
    require(asymmetric.add_node({1,{-18,-50}}) && asymmetric.add_node({2,{-18,50}}) &&
        asymmetric.add_segment({1,1,2,RoadProfile::Local}),"asymmetric road fixture");
    require(!app::regional_site_intersects_roads(block,asymmetric,binding),
        "a site's clear side of an asymmetric custom road remains usable");
    RoadNetworkSource reversed;
    require(reversed.add_node({1,{-18,50}}) && reversed.add_node({2,{-18,-50}}) &&
        reversed.add_segment({1,1,2,RoadProfile::Local}),"reversed custom road fixture");
    require(app::regional_site_intersects_roads(block,reversed,binding),
        "reversing an asymmetric custom road detects its wide occupied side");
    RegionalTransportFacility wide_stop;wide_stop.kind=RegionalTransportKind::BusStop;wide_stop.name="wide";
    wide_stop.position={-45,0,-30};
    require(RegionalTransport::snap_bus_stop(asymmetric,wide_stop,18,binding) &&
        wide_stop.position.x < -18-compiled.runtime.right_extent &&
        wide_stop.bus_curb.style==BusStopStyle::Pole &&
        std::abs(wide_stop.position.z+30)<1e-7,
        "bus stop snaps to the outer narrow sidewalk even when its centreline is over 18 m away");
    RegionalTransportFacility narrow_stop; narrow_stop.kind=RegionalTransportKind::BusStop;narrow_stop.name="narrow";
    narrow_stop.position={-15,0,30};
    require(RegionalTransport::snap_bus_stop(asymmetric,narrow_stop,18,binding) &&
        narrow_stop.position.x < -18+compiled.runtime.left_extent &&
        narrow_stop.position.x > -18 && narrow_stop.bus_curb.style==BusStopStyle::Shelter,
        "opposite shelter fits on the actual wide sidewalk of an asymmetric street");
    RegionalTransport buses;
    const auto a=buses.add_facility(wide_stop),b=buses.add_facility(narrow_stop);
    require(a && b && buses.add_line("custom road",{a,b},asymmetric,nullptr,binding),
        "both curb-directed custom-road stops remain routable on their actual street");
    auto extreme=compiled.runtime;extreme.left_extent=2;extreme.right_extent=98;extreme.total_width=100;
    const std::array<RoadSegmentCorridorBinding,1> extreme_binding{{{1,&extreme,true}}};
    RegionalTransportFacility unroutable;unroutable.kind=RegionalTransportKind::BusStop;
    unroutable.position={-18,0,0};
    require(!RegionalTransport::snap_bus_stop(asymmetric,unroutable,18,extreme_binding) &&
        unroutable.position.x==-18 && unroutable.position.z==0,
        "a shelter beyond the routing anchor limit is rejected without moving the candidate");

    RoadNetworkSource curved;
    require(curved.add_node({1,{-25,-50}}) && curved.add_node({2,{-25,50}}),"curve nodes");
    RoadSourceSegment curve{1,1,2,RoadProfile::Local};
    curve.curve=RoadCubicBezier{{-25,-50},{20,-50},{20,50},{-25,50}};
    require(curved.add_segment(curve) && app::regional_site_intersects_roads(block,curved,{}),
        "a curved road is checked along its actual centreline, not its end chord");
    const building::ParcelFootprint rotated{0,0,10,100,std::numbers::pi/2};
    RoadNetworkSource rotated_road;
    require(rotated_road.add_node({1,{40,12}}) && rotated_road.add_node({2,{50,12}}) &&
        rotated_road.add_segment({1,1,2,RoadProfile::Arterial}) &&
        app::regional_site_intersects_roads(rotated,rotated_road,{}),
        "rotated long footprint and road surface meet near its far end");

    terrain::TerrainConfig config;config.fixture=terrain::TerrainFixture::Flat;
    config.amplitude=0;config.water_level=-100;
    terrain::TerrainHeightfield ground(config);
    std::array<rail::RailNode,8> nodes{};
    std::array<rail::RailEdge,4> tracks{};
    for(std::size_t i=0;i<tracks.size();++i) {
        const double x=(static_cast<double>(i)-1.5)*rail::rail_bundle_spacing_metres;
        const auto first=static_cast<rail::RailNodeId>(i*2+1);
        nodes[i*2]={first,x,-20,0};nodes[i*2+1]={first+1,x,20,0};
        tracks[i].id=static_cast<rail::RailEdgeId>(i+1);tracks[i].from=first;tracks[i].to=first+1;
    }
    const building::ParcelFootprint outer_lane{10,0,2,2,0};
    require(!app::regional_site_intersects_rail(outer_lane,nodes,std::span(tracks).first(3),ground) &&
        app::regional_site_intersects_rail(outer_lane,nodes,tracks,ground),
        "every real lane of a four-track bundle reserves its own ground");
    const std::array<rail::RailNode,2> deep_nodes{{{1,0,-20,-10},{2,0,20,-10}}};
    std::array<rail::RailEdge,1> tunnel{};tunnel[0].id=1;tunnel[0].from=1;tunnel[0].to=2;
    tunnel[0].elevation_mode=rail::RailElevationMode::Underground;
    require(!app::regional_site_intersects_rail(block,deep_nodes,tunnel,ground),
        "a sufficiently covered underground railway does not occupy the surface");
    const std::array<rail::RailNode,2> shallow_nodes{{{1,0,-20,-2},{2,0,20,-2}}};
    require(app::regional_site_intersects_rail(block,shallow_nodes,tunnel,ground),
        "a shallow underground section still reserves its surface footprint");
    const std::array<rail::RailNode,3> portal_nodes{{{1,0,-30,0},{2,0,-10,0},{3,0,20,-10}}};
    std::array<rail::RailEdge,2> portal{};
    portal[0].id=1;portal[0].from=1;portal[0].to=2;
    portal[1].id=2;portal[1].from=2;portal[1].to=3;
    portal[1].elevation_mode=rail::RailElevationMode::Underground;
    const building::ParcelFootprint portal_site{0,-4.2,1,1,0};
    require(!app::regional_site_intersects_rail(portal_site,portal_nodes,std::span(portal).first(1),ground) &&
        app::regional_site_intersects_rail(portal_site,portal_nodes,portal,ground),
        "underground entrance reserves its surface portal beyond the adjacent track end");
    portal[1].enabled=false;
    require(!app::regional_site_intersects_rail(portal_site,portal_nodes,portal,ground),
        "removed or disabled track does not reserve a phantom portal");
}
}
int main(){try{
    large_regional_terminals();
    regional_site_reservations();
    regional_existing_transport_clearance();
    {
        RegionalTransport sites;
        RegionalFacilityFootprints footprints;
        require(!footprints.update(sites) && footprints.footprints().empty(),"empty region has no occupied scenery");
        const auto airport=sites.add_facility({0,RegionalTransportKind::Airfield,{10,0,20},
            std::numbers::pi/2,"飛行場"});
        require(airport && footprints.update(sites),"airport registers its ground footprint");
        const auto occupied=footprints.footprints().front();
        require(std::abs(occupied.center_x-10)<1e-8 && std::abs(occupied.center_z+2.5)<1e-8 &&
            std::abs(occupied.rotation+std::numbers::pi/2)<1e-8,
            "airport footprint follows the clockwise rendered site");
        require(metroplex::building::parcel_footprints_overlap(occupied,{140,-2.5,1,1,0}) &&
            !metroplex::building::parcel_footprints_overlap(occupied,{10,130,1,1,0}),
            "rotated runway reserves its physical long axis");
        const auto generation=footprints.generation();
        require(sites.rename(airport,"改名") && !footprints.update(sites) &&
            footprints.generation()==generation,"renaming does not rebuild derived scenery");
        const auto saved=sites.state();
        require(sites.remove_facility(airport) && footprints.update(sites) && footprints.footprints().empty(),
            "demolition releases scenery reservation");
        require(sites.restore(saved) && footprints.update(sites) && footprints.footprints().size()==1,
            "save restore reconstructs scenery reservation");
        sites.reset();footprints.invalidate();
        require(footprints.update(sites) && footprints.footprints().empty(),
            "a fresh world cannot retain a previous world's sites");
        RegionalTransportFacility harbor{1,RegionalTransportKind::Harbor,{0,0,0},std::numbers::pi/2,"港"};
        const auto dock=regional_transport_footprint(harbor);
        require(std::abs(dock.center_x-6.0)<1e-8 && std::abs(dock.center_z)<1e-8 &&
            metroplex::building::parcel_footprints_overlap(dock,{26,0,1,1,0}) &&
            !metroplex::building::parcel_footprints_overlap(dock,{0,23,1,1,0}),
            "rotated harbor reserves the dock rather than a perpendicular strip");

        metroplex::terrain::TerrainConfig flat_config;
        flat_config.fixture=metroplex::terrain::TerrainFixture::Flat;
        flat_config.amplitude=0;flat_config.water_level=-100;
        metroplex::terrain::TerrainHeightfield flat_ground(flat_config);
        metroplex::graphics::NearGrassRequest request;
        request.radius=65;request.full_density_radius=50;request.cell_size=1;
        const auto clear_grass=metroplex::graphics::build_near_grass(flat_ground,{}, {},91,request);
        const std::array sites_for_grass{occupied};
        const auto reserved_grass=metroplex::graphics::build_near_grass(flat_ground,{},sites_for_grass,91,request);
        require(!reserved_grass.tufts.empty() && reserved_grass.tufts.size()<clear_grass.tufts.size(),
            "physical facility footprint excludes nearby grass without clearing the landscape");
        for(const auto& tuft:reserved_grass.tufts) {
            const double dx=tuft.x-occupied.center_x,dz=tuft.z-occupied.center_z;
            const double c=std::cos(occupied.rotation),s=std::sin(occupied.rotation);
            require(std::abs(dx*c+dz*s)>occupied.width*.5 ||
                std::abs(-dx*s+dz*c)>occupied.depth*.5,"grass grows on the rotated airfield");
        }
    }
    auto roads=streets();RegionalTransport system;
    const auto a=system.add_facility({0,RegionalTransportKind::BusStop,{40,0,5},0,"住宅前"});
    const auto b=system.add_facility({0,RegionalTransportKind::BusStop,{395,0,300},0,"商店街"});
    require(a&&b,"stops created");const auto line=system.add_line("町内線",{a,b},roads);require(line,"line has a road route");
    const TransportCatchment demand[]{{40,0,1000,0},{400,300,0,550}};
    const TransportHeight flat=[](double,double){return 0.0;};
    system.refresh(roads,demand,flat);
    require(system.route(line)&&system.route(line)->connected,"connected route");
    require(std::abs(system.route(line)->length-1320)<.001,"follows L-shaped streets, including partial segments");
    const std::array<float,4> route_color{.12F,.68F,.94F,1},stop_color{.90F,.96F,1.F,1};
    BusLine draft;draft.stops={a};
    auto solved=build_bus_route(roads,system.state().facilities,draft);
    const auto one_stop=metroplex::graphics::build_regional_bus_route_preview(
        solved,system.state().facilities,draft.stops,flat,route_color,stop_color);
    require(one_stop.stops_rendered==1 && one_stop.path_sections==0 && !one_stop.mesh.indices.empty(),
        "the first selected stop has a marker without a fabricated route");
    draft.stops.push_back(b);solved=build_bus_route(roads,system.state().facilities,draft);
    const auto before_preview=system.state();
    const auto bus_preview=metroplex::graphics::build_regional_bus_route_preview(
        solved,system.state().facilities,draft.stops,flat,route_color,stop_color);
    require(solved.connected && bus_preview.stops_rendered==2 && bus_preview.path_sections>0,
        "a complete draft shows both stops and its physical road path");
    const auto vertex_near=[&](double min_x,double max_x,double min_z,double max_z){return
        std::any_of(bus_preview.mesh.vertices.begin(),bus_preview.mesh.vertices.end(),[&](const auto& v){
            return v.position[0]>=min_x && v.position[0]<=max_x && v.position[2]>=min_z && v.position[2]<=max_z;});};
    require(vertex_near(398,402,120,180) && !vertex_near(180,260,120,180),
        "preview follows the L-shaped street instead of a diagonal shortcut");
    require(std::all_of(bus_preview.mesh.vertices.begin(),bus_preview.mesh.vertices.end(),[](const auto& v){
        return v.color[3]>0 && (v.asset_material & metroplex::graphics::data_overlay_material_marker)!=0;
    }),"route and stop indicators stay visible in information overlays");
    require(system.state().next_id==before_preview.next_id && system.state().lines.size()==before_preview.lines.size() &&
        system.state().passenger_journeys==before_preview.passenger_journeys && system.state().fares==before_preview.fares,
        "preview does not create services, passengers, or finances");
    const auto initial_visuals=metroplex::graphics::build_regional_transport_vehicles(system,flat,0,0);
    const auto fixed_visuals=metroplex::graphics::build_regional_transport_static(system,flat);
    require(initial_visuals.vehicles.size()==2 && !fixed_visuals.indices.empty(),
        "stops and moving buses are published independently");
    metroplex::graphics::IndividualPickIndex bus_pick;
    bus_pick.update(&initial_visuals.mesh,initial_visuals.vehicles);
    for(const auto& bus:initial_visuals.vehicles) {
        require(bus.id && bus.source==5 && !bus_pick.mesh(bus).indices.empty(),
            "each regional vehicle has a selectable, bounded body");
        const double origin[]{bus.position[0],bus.position[1]+50.0,bus.position[2]};
        const double downward[]{0,-1,0};
        const auto hit=bus_pick.pick(origin,downward,100.0);
        require(hit && hit->visual.id==bus.id,"clicking a bus hits its independent body");
    }
    const auto initial=system.vehicles(flat);system.advance(50);const auto moved=system.vehicles(flat);
    require(initial.size()==2&&moved.size()==2&&initial[0].id==moved[0].id,"stable bus identity");
    require(std::hypot(initial[0].position.x-moved[0].position.x,initial[0].position.z-moved[0].position.z)>50,"bus moves");
    const auto moved_visuals=metroplex::graphics::build_regional_transport_vehicles(system,flat,0,0);
    require(moved_visuals.vehicles.size()==2 && moved_visuals.vehicles[0].id==initial_visuals.vehicles[0].id &&
        std::hypot(moved_visuals.vehicles[0].position[0]-initial_visuals.vehicles[0].position[0],
            moved_visuals.vehicles[0].position[2]-initial_visuals.vehicles[0].position[2])>50,
        "moving presentation retains identity and follows the simulation");
    require(system.state().passenger_journeys>0&&system.state().fares>0,"served trips and fares");
    const auto& bus_service=system.services().front();
    require(std::abs(bus_service.monthly_cost-10.0)<1e-8 &&
        std::abs(bus_service.monthly_revenue-metroplex::economy::monthly_from_hourly(bus_service.passengers_per_hour*220/300000))<1e-8,
        "bus fares and operating costs use 300,000-yen ledger units");
    const double trips_before=system.state().passenger_journeys, fares_before=system.state().fares;
    const double physical_before=system.state().elapsed_seconds;
    system.advance(.05,3.0);
    require(std::abs(system.state().passenger_journeys-trips_before-bus_service.passengers_per_hour*3.0)<1e-8 &&
        std::abs(system.state().fares-fares_before-bus_service.monthly_revenue*3.0/metroplex::economy::service_hours_per_city_month)<1e-8 &&
        std::abs(system.state().elapsed_seconds-physical_before-.05)<1e-8,
        "passenger totals use city hours while vehicle motion uses physical seconds");
    require(system.transit_share(40,0)>0&&system.transit_share(2000,2000)==0,"only covered areas receive modal feedback");
    const auto before_save=system.vehicles(flat);
    RegionalTransport loaded;require(loaded.restore(system.state()),"restore valid line");loaded.refresh(roads,demand,flat);
    require(loaded.vehicles(flat)[0].position.x==before_save[0].position.x,"save restores vehicle phase");
    require(roads.remove_segment(2),"disconnect street");loaded.refresh(roads,demand,flat);
    const auto broken=build_bus_route(roads,loaded.state().facilities,draft);
    const auto broken_preview=metroplex::graphics::build_regional_bus_route_preview(
        broken,loaded.state().facilities,draft.stops,flat,route_color,stop_color);
    require(!broken.connected && broken_preview.stops_rendered==2 && broken_preview.path_sections==0,
        "disconnected stops remain marked without an invented connection");
    const auto before=loaded.state().passenger_journeys;loaded.advance(60);
    require(loaded.vehicles(flat).empty()&&loaded.state().passenger_journeys==before,"disconnected route stops vehicles and fares");
    require(loaded.remove_facility(a)&&loaded.state().lines.empty(),"stop demolition removes invalid references");
    auto corrupt=system.state();corrupt.lines[0].stops.push_back(999);require(!loaded.restore(corrupt),"reject dangling references");
    roads=streets();require(roads.update_segment_directionality(1,RoadDirectionality::OneWay),"one way");
    RegionalTransport one_way;const auto c=one_way.add_facility({0,RegionalTransportKind::BusStop,{40,0,5},0,"A"});const auto d=one_way.add_facility({0,RegionalTransportKind::BusStop,{300,0,5},0,"B"});
    require(!one_way.add_line("No return",{c,d},roads),"one-way dead end cannot operate a return service");
    RegionalTransport empty;roads=streets();const auto e=empty.add_facility({0,RegionalTransportKind::BusStop,{40,0,5},0,"A"}),f=empty.add_facility({0,RegionalTransportKind::BusStop,{300,0,5},0,"B"});require(empty.add_line("Empty",{e,f},roads),"empty town can build a line");empty.refresh(roads,{},flat);empty.advance(3600);require(empty.state().passenger_journeys==0,"no fabricated passengers in empty town");
    RegionalTransport outside;require(outside.set_connections({{100,OutsideConnectionKind::Sea,{-1000,0,0},"航路",true},{101,OutsideConnectionKind::Air,{-2000,500,0},"空路",true},
        {102,OutsideConnectionKind::Rail,{0,0,0},"鉄道",true}}),"outside points");
    const auto port=outside.add_facility({0,RegionalTransportKind::Harbor,{-40,0,0},0,"港"});const auto air=outside.add_facility({0,RegionalTransportKind::Airfield,{0,0,40},0,"飛行場"});require(port&&air,"gateways");
    const TransportWaterQuery sea=[](double x,double)->std::optional<double>{return x<=-70?std::optional{0.0}:std::nullopt;};
    outside.refresh(roads,demand,flat);require(outside.vehicles(flat).size()==1 && !outside.connection_reachable(102),
        "unknown water and rail access must not invent connections");
    outside.refresh(roads,demand,flat,sea,[](const OutsideConnection&){return true;});
    require(outside.vehicles(flat).size()==2&&outside.connection_reachable(102),"automatic external ships and aircraft");
    for(const auto& vehicle:outside.vehicles(flat))if(vehicle.kind==RegionalTransportKind::Harbor)
        require(vehicle.position.x<=-82.0,"a ferry starts and travels on water, not the landward quay approach");
    bool seen_inbound=false,seen_outbound=false;
    for(int second=0;second<160;++second) {
        for(const auto& ferry:outside.vehicles(flat))if(ferry.kind==RegionalTransportKind::Harbor) {
            const double fx=std::sin(ferry.heading),fz=std::cos(ferry.heading);
            if(ferry.speed_kmh>0) {seen_inbound|=fx>0;seen_outbound|=fx<0;}
            require(ferry.position.x<=-40.0-48.0,
                "ferry clears the quay and its 30 m pier");
            // The bow reaches 16 m forward, the stern 13 m behind, and
            // the path validates the four-metre half beam on each side.
            for(double along:{-13.0,16.0})for(double beam:{-4.0,0.0,4.0})
                require(sea(ferry.position.x+fx*along+fz*beam,
                    ferry.position.z+fz*along-fx*beam).has_value(),
                    "ferry bow and stern stay over water in both directions");
        }
        outside.advance(1.0);
    }
    require(seen_inbound&&seen_outbound,"verify both directions of the ferry route");
    outside.advance(80);require(outside.state().external_arrivals>0,"external passenger demand served");
    const TransportWaterQuery barrier=[](double x,double)->std::optional<double>{
        return x<=-70 && !(x>=-520&&x<=-512)?std::optional{0.0}:std::nullopt;};
    outside.refresh(roads,demand,flat,barrier);require(outside.vehicles(flat).size()==1,
        "ship cannot cross even a narrow dry island at sea level");
    const auto blocked_port=std::find_if(outside.services().begin(),outside.services().end(),
        [&](const auto& service){return service.id==port;});
    require(blocked_port!=outside.services().end() && !blocked_port->connected &&
        std::abs(blocked_port->monthly_cost-8'000'000.0/300'000.0)<1e-8,
        "a disconnected harbor still has fixed maintenance");
    require(!harbor_water_path({0,0,0},{-1000,0,0},{}),"unknown water cannot create a route");
    const TransportWaterQuery shallow_link=[](double,double)->std::optional<double>{return 0.0;};
    require(!harbor_water_path({0,0,0},{10,0,0},shallow_link),
        "a connection too short to hold the ferry is rejected");
    require(!harbor_water_path({0,0,0},{60,0,0},shallow_link),
        "a connection must hold the whole berth beyond the pier");
    const TransportWaterQuery offshore=[](double x,double)->std::optional<double>{return x>=5?std::optional{0.0}:std::nullopt;};
    TransportPoint berth{};
    require(harbor_water_path({0,0,0},{150,0,0},offshore,&berth) && berth.x>=48.0,
        "a shallow shoreline leaves room between the pier and the berth");
    const TransportWaterQuery dry_beyond=[](double x,double)->std::optional<double>{return x>=5&&x<=150?std::optional{0.0}:std::nullopt;};
    require(!harbor_water_path({0,0,0},{150,0,0},dry_beyond),
        "ferry bow cannot leave the water at the outside endpoint");
    {
        RegionalTransport flights;
        require(flights.set_connections({{1,OutsideConnectionKind::Air,{1100,600,1000},"air",true}}),"flight connection");
        const auto airport=flights.add_facility({0,RegionalTransportKind::Airfield,{100,0,0},std::numbers::pi/2,"airport"});
        require(airport,"flight airfield");
        // A ridge on the diagonal outside route must clear the whole aircraft
        // footprint, while both ground rolls follow the rotated runway.
        const TransportHeight terrain=[](double x,double z){return x>=850 && x<=950 && z>=350 && z<=650?600.0:0.0;};
        flights.refresh(roads,demand,terrain);
        bool departed=false,landed=false,ridge=false,parked=false;
        for(int second=0;second<140;++second) {
            const auto aircraft=flights.vehicles(terrain);
            require(aircraft.size()==1 && aircraft[0].id==(airport<<8U),"stable aircraft identity");
            const auto& p=aircraft[0];
            require(std::isfinite(p.position.x) && std::isfinite(p.position.y) &&
                std::isfinite(p.position.z) && std::isfinite(p.heading),"finite aircraft pose");
            for(double dx:{-16.0,0.0,16.0})for(double dz:{-16.0,0.0,16.0})
                require(p.position.y>=terrain(p.position.x+dx,p.position.z+dz),
                    "aircraft body clears terrain");
            if(std::abs(p.speed_kmh-90.0)<.01 || p.speed_kmh==0.0) {
                require(std::abs(p.position.z)<1e-8 && p.position.x>=-30.001 && p.position.x<=170.001 &&
                    std::abs(std::cos(p.heading))<1e-8,"ground motion follows the rotated runway");
                parked|=p.speed_kmh==0.0;
                if(p.speed_kmh>0) {departed|=std::sin(p.heading)>0;landed|=std::sin(p.heading)<0;}
            }
            if(terrain(p.position.x,p.position.z)>0) {
                ridge=true;require(p.position.y>=terrain(p.position.x,p.position.z)+35.0,
                    "aircraft clears a high ridge in flight");
            }
            flights.advance(1.0);
        }
        require(departed&&landed&&ridge&&parked,"exercise takeoff, landing, high terrain and dwell");
        const auto flight_before_save=flights.vehicles(terrain).front();
        RegionalTransport restored;require(restored.restore(flights.state()),"save aircraft phase");
        restored.refresh(roads,demand,terrain);
        const auto after=restored.vehicles(terrain).front();
        require(flight_before_save.id==after.id && std::abs(flight_before_save.position.x-after.position.x)<1e-8 &&
            std::abs(flight_before_save.position.y-after.position.y)<1e-8 && std::abs(flight_before_save.position.z-after.position.z)<1e-8,
            "loading restores the aircraft's physical phase");
        RegionalTransport extreme;
        const double huge=std::numeric_limits<double>::max();
        require(extreme.set_connections({{1,OutsideConnectionKind::Air,{huge,0,huge},"unrepresentable",true}}) &&
            extreme.add_facility({0,RegionalTransportKind::Airfield,{100,0,0},0,"airport"}),"finite extreme state");
        extreme.refresh(roads,demand,terrain);
        require(extreme.vehicles(terrain).empty(),"unrepresentable flight distance emits no non-finite pose");
    }
    {
        RegionalTransport markers;
        require(markers.set_connections({{1,OutsideConnectionKind::Road,{0,0,-2400},"road",true},
            {2,OutsideConnectionKind::Rail,{300,0,2400},"rail",true},
            {3,OutsideConnectionKind::Sea,{-1000,0,0},"sea",true},
            {4,OutsideConnectionKind::Air,{1000,500,0},"air",true}}),"marker connections");
        const auto ground=[](double,double){return 17.0;};
        const auto signs=metroplex::graphics::build_regional_transport_static(markers,ground);
        const auto near=[&](double x,double z){return std::any_of(signs.vertices.begin(),signs.vertices.end(),
            [&](const auto& v){return std::abs(v.position[0]-x)<20 && std::abs(v.position[2]-z)<20 && v.position[1]>=17;});};
        require(near(0,-2400) && near(300,2400),"ground road and rail links have visible boundary markers");
        require(!near(-1000,0) && !near(1000,0),"sea and air links have no floating marker");
    }
    {
        RegionalTransport terminals;
        require(terminals.set_connections({{100,OutsideConnectionKind::Air,{-2000,500,0},"air",true}}),"air connection");
        require(terminals.add_facility({0,RegionalTransportKind::Airfield,{0,0,30},0,"first"}),"first airport");
        terminals.refresh(roads,demand,flat);
        const double expected=terminals.services().front().passengers_per_hour;
        require(terminals.add_facility({0,RegionalTransportKind::Airfield,{30,0,30},0,"second"}),"second airport");
        terminals.refresh(roads,demand,flat);
        require(std::abs(terminals.services()[0].passengers_per_hour+
            terminals.services()[1].passengers_per_hour-expected)<1e-8,
            "multiple external terminals share regional demand");
    }
    {
        RegionalTransport alternatives;
        require(alternatives.set_connections({{100,OutsideConnectionKind::Sea,{-1000,0,0},"blocked",true},
            {101,OutsideConnectionKind::Sea,{-1000,0,200},"open",true}}),"alternative sea routes");
        const auto port_id=alternatives.add_facility({0,RegionalTransportKind::Harbor,{-40,0,0},0,"port"});
        const TransportWaterQuery around_island=[](double x,double z)->std::optional<double>{
            return x<=-70 && !(x>=-520&&x<=-512&&std::abs(z)<12)?std::optional{0.0}:std::nullopt;};
        alternatives.refresh(roads,demand,flat,around_island);
        const auto port_service=std::find_if(alternatives.services().begin(),alternatives.services().end(),
            [&](const auto& service){return service.id==port_id;});
        require(port_service!=alternatives.services().end() && port_service->connected &&
            port_service->outside_connection==101,"use a reachable sea connection when the nearest is blocked");
    }
    {
        RegionalTransport overlap;const auto first=overlap.add_facility({0,RegionalTransportKind::BusStop,{40,0,5},0,"A"});
        const auto second=overlap.add_facility({0,RegionalTransportKind::BusStop,{395,0,300},0,"B"});
        const auto first_line=overlap.add_line("one",{first,second},roads);
        require(first_line,"first overlapping line");
        overlap.refresh(roads,demand,flat);
        const double original=overlap.services()[0].passengers_per_hour;
        const double original_share=overlap.transit_share(40,0);
        require(overlap.add_line("two",{first,second},roads),"second overlapping line");
        overlap.refresh(roads,demand,flat);
        require(std::abs(overlap.services()[0].passengers_per_hour+overlap.services()[1].passengers_per_hour-original)<1e-8 &&
            std::abs(overlap.transit_share(40,0)-original_share)<1e-8,"overlapping lines share the same demand");
        const TransportCatchment crowded[]{{40,0,1'000'000,0},{400,300,0,1'000'000}};
        overlap.refresh(roads,crowded,flat);
        require(overlap.transit_share(40,0)>0 && overlap.transit_share(40,0)<.18,
            "transit share respects finite vehicle capacity");
        require(overlap.set_line_enabled(first_line,false),"suspend line");overlap.refresh(roads,demand,flat);
        require(!overlap.services()[0].connected && overlap.services()[0].monthly_revenue==0 &&
            std::abs(overlap.services()[0].monthly_cost-2.5)<1e-8,
            "suspended buses retain fixed maintenance without collecting fares");
    }
    {
        RoadNetworkSource winding;
        require(winding.add_node({1,{0,0}})&&winding.add_node({2,{100,0}}),"curved road nodes");
        RoadSourceSegment road;road.id=1;road.from_node=1;road.to_node=2;road.geometry={{50,50}};
        require(winding.add_segment(road),"road with intermediate geometry");
        RegionalTransport line_system;
        const auto first=line_system.add_facility({0,RegionalTransportKind::BusStop,{25,0,25},0,"A"});
        const auto second=line_system.add_facility({0,RegionalTransportKind::BusStop,{75,0,25},0,"B"});
        const auto line_id=line_system.add_line("bend",{first,second},winding);
        require(line_id,"route along intermediate road points");
        line_system.refresh(winding,{},flat);
        require(std::abs(line_system.route(line_id)->length-std::sqrt(2.0)*100.0)<.01,
            "route follows both intermediate segments");
        require(winding.remove_segment(1),"replace road with a Bezier");
        road.geometry.clear();road.curve=RoadCubicBezier{{0,0},{0,100},{100,100},{100,0}};
        require(winding.add_segment(road),"Bezier road");
        require(RegionalTransport::road_access(winding,50,75,2,true),"Bezier road is accessible at its arc");
        RegionalTransport curved;
        const auto a_curve=curved.add_facility({0,RegionalTransportKind::BusStop,{15.625,0,56.25},0,"A"});
        const auto b_curve=curved.add_facility({0,RegionalTransportKind::BusStop,{84.375,0,56.25},0,"B"});
        const auto curved_id=curved.add_line("arc",{a_curve,b_curve},winding);require(curved_id,"Bezier bus line");
        curved.refresh(winding,{},flat);
        const auto& arc=curved.route(curved_id)->legs.front();
        require(std::any_of(arc.path.begin(),arc.path.end(),[](const auto& p){return p.position.z>74.0;}),
            "the bus follows the Bezier rather than cutting across it");
        const auto curved_preview=metroplex::graphics::build_regional_bus_route_preview(
            *curved.route(curved_id),curved.state().facilities,curved.state().lines.front().stops,
            flat,route_color,stop_color);
        require(std::any_of(curved_preview.mesh.vertices.begin(),curved_preview.mesh.vertices.end(),
            [](const auto& v){return v.position[2]>74.F;}),"preview follows the curved road");
    }
    {
        RoadNetworkSource directed;
        require(directed.add_node({1,{0,0}})&&directed.add_node({2,{100,0}})&&
            directed.add_node({3,{100,100}})&&directed.add_node({4,{0,100}}),"one-way loop nodes");
        for(unsigned i=1;i<=4U;++i){RoadSourceSegment road;road.id=i;road.from_node=i;
            road.to_node=i==4U?1U:i+1U;road.directionality=RoadDirectionality::OneWay;
            require(directed.add_segment(road),"one-way loop road");}
        RegionalTransport loop;
        const auto first=loop.add_facility({0,RegionalTransportKind::BusStop,{25,0,2},0,"A"});
        const auto second=loop.add_facility({0,RegionalTransportKind::BusStop,{75,0,2},0,"B"});
        const auto id=loop.add_line("one-way loop",{first,second},directed);require(id,"directed return route");
        loop.refresh(directed,{},flat);const auto* route=loop.route(id);
        require(route && route->legs.size()==2 && std::abs(route->legs[0].length-50)<.01 &&
            std::abs(route->legs[1].length-350)<.01,"return follows legal one-way loop");
        const auto loop_preview=metroplex::graphics::build_regional_bus_route_preview(
            *route,loop.state().facilities,loop.state().lines.front().stops,flat,route_color,stop_color);
        require(std::any_of(loop_preview.mesh.vertices.begin(),loop_preview.mesh.vertices.end(),
            [](const auto& v){return v.position[2]>98.F;}),"preview shows the actual one-way return detour");
    }
    {
        auto local=streets();RegionalTransportFacility stop;stop.kind=RegionalTransportKind::BusStop;
        stop.position={100,0,0};require(RegionalTransport::snap_bus_stop(local,stop),"snap a stop pole to a road");
        const double edge=road_corridor_type(RoadProfile::Local).left_extent;
        require(stop.position.z>edge && std::abs(stop.position.x-100)<1e-8 &&
            std::abs(stop.rotation-std::numbers::pi/2)<1e-8 && stop.bus_curb.style==BusStopStyle::Pole,
            "narrow street gets a compact pole aligned with the boarding direction");
        stop.position={100,0,-5};require(RegionalTransport::snap_bus_stop(local,stop) && stop.position.z< -edge,
            "two-way street honors the clicked sidewalk side");
        require(std::abs(stop.rotation+std::numbers::pi/2)<1e-8,"opposite boarding curb reverses bus direction");
        stop.position={395,0,0};require(!RegionalTransport::snap_bus_stop(local,stop),"stop cannot block the junction mouth");
        require(local.update_segment_directionality(1,RoadDirectionality::OneWay),"one-way shelter road");
        stop.position={100,0,-5};require(RegionalTransport::snap_bus_stop(local,stop) && stop.position.z>edge,
            "one-way shelters use the left side");
    }
    {
        auto local=streets();
        RegionalTransport bus;
        RegionalTransportFacility stop;stop.name="往路";stop.position={80,0,2};
        require(RegionalTransport::snap_bus_stop(local,stop),"first directed stop");
        const auto first=bus.add_facility(stop);
        stop.name="復路";stop.position={260,0,-2};
        require(RegionalTransport::snap_bus_stop(local,stop),"second directed stop");
        const auto second=bus.add_facility(stop);
        const auto directed_line=bus.add_line("Directed stop line",{first,second},local);
        bus.refresh(local,{},flat);
        const auto* route=bus.route(directed_line);
        require(route && route->connected && route->legs[0].length>400 && route->legs[1].length>300,
            "buses approach both stops in the selected boarding direction");
        require(local.remove_segment(1) && local.add_node({4,{160,0}}) &&
            local.add_segment({3,1,4,RoadProfile::Local}) && local.add_segment({4,4,2,RoadProfile::Local}),
            "split and replace the original road segment");
        require(bus.rebind_bus_stops(local,{},{}),"split updates both stop bindings");
        bus.refresh(local,{},flat);
        require(bus.route(directed_line) && bus.route(directed_line)->connected && bus.state().lines.front().stops==std::vector{first,second} &&
            bus.facility(first)->bus_curb.segment==3 && bus.facility(second)->bus_curb.segment==4,
            "road splits preserve directional service and stop IDs");
        const auto& avenue=road_corridor_type(RoadProfile::Arterial);
        const std::array<RoadSegmentCorridorBinding,1> upgraded{{{3,&avenue,true}}};
        const auto original_z=bus.facility(first)->position.z;
        require(bus.rebind_bus_stops(local,upgraded,{}) && bus.facility(first)->position.z>original_z &&
            bus.facility(first)->position.x==80 && bus.state().lines.front().stops.front()==first,
            "road widening refits the stop to the new curb and preserves line references");
    }
    {
        RoadNetworkSource ramps;
        require(ramps.add_node({1,{0,0}})&&ramps.add_node({2,{100,0}}),"ramp nodes");
        RoadSourceSegment ramp;ramp.id=1;ramp.from_node=1;ramp.to_node=2;
        ramp.elevation_mode=RoadElevationMode::Fixed;ramp.linear_vertical_profile=true;
        ramp.fixed_elevation=0;ramp.fixed_elevation_end=16;
        require(ramps.add_segment(ramp),"fixed road ramp");
        RegionalTransport system_on_ramp;
        const auto a_ramp=system_on_ramp.add_facility({0,RegionalTransportKind::BusStop,{10,0,1},0,"A"});
        const auto b_ramp=system_on_ramp.add_facility({0,RegionalTransportKind::BusStop,{90,0,1},0,"B"});
        const auto line_id=system_on_ramp.add_line("ramp",{a_ramp,b_ramp},ramps);
        require(line_id && system_on_ramp.set_line_buses(line_id,1),"ramp line");
        system_on_ramp.refresh(ramps,{},flat);system_on_ramp.advance(13.0);
        const auto buses=system_on_ramp.vehicles(flat);
        require(buses.size()==1 && std::abs(buses[0].position.x-20.0)<.01 &&
            std::abs(buses[0].position.y-16.0*road_vertical_profile_blend(.20))<.02,
            "bus height follows the actual eased road ramp");
        const auto ramp_preview=metroplex::graphics::build_regional_bus_route_preview(
            *system_on_ramp.route(line_id),system_on_ramp.state().facilities,
            system_on_ramp.state().lines.front().stops,flat,route_color,stop_color);
        require(std::any_of(ramp_preview.mesh.vertices.begin(),ramp_preview.mesh.vertices.end(),
            [](const auto& v){return v.position[0]>80.F && v.position[1]>13.F;}),
            "preview follows the elevated road instead of the ground");
    }
    std::cout<<"Regional transport tests passed\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;} }
