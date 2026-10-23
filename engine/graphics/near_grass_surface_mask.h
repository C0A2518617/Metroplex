#pragma once

#include "engine/graphics/parcel_life_dressing.h"
#include "engine/graphics/parcel_ground_plan.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <span>
#include <unordered_map>
#include <vector>

namespace metroplex::graphics {

// Derived from the actual published landscape, including managed public
// paving that has no simulation parcel. Build the city index only when the
// landscape changes, then select a small local copy for grass generation.
class NearGrassSurfaceMask {
    struct Triangle {
        std::array<std::array<double,3U>,3U> points{};
        double min_x{},min_z{},max_x{},max_z{};
        bool hard{},reserved{};
    };
    static constexpr double cell_size=8.;
    std::vector<Triangle> triangles_;
    std::unordered_map<std::uint64_t,std::vector<std::size_t>> cells_;
    std::vector<std::size_t> oversized_;
    static std::uint64_t key(int x,int z) noexcept {
        return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(x))<<32U) |
            static_cast<std::uint32_t>(z);
    }
    void append(Triangle triangle) {
        for(const auto& p:triangle.points) for(const auto value:p)
            if(!std::isfinite(value) || std::abs(value)>1.0e9) return;
        triangle.min_x=triangle.max_x=triangle.points[0][0];
        triangle.min_z=triangle.max_z=triangle.points[0][2];
        for(const auto& p:triangle.points) {
            triangle.min_x=std::min(triangle.min_x,p[0]); triangle.max_x=std::max(triangle.max_x,p[0]);
            triangle.min_z=std::min(triangle.min_z,p[2]); triangle.max_z=std::max(triangle.max_z,p[2]);
        }
        const auto index=triangles_.size();
        triangles_.push_back(triangle);
        const int min_x=static_cast<int>(std::floor(triangle.min_x/cell_size));
        const int max_x=static_cast<int>(std::floor(triangle.max_x/cell_size));
        const int min_z=static_cast<int>(std::floor(triangle.min_z/cell_size));
        const int max_z=static_cast<int>(std::floor(triangle.max_z/cell_size));
        // A long triangle never allocates a world-sized grid. Retain one
        // overflow reference, filtered into local masks by its actual AABB.
        if((std::int64_t(max_x)-min_x+1)*(std::int64_t(max_z)-min_z+1)>1024) {
            oversized_.push_back(index);return;
        }
        for(int z=min_z;z<=max_z;++z)
            for(int x=min_x;x<=max_x;++x)
                cells_[key(x,z)].push_back(index);
    }
    static double cross(double ax,double az,double bx,double bz) noexcept { return ax*bz-az*bx; }
