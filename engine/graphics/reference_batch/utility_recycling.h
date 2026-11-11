#pragma once
namespace batch_recycling_site {
inline void build(const batch_water_sites::Site& s) {
    using namespace batch_facility_props;
    const auto steel=tint(s,.58F,.63F,.64F),green=tint(s,.16F,.53F,.28F);
    const auto dark=tint(s,.18F,.22F,.24F),yellow=tint(s,.89F,.65F,.13F);
    surface_box(s,0,0,99,79,.05,.14,1375U,4);
    // Rear sorting shed: separate walls, lintels and columns leave three real
    // 10 x 7m openings. No opaque mass exists behind the visible sorting line.
    surface_box(s,-6,-35.5,78,.5,.2,11.8,1421U);
    for(double x:{-45.,33.}) surface_box(s,x,-23,.5,25,.2,11.8,1421U);
    surface_box(s,-6,-10.5,78,.5,7.2,4.8,1421U);
    for(double x:{-44.,-32.,-20.,-8.,4.,16.,32.}) surface_box(s,x,-10.5,1,1,.2,7,1371U);
    for(double x:{-26.,-2.,22.}) {
        // Raised roller shutters and steel opening jambs.
        surface_box(s,x,-10.15,10,.4,6.3,.9,1421U);
        for(double dx:{-5.2,5.2}) s.box(x+dx,-10.15,.22,.35,.2,7,steel);
    }
    gable(s,-6,-23,80,27,12,16,1421U);
    s.box(-6,-10.2,75,.12,9.1,1.5,s.m.window);
    s.box(33.3,-23,.12,22,8.7,1.5,s.m.window);
    for(double x:{-25.,12.}) {
        surface_box(s,x,-23,7,10,14.2,3,1421U);
        s.box(x,-17.95,6,.1,15,1.2,dark);
        surface_box(s,x,-23,8,11,17.2,.22,1421U);
    }
    // Two exposed belts, transfer boxes and visible loads in the shed mouths.
    for(double z:{-13.,-22.}) {
        s.box(-9,z,62,2.1,1.8,.35,steel);s.box(-9,z,61,1.7,2.15,.08,dark);
        for(int i=0;i<12;++i) {
            const double x=-37+i*5.;s.box(x,z,1.5,1.25,2.25,.7,i%2?green:yellow);
            for(double dz:{-1.,1.}) s.box(x,z+dz,.15,.15,.2,1.6,steel);
        }
    }
    for(double x:{-34.,-10.,14.}) bale_wall(s,x,-30,8,3,.2,3,1439U);
    // Large blank white sign; three green arrowheads constructed from short
    // box strips preserve the triangular recycling symbol at gameplay distance.
    s.box(22,-9.98,11,.22,7.6,4,s.m.white);
    for(int arrow=0;arrow<3;++arrow) {
        const double a=arrow*2.09439510239;
        for(int row=0;row<7;++row) {
            const double yy=1.35-row*.22;
            const double width=.18+row*.29;
            const auto first=s.mesh.vertices.size();
            s.box(0,0,width,.10,yy,.23,green);
            batch_landfill_site::place_item(s,first,22,9,-9.8,0,0,a);
        }
    }
    // Four 12 x 4 x 4m continuous walls: texture carries forty bales per face.
    for(int k=0;k<4;++k) bale_wall(s,-36+k*20.,-3,12,4,.22,4,1437U+k);
    // Two stepped, partly collapsed stacks; a handful of displaced end bales
    // changes the silhouette without rebuilding hundreds of individual blocks.
    for(int k=0;k<2;++k) {
        const double x=-35+k*20.;
        bale_wall(s,x,4,10,4,.22,2,1438U+k);
        bale_wall(s,x-1,4,7.2,3,2.22,1,1438U+k);
        for(int j=0;j<3;++j) {
            const auto first=s.mesh.vertices.size();bale_wall(s,0,0,1.2,1,0,1,1438U+k);
            batch_landfill_site::place_item(s,first,x+4+j*.8,.35,6.3+j*.45,.25*j,0,.12*j);
        }
    }
    // Open-front stock bunkers: four material-specific smooth heaps dominate
    // the foreground. Their skirts retain fine waste, never brown soil.
    const unsigned ids[]={1434U,1435U,1436U,1428U};
    for(int k=0;k<4;++k) {
        const double x=-36+k*20.;
        surface_box(s,x,11,17,.5,.2,3,1371U);
        for(double dx:{-8.5,8.5}) surface_box(s,x+dx,19,.5,16,.2,3,1371U);
        waste_heap(s,x,19,16,15,.22,k==1?5.8:4.8,ids[k],k,k==3);
        s.box(x,10.65,3,.12,3.4,.75,k==1?green:yellow);
    }
    // Additional unsorted delivery spilling beside the transfer hopper.
    waste_heap(s,39,5,12,11,.22,3.5,1428U,5,true);
    for(int layer=0;layer<3;++layer) for(int col=0;col<2;++col)
        surface_box(s,38+col*6.2,-29,6,2.4,.22+layer*2.6,2.6,1424U);
    // Feed hopper, tapered lower throat, dust collector and duct to the shed.
    s.box(39,-7,5,4,3.8,2,yellow);s.box(39,-7,2,2,2.3,1.5,steel);
    for(double dx:{-2.,2.}) for(double dz:{-1.5,1.5}) s.box(39+dx,-7+dz,.2,.2,.2,3.6,steel);
    for(double x:{37.,42.}) {
        s.cylinder(x,-18,1.5,.4,8,steel,16);s.box(x,-18,2.5,2.5,8.4,.4,steel);
        s.box(x,-13, .5,10,7.2,.5,steel);
    }
    // Forklift and wheel loader in the clear working aisle.
    s.box(-5,5,3,2,.7,1.2,yellow);s.box(-5.6,5,1.5,1.8,1.9,1.8,s.m.window);
    for(double dz:{-.8,.8}) {
        s.box(-2.9,5+dz,.16,.18,.3,3.8,steel);s.box(-1.8,5+dz,2.1,.18,.35,.18,steel);
    }
    for(double x:{-6.,-3.9}) for(double z:{3.9,6.1}) batch_landfill_site::wheel(s,x,z,.4,.3);
    s.box(18,5,4.8,2.6,.8,1.2,yellow);s.box(17,5,1.8,2.4,2,2.2,s.m.window);
    for(double z:{3.6,6.4}) {
        for(double x:{16.,20.}) batch_landfill_site::wheel(s,x,z,.75,.45);
        s.box(22,z,4,.3,1.2,.35,yellow);
    }
    s.box(24,5,1.6,3.5,.3,.3,steel);s.box(24.7,5,.18,3.5,.3,1.2,steel);
    // A row on the front access aisle, kept separate from the stockpile mouths.
    for(int i=0;i<6;++i) collection_truck(s,-39+i*12.,33);
    lights(s,-47,28);lights(s,46,28);lights(s,29,-7);
    s.fence(100,80,20);
    finish_waste_palette(s);
}
}
