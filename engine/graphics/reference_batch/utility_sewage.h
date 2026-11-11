#pragma once
#include "engine/graphics/reference_batch/facility_props.h"
namespace batch_sewage_site {
inline void surface(const batch_water_sites::Site& s,double x,double z,double w,double d,double y,double h,const Material& m,unsigned id) {
    auto first=s.mesh.vertices.size(); auto material=m;
    material.uv_scale=1.F/((id==1408 || id==1414) ? 4.F : (id==1413 || id==1416) ? 2.F : 3.F);
    s.box(x,z,w,d,y,h,material);
    for(auto i=first;i<s.mesh.vertices.size();++i) s.mesh.vertices[i].authored_texture_id=id;
}
// Lathed profile gives the digester its tapered lower end and rounded crown.
inline void egg(const batch_water_sites::Site& s,double x,double z) {
    constexpr double pi=3.141592653589793;
    const double rad[]={1.6,3.4,5.3,6.7,7.4,7.5,7.2,6.5,5.5,4.1,2.5,1.0,0.1};
    for(int j=0;j<12;++j) for(int i=0;i<32;++i) {
        auto point=[&](int k,int n)->Point { double a=2*pi*k/32.; return {x+rad[n]*std::cos(a),s.g+.4+2.*n,z+rad[n]*std::sin(a)}; };
        append_quad(s.mesh,s.x,s.z,s.r,{point(i,j),point(i+1,j),point(i+1,j+1),point(i,j+1)},s.m.white,1,1);
    }
    s.cylinder(x,z,1.5,24.4,1,s.m.steel,16);
    for(int i=0;i<16;++i) { double a=2*pi*i/16.;
        for(int j=1;j<11;++j) { double rr=(rad[j]+rad[j+1])*.5+.05;
            append_box(s.mesh,s.x,s.z,s.r,x+rr*std::cos(a),z+rr*std::sin(a),.09,.09,s.g+.4+j*2.,2.,s.m.steel); }
    }
    s.box(x,z,18,1,4,.35,s.m.pipe); s.box(x+8,z,1,1,.2,4,s.m.pipe);
    s.box(x,z+8,16,2,5,.25,s.deck());
    for(double dx:{-7.,7.}) s.box(x+dx,z+8,.12,2,5.2,1,s.m.steel);
    // Spiral service stair follows the tank profile, with a continuous outer rail.
    for(int i=0;i<36;++i) {
        const double a=6.283185307179586*i/18., radius=8.5, yy=.3+i*.64;
        append_box(s.mesh,s.x,s.z,s.r,x+radius*std::cos(a),z+radius*std::sin(a),
            1.8,2.3,s.g+yy,.13,s.m.steel,a);
        if(i%2==0) s.box(x+9.4*std::cos(a),z+9.4*std::sin(a),.1,.1,yy,1.1,s.m.steel);
        append_box(s.mesh,s.x,s.z,s.r,x+9.4*std::cos(a),z+9.4*std::sin(a),
            .1,3.3,s.g+yy+1.1,.1,s.m.steel,a);
    }
}
inline void build(const batch_water_sites::Site& s) {
    s.box(0,0,219,159,.05,.1,batch_facility_props::tint(s,.35F,.40F,.31F));
    surface(s,0,0,205,145,.16,.1,s.pavement(),1375);
    surface(s,-70,-36,70,70,.27,.08,s.concrete(),1372);
    surface(s,36,-38,68,68,.27,.08,s.concrete(),1372);
    surface(s,-70,30,63,45,.27,.08,s.concrete(),1372);
    for(int i=0;i<6;++i) { double z=-65+i*10.; s.basin(-80,z,40,8,2); s.travelling_bridge(-80,z,40,8);
        for(double x:{-94.,-86.,-78.,-70.,-62.}) { s.box(x,z,.3,7,1.4,.3,s.m.pipe); s.box(x,z-3,.3,.3,.8,.7,s.m.pipe); }
    }
    s.basin(-38,-5,60,12,4); s.travelling_bridge(-38,-5,60,12);
    for(double a:{20.,53.}) for(double b:{-54.,-21.}) {
        { auto wall=s.concrete(); wall.texture_id=1412; wall.uv_scale=1.F/3.F; s.cylinder(a,b,14,.25,1.2,wall,32); } s.round_water(a,b,13.5,1.46,3);
        for(int i=0;i<32;++i) { double t=6.283185307179586*i/32.;
            append_box(s.mesh,s.x,s.z,s.r,a+13.75*std::cos(t),b+13.75*std::sin(t),.5,2.75,s.g+1.35,.35,s.dark_concrete(),t);
            { auto moss=s.m.white; moss.uv_scale=.5F; const auto first=s.mesh.vertices.size();
              append_box(s.mesh,s.x,s.z,s.r,a+11.7*std::cos(t),b+11.7*std::sin(t),.32,2.35,s.g+1.5,.06,moss,t);
              for(auto k=first;k<s.mesh.vertices.size();++k) s.mesh.vertices[k].authored_texture_id=1413U; }
        }
        s.box(a,b,27,1.5,1.65,.25,s.deck()); s.box(a+6,b+4,12,.3,1.53,.18,s.m.steel);
        s.cylinder(a,b,1,1.65,1,s.m.steel);
        for(double dx:{-10.,-5.,0.,5.,10.}) s.box(a+dx,b+.65,.12,.12,1.9,1,s.m.steel);
        s.box(a,b+.65,26,.12,2.85,.12,s.m.steel);
    }
    egg(s,-78,30); egg(s,-57,30);
    // Four storey administration block with two-tone facade, bands, mullions and canopy.
    surface(s,-13,37,40,15,.3,13,s.m.white,1380);
    surface(s,-13,37,40.2,15.2,.3,3,s.concrete(),1383);
    surface(s,-13,37,40.5,15.5,13.3,.35,s.concrete(),1377);
    for(int f=0;f<4;++f) { double y=1.4+f*3.;
        for(double side:{-1.,1.}) { s.box(-13,37+side*7.56,36,.12,y,1.5,s.m.window);
            for(int i=0;i<10;++i) s.box(-30+i*3.8,37+side*7.65,.12,.12,y,1.5,s.m.white); }
    }
    for(double side:{-1.,1.}) for(int f=0;f<4;++f) for(double dz:{-4.,0.,4.})
        s.box(-13+side*20.1,37+dz,.12,1.5,1.4+f*3.,1.8,s.m.window);
    s.box(-13,28.5,9,2.5,3.5,.3,s.m.steel); s.box(-24,37,5,4,13.7,1.8,s.m.steel);
    s.box(-4,37,6,3,13.7,1.5,s.m.steel);
    surface(s,30,38,27,14,.3,7,s.concrete(),1383);
    for(int i=0;i<5;++i) { s.box(20+i*5.,30.9,3,.14,2,3,s.m.steel); for(int k=0;k<5;++k) s.box(20+i*5.,30.8,3,.12,2.2+k*.5,.12,s.m.white); }
    for(int i=0;i<4;++i) { surface(s,18+i*9.,54,7,5,.3,3.5,s.m.white,1383); s.box(18+i*9.,51.45,5,.1,1,2,s.m.steel); }
    // Cylindrical tank with domed roof, ladder and top rail.
    s.cylinder(70,32,7,.3,10,s.m.white,32);
    for(int j=0;j<5;++j) { double r=7*std::sqrt(1.-(j+1.)*(j+1.)/36.); append_cylinder_frustum(s.mesh,s.x,s.z,s.r,70,32,j?7*std::sqrt(1.-j*j/36.):7,r,s.g+10.3+j*.7,.7,32,s.m.white,true,true); }
    for(double dx:{-.5,.5}) s.box(77,32+dx,.1,.1,1,12,s.m.steel);
    for(int i=0;i<12;++i) s.box(77,32,.12,1,1+i,.1,s.m.steel);
    for(int i=0;i<5;++i) { double y=3+i*2.;
        s.box(77.55,32,.1,1.5,y,.1,s.m.steel);
        for(double dz:{-.75,.75}) s.box(77.25,32+dz,.7,.1,y,.1,s.m.steel);
    }
    for(int i=0;i<3;++i) s.cylinder(85,15+i*8.,2,.3,5,s.m.white,16);
    // Spherical gas holder on a short support frame.
    for(int j=0;j<12;++j) { double lo=-1.+j/6., hi=-1.+(j+1)/6.;
        append_cylinder_frustum(s.mesh,s.x,s.z,s.r,87,-8,std::max(.03,5*std::sqrt(1-lo*lo)),5*std::sqrt(1-hi*hi),s.g+4+j*10./12.,10./12.,24,s.m.white,true,true);
    }
    for(double dx:{-3.,3.}) for(double dz:{-3.,3.}) s.box(87+dx,-8+dz,.4,.4,.3,5,s.m.steel);
    for(double z:{8.,10.}) { surface(s,48,z,60,1.7,4,1.6,s.m.pipe,1416); for(double x:{20.,40.,60.,75.}) { s.box(x,z,.4,.4,.3,4,s.m.steel); s.box(x,z,1.4,.3,4.8,.25,s.m.warning); } }
    for(int i=0;i<12;++i) { double a=6.283185307179586*i/12.;
        s.box(70+6.3*std::cos(a),32+6.3*std::sin(a),.14,.14,11.3,1.1,s.m.steel);
        append_box(s.mesh,s.x,s.z,s.r,70+6.3*std::cos(a),32+6.3*std::sin(a),.12,3.3,s.g+12.3,.12,s.m.steel,a);
    }
    // Roadside drainage, access covers and painted parking area.
    surface(s,0,59,180,1,.27,.08,s.m.white,1413);
    for(double z:{58.3,60.}) s.box(0,z,180,.25,.3,.25,s.concrete());
    for(int i=0;i<30;++i) s.box(-87+i*6.,59,1.2,.8,.36,.06,s.m.steel);
    surface(s,0,66,80,6,.27,.08,s.m.white,1414);
    for(int i=0;i<9;++i) { double x=-80+i*20.;
        s.cylinder(x,61,.55,.3,.08,s.m.steel,12);
        surface(s,x+5,61,1.1,1.1,.3,.08,s.m.white,1417);
    }
    batch_facility_props::parking(s,-15,66,10);
    // Vacuum tanker parked beside the service road.
    s.box(83,55,6,2.5,.7,2.3,s.m.white);
    s.box(83,55,5.5,2.1,3.,.4,s.m.steel);
    s.box(88,55,2.5,2.5,.6,2.3,s.m.white);
    for(double x:{81.,84.,88.}) for(double z:{53.6,56.4}) s.box(x,z,1,.45,.3,1,s.m.steel);
    // Gantry crane and yard lights.
    for(double x:{-49.,-27.}) { s.box(x,12,.5,.5,.3,8,s.m.steel); s.box(x,21,.5,.5,.3,8,s.m.steel); s.box(x,16.5,.5,9,8, .5,s.m.steel); }
    s.box(-38,16.5,22,.6,8,.6,s.m.warning);
    for(double x:{-99.,0.,96.}) for(double z:{-70.,65.}) { batch_facility_props::lights(s,x,z); }
    for(int i=0;i<7;++i) s.tree(-98+i*32.,75,201U+i);
    const batch_facility_props::Rect occupied[]={
        {-80,-40,44,62},{-38,-5,64,16},{20,-54,30,30},{53,-54,30,30},
        {20,-21,30,30},{53,-21,30,30},{-78,30,20,20},{-57,30,20,20},
        {-13,37,43,18},{30,38,30,17},{31,54,36,8},{70,32,17,17},
        {85,23,7,24},{87,-8,13,13},{48,9,62,5},{-38,16,25,13},
        {0,65,220,12},{0,0,9,145}};
    batch_facility_props::fill(s,occupied,18,-102,102,-70,70,270,1);
    s.fence(220,160,0);
}
}
