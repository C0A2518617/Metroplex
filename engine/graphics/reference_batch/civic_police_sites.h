#pragma once

namespace batch_civic {

void police_box(const Site& s) {
    // Retain the reviewed two-storey shell and parked bicycles.
    batch_civic_police_small::append(s.mesh,s.f,s.ground,s.preview,s.valid);
    s.ground_patch({1.64,-4.25,3.08,3.47},sidewalk,.230);
    for (int step=0;step<5;++step)
        s.ground_patch({1.66,-5.70+step*.55,.30,.35},amber,.253);
    // A chamfered steel hood picks up the visual corner facing the sidewalk.
    const std::array<LocalPoint,6> canopy{{
        {-2.40,3.18,-2.57},{-2.40,3.18,-3.68},{-1.83,3.18,-4.24},
        {2.43,3.18,-4.24},{3.20,3.18,-3.47},{3.20,3.18,-2.57}}};
    s.quad({canopy[0],canopy[5],canopy[4],canopy[1]},blue,1,1);
    s.quad({canopy[1],canopy[4],canopy[3],canopy[2]},blue,1,1);
    for (std::size_t i=0;i<canopy.size();++i) {
        auto a=canopy[i],b=canopy[(i+1)%canopy.size()];
        auto lower_a=a,lower_b=b;
        lower_a[1]-=.15; lower_b[1]-=.15;
        s.quad({lower_a,lower_b,b,a},blue,1,1);
    }
    s.box(2.43,-4.11,.10,.09,.19,2.84,metal);
    s.box(2.1,-3.,.52,.50,3.18,.07,metal);
    s.pole(2.1,-3.0,3.25,.27,.18,red);
    s.sign(0,-2.67,3.41,2.79,.54,83U);
    s.ribbon(1.30,4.63,1.85,1.31,1.47,false,1,0,6,privacy);
    s.ribbon(1.10,4.63,2.12,4.30,1.42,false,1,1,5,privacy);
    s.ribbon(1.30,4.02,2.39,4.30,1.42,true,1,1,7);
    s.box(2.80,4.68,1.23,.17,.19,2.24,metal);
    s.equipment(.40,5.14,.19);
}

void police_gate(const Site& s,double x,double front,double width,double through) {
    s.path(x,front,through,width,asphalt);
    for (double side : {-1.,1.})
        s.box(x+side*width*.53,front+.20,.42,.54,.19,1.74,stone);
    s.box(x+width*.53,front+.20,.22,.25,1.93,.16,red);
    s.ground_patch({x,front+1.5,width-.23,.12},white,.252);
    s.box(x-width*.34,front+1.9,.30,.34,.19,1.18,metal);
    s.box(x-width*.34+.78,front+1.9,1.56,.11,1.31,.095,white);
    for (int stripe=0;stripe<3;++stripe)
        s.box(x-width*.34+.41+stripe*.47,front+1.84,.14,.04,1.31,.095,red);
}

void patrol_garage(const Site& s,Rect garage,unsigned bays) {
    s.box(garage,.19,3.17,panel);
    s.roof_details(garage,3.36,panel);
    const auto span=garage.width/bays;
    for (unsigned i=0;i<bays;++i) {
        const auto x=garage.left()+(i+.5)*span;
        s.shutters(x,garage.front()-.07,span-.50,2.82,.31);
        s.ground_patch({x,garage.front()-.62,span-.68,.10},white,.252);
    }
}

void police_station(const Site& s) {
    const Rect office{-5.,3.35,23.55,13.3};
    s.box({office.x,office.z,office.width+.18,office.depth+.18},.19,.58,stone);
    s.wing(office,4,3.03,.77,tile,3.55,false);
    s.roof_details(office,12.89,stone);
    for (double x : {-14.75,-9.50,-4.25,1.00,6.25})
        s.box(x,office.front()-.08,.24,.34,3.55,9.42,stone);
    const Rect lobby{2.1,-4.22,8.72,4.6};
    s.box(lobby,.19,3.47,stone);
    s.roof_details(lobby,3.66,blue);
    s.ribbon(2.4,lobby.front(),6.72,.40,2.41,false,-1,0,4);
    s.entry(2.75,lobby.front()-.04,3.45,2.9,blue);
    s.sign(2.75,lobby.front()-.17,3.39,4.20,.69,84U);
    s.path(2.75,-15.99,lobby.front()-.06,4.6);
    s.ground_patch({-10.55,-8.45,15.3,13.65},asphalt);
    s.bay_lines(-17.7,-10.18,4,3.25,5.9);
    police_gate(s,14.05,-15.8,8.22,12.1);
    s.edge(-12.6,-3.4,19.8,1.7,true);
    s.edge(-10.,7.8,15.74,1.72);
    patrol_garage(s,{1.65,12.83,19.6,4.75},4);
    s.ground_patch({8.23,8.6,17.7,2.25},asphalt);
    s.box(8.63,-2.06,2.70,2.6,.19,2.24,stone);
    s.roof_details({8.63,-2.06,2.81,2.71},2.43,blue);
    s.ribbon(8.63,-3.38,1.45,1.0,.97,false,-1,0,7);
    s.tree(-15.8,12.8,1.45);
    s.tree(7.1,-11.86,1.21);
    s.lamp(12.35,-8.0);
}

void police_headquarters(const Site& s) {
    const Rect admin{6.80,10.9,46.5,21.0};
    s.wing(admin,7,3.30,.19,panel,5.25,false);
    s.roof_details(admin,23.29,stone);
    for (const double face : {admin.front()-.055,admin.back()+.055})
        for (int i=0;i<9;++i)
            s.box(admin.left()+1.08+i*5.54,face,.31,.30,2.58,20.74,stone);
    const Rect lobby{-14.6,-6.14,26.65,14.42};
    s.wing(lobby,2,3.29,.19,tile,4.1,false);
    s.roof_details(lobby,6.77,stone);
    s.ribbon(-13.1,lobby.front()-.045,12.3,.50,2.41,false,-1,0,1);
    s.entry(-13.1,lobby.front(),6.85,4.3,blue);
    s.sign(-13.1,lobby.front()-.17,4.18,6.90,1.10,84U);
    s.path(-13.1,-29.99,lobby.front()-.03,7.8);
    s.ground_patch({4.4,-12.36,13.4,13.6},sidewalk);
    s.box(-6.1,-23.38,4.6,1.78,.19,.34,stone);
    s.box(-6.1,-23.38,4.21,1.39,.52,.07,grass);
    s.box(-31.5,-9.65,3.95,10.6,.19,.32,stone);
    s.box(-31.5,-9.65,3.6,10.25,.50,.07,grass);
    s.tree(-31.5,-10.5,1.8);
    s.tree(-6.14,-23.3,1.6);
    s.bench(-6.12,-24.68);
    police_gate(s,35.08,-29.8,7.0,26.1);
    s.edge(-23.0,27.5,39.73,2.1,true);
    s.ground_patch({3.05,24.49,59.2,9.8},asphalt);
    patrol_garage(s,{-27.4,20.5,20.0,7.9},4);
    s.ground_patch({-27.4,14.0,20.0,5.2},asphalt);
    s.bay_lines(-34.9,10.1,4,3.65);
    s.box(30.8,-18.8,3.60,3.52,.19,2.61,stone);
    s.roof_details({30.8,-18.8,3.73,3.65},2.8,blue);
    s.ribbon(30.8,-20.57,2.38,1.03,1.25,false,-1,0,4);
    s.pole(20.2,16.3,23.46,4.95,.07,metal);
    for (double y : {25.5,26.8,27.5}) {
        s.box(20.2,16.3,2.40,.08,y,.075,metal);
        s.box(20.2,16.3,.08,1.86,y,.075,metal);
    }
    s.lamp(32.2,22.65,5.5);
    s.lamp(-31.6,-25.9,5.1);
}

}
