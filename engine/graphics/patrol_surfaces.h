#pragma once
#include "engine/graphics/product_geometry.h"
#include <vector>

namespace metroplex::graphics::product::patrol {
inline constexpr double pi=3.14159265358979323846;
inline Point add(Point a,Point b){for(unsigned k=0;k<3;++k)a[k]+=b[k];return a;}
inline Point sub(Point a,Point b){for(unsigned k=0;k<3;++k)a[k]-=b[k];return a;}
inline Point mul(Point a,double t){for(auto& c:a)c*=t;return a;}
inline Point mix(Point a,Point b,double t){return add(mul(a,1-t),mul(b,t));}
inline Point cross(Point a,Point b){return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};}
inline double dot(Point a,Point b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
template<class Surface> inline Point normal_at(const Surface& s,double u,double v,Point outward){
    constexpr double e=.0001;
    auto n=unit(cross(sub(s(u+e,v),s(u-e,v)),sub(s(u,v+e),s(u,v-e))));
    return dot(n,outward)<0?mul(n,-1):n;
}
template<class Surface,class Normal> inline void patch(Builder b,Color color,unsigned nu,unsigned nv,const Surface& s,const Normal& normal){
    const auto first=static_cast<std::uint32_t>(b.mesh.vertices.size());
    for(unsigned i=0;i<=nu;++i)for(unsigned j=0;j<=nv;++j){
        const double u=double(i)/nu,v=double(j)/nv;b.vertex(s(u,v),normal(u,v),color);
    }
    const auto tri=[&](std::uint32_t a,std::uint32_t c,std::uint32_t d){
        const auto& av=b.mesh.vertices[a];const auto& cv=b.mesh.vertices[c];const auto& dv=b.mesh.vertices[d];
        Point x{},y{},n{};
        for(unsigned k=0;k<3;++k){x[k]=cv.position[k]-av.position[k];y[k]=dv.position[k]-av.position[k];
            n[k]=double((av.road_profile>>(k*10U))&1023U)*2/1023-1;}
        if(dot(cross(x,y),n)>=0)b.mesh.indices.insert(b.mesh.indices.end(),{a,c,d});
        else b.mesh.indices.insert(b.mesh.indices.end(),{a,d,c});
    };
    for(unsigned i=0;i<nu;++i)for(unsigned j=0;j<nv;++j){
        const auto a=first+i*(nv+1)+j,c=a+nv+1;tri(a,c,c+1);tri(a,c+1,a+1);
    }
}
template<class Surface> inline void patch(Builder b,Color color,unsigned nu,unsigned nv,const Surface& s,Point outward){
    patch(b,color,nu,nv,s,[&](double u,double v){return normal_at(s,u,v,outward);});
}
inline void panel(Builder b,std::span<const Point> points,Color color,Point normal){
    if(points.size()<3)return;
    const auto first=static_cast<std::uint32_t>(b.mesh.vertices.size());
    for(const auto& p:points)b.vertex(p,normal,color);
    for(unsigned i=1;i+1<points.size();++i){
        if(dot(cross(sub(points[i],points[0]),sub(points[i+1],points[0])),normal)>=0)
            b.mesh.indices.insert(b.mesh.indices.end(),{first,first+i,first+i+1});
        else b.mesh.indices.insert(b.mesh.indices.end(),{first,first+i+1,first+i});
    }
}
inline void rounded_box(Builder b,Color color,Point center,Point half,double radius,unsigned detail=0){
    for(unsigned axis=0;axis<3;++axis)for(double sign:{-1.,1.}){
        const unsigned a=(axis+1)%3,c=(axis+2)%3;Point outward{};outward[axis]=sign;
        patch(b,color,detail*2+2,detail*2+2,[&](double u,double v){
            Point p{},core{};p[axis]=sign*half[axis];p[a]=(2*u-1)*half[a];p[c]=(2*v-1)*half[c];
            for(unsigned k=0;k<3;++k)core[k]=std::clamp(p[k],-half[k]+radius,half[k]-radius);
            return add(center,add(core,mul(unit(sub(p,core)),radius)));
        },outward);
    }
}
inline void tube(Builder b,std::span<const Point> path,double radius,Color color,unsigned sides=8){
    if(path.size()<2)return;
    const auto first=static_cast<std::uint32_t>(b.mesh.vertices.size());Point previous{};
    for(std::size_t i=0;i<path.size();++i){
        const auto tangent=unit(sub(path[std::min(i+1,path.size()-1)],path[i?i-1:0]));
        auto u=i==0?unit(Point{-tangent[1],tangent[0],0}):unit(sub(previous,mul(tangent,dot(previous,tangent))));
        if(i==0&&std::abs(tangent[2])>.98)u={1,0,0};previous=u;
        const auto v=unit(cross(tangent,u));
        for(unsigned j=0;j<sides;++j){const double a=2*pi*j/sides;const auto n=add(mul(u,std::cos(a)),mul(v,std::sin(a)));
            b.vertex(add(path[i],mul(n,radius)),n,color);}
    }
    for(unsigned i=0;i+1<path.size();++i)for(unsigned j=0;j<sides;++j){
        const auto a=first+i*sides+j,c=first+i*sides+(j+1)%sides;
        b.mesh.indices.insert(b.mesh.indices.end(),{a,c,a+sides,c,c+sides,a+sides});
    }
}
inline double side_width(double x,double y){
    return .806-.018*std::pow((y-.73)/.65,2)-.064*std::pow(x/1.86,8)-.011*std::exp(-std::pow((y-.36)/.13,2));
}
inline Point side_point(double x,double y,double side){return {x,y,side*side_width(x,y)};}
inline Point cabin_point(double u,double v,double side){
    // B/C pillars stay upright. Only the front door's A-pillar boundary
    // retreats toward the roof; scaling the whole cabin skewed every pane.
    const double front=std::clamp((u-.615)/.385,0.,1.);
    return {-1.705+2.710*u+v*(.010*(1-u)-.595*front),
        std::lerp(1.13,1.715,v)+.012*std::sin(pi*u)*v,
        side*(std::lerp(.793,.731,v)+.004*std::sin(pi*u))};
}
inline Point front_glass(double u,double v){
    const double t=2*u-1;return {std::lerp(1.005,.410,v)+.018*(1-t*t)*std::sin(pi*v),
        std::lerp(1.13,1.715,v),t*std::lerp(.793,.731,v)};
}
inline Point rear_glass(double u,double v){
    const double t=2*u-1;return {std::lerp(-1.816,-1.705,v)-.016*(1-t*t),
        std::lerp(1.09,1.704,v),t*std::lerp(.739,.712,v)};
}
inline Point hood(double u,double v){
    const double t=2*v-1,corner=std::pow(std::max(0.,(std::abs(t)-.55)/.45),1.15);
    // The bonnet's forward edge retreats over the swept-up outer headlight,
    // leaving a genuine light opening instead of burying the lens below it.
    return {std::lerp(1.837-.050*t*t-.280*corner,1.005,u),
        std::lerp(1.022+.025*t*t+.109*corner,1.13,u)+.018*std::sin(pi*u),t*std::lerp(.790,.793,u)};
}
inline Point front_point(double z,double y){return {1.855-.15*std::pow(z/.805,4)-.025*std::pow((y-.68)/.55,2),y,z};}
inline Point rear_point(double z,double y){return {-1.855+.075*std::pow(z/.80,4)+.038*std::pow((y-.74)/.66,2),y,z};}
} // namespace metroplex::graphics::product::patrol
