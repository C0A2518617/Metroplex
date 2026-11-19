        if (asset_utility_capture && quality_index>=0) {
            graphics::RoadRenderMesh specimen;
            if (has_quality_scene) {
                specimen=build_quality_scene();
            } else if(cities2_comparison_requested) {
                cities2_scene.emplace(app::cities2_comparison::build(growable_building_catalog,runtime_paths.asset_root,terrain_heightfield));
                std::filesystem::create_directories(asset_utility_capture_dir);
                std::ofstream proof(asset_utility_capture_dir/"cities2_scene.tsv");
                const auto& scene=*cities2_scene;const auto eye=scene.camera.eye_position();
                proof<<"buildings\t"<<scene.buildings.size()<<"\ntemplates\t"<<scene.unique_templates
                    <<"\nstationPorts\t"<<scene.station_ports<<"\napproaches\t"<<scene.approach_segments
                    <<"\ntrainCars\t"<<scene.static_train.cars.size()<<"\nservices\t"<<scene.railway.services.size()
                    <<"\nvertices\t"<<scene.mesh.vertices.size()<<"\nindices\t"<<scene.mesh.indices.size()
                    <<"\neye\t"<<eye[0]<<'\t'<<eye[1]<<'\t'<<eye[2]<<"\n";
                for(const auto& building:scene.buildings)proof<<std::quoted(building.name)<<'\t'
                    <<assets::to_string(building.revision.id)<<'\t'<<building.revision.revision<<'\n';
                specimen=std::move(cities2_scene->mesh);
            } else if (quality_kind==L"streetscape" && quality_index<3) {
                for (int tz=-8;tz<=8;++tz) for (int tx=-8;tx<=8;++tx)
                    (void)terrain_heightfield.ensure_resident({tx,tz});
                transport::RoadNetworkSource roads;
                (void)roads.add_node({1,{-60,0},{}});(void)roads.add_node({2,{60,0},{}});
                transport::RoadSourceSegment road;road.id=1;road.from_node=1;road.to_node=2;
                road.geometry={{-60,0},{60,0}};road.directionality=transport::RoadDirectionality::OneWay;
                (void)roads.add_segment(road);
                if (quality_index==0) {
                    specimen=graphics::build_road_segment_mesh(roads,*roads.find_segment(1),nullptr,&terrain_heightfield,
                        &corridor::built_in_runtime_corridor(corridor::BuiltInCorridorPreset::JapaneseOneLane));
                } else {
                    rail::RailNetwork tracks;
                    if (quality_index==1) {
                        const std::array<RailWorldPoint,2> path{{{-100,0},{100,0}}};
                        const auto samples=rail::sample_vertical_alignment_path<RailWorldPoint>(path);
                        const double ground=terrain_heightfield.sample_render_height(-100,0);
                        const auto heights=rail::vertical_alignment_heights<RailWorldPoint>(samples,ground,ground+6);
                        std::vector<rail::RailTrackPlacementRequest> requests;
                        for (std::size_t i=1;i<samples.size();++i) {
                            rail::RailTrackPlacementRequest r{samples[i-1].x,samples[i-1].y,samples[i].x,samples[i].y,
                                rail::RailElevationMode::Elevated,false,.06};
                            r.start_elevation=heights[i-1];r.end_elevation=heights[i];requests.push_back(r);
                        }
                        if (!tracks.build_tracks_atomic(requests,terrain_heightfield).success())
                            throw std::runtime_error("graded railway fixture failed");
                    } else {
                        if (!tracks.build_track({-2.2,-60,-2.2,60},terrain_heightfield).success() ||
                            !tracks.build_track({2.2,-60,2.2,60},terrain_heightfield).success())
                            throw std::runtime_error("fenced railway fixture failed");
                    }
                    specimen=graphics::build_rail_mesh(tracks,0,&terrain_heightfield,nullptr,quality_index==2?&roads:nullptr);
                    if (quality_index==2) (void)append_rail_preview_mesh(specimen,graphics::build_road_segment_mesh(roads,*roads.find_segment(1),nullptr,&terrain_heightfield));
                }
            } else if (quality_kind==L"track" && quality_index<6) {
                if (terrain_heightfield.config().fixture != terrain::TerrainFixture::Flat)
                    throw std::runtime_error("track capture requires --flat-terrain");
                for (int tz=-8;tz<=8;++tz) for (int tx=-8;tx<=8;++tx)
                    (void)terrain_heightfield.ensure_resident({tx,tz});
                rail::RailNetwork tracks;
                if (quality_index==5) {
                    // 60-degree, 150 m radius arc, sampled into short chords,
                    // with 60 m tangent approaches at either end.
                    // A tight curve carries a shorter train, and the arc is widened so the
                    // whole formation stays on it (150 m keeps the original 60 degrees, 4 cars).
                    const double radius=quality_curve_radius;
                    const std::size_t car_count=radius<80.0 ? 2U : 4U;
                    constexpr int segments=16;
                    const double half_angle=std::clamp((car_count*21.0+20.0)/(2.0*radius),std::numbers::pi/6.0,1.4);
                    const auto arc=[radius](double angle) {
                        return RailWorldPoint{radius*std::sin(angle),radius*(1.0-std::cos(angle))};
                    };
                    std::vector<RailWorldPoint> points;
                    const auto start=arc(-half_angle), end=arc(half_angle);
                    points.push_back({start.x-60.0*std::cos(half_angle),start.y+60.0*std::sin(half_angle)});
                    for (int i=0;i<=segments;++i)
                        points.push_back(arc(-half_angle+2.0*half_angle*i/segments));
                    points.push_back({end.x+60.0*std::cos(half_angle),end.y+60.0*std::sin(half_angle)});
                    for (const auto& point:points)
                        for (double dx: {-8.,0.,8.}) for (double dz: {-8.,0.,8.})
                            (void)terrain_heightfield.ensure_resident(terrain_heightfield.page_coord(point.x+dx,point.y+dz));
                    std::vector<rail::RailTrackPlacementRequest> requests;
                    for (std::size_t i=1;i<points.size();++i)
                        requests.push_back({points[i-1].x,points[i-1].y,points[i].x,points[i].y});
                    const auto built=tracks.build_tracks_atomic(requests,terrain_heightfield);
                    if (!built.success()) throw std::runtime_error("curved track fixture failed: "+built.error);
                    specimen=graphics::build_rail_mesh(tracks,0,&terrain_heightfield,nullptr,nullptr,
                        graphics::CorridorRenderLod::Near,true,false);
                    // The perimeter fence obscures the low comparison view.
                    // Fence triangles carry the renderer's existing marker.
                    std::vector<std::uint32_t> visible_indices;
                    visible_indices.reserve(specimen.indices.size());
                    for (std::size_t i=0;i+2<specimen.indices.size();i+=3) {
                        const auto a=specimen.indices[i],b=specimen.indices[i+1],c=specimen.indices[i+2];
                        if ((specimen.vertices[a].asset_material & graphics::rail_perimeter_fence_marker) ||
                            (specimen.vertices[b].asset_material & graphics::rail_perimeter_fence_marker) ||
                            (specimen.vertices[c].asset_material & graphics::rail_perimeter_fence_marker)) continue;
                        visible_indices.insert(visible_indices.end(),{a,b,c});
                    }
                    specimen.indices=std::move(visible_indices);
                    const auto& cant=graphics::rail_cant_profile(tracks);
                    const double ground=terrain_heightfield.sample_render_height(0,0);
                    const assets::AssetRevision ref{assets::make_test_asset_uuid(42),1};
                    auto train=rail::make_orange_line_commuter_preset(ref);
                    train.cars.resize(car_count);
                    std::vector<graphics::RailPresetPlacement> placements;
                    double cursor=-rail::train_formation_body_span(train)*.5;
                    for (const auto& car:train.cars) {
                        const double center=cursor+car.length*.5;
                        const auto sample=[&](double offset) {
                            const auto point=arc((center+offset)/radius);
                            graphics::RailVehicleRenderFrame frame{point.x,point.y,ground,(center+offset)/radius,0.,0.};
                            double best=1.e30;
                            for (const auto& edge:tracks.edges()) {
                                const auto* e=cant.edge(edge.id); if (!e) continue;
                                const double t=std::clamp(((point.x-e->x)*e->dx+(point.y-e->z)*e->dz)/(e->length*e->length),0.,1.);
                                const double x=e->x+e->dx*t,z=e->z+e->dz*t;
                                const double distance=std::hypot(point.x-x,point.y-z);
                                if (distance<best) {
                                    best=distance; frame.x=x; frame.z=z;
                                    const double sign=std::cos(frame.heading)*e->dx+std::sin(frame.heading)*e->dz>=0. ? 1. : -1.;
                                    frame.roll=sign*std::asin(cant.cross_level(edge.id,t)/(2.*rail::rail_head_center_offset));
                                }
                            }
                            return frame;
                        };
                        graphics::RailPresetPlacement placement;
                        const double bogie=std::min(6.35,car.length*.33);
                        const std::array<double,7> offsets{0.,-bogie,bogie,-bogie-.82,-bogie+.82,bogie-.82,bogie+.82};
                        for (std::size_t i=0;i<offsets.size();++i) placement.rig.frames[i]=sample(offsets[i]);
                        for (const auto group: {std::array<std::size_t,3>{1,3,4},{2,5,6},{0,1,2}}) {
                            auto& frame=placement.rig.frames[group[0]];
                            const auto a=placement.rig.frames[group[1]],b=placement.rig.frames[group[2]];
                            frame.x=(a.x+b.x)*.5; frame.z=(a.z+b.z)*.5;
                            frame.elevation=(a.elevation+b.elevation)*.5;
                            frame.heading=std::atan2(b.z-a.z,b.x-a.x); frame.roll=(a.roll+b.roll)*.5;
                        }
                        placement.rig.active=true;
                        const auto& body=placement.rig.frames[0];
                        placement.x=body.x; placement.z=body.z; placement.elevation=body.elevation;
                        placement.heading_radians=body.heading;
                        placements.push_back(placement);
                        cursor+=car.length+rail::train_coupling_gap_metres;
                    }
                    if (!append_rail_preview_mesh(specimen,graphics::build_commuter_train_visual(train,placements)))
                        throw std::runtime_error("curved train fixture failed");
                } else if (quality_index==0) {
                    if (!tracks.build_track({0,-60,0,60},terrain_heightfield).success())
                        throw std::runtime_error("single track fixture failed");
                } else if (quality_index==1 && (!tracks.build_track({-2.2,-60,-2.2,60},terrain_heightfield).success() ||
                           !tracks.build_track({2.2,-60,2.2,60},terrain_heightfield).success())) {
                    throw std::runtime_error("double track fixture failed");
                } else if (quality_index>=2) {
                    const auto mode=quality_index==4 ? rail::RailElevationMode::Bridge : rail::RailElevationMode::Elevated;
                    const double height=terrain_heightfield.sample_render_height(0,0)+7.0;
                    const auto add_track=[&](double x) {
                        rail::RailTrackPlacementRequest request{x,-60,x,60,mode,false};
                        request.start_elevation=height; request.end_elevation=height;
                        if (!tracks.build_track(request,terrain_heightfield).success())
                            throw std::runtime_error("elevated or bridge track fixture failed");
                    };
                    if (quality_index==2) add_track(0);
                    else { add_track(-2.2); add_track(2.2); }
                }
                if (quality_index!=5) specimen=graphics::build_rail_mesh(tracks,0,&terrain_heightfield,nullptr,nullptr,
                    graphics::CorridorRenderLod::Near,true,true,true);
            } else if (quality_kind==L"rail-grade" && quality_index<3) {
                // Diagnostic specimen only: the same placement validation and
                // permanent renderer used by live signed-height construction.
                // 0 surface -> viaduct; 1 surface -> tunnel; 2 viaduct -> tunnel.
                if (terrain_heightfield.config().fixture != terrain::TerrainFixture::Flat)
                    throw std::runtime_error("rail-grade capture requires --flat-terrain");
                rail::RailNetwork tracks;
                const double half_length=quality_index==2 ? 150.0 : 100.0;
                const std::array<RailWorldPoint,2> endpoints{{{-half_length,0},{half_length,0}}};
                const auto samples=rail::sample_vertical_alignment_path<RailWorldPoint>(endpoints);
                // Residency uses page coordinates, not world metres. With the
                // product's 0.5 m samples, eight pages cover only 128 m and the
                // 300 m mixed-grade specimen starts outside that old square.
                // Ensure the actual route and its formation shoulder instead.
                for (const auto& point : samples) {
                    for (const double lateral : {-8.0,0.0,8.0})
                        (void)terrain_heightfield.ensure_resident(
                            terrain_heightfield.page_coord(point.x,point.y+lateral));
                }
                const double ground=terrain_heightfield.sample_render_height(0,0);
                const auto heights=rail::vertical_alignment_heights<RailWorldPoint>(samples,
                    ground+(quality_index==2 ? 6.0 : 0.0),ground+(quality_index==0 ? 6.0 : -6.0));
                std::vector<rail::RailTrackPlacementRequest> requests;
                for(std::size_t i=1;i<samples.size();++i) {
                    rail::RailTrackPlacementRequest request{samples[i-1].x,samples[i-1].y,
                        samples[i].x,samples[i].y,rail::RailElevationMode::Surface,false,.12};
                    request.start_elevation=heights[i-1];request.end_elevation=heights[i];
                    request.automatic_structure=true;requests.push_back(request);
                }
                terrain::TerrainEditResult rail_earthwork;
                const auto built=tracks.build_tracks_with_earthworks_atomic(requests,terrain_heightfield,rail_earthwork);
                if(!built.success()) throw std::runtime_error("rail-grade capture construction failed: "+built.error);
                for(std::size_t i=0;i<built.segments.size();++i) {
                    if(built.segments[i].applied_mode == rail::RailElevationMode::Underground &&
                        (i==0 || built.segments[i-1].applied_mode != rail::RailElevationMode::Underground)) {
                        rail_grade_capture_portal_x=requests[i].start_x;
                        break;
                    }
                }
                specimen=graphics::build_rail_mesh(tracks,0,&terrain_heightfield);
                core::log_format(core::LogLevel::Info,
                    "Rail grade specimen {}: {} physical edges, start {:.2f} m, end {:.2f} m, portal x {:.2f}",
                    quality_index,tracks.edges().size(),heights.front(),heights.back(),
                    rail_grade_capture_portal_x.value_or(0.0));
                core::log_format(core::LogLevel::Info,
                    "Rail grade datum: ground {:.2f}, railhead at quarter {:.2f}, middle {:.2f}, three-quarter {:.2f}; real cut earthworks, tunnel cover 5.90 m; no mesh recentering",
                    ground,heights[heights.size()/4],heights[heights.size()/2],heights[heights.size()*3/4]);
            } else if (quality_kind==L"tree" && quality_index<4) {
                specimen=graphics::build_terrain_tree_specimen(17ULL|
                    (static_cast<std::uint64_t>(quality_index&3U)<<31U));
            } else if (quality_kind==L"tree-prototype" && quality_index<4) {
                specimen=graphics::build_terrain_tree_prototype(
                    static_cast<unsigned>(quality_index));
            } else if (quality_kind==L"pedestrian-style" && quality_index<10) {
                specimen=graphics::build_road_citizen_style_specimen(
                    static_cast<std::uint32_t>(quality_index));
            } else if (quality_kind==L"forest-lod" && quality_index<8) {
                specimen=graphics::build_terrain_forest_lod_prototype(
                    quality_index<4 ? graphics::TerrainVegetationLod::MidCluster :
                        graphics::TerrainVegetationLod::FarCanopy,
                    static_cast<unsigned>(quality_index&3));
            } else if (quality_kind==L"vehicle-style" && quality_index<8) {
                const auto paint=quality_vehicle_paint ? quality_vehicle_paint->color :
                    std::array<float,4>{.22F,.48F,.72F,1.0F};
                specimen=graphics::build_parked_road_vehicle_visual(
                    static_cast<std::uint8_t>(quality_index),0,0,0,0,paint,quality_lod);
            } else if (quality_kind==L"placed-prop" && quality_index<=static_cast<int>(world::PropKind::Boardwalk)) {
                specimen=graphics::build_placed_prop_mesh({1,
                    static_cast<world::PropKind>(quality_index),0,0,0},0);
            } else if (quality_kind==L"parcel-prop" &&
                    quality_index<static_cast<int>(graphics::ParcelLifePropFamilyCount)) {
                specimen=graphics::build_parcel_life_prop_specimen(
                    static_cast<graphics::ParcelLifePropFamily>(quality_index));
            } else if (quality_kind==L"corridor" && quality_index<10) {
                transport::RoadNetworkSource roads;
                (void)roads.add_node({1,{-60,0},{}});(void)roads.add_node({2,{60,0},{}});
                transport::RoadSourceSegment road;road.id=1;road.from_node=1;road.to_node=2;
                road.geometry={{-60,0},{60,0}};(void)roads.add_segment(road);
                specimen=graphics::build_road_segment_mesh(roads,*roads.find_segment(1),nullptr,
                    nullptr,&corridor::built_in_runtime_corridor(
                        static_cast<corridor::BuiltInCorridorPreset>(quality_index)));
            } else if (quality_kind==L"road-structure" && quality_index<4) {
                if(quality_index<2) {
                    graphics::append_bridge_pier(specimen,
                        quality_index==0?graphics::BridgePierStyle::Cantilever:
                            graphics::BridgePierStyle::Portal,
                        {0,0},{1,0},0,7,6,true);
                } else {
                    for(int tz=-2;tz<=2;++tz) for(int tx=-2;tx<=2;++tx)
                        (void)terrain_heightfield.ensure_resident({tx,tz});
                    transport::RoadNetworkSource roads;
                    (void)roads.add_node({1,{-60,0},{}});(void)roads.add_node({2,{60,0},{}});
                    transport::RoadSourceSegment road;road.id=1;road.from_node=1;road.to_node=2;
                    road.geometry={{-60,0},{60,0}};road.grade=transport::RoadGrade::GradeSeparated;
                    road.elevation_mode=transport::RoadElevationMode::Fixed;
                    road.fixed_elevation=road.fixed_elevation_end=quality_index==2?8.0:-6.0;
                    (void)roads.add_segment(road);
                    specimen=graphics::build_road_segment_mesh(roads,*roads.find_segment(1),nullptr,
                        &terrain_heightfield,&corridor::built_in_runtime_corridor(
                            corridor::BuiltInCorridorPreset::Japanese4Lane));
                    if(quality_index==3 && !specimen.vertices.empty()) {
                        const auto minimum=std::min_element(specimen.vertices.begin(),specimen.vertices.end(),
                            [](const auto& a,const auto& b){return a.position[1]<b.position[1];});
                        graphics::transform_asset_preview_mesh(specimen,0,
                            1.0-static_cast<double>(minimum->position[1]),0,0);
                    }
                }
            } else if (quality_kind==L"rail-extra" && quality_index<10) {
                rail::RailNetwork fixture;
                for (int tz=-2;tz<=2;++tz) for (int tx=-2;tx<=2;++tx)
                    (void)terrain_heightfield.ensure_resident({tx,tz});
                if(quality_index<4) {
                    const auto mode=quality_index<2?rail::RailElevationMode::Elevated:
                        rail::RailElevationMode::Underground;
                    const auto layout=(quality_index&1)?rail::RailStationLayout::CentralTenCar:
                        rail::RailStationLayout::LocalThreeCar;
                    if(!fixture.add_station(0,0,"Quality station",terrain_heightfield,2,mode,{},layout))
                        throw std::runtime_error("extra station placement failed");
                } else if (quality_index==4) {
                    if(fixture.add_depot(0,0,terrain_heightfield,8,0.0)==0)
                        throw std::runtime_error("depot placement failed");
                } else if (quality_index<7) {
                    const auto mode=quality_index==5 ? rail::RailElevationMode::Surface :
                        rail::RailElevationMode::Elevated;
                    if(!fixture.add_station(0,0,"桜川",terrain_heightfield,1,mode,{},
                            rail::RailStationLayout::IslandTwoTrack, 0.0,
                            rail::rail_station_platform_length_for_cars(rail::island_concourse::default_cars), true))
                        throw std::runtime_error("island station placement failed");
                } else {
                    const std::size_t lane_count = quality_index==8 ? 4U : 2U;
                    const auto mode = quality_index==9 ? rail::RailElevationMode::Bridge :
                        rail::RailElevationMode::Elevated;
                    const double height = terrain_heightfield.sample_render_height(0,0) + 6.0;
                    rail::RailPlayerBundleRequest bundle{};
                    bundle.lane_count = lane_count;
                    for (int x = -30; x <= 30; x += 15)
                        bundle.centreline.push_back({static_cast<double>(x), 0.0});
                    std::vector<rail::RailTrackPlacementRequest> requests;
                    for (std::size_t lane = 0; lane < lane_count; ++lane) {
                        const double z = (static_cast<double>(lane) - (lane_count - 1.0) * 0.5) *
                            rail::rail_bundle_spacing_metres;
                        for (int x = -30; x < 30; x += 15) {
                            rail::RailTrackPlacementRequest request{static_cast<double>(x), z,
                                static_cast<double>(x + 15), z, mode, false};
                            request.start_elevation = height;
                            request.end_elevation = height;
                            requests.push_back(request);
                            bundle.request_lanes.push_back(static_cast<std::uint8_t>(lane));
                        }
                    }
                    terrain::TerrainEditResult edit;
                    const auto built = fixture.build_tracks_with_earthworks_atomic(requests, terrain_heightfield,
                        edit, nullptr, {}, &bundle);
                    if (!built.success())
                        throw std::runtime_error("bundle structure fixture failed: " + built.error + " status=" + std::to_string(static_cast<int>(built.status)) + " segment=" + std::to_string(built.failed_segment));
                }
                specimen=graphics::build_rail_mesh(fixture,0,&terrain_heightfield);
                if(quality_index==2 || quality_index==3) {
                    const auto minimum=std::min_element(specimen.vertices.begin(),specimen.vertices.end(),
                        [](const auto& a,const auto& b){return a.position[1]<b.position[1];});
                    if(minimum!=specimen.vertices.end()) graphics::transform_asset_preview_mesh(specimen,0,
                        1.0-static_cast<double>(minimum->position[1]),0,0);
                }
            } else if (quality_kind==L"riparian-prop" && quality_index<5) {
                if(quality_index<2) graphics::append_riparian_reeds(specimen,0,0,0,
                    quality_index==0?1.2:.8,quality_index==0?.5:.65,17,
                    static_cast<unsigned>(quality_index));
                else graphics::append_riparian_stone(specimen,0,0,0,17,
                    static_cast<unsigned>(quality_index-2));
            } else if (quality_kind==L"pedestrian" && quality_index==5) {
                transport::RoadNetworkSource road;
                (void)road.add_node({1,{-16,0},{}});(void)road.add_node({2,{16,0},{}});
                (void)road.add_segment({7,1,2,transport::RoadProfile::Local,
                    transport::RoadDirectionality::TwoWay,128,1,{}});
                const std::array activity{transport::RoadSegmentTrafficStats{7,2,48,36,84,.38,.29,.67}};
                graphics::RoadActivityConfig options;
                options.maximum_vehicles=0;options.maximum_pedestrians=6;options.maximum_flow_ribbons=0;
                specimen=graphics::build_representative_road_activity(road,activity,12,nullptr,nullptr,options);
                (void)append_rail_preview_mesh(specimen,graphics::build_road_segment_mesh(
                    road,*road.find_segment(7),nullptr,nullptr));
            } else if (quality_kind==L"pedestrian" && quality_index<5) {
                graphics::product::Builder person{specimen,0,0,0,0,50};
                graphics::product::append_pedestrian(person,quality_index*.135,17,
                    {.20F,.34F,.48F,1},quality_index!=4);
            } else if (quality_kind==L"road-vehicle" && quality_index<5) {
                transport::RoadNetworkSource road;
                (void)road.add_node({1,{-100,0},{}});(void)road.add_node({2,{100,0},{}});
                transport::RoadSourceSegment segment;segment.id=1;segment.from_node=1;segment.to_node=2;
                segment.geometry={{-100,0},{100,0}};
                (void)road.add_segment(segment);
                graphics::RoadActivityConfig options;
                options.maximum_vehicles=1;options.maximum_pedestrians=0;options.maximum_flow_ribbons=0;
                const std::array<transport::RoadSegmentTrafficStats,1> activity{{{1,1,10,0,10,.2,0,.2}}};
                specimen=graphics::build_representative_road_activity(road,activity,(quality_index<3?quality_index:0)*.1,
                    nullptr,nullptr,options);
                // Same geometry/light/camera for dark and light paint material
                // regression. Only painted surfaces change, never tyres/glass.
                if(quality_index>=3) for(auto& vertex:specimen.vertices) {
                    if((vertex.road_flags&graphics::vehicle_material_mask)!=graphics::vehicle_material_paint) continue;
                    const float paint=quality_index==3 ? .018F : .78F;
                    vertex.color[0]=paint;vertex.color[1]=paint;vertex.color[2]=paint;
                }
            } else if (quality_kind==L"train-car" && quality_index<4) {
                const assets::AssetRevision ref{assets::make_test_asset_uuid(42),1};
                auto train=rail::make_orange_line_commuter_preset(ref);
                // Keep a valid cab + motor-car pair, not a powerless trailer
                // that the normal asset validator correctly rejects.
                train.cars.resize(quality_index==3?4U:2U);
                graphics::RailPresetPlacement placement;
                placement.door_open=quality_index==0||quality_index==3?0:1;
                placement.door_side=1;placement.wheel_travel=quality_index*.1;
                specimen=graphics::build_commuter_train_visual(train,placement);
            } else if (quality_kind==L"japan-baseline-street" && quality_index==0) {
                constexpr std::array<std::size_t,6> indices{0,3,8,45,56,42};
                std::string error;
                if (!graphics::build_growable_building_mixed_street_mesh(
                        growable_building_catalog,runtime_paths.asset_root,indices,
                        specimen,&error)) throw std::runtime_error(error);
            } else if (quality_kind==L"growable" &&
                       static_cast<std::size_t>(quality_index)<growable_building_catalog.size()) {
                std::string error;
                if (!graphics::build_growable_building_gallery_page_mesh(growable_building_catalog,
                    runtime_paths.asset_root,static_cast<std::size_t>(quality_index),1U,
                    specimen,nullptr,&error,false,quality_appearance,quality_reference_revision))
                    throw std::runtime_error(error);
            } else if (quality_kind==L"business-street" && quality_index<8) {
                constexpr std::array<std::size_t,8> indices{8,9,10,22,23,24,45,56};
                std::string error;
                if (!graphics::build_growable_building_street_mesh(growable_building_catalog,
                        runtime_paths.asset_root,indices[quality_index],specimen,&error))
                    throw std::runtime_error(error);
            } else if (quality_kind==L"business" && quality_index<8) {
                constexpr std::array<std::size_t,8> indices{8,9,10,22,23,24,45,56};
                std::string error;
                if (!graphics::build_growable_building_gallery_page_mesh(growable_building_catalog,
                    runtime_paths.asset_root,indices[quality_index],1,specimen,nullptr,&error)) throw std::runtime_error(error);
            } else if (quality_kind==L"commercial-anchor-street" && quality_index<3) {
                constexpr std::array<std::size_t,3> indices{58,59,60};
                std::string error;
                if (!graphics::build_growable_building_street_mesh(growable_building_catalog,
                        runtime_paths.asset_root,indices[quality_index],specimen,&error))
                    throw std::runtime_error(error);
            } else if (quality_kind==L"commercial-anchor" && quality_index<3) {
                constexpr std::array<std::size_t,3> indices{58,59,60};
                std::string error;
                if (!graphics::build_growable_building_gallery_page_mesh(growable_building_catalog,
                    runtime_paths.asset_root,indices[quality_index],1U,specimen,nullptr,&error))
                    throw std::runtime_error(error);
            } else if (quality_kind==L"house-street" && quality_index<8) {
                // Published low-density Japanese homes. Keep the explicit
                // append-only catalogue IDs stable so captures remain directly
                // comparable as the asset catalogue grows.
                constexpr std::array<std::size_t,8> indices{0,1,2,36,37,38,43,44};
                std::string error;
                if (!graphics::build_growable_building_street_mesh(growable_building_catalog,
                        runtime_paths.asset_root,indices[quality_index],specimen,&error))
                    throw std::runtime_error(error);
            } else if (quality_kind==L"house" && quality_index<8) {
                constexpr std::array<std::size_t,8> indices{0,1,2,36,37,38,43,44};
                std::string error;
                if (!graphics::build_growable_building_gallery_page_mesh(growable_building_catalog,
                        runtime_paths.asset_root,indices[quality_index],1U,specimen,nullptr,&error))
                    throw std::runtime_error(error);
            } else if (quality_kind==L"utility" && quality_index<14) {
                specimen=graphics::build_utility_facility_mesh(
                    static_cast<ui::UtilityFacilityKind>(quality_index),0,0,0,nullptr);
            } else if (quality_kind==L"civic" && quality_index<8) {
                civic::CivicFacility f; f.id=1;
                f.service=static_cast<civic::CivicServiceType>(quality_index%4);
                f.archetype=quality_index<4?civic::CivicFacilityArchetype::Standard:
                    civic::CivicFacilityArchetype::Major;
                specimen=(quality_civic_baseline ? graphics::first4_baseline_civic::build_civic_facility_mesh(f,nullptr) : quality_civic_pass1 ? graphics::first4_pass1_civic::build_civic_facility_mesh(f,nullptr) : graphics::build_civic_facility_mesh(f,nullptr));
            } else if (quality_kind==L"station" && quality_index==2) {
                const assets::AssetRevision ref{assets::make_test_asset_uuid(42),1};
                const auto doc=rail::make_surface_side_platform_station_preset(ref,ref,ref);
                rail::StationRuntimeDescriptor compiled; std::string error;
                if (!rail::compile_station(doc,compiled,&error)) throw std::runtime_error(error);
                specimen=graphics::build_station_preset_visual(compiled,{});
            } else if (quality_kind==L"station" && quality_index<5) {
                rail::RailNetwork fixture;
                for (int tz=-2;tz<=2;++tz) for (int tx=-2;tx<=2;++tx)
                    (void)terrain_heightfield.ensure_resident({tx,tz});
                if (!fixture.add_station(0,0,"Quality station",terrain_heightfield,2,
                        rail::RailElevationMode::Surface,{}, quality_index%3==0 ?
                        rail::RailStationLayout::LocalThreeCar : rail::RailStationLayout::CentralTenCar))
                    throw std::runtime_error("quality station placement failed");
                specimen=graphics::build_rail_mesh(fixture,0,&terrain_heightfield);
            } else if (quality_kind==L"regional-transport" && quality_index>=0 && quality_index<4) {
                using Kind=transport::RegionalTransportKind;
                using Style=transport::BusStopStyle;
                const auto kind=quality_index==0?Kind::CargoPort:
                    quality_index==1?Kind::RegionalAirport:Kind::BusStop;
                const auto style=quality_index==2?Style::Shelter:Style::Pole;
                const double deck=kind==Kind::CargoPort?1.22:kind==Kind::BusStop?.22:0.0;
                graphics::regional_transport_art::Builder builder{specimen,{0,deck,0},0};
                graphics::regional_transport_art::facility(builder,kind,style);
                if(kind==Kind::CargoPort) {
                    graphics::regional_transport_art::Builder ship{specimen,
                        {0,.07,transport::cargo_port_berth_offset},std::numbers::pi*.5};
                    graphics::regional_transport_art::container_ship(ship);
                }
                if(kind==Kind::RegionalAirport) {
                    graphics::regional_transport_art::Builder plane{specimen,
                        {transport::regional_airport_gate_x,.1,transport::regional_airport_gate_z},std::numbers::pi*.5};
                    graphics::regional_transport_art::aircraft(plane);
                }
            } else if (quality_kind==L"project" && quality_index<12) {
                constexpr std::array<std::string_view,12> slugs{"coal_power_plant",
                    "nuclear_power_plant","mega_solar","wind_turbine","water_pump_station",
                    "sewage_pump_station","oil_power_plant","water_tower",
                    "sewage_treatment_plant","landfill","waste_incinerator",
                    "large_wind_turbine"};
                assets::AssetDocument doc; std::string error;
                if (!assets::load_document(runtime_paths.asset_root/"projects"/"utilities"/
                        (std::string(slugs[quality_index])+".massetproj"),doc,&error) ||
                    !graphics::build_asset_preview_mesh(runtime_paths.asset_root,doc,specimen,&error))
                    throw std::runtime_error(error);
            } else if (quality_kind==L"apartment-street" && quality_index<8) {
                constexpr std::array<std::size_t,8> indices{3,4,5,6,7,30,31,40};
                std::string error;
                if (!graphics::build_growable_building_street_mesh(growable_building_catalog,
                        runtime_paths.asset_root,indices[quality_index],specimen,&error))
                    throw std::runtime_error(error);
            } else if (quality_kind==L"apartment" && quality_index<8) {
                constexpr std::array<std::size_t,8> indices{3,4,5,6,7,30,31,40};
                std::string error;
                if (!graphics::build_growable_building_gallery_page_mesh(growable_building_catalog,
                        runtime_paths.asset_root,indices[quality_index],1U,specimen,nullptr,&error))
                    throw std::runtime_error(error);
            } else if (quality_kind==L"industrial-street" && quality_index<7) {
                std::string error;
                if (!graphics::build_growable_building_street_mesh(growable_building_catalog,
                        runtime_paths.asset_root,15U+static_cast<std::size_t>(quality_index),specimen,&error))
                    throw std::runtime_error(error);
            } else if (quality_kind==L"industrial-live" && quality_index<2) {
                std::string error;
                if (!graphics::build_growable_building_gallery_page_mesh(growable_building_catalog,
                        runtime_paths.asset_root,15U,1U,specimen,nullptr,&error,quality_index==1))
                    throw std::runtime_error(error);
            } else if (quality_kind==L"industrial" && quality_index<7) {
                std::string error;
                if (!graphics::build_growable_building_gallery_page_mesh(growable_building_catalog,
                        runtime_paths.asset_root,15U+static_cast<std::size_t>(quality_index),1U,
                        specimen,nullptr,&error))
                    throw std::runtime_error(error);
            } else throw std::runtime_error("invalid quality specimen kind/index");
            if (specimen.vertices.empty()) throw std::runtime_error("empty quality specimen");
            float minx=1e9F,maxx=-1e9F,minz=1e9F,maxz=-1e9F,maxy=0;
            for (const auto& v:specimen.vertices) {
                minx=std::min(minx,v.position[0]); maxx=std::max(maxx,v.position[0]);
                minz=std::min(minz,v.position[2]); maxz=std::max(maxz,v.position[2]);
                maxy=std::max(maxy,v.position[1]);
            }
            asset_utility_gallery_layout={};
            asset_utility_gallery_layout.building_count=
                quality_kind==L"japan-baseline-street" ? 6U :
                (quality_kind==L"apartment-street" ||
                    quality_kind==L"business-street" ||
                    quality_kind==L"commercial-anchor-street" ||
                    quality_kind==L"house-street" ||
                    quality_kind==L"industrial-street") ? 12U : 1U;
            asset_utility_gallery_layout.center_x=(minx+maxx)*.5;
            asset_utility_gallery_layout.center_z=(minz+maxz)*.5;
            asset_utility_gallery_layout.width=maxx-minx;
            asset_utility_gallery_layout.depth=maxz-minz;
            asset_utility_gallery_layout.maximum_height=maxy;
            if(quality_kind==L"regional-transport" && quality_index==0) {
                graphics::regional_transport_art::Builder surroundings{specimen,{0,0,0},0};
                surroundings.box(0,-.12,57,325,.16,114,{.12F,.27F,.32F,1});
                for(double x:{-122.,-117.,-43.,-21.,32.,54.,110.})
                    graphics::regional_transport_art::terminal_line(surroundings,
                        x,7,x+13,9,.043,.14,{.24F,.39F,.41F,1});
                surroundings.box(0,-.13,-99,325,.21,18,{.36F,.34F,.31F,1});
                surroundings.box(0,.08,-94,246,.09,7,{.28F,.29F,.29F,1});
                for(double x=-117;x<=117;x+=8)
                    surroundings.box(x,.17,-94,3.4,.02,.12,{.69F,.68F,.61F,1});
            } else if(quality_kind==L"regional-transport" && quality_index>=2) {
                graphics::regional_transport_art::Builder surroundings{specimen,{0,0,0},0};
                surroundings.box(-5.1,-.13,0,7.2,.22,17,{.255F,.27F,.28F,1});
                surroundings.box(.05,-.13,0,3.1,.35,17,{.53F,.53F,.49F,1});
                surroundings.box(-1.49,.09,0,.15,.14,17,{.72F,.70F,.64F,1});
                for(double z:{-6.,0.,6.})surroundings.box(-5.1,.093,z,.12,.015,3.5,{.79F,.77F,.71F,1});
                if(quality_index==3) {
                    asset_utility_gallery_layout.width=std::max(asset_utility_gallery_layout.width,6.0);
                    asset_utility_gallery_layout.depth=std::max(asset_utility_gallery_layout.depth,6.0);
                }
            }
            if (quality_kind==L"road-vehicle" || quality_kind==L"pedestrian" ||
                quality_kind==L"pedestrian-style" || quality_kind==L"vehicle-style") {
                // A model-quality comparison needs a quiet, known receiver for
                // contact and cast shadows. Keep its bounds out of camera
                // framing and append it only after measuring the actual actor.
                (void)append_rail_preview_mesh(specimen,quality_actor_ground_pad(
                    static_cast<float>(asset_utility_gallery_layout.center_x),
                    static_cast<float>(asset_utility_gallery_layout.center_z),
                    static_cast<float>(asset_utility_gallery_layout.width),
                    static_cast<float>(asset_utility_gallery_layout.depth)));
            }
            authored_building_mesh=std::move(specimen);
            parcel_visual_pages.clear();
        }
        for (const auto& chunk : utility_world.chunks()) {
            const auto node = water::chunk_utility_node_id(chunk.coord());
            const auto position = utilities::chunk_utility_node_world_position(
                chunk.coord(), zoning.config().chunk_world_size);
            water_network.add_node({node, position.x, position.z});
            sewage_network.add_node({node, position.x, position.z});
            power_network.add_node({node, position.x, position.z});
        }
        constexpr std::uint32_t utility_solve_period_ticks = 20U;
        water::PopulationUtilityLoop utility_loop(utility_world, water_network, sewage_network,
            {.water_per_person = 1.0, .sewage_return_fraction = 0.8,
                .solve_period_ticks = utility_solve_period_ticks});
        power::PopulationPowerLoop power_loop(utility_world, power_network, nullptr,
            {.solve_period_ticks = utility_solve_period_ticks});
        std::uint64_t utility_tick = 0U;
        simulation::PopulationDemographyConfig demography_config{};
        // Fixed benchmark populations must remain comparable between runs.
        demography_config.enabled = !(benchmark_city_population > 0U && !playable_city_fixture);
        simulation::PopulationDemographySystem visual_demography(
            utility_world.chunks().size(), demography_config);
        visual_demography.reset(utility_tick, utility_world.total_population());
        std::vector<double> demography_health(utility_world.chunks().size());
        simulation::DisasterSystem disasters;
        std::vector<double> epidemic_healthcare_pressure;
        const auto refresh_epidemic_healthcare_pressure = [&] {
            epidemic_healthcare_pressure.resize(utility_world.chunks().size());
            const auto chunk_size = zoning.config().chunk_world_size;
            for (std::size_t i = 0; i < epidemic_healthcare_pressure.size(); ++i) {
                const auto coord = utility_world.chunks()[i].coord();
                epidemic_healthcare_pressure[i] = disasters.healthcare_load_in_area(
                    coord.x * chunk_size, coord.y * chunk_size,
                    (coord.x + 1.0) * chunk_size, (coord.y + 1.0) * chunk_size, utility_tick);
            }
            visual_civic.set_epidemic_healthcare_pressure(epidemic_healthcare_pressure);
        };
        app::DisasterPresentation disaster_presentation;
        std::optional<std::array<double, 6>> disaster_water_shape;
        std::uint64_t disaster_water_terrain_hash = 0;
        [[maybe_unused]] std::string disaster_status;
        app::SimulationSpeedMeter simulation_speed_meter;
        struct UtilityPlacement { std::uint64_t id; double x; double z; };
        std::vector<UtilityPlacement> utility_placements;
        struct UtilityNetworkSegment {
            ui::UtilityNetworkKind network = ui::UtilityNetworkKind::Water;
            std::uint64_t id = 0U;
        };
        std::vector<UtilityNetworkSegment> utility_network_segments;
        utilities::RoadDistributionState road_distribution;
        std::vector<utilities::DistrictDiagnostic> utility_diagnostic_districts;
        utilities::RoadDistributionLayout road_distribution_layout;
        struct UtilityFacilityPlacement {
            std::uint64_t id = 0U;
            ui::UtilityFacilityKind kind = ui::UtilityFacilityKind::OilPowerPlant;
            double x = 0.0;
            double z = 0.0;
            double width = 0.0;
            double depth = 0.0;
            double rotation = 0.0;
        };
        const auto utility_save_kind = [](ui::UtilityFacilityKind kind)
            -> std::optional<persistence::UtilityFacilitySaveKind> {
            using Saved = persistence::UtilityFacilitySaveKind;
            switch (kind) {
            case ui::UtilityFacilityKind::WaterPlant: return Saved::WaterPlant;
            case ui::UtilityFacilityKind::WaterTowerSmall: return Saved::WaterTowerSmall;
            case ui::UtilityFacilityKind::WaterTowerMedium: return Saved::WaterTowerMedium;
            case ui::UtilityFacilityKind::WaterTowerLarge: return Saved::WaterTowerLarge;
            case ui::UtilityFacilityKind::SewagePlant: return Saved::SewagePlant;
            case ui::UtilityFacilityKind::SewagePlantCompact: return Saved::SewagePlantCompact;
            case ui::UtilityFacilityKind::OilPowerPlant: return Saved::OilPowerPlant;
            case ui::UtilityFacilityKind::Landfill: return Saved::Landfill;
            case ui::UtilityFacilityKind::WasteIncinerator: return Saved::WasteIncinerator;
            case ui::UtilityFacilityKind::RecyclingCenter: return Saved::RecyclingCenter;
            case ui::UtilityFacilityKind::PocketPark: return Saved::PocketPark;
            case ui::UtilityFacilityKind::StationPlaza: return Saved::StationPlaza;
            case ui::UtilityFacilityKind::DistrictPark: return Saved::DistrictPark;
            case ui::UtilityFacilityKind::DisasterPark: return Saved::DisasterPark;
            case ui::UtilityFacilityKind::MegaSolar: return Saved::MegaSolar;
            case ui::UtilityFacilityKind::WindTurbine: return Saved::WindTurbine;
            case ui::UtilityFacilityKind::LargeWindTurbine: return Saved::LargeWindTurbine;
            case ui::UtilityFacilityKind::NuclearPowerPlant: return Saved::NuclearPowerPlant;
            case ui::UtilityFacilityKind::RadioMast: return Saved::RadioMast;
            case ui::UtilityFacilityKind::TelecomTower: return Saved::TelecomTower;
            case ui::UtilityFacilityKind::ServerFarm: return Saved::ServerFarm;
            }
            return std::nullopt;
        };
        const auto utility_ui_kind = [](persistence::UtilityFacilitySaveKind kind)
            -> std::optional<ui::UtilityFacilityKind> {
            using Saved = persistence::UtilityFacilitySaveKind;
            switch (kind) {
            case Saved::WaterPlant: return ui::UtilityFacilityKind::WaterPlant;
            case Saved::WaterTowerSmall: return ui::UtilityFacilityKind::WaterTowerSmall;
            case Saved::WaterTowerMedium: return ui::UtilityFacilityKind::WaterTowerMedium;
            case Saved::WaterTowerLarge: return ui::UtilityFacilityKind::WaterTowerLarge;
            case Saved::SewagePlant: return ui::UtilityFacilityKind::SewagePlant;
            case Saved::SewagePlantCompact: return ui::UtilityFacilityKind::SewagePlantCompact;
            case Saved::OilPowerPlant: return ui::UtilityFacilityKind::OilPowerPlant;
            case Saved::Landfill: return ui::UtilityFacilityKind::Landfill;
            case Saved::WasteIncinerator: return ui::UtilityFacilityKind::WasteIncinerator;
            case Saved::RecyclingCenter: return ui::UtilityFacilityKind::RecyclingCenter;
            case Saved::PocketPark: return ui::UtilityFacilityKind::PocketPark;
            case Saved::StationPlaza: return ui::UtilityFacilityKind::StationPlaza;
            case Saved::DistrictPark: return ui::UtilityFacilityKind::DistrictPark;
            case Saved::DisasterPark: return ui::UtilityFacilityKind::DisasterPark;
            case Saved::MegaSolar: return ui::UtilityFacilityKind::MegaSolar;
            case Saved::WindTurbine: return ui::UtilityFacilityKind::WindTurbine;
            case Saved::LargeWindTurbine: return ui::UtilityFacilityKind::LargeWindTurbine;
            case Saved::NuclearPowerPlant: return ui::UtilityFacilityKind::NuclearPowerPlant;
            case Saved::RadioMast: return ui::UtilityFacilityKind::RadioMast;
            case Saved::TelecomTower: return ui::UtilityFacilityKind::TelecomTower;
            case Saved::ServerFarm: return ui::UtilityFacilityKind::ServerFarm;
            }
            return std::nullopt;
        };
        std::vector<UtilityFacilityPlacement> utility_facility_placements;
        const auto ensure_wind_normal_fixture=[&] {
            if(wind_hdr_normal_fixture.empty())return;
            const auto ensure=[&](ui::UtilityFacilityKind kind,std::uint64_t id,double x) {
                const auto found=std::find_if(utility_facility_placements.begin(),utility_facility_placements.end(),
                    [&](const auto& f){return f.id==id;});
                if(found!=utility_facility_placements.end()) {
                    if(found->kind!=kind || found->x!=x || found->z!=0 || found->rotation!=0)
                        throw std::runtime_error("wind normal fixture reserved ID collision");
                    return;
                }
                const auto dimensions=graphics::utility_facility_render_dimensions(kind);
                utility_facility_placements.push_back({id,kind,x,0,dimensions.first,dimensions.second,0});
                core::log_format(core::LogLevel::Info,"WindHDR normal fixture id={} kind={} x={} z=0 width={} depth={}",
                    id,static_cast<unsigned>(kind),x,dimensions.first,dimensions.second);
            };
            if(wind_hdr_normal_fixture==L"small" || wind_hdr_normal_fixture==L"both")
                ensure(ui::UtilityFacilityKind::WindTurbine,0x57494e4400000001ULL,0);
            if(wind_hdr_normal_fixture==L"large" || wind_hdr_normal_fixture==L"both")
                ensure(ui::UtilityFacilityKind::LargeWindTurbine,0x57494e4400000002ULL,220);
        };
        // Seed reservations before the ordinary parcel/ground callbacks bind.
        ensure_wind_normal_fixture();
        simulation::SolidWasteState solid_waste;
        additional_ground_reservations=[&] {
            std::vector<building::ParcelFootprint> result;
            result.reserve(utility_facility_placements.size());
            for(const auto& facility:utility_facility_placements)
                result.push_back({facility.x,facility.z,facility.width,facility.depth,facility.rotation});
            return result;
        };
        std::vector<world::PlacedProp> placed_props;
        graphics::IndividualPickIndex placed_tree_pick_index;
        const graphics::RoadRenderMesh* placed_asset_mesh = nullptr;
        std::optional<world::PropKind> prop_mode;
        bool prop_remove = false, props_dirty = true, prop_preview_valid = false;
        double prop_rotation = 0.0;
        world::PlacedProp prop_preview{1};
        float prop_ground = 0;
        std::optional<std::size_t> prop_remove_target;
        bool prop_row_mode=false, prop_align_row=true;
        double prop_spacing=3.0;
        std::optional<transport::RoadWorldPosition> prop_row_start;
        std::vector<world::PlacedProp> prop_candidates;
        const auto upload_placed_props = [&] {
            graphics::RoadRenderMesh mesh;
            std::vector<graphics::IndividualVisualRange> tree_ranges;
            for (const auto& prop : placed_props) {
                const auto ground = static_cast<float>(terrain_heightfield.sample_render_height(prop.x, prop.z)) + .12F;
                const auto first_vertex=mesh.vertices.size(),first_index=mesh.indices.size();
                (void)append_rail_preview_mesh(mesh, graphics::build_placed_prop_mesh(prop, ground));
                if(prop.kind==world::PropKind::Tree)
                    tree_ranges.push_back(graphics::make_individual_visual_range(mesh,prop.id,2U,
                        {static_cast<float>(prop.x),ground,static_cast<float>(prop.z)},first_vertex,first_index));
            }
            if (placed_asset_mesh) (void)append_rail_preview_mesh(mesh, *placed_asset_mesh);
            renderer.set_placed_props_mesh(std::move(mesh));
            placed_tree_pick_index.update(&renderer.placed_props_mesh_for_selection(),std::move(tree_ranges));
            props_dirty = false;
        };
        std::uint64_t next_utility_node_id =
            utilities::first_unused_shared_utility_node_id(
                water_network, sewage_network, power_network, 1U)
                .value_or(std::numeric_limits<std::uint64_t>::max());
        std::uint64_t next_utility_record_id = 1U;
        std::uint64_t next_utility_pipe_id = 1U;
        if (playable_city_fixture) {
            const double capacity = std::max(100'000.0,
                static_cast<double>(benchmark_city_population) * 2.0);
            const auto starter_utilities = utilities::install_starter_utilities(
                utility_world, water_network, sewage_network, power_network,
                next_utility_record_id, next_utility_pipe_id,
                {capacity, capacity, capacity, capacity});
            next_utility_record_id = starter_utilities.next_record_id;
            next_utility_pipe_id = starter_utilities.next_connection_id;
            if (!starter_utilities.installed)
                throw std::runtime_error("playable city fixture utilities failed to install");
        }
        // Some deterministic visual-capture modes enter the city loop without
        // going through New Game or loading a save. Materialize the per-chunk
        // service arrays before the first simulation tick so every presentation
        // mode observes the same initialized utility state.
        (void)utility_loop.update(utility_tick, true);
        (void)power_loop.update(utility_tick, true);
        std::uint64_t pending_utility_node = 0U;
        std::uint64_t pending_utility_segment = 0U;
        std::optional<transport::RoadWorldPosition> pending_utility_start;
        enum class UtilityMode : std::uint8_t { Road, Water, Sewage, Power };
        UtilityMode utility_mode = UtilityMode::Road;
        const auto utility_overlay_for_mode = [](UtilityMode mode) {
            return mode == UtilityMode::Power ? ui::OverlayKind::Power :
                mode == UtilityMode::Water ? ui::OverlayKind::Water :
                mode == UtilityMode::Sewage ? ui::OverlayKind::Sewage :
                ui::OverlayKind::None;
        };
        const auto utility_data_control_for_mode = [](UtilityMode mode) {
            return mode == UtilityMode::Power ? ui::UiControlId::DataPower :
                mode == UtilityMode::Water ? ui::UiControlId::DataWater :
                mode == UtilityMode::Sewage ? ui::UiControlId::DataSewage :
                ui::UiControlId::CaptureOnly;
        };
        std::optional<ui::UtilityFacilityKind> utility_facility_mode;
        placement::PlacementResult utility_facility_preview{};
        double utility_facility_rotation = 0.0;
        bool utility_facility_position_snap_enabled = true;
        bool utility_facility_angle_snap_enabled = true;
        // A deliberately explicit, transient construction override. It is
        // reset for New Game and Load so a dangerous placement mode is never
        // inherited silently. Affordability and structural input sanity remain
        // mandatory while spatial/environmental constraints are disabled.
        bool construction_anarchy = false;
        bool zoning_mode = false;
        bool zoning_erase = false;
        bool zoning_view = false;
        land_use::ZoningPlacementTool zoning_tool;
        bool zoning_pointer_active = false;
        // Municipal territory brush (Cities-style district painting).
        struct MunicipalBrushState {
            bool active = false, erase = false, pointer = false, stroke_erase = false, created = false;
            double radius = 48.0, last_x = 0.0, last_z = 0.0;
            regional::MunicipalityId target = 0, stroke = 0;
            std::vector<regional::TerritoryCell> stroke_cells;
            std::optional<std::pair<double, double>> hover;
            std::chrono::steady_clock::time_point last_preview{};
        } municipal_brush;
        struct MunicipalStroke {
            std::vector<regional::TerritoryCell> cells; // previous owners
            regional::MunicipalityId municipality = 0;
            bool created = false;
        };
        std::vector<MunicipalStroke> municipal_undo;
        std::uint64_t municipal_ownership_revision = 0;
        placement::PlacementResult civic_placement_preview{};
        double civic_preview_cost = civic_facility_cost;
        double civic_placement_rotation = 0.0;
        std::vector<placement::PlacementObstacle> civic_obstacles;
        placement::PlacementResult rail_station_placement_preview{};
        RailWorldPoint rail_station_placement_origin{};
        rail::RailStationSiteLayout rail_station_placement_site{};
        placement::PlacementResult rail_depot_placement_preview{};
        double rail_placement_rotation = 0.0;
        struct ConstructionReceipt {
            std::uint64_t revision = 0U;
            std::string label;
            double cost = 0.0;
            double cash_after = 0.0;
        } construction_receipt;
        land_use::ZoningDesignationType zoning_type = land_use::ZoningDesignationType::Residential;
        std::uint8_t auto_zoning_mask = 0x1fU;
        bool auto_zone_new_roads = false;
        std::string infrastructure_plan_status;
        std::string municipal_land_status;
        std::int32_t zoning_density = 2;
        double zoning_frontage_depth = 10.0;
        land_use::AsyncRoadsideZoningGridCache visible_zoning_grid;
        std::vector<land_use::ZoningRect> available_zoning_grid;
        std::uint64_t available_zoning_source_revision =
            std::numeric_limits<std::uint64_t>::max();
        std::uint64_t available_zoning_occupancy_hash =
            std::numeric_limits<std::uint64_t>::max();
        std::uint64_t zoning_tool_grid_revision = 0U;
        graphics::RoadRenderMesh zoning_base_overlay_cache;
        graphics::AsyncZoningOverlay zoning_overlay_worker;
        std::vector<land_use::ZoningRect> zoning_road_exclusions;
        std::uint64_t zoning_road_exclusion_stamp = std::numeric_limits<std::uint64_t>::max();
        double zoning_overlay_main_max_ms = 0.0;
        const auto invalidate_visible_zoning_grid = [&] {
            visible_zoning_grid.invalidate();
            available_zoning_grid.clear();
            available_zoning_source_revision = std::numeric_limits<std::uint64_t>::max();
            available_zoning_occupancy_hash = std::numeric_limits<std::uint64_t>::max();
            zoning_overlay_worker.invalidate();
            zoning_road_exclusion_stamp = std::numeric_limits<std::uint64_t>::max();
            zoning_base_overlay_cache = {};
        };
        std::int64_t zoning_hover_cell_x = std::numeric_limits<std::int64_t>::min();
        std::int64_t zoning_hover_cell_z = std::numeric_limits<std::int64_t>::min();
        bool land_value_view = ui_screenshot_view == L"land-price";
        land_use::LandValueUse land_value_use = land_use::LandValueUse::Residential;
        bool civic_view = false;
        bool civic_placement_mode = false;
        std::string direct_building_selection;
        double direct_building_quote = 0.0;
        std::uint64_t direct_building_visual_seed = 0;
        bool direct_building_palette_preview = false;
        graphics::RoadRenderMesh direct_building_ghost;
        civic::CivicFacilityArchetype civic_archetype = civic::CivicFacilityArchetype::Standard;
        civic::CivicServiceType civic_service = civic::CivicServiceType::Fire;
        bool outcome_view = false;
        bool outcome_health_view = false;
        bool housing_view = false;
        std::uint8_t housing_view_mode = 0;
        bool property_view = false;
        std::uint8_t property_view_mode = 0;
        bool development_view = false;
        std::uint8_t development_view_mode = 0;
        bool migration_view = false;
        std::uint8_t migration_view_mode = 0;
        bool transport_view = ui_screenshot_view == L"traffic";
        std::uint8_t transport_view_mode = transport_view ? 4U : 0U;
        bool goods_view = false;
        std::uint8_t goods_view_mode = 0;
        ui::PlayerUiState player_ui;
        if (land_value_view) {
            player_ui.category = ui::BuildCategory::Data;
            player_ui.tool = ui::PlayerTool::Select;
            player_ui.active_option = ui::UiControlId::DataLandValue;
            player_ui.overlay = ui::OverlayKind::LandDevelopment;
            player_ui.data_panel_open = true;
        } else if (transport_view) {
            player_ui.category = ui::BuildCategory::Data;
            player_ui.tool = ui::PlayerTool::Select;
            player_ui.active_option = ui::UiControlId::DataTransportation;
            player_ui.overlay = ui::OverlayKind::Transportation;
            player_ui.data_panel_open = true;
        } else if(ui_screenshot_view==L"air-pollution" || ui_screenshot_view==L"noise" || ui_screenshot_view==L"water-pollution") {
            player_ui.category=ui::BuildCategory::Data;player_ui.tool=ui::PlayerTool::Select;
            player_ui.data_panel_open=true;player_ui.context_panel_open=false;
            player_ui.active_option=ui_screenshot_view==L"noise"?ui::UiControlId::DataNoise:ui_screenshot_view==L"water-pollution"?ui::UiControlId::DataWaterPollution:ui::UiControlId::DataAirPollution;
            player_ui.overlay=ui::OverlayKind::Environment;
        } else if (ui_screenshot_view == L"utilities" || ui_screenshot_view == L"water" || ui_screenshot_view == L"sewage") {
            player_ui.category = ui::BuildCategory::Data;
            player_ui.tool = ui::PlayerTool::Select;
            player_ui.active_option = ui_screenshot_view == L"water" ? ui::UiControlId::DataWater :
                ui_screenshot_view == L"sewage" ? ui::UiControlId::DataSewage : ui::UiControlId::DataPower;
            player_ui.overlay = ui_screenshot_view == L"water" ? ui::OverlayKind::Water :
                ui_screenshot_view == L"sewage" ? ui::OverlayKind::Sewage : ui::OverlayKind::Power;
            player_ui.data_panel_open = true;
        }
        // The product pause overlay lives in WebView. Keep its visibility
        // separate from UiScreen so the native city renderer remains active;
        // UiScreen::PauseMenu is retained only as the WebView2 fallback.
        bool web_pause_menu_open = false;
        bool demo_clock_was_running = false;
