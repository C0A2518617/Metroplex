        struct PerfAccumulator {
            struct FramePhases {
                PerfInfoView info_view = PerfInfoView::Other;
                bool info_view_valid = false;
                double overlay_gpu_ms = 0.0, gpu_ms = 0.0;
                double render_scale = 1.0;
                std::uint32_t render_scale_changes = 0;
                std::array<std::uint64_t,15> material_metrics{};
                // Sub-phases of overview_prepare_ms, not additional frame time.
                std::array<double,4> resident_landscape_ms{};
                double simulation_ms = 0.0;
                double web_snapshot_ms = 0.0, native_ui_ms = 0.0;
                double render_call_ms = 0.0, frame_cap_ms = 0.0;
                double loop_prefix_ms = 0.0, frame_tail_ms = 0.0, capacity_inputs_ms = 0.0;
                // The prefix belongs to the current loop entry; renderer input
                // metrics below belong to the previous submitted frame.
                double loop_input_wait_ms = 0.0;
                double vegetation_visibility_ms = 0.0;
                double riparian_build_ms = 0.0, riparian_upload_ms = 0.0, riparian_log_ms = 0.0;
                double near_grass_cpu_ms = 0.0;
                std::array<double, 4> civic_inner_ms{};
                std::array<double, 4> goods_inner_ms{};
                // Sub-timings of other_ms; not additional frame time.
                double overview_prepare_ms = 0.0, render_prewarm_ms = 0.0;
                double overview_snapshot_ms=0.0,overview_drain_ms=0.0,overview_install_ms=0.0;
                double terrain_upload_ms=0.0,water_upload_ms=0.0;
                double terrain_stream_cpu_ms=0.0,water_stream_cpu_ms=0.0;
                double vegetation_population_ms=0.0;
                double vegetation_request_ms=0.0,vegetation_poll_ms=0.0;
                double vegetation_install_ms=0.0;
                double traffic_stats_ms=0.0,advisor_cpu_ms=0.0,hud_model_ms=0.0;
                std::array<double,5> advisor_work_ms{};
                double road_lod_request_ms=0.0,train_generic_ms=0.0,train_authored_ms=0.0,train_publish_ms=0.0;
                std::array<double,6> renderer_cpu_ms{};
                double resource_creation_ms = 0.0, rail_upload_ms = 0.0, rail_train_upload_ms = 0.0;
                std::size_t resource_creations = 0U;
                double resource_pool_reclaim_ms = 0.0, actor_template_upload_ms = 0.0;
                double compact_actor_update_ms = 0.0;
                double input_frame_wait_ms = 0.0, input_to_submit_ms = 0.0;
                double frame_fence_wait_ms = 0.0, present_ms = 0.0;
                double pump_ms = 0.0, pre_sim_ms = 0.0, post_sim_ms = 0.0, prepare_draw_ms = 0.0;
                double prepare_draw_thread_cpu_ms = 0.0;
                // Consecutive wall-time slices of draw preparation.
                std::array<double, 10> draw_preparation{};
                double commands_ms = 0.0, road_pick_ms = 0.0, road_snap_ms = 0.0;
                std::array<double, 6> renderer_gpu_ms{};
                double camera_pitch = 0.0, camera_world_height = 0.0;
                double camera_constraint_ms = 0.0;
                double rail_build_ms = 0.0, rail_append_ms = 0.0, rail_set_ms = 0.0;
                double rail_train_ms = 0.0, rail_bounds_width = 0.0, rail_bounds_depth = 0.0;
                // Worker presentation is included in worker time, which is
                // not part of the main-thread frame duration.
                double rail_prepare_ms = 0.0, rail_worker_ms = 0.0;
                double rail_worker_presentation_ms = 0.0, rail_main_presentation_ms = 0.0;
                // Zero means no worker request/publication in this frame.
                std::uint64_t rail_requested_generation = 0, rail_published_generation = 0;
                std::uint64_t rail_published_epoch = 0;
                std::uint64_t rail_latest_generation = 0, rail_running_generation = 0;
                std::uint64_t rail_committed_generation = 0, rail_world_identity = 0;
                bool rail_coverage_miss = false;
                double building_detail_worker_ms = 0.0;
                double building_detail_stage_ms = 0.0;
                std::size_t building_detail_ready = 0, building_detail_wanted = 0;
                double road_activity_ms = 0.0;
                std::size_t simulation_steps = 0U;
                std::uint64_t diagnostic_tick_begin = 0U, diagnostic_tick_end = 0U;
                std::uint64_t diagnostic_rendered_frame = 0U;
                std::size_t diagnostic_planned_steps = 0U;
                unsigned diagnostic_stop_reason = 0U; //0complete,1time,2publication
                double diagnostic_batch_budget_ms = 8.0;
                bool transport_wait = false;
            };
            std::vector<FramePhases> frame_phases;
            struct FrameSample {
                double frame_ms = 0.0;
                double cpu_ms = 0.0;
                double gpu_ms = 0.0;
                double wait_ms = 0.0;
                double present_ms = 0.0;
                double simulation_ms = 0.0;
                double simulation_goods_ms = 0.0;
                double simulation_economy_ms = 0.0;
                double simulation_utility_ms = 0.0;
                double simulation_housing_ms = 0.0;
                double simulation_migration_ms = 0.0;
                double simulation_land_use_ms = 0.0;
                double simulation_civic_ms = 0.0;
                double simulation_parcel_projection_ms = 0.0;
                double simulation_parcel_updates_ms = 0.0;
                double simulation_visual_projection_ms = 0.0;
                double goods_production_ms = 0.0;
                double goods_allocation_ms = 0.0;
                double goods_assignment_ms = 0.0;
                std::uint64_t goods_route_searches = 0U;
                std::uint64_t goods_od_pairs = 0U;
                double transport_generation_ms = 0.0;
                double transport_assignment_ms = 0.0;
                double transport_accessibility_ms = 0.0;
                std::uint64_t transport_od_pairs = 0U;
                std::uint64_t transport_unique_origins = 0U;
                std::uint64_t transport_path_searches = 0U;
                std::uint64_t transport_candidate_pairs = 0U;
                std::uint32_t congestion_iterations = 0U;
                double congestion_total_ms = 0.0;
                double congestion_assignment_ms = 0.0;
                double congestion_routing_ms = 0.0;
                double congestion_cost_update_ms = 0.0;
                double congestion_flow_blend_ms = 0.0;
                double congestion_error = 0.0;
                std::uint64_t congestion_rerouted_pairs = 0U;
                double congestion_max_vc = 0.0;
                std::size_t upload_bytes = 0U;
                std::size_t rebuild_count = 0U;
            };
            std::array<std::uint64_t,8> info_view_frames{};
            std::optional<PerfInfoView> last_info_view;
            bool info_view_validated = true;
            std::uint64_t info_view_transitions = 0;
            std::size_t information_regions_max = 0, information_bytes_max = 0;
            double overlay_gpu_ms = 0.0;
            std::array<double, 6> gpu_phase_ms{};
            double gpu_water_copy_ms = 0.0;
            double gpu_water_draw_ms = 0.0;
            std::array<double, 3> gpu_shadow_detail_ms{};
            std::array<double, 5> gpu_shadow_near_detail_ms{};
            std::uint64_t shadow_static_redraw_cascades = 0;
            std::uint64_t shadow_live_refresh_cascades = 0;
            std::uint64_t static_shadow_bind_enabled_frames = 0, visible_water_gate_enabled_frames = 0;
            std::uint64_t specialized_terrain_enabled_frames = 0, specialized_terrain_selected_frames = 0;
            std::uint64_t perspective_temporal_enabled_frames = 0, perspective_temporal_selected_frames = 0;
            std::uint64_t normal_composite_selected_frames = 0, ground_air_lut_selected_frames = 0;
            std::uint64_t cloud_volume_lut_selected_frames = 0;
            std::uint64_t virtual_material_selected_frames = 0, virtual_material_fill_count = 0;
            std::uint64_t virtual_material_invalidations = 0, virtual_material_cached_triangles = 0;
            std::uint64_t virtual_material_fallback_triangles = 0, virtual_material_bytes_peak = 0;
            std::uint64_t terrain_material_cache_enabled_frames = 0, terrain_material_cache_hit_frames = 0;
            std::uint64_t terrain_material_cache_fill_frames = 0, terrain_material_cache_invalidated_frames = 0;
            std::uint64_t terrain_material_cache_bytes_peak = 0;
            std::uint64_t water_predication_enabled_frames = 0, water_predication_issued_frames = 0;
            std::uint64_t water_predication_result_valid_frames = 0, water_predication_result_visible_frames = 0;
            std::uint64_t water_occlusion_query_draws = 0;
            std::uint64_t continuous_water_cull_enabled_frames = 0;
            std::uint64_t continuous_water_source_indices = 0, continuous_water_visible_indices = 0;
            std::uint64_t shadow_dynamic_caster_cascades = 0, shadow_static_bind_cascades = 0;
            std::uint64_t water_visible_page_candidates = 0, water_scene_copy_passes = 0, water_empty_passes_skipped = 0;
            std::uint64_t glass_scene_copy_frames = 0;
            std::array<std::array<std::uint64_t, 6>, 3> shadow_invalidation_counts{};
            std::array<double, 4> gpu_scene_detail_ms{};
            std::array<double, 3> gpu_glass_detail_ms{};
            std::array<double, 2> gpu_ground_detail_ms{};
            std::array<double, 2> gpu_transport_split_ms{};
            std::array<double, 3> gpu_vegetation_split_ms{};
            std::array<std::uint64_t, 3> vegetation_split_triangles{};
            std::uint64_t terrain_material_cache_early_occluder_frames = 0;
            std::uint64_t vegetation_color_instances = 0;
            double gpu_foliage_prepass_ms = 0.0;
            double gpu_early_building_prepass_ms = 0.0;
            std::array<double, 2> gpu_early_building_detail_ms{};
            std::array<double, 3> gpu_early_building_color_detail_ms{};
            std::array<double, 4> gpu_post_detail_ms{};
            std::array<double, 3> gpu_post_composite_detail_ms{};
            std::array<std::uint64_t, 4> gpu_budget_tier_frames{};
            double render_scale_sum = 0.0;
            double render_scale_minimum = 1.0;
            std::uint64_t render_scale_reduced_frames = 0;
            std::uint64_t render_scale_changes = 0;
            std::uint64_t dynamic_resolution_active_frames = 0;
            std::array<std::uint64_t,15> material_first{}, material_last{}, material_peak{};
            std::array<std::uint64_t,2> billboard_totals{};
            std::array<double,4> resident_phase_sum{}, resident_phase_peak{};
            std::uint64_t material_upload_bytes_total = 0;
            double fps = 0.0;
            double cpu_ms = 0.0;
            double gpu_ms = 0.0;
            double sim_ms = 0.0;
            double sim_rail_ms = 0.0;
            double sim_routing_ms = 0.0;
            double sim_economy_ms = 0.0;
            std::array<double, 14> sim_inner_ms{};
            double sim_utility_ms = 0.0;
            double sim_housing_ms = 0.0;
            double sim_goods_ms = 0.0;
            double sim_migration_ms = 0.0;
            double sim_land_use_ms = 0.0;
            double sim_civic_development_ms = 0.0;
            double sim_parcel_projection_ms = 0.0;
            double sim_parcel_updates_ms = 0.0;
            double sim_visual_projection_ms = 0.0;
            double sim_visual_utility_ms = 0.0;
            double sim_visual_rebuild_ms = 0.0;
            double sim_visual_prepare_ms = 0.0;
            double sim_visual_equal_ms = 0.0;
            double sim_visual_materialize_ms = 0.0;
            double sim_visual_append_upload_ms = 0.0;
            double sim_outcomes_finance_ms = 0.0;
            double sim_session_ms = 0.0;
            double draw_calls = 0.0;
            double api_draw_calls = 0.0;
            std::uint64_t glass_range_cull_active_frames = 0;
            double glass_range_candidates = 0.0, glass_range_culled = 0.0, glass_range_conservative = 0.0;
            double glass_enumeration_ms = 0, glass_cull_ms = 0, glass_sort_ms = 0, glass_submit_ms = 0;
            double glass_binding_runs = 0, glass_binding_run_ranges = 0, glass_binding_single_draw_runs = 0;
            double glass_logical_draws = 0;
            double glass_far_blocks = 0, glass_far_ranges = 0, glass_far_draws = 0;
            std::size_t glass_binding_run_max = 0, glass_binding_run_draw_max = 0;
            double glass_indirect_calls = 0, glass_indirect_commands = 0, glass_indirect_bytes = 0;
            std::uint64_t glass_indirect_fallback_frames = 0;
            double glass_blocks_tested = 0, glass_bulk_culled_ranges = 0, glass_bulk_accepted_ranges = 0;
            double glass_bulk_depth_proven_ranges = 0;
            std::uint64_t glass_sort_cache_used_frames = 0, glass_sort_cache_fallback_frames = 0;
            double material_requests_cpu_ms = 0, material_stage_cpu_ms = 0, material_descriptors_cpu_ms = 0;
            double shadow_depth_copy_commands = 0.0;
            double shadow_raster_copy_slices = 0.0;
            std::size_t api_draw_mismatch_frames = 0;
            std::array<double, metroplex::graphics::dx12::Dx12Renderer::draw_pass_count> api_draw_passes{};
            double instance_draws = 0.0;
            double triangles = 0.0;
            double upload_bytes = 0.0;
            double rebuild_count = 0.0;
            double visible_instances = 0.0;
            double resident_instances = 0.0;
            double authored_instances = 0.0;
            std::size_t fixture_representation_mismatch_frames = 0U;
            double culled_instances = 0.0;
            double instance_batches = 0.0;
            double terrain_pages = 0.0;
            double road_pages = 0.0;
            double building_pages = 0.0;
            double used_bytes = 0.0;
            double allocated_bytes = 0.0;
            double wall_seconds = 0.0;
            std::uint64_t simulation_ticks = 0U;
            std::uint32_t samples = 0;
            double requested_simulation_seconds = 0.0;
            std::vector<double> frame_times_ms;
            std::vector<unsigned> frame_speeds;
            std::vector<FrameSample> frame_samples;
        } perf_accumulator;
        if (perf_ui_soak && !perf_city_source.empty()) {
            shipping::CitySaveState saved;
            std::string error;
            if (!shipping::load_city(std::filesystem::path(perf_city_source), saved, &error) ||
                !restore_city_state(saved, &error)) throw std::runtime_error("perf city restore: " + error);
            game_active = true; player_ui.screen = ui::UiScreen::City;
            player_ui.speed = ui::SimulationSpeed::One;
        }
        if (const auto export_path = launch_arguments.value(L"--play-city-save=");
            !export_path.empty()) {
            if (!playable_city_fixture)
                throw std::runtime_error("play-city-save requires play-city");
            std::string export_error;
            if (!shipping::save_city(std::filesystem::path(export_path),
                    capture_city_state(), {}, &export_error))
                throw std::runtime_error("fixture export failed: " + export_error);
        }
        if (perf_ui_soak && !perf_city_source.empty() &&
            arguments.find(L"--perf-zoning-edit-test") != std::wstring::npos) {
            if (zoning.designations().empty()) throw std::runtime_error("zoning edit test needs saved zones");
            const auto first = zoning.designations().front();
            land_use::ZoningPlacementTool fill_test;
            fill_test.set_mode(land_use::ZoningToolMode::Fill);
            const auto fill_origin = land_use::zoning_rect_center(first.area);
            fill_test.begin(fill_origin.x, fill_origin.z);
            std::vector<land_use::ZoningRect> fill_grid;
            for (const auto& cell : zoning.designations()) fill_grid.push_back(cell.area);
            fill_test.set_grid_cells(std::move(fill_grid));
            fill_test.set_existing_zones(zoning.designations());
            const auto fill_started = std::chrono::steady_clock::now();
            const auto filled = fill_test.finish();
            if (!filled.valid) throw std::runtime_error("saved zoning fill failed");
            core::log_format(core::LogLevel::Info, "Zoning fill: designations={} selected={} total_ms={}",
                zoning.designations().size(), filled.cells.size(),
                std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-fill_started).count());
            ui::ApplyZoneCommand paint{};
            paint.type = first.type; paint.density = first.priority;
            for (const auto& cell : zoning.designations()) {
                if (cell.type == first.type && cell.priority == first.priority)
                    paint.areas.push_back(cell.area);
                if (paint.areas.size() == 2048) break;
            }
            paint.area = paint.areas.front();
            for (unsigned step = 0; step < 4; ++step) {
                if (step == 1) paint.density = (first.priority+1)%5;
                if (step == 3) paint.density = first.priority;
                const auto hash = zoning.state_hash();
                const auto undo_count = infrastructure_undo.size();
                player_commands.enqueue(paint);
                process_player_commands();
                const bool noop = step == 0 || step == 2;
                if (noop && (zoning.state_hash() != hash || infrastructure_undo.size() != undo_count))
                    throw std::runtime_error("zoning no-op mutated state/history");
                if (!noop && (zoning.state_hash() == hash || infrastructure_undo.size() != undo_count+1))
                    throw std::runtime_error("zoning changed paint was not applied");
            }
            core::log(core::LogLevel::Info, "Zoning command regression: PASS (repeat, change, repeat, restore; no save written)");
            return 0;
        }
        if (!playable_city_source.empty()) {
            shipping::CitySaveState saved;
            std::string error;
            if (!shipping::load_city(std::filesystem::path(playable_city_source), saved, &error) ||
                !restore_city_state(saved, &error))
                throw std::runtime_error("product capture city restore: " + error);
            game_active = true;
            player_ui.screen = ui::UiScreen::City;
            player_ui.speed = ui::SimulationSpeed::Paused;

            bool have_bounds = false;
            double minimum_x = 0.0, maximum_x = 0.0;
            double minimum_z = 0.0, maximum_z = 0.0;
            const auto include_point = [&](double x, double z) {
                if (!std::isfinite(x) || !std::isfinite(z)) return;
                if (!have_bounds) {
                    minimum_x = maximum_x = x;
                    minimum_z = maximum_z = z;
                    have_bounds = true;
                    return;
                }
                minimum_x = std::min(minimum_x, x);
                maximum_x = std::max(maximum_x, x);
                minimum_z = std::min(minimum_z, z);
                maximum_z = std::max(maximum_z, z);
            };
            for (const auto& node : road_source.nodes())
                include_point(node.position.x, node.position.y);
            for (const auto& node : rail_network.nodes()) include_point(node.x, node.z);
            for (const auto& parcel : parcel_buildings.parcels()) {
                const auto radius = std::hypot(parcel.footprint.width,
                    parcel.footprint.depth) * 0.5;
                include_point(parcel.footprint.center_x - radius,
                    parcel.footprint.center_z - radius);
                include_point(parcel.footprint.center_x + radius,
                    parcel.footprint.center_z + radius);
            }

            double rail_heading = 0.0;
            double longest_rail = 0.0;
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
                if (from == rail_network.nodes().end() || to == rail_network.nodes().end())
                    continue;
                const auto length = std::hypot(to->x - from->x, to->z - from->z);
                if (length > longest_rail) {
                    longest_rail = length;
                    rail_heading = std::atan2(to->z - from->z, to->x - from->x);
                }
            }

            graphics::ProductCameraPreset preset = graphics::ProductCameraPreset::GroundOblique;
            if (playable_city_capture_view == L"rail-follow" ||
                playable_city_capture_view == L"rail" ||
                playable_city_capture_view == L"station")
                preset = graphics::ProductCameraPreset::RailFollow;
            else if (playable_city_capture_view == L"low-wide" ||
                playable_city_capture_view == L"hero" ||
                playable_city_capture_view == L"night")
                preset = graphics::ProductCameraPreset::LowWide;
            else if (playable_city_capture_view == L"distant" ||
                playable_city_capture_view == L"overview")
                preset = graphics::ProductCameraPreset::Distant;

            const auto aspect = window.height() == 0U ? 16.0 / 9.0 :
                static_cast<double>(window.width()) / static_cast<double>(window.height());
            const auto center_x = have_bounds ? (minimum_x + maximum_x) * 0.5 : 0.0;
            const auto center_z = have_bounds ? (minimum_z + maximum_z) * 0.5 : 0.0;
            const auto bounds_width = have_bounds ? std::max(maximum_x - minimum_x,
                (maximum_z - minimum_z) * aspect) : 320.0;
            const auto target_height = static_cast<double>(
                terrain_heightfield.sample_render_height(center_x, center_z));
            camera = graphics::make_product_camera(preset,
                {center_x, center_z, std::max(96.0, bounds_width), rail_heading,
                    target_height}, aspect);

            // Explicit still-capture coordinates must survive the saved-city
            // product preset. Unspecified fields keep that loaded preset;
            // ordinary load/save and capture sequences retain their old path.
            if (playable_city_capture && city_capture_sequence.empty() && (
                    !launch_arguments.value(L"--capture-x=").empty() ||
                    !launch_arguments.value(L"--capture-z=").empty() ||
                    !launch_arguments.value(L"--capture-height=").empty() ||
                    !launch_arguments.value(L"--capture-yaw=").empty() ||
                    !launch_arguments.value(L"--capture-pitch=").empty() ||
                    !launch_arguments.value(L"--capture-fov=").empty() ||
                    !launch_arguments.value(L"--capture-target-height=").empty() ||
                    !launch_arguments.value(L"--capture-eye-x=").empty() ||
                    !launch_arguments.value(L"--capture-eye-y=").empty() ||
                    !launch_arguments.value(L"--capture-eye-z=").empty())) {
            const auto photo_value = [&](const wchar_t* key, double& value,
                                         double minimum, double maximum) {
                const auto text = launch_arguments.value(key);
                if (text.empty()) return;
                const auto parsed = std::stod(text);
                if (!std::isfinite(parsed) || parsed < minimum || parsed > maximum)
                    throw std::runtime_error("capture camera value outside supported range");
                value = parsed;
            };
            photo_value(L"--capture-x=", camera.center_x, -100000.0, 100000.0);
            photo_value(L"--capture-z=", camera.center_y, -100000.0, 100000.0);
            photo_value(L"--capture-height=", camera.world_height, 10.0,
                pv_city_showcase ? 30000.0 : 10000.0);
            photo_value(L"--capture-yaw=", camera.yaw, -6.3, 6.3);
            photo_value(L"--capture-pitch=", camera.pitch, 0.0, graphics::road_camera_horizon_maximum_pitch);
            photo_value(L"--capture-fov=", camera.vertical_fov, 0.5235987755982988,
                1.3962634015954636);
            photo_value(L"--capture-target-height=", camera.target_height, -100.0, 1000.0);
                camera.distance = std::max(8.0, camera.world_height * 1.8);
                if (!launch_arguments.value(L"--capture-pitch=").empty())
                    camera.allow_horizon = true;
            const std::array<std::wstring, 3U> eye_text{
                launch_arguments.value(L"--capture-eye-x="),
                launch_arguments.value(L"--capture-eye-y="),
                launch_arguments.value(L"--capture-eye-z=")};
            const auto supplied = std::count_if(eye_text.begin(), eye_text.end(),
                [](const auto& text) { return !text.empty(); });
            if (supplied != 0) {
                if (supplied != 3)
                    throw std::runtime_error("capture eye requires x, y and z together");
                std::array<double, 3U> requested{};
                for (std::size_t axis = 0U; axis < requested.size(); ++axis) {
                    std::size_t consumed{};
                    requested[axis] = std::stod(eye_text[axis], &consumed);
                    if (consumed != eye_text[axis].size() ||
                        !std::isfinite(requested[axis]) || std::abs(requested[axis]) > 100000.0)
                        throw std::runtime_error("capture eye outside supported range");
                }
                const auto eye = camera.eye_position();
                camera.center_x += requested[0] - eye[0];
                camera.target_height += requested[1] - eye[1];
                camera.center_y += requested[2] - eye[2];
            }
            }
        }
        if (ui_screenshot_view == L"new-city") {
            pending_tutorial_enabled = true;
            pending_tutorial_course = game::TutorialCourse::CityFoundation;
            start_new_game();
            const auto camera_adjustment = [&](const wchar_t* key, double minimum,
                                               double maximum, double fallback) {
                const auto value = launch_arguments.value(key);
                if (value.empty()) return fallback;
                const double parsed = std::stod(value);
                if (!std::isfinite(parsed) || parsed < minimum || parsed > maximum)
                    throw std::runtime_error("new-city capture camera value outside supported range");
                return parsed;
            };
            camera.center_x += camera_adjustment(L"--ui-screenshot-pan-x=", -5000.0, 5000.0, 0.0);
            camera.center_y += camera_adjustment(L"--ui-screenshot-pan-z=", -5000.0, 5000.0, 0.0);
            camera.world_height *= camera_adjustment(L"--ui-screenshot-zoom=", 0.5, 2.0, 1.0);
            camera.distance = camera.world_height * 1.8;
            game_active = true;
            player_ui.screen = ui::UiScreen::City;
            player_ui.speed = ui::SimulationSpeed::Paused;
        }
        if (!ui_screenshot_source.empty()) {
            shipping::CitySaveState saved;
            std::string error;
            if (!shipping::load_city(std::filesystem::path(ui_screenshot_source), saved, &error) ||
                !restore_city_state(saved, &error))
                throw std::runtime_error("UI screenshot city restore: " + error);
            // Diagnostic capture only: change the isolated in-memory copy,
            // never the source save. Exercises actual service colours.
            if(arguments.find(L"--utility-info-test-outage")!=std::wstring::npos && road_distribution.enabled) {
                road_distribution.import_enabled=false;
                const auto generators=power_network.capture_persistent_state().generators;
                for(const auto& generator:generators) power_network.set_generator_enabled(generator.id,false);
                (void)refresh_utility_coverage();
            }
            game_active = true;
            player_ui.screen = ui::UiScreen::City;
            player_ui.speed = ui::SimulationSpeed::Paused;
            if (!road_source.nodes().empty()) {
                double minimum_x = road_source.nodes().front().position.x;
                double maximum_x = minimum_x;
                double minimum_z = road_source.nodes().front().position.y;
                double maximum_z = minimum_z;
                for (const auto& node : road_source.nodes()) {
                    minimum_x = std::min(minimum_x, node.position.x);
                    maximum_x = std::max(maximum_x, node.position.x);
                    minimum_z = std::min(minimum_z, node.position.y);
                    maximum_z = std::max(maximum_z, node.position.y);
                }
                const auto aspect = window.height() == 0U ? 1.0 :
                    static_cast<double>(window.width()) / static_cast<double>(window.height());
                const auto visible_width = std::max(maximum_x - minimum_x,
                    (maximum_z - minimum_z) * aspect);
                camera.center_x = (minimum_x + maximum_x) * 0.5;
                camera.center_y = (minimum_z + maximum_z) * 0.5;
                camera.world_height = graphics::world_height_for_visible_width(
                    std::max(visible_width * 1.16, 80.0), aspect);
                camera.distance = std::max(80.0, camera.world_height * 1.8);
                camera.yaw = 0.48;
                camera.pitch = 0.72;
                camera.target_height = 4.0;
            }
            if (ui_screenshot_view == L"rail" && !rail_network.nodes().empty()) {
                double minimum_x = rail_network.nodes().front().x;
                double maximum_x = minimum_x;
                double minimum_z = rail_network.nodes().front().z;
                double maximum_z = minimum_z;
                for (const auto& node : rail_network.nodes()) {
                    minimum_x = std::min(minimum_x, node.x);
                    maximum_x = std::max(maximum_x, node.x);
                    minimum_z = std::min(minimum_z, node.z);
                    maximum_z = std::max(maximum_z, node.z);
                }
                const auto aspect = window.height() == 0U ? 1.0 :
                    static_cast<double>(window.width()) / static_cast<double>(window.height());
                const auto visible_width = std::max(maximum_x - minimum_x,
                    (maximum_z - minimum_z) * aspect);
                camera.center_x = (minimum_x + maximum_x) * 0.5;
                camera.center_y = (minimum_z + maximum_z) * 0.5;
                camera.world_height = graphics::world_height_for_visible_width(
                    std::clamp(visible_width * 1.20, 160.0, 900.0), aspect);
                camera.distance = std::max(80.0, camera.world_height * 1.8);
            }
        }
        enum class ExperienceCourseStage : std::uint8_t {
            Disabled, AwaitWebUi, CameraPanDown, CameraPanUp, CameraZoom,
            OpenPowerCategory, SelectPowerLine, OpenWaterCategory, SelectWaterLine, SelectSewageLine,
            SelectInspection, MoveInspection, ClickInspection, AwaitInspection,
            OpenData, SelectData, CloseData,
            OpenFinance, FinanceMonthly, FinanceTax, FinanceMaintenance,
            FinanceCitizen, FinanceDebt, CloseFinance,
            AwaitNaturalCity, OpenCivicBuild, SelectFire,
            MoveCivic, AwaitCivicPreview, ClickCivic, AwaitCivic,
            OpenTransit, OpenStations, SelectFirstStation, MoveFirstStation,
            AwaitFirstStationPreview, ClickFirstStation, AwaitFirstStation,
            SelectSecondStation, MoveSecondStation, AwaitSecondStationPreview,
            ClickSecondStation, AwaitSecondStation,
            SelectDepot, MoveDepot, AwaitDepotPreview, ClickDepot, AwaitDepot,
            OpenTracks, SelectDoubleTrack, MoveMainTrackStart, ClickMainTrackStart,
            AwaitMainTrackStart, MoveMainTrackEnd, ClickMainTrackEnd, AwaitMainTrack,
            SelectSingleTrack, MoveDepotTrackStart, ClickDepotTrackStart,
            AwaitDepotTrackStart, MoveDepotTrackEnd, ClickDepotTrackEnd,
            AwaitDepotTrack, OpenServices, SelectLocalService, MoveFirstStop,
            ClickFirstStop, MoveSecondStop, ClickSecondStop, AwaitLineReady,
            FinishService, AwaitService, OpenRoutes, OpenRouteDetails,
            OpenRouteEditor, IncreaseTrainsets, IncreaseFare, AwaitTutorialComplete,
            DismissTutorial, FinalSave, Completed,
        };
        const auto experience_course_stage_name = [](ExperienceCourseStage stage) {
            using Stage = ExperienceCourseStage;
            switch (stage) {
            case Stage::Disabled: return "disabled";
            case Stage::AwaitWebUi: return "await-web-ui";
            case Stage::CameraPanDown: return "camera-pan-down";
            case Stage::CameraPanUp: return "camera-pan-up";
            case Stage::CameraZoom: return "camera-zoom";
            case Stage::OpenPowerCategory: return "open-power-category";
            case Stage::SelectPowerLine: return "select-power-line";
            case Stage::OpenWaterCategory: return "open-water-category";
            case Stage::SelectWaterLine: return "select-water-line";
            case Stage::SelectSewageLine: return "select-sewage-line";
            case Stage::SelectInspection: return "select-inspection";
            case Stage::MoveInspection: return "move-inspection";
            case Stage::ClickInspection: return "click-inspection";
            case Stage::AwaitInspection: return "await-inspection";
            case Stage::OpenData: return "open-data";
            case Stage::SelectData: return "select-data";
            case Stage::CloseData: return "close-data";
            case Stage::OpenFinance: return "open-finance";
            case Stage::FinanceMonthly: return "finance-monthly";
            case Stage::FinanceTax: return "finance-tax";
            case Stage::FinanceMaintenance: return "finance-maintenance";
            case Stage::FinanceCitizen: return "finance-citizen";
            case Stage::FinanceDebt: return "finance-debt";
            case Stage::CloseFinance: return "close-finance";
            case Stage::AwaitNaturalCity: return "await-natural-city";
            case Stage::OpenCivicBuild: return "open-civic-build";
            case Stage::SelectFire: return "select-fire";
            case Stage::MoveCivic: return "move-civic";
            case Stage::AwaitCivicPreview: return "await-civic-preview";
            case Stage::ClickCivic: return "click-civic";
            case Stage::AwaitCivic: return "await-civic";
            case Stage::OpenTransit: return "open-transit";
            case Stage::OpenStations: return "open-stations";
            case Stage::SelectFirstStation: return "select-first-station";
            case Stage::MoveFirstStation: return "move-first-station";
            case Stage::AwaitFirstStationPreview: return "await-first-station-preview";
            case Stage::ClickFirstStation: return "click-first-station";
            case Stage::AwaitFirstStation: return "await-first-station";
            case Stage::SelectSecondStation: return "select-second-station";
            case Stage::MoveSecondStation: return "move-second-station";
            case Stage::AwaitSecondStationPreview: return "await-second-station-preview";
            case Stage::ClickSecondStation: return "click-second-station";
            case Stage::AwaitSecondStation: return "await-second-station";
            case Stage::SelectDepot: return "select-depot";
            case Stage::MoveDepot: return "move-depot";
            case Stage::AwaitDepotPreview: return "await-depot-preview";
            case Stage::ClickDepot: return "click-depot";
            case Stage::AwaitDepot: return "await-depot";
            case Stage::OpenTracks: return "open-tracks";
            case Stage::SelectDoubleTrack: return "select-double-track";
            case Stage::MoveMainTrackStart: return "move-main-track-start";
            case Stage::ClickMainTrackStart: return "click-main-track-start";
            case Stage::AwaitMainTrackStart: return "await-main-track-start";
            case Stage::MoveMainTrackEnd: return "move-main-track-end";
            case Stage::ClickMainTrackEnd: return "click-main-track-end";
            case Stage::AwaitMainTrack: return "await-main-track";
            case Stage::SelectSingleTrack: return "select-single-track";
            case Stage::MoveDepotTrackStart: return "move-depot-track-start";
            case Stage::ClickDepotTrackStart: return "click-depot-track-start";
            case Stage::AwaitDepotTrackStart: return "await-depot-track-start";
            case Stage::MoveDepotTrackEnd: return "move-depot-track-end";
            case Stage::ClickDepotTrackEnd: return "click-depot-track-end";
            case Stage::AwaitDepotTrack: return "await-depot-track";
            case Stage::OpenServices: return "open-services";
            case Stage::SelectLocalService: return "select-local-service";
            case Stage::MoveFirstStop: return "move-first-stop";
            case Stage::ClickFirstStop: return "click-first-stop";
            case Stage::MoveSecondStop: return "move-second-stop";
            case Stage::ClickSecondStop: return "click-second-stop";
            case Stage::AwaitLineReady: return "await-line-ready";
            case Stage::FinishService: return "finish-service";
            case Stage::AwaitService: return "await-service";
            case Stage::OpenRoutes: return "open-routes";
            case Stage::OpenRouteDetails: return "open-route-details";
            case Stage::OpenRouteEditor: return "open-route-editor";
            case Stage::IncreaseTrainsets: return "increase-trainsets";
            case Stage::IncreaseFare: return "increase-fare";
            case Stage::AwaitTutorialComplete: return "await-tutorial-complete";
            case Stage::DismissTutorial: return "dismiss-tutorial";
            case Stage::FinalSave: return "final-save";
            case Stage::Completed: return "completed";
            }
            return "unknown";
        };
        struct ExperienceAcceptance {
            bool zones_queued = false;
            bool reloaded = false;
            bool support_road_queued = false;
            bool final_saved = false;
            std::string final_save_id;
            std::uint64_t first_resident_tick = 0U;
            std::uint64_t saved_population = 0U;
            double next_report = 0.0;
            ExperienceCourseStage course_stage = ExperienceCourseStage::Disabled;
            double course_stage_started = 0.0;
            double course_next_action = 0.0;
            double starting_cash = 0.0;
            std::size_t initial_civics = 0U;
            std::size_t initial_stations = 0U;
            std::size_t initial_depots = 0U;
            std::size_t station_edges = 0U;
            std::size_t main_track_edges = 0U;
            std::size_t initial_services = 0U;
            std::uint64_t ui_actions = 0U;
            std::uint64_t world_clicks = 0U;
            std::uint32_t inspection_attempts = 0U;
            transport::RoadWorldPosition origin{};
            transport::RoadWorldPosition inspection_point{};
            transport::RoadWorldPosition civic_cursor{};
            transport::RoadWorldPosition first_station_cursor{};
            transport::RoadWorldPosition second_station_cursor{};
            transport::RoadWorldPosition depot_cursor{};
            transport::RoadWorldPosition main_track_start{};
            transport::RoadWorldPosition main_track_end{};
            transport::RoadWorldPosition depot_track_start{};
            transport::RoadWorldPosition depot_track_end{};
        } experience;
        if (experience_acceptance) {
            if (perf_construction_cycle || arguments.find(L"--perf-paused") != std::wstring::npos ||
                arguments.find(L"--perf-static-scene") != std::wstring::npos)
                throw std::runtime_error("experience acceptance requires a running Standard simulation");
            if (experience_course && terrain_config.fixture != terrain::TerrainFixture::Flat)
                throw std::runtime_error("experience course currently requires flat terrain");
            const auto difficulty = launch_arguments.value(L"--experience-difficulty=");
            if (!difficulty.empty() && difficulty != L"Easy" && difficulty != L"Normal" && difficulty != L"Hard")
                throw std::runtime_error("unknown experience difficulty");
            pending_game_difficulty = difficulty == L"Easy" ? game::Difficulty::Easy :
                difficulty == L"Hard" ? game::Difficulty::Hard : game::Difficulty::Normal;
            pending_tutorial_enabled = true;
            pending_rail_ready_start = false;
            start_new_game();
            camera.world_height = 260.0;
            camera.distance = 468.0;
            const double x = camera.center_x, z = camera.center_y;
            experience.origin = {x, z};
            experience.inspection_point = {x, z};
            experience.civic_cursor = {x - 150.0, z + 198.0};
            experience.first_station_cursor = {x - 70.0, z + 198.0};
            experience.second_station_cursor = {x + 70.0, z + 198.0};
            experience.depot_cursor = {x - 150.0, z + 150.0};
            experience.starting_cash = visual_finance.cash_balance();
            experience.initial_civics = visual_civic.facilities().size();
            experience.initial_stations = rail_network.stations().size();
            experience.initial_depots = rail_network.depots().size();
            experience.initial_services = rail_network.services().size();
            experience.course_stage = experience_course ?
                ExperienceCourseStage::AwaitWebUi : ExperienceCourseStage::Disabled;
            // Only normal player commands: no population/cash/demand overrides,
            // construction shortcuts, or unlocked Sandbox tools.
            ui::BuildRoadCommand road{};
            road.request.points = {{x - 144.0, z}, {x + 144.0, z}};
            player_commands.enqueue(road);
            core::log_format(core::LogLevel::Info,
                "Experience acceptance: Standard start cash={} x={} z={} difficulty={}",
                visual_finance.cash_balance(), x, z, static_cast<unsigned>(pending_game_difficulty));
        }
        #include "engine/app/roads_zones_gate_main.inc"
        if (perf_ui_soak && perf_fixed_speed != 0U) {
            player_ui.speed = perf_fixed_speed == 100U ? ui::SimulationSpeed::Hundred :
                perf_fixed_speed == 10U ? ui::SimulationSpeed::Ten :
                perf_fixed_speed == 2U ? ui::SimulationSpeed::Two :
                ui::SimulationSpeed::One;
        }
        const auto perf_info_argument=launch_arguments.value(L"--perf-info-view=");
        const bool perf_info_requested=!perf_info_argument.empty();
        const bool perf_info_cycle=perf_info_argument==L"cycle";
        std::string perf_info_requested_name="unspecified";
        if(perf_info_requested) {
            perf_info_requested_name.clear();
            for(const auto character:perf_info_argument) {
                if(character>127) throw std::runtime_error("unknown perf-info-view");
                perf_info_requested_name.push_back(static_cast<char>(character));
            }
        }
        if(perf_info_cycle && (!perf_ui_soak || arguments.find(L"--perf-fixed-ui")==std::wstring::npos))
            throw std::runtime_error("perf-info-view=cycle requires perf-ui-soak and perf-fixed-ui");
        PerfInfoView perf_info_target=PerfInfoView::None;
        if (perf_info_requested && !perf_info_cycle) {
            const auto found=std::find(perf_info_names.begin(),perf_info_names.end()-1,perf_info_requested_name);
            if (found==perf_info_names.end()-1) throw std::runtime_error("unknown perf-info-view");
            perf_info_target=static_cast<PerfInfoView>(std::distance(perf_info_names.begin(),found));
        }
        const auto apply_perf_info_view=[&](PerfInfoView view) {
            constexpr std::array controls{ui::UiControlId::InspectTool,ui::UiControlId::DataEconomy,
                ui::UiControlId::DataLandValue,ui::UiControlId::DataPower,ui::UiControlId::DataWater,
                ui::UiControlId::DataSewage,ui::UiControlId::DataAirPollution};
            apply_ui_control(controls[static_cast<std::size_t>(view)]);
            if(view==PerfInfoView::None) {
                // InspectTool clears overlays but ordinarily preserves the last
                // tray category. Diagnostic none uses one canonical city state.
                player_ui.category=ui::BuildCategory::Roads;
                player_ui.active_option=ui::UiControlId::InspectTool;
            }
            perf_info_target=view;
        };
        // Apply before readiness/warmup, including screenshot-only launches.
        if(perf_info_requested) apply_perf_info_view(perf_info_target);
        if (perf_ui_soak) {
            if (arguments.find(L"--perf-road-diagnostics")!=std::wstring::npos) {
                for (const auto& facility:utility_facility_placements)
                    core::log_format(core::LogLevel::Info,
                        "Road diagnostic facility id={} kind={} x={} z={}",facility.id,
                        static_cast<unsigned>(facility.kind),facility.x,facility.z);
                graphics::RoadCorridorRuntimeMap diagnostic_bindings;
                for(const auto& binding:corridor_runtime.bindings())
                    diagnostic_bindings.emplace(binding.segment_id,binding.runtime);
                for (const auto& node:road_source.nodes()) {
                    const auto geometry=graphics::build_road_junction_geometry(road_source,node,
                        &terrain_heightfield,&diagnostic_bindings);
                    double intrusion=0;
                    for(std::size_t i=0;i+2<geometry.mesh.indices.size();i+=3) {
                        const auto& a=geometry.mesh.vertices[geometry.mesh.indices[i]];
                        const auto& b=geometry.mesh.vertices[geometry.mesh.indices[i+1]];
                        const auto& c=geometry.mesh.vertices[geometry.mesh.indices[i+2]];
                        if (!(a.road_flags & graphics::RoadRenderJunction)) continue;
                        for(int u=1;u<8;++u) for(int v=1;v<8-u;++v) {
                            const double x=(a.position[0]*u+b.position[0]*v+c.position[0]*(8-u-v))/8.;
                            const double z=(a.position[2]*u+b.position[2]*v+c.position[2]*(8-u-v))/8.;
                            const double y=(a.position[1]*u+b.position[1]*v+c.position[1]*(8-u-v))/8.;
                            intrusion=std::max(intrusion,static_cast<double>(terrain_heightfield.sample_render_height(x,z))-y);
                        }
                    }
                    core::log_format(core::LogLevel::Info,
                        "Road surface intrusion node={} x={} z={} depth_m={} approaches={}",
                        node.id,node.position.x,node.position.y,intrusion,geometry.approaches.size());
                    for (const auto segment_id:node.connected_segments) {
                        const auto* segment=road_source.find_segment(segment_id);
                        if(segment) {
                            const auto* from=road_source.find_node(segment->from_node);
                            const auto* to=road_source.find_node(segment->to_node);
                            core::log_format(core::LogLevel::Info,
                                "Road diagnostic node={} segment={} from={} to={}",node.id,
                                segment_id,segment->from_node,segment->to_node);
                            if(from && to) for(const auto p:transport::segment_centerline(*segment,from->position,to->position))
                                core::log_format(core::LogLevel::Info,"Road diagnostic segment={} point=({}, {})",segment_id,p.x,p.y);
                        }
                    }
                    for(const auto& a:geometry.approaches)
                        core::log_format(core::LogLevel::Info,"Road diagnostic node={} approach={} angle={} cutback={} cw=({}, {}) ccw=({}, {})",
                            node.id,a.segment_id,a.angle,a.cutback.distance,a.cutback.clockwise_edge.x,a.cutback.clockwise_edge.y,
                            a.cutback.counter_clockwise_edge.x,a.cutback.counter_clockwise_edge.y);
                    for(const auto p:geometry.footprint)
                        core::log_format(core::LogLevel::Info,"Road diagnostic node={} footprint=({}, {})",node.id,p.x,p.y);
                }
                graphics::RoadNodeRenderCache diagnostic_nodes;
                diagnostic_nodes.set_terrain(&terrain_heightfield);
                diagnostic_nodes.set_corridor_bindings(corridor_runtime.bindings());
                diagnostic_nodes.mark_all_dirty(road_source);
                (void)diagnostic_nodes.rebuild(road_source);
                for(const auto& segment:road_source.segments()) {
                    const auto binding=diagnostic_bindings.find(segment.id);
                    const auto mesh=graphics::build_road_segment_mesh(road_source,segment,nullptr,
                        &terrain_heightfield,binding==diagnostic_bindings.end()?nullptr:binding->second,
                        graphics::CorridorRenderLod::Near,diagnostic_nodes.find_segment_cutbacks(segment.id));
                    double intrusion=0;
                    for(std::size_t i=0;i+2<mesh.indices.size();i+=3) {
                        const auto& a=mesh.vertices[mesh.indices[i]];
                        const auto& b=mesh.vertices[mesh.indices[i+1]];
                        const auto& c=mesh.vertices[mesh.indices[i+2]];
                        if ((a.road_flags & graphics::RoadRenderCorridorBand)==0) continue;
                        const double x=(a.position[0]+b.position[0]+c.position[0])/3.;
                        const double z=(a.position[2]+b.position[2]+c.position[2])/3.;
                        const double y=(a.position[1]+b.position[1]+c.position[1])/3.;
                        intrusion=std::max(intrusion,static_cast<double>(terrain_heightfield.sample_render_height(x,z))-y);
                    }
                    if(intrusion>.01) core::log_format(core::LogLevel::Info,
                        "Road segment intrusion id={} from={} to={} depth_m={} mode={}",segment.id,
                        segment.from_node,segment.to_node,intrusion,static_cast<unsigned>(segment.elevation_mode));
                }
            }
        }
        enum class ConstructionAcceptanceStage : std::uint8_t {
            Disabled,
            AwaitWebUi,
            OpenRoads,
            SelectLocalRoad,
            ExerciseRoadFields,
            MoveRoadStart,
            ClickRoadStart,
            AwaitRoadStart,
            MoveRoadEnd,
            ClickRoadEnd,
            AwaitRoadBuilt,
            OpenZones,
            SelectResidentialCategory,
            SelectResidentialZone,
            ExerciseZoneFields,
            MoveZone,
            AwaitZoningGrid,
            ClickZone,
            AwaitZoneBuilt,
            OpenBuild,
            SelectFireStation,
            MoveCivic,
            AwaitCivicPreview,
            ClickCivic,
            AwaitCivicBuilt,
            OpenTransit,
            SelectTransitFeature,
            SelectStationCategory,
            SelectLocalStation,
            MoveStation,
            AwaitStationPreview,
            ClickStation,
            AwaitStationBuilt,
            UnfoldTrackTray,
            SelectTrackCategory,
            SelectSingleTrack,
            MoveTrackStart,
            ClickTrackStart,
            AwaitTrackStart,
            MoveTrackEnd,
            ClickTrackEnd,
            AwaitTrackBuilt,
            OpenDemolish,
            SelectUniversalDemolish,
            MoveTrackRemoval,
            ClickTrackRemoval,
            AwaitTrackRemoved,
            MoveStationRemoval,
            ClickStationRemoval,
            AwaitStationRemoved,
            MoveCivicRemoval,
            ClickCivicRemoval,
            AwaitCivicRemoved,
            RemoveNextZone,
            AwaitZoneRemoved,
            MoveRoadRemoval,
            ClickRoadRemoval,
            AwaitRoadRemoved,
            OpenDemolitionStatus,
            UndoRoadRemoval,
            AwaitRoadUndo,
            ReleaseRoadRedo,
            AwaitRoadRedo,
            RequestSave,
            AwaitSave,
            ReloadSave,
            Completed,
        };
        const auto construction_stage_name = [](ConstructionAcceptanceStage stage) {
            using Stage = ConstructionAcceptanceStage;
            switch (stage) {
            case Stage::Disabled: return "disabled";
            case Stage::AwaitWebUi: return "await-web-ui";
            case Stage::OpenRoads: return "open-roads";
            case Stage::SelectLocalRoad: return "select-local-road";
            case Stage::ExerciseRoadFields: return "exercise-road-fields";
            case Stage::MoveRoadStart: return "move-road-start";
            case Stage::ClickRoadStart: return "click-road-start";
            case Stage::AwaitRoadStart: return "await-road-start";
            case Stage::MoveRoadEnd: return "move-road-end";
            case Stage::ClickRoadEnd: return "click-road-end";
            case Stage::AwaitRoadBuilt: return "await-road-built";
            case Stage::OpenZones: return "open-zones";
            case Stage::SelectResidentialCategory: return "select-residential-category";
            case Stage::SelectResidentialZone: return "select-residential-zone";
            case Stage::ExerciseZoneFields: return "exercise-zone-fields";
            case Stage::MoveZone: return "move-zone";
            case Stage::AwaitZoningGrid: return "await-zoning-grid";
            case Stage::ClickZone: return "click-zone";
            case Stage::AwaitZoneBuilt: return "await-zone-built";
            case Stage::OpenBuild: return "open-build";
            case Stage::SelectFireStation: return "select-fire-station";
            case Stage::MoveCivic: return "move-civic";
            case Stage::AwaitCivicPreview: return "await-civic-preview";
            case Stage::ClickCivic: return "click-civic";
            case Stage::AwaitCivicBuilt: return "await-civic-built";
            case Stage::OpenTransit: return "open-transit";
            case Stage::SelectTransitFeature: return "select-transit-feature";
            case Stage::SelectStationCategory: return "select-station-category";
            case Stage::SelectLocalStation: return "select-local-station";
            case Stage::MoveStation: return "move-station";
            case Stage::AwaitStationPreview: return "await-station-preview";
            case Stage::ClickStation: return "click-station";
            case Stage::AwaitStationBuilt: return "await-station-built";
            case Stage::UnfoldTrackTray: return "unfold-track-tray";
            case Stage::SelectTrackCategory: return "select-track-category";
            case Stage::SelectSingleTrack: return "select-single-track";
            case Stage::MoveTrackStart: return "move-track-start";
            case Stage::ClickTrackStart: return "click-track-start";
            case Stage::AwaitTrackStart: return "await-track-start";
            case Stage::MoveTrackEnd: return "move-track-end";
            case Stage::ClickTrackEnd: return "click-track-end";
            case Stage::AwaitTrackBuilt: return "await-track-built";
            case Stage::OpenDemolish: return "open-demolish";
            case Stage::SelectUniversalDemolish: return "select-universal-demolish";
            case Stage::MoveTrackRemoval: return "move-track-removal";
            case Stage::ClickTrackRemoval: return "click-track-removal";
            case Stage::AwaitTrackRemoved: return "await-track-removed";
            case Stage::MoveStationRemoval: return "move-station-removal";
            case Stage::ClickStationRemoval: return "click-station-removal";
            case Stage::AwaitStationRemoved: return "await-station-removed";
            case Stage::MoveCivicRemoval: return "move-civic-removal";
            case Stage::ClickCivicRemoval: return "click-civic-removal";
            case Stage::AwaitCivicRemoved: return "await-civic-removed";
            case Stage::RemoveNextZone: return "remove-next-zone";
            case Stage::AwaitZoneRemoved: return "await-zone-removed";
            case Stage::MoveRoadRemoval: return "move-road-removal";
            case Stage::ClickRoadRemoval: return "click-road-removal";
            case Stage::AwaitRoadRemoved: return "await-road-removed";
            case Stage::OpenDemolitionStatus: return "open-demolition-status";
            case Stage::UndoRoadRemoval: return "undo-road-removal";
            case Stage::AwaitRoadUndo: return "await-road-undo";
            case Stage::ReleaseRoadRedo: return "release-road-redo";
            case Stage::AwaitRoadRedo: return "await-road-redo";
            case Stage::RequestSave: return "request-save";
            case Stage::AwaitSave: return "await-save";
            case Stage::ReloadSave: return "reload-save";
            case Stage::Completed: return "completed";
            }
            return "unknown";
        };
        struct ConstructionAcceptanceState {
            ConstructionAcceptanceStage stage = ConstructionAcceptanceStage::Disabled;
            double stage_started = 0.0;
            double next_action = 0.0;
            ui::SimulationSpeed resume_speed = ui::SimulationSpeed::One;
            transport::RoadWorldPosition road_start{};
            transport::RoadWorldPosition road_end{};
            transport::RoadWorldPosition zone_point{};
            transport::RoadWorldPosition civic_cursor{};
            transport::RoadWorldPosition civic_position{};
            transport::RoadWorldPosition station_cursor{};
            transport::RoadWorldPosition station_position{};
            transport::RoadWorldPosition track_start{};
            transport::RoadWorldPosition track_end{};
            std::size_t initial_roads = 0U;
            std::size_t initial_zones = 0U;
            std::size_t initial_civics = 0U;
            std::size_t initial_stations = 0U;
            std::size_t initial_rail_edges = 0U;
            std::size_t station_rail_edges = 0U;
            std::size_t pending_zone_count = 0U;
            std::uint64_t initial_zone_serial = 0U;
            double demolition_cash = 0.0;
            bool history_roundtrip = false;
            std::uint64_t autosave_successes_before = 0U;
            std::uint64_t saved_authoritative_hash = 0U;
            std::uint64_t reloaded_authoritative_hash = 0U;
            std::uint64_t ui_clicks = 0U;
            std::uint64_t world_clicks = 0U;
            std::uint64_t zones_removed = 0U;
            std::uint64_t road_segments_added = 0U;
            std::uint64_t rail_edges_added = 0U;
            unsigned parameter_step = 0U;
            unsigned parameter_checks = 0U;
            bool road_built = false;
            bool zone_built = false;
            bool civic_built = false;
            bool station_built = false;
            bool track_built = false;
            bool save_reloaded = false;
        } construction_acceptance;
        if (perf_construction_cycle) {
            construction_acceptance.stage = ConstructionAcceptanceStage::AwaitWebUi;
            construction_acceptance.resume_speed = player_ui.speed;
            construction_acceptance.initial_roads = road_source.segments().size();
            construction_acceptance.initial_zones = zoning.designations().size();
            construction_acceptance.initial_civics = visual_civic.facilities().size();
            construction_acceptance.initial_stations = rail_network.stations().size();
            construction_acceptance.initial_rail_edges = rail_network.edges().size();
            for (const auto& designation : zoning.designations())
                construction_acceptance.initial_zone_serial = std::max(
                    construction_acceptance.initial_zone_serial, designation.id);
            const double city_extent = playable_city_blueprint ?
                static_cast<double>(playable_city_blueprint->config.blocks_x) *
                    playable_city_blueprint->config.block_spacing : 768.0;
            const double start_x = std::max(64.0, city_extent * 0.25);
            constexpr double road_z = -96.0;
            construction_acceptance.road_start = {start_x, road_z};
            construction_acceptance.road_end = {start_x + 260.0, road_z};
            construction_acceptance.zone_point = {start_x + 18.0, road_z - 10.0};
            construction_acceptance.civic_cursor = {start_x + 62.0, road_z - 10.0};
            construction_acceptance.station_cursor = {start_x + 174.0, road_z - 10.0};
            construction_acceptance.track_start = {start_x + 124.0, road_z - 62.0};
            construction_acceptance.track_end = {start_x + 214.0, road_z - 62.0};
            player_ui.speed = ui::SimulationSpeed::Paused;
            core::log_format(core::LogLevel::Info,
                "Construction acceptance unlocks: civic={} rail={} mode={}",
                game_session.is_unlocked(game::UnlockId::CivicServices),
                game_session.is_unlocked(game::UnlockId::Rail),
                static_cast<unsigned>(game_session.rules().mode));
        }
        std::ofstream soak_telemetry;
        double soak_next_sample = 0, soak_next_action = 0, soak_next_save = 30;
        unsigned soak_action = 0, soak_save_count = 0, soak_save_failures = 0;
        double soak_last_save_ms = 0;
        [[maybe_unused]] bool soak_ui_captured = false;
        // Only the explicit normal-wind diagnostic fixture pins an elevated
        // target. Ordinary performance/product cameras retain terrain following.
        std::optional<double> wind_hdr_fixture_target_height;
        if (perf_ui_soak) {
            const auto camera_argument = [&](const wchar_t* name, double& destination) {
                const auto value = launch_arguments.value(name);
                if (value.empty()) return false;
                destination = std::stod(value);
                if (!std::isfinite(destination)) throw std::runtime_error("nonfinite performance camera pose");
                return true;
            };
            (void)camera_argument(L"--perf-camera-x=", camera.center_x);
            (void)camera_argument(L"--perf-camera-z=", camera.center_y);
            if (camera_argument(L"--perf-camera-target-height=", camera.target_height) &&
                !wind_hdr_normal_fixture.empty())
                wind_hdr_fixture_target_height = camera.target_height;
            const bool perf_lake_center_camera = arguments.find(L"--perf-lake-center-camera") != std::wstring::npos;
            const bool perf_confluence_camera = arguments.find(L"--perf-confluence-camera") != std::wstring::npos;
            if (arguments.find(L"--perf-shore-camera") != std::wstring::npos ||
                perf_lake_center_camera || perf_confluence_camera) {
                const auto lakes = terrain_heightfield.authored_lakes();
                const auto rivers = terrain_heightfield.authored_river_centerline();
                const auto waterways = perf_confluence_camera ?
                    terrain_heightfield.authored_waterways() :
                    std::vector<terrain::TerrainAuthoredWaterway>{};
                const auto confluence = std::min_element(waterways.begin(), waterways.end(),
                    [](const auto& a, const auto& b) {
                        const auto distance = [](const auto& waterway) {
                            if (waterway.main_channel || waterway.centerline.empty())
                                return std::numeric_limits<double>::infinity();
                            const auto& end = waterway.centerline.back();
                            return std::hypot(end.world_x, end.world_z);
                        };
                        return distance(a) < distance(b);
                    });
                if (perf_confluence_camera && confluence != waterways.end() &&
                    !confluence->main_channel && !confluence->centerline.empty()) {
                    const auto& end = confluence->centerline.back();
                    camera.center_x = end.world_x;
                    camera.center_y = end.world_z;
                } else if (!lakes.empty()) {
                    const auto& lake = lakes.front();
                    camera.center_x = lake.world_x - std::sin(lake.rotation) * lake.minor_radius;
                    camera.center_y = lake.world_z + std::cos(lake.rotation) * lake.minor_radius;
                    if (perf_lake_center_camera) {
                        camera.center_x = lake.world_x;
                        camera.center_y = lake.world_z;
                    }
                } else if (!rivers.empty()) {
                    const auto at = std::min_element(rivers.begin(), rivers.end(), [](const auto& a, const auto& b) {
                        return std::hypot(a.world_x, a.world_z) < std::hypot(b.world_x, b.world_z);
                    });
                    camera.center_x = at->world_x;
                    camera.center_y = at->world_z;
                }
                camera.target_height = terrain_heightfield.sample_render_height(camera.center_x, camera.center_y);
                if (perf_lake_center_camera && !lakes.empty())
                    camera.target_height = lakes.front().water_surface + 35.0;
                core::log_format(core::LogLevel::Info,"Shore camera: x={} z={} ground={}",
                    camera.center_x,camera.center_y,camera.target_height);
            }
            (void)camera_argument(L"--perf-camera-yaw=", camera.yaw);
            if (camera_argument(L"--perf-camera-pitch=", camera.pitch)) camera.allow_horizon = true;
            if (camera_argument(L"--perf-camera-fov=", camera.vertical_fov)) camera.allow_horizon = true;
            if (const auto value = launch_arguments.value(L"--perf-camera-height="); !value.empty()) {
                camera.world_height = std::stod(value);
                if (!std::isfinite(camera.world_height) || camera.world_height < 2 ||
                    camera.world_height > camera_maximum_world_height())
                    throw std::runtime_error("perf-camera-height is outside this map's zoom range");
                graphics::sanitize_camera(camera, 2.0, camera_maximum_world_height());
            }
            if (arguments.find(L"--perf-camera-max-zoom") != std::wstring::npos) {
                camera.world_height = camera_maximum_world_height();
                graphics::sanitize_camera(camera, 2.0, camera_maximum_world_height());
            }
        }
        struct FrameTimer {
            HANDLE handle = nullptr;
            ~FrameTimer() { if (handle) CloseHandle(handle); }
        } frame_timer;
        const bool perf_cap_60 = perf_ui_soak && arguments.find(L"--perf-cap-60") != std::wstring::npos;
        // Windows' ordinary sleep_until can oversleep a sub-millisecond
        // remainder by a full scheduler quantum. After Present has already
        // consumed nearly 16 ms this turns a nominal 60 FPS cap into ~32 FPS.
        // Use the same high-resolution waitable timer in normal play that the
        // capped performance acceptance path uses.
        frame_timer.handle = CreateWaitableTimerExW(
            nullptr, nullptr, 0x00000002, TIMER_ALL_ACCESS);
        if (!frame_timer.handle && perf_cap_60)
            throw std::runtime_error("high resolution frame timer unavailable");
        const bool perf_still_camera = perf_ui_soak && (mv_path.has_value() || arguments.find(L"--perf-still-camera") != std::wstring::npos);
        const bool perf_time_based_camera = launch_arguments.has_exact_flag(L"--perf-time-based-camera");
        const bool perf_time_based_zoom = launch_arguments.has_exact_flag(L"--perf-time-based-zoom");
        if (perf_time_based_zoom && (!perf_ui_soak || perf_scenario != L"static" || !perf_still_camera ||
            perf_time_based_camera || launch_arguments.has_exact_flag(L"--perf-zoom-sweep") ||
            launch_arguments.has_exact_flag(L"--perf-pitch-sweep") || launch_arguments.has_exact_flag(L"--perf-wide-pan") ||
            launch_arguments.has_exact_flag(L"--perf-city-loop") || launch_arguments.has_exact_flag(L"--perf-lod-sequence")))
            throw std::runtime_error("perf-time-based-zoom requires perf-ui-soak static and perf-still-camera without other camera modes");
        if (perf_time_based_camera && (!perf_ui_soak || perf_scenario != L"pan" || perf_still_camera ||
            launch_arguments.has_exact_flag(L"--perf-static-scene") || launch_arguments.has_exact_flag(L"--perf-wide-pan") ||
            launch_arguments.has_exact_flag(L"--perf-city-loop") || launch_arguments.has_exact_flag(L"--perf-pitch-sweep") ||
            launch_arguments.has_exact_flag(L"--perf-zoom-sweep")))
            throw std::runtime_error("perf-time-based-camera requires perf-ui-soak pan without other camera modes");
        std::optional<std::chrono::steady_clock::time_point> perf_time_pan_started;
        std::optional<std::chrono::steady_clock::time_point> perf_time_zoom_started;
        double perf_time_pan_origin_x = 0.0;
        const bool perf_pointer_sweep = perf_ui_soak && arguments.find(L"--perf-pointer-sweep") != std::wstring::npos;
        bool perf_pointer_sweep_started = false;
        const bool vegetation_stop_probe = perf_ui_soak &&
            arguments.find(L"--perf-vegetation-stop-probe") != std::wstring::npos;
        const bool vegetation_stop_capture = vegetation_stop_probe &&
            arguments.find(L"--perf-vegetation-stop-capture") != std::wstring::npos;
        const bool perf_require_ready_scene = perf_ui_soak &&
            (mv_path.has_value() || arguments.find(L"--perf-require-ready-scene") != std::wstring::npos ||
                perf_building_lifecycle_test || vegetation_stop_probe || !perf_build_script_path.empty());
        const bool perf_require_ready_building_details = mv_path.has_value() || launch_arguments.has_exact_flag(L"--perf-require-ready-building-details");
        if (perf_require_ready_building_details && (!perf_ui_soak || !perf_require_ready_scene))
            throw std::runtime_error("perf-require-ready-building-details requires perf-ui-soak and perf-require-ready-scene");
        struct PerfDetailSnapshot { std::size_t ready = 0, wanted = 0; bool worker_idle = false; };
        PerfDetailSnapshot perf_ready_detail, perf_capture_detail;
        std::optional<std::uint64_t> perf_ready_scene_frame;
        struct BuildingLifecycleProbe {
            struct Site {
                building::ParcelReference parcel{};
                building::BuildingReference building{};
                unsigned progress_step = 0U;
                bool progressed = false;
                bool completed = false;
            };
            std::array<Site, 6U> sites{};
            std::ofstream events;
            std::chrono::steady_clock::time_point waiting_since = std::chrono::steady_clock::now();
            double started_seconds = 0.0;
            double completed_seconds = 0.0;
            double frame_max_ms = 0.0;
            double projection_max_ms = 0.0;
            double rebuild_max_ms = 0.0;
            unsigned waves = 0U;
            unsigned starts = 0U;
            unsigned progressed = 0U;
            unsigned completions = 0U;
            bool started = false;
            bool completed = false;
        } building_lifecycle_probe;
        const bool terrain_transition_probe = perf_ui_soak &&
            arguments.find(L"--terrain-transition-probe") != std::wstring::npos;
        if (terrain_transition_probe &&
            (arguments.find(L"--g0-scene-sequence") != std::wstring::npos ||
             arguments.find(L"--perf-zoom-sweep") != std::wstring::npos ||
             arguments.find(L"--perf-pitch-sweep") != std::wstring::npos))
            throw std::runtime_error(
                "terrain-transition-probe owns camera motion and capture cadence");
        const bool perf_wide_pan = perf_ui_soak && arguments.find(L"--perf-wide-pan") != std::wstring::npos;
        double perf_pan_speed = 60.0;
        if (const auto value = launch_arguments.value(L"--perf-pan-speed="); !value.empty()) {
            perf_pan_speed = std::stod(value);
            if (!std::isfinite(perf_pan_speed) || perf_pan_speed < 1.0 || perf_pan_speed > 10000.0)
                throw std::runtime_error("perf-pan-speed must be between 1 and 10000");
        }
        const bool perf_static_scene = perf_ui_soak && arguments.find(L"--perf-static-scene") != std::wstring::npos;
        const bool perf_paused = perf_static_scene ||
            (perf_ui_soak && arguments.find(L"--perf-paused") != std::wstring::npos);
        const bool perf_fixed_ui = perf_ui_soak && (mv_path.has_value() || arguments.find(L"--perf-fixed-ui") != std::wstring::npos);
        const auto soak_camera_origin = camera;
        if (perf_ui_soak) {
            std::filesystem::create_directories(perf_capture_path.parent_path());
            soak_telemetry.open(perf_capture_path.string() + ".telemetry.csv");
            soak_telemetry << "seconds,tick,speed,population,working_set,private_bytes,local_vram,autosaves,save_failures,last_save_ms,save_capture_ms,save_write_ms,save_in_flight,save_requests,web_ready,screen,road_actor_publications,road_actor_completed,road_actor_tick,road_lod_active\n";
            if (perf_building_lifecycle_test) {
                building_lifecycle_probe.events.open(perf_capture_path.string() + ".building-lifecycle.csv");
                if (!building_lifecycle_probe.events)
                    throw std::runtime_error("could not open building lifecycle event evidence");
                building_lifecycle_probe.events <<
                    "event,seconds,rendered_frame,tick,wave,parcel_id,building_id,progress_step,previous_frame_ms,previous_projection_ms,previous_rebuild_ms\n";
            }
            if (terrain_transition_probe) {
                terrain_transition_csv.open(perf_capture_path.string() + ".transition.csv");
                terrain_transition_csv <<
                    "capture,probe_frame,rendered_frame,phase,x,z,height,overview_hash,resident_pages,pending_pages\n";
            }
            if (vegetation_stop_probe) {
                vegetation_stop_csv.open(perf_capture_path.string() + ".vegetation-stop.csv");
                vegetation_stop_csv <<
                    "probe_frame,rendered_frame,phase,x,z,target_height,camera_constraint_ms,visible_instances,resident_instances,pending_tiles,scene_installs,worker_running,worker_queued,worker_completed\n";
            }
        }
        struct CabSoakDiagnostics {
            std::uint64_t pose_updates = 0U;
            std::uint64_t lost_pose_ticks = 0U;
            std::uint64_t teleport_count = 0U;
            std::uint64_t instant_reversal_count = 0U;
            double maximum_pose_step_metres = 0.0;
            double maximum_heading_step_degrees = 0.0;
        } cab_soak_diagnostics;
        constexpr double fixed_simulation_tick_seconds = 1.0 / 20.0;
        std::size_t perf_terrain_edit_count = 0U;
        std::size_t perf_terrain_max_changed_pages = 0U;
        std::size_t perf_terrain_changed_samples = 0U;
        std::ofstream native_glass_csv;
        std::ofstream native_glass_multi_csv;
        struct NativeGlassBenchmarkContext {
            std::uint64_t tick = 0U;
            double render_cpu_ms = 0.0, loop_prefix_cpu_ms = 0.0;
            bool ready = false, dom_fresh = false;
            std::uint64_t road_hash = 0U, parcel_hash = 0U, terrain_hash = 0U;
            std::array<float,11> toolbar{};
            double smoke_clock = 0.0, crossing_clock = 0.0;
            std::uint64_t actor_hash = 0U, actor_count = 0U;
            bool actor_observed = false;
            std::string multi_proof,dom_snapshot;
            std::uint64_t epoch=0,dom_serial=0,nonce=0;
            std::int64_t submitted_observed_steady_ns=0;
        };
        std::unordered_map<std::uint64_t,NativeGlassBenchmarkContext> native_glass_context;
        std::uint64_t native_glass_actor_hash = 0U, native_glass_actor_count = 0U;
        bool native_glass_actor_observed = false;
        const auto native_glass_record_actor_instances = [&](const graphics::RoadActorInstanceScene& scene) {
            if (!native_glass_benchmark) return;
            std::uint64_t hash = 1469598103934665603ULL;
            const auto mix = [&](std::uint64_t value) { hash ^= value; hash *= 1099511628211ULL; };
            const auto mix_float = [&](float value) { std::uint32_t bits = 0U; std::memcpy(&bits,&value,sizeof(bits)); mix(bits); };
            mix(scene.actor_count); mix(scene.groups.size());
            for (const auto& group : scene.groups) {
                mix(group.template_key); mix(group.instances.size());
                for (const auto& actor : group.instances) {
                    mix(actor.stable_id); mix(actor.origin_segment); mix(actor.current_segment); mix(actor.destination_segment);
                    mix_float(actor.speed_kmh);
                    for (auto value : actor.position) mix_float(value);
                    mix_float(actor.yaw);
                    for (auto value : actor.previous_position) mix_float(value);
                    mix_float(actor.previous_yaw);
                    for (auto value : actor.tint) mix_float(value);
                    mix(actor.gait_phases);
                }
            }
            native_glass_actor_hash = hash; native_glass_actor_count = scene.actor_count; native_glass_actor_observed = true;
        };
        std::uint64_t native_glass_measure_begin = 0U, native_glass_measure_end = 0U;
        std::uint64_t native_glass_measure_rows = 0U, native_glass_invalid_rows = 0U;
        const auto native_glass_initial_tick = utility_tick;
        auto native_glass_benchmark_started = std::chrono::steady_clock::now();
        bool native_glass_benchmark_done = false;
        if (native_glass_benchmark) {
            native_glass_csv.open(native_glass_benchmark_path,std::ios::out|std::ios::trunc);
            if (!native_glass_csv) throw std::runtime_error("could not open new native glass benchmark CSV");
            const std::filesystem::path multi_path=native_glass_benchmark_path.string()+".surfaces.jsonl";
            if(std::filesystem::exists(multi_path)) throw std::runtime_error("new all-UI benchmark evidence path already exists");
            native_glass_multi_csv.open(multi_path,std::ios::out|std::ios::trunc);
            if(!native_glass_multi_csv) throw std::runtime_error("could not open all-UI benchmark evidence");
            native_glass_multi_csv<<std::setprecision(17);
            native_glass_csv << std::setprecision(17);
            native_glass_csv << "phase,ordinal,source_serial,submitted_fence,observed_completed_fence,timestamp_frequency,valid,requested,issued,capture_requested,deterministic_capture,width,height,quality,present_interval,present_flags,toolbar_serial,tick,scene_ready,dom_fresh,road_hash,parcel_hash,terrain_hash,native_render_cpu_ms,loop_prefix_cpu_ms,native_frame_gpu_ms,tone_map_ms,glass_ms,tone_and_glass_ms,budget_target_ms,budget_tier,budget_detail,budget_material,budget_post,budget_shadow_cascades,budget_ema_ms,budget_measured,draw_calls,triangles,post_history,camera_center_x,camera_center_z,camera_target_height,camera_world_height,camera_distance,camera_yaw,camera_pitch,camera_fov,camera_projection";
            native_glass_csv << ",animation_clock,smoke_clock,junction_clock,crossing_clock,road_visual_delta,road_actor_hash,road_actor_count,road_actor_observed,rail_interpolation";
            for(unsigned i=0;i<11U;++i) native_glass_csv << ",toolbar_" << i;
            for(unsigned i=0;i<20U;++i) native_glass_csv << ",camera_cb_" << i;
            for(unsigned i=0;i<18U;++i) native_glass_csv << ",timestamp_" << i;
            native_glass_csv << '\n';
            player_ui.speed = ui::SimulationSpeed::Paused;
        }
        auto last_frame_time = std::chrono::steady_clock::now();
        double smoothed_frame_seconds = 1.0 / 60.0;
        auto last_ui_build_time = std::chrono::steady_clock::time_point::min();
