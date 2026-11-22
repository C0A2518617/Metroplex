            const auto started = std::chrono::steady_clock::now();
            loop_prefix_started = started;
            // Poll the latest pointer after GPU backpressure, rather than
            // rendering input sampled one fence wait earlier. Keep capture
            // callers and the simulation-only mode on their existing path.
            if ((interactive_window_mode || perf_ui_soak) && !simulation_priority_mode &&
                arguments.find(L"--perf-late-input-wait") == std::wstring::npos)
                renderer.prepare_input_frame();
            loop_input_wait_ms = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - started).count();
            const auto pump_started = std::chrono::steady_clock::now();
            const bool running = window.pump_messages();
            metroplex::app::stall_watchdog_beat();
            renderer.mark_input_sample();
            message_pump_ms = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - pump_started).count();
            return running;
        }()) {
#if !METROPLEX_RENDER_BENCHMARK
            if (interactive_window_mode && !automated_startup && !smoke_test &&
                window.minimized()) {
                last_frame_time = std::chrono::steady_clock::now();
                simulation_accumulator = 0.0;
                std::this_thread::sleep_for(std::chrono::milliseconds{50});
                continue;
            }
#endif
            parcel_buildings.set_current_calendar_year(static_cast<std::uint16_t>(
                std::clamp<std::uint64_t>(game_session.calendar().year, 1800U, 2500U)));
            if (startup_loading.cancelled()) throw StartupCancelled{};
            if (startup_loading_active && city_presentation_gate.expired(std::chrono::steady_clock::now()))
                throw std::runtime_error("City presentation timed out waiting for buildings, ground or interface (10 minutes)");
            if(game_active && ui::is_environment_view(player_ui.active_option) && environment_tick==std::numeric_limits<std::uint64_t>::max()) rebuild_environment();
            if(game_active && player_ui.active_option==ui::UiControlId::DataWaterPollution &&
                utility_tick/5!=water_overlay_tick) {
                preview_upload_required=true;water_overlay_tick=utility_tick/5;
            }
            if(achievement_gameplay_launch && game_session.achievements_eligible()) {
                steam_runtime.enable_achievement_writes();
                steam_runtime.submit_achievements(game_session.achievements_earned());
            }
            steam_runtime.pump();
            if(steam_requested && steam_runtime.status()!=observed_steam_status) {
                observed_steam_status=steam_runtime.status();
                core::log(core::LogLevel::Info,observed_steam_status);
            }
            if (poll_background_autosave(false)) {
                soak_last_save_ms = background_autosave_last_capture_ms +
                    background_autosave_last_write_ms;
            }
            soak_save_count = static_cast<unsigned>(background_autosave_successes);
            soak_save_failures = static_cast<unsigned>(background_autosave_failures);
            if (perf_ui_soak) {
                const double elapsed = perf_accumulator.wall_seconds;
                if (perf_info_cycle) {
                    constexpr std::array views{PerfInfoView::None,PerfInfoView::Economy,
                        PerfInfoView::LandValue,PerfInfoView::Power,PerfInfoView::None};
                    const auto stage=static_cast<std::size_t>(std::min(4.0,std::floor(elapsed/8.0)));
                    if(perf_info_target!=views[stage]) apply_perf_info_view(views[stage]);
                }
                const bool construction_cycle_complete = !perf_construction_cycle ||
                    construction_acceptance.stage == ConstructionAcceptanceStage::Completed;
                if (construction_cycle_complete && !perf_fixed_ui && elapsed >= soak_next_action) {
                    constexpr std::array controls{ui::UiControlId::CityScreen, ui::UiControlId::FinanceScreen,
                        ui::UiControlId::StatisticsScreen, ui::UiControlId::RailServicesScreen,
                        ui::UiControlId::NotificationsScreen, ui::UiControlId::Roads,
                        ui::UiControlId::Zoning, ui::UiControlId::InspectTool};
                    apply_ui_control(controls[soak_action % controls.size()]);
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                    (void)web_ui.exercise_test_control(soak_action % controls.size());
#endif
                    constexpr std::array speeds{ui::SimulationSpeed::One, ui::SimulationSpeed::Two,
                        ui::SimulationSpeed::Ten, ui::SimulationSpeed::Hundred};
                    if (perf_fixed_speed == 0U)
                        player_ui.speed = speeds[(soak_action / controls.size()) % speeds.size()];
                    ++soak_action; soak_next_action = elapsed + 10;
                }
                // Experience-course inputs own the camera. The background soak
                // orbit otherwise moves the picking ray between move and click.
                // Time-based motion owns the entire camera pose. The generic
                // soak orbit must not add a hidden zoom or sideways motion.
                if (perf_time_based_camera || perf_time_based_zoom) camera = soak_camera_origin;
                if (construction_cycle_complete && !experience_course && !perf_time_based_camera && !perf_time_based_zoom) {
                    camera.center_x = soak_camera_origin.center_x + 40 * std::sin(elapsed * .05);
                    camera.center_y = soak_camera_origin.center_y + 40 * std::cos(elapsed * .05);
                    camera.world_height = soak_camera_origin.world_height * (1 + .3 * std::sin(elapsed * .03));
                    camera.distance = soak_camera_origin.distance * (1 + .3 * std::sin(elapsed * .03));
                    if (perf_wide_pan) {
                        // Continuous 60 m/s district traversal, 3 km diameter.
                        // Keep height/angle fixed so LOD changes are caused by
                        // coverage travel, not an easier zoomed-out benchmark.
                        camera = soak_camera_origin;
                        camera.center_x += 1500.0 * std::sin(elapsed * perf_pan_speed / 1500.0);
                        camera.center_y += 1500.0 * (1.0 - std::cos(elapsed * perf_pan_speed / 1500.0));
                    }
                    if (arguments.find(L"--perf-city-loop") != std::wstring::npos) {
                        // 60 m/s, 3.6 km in 60 s, wholly within Shinkyo's authored
                        // city at the player origin. The old 1500 m arc leaves it.
                        camera = soak_camera_origin;
                        camera.center_x += 500.0 * std::sin(elapsed * perf_pan_speed / 500.0);
                        camera.center_y += 500.0 * (1.0 - std::cos(elapsed * perf_pan_speed / 500.0));
                    }
                    if (perf_still_camera || perf_static_scene) camera = soak_camera_origin;
                    if (arguments.find(L"--perf-pitch-sweep") != std::wstring::npos) {
                        camera = soak_camera_origin;
                        camera.allow_horizon = true;
                        camera.pitch = std::clamp(soak_camera_origin.pitch +
                            0.24 * std::sin(elapsed * 0.9), 0.05, 1.50);
                    }
                    if (arguments.find(L"--perf-zoom-sweep") != std::wstring::npos) {
                        camera.world_height = soak_camera_origin.world_height *
                            (1.0 + 0.8 * std::sin(elapsed * 0.9));
                        camera.distance = soak_camera_origin.distance *
                            (1.0 + 0.8 * std::sin(elapsed * 0.9));
                    }
                    if (arguments.find(L"--perf-lod-sequence") != std::wstring::npos &&
                        perf_ready_scene_frame && perf_lod_sequence_frame < 120U) {
                        // Advance the deterministic camera only after a capture
                        // was accepted, so slow readback cannot skip a boundary.
                        const double phase = static_cast<double>(perf_lod_sequence_frame) / 119.0;
                        const double scale = std::pow(16.0, .5 - .5 * std::cos(phase * 2.0 * std::numbers::pi_v<double>));
                        camera = soak_camera_origin;
                        // Diagnostic: rotate by a fixed pitch/yaw step per captured frame so temporal-AA
                        // stability can be measured against a straight edge trajectory.
                        static const double diag_pitch_step = [] {
                            wchar_t value[32]{};
                            return GetEnvironmentVariableW(L"METROPLEX_DIAG_ROTATE_PITCH", value, 32) ? std::wcstod(value, nullptr) : 0.0;
                        }();
                        static const double diag_yaw_step = [] {
                            wchar_t value[32]{};
                            return GetEnvironmentVariableW(L"METROPLEX_DIAG_ROTATE_YAW", value, 32) ? std::wcstod(value, nullptr) : 0.0;
                        }();
                        if (diag_pitch_step != 0.0 || diag_yaw_step != 0.0) {
                            camera.pitch += diag_pitch_step * static_cast<double>(perf_lod_sequence_frame);
                            camera.yaw += diag_yaw_step * static_cast<double>(perf_lod_sequence_frame);
                        } else {
                            camera.world_height *= scale;
                            camera.distance *= scale;
                        }
                    }
                }
                // Reproduce a player crossing multiple vegetation tiles and
                // then stopping. Begin only after the initial scene is ready;
                // the visual capture and capture-free timing use the same path.
                if (vegetation_stop_probe && perf_ready_scene_frame &&
                    rendered_frames >= *perf_ready_scene_frame + 30U) {
                    if (!vegetation_stop_start_frame)
                        vegetation_stop_start_frame = rendered_frames;
                    const auto probe_frame = rendered_frames - *vegetation_stop_start_frame;
                    const double travel = std::clamp(static_cast<double>(probe_frame) / 180.0,
                        0.0, 1.0);
                    const double smooth = travel * travel * (3.0 - 2.0 * travel);
                    camera = soak_camera_origin;
                    camera.center_x += 2048.0 * smooth;
                    camera.center_y += 512.0 * smooth;
                    camera.target_height = terrain_heightfield.sample_render_height(
                        camera.center_x, camera.center_y);
                    camera_velocity_x = camera_velocity_z = camera_zoom_velocity = 0.0;
                }
                // This diagnostic intentionally starts on the first ordinary
                // perf frame, before any overview/readiness warmup gate. Its
                // camera path drives terrain residency scheduling this frame.
                if (terrain_transition_probe) {
                    if (!terrain_transition_probe_state) {
                        terrain_transition_probe_state.emplace(camera.center_x,
                            camera.center_y,camera.world_height);
                        terrain_transition_probe_start_frame=rendered_frames;
                    }
                    const auto probe_frame=rendered_frames-terrain_transition_probe_start_frame;
                    const auto pose=terrain_transition_probe_state->pose(probe_frame);
                    camera.center_x=pose.center_x;
                    camera.center_y=pose.center_z;
                    camera.world_height=pose.world_height;
                    camera.distance=std::max(8.0,camera.world_height*1.8);
                    camera.target_height=terrain_heightfield.sample_render_height(
                        camera.center_x,camera.center_y);
                    camera_velocity_x=camera_velocity_z=camera_zoom_velocity=0.0;
                }
                if (perf_paused) player_ui.speed = ui::SimulationSpeed::Paused;
                if (construction_cycle_complete && elapsed >= soak_next_save) {
                    (void)begin_background_autosave();
                    soak_next_save = elapsed + 120;
                }
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                if (elapsed >= 15 && !perf_no_ui_preview && !soak_ui_captured && web_ui.ready()) {
                    const auto preview_started = std::chrono::steady_clock::now();
                    soak_ui_captured = web_ui.request_preview_capture(perf_capture_path.string() + ".ui.png");
                    core::log_format(core::LogLevel::Info, "Soak UI preview request elapsed={} request_ms={}",
                        elapsed, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - preview_started).count());
                }
                if (elapsed >= 30 && !web_ui.ready()) throw std::runtime_error("soak Web UI did not become ready");
#endif
                if (elapsed >= soak_next_sample) {
                    PROCESS_MEMORY_COUNTERS_EX memory{};
                    const bool memory_ok = GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory)) != 0;
                    soak_telemetry << elapsed << ',' << utility_tick << ',' << static_cast<unsigned>(ui::simulation_speed_multiplier(player_ui.speed))
                        << ',' << utility_world.total_population() << ',' << (memory_ok ? memory.WorkingSetSize : 0) << ',' << (memory_ok ? memory.PrivateUsage : 0)
                        << ',' << renderer.local_video_memory_usage() << ',' << soak_save_count << ',' << soak_save_failures << ',' << soak_last_save_ms
                        << ',' << background_autosave_last_capture_ms
                        << ',' << background_autosave_last_write_ms
                        << ',' << (background_autosave.valid() ? 1 : 0)
                        << ',' << background_autosave_requests
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                        << ',' << web_ui.ready()
#else
                        << ",0"
