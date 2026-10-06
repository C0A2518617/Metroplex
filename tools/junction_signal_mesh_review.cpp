// Export actual junction triangles; no local API or runtime assets required.
#include "engine/graphics/junction_traffic_control.h"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>
#include <numbers>
using namespace metroplex;
int main(int argc, char** argv) {
    if (argc < 2) return 1;
    const unsigned arms = argc > 2 ? static_cast<unsigned>(std::stoul(argv[2])) : 4U;
    const auto lod = argc > 3 && std::string(argv[3]) == "far" ? graphics::CorridorRenderLod::Far :
        argc > 3 && std::string(argv[3]) == "mid" ? graphics::CorridorRenderLod::Medium : graphics::CorridorRenderLod::Near;
    transport::RoadNetworkSource source;
    if (!source.add_node({1,{0,0},{}})) return 2;
    for (unsigned i=0;i<arms;++i) {
        const double angle = .37 + (arms == 3 ? std::numbers::pi*.5*i : 2.*std::numbers::pi*i/arms);
        const transport::RoadGeometryPoint p{120.*std::cos(angle),120.*std::sin(angle)};
        if (!source.add_node({i+2,{p.x,p.y},{}}) ||
            !source.add_segment({i+101,1,i+2,transport::RoadProfile::Collector,
                transport::RoadDirectionality::TwoWay,256.,1.,{{0,0},p}})) return 3;
    }
    const auto build = [&] {return graphics::build_road_junction_geometry(source,*source.find_node(1),nullptr,nullptr,lod);};
    const auto g = build();const auto& mesh = g.mesh;
    std::ofstream out(argv[1]);if (!out) return 4;
    out.precision(9);out << mesh.vertices.size() << ' ' << mesh.indices.size() << '\n';
    for (const auto& v:mesh.vertices) {
        for (auto p:v.position) out << p << ' ';
        out << v.road_flags << ' ' << v.asset_material << ' ' << v.road_coordinates[0] << '\n';
    }
    for (auto i:mesh.indices) out << i << ' ';
    out << '\n';
    std::vector<double> times;
    for (unsigned i=0;i<31;++i) {
        const auto t=std::chrono::steady_clock::now();const auto sample=build();
        if (sample.mesh.vertices.size()!=mesh.vertices.size()) return 5;
        if (i) times.push_back(std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count());
    }
    std::sort(times.begin(),times.end());
    std::cout << "arms="<<arms<<" vertices="<<mesh.vertices.size()<<" triangles="<<mesh.indices.size()/3
        <<" signals="<<mesh.traffic_signal_count<<" pedestrian="<<mesh.pedestrian_signal_count
        <<" median_ms="<<times[15]<<" p95_ms="<<times[28]<<'\n';
}
