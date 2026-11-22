            {
                METROPLEX_ZONE_SCOPED("rendering");
                const bool regional_sites_changed=regional_facility_footprints.update(regional_transport);
                const auto& regional_sites=regional_facility_footprints.footprints();
                // Keep procedural vegetation out of player-built campuses;
                // authored trees and planter geometry remain in the facility mesh.
                std::uint64_t facility_revision = 1469598103934665603ULL;
                const auto mix_facility = [&](std::uint64_t value) {
                    facility_revision = (facility_revision ^ value) * 1099511628211ULL;
                };
                for (const auto& site : utility_facility_placements) {
                    mix_facility(site.id);
                    for (double value : {site.x,site.z,site.width,site.depth,site.rotation})
                        mix_facility(std::bit_cast<std::uint64_t>(value));
                }
                for (const auto& site : visual_civic.facilities()) {
                    mix_facility(site.id);
                    mix_facility(static_cast<unsigned>(site.service));
                    mix_facility(static_cast<unsigned>(site.archetype));
                    for (double value : {site.x,site.z,site.rotation})
                        mix_facility(std::bit_cast<std::uint64_t>(value));
                }
                const bool facilities_changed = scenery_facility_revision != facility_revision;
                if (facilities_changed || regional_sites_changed) {
                    scenery_facility_revision = facility_revision;
                    scenery_facility_footprints.assign(regional_sites.begin(),regional_sites.end());
                    for (const auto& site : utility_facility_placements)
                        scenery_facility_footprints.push_back({site.x,site.z,site.width,site.depth,site.rotation});
                    for (const auto& site : visual_civic.facilities()) {
                        const auto [width,depth] = civic_facility_dimensions(site.service,site.archetype);
                        scenery_facility_footprints.push_back({site.x,site.z,width,depth,site.rotation});
                    }
                }
                const auto& scenery_sites = scenery_facility_footprints;
                const bool sites_changed = facilities_changed || regional_sites_changed || scenery_area_revision != area_revision;
                if (sites_changed) {
                    scenery_area_revision = area_revision;
                    ++scenery_site_generation;
                    if(displayed_vegetation_scene) {
                        auto filtered=graphics::exclude_vegetation_footprints(displayed_vegetation_scene,scenery_sites,placed_areas);
                        if(filtered!=displayed_vegetation_scene) {
                            displayed_vegetation_scene=std::move(filtered);
                            entity_pick_index.vegetation(displayed_vegetation_scene);
                            renderer.set_terrain_vegetation_scene(displayed_vegetation_scene);
                            if(world_selection.current().kind==ui::SelectionKind::Tree &&
                                world_selection.current().generation==0U) {
                                selected_tree=entity_pick_index.tree(world_selection.current().id,
                                    selected_tree_tile_x,selected_tree_tile_z);
                                if(!selected_tree) {
                                    world_selection.clear();player_ui.selected_entity.reset();
                                    page_upload_required=true;
                                }
                            }
                            preview_upload_required=true;
                        }
                    }
                    // GPU replacement is incremental; old resident tiles must
                    // respect the new sites until their filtered uploads finish.
                    renderer.set_terrain_vegetation_exclusions(scenery_sites,displayed_vegetation_scene,placed_areas);
                }
                const auto regional_sites_generation = scenery_site_generation;
                // Actor presentation and advisor/UI read the same committed
                // road flows. Aggregate segments once after simulation, not
                // once per consumer. The worker still receives its own copy.
                bool frame_traffic_statistics_resolved = false;
                const auto traffic_statistics_for_frame = [&]() -> const auto& {
                    if (!frame_traffic_statistics_resolved) {
                        frame_traffic_statistics_resolved = true;
                        if (cached_traffic_statistics_valid &&
                            frame_simulation_steps == 0U &&
                            cached_traffic_statistics_tick == utility_tick &&
                            cached_traffic_statistics_routing_rev == routing.revision() &&
                            cached_traffic_statistics_routing_cost_rev == routing.cost_capacity_revision() &&
                            cached_traffic_statistics_road_stamp == road_source.committed_change_stamp()) {
                            return cached_traffic_statistics;
                        }
                        const auto started = std::chrono::steady_clock::now();
                        cached_traffic_statistics = routing.all_segment_statistics();
                        cached_traffic_statistics_valid = true;
                        cached_traffic_statistics_tick = utility_tick;
                        cached_traffic_statistics_routing_rev = routing.revision();
                        cached_traffic_statistics_routing_cost_rev = routing.cost_capacity_revision();
                        cached_traffic_statistics_road_stamp = road_source.committed_change_stamp();
                        frame_phases.traffic_stats_ms += std::chrono::duration<double, std::milli>(
                            std::chrono::steady_clock::now() - started).count();
                    }
                    return cached_traffic_statistics;
                };
                // The development specimen owns an immutable measured view.
                // UI/terrain focus updates must not lower it to ground level.
                if(quality_building_reference) {
                    camera=capture_preset_camera;
                    if (quality_reference_motion)
                        camera.yaw += .005 * std::clamp(static_cast<double>(rendered_frames) - 32.0, 0.0, 32.0);
                    if (quality_reference_sweep) {
                        constexpr std::array<shipping::GraphicsPreset,5> presets{{
                            shipping::GraphicsPreset::Cinematic, shipping::GraphicsPreset::Low,
                            shipping::GraphicsPreset::Medium, shipping::GraphicsPreset::High,
                            shipping::GraphicsPreset::Cinematic}};
                        const auto index=std::min<std::size_t>((rendered_frames > 0 ? rendered_frames - 1 : 0)/32,4);
                        shipping_settings.graphics=presets[index];
                        renderer.set_visual_quality(static_cast<std::uint32_t>(shipping_settings.graphics));
                    }
                }
                // Final upload boundary: later focus/preset updates cannot
                // lower this explicit normal-fixture target in either OFF/ON.
                if (wind_hdr_fixture_target_height)
                    camera.target_height = *wind_hdr_fixture_target_height;
                std::optional<rail::RailVehiclePose> mtpx_running_capture_pose;
                std::uint64_t mtpx_capture_rail_tick = 0;
                if (mtpx_capture_cars != 0U) {
                    // Keep the city fixed while the real fleet advances at its
                    // normal fixed tick. Run up to the open line quickly, then
                    // advance one tick per frame while the camera settles.
                    const double shot_start = rail::mtpx_formation_motion(mtpx_capture_cars).train_length_metres*.5 + 30.;
                    const unsigned steps = generic_rail_vehicle_runtime.visual_route_metres(0) < shot_start ? 32U : 1U;
                    for (unsigned step = 0; step < steps; ++step)
                        (void)generic_rail_vehicle_runtime.tick(rail_network);
                    const auto poses = generic_rail_vehicle_runtime.poses();
                    for (std::size_t i = 0; i < poses.size(); ++i) {
                        const auto& pose = poses[i];
                        if (pose.service_id != mtpx_capture_service ||
                            generic_rail_vehicle_runtime.visual_route_metres(i) < shot_start ||
                            !pose.valid || pose.dwelling || pose.signal_held ||
                            pose.speed_metres_per_second < 3.) continue;
                        const auto edge = std::find_if(rail_network.edges().begin(), rail_network.edges().end(),
                            [&](const auto& candidate) { return candidate.id == pose.edge_id; });
                        if (edge == rail_network.edges().end() || edge->elevation_mode != rail::RailElevationMode::Surface)
                            continue;
                        const auto offset = generic_rail_vehicle_runtime.visual_interpolation_offset(i,
                            train_render_interpolation.alpha);
                        mtpx_running_capture_pose = generic_rail_vehicle_runtime.pose_at_formation_offset(
                            rail_network, i, offset);
                        if (!mtpx_running_capture_pose) continue;
                        mtpx_capture_rail_tick = generic_rail_vehicle_runtime.states()[i].fixed_ticks_elapsed;
                        const auto& follow = *mtpx_running_capture_pose;
                        camera.center_x = follow.x;
                        camera.center_y = follow.z;
                        camera.target_height = follow.elevation + 2.2;
                        camera.yaw = .52 - follow.heading_radians;
                        camera.pitch = 1.08;
                        camera.world_height = 11. + mtpx_capture_cars * 15.0;
                        camera.vertical_fov = 1.04;
                        camera.projection = graphics::CameraProjection::Perspective;
                        break;
                    }
                }
                renderer.set_camera(camera, stable_metro_band);
                if (!perf_legacy_building_updates && !playable_city_capture) {
                    const auto view = graphics::building_base_view(camera,static_cast<std::uint32_t>(window.height()));
                    const auto key = graphics::building_base_view_revision(view);
                    if (key != construction_base_view_key) {
                        construction_base_view = view;
                        construction_base_view_key = key;
                        // Keep the latest view for the next construction edit.
                        // Only growable body tiles have view-dependent geometry.
                        if (!parcel_buildings.buildings().empty()) construction_recheck = true;
                    }
                }
                if (quality_lit) {
                    const auto eye = camera.eye_position();
                    const double dx = eye[0] - camera.center_x, dz = eye[2] - camera.center_y;
                    const double horizontal = std::max(0.001, std::hypot(dx, dz));
                    renderer.set_capture_lamp(true, {camera.center_x + 2.0 * dx / horizontal,
                        camera.target_height + 5.5, camera.center_y + 2.0 * dz / horizontal});
                }
                // The terrain is unchanged throughout this presentation pass.
                // Computing its content hash sorts all edited pages, so share
                // the same snapshot across the consumers below.
                const auto frame_terrain_content_hash = terrain_heightfield.render_content_hash();
                renderer.set_terrain_content_hash(frame_terrain_content_hash);
                auto frame_visual_tuning = graphics::visual_tuning_for_purpose(visual_tuning);
                // Legacy quality overrides can select High/Cinematic while the
                // tuning purpose remains custom. Keep these modes unchanged too.
                if (shipping_settings.graphics == shipping::GraphicsPreset::High ||
                    shipping_settings.graphics == shipping::GraphicsPreset::Cinematic) {
                    (void)frame_visual_tuning.set(graphics::VisualTuningId::VegetationLodBias, 1.F);
                    (void)frame_visual_tuning.set(graphics::VisualTuningId::VegetationBillboardPixels, 12.F);
                }
                if (reference_npc_models &&
                    arguments.find(L"--npc-fast-shadows") != std::wstring::npos)
                    (void)frame_visual_tuning.set(
                        graphics::VisualTuningId::GpuShadowCascadeLimit, 1.0F);
                renderer.set_visual_tuning(frame_visual_tuning);
                renderer.set_adaptive_resolution_context(shipping_settings.frame_rate_limit, startup_loading_active);
                effective_visual_tuning = renderer.effective_visual_tuning();
                (void)visual_road_lod_for_camera(camera.world_height);
                visual_building_band = graphics::visual_detail_band_for_camera(
                    static_cast<unsigned>(window.height()), camera.distance, camera.vertical_fov,
                    camera.world_height, camera.projection == graphics::CameraProjection::Perspective,
                    visual_building_band, effective_visual_tuning);
                // Keep the resident population of props stable while zooming.
                // Geometry/visibility LOD must not replace household contents.
                const float wanted_detail_density = effective_visual_tuning.get(
                    graphics::VisualTuningId::NearDetailDensity);
                const auto wanted_base_layer = graphics::GrowableMeshLayer::CompactBase;
                const auto wanted_detail_layer = visual_building_band == graphics::VisualDetailBand::Mid ?
                    graphics::GrowableMeshLayer::MidDetails : graphics::GrowableMeshLayer::NearDetails;
                const float selected_detail_density = wanted_detail_density;
                const auto wanted_body_focus_radius=body_focus_radius_for_tuning(frame_visual_tuning);
                if (active_detail_density != selected_detail_density || active_base_layer != wanted_base_layer ||
                    active_body_focus_radius!=wanted_body_focus_radius) {
                    active_detail_density = selected_detail_density;
                    active_base_layer = wanted_base_layer;
                    active_body_focus_radius=wanted_body_focus_radius;
                    construction_recheck = true;
                    // Rebuild optional details beside their last complete tile.
                    // The immutable request captures density; late results from
                    // an earlier band cannot overwrite this generation.
                    pending_building_detail.reset(); failed_building_detail_tiles.clear();
                    renderer.refresh_building_details();
                    prepare_published_building_details();
                }
                active_detail_layer = wanted_detail_layer;
                const auto disaster_eye = camera.eye_position();
                if (auto debris = disaster_presentation.update(disasters, parcel_buildings,
                        growable_building_catalog, runtime_paths.asset_root, terrain_heightfield,
                        utility_tick, disaster_eye[0], disaster_eye[2],
                        800.0 * effective_visual_tuning.get(graphics::VisualTuningId::DetailRadius)))
                    renderer.set_building_debris_mesh(std::move(*debris));
                renderer.set_disaster_shake(0, 0, 1, 0, 0);
                renderer.set_disaster_wave(0, 0, 0, 1, 0, 0);
                renderer.set_disaster_explosion(0, 0, 1, 0, 0);
                double wave_strength = 0.0, explosion_strength = 0.0;
                std::optional<std::array<double, 6>> wanted_water_shape;
                for (const auto& event : disasters.events()) {
                    if (utility_tick < event.started_tick || !event.duration_ticks) continue;
                    const auto age = static_cast<double>(utility_tick - event.started_tick);
                    if (event.kind == simulation::DisasterKind::Tsunami) {
                        const auto wave = simulation::tsunami_wave(event, utility_tick);
                        if (wave.strength <= wave_strength) continue;
                        wave_strength = wave.strength;
                        renderer.set_disaster_wave(static_cast<float>(event.x), static_cast<float>(event.z),
                            static_cast<float>(wave.front_radius), static_cast<float>(wave.width) *
                                visual_tuning.get(graphics::VisualTuningId::TsunamiBandWidth),
                            static_cast<float>(wave.strength), static_cast<float>(wave.phase));
                        wanted_water_shape = std::array<double, 6>{event.x, event.z, wave.front_radius,
                            wave.width * visual_tuning.get(graphics::VisualTuningId::TsunamiBandWidth),
                            12.0 * wave.strength * visual_tuning.get(graphics::VisualTuningId::TsunamiWaveHeight),
                            terrain_heightfield.config().water_level};
                    } else if (event.kind == simulation::DisasterKind::Missile || event.kind == simulation::DisasterKind::FireExplosion ||
                        event.kind == simulation::DisasterKind::NuclearMeltdown) {
                        const double strength = event.severity * std::max(0.0, 1.0 - age / 20.0);
                        if (strength <= explosion_strength) continue;
                        explosion_strength = strength;
                        renderer.set_disaster_explosion(static_cast<float>(event.x), static_cast<float>(event.z),
                            static_cast<float>(event.kind == simulation::DisasterKind::NuclearMeltdown ? 120.0 : event.radius),
                            static_cast<float>(strength), static_cast<float>(age));
                    }
                }
                const auto wave_terrain_hash = wanted_water_shape ? frame_terrain_content_hash : 0U;
                if (wanted_water_shape != disaster_water_shape || wave_terrain_hash != disaster_water_terrain_hash) {
                    disaster_water_shape = wanted_water_shape;
                    disaster_water_terrain_hash = wave_terrain_hash;
                    if (wanted_water_shape) {
                        const auto& shape = *wanted_water_shape;
                        renderer.set_disaster_water_mesh(graphics::build_disaster_water_mesh(
                            {shape[0], shape[1], shape[2], shape[3], shape[4], shape[5]},
                            [&](double x, double z) { return terrain_heightfield.sample_render_height(x, z); }));
                    } else renderer.set_disaster_water_mesh({});
                }
                for (const auto& event : disasters.events()) {
                    if (event.kind != simulation::DisasterKind::Earthquake ||
                        utility_tick < event.started_tick || utility_tick - event.started_tick >= event.duration_ticks) continue;
                    const auto age = static_cast<double>(utility_tick - event.started_tick);
                    renderer.set_disaster_shake(static_cast<float>(event.x), static_cast<float>(event.z),
                        static_cast<float>(event.radius), static_cast<float>(event.severity *
                            (1.0 - age / static_cast<double>(event.duration_ticks))), static_cast<float>(age * 0.7));
                    break;
                }
                const bool photo_perspective = photo_mode && camera.projection == graphics::CameraProjection::Perspective;
                const bool gameplay_lens = !photo_mode && capture_accumulation_seconds <= 0.0 &&
                    visual_tuning.get(graphics::VisualTuningId::PlayDof) >= 0.5F;
                // Gameplay lens follows what the player looks at: focus on the camera target, and
                // widen the sharp band with distance so street, district and overview views each
                // keep their subject sharp. A fixed 250 m focus blurred whole districts from above.
                // PlayFocusRange stays the minimum sharp width; the focus eases over ~0.25 s so
                // zooming does not pump.
                static double gameplay_focus_metres = -1.0;
                {
                    const auto eye = camera.eye_position();
                    const double target_focus = std::clamp(std::hypot(eye[0] - camera.center_x,
                        eye[1] - camera.target_height, eye[2] - camera.center_y), 15.0, 8000.0);
                    const double ease = 1.0 - std::exp(-std::max(0.0, static_cast<double>(frame_delta)) / .25);
                    gameplay_focus_metres = gameplay_focus_metres < 0.0 || !std::isfinite(gameplay_focus_metres) ?
                        target_focus : gameplay_focus_metres + (target_focus - gameplay_focus_metres) * ease;
                }
                // "Gameplay autofocus" off restores the fixed focus distance from the settings.
                const bool gameplay_autofocus = visual_tuning.get(graphics::VisualTuningId::PlayAutoFocus) >= .5F;
                const float gameplay_focus = gameplay_autofocus ? static_cast<float>(gameplay_focus_metres) :
                    visual_tuning.get(graphics::VisualTuningId::PlayFocusDepth);
                const float gameplay_sharp_range = gameplay_autofocus ? std::max(
                    visual_tuning.get(graphics::VisualTuningId::PlayFocusRange) * .5F, gameplay_focus * .6F) :
                    visual_tuning.get(graphics::VisualTuningId::PlayFocusRange) * .5F;
                renderer.set_photo_effects(photo_perspective ?
                    std::array<float,3>{photo_manual_depth,photo_blur,photo_grade} :
                    std::array<float,3>{gameplay_focus,
                        gameplay_lens ? visual_tuning.get(graphics::VisualTuningId::PlayBlur) : 0.0F,
                        visual_tuning.get(graphics::VisualTuningId::PlayGrade)});
                renderer.set_photo_lens(photo_perspective ? photo_cursor_uv : std::array<float,2>{.5F,.5F},
                    photo_perspective && photo_autofocus,
                    photo_perspective ? photo_sharp_range : gameplay_sharp_range,
                    gameplay_lens);
                renderer.set_exact_flat_terrain(exact_flat_terrain_scene());
                renderer.set_horizon_haze(regional_city_fixture && playable_city_blueprint.has_value(),
                    playable_city_blueprint ? static_cast<float>(playable_city_blueprint->config.blocks_x * playable_city_blueprint->config.block_spacing) : 0.0F,
                    playable_city_blueprint ? static_cast<float>(playable_city_blueprint->config.blocks_z * playable_city_blueprint->config.block_spacing) : 0.0F);
                if (capture_sequence_dof) {
                    renderer.set_photo_effects({250.0F,.32F,.15F});
                    renderer.set_photo_lens({.5F,.5F},true,70.0F);
                }
                if (photo_dof_test) {
                    renderer.set_photo_effects({photo_dof_test_sharp ? -2.0F : -1.0F, 1.0F, 0.0F});
                }
                if (photo_focus_test) {
                    renderer.set_photo_effects({-3.0F,0.0F,0.0F});
                    renderer.set_photo_lens(photo_cursor_uv,true,photo_sharp_range);
                }
                if (metropolis_aerial_test) renderer.set_photo_effects({-4.0F,0.0F,0.0F});
                const double rail_visual_interpolation = train_render_interpolation.alpha;
                const auto rail_zoom_band = graphics::metro_zoom_band(camera.world_height,
                    static_cast<double>(window.width()) / std::max(1U, window.height()));
                const bool draw_local_vegetation=graphics::metro_draw_vegetation(stable_metro_band);
                constexpr double vegetation_tile_size = graphics::terrain_vegetation_tile_size;
                const auto next_vegetation_x = static_cast<std::int32_t>(
                    std::floor(camera.center_x / vegetation_tile_size));
                const auto next_vegetation_z = static_cast<std::int32_t>(
                    std::floor(camera.center_y / vegetation_tile_size));
                const bool vegetation_focus_changed=next_vegetation_x!=vegetation_residency_x ||
                    next_vegetation_z!=vegetation_residency_z;
                const auto next_vegetation_terrain_revision = frame_terrain_content_hash;
                const auto next_vegetation_road_revision = road_source_content_hash();
                const auto vegetation_population_started = std::chrono::steady_clock::now();
                bool vegetation_population_updated = false;
                if (draw_local_vegetation &&
                    (!vegetation_resident ||
                     vegetation_focus_changed ||
                     next_vegetation_terrain_revision != vegetation_terrain_revision ||
                     next_vegetation_road_revision != vegetation_road_revision ||
                     regional_sites_generation != vegetation_facility_generation)) {
                    graphics::TerrainVegetationView view;
                    view.bounds = graphics::terrain_vegetation_residency_bounds(
                        {next_vegetation_x,next_vegetation_z});
                    // Request stable world tiles. Actual tree/canopy coverage
                    // follows the unsnapped camera in the renderer.
                    view.center = {(next_vegetation_x+.5)*vegetation_tile_size,
                        (next_vegetation_z+.5)*vegetation_tile_size};
                    view.excluded_footprints = scenery_sites;
                    view.excluded_areas = placed_areas;
                    if (asset_utility_capture && quality_index >= 0) {
                        // Audit a model, not procedural background trees poking
                        // through its roof/tracks. The actual specimen's trees
                        // remain in the authored mesh; only world foliage is
                        // excluded from its measured envelope plus crown radius.
                        const auto& audit = asset_utility_gallery_layout;
                        view.excluded_bounds = graphics::RoadRenderBounds{
                            audit.center_x-audit.width*.5-12.0,
                            audit.center_z-audit.depth*.5-12.0,
                            audit.center_x+audit.width*.5+12.0,
                            audit.center_z+audit.depth*.5+12.0};
                    }
                    // The immutable blueprint landscape already owns its local
                    // park/periurban trees. Retain those and instance only the
                    // world layer beyond its former road-AABB dressing region.
                    if (playable_city_blueprint && !road_source.nodes().empty()) {
                        double minimum_x = std::numeric_limits<double>::max();
                        double minimum_z = std::numeric_limits<double>::max();
                        double maximum_x = std::numeric_limits<double>::lowest();
                        double maximum_z = std::numeric_limits<double>::lowest();
                        for (const auto& node : road_source.nodes()) {
                            minimum_x = std::min(minimum_x, node.position.x);
                            maximum_x = std::max(maximum_x, node.position.x);
                            minimum_z = std::min(minimum_z, node.position.y);
                            maximum_z = std::max(maximum_z, node.position.y);
                        }
                        minimum_x -= 600.0; maximum_x += 600.0;
                        minimum_z -= 600.0; maximum_z += 600.0;
                        view.excluded_bounds = graphics::RoadRenderBounds{
                            minimum_x, minimum_z, maximum_x, maximum_z};
                        view.hachiyo_hillside_handoff = !asset_utility_capture &&
                            playable_city_blueprint->config.enable_megaregion &&
                            terrain::terrain_generator_is_hachiyo(terrain_config.generator_version);
                    }
                    const auto request_started = std::chrono::steady_clock::now();
                    const bool vegetation_changed = [&] {
                        core::HitchScope hitch_scope_1("vegetation-request", "roads", road_source.segments().size());
                        return terrain_vegetation_worker.request(terrain_heightfield,
                            road_source, next_vegetation_road_revision, std::move(view));
                    }();
                    frame_phases.vegetation_request_ms = std::chrono::duration<double,std::milli>(
                        std::chrono::steady_clock::now()-request_started).count();
                    // The previous forest stays on screen until the worker publishes the rebuilt
                    // scene; clearing it here made trees vanish after every road or terrain edit.
                    (void)vegetation_changed;
                    vegetation_population_updated = true;
                    vegetation_residency_x = next_vegetation_x;
                    vegetation_residency_z = next_vegetation_z;
                    vegetation_resident = true;
                    vegetation_terrain_revision = next_vegetation_terrain_revision;
                    vegetation_road_revision = next_vegetation_road_revision;
                    vegetation_facility_generation = regional_sites_generation;
                }
                // Ready-only publication. Keep existing coverage while a newer
                // camera view is being built; never block on a worker future.
                if (auto ready = [&] {
                    const auto started = std::chrono::steady_clock::now();
                    auto result = terrain_vegetation_worker.poll();
                    frame_phases.vegetation_poll_ms = std::chrono::duration<double,std::milli>(
                        std::chrono::steady_clock::now()-started).count();
                    return result;
                }()) {
                    // Guard the final handoff too: a completed older scene must
                    // never put trees back inside the current physical sites.
                    ready->render_scene=graphics::prepare_terrain_vegetation_publication(*ready,scenery_sites,placed_areas);
                    if(ready->render_scene) ready->instances=ready->render_scene->instance_count;
                    if (ready->publication == graphics::TerrainVegetationResult::Publication::Replace)
                        terrain_vegetation_metrics = ready->population;
                    vegetation_population_updated = true;
                    // Per-publication counters below retain diagnostics without
                    // synchronous file/console I/O on the render thread. A Trace
                    // write here measured over 21 ms despite the tiny payload.
                    const auto install_started = std::chrono::steady_clock::now();
                    entity_pick_index.vegetation(ready->render_scene);
                    if (world_selection.current().kind == ui::SelectionKind::Tree && world_selection.current().generation==0U) {
                        selected_tree=entity_pick_index.tree(world_selection.current().id,
                            selected_tree_tile_x,selected_tree_tile_z);
                        if (!selected_tree) {
                            if(selection_diagnostics)core::log_format(core::LogLevel::Info,
                                "Selection diagnostic vegetation clear: id={} tile_x={} tile_z={}",
                                world_selection.current().id,selected_tree_tile_x,selected_tree_tile_z);
                            world_selection.clear(); player_ui.selected_entity.reset();
                            page_upload_required=true; preview_upload_required=true;
                        }
                    }
                    displayed_vegetation_scene=ready->render_scene;
                    renderer.set_terrain_vegetation_scene(std::move(ready->render_scene));
                    frame_phases.vegetation_install_ms = std::chrono::duration<double,std::milli>(
                        std::chrono::steady_clock::now()-install_started).count();
                }
                if (vegetation_population_updated)
                    frame_phases.vegetation_population_ms =
                        std::chrono::duration<double, std::milli>(
                            std::chrono::steady_clock::now() - vegetation_population_started).count();
                if (vegetation_resident) {
                    const auto visibility_started = std::chrono::steady_clock::now();
                    renderer.update_terrain_vegetation_visibility();
                    frame_phases.vegetation_visibility_ms = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - visibility_started).count();
                }
                const bool riparian_visible = rail_zoom_band <= graphics::MetroZoomBand::Block;
                constexpr double riparian_snap = 256.0;
                const auto next_riparian_x = static_cast<std::int32_t>(
                    std::floor(camera.center_x / riparian_snap));
                const auto next_riparian_z = static_cast<std::int32_t>(
                    std::floor(camera.center_y / riparian_snap));
                const auto next_riparian_terrain = frame_terrain_content_hash;
                const auto next_riparian_roads = road_source_content_hash();
                const auto next_riparian_buildings = authored_building_revision_valid ?
                    authored_building_revision : 0U;
                const std::array<std::uint64_t,5> riparian_key{terrain_generation_epoch,
                    next_riparian_terrain,next_riparian_roads,next_riparian_buildings,regional_sites_generation};
                if (auto ready=riparian_worker.poll()) {
                    frame_phases.riparian_build_ms=0.0; // Generation now runs on the worker.
                    if (riparian_visible && ready->key==riparian_key &&
                        ready->x==next_riparian_x && ready->z==next_riparian_z) {
                        const auto started=std::chrono::steady_clock::now();
                        renderer.set_riparian_dressing_mesh(*ready->mesh);
                        frame_phases.riparian_upload_ms=std::chrono::duration<double,std::milli>(
                            std::chrono::steady_clock::now()-started).count();
                        riparian_tile_x=ready->x; riparian_tile_z=ready->z;
                        riparian_terrain_revision=next_riparian_terrain;
                        riparian_road_revision=next_riparian_roads;
                        riparian_building_revision=next_riparian_buildings;
                        riparian_facility_generation=regional_sites_generation;
                        riparian_mesh_active=true;
                    }
                }
                const bool riparian_content_changed=next_riparian_terrain!=riparian_terrain_revision ||
                    next_riparian_roads!=riparian_road_revision ||
                    next_riparian_buildings!=riparian_building_revision ||
                    regional_sites_generation!=riparian_facility_generation ||
                    riparian_prefetch_key[0]!=terrain_generation_epoch;
                // Edits must never leave stale props inside a new road/building.
                // Camera travel alone keeps the last complete patch visible.
                if ((!riparian_visible || riparian_content_changed) && riparian_mesh_active) {
                    renderer.set_riparian_dressing_mesh({});
                    riparian_mesh_active=false;
                }
                if (riparian_visible && !riparian_worker.busy()) {
                    const bool missing=!riparian_mesh_active || next_riparian_x!=riparian_tile_x ||
                        next_riparian_z!=riparian_tile_z;
                    const auto predicted_x=static_cast<std::int32_t>(std::floor(
                        (camera.center_x+scenery_velocity_x*.75)/riparian_snap));
                    const auto predicted_z=static_cast<std::int32_t>(std::floor(
                        (camera.center_y+scenery_velocity_z*.75)/riparian_snap));
                    const auto wanted=std::pair{missing?next_riparian_x:predicted_x,
                        missing?next_riparian_z:predicted_z};
                    if (missing || (wanted!=std::pair{next_riparian_x,next_riparian_z} &&
                        (!riparian_prefetched || *riparian_prefetched!=wanted || riparian_prefetch_key!=riparian_key))) {
                        core::HitchScope hitch_scope_4("riparian-snapshot", "parcels", parcel_buildings.parcels().size());
                        graphics::RiparianStreamJob job;
                        // The worker dresses +/-500 m around the cell centre; copy only
                        // the resident pages it can reach, not the whole residency set.
                        {
                            const double cx=(wanted.first+.5)*riparian_snap,cz=(wanted.second+.5)*riparian_snap;
                            job.terrain=terrain_heightfield.render_region_snapshot(cx-600.0,cz-600.0,cx+600.0,cz+600.0);
                        }
                        // Copying the whole road network (15k segments in Hachiyo) for every
                        // riparian cell cost ~30-45 ms each time the camera crossed a cell.
                        // Share one immutable snapshot until the roads actually change.
                        static std::shared_ptr<const transport::RoadNetworkSource> riparian_roads_snapshot;
                        static std::uint64_t riparian_roads_snapshot_hash = 0U;
                        if (!riparian_roads_snapshot || riparian_roads_snapshot_hash != next_riparian_roads) {
                            riparian_roads_snapshot = std::make_shared<const transport::RoadNetworkSource>(road_source);
                            riparian_roads_snapshot_hash = next_riparian_roads;
                        }
                        job.roads=riparian_roads_snapshot;
                        job.key=riparian_key; job.x=wanted.first; job.z=wanted.second;
                        const double x=(job.x+.5)*riparian_snap,z=(job.z+.5)*riparian_snap;
                        for (const auto& parcel:std::as_const(parcel_buildings).parcels()) {
                            const double radius=std::hypot(parcel.footprint.width,parcel.footprint.depth)*.5+1.0;
                            if (std::abs(parcel.footprint.center_x-x)<=500+radius &&
                                std::abs(parcel.footprint.center_z-z)<=500+radius)
                                job.parcels.push_back(parcel.footprint);
                        }
                        for(const auto& site:scenery_sites) {
                            const double radius=std::hypot(site.width,site.depth)*.5+1.0;
                            if(std::abs(site.center_x-x)<=500+radius &&
                                std::abs(site.center_z-z)<=500+radius)
                                job.parcels.push_back(site);
                        }
                        for (const auto& area : placed_areas) {
                            const auto bounds = land_use::area_bounds(area.boundary);
                            if (bounds.min_x <= x + 500.0 && bounds.max_x >= x - 500.0 &&
                                bounds.min_z <= z + 500.0 && bounds.max_z >= z - 500.0)
                                job.areas.push_back(area);
                        }
                        riparian_prefetched=wanted;
                        riparian_prefetch_key=riparian_key;
                        riparian_worker.submit(std::move(job));
                    }
                }
                // Short grass is derived scenery local to the camera eye.
                // Expensive city/rail footprint collection happens only when
                // this small resident disk or physical world content changes.
                const bool near_grass_visible = photo_mode && camera.world_height < 200.0 &&
                    rail_zoom_band <= graphics::MetroZoomBand::Block;
                const auto near_grass_cpu_started = std::chrono::steady_clock::now();
                if (near_grass_visible) {
                    const auto* retained_near_roads = use_retained_road_lods() ?
                        ready_road_lods[road_lod_index(graphics::CorridorRenderLod::Near)].get() : nullptr;
                    constexpr double near_grass_snap = 16.0;
                    const auto eye = camera.eye_position();
                    const auto tile_x = static_cast<std::int64_t>(std::floor(eye[0] / near_grass_snap));
                    const auto tile_z = static_cast<std::int64_t>(std::floor(eye[2] / near_grass_snap));
                    const auto spatial_revision = parcel_buildings.spatial_revision();
                    std::array<std::uint64_t,13U> content_key{
                        frame_terrain_content_hash, road_source_content_hash(),
                        spatial_revision.value_or(0U),
                        !spatial_revision && authored_building_revision_valid ? authored_building_revision : 0U,
                        station_pedestrian_obstacle_revision, rail_network.state_hash(),
                        rail_vertical_slice.static_visual_revision(), metro_edit_generation,
                        news_session_revision, station_pedestrian_corridor_revision,
                        landscape_cache_misses, parcel_ground_generation,regional_sites_generation};
                    if (retained_near_roads) content_key[1] ^= 0x9e3779b97f4a7c15ULL;
                    // Condition changes need not move a footprint. Invalidate
                    // grass only when a nearby building crosses a decay band.
                    for (const auto& entity : std::as_const(parcel_buildings).buildings()) {
                        const auto* parcel=std::as_const(parcel_buildings).find(entity.parcel);
                        if (parcel && std::hypot(parcel->footprint.center_x-eye[0],
                                parcel->footprint.center_z-eye[2])<160.)
                            content_key[3]^=(entity.id*0x9e3779b97f4a7c15ULL)*
                                (1U+graphics::building_condition_band(entity));
                    }
                    if(near_grass_mesh_active &&
                        near_grass_content_key.back()!=regional_sites_generation) {
                        renderer.set_near_grass_mesh({});
                        near_grass_mesh_active=false;
                    }
                    if (auto ready = near_grass_worker.poll()) {
                        auto completed = std::move(*ready);
                        near_grass_worker_max_ms = std::max(near_grass_worker_max_ms, completed.generation_ms);
                        if (completed.matches(tile_x, tile_z, content_key)) {
                            renderer.set_near_grass_mesh(completed.grass.mesh);
                            near_grass_vertex_count = completed.grass.mesh.vertices.size();
                            near_grass_metrics = completed.metrics;
                            near_grass_tile_x = completed.x;
                            near_grass_tile_z = completed.z;
                            near_grass_content_key = completed.key;
                            near_grass_mesh_active = true;
                            const auto now = std::chrono::steady_clock::now();
                            if (now >= near_grass_log_after) {
                                core::log_format(core::LogLevel::Info,
                                    "Near grass: tufts {} vertices {} crevices {} lot {} candidates {} road reject {} occupied reject {} paving reject {} terrain reject {} water reject {} budget {} generation {:.3f} ms",
                                    near_grass_metrics.tufts,near_grass_vertex_count,
                                    near_grass_metrics.crevice_tufts,near_grass_metrics.lot_tufts,
                                    near_grass_metrics.candidates,near_grass_metrics.road_rejected,
                                    near_grass_metrics.parcel_rejected,near_grass_metrics.additional_rejected,
                                    near_grass_metrics.terrain_rejected,near_grass_metrics.water_rejected,
                                    near_grass_metrics.budget_limited,completed.generation_ms);
                                near_grass_log_after = now + std::chrono::seconds(5);
                            }
                        } else ++near_grass_discarded;
                    }
                    // At most one job is active. While it runs, the latest
                    // camera/content state replaces all intermediate requests;
                    // the old mesh stays visible until a matching result arrives.
                    if (!near_grass_worker.busy() && (!near_grass_mesh_active || tile_x != near_grass_tile_x ||
                        tile_z != near_grass_tile_z || content_key != near_grass_content_key)) {
                        const auto grass_snapshot_started = std::chrono::steady_clock::now();
                        graphics::NearGrassRequest request;
                        request.focus = {(static_cast<double>(tile_x) + .5) * near_grass_snap,
                            (static_cast<double>(tile_z) + .5) * near_grass_snap};
                        request.radius = 80.0;
                        request.full_density_radius = 55.0;
                        request.cell_size = 1.0;
                        request.density = .80;
                        request.maximum_tufts = 16'000U;
                        request.crevice_weeds = true;
                        // The snapped focus can be 11.4 m from the eye; this
                        // keeps crevices within about 60 m without shader edits.
                        request.crevice_radius = 48.0;
                        std::vector<building::ParcelFootprint> occupied_ground;
                        const auto append_occupied = [&](const building::ParcelFootprint& footprint) {
                            const double reach = request.radius +
                                std::hypot(footprint.width,footprint.depth) * .5 + 1.0;
                            if (std::hypot(footprint.center_x-request.focus.x,
                                    footprint.center_z-request.focus.y) <= reach)
                                occupied_ground.push_back(footprint);
                        };
                        // Empty zoned parcels remain available to vegetation;
                        // actual buildings and public facility slabs exclude it.
                        for (const auto& obstacle : placement_obstacles(0U,true)) {
                            if (obstacle.boundary.empty()) append_occupied({obstacle.x,obstacle.z,obstacle.width,
                                obstacle.depth,obstacle.rotation});
                        }
                        for(const auto& site:regional_sites) append_occupied(site);
                        std::unordered_map<rail::RailNodeId,const rail::RailNode*> grass_rail_nodes;
                        grass_rail_nodes.reserve(rail_network.nodes().size());
                        for (const auto& node : rail_network.nodes()) grass_rail_nodes.emplace(node.id,&node);
                        for (const auto& edge : rail_network.edges()) {
                            if (!edge.enabled || edge.elevation_mode != rail::RailElevationMode::Surface) continue;
                            const auto from = grass_rail_nodes.find(edge.from);
                            const auto to = grass_rail_nodes.find(edge.to);
                            if (from == grass_rail_nodes.end() || to == grass_rail_nodes.end()) continue;
                            const double dx = to->second->x-from->second->x;
                            const double dz = to->second->z-from->second->z;
                            const double length = std::hypot(dx,dz);
                            if (length <= 1.0e-6) continue;
                            // Network edges are the tessellated physical rail
                            // path. Include a modest ballast shoulder on each side.
                            append_occupied({(from->second->x+to->second->x)*.5,
                                (from->second->z+to->second->z)*.5,length,4.2,std::atan2(dz,dx)});
                        }
                        std::unordered_map<transport::RoadSegmentId,double> custom_grass_widths;
                        std::unordered_map<transport::RoadSegmentId,std::vector<graphics::NearGrassSeam>> custom_grass_seams;
                        custom_grass_widths.reserve(corridor_runtime.bindings().size());
                        for (const auto& binding : corridor_runtime.bindings())
                            if (binding.runtime) {
                                custom_grass_widths.emplace(binding.segment_id,binding.runtime->total_width*.5);
                                custom_grass_seams.emplace(binding.segment_id,graphics::near_grass_road_seams(*binding.runtime));
                            }
                        const auto road_pages = retained_near_roads ? retained_near_roads->pages() : road_cache.pages();
                        graphics::RoadRenderMesh decoded_road;
                        for (const auto* page : road_pages) {
                            if (!page || page->bounds.maximum_x<request.focus.x-request.crevice_radius ||
                                page->bounds.minimum_x>request.focus.x+request.crevice_radius ||
                                page->bounds.maximum_y<request.focus.y-request.crevice_radius ||
                                page->bounds.minimum_y>request.focus.y+request.crevice_radius) continue;
                            if (page->geometry.bytes.empty()) {
                                graphics::append_near_grass_roadside_roots(request, page->mesh);
                            } else {
                                page->geometry.decode(decoded_road);
                                graphics::append_near_grass_roadside_roots(request, decoded_road);
                            }
                        }
                        // Managed public underlays and decorative open spaces
                        // can be paved without a simulation building/parcel.
                        // Index their actual ground triangles once per landscape
                        // revision; each grass update queries only nearby bins.
                        if (near_grass_landscape_generation != landscape_cache_misses) {
                            near_grass_landscape_surfaces.rebuild(cached_landscape_mesh,
                                [&](double x,double z) {return terrain_heightfield.sample_render_height(x,z);});
                            near_grass_landscape_generation = landscape_cache_misses;
                        }
                        auto local_surfaces = near_grass_landscape_surfaces.local(
                            request.focus.x,request.focus.y,request.radius+1.0);
                        for (const auto& area : placed_areas) {
                            const auto bounds = land_use::area_bounds(area.boundary);
                            const double radius = request.radius + 1.0;
                            if (bounds.min_x > request.focus.x + radius || bounds.max_x < request.focus.x - radius ||
                                bounds.min_z > request.focus.y + radius || bounds.max_z < request.focus.y - radius) continue;
                            for (const auto& triangle : land_use::triangulate_area(area.boundary)) {
                                std::array<graphics::parcel_ground::Point, 3> points;
                                for (std::size_t i = 0; i < points.size(); ++i) {
                                    const auto& point = area.boundary[triangle[i]];
                                    points[i] = {point.x, point.z};
                                }
                                local_surfaces.reserve_polygon(points);
                            }
                        }
                        // Hard public reservations also apply to crevices;
                        // private paving below is permitted only by explicit
                        // wall/boundary bands or abandoned-lot open ground.
                        auto crevice_surfaces=local_surfaces;
                        std::vector<graphics::GrowableBuildingPhysicalBounds> grass_bounds;
                        std::string grass_bounds_error;
                        if (graphics::capture_growable_building_physical_bounds(parcel_buildings,
                                growable_building_catalog,runtime_paths.asset_root,&terrain_heightfield,
                                utility_tick,grass_bounds,nullptr,&grass_bounds_error)) {
                            std::unordered_map<building::BuildingId,const graphics::GrowableBuildingPhysicalBounds*> by_id;
                            for (const auto& bound : grass_bounds) by_id.emplace(bound.building_id,&bound);
                            for (const auto& entity : std::as_const(parcel_buildings).buildings()) {
                                const auto found=by_id.find(entity.id);
                                const auto* parcel=std::as_const(parcel_buildings).find(entity.parcel);
                                if (found==by_id.end() || !parcel ||
                                    entity.lifecycle==building::BuildingLifecycleState::UnderConstruction) continue;
                                const auto& bound=*found->second;
                                if (std::hypot(bound.center_x-request.focus.x,bound.center_z-request.focus.y)>
                                    request.crevice_radius+std::hypot(bound.width,bound.depth)*.5) continue;
                                request.sites.push_back({{bound.center_x,bound.center_z,bound.width,bound.depth,bound.rotation},
                                    parcel->footprint,bound.base_elevation,entity.variation_seed ^ (entity.id*0x9e3779b97f4a7c15ULL),
                                    graphics::building_condition_band(entity)});
                            }
                        } else core::log_format(core::LogLevel::Warning,"Grass physical bounds unavailable: {}",grass_bounds_error);
                        // The actual private paving is a clipped property
                        // polygon and can extend beyond its recorded lot.
                        for (const auto& entity : std::as_const(parcel_buildings).buildings()) {
                            if (entity.lifecycle == building::BuildingLifecycleState::Demolished ||
                                entity.lifecycle == building::BuildingLifecycleState::Vacant ||
                                entity.lifecycle == building::BuildingLifecycleState::Planned) continue;
                            const auto* parcel = std::as_const(parcel_buildings).find(entity.parcel);
                            if (!parcel || std::hypot(parcel->footprint.center_x-request.focus.x,
                                    parcel->footprint.center_z-request.focus.y) >
                                request.radius+std::max(72.0,std::hypot(parcel->footprint.width,
                                    parcel->footprint.depth)*.5)+1.0) continue;
                            if (const auto boundary=parcel_ground_boundaries.find(parcel->id);
                                boundary!=parcel_ground_boundaries.end()) local_surfaces.reserve_polygon(boundary->second);
                        }
                        graphics::NearGrassJob job;
                        job.terrain = terrain_heightfield.render_world_snapshot();
                        job.roads = std::make_shared<const transport::RoadNetworkSource>(road_source);
                        job.occupied = std::move(occupied_ground);
                        job.request = std::move(request);
                        job.surfaces = std::move(local_surfaces);
                        job.crevice_surfaces = std::move(crevice_surfaces);
                        job.road_widths = std::move(custom_grass_widths);
                        job.road_seams = std::move(custom_grass_seams);
                        job.seed = terrain_heightfield.config().seed;
                        job.x = tile_x; job.z = tile_z; job.key = content_key;
                        near_grass_worker.submit(std::move(job));
                        ++near_grass_submitted;
                        near_grass_snapshot_max_ms = std::max(near_grass_snapshot_max_ms,
                            std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-grass_snapshot_started).count());
                    }
                } else {
                    if (auto ready = near_grass_worker.poll()) {
                        const auto& completed = *ready;
                        near_grass_worker_max_ms = std::max(near_grass_worker_max_ms, completed.generation_ms);
                        ++near_grass_discarded;
                    }
                    if (near_grass_mesh_active) {
                        renderer.set_near_grass_mesh({});
                        near_grass_mesh_active = false;
                        near_grass_metrics = {};
                        near_grass_vertex_count = 0U;
                    }
                }
                frame_phases.near_grass_cpu_ms = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - near_grass_cpu_started).count();
                const auto rail_render_lod = visual_road_lod_for_camera(
                    camera.world_height);
                // Detailed rail is one upload/draw today, so build only the
                // stable near-field rectangle rather than feeding regional
                // topology to the rasterizer and relying on viewport clipping.
                // Perspective footprints are asymmetric: a camera-centred
                // square can end inside the far half of the screen and make a
                // railway appear to terminate at a coincident crossing. Cover
                // the actual ground footprint plus a quantized guard band.
                const double rail_render_extent = rail_zoom_band == graphics::MetroZoomBand::Close ? 256.0 :
                    rail_zoom_band == graphics::MetroZoomBand::Block ? 2048.0 : 8192.0;
                const double rail_render_snap = rail_render_extent / 8.0;
                const transport::RoadWorldPosition rail_render_center{
                    std::round(camera.center_x / rail_render_snap) * rail_render_snap,
                    std::round(camera.center_y / rail_render_snap) * rail_render_snap};
                const double rail_render_half = rail_render_extent * 0.5;
                auto rail_render_bounds = graphics::RoadRenderBounds{
                    rail_render_center.x - rail_render_half, rail_render_center.y - rail_render_half,
                    rail_render_center.x + rail_render_half, rail_render_center.y + rail_render_half};
                const auto camera_ground_footprint = graphics::metro_camera_ground_footprint(
                    camera, window.width(), window.height(), camera.target_height);
                const auto camera_visible_width = graphics::visible_world_width(
                    camera.world_height,
                    static_cast<double>(window.width()) / std::max(1U, window.height()));
                const double rail_guard_margin = std::max(48.0, camera_visible_width * 0.12);
                if (camera_ground_footprint.valid) {
                    const auto required = graphics::metro_expand_bounds(
                        camera_ground_footprint.bounds, rail_guard_margin);
                    rail_render_bounds = {
                        std::floor(required.minimum_x / rail_render_snap) * rail_render_snap,
                        std::floor(required.minimum_y / rail_render_snap) * rail_render_snap,
                        std::ceil(required.maximum_x / rail_render_snap) * rail_render_snap,
                        std::ceil(required.maximum_y / rail_render_snap) * rail_render_snap};
                }
                // Road users are presentation representatives of citywide
                // aggregate flow. Build them for the actual perspective
                // footprint plus a quantized guard band, rather than a fixed
                // camera-centred square that can end inside the viewport.
                const auto& activity_footprint = camera_ground_footprint;
                const auto activity_visible_width = camera_visible_width;
                const auto activity_guard_margin = std::max(120.0, activity_visible_width * 0.22);
                const auto activity_snap = std::max(32.0, activity_guard_margin * 0.5);
                auto road_activity_bounds = rail_render_bounds;
                if (activity_footprint.valid) {
                    road_activity_bounds.minimum_x = std::floor(
                        (activity_footprint.bounds.minimum_x - activity_guard_margin) /
                            activity_snap) * activity_snap;
                    road_activity_bounds.minimum_y = std::floor(
                        (activity_footprint.bounds.minimum_y - activity_guard_margin) /
                            activity_snap) * activity_snap;
                    road_activity_bounds.maximum_x = std::ceil(
                        (activity_footprint.bounds.maximum_x + activity_guard_margin) /
                            activity_snap) * activity_snap;
                    road_activity_bounds.maximum_y = std::ceil(
                        (activity_footprint.bounds.maximum_y + activity_guard_margin) /
                            activity_snap) * activity_snap;
                }
                auto road_activity_visibility = graphics::road_activity_visibility_for_camera(
                    camera.world_height);
                // Avoid dynamic-buffer churn from sub-pixel zoom changes while
                // retaining a smooth sixteen-step cross-fade.
                road_activity_visibility.individual = std::round(
                    road_activity_visibility.individual * 16.0) / 16.0;
                road_activity_visibility.flow = std::round(
                    road_activity_visibility.flow * 16.0) / 16.0;
                graphics::RoadActivityConfig road_activity_config;
                road_activity_config.persistent_local_traffic = new200k_city_fixture;
                road_activity_config.minimum_vehicles_per_origin = new200k_city_fixture ? 3U : 2U;
                road_activity_config.minimum_pedestrians_per_origin = new200k_city_fixture ? 3U : 2U;
                road_activity_config.authored_pedestrians = reference_npc_models;
                if (reference_npc_models) {
                    road_activity_config.maximum_authored_near_pedestrians = 32U;
                    road_activity_config.maximum_authored_mid_pedestrians = 256U;
                }
                road_activity_config.driveway_accesses=city_driveway_access_snapshot;
                const auto crossing_signature=(app::level_crossing_rail_geometry_signature(rail_network)^
                    road_source.committed_change_stamp())*1099511628211ULL^frame_terrain_content_hash;
                if(crossing_signature!=level_crossing_topology_signature) {
                    std::vector<app::LevelCrossingTrainObservation> crossing_trains;
                    const auto observe=[&](std::span<const rail::RailVehiclePose> poses) {
                        for(const auto& pose:poses) {
                            if(!pose.valid)continue;
                            const auto edge=std::find_if(rail_network.edges().begin(),rail_network.edges().end(),
                                [&](const auto& candidate){return candidate.id==pose.edge_id;});
                            if(edge==rail_network.edges().end() || edge->elevation_mode!=rail::RailElevationMode::Surface)continue;
                            const auto service=std::find_if(rail_network.services().begin(),rail_network.services().end(),
                                [&](const auto& candidate){return candidate.id==pose.service_id;});
                            if(service==rail_network.services().end() || service->state!=rail::RailOperatingState::Active)continue;
                            crossing_trains.push_back({static_cast<float>(pose.x),static_cast<float>(pose.z),
                                static_cast<float>(pose.heading_radians),static_cast<float>(service->motion.train_length_metres),
                                static_cast<float>(pose.speed_metres_per_second),pose.dwelling,pose.signal_held,
                                static_cast<float>(pose.elevation),true});
                        }
                    };
                    observe(generic_rail_vehicle_runtime.poses());
                    if(rail_vertical_slice.train_visible())observe(rail_vertical_slice.train_poses());
                    const auto sites=app::discover_level_crossings(road_source,rail_network,&terrain_heightfield);
                    const bool changed=app::reconcile_level_crossing_gates(sites,crossing_trains,
                        level_crossing_gates,level_crossing_warning_seconds);
                    level_crossing_topology_changed=level_crossing_topology_changed||changed;
                    if(changed) {
                        level_crossing_emitters.clear();
                        for(std::size_t i=0;i<level_crossing_gates.size();++i) {
                            const auto& gate=level_crossing_gates[i];
                            level_crossing_emitters.push_back({i+1U,{static_cast<float>(gate.crossing.x),
                                static_cast<float>(gate.crossing.elevation),static_cast<float>(gate.crossing.z)},gate.warning});
                        }
                    }
                    level_crossing_topology_signature=crossing_signature;
                }
                refresh_road_activity_controls();
                road_activity_config.road_layouts = road_activity_layouts;
                road_activity_config.crossing_controls = road_activity_crossings;
                road_activity_config.cache_centerlines =
                    arguments.find(L"--perf-uncached-road-activity") == std::wstring::npos;
                road_activity_config.individual_visibility = road_activity_visibility.individual;
                road_activity_config.flow_visibility = road_activity_visibility.flow;
                // Preserve the inhabited fixture baseline and capture-only actor budgets.
                if (playable_city_blueprint) road_activity_config.minimum_visible_flow = 0.0;
                const bool metropolitan_activity_hero = playable_city_capture && playable_city_blueprint &&
                    playable_city_blueprint->config.target_population >= 750'000U &&
                    playable_city_capture_view == L"hero";
                const bool megacity_activity_hero = metropolitan_activity_hero &&
                    playable_city_blueprint->config.target_population >= 5'000'000U;
                if (megacity_activity_hero) {
                    road_activity_config.maximum_vehicles = 1'200U;
                    road_activity_config.maximum_pedestrians = 720U;
                    road_activity_config.maximum_origin_segments = 3'600U;
                    road_activity_config.minimum_vehicles_per_origin = 2U;
                    road_activity_config.minimum_pedestrians_per_origin = 1U;
                } else if (metropolitan_activity_hero) {
                    road_activity_config.maximum_vehicles = 720U;
                    road_activity_config.maximum_pedestrians = 420U;
                    road_activity_config.maximum_origin_segments = 1'800U;
                    road_activity_config.minimum_vehicles_per_origin = 2U;
                    road_activity_config.minimum_pedestrians_per_origin = 1U;
                } else if (playable_city_capture && playable_city_blueprint &&
                    playable_city_blueprint->config.target_population >= 150'000U &&
                    playable_city_capture_view == L"hero") {
                    road_activity_config.maximum_vehicles = 520U;
                    road_activity_config.maximum_pedestrians = 320U;
                    road_activity_config.maximum_origin_segments = 1'300U;
                    road_activity_config.minimum_vehicles_per_origin = 1U;
                    road_activity_config.minimum_pedestrians_per_origin = 1U;
                }
                road_activity_config.boundary_fade_distance = activity_guard_margin * 0.72;
                road_activity_config.compact_instances = road_activity_async_enabled ||
                    static_cast<bool>(reference_npc_models) ||
                    arguments.find(L"--perf-compact-road-actors") != std::wstring::npos;
                road_activity_config.prewarm_instance_lods = road_activity_async_enabled;
                if (camera.projection == graphics::CameraProjection::Perspective) {
                    const auto activity_eye = camera.eye_position();
                    road_activity_config.camera_lod_eye_height = std::max(0.0, activity_eye[1]);
                    road_activity_config.camera_lod_vertical_fov = camera.vertical_fov;
                    road_activity_config.camera_lod_viewport_height = static_cast<unsigned>(window.height());
                    const auto activity_budget_tier = renderer.gpu_budget_status().tier;
                    road_activity_config.detail_pixel_threshold = effective_visual_tuning.get(graphics::VisualTuningId::DetailPixelThreshold) *
                        (activity_budget_tier >= 2U ? 1.85 : 1.0);
                    road_activity_config.detail_radius = effective_visual_tuning.get(graphics::VisualTuningId::DetailRadius) *
                        (activity_budget_tier >= 2U ? 0.78 : 1.0);
                    road_activity_config.camera_lod_reference_valid = true;
                    // Quantization lets a paused pitch/pan refresh the shared
                    // actor templates without submitting every sub-metre move.
                    road_activity_config.camera_lod_x =
                        std::round(activity_eye[0] / 8.0) * 8.0;
                    road_activity_config.camera_lod_z =
                        std::round(activity_eye[2] / 8.0) * 8.0;
                }
                road_activity_config.origin_query_margin = std::max(512.0, activity_visible_width * 0.30);
                const bool draw_local_rail = !cities2_comparison_requested && graphics::metro_draw_local_roads(rail_zoom_band);
                const double road_actor_visual_delta =
                    (native_glass_benchmark || player_ui.speed == ui::SimulationSpeed::Paused) ? 0.0 :
                    frame_delta;
                renderer.advance_road_actor_interpolation(road_actor_visual_delta);
                renderer.set_junction_signal_time_seconds(static_cast<double>(utility_tick) * 0.05);
                bool road_activity_scene_changed = false;
                std::optional<graphics::RoadActivityResult> completed_road_activity;
                if (road_activity_async_enabled && !simulation_priority_mode && draw_local_rail) {
                    const auto activity_started = std::chrono::steady_clock::now();
                    road_activity_scene_changed = road_activity_worker.prepare(road_source,
                        terrain_heightfield, road_activity_bounds, road_activity_config);
                    const auto activity_prepared = std::chrono::steady_clock::now();
                    completed_road_activity = road_activity_worker.poll();
                    {
                        static const bool diag_poll = GetEnvironmentVariableW(L"METROPLEX_DIAG_ACTOR_HANDOFF", nullptr, 0) != 0;
                        if (diag_poll) {
                            const auto activity_polled = std::chrono::steady_clock::now();
                            const double prepare_ms = std::chrono::duration<double, std::milli>(activity_prepared - activity_started).count();
                            const double poll_ms = std::chrono::duration<double, std::milli>(activity_polled - activity_prepared).count();
                            if (prepare_ms > 1.5 || poll_ms > 1.5)
                                core::log_format(core::LogLevel::Info, "ActivityPrepPoll prepare={:.2f} poll={:.2f} completed={}", prepare_ms, poll_ms, completed_road_activity.has_value());
                        }
                    }
                    if (road_activity_scene_changed && !road_activity_config.persistent_local_traffic) {
                        if (hovered_actor) { hovered_entity={}; hovered_actor.reset(); entity_pick_checked_at={}; preview_upload_required=true; }
                        inspectable_road_actors={};
                        entity_pick_index.actors(inspectable_road_actors);
                        native_glass_record_actor_instances({});
                        renderer.set_road_actor_mesh({});
                        renderer.set_road_actor_instances({});
                        cached_rail_activity_mesh = {};
                        cached_road_activity_visual_tick = std::numeric_limits<std::uint64_t>::max();
                    }
                    if (completed_road_activity) {
                        const auto prev_hovered_actor_id = hovered_actor ?
                            std::optional<std::uint64_t>{hovered_entity.id} : std::nullopt;
                        hovered_actor.reset();
                        static const bool diag_actor_handoff = GetEnvironmentVariableW(L"METROPLEX_DIAG_ACTOR_HANDOFF", nullptr, 0) != 0;
                        const auto handoff_t0 = std::chrono::steady_clock::now();
                        inspectable_road_actors = std::move(completed_road_activity->instances);
                        entity_pick_index.actors(inspectable_road_actors);
                        const auto handoff_t1 = std::chrono::steady_clock::now();
                        if (prev_hovered_actor_id) {
                            hovered_actor = entity_pick_index.actor(*prev_hovered_actor_id);
                            if (!hovered_actor) {
                                hovered_entity={}; entity_pick_checked_at={}; preview_upload_required=true;
                            } else if (visible_hover_selection(hovered_entity) &&
                                player_ui.speed!=ui::SimulationSpeed::Paused && entity_hover_enabled) {
                                // Keep hovered vehicle overlay moving with traffic without clearing hover state.
                            }
                        }
                        const auto selected_actor=world_selection.current();
                        if (((selected_actor.kind == ui::SelectionKind::Vehicle && selected_actor.generation==0U) ||
                             (selected_actor.kind == ui::SelectionKind::Pedestrian && selected_actor.generation==0U)) &&
                            !entity_pick_index.actor(selected_actor.id)) {
                            world_selection.clear(); player_ui.selected_entity.reset();
                            page_upload_required=true; preview_upload_required=true;
                        }
                        reported_road_activity = completed_road_activity->activity;
                        // Keep actors separate from trains/gates: a train pose
                        // must never copy and re-upload millions of unchanged
                        // actor vertices on the render thread.
                        const auto handoff_t2 = std::chrono::steady_clock::now();
                        renderer.set_road_actor_mesh(std::move(completed_road_activity->mesh),
                            completed_road_activity->topology_hash,
                            completed_road_activity->actor_identity_signature,
                            completed_road_activity->interpolation_seconds);
                        const auto handoff_t3 = std::chrono::steady_clock::now();
                        native_glass_record_actor_instances(inspectable_road_actors);
                        renderer.set_road_actor_instances(
                            inspectable_road_actors,
                            completed_road_activity->interpolation_seconds);
                        if (diag_actor_handoff) {
                            const auto handoff_t4 = std::chrono::steady_clock::now();
                            const auto ms = [](auto a, auto b) { return std::chrono::duration<double, std::milli>(b - a).count(); };
                            core::log_format(core::LogLevel::Info, "ActorHandoff pick_index={:.2f} pre_mesh={:.2f} set_mesh={:.2f} glass_record={:.2f} set_instances={:.2f} total={:.2f}",
                                ms(handoff_t0, handoff_t1), ms(handoff_t1, handoff_t2), ms(handoff_t2, handoff_t3), 0.0, ms(handoff_t3, handoff_t4), ms(handoff_t0, handoff_t4));
                        }
                    }
                    { const double activity_site_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - activity_started).count();
                      frame_phases.road_activity_ms += activity_site_ms;
                      static const bool diag_activity_site1 = GetEnvironmentVariableW(L"METROPLEX_DIAG_ACTOR_HANDOFF", nullptr, 0) != 0;
                      if (diag_activity_site1 && activity_site_ms > 4.0) core::log_format(core::LogLevel::Info, "ActivitySiteSlow site=1 ms={:.2f}", activity_site_ms); }
                }
                const bool road_activity_bounds_changed =
                    road_activity_bounds.minimum_x != cached_road_activity_bounds.minimum_x ||
                    road_activity_bounds.minimum_y != cached_road_activity_bounds.minimum_y ||
                    road_activity_bounds.maximum_x != cached_road_activity_bounds.maximum_x ||
                    road_activity_bounds.maximum_y != cached_road_activity_bounds.maximum_y;
                const bool road_activity_lod_changed =
                    road_activity_visibility.individual != cached_road_activity_visibility.individual ||
                    road_activity_visibility.flow != cached_road_activity_visibility.flow;
                const auto rail_required_bounds = rail_render_bounds;
                const bool rail_coverage_compatible =
                    cached_rail_render_far_depth == camera.detail_far_clip_distance() &&
                    cached_rail_render_lod && *cached_rail_render_lod == rail_render_lod;
                // Begin a replacement before the visible view leaves resident
                // geometry. Keyboard pan is 1.5 * height m/s: this reserves at
                // least half a second of travel, with a larger resident guard.
                // New coverage is centered on the new view, never unioned with
                // all cells previously visited during a metropolitan traversal.
                const auto rail_guarded_view = graphics::metro_expand_bounds(rail_required_bounds,
                    std::max(128.0, camera.world_height * 0.75));
                auto rail_coverage_resident = rail_coverage_compatible ? cached_rail_render_bounds :
                    graphics::RoadRenderBounds{1.0, 1.0, -1.0, -1.0};
                // Keep a pending target stable as long as it covers the guarded
                // view; otherwise a moving camera can invalidate every result.
                if (!graphics::metro_overview_covers_footprint(rail_coverage_resident,
                        graphics::MetroGroundFootprint{{}, rail_guarded_view, true})) {
                    const auto& requested = rail_mesh_schedule.requested_input();
                    if (requested && requested->world_identity == rail_mesh_worker.world_identity() &&
                        requested->lod == rail_render_lod)
                        rail_coverage_resident = requested->bounds;
                }
                rail_render_bounds = graphics::rail_mesh_coverage_bounds(rail_guarded_view,
                    rail_coverage_resident, std::max(512.0, camera.world_height * 2.0), rail_render_snap);
                const bool rail_bounds_changed = rail_render_bounds.minimum_x != cached_rail_render_bounds.minimum_x ||
                    rail_render_bounds.minimum_y != cached_rail_render_bounds.minimum_y ||
                    rail_render_bounds.maximum_x != cached_rail_render_bounds.maximum_x ||
                    rail_render_bounds.maximum_y != cached_rail_render_bounds.maximum_y;
                const auto rail_visual_signature = graphics::rail_static_visual_signature(rail_network);
                const auto rail_terrain_hash = frame_terrain_content_hash;
                const auto rail_road_signature = rail_road_visual_cache.signature(
                    rail_network, road_source, rail_mesh_worker.world_identity(),
                    rail_visual_signature, rail_render_bounds, rail_render_lod);
                const auto& rail_committed_input = rail_mesh_schedule.committed_input();
                const bool rail_network_changed = cached_rail_render_hash != rail_visual_signature ||
                    cached_rail_render_terrain_hash != rail_terrain_hash || !rail_committed_input ||
                    rail_committed_input->road_signature != rail_road_signature ||
                    rail_committed_input->visual_invalidation != rail_visual_invalidation;
                const bool rail_static_slice_revision_changed =
                    cached_rail_static_slice_revision !=
                        rail_vertical_slice.static_visual_revision();
                const bool rail_train_visual_revision_changed =
                    cached_rail_train_visual_revision !=
                        rail_vertical_slice.train_visual_revision();
                const graphics::RailMeshInput rail_input{
                    rail_mesh_worker.world_identity(), rail_visual_signature, rail_road_signature,
                    rail_terrain_hash, rail_vertical_slice.static_visual_revision(),
                    rail_visual_invalidation, rail_render_bounds, rail_render_lod, underground_view};
                const bool rail_input_changed = rail_mesh_schedule.observe(rail_input);
                if (rail_input_changed && !perf_capture_path.empty())
                    core::log_format(core::LogLevel::Info,
                        "Rail mesh desired: frame={} latest_step={} world={} request={} running={} committed={}",
                        rendered_frames + 1U, build_script_next, rail_input.world_identity,
                        rail_mesh_schedule.requested_generation(), rail_mesh_schedule.running_generation(),
                        rail_mesh_schedule.committed_generation());
                // Gate mechanics continue at a bounded 20 Hz while the game is
                // paused: a train may be frozen, but an already-started safety
                // cycle still needs to finish lowering.  The warning begins
                // immediately, followed by a deliberate 0.75 s delay and a
                // 4.5 s lowering travel. Opening takes 3.5 s after the train
                // has completely cleared the crossing detector.
                bool level_crossing_visual_changed = std::exchange(level_crossing_topology_changed,false);
                bool level_crossing_cycle_active = false;
                bool level_crossing_state_transition = false;
                // Captures freeze simulation time; crossing motion must follow
                // the same clock, so its static actor mesh can be reused.
                if (!playable_city_capture && !native_glass_benchmark && level_crossing_gates.size() == level_crossing_emitters.size()) {
                    for (std::size_t index = 0U;
                         index < level_crossing_gates.size(); ++index) {
                        const auto& gate = level_crossing_gates[index];
                        const bool warning = level_crossing_emitters[index].active;
                        level_crossing_state_transition =
                            level_crossing_state_transition || gate.warning != warning;
                        level_crossing_cycle_active = level_crossing_cycle_active ||
                            warning || gate.closure > 0.0001;
                    }
                    if (level_crossing_cycle_active ||
                        level_crossing_state_transition) {
                        level_crossing_animation_accumulator += frame_delta;
                        if (level_crossing_state_transition ||
                            level_crossing_animation_accumulator >= 0.05) {
                            const double animation_delta = std::clamp(
                                level_crossing_animation_accumulator, 0.0, 0.10);
                            level_crossing_animation_accumulator = 0.0;
                            level_crossing_visual_time_seconds += animation_delta;
                            for (std::size_t index = 0U;
                                 index < level_crossing_gates.size(); ++index) {
                                auto& gate = level_crossing_gates[index];
                                gate.warning = level_crossing_emitters[index].active;
                                if (gate.warning) {
                                    level_crossing_warning_seconds[index] +=
                                        animation_delta;
                                    if (level_crossing_warning_seconds[index] > 0.75)
                                        gate.closure = std::min(1.0,
                                            gate.closure + animation_delta / 4.50);
                                } else {
                                    level_crossing_warning_seconds[index] = 0.0;
                                    gate.closure = std::max(0.0,
                                        gate.closure - animation_delta / 3.50);
                                }
                            }
                            level_crossing_visual_changed = true;
                        }
                    } else {
                        level_crossing_animation_accumulator = 0.0;
                    }
                }
                const bool rail_service_train_visuals_active = std::any_of(
                    rail_network.services().begin(), rail_network.services().end(),
                    [](const rail::RailService& service) {
                        return service.state == rail::RailOperatingState::Active &&
                            service.assigned_trainsets > 0U && !service.route_edges.empty();
                    });
                const bool rail_service_visual_tick_changed =
                    rail_service_train_visuals_active &&
                    cached_rail_service_visual_tick != utility_tick;
                // With no vehicles or pedestrians in the last result, no traffic flow anywhere and no always-on
                // actor sources, a new simulation tick alone cannot create any: re-check once per second instead
                // of submitting a worker job (scene snapshot included) every tick. Scene, bounds, LOD and
                // configuration changes still request immediately.
                const auto& idle_activity_metrics = road_activity_worker.metrics();
                const bool road_activity_known_idle = road_activity_async_enabled &&
                    !road_activity_config.persistent_local_traffic && !road_activity_config.authored_pedestrians &&
                    idle_activity_metrics.completed != 0U && idle_activity_metrics.last_vehicles == 0U &&
                    idle_activity_metrics.last_pedestrians == 0U &&
                    cached_road_activity_visual_tick != std::numeric_limits<std::uint64_t>::max() &&
                    utility_tick >= cached_road_activity_visual_tick && utility_tick - cached_road_activity_visual_tick < 20U &&
                    [&]() {
                        const auto& statistics = traffic_statistics_for_frame();
                        return std::all_of(statistics.begin(), statistics.end(),
                            [](const auto& statistic) { return statistic.combined_flow == 0.0; });
                    }();
                const bool road_activity_visual_tick_changed =
                    cached_road_activity_visual_tick != utility_tick && !road_activity_known_idle;
                const bool rail_activity_visual_changed =
                    road_activity_visual_tick_changed || road_activity_bounds_changed ||
                    road_activity_lod_changed || level_crossing_visual_changed;
                // Submission does not require uploading the unchanged previous mesh.
                // Publish only on completion (or a train/gate/world visual change).
                if (road_activity_async_enabled && !simulation_priority_mode && draw_local_rail &&
                    (road_activity_visual_tick_changed || road_activity_bounds_changed ||
                        road_activity_lod_changed || road_activity_scene_changed ||
                        (road_activity_worker.needs_request() && !road_activity_known_idle))) {
                    const auto activity_started = std::chrono::steady_clock::now();
                    road_activity_worker.request(traffic_statistics_for_frame(), utility_tick);
                    cached_road_activity_visual_tick = utility_tick;
                    cached_road_activity_bounds = road_activity_bounds;
                    cached_road_activity_visibility = road_activity_visibility;
                    { const double activity_site_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - activity_started).count();
                      frame_phases.road_activity_ms += activity_site_ms;
                      static const bool diag_activity_site2 = GetEnvironmentVariableW(L"METROPLEX_DIAG_ACTOR_HANDOFF", nullptr, 0) != 0;
                      if (diag_activity_site2 && activity_site_ms > 4.0) core::log_format(core::LogLevel::Info, "ActivitySiteSlow site=2 ms={:.2f}", activity_site_ms); }
                }
                const bool rail_motion_interpolation_active =
                    rail_service_train_visuals_active &&
                    player_ui.speed != ui::SimulationSpeed::Paused;
                // Changes to service state, route, material, or bounds must
                // redraw the small overlay once even when simulation is paused.
                // While running, train vertices are interpolated on every
                // rendered frame; road traffic and crossing dressing remain
                // cached at their lower authoritative update cadence.
                if (train_selection.current() &&
                    (!resolve_train_identity(*train_selection.current()) || player_ui.screen != ui::UiScreen::City ||
                        photo_mode || player_ui.overview_active || (player_ui.tool != ui::PlayerTool::Select && player_ui.tool != ui::PlayerTool::Inspect)))
                    train_selection.clear();
                const std::array<const rail::RailVehicleRuntime*, 2U> station_information_runtimes{
                    &generic_rail_vehicle_runtime, rail_vertical_slice.train_vehicle_runtime()};
                const auto station_information_revision =
                    (((rail_visual_signature ^ frame_terrain_content_hash) * 1099511628211ULL ^
                        rail_vertical_slice.static_visual_revision()) * 1099511628211ULL) ^
                    static_cast<std::uint64_t>(player_ui.speed);
                const bool station_information_changed = !simulation_priority_mode && draw_local_rail &&
                    station_information_cache.update(rail_network, station_information_runtimes,
                        utility_tick, station_information_revision, &terrain_heightfield,
                        &rail_render_bounds, rail_render_lod,
                        static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                            frame_time.time_since_epoch()).count()));
                // Apply crowd caps to the current view, not the large resident
                // rail guard band; camera pans must also recheck while paused.
                const bool pedestrian_bounds_changed = !uploaded_station_pedestrian_bounds ||
                    uploaded_station_pedestrian_bounds->minimum_x != rail_required_bounds.minimum_x ||
                    uploaded_station_pedestrian_bounds->minimum_y != rail_required_bounds.minimum_y ||
                    uploaded_station_pedestrian_bounds->maximum_x != rail_required_bounds.maximum_x ||
                    uploaded_station_pedestrian_bounds->maximum_y != rail_required_bounds.maximum_y;
                const bool pedestrian_interpolation_active = player_ui.speed != ui::SimulationSpeed::Paused &&
                    ui::screen_allows_simulation(player_ui.screen) &&
                    std::any_of(station_pedestrians.agents().begin(), station_pedestrians.agents().end(), [](const auto& agent) {
                        return agent.previous_position != agent.position ||
                            agent.previous_heading_radians != agent.heading_radians ||
                            agent.previous_gait_metres != agent.gait_metres ||
                            agent.previous_stride_scale != agent.stride_scale ||
                            agent.previous_left_foot_raise != agent.left_foot_raise ||
                            agent.previous_right_foot_raise != agent.right_foot_raise;
                    });
                const bool pedestrian_visual_changed = pedestrian_bounds_changed ||
                    !uploaded_station_pedestrian_lod || *uploaded_station_pedestrian_lod != rail_render_lod ||
                    uploaded_station_pedestrian_revision != station_pedestrians.visual_revision() ||
                    uploaded_storefront_revision != storefront_pedestrians.visual_revision() ||
                    (storefront_pedestrians.has_active_guests() && player_ui.speed != ui::SimulationSpeed::Paused) ||
                    pedestrian_interpolation_active;
                const auto desired_selected_train = selection_overlay_enabled ? train_selection.current() : std::nullopt;
                const auto desired_hovered_train = hovered_train && hovered_train!=desired_selected_train ?
                    hovered_train : std::nullopt;
                const bool rail_dynamic_train_visual_changed =
                    mtpx_capture_cars != 0U || station_information_changed || pedestrian_visual_changed ||
                    desired_selected_train != selected_train_geometry_identity ||
                    desired_hovered_train != hovered_train_geometry_identity ||
                    uploaded_train_selection_revision != train_selection.revision() ||
                    rail_train_visual_revision_changed || rail_service_visual_tick_changed ||
                    (!road_activity_async_enabled && rail_activity_visual_changed) ||
                    level_crossing_visual_changed ||
                    rail_dynamic_generation != rail_mesh_schedule.requested_generation() ||
                    rail_motion_interpolation_active ||
                    (!road_activity_async_enabled && completed_road_activity.has_value()) ||
                    road_activity_scene_changed;
                // Observe changes before polling so even an already-finished
                // old request cannot replace the currently displayed mesh.
                auto ready_rail_mesh = rail_mesh_worker.poll();
                if (rail_mesh_schedule.running_generation() != 0 && !rail_mesh_worker.busy()) {
                    if (!rail_mesh_schedule.finish(ready_rail_mesh ? &*ready_rail_mesh : nullptr)) {
                        if (ready_rail_mesh && !perf_capture_path.empty())
                            core::log_format(core::LogLevel::Info,
                                "Rail mesh discarded: frame={} world={} epoch={} request={} latest={} worker_ms={:.3f}",
                                rendered_frames + 1U, ready_rail_mesh->world_identity, ready_rail_mesh->scene_epoch,
                                ready_rail_mesh->request_generation, rail_mesh_schedule.requested_generation(),
                                ready_rail_mesh->build_ms);
                        ready_rail_mesh.reset();
                    }
                } else {
                    ready_rail_mesh.reset();
                }
                const bool rail_fixed_mode = playable_city_capture || smoke_test || render_benchmark ||
                    native_glass_benchmark || (perf_still_camera &&
                        arguments.find(L"--perf-scene-capture") != std::wstring::npos);
                const bool rail_sync_required = !rail_mesh_schedule.has_committed_world(rail_input.world_identity) ||
                    (rail_fixed_mode && rail_mesh_schedule.requested_generation() !=
                        rail_mesh_schedule.committed_generation());
                if (!simulation_priority_mode && draw_local_rail && !rail_sync_required &&
                    !ready_rail_mesh && !rail_mesh_worker.busy() && rail_mesh_schedule.needs_request()) {
                    const auto rail_prepare_started = std::chrono::steady_clock::now();
                    rail_mesh_worker.prepare(rail_network, road_source, terrain_heightfield, false,
                        rail_visual_invalidation);
                    frame_phases.rail_prepare_ms = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - rail_prepare_started).count();
                    const auto generation = rail_mesh_schedule.begin(rail_mesh_worker.scene_epoch());
                    if (generation != 0 && rail_mesh_worker.request(rail_render_bounds, rail_render_lod, true,
                            generation, underground_view)) {
                        frame_phases.rail_requested_generation = generation;
                        if (!perf_capture_path.empty()) core::log_format(core::LogLevel::Info,
                            "Rail mesh request: frame={} latest_step={} world={} epoch={} request={} prepare_ms={:.3f}",
                            rendered_frames + 1U, build_script_next, rail_input.world_identity,
                            rail_mesh_worker.scene_epoch(), generation, frame_phases.rail_prepare_ms);
                    } else if (generation != 0) {
                        (void)rail_mesh_schedule.finish(nullptr);
                    }
                }
                if (!simulation_priority_mode && draw_local_rail &&
                    (rail_sync_required || ready_rail_mesh.has_value())) {
                    if (rail_sync_required) ready_rail_mesh.reset();
                    frame_rail_mesh_rebuilt = true;
                    frame_rail_mesh_rebuild_network_changed = rail_network_changed;
                    frame_rail_mesh_rebuild_bounds_changed = rail_bounds_changed;
                    frame_rail_mesh_rebuild_slice_revision_changed = rail_static_slice_revision_changed;
                    const auto rail_mesh_build_started = std::chrono::steady_clock::now();
                    graphics::RoadRenderMesh rail_mesh;
                    std::optional<graphics::RailMeshPresentation> rail_presentation;
                    std::vector<graphics::RailObjectRenderRange> rail_object_ranges;
                    if (ready_rail_mesh) {
                        rail_render_bounds = ready_rail_mesh->bounds;
                        frame_phases.rail_worker_ms = ready_rail_mesh->build_ms;
                        frame_phases.rail_worker_presentation_ms = ready_rail_mesh->presentation_ms;
                        frame_phases.rail_published_epoch = ready_rail_mesh->scene_epoch;
                        frame_phases.rail_published_generation = ready_rail_mesh->request_generation;
                        rail_mesh = std::move(ready_rail_mesh->mesh);
                        rail_presentation = std::move(ready_rail_mesh->presentation);
                        rail_object_ranges = std::move(ready_rail_mesh->object_ranges);
                    } else {
                        frame_phases.rail_published_epoch = rail_mesh_worker.scene_epoch();
                        frame_phases.rail_published_generation = rail_mesh_schedule.requested_generation();
                        // Only the first mesh in a world or an explicit fixed
                        // test/capture mode uses synchronous generation.
                        rail_mesh = graphics::build_rail_mesh(
                            rail_network, static_cast<double>(utility_tick) * 0.05,
                            &terrain_heightfield, &rail_render_bounds, &road_source,
                            rail_render_lod, false, true, false, &rail_object_ranges, underground_view);
                    }
                    frame_rail_mesh_build_ms = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - rail_mesh_build_started).count();
                    app::RailVerticalSliceMeshMetrics slice_metrics;
                    const auto rail_mesh_append_started = std::chrono::steady_clock::now();
                    // Camera/asset/runtime-dependent station visuals still use
                    // the live main-thread inputs. The prepared packet only
                    // reuses immutable base ranges; append repairs its suffix.
                    const auto append_static = [&](auto& target) {
                        return rail_vertical_slice.append_static_visuals(target, rail_network,
                            camera.center_x, camera.center_y,
                            terrain_heightfield.sample_render_height(camera.center_x, camera.center_y),
                            &slice_metrics, &rail_render_bounds, &published_asset_catalog,
                            runtime_paths.asset_root, &rail_object_ranges);
                    };
                    const bool appended = rail_presentation ? append_static(*rail_presentation) : append_static(rail_mesh);
                    if (!appended && rail_static_slice_revision_changed) {
                        core::log(core::LogLevel::Warning,
                            "Static rail preset mesh rejected; preserving the base rail mesh");
                    }
                    frame_rail_mesh_append_ms = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - rail_mesh_append_started).count();
                    const auto& final_rail_mesh = rail_presentation ? rail_presentation->mesh() : rail_mesh;
                    frame_rail_mesh_vertices = final_rail_mesh.vertices.size();
                    frame_rail_mesh_indices = final_rail_mesh.indices.size();
                    frame_rail_mesh_upload_bytes = final_rail_mesh.vertices.size() * sizeof(graphics::RoadRenderVertex) +
                        final_rail_mesh.indices.size() * sizeof(std::uint32_t) + final_rail_mesh.structural_values.size();
                    if (!rail_presentation) {
                        const auto presentation_started = std::chrono::steady_clock::now();
                        rail_presentation.emplace(std::move(rail_mesh));
                        frame_phases.rail_main_presentation_ms = std::chrono::duration<double, std::milli>(
                            std::chrono::steady_clock::now() - presentation_started).count();
                    }
                    const auto rail_mesh_set_started = std::chrono::steady_clock::now();
                    renderer.set_rail_mesh(std::move(*rail_presentation));
                    cached_rail_object_ranges=std::move(rail_object_ranges);
                    if (hovered_entity.kind==ui::SelectionKind::Station || hovered_entity.kind==ui::SelectionKind::Depot ||
                        world_selection.current().kind==ui::SelectionKind::Station ||
                        world_selection.current().kind==ui::SelectionKind::Depot) preview_upload_required=true;
                    frame_rail_mesh_set_ms = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - rail_mesh_set_started).count();
                    if (!perf_capture_path.empty()) core::log_format(core::LogLevel::Info,
                        "Rail mesh publish: frame={} latest_step={} world={} epoch={} request={} worker_ms={:.3f} worker_presentation_ms={:.3f} build_ms={:.3f} append_ms={:.3f} presentation_ms={:.3f} set_ms={:.3f} bytes={}",
                        rendered_frames + 1U, build_script_next, rail_input.world_identity, frame_phases.rail_published_epoch,
                        frame_phases.rail_published_generation, frame_phases.rail_worker_ms,
                        frame_phases.rail_worker_presentation_ms, frame_rail_mesh_build_ms,
                        frame_rail_mesh_append_ms, frame_phases.rail_main_presentation_ms,
                        frame_rail_mesh_set_ms, frame_rail_mesh_upload_bytes);
                    rail_mesh_schedule.commit();
                    cached_rail_render_hash = rail_visual_signature;
                    cached_rail_render_lod = rail_render_lod;
                    cached_rail_render_bounds = rail_render_bounds;
                    cached_rail_render_terrain_hash = rail_terrain_hash;
                    cached_rail_render_far_depth = camera.detail_far_clip_distance();
                    cached_rail_static_slice_revision =
                        rail_vertical_slice.static_visual_revision();
                }
                // Infrastructure changes infrequently; vehicle motion has its
                // own bounded publication cadence and never rebuilds trains.
                refresh_regional_transport();
                if (!simulation_priority_mode &&
                    (regional_transport_static_revision!=regional_transport.revision() ||
                     regional_transport_static_terrain_hash!=frame_terrain_content_hash ||
                     published_area_mesh_revision != area_revision)) {
                    auto mesh = graphics::build_regional_transport_static(regional_transport,regional_transport_height);
                    for (const auto& area : placed_areas) {
                        auto paving = graphics::build_area_mesh(area, &terrain_heightfield);
                        const auto offset = static_cast<std::uint32_t>(mesh.vertices.size());
                        mesh.vertices.insert(mesh.vertices.end(), paving.vertices.begin(), paving.vertices.end());
                        for (const auto index : paving.indices) mesh.indices.push_back(offset + index);
                        mesh.structural_values.resize(mesh.vertices.size(), 0U);
                    }
                    renderer.set_regional_transport_static_mesh(std::move(mesh));
                    regional_transport_static_revision=regional_transport.revision();
                    regional_transport_static_terrain_hash=frame_terrain_content_hash;
                    published_area_mesh_revision = area_revision;
                }
                const bool regional_content_changed=
                    regional_transport_visual_revision!=regional_transport.revision() ||
                    regional_transport_vehicle_terrain_hash!=frame_terrain_content_hash ||
                    regional_transport_vehicle_road_stamp!=regional_transport_refresh_roads ||
                    regional_transport_vehicle_rail_hash!=regional_transport_rail_hash ||
                    std::hypot(camera.center_x-regional_transport_visual_center[0],camera.center_y-regional_transport_visual_center[1])>200;
                if ((regional_transport_tool==3 || regional_transport_selected!=0) &&
                    (regional_transport_vehicle_terrain_hash!=frame_terrain_content_hash ||
                     regional_transport_vehicle_road_stamp!=regional_transport_refresh_roads))
                    preview_upload_required=true;
                const bool regional_motion_due=regional_transport_visual_tick!=utility_tick &&
                    (regional_transport_visual_time==std::chrono::steady_clock::time_point{} ||
                     frame_time-regional_transport_visual_time>=std::chrono::milliseconds{33});
                const bool regional_visual_active=!regional_transport.state().facilities.empty() ||
                    !regional_transport_visuals.mesh.vertices.empty();
                if (!simulation_priority_mode && regional_visual_active &&
                    (regional_content_changed || regional_motion_due)) {
                    regional_transport_visuals=graphics::build_regional_transport_vehicles(
                        regional_transport,regional_transport_height,camera.center_x,camera.center_y);
                    regional_vehicle_pick_index.update(&regional_transport_visuals.mesh,regional_transport_visuals.vehicles);
                    renderer.set_regional_transport_vehicle_mesh(regional_transport_visuals.mesh);
                    regional_transport_visual_tick=utility_tick;
                    regional_transport_visual_revision=regional_transport.revision();
                    regional_transport_vehicle_terrain_hash=frame_terrain_content_hash;
                    regional_transport_vehicle_road_stamp=regional_transport_refresh_roads;
                    regional_transport_vehicle_rail_hash=regional_transport_rail_hash;
                    regional_transport_visual_time=frame_time;
                    regional_transport_visual_center={camera.center_x,camera.center_y};
                    if(hovered_entity.kind==ui::SelectionKind::Vehicle && hovered_entity.generation==5U)
                        entity_pick_checked_at={};
                    if(world_selection.current().kind==ui::SelectionKind::Vehicle && world_selection.current().generation==5U)preview_upload_required=true;
                }
                // Rail poses remain separate from both topology and regional traffic.
                if (!simulation_priority_mode && draw_local_rail && rail_dynamic_train_visual_changed) {
                    frame_rail_train_mesh_rebuilt = true;
                    const auto rail_train_mesh_build_started = std::chrono::steady_clock::now();
                    const auto authored_service = rail_vertical_slice.train_visible() ?
                        rail_vertical_slice.train_document().service_id : 0U;
                    const auto hidden_service = train_cab_view && train_cab_current_pose ?
                        train_cab_current_pose->service_id : 0U;
                    const auto hidden_trainset = train_cab_view && train_cab_current_pose ?
                        train_cab_current_pose->trainset_index : ~0U;
                    const bool capture_train_geometry=preview_upload_required ||
                        selected_train_geometry_identity!=desired_selected_train ||
                        hovered_train_geometry_identity!=desired_hovered_train;
                    if(capture_train_geometry) {
                        selected_train_geometry={};
                        hovered_train_geometry={};
                        selected_train_geometry_identity=desired_selected_train;
                        hovered_train_geometry_identity=desired_hovered_train;
                    }
                    const auto selected_service = capture_train_geometry && desired_selected_train ?
                        desired_selected_train->service_id : 0U;
                    const auto selected_trainset = capture_train_geometry && desired_selected_train ?
                        desired_selected_train->trainset_index : ~0U;
                    const auto hovered_service = capture_train_geometry && desired_hovered_train ?
                        desired_hovered_train->service_id : 0U;
                    const auto hovered_trainset = capture_train_geometry && desired_hovered_train ?
                        desired_hovered_train->trainset_index : ~0U;
                    std::vector<graphics::IndividualVisualRange> ambient_people,authored_ambient_people;
                    bool generic_train_arrived = false;
                    if (auto ready_trains = train_visual_worker.poll()) {
                        cached_generic_train_mesh = std::move(ready_trains->mesh);
                        cached_generic_ambient_people = std::move(ready_trains->ambient_people);
                        cached_generic_train_ready = true;
                        generic_train_arrived = true;
                    }
                    const bool use_async_generic_trains = road_activity_async_enabled &&
                        !photo_mode && mtpx_capture_cars == 0U && !capture_train_geometry;
                    graphics::RoadRenderMesh train_mesh;
                    if (use_async_generic_trains) {
                        if (!train_visual_worker.in_flight()) {
                            train_visual_worker.request(
                                rail_network, generic_rail_vehicle_runtime,
                                terrain_heightfield, rail_render_bounds, authored_service,
                                hidden_service, hidden_trainset, rail_visual_interpolation,
                                selected_service, selected_trainset,
                                hovered_service, hovered_trainset, camera,
                                /*manage_stations=*/true);
                        }
                        if (!cached_generic_train_ready) {
                            cached_generic_train_mesh = graphics::build_rail_service_train_visuals(
                                rail_network, generic_rail_vehicle_runtime,
                                &terrain_heightfield, &rail_render_bounds, authored_service,
                                hidden_service, hidden_trainset, rail_visual_interpolation,
                                selected_service, selected_trainset, &station_pedestrians,
                                nullptr, hovered_service, hovered_trainset, nullptr,
                                &cached_generic_ambient_people, &camera);
                            cached_generic_train_ready = true;
                            generic_train_arrived = true;
                        }
                    } else {
                        train_mesh = graphics::build_rail_service_train_visuals(
                            rail_network, generic_rail_vehicle_runtime,
                            &terrain_heightfield, &rail_render_bounds, authored_service,
                            hidden_service, hidden_trainset, rail_visual_interpolation,
                            selected_service, selected_trainset, &station_pedestrians,
                            capture_train_geometry ? &selected_train_geometry : nullptr,
                            hovered_service,hovered_trainset,capture_train_geometry ? &hovered_train_geometry : nullptr,
                            &ambient_people, &camera);
                    }
                    frame_phases.train_generic_ms = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now()-rail_train_mesh_build_started).count();
                    const auto train_authored_started = std::chrono::steady_clock::now();
                    app::RailVerticalSliceMeshMetrics train_metrics;
                    graphics::RoadRenderMesh asset_train_mesh;
                    if (!rail_vertical_slice.build_train_visuals(asset_train_mesh, rail_network,
                            &train_metrics, hidden_service, hidden_trainset,
                            rail_visual_interpolation, &terrain_heightfield, &rail_render_bounds,
                            selected_service, selected_trainset, &station_pedestrians,
                            capture_train_geometry ? &selected_train_geometry : nullptr,
                            hovered_service,hovered_trainset,capture_train_geometry ? &hovered_train_geometry : nullptr,
                            &authored_ambient_people)) {
                        core::log(core::LogLevel::Warning,
                            "Dynamic rail train mesh rejected; clearing the train overlay");
                        asset_train_mesh = {};
                    }
                    frame_phases.train_authored_ms = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now()-train_authored_started).count();
                    const bool authored_trains_present =
                        !asset_train_mesh.vertices.empty() || !asset_train_mesh.indices.empty() ||
                        !asset_train_mesh.structural_values.empty() || !authored_ambient_people.empty();
                    const bool train_selection_revision_changed =
                        uploaded_train_selection_revision != train_selection.revision();
                    uploaded_train_selection_revision = train_selection.revision();
                    bool rail_activity_mesh_rebuilt = false;
                    if ((!road_activity_async_enabled && rail_activity_visual_changed) ||
                        level_crossing_visual_changed ||
                        (!road_activity_async_enabled && completed_road_activity.has_value()) ||
                        road_activity_scene_changed ||
                        cached_road_activity_visual_tick ==
                            std::numeric_limits<std::uint64_t>::max()) {
                        rail_activity_mesh_rebuilt = true;
                        cached_rail_activity_mesh = {};
                        if (!level_crossing_gates.empty()) {
                            const auto crossing_gate_mesh =
                                app::build_population_city_level_crossing_gates(
                                    level_crossing_gates,
                                    level_crossing_visual_time_seconds);
                            if (!append_rail_preview_mesh(cached_rail_activity_mesh,
                                    crossing_gate_mesh)) {
                                core::log(core::LogLevel::Warning,
                                    "Level crossing gate mesh exceeded the dynamic overlay limit");
                            }
                        }
                        const auto activity_started = std::chrono::steady_clock::now();
                        graphics::RoadRenderMesh synchronous_road_activity;
                        graphics::RoadActorInstanceScene synchronous_actor_instances;
                        const bool update_road_actors = !road_activity_async_enabled &&
                            (mtpx_capture_cars == 0U || cached_road_activity_visual_tick ==
                                std::numeric_limits<std::uint64_t>::max());
                        if (update_road_actors) {
                            synchronous_road_activity = graphics::build_representative_road_activity(
                                road_source, traffic_statistics_for_frame(),
                                static_cast<double>(utility_tick) * 0.05,
                                &terrain_heightfield, &road_activity_bounds,
                                road_activity_config, &reported_road_activity, &road_activity_cache,
                                road_activity_config.compact_instances ?
                                    &synchronous_actor_instances : nullptr);
                        }
                        { const double activity_site_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - activity_started).count();
                          frame_phases.road_activity_ms += activity_site_ms;
                          static const bool diag_activity_site3 = GetEnvironmentVariableW(L"METROPLEX_DIAG_ACTOR_HANDOFF", nullptr, 0) != 0;
                          if (diag_activity_site3 && activity_site_ms > 4.0) core::log_format(core::LogLevel::Info, "ActivitySiteSlow site=3 ms={:.2f}", activity_site_ms); }
                        if (update_road_actors) {
                            renderer.set_road_actor_mesh(std::move(synchronous_road_activity));
                            if (road_activity_config.compact_instances) {
                                native_glass_record_actor_instances(synchronous_actor_instances);
                                renderer.set_road_actor_instances(std::move(synchronous_actor_instances));
                            }
                        }
                        cached_road_activity_visual_tick = utility_tick;
                        cached_road_activity_bounds = road_activity_bounds;
                        cached_road_activity_visibility = road_activity_visibility;
                    }
                    if (pedestrian_visual_changed) {
                        std::vector<graphics::IndividualVisualRange> pedestrian_ranges;
                        cached_station_pedestrian_mesh = graphics::build_station_pedestrian_mesh(
                            station_pedestrians,
                            ui::screen_allows_simulation(player_ui.screen) ? rail_visual_interpolation : 1.0,
                            &rail_required_bounds, rail_render_lod,nullptr,&pedestrian_ranges);
                        (void)graphics::append_station_pedestrian_visuals(cached_station_pedestrian_mesh,
                            storefront_pedestrians.poses(),
                            ui::screen_allows_simulation(player_ui.screen) ? rail_visual_interpolation : 1.0,
                            &rail_required_bounds, rail_render_lod,&pedestrian_ranges,2U);
                        station_pedestrian_pick_index.update(&cached_station_pedestrian_mesh,std::move(pedestrian_ranges));
                        if(hovered_station_person && hovered_station_person->source<=2U && !station_pedestrian_pick_index.find(
                                hovered_station_person->id,hovered_station_person->source)) {
                            hovered_station_person.reset();hovered_entity={};entity_pick_checked_at={};
                            preview_upload_required=true;
                        }
                        const auto selected_person=world_selection.current();
                        if(selected_person.kind==ui::SelectionKind::Pedestrian && selected_person.generation>=1U && selected_person.generation<=2U &&
                            !station_pedestrian_pick_index.find(selected_person.id,selected_person.generation)) {
                            world_selection.clear();player_ui.selected_entity.reset();
                            page_upload_required=true;preview_upload_required=true;
                        }
                    }
                    const bool train_overlay_publish_needed = !use_async_generic_trains ||
                        generic_train_arrived || !cached_generic_train_uploaded ||
                        authored_trains_present || cached_authored_trains_uploaded ||
                        pedestrian_visual_changed || station_information_changed ||
                        level_crossing_visual_changed || rail_activity_mesh_rebuilt ||
                        capture_train_geometry || train_selection_revision_changed ||
                        rail_dynamic_generation != rail_mesh_schedule.requested_generation();
                    if (train_overlay_publish_needed) {
                        if (use_async_generic_trains) {
                            train_mesh = cached_generic_train_mesh;
                            ambient_people = cached_generic_ambient_people;
                        }
                        const auto authored_vertex_offset=train_mesh.vertices.size(),authored_index_offset=train_mesh.indices.size();
                        if (!append_rail_preview_mesh(train_mesh, asset_train_mesh)) {
                            core::log(core::LogLevel::Warning,
                                "Dynamic rail train mesh exceeded the overlay vertex limit");
                            train_mesh = {};
                            ambient_people.clear();authored_ambient_people.clear();
                        }
                        for(auto person:authored_ambient_people) {
                            person.first_vertex+=authored_vertex_offset;person.first_index+=authored_index_offset;
                            ambient_people.push_back(person);
                        }
                        if (!append_rail_preview_mesh(train_mesh, cached_station_pedestrian_mesh))
                            core::log(core::LogLevel::Warning,
                                "Station pedestrians exceeded the dynamic overlay limit");
                        if (!append_rail_preview_mesh(train_mesh, station_information_cache.mesh()))
                            core::log(core::LogLevel::Warning,
                                "Station information exceeded the dynamic overlay limit");
                        const bool road_activity_only = train_mesh.vertices.empty() &&
                            train_mesh.indices.empty() && train_mesh.structural_values.empty();
                        const auto& activity_upload_mesh = cached_rail_activity_mesh;
                        if (!road_activity_only && !append_rail_preview_mesh(train_mesh,
                                activity_upload_mesh)) {
                            core::log(core::LogLevel::Warning,
                                "Cached rail activity exceeded the dynamic overlay limit");
                        }
                        frame_rail_train_mesh_build_ms = std::chrono::duration<double, std::milli>(
                            std::chrono::steady_clock::now() -
                                rail_train_mesh_build_started).count();
                        const auto& upload_train_mesh = road_activity_only ? activity_upload_mesh : train_mesh;
                        frame_rail_train_mesh_vertices = upload_train_mesh.vertices.size();
                        frame_rail_train_mesh_indices = upload_train_mesh.indices.size();
                        frame_rail_train_mesh_upload_bytes =
                            upload_train_mesh.vertices.size() * sizeof(graphics::RoadRenderVertex) +
                            upload_train_mesh.indices.size() * sizeof(std::uint32_t) +
                            upload_train_mesh.structural_values.size();
                        const auto rail_train_mesh_set_started = std::chrono::steady_clock::now();
                        if (road_activity_only) renderer.set_rail_train_mesh(activity_upload_mesh);
                        else renderer.set_rail_train_mesh(std::move(train_mesh));
                        station_ambient_pick_index.update(&renderer.rail_train_mesh_for_selection(),std::move(ambient_people));
                        if(hovered_station_person && hovered_station_person->source==3U &&
                            !station_ambient_pick_index.find(hovered_station_person->id,3U)) {
                            hovered_station_person.reset();hovered_entity={};entity_pick_checked_at={};preview_upload_required=true;
                        }
                        const auto selected_ambient=world_selection.current();
                        if(selected_ambient.kind==ui::SelectionKind::Pedestrian && selected_ambient.generation==3U &&
                            !station_ambient_pick_index.find(selected_ambient.id,3U)) {
                            if(selection_diagnostics)core::log_format(core::LogLevel::Info,
                                "Selection diagnostic ambient clear: id={} count={}",selected_ambient.id,station_ambient_pick_index.size());
                            world_selection.clear();player_ui.selected_entity.reset();page_upload_required=true;preview_upload_required=true;
                        }
                        frame_rail_train_mesh_set_ms = std::chrono::duration<double, std::milli>(
                            std::chrono::steady_clock::now() -
                                rail_train_mesh_set_started).count();
                        frame_phases.train_publish_ms = frame_rail_train_mesh_set_ms;
                        cached_generic_train_uploaded = use_async_generic_trains;
                        cached_authored_trains_uploaded = authored_trains_present;
                    } else {
                        frame_rail_train_mesh_build_ms = std::chrono::duration<double, std::milli>(
                            std::chrono::steady_clock::now() -
                                rail_train_mesh_build_started).count();
                    }
                    cached_rail_train_visual_revision =
                        rail_vertical_slice.train_visual_revision();
                    cached_rail_service_visual_tick = utility_tick;
                    uploaded_station_pedestrian_revision = station_pedestrians.visual_revision();
                    uploaded_storefront_revision = storefront_pedestrians.visual_revision();
                    uploaded_station_pedestrian_bounds = rail_required_bounds;
                    uploaded_station_pedestrian_lod = rail_render_lod;
                    rail_dynamic_generation = rail_mesh_schedule.requested_generation();
                }
                const auto advisor_started = std::chrono::steady_clock::now();
