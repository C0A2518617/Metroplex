#pragma once
namespace batch_incinerator_site {
inline void build(const batch_water_sites::Site& s) {
    using namespace batch_facility_props;
    const auto steel=tint(s,.62F,.66F,.66F),yellow=tint(s,.92F,.66F,.12F);
    const auto dark=tint(s,.19F,.23F,.24F),green=tint(s,.34F,.48F,.25F);
    surface_box(s,0,0,119,89,.05,.1,1385U);
    surface_box(s,0,2,115,78,.16,.07,1375U,4);
    surface_box(s,0,37,113,12,.24,.06,1374U,4);
    // Main boiler hall, panel joints and two continuous glazing bands.
    surface_box(s,8,-13,50,44,.23,28,1382U);
    surface_box(s,8,-13,50.4,44.4,28.23,.3,1421U);
    for(double y:{9.,20.}) {
        s.box(8,9.12,46,.16,y,2.1,s.m.window);
        s.box(33.12,-13,.16,40,y,2.1,s.m.window);
        s.box(8,-35.12,46,.16,y,2.1,s.m.window);
    }
    for(double x:{-6.,9.,24.}) {
        surface_box(s,x,-21,7,9,28.53,4,1421U);
        s.box(x,-16.4,6,.1,29.5,2,dark);
        s.box(x,-5,2.4,18,29,2.4,steel);
        s.box(x,3,3.5,3.5,28.53,4.5,steel);
    }
    // Receiving hall is a shell. The front has a true 14 x 9m opening,
    // floor at 2.6m and a pit below it, wholly inside the site foundation.
    const auto hall_first=s.mesh.vertices.size();
    surface_box(s,-31,-9,24,.6,.23,22,1382U);
    surface_box(s,-43,4,.6,26,.23,22,1382U);
    // A second loading opening on the east return exposes the pit from the
    // standard southeast camera as well as from the front approach.
    surface_box(s,-19,4,.6,26,14.5,7.73,1382U);
    surface_box(s,-19,-6,.6,6,.23,14.27,1382U);
    surface_box(s,-19,15.5,.6,3,.23,14.27,1382U);
    for(double x:{-40.5,-21.5}) surface_box(s,x,17,5,.65,.23,11.37,1382U);
    surface_box(s,-31,17,24,.65,11.6,10.63,1382U);
    gable(s,-31,4,25,27,22.23,28,1421U);
    // Raised unloading deck stops at the pit lip: no floor or front wall
    // covers the heap. Light concrete lining provides visible pit depth.
    surface_box(s,-31,14.5,23,5,.23,2.37,1371U);
    surface_box(s,-31,-7.7,22,.5,.23,5,1371U);
    for(double x:{-41.8,-20.2}) surface_box(s,x,1.8,.5,19,.23,4.5,1371U);
    waste_heap(s,-31,2,21,19,.26,6.6,1441U,7);
    s.box(-31,11.9,21,.25,2.6,.2,yellow);
    // Bridge crane on side rails; four taut wires and articulated yellow jaws
    // hang low enough to be visible through the receiving opening.
    for(double x:{-40.8,-21.2}) s.box(x,2,.4,21,16.7,.5,steel);
    s.box(-31,7,20.5,1.4,16.9,1,yellow);s.box(-31,7,3,3,16.3,.6,steel);
    for(double dx:{-.65,.65}) for(double dz:{-.65,.65}) s.box(-31+dx,7+dz,.065,.065,9.2,7.1,dark);
    s.cylinder(-31,7,1.05,8.7,.65,yellow,12);
    for(int jaw=0;jaw<4;++jaw) {
        const double a=jaw*1.57079632679;
        const auto first=s.mesh.vertices.size();
        append_box(s.mesh,s.x,s.z,s.r,1.1,0,.35,.45,s.g+7.15,1.9,yellow,0);
        // Angled lower fingers close toward the centre of the grab.
        const auto finger=s.mesh.vertices.size();s.box(0,0,.34,.45,0,1.6,yellow);
        batch_landfill_site::place_item(s,finger,.9,6.1,0,0,0,-.62);
        batch_landfill_site::place_item(s,first,-31,0,7,a,0,0);
    }
    // Bring the receiving shell ahead of the boiler hall so its side opening
    // is not occluded by the main building at a 45-degree approach.
    for(auto i=hall_first;i<s.mesh.vertices.size();++i) {
        s.mesh.vertices[i].position[0]-=static_cast<float>(9*std::sin(s.r));
        s.mesh.vertices[i].position[2]+=static_cast<float>(9*std::cos(s.r));
    }
    // Asphalt ramp rises 2.3m in 16m. Parapets follow its slope and posts
    // remain vertical, making its raised approach readable from the side.
    const auto road=surface(s,1374U,4);
    append_quad(s.mesh,s.x,s.z,s.r,{{{-38,s.g+.3,42},{-24,s.g+.3,42},{-24,s.g+2.6,26},{-38,s.g+2.6,26}}},road,3.5F,4.F);
    for(double x:{-38.3,-23.7}) {
        for(int i=0;i<=8;++i) {
            const double z=26+i*2.,y=2.6-i*2.3/8.;s.box(x,z,.12,.12,y,1.2,steel);
        }
        for(double lift:{.65,1.2}) append_quad(s.mesh,s.x,s.z,s.r,
            {{{x-.07,s.g+.3+lift,42},{x+.07,s.g+.3+lift,42},{x+.07,s.g+2.6+lift,26},{x-.07,s.g+2.6+lift,26}}},steel,1,1);
        append_quad(s.mesh,s.x,s.z,s.r,{{{x,s.g+.24,42},{x,s.g+.24,26},{x,s.g+2.6,26},{x,s.g+.3,42}}},surface(s,1371U),4,1);
    }
    // Eight white compactor trucks: two aligned up the ramp and six following
    // the front approach from the weighing station, all facing the hall route.
    for(int i=0;i<2;++i) {
        const double z=30+i*9.;const double road_y=.3+(42-z)*2.3/16.;
        const auto first=s.mesh.vertices.size();collection_truck(s,0,0);
        batch_landfill_site::place_item(s,first,-31,road_y-.25,z,-1.57079632679,0,std::atan(2.3/16.));
    }
    for(int i=0;i<6;++i) {
        const auto first=s.mesh.vertices.size();collection_truck(s,0,0);
        batch_landfill_site::place_item(s,first,-17+i*11.,.05,37,3.14159265359,0,0);
    }
    // Flue treatment, 90m stack exactly aligned with the existing emitter at
    // local (40,-28), top y=90.2. Smoke remains appended by the caller.
    surface_box(s,45,-17,16,15,.23,16,1382U);
    s.box(40,-28,8,8,.23,3,steel);
    s.cylinder(40,-28,2.2,.2,90,steel,24);
    for(double y:{30.,60.,86.}) s.cylinder(40,-28,2.24,y,.45,s.m.white,24);
    for(double z:{-22.,-17.,-12.}) {
        s.box(35,z,8,1.1,12,1.1,steel);s.box(38,z,1.1,1.1,.23,12,steel);
    }
    // Fly-ash silos with hopper bottoms and discharge legs.
    for(double z:{6.,18.}) {
        s.cylinder(46,z,3,3.4,10,steel,20);
        s.cylinder(46,z,1.3,2.1,1.3,steel,16);
        s.cylinder(46,z,3.15,13.4,.25,s.m.white,20);
        for(double dx:{-2.,2.}) for(double dz:{-2.,2.}) s.box(46+dx,z+dz,.2,.2,.23,3.2,steel);
        s.box(49.2,z,.25,.25,.23,13.4,yellow);
    }
    // Open ash bay, low enough to reveal its grey mound.
    surface_box(s,22,14,15,.4,.23,2,1371U);
    for(double x:{14.5,29.5}) surface_box(s,x,21,.4,14,.23,2,1371U);
    waste_heap(s,22,21,14,13,.24,2.7,1406U,3);
    for(double x:{-8.,0.,8.}) {
        s.cylinder(x,19,2,.23,6,s.m.white,16);
        s.cylinder(x,19,2.08,5.6,.35,steel,16);
    }
    // Pipe bridge and colour bands: select a single interior atlas stripe per
    // pipe instead of repeatedly wrapping the complete colour legend.
    for(double x:{-9.,10.,30.,39.}) {s.box(x,11,.3,.3,.23,6,steel);s.box(x,11,.3,4,6,.3,steel);}
    for(int n=0;n<3;++n) {
        const auto first=s.mesh.vertices.size();surface_box(s,15,10+n,48,.35,6.3,.35,1416U);
        for(auto i=first;i<s.mesh.vertices.size();++i) {
            s.mesh.vertices[i].road_coordinates[0]=.1F;
            s.mesh.vertices[i].road_coordinates[1]=.12F+static_cast<float>(n)*.25F;
        }
    }
    // Truck scale, glazed weigh office, planting strips and perimeter fence.
    surface_box(s,37,37,14,4,.3,.14,1371U);
    for(double z:{35.,39.}) s.box(37,z,14,.15,.44,.09,yellow);
    surface_box(s,51,29,8,6,.23,4,1382U);
    s.box(51,32.08,6,.12,1.5,1.5,s.m.window);
    surface_box(s,51,29,8.5,6.5,4.23,.2,1421U);
    for(double x:{-55.,55.}) s.box(x,-13,3,51,.24,.25,green);
    for(int i=0;i<5;++i) s.tree(-54,-32+i*12.,301U+i);
    lights(s,-51,33);lights(s,54,34);s.fence(120,90,16);
    finish_waste_palette(s);
}
}
