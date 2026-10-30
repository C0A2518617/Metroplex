#pragma once
#include "engine/graphics/road_render.h"
#include "shaders/parcel_material.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <numeric>

namespace metroplex::graphics {
// Retain the largest authored face of each connected optional prop. Shared
// positions join split face vertices, while permanent ground/trees never enter
// the reduction. Source UVs and texture/colour survive on the flat replacement.
inline void legacy_flatten_optional_props(RoadRenderMesh& mesh) {
    std::vector<std::size_t> roots(mesh.vertices.size());std::iota(roots.begin(),roots.end(),0U);
    const auto root=[&](std::size_t i){while(roots[i]!=i){roots[i]=roots[roots[i]];i=roots[i];}return i;};
    std::map<std::array<long long,3>,std::size_t> positions;
    const auto optional=[&](std::size_t i){const auto& v=mesh.vertices[i];return is_optional_city_prop(254U,v.road_profile,v.asset_material);};
    for(std::size_t i=0;i<mesh.vertices.size();++i)if(optional(i)) {
        const auto& v=mesh.vertices[i];const std::array key{std::llround(v.position[0]*1000),std::llround(v.position[1]*1000),std::llround(v.position[2]*1000)};
        const auto [found,inserted]=positions.emplace(key,i);if(!inserted)roots[root(i)]=root(found->second);
    }
    for(std::size_t i=0;i+2<mesh.indices.size();i+=3) {
        const auto a=mesh.indices[i],b=mesh.indices[i+1],c=mesh.indices[i+2];
        if(optional(a)&&optional(b)&&optional(c)){roots[root(b)]=root(a);roots[root(c)]=root(a);}
    }
    struct Face {double area=-1;std::array<float,3> normal{};float offset=0;};
    std::map<std::size_t,Face> faces;
    const auto plane=[&](std::size_t i) {
        const auto& a=mesh.vertices[mesh.indices[i]];const auto& b=mesh.vertices[mesh.indices[i+1]];const auto& c=mesh.vertices[mesh.indices[i+2]];
        const float ux=b.position[0]-a.position[0],uy=b.position[1]-a.position[1],uz=b.position[2]-a.position[2];
        const float vx=c.position[0]-a.position[0],vy=c.position[1]-a.position[1],vz=c.position[2]-a.position[2];
        Face f;f.normal={uy*vz-uz*vy,uz*vx-ux*vz,ux*vy-uy*vx};
        f.area=std::sqrt(f.normal[0]*f.normal[0]+f.normal[1]*f.normal[1]+f.normal[2]*f.normal[2]);
        if(f.area>1e-9)for(auto& n:f.normal)n/=static_cast<float>(f.area);
        for(unsigned axis=0;axis<3;++axis)f.offset+=f.normal[axis]*a.position[axis];
        return f;
    };
    for(std::size_t i=0;i+2<mesh.indices.size();i+=3)if(optional(mesh.indices[i])) {
        auto f=plane(i);f.area*=1.-std::abs(f.normal[1])*.95;
        auto& best=faces[root(mesh.indices[i])];if(f.area>best.area)best=f;
    }
    RoadRenderMesh result;
    std::map<std::size_t,bool> emitted;
    std::map<std::size_t,std::array<float,4>> extents;
    for(std::size_t i=0;i<mesh.vertices.size();++i)if(optional(i)) {
        const auto component=root(i);const auto& normal=faces[component].normal;
        const float norm=std::hypot(normal[0],normal[2]);if(norm<1e-6F)continue;
        const auto& p=mesh.vertices[i];const float u=(-normal[2]*p.position[0]+normal[0]*p.position[2])/norm;
        auto [found,inserted]=extents.try_emplace(component,std::array<float,4>{u,u,p.position[1],p.position[1]});
        if(!inserted){auto& e=found->second;e[0]=std::min(e[0],u);e[1]=std::max(e[1],u);e[2]=std::min(e[2],p.position[1]);e[3]=std::max(e[3],p.position[1]);}
    }
    std::vector<std::uint32_t> remap(mesh.vertices.size(),UINT32_MAX);
    for(std::size_t i=0;i+2<mesh.indices.size();i+=3) {
        const bool small=optional(mesh.indices[i]);
        if(small) {
            const auto f=plane(i);const auto& best=faces[root(mesh.indices[i])];
            const auto component=root(mesh.indices[i]);
            const auto& source_vertex=mesh.vertices[mesh.indices[i]];
            if(authored_texture_index(source_vertex)==0U && std::abs(best.normal[1])<.8F) {
                if(emitted[component])continue;
                emitted[component]=true;
                const float nx=best.normal[0],nz=best.normal[2],norm=std::hypot(nx,nz);
                const float tx=-nz/norm,tz=nx/norm;
                const auto& extent=extents[component];
                const float u0=extent[0],u1=extent[1],y0=extent[2],y1=extent[3];
                const float width=u1-u0,height=y1-y0;
                const bool green=source_vertex.color[1]>source_vertex.color[0]*1.2F;
                const unsigned motif=green?1U:width>height*1.8F?(height>.8F?2U:3U):0U;
                const auto first=static_cast<std::uint32_t>(result.vertices.size());
                for(unsigned corner=0;corner<4;++corner) {
                    const bool right=corner==1||corner==2,top=corner>=2;
                    auto v=source_vertex;const float u=right?u1:u0;
                    v.position[0]=tx*u+nx*best.offset/(norm*norm);
                    v.position[1]=top?y1:y0;
                    v.position[2]=tz*u+nz*best.offset/(norm*norm);
                    v.asset_material=(v.asset_material&~((1U<<6U)|0xff00U))|1U|(128U<<8U);
                    v.road_flags=(v.road_flags&0x80ffffffU)|(121U<<24U);
                    v.authored_texture_id=0U;
                    v.road_coordinates[0]=(static_cast<float>(motif%2U)+(right?.96875F:.03125F))*.5F;
                    v.road_coordinates[1]=(static_cast<float>(motif/2U)+(top?.03125F:.96875F))*.5F;
                    result.vertices.push_back(v);result.structural_values.push_back(254U);
                }
                for(const auto index:std::array<unsigned,12>{0,1,2,0,2,3,2,1,0,3,2,0})result.indices.push_back(first+index);
                continue;
            }
            double alignment=0;for(unsigned axis=0;axis<3;++axis)alignment+=f.normal[axis]*best.normal[axis];
            if(alignment<.999 || std::abs(f.offset-best.offset)>.002)continue;
        }
        for(unsigned corner=0;corner<3;++corner) {
            const auto old=mesh.indices[i+corner];auto& next=remap[old];
            if(next==UINT32_MAX) {
                next=static_cast<std::uint32_t>(result.vertices.size());auto v=mesh.vertices[old];
                if(small)v.asset_material&=~(1U<<6U); // Mid substitute must outlive Near fade.
                result.vertices.push_back(v);
                result.structural_values.push_back(old<mesh.structural_values.size()?mesh.structural_values[old]:std::uint8_t{254U});
            }
            result.indices.push_back(next);
        }
    }
    mesh=std::move(result);
}

// Quality fallback: without a certificate, only exact duplicate vertices may
// be merged. Position, UV, colour and all material words remain bit-identical;
// unlike generic cards this keeps side/top silhouettes and lighting intact.
inline void flatten_optional_props(RoadRenderMesh& mesh) {
    std::map<std::array<unsigned char,sizeof(RoadRenderVertex)+1U>,std::uint32_t> vertices;
    RoadRenderMesh result;
    result.vertices.reserve(mesh.vertices.size());result.indices.reserve(mesh.indices.size());
    result.structural_values.reserve(mesh.vertices.size());
    std::vector<std::uint32_t> remap(mesh.vertices.size(),UINT32_MAX);
    for(const auto old:mesh.indices) {
        if(old>=mesh.vertices.size())return;
        auto& next=remap[old];
        if(next==UINT32_MAX) {
            std::array<unsigned char,sizeof(RoadRenderVertex)+1U> key{};
            std::memcpy(key.data(),&mesh.vertices[old],sizeof(RoadRenderVertex));
            key[sizeof(RoadRenderVertex)]=old<mesh.structural_values.size()?mesh.structural_values[old]:254;
            const auto [found,added]=vertices.emplace(key,static_cast<std::uint32_t>(result.vertices.size()));
            next=found->second;
            if(added){result.vertices.push_back(mesh.vertices[old]);result.structural_values.push_back(key[sizeof(RoadRenderVertex)]);}
        }
        result.indices.push_back(next);
    }
    mesh=std::move(result);
}

// A bounded 4x4 roof-height field retains stepped roofs without thousands of
// facade/interior triangles. Permanent foundation/lot geometry is appended later.
inline RoadRenderMesh far_building_proxy(const RoadRenderMesh& source) {
    if(source.vertices.empty())return {};
    std::array<float,3> lo{1e30F,1e30F,1e30F},hi{-1e30F,-1e30F,-1e30F};
    for(const auto& v:source.vertices)for(unsigned a=0;a<3;++a){lo[a]=std::min(lo[a],v.position[a]);hi[a]=std::max(hi[a],v.position[a]);}
    if(hi[0]-lo[0]<.01F||hi[2]-lo[2]<.01F)return source;
    RoadRenderMesh result;
    for(unsigned z=0;z<4;++z)for(unsigned x=0;x<4;++x) {
        const float x0=lo[0]+(hi[0]-lo[0])*static_cast<float>(x)/4,x1=lo[0]+(hi[0]-lo[0])*static_cast<float>(x+1)/4;
        const float z0=lo[2]+(hi[2]-lo[2])*static_cast<float>(z)/4,z1=lo[2]+(hi[2]-lo[2])*static_cast<float>(z+1)/4;
        const float cx=(x0+x1)*.5F,cz=(z0+z1)*.5F;
        float top=lo[1];const RoadRenderVertex* material=nullptr;
        for(std::size_t i=0;i+2<source.indices.size();i+=3) {
            const auto& a=source.vertices[source.indices[i]];const auto& b=source.vertices[source.indices[i+1]];const auto& c=source.vertices[source.indices[i+2]];
            const float d=(b.position[2]-c.position[2])*(a.position[0]-c.position[0])+(c.position[0]-b.position[0])*(a.position[2]-c.position[2]);
            if(std::abs(d)<1e-6F)continue;
            const float u=((b.position[2]-c.position[2])*(cx-c.position[0])+(c.position[0]-b.position[0])*(cz-c.position[2]))/d;
            const float v=((c.position[2]-a.position[2])*(cx-c.position[0])+(a.position[0]-c.position[0])*(cz-c.position[2]))/d;
            if(u<0||v<0||u+v>1)continue;
            const float height=u*a.position[1]+v*b.position[1]+(1-u-v)*c.position[1];
            if(height>top){top=height;material=&a;}
        }
        // Narrow roof peaks/equipment may not contain a cell centre. Preserve
        // their vertical silhouette in the cell containing their authored tip.
        for(const auto& vertex:source.vertices)if(vertex.position[0]>=x0&&vertex.position[0]<=x1&&
            vertex.position[2]>=z0&&vertex.position[2]<=z1&&vertex.position[1]>top) {
            top=vertex.position[1];material=&vertex;
        }
        if(!material||top<=lo[1]+.01F)continue;
        const std::array<std::array<float,3>,8> points{{{x0,lo[1],z0},{x1,lo[1],z0},{x1,lo[1],z1},{x0,lo[1],z1},{x0,top,z0},{x1,top,z0},{x1,top,z1},{x0,top,z1}}};
        const auto first=static_cast<std::uint32_t>(result.vertices.size());
        for(const auto& p:points){auto v=*material;std::copy(p.begin(),p.end(),v.position);v.asset_material=0;result.vertices.push_back(v);result.structural_values.push_back(254U);}
        constexpr std::array<unsigned,30> triangles{4,5,6,4,6,7,0,1,5,0,5,4,1,2,6,1,6,5,2,3,7,2,7,6,3,0,4,3,4,7};
        for(const auto index:triangles)result.indices.push_back(first+index);
    }
    return result.vertices.empty()||result.indices.size()>=source.indices.size()?source:result;
}
}
