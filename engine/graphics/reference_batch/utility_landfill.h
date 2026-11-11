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
    const auto first=s.mesh.vertices.size(); auto material=m;
    const float scale=(id>=1402U && id<=1405U) ? 1.F : (id==1413U || id==1416U || id==1417U || id==1418U || id==1420U) ? 2.F :
        (id==1407U || id==1408U || id==1386U || id==1414U) ? 4.F : 3.F;
    material.uv_scale=1.F/scale; s.box(x,z,w,d,y,h,material); texture_since(s,first,id);
}
inline void mound(const batch_water_sites::Site& s,double x,double z,double rx,double rz,double y,double h,const Material& mat) {
    constexpr double pi=3.141592653589793;
    for(int j=0;j<12;++j) for(int i=0;i<24;++i) {
        const auto point=[&](int a,int b)->Point { double t=2*pi*a/24., p=pi*.5*b/12.;
            double irregular=1.+.10*std::sin(3*t+x)+.07*std::cos(5*t+z);
            double ripple=1.+.05*std::sin(3*t+4*p)+.025*std::cos(7*t-5*p);
            double skirt=.08*std::sin(8*t+x)*std::cos(p)*std::cos(p);
            double terrace=.12*std::sin(12*p)*std::cos(p);
            return {x+rx*(std::cos(p)+skirt)*std::cos(t)*irregular,s.g+y+h*std::sin(p)*ripple+terrace,z+rz*(std::cos(p)+skirt)*std::sin(t)*irregular}; };
        append_quad(s.mesh,s.x,s.z,s.r,{point(i,j),point(i+1,j),point(i+1,j+1),point(i,j+1)},mat,static_cast<float>(rx*6.283185307179586/24./4.),static_cast<float>((rz+h)*1.5707963267948966/12./4.));
    }
}
// Thin, overlapping patches follow the local heap slope. Five faces give thickness
// without spending vertices on the hidden underside.
inline void bags(const batch_water_sites::Site& s,double x,double z,double rx,double rz,double y,double h,int count=500,int theme=0) {
    const Material colors[]={color(s,.847F,.839F,.800F),color(s,.435F,.576F,.706F),color(s,.416F,.627F,.451F),
        color(s,.839F,.753F,.439F),color(s,.663F,.675F,.659F),color(s,.639F,.525F,.384F)};
    for(int i=0;i<count;++i) {
        double a=i*2.399963229728653, r=std::sqrt((i+.5)/count)*.93;
        double p=std::acos(r), t=std::atan2(std::sin(a),std::cos(a));
        double irregular=1.+.10*std::sin(3*t+x)+.07*std::cos(5*t+z);
        double ripple=1.+.05*std::sin(3*t+4*p)+.025*std::cos(7*t-5*p);
        double skirt=.08*std::sin(8*t+x)*r*r;
        double px=x+rx*(r+skirt)*std::cos(t)*irregular, pz=z+rz*(r+skirt)*std::sin(t)*irregular;
        double py=y+h*std::sin(p)*ripple+.12*std::sin(12*p)*r+.06;
        double slopex=-h*r*std::cos(t)/(rx*std::max(.3,std::sin(p)));
        double slopez=-h*r*std::sin(t)/(rz*std::max(.3,std::sin(p)));
        double angle=(i%9-4)*.12, cs=std::cos(angle), sn=std::sin(angle);
        double thickness=.12+.02*(i%5);
        auto point=[&](double u,double v,double lift)->Point {
            double dx=u*cs-v*sn, dz=u*sn+v*cs;
            return {px+dx,s.g+py+slopex*dx+slopez*dz+lift,pz+dz};
        };
        Point a0=point(-.48,-.33,0), a1=point(.48,-.33,0), a2=point(.48,.33,0), a3=point(-.48,.33,0);
        Point b0=point(-.48,-.33,thickness), b1=point(.48,-.33,thickness), b2=point(.48,.33,thickness), b3=point(-.48,.33,thickness);
        int band=(static_cast<int>((px+x*.1)/3.)+static_cast<int>((pz+z*.1)/4.)+60+theme)%6;
        const auto& mat=colors[(i%4==0 ? (i+theme)%6 : band)];
        const auto base=static_cast<std::uint32_t>(s.mesh.vertices.size());
        for(const auto& v : {a0,a1,a2,a3,b0,b1,b2,b3})
            append_vertex(s.mesh,s.x,s.z,s.r,v,mat,0,0);
        for(auto index : {4U,7U,6U,4U,6U,5U, 0U,4U,5U,0U,5U,1U,
                          1U,5U,6U,1U,6U,2U, 2U,6U,7U,2U,7U,3U,
                          3U,7U,4U,3U,4U,0U}) s.mesh.indices.push_back(base+index);
    }
}
// Cylindrical tyres run across the vehicle rather than standing upright.
inline void wheel(const batch_water_sites::Site& s,double x,double z,double radius,double width) {
    constexpr double tau=6.283185307179586;
    for(int i=0;i<10;++i) {
        const double a=tau*i/10., b=tau*(i+1)/10., cy=s.g+.35+radius;
        const Point p0{x+radius*std::cos(a),cy+radius*std::sin(a),z-width*.5};
        const Point p1{x+radius*std::cos(b),cy+radius*std::sin(b),z-width*.5};
        const Point p2{p1[0],p1[1],z+width*.5}, p3{p0[0],p0[1],z+width*.5};
        append_quad(s.mesh,s.x,s.z,s.r,{p0,p1,p2,p3},s.m.steel,1,1);
        append_quad(s.mesh,s.x,s.z,s.r,{p1,p0,{x,cy,z-width*.5},{x,cy,z-width*.5}},s.m.steel,1,1);
        append_quad(s.mesh,s.x,s.z,s.r,{p3,p2,{x,cy,z+width*.5},{x,cy,z+width*.5}},s.m.steel,1,1);
    }
}
inline void build(const batch_water_sites::Site& s) {
    textured_box(s,0,0,199,159,.05,.1,s.m.yard,1386U);
    textured_box(s,0,38,194,70,.16,.06,s.m.yard,1386U);
    textured_box(s,-5,62,188,18,.23,.06,s.pavement(),1374U);
    textured_box(s,-25,-18,120,75,.16,.06,s.concrete(),1371U);
    textured_box(s,-20,-20,92,48,.23,.04,s.m.soil,1386U);
    const auto green=color(s,.22F,.38F,.27F), earth=color(s,.40F,.37F,.30F), waste=color(s,.96F,.96F,.94F);
    // Concrete bays contain irregular heaps, with covered earth at the rear.
    for(double x:{-62.,-20.,22.}) {
        textured_box(s,x,-14,1,65,.2,5,s.concrete(),1419U);
        s.box(x,-14,1.5,65,5.2,.25,s.m.white);
        s.box(x+1.,15,1.8,.12,3,1.2,s.m.window);
        // Seven-segment bay numbers on the working face.
        const int bay=static_cast<int>((x+62.)/42.)+1;
        const unsigned masks[]={0,0x50,0x4f,0x57};
        const unsigned mask=masks[bay];
        for(int n=0;n<3;++n) if(mask&(1U<<n))
            s.box(x+1.,15.12,.75,.08,3.2+n*.4,.1,s.m.white);
        for(int n=0;n<4;++n) if(mask&(1U<<(n+3)))
            s.box(x+1.+(n%2 ? .36 : -.36),15.12,.1,.08,3.25+(n/2)*.4,.35,s.m.white);
    }
    textured_box(s,-20,-46,85,1,.2,5,s.concrete(),1419U);
    s.box(-20,-46,85,1.5,5.2,.25,s.m.white);
    for(int i=0;i<8;++i) {
        double x=-51+i*11., z=-21+(i%3)*7., rx=11+(i%2)*2., rz=13+(i%3), h=4.2+(i%4);
        const auto first=s.mesh.vertices.size(); mound(s,x,z,rx,rz,.23,h,waste);
        const unsigned heap_ids[]={1391U,1392U,1395U,1397U,1400U,1391U,1392U,1395U}; texture_since(s,first,heap_ids[i]); bags(s,x,z,rx,rz,.23,h,500,i%5);
    }

    for(int i=0;i<4;++i) mound(s,45+i*10.,-39+(i%2)*5.,18,16,.2,4+i%2,earth);
    // Windbreak fabric is backed by the existing tall post and strand frame.
    textured_box(s,0,-75,192,.04,2.5,2.5,green,1418U);
    textured_box(s,96,0,.04,144,2.5,2.5,green,1418U);
    // Perimeter windbreak: green mesh strands between tall posts.
    for(double z:{-75.,75.}) {
        for(int i=0;i<97;++i) s.box(-96+i*2.,z,.06,.06,.2,5,green);
        for(double y:{1.,2.,3.,4.,5.}) s.box(0,z,192,.08,y,.08,green);
    }
    for(double x:{-96.,96.}) {
        for(int i=0;i<73;++i) s.box(x,-72+i*2.,.06,.06,.2,5,green);
        for(double y:{1.,2.,3.,4.,5.}) s.box(x,0,.08,144,y,.08,green);
    }
    textured_box(s,20,62,31,8,.24,.18,s.concrete(),1371U); s.building(43,62,10,8,4);
    for(double x:{6.,34.}) s.box(x,62,.2,8,.45,.08,s.m.warning);
    // Three stacked prefab office modules, each with windows and roof lip.
    for(int floor=0;floor<3;++floor) { double y=.3+floor*3.;
        textured_box(s,72,60,12,6,y,2.8,s.m.white,1423U);
        for(int i=0;i<3;++i) s.box(68+i*4.,56.95,2.5,.12,y+.8,1.2,s.m.window);
        s.box(72,60,12.3,6.3,y+2.8,.15,s.m.steel);
    }
    // Wash pit and sprinkler risers.
    textured_box(s,-61,60,14,7,.24,.15,s.dark_concrete(),1373U);
    for(int i=0;i<8;++i) s.box(-67+i*1.7,60,.2,7,.43,.1,s.m.steel);
    for(double x:{-80.,0.,80.}) { s.box(x,25,.2,.2,.3,6,s.m.pipe); s.box(x,25,2,.2,6.1,.2,s.m.pipe); }
    // Dump truck, tracked bulldozer and excavator, with cabs and working arms.
    s.box(-32,24,9,4,1,2.8,s.m.white); s.box(-26,24,3,4,1,2.6,s.m.white);
    s.box(39,10,8,5,.5,1.5,green); s.box(39,10,4,4,2,3,green);
    s.box(39,7.95,3,.12,3,1.4,s.m.window);
    s.box(44,10,4,.7,2,1,s.m.warning); s.box(47,10,1,1,1,2,s.m.warning);
    s.box(48,10,2,5,.5,.5,s.m.steel); s.box(48.8,10,.3,5,.5,1.4,s.m.steel);
    for(double dz:{-2.4,2.4}) s.box(48,10+dz,2,.2,.5,1.4,s.m.steel);
    s.box(61,25,7,5,.5,1.5,green); s.box(61,25,3,4,2,2.5,green);
    s.box(61,22.95,2.5,.12,2.8,1.2,s.m.window);
    for(double z:{22.,28.}) textured_box(s,61,z,8,1,.3,1,s.m.white,1417U);
    s.box(65,25,5,.7,4,1,green); s.box(69,25,1,.7,1.5,3,green);
    s.box(66,25,.8,6,.5,2,s.m.steel);
    // Wheel hubs and articulated joints make the working equipment legible at distance.
    for(double x:{-35.,-29.,-25.}) for(double z:{21.7,26.3}) wheel(s,x,z,.65,.55);
    for(double x:{36.,42.}) for(double z:{7.3,12.7}) wheel(s,x,z,.85,.6);
    for(double x:{64.,68.}) s.cylinder(x,25,.6,3.3,.8,s.m.steel,10);
    append_box(s.mesh,s.x,s.z,s.r,68,25,4,.7,s.g+2.4,.6,green,.18);
    append_quad(s.mesh,s.x,s.z,s.r,{{{47,s.g+1.45,7.5},{47,s.g+1.45,12.5},{49,s.g+.55,12.5},{49,s.g+.55,7.5}}},s.m.steel,1,1);
    // Yard edge, drainage and painted access markings.
    for(double z:{52.,57.}) s.box(0,z,190,.25,.3,.25,s.concrete());
    textured_box(s,0,56.6,190,.7,.3,.05,s.m.white,1413U);
    for(int i=0;i<16;++i) { s.box(-88+i*11.,62,5,.15,.31,.04,s.m.white); s.cylinder(-87+i*11.,56,.48,.31,.05,s.m.steel,8); }
    // Water tanker, pump and spray bar.
    s.cylinder(78,7,1.4,.7,5,s.m.white,12);
    s.box(82,7,2.4,2.4,.7,2.2,green);
    s.box(83.25,7,.08,2,1.7,.8,s.m.window);
    for(double dx:{-2.,1.,4.}) for(double dz:{-1.4,1.4}) s.box(78+dx,7+dz,1,.45,.3,1,s.m.steel);
    s.box(75,7,.2,4,.9,.2,s.m.pipe);
    // Forklift with mast, forks, cab and wheels.
    s.box(-5,29,4,2.5,.6,1.5,s.m.warning); s.box(-6,29,2,2,2,1.8,s.m.window);
    for(double z:{27.8,30.2}) { s.box(-2.5,z,.2,.2,.5,3.8,s.m.steel); s.box(-1.4,z,2.2,.2,.5,.2,s.m.steel); }
    for(double x:{-6.,-3.}) for(double z:{27.6,30.4}) s.box(x,z,.8,.5,.3,.8,s.m.steel);
    for(int i=0;i<6;++i) batch_facility_props::collection_truck(s,-80+i*11.,49);
    batch_facility_props::containers(s,52,-60,4,2);
    batch_facility_props::parking(s,48,70,10);
    batch_facility_props::lights(s,-85,35);
    batch_facility_props::lights(s,88,35);
    for(int i=0;i<6;++i) s.tree(-88+i*35.,73,401U+i);
    const batch_facility_props::Rect occupied[]={
        {-20,-22,92,65},{61,-39,55,35},{-32,24,14,7},{39,10,15,9},
        {62,25,19,9},{-5,29,9,6},{20,62,32,9},{43,62,12,10},
        {72,60,14,8},{-61,60,16,9},{0,48,195,12},{0,70,195,9},
        {0,38,12,70},{79,7,12,5},{62,-60,27,5},{62,70,32,6}};
    batch_facility_props::fill(s,occupied,16,-92,92,-69,70,270,0);
    s.fence(200,160,30);
}
}
