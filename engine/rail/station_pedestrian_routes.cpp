#include "engine/rail/station_pedestrian_routes.h"
#include "engine/rail/station_local_access.h"
#include "engine/rail/station_island_concourse.h"
#include "engine/rail/station_static_equipment.h"
#include "engine/rail/station_physical_contracts.h"
#include "engine/transport/road_pedestrian_access.h"
#include <optional>
#include "engine/transport/road_corridor.h"
#include "engine/transport/road_geometry.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <queue>
#include <utility>
#include <unordered_map>

namespace metroplex::rail {
namespace {
using Point = StationPedestrianPoint;
using Kind = StationPedestrianEdgeKind;
using Access = StationPedestrianAccess;
constexpr double body_radius = .26;
constexpr double physical_body_radius = .36;
bool finite(Point p) { return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); }
bool finite(const StationPedestrianTransform& t) { return finite(Point{t.x,t.elevation,t.z}) && std::isfinite(t.heading); }
double distance(Point a, Point b) { return std::hypot(std::hypot(a.x-b.x,a.z-b.z),a.y-b.y); }
void append(StationPedestrianPath& path, Point p, Kind kind = Kind::Walk) {
    if (!path.points.empty()) {
        const double length=distance(path.points.back(),p);
        if (length<1.e-9) return;
        if(kind==Kind::Gate && path.gate_distance_metres<0.)path.gate_distance_metres=path.length_metres+length*.5;
        path.length_metres+=length;path.kinds.push_back(kind);
    }
    path.points.push_back(p);
}
void append(StationPedestrianPath& into,const StationPedestrianPath& other) {
    for(std::size_t i=0;i<other.points.size();++i)
        append(into,other.points[i],i>0?other.kinds[i-1]:Kind::Walk);
}
bool usable(const StationPedestrianEdge& edge,double width) {
    // The stock elevator is a static display with closed upper safety doors.
    // Even an author accidentally enabling its edge must not imply a lift ride.
    return edge.enabled && edge.kind!=Kind::Elevator && edge.width_metres>=width && edge.headroom_metres>=2.1;
}
std::vector<std::uint32_t> reachable(const StationPedestrianRouteDefinition& d,std::uint32_t from,bool allow_gates) {
    std::vector<std::uint32_t> result{from};
    std::vector<bool> seen(d.nodes.size());seen[from]=true;
    for(std::size_t cursor=0;cursor<result.size();++cursor)for(const auto& edge:d.edges) {
        if(!usable(edge,.6) || (!allow_gates && edge.kind==Kind::Gate))continue;
        std::uint32_t next=static_cast<std::uint32_t>(d.nodes.size());
        if(edge.from==result[cursor])next=edge.to;
        else if(edge.bidirectional && edge.to==result[cursor])next=edge.from;
        if(next<d.nodes.size() && !seen[next]){seen[next]=true;result.push_back(next);}
    }
    return result;
}
void hash(std::uint64_t& value,std::uint64_t part){ value^=part;value*=1099511628211ULL; }
void hash_double(std::uint64_t& value,double part){ hash(value,std::bit_cast<std::uint64_t>(part)); }
void hash_point(std::uint64_t& value,Point p){hash_double(value,p.x);hash_double(value,p.y);hash_double(value,p.z);}
bool point_in_obstacle(Point p,const building::ParcelFootprint& box,double padding=body_radius) {
    const double c=std::cos(box.rotation),s=std::sin(box.rotation);
    const double x=p.x-box.center_x,z=p.z-box.center_z;
    return std::abs(x*c+z*s)<box.width*.5+padding &&
        std::abs(-x*s+z*c)<box.depth*.5+padding;
}
bool near_station(const building::ParcelFootprint& box,double x,double z,double radius) {
    const double c=std::abs(std::cos(box.rotation)),s=std::abs(std::sin(box.rotation));
    return std::abs(box.center_x-x)<radius+(c*box.width+s*box.depth)*.5+body_radius &&
        std::abs(box.center_z-z)<radius+(s*box.width+c*box.depth)*.5+body_radius;
}
std::vector<StationPedestrianObstacle> resolve_obstacles(
    std::span<const building::ParcelFootprint> obstacles,const RailNetwork* rails,double x,double z,double radius,
    RailStationId crossing_station=0U) {
    std::vector<StationPedestrianObstacle> result;
    result.reserve(std::min<std::size_t>(256,obstacles.size()+(rails?rails->edges().size():0)));
    for(const auto& box:obstacles)if(near_station(box,x,z,radius))result.push_back({box});
    if(!rails)return result;
    std::unordered_map<RailNodeId,const RailNode*> nodes;nodes.reserve(rails->nodes().size());
    for(const auto& node:rails->nodes())nodes.emplace(node.id,&node);
    for(const auto& edge:rails->edges()) {
        if(!edge.enabled || edge.elevation_mode==RailElevationMode::Underground ||
            (crossing_station && edge.station_internal && edge.station_id==crossing_station))continue;
        const auto a=nodes.find(edge.from),b=nodes.find(edge.to);
        if(a==nodes.end() || b==nodes.end())continue;
        const auto& first=*a->second;const auto& last=*b->second;
        const double dx=last.x-first.x,dz=last.z-first.z;
        const building::ParcelFootprint box{(first.x+last.x)*.5,(first.z+last.z)*.5,std::hypot(dx,dz)+.1,3.1,std::atan2(dz,dx)};
        if(near_station(box,x,z,radius))result.push_back({box,
            std::min(first.elevation,last.elevation)-.3,std::max(first.elevation,last.elevation)+5.3});
    }
    return result;
}
bool safe_path(const StationPedestrianPath& path,std::span<const StationPedestrianObstacle> obstacles,double radius=physical_body_radius) {
    if(path.points.empty())return true;
    double min_x=path.points.front().x,max_x=min_x,min_z=path.points.front().z,max_z=min_z;
    double min_y=path.points.front().y,max_y=min_y;
    for(const auto p:path.points){min_x=std::min(min_x,p.x);max_x=std::max(max_x,p.x);min_z=std::min(min_z,p.z);max_z=std::max(max_z,p.z);min_y=std::min(min_y,p.y);max_y=std::max(max_y,p.y);}
    std::vector<const StationPedestrianObstacle*> nearby;
    for(const auto& obstacle:obstacles) {
        const auto& box=obstacle.footprint;
        const double c=std::abs(std::cos(box.rotation)),s=std::abs(std::sin(box.rotation));
        const double hx=(c*box.width+s*box.depth)*.5+radius,hz=(s*box.width+c*box.depth)*.5+radius;
        if(box.center_x+hx<min_x||box.center_x-hx>max_x||box.center_z+hz<min_z||box.center_z-hz>max_z||
            min_y+.04>=obstacle.maximum_height||max_y+2.1<=obstacle.minimum_height)continue;
        nearby.push_back(&obstacle);
    }
    for(std::size_t i=1;i<path.points.size();++i) {
        const auto a=path.points[i-1],b=path.points[i];
        const unsigned steps=std::max(1U,static_cast<unsigned>(std::ceil(distance(a,b)/.15)));
        for(unsigned j=0;j<=steps;++j) {
            const double t=double(j)/steps;const Point p{std::lerp(a.x,b.x,t),std::lerp(a.y,b.y,t),std::lerp(a.z,b.z,t)};
            for(const auto* obstacle:nearby)if(p.y+.04<obstacle->maximum_height &&
                p.y+2.1>obstacle->minimum_height && point_in_obstacle(p,obstacle->footprint,radius))return false;
        }
    }
    return true;
}
bool dry_ground(const terrain::TerrainHeightfield& terrain,Point p) {
    const auto surface=terrain.sample_authored_surface(p.x,p.z);
    return surface.available?(!surface.water || surface.water_surface<p.y-.01):
        (!terrain::terrain_has_standing_water(terrain.config().fixture) || terrain.config().water_level<p.y-.01);
}
StationPedestrianPath ground_approach_path(Point curb,Point entrance,double width,
    const terrain::TerrainHeightfield& terrain,std::span<const StationPedestrianObstacle> obstacles,bool& unpaved) {
    StationPedestrianPath result;
    unpaved=false;
    const double dx=entrance.x-curb.x,dz=entrance.z-curb.z,run=std::hypot(dx,dz);
    if(!(run>.025) || run>2.+1.e-6 || width<.8)return result;
    const double nx=-dz/run,nz=dx/run;
    const unsigned steps=std::max(1U,static_cast<unsigned>(std::ceil(run/.15)));
    std::vector<Point> ground;ground.reserve(steps+1U);
    const auto supported_floor=[&](Point p) {
        p.y=terrain.sample_render_height(p.x,p.z);
        bool authored=false;
        for(const auto& surface:obstacles)if(surface.walkable_top && point_in_obstacle(p,surface.footprint,0.) &&
            surface.maximum_height>=p.y && surface.maximum_height-p.y<=.22+1.e-6) {
            p.y=surface.maximum_height;authored=true;
        }
        unpaved|=!authored;
        return p;
    };
    for(unsigned i=0;i<=steps;++i) {
        const double t=double(i)/steps;
        Point p{std::lerp(curb.x,entrance.x,t),0.,std::lerp(curb.z,entrance.z,t)};
        p=supported_floor(p);
        if(!finite(p)||!dry_ground(terrain,p))return {};
        // Sample the actual full body corridor, not a zero-width convenient
        // centerline over a ditch, water edge or steep cross-slope.
        for(const double shoulder:{-width*.5,width*.5}) {
            Point q=supported_floor({p.x+nx*shoulder,0.,p.z+nz*shoulder});
            if(!finite(q)||!dry_ground(terrain,q)||std::abs(q.y-p.y)>.04)return {};
        }
        if(!ground.empty() && std::abs(p.y-ground.back().y)>(run/steps)*.08+1.e-5)return {};
        ground.push_back(p);
    }
    if(std::abs(curb.y-ground.front().y)>.22+1.e-6 || std::abs(entrance.y-ground.back().y)>.22+1.e-6)return {};
    append(result,curb);append(result,ground.front(),Kind::CurbStep);
    for(std::size_t i=1;i<ground.size();++i)append(result,ground[i],Kind::GroundApproach);
    append(result,entrance,Kind::CurbStep);
    return safe_path(result,obstacles,width*.5)?result:StationPedestrianPath{};
}
bool ground_avoids_other_roads(const StationPedestrianPath& path,const transport::RoadNetworkSource& roads,
    transport::RoadSegmentId selected,std::span<const transport::RoadSegmentCorridorBinding> bindings,double width) {
    if(path.points.empty())return false;
    const auto first=path.points.front(),last=path.points.back();
    // The source index contains centerlines, not physical corridor extents.
    // Include wide/asymmetric roads whose lanes reach into this small strip.
    double query_margin=32.;
    for(const auto& binding:bindings)if(binding.runtime)
        query_margin=std::max(query_margin,binding.runtime->total_width+width);
    const auto candidates=roads.segments_in_bounds({std::min(first.x,last.x)-query_margin,std::min(first.z,last.z)-query_margin},
        {std::max(first.x,last.x)+query_margin,std::max(first.z,last.z)+query_margin});
    for(const auto id:candidates) {
        if(id==selected)continue;
        const auto* road=roads.find_segment(id);if(!road)continue;
        const auto* a=roads.find_node(road->from_node);const auto* b=roads.find_node(road->to_node);if(!a||!b)return false;
        const auto binding=std::find_if(bindings.begin(),bindings.end(),[&](const auto& item){return item.segment_id==id;});
        const auto* section=binding==bindings.end()?&transport::road_corridor_type(road->profile):binding->runtime;
        if(!section)return false;
        double minimum=-section->total_width*.5,maximum=section->total_width*.5;
        if(!section->bands.empty()) {
            minimum=section->bands.front().minimum_offset;maximum=section->bands.front().maximum_offset;
            for(const auto& band:section->bands){minimum=std::min(minimum,band.minimum_offset);maximum=std::max(maximum,band.maximum_offset);}
        }
        const auto line=transport::segment_centerline(*road,a->position,b->position);
        for(std::size_t i=1;i<line.size();++i) {
            const auto begin=line[i-1],end=line[i];const double dx=end.x-begin.x,dz=end.y-begin.y,l2=dx*dx+dz*dz;
            if(l2<1.e-8)continue;
            for(const auto p:path.points) {
                const double length=std::sqrt(l2);
                const double along=((p.x-begin.x)*dx+(p.z-begin.y)*dz)/length;
                const double lateral=(-(p.x-begin.x)*dz+(p.z-begin.y)*dx)/length;
                if(along>=-width*.5 && along<=length+width*.5 &&
                    lateral>=minimum-width*.5 && lateral<=maximum+width*.5)return false;
            }
        }
    }
    return true;
}
} // namespace

