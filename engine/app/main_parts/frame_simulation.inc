            {
                METROPLEX_ZONE_SCOPED("simulation");
                METROPLEX_ZONE_SCOPED("world update");
                const auto commands_started = std::chrono::steady_clock::now();
                visual_finance.set_infinite_funds(game_session.rules().infinite_funds ||
                    (!perf_build_script_path.empty() && !perf_build_script_city_funds));
                if (!perf_build_script_path.empty() && (game_active || build_script_terrain_only) &&
                    (mv_path ? (mv_step && !startup_loading_active && game_active) :
                    (perf_ready_scene_frame && rendered_frames >= *perf_ready_scene_frame + perf_warmup_frames &&
                    (!perf_warmup_paused || (perf_release_frame && rendered_frames > *perf_release_frame + 1U))))) {
                    const auto now = std::chrono::steady_clock::now();
                    if (!build_script_start) build_script_start = now;
                    struct ScriptTerrainProfile {
                        terrain::TerrainBrushDiagnostics brush;
                        TerrainVisualRefreshDiagnostics visual;
                        std::size_t resident_before = 0, stored_before = 0;
                        std::size_t changed_pages = 0, changed_samples = 0;
                        double brush_ms = 0.0, mutation_ms = 0.0, validation_ms = 0.0;
                        double refresh_ms = 0.0, destroy_ms = 0.0;
                    };
                    while (build_script_next < build_script_steps.size()) {
                        std::optional<ScriptTerrainProfile> terrain_profile;
                        const double elapsed = mv_path ? app::mv_frame_time(mv_frame, mv_path->fps) :
                            std::chrono::duration<double>(std::chrono::steady_clock::now() - *build_script_start).count();
                        auto& step = build_script_steps[build_script_next];
                        if (step.at > elapsed) break;
                        step.frame=mv_path ? mv_frame : rendered_frames + 1U; step.seconds=elapsed; step.executed=true;
                        core::log_format(core::LogLevel::Info, "BuildScript: step {} begin frame={} t={:.6f} cmd={}",
                            build_script_next + 1U, step.frame, step.seconds, step.line);
                        step.result = "rejected";
                        step.reason = "InvalidLocation";
                        bool has_player_command = true;
                        if (step.kind == "civic") {
                            auto& civic = std::get<ui::PlaceCivicCommand>(step.payload);
                            if (const auto* chunk = utility_world.find_nearest_world_chunk(civic.x, civic.z, zoning.config().chunk_world_size))
                                civic.chunk = chunk->coord();
                            else civic.capacity = 0.0; // Reject sites without a simulation district.
                        } else if (step.kind == "zone_frontage") {
                            auto& zone = std::get<ui::ApplyZoneCommand>(step.payload);
                            const auto center = land_use::zoning_rect_center(zone.area);
                            zone.areas = land_use::build_roadside_zoning_grid(road_source, center.x, center.z,
                                {.frontage_depth = 12.0,
                                 .query_half_width = (zone.area.maximum_x - zone.area.minimum_x) / 2.0,
                                 .query_half_depth = (zone.area.maximum_z - zone.area.minimum_z) / 2.0});
                            std::erase_if(zone.areas, [&](const auto& cell) {
                                const auto point = land_use::zoning_rect_center(cell);
                                return point.x < zone.area.minimum_x || point.x > zone.area.maximum_x ||
                                    point.z < zone.area.minimum_z || point.z > zone.area.maximum_z;
                            });
                            if (zone.areas.empty()) {
                                has_player_command = false;
                                step.reason = "NoRoadsideZoningCells";
                            }
                        } else if (step.kind == "demolish_road") {
                            transport::RoadSegmentId nearest = 0;
                            double best = std::numeric_limits<double>::infinity();
                            const auto consider = [&](double ax, double az, double bx, double bz, transport::RoadSegmentId id) {
                                const double dx=bx-ax, dz=bz-az, length=dx*dx+dz*dz;
                                const double t=length > 0 ? std::clamp(((step.x-ax)*dx+(step.z-az)*dz)/length, 0.0, 1.0) : 0.0;
                                const double distance=std::hypot(step.x-(ax+t*dx),step.z-(az+t*dz));
                                if (distance < best) { best=distance; nearest=id; }
                            };
                            for (const auto& segment : road_source.segments()) {
                                if (segment.geometry.size() >= 2U) {
                                    for (std::size_t i=1; i<segment.geometry.size(); ++i)
                                        consider(segment.geometry[i-1].x, segment.geometry[i-1].y, segment.geometry[i].x, segment.geometry[i].y, segment.id);
                                } else {
                                    const auto* a=road_source.find_node(segment.from_node); const auto* b=road_source.find_node(segment.to_node);
                                    if (a && b) consider(a->position.x,a->position.y,b->position.x,b->position.y,segment.id);
                                }
                            }
                            step.payload=ui::RemoveRoadCommand{best <= 12.0 ? nearest : 0U};
                        }
                        if (step.kind == "rail") {
                            // A click can only target streamed terrain. Coordinate scripts may
                            // target an off-camera site whose edited pages have been evicted.
                            // Materialize the endpoint cross-sections for the same validation.
                            {
                                core::HitchScope residency("build-script-terrain-residency", "endpoints", 2U);
                                for (const auto point : {RailWorldPoint{step.x,step.z}, RailWorldPoint{step.x2,step.z2}})
                                    for (const double dx : {-16.0,0.0,16.0}) for (const double dz : {-16.0,0.0,16.0})
                                        if (terrain_heightfield.sample_height(point.x+dx,point.y+dz).status != terrain::TerrainSampleStatus::InvalidCoordinate)
                                            terrain_heightfield.ensure_resident(terrain_heightfield.page_coord(point.x+dx,point.y+dz));
                            }
                            // A coordinate gesture without snapping to an unrelated existing rail.
                            // The player commit builds the lane bundle and its atomic earthworks.
                            const auto saved_mode = rail_selected_elevation;
                            const auto saved_count = rail_track_count;
                            const auto saved_height = rail_target_height;
                            const auto saved_start_height = rail_start_elevation;
                            rail_selected_elevation = step.mode == "elevated" ? rail::RailElevationMode::Elevated :
                                step.mode == "bridge" ? rail::RailElevationMode::Bridge :
                                step.mode == "tunnel" ? rail::RailElevationMode::Underground : rail::RailElevationMode::Surface;
                            rail_track_count = step.lanes;
                            rail_target_height = step.mode == "elevated" || step.mode == "bridge" ? 6.0 : step.mode == "tunnel" ? -6.0 : 0.0;
                            rail_start_elevation = terrain_heightfield.sample_render_height(step.x,step.z) + rail_target_height;
                            rail_cursor = {step.x2, step.z2};
                            rail_pending_start = RailWorldPoint{step.x,step.z};
                            rail_pending_start_snap.reset(); rail_cursor_snap.reset(); rail_pending_control.reset();
                            rail_current_path = {{step.x,step.z},{step.x2,step.z2}};
                            rail_current_path_valid = rail_path_has_constructible_segments(rail_current_path);
                            if (commit_rail_track(&step.reason)) { step.result="success"; step.reason="Applied"; }
                            rail_pending_start.reset(); rail_current_path.clear();
                            rail_selected_elevation=saved_mode; rail_track_count=saved_count;
                            rail_target_height=saved_height; rail_start_elevation=saved_start_height;
                        } else if (step.kind == "bus_stop" || step.kind == "harbor" || step.kind == "airfield" ||
                                step.kind == "cargo_port" || step.kind == "regional_airport") {
                            // Invoke the same placement/finance transaction as a
                            // player click, while preserving the active tool UI.
                            const auto saved_tool = regional_transport_tool;
                            const auto saved_rotation = regional_transport_rotation;
                            const auto saved_effective = regional_transport_effective_rotation;
                            const auto saved_manual = regional_transport_rotation_manual;
                            const auto saved_selected = regional_transport_selected;
                            const auto saved_status = regional_transport_status;
                            if (step.kind == "cargo_port") regional_transport_tool=static_cast<int>(transport::RegionalTransportKind::CargoPort);
                            else if (step.kind == "regional_airport") regional_transport_tool=static_cast<int>(transport::RegionalTransportKind::RegionalAirport);
                            else regional_transport_tool = step.kind == "bus_stop" ? 0 : step.kind == "harbor" ? 1 : 2;
                            regional_transport_rotation = step.rotation;
                            regional_transport_effective_rotation = step.rotation;
                            regional_transport_rotation_manual = true;
                            regional_transport_status.clear();
                            const auto count = regional_transport.state().facilities.size();
                            terrain_water_publish(true);
                            regional_transport_click(step.x,step.z);
                            if (regional_transport.state().facilities.size() == count + 1U) {
                                step.result="success";
                                step.reason="Applied id=" + std::to_string(regional_transport.state().facilities.back().id);
                            } else step.reason=regional_transport_status.empty() ? "CommitRejected" : regional_transport_status;
                            regional_transport_tool=saved_tool;
                            regional_transport_rotation=saved_rotation;
                            regional_transport_effective_rotation=saved_effective;
                            regional_transport_rotation_manual=saved_manual;
                            regional_transport_selected=saved_selected;
                            regional_transport_status=saved_status;
                            preview_upload_required=true;
                        } else if (step.kind == "bus_line") {
                            // Same validation and route construction as the UI's
                            // Finish action; no synthetic service is injected.
                            auto history_before = capture_infrastructure_history(false, true);
                            std::string reason;
                            const auto line=regional_transport.add_line(
                                "バス路線 " + std::to_string(regional_transport.state().lines.size()+1U),
                                step.stops,road_source,&reason,corridor_runtime.bindings());
                            if (line) {
                                push_regional_transport_history(std::move(history_before));
                                step.result="success";
                                step.reason="Applied id=" + std::to_string(line);
                                refresh_regional_transport(true);
                                preview_upload_required=true;
                            } else step.reason=reason.empty() ? "CommitRejected" : reason;
                        } else if (step.kind == "station" || step.kind == "depot") {
                            const auto saved_option = player_ui.active_option;
                            const auto saved_rotation = rail_placement_rotation;
                            player_ui.active_option = step.kind == "depot" ? ui::UiControlId::RailDepot :
                                step.layout == "island" ? ui::UiControlId::RailStationIsland :
                                step.layout == "central" ? ui::UiControlId::RailStationCentral : ui::UiControlId::RailStationLocal;
                            cursor = rail_cursor = {step.x,step.z};
                            rail_placement_rotation=step.rotation;
                            refresh_rail_facility_placement(step.kind == "station", step.kind == "depot");
                            const auto& preview = step.kind == "station" ? rail_station_placement_preview : rail_depot_placement_preview;
                            step.reason = preview.valid ? "CommitRejected" : std::string(preview.reason);
                            {
                                core::HitchScope residency("build-script-terrain-residency", "anchors", 1U);
                                const auto anchor = step.kind == "station" ? rail_station_placement_origin : rail_cursor;
                                if (terrain_heightfield.sample_height(anchor.x,anchor.y).status != terrain::TerrainSampleStatus::InvalidCoordinate)
                                    terrain_heightfield.ensure_resident(terrain_heightfield.page_coord(anchor.x,anchor.y));
                            }
                            const bool placed = step.kind == "station" ? commit_rail_station(player_ui.active_option) : commit_rail_depot();
                            if (placed) { step.result="success"; step.reason="Applied"; }
                            player_ui.active_option=saved_option; rail_placement_rotation=saved_rotation;
                        } else if (step.kind == "rail_demolish" || step.kind == "demolish_building") {
                            cursor = {step.x,step.z};
                            cursor_ray_origin[0]=step.x; cursor_ray_origin[1]=10000.0; cursor_ray_origin[2]=step.z;
                            cursor_ray_direction[0]=0.0; cursor_ray_direction[1]=-1.0; cursor_ray_direction[2]=0.0;
                            if (commit_world_demolition(step.kind == "rail_demolish" ? "rail" : "building")) {
                                step.result="success"; step.reason="Applied";
                            }
                        } else if (step.kind == "terrain_lower" || step.kind == "terrain_raise" || step.kind == "terrain_level") {
                            terrain::TerrainBrush brush{};
                            brush.operation = terrain::TerrainEditOperation::RaiseLower;
                            brush.center_x = step.x; brush.center_z = step.z; brush.radius = step.radius;
                            brush.strength = step.kind == "terrain_raise" ? step.depth : -step.depth;
                            if (step.kind == "terrain_level") {
                                brush.operation=terrain::TerrainEditOperation::Level;
                                brush.strength=1.0; brush.target_height=step.depth;
                                brush.falloff=terrain::TerrainBrushFalloff::Constant;
                            }
                            terrain_profile.emplace();
                            auto& profile = *terrain_profile;
                            profile.resident_before = terrain_heightfield.resident_pages().size();
                            profile.stored_before = terrain_heightfield.stored_edited_pages();
                            const auto brush_started = std::chrono::steady_clock::now();
                            auto destroy_started = brush_started;
                            {
                                const auto edit = terrain::apply_terrain_brush(terrain_heightfield, brush, &profile.brush);
                                const auto brush_finished = std::chrono::steady_clock::now();
                                profile.brush_ms = std::chrono::duration<double, std::milli>(brush_finished - brush_started).count();
                                profile.mutation_ms = edit.mutation_ms;
                                profile.validation_ms = edit.validation_ms;
                                profile.changed_pages = edit.changed_pages.size();
                                profile.changed_samples = edit.changed_samples;
                                if (edit.success) {
                                    step.result=edit.changed_samples ? "success" : "noop"; step.reason="Applied";
                                    const auto refresh_started = std::chrono::steady_clock::now();
                                    refresh_after_terrain_edit(edit, &profile.visual);
                                    profile.refresh_ms = std::chrono::duration<double, std::milli>(
                                        std::chrono::steady_clock::now() - refresh_started).count();
                                } else step.reason="TerrainEditRejected";
                                destroy_started = std::chrono::steady_clock::now();
                            }
                            profile.destroy_ms = std::chrono::duration<double, std::milli>(
                                std::chrono::steady_clock::now() - destroy_started).count();
                        } else if (has_player_command) {
                            // The normal road evaluator reads the selected corridor for width,
                            // occupancy and cost. Select the script asset for this synchronous commit.
                            const auto previous_corridor = active_custom_road;
                            if (const auto* road = std::get_if<ui::BuildRoadCommand>(&step.payload))
                                active_custom_road = road->corridor;
                            const auto sequence = std::visit([&](const auto& payload) { return player_commands.enqueue(payload); }, step.payload);
                            const auto command_result = process_player_commands(sequence);
                            active_custom_road = previous_corridor;
                            if (const auto& result = command_result) {
                                step.result=result->success() ? (result->state_changed ? "success" : "noop") : "rejected";
                                step.reason=std::string(result->message_key);
                            } else step.reason="MissingCommandResult";
                        }
                        core::log_format(core::LogLevel::Info, "BuildScript: step {} exec frame={} t={:.6f} cmd={} result={} reason={}",
                            build_script_next + 1U, step.frame, step.seconds, step.line, step.result, step.reason);
                        if (mv_path && step.result == "rejected")
                            core::log_format(core::LogLevel::Warning, "MV BuildScript: step {} rejected: {}", build_script_next + 1U, step.reason);
                        if (terrain_profile) {
                            const auto& p = *terrain_profile;
                            const auto& loads = p.brush.residency;
                            core::log_format(core::LogLevel::Info,
                                "Terrain brush profile: step={} frame={} resident_before={} stored_before={} changed_pages={} changed_samples={} brush_ms={:.3f} mutation_ms={:.3f} sampling_ms={:.3f} write_ms={:.3f} validation_ms={:.3f} ensure_ms={:.3f} generation_ms={:.3f} publication_ms={:.3f} ensure_calls={} resident={} restored={} generated={} refresh_ms={:.3f} destroy_ms={:.3f}",
                                build_script_next + 1U, step.frame, p.resident_before, p.stored_before,
                                p.changed_pages, p.changed_samples, p.brush_ms, p.mutation_ms,
                                p.brush.sampling_ms, p.brush.write_ms, p.validation_ms,
                                loads.ensure_ms, loads.generation_ms, loads.publication_ms,
                                loads.calls, loads.already_resident, loads.restored, loads.generated,
                                p.refresh_ms, p.destroy_ms);
                            core::log_format(core::LogLevel::Info,
                                "Terrain visual profile: step={} frame={} deferred={} reset_ms={:.3f} lod_ms={:.3f} cutouts_ms={:.3f} synchronize_ms={:.3f} collect_ms={:.3f} targets={} created={} updated={} destroyed={} cache_pages={} pending_layout_pages={} render_step={} tile_size={}",
                                build_script_next + 1U, step.frame, p.visual.deferred, p.visual.reset_ms, p.visual.lod_ms,
                                p.visual.cutouts_ms, p.visual.synchronize_ms, p.visual.cache.target_collection_ms,
                                p.visual.cache.targets, p.visual.created, p.visual.updated, p.visual.destroyed,
                                p.visual.cache_pages, p.visual.pending_layout_pages, p.visual.render_step, p.visual.tile_size);
                        }
                        ++build_script_next;
                    }
                }
                process_player_commands();
                frame_phases.commands_ms = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - commands_started).count();
                if (player_ui.screen == ui::UiScreen::MainMenu) {
                    player_ui.saved_game_available = save_manager.continue_save_id().has_value();
                }
                const auto extension_selection = world_selection.current();
                player_ui.station_extension_available = player_ui.screen == ui::UiScreen::City &&
                    player_ui.tool == ui::PlayerTool::Inspect &&
                    extension_selection.kind == ui::SelectionKind::Station &&
                    game_session.is_unlocked(game::UnlockId::Rail);
                if (station_extension_active && (!player_ui.station_extension_available ||
                    extension_selection.id != station_extension_preview.station_id)) cancel_station_extension();
                if (player_ui.station_extension_available) {
                    const auto station = std::find_if(rail_network.stations().begin(), rail_network.stations().end(),
                        [&](const auto& value) { return value.id == extension_selection.id; });
                    player_ui.station_extension_available = station != rail_network.stations().end();
                    if (station != rail_network.stations().end())
                        player_ui.station_platform_length = rail::rail_station_spec(*station).platform_length;
                }
                if (station_extension_active && std::chrono::steady_clock::now() -
                        station_extension_checked_at >= std::chrono::milliseconds(200)) {
                    station_extension_preview = evaluate_station_extension(station_extension_preview.station_id,
                        station_extension_preview.cars);
                    if (station_extension_preview.old_platform_length != station_extension_source_length) {
                        station_extension_preview.placement.valid = false;
                        station_extension_preview.message = "Station changed; choose the length again";
                    }
                    station_extension_checked_at = std::chrono::steady_clock::now();
                    player_ui.station_extension_valid = station_extension_preview.placement.valid;
                    preview_upload_required = true;
                }
                if (station_module_active && (!player_ui.station_extension_available ||
                    extension_selection.id != station_module_preview.request.station_id)) cancel_station_module();
                if (station_module_active && std::chrono::steady_clock::now() -
                        station_module_checked_at >= std::chrono::milliseconds(200)) {
                    auto checked = evaluate_station_module(station_module_preview.request);
                    if (checked.source_signature != station_module_preview.source_signature) {
                        checked.valid = false;
                        checked.reason_code = "StationChanged";
                        checked.message = "The station changed; choose the equipment slot again";
                        // Keep the original signature so a later check cannot
                        // silently adopt a changed world as the accepted preview.
                        checked.source_signature = station_module_preview.source_signature;
                    }
                    if (checked.valid != station_module_preview.valid ||
                        checked.cost != station_module_preview.cost || checked.anarchy != station_module_preview.anarchy ||
                        checked.overlap_waived != station_module_preview.overlap_waived ||
                        checked.message != station_module_preview.message || checked.reason_code != station_module_preview.reason_code) {
                        station_module_preview = std::move(checked);
                        ++station_module_revision;
                        preview_upload_required = true;
                    }
                    station_module_checked_at = std::chrono::steady_clock::now();
                }
                // Only UI icon captures pin a hovered control; the WebView owns
                // every interactive hover state.
                ui_hover_changed = player_ui.hovered_control.has_value();
                player_ui.hovered_control.reset();
                if (!ui_icon_capture_path.empty()) {
                    const auto showcase_hover = ui_icon_capture_mode == L"zoning" ?
                        ui::UiControlId::ZoneCommercial :
                        is_civic_visual_capture_mode(ui_icon_capture_mode) ?
                        civic_visual_capture_control(civic_visual_capture_service(
                            ui_icon_capture_mode)) : ui::UiControlId::Roads;
                    ui_hover_changed = ui_hover_changed ||
                        player_ui.hovered_control != showcase_hover;
                    force_ui_icon_showcase();
                }
                benchmark_overview_updated = false;
                benchmark_overview_ms = 0.0;
                benchmark_ui_build_ms = 0.0;
                benchmark_terrain_cache_executed = false;
                benchmark_water_hydrology_executed = false;
                const double benchmark_elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - benchmark_started_at).count();
                // Evidence captures run in fresh processes and must not sample
                // wind/water presentation animation from launch wall time.
                // Frame 12 can arrive at a different elapsed time as workers
                // and GPU setup vary, which made otherwise identical fixed
                // city views hash differently once vegetation began swaying.
                renderer.set_animation_time((playable_city_capture || native_glass_benchmark || perf_frozen_animation) ? 0.0 : benchmark_elapsed);
                renderer.set_smoke_animation_time(static_cast<double>(utility_tick)*.05);
                benchmark_frame_scenario_time = benchmark_game_started && benchmark_camera_start_seconds >= 0.0 ?
                    benchmark_elapsed - benchmark_camera_start_seconds -
                        benchmark_scenario_pause_seconds : -1.0;
                if (render_benchmark && !benchmark_game_started && benchmark_elapsed >= 3.0) {
                    start_new_game();
                    benchmark_game_started = true;
                    // World creation can perform synchronous validation and
                    // derived-cache setup. Start the camera scenario after
                    // that work completes so a slow generator cannot skip the
                    // Close warmup/capture bands and manufacture a correctness
                    // failure unrelated to rendering.
                    benchmark_game_start_seconds = std::chrono::duration<double>(
                        std::chrono::steady_clock::now() - benchmark_started_at).count();
                    benchmark_world_authority_ready = benchmark_game_start_seconds;
                    core::log(core::LogLevel::Info, "Render benchmark: automated New Game started");
                }
                const auto road_pick_started = std::chrono::steady_clock::now();
                camera.screen_ray(window.mouse_x(), window.mouse_y(), window.width(), window.height(),
                    cursor_ray_origin, cursor_ray_direction);
                const auto terrain_pick = graphics::pick_terrain_ray(terrain_heightfield,
                    cursor_ray_origin, cursor_ray_direction);
                const auto projected_cursor = camera.screen_to_world(window.mouse_x(), window.mouse_y(), window.width(), window.height());
                cursor = {terrain_pick.status == terrain::TerrainSampleStatus::Resident ? terrain_pick.world_x : projected_cursor.x,
                    terrain_pick.status == terrain::TerrainSampleStatus::Resident ? terrain_pick.world_z : projected_cursor.y};
                cursor_surface_elevation = terrain_pick.status == terrain::TerrainSampleStatus::Resident ?
                    static_cast<double>(terrain_pick.height) : static_cast<double>(
                        terrain_heightfield.sample_render_height(cursor.x, cursor.y));
                if (area_tool.active && world_input_allowed) {
                    const auto prior = area_tool.cursor;
                    area_tool.cursor = area_snap_cursor({cursor.x, cursor.y});
                    if (prior.x != area_tool.cursor.x || prior.z != area_tool.cursor.z)
                        preview_upload_required = true;
                }
                road_tool.set_magnetic_target(std::nullopt);
                road_pointer_active = game_active && player_ui.screen == ui::UiScreen::City &&
                    utility_mode == UtilityMode::Road && player_ui.tool == ui::PlayerTool::Road;
                const auto& road_snap = road_tool.snap_settings();
                if (road_pointer_active && (road_upgrade_mode || (road_snap.enabled && (road_snap.node || road_snap.segment)))) {
                    const auto magnetic_margin = std::clamp(camera.world_height * 0.006, 0.5, 3.0);
                    const auto road_hit = terrain::find_road_surface_ray(terrain_heightfield,
                        road_source, cursor_ray_origin, cursor_ray_direction, magnetic_margin,
                        &terrain_road_dependencies);
                    double terrain_ray_distance = std::numeric_limits<double>::infinity();
                    if (terrain_pick.status == terrain::TerrainSampleStatus::Resident) {
                        terrain_ray_distance =
                            (terrain_pick.world_x - cursor_ray_origin[0]) * cursor_ray_direction[0] +
                            (static_cast<double>(terrain_pick.height) - cursor_ray_origin[1]) * cursor_ray_direction[1] +
                            (terrain_pick.world_z - cursor_ray_origin[2]) * cursor_ray_direction[2];
                    }
                    // Only a road surface in front of the terrain may capture the
                    // pointer. The target itself is the centreline, producing the
                    // visible Cities-style magnetic pull and exact segment split.
                    if (road_hit && road_hit->ray_distance <= terrain_ray_distance + 0.20) {
                        cursor = road_hit->position;
                        cursor_surface_elevation = road_hit->elevation;
                        cursor_on_road_surface = true;
                        cursor_road_segment = road_hit->segment_id;
                        if (const auto* hit_segment = road_source.find_segment(road_hit->segment_id)) {
                            cursor_on_elevated_surface =
                                hit_segment->grade == transport::RoadGrade::GradeSeparated ||
                                hit_segment->elevation_mode == transport::RoadElevationMode::Fixed;
                        }
                        road_tool.set_magnetic_target(road_hit->position);
                    }
                }
                frame_phases.road_pick_ms = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - road_pick_started).count();
                const auto road_snap_started = std::chrono::steady_clock::now();
                if (road_pointer_active && !road_upgrade_mode && road_snap.enabled) {
                    const double capture_radius = std::clamp(camera.world_height * 0.010, 1.25, 9.0);
                    auto solution = road_snap_solver.solve(road_source, cursor,
                        road_tool.start_position(), road_snap, capture_radius, road_tool.start_direction(),
                        cursor_road_segment);
                    road_tool.set_snap_solution(solution);
                    if (solution) {
                        cursor = solution->position;
                        const auto snapped_height = terrain_heightfield.sample_render_height(cursor.x, cursor.y);
                        if (!cursor_on_road_surface) cursor_surface_elevation = snapped_height;
                        cursor_on_road_surface = cursor_on_road_surface ||
                            solution->kind == transport::RoadSnapKind::Node ||
                            solution->kind == transport::RoadSnapKind::Centerline;
                        if (solution->segment_id != 0) cursor_road_segment = solution->segment_id;
                    }
                } else {
                    road_snap_solver.reset();
                    road_tool.set_snap_solution(std::nullopt);
                }
                frame_phases.road_snap_ms = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - road_snap_started).count();
                // Rail snapping uses the authoritative topology, including
                // station-track ports. The chosen coordinate is passed back to
                // RailNetwork unchanged, so visual alignment and routing use
                // the same node rather than a screen-space approximation.
                rail_cursor = cursor;
                const bool rail_track_active = player_ui.category == ui::BuildCategory::Rail &&
                    player_ui.tool == ui::PlayerTool::Rail &&
                    (player_ui.active_option == ui::UiControlId::RailTrack ||
                     player_ui.active_option == ui::UiControlId::RailTrackSingle ||
                      player_ui.active_option == ui::UiControlId::RailTrackDouble ||
                      player_ui.active_option == ui::UiControlId::RailTrackElevated ||
                      player_ui.active_option == ui::UiControlId::RailTrackUnderground);
                const bool rail_depot_active = player_ui.category == ui::BuildCategory::Rail &&
                    player_ui.tool == ui::PlayerTool::Rail &&
                    player_ui.active_option == ui::UiControlId::RailDepot;
                const bool rail_station_active = player_ui.category == ui::BuildCategory::Rail &&
                    player_ui.tool == ui::PlayerTool::Rail &&
                    (player_ui.active_option == ui::UiControlId::RailStation ||
                        player_ui.active_option == ui::UiControlId::RailStationSurface ||
                        player_ui.active_option == ui::UiControlId::RailStationElevated ||
                        player_ui.active_option == ui::UiControlId::RailStationUnderground ||
                        player_ui.active_option == ui::UiControlId::RailStationLocal ||
                        player_ui.active_option == ui::UiControlId::RailStationCentral || player_ui.active_option == ui::UiControlId::RailStationIsland);
                const auto rail_active_elevation = rail_selected_elevation;
                if (rail_track_active && rail_snap_enabled && !rail_upgrade_mode) {
                    const auto snap_elevation = rail_active_elevation;
                    const double station_port_snap_radius = std::clamp(camera.world_height * 0.009,
                        rail_station_port_snap_minimum_radius, rail_station_port_snap_maximum_radius);
                    // A station throat is a small target at close zoom. Prefer
                    // its real topology port over a visually adjacent free end
                    // so a rail that looks connected cannot silently be built
                    // as a disconnected near miss. Ordinary rail nodes retain
                    // a camera-scaled magnetic radius below. The old 3 m cap
                    // was smaller than a track-pair footprint and made Snap
                    // appear broken from normal city-view zoom levels.
                    rail_cursor_snap = rail_network.find_snap_target({cursor.x, cursor.y,
                        station_port_snap_radius, snap_elevation, false,
                        true, false});
                    if (!rail_cursor_snap &&
                        (snap_elevation != rail::RailElevationMode::Underground || underground_view)) {
                        rail_cursor_snap = app::find_station_port_screen_snap(rail_network,
                            camera, window.width(), window.height(), window.mouse_x(), window.mouse_y(),
                            cursor.x, cursor.y, cursor_surface_elevation, snap_elevation);
                    }
                    if (!rail_cursor_snap) {
                        const double generic_snap_radius = std::clamp(camera.world_height * 0.012,
                            rail_track_count == 2U ? 2.8 : 1.5, 8.0);
                        rail_cursor_snap = rail_network.find_snap_target({cursor.x, cursor.y,
                            generic_snap_radius, snap_elevation, true, false, false});
                    }
                    if (!rail_cursor_snap && rail_smooth_grade) {
                        // Prefer the selected layer, then connect grades to a
                        // real port or track in any of the remaining layers.
                        for (const auto mode : {rail::RailElevationMode::Surface,
                                rail::RailElevationMode::Elevated, rail::RailElevationMode::Underground,
                                rail::RailElevationMode::Bridge}) {
                            if (mode == snap_elevation) continue;
                            const auto candidate = rail_network.find_snap_target({cursor.x, cursor.y,
                                station_port_snap_radius, mode, true, true, false});
                            if (candidate && (!rail_cursor_snap || candidate->distance < rail_cursor_snap->distance))
                                rail_cursor_snap = candidate;
                            if (!rail_cursor_snap &&
                                (mode != rail::RailElevationMode::Underground || underground_view)) {
                                rail_cursor_snap = app::find_station_port_screen_snap(rail_network,
                                    camera, window.width(), window.height(), window.mouse_x(), window.mouse_y(),
                                    cursor.x, cursor.y, cursor_surface_elevation, mode);
                            }
                        }
                    }
                    if (rail_cursor_snap) {
                        rail_cursor = {rail_cursor_snap->x, rail_cursor_snap->z};
                    }
                }
                if (rail_track_active && rail_pending_start) {
                    // These values describe the current cursor proposal, not
                    // the construction gesture as a whole. Reset them before
                    // sampling so a prior station-port pair or invalid reason
                    // cannot leak into a later free/node endpoint preview.
                    rail_current_paired_path.clear();
                    rail_current_bundle_branch = false;
                    rail_current_path_auto_curve = false;
                    rail_current_path_valid = true;
                    rail_current_endpoint_alignment_valid = true;
                    rail_current_path_has_paired_path = false;
                    rail_current_path_crossover = false;
                    rail_current_path_reason = "Ready";
                    const auto endpoint_tangent = [&](const RailWorldPoint& endpoint,
                        const std::optional<rail::RailSnapTarget>& snap,
                        const std::array<double, 2U>& chord_direction)
                        -> std::optional<std::array<double, 2U>> {
                        if (!snap || snap->kind == rail::RailSnapKind::None) return std::nullopt;
                        std::array<double, 2U> selected{};
                        bool found = false;
                        if (snap->kind == rail::RailSnapKind::StationPort) {
                            // Use the same authored/derived heading as the
                            // station ports. A rotated station still snaps to
                            // its real node, but a fixed east-west tangent
                            // wrongly rejected its approach as SharpAngle.
                            selected = rail::station_port_construction_tangent(rail_network, *snap);
                            found = true;
                        } else if (snap->kind == rail::RailSnapKind::DepotPort) {
                            // Continue out of the authored depot throat. The
                            // connection follows placement rotation without
                            // ever feeding its angle back into the facility.
                            const auto depot = std::find_if(rail_network.depots().begin(),
                                rail_network.depots().end(), [snap](const auto& value) {
                                    return value.id == snap->depot_id;
                                });
                            if (depot != rail_network.depots().end()) {
                                selected = {std::cos(depot->heading_radians),
                                    std::sin(depot->heading_radians)};
                                found = true;
                            }
                        } else if (snap->kind == rail::RailSnapKind::EdgePoint) {
                            const auto edge = std::find_if(rail_network.edges().begin(),
                                rail_network.edges().end(), [snap](const auto& value) {
                                    return value.id == snap->edge_id;
                                });
                            if (edge != rail_network.edges().end() && edge->enabled &&
                                !edge->station_internal) {
                                const auto from = std::find_if(rail_network.nodes().begin(),
                                    rail_network.nodes().end(), [edge](const auto& node) {
                                        return node.id == edge->from;
                                    });
                                const auto to = std::find_if(rail_network.nodes().begin(),
                                    rail_network.nodes().end(), [edge](const auto& node) {
                                        return node.id == edge->to;
                                    });
                                if (from != rail_network.nodes().end() &&
                                    to != rail_network.nodes().end()) {
                                    const double length = std::hypot(to->x - from->x,
                                        to->z - from->z);
                                    if (length > 1.0e-8) {
                                        selected = {(to->x - from->x) / length,
                                            (to->z - from->z) / length};
                                        found = true;
                                    }
                                }
                            }
                        } else if (snap->kind == rail::RailSnapKind::Node) {
                            double best_alignment = -1.0;
                            rail::RailEdgeId best_edge = std::numeric_limits<rail::RailEdgeId>::max();
                            for (const auto& edge : rail_network.edges()) {
                                if (!edge.enabled || edge.elevation_mode != rail_active_elevation ||
                                    (edge.from != snap->node_id && edge.to != snap->node_id)) continue;
                                const auto other_id = edge.from == snap->node_id ? edge.to : edge.from;
                                const auto other = std::find_if(rail_network.nodes().begin(), rail_network.nodes().end(),
                                    [other_id](const auto& node) { return node.id == other_id; });
                                if (other == rail_network.nodes().end()) continue;
                                double dx = endpoint.x - other->x;
                                double dz = endpoint.y - other->z;
                                const double length = std::hypot(dx, dz);
                                if (length <= 1.0e-8) continue;
                                dx /= length;
                                dz /= length;
                                const double alignment = std::abs(dx * chord_direction[0] + dz * chord_direction[1]);
                                if (!found || alignment > best_alignment + 1.0e-9 ||
                                    (std::abs(alignment - best_alignment) <= 1.0e-9 && edge.id < best_edge)) {
                                    selected = {dx, dz};
                                    best_alignment = alignment;
                                    best_edge = edge.id;
                                    found = true;
                                }
                            }
                        }
                        if (!found) return std::nullopt;
                        if (selected[0] * chord_direction[0] + selected[1] * chord_direction[1] < 0.0) {
                            selected[0] = -selected[0];
                            selected[1] = -selected[1];
                        }
                        return selected;
                    };
                    const double dx = rail_cursor.x - rail_pending_start->x;
                    const double dz = rail_cursor.y - rail_pending_start->y;
                    const double direct_length = std::hypot(dx, dz);
                    if (rail_curve_mode && rail_pending_control) {
                        rail_current_path = rail_sample_quadratic(*rail_pending_start,
                            *rail_pending_control, rail_cursor);
                    } else {
                        rail_current_path = {*rail_pending_start, rail_cursor};
                        if (!rail_curve_mode && direct_length >= 4.0) {
                            const std::array<double, 2U> chord_direction{dx / direct_length, dz / direct_length};
                            const auto start_tangent = endpoint_tangent(*rail_pending_start,
                                rail_pending_start_snap, chord_direction);
                            const auto end_tangent = endpoint_tangent(rail_cursor,
                                rail_cursor_snap, chord_direction);
                            const auto tangent_is_modest = [&chord_direction](const auto& tangent) {
                                const double cosine = std::clamp(tangent[0] * chord_direction[0] +
                                    tangent[1] * chord_direction[1], -1.0, 1.0);
                                return std::acos(cosine) * 180.0 / 3.14159265358979323846 <=
                                    rail_auto_curve_maximum_angle_degrees;
                            };
                            const bool start_angle_valid = !start_tangent || tangent_is_modest(*start_tangent);
                            const bool end_angle_valid = !end_tangent || tangent_is_modest(*end_tangent);
                            if (start_angle_valid && end_angle_valid &&
                                (start_tangent || end_tangent)) {
                                const double handle = std::clamp(direct_length * 0.34, 1.2, 24.0);
                                const auto start_direction = start_tangent.value_or(chord_direction);
                                const auto end_direction = end_tangent.value_or(chord_direction);
                                rail_current_path = rail_sample_cubic(*rail_pending_start,
                                    {rail_pending_start->x + start_direction[0] * handle,
                                        rail_pending_start->y + start_direction[1] * handle},
                                    {rail_cursor.x - end_direction[0] * handle,
                                        rail_cursor.y - end_direction[1] * handle}, rail_cursor);
                                rail_current_path_auto_curve = true;
                            } else if (!start_angle_valid || !end_angle_valid) {
                                rail_current_endpoint_alignment_valid = false;
                            }
                        }
                    }
                    rail_current_path_valid = rail_path_has_constructible_segments(rail_current_path) &&
                        (construction_anarchy || rail_current_endpoint_alignment_valid);
                    if (!rail_path_has_constructible_segments(rail_current_path))
                        rail_current_path_reason = "TooShort";
                    else if (!construction_anarchy && !rail_current_endpoint_alignment_valid)
                        rail_current_path_reason = "SharpAngle";

                    const auto four_continuation = rail_track_count == 4U ?
                        rail_four_track_continuation(rail_current_path, rail_pending_start_snap) : std::nullopt;
                    if (rail_track_count == 4U && (rail_pending_start_snap || rail_cursor_snap) && !four_continuation) {
                        rail_current_path_valid = false;
                        rail_current_path_reason = "4線の接続は準備中";
                    }
                    const bool double_track = rail_track_count == 2U;
                    const auto merge_tapers = rail_merge_tapers();
                    const bool merge = merge_tapers[0] > 0.0 || merge_tapers[1] > 0.0;
                    if (merge && rail_tapered_path(rail_current_path, 0.0, merge_tapers[0], merge_tapers[1]).empty()) {
                        rail_current_path_valid = false;
                        rail_current_path_reason = "TooShort";
                    }
                    const auto is_station_port = [](const std::optional<rail::RailSnapTarget>& snap) {
                        return snap && snap->kind == rail::RailSnapKind::StationPort;
                    };
                    const bool start_station_port = is_station_port(rail_pending_start_snap);
                    const bool end_station_port = is_station_port(rail_cursor_snap);
                    const bool crossed_station_pair = start_station_port && end_station_port &&
                        rail_pending_start_snap->track_index != rail_cursor_snap->track_index;
                    if (double_track && rail_current_path_valid && crossed_station_pair) {
                        // Pairing unlike tracks would create an X crossing in
                        // the approach. Turnout/crossing topology is not part
                        // of this vertical slice, so reject it explicitly.
                        rail_current_path_valid = false;
                        rail_current_path_reason = "PairedPortTrackMismatch";
                    } else if (double_track && rail_current_path_valid &&
                        (rail_pending_start_snap || rail_cursor_snap)) {
                        const auto paired_start = rail_pending_start_snap ?
                            rail_network.parallel_track_target(*rail_pending_start_snap) :
                            std::optional<rail::RailSnapTarget>{};
                        const auto paired_end = rail_cursor_snap ?
                            rail_network.parallel_track_target(*rail_cursor_snap) :
                            std::optional<rail::RailSnapTarget>{};
                        if (!merge && ((rail_pending_start_snap && !paired_start) ||
                            (rail_cursor_snap && !paired_end))) {
                            // Double track is an explicit two-rail contract.
                            // Never turn it into one rail merely because the
                            // selected existing endpoint has no companion.
                            rail_current_path_valid = false;
                            rail_current_path_reason = "PairedTrackUnavailable";
                        } else if (!merge) {
                            const auto paired_start_point = paired_start ?
                                std::optional<RailWorldPoint>{{paired_start->x, paired_start->z}} :
                                std::optional<RailWorldPoint>{};
                            const auto paired_end_point = paired_end ?
                                std::optional<RailWorldPoint>{{paired_end->x, paired_end->z}} :
                                std::optional<RailWorldPoint>{};
                            const bool generic_start = rail_pending_start_snap &&
                                !start_station_port;
                            const bool generic_end = rail_cursor_snap && !end_station_port;
                            if (generic_start && generic_end && paired_start && paired_end) {
                                const double start_dx = paired_start->x - rail_pending_start_snap->x;
                                const double start_dz = paired_start->z - rail_pending_start_snap->z;
                                const double end_dx = paired_end->x - rail_cursor_snap->x;
                                const double end_dz = paired_end->z - rail_cursor_snap->z;
                                rail_current_path_crossover = start_dx * end_dx + start_dz * end_dz < 0.0 &&
                                    rail_path_length(rail_current_path) <= 24.0;
                            }
                            if (rail_current_path_crossover) {
                                // A turnout between the two members of one
                                // existing pair is physically one diagonal.
                                // The two main tracks remain untouched.
                                rail_current_path_reason = "Crossover";
                            } else {
                                std::vector<RailWorldPoint> branch_first, branch_second;
                                rail_current_bundle_branch = rail_bundle_branch_paths(rail_current_path, branch_first, branch_second);
                                if (rail_current_bundle_branch) {
                                    rail_current_path = std::move(branch_first);
                                    rail_current_paired_path = std::move(branch_second);
                                } else {
                                    rail_current_paired_path = rail_paired_station_path(rail_current_path,
                                        paired_start_point, paired_end_point);
                                }
                                if (!rail_path_has_constructible_segments(rail_current_path) ||
                                    !rail_path_has_constructible_segments(rail_current_paired_path)) {
                                    rail_current_path_valid = false;
                                    rail_current_path_reason = "PairedPathInvalid";
                                } else {
                                    rail_current_path_has_paired_path = true;
                                }
                            }
                        }
                    }
                    if (merge && rail_pending_start) {
                        rail_current_path = rail::sample_vertical_alignment_path<RailWorldPoint>(rail_current_path);
                        if (rail_tapered_path(rail_current_path, 0.0, merge_tapers[0], merge_tapers[1]).empty()) {
                            rail_current_path_valid = false;
                            rail_current_path_reason = "TooShort";
                        }
                    }
                    if (!construction_anarchy && rail_current_path_valid) {
                        double minimum_radius = rail_path_minimum_curve_radius(rail_current_path);
                        if (double_track && rail_current_path_has_paired_path) {
                            minimum_radius = std::min(minimum_radius,
                                rail_path_minimum_curve_radius(rail_current_paired_path));
                        } else if (double_track && !rail_current_path_crossover) {
                            const auto first = rail_tapered_path(rail_current_path, -2.2, merge_tapers[0], merge_tapers[1]);
                            const auto second = rail_tapered_path(rail_current_path, 2.2, merge_tapers[0], merge_tapers[1]);
                            minimum_radius = std::min({minimum_radius,
                                rail_path_minimum_curve_radius(first),
                                rail_path_minimum_curve_radius(second)});
                        }
                        if (rail_track_count == 4U) {
                            if (four_continuation) {
                                minimum_radius = std::numeric_limits<double>::infinity();
                                if (four_continuation->paths.size() != 4U) minimum_radius = 0.0;
                                for (const auto& lane : four_continuation->paths)
                                    minimum_radius = std::min(minimum_radius, rail_path_minimum_curve_radius(lane));
                            } else {
                                minimum_radius = std::min(minimum_radius, rail_path_minimum_curve_radius(rail_current_path) - 6.6);
                                for (const double offset : {-6.6, -2.2, 2.2, 6.6}) {
                                    const auto lane = rail_offset_path(rail_current_path, offset);
                                    minimum_radius = std::min(minimum_radius, rail_path_minimum_curve_radius(lane));
                                    for (std::size_t i = 1U; i < lane.size(); ++i) {
                                        const double centre_dx = rail_current_path[i].x - rail_current_path[i-1U].x;
                                        const double centre_dz = rail_current_path[i].y - rail_current_path[i-1U].y;
                                        if ((lane[i].x-lane[i-1U].x)*centre_dx + (lane[i].y-lane[i-1U].y)*centre_dz <= 0.0)
                                            minimum_radius = 0.0;
                                    }
                                }
                            }
                        }
                        if (minimum_radius < rail::rail_minimum_curve_radius_metres) {
                            rail_current_path_valid = false;
                            rail_current_path_reason = "CurveTooTight";
                        }
                    }
                    if (rail_pending_start && !merge && !rail_current_bundle_branch && !four_continuation && (((double_track || rail_track_count == 4U) && !rail_current_path_has_paired_path && !rail_current_path_crossover) ||
                        (rail_smooth_grade && !rail_alignment_heights(rail_current_path).empty()))) {
                        const auto paired_start_before_sampling = rail_current_paired_path.empty() ?
                            std::optional<RailWorldPoint>{} : std::optional<RailWorldPoint>{rail_current_paired_path.front()};
                        const auto paired_end_before_sampling = rail_current_paired_path.empty() ?
                            std::optional<RailWorldPoint>{} : std::optional<RailWorldPoint>{rail_current_paired_path.back()};
                        rail_current_path=rail::sample_vertical_alignment_path<RailWorldPoint>(rail_current_path);
                        if (paired_start_before_sampling && paired_end_before_sampling)
                            rail_current_paired_path = rail_paired_station_path(rail_current_path,
                                paired_start_before_sampling, paired_end_before_sampling);
                    }
                    if (!construction_anarchy && rail_current_path_valid) {
                        // Use the same physical track offsets as commit so
                        // the outer cutting of double track is protected too.
                        const bool offset_pair = (double_track || rail_track_count == 4U) &&
                            (!rail_current_path_has_paired_path || rail_current_bundle_branch) && !rail_current_path_crossover;
                        std::vector<rail::RailTrackPlacementRequest> pair_requests;
                        std::vector<RailWorldPoint> branch_centre;
                        if (rail_current_bundle_branch && rail_current_path.size() == rail_current_paired_path.size())
                            for (std::size_t i = 0; i < rail_current_path.size(); ++i)
                                branch_centre.push_back({(rail_current_path[i].x + rail_current_paired_path[i].x)*0.5,
                                    (rail_current_path[i].y + rail_current_paired_path[i].y)*0.5});
                        const auto sampled_continuation = rail_track_count == 4U ?
                            rail_four_track_continuation(rail_current_path, rail_pending_start_snap) : std::nullopt;
                        const bool pair_valid = !offset_pair || (sampled_continuation ?
                            rail_four_track_continuation_requests(*sampled_continuation, pair_requests) : rail_current_bundle_branch ?
                            rail_shared_pair_requests(branch_centre, pair_requests, rail_current_path, rail_current_paired_path) :
                            rail_shared_pair_requests(rail_current_path, pair_requests, {}, {}, rail_track_count, merge_tapers[0], merge_tapers[1]));
                        if (rail_track_count == 4U && pair_valid && rail_four_track_connects_existing(pair_requests, sampled_continuation ? std::span<const rail::RailAllowedConnection>{sampled_continuation->allowed_connections} : std::span<const rail::RailAllowedConnection>{})) {
                            rail_current_path_valid = false;
                            rail_current_path_reason = "4線の接続は準備中";
                        }
                        if (!pair_valid) {
                            rail_current_path_valid = false;
                            rail_current_path_reason = "InvalidLocation";
                        }
                        const bool primary_occupied = offset_pair ?
                            (pair_valid && rail_requests_occupied(pair_requests)) :
                            rail_occupied_alignment(rail_current_path);
                        const bool paired_occupied = rail_current_path_has_paired_path && !rail_current_bundle_branch &&
                            rail_occupied_alignment(rail_current_paired_path);
                        if (primary_occupied || paired_occupied) {
                            rail_current_path_valid = false;
                            rail_current_path_reason = "BuildingOccupied";
                        }
                    }
                }
                if (terrain_tool_mode != TerrainToolMode::None) {
                    const auto operation = terrain_tool_mode == TerrainToolMode::Lower ?
                        terrain::TerrainEditOperation::Lower :
                        terrain_tool_mode == TerrainToolMode::Level ? terrain::TerrainEditOperation::Level :
                        terrain_tool_mode == TerrainToolMode::Smooth ? terrain::TerrainEditOperation::Smooth :
                        terrain_tool_mode == TerrainToolMode::Slope ? terrain::TerrainEditOperation::Slope :
                        terrain::TerrainEditOperation::Raise;
                    const auto start = terrain_slope_start.value_or(cursor);
                    const auto start_height = terrain_slope_start ? terrain_slope_start_height : cursor_surface_elevation;
                    const auto target_height = terrain_tool_mode == TerrainToolMode::Level ?
                        terrain_level_height.value_or(cursor_surface_elevation) : start_height;
                    terrain::TerrainBrush next_brush{operation, start.x, start.y,
                        terrain_brush_radius, terrain_brush_strength, target_height,
                        terrain_brush_falloff, cursor.x, cursor.y, cursor_surface_elevation};
                    const bool moved = !(next_brush == current_terrain_brush);
                    current_terrain_brush = next_brush;
                    terrain_brush_preview = terrain_brush_preview_cache.evaluate(
                        terrain_heightfield, current_terrain_brush);
                    if (moved) preview_upload_required = true;
                } else {
                    terrain_brush_preview = {};
                }
                bool zoning_pointer_moved = false;
                if (zoning_view && zoning_mode && zoning_tool.active()) {
                    const auto hover_x = static_cast<std::int64_t>(std::floor(cursor.x * 4.0));
                    const auto hover_z = static_cast<std::int64_t>(std::floor(cursor.y * 4.0));
                    if (hover_x != zoning_hover_cell_x || hover_z != zoning_hover_cell_z) {
                        zoning_hover_cell_x = hover_x;
                        zoning_hover_cell_z = hover_z;
                        zoning_pointer_moved = true;
                        preview_upload_required = true;
                    }
                }
                const auto previous_preview = road_tool.preview_request();
                road_tool.move(cursor);
                if (road_tool.placing()) apply_road_height_profile(cursor,
                    cursor_on_road_surface ? std::optional<double>{cursor_surface_elevation} : std::nullopt,
                    cursor_on_elevated_surface);
                if (zoning_tool.active() && zoning_pointer_moved) {
                    zoning_tool.move(cursor.x, cursor.y);
                    const auto& grid = ensure_visible_zoning_grid();
                    if (zoning_tool_grid_revision != visible_zoning_grid.revision()) {
                        zoning_tool.set_existing_zones(zoning.designations());
                        zoning_tool.set_grid_cells(grid);
                        zoning_tool_grid_revision = visible_zoning_grid.revision();
                    }
                    preview_upload_required = true;
                }
                civic_placement_preview = {};
                if (civic_placement_mode && !direct_building_selection.empty()) {
                    civic_placement_preview = direct_building_preview(direct_building_selection,
                        cursor.x, cursor.y, civic_placement_rotation);
                    preview_upload_required = true;
                } else if (civic_placement_mode) {
                    civic_obstacles = placement_obstacles();
                    const auto [width, depth] = civic_facility_dimensions(civic_service, civic_archetype);
                    const bool civic_capture = !ui_icon_capture_path.empty() &&
                        is_civic_visual_capture_mode(ui_icon_capture_mode);
                    const auto preview_x = civic_capture ? 0.0 : cursor.x;
                    const auto preview_z = civic_capture ? 15.0 : cursor.y;
                    placement::PlacementRequest request{
                        preview_x, preview_z, civic_placement_rotation, width, depth,
                        scaled_construction_cost(civic_preview_cost),
                        civic_facility_base_upkeep(civic_service) * civic::civic_archetype_multiplier(civic_archetype) *
                            game_session.difficulty_config().maintenance_cost_multiplier,
                        civic_facility_capacity * civic::civic_archetype_multiplier(civic_archetype),
                        0.85, 3.0, true, true, true};
                    request.face_road = !civic_capture;
                    // Civic meshes retain their historic local -Z frontage,
                    // including the orientation of existing saved facilities.
                    if (request.face_road) request.rotation += 3.14159265358979323846;
                    civic_placement_preview = placement::solve(request, road_source, civic_obstacles,
                        construction_anarchy ? placement::PlacementRules{false, false} :
                            placement::PlacementRules{});
                    if (civic_placement_preview.valid && !construction_anarchy &&
                        footprint_intersects_surface_road(road_source,
                            {civic_placement_preview.footprint.x,
                                civic_placement_preview.footprint.z,
                                civic_placement_preview.footprint.width,
                                civic_placement_preview.footprint.depth,
                                civic_placement_preview.footprint.rotation})) {
                        civic_placement_preview.valid = false;
                        civic_placement_preview.failure = placement::PlacementFailure::InfrastructureConflict;
                        civic_placement_preview.reason = "RoadOccupied";
                    }
                    if (civic_placement_preview.valid && !construction_anarchy &&
                        footprint_intersects_surface_rail(rail_network,
                            {civic_placement_preview.footprint.x,
                                civic_placement_preview.footprint.z,
                                civic_placement_preview.footprint.width,
                                civic_placement_preview.footprint.depth,
                                civic_placement_preview.footprint.rotation})) {
                        civic_placement_preview.valid = false;
                        civic_placement_preview.failure = placement::PlacementFailure::InfrastructureConflict;
                        civic_placement_preview.reason = "RailOccupied";
                    }
                    if (civic_placement_preview.valid && !construction_anarchy &&
                        !terrain_supports_parcel_facility(terrain_heightfield,
                            {civic_placement_preview.footprint.x,
                                civic_placement_preview.footprint.z,
                                civic_placement_preview.footprint.width,
                                civic_placement_preview.footprint.depth,
                                civic_placement_preview.footprint.rotation})) {
                        civic_placement_preview.valid = false;
                        civic_placement_preview.failure = placement::PlacementFailure::InvalidLocation;
                        civic_placement_preview.reason = "TerrainUneven";
                    }
                    if (civic_placement_preview.valid &&
                        scaled_construction_cost(civic_preview_cost) >
                            visual_finance.available_construction_cash() + 1.0e-6) {
                        civic_placement_preview.valid = false;
                        civic_placement_preview.failure = placement::PlacementFailure::InsufficientFunds;
                        civic_placement_preview.reason = "InsufficientFunds";
                    }
                    preview_upload_required = true;
                }
                utility_facility_preview = {};
                if (prop_mode || prop_remove) {
                    prop_remove_target = world::nearest_prop(placed_props, cursor.x, cursor.y);
                    prop_preview = {1, prop_mode.value_or(world::PropKind::Bench), cursor.x, cursor.y, prop_rotation};
                    prop_ground = static_cast<float>(terrain_heightfield.sample_render_height(cursor.x, cursor.y)) + .12F;
                    prop_candidates = prop_row_mode && prop_row_start ? world::plan_prop_row(
                        prop_preview.kind, prop_row_start->x, prop_row_start->y,
                        cursor.x, cursor.y, prop_spacing, prop_rotation, prop_align_row) :
                        std::vector<world::PlacedProp>{prop_preview};
                    const auto valid_candidate = [&](const world::PlacedProp& candidate) {
                    if (!world::valid_prop(candidate) ||
                        world::nearest_prop(placed_props, candidate.x, candidate.z, .35) ||
                        terrain_heightfield.sample_render_height(candidate.x,candidate.z) <=
                            terrain_heightfield.config().water_level) return false;
                    const auto prop_size=world::prop_footprint(candidate.kind);
                    const building::ParcelFootprint prop_site{candidate.x,candidate.z,
                        prop_size[0],prop_size[1],candidate.rotation};
                    if (app::placed_area_overlaps_site(prop_site, placed_areas)) return false;
                    for(const auto& facility:regional_transport.state().facilities)
                        if(building::parcel_footprints_overlap(prop_site,
                            transport::regional_transport_footprint(facility))) return false;
                    const auto grounding = graphics::sample_building_grounding(&terrain_heightfield,
                        candidate.x, candidate.z, candidate.rotation, prop_size[0], prop_size[1]);
                    if (!grounding.valid || grounding.footprint_slope > .25) return false;
                    if(candidate.kind>=world::PropKind::Driftwood) {
                        const double c=std::cos(candidate.rotation),s=std::sin(candidate.rotation);
                        for(double dx:{-.5,.5}) for(double dz:{-.5,.5}) {
                            const double x=candidate.x+dx*prop_size[0]*c-dz*prop_size[1]*s;
                            const double z=candidate.z+dx*prop_size[0]*s+dz*prop_size[1]*c;
                            if(terrain_heightfield.sample_render_height(x,z)<=terrain_heightfield.config().water_level)
                                return false;
                        }
                    }
                    // Allow sidewalk/backyard decoration, but not inside an
                    // authored building body. The lot itself is not an obstacle.
                    for (const auto& building : parcel_buildings.buildings()) {
                        if (building.lifecycle == building::BuildingLifecycleState::Demolished) continue;
                        const auto* parcel = std::as_const(parcel_buildings).find(building.parcel);
                        const auto* binding = parcel_buildings.asset_binding(building.id);
                        if (!parcel) continue;
                        const auto presentation = graphics::resolve_presentation_binding(growable_building_catalog, building, *parcel, binding, graphics::generated_buildings_only());
                        if (!presentation) continue;
                        binding = &*presentation;
                        const auto* doc = growable_building_catalog.resolve(binding->revision);
                        if (!doc) continue;
                        const auto scale = std::max(.05, std::min({static_cast<double>(binding->scale),
                            parcel->footprint.width/std::max(.01F,doc->growable.footprint_width),
                            parcel->footprint.depth/std::max(.01F,doc->growable.footprint_depth)}));
                        const auto fitted=building::fitted_building_occupancy_footprint(parcel->footprint,
                            doc->growable.footprint_width,doc->growable.footprint_depth,
                            static_cast<float>(scale),binding->offset_x,binding->offset_z);
                        const auto dx=candidate.x-fitted.center_x, dz=candidate.z-fitted.center_z;
                        const auto c=std::cos(fitted.rotation), s=std::sin(fitted.rotation);
                        const double prop_clearance=candidate.kind>=world::PropKind::Driftwood ?
                            std::hypot(prop_size[0],prop_size[1])*.5 : .3;
                        if (std::abs(dx*c+dz*s) < doc->growable.footprint_width*scale*.5+prop_clearance &&
                            std::abs(-dx*s+dz*c) < doc->growable.footprint_depth*scale*.5+prop_clearance) {
                            return false;
                        }
                    }
                    return true;
                    };
                    prop_preview_valid = !cursor_on_elevated_surface && !prop_candidates.empty() &&
                        placed_props.size()+prop_candidates.size() <= world::maximum_placed_props &&
                        std::all_of(prop_candidates.begin(),prop_candidates.end(),valid_candidate);
                    preview_upload_required = true;
                }
                if (utility_facility_mode) {
                    const auto facility_spec =
                        utility_facility_gameplay_spec(*utility_facility_mode);
                    civic_obstacles = placement_obstacles();
                    const auto [width, depth] = utility_facility_dimensions(*utility_facility_mode);
                    const bool utility_capture = !ui_icon_capture_path.empty() &&
                        is_utility_visual_capture_mode(ui_icon_capture_mode);
                    const auto preview_x = utility_capture ? 0.0 : cursor.x;
                    const auto preview_z = utility_capture ? 20.0 : cursor.y;
                    placement::PlacementRequest request{};
                    request.x = preview_x;
                    request.z = preview_z;
                    request.rotation = utility_facility_rotation;
                    request.width = width;
                    request.depth = depth;
                    request.construction_cost = scaled_construction_cost(
                        facility_spec.construction_cost);
                    request.upkeep_cost = facility_spec.upkeep *
                        game_session.difficulty_config().maintenance_cost_multiplier;
                    request.capacity = facility_spec.capacity;
                    request.service_coverage = 0.85;
                    request.road_connection_radius = 3.0;
                    request.align_to_road = utility_facility_angle_snap_enabled;
                    request.require_road_connection = true;
                    request.snap_to_road = utility_facility_position_snap_enabled;
                    request.face_road = !utility_capture;
                    const auto water_site=water::facility_site(*utility_facility_mode,request.x,request.z,width,depth,
                        request.rotation,terrain_heightfield,hydrology.snapshot());
                    if(water::shore_facility(*utility_facility_mode) || water::ground_facility(*utility_facility_mode)) {
                        request.rotation=water_site.rotation;request.align_to_road=false;request.snap_to_road=false;
                        request.require_road_connection=false;
                    }
                    utility_facility_preview = placement::solve(request, road_source, civic_obstacles,
                        construction_anarchy ? placement::PlacementRules{false, false} :
                            placement::PlacementRules{});
                    if(!water_site.valid && !utility_capture) {
                        utility_facility_preview.valid=false;utility_facility_preview.failure=placement::PlacementFailure::InvalidLocation;
                        utility_facility_preview.reason=water_site.reason;
                    }
                    if (utility_facility_preview.valid && !construction_anarchy &&
                        footprint_intersects_surface_road(road_source,
                            {utility_facility_preview.footprint.x,
                                utility_facility_preview.footprint.z,
                                utility_facility_preview.footprint.width,
                                utility_facility_preview.footprint.depth,
                                utility_facility_preview.footprint.rotation})) {
                        utility_facility_preview.valid = false;
                        utility_facility_preview.failure = placement::PlacementFailure::InfrastructureConflict;
                        utility_facility_preview.reason = "RoadOccupied";
                    }
                    if (utility_facility_preview.valid && !construction_anarchy &&
                        footprint_intersects_surface_rail(rail_network,
                            {utility_facility_preview.footprint.x,
                                utility_facility_preview.footprint.z,
                                utility_facility_preview.footprint.width,
                                utility_facility_preview.footprint.depth,
                                utility_facility_preview.footprint.rotation})) {
                        utility_facility_preview.valid = false;
                        utility_facility_preview.failure = placement::PlacementFailure::InfrastructureConflict;
                        utility_facility_preview.reason = "RailOccupied";
                    }
                    if (utility_facility_preview.valid && !construction_anarchy &&
                        !utility_facility_ground_supported(*utility_facility_mode,
                            utility_facility_preview.footprint.x, utility_facility_preview.footprint.z,
                            utility_facility_preview.footprint.rotation, terrain_heightfield)) {
                        utility_facility_preview.valid = false;
                        utility_facility_preview.failure = placement::PlacementFailure::InvalidLocation;
                        utility_facility_preview.reason = "TerrainUneven";
                    }
                    const auto utility_total_cost = scaled_construction_cost(facility_spec.construction_cost);
                    const auto utility_subsidy = ui::facility_capital_subsidy(
                        utility_total_cost, *utility_facility_mode, visual_finance.capital_subsidy_enabled());
                    if (utility_facility_preview.valid &&
                        utility_total_cost - utility_subsidy >
                            visual_finance.available_construction_cash() + 1.0e-6) {
                        utility_facility_preview.valid = false;
                        utility_facility_preview.failure = placement::PlacementFailure::InsufficientFunds;
                        utility_facility_preview.reason = "InsufficientFunds";
                    }
                    preview_upload_required = true;
                }
                refresh_rail_facility_placement(rail_station_active, rail_depot_active);
                if (road_tool.placing() && !(previous_preview == road_tool.preview_request()))
                    preview_upload_required = true;
                if (!road_tool.placing()) {
                    road_preview_mesh_key.reset();
                    road_preview_observed_road_stamp = std::numeric_limits<std::uint64_t>::max();
                    road_preview_observed_terrain_revision = std::numeric_limits<std::uint64_t>::max();
                    road_preview_observed_building_revision.reset();
                    road_preview_observed_regional_revision = std::numeric_limits<std::uint64_t>::max();
                    road_preview_observed_area_revision = std::numeric_limits<std::uint64_t>::max();
                }
                if (!road_upgrade_mode && (road_pointer_active != uploaded_road_cursor_active ||
                    (road_pointer_active &&
                        (cursor.x != uploaded_road_cursor.x || cursor.y != uploaded_road_cursor.y ||
                         cursor_surface_elevation != uploaded_road_cursor_elevation ||
                         cursor_on_road_surface != uploaded_road_cursor_on_surface)))) {
                    preview_upload_required = true;
                    uploaded_road_cursor = cursor;
                    uploaded_road_cursor_elevation = cursor_surface_elevation;
                    uploaded_road_cursor_active = road_pointer_active;
                    uploaded_road_cursor_on_surface = cursor_on_road_surface;
                }
                const auto rail_track_option = player_ui.active_option == ui::UiControlId::RailTrack ||
                    player_ui.active_option == ui::UiControlId::RailTrackSingle ||
                    player_ui.active_option == ui::UiControlId::RailTrackDouble ||
                    player_ui.active_option == ui::UiControlId::RailTrackElevated ||
                    player_ui.active_option == ui::UiControlId::RailTrackUnderground;
                const bool rail_preview_active = game_active &&
                    player_ui.screen == ui::UiScreen::City &&
                    player_ui.category == ui::BuildCategory::Rail &&
                    player_ui.tool == ui::PlayerTool::Rail &&
                    ((rail_track_option && rail_pending_start.has_value()) ||
                      ((player_ui.active_option == ui::UiControlId::RailService ||
                        player_ui.active_option == ui::UiControlId::RailServiceRapid) &&
                       rail_line_builder.active()));
                if (rail_preview_active != uploaded_rail_preview_active ||
                    (rail_preview_active && (rail_cursor.x != uploaded_rail_preview_cursor.x ||
                        rail_cursor.y != uploaded_rail_preview_cursor.y))) {
                    uploaded_rail_preview_active = rail_preview_active;
                    uploaded_rail_preview_cursor = rail_cursor;
                    preview_upload_required = true;
                }
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                if (window.consume_key(VK_SNAPSHOT)) arm_ui_screenshot();
#endif
                for (std::size_t digit = 0U; digit < ui::simulation_speed_digit_presets.size(); ++digit) {
                    const auto top_row_key = static_cast<std::uint8_t>('0' + digit);
                    const auto numpad_key = static_cast<std::uint8_t>(VK_NUMPAD0 + digit);
                    if (window.consume_key(top_row_key) || window.consume_key(numpad_key))
                        player_commands.enqueue(ui::SetSimulationSpeedCommand{
                            ui::simulation_speed_for_digit(digit)});
                }
                if (window.consume_key('V')) apply_ui_control(ui::UiControlId::TrainCabView);
                if (window.consume_key(VK_SPACE)) {
                    if (player_ui.speed == ui::SimulationSpeed::Paused) {
                        player_commands.enqueue(ui::SetSimulationSpeedCommand{pause_resume_speed});
                    } else {
                        pause_resume_speed = player_ui.speed;
                        player_commands.enqueue(ui::SetSimulationSpeedCommand{ui::SimulationSpeed::Paused});
                    }
                }
                if (window.consume_key('O')) { road_tool.toggle_one_way(); preview_upload_required = true; }
                if (window.consume_key('G')) { road_tool.toggle_grade(); preview_upload_required = true; }
                if (window.consume_key('C')) { road_tool.toggle_mode(); preview_upload_required = true; }
                const auto set_network_height = [&](double height) {
                    if (rail_track_active) {
                        rail_target_height = std::clamp(height, -12.0, 30.0);
                        rail_smooth_grade = true;
                        rail_selected_elevation = rail_target_height < 0.0 ? rail::RailElevationMode::Underground :
                            rail_target_height > 0.0 ? rail::RailElevationMode::Elevated : rail::RailElevationMode::Surface;
                    } else road_height_offset = std::clamp(height, -12.0, 30.0);
                    preview_upload_required = true;
                };
                if (window.consume_key('B')) set_network_height(6.0);
                if (window.consume_key('T')) set_network_height(rail_track_active ? -6.0 : -3.0);
                if (window.consume_key('N')) set_network_height(0.0);
                if (window.consume_key(VK_OEM_4))
                    set_network_height((rail_track_active ? rail_target_height : road_height_offset) + 1.0);
                if (window.consume_key(VK_OEM_6))
                    set_network_height((rail_track_active ? rail_target_height : road_height_offset) - 1.0);
                if (window.consume_key('A')) { road_tool.toggle_angle_snap(); preview_upload_required = true; }
                if (window.consume_key('L')) { road_tool.toggle_length_snap(); preview_upload_required = true; }
                if (window.consume_key('X')) { road_tool.toggle_grid_snap(); preview_upload_required = true; }
                if (window.consume_key('P')) { road_tool.toggle_parallel(); preview_upload_required = true; }
                if (window.consume_key(VK_TAB) &&
                    (civic_placement_mode || utility_facility_mode ||
                        rail_station_active || rail_depot_active)) {
                    if (utility_facility_mode)
                        utility_facility_rotation += 3.14159265358979323846 * 0.5;
                    else if (rail_station_active || rail_depot_active)
                        rail_placement_rotation += 3.14159265358979323846 * 0.5;
                    else
                        civic_placement_rotation += 3.14159265358979323846 * 0.5;
                    preview_upload_required = true;
                }
                update_network_upgrade(cursor, false, cursor_road_segment);
                const auto previous_road_preview_valid = road_preview_state.valid;
                road_preview_state = {};
                road_grid_preview_states.clear();
                road_grid_preview_requests.clear();
                road_preview_cost = 0.0;
                road_preview_funds_ok = true;
                if (road_tool.placing()) {
                    if (road_tool.mode() == transport::RoadToolMode::Grid &&
                        road_tool.grid_width_locked()) {
                        const auto layout = road_tool.grid_layout();
                        if (layout.valid) {
                            std::vector<transport::RoadPlacementRequest> configured;
                            configured.reserve(layout.roads.size());
                            for (const auto& request : layout.roads)
                                configured.push_back(configure_road_request(request));
                            auto evaluated = evaluate_build_road_grid(configured);
                            road_grid_preview_states = std::move(evaluated.previews);
                            road_grid_preview_requests = std::move(evaluated.requests);
                            road_preview_cost = evaluated.cost;
                            if (!road_grid_preview_states.empty())
                                road_preview_state = road_grid_preview_states.front();
                            road_preview_state.valid = evaluated.valid;
                            road_preview_state.reason = evaluated.reason;
                            road_preview_state.distance = layout.width + layout.depth;
                        } else {
                            road_preview_state.valid = false;
                            road_preview_state.reason = layout.error;
                        }
                    } else {
                        auto evaluated = evaluate_build_road(configure_road_request(road_tool.preview_request()),
                            nullptr, &road_preview_cache);
                        road_preview_state = std::move(evaluated.first);
                        road_preview_cost = evaluated.second;
                    }
                    if (road_tool.parallel() && road_tool.mode() != transport::RoadToolMode::Grid) {
                        const auto parallel = evaluate_build_road(configure_road_request(road_tool.parallel_request()),
                            nullptr, &parallel_road_preview_cache);
                        road_preview_cost += parallel.second;
                        if (!parallel.first.valid && road_preview_state.valid) {
                            road_preview_state.valid = false;
                            road_preview_state.reason = parallel.first.reason;
                            road_preview_state.edit.failure = parallel.first.edit.failure;
                        }
                    }
                    road_preview_funds_ok = road_preview_cost <= visual_finance.available_construction_cash() + 1.0e-6;
                    if (!road_preview_funds_ok) {
                        road_preview_state.valid = false;
                        road_preview_state.reason = "InsufficientFunds";
                        road_preview_state.edit.failure = transport::RoadEditFailure::InsufficientFunds;
                    }
                    // A snapped endpoint can stay fixed while the city changes.
                    // Re-upload any changed result instead of retaining stale
                    // validity colours, junctions or terrain-following geometry.
                    const auto road_stamp = road_source.committed_change_stamp();
                    const auto terrain_revision = terrain_heightfield.render_revision();
                    const auto building_revision = parcel_buildings.spatial_revision();
                    const auto regional_revision = regional_transport.revision();
                    if (previous_road_preview_valid != road_preview_state.valid ||
                        road_preview_observed_road_stamp != road_stamp ||
                        road_preview_observed_terrain_revision != terrain_revision ||
                        !building_revision || road_preview_observed_building_revision != building_revision ||
                        road_preview_observed_regional_revision != regional_revision ||
                        road_preview_observed_area_revision != area_revision)
                        preview_upload_required = true;
                    road_preview_observed_road_stamp = road_stamp;
                    road_preview_observed_terrain_revision = terrain_revision;
                    road_preview_observed_building_revision = building_revision;
                    road_preview_observed_regional_revision = regional_revision;
                    road_preview_observed_area_revision = area_revision;
                }
                if (window.consume_key(VK_TAB)) { zoning_view = !zoning_view; preview_upload_required = true; }
                if (window.consume_key(VK_F1)) { housing_view = false; land_value_view = true; civic_view = false; civic_placement_mode = false; outcome_view = false; land_value_use = land_use::LandValueUse::Residential; zoning_view = false; preview_upload_required = true; }
                if (commercial_price_shortcut_pressed) { housing_view = false; land_value_view = true; civic_view = false; civic_placement_mode = false; outcome_view = false; land_value_use = land_use::LandValueUse::Commercial; zoning_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F3)) { housing_view = false; land_value_view = true; civic_view = false; outcome_view = false; civic_placement_mode = false; land_value_use = land_use::LandValueUse::Industrial; zoning_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F4)) { housing_view = false; land_value_view = true; civic_view = false; civic_placement_mode = false; outcome_view = false; land_value_use = land_use::LandValueUse::Mixed; zoning_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F6)) { housing_view = false; civic_view = true; civic_placement_mode = true; direct_building_selection.clear(); direct_building_visual_seed=0; direct_building_palette_preview=false; civic_preview_cost = civic_facility_cost; civic_archetype = civic::CivicFacilityArchetype::Standard; outcome_view = false; civic_service = civic::CivicServiceType::Police; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F7)) { housing_view = false; civic_view = true; civic_placement_mode = true; direct_building_selection.clear(); direct_building_visual_seed=0; direct_building_palette_preview=false; civic_preview_cost = civic_facility_cost; civic_archetype = civic::CivicFacilityArchetype::Standard; outcome_view = false; civic_service = civic::CivicServiceType::Healthcare; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F8)) { housing_view = false; civic_view = true; civic_placement_mode = true; direct_building_selection.clear(); direct_building_visual_seed=0; direct_building_palette_preview=false; civic_preview_cost = civic_facility_cost; civic_archetype = civic::CivicFacilityArchetype::Standard; outcome_view = false; civic_service = civic::CivicServiceType::Education; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F9)) { housing_view = false; outcome_view = true; outcome_health_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F10)) { housing_view = false; outcome_view = true; outcome_health_view = true; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (housing_price_shortcut_pressed) { housing_view = true; housing_view_mode = 0U; outcome_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F12)) { housing_view = true; housing_view_mode = 1U; outcome_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F13)) { housing_view = true; housing_view_mode = 2U; outcome_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F14)) { housing_view = true; housing_view_mode = 3U; outcome_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_INSERT)) {
                    development_view = !development_view;
                    if (development_view) {
                        property_view = false; migration_view = false; transport_view = false; goods_view = false;
                        housing_view = false; outcome_view = false; civic_view = false; civic_placement_mode = false;
                        zoning_view = false; land_value_view = false;
                    }
                    preview_upload_required = true;
                }
                if (window.consume_key(VK_SCROLL)) {
                    development_view = true;
                    development_view_mode = static_cast<std::uint8_t>((development_view_mode + 1U) % 7U);
                    property_view = false; migration_view = false; transport_view = false; goods_view = false;
                    housing_view = false; outcome_view = false; civic_view = false; civic_placement_mode = false;
                    zoning_view = false; land_value_view = false;
                    preview_upload_required = true;
                }
                if (window.consume_key(VK_F15)) { property_view = true; property_view_mode = 0U; housing_view = false; outcome_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F16)) { property_view = true; property_view_mode = 1U; housing_view = false; outcome_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F17)) { property_view = true; property_view_mode = 2U; housing_view = false; outcome_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F18)) { property_view = true; property_view_mode = 3U; housing_view = false; outcome_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F19)) { property_view = true; property_view_mode = 4U; housing_view = false; outcome_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F20)) { property_view = true; property_view_mode = 5U; housing_view = false; outcome_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F21)) { migration_view = true; migration_view_mode = 0U; property_view = false; housing_view = false; outcome_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F22)) { migration_view = true; migration_view_mode = 1U; property_view = false; housing_view = false; outcome_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F23)) { migration_view = true; migration_view_mode = 2U; property_view = false; housing_view = false; outcome_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_F24)) { migration_view = true; migration_view_mode = 3U; property_view = false; housing_view = false; outcome_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_PRIOR)) { transport_view = true; goods_view = false; transport_view_mode = 0U; migration_view = false; property_view = false; housing_view = false; outcome_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_NEXT)) { const bool was_transport_view = transport_view; transport_view = true; goods_view = false; transport_view_mode = was_transport_view ? static_cast<std::uint8_t>((transport_view_mode + 1U) % 7U) : 0U; migration_view = false; property_view = false; housing_view = false; outcome_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_HOME)) { goods_view = true; transport_view = false; goods_view_mode = 0U; migration_view = false; property_view = false; housing_view = false; outcome_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (window.consume_key(VK_END)) { const bool was_goods_view = goods_view; goods_view = true; transport_view = false; goods_view_mode = was_goods_view ? static_cast<std::uint8_t>((goods_view_mode + 1U) % 6U) : 0U; migration_view = false; property_view = false; housing_view = false; outcome_view = false; civic_view = false; civic_placement_mode = false; zoning_view = false; land_value_view = false; preview_upload_required = true; }
                if (land_value_view || civic_view || outcome_view || housing_view || zoning_view || migration_view || goods_view || transport_view || property_view) development_view = false;
                const bool control_down = window.key_down(VK_CONTROL) || window.key_down(VK_LCONTROL) ||
                    window.key_down(VK_RCONTROL);
                if (control_down && window.consume_key('Z')) {
                    if (terrain_tool_mode != TerrainToolMode::None && terrain_edit_history.can_undo()) {
                        const auto edit = terrain_edit_history.undo(terrain_heightfield);
                        if (edit.success) refresh_after_terrain_edit(edit);
                    } else {
                        (void)undo_infrastructure();
                    }
                }
                if (control_down && window.consume_key('Y')) {
                    if (terrain_tool_mode != TerrainToolMode::None && terrain_edit_history.can_redo()) {
                        const auto edit = terrain_edit_history.redo(terrain_heightfield);
                        if (edit.success) refresh_after_terrain_edit(edit);
                    } else {
                        (void)redo_infrastructure();
                    }
                }
                if (window.consume_key('U')) { utility_mode = UtilityMode::Water; pending_utility_node = 0U; pending_utility_segment = 0U; pending_utility_start.reset(); }
                if (window.consume_key('Y')) { utility_mode = UtilityMode::Sewage; pending_utility_node = 0U; pending_utility_segment = 0U; pending_utility_start.reset(); }
                if (window.consume_key('M')) { utility_mode = UtilityMode::Power; pending_utility_node = 0U; pending_utility_segment = 0U; pending_utility_start.reset(); }
                if (window.consume_key(VK_ESCAPE)) {
                    const auto previous_screen = player_ui.screen;
                    const bool closes_construction = previous_screen == ui::UiScreen::City &&
                        (train_selection.current().has_value() || player_ui.context_panel_open || player_ui.tool != ui::PlayerTool::Select ||
                            zoning_view || utility_facility_mode || civic_placement_mode ||
                            terrain_tool_mode != TerrainToolMode::None || regional_transport_tool>=0 || area_tool.active);
                    player_ui.cancel(); clear_player_views();
                    if (closes_construction) { player_ui.screen = ui::UiScreen::City; }
                    else if (previous_screen == ui::UiScreen::NewGameSetup) { player_ui.screen = ui::UiScreen::MainMenu; player_ui.speed = ui::SimulationSpeed::Paused; }
                    else if (previous_screen == ui::UiScreen::Settings) {
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                        if (web_ui_enabled) apply_ui_control(ui::UiControlId::SettingsBack);
                        else
#endif
                        player_ui.screen = game_active ? ui::UiScreen::PauseMenu : ui::UiScreen::MainMenu;
                    }
                    else if ((previous_screen == ui::UiScreen::City || previous_screen == ui::UiScreen::ExitMenu) && game_active) {
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                        if (web_ui_enabled) {
                            if (web_pause_menu_open) {
                                web_pause_menu_open = false;
                                player_ui.speed = pause_resume_speed;
                            } else {
                                if (player_ui.speed != ui::SimulationSpeed::Paused)
                                    pause_resume_speed = player_ui.speed;
                                player_ui.speed = ui::SimulationSpeed::Paused;
                                web_pause_menu_open = true;
                            }
                            player_ui.screen = ui::UiScreen::City;
                        } else
#endif
                        { player_ui.speed = ui::SimulationSpeed::Paused; player_ui.screen = ui::UiScreen::PauseMenu; }
                    }
                }
                if (window.consume_key('V')) {
                    const auto node = utility_node_at(cursor.x, cursor.y);
                    if (node != 0U && water_network.add_source({next_utility_record_id++, node, water::WaterSourceType::Reservoir, 250.0, 1.0}))
                        (void)visual_finance.record_capital_expenditure(
                            250.0 * visual_finance.config().capital_cost_per_civic_capacity,
                            "Debug civic facility");
                    core::log_format(core::LogLevel::Info, "Placed debug water source at utility node {}", node);
                    utility_mode = UtilityMode::Water; log_utility_service();
                }
                const auto diagnostic_city_action = app::consume_diagnostic_city_action(window, {
                    diagnostic_city_keys_requested,
                    game_session.achievements_eligible(),
                    game_active,
                    world_input_allowed,
                    player_ui.screen == ui::UiScreen::City,
                    player_ui.speed == ui::SimulationSpeed::Paused,
                    control_down,
                });
                if (diagnostic_city_action == app::DiagnosticCityAction::IgniteSelectedBuilding) {
                    const auto selection = world_selection.current();
                    if (selection.kind == ui::SelectionKind::Building &&
                        world_selection.validate(parcel_buildings, road_source,
                            rail_network)) {
                        if (parcel_buildings.ignite({selection.id,
                                selection.generation}, utility_tick)) {
                            notification_feed.push("Selected building caught fire",
                                ui::NotificationSeverity::Warning, utility_tick);
                            core::log_format(core::LogLevel::Info,
                                "Ignited selected building {} at tick {}",
                                selection.id, utility_tick);
                        } else {
                            notification_feed.push("Building is already burning or unavailable",
                                ui::NotificationSeverity::Info, utility_tick);
                        }
                    } else {
                        notification_feed.push("Inspect a building before pressing Shift+I",
                            ui::NotificationSeverity::Info, utility_tick);
                    }
                } else if (diagnostic_city_action == app::DiagnosticCityAction::PlacePowerGenerator) {
                    const auto node = utility_node_at(cursor.x, cursor.y);
                    if (node != 0U)
                        power_network.add_generator({next_utility_record_id++, node, power::PowerGeneratorType::Generic, 250.0, true});
                    core::log_format(core::LogLevel::Info, "Placed debug power generator at utility node {}", node);
                    utility_mode = UtilityMode::Power; log_utility_service();
                }
                if (window.consume_key('P')) {
                    if (const auto* chunk = utility_chunk_at(cursor.x, cursor.y)) {
                        const auto population = chunk->aggregate().population;
                        utility_world.set_chunk_population(chunk->coord(), population + 100U);
                        visual_demography.reset(utility_tick, utility_world.total_population());
                        core::log_format(core::LogLevel::Info, "Increased debug population at chunk ({}, {}) to {}", chunk->coord().x, chunk->coord().y, population + 100U);
                    } else {
                        core::log(core::LogLevel::Warning, "Population debug input must target an automatic chunk utility endpoint");
                    }
                    utility_mode = UtilityMode::Water; log_utility_service();
                }
                if (diagnostic_city_action == app::DiagnosticCityAction::PlaceSewageTreatment) {
                    const auto node = utility_node_at(cursor.x, cursor.y);
                    if (node != 0U && sewage_network.add_treatment({next_utility_record_id++, node, 250.0}))
                        (void)visual_finance.record_capital_expenditure(
                            250.0 * visual_finance.config().capital_cost_per_civic_capacity,
                            "Debug civic facility");
                    core::log_format(core::LogLevel::Info, "Placed debug sewage treatment at utility node {}", node);
                    utility_mode = UtilityMode::Sewage; log_utility_service();
                }
                if (window.consume_key(VK_OEM_COMMA)) terrain_brush_radius = std::max(0.5, terrain_brush_radius * 0.75);
                if (window.consume_key(VK_OEM_PERIOD)) terrain_brush_radius = std::min(12.0, terrain_brush_radius * 1.25);
                if (player_ui.screen != ui::UiScreen::City) { player_ui.tool = ui::PlayerTool::Select; }
                else if (area_tool.active) {
                    player_ui.tool = ui::PlayerTool::Select;
                    player_ui.active_option = ui::UiControlId::CaptureOnly;
                }
                else if (regional_transport_tool >= 0) {
                    // Regional facilities and the bus-line builder own world
                    // clicks until explicitly cancelled or another tool is chosen.
                    player_ui.category = ui::BuildCategory::Rail;
                    player_ui.tool = ui::PlayerTool::Select;
                    player_ui.active_option = ui::UiControlId::CaptureOnly;
                }
                else if (player_ui.tool == ui::PlayerTool::Inspect) { }
                else if (player_ui.tool == ui::PlayerTool::Props) { }
                else if (player_ui.tool == ui::PlayerTool::Demolition) { player_ui.category = ui::BuildCategory::Demolition; }
                else if (player_ui.tool == ui::PlayerTool::Rail) { player_ui.category = ui::BuildCategory::Rail; }
                else if (zoning_mode) { player_ui.category = ui::BuildCategory::Zoning; player_ui.tool = ui::PlayerTool::Zoning; }
                else if (civic_placement_mode) { player_ui.category = ui::BuildCategory::Civic; player_ui.tool = ui::PlayerTool::Civic; }
                else if (utility_mode != UtilityMode::Road || (utility_facility_mode && player_ui.tool == ui::PlayerTool::Utility)) { player_ui.category = ui::BuildCategory::Utilities; player_ui.tool = ui::PlayerTool::Utility; }
                else if (terrain_tool_mode != TerrainToolMode::None) {
                    player_ui.category = ui::BuildCategory::Roads;
                    player_ui.tool = ui::PlayerTool::Select;
                }
                else if (land_value_view || civic_view || outcome_view || housing_view || property_view || development_view || migration_view || transport_view || goods_view) {
                    player_ui.category = ui::BuildCategory::Data; player_ui.tool = ui::PlayerTool::Select;
                } else if (player_ui.tool == ui::PlayerTool::Road) {
                    player_ui.category = ui::BuildCategory::Roads;
                } else {
                    // Neutral city interaction is inspection/selection. Do not
                    // silently reactivate road placement when a panel closes,
                    // Escape is pressed, or a save is loaded.
                    player_ui.tool = ui::PlayerTool::Inspect;
                }
                if (player_ui.category == ui::BuildCategory::Data && player_ui.active_option == ui::UiControlId::DataPower) player_ui.overlay = ui::OverlayKind::Power;
                else if (player_ui.category == ui::BuildCategory::Data && player_ui.active_option == ui::UiControlId::DataWater) player_ui.overlay = ui::OverlayKind::Water;
                else if (player_ui.category == ui::BuildCategory::Data && player_ui.active_option == ui::UiControlId::DataSewage) player_ui.overlay = ui::OverlayKind::Sewage;
                else if (player_ui.category == ui::BuildCategory::Data && player_ui.active_option == ui::UiControlId::DataUtilities) {
                    player_ui.active_option = ui::UiControlId::DataPower;
                    player_ui.overlay = ui::OverlayKind::Power;
                }
                else if (player_ui.category == ui::BuildCategory::Data && player_ui.active_option == ui::UiControlId::DataEconomy) player_ui.overlay = ui::OverlayKind::Economy;
                else if (player_ui.category == ui::BuildCategory::Data && ui::is_environment_view(player_ui.active_option)) player_ui.overlay=ui::OverlayKind::Environment;
                else if (transport_view) player_ui.overlay = ui::OverlayKind::Transportation;
                else if (goods_view) player_ui.overlay = ui::OverlayKind::Freight;
                else if (civic_view) player_ui.overlay = ui::OverlayKind::Civic;
                else if (utility_mode != UtilityMode::Road) player_ui.overlay = utility_overlay_for_mode(utility_mode);
                else if (land_value_view || housing_view || property_view || development_view || migration_view || outcome_view || zoning_view) player_ui.overlay = ui::OverlayKind::LandDevelopment;
                else player_ui.overlay = ui::OverlayKind::None;
                // Road V/C colours are a traffic diagnostic, not a road
                // material. Keep normal play and deterministic store captures
                // on neutral asphalt; only the traffic-volume, congestion and
                // V/C transport modes opt into the segment tint.
                const bool road_traffic_tint_visible = transport_view &&
                    transport_view_mode >= 4U;
                const bool road_snow_tracks = weather_state == graphics::WeatherState::Snow ||
                    snow_cover.amount() > .01;
                if (road_cache.set_traffic_visible(road_traffic_tint_visible, road_snow_tracks)) {
                    if (road_snow_tracks)
                        (void)road_cache.update_traffic(routing.all_segment_statistics());
                    page_upload_required = true;
                }
                if (!ui_icon_capture_path.empty()) force_ui_icon_showcase();
                std::optional<terrain::TerrainBrush> terrain_brush;
                if (window.consume_key(VK_OEM_PLUS)) terrain_brush = terrain::TerrainBrush{terrain::TerrainEditOperation::RaiseLower,
                    cursor.x, cursor.y, terrain_brush_radius, 0.8, 0.0, terrain::TerrainBrushFalloff::Smooth};
                if (window.consume_key(VK_OEM_MINUS)) terrain_brush = terrain::TerrainBrush{terrain::TerrainEditOperation::RaiseLower,
                    cursor.x, cursor.y, terrain_brush_radius, -0.8, 0.0, terrain::TerrainBrushFalloff::Smooth};
                if (window.consume_key('H')) terrain_brush = terrain::TerrainBrush{terrain::TerrainEditOperation::Flatten,
                    cursor.x, cursor.y, terrain_brush_radius, 0.65, terrain_pick.height, terrain::TerrainBrushFalloff::Smooth};
                if (window.consume_key('J')) terrain_brush = terrain::TerrainBrush{terrain::TerrainEditOperation::Smooth,
                    cursor.x, cursor.y, terrain_brush_radius, 0.65, 0.0, terrain::TerrainBrushFalloff::Smooth};
                if (terrain_brush) {
                    auto edit = terrain::apply_terrain_brush(terrain_heightfield, *terrain_brush);
                    if (edit.success) {
                        terrain_edit_history.push(edit.delta);
                        refresh_after_terrain_edit(edit);
                    }
                }
                const double pan_multiplier = std::clamp(static_cast<double>(shipping_settings.pan_speed), 0.35, 2.5);
                const double zoom_multiplier = std::clamp(static_cast<double>(shipping_settings.zoom_speed), 0.35, 2.5);
                std::optional<graphics::ProductCameraPreset> requested_product_camera;
                if (game_active && window.key_down(VK_CONTROL)) {
                    if (window.consume_key('1')) requested_product_camera =
                        graphics::ProductCameraPreset::GroundOblique;
                    else if (window.consume_key('2')) requested_product_camera =
                        graphics::ProductCameraPreset::RailFollow;
                    else if (window.consume_key('3')) requested_product_camera =
                        graphics::ProductCameraPreset::LowWide;
                    else if (window.consume_key('4')) requested_product_camera =
                        graphics::ProductCameraPreset::Distant;
                }
                if (requested_product_camera) {
                    double subject_heading = 0.0;
                    if (*requested_product_camera == graphics::ProductCameraPreset::RailFollow) {
                        double longest = 0.0;
                        for (const auto& edge : rail_network.edges()) {
                            if (!edge.enabled) continue;
                            const auto from = std::find_if(rail_network.nodes().begin(),
                                rail_network.nodes().end(), [&](const auto& node) {
                                    return node.id == edge.from;
                                });
                            const auto to = std::find_if(rail_network.nodes().begin(),
                                rail_network.nodes().end(), [&](const auto& node) {
                                    return node.id == edge.to;
                                });
                            if (from == rail_network.nodes().end() ||
                                to == rail_network.nodes().end()) continue;
                            const auto length = std::hypot(to->x - from->x,
                                to->z - from->z);
                            if (length > longest) {
                                longest = length;
                                subject_heading = std::atan2(to->z - from->z,
                                    to->x - from->x);
                            }
                        }
                    }
                    const auto aspect = window.height() == 0U ? 16.0 / 9.0 :
                        static_cast<double>(window.width()) /
                            static_cast<double>(window.height());
                    const auto subject_width = std::max(72.0,
                        graphics::visible_world_width(camera.world_height, aspect));
                    const auto terrain_y = static_cast<double>(
                        terrain_heightfield.sample_render_height(camera.center_x,
                            camera.center_y));
                    camera = graphics::make_product_camera(*requested_product_camera,
                        {camera.center_x, camera.center_y, subject_width,
                            subject_heading, terrain_y}, aspect);
                    camera_velocity_x = 0.0;
                    camera_velocity_z = 0.0;
                    notification_feed.push(std::string{"Camera: "} +
                        graphics::product_camera_preset_name(*requested_product_camera),
                        ui::NotificationSeverity::Info, utility_tick);
                }
                if (game_active && window.key_down(VK_CONTROL) &&
                    window.consume_key('5')) {
                    weather_state = weather_state == graphics::WeatherState::Clear ?
                        graphics::WeatherState::Rain : weather_state == graphics::WeatherState::Rain ?
                        graphics::WeatherState::Snow : graphics::WeatherState::Clear;
                    renderer.set_weather(weather_state);
                    notification_feed.push(std::string{"Weather: "} +
                        graphics::weather_state_name(weather_state),
                        ui::NotificationSeverity::Info, utility_tick);
                }
                const double pan_speed = std::max(4.0, camera.world_height * 1.5) * pan_multiplier;
                const double sin_yaw = std::sin(camera.yaw); const double cos_yaw = std::cos(camera.yaw);
                const double right_x = cos_yaw; const double right_z = -sin_yaw;
                const double forward_x = sin_yaw; const double forward_z = cos_yaw;
                double input_x = 0.0;
                double input_z = 0.0;
                if (world_input_allowed && window.key_down(shipping_settings.key_bindings.move_left)) { input_x -= right_x; input_z -= right_z; }
                if (world_input_allowed && window.key_down(shipping_settings.key_bindings.move_right)) { input_x += right_x; input_z += right_z; }
                if (world_input_allowed && window.key_down(shipping_settings.key_bindings.move_forward)) { input_x += forward_x; input_z += forward_z; }
                if (world_input_allowed && window.key_down(shipping_settings.key_bindings.move_backward)) { input_x -= forward_x; input_z -= forward_z; }
                if (world_input_allowed && shipping_settings.edge_scroll &&
                    player_ui.screen == ui::UiScreen::City) {
                    constexpr std::int32_t edge = 18;
                    if (window.mouse_x() <= edge) { input_x -= right_x; input_z -= right_z; }
                    if (window.mouse_x() >= static_cast<std::int32_t>(window.width()) - edge) { input_x += right_x; input_z += right_z; }
                    if (window.mouse_y() <= edge) { input_x += forward_x; input_z += forward_z; }
                    if (window.mouse_y() >= static_cast<std::int32_t>(window.height()) - edge) { input_x -= forward_x; input_z -= forward_z; }
                }
                const double input_length = std::hypot(input_x, input_z);
                if (input_length > 0.0 && game_active) (void)game_session.record_action(game::TutorialAction::CameraPan, utility_tick);
                if (input_length > 0.0) { input_x /= input_length; input_z /= input_length; }
                const double target_velocity_x = input_x * pan_speed;
                const double target_velocity_z = input_z * pan_speed;
                const double camera_response = std::min(1.0, frame_delta * 16.0);
                camera_velocity_x += (target_velocity_x - camera_velocity_x) * camera_response;
                camera_velocity_z += (target_velocity_z - camera_velocity_z) * camera_response;
                // The exponential coast never reaches zero on its own. Its
                // sub-pixel tail kept advancing the TAA jitter for ~2 s after
                // a pan, so foliage shimmered until double rounding froze it.
                if (input_length == 0.0 && std::hypot(camera_velocity_x, camera_velocity_z) <
                        std::max(0.05, camera.world_height * 0.01)) {
                    camera_velocity_x = 0.0;
                    camera_velocity_z = 0.0;
                }
                camera.center_x += camera_velocity_x * frame_delta;
                camera.center_y += camera_velocity_z * frame_delta;
                const auto pan_camera_from_drag = [&](std::int32_t drag_x,
                                                       std::int32_t drag_y) {
                    const double drag_scale = camera.world_height * 0.0025 * pan_multiplier;
                    camera.center_x -= right_x * static_cast<double>(drag_x) * drag_scale +
                        forward_x * static_cast<double>(-drag_y) * drag_scale;
                    camera.center_y -= right_z * static_cast<double>(drag_x) * drag_scale +
                        forward_z * static_cast<double>(-drag_y) * drag_scale;
                    camera_velocity_x = 0.0;
                    camera_velocity_z = 0.0;
                    if (game_active) (void)game_session.record_action(
                        game::TutorialAction::CameraPan, utility_tick);
                };
                std::int32_t middle_x = 0; std::int32_t middle_y = 0;
                if (window.consume_middle_drag(middle_x, middle_y)) {
                    pan_camera_from_drag(middle_x, middle_y);
                }
                if (prop_mode && window.consume_key('R')) {
                    prop_rotation = std::remainder(prop_rotation + std::numbers::pi_v<double>*.5,
                        std::numbers::pi_v<double>*2);
                    preview_upload_required = true;
                }
                const bool regional_rotatable =
                    regional_transport_tool == static_cast<int>(transport::RegionalTransportKind::Airfield) ||
                    regional_transport_tool == static_cast<int>(transport::RegionalTransportKind::CargoPort) ||
                    regional_transport_tool == static_cast<int>(transport::RegionalTransportKind::RegionalAirport);
                const bool rotatable_placement = civic_placement_mode || utility_facility_mode ||
                    rail_station_active || rail_depot_active || regional_rotatable;
                if (rotatable_placement && window.consume_key('R')) {
                    constexpr double quarter_turn = std::numbers::pi_v<double> * 0.5;
                    if (civic_placement_mode && !direct_building_selection.empty())
                        app::rotate_direct_construction(quarter_turn,
                            civic_placement_rotation, preview_upload_required);
                    else if (utility_facility_mode)
                        utility_facility_rotation = std::remainder(
                            utility_facility_rotation + quarter_turn,
                            std::numbers::pi_v<double> * 2.0);
                    else if (rail_station_active || rail_depot_active)
                        rail_placement_rotation = std::remainder(
                            rail_placement_rotation + quarter_turn,
                            std::numbers::pi_v<double> * 2.0);
                    else if (regional_rotatable) {
                        const double increment = regional_transport_tool ==
                            static_cast<int>(transport::RegionalTransportKind::CargoPort) ?
                            std::numbers::pi_v<double> / 12.0 : quarter_turn;
                        if (!regional_transport_rotation_manual) {
                            regional_transport_rotation = regional_transport_effective_rotation;
                            regional_transport_rotation_manual = true;
                        }
                        regional_transport_rotation = std::remainder(
                            regional_transport_rotation + increment,
                            std::numbers::pi_v<double> * 2.0);
                        regional_transport_effective_rotation = regional_transport_rotation;
                    } else
                        civic_placement_rotation = std::remainder(
                            civic_placement_rotation + quarter_turn,
                            std::numbers::pi_v<double> * 2.0);
                    preview_upload_required = true;
                }
                const double keyboard_rotation = ((window.key_down(shipping_settings.key_bindings.rotate_right) ? 1.0 : 0.0) -
                    (window.key_down(shipping_settings.key_bindings.rotate_left) ? 1.0 : 0.0)) * frame_delta * 1.7;
                const double keyboard_angle = (rotatable_placement || prop_mode) ? 0.0 :
                    ((window.key_down(shipping_settings.key_bindings.pitch_up) ? 1.0 : 0.0) -
                    (window.key_down(shipping_settings.key_bindings.pitch_down) ? 1.0 : 0.0)) * frame_delta * 1.2;
                if (keyboard_rotation != 0.0 || keyboard_angle != 0.0) {
                    graphics::orbit_camera(camera, keyboard_rotation, keyboard_angle);
                    if (game_active) (void)game_session.record_action(game::TutorialAction::CameraRotate, utility_tick);
                }
                if (window.consume_key('Z')) { camera.yaw -= 0.18; if (game_active) (void)game_session.record_action(game::TutorialAction::CameraRotate, utility_tick); }
                if (window.consume_key('X')) { camera.yaw += 0.18; if (game_active) (void)game_session.record_action(game::TutorialAction::CameraRotate, utility_tick); }
                std::int32_t drag_x = 0; std::int32_t drag_y = 0;
                if (window.consume_right_drag(drag_x, drag_y)) {
                    if (civic_placement_mode && !direct_building_selection.empty()) {
                        app::rotate_direct_construction(static_cast<double>(drag_x) * .010,
                            civic_placement_rotation, preview_upload_required);
                    } else if (prop_mode || rotatable_placement) {
                        if (regional_rotatable && !regional_transport_rotation_manual) {
                            regional_transport_rotation = regional_transport_effective_rotation;
                            regional_transport_rotation_manual = true;
                        }
                        double& angle = prop_mode ? prop_rotation : utility_facility_mode ?
                            utility_facility_rotation : (rail_station_active || rail_depot_active) ?
                                rail_placement_rotation : regional_rotatable ?
                                    regional_transport_rotation : civic_placement_rotation;
                        angle = std::remainder(angle + static_cast<double>(drag_x)*.010,
                            std::numbers::pi_v<double>*2);
                        if (regional_rotatable) regional_transport_effective_rotation = regional_transport_rotation;
                        preview_upload_required = true;
                    }
                }
                if (window.consume_right_click()) {
                    // Rail construction keeps its context panel open. A right
                    // click cancels only the in-progress endpoint sequence;
                    // the old unconditional PlayerUiState::cancel() changed
                    // the tool to Select and made the web panel appear stuck
                    // on the road defaults until the category was reopened.
                    if (area_tool.active) {
                        if (!area_tool.points.empty()) area_tool.points.pop_back();
                        area_tool.status.clear(); preview_upload_required = true;
                    } else if (prop_mode && prop_row_start) {
                        prop_row_start.reset();
                        preview_upload_required = true;
                    } else if (municipal_brush.active) {
                        // Right-click erases one brush dab, like the zoning eraser.
                        begin_municipal_stroke(cursor.x, cursor.y, true);
                        finish_municipal_stroke();
                        preview_upload_required = true;
                    } else if (zoning_mode) {
                        // Right-click is the zoning eraser.  It uses the same
                        // brush/fill selection as the active tool and leaves the
                        // zoning grid visible instead of cancelling the view.
                        (void)ensure_visible_zoning_grid();
                        if (!visible_zoning_grid.ready()) {
                            notification_feed.push("ゾーニング範囲を準備中です",
                                ui::NotificationSeverity::Info, utility_tick);
                            preview_upload_required = true;
                            continue;
                        }
                        land_use::ZoningPlacementTool erase_tool;
                        erase_tool.set_alignment_mode(zoning_tool.alignment_mode());
                        erase_tool.set_mode(zoning_tool.mode());
                        erase_tool.set_cell_size(1.0);
                        erase_tool.set_frontage_depth(zoning_frontage_depth);
                        erase_tool.begin(cursor.x, cursor.y);
                        erase_tool.set_grid_cells(ensure_visible_zoning_grid());
                        const auto erased = erase_tool.finish();
                        if (!erased.cells.empty()) {
                            ui::ClearZoneCommand command{};
                            command.areas = erased.cells;
                            player_commands.enqueue(std::move(command));
                        }
                        preview_upload_required = true;
                    } else if (player_ui.category == ui::BuildCategory::Rail &&
                        player_ui.tool == ui::PlayerTool::Rail &&
                        (rail_pending_start || rail_pending_control ||
                            rail_line_builder.active())) {
                        if (rail_line_builder.active()) {
                            rail_line_builder.clear();
                            rail_line_validation = {};
                            rail_line_message.clear();
                            rail_line_error = false;
                        } else if (rail_pending_control) {
                            rail_pending_control.reset();
                        } else {
                            rail_pending_start.reset();
                            rail_pending_start_snap.reset();
                        }
                        preview_upload_required = true;
                    } else if (player_ui.category == ui::BuildCategory::Utilities &&
                        player_ui.tool == ui::PlayerTool::Utility &&
                        !utility_facility_mode && pending_utility_start) {
                        pending_utility_node = 0U;
                        pending_utility_segment = 0U;
                        pending_utility_start.reset();
                        preview_upload_required = true;
                    } else if (player_ui.category == ui::BuildCategory::Roads &&
                        player_ui.tool == ui::PlayerTool::Road && road_tool.cancel_step()) {
                        road_start_height_offset.reset();
                        road_start_surface_elevation.reset();
                        road_start_on_elevated_surface = false;
                        preview_upload_required = true;
                    } else {
                        player_ui.cancel();
                        clear_player_views();
                    }
                }
                camera.yaw = std::remainder(camera.yaw, 6.2831853071795864769);
                if (window.consume_key(VK_OEM_2)) {
                    selected = underground_view ? graphics::pick_tunnel_road_segment(
                        road_source, terrain_heightfield, cursor, std::max(0.8, camera.world_height * 0.015)) :
                        graphics::pick_road_segment(road_source, cursor, std::max(0.8, camera.world_height * 0.015));
                    road_cache.set_selected(selected);
                    page_upload_required = true;
                    if (selected) {
                        const auto* segment = road_source.find_segment(*selected);
                        const auto stats = routing.segment_statistics(*selected);
                        const auto* from = segment ? road_source.find_node(segment->from_node) : nullptr;
                        const auto* to = segment ? road_source.find_node(segment->to_node) : nullptr;
                        double length = 0.0;
                        double passenger = 0.0;
                        double freight = 0.0;
                        if (segment && from && to) length = transport::polyline_length(transport::segment_centerline(*segment, from->position, to->position));
                        for (const auto& edge : routing.edges()) if (edge.source_segment_id == *selected) {
                            passenger += edge.passenger_flow;
                            freight += edge.freight_flow;
                        }
                        core::log_format(core::LogLevel::Info,
                            "Selected road {} profile={} direction={} length={:.2f} capacity={:.1f} passenger={:.1f} freight={:.1f} V/C={:.3f}",
                            *selected, static_cast<int>(segment->profile), static_cast<int>(segment->directionality), length,
                            segment->capacity, passenger, freight, stats.combined_vc);
                    }
                }
                const bool gameplay_camera_limit = shipping_settings.camera_distance_limit && game_active &&
                    !photo_mode && !train_cab_view && !mv_path && !startup_loading_active &&
                    !experience_course && !render_benchmark && !perf_ui_soak && perf_capture_path.empty() &&
                    !asset_utility_capture && !playable_city_capture && !native_glass_benchmark &&
                    !cities2_comparison_requested && !japan_night_showcase && !pv_city_showcase &&
                    !pv_zoom && !capture_eye_locked && ui_icon_capture_path.empty();
                const double wheel_axis = static_cast<double>(window.consume_mouse_wheel());
                const double zoom_axis_total = wheel_axis * 0.08 * zoom_multiplier *
                    graphics::adaptive_zoom_input_scale(camera.world_height);
                if (zoom_axis_total != 0.0) {
                    constexpr double zoom_response_per_second = 14.0;
                    camera_zoom_velocity += zoom_axis_total * zoom_response_per_second;
                    if (game_active) (void)game_session.record_action(game::TutorialAction::CameraZoom, utility_tick);
                }
                if (camera_zoom_velocity != 0.0) {
                    constexpr double zoom_response_per_second = 14.0;
                    const double decay = std::exp(-zoom_response_per_second * frame_delta);
                    double zoom_step = camera_zoom_velocity *
                        (1.0 - decay) / zoom_response_per_second;
                    if (gameplay_camera_limit && zoom_step > 0.0)
                        zoom_step *= graphics::gameplay_zoom_scale(camera.world_height);
                    camera_zoom_velocity *= decay;
                    if (std::abs(camera_zoom_velocity) < 1.0e-5)
                        camera_zoom_velocity = 0.0;
                    const double zoom_factor = std::exp(-zoom_step);
                    camera.world_height *= zoom_factor;
                    camera.distance *= zoom_factor;
                    if (zoning_view) preview_upload_required = true;
                }
                if (pv_zoom) {
                    const double phase = std::clamp(
                        (static_cast<double>(rendered_frames) - 30.0) / 420.0, 0.0, 1.0);
                    const double eased = phase * phase * (3.0 - 2.0 * phase);
                    const auto blend = [eased](double near_value, double far_value) {
                        return near_value + (far_value - near_value) * eased;
                    };
                    camera.center_x = blend(-435.0, -550.0);
                    camera.center_y = blend(1512.0, -550.0);
                    camera.world_height = std::exp(blend(std::log(85.0), std::log(2300.0)));
                    camera.yaw = blend(1.55, .20);
                    camera.pitch = blend(1.49, 1.10);
                    camera.target_height = blend(3.0, 75.0);
                }
                if (perf_time_based_zoom) {
                    camera.world_height = soak_camera_origin.world_height * .2;
                    camera.distance = soak_camera_origin.distance * .2;
                    const bool measurement_ready = perf_require_ready_scene ?
                        (perf_ready_scene_frame && rendered_frames >= *perf_ready_scene_frame + perf_warmup_frames) :
                        rendered_frames >= static_cast<std::uint64_t>(std::max(1U, perf_warmup_frames));
                    if (measurement_ready) {
                        if (!perf_time_zoom_started) perf_time_zoom_started = frame_time;
                        const double seconds = std::chrono::duration<double>(frame_time-*perf_time_zoom_started).count();
                        // Twelve-second near/far/near loop, independent of frame rate and startup time.
                        const double phase = .5 - .5 * std::cos(seconds * (2.0 * std::numbers::pi / 12.0));
                        const double scale = std::exp(std::log(.2) + phase * std::log(20.0));
                        camera.world_height = soak_camera_origin.world_height * scale;
                        camera.distance = soak_camera_origin.distance * scale;
                    }
                }
                if (!perf_capture_path.empty() && rendered_frames >= perf_warmup_frames &&
                    (perf_scenario == L"pan" || perf_scenario == L"dense" ||
                     perf_scenario == L"city50k" || perf_scenario == L"city50k-burst" || perf_scenario == L"shinkyo")) {
                    if (perf_time_based_camera) {
                        const bool pan_measurement_ready = perf_require_ready_scene ?
                            (perf_ready_scene_frame && rendered_frames >= *perf_ready_scene_frame + perf_warmup_frames) :
                            rendered_frames >= static_cast<std::uint64_t>(std::max(1U, perf_warmup_frames));
                        if (pan_measurement_ready) {
                            if (!perf_time_pan_started) {
                                perf_time_pan_started = frame_time;
                                perf_time_pan_origin_x = camera.center_x;
                            }
                            camera.center_x = perf_time_pan_origin_x + 7.2 *
                                std::chrono::duration<double>(frame_time-*perf_time_pan_started).count();
                        }
                    } else camera.center_x += 0.12;
                }
                if (!perf_capture_path.empty() && rendered_frames >= perf_warmup_frames &&
                    perf_scenario == L"terrain-edit" &&
                    (perf_terrain_edit_limit == 0U || perf_terrain_edit_count < perf_terrain_edit_limit)) {
                    const auto phase = static_cast<double>(perf_terrain_edit_count % 24U) /
                        24.0 * 6.2831853071795864769;
                    const auto edit = terrain::apply_terrain_brush(terrain_heightfield,
                        {terrain::TerrainEditOperation::Raise,
                            camera.center_x + std::cos(phase) * 5.0,
                            camera.center_y + std::sin(phase) * 5.0,
                            4.0, 0.08, 0.0, terrain::TerrainBrushFalloff::Smooth});
                    if (!edit.success)
                        throw std::runtime_error("terrain-edit performance scenario failed");
                    ++perf_terrain_edit_count;
                    perf_terrain_max_changed_pages = std::max(
                        perf_terrain_max_changed_pages, edit.changed_pages.size());
                    perf_terrain_changed_samples += edit.changed_samples;
                    refresh_after_terrain_edit(edit);
                }
                if (render_benchmark && benchmark_game_started && benchmark_frame_scenario_time >= 0.0) {
                    const double scenario_time = benchmark_frame_scenario_time;
                    constexpr std::array<double, 5> heights{16.0, 400.0, 2000.0, 10000.0, 30000.0};
                    if (scenario_time < benchmark_camera_warmup_seconds) {
                        // Traverse the exact Close corridor in both directions using
                        // the normal product residency policy and a supported pan
                        // speed. The measured third traversal therefore exercises
                        // eviction/pool reuse for the same Terrain/Water capacity
                        // distribution without pre-allocating an enlarged resident set.
                        camera.world_height = heights.front();
                        camera.distance = std::max(8.0, camera.world_height * 1.8);
                        const double warmup_half = benchmark_camera_warmup_seconds * 0.5;
                        if (scenario_time < warmup_half) {
                            camera.center_x = benchmark_focus_x + benchmark_camera_pan_distance -
                                benchmark_warmup_pan_speed * scenario_time;
                            camera_velocity_x = -benchmark_warmup_pan_speed;
                        } else {
                            camera.center_x = benchmark_focus_x + benchmark_warmup_pan_speed *
                                (scenario_time - warmup_half);
                            camera_velocity_x = benchmark_warmup_pan_speed;
                        }
                        camera.center_y = benchmark_focus_z;
                        camera_velocity_z = 0.0;
                    } else {
                        const auto segment_index = static_cast<std::size_t>(
                            (scenario_time - benchmark_camera_warmup_seconds) / benchmark_band_segment_seconds);
                        if (segment_index < heights.size()) {
                            const double within = std::fmod(
                                scenario_time - benchmark_camera_warmup_seconds, benchmark_band_segment_seconds);
                            camera.world_height = heights[segment_index];
                            camera.distance = std::max(8.0, camera.world_height * 1.8);
                            // The path is a function of scenario time, not frame count. This keeps
                            // camera targets identical across benchmark reruns even around spikes.
                            camera.center_x = benchmark_focus_x + benchmark_camera_pan_speed *
                                (benchmark_camera_moving_seconds -
                                    std::min(within, benchmark_camera_moving_seconds));
                            camera.center_y = benchmark_focus_z;
                            camera_velocity_x = within < benchmark_camera_moving_seconds ?
                                -benchmark_camera_pan_speed : 0.0;
                            camera_velocity_z = 0.0;
                            // Product camera tracking remains time-smoothed, but the fixed
                            // benchmark's stopped interval must converge to identical camera
                            // metadata and pixels regardless of how many frames a run produced.
                            if (within >= benchmark_camera_moving_seconds) {
                                camera.target_height = static_cast<double>(terrain_heightfield.sample_render_height(
                                    camera.center_x, camera.center_y));
                            }
                        } else {
                            benchmark_finished = true;
                        }
                    }
                }
                if (native_glass_benchmark) {
                    camera = soak_camera_origin;
                    camera_velocity_x = camera_velocity_z = 0.0;
                    if (native_glass_benchmark_motion && native_glass_measure_begin != 0U &&
                        renderer.frame_serial() + 1U >= native_glass_measure_begin) {
                        const auto ordinal = std::min<std::uint64_t>(renderer.frame_serial() + 1U -
                            native_glass_measure_begin,native_glass_benchmark_frames - 1U);
                        const double phase = static_cast<double>(ordinal) /
                            static_cast<double>(native_glass_benchmark_frames - 1U) * 6.28318530717958647692;
                        camera.center_x += 4.0 * std::sin(phase);
                        camera.yaw += .01 * std::sin(phase);
                    }
                }
                const double camera_aspect = window.height() == 0U ? 1.0 :
                    static_cast<double>(window.width()) / static_cast<double>(window.height());
                if(cities2_scene) camera=cities2_scene->camera;
                else graphics::sanitize_camera(camera,
                    asset_utility_capture && quality_kind==L"vehicle-style" ? .5 : 2.0,
                    camera_maximum_world_height());
                // Restrict only player navigation; scripted cameras keep their authored poses.
                const bool camera_navigation = input_length > 0.0 || camera_velocity_x != 0.0 ||
                    camera_velocity_z != 0.0 || middle_x != 0 || middle_y != 0 ||
                    keyboard_angle != 0.0 || keyboard_rotation != 0.0 || wheel_axis != 0.0 ||
                    camera_zoom_velocity != 0.0;
                if (gameplay_camera_limit && camera_navigation) {
                    const auto limits = graphics::limit_gameplay_camera(camera.world_height, camera.pitch,
                        camera.eye_position()[1] - camera.target_height, true);
                    camera.world_height = limits.world_height;
                    camera.pitch = limits.pitch;
                    graphics::sanitize_camera(camera, graphics::gameplay_camera_minimum_world_height,
                        camera_maximum_world_height());
                    const double height = camera.eye_position()[1] - camera.target_height;
                    if (height > 0.0 && height < limits.eye_height) {
                        const double scale = limits.eye_height / height;
                        camera.world_height *= scale;
                        camera.distance *= scale;
                        graphics::sanitize_camera(camera, graphics::gameplay_camera_minimum_world_height,
                            camera_maximum_world_height());
                    }
                    if (camera.world_height <= graphics::gameplay_camera_minimum_world_height &&
                        camera_zoom_velocity > 0.0) camera_zoom_velocity = 0.0;
                }
                // A vehicle audit has a measured target and low studio angle.
                // Ground-following would move that target to the floor and
                // raise the eye, changing the requested photographic view.
                if (!native_glass_benchmark && !cities2_comparison_requested && !japan_night_showcase && !pv_city_showcase && !capture_eye_locked &&
                    !(asset_builder_mode && asset_builder.open && !asset_builder.preview_mesh.vertices.empty()) &&
                    !(asset_utility_capture && (spec_shot || quality_kind==L"vehicle-style" || !quality_track_view.empty() || quality_building_reference || quality_house_eye || quality_estate_eye || !quality_estate_view.empty() || quality_shop_eye))) {
                    if (metro_overview_hash == 0U) overview_ground_surface.clear();
                    if (metro_ground_fallback.terrain.vertices.empty())
                        coarse_ground_surface.clear();
                    struct DisplayedGround {
                        const graphics::TerrainRenderPageCache* detail;
                        const graphics::MetroOverviewSurfaceSampler* overview;
                        const graphics::MetroOverviewSurfaceSampler* coarse;
                        graphics::RoadRenderBounds detail_ready;
                        bool detail_unrestricted;
                    } displayed_ground{&terrain_cache, &overview_ground_surface, &coarse_ground_surface,
                        metro_ground_fallback.detail_ready_bounds,
                        metro_ground_fallback.detail_pages_unrestricted};
                    graphics::CameraTerrainConstraintOptions constraint_options{};
                    constraint_options.aspect = camera_aspect;
                    constraint_options.displayed_surface_context = &displayed_ground;
                    if (!terrain::terrain_fixture_is_japan(terrain_config.fixture))
                        constraint_options.displayed_surface = [](const void* context, double x, double z) noexcept {
                        const auto& surfaces = *static_cast<const DisplayedGround*>(context);
                        // Published detail owns these pixels; the authoritative
                        // collision sampler already provides its physical height.
                        for (const auto* page : surfaces.detail->pages()) {
                            const auto& ready = surfaces.detail_ready;
                            if (!surfaces.detail_unrestricted && graphics::metro_bounds_valid(ready) &&
                                (page->bounds.minimum_x < ready.minimum_x || page->bounds.maximum_x > ready.maximum_x ||
                                 page->bounds.minimum_y < ready.minimum_y || page->bounds.maximum_y > ready.maximum_y)) continue;
                            if (x >= page->bounds.minimum_x && x <= page->bounds.maximum_x &&
                                z >= page->bounds.minimum_y && z <= page->bounds.maximum_y)
                                return std::numeric_limits<double>::quiet_NaN();
                        }
                        const auto height = surfaces.coarse->sample(x,z);
                        return std::isfinite(height) ? height : surfaces.overview->sample(x,z);
                    };
                    const auto camera_constraint_started = std::chrono::steady_clock::now();
                    (void)graphics::constrain_camera_to_terrain(
                        camera, terrain_heightfield, frame_delta, 10.0,
                        gameplay_camera_limit && camera_navigation ? graphics::gameplay_camera_minimum_eye_height : 2.0,
                        camera_maximum_world_height(), &constraint_options);
                    frame_phases.camera_constraint_ms = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - camera_constraint_started).count();
                }
                if(cities2_scene && rendered_frames<=33U) {
                    const auto actual=camera.eye_position();
                    const auto expected=cities2_scene->camera.eye_position();
                    std::ofstream trace(asset_utility_capture_dir/"cities2_camera_trace.tsv",std::ios::app);
                    trace << rendered_frames << '\t' << actual[0] << '\t' << actual[1] << '\t' << actual[2]
                        << '\t' << expected[0] << '\t' << expected[1] << '\t' << expected[2]
                        << '\t' << camera.yaw << '\t' << camera.pitch << '\t' << camera.distance
                        << '\t' << camera.world_height << '\t' << camera.vertical_fov
                        << "\tfixed_canonical\tterrain_follow_exempt\n";
                }
                // Terrain constraint above intentionally follows the ground.
                // Restore the explicit diagnostic target before readiness/culling
                // and the later renderer.set_camera; this applies equally to
                // legacy OFF controls and HDR ON, without changing render purpose.
                if (wind_hdr_fixture_target_height)
                    camera.target_height = *wind_hdr_fixture_target_height;
                if (mv_path && (!mv_new_game || (!startup_loading_active && game_active))) {
                    const auto pose = app::mv_camera_at(mv_path->keys,
                        app::mv_frame_time(mv_frame, mv_path->fps), mv_path->interpolation, mv_path->ease);
                    camera.center_x = pose[0]; camera.center_y = pose[1];
                    camera.world_height = pose[2]; camera.pitch = pose[3]; camera.yaw = pose[4];
                    camera.target_height = pose[5]; camera.vertical_fov = pose[6];
                    camera.allow_horizon = true;
                    camera.projection = graphics::CameraProjection::Perspective;
                    graphics::sanitize_camera(camera, 2.0, camera_maximum_world_height());
                    forced_time_of_day = graphics::wrap_hour(static_cast<float>(mv_path->start_hour +
                        mv_path->hour_per_second * app::mv_frame_time(mv_frame, mv_path->fps)));
                }
                stable_metro_band = graphics::metro_zoom_band(camera.world_height, camera_aspect, stable_metro_band);
                const auto zoom_band = stable_metro_band;
                const auto readiness_footprint = graphics::metro_camera_ground_footprint(
                    camera, window.width(), window.height(), camera.target_height);
                const bool prepared_landscape_covers_view = metro_overview_hash != 0U &&
                    graphics::metro_overview_covers_footprint(metro_overview.bounds, readiness_footprint);
                frame_phases.camera_pitch = camera.pitch;
                frame_phases.camera_world_height = camera.world_height;
                const auto terrain_stream_started = std::chrono::steady_clock::now();
                const auto previous_tile_size = zoom_tile_size;
                const auto previous_visual_step = zoom_visual_step;
                update_zoom_lod(camera.world_height);
                const auto desired_road_lod = visual_road_lod_for_camera(
                    camera.world_height, active_road_lod);
                const auto road_lod_request_started = std::chrono::steady_clock::now();
                if (startup_loading_active || std::abs(camera_zoom_velocity) > .04)
                    initial_road_idle_since = {};
                else if (initial_road_idle_since == std::chrono::steady_clock::time_point{})
                    initial_road_idle_since = std::chrono::steady_clock::now();
                refresh_road_lod_prewarm(desired_road_lod, geometry_dirty, selected.has_value());
                frame_phases.road_lod_request_ms = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now()-road_lod_request_started).count();
                const auto maximum_terrain_radius = shipping_settings.graphics ==
                    shipping::GraphicsPreset::Cinematic ? 24U : 8U;
                const auto residency_radius = graphics::metro_draw_detailed_terrain(zoom_band) ?
                    graphics::camera_residency_radius(
                        camera.world_height, terrain_heightfield.page_extent(), camera_aspect,
                        2U, maximum_terrain_radius, camera.pitch, camera.vertical_fov) : 2U;
                const auto keep_radius = std::min(maximum_terrain_radius + 2U, residency_radius + 2U);
                const bool detailed_terrain = graphics::metro_draw_detailed_terrain(zoom_band);
                const auto terrain_content_hash = terrain_heightfield.render_content_hash();
                const auto terrain_resident_count = terrain_heightfield.resident_pages().size();
                // Derive prediction from the actual pose as well as input inertia:
                // scripted pans, gamepad movement and drag navigation share this path.
                const double scenery_dt=std::clamp(raw_frame_delta,.001,.25);
                const double travel_x=camera.center_x-scenery_last_x,travel_z=camera.center_y-scenery_last_z;
                const bool continuous_travel=scenery_pose_valid && std::hypot(travel_x,travel_z)<256.0;
                const double blend=1.0-std::exp(-scenery_dt*12.0);
                scenery_velocity_x=continuous_travel?scenery_velocity_x+(travel_x/scenery_dt-scenery_velocity_x)*blend:0.0;
                scenery_velocity_z=continuous_travel?scenery_velocity_z+(travel_z/scenery_dt-scenery_velocity_z)*blend:0.0;
                scenery_last_x=camera.center_x; scenery_last_z=camera.center_y;
                scenery_pose_valid=true;
                const auto camera_speed=std::hypot(scenery_velocity_x,scenery_velocity_z);
                const bool camera_busy=camera_speed>2.0 || zoom_axis_total!=0.0;
                const auto lookahead_pages=camera_busy?std::clamp<std::int32_t>(
                    static_cast<std::int32_t>(std::ceil(camera_speed*.6/terrain_heightfield.page_extent())),1,2):0;
                const auto stream_length=static_cast<double>(lookahead_pages)*terrain_heightfield.page_extent();
                const auto stream_scale=camera_speed>1e-6?stream_length/camera_speed:0.0;
                const auto stream_center_x=camera.center_x+scenery_velocity_x*stream_scale;
                const auto stream_center_z=camera.center_y+scenery_velocity_z*stream_scale;
                std::deque<CompletedTerrainPage> completed_pages;
                bool terrain_pages_in_flight_empty = false;
                {
                    std::scoped_lock lock(terrain_generation_mutex);
                    completed_pages.swap(completed_terrain_pages);
                    terrain_pages_in_flight_empty = terrain_pages_in_flight.empty();
                }
                const bool lod_changed = previous_tile_size != zoom_tile_size || previous_visual_step != zoom_visual_step;
                const bool terrain_stream_idle_hit = completed_pages.empty() && terrain_pages_in_flight_empty &&
                    !lod_changed && !hydrology_debug && terrain_stream_idle_state.settled &&
                    terrain_stream_idle_state.center_x == camera.center_x &&
                    terrain_stream_idle_state.center_y == camera.center_y &&
                    terrain_stream_idle_state.residency_radius == residency_radius &&
                    terrain_stream_idle_state.keep_radius == keep_radius &&
                    terrain_stream_idle_state.generation_epoch == terrain_generation_epoch &&
                    terrain_stream_idle_state.content_hash == terrain_content_hash &&
                    terrain_stream_idle_state.resident_count == terrain_resident_count &&
                    terrain_stream_idle_state.detailed_terrain == detailed_terrain;
                if (!terrain_stream_idle_hit) {
                // Only a completed streaming page can become resident here, so
                // track those instead of hashing the whole residency each frame.
                const bool track_new_water_pages = graphics::metro_draw_detailed_water(zoom_band);
                std::vector<terrain::TerrainPageCoord> newly_streamed_pages;
                std::vector<terrain::TerrainPage> ready_pages;
                ready_pages.reserve(completed_pages.size());
                for (auto& completed : completed_pages) {
                    {
                        std::scoped_lock lock(terrain_generation_mutex);
                        const auto in_flight = terrain_pages_in_flight.find(completed.page.coord);
                        if (in_flight != terrain_pages_in_flight.end() && in_flight->second == completed.epoch) {
                            terrain_pages_in_flight.erase(in_flight);
                        }
                    }
                    if (completed.epoch == terrain_generation_epoch) {
                        if (track_new_water_pages && !terrain_heightfield.find_page(completed.page.coord))
                            newly_streamed_pages.push_back(completed.page.coord);
                        ready_pages.push_back(std::move(completed.page));
                    }
                }
                const auto residency = terrain_heightfield.apply_streaming_pages(
                    camera.center_x, camera.center_y, keep_radius, ready_pages);
                std::size_t submitted_terrain_requests = 0U;
                if (detailed_terrain) {
                    constexpr std::size_t request_window = 48U;
                    const auto in_flight_limit = camera_busy ? 16U : 24U;
                    const bool prefetch = lookahead_pages != 0;
                    auto requests = terrain_heightfield.missing_residency_pages(camera.center_x,
                        camera.center_y, residency_radius, prefetch ? request_window/2U : request_window);
                    if (prefetch) {
                        const auto ahead=terrain_heightfield.missing_residency_pages(
                            stream_center_x,stream_center_z,residency_radius,request_window/2U);
                        requests.insert(requests.end(),ahead.begin(),ahead.end());
                    }
                    for (const auto coord : requests) {
                        std::uint64_t request_epoch = 0U;
                        bool submit = false;
                        {
                            std::scoped_lock lock(terrain_generation_mutex);
                            if (terrain_pages_in_flight.size() >= in_flight_limit) break;
                            if (!terrain_pages_in_flight.contains(coord)) {
                                request_epoch = terrain_generation_epoch;
                                terrain_pages_in_flight.emplace(coord, request_epoch);
                                submit = true;
                            }
                        }
                        if (!submit) continue;
                        ++submitted_terrain_requests;
                        const auto generation_config = terrain_heightfield.config();
                        terrain_generation_jobs.submit_named("terrain page generation", [
                            generation_config, coord, request_epoch,
                            &terrain_generation_mutex, &completed_terrain_pages] {
                            // A V4 generator owns an immutable macro-height cache. Rebuilding
                            // that cache for every 33x33 streaming page leaves the worker queue
                            // permanently saturated even after the camera stops. Keep one
                            // generator per terrain worker and replace it only when New World or
                            // Load changes the exact versioned generator configuration.
                            thread_local std::optional<terrain::TerrainConfig> worker_config;
                            thread_local std::unique_ptr<terrain::TerrainHeightfield> worker_generator;
                            if (!worker_config.has_value() || *worker_config != generation_config) {
                                worker_generator = std::make_unique<terrain::TerrainHeightfield>(generation_config);
                                worker_config = generation_config;
                            }
                            auto page = worker_generator->generate_page_copy(coord);
                            std::scoped_lock lock(terrain_generation_mutex);
                            completed_terrain_pages.push_back({request_epoch, std::move(page)});
                        });
                    }
                }
                const bool settled_now = ready_pages.empty() && submitted_terrain_requests == 0U &&
                    residency.pages_created == 0U && residency.pages_destroyed == 0U &&
                    !lod_changed && !hydrology_debug && terrain_pages_in_flight_empty;
                terrain_stream_idle_state = {
                    settled_now,
                    camera.center_x,
                    camera.center_y,
                    residency_radius,
                    keep_radius,
                    terrain_generation_epoch,
                    terrain_heightfield.render_content_hash(),
                    terrain_heightfield.resident_pages().size(),
                    detailed_terrain
                };
                if (detailed_terrain &&
                    (residency.pages_created != 0U || residency.pages_destroyed != 0U || lod_changed)) {
                    // Camera streaming must stay incremental. Zoom-out grows residency
                    // with the view, but far pages use coarser tiled meshes so draw
                    // count does not explode with visible area.
                    // A zoom LOD change invalidates every terrain tile. Rebuilding
                    // the new tile layout as one batch prevents the old layout
                    // from being discarded while the new layout is incomplete.
                    if (graphics::metro_draw_detailed_water(zoom_band)) {
                        for (const auto streamed : newly_streamed_pages) {
                            const auto* page = terrain_heightfield.find_page(streamed);
                            if (page == nullptr) continue;
                            // Rebuild the new page and its resident neighbors. A water
                            // page is only accepted with a complete 3x3 terrain halo,
                            // which keeps river classification stable at page seams.
                            for (std::int32_t dz = -1; dz <= 1; ++dz) {
                                for (std::int32_t dx = -1; dx <= 1; ++dx) {
                                    const terrain::TerrainPageCoord neighbor{page->coord.x + dx, page->coord.z + dz};
                                    if (terrain_heightfield.find_page(neighbor) != nullptr) {
                                        water_stream_pending.insert(neighbor);
                                    }
                                }
                            }
                        }
                    }
                    if (residency.pages_destroyed != 0U && graphics::metro_draw_detailed_water(zoom_band)) {
                        water_cache.retain(terrain_heightfield);
                        water_upload_required = true;
                    }
                    if (hydrology_debug) {
                        benchmark_water_hydrology_executed = true;
                        terrain_water_publish(true);
                        hydrology.rebuild(terrain_heightfield);
                        water_geography = terrain::WaterGeographySnapshot::build(terrain_heightfield, hydrology.snapshot());
                        refresh_terrain_visual(camera.world_height, 0U);
                        water_cache.rebuild_resident(terrain_heightfield, hydrology.snapshot(), &water_geography);
                        water_stream_pending.clear();
                        water_upload_required = true;
                        terrain_upload_required = true;
                    }
                }
                }
                // Derived terrain meshes are generated off the render thread.
                // Pump every detailed frame, not only residency-change frames,
                // so bounded work and coherent layout transitions converge.
                if (graphics::metro_draw_detailed_terrain(zoom_band) && !hydrology_debug)
                    pump_async_terrain_render();
                if (!graphics::metro_draw_detailed_water(zoom_band) && prepared_landscape_covers_view &&
                    (!water_cache.pages().empty() || !water_stream_pending.empty())) {
                    // The raised per-page water mesh is a Close-only detail layer.
                    // Block and farther bands get continuous water from the bounded
                    // Overview material, so retaining or streaming invisible page
                    // buffers would create resources in proportion to camera travel.
                    water_cache = {};
                    water_stream_pending.clear();
                    water_upload_required = true;
                }
                if (graphics::metro_draw_detailed_water(zoom_band) && !hydrology_debug &&
                    water_cache.pages().empty() && water_stream_pending.empty()) {
                    // Returning from Block/District to Close must repopulate the
                    // raised detail layer even when all terrain pages stayed
                    // resident while that invisible cache was released.
                    for (const auto* page : terrain_heightfield.resident_pages()) {
                        water_stream_pending.insert(page->coord);
                    }
                }
                if (!graphics::metro_draw_detailed_terrain(zoom_band) && prepared_landscape_covers_view &&
                    (!terrain_cache.pages().empty() || !water_cache.pages().empty() ||
                        !terrain_render_in_flight.empty())) {
                    // City and Metropolitan render the bounded Overview surface.
                    // Release the last detailed residency set instead of retaining
                    // invisible DEFAULT buffers until the player zooms back in.
                    reset_async_terrain_render();
                    terrain_cache = {};
                    water_cache = {};
                    water_stream_pending.clear();
                    terrain_upload_required = true;
                    water_upload_required = true;
                }
                frame_phases.terrain_stream_cpu_ms = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - terrain_stream_started).count();
                desired_metro_stage_hash.reset();