#ifdef METROPLEX_WEB_UI_AVAILABLE
        bool web_modal_input_capture = false;
        bool web_text_input_capture = false;
        bool web_pointer_input_capture = false;
#endif
        bool utility_report_open = false;
        ui::SimulationSpeed pause_resume_speed = ui::SimulationSpeed::One;
        bool web_settings_return_to_pause = false;
        shipping::SaveManager save_manager(runtime_paths);
        save_manager.set_autosave_interval(std::chrono::seconds{shipping_settings.autosave_interval_seconds});
        player_ui.saved_game_available = save_manager.continue_save_id().has_value();
        game::GameRules game_rules{};
        // --play-city is an authored city for visual and construction QA.  It
        // is labelled as a sandbox, starts with a sandbox treasury, and may be
        // paused for deterministic captures, so every implemented tool must be
        // available from its first frame.  Normal New Game keeps milestone
        // progression and Demo keeps its timed rules.
        game_rules.mode = (playable_city_fixture || perf_construction_cycle) ? game::GameMode::Sandbox :
            demo_build ? game::GameMode::Demo : game::GameMode::Standard;
        game_rules.maximum_elapsed_ticks = 0U;
        // The demo must be playable through its timed ending even when the
        // intentionally minimal starter city enters fiscal distress. Keep
        // critical auto-pause for the full game, but let the demo timer win.
        game_rules.auto_pause_critical = !demo_build && benchmark_city_population == 0U;
        game_rules.difficulty = pending_game_difficulty;
        game_rules.tutorial_enabled = demo_build && !playable_city_fixture;
        game_rules.tutorial_course = game::TutorialCourse::FirstCity;
        game_rules.seed = terrain_config.seed;
        game_rules.city_id = playable_city_fixture ?
            std::format("fixture-{}-{:016x}", benchmark_city_population,
                game_rules.seed) : new_game_city_id();
        game_rules.city_name = frontage_city_fixture ? (frontage_city_sample ? "Azuma / Frontage Sample" : "Azuma / Tokyo-inspired 1M") : new50k_city_fixture ? "New 50K / Kawase" : new200k_city_fixture ? "New 200K / Kawase" : hachiyo_city_fixture ? "Hachiyo 80M" : shinkyo_city_fixture ? "Shinkyo" : playable_city_fixture ?
            (benchmark_city_population >= 1'000'000U ?
                "Metroplex 1M Metropolis" :
                benchmark_city_population >= 150'000U ?
                    "Metroplex 200K Regional City" :
                    benchmark_city_population >= 100'000U ?
                        "Tamagawa 100K" : "Metroplex 50K Sandbox") : "Metroplex";
        if (frontage_city_fixture) game_rules.city_id=std::format("frontage-city-v1-{}-{:016x}",benchmark_city_population,game_rules.seed);
        game_rules.region_name = hachiyo_city_fixture ? "Hachiyo Eight-City Megaregion" : shinkyo_city_fixture ? "Shinkyo Metropolitan Region" : "Metroplex Region";
        game::StartConfiguration game_start{};
        game_start.starting_cash_override = regional_city_fixture ? initial_city_cash : playable_city_fixture ?
            benchmark_city_population >= 150'000U ? 12'000'000.0 :
                5'000'000.0 : -1.0;
        game::GameSession game_session(game_rules, game_start);
        game::TutorialStepId observed_tutorial_step = game_session.tutorial().current;
        auto tutorial_step_started_at = std::chrono::steady_clock::now();
        bool tutorial_completion_dismissed = false;
        bool game_active = benchmark_city_population > 0U || catalog_visual_capture ||
            japan_night_showcase || pv_city_showcase;
        player_ui.screen = game_active ? ui::UiScreen::City : ui::UiScreen::MainMenu;
        if (ui_screenshot_view == L"new-world" || ui_screenshot_view == L"new-city") {
            pending_tutorial_enabled = true;
            pending_tutorial_course = game::TutorialCourse::CityFoundation;
            pending_terrain_config.fixture =
                arguments.find(L"--terrain=japan-full") != std::wstring::npos ?
                    terrain::TerrainFixture::JapanFull :
                arguments.find(L"--terrain=japan") != std::wstring::npos ?
                    terrain::TerrainFixture::Japan :
                ui_screenshot_view == L"new-city" &&
                    arguments.find(L"--terrain=river-terrace") == std::wstring::npos &&
                    arguments.find(L"--terrain=mountain-basin") == std::wstring::npos &&
                    arguments.find(L"--terrain=lakeside-basin") == std::wstring::npos ?
                    terrain::TerrainFixture::Japan : terrain::TerrainFixture::RiverValley;
            pending_terrain_config.generator_version =
                pending_terrain_config.fixture == terrain::TerrainFixture::Japan ?
                    terrain::terrain_generator_japan_dem_version :
                pending_terrain_config.fixture == terrain::TerrainFixture::JapanFull ?
                    terrain::terrain_generator_japan_full_version :
                    terrain::terrain_generator_dramatic_blueprint_version;
            pending_terrain_config.blueprint_preset =
                arguments.find(L"--terrain=lakeside-basin") != std::wstring::npos ?
                    terrain::TerrainBlueprintPreset::LakesideBasin :
                arguments.find(L"--terrain=mountain-basin") != std::wstring::npos ?
                    terrain::TerrainBlueprintPreset::MountainBasin :
                    terrain::TerrainBlueprintPreset::RiverTerrace;
            pending_terrain_config.water_level = 0.0;
            if (terrain::terrain_fixture_is_japan(pending_terrain_config.fixture))
                pending_terrain_config.seed = pending_terrain_config.fixture ==
                    terrain::TerrainFixture::JapanFull ? 0x4A4150414E46554CULL :
                    0x4A4150414E44454DULL;
            player_ui.screen = ui_screenshot_view == L"new-city" ?
                ui::UiScreen::City : ui::UiScreen::NewGameSetup;
            player_ui.tool = ui::PlayerTool::Select;
            player_ui.speed = ui::SimulationSpeed::Paused;
        }
        if (game_active) {
            game_session.start_new_game();
            player_ui.speed = playable_city_capture ? ui::SimulationSpeed::Paused :
                benchmark_city_build_burst ? ui::SimulationSpeed::Four : ui::SimulationSpeed::One;
        }
        audio::AudioRuntime audio_runtime;
        std::string audio_error;
        if (!audio::register_shipped_audio_assets(audio_runtime, runtime_paths.asset_root,
                &audio_error))
            core::log_format(core::LogLevel::Warning, "Audio asset registration incomplete: {}", audio_error);
        audio::XAudio2Backend audio_backend(audio_runtime);
        if (!audio_backend.ready())
            core::log_format(core::LogLevel::Warning, "Audio output unavailable: {}",
                audio_backend.initialization_error());
        audio::AudioSystem audio_system(audio_backend);
        audio_system.set_settings({shipping_settings.master_volume, shipping_settings.ui_volume, shipping_settings.effects_volume,
            shipping_settings.ambient_volume, shipping_settings.music_volume, shipping_settings.muted});
        audio::AudioPresentationBridge audio_bridge(audio_system);
        audio::AudioDirector audio_director(audio_system);
        audio::MusicPlayer music_player(audio_system);
        if (!shipping_settings.music_automatic) (void)music_player.select(shipping_settings.music_track);
        audio_system.set_music_paused(shipping_settings.music_paused);
        std::vector<audio::TrainMotorEmitter> train_motor_emitters;
        train_motor_emitters.reserve(64U);
        audio::TrainAnnouncementScheduler train_announcement_scheduler;
        std::vector<audio::TrainAnnouncementObservation> train_announcement_observations;
        train_announcement_observations.reserve(64U);
        std::vector<audio::LevelCrossingAudioEmitter> level_crossing_emitters;
        std::vector<app::PopulationCityLevelCrossingGateState> level_crossing_gates;
        std::vector<double> level_crossing_warning_seconds;
        double level_crossing_animation_accumulator = 0.0;
        double level_crossing_visual_time_seconds = 0.0;
        std::uint64_t level_crossing_topology_signature=0U;
        bool level_crossing_topology_changed=false;
        std::shared_ptr<const std::vector<graphics::RoadActivityRoadLayout>> road_activity_layouts;
        std::shared_ptr<const std::vector<graphics::RoadActivityCrossingControl>> road_activity_crossings;
        std::uint64_t road_activity_layout_stamp = 0U, road_activity_layout_hash = 0U;
        std::uint64_t road_activity_crossing_stamp = 0U;
        std::uint64_t road_activity_crossing_geometry_hash = 0U;
        std::size_t road_activity_crossing_gate_count = 0U;
        std::vector<std::size_t> road_activity_crossing_gate_indices;
