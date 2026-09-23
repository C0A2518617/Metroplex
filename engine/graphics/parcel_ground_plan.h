#pragma once

#include "engine/building/parcel_building.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <span>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace metroplex::graphics::parcel_ground {
using Point = std::array<double, 2>;
using Polygon = std::vector<Point>;

inline double dot(Point a, Point b) { return a[0]*b[0]+a[1]*b[1]; }
inline Polygon corners(const building::ParcelFootprint& f) {
    Polygon p;
    const double c=std::cos(f.rotation),s=std::sin(f.rotation);
    for(const auto q:std::array<Point,4>{{{-1,-1},{1,-1},{1,1},{-1,1}}})
        p.push_back({f.center_x+q[0]*f.width*.5*c-q[1]*f.depth*.5*s,
            f.center_z+q[0]*f.width*.5*s+q[1]*f.depth*.5*c});
    return p;
}
inline Polygon clip(Polygon polygon,Point n,double limit) {
    Polygon result;
    if(polygon.empty())return result;
    auto previous=polygon.back();
    double pd=dot(previous,n)-limit;
    for(const auto current:polygon) {
        const double cd=dot(current,n)-limit;
        if((cd<=0)!=(pd<=0)) {
            const double t=pd/(pd-cd);
            result.push_back({previous[0]+t*(current[0]-previous[0]),
                previous[1]+t*(current[1]-previous[1])});
        }
        if(cd<=0)result.push_back(current);
        previous=current;pd=cd;
    }
    return result;
}
inline Polygon intersect(Polygon polygon,std::span<const Point> boundary) {
    for(std::size_t i=0;i<boundary.size()&&!polygon.empty();++i) {
        const auto a=boundary[i],b=boundary[(i+1)%boundary.size()];
        const Point normal{b[1]-a[1],a[0]-b[0]};
        polygon=clip(std::move(polygon),normal,dot(a,normal));
    }
    return polygon;
}
inline bool contains(std::span<const Point> polygon,Point p) {
    if(polygon.size()<3)return false;
    for(std::size_t i=0;i<polygon.size();++i) {
        const auto a=polygon[i],b=polygon[(i+1)%polygon.size()];
        if((b[0]-a[0])*(p[1]-a[1])-(b[1]-a[1])*(p[0]-a[0])<-.0001)return false;
    }
    return true;
}
inline double area(std::span<const Point> polygon) {
    double twice=0;
    for(std::size_t i=0;i<polygon.size();++i) {
        const auto a=polygon[i],b=polygon[(i+1)%polygon.size()];
        twice+=a[0]*b[1]-b[0]*a[1];
    }
    return std::abs(twice)*.5;
}

struct Corridor { Point from{},to{}; double half_width=0; };
struct ReservedSurface { Polygon polygon; Point minimum{},maximum{}; };

