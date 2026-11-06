#include "engine/transport/regional_transport.h"
#include "engine/economy/flow_units.h"
#include "engine/transport/road_corridor.h"
#include "engine/transport/road_geometry.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <queue>
#include <unordered_map>
#include <unordered_set>

namespace metroplex::transport {
namespace {
constexpr double bus_speed = 10.0, dwell = 12.0;
double distance(TransportPoint a, TransportPoint b) { return std::hypot(a.x-b.x,a.z-b.z); }
bool finite(TransportPoint p) { return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z); }
struct Anchor {
    const RoadSourceSegment* segment = nullptr;
    double fraction = 0;
    TransportPoint point{};
    double offset = 1e30, tangent_x = 0, tangent_z = 0;
};
struct RoadPath {
    std::vector<RoadGeometryPoint> points;
    std::vector<double> distances;
    double length = 0.0;
};
class RoadPathCache {
public:
    explicit RoadPathCache(const RoadNetworkSource& roads) : roads_(roads) {}
    const RoadPath& path(const RoadSourceSegment& segment) {
        auto [it,inserted]=paths_.try_emplace(segment.id);
        if (!inserted) return it->second;
        const auto* from=roads_.find_node(segment.from_node);
        const auto* to=roads_.find_node(segment.to_node);
        if (!from || !to) return it->second;
        auto& result=it->second;
        result.points=segment_centerline(segment,from->position,to->position);
        result.distances.resize(result.points.size());
        for(std::size_t i=1;i<result.points.size();++i) {
            result.length+=std::hypot(result.points[i].x-result.points[i-1U].x,
                result.points[i].y-result.points[i-1U].y);
            result.distances[i]=result.length;
        }
        return result;
    }
private:
    const RoadNetworkSource& roads_;
    std::unordered_map<RoadSegmentId,RoadPath> paths_;
};
const corridor::RuntimeCorridorType& road_cross_section(const RoadSourceSegment& segment,
    std::span<const RoadSegmentCorridorBinding> bindings) {
    const auto found=std::lower_bound(bindings.begin(),bindings.end(),segment.id,
        [](const auto& binding,auto id){return binding.segment_id<id;});
    return found!=bindings.end() && found->segment_id==segment.id && found->runtime ?
        *found->runtime : road_corridor_type(segment.profile);
}
Anchor anchor(const RoadNetworkSource& roads, RoadPathCache& cache,
    TransportPoint p, double radius, bool stop = false,
    std::span<const RoadSegmentCorridorBinding> bindings = {}, bool from_edge = false) {
    Anchor result;
    if(!std::isfinite(radius)||radius<0)return result;
    // Corridor definitions have a maximum total width of 100 m; an authored
    // asymmetric centreline can lie on either edge of that full width.
    const auto search_radius=from_edge?radius+100.0:radius;
    for(auto id:roads.segments_in_bounds({p.x-search_radius,p.z-search_radius},{p.x+search_radius,p.z+search_radius})) {
        const auto* s=roads.find_segment(id);
        if(!s || s->capacity<=0 || (stop&&(s->profile==RoadProfile::Highway ||
            s->grade==RoadGrade::GradeSeparated))) continue;
        const auto& path=cache.path(*s);
        if(path.length<=1e-6)continue;
        for(std::size_t i=1;i<path.points.size();++i) {
            const auto a=path.points[i-1U],b=path.points[i];
            const auto dx=b.x-a.x,dz=b.y-a.y,len=std::hypot(dx,dz);
            if(len<=1e-6)continue;
            const auto t=std::clamp(((p.x-a.x)*dx+(p.z-a.y)*dz)/(len*len),0.0,1.0);
            TransportPoint q{a.x+t*dx,0,a.y+t*dz}; const auto d=distance(p,q);
            double measure=d;
            if(from_edge) {
                const auto& section=road_cross_section(*s,bindings);
                const auto side=(p.x-q.x)*(-dz/len)+(p.z-q.z)*(dx/len);
                const auto extent=side>=0?section.right_extent:section.left_extent;
                measure=std::max(0.0,d-extent);
            }
            if(measure<=radius&&(measure<result.offset-1e-9 ||
                (std::abs(measure-result.offset)<=1e-9 && result.segment && s->id<result.segment->id)))
                result={s,(path.distances[i-1U]+t*len)/path.length,q,measure,dx/len,dz/len};
        }
    }
    return result;
}
void append_point(BusRouteLeg& leg,TransportPoint p) {
    if(!leg.path.empty()) {const auto d=distance(leg.path.back().position,p); if(d<1e-5)return;leg.length+=d;}
    leg.path.push_back({p,leg.length});
}
void append_segment(BusRouteLeg& leg,RoadPathCache& cache,const RoadSourceSegment& s,double from,double to) {
    const auto& path=cache.path(s);
    if(path.length<1e-6||path.points.size()<2U)return;
    const auto sample=[&](double f) {
        const double target=std::clamp(f,0.0,1.0)*path.length;
        RoadGeometryPoint position=path.points.back();
        for(std::size_t i=1;i<path.points.size();++i) {
            const double span=path.distances[i]-path.distances[i-1U];
            if(span<=1e-9 || target>path.distances[i])continue;
            const double t=std::clamp((target-path.distances[i-1U])/span,0.0,1.0);
            const auto a=path.points[i-1U],b=path.points[i];
            position={a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t};break;
        }
        double y=std::numeric_limits<double>::quiet_NaN();
        if(s.elevation_mode==RoadElevationMode::Fixed) {
            y=s.fixed_elevation+(s.linear_vertical_profile ?
                (s.fixed_elevation_end-s.fixed_elevation)*road_vertical_profile_blend(f) : 0.0);
            if(s.grade==RoadGrade::GradeSeparated)y+=.18;
        }
        return TransportPoint{position.x,y,position.y};
    };
    std::vector<double> knots{from,to};
    for(const auto d:path.distances) {
        const double f=d/path.length;
        if(f>std::min(from,to)&&f<std::max(from,to))knots.push_back(f);
    }
    // The road ramp uses an eased profile, even for a straight centreline.
    // Keep enough samples for the moving bus to follow that same deck.
    if(s.elevation_mode==RoadElevationMode::Fixed && s.linear_vertical_profile)
        for(unsigned i=1U;i<64U;++i) {
            const double f=static_cast<double>(i)/64.0;
            if(f>std::min(from,to)&&f<std::max(from,to))knots.push_back(f);
        }
    std::sort(knots.begin(),knots.end());
    knots.erase(std::unique(knots.begin(),knots.end()),knots.end());
    if(from>to)std::reverse(knots.begin(),knots.end());
    for(const auto f:knots)append_point(leg,sample(f));
}
BusRouteLeg path_between(const RoadNetworkSource& roads,RoadPathCache& cache,Anchor a,Anchor b) {
    BusRouteLeg empty;
    if(!a.segment||!b.segment)return empty;
    // The graph includes partial first/last road segments, so stops can be
    // placed anywhere along a street, without inventing diagonal shortcuts.
    struct Visit { double cost=1e30; RoadSourceNodeId previous=0; RoadSegmentId via=0; bool root=false; };
    std::unordered_map<RoadSourceNodeId,Visit> visited;
    using Queue=std::pair<double,RoadSourceNodeId>;
    std::priority_queue<Queue,std::vector<Queue>,std::greater<Queue>> queue;
    const auto seed=[&](RoadSourceNodeId id,double cost){auto& v=visited[id];if(cost<v.cost){v={cost,0,0,true};queue.push({cost,id});}};
    const auto alen=cache.path(*a.segment).length,blen=cache.path(*b.segment).length;
    seed(a.segment->to_node,(1-a.fraction)*alen);
    if(a.segment->directionality==RoadDirectionality::TwoWay)seed(a.segment->from_node,a.fraction*alen);
    double best=1e30;RoadSourceNodeId finish=0;bool direct=false;
    if(a.segment==b.segment&&(b.fraction>=a.fraction||a.segment->directionality==RoadDirectionality::TwoWay)){
        best=std::abs(b.fraction-a.fraction)*alen;direct=true;
    }
    while(!queue.empty()){
        const auto [cost,id]=queue.top();queue.pop();if(cost>visited[id].cost||cost>best)continue;
        double tail=1e30;
        if(id==b.segment->from_node)tail=b.fraction*blen;
        if(id==b.segment->to_node&&b.segment->directionality==RoadDirectionality::TwoWay)tail=std::min(tail,(1-b.fraction)*blen);
        if(cost+tail<best){best=cost+tail;finish=id;direct=false;}
        const auto* node=roads.find_node(id);if(!node)continue;
        for(auto sid:node->connected_segments){
            const auto* s=roads.find_segment(sid);if(!s||s->capacity<=0)continue;
            if(s->from_node!=id&&s->directionality==RoadDirectionality::OneWay)continue;
            const auto next=s->from_node==id?s->to_node:s->from_node;
            const auto length=cache.path(*s).length;
            if(length<=1e-6)continue;
            const double next_cost=cost+length;
            auto& v=visited[next];if(next_cost<v.cost){v={next_cost,id,sid,false};queue.push({next_cost,next});}
        }
    }
    BusRouteLeg leg;
    if(direct){append_segment(leg,cache,*a.segment,a.fraction,b.fraction);return leg;}
    if(!finish)return empty;
    struct Step{RoadSegmentId segment;RoadSourceNodeId from;};std::vector<Step> steps;
    auto root=finish;
    while(!visited[root].root){const auto v=visited[root];steps.push_back({v.via,v.previous});root=v.previous;}
    append_segment(leg,cache,*a.segment,a.fraction,root==a.segment->from_node?0:1);
    for(auto it=steps.rbegin();it!=steps.rend();++it){const auto* s=roads.find_segment(it->segment);const bool forward=s->from_node==it->from;append_segment(leg,cache,*s,forward?0:1,forward?1:0);}
    append_segment(leg,cache,*b.segment,finish==b.segment->from_node?0:1,b.fraction);
    return leg;
}
TransportPoint interpolate(const BusRouteLeg& leg,double d,double& heading,const TransportHeight& height){
    auto it=std::lower_bound(leg.path.begin()+1,leg.path.end(),d,[](const auto& p,double v){return p.distance<v;});
    if(it==leg.path.end())it=leg.path.end()-1;
    const auto& a=*(it-1);const auto& b=*it;
    const auto t=std::clamp((d-a.distance)/std::max(1e-9,b.distance-a.distance),0.0,1.0);
    heading=std::atan2(b.position.x-a.position.x,b.position.z-a.position.z);
    TransportPoint p{a.position.x+(b.position.x-a.position.x)*t,0,a.position.z+(b.position.z-a.position.z)*t};
    // Japanese left-hand traffic: remain within the lane on curves as well.
    p.x-=std::cos(heading)*1.7;p.z+=std::sin(heading)*1.7;
    p.y=std::isfinite(a.position.y)&&std::isfinite(b.position.y)?a.position.y+(b.position.y-a.position.y)*t:height(p.x,p.z);
    return p;
}
}