Point station_pedestrian_world_point(Point p,const StationPedestrianTransform& t) noexcept {
    const double c=std::cos(t.heading),s=std::sin(t.heading);
    return {t.x+c*p.x-s*p.z,t.elevation+p.y,t.z+s*p.x+c*p.z};
}

bool validate_station_pedestrian_routes(const StationPedestrianRouteDefinition& d,std::string* error) {
    const auto fail=[&](const char* reason){if(error)*error=reason;return false;};
    if(d.key.empty() || !d.revision || d.nodes.empty() || d.sidewalk_ports.empty() || d.queue_regions.empty())
        return fail("Route definition needs a key, revision, public entrance and platform queue regions");
    if(d.nodes.size()>4096 || d.edges.size()>8192)return fail("Route definition exceeds graph safety limits");
    for(const auto& n:d.nodes)if(!finite(n.position) || !std::isfinite(n.outward_x) || !std::isfinite(n.outward_z) ||
        n.access>Access::Paid || n.kind>StationPedestrianNodeKind::Platform ||
        !std::isfinite(n.maximum_ground_approach_metres) || n.maximum_ground_approach_metres<0. || n.maximum_ground_approach_metres>2. ||
        !std::isfinite(n.ground_approach_width_metres) || n.ground_approach_width_metres<.8)
        return fail("Route node contains non-finite coordinates");
    for(const auto& e:d.edges) {
        if(e.kind>Kind::CurbStep || e.from>=d.nodes.size() || e.to>=d.nodes.size() || e.from==e.to ||
            !std::isfinite(e.width_metres) || !std::isfinite(e.headroom_metres) ||
            e.width_metres<.6 || e.headroom_metres<2.1 || e.via.size()>4096)
            return fail("Route edge has invalid endpoints, width or headroom");
        if(d.nodes[e.from].access!=d.nodes[e.to].access && e.kind!=Kind::Gate)
            return fail("A public/paid boundary may only be crossed through a gate");
        Point previous=d.nodes[e.from].position;
        for(std::size_t i=0;i<=e.via.size();++i) {
            const Point p=i<e.via.size()?e.via[i]:d.nodes[e.to].position;
            if(!finite(p))return fail("Route edge contains non-finite floor coordinates");
            const double rise=std::abs(p.y-previous.y),run=std::hypot(p.x-previous.x,p.z-previous.z);
            if(e.kind!=Kind::Stairs && e.kind!=Kind::Elevator && e.kind!=Kind::CurbStep && rise>std::max(.02,run*.125))
                return fail("Ordinary walking edge has an unsupported height change");
            if(e.kind==Kind::Stairs && rise>.181)return fail("Stair edge needs individual risers no higher than 180 mm");
            if(e.kind==Kind::CurbStep && rise>.221)return fail("Curb edge exceeds the 220 mm supported step");
            previous=p;
        }
    }
    for(const auto& q:d.queue_regions) {
        if(q.platform_node>=d.nodes.size() || d.nodes[q.platform_node].access!=Access::Paid ||
            d.nodes[q.platform_node].kind!=StationPedestrianNodeKind::Platform ||
            d.nodes[q.platform_node].track_index!=static_cast<int>(q.track_index) ||
            !std::isfinite(q.first_along) || !std::isfinite(q.last_along) || q.first_along>=q.last_along ||
            !std::isfinite(q.minimum_lateral) || !std::isfinite(q.maximum_lateral) || q.minimum_lateral>q.maximum_lateral ||
            !std::isfinite(q.floor_height) || !std::isfinite(q.aisle_lateral))return fail("Queue region is not a valid paid platform floor");
        if(q.positive_aisle_via.size()>16)return fail("Too many aisle detour points");
        for(const auto p:q.positive_aisle_via)if(!finite(p)||std::abs(p.y-q.floor_height)>.02)
            return fail("Aisle detour has invalid supporting height");
    }
    for(const auto& e:d.queue_exclusions)if(!std::isfinite(e.first_along)||!std::isfinite(e.last_along)||
        !std::isfinite(e.minimum_lateral)||!std::isfinite(e.maximum_lateral)||
        e.first_along>e.last_along||e.minimum_lateral>e.maximum_lateral)return fail("Queue exclusion is invalid");
    for(const auto port:d.sidewalk_ports) {
        if(port>=d.nodes.size() || d.nodes[port].access!=Access::Unpaid || d.nodes[port].kind!=StationPedestrianNodeKind::Entrance ||
            std::abs(std::hypot(d.nodes[port].outward_x,d.nodes[port].outward_z)-1.)>1.e-5)
            return fail("Sidewalk port must be an unpaid entrance with an outward unit normal");
        const auto public_only=reachable(d,port,false),complete=reachable(d,port,true);
        for(const auto& q:d.queue_regions) {
            if(std::find(public_only.begin(),public_only.end(),q.platform_node)!=public_only.end())return fail("Platform is reachable without a paid gate");
            if(std::find(complete.begin(),complete.end(),q.platform_node)==complete.end())return fail("Platform is disconnected from its entrance");
            const auto reverse=reachable(d,q.platform_node,true);
            if(std::find(reverse.begin(),reverse.end(),port)==reverse.end())return fail("Platform has no exit route");
        }
    }
    if(error)error->clear();
    return true;
}

