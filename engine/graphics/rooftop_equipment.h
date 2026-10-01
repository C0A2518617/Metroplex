#pragma once
#include "engine/graphics/road_render.h"
#include "engine/building/parcel_building.h"
#include <array>
#include <cmath>
namespace metroplex::graphics {
// Stable manifest slot; the runtime texture loader generates the mip chain.
inline constexpr std::uint32_t rooftop_equipment_atlas_texture=119U;
// A permanent silhouette core. Small fins/pipe joints are separate Near detail.
// Four atlas quadrants replace louver blades, fan spokes, seams and door hardware.
inline bool append_rooftop_equipment_core(RoadRenderMesh& mesh,
    const building::ParcelRecord& parcel,float x,float y,float z,
    float width,float height,float depth,std::uint32_t physical_material,
    bool service_door=false) {
    if(width<=0||height<=0||depth<=0)return false;
    const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
    const std::array<std::array<unsigned,4>,6> faces{{{0,1,2,3},{4,7,6,5},
        {0,4,5,1},{1,5,6,2},{2,6,7,3},{3,7,4,0}}};
    const float c=static_cast<float>(std::cos(parcel.footprint.rotation));
    const float s=static_cast<float>(std::sin(parcel.footprint.rotation));
    constexpr float gutter=4.F/512.F;
    for(std::size_t face=0;face<faces.size();++face) {
        const unsigned quadrant=service_door?3U:face==1?1U:0U;
        const float u0=static_cast<float>(quadrant%2)*.5F+gutter,v0=static_cast<float>(quadrant/2)*.5F+gutter;
        constexpr std::array<std::array<float,2>,4> uv{{{0,0},{0,1},{1,1},{1,0}}};
        for(unsigned corner=0;corner<4;++corner) {
            const auto index=faces[face][corner],lower=index%4;
            const float lx=x+((lower==0||lower==3)?-.5F:.5F)*width;
            const float lz=z+(lower<2?-.5F:.5F)*depth;
            RoadRenderVertex vertex{};
            vertex.position[0]=static_cast<float>(parcel.footprint.center_x)+lx*c-lz*s;
            vertex.position[1]=y+static_cast<float>(index/4)*height;
            vertex.position[2]=static_cast<float>(parcel.footprint.center_z)+lx*s+lz*c;
            for(auto& channel:vertex.color)channel=1.F;
            vertex.road_flags=(physical_material&0x80ffffffU)|(rooftop_equipment_atlas_texture<<24U);
            vertex.road_coordinates[0]=u0+uv[corner][0]*(.5F-2*gutter);
            vertex.road_coordinates[1]=v0+uv[corner][1]*(.5F-2*gutter);
            mesh.vertices.push_back(vertex);
        }
        const auto first=base+static_cast<std::uint32_t>(face)*4;
        mesh.indices.insert(mesh.indices.end(),{first,first+1,first+2,first,first+2,first+3});
    }
    return true;
}
}
