                if (render_benchmark && benchmark_game_started) {
                    const auto rendered_residency = terrain_heightfield.residency_metrics();
                    if (benchmark_first_valid_ground_frame < 0.0 && rendered_residency.resident_pages != 0U &&
                        terrain_heightfield.sample_height(camera.center_x, camera.center_y)) {
                        benchmark_first_valid_ground_frame = std::chrono::duration<double>(
                            std::chrono::steady_clock::now() - benchmark_started_at).count();
                        benchmark_camera_start_seconds = benchmark_first_valid_ground_frame;
                    }
                    const double capture_time = benchmark_frame_scenario_time;
                    if (capture_time >= benchmark_camera_warmup_seconds &&
                        capture_time < benchmark_camera_end_seconds) {
                        const auto segment_index = static_cast<std::size_t>(
                            (capture_time - benchmark_camera_warmup_seconds) / benchmark_band_segment_seconds);
                        const double within = std::fmod(
                            capture_time - benchmark_camera_warmup_seconds,
                            benchmark_band_segment_seconds);
                        const auto band = graphics::metro_zoom_band(camera.world_height, static_cast<double>(window.width()) / static_cast<double>(window.height()));
                        const auto band_name = band == graphics::MetroZoomBand::Metropolitan ? std::string("METROPOLITAN") : std::string(graphics::metro_zoom_band_name(band));
                        const std::string phase = segment_index != 0U && within < 0.5 ?
                            "zoom_transition" : within < benchmark_camera_moving_seconds ? "moving" : "stopped";
                        const auto key_matches = [&band_name, &phase](const RenderBenchmarkSegment& value) { return value.band == band_name && value.phase == phase; };
                        auto iterator = std::find_if(render_benchmark_segments.begin(), render_benchmark_segments.end(), key_matches);
                        if (iterator == render_benchmark_segments.end()) {
                            render_benchmark_segments.push_back({band_name, phase, benchmark_camera_start_seconds + capture_time, benchmark_camera_start_seconds + capture_time, 0U, 0U, false, {}});
                            iterator = std::prev(render_benchmark_segments.end());
                        }
                        const auto& frame_metrics = renderer.frame_metrics();
                        iterator->final_draw_calls = frame_metrics.scene_draw_calls;
                        iterator->final_triangles = frame_metrics.scene_triangles;
                        std::size_t invalid_pages = 0U;
                        std::size_t nan_detections = 0U;
                        for (const auto* page : terrain_heightfield.resident_pages()) {
                            if (page == nullptr || !page->validate()) { ++invalid_pages; continue; }
                            nan_detections += static_cast<std::size_t>(std::count_if(page->heights.begin(), page->heights.end(),
                                [](float value) { return !std::isfinite(value); }));
                        }
                        const auto camera_position = camera.eye_position();
                        nan_detections += static_cast<std::size_t>(std::count_if(camera_position.begin(), camera_position.end(),
                            [](double value) { return !std::isfinite(value); }));
                        nan_detections += !std::isfinite(camera.center_x) || !std::isfinite(camera.center_y) ||
                            !std::isfinite(camera.target_height) || !std::isfinite(camera.world_height) ||
                            !std::isfinite(camera.distance) ? 1U : 0U;
                        const auto ground_footprint = graphics::metro_camera_ground_footprint(
                            camera, window.width(), window.height(), camera.target_height);
                        const double overview_margin = std::max(
                            graphics::metro_overview_extent(band) * 0.02, camera.world_height * 0.15);
                        const bool overview_covers_footprint = !graphics::metro_draw_overview(band) ||
                            (ground_footprint.valid && graphics::metro_overview_covers_footprint(
                                metro_overview.bounds, ground_footprint, overview_margin));
                        const std::size_t terrain_holes =
                            (frame_metrics.overview_terrain_draws + frame_metrics.detailed_terrain_draws == 0U ||
                                !overview_covers_footprint) ? 1U : 0U;
                        const std::size_t fallbacks = graphics::metro_draw_detailed_terrain(band) &&
                            frame_metrics.detailed_terrain_draws == 0U && frame_metrics.overview_terrain_draws != 0U ? 1U : 0U;
                        if (invalid_pages != 0U || nan_detections != 0U || terrain_holes != 0U) correctness_failed = true;
                        std::size_t pending_pages = 0U;
                        { std::scoped_lock lock(terrain_generation_mutex); pending_pages = terrain_pages_in_flight.size(); }
                        const auto& residency_metrics = terrain_heightfield.residency_metrics();
                        if (invalid_pages == 0U && nan_detections == 0U && pending_pages == 0U) ++benchmark_steady_frames; else benchmark_steady_frames = 0U;
                        if (benchmark_steady_ready < 0.0 && benchmark_steady_frames >= 30U) benchmark_steady_ready = benchmark_camera_start_seconds + capture_time;
                        const auto lod_switch = (benchmark_last_lod_switches != 0U && benchmark_last_lod_switches != zoom_tile_size + zoom_visual_step) ? 1U : 0U;
                        benchmark_last_lod_switches = zoom_tile_size + zoom_visual_step;
                        // Treat the renderer's capture state as authoritative:
                        // the app-level path is only a scheduling request, while
                        // these flags prove that this frame allocated/read back
                        // a swapchain image.  Capture frames are never added to
                        // normal samples, percentile/max calculations, active
                        // train timing, or plateau/resource checks.
                        const bool capture_frame = frame_metrics.frame_capture_requested ||
                            frame_metrics.frame_capture_completed;
                        const bool benchmark_screenshot_frame = benchmark_capture_path.has_value();
                        const bool measure_this_frame = !capture_frame;
                        std::optional<std::string> benchmark_resource_trace;
                        // frame_delta belongs to the interval that ended at this
                        // loop's start. Measure the update + submission + Present
                        // that just completed so a transition spike is attributed
                        // to the band/phase which actually produced it.
                        const double measured_frame_seconds = std::max(1.0e-9,
                            std::chrono::duration<double>(
                                std::chrono::steady_clock::now() - frame_time).count());
                        if (capture_frame) {
                            // Screenshot readback and BMP I/O are deliberately
                            // excluded from frame statistics. Pause the scripted
                            // camera clock as well, otherwise a slow first write
                            // can skip an entire zoom-transition segment and turn
                            // an otherwise valid run into a correctness failure.
                            benchmark_scenario_pause_seconds += measured_frame_seconds;
                            render_benchmark_captures.push_back({
                                benchmark_camera_start_seconds + capture_time,
                                measured_frame_seconds * 1000.0,
                                band_name,
                                phase,
                                frame_metrics.frame_capture_requested,
                                frame_metrics.frame_capture_completed,
                                frame_metrics.frame_capture_succeeded,
                                frame_metrics.frame_capture_readback_resources,
                                frame_metrics.frame_capture_readback_bytes,
                                frame_metrics.frame_capture_readback_creation_ms,
                                frame_metrics.frame_capture_fence_wait_ms,
                                frame_metrics.frame_capture_cpu_readback_ms,
                                frame_metrics.frame_capture_bmp_write_ms,
                                frame_metrics.frame_capture_total_ms});
                        }
                        if (measure_this_frame) {
                            RenderBenchmarkSample sample{};
                            sample.elapsed_seconds = benchmark_camera_start_seconds + capture_time;
                            sample.frame_ms = measured_frame_seconds * 1000.0;
                            sample.fps = 1.0 / measured_frame_seconds;
                            sample.cpu_ms = frame_metrics.cpu_submission_ms; sample.gpu_ms = frame_metrics.gpu_frame_ms; sample.simulation_ms = last_simulation_ms;
                            sample.simulation_steps = frame_simulation_steps;
                            sample.simulation_diagnostics = frame_simulation_diagnostics;
                            sample.draw_calls = frame_metrics.scene_draw_calls; sample.triangles = frame_metrics.scene_triangles; sample.visible_terrain_pages = frame_metrics.visible_terrain_pages;
                            sample.resident_terrain_pages = residency_metrics.resident_pages; sample.pending_terrain_pages = pending_pages;
                            sample.generated = residency_metrics.pages_created; sample.rebuilt = frame_metrics.terrain_upload_pages; sample.uploaded = frame_metrics.terrain_upload_pages; sample.upload_bytes = frame_metrics.terrain_upload_bytes;
                            sample.visible_water_pages = frame_metrics.visible_water_pages; sample.resource_creations = frame_metrics.resource_creations;
                            sample.resource_creations_terrain = frame_metrics.resource_creations_terrain; sample.resource_creations_water = frame_metrics.resource_creations_water; sample.resource_creations_staging = frame_metrics.resource_creations_staging;
                            sample.resource_creations_ui = frame_metrics.resource_creations_ui; sample.resource_creations_screenshot = frame_metrics.resource_creations_screenshot; sample.resource_creations_other = frame_metrics.resource_creations_other;
                            sample.live_default_resources = frame_metrics.live_default_resources;
                            sample.retired_default_resources = frame_metrics.retired_default_resources;
                            sample.pooled_default_resources = frame_metrics.pooled_default_resources;
                            sample.pooled_upload_resources = frame_metrics.pooled_upload_resources;
                            sample.pending_upload_resources = frame_metrics.pending_upload_resources;
                            sample.in_flight_upload_resources = frame_metrics.in_flight_upload_resources;
                            sample.live_default_bytes = frame_metrics.live_default_bytes;
                            sample.retired_default_bytes = frame_metrics.retired_default_bytes;
                            sample.pooled_default_bytes = frame_metrics.pooled_default_bytes;
                            sample.pooled_upload_bytes = frame_metrics.pooled_upload_bytes;
                            sample.pending_upload_bytes = frame_metrics.pending_upload_bytes;
                            sample.in_flight_upload_bytes = frame_metrics.in_flight_upload_bytes;
                            sample.wait_for_frame_ms = frame_metrics.wait_for_frame_ms; sample.terrain_install_ms = frame_metrics.terrain_install_ms; sample.resource_creation_ms = frame_metrics.resource_creation_ms;
                            sample.streaming_apply_ms = residency_metrics.update_ms;
                            sample.streaming_install_ms = residency_metrics.install_ms;
                            sample.streaming_evict_ms = residency_metrics.evict_ms;
                            sample.streaming_publish_ms = residency_metrics.publish_ms;
                            sample.streaming_metrics_ms = residency_metrics.metrics_ms;
                            sample.terrain_cache_ms = benchmark_terrain_cache_executed ? terrain_cache.metrics().mesh_generation_ms : 0.0;
                            sample.water_hydrology_ms = benchmark_water_hydrology_executed ? hydrology.update_metrics().update_ms + water_cache.metrics().generation_ms : 0.0;
                            sample.overview_ms = benchmark_overview_ms; sample.ui_build_ms = benchmark_ui_build_ms;
                            sample.rail_train_active = frame_rail_train_active;
                            sample.rail_slice_revision = frame_rail_slice_revision;
                            sample.rail_static_slice_revision = frame_rail_static_slice_revision;
                            sample.rail_train_visual_revision = frame_rail_train_visual_revision;
                            sample.rail_mesh_rebuilt = frame_rail_mesh_rebuilt;
                            sample.rail_mesh_rebuild_network_changed = frame_rail_mesh_rebuild_network_changed;
                            sample.rail_mesh_rebuild_bounds_changed = frame_rail_mesh_rebuild_bounds_changed;
                            sample.rail_mesh_rebuild_slice_revision_changed = frame_rail_mesh_rebuild_slice_revision_changed;
                            sample.rail_mesh_build_ms = frame_rail_mesh_build_ms;
                            sample.rail_mesh_append_ms = frame_rail_mesh_append_ms;
                            sample.rail_mesh_set_ms = frame_rail_mesh_set_ms;
                            sample.rail_mesh_vertices = frame_rail_mesh_vertices;
                            sample.rail_mesh_indices = frame_rail_mesh_indices;
                            sample.rail_mesh_upload_bytes = frame_rail_mesh_upload_bytes;
                            sample.rail_train_mesh_rebuilt = frame_rail_train_mesh_rebuilt;
                            sample.rail_train_mesh_build_ms = frame_rail_train_mesh_build_ms;
                            sample.rail_train_mesh_set_ms = frame_rail_train_mesh_set_ms;
                            sample.rail_train_mesh_vertices = frame_rail_train_mesh_vertices;
                            sample.rail_train_mesh_indices = frame_rail_train_mesh_indices;
                            sample.rail_train_mesh_upload_bytes = frame_rail_train_mesh_upload_bytes;
                            sample.rail_upload_performed = frame_metrics.rail_upload_performed;
                            sample.rail_upload_revision = frame_metrics.rail_upload_revision;
                            sample.rail_upload_vertices = frame_metrics.rail_upload_vertices;
                            sample.rail_upload_indices = frame_metrics.rail_upload_indices;
                            sample.rail_upload_bytes = frame_metrics.rail_upload_bytes;
                            sample.rail_upload_ms = frame_metrics.rail_upload_ms;
                            sample.rail_train_upload_performed =
                                frame_metrics.rail_train_upload_performed;
                            sample.rail_train_upload_revision =
                                frame_metrics.rail_train_upload_revision;
                            sample.rail_train_upload_vertices =
                                frame_metrics.rail_train_upload_vertices;
                            sample.rail_train_upload_indices =
                                frame_metrics.rail_train_upload_indices;
                            sample.rail_train_upload_bytes =
                                frame_metrics.rail_train_upload_bytes;
                            sample.rail_train_upload_capacity_bytes =
                                frame_metrics.rail_train_upload_capacity_bytes;
                            sample.rail_train_upload_resource_creations =
                                frame_metrics.rail_train_upload_resource_creations;
                            sample.rail_train_upload_ms = frame_metrics.rail_train_upload_ms;
                            sample.command_list_close_ms = frame_metrics.command_list_close_ms;
                            sample.execute_command_lists_ms = frame_metrics.execute_command_lists_ms;
                            sample.present_ms = frame_metrics.present_ms;
                            sample.queue_signal_ms = frame_metrics.queue_signal_ms;
                            sample.lod_switches = lod_switch; sample.fallbacks = fallbacks;
                            sample.terrain_holes = terrain_holes; sample.invalid_pages = invalid_pages;
                            sample.nan_detections = nan_detections;
                            sample.invalid = invalid_pages != 0U || nan_detections != 0U || terrain_holes != 0U;
                            iterator->samples.push_back(sample);
                            const auto active_train_poses = rail_vertical_slice.train_poses();
                            if (benchmark_rail_runtime.required &&
                                benchmark_rail_runtime.motion_seen &&
                                rail_vertical_slice.train_visible() &&
                                benchmark_rail_runtime.active_motion_frame_times_ms.size() <
                                    benchmark_rail_runtime.active_motion_frame_times_ms.capacity() &&
                                std::any_of(active_train_poses.begin(), active_train_poses.end(),
                                    [](const rail::RailVehiclePose& pose) {
                                        return pose.valid && !pose.dwelling;
                                    })) {
                                benchmark_rail_runtime.active_motion_frame_times_ms.push_back(
                                    sample.frame_ms);
                            }
                            iterator->end = sample.elapsed_seconds;
                            iterator->final_draw_calls = sample.draw_calls; iterator->final_triangles = sample.triangles;
                            const auto after_ui_creations = sample.resource_creations >
                                sample.resource_creations_ui ?
                                sample.resource_creations - sample.resource_creations_ui : 0U;
                            const auto non_ui_creations = after_ui_creations >
                                sample.resource_creations_screenshot ?
                                after_ui_creations - sample.resource_creations_screenshot : 0U;
                            if (non_ui_creations != 0U) {
                                std::ostringstream resource_trace;
                                resource_trace << "{\"event\":\"resource_creation\",\"elapsed_seconds\":"
                                    << capture_time << ",\"zoom_band\":\"" << band_name
                                    << "\",\"phase\":\"" << phase << "\",\"total\":"
                                    << sample.resource_creations << ",\"non_ui\":" << non_ui_creations
                                    << ",\"terrain\":" << sample.resource_creations_terrain
                                    << ",\"water\":" << sample.resource_creations_water
                                    << ",\"staging\":" << sample.resource_creations_staging
                                    << ",\"other\":" << sample.resource_creations_other
                                    << ",\"live_default_resources\":" << sample.live_default_resources
                                    << ",\"retired_default_resources\":" << sample.retired_default_resources
                                    << ",\"pooled_default_resources\":" << sample.pooled_default_resources
                                    << ",\"pending_upload_resources\":" << sample.pending_upload_resources
                                    << ",\"in_flight_upload_resources\":" << sample.in_flight_upload_resources
                                    << ",\"live_default_bytes\":" << sample.live_default_bytes
                                    << ",\"retired_default_bytes\":" << sample.retired_default_bytes
                                    << ",\"pooled_default_bytes\":" << sample.pooled_default_bytes
                                    << ",\"pending_upload_bytes\":" << sample.pending_upload_bytes
                                    << ",\"in_flight_upload_bytes\":" << sample.in_flight_upload_bytes
                                    << ",\"visible_terrain_pages\":" << sample.visible_terrain_pages
                                    << ",\"resident_terrain_pages\":" << sample.resident_terrain_pages
                                    << ",\"pending_terrain_pages\":" << sample.pending_terrain_pages
                                    << ",\"visible_water_pages\":" << sample.visible_water_pages << "}";
                                benchmark_resource_trace = resource_trace.str();
                            }
                        }
                        std::ostringstream trace_line;
                        trace_line << "{\"elapsed_seconds\":" << capture_time << ",\"zoom_band\":\"" << band_name << "\",\"phase\":\"" << phase
                            << "\",\"frame_ms\":" << measured_frame_seconds * 1000.0 << ",\"generated_pages\":" << residency_metrics.pages_created
                            << ",\"simulation_steps\":" << frame_simulation_steps
                            << ",\"simulation_ms\":" << last_simulation_ms
                            << ",\"simulation_tick_first\":" << frame_simulation_diagnostics.first_tick
                            << ",\"simulation_tick_last\":" << frame_simulation_diagnostics.last_tick
                            << ",\"simulation_thread_cpu_sampled\":" << (frame_simulation_diagnostics.thread_cpu_sampled ? "true" : "false")
                            << ",\"simulation_thread_cpu_ms\":" << frame_simulation_diagnostics.thread_cpu_ms
                            << ",\"simulation_rail_ms\":" << frame_simulation_diagnostics.rail_ms
                            << ",\"simulation_routing_ms\":" << frame_simulation_diagnostics.routing_ms
                            << ",\"simulation_economy_ms\":" << frame_simulation_diagnostics.economy_ms
                            << ",\"simulation_utility_ms\":" << frame_simulation_diagnostics.utility_ms
                            << ",\"simulation_housing_ms\":" << frame_simulation_diagnostics.housing_ms
                            << ",\"simulation_goods_ms\":" << frame_simulation_diagnostics.goods_ms
                            << ",\"simulation_migration_ms\":" << frame_simulation_diagnostics.migration_ms
                            << ",\"simulation_land_use_ms\":" << frame_simulation_diagnostics.land_use_ms
                            << ",\"simulation_civic_development_ms\":" << frame_simulation_diagnostics.civic_development_ms
                            << ",\"simulation_parcel_projection_ms\":" << frame_simulation_diagnostics.parcel_projection_ms
                            << ",\"simulation_outcomes_finance_ms\":" << frame_simulation_diagnostics.outcomes_finance_ms
                            << ",\"simulation_session_ms\":" << frame_simulation_diagnostics.session_ms
                            << ",\"utility_update_calls\":" << frame_simulation_diagnostics.utility_update_calls
                            << ",\"utility_solve_count\":" << frame_simulation_diagnostics.utility_solve_count
                            << ",\"utility_reused_count\":" << frame_simulation_diagnostics.utility_reused_count
                            << ",\"utility_initial_count\":" << frame_simulation_diagnostics.utility_initial_count
                            << ",\"utility_demand_changed_count\":" << frame_simulation_diagnostics.utility_demand_changed_count
                            << ",\"utility_network_changed_count\":" << frame_simulation_diagnostics.utility_network_changed_count
                            << ",\"utility_cadence_count\":" << frame_simulation_diagnostics.utility_cadence_count
                            << ",\"utility_forced_count\":" << frame_simulation_diagnostics.utility_forced_count
                            << ",\"utility_full_solve_ms\":" << frame_simulation_diagnostics.utility_full_solve_ms
                            << ",\"utility_demand_derivation_ms\":" << frame_simulation_diagnostics.utility_demand_derivation_ms
                            << ",\"utility_water_solve_ms\":" << frame_simulation_diagnostics.utility_water_solve_ms
                            << ",\"utility_sewage_generation_ms\":" << frame_simulation_diagnostics.utility_sewage_generation_ms
                            << ",\"utility_sewage_solve_ms\":" << frame_simulation_diagnostics.utility_sewage_solve_ms
                            << ",\"rail_train_active\":" << (frame_rail_train_active ? "true" : "false")
                            << ",\"rail_slice_revision\":" << frame_rail_slice_revision
                            << ",\"rail_static_slice_revision\":" << frame_rail_static_slice_revision
                            << ",\"rail_train_visual_revision\":" << frame_rail_train_visual_revision
                            << ",\"rail_mesh_rebuilt\":" << (frame_rail_mesh_rebuilt ? "true" : "false")
                            << ",\"rail_mesh_rebuild_network_changed\":" << (frame_rail_mesh_rebuild_network_changed ? "true" : "false")
                            << ",\"rail_mesh_rebuild_bounds_changed\":" << (frame_rail_mesh_rebuild_bounds_changed ? "true" : "false")
                            << ",\"rail_mesh_rebuild_slice_revision_changed\":" << (frame_rail_mesh_rebuild_slice_revision_changed ? "true" : "false")
                            << ",\"rail_mesh_build_ms\":" << frame_rail_mesh_build_ms
                            << ",\"rail_mesh_append_ms\":" << frame_rail_mesh_append_ms
                            << ",\"rail_mesh_set_ms\":" << frame_rail_mesh_set_ms
                            << ",\"rail_mesh_vertices\":" << frame_rail_mesh_vertices
                            << ",\"rail_mesh_indices\":" << frame_rail_mesh_indices
                            << ",\"rail_mesh_upload_bytes\":" << frame_rail_mesh_upload_bytes
                            << ",\"rail_train_mesh_rebuilt\":" << (frame_rail_train_mesh_rebuilt ? "true" : "false")
                            << ",\"rail_train_mesh_build_ms\":" << frame_rail_train_mesh_build_ms
                            << ",\"rail_train_mesh_set_ms\":" << frame_rail_train_mesh_set_ms
                            << ",\"rail_train_mesh_vertices\":" << frame_rail_train_mesh_vertices
                            << ",\"rail_train_mesh_indices\":" << frame_rail_train_mesh_indices
                            << ",\"rail_train_mesh_upload_bytes\":" << frame_rail_train_mesh_upload_bytes
                            << ",\"terrain_upload_pages\":" << frame_metrics.terrain_upload_pages << ",\"terrain_upload_bytes\":" << frame_metrics.terrain_upload_bytes
                            << ",\"overview_updated\":" << (benchmark_overview_updated ? "true" : "false")
                            << ",\"wait_idle_calls\":" << frame_metrics.wait_idle_calls << ",\"wait_for_frame_ms\":" << frame_metrics.wait_for_frame_ms
                            << ",\"cpu_submission_ms\":" << frame_metrics.cpu_submission_ms
                            << ",\"gpu_frame_ms\":" << frame_metrics.gpu_frame_ms
                            << ",\"rail_upload_performed\":" << (frame_metrics.rail_upload_performed ? "true" : "false")
                            << ",\"rail_upload_revision\":" << frame_metrics.rail_upload_revision
                            << ",\"rail_upload_vertices\":" << frame_metrics.rail_upload_vertices
                            << ",\"rail_upload_indices\":" << frame_metrics.rail_upload_indices
                            << ",\"rail_upload_bytes\":" << frame_metrics.rail_upload_bytes
                            << ",\"rail_upload_ms\":" << frame_metrics.rail_upload_ms
                            << ",\"rail_train_upload_performed\":" << (frame_metrics.rail_train_upload_performed ? "true" : "false")
                            << ",\"rail_train_upload_revision\":" << frame_metrics.rail_train_upload_revision
                            << ",\"rail_train_upload_vertices\":" << frame_metrics.rail_train_upload_vertices
                            << ",\"rail_train_upload_indices\":" << frame_metrics.rail_train_upload_indices
                            << ",\"rail_train_upload_bytes\":" << frame_metrics.rail_train_upload_bytes
                            << ",\"rail_train_upload_capacity_bytes\":" << frame_metrics.rail_train_upload_capacity_bytes
                            << ",\"rail_train_upload_resource_creations\":" << frame_metrics.rail_train_upload_resource_creations
                            << ",\"rail_train_upload_ms\":" << frame_metrics.rail_train_upload_ms
                            << ",\"command_list_close_ms\":" << frame_metrics.command_list_close_ms
                            << ",\"execute_command_lists_ms\":" << frame_metrics.execute_command_lists_ms
                            << ",\"present_ms\":" << frame_metrics.present_ms
                            << ",\"queue_signal_ms\":" << frame_metrics.queue_signal_ms
                            << ",\"terrain_install_ms\":" << frame_metrics.terrain_install_ms
                            << ",\"streaming_apply_ms\":" << residency_metrics.update_ms
                            << ",\"streaming_install_ms\":" << residency_metrics.install_ms
                            << ",\"streaming_evict_ms\":" << residency_metrics.evict_ms
                            << ",\"streaming_publish_ms\":" << residency_metrics.publish_ms
                            << ",\"streaming_metrics_ms\":" << residency_metrics.metrics_ms
                            << ",\"terrain_cache_ms\":" << (benchmark_terrain_cache_executed ? terrain_cache.metrics().mesh_generation_ms : 0.0)
                            << ",\"water_hydrology_ms\":" << (benchmark_water_hydrology_executed ? hydrology.update_metrics().update_ms + water_cache.metrics().generation_ms : 0.0)
                            << ",\"overview_build_upload_ms\":" << benchmark_overview_ms << ",\"resource_creation_ms\":" << frame_metrics.resource_creation_ms
                            << ",\"ui_build_ms\":" << benchmark_ui_build_ms
                            << ",\"screenshot_ms\":" << frame_metrics.frame_capture_total_ms
                            << ",\"resource_creations\":" << frame_metrics.resource_creations
                            << ",\"capture_requested\":" << (frame_metrics.frame_capture_requested ? "true" : "false")
                            << ",\"capture_completed\":" << (frame_metrics.frame_capture_completed ? "true" : "false")
                            << ",\"capture_succeeded\":" << (frame_metrics.frame_capture_succeeded ? "true" : "false")
                            << ",\"capture_readback_resources\":" << frame_metrics.frame_capture_readback_resources
                            << ",\"capture_readback_bytes\":" << frame_metrics.frame_capture_readback_bytes
                            << ",\"capture_readback_creation_ms\":" << frame_metrics.frame_capture_readback_creation_ms
                            << ",\"capture_fence_wait_ms\":" << frame_metrics.frame_capture_fence_wait_ms
                            << ",\"capture_cpu_readback_ms\":" << frame_metrics.frame_capture_cpu_readback_ms
                            << ",\"capture_bmp_write_ms\":" << frame_metrics.frame_capture_bmp_write_ms
                            << ",\"capture_excluded_from_measurements\":" << (capture_frame ? "true" : "false")
                            << "}";
                        benchmark_trace_history.push_back(
                            {++benchmark_trace_sequence, trace_line.str()});
                        while (benchmark_trace_history.size() > 3U) benchmark_trace_history.pop_front();
                        const bool long_frame = measured_frame_seconds > 0.01667;
                        if (long_frame) benchmark_trace_after_long = 2U;
                        if (long_frame || benchmark_trace_after_long != 0U) {
                            for (const auto& entry : benchmark_trace_history) {
                                if (entry.sequence <= benchmark_trace_last_emitted) continue;
                                (void)append_benchmark_trace(entry.line);
                                benchmark_trace_last_emitted = entry.sequence;
                            }
                            if (!long_frame && benchmark_trace_after_long != 0U)
                                --benchmark_trace_after_long;
                        }
                        if (benchmark_resource_trace)
                            (void)append_benchmark_trace(std::move(*benchmark_resource_trace));
                        if (capture_frame) {
                            std::ostringstream capture_trace;
                            capture_trace << "{\"event\":\"frame_capture\",\"elapsed_seconds\":" << capture_time
                                << ",\"zoom_band\":\"" << band_name << "\",\"phase\":\"" << phase
                                << "\",\"frame_ms\":" << measured_frame_seconds * 1000.0
                                << ",\"requested\":" << (frame_metrics.frame_capture_requested ? "true" : "false")
                                << ",\"completed\":" << (frame_metrics.frame_capture_completed ? "true" : "false")
                                << ",\"succeeded\":" << (frame_metrics.frame_capture_succeeded ? "true" : "false")
                                << ",\"readback_resources\":" << frame_metrics.frame_capture_readback_resources
                                << ",\"readback_bytes\":" << frame_metrics.frame_capture_readback_bytes
                                << ",\"readback_creation_ms\":" << frame_metrics.frame_capture_readback_creation_ms
                                << ",\"fence_wait_ms\":" << frame_metrics.frame_capture_fence_wait_ms
                                << ",\"cpu_readback_ms\":" << frame_metrics.frame_capture_cpu_readback_ms
                                << ",\"bmp_write_ms\":" << frame_metrics.frame_capture_bmp_write_ms
                                << ",\"total_ms\":" << frame_metrics.frame_capture_total_ms
                                << ",\"excluded_from_measurements\":true}";
                            (void)append_benchmark_trace(capture_trace.str());
                        }
                        if (benchmark_screenshot_frame) {
                            const auto screenshot_key = band_name + "_stopped";
                            const auto capture_result = renderer.take_frame_capture_result();
                            const bool hud_matches_metrics = frame_metrics.scene_draw_calls == benchmark_capture_hud_draw_calls &&
                                frame_metrics.scene_triangles == benchmark_capture_hud_triangles;
                            if (!capture_result || !capture_result->success || !hud_matches_metrics ||
                                benchmark_capture_band != band_name || !benchmark_capture_path) {
                                correctness_failed = true;
                            } else {
                                const double visible_width = graphics::visible_world_width(camera.world_height,
                                    static_cast<double>(window.width()) / static_cast<double>(window.height()));
                                std::ostringstream metadata;
                                metadata << std::setprecision(17);
                                metadata << "{\"file\":\"" << json_escape(benchmark_capture_path->filename().string())
                                    << "\",\"band\":\"" << band_name << "\",\"phase\":\"stopped\""
                                    << ",\"target_x\":" << camera.center_x << ",\"target_z\":" << camera.center_y
                                    << ",\"camera_position\":{\"x\":" << camera_position[0] << ",\"y\":" << camera_position[1]
                                    << ",\"z\":" << camera_position[2] << "},\"target_height\":" << camera.target_height
                                    << ",\"distance\":" << camera.distance << ",\"world_height\":" << camera.world_height
                                    << ",\"visible_width\":" << visible_width << ",\"draw_calls\":" << frame_metrics.scene_draw_calls
                                    << ",\"triangles\":" << frame_metrics.scene_triangles << ",\"frame_serial\":" << capture_result->frame_serial
                                    << ",\"pixel_hash\":\"" << std::format("{:016x}", capture_result->pixel_hash)
                                    << "\",\"non_ui_pixel_hash\":\"" << std::format("{:016x}", capture_result->non_ui_pixel_hash)
                                    << "\",\"hud_matches_metrics\":true,\"ground_footprint_valid\":"
                                    << (ground_footprint.valid ? "true" : "false")
                                    << ",\"ground_footprint_bounds\":{\"minimum_x\":" << ground_footprint.bounds.minimum_x
                                    << ",\"minimum_z\":" << ground_footprint.bounds.minimum_y
                                    << ",\"maximum_x\":" << ground_footprint.bounds.maximum_x
                                    << ",\"maximum_z\":" << ground_footprint.bounds.maximum_y
                                    << "},\"overview_margin\":" << overview_margin
                                    << ",\"actual_overview_bounds\":{\"minimum_x\":" << metro_overview.bounds.minimum_x
                                    << ",\"minimum_z\":" << metro_overview.bounds.minimum_y
                                    << ",\"maximum_x\":" << metro_overview.bounds.maximum_x
                                    << ",\"maximum_z\":" << metro_overview.bounds.maximum_y
                                    << "},\"overview_covers_footprint\":" << (overview_covers_footprint ? "true" : "false") << "}";
                                const auto metadata_text = metadata.str();
                                const bool metadata_written = append_benchmark_metadata(*benchmark_capture_path, metadata_text);
                                if (!metadata_written) correctness_failed = true;
                                iterator->screenshot_matches_final_frame = metadata_written;
                                render_benchmark_screenshots.push_back({band_name, metadata_text,
                                    capture_result->non_ui_pixel_hash});
                                benchmark_screenshots.insert(screenshot_key);
                                std::ostringstream screenshot_trace;
                                screenshot_trace << "{\"event\":\"gpu_backbuffer_capture\",\"zoom_band\":\"" << band_name
                                    << "\",\"frame_serial\":" << capture_result->frame_serial << ",\"pixel_hash\":\""
                                    << std::format("{:016x}", capture_result->pixel_hash) << "\",\"non_ui_pixel_hash\":\""
                                    << std::format("{:016x}", capture_result->non_ui_pixel_hash)
                                    << "\",\"capture_fence_wait_ms\":" << frame_metrics.frame_capture_fence_wait_ms
                                    << ",\"capture_bmp_write_ms\":" << frame_metrics.frame_capture_bmp_write_ms
                                    << ",\"capture_total_ms\":" << frame_metrics.frame_capture_total_ms
                                    << ",\"excluded_from_measurements\":true}";
                                (void)append_benchmark_trace(screenshot_trace.str());
                            }
                        }
                        // Do not let a synchronous capture's CPU wait leak into
                        // the following regular frame interval.
                        if (capture_frame)
                            last_frame_time = std::chrono::steady_clock::now();
                    }
                    if (benchmark_finished) {
                        benchmark_write_results();
                        break;
                    }
                }
