#pragma once
namespace batch_utility_telecom {
using batch_water_sites::Site;

inline void server_farm(const Site& s) {
    using namespace batch_pump_sites;
    const auto panel = material(s,1382,{.78F,.80F,.77F,1});
    const auto service_wall = material(s,1415,{.62F,.69F,.69F,1});
    const auto paving = s.pavement();
    const auto aggregate = s.dark_concrete();
    const auto steel = material(s,1390,{.54F,.57F,.55F,1});
    const auto dark = material(s,0,{.14F,.20F,.22F,1});
    const auto glazing = make_material({.22F,.34F,.37F,1},.40F,.30F,0,19U,s.preview,s.valid);
    const auto fascia = material(s,0,{.60F,.64F,.63F,1});
    s.box(0,0,159.6,109.6,.05,.12,s.weeds());
    s.box(-8,12,141,82,.18,.14,paving);
    s.box(58,16,18,78,.18,.14,paving);
    s.box(50,-43,45,20,.18,.14,aggregate);
    s.box(-14,-3,103,55,.32,22,panel);
    s.box(-14,-3,104,56,22.32,.43,s.m.roof);
    // Nearer faces read as insulated blank walls; service elevations carry
    // full-height cooling shafts and access hatches.
    for (int bay=0; bay<11; ++bay) {
        const double x=-61.+bay*9.4;
        for (const double z : {-30.54,24.54}) {
            s.box(x,z,.22,.16,.34,21.94,steel);
            s.box(x+2.4,z,4.8,.19,16.75,3.0,service_wall);
        }
    }
    for (const double z : {-23.,-10.,3.,16.}) {
        s.box(38.5,z,2.1,8,.32,21.65,service_wall);
        s.box(39.6,z,.19,6.6,3.2,16.0,dark);
        for (int row=0; row<11; ++row)
            s.box(39.76,z,.29,6.64,3.42+row*1.36,.27,steel);
        for (const double side : {-1.,1.})
            s.box(39.87,z+side*3.31,.23,.13,3.12,16.26,fascia);
    }
    for (const double z : {-19.,-3.,13.}) {
        s.box(-65.62,z,.25,7.4,.32,16.7,steel);
        for (const double y : {5.1,11.1})
            s.box(-65.76,z,.14,6.1,y,3.2,dark);
    }
    // Ground-level visitor lobby has genuine glazing between columns,
    // with the service wall set back from the glass and a deep covered walk.
    s.box(-37,32,28,14,.32,.32,s.concrete());
    s.box(-37,32,29,14.4,5.04,.38,fascia);
    s.box(-37,40.3,25,4.6,4.86,.18,fascia);
    s.box(-37,27.4,26,.30,.64,4.38,panel);
    s.box(-37,29.6,9.6,.85,.64,1.11,steel);
    for (int bay=0; bay<=6; ++bay) s.box(-50.2+bay*4.4,38.7,.14,.24,.64,4.4,steel);
    for (const double z : {29.,32.2,35.4,38.6}) {
        s.box(-50.8,z,.16,.12,.64,4.4,steel);
        s.box(-23.2,z,.16,.12,.64,4.4,steel);
    }
    for (const double x : {-45.8,-41.4,-32.6,-28.2})
        s.box(x,38.62,4.24,.055,1.02,3.89,glazing);
    for (const double x : {-39.2,-34.8})
        s.box(x,38.62,4.24,.055,.66,4.25,glazing);
    for (const double x : {-50.75,-23.25})
        s.box(x,34,.055,9.35,1.02,3.89,glazing);
    for (const double x : {-48.2,-25.8}) s.box(x,41.45,.25,.25,.32,4.55,steel);
    s.box(-37,46.5,7.7,15.3,.32,.12,s.concrete());

    // Visible rooftop chillers, a secondary access walkway and paired water lines.
    s.box(-12,-12,81,30,22.76,.34,aggregate);
    for (const double x : {-43.,-28.,-13.,2.,17.}) {
        s.box(x,-12,9.8,10,23.1,3.65,service_wall);
        for (const double z : {-14.35,-9.65}) {
            s.cylinder(x,z,2.07,26.75,.32,steel,16);
            s.cylinder(x,z,1.72,27.07,.055,dark,16);
            for (int i=-4; i<=4; ++i) s.box(x+i*.32,z,.045,3.07,27.12,.043,steel);
        }
        s.box(x,-6.94,8.25,.10,24.3,1.10,dark);
        for (int row=0;row<6;++row) s.box(x,-6.88,8.32,.18,24.35+row*.16,.075,steel);
        pipe(s,{x,25.1,-17.1},{x,25.1,-22.4},.18,steel,8);
    }
    for (const double z : {-22.55,-23.24}) {
        pipe(s,{-48,25.12,z},{36.4,25.12,z},.20,steel,8);
        pipe(s,{36.4,25.12,z},{36.4,9.0,z},.20,steel,8);
    }
    s.box(4,11,19,6,22.77,.22,s.deck());
    rail(s,-47,16,23,16,22.79);
    building(Site{s.mesh,s.x,s.z,s.r,s.g+22.6,s.m,s.preview,s.valid,true},
        28,8.5,9,7.2,3.4,false,{.68F,.73F,.72F,1});

    // Separate service gate to protected generators and loading docks at the rear.
    for (const double x : {-50.,-29.,-8.,13.}) {
        s.box(x,-30.56,7.2,.18,.33,5.8,dark);
        s.box(x,-33.5,8.6,5.9,.32,.62,s.concrete());
        s.box(x,-34,8.3,6.3,6.15,.28,fascia);
        for (const double dx : {-3.8,3.8})
            s.box(x+dx,-36.7,.29,.29,.32,5.84,steel);
        for (const double dx : {-3.4,3.4})
            s.box(x+dx,-36.6,.18,.18,.32,.78,s.m.warning);
    }
    for (const double z : {-44.,-34.}) {
        s.box(55,z,13,4.4,.32,3.95,service_wall);
        s.box(55,z,13.2,4.6,4.27,.22,s.m.roof);
        for (const double x : {51.5,58.5}) {
            s.box(x,z+2.23,4.8,.16,1.15,2.08,dark);
            for (int row=0; row<7; ++row) s.box(x,z+2.33,4.8,.18,1.25+row*.26,.11,steel);
        }
        s.cylinder(59.9,z,.24,4.5,1.85,steel,10);
    }
    for (const double x : {-69.,-62.,70.}) s.tree(x,45,static_cast<unsigned>(x+71));
    for (const double x : {-58.,-17.,57.}) light(s,x,48,6.8);
    for (const double x : {47.,67.}) light(s,x,-46,6.8);
    building(s,37,46,7,5,3.1,false,{.72F,.75F,.71F,1});
    s.box(47.4,49,.24,.22,.34,1.02,fascia);
    s.box(50.0,49,5.1,.15,1.28,.14,s.m.safety_red);
    append_perimeter(s.mesh,s.x,s.z,s.r,159.5,109.5,s.g,steel,58,10);
}

inline void antenna(const Site& s, double y, double radius, double angle, const Material& steel,
    const Material& face) {
    using namespace batch_pump_sites;
    const double c=std::cos(angle),sn=std::sin(angle);
    pipe(s,{radius*.45*c,y+.85,radius*.45*sn},{radius*c,y+.85,radius*sn},.08,steel,8);
    append_box(s.mesh,s.x,s.z,s.r,radius*c,radius*sn,.21,.50,s.g+y,1.76,face,angle);
}

inline void dish(const Site& s, double y, double angle, double reach, double radius,
    const Material& mount, const Material& reflector) {
    using namespace batch_pump_sites;
    constexpr double tau=6.283185307179586;
    const double c=std::cos(angle),sn=std::sin(angle);
    const auto p=[&](double axial,double side,double vertical) -> Point {
        return {axial*c-side*sn,y+vertical,axial*sn+side*c};
    };
    pipe(s,p(reach-1.6,0,-1.25),p(reach,0,0),.12,mount,8);
    pipe(s,p(reach-1.6,0,1.0),p(reach,0,0),.09,mount,8);
    pipe(s,p(reach+.20,0,0),p(reach+.83,0,0),.095,mount,8);
    for (int i=0;i<16;++i) {
        const double a=tau*i/16,b=tau*(i+1)/16;
        const auto ring=[&](double azimuth,double r,double axial) {
            return p(axial,r*std::cos(azimuth),r*std::sin(azimuth));
        };
        const auto hub=p(reach,0,0);
        const auto pa=ring(a,radius,reach+.39),pb=ring(b,radius,reach+.39);
        const auto ia=ring(a,radius*.55,reach+.12),ib=ring(b,radius*.55,reach+.12);
        quad(s,{ia,pa,pb,ib},reflector,radius,radius*.66);
        const auto face=[&](Point a,Point b,Point c,const Material& material) {
            const auto first=static_cast<std::uint32_t>(s.mesh.vertices.size());
            for (auto& p : {&a,&b,&c}) p->at(1)+=s.g;
            append_vertex(s.mesh,s.x,s.z,s.r,a,material,0,0);
            append_vertex(s.mesh,s.x,s.z,s.r,b,material,1,0);
            append_vertex(s.mesh,s.x,s.z,s.r,c,material,0,1);
            s.mesh.indices.insert(s.mesh.indices.end(),{first,first+1U,first+2U});
        };
        face(hub,ia,ib,reflector);
        quad(s,{pb,pa,ia,ib},mount,radius,radius*.66);
        face(hub,ib,ia,mount);
    }
}

inline void radio_mast(const Site& s) {
    using namespace batch_pump_sites;
    const auto steel=material(s,1390,{.61F,.65F,.64F,1});
    const auto pale=material(s,0,{.83F,.86F,.84F,1});
    const auto dark=material(s,0,{.26F,.31F,.31F,1});
    const auto gravel=material(s,1386,{.75F,.74F,.67F,1});
    s.box(0,0,24.5,24.5,.05,.12,s.weeds());
    s.box(0,3,19,17,.18,.13,gravel);
    s.box(-4,9.8,4.1,5.4,.19,.12,s.pavement());
    s.cylinder(0,-2.5,1.85,.18,.44,s.concrete(),20);
    append_cylinder_frustum(s.mesh,s.x,s.z,s.r,0,-2.5,.49,.18,s.g+.62,27.1,28,steel);
    s.cylinder(0,-2.5,.24,27.64,.55,dark,12);
    append_ladder(s.mesh,s.x,s.z,s.r,0,-1.94,s.g+.62,25.2,.35,steel);
    const Site upper{s.mesh,s.x+2.5*std::sin(s.r),s.z-2.5*std::cos(s.r),s.r,s.g,s.m,s.preview,s.valid,true};
    for (const double a : {.15,2.2443951,4.3387902}) antenna(upper,25.85,1.04,a,dark,pale);
    s.cylinder(0,-2.5,.072,28.19,1.58,pale,8);
    for (const double x : {3.8,5.1,6.4}) cabinet(s,x,3.4,1.06);
    s.box(5.1,3.4,4.4,1.35,.18,.18,s.concrete());
    pipe(s,{.38,.73,-2.5},{.38,.73,2.5},.077,steel,8);
    pipe(s,{.38,.73,2.5},{4.4,.73,2.5},.077,steel,8);
    s.cylinder(-8,7.2,.16,.30,7.0,s.m.concrete,10);
    s.box(-8,7.2,1.1,.18,6.84,.13,steel);
    light(s,-8.5,9.5,4.1);
    append_perimeter(s.mesh,s.x,s.z,s.r,24,24,s.g,steel,-4,3.7);
}

inline void telecom_tower(const Site& s) {
    using namespace batch_pump_sites;
    const auto steel=material(s,1390,{.58F,.62F,.61F,1});
    const auto red=material(s,0,{.50F,.19F,.17F,1});
    const auto pale=material(s,0,{.85F,.86F,.82F,1});
    const auto beacon=make_material({.86F,.10F,.05F,1},.13F,.43F,.80F,0,s.preview,s.valid);
    const auto dark=material(s,0,{.24F,.31F,.31F,1});
    s.box(0,0,59.5,59.5,.05,.12,s.weeds());
    s.box(0,2,32,36,.18,.12,s.dark_concrete());
    s.box(11,22,8.5,16,.18,.12,s.pavement());
    building(s,-17,16,15,10,4.8,false,{.71F,.74F,.72F,1});
    for (const double x : {-20.,-16.,-12.}) cabinet(s,x,22.6,1.22);
    light(s,15.8,21,6.0);
    const auto joint=[](int side,int level) -> Point {
        const double t=static_cast<double>(level)/10;
        const double half=1.5+8.5*(1.-t)*(1.-.42*t);
        return {(side==0 || side==3 ? -half : half),.74+level*6.15,
            (side<2 ? -half : half)};
    };
    for (int side=0;side<4;++side) {
        const auto foot=joint(side,0);
        s.box(foot[0],foot[2],2.45,2.45,.18,.57,s.concrete());
    }
    for (int level=0;level<10;++level) for (int side=0;side<4;++side) {
        const auto p0=joint(side,level), p1=joint(side,level+1);
        const auto q0=joint((side+1)%4,level), q1=joint((side+1)%4,level+1);
        const auto& chord=level==6 || level>=9 ? red : steel;
        lattice_beam(s.mesh,s.x,s.z,s.r,s.g,p0[0],p0[1],p0[2],p1[0],p1[1],p1[2],.32,chord);
        lattice_beam(s.mesh,s.x,s.z,s.r,s.g,p0[0],p0[1],p0[2],q1[0],q1[1],q1[2],.14,chord);
        lattice_beam(s.mesh,s.x,s.z,s.r,s.g,q0[0],q0[1],q0[2],p1[0],p1[1],p1[2],.14,chord);
        lattice_beam(s.mesh,s.x,s.z,s.r,s.g,p1[0],p1[1],p1[2],q1[0],q1[1],q1[2],.17,chord);
    }
    for (const double y : {31.5,46.8,58.1}) {
        const double half=y<35 ? 5.9 : y<50 ? 4.0 : 2.8;
        s.box(0,0,half*2,half*2,y,.23,s.deck());
        for (const double side : {-1.,1.}) {
            rail(s,-half,side*half,half,side*half,y+.24,.9);
            rail(s,side*half,-half,side*half,half,y+.24,.9);
        }
    }
    append_ladder(s.mesh,s.x,s.z,s.r,0,-.62,s.g+.74,60.7,.55,steel);
    dish(s,33.9,.13,6.5,1.25,dark,pale);
    dish(s,48.3,2.50,4.5,1.06,dark,pale);
    dish(s,49.7,4.42,4.7,.91,dark,pale);
    dish(s,59.4,5.70,3.35,.77,dark,pale);
    for (const double a : {.80,2.89,4.99}) antenna(s,60.4,2.30,a,steel,pale);
    s.cylinder(0,0,.16,62.24,2.36,steel,12);
    s.cylinder(0,0,.28,64.6,.24,beacon,12);
    append_perimeter(s.mesh,s.x,s.z,s.r,59,59,s.g,steel,11,5.6);
}
}
