#pragma once
namespace batch_intake_site {
inline void build(const batch_water_sites::Site& s, double frontage, double tower_z,
    double water_y, double bed_y) {
    using namespace batch_pump_sites;
    constexpr double tau = 6.283185307179586;
    const auto concrete = material(s,1371,{.81F,.80F,.74F,1});
    const auto wet = material(s,1412,{.73F,.79F,.75F,1});
    const auto metal = material(s,1390,{.58F,.63F,.63F,1});
    const auto pipe_blue = material(s,1390,{.25F,.47F,.57F,1});
    const auto dark = material(s,0,{.12F,.19F,.19F,1});
    const double landing = std::max(.72,water_y+1.25);
    const double submerged_base = std::min(bed_y-.6,water_y-1.7);

    s.box(0,frontage-3.1,8.8,6.1,-.35,.51,concrete);
    s.box(0,frontage-.85,3.15,1.7,.12,landing-.12,concrete);
    s.box(0,-.55,2.25,2*frontage-1.10,.07,.10,s.pavement());
    cabinet(s,3.,frontage-2.25);
    light(s,-2.85,frontage-1.5,4.1);
    for (const double side : {-1.,1.}) {
        fence_run(s,side*4.25,frontage-5.9,side*4.25,frontage-.25);
        fence_run(s,side*4.25,frontage-5.9,side*1.28,frontage-5.9);
    }
    // Split the shaft at the waterline so wet staining stops below the deck.
    const auto point = [&](unsigned i,double y) -> Point {
        const double angle=tau*i/32;
        return {2.7*std::cos(angle),y,tower_z+1.75*std::sin(angle)};
    };
    for (unsigned i=0;i<32;++i) {
        for (const auto& [bottom,top,mat] : std::array{
            std::tuple{submerged_base,water_y+.24,wet},std::tuple{water_y+.24,landing,concrete}}) {
            quad(s,{point(i,bottom),point(i,top),point(i+1,top),point(i+1,bottom)},mat,.48,top-bottom);
        }
    }
    // Recessed grille on the water-facing end, with a robust concrete surround.
    s.box(0,tower_z+1.76,2.15,.20,water_y-.78,.90,dark);
    for (int bar=-6;bar<=6;++bar)
        s.box(bar*.15,tower_z+1.89,.038,.07,water_y-.76,.90,metal);
    for (const double y : {water_y-.75,water_y-.30,water_y+.13})
        s.box(0,tower_z+1.90,2.12,.07,y,.08,metal);

    const double bridge_end=tower_z-1.98;
    s.box(0,(frontage-.8+bridge_end)*.5,2.1,bridge_end-frontage+.8,landing-.28,.28,s.deck());
    for (const double side : {-1.,1.}) {
        rail(s,side*.99,frontage-.75,side*.99,bridge_end,landing);
        s.box(side*.85,(frontage-.7+bridge_end)*.5,.16,bridge_end-frontage+.7,landing-.53,.29,metal);
    }
    const double grade_rise=landing-.17;
    const unsigned steps=static_cast<unsigned>(std::ceil(grade_rise/.17));
    for (unsigned step=0;step<steps;++step)
        s.box(0,frontage-1.55-.29*(steps-step-.5),1.75,.29,.17,grade_rise*(step+1)/steps,concrete);
    pipe(s,{-1.25,landing-.13,frontage-1.3},{-1.25,landing-.13,tower_z-.8},.18,pipe_blue,16);
    pipe(s,{-1.25,.24,frontage-1.3},{-1.25,landing-.13,frontage-1.3},.18,pipe_blue,16);

    s.box(0,tower_z,6.65,4.1,landing-.23,.23,concrete);
    const batch_water_sites::Site upper{s.mesh,s.x,s.z,s.r,s.g+landing-.37,s.m,s.preview,s.valid,true};
    building(upper,0,tower_z-.25,5.0,2.65,2.6,false,{.66F,.69F,.67F,1});
    s.box(0,tower_z-1.63,1.05,.09,landing,2.02,metal);
    for (const double side : {-1.,1.}) {
        rail(s,side*3.22,tower_z-1.96,side*3.22,tower_z+1.96,landing);
        rail(s,side*1.08,tower_z-1.96,side*3.22,tower_z-1.96,landing);
    }
    rail(s,-3.22,tower_z+1.96,3.22,tower_z+1.96,landing);
}
}
