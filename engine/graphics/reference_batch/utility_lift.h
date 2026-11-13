#pragma once
namespace batch_lift_site {
inline void build(const batch_water_sites::Site& s) {
    using namespace batch_pump_sites;
    const auto steel = material(s,1390,{.55F,.58F,.55F,1});
    const auto vent = material(s,1390,{.40F,.46F,.43F,1});
    const auto hatch_top = material(s,1417,{.48F,.49F,.46F,1});
    const auto concrete = material(s,1372);
    const auto warning = material(s,0,{.79F,.63F,.17F,1});
    s.box(0,0,13.8,11.8,.05,.10,material(s,1386));
    s.box(2.15,.05,6.15,11.6,.16,.08,material(s,1374));
    s.box(-5.9,0,1.1,10.6,.16,.055,s.weeds());

    // Long, low control room sits alongside a straight access lane above the wet well.
    building(s,-3.15,-1.45,3.7,6.3,2.9,false,{.68F,.73F,.69F,1});
    s.box(-3.15,1.79,1.14,.14,.38,2.05,vent);
    s.box(-2.78,1.9,.052,.055,1.28,.12,steel);
    s.box(-3.15,2.15,1.9,.95,.16,.20,concrete);
    s.box(-3.15,2.10,1.92,.81,2.56,.18,steel);
    cabinet(s,4.25,-4.75);
    for (const double x : {-3.95,-2.55}) {
        s.cylinder(x,-3.35,.28,3.53,.44,vent,16);
        s.cylinder(x,-3.35,.39,3.97,.12,steel,16);
    }
    pipe(s,{5.0,.25,-2.6},{5.0,3.25,-2.6},.25,vent,16);
    s.cylinder(5.0,-2.6,.37,3.22,.12,steel,16);

    for (const double z : {-2.8,.3}) {
        s.box(2.05,z,3.15,2.35,.245,.18,concrete);
        for (const double x : {1.39,2.71}) {
            s.box(x,z,1.30,2.06,.425,.06,hatch_top);
            s.box(x,z+.62,.29,.072,.485,.036,steel);
        }
        for (const double x : {.49,3.61}) s.box(x,z,.11,2.3,.425,.04,warning);
    }
    for (const double x : {-.6,5.1}) {
        s.cylinder(x,4.6,.075,.24,.65,warning,12);
        s.cylinder(x,4.6,.079,.68,.11,steel,12);
    }
    light(s,-5.85,3.65,4.2);
    fence_run(s,-6.65,-5.65,6.65,-5.65);
    fence_run(s,-6.65,5.65,-.65,5.65);
    fence_run(s,5.25,5.65,6.65,5.65);
    for (double x : {-6.65,6.65}) fence_run(s,x,-5.65,x,5.65);
}
}
