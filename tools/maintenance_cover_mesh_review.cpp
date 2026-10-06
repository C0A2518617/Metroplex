// Production mesh exporter plus samples of the exact shared cover material.
#include "engine/graphics/road_render.h"
#include "shaders/maintenance_cover_material.h"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>
using namespace metroplex;
int main(int argc,char** argv) {
    if(argc<2)return 1;
    const std::string prefix=argv[1];
    const auto lod=argc>2&&std::string(argv[2])=="far"?graphics::CorridorRenderLod::Far:
        argc>2&&std::string(argv[2])=="mid"?graphics::CorridorRenderLod::Medium:graphics::CorridorRenderLod::Near;
    const bool baseline=argc>3&&std::string(argv[3])=="baseline";
    transport::RoadNetworkSource roads;
    if(!roads.add_node({1,{0,0},{}})||!roads.add_node({2,{120,0},{}}))return 2;
    transport::RoadSourceSegment s;s.id=9;s.from_node=1;s.to_node=2;s.profile=transport::RoadProfile::Collector;
    if(!roads.add_segment(s))return 3;
    const auto build=[&]{return graphics::build_road_segment_mesh(roads,*roads.find_segment(9),nullptr,nullptr,nullptr,lod);};
    const auto m=build();std::ofstream out(prefix+".mesh");out.precision(9);
    out<<m.vertices.size()<<' '<<m.indices.size()<<'\n';
    for(const auto& v:m.vertices){for(float p:v.position)out<<p<<' ';for(float c:v.color)out<<c<<' ';
        for(float u:v.road_coordinates)out<<u<<' ';
        out<<v.road_flags<<' '<<v.asset_material<<'\n';}
    for(auto i:m.indices)out<<i<<' ';
    out<<'\n';
    std::vector<double> times;for(unsigned i=0;i<31;++i){const auto start=std::chrono::steady_clock::now();const auto sample=build();
        if(sample.vertices.size()!=m.vertices.size())return 4;
        if(i)times.push_back(std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count());}
    std::sort(times.begin(),times.end());
    std::cout<<"vertices="<<m.vertices.size()<<" triangles="<<m.indices.size()/3<<" median_ms="<<times[15]<<" p95_ms="<<times[28]<<'\n';
    for(unsigned e:{16U,23U,24U}) {
        constexpr int size=512;std::ofstream tex(prefix+"-"+std::to_string(e)+".ppm",std::ios::binary);tex<<"P6\n"<<size<<' '<<size<<"\n255\n";
        for(int y=0;y<size;++y)for(int x=0;x<size;++x) {
            const float u=(static_cast<float>(x)+.5F)/size*.70F-.35F;
            const float v=(static_cast<float>(y)+.5F)/size*.70F-.35F;
            auto c=graphics::maintenance_cover_color(e,u,v,.70F/size,1.F);
            if(baseline&&e==16){using namespace graphics;
                const float r=mc_sqrt(u*u+v*v),aa=.002F;
                const float rim=mc_smooth(.267F-aa,.267F+aa,r);
                const float cx=mc_abs(u/.065F-mc_floor(u/.065F)-.5F),cy=mc_abs(v/.065F-mc_floor(v/.065F)-.5F);
                const float lattice=1.F-mc_smooth(.1F,.13F,mc_min(cx,cy));
                c=mc_mix(mc_mix(mc_color(.115F,.13F,.13F),mc_color(.20F,.22F,.21F),lattice),mc_color(.28F,.29F,.27F),rim);
            }
            for(float q:{c.r,c.g,c.b}){const auto byte=static_cast<unsigned char>(std::clamp(q,0.F,1.F)*255.F);tex.write(reinterpret_cast<const char*>(&byte),1);}
        }
    }
}
