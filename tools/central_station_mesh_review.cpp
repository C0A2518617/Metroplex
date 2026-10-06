// Export the real station mesh for repeatable CPU review; no replacement model.
#include "engine/graphics/rail_render.h"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>
using namespace metroplex;
int main(int argc,char** argv) {
    if(argc<2)return 1;
    const auto lod=argc>2&&std::string(argv[2])=="medium"?graphics::CorridorRenderLod::Medium:argc>2&&std::string(argv[2])=="far"?graphics::CorridorRenderLod::Far:graphics::CorridorRenderLod::Near;
    const bool local=argc>3&&std::string(argv[3])=="local";
    const double length=argc>4?std::stod(argv[4]):local?65.:205.;
    terrain::TerrainConfig config{};config.fixture=terrain::TerrainFixture::Flat;
    config.amplitude=0;config.water_level=-100;
    terrain::TerrainHeightfield terrain(config);(void)terrain.update_residency(0,0,24);
    rail::RailNetwork network;
    if(!network.add_station(0,0,local?"Local":"Central",terrain,2,rail::RailElevationMode::Surface,{},
        local?rail::RailStationLayout::LocalThreeCar:rail::RailStationLayout::CentralTenCar,0,length))return 2;
    const graphics::RoadRenderBounds bounds{-180,-45,180,45};
    const auto build=[&]{return graphics::build_rail_mesh(network,0,&terrain,&bounds,nullptr,
        lod,false);};
    const auto mesh=build();std::ofstream out(argv[1]);if(!out)return 3;
    out<<mesh.vertices.size()<<' '<<mesh.indices.size()<<'\n';
    for(const auto& v:mesh.vertices){for(float x:v.position)out<<x<<' ';
        for(float x:v.color)out<<x<<' ';
        out<<v.road_profile<<' '<<v.road_flags<<' '<<v.road_coordinates[0]<<' '<<v.road_coordinates[1]<<' '<<v.asset_material<<'\n';}
    for(auto i:mesh.indices)out<<i<<' ';
    out<<'\n';out.close();if(!out)return 3;
    std::vector<double> times;
    for(unsigned i=0;i<21;++i){const auto start=std::chrono::steady_clock::now();
        const auto sample=build();if(sample.vertices.size()!=mesh.vertices.size())return 4;
        if(i)times.push_back(std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count());}
    std::sort(times.begin(),times.end());
    std::cout<<"vertices="<<mesh.vertices.size()<<" triangles="<<mesh.indices.size()/3
        <<" median_ms="<<times[10]<<" p95_ms="<<times[19]<<'\n';
}
