#pragma once
#include "engine/graphics/terrain_render.h"
#include "engine/graphics/virtual_material_cache.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <map>
#include <span>
#include <unordered_map>
#include <vector>

namespace metroplex::graphics::virtual_material_cache {
struct CoverageEdge { double x0,z0,x1,z1; };
struct SeamVertex {
    std::array<std::uint32_t,8> attributes{};
    std::uint8_t visual=0;
    bool operator==(const SeamVertex&) const = default;
};
struct Coverage {
    bool valid=false; BoundsXZ bounds{}; std::vector<CoverageEdge> boundary;
    std::array<std::vector<SeamVertex>,4> seams{};
    bool seams_valid=false;
};
namespace coverage_detail {
using Point=std::array<std::uint32_t,3>;
struct EdgeKey {Point a,b;bool operator==(const EdgeKey&) const = default;};
struct EdgeHash {std::size_t operator()(const EdgeKey& k) const noexcept {
    std::uint64_t h=1469598103934665603ULL;for(auto v:k.a)h=(h^v)*1099511628211ULL;
    for(auto v:k.b)h=(h^v)*1099511628211ULL;
    // Aligned FP32 terrain coordinates share many zero low bits. FNV alone
    // preserves those bits, putting entire grids in one MSVC hash bucket and
    // making coverage construction quadratic. Mix high bits into the bucket
    // bits as well; edge identity and the coverage proof remain unchanged.
    h^=h>>30U;h*=0xbf58476d1ce4e5b9ULL;
    h^=h>>27U;h*=0x94d049bb133111ebULL;
    h^=h>>31U;
    return static_cast<std::size_t>(h);
}};
struct EdgeState {unsigned count=0;int orientation=0;};
struct AxisEdge {double lo,hi,ylo,yhi;int direction;};
inline Point point(const TerrainRenderVertex& v) {
    Point p{};for(unsigned i=0;i<3;++i)p[i]=v.position[i]==0.F?0U:std::bit_cast<std::uint32_t>(v.position[i]);return p;
}
}
// All projected faces must have equal winding. Non-axis edges must pair
// exactly. Axis edges are split at all knots and cancel with opposite edges,
// including T-junctions whose heights agree. The only surviving boundary is
// one complete rectangle. Anything uncertain falls back to native material.
inline Coverage build_coverage(std::span<const TerrainRenderVertex> vertices,
    std::span<const std::uint32_t> indices,std::uint32_t land_index_count) {
    using namespace coverage_detail;
    Coverage out;
    if(!land_index_count || land_index_count>indices.size() || land_index_count%3U || indices.size()%3U)return out;
    std::unordered_map<EdgeKey,EdgeState,EdgeHash> diagonal;
    std::map<std::pair<bool,float>,std::vector<AxisEdge>> axis;
    std::map<std::pair<float,float>,float> heights;
    double xmin=INFINITY,zmin=INFINITY,xmax=-INFINITY,zmax=-INFINITY;
    int winding=0;
    for(std::uint32_t i=0;i<land_index_count;i+=3U) {
        const TerrainRenderVertex* v[3];Point pts[3];
        for(unsigned j=0;j<3;++j) {
            if(indices[i+j]>=vertices.size())return {};
            v[j]=&vertices[indices[i+j]];
            for(float f:v[j]->position)if(!std::isfinite(f))return {};
            const auto [it,inserted]=heights.emplace(std::pair{v[j]->position[0],v[j]->position[2]},v[j]->position[1]);
            if(!inserted && it->second!=v[j]->position[1])return {};
            pts[j]=point(*v[j]);
            xmin=std::min(xmin,double(v[j]->position[0]));xmax=std::max(xmax,double(v[j]->position[0]));
            zmin=std::min(zmin,double(v[j]->position[2]));zmax=std::max(zmax,double(v[j]->position[2]));
        }
        const double area=(double(v[1]->position[0])-v[0]->position[0])*(double(v[2]->position[2])-v[0]->position[2])-
            (double(v[1]->position[2])-v[0]->position[2])*(double(v[2]->position[0])-v[0]->position[0]);
        if(!std::isfinite(area)||area==0)return {};
        const int sign=area>0?1:-1;if(winding && sign!=winding)return {};winding=sign;
        for(unsigned j=0;j<3;++j) {
            const unsigned k=(j+1)%3;const auto* a=v[j];const auto* b=v[k];
            if(pts[j]==pts[k])return {};
            const bool vertical=a->position[0]==b->position[0];
            const bool horizontal=a->position[2]==b->position[2];
            if(vertical || horizontal) {
                if(vertical && horizontal)return {};
                const double u=vertical?a->position[2]:a->position[0];
                const double w=vertical?b->position[2]:b->position[0];
                const bool forward=u<w;
                axis[{vertical,vertical?a->position[0]:a->position[2]}].push_back(
                    {std::min(u,w),std::max(u,w),forward?a->position[1]:b->position[1],
                     forward?b->position[1]:a->position[1],forward?1:-1});
            } else {
                const bool forward=pts[j]<pts[k];
                const EdgeKey key{forward?pts[j]:pts[k],forward?pts[k]:pts[j]};
                auto& state=diagonal[key];++state.count;state.orientation+=forward?1:-1;
                if(state.count>2)return {};
            }
        }
    }
    for(const auto& [key,e]:diagonal) { (void)key;if(e.count!=2 || e.orientation!=0)return {}; }
    std::array<double,4> boundary_length{};
    for(const auto& [line,segments]:axis) {
        struct Event {double position;std::size_t index;bool add;};
        std::vector<Event> events;events.reserve(segments.size()*2);
        for(std::size_t i=0;i<segments.size();++i) {
            events.push_back({segments[i].lo,i,true});events.push_back({segments[i].hi,i,false});
        }
        std::sort(events.begin(),events.end(),[](const Event& a,const Event& b){return a.position<b.position;});
        std::vector<std::size_t> active;
        for(std::size_t i=0;i<events.size();) {
            const double lo=events[i].position;std::size_t end=i;
            while(end<events.size() && events[end].position==lo)++end;
            // Retire ending edges before starting edges at the same knot.
            for(std::size_t j=i;j<end;++j)if(!events[j].add) {
                const auto found=std::find(active.begin(),active.end(),events[j].index);
                if(found==active.end())return {};
                active.erase(found);
            }
            for(std::size_t j=i;j<end;++j)if(events[j].add)active.push_back(events[j].index);
            if(active.size()>2)return {};
            if(end==events.size()) {if(!active.empty())return {};break;}
            const double hi=events[end].position;
            if(!active.empty()) {
                const auto& first=segments[active[0]];
                if(active.size()==2) {
                    const auto& second=segments[active[1]];
                    if(first.direction+second.direction!=0)return {};
                    const auto height=[](const AxisEdge& e,double p){return e.ylo+(e.yhi-e.ylo)*((p-e.lo)/(e.hi-e.lo));};
                    if(height(first,lo)!=height(second,lo)||height(first,hi)!=height(second,hi))return {};
                } else {
                    const bool vertical=line.first;const double fixed=line.second;
                    int side=-1;
                    if(vertical && fixed==xmin)side=0;else if(vertical && fixed==xmax)side=1;
                    else if(!vertical && fixed==zmin)side=2;else if(!vertical && fixed==zmax)side=3;
                    if(side<0)return {};
                    boundary_length[side]+=hi-lo;
                    out.boundary.push_back(vertical?CoverageEdge{fixed,lo,fixed,hi}:CoverageEdge{lo,fixed,hi,fixed});
                }
            }
            i=end;
        }
    }
    if(xmin>=xmax || zmin>=zmax || boundary_length[0]!=zmax-zmin || boundary_length[1]!=zmax-zmin ||
       boundary_length[2]!=xmax-xmin || boundary_length[3]!=xmax-xmin)return {};
    out.bounds={xmin,zmin,xmax,zmax};out.valid=true;return out;
}
// Build exact border signatures from the same top-surface index prefix used
// for the coverage certificate. Missing or inconsistent attributes reject
// joining without affecting the ordinary single-owner certificate.
inline bool populate_seams(Coverage& coverage,std::span<const TerrainRenderVertex> vertices,
    std::span<const std::uint32_t> indices,std::uint32_t proof_count,
    std::span<const std::uint8_t> visual) {
    coverage.seams_valid=false;for(auto& seam:coverage.seams)seam.clear();
    if(!coverage.valid || proof_count>indices.size() || proof_count%3U ||
        visual.size()!=vertices.size())return false;
    std::array<std::map<double,SeamVertex>,4> ordered;
    for(std::uint32_t i=0;i<proof_count;++i) {
        if(indices[i]>=vertices.size())return false;
        const auto& v=vertices[indices[i]];
        const std::array<float,8> values{v.position[0],v.position[1],v.position[2],
            v.normal[0],v.normal[1],v.normal[2],v.water_depth,v.shore_distance};
        SeamVertex entry;entry.visual=visual[indices[i]];
        for(unsigned j=0;j<values.size();++j) {
            if(!std::isfinite(values[j]))return false;
            entry.attributes[j]=values[j]==0.F?0U:std::bit_cast<std::uint32_t>(values[j]);
        }
        const auto add=[&](unsigned side,double coordinate) {
            const auto [it,inserted]=ordered[side].emplace(coordinate,entry);
            return inserted || it->second==entry;
        };
        if(v.position[0]==coverage.bounds.min_x && !add(0,v.position[2]))return false;
        if(v.position[0]==coverage.bounds.max_x && !add(1,v.position[2]))return false;
        if(v.position[2]==coverage.bounds.min_z && !add(2,v.position[0]))return false;
        if(v.position[2]==coverage.bounds.max_z && !add(3,v.position[0]))return false;
    }
    for(unsigned side=0;side<4;++side) {
        if(ordered[side].size()<2)return false;
        for(const auto& [position,entry]:ordered[side]) { (void)position;coverage.seams[side].push_back(entry); }
    }
    coverage.seams_valid=true;return true;
}
inline bool seams_match(const Coverage& a,unsigned side_a,const Coverage& b,unsigned side_b) noexcept {
    if(!a.valid || !b.valid || !a.seams_valid || !b.seams_valid || side_a>=4 || side_b>=4 ||
        (side_a^1U)!=side_b)return false;
    if(side_a<2) {
        if((side_a==0?a.bounds.min_x:a.bounds.max_x)!=(side_b==0?b.bounds.min_x:b.bounds.max_x) ||
            a.bounds.min_z!=b.bounds.min_z || a.bounds.max_z!=b.bounds.max_z)return false;
    } else {
        if((side_a==2?a.bounds.min_z:a.bounds.max_z)!=(side_b==2?b.bounds.min_z:b.bounds.max_z) ||
            a.bounds.min_x!=b.bounds.min_x || a.bounds.max_x!=b.bounds.max_x)return false;
    }
    return a.seams[side_a]==b.seams[side_b];
}

inline bool coverage_supports(const Coverage& coverage,BoundsXZ b,double radius) noexcept {
    if(!coverage.valid || !std::isfinite(radius)||radius<0 ||
        !std::isfinite(b.min_x)||!std::isfinite(b.min_z)||!std::isfinite(b.max_x)||!std::isfinite(b.max_z)||
        b.min_x>b.max_x||b.min_z>b.max_z)return false;
    b.min_x-=radius;b.min_z-=radius;b.max_x+=radius;b.max_z+=radius;
    if(!std::isfinite(b.min_x)||!std::isfinite(b.min_z)||!std::isfinite(b.max_x)||!std::isfinite(b.max_z))return false;
    if(b.min_x<=coverage.bounds.min_x || b.min_z<=coverage.bounds.min_z ||
        b.max_x>=coverage.bounds.max_x || b.max_z>=coverage.bounds.max_z)return false;
    return true;
}
}
