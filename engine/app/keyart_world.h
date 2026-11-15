#pragma once

#include "engine/assets/growable_buildings.h"
#include "engine/assets/procgen/procgen_contract.h"
#include "engine/building/parcel_building.h"
#include "engine/corridor/corridor_save.h"
#include "engine/graphics/parcel_life_dressing.h"
#include "engine/graphics/parcel_ground_plan.h"
#include "engine/graphics/broadleaf_tree.h"
#include "engine/graphics/metro_view.h"
#include "engine/terrain/terrain_material.h"
#include "engine/graphics/pedestrian_geometry.h"
#include "engine/graphics/road_activity.h"
#include "engine/graphics/regional_transport_render.h"
#include "engine/graphics/utility_facility_render.h"
#include "engine/rail/rail_network.h"
#include "engine/rail/rail_vehicle_runtime.h"
#include "engine/rail/station_builder.h"
#include "engine/transport/regional_transport.h"
#include "engine/world/placed_props.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <limits>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace metroplex::app::keyart {
inline constexpr double pi = 3.14159265358979323846;
inline constexpr std::uint64_t seed = 0x4b455941525431ULL;
using Point = transport::RoadGeometryPoint;
using Footprint = building::ParcelFootprint;
// All metres. North is +Z. The town extends into the side/near frame margins;
// the northern/western apron carries the wooded ridges behind it.
inline constexpr Footprint school{565, 642, 126, 108, 0};
inline constexpr Footprint grove{730, 650, 128, 140, 0};
inline constexpr Footprint park{690, 444, 56, 52, 0};
inline constexpr Footprint parking{619, 432, 48, 30, 0};
// 24.5 m road centreline + two 3.75 m half widths = 32 m outside diameter.
inline constexpr Footprint rotary{500, 361, 32, 32, 0};
inline constexpr double station_x=503, station_z=334;
inline constexpr Footprint station_site{station_x,station_z,36,25,.178092938};
inline constexpr Footprint bus_bay{483,361,8,17,0};
inline constexpr std::array<Footprint,3> apartments{{
    {593, 477, 18, 16, -.10}, {790, 506, 24, 21, .13}, {380, 529, 18, 18, -.08}}};
inline constexpr std::array reserved{school,grove,park,parking,rotary,station_site,bus_bay,
    apartments[0],apartments[1],apartments[2]};

