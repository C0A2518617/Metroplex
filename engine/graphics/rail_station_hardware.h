#pragma once

#include "engine/graphics/rail_station_photo_details.h"

namespace metroplex::graphics::station_photo {

// A closed, planar-bevel case. The broad faces retain their original planes
// and overall dimensions, while 12 edge strips and 8 corner triangles catch
// light. There is no hidden square core or overlapping decorative bevel skin.
inline void beveled_box(Builder b,double u,double v,double bottom,double length,
    double width,double height,double bevel,Color tint,
    std::uint32_t surface=rail_station_painted_metal_surface) {
    const Point center{u,bottom+height*.5,v},half{length*.5,height*.5,width*.5};
    const double radius=std::clamp(bevel,0.,std::min({half[0],half[1],half[2]})*.45);
    if(radius<1.e-5) {b.box(u,v,bottom,length,width,height,tint,surface);return;}
    const auto face=[&](std::array<Point,4> p,Point outward) {
        const Point ab{p[1][0]-p[0][0],p[1][1]-p[0][1],p[1][2]-p[0][2]},
            ac{p[2][0]-p[0][0],p[2][1]-p[0][1],p[2][2]-p[0][2]};
        const Point normal{ab[1]*ac[2]-ab[2]*ac[1],ab[2]*ac[0]-ab[0]*ac[2],
            ab[0]*ac[1]-ab[1]*ac[0]};
        if(normal[0]*outward[0]+normal[1]*outward[1]+normal[2]*outward[2]<0.)
            std::reverse(p.begin(),p.end());
        for(auto& point:p)for(unsigned axis=0;axis<3;++axis)point[axis]+=center[axis];
        b.face(p,tint,surface);
    };
    for(unsigned axis=0;axis<3;++axis)for(double sign:{-1.,1.}) {
        const unsigned a=(axis+1)%3,c=(axis+2)%3;
        std::array<Point,4> p{};Point outward{};outward[axis]=sign;
        for(unsigned corner=0;corner<4;++corner) {
            p[corner][axis]=sign*half[axis];
            p[corner][a]=(corner==0||corner==3?-1.:1.)*(half[a]-radius);
            p[corner][c]=(corner<2?-1.:1.)*(half[c]-radius);
        }
        face(p,outward);
    }
    for(unsigned axis=0;axis<3;++axis) {
        const unsigned a=(axis+1)%3,c=(axis+2)%3;
        for(double sa:{-1.,1.})for(double sc:{-1.,1.}) {
            std::array<Point,4> p{};Point outward{};outward[a]=sa;outward[c]=sc;
            for(unsigned corner=0;corner<4;++corner) {
                p[corner][axis]=(corner<2?-1.:1.)*(half[axis]-radius);
                const bool first=corner==0||corner==3;
                p[corner][a]=sa*(half[a]-(first?0.:radius));
                p[corner][c]=sc*(half[c]-(first?radius:0.));
            }
            face(p,outward);
        }
    }
    for(double sx:{-1.,1.})for(double sy:{-1.,1.})for(double sz:{-1.,1.}) {
        const Point outward{sx,sy,sz};std::array<Point,4> p{};
        for(unsigned corner=0;corner<3;++corner)for(unsigned axis=0;axis<3;++axis)
            p[corner][axis]=outward[axis]*(half[axis]-(axis==corner?0.:radius));
        p[3]=p[2];face(p,outward);
    }
}

} // namespace metroplex::graphics::station_photo
