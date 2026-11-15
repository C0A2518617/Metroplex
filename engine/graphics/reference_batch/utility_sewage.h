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
    constexpr std::array radii{2.7,3.9,5.3,6.7,7.4,7.5,7.2,6.5,5.5,4.1,2.5,1.0,.45};
    s.cylinder(x,z,3.3,.24,1.8,s.concrete(),24);
    for (std::size_t ring=0; ring+1<radii.size(); ++ring)
        append_cylinder_frustum(s.mesh,s.x,s.z,s.r,x,z,radii[ring],radii[ring+1],
            s.g+1.95+1.85*ring,1.85,32,s.m.white,false,false);
    s.cylinder(x,z,.58,24.15,.56,s.m.steel,12);
    s.box(x,z,14,1.55,10.2,.19,s.deck());
    for (const double edge : {-1.,1.}) {
        s.box(x,z+edge*.70,14,.08,11.28,.075,s.m.steel);
        for (int post=0; post<=7; ++post) s.box(x-7+post*2,z+edge*.70,.09,.09,10.39,.93,s.m.steel);
    }
}
inline void build(const batch_water_sites::Site& s) {
    using namespace batch_pump_sites;
    const auto blue = material(s,1390,{.27F,.44F,.49F,1});
    const auto roof = material(s,1415,{.36F,.46F,.42F,1});
    const auto weathered = material(s,1412,{.62F,.70F,.60F,1});
    const auto stripe = material(s,0,{.83F,.73F,.22F,1});
    const auto concrete = s.concrete();
    const auto steel = material(s,1390,{.48F,.56F,.53F,1});
    s.box(0,0,219,159,.05,.10,s.weeds());
    surface(s,0,-18,207,113,.15,.10,s.concrete(),1372);
    surface(s,0,45,200,51,.15,.10,s.pavement(),1375);
    surface(s,-34,68.9,12,21.5,.25,.06,s.pavement(),1374);
    surface(s,19,73,9.5,13.5,.25,.06,s.concrete(),1372);
    surface(s,92,70,9,20,.25,.06,s.pavement(),1374);
    s.box(-34,18,10,51,.26,.06,s.pavement());
    s.box(95,-10,7,65,.26,.06,s.pavement());

    // Screened influent and the covered first stage sit beside the main reactor bank.
    building(s,-92,-55,11,25,4.1,false,{.68F,.73F,.67F,1});
    s.box(-92,-55,10.6,24.6,4.70,.12,roof);
    s.basin(-67,-62,36,11,4,Color{.22F,.24F,.17F,1});
    s.box(-67,-66.6,35.2,1.4,1.32,.18,s.deck());
    for (int i=0; i<4; ++i) s.box(-80+i*9,-62,1.7,10.5,1.33,.16,s.deck());
    for (int i=0; i<4; ++i) {
        const double z=-47.5+13.5*i;
        s.basin(-68,z,48,10.5,2,Color{.18F,.21F,.15F,1});
        for (const double x : {-89.,-85.,-81.,-77.}) {
            s.box(x,z,3.6,9.7,1.35,.24,weathered);
            s.box(x,z+.8,1.0,1.7,1.59,.09,steel);
        }
        s.travelling_bridge(-59,z,28,10.5);
        s.box(-45,z,.6,10.5,1.34,.26,blue);
    }
    s.basin(-32,-42,4,50,4,Color{.17F,.25F,.21F,1});
    for (const double z : {-53.,-30.}) {
        pipe(s,{-40,1.0,z},{-6,1.0,z},.32,blue,12);
        for (const double x : {-38.,-27.,-16.,-9.}) s.box(x,z,.75,.65,.24,.44,concrete);
    }

    // Four final settling pools read as one process block. The fixed bridges
    // reach the centre drives from the deck on both sides of each pool.
    for (const double x : {17.,57.}) for (const double z : {-50.,-12.}) {
        constexpr double radius=15.;
        s.cylinder(x,z,radius,.26,1.12,weathered,32);
        s.round_water(x,z,radius-.46,1.39,3);
        for (int i=0; i<32; ++i) {
            const double theta=6.283185307179586*i/32;
            append_box(s.mesh,s.x,s.z,s.r,x+(radius-.25)*std::cos(theta),
                z+(radius-.25)*std::sin(theta),.50,2.92,s.g+1.24,.44,s.basin_edge(),theta);
        }
        s.bridge(x,z,radius*2+2);
        s.cylinder(x,z,1.06,1.63,.73,blue,16);
        s.cylinder(x,z,.82,2.36,.10,steel,16);
        for (const double sign : {-1.,1.}) for (int step=0; step<6; ++step)
            s.box(x,z+sign*(radius+2.45-step*.25),2.1,.26,.255,.18+step*.20,concrete);
    }
    s.basin(84,-31,7,58,4,Color{.10F,.26F,.27F,1});
    for (const double z : {-54.,-28.,-7.}) s.box(84,z,9,1.7,1.33,.18,s.deck());

    // The left return contains the sludge process and a short tanker apron.
    s.box(-75,27,61,42,.25,.09,concrete);
    egg(s,-91,12);
    egg(s,-66,12);
    s.box(-78.5,12,11,1.55,10.2,.19,s.deck());
    for (const double edge : {-1.,1.}) {
        s.box(-78.5,12+edge*.70,11,.08,11.28,.075,steel);
        for (int post=0; post<6; ++post) s.box(-83.5+post*2,12+edge*.70,.09,.09,10.39,.93,steel);
    }
    pipe(s,{-91,4.8,7},{-66,4.8,7},.36,blue,16);
    for (const double x : {-91.,-66.}) pipe(s,{x,4.8,7},{x,4.8,12},.36,blue,16);
    for (const double x : {-84.,-74.}) {
        s.box(x,7,.28,.28,.24,4.62,steel);
        s.box(x,7,1.0,1.0,.24,.35,concrete);
    }
    building(s,-78,33,35,16,7.2,false,{.77F,.76F,.69F,1});
    s.box(-78,33,34.6,15.6,7.81,.13,roof);
    for (const double x : {-88.,-77.,-66.}) {
        s.box(x,41.08,5.3,.12,.26,4.3,steel);
        s.box(x,42.4,6.05,2.55,4.69,.29,roof);
    }
    for (const double x : {-96.,-57.}) s.box(x,46,.10,8,.251,.03,stripe);

    building(s,19,40,39,18,10.0,false,{.78F,.81F,.75F,1});
    s.box(19,40,38.6,17.6,10.62,.12,roof);
    s.box(19,49.10,10.5,.12,.35,2.65,s.m.window);
    s.box(19,50.5,13.1,3.4,3.20,.3,blue);
    for (const double x : {13.2,24.8}) s.box(x,51.7,.30,.30,.25,2.95,steel);
    s.box(19,60,8.5,17,.31,.06,concrete);
    for (int slot=0; slot<=6; ++slot)
        s.box(39+4.*slot,57,.095,5.4,.251,.035,stripe);
    building(s,79,31,19,11,4.0,false,{.65F,.70F,.65F,1});
    s.box(79,31,18.6,10.6,4.62,.12,roof);
    for (const double x : {-100.,-30.,54.,101.}) light(s,x,65,6.5);
    for (const double x : {-88.,-66.,-53.,-12.,8.,32.,57.,76.})
        s.tree(x,73,static_cast<unsigned>(230+x));
    constexpr std::array openings{std::pair{-40.,-28.},std::pair{14.,24.},std::pair{87.5,96.5}};
    batch_facility_props::perimeter_with_gates(s,219.5,159.5,openings);
}