#include "engine/app/main_parts/frame_advisor_news.inc"
                frame_phases.advisor_cpu_ms = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - advisor_started).count();
                const auto hud_model_started = std::chrono::steady_clock::now();
                player_ui.tutorial_active = game_session.tutorial().active;
                const auto tutorial_now = std::chrono::steady_clock::now();
                if (observed_tutorial_step != game_session.tutorial().current) {
                    observed_tutorial_step = game_session.tutorial().current;
                    tutorial_step_started_at = tutorial_now;
                    tutorial_completion_dismissed = false;
                }
                ui::TutorialContext tutorial_context{};
                tutorial_context.road_distribution = road_distribution.enabled;
                tutorial_context.civic_unlocked =
                    game_session.is_unlocked(game::UnlockId::CivicServices);
                tutorial_context.rail_unlocked =
                    game_session.is_unlocked(game::UnlockId::Rail);
                for (const auto& milestone : game_session.milestones()) {
                    if (milestone.id == game::MilestoneId::Settlement) {
                        tutorial_context.settlement_progress =
                            static_cast<float>(milestone.progress);
                        break;
                    }
                }
                auto tutorial_snapshot = ui::build_tutorial_snapshot(game_session.tutorial(),
                    std::chrono::duration<double>(tutorial_now - tutorial_step_started_at).count(),
                    tutorial_context, game_session.rules().tutorial_course);
                if (tutorial_completion_dismissed &&
                    tutorial_snapshot.step == game::TutorialStepId::Complete)
                    tutorial_snapshot.visible = false;
