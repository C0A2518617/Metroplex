#include "engine/graphics/actor_geometry_monitor.h"
#include "engine/graphics/road_activity.h"
#include <chrono>
#include <cstring>
#include <fstream>
#include <future>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace metroplex::graphics;
namespace {
void require(bool condition,const char* message){if(!condition)throw std::runtime_error(message);}
std::shared_ptr<RoadRenderMesh> mesh(std::size_t count=3000U) {
    auto result=std::make_shared<RoadRenderMesh>();
    RoadRenderVertex v{};v.position[0]=123.25F;v.color[3]=1.F;
    v.road_profile=0x20000200U;v.road_flags=0x9501U;
    result->vertices.resize(count,v);result->indices={0,1,2};return result;
}
ActorGeometryContext context() {
    ActorGeometryContext c;c.stage="synthetic-test";c.source_stamp=1234567;
    c.terrain_seed=998877;c.generator_version=6;c.template_key=3;
    c.tick=246;c.tick_known=true;c.visual_time=12.3;c.compact_instances=true;
    c.camera={100,50,200};c.bounds={-10,-20,30,40};return c;
}
std::size_t report_count(const std::filesystem::path& directory) {
    if(!std::filesystem::exists(directory))return 0;
    std::size_t count=0;for(const auto& e:std::filesystem::directory_iterator(directory))
        if(e.path().extension()==".json")++count;return count;
}
void healthy(const std::filesystem::path& root) {
    configure_actor_geometry_reporting(root/"healthy","test-injected");
    auto value=mesh(16'384);const auto before=value->vertices;
    ActorGeometryMonitor monitor;const auto c=context();
    for(unsigned i=0;i<100;++i)monitor.check_shared(value,c);
    require(monitor.stats().full_checks==1 && monitor.stats().checked_vertices==value->vertices.size(),
        "shared template must not be rescanned in full per publication");
    require(std::memcmp(before.data(),value->vertices.data(),before.size()*sizeof(RoadRenderVertex))==0,
        "monitor changed healthy geometry");
    std::weak_ptr<const RoadRenderMesh> lifetime=value;value.reset();
    require(lifetime.expired(),"monitor must not retain geometry ownership");
    require(!std::filesystem::exists(root/"healthy"),"healthy monitoring touched the filesystem");
}
void retained_corruption(const std::filesystem::path& root) {
    configure_actor_geometry_reporting(root/"retained","test-injected \"quoted\"\nidentity");
    auto value=mesh();ActorGeometryMonitor monitor;auto c=context();
    monitor.check_shared(value,c);value->vertices[2801].road_flags&=~0x8000U;
    const auto corrupt=value->vertices;
    c.stage="synthetic-retained-patrol";
    for(unsigned call=0;call<200;++call)
        require(monitor.sample_shared(value,c,17U)<=17U,"sample exceeded vertex budget");
    require(monitor.stats().full_checks==1 && monitor.stats().anomalies==1,
        "rotating patrol failed to find retained corruption or repeated the event");
    require(report_count(root/"retained")==1,"retained anomaly not automatically saved");
    require(std::memcmp(corrupt.data(),value->vertices.data(),corrupt.size()*sizeof(RoadRenderVertex))==0,
        "monitor repaired or otherwise changed corrupt geometry");
    auto replacement=mesh();replacement->vertices[12].road_flags=0x1501U;
    monitor.check_shared(replacement,c);
    require(monitor.stats().full_checks==2 && report_count(root/"retained")==2,
        "replaced ownership identity skipped a creation check");
}
void baked_and_variants(const std::filesystem::path& root) {
    configure_actor_geometry_reporting(root/"baked","test-injected");
    auto value=mesh();ActorGeometryMonitor monitor;auto c=context();c.compact_instances=false;
    value->vertices.back().road_flags=0x1501U;
    for(unsigned i=0;i<20;++i)require(monitor.sample_mesh(*value,1,c,200)<=200,"baked budget exceeded");
    require(report_count(root/"baked")==1,"baked patrol did not save anomaly");
    value->vertices[0].road_profile=0xf0000000U;
    monitor.check_generated(*value,c);
    value=mesh(3);value->vertices[1].position[0]=std::numeric_limits<float>::quiet_NaN();
    monitor.check_generated(*value,c);
    require(report_count(root/"baked")==3,"other malformed actor fields were not saved");
    value=mesh(3);for(auto& v:value->vertices){v.road_profile=0;v.road_flags=0;}
    monitor.check_generated(*value,c);
    require(report_count(root/"baked")==3,"flow ribbons caused false actor alarms");
}
void limits_and_failure(const std::filesystem::path& root) {
    configure_actor_geometry_reporting(root/"limited","test-injected");
    std::vector<std::future<void>> jobs;
    for(unsigned i=0;i<12;++i)jobs.push_back(std::async(std::launch::async,[]{
        auto value=mesh(3);value->vertices[1].road_flags=0x1501U;
        ActorGeometryMonitor monitor;monitor.check_generated(*value,context());
    }));
    for(auto& job:jobs)job.get();
    require(report_count(root/"limited")==8,"concurrent session report cap failed");
    const auto retained=root/"retention";std::filesystem::create_directories(retained);
    for(unsigned i=0;i<40;++i)std::ofstream(retained/("actor-geometry-000-"+std::to_string(i)+".json"))<<"{}";
    std::ofstream(retained/"keep.txt")<<"unrelated";
    configure_actor_geometry_reporting(retained,"test-injected");
    auto value=mesh(3);value->vertices[1].road_flags=0x1501U;
    ActorGeometryMonitor monitor;monitor.check_generated(*value,context());
    require(report_count(retained)==32 && std::filesystem::exists(retained/"keep.txt"),"report retention failed");
    const auto blocked=root/"blocked";std::ofstream(blocked)<<"existing file";
    configure_actor_geometry_reporting(blocked/"child","test-injected");
    monitor.check_generated(*value,context());
    require(std::filesystem::is_regular_file(blocked),"write failure altered an unrelated file");
}
void benchmark(const std::filesystem::path& root) {
    configure_actor_geometry_reporting(root/"benchmark","test-injected");
    auto value=mesh(16'384);ActorGeometryMonitor monitor;auto c=context();
    monitor.check_shared(value,c);
    const auto before=monitor.stats();const auto start=std::chrono::steady_clock::now();
    constexpr unsigned calls=10'000;
    for(unsigned i=0;i<calls;++i)monitor.sample_shared(value,c,1024U);
    const auto elapsed=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();
    require(monitor.stats().checked_vertices-before.checked_vertices==std::uint64_t(calls)*1024U,
        "frame patrol performed unexpected extra work");
    require(monitor.stats().full_checks==1 && !std::filesystem::exists(root/"benchmark"),
        "healthy frame patrol performed full scans or disk I/O");
    std::cout<<"CPU patrol 1024 vertices: "<<elapsed/calls<<" us/call (GPU not measured)\n";
}
}
int main(int argc,char** argv) try {
    require(argc==2,"temporary report root required");
    const std::filesystem::path root=argv[1];
    healthy(root);retained_corruption(root);baked_and_variants(root);limits_and_failure(root);benchmark(root);
    configure_actor_geometry_reporting({},{});
    std::cout<<"Actor geometry automatic monitor tests passed\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
