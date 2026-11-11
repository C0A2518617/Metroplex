#pragma once
namespace batch_landfill_site {
inline void build(const batch_water_sites::Site& s) {
    s.box(0,0,199,159,.05,.1,s.m.soil_cap);
    // Three terraced cells with sloping earthen sides and vegetated cover.
    for(int i=0;i<3;++i) {
        const double cx=-24,cz=-12,w=145-i*20.,d=105-i*17.,y=.2+i*4.;
        const double nw=w-20,nd=d-17;
        const auto p=[&](double a,double b,double h)->Point { return {cx+a,s.g+h,cz+b}; };
        append_quad(s.mesh,s.x,s.z,s.r,{p(-w/2,-d/2,y),p(w/2,-d/2,y),p(nw/2,-nd/2,y+4),p(-nw/2,-nd/2,y+4)},s.m.soil,1,1);
        append_quad(s.mesh,s.x,s.z,s.r,{p(w/2,-d/2,y),p(w/2,d/2,y),p(nw/2,nd/2,y+4),p(nw/2,-nd/2,y+4)},s.m.soil,1,1);
        append_quad(s.mesh,s.x,s.z,s.r,{p(w/2,d/2,y),p(-w/2,d/2,y),p(-nw/2,nd/2,y+4),p(nw/2,nd/2,y+4)},s.m.soil,1,1);
        append_quad(s.mesh,s.x,s.z,s.r,{p(-w/2,d/2,y),p(-w/2,-d/2,y),p(-nw/2,-nd/2,y+4),p(-nw/2,nd/2,y+4)},s.m.soil,1,1);
        s.box(cx,cz,nw,nd,y+3.95,.1,s.m.soil_cap);
    }
    for(double a:{-65.,-45.,-25.,-5.,15.}) for(double b:{-30.,-10.,10.}) s.cylinder(a,b,.18,12.1,3,s.m.pipe,8);
    s.basin(68,-43,50,32); s.building(70,9,18,12,5);
    for(double a:{65.,77.}) s.cylinder(a,28,4,.2,5,s.m.steel);
    s.box(0,65,195,12,.16,.12,s.pavement()); s.box(30,57,30,8,.3,.15,s.concrete());
    s.building(54,57,12,9,4.5);
    for(double a:{20.,40.}) s.box(a,72,.5,.5,.2,5,s.concrete());
    s.box(30,72,20,.5,5,.5,s.m.steel);
    for(int i=0;i<6;++i) s.tree(-85+i*33.,73,401U+i);
    s.fence(200,160,30);
}
}