StationPedestrianRouteDefinition make_surface_central_station_pedestrian_routes(const RailStation& station) {
    StationPedestrianRouteDefinition d;
    if(station.layout!=RailStationLayout::CentralTenCar || station.document_revision.bound() ||
        station.elevation_mode!=RailElevationMode::Surface || station.platforms!=2U)return d;
    d.key="station.surface-central.pedestrian";
    using NodeKind=StationPedestrianNodeKind;
    const auto node=[&](double u,double v,double y,Access access,NodeKind kind=NodeKind::Landing,int track=-1) {
        d.nodes.push_back({{u,y,v},kind,access,track});return static_cast<unsigned>(d.nodes.size()-1);
    };
    const auto edge=[&](unsigned a,unsigned b,Kind kind=Kind::Walk) {
        d.edges.push_back({a,b,kind,1.2,2.1,true,true,{}});return d.edges.size()-1;
    };
    const auto stairs=[&](unsigned a,unsigned b,unsigned steps) {
        auto& e=d.edges[edge(a,b,Kind::Stairs)];const auto start=d.nodes[a].position,end=d.nodes[b].position;
        for(unsigned i=0;i<steps;++i) {
            const double t=double(i)/steps,next=double(i+1)/steps,y=std::lerp(start.y,end.y,next);
            e.via.push_back({std::lerp(start.x,end.x,t),y,std::lerp(start.z,end.z,t)});
            e.via.push_back({std::lerp(start.x,end.x,next),y,std::lerp(start.z,end.z,next)});
        }
    };
    // Both entrances use stairs. Static lifts deliberately have no vertical edge.
    const auto port=node(0,-22.1,.155,Access::Unpaid,NodeKind::Entrance);
    d.sidewalk_ports.push_back(port);d.nodes[port].outward_z=-1;d.nodes[port].maximum_ground_approach_metres=2;
    const auto bottom=node(0,-21.45,.155,Access::Unpaid);
    const auto top=node(0,-12.5,5.74,Access::Unpaid);
    const auto paid=node(0,-10.5,5.74,Access::Paid,NodeKind::Gate);
    const auto bridge=node(-1.45,-10.5,5.74,Access::Paid,NodeKind::Bridge);
    edge(port,bottom);stairs(bottom,top,32);edge(top,paid,Kind::Gate);edge(paid,bridge);
    // Main forecourt -> original hall IC row -> three-flight west stair.
    const auto front=node(.65,35.75,.155,Access::Unpaid,NodeKind::Entrance);
    d.sidewalk_ports.insert(d.sidewalk_ports.begin(),front);
    d.nodes[front].outward_z=1;d.nodes[front].maximum_ground_approach_metres=2;
    const auto apron=node(.65,34.60,.178,Access::Unpaid);
    const auto approach=node(.65,20.7,.178,Access::Unpaid);
    const auto align=node(0,20.7,.178,Access::Unpaid);
    const auto hall_entry=node(0,18.,.17,Access::Unpaid,NodeKind::Gate);
    const auto hall_paid=node(0,15.8,.17,Access::Paid,NodeKind::Gate);
    const auto hall_turn=node(-1.6,15.8,.17,Access::Paid);
    const auto core_door=node(-1.6,15.3,.17,Access::Paid);
    const auto core_entry=node(-4.15,15.3,.17,Access::Paid);
    edge(front,apron,Kind::CurbStep);edge(apron,approach);edge(approach,align);edge(align,hall_entry);
    edge(hall_entry,hall_paid,Kind::Gate);edge(hall_paid,hall_turn);edge(hall_turn,core_door);edge(core_door,core_entry);
    auto previous=core_entry;
    for(unsigned flight=0;flight<3;++flight) {
        const double u=flight==1?-5.95:-4.15;
        const double from=flight==1?18.60:15.90,to=flight==1?15.90:18.60;
        const double base=.17+5.57*flight/3.,high=.17+5.57*(flight+1)/3.;
        const auto lower=node(u,from,base,Access::Paid);
        const auto upper=node(u,to,high,Access::Paid);
        edge(previous,lower);stairs(lower,upper,11);
        const double landing=flight==1?15.3:19.03;
        const auto exit=node(u,landing,high,Access::Paid);edge(upper,exit);
        if(flight<2) {
            const auto cross=node(flight==0?-5.95:-4.15,landing,high,Access::Paid);
            edge(exit,cross);previous=cross;
        } else {
            const auto gallery=node(-1.45,landing,5.74,Access::Paid,NodeKind::Bridge);
            edge(exit,gallery);edge(gallery,bridge,Kind::Bridge);
        }
    }
    const double floor=rail::local_station_access::hall_floor;
    const double half=rail_station_spec(station).platform_length*.5;
    for(unsigned platform=0;platform<2;++platform) {
        const double v=rail_station_platform_offset(station.layout,platform);
        const auto junction=node(-1.45,v,5.74,Access::Paid,NodeKind::Bridge);
        const auto upper=node(-2.20,v,5.74,Access::Paid);
        const auto lower=node(-8.82,v,floor,Access::Paid);
        const auto landing=node(-9.50,v,floor,Access::Paid);
        edge(bridge,junction,Kind::Bridge);edge(junction,upper);stairs(lower,upper,26);edge(lower,landing);
        for(unsigned side=0;side<2;++side) {
            const unsigned track=platform*2+side;const double direction=side==0?-1.:1.;
            const double bypass=v+direction*1.42,aisle=v+direction*.95,queue=v+direction*1.75;
            const auto destination=node(-9.50,bypass,floor,Access::Paid,NodeKind::Platform,static_cast<int>(track));
            edge(landing,destination);
            d.queue_regions.push_back({track,destination,-half+.8,half-.8,queue,queue,floor,aisle,{{3.2,floor,bypass},{3.2,floor,aisle}}});
        }
        // Stair/lift zone is an aisle, never a door queue or transverse path.
        d.queue_exclusions.push_back({-9.2,2.6,v-2.55,v+2.55});
    }
    return d;
}

