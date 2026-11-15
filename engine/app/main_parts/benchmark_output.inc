        const auto benchmark_write_results = [&] {
            const std::filesystem::path json_path = benchmark_output_dir / "render_benchmark.json";
            const std::filesystem::path csv_path = benchmark_output_dir / "render_benchmark.csv";
            std::error_code output_error;
            std::filesystem::create_directories(json_path.parent_path(), output_error);
            constexpr std::array<std::pair<std::string_view, std::string_view>, 14U> expected_segments{{
                {"CLOSE", "moving"}, {"CLOSE", "stopped"},
                {"BLOCK", "zoom_transition"}, {"BLOCK", "moving"}, {"BLOCK", "stopped"},
                {"DISTRICT", "zoom_transition"}, {"DISTRICT", "moving"}, {"DISTRICT", "stopped"},
                {"CITY", "zoom_transition"}, {"CITY", "moving"}, {"CITY", "stopped"},
                {"METROPOLITAN", "zoom_transition"}, {"METROPOLITAN", "moving"},
                {"METROPOLITAN", "stopped"}}};
            if (render_benchmark_segments.size() != expected_segments.size()) {
                correctness_failed = true;
            } else {
                for (std::size_t index = 0U; index < expected_segments.size(); ++index) {
                    const auto& segment = render_benchmark_segments[index];
                    const auto& expected = expected_segments[index];
                    if (segment.band != expected.first || segment.phase != expected.second || segment.samples.empty()) {
                        correctness_failed = true;
                    }
                }
            }
            std::unordered_set<std::uint64_t> non_ui_hashes;
            for (const auto& screenshot : render_benchmark_screenshots) {
                non_ui_hashes.insert(screenshot.non_ui_pixel_hash);
            }
            if (render_benchmark_screenshots.size() != 5U || non_ui_hashes.size() != 5U ||
                non_ui_hashes.contains(0U)) correctness_failed = true;
            if (visual_scene == L"road-earthwork" &&
                (benchmark_cut_slope_sections == 0U ||
                    benchmark_fill_slope_sections == 0U ||
                    benchmark_retaining_wall_sections == 0U ||
                    benchmark_drainage_sections == 0U)) {
                correctness_failed = true;
            }
            sample_benchmark_rail_runtime();
            const auto active_rail_service = benchmark_rail_runtime.required ?
                std::find_if(rail_network.services().begin(), rail_network.services().end(),
                    [&](const rail::RailService& value) {
                        return value.id == render_benchmark_rail_fixture->service_id;
                    }) : rail_network.services().end();
            const bool active_rail_service_current = !benchmark_rail_runtime.required ||
                (active_rail_service != rail_network.services().end() &&
                    active_rail_service->state == rail::RailOperatingState::Active &&
                    active_rail_service->assigned_trainsets ==
                        render_benchmark_rail_fixture->active_trainsets &&
                    rail_network.depot_has_physical_connection(
                        render_benchmark_rail_fixture->depot_id));
            const auto active_rail_poses = rail_vertical_slice.train_poses();
            const bool active_rail_pose_current = !benchmark_rail_runtime.required ||
                (rail_vertical_slice.train_visible() && std::any_of(
                    active_rail_poses.begin(), active_rail_poses.end(),
                    [](const rail::RailVehiclePose& pose) { return pose.valid; }));
            const bool rail_runtime_verification_failed = benchmark_rail_runtime.required &&
                (!benchmark_rail_runtime.setup_ready ||
                    !benchmark_rail_runtime.service_operating_seen ||
                    !benchmark_rail_runtime.train_visible_seen ||
                    !benchmark_rail_runtime.valid_pose_seen ||
                    !benchmark_rail_runtime.motion_seen ||
                    benchmark_rail_runtime.fixed_tick_calls == 0U ||
                    benchmark_rail_runtime.maximum_pose_count !=
                        render_benchmark_rail_fixture->active_trainsets ||
                    benchmark_rail_runtime.active_motion_frame_times_ms.empty() ||
                    !active_rail_service_current || !active_rail_pose_current);
            if (rail_runtime_verification_failed) correctness_failed = true;

            std::size_t measured_frame_count = 0U;
            double measured_frame_max_ms = 0.0;
            for (const auto& segment : render_benchmark_segments) {
                for (const auto& sample : segment.samples) {
                    ++measured_frame_count;
                    measured_frame_max_ms = std::max(measured_frame_max_ms, sample.frame_ms);
                }
            }
            const bool absolute_60fps_verified = measured_frame_count != 0U &&
                measured_frame_max_ms <= 16.67;
            std::size_t capture_request_count = 0U;
            std::size_t capture_completion_count = 0U;
            std::size_t capture_success_count = 0U;
            std::size_t capture_readback_resources = 0U;
            std::size_t capture_readback_bytes = 0U;
            double capture_readback_creation_ms = 0.0;
            double capture_fence_wait_ms = 0.0;
            double capture_cpu_readback_ms = 0.0;
            double capture_bmp_write_ms = 0.0;
            double capture_total_ms = 0.0;
            std::vector<double> capture_frame_times;
            capture_frame_times.reserve(render_benchmark_captures.size());
            for (const auto& capture : render_benchmark_captures) {
                capture_request_count += capture.requested ? 1U : 0U;
                capture_completion_count += capture.completed ? 1U : 0U;
                capture_success_count += capture.succeeded ? 1U : 0U;
                capture_readback_resources += capture.readback_resources;
                capture_readback_bytes += capture.readback_bytes;
                capture_readback_creation_ms += capture.readback_creation_ms;
                capture_fence_wait_ms += capture.fence_wait_ms;
                capture_cpu_readback_ms += capture.cpu_readback_ms;
                capture_bmp_write_ms += capture.bmp_write_ms;
                capture_total_ms += capture.total_ms;
                capture_frame_times.push_back(capture.frame_ms);
            }
            std::sort(capture_frame_times.begin(), capture_frame_times.end());
            const auto capture_p99_index = capture_frame_times.empty() ? 0U :
                static_cast<std::size_t>(std::ceil(0.99 *
                    static_cast<double>(capture_frame_times.size()))) - 1U;
            const double capture_frame_p99_ms = capture_frame_times.empty() ? 0.0 :
                capture_frame_times[capture_p99_index];
            const double capture_frame_max_ms = capture_frame_times.empty() ? 0.0 :
                capture_frame_times.back();
            auto active_motion_frame_times = benchmark_rail_runtime.active_motion_frame_times_ms;
            std::sort(active_motion_frame_times.begin(), active_motion_frame_times.end());
            const auto active_motion_p99_index = active_motion_frame_times.empty() ? 0U :
                static_cast<std::size_t>(std::ceil(0.99 *
                    static_cast<double>(active_motion_frame_times.size()))) - 1U;
            const double active_motion_p99_ms = active_motion_frame_times.empty() ? 0.0 :
                active_motion_frame_times[active_motion_p99_index];
            const double active_motion_max_ms = active_motion_frame_times.empty() ? 0.0 :
                active_motion_frame_times.back();
            const auto trace_path = benchmark_output_dir / "render_benchmark_trace.jsonl";
            std::ofstream trace(trace_path, std::ios::trunc);
            if (!trace) {
                correctness_failed = true;
                core::log_format(core::LogLevel::Error,
                    "Render benchmark could not open trace output {}", trace_path.string());
            } else {
                for (const auto& line : benchmark_trace_lines) trace << line << '\n';
                trace.flush();
                if (!trace) {
                    correctness_failed = true;
                    core::log_format(core::LogLevel::Error,
                        "Render benchmark could not write trace output {}", trace_path.string());
                }
            }
            std::ofstream json(json_path, std::ios::trunc);
            std::ofstream csv(csv_path, std::ios::trunc);
            csv << "scenario,zoom_band,phase,start_seconds,end_seconds,fps,frame_time_p50_ms,frame_time_p95_ms,frame_time_p99_ms,frame_time_max_ms,cpu_submission_ms,gpu_frame_ms,simulation_ms,draw_calls,triangles,visible_terrain_pages,resident_terrain_pages,pending_terrain_pages,terrain_pages_generated,terrain_pages_rebuilt,terrain_pages_uploaded,terrain_upload_bytes,visible_water_pages,resource_creations,lod_switches,fallbacks,terrain_holes,invalid_pages,nan_detections,live_default_resources,retired_default_resources,pooled_default_resources,pooled_upload_resources,pending_upload_resources,in_flight_upload_resources,live_default_bytes,retired_default_bytes,pooled_default_bytes,pooled_upload_bytes,pending_upload_bytes,in_flight_upload_bytes\n";
            const auto total_resource_count = [](const RenderBenchmarkSample& sample) {
                return sample.live_default_resources + sample.retired_default_resources +
                    sample.pooled_default_resources + sample.pooled_upload_resources +
                    sample.pending_upload_resources + sample.in_flight_upload_resources;
            };
            const auto total_resource_bytes = [](const RenderBenchmarkSample& sample) {
                return sample.live_default_bytes + sample.retired_default_bytes +
                    sample.pooled_default_bytes + sample.pooled_upload_bytes +
                    sample.pending_upload_bytes + sample.in_flight_upload_bytes;
            };
            constexpr std::size_t maximum_bounded_buffer_resources = 2048U;
            constexpr std::size_t maximum_bounded_buffer_bytes = 512U * 1024U * 1024U;
            for (const auto& segment : render_benchmark_segments) {
                std::vector<double> frame_times;
                for (const auto& sample : segment.samples) frame_times.push_back(sample.frame_ms);
                std::sort(frame_times.begin(), frame_times.end());
                const auto p99_index = frame_times.empty() ? 0U : static_cast<std::size_t>(std::ceil(0.99 * static_cast<double>(frame_times.size()))) - 1U;
                const double p99 = frame_times.empty() ? 0.0 : frame_times[p99_index];
                const double max_frame = frame_times.empty() ? 0.0 : frame_times.back();
                if (p99 > 16.67 || (segment.phase == "zoom_transition" && max_frame > 33.3)) performance_failed = true;
                for (const auto& sample : segment.samples) {
                    if (total_resource_count(sample) > maximum_bounded_buffer_resources ||
                        total_resource_bytes(sample) > maximum_bounded_buffer_bytes) {
                        resource_plateau_failed = true;
                    }
                }
                if (segment.phase == "stopped" && segment.samples.size() >= 8U) {
                    const double plateau_cutoff_seconds =
                        segment.start + (segment.end - segment.start) * 0.75;
                    for (auto sample = segment.samples.begin(); sample != segment.samples.end(); ++sample) {
                        if (sample->elapsed_seconds < plateau_cutoff_seconds) continue;
                        const auto after_ui_creations = sample->resource_creations >
                            sample->resource_creations_ui ?
                            sample->resource_creations - sample->resource_creations_ui : 0U;
                        const auto non_ui_creations = after_ui_creations >
                            sample->resource_creations_screenshot ?
                            after_ui_creations - sample->resource_creations_screenshot : 0U;
                        if (non_ui_creations != 0U) resource_plateau_failed = true;
                    }
                }
            }
            if (resource_plateau_failed) correctness_failed = true;
            json << "{\n  \"scenario\": \"fixed_renderer\",\n  \"width\": 1920,\n  \"height\": 1080,\n  \"vsync\": false,\n  \"graphics_preset\": \"Medium\",\n  \"road_density\": \"" << fixed_road_density_name(fixed_road_density) << "\",\n  \"build_configuration\": \"" << benchmark_build_configuration
                << "\",\n  \"build_commit\":\"" << METROPLEX_BUILD_COMMIT
                << "\",\n  \"build_dirty\":\"" << METROPLEX_BUILD_DIRTY
                << "\",\n  \"earthwork_render\":{\"cut_slope_sections\":"
                << benchmark_cut_slope_sections
                << ",\"fill_slope_sections\":" << benchmark_fill_slope_sections
                << ",\"retaining_wall_sections\":" << benchmark_retaining_wall_sections
                << ",\"drainage_sections\":" << benchmark_drainage_sections
                << "},\n  \"percentile_definition\":\"nearest_rank_ceil_p_times_N"
                << "\",\n  \"adapter\": {\"name\":\"" << json_escape(renderer.adapter_name())
                << "\",\"driver_version\":\"" << json_escape(renderer.adapter_driver_version())
                << "\",\"vendor_id\":" << renderer.adapter_vendor_id()
                << ",\"device_id\":" << renderer.adapter_device_id()
                << ",\"dedicated_video_memory_bytes\":" << renderer.adapter_dedicated_video_memory() << "},\n"
                << "  \"correctness_failed\": " << (correctness_failed ? "true" : "false") << ",\n  \"performance_failed\": " << (performance_failed ? "true" : "false") << ",\n  \"resource_plateau_failed\": " << (resource_plateau_failed ? "true" : "false") << ",\n  \"startup_seconds\": " << std::chrono::duration<double>(benchmark_started_at - benchmark_started_at).count() << ",\n  \"new_game_start_seconds\": " << benchmark_game_start_seconds << ",\n  \"world_authority_ready_seconds\": " << benchmark_world_authority_ready << ",\n  \"first_valid_ground_frame_seconds\": " << benchmark_first_valid_ground_frame << ",\n  \"steady_ready_seconds\": " << benchmark_steady_ready << ",\n  \"terrain_fixture\": \"" << terrain_fixture_name(terrain_heightfield.config().fixture, terrain_heightfield.config().generator_version, terrain_heightfield.config().blueprint_preset) << "\",\n  \"seed\": " << terrain_config.seed
                << ",\n  \"frame_budget_contract\": {\"target_fps\":60,\"legacy_p99_frame_time_budget_ms\":16.67,\"legacy_zoom_transition_max_frame_time_budget_ms\":33.3,\"observed_max_frame_time_ms\":" << measured_frame_max_ms
                << ",\"measured_frame_count\":" << measured_frame_count
                << ",\"capture_frame_count_excluded\":" << render_benchmark_captures.size()
                << ",\"capture_frames_excluded_from_percentiles\":true"
                << ",\"absolute_60fps_verified\":" << (absolute_60fps_verified ? "true" : "false") << "},\n"
                << "  \"rail_runtime\": {\"fixture_active\":" << (benchmark_rail_runtime.required ? "true" : "false")
                << ",\"service_id\":" << (render_benchmark_rail_fixture ? render_benchmark_rail_fixture->service_id : 0U)
                << ",\"expected_trainsets\":" << (render_benchmark_rail_fixture ? render_benchmark_rail_fixture->active_trainsets : 0U)
                << ",\"setup_ready\":" << (benchmark_rail_runtime.setup_ready ? "true" : "false")
                << ",\"service_operating_seen\":" << (benchmark_rail_runtime.service_operating_seen ? "true" : "false")
                << ",\"train_visible_seen\":" << (benchmark_rail_runtime.train_visible_seen ? "true" : "false")
                << ",\"valid_pose_seen\":" << (benchmark_rail_runtime.valid_pose_seen ? "true" : "false")
                << ",\"motion_seen\":" << (benchmark_rail_runtime.motion_seen ? "true" : "false")
                << ",\"fixed_tick_calls\":" << benchmark_rail_runtime.fixed_tick_calls
                << ",\"maximum_pose_count\":" << benchmark_rail_runtime.maximum_pose_count
                << ",\"motion_threshold_metres\":" << benchmark_rail_motion_threshold_metres
                << ",\"maximum_displacement_metres\":" << benchmark_rail_runtime.maximum_displacement_metres
                << ",\"active_motion_sample_count\":" << active_motion_frame_times.size()
                << ",\"active_motion_frame_time_p99_ms\":" << active_motion_p99_ms
                << ",\"active_motion_frame_time_max_ms\":" << active_motion_max_ms
                << ",\"active_motion_p99_within_60fps\":" <<
                    (!active_motion_frame_times.empty() && active_motion_p99_ms <= 16.67 ? "true" : "false")
                << ",\"verification_failed\":" << (rail_runtime_verification_failed ? "true" : "false") << "},\n"
                << "  \"capture_metrics\": {\"capture_frame_count\":" << render_benchmark_captures.size()
                << ",\"request_count\":" << capture_request_count
                << ",\"completion_count\":" << capture_completion_count
                << ",\"success_count\":" << capture_success_count
                << ",\"readback_resources\":" << capture_readback_resources
                << ",\"readback_bytes\":" << capture_readback_bytes
                << ",\"readback_creation_ms\":" << capture_readback_creation_ms
                << ",\"fence_wait_ms\":" << capture_fence_wait_ms
                << ",\"cpu_readback_ms\":" << capture_cpu_readback_ms
                << ",\"bmp_write_ms\":" << capture_bmp_write_ms
                << ",\"total_ms\":" << capture_total_ms
                << ",\"frame_time_p99_ms\":" << capture_frame_p99_ms
                << ",\"frame_time_max_ms\":" << capture_frame_max_ms
                << ",\"excluded_from_normal_frame_statistics\":true},\n"
                << "  \"segments\": [\n";
            const auto percentile = [](std::vector<double> values, double p) {
                if (values.empty()) return 0.0;
                std::sort(values.begin(), values.end());
                const auto index = static_cast<std::size_t>(std::ceil(p * static_cast<double>(values.size()))) - 1U;
                return values[index];
            };
            const auto timing_fields = [](std::string_view name, const std::vector<RenderBenchmarkSample>& samples,
                                          auto getter) {
                std::size_t active = 0U;
                double total = 0.0;
                double maximum = 0.0;
                for (const auto& sample : samples) {
                    const double value = getter(sample);
                    if (value > 0.0) {
                        ++active;
                        total += value;
                        maximum = std::max(maximum, value);
                    }
                }
                const double mean = active == 0U ? 0.0 : total / static_cast<double>(active);
                return std::format(",\"{}_active_frames\":{},\"{}_total_ms\":{},\"{}_mean_active_ms\":{},\"{}_max_ms\":{}",
                    name, active, name, total, name, mean, name, maximum);
            };
            for (std::size_t index = 0U; index < render_benchmark_segments.size(); ++index) {
                const auto& segment = render_benchmark_segments[index];
                std::vector<double> frame_times;
                double cpu = 0.0, gpu = 0.0, simulation = 0.0;
                std::size_t draws = 0U, triangles = 0U, visible = 0U, resident = 0U, pending = 0U;
                std::size_t generated = 0U, rebuilt = 0U, uploaded = 0U, bytes = 0U, water = 0U, resources = 0U, resource_terrain = 0U, resource_water = 0U, resource_staging = 0U, resource_ui = 0U, resource_screenshot = 0U, resource_other = 0U, lod = 0U;
                std::size_t fallbacks = 0U, terrain_holes = 0U, invalid_pages = 0U, nan_detections = 0U;
                std::size_t live_default = 0U, retired_default = 0U, pooled_default = 0U, pooled_upload = 0U;
                std::size_t pending_upload = 0U, in_flight_upload = 0U;
                std::size_t live_default_bytes = 0U, retired_default_bytes = 0U;
                std::size_t pooled_default_bytes = 0U, pooled_upload_bytes = 0U;
                std::size_t pending_upload_bytes = 0U, in_flight_upload_bytes = 0U;
                std::size_t simulation_steps_total = 0U;
                std::size_t rail_train_active_frames = 0U;
                std::size_t rail_mesh_rebuilds = 0U;
                std::size_t rail_mesh_rebuild_network_changed = 0U;
                std::size_t rail_mesh_rebuild_bounds_changed = 0U;
                std::size_t rail_mesh_rebuild_slice_revision_changed = 0U;
                std::size_t rail_mesh_vertices_max = 0U;
                std::size_t rail_mesh_indices_max = 0U;
                std::size_t rail_mesh_upload_bytes_total = 0U;
                std::size_t rail_static_rebuilds_during_motion = 0U;
                std::size_t rail_upload_events = 0U;
                std::size_t rail_static_upload_events_during_motion = 0U;
                std::size_t rail_upload_vertices_max = 0U;
                std::size_t rail_upload_indices_max = 0U;
                std::size_t rail_upload_bytes_total = 0U;
                std::size_t rail_train_mesh_rebuilds = 0U;
                std::size_t rail_train_mesh_vertices_max = 0U;
                std::size_t rail_train_mesh_indices_max = 0U;
                std::size_t rail_train_mesh_upload_bytes_total = 0U;
                std::size_t rail_train_upload_events = 0U;
                std::size_t rail_train_upload_vertices_max = 0U;
                std::size_t rail_train_upload_indices_max = 0U;
                std::size_t rail_train_upload_bytes_total = 0U;
                std::size_t rail_train_upload_capacity_bytes_max = 0U;
                std::size_t rail_train_upload_resource_creations = 0U;
                std::uint64_t rail_slice_revision_max = 0U;
                std::uint64_t rail_static_slice_revision_max = 0U;
                std::uint64_t rail_train_visual_revision_max = 0U;
                std::uint64_t rail_upload_revision_max = 0U;
                std::uint64_t rail_train_upload_revision_max = 0U;
                std::size_t maximum_total_buffer_resources = 0U;
                std::size_t maximum_total_buffer_bytes = 0U;
                std::size_t plateau_samples_checked = 0U;
                std::size_t plateau_creation_frames = 0U;
                std::size_t plateau_non_ui_creations = 0U;
                double wait_for_frame = 0.0, terrain_install = 0.0, streaming_apply = 0.0,
                    streaming_install = 0.0, streaming_evict = 0.0, streaming_publish = 0.0,
                    streaming_metrics = 0.0, terrain_cache = 0.0, water_hydrology = 0.0,
                    overview = 0.0, resource_creation = 0.0, ui_build = 0.0, screenshot = 0.0;
                for (std::size_t sample_index = 0U; sample_index < segment.samples.size(); ++sample_index) {
                    const auto& sample = segment.samples[sample_index];
                    frame_times.push_back(sample.frame_ms); cpu += sample.cpu_ms; gpu += sample.gpu_ms; simulation += sample.simulation_ms;
                    simulation_steps_total += sample.simulation_steps;
                    draws += sample.draw_calls; triangles += sample.triangles; visible += sample.visible_terrain_pages; resident += sample.resident_terrain_pages; pending += sample.pending_terrain_pages;
                    generated += sample.generated; rebuilt += sample.rebuilt;
                    uploaded += sample.uploaded; bytes += sample.upload_bytes; water += sample.visible_water_pages;
                    resources += sample.resource_creations; lod += sample.lod_switches;
                    resource_terrain += sample.resource_creations_terrain; resource_water += sample.resource_creations_water; resource_staging += sample.resource_creations_staging; resource_ui += sample.resource_creations_ui; resource_screenshot += sample.resource_creations_screenshot; resource_other += sample.resource_creations_other;
                    wait_for_frame += sample.wait_for_frame_ms; terrain_install += sample.terrain_install_ms;
                    streaming_apply += sample.streaming_apply_ms; streaming_install += sample.streaming_install_ms;
                    streaming_evict += sample.streaming_evict_ms; streaming_publish += sample.streaming_publish_ms;
                    streaming_metrics += sample.streaming_metrics_ms; terrain_cache += sample.terrain_cache_ms;
                    water_hydrology += sample.water_hydrology_ms; overview += sample.overview_ms;
                    resource_creation += sample.resource_creation_ms; ui_build += sample.ui_build_ms;
                    screenshot += sample.screenshot_ms;
                    fallbacks += sample.fallbacks; terrain_holes += sample.terrain_holes;
                    invalid_pages += sample.invalid_pages; nan_detections += sample.nan_detections;
                    live_default += sample.live_default_resources; retired_default += sample.retired_default_resources;
                    pooled_default += sample.pooled_default_resources; pooled_upload += sample.pooled_upload_resources;
                    pending_upload += sample.pending_upload_resources;
                    in_flight_upload += sample.in_flight_upload_resources;
                    live_default_bytes += sample.live_default_bytes;
                    retired_default_bytes += sample.retired_default_bytes;
                    pooled_default_bytes += sample.pooled_default_bytes; pooled_upload_bytes += sample.pooled_upload_bytes;
                    pending_upload_bytes += sample.pending_upload_bytes;
                    in_flight_upload_bytes += sample.in_flight_upload_bytes;
                    rail_train_active_frames += sample.rail_train_active ? 1U : 0U;
                    rail_slice_revision_max = std::max(rail_slice_revision_max, sample.rail_slice_revision);
                    rail_static_slice_revision_max = std::max(rail_static_slice_revision_max,
                        sample.rail_static_slice_revision);
                    rail_train_visual_revision_max = std::max(rail_train_visual_revision_max,
                        sample.rail_train_visual_revision);
                    rail_mesh_rebuilds += sample.rail_mesh_rebuilt ? 1U : 0U;
                    rail_mesh_rebuild_network_changed += sample.rail_mesh_rebuild_network_changed ? 1U : 0U;
                    rail_mesh_rebuild_bounds_changed += sample.rail_mesh_rebuild_bounds_changed ? 1U : 0U;
                    rail_mesh_rebuild_slice_revision_changed += sample.rail_mesh_rebuild_slice_revision_changed ? 1U : 0U;
                    rail_mesh_vertices_max = std::max(rail_mesh_vertices_max, sample.rail_mesh_vertices);
                    rail_mesh_indices_max = std::max(rail_mesh_indices_max, sample.rail_mesh_indices);
                    rail_mesh_upload_bytes_total += sample.rail_mesh_upload_bytes;
                    rail_upload_events += sample.rail_upload_performed ? 1U : 0U;
                    if (sample.rail_train_active) {
                        rail_static_rebuilds_during_motion += sample.rail_mesh_rebuilt ? 1U : 0U;
                        rail_static_upload_events_during_motion +=
                            sample.rail_upload_performed ? 1U : 0U;
                    }
                    rail_upload_revision_max = std::max(rail_upload_revision_max, sample.rail_upload_revision);
                    rail_upload_vertices_max = std::max(rail_upload_vertices_max, sample.rail_upload_vertices);
                    rail_upload_indices_max = std::max(rail_upload_indices_max, sample.rail_upload_indices);
                    rail_upload_bytes_total += sample.rail_upload_bytes;
                    rail_train_mesh_rebuilds += sample.rail_train_mesh_rebuilt ? 1U : 0U;
                    rail_train_mesh_vertices_max = std::max(rail_train_mesh_vertices_max,
                        sample.rail_train_mesh_vertices);
                    rail_train_mesh_indices_max = std::max(rail_train_mesh_indices_max,
                        sample.rail_train_mesh_indices);
                    rail_train_mesh_upload_bytes_total += sample.rail_train_mesh_upload_bytes;
                    rail_train_upload_events += sample.rail_train_upload_performed ? 1U : 0U;
                    rail_train_upload_revision_max = std::max(rail_train_upload_revision_max,
                        sample.rail_train_upload_revision);
                    rail_train_upload_vertices_max = std::max(rail_train_upload_vertices_max,
                        sample.rail_train_upload_vertices);
                    rail_train_upload_indices_max = std::max(rail_train_upload_indices_max,
                        sample.rail_train_upload_indices);
                    rail_train_upload_bytes_total += sample.rail_train_upload_bytes;
                    rail_train_upload_capacity_bytes_max = std::max(
                        rail_train_upload_capacity_bytes_max,
                        sample.rail_train_upload_capacity_bytes);
                    rail_train_upload_resource_creations +=
                        sample.rail_train_upload_resource_creations;
                    maximum_total_buffer_resources = std::max(
                        maximum_total_buffer_resources, total_resource_count(sample));
                    maximum_total_buffer_bytes = std::max(
                        maximum_total_buffer_bytes, total_resource_bytes(sample));
                    if (segment.phase == "stopped" &&
                        segment.samples.size() >= 8U &&
                        sample.elapsed_seconds >= segment.start + (segment.end - segment.start) * 0.75) {
                        ++plateau_samples_checked;
                        const auto after_ui_creations = sample.resource_creations >
                            sample.resource_creations_ui ?
                            sample.resource_creations - sample.resource_creations_ui : 0U;
                        const auto non_ui_creations = after_ui_creations >
                            sample.resource_creations_screenshot ?
                            after_ui_creations - sample.resource_creations_screenshot : 0U;
                        if (non_ui_creations != 0U) {
                            ++plateau_creation_frames;
                            plateau_non_ui_creations += non_ui_creations;
                        }
                    }
                }
                const auto count = std::max<std::size_t>(1U, segment.samples.size());
                const auto avg = [count](std::size_t value) { return static_cast<double>(value) / static_cast<double>(count); };
                const auto avg_double = [count](double value) { return value / static_cast<double>(count); };
                const auto simulation_counter_total = [&segment](auto accessor) {
                    return std::accumulate(segment.samples.begin(), segment.samples.end(), std::uint64_t{0U},
                        [&](std::uint64_t total, const RenderBenchmarkSample& sample) {
                            return total + static_cast<std::uint64_t>(accessor(sample.simulation_diagnostics));
                        });
                };
                const double elapsed_seconds = std::accumulate(frame_times.begin(), frame_times.end(), 0.0) / 1000.0;
                const double fps = frame_times.empty() || elapsed_seconds <= 0.0 ? 0.0 : static_cast<double>(frame_times.size()) / elapsed_seconds;
                const double p50 = percentile(frame_times, 0.50), p95 = percentile(frame_times, 0.95), p99 = percentile(frame_times, 0.99);
                const double duration = std::max(0.0, segment.end - segment.start);
                const double max_frame = frame_times.empty() ? 0.0 : *std::max_element(frame_times.begin(), frame_times.end());
                if (p99 > 16.67 || (segment.phase == "zoom_transition" && max_frame > 33.3)) performance_failed = true;
                json << "    {\"zoom_band\":\"" << segment.band << "\",\"phase\":\"" << segment.phase << "\",\"start_seconds\":" << segment.start << ",\"end_seconds\":" << segment.end << ",\"duration_seconds\":" << duration << ",\"sample_count\":" << segment.samples.size()
                    << ",\"fps\":" << fps << ",\"frame_time_p50_ms\":" << p50 << ",\"frame_time_p95_ms\":" << p95 << ",\"frame_time_p99_ms\":" << p99 << ",\"frame_time_max_ms\":" << (frame_times.empty() ? 0.0 : *std::max_element(frame_times.begin(), frame_times.end()))
                    << ",\"cpu_submission_ms\":" << avg_double(cpu) << ",\"gpu_frame_ms\":" << avg_double(gpu) << ",\"simulation_ms\":" << avg_double(simulation) << ",\"simulation_steps_total\":" << simulation_steps_total << ",\"simulation_steps_mean\":" << avg(simulation_steps_total) << ",\"draw_calls\":" << avg(draws) << ",\"triangles\":" << avg(triangles)
                    << ",\"final_frame_draw_calls\":" << segment.final_draw_calls << ",\"final_frame_triangles\":" << segment.final_triangles << ",\"screenshot_matches_final_frame\":" << (segment.screenshot_matches_final_frame ? "true" : "false")
                    << ",\"wait_for_frame_ms\":" << avg_double(wait_for_frame) << ",\"terrain_install_ms\":" << avg_double(terrain_install)
                    << ",\"streaming_apply_ms\":" << avg_double(streaming_apply)
                    << ",\"streaming_install_ms\":" << avg_double(streaming_install)
                    << ",\"streaming_evict_ms\":" << avg_double(streaming_evict)
                    << ",\"streaming_publish_ms\":" << avg_double(streaming_publish)
                    << ",\"streaming_metrics_ms\":" << avg_double(streaming_metrics)
                    << ",\"terrain_cache_ms\":" << avg_double(terrain_cache) << ",\"water_hydrology_ms\":" << avg_double(water_hydrology) << ",\"overview_build_upload_ms\":" << avg_double(overview) << ",\"resource_creation_ms\":" << avg_double(resource_creation) << ",\"ui_build_ms\":" << avg_double(ui_build) << ",\"screenshot_ms\":" << avg_double(screenshot)
                    << timing_fields("wait_for_frame", segment.samples, [](const auto& sample) { return sample.wait_for_frame_ms; })
                    << timing_fields("terrain_install", segment.samples, [](const auto& sample) { return sample.terrain_install_ms; })
                    << timing_fields("streaming_apply", segment.samples, [](const auto& sample) { return sample.streaming_apply_ms; })
                    << timing_fields("streaming_install", segment.samples, [](const auto& sample) { return sample.streaming_install_ms; })
                    << timing_fields("streaming_evict", segment.samples, [](const auto& sample) { return sample.streaming_evict_ms; })
                    << timing_fields("streaming_publish", segment.samples, [](const auto& sample) { return sample.streaming_publish_ms; })
                    << timing_fields("streaming_metrics", segment.samples, [](const auto& sample) { return sample.streaming_metrics_ms; })
                    << timing_fields("terrain_cache", segment.samples, [](const auto& sample) { return sample.terrain_cache_ms; })
                    << timing_fields("water_hydrology", segment.samples, [](const auto& sample) { return sample.water_hydrology_ms; })
                    << timing_fields("overview_build_upload", segment.samples, [](const auto& sample) { return sample.overview_ms; })
                    << timing_fields("resource_creation", segment.samples, [](const auto& sample) { return sample.resource_creation_ms; })
                    << timing_fields("ui_build", segment.samples, [](const auto& sample) { return sample.ui_build_ms; })
                    << timing_fields("screenshot", segment.samples, [](const auto& sample) { return sample.screenshot_ms; })
                    << timing_fields("rail_mesh_build", segment.samples, [](const auto& sample) { return sample.rail_mesh_build_ms; })
                    << timing_fields("rail_mesh_append", segment.samples, [](const auto& sample) { return sample.rail_mesh_append_ms; })
                    << timing_fields("rail_mesh_set", segment.samples, [](const auto& sample) { return sample.rail_mesh_set_ms; })
                    << timing_fields("rail_train_mesh_build", segment.samples, [](const auto& sample) { return sample.rail_train_mesh_build_ms; })
                    << timing_fields("rail_train_mesh_set", segment.samples, [](const auto& sample) { return sample.rail_train_mesh_set_ms; })
                    << timing_fields("rail_upload", segment.samples, [](const auto& sample) { return sample.rail_upload_ms; })
                    << timing_fields("rail_train_upload", segment.samples, [](const auto& sample) { return sample.rail_train_upload_ms; })
                    << timing_fields("command_list_close", segment.samples, [](const auto& sample) { return sample.command_list_close_ms; })
                    << timing_fields("execute_command_lists", segment.samples, [](const auto& sample) { return sample.execute_command_lists_ms; })
                    << timing_fields("present", segment.samples, [](const auto& sample) { return sample.present_ms; })
                    << timing_fields("queue_signal", segment.samples, [](const auto& sample) { return sample.queue_signal_ms; })
                    << timing_fields("simulation_thread_cpu", segment.samples, [](const auto& sample) { return sample.simulation_diagnostics.thread_cpu_ms; })
                    << timing_fields("simulation_rail", segment.samples, [](const auto& sample) { return sample.simulation_diagnostics.rail_ms; })
                    << timing_fields("simulation_routing", segment.samples, [](const auto& sample) { return sample.simulation_diagnostics.routing_ms; })
                    << timing_fields("simulation_economy", segment.samples, [](const auto& sample) { return sample.simulation_diagnostics.economy_ms; })
                    << timing_fields("simulation_utility", segment.samples, [](const auto& sample) { return sample.simulation_diagnostics.utility_ms; })
                    << timing_fields("simulation_housing", segment.samples, [](const auto& sample) { return sample.simulation_diagnostics.housing_ms; })
                    << timing_fields("simulation_goods", segment.samples, [](const auto& sample) { return sample.simulation_diagnostics.goods_ms; })
                    << timing_fields("simulation_migration", segment.samples, [](const auto& sample) { return sample.simulation_diagnostics.migration_ms; })
                    << timing_fields("simulation_land_use", segment.samples, [](const auto& sample) { return sample.simulation_diagnostics.land_use_ms; })
                    << timing_fields("simulation_civic_development", segment.samples, [](const auto& sample) { return sample.simulation_diagnostics.civic_development_ms; })
                    << timing_fields("simulation_parcel_projection", segment.samples, [](const auto& sample) { return sample.simulation_diagnostics.parcel_projection_ms; })
                    << timing_fields("simulation_outcomes_finance", segment.samples, [](const auto& sample) { return sample.simulation_diagnostics.outcomes_finance_ms; })
                    << timing_fields("simulation_session", segment.samples, [](const auto& sample) { return sample.simulation_diagnostics.session_ms; })
                    << timing_fields("utility_full_solve", segment.samples, [](const auto& sample) { return sample.simulation_diagnostics.utility_full_solve_ms; })
                    << timing_fields("utility_demand_derivation", segment.samples, [](const auto& sample) { return sample.simulation_diagnostics.utility_demand_derivation_ms; })
                    << timing_fields("utility_water_solve", segment.samples, [](const auto& sample) { return sample.simulation_diagnostics.utility_water_solve_ms; })
                    << timing_fields("utility_sewage_generation", segment.samples, [](const auto& sample) { return sample.simulation_diagnostics.utility_sewage_generation_ms; })
                    << timing_fields("utility_sewage_solve", segment.samples, [](const auto& sample) { return sample.simulation_diagnostics.utility_sewage_solve_ms; })
                    << ",\"simulation_thread_cpu_samples_total\":" << simulation_counter_total([](const auto& value) { return value.thread_cpu_sampled ? 1U : 0U; })
                    << ",\"utility_update_calls_total\":" << simulation_counter_total([](const auto& value) { return value.utility_update_calls; })
                    << ",\"utility_solve_count_total\":" << simulation_counter_total([](const auto& value) { return value.utility_solve_count; })
                    << ",\"utility_reused_count_total\":" << simulation_counter_total([](const auto& value) { return value.utility_reused_count; })
                    << ",\"utility_initial_count_total\":" << simulation_counter_total([](const auto& value) { return value.utility_initial_count; })
                    << ",\"utility_demand_changed_count_total\":" << simulation_counter_total([](const auto& value) { return value.utility_demand_changed_count; })
                    << ",\"utility_network_changed_count_total\":" << simulation_counter_total([](const auto& value) { return value.utility_network_changed_count; })
                    << ",\"utility_cadence_count_total\":" << simulation_counter_total([](const auto& value) { return value.utility_cadence_count; })
                    << ",\"utility_forced_count_total\":" << simulation_counter_total([](const auto& value) { return value.utility_forced_count; })
                    << ",\"timing_inclusive\":\"frame\",\"timing_exclusive\":\"frame_minus_capture\""
                    << ",\"rail_train_active_frames\":" << rail_train_active_frames
                    << ",\"rail_slice_revision_max\":" << rail_slice_revision_max
                    << ",\"rail_static_slice_revision_max\":" << rail_static_slice_revision_max
                    << ",\"rail_train_visual_revision_max\":" << rail_train_visual_revision_max
                    << ",\"rail_mesh_rebuilds\":" << rail_mesh_rebuilds
                    << ",\"rail_mesh_rebuild_network_changed\":" << rail_mesh_rebuild_network_changed
                    << ",\"rail_mesh_rebuild_bounds_changed\":" << rail_mesh_rebuild_bounds_changed
                    << ",\"rail_mesh_rebuild_slice_revision_changed\":" << rail_mesh_rebuild_slice_revision_changed
                    << ",\"rail_mesh_vertices_max\":" << rail_mesh_vertices_max
                    << ",\"rail_mesh_indices_max\":" << rail_mesh_indices_max
                    << ",\"rail_mesh_upload_bytes_total\":" << rail_mesh_upload_bytes_total
                    << ",\"rail_static_rebuilds_during_motion\":" << rail_static_rebuilds_during_motion
                    << ",\"rail_upload_events\":" << rail_upload_events
                    << ",\"rail_static_upload_events_during_motion\":" << rail_static_upload_events_during_motion
                    << ",\"rail_upload_revision_max\":" << rail_upload_revision_max
                    << ",\"rail_upload_vertices_max\":" << rail_upload_vertices_max
                    << ",\"rail_upload_indices_max\":" << rail_upload_indices_max
                    << ",\"rail_upload_bytes_total\":" << rail_upload_bytes_total
                    << ",\"rail_train_mesh_rebuilds\":" << rail_train_mesh_rebuilds
                    << ",\"rail_train_mesh_vertices_max\":" << rail_train_mesh_vertices_max
                    << ",\"rail_train_mesh_indices_max\":" << rail_train_mesh_indices_max
                    << ",\"rail_train_mesh_upload_bytes_total\":" << rail_train_mesh_upload_bytes_total
                    << ",\"rail_train_upload_events\":" << rail_train_upload_events
                    << ",\"rail_train_upload_revision_max\":" << rail_train_upload_revision_max
                    << ",\"rail_train_upload_vertices_max\":" << rail_train_upload_vertices_max
                    << ",\"rail_train_upload_indices_max\":" << rail_train_upload_indices_max
                    << ",\"rail_train_upload_bytes_total\":" << rail_train_upload_bytes_total
                    << ",\"rail_train_upload_capacity_bytes_max\":" << rail_train_upload_capacity_bytes_max
                    << ",\"rail_train_upload_resource_creations\":" << rail_train_upload_resource_creations
                    << ",\"visible_terrain_pages\":" << avg(visible) << ",\"resident_terrain_pages\":" << avg(resident) << ",\"pending_terrain_pages\":" << avg(pending) << ",\"terrain_pages_generated\":" << generated << ",\"terrain_pages_rebuilt\":" << rebuilt << ",\"terrain_pages_uploaded\":" << uploaded << ",\"terrain_upload_bytes\":" << bytes << ",\"visible_water_pages\":" << avg(water) << ",\"resource_creations\":" << resources << ",\"lod_switches\":" << lod << ",\"resource_creations_terrain\":" << resource_terrain << ",\"resource_creations_water\":" << resource_water << ",\"resource_creations_staging\":" << resource_staging << ",\"resource_creations_ui\":" << resource_ui << ",\"resource_creations_screenshot\":" << resource_screenshot << ",\"resource_creations_other\":" << resource_other << ",\"fallbacks\":" << fallbacks << ",\"terrain_holes\":" << terrain_holes << ",\"invalid_pages\":" << invalid_pages << ",\"nan_detections\":" << nan_detections << ",\"live_default_resources\":" << avg(live_default) << ",\"retired_default_resources\":" << avg(retired_default) << ",\"pooled_default_resources\":" << avg(pooled_default) << ",\"pooled_upload_resources\":" << avg(pooled_upload) << ",\"pending_upload_resources\":" << avg(pending_upload) << ",\"in_flight_upload_resources\":" << avg(in_flight_upload) << ",\"live_default_bytes\":" << avg(live_default_bytes) << ",\"retired_default_bytes\":" << avg(retired_default_bytes) << ",\"pooled_default_bytes\":" << avg(pooled_default_bytes) << ",\"pooled_upload_bytes\":" << avg(pooled_upload_bytes) << ",\"pending_upload_bytes\":" << avg(pending_upload_bytes) << ",\"in_flight_upload_bytes\":" << avg(in_flight_upload_bytes)
                    << ",\"maximum_total_buffer_resources\":" << maximum_total_buffer_resources
                    << ",\"maximum_total_buffer_bytes\":" << maximum_total_buffer_bytes
                    << ",\"plateau_samples_checked\":" << plateau_samples_checked
                    << ",\"plateau_creation_frames\":" << plateau_creation_frames
                    << ",\"plateau_non_ui_creations\":" << plateau_non_ui_creations << "}"
                    << (index + 1U == render_benchmark_segments.size() ? "\n" : ",\n");
                csv << "fixed_renderer," << segment.band << ',' << segment.phase << ',' << segment.start << ',' << segment.end << ',' << fps << ',' << p50 << ',' << p95 << ',' << p99 << ',' << (frame_times.empty() ? 0.0 : *std::max_element(frame_times.begin(), frame_times.end())
                    ) << ',' << avg_double(cpu) << ',' << avg_double(gpu) << ',' << avg_double(simulation) << ',' << avg(draws) << ',' << avg(triangles) << ',' << avg(visible) << ',' << avg(resident) << ',' << avg(pending) << ',' << generated << ',' << rebuilt << ',' << uploaded << ',' << bytes << ',' << avg(water) << ',' << resources << ',' << lod << ',' << fallbacks << ',' << terrain_holes << ',' << invalid_pages << ',' << nan_detections << ',' << avg(live_default) << ',' << avg(retired_default) << ',' << avg(pooled_default) << ',' << avg(pooled_upload) << ',' << avg(pending_upload) << ',' << avg(in_flight_upload) << ',' << avg(live_default_bytes) << ',' << avg(retired_default_bytes) << ',' << avg(pooled_default_bytes) << ',' << avg(pooled_upload_bytes) << ',' << avg(pending_upload_bytes) << ',' << avg(in_flight_upload_bytes) << "\n";
            }
            json << "  ],\n  \"captures\": [\n";
            for (std::size_t index = 0U; index < render_benchmark_captures.size(); ++index) {
                const auto& capture = render_benchmark_captures[index];
                json << "    {\"elapsed_seconds\":" << capture.elapsed_seconds
                    << ",\"zoom_band\":\"" << capture.band << "\",\"phase\":\"" << capture.phase
                    << "\",\"frame_time_ms\":" << capture.frame_ms
                    << ",\"requested\":" << (capture.requested ? "true" : "false")
                    << ",\"completed\":" << (capture.completed ? "true" : "false")
                    << ",\"succeeded\":" << (capture.succeeded ? "true" : "false")
                    << ",\"readback_resources\":" << capture.readback_resources
                    << ",\"readback_bytes\":" << capture.readback_bytes
                    << ",\"readback_creation_ms\":" << capture.readback_creation_ms
                    << ",\"fence_wait_ms\":" << capture.fence_wait_ms
                    << ",\"cpu_readback_ms\":" << capture.cpu_readback_ms
                    << ",\"bmp_write_ms\":" << capture.bmp_write_ms
                    << ",\"total_ms\":" << capture.total_ms
                    << ",\"excluded_from_normal_frame_statistics\":true}"
                    << (index + 1U == render_benchmark_captures.size() ? "\n" : ",\n");
            }
            json << "  ],\n  \"screenshots\": [\n";
            for (std::size_t index = 0U; index < render_benchmark_screenshots.size(); ++index) {
                json << "    " << render_benchmark_screenshots[index].metadata
                    << (index + 1U == render_benchmark_screenshots.size() ? "\n" : ",\n");
            }
            json << "  ]\n}\n";
            core::log_format(core::LogLevel::Info, "Render benchmark wrote {} and {} (New Game {:.3f}s, world ready {:.3f}s, first ground {:.3f}s, steady {:.3f}s)",
                json_path.string(), csv_path.string(), benchmark_game_start_seconds, benchmark_world_authority_ready,
                benchmark_first_valid_ground_frame, benchmark_steady_ready);
        };
        if (render_benchmark) {
            std::error_code trace_error;
            std::filesystem::create_directories(benchmark_output_dir, trace_error);
            if (trace_error) {
                correctness_failed = true;
                core::log_format(core::LogLevel::Error,
                    "Render benchmark could not create output directory {}: {}",
                    benchmark_output_dir.string(), trace_error.message());
            }
        }
        bool benchmark_game_started = false;
        bool benchmark_finished = false;
        std::size_t benchmark_last_lod_switches = 0U;
        bool benchmark_overview_updated = false;
        std::unordered_set<std::string> benchmark_screenshots;
        double benchmark_frame_scenario_time = -1.0;
        double benchmark_camera_start_seconds = -1.0;
        double benchmark_scenario_pause_seconds = 0.0;
        double benchmark_overview_ms = 0.0;
        double benchmark_ui_build_ms = 0.0;
        std::optional<std::filesystem::path> benchmark_capture_path;
        std::string benchmark_capture_band;
        std::size_t benchmark_capture_hud_draw_calls = 0U;
        std::size_t benchmark_capture_hud_triangles = 0U;
        struct BenchmarkTraceHistoryEntry {
            std::uint64_t sequence = 0U;
            std::string line;
        };
        std::deque<BenchmarkTraceHistoryEntry> benchmark_trace_history;
        std::uint64_t benchmark_trace_sequence = 0U;
        std::uint64_t benchmark_trace_last_emitted = 0U;
        std::size_t benchmark_trace_after_long = 0U;
        bool ui_icon_capture_requested = false;
        bool playable_city_capture_requested = false;
        std::uint32_t city_capture_terrain_ready_frames = 0U;
        struct BuildingVisualCaptureJob {
            std::string_view name;
            float hour = 0.0F;
            std::size_t first_asset = 0U;
            std::size_t building_count = 0U;
            bool detail_page = false;
            bool rear_view = false;
        };
        constexpr std::size_t building_capture_detail_page_count = 86U;
        constexpr std::array<BuildingVisualCaptureJob,
            2U + building_capture_detail_page_count * 2U> building_capture_jobs{{
            {"buildings_0000.bmp", 0.0F, 0U, 44U, false},
            {"buildings_1200.bmp", 12.0F, 0U, 44U, false},
            {"buildings_page_01_0000.bmp", 0.0F, 0U, 6U, true},
            {"buildings_page_01_1200.bmp", 12.0F, 0U, 6U, true},
            {"buildings_page_02_0000.bmp", 0.0F, 6U, 6U, true},
            {"buildings_page_02_1200.bmp", 12.0F, 6U, 6U, true},
            {"buildings_page_03_0000.bmp", 0.0F, 12U, 6U, true},
            {"buildings_page_03_1200.bmp", 12.0F, 12U, 6U, true},
            {"buildings_page_04_0000.bmp", 0.0F, 18U, 6U, true},
            {"buildings_page_04_1200.bmp", 12.0F, 18U, 6U, true},
            {"buildings_page_05_0000.bmp", 0.0F, 24U, 6U, true},
            {"buildings_page_05_1200.bmp", 12.0F, 24U, 6U, true},
            {"buildings_page_06_0000.bmp", 0.0F, 30U, 6U, true},
            {"buildings_page_06_1200.bmp", 12.0F, 30U, 6U, true},
            {"buildings_page_07_0000.bmp", 0.0F, 36U, 6U, true},
            {"buildings_page_07_1200.bmp", 12.0F, 36U, 6U, true},
            {"buildings_page_08_0000.bmp", 0.0F, 42U, 2U, true},
            {"buildings_page_08_1200.bmp", 12.0F, 42U, 2U, true},
            {"buildings_page_09_0000.bmp", 0.0F, 43U, 1U, true},
            {"buildings_page_09_1200.bmp", 12.0F, 43U, 1U, true},
            {"buildings_page_10_0000.bmp", 0.0F, 0U, 1U, true},
            {"buildings_page_10_1200.bmp", 12.0F, 0U, 1U, true},
            {"buildings_page_11_0000.bmp", 0.0F, 1U, 1U, true},
            {"buildings_page_11_1200.bmp", 12.0F, 1U, 1U, true},
            {"buildings_page_12_0000.bmp", 0.0F, 2U, 1U, true},
            {"buildings_page_12_1200.bmp", 12.0F, 2U, 1U, true},
            {"buildings_page_13_0000.bmp", 0.0F, 36U, 1U, true},
            {"buildings_page_13_1200.bmp", 12.0F, 36U, 1U, true},
            {"buildings_page_14_0000.bmp", 0.0F, 37U, 1U, true},
            {"buildings_page_14_1200.bmp", 12.0F, 37U, 1U, true},
            {"buildings_page_15_0000.bmp", 0.0F, 38U, 1U, true},
            {"buildings_page_15_1200.bmp", 12.0F, 38U, 1U, true},
            {"buildings_page_16_0000.bmp", 0.0F, 0U, 1U, true, true},
            {"buildings_page_16_1200.bmp", 12.0F, 0U, 1U, true, true},
            {"buildings_page_17_0000.bmp", 0.0F, 1U, 1U, true, true},
            {"buildings_page_17_1200.bmp", 12.0F, 1U, 1U, true, true},
            {"buildings_page_18_0000.bmp", 0.0F, 2U, 1U, true, true},
            {"buildings_page_18_1200.bmp", 12.0F, 2U, 1U, true, true},
            {"buildings_page_19_0000.bmp", 0.0F, 36U, 1U, true, true},
            {"buildings_page_19_1200.bmp", 12.0F, 36U, 1U, true, true},
            {"buildings_page_20_0000.bmp", 0.0F, 37U, 1U, true, true},
            {"buildings_page_20_1200.bmp", 12.0F, 37U, 1U, true, true},
            {"buildings_page_21_0000.bmp", 0.0F, 38U, 1U, true, true},
            {"buildings_page_21_1200.bmp", 12.0F, 38U, 1U, true, true},
            {"buildings_page_22_0000.bmp", 0.0F, 21U, 1U, true},
            {"buildings_page_22_1200.bmp", 12.0F, 21U, 1U, true},
            {"buildings_page_23_0000.bmp", 0.0F, 8U, 1U, true},
            {"buildings_page_23_1200.bmp", 12.0F, 8U, 1U, true},
            {"buildings_page_24_0000.bmp", 0.0F, 9U, 1U, true},
            {"buildings_page_24_1200.bmp", 12.0F, 9U, 1U, true},
            {"buildings_page_25_0000.bmp", 0.0F, 10U, 1U, true},
            {"buildings_page_25_1200.bmp", 12.0F, 10U, 1U, true},
            {"buildings_page_26_0000.bmp", 0.0F, 22U, 1U, true},
            {"buildings_page_26_1200.bmp", 12.0F, 22U, 1U, true},
            {"buildings_page_27_0000.bmp", 0.0F, 23U, 1U, true},
            {"buildings_page_27_1200.bmp", 12.0F, 23U, 1U, true},
            {"buildings_page_28_0000.bmp", 0.0F, 24U, 1U, true},
            {"buildings_page_28_1200.bmp", 12.0F, 24U, 1U, true},
            {"buildings_page_29_0000.bmp", 0.0F, 3U, 1U, true},
            {"buildings_page_29_1200.bmp", 12.0F, 3U, 1U, true},
            {"buildings_page_30_0000.bmp", 0.0F, 4U, 1U, true},
            {"buildings_page_30_1200.bmp", 12.0F, 4U, 1U, true},
            {"buildings_page_31_0000.bmp", 0.0F, 5U, 1U, true},
            {"buildings_page_31_1200.bmp", 12.0F, 5U, 1U, true},
            {"buildings_page_32_0000.bmp", 0.0F, 6U, 1U, true},
            {"buildings_page_32_1200.bmp", 12.0F, 6U, 1U, true},
            {"buildings_page_33_0000.bmp", 0.0F, 7U, 1U, true},
            {"buildings_page_33_1200.bmp", 12.0F, 7U, 1U, true},
            {"buildings_page_34_0000.bmp", 0.0F, 11U, 1U, true},
            {"buildings_page_34_1200.bmp", 12.0F, 11U, 1U, true},
            {"buildings_page_35_0000.bmp", 0.0F, 12U, 1U, true},
            {"buildings_page_35_1200.bmp", 12.0F, 12U, 1U, true},
            {"buildings_page_36_0000.bmp", 0.0F, 13U, 1U, true},
            {"buildings_page_36_1200.bmp", 12.0F, 13U, 1U, true},
            {"buildings_page_37_0000.bmp", 0.0F, 14U, 1U, true},
            {"buildings_page_37_1200.bmp", 12.0F, 14U, 1U, true},
            {"buildings_page_38_0000.bmp", 0.0F, 25U, 1U, true},
            {"buildings_page_38_1200.bmp", 12.0F, 25U, 1U, true},
            {"buildings_page_39_0000.bmp", 0.0F, 26U, 1U, true},
            {"buildings_page_39_1200.bmp", 12.0F, 26U, 1U, true},
            {"buildings_page_40_0000.bmp", 0.0F, 27U, 1U, true},
            {"buildings_page_40_1200.bmp", 12.0F, 27U, 1U, true},
            {"buildings_page_41_0000.bmp", 0.0F, 28U, 1U, true},
            {"buildings_page_41_1200.bmp", 12.0F, 28U, 1U, true},
            {"buildings_page_42_0000.bmp", 0.0F, 29U, 1U, true},
            {"buildings_page_42_1200.bmp", 12.0F, 29U, 1U, true},
            {"buildings_page_43_0000.bmp", 0.0F, 30U, 1U, true},
            {"buildings_page_43_1200.bmp", 12.0F, 30U, 1U, true},
            {"buildings_page_44_0000.bmp", 0.0F, 31U, 1U, true},
            {"buildings_page_44_1200.bmp", 12.0F, 31U, 1U, true},
            {"buildings_page_45_0000.bmp", 0.0F, 32U, 1U, true},
            {"buildings_page_45_1200.bmp", 12.0F, 32U, 1U, true},
            {"buildings_page_46_0000.bmp", 0.0F, 33U, 1U, true},
            {"buildings_page_46_1200.bmp", 12.0F, 33U, 1U, true},
            {"buildings_page_47_0000.bmp", 0.0F, 34U, 1U, true},
            {"buildings_page_47_1200.bmp", 12.0F, 34U, 1U, true},
            {"buildings_page_48_0000.bmp", 0.0F, 35U, 1U, true},
            {"buildings_page_48_1200.bmp", 12.0F, 35U, 1U, true},
            {"buildings_page_49_0000.bmp", 0.0F, 39U, 1U, true},
            {"buildings_page_49_1200.bmp", 12.0F, 39U, 1U, true},
            {"buildings_page_50_0000.bmp", 0.0F, 40U, 1U, true},
            {"buildings_page_50_1200.bmp", 12.0F, 40U, 1U, true},
            {"buildings_page_51_0000.bmp", 0.0F, 41U, 1U, true},
            {"buildings_page_51_1200.bmp", 12.0F, 41U, 1U, true},
            {"buildings_page_52_0000.bmp", 0.0F, 42U, 1U, true},
            {"buildings_page_52_1200.bmp", 12.0F, 42U, 1U, true},
            {"buildings_page_53_0000.bmp", 0.0F, 21U, 1U, true, true},
            {"buildings_page_53_1200.bmp", 12.0F, 21U, 1U, true, true},
            {"buildings_page_54_0000.bmp", 0.0F, 8U, 1U, true, true},
            {"buildings_page_54_1200.bmp", 12.0F, 8U, 1U, true, true},
            {"buildings_page_55_0000.bmp", 0.0F, 9U, 1U, true, true},
            {"buildings_page_55_1200.bmp", 12.0F, 9U, 1U, true, true},
            {"buildings_page_56_0000.bmp", 0.0F, 10U, 1U, true, true},
            {"buildings_page_56_1200.bmp", 12.0F, 10U, 1U, true, true},
            {"buildings_page_57_0000.bmp", 0.0F, 22U, 1U, true, true},
            {"buildings_page_57_1200.bmp", 12.0F, 22U, 1U, true, true},
            {"buildings_page_58_0000.bmp", 0.0F, 23U, 1U, true, true},
            {"buildings_page_58_1200.bmp", 12.0F, 23U, 1U, true, true},
            {"buildings_page_59_0000.bmp", 0.0F, 24U, 1U, true, true},
            {"buildings_page_59_1200.bmp", 12.0F, 24U, 1U, true, true},
            {"buildings_page_60_0000.bmp", 0.0F, 3U, 1U, true, true},
            {"buildings_page_60_1200.bmp", 12.0F, 3U, 1U, true, true},
            {"buildings_page_61_0000.bmp", 0.0F, 4U, 1U, true, true},
            {"buildings_page_61_1200.bmp", 12.0F, 4U, 1U, true, true},
            {"buildings_page_62_0000.bmp", 0.0F, 5U, 1U, true, true},
            {"buildings_page_62_1200.bmp", 12.0F, 5U, 1U, true, true},
            {"buildings_page_63_0000.bmp", 0.0F, 6U, 1U, true, true},
            {"buildings_page_63_1200.bmp", 12.0F, 6U, 1U, true, true},
            {"buildings_page_64_0000.bmp", 0.0F, 7U, 1U, true, true},
            {"buildings_page_64_1200.bmp", 12.0F, 7U, 1U, true, true},
            {"buildings_page_65_0000.bmp", 0.0F, 11U, 1U, true, true},
            {"buildings_page_65_1200.bmp", 12.0F, 11U, 1U, true, true},
            {"buildings_page_66_0000.bmp", 0.0F, 12U, 1U, true, true},
            {"buildings_page_66_1200.bmp", 12.0F, 12U, 1U, true, true},
            {"buildings_page_67_0000.bmp", 0.0F, 13U, 1U, true, true},
            {"buildings_page_67_1200.bmp", 12.0F, 13U, 1U, true, true},
            {"buildings_page_68_0000.bmp", 0.0F, 14U, 1U, true, true},
            {"buildings_page_68_1200.bmp", 12.0F, 14U, 1U, true, true},
            {"buildings_page_69_0000.bmp", 0.0F, 25U, 1U, true, true},
            {"buildings_page_69_1200.bmp", 12.0F, 25U, 1U, true, true},
            {"buildings_page_70_0000.bmp", 0.0F, 26U, 1U, true, true},
            {"buildings_page_70_1200.bmp", 12.0F, 26U, 1U, true, true},
            {"buildings_page_71_0000.bmp", 0.0F, 27U, 1U, true, true},
            {"buildings_page_71_1200.bmp", 12.0F, 27U, 1U, true, true},
            {"buildings_page_72_0000.bmp", 0.0F, 28U, 1U, true, true},
            {"buildings_page_72_1200.bmp", 12.0F, 28U, 1U, true, true},
            {"buildings_page_73_0000.bmp", 0.0F, 29U, 1U, true, true},
            {"buildings_page_73_1200.bmp", 12.0F, 29U, 1U, true, true},
            {"buildings_page_74_0000.bmp", 0.0F, 30U, 1U, true, true},
            {"buildings_page_74_1200.bmp", 12.0F, 30U, 1U, true, true},
            {"buildings_page_75_0000.bmp", 0.0F, 31U, 1U, true, true},
            {"buildings_page_75_1200.bmp", 12.0F, 31U, 1U, true, true},
            {"buildings_page_76_0000.bmp", 0.0F, 32U, 1U, true, true},
            {"buildings_page_76_1200.bmp", 12.0F, 32U, 1U, true, true},
            {"buildings_page_77_0000.bmp", 0.0F, 33U, 1U, true, true},
            {"buildings_page_77_1200.bmp", 12.0F, 33U, 1U, true, true},
            {"buildings_page_78_0000.bmp", 0.0F, 34U, 1U, true, true},
            {"buildings_page_78_1200.bmp", 12.0F, 34U, 1U, true, true},
            {"buildings_page_79_0000.bmp", 0.0F, 35U, 1U, true, true},
            {"buildings_page_79_1200.bmp", 12.0F, 35U, 1U, true, true},
            {"buildings_page_80_0000.bmp", 0.0F, 39U, 1U, true, true},
            {"buildings_page_80_1200.bmp", 12.0F, 39U, 1U, true, true},
            {"buildings_page_81_0000.bmp", 0.0F, 40U, 1U, true, true},
            {"buildings_page_81_1200.bmp", 12.0F, 40U, 1U, true, true},
            {"buildings_page_82_0000.bmp", 0.0F, 41U, 1U, true, true},
            {"buildings_page_82_1200.bmp", 12.0F, 41U, 1U, true, true},
            {"buildings_page_83_0000.bmp", 0.0F, 42U, 1U, true, true},
            {"buildings_page_83_1200.bmp", 12.0F, 42U, 1U, true, true},
            {"buildings_page_84_0000.bmp", 0.0F, 15U, 1U, true},
            {"buildings_page_84_1200.bmp", 12.0F, 15U, 1U, true},
            {"buildings_page_85_0000.bmp", 0.0F, 43U, 1U, true, true},
            {"buildings_page_85_1200.bmp", 12.0F, 43U, 1U, true, true},
            {"buildings_page_86_0000.bmp", 0.0F, 15U, 1U, true, true},
            {"buildings_page_86_1200.bmp", 12.0F, 15U, 1U, true, true},
        }};
        std::array<graphics::dx12::Dx12Renderer::FrameCaptureResult,
            building_capture_jobs.size()>
            building_capture_results{};
        std::size_t building_capture_index = 0U;
        std::size_t active_building_capture_page = std::numeric_limits<std::size_t>::max();
        bool building_capture_requested = false;
        std::uint32_t building_capture_next_frame = 8U;
        bool fallback_building_capture_requested = false;
        const auto fallback_building_capture_path = fallback_building_capture_dir /
            "fallback_buildings_23_noon.bmp";
        bool asset_utility_capture_requested = false;
        auto asset_utility_capture_path = asset_utility_capture_dir /
            (cities2_comparison_requested ? "cities2_station.png" : quality_kind==L"vehicle-style" ? "vehicle_style.png" :
             quality_kind==L"civic" ? "civic_facility.png" : "asset_utilities_6_noon.png");
        const auto exact_flat_terrain_scene = [&] {
            const auto& config=terrain_heightfield.config();
            // These generators take precedence over fixture in procedural_height.
            if (config.fixture!=terrain::TerrainFixture::Flat ||
                config.generator_version==terrain::terrain_generator_new200k_version ||
                terrain::terrain_generator_is_hachiyo(config.generator_version) ||
                terrain::terrain_generator_is_blueprint(config.generator_version)) return false;
            return terrain_heightfield.stored_edited_pages()==0U &&
                std::none_of(terrain_heightfield.resident_pages().begin(),
                    terrain_heightfield.resident_pages().end(),
                    [](const terrain::TerrainPage* page) { return page->edited; });
        };
        struct SpecShotJob { std::size_t asset; std::string id, view, appearance; };
        std::vector<SpecShotJob> spec_shot_jobs;
        std::size_t spec_shot_index = 0U;
        std::uint64_t spec_shot_next_frame = 10U;
        if (spec_shot) {
            std::string ids;
            for (const auto c : spec_shot_ids) {
                if (c > 127) throw std::runtime_error("spec shot IDs must be ASCII");
                ids.push_back(static_cast<char>(c));
            }
            std::string requested_view;
            for (const auto c : spec_shot_view) requested_view.push_back(static_cast<char>(c));
            std::vector<std::string> requested_views;
            if (requested_view.empty()) requested_views = {"front", "rear", "top", "street"};
            else {
                std::size_t start = 0;
                while (start <= requested_view.size()) {
                    const auto end = requested_view.find(',', start);
                    const auto view = requested_view.substr(start, end == std::string::npos ? end : end - start);
                    if (view != "front" && view != "rear" && view != "top" && view != "street" &&
                        view != "fence" && view != "entrance" && view != "lowangle" && view != "lowangle2" &&
                        view != "facade" && view != "podium" && view != "crown" &&
                        view != "aerial" && view != "eye" && view != "corner" &&
                        view != "game40-front" && view != "game40-corner" &&
                        view != "game40hi-front" && view != "game40hi-corner" &&
                        view != "game80-front" && view != "game80-corner" &&
                        view != "game40n-front" && view != "game40n-corner") throw std::runtime_error("invalid spec shot view");
                    if (std::find(requested_views.begin(), requested_views.end(), view) != requested_views.end())
                        throw std::runtime_error("duplicate spec shot view");
                    requested_views.push_back(view);
                    if (end == std::string::npos) break;
                    start = end + 1U;
                }
            }
            const auto catalog = growable_building_catalog.assets();
            std::size_t start = 0;
            while (start < ids.size()) {
                const auto end = ids.find(',', start);
                const auto id = ids.substr(start, end == std::string::npos ? end : end - start);
                auto found = catalog.end();
                int shape = 0;
                for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                    if (it->document.provenance.starts_with("Metroplex procedural building: ") &&
                        app::keyart::spec_id(it->document) == id && shape++ == spec_shot_shape) { found = it; break; }
                }
                if (found == catalog.end()) throw std::runtime_error("unknown spec shot ID or shape: " + id);
                const auto index = static_cast<std::size_t>(found - catalog.begin());
                std::vector<std::string> appearances{std::string{}};
                if (spec_shot_variants) for (const auto& appearance : found->document.appearances)
                    appearances.push_back(appearance.id);
                for (const auto& appearance : appearances)
                    for (const auto& view : requested_views)
                        spec_shot_jobs.push_back({index, id, view, appearance});
                if (end == std::string::npos) break;
                start = end + 1U;
            }
            if (spec_shot_jobs.empty()) throw std::runtime_error("no spec shot jobs");
        }
        const auto spec_shot_base_hour = forced_time_of_day;
        std::size_t spec_shot_cached_asset = std::numeric_limits<std::size_t>::max();
        std::string spec_shot_cached_appearance;
        std::array<double, 3> lo{}, hi{};
        const auto prepare_spec_shot = [&](const SpecShotJob& job) {
            forced_time_of_day = job.view.starts_with("game40n-") ?
                std::optional<float>{17.5F} : spec_shot_base_hour;
            if (job.asset != spec_shot_cached_asset || job.appearance != spec_shot_cached_appearance) {
                graphics::GrowableBuildingGalleryLayout layout{};
                std::string error;
                if (!graphics::build_growable_building_gallery_page_mesh(growable_building_catalog,
                    runtime_paths.asset_root, job.asset, 1U, authored_building_mesh, &layout, &error,
                    false, job.appearance)) throw std::runtime_error("spec shot: " + error);
                authored_building_metrics = {};
                authored_building_metrics.authored_buildings = 1U;
                authored_building_upload_required = true;
                // The gallery rotates each single specimen by pi: the authored +Z
                // frontage therefore faces world -Z. Measure the building itself,
                // not the lot dressing or the gallery's conservative lot bounds.
                graphics::RoadRenderMesh body;
                graphics::AssetPreviewLimits limits;
                limits.condition_band = spec_shot_band;
                const auto& document = growable_building_catalog.assets()[job.asset].document;
                if (!graphics::build_asset_preview_mesh(runtime_paths.asset_root, document, body, &error, limits) ||
                    body.vertices.empty()) throw std::runtime_error("spec shot bounds: " + error);
                lo = {1e30, 1e30, 1e30};
                hi = {-1e30, -1e30, -1e30};
                for (const auto& vertex : body.vertices) {
                    const std::array<double, 3> point{-vertex.position[0], vertex.position[1], -vertex.position[2]};
                    for (std::size_t axis = 0; axis < 3U; ++axis) {
                        lo[axis] = std::min(lo[axis], point[axis]);
                        hi[axis] = std::max(hi[axis], point[axis]);
                    }
                }
                spec_shot_cached_asset = job.asset;
                spec_shot_cached_appearance = job.appearance;
            }
            const auto& document = growable_building_catalog.assets()[job.asset].document;
            const double aspect = window.height() == 0U ? 16.0 / 9.0 :
                static_cast<double>(window.width()) / static_cast<double>(window.height());
            camera.center_x = (lo[0] + hi[0]) * .5;
            camera.center_y = (lo[2] + hi[2]) * .5;
            camera.target_height = (lo[1] + hi[1]) * .5;
            camera.yaw = std::numbers::pi * .25;
            camera.pitch = std::numbers::pi * .25;
            camera.allow_horizon = false;
            camera.allow_capture_upward_pitch = false;
            camera.projection = graphics::CameraProjection::Orthographic;
            if (job.view == "rear") camera.yaw += std::numbers::pi;
            if (job.view == "top") camera.pitch = 0.0;
            if (job.view.starts_with("game40-") || job.view.starts_with("game40hi-") ||
                job.view.starts_with("game80-") || job.view.starts_with("game40n-")) {
                // The normal camera currently clamps pitch to 58.4 degrees from vertical;
                // opt in only for capture so the requested 20-degree depression survives.
                camera.allow_horizon = true;
                camera.projection = graphics::CameraProjection::Perspective;
                camera.vertical_fov = graphics::road_camera_default_vertical_fov;
                camera.world_height = job.view.starts_with("game80-") ? 80.0 : 40.0;
                camera.distance = camera.world_height / (2.0 * std::tan(camera.vertical_fov * .5));
                camera.yaw = job.view.ends_with("-corner") ? std::numbers::pi * .25 : 0.0;
                const double depression = job.view.starts_with("game40hi-") ||
                    job.view.starts_with("game80-") ? 35.0 : 20.0;
                camera.pitch = (90.0 - depression) * std::numbers::pi / 180.0;
                camera.target_height = lo[1] + (hi[1] - lo[1]) / 3.0;
            } else if (job.view == "fence" || job.view == "entrance") {
                // Site objects are authored in local coordinates; the gallery turns them by pi.
                const double front = document.growable.footprint_depth * .5;
                const assets::AssetObject* fence = nullptr;
                const assets::AssetObject* gate = nullptr;
                const assets::AssetObject* door = nullptr;
                for (const auto& object : document.objects) {
                    const auto& name = object.name;
                    const bool panel = name.find("site block wall") != std::string::npos ||
                        name.find("aluminium slat panel") != std::string::npos ||
                        name.find("welded mesh panel") != std::string::npos ||
                        name.find("site hedge") != std::string::npos;
                    if (panel && std::abs(object.position[2] - front) < .5 &&
                        (!fence || object.dimensions[0] > fence->dimensions[0])) fence = &object;
                    if (name.find("gate pillar") != std::string::npos) gate = &object;
                    if (!door && name.find("entrance door") != std::string::npos) door = &object;
                }
                camera.allow_horizon = true;
                camera.projection = graphics::CameraProjection::Perspective;
                if (job.view == "fence") {
                    camera.center_x = fence ? -fence->position[0] : 0.0;
                    camera.center_y = fence ? -fence->position[2] : -front;
                    camera.target_height = fence ? std::clamp(static_cast<double>(fence->position[1]), .85, 1.1) : .85;
                    camera.yaw = 35.0 * std::numbers::pi / 180.0;
                    camera.pitch = 82.0 * std::numbers::pi / 180.0;
                    camera.distance = (1.6 - camera.target_height) / std::cos(camera.pitch);
                    // A narrow lens keeps a roughly 1 m fence legible at eye height.
                    camera.vertical_fov = 30.0 * std::numbers::pi / 180.0;
                } else {
                    camera.center_x = gate && door ? -(gate->position[0] + door->position[0]) * .5 :
                        gate ? -gate->position[0] : door ? -door->position[0] : 0.0;
                    camera.center_y = gate && door ? -(gate->position[2] + door->position[2]) * .5 : -front;
                    camera.target_height = 1.2;
                    camera.yaw = 15.0 * std::numbers::pi / 180.0;
                    camera.pitch = 82.0 * std::numbers::pi / 180.0;
                    camera.distance = std::max(2.0, static_cast<double>(document.growable.footprint_width) * .5);
                    camera.vertical_fov = 50.0 * std::numbers::pi / 180.0;
                }
                camera.world_height = 2.0 * camera.distance * std::tan(camera.vertical_fov * .5);
            } else if (job.view == "aerial") {
                camera.allow_horizon = true;
                camera.projection = graphics::CameraProjection::Perspective;
                camera.pitch = 55.0 * std::numbers::pi / 180.0;
                camera.vertical_fov = 50.0 * std::numbers::pi / 180.0;
                // Eye altitude 300 m, 35 degrees below the horizon.
                camera.distance = (300.0 - camera.target_height) / std::cos(camera.pitch);
                camera.world_height = 2.0 * camera.distance * std::tan(camera.vertical_fov * .5);
            } else if (job.view == "lowangle" || job.view == "lowangle2" || job.view == "facade" ||
                       job.view == "podium" || job.view == "crown" || job.view == "eye" || job.view == "corner") {
                camera.allow_horizon = true;
                camera.allow_capture_upward_pitch = true;
                camera.projection = graphics::CameraProjection::Perspective;
                camera.yaw = job.view == "corner" ? std::numbers::pi * .25 : 0.0;
                const double elevation = job.view == "lowangle" ? 50.0 : job.view == "lowangle2" ? 35.0 :
                    job.view == "facade" ? 20.0 : job.view == "podium" ? 10.0 : job.view == "corner" ? 35.0 : 0.0;
                camera.pitch = (90.0 + elevation) * std::numbers::pi / 180.0;
                // Preserve the existing eye/corner lens; tower detail views use 75 degrees horizontally.
                const double horizontal_fov = (job.view == "eye" || job.view == "corner" ? 90.0 : 75.0) * std::numbers::pi / 180.0;
                camera.vertical_fov = 2.0 * std::atan(std::tan(horizontal_fov * .5) / aspect);
                const double half_depth = (hi[2] - lo[2]) * .5;
                const double half_width = (hi[0] - lo[0]) * .5;
                const double radius = job.view == "corner" ? (half_depth + half_width) / std::sqrt(2.0) : half_depth;
                const double setback = job.view == "lowangle" ? 50.0 : job.view == "lowangle2" ? 70.0 :
                    job.view == "facade" ? 25.0 : job.view == "podium" ? 14.0 : job.view == "crown" ? 40.0 : 30.0;
                const double horizontal = radius + setback;
                camera.distance = horizontal / std::sin(camera.pitch);
                const double eye_height = job.view == "crown" ? hi[1] : 1.6;
                camera.target_height = eye_height - camera.distance * std::cos(camera.pitch);
                camera.world_height = 2.0 * camera.distance * std::tan(camera.vertical_fov * .5);
            } else if (job.view == "street") {
                // Level sightline from 1.6 m: an upward orbit is not supported
                // by RoadCamera, so move back until the roof fits at 80 deg.
                camera.allow_horizon = true;
                camera.projection = graphics::CameraProjection::Perspective;
                camera.yaw = 0.0;
                camera.pitch = std::numbers::pi * .5;
                // A level eye-height camera always spends the lower half on
                // ground; a narrower lens keeps the facade large enough to judge.
                camera.vertical_fov = 50.0 * std::numbers::pi / 180.0;
                camera.target_height = 1.6;
                const double tangent = std::tan(camera.vertical_fov * .5);
                const double near_depth = camera.center_y - lo[2];
                const double half_width = (hi[0] - lo[0]) * .5;
                const double vertical_extent = std::max(std::abs(hi[1] - 1.6), std::abs(lo[1] - 1.6));
                const double distance = std::max({near_depth + vertical_extent / (tangent * .72),
                    near_depth + half_width / (tangent * aspect * .72),
                    camera.center_y + static_cast<double>(document.growable.footprint_depth) * .5 + 3.0,
                    4.0});
                camera.world_height = 2.0 * distance * tangent;
                camera.distance = distance;
            } else {
                // Project all eight AABB corners into the camera basis. The
                // larger screen dimension occupies 72% of the viewport.
                const double sx = (hi[0] - lo[0]) * .5, sy = (hi[1] - lo[1]) * .5,
                    sz = (hi[2] - lo[2]) * .5;
                const double projected_width = 2.0 * (std::abs(std::cos(camera.yaw)) * sx +
                    std::abs(std::sin(camera.yaw)) * sz);
                const double projected_height = 2.0 * (std::abs(std::sin(camera.yaw) * std::cos(camera.pitch)) * sx +
                    std::abs(std::sin(camera.pitch)) * sy + std::abs(std::cos(camera.yaw) * std::cos(camera.pitch)) * sz);
                camera.world_height = std::max({projected_height / .72, projected_width / (aspect * .72), 2.0});
                camera.distance = std::max(8.0, camera.world_height * 1.8);
            }
            // Never retain simulated or asynchronously built neighbours.
            parcel_visual_pages.clear();
            building_upload_required = true;
            renderer.set_authored_building_tiles_visible(false);
            const auto directory = asset_utility_capture_dir / job.id;
            std::filesystem::create_directories(directory);
            asset_utility_capture_path = directory / (job.view + (job.appearance.empty() ? "" : "-" + job.appearance) + ".png");
        };
        if (spec_shot) prepare_spec_shot(spec_shot_jobs.front());
        std::ofstream reference_frame_times;
        if (quality_building_reference) {
            std::filesystem::create_directories(asset_utility_capture_dir);
            reference_frame_times.open(asset_utility_capture_dir / "reference_frame_times.csv");
            reference_frame_times << "submitted_frame,graphics_preset,camera_yaw,gpu_ms_delayed_readback,cpu_submission_ms,current_draw_calls,current_triangles,shadow_gpu_delayed_ms,terrain_roads_gpu_delayed_ms,buildings_gpu_delayed_ms,water_gpu_delayed_ms,post_gpu_delayed_ms,native_ui_gpu_delayed_ms\n";
        }
        bool japan_capture_requested = false;
        const auto japan_capture_path = japan_night_capture_dir / "japan_night_store.bmp";
        bool pv_capture_requested = false;
        const auto prepare_building_capture_job = [&](const auto& job) {
            if (!job.detail_page || active_building_capture_page == job.first_asset) return;
            graphics::GrowableBuildingGalleryLayout page_layout{};
            std::string page_error;
            if (!graphics::build_growable_building_gallery_page_mesh(
                    growable_building_catalog, runtime_paths.asset_root,
                    job.first_asset, job.building_count, authored_building_mesh,
                    &page_layout, &page_error)) {
                throw std::runtime_error("could not build building visual detail page: " +
                    page_error);
            }
            active_building_capture_page = job.first_asset;
            authored_building_metrics = {};
            authored_building_metrics.authored_buildings = page_layout.building_count;
            authored_building_upload_required = true;
            frame_building_visual_gallery(page_layout, true);
            if (job.rear_view) camera.yaw += std::numbers::pi;
        };
        if (building_visual_capture) {
            std::error_code directory_error;
            std::filesystem::create_directories(building_visual_capture_dir, directory_error);
            if (directory_error) {
                throw std::runtime_error("could not create building visual capture directory: " +
                    directory_error.message());
            }
        }
        if (fallback_building_capture) {
            std::error_code directory_error;
            std::filesystem::create_directories(fallback_building_capture_dir,
                directory_error);
            if (directory_error) {
                throw std::runtime_error(
                    "could not create fallback building capture directory: " +
                    directory_error.message());
            }
        }
        if (asset_utility_capture) {
            std::error_code directory_error;
            std::filesystem::create_directories(asset_utility_capture_dir,
                directory_error);
            if (directory_error) {
                throw std::runtime_error(
                    "could not create asset utility capture directory: " +
                    directory_error.message());
            }
        }
        if (japan_night_capture) {
            std::error_code directory_error;
            std::filesystem::create_directories(japan_night_capture_dir, directory_error);
            if (directory_error) {
                throw std::runtime_error("could not create Japan night capture directory: " +
                    directory_error.message());
            }
        }
        if (playable_city_capture) {
            std::error_code directory_error;
            const auto parent = playable_city_capture_path.parent_path();
            if (!parent.empty()) std::filesystem::create_directories(parent, directory_error);
            if (directory_error) {
                throw std::runtime_error("could not create playable city capture directory: " +
                    directory_error.message());
            }
        }
        bool terrain_tunnel_showcase_ready = false;
        bool road_catalog_showcase_ready = false;
        const auto prepare_terrain_tunnel_showcase = [&] {
            if (terrain_tunnel_showcase_ready) return;
            terrain_tunnel_showcase_ready = true;
            for (std::size_t dab = 0U; dab < 8U; ++dab) {
                const auto edit = terrain::apply_terrain_brush(terrain_heightfield,
                    {terrain::TerrainEditOperation::Raise, 5.0, 4.0, 9.0, 1.5,
                        0.0, terrain::TerrainBrushFalloff::Smooth});
                if (edit.success) terrain_edit_history.push(edit.delta);
            }
            (void)road_source.add_node({1U, {-30.0, 4.0}, {}});
            (void)road_source.add_node({2U, {40.0, 4.0}, {}});
            transport::RoadSourceSegment tunnel_road{1U, 1U, 2U,
                transport::RoadProfile::Local};
            tunnel_road.grade = transport::RoadGrade::GradeSeparated;
            tunnel_road.elevation_mode = transport::RoadElevationMode::Fixed;
            tunnel_road.fixed_elevation = 0.0;
            (void)road_source.add_segment(tunnel_road);
            const std::array showcase_segment{transport::RoadSegmentId{1U}};
            (void)apply_road_earthworks(showcase_segment);
            road_cache.mark_all_dirty(road_source);
            terrain_road_dependencies.rebuild(terrain_heightfield, road_source);
            terrain_tool_mode = TerrainToolMode::Raise;
            current_terrain_brush = {terrain::TerrainEditOperation::Raise,
                5.0, 4.0, terrain_brush_radius, terrain_brush_strength, 0.0,
                terrain_brush_falloff};
            terrain_brush_preview = terrain::preview_terrain_brush(
                terrain_heightfield, current_terrain_brush);
            camera.center_x = -1.0;
            camera.center_y = 4.0;
            camera.world_height = 25.0;
            camera.yaw = 1.35;
            camera.pitch = 0.98;
            camera.distance = std::max(8.0, camera.world_height * 1.8);
            geometry_dirty = true;
            terrain_upload_required = true;
            page_upload_required = true;
            preview_upload_required = true;
            if (ui_icon_capture_mode == L"underground") {
                underground_view = true;
                renderer.set_underground_view(true);
            }
        };
        const auto force_ui_icon_showcase = [&] {
            player_ui.screen = ui::UiScreen::City;
            if (is_road_visual_capture_mode(ui_icon_capture_mode) &&
                (!road_catalog_showcase_ready ||
                    road_source.segments().size() != 18U)) {
                road_catalog_showcase_ready = true;
                road_source = make_road_catalog_showcase_fixture();
                invalidate_visible_zoning_grid();
                corridor_runtime = corridor::CorridorRuntimeState{};
                road_cache.set_corridor_bindings({});
                road_cache.mark_all_dirty(road_source);
                road_cache.rebuild_geometry(road_source);
                terrain_road_dependencies.rebuild(terrain_heightfield, road_source);
                schedule_routing_rebuild();
                geometry_dirty = true;
                page_upload_required = true;
                preview_upload_required = true;
            }
            if ((ui_icon_capture_mode == L"zoning" ||
                is_civic_visual_capture_mode(ui_icon_capture_mode) ||
                is_utility_visual_capture_mode(ui_icon_capture_mode)) &&
                road_source.segments().empty()) {
                transport::RoadNetworkSource showcase_roads;
                (void)showcase_roads.add_node({1U, {-36.0, 0.0}, {}});
                (void)showcase_roads.add_node({2U, {36.0, 0.0}, {}});
                (void)showcase_roads.add_segment({1U, 1U, 2U, transport::RoadProfile::Local});
                road_source = std::move(showcase_roads);
                invalidate_visible_zoning_grid();
                corridor_runtime = corridor::CorridorRuntimeState{};
                road_cache.set_corridor_bindings({});
                road_cache.mark_all_dirty(road_source);
                road_cache.rebuild_geometry(road_source);
                schedule_routing_rebuild();
                page_upload_required = true;
                preview_upload_required = true;
            }
            if (ui_icon_capture_mode == L"terrain" ||
                ui_icon_capture_mode == L"underground") {
                if (road_source.find_segment(1U) == nullptr)
                    terrain_tunnel_showcase_ready = false;
                prepare_terrain_tunnel_showcase();
                player_ui.category = ui::BuildCategory::Roads;
                player_ui.tool = ui::PlayerTool::Select;
                player_ui.active_option = ui::UiControlId::RoadLocal;
                player_ui.hovered_control = ui::UiControlId::Roads;
            } else if (ui_icon_capture_mode == L"zoning") {
                player_ui.category = ui::BuildCategory::Zoning;
                player_ui.tool = ui::PlayerTool::Zoning;
                player_ui.active_option = ui::UiControlId::ZoneResidential;
                player_ui.hovered_control = ui::UiControlId::ZoneCommercial;
                zoning_mode = true;
                zoning_view = true;
            } else if (is_civic_visual_capture_mode(ui_icon_capture_mode)) {
                player_ui.category = ui::BuildCategory::Civic;
                player_ui.tool = ui::PlayerTool::Civic;
                civic_service = civic_visual_capture_service(ui_icon_capture_mode);
                civic_archetype = ui_icon_capture_mode.ends_with(L"-small") ? civic::CivicFacilityArchetype::Small : ui_icon_capture_mode.ends_with(L"-major") ? civic::CivicFacilityArchetype::Major : civic::CivicFacilityArchetype::Standard;
                player_ui.active_option = civic_visual_capture_control(civic_service);
                player_ui.hovered_control = player_ui.active_option;
                civic_placement_mode = true;
                civic_view = true;
                camera.center_x = 0.0;
                camera.center_y = 13.0;
                const auto [capture_width, capture_depth] =
                    civic_facility_dimensions(civic_service, civic_archetype);
                camera.world_height = std::max(35.0,
                    std::max(capture_width, capture_depth) * 1.65);
                camera.yaw = 0.76;
                camera.pitch = 0.72;
                camera.distance = camera.world_height * 1.8;
            } else if (is_utility_visual_capture_mode(ui_icon_capture_mode)) {
                player_ui.category = ui::BuildCategory::Utilities;
                player_ui.tool = ui::PlayerTool::Utility;
                utility_facility_mode = utility_visual_capture_kind(
                    ui_icon_capture_mode);
                const bool pump_capture = *utility_facility_mode == ui::UtilityFacilityKind::WaterIntakePump ||
                    *utility_facility_mode == ui::UtilityFacilityKind::WellPump ||
                    *utility_facility_mode == ui::UtilityFacilityKind::SewageOutfall ||
                    *utility_facility_mode == ui::UtilityFacilityKind::SewageLiftStation;
                if (pump_capture) {
                    // The capture placement request uses (0,20). Keep that fixed:
                    // road snapping would move/rotate the small sites away from the camera.
                    utility_facility_position_snap_enabled = false;
                    utility_facility_angle_snap_enabled = false;
                    utility_facility_rotation = 0.0;
                }
                if (water::water_facility(*utility_facility_mode)) {
                    player_ui.active_option = ui::UiControlId::UtilityWater;
                    player_ui.hovered_control = ui::UiControlId::UtilityWater;
                    utility_mode = UtilityMode::Water;
                } else if (water::sewage_facility(*utility_facility_mode)) {
                    player_ui.active_option = ui::UiControlId::UtilitySewage;
                    player_ui.hovered_control = ui::UiControlId::UtilitySewage;
                    utility_mode = UtilityMode::Sewage;
                } else {
                    player_ui.active_option = ui::UiControlId::UtilityPower;
                    player_ui.hovered_control = ui::UiControlId::UtilityPower;
                    utility_mode = UtilityMode::Power;
                }
                camera.center_x = 0.0;
                camera.center_y = 18.0;
                const auto [capture_width, capture_depth] =
                    utility_facility_dimensions(*utility_facility_mode);
                camera.world_height = std::max(capture_width, capture_depth) * 1.55;
                // Tall tanks and stacks need extra vertical framing in the
                // deterministic review capture.  Keep this capture-only so
                // normal placement zoom remains entirely player controlled.
                switch (*utility_facility_mode) {
                case ui::UtilityFacilityKind::WaterIntakePump:
                case ui::UtilityFacilityKind::SewageOutfall:
                    camera.world_height = 46.5;
                    camera.center_y = 20.0;
                    break;
                case ui::UtilityFacilityKind::WellPump:
                case ui::UtilityFacilityKind::SewageLiftStation:
                    camera.world_height = 24.0;
                    camera.center_y = 20.0;
                    break;
                case ui::UtilityFacilityKind::WaterPlant:
                    camera.world_height = std::max(camera.world_height, 58.0);
                    break;
                case ui::UtilityFacilityKind::WaterTowerSmall:
                case ui::UtilityFacilityKind::WaterTowerMedium:
                case ui::UtilityFacilityKind::WaterTowerLarge:
                    camera.world_height = capture_width*2.9;
                    camera.center_y = 20.0;
                    break;
                case ui::UtilityFacilityKind::NuclearPowerPlant:
                    camera.world_height = std::max(camera.world_height, 130.0);
                    break;
                case ui::UtilityFacilityKind::OilPowerPlant:
                    camera.world_height = std::max(camera.world_height, 70.0);
                    break;
                case ui::UtilityFacilityKind::WasteIncinerator:
                    camera.world_height = std::max(camera.world_height, 86.0);
                    break;
                case ui::UtilityFacilityKind::MegaSolar:
                    camera.world_height = std::max(camera.world_height, 100.0);
                    break;
                case ui::UtilityFacilityKind::WindTurbine:
                    camera.world_height = std::max(camera.world_height, 110.0);
                    break;
                case ui::UtilityFacilityKind::LargeWindTurbine:
                    camera.world_height = std::max(camera.world_height, 270.0);
                    break;
                case ui::UtilityFacilityKind::SewagePlant:
                case ui::UtilityFacilityKind::SewagePlantCompact:
                case ui::UtilityFacilityKind::RecyclingCenter:
                case ui::UtilityFacilityKind::Landfill:
                    camera.world_height = std::max(camera.world_height, 76.0);
                    break;
                case ui::UtilityFacilityKind::PocketPark:
                case ui::UtilityFacilityKind::StationPlaza:
                case ui::UtilityFacilityKind::DistrictPark:
                case ui::UtilityFacilityKind::DisasterPark:
                    break;
                case ui::UtilityFacilityKind::RadioMast:
                    camera.world_height = std::max(camera.world_height, 110.0);
                    break;
                case ui::UtilityFacilityKind::TelecomTower:
                    camera.world_height = std::max(camera.world_height, 270.0);
                    break;
                case ui::UtilityFacilityKind::ServerFarm:
                    camera.world_height = std::max(camera.world_height, 76.0);
                    break;
                }
                camera.yaw = 0.72;
                camera.pitch = 0.70;
                camera.distance = camera.world_height * 1.8;
                // Review-only override: METROPLEX_FAC_CAM="world_height,depression_deg,yaw_deg,centre_x,centre_z"
                // reproduces the 40 m gameplay camera at a chosen spot of the facility.
                char* fac_cam = nullptr; std::size_t fac_cam_length = 0U;
                if (_dupenv_s(&fac_cam, &fac_cam_length, "METROPLEX_FAC_CAM") == 0 && fac_cam) {
                    double h = 40.0, dep = 25.0, yaw_deg = 45.0, cx = 0.0, cz = 0.0;
                    { std::istringstream in(fac_cam); char c; in >> h >> c >> dep >> c >> yaw_deg >> c >> cx >> c >> cz; }
                    std::free(fac_cam);
                    camera.allow_horizon = true;
                    camera.projection = graphics::CameraProjection::Perspective;
                    camera.vertical_fov = graphics::road_camera_default_vertical_fov;
                    camera.world_height = h;
                    camera.distance = h / (2.0 * std::tan(camera.vertical_fov * .5));
                    camera.pitch = (90.0 - dep) * std::numbers::pi / 180.0;
                    camera.yaw = yaw_deg * std::numbers::pi / 180.0;
                    camera.center_x = cx;
                    // New pump captures take offsets relative to the specimen,
                    // so "40,25,45,0,0" frames its centre despite the road fixture.
                    camera.center_y = cz + (pump_capture ? 20.0 : 0.0);
                }
            } else {
                player_ui.category = ui::BuildCategory::Roads;
                // Select avoids covering the specimen with a placement ghost
                // or the old cyan cursor ring during deterministic evidence
                // captures; every visible mesh still comes from RoadRender.
                player_ui.tool = ui::PlayerTool::Select;
                player_ui.active_option = ui::UiControlId::RoadLocal;
                player_ui.hovered_control = ui::UiControlId::Roads;
                if (ui_icon_capture_mode == L"road-sections") {
                    camera.center_x = -55.0;
                    camera.center_y = 37.0;
                    camera.world_height = 78.0;
                } else if (ui_icon_capture_mode == L"road-alignments") {
                    camera.center_x = 62.0;
                    camera.center_y = 39.0;
                    camera.world_height = 68.0;
                } else if (ui_icon_capture_mode == L"road-junctions") {
                    camera.center_x = -7.0;
                    camera.center_y = -40.0;
                    camera.world_height = 108.0;
                } else {
                    camera.center_x = 2.0;
                    camera.center_y = -2.0;
                    camera.world_height = 145.0;
                }
                camera.yaw = 0.18;
                camera.pitch = 0.96;
                camera.distance = camera.world_height * 1.8;
            }
            player_ui.context_panel_open = true;
            player_ui.data_panel_open = false;
            player_ui.overview_active = false;
            player_ui.feed_visible = false;
            player_ui.tutorial_active = false;
        };
        if (!ui_icon_capture_path.empty()) {
            start_new_game();
            force_ui_icon_showcase();
            const auto capture_mode_name = ui_icon_capture_mode == L"zoning" ? "zoning" :
                is_civic_visual_capture_mode(ui_icon_capture_mode) ? "civic" :
                is_utility_visual_capture_mode(ui_icon_capture_mode) ? "utility" :
                ui_icon_capture_mode == L"terrain" ? "terrain" :
                ui_icon_capture_mode == L"underground" ? "underground" : "roads";
            core::log_format(core::LogLevel::Info,
                "UI icon showcase capture armed for {} ({})", ui_icon_capture_path.string(), capture_mode_name);
        }
