#pragma once

#include "engine/graphics/product_geometry.h"
#include <vector>

namespace metroplex::graphics::product::liftback {

inline Point add(Point a,Point b) { for(unsigned k=0;k<3;++k)a[k]+=b[k];return a; }
inline Point sub(Point a,Point b) { for(unsigned k=0;k<3;++k)a[k]-=b[k];return a; }
inline Point mul(Point a,double t) { for(auto& c:a)c*=t;return a; }
inline Point mix(Point a,Point b,double t) { return add(mul(a,1-t),mul(b,t)); }
inline Point cross(Point a,Point b) { return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]}; }
inline double dot(Point a,Point b) { return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]; }

// Each patch has its own tangent space. A wheel aperture only clips the
// domain of the side panel: it never lifts a whole longitudinal body ring.
// Consequently the shading normal of a door cannot depend on the tyre cut.
template<class Surface> inline Point surface_normal(const Surface& surface,double u,double v,Point outward) {
    constexpr double e=.0001;
    auto n=unit(cross(sub(surface(u+e,v),surface(u-e,v)),sub(surface(u,v+e),surface(u,v-e))));
    if(dot(n,outward)<0)n=mul(n,-1);
    return n;
}
template<class Surface,class Normal> inline void patch(Builder b,Color color,unsigned nu,unsigned nv,
    const Surface& surface,const Normal& normal) {
    const auto base=static_cast<std::uint32_t>(b.mesh.vertices.size());
    for(unsigned i=0;i<=nu;++i)for(unsigned j=0;j<=nv;++j) {
        const double u=double(i)/nu,v=double(j)/nv;
        b.vertex(surface(u,v),normal(u,v),color);
    }
    for(unsigned i=0;i<nu;++i)for(unsigned j=0;j<nv;++j) {
        const auto a=base+i*(nv+1)+j,c=a+nv+1;
        const auto p=surface(double(i)/nu,double(j)/nv),q=surface(double(i+1)/nu,double(j)/nv),
            r=surface(double(i+1)/nu,double(j+1)/nv);
        if(dot(cross(sub(q,p),sub(r,p)),normal((i+.5)/nu,(j+.5)/nv))>=0)
            b.mesh.indices.insert(b.mesh.indices.end(),{a,c,c+1,a,c+1,a+1});
        else b.mesh.indices.insert(b.mesh.indices.end(),{a,c+1,c,a,a+1,c+1});
    }
}
template<class Surface> inline void patch(Builder b,Color color,unsigned nu,unsigned nv,
    const Surface& surface,Point outward) {
    patch(b,color,nu,nv,surface,[&](double u,double v){return surface_normal(surface,u,v,outward);});
}

struct BodyStation { double x,w,belt,roof,rail; };
inline constexpr std::array<BodyStation,12> body_stations{{
    {-2.30,.716,.973,1.012,.608}, {-2.14,.852,1.037,1.119,.682},
    {-1.88,.882,1.039,1.178,.692}, {-1.50,.889,1.016,1.296,.672},
    {-1.08,.884,.990,1.408,.654}, {-.58,.873,.956,1.43,.653},
    {-.12,.870,.928,1.407,.669}, {.32,.878,.906,1.290,.705},
    {.76,.891,.870,1.078,.751}, {1.075,.889,.865,.945,.782},
    {1.47,.883,.881,.928,.800}, {1.80,.860,.864,.912,.827}}};

