#pragma once
namespace batch_landfill_site {
inline Material color(const batch_water_sites::Site& s, float r,float g,float b) {
    return make_material({r,g,b,1},.03F,.92F,0,0,s.preview,s.valid);
}
// New facility textures use the full authored texture field, not the legacy 7-bit flags.
inline void texture_since(const batch_water_sites::Site& s, std::size_t first, std::uint32_t id) {
    for (auto i=first; i<s.mesh.vertices.size(); ++i) s.mesh.vertices[i].authored_texture_id=id;
}
inline void textured_box(const batch_water_sites::Site& s,double x,double z,double w,double d,double y,double h,const Material& m,std::uint32_t id) {
    const auto first=s.mesh.vertices.size(); s.box(x,z,w,d,y,h,m); texture_since(s,first,id);
}
inline void mound(const batch_water_sites::Site& s,double x,double z,double rx,double rz,double y,double h,const Material& mat) {
    constexpr double pi=3.141592653589793;
    for(int j=0;j<4;++j) for(int i=0;i<12;++i) {
        const auto point=[&](int a,int b)->Point { double t=2*pi*a/12., p=pi*.5*b/4.;
            double irregular=1.+.10*std::sin(3*t+x)+.07*std::cos(5*t+z);
            return {x+rx*std::cos(p)*std::cos(t)*irregular,s.g+y+h*std::sin(p)*(1.+.07*std::sin(3*t)),z+rz*std::cos(p)*std::sin(t)*irregular}; };
        append_quad(s.mesh,s.x,s.z,s.r,{point(i,j),point(i+1,j),point(i+1,j+1),point(i,j+1)},mat,1,1);
    }
}
// Deterministic small boxes are appended into the shared mesh; each heap surface is sampled directly.
inline void bags(const batch_water_sites::Site& s,double x,double z,double rx,double rz,double y,double h,int count=120) {
    const Material colors[]={color(s,.72F,.72F,.68F),color(s,.25F,.38F,.53F),color(s,.28F,.43F,.30F),
        color(s,.65F,.59F,.30F),color(s,.54F,.59F,.57F),color(s,.17F,.18F,.17F)};
    for(int i=0;i<count;++i) {
        double a=(i*137.507764)*3.141592653589793/180., r=std::sqrt((i+.5)/count)*.9;
        double t=std::atan2(std::sin(a),std::cos(a));
        double irregular=1.+.10*std::sin(3*t+x)+.07*std::cos(5*t+z);
        double px=x+rx*r*std::cos(a)*irregular, pz=z+rz*r*std::sin(a)*irregular;
        double py=y+h*std::sqrt(1-r*r)*(1.+.07*std::sin(3*t));
        double size=.35+(i%5)*.09;
        s.box(px,pz,size,size*.75,py-.12,size*.65,colors[i%6]);
    }
}
inline void build(const batch_water_sites::Site& s) {
    textured_box(s,0,0,199,159,.05,.1,s.m.soil_cap,1387U);
    textured_box(s,0,38,194,70,.16,.06,s.m.yard,1386U);
    textured_box(s,-5,62,188,18,.23,.06,s.pavement(),1374U);
    textured_box(s,-25,-18,120,75,.16,.06,s.m.soil,1387U);
    const auto green=color(s,.22F,.38F,.27F), earth=color(s,.40F,.37F,.30F), waste=color(s,.435F,.416F,.373F);
    // Concrete bays contain irregular heaps, with covered earth at the rear.
    for(double x:{-62.,-20.,22.}) { s.box(x,-14,1,65,.2,5,s.concrete()); }
    s.box(-20,-46,85,1,.2,5,s.concrete());
    for(int i=0;i<7;++i) {
        double x=-51+i*11., z=-21+(i%3)*7., rx=11+(i%2)*2., rz=13+(i%3), h=4.2+(i%4);
        mound(s,x,z,rx,rz,.23,h,waste); bags(s,x,z,rx,rz,.23,h,100);
    }
    for(int i=0;i<5;++i) mound(s,-53+i*13.,-5+(i%2)*5.,8,6,.22,2.2,waste);
    mound(s,52,-40,35,25,.2,7,earth); mound(s,70,-45,20,17,.2,5,s.m.soil_cap);
    // Twelve six-metre net cages, with posts and open mesh lines.
    for(int i=0;i<12;++i) { double x=-80+i*7.;
        s.box(x,35,6,2.5,.25,.12,green);
        for(double dx:{-2.95,2.95}) for(double dz:{-1.2,1.2}) s.box(x+dx,35+dz,.12,.12,.3,2.5,s.m.steel);
        for(double dz:{-1.2,1.2}) {
            for(int k=-2;k<=2;++k) s.box(x+k,35+dz,.05,.05,.3,2.5,green);
            for(double y:{1.,1.8,2.8}) s.box(x,35+dz,6,.06,y,.06,green);
        }
        s.box(x,35,6,2.5,2.8,.08,green);
    }
    s.box(20,62,31,8,.18,.18,s.concrete()); s.building(43,62,10,8,4);
    // Dump truck, tracked bulldozer and excavator, with cabs and working arms.
    s.box(-32,24,9,4,1,2.8,s.m.body); s.box(-26,24,3,4,1,2.6,s.m.white);
    for(double x:{-35.,-29.,-25.}) for(double z:{21.8,26.2}) s.box(x,z,1.4,.7,.4,1.2,s.m.steel);
    s.box(39,10,8,5,.5,1.5,s.m.warning); s.box(39,10,4,4,2,3,s.m.warning);
    s.box(44,10,4,.7,4,1,s.m.warning); s.box(47,10,1,1,1,3,s.m.warning);
    s.box(61,25,7,5,.5,1.5,s.m.warning); s.box(61,25,3,4,2,2.5,s.m.warning);
    s.box(66,25,.8,6,.5,2,s.m.steel);
    for(int i=0;i<6;++i) s.tree(-88+i*35.,73,401U+i);
    s.fence(200,160,30);
}
}