#if defined(METROPLEX_WEB_UI_AVAILABLE)
        unsigned facility_test_stage = 0U, facility_test_case = 0U;
        bool facility_test_category_primed = false;
        double props_test_x=0, props_test_z=0, props_test_rotation=0;
        std::size_t props_test_count=0, props_test_row_count=0;
        [[maybe_unused]] std::uint32_t facility_test_frame = 0U;
        [[maybe_unused]] std::uint64_t facility_test_build = 0U;
        auto facility_test_next = std::chrono::steady_clock::now();
        [[maybe_unused]] const auto facility_test_start = facility_test_next;
#endif
#if defined(METROPLEX_WEB_UI_AVAILABLE)
        auto last_web_ui_snapshot = std::chrono::steady_clock::time_point::min();
        std::array<double, 19> last_marker_camera{};
        bool marker_camera_valid = false;
        std::uint64_t web_save_catalog_revision_sent = 0U;
        std::optional<std::array<double,6>> web_construction_catalog_key;
        std::string cached_web_direct_catalog, cached_web_construction_catalog;
        std::uint64_t web_construction_catalog_revision=0, web_construction_catalog_sent=0;
        std::uint64_t web_snapshot_bridge_generation=0;
        std::uint64_t web_snapshot_full_bytes=0, web_snapshot_posted_bytes=0;
        std::uint64_t web_snapshot_full_posts=0, web_snapshot_delta_posts=0;
        app::SnapshotTransportCache web_snapshot_transport;
        std::string web_direct_selection_sent;

        enum class UiScreenshotStage : std::uint8_t {
            Idle,
            AwaitingUi,
            AwaitingCityFrame,
            AwaitingUiPreview,
            NativeGlassAwaitingPreview,
            NativeGlassAwaitingCityFrame
        };
        UiScreenshotStage ui_screenshot_stage = ui_screenshot_path.empty() ?
            UiScreenshotStage::Idle : UiScreenshotStage::AwaitingUi;
        std::filesystem::path ui_screenshot_output = ui_screenshot_path;
        std::filesystem::path ui_screenshot_city_frame;
        std::filesystem::path ui_screenshot_ui_preview;
        const bool ui_screenshot_exit_when_complete = !ui_screenshot_path.empty();
        std::uint32_t ui_screenshot_ready_frames = 0U;
        auto ui_screenshot_armed_at = std::chrono::steady_clock::now();
        bool ui_screenshot_scene_wait_completed = false;
        graphics::dx12::NativeGlassToolbar native_glass_preview_toolbar{};
        std::uint64_t native_glass_preview_epoch=0U, native_glass_preview_dom_serial=0U;
        UINT native_glass_preview_dpi=0U;
        std::int64_t native_glass_preview_requested_unix_ms=0;
        bool native_glass_fallback_requested=false, native_glass_fallback_completed=false;
        std::uint64_t native_glass_fallback_request_source=0U;
        std::int64_t native_glass_fallback_request_unix_ms=0;
        auto native_glass_fallback_started=std::chrono::steady_clock::time_point::min();
        std::ofstream native_glass_evidence;
        if (native_glass_capture_diagnostic) {
            native_glass_evidence.open(native_glass_evidence_path,std::ios::out|std::ios::trunc);
            if (!native_glass_evidence) throw std::runtime_error("could not open native glass evidence");
            native_glass_evidence << std::setprecision(17);
        }
        const auto native_glass_proof_json = [&](const auto& proof) {
            const auto& t=proof.toolbar;
            std::ostringstream out; out << std::setprecision(17);
            out << "{\"source_serial\":" << proof.source_serial << ",\"submitted_fence\":" << proof.submitted_fence
                << ",\"observed_completed_fence\":" << proof.observed_completed_fence
                << ",\"submitted\":" << (proof.submitted?"true":"false") << ",\"completed\":" << (proof.completed?"true":"false")
                << ",\"mode\":" << static_cast<unsigned>(proof.mode) << ",\"width\":" << proof.width << ",\"height\":" << proof.height << ",\"toolbar_serial\":" << t.serial
                << ",\"viewport_width\":" << t.viewport_width << ",\"viewport_height\":" << t.viewport_height
                << ",\"rect\":[" << t.x << ',' << t.y << ',' << t.width << ',' << t.height << ',' << t.radius
                << "],\"clip\":[" << t.clip_left << ',' << t.clip_top << ',' << t.clip_right << ',' << t.clip_bottom
                << "],\"hover\":" << t.hover << ",\"pressed\":" << t.pressed
                << ",\"age_ms\":" << (std::isfinite(proof.age_ms)?proof.age_ms:-1.0) << '}';
            return out.str();
        };
        const auto native_glass_capture_identity_unchanged = [&] {
            return (!native_glass_surfaces_enabled || native_glass_snapshot_json(native_glass_snapshot)==native_glass_snapshot_json(native_glass_preview_snapshot)) &&
                native_glass_epoch==native_glass_preview_epoch &&
                window.width()==native_glass_preview_toolbar.viewport_width && window.height()==native_glass_preview_toolbar.viewport_height &&
                GetDpiForWindow(window.native_handle())==native_glass_preview_dpi && web_ui.ready() && web_ui.visible() &&
                (!native_glass_toolbar_opt_in || (native_glass_dom_serial==native_glass_preview_dom_serial &&
                    native_glass_toolbar.serial==native_glass_preview_toolbar.serial &&
                    native_glass_toolbar.enabled==native_glass_preview_toolbar.enabled));
        };
        const auto native_glass_capture_toolbar_matches = [&](const auto& captured) {
            const auto& expected=native_glass_preview_toolbar;
            return captured.enabled==expected.enabled && captured.serial==expected.serial &&
                captured.viewport_width==expected.viewport_width && captured.viewport_height==expected.viewport_height &&
                captured.x==expected.x && captured.y==expected.y && captured.width==expected.width && captured.height==expected.height &&
                captured.radius==expected.radius && captured.clip_left==expected.clip_left && captured.clip_top==expected.clip_top &&
                captured.clip_right==expected.clip_right && captured.clip_bottom==expected.clip_bottom &&
                captured.hover==expected.hover && captured.pressed==expected.pressed;
        };
        const auto native_glass_capture_current_fresh = [&] {
            return !native_glass_toolbar_opt_in ||
                (native_glass_received_at!=std::chrono::steady_clock::time_point::min() &&
                 std::chrono::steady_clock::now()-native_glass_received_at<=std::chrono::milliseconds{300});
        };
