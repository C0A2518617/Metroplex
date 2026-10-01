#pragma once
#include "engine/graphics/road_render.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <numbers>

namespace metroplex::graphics {
struct DisasterWaterMeshOptions {
    double center_x=0,center_z=0;
    double front_radius=0,band_width=24,crest_height=3,base_water_level=0;
    unsigned segments=64,rings=5;
    std::size_t maximum_vertices=6144;
};

// A moving crest, not a second infinite ocean plane. Each source triangle is
// clipped at its sampled shoreline. Budget reduction changes angular/radial
// resolution uniformly, so no distant sector of the wave can disappear.
[[nodiscard]] inline RoadRenderMesh build_disaster_water_mesh(
    DisasterWaterMeshOptions options,
    const std::function<double(double,double)>& ground_height={}) {
    RoadRenderMesh mesh;
    if(!std::isfinite(options.center_x)||!std::isfinite(options.center_z)||
       !std::isfinite(options.front_radius)||!std::isfinite(options.band_width)||
       !std::isfinite(options.crest_height)||!std::isfinite(options.base_water_level)||
       options.front_radius<=0 || options.band_width<=0 || options.crest_height<=0)return mesh;
    options.maximum_vertices=std::min<std::size_t>(options.maximum_vertices,65536);
    options.segments=std::clamp(options.segments,12U,128U);
    options.rings=std::clamp(options.rings,3U,9U)|1U;
    const auto worst_vertices=[&] {return static_cast<std::size_t>(options.segments)*(options.rings-1)*12;};
    while(worst_vertices()>options.maximum_vertices && options.segments>12)
        options.segments=std::max(12U,options.segments/2);
    while(worst_vertices()>options.maximum_vertices && options.rings>3)options.rings-=2;
    if(worst_vertices()>options.maximum_vertices)return mesh;
    struct Sample {double x,y,z,depth;};
    const double width=std::min(options.band_width,options.front_radius*1.8);
    std::vector<Sample> samples;
    samples.reserve(static_cast<std::size_t>(options.segments)*options.rings);
    for(unsigned ring=0;ring<options.rings;++ring) {
        const double t=static_cast<double>(ring)/(options.rings-1);
        const double crest=std::sin(std::numbers::pi*t);
        const double radius=options.front_radius+width*(t-.5);
        const double height=options.base_water_level+options.crest_height*crest*crest;
        for(unsigned sector=0;sector<options.segments;++sector) {
            const double angle=std::numbers::pi*2*sector/options.segments;
            const double x=options.center_x+std::sin(angle)*radius;
            const double z=options.center_z+std::cos(angle)*radius;
            const double ground=ground_height?ground_height(x,z):options.base_water_level-10;
            samples.push_back({x,height,z,std::isfinite(ground)?height-ground:-1});
        }
    }
    const auto emit=[&](const Sample& a,const Sample& b,const Sample& c) {
        // Clip the triangle against positive water depth, preserving partial
        // wet cells at the coast rather than dropping whole triangles.
        const std::array<Sample,3> triangle{a,b,c};
        std::array<Sample,4> polygon{};
        unsigned count=0;
        auto previous=triangle.back();
        for(const auto current:triangle) {
            if((current.depth>0)!=(previous.depth>0)) {
                const double t=previous.depth/(previous.depth-current.depth);
                polygon[count++]={previous.x+t*(current.x-previous.x),previous.y+t*(current.y-previous.y),
                    previous.z+t*(current.z-previous.z),0};
            }
            if(current.depth>0)polygon[count++]=current;
            previous=current;
        }
        for(unsigned index=1;index+1<count;++index) {
            const auto& p=polygon[0];const auto& q=polygon[index];const auto& r=polygon[index+1];
            if(std::abs((q.x-p.x)*(r.z-p.z)-(q.z-p.z)*(r.x-p.x))<1e-9)continue;
            for(const auto vertex:{p,q,r}) {
                RoadRenderVertex out{};
                out.position[0]=static_cast<float>(vertex.x);out.position[1]=static_cast<float>(vertex.y);
                out.position[2]=static_cast<float>(vertex.z);
                out.color[0]=.11F;out.color[1]=.29F;out.color[2]=.36F;out.color[3]=1;
                out.road_coordinates[0]=static_cast<float>(std::max(0.,vertex.depth));
                mesh.indices.push_back(static_cast<std::uint32_t>(mesh.vertices.size()));
                mesh.vertices.push_back(out);mesh.structural_values.push_back(20U);
            }
        }
    };
    for(unsigned ring=0;ring+1<options.rings;++ring)for(unsigned sector=0;sector<options.segments;++sector) {
        const auto next=(sector+1)%options.segments;
        const auto a=static_cast<std::size_t>(ring)*options.segments+sector;
        const auto b=a+options.segments;
        const auto c=static_cast<std::size_t>(ring+1)*options.segments+next;
        const auto d=static_cast<std::size_t>(ring)*options.segments+next;
        emit(samples[a],samples[b],samples[c]);emit(samples[a],samples[c],samples[d]);
    }
    return mesh;
}
} // namespace metroplex::graphics