static BusRoute build_bus_route_cached(const RoadNetworkSource& roads,
    std::span<const RegionalTransportFacility> facilities,const BusLine& line,RoadPathCache& cache){
    BusRoute route;route.line_id=line.id;
    if(line.stops.size()<2)return route;
    std::vector<Anchor> stops;
    for(auto id:line.stops){auto it=std::find_if(facilities.begin(),facilities.end(),[&](const auto& f){return f.id==id&&f.kind==RegionalTransportKind::BusStop&&f.enabled;});
        if(it==facilities.end())return route;auto a=anchor(roads,cache,it->position,24,true);if(!a.segment)return route;stops.push_back(a);}
    for(std::size_t i=0;i<stops.size();++i){auto leg=path_between(roads,cache,stops[i],stops[(i+1)%stops.size()]);if(leg.path.size()<2||leg.length<1)return route;
        route.length+=leg.length;route.seconds+=leg.length/bus_speed+dwell;route.legs.push_back(std::move(leg));}
    route.connected=true;return route;
}
BusRoute build_bus_route(const RoadNetworkSource& roads,std::span<const RegionalTransportFacility> facilities,const BusLine& line){
    RoadPathCache cache(roads);
    return build_bus_route_cached(roads,facilities,line,cache);
}
bool valid_regional_transport_state(const RegionalTransportState& s,std::string* error){
    const auto fail=[&](const char* m){if(error)*error=m;return false;};
    if(s.connections.size()>64||s.facilities.size()>4096||s.lines.size()>512)return fail("transport capacity exceeded");
    for(double v:{s.elapsed_seconds,s.passenger_journeys,s.external_arrivals,s.fares})if(!std::isfinite(v)||v<0)return fail("invalid transport accounting");
    std::unordered_set<std::uint64_t> ids;std::uint64_t largest=0;
    const auto valid_id=[&](std::uint64_t id){largest=std::max(largest,id);return id&&ids.insert(id).second;};
    for(const auto& p:s.connections)if(!valid_id(p.id)||!finite(p.position)||static_cast<unsigned>(p.kind)>3||p.name.size()>128)return fail("invalid outside connection");
    for(const auto& f:s.facilities)if(!valid_id(f.id)||!finite(f.position)||!std::isfinite(f.rotation)||static_cast<unsigned>(f.kind)>2||f.name.empty()||f.name.size()>128)return fail("invalid transport facility");
    for(const auto& l:s.lines){
        if(!valid_id(l.id)||l.name.empty()||l.name.size()>128||l.stops.size()<2||l.stops.size()>128||l.buses<1||l.buses>32||!std::isfinite(l.passengers)||l.passengers<0)return fail("invalid bus line");
        std::unordered_set<std::uint64_t> unique;
        for(auto id:l.stops)if(!unique.insert(id).second||std::none_of(s.facilities.begin(),s.facilities.end(),[&](const auto& f){return f.id==id&&f.kind==RegionalTransportKind::BusStop;}))return fail("invalid bus stop reference");
    }
    return s.next_id>largest&&s.next_id<UINT64_MAX ? true:fail("invalid transport identifier sequence");
}
bool RegionalTransport::restore(const RegionalTransportState& s,std::string* error){if(!valid_regional_transport_state(s,error))return false;state_=s;routes_.clear();services_.clear();reachable_connections_.clear();++revision_;compiled_revision_=road_stamp_=0;return true;}
bool RegionalTransport::set_connections(std::vector<OutsideConnection> connections){auto candidate=state_;candidate.connections=std::move(connections);for(const auto& p:candidate.connections)candidate.next_id=std::max(candidate.next_id,p.id+1);return restore(candidate);}
std::uint64_t RegionalTransport::add_facility(RegionalTransportFacility f){f.id=state_.next_id;auto candidate=state_;++candidate.next_id;candidate.facilities.push_back(f);return restore(candidate)?f.id:0;}
std::uint64_t RegionalTransport::add_line(std::string name,std::vector<std::uint64_t> stops,const RoadNetworkSource& roads,std::string* error){
    BusLine l{state_.next_id,std::move(name),std::move(stops)};
    auto candidate=state_;++candidate.next_id;candidate.lines.push_back(l);
    if(!valid_regional_transport_state(candidate,error))return 0;
    if(!build_bus_route(roads,state_.facilities,l).connected){if(error)*error="停留所を結ぶ往復経路がありません。一方通行と道路の接続を確認してください。";return 0;}
    return restore(candidate,error)?l.id:0;
}
bool RegionalTransport::remove_facility(std::uint64_t id){
    if(!facility(id))return false;
    std::erase_if(state_.facilities,[&](const auto& f){return f.id==id;});
    // Removing a stop updates every affected line atomically. A one-stop line
    // has no useful service and is removed, never left as a dangling reference.
    for(auto& l:state_.lines)std::erase(l.stops,id);
    std::erase_if(state_.lines,[](const auto& l){return l.stops.size()<2;});++revision_;return true;
}
bool RegionalTransport::remove_line(std::uint64_t id){auto removed=std::erase_if(state_.lines,[&](const auto& l){return l.id==id;});if(removed)++revision_;return removed>0;}
bool RegionalTransport::set_line_enabled(std::uint64_t id,bool enabled){for(auto& l:state_.lines)if(l.id==id){l.enabled=enabled;++revision_;return true;}return false;}
bool RegionalTransport::set_line_buses(std::uint64_t id,std::uint32_t buses){if(buses<1||buses>32)return false;for(auto& l:state_.lines)if(l.id==id){l.buses=buses;++revision_;return true;}return false;}
bool RegionalTransport::rename(std::uint64_t id,std::string name){if(name.empty()||name.size()>128)return false;for(auto& l:state_.lines)if(l.id==id){l.name=name;++revision_;return true;}for(auto& f:state_.facilities)if(f.id==id){f.name=name;++revision_;return true;}return false;}
const RegionalTransportFacility* RegionalTransport::facility(std::uint64_t id)const{auto it=std::find_if(state_.facilities.begin(),state_.facilities.end(),[&](const auto& f){return f.id==id;});return it==state_.facilities.end()?nullptr:&*it;}
const BusRoute* RegionalTransport::route(std::uint64_t id)const{auto it=std::find_if(routes_.begin(),routes_.end(),[&](const auto& r){return r.line_id==id;});return it==routes_.end()?nullptr:&*it;}
bool RegionalTransport::road_access(const RoadNetworkSource& r,double x,double z,double radius,bool bus_stop){
    RoadPathCache cache(r);
    return anchor(r,cache,{x,0,z},radius,bus_stop).segment!=nullptr;
}
bool RegionalTransport::snap_bus_stop(const RoadNetworkSource& roads,RegionalTransportFacility& stop,double radius,
    std::span<const RoadSegmentCorridorBinding> bindings){
    RoadPathCache cache(roads);
    const auto hit=anchor(roads,cache,stop.position,radius,true,bindings,true);
    if(!hit.segment)return false;
    const double left_x=-hit.tangent_z,left_z=hit.tangent_x;
    const double side=(stop.position.x-hit.point.x)*left_x+(stop.position.z-hit.point.z)*left_z;
    // A one-way stop belongs on the left in Japan; for two-way streets keep
    // the side the player clicked, with the center defaulting to the left.
    const double sign=hit.segment->directionality==RoadDirectionality::OneWay || side>=0.0 ? 1.0 : -1.0;
    const auto& corridor=road_cross_section(*hit.segment,bindings);
    // Rendered band offsets are [-left_extent,+right_extent] along this normal.
    const double extent=sign>0.0 ? corridor.right_extent : corridor.left_extent;
    constexpr double shelter_half_width=1.05,clearance=.15;
    // Bus routing currently resolves a saved stop within 24 m of its street.
    // Never create a stop which cannot resolve to this same road on reload.
    if(extent+shelter_half_width+clearance>24.0)return false;
    auto snapped=stop;
    snapped.position.x=hit.point.x+sign*left_x*(extent+shelter_half_width+clearance);
    snapped.position.z=hit.point.z+sign*left_z*(extent+shelter_half_width+clearance);
    snapped.rotation=std::atan2(hit.tangent_x,hit.tangent_z);
    const auto route_anchor=anchor(roads,cache,snapped.position,24,true);
    if(route_anchor.segment!=hit.segment)return false;
    stop=std::move(snapped);
    return true;
}
double RegionalTransport::construction_cost(RegionalTransportKind k){return k==RegionalTransportKind::BusStop?20.0:k==RegionalTransportKind::Harbor?6000.0:18000.0;}

