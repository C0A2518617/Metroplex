#include "engine/graphics/road_render.h"
#include "engine/transport/road_corridor.h"
#include "engine/terrain/terrain_heightfield.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <map>
#include <numeric>
#include <numbers>
#include <queue>
#include <stdexcept>
#include <vector>

namespace {
using namespace metroplex;
using Point = transport::RoadGeometryPoint;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }

double distance(Point a, Point b) { return std::hypot(a.x-b.x,a.y-b.y); }
transport::RoadNetworkSource spokes(const std::vector<double>& degrees, double length=45.0,
    transport::RoadProfile profile=transport::RoadProfile::Collector) {
    transport::RoadNetworkSource roads;
    require(roads.add_node({1,{0,0},{}}),"root");
    for (std::size_t i=0;i<degrees.size();++i) {
        const auto angle=degrees[i]*std::numbers::pi/180.0;
        const auto id=static_cast<transport::RoadSourceNodeId>(i+2);
        require(roads.add_node({id,{length*std::cos(angle),length*std::sin(angle)}, {}}),"endpoint");
        require(roads.add_segment({static_cast<transport::RoadSegmentId>(i+1),1,id,profile}),"spoke");
    }
    return roads;
}

transport::RoadNetworkSource reverse_segments(const transport::RoadNetworkSource& source) {
    transport::RoadNetworkSource reversed;
    for (const auto& node:source.nodes()) require(reversed.add_node({node.id,node.position,{}}),"reverse node");
    for (auto segment:source.segments()) {
        std::swap(segment.from_node,segment.to_node);
        std::reverse(segment.geometry.begin(),segment.geometry.end());
        if (segment.curve) {
            std::swap(segment.curve->p0,segment.curve->p3);
            std::swap(segment.curve->p1,segment.curve->p2);
        }
        require(reversed.add_segment(segment),"reverse segment");
    }
    return reversed;
}
template<class Geometry> void require_resolved(const Geometry& geometry) {
    if constexpr (requires {geometry.unresolved_signal_sites;})
        require(geometry.unresolved_signal_sites==0,"unexpected unresolved signal site");
}
std::vector<Point> signal_bases(const graphics::RoadRenderMesh& mesh) {
    std::vector<Point> result;
    Point sum{}; unsigned count=0;
    for (const auto& v:mesh.vertices) {
        if (!(v.road_flags&graphics::RoadRenderTrafficSignal) || v.position[1]>=.5F) continue;
        sum.x+=v.position[0];sum.y+=v.position[2];
        if (++count==4) {result.push_back({sum.x/4,sum.y/4});sum={};count=0;}
    }
    require(count==0,"incomplete signal base");
    return result;
}
void signals() {
    for (const auto& angles:std::array<std::vector<double>,3>{
            std::vector<double>{0,.5,90,180,270},
            std::vector<double>{0,72,144,216,288},
            std::vector<double>{0,30,180}}) {
        const auto roads=spokes(angles);
        const auto geometry=graphics::build_road_junction_geometry(roads,*roads.find_node(1));
        require(geometry.mesh.traffic_signal_count==angles.size(),"required vehicle aspects lost");
        require(geometry.mesh.pedestrian_signal_count==angles.size(),"required pedestrian aspects lost");
        require_resolved(geometry);
        const auto bases=signal_bases(geometry.mesh);
        const auto reversed=reverse_segments(roads);
        const auto backwards=graphics::build_road_junction_geometry(reversed,*reversed.find_node(1));
        require_resolved(backwards);
        const auto reverse_bases=signal_bases(backwards.mesh);
        require(bases.size()==reverse_bases.size(),"reversal changed signal support count");
        for (auto p:bases) require(std::any_of(reverse_bases.begin(),reverse_bases.end(),
            [p](auto q){return distance(p,q)<1e-5;}),"reversal moved physical signal support");
        require(bases.size()==angles.size(),"required signal supports lost");
        for (std::size_t i=0;i<bases.size();++i) for (std::size_t j=i+1;j<bases.size();++j) {
            if (distance(bases[i],bases[j])<1.5) {
                std::cerr<<"signal separation="<<distance(bases[i],bases[j])<<'\n';
                require(false,"junction-wide signal clearance");
            }
        }
    }
}
void infeasible_site_reporting() {
    for (double length:{4.0,8.0}) {
        const auto roads=spokes({0,.5,90,180,270},length);
        const auto geometry=graphics::build_road_junction_geometry(roads,*roads.find_node(1));
        require(geometry.mesh.traffic_signal_count==5&&geometry.mesh.pedestrian_signal_count==5,
            "infeasible bay silently removed a required aspect");
        const auto bases=signal_bases(geometry.mesh);
        bool conflict=false;
        for(std::size_t i=0;i<bases.size();++i)for(std::size_t j=i+1;j<bases.size();++j)
            conflict|=distance(bases[i],bases[j])<1.5;
        const auto diagnosed=[]<class Geometry>(const Geometry& value,bool unresolved) {
            if constexpr(requires {value.unresolved_signal_sites;})
                require(!unresolved||value.unresolved_signal_sites>0,"infeasible layout reported as resolved");
        };
        diagnosed(geometry,conflict);
    }
}
void utility_footprints() {
    transport::RoadNetworkSource roads;
    require(roads.add_node({1,{-60,0},{}})&&roads.add_node({2,{60,0},{}}),"street endpoints");
    for (auto profile:{transport::RoadProfile::Local,transport::RoadProfile::Collector}) {
    if (roads.find_segment(1)) require(roads.remove_segment(1),"replace street profile");
    require(roads.add_segment({1,1,2,profile}),"street");
    const auto& runtime=transport::road_corridor_type(profile);
    const double vehicle_minimum=profile==transport::RoadProfile::Local?-2.5:-3.25;
    for (auto lod:{graphics::CorridorRenderLod::Near,graphics::CorridorRenderLod::Medium}) {
        const auto mesh=graphics::build_road_segment_mesh(roads,*roads.find_segment(1),nullptr,nullptr,nullptr,lod);
        require(mesh.utility_pole_count>=2,"local utility supports removed instead of fitted");
        require(mesh.utility_wire_span_count>0,"local supported cable connectivity lost");
        unsigned bases=0;
        for (const auto& vertex:mesh.vertices) {
            const auto element=(vertex.road_flags>>graphics::road_render_element_shift)&255U;
            if (!(vertex.road_flags&graphics::RoadRenderRoadsideProp) ||
                element!=graphics::road_render_colored_furniture_element || vertex.position[1]>.5F ||
                std::abs(vertex.color[0]-.58F)>1e-5F || std::abs(vertex.color[1]-.57F)>1e-5F) continue;
            ++bases;
            if (vertex.position[2]<-runtime.left_extent-1e-4 || vertex.position[2]>vehicle_minimum+1e-4) {
                std::cerr<<"utility base z="<<vertex.position[2]<<'\n';
                require(false,"utility footprint leaves its authored sidewalk");
            }
        }
        require(bases>0,"utility base fixture missing");
        if (profile==transport::RoadProfile::Collector) {
            for (const auto& vertex:mesh.vertices) {
                if (!(vertex.road_flags&graphics::RoadRenderRoadsideProp) || vertex.position[1]>.5F ||
                    std::abs(vertex.color[0]-.58F)>1e-5F || std::abs(vertex.color[1]-.57F)>1e-5F) continue;
                require(vehicle_minimum-vertex.position[2]>=1.2-1e-4,"Collector support leaves less than 1.2 m clear");
            }
        }
    }
    }
}