// A presentation-only property subdivision, shared by generated and edited
// cities. It never changes simulation parcel area or building scale. Shared
// boundaries bisect the *gap between footprints*, not their centres, so a
// large neighbour cannot consume the smaller building's foundation.
struct Plan {
    std::vector<Corridor> corridors;
    std::vector<ReservedSurface> public_surfaces;
    struct Bins {
        std::unordered_map<std::uint64_t,std::vector<std::size_t>> cells;
        static std::uint64_t key(int x,int z) {
            return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(x))<<32U)|static_cast<std::uint32_t>(z);
        }
        void add(Point minimum,Point maximum,std::size_t index) {
            for(int z=static_cast<int>(std::floor(minimum[1]/32));z<=static_cast<int>(std::floor(maximum[1]/32));++z)
                for(int x=static_cast<int>(std::floor(minimum[0]/32));x<=static_cast<int>(std::floor(maximum[0]/32));++x)
                    cells[key(x,z)].push_back(index);
        }
        std::vector<std::size_t> query(Point centre,double radius) const {
            std::vector<std::size_t> result;
            for(int z=static_cast<int>(std::floor((centre[1]-radius)/32));z<=static_cast<int>(std::floor((centre[1]+radius)/32));++z)
                for(int x=static_cast<int>(std::floor((centre[0]-radius)/32));x<=static_cast<int>(std::floor((centre[0]+radius)/32));++x)
                    if(const auto it=cells.find(key(x,z));it!=cells.end())result.insert(result.end(),it->second.begin(),it->second.end());
            std::sort(result.begin(),result.end());result.erase(std::unique(result.begin(),result.end()),result.end());
            return result;
        }
    };
    Bins parcels_index,roads_index,public_index;
    void prepare(std::span<const building::ParcelRecord> parcels) {
        parcels_index.cells.clear();roads_index.cells.clear();public_index.cells.clear();
        for(std::size_t i=0;i<parcels.size();++i) {
            Point minimum{1e30,1e30},maximum{-1e30,-1e30};
            for(auto p:corners(parcels[i].footprint))for(unsigned a=0;a<2;++a) {
                minimum[a]=std::min(minimum[a],p[a]);maximum[a]=std::max(maximum[a],p[a]);
            }
            parcels_index.add(minimum,maximum,i);
        }
        for(std::size_t i=0;i<corridors.size();++i) {
            const auto& line=corridors[i];
            const auto steps=static_cast<unsigned>(std::ceil(std::hypot(line.to[0]-line.from[0],line.to[1]-line.from[1])/32.))+1U;
            for(unsigned step=0;step<steps;++step) {
                const double a=static_cast<double>(step)/steps,b=static_cast<double>(step+1)/steps;
                const Point p{std::lerp(line.from[0],line.to[0],a),std::lerp(line.from[1],line.to[1],a)},
                    q{std::lerp(line.from[0],line.to[0],b),std::lerp(line.from[1],line.to[1],b)};
                roads_index.add({std::min(p[0],q[0])-line.half_width,std::min(p[1],q[1])-line.half_width},
                    {std::max(p[0],q[0])+line.half_width,std::max(p[1],q[1])+line.half_width},i);
            }
        }
        for(std::size_t i=0;i<public_surfaces.size();++i)
            public_index.add(public_surfaces[i].minimum,public_surfaces[i].maximum,i);
    }

    void reserve(Polygon polygon) {
        if(polygon.size()<3 || area(polygon)<.20)return;
        double signed_area=0;
        for(std::size_t i=0;i<polygon.size();++i) {
            const auto a=polygon[i],b=polygon[(i+1)%polygon.size()];
            signed_area+=a[0]*b[1]-b[0]*a[1];
        }
        if(signed_area<0)std::reverse(polygon.begin(),polygon.end());
        ReservedSurface surface{std::move(polygon),{1e30,1e30},{-1e30,-1e30}};
        for(const auto p:surface.polygon)for(unsigned axis=0;axis<2;++axis) {
            surface.minimum[axis]=std::min(surface.minimum[axis],p[axis]);
            surface.maximum[axis]=std::max(surface.maximum[axis],p[axis]);
        }
        public_surfaces.push_back(std::move(surface));
    }

    [[nodiscard]] Polygon property(const building::ParcelRecord& owner,
        std::span<const building::ParcelRecord> neighbours) const {
        const auto core=corners(owner.footprint);
        const Point centre{owner.footprint.center_x,owner.footprint.center_z};
        // The local search horizon is not painted: every accepted extension
        // must end at an observed neighbour, street or reserved public edge.
        const double reach=std::clamp(std::max(owner.footprint.width,
            owner.footprint.depth)*3.,24.,72.);
        Polygon result{{centre[0]-reach,centre[1]-reach},{centre[0]+reach,centre[1]-reach},
            {centre[0]+reach,centre[1]+reach},{centre[0]-reach,centre[1]+reach}};
        const auto separate=[&](std::span<const Point> obstacle,bool shared) {
            double best_gap=-1e30,own_edge=0,other_edge=0;
            Point best_normal{};
            const auto axes=[&](std::span<const Point> shape) {
                for(std::size_t i=0;i<shape.size();++i) {
                    const auto a=shape[i],b=shape[(i+1)%shape.size()];
                    const double length=std::hypot(b[0]-a[0],b[1]-a[1]);
                    if(length<1e-8)continue;
                    for(double sign:{-1.,1.}) {
                        const Point n{sign*(b[1]-a[1])/length,sign*(a[0]-b[0])/length};
                        double hi=-1e30,lo=1e30;
                        for(auto p:core)hi=std::max(hi,dot(p,n));
                        for(auto p:obstacle)lo=std::min(lo,dot(p,n));
                        if(lo-hi>best_gap+1e-8 || (std::abs(lo-hi-best_gap)<1e-8 && std::abs(n[0])>std::abs(best_normal[0])+1e-8))
                            {best_gap=lo-hi;best_normal=n;own_edge=hi;other_edge=lo;}
                    }
                }
            };
            axes(core);axes(obstacle);
            if(best_gap>=0)result=clip(std::move(result),best_normal,
                shared ? (own_edge+other_edge)*.5 : other_edge-.015);
        };
        for(const auto index:parcels_index.query(centre,reach*2)) {
            const auto& other=neighbours[index];
            if(other.id==owner.id)continue;
            const double radius=std::hypot(other.footprint.width,other.footprint.depth)*.5;
            if(std::abs(other.footprint.center_x-centre[0])>reach*2+radius ||
                std::abs(other.footprint.center_z-centre[1])>reach*2+radius)continue;
            separate(corners(other.footprint),true);
        }
        for(const auto index:roads_index.query(centre,reach*1.5)) {
            const auto& line=corridors[index];
            const double dx=line.to[0]-line.from[0],dz=line.to[1]-line.from[1];
            const double length2=dx*dx+dz*dz;
            if(length2<1e-8)continue;
            const double t=std::clamp(((centre[0]-line.from[0])*dx+
                (centre[1]-line.from[1])*dz)/length2,0.,1.);
            const Point closest{line.from[0]+dx*t,line.from[1]+dz*t};
            const double distance=std::hypot(closest[0]-centre[0],closest[1]-centre[1]);
            if(distance<1e-5 || distance>reach*1.5+line.half_width)continue;
            const Point n{(closest[0]-centre[0])/distance,(closest[1]-centre[1])/distance};
            result=clip(std::move(result),n,dot(closest,n)-line.half_width-.035);
        }
        for(const auto index:public_index.query(centre,reach)) {
            const auto& surface=public_surfaces[index];
            if(surface.maximum[0]<centre[0]-reach || surface.minimum[0]>centre[0]+reach ||
                surface.maximum[1]<centre[1]-reach || surface.minimum[1]>centre[1]+reach)continue;
            separate(surface.polygon,false);
        }
        // An isolated rural parcel has no inferred right to the whole map.
        // Any unbounded side falls back to the recorded parcel edge.
        for(unsigned axis=0;axis<2;++axis)for(double sign:{-1.,1.}) {
            const bool unbounded=std::any_of(result.begin(),result.end(),[&](Point p){
                return sign*(p[axis]-centre[axis])>reach-.01;});
            if(!unbounded)continue;
            Point n{};n[axis]=sign;
            double edge=-1e30;for(auto p:core)edge=std::max(edge,dot(p,n));
            result=clip(std::move(result),n,edge);
        }
        return result;
    }
};
} // namespace metroplex::graphics::parcel_ground
