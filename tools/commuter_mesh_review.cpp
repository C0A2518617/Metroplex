// Exports the production generator, not an approximated review model.
#include "engine/graphics/rail_render.h"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>
#include <string_view>
using namespace metroplex;
int main(int argc,char** argv) {
    if(argc<2||argc>3){std::cerr<<"usage: metroplex_commuter_mesh_review output.mesh [open]\n";return 1;}
    rail::TrainDocument train{"Mesh review",{}};
    rail::TrainCar car;car.asset={assets::make_test_asset_uuid(42),1};car.motor=true;car.length=19.35;
    train.cars.push_back(car);
    // Deliberate single-car stress specimen: both cabs and a collector are
    // visible. Formation equipment assignment is covered by the regression.
    std::array<graphics::RailPresetPlacement,1> placement{};
    if(argc==3) {
        if(std::string_view(argv[2])!="open")return 1;
        placement[0].door_open=1;placement[0].door_side=1;
    }
    const auto mesh=graphics::build_commuter_train_visual(train,placement);
    std::ofstream out(argv[1]);if(!out)return 1;
    out<<mesh.vertices.size()<<' '<<mesh.indices.size()<<'\n';
    for(const auto& v:mesh.vertices){
        for(float x:v.position)out<<x<<' ';
        for(float x:v.color)out<<x<<' ';
        out<<v.road_profile<<' '<<v.road_flags<<'\n';
    }
    for(auto i:mesh.indices)out<<i<<' ';
    out<<'\n';out.close();if(!out)return 1;
    std::vector<double> times;
    for(unsigned i=0;i<101;++i) {
        const auto start=std::chrono::steady_clock::now();
        const auto sample=graphics::build_commuter_train_visual(train,placement);
        if(sample.vertices.size()!=mesh.vertices.size())return 2;
        const auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        if(i)times.push_back(ms);
    }
    std::sort(times.begin(),times.end());
    std::cout<<"vertices="<<mesh.vertices.size()<<" triangles="<<mesh.indices.size()/3
        <<" median_ms="<<times[50]<<" p95_ms="<<times[95]<<'\n';
}
