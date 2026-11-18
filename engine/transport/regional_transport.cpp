#include "engine/transport/regional_transport.h"
#include "engine/economy/flow_units.h"
#include "engine/transport/road_corridor.h"
#include "engine/transport/road_geometry.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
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
    int direction = 0; // Zero is an undirected legacy stop.
};
struct RoadPath {
    std::vector<RoadGeometryPoint> points;
    std::vector<double> distances;
    double length = 0.0;
};
class RoadPathCache {
public:
    explicit RoadPathCache(const RoadNetworkSource& roads,
        std::span<const RoadSegmentCorridorBinding> bindings = {}) : roads_(roads), bindings_(bindings) {}
    std::span<const RoadSegmentCorridorBinding> bindings() const { return bindings_; }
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
    std::span<const RoadSegmentCorridorBinding> bindings_;
    std::unordered_map<RoadSegmentId,RoadPath> paths_;
};
const corridor::RuntimeCorridorType& road_cross_section(const RoadSourceSegment& segment,
    std::span<const RoadSegmentCorridorBinding> bindings) {
    const auto found=std::lower_bound(bindings.begin(),bindings.end(),segment.id,
        [](const auto& binding,auto id){return binding.segment_id<id;});
    return found!=bindings.end() && found->segment_id==segment.id && found->runtime ?
        *found->runtime : road_corridor_type(segment.profile);
}
const corridor::RuntimeCorridorBand* curb_lane(const corridor::RuntimeCorridorType& section, int direction) {
    using D = corridor::CorridorDirection;
    const auto desired = direction > 0 ? D::Forward : D::Backward;
    const corridor::RuntimeCorridorBand* result = nullptr;
    for (const auto& band : section.bands) {
        if ((band.allowed_modes & corridor::mode_mask(corridor::CorridorMode::Bus)) == 0 ||
            (band.direction != desired && band.direction != D::Bidirectional)) continue;
        if (!result || (direction > 0 ? band.maximum_offset > result->maximum_offset :
            band.minimum_offset < result->minimum_offset)) result = &band;
    }
    return result;
}
Anchor anchor(const RoadNetworkSource& roads, RoadPathCache& cache,
    TransportPoint p, double radius, bool stop = false,
    bool from_edge = false, std::optional<double> direction = {}, RoadSegmentId preferred = 0) {
    Anchor result;
    if(!std::isfinite(radius)||radius<0)return result;
    double best_center_distance=std::numeric_limits<double>::infinity();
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
            int travel=0;
            if(direction) {
                const double alignment=(dx*std::sin(*direction)+dz*std::cos(*direction))/len;
                if(std::abs(alignment)<.9 || (alignment<0 && s->directionality==RoadDirectionality::OneWay))continue;
                travel=alignment>0 ? 1 : -1;
                if(!curb_lane(road_cross_section(*s,cache.bindings()),travel))continue;
            }
            const auto t=std::clamp(((p.x-a.x)*dx+(p.z-a.y)*dz)/(len*len),0.0,1.0);
            TransportPoint q{a.x+t*dx,0,a.y+t*dz}; const auto d=distance(p,q);
            double measure=d;
            if(from_edge) {
                const auto& section=road_cross_section(*s,cache.bindings());
                const auto side=(p.x-q.x)*(-dz/len)+(p.z-q.z)*(dx/len);
                const auto extent=side>=0?section.right_extent:section.left_extent;
                measure=std::max(0.0,d-extent);
            }
            const auto better_tie = result.segment && (d<best_center_distance-1e-9 ||
                (std::abs(d-best_center_distance)<=1e-9 && ((s->id==preferred && result.segment->id!=preferred) ||
                    (result.segment->id!=preferred && s->id<result.segment->id))));
            if(measure<=radius&&(measure<result.offset-1e-9 ||
                (std::abs(measure-result.offset)<=1e-9 && better_tie))) {
                result={s,(path.distances[i-1U]+t*len)/path.length,q,measure,dx/len,dz/len,travel};
                best_center_distance=d;
            }
        }
    }
    return result;
}
void append_point(BusRouteLeg& leg,TransportPoint p,double offset) {
    if(!leg.path.empty()) {const auto d=distance(leg.path.back().position,p); if(d<1e-5)return;leg.length+=d;}
    leg.path.push_back({p,leg.length,offset});
}
void append_segment(BusRouteLeg& leg,RoadPathCache& cache,const RoadSourceSegment& s,double from,double to) {
    const auto& path=cache.path(s);
    if(path.length<1e-6||path.points.size()<2U||std::abs(from-to)<1e-9)return;
    const int travel=from<=to?1:-1;
    const auto* lane=curb_lane(road_cross_section(s,cache.bindings()),travel);
    const double offset=lane ? travel*std::midpoint(lane->minimum_offset,lane->maximum_offset) : 1.7;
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
    for(const auto f:knots)append_point(leg,sample(f),offset);
}
BusRouteLeg path_between(const RoadNetworkSource& roads,RoadPathCache& cache,Anchor a,Anchor b) {
    BusRouteLeg empty;
    if(!a.segment||!b.segment)return empty;
    // The graph includes partial first/last road segments, so stops can be
    // placed anywhere along a street, without inventing diagonal shortcuts.
    using State=std::pair<RoadSourceNodeId,RoadSegmentId>;
    struct Visit { double cost=1e30; State previous{}; };
    std::map<State,Visit> visited;
    using Queue=std::pair<double,State>;
    std::priority_queue<Queue,std::vector<Queue>,std::greater<Queue>> queue;
    const auto seed=[&](RoadSourceNodeId id,double cost){
        const State state{id,a.segment->id};
        visited[state]={cost,{}};queue.push({cost,state});
    };
    const auto alen=cache.path(*a.segment).length,blen=cache.path(*b.segment).length;
    const auto forward=[](const Anchor& stop){return stop.direction>=0;};
    const auto backward=[](const Anchor& stop){return stop.direction<=0 &&
        stop.segment->directionality==RoadDirectionality::TwoWay;};
    if(forward(a))seed(a.segment->to_node,(1-a.fraction)*alen);
    if(backward(a))seed(a.segment->from_node,a.fraction*alen);
    double best=1e30;State finish{};bool direct=false;
    if(a.segment==b.segment&&((b.fraction>a.fraction&&forward(a)&&forward(b))||
        (b.fraction<a.fraction&&backward(a)&&backward(b)))){
        best=std::abs(b.fraction-a.fraction)*alen;direct=true;
    }
    while(!queue.empty()){
        const auto [cost,state]=queue.top();queue.pop();if(cost>visited[state].cost||cost>best)continue;
        const auto [id,incoming]=state;
        const auto* node=roads.find_node(id);if(!node)continue;
        // A two-way dead end can be a terminus. At a junction, continue
        // around the block before coming back to the opposing boarding curb.
        const auto allows_turn=[&](RoadSegmentId outgoing){return outgoing!=incoming ||
            node->connected_segments.size()==1U || (a.direction==0 && b.direction==0);};
        double tail=1e30;
        if(allows_turn(b.segment->id)){
            if(id==b.segment->from_node && forward(b))tail=b.fraction*blen;
            if(id==b.segment->to_node && backward(b))tail=std::min(tail,(1-b.fraction)*blen);
        }
        if(cost+tail<best){best=cost+tail;finish=state;direct=false;}
        for(auto sid:node->connected_segments){
            if(!allows_turn(sid))continue;
            const auto* s=roads.find_segment(sid);if(!s||s->capacity<=0)continue;
            const int direction=s->from_node==id?1:-1;
            if(direction<0&&s->directionality==RoadDirectionality::OneWay)continue;
            if(!curb_lane(road_cross_section(*s,cache.bindings()),direction))continue;
            const State next{s->from_node==id?s->to_node:s->from_node,sid};
            const auto length=cache.path(*s).length;
            if(length<=1e-6)continue;
            const double next_cost=cost+length;
            auto& v=visited[next];if(next_cost<v.cost){v={next_cost,state};queue.push({next_cost,next});}
        }
    }
    BusRouteLeg leg;
    if(direct){append_segment(leg,cache,*a.segment,a.fraction,b.fraction);return leg;}
    if(!finish.first)return empty;
    struct Step{RoadSegmentId segment;RoadSourceNodeId from;};std::vector<Step> steps;
    auto root=finish;
    while(visited[root].previous.first){const auto previous=visited[root].previous;steps.push_back({root.second,previous.first});root=previous;}
    append_segment(leg,cache,*a.segment,a.fraction,root.first==a.segment->from_node?0:1);
    for(auto it=steps.rbegin();it!=steps.rend();++it){const auto* s=roads.find_segment(it->segment);const bool same_direction=s->from_node==it->from;append_segment(leg,cache,*s,same_direction?0:1,same_direction?1:0);}
    append_segment(leg,cache,*b.segment,finish.first==b.segment->from_node?0:1,b.fraction);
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
    const double lane_offset=std::lerp(a.lane_offset,b.lane_offset,t);
    p.x-=std::cos(heading)*lane_offset;p.z+=std::sin(heading)*lane_offset;
    p.y=std::isfinite(a.position.y)&&std::isfinite(b.position.y)?a.position.y+(b.position.y-a.position.y)*t:height(p.x,p.z);
    return p;
}
}