#endif
                        << ',' << static_cast<unsigned>(player_ui.screen)
                        << ',' << renderer.road_actor_publications()
                        << ',' << road_activity_worker.metrics().completed
                        << ',' << road_activity_worker.metrics().published_tick
                        << ',' << static_cast<unsigned>(active_road_lod) << '\n';
                    soak_telemetry.flush(); soak_next_sample = elapsed + 5;
                }
            }
            if (native_glass_benchmark && std::chrono::steady_clock::now() - native_glass_benchmark_started > std::chrono::seconds{600})
                throw std::runtime_error("native glass benchmark overall deadline exceeded");
            METROPLEX_ZONE_SCOPED("frame");
            terrain_visual_refreshed_this_frame = false;
            const auto frame_time = std::chrono::steady_clock::now();
            const double raw_frame_delta = std::max(0.0,
                std::chrono::duration<double>(frame_time - last_frame_time).count());
            // A short exponential window keeps the player-facing FPS value
            // readable while still exposing camera-movement stalls quickly.
            if (std::isfinite(raw_frame_delta) && raw_frame_delta >= 0.0001) {
                const double smoothing = 1.0 - std::exp(-raw_frame_delta * 5.0);
                smoothed_frame_seconds +=
                    (raw_frame_delta - smoothed_frame_seconds) * smoothing;
            }
            // raw_frame_delta describes the loop iteration that just finished,
            // so retain its renderer/simulation diagnostics before this frame
            // resets and overwrites them. This makes tail-latency captures
            // actionable instead of reporting only an unexplained percentile.
            const auto previous_render_metrics = renderer.frame_metrics();
            const auto previous_authored_buildings = authored_building_metrics.authored_buildings;
            const auto previous_fixture_buildings = parcel_buildings.buildings().size();
            const double previous_simulation_ms = last_simulation_ms;
            auto previous_frame_phases = frame_phases;
            previous_frame_phases.loop_prefix_ms = std::chrono::duration<double, std::milli>(
                frame_time - loop_prefix_started).count();
            previous_frame_phases.pump_ms = message_pump_ms;
            previous_frame_phases.loop_input_wait_ms = loop_input_wait_ms;
            previous_frame_phases.renderer_gpu_ms = previous_render_metrics.gpu_phase_ms;
            previous_frame_phases.simulation_ms = previous_simulation_ms;
            // GPU timestamps are delayed readbacks, identical to the existing
            // previous_render_metrics aggregate (not a synchronous GPU wait).
            previous_frame_phases.gpu_ms=previous_render_metrics.gpu_frame_ms;
            previous_frame_phases.overlay_gpu_ms=previous_render_metrics.overlay_gpu_ms;
            previous_frame_phases.render_scale=previous_render_metrics.render_scale;
            previous_frame_phases.render_scale_changes=previous_render_metrics.render_scale_changes;
            previous_frame_phases.material_metrics = {
                previous_render_metrics.resident_building_textures, previous_render_metrics.building_texture_bytes,
                previous_render_metrics.material_pool_bytes, previous_render_metrics.material_pool_retired_bytes,
                previous_render_metrics.material_pool_staging_bytes, previous_render_metrics.material_pool_upload_bytes,
                previous_render_metrics.material_pool_budget_bytes, previous_render_metrics.material_pool_evictions,
                previous_render_metrics.material_pool_fallbacks, previous_render_metrics.material_pool_resident,
                previous_render_metrics.material_pool_requested, previous_render_metrics.material_pool_pending,
                previous_render_metrics.material_pool_failed,
                previous_render_metrics.vegetation_billboard_instances, previous_render_metrics.vegetation_billboard_draws};
            previous_frame_phases.resource_creation_ms = previous_render_metrics.resource_creation_ms;
            previous_frame_phases.rail_upload_ms = previous_render_metrics.rail_upload_ms;
            if (!perf_capture_path.empty() && previous_render_metrics.rail_upload_performed)
                core::log_format(core::LogLevel::Info,
                    "Rail mesh upload: frame={} epoch={} request={} revision={} upload_ms={:.3f} frame_resource_creation_ms={:.3f} bytes={}",
                    previous_frame_phases.diagnostic_rendered_frame, previous_frame_phases.rail_published_epoch,
                    previous_frame_phases.rail_published_generation, previous_render_metrics.rail_upload_revision,
                    previous_render_metrics.rail_upload_ms, previous_render_metrics.resource_creation_ms,
                    previous_render_metrics.rail_upload_bytes);
            previous_frame_phases.rail_train_upload_ms = previous_render_metrics.rail_train_upload_ms;
            previous_frame_phases.resource_creations = previous_render_metrics.resource_creations;
            previous_frame_phases.resource_pool_reclaim_ms = previous_render_metrics.resource_pool_reclaim_ms;
            previous_frame_phases.actor_template_upload_ms = previous_render_metrics.actor_template_upload_ms;
            previous_frame_phases.compact_actor_update_ms = previous_render_metrics.compact_actor_update_ms;
            previous_frame_phases.input_frame_wait_ms = previous_render_metrics.input_frame_wait_ms;
            previous_frame_phases.input_to_submit_ms = previous_render_metrics.input_to_submit_ms;
            previous_frame_phases.frame_fence_wait_ms = previous_render_metrics.wait_for_frame_ms;
            previous_frame_phases.present_ms = previous_render_metrics.present_ms;
            // Opt-in, buffered full-frame BAT diagnostics. Sub-phases overlap;
            // renderer CPU fields belong to the last submitted frame, GPU values
            // are delayed timestamp readbacks and must not be treated as synchronous.
            static auto frame_diagnostic_trace = [] {
                wchar_t path[32768]{};
                const auto size = GetEnvironmentVariableW(L"METROPLEX_FRAME_TRACE",path,static_cast<DWORD>(std::size(path)));
                if (!size || size >= std::size(path)) return std::ofstream{};
                std::ofstream trace{std::filesystem::path(path)};
                trace << "qpc,frame,frame_ms,x,z,height,simulation_ms,web_snapshot_ms,native_ui_ms,render_call_ms,frame_cap_ms,loop_prefix_ms,frame_tail_ms,loop_input_wait_ms,pump_ms,pre_sim_ms,post_sim_ms,prepare_draw_ms,overview_prepare_ms,render_prewarm_ms,overview_snapshot_ms,overview_drain_ms,overview_install_ms,terrain_upload_ms,water_upload_ms,terrain_stream_cpu_ms,water_stream_cpu_ms,vegetation_population_ms,vegetation_request_ms,vegetation_poll_ms,vegetation_install_ms,vegetation_visibility_ms,near_grass_cpu_ms,riparian_build_ms,riparian_upload_ms,traffic_stats_ms,advisor_cpu_ms,hud_model_ms,road_lod_request_ms,train_generic_ms,train_authored_ms,train_publish_ms,rail_build_ms,rail_append_ms,rail_set_ms,rail_train_ms,building_detail_stage_ms,building_detail_worker_ms,building_detail_ready,building_detail_wanted,road_activity_ms,commands_ms,road_pick_ms,road_snap_ms,camera_constraint_ms,renderer_0_ms,renderer_1_ms,renderer_2_ms,renderer_3_ms,renderer_4_ms,renderer_5_ms,m_resource_creation_ms,m_resource_pool_reclaim_ms,m_rail_upload_ms,m_rail_train_upload_ms,m_actor_template_upload_ms,m_compact_actor_update_ms,m_input_frame_wait_ms,m_input_to_submit_ms,m_wait_for_frame_ms,m_command_list_close_ms,m_execute_command_lists_ms,m_present_ms,m_queue_signal_ms,m_cpu_submission_ms,m_gpu_frame_ms,m_gpu_between_frames_ms,m_glass_enumeration_ms,m_glass_cull_ms,m_glass_sort_ms,m_glass_submit_ms,m_material_requests_cpu_ms,m_material_stage_cpu_ms,m_material_descriptors_cpu_ms,m_render_scale,m_triangles,m_api_draw_calls,m_retained_road_fallback_pages,m_road_prewarm_metadata_pages,m_vegetation_color_instances,road_upload_bytes,road_reused_pages,road_evicted_chunks,detail_near_ready,detail_near_target,detail_mid_ready,detail_mid_target,detail_worker_busy,detail_requests,detail_upload_bytes,detail_publications,actor_known,actor_ready,actor_pending,actor_upload_bytes,actor_publications,camera_pitch,camera_yaw,camera_fov,viewport_width,viewport_height,construction_pending,gpu_shadow_static_ms,gpu_shadow_copy_ms,gpu_shadow_dynamic_ms,gpu_train_shadow_ms,gpu_road_actor_shadow_ms,shadow_copy_commands,shadow_raster_copy_slices,shadow_live_refresh_cascades,solid_actor_shadow_draws,stock_actor_shadow_draws,solid_actor_shadow_triangles,rail_shadow_triangles,regional_actor_shadow_triangles,baked_actor_shadow_triangles,vehicle_shadow_triangles,pedestrian_shadow_triangles,vehicle_shadow_lod_triangles_saved,prepare_draw_thread_cpu_ms,prepare_roads_ms,prepare_road_publish_ms,prepare_construction_pump_ms,prepare_construction_request_ms,prepare_detail_ms,prepare_building_publish_ms,prepare_preview_ms,prepare_prewarm_ms,prepare_audio_ms,prepare_capture_ms,shadow_static_redraw_cascades,shadow_reason_near,shadow_reason_mid,shadow_reason_far,gpu_ground_geometry_ms,gpu_transport_opaque_ms,gpu_road_pages_ms,gpu_early_building_prepass_ms,authored_tile_indirect_calls,authored_tile_indirect_draws,authored_shadow_indirect_calls,authored_shadow_indirect_draws\n";
                return trace;
            }();
            if (frame_diagnostic_trace.is_open()) {
                LARGE_INTEGER timestamp{}; QueryPerformanceCounter(&timestamp);
                const auto& p=previous_frame_phases;
                const auto& m=previous_render_metrics;
                const auto detail_residency=renderer.building_detail_residency();
                const auto detail_transfers=renderer.building_detail_transfers();
                const auto actor_residency=renderer.actor_template_residency();
                frame_diagnostic_trace << timestamp.QuadPart << ',' << renderer.frame_serial()
                    << ',' << raw_frame_delta*1000.0 << ',' << camera.center_x << ',' << camera.center_y << ',' << camera.world_height
                    << ',' << p.simulation_ms
                    << ',' << p.web_snapshot_ms
                    << ',' << p.native_ui_ms
                    << ',' << p.render_call_ms
                    << ',' << p.frame_cap_ms
                    << ',' << p.loop_prefix_ms
                    << ',' << p.frame_tail_ms
                    << ',' << p.loop_input_wait_ms
                    << ',' << p.pump_ms
                    << ',' << p.pre_sim_ms
                    << ',' << p.post_sim_ms
                    << ',' << p.prepare_draw_ms
                    << ',' << p.overview_prepare_ms
                    << ',' << p.render_prewarm_ms
                    << ',' << p.overview_snapshot_ms
                    << ',' << p.overview_drain_ms
                    << ',' << p.overview_install_ms
                    << ',' << p.terrain_upload_ms
                    << ',' << p.water_upload_ms
                    << ',' << p.terrain_stream_cpu_ms
                    << ',' << p.water_stream_cpu_ms
                    << ',' << p.vegetation_population_ms
                    << ',' << p.vegetation_request_ms
                    << ',' << p.vegetation_poll_ms
                    << ',' << p.vegetation_install_ms
                    << ',' << p.vegetation_visibility_ms
                    << ',' << p.near_grass_cpu_ms
                    << ',' << p.riparian_build_ms
                    << ',' << p.riparian_upload_ms
                    << ',' << p.traffic_stats_ms
                    << ',' << p.advisor_cpu_ms
                    << ',' << p.hud_model_ms
                    << ',' << p.road_lod_request_ms
                    << ',' << p.train_generic_ms
                    << ',' << p.train_authored_ms
                    << ',' << p.train_publish_ms
                    << ',' << p.rail_build_ms
                    << ',' << p.rail_append_ms
                    << ',' << p.rail_set_ms
                    << ',' << p.rail_train_ms
                    << ',' << p.building_detail_stage_ms
                    << ',' << p.building_detail_worker_ms
                    << ',' << p.building_detail_ready
                    << ',' << p.building_detail_wanted
                    << ',' << p.road_activity_ms
                    << ',' << p.commands_ms
                    << ',' << p.road_pick_ms
                    << ',' << p.road_snap_ms
                    << ',' << p.camera_constraint_ms
                    << ',' << p.renderer_cpu_ms[0]
                    << ',' << p.renderer_cpu_ms[1]
                    << ',' << p.renderer_cpu_ms[2]
                    << ',' << p.renderer_cpu_ms[3]
                    << ',' << p.renderer_cpu_ms[4]
                    << ',' << p.renderer_cpu_ms[5]
                    << ',' << m.resource_creation_ms
                    << ',' << m.resource_pool_reclaim_ms
                    << ',' << m.rail_upload_ms
                    << ',' << m.rail_train_upload_ms
                    << ',' << m.actor_template_upload_ms
                    << ',' << m.compact_actor_update_ms
                    << ',' << m.input_frame_wait_ms
                    << ',' << m.input_to_submit_ms
                    << ',' << m.wait_for_frame_ms
                    << ',' << m.command_list_close_ms
                    << ',' << m.execute_command_lists_ms
                    << ',' << m.present_ms
                    << ',' << m.queue_signal_ms
                    << ',' << m.cpu_submission_ms
                    << ',' << m.gpu_frame_ms
                    << ',' << m.gpu_between_frames_ms
                    << ',' << m.glass_enumeration_ms
                    << ',' << m.glass_cull_ms
                    << ',' << m.glass_sort_ms
                    << ',' << m.glass_submit_ms
                    << ',' << m.material_requests_cpu_ms
                    << ',' << m.material_stage_cpu_ms
                    << ',' << m.material_descriptors_cpu_ms
                    << ',' << m.render_scale
                    << ',' << m.triangles
                    << ',' << m.api_draw_calls
                    << ',' << m.retained_road_fallback_pages
                    << ',' << m.road_prewarm_metadata_pages
                    << ',' << m.vegetation_color_instances
                    << ',' << m.retained_road_upload_bytes << ',' << m.retained_road_reused_pages << ',' << m.retained_road_evicted_chunks
                    << ',' << detail_residency[0] << ',' << detail_residency[1] << ',' << detail_residency[2] << ',' << detail_residency[3] << ',' << building_detail_worker.busy()
                    << ',' << building_detail_worker.requests() << ',' << detail_transfers[0] << ',' << detail_transfers[1]
                    << ',' << actor_residency[0] << ',' << actor_residency[1] << ',' << actor_residency[2] << ',' << actor_residency[3] << ',' << actor_residency[4]
                    << ',' << camera.pitch << ',' << camera.yaw << ',' << camera.vertical_fov << ',' << window.width() << ',' << window.height() << ',' << static_cast<bool>(construction_update)
                    << ',' << m.gpu_shadow_detail_ms[0] << ',' << m.gpu_shadow_detail_ms[1] << ',' << m.gpu_shadow_detail_ms[2]
                    << ',' << m.gpu_train_shadow_ms << ',' << m.gpu_road_actor_shadow_ms
                    << ',' << m.shadow_depth_copy_commands << ',' << m.shadow_raster_copy_slices << ',' << m.shadow_live_refresh_cascades << ',' << m.solid_actor_shadow_draws << ',' << m.stock_actor_shadow_draws << ',' << m.solid_actor_shadow_triangles
                    << ',' << m.rail_shadow_triangles << ',' << m.regional_actor_shadow_triangles << ',' << m.baked_actor_shadow_triangles
                    << ',' << m.vehicle_shadow_triangles << ',' << m.pedestrian_shadow_triangles << ',' << m.vehicle_shadow_lod_triangles_saved
                    << ',' << p.prepare_draw_thread_cpu_ms;
                for (const auto ms : p.draw_preparation) frame_diagnostic_trace << ',' << ms;
                frame_diagnostic_trace << ',' << m.shadow_static_redraw_cascades;
                for (const auto reasons : m.shadow_invalidation_reasons) frame_diagnostic_trace << ',' << reasons;
                frame_diagnostic_trace << ',' << m.gpu_ground_detail_ms[0]
                    << ',' << m.gpu_transport_split_ms[0] << ',' << m.gpu_transport_split_ms[1]
                    << ',' << m.gpu_early_building_prepass_ms
                    << ',' << m.authored_tile_indirect_calls << ',' << m.authored_tile_indirect_draws
                    << ',' << m.authored_shadow_indirect_calls << ',' << m.authored_shadow_indirect_draws;
                frame_diagnostic_trace << '\n';
            }
            if (!startup_loading_active) renderer.observe_presentation_pressure(static_cast<float>(
                previous_frame_phases.pre_sim_ms+previous_frame_phases.post_sim_ms+
                previous_frame_phases.simulation_ms+previous_frame_phases.prepare_draw_ms+
                previous_frame_phases.web_snapshot_ms+previous_frame_phases.native_ui_ms+
                previous_render_metrics.cpu_submission_ms),
                std::hypot(scenery_velocity_x,scenery_velocity_z)>2.0,photo_mode);
