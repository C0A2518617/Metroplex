#pragma once

namespace batch_civic {

void gym(const Site& s,Rect hall,double height) {
    s.box(hall,.19,height,concrete);
    const auto first=s.mesh.vertices.size();
    append_gabled_roof(s.mesh,s.f.x,s.f.z,s.f.rotation,hall.x,hall.z,
        hall.width+.72,hall.depth+.72,s.ground+height+.19,s.ground+height+2.05,
        s.color(pitched_roof),pitched_roof.material);
    s.texture_since(first,1378U);
    for (const double sign : {-1.,1.}) {
        for (int bay=0;bay<5;++bay) {
            const double z=hall.front()+(bay+.5)*hall.depth/5;
            s.box(hall.x+sign*(hall.width*.5+.05),z,.20,.24,.19,height,stone);
            s.ribbon(z+hall.depth/10,hall.x+sign*(hall.width*.5+.06),
                hall.depth*.104,height-1.25,.69,true,sign,0,static_cast<unsigned>(bay),privacy);
        }
    }
    s.entry(hall.x,hall.front(),3.2,2.45,teal);
    s.ribbon(hall.x,hall.back()+.025,hall.width*.63,height-1.70,1.1,false,1,0,7,privacy);
    for (double x : {hall.left()+.45,hall.right()-.45})
        s.pole(x,hall.back()+.16,.19,height,.058,metal);
}

void walkway(const Site& s,double from,double to,double z) {
    if (to<=from) return;
    s.ground_patch({(from+to)*.5,z,to-from,2.55},sidewalk,.236);
    s.box((from+to)*.5,z,to-from,2.9,2.90,.24,teal);
    for (double x=from+.34;x<to;x+=4.2)
        for (const double offset : {-1.29,1.29})
            s.box(x,z+offset,.135,.135,.19,2.71,metal);
}

void schoolyard(const Site& s,Rect yard) {
    s.ground_patch(yard,soil);
    const Rect markings{yard.x,yard.z,yard.width-5.,yard.depth-5.};
    for (double z : {markings.front(),markings.back()})
        s.ground_patch({markings.x,z,markings.width,.12},white,.246);
    for (double x : {markings.left(),markings.right(),markings.x})
        s.ground_patch({x,markings.z,.12,markings.depth},white,.246);
    for (const double sign : {-1.,1.}) {
        const double x=markings.x+sign*(markings.width*.5-1.0);
        for (double z : {markings.z-3.66,markings.z+3.66})
            s.box(x,z,.105,.105,.195,2.41,white);
        s.box(x,markings.z,.11,7.43,2.605,.10,white);
        for (double z : {markings.z-3.66,markings.z+3.66})
            s.box(x+sign*.58,z,1.22,.075,.195,.075,white);
    }
    // Running lanes follow the long boundary rather than the football lines.
    for (int i=0;i<4;++i)
        s.ground_patch({yard.x,yard.front()+.5+i*.66,yard.width-3.0,.095},white,.246);
    for (int i=0;i<6;++i)
        s.ground_patch({yard.left()+2.5+i*2.0,yard.front()+1.50,.08,2.0},white,.246);
}

void gate(const Site& s,double x,double z,double width) {
    for (double side : {-1.,1.}) {
        s.box(x+side*(width*.5+.22),z,.44,.64,.19,1.66,stone);
        s.box(x+side*(width*.5+.22),z,.52,.71,1.85,.10,concrete);
        s.box(x+side*(width*.5+.65),z,.35,.13,.23,1.03,metal);
    }
}

void wash_station(const Site& s,double x,double z,unsigned taps) {
    const auto span=taps*.58+.18;
    s.box(x,z,span,.67,.75,.19,stone);
    s.box(x,z,span-.14,.54,.937,.06,dark);
    for (double side : {-1.,1.})
        s.box(x+side*(span*.5-.22),z,.28,.49,.19,.56,concrete);
    for (unsigned i=0;i<taps;++i) {
        const double tx=x+(i+.5-taps*.5)*.58;
        s.pole(tx,z+.24,.938,.21,.036,metal);
        s.box(tx,z+.14,.065,.20,1.13,.038,metal);
    }
    s.ground_patch({x,z-.41,span,.14},metal,.249);
}

void nursery(const Site& s) {
    const Rect rooms{-.85,7.25,31.9,9.7};
    const Rect daycare{-12.12,-1.77,9.35,8.39};
    for (const auto rect : {rooms,daycare}) {
        s.wing(rect,1,3.24,.19,tile,3.1);
        append_gabled_roof(s.mesh,s.f.x,s.f.z,s.f.rotation,rect.x,rect.z,
            rect.width+.57,rect.depth+.57,s.ground+3.43,s.ground+4.53,
            s.color(pitched_roof),pitched_roof.material);
    }
    s.box(-12.12,2.36,9.35,.16,.19,3.28,concrete);
    s.entry(-12.2,daycare.front(),2.4,1.72,teal);
    s.box(-13.34,daycare.front()-.09,.31,.09,3.52,.31,amber);
    s.box(-12.86,daycare.front()-.09,.31,.09,3.52,.31,red);
    s.box(-12.38,daycare.front()-.09,.31,.09,3.52,.31,teal);
    s.path(-12.2,-14.99,daycare.front()-.04,3.32);
    gate(s,-12.2,-14.63,3.22);
    s.ground_patch({5.63,-5.78,21.2,13.6},soil);
    s.ground_patch({5.20,1.52,19.0,2.23},wood,.228);
    s.box(5.2,1.47,19.0,2.56,2.65,.18,teal);
    for (double x : {-3.93,2.12,8.18,14.31})
        s.box(x,.26,.13,.13,.19,2.46,wood);
    s.box(9.78,-7.35,4.83,3.24,.19,.25,wood);
    s.ground_patch({9.78,-7.35,4.45,2.86},soil,.443);
    for (double x : {1.06,3.35})
        s.pole(x,-4.25,.19,1.97,.057,teal);
    s.box(2.205,-4.25,2.34,.13,2.10,.13,amber);
    s.box(2.22,-5.35,.61,.67,.19,.95,teal);
    wash_station(s,-2.78,.38,3);
    s.edge(-9.9,18.8,-13.54,1.22);
    s.edge(-13.3,13.3,19.20,1.36,true);
    s.edge(-18.8,18.8,13.8,1.22);
    s.tree(16.6,-10.5,1.34,true);
    s.tree(-17.8,9.3,1.14);
    s.bench(-7.08,-9.63);
    s.bicycle(-17.0,-10.1);
    s.bicycle(-17.0,-8.97);
}

void elementary_school(const Site& s) {
    const Rect classroom{-10.5,22.56,71.9,14.2};
    s.wing(classroom,3,3.24,.19,panel,4.03);
    s.roof_details(classroom,9.91,stone);
    const Rect stair{-35.4,12.78,5.95,5.36};
    s.box(stair,.19,10.26,tile);
    s.roof_details(stair,10.45,stone);
    for (unsigned floor=0;floor<3;++floor)
        s.ribbon(stair.x,stair.front(),2.75,1.04+floor*3.23,2.21,false,-1,floor,4);
    const Rect vestibule{-20.05,13.35,13.9,4.22};
    s.box(vestibule,.19,3.40,concrete);
    s.roof_details(vestibule,3.59,panel);
    s.entry(-20.05,vestibule.front(),5.62,3.22,teal);
    s.sign(-20.05,vestibule.front()-.15,3.50,5.24,.78,87U);
    s.path(-20.05,-44.99,vestibule.front()-.10,5.0);
    const Rect playing_field{8.3,-16.48,80.0,42.4};
    schoolyard(s,playing_field);
    s.path(-35.68,-43.2,11.3,3.11);
    s.ground_patch({-27.2,8.66,15.52,4.68},sidewalk);
    gate(s,-20.05,-44.57,6.3);
    const Rect hall{40.6,24.25,28.0,32.4};
    gym(s,hall,7.37);
    walkway(s,25.46,hall.left(),20.13);
    s.edge(-55.5,-23.5,-44.57,1.4);
    s.edge(-16.75,55.5,-44.57,1.4);
    s.edge(-55.5,55.5,43.75,1.4);
    s.edge(-43.1,42.2,-58.36,1.4,true);
    s.edge(-43.1,42.2,58.36,1.4,true);
    wash_station(s,-5.7,11.17,8);
    s.bench(-13.06,10.98);
    s.bench(-9.56,10.98);
    s.box(-52.8,26.95,5.3,10.1,.19,3.4,tile);
    s.box(-52.8,26.95,5.6,10.4,3.59,.15,roof);
    s.tree(-47.2,-36.2,1.86,true);
    s.tree(35.9,-41.16,1.65,true);
    s.tree(-54.2,6.28,1.78);
}

void bicycle_shelter(const Site& s,double x,double z,double width) {
    s.box(x,z,width,3.86,2.26,.16,teal);
    for (double edge : {-width*.5+.32,0.,width*.5-.32}) {
        s.box(x+edge,z-1.66,.10,.10,.19,2.07,metal);
        s.box(x+edge,z+1.66,.10,.10,.19,2.07,metal);
    }
    s.ground_patch({x,z,width,4.05},concrete);
    for (double edge=-width*.5+.52;edge<width*.5-.30;edge+=1.08) {
        s.box(x+edge,z,.085,.87,.22,.32,metal);
        s.ground_patch({x+edge,z-1.18,.065,1.78},white,.249);
    }
}

void secondary_school(const Site& s) {
    const Rect classroom{-34.0,37.2,81.4,14.2};
    const Rect labs{21.55,43.3,23.4,26.9};
    s.wing(classroom,4,3.21,.19,tile,4.9);
    s.roof_details(classroom,13.03,stone);
    s.wing(labs,3,3.39,.19,panel,4.55);
    s.roof_details(labs,10.36,panel);
    s.box(8.32,36.35,3.28,3.4,3.47,2.57,concrete);
    s.ribbon(8.32,34.62,2.88,4.16,1.53,false,-1,1,6);
    s.box(8.32,36.35,3.37,3.51,6.04,.17,roof);
    const Rect lobby{-30.5,28.48,15.90,4.6};
    s.box(lobby,.19,3.50,stone);
    s.roof_details(lobby,3.69,stone);
    s.entry(lobby.x,lobby.front(),5.43,3.2,teal);
    s.sign(lobby.x,lobby.front()-.15,3.58,5.45,.77,87U);
    const Rect grounds{1.8,-18.1,96.5,64.6};
    schoolyard(s,grounds);
    gate(s,-57.3,-64.42,6.65);
    s.path(-57.3,-64.99,24.0,5.4);
    s.ground_patch({-43.28,23.38,33.5,4.0},sidewalk,.237);
    const Rect hall{55.3,31.5,31.5,39.2};
    gym(s,hall,8.2);
    walkway(s,labs.right(),hall.left(),40.7);
    const Rect club{55.5,55.6,31.5,8.15};
    s.wing(club,1,3.35,.19,concrete,4.0,false);
    s.roof_details(club,3.54,stone);
    for (double x : {45.1,52.1,59.1,66.1})
        s.box(x,club.front()-.062,.95,.15,.19,2.24,teal);
    bicycle_shelter(s,-64.0,-40.0,22.8);
    bicycle_shelter(s,-64.0,-30.5,22.8);
    for (double x : {-71.0,-68.7,-66.4}) s.bicycle(x,-39.8);
    for (double x : {-59.4,-57.2}) s.bicycle(x,-30.3);
    s.path(68.5,-64.99,hall.front()-2.0,5.9);
    s.ground_patch({63.5,7.94,18.0,4.0},sidewalk,.237);
    gate(s,68.5,-64.42,6.0);
    // The taller ball-stop faces the street and gym access. Horizontal
    // tension wires share the same posts rather than a repeated solid wall.
    s.ball_stop(-46.9,51.3,-51.35);
    s.ball_stop(-51.36,14.3,51.55,true);
    s.edge(-44.7,48.0,15.4,2.08);
    s.edge(-77.9,-60.7,-64.35,1.36);
    s.edge(-53.9,65.45,-64.35,1.36);
    s.edge(71.55,77.9,-64.35,1.36);
    s.edge(-64.2,63.3,-78.24,1.36,true);
    s.edge(-64.2,63.3,78.24,1.36,true);
    wash_station(s,-13.25,22.5,9);
    s.bench(-22.7,22.2);
    s.tree(-71.1,10.4,1.93);
    s.tree(57.8,-45.8,1.7,true);
    s.tree(-47.4,-57.15,2.0,true);
}

}