#if defined(METROPLEX_RENDER_BENCHMARK)
                player_ui.tutorial_active = false;
                tutorial_snapshot.visible = false;
#else
                if (render_benchmark || !ui_icon_capture_path.empty()) {
                    player_ui.tutorial_active = false;
                    tutorial_snapshot.visible = false;
                }
#endif
                const auto hud = ui::build_hud_snapshot(visual_finance, utility_world, player_ui,
                    notification_feed.warning_count() + advisor_notifications.active_warning_count());
                const auto economy_status = visual_economy.totals();
                double web_housing_capacity = 0.0;
                double web_housing_occupancy = 0.0;
                for (const auto& housing : visual_housing.chunks()) {
                    web_housing_capacity += static_cast<double>(housing.residential_capacity);
                    web_housing_occupancy += static_cast<double>(housing.occupied_units);
                }
                const auto city_demand = ui::city_demand_values(parcel_development_inputs);
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                const double web_vacancy = web_housing_capacity <= 0.0 ? 0.0 :
                    std::clamp(1.0 - web_housing_occupancy / web_housing_capacity, 0.0, 1.0);
                const double web_accessibility = visual_transport.feedback_available() ?
                    std::clamp(visual_transport.metrics().average_job_accessibility, 0.0, 1.0) :
                    rail_network.metrics().accessibility <= 0.0 ? 1.0 :
                        std::clamp(rail_network.metrics().accessibility, 0.0, 1.0);
                const double web_demand_total = std::accumulate(economy_status.demand.begin(),
                    economy_status.demand.end(), 0.0);
                const double web_unmet_total = std::accumulate(economy_status.unmet_demand.begin(),
                    economy_status.unmet_demand.end(), 0.0);
                const double web_freight_constraint = web_demand_total <= 0.0 ? 0.0 :
                    std::clamp(web_unmet_total / web_demand_total, 0.0, 1.0);
