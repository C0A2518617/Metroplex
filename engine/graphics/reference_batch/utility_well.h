#pragma once
namespace batch_well_site {
inline void build(const batch_water_sites::Site& s) {
    using namespace batch_pump_sites;
    const auto steel=material(s,1390);
    s.box(0,0,11.8,11.8,.05,.1,material(s,1386));
    s.box(0,-3.9,3.2,3.8,.16,.06,material(s,1374));
    s.box(-4.5,2.3,1.4,5.7,.16,.08,material(s,1385));
    building(s,-2,-1.8,4,3,2.5,true);
    // Concrete wellhead and blue riser with bolted flanges.
    s.cylinder(1.25,1.25,1.05,.16,.25,material(s,1372),32);
    const auto blue=material(s,1390,{.24F,.42F,.52F,1});
    pipe(s,{1.25,.4,1.25},{1.25,1.8,1.25},.18,blue);
    for(double y:{.55,1.5}) s.cylinder(1.25,1.25,.26,y,.09,steel,24);
    pipe(s,{1.25,1.8,1.25},{2.6,1.8,1.25},.18,blue);
    pipe(s,{2.6,1.8,1.25},{2.6,1.8,2.8},.18,blue);
    s.cylinder(1.25,1.25,.20,1.8,.12,steel,24);
    cabinet(s,3.9,-2.1);
    s.box(3.15,3.25,3.5,3.5,.16,.2,material(s,1372));
    s.cylinder(3.15,3.25,1.5,.36,4.,steel,32);
    s.cylinder(3.15,3.25,1.54,4.36,.12,steel,32);
    for(double y:{.6,2.3,4.1}) s.cylinder(3.15,3.25,1.525,y,.07,material(s,0,{.43F,.48F,.47F,1}),32);
    s.cylinder(3.15,3.25,.38,4.48,.12,material(s,1417),24);
    pipe(s,{4.75,.4,3.25},{4.75,4.5,3.25},.045,steel,8);
    pipe(s,{4.75,.4,3.75},{4.75,4.5,3.75},.045,steel,8);
    for(double y=.6;y<4.5;y+=.35) pipe(s,{4.75,y,3.25},{4.75,y,3.75},.025,steel,8);
    for(double z:{.5,2.,3.5}) s.cylinder(-4.5,z,.55,.24,.65,material(s,1385,{.48F,.60F,.40F,1}),20);
    fence(s,12,-5.65,5.65,2.8); fence_run(s,-5.65,5.65,5.65,5.65);
    light(s,5,-4.8,3.8);
}
}
