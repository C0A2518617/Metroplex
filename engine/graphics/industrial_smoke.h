#pragma once
#include "engine/graphics/mesh_visibility.h"

namespace metroplex::graphics {
inline constexpr std::uint32_t industrial_smoke_marker=0x534d4b45U;
inline constexpr std::uint32_t industrial_smoke_pass=0x534d4bU;

// Immutable emitter vertices. The shared simulation animation clock drives
// rise, expansion and dissipation in the shader; no city-mesh rebuild per tick.
inline void append_industrial_smoke(RoadRenderMesh& mesh,float x,float y,float z,
    std::uint32_t seed,unsigned activity) {
    if(!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(z)) return;
    const unsigned count=std::min(activity,3U)*4;
    for(unsigned p=0;p<count;++p) {
        const auto first=static_cast<std::uint32_t>(mesh.vertices.size());
        for(const auto corner : {std::array<float,2>{-1,-1},{1,-1},{1,1},{-1,1}}) {
            RoadRenderVertex v{};
            v.position[0]=x;v.position[1]=y;v.position[2]=z;
            v.color[0]=v.color[1]=v.color[2]=.5F;v.color[3]=1;
            v.road_coordinates[0]=corner[0];v.road_coordinates[1]=corner[1];
            v.road_profile=(seed+p*65536U/std::max(1U,count))&65535U;
            // All puffs from this outlet share a stable velocity/curl seed;
            // stratified ages keep a low-activity stack continuously attached.
            v.road_flags=seed*2654435761U;
            v.asset_material=industrial_smoke_marker;
            mesh.vertices.push_back(v);
        }
        mesh.indices.insert(mesh.indices.end(),{first,first+1,first+2,first,first+2,first+3});
    }
}

// Extract exact index spans AFTER spatial reordering. Only the particle
// triangles are replayed in the no-depth-write translucent pass.
inline std::vector<MeshVisibilityRange> industrial_smoke_ranges(
    std::span<const RoadRenderVertex> vertices,std::span<const std::uint32_t> indices) {
    std::vector<MeshVisibilityRange> result;
    for(std::size_t i=0;i+2<indices.size();i+=3) {
        const auto index=indices[i];
        if(index>=vertices.size() || vertices[index].asset_material!=industrial_smoke_marker) continue;
        if(indices[i+1]>=vertices.size() || indices[i+2]>=vertices.size() ||
            vertices[indices[i+1]].asset_material!=industrial_smoke_marker ||
            vertices[indices[i+2]].asset_material!=industrial_smoke_marker) continue;
        if(result.empty() || result.back().first+result.back().count!=i) {
            MeshVisibilityRange range;range.first=static_cast<std::uint32_t>(i);
            range.minimum.fill(std::numeric_limits<float>::infinity());
            range.maximum.fill(-std::numeric_limits<float>::infinity());
            result.push_back(range);
        }
        auto& range=result.back();range.count+=3;
        for(unsigned axis=0;axis<3;++axis) {
            const float lower=axis==1 ? 8.0F : 12.0F;
            const float upper=axis==1 ? 14.0F : 12.0F;
            range.minimum[axis]=std::min(range.minimum[axis],vertices[index].position[axis]-lower);
            range.maximum[axis]=std::max(range.maximum[axis],vertices[index].position[axis]+upper);
        }
    }
    return result;
}
}
