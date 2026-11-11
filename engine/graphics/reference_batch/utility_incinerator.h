#pragma once
namespace batch_incinerator_site {
inline void build(const batch_water_sites::Site& s) {
    s.box(0,0,119,89,.05,.1,s.m.asphalt);
    s.building(-14,-7,60,45,30); // Main hall and elevated waste pit/crane hall.
    s.building(-44,10,20,24,35);
    for(double a:{-50.,-44.,-38.}) s.box(a,22.08,4,.15,1.2,6,s.m.window);
    for(double a:{-52.,-36.}) s.box(a,10,.4,.4,35.5,3,s.m.steel);
    s.box(-44,10,16.4,.5,38.2,.5,s.m.steel);
    s.building(29,-15,20,24,18);
    const auto stack=make_material({.55F,.57F,.56F,1},.12F,.8F,0,0,s.preview,s.valid);
    s.cylinder(40,-28,2.2,.2,90,stack,20);
    s.building(35,28,9,7,4);
    s.box(15,32,27,8,.18,.12,s.concrete()); // Truck scale and approach.
    s.box(-30,23,22,6,.18,1.0,s.concrete());
    append_quad(s.mesh,s.x,s.z,s.r,{{{-41,s.g+1.18,26},{-19,s.g+1.18,26},
        {-19,s.g+.2,34},{-41,s.g+.2,34}}},s.concrete(),1,1); // Tipping ramp.
    for(int i=0;i<6;++i) s.box(-48+i*3.,37,.12,10,.2,.05,s.m.white);
    for(int i=0;i<5;++i) s.tree(-52+i*25.,-39,301U+i);
    s.fence(120,90,15);
}
}
