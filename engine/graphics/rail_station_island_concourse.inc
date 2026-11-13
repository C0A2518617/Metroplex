void append_island_station_concourse(RoadRenderMesh& mesh, const rail::RailStation& station,
    double heading, double elevation, CorridorRenderLod lod) {
    using namespace rail::island_concourse;
    using station_photo::Color;
    const station_photo::Builder part{mesh, station.x, elevation, station.z, heading, 0U};
    constexpr Color concrete{.64F,.63F,.57F,1}, paving{.52F,.53F,.50F,1};
    constexpr Color stone{.80F,.79F,.72F,1}, blue{.055F,.25F,.36F,1};
    constexpr Color roof{.25F,.33F,.36F,1}, steel{.38F,.43F,.45F,1};
    constexpr Color glass{.21F,.44F,.49F,1}, light{.98F,.86F,.61F,1};
    constexpr Color green{.23F,.43F,.21F,1};
    constexpr auto concrete_material = rail_station_concrete_surface;
    constexpr auto glazing = rail_station_glazing_light_surface;
    const auto slab = [&](double u, double v, double y, double length, double width) {
        part.box(u,v,y-.26,length,width,.26,concrete,concrete_material);
    };
    const auto stairs = [&](double a, double b, double v, double low, double high,
                            double width, unsigned steps, double foundation,
                            double landing_length = 0.0, unsigned landing_after = 0U) {
        const double pitch = (std::abs(b-a)-landing_length)/steps;
        const double landing_first = stair_along(a,b,steps,landing_after,landing_length,landing_after);
        const double landing_last = stair_along(a,b,steps,landing_after,landing_length,landing_after,true);
        const double landing_floor = std::lerp(low,high,static_cast<double>(landing_after)/steps);
        const auto world = [&](double u, double lateral, double y) {
            return RailPathSample{station.x+std::cos(heading)*u-std::sin(heading)*lateral,
                station.z+std::sin(heading)*u+std::cos(heading)*lateral,elevation+y};
        };
        const auto profile = [&](double lateral, double half_width, double y, double height,
                                 const Color& tint, std::uint32_t material) {
            const auto span = [&](double start, double end, double start_height, double end_height) {
                offset_prism(mesh,world(start,lateral,start_height),world(end,lateral,end_height),
                    0.,half_width,y,height,tint.data(),rail_station_visual_code,0U,
                    material<<road_render_surface_shift);
            };
            if (landing_length>0.0) {
                span(a,landing_first,low,landing_floor);
                span(landing_first,landing_last,landing_floor,landing_floor);
                span(landing_last,b,landing_floor,high);
            } else span(a,b,low,high);
        };
        if(lod==CorridorRenderLod::Far) {
            profile(v,width*.5,-.19,.19,stone,concrete_material);
        } else for (unsigned step=0; step<steps; ++step) {
            const double first=stair_along(a,b,steps,step,landing_length,landing_after,true);
            const double last=stair_along(a,b,steps,step+1U,landing_length,landing_after);
            const double u=(first+last)*.5;
            const double top=std::lerp(low,high,static_cast<double>(step+1U)/steps);
            const double bottom=std::max(foundation,top-.42);
            part.box(u,v,bottom,pitch,width,top-bottom,stone,concrete_material);
            if(lod==CorridorRenderLod::Near)
                part.box(u+std::copysign(pitch*.40,a-b),v,top,.055,width,.012,roof);
        }
        if (landing_length>0.0 && lod!=CorridorRenderLod::Far)
            part.box((landing_first+landing_last)*.5,v,landing_floor-.42,
                landing_length,width,.42,stone,concrete_material);
        for(double side:{-1.0,1.0}) {
            const double lateral=v+side*(width*.5-.055);
            const unsigned post_intervals=lod==CorridorRenderLod::Far?2U:6U;
            for(unsigned post=0;post<=post_intervals;++post) {
                const unsigned step=post*steps/post_intervals;
                const double u=stair_along(a,b,steps,step,landing_length,landing_after);
                const double height=std::lerp(low,high,static_cast<double>(step)/steps);
                part.box(u,lateral,height,.065,.065,.92,steel);
            }
            profile(lateral,.035,.92,.055,steel,rail_station_brushed_metal_surface);
            if(lod!=CorridorRenderLod::Far)
                profile(lateral,.072,-.24,.31,blue,rail_station_painted_metal_surface);
        }
    };
    const auto lift = [&](double u,double v,double base,double length,double width,double top) {
        const double height=top-base;
        part.box(u-length*.5,v,base,.12,width,height,stone);
        for(double side:{-1.0,1.0}) {
            part.box(u,v+side*width*.5,base,length,.12,height,glass,glazing);
            for(double end:{-1.0,1.0})
                part.box(u+end*length*.5,v+side*width*.5,base,.13,.13,height,blue);
            for(const double landing:{base,bridge_floor})
                part.box(u+length*.5,v+side*.37,landing,.12,.72,2.15,steel,
                    rail_station_brushed_metal_surface);
        }
        part.box(u+length*.5,v,base+2.15,.12,width,bridge_floor-base-2.15,glass,glazing);
        part.box(u+length*.5,v,bridge_floor+2.15,.12,width,top-bridge_floor-2.15,stone);
        part.box(u,v,top,length+.16,width+.16,.19,roof);
    };

    const double public_first=public_stair_top;
    const double public_last=1.70;
    slab((public_first+public_last)*.5,0.,bridge_floor,public_last-public_first,bridge_half_span*2.);
    slab((public_last+platform_stair_top)*.5,0.,bridge_floor,
        platform_stair_top-public_last,5.05);
    part.box((public_first+public_last)*.5,0.,bridge_floor+2.68,
        public_last-public_first+.24,bridge_half_span*2.+.36,.20,roof,rail_station_corrugated_steel_surface);
    part.box(4.75,0.,bridge_floor+2.68,6.65,5.38,.22,roof,rail_station_corrugated_steel_surface);
    for(double v:{-4.55,-1.55,1.55,4.55}) {
        part.box(public_first,v,bridge_floor+.60,.09,2.88,1.73,glass,glazing);
        part.box(public_first,v-1.48,bridge_floor,.15,.13,2.68,blue);
    }
    part.box(public_first,0.,bridge_floor+.04,.16,13.70,.56,stone);
    for(const double side:{-1.0,1.0}) {
        for(double v:{4.55,7.45}) {
            part.box(public_last,side*v,bridge_floor+.60,.09,2.80,1.73,glass,glazing);
            part.box(public_last,side*(v-1.44),bridge_floor,.15,.13,2.68,blue);
        }
        part.box(public_last,side*5.67,bridge_floor+.04,.16,6.46,.56,stone);
        part.box(4.78,side*2.50,bridge_floor+.60,6.36,.09,1.73,glass,glazing);
        for(double u:{1.7,3.8,6.0,7.94})
            part.box(u,side*2.50,bridge_floor,.14,.14,2.68,blue);
        part.box(4.78,side*2.50,bridge_floor,6.36,.12,.60,stone);

        const double plaza_depth=entrance_lateral-forecourt_inner;
        const double plaza_lateral=side*(entrance_lateral+forecourt_inner)*.5;
        part.box((forecourt_first+forecourt_last)*.5,plaza_lateral,-.14,
            forecourt_last-forecourt_first,plaza_depth,ground_floor+.14,paving,concrete_material);
        for(double u:{-13.8,-10.2,-6.5,-2.8}) {
            const double fraction=std::clamp((u-public_stair_bottom)/(public_stair_top-public_stair_bottom),0.,1.);
            const double shelter=std::lerp(3.35,bridge_floor+2.66,fraction);
            for(double margin:{-.5,.5})
                part.box(u,side*public_stair_lateral+margin*(public_stair_width+.26),ground_floor,
                    .16,.16,shelter-ground_floor,steel);
        }
        // Continuous sloping shelter kept above both walking envelopes.
        const auto shelter_end = [&](double u,double height) {
            return RailPathSample{station.x+std::cos(heading)*u-std::sin(heading)*side*public_stair_lateral,
                station.z+std::sin(heading)*u+std::cos(heading)*side*public_stair_lateral,elevation+height};
        };
        offset_prism(mesh,shelter_end(public_stair_bottom,3.36),shelter_end(public_stair_top,bridge_floor+2.64),
            0.,(public_stair_width+.58)*.5,0.,.18,roof.data(),rail_station_visual_code,0U,
            rail_station_corrugated_steel_surface<<road_render_surface_shift);
        stairs(public_stair_bottom,public_stair_top,side*public_stair_lateral,
            ground_floor,bridge_floor,public_stair_width,public_stair_steps,ground_floor,
            public_stair_landing_length,public_stair_landing_after);
        slab(.72,side*9.79,bridge_floor,4.35,1.85);
        part.box(.72,side*10.76,bridge_floor+.02,4.35,.09,1.06,blue);
        part.box(-.98,side*6.78,ground_floor,.47,.43,bridge_floor-ground_floor,steel);
        lift(side_lift_along,side*side_lift_lateral,ground_floor,1.80,1.82,bridge_floor+2.61);

        part.box(public_stair_bottom-.88,side*11.26,2.80,4.0,2.35,.17,blue);
        part.box(public_stair_bottom-.88,side*12.16,2.54,3.85,.15,.33,blue);
        for(double u:{public_stair_bottom-2.73,public_stair_bottom+.97})
            part.box(u,side*12.10,ground_floor,.16,.16,2.64,steel);
        part.box(public_stair_bottom-1.15,side*10.60,ground_floor,.30,3.58,.018,
            station_photo::yellow,rail_station_tactile_stripe_surface);
        part.box(-6.8,side*11.20,ground_floor,3.8,1.44,.49,concrete,concrete_material);
        part.box(-6.8,side*11.20,ground_floor+.49,3.6,1.22,.19,green);
        station_photo::linked_bench(part,-3.2,side*11.18,ground_floor,side,lod);
        if(lod==CorridorRenderLod::Near) {
            const double x=station.x+std::cos(heading)*(public_stair_bottom-.88)-std::sin(heading)*side*12.26;
            const double z=station.z+std::sin(heading)*(public_stair_bottom-.88)+std::cos(heading)*side*12.26;
            rail_name_text(mesh,station_name_label(station.name),x,z,elevation+2.61,
                heading+(side>0?std::numbers::pi:0.),3.54,.18,light.data(),rail_station_visual_code,
                rail_station_sign_light_surface,.006);
        }
    }
    for(double v:{-1.38,1.38}) {
        part.box(.11,v,bridge_floor,.81,.33,.97,steel,rail_station_brushed_metal_surface);
        part.box(.11,v,bridge_floor+.96,.56,.27,.08,blue);
        if(lod==CorridorRenderLod::Near)
            part.box(-.04,v,bridge_floor+1.04,.16,.15,.023,green,rail_station_display_surface);
    }
    part.box(1.10,0.,bridge_floor+2.20,.20,2.60,.38,blue);
    if(lod==CorridorRenderLod::Near) {
        const double u=.995;
        rail_name_text(mesh,"1  |  2",station.x+std::cos(heading)*u,station.z+std::sin(heading)*u,
            elevation+bridge_floor+2.28,heading+std::numbers::pi*.5,2.30,.23,light.data(),
            rail_station_visual_code,rail_station_sign_light_surface,.006);
    }
    stairs(platform_stair_bottom,platform_stair_top,0.,rail::rail_station_boarding_height,
        bridge_floor,platform_stair_width,platform_stair_steps,rail::rail_station_boarding_height);
    part.box(8.65,0.,bridge_floor+2.50,1.10,platform_stair_width+.42,.20,roof,
        rail_station_corrugated_steel_surface);
    lift(platform_lift_along,0.,rail::rail_station_boarding_height,platform_lift_length,
        platform_lift_width,bridge_floor+2.62);
}