#include "engine/app/main_parts/frame_metro_overview.inc"
                const auto water_stream_started=std::chrono::steady_clock::now();
                const bool stream_water=graphics::metro_draw_detailed_water(zoom_band) && !hydrology_debug;
                if (auto ready=water_stream_worker.poll()) {
                    bool water_accepted=false;
                    for (auto& page:ready->pages) {
                        if (!stream_water || ready->epoch!=terrain_generation_epoch ||
                            !terrain_heightfield.find_page(page.id)) continue;
                        bool current=ready->content==terrain_heightfield.render_content_hash();
                        for (int z=-1;z<=1 && current;++z) for (int x=-1;x<=1 && current;++x) {
                            const terrain::TerrainPageCoord coord{page.id.x+x,page.id.z+z};
                            const auto* before=ready->terrain->find_page(coord);
                            const auto* now=terrain_heightfield.find_page(coord);
                            current=before && now && before->version==now->version;
                        }
                        if (current) {
                            // One sorted view rebuild per batch, not per page.
                            water_cache.accept_streamed(std::move(page),false);
                            water_accepted=true;
                            water_upload_required=true;
                        } else water_stream_pending.insert(page.id);
                    }
                    if (water_accepted) water_cache.publish_streamed();
                }
                if (stream_water && !water_stream_worker.busy() && !water_stream_pending.empty()) {
                    graphics::WaterStreamJob job;
                    job.epoch=terrain_generation_epoch;
                    job.content=terrain_heightfield.render_content_hash();
                    const auto center=terrain_heightfield.page_coord(stream_center_x,stream_center_z);
                    // One bounded snapshot feeds a batch; expensive hydrology and
                    // shoreline tessellation never execute on the input thread.
                    for (unsigned count=0;count<4 && !water_stream_pending.empty();++count) {
                        const auto best=std::min_element(water_stream_pending.begin(),water_stream_pending.end(),
                            [&](const auto& a,const auto& b) {
                                const auto distance=[&](const auto& p) {
                                    const auto dx = static_cast<double>(p.x) - center.x;
                                    const auto dz = static_cast<double>(p.z) - center.z;
                                    return dx * dx + dz * dz;
                                };
                                return distance(a)<distance(b);
                            });
                        const auto coord=*best;
                        water_stream_pending.erase(best);
                        bool halo_ready=true;
                        for (int z=-1;z<=1;++z) for (int x=-1;x<=1;++x)
                            halo_ready=halo_ready && terrain_heightfield.find_page({coord.x+x,coord.z+z});
                        if (halo_ready) job.coords.push_back(coord);
                    }
                    if (!job.coords.empty()) {
                        // A water page reads its 3x3 halo and nearby shoreline probes.
                        // Copying the whole residency set for every batch cost ~10% of
                        // the main thread at Close zoom; copy a 3-page margin instead.
                        auto low=job.coords.front(),high=low;
                        for (const auto c:job.coords) {
                            low.x=std::min(low.x,c.x);low.z=std::min(low.z,c.z);
                            high.x=std::max(high.x,c.x);high.z=std::max(high.z,c.z);
                        }
                        const double extent=terrain_heightfield.page_extent();
                        job.terrain=terrain_heightfield.render_region_snapshot(
                            (low.x-3.0)*extent,(low.z-3.0)*extent,(high.x+4.0)*extent-1e-3,(high.z+4.0)*extent-1e-3);
                        water_stream_worker.submit(std::move(job));
                    }
                }
                frame_phases.water_stream_cpu_ms=std::chrono::duration<double,std::milli>(
                    std::chrono::steady_clock::now()-water_stream_started).count();
                if (window.consume_key(VK_DELETE) && civic_placement_mode && direct_building_selection.empty()) {
                    std::optional<civic::CivicFacilityId> nearest;
                    double nearest_distance = std::numeric_limits<double>::infinity();
                    for (const auto& facility : visual_civic.facilities()) {
                        const auto distance = std::hypot(facility.x - cursor.x,
                            facility.z - cursor.y);
                        if (distance < nearest_distance) { nearest_distance = distance; nearest = facility.id; }
                    }
                    if (nearest && nearest_distance <= 1.5) {
                        visual_civic.remove_facility(*nearest);
                        core::log_format(core::LogLevel::Info, "Removed civic facility {}", *nearest);
                        (void)rebuild_authored_buildings();
                        append_visual_scene_building();
                        building_upload_required = true;
                        preview_upload_required = true;
                    }
                } else if (window.consume_key(VK_DELETE) && zoning_mode) {
                    if (zoning.remove_at(cursor.x, cursor.y)) {
                        core::log_format(core::LogLevel::Info, "Removed zoning designation at ({:.1f}, {:.1f})", cursor.x, cursor.y);
                        refresh_zoned_parcels();
                        preview_upload_required = true;
                    }
                } else if (window.consume_key(VK_DELETE) && selected) {
                    player_commands.enqueue(ui::RemoveRoadCommand{*selected});
                }
                bool world_click = window.consume_left_click();
                if(world_click && selection_diagnostics) core::log_format(core::LogLevel::Info,
                    "Selection diagnostic click: x={} y={} allowed={} priority={} tool={} municipal={} ui_capture={}",
                    window.mouse_x(),window.mouse_y(),world_input_allowed,simulation_priority_mode,
                    static_cast<unsigned>(player_ui.tool),municipal_brush.active,player_ui.ui_capture);
                if (!world_input_allowed) world_click = false;
                if(simulation_priority_mode)world_click=false;
                // Committing a build reads hydrology / water geography: wait for the worker first.
                if (world_click) terrain_water_publish(true);
                if (world_click) player_ui.ui_capture = false;
                if(transport::regional_placement_tool(regional_transport_tool)) {
                    const std::array<double,4> regional_cursor{cursor.x,cursor.y,regional_transport_rotation,static_cast<double>(regional_transport_tool)};
                    if(regional_cursor!=regional_transport_preview_cursor){preview_upload_required=true;regional_transport_preview_cursor=regional_cursor;}
                }
                if (world_click && regional_transport_tool>=0) {
                    regional_transport_click(cursor.x,cursor.y);world_click=false;preview_upload_required=true;
                }
                if (world_click && municipal_brush.active) {
                    begin_municipal_stroke(cursor.x, cursor.y, municipal_brush.erase);
                    preview_upload_required = true;
                    world_click = false;
                }
                if (world_click && area_tool.active) {
                    if (terrain_pick.status == terrain::TerrainSampleStatus::Resident) area_click(area_tool.cursor);
                    else area_tool.status = "Terrain";
                    preview_upload_required = true; world_click = false;
                    last_ui_build_time = std::chrono::steady_clock::time_point::min();
                }
                // A single depth-ordered target drives passive hover and clicks.
                // Traffic/vegetation query published spatial buckets; train pose
                // candidates are checked at most every 70 ms or on a click.
                if (entity_pick_session_revision != news_session_revision) {
                    entity_pick_index.actors(inspectable_road_actors);
                    entity_pick_index.vegetation({});
                    station_pedestrian_pick_index.update(&cached_station_pedestrian_mesh,{});
                    station_ambient_pick_index.update(&renderer.rail_train_mesh_for_selection(),{});
                    entity_pick_session_revision=news_session_revision;
                    hovered_entity={}; hovered_actor.reset(); hovered_tree.reset(); hovered_static_individual.reset(); hovered_station_person.reset(); hovered_train.reset();
                    selected_tree.reset(); selected_train_geometry={};
                    selected_train_geometry_identity.reset();
                    hovered_train_geometry={};hovered_train_geometry_identity.reset();
                    cached_rail_object_ranges.clear();
                    world_selection.clear(); train_selection.clear(); player_ui.selected_entity.reset();
                    selected.reset(); road_cache.set_selected({}); page_upload_required=true;
                    entity_pick_checked_at={};
                }
                if(station_pedestrian_identity_epoch!=station_pedestrians.identity_epoch()) {
                    station_pedestrian_identity_epoch=station_pedestrians.identity_epoch();
                    station_pedestrian_pick_index.update(&cached_station_pedestrian_mesh,{});
                    if(hovered_station_person && hovered_station_person->source==1U) {
                        hovered_station_person.reset();hovered_entity={};entity_pick_checked_at={};
                    }
                    if(world_selection.current().kind==ui::SelectionKind::Pedestrian &&
                        world_selection.current().generation==1U) {
                        world_selection.clear();player_ui.selected_entity.reset();page_upload_required=true;
                    }
                    preview_upload_required=true;
                }
                if(observed_static_individual_revision!=static_individual_revision) {
                    observed_static_individual_revision=static_individual_revision;
                    if(hovered_static_individual) {hovered_static_individual.reset();hovered_entity={};}
                    entity_pick_checked_at={};preview_upload_required=true;page_upload_required=true;
                }
                if (world_selection.current()) {
                    const auto current=world_selection.current();
                    bool valid=world_selection.validate(parcel_buildings,road_source,rail_network);
                    if (valid && current.kind==ui::SelectionKind::Civic)
                        valid=std::any_of(visual_civic.facilities().begin(),visual_civic.facilities().end(),
                            [&](const auto& facility){return facility.id==current.id;});
                    if (valid && current.kind==ui::SelectionKind::Utility && current.generation!=0U)
                        valid=std::any_of(utility_facility_placements.begin(),utility_facility_placements.end(),
                            [&](const auto& facility){return facility.id==current.id &&
                                static_cast<std::uint32_t>(facility.kind)+1U==current.generation;});
                    if (valid && current.kind==ui::SelectionKind::Tree && current.generation==1U)
                        valid=landscape_tree_pick_index.find(current.id,1U)!=nullptr;
                    if (valid && current.kind==ui::SelectionKind::Tree && current.generation==2U)
                        valid=placed_tree_pick_index.find(current.id,2U)!=nullptr;
                    if (valid && current.kind==ui::SelectionKind::Tree && current.generation==3U)
                        valid=parcel_tree_pick_index.find(current.id,3U)!=nullptr;
                    if (valid && current.kind==ui::SelectionKind::Vehicle && current.generation==1U)
                        valid=landscape_vehicle_pick_index.find(current.id,1U)!=nullptr;
                    if (valid && current.kind==ui::SelectionKind::Vehicle && current.generation==2U)
                        valid=parcel_vehicle_pick_index.find(current.id,2U)!=nullptr;
                    if (valid && current.kind==ui::SelectionKind::Pedestrian && current.generation==4U)
                        valid=parcel_person_pick_index.find(current.id,4U)!=nullptr;
                    if (!valid) {
                        if(selection_diagnostics)core::log_format(core::LogLevel::Info,
                            "Selection diagnostic validation clear: kind={} id={} generation={} landscape_trees={} parcel_trees={} placed_trees={} ambient={} station_people={}",
                            static_cast<unsigned>(current.kind),current.id,current.generation,landscape_tree_pick_index.size(),
                            parcel_tree_pick_index.size(),placed_tree_pick_index.size(),station_ambient_pick_index.size(),station_pedestrian_pick_index.size());
                        world_selection.clear();player_ui.selected_entity.reset();selected.reset();
                        road_cache.set_selected({});page_upload_required=true;preview_upload_required=true;
                    }
                }
                const bool selection_was_enabled=selection_overlay_enabled;
                selection_overlay_enabled = !capture_without_interaction_overlays && game_active &&
                    !simulation_priority_mode && !train_cab_view && !photo_mode &&
                    !player_ui.overview_active && !municipal_brush.active && !area_tool.active && regional_transport_tool<0 &&
                    player_ui.screen == ui::UiScreen::City && terrain_tool_mode == TerrainToolMode::None &&
                    (player_ui.tool == ui::PlayerTool::Inspect || player_ui.tool == ui::PlayerTool::Select);
                bool world_hover_allowed=world_input_allowed;
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                world_hover_allowed=world_hover_allowed &&
                    (!web_ui_enabled || (web_world_hover && rml_world_hover));