#if defined(METROPLEX_WEB_UI_AVAILABLE)
            if(city_startup_self_test && raw_frame_delta>.5 && city_startup_slow_frame_diagnostics<32U) {
                ++city_startup_slow_frame_diagnostics;
                const auto& p=previous_frame_phases;
                const auto& m=previous_render_metrics;
                core::log_format(core::LogLevel::Info,
                    "Shinkyo slow frame: frame={} tick={} wall_ms={:.3f} prefix={:.3f} pump={:.3f} simulation={:.3f} pre={:.3f} post={:.3f} draw_prepare={:.3f} render_call={:.3f} cap={:.3f} prewarm={:.3f} overview={:.3f} road_lod_request={:.3f}",
                    renderer.frame_serial(),utility_tick,raw_frame_delta*1000.,p.loop_prefix_ms,p.pump_ms,p.simulation_ms,
                    p.pre_sim_ms,p.post_sim_ms,p.prepare_draw_ms,p.render_call_ms,p.frame_cap_ms,
                    p.render_prewarm_ms,p.overview_prepare_ms,p.road_lod_request_ms);
                core::log_format(core::LogLevel::Info,
                    "Shinkyo slow producers: frame={} activity={:.3f} terrain_stream={:.3f} water_stream={:.3f} terrain_upload={:.3f} water_upload={:.3f} vegetation={:.3f} vegetation_install={:.3f} rail_build={:.3f} rail_append={:.3f} rail_set={:.3f} rail_train={:.3f} detail={:.3f} advisor={:.3f} hud={:.3f} web_snapshot={:.3f} native_ui={:.3f} commands={:.3f} road_pick={:.3f} road_snap={:.3f} camera_constraint={:.3f}",
                    renderer.frame_serial(),p.road_activity_ms,p.terrain_stream_cpu_ms,p.water_stream_cpu_ms,
                    p.terrain_upload_ms,p.water_upload_ms,p.vegetation_request_ms,p.vegetation_install_ms,
                    p.rail_build_ms,p.rail_append_ms,p.rail_set_ms,p.rail_train_ms,p.building_detail_stage_ms,
                    p.advisor_cpu_ms,p.hud_model_ms,p.web_snapshot_ms,p.native_ui_ms,p.commands_ms,
                    p.road_pick_ms,p.road_snap_ms,p.camera_constraint_ms);
                core::log_format(core::LogLevel::Info,
                    "Shinkyo slow renderer: frame={} wait={:.3f} allocation={:.3f} reclaim={:.3f} close={:.3f} execute={:.3f} present={:.3f} signal={:.3f} cpu_setup={:.3f} cpu_shadow={:.3f} cpu_ground={:.3f} cpu_buildings={:.3f} cpu_water={:.3f} cpu_finish={:.3f}",
                    renderer.frame_serial(),m.wait_for_frame_ms,m.resource_creation_ms,m.resource_pool_reclaim_ms,
                    m.command_list_close_ms,m.execute_command_lists_ms,m.present_ms,m.queue_signal_ms,
                    p.renderer_cpu_ms[0],p.renderer_cpu_ms[1],p.renderer_cpu_ms[2],
                    p.renderer_cpu_ms[3],p.renderer_cpu_ms[4],p.renderer_cpu_ms[5]);
            }
