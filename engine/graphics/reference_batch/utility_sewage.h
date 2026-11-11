#pragma once
namespace batch_sewage_site {
inline void build(const batch_water_sites::Site& s) {
    s.box(0,0,219,159,.05,.1,s.m.soil_cap);
    s.box(0,65,215,8,.16,.12,s.pavement()); s.box(-5,0,8,130,.16,.12,s.pavement());
    s.box(-80,-40,46,62,.16,.10,s.concrete());
    s.box(36,-38,68,68,.16,.10,s.concrete());
    for(int i=0;i<6;++i) { double z=-65+i*10.; s.basin(-80,z,40,8,2); s.travelling_bridge(-80,z,40,8); }
    s.basin(-38,-5,60,12,4);
    for(double a:{20.,53.}) for(double b:{-54.,-21.}) {
        s.cylinder(a,b,14,.15,1.2,s.concrete(),24); s.round_water(a,b,13.5,1.36,3);
        // Raised outer ring remains visible above the recessed water.
        for(int i=0;i<24;++i) {
            double t=6.283185307179586*i/24.;
            append_box(s.mesh,s.x,s.z,s.r,a+13.75*std::cos(t),b+13.75*std::sin(t),.5,3.65,s.g+1.35,.35,s.concrete(),t);
        }
        // Central overflow weir, above the unchanged water level.
        for(int i=0;i<16;++i) {
            const double t=6.283185307179586*i/16.;
            append_box(s.mesh,s.x,s.z,s.r,a+3.1*std::cos(t),b+3.1*std::sin(t),
                .16,1.23,s.g+1.39,.16,s.concrete(),t);
        }
        s.box(a,b,27,1.5,1.55,.25,s.concrete());
        s.box(a+6,b+4,12,.3,1.43,.18,s.m.steel);
        s.cylinder(a,b,1,1.55,1,s.m.steel);
    }
    for(double a:{-75.,-56.}) {
        s.cylinder(a,28,7.5,.2,22,s.concrete(),24);
        append_cylinder_frustum(s.mesh,s.x,s.z,s.r,a,28,7.5,3.5,s.g+22.2,3,24,s.concrete(),true,true);
    }
    s.box(-65,28,19,1,5,1,s.m.pipe);
    for(double a:{-75.,-56.}) {
        s.box(a+7.5,28,1,1,.2,6,s.m.pipe);
        s.box(a,28,1,1,25.2,3,s.m.pipe);
    }
    s.building(-18,33,30,15,8); s.building(27,34,32,16,9);
    s.cylinder(70,32,9,.2,9,s.m.steel,24); s.cylinder(70,32,9,9.2,.35,s.concrete(),24);
    for(int i=0;i<7;++i) s.tree(-98+i*32.,73,201U+i);
    s.fence(220,160,0);
}
}