#endif
                entity_hover_enabled = !capture_without_interaction_overlays && world_hover_allowed && (selection_overlay_enabled ||
                    (game_active && !simulation_priority_mode && !train_cab_view && !photo_mode &&
                        !player_ui.overview_active && !municipal_brush.active && player_ui.screen == ui::UiScreen::City &&
                        terrain_tool_mode == TerrainToolMode::None && player_ui.tool == ui::PlayerTool::Demolition));
                if(selection_was_enabled!=selection_overlay_enabled) preview_upload_required=true;
                const std::array<double,6> current_entity_ray{cursor_ray_origin[0],cursor_ray_origin[1],
                    cursor_ray_origin[2],cursor_ray_direction[0],cursor_ray_direction[1],cursor_ray_direction[2]};
                const auto pick_time=std::chrono::steady_clock::now();
                if (selection_overlay_enabled && !entity_hover_enabled && player_ui.speed!=ui::SimulationSpeed::Paused &&
                    ((world_selection.current().kind==ui::SelectionKind::Vehicle && world_selection.current().generation==0U) ||
                     (world_selection.current().kind==ui::SelectionKind::Pedestrian && world_selection.current().generation<4U) ||
                     train_selection.current()) &&
                    pick_time-selection_overlay_checked_at>=std::chrono::milliseconds(70)) {
                    selection_overlay_checked_at=pick_time;preview_upload_required=true;
                }
                const auto eye=camera.eye_position();
                const std::array<double,4> current_view{eye[0],eye[1],eye[2],camera.world_height};
                const bool view_changed=current_view!=entity_pick_view;
                if (!entity_hover_enabled) {
                    if (visible_hover_selection(hovered_entity) || hovered_train) preview_upload_required=true;
                    hovered_entity={}; hovered_actor.reset(); hovered_tree.reset(); hovered_static_individual.reset(); hovered_station_person.reset(); hovered_train.reset();
                    entity_pick_checked_at={};
                } else if (world_click || current_entity_ray != entity_pick_ray || view_changed ||
                    (camera.world_height < 200.0 &&
                     pick_time-entity_pick_checked_at >= std::chrono::milliseconds(70))) {
                    const auto previous_entity=hovered_entity;
                    const auto previous_train=hovered_train;
                    entity_pick_view=current_view;
                    entity_pick_checked_at=pick_time; entity_pick_ray=current_entity_ray;
                    hovered_entity={}; hovered_actor.reset(); hovered_tree.reset(); hovered_static_individual.reset(); hovered_station_person.reset(); hovered_train.reset();
                    double nearest=camera.detail_far_clip_distance();
                    const double ray_length_squared=cursor_ray_direction[0]*cursor_ray_direction[0]+
                        cursor_ray_direction[1]*cursor_ray_direction[1]+cursor_ray_direction[2]*cursor_ray_direction[2];
                    if (terrain_pick.status == terrain::TerrainSampleStatus::Resident && ray_length_squared>1e-9) {
                        const double ground_distance=((cursor.x-cursor_ray_origin[0])*cursor_ray_direction[0]+
                            (cursor_surface_elevation-cursor_ray_origin[1])*cursor_ray_direction[1]+
                            (cursor.y-cursor_ray_origin[2])*cursor_ray_direction[2])/ray_length_squared;
                        if (ground_distance>0.0) nearest=std::min(nearest,ground_distance+0.35);
                    }
                    if(world_click && selection_diagnostics) {
                        const auto width=std::max(1U,window.width()),height=std::max(1U,window.height());
                        const auto clip=camera.clip_rows(static_cast<double>(width)/height);
                        core::log_format(core::LogLevel::Info,
                            "Selection diagnostic ray: origin=({},{},{}) direction=({},{},{}) limit={} eye=({},{},{}) camera=({},{},{},{},{},{}) viewport={}x{}",
                            cursor_ray_origin[0],cursor_ray_origin[1],cursor_ray_origin[2],cursor_ray_direction[0],cursor_ray_direction[1],cursor_ray_direction[2],nearest,
                            eye[0],eye[1],eye[2],camera.center_x,camera.center_y,camera.world_height,camera.yaw,camera.pitch,camera.target_height,camera.vertical_fov,width,height);
                        station_ambient_pick_index.visit([&](const auto& visual,const auto& source) {
                            const auto part=graphics::individual_visual_mesh(source,visual);
                            double min_x=std::numeric_limits<double>::infinity(),min_y=min_x,max_x=-min_x,max_y=-min_x;
                            for(const auto& vertex:part.vertices) {
                                const double p[]{vertex.position[0]-camera.center_x,vertex.position[1],vertex.position[2]-camera.center_y,1.0};
                                const auto row=[&](unsigned offset) {return clip[offset]*p[0]+clip[offset+1U]*p[1]+clip[offset+2U]*p[2]+clip[offset+3U];};
                                const double w=row(12U);if(w<=1e-6)continue;
                                const double x=(row(0U)/w*.5+.5)*width,y=(.5-row(4U)/w*.5)*height;
                                min_x=std::min(min_x,x);max_x=std::max(max_x,x);min_y=std::min(min_y,y);max_y=std::max(max_y,y);
                            }
                            const auto exact=graphics::selection_mesh_ray(part,cursor_ray_origin,cursor_ray_direction,camera.detail_far_clip_distance());
                            const auto close=graphics::selection_mesh_near_ray(part,cursor_ray_origin,cursor_ray_direction,camera.detail_far_clip_distance(),100000.0);
                            core::log_format(core::LogLevel::Info,
                                "Selection diagnostic ambient: id={} source={} position=({},{},{}) min=({},{},{}) max=({},{},{}) vertices={} indices={} pixels=({},{},{},{}) exact={} exact_t={} near_t={} separation={}",
                                visual.id,visual.source,visual.position[0],visual.position[1],visual.position[2],
                                visual.minimum[0],visual.minimum[1],visual.minimum[2],visual.maximum[0],visual.maximum[1],visual.maximum[2],
                                part.vertices.size(),part.indices.size(),min_x,min_y,max_x,max_y,exact.has_value(),exact.value_or(-1.0),
                                close ? close->distance : -1.0,close ? close->separation : -1.0);
                        });
                    }
                    ui::SelectionRef building_target{};
                    double building_proxy_distance=nearest;
                    if (const auto* building=pick_building_from_ray(cursor_ray_origin,cursor_ray_direction)) {
                        const auto f=occupied_building_footprint(*building);
                        const double completed_height=std::max(2.8,double(std::max<std::uint16_t>(1U,building->floor_count))*3.2);
                        const double height=building->lifecycle==building::BuildingLifecycleState::UnderConstruction ?
                            std::max(2.5,completed_height*.45) : completed_height;
                        const app::TrainCarBox bounds{f.center_x,f.center_z,
                            terrain_heightfield.sample_render_height(f.center_x,f.center_z),f.rotation,f.width,f.depth,height};
                        if (const auto hit=app::intersect_train_box(bounds,cursor_ray_origin,cursor_ray_direction,nearest)) {
                            building_proxy_distance=*hit;
                            building_target={ui::SelectionKind::Building,building->id,building->generation};
                        }
                    }
                    // Bulldozer uses the same building target as its commit path;
                    // people, trains and procedural trees are not demolishable.
                    if (player_ui.tool != ui::PlayerTool::Demolition) {
                        if (auto hit=entity_pick_index.pick_actor(cursor_ray_origin,cursor_ray_direction,nearest,
                                renderer.road_actor_interpolation())) {
                            nearest=hit->distance;hovered_actor=*hit;
                            hovered_entity={graphics::road_actor_instance_template_is_vehicle(hit->group->template_key) ?
                                ui::SelectionKind::Vehicle : ui::SelectionKind::Pedestrian,hit->actor->stable_id,0U};
                        }
                        if (auto hit=regional_vehicle_pick_index.pick(cursor_ray_origin,cursor_ray_direction,nearest)) {
                            nearest=hit->distance;hovered_actor.reset();hovered_station_person.reset();hovered_static_individual=hit->visual;
                            hovered_entity={ui::SelectionKind::Vehicle,hit->visual.id,5U};
                        }
                        if (auto hit=station_pedestrian_pick_index.pick(cursor_ray_origin,cursor_ray_direction,nearest)) {
                            nearest=hit->distance;hovered_actor.reset();hovered_station_person=hit->visual;
                            hovered_entity={ui::SelectionKind::Pedestrian,hit->visual.id,hit->visual.source};
                        }
                        if (auto hit=station_ambient_pick_index.pick(cursor_ray_origin,cursor_ray_direction,nearest)) {
                            nearest=hit->distance;hovered_actor.reset();hovered_station_person=hit->visual;
                            hovered_entity={ui::SelectionKind::Pedestrian,hit->visual.id,hit->visual.source};
                        }
                        const auto static_hit=[&](const graphics::IndividualPickIndex& index,ui::SelectionKind kind) {
                            if(auto hit=index.pick(cursor_ray_origin,cursor_ray_direction,nearest)) {
                                nearest=hit->distance;hovered_actor.reset();hovered_station_person.reset();hovered_tree.reset();
                                hovered_static_individual=hit->visual;
                                hovered_entity={kind,hit->visual.id,hit->visual.source};
                            }
                        };
                        static_hit(landscape_vehicle_pick_index,ui::SelectionKind::Vehicle);
                        static_hit(parcel_vehicle_pick_index,ui::SelectionKind::Vehicle);
                        static_hit(parcel_person_pick_index,ui::SelectionKind::Pedestrian);
                        static_hit(parcel_tree_pick_index,ui::SelectionKind::Tree);
                        if (auto hit=graphics::metro_draw_vegetation(stable_metro_band)?
                            entity_pick_index.pick_tree(cursor_ray_origin,cursor_ray_direction,nearest,
                                camera.center_x,camera.center_y,
                                [&](const auto* tile){return renderer.vegetation_tile_pickable(tile);}) :
                            std::nullopt) {
                            nearest=hit->distance;hovered_actor.reset();hovered_station_person.reset();hovered_tree=*hit;
                            hovered_entity={ui::SelectionKind::Tree,hit->tree.stable_id,0U};
                        }
                        if (auto hit=landscape_tree_pick_index.pick(cursor_ray_origin,cursor_ray_direction,nearest)) {
                            nearest=hit->distance;hovered_actor.reset();hovered_station_person.reset();hovered_tree.reset();hovered_static_individual=hit->visual;
                            hovered_entity={ui::SelectionKind::Tree,hit->visual.id,1U};
                        }
                        if (auto hit=placed_tree_pick_index.pick(cursor_ray_origin,cursor_ray_direction,nearest)) {
                            nearest=hit->distance;hovered_actor.reset();hovered_station_person.reset();hovered_tree.reset();hovered_static_individual=hit->visual;
                            hovered_entity={ui::SelectionKind::Tree,hit->visual.id,2U};
                        }
                        if (graphics::metro_bounds_valid(cached_rail_render_bounds)) {
                            const auto pick_fleet=[&](const rail::RailVehicleRuntime& runtime,bool authored) {
                                const auto poses=runtime.poses();
                                for(std::size_t i=0;i<poses.size() && i<runtime.states().size();++i) {
                                    const auto& pose=poses[i];const auto status=runtime.states()[i].status;
                                    if(!pose.valid || (status!=rail::RailVehicleStatus::Running &&
                                        status!=rail::RailVehicleStatus::Dwelling && status!=rail::RailVehicleStatus::SignalHeld))continue;
                                    if(!graphics::train_ray_may_reach_formation(pose.x,pose.z,train_visual_length(pose.service_id)+8.0,
                                            cursor_ray_origin,cursor_ray_direction,nearest))continue;
                                    const auto identity=identity_for_train(runtime,pose,authored,i);
                                    if(!resolve_train_identity(identity))continue;
                                    visit_selected_train_boxes(ResolvedSelectedTrain{&runtime,i},authored,train_render_interpolation.alpha,
                                        &cached_rail_render_bounds,[&](const app::TrainCarBox& box) {
                                            if(auto distance=app::intersect_train_box(box,cursor_ray_origin,cursor_ray_direction,nearest);
                                                distance && *distance<nearest) {
                                                nearest=*distance;hovered_train=identity;hovered_entity={};
                                                hovered_actor.reset();hovered_station_person.reset();hovered_tree.reset();hovered_static_individual.reset();
                                            }
                                        });
                                }
                            };
                            if(rail_vertical_slice.train_visible() && rail_vertical_slice.train_vehicle_runtime())
                                pick_fleet(*rail_vertical_slice.train_vehicle_runtime(),true);
                            pick_fleet(generic_rail_vehicle_runtime,false);
                        }
                        // A person can be only a handful of pixels wide. If no
                        // exact object was hit, allow a small screen-space miss
                        // against real pedestrian triangle edges before falling
                        // through to the station/road behind them.
                        if(!hovered_entity && !hovered_train) {
                            const double radius=std::clamp(camera.world_height /
                                static_cast<double>(std::max(1U,window.height()))*4.0,0.025,0.8);
                            double separation=radius;
                            if(const auto hit=entity_pick_index.pick_pedestrian_near(cursor_ray_origin,cursor_ray_direction,
                                    nearest,renderer.road_actor_interpolation(),separation)) {
                                separation=hit->separation;nearest=hit->hit.distance;hovered_actor=hit->hit;
                                hovered_entity={ui::SelectionKind::Pedestrian,hit->hit.actor->stable_id,0U};
                            }
                            const auto person_near=[&](const graphics::IndividualPickIndex& index,bool stationary) {
                                if(const auto hit=index.pick_near(cursor_ray_origin,cursor_ray_direction,nearest,separation)) {
                                    separation=hit->separation;nearest=hit->hit.distance;hovered_actor.reset();
                                    if(stationary){hovered_static_individual=hit->hit.visual;hovered_station_person.reset();}
                                    else {hovered_station_person=hit->hit.visual;hovered_static_individual.reset();}
                                    hovered_entity={ui::SelectionKind::Pedestrian,hit->hit.visual.id,hit->hit.visual.source};
                                }
                            };
                            person_near(station_pedestrian_pick_index,false);
                            person_near(station_ambient_pick_index,false);
                            person_near(parcel_person_pick_index,true);
                        }
                        if ((hovered_actor || hovered_station_person || hovered_tree || hovered_static_individual || hovered_train) && !underground_view) {
                            const auto road_hit=terrain::find_road_surface_ray(terrain_heightfield,road_source,
                                cursor_ray_origin,cursor_ray_direction,0.0,&terrain_road_dependencies);
                            if (road_hit && road_hit->ray_distance<nearest) {
                                hovered_entity={};hovered_actor.reset();hovered_station_person.reset();hovered_tree.reset();hovered_static_individual.reset();hovered_train.reset();
                            }
                        }
                    }
                    // A broad building footprint can include empty air around a
                    // person or car. Resolve only competing hits against the
                    // cached visible body before allowing that proxy to occlude.
                    if(building_target && building_proxy_distance<nearest) {
                        bool choose_building=!hovered_entity && !hovered_train;
                        if (!choose_building && world_click) if (const auto* body=selection_building_body(building_target))
                            choose_building=graphics::selection_mesh_ray(body->body,cursor_ray_origin,cursor_ray_direction,nearest).has_value();
                        if(choose_building) {
                            hovered_entity=building_target;hovered_actor.reset();hovered_station_person.reset();
                            hovered_tree.reset();hovered_static_individual.reset();hovered_train.reset();
                        }
                    }
                    if (!hovered_entity && !hovered_train) {
                        const auto inside=[&](const building::ParcelFootprint& f) {
                            const double dx=cursor.x-f.center_x,dz=cursor.y-f.center_z;
                            const double c=std::cos(f.rotation),s=std::sin(f.rotation);
                            return std::abs(dx*c+dz*s)<=f.width*.5+.5 &&
                                std::abs(-dx*s+dz*c)<=f.depth*.5+.5;
                        };
                        if (world_click) {
                            for (const auto& station : rail_network.stations()) {
                                const auto site=rail::rail_station_site_layout(station,rail_network.station_heading_radians(station.id));
                                if (std::any_of(site.protected_footprints().begin(),site.protected_footprints().end(),inside)) {
                                    hovered_entity={ui::SelectionKind::Station,station.id,0U};break;
                                }
                            }
                            if (!hovered_entity) for (const auto& depot : rail_network.depots()) {
                                if (inside(rail_depot_site(depot.x,depot.z,depot.heading_radians).footprint)) {
                                    hovered_entity={ui::SelectionKind::Depot,depot.id,0U};break;
                                }
                            }
                            if (!hovered_entity) for (const auto& facility : utility_facility_placements) {
                                if (inside({facility.x,facility.z,facility.width,facility.depth,facility.rotation})) {
                                    hovered_entity={ui::SelectionKind::Utility,facility.id,
                                        static_cast<std::uint32_t>(facility.kind)+1U};break;
                                }
                            }
                        }
                        if(!hovered_entity) for(const auto& facility:visual_civic.facilities()) {
                            const auto [width,depth]=civic_facility_dimensions(facility.service, facility.archetype);
                            if(inside({facility.x,facility.z,width,depth,facility.rotation})) {
                                hovered_entity={ui::SelectionKind::Civic,facility.id,0U};break;
                            }
                        }
                        if(world_click && !hovered_entity && player_ui.tool!=ui::PlayerTool::Demolition) {
                            const auto road = underground_view ? graphics::pick_tunnel_road_segment(road_source,terrain_heightfield,
                                    cursor,std::max(0.8,camera.world_height*.015)) : graphics::pick_road_segment(road_source,
                                    cursor,std::max(0.8,camera.world_height*.015));
                            if(road) hovered_entity={ui::SelectionKind::Road,*road,0U};
                        }
                    }
                    const auto selected_kind=world_selection.current().kind;
                    const auto selected_source=world_selection.current().generation;
                    const bool selected_moving=(selected_kind==ui::SelectionKind::Vehicle && selected_source==0U) ||
                        (selected_kind==ui::SelectionKind::Pedestrian && selected_source<4U) || train_selection.current().has_value();
                    const auto visible_hover = visible_hover_selection(hovered_entity);
                    if (visible_hover_selection(previous_entity)!=visible_hover || previous_train!=hovered_train ||
                        (view_changed && (visible_hover || world_selection.current() || hovered_train || train_selection.current())) ||
                        (player_ui.speed!=ui::SimulationSpeed::Paused && (hovered_actor || hovered_station_person || hovered_train || selected_moving)))
                        preview_upload_required=true;
                }
                if(world_click && selection_diagnostics)core::log_format(core::LogLevel::Info,
                    "Selection diagnostic resolved: hover={} id={} generation={} hover_enabled={} overlay_enabled={} tree={} person={} static={} ambient_count={} station_count={} landscape_trees={} parcel_trees={}",
                    static_cast<unsigned>(hovered_entity.kind),hovered_entity.id,hovered_entity.generation,
                    entity_hover_enabled,selection_overlay_enabled,hovered_tree.has_value(),hovered_station_person.has_value(),
                    hovered_static_individual.has_value(),station_ambient_pick_index.size(),station_pedestrian_pick_index.size(),
                    landscape_tree_pick_index.size(),parcel_tree_pick_index.size());
                if (world_click && entity_hover_enabled && player_ui.tool != ui::PlayerTool::Demolition) {
                    train_selection.clear();
                    if (hovered_train) {
                        train_selection.select(*hovered_train);
                        managed_rail_service=hovered_train->service_id;
                        world_selection.clear();player_ui.selected_entity.reset();
                        selected.reset();road_cache.set_selected({});player_ui.context_panel_open=false;
                        world_click=false;page_upload_required=true;preview_upload_required=true;
                    }
                }
                if (world_click && (road_upgrade_mode || rail_upgrade_mode)) {
                    update_network_upgrade(cursor, true, cursor_road_segment);
                    if (upgrade_valid) {
                        auto before = capture_infrastructure_history(true);
                        std::string error;
                        const auto applied = road_upgrade_mode ?
                            transport::apply_road_upgrade(road_source, corridor_runtime, road_upgrade_plan, &error) :
                            rail::apply_rail_upgrade(rail_network, rail_upgrade_plan, terrain_heightfield, &water_geography, &error);
                        if (applied) {
                            (void)record_construction_expense(road_upgrade_mode ? "道路更新" : "線路更新", upgrade_cost);
                            if (road_upgrade_mode) {
                                road_cache.set_corridor_bindings(corridor_runtime.bindings());
                                road_cache.mark_modified(road_upgrade_plan.segment);
                                terrain_road_dependencies.update_segment(terrain_heightfield, road_source, road_upgrade_plan.segment);
                                pending_traffic_invalidation.push_back(road_upgrade_plan.segment);
                                schedule_routing_rebuild();
                                geometry_dirty = true;
                                refresh_regional_transport(true);
                            }
                            refresh_zoned_parcels();
                            push_infrastructure_history(std::move(before));
                            notification_feed.push(road_upgrade_mode ? "Road upgraded" : "Track upgraded",
                                ui::NotificationSeverity::Info, utility_tick);
                        } else {
                            notification_feed.push(error.empty() ? "Upgrade rejected" : error,
                                ui::NotificationSeverity::Warning, utility_tick);
                            audio_bridge.command_failed(road_upgrade_mode ?
                                audio::PlayerAudioAction::Road : audio::PlayerAudioAction::Rail,
                                utility_tick);
                        }
                    } else {
                        notification_feed.push(upgrade_reason, ui::NotificationSeverity::Warning, utility_tick);
                        audio_bridge.command_failed(road_upgrade_mode ?
                            audio::PlayerAudioAction::Road : audio::PlayerAudioAction::Rail,
                            utility_tick);
                    }
                    upgrade_cache_key.clear();
                    update_network_upgrade(cursor, true, cursor_road_segment);
                    world_click = false;
                }
                if (world_click && terrain_tool_mode != TerrainToolMode::None) {
                    if (terrain_tool_mode == TerrainToolMode::Slope) {
                        if (!terrain_slope_start) {
                            terrain_slope_start = cursor;
                            terrain_slope_start_height = cursor_surface_elevation;
                            preview_upload_required = true;
                        } else {
                            current_terrain_brush.center_x = terrain_slope_start->x;
                            current_terrain_brush.center_z = terrain_slope_start->y;
                            current_terrain_brush.target_height = terrain_slope_start_height;
                            current_terrain_brush.end_x = cursor.x;
                            current_terrain_brush.end_z = cursor.y;
                            current_terrain_brush.end_height = cursor_surface_elevation;
                            auto edit = terrain::apply_terrain_brush(
                                terrain_heightfield, current_terrain_brush);
                            if (edit.success) {
                                terrain_edit_history.push(edit.delta);
                                refresh_after_terrain_edit(edit);
                            } else {
                                notification_feed.push(edit.error, ui::NotificationSeverity::Warning, utility_tick);
                            }
                            terrain_slope_start.reset();
                        }
                    } else {
                        terrain_stroke_delta = {};
                        if (terrain_tool_mode == TerrainToolMode::Level) {
                            terrain_level_height = cursor_surface_elevation;
                            current_terrain_brush.target_height = *terrain_level_height;
                        }
                        current_terrain_brush.center_x = cursor.x;
                        current_terrain_brush.center_z = cursor.y;
                        current_terrain_brush.end_x = cursor.x;
                        current_terrain_brush.end_z = cursor.y;
                        auto edit = terrain::apply_terrain_brush(
                            terrain_heightfield, current_terrain_brush);
                        if (edit.success) {
                            terrain::merge_terrain_deltas(terrain_stroke_delta, edit.delta);
                            refresh_after_terrain_edit(edit);
                        }
                        terrain_pointer_active = true;
                        last_terrain_stroke_point = cursor;
                    }
                    world_click = false;
                }
                if (world_click && player_ui.tool == ui::PlayerTool::Props) {
                    if (prop_remove && prop_remove_target) {
                        placed_props.erase(placed_props.begin() + static_cast<std::ptrdiff_t>(*prop_remove_target));
                        props_dirty = true;
                        prop_remove_target.reset();
                    } else if (prop_mode && prop_preview_valid) {
                        if (prop_row_mode && !prop_row_start) {
                            prop_row_start = transport::RoadWorldPosition{prop_preview.x,prop_preview.z};
                        } else if (world::place_prop_batch(placed_props,prop_candidates)) {
                            props_dirty = true;
                            prop_row_start.reset();
                        }
                    } else if (prop_mode) {
                        notification_feed.push("Props: all points need clear, dry ground. Max 128 per row / 2000 total.",
                            ui::NotificationSeverity::Warning, utility_tick);
                    }
                    preview_upload_required = true;
                    world_click = false;
                }