#endif
            frame_phases = {};
            perf_detail_evaluated = false;
            // Keep evidence from the player's actual camera/save. Isolated
            // benchmarks cannot establish the cause of an unrecorded 22 FPS view.
            if (game_active && shipping_settings.performance_overlay &&
                perf_capture_path.empty() && !smoke_test && rendered_frames > 120U) {
                runtime_perf_seconds += raw_frame_delta;
                if (utility_tick >= runtime_perf_last_tick)
                    runtime_perf_ticks += utility_tick - runtime_perf_last_tick;
                runtime_perf_worst_ms = std::max(runtime_perf_worst_ms, raw_frame_delta * 1000.0);
                runtime_perf_gpu_ms += previous_render_metrics.gpu_frame_ms;
                ++runtime_perf_frames;
                runtime_perf_phases.simulation_ms += previous_frame_phases.simulation_ms;
                runtime_perf_phases.web_snapshot_ms += previous_frame_phases.web_snapshot_ms;
                runtime_perf_phases.render_call_ms += previous_frame_phases.render_call_ms;
                runtime_perf_phases.frame_cap_ms += previous_frame_phases.frame_cap_ms;
                runtime_perf_phases.overview_prepare_ms += previous_frame_phases.overview_prepare_ms;
                runtime_perf_phases.render_prewarm_ms += previous_frame_phases.render_prewarm_ms;
                runtime_perf_phases.pump_ms += previous_frame_phases.pump_ms;
                runtime_perf_phases.pre_sim_ms += previous_frame_phases.pre_sim_ms;
                runtime_perf_phases.post_sim_ms += previous_frame_phases.post_sim_ms;
                runtime_perf_phases.prepare_draw_ms += previous_frame_phases.prepare_draw_ms;
                runtime_perf_phases.road_activity_ms += previous_frame_phases.road_activity_ms;
                runtime_perf_phases.traffic_stats_ms += previous_frame_phases.traffic_stats_ms;
                runtime_perf_phases.advisor_cpu_ms += previous_frame_phases.advisor_cpu_ms;
                for (std::size_t i=0; i<5; ++i) runtime_perf_phases.advisor_work_ms[i] += previous_frame_phases.advisor_work_ms[i];
                runtime_perf_phases.hud_model_ms += previous_frame_phases.hud_model_ms;
                runtime_perf_phases.vegetation_population_ms += previous_frame_phases.vegetation_population_ms;
                runtime_perf_phases.rail_build_ms += previous_frame_phases.rail_build_ms;
                runtime_perf_phases.rail_append_ms += previous_frame_phases.rail_append_ms;
                runtime_perf_phases.rail_set_ms += previous_frame_phases.rail_set_ms;
                runtime_perf_phases.train_generic_ms += previous_frame_phases.train_generic_ms;
                runtime_perf_phases.train_authored_ms += previous_frame_phases.train_authored_ms;
                runtime_perf_phases.train_publish_ms += previous_frame_phases.train_publish_ms;
                for (std::size_t i = 0U; i < 4U; ++i)
                    runtime_perf_phases.goods_inner_ms[i] += previous_frame_phases.goods_inner_ms[i];
                runtime_perf_phases.commands_ms += previous_frame_phases.commands_ms;
                runtime_perf_phases.road_pick_ms += previous_frame_phases.road_pick_ms;
                runtime_perf_phases.road_snap_ms += previous_frame_phases.road_snap_ms;
                runtime_perf_phases.camera_constraint_ms += previous_frame_phases.camera_constraint_ms;
                runtime_perf_phases.terrain_stream_cpu_ms += previous_frame_phases.terrain_stream_cpu_ms;
                runtime_perf_phases.water_stream_cpu_ms += previous_frame_phases.water_stream_cpu_ms;
                for (std::size_t phase = 0U; phase < 6U; ++phase)
                    runtime_perf_phases.renderer_gpu_ms[phase] += previous_render_metrics.gpu_phase_ms[phase];
                for (std::size_t phase = 0U; phase < 4U; ++phase)
                    runtime_gpu_detail[phase] += previous_render_metrics.gpu_scene_detail_ms[phase];
                for (std::size_t phase = 0U; phase < 4U; ++phase)
                    runtime_gpu_post_detail[phase] += previous_render_metrics.gpu_post_detail_ms[phase];
                const std::array<double, 14> runtime_current_sim{frame_simulation_diagnostics.rail_ms,frame_simulation_diagnostics.routing_ms,frame_simulation_diagnostics.economy_ms,frame_simulation_diagnostics.utility_ms,frame_simulation_diagnostics.housing_ms,frame_simulation_diagnostics.goods_ms,frame_simulation_diagnostics.migration_ms,frame_simulation_diagnostics.land_use_ms,frame_simulation_diagnostics.civic_development_ms,frame_simulation_diagnostics.parcel_projection_ms,frame_simulation_diagnostics.parcel_updates_ms,frame_simulation_diagnostics.visual_projection_ms,frame_simulation_diagnostics.outcomes_finance_ms,frame_simulation_diagnostics.session_ms};
                for (std::size_t phase = 0U; phase < 14U; ++phase)
                    runtime_sim_detail[phase] += runtime_current_sim[phase];
                for (std::size_t i = 0; i < runtime_goods_profile.size(); ++i)
                    runtime_goods_profile[i] += frame_simulation_diagnostics.goods_profile_ms[i];
                for (std::size_t i = 0; i < runtime_transport_profile.size(); ++i)
                    runtime_transport_profile[i] += frame_simulation_diagnostics.transport_profile_ms[i];
                for (std::size_t i = 0; i < runtime_parcel_profile.size(); ++i)
                    runtime_parcel_profile[i] += frame_simulation_diagnostics.inner_ms[8 + i];
                const std::array waits{previous_render_metrics.wait_for_frame_ms,
                    previous_render_metrics.present_ms, previous_render_metrics.execute_command_lists_ms,
                    previous_render_metrics.cpu_submission_ms, previous_render_metrics.gpu_between_frames_ms,
                    previous_render_metrics.submit_to_gpu_start_ms,
                    frame_simulation_diagnostics.thread_cpu_ms,
                    std::max(0.0, previous_frame_phases.simulation_ms - frame_simulation_diagnostics.thread_cpu_ms)};
                for (std::size_t i = 0; i < waits.size(); ++i) runtime_wait_profile[i] += waits[i];
                if (runtime_perf_seconds >= 5.0) {
                    const double count = static_cast<double>(runtime_perf_frames);
                    const double fps = count / runtime_perf_seconds;
                    if (fps < 45.0 || runtime_perf_worst_ms > 100.0) {
                        core::log_format(core::LogLevel::Info,
                            "Slow play window: fps={:.1f} worst_ms={:.1f} sim_ms={:.2f} web_ms={:.2f} render_ms={:.2f} cap_ms={:.2f} overview_ms={:.2f} prewarm_ms={:.2f} gpu_ms={:.2f} camera=({:.1f},{:.1f},{:.1f},{:.3f},{:.3f}) speed={} prewarm_cap_MiB={} rejections={} pump_ms={:.2f} pre_sim_ms={:.2f} post_sim_ms={:.2f} prepare_draw_ms={:.2f} road_activity_ms={:.2f} ticks={} effective_speed={:.2f}",
                            fps, runtime_perf_worst_ms, runtime_perf_phases.simulation_ms / count,
                            runtime_perf_phases.web_snapshot_ms / count, runtime_perf_phases.render_call_ms / count,
                            runtime_perf_phases.frame_cap_ms / count, runtime_perf_phases.overview_prepare_ms / count,
                            runtime_perf_phases.render_prewarm_ms / count, runtime_perf_gpu_ms / count,
                            camera.center_x, camera.center_y, camera.world_height, camera.pitch, camera.yaw,
                            static_cast<unsigned>(player_ui.speed), renderer.prewarm_memory_limit() / (1024U * 1024U),
                            renderer.prewarm_capacity_rejections(), runtime_perf_phases.pump_ms / count,
                            runtime_perf_phases.pre_sim_ms / count, runtime_perf_phases.post_sim_ms / count,
                            runtime_perf_phases.prepare_draw_ms / count, runtime_perf_phases.road_activity_ms / count,
                            runtime_perf_ticks, runtime_perf_ticks * fixed_simulation_tick_seconds / runtime_perf_seconds);
                        core::log_format(core::LogLevel::Info,
                            "Play phase window: commands_ms={:.3f} road_pick_ms={:.3f} road_snap_ms={:.3f} camera_constraint_ms={:.3f} terrain_stream_ms={:.3f} water_stream_ms={:.3f} gpu_shadow_ms={:.3f} gpu_ground_ms={:.3f} gpu_buildings_ms={:.3f} gpu_water_ms={:.3f} gpu_post_ms={:.3f} gpu_ui_ms={:.3f} draws={} triangles={} gpu_live_bytes={} gpu_retired_bytes={} gpu_pool_bytes={} shadow_rendered={} shadow_reused={} tool={}",
                            runtime_perf_phases.commands_ms / count,
                            runtime_perf_phases.road_pick_ms / count, runtime_perf_phases.road_snap_ms / count,
                            runtime_perf_phases.camera_constraint_ms / count,
                            runtime_perf_phases.terrain_stream_cpu_ms / count,
                            runtime_perf_phases.water_stream_cpu_ms / count,
                            runtime_perf_phases.renderer_gpu_ms[0] / count,
                            runtime_perf_phases.renderer_gpu_ms[1] / count,
                            runtime_perf_phases.renderer_gpu_ms[2] / count,
                            runtime_perf_phases.renderer_gpu_ms[3] / count,
                            runtime_perf_phases.renderer_gpu_ms[4] / count,
                            runtime_perf_phases.renderer_gpu_ms[5] / count,
                            previous_render_metrics.draw_calls, previous_render_metrics.triangles,
                            previous_render_metrics.live_default_bytes,
                            previous_render_metrics.retired_default_bytes,
                            previous_render_metrics.pooled_default_bytes,
                            renderer.authored_upload_metrics().shadow_rendered,
                            renderer.authored_upload_metrics().shadow_reused,
                            static_cast<unsigned>(player_ui.tool));
                        {   // Which pass produces the draw count shown in the HUD (last frame).
                            const auto& dm = renderer.frame_metrics();
                            const auto& ap = dm.api_draw_passes;
                            core::log_format(core::LogLevel::Info,
                                "Draw pass window: logical={} api={} shadow_static={} shadow_live={} building_mesh={} building_tiles={} terrain={} transport_base={} transport_opaque={} transport_transparent={} roads={} vegetation={} details={} instances={} glass={} water={} post={} ui={} other={} glass_logical={} glass_indirect_commands={} glass_far={} triangles={} height={:.0f}",
                                dm.draw_calls, dm.api_draw_calls, ap[0], ap[1], ap[3], ap[4], ap[6], ap[7], ap[8], ap[9], ap[10], ap[11], ap[12], ap[13], ap[14], ap[15], ap[16], ap[17], ap[18],
                                dm.glass_logical_draws, dm.glass_indirect_commands, dm.glass_far_draws, dm.triangles, camera.world_height);
                        }
                        core::log_format(core::LogLevel::Info,
                            "Construction residency window: resident_bytes={} staging_bytes={} resident_tiles={} paired={} published_groups={} upload_pending={} upload_in_flight={} upload_pooled={}",
                            renderer.authored_tile_metrics().resident_bytes,renderer.authored_tile_metrics().staging_bytes,
                            renderer.authored_tile_metrics().resident_tiles,
                            construction_update && construction_update->paired_publication,
                            construction_update ? construction_update->group_cursor : 0U,
                            previous_render_metrics.pending_upload_bytes,previous_render_metrics.in_flight_upload_bytes,
                            previous_render_metrics.pooled_upload_bytes);
                        core::log_format(core::LogLevel::Info,
                            "Scene detail window: opaque_ms={:.3f} vegetation_ms={:.3f} details_ms={:.3f} glass_ms={:.3f} opaque_tri={} vegetation_tri={} details_tri={} glass_tri={} visible_buildings={} resident_instances={} vegetation_instances={}",
                            runtime_gpu_detail[0]/count,runtime_gpu_detail[1]/count,
                            runtime_gpu_detail[2]/count,runtime_gpu_detail[3]/count,
                            previous_render_metrics.scene_detail_triangles[0],previous_render_metrics.scene_detail_triangles[1],
                            previous_render_metrics.scene_detail_triangles[2],previous_render_metrics.scene_detail_triangles[3],
                            previous_render_metrics.visible_buildings,previous_render_metrics.resident_instances,
                            previous_render_metrics.vegetation_color_instances);
                        core::log_format(core::LogLevel::Info,
                            "Post detail window: ao_setup_ms={:.3f} temporal_ms={:.3f} bloom_ms={:.3f} composite_ms={:.3f}",
                            runtime_gpu_post_detail[0]/count,runtime_gpu_post_detail[1]/count,
                            runtime_gpu_post_detail[2]/count,runtime_gpu_post_detail[3]/count);
                        core::log_format(core::LogLevel::Info,
                            "Advisor work window: inputs_ms={:.3f} news_ms={:.3f} parcels_ms={:.3f} roads_ms={:.3f} history_ms={:.3f}",
                            runtime_perf_phases.advisor_work_ms[0]/count,runtime_perf_phases.advisor_work_ms[1]/count,
                            runtime_perf_phases.advisor_work_ms[2]/count,runtime_perf_phases.advisor_work_ms[3]/count,runtime_perf_phases.advisor_work_ms[4]/count);
                        core::log_format(core::LogLevel::Info,
                            "Presentation work window: traffic_stats_ms={:.3f} advisor_cpu_ms={:.3f} hud_model_ms={:.3f} vegetation_population_ms={:.3f} rail_build_ms={:.3f} rail_append_ms={:.3f} rail_set_ms={:.3f} train_generic_ms={:.3f} train_authored_ms={:.3f} train_publish_ms={:.3f}",
                            runtime_perf_phases.traffic_stats_ms/count, runtime_perf_phases.advisor_cpu_ms/count, runtime_perf_phases.hud_model_ms/count, runtime_perf_phases.vegetation_population_ms/count, runtime_perf_phases.rail_build_ms/count, runtime_perf_phases.rail_append_ms/count, runtime_perf_phases.rail_set_ms/count, runtime_perf_phases.train_generic_ms/count, runtime_perf_phases.train_authored_ms/count, runtime_perf_phases.train_publish_ms/count);
                        core::log_format(core::LogLevel::Info,
                            "Goods phase window: tick_ms={:.3f} publish_ms={:.3f} stats_ms={:.3f} colours_ms={:.3f}",
                            runtime_perf_phases.goods_inner_ms[0]/count,runtime_perf_phases.goods_inner_ms[1]/count,
                            runtime_perf_phases.goods_inner_ms[2]/count,runtime_perf_phases.goods_inner_ms[3]/count);
                        core::log_format(core::LogLevel::Info,
                            "Transport work window: generation_ms={:.3f} assignment_ms={:.3f} accessibility_ms={:.3f}",
                            runtime_transport_profile[0]/count,runtime_transport_profile[1]/count,runtime_transport_profile[2]/count);
                        core::log_format(core::LogLevel::Info,
                            "Goods work window: prepare_ms={:.3f} internal_ms={:.3f} gateways_ms={:.3f} accounting_ms={:.3f} transport_ms={:.3f} publish_ms={:.3f} construction_ms={:.3f} hash_ms={:.3f}",
                            runtime_goods_profile[0]/count,runtime_goods_profile[1]/count,runtime_goods_profile[2]/count,runtime_goods_profile[3]/count,
                            runtime_goods_profile[4]/count,runtime_goods_profile[5]/count,runtime_goods_profile[6]/count,runtime_goods_profile[7]/count);
                        core::log_format(core::LogLevel::Info,
                            "Parcel work window: permits_ms={:.3f} buildings_ms={:.3f} aggregate_ms={:.3f} metrics_ms={:.3f} hash_ms={:.3f} validation_ms={:.3f}",
                            runtime_parcel_profile[0]/count,runtime_parcel_profile[1]/count,runtime_parcel_profile[2]/count,
                            runtime_parcel_profile[3]/count,runtime_parcel_profile[4]/count,runtime_parcel_profile[5]/count);
                        core::log_format(core::LogLevel::Info,
                            "Wait work window: frame_fence_ms={:.3f} present_ms={:.3f} execute_ms={:.3f} render_call_ms={:.3f} gpu_between_frames_ms={:.3f} submit_to_gpu_start_ms={:.3f} simulation_thread_cpu_ms={:.3f} simulation_offcpu_upper_ms={:.3f}",
                            runtime_wait_profile[0]/count,runtime_wait_profile[1]/count,runtime_wait_profile[2]/count,runtime_wait_profile[3]/count,
                            runtime_wait_profile[4]/count,runtime_wait_profile[5]/count,runtime_wait_profile[6]/count,runtime_wait_profile[7]/count);
                        core::log_format(core::LogLevel::Info,
                            "Simulation phase window: rail_ms={:.3f} routing_ms={:.3f} economy_ms={:.3f} utility_ms={:.3f} housing_ms={:.3f} goods_ms={:.3f} migration_ms={:.3f} land_use_ms={:.3f} civic_development_ms={:.3f} parcel_projection_ms={:.3f} parcel_updates_ms={:.3f} visual_projection_ms={:.3f} outcomes_finance_ms={:.3f} session_ms={:.3f}",
                            runtime_sim_detail[0]/count,runtime_sim_detail[1]/count,runtime_sim_detail[2]/count,runtime_sim_detail[3]/count,runtime_sim_detail[4]/count,runtime_sim_detail[5]/count,runtime_sim_detail[6]/count,runtime_sim_detail[7]/count,runtime_sim_detail[8]/count,runtime_sim_detail[9]/count,runtime_sim_detail[10]/count,runtime_sim_detail[11]/count,runtime_sim_detail[12]/count,runtime_sim_detail[13]/count);

                    }
                    runtime_perf_seconds = 0.0; runtime_perf_worst_ms = 0.0;
                    runtime_perf_gpu_ms = 0.0; runtime_perf_frames = 0U; runtime_perf_phases = {};
                    runtime_perf_ticks = 0U;
                    runtime_gpu_detail = {}; runtime_gpu_post_detail = {}; runtime_sim_detail = {};
                    runtime_goods_profile = {}; runtime_parcel_profile = {}; runtime_wait_profile = {}; runtime_transport_profile = {};
                }
            }
            runtime_perf_last_tick = utility_tick;
            const auto previous_simulation_diagnostics = frame_simulation_diagnostics;
            const auto previous_goods_metrics = visual_goods.metrics();
            const auto previous_transport_metrics = visual_transport.metrics();
            const auto previous_congestion_metrics = visual_transport.congestion_metrics();
            const double frame_delta = mv_path ? (mv_step ? mv_path->sim_speed / mv_path->fps : 0.0) :
                std::clamp(raw_frame_delta, 0.0, 0.10);
            last_frame_time = frame_time;
            // This presentation clock intentionally runs while paused, so
            // photo-mode weather can accumulate or melt without running the city.
            if (game_active && !startup_loading_active) {
                const float year_phase = forced_year_phase ? *forced_year_phase :
                    (static_cast<float>(game_session.calendar().month - 1U) +
                        static_cast<float>(game_session.month_progress())) / 12.0F;
                const auto winter = graphics::seasonal_environment(year_phase).dormancy;
                (void)snow_cover.advance(frame_delta, weather_state == graphics::WeatherState::Snow,
                    weather_state == graphics::WeatherState::Rain, winter);
            }
            renderer.set_snow_cover(static_cast<float>(snow_cover.amount()));
            const auto report_background_failures = [&](jobs::JobSystem& pool) {
                for (auto& failure : pool.take_failures()) {
                    const auto message = "Background task failed: " + failure.name +
                        " (" + failure.message + ")";
                    core::log_format(core::LogLevel::Error, "{}", message);
                    notification_feed.push(message, ui::NotificationSeverity::Critical,
                        utility_tick);
                }
            };
            report_background_failures(terrain_generation_jobs);
            report_background_failures(road_lod_prewarm_jobs);
            report_background_failures(landscape_prewarm_jobs);
            report_background_failures(resident_landscape_jobs);
            report_background_failures(resident_landscape_initial_jobs);
            solar_clock.advance(frame_delta, !startup_loading_active && !forced_time_of_day && game_active &&
                ui::screen_allows_simulation(player_ui.screen) &&
                player_ui.speed != ui::SimulationSpeed::Paused);
            // These diagnostics only describe work done by this loop iteration.
            // They are emitted for long benchmark frames so a train pose update
            // cannot be mistaken for a capture, terrain, or Present stall.
            std::size_t frame_simulation_steps = 0U;
            unsigned perf_frame_requested_speed = 0;
            bool frame_rail_train_active = false;
            std::uint64_t frame_rail_slice_revision = rail_vertical_slice.revision();
            std::uint64_t frame_rail_static_slice_revision =
                rail_vertical_slice.static_visual_revision();
            std::uint64_t frame_rail_train_visual_revision =
                rail_vertical_slice.train_visual_revision();
            bool frame_rail_mesh_rebuilt = false;
            bool frame_rail_mesh_rebuild_network_changed = false;
            bool frame_rail_mesh_rebuild_bounds_changed = false;
            bool frame_rail_mesh_rebuild_slice_revision_changed = false;
            double frame_rail_mesh_build_ms = 0.0;
            double frame_rail_mesh_append_ms = 0.0;
            double frame_rail_mesh_set_ms = 0.0;
            std::size_t frame_rail_mesh_vertices = 0U;
            std::size_t frame_rail_mesh_indices = 0U;
            std::size_t frame_rail_mesh_upload_bytes = 0U;
            bool frame_rail_train_mesh_rebuilt = false;
            double frame_rail_train_mesh_build_ms = 0.0;
            double frame_rail_train_mesh_set_ms = 0.0;
            std::size_t frame_rail_train_mesh_vertices = 0U;
            std::size_t frame_rail_train_mesh_indices = 0U;
            std::size_t frame_rail_train_mesh_upload_bytes = 0U;
            benchmark_capture_path.reset();
            benchmark_capture_band.clear();
            bool ui_hover_changed = false;
            // Start accounting before simulation-driven overview/page updates so
            // their allocations cannot be reset out of the benchmark sample.
            renderer.begin_resource_uploads();
            bool housing_price_shortcut_pressed = false;
            bool commercial_price_shortcut_pressed = false;
