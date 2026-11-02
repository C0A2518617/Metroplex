#include "engine/graphics/rail_cant.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <memory>
#include <numbers>
#include <unordered_set>

namespace metroplex::graphics {
namespace {
thread_local std::uint64_t profile_requests = 0U;
thread_local std::optional<double> capture_override;
struct Point { double s,x,z,speed,cant=0.; };
double ease(double t) { t=std::clamp(t,0.,1.); return t*t*(3.-2.*t); }
}
RailCantProfile::RailCantProfile(const rail::RailNetwork& network, std::optional<double> capture_cross_level) {
    using namespace rail;
    std::unordered_map<RailNodeId,const RailNode*> nodes;
    std::unordered_map<RailNodeId,std::vector<const RailEdge*>> incident;
    for(const auto& n:network.nodes()) nodes[n.id]=&n;
    for(const auto& e:network.edges()) if(e.enabled && nodes.contains(e.from) && nodes.contains(e.to)) {
        incident[e.from].push_back(&e); incident[e.to].push_back(&e);
    }
    const auto pass=[&](RailNodeId id) {
        const auto& es=incident[id];
        return es.size()==2 && !es[0]->station_internal && !es[1]->station_internal;
    };
    std::unordered_set<RailEdgeId> visited;
    const auto chain=[&](const RailEdge& seed,RailNodeId start) {
        struct Span { const RailEdge* e; bool forward; double start,end; };
        std::vector<Span> spans;
        std::vector<Point> points;
        auto current=&seed; auto node=start;
        double distance=0.;
        bool closed=false;
        while(current && !visited.contains(current->id)) {
            visited.insert(current->id);
            const bool forward=current->from==node;
            const auto next=forward?current->to:current->from;
            const auto& a=*nodes[node]; const auto& b=*nodes[next];
            const double length=std::hypot(b.x-a.x,b.z-a.z);
            if(!(length>1.e-6) || !std::isfinite(length)) break;
            const double speed=std::isfinite(current->maximum_speed_kmh)?
                std::clamp(current->maximum_speed_kmh,0.,rail_cant_design_speed_kmh):0.;
            if(points.empty()) points.push_back({0.,a.x,a.z,speed});
            else points.back().speed=std::min(points.back().speed,speed);
            const auto count=static_cast<unsigned>(std::clamp(std::ceil(length/rail_cant_sample_spacing),1.,65536.));
            for(unsigned j=1;j<=count;++j) {
                const double t=static_cast<double>(j)/count;
                points.push_back({distance+length*t,std::lerp(a.x,b.x,t),std::lerp(a.z,b.z,t),speed});
            }
            spans.push_back({current,forward,distance,distance+length});
            distance+=length;
            if(next==start) { closed=true; break; }
            if(!pass(next)) break;
            const auto& es=incident[next];
            current=es[0]->id==current->id?es[1]:es[0]; node=next;
        }
        if(points.size()<2) return;
        const auto point_at=[&](double s) {
            if(closed) { s=std::fmod(s,distance); if(s<0.)s+=distance; }
            s=std::clamp(s,0.,distance);
            const auto hi=std::lower_bound(points.begin(),points.end(),s,[](const Point& p,double v){return p.s<v;});
            if(hi==points.begin())return *hi;
            if(hi==points.end())return points.back();
            const auto& lo=*(hi-1);const double t=(s-lo.s)/(hi->s-lo.s);
            return Point{s,std::lerp(lo.x,hi->x,t),std::lerp(lo.z,hi->z,t),std::min(lo.speed,hi->speed)};
        };
        for(auto& p:points) {
            // A 24 m chord suppresses polygonal construction noise, while a
            // signed angle preserves mirrored curves and S-curve zeroes.
            const auto a=point_at(p.s-12.),b=point_at(p.s+12.);
            const double ax=p.x-a.x,az=p.z-a.z,bx=b.x-p.x,bz=b.z-p.z;
            const double la=std::hypot(ax,az),lb=std::hypot(bx,bz);
            const double angle=std::atan2(ax*bz-az*bx,ax*bx+az*bz);
            const double k=la>1.e-6&&lb>1.e-6?angle/((la+lb)*.5):0.;
            const double v=std::min({p.speed,a.speed,b.speed})/3.6;
            if (capture_cross_level) {
                // Smoothly enter and leave curves; a 150 m curve reaches the
                // requested cross-level without the operating-speed limit.
                p.cant=-std::copysign(*capture_cross_level * ease(std::abs(k)/.004), k);
            } else {
                const double radius=1./std::max(std::abs(k),1.e-9);
                const double radius_scale=ease((radius-rail::rail_minimum_curve_radius_metres)/
                    (rail_cant_full_radius_m-rail::rail_minimum_curve_radius_metres));
                const double cap=rail_cant_limit_m*radius_scale;
                p.cant=std::clamp(-rail_cant_visual_exaggeration*2.*rail_head_center_offset*std::sin(std::atan(v*v*k/9.80665)),
                    -cap,cap);
            }
            // Conservatively leave the full platform/boarding envelope level,
            // including legacy stations with no internal graph edges.
            for(const auto& st:network.stations()) {
                const double half=std::max(30.,rail_station_spec(st).platform_length*.5);
                if(std::hypot(p.x-st.x,p.z-st.z)<half+20.) { p.cant=0.; break; }
            }
            if(!closed && (p.s<20. || distance-p.s<20.)) p.cant=0.;
        }
        // Lipschitz envelopes only reduce requested cant: straight samples and
        // protected zeroes stay zero, with no wrong-way cant leaking into S bends.
        // Half the ramp budget per sign plus smoothstep's 1.5 derivative bound
        // keeps the combined signed cross-level ramp within rail_cant_ramp.
        const double rate=capture_cross_level ? *capture_cross_level/24. : rail_cant_ramp/3.;
        std::vector<double> positive,negative;
        for(const auto& p:points) { positive.push_back(std::max(0.,p.cant)); negative.push_back(std::max(0.,-p.cant)); }
        for(auto* values:{&positive,&negative}) {
            for(unsigned sweep=0;sweep<(closed?3U:1U);++sweep) {
                if(closed)values->front()=values->back()=std::min(values->front(),values->back());
                for(std::size_t i=1;i<points.size();++i)
                    (*values)[i]=std::min((*values)[i],(*values)[i-1]+rate*(points[i].s-points[i-1].s));
                for(std::size_t i=points.size()-1;i>0;--i)
                    (*values)[i-1]=std::min((*values)[i-1],(*values)[i]+rate*(points[i].s-points[i-1].s));
            }
        }
        for(std::size_t i=0;i<points.size();++i)points[i].cant=positive[i]-negative[i];
        for(const auto& span:spans) {
            const auto& a=*nodes[span.e->from];const auto& b=*nodes[span.e->to];
            RailCantEdge result{a.x,a.z,b.x-a.x,b.z-a.z,span.end-span.start,{},{},{}};
            const auto normal=[&](RailNodeId id) {
                double tx=result.dx/result.length,tz=result.dz/result.length;
                if(pass(id)) {
                    const auto& es=incident[id];const auto* other=es[0]->id==span.e->id?es[1]:es[0];
                    const auto& n=*nodes[other->from==id?other->to:other->from];
                    const auto& c=*nodes[id];
                    double ox=n.x-c.x,oz=n.z-c.z;const double len=std::hypot(ox,oz);
                    if(len>1.e-6) {
                        ox/=len;oz/=len;if(ox*tx+oz*tz<0.){ox=-ox;oz=-oz;}
                        const double dot=tx*(tx+ox)+tz*(tz+oz);
                        if(dot>1.) return std::array<double,2>{-(tz+oz)/dot,(tx+ox)/dot};
                    }
                }
                return std::array<double,2>{-tz,tx};
            };
            result.start_normal=normal(span.e->from);result.end_normal=normal(span.e->to);
            const auto begin=std::lower_bound(points.begin(),points.end(),span.start-1.e-7,[](const Point& p,double v){return p.s<v;});
            for(auto it=begin;it!=points.end() && it->s<=span.end+1.e-7;++it) {
                const auto& p=*it;
                const double t=std::clamp((p.s-span.start)/result.length,0.,1.);
                result.samples.push_back({span.forward?t:1.-t,span.forward?p.cant:-p.cant});
            }
            if(!span.forward)std::reverse(result.samples.begin(),result.samples.end());
            edges_.emplace(span.e->id,std::move(result));
        }
    };
    for(const auto& e:network.edges()) if(e.enabled&&!e.station_internal&&!visited.contains(e.id)&&nodes.contains(e.from)&&nodes.contains(e.to)) {
        if(!pass(e.from))chain(e,e.from);else if(!pass(e.to))chain(e,e.to);
    }
    for(const auto& e:network.edges()) if(e.enabled&&!e.station_internal&&!visited.contains(e.id)&&nodes.contains(e.from)&&nodes.contains(e.to))chain(e,e.from);
}
const RailCantEdge* RailCantProfile::edge(rail::RailEdgeId id) const {
    const auto i=edges_.find(id);return i==edges_.end()?nullptr:&i->second;
}
double RailCantProfile::cross_level(rail::RailEdgeId id,double fraction) const {
    const auto* e=edge(id);if(!e||e->samples.empty())return 0.;
    const auto hi=std::lower_bound(e->samples.begin(),e->samples.end(),fraction,
        [](const RailCantSample& p,double v){return p.fraction<v;});
    if(hi==e->samples.begin())return hi->cross_level;
    if(hi==e->samples.end())return e->samples.back().cross_level;
    const auto& lo=*(hi-1);
    return std::lerp(lo.cross_level,hi->cross_level,ease((fraction-lo.fraction)/(hi->fraction-lo.fraction)));
}
void set_rail_cant_capture_override(std::optional<double> cross_level) { capture_override=cross_level; }
std::uint64_t rail_cant_profile_requests() noexcept { return profile_requests; }
const RailCantProfile& rail_cant_profile(const rail::RailNetwork& network) {
    ++profile_requests;
    std::uint64_t hash=1469598103934665603ULL;
    const auto mix=[&](std::uint64_t v){hash=(hash^v)*1099511628211ULL;};
    const auto number=[&](double v){mix(std::bit_cast<std::uint64_t>(v));};
    for(const auto& n:network.nodes()){mix(n.id);number(n.x);number(n.z);number(n.elevation);}
    for(const auto& e:network.edges()){mix(e.id);mix(e.from);mix(e.to);mix(e.enabled);mix(e.station_internal);number(e.maximum_speed_kmh);}
    for(const auto& s:network.stations()){mix(s.id);number(s.x);number(s.z);number(rail::rail_station_spec(s).platform_length);}
    mix(capture_override.has_value() ? 1U : 0U);
    if (capture_override) number(*capture_override);
    thread_local std::uint64_t last=0;
    thread_local std::unique_ptr<RailCantProfile> cached;
    if(!cached||last!=hash){cached=std::make_unique<RailCantProfile>(network,capture_override);last=hash;}
    return *cached;
}
}