StationPedestrianRouteDefinition make_surface_local_station_pedestrian_routes(const RailStation& station) {
    StationPedestrianRouteDefinition d;
    if(!rail::local_station_access::enabled(station) || station.platforms!=2U)return d;
    using namespace rail::local_station_access;
    using NodeKind=StationPedestrianNodeKind;
    d.key="station.surface-local.pedestrian";
    d.revision=2U;
    const double side=(station.id&1U)?1.:-1.;
    const auto node=[&](double u,double v,double y,Access access,NodeKind kind=NodeKind::Landing,int track=-1) {
        d.nodes.push_back({{u,y,v},kind,access,track});return static_cast<std::uint32_t>(d.nodes.size()-1U);
    };
    const auto edge=[&](unsigned a,unsigned b,Kind kind=Kind::Walk,bool both=true,double width=1.2) {
        d.edges.push_back({a,b,kind,width,2.1,both,true,{}});return d.edges.size()-1U;
    };
    const auto stair=[&](unsigned a,unsigned b,unsigned steps,double step_run) {
        auto& e=d.edges[edge(a,b,Kind::Stairs)];
        const Point start=d.nodes[a].position,end=d.nodes[b].position;
        for(unsigned i=0;i<steps;++i) {
            const double y=start.y+(end.y-start.y)*(i+1)/steps;
            e.via.push_back({start.x-i*step_run,y,start.z});
            e.via.push_back({start.x-(i+1)*step_run,y,start.z});
        }
    };
    double public_port_along=11.4;
    // The attached shop frontage reaches the existing public port at 11.4;
    // installing it does not move the station's entrance towards the store.
    // Preserve support for authored deep approach legs by centering any such
    // leg on its own .8 m ingress corridor.
    for(const auto& module:station.modules) {
        const auto layout=rail_station_module_layout(station,0.,module);
        for(const auto& part:layout.parts())if(part.role==RailStationModulePartRole::PublicApproach) {
            const double u=part.footprint.center_x-station.x,v=part.footprint.center_z-station.z;
            if(part.footprint.width>=.8 && part.footprint.depth>2. &&
                std::abs(side*10.8-v)<part.footprint.depth*.5 && u-.4>=7.05 && u+.4<=11.85)
                public_port_along=u;
        }
    }
    const auto port=node(public_port_along,side*10.8,.16,Access::Unpaid,NodeKind::Entrance);
    d.nodes[port].outward_z=side;d.nodes[port].maximum_ground_approach_metres=2.;d.sidewalk_ports.push_back(port);
    const auto apron=node(11.4,side*8.35,.16,Access::Unpaid);
    const auto bottom=node(10.35,side*8.35,.16,Access::Unpaid);
    const auto upper=node(7.55,side*8.35,hall_floor,Access::Unpaid);
    const auto entry=node(5.1,side*8.35,hall_floor,Access::Unpaid);
    edge(port,apron);edge(apron,bottom);stair(bottom,upper,8,.35);edge(upper,entry);
    const auto paid=node(-.5,side*8.25,hall_floor,Access::Paid);
    for(unsigned lane=0;lane<2;++lane) {
        const double v=side*(lane==0?8.25:9.55);
        const auto align=node(5.1,v,hall_floor,Access::Unpaid);
        const auto before=node(2.75,v,hall_floor,Access::Unpaid,NodeKind::Gate);
        const auto after=node(1.75,v,hall_floor,Access::Paid,NodeKind::Gate);
        const auto inner=node(-.5,v,hall_floor,Access::Paid);
        if(lane==0){edge(entry,align,Kind::Walk,false);edge(align,before,Kind::Walk,false);edge(before,after,Kind::Gate,false);edge(after,inner,Kind::Walk,false);edge(inner,paid,Kind::Walk,false);}
        else{edge(paid,inner,Kind::Walk,false);edge(inner,after,Kind::Walk,false);edge(after,before,Kind::Gate,false);edge(before,align,Kind::Walk,false);edge(align,entry,Kind::Walk,false);}
    }
    const auto hall_exit=node(-2.5,side*8.25,hall_floor,Access::Paid);
    const auto platform_link=node(-2.5,side*stair_lateral,hall_floor,Access::Paid);
    const auto near_junction=node(-3.8,side*stair_lateral,hall_floor,Access::Paid);
    edge(paid,hall_exit);edge(hall_exit,platform_link);edge(platform_link,near_junction);
    std::array<unsigned,2> bridge_nodes{};
    for(unsigned track=0;track<2;++track) {
        const double v=track==0?-1.:1.;
        const bool near=v==side;
        const auto junction=near?near_junction:node(-3.8,v*stair_lateral,hall_floor,Access::Paid);
        const auto start=node(stair_bottom,v*stair_lateral,hall_floor,Access::Paid);
        const auto middle=node(stair_landing_last,v*stair_lateral,(hall_floor+bridge_floor)*.5,Access::Paid);
        const auto second=node(stair_landing_first,v*stair_lateral,(hall_floor+bridge_floor)*.5,Access::Paid);
        const auto top=node(bridge_last,v*stair_lateral,bridge_floor,Access::Paid);
        const auto bridge=node((bridge_first+bridge_last)*.5,v*stair_lateral,bridge_floor,Access::Paid,NodeKind::Bridge);
        bridge_nodes[track]=bridge;
        edge(junction,start);stair(start,middle,flight_steps,tread);edge(middle,second);stair(second,top,flight_steps,tread);edge(top,bridge);
        const auto platform=node(-3.8,v*4.55,hall_floor,Access::Paid,NodeKind::Platform,static_cast<int>(track));
        edge(junction,platform);
        const double half=rail_station_spec(station).platform_length*.5;
        d.queue_regions.push_back({track,platform,-half+.8,half-.8,v*5.35,v*5.35,hall_floor,v*4.55,{}});
        const auto exclude=[&](double a,double b,double c,double e){d.queue_exclusions.push_back({a,b,std::min(c,e),std::max(c,e)});};
        exclude(roof_well_first-.5,roof_well_last+.5,v*3.75,v*6.65);
        exclude(-1.5,1.5,v*5.0,v*6.65); // Bench and paid exit clear zone.
        const double canopy=std::min(rail_station_spec(station).platform_length-4.,rail_station_spec(station).platform_length*.62);
        for(const auto span:std::array<std::array<double,2>,2>{{{-canopy*.5,roof_well_first},{roof_well_last,canopy*.5}}}) {
            const double a=std::max(-canopy*.5,span[0]),b=std::min(canopy*.5,span[1]);if(b<=a)continue;
            const auto count=std::max(1U,static_cast<unsigned>(std::ceil((b-a)/9.)));
            for(unsigned i=0;i<count;++i){const double u=a+(b-a)*(i+.5)/count;exclude(u-.50,u+.50,v*4.9,v*5.55);}
        }
        // Drain grates occupy the trackside passing strip. Do not queue beside
        // or reach across them even though their lids are load-bearing.
        const double length=rail_station_spec(station).platform_length;
        const auto drains=std::max(1U,static_cast<unsigned>(std::ceil(length/24.)));
        for(unsigned i=0;i<drains;++i) {
            double u=(length-4.)*((i+.5)/drains-.5);
            bool moved=false;
            for(unsigned car=0;car<3&&!moved;++car)for(const double door:commuter_door_offsets_metres) {
                const double stop=(static_cast<double>(car)-1.)*(generic_commuter_car_length_metres+train_coupling_gap_metres)+door;
                if(std::abs(u-stop)<.57){u+=u<stop?-.80:.80;moved=true;break;}
            }
            exclude(u-.45,u+.45,v*4.25,v*5.65);
        }
    }
    edge(bridge_nodes[0],bridge_nodes[1],Kind::Bridge,true,1.30);
    // Equipment and the renderer share complete metre-space envelopes. Extend
    // queue exclusions to the measured walking-gait reach, because a valid
    // standing slot must also have a clear transverse arrival/departure path.
    constexpr double extra_gait_clearance=.525-body_radius;
    for(const auto& item:rail::station_static_equipment::layout(station)) {
        if(!item.queue_clearance)continue;
        const auto box=item.footprint();
        const double c=std::abs(std::cos(box.rotation)),s=std::abs(std::sin(box.rotation));
        const double half_u=(c*box.width+s*box.depth)*.5+extra_gait_clearance;
        const double half_v=(s*box.width+c*box.depth)*.5+extra_gait_clearance;
        d.queue_exclusions.push_back({box.center_x-half_u,box.center_x+half_u,
            box.center_z-half_v,box.center_z+half_v});
    }
    return d;
}

static StationPedestrianRouteDefinition make_island_concourse_routes(const RailStation& station) {
    using namespace island_concourse;
    using NodeKind = StationPedestrianNodeKind;
    StationPedestrianRouteDefinition routes;
    routes.key = "station.surface-island.concourse.pedestrian";
    const auto node = [&](double along, double lateral, double height, Access access,
                          NodeKind kind = NodeKind::Landing, int track = -1) {
        routes.nodes.push_back({{along, height, lateral}, kind, access, track});
        return static_cast<unsigned>(routes.nodes.size() - 1U);
    };
    const auto edge = [&](unsigned from, unsigned to, Kind kind = Kind::Walk) {
        routes.edges.push_back({from, to, kind, 1.2, 2.2, true, true, {}});
    };
    const auto stairs = [&](unsigned bottom, unsigned top, unsigned steps,
                            double landing_length = 0.0, unsigned landing_after = 0U) {
        edge(bottom, top, Kind::Stairs);
        auto& treads = routes.edges.back().via;
        const auto a = routes.nodes[bottom].position, b = routes.nodes[top].position;
        for (unsigned step = 0; step < steps; ++step) {
            const double last = static_cast<double>(step + 1U) / steps;
            const double height = std::lerp(a.y, b.y, last);
            treads.push_back({stair_along(a.x,b.x,steps,step,landing_length,landing_after,true),height,a.z});
            treads.push_back({stair_along(a.x,b.x,steps,step+1U,landing_length,landing_after),height,a.z});
            if (landing_length > 0.0 && step+1U == landing_after)
                treads.push_back({stair_along(a.x,b.x,steps,step+1U,landing_length,landing_after,true),height,a.z});
        }
    };
    const auto unpaid = node(public_aisle, 0.0, bridge_floor, Access::Unpaid, NodeKind::Bridge);
    for (const double side : {1.0, -1.0}) {
        const auto port = node(public_stair_bottom - 1.15, side * entrance_lateral,
            ground_floor, Access::Unpaid, NodeKind::Entrance);
        routes.nodes[port].outward_z = side;
        routes.nodes[port].maximum_ground_approach_metres = 2.0;
        routes.sidewalk_ports.push_back(port);
        const auto turn = node(public_stair_bottom - 1.15, side * public_stair_lateral, ground_floor, Access::Unpaid);
        const auto bottom = node(public_stair_bottom, side * public_stair_lateral, ground_floor, Access::Unpaid);
        const auto top = node(public_stair_top, side * public_stair_lateral, bridge_floor, Access::Unpaid);
        const auto landing = node(public_aisle, side * public_stair_lateral, bridge_floor, Access::Unpaid);
        edge(port, turn);
        edge(turn, bottom);
        stairs(bottom, top, public_stair_steps, public_stair_landing_length, public_stair_landing_after);
        edge(top, landing);
        edge(landing, unpaid, Kind::Bridge);
    }
    const auto gate_in = node(gate_unpaid, 0., bridge_floor, Access::Unpaid, NodeKind::Gate);
    const auto gate_out = node(gate_paid, 0., bridge_floor, Access::Paid, NodeKind::Gate);
    const auto lift_bypass_start = node(2.8, 1.65, bridge_floor, Access::Paid);
    const auto lift_bypass_end = node(7.2, 1.65, bridge_floor, Access::Paid);
    const auto stair_top = node(platform_stair_top, 0., bridge_floor, Access::Paid);
    const auto stair_bottom = node(platform_stair_bottom, 0., rail_station_boarding_height, Access::Paid);
    edge(unpaid, gate_in);
    edge(gate_in, gate_out, Kind::Gate);
    edge(gate_out, lift_bypass_start);
    edge(lift_bypass_start, lift_bypass_end);
    edge(lift_bypass_end, stair_top);
    stairs(stair_bottom, stair_top, platform_stair_steps);
    const double queue_limit = rail_station_spec(station).platform_length * .5 - .8;
    for (unsigned track = 0; track < 2; ++track) {
        const double lateral = track == 0 ? -platform_aisle_lateral : platform_aisle_lateral;
        const auto platform = node(platform_stair_bottom, lateral, rail_station_boarding_height,
            Access::Paid, NodeKind::Platform, static_cast<int>(track));
        edge(stair_bottom, platform);
        routes.queue_regions.push_back({track, platform, -queue_limit, queue_limit,
            lateral, lateral, rail_station_boarding_height, lateral, {}});
    }
    return routes;
}

