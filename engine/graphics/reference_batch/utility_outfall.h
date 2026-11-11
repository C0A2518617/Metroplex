#pragma once
namespace batch_outfall_site {
inline void build(const batch_water_sites::Site& s) {
    using namespace batch_pump_sites;
    const auto concrete=material(s,1371), wet=material(s,1412), steel=material(s,1390);
    shoreline(s,-5.6,-.4);
    building(s,-4,-4.5,10,8,6.3);
    building(s,9,-6.5,3.5,3,2.6,true); // water quality monitor hut
    cabinet(s,8,-2.5);
    pipe(s,{8,.6,-4.9},{8,.6,10.5},.10,steel); // sample line to river
    pipe(s,{8,.6,10.5},{8,-.8,10.5},.10,steel);
    // Open barrel: 32-segment semicircular arch with inner soffit and real end ring.
    constexpr double cx=-3., spring=-.1, inner=2.1, outer=2.6, back=5.3, front=9.2;
    for(int i=0;i<32;++i) {
        const double a=3.141592653589793*i/32., b=3.141592653589793*(i+1)/32.;
        const auto p=[&](double radius,double angle,double z) -> Point {
            return {cx+radius*std::cos(angle),spring+radius*std::sin(angle),z};
        };
        quad(s,{p(outer,a,back),p(outer,a,front),p(outer,b,front),p(outer,b,back)},concrete,front-back,.26);
        quad(s,{p(inner,b,back),p(inner,b,front),p(inner,a,front),p(inner,a,back)},wet,front-back,.21);
        quad(s,{p(inner,a,front),p(inner,b,front),p(outer,b,front),p(outer,a,front)},concrete,.21,.5);
        quad(s,{p(outer,a,back),p(outer,b,back),p(inner,b,back),p(inner,a,back)},concrete,.21,.5);
    }
    for(double x:{cx-2.35,cx+2.35}) s.box(x,(back+front)/2,.5,front-back,-1.15,1.05,wet);
    s.box(cx,7.25,5.2,3.9,-1.2,.15,wet);
    // Top-hinged arched steel flap, slightly raised toward the water.
    const auto gate=material(s,1390,{.32F,.38F,.36F,1});
    for(int i=0;i<24;++i) {
        const double x0=-2.+i/6.,x1=x0+1./6.;
        const double top0=spring+std::sqrt(std::max(0.,4.-x0*x0));
        const double top1=spring+std::sqrt(std::max(0.,4.-x1*x1));
        quad(s,{{{cx+x0,-.4,7.9},{cx+x0,top0,7.5},{cx+x1,top1,7.5},{cx+x1,-.4,7.9}}},gate,2.3,x1-x0);
    }
    pipe(s,{cx-1.,1.8,7.5},{cx+1.,1.8,7.5},.10,steel);
    for(double dx:{-1.4,0.,1.4}) pipe(s,{cx+dx,-.35,7.92},{cx+dx,1.1,7.65},.045,steel,8);
    // Channel remains open all the way to +Z; longitudinal foam ribbons follow it.
    water(s,cx,8.85,4.15,7.05,-.80,4);
    for(double x:{-5.45,-.55}) {
        s.box(x,10.6,.30,2.8,-1.10,.8,wet);
        rail(s,x,9.2,x,12.,-.3);
    }
    for(int i=0;i<7;++i) {
        const double x=cx-1.5+i*.48,z=9.7+(i%3)*.38;
        quad(s,{{{x,-.785,z},{x+.035,-.785,z},{x+.16,-.785,z+1.65},{x+.11,-.785,z+1.65}}},material(s,0,{.48F,.57F,.51F,1}),.04,1.65);
    }
    s.box(cx,5.8,5.6,1.1,2.55,.16,material(s,1417));
    rail(s,-5.8,5.25,-.2,5.25,2.71); rail(s,-5.8,6.35,-.2,6.35,2.71);
    // Service stairs from the dry yard to the gate inspection platform.
    for(int i=0;i<10;++i) s.box(-6.2,2.3+i*.35,1.,.36,.15,i*.25+.25,material(s,1372));
    for(double x:{-6.75,-5.65}) {
        pipe(s,{x,1.4,2.15},{x,3.7,5.8},.035,steel,8);
        for(int i=0;i<5;++i) {
            const double t=i/4.;
            pipe(s,{x,.35+2.3*t,2.15+3.65*t},{x,1.4+2.3*t,2.15+3.65*t},.035,steel,8);
        }
    }
    light(s,12,3.8); light(s,-11,3.8);
}
}
