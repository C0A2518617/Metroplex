#pragma once
namespace batch_water_towers {
inline void build(const batch_water_sites::Site& s, ui::UtilityFacilityKind kind, double site_width) {
    using namespace batch_pump_sites;
    constexpr double tau = 6.283185307179586;
    const bool small = kind == ui::UtilityFacilityKind::WaterTowerSmall;
    const bool medium = kind == ui::UtilityFacilityKind::WaterTowerMedium;
    const double radius = small ? 1.7 : medium ? 4.15 : 5.5;
    const double platform = small ? 9.4 : medium ? 18.0 : 28.0;
    const double column_ring = small ? 1.8 : medium ? 3.55 : 4.65;
    const unsigned legs = small || medium ? 4U : 6U;
    const auto concrete = material(s,1372,{.81F,.79F,.73F,1});
    const auto steel = material(s,1390,{.55F,.61F,.61F,1});
    auto white = material(s,0,{.90F,.88F,.80F,1});
    auto blue = material(s,0,{.045F,.23F,.40F,1});
    white.texture_id = blue.texture_id = surface_painted_metal;
    const auto dark = material(s,1377,{.53F,.54F,.50F,1});
    s.box(0,0,site_width-.25,site_width-.25,.05,.08,s.weeds());
    s.box(0,0,radius*2+3,radius*2+3,.13,.15,s.pavement());
    s.box(0,(site_width+radius*2+3)*-.25,2.5,(site_width-radius*2-3)*.5,.13,.15,s.pavement());
    s.cylinder(0,0,medium ? .68 : .48,.20,platform-.12,steel,16);
    for (unsigned i=0; i<legs; ++i) {
        const auto axis = [&](unsigned leg, double y) -> Point {
            const double angle = (leg+.5)*tau/legs;
            const double offset = small ? column_ring+.90*(1-y/platform) : column_ring;
            return {std::cos(angle)*offset,y,std::sin(angle)*offset};
        };
        const Point foot = axis(i,.43);
        s.box(foot[0],foot[2],medium ? 1.55 : 1.05,medium ? 1.55 : 1.05,.24,.23,concrete);
        if (medium) s.box(foot[0],foot[2],.72,.72,.45,platform-.43,concrete);
        else pipe(s,foot,axis(i,platform),small ? .095 : .19,steel,12);
        const unsigned stages = small ? 3U : medium ? 2U : 4U;
        for (unsigned j=0; j<stages; ++j) {
            const double low = .60+(platform-.75)*j/stages;
            const double high = .60+(platform-.75)*(j+1)/stages;
            pipe(s,axis(i,low),axis(i+1,high),medium ? .15 : .045,steel,8);
            if (!small) pipe(s,axis(i+1,low),axis(i,high),medium ? .15 : .045,steel,8);
            pipe(s,axis(i,high),axis(i+1,high),medium ? .17 : .055,steel,8);
        }
    }
    const auto frustum = [&](double lower,double upper,double y,double h,const Material& mat) {
        append_cylinder_frustum(s.mesh,s.x,s.z,s.r,0,0,lower,upper,s.g+y,h,32,mat,false,false);
    };
    if (small) {
        s.cylinder(0,0,radius,platform,3.35,white,24);
        frustum(radius+.14,.03,12.75,1.25,blue);
    } else if (medium) {
        s.cylinder(0,0,radius,platform,5.0,concrete,32);
        s.cylinder(0,0,radius-.20,23.,.10,dark,32);
        s.cylinder(0,0,1.10,23.1,.90,concrete,20);
    } else {
        frustum(3.35,radius,27.4,1.75,white);
        s.cylinder(0,0,radius,29.15,2.38,white,32);
        s.cylinder(0,0,radius+.018,29.45,1.18,blue,32);
        constexpr unsigned rings = 8;
        for (unsigned j=0;j<rings;++j) {
            const double lo = (tau/4)*j/rings;
            const double hi = (tau/4)*(j+1)/rings;
            frustum(radius*std::cos(lo),radius*std::cos(hi),31.53+4.20*std::sin(lo),
                4.20*(std::sin(hi)-std::sin(lo)),white);
        }
        s.cylinder(0,0,.72,35.63,.37,steel,20);
    }
    const double ring_y = medium ? 23.06 : platform+.18;
    const double ring = radius+(medium ? -.14 : .37);
    if (!medium) s.cylinder(0,0,ring+.10,platform-.06,.24,s.deck(),32);
    for (unsigned i=0;i<24;++i) {
        const auto point = [&](unsigned j,double y) -> Point {
            const double a = tau*j/24;
            return {ring*std::cos(a),y,ring*std::sin(a)};
        };
        pipe(s,point(i,ring_y),point(i,ring_y+.85),.025,steel,8);
        for (const double dy : {.43,.85}) pipe(s,point(i,ring_y+dy),point(i+1,ring_y+dy),.024,steel,8);
    }
    const double ladder_x = -column_ring*.63;
    const double ladder_z = -column_ring*.63;
    for (double side : {-.22,.22})
        pipe(s,{ladder_x+side,.48,ladder_z},{ladder_x+side,platform,ladder_z},.032,steel,8);
    for (double y=.64;y<platform;y+=.36)
        pipe(s,{ladder_x-.22,y,ladder_z},{ladder_x+.22,y,ladder_z},.022,steel,8);
    cabinet(s,site_width*.28,-site_width*.25);
    append_perimeter(s.mesh,s.x,s.z,s.r+tau*.5,site_width-.5,site_width-.5,s.g,steel,0,3.2);
}
}