// The three-car station retains its original compact level approach.
StationPedestrianRouteDefinition make_surface_island_station_pedestrian_routes(const RailStation& station) {
    StationPedestrianRouteDefinition d;
    if(station.layout!=RailStationLayout::IslandTwoTrack || station.platforms!=1U ||
        station.document_revision.bound() || station.elevation_mode!=RailElevationMode::Surface)return d;
    if (island_concourse::enabled(station)) return make_island_concourse_routes(station);
    d.key="station.surface-island.pedestrian";
    const double side=(station.id&1U)?1.:-1.;
    const double floor=rail_station_boarding_surface_height(station.layout);
    const double platform_end = rail_station_spec(station).platform_length * .5;
    using NodeKind=StationPedestrianNodeKind;
    const auto node=[&](double u,double v,double y,Access access,NodeKind kind=NodeKind::Landing,int track=-1) {
        d.nodes.push_back({{u,y,v},kind,access,track});return static_cast<unsigned>(d.nodes.size()-1U);
    };
    const auto edge=[&](unsigned a,unsigned b,Kind kind=Kind::Walk) {
        d.edges.push_back({a,b,kind,1.2,2.1,true,true,{}});return d.edges.size()-1U;
    };
    const auto port=node(5.3,side*10.8,.16,Access::Unpaid,NodeKind::Entrance);
    d.nodes[port].outward_z=side;d.nodes[port].maximum_ground_approach_metres=2.;
    d.sidewalk_ports.push_back(port);
    const auto gate_in=node(5.3,side*9.8,.16,Access::Unpaid,NodeKind::Gate);
    const auto gate_out=node(5.3,side*8.,.16,Access::Paid,NodeKind::Gate);
    const auto outside=node(5.3,side*6.4,.16,Access::Paid);
    const auto crossing_start=node(platform_end+.75,side*6.4,.16,Access::Paid);
    const auto crossing_end=node(platform_end+.75,0.,.16,Access::Paid);
    const auto top=node(platform_end-.1,0.,floor,Access::Paid);
    edge(port,gate_in);edge(gate_in,gate_out,Kind::Gate);edge(gate_out,outside);
    edge(outside,crossing_start);edge(crossing_start,crossing_end);
    auto& stair=d.edges[edge(crossing_end,top,Kind::Stairs)];
    constexpr unsigned steps=7;
    for(unsigned i=0;i<steps;++i) {
        const double y=std::lerp(.16,floor,double(i+1)/steps);
        stair.via.push_back({std::lerp(platform_end+.75,platform_end-.1,double(i)/steps),y,0.});
        stair.via.push_back({std::lerp(platform_end+.75,platform_end-.1,double(i+1)/steps),y,0.});
    }
    for(unsigned track=0;track<2;++track) {
        const double v=track==0?-1.65:1.65;
        const auto platform=node(platform_end-.1,v,floor,Access::Paid,NodeKind::Platform,static_cast<int>(track));
        edge(top,platform);
        d.queue_regions.push_back({track,platform,-platform_end+.8,platform_end-.8,v,v,floor,v,{}});
    }
    return d;
}

StationPedestrianPath resolve_station_pedestrian_path(const StationPedestrianRouteDefinition& d,
    const StationPedestrianTransform& t,std::uint32_t from,std::uint32_t to,double minimum_width) {
    StationPedestrianPath result;
    if(!validate_station_pedestrian_routes(d) || from>=d.nodes.size() || to>=d.nodes.size() ||
        !std::isfinite(minimum_width) || minimum_width<.6 ||
        !std::isfinite(t.x)||!std::isfinite(t.z)||!std::isfinite(t.elevation)||!std::isfinite(t.heading))return result;
    const auto count=d.nodes.size();
    std::vector<double> costs(count,std::numeric_limits<double>::infinity());
    std::vector<std::size_t> previous(count,d.edges.size());std::vector<unsigned> parent(count,from);
    using Entry=std::pair<double,unsigned>;std::priority_queue<Entry,std::vector<Entry>,std::greater<Entry>> pending;
    costs[from]=0.;pending.push({0.,from});
    while(!pending.empty()) {
        const auto [cost,n]=pending.top();pending.pop();if(cost!=costs[n])continue;if(n==to)break;
        for(std::size_t i=0;i<d.edges.size();++i) {
            const auto& e=d.edges[i];if(!usable(e,minimum_width))continue;
            unsigned next=static_cast<unsigned>(count);
            if(e.from==n)next=e.to;else if(e.bidirectional&&e.to==n)next=e.from;if(next>=count)continue;
            double length=0.;Point p=d.nodes[e.from].position;for(auto v:e.via){length+=distance(p,v);p=v;}length+=distance(p,d.nodes[e.to].position);
            const double candidate=cost+length;
            if(candidate<costs[next]){costs[next]=candidate;previous[next]=i;parent[next]=n;pending.push({candidate,next});}
        }
    }
    if(!std::isfinite(costs[to]))return result;
    std::vector<unsigned> nodes;for(auto n=to;n!=from;n=parent[n])nodes.push_back(n);std::reverse(nodes.begin(),nodes.end());
    append(result,station_pedestrian_world_point(d.nodes[from].position,t));
    for(const auto n:nodes) {
        const auto& e=d.edges[previous[n]];
        if(e.to==n)for(const auto p:e.via)append(result,station_pedestrian_world_point(p,t),e.kind);
        else for(auto i=e.via.rbegin();i!=e.via.rend();++i)append(result,station_pedestrian_world_point(*i,t),e.kind);
        append(result,station_pedestrian_world_point(d.nodes[n].position,t),e.kind);
    }
    return result;
}

static void append_road_obstacles(std::vector<StationPedestrianObstacle>& target,
    const transport::RoadPedestrianObstacles& source) {
    for(const auto& prop:source.obstacles)target.push_back({
        {prop.center_x,prop.center_z,prop.width,prop.depth,prop.rotation},
        prop.minimum[1],prop.maximum[1]});
}

