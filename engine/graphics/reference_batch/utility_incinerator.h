#pragma once
namespace batch_incinerator_site {
inline void build(const batch_water_sites::Site& s) {
    using namespace batch_facility_props;
    const auto concrete = surface(s,1371U);
    const auto steel = tint(s,.49F,.56F,.56F);
    const auto trim = tint(s,.27F,.41F,.47F);
    const auto yellow = tint(s,.88F,.65F,.15F);
    const auto white = tint(s,.89F,.88F,.83F);
    const auto dark = tint(s,.14F,.19F,.20F);
    auto glazing = make_material({.18F,.29F,.34F,1},.42F,.25F,.03F,19U,s.preview,s.valid);
    glazing.texture_id=pack_authored_building_metadata(0,0,AuthoredBuildingMaterial::WindowGlass,0);

    surface_box(s,0,0,119,89,.05,.10,1385U);
    surface_box(s,0,-1,115,81,.16,.07,1375U,4);
    surface_box(s,-32,40,22,9,.23,.06,1374U,4);
    surface_box(s,14,37,65,12,.23,.06,1374U,4);

    // The tall boiler hall, flat roof and narrow maintenance lights are
    // distinct from the low unloading hall and the independent exhaust stack.
    surface_box(s,6,-17,43,43,.23,33.3,1382U);
    surface_box(s,6,-17,43.65,43.65,33.53,.36,1421U);
    for (const double x : {-12.,-6.,0.,6.,12.,18.,24.}) {
        s.box(x,4.56,.20,.17,.23,32.55,steel);
        s.box(x,-38.57,.20,.17,.23,32.55,steel);
    }
    for (const double y : {11.2,24.3}) {
        s.box(6,4.66,37,.10,y,1.35,s.m.window);
        s.box(6,-38.67,37,.10,y,1.35,s.m.window);
        s.box(27.61,-17,.10,34,y,1.35,s.m.window);
        for (const double x : {-12.,-6.,0.,6.,12.,18.,24.})
            s.box(x,4.74,.14,.08,y,1.35,steel);
    }
    for (const double x : {-6.,9.,21.}) {
        surface_box(s,x,-22,5.6,9,33.9,2.6,1421U);
        s.box(x,-17.45,4.9,.09,34.22,1.56,dark);
        for (int slat=0; slat<5; ++slat)
            s.box(x,-17.38,4.75,.07,34.31+slat*.27,.09,steel);
    }
    s.box(27.7,-4.5,.45,5.6,3.8,.36,steel);
    append_ladder(s.mesh,s.x,s.z,s.r,25.5,4.9,s.g+.4,11.,.74,steel);

    // Enclosed receiving pit with three genuine truck openings and an overhead grab.
    constexpr double hall_x=-32., hall_front=21., floor=1.65;
    const auto siding = surface(s,1421U);
    s.box(hall_x,-8,31,.55,.23,15.2,siding);
    for (const double x : {-47.4,-16.6}) s.box(x,6.45,.55,28.8,.23,15.2,siding);
    s.box(hall_x,hall_front,31,.63,7.2,8.23,siding);
    for (const double x : {-47.08,-37.15,-26.85,-16.92})
        s.box(x,hall_front,.91,.65,.23,7.08,concrete);
    gable(s,hall_x,6.5,31.75,29.8,15.43,18.1,1421U);
    s.box(hall_x,17,30,8,.23,floor-.23,concrete);
    s.box(hall_x,12.9,30,.28,1.63,.22,yellow);
    s.box(hall_x,-6.9,29,.5,.23,2.4,concrete);
    for (const double x : {-46.6,-17.4}) s.box(x,2.75,.5,19.7,.23,2.45,concrete);
    waste_heap(s,hall_x,2.65,28,18.5,.25,3.2,1441U,7);
    s.box(-31,2,29,.8,10.8,.62,yellow);
    s.box(-32.5,2.2,2.45,2.0,10.13,.64,steel);
    for (const double x : {-33.03,-31.97}) for (const double z : {1.75,2.65})
        s.box(x,z,.055,.055,5.55,4.62,dark);
    s.cylinder(-32.5,2.2,.84,5.03,.55,yellow,12);
    for (const double x : {-33.04,-31.96}) {
        s.box(x,2.2,.28,1.08,4.54,.60,yellow);
        s.box(x,2.2,.45,1.04,4.39,.22,steel);
    }
    for (const double x : {-46.7,-17.3}) s.box(x,4.3,.24,23,10.7,.4,steel);
    s.box(hall_x,21.37,29,.09,8.7,1.22,s.m.window);
    for (int bay=0; bay<3; ++bay) {
        const double x=hall_x+(bay-1)*10.3;
        s.box(x,21.33,9.4,.24,6.62,.57,steel);
        s.box(x,21.5,1.35,.22,7.38,1.14,trim);
        // Seven-segment numerals 1–3 on the actual loading openings.
        constexpr std::array masks{0b0100100,0b1011101,0b1101101};
        constexpr std::array segment_x{0.,-.19,.19,0.,-.19,.19,0.};
        constexpr std::array segment_y{.92,.74,.74,.56,.38,.38,.20};
        for (int i=0; i<7; ++i) {
            if ((masks[bay]&(1<<i))==0) continue;
            const bool horizontal=i==0 || i==3 || i==6;
            s.box(x+segment_x[i],21.62,horizontal?.37:.075,.033,7.39+segment_y[i],
                horizontal?.075:.18,white);
        }
    }

    // Tapered approach ramp; guardrails and ground retaining cheeks follow its rise.
    const auto road = surface(s,1374U,4);
    append_quad(s.mesh,s.x,s.z,s.r,
        {{{-41.,s.g+.30,43.},{-23.,s.g+.30,43.},{-17.1,s.g+floor,21.},{-46.9,s.g+floor,21.}}},
        road,5.F,5.5F);
    for (const double side : {-1.,1.}) {
        const double lo_x=hall_x+side*9., hi_x=hall_x+side*14.9;
        append_quad(s.mesh,s.x,s.z,s.r,
            {{{lo_x,s.g+.24,43.},{hi_x,s.g+.24,21.},{hi_x,s.g+floor,21.},{lo_x,s.g+.30,43.}}},
            concrete,5.7F,1.F);
        for (int i=0; i<=6; ++i) {
            const double t=i/6.;
            s.box(std::lerp(lo_x,hi_x,t),43-22*t,.14,.14,std::lerp(.30,floor,t),1.05,steel);
        }
        for (const double y : {.54,1.03})
            batch_pump_sites::pipe(s,{lo_x,.30+y,43.},{hi_x,floor+y,21.},.041,steel,8);
    }
    for (const double x : {-35.2,-28.8}) for (const double z : {27.,31.,35.,39.}) {
        const double y=std::lerp(floor,.30,(z-21)/22.);
        append_quad(s.mesh,s.x,s.z,s.r,
            {{{x-.06,s.g+y+.05,z-.75},{x+.06,s.g+y+.05,z-.75},
              {x+.06,s.g+y-.04,z+.75},{x-.06,s.g+y-.04,z+.75}}},white,1,1);
    }
    for (const double x : {-37.2,-26.8}) {
        const auto first=s.mesh.vertices.size();
        collection_truck(s,0,0);
        batch_landfill_site::place_item(s,first,x,.84,30.,-1.57079632679,0,std::atan((floor-.30)/22.));
    }

    // Smaller street-facing visitor wing with a sheltered glazed lobby and independent walkway.
    surface_box(s,9,13.7,30,.4,.23,7.8,1422U);
    for (const double x : {-5.8,23.8}) surface_box(s,x,21,.4,15,.23,7.8,1422U);
    for (const double x : {-3.3,21.3}) surface_box(s,x,28.3,5.4,.4,.23,7.8,1422U);
    surface_box(s,9,28.3,30,.4,4.71,3.32,1422U);
    surface_box(s,9,23.6,29.5,9.5,.23,.16,1372U);
    surface_box(s,9,20.4,29.5,.37,.39,4.37,1382U);
    s.box(9,24.4,5.8,1.7,.39,1.08,trim);
    s.box(9,24.4,5.98,1.85,1.47,.095,white);
    for (const double x : {-1.5,5.,11.5,18.})
        s.box(x,25.25,2.3,.29,4.46,.10,white);
    s.box(9,21,30.6,15.6,8.03,.35,trim);
    s.box(9,28.53,18.8,.075,.26,4.45,glazing);
    s.box(9,29.04,18.9,.09,.26,.19,concrete);
    s.box(9,29.12,21,.2,4.62,.25,trim);
    for (const double x : {0.,3.6,7.2,10.8,14.4,18.})
        s.box(x,28.60,.13,.14,.33,4.22,steel);
    s.box(7,30.35,20.2,2.75,4.70,.30,trim);
    for (const double x : {-2.3,16.3}) s.box(x,31.56,.25,.25,.24,4.46,steel);
    surface_box(s,7,36,7.5,14,.24,.08,1371U);
    for (int i=0; i<4; ++i) s.box(24+i*3.1,36,.095,5,.297,.035,white);
    for (const double x : {-4.3,18.3}) {
        s.box(x,31.4,2.0,1.05,.32,.4,concrete);
        s.box(x,31.4,1.8,.85,.72,.10,s.weeds());
    }

    // Flue treatment and closed ash handling occupy the service return.
    surface_box(s,45,-11,18,21,.23,13.8,1382U);
    s.box(40,-28,7.4,7.4,.23,2.15,concrete);
    s.cylinder(40,-28,2.05,.2,89.85,steel,24);
    s.cylinder(40,-28,2.22,90.05,.15,steel,24);
    for (const double y : {66.,79.,88.}) s.cylinder(40,-28,2.075,y,.8,white,24);
    for (const double z : {-17.,-11.,-5.}) {
        s.box(33,z,13,1.10,9.2,1.1,steel);
        s.box(36,z,.28,.35,.23,8.98,steel);
    }
    surface_box(s,44,14,19,17,.23,6.0,1421U);
    s.box(44,22.56,10.3,.13,.24,4.1,dark);
    s.box(44,23.6,11.4,2.1,4.4,.22,trim);
    for (const double z : {0.,8.}) {
        s.cylinder(51,z,2.2,5.2,5.2,steel,18);
        s.cylinder(51,z,2.28,10.4,.23,white,18);
        s.cylinder(51,z,.95,4.62,.58,steel,14);
    }
    s.box(47,30,6.8,9,.25,.12,concrete);
    s.box(42.5,35.8,4.3,4.1,.23,3.2,concrete);
    s.box(42.5,37.88,3.65,.09,1.30,1.1,glazing);

    for (const double x : {-53.,-16.,37.,55.}) lights(s,x,33);
    for (const double z : {-36.,-22.,-8.,6.,23.})
        s.tree(-54,z,static_cast<unsigned>(300+z));
    constexpr std::array openings{std::pair{-44.,-20.},std::pair{3.,11.},std::pair{43.,51.}};
    perimeter_with_gates(s,119.5,89.5,openings);
    // Visitor access on the same frontage, outside the truck ramp.
    s.box(7,43,7.4,2.5,.15,.11,concrete);
    s.box(47,42.3,7.2,4.8,.15,.11,concrete);
    finish_waste_palette(s);
}
}
