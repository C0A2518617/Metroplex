#pragma once
#include "engine/environment/environment.h"
#include "engine/graphics/road_render.h"
#include "engine/terrain/terrain_heightfield.h"
#include <algorithm>
#include <cmath>

namespace metroplex::graphics {
inline RoadRenderMesh environment_overlay(std::span<const std::pair<environment::Cell,environment::Exposure>> cells,
    int channel,const terrain::TerrainHeightfield& terrain,double center_x,double center_z,double radius) {
    RoadRenderMesh mesh;
    terrain::TerrainHeightfield::RenderSampler sampler(terrain);
    std::unordered_map<environment::Cell,environment::Exposure,environment::CellHash> field(cells.begin(),cells.end());
    const auto lookup=[&](environment::Cell c) {
        const auto found=field.find(c);
        return found==field.end()?environment::Exposure{}:found->second;
    };
    const int subdivisions=radius>2000 ? 1 : radius>800 ? 2 : 4;
    const double step=environment::Environment::cell_size/subdivisions;
    for(const auto& [cell,e]:cells) {
        const double x=cell.x*environment::Environment::cell_size,z=cell.z*environment::Environment::cell_size;
        if(std::abs(x-center_x)>radius+128||std::abs(z-center_z)>radius+128) continue;
        const double value=channel==1 ? e.noise:channel==2 ? e.water:e.air;
        if(value<.005) continue;
        // 128m sampling tiles; subdivision follows terrain instead of drawing
        // one huge plane through a hillside. No detailed building mesh rebuild.
        for(int iz=0;iz<subdivisions;++iz) for(int ix=0;ix<subdivisions;++ix) {
            const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
            for(const auto& p:std::array<std::array<double,2>,4>{{{x+ix*step,z+iz*step},{x+ix*step,z+(iz+1)*step},{x+(ix+1)*step,z+(iz+1)*step},{x+(ix+1)*step,z+iz*step}}}) {
                const auto smooth=environment::sample_field(p[0],p[1],lookup);
                const float v=static_cast<float>(channel==2?value:channel==1?smooth.noise:smooth.air);
                const std::array<float,4> color{.15F+.80F*v,.80F-.68F*v,.45F-.30F*v,.70F*v};
                RoadRenderVertex vertex{};
                vertex.position[0]=static_cast<float>(p[0]);vertex.position[2]=static_cast<float>(p[1]);
                vertex.position[1]=static_cast<float>(std::max(static_cast<double>(sampler.sample(p[0],p[1])),terrain.config().water_level)+.5);
                std::copy(color.begin(),color.end(),vertex.color);vertex.asset_material=data_overlay_material_marker;
                mesh.vertices.push_back(vertex);mesh.structural_values.push_back(0);
            }
            for(const auto i:{0U,1U,2U,0U,2U,3U}) mesh.indices.push_back(base+i);
            if(mesh.vertices.size()>=500000) return mesh;
        }
    }
    return mesh;
}
}