#endif
        double simulation_accumulator = 0.0;
        game::TrainRenderInterpolation train_render_interpolation{};
        // Wheel input adds log-space velocity. Integrating the decaying
        // velocity preserves the exact requested zoom distance while turning
        // a wheel notch into a short camera motion instead of a visible jump.
        double camera_zoom_velocity = 0.0;
        double last_simulation_ms = 0.0;
        struct SimulationFrameDiagnostics {
            std::array<double, 14> inner_ms{};
            std::array<double, 8> goods_profile_ms{};
            std::array<double, 3> transport_profile_ms{};
            std::uint64_t first_tick = 0U;
            std::uint64_t last_tick = 0U;
            bool thread_cpu_sampled = false;
            double thread_cpu_ms = 0.0;
            double rail_ms = 0.0;
            double routing_ms = 0.0;
            double economy_ms = 0.0;
            double utility_ms = 0.0;
            double housing_ms = 0.0;
            double goods_ms = 0.0;
            double migration_ms = 0.0;
            double land_use_ms = 0.0;
            double civic_development_ms = 0.0;
            double parcel_projection_ms = 0.0;
            double parcel_updates_ms = 0.0;
            double visual_projection_ms = 0.0;
            double visual_utility_ms = 0.0;
            double visual_rebuild_ms = 0.0;
            double visual_prepare_ms = 0.0;
            double visual_equal_ms = 0.0;
            double visual_materialize_ms = 0.0;
            double visual_append_upload_ms = 0.0;
            double outcomes_finance_ms = 0.0;
            double session_ms = 0.0;
            std::uint32_t utility_update_calls = 0U;
            std::uint32_t utility_solve_count = 0U;
            std::uint32_t utility_reused_count = 0U;
            std::uint32_t utility_initial_count = 0U;
            std::uint32_t utility_demand_changed_count = 0U;
            std::uint32_t utility_network_changed_count = 0U;
            std::uint32_t utility_cadence_count = 0U;
            std::uint32_t utility_forced_count = 0U;
            double utility_full_solve_ms = 0.0;
            double utility_demand_derivation_ms = 0.0;
            double utility_water_solve_ms = 0.0;
            double utility_sewage_generation_ms = 0.0;
            double utility_sewage_solve_ms = 0.0;
        } frame_simulation_diagnostics{};
        const auto current_thread_cpu_time = []() noexcept -> std::optional<std::uint64_t> {
            FILETIME creation{}, exit{}, kernel{}, user{};
            if (!GetThreadTimes(GetCurrentThread(), &creation, &exit, &kernel, &user)) return std::nullopt;
            ULARGE_INTEGER kernel_value{};
            kernel_value.LowPart = kernel.dwLowDateTime;
            kernel_value.HighPart = kernel.dwHighDateTime;
            ULARGE_INTEGER user_value{};
            user_value.LowPart = user.dwLowDateTime;
            user_value.HighPart = user.dwHighDateTime;
            return kernel_value.QuadPart + user_value.QuadPart;
        };
        struct RenderBenchmarkSample {
            double elapsed_seconds = 0.0;
            double frame_ms = 0.0;
            double fps = 0.0;
            double cpu_ms = 0.0;
            double gpu_ms = 0.0;
            double simulation_ms = 0.0;
            std::size_t simulation_steps = 0U;
            SimulationFrameDiagnostics simulation_diagnostics{};
            std::size_t draw_calls = 0U;
            std::size_t triangles = 0U;
            std::size_t visible_terrain_pages = 0U;
            std::size_t resident_terrain_pages = 0U;
            std::size_t pending_terrain_pages = 0U;
            std::size_t generated = 0U;
            std::size_t rebuilt = 0U;
            std::size_t uploaded = 0U;
            std::size_t upload_bytes = 0U;
            std::size_t visible_water_pages = 0U;
            std::size_t resource_creations = 0U;
            std::size_t resource_creations_terrain = 0U;
            std::size_t resource_creations_water = 0U;
            std::size_t resource_creations_staging = 0U;
            std::size_t resource_creations_ui = 0U;
            std::size_t resource_creations_screenshot = 0U;
            std::size_t resource_creations_other = 0U;
            std::size_t live_default_resources = 0U;
            std::size_t retired_default_resources = 0U;
            std::size_t pooled_default_resources = 0U;
            std::size_t pooled_upload_resources = 0U;
            std::size_t pending_upload_resources = 0U;
            std::size_t in_flight_upload_resources = 0U;
            std::size_t live_default_bytes = 0U;
            std::size_t retired_default_bytes = 0U;
            std::size_t pooled_default_bytes = 0U;
            std::size_t pooled_upload_bytes = 0U;
            std::size_t pending_upload_bytes = 0U;
            std::size_t in_flight_upload_bytes = 0U;
            double wait_for_frame_ms = 0.0;
            double terrain_install_ms = 0.0;
            double streaming_apply_ms = 0.0;
            double streaming_install_ms = 0.0;
            double streaming_evict_ms = 0.0;
            double streaming_publish_ms = 0.0;
            double streaming_metrics_ms = 0.0;
            double terrain_cache_ms = 0.0;
            double water_hydrology_ms = 0.0;
            double overview_ms = 0.0;
            double resource_creation_ms = 0.0;
            double ui_build_ms = 0.0;
            double screenshot_ms = 0.0;
            bool rail_train_active = false;
            std::uint64_t rail_slice_revision = 0U;
            std::uint64_t rail_static_slice_revision = 0U;
            std::uint64_t rail_train_visual_revision = 0U;
            bool rail_mesh_rebuilt = false;
            bool rail_mesh_rebuild_network_changed = false;
            bool rail_mesh_rebuild_bounds_changed = false;
            bool rail_mesh_rebuild_slice_revision_changed = false;
            double rail_mesh_build_ms = 0.0;
            double rail_mesh_append_ms = 0.0;
            double rail_mesh_set_ms = 0.0;
            std::size_t rail_mesh_vertices = 0U;
            std::size_t rail_mesh_indices = 0U;
            std::size_t rail_mesh_upload_bytes = 0U;
            bool rail_train_mesh_rebuilt = false;
            double rail_train_mesh_build_ms = 0.0;
            double rail_train_mesh_set_ms = 0.0;
            std::size_t rail_train_mesh_vertices = 0U;
            std::size_t rail_train_mesh_indices = 0U;
            std::size_t rail_train_mesh_upload_bytes = 0U;
            bool rail_upload_performed = false;
            std::uint64_t rail_upload_revision = 0U;
            std::size_t rail_upload_vertices = 0U;
            std::size_t rail_upload_indices = 0U;
            std::size_t rail_upload_bytes = 0U;
            double rail_upload_ms = 0.0;
            bool rail_train_upload_performed = false;
            std::uint64_t rail_train_upload_revision = 0U;
            std::size_t rail_train_upload_vertices = 0U;
            std::size_t rail_train_upload_indices = 0U;
            std::size_t rail_train_upload_bytes = 0U;
            std::size_t rail_train_upload_capacity_bytes = 0U;
            std::size_t rail_train_upload_resource_creations = 0U;
            double rail_train_upload_ms = 0.0;
            double command_list_close_ms = 0.0;
            double execute_command_lists_ms = 0.0;
            double present_ms = 0.0;
            double queue_signal_ms = 0.0;
            std::size_t lod_switches = 0U;
            std::size_t fallbacks = 0U;
            std::size_t terrain_holes = 0U;
            std::size_t invalid_pages = 0U;
            std::size_t nan_detections = 0U;
            bool invalid = false;
        };
        struct RenderBenchmarkSegment {
            std::string band;
            std::string phase;
            double start = 0.0;
            double end = 0.0;
            std::size_t final_draw_calls = 0U;
            std::size_t final_triangles = 0U;
            bool screenshot_matches_final_frame = false;
            std::vector<RenderBenchmarkSample> samples;
        };
        struct RenderBenchmarkScreenshot {
            std::string band;
            std::string metadata;
            std::uint64_t non_ui_pixel_hash = 0U;
        };
        // Capture frames intentionally do not enter RenderBenchmarkSegment::samples.
        // Keep their synchronous readback and disk-write costs in a separate
        // record so the normal FPS contract stays meaningful and diagnosis
        // remains possible from the same benchmark artifact.
        struct RenderBenchmarkCapture {
            double elapsed_seconds = 0.0;
            double frame_ms = 0.0;
            std::string band;
            std::string phase;
            bool requested = false;
            bool completed = false;
            bool succeeded = false;
            std::size_t readback_resources = 0U;
            std::size_t readback_bytes = 0U;
            double readback_creation_ms = 0.0;
            double fence_wait_ms = 0.0;
            double cpu_readback_ms = 0.0;
            double bmp_write_ms = 0.0;
            double total_ms = 0.0;
        };
        // This is deliberately a black-box probe of the app-level vertical
        // slice: it observes a valid rendered pose only after main's fixed
        // simulation loop has called RailVerticalSliceRuntime::tick().
        struct RenderBenchmarkRailRuntimeProbe {
            bool required = false;
            bool setup_ready = false;
            bool service_operating_seen = false;
            bool train_visible_seen = false;
            bool valid_pose_seen = false;
            bool motion_seen = false;
            bool initial_pose_captured = false;
            std::uint64_t fixed_tick_calls = 0U;
            std::size_t maximum_pose_count = 0U;
            double initial_x = 0.0;
            double initial_z = 0.0;
            double maximum_displacement_metres = 0.0;
            // Populated only once the train has demonstrably left its first
            // station dwell; this supplies a p99/max specific to a moving
            // asset train rather than the static rail fixture.
            std::vector<double> active_motion_frame_times_ms;
        };
        std::vector<RenderBenchmarkSegment> render_benchmark_segments;
        std::vector<RenderBenchmarkScreenshot> render_benchmark_screenshots;
        std::vector<RenderBenchmarkCapture> render_benchmark_captures;
        std::size_t benchmark_cut_slope_sections = 0U;
        std::size_t benchmark_fill_slope_sections = 0U;
        std::size_t benchmark_retaining_wall_sections = 0U;
        std::size_t benchmark_drainage_sections = 0U;
        RenderBenchmarkRailRuntimeProbe benchmark_rail_runtime{};
        benchmark_rail_runtime.required = render_benchmark_rail_fixture.has_value();
        benchmark_rail_runtime.active_motion_frame_times_ms.reserve(65'536U);
        bool correctness_failed = false;
        bool performance_failed = false;
        bool resource_plateau_failed = false;
        double benchmark_world_authority_ready = -1.0;
        double benchmark_first_valid_ground_frame = -1.0;
        double benchmark_steady_ready = -1.0;
        std::size_t benchmark_steady_frames = 0U;
        double benchmark_game_start_seconds = 0.0;
        const auto benchmark_started_at = std::chrono::steady_clock::now();
        constexpr std::size_t benchmark_trace_max_lines = 20'000U;
        constexpr std::size_t benchmark_trace_max_bytes = 16U * 1024U * 1024U;
        std::vector<std::string> benchmark_trace_lines;
        benchmark_trace_lines.reserve(4096U);
        std::size_t benchmark_trace_bytes = 0U;
        const auto append_benchmark_trace = [&](std::string line) {
            const auto stored_bytes = line.size() + 1U;
            if (benchmark_trace_lines.size() >= benchmark_trace_max_lines ||
                stored_bytes > benchmark_trace_max_bytes -
                    std::min(benchmark_trace_bytes, benchmark_trace_max_bytes)) {
                correctness_failed = true;
                return false;
            }
            benchmark_trace_bytes += stored_bytes;
            benchmark_trace_lines.push_back(std::move(line));
            return true;
        };
        constexpr double benchmark_rail_motion_threshold_metres = 0.25;
        const auto sample_benchmark_rail_runtime = [&] {
            if (!benchmark_rail_runtime.required) return;
            const auto service = std::find_if(rail_network.services().begin(),
                rail_network.services().end(), [&](const rail::RailService& value) {
                    return value.id == render_benchmark_rail_fixture->service_id;
                });
            const bool service_operating = service != rail_network.services().end() &&
                service->state == rail::RailOperatingState::Active &&
                service->assigned_trainsets == render_benchmark_rail_fixture->active_trainsets &&
                rail_network.depot_has_physical_connection(
                    render_benchmark_rail_fixture->depot_id);
            benchmark_rail_runtime.service_operating_seen =
                benchmark_rail_runtime.service_operating_seen || service_operating;
            benchmark_rail_runtime.train_visible_seen =
                benchmark_rail_runtime.train_visible_seen || rail_vertical_slice.train_visible();
            const auto poses = rail_vertical_slice.train_poses();
            benchmark_rail_runtime.maximum_pose_count = std::max(
                benchmark_rail_runtime.maximum_pose_count, poses.size());
            bool valid_pose = false;
            for (const auto& pose : poses) {
                if (!pose.valid) continue;
                valid_pose = true;
                if (!benchmark_rail_runtime.initial_pose_captured) {
                    benchmark_rail_runtime.initial_pose_captured = true;
                    benchmark_rail_runtime.initial_x = pose.x;
                    benchmark_rail_runtime.initial_z = pose.z;
                }
                const double displacement = std::hypot(
                    pose.x - benchmark_rail_runtime.initial_x,
                    pose.z - benchmark_rail_runtime.initial_z);
                benchmark_rail_runtime.maximum_displacement_metres = std::max(
                    benchmark_rail_runtime.maximum_displacement_metres, displacement);
            }
            benchmark_rail_runtime.valid_pose_seen =
                benchmark_rail_runtime.valid_pose_seen || valid_pose;
            benchmark_rail_runtime.motion_seen = benchmark_rail_runtime.motion_seen ||
                benchmark_rail_runtime.maximum_displacement_metres >
                    benchmark_rail_motion_threshold_metres;
            benchmark_rail_runtime.setup_ready = benchmark_rail_runtime.setup_ready ||
                (service_operating && rail_vertical_slice.train_loaded() &&
                    rail_vertical_slice.train_visible() && valid_pose && !poses.empty());
        };
        sample_benchmark_rail_runtime();
        constexpr double benchmark_camera_pan_distance = 180.0;
        constexpr double benchmark_camera_moving_seconds = 5.0;
        constexpr double benchmark_camera_pan_speed =
            benchmark_camera_pan_distance / benchmark_camera_moving_seconds;
        constexpr double benchmark_warmup_pan_speed = 60.0;
        constexpr double benchmark_camera_warmup_seconds =
            2.0 * benchmark_camera_pan_distance / benchmark_warmup_pan_speed;
        constexpr double benchmark_band_segment_seconds = 8.0;
        constexpr std::size_t benchmark_camera_band_count = 5U;
        constexpr double benchmark_camera_end_seconds = benchmark_camera_warmup_seconds +
            benchmark_band_segment_seconds * static_cast<double>(benchmark_camera_band_count);
#if defined(NDEBUG)
        constexpr std::string_view benchmark_build_configuration = "Release";
#else
        constexpr std::string_view benchmark_build_configuration = "Debug";
#endif
