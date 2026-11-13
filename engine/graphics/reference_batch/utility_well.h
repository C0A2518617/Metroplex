#pragma once
namespace batch_well_site {
inline void build(const batch_water_sites::Site& s) {
    using namespace batch_pump_sites;
    const auto concrete = material(s,1372);
    const auto steel = material(s,1390,{.55F,.60F,.61F,1});
    const auto blue = material(s,1390,{.23F,.42F,.59F,1});
    const auto glass = material(s,0,{.14F,.20F,.20F,1});
    s.box(0,0,11.8,11.8,.05,.10,material(s,1386));
    s.box(0,3.05,3.3,5.7,.15,.08,material(s,1374));
    s.box(-4.8,-1.8,1.1,6.3,.15,.07,s.weeds());

    // The gate faces the service path, which turns toward the blue inspection door.
    building(s,-2.65,-1.75,4.35,4.2,2.7,false,{.82F,.84F,.81F,1});
    s.box(-1.98,.387,1.12,.07,.38,2.02,blue);
    s.box(-1.58,.44,.07,.055,1.27,.1,steel);
    s.box(-1.98,.78,1.55,.85,.15,.22,concrete);
    s.box(-1.98,.82,1.70,.95,2.60,.12,steel);
    s.box(-2.1,1.05,2.55,1.15,.16,.07,concrete);
    s.box(-3.43,-3.89,1.35,.08,1.14,.65,glass);
    for (int i=0;i<4;++i) s.box(-3.43,-3.95,1.30,.07,1.22+i*.14,.044,steel);

    // Low concrete cap, flanged discharge pipe and raised flow meter, all inside the lot.
    hatch(s,2.75,-1.85,1.02);
    pipe(s,{2.75,.38,-1.85},{2.75,1.02,-1.85},.15,blue,16);
    pipe(s,{2.75,1.02,-1.85},{2.75,1.02,-.20},.15,blue,16);
    pipe(s,{2.75,1.02,-.20},{2.75,.18,-.20},.15,blue,16);
    s.cylinder(2.75,-1.85,.21,.49,.09,steel,16);
    s.cylinder(2.75,-.96,.16,1.00,.20,steel,16);
    s.cylinder(2.75,-.96,.19,1.20,.05,concrete,16);
    s.box(2.75,-.96,.16,.025,1.249,.015,glass);
    cabinet(s,4.1,-3.75);
    light(s,4.6,3.9,3.45);

    fence_run(s,-5.65,-5.65,5.65,-5.65);
    fence_run(s,-5.65,5.65,-1.65,5.65);
    fence_run(s,1.65,5.65,5.65,5.65);
    for (double x : {-5.65,5.65}) fence_run(s,x,-5.65,x,5.65);
}
}