struct Street { std::vector<Point> knots; bool shops = false; };
// Street runs change alignment at authored knots. Side streets deliberately
// stop short, bend and meet the continuous spines at T junctions.
inline const std::vector<Street>& streets() {
    static const std::vector<Street> data{
        {{{500,373.25},{476,440},{443,500},{414,557},{391,620},{368,690},{344,767},{326,846}},true},
        {{{90,400},{180,410},{267,422},{369,432},{476,440},{563,458},{640,468},{722,477},{810,488},{920,508}}},
        {{{80,514},{177,512},{263,522},{356,516},{443,500},{535,524},{615,540},{702,550},{803,554},{932,569}}},
        {{{90,603},{172,606},{263,612},{340,596},{414,557}}},
        {{{391,620},{451,712},{544,722},{632,739},{724,754},{810,767},{916,790}}},
        {{{100,730},{181,740},{269,725},{368,690}}},
        {{{344,767},{429,792},{523,803},{619,821},{722,841},{820,850},{940,872}}},
        {{{180,410},{177,512},{172,606},{181,740}}},
        {{{267,422},{263,522},{263,612},{269,725}}},
        {{{640,468},{615,540},{641,584},{650,643},{632,739},{619,821}}},
        {{{810,488},{803,554},{807,630},{810,699},{810,767},{820,850}}},
        // Intermediate narrow lanes fill the deep blocks without long four-way axes.
        {{{177,460},{264,467},{354,476},{456,475}}},
        {{{88,458},{177,460}}}, {{{264,467},{267,422}}},
        {{{177,562},{264,565},{344,560},{429,528}}}, {{{93,559},{177,562}}},
        {{{264,565},{263,522}}}, {{{172,651},{263,658},{356,644},{391,620}}},
        {{{91,651},{172,651}}}, {{{263,658},{263,612}}},
        {{{172,695},{263,696},{378,657}}}, {{{172,695},{172,651}}},
        {{{181,782},{265,777},{344,767}}}, {{{94,776},{181,782}}},
        {{{181,782},{181,740}}}, {{{91,823},{178,826},{261,828},{326,846}}},
        {{{178,826},{181,782}}},
        {{{535,524},{540,487},{570,410},{552,378},{512.25,361}}},
        {{{566,486},{640,504},{722,520},{803,554}}}, {{{722,520},{722,477}}},
        {{{702,550},{691,586}}}, {{{803,554},{878,606},{929,627}}},
        {{{810,699},{891,704},{937,733}}},
        {{{451,712},{453,757},{523,764},{632,782},{724,797},{817,807},{926,831}}},
        {{{523,764},{523,803}}}, {{{724,797},{724,754}}},
        // Near-side neighbourhood, kept south of the rail corridor.
        {{{90,177},{183,185},{276,197},{374,213},{465,231},{564,245},{662,265},{766,281},{919,307}}},
        {{{183,185},{186,134},{276,145},{374,159},{465,174},{562,191},{666,210},{766,226},{923,253}}},
        {{{276,145},{276,197}}}, {{{465,174},{465,231}}}, {{{666,210},{662,265}}},
        {{{564,245},{562,191},{570,124}}}, {{{810,488},{877,455},{939,441}}},
        // The former station/rotary void is an inhabited street, not a lawn.
        {{{90,343},{180,350},{277,363},{378,379},{450,390},{476,440}}},
        {{{180,350},{180,410}}}, {{{277,363},{267,422}}},
        {{{378,379},{369,432}}},
        {{{552,378},{630,391},{721,407},{811,423},{939,441}}},
        {{{721,407},{722,477}}},
        // Short lanes supply back lots and frame the school and shrine.
        {{{615,540},{563,563},{489,561},{443,500}}},
        {{{641,584},{683,580},{748,578},{807,630}}},
        {{{650,643},{650,699},{724,717},{810,699}}},
        {{{90,891},{178,887},{260,885},{326,846},{429,884},{523,899},{619,915},{722,932},{940,957}}},
        {{{178,887},{178,826}}}, {{{523,899},{523,803}}},
        {{{92,126},{186,134}}},
        {{{90,235},{183,247},{276,259},{374,276},{465,290},{564,306},{662,324},{766,341},{923,369}}},
        {{{183,247},{183,185}}}, {{{374,276},{374,213}}},
        {{{766,341},{766,281}}},
        // Continue the town through both side margins of the shallow camera.
        // Split at the railway so no decorative road crosses a running track.
        {{{-90,286},{0,304},{90,343}}},
        {{{-90,286},{-84,458},{-97,603},{-83,730},{-90,891},{-76,952}}},
        {{{0,304},{4,458},{-7,603},{6,730},{0,891},{12,949}}},
        {{{-84,458},{4,458},{88,458}}}, {{{-97,603},{-7,603},{90,603}}},
        {{{-83,730},{6,730},{100,730}}}, {{{-90,891},{0,891},{90,891}}},
        {{{939,441},{1032,477},{1110,493}}},
        {{{1032,477},{1020,600},{1034,730},{1023,850},{1040,954}}},
        {{{1110,493},{1101,627},{1118,790},{1100,955}}},
        {{{932,569},{1020,600},{1101,627}}},
        {{{916,790},{1025,790},{1118,790}}},
        {{{940,957},{1040,954},{1100,955}}},
        {{{-90,130},{0,149},{90,177}}},
        {{{923,253},{1030,277},{1110,298}}},
    };
    return data;
}
inline std::uint64_t hash(std::uint64_t n) {
    n += seed; n = (n^(n>>30))*0xbf58476d1ce4e5b9ULL;
    n = (n^(n>>27))*0x94d049bb133111ebULL; return n^(n>>31);
}
inline double random(std::uint64_t n) { return double(hash(n)>>11)*0x1.0p-53; }
inline double rail_z(double x) { return station_z + (x-station_x)*.18; }
inline Point bezier(const transport::RoadCubicBezier& c, double t) {
    const double u=1-t;
    return {u*u*u*c.p0.x+3*u*u*t*c.p1.x+3*u*t*t*c.p2.x+t*t*t*c.p3.x,
        u*u*u*c.p0.y+3*u*u*t*c.p1.y+3*u*t*t*c.p2.y+t*t*t*c.p3.y};
}
// The planar street graph is also the authority for land subdivision. Virtual
// edges close the town, railway and public sites but never become roads.
struct LandEdge {
    Point a,b; bool shop=false,alley=false,road=true; transport::RoadSegmentId id=0;
    bool private_drive=false; double drive_spacing=0;
};
struct Block { std::vector<Point> points; std::vector<std::size_t> edges; double area=0; };
struct LandGraph { std::vector<LandEdge> edges; std::vector<Block> blocks; };
inline double cross(Point a,Point b) { return a.x*b.y-a.y*b.x; }
inline Point minus(Point a,Point b) { return {a.x-b.x,a.y-b.y}; }
inline Point along(Point a,Point b,double t) { return {a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t}; }
inline bool inside(const Block& block,Point p) {
    bool result=false;
    for(std::size_t i=0,j=block.points.size()-1;i<block.points.size();j=i++) {
        const auto a=block.points[i],b=block.points[j];
        if((a.y>p.y)!=(b.y>p.y) && p.x<(b.x-a.x)*(p.y-a.y)/(b.y-a.y)+a.x)result=!result;
    }
    return result;
}
inline LandGraph planar_graph(const std::vector<LandEdge>& source) {
    LandGraph graph;
    std::vector<std::vector<double>> cuts(source.size(),{0.,1.});
    for(std::size_t i=0;i<source.size();++i)for(std::size_t j=i+1;j<source.size();++j) {
        const auto u=minus(source[i].b,source[i].a),v=minus(source[j].b,source[j].a);
        const auto w=minus(source[j].a,source[i].a);const double d=cross(u,v);
        if(std::abs(d)<1e-8)continue;
        const double t=cross(w,v)/d,q=cross(w,u)/d;
        if(t>=-1e-7 && t<=1+1e-7 && q>=-1e-7 && q<=1+1e-7) {
            cuts[i].push_back(std::clamp(t,0.,1.));cuts[j].push_back(std::clamp(q,0.,1.));
        }
    }
    std::vector<Point> nodes;
    std::vector<std::array<std::size_t,2>> ends;
    const auto node=[&](Point p) {
        for(std::size_t i=0;i<nodes.size();++i)if(std::hypot(p.x-nodes[i].x,p.y-nodes[i].y)<.001)return i;
        nodes.push_back(p);return nodes.size()-1;
    };
    for(std::size_t i=0;i<source.size();++i) {
        auto& ts=cuts[i];std::sort(ts.begin(),ts.end());
        for(std::size_t k=1;k<ts.size();++k) {
            auto e=source[i];e.a=along(e.a,e.b,ts[k-1]);e.b=along(source[i].a,source[i].b,ts[k]);
            if(std::hypot(e.b.x-e.a.x,e.b.y-e.a.y)<.02)continue;
            const auto a=node(e.a),b=node(e.b);
            if(std::any_of(ends.begin(),ends.end(),[&](auto pair){return (pair[0]==a&&pair[1]==b)||(pair[0]==b&&pair[1]==a);}))continue;
            graph.edges.push_back(e);ends.push_back({a,b});
        }
    }
    std::vector<std::vector<std::size_t>> outgoing(nodes.size());
    for(std::size_t i=0;i<ends.size();++i) {
        outgoing[ends[i][0]].push_back(i*2);outgoing[ends[i][1]].push_back(i*2+1);
    }
    const auto from=[&](std::size_t h){return ends[h/2][h%2];};
    const auto to=[&](std::size_t h){return ends[h/2][1-h%2];};
    for(auto& list:outgoing)std::sort(list.begin(),list.end(),[&](auto a,auto b) {
        const auto p=minus(nodes[to(a)],nodes[from(a)]),q=minus(nodes[to(b)],nodes[from(b)]);
        return std::atan2(p.y,p.x)<std::atan2(q.y,q.x);
    });
    std::vector<bool> visited(ends.size()*2);
    for(std::size_t first=0;first<visited.size();++first) {
        if(visited[first])continue;
        Block block;auto h=first;
        do {
            if(visited[h])break;
            visited[h]=true;block.points.push_back(nodes[from(h)]);block.edges.push_back(h/2);
            const auto& list=outgoing[to(h)];const auto it=std::find(list.begin(),list.end(),h^1);
            h=list[(std::size_t(it-list.begin())+list.size()-1)%list.size()];
        }while(h!=first);
        for(std::size_t i=0;i<block.points.size();++i)block.area+=cross(block.points[i],block.points[(i+1)%block.points.size()])*.5;
        if(h==first && block.area>30)graph.blocks.push_back(std::move(block));
    }
    return graph;
}
struct LandPlan;
struct Layout {
    transport::RoadNetworkSource roads;
    std::vector<bool> shops,alleys,private_drives;
    LandGraph land;
    graphics::parcel_ground::Plan::Bins road_clearance_bins;
    std::shared_ptr<const LandPlan> parcels;
};
inline bool station_core(double x,double z) { return std::hypot(x-500,z-361)<150; }
inline Point block_center(const Block& block) {
    Point center{};
    for(std::size_t i=0;i<block.points.size();++i) {
        const auto a=block.points[i],b=block.points[(i+1)%block.points.size()];
        const double weight=cross(a,b)/(6*block.area);
        center.x+=(a.x+b.x)*weight;center.y+=(a.y+b.y)*weight;
    }
    return center;
}
inline bool farm_block(const Block& block,std::size_t index) {
    const auto p=block_center(block);
    return !station_core(p.x,p.y) && (p.x<310 || p.x>780 || p.y>760 || p.y<240) && hash(index+750000)%100<19;
}
inline double half_width(const LandEdge& e) { return e.road?(e.shop?3.75:e.private_drive?2.:e.alley?1.4:2.3):0.; }
inline LandGraph make_land_graph() {
    std::vector<LandEdge> edges;
    for(const auto& street:streets())for(std::size_t i=1;i<street.knots.size();++i)
        edges.push_back({street.knots[i-1],street.knots[i],street.shops});
    // Authored lane mouths were approximate points on a curved spine. Snap
    // every occurrence of a mouth together before extracting straight faces.
    for(std::size_t ei=0;ei<edges.size();++ei)for(unsigned end=0;end<2;++end) {
        const auto p=end?edges[ei].b:edges[ei].a;Point nearest=p;double best=4.99;
        for(std::size_t j=0;j<edges.size();++j)if(j!=ei) {
            const auto d=minus(edges[j].b,edges[j].a);const double l2=d.x*d.x+d.y*d.y;
            const double t=((p.x-edges[j].a.x)*d.x+(p.y-edges[j].a.y)*d.y)/l2;
            if(t<=.03 || t>=.97)continue;
            const auto q=along(edges[j].a,edges[j].b,t);const double gap=std::hypot(q.x-p.x,q.y-p.y);
            if(gap>.001 && gap<best){best=gap;nearest=q;}
        }
        if(best<4.99)for(auto& e:edges)for(auto* q:{&e.a,&e.b})
            if(std::hypot(q->x-p.x,q->y-p.y)<.001)*q=nearest;
    }
    // Close the graph at the actual frame margins and both sides of the
    // 22 m railway reservation. Adjacent homes can meet its fence directly.
    const std::array<Point,4> border{{{-140,85},{1140,85},{1140,965},{-140,965}}};
    for(unsigned i=0;i<4;++i)edges.push_back({border[i],border[(i+1)%4],false,false,false});
    for(double offset:{-11.,11.})edges.push_back({{-140,rail_z(-140)+offset},{1140,rail_z(1140)+offset},false,false,false});
    for(const auto& f:reserved) {
        const double c=std::cos(f.rotation),s=std::sin(f.rotation);
        std::array<Point,4> ps{};unsigned j=0;
        for(const auto p:std::array<Point,4>{{{-1,-1},{1,-1},{1,1},{-1,1}}})
            ps[j++]={f.center_x+p.x*f.width*.5*c-p.y*f.depth*.5*s,f.center_z+p.x*f.width*.5*s+p.y*f.depth*.5*c};
        for(unsigned i=0;i<4;++i)edges.push_back({ps[i],ps[(i+1)%4],false,false,false});
    }
    // T junctions subdivide the old deep blocks. Each cut follows that block's
    // longest street, with independent positions so neighbouring cuts do not
    // continue into four-way grid axes. Large public sites remain uncut.
    for(unsigned pass=0;pass<5;++pass) {
        const auto graph=planar_graph(edges);bool added=false;
        for(std::size_t bi=0;bi<graph.blocks.size();++bi) {
            const auto& block=graph.blocks[bi];
            std::size_t longest=0;double length=0;
            for(std::size_t i=0;i<block.points.size();++i) {
                const auto d=minus(block.points[(i+1)%block.points.size()],block.points[i]);
                const double l=std::hypot(d.x,d.y);if(l>length){length=l;longest=i;}
            }
            if(length<1)continue;
            const auto a=block.points[longest],b=block.points[(longest+1)%block.points.size()];
            const Point u{(b.x-a.x)/length,(b.y-a.y)/length},v{-u.y,u.x};
            double lo=1e9,hi=-1e9,bottom=lo,top=hi;
            for(auto p:block.points) {
                const double x=p.x*u.x+p.y*u.y,z=p.x*v.x+p.y*v.y;
                lo=std::min(lo,x);hi=std::max(hi,x);bottom=std::min(bottom,z);top=std::max(top,z);
            }
            if(std::max(hi-lo,top-bottom)<=70 || block.area<1600)continue;
            const bool across=hi-lo>=top-bottom;
            const Point normal=across?u:v,dir=across?v:u;
            const double low=across?lo:bottom,high=across?hi:top;
            for(unsigned attempt=0;attempt<3;++attempt) {
                const double cut=low+(high-low)*(.44+.12*random(720000+pass*10000+bi*13+attempt));
                std::vector<double> hits;
                for(std::size_t i=0;i<block.points.size();++i) {
                    const auto p=block.points[i],q=block.points[(i+1)%block.points.size()];
                    const double pa=p.x*normal.x+p.y*normal.y-cut,qa=q.x*normal.x+q.y*normal.y-cut;
                    if((pa<0)==(qa<0))continue;
                    const auto hit=along(p,q,pa/(pa-qa));hits.push_back(hit.x*dir.x+hit.y*dir.y);
                }
                std::sort(hits.begin(),hits.end());bool accepted=false;
                for(std::size_t i=1;i<hits.size();i+=2) {
                    const Point p{normal.x*cut+dir.x*hits[i-1],normal.y*cut+dir.y*hits[i-1]},
                        q{normal.x*cut+dir.x*hits[i],normal.y*cut+dir.y*hits[i]};
                    if(std::hypot(q.x-p.x,q.y-p.y)<22)continue;
                    bool blocked=false;
                    for(const auto& r:reserved)blocked=blocked||building::parcel_footprint_intersects_segment(r,p.x,p.y,q.x,q.y,3.);
                    const auto mid=along(p,q,.5);
                    if(blocked || std::abs(mid.y-rail_z(mid.x))<14)continue;
                    const bool alley=hash(730000+bi+pass*1000)%3==0;
                    edges.push_back({p,q,false,alley});added=accepted=true;
                }
                if(accepted)break;
            }
        }
        if(!added)break;
    }
    // Position-designated access streets: one entrance side per deep block,
    // 4 m carriageways ending inside it. Never connect two opposite streets.
    // Keep them distinct from the existing 2.8 m alleys and from ownership.
    auto graph=planar_graph(edges);
    for(std::size_t bi=0;bi<graph.blocks.size();++bi) {
        const auto& block=graph.blocks[bi];if(block.area<1000 || farm_block(block,bi))continue;
        std::vector<std::size_t> order(block.edges.size());
        for(std::size_t i=0;i<order.size();++i)order[i]=i;
        const auto length=[&](std::size_t i){const auto d=minus(block.points[(i+1)%block.points.size()],block.points[i]);return std::hypot(d.x,d.y);};
        std::stable_sort(order.begin(),order.end(),[&](auto i,auto j){return length(i)>length(j);});
        for(auto i:order) {
            const auto& edge=graph.edges[block.edges[i]];if(!edge.road)continue;
            const auto a=block.points[i],b=block.points[(i+1)%block.points.size()];const double l=length(i);
            if(l<30)continue;
            const Point u{(b.x-a.x)/l,(b.y-a.y)/l},v{-u.y,u.x};
            const double spacing=25+10*random(bi+740000);
            const unsigned count=1+unsigned((l-28)/spacing);
            // Opposite blocks must not choose an identical midpoint and turn
            // two intended T mouths into a four-way crossing.
            const double start=(l-(count-1)*spacing)*.5+(random(bi+740100)-.5)*6;
            bool added=false;
            for(unsigned slot=0;slot<count;++slot) {
                const auto p=along(a,b,(start+slot*spacing)/l);double depth=1000;
                // Sample a full pair of lots, not just the centreline: tapered
                // corners must not send a drive through a school or railway.
                for(double side:{-11.,0.,11.}) {
                    const Point origin{p.x+u.x*side,p.y+u.y*side};
                    for(std::size_t j=0;j<block.points.size();++j)if(j!=i) {
                        const auto c=block.points[j],d=minus(block.points[(j+1)%block.points.size()],c),w=minus(c,origin);
                        const double den=cross(v,d);if(std::abs(den)<1e-8)continue;
                        const double t=cross(w,d)/den,s=cross(w,v)/den;
                        if(t>.01 && s>=0 && s<=1)depth=std::min(depth,t-half_width(graph.edges[block.edges[j]]));
                    }
                }
                if(depth<=35 || depth==1000)continue;
                const double run=std::clamp(depth-9.,20.,45.);
                const Point q{p.x+v.x*run,p.y+v.y*run};
                if(!inside(block,q))continue;
                bool blocked=false;
                for(const auto& r:reserved)blocked=blocked||building::parcel_footprint_intersects_segment(r,p.x,p.y,q.x,q.y,2.2);
                if(blocked || std::abs(q.y-rail_z(q.x))<13.2)continue;
                edges.push_back({p,q,false,false,true,0,true,spacing});added=true;
            }
            if(added)break;
        }
    }
    return planar_graph(edges);
}
inline Layout build_layout(LandGraph land=make_land_graph()) {
    Layout result;
    result.land=std::move(land);
    const auto node = [&](Point p) {
        for(const auto& n:result.roads.nodes()) if(std::hypot(n.position.x-p.x,n.position.y-p.y)<.01) return n.id;
        const auto id=result.roads.next_node_id();
        if(!result.roads.add_node({id,{p.x,p.y},{}})) throw std::runtime_error("Keyart road node");
        return id;
    };
    const auto span = [&](Point a,Point b,Point ca,Point cb,bool shops,bool alley=false,bool private_drive=false) {
        const auto first=node(a),last=node(b);
        transport::RoadSourceSegment s{result.roads.next_segment_id(),first,last,transport::RoadProfile::Local};
        s.curve=transport::RoadCubicBezier{a,ca,cb,b};
        if(!result.roads.add_segment(std::move(s))) throw std::runtime_error("Keyart road span");
        result.shops.push_back(shops);
        result.alleys.push_back(alley);
        result.private_drives.push_back(private_drive);
    };
    for(auto& e:result.land.edges)if(e.road) {
        span(e.a,e.b,along(e.a,e.b,1./3),along(e.a,e.b,2./3),e.shop,e.alley,e.private_drive);
        e.id=result.roads.segments().back().id;
    }
    // Four exact circular quadrants. The northern vertex joins the shops.
    constexpr double k=.5522847498307936,rx=12.25,rz=12.25;
    const Point c{500,361};
    span({c.x+rx,c.y},{c.x,c.y+rz},{c.x+rx,c.y+k*rz},{c.x+k*rx,c.y+rz},true);
    span({c.x,c.y+rz},{c.x-rx,c.y},{c.x-k*rx,c.y+rz},{c.x-rx,c.y+k*rz},true);
    span({c.x-rx,c.y},{c.x,c.y-rz},{c.x-rx,c.y-k*rz},{c.x-k*rx,c.y-rz},true);
    span({c.x,c.y-rz},{c.x+rx,c.y},{c.x+k*rx,c.y-rz},{c.x+rx,c.y-k*rz},true);
    std::string error;
    if(!result.roads.validate(&error)) throw std::runtime_error("Keyart roads: "+error);
    for(std::size_t i=0;i<result.roads.segments().size();++i) {
        const auto& curve=*result.roads.segments()[i].curve;
        result.road_clearance_bins.add({std::min({curve.p0.x,curve.p1.x,curve.p2.x,curve.p3.x})-4,
            std::min({curve.p0.y,curve.p1.y,curve.p2.y,curve.p3.y})-4},
            {std::max({curve.p0.x,curve.p1.x,curve.p2.x,curve.p3.x})+4,
            std::max({curve.p0.y,curve.p1.y,curve.p2.y,curve.p3.y})+4},i);
    }
    return result;
}
inline const Layout& make_layout();
inline auto definition_modes_for_alley() {
    for(const auto& e:corridor::built_in_corridor_definition(corridor::BuiltInCorridorPreset::JapaneseOneLane).elements)
        if(e.type==corridor::CorridorElementType::VehicleLane)
            return e.allowed_modes|corridor::CorridorMode::Pedestrian|corridor::CorridorMode::Bicycle;
    return corridor::CorridorMode::GeneralVehicle|corridor::CorridorMode::Pedestrian|corridor::CorridorMode::Bicycle;
}
inline void bind_roads(const Layout& layout,corridor::CorridorRuntimeState& runtime) {
    std::string error;
    using P=corridor::BuiltInCorridorPreset;
    for(std::size_t i=0;i<layout.roads.segments().size();++i) {
        const auto p=layout.shops[i]?P::Japanese2Lane:P::JapaneseOneLane;
        auto definition=corridor::built_in_corridor_definition(p);
        if(layout.shops[i]) {
            // A world-local 7.5 m shopping street, using the existing compiler.
            definition.asset_id={0x4b41535452454554ULL,1};
            definition.name="Keyart shopping street 7.5m";
            for(auto& e:definition.elements) e.width=e.type==corridor::CorridorElementType::Sidewalk?.75:3.;
        } else if(layout.alleys[i] || layout.private_drives[i]) {
            const bool drive=layout.private_drives[i];
            const double width=drive?4.:2.8;
            definition.asset_id={drive?0x4b41505249564154ULL:0x4b41414c4c455932ULL,1};
            definition.name=drive?"Keyart position-designated access street 4m":"Keyart walking and bicycle alley 2.8m";
            // The routing network needs a routable vehicle lane in each direction of
            // every bound corridor. Keep the 2.8 m alley as one narrow two-way lane
            // that also carries pedestrians and bicycles, at walking-street speed.
            definition.elements.resize(1);
            auto& e=definition.elements.front();
            e.type=corridor::CorridorElementType::VehicleLane;e.width=width;
            e.direction=corridor::CorridorDirection::Bidirectional;
            e.allowed_modes=definition_modes_for_alley();
            e.surface=corridor::CorridorSurface::Asphalt;e.maximum_speed_kmh=10;e.capacity=80;
            e.supports_building_access=e.supports_zoning=true;
            definition.visual_style.lane_visual_width=width;
        } else {
            // Japanese residential lanes are two-way without a centre line.
            definition.asset_id={0x4b414c414e453530ULL,1};
            definition.name="Keyart two-way residential lane 4.6m";
            for(auto& e:definition.elements) {
                if(e.type==corridor::CorridorElementType::VehicleLane) {
                    e.width=3.4; e.direction=corridor::CorridorDirection::Bidirectional;
                }
            }
            definition.visual_style.lane_visual_width=3.4;
        }
        if(!runtime.bind_segment(layout.roads,layout.roads.segments()[i].id,std::move(definition),&error))
            throw std::runtime_error("Keyart corridor: "+error);
    }
}
inline double height(double x,double z) {
    // Low forested hills behind the town (target: rolling 30-60 m satoyama),
    // not the former 175 m grey wall. Gentle smoothstep ramps, long wavelengths.
    const auto ramp=[](double v){v=std::clamp(v,0.,1.);return v*v*(3-2*v);};
    const double n=ramp((z-960)/420),w=ramp((-180-x)/380);
    return 0.22*std::sin(x*.007)*std::sin(z*.006)+
        (40+13*std::sin(x*.0085)+7*std::cos(x*.019+z*.004))*n+
        (32+9*std::sin(z*.011))*w;
}
inline void prepare_terrain(terrain::TerrainHeightfield& field) {
    // 2 m sampling, 64 m pages: ~1M samples, no erosion/global city work.
    const double extent=(field.config().resolution-1)*field.config().sample_spacing;
    for(int z=-3;z<=24;++z) for(int x=-9;x<=25;++x) {
        auto& page=field.ensure_resident({x,z});
        page.authored_bank_distances.assign(page.heights.size(),1000000.F);
        page.authored_water_surfaces.assign(page.heights.size(),float(field.config().water_level));
        page.authored_flags.resize(page.heights.size());
        page.authored_land_covers.resize(page.heights.size());
        for(std::uint32_t j=0;j<page.resolution;++j) for(std::uint32_t i=0;i<page.resolution;++i) {
            const auto index=std::size_t(j)*page.resolution+i;
            const auto h=float(height(x*extent+i*page.sample_spacing,z*extent+j*page.sample_spacing));
            page.heights[index]=h;
            page.authored_flags[index]=1U | (unsigned(h>2 ? terrain::TerrainLandform::Foothill :
                terrain::TerrainLandform::Terrace)<<2U);
            page.authored_land_covers[index]=std::uint8_t(h>2 ? terrain::TerrainLandCover::Forest :
                terrain::TerrainLandCover::Grassland);
        }
        page.edited=true; page.dirty=true; ++page.version; page.invalidate_state_hash();
    }
    field.notify_render_content_changed();
}
// A 256 km overview's 2.7 km cells miss the whole authored town and its hills.
// Replace its ground (including the permanent fallback) with the same height
// function as resident pages. Keep 16 m cells across the skyline and stretch
// only the offstage outer apron. No renderer/shader or ordinary-city changes.
inline void refine_overview(graphics::MetroOverviewMesh& mesh) {
    const auto axis=[](double low,double high,double first,double last) {
        std::vector<double> values{low};
        for(double v=std::max(std::ceil(low/16)*16,first);v<high && v<=last;v+=16)
            if(v>values.back())values.push_back(v);
        if(high>values.back())values.push_back(high);
        return values;
    };
    const auto xs=axis(mesh.bounds.minimum_x,mesh.bounds.maximum_x,-1024,2048);
    const auto zs=axis(mesh.bounds.minimum_y,mesh.bounds.maximum_y,-256,1792);
    mesh.terrain={}; mesh.terrain_visual.clear(); mesh.material_field.clear();
    mesh.prepared_virtual_ranges.reset(); mesh.prepared_surface_water.reset();
    mesh.prepared_virtual_land_count=mesh.prepared_virtual_proof_count=0;
    mesh.prepared_virtual_vertex_count=mesh.prepared_virtual_index_count=0;
    mesh.prepared_surface_water_parameters={};
    for(double z:zs)for(double x:xs) {
        const float dx=float((height(x+1,z)-height(x-1,z))*.5);
        const float dz=float((height(x,z+1)-height(x,z-1))*.5);
        const float inv=1/std::sqrt(1+dx*dx+dz*dz);
        mesh.terrain.vertices.push_back({{float(x),float(height(x,z)),float(z)},
            {-dx*inv,inv,-dz*inv},-1.F});
        mesh.terrain_visual.push_back(terrain::pack_terrain_visual_land_cover(
            height(x,z)>2 ? terrain::TerrainLandCover::Forest : terrain::TerrainLandCover::Grassland,.55F));
    }
    const auto width=static_cast<std::uint32_t>(xs.size());
    for(std::uint32_t z=0;z+1<zs.size();++z)for(std::uint32_t x=0;x+1<width;++x) {
        const auto a=z*width+x,b=a+1,c=a+width,d=c+1;
        mesh.terrain.indices.insert(mesh.terrain.indices.end(),{a,c,b,b,c,d});
    }
    mesh.core_vertex_count=mesh.terrain.vertices.size();
    mesh.core_index_count=mesh.terrain.indices.size();
    mesh.horizon_skirt_vertex_count=mesh.horizon_skirt_index_count=0;
    mesh.horizon_skirt_depth=0; mesh.depth_separation=0;
    mesh.resolution=static_cast<std::uint32_t>(std::max(xs.size(),zs.size()));
    mesh.water_cells=0; mesh.continuous_water_surface=false;
    mesh.detail_pages_unrestricted=true;
    mesh.content_hash^=0x4b41524944474533ULL;
}
inline bool clear(const Footprint& f,const Layout& layout,std::span<const building::ParcelRecord> lots,
    bool protect_reserved=true) {
    if(f.center_x<-140 || f.center_x>1140 || f.center_z<85 || f.center_z>965) return false;
    if(protect_reserved) for(const auto& r:reserved) if(building::parcel_footprints_overlap(f,r)) return false;
    if(building::parcel_footprint_intersects_segment(f,-170,rail_z(-170),1180,rail_z(1180),10.9)) return false;
    const double radius=std::hypot(f.width,f.depth)*.5+4;
    for(auto index:layout.road_clearance_bins.query({f.center_x,f.center_z},radius)) {
      const auto& s=layout.roads.segments()[index];
      const auto& c=*s.curve;
      if(f.center_x+radius<std::min({c.p0.x,c.p1.x,c.p2.x,c.p3.x}) ||
         f.center_x-radius>std::max({c.p0.x,c.p1.x,c.p2.x,c.p3.x}) ||
         f.center_z+radius<std::min({c.p0.y,c.p1.y,c.p2.y,c.p3.y}) ||
         f.center_z-radius>std::max({c.p0.y,c.p1.y,c.p2.y,c.p3.y}))continue;
      const unsigned steps=index+4<layout.roads.segments().size()?1:16;
      for(unsigned i=1;i<=steps;++i) {
        const auto a=bezier(*s.curve,double(i-1)/steps),b=bezier(*s.curve,double(i)/steps);
        if(building::parcel_footprint_intersects_segment(f,a.x,a.y,b.x,b.y,
            layout.shops[std::size_t(s.id-1)]?3.75:layout.private_drives[std::size_t(s.id-1)]?2.:
                layout.alleys[std::size_t(s.id-1)]?1.4:2.3)) return false;
      }
    }
    for(const auto& p:lots) if(building::parcel_footprints_overlap(f,p.footprint)) return false;
    return true;
}
inline std::string spec_id(const assets::AssetDocument& d) {
    constexpr std::string_view prefix="Metroplex procedural building: ";
    if (!d.provenance.starts_with(prefix)) return d.mesh_path;
    const auto provenance = std::string_view(d.provenance).substr(prefix.size());
    return std::string(provenance.substr(0, provenance.find('@')));
}
enum class LandUse : unsigned { Home, Apartment, Shop, Vegetables, Greenhouse, Orchard, Parking, Vacant };
struct Plot { Footprint footprint; transport::RoadSegmentId road; LandUse use; std::uint64_t variation; };
struct LandPlan {
    std::vector<Plot> plots;
    std::size_t residential_blocks=0,field_blocks=0;
};
inline LandPlan subdivide(const Layout& layout) {
    LandPlan plan;
    using Bins=graphics::parcel_ground::Plan::Bins;
    Bins bins;
    const auto vacant=[&](const Footprint& f) {
        if(!clear(f,layout,{}))return false;
        const auto found=bins.query({f.center_x,f.center_z},std::hypot(f.width,f.depth)*.5+24);
        for(auto i:found)if(building::parcel_footprints_overlap(f,plan.plots[i].footprint))return false;
        return true;
    };
    const auto add=[&](Plot plot) {
        const auto index=plan.plots.size();const auto& f=plot.footprint;
        const double r=std::hypot(f.width,f.depth)*.5;
        bins.add({f.center_x-r,f.center_z-r},{f.center_x+r,f.center_z+r},index);
        plan.plots.push_back(plot);
    };
    for(std::size_t bi=0;bi<layout.land.blocks.size();++bi) {
        const auto& block=layout.land.blocks[bi];
        const auto center=block_center(block);
        if(center.x<-140 || center.x>1140 || center.y<85 || center.y>965 || std::abs(center.y-rail_z(center.x))<11)continue;
        bool public_site=false;
        for(const auto& f:reserved) {
            bool contained=true;
            for(auto p:block.points)contained=contained&&building::parcel_footprints_overlap({p.x,p.y,.02,.02,0},f);
            public_site=public_site||contained;
        }
        if(public_site || block.area<100)continue;
        ++plan.residential_blocks;
        const bool farm=farm_block(block,bi);
        bool planted=false;
        std::vector<std::size_t> order(block.edges.size());
        for(std::size_t i=0;i<order.size();++i)order[i]=i;
        const auto edge_length=[&](std::size_t i){const auto d=minus(block.points[(i+1)%block.points.size()],block.points[i]);return std::hypot(d.x,d.y);};
        std::stable_sort(order.begin(),order.end(),[&](auto i,auto j){
            const bool a=layout.land.edges[block.edges[i]].private_drive,b=layout.land.edges[block.edges[j]].private_drive;
            return a!=b?a>b:edge_length(i)>edge_length(j);
        });
        const auto frontage=std::find_if(order.begin(),order.end(),[&](auto i){
            const auto& e=layout.land.edges[block.edges[i]];return e.road && !e.private_drive;
        });
        for(auto ei:order) {
            const auto& edge=layout.land.edges[block.edges[ei]];
            if(!edge.road)continue;
            const auto a=block.points[ei],b=block.points[(ei+1)%block.points.size()];
            const double length=edge_length(ei);if(length<12)continue;
            const Point u{(b.x-a.x)/length,(b.y-a.y)/length},v{-u.y,u.x};
            const double margin=1.2,front=half_width(edge)+.08;
            const bool core=station_core(center.x,center.y),shop=!edge.private_drive && (edge.shop || (core && hash(bi+ei+13)%100<45));
            const double target=7.1;
            const unsigned count=std::max({1U,unsigned(std::round((length-2*margin)/target)),
                unsigned(std::ceil((length-2*margin)/9.))});
            const double step=(length-2*margin)/count;
            if(step<6)continue;
            const auto point=[&](double x,double z){return Point{a.x+u.x*x+v.x*z,a.y+u.y*x+v.y*z};};
            // Ray depth to the opposite street establishes the shared centre
            // line of the block. Adjacent lots reuse exactly the same cursor.
            const auto reach=[&](double x) {
                const auto origin=point(x,front);double distance=1000;
                for(std::size_t j=0;j<block.points.size();++j)if(j!=ei) {
                    const auto p=block.points[j],q=block.points[(j+1)%block.points.size()];
                    const auto d=minus(q,p),w=minus(p,origin);const double den=cross(v,d);
                    if(std::abs(den)<1e-8)continue;
                    const double t=cross(w,d)/den,s=cross(w,v)/den;
                    if(t>.01 && s>=0 && s<=1)distance=std::min(distance,t-half_width(layout.land.edges[block.edges[j]])-.08);
                }
                return distance;
            };
            for(unsigned slot=0;slot<count;) {
                const auto n=760000+bi*8192+ei*256+slot;
                const unsigned roll=unsigned(hash(n)%100);
                LandUse use=shop?LandUse::Shop:LandUse::Home;unsigned slots=1;
                if(!shop && slot+1<count) {
                    if(!edge.private_drive && farm && frontage!=order.end() && ei==*frontage && slot<count*2/3) {
                        slots=std::min(3U,count-slot);use=LandUse(unsigned(LandUse::Vegetables)+unsigned(hash(bi+92)%3));
                    } else if(!edge.private_drive && roll<5) {slots=2;use=LandUse::Parking;}
                    else if(!edge.private_drive && roll<6) {slots=1;use=LandUse::Vacant;}
                    else if(!edge.private_drive && roll<unsigned(core?17:11)) {slots=2;use=LandUse::Apartment;}
                }
                const double x=margin+slot*step,w=slots*step;
                const double run=std::min({reach(x+.02),reach(x+w*.5),reach(x+w-.02)});
                const bool field=use==LandUse::Vegetables || use==LandUse::Greenhouse || use==LandUse::Orchard;
                double depth=std::min(field?18.:12.,run*.5);
                // Parallel strips meet at the same centreline; only corners
                // yield to the primary frontage. No random offset/rotation.
                for(;depth>=6;depth-=.5) {
                    const auto c=point(x+w*.5,front+depth*.5);
                    Footprint f{c.x,c.y,w,depth,std::atan2(u.y,u.x)+pi};
                    bool contained=true;
                    for(auto p:graphics::parcel_ground::corners(f))contained=contained&&inside(block,{p[0],p[1]});
                    if(!contained || !vacant(f))continue;
                    if(use==LandUse::Apartment && depth<8.5)use=LandUse::Home;
                    if(use==LandUse::Home && f.width>9 && f.width*.5>=6) {
                        // A shallow corner cannot host the planned double-lot
                        // apartment. Keep two compact homes rather than one
                        // small roof stranded in the middle of a wide site.
                        for(unsigned part=0;part<2;++part) {
                            const auto p=point(x+(part+.5)*w*.5,front+depth*.5);
                            add({{p.x,p.y,w*.5,depth,f.rotation},edge.id,use,n+part*4000000});
                        }
                    } else add({f,edge.id,use,n});
                    planted=planted || use==LandUse::Vegetables || use==LandUse::Greenhouse || use==LandUse::Orchard;
                    break;
                }
                slot+=slots;
            }
        }
        if(planted)++plan.field_blocks;
    }
    // Apply the residential mix to accepted lots, including the three fixed
    // landmarks. Failed corner lots and private-drive infill must not dilute
    // the intended 5% / 10% apartment share.
    for(bool core:{false,true}) {
        std::vector<std::size_t> homes;
        for(std::size_t i=0;i<plan.plots.size();++i) {
            const auto& p=plan.plots[i];
            if((p.use==LandUse::Home || p.use==LandUse::Apartment) && station_core(p.footprint.center_x,p.footprint.center_z)==core)
                homes.push_back(i);
        }
        std::stable_sort(homes.begin(),homes.end(),[&](auto a,auto b) {
            const auto& p=plan.plots[a];const auto& q=plan.plots[b];
            return p.use!=q.use?p.use==LandUse::Apartment:hash(p.variation+791000)<hash(q.variation+791000);
        });
        unsigned fixed=0;for(const auto& f:apartments)if(station_core(f.center_x,f.center_z)==core)++fixed;
        const unsigned wanted=unsigned(std::round((homes.size()+fixed)*(core?.10:.05)));
        unsigned assigned=fixed;
        for(auto i:homes) {
            auto& p=plan.plots[i];
            if(assigned<wanted && p.footprint.width>=7 && p.footprint.depth>=8) {p.use=LandUse::Apartment;++assigned;}
            else p.use=LandUse::Home;
        }
    }
    return plan;
}
inline const Layout& make_layout() {
    static const Layout layout=[] {
        auto result=build_layout();
        for(;;) {
            auto plan=subdivide(result);
            std::vector<unsigned> sides(result.roads.segments().size()),degrees(result.roads.nodes().size()+1);
            for(const auto& road:result.roads.segments()){++degrees[road.from_node];++degrees[road.to_node];}
            for(const auto& plot:plan.plots)if(result.private_drives[std::size_t(plot.road-1)] &&
                    (plot.use==LandUse::Home || plot.use==LandUse::Apartment)) {
                const auto& c=*result.roads.segments()[std::size_t(plot.road-1)].curve;
                sides[std::size_t(plot.road-1)]|=cross(minus(c.p3,c.p0),{plot.footprint.center_x-c.p0.x,plot.footprint.center_z-c.p0.y})>0?1U:2U;
            }
            auto edges=result.land.edges;
            const auto removed=std::erase_if(edges,[&](const auto& edge) {
                if(!edge.private_drive)return false;
                const auto i=std::size_t(edge.id-1);const auto& road=result.roads.segments()[i];
                return sides[i]!=3 || degrees[road.from_node]!=3 || degrees[road.to_node]!=1;
            });
            if(!removed) {result.parcels=std::make_shared<const LandPlan>(std::move(plan));break;}
            // A tapered corner may fit a carriageway but no pair of lots.
            // Reclaim that stub and subdivide again, rather than leaving an
            // empty road in the scenery. Each pass strictly removes drives.
            result=build_layout(planar_graph(edges));
        }
        return result;
    }();
    return layout;
}
inline const LandPlan& land_plan() { return *make_layout().parcels; }
// Projected union area, so overlapping wings are not counted twice. This is
// used only for layout selection/diagnostics; it never changes an asset.
inline double rectangle_union_area(const std::vector<std::array<double,4>>& rects) {
    std::vector<double> xs;
    for(const auto& r:rects){xs.push_back(r[0]);xs.push_back(r[2]);}
    std::sort(xs.begin(),xs.end());xs.erase(std::unique(xs.begin(),xs.end()),xs.end());
    double area=0;
    for(std::size_t i=1;i<xs.size();++i) {
        std::vector<std::array<double,2>> intervals;
        for(const auto& r:rects)if(r[0]<xs[i] && r[2]>xs[i-1])intervals.push_back({r[1],r[3]});
        std::sort(intervals.begin(),intervals.end());
        double end=-1e30,covered=0;
        for(const auto& r:intervals){covered+=std::max(0.,r[1]-std::max(end,r[0]));end=std::max(end,r[1]);}
        area+=(xs[i]-xs[i-1])*covered;
    }
    return area;
}
struct BuildingTraits { bool pitched=false; std::uint16_t floors=0; double roof_area=0,wall_area=0; };
inline BuildingTraits traits(const std::string& id) {
    static const auto table=[] {
        std::unordered_map<std::string,BuildingTraits> result;
        for(const auto& source:assets::procgen::load_builtin_specs()) {
            const auto spec=assets::procgen::prepare_building_site(source);
            BuildingTraits t;
            std::vector<std::array<double,4>> roofs,walls;
            for(const auto& mass:spec.masses) {
                using R=assets::procgen::RoofKind;
                t.pitched=t.pitched || mass.roof==R::Gable || mass.roof==R::Hip || mass.roof==R::Shed;
                unsigned floors=0;for(const auto& s:mass.storeys)floors+=s.count;
                t.floors=std::max(t.floors,static_cast<std::uint16_t>(floors));
                const bool ridge_x=mass.roof==R::Gable && !mass.roof_ridge.empty() && ((mass.roof_ridge=="long")==(mass.width>mass.depth));
                const double ex=ridge_x?mass.eave_gable.value_or(mass.eave):mass.eave;
                const double ez=mass.roof==R::Gable && !mass.roof_ridge.empty() && !ridge_x?mass.eave_gable.value_or(mass.eave):mass.eave;
                roofs.push_back({mass.x-mass.width*.5-ex,mass.z-mass.depth*.5-ez,
                    mass.x+mass.width*.5+ex,mass.z+mass.depth*.5+ez});
                walls.push_back({mass.x-mass.width*.5,mass.z-mass.depth*.5,
                    mass.x+mass.width*.5,mass.z+mass.depth*.5});
            }
            t.roof_area=rectangle_union_area(roofs);t.wall_area=rectangle_union_area(walls);
            result.emplace(spec.id,t);
        }
        return result;
    }();
    const auto found=table.find(id);return found==table.end()?BuildingTraits{}:found->second;
}
struct BuildingCandidate {
    const assets::PublishedBuildingAsset* asset; BuildingTraits traits;
    bool ka=false,apartment=false,pitched=false;std::uint64_t variant=0;
};
inline std::vector<BuildingCandidate> building_candidates(const assets::GrowableBuildingCatalog& catalog) {
    std::vector<BuildingCandidate> result;
    for(const auto& a:catalog.assets()) {
        if(!a.document.growable.enabled)continue;
        const auto id=spec_id(a.document),description=id+" "+a.document.name+" "+a.document.mesh_path;
        const auto t=traits(id);
        const bool pitched=t.pitched || description.find("gable")!=std::string::npos || description.find("hip")!=std::string::npos ||
            description.find("shed")!=std::string::npos || description.find("kawara")!=std::string::npos ||
            description.find("瓦")!=std::string::npos || description.find("切妻")!=std::string::npos;
        const bool apartment=id.find("apartment")!=std::string::npos || id.find("mansion")!=std::string::npos || id.find("-apt-")!=std::string::npos;
        std::uint64_t variant=0;for(unsigned char c:id)variant=variant*131+c;
        result.push_back({&a,t,id.find("-ka-")!=std::string::npos,apartment,pitched,variant});
    }
    return result;
}
inline const assets::PublishedBuildingAsset& choose(std::span<const BuildingCandidate> available,
    bool shop,bool apartment,double width,double depth,std::uint64_t n,unsigned maximum_floors=6) {
    std::vector<const assets::PublishedBuildingAsset*> candidates;
    int best=std::numeric_limits<int>::min();
    for(const auto& candidate:available) {
        const auto& a=*candidate.asset;
        const auto& g=a.document.growable;
        if(!g.enabled || g.use!=(shop?assets::GrowableBuildingUse::Commercial:assets::GrowableBuildingUse::Residential)) continue;
        if(!apartment && g.density!=assets::GrowableBuildingDensity::Low) continue;
        const double scale=std::min(width/g.footprint_width,depth/g.footprint_depth);
        if(scale<.5 || scale>2.0) continue;
        const auto& t=candidate.traits;
        if(apartment && (t.floors<3 || t.floors>maximum_floors))continue;
        if(shop && t.floors && (t.floors<2 || t.floors>4))continue;
        // Deep lots must not all select the same narrow three-storey house
        // solely because its site aspect fits. Most residential roofs remain
        // one/two-storey, with occasional narrow three-storey infill.
        if(!shop && !apartment && t.floors>2 && hash(n+182)%8!=0)continue;
        if(!shop && !apartment && candidate.apartment)continue;
        const int category=apartment?(candidate.apartment?(candidate.ka?4:3):1):candidate.ka?3:(!shop && candidate.pitched)?2:1;
        const double aspect=(width/depth)/(g.footprint_width/g.footprint_depth);
        const double coverage=t.roof_area*scale*scale/(width*depth);
        const int score=category*100-int(std::abs(std::log(aspect))*100)+int(hash(n^candidate.variant)%24)-
            (!shop && !apartment?int(std::max(0.,.64-coverage)*700):0);
        if(score>best) { best=score; candidates.clear(); }
        if(score==best) candidates.push_back(&a);
    }
    if(candidates.empty()) throw std::runtime_error("Keyart: no fitting building asset "+std::to_string(width)+"x"+
        std::to_string(depth)+(apartment?" apartment":shop?" shop":" home"));
    return *candidates[hash(n)%candidates.size()];
}
inline void populate(building::ParcelBuildingSystem& system,const assets::GrowableBuildingCatalog& catalog,
    const Layout& layout) {
    auto state=system.capture_persistent_state();
    state.config.minimum_area=25; state.config.minimum_frontage=6;
    state.config.chunk_world_size=512;
    state.config.maximum_parcels_per_chunk=8192;
    state.parcels.clear(); state.buildings.clear(); state.asset_bindings.clear(); state.metrics={};
    state.next_parcel_id=1;state.next_building_id=1;
    std::fill(state.dirty_chunks.begin(),state.dirty_chunks.end(),std::uint8_t{0});
    const auto available=building_candidates(catalog);
    const auto add=[&](Footprint f,transport::RoadSegmentId road,bool shop,bool apartment,std::uint64_t n,
        const assets::PublishedBuildingAsset* preferred=nullptr) {
        const auto& a=preferred?*preferred:choose(available,shop,apartment,f.width,f.depth,n,f.center_z<378?4:6);
        const auto id=state.next_parcel_id++,bid=state.next_building_id++;
        building::ParcelRecord p{}; p.id=id;p.municipality=1;p.footprint=f;p.area=f.width*f.depth;
        p.chunk_index=std::min(static_cast<std::uint32_t>(state.dirty_chunks.size()-1),
            static_cast<std::uint32_t>(std::clamp(f.center_x/512,0.,1.))+
            2*static_cast<std::uint32_t>(std::clamp(f.center_z/512,0.,1.)));
        p.road_id=road;p.road_access=1;p.land_use=shop?building::BuildingUse::Commercial:building::BuildingUse::Residential;
        p.development_state=building::ParcelDevelopmentState::Developed;p.building={bid,1};
        state.parcels.push_back(p);
        building::BuildingEntity b{};b.id=bid;b.parcel={id,1};b.municipality=1;b.asset_id=bid;
        b.land_use=p.land_use;b.floor_count=apartment?4:shop?std::uint16_t(2+hash(n+3)%3):2;
        if(const auto t=traits(spec_id(a.document));t.floors)b.floor_count=t.floors;
        b.development_level=apartment?building::DevelopmentDensity::Medium:building::DevelopmentDensity::Low;
        b.floor_area=p.area*.72*b.floor_count;b.use_shares={};b.use_shares[shop?1:0]=1;
        b.residential_capacity=b.residential_occupancy=shop?0:apartment?12:1;
        b.commercial_capacity=b.commercial_occupancy=b.employment_capacity=b.employment_occupancy=shop?8:0;
        b.lifecycle=building::BuildingLifecycleState::Active;b.variation_seed=hash(n);b.age_ticks=300;
        state.buildings.push_back(b);
        const auto& g=a.document.growable;
        // K3 already reserves its front/side yards. Fit the complete authored
        // site once: the old .76/.96 factor added a second empty margin.
        const float scale=float(std::clamp(std::min(f.width/g.footprint_width,f.depth/g.footprint_depth),.5,2.));
        building::BuildingAssetBinding binding{bid,a.revision,scale};binding.player_placed=true;
        // Private lots are mineral surfaces. Keep the mixed soil/gravel and
        // driveways inside the generated documents; do not blanket them in lawn.
        binding.surface_override=shop || hash(n+891)%5==0 ? building::ParcelSurfaceOverride::Concrete :
            hash(n+892)%10==0 ? building::ParcelSurfaceOverride::Grass : building::ParcelSurfaceOverride::Gravel;
        state.asset_bindings.push_back(binding);
    };
    if(!layout.parcels)throw std::runtime_error("Keyart layout has no subdivision");
    const auto& plan=*layout.parcels;
    for(const auto& plot:plan.plots) {
        if(plot.use!=LandUse::Home && plot.use!=LandUse::Apartment && plot.use!=LandUse::Shop)continue;
        add(plot.footprint,plot.road,plot.use==LandUse::Shop,plot.use==LandUse::Apartment,plot.variation);
    }
    for(std::size_t i=0;i<apartments.size();++i)
        add(apartments[i],1,false,true,900000+i);
    for(const auto& a:catalog.assets()) if(spec_id(a.document)=="arch-ka-shrine") {
        add({730,655,18,20,0},1,true,false,900100,&a);break;
    }
    std::stable_sort(state.parcels.begin(),state.parcels.end(),[](const auto& a,const auto& b){
        return a.chunk_index<b.chunk_index || (a.chunk_index==b.chunk_index && a.id<b.id);});
    std::string error;
    if(!system.restore_persistent_state(state,&error)) throw std::runtime_error("Keyart buildings: "+error);
    system.set_growable_asset_catalog(&catalog);
    // An empty bulk-create refreshes the ordinary aggregate/cache authority
    // once after import, without a simulation tick or an economic growth pass.
    (void)system.create_buildings({});
}
inline void railway(rail::RailNetwork& network,const terrain::TerrainHeightfield& terrain) {
    const double heading=std::atan(.18);
    rail::StationDocumentRevision recipe{};recipe.kind=rail::StationDocumentKind::SurfaceSidePlatform;
    recipe.recipe_revision=rail::rail_surface_side_platform_recipe_revision;
    recipe.source_asset={assets::make_test_asset_uuid(seed),1};
    const auto document=rail::make_surface_side_platform_station_preset(recipe.source_asset,recipe.source_asset,recipe.source_asset);
    rail::StationRuntimeDescriptor descriptor;
    if(!rail::compile_station(document,descriptor))throw std::runtime_error("Keyart station recipe");
    recipe.layout_hash=descriptor.layout_hash;
    std::array<rail::RailStationId,3> stations{};
    constexpr std::array xs{55.,station_x,1030.};
    constexpr std::array names{"Kasumino West","Kasumino","Kasumino Hills"};
    for(std::size_t i=0;i<xs.size();++i) {
        stations[i]=network.add_station(xs[i],rail_z(xs[i]),names[i],terrain,2,
            rail::RailElevationMode::Surface,recipe,rail::RailStationLayout::LocalThreeCar,heading);
        if(!stations[i]) throw std::runtime_error("Keyart station");
    }
    for(std::size_t i=1;i<stations.size();++i) {
        const auto a=network.station_ports(stations[i-1]),b=network.station_ports(stations[i]);
        std::array<rail::RailTrackPlacementRequest,2> requests{{
            {a[1].x,a[1].z,b[0].x,b[0].z},{a[3].x,a[3].z,b[2].x,b[2].z}}};
        if(!network.build_tracks_atomic(requests,terrain).success()) throw std::runtime_error("Keyart double track");
    }
    const auto throat=network.station_ports(stations.front())[0];
    const double depot_x=throat.x-75*std::cos(heading),depot_z=throat.z-75*std::sin(heading);
    const auto depot=network.add_depot(depot_x,depot_z,terrain,2,heading);
    const rail::RailTrackPlacementRequest spur{depot_x,depot_z,throat.x,throat.z};
    if(!network.build_tracks_atomic(std::span{&spur,1},terrain).success())throw std::runtime_error("Keyart depot spur");
    std::array<rail::RailServiceStop,3> stops{};
    for(std::size_t i=0;i<stops.size();++i) {
        const auto stop=network.station_stops(stations[i]).front();
        stops[i]={stations[i],stop.node_id,0,stop.track_index};
    }
    const auto route=network.route_for_stop_points(stops,false);
    const auto service=network.create_service("Kasumino local",rail::RailServiceType::Local,stops,route);
    if(!depot)throw std::runtime_error("Keyart depot");
    if(!service)throw std::runtime_error("Keyart service route");
    if(network.set_service_vehicle(service,rail::mtpx_1326_vehicle_type_id,3)!=rail::RailServiceVehicleStatus::Applied)
        throw std::runtime_error("Keyart commuter formation");
    if(!network.assign_depot(service,depot))throw std::runtime_error("Keyart depot assignment");
    if(!network.assign_trainsets(service,1))throw std::runtime_error("Keyart train assignment");
    if(!network.set_service_state(service,rail::RailOperatingState::Active))
        throw std::runtime_error("Keyart opening: "+std::string(rail::rail_service_opening_status_message(network.service_opening_status(service).status)));
    (void)network.set_service_color(service,.66,.38,.12);
    network.tick(0);
}
inline void prime_train(rail::RailVehicleRuntime& trains,const rail::RailNetwork& network) {
    if(trains.synchronize_services(network,rail::default_rail_service_motion_spec,0))
        throw std::runtime_error("Keyart train binding failed");
    for(unsigned step=0;step<2400;++step) {
        (void)trains.tick(network);
        const auto poses=trains.poses();
        if(!poses.empty() && poses.front().valid && poses.front().x>station_x+7 && poses.front().x<station_x+17 &&
            poses.front().speed_metres_per_second>1)return;
    }
    throw std::runtime_error("Keyart train did not reach the composition");
}
inline void bus(transport::RegionalTransport& transit,const transport::RoadNetworkSource& roads,
    std::span<const transport::RoadSegmentCorridorBinding> bindings) {
    transport::RegionalTransportFacility stop{};
    stop.kind=transport::RegionalTransportKind::BusStop;
    // Use the straight station approach. The small rotary's quarter arcs
    // cannot fit a ten-metre bus clear of their adjoining road mouths.
    stop.position={496,0,391};stop.name="Kasumino station";
    if(!transport::RegionalTransport::snap_bus_stop(roads,stop,18,bindings))throw std::runtime_error("Keyart rotary bus stop");
    const auto a=transit.add_facility(stop);
    stop.id=0;stop.position={401,0,590};stop.name="Kasumino school street";
    if(!transport::RegionalTransport::snap_bus_stop(roads,stop,18,bindings))throw std::runtime_error("Keyart school bus stop");
    const auto b=transit.add_facility(stop);
    std::string error;
    if(!transit.add_line("Kasumino neighbourhood bus",{a,b},roads,&error,bindings))throw std::runtime_error("Keyart bus route: "+error);
}

