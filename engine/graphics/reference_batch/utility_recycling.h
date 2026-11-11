#pragma once
namespace batch_recycling_site {
inline void build(const batch_water_sites::Site& s) {
    const auto metal=batch_landfill_site::color(s,.32F,.43F,.43F);
    const auto silver=batch_landfill_site::color(s,.56F,.58F,.57F);
    const auto blue=batch_landfill_site::color(s,.30F,.42F,.49F);
    const auto brown=batch_landfill_site::color(s,.48F,.39F,.30F);
    const auto paper=batch_landfill_site::color(s,.67F,.67F,.62F);
    const Material mats[]={silver,blue,brown,paper};
    s.box(0,0,99,79,.05,.1,s.pavement());
    // 80 by 40 metre metal shed, gabled roof and clerestory strips.
    s.box(0,-17,80,40,.2,16,metal);
    for(int i=0;i<27;++i) s.box(-39+i*3.,3.04,.12,.12,.3,15.8,silver);
    s.box(0,3.1,76,.15,12,2,s.m.window);
    const auto roof=s.concrete();
    append_quad(s.mesh,s.x,s.z,s.r,{{{-40,s.g+16.2,-37},{0,s.g+20,-37},{0,s.g+20,3},{-40,s.g+16.2,3}}},roof,1,1);
    append_quad(s.mesh,s.x,s.z,s.r,{{{0,s.g+20,-37},{40,s.g+16.2,-37},{40,s.g+16.2,3},{0,s.g+20,3}}},roof,1,1);
    for(int k=0;k<4;++k) for(int row=0;row<2;++row) for(int col=0;col<3;++col) for(int layer=0;layer<2;++layer)
        s.box(-39+k*13.+col*2.1,14+row*2.1,2,2,.2+layer*2.,2,mats[k]);
    // Divided stock boxes, covered conveyor bridge, scale and vehicles.
    for(int i=0;i<4;++i) { double x=-35+i*9.; s.box(x,29,8,7,.2,2.5,s.concrete()); s.box(x,29,7,6,2.7,1,mats[i]); }
    s.box(17,17,4,25,6,3,metal); s.box(17,17,5,26,9,.4,s.concrete());
    for(double z:{8.,26.}) for(double x:{15.,19.}) s.box(x,z,.4,.4,.2,6,s.m.steel);
    s.building(40,29,10,8,4); s.box(22,32,22,7,.2,.2,s.concrete());
    s.box(4,30,4,3,.5,2,s.m.warning); s.box(5,30,1.5,2,2.5,2,s.m.warning); s.box(1,30,.4,3,.5,4,s.m.steel);
    s.box(25,22,8,3,1,2.6,s.m.white); s.box(30,22,2.5,3,1,2.3,s.m.body);
    for(double x:{22.,28.,31.}) for(double z:{20.2,23.8}) s.box(x,z,1,.5,.4,1,s.m.steel);
    for(int i=0;i<4;++i) s.tree(-42+i*28.,-38,501U+i);
    s.fence(100,80,20);
}
}
