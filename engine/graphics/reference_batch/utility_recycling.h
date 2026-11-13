#pragma once
namespace batch_recycling_site {
inline void build(const batch_water_sites::Site& s) {
    using namespace batch_facility_props;
    using batch_pump_sites::material;
    const auto concrete = surface(s,1371U);
    const auto siding = surface(s,1422U);
    const auto steel = tint(s,.51F,.57F,.57F);
    const auto roof = material(s,1421,{.48F,.58F,.57F,1});
    const auto green = tint(s,.27F,.46F,.34F);
    const auto yellow = tint(s,.85F,.63F,.19F);
    const auto white = tint(s,.88F,.89F,.84F);
    const auto dark = tint(s,.15F,.19F,.20F);
    surface_box(s,0,0,99,79,.05,.14,1386U);
    surface_box(s,0,0,93,73,.19,.06,1375U,4);
    surface_box(s,0,31,99,13,.25,.055,1374U,4);
    surface_box(s,-32,36,10,8,.25,.06,1374U,4);
    surface_box(s,32,36,10,8,.25,.06,1374U,4);

    // One long shell reads as three stations: receiving, sorting, and dispatch.
    // The lower front wall is built from individual piers around three genuine openings.
    constexpr double wall_front=1.0;
    s.box(0,-32,88,.55,.25,10.1,siding);
    for (const double x : {-44.,44.}) s.box(x,-15.5,.55,32.5,.25,10.1,siding);
    s.box(0,wall_front,88,.54,6.2,4.15,siding);
    for (const double x : {-43.6,-19.,19.,43.6}) s.box(x,wall_front,1.25,.64,.25,5.95,concrete);
    for (const double x : {-28.,0.,28.}) {
        const double opening = x==0. ? 13.8 : 16.;
        for (const double side : {-1.,1.})
            s.box(x+side*(opening*.5+.15),wall_front,.30,.58,.25,6.,steel);
        s.box(x,wall_front+.10,opening,.29,5.57,.63,steel);
    }
    for (const double x : {-13.45,13.45}) s.box(x,wall_front,13.1,.55,.25,5.95,siding);
    for (const double x : {-40.,40.}) s.box(x,wall_front,8,.55,.25,5.95,siding);
    // Folded metal roof with three low ridges and daylight strips.
    for (const double x : {-29.5,0.,29.5}) {
        gable(s,x,-15.5,29.6,34.8,10.35,11.75,1421U);
        for (const double z : {-26.,-15.5,-5.}) {
            s.box(x,z,2.4,5.1,11.75,.10,s.m.window);
            s.box(x,z,.1,5.1,11.85,.06,steel);
        }
    }
    for (const double z : {-32.95,1.95}) s.box(0,z,89.3,.18,10.25,.32,steel);
    s.box(0,1.33,84,.095,8.2,1.25,s.m.window);
    for (int panel=0; panel<=18; ++panel)
        s.box(-41.+panel*4.55,1.39,.10,.09,8.2,1.25,steel);
    s.box(0,3.45,88.6,5.05,6.35,.28,roof);
    s.box(0,6.03,88.9,.28,6.34,.31,steel);
    for (const double x : {-43.,-19.,19.,43.}) {
        s.box(x,5.65,.34,.34,.30,6.06,steel);
        s.box(x,5.65,.56,.56,.28,.62,concrete);
        s.box(x,5.65,.36,.36,.91,.21,yellow);
    }

    // Cleanly separated cart lanes under the loading canopy; long driving aisle stays clear.
    for (const double x : {-38.,-19.,-7.,7.,19.,38.}) s.box(x,12,.11,12,.255,.035,white);
    for (const double x : {-29.,0.,29.}) {
        s.box(x,24,1.25,.19,.255,.035,white);
        s.box(x,23.1,.18,1.70,.255,.035,white);
    }
    for (const double x : {-32.,32.}) {
        const auto first=s.mesh.vertices.size();
        collection_truck(s,0,0);
        batch_landfill_site::place_item(s,first,x,.03,17.,-1.57079632679,0,0);
    }
    for (const double x : {-40.,-24.,24.,40.}) s.box(x,27,5,.14,.305,.035,yellow);

    // Intake bins on the left hold distinct material streams with room to tip.
    for (int bay=0; bay<2; ++bay) {
        const double z=-23.5+10.*bay;
        s.box(-39.4,z,.48,8.0,.25,2.65,concrete);
        for (const double edge : {-1.,1.}) s.box(-34.3,z+edge*4.0,10.3,.48,.25,2.65,concrete);
        waste_heap(s,-35.,z,8.2,7.1,.255,2.6,bay==0 ? 1434U : 1435U,bay);
    }
    for (int cage=0; cage<3; ++cage) {
        const double x=-36.+cage*4.5;
        s.box(x,3.45,2.8,2.5,.255,.3,steel);
        for (const double side : {-1.,1.}) {
            s.box(x+side*1.40,3.45,.12,2.5,.55,.87,green);
            s.box(x,3.45+side*1.18,2.75,.10,1.32,.1,green);
            for (int bar=0; bar<6; ++bar)
                s.box(x-1.26+bar*.50,3.45+side*1.18,.044,.06,.57,.78,steel);
        }
        const auto glass = tint(s,.34F,.49F,.39F);
        for (int bottle=0; bottle<11; ++bottle)
            s.cylinder(x-1.+(bottle%4)*.65,2.80+(bottle/4)*.55,.15,.53,.37,glass,8);
    }

    // Visible feed hopper, belt and guarded baler behind the central opening.
    s.box(-9.2,-8,5.4,4.2,2.83,1.66,yellow);
    s.box(-9.2,-8,3.0,2.4,2.16,.69,steel);
    for (const double x : {-11.7,-6.7}) for (const double z : {-9.8,-6.2})
        s.box(x,z,.17,.18,.25,2.65,steel);
    s.box(3.,-8,19.4,2.15,2.2,.33,steel);
    s.box(3.,-8,19.4,1.78,2.53,.08,dark);
    for (int support=0; support<6; ++support) {
        const double x=-5.8+support*3.5;
        for (const double z : {-8.92,-7.08}) s.box(x,z,.14,.17,.25,1.98,steel);
        s.box(x,-8,.88,1.2,2.62,.4,support%2==0 ? green : yellow);
    }
    s.box(15.2,-8,5.2,3.8,.25,4.45,green);
    s.box(15.2,-5.95,4.1,.14,1.25,2.0,dark);
    s.box(15.2,-5.83,4.4,.17,3.3,.48,yellow);
    s.box(17.2,-10.8,1.4,1.65,.25,2.25,steel);

    // Baled PET and paper are visible under the canopy, but clear of the opening centre.
    bale_wall(s,22.1,3.15,5.3,2.4,.26,2.05,1438U);
    bale_wall(s,23.3,3.15,2.9,2.4,2.31,.95,1438U);
    bale_wall(s,39.1,3.0,5.9,2.55,.26,2.1,1439U);
    bale_wall(s,39.75,3.0,4.6,2.55,2.36,1.0,1439U);
    bale_wall(s,39.,-10,6.,2.8,.25,2.65,1440U);
    bale_wall(s,26.,-19,6.8,3,.25,2.7,1437U);
    s.box(36.5,7.3,2.8,1.6,.55,1.0,yellow);
    s.box(36.05,7.3,1.3,1.4,1.55,1.45,s.m.window);
    for (const double dz : {-.69,.69}) {
        s.box(37.85,7.3+dz,.16,.13,.34,2.68,steel);
        s.box(38.5,7.3+dz,1.45,.15,.36,.14,steel);
        for (const double x : {35.8,37.3})
            batch_landfill_site::wheel(s,x,7.3+1.23*dz,.42,.23);
    }

    // Rear return carries the dust equipment, fire equipment and actual service doors.
    for (const double x : {-27.,-21.}) {
        s.cylinder(x,-35.4,1.24,.25,5.7,steel,16);
        s.cylinder(x,-35.4,1.30,5.95,.18,green,16);
        s.box(x,-33.25,.56,3.75,5.25,.56,steel);
    }
    for (const double x : {-13.,33.}) s.box(x,-32.33,1.04,.11,.26,2.18,steel);
    s.box(36.,-32.34,2.3,.11,.42,1.12,tint(s,.59F,.25F,.19F));
    s.box(47.,-13,.85,5.0,.26,1.8,steel);
    for (const double x : {-46.6,46.6}) {
        lights(s,x,25.5);
        lights(s,x,-26.);
    }
    constexpr std::array openings{std::pair{-37.,-27.},std::pair{27.,37.}};
    perimeter_with_gates(s,99.5,79.5,openings);
    finish_waste_palette(s);
}
}