bool harbor_water_path(TransportPoint harbor,TransportPoint outside,const TransportWaterQuery& water,
    TransportPoint* water_entry) {
    if(!water || !finite(harbor) || !finite(outside))return false;
    const double length=distance(harbor,outside);
    if(!std::isfinite(length))return false;
    // A map may be very large. Bound malformed/unrepresentable route inputs;
    // this still permits a 4,000 km route at no more than 8 m spacing.
    constexpr double step=8.0,maximum_route=4'000'000.0,shore_approach=40.0;
    if(length>maximum_route)return false;
    const auto samples=std::max<std::uint32_t>(1U,static_cast<std::uint32_t>(std::ceil(length/step)));
    const double ux=length>1e-9?(outside.x-harbor.x)/length:0.0;
    const double uz=length>1e-9?(outside.z-harbor.z)/length:0.0;
    const double nx=length>1e-9?-(outside.z-harbor.z)/length:0.0;
    const double nz=length>1e-9?(outside.x-harbor.x)/length:0.0;
    const auto wet_at=[&](double wx,double wz) {
        const auto level=water(wx,wz);
        return level && std::isfinite(*level) && std::abs(*level-outside.y)<=.5;
    };
    const auto wet_section=[&](double distance_from_harbor) {
        const double x=harbor.x+ux*distance_from_harbor,z=harbor.z+uz*distance_from_harbor;
        return wet_at(x,z)&&wet_at(x+nx*4.0,z+nz*4.0)&&wet_at(x-nx*4.0,z-nz*4.0);
    };
    bool reached_water=false;double first_water_t=0.0;
    for(std::uint32_t i=0U;i<=samples;++i) {
        const double t=static_cast<double>(i)/samples;
        // Check the vessel's beam as well as its centreline.
        const bool wet=wet_section(t*length);
        if(wet) {if(!reached_water)first_water_t=t;reached_water=true;}
        else if(reached_water || t*length>shore_approach || i==samples)return false;
    }
    if(reached_water) {
        // The quay reaches 30 m seaward of the origin and the bow extends
        // 16 m forward. Leave a 2 m gap to the pier and to the first wet
        // section, including when the vessel is headed toward land.
        constexpr double hull_clearance=16.0,pier_tip=30.0,gap=2.0;
        const double berth=std::max(pier_tip+hull_clearance+gap,first_water_t*length+hull_clearance+gap);
        if(length<berth+hull_clearance)return false;
        // The berth can fall between the 8 m route samples. Test the whole
        // hull there, and also the portion that crosses the outside endpoint.
        for(double along:{-16.0,-8.0,0.0,8.0,16.0})
            if(!wet_section(berth+along))return false;
        if(!wet_section(length+8.0)||!wet_section(length+16.0))return false;
        if(water_entry) {
            *water_entry={harbor.x+ux*berth,outside.y,harbor.z+uz*berth};
        }
    }
    return reached_water;
}

