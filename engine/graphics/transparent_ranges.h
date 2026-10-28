#pragma once
#include "engine/graphics/mesh_visibility.h"

namespace metroplex::graphics {
// Keep each contiguous coplanar pane together, but split different faces even
// when the source mesh stores all glazing consecutively. Original index offsets
// remain valid for packed dictionaries and shared-shape tiles.
template<class IsTransparent>
std::vector<MeshVisibilityRange> transparent_mesh_ranges(const RoadRenderMesh& mesh,
    std::span<const std::uint32_t> indices, IsTransparent transparent) {
    std::vector<MeshVisibilityRange> ranges;
    std::array<double,3> previous_normal{};
    double previous_plane=0;
    for (std::size_t first=0; first+2<indices.size(); first+=3) {
        if (indices[first]>=mesh.vertices.size() || indices[first+1]>=mesh.vertices.size() ||
            indices[first+2]>=mesh.vertices.size() || !transparent(indices[first])) continue;
        const auto& a=mesh.vertices[indices[first]];
        const auto& b=mesh.vertices[indices[first+1]];
        const auto& c=mesh.vertices[indices[first+2]];
        std::array<double,3> u{},v{},n{};
        for(unsigned axis=0;axis<3;++axis) {
            u[axis]=double(b.position[axis])-a.position[axis];
            v[axis]=double(c.position[axis])-a.position[axis];
        }
        n={u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]};
        const double length=std::sqrt(n[0]*n[0]+n[1]*n[1]+n[2]*n[2]);
        if (!(length>1.e-12)) continue;
        for(auto& value:n)value/=length;
        double plane=0,alignment=0;
        for(unsigned axis=0;axis<3;++axis) {
            plane+=n[axis]*a.position[axis];alignment+=n[axis]*previous_normal[axis];
        }
        if (ranges.empty() || ranges.back().first+ranges.back().count!=first ||
            alignment<.99999 || std::abs(plane-previous_plane)>.002) {
            MeshVisibilityRange range;
            range.first=static_cast<std::uint32_t>(first);
            range.minimum.fill(std::numeric_limits<float>::infinity());
            range.maximum.fill(-std::numeric_limits<float>::infinity());
            ranges.push_back(range);
            ranges.back().glass_cull_safe = true;
            previous_normal=n;previous_plane=plane;
        }
        auto& range=ranges.back();range.count+=3;
        for(unsigned corner=0;corner<3;++corner) {
            const auto& vertex=mesh.vertices[indices[first+corner]];
            const auto material=vertex.asset_material;
            // basic.hlsl moves wires, fire, smoke, grass and foliage. Reject
            // broadly even where their other predicates would currently fail.
            if ((material & (1U<<27U)) != 0U || material==0x57495245U ||
                material==0x534d4b45U || (material>=0x46495210U && material<=0x46495212U))
                range.glass_cull_safe=false;
            for (float value : vertex.position)
                if (!std::isfinite(value)) range.glass_cull_safe=false;
        }
        for(unsigned corner=0;corner<3;++corner) for(unsigned axis=0;axis<3;++axis) {
            const float value=mesh.vertices[indices[first+corner]].position[axis];
            range.minimum[axis]=std::min(range.minimum[axis],value);
            range.maximum[axis]=std::max(range.maximum[axis],value);
        }
    }
    return ranges;
}
}
