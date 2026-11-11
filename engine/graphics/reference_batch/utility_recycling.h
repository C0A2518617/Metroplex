#pragma once
namespace batch_recycling_site {
inline void build(const batch_water_sites::Site& s) {
    const auto metal=batch_landfill_site::color(s,.32F,.43F,.43F);
    const auto silver=batch_landfill_site::color(s,.56F,.58F,.57F);
    const auto blue=batch_landfill_site::color(s,.30F,.42F,.49F);
    const auto brown=batch_landfill_site::color(s,.48F,.39F,.30F);
    const auto paper=batch_landfill_site::color(s,.67F,.67F,.62F);
    const auto green=batch_landfill_site::color(s,.31F,.46F,.32F);
    const Material mats[]={silver,blue,brown,paper,green};
    using batch_landfill_site::textured_box;
    textured_box(s,0,0,99,79,.05,.1,s.pavement(),1375U);
    // 80 by 40 metre metal shed, gabled roof and clerestory strips.
    textured_box(s,0,-17,80,40,.2,16,metal,1421U);
    for(int i=0;i<27;++i) s.box(-39+i*3.,3.04,.12,.12,.3,15.8,silver);
    s.box(0,3.1,76,.15,12,2,s.m.window);
    const auto roof=s.concrete();
    const auto roof_first=s.mesh.vertices.size();
    append_quad(s.mesh,s.x,s.z,s.r,{{{-40,s.g+16.2,-37},{0,s.g+20,-37},{0,s.g+20,3},{-40,s.g+16.2,3}}},roof,1,1);
    append_quad(s.mesh,s.x,s.z,s.r,{{{0,s.g+20,-37},{40,s.g+16.2,-37},{40,s.g+16.2,3},{0,s.g+20,3}}},roof,1,1);
    batch_landfill_site::texture_since(s,roof_first,1378U);
    textured_box(s,0,3.06,80,.08,.2,1.4,s.m.white,1411U);
    // Four loading shutters with projecting canopy and side clerestory glazing.
    for(double x:{-30.,-20.,-10.,0.}) {
        s.box(x,3.15,4,.18,.3,5.2,silver);
        for(double y:{1.2,2.2,3.2,4.2,5.2}) s.box(x,3.26,3.9,.05,y,.05,s.m.steel);
    }
    textured_box(s,-15,4.3,44,3,5.7,.25,silver,1378U);
    for(double x:{-40.08,40.08}) s.box(x,-17,.16,34,12,1.5,s.m.window);
    for(double x:{-22.,15.}) {
        textured_box(s,x,-17,7,8,20,2,metal,1415U);
        textured_box(s,x,-17,8,9,22,.3,silver,1378U);
    }
    for(double x:{25.,29.,33.}) { s.box(x,3.22,.65,.65,.3,13,s.m.pipe); s.box(x,-1,.65,8,13,.65,s.m.pipe); }
    // Individual 1.2 m bales in twelve stacks, three or four layers high.
    for(int k=0;k<12;++k) for(int row=0;row<2;++row) for(int col=0;col<2;++col)
        for(int layer=0;layer<3+k%2;++layer)
            textured_box(s,-37+(k%6)*5.5+col*1.22,10+(k/6)*4+row*1.02,1.2,1.,.25+layer,1.,mats[k%5],1402U+k%4);
    // Shipping containers, six metres long, with ribs and end doors.
    batch_facility_props::containers(s,28,12,3,3);
    // Divided stock boxes, covered conveyor bridge, scale and vehicles.
    for(int i=0;i<4;++i) { double x=-35+i*9.; s.box(x,29,8,7,.2,2.5,s.concrete()); s.box(x,29,7,6,2.7,1,mats[i]); }
    s.box(17,17,4,25,6,3,metal); s.box(17,17,5,26,9,.4,s.concrete());
    for(double z:{8.,26.}) for(double x:{15.,19.}) s.box(x,z,.4,.4,.2,6,s.m.steel);
    s.building(40,29,10,8,4); s.box(22,32,22,7,.2,.2,s.concrete());
    // Steel feed hopper, raised on legs with a narrow outlet.
    s.box(8,24,5,4,3,2,s.m.steel); s.box(8,24,2,2,2,1,s.m.steel);
    for(double dx:{-2.,2.}) for(double dz:{-1.5,1.5}) s.box(8+dx,24+dz,.2,.2,.3,3,s.m.steel);
    s.box(4,30,4,3,.5,2,s.m.warning); s.box(5,30,1.5,2,2.5,2,s.m.warning); s.box(1,30,.4,3,.5,4,s.m.steel);
    s.box(25,22,8,3,1,2.6,s.m.white); s.box(30,22,2.5,3,1,2.3,s.m.body);
    for(double x:{22.,28.,31.}) for(double z:{20.2,23.8}) s.box(x,z,1,.5,.4,1,s.m.steel);
    for(int i=0;i<4;++i) s.tree(-42+i*28.,-38,501U+i);
    const batch_facility_props::Rect occupied[]={
        {0,-17,82,42},{-22,12,32,8},{36,12,22,5},{-21,29,36,9},
        {17,17,7,27},{40,29,12,10},{22,32,24,9},{4,30,8,6},{26,22,13,5},
        {0,19,35,4},{-46,0,4,78},{0,38,98,2},{8,24,6,5}};
    batch_facility_props::fill(s,occupied,13,-47,47,5,37,120,2);
    batch_facility_props::lights(s,-45,30);
    batch_facility_props::security_wire(s,98,-39);
    s.fence(100,80,20);
}
}