#if defined(METROPLEX_WEB_UI_AVAILABLE)
            if (web_ui_enabled) {
                process_web_ui_messages();
                renderer.mark_input_sample();
                // A ready message already queued by the pump wins over the
                // watchdog boundary in this same frame.
                web_ui.update(frame_time);
                POINT physical_cursor{};
                if (GetCursorPos(&physical_cursor) &&
                    ScreenToClient(window.native_handle(), &physical_cursor) &&
                    physical_cursor.x >= 0 && physical_cursor.y >= 0 &&
                    physical_cursor.x < static_cast<LONG>(window.width()) &&
                    physical_cursor.y < static_cast<LONG>(window.height())) {
                    if (interactive_window_mode)
                        window.sync_world_pointer_position(physical_cursor.x, physical_cursor.y);
                    else window.sync_hover_position(physical_cursor.x, physical_cursor.y);
                }
                if (web_ui.status() == platform::windows::WebView2Host::Status::Failed) {
                    web_ui_enabled = false;
                    web_modal_input_capture = false;
                    web_text_input_capture = false;
                    web_pointer_input_capture = false;
                    web_ui_messages.clear();
                    cancel_native_world_input();
                    const auto failure = std::string(web_ui.error());
                    core::log_format(core::LogLevel::Warning,
                        "Web UI failed; Metroplex will close: {}", failure);
                    if (!web_ui_failure_reported && interactive_window_mode) {
                        if (startup_loading_active) {
                            startup_loading.finish();
                            startup_loading_active = false;
                        }
                        const auto message = std::wstring(localized_wide(
                                L"Metroplex の WebView2 インターフェースが停止したため継続できません。\n\n原因: ",
                                L"Metroplex's WebView2 interface stopped and cannot continue.\n\nReason: ")) +
                            utf8_to_wide(failure) +
                            localized_wide(
                                L"\n\nMicrosoft 公式ページを開いて WebView2 Evergreen Runtime を確認・修復しますか？\n"
                                L"（https://go.microsoft.com/fwlink/p/?LinkId=2124703）\n\n"
                                L"繰り返す場合は `%LOCALAPPDATA%\\Metroplex\\logs\\metroplex.log` とユーザープロファイルの書込み権限を確認してください。",
                                L"\n\nOpen the official Microsoft page to install or repair WebView2 Evergreen Runtime?\n"
                                L"(https://go.microsoft.com/fwlink/p/?LinkId=2124703)\n\n"
                                L"If this repeats, check `%LOCALAPPDATA%\\Metroplex\\logs\\metroplex.log` and user profile write permissions.");
                        const int choice = MessageBoxW(window.native_handle(), message.c_str(),
                            localized_wide(L"Metroplex - WebView2 Runtime エラー",
                                L"Metroplex - WebView2 Runtime Error"),
                            MB_YESNO | MB_ICONERROR);
                        if (choice == IDYES) {
                            (void)ShellExecuteW(nullptr, L"open", webview2_evergreen_download_url,
                                nullptr, nullptr, SW_SHOWNORMAL);
                        }
                        PostMessageW(window.native_handle(), WM_CLOSE, 0, 0);
                        web_ui_failure_reported = true;
                    }
                }
            }
            if (city_startup_self_test) {
                if (!web_ui_enabled || web_ui.status() == platform::windows::WebView2Host::Status::Failed)
                    throw std::runtime_error("Shinkyo startup regression: Web UI fell back");
                const auto startup_elapsed=std::chrono::duration<double>(frame_time-city_startup_test_started).count();
                const auto log_construction_timings=[&] {
                    const auto& tiles=renderer.authored_tile_metrics();
                    core::log_format(core::LogLevel::Info,
                        "Shinkyo construction progress: elapsed_s={:.3f} cursor={}/{} frame={} transferred={} stage_cpu_ms={:.3f} dictionary_ms={:.3f} classification_ms={:.3f} allocation_ms={:.3f} queue_ms={:.3f} decode_ms={:.3f}",
                        startup_elapsed,construction_update?construction_update->upload_cursor:0U,
                        construction_update?construction_update->uploads.size():0U,renderer.frame_serial(),tiles.transferred,
                        tiles.stage_cpu_ms,tiles.dictionary_build_ms,tiles.classification_ms,tiles.allocation_ms,tiles.queue_ms,
                        construction_update?construction_update->decode_ms:0.);
                };
                if(city_startup_progress_checkpoint<3U &&
                    startup_elapsed>=10.*(city_startup_progress_checkpoint+1U)) {
                    ++city_startup_progress_checkpoint;
                    log_construction_timings();
                }
                if (frame_time - city_startup_test_started > std::chrono::seconds{45}) {
                    log_construction_timings();
                    const auto& tiles=renderer.authored_tile_metrics();
                    const auto& resources=renderer.frame_metrics();
                    core::log_format(core::LogLevel::Error,
                        "Shinkyo readiness diagnostic: ready={} update={} prepared={} cursor={}/{} frame={} transferred={} requested={} resident={} staging={} pending={} in_flight={} live={} pooled={} creations={}",
                        construction_scene_ready,static_cast<bool>(construction_update),
                        construction_update&&construction_update->prepared,
                        construction_update?construction_update->upload_cursor:0U,
                        construction_update?construction_update->uploads.size():0U,
                        renderer.frame_serial(),tiles.transferred,tiles.requested,tiles.resident_bytes,tiles.staging_bytes,
                        resources.pending_upload_bytes,resources.in_flight_upload_bytes,resources.live_default_bytes,
                        resources.pooled_default_bytes,resources.resource_creations);
                    if(construction_update&&construction_update->upload_cursor<construction_update->uploads.size()) {
                        const auto& [key,tile]=construction_update->uploads[construction_update->upload_cursor];
                        core::log_format(core::LogLevel::Error,
                            "Shinkyo stalled tile: key={} revision={} vertices={} indices={} tags={} decoded={} prepared={} loading={}",
                            key,tile->revision,tile->vertex_count(),tile->index_count(),tile->surface_tags.size(),
                            static_cast<bool>(construction_update->decoded_upload),
                            static_cast<bool>(construction_update->prepared_upload),construction_update->loading);
                    }
                    throw std::runtime_error("Shinkyo startup regression timed out");
                }
                if (web_ui.hud_ready() && !city_startup_check_requested) {
                    city_startup_check_requested = true;
                    if (!web_ui.check_hud_for_test(false, [&](bool result) { city_startup_hud_check = result; }))
                        throw std::runtime_error("Shinkyo HUD validation could not start");
                }
                if (city_startup_hud_check && !*city_startup_hud_check)
                    throw std::runtime_error("Shinkyo HUD is not visible/interactive");
                if (city_startup_hud_check.value_or(false) && utility_tick>=200U && !city_startup_news_requested) {
                    city_startup_news_requested=true;
                    player_ui.speed=ui::SimulationSpeed::Paused;
                    const transport::RoadEdge* busiest=nullptr;
                    for(const auto& edge:routing.edges())
                        if(edge.capacity>0.0&&(!busiest||edge.road_equivalent_flow()/edge.capacity>
                            busiest->road_equivalent_flow()/busiest->capacity))busiest=&edge;
                    if(busiest)core::log_format(core::LogLevel::Info,
                        "Shinkyo transport audit: peak V/C {:.3f}, passenger equiv {:.3f}, freight equiv {:.3f}, capacity {:.3f}, segment {}",
                        busiest->road_equivalent_flow()/busiest->capacity,busiest->passenger_road_equivalent_flow,
                        busiest->freight_road_equivalent_flow,busiest->capacity,busiest->source_segment_id);
                    double homes=0,occupied=0;
                    for(const auto& housing:visual_housing.chunks()) {
                        homes+=housing.residential_capacity;occupied+=housing.occupied_units;
                    }
                    const double vacancy=homes>0?1.0-occupied/homes:1.0;
                    const auto economy_audit=visual_economy.totals();
                    core::log_format(core::LogLevel::Info,
                        "Shinkyo settlement audit: population {} homes {:.0f} occupied {:.0f} vacancy {:.4f} jobs {:.0f} labor {:.0f}",
                        utility_world.total_population(),homes,occupied,vacancy,economy_audit.jobs_available,economy_audit.labor_force);
                    if(homes<1'000'000||vacancy<.02||vacancy>.20||utility_world.total_population()<10'000'000)
                        throw std::runtime_error("Shinkyo live housing/population unit regression");
                    core::log_format(core::LogLevel::Info,"City Feed native journal: {} articles",city_news.history().size());
                    if (!web_ui.check_news_feed_for_test([&](bool result) {
                        city_startup_news_check=result;
                        city_news_release_at=std::chrono::steady_clock::now()+std::chrono::seconds{1};
                    }))
                        throw std::runtime_error("City Feed UI validation could not start");
                }
                if (city_startup_news_check && !*city_startup_news_check)
                    throw std::runtime_error("City Feed archive/article UI validation failed");
                if(city_startup_news_check.value_or(false)&&frame_time>=city_news_release_at&&!city_news_release_requested) {
                    city_news_release_requested=true;
                    if(!web_ui.release_news_feed_for_test([&](bool result){city_startup_news_release=result;}))
                        throw std::runtime_error("City Feed stationary release could not start");
                }
                if(city_startup_news_release && !*city_startup_news_release)
                    throw std::runtime_error("City Feed stationary click lost across paused snapshots");
                if (city_startup_news_release.value_or(false) && city_startup_road_focus_checked && utility_tick >= 200U && priority_test_stage<4U) {
                    if(priority_test_ui && !*priority_test_ui)throw std::runtime_error("Simulation priority Web UI regression");
                    const auto exercise_priority=[&](unsigned stage) {
                        priority_test_ui.reset();
                        if(!web_ui.simulation_priority_for_test(stage,[&](bool ok){priority_test_ui=ok;}))
                            throw std::runtime_error("Simulation priority browser test failed to start");
                        priority_test_next=frame_time+std::chrono::milliseconds{600};
                    };
                    if(priority_test_stage==0U) {exercise_priority(0);priority_test_stage=1;}
                    else if(priority_test_stage==1U && simulation_priority_mode && priority_test_snapshot_posted &&
                            frame_time>=priority_test_next && priority_test_ui.value_or(false)) {
                        if(!simulation_priority_mode || player_ui.speed!=ui::SimulationSpeed::Paused)
                            throw std::runtime_error("F5 repeated key or paused-state regression");
                        priority_test_frame=renderer.frame_serial();priority_test_tick=utility_tick;
                        player_ui.speed=ui::SimulationSpeed::Hundred;
                        exercise_priority(1);priority_test_stage=2;
                    } else if(priority_test_stage==2U && frame_time>=priority_test_next && priority_test_ui.value_or(false) && utility_tick>priority_test_tick+5U) {
                        if(renderer.frame_serial()!=priority_test_frame)throw std::runtime_error("3D rendering continued in priority mode");
                        exercise_priority(2);priority_test_stage=3;
                    } else if(priority_test_stage==3U && !simulation_priority_mode && renderer.frame_serial()>priority_test_frame && frame_time>=priority_test_next && priority_test_ui.value_or(false)) {
                        if(simulation_priority_mode || renderer.frame_serial()<=priority_test_frame || player_ui.speed!=ui::SimulationSpeed::Paused)
                            throw std::runtime_error("Priority mode did not restore rendering and speed");
                        priority_test_stage=4;
                        core::log_format(core::LogLevel::Info,"F5 priority regression passed: {} ticks with no 3D frames, HUD interactive, rendering restored",utility_tick-priority_test_tick);
                    }
                }
                // The initial combined mesh can hit its budget while the complete
                // tiled scene is still being prepared. Inspect committed scene
                // metrics only; browser/F5 completion does not imply GPU readiness.
                // The startup deadline above still fails a scene that never commits.
                if (city_startup_news_release.value_or(false) && city_startup_road_focus_checked &&
                    utility_tick >= 200U && priority_test_stage==4U && construction_scene_ready) {
                    core::log_format(core::LogLevel::Info,"Shinkyo migration audit: initial={} current={} external_in={} external_out={}",startup_initial_population,utility_world.total_population(),audit_migration_in,audit_migration_out);
                    core::log(core::LogLevel::Info,"City Feed stationary mouse down/up survived paused snapshots");
                    core::log(core::LogLevel::Info,"City Feed live regression: actual opening report opened from archive");
                    const auto landmark_count=std::count_if(parcel_buildings.buildings().begin(),
                        parcel_buildings.buildings().end(),[](const auto& b) {return b.floor_count>56U;});
                    const auto low_count=std::count_if(parcel_buildings.buildings().begin(),
                        parcel_buildings.buildings().end(),[](const auto& b) {return b.floor_count<=5U;});
                    core::log_format(core::LogLevel::Info,
                        "Shinkyo live skyline: {} landmarks, {} low-rise buildings, {} total buildings, {} geometry budget skips",
                        landmark_count,low_count,parcel_buildings.buildings().size(),
                        authored_building_metrics.skipped_limits);
                    if (landmark_count!=3 || static_cast<std::size_t>(low_count)<parcel_buildings.buildings().size()/2U ||
                        authored_building_metrics.skipped_limits!=0U)
                        throw std::runtime_error("Shinkyo skyline hierarchy lost at runtime");
                    for (std::size_t service = 0; service < civic::CivicServiceTypeCount; ++service) {
                        const auto& state = visual_civic.services()[service];
                        core::log_format(core::LogLevel::Info, "Shinkyo startup service {}: coverage={} supply={} minimum={}",
                            service, state.mean_coverage_ratio, state.mean_service_ratio, state.minimum_service_ratio);
                        if (state.mean_coverage_ratio < .95 || state.minimum_service_ratio < .90)
                            throw std::runtime_error("Shinkyo startup services are insufficient");
                    }
                    core::log_format(core::LogLevel::Info, "Shinkyo startup regression passed: Web UI ready, HUD checked, {} simulation ticks, {} facilities",
                        utility_tick, visual_civic.facilities().size());
                    city_startup_test_passed = true;
                    break;
                }
            }
