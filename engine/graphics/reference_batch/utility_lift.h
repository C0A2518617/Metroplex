#pragma once
namespace batch_lift_site {
inline void build(const batch_water_sites::Site& s) {
    using namespace batch_pump_sites;
    const auto steel=material(s,1390);
    s.box(0,0,13.8,11.8,.05,.10,material(s,1374));
    s.box(4.8,-1.,3.2,8.,.16,.025,material(s,1386));
    s.box(-5.8,0,1.,9.8,.16,.035,material(s,1385));
    building(s,-1.8,-2,6,5,3.1,false,{.67F,.70F,.68F,1});
    hatch(s,3.9,2.5,1.3); // wet-well access, distinct from the three manholes
    for(double x:{-3.7,-1.7,.3}) hatch(s,x,2.7,.48);
    cabinet(s,4.2,-3.9,1.8);
    const auto grey=material(s,1390,{.43F,.49F,.47F,1});
    pipe(s,{1.3,1.05,-.9},{3.8,1.05,-.9},.22,grey);
    elbow(s,3.8,1.05,-.9,.55,.22,grey);
    pipe(s,{3.8,1.6,-.35},{3.8,2.3,-.35},.22,grey);
    s.cylinder(3.8,-.35,.29,2.3,.12,steel,24);
    for(double x:{1.7,3.1}) s.box(x,-.9,.6,.65,.16,.66,material(s,1372));
    pipe(s,{5.6,.2,-4.7},{5.6,7.,-4.7},.06,steel,12);
    s.box(5.6,-4.7,.15,1.1,6.5,.08,steel);
    s.box(5.6,-4.7,.15,.8,6.8,.06,steel);
    s.box(5.6,-4.7,.7,.7,.16,.2,material(s,1372));
    light(s,-5.7,4.6,4.6);
    fence(s,14,-5.65,5.65,3.2); fence_run(s,-6.65,5.65,6.65,5.65);
}
}