#include "engine/app/main_parts/frame_world_click_inspect.inc"
                if (terrain_pointer_active && terrain_tool_mode != TerrainToolMode::None &&
                    terrain_tool_mode != TerrainToolMode::Slope) {
                    if (window.left_button_down()) {
                        const auto spacing = std::max(0.30, terrain_brush_radius * 0.12);
                        if (std::hypot(cursor.x - last_terrain_stroke_point.x,
                            cursor.y - last_terrain_stroke_point.y) >= spacing) {
                            current_terrain_brush.center_x = cursor.x;
                            current_terrain_brush.center_z = cursor.y;
                            current_terrain_brush.end_x = cursor.x;
                            current_terrain_brush.end_z = cursor.y;
                            if (terrain_level_height)
                                current_terrain_brush.target_height = *terrain_level_height;
                            auto edit = terrain::apply_terrain_brush(
                                terrain_heightfield, current_terrain_brush);
                            if (edit.success) {
                                terrain::merge_terrain_deltas(terrain_stroke_delta, edit.delta);
                                refresh_after_terrain_edit(edit);
                            }
                            last_terrain_stroke_point = cursor;
                        }
                    } else {
                        terrain_edit_history.push(std::move(terrain_stroke_delta));
                        terrain_stroke_delta = {};
                        terrain_pointer_active = false;
                        terrain_level_height.reset();
                        preview_upload_required = true;
                    }
                }
                constexpr auto terrain_dependency_idle_delay = std::chrono::milliseconds(120);
                if (!terrain_pointer_active && !pending_terrain_refresh.pages.empty() &&
                    std::chrono::steady_clock::now() - pending_terrain_refresh.last_edit >=
                        terrain_dependency_idle_delay) {
                    flush_terrain_edit_dependencies();
                }
                terrain_water_publish(false);
                if (municipal_brush.active) {
                    municipal_brush.hover = std::pair{cursor.x, cursor.y};
                    const auto now = std::chrono::steady_clock::now();
                    const bool painted = municipal_brush.pointer && continue_municipal_stroke(cursor.x, cursor.y);
                    if (municipal_brush.pointer && !window.left_button_down()) {
                        finish_municipal_stroke();
                        preview_upload_required = true;
                    } else if ((painted || !municipal_brush.pointer) &&
                        now - municipal_brush.last_preview >= std::chrono::milliseconds(40)) {
                        // Live stroke and brush-ring preview, bounded to ~25 Hz.
                        municipal_brush.last_preview = now;
                        preview_upload_required = true;
                    }
                }
                if (zoning_pointer_active && zoning_mode) {
                    zoning_tool.move(cursor.x, cursor.y);
                    if (!window.left_button_down()) {
                        const auto painted = zoning_tool.finish();
                        zoning_pointer_active = false;
                        if (painted.valid) {
                            if (!zoning_erase && !painted.cells.empty()) {
                                ui::ApplyZoneCommand command{};
                                command.area = painted.area;
                                command.type = zoning_type;
                                command.auto_allowed_mask = auto_zoning_mask;
                                command.density = zoning_density;
                                command.areas = painted.cells;
                                player_commands.enqueue(std::move(command));
                            } else if (zoning_erase && !painted.cells.empty()) {
                                ui::ClearZoneCommand command{};
                                command.areas = painted.cells;
                                player_commands.enqueue(std::move(command));
                            }
                        }
                        preview_upload_required = true;
                    }
                }
                // Menus and modal screens must be quiescent.  Before this gate the
                // economy/finance systems advanced while the application was still
                // sitting on Main Menu, so a user could enter New Game with a
                // pre-aged city and autosave timing already consumed.
                // Simulation ticks are deliberately decoupled from render frames.  Running
                // a full city update once per frame made 1x speed mean 60+ simulation
                // ticks/second on a 60 Hz display, leaving too little time for rendering.
                constexpr double simulation_tick_period = fixed_simulation_tick_seconds;
                // x100 at 60 FPS requires about 33 fixed 20 Hz simulation ticks per
                // rendered frame.  Keep headroom for frame-time variation without
                // allowing an unlimited catch-up spiral after a long stall.
                constexpr std::uint8_t maximum_simulation_steps_per_frame = 64U;
                auto speed = (!startup_loading_active && game_active && ui::screen_allows_simulation(player_ui.screen))
                    ? ui::simulation_speed_multiplier(player_ui.speed) : 0U;
                // Count active play, not accelerated city ticks. Pauses,
                // menus, loading, and ending screens leave the clock still.
                const bool demo_clock_running = speed != 0U && !web_pause_menu_open &&
                    game_session.rules().mode == game::GameMode::Demo;
                if (demo_clock_running && demo_clock_was_running) {
                    game_session.advance_demo_play_time(
                        std::chrono::duration_cast<std::chrono::microseconds>(
                            std::chrono::duration<double>(raw_frame_delta)));
                }
                demo_clock_was_running = demo_clock_running;
                if (game_active && game_session.demo_limit_reached()) {
                    if (product_autosave_allowed &&
                        player_ui.screen != ui::UiScreen::DemoEnding)
                        (void)save_active_city();
                    player_ui.screen = ui::UiScreen::DemoEnding;
                    player_ui.speed = ui::SimulationSpeed::Paused;
                    demo_clock_was_running = false;
                    speed = 0U;
                }
                if (native_glass_benchmark || (perf_warmup_paused && !perf_warmup_released)) speed = 0U;
                if (mv_path && !startup_loading_active && game_active) speed = mv_path->sim_speed > 0.0 ? 1U : 0U;
                perf_frame_requested_speed = speed;
                if (mv_path) {
                    if (mv_step && mv_frame != 0U && !startup_loading_active && game_active)
                        simulation_accumulator += mv_path->sim_speed / mv_path->fps;
                } else if (speed == 0U) {
                    simulation_accumulator = 0.0;
                } else {
                    simulation_accumulator = game::simulation_time_budget(
                        simulation_accumulator, raw_frame_delta, speed,
                        simulation_tick_period, maximum_simulation_steps_per_frame);
                }
                std::uint8_t simulation_steps = 0U;
                while (simulation_accumulator >= simulation_tick_period &&
                    simulation_steps < maximum_simulation_steps_per_frame) {
                    simulation_accumulator -= simulation_tick_period;
                    ++simulation_steps;
                }
                if (city_soak) {
                    const auto period = static_cast<std::uint64_t>(game::realtime_ticks_per_city_month);
                    const auto next_month = (utility_tick / period + 1U) * period;
                    simulation_steps = static_cast<std::uint8_t>(std::min<std::uint64_t>(64U,
                        std::min(city_soak_end, next_month) - utility_tick));
                }
                if (roads_zones_gate_requested && !roads_zones_gate.finished()) {
                    const auto next_month = (utility_tick / tenk_gate::ticks_per_month + 1U) * tenk_gate::ticks_per_month;
                    simulation_steps = static_cast<std::uint8_t>(std::min<std::uint64_t>(64U, next_month - utility_tick));
                }
                // Synchronize even while paused. A newly commissioned service
                // therefore materializes its first consist at the platform in
                // the same frame instead of waiting for simulation time to move.
                if (rail_vertical_slice.visible_train_service_id() != 0U) {
                    const auto& stock = rail_vertical_slice.train_spec();
                    (void)rail_network.set_service_formation(stock.service_id,
                        rail::make_rail_vehicle_motion_spec(stock), stock.capacity);
                }
                if (const auto rejected = generic_rail_vehicle_runtime.synchronize_services(
                        rail_network, rail::default_rail_service_motion_spec,
                        rail_vertical_slice.visible_train_service_id())) {
                    core::log_format(core::LogLevel::Warning,
                        "Generic rail fleet rejected service {}: {}",
                        rejected->service_id,
                        rail::rail_vehicle_bind_status_message(rejected->status));
                }
                // Route edits must be reflected while paused too. This is a
                // revision-cached presentation sync, never a demand update.
                if (simulation_steps == 0U) {
                    synchronize_station_pedestrians();
                }
                frame_simulation_diagnostics = {};
                const bool measure_simulation = render_benchmark || !perf_capture_path.empty() || shipping_settings.performance_overlay ||
                    (roads_zones_gate_requested && roads_zones_expand);
                if (measure_simulation && simulation_steps != 0U) {
                    frame_simulation_diagnostics.first_tick = utility_tick + 1U;
                    frame_simulation_diagnostics.last_tick = utility_tick + simulation_steps;
                }
                const auto simulation_started = std::chrono::steady_clock::now();
                frame_phases.pre_sim_ms = std::chrono::duration<double, std::milli>(
                    simulation_started - frame_time).count();
                const auto simulation_thread_cpu_started =
                    measure_simulation && simulation_steps != 0U ? current_thread_cpu_time() : std::nullopt;
                const auto measure_simulation_phase = [&](double& elapsed_ms, auto&& work) {
                    if (!measure_simulation) {
                        std::forward<decltype(work)>(work)();
                        return;
                    }
                    const auto started = std::chrono::steady_clock::now();
                    std::forward<decltype(work)>(work)();
                    elapsed_ms += std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - started).count();
                };
                pump_routing_compile();
                bool frame_parcel_visual_update_required = false;
                bool frame_power_distribution_update_required = false;
                // Reuse between frames only while the authoritative parcel
                // state and edit generation match. Tick/command/load changes
                // are observed before the next consumer, including mid-batch.
                const auto completed_capacity_for_batch = [&]() -> const auto& {
                    const auto revision = parcel_buildings.completed_capacity_revision();
                    const auto hash = revision.value_or(0);
                    if (!revision || !runtime_completed_capacity ||
                        runtime_completed_capacity->jobs.size() != parcel_buildings.chunk_count() ||
                        runtime_capacity_state_hash != hash ||
                        runtime_capacity_edit_generation != metro_edit_generation) {
                        runtime_completed_capacity = parcel_buildings.completed_capacities_by_chunk();
                        runtime_capacity_state_hash = hash;
                        runtime_capacity_edit_generation = metro_edit_generation;
                    }
                    return *runtime_completed_capacity;
                };
                const auto completed_jobs_for_batch = [&]() -> const auto& {
                    return completed_capacity_for_batch().jobs;
                };
                const auto completed_housing_for_batch = [&]() -> const auto& {
                    return completed_capacity_for_batch().residential;
                };
                std::vector<economy::JobCapacityInput> job_capacity_inputs;
                // Economy ticking only reads this input. Install once per
                // batch, and again after a parcel mutation, not every sim step.
                bool batch_job_capacity_installed = false;
                frame_phases.diagnostic_tick_begin = utility_tick;
                frame_phases.diagnostic_rendered_frame = rendered_frames + 1U;
                frame_phases.diagnostic_planned_steps = simulation_steps;
                // Explicit diagnostic8/12 override retains same-build A/B.
                // Default production policy borrows at most4ms under slow GPU.
                frame_phases.diagnostic_batch_budget_ms = simulation_priority_mode ? 20.0 :
                    (speed >= 10U && perf_simulation_budget_override_ms != 0U ?
                        static_cast<double>(perf_simulation_budget_override_ms) :
                        game::simulation_batch_wall_budget_ms(false, speed, previous_render_metrics.gpu_frame_ms));