#endif
            bool world_input_allowed = !startup_loading_active;
#if defined(METROPLEX_WEB_UI_AVAILABLE)
            world_input_allowed = !startup_loading_active && (!web_ui_enabled || !web_world_input_blocked());
            // WebView messages are not the only way input reaches Win32Window:
            // physical key and pointer messages still arrive at the host HWND.
            // Clear them every captured frame, not only on the capture edge.
            if (!world_input_allowed) cancel_native_world_input();
#endif
            if (window.consume_key(VK_F5)) {
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                if (game_active && web_ui_enabled && web_ui.ready()) {
                    simulation_priority_mode = !simulation_priority_mode;
                    if (simulation_priority_mode) {
                        speed_before_priority = player_ui.speed;
                        if (player_ui.speed != ui::SimulationSpeed::Paused)
                            player_ui.speed = ui::SimulationSpeed::Hundred;
                        player_ui.hud_hidden = false;
                        clear_player_views();
                        player_ui.tool = ui::PlayerTool::Inspect;
                    } else {
                        if(player_ui.speed == ui::SimulationSpeed::Hundred)
                            player_ui.speed = speed_before_priority;
                        deferred_city_visuals = true;
                        page_upload_required = preview_upload_required = building_upload_required = true;
                    }
                    simulation_accumulator=0;
                    last_ui_build_time=std::chrono::steady_clock::time_point::min();
                    last_web_ui_snapshot=std::chrono::steady_clock::time_point::min();
                    core::log_format(core::LogLevel::Info,"Simulation priority mode {}",simulation_priority_mode?"enabled":"disabled");
                }
#endif
            }
            if (simulation_priority_mode) {
                player_ui.hud_hidden=false;
                (void)window.consume_key(VK_DELETE); // No destructive map input while the map is hidden.
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                if(!game_active || !web_ui_enabled || !web_ui.ready()) {
                    simulation_priority_mode=false;
                    deferred_city_visuals=true;
                    if(player_ui.speed==ui::SimulationSpeed::Hundred)player_ui.speed=speed_before_priority;
                }
#endif
            }
            if (window.consume_key(VK_F2)) {
                if (window.key_down(VK_SHIFT)) commercial_price_shortcut_pressed = true;
                else if (!web_pause_menu_open && !simulation_priority_mode) {
                    player_ui.toggle_hud_visibility();
                    last_ui_build_time = std::chrono::steady_clock::time_point::min();
                }
            }
            // System screens must remain reachable even after hiding the HUD.
            if (player_ui.screen != ui::UiScreen::City || web_pause_menu_open)
                player_ui.hud_hidden = false;
