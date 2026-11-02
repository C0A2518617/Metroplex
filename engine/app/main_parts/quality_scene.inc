        // Scene descriptions are accepted only by the isolated asset capture path.
        struct QualitySceneTrack { int lanes{}; std::string structure; std::vector<RailWorldPoint> points; };
        struct QualitySceneTrain { std::size_t track{}; int cars{}; double position{}; };
        struct QualityScene {
            std::vector<QualitySceneTrack> tracks;
            std::vector<QualitySceneTrain> trains;
            std::string camera; std::array<double,7> direct{}; double distance_scale=1.; bool fence=true, catenary=false, signals=false;
            std::array<double,3> minimum{}, maximum{};
            bool has_head=false; double head_x{}, head_z{}, head_height{}, head_heading{}, visible_length{};
        } quality_scene;
        const auto quality_scene_path=launch_arguments.value(L"--quality-scene=");
        const bool has_quality_scene=!quality_scene_path.empty();
        if (arguments.find(L"--quality-scene=")!=std::wstring::npos &&
            (!asset_utility_capture || !has_quality_scene || quality_index<0))
            throw std::runtime_error("quality scene requires an asset utility capture and quality index");
        if (has_quality_scene) {
            std::ifstream input{std::filesystem::path(quality_scene_path)};
            if (!input) throw std::runtime_error("cannot open quality scene");
            std::string line; bool header=false, camera_seen=false;
            while (std::getline(input,line)) {
                std::istringstream row(line); std::string kind; row>>kind;
                if (kind.empty()) continue;
                if (kind=="scene") { int version=0; row>>version; if (header || version!=1) throw std::runtime_error("invalid scene header"); header=true; }
                else if (kind=="track") {
                    QualitySceneTrack track; std::size_t count=0; row>>track.lanes>>track.structure>>count;
                    if (track.lanes<1 || track.lanes>4 || count<2 || count>10000 ||
                        (track.structure!="ground" && track.structure!="elevated" && track.structure!="bridge"))
                        throw std::runtime_error("invalid scene track");
                    for (std::size_t i=0;i<count;++i) { RailWorldPoint p{}; row>>p.x>>p.y; if (!row || !std::isfinite(p.x) || !std::isfinite(p.y)) throw std::runtime_error("invalid scene point"); track.points.push_back(p); }
                    quality_scene.tracks.push_back(std::move(track));
                } else if (kind=="train") {
                    QualitySceneTrain train; row>>train.track>>train.cars>>train.position;
                    if (!row || train.cars<1 || train.cars>12 || !std::isfinite(train.position) || train.position<0 || train.position>1) throw std::runtime_error("invalid scene train");
                    quality_scene.trains.push_back(train);
                } else if (kind=="camera") {
                    if (camera_seen) throw std::runtime_error("duplicate scene camera");
                    row>>quality_scene.camera; camera_seen=true;
                    if (quality_scene.camera=="direct") { for (auto& v:quality_scene.direct) { row>>v; if (!row || !std::isfinite(v)) throw std::runtime_error("invalid scene camera"); } }
                    else {
                        if (quality_scene.camera!="head" && quality_scene.camera!="top" && quality_scene.camera!="side" && quality_scene.camera!="oblique" && quality_scene.camera!="low") throw std::runtime_error("invalid scene camera");
                        row>>quality_scene.distance_scale;
                        if (!row || !std::isfinite(quality_scene.distance_scale) || quality_scene.distance_scale<.3 || quality_scene.distance_scale>3.) throw std::runtime_error("invalid scene distance scale");
                    }
                } else if (kind=="fence" || kind=="catenary" || kind=="signals") {
                    int value=-1; row>>value; if (value!=0 && value!=1) throw std::runtime_error("invalid scene flag");
                    if (kind=="fence") quality_scene.fence=value!=0;
                    else if (kind=="catenary") quality_scene.catenary=value!=0;
                    else quality_scene.signals=value!=0;
                }
                else throw std::runtime_error("unknown scene line");
                std::string extra; if (!row || row>>extra) throw std::runtime_error("invalid scene line");
            }
            if (!header || !camera_seen || quality_scene.tracks.empty()) throw std::runtime_error("incomplete quality scene");
            for (const auto& train:quality_scene.trains) if (train.track>=quality_scene.tracks.size()) throw std::runtime_error("invalid scene train track");
        }
        const auto build_quality_scene = [&]() {
            if (terrain_heightfield.config().fixture!=terrain::TerrainFixture::Flat) throw std::runtime_error("scene requires flat terrain");
            rail::RailNetwork tracks;
            for (const auto& track:quality_scene.tracks) {
                rail::RailPlayerBundleRequest bundle; bundle.lane_count=static_cast<std::size_t>(track.lanes);
                for (const auto& p:track.points) {
                    bundle.centreline.push_back({p.x,p.y});
                    for (double dx: {-8.,0.,8.}) for (double dz: {-8.,0.,8.})
                        (void)terrain_heightfield.ensure_resident(terrain_heightfield.page_coord(p.x+dx,p.y+dz));
                }
                std::vector<rail::RailTrackPlacementRequest> requests;
                for (int lane=0;lane<track.lanes;++lane) {
                    const double offset=(lane-(track.lanes-1)*.5)*rail::rail_bundle_spacing_metres;
                    const auto path=rail_offset_path(track.points,offset);
                    for (std::size_t i=1;i<path.size();++i) {
                        const auto mode=track.structure=="bridge" ? rail::RailElevationMode::Bridge : track.structure=="elevated" ? rail::RailElevationMode::Elevated : rail::RailElevationMode::Surface;
                        rail::RailTrackPlacementRequest request{path[i-1].x,path[i-1].y,path[i].x,path[i].y,mode,false};
                        if (mode!=rail::RailElevationMode::Surface) {
                            request.start_elevation=terrain_heightfield.sample_render_height(path[i-1].x,path[i-1].y)+7.;
                            request.end_elevation=terrain_heightfield.sample_render_height(path[i].x,path[i].y)+7.;
                        }
                        requests.push_back(request); bundle.request_lanes.push_back(static_cast<std::uint8_t>(lane));
                    }
                }
                terrain::TerrainEditResult edit;
                const auto built=tracks.build_tracks_with_earthworks_atomic(requests,terrain_heightfield,edit,nullptr,{},&bundle);
                if (!built.success()) throw std::runtime_error("scene track construction failed: "+built.error);
            }
            std::filesystem::create_directories(asset_utility_capture_dir);
            std::string validation_error; const bool valid=tracks.validate_bundles(&validation_error) && tracks.bundles().size()==quality_scene.tracks.size();
            if (!valid && validation_error.empty()) validation_error="one or more tracks did not produce a bundle";
            std::size_t lanes=0; for (const auto& b:tracks.bundles()) lanes+=b.lanes.size();
            std::ofstream report(asset_utility_capture_dir/"bundles.txt");
            if (!report) throw std::runtime_error("cannot write bundle report");
            report<<"bundles="<<tracks.bundles().size()<<" lanes="<<lanes<<" validate="<<(valid?"OK":"NG")<<'\n';
            for (const auto& b:tracks.bundles()) {
                report<<"bundle="<<b.id<<" operation="<<b.build_operation_id<<" lanes="<<b.lanes.size()<<'\n';
                for (const auto& lane:b.lanes) {
                    report<<"  lane="<<static_cast<unsigned>(lane.lane_index)<<" edges="<<lane.edges.size();
                    if (!lane.edges.empty()) report<<" s="<<lane.edges.front().s_begin<<".."<<lane.edges.back().s_end;
                    report<<'\n';
                }
            }
            if (!valid) report<<"error="<<validation_error<<'\n';
            auto mesh=graphics::build_rail_mesh(tracks,0,&terrain_heightfield,nullptr,nullptr,graphics::CorridorRenderLod::Near,true,quality_scene.catenary,quality_scene.signals);
            if (!quality_scene.fence) {
                std::vector<std::uint32_t> indices;
                for (std::size_t i=0;i+2<mesh.indices.size();i+=3) {
                    const auto a=mesh.indices[i],b=mesh.indices[i+1],c=mesh.indices[i+2];
                    if ((mesh.vertices[a].asset_material|mesh.vertices[b].asset_material|mesh.vertices[c].asset_material)&graphics::rail_perimeter_fence_marker) continue;
                    indices.insert(indices.end(),{a,b,c});
                }
                mesh.indices=std::move(indices);
            }
            const auto& cant=graphics::rail_cant_profile(tracks);
            for (const auto& item:quality_scene.trains) {
                const auto& track=quality_scene.tracks[item.track];
                const auto path=rail_offset_path(track.points,-(track.lanes-1)*.5*rail::rail_bundle_spacing_metres);
                const double length=rail_path_length(path);
                const assets::AssetRevision ref{assets::make_test_asset_uuid(42),1};
                auto train=rail::make_orange_line_commuter_preset(ref); train.cars.resize(static_cast<std::size_t>(item.cars));
                const double span=rail::train_formation_body_span(train);
                double cursor=item.position*length-span;
                if (!quality_scene.has_head) {
                    double s=item.position*length; std::size_t i=1;
                    for (;i+1<path.size();++i) { const double segment=std::hypot(path[i].x-path[i-1].x,path[i].y-path[i-1].y); if (s<=segment) break; s-=segment; }
                    const auto a=path[i-1], b=path[i]; const double segment=std::hypot(b.x-a.x,b.y-a.y);
                    const double t=std::clamp(s/segment,0.,1.);
                    quality_scene.head_x=a.x+(b.x-a.x)*t; quality_scene.head_z=a.y+(b.y-a.y)*t;
                    quality_scene.head_height=terrain_heightfield.sample_render_height(quality_scene.head_x,quality_scene.head_z)+(track.structure=="ground"?0.:7.);
                    quality_scene.head_heading=std::atan2(b.y-a.y,b.x-a.x);
                    quality_scene.visible_length=std::min(span,2.*train.cars.front().length+rail::train_coupling_gap_metres);
                    quality_scene.has_head=true;
                }
                std::vector<graphics::RailPresetPlacement> placements;
                for (const auto& car:train.cars) {
                    const double center=cursor+car.length*.5;
                    const auto sample=[&](double offset) {
                        double s=std::clamp(center+offset,0.,length); std::size_t i=1;
                        for (;i+1<path.size();++i) { const double segment=std::hypot(path[i].x-path[i-1].x,path[i].y-path[i-1].y); if (s<=segment) break; s-=segment; }
                        const auto a=path[i-1],b=path[i]; const double segment=std::hypot(b.x-a.x,b.y-a.y); const double t=std::clamp(s/segment,0.,1.);
                        const double x=a.x+(b.x-a.x)*t,z=a.y+(b.y-a.y)*t;
                        graphics::RailVehicleRenderFrame frame{x,z,terrain_heightfield.sample_render_height(x,z)+(track.structure=="ground"?0.:7.),std::atan2(b.y-a.y,b.x-a.x),0.,0.};
                        double best=1.e30;
                        for (const auto& edge:tracks.edges()) { const auto* e=cant.edge(edge.id); if (!e) continue;
                            const double u=std::clamp(((x-e->x)*e->dx+(z-e->z)*e->dz)/(e->length*e->length),0.,1.);
                            const double distance=std::hypot(x-e->x-e->dx*u,z-e->z-e->dz*u);
                            if (distance<best) { best=distance; const double sign=std::cos(frame.heading)*e->dx+std::sin(frame.heading)*e->dz>=0.?1.:-1.; frame.roll=sign*std::asin(cant.cross_level(edge.id,u)/(2.*rail::rail_head_center_offset)); }
                        }
                        return frame;
                    };
                    graphics::RailPresetPlacement placement; const double bogie=std::min(6.35,car.length*.33);
                    const std::array<double,7> offsets{0.,-bogie,bogie,-bogie-.82,-bogie+.82,bogie-.82,bogie+.82};
                    for (std::size_t i=0;i<offsets.size();++i) placement.rig.frames[i]=sample(offsets[i]);
                    for (const auto group: {std::array<std::size_t,3>{1,3,4},{2,5,6},{0,1,2}}) {
                        auto& frame=placement.rig.frames[group[0]]; const auto a=placement.rig.frames[group[1]],b=placement.rig.frames[group[2]];
                        frame.x=(a.x+b.x)*.5; frame.z=(a.z+b.z)*.5; frame.elevation=(a.elevation+b.elevation)*.5; frame.heading=std::atan2(b.z-a.z,b.x-a.x); frame.roll=(a.roll+b.roll)*.5;
                    }
                    placement.rig.active=true; const auto& body=placement.rig.frames[0];
                    placement.x=body.x; placement.z=body.z; placement.elevation=body.elevation; placement.heading_radians=body.heading;
                    placements.push_back(placement); cursor+=car.length+rail::train_coupling_gap_metres;
                }
                if (!append_rail_preview_mesh(mesh,graphics::build_commuter_train_visual(train,placements))) throw std::runtime_error("scene train mesh failed");
            }
            // Use referenced vertices so removed fence triangles do not inflate the frame.
            quality_scene.minimum.fill(std::numeric_limits<double>::max());
            quality_scene.maximum.fill(std::numeric_limits<double>::lowest());
            for (const auto index:mesh.indices) for (std::size_t axis=0;axis<3;++axis) {
                const double value=mesh.vertices[index].position[axis];
                quality_scene.minimum[axis]=std::min(quality_scene.minimum[axis],value);
                quality_scene.maximum[axis]=std::max(quality_scene.maximum[axis],value);
            }
            if (mesh.indices.empty()) throw std::runtime_error("empty scene mesh");
            return mesh;
        };
