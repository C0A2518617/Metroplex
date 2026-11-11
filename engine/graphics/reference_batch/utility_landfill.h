#pragma once
namespace batch_landfill_site {
inline Material color(const batch_water_sites::Site& s, float r,float g,float b) {
    return make_material({r,g,b,1},.03F,.92F,0,0,s.preview,s.valid);
}
// Faceted ellipsoids supply real sloping volume rather than flat waste decals.
inline void mound(const batch_water_sites::Site& s,double x,double z,double rx,double rz,double y,double h,const Material& mat) {
    constexpr double pi=3.141592653589793;
    for(int j=0;j<4;++j) for(int i=0;i<12;++i) {
        const auto point=[&](int a,int b)->Point { double t=2*pi*a/12., p=pi*.5*b/4.;
            return {x+rx*std::cos(p)*std::cos(t),s.g+y+h*std::sin(p),z+rz*std::cos(p)*std::sin(t)}; };
        append_quad(s.mesh,s.x,s.z,s.r,{point(i,j),point(i+1,j),point(i+1,j+1),point(i,j+1)},mat,1,1);
    }
}
inline void bags(const batch_water_sites::Site& s,double x,double z,double scale) {
    const Material colors[]={color(s,.65F,.66F,.63F),color(s,.31F,.42F,.48F),color(s,.35F,.44F,.34F),color(s,.62F,.58F,.40F)};
    for(int i=0;i<32;++i) { double a=(i*37%101)/100. * 6.2831853, r=(i*53%89)/89.;
        mound(s,x+std::cos(a)*scale*r,z+std::sin(a)*scale*.6*r,.45,.38,.3+5.2*std::sqrt(1-r*r),.8,colors[i%4]); }
}
inline void build(const batch_water_sites::Site& s) {
    s.box(0,0,199,159,.05,.1,s.pavement());
    const auto green=color(s,.22F,.38F,.27F), earth=color(s,.40F,.37F,.30F), waste=color(s,.47F,.47F,.42F);
    // Concrete bays contain irregular heaps, with covered earth at the rear.
    for(double x:{-62.,-20.,22.}) { s.box(x,-14,1,65,.2,5,s.concrete()); }
    s.box(-20,-46,85,1,.2,5,s.concrete());
    for(int i=0;i<5;++i) mound(s,-49+i*14.,-19+(i%2)*9.,13,16,.2,4.5+i%3,waste);
    bags(s,-35,-16,25); bags(s,0,-18,15);
    mound(s,52,-40,35,25,.2,7,earth); mound(s,70,-45,20,17,.2,5,s.m.soil_cap);
    // Collection cages: green net panels and posts enclosing individual boxes.
    for(int i=0;i<6;++i) { double x=-78+i*14.; s.box(x,34,11,9,.2,2.6,green);
        s.box(x,34,10,8,2.8,.12,s.m.steel); s.box(x,38.6,11,.2,.2,3,s.m.steel);
        for(int k=-4;k<=4;++k) s.box(x+k,38.72,.08,.06,.3,2.4,s.m.steel);
        for(double y:{.8,1.5,2.2}) s.box(x,38.73,10,.06,y,.07,s.m.steel);
        for(double dx:{-5.4,5.4}) s.box(x+dx,34,.2,9,.2,3,s.m.steel);
    }
    s.box(20,62,31,8,.18,.18,s.concrete()); s.building(43,62,10,8,4);
    // Dump truck, tracked bulldozer and excavator, with cabs and working arms.
    s.box(-32,59,9,4,1,2.8,s.m.body); s.box(-26,59,3,4,1,2.6,s.m.white);
    for(double x:{-35.,-29.,-25.}) for(double z:{56.8,61.2}) s.box(x,z,1.4,.7,.4,1.2,s.m.steel);
    s.box(39,10,8,5,.5,1.5,s.m.warning); s.box(39,10,4,4,2,3,s.m.warning);
    s.box(44,10,4,.7,4,1,s.m.warning); s.box(47,10,1,1,1,3,s.m.warning);
    s.box(61,25,7,5,.5,1.5,s.m.warning); s.box(61,25,3,4,2,2.5,s.m.warning);
    s.box(66,25,.8,6,.5,2,s.m.steel);
    for(int i=0;i<6;++i) s.tree(-88+i*35.,73,401U+i);
    s.fence(200,160,30);
}
}