static StationSidewalkConnection discover_sidewalk(const transport::RoadPedestrianAccessQuery& physical,const StationPedestrianRouteDefinition& d,
    const StationPedestrianTransform& transform,const transport::RoadNetworkSource& roads,
    const terrain::TerrainHeightfield* terrain,std::span<const transport::RoadSegmentCorridorBinding> bindings,
    std::span<const StationPedestrianObstacle> obstacles,std::span<const transport::RoadDrivewayAccess> driveways,
    bool public_port_only = false, double clearance_radius = physical_body_radius) {
    StationSidewalkConnection result;
    if(!physical.valid() || (!public_port_only && !validate_station_pedestrian_routes(d)) || !finite(transform)){result.status=StationSidewalkStatus::InvalidDefinition;return result;}
    bool touching=false;
    unsigned physical_queries=0U;
    constexpr unsigned maximum_physical_queries=8U;
    double best=std::numeric_limits<double>::infinity();
    for(const auto port:d.sidewalk_ports) {
        const auto entrance=station_pedestrian_world_point(d.nodes[port].position,transform);
        const double c=std::cos(transform.heading),s=std::sin(transform.heading);
        const double outward_x=c*d.nodes[port].outward_x-s*d.nodes[port].outward_z;
        const double outward_z=s*d.nodes[port].outward_x+c*d.nodes[port].outward_z;
        // Query actual adjacent corridors, not a nearest-road centreline snap.
        const auto nearby=roads.segments_in_bounds({entrance.x-32.,entrance.z-32.},{entrance.x+32.,entrance.z+32.});
        for(const auto id:nearby) {
            const auto* road=roads.find_segment(id);if(!road || road->grade!=transport::RoadGrade::AtGrade)continue;
            const auto* from=roads.find_node(road->from_node);const auto* to=roads.find_node(road->to_node);if(!from||!to)continue;
            const auto binding=std::find_if(bindings.begin(),bindings.end(),[&](const auto& b){return b.segment_id==id;});
            const auto* corridor=binding==bindings.end()?&transport::road_corridor_type(road->profile):binding->runtime;
            if(!corridor || corridor->domain!=corridor::CorridorDomain::Road)continue;
            const auto line=transport::segment_centerline(*road,from->position,to->position);
            const double total=transport::polyline_length(line);if(!(total>3.))continue;
            double consumed=0.;
            std::optional<transport::RoadPedestrianObstacles> physical_props;
            std::vector<StationPedestrianObstacle> physical_obstacles;
            for(std::size_t i=1;i<line.size();++i) {
                const auto a=line[i-1],b=line[i];const double length=std::hypot(b.x-a.x,b.y-a.y);
                if(length<1.e-6)continue;
                const double tx=(b.x-a.x)/length,tz=(b.y-a.y)/length;
                const double along=(entrance.x-a.x)*tx+(entrance.z-a.y)*tz;
                const double lateral=-(entrance.x-a.x)*tz+(entrance.z-a.y)*tx;
                const double station=consumed+along;
                // Junction mouths have their own crosswalk/turning graph. Do
                // not invent a diagonal shortcut through one here.
                const double margin=std::max(1.,corridor->total_width*.5);
                if(along<.1 || along>length-.1 || station<margin || station>total-margin){consumed+=length;continue;}
                const auto floor_at=[&](double at,double offset) {
                    const double x=a.x+tx*at,z=a.y+tz*at;
                    double y=transform.elevation;
                    if(road->elevation_mode==transport::RoadElevationMode::FollowTerrain) {
                        if(terrain)y=terrain->sample_render_height(x-tz*offset,z+tx*offset);
                        else y=std::numeric_limits<double>::quiet_NaN();
                    } else {
                        const double fraction=std::clamp((consumed+at)/total,0.,1.);
                        const double blend=road->linear_vertical_profile?fraction:transport::road_vertical_profile_blend(fraction);
                        y=std::lerp(road->fixed_elevation,road->fixed_elevation_end,blend);
                    }
                    return Point{x-tz*offset,y+physical.surface_offset+
                        physical.sidewalk_height(corridor->total_width),z+tx*offset};
                };
                for(const auto& band:corridor->bands) {
                    if(band.type!=corridor::CorridorElementType::Sidewalk ||
                        !(band.allowed_modes&corridor::mode_mask(corridor::CorridorMode::Pedestrian)) ||
                        band.maximum_offset-band.minimum_offset<.60)continue;
                    const double nearest_edge=std::clamp(lateral,band.minimum_offset,band.maximum_offset);
                    const double ground_gap=std::abs(lateral-nearest_edge);
                    const bool use_ground=ground_gap>.025;
                    const auto& port_definition=d.nodes[port];
                    if(use_ground && ground_gap>port_definition.maximum_ground_approach_metres+1.e-6)continue;
                    const double offset=(band.minimum_offset+band.maximum_offset)*.5;
                    const auto anchor=floor_at(along,offset);
                    const double dx=anchor.x-entrance.x,dz=anchor.z-entrance.z,run=std::hypot(dx,dz);
                    if(run>.02 && dx*outward_x+dz*outward_z<run*(use_ground?.95:.5))continue;
                    touching=true;
                    if(!finite(anchor))continue;
                    StationPedestrianPath ground_path;
                    bool unpaved=false;
                    if(use_ground) {
                        if(!terrain || !band.supports_building_access)continue;
                        double outer_first=band.minimum_offset,outer_last=band.maximum_offset;
                        for(const auto& other:corridor->bands){outer_first=std::min(outer_first,other.minimum_offset);outer_last=std::max(outer_last,other.maximum_offset);}
                        // An internal sidewalk/median is not a public terrain
                        // portal. Never cross intervening lanes on bare ground.
                        if(std::abs(nearest_edge-outer_first)>.01 && std::abs(nearest_edge-outer_last)>.01)continue;
                        ground_path=ground_approach_path(floor_at(along,nearest_edge),entrance,
                            port_definition.ground_approach_width_metres,*terrain,obstacles,unpaved);
                        if(!ground_path.valid() || !ground_avoids_other_roads(ground_path,roads,id,bindings,port_definition.ground_approach_width_metres))continue;
                    } else if(std::abs(anchor.y-entrance.y)>.18)continue;
                    if(!physical_props) {
                        if(physical_queries>=maximum_physical_queries)continue;
                        ++physical_queries;
                        physical_props=physical.obstacles(roads,*road,terrain,bindings,driveways);
                        physical_obstacles.assign(obstacles.begin(),obstacles.end());
                        if(physical_props->complete)append_road_obstacles(physical_obstacles,*physical_props);
                    }
                    // Unknown/budget-limited furniture is not an empty street.
                    // Native cutbacks also exclude unsupported junction mouths.
                    if(!physical_props->complete || station<physical_props->minimum_station_metres+.4 ||
                        station>physical_props->maximum_station_metres-.4)continue;
                    // Either direction is legal on the same physical sidewalk;
                    // prefer a longer observable approach without crossing a
                    // module or junction. A short valid sidewalk is still real.
                    for(const double ingress_length:{6.,3.,1.5})for(const double direction:{-1.,1.}) {
                        const double start=along+direction*ingress_length;
                        if(start<.1 || start>length-.1 || consumed+start<margin || consumed+start>total-margin ||
                            consumed+start<physical_props->minimum_station_metres+.4 || consumed+start>physical_props->maximum_station_metres-.4)continue;
                        const bool crosses_driveway=std::any_of(physical_props->driveway_ramps.begin(),physical_props->driveway_ramps.end(),[&](const auto& ramp) {
                            return ramp.side*offset>0. && std::max(consumed+start,station)+physical_body_radius>ramp.first_station_metres &&
                                std::min(consumed+start,station)-physical_body_radius<ramp.last_station_metres;
                        });
                        // Lowered driveway/ramp floors are not part of this
                        // narrow walk contract. Pick another original candidate
                        // or fail closed; never float across at normal curb Y.
                        if(crosses_driveway)continue;
                        StationPedestrianPath path;
                        bool floor_valid=true;
                        const auto steps=static_cast<unsigned>(std::ceil(ingress_length/.4));
                        Point last{};
                        for(unsigned j=0;j<=steps;++j) {
                            const double at=std::lerp(start,along,double(j)/steps);const auto p=floor_at(at,offset);
                            if(!finite(p)){floor_valid=false;break;}
                            if(j && std::abs(p.y-last.y)>std::hypot(p.x-last.x,p.z-last.z)*.125+.01){floor_valid=false;break;}
                            if(terrain) {
                                const auto surface=terrain->sample_authored_surface(p.x,p.z);
                                if((surface.available && surface.water && surface.water_surface>p.y-.05) ||
                                    (!surface.available && terrain::terrain_has_standing_water(terrain->config().fixture) &&
                                        terrain->config().water_level>p.y-.05)){floor_valid=false;break;}
                            }
                            append(path,p);last=p;
                        }
                        if(!floor_valid)continue;
                        if(use_ground)append(path,ground_path);else append(path,entrance);
                        if(!safe_path(path,physical_obstacles,std::max(clearance_radius,use_ground?port_definition.ground_approach_width_metres*.5:physical_body_radius)))continue;
                        const double score=run+(6.-ingress_length)*.1;
                        if(score>=best)continue;
                        best=score;result={StationSidewalkStatus::Connected,id,port,std::move(path),use_ground,use_ground?ground_gap:0.,use_ground&&unpaved};
                    }
                }
                consumed+=length;
            }
        }
    }
    if(!result.connected())result.status=touching?StationSidewalkStatus::Blocked:StationSidewalkStatus::NoTouchingSidewalk;
    return result;
}

