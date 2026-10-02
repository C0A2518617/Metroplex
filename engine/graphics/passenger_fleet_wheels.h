#pragma once
#include "engine/graphics/passenger_fleet_profiles.h"

namespace metroplex::graphics::product::passenger_fleet {
inline void wheel_ring(Builder b,double radius,double depth,double side,unsigned segments,Color color,
    double inner=0) {
    if(inner==0) {
        std::vector<Point> contour;contour.reserve(segments);
        for(unsigned i=0;i<segments;++i){const double a=2*pi*i/segments;
            contour.push_back({radius*std::cos(a),radius*std::sin(a),side*depth});}
        polygon(b,contour,color,{0,0,side});return;
    }
    const auto first=static_cast<std::uint32_t>(b.mesh.vertices.size());
    for(unsigned i=0;i<=segments;++i) {
        const double a=2*pi*i/segments;
        b.vertex({radius*std::cos(a),radius*std::sin(a),side*depth},{0,0,side},color);
        b.vertex({inner*std::cos(a),inner*std::sin(a),side*depth},{0,0,side},color);
    }
    for(unsigned i=0;i<segments;++i) {
        const auto a=first+i*2;
        if(side>0)b.mesh.indices.insert(b.mesh.indices.end(),{a,a+2,a+3,a,a+3,a+1});
        else b.mesh.indices.insert(b.mesh.indices.end(),{a,a+3,a+2,a,a+1,a+3});
    }
}
inline void wheels(Builder body,const Model& m,std::uint8_t style,Color paint,double travel,
    double steering,unsigned lod) {
    const unsigned segments=lod==0?32U:lod==1?20U:10U;
    const float alpha=paint[3];
    const Color rubber{.027F,.029F,.030F,alpha},alloy{.42F,.445F,.45F,alpha},
        graphite{.105F,.119F,.123F,alpha},rotor{.23F,.238F,.244F,alpha};
    const double width=style==0?.155:.185;
    const double c=std::cos(body.heading),s=std::sin(body.heading);
    for(double axle:{m.rear_axle,m.front_axle})for(double side:{-1.,1.}) {
        auto tire=body;
        tire.x+=axle*c-side*m.track*s;tire.z+=axle*s+side*m.track*c;
        tire.y+=m.radius;tire.heading+=axle==m.front_axle?steering:0;
        tire.flags=vehicle_material_with(body.flags,vehicle_material_rubber);
        auto rim=tire;rim.flags=vehicle_material_with(body.flags,vehicle_material_metal);
        auto cap=tire;cap.flags=vehicle_material_with(body.flags,vehicle_material_plastic);
        const unsigned rings=lod==0?7U:lod==1?5U:3U;
        const auto first=static_cast<std::uint32_t>(body.mesh.vertices.size());
        for(unsigned j=0;j<rings;++j)for(unsigned i=0;i<segments;++i) {
            const double t=double(j)/(rings-1),angle=2*pi*i/segments;
            const double r=m.radius*(.79+.21*std::pow(std::sin(pi*t),.37));
            const double lateral=width*.5*std::sin((t-.5)*pi);
            const double ny=std::sin(pi*t),nz=-std::cos(pi*t);
            tire.vertex({r*std::cos(angle),r*std::sin(angle),lateral},
                {std::cos(angle)*ny,std::sin(angle)*ny,nz},rubber);
        }
        for(unsigned j=0;j+1<rings;++j)for(unsigned i=0;i<segments;++i) {
            const auto a=first+j*segments+i,b=first+j*segments+(i+1)%segments;
            body.mesh.indices.insert(body.mesh.indices.end(),{a,b,a+segments,b,b+segments,a+segments});
        }
        const double face=width*.5+.003;
        wheel_ring(rim,m.radius*.785,face,side,segments,alloy,m.radius*.717);
        wheel_ring(cap,m.radius*.718,face-.015,side,segments,graphite,m.radius*.660);
        wheel_ring(rim,m.radius*.64,face-.027,side,segments,rotor,m.radius*.15);
        const unsigned spokes=style==2?5U:style==0?10U:10U;
        const double phase=-std::fmod(travel/m.radius,2*pi);
        for(unsigned i=0;i<spokes;++i) {
            const double a=phase+2*pi*i/spokes;
            const auto polar=[&](double r,double t,double inset=0.) {return Point{
                m.radius*r*std::cos(t),m.radius*r*std::sin(t),side*(face+inset)};};
            const double sweep=style==2?.26:.055,spread=style==2?.24:.11;
            const std::array<Point,4> blade{{polar(.16,a-.21,-.002),polar(.737,a-spread+sweep),
                polar(.737,a+spread+sweep),polar(.16,a+.21,-.002)}};
            polygon(rim,blade,alloy,{0,0,side});
            if(lod==0&&style==3) {
                const std::array<Point,4> facet{{polar(.24,a+.006,.001),polar(.715,a+sweep+.015,.001),
                    polar(.715,a+sweep+.049,.001),polar(.24,a+.038,.001)}};
                polygon(cap,facet,graphite,{0,0,side});
            }
        }
        wheel_ring(cap,m.radius*.16,face+.006,side,lod<2?12U:6U,graphite);
        if(lod==0)for(unsigned i=0;i<5;++i) {
            const double a=phase+2*pi*i/5;
            const auto center=Point{m.radius*.22*std::cos(a),m.radius*.22*std::sin(a),side*(face+.006)};
            std::array<Point,6> bolt{};
            for(unsigned k=0;k<6;++k)bolt[k]={center[0]+.007*std::cos(k*pi/3),
                center[1]+.007*std::sin(k*pi/3),center[2]};
            polygon(rim,bolt,alloy,{0,0,side});
        }
    }
}
} // namespace metroplex::graphics::product::passenger_fleet