#endif
                const auto resident_services = app::product_service_snapshot(
                    power_network.metrics(), water_network.metrics(), sewage_network.metrics(),
                    visual_civic.services(), visual_civic.chunks(),
                    game_session.is_unlocked(game::UnlockId::CivicServices),
                    power_loop.services(), utility_loop.services());
                const double rail_quality = rail_network.services().empty() ? 1.0 : std::clamp(1.0 -
                    static_cast<double>(rail_network.metrics().overloaded_services) /
                    static_cast<double>(rail_network.services().size()), 0.0, 1.0);
                const std::array<ui::HudStatus, 12> city_status{{
                    {"PWR", "POWER", resident_services.utilities[0].ratio(), ui::UiIcon::Electricity},
                    {"WTR", "WATER", resident_services.utilities[1].ratio(), ui::UiIcon::Water},
                    {"SEW", "SEWAGE", resident_services.utilities[2].ratio(), ui::UiIcon::WaterSewage},
                    {"FIR", "FIRE", resident_services.civic[0].ratio(), ui::UiIcon::Fire},
                    {"POL", "POLICE", resident_services.civic[1].ratio(), ui::UiIcon::Police},
                    {"MED", "HEALTH", resident_services.civic[2].ratio(), ui::UiIcon::Healthcare},
                    {"EDU", "EDUCATION", resident_services.civic[3].ratio(), ui::UiIcon::Education},
                    {"RD", "ROAD", std::clamp(1.5 - cached_max_road_vc, 0.0, 1.0), ui::UiIcon::Roads},
                    {"HSE", "HOUSING", std::clamp(1.0 - city_demand[0], 0.0, 1.0), ui::UiIcon::Buildings},
                    {"JOB", "EMPLOYMENT", std::clamp(1.0 - economy_status.unemployment_rate * 5.0,
                        0.0, 1.0), ui::UiIcon::Employment},
                    {"FIN", "FINANCE", std::clamp(1.0 - visual_finance.fiscal_stress_index(),
                        0.0, 1.0), ui::UiIcon::Budget},
                    {"RAIL", "RAIL", rail_quality, ui::UiIcon::Rail}
                }};
                const bool utility_line_active =
                    player_ui.category == ui::BuildCategory::Utilities &&
                    !utility_facility_mode && utility_mode != UtilityMode::Road;
                const auto utility_preview_network = utility_mode == UtilityMode::Power ?
                    ui::UtilityNetworkKind::Power : utility_mode == UtilityMode::Sewage ?
                        ui::UtilityNetworkKind::Sewage : ui::UtilityNetworkKind::Water;
                const auto utility_cursor_snap = utility_line_active ?
                    utility_snap_target_at(utility_preview_network, cursor.x, cursor.y) :
                    std::optional<UtilitySnapTarget>{};
                const auto utility_cursor_position = utility_cursor_snap ?
                    utility_cursor_snap->position : cursor;
                const double utility_preview_distance = pending_utility_start ?
                    std::hypot(utility_cursor_position.x - pending_utility_start->x,
                        utility_cursor_position.y - pending_utility_start->y) : 0.0;
                const double utility_preview_rate = utility_mode == UtilityMode::Power ?
                    4.0 : 2.5;
                [[maybe_unused]] const double utility_preview_cost = scaled_construction_cost(
                    utility_preview_distance * utility_preview_rate * (pending_utility_start ?
                        water::sewage_pipe_cost_factor(utility_preview_network,pending_utility_start->x,pending_utility_start->y,
                            utility_cursor_position.x,utility_cursor_position.y,utility_facility_placements):1.0));
                [[maybe_unused]] const bool utility_preview_valid = !pending_utility_start ||
                    utility_preview_distance > 0.25;
                frame_phases.hud_model_ms = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - hud_model_started).count();
                frame_phases.post_sim_ms = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - post_sim_started).count();
                frame_phases.rail_latest_generation = rail_mesh_schedule.requested_generation();
                frame_phases.rail_running_generation = rail_mesh_schedule.running_generation();
                frame_phases.rail_committed_generation = rail_mesh_schedule.committed_generation();
                frame_phases.rail_world_identity = rail_mesh_worker.world_identity();
                frame_phases.rail_build_ms = frame_rail_mesh_build_ms;
                frame_phases.rail_append_ms = frame_rail_mesh_append_ms;
                frame_phases.rail_set_ms = frame_rail_mesh_set_ms;
                frame_phases.rail_train_ms = frame_rail_train_mesh_build_ms + frame_rail_train_mesh_set_ms;
                frame_phases.rail_bounds_width = rail_render_bounds.maximum_x - rail_render_bounds.minimum_x;
                frame_phases.rail_bounds_depth = rail_render_bounds.maximum_y - rail_render_bounds.minimum_y;
                frame_phases.rail_coverage_miss = draw_local_rail &&
                    !graphics::metro_overview_covers_footprint(cached_rail_render_bounds,
                        graphics::MetroGroundFootprint{{}, rail_required_bounds, true});
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                // Camera-bound overlays need the render-frame camera, not the
                // 10 Hz economy snapshot. Keep this message small and skip it
                // completely while the camera and overlay visibility are idle.
                if (web_ui_enabled && web_ui.ready() && web_ui.visible()) {
                    const auto rows = camera.clip_rows(static_cast<double>(window.width()) / std::max(1U, window.height()));
                    std::array<double, 19> key{camera.center_x, camera.center_y,
                        player_ui.screen == ui::UiScreen::City && !photo_mode && !train_cab_view ? camera.world_height : -1.0};
                    std::copy(rows.begin(), rows.end(), key.begin() + 3);
                    if (!marker_camera_valid || key != last_marker_camera) {
                        std::ostringstream projection;
                        projection << "{\"type\":\"cityCamera\",\"x\":" << camera.center_x << ",\"z\":" << camera.center_y
                            << ",\"height\":" << key[2] << ",\"rows\":[";
                        for (std::size_t i = 0; i < rows.size(); ++i) { if (i) projection << ','; projection << rows[i]; }
                        projection << "]}";
                        if (web_ui.post_json(projection.str())) { last_marker_camera = key; marker_camera_valid = true; }
                    }
                }
                if (web_ui_enabled && web_ui.ready() && web_ui.visible() &&
                    (last_web_ui_snapshot == std::chrono::steady_clock::time_point::min() ||
#include "engine/app/main_parts/frame_web_ui_snapshot.inc"
#endif
                prepare_draw_started = std::chrono::steady_clock::now();
                const bool trace_prepare_draw = frame_diagnostic_trace.is_open();
                const auto prepare_cpu_started = trace_prepare_draw ? current_thread_cpu_time() : std::nullopt;
                auto prepare_checkpoint = prepare_draw_started;
                const auto measure_prepare = [&](std::size_t index) {
                    if (!trace_prepare_draw) return;
                    const auto now = std::chrono::steady_clock::now();
                    frame_phases.draw_preparation[index] =
                        std::chrono::duration<double, std::milli>(now - prepare_checkpoint).count();
                    prepare_checkpoint = now;
                };
                const auto clock = forced_time_of_day ? graphics::simulation_time_at_hour(*forced_time_of_day) :
                    graphics::simulation_time_at_hour(static_cast<float>(solar_clock.hour));
                renderer.set_shadow_streaming_smoothing(true);
                renderer.set_time_of_day(clock.hour);
                renderer.set_environment_year_phase(forced_year_phase ? *forced_year_phase :
                    (static_cast<float>(game_session.calendar().month - 1U) +
                    static_cast<float>(game_session.month_progress())) / 12.0F);
                const bool information_view_active =
                    !(!ui_icon_capture_path.empty() && is_utility_visual_capture_mode(ui_icon_capture_mode)) &&
                    (((player_ui.category == ui::BuildCategory::Data ||
                        player_ui.category == ui::BuildCategory::Utilities) &&
                        player_ui.data_panel_open) ||
                    municipal_brush.active ||
                    land_value_view || civic_view || outcome_view || housing_view ||
                    property_view || development_view || migration_view || transport_view || goods_view ||
                    (utility_facility_mode && utility_facility_gameplay_spec(*utility_facility_mode).utility_network));
                const float active_information_view_strength =
                    road_distribution.enabled && (player_ui.category==ui::BuildCategory::Utilities ||
                        player_ui.active_option==ui::UiControlId::DataPower || player_ui.active_option==ui::UiControlId::DataWater ||
                        player_ui.active_option==ui::UiControlId::DataSewage || player_ui.active_option==ui::UiControlId::DataUtilities) ? .95F :
                    player_ui.category == ui::BuildCategory::Utilities &&
                        player_ui.data_panel_open ? 0.48F : 0.68F;
                renderer.set_information_view_strength(information_view_active ?
                    active_information_view_strength : 0.0F);
                renderer.set_information_view_opacity(shipping_settings.info_overlay_opacity);
                // Record the actual submitted UI state on this frame. Capture
                // before the next loop can change the cycle's requested view.
                frame_phases.info_view=PerfInfoView::Other;
                if(player_ui.screen==ui::UiScreen::City) {
                    if(!information_view_active && !player_ui.data_panel_open && player_ui.overlay==ui::OverlayKind::None)
                        frame_phases.info_view=PerfInfoView::None;
                    else if(player_ui.category==ui::BuildCategory::Data && player_ui.data_panel_open && information_view_active) {
                        constexpr std::array controls{ui::UiControlId::InspectTool,ui::UiControlId::DataEconomy,
                            ui::UiControlId::DataLandValue,ui::UiControlId::DataPower,ui::UiControlId::DataWater,
                            ui::UiControlId::DataSewage,ui::UiControlId::DataAirPollution};
                        constexpr std::array overlays{ui::OverlayKind::None,ui::OverlayKind::Economy,
                            ui::OverlayKind::LandDevelopment,ui::OverlayKind::Power,ui::OverlayKind::Water,
                            ui::OverlayKind::Sewage,ui::OverlayKind::Environment};
                        for(std::size_t i=1;i<controls.size();++i)
                            if(player_ui.active_option==controls[i] && player_ui.overlay==overlays[i])
                                frame_phases.info_view=static_cast<PerfInfoView>(i);
                    }
                }
                frame_phases.info_view_valid=perf_info_requested && frame_phases.info_view==perf_info_target &&
                    (perf_info_target!=PerfInfoView::None ||
                        (player_ui.category==ui::BuildCategory::Roads && player_ui.active_option==ui::UiControlId::InspectTool &&
                            player_ui.tool==ui::PlayerTool::Inspect));
                const double hud_aspect = window.height() == 0U ? 1.0 :
                    static_cast<double>(window.width()) / static_cast<double>(window.height());
                if (render_benchmark && benchmark_game_started &&
                    benchmark_frame_scenario_time >= benchmark_camera_warmup_seconds &&
                    benchmark_frame_scenario_time < benchmark_camera_end_seconds) {
                    const double within = std::fmod(
                        benchmark_frame_scenario_time - benchmark_camera_warmup_seconds,
                        benchmark_band_segment_seconds);
                    if (within >= 7.5) {
                        const auto capture_band = graphics::metro_zoom_band(camera.world_height, hud_aspect);
                        benchmark_capture_band = capture_band == graphics::MetroZoomBand::Metropolitan ?
                            "METROPOLITAN" : std::string(graphics::metro_zoom_band_name(capture_band));
                        const auto screenshot_key = benchmark_capture_band + "_stopped";
                        if (!benchmark_screenshots.contains(screenshot_key)) {
                            benchmark_capture_path = benchmark_output_dir / ("render_benchmark_" + screenshot_key + ".bmp");
                            benchmark_capture_hud_draw_calls = renderer.frame_metrics().scene_draw_calls;
                            benchmark_capture_hud_triangles = renderer.frame_metrics().scene_triangles;
                        } else {
                            benchmark_capture_band.clear();
                        }
                    }
                }
                const auto ui_refresh_due = benchmark_capture_path.has_value() ||
                    !ui_icon_capture_path.empty() ||
                    ui_hover_changed ||
                    last_ui_build_time == std::chrono::steady_clock::time_point::min() ||
                    std::chrono::duration<double>(frame_time - last_ui_build_time).count() >= 1.0 / 20.0;
                if (ui_refresh_due) {
                    const auto ui_build_started = std::chrono::steady_clock::now();
                    // The retained RmlUi construction mesh, when present, is
                    // republished later in this frame.
                    renderer.set_player_ui_mesh({});
                    benchmark_ui_build_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - ui_build_started).count();
                    frame_phases.native_ui_ms += benchmark_ui_build_ms;
                    last_ui_build_time = frame_time;
                }
                if (!simulation_priority_mode && terrain_upload_required) {
                    const auto upload_started=std::chrono::steady_clock::now();
                    terrain_upload_required=!renderer.update_terrain_pages(terrain_cache.pages(),2U);
                    frame_phases.terrain_upload_ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-upload_started).count();
                }
                if (!simulation_priority_mode && water_upload_required) {
                    const auto upload_started=std::chrono::steady_clock::now();
                    renderer.update_water_pages(water_cache.pages()); water_upload_required = false;
                    frame_phases.water_upload_ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-upload_started).count();
                }
                if (initial_road_build) {
                    const bool invalidate = geometry_dirty || city_driveway_accesses_dirty || selected.has_value() ||
                        road_source.committed_change_stamp() != initial_road_build->road_stamp ||
                        terrain_heightfield.render_content_hash() != initial_road_build->terrain_hash ||
                        city_driveway_revision != initial_road_build->driveway_revision ||
                        metro_edit_generation != initial_road_build->edit_generation ||
                        road_lod_content_signature() != initial_road_build->signature ||
                        graphics::city_detail_tuning_revision() != initial_road_build->tuning ||
                        (transport_view && transport_view_mode >= 4U) ||
                        weather_state == graphics::WeatherState::Snow || snow_cover.amount() > .01;
                    if (invalidate) {
                        initial_road_build.reset(); initial_road_pages.reset(); geometry_dirty = true;
                    } else {
                        std::unique_ptr<graphics::RoadRenderPageCache> completed;
                        bool failed = false;
                        {
                            std::scoped_lock lock(initial_road_build->mutex);
                            if (initial_road_build->done) {
                                completed = std::move(initial_road_build->cache);
                                failed = !completed;
                                if (failed) core::log_format(core::LogLevel::Warning,
                                    "Initial road worker failed: {}", initial_road_build->error);
                            }
                        }
                        if (completed) {
                            completed->set_terrain(&terrain_heightfield);
                            completed->set_corridor_bindings(corridor_runtime.bindings());
                            completed->set_selected(selected);
                            (void)completed->set_traffic_visible(transport_view && transport_view_mode >= 4U,
                                weather_state == graphics::WeatherState::Snow || snow_cover.amount() > .01);
                            (void)completed->update_traffic(routing.all_segment_statistics());
                            road_cache = std::move(*completed);
                            initial_road_build.reset(); initial_road_pages.reset();
                            // Publish the editable city into shared road buffers. Treating
                            // every baked page as an edit creates thousands of standalone
                            // GPU allocations and consumes the building-detail budget.
                            const bool preserve_local_lods = initial_road_lods[0].has_value() &&
                                initial_road_lod_content_valid();
                            renderer.reset_road_lod(base_road_lod(), preserve_local_lods);
                            if (!preserve_local_lods) ready_road_lod_gpu.fill(false);
                            page_upload_required = true;
                            core::log(core::LogLevel::Info, "Hachiyo editable road cache ready; replacing baked pages");
                        } else if (failed) {
                            initial_road_build.reset(); initial_road_pages.reset(); geometry_dirty = true;
                        }
                    }
                }
                const bool retained_roads = use_retained_road_lods();
                if (retained_road_mode != retained_roads) {
                    retained_road_mode = retained_roads;
                    cancel_road_lod_prewarm();
                    (void)road_cache.set_detail_level(base_road_lod());
                    renderer.reset_road_lod(base_road_lod());
                    geometry_dirty = true;
                }
                if (retained_roads) active_road_lod = visual_road_lod_for_camera(camera.world_height);
                const double draw_road_x = std::round(camera.center_x / retained_road_pan_margin) * retained_road_pan_margin;
                const double draw_road_z = std::round(camera.center_y / retained_road_pan_margin) * retained_road_pan_margin;
                if (retained_roads) {
                    renderer.set_retained_road_lod(active_road_lod, draw_road_x, draw_road_z, retained_road_draw_radius);
                } else {
                    renderer.set_retained_road_lod(graphics::CorridorRenderLod::Far, 0.0, 0.0, 0.0);
                }
                if (geometry_dirty || city_driveway_accesses_dirty) {
                    if (city_driveway_accesses_dirty || geometry_dirty) {
                        road_cache.set_driveway_accesses(city_driveway_accesses);
                        city_driveway_accesses_dirty = false;
                        const auto road_geometry_hash = road_source_content_hash();
                        if (road_geometry_hash != terrain_cutout_source_hash) {
                            core::HitchScope hitch_scope_5("road-terrain-visual", "roads", road_source.segments().size());
                            refresh_terrain_visual(camera.world_height, 0U);
                            if (terrain_cache.metrics().pages_created != 0U ||
                                terrain_cache.metrics().pages_updated != 0U ||
                                terrain_cache.metrics().gpu_upload_bytes != 0U)
                                terrain_upload_required = true;
                            terrain_cutout_source_hash = road_geometry_hash;
                        }
                    }
                    if (hachiyo_city_fixture && !initial_road_build && rendered_frames <= 1U) {
                        core::log_format(core::LogLevel::Info,
                            "Hachiyo road package eligibility: frame={} pages={} page_size={} corridors={} terrain_match={} edited_pages={} selected={} traffic_view={} snow={} tuning={}",
                            rendered_frames, road_cache.pages().size(), road_cache.page_size(), corridor_runtime.bindings().size(),
                            terrain_heightfield.config() == app::hachiyo_landscape_terrain_config(),
                            terrain_heightfield.edited_page_coords().size(), selected.has_value(),
                            transport_view && transport_view_mode >= 4U,
                            weather_state == graphics::WeatherState::Snow || snow_cover.amount() > .01,
                            graphics::city_detail_tuning_revision());
                    }
                    if (initial_road_pages && !initial_road_build && rendered_frames == 0U && hachiyo_city_fixture &&
                        road_cache.page_size() == 32.0 &&
                        terrain_heightfield.config() == app::hachiyo_landscape_terrain_config() &&
                        terrain_heightfield.edited_page_coords().empty() && !selected &&
                        !(transport_view && transport_view_mode >= 4U) &&
                        weather_state != graphics::WeatherState::Snow && snow_cover.amount() <= .01) {
                        const auto key = app::hachiyo_road_package_key(road_source, terrain_heightfield,
                            city_driveway_accesses, corridor_runtime.bindings(), road_cache.page_size());
                        if (initial_road_package_key == key) {
                            auto scene = std::make_shared<RoadLodSceneSnapshot>();
                            scene->roads = road_source; scene->terrain = terrain_heightfield.capture_persistent_state();
                            scene->driveway_accesses = city_driveway_accesses;
                            scene->corridors.reserve(corridor_runtime.bindings().size());
                            for (const auto& binding : corridor_runtime.bindings()) {
                                if (binding.runtime) scene->corridors.push_back({binding.segment_id, *binding.runtime,
                                    binding.use_runtime_simulation});
                            }
                            auto build = std::make_shared<InitialRoadBuild>();
                            build->road_stamp = road_source.committed_change_stamp();
                            build->terrain_hash = terrain_heightfield.render_content_hash();
                            build->driveway_revision = city_driveway_revision;
                            build->edit_generation = metro_edit_generation;
                            build->tuning = graphics::city_detail_tuning_revision();
                            build->signature = road_lod_content_signature();
                            const auto lod = base_road_lod();
                            const auto page_size = road_cache.page_size();
                            road_lod_prewarm_jobs.submit_named("initial road authority", [build, scene, lod, page_size] {
                                try {
                                    const graphics::CityDetailTuningScope tuning_scope(build->tuning);
                                    terrain::TerrainHeightfield snapshot(scene->terrain.config);
                                    std::string error;
                                    if (!snapshot.restore_persistent_state(scene->terrain, &error))
                                        throw std::runtime_error("initial road terrain snapshot invalid: " + error);
                                    auto cache = std::make_unique<graphics::RoadRenderPageCache>(page_size);
                                    std::vector<transport::RoadSegmentCorridorBinding> bindings;
                                    bindings.reserve(scene->corridors.size());
                                    for (const auto& binding : scene->corridors)
                                        bindings.push_back({binding.segment_id, &binding.runtime, binding.use_runtime_simulation});
                                    cache->set_terrain(&snapshot); cache->set_corridor_bindings(bindings);
                                    cache->set_driveway_accesses(scene->driveway_accesses);
                                    (void)cache->set_detail_level(lod);
                                    cache->mark_all_dirty(scene->roads); (void)cache->rebuild_geometry(scene->roads);
                                    std::scoped_lock lock(build->mutex); build->cache = std::move(cache); build->done = true;
                                } catch (const std::exception& error) {
                                    std::scoped_lock lock(build->mutex); build->error = error.what(); build->done = true;
                                }
                            });
                            initial_road_build = std::move(build);
                            page_upload_required = true; geometry_dirty = false;
                            core::log(core::LogLevel::Info, "Hachiyo baked road pages loaded; editable roads building asynchronously");
                        }
                    }
                    if (!initial_road_build) {
                    initial_road_pages.reset(); initial_road_package_key.reset();
                    if (retained_roads) {
                        for (std::size_t i = 0; i < ready_road_lods.size(); ++i) {
                            auto& cache = ready_road_lods[i];
                            if (!cache) continue;
                            cache->set_corridor_bindings(corridor_runtime.bindings());
                            cache->set_driveway_accesses(city_driveway_accesses);
                            road_cache.copy_pending_geometry_to(*cache);
                            const auto& prepared = cache->rebuild_geometry(road_source);
                            if (prepared.rebuilt_pages != 0U || cache->page_membership_changed()) {
                                renderer.invalidate_retained_road_pages(
                                    static_cast<graphics::CorridorRenderLod>(i), cache->rebuilt_pages());
                                ready_road_lod_gpu[i] = false;
                                retained_road_upload_pages[i].clear();
                            }
                            if (!pending_traffic_invalidation.empty())
                                cache->invalidate_traffic(pending_traffic_invalidation);
                        }
                    }
                    const auto& update = [&]() -> const auto& {
                        core::HitchScope hitch_scope_6("road-geometry", "roads", road_source.segments().size());
                        return road_cache.rebuild_geometry(road_source);
                    }();
                    if (render_benchmark) {
                        benchmark_cut_slope_sections = std::max(
                            benchmark_cut_slope_sections, update.cut_slope_sections);
                        benchmark_fill_slope_sections = std::max(
                            benchmark_fill_slope_sections, update.fill_slope_sections);
                        benchmark_retaining_wall_sections = std::max(
                            benchmark_retaining_wall_sections,
                            update.retaining_wall_sections);
                        benchmark_drainage_sections = std::max(
                            benchmark_drainage_sections, update.drainage_sections);
                    }
                    core::log_format(core::LogLevel::Info, "Road render update: {} dirty segments, {} pages, {:.3f} ms, {} upload bytes",
                        update.dirty_segments, update.rebuilt_pages, update.total_update_ms, update.geometry_upload_bytes);
                    if (!pending_traffic_invalidation.empty()) {
                        road_cache.invalidate_traffic(pending_traffic_invalidation);
                        pending_traffic_invalidation.clear();
                    }
                    page_upload_required = true;
                    geometry_dirty = false;
                    }
                }
                if (retained_roads && page_upload_required) retained_road_attribute_refresh.fill(true);
                measure_prepare(0);
                const auto run_render_prewarm = [&] {
                const auto upload_desired_road_lod =
                    visual_road_lod_for_camera(camera.world_height, active_road_lod);
                std::size_t prewarm_upload_budget = startup_loading_active && initial_road_lods[0] ?
                    24U * 1024U * 1024U : 4U * 1024U * 1024U;
                if (retained_roads) {
                    if (simulation_priority_mode) return;
                    const bool update_center = !retained_road_center ||
                        std::hypot(draw_road_x - (*retained_road_center)[0],
                            draw_road_z - (*retained_road_center)[1]) > retained_road_pan_margin;
                    if (update_center) {
                        retained_road_center = std::array{draw_road_x, draw_road_z};
                        for (auto& pages : retained_road_upload_pages) pages.clear();
                        ready_road_lod_gpu.fill(false);
                        road_lod_retry_after_frame.fill(0U);
                    }
                    const auto [x, z] = *retained_road_center;
                    const bool traffic_view = transport_view && transport_view_mode >= 4U;
                    const bool snow_tracks = weather_state == graphics::WeatherState::Snow || snow_cover.amount() > .01;
                    for (auto lod : {graphics::CorridorRenderLod::Near, graphics::CorridorRenderLod::Medium}) {
                        const auto index = road_lod_index(lod);
                        auto& cache = ready_road_lods[index];
                        if (renderer.frame_serial() < road_lod_retry_after_frame[index]) continue;
                        const bool use_baked = initial_road_lods[index] && !initial_road_lod_rejected[index] &&
                            !selected && !traffic_view && !snow_tracks &&
                            initial_road_lod_in_range(draw_road_x, draw_road_z) && initial_road_lod_in_range(x, z);
                        if (!cache && !use_baked) continue;
                        auto& pages = retained_road_upload_pages[index];
                        if (use_baked != using_initial_road_lod[index]) {
                            using_initial_road_lod[index] = use_baked;
                            ready_road_lod_gpu[index] = false;
                            pages.clear();
                        }
                        auto& refresh_attributes = retained_road_attribute_refresh[index];
                        const auto previous_attributes_revision = use_baked ? 0U : cache->publication_revision();
                        if (!use_baked && refresh_attributes) {
                            cache->set_selected(selected);
                            (void)cache->set_traffic_visible(traffic_view, snow_tracks);
                            if (traffic_view || snow_tracks)
                                (void)cache->update_traffic(traffic_statistics_for_frame());
                        }
                        if (!use_baked) refresh_attributes = false;
                        if (ready_road_lod_gpu[index] &&
                            (use_baked || previous_attributes_revision == cache->publication_revision())) continue;
                        if (pages.empty()) {
                            constexpr auto radius = retained_road_draw_radius + retained_road_pan_margin;
                            pages = use_baked ?
                                graphics::select_retained_road_pages(initial_road_lods[index]->views,x,z,radius,32.0) :
                                graphics::select_retained_road_pages(cache->pages(),x,z,radius,cache->page_size());
                        }
                        if (pages.empty()) {
                            ready_road_lod_gpu[index] = true;
                            continue;
                        }
                        std::size_t bytes = 0U;
                        bool rejected = false;
                        const bool ready = renderer.stage_road_lod(lod, pages, prewarm_upload_budget,
                            &bytes, &rejected, true);
                        if (ready && !ready_road_lod_gpu[index])
                            core::log_format(core::LogLevel::Info, "Retained road LOD resident: lod={} pages={} baked={}",
                                static_cast<unsigned>(lod), pages.size(), use_baked);
                        ready_road_lod_gpu[index] = ready;
                        prewarm_upload_budget -= std::min(prewarm_upload_budget, bytes);
                        if (rejected) {
                            if (use_baked) initial_road_lod_rejected[index] = true;
                            road_lod_retry_after_frame[index] = renderer.frame_serial() + 120U;
                            core::log_format(core::LogLevel::Warning,
                                "Retained road upload exceeds available video memory: lod={} pages={}",
                                static_cast<unsigned>(lod), pages.size());
                        }
                        if (!prewarm_upload_budget) break;
                    }
                }
                if (!retained_roads) {
                auto staging_road_lod = upload_desired_road_lod;
                if (!megacity_road_lod_profile && staging_road_lod == active_road_lod) {
                    const auto anticipated = active_road_lod == graphics::CorridorRenderLod::Near ?
                        graphics::CorridorRenderLod::Medium :
                        active_road_lod == graphics::CorridorRenderLod::Medium ?
                            graphics::CorridorRenderLod::Far : graphics::CorridorRenderLod::Medium;
                    if (ready_road_lods[road_lod_index(anticipated)] != nullptr)
                        staging_road_lod = anticipated;
                }
                if (staging_road_lod != active_road_lod) {
                    const auto target_index = road_lod_index(staging_road_lod);
                    auto& target = ready_road_lods[target_index];
                    if (target != nullptr && target->pages().empty() &&
                        staging_road_lod == upload_desired_road_lod) {
                        auto retired = std::make_shared<graphics::RoadRenderPageCache>(
                            std::move(road_cache));
                        road_cache = std::move(*target);
                        target.reset();
                        renderer.reset_road_lod(upload_desired_road_lod);
                        active_road_lod = upload_desired_road_lod;
                        ready_road_lod_gpu[target_index] = false;
                        page_upload_required = false;
                        road_lod_prewarm_jobs.submit_named("road/overview prewarm", [retired = std::move(retired)] {});
                        core::log_format(core::LogLevel::Info,
                            "Empty road network LOD {} activated without GPU staging",
                            static_cast<unsigned>(active_road_lod));
                    }
                    if (target != nullptr &&
                        renderer.frame_serial() >= road_lod_retry_after_frame[target_index]) {
                        target->set_selected(selected);
                        const bool traffic_view = transport_view && transport_view_mode >= 4U;
                        const bool snow_tracks = weather_state == graphics::WeatherState::Snow ||
                            snow_cover.amount() > .01;
                        const bool road_material_changed =
                            target->set_traffic_visible(traffic_view, snow_tracks);
                        // Prime a staged LOD once. The active road pages receive
                        // subsequent flow changes through the normal assignment path.
                        if (road_material_changed && (traffic_view || snow_tracks))
                            (void)target->update_traffic(traffic_statistics_for_frame());
                        std::size_t road_prewarm_upload_bytes = 0U;
                        bool road_capacity_rejected = false;
                        ready_road_lod_gpu[target_index] = renderer.stage_road_lod(
                            staging_road_lod, target->pages(), prewarm_upload_budget,
                            &road_prewarm_upload_bytes, &road_capacity_rejected);
                        prewarm_upload_budget -= std::min(
                            prewarm_upload_budget, road_prewarm_upload_bytes);
                        if (road_capacity_rejected) {
                            ++road_lod_capacity_rejections[target_index];
                            road_lod_retry_after_frame[target_index] = renderer.frame_serial() + 120U;
                            const auto rejection_limit = megacity_road_lod_profile ? 1U : 3U;
                            core::log_format(core::LogLevel::Warning,
                                "Road LOD prewarm rejected by {} MiB buffer cap (LOD {}, attempt {}, total rejections {}); old LOD remains active",
                                renderer.prewarm_memory_limit() / (1024U * 1024U),
                                static_cast<unsigned>(staging_road_lod),
                                road_lod_capacity_rejections[target_index],
                                renderer.prewarm_capacity_rejections());
                            if (staging_road_lod == upload_desired_road_lod) {
                                // Required camera detail is not speculative prewarm.
                                // Preserve its completed chunks, evict other hidden
                                // LODs, and retry as transient GPU pressure subsides.
                                renderer.release_other_staged_road_lods(staging_road_lod);
                                for(std::size_t i=0;i<ready_road_lod_gpu.size();++i)
                                    if(i!=target_index)ready_road_lod_gpu[i]=false;
                                road_lod_retry_after_frame[target_index]=renderer.frame_serial()+120U;
                                road_lod_capacity_rejections[target_index]=0U;
                            } else if (road_lod_capacity_rejections[target_index] >= rejection_limit) {
                                road_lod_suppressed_signatures[target_index] = road_lod_signature;
                                retire_road_cpu_cache(target);
                                road_lod_capacity_rejections[target_index] = 0U;
                                core::log_format(core::LogLevel::Warning,
                                    "Road LOD {} suppressed until road content changes",
                                    static_cast<unsigned>(staging_road_lod));
                            }
                        }
                        if (staging_road_lod == upload_desired_road_lod &&
                            target != nullptr && ready_road_lod_gpu[target_index]) {
                            const auto activation_started = std::chrono::steady_clock::now();
                            if (!renderer.activate_staged_road_lod(upload_desired_road_lod)) {
                                ready_road_lod_gpu[target_index] = false;
                                road_lod_retry_after_frame[target_index] =
                                    renderer.frame_serial() + 120U;
                                core::log_format(core::LogLevel::Warning,
                                    "Completed road LOD GPU set {} could not be activated; current LOD remains active and retry is delayed by 120 frames",
                                    static_cast<unsigned>(upload_desired_road_lod));
                            } else {
                                auto retired = std::make_shared<graphics::RoadRenderPageCache>(
                                    std::move(road_cache));
                                road_cache = std::move(*target);
                                target.reset();
                                active_road_lod = upload_desired_road_lod;
                                (void)road_cache.update_traffic(traffic_statistics_for_frame());
                                ready_road_lod_gpu[target_index] = false;
                                // Destruction of the previous LOD can release hundreds of
                                // megabytes of vector storage. Retire it on the same serial
                                // worker after generation instead of charging the switch frame.
                                road_lod_prewarm_jobs.submit_named("road/overview prewarm", [retired = std::move(retired)] {});
                                page_upload_required = road_cache.metrics().dirty_traffic_pages != 0U;
                                core::log_format(core::LogLevel::Info,
                                    "Road LOD activation {} completed in {:.3f} ms",
                                    static_cast<unsigned>(active_road_lod),
                                    std::chrono::duration<double, std::milli>(
                                        std::chrono::steady_clock::now() - activation_started).count());
                            }
                        }
                    }
                }
                }
                if (!retained_roads && !smoke_test && prewarm_upload_budget != 0U) {
                    for (std::size_t index = 0U; index < ready_metro_overviews.size(); ++index) {
                        // There is one GPU staging slot, not one per cached band.
                        // Upload only the current request (or its one prediction).
                        // Walking all cached bands makes two complete candidates
                        // replace each other forever, even with a stationary camera.
                        if (!desired_metro_stage_hash ||
                            ready_metro_overview_hashes[index] != *desired_metro_stage_hash ||
                            ready_metro_overview_gpu[index] ||
                            ready_metro_overviews[index] == nullptr ||
                            metro_overview_suppressed_hashes[index] ==
                                ready_metro_overview_hashes[index] ||
                            renderer.frame_serial() < metro_overview_retry_after_frame[index]) continue;
                        bool overview_capacity_rejected = false;
                        std::size_t overview_uploaded_bytes = 0U;
                        if (renderer.stage_metro_overview(*ready_metro_overviews[index],
                            prewarm_upload_budget, &overview_capacity_rejected,
                            &overview_uploaded_bytes)) {
                            ready_metro_overview_gpu.fill(false);
                            ready_metro_overview_gpu[index] = true;
                            staged_metro_overview_owner = index;
                            staged_metro_overview_request_hash = ready_metro_overview_hashes[index];
                            staged_metro_overview_content_hash =
                                ready_metro_overviews[index]->content_hash;
                        } else if (overview_capacity_rejected) {
                            ++metro_overview_capacity_rejections[index];
                            metro_overview_retry_after_frame[index] = renderer.frame_serial() + 120U;
                            core::log_format(core::LogLevel::Warning,
                                "Metro overview prewarm rejected by {} MiB buffer cap (attempt {}, total rejections {}); old overview remains active, retry in 120 frames",
                                renderer.prewarm_memory_limit() / (1024U * 1024U),
                                metro_overview_capacity_rejections[index],
                                renderer.prewarm_capacity_rejections());
                            if (metro_overview_capacity_rejections[index] >= 3U) {
                                metro_overview_suppressed_hashes[index] =
                                    ready_metro_overview_hashes[index];
                                metro_overview_capacity_rejections[index] = 0U;
                                core::log_format(core::LogLevel::Warning,
                                    "Metro overview {} remains on the old render after repeated capacity rejection; retry waits for content change",
                                    ready_metro_overview_hashes[index]);
                            }
                        }
                        break;
                    }
                }
                };
                if (!simulation_priority_mode && page_upload_required) {
                    renderer.update_road_pages(initial_road_pages ?
                        std::span<const graphics::RoadRenderPage* const>(initial_road_pages->views) : road_cache.pages());
                    page_upload_required = false;
                }
                measure_prepare(1);
                if (!simulation_priority_mode) {
                    // Keep the complete displayed scene smooth across rapid camera zooms;
                    // construction pumps and zoom-triggered rebuilds resume as soon as zoom settles.
                    const bool defer_zoom_construction = !startup_loading_active &&
                        (construction_first_view_ready || (authored_building_revision_valid && construction_scene_ready)) &&
                        std::abs(camera_zoom_velocity) > .04;
                    if (!defer_zoom_construction) pump_construction_update();
                    measure_prepare(2);
                    if (construction_recheck && !defer_zoom_construction)
                        (void)rebuild_authored_buildings();
                } else {
                    measure_prepare(2);
                }
                measure_prepare(3);
                if (graphics::debug_landscape_overview() && !playable_city_capture) {
                    static std::uint64_t logged_overview_hash = 0U;
                    static std::uint64_t logged_fallback_hash = 0U;
                    if (metro_overview_hash != 0U && logged_overview_hash != metro_overview_hash) {
                        graphics::log_landscape_overview(terrain_heightfield, metro_overview.terrain,
                            metro_overview.core_index_count, "overview");
                        logged_overview_hash = metro_overview_hash;
                    }
                    {
                        static std::uint32_t probe_frames = 0U;
                        static bool probe_logged = false;
                        char center_text[96]{};
                        std::size_t center_size = 0U;
                        if (!probe_logged && ++probe_frames > 700U && metro_overview_hash != 0U &&
                            !getenv_s(&center_size, center_text, "METROPLEX_DEBUG_OVERVIEW_CENTER") && center_size) {
                            char* end = nullptr;
                            const double probe_x = std::strtod(center_text, &end);
                            if (end != center_text && *end == ',') {
                                const double probe_z = std::strtod(end + 1, nullptr);
                                graphics::log_terrain_representation_probe(terrain_heightfield,
                                    metro_overview.terrain, terrain_cache.pages(), probe_x, probe_z);
                                probe_logged = true;
                            }
                        }
                    }
                    if (metro_ground_fallback_hash != 0U && logged_fallback_hash != metro_ground_fallback_hash) {
                        graphics::log_landscape_overview(terrain_heightfield, metro_ground_fallback.terrain,
                            metro_ground_fallback.core_index_count, "fallback");
                        logged_fallback_hash = metro_ground_fallback_hash;
                    }
                }
                if (!simulation_priority_mode && growable_detail_focus.enabled && !playable_city_capture &&
                    renderer.building_detail_body_ready(construction_epoch)) {
                    const auto detail_started = std::chrono::steady_clock::now();
                    // Projected feature size determines optional detail demand;
                    // permanent lot surfaces remain in the base mesh at every zoom.
                    // Recompute current draw intent after active overview publication.
                    // Already resident details follow the current view even while
                    // body LOD tiles are prepared. Only publishing newly generated
                    // details waits for the matching body transaction below.
                    const auto wanted = visual_building_band<=graphics::VisualDetailBand::Mid ?
                        graphics::building_detail_tiles(camera,window.width(),window.height(),effective_visual_tuning) :
                        std::vector<graphics::BuildingDetailTile>{};
                    std::vector<std::uint64_t> keys;
                    for (const auto tile : wanted) keys.push_back(tile.key());
                    // Requested quality defines the complete zoom sweep. Adaptive
                    // draw quality may select fewer tiles but never grows residency.
                    const bool residency_changed = building_detail_residency.update(
                        camera, window.width(), window.height(), frame_visual_tuning);
                    const bool retain_initial_details = startup_loading_active && initial_details_required;
                    if (retain_initial_details && (residency_changed || initial_detail_retained[0].empty())) {
                        for (std::size_t layer = 0; layer < initial_detail_retained.size(); ++layer) {
                            auto& retained = initial_detail_retained[layer];
                            retained = building_detail_residency.keys(app::hachiyo_detail_layers[layer]);
                            for (auto key : initial_detail_keys[layer])
                                if (std::find(retained.begin(), retained.end(), key) == retained.end()) retained.push_back(key);
                        }
                    }
                    const auto select_detail_view = [&] {
                        return renderer.select_complete_building_detail_view(active_detail_layer,keys,
                            retain_initial_details ? initial_detail_retained[0] :
                                building_detail_residency.keys(graphics::GrowableMeshLayer::NearDetails),
                            retain_initial_details ? initial_detail_retained[1] :
                                building_detail_residency.keys(graphics::GrowableMeshLayer::MidDetails));
                    };
                    const bool detail_view_complete = select_detail_view();
                    const bool prewarm_initial_details = startup_loading_active && initial_details_required && !initial_details_ready;
                    if (prewarm_initial_details && initial_detail_read.valid() &&
                        initial_detail_read.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                        if (auto details = initial_detail_read.get()) {
                            baked_initial_details = std::move(*details);
                            for (auto& tile : baked_initial_details) tile.city_epoch = construction_epoch;
                            core::log_format(core::LogLevel::Info, "Hachiyo baked building details loaded: tiles={}",
                                baked_initial_details.size());
                        } else {
                            core::log(core::LogLevel::Info, "Hachiyo startup detail package missed; using standard detail preparation");
                            initial_details_required = false;
                        }
                    }
                    if (prewarm_initial_details && bake_initial_details) {
                        while (auto tile = building_detail_worker.poll()) {
                            if (!tile->error.empty()) throw std::runtime_error(tile->error);
                            const auto layer = tile->layer == graphics::GrowableMeshLayer::MidDetails ? 1U : 0U;
                            initial_detail_exported[layer].insert(tile->tile.key());
                            if (tile->render_data.dictionary && !tile->mesh.indices.empty()) {
                                tile->baked_index_count = static_cast<std::uint32_t>(tile->mesh.indices.size());
                                tile->mesh = {};
                            }
                            baked_initial_details.push_back(std::move(*tile));
                        }
                        for (std::size_t layer = 0; layer < initial_detail_tiles.size(); ++layer)
                            for (auto tile : initial_detail_tiles[layer]) {
                                if (initial_detail_exported[layer].contains(tile.key())) continue;
                                (void)building_detail_worker.request(tile, false, active_detail_density,
                                    app::hachiyo_detail_layers[layer], true);
                            }
                        if (baked_initial_details.size() == initial_detail_keys[0].size() + initial_detail_keys[1].size()) {
                            if (!app::write_hachiyo_initial_details(initial_detail_path, initial_detail_key, baked_initial_details))
                                throw std::runtime_error("Failed to export Hachiyo initial building details");
                            core::log_format(core::LogLevel::Info, "Hachiyo first zoom detail package written: tiles={}",
                                baked_initial_details.size());
                            baked_initial_details.clear();
                            initial_details_ready = true;
                        }
                    } else if (prewarm_initial_details && initial_detail_cursor < baked_initial_details.size()) {
                        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(6);
                        while (initial_detail_cursor < baked_initial_details.size()) {
                            auto& tile = baked_initial_details[initial_detail_cursor];
                            if (!renderer.stage_building_detail(tile, true)) {
                                if (renderer.building_detail_capacity_rejected(tile.tile.key())) {
                                    failed_building_detail_tiles.insert(tile.tile.key());
                                    tile = {};
                                    ++initial_detail_cursor;
                                    continue;
                                }
                                break;
                            }
                            tile = {};
                            ++initial_detail_cursor;
                            if (std::chrono::steady_clock::now() >= deadline) break;
                        }
                        if (!detail_view_complete) (void)select_detail_view();
                    }
                    const bool skip_subpixel_detail_streaming =
                        !startup_loading_active && !photo_mode &&
                        capture_accumulation_seconds <= 0.0 && !capture_sequence_dof &&
                        !photo_dof_test && !photo_focus_test && !metropolis_aerial_test &&
                        effective_visual_tuning.get(graphics::VisualTuningId::RenderPurpose) >= 4.0F &&
                        graphics::visual_detail_feature_pixels(.35, static_cast<unsigned>(window.height()),
                            camera.distance, camera.vertical_fov, camera.world_height,
                            camera.projection == graphics::CameraProjection::Perspective) <= 1.35F;
                    perf_detail_streaming_skipped = skip_subpixel_detail_streaming;
                    if (!bake_initial_details && !initial_detail_read.valid() &&
                        initial_detail_cursor == baked_initial_details.size() &&
                        (prewarm_initial_details || (!construction_update && !skip_subpixel_detail_streaming)) &&
                        !authored_building_upload_required && !building_upload_required) {
                        if (!pending_building_detail) pending_building_detail = building_detail_worker.poll();
                        if (pending_building_detail) {
                            auto& ready = *pending_building_detail;
                            frame_phases.building_detail_worker_ms = ready.build_ms;
                            const auto& retained=building_detail_residency.keys(ready.layer);
                            if (ready.city_epoch != construction_epoch || (!prewarm_initial_details &&
                                std::find(retained.begin(),retained.end(),ready.tile.key())==retained.end())) {
                                pending_building_detail.reset();
                            } else if (!ready.error.empty()) {
                                if (prewarm_initial_details) throw std::runtime_error(ready.error);
                                core::log_format(core::LogLevel::Warning,"Building detail tile failed: {}",ready.error);
                                failed_building_detail_tiles.insert(ready.tile.key());
                                pending_building_detail.reset();
                            } else if (renderer.stage_building_detail(ready, prewarm_initial_details)) {
                                pending_building_detail.reset();
                                if (!detail_view_complete) (void)select_detail_view();
                            } else if (renderer.building_detail_capacity_rejected(ready.tile.key())) {
                                failed_building_detail_tiles.insert(ready.tile.key());
                                pending_building_detail.reset();
                                if (!detail_view_complete) (void)select_detail_view();
                            }
                        }
                        if (!pending_building_detail) {
                            bool visible_missing = false;
                            for (const auto tile : wanted) {
                                if (renderer.has_building_detail(tile.key(),active_detail_layer) ||
                                    failed_building_detail_tiles.contains(tile.key())) continue;
                                visible_missing = true;
                                (void)building_detail_worker.request(tile,false,active_detail_density,
                                    active_detail_layer,true);
                            }
                            if (prewarm_initial_details && !visible_missing) {
                                for (std::size_t layer = 0; layer < initial_detail_tiles.size(); ++layer)
                                    for (auto tile : initial_detail_tiles[layer]) {
                                        if (renderer.has_building_detail(tile.key(), app::hachiyo_detail_layers[layer])) continue;
                                        (void)building_detail_worker.request(tile, false, active_detail_density,
                                            app::hachiyo_detail_layers[layer], true);
                                    }
                            }
                            // Fill the rest of the zoom cache after the initial
                            // view, without competing with its visible geometry.
                            if (!startup_loading_active && !visible_missing && !building_detail_worker.busy()) {
                                for (const auto layer : {active_detail_layer,
                                    active_detail_layer==graphics::GrowableMeshLayer::NearDetails ?
                                        graphics::GrowableMeshLayer::MidDetails : graphics::GrowableMeshLayer::NearDetails}) {
                                    bool requested=false;
                                    for (const auto tile : building_detail_residency.tiles(layer)) {
                                        if (renderer.has_building_detail(tile.key(),layer) ||
                                            failed_building_detail_tiles.contains(tile.key())) continue;
                                        requested=building_detail_worker.request(tile,false,active_detail_density,layer);
                                        if (requested) break;
                                    }
                                    if (requested) break;
                                }
                            }
                        }
                    }
                    if (prewarm_initial_details && !bake_initial_details) {
                        initial_details_ready = true;
                        for (std::size_t layer = 0; layer < initial_detail_keys.size(); ++layer)
                            initial_details_ready = initial_details_ready && std::all_of(
                                initial_detail_keys[layer].begin(), initial_detail_keys[layer].end(), [&](auto key) {
                                    return renderer.has_building_detail(key, app::hachiyo_detail_layers[layer]);
                                });
                        if (initial_details_ready)
                            core::log_format(core::LogLevel::Info, "Hachiyo first zoom detail resident: Near={} Mid={} baked={}",
                                initial_detail_keys[0].size(), initial_detail_keys[1].size(), !baked_initial_details.empty());
                    }
                    for (const auto tile : wanted)
                        if (renderer.has_building_detail(tile.key(),active_detail_layer)) ++frame_phases.building_detail_ready;
                    frame_phases.building_detail_wanted = wanted.size();
                    perf_detail_evaluated = true;
                    frame_phases.building_detail_stage_ms = std::chrono::duration<double,std::milli>(
                        std::chrono::steady_clock::now()-detail_started).count();
                }
                measure_prepare(4);
                if (!simulation_priority_mode && building_upload_required) {
                    renderer.update_building_pages(parcel_visual_pages, building_projection.assets());
                    building_upload_required = false;
                }
                if (!simulation_priority_mode && authored_building_upload_required) {
                    if(cities2_scene) {
                        // Preserve authored glass/night and the station/train traffic bytes separately.
                        renderer.set_authored_building_mesh(cities2_scene->authored_scene_mesh);
                        renderer.set_rail_mesh(cities2_scene->rail_mesh);
                        renderer.set_time_of_day(forced_time_of_day.value_or(static_cast<float>(cities2_scene->hour)));
                    } else if (asset_utility_capture && quality_index>=0 &&
                        (quality_kind==L"station" || quality_kind==L"rail-grade" || quality_kind==L"track" || quality_kind==L"train-car" || quality_kind==L"road-vehicle" || quality_kind==L"pedestrian" || quality_kind==L"pedestrian-style" || quality_kind==L"vehicle-style")) {
                        // Rail's semantic surface bytes must pass through the
                        // rail uploader; the asset uploader forces traffic=254.
                        renderer.set_authored_building_mesh({});
                        renderer.set_rail_mesh(authored_building_mesh);
                    } else renderer.set_authored_building_mesh(authored_building_mesh);
                    // Pair with the actual merged upload, not the earlier CPU
                    // rebuild: simulation-priority mode can defer this boundary.
                    if(!wind_hdr_v1_explicit) {
                        if(pending_tile_wind_hdr) {
                            commit_wind_hdr(pending_tile_wind_hdr,"tile-and-landscape-upload");
                            pending_tile_wind_hdr.reset();
                        } else if(!tiled_building_updates)commit_wind_hdr(merged_wind_hdr,"merged-upload");
                    }
                    authored_building_upload_required = false;
                }
                // Bodies, permanent lot surfaces, fallback pages and landscape
                // have all been queued. The renderer submits these copies before
                // drawing; no per-frame GPU wait or optional-detail load barrier.
                if (!simulation_priority_mode && construction_scene_ready && authored_building_revision_valid &&
                    !authored_building_upload_required && !building_upload_required)
                    renderer.publish_building_detail_body(construction_epoch);
                if(!simulation_priority_mode && pending_native_body_proof && !building_upload_required &&
                    !authored_building_upload_required && !pending_tile_wind_hdr) {
                    const bool hdr_matches=!wind_hdr_v1_enabled || (pending_native_body_wind_hdr &&
                        committed_wind_hdr_source_revision && *committed_wind_hdr_source_revision==pending_native_body_wind_hdr->source_revision);
                    renderer.publish_authored_body_scene(*pending_native_body_proof,
                        pending_native_body_complete && hdr_matches && !wind_hdr_v1_explicit);
                    pending_native_body_proof.reset();pending_native_body_wind_hdr.reset();
                }
                measure_prepare(5);
                if ((zoning_view || visible_zoning_grid.pending()) &&
                    !zoning_pointer_active) {
                    const auto previous_zoning_revision = visible_zoning_grid.revision();
                    (void)update_visible_zoning_grid();
                    if (previous_zoning_revision != visible_zoning_grid.revision())
                        preview_upload_required = true;
                }
                if (!simulation_priority_mode && props_dirty) upload_placed_props();
                // Service colours and the camera region must follow gameplay
                // even when no placement cursor changes. Bound refresh cadence
                // in wall time so x100 cannot multiply overlay rebuild work.
                if (player_ui.category==ui::BuildCategory::Data &&
                    player_ui.data_panel_open &&
                    (player_ui.active_option==ui::UiControlId::DataPower ||
                     player_ui.active_option==ui::UiControlId::DataWater ||
                     player_ui.active_option==ui::UiControlId::DataSewage ||
                     player_ui.active_option==ui::UiControlId::DataUtilities) &&
                    frame_time>=next_utility_info_refresh) {
                    preview_upload_required=true;
                    next_utility_info_refresh=frame_time+std::chrono::milliseconds(200);
                }
                if (zoning_view && zoning_overlay_worker.ready()) preview_upload_required = true;
                if (!zoning_view && zoning_overlay_worker.ready()) {
                    if (auto ready = zoning_overlay_worker.poll()) zoning_base_overlay_cache = std::move(*ready);
                }
                if (spec_shot) {
                    if (preview_upload_required) {
                        renderer.set_preview_mesh({});
                        renderer.clear_information_regions();
                        preview_upload_required = false;
                    }
                } else {
                std::optional<graphics::CorridorRenderLod> current_road_overlay_lod;
                if (retained_road_mode && selected) {
                    if (const auto page = road_cache.segment_page(*selected))
                        current_road_overlay_lod = renderer.rendered_road_page_lod(*page);
                }
                if (selected_road_overlay_lod != current_road_overlay_lod) {
                    selected_road_overlay_lod = current_road_overlay_lod;
                    preview_upload_required = true;
                }
#include "engine/app/main_parts/frame_preview_upload.inc"
                }
                measure_prepare(6);
                // Prewarm only after every normal terrain/water/road/building/preview
                // upload for this frame, so its strict capacity projection sees
                // all newly allocated DEFAULT destinations and pending copies.
                if (smoke_test && rendered_frames == 0U) {
                    std::size_t empty_upload_bytes = 0U;
                    bool empty_capacity_rejected = false;
                    smoke_empty_road_lod_verified = !renderer.stage_road_lod(
                        graphics::CorridorRenderLod::Medium, {}, 4U * 1024U * 1024U,
                        &empty_upload_bytes, &empty_capacity_rejected) &&
                        empty_upload_bytes == 0U && !empty_capacity_rejected;
                    bool rejected = false;
                    std::size_t uploaded = 1U;
                    smoke_metro_chunk_budget_verified = !renderer.stage_metro_overview(
                        smoke_metro_overview, 0U, &rejected, &uploaded) && !rejected && uploaded == 0U;
                } else if (smoke_test && !smoke_metro_cold_ready) {
                    // Replace an in-progress generation and verify no old chunks leak.
                    if (rendered_frames == 4U) {
                        const auto old_hash = smoke_metro_overview.content_hash++;
                        smoke_metro_overview.terrain.vertices[0].position[0] = -2.0F;
                        if (renderer.activate_staged_metro_overview(old_hash))
                            throw std::runtime_error("DX12 incomplete Metro staging activated");
                    }
                    bool rejected = false;
                    std::size_t uploaded = 0U;
                    ++smoke_metro_cold_attempts;
                    constexpr std::size_t chunk_budget = 1024U * 1024U;
                    smoke_metro_cold_ready = renderer.stage_metro_overview(smoke_metro_overview,
                        chunk_budget, &rejected, &uploaded);
                    if (rejected || uploaded > chunk_budget ||
                        (!smoke_metro_cold_ready &&
                            renderer.activate_staged_metro_overview(smoke_metro_overview.content_hash)))
                        throw std::runtime_error("DX12 incremental Metro staging boundary violated");
                }
                if (smoke_test && !smoke_same_road_lod_replacement_verified &&
                    !road_cache.pages().empty()) {
                    std::size_t replacement_upload_bytes = 0U;
                    bool replacement_capacity_rejected = false;
                    if (renderer.stage_road_lod(active_road_lod, road_cache.pages(),
                            4U * 1024U * 1024U, &replacement_upload_bytes,
                            &replacement_capacity_rejected)) {
                        smoke_same_road_lod_replacement_verified =
                            renderer.activate_staged_road_lod(active_road_lod);
                    }
                }
                const auto prewarm_started = std::chrono::steady_clock::now();
                const auto elapsed_before_prewarm_ms = std::chrono::duration<double, std::milli>(
                    prewarm_started - frame_time).count();
                if (smoke_test || graphics::allow_prewarm_this_frame(
                        elapsed_before_prewarm_ms, 1000.0 / 60.0, render_prewarm_deferrals)) {
                    run_render_prewarm();
                    render_prewarm_deferrals = 0U;
                    ++render_prewarm_runs;
                } else {
                    ++render_prewarm_deferrals;
                    ++render_prewarm_deferred_total;
                }
                frame_phases.render_prewarm_ms += std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - prewarm_started).count();
                measure_prepare(7);
                const auto population = utility_world.total_population();
                const auto fiscal_stress = visual_finance.fiscal_stress_index();
                if (music_player.is_automatic()) (void)audio_director.update({!game_active || player_ui.screen == ui::UiScreen::MainMenu,
                    player_ui.speed == ui::SimulationSpeed::Paused, population, fiscal_stress,
                    game_session.paused_for_critical() || fiscal_stress > 0.90}, rendered_frames);
                const auto audio_listener = camera.eye_position();
                audio_backend.update_listener(static_cast<float>(audio_listener[0]),
                    static_cast<float>(audio_listener[1]), static_cast<float>(audio_listener[2]),
                    static_cast<float>(camera.yaw), static_cast<float>(frame_delta), train_cab_view);
                train_motor_emitters.clear();
                train_announcement_observations.clear();
                const auto append_train_audio = [&](std::span<const rail::RailVehiclePose> poses,
                    std::span<const rail::RailVehicleState> states,
                    std::uint32_t motor_cars) {
                    for (std::size_t index = 0U; index < poses.size(); ++index) {
                        const auto& pose = poses[index];
                        if (!pose.valid || index >= states.size()) continue;
                        const auto& state = states[index];
                        if (state.status != rail::RailVehicleStatus::Running &&
                            state.status != rail::RailVehicleStatus::Dwelling &&
                            state.status != rail::RailVehicleStatus::SignalHeld) continue;
                        const auto service = std::find_if(rail_network.services().begin(),
                            rail_network.services().end(), [&pose](const auto& candidate) {
                                return candidate.id == pose.service_id;
                            });
                        if (service == rail_network.services().end() ||
                            service->state != rail::RailOperatingState::Active) continue;
                        const auto pose_edge = std::find_if(rail_network.edges().begin(),
                            rail_network.edges().end(), [&pose](const auto& edge) {
                                return edge.id == pose.edge_id;
                            });
                        const bool on_bridge = pose_edge != rail_network.edges().end() &&
                            (pose_edge->elevation_mode == rail::RailElevationMode::Bridge ||
                                pose_edge->crosses_water);
                        std::uint64_t key = static_cast<std::uint64_t>(pose.service_id) ^
                            ((static_cast<std::uint64_t>(pose.trainset_index) + 1U) *
                                0x9E3779B97F4A7C15ULL);
                        if (key == 0U) key = 1U;
                        const audio::AudioWorldPosition position{
                            static_cast<float>(pose.x), static_cast<float>(pose.elevation),
                            static_cast<float>(pose.z)};
                        train_motor_emitters.push_back({key, position,
                            static_cast<float>(pose.heading_radians),
                            static_cast<float>(pose.speed_metres_per_second),
                            static_cast<float>(std::max(service->motion.maximum_speed_kmh / 3.6, 1.0)),
                            motor_cars, pose.dwelling, pose.signal_held, on_bridge,
                            static_cast<float>(service->motion.train_length_metres)});
                        // Platform announcements and the approach chime come
                        // from station speakers, not the moving train body.
                        auto announcement_position = position;
                        const auto announcement_station_id = pose.dwelling ?
                            pose.station_id : pose.next_station_id;
                        const auto station = std::find_if(rail_network.stations().begin(),
                            rail_network.stations().end(), [announcement_station_id](const auto& candidate) {
                                return candidate.id == announcement_station_id;
                            });
                        if (station != rail_network.stations().end()) {
                            double speaker_elevation = station->elevation;
                            if (station->elevation_mode == rail::RailElevationMode::Surface)
                                speaker_elevation = std::max(speaker_elevation,
                                    static_cast<double>(terrain_heightfield.sample_render_height(
                                        station->x, station->z)));
                            announcement_position = {static_cast<float>(station->x),
                                static_cast<float>(speaker_elevation + 2.5),
                                static_cast<float>(station->z)};
                        }
                        train_announcement_observations.push_back({key, announcement_position,
                            pose.next_station_id, pose.distance_to_next_station_metres,
                            pose.station_id, state.dwell_remaining_seconds, pose.dwelling});
                    }
                };
                append_train_audio(generic_rail_vehicle_runtime.poses(),
                    generic_rail_vehicle_runtime.states(), 1U);
                if (rail_vertical_slice.train_visible()) {
                    const auto motor_cars = static_cast<std::uint32_t>(std::count_if(
                        rail_vertical_slice.train_document().cars.begin(),
                        rail_vertical_slice.train_document().cars.end(),
                        [](const rail::TrainCar& car) { return car.motor; }));
                    append_train_audio(rail_vertical_slice.train_poses(),
                        rail_vertical_slice.train_states(), std::max(motor_cars, 1U));
                }
                audio_backend.update_train_motors(train_motor_emitters,
                    static_cast<float>(frame_simulation_steps) *
                        static_cast<float>(fixed_simulation_tick_seconds),
                    visual_tuning.get(graphics::VisualTuningId::TrainMotorGain));
                train_announcement_scheduler.update(train_announcement_observations,
                    static_cast<double>(frame_simulation_steps) * fixed_simulation_tick_seconds,
                    player_ui.speed == ui::SimulationSpeed::One);
                audio_backend.update_train_approach_chimes(
                    train_announcement_scheduler.chimes());
                std::size_t audible_announcements = 0U;
                const auto& rail_audio_settings = audio_system.settings();
                for (const auto& cue : train_announcement_scheduler.cues()) {
                    if (rail_audio_settings.muted) break;
                    const double dx = static_cast<double>(cue.position.x) - audio_listener[0];
                    const double dy = static_cast<double>(cue.position.y) - audio_listener[1];
                    const double dz = static_cast<double>(cue.position.z) - audio_listener[2];
                    if (dx * dx + dy * dy + dz * dz > 320.0 * 320.0 ||
                        audible_announcements >= 2U) continue;
                    auto event = audio::make_audio_event(audio::AudioEventType::TrainPass,
                        utility_tick);
                    event.world_position = cue.position;
                    (void)audio_backend.play({cue.asset, event,
                        0.86F * rail_audio_settings.master * rail_audio_settings.effects});
                    ++audible_announcements;
                }
                for (auto& crossing : level_crossing_emitters) {
                    crossing.active = false;
                    for (const auto& train : train_motor_emitters) {
                        // A bridge or underground formation at the same XZ
                        // cannot occupy this surface crossing.
                        if(std::abs(train.position.y-(crossing.position.y-1.35F))>4.0F)continue;
                        if (app::level_crossing_requires_warning(
                            crossing.position.x, crossing.position.z,
                            train.position.x, train.position.z,
                            train.heading_radians, train.train_length_metres,
                            train.speed_metres_per_second, train.dwelling,
                            train.signal_held)) {
                            crossing.active = true;
                            break;
                        }
                    }
                }
                audio_backend.update_level_crossings(level_crossing_emitters);
                // Traffic bed follows how many vehicles are actually around, fading as the camera rises.
                const float traffic_audio_level = std::clamp(
                    static_cast<float>(reported_road_activity.vehicle_count) / 60.0F, 0.0F, 1.0F) *
                    std::clamp(1.0F - static_cast<float>(camera.world_height) / 900.0F, 0.0F, 1.0F);
                {
                    // Occasional passing cars and horns near the listener (real-time cadence).
                    static float car_audio_timer = 2.0F;
                    static std::uint32_t car_audio_rng = 0x9E3779B9U;
                    const auto next_unit = [&]() {
                        car_audio_rng = car_audio_rng * 1664525U + 1013904223U;
                        return static_cast<float>(car_audio_rng >> 8) / 16777216.0F;
                    };
                    car_audio_timer -= static_cast<float>(frame_delta);
                    const auto& car_audio_settings = audio_system.settings();
                    if (car_audio_timer <= 0.0F) {
                        car_audio_timer = 2.5F + next_unit() * 6.0F / std::max(0.25F, traffic_audio_level + 0.25F);
                        if (!car_audio_settings.muted && traffic_audio_level > 0.08F && camera.world_height < 260.0) {
                            const float roll = next_unit();
                            const auto asset = roll < 0.12F ? audio::AudioAssetId::CarHorn :
                                roll < 0.18F ? audio::AudioAssetId::CarHornDouble :
                                roll < 0.50F ? audio::AudioAssetId::CarPass1 :
                                roll < 0.80F ? audio::AudioAssetId::CarPass2 : audio::AudioAssetId::CarPassFast;
                            const float angle = next_unit() * 6.2831853F;
                            const float distance = 18.0F + next_unit() * 70.0F;
                            auto event = audio::make_audio_event(audio::AudioEventType::TrainPass, utility_tick);
                            event.world_position = audio::AudioWorldPosition{
                                static_cast<float>(audio_listener[0]) + std::cos(angle) * distance,
                                static_cast<float>(audio_listener[1]) - 6.0F,
                                static_cast<float>(audio_listener[2]) + std::sin(angle) * distance};
                            (void)audio_backend.play({asset, event,
                                (0.45F + 0.55F * traffic_audio_level) * car_audio_settings.master * car_audio_settings.effects});
                        }
                    }
                }
                audio_system.set_ambient_mix({std::clamp(static_cast<float>(population) / 25'000.0F, 0.0F, 1.0F),
                    std::clamp(static_cast<float>(current_parcel_development_pressure()), 0.0F, 1.0F),
                    terrain_config.fixture == terrain::TerrainFixture::Coastal ||
                        terrain::terrain_fixture_is_japan(terrain_config.fixture) ? 1.0F : 0.0F,
                    std::clamp(static_cast<float>(rail_network.services().size()) / 8.0F, 0.0F, 1.0F),
                    traffic_audio_level});
                // Presentation cooldowns advance with real frames, independent
                // of simulation pause and speed. Drain once per frame so an
                // audio-test message cannot advance the cooldown twice.
                audio_system.update();
                measure_prepare(8);
                if (perf_ui_soak && perf_lod_sequence_frame < 120U &&
                    perf_ready_scene_frame && construction_scene_ready &&
                    rendered_frames >= *perf_ready_scene_frame + 30U &&
                    arguments.find(L"--perf-lod-sequence") != std::wstring::npos) {
                    const auto path = perf_capture_path.string() + std::format(".lod-{:03}.bmp", perf_lod_sequence_frame);
                    if (renderer.request_frame_capture(path)) {
                        std::ofstream manifest(perf_capture_path.string() + ".lod.csv", std::ios::app);
                        if (!perf_lod_sequence_frame) manifest << "frame,x,z,distance,world_height,detail_band,metro_band,terrain_pages,water_pages,resident_pages,overview_hash,zoom_step,zoom_tile\n";
                        manifest << perf_lod_sequence_frame << ',' << camera.center_x << ',' << camera.center_y << ','
                            << camera.distance << ',' << camera.world_height << ',' << static_cast<unsigned>(visual_road_band) << ','
                            << static_cast<unsigned>(stable_metro_band) << ',' << renderer.active_terrain_page_count() << ','
                            << renderer.frame_metrics().visible_water_pages << ','
                            << terrain_heightfield.resident_pages().size() << ',' << (metro_overview_hash & 0xffffU) << ','
                            << zoom_visual_step << ',' << zoom_tile_size << '\n';
                        ++perf_lod_sequence_frame;
                        if (perf_lod_sequence_frame == 120U) perf_lod_settle_start = rendered_frames;
                    }
                }
                if (perf_lod_settle_start && !perf_lod_settle_captured &&
                    rendered_frames >= *perf_lod_settle_start + 120U &&
                    active_road_lod == graphics::corridor_lod_for_visual_detail(visual_road_band) &&
                    road_activity_worker.metrics().actor_completed != 0U) {
                    perf_lod_settle_captured = renderer.request_frame_capture(
                        perf_capture_path.string() + ".lod-settled.bmp");
                }
                if (capture_accumulation_seconds > 0.0 && !capture_accumulation_done) {
                    const bool accumulation_scene_ready = perf_ui_soak && construction_scene_ready &&
                        (!perf_require_ready_scene || perf_ready_scene_frame.has_value()) &&
                        (!perf_require_ready_scene || (!construction_update && !construction_recheck &&
                            !pending_native_body_proof && !building_upload_required && !authored_building_upload_required)) &&
                        rendered_frames >= (perf_require_ready_scene ?
                            perf_ready_scene_frame.value_or(0U) + perf_scene_capture_delay :
                            perf_warmup_frames + perf_scene_capture_delay);
                    if (!capture_accumulation_active && accumulation_scene_ready) {
                        renderer.begin_capture_accumulation();
                        capture_accumulation_active = true;
                        capture_accumulation_start = std::chrono::steady_clock::now();
                        capture_accumulation_index = 0U;
                        core::log_format(core::LogLevel::Info,
                            "Capture accumulation started: seconds={} frame={}",
                            capture_accumulation_seconds, rendered_frames);
                    }
                    if (capture_accumulation_active) {
                        // Collect the previous sample's outcome before asking for another.
                        if (const auto previous = renderer.take_frame_capture_result(); previous && !previous->success)
                            ++capture_accumulation_failed_samples;
                        const auto elapsed = std::chrono::duration<double>(
                            std::chrono::steady_clock::now() - capture_accumulation_start).count();
                        if (elapsed >= capture_accumulation_seconds && renderer.capture_accumulation_samples() > 0U) {
                            const auto output_path = std::filesystem::path(perf_capture_path.string() + ".scene.png");
                            const auto finished = renderer.finish_capture_accumulation(output_path);
                            const auto total_ms = std::chrono::duration<double, std::milli>(
                                std::chrono::steady_clock::now() - capture_accumulation_start).count();
                            std::ofstream manifest(perf_capture_path.string() + ".accumulation.json", std::ios::trunc);
                            manifest << "{\n  \"requested_seconds\": " << capture_accumulation_seconds
                                << ",\n  \"samples\": " << finished.samples
                                << ",\n  \"failed_samples\": " << capture_accumulation_failed_samples
                                << ",\n  \"restarts\": " << finished.restarts
                                << ",\n  \"accumulation_seconds\": " << elapsed
                                << ",\n  \"total_ms\": " << total_ms
                                << ",\n  \"width\": " << finished.width
                                << ",\n  \"height\": " << finished.height
                                << ",\n  \"buffer_bytes\": " << finished.buffer_bytes
                                << ",\n  \"success\": " << (finished.success ? "true" : "false")
                                << ",\n  \"error\": \"" << finished.error << "\"\n}\n";
                            core::log_format(core::LogLevel::Info,
                                "Capture accumulation finished: samples={} restarts={} seconds={:.2f} success={}",
                                finished.samples, finished.restarts, elapsed, finished.success);
                            renderer.end_capture_accumulation();
                            capture_accumulation_active = false;
                            capture_accumulation_done = true;
                        } else {
                            // Halton(2,3) sub-pixel offsets in (-0.5, 0.5); sample 0 is the pixel centre shifted by the sequence.
                            const auto halton = [](std::uint64_t index, std::uint64_t base) {
                                double fraction = 1.0, value = 0.0;
                                while (index > 0U) {
                                    fraction /= static_cast<double>(base);
                                    value += fraction * static_cast<double>(index % base);
                                    index /= base;
                                }
                                return value;
                            };
                            const auto sample = capture_accumulation_index + 1U;
                            // Shadow/AO taps rotate by a golden-ratio fraction of a turn per sample. The lens
                            // point comes from the R2 additive recurrence mapped to the disk with the concentric
                            // (Shirley) map: well spread for any sample count, and without the spiral/radial
                            // streaks that mapping Halton(5,7) through (sqrt radius, angle) left in strong blur.
                            const double rotation = std::fmod(static_cast<double>(sample) * 0.6180339887498949, 1.0) *
                                6.283185307179586;
                            const double lens_u = std::fmod(0.5 + static_cast<double>(sample) * 0.7548776662466927, 1.0);
                            const double lens_v = std::fmod(0.5 + static_cast<double>(sample) * 0.5698402909980532, 1.0);
                            const double square_x = 2.0 * lens_u - 1.0, square_y = 2.0 * lens_v - 1.0;
                            double lens_x = 0.0, lens_y = 0.0;
                            if (square_x != 0.0 || square_y != 0.0) {
                                constexpr double quarter_turn = 0.7853981633974483;
                                const bool along_x = std::abs(square_x) > std::abs(square_y);
                                const double disk_radius = along_x ? square_x : square_y;
                                const double disk_angle = along_x ? quarter_turn * (square_y / square_x) :
                                    2.0 * quarter_turn - quarter_turn * (square_x / square_y);
                                lens_x = disk_radius * std::cos(disk_angle) * capture_dof_aperture;
                                lens_y = disk_radius * std::sin(disk_angle) * capture_dof_aperture;
                            }
                            renderer.set_capture_sample(
                                static_cast<float>(halton(sample, 2U) - 0.5),
                                static_cast<float>(halton(sample, 3U) - 0.5),
                                static_cast<float>(rotation),
                                static_cast<float>(lens_x),
                                static_cast<float>(lens_y),
                                static_cast<float>(capture_dof_focus_distance));
                            if (renderer.request_accumulation_sample()) ++capture_accumulation_index;
                        }
                    }
                }
                if (mv_path && mv_capture_request) {
                    if (!renderer.request_frame_capture(mv_temporary_file, mv_path->hide_ui))
                        throw std::runtime_error("MV: could not request capture");
                    mv_capture_request = false;
                    mv_capture_pending = true;
                }
                if (capture_accumulation_seconds <= 0.0 && perf_ui_soak && !perf_scene_capture_requested &&
                    construction_scene_ready &&
                    (!perf_require_ready_scene || perf_ready_scene_frame.has_value()) &&
                    (!perf_require_ready_scene || (!construction_update && !construction_recheck &&
                        !pending_native_body_proof && !building_upload_required && !authored_building_upload_required)) &&
                    rendered_frames >= (perf_require_ready_scene ?
                        perf_ready_scene_frame.value_or(0U) + perf_scene_capture_delay :
                        perf_warmup_frames + perf_scene_capture_delay) &&
                    arguments.find(L"--perf-scene-capture") != std::wstring::npos) {
                    perf_scene_capture_requested = renderer.request_frame_capture(
                        perf_capture_path.string() +
                        (arguments.find(L"--perf-scene-png") != std::wstring::npos ? ".scene.png" : ".scene.bmp"));
                    if (perf_scene_capture_requested && perf_require_ready_building_details) {
                        perf_capture_detail = {frame_phases.building_detail_ready, frame_phases.building_detail_wanted,
                            !building_detail_worker.busy() && !pending_building_detail};
                        core::log_format(core::LogLevel::Info, "Performance capture building details: ready={} wanted={} worker_idle={}",
                            perf_capture_detail.ready, perf_capture_detail.wanted, perf_capture_detail.worker_idle);
                    }
                }
                // Diagnostic: METROPLEX_PERF_MOTION_CAPTURE=<frames> saves up to 16
                // un-accumulated frames during a perf run, to see LOD/streaming pops.
                if (perf_ui_soak && construction_scene_ready) {
                    static const unsigned motion_capture_every = [] {
                        char value[16]{}; std::size_t size = 0;
                        if (getenv_s(&size, value, "METROPLEX_PERF_MOTION_CAPTURE") || !size) return 0U;
                        return static_cast<unsigned>(std::strtoul(value, nullptr, 10));
                    }();
                    static unsigned motion_capture_index = 0U;
                    static std::uint64_t motion_capture_next = 0U;
                    if (motion_capture_every && motion_capture_index < 16U) {
                        if (!motion_capture_next) motion_capture_next = rendered_frames + motion_capture_every;
                        if (rendered_frames >= motion_capture_next && renderer.request_frame_capture(
                                perf_capture_path.string() + std::format(".motion-{:02}-{:.0f}_{:.0f}.png", motion_capture_index,
                                    camera.center_x, camera.center_y))) {
                            ++motion_capture_index;
                            motion_capture_next = rendered_frames + motion_capture_every;
                        }
                    }
                }
                if (terrain_transition_probe_state &&
                    terrain_transition_capture_index <
                        terrain_transition_probe_state->capture_count()) {
                    const auto probe_frame=
                        rendered_frames-terrain_transition_probe_start_frame;
                    if (terrain_transition_probe_state->capture_due(probe_frame,
                            terrain_transition_capture_index)) {
                        const auto capture_path=perf_capture_path.string()+std::format(
                            ".transition-{:03}.bmp",terrain_transition_capture_index);
                        if (renderer.request_frame_capture(capture_path)) {
                            const auto pose=terrain_transition_probe_state->pose(probe_frame);
                            const auto residency=terrain_heightfield.residency_metrics();
                            std::size_t pending_pages=0U;
                            {
                                std::scoped_lock lock(terrain_generation_mutex);
                                pending_pages=terrain_pages_in_flight.size();
                            }
                            terrain_transition_csv << terrain_transition_capture_index << ','
                                << probe_frame << ',' << rendered_frames << ',' << pose.phase << ','
                                << camera.center_x << ',' << camera.center_y << ',' << camera.world_height
                                << ',' << metro_overview_hash << ',' << residency.resident_pages
                                << ',' << pending_pages << '\n';
                            terrain_transition_csv.flush();
                            ++terrain_transition_capture_index;
                        }
                    }
                }
                if (vegetation_stop_start_frame) {
                    const auto probe_frame = rendered_frames - *vegetation_stop_start_frame;
                    const auto& visible = renderer.vegetation_visibility_metrics();
                    const auto& worker = terrain_vegetation_worker.metrics();
                    vegetation_stop_csv << probe_frame << ',' << rendered_frames << ','
                        << (probe_frame < 180U ? "travel" : "stopped") << ','
                        << camera.center_x << ',' << camera.center_y << ','
                        << camera.target_height << ',' << frame_phases.camera_constraint_ms << ','
                        << visible.visible_instances << ',' << visible.resident_instances << ','
                        << visible.pending_tiles << ',' << visible.scene_installs << ','
                        << worker.running << ',' << worker.queued << ','
                        << worker.completed << '\n';
                    if (vegetation_stop_capture) {
                        constexpr std::array<std::uint64_t,6U> capture_frames{
                            180U, 181U, 190U, 210U, 240U, 300U};
                        if (vegetation_stop_capture_index < capture_frames.size() &&
                            probe_frame >= capture_frames[vegetation_stop_capture_index] &&
                            renderer.request_frame_capture(perf_capture_path.string() +
                                std::format(".vegetation-stop-{:03}.bmp",
                                    vegetation_stop_capture_index)))
                            ++vegetation_stop_capture_index;
                    }
                }
                // Diagnostic sequence only, never enabled by ordinary play.
                // Readback blocks rendering in this soak path: use a separate
                // capture-free run for performance comparisons.
                const bool g0_scene_sequence = perf_ui_soak &&
                    arguments.find(L"--g0-scene-sequence") != std::wstring::npos;
                if (g0_scene_sequence && metro_overview_hash != g0_sequence_overview_hash) {
                    g0_sequence_overview_hash = metro_overview_hash;
                    g0_sequence_overview_ready_frame = metro_overview_hash != 0U ?
                        rendered_frames : 0U;
                }
                // Start only after the real overview has remained installed
                // for thirty rendered frames. Capturing the loading island is
                // useful for separate startup QA, but invalidates this zoom
                // transition diagnostic.
                if (g0_scene_sequence && metro_overview_hash != 0U &&
                    rendered_frames >= g0_sequence_overview_ready_frame + 30U &&
                    rendered_frames >= perf_warmup_frames + 90U &&
                    rendered_frames >= g0_sequence_next_frame && g0_sequence_index < 72U) {
                    if (renderer.request_frame_capture(perf_capture_path.string() +
                            std::format(".sequence-{:03}.bmp", g0_sequence_index))) {
                        ++g0_sequence_index;
                        g0_sequence_next_frame = rendered_frames + 8U;
                    }
                }
                if (benchmark_capture_path && !renderer.request_frame_capture(*benchmark_capture_path)) {
                    correctness_failed = true;
                    benchmark_capture_path.reset();
                    benchmark_capture_band.clear();
                }
                if (building_visual_capture &&
                    building_capture_index < building_capture_jobs.size() &&
                    rendered_frames >= building_capture_next_frame &&
                    !building_capture_requested) {
                    const auto& job = building_capture_jobs[building_capture_index];
                    forced_time_of_day = job.hour;
                    renderer.set_time_of_day(*forced_time_of_day);
                    const auto capture_path = building_visual_capture_dir / job.name;
                    if (!renderer.request_frame_capture(capture_path)) {
                        throw std::runtime_error("could not request building visual capture");
                    }
                    building_capture_requested = true;
                }
                if (fallback_building_capture && rendered_frames >= 10U &&
                    !fallback_building_capture_requested) {
                    if (!renderer.request_frame_capture(fallback_building_capture_path)) {
                        throw std::runtime_error(
                            "could not request fallback building gallery capture");
                    }
                    fallback_building_capture_requested = true;
                }
                bool rail_grade_capture_ready = true;
                if (asset_utility_capture && quality_kind == L"rail-grade" &&
                    rendered_frames >= 10U && !asset_utility_capture_requested) {
                    const auto now = std::chrono::steady_clock::now();
                    if (!rail_grade_capture_wait_started) rail_grade_capture_wait_started = now;
                    bool generation_idle = false;
                    {
                        std::scoped_lock lock(terrain_generation_mutex);
                        generation_idle = terrain_pages_in_flight.empty() && completed_terrain_pages.empty();
                    }
                    // A fixed ten-frame photo can catch the coarse fallback
                    // above a real cut before its detailed pages reach the GPU.
                    // Wait for actual convergence, including the bounded upload,
                    // without changing the normal game's streaming budget.
                    const bool terrain_ready = generation_idle && !terrain_cache.pages().empty() &&
                        !terrain_cache.has_pending_layout() && terrain_render_in_flight.empty() &&
                        !terrain_upload_required && renderer.staged_terrain_page_count() == 0U &&
                        renderer.active_terrain_page_count() == terrain_cache.pages().size();
                    rail_grade_capture_ready_frames = terrain_ready ? rail_grade_capture_ready_frames + 1U : 0U;
                    rail_grade_capture_ready = rail_grade_capture_ready_frames >= 3U;
                    if (!rail_grade_capture_ready && std::chrono::duration<double>(
                            now - *rail_grade_capture_wait_started).count() > 45.0)
                        throw std::runtime_error("rail grade capture timed out waiting for physical terrain and GPU pages");
                    if (rail_grade_capture_ready)
                        core::log_format(core::LogLevel::Info,
                            "Rail grade terrain ready: frame {}, CPU pages {}, GPU detail draws {}, cut at portal {:.3f} m",
                            rendered_frames, terrain_cache.pages().size(), renderer.frame_metrics().detailed_terrain_draws,
                            terrain_heightfield.sample_render_height(rail_grade_capture_portal_x.value_or(0.0)-4.0,0.0));
                }
                // Four complete eight-sample TAA cycles let a fixed reference
                // view converge using the same renderer as normal gameplay.
                // Preserve the older timing of unrelated utility captures.
                const std::uint64_t asset_capture_warmup_frames = cities2_comparison_requested ||
                    quality_kind==L"regional-transport" ? 32U : quality_building_reference ? quality_reference_warmup : 10U;
                const bool reference_capture_due = quality_reference_motion ?
                    (rendered_frames==32 || rendered_frames==40 || rendered_frames==48 || rendered_frames==56 ||
                     rendered_frames==64 || rendered_frames==72 || rendered_frames>=96) :
                    quality_reference_sweep ? (rendered_frames>=32 && rendered_frames%32==0) : true;
                if (asset_utility_capture && rendered_frames >= (spec_shot ? spec_shot_next_frame : asset_capture_warmup_frames) && rail_grade_capture_ready &&
                    reference_capture_due && (!spec_shot || !authored_building_upload_required) && !asset_utility_capture_requested) {
                    if (quality_reference_motion || quality_reference_sweep)
                        asset_utility_capture_path=asset_utility_capture_dir / ("reference_frame_"+std::to_string(rendered_frames)+".png");
                    if (!renderer.request_frame_capture(asset_utility_capture_path)) {
                        throw std::runtime_error(
                            "could not request asset utility gallery capture");
                    }
                    asset_utility_capture_requested = true;
                }
                if (japan_night_capture && rendered_frames >= 10U &&
                    !japan_capture_requested) {
                    if (!renderer.request_frame_capture(japan_capture_path)) {
                        throw std::runtime_error("could not request Japan night capture");
                    }
                    japan_capture_requested = true;
                }
                if (!pv_capture_path.empty() && rendered_frames >= pv_capture_frame &&
                    !pv_capture_requested) {
                    if (!renderer.request_frame_capture(pv_capture_path))
                        throw std::runtime_error("could not request PV map capture");
                    pv_capture_requested = true;
                }
                if (!ui_icon_capture_path.empty() && rendered_frames >= 8U &&
                    !ui_icon_capture_requested) {
                    if (!renderer.request_frame_capture(ui_icon_capture_path)) {
                        throw std::runtime_error("could not request UI icon showcase capture");
                    }
                    ui_icon_capture_requested = true;
                }
                if (playable_city_capture) {
                    bool generation_idle = false;
                    {
                        std::scoped_lock lock(terrain_generation_mutex);
                        generation_idle = terrain_pages_in_flight.empty() && completed_terrain_pages.empty();
                    }
                    const bool terrain_ready = generation_idle && !near_grass_worker.busy() &&
                        !terrain_cache.pages().empty() && !terrain_cache.has_pending_layout() &&
                        terrain_render_in_flight.empty() && !terrain_upload_required &&
                        renderer.staged_terrain_page_count() == 0U &&
                        renderer.active_terrain_page_count() == terrain_cache.pages().size();
                    city_capture_terrain_ready_frames = terrain_ready ? city_capture_terrain_ready_frames + 1U : 0U;
                }
                if (playable_city_capture && city_capture_terrain_ready_frames >= 3U && rendered_frames >= playable_city_capture_frame &&
                    !playable_city_capture_requested && (mtpx_capture_cars == 0U || mtpx_running_capture_pose)) {
                    if (mtpx_running_capture_pose)
                        core::log_format(core::LogLevel::Info,
                            "MTPX 1326 capture: cars={} speed_kmh={} tick={} edge={} x={} z={}",
                            mtpx_capture_cars, mtpx_running_capture_pose->speed_metres_per_second * 3.6,
                            mtpx_capture_rail_tick, mtpx_running_capture_pose->edge_id,
                            mtpx_running_capture_pose->x, mtpx_running_capture_pose->z);
                    const auto capture_eye = camera.eye_position();
                    core::log_format(core::LogLevel::Info,
                        "Capture camera: x={} y={} z={} yaw={} pitch={} fov={}",
                        capture_eye[0], capture_eye[1], capture_eye[2],
                        camera.yaw, camera.pitch, camera.vertical_fov);
                    core::log_format(core::LogLevel::Info,"Capture lighting: hour={} dof={}",
                        forced_time_of_day.value_or(static_cast<float>(solar_clock.hour)),capture_sequence_dof);
                    for (const auto& gate : level_crossing_gates)
                        core::log_format(core::LogLevel::Info,
                            "Capture crossing: x={} z={} warning={} closure={}",
                            gate.crossing.x, gate.crossing.z, gate.warning, gate.closure);
                    for (const auto& train : train_motor_emitters)
                        core::log_format(core::LogLevel::Info,
                            "Capture train: x={} z={} heading={} length={} speed={} dwell={} held={}",
                            train.position.x, train.position.z, train.heading_radians,
                            train.train_length_metres, train.speed_metres_per_second,
                            train.dwelling, train.signal_held);
                    if (graphics::debug_landscape_overview()) {
                        graphics::log_landscape_overview(terrain_heightfield, metro_overview.terrain,
                            metro_overview.core_index_count, "overview");
                        graphics::log_landscape_overview(terrain_heightfield, metro_ground_fallback.terrain,
                            metro_ground_fallback.core_index_count, "fallback");
                    }
                    if (graphics::debug_road_burial())
                        graphics::log_road_burial(terrain_heightfield, road_source, terrain_cache.pages());
                    if (!renderer.request_frame_capture(playable_city_capture_path)) {
                        throw std::runtime_error("could not request playable city capture");
                    }
                    playable_city_capture_requested = true;
                }
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                if (ui_screenshot_stage == UiScreenshotStage::AwaitingUi) {
                    // A UI wait deadline must not expire during synchronous
                    // road uploads or the asynchronous initial city build.
                    // Arm it when the actual scene is ready; retain the
                    // existing bounded WebView deadline and readiness gates.
                    const auto screenshot_time=std::chrono::steady_clock::now();
                    if (!ui_screenshot_scene_wait_completed) {
                        ui_screenshot_armed_at=screenshot_time;
                        ui_screenshot_scene_wait_completed=construction_scene_ready &&
                            !authored_building_upload_required && !building_upload_required &&
                            !page_upload_required;
                    }
                    const double screenshot_timeout = ui_screenshot_view == L"new-city" || playable_city_fixture ?
                        180.0 : 15.0;
                    if (ui_screenshot_scene_wait_completed &&
                        std::chrono::duration<double>(screenshot_time -
                            ui_screenshot_armed_at).count() >
                            screenshot_timeout + ui_screenshot_delay_seconds) {
                        throw std::runtime_error(
                            "UI screenshot timed out while waiting for the Web UI");
                    }
                    if (web_ui_enabled && web_ui.ready() && web_ui.visible() &&
                        construction_scene_ready && !authored_building_upload_required &&
                        !building_upload_required && !page_upload_required &&
                        last_web_ui_snapshot != std::chrono::steady_clock::time_point::min()) {
                        ++ui_screenshot_ready_frames;
                        if ((ui_screenshot_view==L"selection-vehicle" || ui_screenshot_view==L"selection-pedestrian") &&
                            ui_screenshot_ready_frames<=8U && !inspectable_road_actors.groups.empty()) {
                            const bool vehicle=ui_screenshot_view==L"selection-vehicle";
                            const graphics::RoadActorInstance* nearest=nullptr;
                            double distance=std::numeric_limits<double>::infinity();
                            for(const auto& group:inspectable_road_actors.groups) {
                                if(graphics::road_actor_instance_template_is_vehicle(group.template_key)!=vehicle)continue;
                                for(const auto& actor:group.instances) {
                                    const double candidate=std::hypot(actor.position[0]-camera.center_x,actor.position[2]-camera.center_y);
                                    if(candidate<distance) {distance=candidate;nearest=&actor;}
                                }
                            }
                            if(nearest) {
                                world_selection.select({vehicle?ui::SelectionKind::Vehicle:ui::SelectionKind::Pedestrian,nearest->stable_id,0});
                                player_ui.select(nearest->stable_id,0);
                                player_ui.tool=ui::PlayerTool::Inspect;
                                player_ui.context_panel_open=false;player_ui.data_panel_open=false;
                            }
                        }
                        if (ui_screenshot_view == L"inspector" && ui_screenshot_ready_frames == 1U)
                            (void)web_ui.exercise_test_control(13U);
                        if (ui_screenshot_view == L"finance-preview") {
                            if (ui_screenshot_ready_frames == 1U) (void)web_ui.exercise_test_control(1U);
                            if (ui_screenshot_ready_frames == 5U) (void)web_ui.exercise_test_control(14U);
                            if (ui_screenshot_ready_frames == 10U) (void)web_ui.exercise_test_control(15U);
                        }
                        if(ui_screenshot_view==L"city-news" || ui_screenshot_view==L"city-column") {
                            if(ui_screenshot_ready_frames==1U) (void)web_ui.exercise_test_control(4U);
                            if(ui_screenshot_ready_frames==8U) (void)web_ui.exercise_test_control(ui_screenshot_view==L"city-news"?11U:12U);
                        }
                        if (ui_screenshot_view == L"stats-power" || ui_screenshot_view == L"stats-waste" || ui_screenshot_view == L"stats-report") {
                            if (ui_screenshot_ready_frames == 1U)
                                (void)web_ui.exercise_test_control(2U);
                            if (ui_screenshot_ready_frames == 5U)
                                (void)web_ui.exercise_test_control(ui_screenshot_view == L"stats-power" ? 8U : ui_screenshot_view == L"stats-waste" ? 9U : 10U);
                        }
                        const auto ui_ready_seconds = std::chrono::duration<double>(
                            screenshot_time - ui_screenshot_armed_at).count();
                        // CSS side panels animate for 180 ms. Frame count alone
                        // can elapse much faster than wall time on a capture run.
                        const bool settled_view = ui_ready_seconds >=
                            std::max(ui_screenshot_delay_seconds,
                                ui_screenshot_view.empty() ? 0.0 : 0.75);
                        if (ui_screenshot_ready_frames >= 15U && settled_view &&
                            (native_glass_fallback_capture.empty() || native_glass_fallback_completed) &&
                            (native_glass_ui_trigger.empty() || std::filesystem::exists(native_glass_ui_trigger))) {
                            ui_screenshot_city_frame = ui_screenshot_output;
                            ui_screenshot_city_frame += L".city.tmp.png";
                            ui_screenshot_ui_preview = ui_screenshot_output;
                            ui_screenshot_ui_preview += L".ui.tmp.png";
                            if (native_glass_ui_capture) {
                                native_glass_preview_toolbar=native_glass_toolbar; native_glass_preview_snapshot=native_glass_snapshot;
                                if (!native_glass_toolbar_opt_in) {
                                    native_glass_preview_toolbar.viewport_width=window.width();
                                    native_glass_preview_toolbar.viewport_height=window.height();
                                }
                                native_glass_preview_epoch=native_glass_epoch; native_glass_preview_dom_serial=native_glass_dom_serial;
                                native_glass_preview_dpi=GetDpiForWindow(window.native_handle());
                                if (!native_glass_capture_identity_unchanged() || !native_glass_capture_current_fresh() ||
                                    (native_glass_toolbar_opt_in && native_glass_toolbar.enabled && !native_glass_ready()))
                                    throw std::runtime_error("native glass normal UI capture requires fresh current layout");
                                if (!web_ui.request_preview_capture(ui_screenshot_ui_preview))
                                    throw std::runtime_error("could not request first native glass WebView preview");
                                native_glass_preview_requested_unix_ms=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
                                native_glass_evidence << "{\"type\":\"preview-request\",\"observed_unix_ms\":" << native_glass_preview_requested_unix_ms << ",\"epoch\":" << native_glass_preview_epoch
                                    << ",\"dom_serial\":" << native_glass_preview_dom_serial << ",\"native_serial\":" << native_glass_preview_toolbar.serial
                                    << ",\"dpi\":" << native_glass_preview_dpi << ",\"proof\":" << native_glass_proof_json(renderer.native_glass_frame_proof()) << "}\n";
                                ui_screenshot_stage=UiScreenshotStage::NativeGlassAwaitingPreview;
                            } else {
                                if (!renderer.request_frame_capture(ui_screenshot_city_frame))
                                    throw std::runtime_error("could not request the UI screenshot city frame");
                                ui_screenshot_stage=UiScreenshotStage::AwaitingCityFrame;
                            }
                        }
                    }
                }
#endif
                // WebView remains independently composited and interactive.
                // No scene passes, post-processing or Present while prioritizing simulation.
                measure_prepare(9);
                if (prepare_cpu_started)
                    if (const auto ended = current_thread_cpu_time())
                        frame_phases.prepare_draw_thread_cpu_ms = (*ended - *prepare_cpu_started) * .0001;
                const auto render_call_started = std::chrono::steady_clock::now();
                frame_phases.prepare_draw_ms = std::chrono::duration<double, std::milli>(
                    render_call_started - prepare_draw_started).count();
#include "engine/app/main_parts/frame_render_submit.inc"
                else std::this_thread::sleep_for(std::chrono::milliseconds{1});
                if (playable_city_capture) {
                    core::log_format(core::LogLevel::Info,
                        "Capture frame CPU: frame={} pre={:.1f} post={:.1f} draw={:.1f} terrain_upload={:.1f} water_upload={:.1f} native_ui={:.1f} detail={:.1f} render={:.1f} rail_build={:.1f} rail_append={:.1f} train={:.1f} activity={:.1f} vegetation={:.1f} advisor={:.1f} hud={:.1f} ms",
                        rendered_frames, frame_phases.pre_sim_ms, frame_phases.post_sim_ms, frame_phases.prepare_draw_ms,
                        frame_phases.terrain_upload_ms, frame_phases.water_upload_ms, frame_phases.native_ui_ms,
                        frame_phases.building_detail_stage_ms,
                        std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-render_call_started).count(),
                        frame_phases.rail_build_ms, frame_phases.rail_append_ms, frame_phases.rail_train_ms,
                        frame_phases.road_activity_ms, frame_phases.vegetation_request_ms,
                        frame_phases.advisor_cpu_ms, frame_phases.hud_model_ms);
                }
                if (startup_loading_active) {
                    const bool polished_hachiyo = hachiyo_city_fixture && !playable_city_capture;
                    core::log_format(core::LogLevel::Info,
                        "Startup frame CPU: pre={:.1f} post={:.1f} draw={:.1f} terrain_upload={:.1f} water_upload={:.1f} native_ui={:.1f} detail={:.1f} render={:.1f} ms",
                        frame_phases.pre_sim_ms, frame_phases.post_sim_ms, frame_phases.prepare_draw_ms,
                        frame_phases.terrain_upload_ms, frame_phases.water_upload_ms, frame_phases.native_ui_ms,
                        frame_phases.building_detail_stage_ms,
                        std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-render_call_started).count());
                    const bool interface_ready =
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                        natural_new_world_test_output ? (web_ui_enabled && web_ui.ready() && web_ui.hud_ready()) :
                        (!web_ui_enabled || web_ui.ready() ||
                        web_ui.status() == platform::windows::WebView2Host::Status::Failed);
