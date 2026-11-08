#pragma once
#include "engine/graphics/road_render.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <numeric>
#include <span>

namespace metroplex::graphics {
// Lossless specialization for static opaque, untextured residential primitives.
// A closed convex component defines a solid. A triangle with all three corners
// strictly inside another such solid cannot contribute an exterior surface.
// Keep original indices/attributes; do not approximate positions or normals.
inline std::vector<std::uint32_t> exterior_bicycle_indices(const RoadRenderMesh& mesh) {
    if(mesh.indices.size()%3 || mesh.vertices.empty())return mesh.indices;
    for(const auto& v:mesh.vertices) {
        if(v.road_profile || v.asset_material || (v.authored_texture_id & authored_texture_id_mask) || v.road_flags!=0x8000df05U || v.color[3]!=1)return mesh.indices;
        for(float p:v.position)if(!std::isfinite(p))return mesh.indices;
    }
    std::vector<std::uint32_t> parents(mesh.vertices.size());std::iota(parents.begin(),parents.end(),0U);
    const auto root=[&](std::uint32_t i){while(parents[i]!=i){parents[i]=parents[parents[i]];i=parents[i];}return i;};
    for(std::size_t t=0;t<mesh.indices.size();t+=3) {
        const auto a=mesh.indices[t],b=mesh.indices[t+1],c=mesh.indices[t+2];
        if(a>=parents.size()||b>=parents.size()||c>=parents.size())return mesh.indices;
        parents[root(b)]=root(a);parents[root(c)]=root(a);
    }
    struct Solid {
        std::vector<std::uint32_t> vertices;std::vector<std::size_t> triangles;
        std::vector<std::array<double,4>> planes;
        std::array<double,3> lo{1e30,1e30,1e30},hi{-1e30,-1e30,-1e30},center{};
        bool valid=true;
    };
    std::map<std::uint32_t,Solid> solids;
    for(std::uint32_t i=0;i<parents.size();++i)solids[root(i)].vertices.push_back(i);
    for(std::size_t t=0;t<mesh.indices.size();t+=3)solids[root(mesh.indices[t])].triangles.push_back(t);
    for(auto& [key,solid]:solids) {
        (void)key;
        for(auto i:solid.vertices)for(unsigned a=0;a<3;++a){const auto p=mesh.vertices[i].position[a];
            solid.lo[a]=std::min(solid.lo[a],double(p));solid.hi[a]=std::max(solid.hi[a],double(p));solid.center[a]+=p;}
        for(auto& p:solid.center)p/=double(solid.vertices.size());
        std::map<std::pair<std::uint32_t,std::uint32_t>,std::pair<unsigned,int>> edges;
        for(auto t:solid.triangles) {
            for(unsigned k=0;k<3;++k){auto a=mesh.indices[t+k],b=mesh.indices[t+(k+1)%3];
                auto& edge=edges[{std::min(a,b),std::max(a,b)}];++edge.first;edge.second+=a<b?1:-1;}
            const auto& a=mesh.vertices[mesh.indices[t]];const auto& b=mesh.vertices[mesh.indices[t+1]];const auto& c=mesh.vertices[mesh.indices[t+2]];
            double u[3],v[3];for(unsigned k=0;k<3;++k){u[k]=double(b.position[k])-a.position[k];v[k]=double(c.position[k])-a.position[k];}
            std::array<double,4> plane{u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0],0};
            const auto length=std::sqrt(plane[0]*plane[0]+plane[1]*plane[1]+plane[2]*plane[2]);
            if(length<1e-12){solid.valid=false;break;}
            for(unsigned k=0;k<3;++k){plane[k]/=length;plane[3]-=plane[k]*a.position[k];}
            // Inward-wound solids are not occluders when back-face culling is
            // enabled. Do not silently flip them to manufacture a solid.
            if(plane[3]+plane[0]*solid.center[0]+plane[1]*solid.center[1]+plane[2]*solid.center[2]>=-1e-9){solid.valid=false;break;}
            solid.planes.push_back(plane);
        }
        for(const auto& [edge,count]:edges){(void)edge;if(count.first!=2||count.second!=0)solid.valid=false;}
        // Reject concavity, open seams and nearly flat components. A set of
        // arbitrarily flipped planes must never turn a non-solid into a cage.
        for(unsigned k=0;k<3;++k)if(solid.hi[k]-solid.lo[k]<.0001)solid.valid=false;
        if(solid.valid)for(const auto& plane:solid.planes)for(auto i:solid.vertices) {
            const auto& p=mesh.vertices[i].position;
            if(plane[3]+plane[0]*p[0]+plane[1]*p[1]+plane[2]*p[2]>1e-7)solid.valid=false;
        }
    }
    std::vector<std::uint32_t> kept;kept.reserve(mesh.indices.size());
    for(std::size_t t=0;t<mesh.indices.size();t+=3) {
        bool hidden=false;
        for(const auto& [key,solid]:solids) {
            if(!solid.valid || key==root(mesh.indices[t]))continue;
            bool inside=true;
            for(unsigned j=0;j<3 && inside;++j){const auto& p=mesh.vertices[mesh.indices[t+j]].position;
                for(unsigned k=0;k<3;++k)if(p[k]<=solid.lo[k]+1e-5 || p[k]>=solid.hi[k]-1e-5)inside=false;}
            if(!inside)continue;
            for(const auto& plane:solid.planes)for(unsigned j=0;j<3 && inside;++j) {
                const auto& p=mesh.vertices[mesh.indices[t+j]].position;
                if(plane[3]+plane[0]*p[0]+plane[1]*p[1]+plane[2]*p[2]>=-1e-5)inside=false;
            }
            if(inside){hidden=true;break;}
        }
        if(!hidden)kept.insert(kept.end(),mesh.indices.begin()+t,mesh.indices.begin()+t+3);
    }
    return kept;
}
inline RoadRenderMesh compact_exterior_bicycle(const RoadRenderMesh& source,std::span<const std::uint32_t> indices) {
    for(auto i:indices)if(i>=source.vertices.size())return source;
    RoadRenderMesh result;std::vector<std::uint32_t> remap(source.vertices.size(),UINT32_MAX);
    for(auto i:indices)remap[i]=0;
    for(std::size_t i=0;i<source.vertices.size();++i)if(remap[i]==0){remap[i]=static_cast<std::uint32_t>(result.vertices.size());
        result.vertices.push_back(source.vertices[i]);result.structural_values.push_back(i<source.structural_values.size()?source.structural_values[i]:254);}
    for(auto i:indices)result.indices.push_back(remap[i]);
    return result;
}
}
