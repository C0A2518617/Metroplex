#pragma once
namespace batch_sewage_site {
inline void build(const batch_water_sites::Site& s) {
    s.box(0,0,219,159,.05,.1,s.m.soil_cap);
    s.box(0,65,215,8,.16,.12,s.m.asphalt); s.box(-5,0,8,130,.16,.12,s.m.asphalt);
    for(int i=0;i<6;++i) { double z=-65+i*10.; s.basin(-80,z,40,8); s.box(-80,z,1.5,8,1.1,.25,s.m.steel); }
    s.basin(-38,-5,60,12);
    for(double a:{20.,53.}) for(double b:{-54.,-21.}) {
        s.cylinder(a,b,14,.15,1,s.concrete(),24); s.cylinder(a,b,13.3,1.16,.04,s.water(),24);
        s.box(a,b,27,1,1.25,.25,s.m.steel); s.cylinder(a,b,1,1.2,1,s.m.steel);
    }
    for(double a:{-75.,-56.}) {
        s.cylinder(a,28,7.5,.2,22,s.concrete(),24);
        append_cylinder_frustum(s.mesh,s.x,s.z,s.r,a,28,7.5,3.5,s.g+22.2,3,24,s.concrete(),true,true);
    }
    s.building(-18,33,30,15,8); s.building(27,34,32,16,9);
    s.cylinder(70,32,9,.2,9,s.m.steel,24); s.cylinder(70,32,9,9.2,.35,s.concrete(),24);
    for(int i=0;i<7;++i) s.tree(-98+i*32.,73,201U+i);
    s.fence(220,160,0);
}
}
