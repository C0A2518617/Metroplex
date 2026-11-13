#pragma once

namespace batch_park_sites {
using batch_water_sites::Site;
using batch_pump_sites::material;
using batch_pump_sites::pipe;
using batch_pump_sites::quad;

inline void paved_link(const Site& s, double ax,double az,double bx,double bz,
    double width, const Material& surface) {
    const double dx=bx-ax, dz=bz-az;
    append_box(s.mesh,s.x,s.z,s.r,(ax+bx)*.5,(az+bz)*.5,std::hypot(dx,dz),
        width,s.g+.169,.034,surface,std::atan2(dz,dx));
}

inline void tree(const Site& s, double x,double z,double y,double height,double width,
    unsigned seed, bool cherry=false) {
    const double c=std::cos(s.r), sn=std::sin(s.r);
    const Color leaf=cherry ? Color{.50F,.26F,.29F,1} : Color{.16F,.29F,.09F,1};
    const Color crown=cherry ? Color{.79F,.49F,.52F,1} : Color{.38F,.51F,.20F,1};
    append_broadleaf_tree(s.mesh,s.x+x*c-z*sn,s.g+y,s.z+x*sn+z*c,height,width,seed,0U,
        preview_color(leaf,s.preview,s.valid),preview_color(crown,s.preview,s.valid));
}

inline void bench(const Site& s,double x,double z,double y,bool stove=false) {
    auto wood=material(s,0,{.51F,.31F,.18F,1});
    wood.texture_id=surface_wood;
    for (double dx : {-.83,.83})
        s.box(x+dx,z,.22,.44,y,stove ? .43 : .39,stove ? s.concrete() : s.m.steel);
    for (int slat=0; slat<4; ++slat)
        s.box(x,z-.21+slat*.14,2.05,.125,y+.42,.10,wood);
    if (stove) return;
    for (double dx : {-.83,.83}) s.box(x+dx,z-.22,.06,.08,y+.43,.51,s.m.steel);
    for (double dy : {.64,.81}) s.box(x,z-.245,2.05,.07,y+dy,.115,wood);
}

inline void lamp(const Site& s,double x,double z) {
    const auto lamp_glass=make_material({.91F,.88F,.73F,1},.19F,.5F,.47F,0,s.preview,s.valid);
    s.cylinder(x,z,.09,.16,3.65,s.m.steel,8);
    s.box(x+.21,z,.60,.22,3.67,.14,s.m.steel);
    s.box(x+.25,z,.40,.16,3.65,.032,lamp_glass);
}

inline void sign(const Site& s,double x,double z,JapaneseSignRole role) {
    s.box(x,z,.11,.14,.18,1.6,s.m.steel);
    s.box(x,z,1.40,.09,1.43,.35,s.m.white);
    const double face=z+.049;
    const double c=std::cos(s.r), sn=std::sin(s.r);
    const auto id=select_japanese_sign_texture(role,static_cast<std::int64_t>(std::floor(s.x/64)),
        static_cast<std::int64_t>(std::floor(s.z/64)),0U);
    append_japanese_sign_face(s.mesh,s.x+x*c-face*sn,s.g+1.43,s.z+x*sn+face*c,
        1.36,.34,s.r,id,s.m.white.color);
}

inline void pocket(const Site& s) {
    const auto tiles=material(s,1376,{.73F,.73F,.69F,1});
    auto timber=material(s,0,{.49F,.30F,.17F,1});
    timber.texture_id=surface_wood;
    const auto lawn=material(s,1385,{.56F,.64F,.40F,1});
    const auto edging=material(s,1372,{.73F,.70F,.63F,1});
    s.box(0,0,49.8,49.8,.045,.115,lawn);
    paved_link(s,4,23.58,-13,-3,4.6,tiles);
    paved_link(s,-13,-3,-11,-23,4.6,tiles);
    s.box(-11,-23.4,4.6,3.15,.162,.043,tiles);
    s.box(4,23.8,5.8,2.2,.162,.043,tiles);
    s.box(8,-5,20,18,.164,.043,tiles);
    paved_link(s,-12,-5,8,-5,4.5,tiles);
    for (const auto& [x,z,h,crown,seed] : std::array{
        std::tuple{12.,-5.,10.,5.5,31U},std::tuple{0.,-11.,8.,4.3,9U},
        std::tuple{-15.,13.,9.,4.8,41U}}) {
        s.box(x,z,4.0,4.0,.17,.35,edging);
        s.box(x,z,3.45,3.45,.52,.06,lawn);
        for (double side : {-1.,1.}) {
            s.box(x,z+side*1.93,4.35,.48,.51,.12,timber);
            s.box(x+side*1.93,z,.48,3.36,.51,.12,timber);
        }
        tree(s,x,z,.57,h,crown,seed);
    }
    bench(s,-17,-7,.21);
    bench(s,8,3,.21);
    lamp(s,7,19);
    lamp(s,-8,-18);
    sign(s,8.6,22.4,JapaneseSignRole::Park);
    for (double x : {.6,7.4}) s.cylinder(x,24.5,.10,.20,.81,s.m.steel,8);
    s.box(-16,-24.65,17,.43,.16,.46,edging);
    s.box(8,-24.65,27,.43,.16,.46,edging);
}

inline void district(const Site& s) {
    const auto lawn=material(s,1385,{.55F,.62F,.39F,1});
    const auto dirt=material(s,1384,{.72F,.59F,.43F,1});
    const auto wet_dirt=material(s,1384,{.52F,.43F,.32F,1});
    const auto tiles=material(s,1376,{.76F,.73F,.66F,1});
    auto red=material(s,0,{.54F,.17F,.10F,1});
    red.texture_id=surface_painted_metal;
    s.box(0,0,59.8,44.8,.04,.12,lawn);
    s.box(-5,-3,43,31,.159,.046,wet_dirt);
    s.box(-5,-3,41.3,29.4,.204,.031,dirt);
    paved_link(s,0,22.4,0,12,4.3,tiles);
    paved_link(s,-25,17,24,17,4.2,tiles);
    s.box(22,-5,11.5,18,.16,.044,dirt);
    for (double x : {17.8,26.5}) {
        for (double dz : {-1.6,1.6})
            pipe(s,{x,.24,-8.2+dz},{x,3.13,-8.2},.072,red,8);
    }
    pipe(s,{17.4,3.13,-8.2},{26.9,3.13,-8.2},.09,red,10);
    for (double x : {20.2,24.0}) {
        for (double dx : {-.38,.38})
            pipe(s,{x+dx,3.11,-8.2},{x+dx,.78,-8.2},.021,s.m.steel,6);
        s.box(x,-8.2,.85,.32,.74,.085,s.m.body);
    }
    for (double x : {17.7,19.4}) {
        s.box(x,1.5,.11,.11,.2,1.62,red);
        pipe(s,{x,.24,3.7},{x,1.75,1.47},.051,s.m.steel,8);
    }
    for (int i=0; i<5; ++i) s.box(18.55,3.58-i*.40,1.63,.19,.46+i*.27,.09,s.m.steel);
    s.box(18.55,1.5,1.88,1.18,1.7,.14,red);
    quad(s,{{{17.89,1.83,.96},{17.89,.27,-2.55},{19.21,.27,-2.55},{19.21,1.83,.96}}},s.m.steel,1.32,3.52);
    for (double x : {17.9,19.2}) pipe(s,{x,1.88,.96},{x,.34,-2.55},.048,red,8);
    for (int i=0; i<4; ++i) {
        const double x=-26.0+i*10.0;
        tree(s,x,14.0,.17,6.8,3.1,55U+i,i%2==0);
        bench(s,x+2.6,15.1,.18);
    }
    s.box(14.8,17.2,.56,.57,.18,.70,s.concrete());
    s.box(14.8,17.2,.65,.64,.88,.08,s.m.steel);
    s.cylinder(14.8,17.34,.064,.96,.23,s.m.steel,8);
    sign(s,3.5,20.2,JapaneseSignRole::Park);
    lamp(s,-24,19);
    lamp(s,24,18.7);
    append_perimeter(s.mesh,s.x,s.z,s.r,59.1,44.1,s.g,s.m.steel,0,5.5);
}

inline void disaster(const Site& s) {
    const auto lawn=material(s,1385,{.51F,.64F,.40F,1});
    const auto path=material(s,1376,{.73F,.72F,.66F,1});
    const auto shoulder=material(s,1386,{.64F,.62F,.49F,1});
    s.box(0,0,159.8,124.8,.04,.12,lawn);
    s.box(0,53,156,13,.16,.045,shoulder);
    for (double x : {-69.,69.}) paved_link(s,x,-50,x,53,4.5,path);
    for (double z : {-50.,53.}) paved_link(s,-69,z,69,z,4.5,path);
    paved_link(s,0,62.3,0,40,7.0,path);
    paved_link(s,0,39,35,52.5,3.0,path);
    for (int i=0; i<10; ++i) {
        const double x=-60+i*13.3;
        tree(s,x,-55,.16,7.4+(i%3)*.75,3.8,132U+i);
        if (std::abs(x)>11) tree(s,x,59.2,.16,6.5,3.2,222U+i);
    }
    for (double x : {-74.,74.}) for (int i=0; i<7; ++i) {
        tree(s,x,-43.5+i*13.,.16,8.4,4.1,335U+i+static_cast<unsigned>(x+74));
        if (i%2==0) lamp(s,x*.89,-43.5+i*13.);
    }
    for (double x : {-50.,-28.,27.,50.}) bench(s,x,48.6,.17);
    for (double x : {17.5,21.0,24.5}) bench(s,x,56.8,.21,true);

    s.box(52,44.5,16,8.0,.17,.22,s.concrete());
    s.box(52,44.5,15.4,7.5,.39,3.42,material(s,1421,{.62F,.64F,.58F,1}));
    s.box(52,44.5,16.0,8.1,3.81,.22,s.m.roof);
    for (double x : {48.,54.}) {
        s.box(x,48.28,4.1,.13,.40,2.65,s.m.steel);
        for (int i=0; i<11; ++i) s.box(x,48.365,4.0,.04,.48+i*.22,.042,s.m.body);
    }
    s.box(37.5,44.3,10,7,.16,.045,path);
    for (double x : {35.,37.5,40.}) for (double z : {43.,45.5})
        s.cylinder(x,z,.35,.205,.027,s.m.steel,12);
    s.box(43,53,3.1,2.6,.203,.022,s.concrete());
    s.cylinder(43,53,.72,.224,.047,s.m.steel,14);
    for (double x : {-43.,-31.}) for (double z : {39.,46.})
        s.box(x,z,.21,.21,.17,2.9,s.m.steel);
    for (int i=0; i<11; ++i)
        s.box(-42+i,42.5,.14,7.9,3.13,.14,s.m.steel);
    sign(s,5.3,60.5,JapaneseSignRole::Park);
}

inline void plaza(const Site& s) {
    const auto tiles=material(s,1376,{.71F,.73F,.71F,1});
    const auto asphalt=material(s,1374,{.46F,.47F,.46F,1});
    const auto grass=material(s,1385,{.52F,.62F,.38F,1});
    auto roof=material(s,0,{.36F,.45F,.46F,1});
    roof.texture_id=surface_metal_roof;
    s.box(0,0,69.8,44.8,.04,.12,tiles);
    // Left-hand traffic follows the two outside lanes around a waiting island.
    s.box(-25.2,1.0,8.0,42.9,.161,.044,asphalt);
    s.box(25.2,1.0,8.0,42.9,.161,.044,asphalt);
    s.box(0,-17.4,47.4,8.4,.161,.044,asphalt);
    s.box(0,3.9,40.8,36.0,.161,.044,tiles);
    s.box(0,-21.65,69.5,1.65,.161,.046,tiles);
    for (double x : {-26.7,26.7}) {
        for (double z : {-5.,2.,9.,16.})
            s.box(x,z,.10,6.65,.207,.02,s.m.white);
        for (double z : {-8.6,-1.5,5.5,12.5,19.5})
            s.box(x+(x>0 ? -1.55 : 1.55),z,3.1,.10,.207,.02,s.m.white);
    }
    s.box(0,6.3,.30,29.9,.207,.044,s.m.warning);
    s.box(0,-22.0,.30,.81,.208,.044,s.m.warning);
    for (int i=0; i<8; ++i) s.box(-27.8+i*.70,9.1,.39,2.4,.206,.02,s.m.white);
    for (int i=0; i<9; ++i) s.box(-3.0+i*.75,-17.4,.43,7.7,.206,.023,s.m.white);
    for (double x : {-12.,0.,12.}) {
        s.box(x,-8.1,.18,.23,.19,3.3,s.m.steel);
        s.box(x,-10.95,.18,.23,.19,3.3,s.m.steel);
        s.box(x,-9.52,11.9,4.2,3.48,.18,roof);
        s.box(x,-8.1,11.5,.20,3.25,.23,s.m.steel);
    }
    for (double x : {-10.2,10.2}) {
        bench(s,x,-7.8,.20);
        s.box(x,18.2,3.3,3.5,.20,.37,s.concrete());
        s.box(x,18.2,2.85,3.05,.57,.05,grass);
        tree(s,x,18.2,.62,6.4,3.1,static_cast<unsigned>(101+x));
    }
    for (double x : {-31.6,31.6}) for (double z : {-9.,8.,18.}) lamp(s,x,z);
    sign(s,-17.8,-10.0,JapaneseSignRole::Transit);
    sign(s,18.0,-10.0,JapaneseSignRole::Transit);
    s.box(21.05,-2.5,.14,17,.21,.05,s.m.warning);
    s.box(-21.05,-2.5,.14,17,.21,.05,s.m.warning);
}
}