public:
    void rebuild(const RoadRenderMesh& mesh,
        const std::function<double(double,double)>& terrain_height={}) {
        triangles_.clear(); cells_.clear(); oversized_.clear();
        for(std::size_t i=0;i+2U<mesh.indices.size();i+=3U) {
            const auto ai=mesh.indices[i],bi=mesh.indices[i+1U],ci=mesh.indices[i+2U];
            if(ai>=mesh.vertices.size() || bi>=mesh.vertices.size() || ci>=mesh.vertices.size()) continue;
            const auto& a=mesh.vertices[ai]; const auto& b=mesh.vertices[bi]; const auto& c=mesh.vertices[ci];
            if(a.road_profile!=0U || b.road_profile!=0U || c.road_profile!=0U) continue;
            const bool tagged=(a.asset_material&0x40000080U)==parcel_life_ground_material_marker;
            const auto texture=a.asset_material&parcel_life_ground_texture_mask;
            const bool hard=texture==parcel_life_ground_asphalt_texture ||
                texture==parcel_life_ground_concrete_texture || texture==parcel_life_ground_gravel_01_texture ||
                texture==parcel_life_ground_gravel_02_texture;
            // Older park paths retain plain grey concrete. Recognise only
            // genuinely ground-level grey triangles, never grey furniture.
            const bool grey=a.asset_material==0U && terrain_height &&
                std::max({a.color[0],a.color[1],a.color[2]})-
                    std::min({a.color[0],a.color[1],a.color[2]})<.075F &&
                a.color[0]>.10F && a.color[0]<.85F;
            if(!tagged && !grey) continue;
            const double ux=b.position[0]-a.position[0],uy=b.position[1]-a.position[1],uz=b.position[2]-a.position[2];
            const double vx=c.position[0]-a.position[0],vy=c.position[1]-a.position[1],vz=c.position[2]-a.position[2];
            const double nx=uy*vz-uz*vy,ny=uz*vx-ux*vz,nz=ux*vy-uy*vx;
            if(!std::isfinite(nx+ny+nz) || std::abs(ny)<1e-8 ||
                std::abs(ny)<std::hypot(nx,nz)*.7) continue;
            if(!tagged) {
                const double x=(double(a.position[0])+b.position[0]+c.position[0])/3.;
                const double z=(double(a.position[2])+b.position[2]+c.position[2])/3.;
                const double y=(double(a.position[1])+b.position[1]+c.position[1])/3.;
                const double ground=terrain_height(x,z);
                if(!std::isfinite(ground) || y<ground-.10 || y>ground+.25) continue;
            }
            Triangle triangle{}; triangle.hard=tagged ? hard : true;
            for(unsigned p=0;p<3;++p) {
                const auto& vertex=mesh.vertices[mesh.indices[i+p]];
                triangle.points[p]={vertex.position[0],vertex.position[1],vertex.position[2]};
            }
            append(triangle);
        }
    }

    [[nodiscard]] NearGrassSurfaceMask local(double x,double z,double radius) const {
        NearGrassSurfaceMask result;
        if(!std::isfinite(x) || !std::isfinite(z) || std::abs(x)>1.0e9 || std::abs(z)>1.0e9 ||
            !std::isfinite(radius) || radius<=0. || radius>512.) return result;
        std::vector<std::size_t> candidates=oversized_;
        for(int cz=static_cast<int>(std::floor((z-radius)/cell_size));cz<=static_cast<int>(std::floor((z+radius)/cell_size));++cz)
            for(int cx=static_cast<int>(std::floor((x-radius)/cell_size));cx<=static_cast<int>(std::floor((x+radius)/cell_size));++cx)
                if(const auto cell=cells_.find(key(cx,cz));cell!=cells_.end())
                    candidates.insert(candidates.end(),cell->second.begin(),cell->second.end());
        std::sort(candidates.begin(),candidates.end());
        candidates.erase(std::unique(candidates.begin(),candidates.end()),candidates.end());
        for(const auto index:candidates) {
            const auto& t=triangles_[index];
            const double dx=std::max({t.min_x-x,0.,x-t.max_x});
            const double dz=std::max({t.min_z-z,0.,z-t.max_z});
            if(dx*dx+dz*dz<=radius*radius) result.append(t);
        }
        return result;
    }

    void reserve_polygon(std::span<const parcel_ground::Point> polygon) {
        for(std::size_t i=1U;i+1U<polygon.size();++i) {
            Triangle triangle{}; triangle.hard=true; triangle.reserved=true;
            const std::array<std::size_t,3U> indices{0U,i,i+1U};
            for(unsigned p=0;p<3;++p) triangle.points[p]={polygon[indices[p]][0],0.,polygon[indices[p]][1]};
            append(triangle);
        }
    }

    [[nodiscard]] bool contains(double x,double z) const noexcept {
        if(!std::isfinite(x) || !std::isfinite(z) || std::abs(x)>1.0e9 || std::abs(z)>1.0e9) return false;
        const auto found=cells_.find(key(static_cast<int>(std::floor(x/cell_size)),
            static_cast<int>(std::floor(z/cell_size))));
        double top=-std::numeric_limits<double>::infinity();
        bool hard=false;
        const auto visit=[&](std::size_t index) {
            const auto& t=triangles_[index]; const auto& a=t.points[0]; const auto& b=t.points[1]; const auto& c=t.points[2];
            if(x<t.min_x-.0001 || x>t.max_x+.0001 || z<t.min_z-.0001 || z>t.max_z+.0001) return false;
            const double denominator=cross(b[0]-a[0],b[2]-a[2],c[0]-a[0],c[2]-a[2]);
            if(std::abs(denominator)<1e-10) return false;
            const double u=cross(x-a[0],z-a[2],c[0]-a[0],c[2]-a[2])/denominator;
            const double v=cross(b[0]-a[0],b[2]-a[2],x-a[0],z-a[2])/denominator;
            if(u<-.00001 || v<-.00001 || u+v>1.00001) return false;
            if(t.reserved) return true;
            const double height=a[1]+u*(b[1]-a[1])+v*(c[1]-a[1]);
            if(height>top+.001) {top=height;hard=t.hard;}
            else if(std::abs(height-top)<=.001) hard=hard || t.hard;
            return false;
        };
        if(found!=cells_.end()) for(const auto index:found->second) if(visit(index)) return true;
        for(const auto index:oversized_) if(visit(index)) return true;
        return hard;
    }
    [[nodiscard]] std::size_t triangle_count() const noexcept {return triangles_.size();}
};
} // namespace metroplex::graphics
