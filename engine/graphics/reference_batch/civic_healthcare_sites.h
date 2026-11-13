#pragma once

namespace batch_civic {

void ambulance(const Site& s,double x,double z) {
    s.box(x,z,1.97,5.14,.72,.35,dark);
    s.box(x,z+.07,1.95,4.93,.97,1.58,white);
    s.box(x,z+.62,1.98,3.65,2.55,.31,white);
    s.box(x,z-2.39,1.77,.055,1.56,.63,glass);
    s.box(x,z-2.44,1.92,.18,.76,.15,metal);
    for (double side : {-1.,1.}) {
        s.box(x+side*.986,z-1.72,.036,.98,1.58,.59,glass);
        s.box(x+side*.986,z+.18,.036,1.60,1.64,.61,privacy);
        s.box(x+side*.986,z+.15,.039,4.39,1.22,.12,red);
        for (double axle : {-1.52,1.49}) {
            s.box(x+side*.91,z+axle,.24,.63,.191,.65,dark);
            s.box(x+side*1.04,z+axle,.05,.33,.33,.35,metal);
        }
        s.box(x+side*.65,z+2.552,.44,.028,1.72,.59,privacy);
    }
    s.box(x,z-1.81,1.57,.24,2.62,.18,red);
    s.box(x,z+2.22,1.50,.21,2.82,.15,red);
}

void clinic(const Site& s) {
    const Rect clinic_body{-1.65,3.26,17.9,12.7};
    s.wing(clinic_body,2,2.91,.19,tile,3.53,false);
    s.roof_details(clinic_body,6.01,stone);
    s.box(-6.14,clinic_body.front()-.02,4.58,.08,.19,2.84,wood);
    for (int i=0;i<10;++i)
        s.box(-8.24+i*.46,clinic_body.front()-.09,.055,.072,.23,2.66,metal);
    const Rect lobby{1.35,-3.96,9.3,1.94};
    s.box(lobby,.19,2.92,concrete);
    s.ribbon(1.29,lobby.front()-.02,8.75,.58,1.93,false,-1,0,1,privacy);
    s.sliding_entry(-.76,lobby.front()-.05,2.91,2.27,teal);
    s.sign(-.76,lobby.front()-.14,3.41,4.0,.74,85U);
    s.path(-.76,-10.99,lobby.front()-.03,3.4);
    for (int i=0;i<5;++i)
        s.ground_patch({-.76,-10.7+i*.59,.30,.34},amber,.251);
    s.bench(3.92,-5.59);
    s.ground_patch({10.5,-2.1,6.25,16.45},asphalt);
    s.bay_lines(7.62,-6.75,2,2.8,5.53);
    s.ribbon(2.72,clinic_body.right()+.03,2.93,.95,1.33,true,1,0,5,privacy);
    s.ribbon(6.13,clinic_body.right()+.03,2.94,.95,1.33,true,1,0,7,privacy);
    s.box(5.27,clinic_body.back()+.045,1.21,.16,.19,2.24,metal);
    s.equipment(10.8,8.2,.193);
    s.edge(1.45,10.18,13.7,1.20,true);
    s.tree(-11.87,-6.15,1.14);
}

void patient_canopy(const Site& s,double x,double front,double width,double depth) {
    const double tip=front-depth;
    s.box(x,(front+tip)*.5,width,depth,3.89,.35,stone);
    s.box(x,tip+.075,width,.15,3.94,.44,panel);
    for (const double side : {-1.,1.}) {
        s.box(x+side*(width*.5-.62),tip+.53,.31,.42,.19,3.70,stone);
        s.box(x+side*(width*.5-.62),tip+.53,.55,.58,.19,.34,stone);
    }
    for (double offset : {-width*.27,0.,width*.27})
        s.box(x+offset,tip+.98,1.37,.29,3.84,.055,white);
    s.ribbon(x,front-.09,width*.52,.29,2.95,false,-1,0,4);
    s.ground_patch({x,front-.87,width,1.74},sidewalk,.235);
}

void emergency_side(const Site& s,double x,double face,double width,double reach) {
    const double tip=face-reach;
    s.path(x,tip-4.9,face,width+3.0,asphalt);
    s.box(x,(tip+face)*.5,width,reach,3.79,.32,teal);
    for (double side : {-1.,1.}) {
        s.box(x+side*(width*.5-.37),tip+.43,.22,.28,.19,3.59,stone);
        s.ground_patch({x+side*1.55,(tip+face)*.5,.112,reach-.20},white,.251);
    }
    s.ribbon(x,face-.07,width*.60,.22,2.79,false,-1,0,6);
    s.box(x,tip+.12,2.9,.25,4.11,.65,white);
    s.box(x,tip-.02,.41,.055,4.18,.48,red);
    s.box(x,tip-.021,.78,.055,4.36,.13,red);
    ambulance(s,x,tip+2.75);
}

void service_dock(const Site& s,Rect dock) {
    s.box(dock,.19,3.86,panel);
    s.box(dock,4.05,.16,roof);
    for (double offset : {-dock.width*.25,dock.width*.25}) {
        s.shutters(dock.x+offset,dock.front()-.045,dock.width*.37,3.30,.3);
        s.ground_patch({dock.x+offset,dock.front()-1.85,dock.width*.39,3.61},asphalt);
    }
    s.equipment(dock.x,dock.z,4.21);
}

void hospital(const Site& s) {
    const Rect ward{-6.5,9.42,64.,23.8};
    s.wing(ward,5,3.18,.19,panel,4.7);
    s.roof_details(ward,16.09,stone);
    const Rect outpatient{-9.95,-9.91,46.7,15.65};
    s.wing(outpatient,2,3.24,.19,tile,5.0,false);
    s.roof_details(outpatient,6.67,stone);
    for (double x : {-25.1,-18.0,-2.0,5.15,12.4})
        s.ribbon(x,outpatient.front()-.03,4.72,.47,2.67,false,-1,0,3);
    patient_canopy(s,-10.4,outpatient.front(),17.4,6.1);
    s.sign(-10.4,outpatient.front()-.17,4.28,6.53,1.05,86U);
    s.path(-10.4,-34.99,outpatient.front()-.08,4.6);
    s.ground_patch({-14.32,-27.01,41.7,6.83},asphalt);
    for (int stripe=0;stripe<5;++stripe)
        s.ground_patch({-11.63+stripe*.62,-27.04,.33,5.98},white,.253);
    const Rect urgent{26.9,-8.55,19.8,14.4};
    s.wing(urgent,1,4.14,.19,stone,5.2,false);
    s.roof_details(urgent,4.33,teal);
    s.path(26.55,-34.99,urgent.front(),9.15,asphalt);
    emergency_side(s,26.55,urgent.front(),7.3,6.02);
    service_dock(s,{33.15,27.05,17.8,9.8});
    s.path(40.64,-34.95,28.,6.92,asphalt);
    s.ground_patch({11.7,27.04,26.0,10.8},asphalt);
    s.bay_lines(.4,26.6,6,3.35);
    s.edge(-29.,31.9,44.08,1.41,true);
    s.equipment(-33.1,27.8,.19);
    s.equipment(-29.6,27.8,.19);
    s.tree(-38.5,-21.3,1.83);
    s.tree(7.3,-24.2,1.68);
    s.tree(-39.3,22.2,1.80);
    s.bench(5.2,-22.2);
}

void major_hospital(const Site& s) {
    const Rect base{-3.1,-.95,108.,33.1};
    s.wing(base,2,3.84,.19,tile,5.4,false);
    s.roof_details(base,7.87,stone);
    const Rect west{-38.1,13.05,41.6,24.8};
    const Rect east{35.15,18.55,36.5,29.4};
    s.wing(west,7,3.26,7.87,panel,5.6);
    s.roof_details(west,30.69,stone);
    s.wing(east,5,3.26,7.87,panel,5.1);
    s.roof_details(east,24.17,stone);
    // Lower structural supports close the setback under both inpatient wings.
    s.box(west,.19,7.68,concrete);
    s.box(east,.19,7.68,concrete);
    s.wing({7.1,14.86,17.15,4.86},2,3.22,.19,stone,4.5);
    s.roof_details({7.1,14.86,17.15,4.86},6.63,stone);
    s.ground_patch({-11.0,30.3,33.0,26.1},grass);
    s.path(-10.9,19.0,42.5,3.65);
    s.ground_patch({-10.9,34.2,25.2,2.8},sidewalk,.238);
    s.bench(-18.3,32.9);
    s.bench(-2.3,32.9);
    s.tree(-23.,25.,2.10);
    s.tree(-1.3,37.,1.94);
    s.tree(5.65,23.2,1.8);
    const Rect entrance_lobby{-19.6,-21.64,32.6,8.35};
    s.box(entrance_lobby,.19,5.81,stone);
    s.box(-19.6,-17.66,17.1,.47,.19,4.35,stone);
    s.roof_details(entrance_lobby,6.,teal);
    for (double x : {-32.2,-24.9,-14.3,-6.9})
        s.ribbon(x,entrance_lobby.front()-.035,5.75,.58,3.13,false,-1,0,4);
    patient_canopy(s,-19.6,entrance_lobby.front(),24.5,10.8);
    s.sign(-19.6,entrance_lobby.front()-.17,4.46,8.0,1.30,86U);
    s.path(-19.6,-54.99,entrance_lobby.front()-.04,6.3);
    s.ground_patch({-25.05,-42.5,66.9,10.0},asphalt);
    for (int stripe=0;stripe<7;++stripe)
        s.ground_patch({-22.0+stripe*.78,-42.5,.42,8.0},white,.254);
    const Rect emergency{34.36,-24.25,34.,13.46};
    s.wing(emergency,2,3.20,.19,concrete,5.11,false);
    s.roof_details(emergency,6.59,teal);
    s.ground_patch({37.40,-41.80,28.10,25.99},asphalt);
    emergency_side(s,28.3,emergency.front(),8.2,8.2);
    emergency_side(s,42.1,emergency.front(),8.2,8.2);
    service_dock(s,{46.2,44.5,35.8,12.1});
    s.path(68.,-54.98,49.,9.34,asphalt);
    s.ground_patch({44.25,34.8,40.,7.7},asphalt);
    for (double x : {14.6,18.25,21.9}) s.equipment(x,47.5,.19);
    s.box(-25.,48.,12.4,5.6,.19,3.17,stone);
    s.box(-25.,48.,12.6,5.8,3.36,.19,roof);
    s.edge(-49.,47.,72.85,1.65,true);
    s.lamp(-33.9,-40.1,6.2);
    s.lamp(14.4,-46.8,6.2);
    s.lamp(56.,39.2,6.2);
}

}