// Small static scenery shares the ordinary authored-building mesh and props.
// It never adds a new render pass or a city-wide growth/landscape operation.
inline void box(graphics::RoadRenderMesh& mesh,double x,double y,double z,double w,double h,double d,
    std::array<float,3> color) {
    const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
    for(double yy:{y,y+h}) for(const auto& p:std::array<Point,4>{{{-w*.5,-d*.5},{w*.5,-d*.5},{w*.5,d*.5},{-w*.5,d*.5}}}) {
        graphics::RoadRenderVertex v{};v.position[0]=float(x+p.x);v.position[1]=float(yy);v.position[2]=float(z+p.y);
        std::copy(color.begin(),color.end(),v.color);v.color[3]=1;mesh.vertices.push_back(v);mesh.structural_values.push_back(0);
    }
    constexpr std::array<unsigned,36> indices{0,1,2,0,2,3,4,6,5,4,7,6,0,4,5,0,5,1,1,5,6,1,6,2,2,6,7,2,7,3,3,7,4,3,4,0};
    for(auto i:indices)mesh.indices.push_back(base+i);
}
inline void cable(graphics::RoadRenderMesh& mesh,Point a,Point b,double y) {
    for(int i=0;i<12;++i) {
        const double t=double(i)/12,u=double(i+1)/12;
        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
        for(double q:{t,u}) for(double edge:{-.025,.025}) {
            graphics::RoadRenderVertex v{};v.position[0]=float(a.x+(b.x-a.x)*q+edge);
            v.position[1]=float(y-.45*4*q*(1-q));v.position[2]=float(a.y+(b.y-a.y)*q);
            v.color[0]=v.color[1]=v.color[2]=.12F;v.color[3]=1;mesh.vertices.push_back(v);mesh.structural_values.push_back(0);
        }
        for(auto k:{0U,1U,2U,2U,1U,3U,0U,2U,1U,2U,3U,1U}) mesh.indices.push_back(base+k);
    }
}
inline void append(graphics::RoadRenderMesh& target,const graphics::RoadRenderMesh& source) {
    const auto base=static_cast<std::uint32_t>(target.vertices.size());
    target.vertices.insert(target.vertices.end(),source.vertices.begin(),source.vertices.end());
    target.structural_values.insert(target.structural_values.end(),source.structural_values.begin(),source.structural_values.end());
    for(auto i:source.indices)target.indices.push_back(base+i);
}
inline void oriented_box(graphics::RoadRenderMesh& mesh,const Footprint& f,double x,double z,
    double w,double h,double d,std::array<float,3> color,double above=0) {
    const double c=std::cos(f.rotation),s=std::sin(f.rotation);
    const double wx=f.center_x+x*c-z*s,wz=f.center_z+x*s+z*c;
    const auto first=mesh.vertices.size();
    box(mesh,0,height(wx,wz)+above,0,w,h,d,color);
    for(std::size_t i=first;i<mesh.vertices.size();++i) {
        auto& v=mesh.vertices[i];const double vx=v.position[0],vz=v.position[2];
        v.position[0]=float(wx+vx*c-vz*s);v.position[2]=float(wz+vx*s+vz*c);
    }
}
inline void fence(graphics::RoadRenderMesh& mesh,const Footprint& f,double high) {
    const std::array<float,3> metal{.48F,.51F,.48F};
    for(int side:{-1,1}) {
        for(double x=-f.width*.5;x<=f.width*.5;x+=3)
            oriented_box(mesh,f,x,side*f.depth*.5,.055,high,.055,metal);
        for(double z=-f.depth*.5;z<=f.depth*.5;z+=3)
            oriented_box(mesh,f,side*f.width*.5,z,.055,high,.055,metal);
        for(double y=.35;y<high;y+=.4) {
            oriented_box(mesh,f,0,side*f.depth*.5,f.width,.025,.025,metal,y);
            oriented_box(mesh,f,side*f.width*.5,0,.025,.025,f.depth,metal,y);
        }
    }
}
inline void tree(graphics::RoadRenderMesh& mesh,double x,double z,double high,double radius,std::uint64_t n) {
    graphics::append_broadleaf_tree(mesh,x,height(x,z),z,high,radius,hash(n),unsigned(hash(n+1)%4),
        {.19F,.30F,.13F,1},{.34F,.43F,.20F,1});
}
// Four vertices per ground rectangle, with the existing mineral textures. No
// per-lot triangulated inferred property or city-wide landscape overlay.
inline void ground(graphics::RoadRenderMesh& mesh,const Footprint& f,double x,double z,double w,double d,
    std::array<float,3> color,std::uint32_t texture,double above=.035) {
    const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
    const double c=std::cos(f.rotation),s=std::sin(f.rotation);
    for(const auto p:std::array<Point,4>{{{-1,-1},{1,-1},{1,1},{-1,1}}}) {
        const double lx=x+p.x*w*.5,lz=z+p.y*d*.5;
        graphics::RoadRenderVertex v{};v.position[0]=float(f.center_x+lx*c-lz*s);
        v.position[2]=float(f.center_z+lx*s+lz*c);v.position[1]=float(height(v.position[0],v.position[2])+above);
        std::copy(color.begin(),color.end(),v.color);v.color[3]=1;
        v.asset_material=graphics::parcel_life_ground_material_marker|texture;
        if(texture>=60 && texture<=65)v.authored_texture_id=1310+texture-60;
        mesh.vertices.push_back(v);mesh.structural_values.push_back(0);
    }
    for(auto i:{0U,2U,1U,0U,3U,2U})mesh.indices.push_back(base+i);
}
inline void greenhouse(graphics::RoadRenderMesh& mesh,const Footprint& f,double x,double z,double w,double d) {
    // Opaque pale film reads as a covered tunnel from the keyart camera and
    // avoids another transparent draw/sort pass. Eight arch facets + ribs.
    const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
    const double c=std::cos(f.rotation),s=std::sin(f.rotation);
    for(double end:{-.5,.5})for(unsigned i=0;i<=8;++i) {
        const double angle=pi*i/8,lx=x+std::cos(angle)*w*.5,lz=z+end*d;
        graphics::RoadRenderVertex v{};v.position[0]=float(f.center_x+lx*c-lz*s);v.position[2]=float(f.center_z+lx*s+lz*c);
        v.position[1]=float(height(v.position[0],v.position[2])+.3+std::sin(angle)*w*.48);
        v.color[0]=.80F;v.color[1]=.81F;v.color[2]=.77F;v.color[3]=1;
        mesh.vertices.push_back(v);mesh.structural_values.push_back(0);
    }
    for(unsigned i=0;i<8;++i)for(auto k:{i,i+9,i+1,i+1,i+9,i+10})mesh.indices.push_back(base+k);
    for(unsigned i=1;i<8;++i) {
        mesh.indices.insert(mesh.indices.end(),{base,base+i+1,base+i,base+9,base+9+i,base+10+i});
    }
    for(double zz=-d*.5;zz<=d*.5+.01;zz+=2.4)
        for(unsigned i=0;i<8;++i) {
            const double a=pi*(i+.5)/8;
            oriented_box(mesh,f,x+std::cos(a)*w*.5,z+zz,.07,.07,.07,{.45F,.51F,.49F},.3+std::sin(a)*w*.48);
        }
}
inline void field_ridge(graphics::RoadRenderMesh& mesh,const Footprint& f,double x,double w,double d,double high) {
    const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
    const double c=std::cos(f.rotation),s=std::sin(f.rotation);
    for(double z:{-d*.5,d*.5})for(auto p:std::array<Point,4>{{{-w*.5,0},{-w*.27,high},{w*.27,high},{w*.5,0}}}) {
        const double lx=x+p.x;
        graphics::RoadRenderVertex v{};
        v.position[0]=float(f.center_x+lx*c-z*s);v.position[2]=float(f.center_z+lx*s+z*c);
        v.position[1]=float(height(v.position[0],v.position[2])+.045+p.y);
        v.color[0]=.37F;v.color[1]=.29F;v.color[2]=.21F;v.color[3]=1;
        mesh.vertices.push_back(v);mesh.structural_values.push_back(0);
    }
    for(unsigned i=0;i<3;++i)for(auto k:{i,i+4,i+1,i+1,i+4,i+5})mesh.indices.push_back(base+k);
    for(auto k:{0U,1U,2U,0U,2U,3U,4U,6U,5U,4U,7U,6U})mesh.indices.push_back(base+k);
}
inline void town_ground(graphics::RoadRenderMesh& mesh) {
    // A world-local dry, muted understory. Continuous vertex colours avoid a
    // checkerboard of turf squares and do not alter lighting or other worlds.
    for(double z=85;z<965;z+=8)for(double x=-140;x<1140;x+=8) {
        const double w=std::min(8.,1140-x),d=std::min(8.,965-z);
        const Footprint f{x+w*.5,z+d*.5,w,d,0};
        ground(mesh,f,0,0,w,d,{.33F,.35F,.28F},graphics::parcel_life_ground_weedy_soil_texture,.018);
        for(std::size_t i=mesh.vertices.size()-4;i<mesh.vertices.size();++i) {
            auto& v=mesh.vertices[i];
            const double px=v.position[0],pz=v.position[2];
            const float mix=float(.5+.25*std::sin(px*.019+pz*.011)+.25*std::sin(px*.041-pz*.027));
            v.color[0]=.31F+mix*.05F;v.color[1]=.335F+mix*.025F;v.color[2]=.265F+mix*.035F;
        }
    }
}
inline void land_dressing(graphics::RoadRenderMesh& mesh) {
    const auto& plan=land_plan();
    constexpr std::array<float,3> soil{.34F,.29F,.21F},concrete{.48F,.49F,.46F},hedge{.20F,.31F,.16F};
    for(const auto& plot:plan.plots) {
        const auto& f=plot.footprint;const auto n=plot.variation;
        const bool home=plot.use==LandUse::Home,apartment=plot.use==LandUse::Apartment,shop=plot.use==LandUse::Shop;
        const bool developed=home||apartment||shop;
        if(developed) {
            // A bounded front apron. The complete rectangular base is supplied
            // by the ordinary parcel renderer, including its distant surface.
            if(hash(n+4)%3==0)
                ground(mesh,f,f.width*.25,f.depth*.5-.95,f.width*.48,1.8,{.64F,.64F,.60F},
                    graphics::parcel_life_ground_concrete_weathered_texture,.055);
            const bool green=hash(n+41)%3==0;
            const double thick=green?.30:.13,high=green?1.5:1.2;
            // Front opening 2.2 m, one shared side and rear boundary. Thin
            // boxes remain legible at 150 m without individual concrete blocks.
            oriented_box(mesh,f,-1.1,f.depth*.5-.08,std::max(.5,f.width-2.2),high,thick,green?hedge:concrete);
            oriented_box(mesh,f,-f.width*.5+.065,0,thick,high,f.depth,green?hedge:concrete);
            oriented_box(mesh,f,0,-f.depth*.5+.065,f.width,high,.13,concrete);
            if(home && hash(n+31)%10<3) {
                const double lx=-f.width*.5+.35,lz=-f.depth*.5+.4,c=std::cos(f.rotation),s=std::sin(f.rotation);
                constexpr std::array profiles{1.,1.,.78,.94};
                const double tree_height=(6+random(n+70)*4)/profiles[hash(n+820001)%4];
                tree(mesh,f.center_x+lx*c-lz*s,f.center_z+lx*s+lz*c,tree_height,1.7+random(n+71)*.7,n+820000);
            }
            continue;
        }
        const bool parking_lot=plot.use==LandUse::Parking,vacant=plot.use==LandUse::Vacant;
        ground(mesh,f,0,0,f.width,f.depth,parking_lot?std::array<float,3>{.31F,.32F,.32F}:soil,
            parking_lot?graphics::parcel_life_ground_asphalt_texture:vacant?graphics::parcel_life_ground_weedy_soil_texture:
                graphics::parcel_life_ground_compacted_earth_texture);
        if(parking_lot) {
            const unsigned spaces=std::clamp(unsigned(f.width/2.45),4U,8U);
            const double stall=(f.width-.5)/spaces;
            for(unsigned i=0;i<=spaces;++i)
                ground(mesh,f,-f.width*.5+.25+i*stall,-f.depth*.5+2.8,.075,5.,{.84F,.83F,.75F},0,.06);
            // Four to five occupied stalls keep each small lot inhabited while
            // bounding the cost of expanded ordinary vehicle LOD geometry.
            const unsigned occupied=std::min(spaces,4U+unsigned(hash(n+10)%2));
            for(unsigned i=0;i<occupied;++i) {
                const double x=-f.width*.5+.25+(i+.5)*stall,z=-f.depth*.5+2.8,c=std::cos(f.rotation),s=std::sin(f.rotation);
                const double wx=f.center_x+x*c-z*s,wz=f.center_z+x*s+z*c;
                append(mesh,graphics::build_parked_road_vehicle_visual(std::uint8_t(i%2),wx,wz,height(wx,wz)+.08,f.rotation+pi*.5,
                    {.31F+float(i%4)*.13F,.34F+float(i%3)*.14F,.38F+float(i%2)*.25F,1},2));
            }
            oriented_box(mesh,f,0,-f.depth*.5+.1,f.width,.65,.12,concrete);
        } else if(vacant) {
            constexpr std::array<std::array<float,3>,3> weeds{{{.40F,.35F,.25F},{.39F,.41F,.27F},{.49F,.44F,.31F}}};
            for(unsigned i=0;i<24;++i) {
                const double w=.6+random(n+i+120)*1.6,d=.7+random(n+i+150)*1.8;
                const double x=(random(n+i)-.5)*(f.width-w),z=(random(n+i+30)-.5)*(f.depth-d);
                const auto color=weeds[hash(n+i+90)%weeds.size()];
                ground(mesh,f,x,z,w,d,color,graphics::parcel_life_ground_weedy_soil_texture,.055);
                oriented_box(mesh,f,x,z,.12,.18+random(n+i+60)*.3,.24,color,.05);
            }
        } else if(plot.use==LandUse::Orchard) {
            for(double x=-f.width*.5+2.;x<f.width*.5-1.;x+=4.5)
                for(double z=-f.depth*.5+2.;z<f.depth*.5-1.;z+=4.5) {
                    const double c=std::cos(f.rotation),s=std::sin(f.rotation);
                    tree(mesh,f.center_x+x*c-z*s,f.center_z+x*s+z*c,4.5,1.8,n+unsigned((x+f.width)*31+(z+f.depth)*17));
                }
        } else {
            double start=-f.width*.5+.4;
            if(plot.use==LandUse::Greenhouse && f.width>7 && f.depth>8) {
                greenhouse(mesh,f,start+2,0,4.,f.depth-1.2);start+=4.8;
            }
            const double spacing=.8+.4*random(n+501),green_share=.30+.40*random(n+502);
            const double area=(f.width*.5-start)*(f.depth-.8);
            const double planted_share=std::clamp(green_share*f.width*f.depth/std::max(1.,area)/.88,.35,.94);
            unsigned row=0;
            for(double x=start+spacing*.5;x<f.width*.5-.4;x+=spacing,++row) {
                const double high=.15+.10*random(n+row+503);
                field_ridge(mesh,f,x,spacing*.88,f.depth-.8,high);
                const unsigned cells=std::max(2U,unsigned(std::ceil((f.depth-.8)/2.)));
                const double step=(f.depth-.8)/cells;
                for(unsigned cell=0;cell<cells;++cell) {
                    const auto k=n+row*128+cell;
                    const double z=-f.depth*.5+.4+(cell+.5)*step;
                    const std::array<float,3> crop{.27F+float(random(k+600))*.06F,.35F+float(random(k+601))*.07F,.22F};
                    oriented_box(mesh,f,x,z,spacing*.88,.10+random(k+602)*.12,step*planted_share,crop,high+.045);
                }
            }
        }
        if(!parking_lot && !vacant) {
            for(unsigned i=0;i<1+hash(n+8)%2;++i) {
                const double x=(i?1.:-1.)*(f.width*.5-.9),z=f.depth*.5-1.,c=std::cos(f.rotation),s=std::sin(f.rotation);
                tree(mesh,f.center_x+x*c-z*s,f.center_z+x*s+z*c,9+random(n+i+81)*3,2.5,n+i+81);
            }
            fence(mesh,f,.5);
        }
        oriented_box(mesh,f,-f.width*.5+.06,0,.12,.45,f.depth,concrete);
    }
}
inline void railside_dressing(graphics::RoadRenderMesh& mesh) {
    const double angle=std::atan(.18),length=1280*std::sqrt(1+.18*.18);
    const Footprint rail{500,rail_z(500),length,22,angle};
    for(int side:{-1,1}) {
        ground(mesh,rail,0,side*8.65,length,4.5,{.48F,.47F,.42F},graphics::parcel_life_ground_gravel_01_texture,.025);
        for(double x=-length*.5;x<length*.5;x+=20) {
            const double run=std::min(20.,length*.5-x),wx=rail.center_x+x*std::cos(angle);
            // Platform entries remain open, and no wire fence cuts the hall.
            const bool platform=std::abs(wx-55)<43 || std::abs(wx-station_x)<43 || std::abs(wx-1030)<43;
            if(!platform) {
                oriented_box(mesh,rail,x,side*10.85,.075,1.8,.075,{.43F,.48F,.45F});
                for(double y:{.35,.95,1.65})oriented_box(mesh,rail,x+run*.5,side*10.85,run,.035,.035,{.44F,.49F,.45F},y);
                for(double k=1;k<run;k+=1)
                    oriented_box(mesh,rail,x+k,side*10.85,.025,1.75,.025,{.46F,.51F,.46F});
            }
            oriented_box(mesh,rail,x,side*9.8,.18,8.2,.18,{.40F,.42F,.40F});
            oriented_box(mesh,rail,x,side*6.1,.12,.12,7.6,{.29F,.33F,.31F},7.6);
        }
    }
}
struct UtilityLayout {
    std::vector<Point> poles;
    std::vector<std::array<std::size_t,2>> wires;
    std::vector<bool> avenue;
};
inline const UtilityLayout& utility_layout() {
    static const UtilityLayout data=[] {
        UtilityLayout result;
        std::vector<LandEdge> runs;
        for(const auto& e:make_layout().land.edges)if(e.road)runs.push_back(e);
        // Graph splits are junction/topology records, not new utility lines.
        // Rejoin straight spans before placing poles at a true 30 m cadence.
        for(std::size_t i=0;i<runs.size();++i) {
            bool merged=true;
            while(merged) {
                merged=false;
                for(std::size_t j=i+1;j<runs.size();++j) {
                    auto a=runs[i],b=runs[j];if(a.shop!=b.shop || a.alley!=b.alley || a.private_drive!=b.private_drive)continue;
                    const auto close=[](Point p,Point q){return std::hypot(p.x-q.x,p.y-q.y)<.001;};
                    if(close(a.a,b.a)||close(a.a,b.b))std::swap(a.a,a.b);
                    if(close(a.b,b.b))std::swap(b.a,b.b);
                    if(!close(a.b,b.a))continue;
                    const auto u=minus(a.b,a.a),v=minus(b.b,b.a);
                    if(std::abs(cross(u,v))>.001*std::hypot(u.x,u.y)*std::hypot(v.x,v.y) || u.x*v.x+u.y*v.y<=0)continue;
                    a.b=b.b;runs[i]=a;runs.erase(runs.begin()+std::ptrdiff_t(j));merged=true;break;
                }
            }
        }
        for(const auto& run:runs) {
            const auto d=minus(run.b,run.a);const double length=std::hypot(d.x,d.y);
            const double offset=half_width(run)+.2;
            std::size_t previous=result.poles.size();bool have_previous=false;
            for(double cursor=std::min(15.,length*.5);cursor<length;cursor+=30) {
                auto p=along(run.a,run.b,cursor/length);p.x-=d.y/length*offset;p.y+=d.x/length*offset;
                std::size_t index=result.poles.size();
                for(std::size_t i=0;i<result.poles.size();++i)
                    if(std::hypot(result.poles[i].x-p.x,result.poles[i].y-p.y)<18){index=i;break;}
                if(index==result.poles.size()){result.poles.push_back(p);result.avenue.push_back(run.shop);}
                if(have_previous && previous!=index)result.wires.push_back({previous,index});
                previous=index;have_previous=true;
            }
        }
        return result;
    }();
    return data;
}
inline void station_landmark(graphics::RoadRenderMesh& mesh) {
    // The keyart ticket hall faces north toward the rotary; the ordinary
    // LocalThreeCar platforms, canopy, tracks and moving train remain intact.
    constexpr std::array<float,3> plaster{.64F,.60F,.51F},roof{.23F,.25F,.25F};
    oriented_box(mesh,station_site,0,9,20,4.2,5.8,plaster,.15);
    oriented_box(mesh,station_site,0,12.1,21,.18,1.8,roof,3.5);
    const auto first=static_cast<std::uint32_t>(mesh.vertices.size());
    const double c=std::cos(station_site.rotation),s=std::sin(station_site.rotation);
    for(double x:{-10.8,10.8})for(const auto& yz:std::array<Point,3>{{{5.4,4.3},{9,6.4},{12.6,4.3}}}) {
        graphics::RoadRenderVertex v{};
        v.position[0]=float(station_x+x*c-yz.x*s);
        v.position[1]=float(height(station_x,station_z)+yz.y);
        v.position[2]=float(station_z+x*s+yz.x*c);
        std::copy(roof.begin(),roof.end(),v.color);v.color[3]=1;
        mesh.vertices.push_back(v);mesh.structural_values.push_back(0);
    }
    for(auto i:{0U,1U,3U,1U,4U,3U,1U,2U,4U,2U,5U,4U,0U,2U,1U,3U,4U,5U})
        mesh.indices.push_back(first+i);
    // Tile courses and a ridge cap retain a tiled silhouette in the close view.
    for(double z=5.5;z<12.6;z+=.45)
        oriented_box(mesh,station_site,0,z,21.7,.10,.10,roof,6.4-std::abs(z-9)*2.1/3.6);
    oriented_box(mesh,station_site,0,9,21.9,.20,.24,roof,6.4);
    for(double x:{-7.5,-4.5,4.5,7.5}) {
        oriented_box(mesh,station_site,x,12,2.2,1.6,.10,{.70F,.61F,.40F},1.25);
        oriented_box(mesh,station_site,x,12.12,.10,2.4,.12,roof,.8);
    }
    // A covered bridge on the east end, with descending flights on both real
    // platform centrelines. All dimensions/rotation follow the rail corridor.
    oriented_box(mesh,station_site,21,0,3, .25,14,plaster,6.4);
    oriented_box(mesh,station_site,21,0,3.5,.18,15,roof,9.0);
    for(double x:{19.65,22.35}) {
        oriented_box(mesh,station_site,x,0,.12,1,14,plaster,6.65);
        for(double z:{-6.8,0.,6.8})
            oriented_box(mesh,station_site,x,z,.14,2.4,.14,plaster,6.65);
    }
    for(double z:{-5.2,5.2}) {
        oriented_box(mesh,station_site,21,z,.25,6.4,.25,plaster);
        for(unsigned step=0;step<22;++step)
            oriented_box(mesh,station_site,32.5-step*.5,z,.52,.25,2.2,plaster,1.1+step*.25);
    }
}
inline graphics::RoadRenderMesh landscape(const transport::RoadNetworkSource&,
    const building::ParcelBuildingSystem&) {
    graphics::RoadRenderMesh mesh;
    // This bounded, fixed world expands the ordinary parked-car LOD into the
    // scenery batch. Reserve its envelope once instead of copying hundreds of
    // megabytes during vector growth; these are allocation hints, not caps.
    mesh.vertices.reserve(4'000'000);
    mesh.structural_values.reserve(4'000'000);
    mesh.indices.reserve(12'000'000);
    town_ground(mesh);
    const auto center=static_cast<std::uint32_t>(mesh.vertices.size());
    for(unsigned i=0;i<=64;++i) {
        const double a=(i?i-1:0)*2*pi/64;
        const double x=500+(i?8.5*std::cos(a):0),z=361+(i?8.5*std::sin(a):0);
        graphics::RoadRenderVertex v{};v.position[0]=float(x);v.position[1]=float(height(x,z)+.12);v.position[2]=float(z);
        v.color[0]=.24F;v.color[1]=.25F;v.color[2]=.25F;v.color[3]=1;
        mesh.vertices.push_back(v);mesh.structural_values.push_back(0);
    }
    for(unsigned i=0;i<64;++i)mesh.indices.insert(mesh.indices.end(),{center,center+1+(i+1)%64,center+1+i});
    // A round planted island: a single mature tree and a ring of flowers.
    for(unsigned i=0;i<48;++i) {
        const double angle=i*2*pi/48;
        box(mesh,500+6.1*std::cos(angle),height(500,361)+.22,361+6.1*std::sin(angle),.95,.35,.95,
            i%3?std::array<float,3>{.61F,.37F,.38F}:std::array<float,3>{.76F,.64F,.41F});
    }
    tree(mesh,500,361,10.5,4.8,810001);
    graphics::regional_transport_art::Builder waiting_bus{mesh,{488,height(488,361)+.15,361},0};
    graphics::regional_transport_art::bus(waiting_bus);
    // The ticket hall's north edge meets the rotary's south edge at z=345.
    oriented_box(mesh,station_site,-1,10.9,10,.10,2.4,{.55F,.53F,.49F},.12);
    station_landmark(mesh);
    // Waiting taxis stand at the east curb; roof lamps make them readable.
    for(double z:{356.,361.8}) {
        append(mesh,graphics::build_parked_road_vehicle_visual(1,514.5,z,height(514.5,z)+.18,pi*.5,
            {.16F,.20F,.22F,1}));
        box(mesh,514.5,height(514.5,z)+1.65,z,.50,.18,.22,{.88F,.80F,.55F});
    }
    box(mesh,school.center_x,.25,school.center_z,school.width,.08,school.depth,{.56F,.46F,.32F});
    // Court markings, football goals and the two basketball hoops.
    for(double x:{525.,605.})box(mesh,x,.35,631, .12,.02,62,{.82F,.79F,.66F});
    for(double z:{600.,662.})box(mesh,565,.35,z,80,.02,.12,{.82F,.79F,.66F});
    for(double x:{520.,610.}) {box(mesh,x,.3,630,.12,2.4,7,{.8F,.8F,.75F});box(mesh,x,2.7,630,1,.12,7,{.8F,.8F,.75F});}
    box(mesh,park.center_x,.03,park.center_z,park.width,.02,park.depth,{.36F,.43F,.26F});
    append(mesh,graphics::build_utility_facility_mesh(ui::UtilityFacilityKind::PocketPark,690,444,0));
    box(mesh,parking.center_x,.28,parking.center_z,parking.width,.08,parking.depth,{.24F,.25F,.25F});
    fence(mesh,school,2.4);fence(mesh,park,1.25);fence(mesh,parking,1.1);
    for(int i=0;i<13;++i)box(mesh,parking.center_x-21.6+i*3.6,.38,parking.center_z,.10,.02,24,{.75F,.75F,.69F});
    for(int i=0;i<8;++i) {
        const double x=parking.center_x-20+i*5.2;
        append(mesh,graphics::build_parked_road_vehicle_visual(std::uint8_t(i%2),x,parking.center_z+8,.4,pi*.5,
            {.38F+float(i%3)*.12F,.40F+float(i%2)*.13F,.43F,1},2));
    }
    // Low planted island, shrine approach and a plain, unbranded torii fallback.
    box(mesh,730,.28,604,5,.12,24,{.56F,.53F,.46F});
    for(double x:{727.,733.})box(mesh,x,.4,596,.4,4,.4,{.39F,.22F,.15F});
    box(mesh,730,4.4,596,8,.4,.6,{.28F,.20F,.15F});
    box(mesh,730,3.6,596,6.6,.28,.4,{.39F,.22F,.15F});
    // Mature overlapping crowns read as one shrine wood, leaving its approach open.
    for(unsigned i=0;i<280;++i) {
        const double a=random(i+8100)*2*pi,r=std::sqrt(random(i+8200));
        const double x=730+std::cos(a)*r*59,z=650+std::sin(a)*r*64;
        if(std::hypot(x-730,z-655)<13 || (std::abs(x-730)<6 && z<650))continue;
        tree(mesh,x,z,11+random(i+8300)*9,4+random(i+8400)*3,i+8500);
    }
    for(unsigned i=0;i<520;++i) {
        const double x=i<350 ? -450+random(i+8600)*2000 : -450+random(i+8600)*285;
        const double z=i<350 ? 995+random(i+8700)*450 : 130+random(i+8700)*900;
        tree(mesh,x,z,16+random(i+8800)*10,7+random(i+8900)*6,i+9000);
    }
    land_dressing(mesh);
    railside_dressing(mesh);
    // Ordinary pedestrian geometry, deliberately located on the public band.
    for(unsigned i=0;i<28;++i) {
        const double z=397+random(i+18000)*193;
        const double x=500-(z-388)*.48+(i%2?4.0:-4.0);
        graphics::product::Builder builder{mesh,x,height(x,z)+.2,z,random(i+19000)*2*pi,0};
        graphics::product::append_pedestrian(builder,random(i+20000)*5,i,
            {.22F+float(i%3)*.1F,.24F,.28F,1},false);
    }
    // Guarantee utility poles/wires even when optional road detail is streamed.
    const auto& utilities=utility_layout();
    for(std::size_t i=0;i<utilities.poles.size();++i) {
        const auto p=utilities.poles[i];const double y=height(p.x,p.y);
        box(mesh,p.x,y,p.y,.18,8.0,.18,{.40F,.41F,.39F});
        box(mesh,p.x,y+7.5,p.y,1.8,.12,.12,{.25F,.27F,.27F});
        if(utilities.avenue[i] && i%7==0)tree(mesh,p.x,p.y,8,2.2,i+840000);
    }
    for(auto span:utilities.wires) {
        const auto a=utilities.poles[span[0]],b=utilities.poles[span[1]];
        for(double shift:{-.6,0.,.6})cable(mesh,{a.x+shift,a.y},{b.x+shift,b.y},std::min(height(a.x,a.y),height(b.x,b.y))+7.6);
    }
    return mesh;
}
inline void trees(std::vector<world::PlacedProp>& props,const building::ParcelBuildingSystem&) {
    const auto plant=[&](double x,double z) {(void)world::place_prop(props,world::PropKind::Tree,x,z,random(props.size())*2*pi);};
    // Continuous forest canopy on the hills: jittered grid, ~12 m spacing.
    for(unsigned iz=0;iz<40;++iz)for(unsigned ix=0;ix<160;++ix) {
        const auto n=std::uint64_t(iz)*160+ix;
        const double x=-380+ix*12.+random(n+3000)*9,z=1000+iz*12.+random(n+4000)*9;
        if(random(n+4500)<.88)plant(x,z);
    }
    for(unsigned i=0;i<900;++i)plant(-420+random(i+5000)*230,200+random(i+6000)*780);
    for(int i=0;i<10;++i)plant(665+i*5.5,461);
    for(int i=0;i<14;++i)plant(505+i*9,699);
    // Street trees surround the open public lots, never a row through a house.
    for(int i=0;i<18;++i)plant(660+i*7.5,575);
}
} // namespace metroplex::app::keyart