#include "engine/app/main_parts/frame_simulation_step.inc"
                // Simulation can advance dozens of fixed ticks in one rendered
                // frame at x100. Only the final parcel state is visible, so
                // project and upload it once after catch-up instead of rebuilding
                // every intermediate building mesh.
                measure_simulation_phase(frame_simulation_diagnostics.visual_projection_ms, [&] {
                    const auto measure_visual_detail = [&](double& elapsed_ms, auto&& work) {
                        if (!measure_simulation) {
                            std::forward<decltype(work)>(work)();
                            return;
                        }
                        const auto started = std::chrono::steady_clock::now();
                        std::forward<decltype(work)>(work)();
                        elapsed_ms += std::chrono::duration<double, std::milli>(
                            std::chrono::steady_clock::now() - started).count();
                    };
                    // Service connectivity is authoritative, not visual: newly
                    // completed buildings must receive it even without 3D.
                    measure_visual_detail(frame_simulation_diagnostics.visual_utility_ms, [&] {
                        if(frame_parcel_visual_update_required && frame_power_distribution_update_required && !catalog_visual_capture && !road_distribution.enabled)
                            (void)refresh_utility_coverage();
                        if (road_distribution.enabled && frame_power_distribution_update_required) configure_road_utility_demand();
                    });
                    if(simulation_priority_mode && frame_parcel_visual_update_required)deferred_city_visuals=true;
                    if (!simulation_priority_mode && (frame_parcel_visual_update_required || deferred_city_visuals || building_base_worker.busy() || construction_update) && !catalog_visual_capture) {
                        const auto previous_revision = authored_building_revision;
                        const bool previously_valid = authored_building_revision_valid;
                        bool rebuild_ok = false;
                        measure_visual_detail(frame_simulation_diagnostics.visual_rebuild_ms,
                            [&] { rebuild_ok = rebuild_authored_buildings(); });
                        // Rebuilding already projects fallbacks using the IDs of
                        // bodies that actually fit the terrain/mesh budget.
                        const bool projected_by_rebuild = rebuild_ok && authored_building_revision_valid &&
                            (!previously_valid || previous_revision != authored_building_revision);
                        // An unchanged, fully authored city has no fallback
                        // instances to update. Avoid re-scanning every building
                        // and submitting empty pages on occupancy-only ticks.
                        const bool reuse_empty_projection = tiled_building_updates || (rebuild_ok && authored_building_revision_valid &&
                            !projected_by_rebuild && visual_scene != L"building-slope" &&
                            authored_building_metrics.rendered_building_ids.size() == parcel_buildings.metrics().building_count &&
                            std::all_of(parcel_visual_pages.begin(), parcel_visual_pages.end(),
                                [](const auto& page) { return page.instances.empty(); }));
                        if (reuse_empty_projection) {
                            for (auto& page : parcel_visual_pages)
                                page.input_hash = parcel_buildings.metrics().state_hash;
                        } else {
                            bool projection_changed = projected_by_rebuild;
                            if (!projected_by_rebuild) {
                                measure_visual_detail(frame_simulation_diagnostics.visual_prepare_ms, [&] {
                                    graphics::prepare_parcel_buildings(parcel_buildings,
                                        building_projection.assets(), utility_tick, &terrain_heightfield,
                                        authored_building_revision_valid ? &authored_building_metrics.rendered_building_ids : nullptr,
                                        fallback_grounding, pending_parcel_projection);
                                });
                                measure_visual_detail(frame_simulation_diagnostics.visual_equal_ms, [&] {
                                    projection_changed = !parcel_projection_cache_valid ||
                                        !graphics::equivalent_parcel_building_projection(
                                            cached_parcel_projection, pending_parcel_projection);
                                });
                                if (projection_changed) {
                                    measure_visual_detail(frame_simulation_diagnostics.visual_materialize_ms, [&] {
                                        parcel_visual_pages = graphics::materialize_parcel_buildings(
                                            pending_parcel_projection,
                                            parcel_buildings.metrics().state_hash);
                                        std::swap(cached_parcel_projection, pending_parcel_projection);
                                        parcel_projection_cache_valid = true;
                                    });
                                } else {
                                    for (auto& page : parcel_visual_pages)
                                        page.input_hash = parcel_buildings.metrics().state_hash;
                                }
                            }
                            if (projection_changed) {
                                measure_visual_detail(frame_simulation_diagnostics.visual_append_upload_ms, [&] {
                                    append_visual_scene_building();
                                    building_upload_required = true;
                                });
                            }
                        }
                        deferred_city_visuals=false;
                    }
                });
                frame_simulation_diagnostics.parcel_projection_ms =
                    frame_simulation_diagnostics.parcel_updates_ms +
                    frame_simulation_diagnostics.visual_projection_ms;
                if (simulation_thread_cpu_started) {
                    const auto finished = current_thread_cpu_time();
                    if (finished && *finished >= *simulation_thread_cpu_started) {
                        frame_simulation_diagnostics.thread_cpu_sampled = true;
                        frame_simulation_diagnostics.thread_cpu_ms =
                            static_cast<double>(*finished - *simulation_thread_cpu_started) * 0.0001;
                    }
                }
                if (roads_zones_gate_requested && roads_zones_expand) roads_zones_cpu_accumulate(frame_simulation_diagnostics, simulation_steps);
                if (roads_zones_gate_requested) {
                    roads_zones_gate.poll_stop();
                    if (roads_zones_gate.finished()) {
                        roads_zones_checkpoint(true);
                        roads_zones_gate.write_result();
                        const auto code = roads_zones_gate.exit_code();
                        renderer.shutdown(); core::shutdown_logging(); return code;
                    }
                    if ((utility_tick % tenk_gate::ticks_per_month == 0U && utility_tick != roads_zones_last_checkpoint_tick) ||
                        roads_zones_gate.periodic_checkpoint_due()) {
                        roads_zones_checkpoint(false);
                        roads_zones_last_checkpoint_tick = utility_tick;
                    }
                    // CPU acceptance: preserve the normal fixed-tick body and message pump,
                    // skip presentation after each batch exactly as city_soak does.
                    continue;
                }
                if (city_soak) {
                    if (utility_tick % game::realtime_ticks_per_city_month == 0U) record_city_soak();
                    if (utility_tick >= city_soak_end) {
                        std::string save_error;
                        const auto city = capture_city_state();
                        const auto continuation_hash = persistence::simulation_continuation_hash(city.world);
                        const bool saved = save_manager.save_manual(city, {}, &save_error);
                        core::log_format(saved ? core::LogLevel::Info : core::LogLevel::Error,
                            "City soak finished tick={} saved={} continuationHash={} {}",
                            utility_tick, saved, continuation_hash, save_error);
                        city_soak_csv.close(); renderer.shutdown(); core::shutdown_logging(); return saved ? 0 : 6;
                    }
                    continue;
                }
                frame_simulation_steps = simulation_steps;
                if (simulation_steps != 0U) cached_traffic_statistics_valid = false;
                simulation_speed_meter.update(std::chrono::duration<double>(
                    std::chrono::steady_clock::now().time_since_epoch()).count(),
                    utility_tick, speed, fixed_simulation_tick_seconds);
                frame_phases.simulation_steps = simulation_steps;
                frame_phases.diagnostic_tick_end = utility_tick;
                last_simulation_ms = simulation_steps == 0U ? 0.0 :
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - simulation_started).count();
                // Construction and disasters can change clearance within a
                // catch-up batch. Reject stale connectors before rendering.
                synchronize_station_pedestrians();
                post_sim_started = std::chrono::steady_clock::now();
                frame_rail_slice_revision = rail_vertical_slice.revision();
                frame_rail_static_slice_revision =
                    rail_vertical_slice.static_visual_revision();
                frame_rail_train_visual_revision =
                    rail_vertical_slice.train_visual_revision();
                train_render_interpolation = game::train_render_interpolation(
                    train_render_interpolation, speed != 0U, simulation_steps != 0U,
                    simulation_accumulator / simulation_tick_period);
                const double rail_visual_interpolation = train_render_interpolation.alpha;
                if (render_benchmark && rail_vertical_slice.train_visible()) {
                    const auto poses = rail_vertical_slice.train_poses();
                    frame_rail_train_active = std::any_of(poses.begin(), poses.end(),
                        [](const rail::RailVehiclePose& pose) { return pose.valid && !pose.dwelling; });
                }
                if (train_cab_view) {
                    if (train_cab_identity && !resolve_train_identity(*train_cab_identity)) {
                        train_cab_previous_pose.reset();
                        train_cab_current_pose.reset();
                        train_cab_previous_eye_pose.reset();
                        train_cab_current_eye_pose.reset();
                    }
                    const auto view = train_cab_previous_pose && train_cab_current_pose ?
                        graphics::build_rail_cab_view(
                            train_cab_previous_eye_pose ? *train_cab_previous_eye_pose : *train_cab_previous_pose,
                            train_cab_current_eye_pose ? *train_cab_current_eye_pose : *train_cab_current_pose,
                            rail_visual_interpolation,
                            train_visual_length(train_cab_current_pose->service_id)) :
                        std::optional<graphics::RailCabView>{};
                    if (view) {
                        camera = view->camera;
                        train_cab_speed_kmh = view->speed_kmh;
                    } else {
                        camera = train_cab_return_camera;
                        train_cab_view = false;
                        train_cab_previous_pose.reset(); train_cab_identity.reset();
                        train_cab_current_pose.reset();
                        train_cab_previous_eye_pose.reset();
                        train_cab_current_eye_pose.reset();
                        train_cab_speed_kmh = 0.0;
                        notification_feed.push("前面展望を終了しました · 実車を追跡できません",
                            ui::NotificationSeverity::Warning, utility_tick);
                    }
                }
            }
