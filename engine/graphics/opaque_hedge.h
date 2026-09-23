#pragma once
#include "engine/graphics/road_render.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace metroplex::graphics {
// Opaque, leaf-atlas albedo. Bit26 remains clear: neither colour nor shadow
// passes alpha-test these five solid faces. Coordinates retain oct normals.
inline constexpr std::uint32_t opaque_hedge_material=0x2a000000U;
inline constexpr std::size_t opaque_hedge_vertices=20,opaque_hedge_indices=30;
inline void append_opaque_hedge(RoadRenderMesh& mesh,double x,double y,double z,
    double width,double height,double depth,double rotation,std::uint64_t seed) {
    const double c=std::cos(rotation),s=std::sin(rotation);
    std::array<std::array<double,3>,8> points{};
    for(unsigned i=0;i<8;++i) {
        const bool top=i>=4;const unsigned corner=i%4;
        const double inset=top?std::min(std::min(width,depth)*.20,.015+.015*((seed>>(corner*3))&3U)):0;
        const double px=(corner==0||corner==3?-1.:1.)*(width*.5-inset);
        const double pz=(corner<2?-1.:1.)*(depth*.5-inset);
        const double py=top?height*(.96+.013*((seed>>(corner*5+2))&3U)):0;
        points[i]={x+px*c-pz*s,y+py,z+px*s+pz*c};
    }
    constexpr std::array<std::array<unsigned,4>,5> faces{{
        {4,7,6,5},{0,4,5,1},{1,5,6,2},{2,6,7,3},{3,7,4,0}}};
    for(const auto face:faces) {
        const auto a=points[face[0]],b=points[face[1]],d=points[face[2]];
        const std::array<double,3> u{b[0]-a[0],b[1]-a[1],b[2]-a[2]},
            v{d[0]-a[0],d[1]-a[1],d[2]-a[2]};
        double nx=u[1]*v[2]-u[2]*v[1],ny=u[2]*v[0]-u[0]*v[2],nz=u[0]*v[1]-u[1]*v[0];
        const double norm=std::abs(nx)+std::abs(ny)+std::abs(nz);
        nx/=norm;ny/=norm;nz/=norm;
        if(ny<0) {const double previous=nx;nx=(1-std::abs(nz))*(nx<0?-1:1);nz=(1-std::abs(previous))*(nz<0?-1:1);}
        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
        for(auto index:face) {
            RoadRenderVertex vertex{};
            for(unsigned axis=0;axis<3;++axis)vertex.position[axis]=static_cast<float>(points[index][axis]);
            vertex.color[0]=.14F;vertex.color[1]=.28F;vertex.color[2]=.12F;vertex.color[3]=1;
            vertex.road_coordinates[0]=static_cast<float>(nx);vertex.road_coordinates[1]=static_cast<float>(nz);
            vertex.asset_material=opaque_hedge_material|static_cast<std::uint32_t>(seed&255U);
            mesh.vertices.push_back(vertex);mesh.structural_values.push_back(254U);
        }
        mesh.indices.insert(mesh.indices.end(),{base,base+1,base+2,base,base+2,base+3});
    }
}
} // namespace metroplex::graphics
