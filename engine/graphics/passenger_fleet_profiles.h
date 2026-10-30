#pragma once
#include "engine/graphics/product_geometry.h"
#include "engine/graphics/liftback_surfaces.h"
#include <cstdint>
#include <vector>

namespace metroplex::graphics::product::passenger_fleet {
inline constexpr double pi=3.14159265358979323846;
struct Dimensions { double length,width,height,wheelbase; };
inline constexpr Dimensions kei_dimensions{3.395,1.475,1.790,2.520};
inline constexpr Dimensions hatchback_dimensions{3.950,1.695,1.495,2.550};
inline constexpr Dimensions wagon_dimensions{4.400,1.695,1.475,2.600};
inline constexpr const Dimensions& dimensions_for(std::uint8_t style) noexcept {
    return style==2U?hatchback_dimensions:style==3U?wagon_dimensions:kei_dimensions;
}
// Measured silhouettes from the manufacturer photographs listed in
// out/visual_review/fleet/passenger-references/sources.txt. X points forward.
struct Station { double x,width,belt,roof,rail; };
struct Model {
    Dimensions dimensions;
    double front_axle,rear_axle,radius,track,front_corner,rear_corner;
    double windshield_base,roof_front,roof_rear,rear_glass_base,window_rear;
    std::array<Station,10> stations;
};
inline constexpr Model kei{
    kei_dimensions,1.26,-1.26,.279,.6525,.075,.075,
    .990,.650,-1.455,-1.615,-1.48,
    {{{-1.6975,.665,1.030,1.085,.590},{-1.615,.720,1.040,1.240,.620},
      {-1.455,.7375,1.040,1.755,.642},{-1.13,.7375,1.037,1.780,.656},
      {-.55,.7375,1.035,1.790,.665},{.15,.7375,1.035,1.790,.665},
      {.65,.735,1.035,1.764,.655},{.990,.728,1.030,1.105,.680},
      {1.35,.728,.980,1.048,.692},{1.6975,.652,.945,.997,.615}}}};
inline constexpr Model hatchback{
    hatchback_dimensions,1.235,-1.315,.3015,.735,.235,.175,
    .935,.110,-1.100,-1.770,-1.485,
    {{{-1.975,.695,1.000,1.030,.625},{-1.77,.785,1.030,1.160,.640},
      {-1.40,.841,1.035,1.390,.615},{-1.10,.8475,1.020,1.465,.595},
      {-.55,.833,.970,1.495,.601},{.11,.817,.929,1.457,.625},
      {.60,.831,.910,1.197,.686},{.935,.842,.890,1.030,.727},
      {1.45,.8475,.805,.902,.750},{1.975,.680,.748,.797,.631}}}};
inline constexpr Model wagon{
    wagon_dimensions,1.36,-1.24,.3035,.735,.240,.135,
    1.025,.190,-1.595,-2.025,-1.860,
    {{{-2.20,.691,.900,.935,.617},{-2.085,.775,.927,1.080,.662},
      {-1.86,.817,.949,1.342,.680},{-1.595,.836,.950,1.452,.684},
      {-.85,.841,.927,1.475,.676},{.190,.823,.905,1.455,.657},
      {.66,.838,.891,1.229,.699},{1.025,.8475,.865,.984,.748},
      {1.66,.841,.822,.895,.771},{2.20,.698,.739,.814,.640}}}};
inline constexpr const Model& model_for(std::uint8_t style) noexcept {
    return style==2U?hatchback:style==3U?wagon:kei;
}
inline double profile(const Model& m,double x,double Station::*member) {
    const auto& p=m.stations;
    std::size_t i=0;
    while(i+2<p.size()&&x>p[i+1].x)++i;
    const auto& a=p[i];const auto& b=p[i+1];
    const double t=std::clamp((x-a.x)/(b.x-a.x),0.,1.);
    const auto slope=[&](std::size_t j) {
        if(j==0)return (p[1].*member-p[0].*member)/(p[1].x-p[0].x);
        if(j+1==p.size())return (p[j].*member-p[j-1].*member)/(p[j].x-p[j-1].x);
        const double d=(p[j].*member-p[j-1].*member)/(p[j].x-p[j-1].x),
            e=(p[j+1].*member-p[j].*member)/(p[j+1].x-p[j].x);
        return d*e<=0?0.:2*d*e/(d+e);
    };
    return (2*t*t*t-3*t*t+1)*(a.*member)+(t*t*t-2*t*t+t)*(b.x-a.x)*slope(i)+
        (-2*t*t*t+3*t*t)*(b.*member)+(t*t*t-t*t)*(b.x-a.x)*slope(i+1);
}
inline double belt(const Model& m,double x){return profile(m,x,&Station::belt);}
inline double side_width(const Model& m,double x,double y) {
    const double h=std::clamp((y-.18)/(belt(m,x)-.18),0.,1.);
    const bool box=m.dimensions.length<3.5;
    const double press=box?.006:.023*std::exp(-std::pow((h-.30)/.20,2));
    return profile(m,x,&Station::width)*(.952+.048*std::sin(pi*h*.72))-press;
}
inline Point side_point(const Model& m,double x,double y,double side) {
    return {x,y,side*side_width(m,x,y)};
}
inline Point side_normal(const Model& m,double x,double y,double side) {
    constexpr double e=.0002;
    return unit({-(side_width(m,x+e,y)-side_width(m,x-e,y))/(2*e),
        -(side_width(m,x,y+e)-side_width(m,x,y-e))/(2*e),side});
}
inline Point roof_point(const Model& m,double x,double t) {
    return {x,profile(m,x,&Station::roof)-.030*t*t,
        profile(m,x,&Station::rail)*t};
}
inline Point window_point(const Model& m,double x,double v,double side) {
    const double low=belt(m,x)+.023,high=std::max(low+.020,profile(m,x,&Station::roof)-.052);
    return {x,std::lerp(low,high,v),side*std::lerp(side_width(m,x,low)*.984,
        profile(m,x,&Station::rail)+.026,v)};
}
inline Point face_point(const Model& m,bool front,double t,double y,double offset=0) {
    const double sign=front?1.:-1.,corner=front?m.front_corner:m.rear_corner;
    const double x=sign*(m.dimensions.length*.5-corner*std::pow(std::abs(t),4));
    const double width=profile(m,sign*(m.dimensions.length*.5-corner),&Station::width);
    const double bulge=.014*std::sin(pi*std::clamp((y-.17)/.85,0.,1.))*(1-t*t);
    const double top=profile(m,sign*m.dimensions.length*.5,&Station::roof)+.035*t*t;
    if(y>top+.000001) {
        // Upper lamp chambers wrap onto the hood/tailgate shoulder. Project
        // against that same surface instead of leaving a fin above the fascia.
        const auto inside=roof_point(m,front?m.windshield_base:m.rear_glass_base,t);
        const Point outside{x,top,width*t};
        const auto shoulder=[&](double u) {
            auto p=liftback::mix(outside,inside,u);
            p[1]+=(m.dimensions.length<3.5?.010:.020)*std::sin(pi*u)*(1-t*t);
            return p;
        };
        double low=0,high=1;
        for(unsigned i=0;i<16;++i) {
            const double mid=(low+high)*.5;
            if(shoulder(mid)[1]<y)low=mid;else high=mid;
        }
        auto p=shoulder((low+high)*.5);
        p[0]+=sign*offset;p[1]+=offset*.65;return p;
    }
    return {x+sign*(offset+bulge),y,width*t};
}
inline void polygon(Builder b,std::span<const Point> p,Color color,Point outward) {
    if(p.size()<3)return;
    Point center{};for(const auto& q:p)for(unsigned k=0;k<3;++k)center[k]+=q[k]/static_cast<double>(p.size());
    const auto first=static_cast<std::uint32_t>(b.mesh.vertices.size());
    b.vertex(center,outward,color);
    for(const auto& q:p)b.vertex(q,outward,color);
    for(std::size_t j=0;j<p.size();++j) {
        const auto a=first+1+static_cast<std::uint32_t>(j),c=first+1+static_cast<std::uint32_t>((j+1)%p.size());
        if(liftback::dot(liftback::cross(liftback::sub(p[j],center),liftback::sub(p[(j+1)%p.size()],center)),outward)>=0)
            b.mesh.indices.insert(b.mesh.indices.end(),{first,a,c});
        else b.mesh.indices.insert(b.mesh.indices.end(),{first,c,a});
    }
}
inline void tube(Builder b,std::span<const Point> path,double radius,Color color,unsigned sides=8) {
    if(path.size()<2)return;
    const auto first=static_cast<std::uint32_t>(b.mesh.vertices.size());
    Point previous{};
    for(std::size_t i=0;i<path.size();++i) {
        const auto tangent=unit(liftback::sub(path[std::min(i+1,path.size()-1)],path[i?i-1:0]));
        auto u=i==0?unit(liftback::cross(tangent,std::abs(tangent[1])>.9?Point{1,0,0}:Point{0,1,0})):
            unit(liftback::sub(previous,liftback::mul(tangent,liftback::dot(previous,tangent))));
        previous=u;const auto v=liftback::cross(tangent,u);
        for(unsigned j=0;j<sides;++j) {
            const double a=2*pi*j/sides;
            const auto n=liftback::add(liftback::mul(u,std::cos(a)),liftback::mul(v,std::sin(a)));
            b.vertex(liftback::add(path[i],liftback::mul(n,radius)),n,color);
        }
    }
    for(std::size_t i=0;i+1<path.size();++i)for(unsigned j=0;j<sides;++j) {
        const auto a=first+static_cast<std::uint32_t>(i)*sides+j,c=first+static_cast<std::uint32_t>(i)*sides+(j+1)%sides;
        const auto triangle=[&](std::uint32_t v0,std::uint32_t v1,std::uint32_t v2) {
            const auto& p=b.mesh.vertices[v0];const auto& q=b.mesh.vertices[v1];const auto& r=b.mesh.vertices[v2];
            Point u{},v{},n{};
            for(unsigned k=0;k<3;++k) {
                u[k]=double(q.position[k])-p.position[k];v[k]=double(r.position[k])-p.position[k];
                for(const auto* vertex:{&p,&q,&r})n[k]+=double((vertex->road_profile>>(10*k))&1023U)/511.5-1.;
            }
            if(liftback::dot(liftback::cross(u,v),n)>=0)b.mesh.indices.insert(b.mesh.indices.end(),{v0,v1,v2});
            else b.mesh.indices.insert(b.mesh.indices.end(),{v0,v2,v1});
        };
        triangle(a,c,a+sides);triangle(c,c+sides,a+sides);
    }
}
} // namespace metroplex::graphics::product::passenger_fleet