struct Triangle {Point a,b,c;};
std::vector<Triangle> walking_triangles(const graphics::RoadRenderMesh& mesh) {
    std::vector<Triangle> result;
    for (std::size_t i=0;i+2<mesh.indices.size();i+=3) {
        const auto& a=mesh.vertices[mesh.indices[i]];
        const auto element=(a.road_flags>>graphics::road_render_element_shift)&255U;
        if (element!=static_cast<unsigned>(corridor::CorridorElementType::Sidewalk) ||
            (a.road_flags&(graphics::RoadRenderCurbFace|graphics::RoadRenderRoadsideProp|
                graphics::RoadRenderTrafficSignal|graphics::RoadRenderStreetLight)))continue;
        const auto& b=mesh.vertices[mesh.indices[i+1]];
        const auto& c=mesh.vertices[mesh.indices[i+2]];
        result.push_back({{a.position[0],a.position[2]}, {b.position[0],b.position[2]},
            {c.position[0],c.position[2]}});
    }
    return result;
}
std::vector<Triangle> obstacle_triangles(const graphics::RoadRenderMesh& mesh) {
    std::vector<Triangle> result;
    for (std::size_t i=0;i+2<mesh.indices.size();i+=3) {
        const auto& a=mesh.vertices[mesh.indices[i]];
        const auto& b=mesh.vertices[mesh.indices[i+1]];
        const auto& c=mesh.vertices[mesh.indices[i+2]];
        if (!(a.road_flags&(graphics::RoadRenderRoadsideProp|graphics::RoadRenderTrafficSignal|
            graphics::RoadRenderStreetLight)) || std::max({a.position[1],b.position[1],c.position[1]})>2.4F)continue;
        result.push_back({{a.position[0],a.position[2]}, {b.position[0],b.position[2]},
            {c.position[0],c.position[2]}});
    }
    return result;
}
bool contains(const std::vector<Triangle>& triangles,Point p) {
    const auto cross=[p](Point a,Point b) {return (b.x-a.x)*(p.y-a.y)-(b.y-a.y)*(p.x-a.x);};
    for (const auto& t:triangles) {
        const auto a=cross(t.a,t.b),b=cross(t.b,t.c),c=cross(t.c,t.a);
        const auto area=(t.b.x-t.a.x)*(t.c.y-t.a.y)-(t.b.y-t.a.y)*(t.c.x-t.a.x);
        if (std::abs(area)>1e-8 && ((a>=-1e-6&&b>=-1e-6&&c>=-1e-6)||
            (a<=1e-6&&b<=1e-6&&c<=1e-6)))return true;
    }
    return false;
}
void curved_utility_supports() {
    // The gentle curve has real supported spans in the original renderer
    // (5 poles / 1 span). Preserve that connectivity. The sharp curve already
    // had 6 poles / 0 spans: the straight chords cut road-owned land, so do not
    // require an unsafe new connection merely to satisfy a count assertion.
    for (const double rise:{.5,30.0}) {
        transport::RoadNetworkSource roads;
        require(roads.add_node({1,{-60,0},{}})&&roads.add_node({2,{60,0},{}}),"curved endpoints");
        transport::RoadSourceSegment segment{1,1,2,transport::RoadProfile::Local};
        segment.curve=transport::RoadCubicBezier{{-60,0},{-40,rise},{40,rise},{60,0}};
        require(roads.add_segment(segment),"curved street");
        const auto reversed=reverse_segments(roads);
        for (const auto* source:std::array<const transport::RoadNetworkSource*,2>{&roads,&reversed})
        for (auto lod:{graphics::CorridorRenderLod::Near,graphics::CorridorRenderLod::Medium}) {
            const auto mesh=graphics::build_road_segment_mesh(*source,*source->find_segment(1),
                nullptr,nullptr,nullptr,lod);
            require(mesh.utility_pole_count>=2,"curved supported poles removed");
            if (rise<1.0) require(mesh.utility_wire_span_count>0,"previously connected curve lost its spans");
            const auto walking=walking_triangles(mesh);
            for (const auto& vertex:mesh.vertices) {
                if (!(vertex.road_flags&graphics::RoadRenderRoadsideProp)||vertex.position[1]>.5F ||
                    std::abs(vertex.color[0]-.58F)>1e-5F||std::abs(vertex.color[1]-.57F)>1e-5F)continue;
                require(contains(walking,{vertex.position[0],vertex.position[2]}),"curved pole lost actual walking support");
            }
        }
    }
}
void supported_signals() {
    for (const auto& angles:std::array<std::vector<double>,3>{
            std::vector<double>{0,.5,90,180,270},
            std::vector<double>{0,72,144,216,288},std::vector<double>{0,30,180}}) {
        const auto roads=spokes(angles);
        graphics::RoadNodeRenderCache cache;cache.mark_all_dirty(roads);cache.rebuild(roads);
        const auto* junction=cache.find(1);require(junction!=nullptr,"support junction absent");
        auto triangles=walking_triangles(junction->mesh);
        for (const auto& road:roads.segments()) {
            const auto mesh=graphics::build_road_segment_mesh(roads,road,nullptr,nullptr,nullptr,
                graphics::CorridorRenderLod::Near,cache.find_segment_cutbacks(road.id));
            const auto more=walking_triangles(mesh);triangles.insert(triangles.end(),more.begin(),more.end());
        }
        for (const auto& vertex:junction->mesh.vertices) {
            if (!(vertex.road_flags&graphics::RoadRenderTrafficSignal)||vertex.position[1]>=.5F)continue;
            require(contains(triangles,{vertex.position[0],vertex.position[2]}),
                "signal base lacks actual clipped walking support");
        }
    }
}
void reservation_invalidation() {
    auto roads=spokes({0,.5,90,180,270});
    graphics::RoadNodeRenderCache cache;cache.mark_all_dirty(roads);cache.rebuild(roads);
    require(roads.remove_segment(2),"remove acute fork");cache.mark_segment_removed(2);cache.rebuild(roads);
    graphics::RoadNodeRenderCache fresh;fresh.mark_all_dirty(roads);fresh.rebuild(roads);
    for (const auto& road:roads.segments()) {
        const auto* a=cache.find_segment_cutbacks(road.id);const auto* b=fresh.find_segment_cutbacks(road.id);
        require(a&&b&&a->from&&b->from,"updated endpoint missing");
        // Remain baseline-compilable so the unchanged library can demonstrate
        // the original failures. In the repaired API this comparison is mandatory.
        const auto equal=[]<class Endpoint>(const Endpoint& left,const Endpoint& right) {
            if constexpr(requires {left.furniture_reservations;}) {
                require(left.furniture_reservations.size()==right.furniture_reservations.size(),"stale reservation count");
                for(std::size_t i=0;i<left.furniture_reservations.size();++i)
                    require(distance(left.furniture_reservations[i].position,right.furniture_reservations[i].position)<1e-8 &&
                        left.furniture_reservations[i].radius==right.furniture_reservations[i].radius,"stale shared reservation");
            }
        };
        equal(*a->from,*b->from);
    }
}
void distant_endpoint_invalidation() {
    auto roads=spokes({0,.5,90,180,270},21.0);
    graphics::RoadNodeRenderCache cached;cached.mark_all_dirty(roads);cached.rebuild(roads);
    cached.mark_segment_modified(1);
    require(cached.rebuild(roads).dirty_nodes==2,"unchanged far degree broadened local invalidation");
    const auto end=roads.find_node(3)->position;
    const double angle=.5*std::numbers::pi/180.0;
    require(roads.add_node({100,{end.x+30*std::cos(angle),end.y+30*std::sin(angle)}, {}}),"extended endpoint");
    require(roads.add_segment({6,3,100,transport::RoadProfile::Collector}),"extended road");
    cached.mark_segment_created(6);cached.rebuild(roads);
    graphics::RoadNodeRenderCache fresh;fresh.mark_all_dirty(roads);fresh.rebuild(roads);
    const auto* a=cached.find(1);const auto* b=fresh.find(1);
    require(a&&b,"central junction lost");
    const auto old_bases=signal_bases(a->mesh),new_bases=signal_bases(b->mesh);
    require(old_bases.size()==new_bases.size(),"distant topology changed cached aspect count");
    for(auto p:old_bases) require(std::any_of(new_bases.begin(),new_bases.end(),
        [p](auto q){return distance(p,q)<1e-6;}),"distant endpoint edit left stale central signal geometry");
    for(const auto& arm:a->approaches) {
        const auto expected=std::find_if(b->approaches.begin(),b->approaches.end(),
            [&](const auto& other){return arm.segment_id==other.segment_id;});
        require(expected!=b->approaches.end(),"cached approach lost");
        require(arm.cutback.furniture_reservations.size()==expected->cutback.furniture_reservations.size(),
            "distant endpoint edit left stale reservation count");
        for(std::size_t i=0;i<arm.cutback.furniture_reservations.size();++i)
            require(distance(arm.cutback.furniture_reservations[i].position,
                expected->cutback.furniture_reservations[i].position)<1e-8,"distant endpoint edit left stale reservations");
    }
    require(roads.add_node({101,{end.x,end.y+30}, {}}),"second extension endpoint");
    require(roads.add_segment({7,3,101,transport::RoadProfile::Collector}),"second extension");
    cached.mark_segment_created(7);
    require(cached.rebuild(roads).dirty_nodes==2,"degree 2 to 3 unnecessarily invalidated distant nodes");
    require(roads.remove_segment(7),"remove second extension");cached.mark_segment_removed(7);
    require(cached.rebuild(roads).dirty_nodes==2,"degree 3 to 2 unnecessarily invalidated distant nodes");
    require(roads.remove_segment(6),"restore terminal endpoint");cached.mark_segment_removed(6);cached.rebuild(roads);
    graphics::RoadNodeRenderCache restored;restored.mark_all_dirty(roads);restored.rebuild(roads);
    const auto cached_bases=signal_bases(cached.find(1)->mesh);
    const auto restored_bases=signal_bases(restored.find(1)->mesh);
    require(cached_bases.size()==restored_bases.size(),"terminal restoration left stale aspects");
    for(auto p:cached_bases)require(std::any_of(restored_bases.begin(),restored_bases.end(),
        [p](auto q){return distance(p,q)<1e-6;}),"degree 2 to 1 left stale signal sites");
}
void terminal_cutback_invalidation() {
    for(const auto lod:{graphics::CorridorRenderLod::Near,
        graphics::CorridorRenderLod::Medium,graphics::CorridorRenderLod::Far}) {
        auto roads=spokes({0,20,180});
        graphics::RoadNodeRenderCache cached;cached.set_detail_level(lod);
        cached.mark_all_dirty(roads);cached.rebuild(roads);
        const auto before=cached.find_segment_cutbacks(1)->from->distance;
        require(before>25.,"terminal acute approach did not use its available space");
        require(roads.add_node({100,{90,0},{}})&&
            roads.add_segment({100,2,100,transport::RoadProfile::Collector}),"extend acute terminal");
        cached.mark_segment_created(100);cached.rebuild(roads);
        graphics::RoadNodeRenderCache fresh;fresh.set_detail_level(lod);
        fresh.mark_all_dirty(roads);fresh.rebuild(roads);
        const auto after=cached.find_segment_cutbacks(1)->from->distance;
        require(after<before&&std::abs(after-fresh.find_segment_cutbacks(1)->from->distance)<1e-8,
            "terminal extension left stale acute cutback at a render LOD");
        require(roads.remove_segment(100),"restore acute terminal");
        cached.mark_segment_removed(100);cached.rebuild(roads);
        require(std::abs(cached.find_segment_cutbacks(1)->from->distance-before)<1e-8,
            "terminal restoration left stale acute cutback at a render LOD");
    }
}
void sloped_cabinet_footings() {
    for(double grade:{.10,-.10}) {
        terrain::TerrainConfig config{};config.resolution=129;config.sample_spacing=1.0;
        config.fixture=terrain::TerrainFixture::Flat;config.water_level=-100;
        terrain::TerrainHeightfield terrain(config);
        auto& page=terrain.ensure_resident({0,0});
        for(unsigned z=0;z<129;++z)for(unsigned x=0;x<129;++x)
            page.heights[static_cast<std::size_t>(z)*129+x]=static_cast<float>(20.0+grade*x);
        for(const bool reverse:{false,true}) {
        unsigned checked=0;
        for(transport::RoadSegmentId id=1;id<=12&&checked==0;++id) {
            transport::RoadNetworkSource roads;
            require(roads.add_node({1,{10,64},{}})&&roads.add_node({2,{110,64},{}}),"graded road endpoints");
            require(roads.add_segment({id,reverse?2U:1U,reverse?1U:2U,transport::RoadProfile::Collector}),"graded road");
            const auto mesh=graphics::build_road_segment_mesh(roads,*roads.find_segment(id),nullptr,&terrain);
            const auto walk=walking_triangles(mesh);
            unsigned found=0;
            for(std::size_t i=0;i+7<mesh.vertices.size();++i) {
                const auto& v=mesh.vertices[i];
                if(!(v.road_flags&graphics::RoadRenderRoadsideProp)||
                    ((v.road_flags>>graphics::road_render_element_shift)&255U)!=
                        static_cast<unsigned>(corridor::CorridorElementType::Separator)||
                    std::abs(v.color[0]-.48F)>1e-5F)continue;
                bool cabinet=true;
                for(std::size_t c=0;c<4;++c) {
                    const auto& bottom=mesh.vertices[i+c];const auto& top=mesh.vertices[i+c+4];
                    cabinet &= bottom.road_flags==v.road_flags&&top.road_flags==v.road_flags&&
                        std::abs(top.position[1]-bottom.position[1]-.78F)<1e-4F&&
                        std::abs(top.position[0]-bottom.position[0])<1e-5F&&
                        std::abs(top.position[2]-bottom.position[2])<1e-5F;
                }
                if(!cabinet)continue;
                ++found;
                require(i>=8,"cabinet fitted footing missing");
                double highest_ground=-1e9;
                for(std::size_t c=0;c<4;++c) {
                    const auto& corner=mesh.vertices[i+c];
                    const auto& roof=mesh.vertices[i+c+4];
                    const auto& footing=mesh.vertices[i-8+c];
                    const auto& footing_top=mesh.vertices[i-4+c];
                    require(contains(walk,{corner.position[0],corner.position[2]}),"cabinet footprint leaves actual sidewalk");
                    const double expected=20.0+grade*corner.position[0]+graphics::road_surface_render_offset+
                        graphics::road_sidewalk_render_height(10.0);
                    highest_ground=std::max(highest_ground,expected);
                    require(std::abs(footing.position[0]-corner.position[0])<1e-5&&
                        std::abs(footing.position[2]-corner.position[2])<1e-5,"footing footprint differs from cabinet");
                    require(std::abs(footing.position[1]-expected)<1e-4,"cabinet footing uses an obsolete terrain position");
                    require(std::abs(footing_top.position[1]-corner.position[1])<1e-5,"cabinet floats above fitted plinth");
                    require(std::abs(corner.position[1]-mesh.vertices[i].position[1])<1e-5&&
                        std::abs(roof.position[1]-mesh.vertices[i+4].position[1])<1e-5,"cabinet floor or roof is tilted");
                }
                require(std::abs(mesh.vertices[i].position[1]-(highest_ground+.02))<1e-4,
                    "cabinet level base does not match its current terrain footprint");
                i+=7;
            }
            require(found==mesh.ground_equipment_count,"cabinet test did not inspect each actual box");
            checked+=found;
        }
        require(checked>0,"graded cabinet fixture missing (count reduction cannot pass)");
        }
    }
}
std::vector<std::array<Point,4>> cabinet_footprints(const graphics::RoadRenderMesh& mesh) {
    std::vector<std::array<Point,4>> result;
    for(std::size_t i=0;i+7<mesh.vertices.size();++i) {
        const auto& v=mesh.vertices[i];
        if(!(v.road_flags&graphics::RoadRenderRoadsideProp)||
            ((v.road_flags>>graphics::road_render_element_shift)&255U)!=
                static_cast<unsigned>(corridor::CorridorElementType::Separator)||
            std::abs(v.color[0]-.48F)>1e-5F)continue;
        bool cabinet=true;
        for(std::size_t c=0;c<4;++c) {
            const auto& bottom=mesh.vertices[i+c];const auto& top=mesh.vertices[i+c+4];
            cabinet &= bottom.road_flags==v.road_flags&&top.road_flags==v.road_flags&&
                std::abs(top.position[1]-bottom.position[1]-.78F)<1e-4F&&
                std::abs(top.position[0]-bottom.position[0])<1e-5F&&
                std::abs(top.position[2]-bottom.position[2])<1e-5F;
        }
        if(!cabinet)continue;
        std::array<Point,4> corners{};
        for(std::size_t c=0;c<4;++c)corners[c]={mesh.vertices[i+c].position[0],mesh.vertices[i+c].position[2]};
        result.push_back(corners);i+=7;
    }
    require(result.size()==mesh.ground_equipment_count,"cabinet footprint extraction missed an object");
    return result;
}
void clipped_cabinet_relocation() {
    for(transport::RoadSegmentId id=1;id<=12;++id) {
        transport::RoadNetworkSource roads;
        require(roads.add_node({1,{0,0},{}})&&roads.add_node({2,{120,0},{}}),"cabinet gap endpoints");
        require(roads.add_segment({id,1,2,transport::RoadProfile::Collector}),"cabinet gap road");
        graphics::RoadSegmentCutbacks cutbacks;cutbacks.from=graphics::RoadSegmentEndpointCutback{};
        const auto before=graphics::build_road_segment_mesh(roads,*roads.find_segment(id),nullptr,nullptr,nullptr,
            graphics::CorridorRenderLod::Near,&cutbacks);
        const auto original=cabinet_footprints(before);
        if(original.empty())continue;
        const auto& p=original.front();
        // A small interior hole misses every corner and the box center. It
        // must still invalidate the entire original cabinet footprint.
        const Point hole{p[0].x+.75*(p[1].x-p[0].x)+.75*(p[3].x-p[0].x),
            p[0].y+.75*(p[1].y-p[0].y)+.75*(p[3].y-p[0].y)};
        cutbacks.from->carriageway_exclusions.push_back({Point{hole.x-.02,hole.y-.02},
            {hole.x+.02,hole.y-.02},{hole.x+.02,hole.y+.02},{hole.x-.02,hole.y+.02}});
        const auto after=graphics::build_road_segment_mesh(roads,*roads.find_segment(id),nullptr,nullptr,nullptr,
            graphics::CorridorRenderLod::Near,&cutbacks);
        require(after.ground_equipment_count==before.ground_equipment_count,"feasible cabinet was deleted instead of relocated");
        require(after.utility_pole_count==before.utility_pole_count&&after.utility_wire_span_count==before.utility_wire_span_count,
            "cabinet relocation changed utility connectivity");
        for(const auto& footprint:cabinet_footprints(after)) {
            double min_x=footprint[0].x,max_x=min_x,min_z=footprint[0].y,max_z=min_z;
            for(auto corner:footprint) {min_x=std::min(min_x,corner.x);max_x=std::max(max_x,corner.x);
                min_z=std::min(min_z,corner.y);max_z=std::max(max_z,corner.y);}
            require(max_x<=hole.x-.02||min_x>=hole.x+.02||max_z<=hole.y-.02||min_z>=hole.y+.02,
                "cabinet straddles a clipped gap despite supported corners");
        }
        return;
    }
    require(false,"cabinet gap fixture has no real cabinets");
}
// Conservative fixed-resolution configuration-space test: a route must carry
// a 1.2 m disk, not merely connect two individually covered sample points.
void acute_walkway_at(double angle) {
    const auto roads=spokes({0,angle,180});
    graphics::RoadNodeRenderCache cache;cache.mark_all_dirty(roads);cache.rebuild(roads);
    const auto* junction=cache.find(1);require(junction!=nullptr,"acute junction absent");
    auto triangles=walking_triangles(junction->mesh);
    auto obstacles=obstacle_triangles(junction->mesh);
    for (const auto& road:roads.segments()) {
        const auto mesh=graphics::build_road_segment_mesh(roads,road,nullptr,nullptr,nullptr,
            graphics::CorridorRenderLod::Near,cache.find_segment_cutbacks(road.id));
        const auto more=walking_triangles(mesh);triangles.insert(triangles.end(),more.begin(),more.end());
        const auto props=obstacle_triangles(mesh);obstacles.insert(obstacles.end(),props.begin(),props.end());
    }
    constexpr double step=.1,min_x=0,min_z=0;constexpr int nx=450,nz=200;
    std::vector<bool> occupied(nx*nz),safe(nx*nz),seen(nx*nz);
    const auto point=[](int x,int z){return Point{min_x+x*step,min_z+z*step};};
    for(int z=0;z<nz;++z)for(int x=0;x<nx;++x)occupied[z*nx+x]=contains(triangles,point(x,z))&&!contains(obstacles,point(x,z));
    // Add half a cell diagonal to the disk, avoiding optimistic raster gaps.
    const double radius=.6+step*.7071067811865476;
    for(int z=7;z<nz-7;++z)for(int x=7;x<nx-7;++x) {
        bool fits=true;
        for(int dz=-7;dz<=7&&fits;++dz)for(int dx=-7;dx<=7;++dx)
            if(std::hypot(dx*step,dz*step)<=radius && !occupied[(z+dz)*nx+x+dx]){fits=false;break;}
        safe[z*nx+x]=fits;
    }
    const auto port=[&](transport::RoadSegmentId id,bool positive) {
        const auto& arm=*std::find_if(junction->approaches.begin(),junction->approaches.end(),
            [id](const auto& a){return a.segment_id==id;});
        const auto d=arm.outward_direction;
        const double lateral=positive?4.125:-4.125;
        return Point{arm.cutback.center.x+d.x*2-d.y*lateral,
            arm.cutback.center.y+d.y*2+d.x*lateral};
    };
    const auto cell=[&](Point p){return static_cast<int>(std::lround((p.y-min_z)/step))*nx+
        static_cast<int>(std::lround((p.x-min_x)/step));};
    const int begin=cell(port(1,true)),end=cell(port(2,false));
    require(begin>=0&&begin<nx*nz&&end>=0&&end<nx*nz,"acute port outside test bounds");
    require(safe[begin]&&safe[end],"acute mouth cannot carry requested walking width");
    std::queue<int> pending;pending.push(begin);seen[begin]=true;
    while(!pending.empty()) {
        const int here=pending.front();pending.pop();
        for(int delta:{-1,1,-nx,nx}) {const int next=here+delta;
            if(next>=0&&next<nx*nz&&safe[next]&&!seen[next]){seen[next]=true;pending.push(next);}}
    }
    require(seen[end],"acute walking band has no connected 1.2 m route");
}
void acute_walkway() {
    for(const double angle:{15.,20.,25.,30.,45.})acute_walkway_at(angle);
}
void no_detached_corner_islands() {
    for(const auto& angles:std::array<std::vector<double>,3>{
        std::vector<double>{0,.5,90,180,270},std::vector<double>{0,15,180},
        std::vector<double>{0,70,180,250}})
    for(const double length:{12.,45.}) {
        const auto roads=spokes(angles,length);
        const auto junction=graphics::build_road_junction_geometry(roads,*roads.find_node(1));
        const auto triangles=walking_triangles(junction.mesh);
        std::vector<std::size_t> parent(triangles.size());
        std::iota(parent.begin(),parent.end(),0U);
        const auto root=[&](std::size_t i) {while(parent[i]!=i)i=parent[i];return i;};
        std::map<std::pair<long long,long long>,std::size_t> vertices;
        std::vector<bool> attached(triangles.size(),false);
        for(std::size_t i=0;i<triangles.size();++i)for(const auto p:{triangles[i].a,triangles[i].b,triangles[i].c}) {
            const auto [found,inserted]=vertices.try_emplace(
                std::pair{std::llround(p.x*100.),std::llround(p.y*100.)},i);
            if(!inserted)parent[root(i)]=root(found->second);
            for(const auto& approach:junction.approaches) {
                const auto delta=Point{p.x-approach.cutback.center.x,p.y-approach.cutback.center.y};
                if(std::abs(delta.x*approach.outward_direction.x+delta.y*approach.outward_direction.y)<.05)
                    attached[i]=true;
            }
        }
        for(std::size_t i=0;i<triangles.size();++i)if(attached[i])attached[root(i)]=true;
        for(std::size_t i=0;i<triangles.size();++i)
            require(attached[root(i)],"clipped junction left a detached raised corner island");
    }
}
}
int main() {
    unsigned failed=0;
    for(const auto& [name,test]:std::array<std::pair<const char*,void(*)()>,12>{
        std::pair{"signals",&signals}, {"utility footprints",utility_footprints}, {"acute walk",acute_walkway}, {"supported signals",supported_signals},
        {"reservation invalidation",reservation_invalidation}, {"curved utility supports",curved_utility_supports},
        {"infeasible site reporting",infeasible_site_reporting},
        {"terminal cutback invalidation",terminal_cutback_invalidation},
        {"distant endpoint invalidation",distant_endpoint_invalidation}, {"sloped cabinet footings",sloped_cabinet_footings},
        {"clipped cabinet relocation",clipped_cabinet_relocation},
        {"no detached corner islands",no_detached_corner_islands}}) {
        try {test();std::cout<<name<<": passed\n";}catch(const std::exception& e){++failed;std::cerr<<name<<": "<<e.what()<<'\n';}
    }
    return failed?1:0;
}