#else
                        true;
#endif
                    // The installed resident ground already supports the first
                    // playable view while the camera-dependent overview builds.
                    const bool ground_ready = !game_active || metro_overview_hash != 0U ||
                        (!polished_hachiyo && hachiyo_city_fixture && metro_ground_fallback_hash != 0U &&
                            graphics::metro_overview_covers_footprint(metro_ground_fallback.bounds,
                                camera_ground_footprint));
                    const bool initial_view_ready = construction_first_view_ready &&
                        graphics::metro_overview_covers_footprint(construction_first_view_bounds,
                            camera_ground_footprint,0.0);
                    const bool first_view_details_ready = !polished_hachiyo || !growable_detail_focus.enabled ||
                        visual_building_band > graphics::VisualDetailBand::Mid ||
                        (perf_detail_evaluated && renderer.building_detail_body_ready(construction_epoch) &&
                            frame_phases.building_detail_ready == frame_phases.building_detail_wanted);
                    const bool first_view_vegetation_ready = !polished_hachiyo ||
                        !draw_local_vegetation || (displayed_vegetation_scene &&
                            renderer.vegetation_visibility_metrics().pending_tiles == 0U &&
                            renderer.vegetation_visibility_metrics().scene_installs != 0U);
                    const bool first_view_roads_ready = !polished_hachiyo || !retained_roads ||
                        (ready_road_lod_gpu[road_lod_index(graphics::CorridorRenderLod::Near)] &&
                         ready_road_lod_gpu[road_lod_index(graphics::CorridorRenderLod::Medium)]);
                    const auto first_view_terrain_radius = graphics::camera_residency_radius(
                        camera.world_height, terrain_heightfield.page_extent(),
                        static_cast<double>(window.width()) / std::max(1U, window.height()), 2U,
                        shipping_settings.graphics == shipping::GraphicsPreset::Cinematic ? 24U : 8U,
                        camera.pitch, camera.vertical_fov);
                    const bool first_view_terrain_ready = !polished_hachiyo ||
                        !graphics::metro_draw_detailed_terrain(stable_metro_band) ||
                        (terrain_heightfield.missing_residency_pages(camera.center_x, camera.center_y,
                            first_view_terrain_radius, 1U).empty() &&
                            !terrain_cache.pages().empty() && !terrain_cache.has_pending_layout() &&
                            terrain_render_in_flight.empty() && renderer.staged_terrain_page_count() == 0U &&
                            renderer.active_terrain_page_count() == terrain_cache.pages().size());
                    const bool scene_ready = (construction_scene_ready ||
                        (initial_view_ready && (!polished_hachiyo || initial_details_required))) &&
                        !authored_building_upload_required && !building_upload_required && !page_upload_required &&
                        !terrain_upload_required && !water_upload_required &&
                        (initial_view_ready || renderer.building_detail_body_ready(construction_epoch)) &&
                        ground_ready && first_view_details_ready && (!initial_details_required || initial_details_ready) &&
                        first_view_vegetation_ready &&
                        first_view_roads_ready && first_view_terrain_ready;
                    const auto presentation = city_presentation_gate.observe(
                        std::chrono::steady_clock::now(), scene_ready, interface_ready);
                    if (presentation == app::CityPresentationGate::Result::TimedOut)
                        throw std::runtime_error("City presentation timed out waiting for buildings, ground or interface (10 minutes)");
                    if (city_presentation_gate.ready_frames() == 1U)
                        startup_stage(.96F, L"最初の景色を仕上げています", L"Finishing the first city frame");
                    if (presentation == app::CityPresentationGate::Result::Ready) {
                        if (polished_hachiyo)
                            core::log_format(core::LogLevel::Info, "Hachiyo initial view ready: details={}/{} roads={} trees={} terrain={}",
                                frame_phases.building_detail_ready, frame_phases.building_detail_wanted,
                                first_view_roads_ready, first_view_vegetation_ready, first_view_terrain_ready);
                        // Submit and finish the first complete scene before any
                        // game controls become visible or accept input.
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                        const auto first_complete_at = std::chrono::steady_clock::now();
                        if (natural_new_world_test_output) {
                            require_presentation_self_test(web_ui_enabled && web_ui.ready() && web_ui.hud_ready(),
                                "new world test requires ready Web UI");
                            require_presentation_self_test(scene_ready && interface_ready && !window.input_enabled(),
                                "new world presentation barrier was bypassed");
                        }
#endif
                        renderer.wait_idle();
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                        const auto gpu_complete_at = std::chrono::steady_clock::now();
#endif
                        startup_stage(1.0F, L"準備ができました", L"Ready");
                        window.show();
                        startup_loading.finish();
                        startup_loading_active = false;
                        if (construction_update) construction_update->loading = false;
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                        // Release the DOM overlay immediately after the same
                        // scene/GPU barrier, without waiting for a timed snapshot.
                        web_modal_input_capture = web_text_input_capture = web_pointer_input_capture = false;
                        cancel_native_world_input();
                        if (web_ui_enabled && web_ui.ready())
                            (void)web_ui.post_json("{\"type\":\"cityLoading\",\"active\":false,\"progress\":1}");
#endif
                        window.set_input_enabled(true);
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                        const auto interface_input_at = std::chrono::steady_clock::now();
                        if (natural_new_world_test_output) {
                            require_presentation_self_test(window.input_enabled() && IsWindowVisible(window.native_handle()),
                                "new world did not expose input and window");
                            require_presentation_self_test(presentation_new_world_test_request.has_value(),
                                "new world test request is missing");
                            const auto& request = *presentation_new_world_test_request;
                            const bool coast_test = request.preset_id == "JapaneseCoast";
                            if (!coast_test) {
                                require_presentation_self_test(utility_world.total_population() == 0U &&
                                    terrain_heightfield.config().fixture == terrain::TerrainFixture::Natural &&
                                    terrain_heightfield.config().seed == 0x4D4554524F504C58ULL,
                                    "natural new world is not the expected empty seeded city");
                            } else {
                                require_presentation_self_test(terrain_heightfield.config().fixture == terrain::TerrainFixture::Coastal &&
                                    terrain_heightfield.config().generator_version == terrain::terrain_generator_japanese_coast_v20_version &&
                                    regional_transport.state().connections.size() == 6U,
                                    "coast terrain or external connection metadata is missing");
                                require_presentation_self_test(road_distribution.enabled &&
                                    road_distribution.generated_nodes.size() == road_distribution_layout.districts().size(),
                                    "coast road utility ownership does not match its actual road districts");
                                if (request.map_content == "Wild") {
                                    require_presentation_self_test(road_source.segments().empty() && rail_network.edges().empty() &&
                                        utility_world.total_population() == 0U && parcel_buildings.buildings().empty() &&
                                        std::none_of(visual_goods.gateways().begin(),visual_goods.gateways().end(),
                                            [](const auto& gateway) { return gateway.enabled; }),
                                        "wild coast has infrastructure or inhabitants");
                                } else {
                                    require_presentation_self_test(!road_source.segments().empty() && !rail_network.edges().empty(),
                                        "coast connections lack physical road or railway");
                                    for (const auto& connection : regional_transport.state().connections) {
                                        if (connection.kind == transport::OutsideConnectionKind::Road)
                                            require_presentation_self_test(transport::RegionalTransport::road_access(road_source,
                                                connection.position.x,connection.position.z,1.0),"outside road endpoint is disconnected");
                                        else if (connection.kind == transport::OutsideConnectionKind::Rail)
                                            require_presentation_self_test(regional_transport.connection_reachable(connection.id),
                                                "outside railway endpoint is disconnected");
                                    }
                                    if (request.map_content == "Settlements") {
                                        require_presentation_self_test(utility_world.total_population() == 1000U &&
                                            parcel_buildings.buildings().size() >= 200U && utility_facility_placements.size() >= 3U &&
                                            visual_civic.facilities().size() >= 4U && !water_network.sources().empty() &&
                                            !sewage_network.treatments().empty() && !power_network.generators().empty(),
                                            "coast settlement lacks residents, buildings or physical services");
                                    } else {
                                        require_presentation_self_test(utility_world.total_population() == 0U &&
                                            parcel_buildings.buildings().empty(),"connections-only coast has a settlement");
                                    }
                                }
                            }
                            require_presentation_self_test(game_session.rules().city_name == request.city_name,
                                "new world lost its requested city name");
                            const auto city_id = game_session.rules().city_id;
                            const auto before_duplicate = persistence::authoritative_state_hash(capture_city_state().world);
                            create_new_world(request);
                            require_presentation_self_test(game_session.rules().city_id == city_id &&
                                persistence::authoritative_state_hash(capture_city_state().world) == before_duplicate,
                                "duplicate creation request changed the world");
                            const auto save_path = *natural_new_world_test_output / "named-city.mplxsave";
                            require_presentation_self_test(!std::filesystem::exists(save_path),
                                "new world test save already exists");
                            auto saved_city = std::make_unique<shipping::CitySaveState>(capture_city_state());
                            const auto world_hash = persistence::authoritative_state_hash(saved_city->world);
                            std::string save_error;
                            const bool saved_ok = shipping::save_city(save_path, *saved_city, {}, &save_error);
                            require_presentation_self_test(saved_ok,"new world save failed: " + save_error);
                            auto restored_city = std::make_unique<shipping::CitySaveState>();
                            const bool loaded_ok = shipping::load_city(save_path, *restored_city, &save_error);
                            require_presentation_self_test(loaded_ok,"new world load failed: " + save_error);
                            const auto restored_population = std::accumulate(restored_city->world.world.chunks.begin(),
                                restored_city->world.world.chunks.end(), std::uint64_t{0},
                                [](std::uint64_t count, const auto& chunk) { return count + chunk.aggregate.population; });
                            require_presentation_self_test(restored_population == utility_world.total_population() &&
                                restored_city->world.terrain.config.fixture == terrain_heightfield.config().fixture &&
                                restored_city->world.terrain.config.seed == terrain_heightfield.config().seed &&
                                restored_city->world.terrain.config.map_content == terrain_heightfield.config().map_content &&
                                restored_city->session.rules.city_name == request.city_name &&
                                restored_city->session.rules.city_id == saved_city->session.rules.city_id &&
                                restored_city->world.road_distribution.import_enabled == road_distribution.import_enabled &&
                                restored_city->world.road_distribution.import_node == road_distribution.import_node &&
                                restored_city->world.road_distribution.import_sources == road_distribution.import_sources &&
                                restored_city->world.road_distribution.generated_nodes == road_distribution.generated_nodes &&
                                restored_city->world.road_distribution.generated_edges == road_distribution.generated_edges &&
                                persistence::authoritative_state_hash(restored_city->world) == world_hash,
                                "new world save roundtrip mismatch");
                            const auto ms=[](auto a,auto b) {
                                return std::chrono::duration<double,std::milli>(b-a).count();
                            };
                            std::ofstream result(*natural_new_world_test_output/"RESULTS.json");
                            require_presentation_self_test(static_cast<bool>(result),"new world test output unavailable");
                            result << "{\"status\":\"" << (coast_test ? "COAST_CREATE_PRESENTATION_PASS" : "NATURAL_CREATE_PRESENTATION_PASS")
                                << "\",\"cityName\":\"" << json_escape(request.city_name)
                                << "\",\"cityId\":\"" << json_escape(city_id)
                                << "\",\"mapContent\":\"" << json_escape(request.map_content)
                                << "\",\"invalidRequestPreservedWorld\":true,\"duplicatePreservedWorld\":true,\"seed\":"
                                << terrain_heightfield.config().seed
                                << ",\"recipe_ms\":" << natural_test_recipe_ms
                                << ",\"application_setup_ms\":" <<
                                    ms(natural_test_started,natural_test_setup_finished)-natural_test_recipe_ms
                                << ",\"first_complete_ms\":" << ms(natural_test_setup_finished,first_complete_at)
                                << ",\"gpu_wait_ms\":" << ms(first_complete_at,gpu_complete_at)
                                << ",\"interface_input_ms\":" << ms(gpu_complete_at,interface_input_at)
                                << ",\"sceneReady\":true,\"interfaceReady\":true,\"inputEnabled\":true"
                                << ",\"population\":" << restored_population
                                << ",\"roadSegments\":" << restored_city->world.roads.segments.size()
                                << ",\"railEdges\":" << restored_city->world.rail.edges.size()
                                << ",\"buildings\":" << restored_city->world.parcel_buildings.buildings.size()
                                << ",\"utilityFacilities\":" << restored_city->world.utility_facilities.placements.size()
                                << ",\"civicFacilities\":" << restored_city->world.civic.facilities.size()
                                << ",\"waterSources\":" << restored_city->world.water.sources.size()
                                << ",\"sewageTreatments\":" << restored_city->world.sewage.treatments.size()
                                << ",\"powerGenerators\":" << restored_city->world.power.generators.size()
                                << ",\"externalConnections\":" << restored_city->world.regional_transport.connections.size()
                                << ",\"terrainGenerator\":" << restored_city->world.terrain.config.generator_version
                                << ",\"worldHash\":" << world_hash
                                << ",\"save\":\"named-city.mplxsave\",\"saveRoundtrip\":true}\n";
                            result.close();
                            require_presentation_self_test(static_cast<bool>(result),"new world test output write failed");
                            core::log_format(core::LogLevel::Info,
                                "New Game presentation test phases: recipe={:.3f} ms setup={:.3f} ms first_complete={:.3f} ms gpu_wait={:.3f} ms interface_input={:.3f} ms",
                                natural_test_recipe_ms,ms(natural_test_started,natural_test_setup_finished)-natural_test_recipe_ms,
                                ms(natural_test_setup_finished,first_complete_at),ms(first_complete_at,gpu_complete_at),
                                ms(gpu_complete_at,interface_input_at));
                            break;
                        }
#endif
                        last_frame_time = std::chrono::steady_clock::now();
                        simulation_accumulator = 0.0;
                        core::log_format(core::LogLevel::Info, "Startup ready: {:.3f} s; simulation tick {}",
                            std::chrono::duration<double>(last_frame_time-startup_started).count(), utility_tick);
                        if (startup_ux_test) break;
                    }
                }
                if(!simulation_priority_mode)frame_phases.renderer_cpu_ms = renderer.cpu_phase_ms();
                frame_phases.render_call_ms += std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - render_call_started).count();
                frame_tail_started = std::chrono::steady_clock::now();
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                if (native_glass_capture_diagnostic) {
                    if (ui_screenshot_stage!=UiScreenshotStage::Idle &&
                        std::chrono::steady_clock::now()-ui_screenshot_armed_at>std::chrono::seconds{120})
                        throw std::runtime_error("native glass bounded UI capture/trigger deadline exceeded");
                    const auto proof=renderer.native_glass_frame_proof();
                    native_glass_evidence << "{\"type\":\"frame\",\"observed_unix_ms\":"
                        << std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count()
                        << ",\"epoch\":" << native_glass_epoch
                        << ",\"dom_serial\":" << native_glass_dom_serial << ",\"current_native_serial\":" << native_glass_toolbar.serial
                        << ",\"dpi\":" << GetDpiForWindow(window.native_handle()) << ",\"proof\":" << native_glass_proof_json(proof) << ",\"native_glass_surfaces\":" << native_glass_surfaces_proof_json(renderer.native_glass_surfaces_frame_proof()) << "}\n";
                    native_glass_evidence.flush();
                    if (!native_glass_evidence) throw std::runtime_error("native glass frame evidence write failed");
                    if (!native_glass_fallback_capture.empty() && !native_glass_fallback_requested &&
                        proof.submitted && static_cast<unsigned>(proof.mode)==2U && std::filesystem::exists(native_glass_fallback_request)) {
                        if (!renderer.request_frame_capture(native_glass_fallback_capture))
                            throw std::runtime_error("could not request actual native glass fallback capture");
                        native_glass_fallback_requested=true; native_glass_fallback_started=std::chrono::steady_clock::now();
                        native_glass_fallback_request_source=proof.source_serial;
                        native_glass_fallback_request_unix_ms=std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::system_clock::now().time_since_epoch()).count();
                    }
                    if (native_glass_fallback_requested && !native_glass_fallback_completed) {
                        if (const auto fallback_result=renderer.take_frame_capture_result()) {
                            const auto& actual=fallback_result->native_glass;
                            const auto& all=fallback_result->native_glass_surfaces;
                            if(native_glass_surfaces_enabled && (!all.multi_surface || !all.submitted || !all.completed || all.snapshot.count==0 ||
                                all.source_serial!=fallback_result->frame_serial || all.observed_completed_fence<all.submitted_fence ||
                                !std::all_of(all.modes.begin(),all.modes.begin()+all.snapshot.count,[](auto m){return static_cast<unsigned>(m)==2U;})))
                                throw std::runtime_error("all-surface fallback capture lacks complete actual region proof");
                            if (!fallback_result->success || !actual.submitted || !actual.completed ||
                                actual.source_serial!=fallback_result->frame_serial || actual.source_serial<=native_glass_fallback_request_source || actual.submitted_fence==0U ||
                                actual.observed_completed_fence<actual.submitted_fence || static_cast<unsigned>(actual.mode)!=2U)
                                throw std::runtime_error("native glass fallback capture lacks completed actual fallback frame proof");
                            std::ofstream sidecar(native_glass_fallback_capture.string()+".json",std::ios::out|std::ios::trunc);
                            sidecar << std::setprecision(17) << "{\"scope\":\"native-only actual opaque fallback; WebView may be paint-stalled\",\"capture_frame_serial\":"
                                << fallback_result->frame_serial << ",\"request_observed_source_serial\":" << native_glass_fallback_request_source
                                << ",\"request_observed_unix_ms\":" << native_glass_fallback_request_unix_ms
                                << ",\"completion_observed_unix_ms\":" << std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count()
                                << ",\"pixel_hash\":" << fallback_result->pixel_hash
                                << ",\"proof\":" << native_glass_proof_json(actual) << ",\"native_glass_surfaces\":" << native_glass_surfaces_proof_json(fallback_result->native_glass_surfaces) << "}\n";
                            sidecar.flush(); if (!sidecar) throw std::runtime_error("native glass fallback proof write failed");
                            native_glass_fallback_completed=true;
                        }
                        if (std::chrono::steady_clock::now()-native_glass_fallback_started>std::chrono::seconds{30})
                            throw std::runtime_error("native glass fallback capture completion deadline exceeded");
                    }
                }
                if (ui_screenshot_stage == UiScreenshotStage::NativeGlassAwaitingPreview) {
                    if (const auto preview=web_ui.take_preview_capture_result()) {
                        const auto proof=renderer.native_glass_frame_proof();
                        const auto expected_mode=(native_glass_toolbar_opt_in && native_glass_preview_toolbar.enabled)?1U:0U;
                        if (!preview->success || !native_glass_capture_identity_unchanged() || !native_glass_capture_current_fresh() || !proof.submitted ||
                            static_cast<unsigned>(proof.mode)!=expected_mode ||
                            (native_glass_toolbar_opt_in && native_glass_preview_toolbar.enabled && (proof.toolbar.serial!=native_glass_preview_toolbar.serial || !native_glass_ready())))
                            throw std::runtime_error("native glass preview failed or layout/mode changed; original layers retained");
                        if (!renderer.request_frame_capture(ui_screenshot_city_frame))
                            throw std::runtime_error("could not request native frame after actual WebView preview");
                        native_glass_evidence << "{\"type\":\"preview-complete-native-request\",\"epoch\":" << native_glass_preview_epoch
                            << ",\"dom_serial\":" << native_glass_preview_dom_serial << ",\"proof\":" << native_glass_proof_json(proof) << ",\"native_glass_surfaces\":" << native_glass_surfaces_proof_json(renderer.native_glass_surfaces_frame_proof()) << "}\n";
                        ui_screenshot_stage=UiScreenshotStage::NativeGlassAwaitingCityFrame;
                    }
                }
                if (ui_screenshot_stage == UiScreenshotStage::NativeGlassAwaitingCityFrame) {
                    if (const auto native_result=renderer.take_frame_capture_result()) {
                        const auto& actual=native_result->native_glass;
                        const auto& all=native_result->native_glass_surfaces;
                        if(native_glass_surfaces_enabled && native_glass_toolbar_opt_in && native_glass_preview_snapshot.count>0 &&
                            (!all.multi_surface || !all.submitted || !all.completed || all.source_serial!=native_result->frame_serial ||
                             all.submitted_fence==0 || all.observed_completed_fence<all.submitted_fence ||
                             native_glass_snapshot_json(all.snapshot)!=native_glass_snapshot_json(native_glass_preview_snapshot) ||
                             ![&]{for(std::uint32_t i=0;i<all.snapshot.count;++i){const auto& surface=all.snapshot.surfaces[i];
                                const unsigned expected=(surface.opacity>=1.F || surface.high_contrast || surface.reduce_transparency)?2U:1U;
                                if(static_cast<unsigned>(all.modes[i])!=expected)return false;}return true;}() ||
                             !std::all_of(all.ages_ms.begin(),all.ages_ms.begin()+all.snapshot.count,[](double a){return std::isfinite(a)&&a>=0&&a<=300;})))
                            throw std::runtime_error("normal UI capture lacks completed same-snapshot proof for every Glass region");
                        const auto expected_mode=(native_glass_toolbar_opt_in && native_glass_preview_toolbar.enabled)?1U:0U;
                        if (!native_result->success || !native_glass_capture_identity_unchanged() || !actual.submitted || !actual.completed ||
                            actual.source_serial!=native_result->frame_serial || actual.submitted_fence==0U ||
                            actual.observed_completed_fence<actual.submitted_fence || static_cast<unsigned>(actual.mode)!=expected_mode ||
                            actual.width!=native_result->width || actual.height!=native_result->height ||
                            (native_glass_toolbar_opt_in && native_glass_preview_toolbar.enabled && (!native_glass_capture_toolbar_matches(actual.toolbar) ||
                                !std::isfinite(actual.age_ms) || actual.age_ms<0.0 || actual.age_ms>300.0)))
                            throw std::runtime_error("normal UI capture lacks same-layout completed actual native frame proof; layers retained");
                        const auto composite=platform::windows::composite_ui_screenshot(ui_screenshot_city_frame,
                            ui_screenshot_ui_preview,ui_screenshot_output,native_result->width,native_result->height);
                        if (!composite.success) throw std::runtime_error("native glass normal UI composition failed: "+composite.error);
                        std::ofstream sidecar(ui_screenshot_output.string()+".native-glass.json",std::ios::out|std::ios::trunc);
                        sidecar << std::setprecision(17) << "{\"scope\":\"two-layer joined diagnostic, not atomic DWM capture\",\"capturePresentation\":false,\"epoch\":"
                            << native_glass_preview_epoch << ",\"dom_serial\":" << native_glass_preview_dom_serial
                            << ",\"native_opt_in\":" << (native_glass_toolbar_opt_in?"true":"false")
                            << ",\"dom_snapshot\":" << native_glass_snapshot_json(native_glass_preview_snapshot)
                            << ",\"preview_requested_unix_ms\":" << native_glass_preview_requested_unix_ms
                            << ",\"completion_observed_unix_ms\":" << std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count()
                            << ",\"native_serial\":" << native_glass_preview_toolbar.serial << ",\"dpi\":" << native_glass_preview_dpi
                            << ",\"capture_frame_serial\":" << native_result->frame_serial << ",\"pixel_hash\":" << native_result->pixel_hash
                            << ",\"ui_preview_path\":\"" << json_escape(ui_screenshot_ui_preview.string())
                            << "\",\"native_layer_path\":\"" << json_escape(ui_screenshot_city_frame.string())
                            << "\",\"proof\":" << native_glass_proof_json(actual) << ",\"native_glass_surfaces\":" << native_glass_surfaces_proof_json(native_result->native_glass_surfaces) << "}\n";
                        sidecar.flush(); if (!sidecar) throw std::runtime_error("native glass normal UI proof write failed");
                        core::log_format(core::LogLevel::Info,"Native glass normal UI captured source={} submitted={} completed={} mode={}; both raw layers retained; not atomic DWM",
                            actual.source_serial,actual.submitted_fence,actual.observed_completed_fence,static_cast<unsigned>(actual.mode));
                        ui_screenshot_stage=UiScreenshotStage::Idle;
                        if (ui_screenshot_exit_when_complete) break;
                    }
                }
                if (ui_screenshot_stage == UiScreenshotStage::AwaitingCityFrame) {
                    if (const auto city_result = renderer.take_frame_capture_result()) {
                        if (!city_result->success)
                            throw std::runtime_error("UI screenshot city frame failed: " +
                                city_result->error);
                        if (!web_ui.request_preview_capture(
                                ui_screenshot_ui_preview)) {
                            const auto preview_result =
                                web_ui.take_preview_capture_result();
                            throw std::runtime_error(preview_result ?
                                "UI screenshot preview failed: " + preview_result->error :
                                "could not request the Web UI screenshot preview");
                        }
                        ui_screenshot_stage =
                            UiScreenshotStage::AwaitingUiPreview;
                    }
                }
                bool ui_screenshot_completed = false;
                if (ui_screenshot_stage == UiScreenshotStage::AwaitingUiPreview) {
                    if (const auto preview_result =
                            web_ui.take_preview_capture_result()) {
                        if (!preview_result->success)
                            throw std::runtime_error("UI screenshot preview failed: " +
                                preview_result->error);
                        if (ui_screenshot_view == L"new-world" ||
                            (ui_screenshot_view.empty() && !asset_builder_mode &&
                                (player_ui.screen == ui::UiScreen::MainMenu ||
                                    player_ui.screen == ui::UiScreen::DemoEnding))) {
                            // Full-screen system layers own an opaque background.
                            // Use their preview directly instead of the city-HUD compositor.
                            std::error_code copy_error;
                            std::filesystem::copy_file(ui_screenshot_ui_preview,
                                ui_screenshot_output,
                                std::filesystem::copy_options::overwrite_existing,
                                copy_error);
                            remove_ui_screenshot_temporary_files();
                            if (copy_error)
                                throw std::runtime_error(
                                    "UI screenshot copy failed: " + copy_error.message());
                            core::log_format(core::LogLevel::Info,
                                "Opaque system UI screenshot captured {} (1920x1080)",
                                ui_screenshot_output.string());
                        } else if (ui_screenshot_scene_only) {
                            std::error_code copy_error;
                            std::filesystem::copy_file(ui_screenshot_city_frame,
                                ui_screenshot_output,
                                std::filesystem::copy_options::overwrite_existing,
                                copy_error);
                            remove_ui_screenshot_temporary_files();
                            if (copy_error)
                                throw std::runtime_error(
                                    "scene-only UI screenshot copy failed: " + copy_error.message());
                        } else {
                            const auto composite =
                                platform::windows::composite_ui_screenshot(
                                    ui_screenshot_city_frame,
                                    ui_screenshot_ui_preview,
                                    ui_screenshot_output, 1920U, 1080U);
                            remove_ui_screenshot_temporary_files();
                            if (!composite.success)
                                throw std::runtime_error("UI screenshot composition failed: " +
                                    composite.error);
                            core::log_format(core::LogLevel::Info,
                                "UI screenshot captured {} ({}x{}, hash {:016x})",
                                ui_screenshot_output.string(), composite.width,
                                composite.height, composite.pixel_hash);
                        }
                        ui_screenshot_stage = UiScreenshotStage::Idle;
                        ui_screenshot_ready_frames = 0U;
                        ui_screenshot_completed = true;
                    }
                }
                if (ui_screenshot_completed && ui_screenshot_exit_when_complete)
                    break;