StationSidewalkConnection discover_station_sidewalk_connection(const transport::RoadPedestrianAccessQuery& physical,const StationPedestrianRouteDefinition& d,
    const StationPedestrianTransform& transform,const transport::RoadNetworkSource& roads,
    const terrain::TerrainHeightfield* terrain,std::span<const transport::RoadSegmentCorridorBinding> bindings,
    std::span<const building::ParcelFootprint> obstacles,const RailNetwork* rails,
    std::span<const transport::RoadDrivewayAccess> driveways) {
    double radius=32.;
    for(const auto port:d.sidewalk_ports)if(port<d.nodes.size())
        radius=std::max(radius,std::hypot(d.nodes[port].position.x,d.nodes[port].position.z)+32.);
    const auto resolved=resolve_obstacles(obstacles,rails,transform.x,transform.z,radius);
    return discover_sidewalk(physical,d,transform,roads,terrain,bindings,resolved,driveways);
}

StationSidewalkConnection discover_public_sidewalk_connection(const transport::RoadPedestrianAccessQuery& physical,const StationPedestrianNode& port,
    const StationPedestrianTransform& transform,const transport::RoadNetworkSource& roads,
    const terrain::TerrainHeightfield* terrain,std::span<const transport::RoadSegmentCorridorBinding> bindings,
    std::span<const building::ParcelFootprint> obstacles,const RailNetwork* rails,
    std::span<const transport::RoadDrivewayAccess> driveways,double pedestrian_clearance_radius) {
    if(!std::isfinite(pedestrian_clearance_radius) || pedestrian_clearance_radius<physical_body_radius || pedestrian_clearance_radius>1. || !finite(port.position) || !finite(transform) ||
        !std::isfinite(port.outward_x) || !std::isfinite(port.outward_z) ||
        std::abs(std::hypot(port.outward_x,port.outward_z)-1.)>.001 ||
        !std::isfinite(port.maximum_ground_approach_metres) ||
        port.maximum_ground_approach_metres<0. || port.maximum_ground_approach_metres>2. ||
        !std::isfinite(port.ground_approach_width_metres) || port.ground_approach_width_metres<.8)
    {
        StationSidewalkConnection invalid;
        invalid.status=StationSidewalkStatus::InvalidDefinition;
        return invalid;
    }
    StationPedestrianRouteDefinition definition;
    definition.nodes.push_back(port);definition.sidewalk_ports.push_back(0);
    const auto resolved=resolve_obstacles(obstacles,rails,transform.x,transform.z,std::max(40.,std::hypot(port.position.x,port.position.z)+32.));
    return discover_sidewalk(physical,definition,transform,roads,terrain,bindings,resolved,driveways,true,pedestrian_clearance_radius);
}

StationPedestrianRoutes make_station_pedestrian_routes(const transport::RoadPedestrianAccessQuery& physical,const RailStation& station,double heading,
    double elevation,const transport::RoadNetworkSource* roads,const terrain::TerrainHeightfield* terrain,
    std::span<const transport::RoadSegmentCorridorBinding> bindings,
    std::span<const building::ParcelFootprint> obstacles,const RailNetwork* rails,
    std::span<const transport::RoadDrivewayAccess> driveways) {
    StationPedestrianRoutes result;
    if (!physical.valid()) {
        result.sidewalk.status = StationSidewalkStatus::InvalidDefinition;
        return result;
    }
    result.definition=station.layout==RailStationLayout::CentralTenCar?
        make_surface_central_station_pedestrian_routes(station):
        station.layout==RailStationLayout::IslandTwoTrack?make_surface_island_station_pedestrian_routes(station):
        make_surface_local_station_pedestrian_routes(station);
    result.transform={station.x,station.z,elevation,heading};
    if(result.definition.nodes.empty()){result.sidewalk.status=StationSidewalkStatus::UnsupportedStation;return result;}
    const auto spec=rail_station_spec(station);
    const double query_radius=std::hypot(spec.platform_length*.5+3.,32.);
    auto& blocked=result.obstacles;
    blocked=resolve_obstacles(obstacles,rails,station.x,station.z,query_radius,
        station.layout==RailStationLayout::IslandTwoTrack?station.id:0U);
    // Shared static equipment remains physical at every render LOD. Keep exact
    // rotation and height so suspended signs do not become floor-to-sky walls.
    for(const auto& item:rail::station_static_equipment::layout(station)) {
        const auto local=item.footprint();
        const auto center=station_pedestrian_world_point({local.center_x,0.,local.center_z},result.transform);
        blocked.push_back({{center.x,center.z,local.width,local.depth,heading+local.rotation},
            elevation+item.bottom,elevation+item.top});
    }
    // Even in anarchy construction, a road does not make a building, raised
    // platform, stationary lift shaft, fence or another station traversable.
    for(unsigned platform=0;platform<station.platforms && station.layout!=RailStationLayout::IslandTwoTrack;++platform) {
        const auto center=station_pedestrian_world_point({0.,0.,rail_station_platform_offset(station.layout,platform)},result.transform);
        blocked.push_back({{center.x,center.z,spec.platform_length,2.*rail_station_platform_half_width(station.layout),heading},elevation-.1,elevation+rail::local_station_access::hall_floor});
    }
    for(const auto& module:station.modules) {
        const auto layout=rail_station_module_layout(station,heading,module);
        for(const auto& part:layout.parts()) {
            if(part.role==RailStationModulePartRole::ShopShell || part.role==RailStationModulePartRole::EntranceLift ||
                part.role==RailStationModulePartRole::PlatformLift)
                blocked.push_back({part.footprint,elevation-.1,elevation+part.top_height_metres+2.5});
            else if(part.role==RailStationModulePartRole::PublicApproach)
                // Existing module paving is real raised geometry. A terrain
                // shortcut may not walk beneath it; paths already at its
                // floor remain valid. New module portals must be authored.
                blocked.push_back({part.footprint,elevation+.04,elevation+part.base_height_metres,true});
        }
    }
    if(rails)for(const auto& other:rails->stations())if(other.id!=station.id) {
        const auto layout=rail_station_site_layout(other,rails->station_heading_radians(other.id));
        for(const auto& box:layout.protected_footprints())if(near_station(box,station.x,station.z,query_radius))blocked.push_back({box});
    }
    if(roads)result.sidewalk=discover_sidewalk(physical,result.definition,result.transform,*roads,terrain,bindings,blocked,driveways);
    if(terrain && station.layout==RailStationLayout::CentralTenCar && result.sidewalk.connected()) {
        // Civic paving uses its highest nine terrain probes. If it was raised
        // above the authored landing, do not animate a flat route through the
        // raised slab. Grading/approach rebuilding is a separate operation.
        const auto site=rail_station_site_layout(station,heading);
        const auto& paving=result.definition.nodes[result.sidewalk.entrance_node].position.z>0?
            site.street_plaza:site.opposite_landing;
        double ground=elevation;
        for(double u:{-paving.width*.5,0.,paving.width*.5})for(double v:{-paving.depth*.5,0.,paving.depth*.5})
            ground=std::max(ground,static_cast<double>(terrain->sample_render_height(
                paving.center_x+std::cos(heading)*u-std::sin(heading)*v,
                paving.center_z+std::sin(heading)*u+std::cos(heading)*v)));
        if(ground-elevation>.02)result.sidewalk.status=StationSidewalkStatus::Blocked;
    }
    if(roads && result.sidewalk.connected())if(const auto* source=roads->find_segment(result.sidewalk.segment_id)) {
        const auto props=physical.obstacles(*roads,*source,terrain,bindings,driveways);
        if(props.complete)append_road_obstacles(blocked,props);else result.sidewalk.status=StationSidewalkStatus::Blocked;
    }
    // Check both directed paid routes, including the OUT gate, against current
    // physical world state. A construction override never authorizes clipping.
    if(result.sidewalk.connected())for(const auto& q:result.definition.queue_regions) {
        const auto inbound=resolve_station_pedestrian_path(result.definition,result.transform,result.sidewalk.entrance_node,q.platform_node);
        const auto outbound=resolve_station_pedestrian_path(result.definition,result.transform,q.platform_node,result.sidewalk.entrance_node);
        if(!safe_path(inbound,blocked)||!safe_path(outbound,blocked)) {
            result.sidewalk.status=StationSidewalkStatus::Blocked;break;
        }
    }
    std::uint64_t signature=1469598103934665603ULL;
    hash(signature,station.id);hash(signature,result.definition.revision);
    for(const unsigned char ch:result.definition.key)hash(signature,ch);
    hash_double(signature,heading);hash_double(signature,elevation);hash_double(signature,station.x);hash_double(signature,station.z);
    hash_double(signature,spec.platform_length);
    // The runtime's world key triggers a re-resolve on any road edit. This
    // local semantic signature preserves people when an unrelated distant
    // road/binding edit leaves their actual access unchanged.
    if(result.sidewalk.segment_id) {
        const auto binding=std::find_if(bindings.begin(),bindings.end(),[&](const auto& b){return b.segment_id==result.sidewalk.segment_id;});
        if(binding!=bindings.end() && binding->runtime)hash(signature,binding->runtime->content_hash);
        else if(roads)if(const auto* source=roads->find_segment(result.sidewalk.segment_id))
            hash(signature,transport::road_corridor_type(source->profile).content_hash);
    }
    for(const auto& module:station.modules){hash(signature,module.id);hash(signature,static_cast<std::uint64_t>(module.kind));hash(signature,module.slot_id);hash(signature,module.definition_revision);}
    for(const auto& obstacle:blocked){const auto& box=obstacle.footprint;hash_double(signature,box.center_x);hash_double(signature,box.center_z);hash_double(signature,box.width);hash_double(signature,box.depth);hash_double(signature,box.rotation);hash_double(signature,obstacle.minimum_height);hash_double(signature,obstacle.maximum_height);hash(signature,obstacle.walkable_top);}
    for(const auto& node:result.definition.nodes) {
        hash_point(signature,node.position);hash(signature,static_cast<unsigned>(node.access));
        hash(signature,static_cast<unsigned>(node.kind));hash(signature,static_cast<std::uint64_t>(node.track_index));
        hash_double(signature,node.outward_x);hash_double(signature,node.outward_z);
        hash_double(signature,node.maximum_ground_approach_metres);hash_double(signature,node.ground_approach_width_metres);
    }
    for(const auto& edge:result.definition.edges) {
        hash(signature,edge.from);hash(signature,edge.to);hash(signature,static_cast<unsigned>(edge.kind));
        hash_double(signature,edge.width_metres);hash_double(signature,edge.headroom_metres);
        hash(signature,edge.bidirectional);hash(signature,edge.enabled);
        for(const auto p:edge.via)hash_point(signature,p);
    }
    for(const auto& q:result.definition.queue_regions) {
        hash(signature,q.track_index);hash(signature,q.platform_node);hash_double(signature,q.first_along);
        hash_double(signature,q.last_along);hash_double(signature,q.minimum_lateral);hash_double(signature,q.maximum_lateral);
        hash_double(signature,q.floor_height);hash_double(signature,q.aisle_lateral);
        hash(signature,q.positive_aisle_via.size());for(const auto p:q.positive_aisle_via)hash_point(signature,p);
    }
    for(const auto& e:result.definition.queue_exclusions) {
        hash_double(signature,e.first_along);hash_double(signature,e.last_along);
        hash_double(signature,e.minimum_lateral);hash_double(signature,e.maximum_lateral);
    }
    hash(signature,static_cast<unsigned>(result.sidewalk.status));hash(signature,result.sidewalk.segment_id);
    hash(signature,result.sidewalk.ground_approach);hash_double(signature,result.sidewalk.ground_approach_metres);hash(signature,result.sidewalk.unpaved_approach);
    for(const auto p:result.sidewalk.path.points)hash_point(signature,p);
    result.signature=signature;
    return result;
}

