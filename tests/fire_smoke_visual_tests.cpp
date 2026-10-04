#include "engine/graphics/building_visual_event.h"
#include "engine/graphics/industrial_smoke.h"
#include "shaders/combustion_effects.h"

#include <array>
#include <cstring>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace metroplex::graphics;
namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
bool same_mesh(const RoadRenderMesh& a, const RoadRenderMesh& b) {
    return a.indices == b.indices && a.vertices.size() == b.vertices.size() &&
        (a.vertices.empty() || std::memcmp(a.vertices.data(), b.vertices.data(), a.vertices.size()*sizeof(RoadRenderVertex)) == 0);
}
RoadRenderMesh pitched_house() {
    RoadRenderMesh mesh;
    // Real wall/roof triangles plus an antenna vertex: a maximum-height box
    // would place the fire in the air, while the production ray tests must not.
    for (const std::array<float,3> point : {
            std::array<float,3>{-5,0,-4}, {5,0,-4}, {5,0,4}, {-5,0,4},
            {-5,4,-4}, {5,4,-4}, {5,4,4}, {-5,4,4}, {0,7,-4}, {0,7,4}, {0,30,0}}) {
        RoadRenderVertex vertex{};
        std::copy(point.begin(), point.end(), vertex.position);
        mesh.vertices.push_back(vertex);
    }
    mesh.indices={0,1,5,0,5,4, 1,2,6,1,6,5, 2,3,7,2,7,6, 3,0,4,3,4,7,
        4,5,8, 7,9,6, 4,8,9,4,9,7, 8,5,6,8,6,9};
    return mesh;
}
BuildingVisualEvent event() {
    BuildingVisualEvent e;
    e.building_id=9234;
    e.width=10;e.depth=8;e.height=7;e.fire_intensity=.8F;
    const auto sources=building_fire_surface_sources(pitched_house());
    require(sources.count==8,"actual pitched roof/facade intersections missing");
    e.surface_sources=sources.points;e.surface_source_count=sources.count;
    for (unsigned i=0;i<6;++i) {
        const float expected=7-std::abs(sources.points[i][0])*.6F-.015F;
        require(std::abs(sources.points[i][1]-expected)<1e-5F,
            "flame anchor follows antenna/bounding box instead of pitched roof");
    }
    return e;
}
void geometry_and_lifecycle() {
    const auto source=event();
    const std::array<SelectedBuildingVisualEvent,1> near_selection{{{source,0}}};
    const auto near_mesh=build_building_visual_event_mesh(near_selection);
    for (unsigned lod=0;lod<3;++lod) {
        const std::array<SelectedBuildingVisualEvent,1> selection{{{source,lod}}};
        const auto mesh=build_building_visual_event_mesh(selection);
        const unsigned anchors=lod==0?6:lod==1?4:2;
        const unsigned particles=lod==0?88:lod==1?32:8;
        require(mesh.vertices.size()==particles*4 && mesh.indices.size()==particles*6,
            "fire exceeded shipped LOD geometry budget");
        require(same_mesh(mesh,build_building_visual_event_mesh(selection)),
            "identical event/LOD regenerated different particle payload");
        for (const auto index:mesh.indices) require(index<mesh.vertices.size(),"particle index outside mesh");
        for (const auto& v:mesh.vertices) {
            for (const float p:v.position) require(std::isfinite(p),"nonfinite source coordinate");
            require(v.road_profile<=65535,"particle phase overflows packed field");
            require(v.asset_material==building_fire_smoke_marker ||
                v.asset_material==building_fire_flame_marker || v.asset_material==building_fire_ember_marker,
                "particle material is not dispatched to translucent fire path");
        }
        // Test the actual emitted phase/seed/scale payload, not invented ages.
        for (unsigned anchor=0;anchor<anchors;++anchor) {
            const auto& base=mesh.vertices[anchor*4];
            require(base.color[2]<0,"attached base wisp missing");
            const auto& original=near_mesh.vertices[(anchor*6/anchors)*4];
            require(base.road_flags==original.road_flags && base.road_profile==original.road_profile &&
                base.color[0]==original.color[0],
                "retained physical smoke source changes seed, phase or size across LOD");
            for (unsigned tier=0;tier<3;++tier) {
                const auto& puff=mesh.vertices[(anchors*(tier+1)+anchor)*4];
                require(puff.road_flags==base.road_flags && puff.color[0]==base.color[0],
                    "adjacent plume puffs disagree on trajectory, lifetime or scale");
                require(std::equal(std::begin(base.position),std::end(base.position),puff.position),
                    "new smoke births are scattered away from their authored source");
            }
            const float lifetime=8.5F+float(base.road_flags&255U)/255*2.5F;
            const float height=std::clamp(base.color[3]*2.3F,base.color[0]*6,base.color[0]*15);
            const float attached_radius=base.color[0]*.60F*(.68F+base.color[1]*.32F);
            require(combustion_attached_half_height(attached_radius,height)*1.8F >=
                combustion_smoke_rise(1.F/3)*height,
                "attached fire wisp does not overlap youngest moving puff at worst phase");
            for (unsigned frame=0;frame<1000;++frame) {
                const float t=float(frame)*.033F;
                float coverage=0;
                for (unsigned tier=0;tier<3;++tier) {
                    const auto& puff=mesh.vertices[(anchors*(tier+1)+anchor)*4];
                    const float age=combustion_age(t,float(puff.road_profile)/65536,lifetime);
                    coverage+=combustion_smoke_life(age);
                    require(age>=0 && age<1,"particle age leaves normalized life");
                    require(combustion_smoke_rise(age)>=0 && combustion_smoke_rise(age)<=1,
                        "particle escaped its bounded rise");
                }
                require(coverage>.85F,"stratified plume developed an all-particle death gap");
            }
        }
        if (lod<2) for (unsigned i=0;i<6;++i) {
            const auto& flame=mesh.vertices[(anchors*4+i)*4];
            require(flame.asset_material==building_fire_flame_marker,"flame section missing");
            require(std::equal(source.surface_sources[i].begin(),source.surface_sources[i].end(),flame.position),
                "flame source moved off the actual roof");
        }
    }
    require(combustion_smoke_life(0)==0 && combustion_smoke_life(1)==0,
        "particle wrap leaves nonzero opacity");
    require(combustion_smoke_life(.0001F)<.000011F && combustion_smoke_life(.9999F)<.000011F,
        "particle birth/death is discontinuous");
    require(combustion_smooth(0,.20F,1.0F/32)<.07F && combustion_smooth(0,.20F,0)==0,
        "smallest event intensity no longer fades ignition/extinction");
    for (unsigned i=0;i<1000;++i) {
        const float a=float(i)/1000,b=float(i+1)/1000;
        require(combustion_smoke_growth(b)>=combustion_smoke_growth(a),"smoke contracts as it ages");
    }
    require(combustion_detail(0,0,0)==0 && combustion_detail(3,360,0)==0 &&
        combustion_detail(3,0,.18F)==0,"Low/distant/subpixel particles kept extra noise octave");
    require(combustion_detail(2,50,.01F)==1,"resolved near High particle lost its detail");
    require(combustion_distance_fade(950,950)==0 && combustion_distance_fade(0,950)==1,
        "industrial distance fade no longer ends within its budget");
}
void industrial() {
    for (unsigned activity=0;activity<6;++activity) {
        RoadRenderMesh mesh,copy;
        append_industrial_smoke(mesh,1024,32,-2700,7523,activity);
        append_industrial_smoke(copy,1024,32,-2700,7523,activity);
        const auto count=std::min(activity,3U)*4;
        require(mesh.vertices.size()==count*4 && mesh.indices.size()==count*6,
            "industrial activity escaped 12-billboard cap");
        require(same_mesh(mesh,copy),"industrial smoke payload is nondeterministic");
        std::size_t covered=0;
        for (const auto& range:industrial_smoke_ranges(mesh.vertices,mesh.indices)) {
            covered+=range.count;
            require(range.maximum[1]>=39.5F && range.minimum[1]<=32,
                "industrial culling bounds exclude expanded plume");
        }
        require(covered==mesh.indices.size(),"industrial translucent pass lost triangles");
        if (!count) continue;
        for(unsigned step=0;step<1000;++step) {
            float coverage=0;
            for(unsigned p=0;p<count;++p) {
                const auto& v=mesh.vertices[p*4];
                require(v.road_flags==mesh.vertices[0].road_flags,"stack has incoherent per-puff drift seed");
                const float life=5.5F+float(v.road_flags&255U)/255;
                coverage+=combustion_smoke_life(combustion_age(step*.03F,float(v.road_profile)/65536,life));
            }
            require(coverage>1.0F,"lowest-activity industrial outlet detached between emissions");
        }
        for (unsigned step=0;step<=250;++step) {
            // In a side view, even the oldest possible youngest puff of a
            // four-puff outlet overlaps the source inside its soft silhouette.
            const float youngest=float(step)/1000;
            require(combustion_industrial_rise(youngest)*5-
                combustion_industrial_radius(youngest)*.8F<=.001F,
                "industrial plume leaves a spatial gap despite nonzero opacity");
        }
    }
    RoadRenderMesh invalid;
    append_industrial_smoke(invalid,std::numeric_limits<float>::quiet_NaN(),0,0,0,1000);
    require(invalid.vertices.empty(),"invalid industrial emitter produced geometry");
}
void bounded_selection() {
    RoadCamera camera;
    camera.distance=40;camera.world_height=40;
    std::vector<BuildingVisualEvent> events;
    for (unsigned i=0;i<20000;++i) {
        auto e=event();e.building_id=i+1;e.x=float(i%5000);e.z=float(i/5000)*5;
        events.push_back(e);
    }
    auto selected=select_building_visual_events(events,camera);
    require(selected.size()==128,"large disaster selection did not retain exactly 128 events");
    const auto eye=camera.eye_position();
    auto sorted=events;
    const auto distance2=[&](const BuildingVisualEvent& e) {
        return std::pow(e.x-eye[0],2)+std::pow(e.y+e.height-eye[1],2)+std::pow(e.z-eye[2],2);
    };
    std::sort(sorted.begin(),sorted.end(),[&](const auto& a,const auto& b) {
        const auto da=distance2(a),db=distance2(b);
        return da!=db ? da<db : a.building_id<b.building_id;
    });
    for (unsigned i=0;i<128;++i)
        require(selected[127-i].event.building_id==sorted[i].building_id,
            "bounded heap selected the wrong nearest building or draw order");
    auto reverse=events;std::reverse(reverse.begin(),reverse.end());
    require(selected==select_building_visual_events(reverse,camera),"fire selection depends on source iteration order");
    const auto mesh=build_building_visual_event_mesh(selected);
    require(mesh.vertices.size()<=45056 && mesh.indices.size()<=67584,"128-event payload exceeds previous maximum");
    std::vector<SelectedBuildingVisualEvent> excessive(20000,{event(),0});
    require(build_building_visual_event_mesh(excessive).vertices.size()==45056,
        "mesh entrypoint bypassed event budget");
    for (auto& e:events) e.fire_intensity=0;
    require(select_building_visual_events(events,camera).empty(),"extinguished events retain particles");
    events.resize(1);events[0]=event();events[0].surface_sources[2][1]=std::numeric_limits<float>::quiet_NaN();
    selected=select_building_visual_events(events,camera);
    require(selected.size()==1 && selected[0].event.surface_source_count==0,
        "invalid optional surface data did not fall back to footprint");
    require(selected==select_building_visual_events(events,camera),
        "invalid optional source caused an unchanged event to bypass the upload cache");
    events[0].fire_intensity=std::numeric_limits<float>::quiet_NaN();
    require(select_building_visual_events(events,camera).empty(),"NaN fire intensity entered particle payload");
    std::cout << "Maximum fire payload: " << mesh.vertices.size() << " vertices, " <<
        mesh.indices.size() << " indices, " << mesh.vertices.size()*(sizeof(RoadRenderVertex)+1)+
        mesh.indices.size()*sizeof(std::uint32_t) << " bytes including traffic tags\n";
}
}
int main() {
    try {
        geometry_and_lifecycle();industrial();bounded_selection();
        std::cout << "Fire/smoke native geometry, anchors, lifecycle, LOD and determinism passed\n";
        return 0;
    } catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