#endif
                if (fallback_building_capture_requested) {
                    const auto result = renderer.take_frame_capture_result();
                    if (!result)
                        throw std::runtime_error(
                            "fallback building gallery capture returned no result");
                    if (!result->success)
                        throw std::runtime_error(
                            "fallback building gallery capture failed: " + result->error);
                    if (result->non_ui_pixel_hash == 0U)
                        throw std::runtime_error(
                            "fallback building gallery capture produced an empty image");
                    const auto& frame_metrics = renderer.frame_metrics();
                    if (frame_metrics.visible_buildings != (quality_index>=0 ? 1U : 23U))
                        throw std::runtime_error(
                            "fallback building gallery did not draw all 23 instanced meshes");
                    const auto manifest_path = fallback_building_capture_dir /
                        "fallback_building_capture.txt";
                    std::ofstream manifest(manifest_path, std::ios::trunc);
                    if (!manifest)
                        throw std::runtime_error(
                            "could not write fallback building capture manifest");
                    manifest << "mode=fallback-building-gallery\n"
                        << "file=" << fallback_building_capture_path.filename().string() << "\n"
                        << "building_count=" << (quality_index>=0 ? 1U : 23U) << "\n"
                        << "layout=" << (quality_index>=0 ? "single_specimen" : "6_columns_x_4_rows_row_major") << "\n"
                        << "width=" << result->width << "\n"
                        << "height=" << result->height << "\n"
                        << "hour=" << forced_time_of_day.value_or(12.0F) << "\n"
                        << "specimen_index=" << quality_index << "\nrear=" << quality_rear << "\n"
                        << "pixel_hash=" << std::format("{:016x}",
                            result->non_ui_pixel_hash) << "\n"
                        << "visible_instanced_buildings=" << frame_metrics.visible_buildings << "\n"
                        << "archetypes=";
                    const auto archetypes = building_projection.assets().archetypes();
                    for (std::size_t index = 0U; index < archetypes.size(); ++index) {
                        if (quality_index>=0 && index!=static_cast<std::size_t>(quality_index)) continue;
                        if (index != 0U) manifest << '|';
                        manifest << archetypes[index].id << ':' << archetypes[index].name;
                    }
                    manifest << "\n";
                    core::log_format(core::LogLevel::Info,
                        "Fallback building gallery captured {} ({}x{}, 23 instanced meshes, hash {:016x})",
                        fallback_building_capture_path.string(), result->width,
                        result->height, result->non_ui_pixel_hash);
                    break;
                }
                if (quality_building_reference) {
                    const auto& metrics=renderer.frame_metrics();
                    reference_frame_times << rendered_frames << ',' << shipping::graphics_preset_name(shipping_settings.graphics)
                        << ',' << camera.yaw << ',' << metrics.gpu_frame_ms << ',' << metrics.cpu_submission_ms
                        << ',' << metrics.draw_calls << ',' << metrics.triangles;
                    for(const auto value:metrics.gpu_phase_ms) reference_frame_times << ',' << value;
                    reference_frame_times << '\n';
                }
                if (asset_utility_capture_requested) {
                    const auto result = renderer.take_frame_capture_result();
                    if (!result)
                        throw std::runtime_error(
                            "asset utility gallery capture returned no result");
                    if (!result->success)
                        throw std::runtime_error(
                            "asset utility gallery capture failed: " + result->error);
                    if (result->non_ui_pixel_hash == 0U)
                        throw std::runtime_error(
                            "asset utility gallery capture produced an empty image");
                    if (spec_shot) {
                        ++spec_shot_index;
                        if (spec_shot_index == spec_shot_jobs.size()) break;
                        prepare_spec_shot(spec_shot_jobs[spec_shot_index]);
                        spec_shot_next_frame = rendered_frames + 8U;
                        asset_utility_capture_requested = false;
                    } else {
                    const auto manifest_path = asset_utility_capture_dir /
                        ((quality_reference_motion || quality_reference_sweep) ?
                            "reference_frame_"+std::to_string(rendered_frames)+".txt" : "asset_utility_capture.txt");
                    std::ofstream manifest(manifest_path, std::ios::trunc);
                    if (!manifest)
                        throw std::runtime_error(
                            "could not write asset utility capture manifest");
                    manifest << "mode=asset-utility-gallery\n"
                        << "file=" << asset_utility_capture_path.filename().string() << "\n"
                        << "asset_count=" << (quality_index>=0 ? asset_utility_gallery_layout.building_count : asset_utility_capture_slugs.size()) << "\n"
                        << "layout=" << (quality_index>=0 ? "single_specimen" : "3_columns_x_2_rows_row_major") << "\n"
                        << "width=" << result->width << "\n"
                        << "height=" << result->height << "\n"
                        << "capture_rendered_frames=" << rendered_frames << "\n"
                        << "capture_warmup_frames=" << (cities2_comparison_requested ? 32U : quality_building_reference ? quality_reference_warmup : 10U) << "\n"
                        << "graphics_preset=" << shipping::graphics_preset_name(shipping_settings.graphics) << "\n"
                        << "hour=" << forced_time_of_day.value_or(12.0F) << "\n"
                        << "specimen_index=" << quality_index << "\nrear=" << quality_rear << "\n"
                        << "pixel_hash=" << std::format("{:016x}",
                            result->non_ui_pixel_hash) << "\n"
                        << "gpu_ms_delayed_readback=" << renderer.frame_metrics().gpu_frame_ms << "\n"
                        << "cpu_submission_ms=" << renderer.frame_metrics().cpu_submission_ms << "\n"
                        << "exact_flat_terrain=" << exact_flat_terrain_scene() << "\n"
                        << "reference_motion=" << quality_reference_motion << "\n"
                        << "reference_quality_sweep=" << quality_reference_sweep << "\n"
                        << "document_name=";
                    if (quality_kind==L"growable" && quality_index>=0 &&
                        static_cast<std::size_t>(quality_index)<growable_building_catalog.size())
                        manifest << growable_building_catalog.assets()[quality_index].document.name;
                    manifest << "\n"
                        << "assets=";
                    if (quality_index>=0) {
                        for (const auto c:quality_kind) manifest << static_cast<char>(c);
                        manifest << ':' << quality_index;
                    }
                    else for (std::size_t index = 0U;
                            index < asset_utility_capture_slugs.size(); ++index) {
                        if (index != 0U) manifest << '|';
                        manifest << asset_utility_capture_slugs[index];
                    }
                    manifest << "\n";
                    if(cities2_scene) {
                        const auto actual=camera.eye_position();
                        const auto expected=cities2_scene->camera.eye_position();
                        const double eye_error=std::max({std::abs(actual[0]-expected[0]),std::abs(actual[1]-expected[1]),std::abs(actual[2]-expected[2])});
                        manifest << "cities2_scene_version=4\nscene_upload_route=split_authored_plus_rail\n"
                            << "camera_actual_eye_x=" << actual[0] << "\ncamera_actual_eye_y=" << actual[1] << "\ncamera_actual_eye_z=" << actual[2]
                            << "\ncamera_expected_eye_x=" << expected[0] << "\ncamera_expected_eye_y=" << expected[1] << "\ncamera_expected_eye_z=" << expected[2]
                            << "\ncamera_eye_max_error=" << eye_error << "\ncamera_terrain_follow_exempt=1\ncamera_fixed_canonical=1"
                            << "\ncamera_yaw=" << camera.yaw << "\ncamera_pitch=" << camera.pitch << "\ncamera_fov=" << camera.vertical_fov
                            << "\ncamera_world_height=" << camera.world_height << "\ncamera_distance=" << camera.distance
                            << "\nscene_rail_vertices=" << cities2_scene->rail_mesh.vertices.size()
                            << "\nscene_authored_vertices=" << cities2_scene->authored_scene_mesh.vertices.size()
                            << "\nscene_station_ports=" << cities2_scene->station_ports
                            << "\nscene_actual_buildings=" << cities2_scene->buildings.size()
                            << "\nscene_train_cars=" << cities2_scene->static_train.cars.size()
                            << "\nscene_operational_service=0"
                            << "\nscene_new_lamps=" << cities2_scene->warm_poles
                            << "\nscene_new_people=" << cities2_scene->pedestrian_agents
                            << "\nscene_owned_ground_vertices=" << cities2_scene->ground_vertices
                            << "\nscene_pedestrian_vertices=" << cities2_scene->pedestrian_vertices
                            << "\nscene_clone_night_material_slots=" << cities2_scene->night_material_slots
                            << "\nscene_scheduled_window_vertices=" << cities2_scene->scheduled_window_vertices
                            << "\nscene_warm_platform_vertices=" << cities2_scene->warm_floor_vertices
                            << "\nscene_apron_vertices=" << cities2_scene->apron_vertices
                            << "\nscene_west_guard_removed_indices=" << cities2_scene->west_guard_removed_indices
                            << "\nscene_analytic_office_slots=" << cities2_scene->office_analytic_slots << "\n";
                    }
                    std::string reference_view_ascii;
                    for(const auto character:quality_reference_view)reference_view_ascii.push_back(static_cast<char>(character));
                    if(quality_building_reference)manifest
                        << "reference_view=" << reference_view_ascii
                        << "\nreference_revision=" << quality_reference_revision
                        << "\nreference_civic_pass1=" << (quality_civic_pass1?1:0)
                        << "\nframing_scope=" << (quality_reference_view==L"entry"?"entry":"whole") << "\n";
                    if (quality_building_reference) {
                        const double capture_aspect=static_cast<double>(result->width)/std::max(1U,result->height);
                        const auto clip=camera.clip_rows(capture_aspect);
                        double min_x=1e9,max_x=-1e9,min_y=1e9,max_y=-1e9;
                        bool complete=true;
                        for(const auto& vertex:authored_building_mesh.vertices){
                            const double x=vertex.position[0]-camera.center_x,y=vertex.position[1],z=vertex.position[2]-camera.center_y;
                            const double w=clip[12]*x+clip[13]*y+clip[14]*z+clip[15];
                            if(w<=0){complete=false;continue;}
                            const double px=(clip[0]*x+clip[1]*y+clip[2]*z+clip[3])/w;
                            const double py=(clip[4]*x+clip[5]*y+clip[6]*z+clip[7])/w;
                            min_x=std::min(min_x,px);max_x=std::max(max_x,px);min_y=std::min(min_y,py);max_y=std::max(max_y,py);
                            complete=complete && std::abs(px)<.98 && std::abs(py)<.98;
                        }
                        manifest << "requested_capture_width=" << (quality_capture_resolution ? quality_capture_resolution->width : 1920U)
                            << "\nrequested_capture_height=" << (quality_capture_resolution ? quality_capture_resolution->height : 1080U)
                            << "\ncapture_resolution_scope=photo_only\n";
                        manifest << "building_frame_complete=" << complete
                            << "\nclip_min_x=" << min_x << "\nclip_max_x=" << max_x
                            << "\nclip_min_y=" << min_y << "\nclip_max_y=" << max_y
                            << "\ncamera_pitch=" << camera.pitch << "\ncamera_yaw=" << camera.yaw
                            << "\ncamera_target_height=" << camera.target_height
                            << "\ncamera_world_height=" << camera.world_height << "\n";
                    }
                    if (quality_kind==L"vehicle-style") {
                        manifest << "vehicle_view=";
                        for (const auto c:quality_vehicle_view) manifest << static_cast<char>(c);
                        manifest << "\nvehicle_lod=" << quality_lod
                            << "\nvehicle_paint=" << (quality_paint==L"dark" ? std::string_view{"dark"} :
                                quality_vehicle_paint ? quality_vehicle_paint->name : std::string_view{"catalog"})
                            << "\nvehicle_zoom=" << quality_zoom
                            << "\ncamera_x=" << camera.center_x << "\ncamera_z=" << camera.center_y
                            << "\ncamera_pitch=" << camera.pitch << "\ncamera_yaw=" << camera.yaw
                            << "\ncamera_target_height=" << camera.target_height
                            << "\ncamera_world_height=" << camera.world_height
                            << "\ncamera_distance=" << camera.distance
                            << "\ncamera_allow_horizon=" << camera.allow_horizon << "\n";
                    }
                    core::log_format(core::LogLevel::Info,
                        "Asset utility gallery captured {} ({}x{}, {} assets, hash {:016x})",
                        asset_utility_capture_path.string(), result->width,
                        result->height, asset_utility_capture_slugs.size(),
                        result->non_ui_pixel_hash);
                    if ((!quality_reference_motion && !quality_reference_sweep) ||
                        (quality_reference_motion && rendered_frames>=96) ||
                        (quality_reference_sweep && rendered_frames>=160)) break;
                    asset_utility_capture_requested=false;
                    }
                }
                if (playable_city_capture_requested) {
                    const auto result = renderer.take_frame_capture_result();
                    if (!result) throw std::runtime_error(
                        "playable city capture returned no result");
                    if (!result->success) throw std::runtime_error(
                        "playable city capture failed: " + result->error);
                    if (result->non_ui_pixel_hash == 0U) throw std::runtime_error(
                        "playable city capture produced an empty image");
                    core::log_format(core::LogLevel::Info,
                        "Playable city captured {} ({}x{}, hash {:016x})",
                        playable_city_capture_path.string(), result->width, result->height,
                        result->non_ui_pixel_hash);
                    core::log_format(core::LogLevel::Info,
                        "Capture profile: shot={} elapsed_ms={:.3f} startup_elapsed_ms={:.3f} frames={}",
                        city_capture_index, std::chrono::duration<double,std::milli>(
                            std::chrono::steady_clock::now()-capture_shot_started).count(),
                        std::chrono::duration<double,std::milli>(
                            std::chrono::steady_clock::now()-startup_started).count(), rendered_frames);
                    if (city_capture_sequence.empty() ||
                        ++city_capture_index >= city_capture_sequence.size()) break;
                    if (mtpx_capture_all) {
                        mtpx_capture_cars = mtpx_capture_formations[city_capture_index];
                        if (!rail_network.set_service_formation(mtpx_capture_service,
                                rail::mtpx_formation_motion(mtpx_capture_cars),
                                mtpx_capture_cars * rail::default_rail_capacity_per_car) ||
                            !rail_network.service_opening_status(mtpx_capture_service).ready())
                            throw std::runtime_error("MTPX capture line cannot operate the requested formation");
                        generic_rail_vehicle_runtime.clear();
                    }
                    apply_city_capture_camera(city_capture_sequence[city_capture_index]);
                    playable_city_capture_requested = false;
                    city_capture_terrain_ready_frames = 0U;
                    playable_city_capture_frame = rendered_frames + 4U;
                }
                if (japan_capture_requested) {
                    const auto result = renderer.take_frame_capture_result();
                    if (!result) throw std::runtime_error(
                        "Japan night capture returned no result");
                    if (!result->success) throw std::runtime_error(
                        "Japan night capture failed: " + result->error);
                    if (result->non_ui_pixel_hash == 0U) throw std::runtime_error(
                        "Japan night capture produced an empty image");
                    const auto manifest_path = japan_night_capture_dir /
                        "japan_night_capture.txt";
                    std::ofstream manifest(manifest_path, std::ios::trunc);
                    if (!manifest) throw std::runtime_error(
                        "could not write Japan night capture manifest");
                    manifest << "mode=japan-night-showcase\n"
                        << "file=" << japan_capture_path.filename().string() << "\n"
                        << "width=" << result->width << "\n"
                        << "height=" << result->height << "\n"
                        << "hour=0\n"
                        << "pixel_hash=" << std::format("{:016x}",
                            result->non_ui_pixel_hash) << "\n"
                        << "terrain_resolution=" << japan_terrain.width << "x" <<
                            japan_terrain.height << "\n"
                        << "terrain_source_zoom=" << japan_terrain.source_zoom << "\n"
                        << "land_samples=" << japan_showcase_metrics.land_samples << "\n"
                        << "light_points=" << japan_showcase_metrics.light_points << "\n"
                        << "source=Geospatial Information Authority of Japan elevation tiles\n"
                        << "attribution=Created by processing GSI Tiles (elevation tiles)\n";
                    core::log_format(core::LogLevel::Info,
                        "Japan night showcase captured {} ({}x{}, hash {:016x})",
                        japan_capture_path.string(), result->width, result->height,
                        result->non_ui_pixel_hash);
                    break;
                }
                if (pv_capture_requested) {
                    const auto result = renderer.take_frame_capture_result();
                    if (!result) throw std::runtime_error("PV map capture returned no result");
                    if (!result->success) throw std::runtime_error(
                        "PV map capture failed: " + result->error);
                    if (result->non_ui_pixel_hash == 0U) throw std::runtime_error(
                        "PV map capture produced an empty image");
                    core::log_format(core::LogLevel::Info,
                        "PV map captured {} ({}x{}, hash {:016x})",
                        pv_capture_path.string(), result->width, result->height,
                        result->non_ui_pixel_hash);
                    break;
                }
                if (building_capture_requested) {
                    const auto result = renderer.take_frame_capture_result();
                    if (!result) {
                        throw std::runtime_error("building visual capture returned no result");
                    }
                    if (!result->success) {
                        throw std::runtime_error("building visual capture failed: " + result->error);
                    }
                    building_capture_results[building_capture_index] = *result;
                    const auto& completed_job = building_capture_jobs[building_capture_index];
                    core::log_format(core::LogLevel::Info,
                        "Building visual captured {} at {:02.0f}:00 ({}x{}, hash {:016x})",
                        (building_visual_capture_dir / completed_job.name).string(),
                        completed_job.hour, result->width,
                        result->height, result->non_ui_pixel_hash);
                    ++building_capture_index;
                    building_capture_requested = false;
                    if (building_capture_index < building_capture_jobs.size()) {
                        const auto& next_job = building_capture_jobs[building_capture_index];
                        prepare_building_capture_job(next_job);
                        forced_time_of_day = next_job.hour;
                        building_capture_next_frame = rendered_frames + 4U;
                    } else {
                        for (std::size_t index = 0U;
                            index < building_capture_results.size(); ++index) {
                            if (building_capture_results[index].non_ui_pixel_hash == 0U) {
                                throw std::runtime_error(
                                    "building visual capture produced an empty image");
                            }
                        }
                        for (std::size_t pair = 0U;
                            pair < building_capture_results.size() / 2U; ++pair) {
                            const auto midnight = pair * 2U;
                            const auto noon = midnight + 1U;
                            if (building_capture_results[midnight].non_ui_pixel_hash ==
                                building_capture_results[noon].non_ui_pixel_hash) {
                                throw std::runtime_error(
                                    "building visual day/night capture pair was identical");
                            }
                        }
                        const auto manifest_path = building_visual_capture_dir /
                            "building_visual_capture.txt";
                        std::ofstream manifest(manifest_path, std::ios::trunc);
                        if (!manifest) {
                            throw std::runtime_error(
                                "could not write building visual capture manifest");
                        }
                        manifest << "mode=building-visual-capture\n"
                            << "building_count=" << building_gallery_layout.building_count << "\n"
                            << "width=" << building_capture_results[0].width << "\n"
                            << "height=" << building_capture_results[0].height << "\n"
                            << "camera_yaw_degrees=45\n"
                            << "camera_pitch_degrees=45\n"
                            << "capture_count=" << building_capture_jobs.size() << "\n"
                            << "overview_midnight_file=" << building_capture_jobs[0].name << "\n"
                            << "overview_midnight_hour=0\n"
                            << "overview_midnight_hash=" << std::format("{:016x}",
                                building_capture_results[0].non_ui_pixel_hash) << "\n"
                            << "overview_noon_file=" << building_capture_jobs[1].name << "\n"
                            << "overview_noon_hour=12\n"
                            << "overview_noon_hash=" << std::format("{:016x}",
                                building_capture_results[1].non_ui_pixel_hash) << "\n"
                            << "detail_page_count=" << building_capture_detail_page_count << "\n";
                        const auto gallery_assets = growable_building_catalog.assets();
                        for (std::size_t page = 0U;
                            page < building_capture_detail_page_count; ++page) {
                            const auto midnight = 2U + page * 2U;
                            const auto noon = midnight + 1U;
                            const auto& job = building_capture_jobs[midnight];
                            const auto prefix = std::format("page_{:02}", page + 1U);
                            manifest << prefix << "_first_asset=" << job.first_asset + 1U << "\n"
                                << prefix << "_building_count=" << job.building_count << "\n"
                                << prefix << "_camera_yaw_degrees=" << (job.rear_view ? 225 : 45) << "\n"
                                << prefix << "_assets=";
                            for (std::size_t local = 0U; local < job.building_count; ++local) {
                                if (local != 0U) manifest << '|';
                                manifest << gallery_assets[job.first_asset + local].document.name;
                            }
                            manifest << "\n"
                                << prefix << "_midnight_file=" << job.name << "\n"
                                << prefix << "_midnight_hash=" << std::format("{:016x}",
                                    building_capture_results[midnight].non_ui_pixel_hash) << "\n"
                                << prefix << "_noon_file=" << building_capture_jobs[noon].name << "\n"
                                << prefix << "_noon_hash=" << std::format("{:016x}",
                                    building_capture_results[noon].non_ui_pixel_hash) << "\n";
                        }
                        core::log_format(core::LogLevel::Info,
                            "Building visual capture completed: {}", manifest_path.string());
                        break;
                    }
                }
                if (ui_icon_capture_requested) {
                    const auto capture_result = renderer.take_frame_capture_result();
                    if (!capture_result) {
                        throw std::runtime_error("UI icon showcase capture returned no result");
                    }
                    if (!capture_result->success) {
                        throw std::runtime_error("UI icon showcase capture failed: " + capture_result->error);
                    }
                    const auto& metrics = previous_render_metrics;
                    core::log_format(core::LogLevel::Info,
                        "UI icon showcase captured {} ({}x{}, frame {}, UI build {:.3f} ms, UI GPU {:.3f} ms, {} draw calls, atlas {} bytes/{} pages, {} descriptors, {} texture switches)",
                        ui_icon_capture_path.string(), capture_result->width, capture_result->height,
                        capture_result->frame_serial, benchmark_ui_build_ms, metrics.ui_gpu_ms,
                        metrics.ui_draw_calls, metrics.ui_icon_atlas_bytes, metrics.ui_icon_atlas_pages,
                        metrics.ui_texture_descriptors,
                        metrics.ui_texture_switches);
                    break;
                }
#include "engine/app/main_parts/frame_render_benchmark.inc"
            }