static BusRoute build_bus_route_cached(const RoadNetworkSource& roads,
    std::span<const RegionalTransportFacility> facilities,const BusLine& line,RoadPathCache& cache){
    BusRoute route;route.line_id=line.id;
    if(line.stops.size()<2)return route;
    std::vector<Anchor> stops;
    for(auto id:line.stops) {
        const auto it=std::find_if(facilities.begin(),facilities.end(),[&](const auto& f){
            return f.id==id && f.kind==RegionalTransportKind::BusStop && f.enabled;});
        if(it==facilities.end())return route;
        const auto& curb=it->bus_curb;
        const auto a=curb.segment ? anchor(roads,cache,{curb.center_x,0,curb.center_z},2.0,true,
            false,it->rotation,curb.segment) : anchor(roads,cache,it->position,24,true);
        if(!a.segment)return route;
        stops.push_back(a);
    }
    for(std::size_t i=0;i<stops.size();++i){auto leg=path_between(roads,cache,stops[i],stops[(i+1)%stops.size()]);if(leg.path.size()<2||leg.length<1)return route;
        route.length+=leg.length;route.seconds+=leg.length/bus_speed+dwell;route.legs.push_back(std::move(leg));}
    route.connected=true;return route;
}
BusRoute build_bus_route(const RoadNetworkSource& roads,std::span<const RegionalTransportFacility> facilities,
    const BusLine& line,std::span<const RoadSegmentCorridorBinding> bindings){
    RoadPathCache cache(roads,bindings);
    return build_bus_route_cached(roads,facilities,line,cache);
}
bool valid_regional_transport_state(const RegionalTransportState& s,std::string* error){
    const auto fail=[&](const char* m){if(error)*error=m;return false;};
    if(s.connections.size()>64||s.facilities.size()>4096||s.lines.size()>512)return fail("transport capacity exceeded");
    for(double v:{s.elapsed_seconds,s.passenger_journeys,s.external_arrivals,s.fares})if(!std::isfinite(v)||v<0)return fail("invalid transport accounting");
    std::unordered_set<std::uint64_t> ids;std::uint64_t largest=0;
    const auto valid_id=[&](std::uint64_t id){largest=std::max(largest,id);return id&&ids.insert(id).second;};
    for(const auto& p:s.connections)if(!valid_id(p.id)||!finite(p.position)||static_cast<unsigned>(p.kind)>3||p.name.size()>128)return fail("invalid outside connection");
    for(const auto& f:s.facilities) {
        if(!valid_id(f.id)||!finite(f.position)||!std::isfinite(f.rotation)||
            !valid_regional_transport_kind(f.kind)||f.name.empty()||f.name.size()>128)
            return fail("invalid transport facility");
        const auto& curb=f.bus_curb;
        if(!std::isfinite(curb.center_x)||!std::isfinite(curb.center_z)||curb.style>BusStopStyle::Shelter||
            ((curb.style==BusStopStyle::LegacyShelter)!=(curb.segment==0))||
            (curb.segment!=0 && f.kind!=RegionalTransportKind::BusStop))return fail("invalid bus stop curb");
    }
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
std::uint64_t RegionalTransport::add_line(std::string name,std::vector<std::uint64_t> stops,
    const RoadNetworkSource& roads,std::string* error,std::span<const RoadSegmentCorridorBinding> bindings){
    BusLine l{state_.next_id,std::move(name),std::move(stops)};
    auto candidate=state_;++candidate.next_id;candidate.lines.push_back(l);
    if(!valid_regional_transport_state(candidate,error))return 0;
    if(!build_bus_route(roads,state_.facilities,l,bindings).connected){if(error)*error="停留所を結ぶ往復経路がありません。停留所の進行方向と道路の接続を確認してください。";return 0;}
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
static bool fit_bus_stop(const RoadNetworkSource& roads,RoadPathCache& cache,const Anchor& hit,
    RegionalTransportFacility& stop,bool check_endpoint_clearance) {
    if(!hit.segment)return false;
    const double left_x=-hit.tangent_z,left_z=hit.tangent_x;
    const double side=(stop.position.x-hit.point.x)*left_x+(stop.position.z-hit.point.z)*left_z;
    // A one-way stop belongs on the left in Japan; for two-way streets keep
    // the side the player clicked, with the center defaulting to the left.
    const int sign=hit.direction!=0 ? hit.direction :
        (hit.segment->directionality==RoadDirectionality::OneWay || side>=0.0 ? 1 : -1);
    const auto& corridor=road_cross_section(*hit.segment,cache.bindings());
    const auto* lane=curb_lane(corridor,sign);
    if(!lane)return false;
    const auto extent=sign>0 ? corridor.right_extent : corridor.left_extent;
    double sidewalk_width=0;
    for(const auto& band:corridor.bands) {
        if(band.type!=corridor::CorridorElementType::Sidewalk)continue;
        const auto outside=sign>0 ? band.maximum_offset : -band.minimum_offset;
        if(std::abs(outside-extent)<.01)sidewalk_width=band.maximum_offset-band.minimum_offset;
    }
    constexpr double curb_clearance=.15, clear_walkway=1.2;
    const bool shelter=sidewalk_width>=bus_stop_shelter_width+clear_walkway+curb_clearance;
    const double offset=extent+(shelter?-bus_stop_shelter_width*.5-curb_clearance:bus_stop_pole_width*.5+curb_clearance);
    if(offset>24.0)return false;
    const auto length=cache.path(*hit.segment).length;
    // Keep the 10 m bus and boarding area clear of junction mouths and crosswalks.
    const auto endpoint_clearance=[&](RoadSourceNodeId id) {
        const auto* node=roads.find_node(id);
        return node && node->connected_segments.size()>1U ? std::max(8.0,extent+5.0) : 5.5;
    };
    if(check_endpoint_clearance && (hit.fraction*length<endpoint_clearance(hit.segment->from_node)||
        (1-hit.fraction)*length<endpoint_clearance(hit.segment->to_node)))return false;
    auto snapped=stop;
    snapped.position.x=hit.point.x+sign*left_x*offset;
    snapped.position.z=hit.point.z+sign*left_z*offset;
    snapped.rotation=std::atan2(sign*hit.tangent_x,sign*hit.tangent_z);
    snapped.bus_curb={hit.segment->id,hit.point.x,hit.point.z,shelter?BusStopStyle::Shelter:BusStopStyle::Pole};
    stop=std::move(snapped);
    return true;
}
bool RegionalTransport::snap_bus_stop(const RoadNetworkSource& roads,RegionalTransportFacility& stop,double radius,
    std::span<const RoadSegmentCorridorBinding> bindings) {
    RoadPathCache cache(roads,bindings);
    const auto hit=anchor(roads,cache,stop.position,radius,true,true);
    return fit_bus_stop(roads,cache,hit,stop,true);
}
bool RegionalTransport::rebind_bus_stops(const RoadNetworkSource& roads,
    std::span<const RoadSegmentCorridorBinding> bindings,const BusStopElevation& elevation) {
    RoadPathCache cache(roads,bindings);
    bool changed=false;
    for(auto& stop:state_.facilities) {
        const auto& curb=stop.bus_curb;
        if(curb.segment==0)continue;
        const auto hit=anchor(roads,cache,{curb.center_x,0,curb.center_z},2.0,true,false,stop.rotation,curb.segment);
        auto next=stop;
        if(!fit_bus_stop(roads,cache,hit,next,false))continue;
        if(elevation)next.position.y=elevation(next);
        if(next.bus_curb.segment==curb.segment && next.bus_curb.style==curb.style &&
            distance(next.position,stop.position)<1e-6 && std::abs(next.position.y-stop.position.y)<1e-6 &&
            std::abs(std::remainder(next.rotation-stop.rotation,2*std::numbers::pi))<1e-6)continue;
        stop=std::move(next);
        changed=true;
    }
    if(changed)++revision_;
    return changed;
}
bool RegionalTransport::on_road_split(const RoadNetworkSource& roads,RoadSegmentId old_segment,
    std::span<const RoadSegmentId> replacements,std::span<const RoadSegmentCorridorBinding> bindings) {
    if(old_segment==0 || replacements.empty())return false;
    RoadPathCache cache(roads,bindings);
    bool changed=false;
    for(auto& stop:state_.facilities) {
        if(stop.kind!=RegionalTransportKind::BusStop || stop.bus_curb.segment!=old_segment)continue;
        const TransportPoint curb_point{stop.bus_curb.center_x,0.0,stop.bus_curb.center_z};
        bool rebound=false;
        double best_offset=std::numeric_limits<double>::infinity();
        RegionalTransportFacility best_next=stop;
        for(const auto rep_id:replacements) {
            if(rep_id==0 || roads.find_segment(rep_id)==nullptr)continue;
            const auto hit=anchor(roads,cache,curb_point,24.0,true,false,stop.rotation,rep_id);
            if(!hit.segment || hit.segment->id!=rep_id)continue;
            auto candidate=stop;
            if(!fit_bus_stop(roads,cache,hit,candidate,false))continue;
            if(hit.offset<best_offset) {
                best_offset=hit.offset;
                best_next=std::move(candidate);
                rebound=true;
            }
        }
        if(rebound) {
            stop=std::move(best_next);
            changed=true;
        }
    }
    if(changed)++revision_;
    return changed;
}
std::size_t RegionalTransport::on_road_removed(RoadSegmentId segment_id) {
    if(segment_id==0)return 0U;
    std::vector<std::uint64_t> orphaned;
    for(const auto& f:state_.facilities) {
        if(f.kind==RegionalTransportKind::BusStop && f.bus_curb.segment==segment_id)
            orphaned.push_back(f.id);
    }
    for(const auto id:orphaned)(void)remove_facility(id);
    return orphaned.size();
}
double RegionalTransport::construction_cost(RegionalTransportKind kind) {
    switch (kind) {
    case RegionalTransportKind::BusStop: return 20.0;
    case RegionalTransportKind::Harbor: return 6000.0;
    case RegionalTransportKind::Airfield: return 18000.0;
    case RegionalTransportKind::CargoPort: return 26000.0;
    case RegionalTransportKind::RegionalAirport: return 54000.0;
    }
    return 0.0;
}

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

bool cargo_port_water_path(const RegionalTransportFacility& facility, TransportPoint outside,
    const TransportWaterQuery& water, TransportPoint* berth, double* departure_side) {
    if (!water || !finite(outside)) return false;
    auto dock = regional_local_point(facility, 0, cargo_port_berth_offset);
    dock.y = outside.y;
    if (!finite(dock)) return false;
    const auto wet = [&](double x, double z) {
        const auto level = water(x,z);
        return level && std::isfinite(*level) && std::abs(*level-outside.y)<=.5;
    };
    // Cargo hull is 76 m long by 15 m wide. Check the full berth and a
    // turning circle seaward of its middle before solving the channel.
    for (double x=-cargo_port_half_quay_length;x<=cargo_port_half_quay_length;x+=8)
        for (double z:{8.0,cargo_port_berth_offset,30.0}) {
            const auto p=regional_local_point(facility,x,z);
            if (!wet(p.x,p.z)) return false;
        }
    for (double radius:{18.0,39.0}) for (int i=0;i<16;++i) {
        const double angle=2*std::numbers::pi*i/16.0;
        const auto p=regional_local_point(facility,radius*std::sin(angle),
            cargo_port_berth_offset+22.0+radius*std::cos(angle));
        if (!wet(p.x,p.z)) return false;
    }
    const double c=std::cos(facility.rotation), s=std::sin(facility.rotation);
    const double relative=(outside.x-dock.x)*c-(outside.z-dock.z)*s;
    const double preferred=relative>=0 ? 1.0 : -1.0;
    for (const double side:{preferred,-preferred}) {
        const auto path=cargo_port_departure_path(facility,side,outside);
        const auto clear_leg = [&](TransportPoint a,TransportPoint b) {
            const double length=distance(a,b);
            if (!std::isfinite(length) || length<1.0 || length>4'000'000.0) return false;
            const double ux=(b.x-a.x)/length,uz=(b.z-a.z)/length;
            const auto samples=static_cast<std::uint32_t>(std::ceil(length/8.0));
            for (std::uint32_t i=0;i<=samples;++i) {
                const double center=length*i/samples;
                for (double along:{center-38.0,center,center+38.0})
                    for (double across:{-8.0,0.0,8.0})
                        if (!wet(a.x+along*ux-across*uz,a.z+along*uz+across*ux)) return false;
            }
            return true;
        };
        bool clear=true;
        for (std::size_t i=1;i<path.size();++i)
            if (!clear_leg(path[i-1],path[i])) { clear=false; break; }
        if (!clear) continue;
        if (berth) *berth=dock;
        if (departure_side) *departure_side=side;
        return true;
    }
    return false;
}

void RegionalTransport::refresh(const RoadNetworkSource& roads,std::span<const TransportCatchment> demand,
    const TransportHeight& height,const TransportWaterQuery& water,const OutsideRailAccess& rail_access,
    std::span<const RoadSegmentCorridorBinding> bindings){
    (void)height;
    if(road_stamp_!=roads.committed_change_stamp()||compiled_revision_!=revision_){
        RoadPathCache cache(roads,bindings);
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
        const auto kind=regional_is_seaport(f.kind)?OutsideConnectionKind::Sea:OutsideConnectionKind::Air;
        const OutsideConnection* outside=nullptr;
        TransportPoint water_entry{};
        double cargo_departure_side=0.0;
        const auto entrance=regional_road_entrance(f);
        const bool street_access=f.enabled&&road_access(roads,entrance.x,entrance.z,regional_road_access_radius(f.kind));
        if(street_access)for(const auto& p:state_.connections)if(p.kind==kind&&p.enabled &&
            (!outside||distance(f.position,p.position)<distance(f.position,outside->position))) {
            TransportPoint candidate{};
            double departure_side=0.0;
            if(f.kind==RegionalTransportKind::Harbor && !harbor_water_path(f.position,p.position,water,&candidate))continue;
            if(f.kind==RegionalTransportKind::CargoPort && !cargo_port_water_path(f,p.position,water,&candidate,&departure_side))continue;
            outside=&p;water_entry=candidate;cargo_departure_side=departure_side;
        }
        const bool accessible=outside!=nullptr;
        double expense=regional_is_seaport(f.kind)?8'000'000.0:25'000'000.0;
        if (f.kind==RegionalTransportKind::CargoPort) expense=21'000'000.0;
        if (f.kind==RegionalTransportKind::RegionalAirport) expense=68'000'000.0;
        services_.push_back({f.id,accessible,0.0,0.0,
            expense/yen_per_unit*(f.enabled?1.0:.25),0.0,outside?outside->id:0U,water_entry,cargo_departure_side});
    }
    const auto passenger_capacity=[](RegionalTransportKind kind) {
        if (kind==RegionalTransportKind::CargoPort) return 0.0;
        if (kind==RegionalTransportKind::RegionalAirport) return 310.0;
        return kind==RegionalTransportKind::Harbor ? 240.0 : 100.0;
    };
    double external_capacity=0.0;
    for(std::size_t i=first_external_service;i<services_.size();++i)if(services_[i].connected) {
        const auto* f=facility(services_[i].id);
        if(f)external_capacity+=passenger_capacity(f->kind);
    }
    if(external_capacity>0.0)for(std::size_t i=first_external_service;i<services_.size();++i) {
        auto& service=services_[i];if(!service.connected)continue;
        const auto* f=facility(service.id);if(!f)continue;
        const double capacity=passenger_capacity(f->kind);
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

namespace {
struct RegionalMotionLeg {
    TransportPoint from, to;
    double speed;
    double duration() const { return distance(from,to)/speed; }
};

std::optional<RegionalTransportVehicle> regional_airport_vehicle(const RegionalTransportFacility& airport,
    const OutsideConnection& outside,const RegionalTransportService& service,
    const TransportHeight& height,double elapsed) {
    const double s=std::sin(airport.rotation),c=std::cos(airport.rotation);
    const double side=(outside.position.x-airport.position.x)*s+(outside.position.z-airport.position.z)*c>=0.0?1.0:-1.0;
    const auto point=[&](double x,double z,double h=.1) {
        auto p=regional_local_point(airport,x,z);
        p.y+=h;
        return p;
    };
    const auto gate=point(regional_airport_gate_x,regional_airport_gate_z);
    const double turn=regional_airport_half_runway_length-25.0;
    const double lift=regional_airport_half_runway_length-110.0;
    const auto flight_join=point(0,(regional_airport_half_runway_length+500.0)*side,180.0);
    const std::array<RegionalMotionLeg,8> legs{{
        {gate,point(59,regional_airport_gate_z),4},
        {point(59,regional_airport_gate_z),point(regional_airport_taxiway_x,regional_airport_gate_z-16*side),5},
        {point(regional_airport_taxiway_x,regional_airport_gate_z-16*side),point(regional_airport_taxiway_x,-(turn-18)*side),10},
        {point(regional_airport_taxiway_x,-(turn-18)*side),point(25,-turn*side),7},
        {point(25,-turn*side),point(0,-turn*side),7},
        {point(0,-turn*side),point(0,lift*side),36},
        {point(0,lift*side),flight_join,70},
        {flight_join,outside.position,70},
    }};
    double duration=0;
    for (const auto& leg:legs) duration+=leg.duration();
    if (!std::isfinite(duration) || duration<=0.0) return std::nullopt;
    constexpr double gate_dwell=55.0;
    const double cycle=2*duration+gate_dwell;
    const double phase=std::fmod(elapsed+airport.id*17.0,cycle);
    if (!std::isfinite(phase)) return std::nullopt;
    const bool outbound=phase>=duration+gate_dwell;
    const bool stopped=phase>=duration && !outbound;
    double time=phase<duration ? duration-phase : outbound ? phase-duration-gate_dwell : 0.0;
    TransportPoint p=gate;
    double heading=airport.rotation+std::numbers::pi/2,speed=0;
    for (std::size_t i=0;i<legs.size() && !stopped;++i) {
        const auto& leg=legs[i];
        const double leg_time=leg.duration();
        if (leg_time<=1e-9 || (time>leg_time && i+1<legs.size())) { time-=leg_time; continue; }
        const double t=std::clamp(time/leg_time,0.0,1.0);
        const double vertical=i==6 ? t*t*(3.0-2.0*t) : t;
        p={std::lerp(leg.from.x,leg.to.x,t),std::lerp(leg.from.y,leg.to.y,vertical),
            std::lerp(leg.from.z,leg.to.z,t)};
        // Push back from the gate with the nose still facing the terminal.
        heading=std::atan2(leg.to.x-leg.from.x,leg.to.z-leg.from.z)+
            ((!outbound || i==0) ? std::numbers::pi : 0.0);
        speed=leg.speed;
        if (i>=6 && height) {
            const double clearance=i==6 ? 35.0*vertical : 35.0;
            for (double dx:{-13.0,0.0,13.0}) for (double dz:{-13.0,0.0,13.0}) {
                const double ground=height(p.x+dx,p.z+dz);
                if (std::isfinite(ground)) p.y=std::max(p.y,ground+clearance+.1);
            }
        }
        break;
    }
    if (!finite(p) || !std::isfinite(heading)) return std::nullopt;
    return RegionalTransportVehicle{airport.id<<8U,airport.id,airport.kind,p,heading,speed*3.6,
        std::min(48.0,service.passengers_per_hour*cycle/3600.0)};
}

RegionalTransportVehicle cargo_port_vehicle(const RegionalTransportFacility& port,
    const OutsideConnection& outside,const RegionalTransportService& service,double elapsed) {
    const auto path=cargo_port_departure_path(port,service.cargo_departure_side,outside.position);
    std::vector<RegionalMotionLeg> legs;
    legs.reserve(path.size()-1);
    double duration=0.0;
    for (std::size_t i=1;i<path.size();++i) {
        legs.push_back({path[i-1],path[i],i+1==path.size()?12.0:4.5});
        duration+=legs.back().duration();
    }
    constexpr double berth_dwell=95.0;
    constexpr double turning_duration=28.0;
    const double phase=std::fmod(elapsed+port.id*17.0,2*duration+berth_dwell+turning_duration);
    const bool outbound=phase>=duration+turning_duration+berth_dwell;
    const bool stopped=phase>=duration && !outbound;
    double time=phase<duration ? duration-phase :
        outbound ? phase-duration-turning_duration-berth_dwell : 0.0;
    for (const auto& leg:legs) {
        const double leg_time=leg.duration();
        if (time>leg_time && &leg!=&legs.back()) { time-=leg_time; continue; }
        const double t=std::clamp(time/leg_time,0.0,1.0);
        const double departure_heading=std::atan2(leg.to.x-leg.from.x,leg.to.z-leg.from.z);
        const double turn_phase=std::clamp((phase-duration)/turning_duration,0.0,1.0);
        const double heading=departure_heading+(stopped?std::numbers::pi*(1-turn_phase):outbound?0.0:std::numbers::pi);
        TransportPoint position{std::lerp(leg.from.x,leg.to.x,t),outside.position.y,std::lerp(leg.from.z,leg.to.z,t)};
        if(stopped && turn_phase>0.0 && turn_phase<1.0) {
            position=regional_local_point(port,0,cargo_port_berth_offset+22.0*std::sin(std::numbers::pi*turn_phase));
            position.y=outside.position.y;
        }
        return {port.id<<8U,port.id,port.kind,position,
            heading,stopped?0.0:leg.speed*3.6,0.0};
    }
    return {};
}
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
        if (f.kind==RegionalTransportKind::RegionalAirport) {
            if (auto vehicle=regional_airport_vehicle(f,*outside,*s,height,state_.elapsed_seconds))
                result.push_back(*vehicle);
            continue;
        }
        if (f.kind==RegionalTransportKind::CargoPort) {
            result.push_back(cargo_port_vehicle(f,*outside,*s,state_.elapsed_seconds));
            continue;
        }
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