void RegionalTransport::refresh(const RoadNetworkSource& roads,std::span<const TransportCatchment> demand,
    const TransportHeight& height,const TransportWaterQuery& water,const OutsideRailAccess& rail_access){
    (void)height;
    if(road_stamp_!=roads.committed_change_stamp()||compiled_revision_!=revision_){
        RoadPathCache cache(roads);
        routes_.clear();for(const auto& l:state_.lines)routes_.push_back(build_bus_route_cached(roads,state_.facilities,l,cache));
        road_stamp_=roads.committed_change_stamp();compiled_revision_=revision_;
    }
    services_.clear();reachable_connections_.clear();
    for(const auto& p:state_.connections)if(p.enabled) {
        const bool reachable=p.kind==OutsideConnectionKind::Air||p.kind==OutsideConnectionKind::Sea||
            (p.kind==OutsideConnectionKind::Road && road_access(roads,p.position.x,p.position.z,48))||
            (p.kind==OutsideConnectionKind::Rail && rail_access && rail_access(p));
        if(reachable)reachable_connections_.push_back(p.id);
    }
    std::vector<std::vector<const RegionalTransportFacility*>> stops(state_.lines.size());
    std::vector<double> residents(state_.lines.size()),jobs(state_.lines.size());
    for(std::size_t i=0;i<state_.lines.size();++i) {
        const auto& line=state_.lines[i];
        const auto* r=route(line.id);
        services_.push_back({line.id,line.enabled&&r&&r->connected});
        for(const auto id:line.stops)if(const auto* stop=facility(id))stops[i].push_back(stop);
    }
    double population=0.0;
    std::vector<std::size_t> serving;
    serving.reserve(state_.lines.size());
    for(const auto& d:demand) {
        const double people=std::isfinite(d.residents)?std::max(0.0,d.residents):0.0;
        const double employment=std::isfinite(d.jobs)?std::max(0.0,d.jobs):0.0;
        population+=people;serving.clear();
        if(!std::isfinite(d.x)||!std::isfinite(d.z))continue;
        for(std::size_t i=0;i<stops.size();++i) {
            if(!services_[i].connected)continue;
            const bool nearby=std::any_of(stops[i].begin(),stops[i].end(),[&](const auto* stop){
                const double dx=stop->position.x-d.x,dz=stop->position.z-d.z;
                return dx*dx+dz*dz<300.0*300.0;
            });
            if(nearby)serving.push_back(i);
        }
        if(serving.empty())continue;
        const double divisor=static_cast<double>(serving.size());
        for(const auto i:serving){residents[i]+=people/divisor;jobs[i]+=employment/divisor;}
    }
    // The finance ledger is in 300,000-yen units. Passenger fares and monthly
    // operating costs are converted explicitly rather than treating yen as
    // ledger units.
    constexpr double yen_per_unit=300'000.0;
    for(std::size_t i=0;i<state_.lines.size();++i) {
        const auto& line=state_.lines[i];auto& service=services_[i];
        service.covered_residents=residents[i];
        // Vehicles remain owned while suspended; a reduced fixed charge keeps
        // storage and maintenance from becoming free on a paused line.
        service.monthly_cost=line.buses*1'500'000.0/yen_per_unit*(line.enabled?1.0:.25);
        if(!service.connected)continue;
        const auto* r=route(line.id);
        service.passengers_per_hour=std::min({residents[i]*.18,jobs[i]*.36,
            line.buses*60.0*3600.0/std::max(1.0,r->seconds)});
        service.monthly_revenue=economy::monthly_from_hourly(service.passengers_per_hour*220.0/yen_per_unit);
    }
    const auto first_external_service=services_.size();
    for(const auto& f:state_.facilities)if(f.kind!=RegionalTransportKind::BusStop){
        const auto kind=f.kind==RegionalTransportKind::Harbor?OutsideConnectionKind::Sea:OutsideConnectionKind::Air;
        const OutsideConnection* outside=nullptr;
        TransportPoint water_entry{};
        const bool street_access=f.enabled&&road_access(roads,f.position.x,f.position.z,90);
        if(street_access)for(const auto& p:state_.connections)if(p.kind==kind&&p.enabled &&
            (!outside||distance(f.position,p.position)<distance(f.position,outside->position))) {
            TransportPoint candidate{};
            if(f.kind==RegionalTransportKind::Harbor && !harbor_water_path(f.position,p.position,water,&candidate))continue;
            outside=&p;water_entry=candidate;
        }
        const bool accessible=outside!=nullptr;
        const double expense=f.kind==RegionalTransportKind::Harbor?8'000'000.0:25'000'000.0;
        services_.push_back({f.id,accessible,0.0,0.0,
            expense/yen_per_unit*(f.enabled?1.0:.25),0.0,outside?outside->id:0U,water_entry});
    }
    double external_capacity=0.0;
    for(std::size_t i=first_external_service;i<services_.size();++i)if(services_[i].connected) {
        const auto* f=facility(services_[i].id);
        if(f)external_capacity+=f->kind==RegionalTransportKind::Harbor?240.0:100.0;
    }
    if(external_capacity>0.0)for(std::size_t i=first_external_service;i<services_.size();++i) {
        auto& service=services_[i];if(!service.connected)continue;
        const auto* f=facility(service.id);if(!f)continue;
        const double capacity=f->kind==RegionalTransportKind::Harbor?240.0:100.0;
        const double fare=f->kind==RegionalTransportKind::Harbor?1'800.0:12'000.0;
        service.passengers_per_hour=std::min(capacity,population*.015*capacity/external_capacity);
        service.monthly_revenue=economy::monthly_from_hourly(service.passengers_per_hour*fare/yen_per_unit);
    }
}
bool RegionalTransport::connection_reachable(std::uint64_t id)const{return std::find(reachable_connections_.begin(),reachable_connections_.end(),id)!=reachable_connections_.end();}
void RegionalTransport::advance(double seconds,std::optional<double> service_hours){
    const double hours=service_hours.value_or(seconds/3600.0);
    if(!std::isfinite(seconds)||seconds<=0||!std::isfinite(hours)||hours<0)return;
    state_.elapsed_seconds+=seconds;
    for(const auto& s:services_)if(s.connected){const auto people=s.passengers_per_hour*hours;state_.passenger_journeys+=people;
        auto it=std::find_if(state_.lines.begin(),state_.lines.end(),[&](const auto& l){return l.id==s.id;});
        if(it!=state_.lines.end())it->passengers+=people;else state_.external_arrivals+=people;
        state_.fares+=economy::hourly_from_monthly(s.monthly_revenue)*hours;}
}
double RegionalTransport::transit_share(double x,double z)const{
    double total=0.0;std::size_t covering=0U;
    for(const auto& s:services_)if(s.connected){
        const auto l=std::find_if(state_.lines.begin(),state_.lines.end(),[&](const auto& value){return value.id==s.id;});
        if(l==state_.lines.end())continue;
        const bool nearby=std::any_of(l->stops.begin(),l->stops.end(),[&](auto id){
            const auto* f=facility(id);return f&&std::hypot(x-f->position.x,z-f->position.z)<300;
        });
        if(!nearby)continue;
        ++covering;
        if(s.covered_residents>0.0)total+=std::min(.18,s.passengers_per_hour/s.covered_residents);
    }
    return covering?total/static_cast<double>(covering):0.0;
}
std::vector<RegionalTransportVehicle> RegionalTransport::vehicles(const TransportHeight& height)const{
    std::vector<RegionalTransportVehicle> result;
    for(const auto& l:state_.lines){const auto* r=route(l.id);if(!l.enabled||!r||!r->connected)continue;
        const auto service=std::find_if(services_.begin(),services_.end(),[&](const auto& s){return s.id==l.id;});
        for(std::uint32_t n=0;n<l.buses;++n){double t=std::fmod(state_.elapsed_seconds+n*r->seconds/l.buses,r->seconds);
            for(const auto& leg:r->legs){const auto duration=leg.length/bus_speed+dwell;if(t>=duration){t-=duration;continue;}
                double heading=0;const auto moving=t>=dwell;auto p=interpolate(leg,std::max(0.0,t-dwell)*bus_speed,heading,height);
                result.push_back({(l.id<<8U)+n,l.id,RegionalTransportKind::BusStop,p,heading,moving?36.0:0.0,service==services_.end()?0:std::min(60.0,service->passengers_per_hour*r->seconds/(3600*l.buses))});break;}
        }
    }
    for(const auto& f:state_.facilities)if(f.kind!=RegionalTransportKind::BusStop){
        const auto s=std::find_if(services_.begin(),services_.end(),[&](const auto& v){return v.id==f.id;});if(s==services_.end()||!s->connected)continue;
        const auto outside=std::find_if(state_.connections.begin(),state_.connections.end(),
            [&](const auto& connection){return connection.id==s->outside_connection&&connection.enabled;});
        if(outside==state_.connections.end())continue;
        if(f.kind==RegionalTransportKind::Airfield) {
            // Travel along the actual rotated runway before joining the
            // outside route. Reversing this same path gives the landing a
            // matching approach rather than cutting sideways across the field.
            const double axis_x=std::sin(f.rotation),axis_z=std::cos(f.rotation);
            const double side=(outside->position.x-f.position.x)*axis_x+
                (outside->position.z-f.position.z)*axis_z>=0?1.0:-1.0;
            const double ux=side*axis_x,uz=side*axis_z;
            const TransportPoint start{f.position.x-130.0*ux,f.position.y,f.position.z-130.0*uz};
            const TransportPoint lift{f.position.x+70.0*ux,f.position.y,f.position.z+70.0*uz};
            const TransportPoint join{f.position.x+600.0*ux,f.position.y,f.position.z+600.0*uz};
            constexpr double roll_seconds=200.0/25.0,climb_seconds=530.0/65.0,dwell_seconds=35.0;
            const double external_distance=distance(join,outside->position);
            const double external_altitude=outside->position.y-f.position.y;
            if(!finite(start)||!finite(lift)||!finite(join)||!std::isfinite(external_distance)||
                !std::isfinite(external_altitude))continue;
            const double external_seconds=external_distance/65.0;
            const double travel=roll_seconds+climb_seconds+external_seconds;
            const double phase=std::fmod(state_.elapsed_seconds+f.id*17.0,2.0*travel+dwell_seconds);
            if(!std::isfinite(phase))continue;
            const bool outbound=phase>=travel+dwell_seconds;
            const bool stopped=phase>=travel && !outbound;
            const double time=phase<travel?travel-phase:outbound?phase-travel-dwell_seconds:0.0;
            TransportPoint p{};double heading=std::atan2(ux,uz),altitude=0.0,clearance=0.0;
            double speed=25.0;
            if(time<=roll_seconds) {
                const double t=time/roll_seconds;
                p={std::lerp(start.x,lift.x,t),f.position.y,std::lerp(start.z,lift.z,t)};
            } else if(time<=roll_seconds+climb_seconds) {
                const double t=(time-roll_seconds)/climb_seconds;
                const double eased=t*t*(3.0-2.0*t);
                p={std::lerp(lift.x,join.x,t),f.position.y,std::lerp(lift.z,join.z,t)};
                altitude=180.0*eased;clearance=35.0*eased;speed=65.0;
            } else {
                const double t=external_seconds>1e-9?
                    std::clamp((time-roll_seconds-climb_seconds)/external_seconds,0.0,1.0):1.0;
                p={std::lerp(join.x,outside->position.x,t),f.position.y,
                    std::lerp(join.z,outside->position.z,t)};
                if(external_distance>1e-9)heading=std::atan2(outside->position.x-join.x,outside->position.z-join.z);
                altitude=std::lerp(180.0,std::max(180.0,external_altitude),t);
                clearance=35.0;speed=65.0;
            }
            // Sample the aircraft's whole horizontal footprint, not just its
            // centre: a nearby ridge can intersect a wing or tail. In flight
            // the extra clearance also covers terrain between these samples.
            double ground=f.position.y;
            if(height)for(double dx:{-16.0,-8.0,0.0,8.0,16.0})
                for(double dz:{-16.0,-8.0,0.0,8.0,16.0}) {
                    const double sample=height(p.x+dx,p.z+dz);
                    if(std::isfinite(sample))ground=std::max(ground,sample);
                }
            p.y=std::max(f.position.y+altitude,ground+clearance+.1);
            if(!outbound)heading+=std::numbers::pi;
            if(!finite(p)||!std::isfinite(heading))continue;
            result.push_back({f.id<<8U,f.id,f.kind,p,heading,stopped?0.0:speed*3.6,
                std::min(48.0,s->passengers_per_hour*(2.0*travel+dwell_seconds)/3600.0)});
            continue;
        }
        constexpr double speed=16.0;
        const auto origin=s->water_entry;
        const auto travel=std::max(20.0,distance(origin,outside->position)/speed),cycle=2*travel+35;
        const auto phase=std::fmod(state_.elapsed_seconds+f.id*17.0,cycle);
        const auto outbound=phase>travel+35;const auto fraction=phase<travel?1-phase/travel:outbound?(phase-travel-35)/travel:0;
        TransportPoint p{origin.x+(outside->position.x-origin.x)*fraction,0,origin.z+(outside->position.z-origin.z)*fraction};
        p.y=outside->position.y;
        const auto heading=std::atan2(outside->position.x-origin.x,outside->position.z-origin.z)+(outbound?0:std::numbers::pi);
        result.push_back({f.id<<8U,f.id,f.kind,p,heading,(phase>=travel&&phase<=travel+35)?0:speed*3.6,std::min(120.0,s->passengers_per_hour*cycle/3600)});
    }
    return result;
}
} // namespace metroplex::transport
