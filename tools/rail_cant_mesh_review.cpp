// Export production track and moving-service meshes with identical cameras.
#include "tests/rail_cant_fixture.h"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>
using namespace metroplex;
int main(int argc,char** argv) {
    if(argc<2)return 1;
    cant_fixture::Live live;
    const auto lod=argc>2&&std::string(argv[2])=="far"?graphics::CorridorRenderLod::Far:
        argc>2&&std::string(argv[2])=="medium"?graphics::CorridorRenderLod::Medium:graphics::CorridorRenderLod::Near;
    const graphics::RoadRenderBounds bounds{-42.,-4.,42.,6.};
    const auto build=[&] {
        auto mesh=graphics::build_rail_mesh(live.network,0.,nullptr,&bounds,nullptr,lod);
        auto trains=graphics::build_rail_service_train_visuals(live.network,live.runtime,nullptr,&bounds);
        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
        mesh.vertices.insert(mesh.vertices.end(),trains.vertices.begin(),trains.vertices.end());
        mesh.structural_values.insert(mesh.structural_values.end(),trains.structural_values.begin(),trains.structural_values.end());
        for(auto i:trains.indices)mesh.indices.push_back(base+i);
        return mesh;
    };
    const auto mesh=build();std::ofstream out(argv[1]);if(!out)return 2;
    out<<mesh.vertices.size()<<' '<<mesh.indices.size()<<'\n';
    for(std::size_t i=0;i<mesh.vertices.size();++i) {
        const auto& v=mesh.vertices[i];for(float x:v.position)out<<x<<' ';for(float x:v.color)out<<x<<' ';
        out<<v.road_profile<<' '<<v.road_flags<<' '<<v.asset_material<<' '<<static_cast<unsigned>(mesh.structural_values[i])<<'\n';
    }
    for(auto i:mesh.indices)out<<i<<' ';
    out<<'\n';
    std::vector<double> ms;
    for(unsigned i=0;i<21;++i){const auto start=std::chrono::steady_clock::now();const auto sample=build();
        if(sample.vertices.size()!=mesh.vertices.size())return 3;
        if(i)ms.push_back(std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count());}
    std::sort(ms.begin(),ms.end());
    std::cout<<"vertices="<<mesh.vertices.size()<<" triangles="<<mesh.indices.size()/3
        <<" median_ms="<<ms[10]<<" p95_ms="<<ms[19]<<'\n';
}
