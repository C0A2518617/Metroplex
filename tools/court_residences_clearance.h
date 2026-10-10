#pragma once
#include "engine/graphics/road_render.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace metroplex::review::court_residences {
namespace detail {
using P=std::array<double,3>;
inline double clearance(const graphics::RoadRenderMesh& mesh,double x,double y,double z,double rx,double rz) {
    double result=1e20;
    for(std::size_t i=0;i<mesh.indices.size();i+=3) {
        std::vector<P> polygon;
        for(unsigned j=0;j<3;++j){const auto& p=mesh.vertices[mesh.indices[i+j]].position;polygon.push_back({p[0],p[1],p[2]});}
        for(const auto clip:std::array<std::array<double,3>,4>{{{0,x-rx,1},{0,x+rx,-1},{2,z-rz,1},{2,z+rz,-1}}}) {
            const auto axis=static_cast<unsigned>(clip[0]);std::vector<P> next;
            for(std::size_t j=0;j<polygon.size();++j) {
                const auto& a=polygon[j];const auto& b=polygon[(j+1)%polygon.size()];
                const double da=(a[axis]-clip[1])*clip[2],db=(b[axis]-clip[1])*clip[2];
                if(da>=0)next.push_back(a);
                if((da<0)!=(db<0)){const double t=da/(da-db);next.push_back({a[0]+t*(b[0]-a[0]),a[1]+t*(b[1]-a[1]),a[2]+t*(b[2]-a[2])});}
            }
            polygon=std::move(next);
        }
        if(polygon.empty())continue;
        double lo=1e20,hi=-1e20;for(const auto& p:polygon){lo=std::min(lo,p[1]);hi=std::max(hi,p[1]);}
        if(hi>y+.016)result=std::min(result,std::max(lo,y)-y);
    }
    return result;
}
inline double support(const graphics::RoadRenderMesh& mesh,double x,double y,double z) {
    double hit=1e20;
    for(std::size_t i=0;i<mesh.indices.size();i+=3) {
        const auto& a=mesh.vertices[mesh.indices[i]].position;
        const auto& b=mesh.vertices[mesh.indices[i+1]].position;
        const auto& c=mesh.vertices[mesh.indices[i+2]].position;
        const double den=(b[2]-c[2])*(a[0]-c[0])+(c[0]-b[0])*(a[2]-c[2]);
        if(std::abs(den)<1e-10)continue;
        const double u=((b[2]-c[2])*(x-c[0])+(c[0]-b[0])*(z-c[2]))/den;
        const double v=((c[2]-a[2])*(x-c[0])+(a[0]-c[0])*(z-c[2]))/den;
        if(u<-.00001 || v<-.00001 || u+v>1.00001)continue;
        const double top=u*a[1]+v*b[1]+(1-u-v)*c[1];
        if(top<=y+.031)hit=std::min(hit,y+.03-top);
    }
    return hit;
}
} // namespace detail
inline bool verify(std::size_t slot,const graphics::RoadRenderMesh& mesh,std::string* error=nullptr) {
    if(slot!=64 && slot!=65 && slot!=80)return true;
    const unsigned floors=slot==80?11U:8U;
    const double cz=slot==64?-.35:slot==65?-7.10:-3.70;
    const auto fail=[&](const std::string& reason){if(error)*error=std::to_string(slot)+" "+reason;return false;};
    for(unsigned floor=0;floor+1<floors;++floor) {
        const double base=.18+3.10*floor;
        for(unsigned flight=0;flight<2;++flight)for(unsigned step=0;step<9;++step) {
            const double x=1.27*flight,z=cz+(flight==0?1.98-.26*step:-.10+.26*step);
            const double y=base+1.55*flight+(3.10/18.)*(step+1);
            if(detail::support(mesh,x,y,z)>.045)return fail("unsupported core tread "+std::to_string(floor)+"/"+std::to_string(flight)+"/"+std::to_string(step));
            const auto clear=detail::clearance(mesh,x,y,z,.28,.060);
            if(clear<1.999)return fail("core tread headroom "+std::to_string(clear)+" at "+std::to_string(floor)+"/"+std::to_string(flight)+"/"+std::to_string(step));
        }
        for(const auto p:std::array<detail::P,3>{{{.635,base+1.55,cz-.87},{-.0,base,cz+2.80},{-1.57,base,cz}}}) {
            if(detail::support(mesh,p[0],p[1],p[2])>.045)return fail("unsupported core landing or bypass");
            if(detail::clearance(mesh,p[0],p[1],p[2],.28,.20)<1.999)return fail("core landing or bypass headroom");
        }
    }
    const double entry=slot==64?5.0:slot==65?10.35:1.90;
    if(detail::support(mesh,0,.18,entry)>.10)return fail("unsupported main approach");
    if(detail::clearance(mesh,0,.18,entry,.45,.18)<2.0)return fail("main approach headroom");
    if(slot==65 && detail::clearance(mesh,0,.184,4.0,.80,3.0)<20)return fail("courtyard void is roofed or blocked");
    if(slot==65)for(unsigned floor=0;floor<floors;++floor) {
        const double y=.21+3.10*floor;
        for(double x:{-3.2,-2.2,-1.,0.,1.,2.2,3.2})if(detail::support(mesh,x,y,-2.32)>.065)return fail("unsupported front core-gallery cross landing");
        const auto available=detail::clearance(mesh,0,y,-2.32,3.55,.50);
        if(available<2.0)return fail("blocked one-metre-wide core-gallery cross landing at floor "+std::to_string(floor)+" clearance "+std::to_string(available));
    }
    if(slot==64)for(unsigned floor=0;floor<floors;++floor) {
        const double y=.21+3.10*floor;
        for(double x:{-1.5,0.,1.5})if(detail::support(mesh,x,y,-5.3)>.065)return fail("unsupported rear cross gallery behind lift");
        if(detail::clearance(mesh,0,y,-5.3,1.75,.35)<2.0)return fail("blocked rear cross gallery behind lift");
    }
    for(unsigned floor=0;floor<floors;++floor)for(double s:{-1.,1.}) {
        const double base=.18+3.10*floor;
        const double x=s*(slot==64?2.45:slot==65?3.75:1.55),z=slot==64?-5.75:slot==65?-3.72:.92;
        if(detail::support(mesh,x,base+.03,z)>.065)return fail("unsupported core-gallery crossing");
        if(detail::clearance(mesh,x,base+.03,z,slot==64?.45:.55,.18)<2.0)return fail("blocked core-gallery crossing at floor "+std::to_string(floor));
    }
    if(slot==80) {
        for(unsigned f:{4U,8U})for(double s:{-1.,1.}) {
            const double oldfront=6.15-(f==4?0.:1.)*(s<0?2.15:1.65);
            const double y=.18+3.10*f+.14;
            if(detail::support(mesh,s*6.52,y,oldfront+.75)>.05)return fail("unsupported usable setback terrace");
            if(detail::clearance(mesh,s*6.52,y,oldfront+.75,.40,.24)<2.0)return fail("setback terrace headroom");
        }
    }
    return true;
}
} // namespace metroplex::review::court_residences