inline double profile(double x,double BodyStation::* member) {
    std::size_t i=0;
    while(i+2<body_stations.size()&&x>body_stations[i+1].x)++i;
    const auto& a=body_stations[i];const auto& b=body_stations[i+1];
    const double t=(x-a.x)/(b.x-a.x),delta=(b.*member-a.*member)/(b.x-a.x);
    const auto slope=[&](std::size_t j) {
        if(j==0||j+1==body_stations.size())return delta;
        const double p=(body_stations[j].*member-body_stations[j-1].*member)/(body_stations[j].x-body_stations[j-1].x),
            q=(body_stations[j+1].*member-body_stations[j].*member)/(body_stations[j+1].x-body_stations[j].x);
        return p*q<=0?0.:2*p*q/(p+q);
    };
    return (2*t*t*t-3*t*t+1)*(a.*member)+(t*t*t-2*t*t+t)*(b.x-a.x)*slope(i)+
        (-2*t*t*t+3*t*t)*(b.*member)+(t*t*t-t*t)*(b.x-a.x)*slope(i+1);
}
inline double belt(double x) { return profile(x,&BodyStation::belt); }
inline double side_width(double x,double y) {
    const double h=(y-.19)/(belt(x)-.19);
    // A broad convex shoulder and a restrained concave lower door press.
    // Smooth analytic derivatives keep long reflection bands continuous.
    const double press_height=.27-.055*std::tanh(x*1.25);
    const double waist=.018*std::exp(-std::pow((h-press_height)/.16,2));
    return profile(x,&BodyStation::w)*(.952+.045*std::sin(3.141592653589793*h*.88))-waist;
}
inline Point side_point(double x,double y,double side) { return {x,y,side*side_width(x,y)}; }
inline Point side_normal(double x,double y,double side) {
    constexpr double e=.0001;
    return unit({-(side_width(x+e,y)-side_width(x-e,y))/(2*e),
        -(side_width(x,y+e)-side_width(x,y-e))/(2*e),side});
}
inline Point roof_point(double x,double t) {
    return {x,profile(x,&BodyStation::roof)-.026*t*t,profile(x,&BodyStation::rail)*t};
}
inline Point window_point(double x,double v,double side) {
    const double low=belt(x)+.016,high=profile(x,&BodyStation::roof)-.053;
    return {x,std::lerp(low,high,v),side*std::lerp(profile(x,&BodyStation::w)*.949,
        profile(x,&BodyStation::rail)+.023,v)};
}
inline Point nose_upper(double t) {
    return {2.295-.495*std::pow(std::abs(t),3),.774+.136*t*t,.847*t};
}
inline Point nose_lower(double t) {
    // The chamber pinches out into the fender at its outboard tip. A
    // constant-height end here would leave a rectangular black side wall.
    const double y=.663+.131*std::pow(t,4)+.106*std::pow(t,12);
    return {2.313-.513*std::pow(std::abs(t),3),y,
        std::lerp(side_width(1.80,y),.847,std::pow(t,8))*t};
}
inline Point hood_point(double u,double t) {
    const auto front=nose_upper(t);
    const Point rear{1.075, .945-.026*std::pow(.866*t/.782,2), .866*t};
    auto p=mix(front,rear,u);
    p[1]+=.012*std::sin(3.141592653589793*u)*(1-t*t);
    return p;
}
inline Point nose_point(double t,double y) {
    return {2.313-.513*std::pow(std::abs(t),3)+.015*std::sin((y-.21)*5)*(1-std::abs(t)),
        y,side_width(1.80,y)*t};
}
// The headlight has its own forward-facing surface and depth. Its Y
// coordinates are authoritative; never project them onto the bonnet.
inline Point lamp_point(double t,double v,double offset=0.) {
    auto p=mix(nose_lower(t),nose_upper(t),v);
    p[0]+=offset;
    return p;
}

// A bevelled cuboid is useful for the visible seat bolsters, headrests,
// dashboard and handle supports. Normals follow the bevel, not a sphere.
inline void rounded_box(Builder b,Color color,Point center,Point half,double radius,unsigned detail=1) {
    for(unsigned axis=0;axis<3;++axis)for(double sign:{-1.,1.}) {
        const unsigned a=(axis+1)%3,c=(axis+2)%3;
        const auto point=[&](double u,double v) {
            Point p{};p[axis]=sign*half[axis];p[a]=(2*u-1)*half[a];p[c]=(2*v-1)*half[c];
            Point core{};
            for(unsigned k=0;k<3;++k)core[k]=std::clamp(p[k],-half[k]+radius,half[k]-radius);
            return add(center,add(core,mul(unit(sub(p,core)),radius)));
        };
        Point outward{};outward[axis]=sign;
        patch(b,color,detail*2+2,detail*2+2,point,outward);
    }
}
} // namespace metroplex::graphics::product::liftback