inline void build_compact(const batch_water_sites::Site& s) {
    using namespace batch_pump_sites;
    const auto concrete = material(s,1372,{.86F,.83F,.75F,1});
    const auto teal = material(s,1390,{.33F,.54F,.50F,1});
    const auto blue_pipe = material(s,1390,{.53F,.67F,.69F,1});
    const auto wall = Color{.88F,.85F,.69F,1};
    s.box(0,0,89.5,64.5,.05,.10,s.weeds());
    s.box(0,-3,86,55,.14,.13,concrete);
    s.box(-20,0,42,60,.27,.07,s.pavement());
    s.box(0,28,84,5,.15,.10,s.pavement());

    // Office and staff parking occupy the left half of the entrance elevation.
    building(s,-26,4,22,13,6.5,false,wall);
    s.box(-26,4,21.65,12.65,7.00,.12,teal);
    s.box(-26,-3.2,4.5,1.55,2.85,.25,teal);
    s.box(-26,-2.58,2.6,.08,.38,2.38,s.m.window);
    s.box(-26,-3.3,4.75,1.7,.25,.22,concrete);
    building(s,-28,17,13,8,6.3,false,wall);
    s.box(-28,17,12.7,7.7,6.82,.12,teal);
    batch_facility_props::parking(s,-35,-17,5);

    building(s,-7,-21,13,6,3.0,false,{.77F,.76F,.68F,1});
    for (double x : {9.,32.}) {
        const double z=-11.;
        s.cylinder(x,z,10.,.28,.75,concrete,32);
        s.round_water(x,z,9.57,1.05,3);
        for (unsigned i=0;i<32;++i) {
            const double a=6.283185307179586*i/32;
            append_box(s.mesh,s.x,s.z,s.r,x+9.77*std::cos(a),z+9.77*std::sin(a),
                .47,1.97,s.g+.98,.55,s.basin_edge(),a);
        }
        s.bridge(x,z,21.6);
        s.cylinder(x,z,.7,1.64,.55,s.m.steel,16);
        for (int step=0;step<6;++step)
            s.box(x,z-12.62+step*.31,1.8,.32,.27,step*.223+.18,concrete);
        s.cylinder(x-2.7,-25.7,1.55,.27,1.35,concrete,20);
        s.cylinder(x-2.7,-25.7,1.4,1.62,.13,s.m.steel,20);
        for (const double dx : {0.,1.15}) {
            pipe(s,{x+dx,.9,-25.5},{x+dx,.9,-22.9},.28,blue_pipe,14);
            elbow(s,x+dx,.9,-22.9,.45,.28,blue_pipe);
            s.box(x+dx,-24.25,.70,.6,.27,.42,concrete);
        }
    }
    for (int bay=0;bay<5;++bay) s.basin(-1+9.*bay,12.,8.9,13.,2);
    s.box(17,4.4,47.,1.65,1.34,.22,s.deck());
    rail(s,-6.25,3.67,40.25,3.67,1.56);
    rail(s,-6.25,5.10,40.25,5.10,1.56);
    s.basin(27.,22.5,13.,4.0,4);
    building(s,-1,21.0,9,5,3.2,false,wall);
    s.box(-1,21,8.65,4.65,3.89,.12,teal);
    for (const double x : {-35.,-20.,-5.,9.,23.,37.}) s.tree(x,30.5,static_cast<unsigned>(x+81));
    for (const double x : {-39.,2.,39.}) light(s,x,-29.);
    // The shared perimeter helper puts its opening on +Z. This lot's
    // approach and staff parking are on -Z, so author the gate there.
    fence_run(s,-44.5,-32.,-25.,-32.);
    fence_run(s,-17.,-32.,44.5,-32.);
    fence_run(s,-44.5,32.,44.5,32.);
    for (const double x : {-44.5,44.5}) fence_run(s,x,-32.,x,32.);
}
}
