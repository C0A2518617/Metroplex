#pragma once

namespace batch_civic {

void fire_engine(const Site& s,double x,double z,bool ladder) {
    const double length=ladder ? 7.5 : 6.15;
    const auto cab_z=z-length*.5+1.26;
    s.box(x,z,2.35,length,.71,.31,dark);
    s.box(x,cab_z,2.35,2.40,.96,1.72,red);
    s.box(x,cab_z-1.22,2.10,.12,1.80,.71,glass);
    for (double side : {-1.,1.}) {
        s.box(x+side*1.19,cab_z+.04,.055,1.74,1.80,.67,glass);
        s.box(x+side*1.37,cab_z-.78,.34,.07,1.92,.063,metal);
        s.box(x+side*1.54,cab_z-.78,.09,.16,1.81,.27,metal);
        for (double axle : {-1.91,1.83}) {
            s.box(x+side*1.08,z+axle,.28,.76,.192,.74,dark);
            s.box(x+side*1.25,z+axle,.06,.43,.34,.45,metal);
        }
    }
    s.box(x,z+1.31,2.34,length-2.68,1.02,1.79,red);
    for (double side : {-1.,1.}) {
        s.box(x+side*1.177,z+1.05,.03,length-3.36,1.31,1.14,metal);
        s.box(x+side*1.196,z+1.05,.03,length-3.36,1.90,.07,white);
        s.box(x+side*.82,cab_z-1.23,.37,.05,1.10,.23,white);
    }
    s.box(x,cab_z-1.24,2.43,.15,.80,.19,white);
    s.box(x,cab_z+.13,1.58,.26,2.68,.16,red);
    if (ladder) {
        s.box(x,z+.92,.66,3.6,2.81,.31,metal);
        for (double side : {-1.,1.})
            s.box(x+side*.38,z-.06,.08,5.85,3.12,.09,white);
        for (int i=0;i<10;++i)
            s.box(x,z-2.76+i*.58,.76,.045,3.12,.05,white);
    }
}

void fire_garage(const Site& s,double x,double z,unsigned bays,double span,
    double depth,bool ladder) {
    constexpr double floor=.19,clearance=4.15;
    const auto width=bays*span+.4;
    const Rect garage{x,z,width,depth};
    s.ground_patch(garage,concrete);
    s.box(x,garage.back()-.12,width,.24,floor,clearance,dark);
    for (double edge : {garage.left()+.13,garage.right()-.13})
        s.box(edge,z,.26,depth,floor,clearance,concrete);
    s.box(garage,clearance,.31,stone);
    for (unsigned i=0;i<=bays;++i)
        s.box(x+(static_cast<double>(i)-bays*.5)*span,garage.front()+.18,.4,.4,floor,clearance,stone);
    for (unsigned i=0;i<bays;++i) {
        const auto bx=x+(i+.5-bays*.5)*span;
        const double opening=(i==0 || (ladder && i==bays-1)) ? 3.66 : clearance;
        s.shutters(bx,garage.front()-.02,span-.63,clearance,opening);
        s.box(bx,garage.front()-.10,span-.26,.15,4.44,.20,red);
        for (double offset : {-1.30,1.30})
            s.ground_patch({bx+offset,garage.front()-1.0,.12,2.0},white,.254);
        if (i==0 || i==bays-1) fire_engine(s,bx,z+.17,ladder && i==bays-1);
        else {
            s.box(bx-.90,garage.back()-.42,.67,.44,.19,1.56,blue);
            s.box(bx+.17,garage.back()-.42,1.25,.44,.19,.68,metal);
        }
    }
    // Side doors are small personnel openings, visually distinct from the
    // appliance bays. Roof vents and rainwater pipes also read from the rear.
    s.box(garage.right()+.026,z+.83,.10,1.14,.19,2.13,metal);
    for (double edge : {garage.left()-.12,garage.right()+.12})
        s.pole(edge,garage.back()-.18,.19,4.31,.055,metal);
}

void hose_tower(const Site& s,double x,double z,double height,bool drills) {
    const Rect tower{x,z,drills ? 7.2 : 3.25,drills ? 6.6 : 3.12};
    s.box(tower,.19,height,concrete);
    s.roof_details(tower,height+.19,stone);
    for (double y=2.75;y<height-2.;y+=3.05) {
        const double face=tower.front()-.035;
        s.box(x-.68,face,1.40,.10,y,2.03,dark);
        if (drills) {
            s.box(x-.68,face-.57,2.52,1.13,y-.11,.13,stone);
            for (double edge : {x-1.78,x+.42})
                s.box(edge,face-1.06,.052,.06,y,1.1,metal);
            s.box(x-.68,face-1.06,2.25,.05,y+1.04,.055,metal);
        } else {
            for (int i=0;i<5;++i)
                s.box(x-.68,face-.056,1.34,.03,y+.18+i*.33,.077,metal);
        }
    }
    // Alternating exterior stair flights end at small landings on the tower.
    const double sx=tower.right()+.70;
    for (int flight=0;flight<(drills ? 7 : 3);++flight) {
        const double level=.20+flight*1.52;
        const double direction=flight%2==0 ? 1. : -1.;
        const double reach=drills ? 2.88 : 2.35;
        for (int step=0;step<10;++step) {
            const double sz=z+direction*(-reach*.5+(step+.5)*reach/10);
            s.box(sx,sz,1.02,reach/10+.025,level+.152*step,.08,metal);
        }
        s.box(sx,z+direction*(reach*.5+.36),1.20,.74,level+1.52,.13,metal);
        const double top=level+1.52;
        s.quad({{{sx+.51,level+.98,z-direction*reach*.5},{sx+.51,top+.98,z+direction*reach*.5},
                 {sx+.51,top+1.04,z+direction*reach*.5},{sx+.51,level+1.04,z-direction*reach*.5}}},
            metal,1,1);
        s.box(sx+.54,z-direction*reach*.5,.055,.06,level,1.0,metal);
        s.box(sx+.54,z+direction*reach*.5,.055,.06,top,1.0,metal);
    }
}

void fire_substation(const Site& s) {
    s.ground_patch({-3.6,-4.7,13.,10.6},asphalt);
    fire_garage(s,-3.8,3.25,2,4.7,9.9,false);
    const Rect quarters{5.92,3.78,9.38,10.2};
    s.wing(quarters,2,3.06,.19,panel,4.0,false);
    s.roof_details(quarters,6.31,panel);
    s.entry(5.35,quarters.front(),1.95,1.48);
    s.sign(5.35,quarters.front()-.15,3.46,3.1,.66,82U);
    s.path(5.35,-9.99,quarters.front()-.04,2.65);
    s.box(10.97,5.0,1.3,4.65,.19,2.55,tile);
    s.box(10.99,4.95,1.39,4.80,2.74,.12,roof);
    s.shutters(10.99,2.65,1.04,2.23,.32);
    s.ground_patch({10.94,.38,2.18,3.45},concrete);
    s.ground_patch({10.94,-.86,1.94,.19},metal,.249);
    s.pole(11.86,1.7,.19,.74,.08,red);
    s.edge(-9.6,8.9,12.32,1.14,true);
    s.tree(-10.75,7.4,1.12);
}

void fire_station(const Site& s) {
    s.ground_patch({-5.,-7.25,31.8,20.48},asphalt);
    fire_garage(s,-5.6,1.04,4,5.05,11.2,true);
    const Rect staff{-5.6,1.3,20.57,10.42};
    s.wing(staff,1,3.14,4.46,concrete,3.5);
    s.roof_details(staff,7.60,stone);
    const Rect office{10.52,2.25,11.8,13.35};
    s.wing(office,2,3.43,.19,tile,3.65,false);
    s.roof_details(office,7.05,tile);
    s.entry(11.15,office.front(),3.35,2.55);
    s.sign(11.15,office.front()-.15,3.63,4.22,.77,82U);
    s.path(11.15,-17.49,office.front()-.13,4.22);
    s.ground_patch({-3.2,11.8,29.5,10.25},asphalt);
    hose_tower(s,13.8,12.72,11.9,false);
    s.box(-4.7,15.2,11.9,.27,.19,2.4,concrete);
    s.box(-4.7,15.04,3.5,.12,.77,1.42,stone);
    s.ground_patch({-3.8,12.3,14.1,.19},metal,.249);
    s.bench(16.4,-10.2);
    s.tree(18.9,-11.1,1.35);
    s.tree(-19.1,13.9,1.4);
    s.lamp(-18.,-8.15);
}

void fire_headquarters(const Site& s) {
    s.ground_patch({-12.45,-12.49,38.7,24.96},asphalt);
    fire_garage(s,-13.1,.12,5,4.86,13.4,true);
    const Rect staff{-13.1,.17,24.7,13.05};
    s.wing(staff,2,3.35,4.46,panel,3.38);
    s.roof_details(staff,11.16,stone);
    const Rect command{12.4,1.45,26.5,16.4};
    s.wing(command,3,3.43,.19,tile,4.24,false);
    s.roof_details(command,10.48,tile);
    const Rect return_wing{20.1,16.40,11.1,13.5};
    s.wing(return_wing,2,3.39,.19,concrete,4.20);
    s.roof_details(return_wing,6.97,stone);
    s.entry(12.8,command.front(),5.24,3.9);
    s.sign(12.8,command.front()-.16,4.16,4.9,.95,82U);
    s.path(12.8,-24.99,command.front()-.05,6.30);
    s.ground_patch({-8.6,15.0,47.3,16.2},asphalt);
    hose_tower(s,-22.45,17.3,19.6,true);
    for (double z : {11.25,20.32}) s.ground_patch({-6.05,z,17.7,.115},white,.247);
    for (double x : {-14.85,2.75}) s.ground_patch({x,15.79,.115,9.2},white,.247);
    s.box(7.2,17.0,4.6,5.5,.19,2.44,stone);
    s.box(7.2,17.0,4.81,5.71,2.63,.15,roof);
    s.lamp(2.6,19.25,5.5);
    s.lamp(-31.4,8.5,5.5);
    s.tree(24.8,-14.4,1.65);
    s.tree(29.35,18.1,1.55);
}

}
