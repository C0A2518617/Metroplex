#include "engine/graphics/road_render.h"
#include <algorithm>
#include <iostream>
#include <stdexcept>
using namespace metroplex;
using graphics::RoadRenderPageCache;
const graphics::RoadRenderPage* segment_page(const RoadRenderPageCache& cache,bool far) {
    for(const auto* page:cache.pages())
        if(page->segment_count && (page->bounds.minimum_x>1000.0)==far)return page;
    return nullptr;
}
bool same_mesh(const graphics::RoadRenderMesh& a,const graphics::RoadRenderMesh& b) {
    if(a.indices!=b.indices || a.vertices.size()!=b.vertices.size())return false;
    for(std::size_t i=0;i<a.vertices.size();++i) {
        const auto& x=a.vertices[i];const auto& y=b.vertices[i];
        if(!std::equal(std::begin(x.position),std::end(x.position),std::begin(y.position)) ||
            !std::equal(std::begin(x.color),std::end(x.color),std::begin(y.color)) ||
            x.road_flags!=y.road_flags || x.road_profile!=y.road_profile)return false;
    }
    return true;
}
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
int main(){try{
    transport::RoadNetworkSource source;
    const std::array<transport::RoadSourceNode,4> nodes{{{1,{0,0},{}},{2,{100,0},{}},
        {3,{2000,0},{}},{4,{2100,0},{}}}};
    for(const auto& node:nodes)require(source.add_node(node),"node add");
    require(source.add_segment({1,1,2,transport::RoadProfile::Local}),"near road add");
    require(source.add_segment({2,3,4,transport::RoadProfile::Local}),"far road add");
    RoadRenderPageCache baseline,mixed;
    baseline.mark_all_dirty(source);baseline.rebuild_geometry(source);
    mixed.set_detail_focus(std::array<double,3>{50,0,200});
    mixed.mark_all_dirty(source);mixed.rebuild_geometry(source);
    auto* near=segment_page(mixed,false);auto* far=segment_page(mixed,true);
    require(near&&far&&mixed.metrics().segments==2,"all roads must remain");
    require(same_mesh(near->mesh,segment_page(baseline,false)->mesh),"near geometry changed");
    require(!far->mesh.indices.empty()&&far->mesh.vertices.size()<segment_page(baseline,true)->mesh.vertices.size(),"far pavement absent or not simplified");
    const auto revision=near->geometry_revision;
    require(!mixed.set_detail_focus(std::array<double,3>{50,0,200}),"unchanged focus invalidated");
    mixed.rebuild_geometry(source);
    require(mixed.metrics().dirty_segments==0&&segment_page(mixed,false)->geometry_revision==revision,"stationary camera rebuilt roads");
    require(mixed.set_detail_focus(std::array<double,3>{2050,0,200}),"pan not invalidated");
    mixed.rebuild_geometry(source);
    require(mixed.metrics().segments==2&&mixed.metrics().dirty_segments==2,"pan lost road or missed invalidation");
    require(same_mesh(segment_page(mixed,true)->mesh,segment_page(baseline,true)->mesh),"pan did not restore near detail");
    require(!segment_page(mixed,false)->mesh.indices.empty(),"pan removed old road");
    mixed.mark_modified(1);mixed.rebuild_geometry(source);
    require(mixed.metrics().segments==2&&!segment_page(mixed,false)->mesh.indices.empty(),"normal edit lost far pavement");
    mixed.set_detail_focus(std::nullopt);mixed.rebuild_geometry(source);
    require(same_mesh(segment_page(mixed,false)->mesh,segment_page(baseline,false)->mesh),"default restoration differs");
    bool rejected=false;try{mixed.set_detail_focus(std::array<double,3>{0,0,0});}catch(const std::invalid_argument&){rejected=true;}
    require(rejected,"invalid radius accepted");
    // A long curved road crossing the focus cannot be classified by midpoint
    // or endpoints alone. Its conservative control hull must keep near detail.
    transport::RoadNetworkSource curved;
    curved.add_node({1,{2000,-100},{}});curved.add_node({2,{2000,100},{}});
    transport::RoadSourceSegment road{1,1,2,transport::RoadProfile::Local};
    road.curve=transport::RoadCubicBezier{{2000,-100},{-100,-100},{-100,100},{2000,100}};
    curved.add_segment(road);RoadRenderPageCache normal_curve,focused_curve;
    normal_curve.mark_all_dirty(curved);normal_curve.rebuild_geometry(curved);
    focused_curve.set_detail_focus(std::array<double,3>{0,0,200});
    focused_curve.mark_all_dirty(curved);focused_curve.rebuild_geometry(curved);
    require(normal_curve.metrics().vertices==focused_curve.metrics().vertices,"crossing curve incorrectly simplified");
    std::cout<<"PASS: all roads retained; near geometry identical; far pavement; pan promotion/demotion; stationary reuse; normal edit; default restoration; curved-road hull\n";
    return 0;
}catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}}