#if defined(METROPLEX_WEB_UI_AVAILABLE)
            // Keep the WebView's HWND/compositor and keyboard focus alive.
            // Hiding its controller promotes/demotes the underlying swapchain
            // and performs a synchronous cross-window focus transfer for F2.
            // Only the document HUD should change for a photo-mode toggle.
            if (web_ui_enabled && web_ui.ready() &&
                last_web_hud_hidden != std::optional<bool>{player_ui.hud_hidden}) {
                if (web_ui.set_hud_hidden(player_ui.hud_hidden)) {
                    last_web_hud_hidden = player_ui.hud_hidden;
                    core::log_format(core::LogLevel::Info, "City HUD {}",
                        player_ui.hud_hidden ? "hidden" : "visible");
                }
            }
#endif
            // Exercise terrain picking, magnetic road snapping and preview
            // uploads with a moving cursor, without modifying the city.
            if (perf_pointer_sweep && game_active) {
                if (!perf_pointer_sweep_started) {
                    apply_ui_control(ui::UiControlId::Roads);
                    perf_pointer_sweep_started = true;
                }
                const auto seconds = std::chrono::duration<double>(frame_time - benchmark_started_at).count();
                window.inject_mouse_move(
                    static_cast<int>(window.width() * (0.5 + 0.25 * std::sin(seconds * 1.8))),
                    static_cast<int>(window.height() * (0.64 + 0.12 * std::cos(seconds * 1.3))));
            }
