#pragma once
namespace batch_incinerator_site {
inline void build(const batch_water_sites::Site& s) {
    using batch_landfill_site::textured_box;
    textured_box(s,0,0,119,89,.05,.1,s.m.soil_cap,1385U);
    textured_box(s,0,12,115,62,.16,.07,s.pavement(),1375U);
    textured_box(s,-28,34,45,18,.24,.06,s.pavement(),1374U);
    textured_box(s,-14,-7,60,45,.2,30,s.m.body,1422U);
    textured_box(s,-14,-7,60.3,45.3,30.2,.3,s.concrete(),1377U); // Main hall and elevated waste pit/crane hall.
    textured_box(s,-14,15.67,60,.08,.2,1.4,s.m.white,1411U);
    // Open-front receiving hall exposes the pit instead of an opaque block.
    s.box(-44,-1.8,20,.5,.2,35,s.m.body);
    for(double x:{-54.,-34.}) s.box(x,10,.5,24,.2,35,s.m.body);
    s.box(-44,21.8,20,.5,12,23,s.m.body);
    for(int i=0;i<3;++i) { const auto first=s.mesh.vertices.size(); batch_landfill_site::mound(s,-50+i*6.,10,7,10,.3,5+i%2,batch_landfill_site::color(s,.96F,.96F,.94F)); batch_landfill_site::texture_since(s,first,1391U); }
    batch_landfill_site::bags(s,-44,10,7,10,.3,5,90);
    // Suspended yellow grapple, cable and four jaws.
    s.box(-44,9,.25,.25,14,22,s.m.steel);
    s.box(-44,9,3,3,13,2,s.m.warning);
    for(double dx:{-1.5,1.5}) for(double dz:{-1.5,1.5}) s.box(-44+dx,9+dz,.7,.7,9,4,s.m.warning);
    // High gabled pit roof, with a distinct ridge and sloping planes.
    const auto roof=s.concrete();
    const auto roof_first=s.mesh.vertices.size();
    append_quad(s.mesh,s.x,s.z,s.r,{{{-54,s.g+35.5,-2},{-44,s.g+40,-2},
        {-44,s.g+40,22},{-54,s.g+35.5,22}}},roof,1,1);
    append_quad(s.mesh,s.x,s.z,s.r,{{{-44,s.g+40,-2},{-34,s.g+35.5,-2},
        {-34,s.g+35.5,22},{-44,s.g+40,22}}},roof,1,1);
    batch_landfill_site::texture_since(s,roof_first,1378U);
    for(double a:{-50.,-44.,-38.}) s.box(a,22.08,4,.15,1.2,6,s.m.window);
    for(double a:{-52.,-36.}) s.box(a,10,.4,.4,35.5,3,s.m.steel);
    s.box(-44,10,16.4,.5,38.2,.5,s.m.steel);
    s.building(29,-15,20,24,18);
    // Wide horizontal glazing and external flue-treatment pipework.
    for(double y : {10.,22.}) s.box(-14,15.58,54,.16,y,2.2,s.m.window);
    for(double a : {22.,27.,32.}) {
        s.box(a,-2.7,1,1,.2,14,s.m.pipe);
        s.box(a,-7,1,9,14,1,s.m.pipe);
    }
    textured_box(s,40,-28,10,10,.2,4,s.concrete(),1373U);
    textured_box(s,40,-28,7,7,4.2,3,s.concrete(),1371U);
    const auto stack=make_material({.55F,.57F,.56F,1},.12F,.8F,0,0,s.preview,s.valid);
    s.cylinder(40,-28,2.2,.2,90,stack,20);
    s.building(35,28,9,7,4);
    s.box(15,32,27,8,.18,.12,s.concrete()); // Truck scale and approach.
    s.box(-30,23,22,6,.18,1.0,s.concrete());
    append_quad(s.mesh,s.x,s.z,s.r,{{{-41,s.g+1.18,26},{-19,s.g+1.18,26},
        {-19,s.g+.2,34},{-41,s.g+.2,34}}},s.concrete(),1,1); // Tipping ramp.
    for(int i=0;i<6;++i) s.box(-48+i*3.,37,.12,10,.2,.05,s.m.white);
    // Queue along the front approach, facing the receiving hall.
    for(int i=0;i<6;++i) batch_facility_props::collection_truck(s,-45+i*10.,38);
    batch_facility_props::containers(s,20,-39,4,2);
    batch_facility_props::lights(s,53,20);
    s.box(0,-39,118,8,.16,.12,s.m.soil_cap);
    for(int i=0;i<5;++i) s.tree(-52+i*25.,-39,301U+i);
    const batch_facility_props::Rect occupied[]={
        {-14,-7,62,47},{-44,10,22,26},{29,-15,22,26},{40,-28,12,12},
        {35,28,11,9},{15,32,29,10},{-30,28,24,14},{-3,33,12,5},
        {0,40,118,7},{0,24,118,6},{0,-39,118,8}};
    batch_facility_props::fill(s,occupied,11,-55,55,-35,36,75,3);
    batch_facility_props::security_wire(s,118,-44);
    s.fence(120,90,15);
}
}