bool station_pedestrian_queue_point(const StationPedestrianRouteDefinition& d,unsigned track,
    double door,unsigned slot,Point& point) {
    if(!std::isfinite(door) || slot>=3U)return false;
    const auto region=std::find_if(d.queue_regions.begin(),d.queue_regions.end(),[&](const auto& q){return q.track_index==track;});
    if(region==d.queue_regions.end())return false;
    // Queue parallel to the platform, beside the doorway. Three bodies fit in
    // 1.95 m of length; no deep zigzag can spill over a 2.90 m platform edge.
    const Point candidate{door+.85+slot*.65,region->floor_height,(region->minimum_lateral+region->maximum_lateral)*.5};
    if(!finite(candidate) || door<region->first_along+body_radius || door>region->last_along-body_radius ||
        candidate.x<region->first_along+body_radius || candidate.x>region->last_along-body_radius)return false;
    const auto blocked=[&](double along,double lateral) {
        for(const auto& e:d.queue_exclusions)if(along+body_radius>e.first_along && along-body_radius<e.last_along &&
            lateral+body_radius>e.minimum_lateral && lateral-body_radius<e.maximum_lateral)return true;
        return false;
    };
    if(blocked(candidate.x,candidate.z))return false;
    // Reserve the complete transverse queue-to-aisle connector, not just its
    // endpoint. A column between two valid-looking points is still an obstacle.
    const double first=std::min(region->aisle_lateral,candidate.z),last=std::max(region->aisle_lateral,candidate.z);
    for(double lateral=first;lateral<=last+.01;lateral+=.1)if(blocked(candidate.x,lateral))return false;
    // Door zones underneath/alongside the stairwell remain walking aisles.
    for(const auto& e:d.queue_exclusions)if(door+body_radius>e.first_along && door-body_radius<e.last_along &&
        region->aisle_lateral+body_radius>e.minimum_lateral && region->aisle_lateral-body_radius<e.maximum_lateral)return false;
    point=candidate;return true;
}

StationPedestrianPath station_pedestrian_inbound_path(const StationPedestrianRoutes& routes,
    unsigned track,double door,unsigned slot) {
    StationPedestrianPath result;Point queue;
    if(!routes.sidewalk.connected() || !station_pedestrian_queue_point(routes.definition,track,door,slot,queue))return result;
    const auto region=std::find_if(routes.definition.queue_regions.begin(),routes.definition.queue_regions.end(),[&](const auto& q){return q.track_index==track;});
    const auto internal=resolve_station_pedestrian_path(routes.definition,routes.transform,routes.sidewalk.entrance_node,region->platform_node,.72);
    if(!internal.valid())return result;
    append(result,routes.sidewalk.path);append(result,internal);
    const auto junction=routes.definition.nodes[region->platform_node].position;
    if(!region->positive_aisle_via.empty()&&queue.x>=region->positive_aisle_via.back().x)
        for(const auto p:region->positive_aisle_via)append(result,station_pedestrian_world_point(p,routes.transform));
    else append(result,station_pedestrian_world_point({junction.x,queue.y,region->aisle_lateral},routes.transform));
    append(result,station_pedestrian_world_point({queue.x,queue.y,region->aisle_lateral},routes.transform));
    append(result,station_pedestrian_world_point(queue,routes.transform));
    return safe_path(result,routes.obstacles)?result:StationPedestrianPath{};
}

StationPedestrianPath station_pedestrian_outbound_path(const StationPedestrianRoutes& routes,
    unsigned track,double door,unsigned slot) {
    StationPedestrianPath result;Point queue;
    if(!routes.sidewalk.connected() || !station_pedestrian_queue_point(routes.definition,track,door,slot,queue))return result;
    const auto region=std::find_if(routes.definition.queue_regions.begin(),routes.definition.queue_regions.end(),[&](const auto& q){return q.track_index==track;});
    const auto internal=resolve_station_pedestrian_path(routes.definition,routes.transform,region->platform_node,routes.sidewalk.entrance_node,.72);
    if(!internal.valid())return result;
    append(result,station_pedestrian_world_point({door,queue.y,region->aisle_lateral},routes.transform));
    const auto junction=routes.definition.nodes[region->platform_node].position;
    if(!region->positive_aisle_via.empty()&&door>=region->positive_aisle_via.back().x)
        for(auto p=region->positive_aisle_via.rbegin();p!=region->positive_aisle_via.rend();++p)
            append(result,station_pedestrian_world_point(*p,routes.transform));
    else append(result,station_pedestrian_world_point({junction.x,queue.y,region->aisle_lateral},routes.transform));
    append(result,internal);append(result,reverse_station_pedestrian_path(routes.sidewalk.path));
    return safe_path(result,routes.obstacles)?result:StationPedestrianPath{};
}

StationPedestrianPath reverse_station_pedestrian_path(const StationPedestrianPath& path) {
    StationPedestrianPath result;
    for(std::size_t i=path.points.size();i>0;--i)
        append(result,path.points[i-1],i<path.points.size()?path.kinds[i-1]:Kind::Walk);
    return result;
}

std::string_view station_sidewalk_status_message(StationSidewalkStatus status) noexcept {
    switch(status) {
    case StationSidewalkStatus::Connected:return "Connected to sidewalk";
    case StationSidewalkStatus::UnsupportedStation:return "Pedestrian routes not authored for this station";
    case StationSidewalkStatus::InvalidDefinition:return "Invalid pedestrian route definition";
    case StationSidewalkStatus::Blocked:return "Sidewalk access blocked";
    default:return "No supported sidewalk approach";
    }
}
} // namespace metroplex::rail
