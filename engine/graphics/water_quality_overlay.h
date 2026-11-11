#pragma once
#include "engine/graphics/road_render.h"
#include "engine/water/water_quality.h"
#include <array>
#include <unordered_map>

namespace metroplex::graphics {
inline RoadRenderMesh water_quality_overlay(const water::RiverQuality& quality,
    const terrain::HydrologySnapshot& hydro,const terrain::TerrainHeightfield& terrain,
    const terrain::WaterGeographySnapshot& geography,double center_x,double center_z,double radius,std::uint64_t tick) {
    RoadRenderMesh mesh;
    const double spacing=terrain.config().sample_spacing;
    terrain::TerrainHeightfield::RenderSampler sampler(terrain);
    const auto stroke=[&](double ax,double az,double bx,double bz,double width,std::array<float,4> color,double lift=0.7) {
        const double length=std::hypot(bx-ax,bz-az);if(length<1e-6)return;
        const double nx=-(bz-az)/length*width*.5,nz=(bx-ax)/length*width*.5;
        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
        for(const auto& p:std::array<std::array<double,2>,4>{{{ax+nx,az+nz},{bx+nx,bz+nz},{bx-nx,bz-nz},{ax-nx,az-nz}}}) {
            RoadRenderVertex v{};v.position[0]=static_cast<float>(p[0]);v.position[2]=static_cast<float>(p[1]);
            const auto water_sample=geography.sample(p[0],p[1],spacing);
            v.position[1]=static_cast<float>((water_sample?water_sample.surface_level:double(sampler.sample(p[0],p[1])))+lift);
            std::copy(color.begin(),color.end(),v.color);v.asset_material=data_overlay_material_marker;
            mesh.vertices.push_back(v);mesh.structural_values.push_back(0);
        }
        for(auto i:{0U,1U,2U,0U,2U,3U})mesh.indices.push_back(base+i);
    };
    std::unordered_map<std::uint64_t,const terrain::RiverNode*> nodes;
    for(const auto& n:hydro.river_nodes())nodes.emplace(n.id,&n);
    for(const auto& segment:hydro.river_segments()) {
        if(mesh.vertices.size()>=500000)break;
        const auto a=nodes.find(segment.from_node),b=nodes.find(segment.to_node);if(a==nodes.end()||b==nodes.end())continue;
        const double ax=static_cast<double>(a->second->global_x)*spacing,az=static_cast<double>(a->second->global_z)*spacing;
        const double bx=static_cast<double>(b->second->global_x)*spacing,bz=static_cast<double>(b->second->global_z)*spacing;
        if(std::abs((ax+bx)*.5-center_x)>radius || std::abs((az+bz)*.5-center_z)>radius)continue;
        const auto value=static_cast<float>(std::clamp(quality.sample(ax,az)/2.0,0.0,1.0));
        const std::array<float,4> green{.12F,.8F,.28F,.8F},brown{.55F,.32F,.12F,.85F},red{1.F,.06F,.02F,.9F};
        std::array<float,4> color{};
        for(std::size_t c=0;c<4;++c)color[c]=value<.5F?green[c]+(brown[c]-green[c])*value*2:brown[c]+(red[c]-brown[c])*(value-.5F)*2;
        const double width=segment.classification==terrain::RiverClass::MajorRiver?12:segment.classification==terrain::RiverClass::River?7:3;
        stroke(ax,az,bx,bz,width,color);
        const double length=std::hypot(bx-ax,bz-az);if(length<.01)continue;
        const double dx=(bx-ax)/length,dz=(bz-az)/length;
        // A world-distance phase moves the white chevrons from from_node to to_node.
        double phase=std::fmod(double(tick)*.3-(ax*dx+az*dz),24.0);if(phase<0)phase+=24;
        for(double d=phase;d<length;d+=24) {
            const double x=ax+dx*d,z=az+dz*d,size=std::clamp(width*.4,1.5,3.0);
            stroke(x-dx*size-dz*size,z-dz*size+dx*size,x,z,.65,{1,1,1,1},1.1);
            stroke(x-dx*size+dz*size,z-dz*size-dx*size,x,z,.65,{1,1,1,1},1.1);
        }
    }
    return mesh;
}
// Geometric map label: blue IN (intake) or orange OUT (outfall), visible in
// the pollution view without allocating a second screen-space UI surface.
inline void append_water_site_label(RoadRenderMesh& mesh,double x,double z,double y,bool intake) {
    const auto line=[&](double ax,double az,double bx,double bz) {
        const double length=std::hypot(bx-ax,bz-az);if(length==0)return;
        const double nx=-(bz-az)/length*.35,nz=(bx-ax)/length*.35;
        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
        for(const auto& p:std::array<std::array<double,2>,4>{{{ax+nx,az+nz},{bx+nx,bz+nz},{bx-nx,bz-nz},{ax-nx,az-nz}}}) {
            RoadRenderVertex v{};v.position[0]=static_cast<float>(x+p[0]);v.position[1]=static_cast<float>(y);v.position[2]=static_cast<float>(z+p[1]);
            v.color[0]=intake?.15F:1.F;v.color[1]=intake?.75F:.45F;v.color[2]=intake?1.F:.1F;v.color[3]=1;
            v.asset_material=data_overlay_material_marker;mesh.vertices.push_back(v);mesh.structural_values.push_back(0);
        }
        for(auto i:{0U,1U,2U,0U,2U,3U})mesh.indices.push_back(base+i);
    };
    if(intake) {line(-4,-3,-4,3);line(-1,-3,-1,3);line(-1,3,3,-3);line(3,-3,3,3);}
    else {line(-7,-3,-7,3);line(-7,3,-3,3);line(-3,3,-3,-3);line(-3,-3,-7,-3);
        line(-1,3,-1,-3);line(-1,-3,3,-3);line(3,-3,3,3);line(5,3,9,3);line(7,3,7,-3);}
    line(-10,-6,10,-6);line(10,-6,10,6);line(10,6,-10,6);line(-10,6,-10,-6);
}
}
