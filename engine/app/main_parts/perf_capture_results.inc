            if (!mv_path && !native_glass_benchmark && !perf_capture_path.empty() && rendered_frames > measured_after && controlled_sample_ready) {
                if (graphics::debug_road_burial() && perf_accumulator.samples == 0U)
                    graphics::log_road_burial(terrain_heightfield, road_source, terrain_cache.pages());
                const auto& metrics = previous_render_metrics;

                perf_accumulator.cpu_ms += metrics.cpu_submission_ms;
                perf_accumulator.gpu_ms += metrics.gpu_frame_ms;
                ++perf_accumulator.gpu_budget_tier_frames[
                    std::min<std::size_t>(renderer.gpu_budget_status().tier, 3U)];
                perf_accumulator.render_scale_sum += metrics.render_scale;
                perf_accumulator.render_scale_minimum =
                    std::min<double>(perf_accumulator.render_scale_minimum, metrics.render_scale);
                perf_accumulator.render_scale_reduced_frames += metrics.render_scale < 1.0F;
                perf_accumulator.render_scale_changes += metrics.render_scale_changes;
                perf_accumulator.dynamic_resolution_active_frames += metrics.dynamic_resolution_active;
                const auto& material_sample = previous_frame_phases.material_metrics;
                if (perf_accumulator.samples == 0U) perf_accumulator.material_first = material_sample;
                perf_accumulator.material_last = material_sample;
                for (std::size_t i=0; i<material_sample.size(); ++i)
                    perf_accumulator.material_peak[i] = std::max(perf_accumulator.material_peak[i], material_sample[i]);
                perf_accumulator.material_upload_bytes_total += metrics.material_pool_upload_bytes;
                for (std::size_t i=0; i<2; ++i) perf_accumulator.billboard_totals[i] += material_sample[13+i];
                for (std::size_t i=0; i<perf_resident_phase_names.size(); ++i) {
                    perf_accumulator.resident_phase_sum[i] += previous_frame_phases.resident_landscape_ms[i];
                    perf_accumulator.resident_phase_peak[i] = std::max(perf_accumulator.resident_phase_peak[i],
                        previous_frame_phases.resident_landscape_ms[i]);
                }
                perf_accumulator.overlay_gpu_ms += metrics.overlay_gpu_ms;
                ++perf_accumulator.info_view_frames[static_cast<std::size_t>(previous_frame_phases.info_view)];
                perf_accumulator.info_view_validated &= previous_frame_phases.info_view_valid;
                if(perf_accumulator.last_info_view && *perf_accumulator.last_info_view!=previous_frame_phases.info_view)
                    ++perf_accumulator.info_view_transitions;
                perf_accumulator.last_info_view=previous_frame_phases.info_view;
                const auto& information_regions=renderer.information_region_metrics();
                perf_accumulator.information_regions_max=std::max(perf_accumulator.information_regions_max,information_regions.regions);
                perf_accumulator.information_bytes_max=std::max(perf_accumulator.information_bytes_max,information_regions.bytes);
                for (std::size_t phase = 0; phase < 6; ++phase) perf_accumulator.gpu_phase_ms[phase] += metrics.gpu_phase_ms[phase];
                perf_accumulator.gpu_water_copy_ms += metrics.gpu_water_copy_ms;
                perf_accumulator.gpu_water_draw_ms += metrics.gpu_water_draw_ms;
                for (std::size_t phase = 0; phase < 3; ++phase)
                    perf_accumulator.gpu_shadow_detail_ms[phase] += metrics.gpu_shadow_detail_ms[phase];
                for (std::size_t phase = 0; phase < 5; ++phase)
                    perf_accumulator.gpu_shadow_near_detail_ms[phase] += metrics.gpu_shadow_near_detail_ms[phase];
                perf_accumulator.shadow_static_redraw_cascades += metrics.shadow_static_redraw_cascades;
                perf_accumulator.shadow_live_refresh_cascades += metrics.shadow_live_refresh_cascades;
                perf_accumulator.static_shadow_bind_enabled_frames += metrics.static_shadow_bind_enabled;
                perf_accumulator.specialized_terrain_enabled_frames += metrics.specialized_terrain_enabled;
                perf_accumulator.specialized_terrain_selected_frames += metrics.specialized_terrain_selected;
                perf_accumulator.perspective_temporal_enabled_frames += metrics.perspective_temporal_enabled;
                perf_accumulator.perspective_temporal_selected_frames += metrics.perspective_temporal_selected;
                perf_accumulator.normal_composite_selected_frames += metrics.normal_composite_selected;
                perf_accumulator.ground_air_lut_selected_frames += metrics.ground_air_lut_selected;
                perf_accumulator.cloud_volume_lut_selected_frames += metrics.cloud_volume_lut_selected;
                perf_accumulator.virtual_material_selected_frames += metrics.virtual_material_selected;
                perf_accumulator.virtual_material_fill_count += metrics.virtual_material_fill_count;
                perf_accumulator.virtual_material_invalidations += metrics.virtual_material_invalidations;
                perf_accumulator.virtual_material_cached_triangles += metrics.virtual_material_cached_triangles;
                perf_accumulator.virtual_material_fallback_triangles += metrics.virtual_material_fallback_triangles;
                perf_accumulator.virtual_material_bytes_peak = std::max(
                    perf_accumulator.virtual_material_bytes_peak, metrics.virtual_material_bytes);
                perf_accumulator.terrain_material_cache_enabled_frames += metrics.terrain_material_cache_enabled;
                perf_accumulator.terrain_material_cache_hit_frames += metrics.terrain_material_cache_hit;
                perf_accumulator.terrain_material_cache_fill_frames += metrics.terrain_material_cache_fill;
                perf_accumulator.terrain_material_cache_invalidated_frames += metrics.terrain_material_cache_invalidated;
                perf_accumulator.terrain_material_cache_bytes_peak = std::max(
                    perf_accumulator.terrain_material_cache_bytes_peak, metrics.terrain_material_cache_bytes);
                perf_accumulator.water_predication_enabled_frames += metrics.water_predication_enabled;
                perf_accumulator.water_predication_issued_frames += metrics.water_predication_issued;
                perf_accumulator.water_predication_result_valid_frames += metrics.water_predication_result_valid;
                perf_accumulator.water_predication_result_visible_frames +=
                    metrics.water_predication_result_valid && metrics.water_predication_result_visible;
                perf_accumulator.water_occlusion_query_draws += metrics.water_occlusion_query_draws;
                perf_accumulator.continuous_water_cull_enabled_frames += metrics.continuous_water_cull_enabled;
                perf_accumulator.continuous_water_source_indices += metrics.continuous_water_source_indices;
                perf_accumulator.continuous_water_visible_indices += metrics.continuous_water_visible_indices;
                perf_accumulator.visible_water_gate_enabled_frames += metrics.visible_water_gate_enabled;
                perf_accumulator.shadow_dynamic_caster_cascades += metrics.shadow_dynamic_caster_cascades;
                perf_accumulator.shadow_static_bind_cascades += metrics.shadow_static_bind_cascades;
                perf_accumulator.water_visible_page_candidates += metrics.water_visible_page_candidates;
                perf_accumulator.glass_scene_copy_frames += metrics.glass_scene_copy_active;
                perf_accumulator.water_scene_copy_passes += metrics.water_scene_copy_passes;
                perf_accumulator.water_empty_passes_skipped += metrics.water_empty_passes_skipped;
                for (std::size_t cascade = 0; cascade < 3; ++cascade)
                    for (std::size_t reason = 0; reason < 6; ++reason)
                        if (metrics.shadow_invalidation_reasons[cascade] & (1U << reason))
                            ++perf_accumulator.shadow_invalidation_counts[cascade][reason];
                for (std::size_t phase = 0; phase < 4; ++phase) {
                    perf_accumulator.gpu_scene_detail_ms[phase] += metrics.gpu_scene_detail_ms[phase];
                    perf_accumulator.gpu_post_detail_ms[phase] += metrics.gpu_post_detail_ms[phase];
                }
                for (std::size_t phase = 0; phase < metrics.gpu_post_composite_detail_ms.size(); ++phase)
                    perf_accumulator.gpu_post_composite_detail_ms[phase] += metrics.gpu_post_composite_detail_ms[phase];
                for (std::size_t phase = 0; phase < 3; ++phase)
                    perf_accumulator.gpu_glass_detail_ms[phase] += metrics.gpu_glass_detail_ms[phase];
                for (std::size_t phase = 0; phase < 2; ++phase)
                    perf_accumulator.gpu_ground_detail_ms[phase] += metrics.gpu_ground_detail_ms[phase];
                for (std::size_t phase = 0; phase < metrics.gpu_transport_split_ms.size(); ++phase)
                    perf_accumulator.gpu_transport_split_ms[phase] += metrics.gpu_transport_split_ms[phase];
                for (std::size_t phase = 0; phase < metrics.gpu_vegetation_split_ms.size(); ++phase) {
                    perf_accumulator.gpu_vegetation_split_ms[phase] += metrics.gpu_vegetation_split_ms[phase];
                    perf_accumulator.vegetation_split_triangles[phase] += metrics.vegetation_split_triangles[phase];
                }
                perf_accumulator.terrain_material_cache_early_occluder_frames += metrics.terrain_material_cache_early_occluders;
                perf_accumulator.vegetation_color_instances += metrics.vegetation_color_instances;
                perf_accumulator.gpu_foliage_prepass_ms += metrics.gpu_foliage_prepass_ms;
                perf_accumulator.gpu_early_building_prepass_ms += metrics.gpu_early_building_prepass_ms;
                for (std::size_t phase = 0; phase < 2; ++phase)
                    perf_accumulator.gpu_early_building_detail_ms[phase] +=
                        metrics.gpu_early_building_detail_ms[phase];
                for (std::size_t phase = 0; phase < 3; ++phase)
                    perf_accumulator.gpu_early_building_color_detail_ms[phase] +=
                        metrics.gpu_early_building_color_detail_ms[phase];
                perf_accumulator.sim_ms += previous_simulation_ms;
                perf_accumulator.sim_rail_ms += previous_simulation_diagnostics.rail_ms;
                perf_accumulator.sim_routing_ms += previous_simulation_diagnostics.routing_ms;
                perf_accumulator.sim_economy_ms += previous_simulation_diagnostics.economy_ms;
                for (std::size_t i = 0; i < perf_accumulator.sim_inner_ms.size(); ++i)
                    perf_accumulator.sim_inner_ms[i] += previous_simulation_diagnostics.inner_ms[i];
                perf_accumulator.sim_utility_ms += previous_simulation_diagnostics.utility_ms;
                perf_accumulator.sim_housing_ms += previous_simulation_diagnostics.housing_ms;
                perf_accumulator.sim_goods_ms += previous_simulation_diagnostics.goods_ms;
                perf_accumulator.sim_migration_ms += previous_simulation_diagnostics.migration_ms;
                perf_accumulator.sim_land_use_ms += previous_simulation_diagnostics.land_use_ms;
                perf_accumulator.sim_civic_development_ms += previous_simulation_diagnostics.civic_development_ms;
                perf_accumulator.sim_parcel_projection_ms += previous_simulation_diagnostics.parcel_projection_ms;
                perf_accumulator.sim_parcel_updates_ms += previous_simulation_diagnostics.parcel_updates_ms;
                perf_accumulator.sim_visual_projection_ms += previous_simulation_diagnostics.visual_projection_ms;
                perf_accumulator.sim_visual_utility_ms += previous_simulation_diagnostics.visual_utility_ms;
                perf_accumulator.sim_visual_rebuild_ms += previous_simulation_diagnostics.visual_rebuild_ms;
                perf_accumulator.sim_visual_prepare_ms += previous_simulation_diagnostics.visual_prepare_ms;
                perf_accumulator.sim_visual_equal_ms += previous_simulation_diagnostics.visual_equal_ms;
                perf_accumulator.sim_visual_materialize_ms += previous_simulation_diagnostics.visual_materialize_ms;
                perf_accumulator.sim_visual_append_upload_ms += previous_simulation_diagnostics.visual_append_upload_ms;
                perf_accumulator.sim_outcomes_finance_ms += previous_simulation_diagnostics.outcomes_finance_ms;
                perf_accumulator.sim_session_ms += previous_simulation_diagnostics.session_ms;
                perf_accumulator.draw_calls += static_cast<double>(metrics.draw_calls);
                perf_accumulator.api_draw_calls += static_cast<double>(metrics.api_draw_calls);
                perf_accumulator.glass_range_cull_active_frames += metrics.glass_range_cull_active;
                perf_accumulator.glass_range_candidates += static_cast<double>(metrics.glass_range_candidates);
                perf_accumulator.glass_enumeration_ms += metrics.glass_enumeration_ms;
                perf_accumulator.glass_cull_ms += metrics.glass_cull_ms;
                perf_accumulator.glass_sort_ms += metrics.glass_sort_ms;
                perf_accumulator.glass_submit_ms += metrics.glass_submit_ms;
                perf_accumulator.glass_indirect_calls += static_cast<double>(metrics.glass_indirect_calls);
                perf_accumulator.glass_indirect_commands += static_cast<double>(metrics.glass_indirect_commands);
                perf_accumulator.glass_indirect_bytes += static_cast<double>(metrics.glass_indirect_bytes);
                perf_accumulator.glass_indirect_fallback_frames += metrics.glass_indirect_fallback;
                perf_accumulator.glass_blocks_tested += static_cast<double>(metrics.glass_blocks_tested);
                perf_accumulator.glass_bulk_culled_ranges += static_cast<double>(metrics.glass_bulk_culled_ranges);
                perf_accumulator.glass_bulk_accepted_ranges += static_cast<double>(metrics.glass_bulk_accepted_ranges);
                perf_accumulator.glass_bulk_depth_proven_ranges += static_cast<double>(metrics.glass_bulk_depth_proven_ranges);
                perf_accumulator.glass_sort_cache_used_frames += metrics.glass_sort_cache_used;
                perf_accumulator.glass_sort_cache_fallback_frames += metrics.glass_sort_cache_fallback;
                perf_accumulator.material_requests_cpu_ms += metrics.material_requests_cpu_ms;
                perf_accumulator.material_stage_cpu_ms += metrics.material_stage_cpu_ms;
                perf_accumulator.material_descriptors_cpu_ms += metrics.material_descriptors_cpu_ms;
                perf_accumulator.glass_binding_runs += static_cast<double>(metrics.glass_binding_runs);
                perf_accumulator.glass_binding_run_ranges += static_cast<double>(metrics.glass_binding_run_ranges);
                perf_accumulator.glass_binding_single_draw_runs += static_cast<double>(metrics.glass_binding_single_draw_runs);
                perf_accumulator.glass_logical_draws += static_cast<double>(metrics.glass_logical_draws);
                perf_accumulator.glass_far_blocks += static_cast<double>(metrics.glass_far_blocks);
                perf_accumulator.glass_far_ranges += static_cast<double>(metrics.glass_far_ranges);
                perf_accumulator.glass_far_draws += static_cast<double>(metrics.glass_far_draws);
                perf_accumulator.glass_binding_run_max = std::max(perf_accumulator.glass_binding_run_max, metrics.glass_binding_run_max);
                perf_accumulator.glass_binding_run_draw_max = std::max(perf_accumulator.glass_binding_run_draw_max, metrics.glass_binding_run_draw_max);
                perf_accumulator.glass_range_culled += static_cast<double>(metrics.glass_range_culled);
                perf_accumulator.glass_range_conservative += static_cast<double>(metrics.glass_range_conservative);
                perf_accumulator.shadow_depth_copy_commands += static_cast<double>(metrics.shadow_depth_copy_commands);
                perf_accumulator.shadow_raster_copy_slices += static_cast<double>(metrics.shadow_raster_copy_slices);
                std::size_t api_draw_sum = 0;
                for (const auto count : metrics.api_draw_passes) api_draw_sum += count;
                if (api_draw_sum != metrics.api_draw_calls) ++perf_accumulator.api_draw_mismatch_frames;
                for (std::size_t i = 0; i < metrics.api_draw_passes.size(); ++i)
                    perf_accumulator.api_draw_passes[i] += static_cast<double>(metrics.api_draw_passes[i]);
                perf_accumulator.instance_draws += static_cast<double>(metrics.instance_draws);
                perf_accumulator.triangles += static_cast<double>(metrics.triangles);
                perf_accumulator.upload_bytes += static_cast<double>(metrics.last_upload_bytes);
                perf_accumulator.rebuild_count += static_cast<double>(metrics.rebuild_count);
                perf_accumulator.visible_instances += static_cast<double>(metrics.visible_buildings);
                perf_accumulator.resident_instances += static_cast<double>(metrics.resident_instances);
                perf_accumulator.authored_instances += static_cast<double>(previous_authored_buildings);
                if (playable_city_blueprint &&
                    metrics.resident_instances + previous_authored_buildings != previous_fixture_buildings)
                    ++perf_accumulator.fixture_representation_mismatch_frames;
                perf_accumulator.culled_instances += static_cast<double>(metrics.culled_buildings);
                perf_accumulator.instance_batches += static_cast<double>(metrics.instance_batches);
                perf_accumulator.terrain_pages += static_cast<double>(metrics.visible_terrain_pages);
                perf_accumulator.road_pages += static_cast<double>(metrics.visible_pages);
                perf_accumulator.building_pages += static_cast<double>(metrics.visible_building_pages);
                perf_accumulator.used_bytes += static_cast<double>(metrics.used_buffer_bytes);
                perf_accumulator.allocated_bytes += static_cast<double>(metrics.allocated_buffer_bytes);
                perf_accumulator.wall_seconds += raw_frame_delta;
                perf_accumulator.simulation_ticks += perf_measured_steps;
                ++perf_accumulator.samples;
                perf_accumulator.frame_times_ms.push_back(raw_frame_delta * 1000.0);
                perf_accumulator.frame_phases.push_back(previous_frame_phases);
                perf_accumulator.frame_speeds.push_back(perf_measured_speed);
                perf_accumulator.requested_simulation_seconds += raw_frame_delta *
                    perf_measured_speed;
                perf_accumulator.frame_samples.push_back({raw_frame_delta * 1000.0,
                    previous_render_metrics.cpu_submission_ms,
                    previous_render_metrics.gpu_frame_ms,
                    previous_render_metrics.wait_for_frame_ms,
                    previous_render_metrics.present_ms,
                    previous_simulation_ms,
                    previous_simulation_diagnostics.goods_ms,
                    previous_simulation_diagnostics.economy_ms,
                    previous_simulation_diagnostics.utility_ms,
                    previous_simulation_diagnostics.housing_ms,
                    previous_simulation_diagnostics.migration_ms,
                    previous_simulation_diagnostics.land_use_ms,
                    previous_simulation_diagnostics.civic_development_ms,
                    previous_simulation_diagnostics.parcel_projection_ms,
                    previous_simulation_diagnostics.parcel_updates_ms,
                    previous_simulation_diagnostics.visual_projection_ms,
                    previous_goods_metrics.production_ms,
                    previous_goods_metrics.allocation_ms,
                    previous_goods_metrics.assignment_ms,
                    previous_goods_metrics.freight_route_searches,
                    previous_goods_metrics.freight_od_pairs,
                    previous_transport_metrics.generation_ms,
                    previous_transport_metrics.assignment_ms,
                    previous_transport_metrics.accessibility_ms,
                    previous_transport_metrics.od_pair_count,
                    previous_transport_metrics.unique_origins,
                    previous_transport_metrics.path_searches,
                    previous_transport_metrics.candidate_pairs_evaluated,
                    previous_congestion_metrics.iterations_performed,
                    previous_congestion_metrics.total_ms,
                    std::accumulate(previous_congestion_metrics.iterations.begin(),
                        previous_congestion_metrics.iterations.end(), 0.0,
                        [](double total, const auto& iteration) {
                            return total + iteration.assignment_ms;
                        }),
                    previous_congestion_metrics.routing_ms,
                    previous_congestion_metrics.cost_update_ms,
                    previous_congestion_metrics.flow_blend_ms,
                    previous_congestion_metrics.normalized_convergence_error,
                    previous_congestion_metrics.rerouted_passenger_pairs +
                        previous_congestion_metrics.rerouted_freight_pairs,
                    previous_congestion_metrics.max_volume_capacity,
                    previous_render_metrics.last_upload_bytes,
                    previous_render_metrics.rebuild_count});
                if (perf_accumulator.frame_samples.size() > 8)
                    perf_accumulator.frame_samples.erase(std::min_element(perf_accumulator.frame_samples.begin(),
                        perf_accumulator.frame_samples.end(), [](const auto& a, const auto& b) { return a.frame_ms < b.frame_ms; }));
                const bool duration_complete = perf_seconds > 0.0 &&
                    perf_accumulator.wall_seconds >= perf_seconds;
                const bool frame_count_complete = perf_seconds == 0.0 &&
                    perf_accumulator.samples >= perf_frames;
                const bool vegetation_stop_complete = !vegetation_stop_probe ||
                    (vegetation_stop_start_frame &&
                        rendered_frames >= *vegetation_stop_start_frame + 360U &&
                        (!vegetation_stop_capture || vegetation_stop_capture_index == 6U));
                const bool accumulation_complete = capture_accumulation_seconds <= 0.0 ||
                    capture_accumulation_done ||
                    perf_accumulator.wall_seconds >= perf_seconds + capture_accumulation_seconds + 120.0;
                const bool build_script_complete = perf_build_script_path.empty() ||
                    (build_script_start && build_script_next == build_script_steps.size() &&
                     (build_script_steps.empty() || std::chrono::duration<double>(std::chrono::steady_clock::now() - *build_script_start).count() >= build_script_steps.back().seconds + 2.0));
                if ((duration_complete || frame_count_complete) && vegetation_stop_complete &&
                    accumulation_complete && build_script_complete) {
                    if (perf_ui_soak && background_autosave.valid()) {
                        (void)poll_background_autosave(true);
                        soak_save_count = static_cast<unsigned>(background_autosave_successes);
                        soak_save_failures = static_cast<unsigned>(background_autosave_failures);
                        soak_last_save_ms = background_autosave_last_capture_ms +
                            background_autosave_last_write_ms;
                    }
                    std::error_code directory_error;
                    if (!perf_capture_path.parent_path().empty()) std::filesystem::create_directories(perf_capture_path.parent_path(), directory_error);
                    const auto terrain_transition_complete = [&] {
                        if (!terrain_transition_probe_state) return true;
                        if (terrain_transition_capture_index !=
                            terrain_transition_probe_state->capture_count()) return false;
                        std::error_code capture_error;
                        for (std::size_t index=0U;
                            index<terrain_transition_probe_state->capture_count();++index) {
                            const auto path=std::filesystem::path(perf_capture_path.string()+
                                std::format(".transition-{:03}.bmp",index));
                            if (!std::filesystem::exists(path,capture_error) || capture_error ||
                                std::filesystem::file_size(path,capture_error)<=54U || capture_error)
                                return false;
                        }
                        return true;
                    }();
                    std::ofstream out(perf_capture_path, std::ios::trunc);
                    for (std::size_t i=0; i<build_script_steps.size(); ++i) {
                        const auto& step=build_script_steps[i];
                        if (step.executed) out << "build_script_step_" << i+1 << "_frame=" << step.frame << '\n'
                            << "build_script_step_" << i+1 << "_seconds=" << std::setprecision(17) << step.seconds << '\n'
                            << "build_script_step_" << i+1 << "_command=" << step.line << '\n'
                            << "build_script_step_" << i+1 << "_result=" << step.result << '\n'
                            << "build_script_step_" << i+1 << "_reason=" << step.reason << '\n';
                    }
                    const double n = std::max(1.0, static_cast<double>(perf_accumulator.samples));
                    const auto scenario = perf_scenario == L"pan" ? "pan" : perf_scenario == L"zoomout" ? "zoomout" :
                        perf_scenario == L"dense" ? "dense" : perf_scenario == L"metro" ? "metro" :
                        perf_scenario == L"terrain-edit" ? "terrain-edit" :
                        perf_scenario == L"city50k" ? "city50k" :
                        perf_scenario == L"city50k-burst" ? "city50k-burst" :
                        perf_scenario == L"city200k" ? "city200k" : perf_scenario == L"shinkyo" ? "shinkyo" : "static";
                    const auto frame_statistics = app::performance_statistics(perf_accumulator.frame_times_ms);
                    metroplex::app::sampling_profiler_stop_and_report();
                    std::ofstream frame_csv(perf_capture_path.string() + ".frames.csv", std::ios::trunc);
                    frame_csv.precision(17);
                    frame_csv << "frame_ms,speed,simulation_ms,web_snapshot_ms,native_ui_ms,render_call_ms,frame_cap_ms,other_ms,overview_prepare_ms,render_prewarm_ms,pump_ms,pre_sim_ms,post_sim_ms,prepare_draw_ms,road_activity_ms,simulation_steps,transport_wait,camera_pitch,camera_world_height,rail_build_ms,rail_append_ms,rail_set_ms,rail_train_ms,rail_bounds_width,rail_bounds_depth,rail_worker_ms,rail_coverage_miss,building_detail_worker_ms,building_detail_stage_ms,building_detail_ready,building_detail_wanted,overview_snapshot_ms,overview_drain_ms,overview_install_ms,terrain_upload_ms,water_upload_ms,terrain_stream_cpu_ms,water_stream_cpu_ms,vegetation_population_ms,vegetation_request_ms,vegetation_poll_ms,vegetation_install_ms,traffic_stats_ms,advisor_cpu_ms,hud_model_ms,road_lod_request_ms,train_generic_ms,train_authored_ms,train_publish_ms,renderer_setup_ms,renderer_shadow_ms,renderer_ground_ms,renderer_buildings_ms,renderer_water_ms,renderer_finish_ms,loop_prefix_ms,frame_tail_ms,capacity_inputs_ms,civic_demand_ms,civic_access_ms,civic_allocation_ms,civic_statistics_ms,goods_tick_ms,goods_publish_ms,goods_statistics_ms,goods_road_colour_ms,info_view,overlay_gpu_ms,gpu_ms,resource_creation_ms,rail_upload_ms,rail_train_upload_ms,resource_creations,resource_pool_reclaim_ms,actor_template_upload_ms,compact_actor_update_ms,input_frame_wait_ms,input_to_submit_ms,sample_index,absolute_tick_begin,absolute_tick_end,sample_rendered_frame,planned_ticks,batch_budget_ms,batch_stop_reason,render_scale,render_scale_changes";
                    for (const auto name : perf_material_names) frame_csv << ',' << name;
                    for (const auto name : perf_resident_phase_names) frame_csv << ',' << name;
                    frame_csv << ",loop_input_wait_ms,vegetation_visibility_ms,riparian_build_ms,riparian_upload_ms,riparian_log_ms,near_grass_cpu_ms,gpu_shadow_ms,gpu_ground_ms,gpu_buildings_ms,gpu_water_ms,gpu_post_ms,gpu_ui_ms,rail_prepare_ms,rail_worker_presentation_ms,rail_main_presentation_ms,rail_requested_generation,rail_published_generation,rail_published_epoch,rail_latest_generation,rail_running_generation,rail_committed_generation,rail_world_identity";
                    frame_csv << ",frame_fence_wait_ms,present_ms,commands_ms\n";
                    double web_sum = 0.0, render_sum = 0.0, cap_sum = 0.0, native_sum = 0.0, other_sum = 0.0;
                    double overview_sum = 0.0, prewarm_sum = 0.0;
                    for (std::size_t i = 0; i < perf_accumulator.frame_times_ms.size(); ++i) {
                        const auto& phases = perf_accumulator.frame_phases[i];
                        const auto sim = phases.simulation_ms;
                        // Signed residual makes overlap/misalignment detectable.
                        // GPU timings are parallel and must NOT be added here.
                        const auto other = perf_accumulator.frame_times_ms[i] - sim - phases.web_snapshot_ms -
                            phases.native_ui_ms - phases.render_call_ms - phases.frame_cap_ms;
                        web_sum += phases.web_snapshot_ms; render_sum += phases.render_call_ms;
                        cap_sum += phases.frame_cap_ms; native_sum += phases.native_ui_ms; other_sum += other;
                        overview_sum += phases.overview_prepare_ms; prewarm_sum += phases.render_prewarm_ms;
                        frame_csv << perf_accumulator.frame_times_ms[i] << ',' << perf_accumulator.frame_speeds[i]
                            << ',' << sim << ',' << phases.web_snapshot_ms << ',' << phases.native_ui_ms
                            << ',' << phases.render_call_ms << ',' << phases.frame_cap_ms << ',' << other
                            << ',' << phases.overview_prepare_ms << ',' << phases.render_prewarm_ms
                            << ',' << phases.pump_ms << ',' << phases.pre_sim_ms << ',' << phases.post_sim_ms
                            << ',' << phases.prepare_draw_ms << ',' << phases.road_activity_ms
                            << ',' << phases.simulation_steps << ',' << phases.transport_wait
                            << ',' << phases.camera_pitch << ',' << phases.camera_world_height
                            << ',' << phases.rail_build_ms << ',' << phases.rail_append_ms
                            << ',' << phases.rail_set_ms << ',' << phases.rail_train_ms
                            << ',' << phases.rail_bounds_width << ',' << phases.rail_bounds_depth
                            << ',' << phases.rail_worker_ms << ',' << phases.rail_coverage_miss
                            << ',' << phases.building_detail_worker_ms << ',' << phases.building_detail_stage_ms
                            << ',' << phases.building_detail_ready << ',' << phases.building_detail_wanted
                            << ',' << phases.overview_snapshot_ms << ',' << phases.overview_drain_ms << ',' << phases.overview_install_ms
                            << ',' << phases.terrain_upload_ms << ',' << phases.water_upload_ms
                            << ',' << phases.terrain_stream_cpu_ms << ',' << phases.water_stream_cpu_ms
                            << ',' << phases.vegetation_population_ms
                            << ',' << phases.vegetation_request_ms << ',' << phases.vegetation_poll_ms
                            << ',' << phases.vegetation_install_ms
                            << ',' << phases.traffic_stats_ms << ',' << phases.advisor_cpu_ms
                            << ',' << phases.hud_model_ms << ',' << phases.road_lod_request_ms
                            << ',' << phases.train_generic_ms << ',' << phases.train_authored_ms
                            << ',' << phases.train_publish_ms;
                        for(const auto ms:phases.renderer_cpu_ms) frame_csv << ',' << ms;
                        frame_csv << ',' << phases.loop_prefix_ms << ',' << phases.frame_tail_ms
                            << ',' << phases.capacity_inputs_ms;
                        for (const auto ms : phases.civic_inner_ms) frame_csv << ',' << ms;
                        for (const auto ms : phases.goods_inner_ms) frame_csv << ',' << ms;
                        frame_csv << ',' << perf_info_names[static_cast<std::size_t>(phases.info_view)]
                            << ',' << phases.overlay_gpu_ms << ',' << phases.gpu_ms
                            << ',' << phases.resource_creation_ms << ',' << phases.rail_upload_ms
                            << ',' << phases.rail_train_upload_ms << ',' << phases.resource_creations
                            << ',' << phases.resource_pool_reclaim_ms << ',' << phases.actor_template_upload_ms
                            << ',' << phases.compact_actor_update_ms
                            << ',' << phases.input_frame_wait_ms << ',' << phases.input_to_submit_ms
                            << ',' << i << ',' << phases.diagnostic_tick_begin << ',' << phases.diagnostic_tick_end
                            << ',' << phases.diagnostic_rendered_frame << ',' << phases.diagnostic_planned_steps
                            << ',' << phases.diagnostic_batch_budget_ms << ',' << phases.diagnostic_stop_reason
                            << ',' << phases.render_scale << ',' << phases.render_scale_changes;
                        for (const auto value : phases.material_metrics) frame_csv << ',' << value;
                        for (const auto value : phases.resident_landscape_ms) frame_csv << ',' << value;
                        frame_csv << ',' << phases.loop_input_wait_ms << ',' << phases.vegetation_visibility_ms
                            << ',' << phases.riparian_build_ms << ',' << phases.riparian_upload_ms
                            << ',' << phases.riparian_log_ms << ',' << phases.near_grass_cpu_ms;
                        for (const auto value : phases.renderer_gpu_ms) frame_csv << ',' << value;
                        frame_csv << ',' << phases.rail_prepare_ms << ',' << phases.rail_worker_presentation_ms
                            << ',' << phases.rail_main_presentation_ms
                            << ',' << phases.rail_requested_generation << ',' << phases.rail_published_generation
                            << ',' << phases.rail_published_epoch << ',' << phases.rail_latest_generation
                            << ',' << phases.rail_running_generation << ',' << phases.rail_committed_generation
                            << ',' << phases.rail_world_identity
                            << ',' << phases.frame_fence_wait_ms << ',' << phases.present_ms << ',' << phases.commands_ms;
                        frame_csv << '\n';
                    }
                    if (!frame_csv || !out) throw std::runtime_error("cannot write performance results");
                    out.precision(12);
                    for (std::size_t i=0; i<perf_material_names.size(); ++i) {
                        out << perf_material_names[i] << "_last=" << perf_accumulator.material_last[i] << '\n'
                            << perf_material_names[i] << "_peak=" << perf_accumulator.material_peak[i] << '\n';
                    }
                    out << "material_pool_upload_bytes_total=" << perf_accumulator.material_upload_bytes_total << '\n';
                    for (std::size_t i=0; i<2; ++i)
                        out << perf_material_names[13+i] << '=' << perf_accumulator.billboard_totals[i] / n << '\n';
                    for (std::size_t i=0; i<perf_resident_phase_names.size(); ++i)
                        out << perf_resident_phase_names[i] << "_mean=" << perf_accumulator.resident_phase_sum[i] / n << '\n'
                            << perf_resident_phase_names[i] << "_max=" << perf_accumulator.resident_phase_peak[i] << '\n';
                    // These are cumulative runtime counters. Expose the first
                    // sample too; subtract it from last, never sum the counter.
                    out << "material_pool_evictions_first=" << perf_accumulator.material_first[7] << '\n'
                        << "material_pool_fallbacks_first=" << perf_accumulator.material_first[8] << '\n';
                    // One-time, post-load reference location for repeatable water-side
                    // visual comparisons. Never scan waterways in the frame loop.
                    if (arguments.find(L"--g0-water-reference") != std::wstring::npos) {
                        double nearest_distance_sq = std::numeric_limits<double>::max();
                        const auto waterways = terrain_heightfield.authored_waterways();
                        const metroplex::terrain::TerrainAuthoredRiverPoint* nearest = nullptr;
                        for (const auto& waterway : waterways) {
                            if (!waterway.main_channel) continue;
                            for (const auto& point : waterway.centerline) {
                                const double distance_sq = point.world_x * point.world_x + point.world_z * point.world_z;
                                if (distance_sq >= nearest_distance_sq) continue;
                                nearest_distance_sq = distance_sq;
                                nearest = &point;
                            }
                        }
                        if (nearest) out << "g0_water_reference_x=" << nearest->world_x
                            << "\ng0_water_reference_z=" << nearest->world_z
                            << "\ng0_water_reference_height=" << nearest->water_surface
                            << "\ng0_water_reference_width=" << nearest->width << '\n';
                    }
                    const auto& async = visual_transport.async_metrics();
                    const auto& actor_async = road_activity_worker.metrics();
                    struct PhaseSummary { double total = 0.0, maximum = 0.0; std::uint64_t count = 0U; };
                    const auto summarize_phase = [&](const auto member) {
                        PhaseSummary summary;
                        for (const auto& phase : perf_accumulator.frame_phases) {
                            const double value = phase.*member;
                            if (value <= 0.0) continue;
                            summary.total += value;
                            summary.maximum = std::max(summary.maximum, value);
                            ++summary.count;
                        }
                        return summary;
                    };
                    const auto vegetation_population = summarize_phase(
                        &PerfAccumulator::FramePhases::vegetation_population_ms);
                    const auto vegetation_visibility = renderer.vegetation_visibility_metrics();
                    const auto vegetation_async = terrain_vegetation_worker.metrics();
                    const auto zoning_async = zoning_overlay_worker.metrics();
                    const auto terrain_staging = summarize_phase(
                        &PerfAccumulator::FramePhases::terrain_stream_cpu_ms);
                    const auto overview_install = summarize_phase(
                        &PerfAccumulator::FramePhases::overview_install_ms);
                    const auto road_actor = summarize_phase(
                        &PerfAccumulator::FramePhases::road_activity_ms);
                    const auto rail_mesh = summarize_phase(
                        &PerfAccumulator::FramePhases::rail_build_ms);
                    out << "frame_web_snapshot_mean_ms=" << web_sum / n
                        << "\nzoning_overlay_main_max_ms=" << zoning_overlay_main_max_ms
                        << "\nzoning_overlay_submitted=" << zoning_async.submitted
                        << "\nzoning_overlay_completed=" << zoning_async.completed
                        << "\nzoning_overlay_discarded=" << zoning_async.discarded
                        << "\nzoning_overlay_coalesced=" << zoning_async.coalesced
                        << "\nzoning_overlay_running=" << zoning_async.running
                        << "\nzoning_overlay_queued=" << zoning_async.queued
                        << "\nzoning_overlay_last_cells=" << zoning_async.last_cells
                        << "\nzoning_overlay_snapshot_ms=" << zoning_async.snapshot_ms
                        << "\nzoning_overlay_max_snapshot_ms=" << zoning_async.max_snapshot_ms
                        << "\nzoning_overlay_worker_ms=" << zoning_async.worker_ms
                        << "\nzoning_overlay_max_worker_ms=" << zoning_async.max_worker_ms
                        << "\nzoning_overlay_scope=runtime_including_warmup"
                        << "\nvegetation_population_updates=" << vegetation_population.count
                        << "\nvegetation_population_mean_ms=" << (vegetation_population.count ? vegetation_population.total / static_cast<double>(vegetation_population.count) : 0.0)
                        << "\nvegetation_population_max_ms=" << vegetation_population.maximum
                        << "\nvegetation_request_max_ms=" << summarize_phase(&PerfAccumulator::FramePhases::vegetation_request_ms).maximum
                        << "\nvegetation_poll_max_ms=" << summarize_phase(&PerfAccumulator::FramePhases::vegetation_poll_ms).maximum
                        << "\nvegetation_install_max_ms=" << summarize_phase(&PerfAccumulator::FramePhases::vegetation_install_ms).maximum
                        << "\nvegetation_async_submitted=" << vegetation_async.submitted
                        << "\nvegetation_async_completed=" << vegetation_async.completed
                        << "\nvegetation_async_discarded=" << vegetation_async.discarded
                        << "\nvegetation_async_coalesced=" << vegetation_async.coalesced
                        << "\nvegetation_async_running=" << vegetation_async.running
                        << "\nvegetation_async_queued=" << vegetation_async.queued
                        << "\nvegetation_async_scene_snapshots=" << vegetation_async.scene_snapshots
                        << "\nvegetation_async_generated_tiles=" << vegetation_async.generated_tiles
                        << "\nvegetation_async_last_instances=" << vegetation_async.last_instances
                        << "\nvegetation_async_snapshot_ms=" << vegetation_async.snapshot_ms
                        << "\nvegetation_async_max_snapshot_ms=" << vegetation_async.maximum_snapshot_ms
                        << "\nvegetation_async_worker_ms=" << vegetation_async.worker_ms
                        << "\nvegetation_async_max_worker_ms=" << vegetation_async.maximum_worker_ms
                        << "\nvegetation_async_scope=runtime_including_warmup"
                        << "\nvegetation_visibility_updates=" << vegetation_visibility.updates
                        << "\nvegetation_visibility_mean_ms=" << (vegetation_visibility.updates ? vegetation_visibility.total_ms / static_cast<double>(vegetation_visibility.updates) : 0.0)
                        << "\nvegetation_visibility_max_ms=" << vegetation_visibility.maximum_ms
                        << "\nvegetation_visibility_examined_instances=" << vegetation_visibility.examined_instances
                        << "\nvegetation_visibility_visible_instances=" << vegetation_visibility.visible_instances
                        << "\nvegetation_visibility_upload_bytes=" << vegetation_visibility.upload_bytes
                        << "\nvegetation_visibility_selection_ms=" << vegetation_visibility.selection_ms
                        << "\nvegetation_visibility_upload_ms=" << vegetation_visibility.upload_ms
                        << "\nvegetation_visibility_exact_tests=" << vegetation_visibility.exact_tests
                        << "\nvegetation_visibility_bulk_chunks=" << vegetation_visibility.bulk_chunks
                        << "\nvegetation_visibility_rejected_chunks=" << vegetation_visibility.rejected_chunks
                        << "\nvegetation_visibility_boundary_chunks=" << vegetation_visibility.boundary_chunks
                        << "\nvegetation_visibility_shadow_cache_hits=" << vegetation_visibility.shadow_cache_hits
                        << "\nvegetation_visibility_scope=runtime_including_warmup"
                        << "\nvegetation_scene_submissions=" << vegetation_visibility.scene_submissions
                        << "\nvegetation_scene_installs=" << vegetation_visibility.scene_installs
                        << "\nvegetation_tile_reuses=" << vegetation_visibility.tile_reuses
                        << "\nvegetation_tile_uploads=" << vegetation_visibility.tile_uploads
                        << "\nvegetation_resident_instances=" << vegetation_visibility.resident_instances
                        << "\nvegetation_resident_tiles=" << vegetation_visibility.resident_tiles
                        << "\nvegetation_pending_tiles=" << vegetation_visibility.pending_tiles
                        << "\nvegetation_staging_frames=" << vegetation_visibility.staging_frames
                        << "\nvegetation_staging_max_bytes=" << vegetation_visibility.staging_max_bytes
                        << "\nvegetation_staging_total_ms=" << vegetation_visibility.staging_ms
                        << "\nvegetation_staging_max_ms=" << vegetation_visibility.staging_max_ms
                        << "\nvegetation_visibility_counts=conservative_chunk_instances_submitted_to_GPU"
                        << "\nterrain_staging_updates=" << terrain_staging.count
                        << "\nterrain_staging_mean_ms=" << (terrain_staging.count ? terrain_staging.total / static_cast<double>(terrain_staging.count) : 0.0)
                        << "\nterrain_staging_max_ms=" << terrain_staging.maximum
                        << "\nterrain_render_async_submitted=" << terrain_render_async_diagnostics.submitted
                        << "\nterrain_render_async_completed=" << terrain_render_async_diagnostics.completed
                        << "\nterrain_render_async_accepted=" << terrain_render_async_diagnostics.accepted
                        << "\nterrain_render_async_rejected=" << terrain_render_async_diagnostics.rejected
                        << "\nterrain_render_async_failed=" << terrain_render_async_diagnostics.failed
                        << "\nterrain_render_async_cancelled=" << terrain_render_async_diagnostics.cancelled
                        << "\nterrain_render_async_pending_max=" << terrain_render_async_diagnostics.maximum_pending
                        << "\nterrain_render_async_pending_final=" << terrain_render_in_flight.size()
                        << "\nterrain_render_async_snapshot_cpu_ms=" << terrain_render_async_diagnostics.snapshot_cpu_ms
                        << "\nterrain_render_async_plan_accept_cpu_ms=" << terrain_render_async_diagnostics.plan_accept_cpu_ms
                        << "\noverview_install_updates=" << overview_install.count
                        << "\noverview_install_mean_ms=" << (overview_install.count ? overview_install.total / static_cast<double>(overview_install.count) : 0.0)
                        << "\noverview_install_max_ms=" << overview_install.maximum
                        << "\nroad_actor_updates=" << road_actor.count
                        << "\nroad_actor_mean_ms=" << (road_actor.count ? road_actor.total / static_cast<double>(road_actor.count) : 0.0)
                        << "\nroad_actor_max_ms=" << road_actor.maximum
                        << "\nrail_mesh_updates=" << rail_mesh.count
                        << "\nrail_mesh_mean_ms=" << (rail_mesh.count ? rail_mesh.total / static_cast<double>(rail_mesh.count) : 0.0)
                        << "\nrail_mesh_max_ms=" << rail_mesh.maximum
                        << "\nframe_native_ui_mean_ms=" << native_sum / n
                        << "\nframe_render_call_mean_ms=" << render_sum / n
                        << "\nframe_cap_mean_ms=" << cap_sum / n
                        << "\nframe_other_mean_ms=" << other_sum / n
                        << "\nframe_overview_prepare_mean_ms=" << overview_sum / n
                        << "\nframe_render_prewarm_mean_ms=" << prewarm_sum / n
                        << "\nframe_subtimings=overview_prepare+render_prewarm_are_included_in_other"
                        << "\nprewarm_memory_limit_bytes=" << renderer.prewarm_memory_limit()
                        << "\nprewarm_capacity_rejections=" << renderer.prewarm_capacity_rejections()
                        << "\nprewarm_runs_including_warmup=" << render_prewarm_runs
                        << "\nprewarm_deferred_frames_including_warmup=" << render_prewarm_deferred_total
                        << "\nlandscape_overview_hash=" << metro_overview_hash
                        << "\nlandscape_overview_vertices=" << metro_overview.terrain.vertices.size()
                        << "\nlandscape_overview_draws=" << renderer.frame_metrics().overview_terrain_draws
                        << "\ncamera_x=" << camera.center_x << "\ncamera_z=" << camera.center_y
                        << "\ncamera_height=" << camera.world_height << "\ncamera_pitch=" << camera.pitch
                        << "\ncamera_yaw=" << camera.yaw << "\ncamera_fov=" << camera.vertical_fov
                        << "\ncamera_target_height=" << camera.target_height
                        << "\ncamera_eye_x=" << camera.eye_position()[0]
                        << "\ncamera_eye_y=" << camera.eye_position()[1]
                        << "\ncamera_eye_z=" << camera.eye_position()[2]
                        << "\nperf_cap_60=" << perf_cap_60
                        << "\nterrain_generator=" << terrain_heightfield.config().generator_version
                        << "\nterrain_fixture=" << static_cast<int>(terrain_heightfield.config().fixture)
                        << "\nterrain_seed=" << terrain_heightfield.config().seed
                        << "\nactual_population=" << utility_world.total_population()
                        << "\nactual_city_active=" << game_active
                        << "\nweather=" << graphics::weather_state_name(weather_state)
                        << "\nphoto_mode=" << photo_mode << "\nphoto_blur=" << (photo_mode ? photo_blur : 0.0F)
                        << "\nphoto_grade=" << (photo_mode ? photo_grade : 0.0F)
                        << "\ng0_sequence_frames=" << g0_sequence_index
                        << "\nterrain_transition_capture_frames=" <<
                            terrain_transition_capture_index
                        << "\nterrain_transition_complete=" << terrain_transition_complete
                        << "\nframe_accounting=simulation+web_snapshot+native_ui+render_call+frame_cap+signed_other;GPU_not_additive"
                        << "\ntransport_async_enabled=" << visual_transport.async_enabled()
                        << "\nroad_activity_async_enabled=" << road_activity_async_enabled
                        << "\nroad_lod_active=" << static_cast<unsigned>(active_road_lod)
                        << "\nroad_lod_requested=" << static_cast<unsigned>(
                            graphics::corridor_lod_for_visual_detail(visual_road_band))
                        << "\nroad_lod_capacity_fallback=" <<
                            (active_road_lod != graphics::corridor_lod_for_visual_detail(visual_road_band) &&
                             road_lod_suppressed_signatures[road_lod_index(
                                 graphics::corridor_lod_for_visual_detail(visual_road_band))] == road_lod_signature)
                        << "\nlocal_road_layer_enabled=" << graphics::metro_draw_local_roads(
                            graphics::metro_zoom_band(camera.world_height,
                                static_cast<double>(window.width()) / std::max(1U, window.height())))
                        << "\nroad_activity_async_scope=runtime_including_warmup"
                        << "\nroad_activity_async_submitted=" << actor_async.submitted
                        << "\nroad_activity_async_completed=" << actor_async.completed
                        << "\nroad_activity_async_discarded=" << actor_async.discarded
                        << "\nroad_activity_async_expired=" << actor_async.expired
                        << "\nroad_activity_async_scene_discarded=" << actor_async.scene_discarded
                        << "\nroad_activity_async_view_discarded=" << actor_async.view_discarded
                        << "\nroad_activity_async_timestamp_discarded=" << actor_async.timestamp_discarded
                        << "\nroad_activity_async_last_vehicles=" << actor_async.last_vehicles
                        << "\nroad_activity_async_last_pedestrians=" << actor_async.last_pedestrians
                        << "\ncompact_actor_visible_last_frame=" << renderer.frame_metrics().compact_actor_visible
                        << "\ncompact_actor_culled_last_frame=" << renderer.frame_metrics().compact_actor_culled
                        << "\ncompact_actor_draws_last_frame=" << renderer.frame_metrics().compact_actor_draws
                        << "\ncompact_actor_geometry_bytes=" << renderer.frame_metrics().compact_actor_geometry_bytes
                        << "\ncompact_actor_geometry_device_bytes=" << renderer.frame_metrics().compact_actor_geometry_device_bytes
                        << "\ncompact_actor_index_source_bytes=" << renderer.frame_metrics().compact_actor_index_source_bytes
                        << "\ncompact_actor_index_stored_bytes=" << renderer.frame_metrics().compact_actor_index_stored_bytes
                        << "\ncompact_actor_shadow_near_last_frame=" << renderer.frame_metrics().compact_actor_shadow_visible[0]
                        << "\ncompact_actor_shadow_mid_last_frame=" << renderer.frame_metrics().compact_actor_shadow_visible[1]
                        << "\ncompact_actor_shadow_far_last_frame=" << renderer.frame_metrics().compact_actor_shadow_visible[2]
                        << "\nroad_activity_async_last_vertices=" << actor_async.last_vertices
                        << "\nroad_activity_async_nonempty_completed=" << actor_async.nonempty_completed
                        << "\nroad_activity_async_empty_completed=" << actor_async.empty_completed
                        << "\nroad_activity_async_actor_completed=" << actor_async.actor_completed
                        << "\nroad_activity_interpolation_candidates=" << actor_async.interpolation_candidates
                        << "\nroad_activity_interpolation_eligible=" << actor_async.interpolation_eligible
                        << "\nroad_activity_renderer_publications=" << renderer.road_actor_publications()
                        << "\nroad_activity_renderer_interpolation_eligible=" << renderer.road_actor_interpolation_eligible()
                        << "\nroad_activity_async_max_published_vehicles=" << actor_async.max_published_vehicles
                        << "\nroad_activity_async_max_published_pedestrians=" << actor_async.max_published_pedestrians
                        << "\nroad_activity_last_vehicles=" << reported_road_activity.vehicle_count
                        << "\nroad_activity_last_pedestrians=" << reported_road_activity.pedestrian_count
                        << "\nroad_activity_resident_local_actors=" << reported_road_activity.resident_local_actor_count
                        << "\nroad_activity_physical_local_actors=" << reported_road_activity.physical_local_actor_count
                        << "\nroad_activity_coarse_local_actors=" << reported_road_activity.coarse_local_actor_count
                        << "\nroad_activity_waiting_vehicles=" << reported_road_activity.waiting_vehicle_count
                        << "\nroad_activity_waiting_pedestrians=" << reported_road_activity.waiting_pedestrian_count
                        << "\nroad_activity_crossing_pedestrians=" << reported_road_activity.crossing_pedestrian_count
                        << "\nroad_activity_suppressed_visible_spawns=" << reported_road_activity.suppressed_visible_spawn_count
                        << "\nroad_activity_authored_near=" << reported_road_activity.authored_pedestrian_lod_counts[0]
                        << "\nroad_activity_authored_mid=" << reported_road_activity.authored_pedestrian_lod_counts[1]
                        << "\nroad_activity_authored_far=" << reported_road_activity.authored_pedestrian_lod_counts[2]
                        << "\nroad_activity_bounds_min_x=" << cached_road_activity_bounds.minimum_x
                        << "\nroad_activity_bounds_min_z=" << cached_road_activity_bounds.minimum_y
                        << "\nroad_activity_bounds_max_x=" << cached_road_activity_bounds.maximum_x
                        << "\nroad_activity_bounds_max_z=" << cached_road_activity_bounds.maximum_y
                        << "\nperf_city_loop=" << (arguments.find(L"--perf-city-loop") != std::wstring::npos)
                        << "\nperf_pitch_sweep=" << (arguments.find(L"--perf-pitch-sweep") != std::wstring::npos)
                        << "\nperf_zoom_sweep=" << (arguments.find(L"--perf-zoom-sweep") != std::wstring::npos)
                        << "\nperf_wide_pan=" << perf_wide_pan
                        << "\nperf_pan_speed=" << perf_pan_speed
                        << "\nperf_frozen_animation=" << perf_frozen_animation
                        << "\nperf_time_based_camera=" << perf_time_based_camera
                        << "\nperf_time_based_zoom=" << perf_time_based_zoom
                        << "\nperf_time_based_zoom_period_seconds=" << (perf_time_based_zoom ? 12.0 : 0.0)
                        << "\nperf_time_based_pan_speed=" << (perf_time_based_camera ? 7.2 : 0.0)
                        << "\nperf_time_based_pan_origin_x=" << perf_time_pan_origin_x
                        << "\nroad_activity_async_coalesced=" << actor_async.coalesced
                        << "\nroad_activity_async_queued=" << actor_async.queued
                        << "\nroad_activity_async_running=" << actor_async.running
                        << "\nroad_activity_async_scene_snapshots=" << actor_async.scene_snapshots
                        << "\nroad_activity_async_snapshot_total_ms=" << actor_async.snapshot_ms
                        << "\nroad_activity_async_worker_total_ms=" << actor_async.worker_ms
                        << "\nroad_activity_async_candidate_total_ms=" << actor_async.candidate_ms
                        << "\nroad_activity_async_separation_total_ms=" << actor_async.separation_ms
                        << "\nroad_activity_async_geometry_total_ms=" << actor_async.geometry_ms
                        << "\nroad_activity_async_route_builds=" << actor_async.route_builds
                        << "\nroad_activity_async_route_cache_hits=" << actor_async.route_cache_hits
                        << "\nroad_activity_async_centerline_builds=" << actor_async.centerline_builds
                        << "\nroad_activity_async_centerline_cache_hits=" << actor_async.centerline_cache_hits
                        << "\nroad_activity_async_max_publication_age_ms=" << actor_async.max_publication_age_ms
                        << "\ntransport_async_counter_scope=runtime_including_warmup"
                        << "\ntransport_async_submitted=" << async.submitted
                        << "\ntransport_async_completed=" << async.completed
                        << "\ntransport_async_discarded=" << async.discarded
                        << "\ntransport_async_coalesced=" << async.coalesced
                        << "\ntransport_async_pending=" << async.pending
                        << "\ntransport_async_yielded_batches=" << transport_async_yielded_batches
                        << "\ntransport_async_max_age_ticks=" << async.max_age_ticks
                        << "\ntransport_async_publication_delay_ticks=" << visual_transport.async_publication_delay_ticks()
                        << "\ntransport_async_snapshot_total_ms=" << async.snapshot_ms
                        << "\ntransport_async_solve_total_ms=" << async.solve_ms
                        << "\ntransport_async_publish_total_ms=" << async.publish_ms << '\n';
                    const auto& final_information_regions=renderer.information_region_metrics();
                    out << "info_view_requested=" << perf_info_requested_name
                        << "\ninfo_view_validated=" << (perf_info_requested && perf_accumulator.samples!=0U && perf_accumulator.info_view_validated ? 1 : 0)
                        << "\ninfo_view_transitions=" << perf_accumulator.info_view_transitions
                        << "\ninformation_region_counter_scope=runtime_including_warmup"
                        << "\ninformation_regions=" << final_information_regions.regions
                        << "\ninformation_region_cells=" << final_information_regions.cells
                        << "\ninformation_region_references=" << final_information_regions.references
                        << "\ninformation_region_bytes=" << final_information_regions.bytes
                        << "\ninformation_region_uploads=" << final_information_regions.updates
                        << "\ninformation_region_transferred_bytes=" << final_information_regions.transferred
                        << "\ninformation_regions_max=" << perf_accumulator.information_regions_max
                        << "\ninformation_region_bytes_max=" << perf_accumulator.information_bytes_max
                        << "\ninfo_view_gpu_timestamp_scope=delayed_readback_same_as_gpu_ms"
                        << "\noverlay_gpu_ms=" << perf_accumulator.overlay_gpu_ms / n << '\n';
                    for(std::size_t i=0;i<perf_info_count_names.size();++i)
                        out << "info_view_frames_" << perf_info_count_names[i] << '=' << perf_accumulator.info_view_frames[i] << '\n';
                    out << "scenario=" << scenario << "\n"
#ifdef METROPLEX_DEBUG_BUILD
                        << "build=Debug\n"
#else
                        << "build=Release\n"
#endif
                        << "width=" << window.width() << "\nheight=" << window.height()
                        << "\ngraphics=" << static_cast<int>(shipping_settings.graphics)
                        << "\nvisual_render_purpose=" << visual_tuning.get(graphics::VisualTuningId::RenderPurpose)
                        << "\nvsync=0\nframes=" << perf_accumulator.samples
                        << "\nperf_warmup_paused=" << perf_warmup_paused
                        << "\nperf_simulation_budget_override_ms=" << perf_simulation_budget_override_ms
                        << "\nperf_release_frame=" << perf_release_frame.value_or(0U)
                        << "\nperf_release_tick=" << perf_release_tick
                        << "\nmeasurement_start_tick=" << (perf_accumulator.frame_phases.empty() ? 0U : perf_accumulator.frame_phases.front().diagnostic_tick_begin)
                        << "\nmeasurement_end_tick=" << (perf_accumulator.frame_phases.empty() ? 0U : perf_accumulator.frame_phases.back().diagnostic_tick_end)
                        << "\nmeasurement_first_rendered_frame=" << (perf_accumulator.frame_phases.empty() ? 0U : perf_accumulator.frame_phases.front().diagnostic_rendered_frame)
                        << "\nwarmup_frames=" << perf_warmup_frames
                        << "\nperf_scene_capture_delay=" << perf_scene_capture_delay
                        << "\nperf_require_ready_scene=" << perf_require_ready_scene
                        << "\nperf_ready_scene_frame=" << perf_ready_scene_frame.value_or(0U)
                        << "\nperf_require_ready_building_details=" << perf_require_ready_building_details
                        << "\nperf_ready_building_detail_ready=" << perf_ready_detail.ready
                        << "\nperf_ready_building_detail_wanted=" << perf_ready_detail.wanted
                        << "\nperf_ready_building_detail_worker_idle=" << perf_ready_detail.worker_idle
                        << "\nperf_detail_streaming_skipped=" << perf_detail_streaming_skipped
                        << "\nperf_capture_building_detail_ready=" << perf_capture_detail.ready
                        << "\nperf_capture_building_detail_wanted=" << perf_capture_detail.wanted
                        << "\nperf_capture_building_detail_worker_idle=" << perf_capture_detail.worker_idle
                        << "\nwall_seconds=" << perf_accumulator.wall_seconds
                        << "\nsimulation_ticks=" << perf_accumulator.simulation_ticks
                        << "\nsimulation_seconds=" << perf_accumulator.simulation_ticks *
                            fixed_simulation_tick_seconds
                        << "\nsimulation_to_wall_ratio=" <<
                            (perf_accumulator.wall_seconds > 0.0 ?
                                perf_accumulator.simulation_ticks * fixed_simulation_tick_seconds /
                                    perf_accumulator.wall_seconds : 0.0)
                        << "\nfps=" << frame_statistics.fps
                        << "\nauthored_upload_readback_verified=" <<
                            (arguments.find(L"--perf-verify-authored-uploads") != std::wstring::npos ?
                                (renderer.verify_authored_uploads() ? 1 : 0) : -1)
                        << "\ndynamic_transport_readback_verified=" <<
                            (arguments.find(L"--perf-verify-authored-uploads") != std::wstring::npos ?
                                (renderer.verify_dynamic_transport_uploads() ? 1 : 0) : -1)
                        << "\nauthored_upload_requested_bytes=" << renderer.authored_upload_metrics().requested
                        << "\nauthored_upload_transferred_bytes=" << renderer.authored_upload_metrics().transferred
                        << "\nauthored_upload_updates=" << renderer.authored_upload_metrics().updates
                        << "\nauthored_spatial_ms=" << renderer.authored_upload_metrics().spatial_ms
                        << "\nauthored_spatial_reused=" << renderer.authored_upload_metrics().spatial_reused
                        << "\nauthored_spatial_rebuilt=" << renderer.authored_upload_metrics().spatial_rebuilt
                        << "\nshadow_cache_unit=cascade_slice"
                        << "\nshadow_static_depth_bytes=" <<
                            renderer.static_shadow_depth_bytes()
                        << "\nshadow_cache_reused=" << renderer.authored_upload_metrics().shadow_reused
                        << "\nshadow_cache_rendered=" << renderer.authored_upload_metrics().shadow_rendered
                        << "\nshadow_cache_reuse_ratio=" <<
                            (renderer.authored_upload_metrics().shadow_reused +
                                renderer.authored_upload_metrics().shadow_rendered > 0U ?
                                static_cast<double>(renderer.authored_upload_metrics().shadow_reused) /
                                    static_cast<double>(renderer.authored_upload_metrics().shadow_reused +
                                        renderer.authored_upload_metrics().shadow_rendered) : 0.0)
                        << "\nshadow_cache_legacy_comparison=pre-cascade counters were frame units; multiply both legacy counts by active cascade count before comparing totals; ratio is unchanged"
                        << "\nfps_definition=frames/wall_seconds"
                        << "\nframe_time_p95_ms=" << frame_statistics.p95_ms
                        << "\nframe_time_p99_ms=" << frame_statistics.p99_ms
                        << "\npercentile_definition=nearest_rank_ceil_p_times_N"
                        << "\nfps_1p_low=" << frame_statistics.one_percent_low
                        << "\nfps_1p_low_definition=1000/mean_slowest_ceil_N_times_0.01_frame_ms"
                        << "\nbuild_commit=" << METROPLEX_BUILD_COMMIT
                        << "\nbuild_dirty=" << METROPLEX_BUILD_DIRTY
                        << "\ngpu=" << renderer.adapter_name()
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                        << "\nweb_ui_enabled=" << web_ui_enabled
#else
                        << "\nweb_ui_enabled=0"
#endif
                        << "\nui_draw_calls=" << metrics.ui_draw_calls
                        << "\nrequested_speed_at_end=" << static_cast<unsigned>(ui::simulation_speed_multiplier(player_ui.speed))
                        << "\nrequested_simulation_seconds=" << perf_accumulator.requested_simulation_seconds
                        << "\nsimulation_completion_ratio=" << (perf_accumulator.requested_simulation_seconds > 0 ?
                            perf_accumulator.simulation_ticks * fixed_simulation_tick_seconds / perf_accumulator.requested_simulation_seconds : 0)
                        << "\ncpu_ms=" << perf_accumulator.cpu_ms / n
                        << "\ngpu_ms=" << perf_accumulator.gpu_ms / n
                        << "\ngpu_budget_target_ms=" << visual_tuning.get(graphics::VisualTuningId::GpuTimeBudgetMs)
                        << "\ngpu_budget_final_tier=" << renderer.gpu_budget_status().tier
                        << "\ngpu_budget_tier_0_frames=" << perf_accumulator.gpu_budget_tier_frames[0]
                        << "\ngpu_budget_tier_1_frames=" << perf_accumulator.gpu_budget_tier_frames[1]
                        << "\ngpu_budget_tier_2_frames=" << perf_accumulator.gpu_budget_tier_frames[2]
                        << "\ngpu_budget_tier_3_frames=" << perf_accumulator.gpu_budget_tier_frames[3]
                        << "\ndynamic_resolution_target_ms=" << visual_tuning.get(graphics::VisualTuningId::DynamicResolutionTargetMs)
                        << "\ndynamic_resolution_active_frames=" << perf_accumulator.dynamic_resolution_active_frames
                        << "\nrender_scale_mean=" << perf_accumulator.render_scale_sum / n
                        << "\nrender_scale_minimum=" << perf_accumulator.render_scale_minimum
                        << "\nrender_scale_reduced_frames=" << perf_accumulator.render_scale_reduced_frames
                        << "\nrender_scale_changes=" << perf_accumulator.render_scale_changes
                        << "\ngpu_budget_final_detail_scale=" << renderer.gpu_budget_status().detail_scale
                        << "\ngpu_budget_final_material_scale=" << renderer.gpu_budget_status().material_scale
                        << "\ngpu_budget_final_post_scale=" << renderer.gpu_budget_status().post_scale
                        << "\ngpu_budget_final_shadow_cascades=" << renderer.gpu_budget_status().shadow_cascades
                        << "\ngpu_shadow_ms=" << perf_accumulator.gpu_phase_ms[0] / n
                        << "\ngpu_shadow_static_ms=" << perf_accumulator.gpu_shadow_detail_ms[0] / n
                        << "\ngpu_shadow_copy_ms=" << perf_accumulator.gpu_shadow_detail_ms[1] / n
                        << "\ngpu_shadow_dynamic_ms=" << perf_accumulator.gpu_shadow_detail_ms[2] / n
                        << "\ngpu_shadow_near_ground_ms=" << perf_accumulator.gpu_shadow_near_detail_ms[0] / n
                        << "\ngpu_shadow_near_roads_ms=" << perf_accumulator.gpu_shadow_near_detail_ms[1] / n
                        << "\ngpu_shadow_near_foliage_ms=" << perf_accumulator.gpu_shadow_near_detail_ms[2] / n
                        << "\ngpu_shadow_near_authored_ms=" << perf_accumulator.gpu_shadow_near_detail_ms[3] / n
                        << "\ngpu_shadow_near_detail_ms=" << perf_accumulator.gpu_shadow_near_detail_ms[4] / n
                        << "\nshadow_static_redraw_cascades_per_frame=" <<
                            static_cast<double>(perf_accumulator.shadow_static_redraw_cascades) / n
                        << "\nshadow_live_refresh_cascades_per_frame=" <<
                            static_cast<double>(perf_accumulator.shadow_live_refresh_cascades) / n
                        << "\nstatic_shadow_bind_enabled=" << (perf_accumulator.static_shadow_bind_enabled_frames == perf_accumulator.samples)
                        << "\nvisible_water_gate_enabled=" << (perf_accumulator.visible_water_gate_enabled_frames == perf_accumulator.samples)
                        << "\nstatic_shadow_bind_enabled_frames=" << perf_accumulator.static_shadow_bind_enabled_frames
                        << "\nspecialized_terrain_enabled_frames=" << perf_accumulator.specialized_terrain_enabled_frames
                        << "\nspecialized_terrain_selected_frames=" << perf_accumulator.specialized_terrain_selected_frames
                        << "\nperspective_temporal_enabled_frames=" << perf_accumulator.perspective_temporal_enabled_frames
                        << "\nperspective_temporal_selected_frames=" << perf_accumulator.perspective_temporal_selected_frames
                        << "\nnormal_composite_selected_frames=" << perf_accumulator.normal_composite_selected_frames
                        << "\nground_air_lut_selected_frames=" << perf_accumulator.ground_air_lut_selected_frames
                        << "\ncloud_volume_lut_selected_frames=" << perf_accumulator.cloud_volume_lut_selected_frames
                        << "\nvirtual_material_selected_frames=" << perf_accumulator.virtual_material_selected_frames
                        << "\nvirtual_material_fill_count=" << perf_accumulator.virtual_material_fill_count
                        << "\nvirtual_material_invalidations=" << perf_accumulator.virtual_material_invalidations
                        << "\nvirtual_material_cached_triangles=" << perf_accumulator.virtual_material_cached_triangles
                        << "\nvirtual_material_fallback_triangles=" << perf_accumulator.virtual_material_fallback_triangles
                        << "\nvirtual_material_bytes_peak=" << perf_accumulator.virtual_material_bytes_peak
                        << "\nterrain_material_cache_enabled_frames=" << perf_accumulator.terrain_material_cache_enabled_frames
                        << "\nterrain_material_cache_hit_frames=" << perf_accumulator.terrain_material_cache_hit_frames
                        << "\nterrain_material_cache_fill_frames=" << perf_accumulator.terrain_material_cache_fill_frames
                        << "\nterrain_material_cache_invalidated_frames=" << perf_accumulator.terrain_material_cache_invalidated_frames
                        << "\nterrain_material_cache_bytes_peak=" << perf_accumulator.terrain_material_cache_bytes_peak
                        << "\nwater_predication_enabled_frames=" << perf_accumulator.water_predication_enabled_frames
                        << "\nwater_predication_issued_frames=" << perf_accumulator.water_predication_issued_frames
                        << "\nwater_predication_result_valid_frames=" << perf_accumulator.water_predication_result_valid_frames
                        << "\nwater_predication_result_visible_frames=" << perf_accumulator.water_predication_result_visible_frames
                        << "\nwater_occlusion_query_draws=" << perf_accumulator.water_occlusion_query_draws
                        << "\ncontinuous_water_cull_enabled_frames=" << perf_accumulator.continuous_water_cull_enabled_frames
                        << "\ncontinuous_water_source_indices=" << perf_accumulator.continuous_water_source_indices
                        << "\ncontinuous_water_visible_indices=" << perf_accumulator.continuous_water_visible_indices
                        << "\nvisible_water_gate_enabled_frames=" << perf_accumulator.visible_water_gate_enabled_frames
                        << "\nshadow_dynamic_caster_cascades=" << perf_accumulator.shadow_dynamic_caster_cascades
                        << "\nshadow_static_bind_cascades=" << perf_accumulator.shadow_static_bind_cascades
                        << "\nwater_visible_page_candidates=" << perf_accumulator.water_visible_page_candidates
                        << "\nwater_scene_copy_passes=" << perf_accumulator.water_scene_copy_passes
                        << "\nglass_scene_copy_frames=" << perf_accumulator.glass_scene_copy_frames
                        << "\nwater_empty_passes_skipped=" << perf_accumulator.water_empty_passes_skipped
                        << "\ngpu_terrain_roads_ms=" << perf_accumulator.gpu_phase_ms[1] / n
                        << "\ngpu_buildings_ms=" << perf_accumulator.gpu_phase_ms[2] / n
                        << "\ngpu_water_ms=" << perf_accumulator.gpu_phase_ms[3] / n
                        << "\ngpu_water_copy_ms=" << perf_accumulator.gpu_water_copy_ms / n
                        << "\ngpu_water_draw_ms=" << perf_accumulator.gpu_water_draw_ms / n
                        << "\ngpu_post_ms=" << perf_accumulator.gpu_phase_ms[4] / n
                        << "\ngpu_native_ui_ms=" << perf_accumulator.gpu_phase_ms[5] / n
                        << "\ngpu_early_buildings_ms=" << perf_accumulator.gpu_scene_detail_ms[0] / n
                        << "\ngpu_early_building_prepass_ms=" << perf_accumulator.gpu_early_building_prepass_ms / n
                        << "\ngpu_early_building_color_ms=" << perf_accumulator.gpu_early_building_detail_ms[0] / n
                        << "\ngpu_early_fallback_depth_ms=" << perf_accumulator.gpu_early_building_detail_ms[1] / n
                        << "\ngpu_early_building_mesh_ms=" << perf_accumulator.gpu_early_building_color_detail_ms[0] / n
                        << "\ngpu_early_building_tiles_ms=" << perf_accumulator.gpu_early_building_color_detail_ms[1] / n
                        << "\ngpu_early_building_wind_ms=" << perf_accumulator.gpu_early_building_color_detail_ms[2] / n
                        << "\ngpu_terrain_detail_ms=" << perf_accumulator.gpu_ground_detail_ms[0] / n
                        << "\ngpu_roads_transport_ms=" << perf_accumulator.gpu_ground_detail_ms[1] / n
                        << "\ngpu_transport_opaque_ms=" << perf_accumulator.gpu_transport_split_ms[0] / n
                        << "\ngpu_road_pages_ms=" << perf_accumulator.gpu_transport_split_ms[1] / n
                        << "\ngpu_vegetation_ms=" << perf_accumulator.gpu_scene_detail_ms[1] / n
                        << "\ngpu_foliage_prepass_ms=" << perf_accumulator.gpu_foliage_prepass_ms / n
                        << "\ngpu_vegetation_riparian_ms=" << perf_accumulator.gpu_vegetation_split_ms[0] / n
                        << "\ngpu_vegetation_near_grass_ms=" << perf_accumulator.gpu_vegetation_split_ms[1] / n
                        << "\ngpu_vegetation_trees_ms=" << perf_accumulator.gpu_vegetation_split_ms[2] / n
                        << "\nvegetation_riparian_triangles=" << perf_accumulator.vegetation_split_triangles[0] / n
                        << "\nvegetation_near_grass_triangles=" << perf_accumulator.vegetation_split_triangles[1] / n
                        << "\nvegetation_tree_triangles=" << perf_accumulator.vegetation_split_triangles[2] / n
                        << "\nvegetation_color_instances_mean=" << perf_accumulator.vegetation_color_instances / n
                        << "\nterrain_material_cache_early_occluder_frames=" << perf_accumulator.terrain_material_cache_early_occluder_frames
                        << "\ngpu_late_buildings_ms=" << perf_accumulator.gpu_scene_detail_ms[2] / n
                        << "\ngpu_glass_ms=" << perf_accumulator.gpu_scene_detail_ms[3] / n
                        << "\ngpu_glass_transport_ms=" << perf_accumulator.gpu_glass_detail_ms[0] / n
                        << "\ngpu_glass_parked_ms=" << perf_accumulator.gpu_glass_detail_ms[1] / n
                        << "\ngpu_glass_authored_ms=" << perf_accumulator.gpu_glass_detail_ms[2] / n
                        << "\ngpu_post_ao_ms=" << perf_accumulator.gpu_post_detail_ms[0] / n
                        << "\ngpu_post_temporal_ms=" << perf_accumulator.gpu_post_detail_ms[1] / n
                        << "\ngpu_post_bloom_ms=" << perf_accumulator.gpu_post_detail_ms[2] / n
                        << "\ngpu_post_composite_ms=" << perf_accumulator.gpu_post_detail_ms[3] / n
                        << "\ngpu_post_cloud_lut_ms=" << perf_accumulator.gpu_post_composite_detail_ms[0] / n
                        << "\ngpu_post_ground_air_lut_ms=" << perf_accumulator.gpu_post_composite_detail_ms[1] / n
                        << "\ngpu_post_tonemap_ms=" << perf_accumulator.gpu_post_composite_detail_ms[2] / n
                        << "\nsim_ms=" << perf_accumulator.sim_ms / n
                        << "\nsim_rail_ms=" << perf_accumulator.sim_rail_ms / n
                        << "\nsim_routing_ms=" << perf_accumulator.sim_routing_ms / n
                        << "\nsim_economy_ms=" << perf_accumulator.sim_economy_ms / n
                        << "\nsim_economy_labor_ms=" << perf_accumulator.sim_inner_ms[0] / n
                        << "\nsim_economy_production_ms=" << perf_accumulator.sim_inner_ms[1] / n
                        << "\nsim_economy_demand_ms=" << perf_accumulator.sim_inner_ms[2] / n
                        << "\nsim_economy_market_ms=" << perf_accumulator.sim_inner_ms[3] / n
                        << "\nsim_economy_trade_ms=" << perf_accumulator.sim_inner_ms[4] / n
                        << "\nsim_economy_validation_ms=" << perf_accumulator.sim_inner_ms[5] / n
                        << "\nsim_economy_infrastructure_ms=" << perf_accumulator.sim_inner_ms[6] / n
                        << "\nsim_economy_household_firm_ms=" << perf_accumulator.sim_inner_ms[7] / n
                        << "\nsim_parcel_evaluate_ms=" << perf_accumulator.sim_inner_ms[8] / n
                        << "\nsim_building_evaluate_ms=" << perf_accumulator.sim_inner_ms[9] / n
                        << "\nsim_parcel_aggregate_ms=" << perf_accumulator.sim_inner_ms[10] / n
                        << "\nsim_parcel_metrics_ms=" << perf_accumulator.sim_inner_ms[11] / n
                        << "\nsim_parcel_hash_ms=" << perf_accumulator.sim_inner_ms[12] / n
                        << "\nsim_parcel_validation_ms=" << perf_accumulator.sim_inner_ms[13] / n
                        << "\nsim_utility_ms=" << perf_accumulator.sim_utility_ms / n
                        << "\nsim_housing_ms=" << perf_accumulator.sim_housing_ms / n
                        << "\nsim_goods_ms=" << perf_accumulator.sim_goods_ms / n
                        << "\nsim_migration_ms=" << perf_accumulator.sim_migration_ms / n
                        << "\nsim_land_use_ms=" << perf_accumulator.sim_land_use_ms / n
                        << "\nsim_civic_development_ms=" << perf_accumulator.sim_civic_development_ms / n
                        << "\nsim_parcel_projection_ms=" << perf_accumulator.sim_parcel_projection_ms / n
                        << "\nsim_parcel_updates_ms=" << perf_accumulator.sim_parcel_updates_ms / n
                        << "\nsim_visual_projection_ms=" << perf_accumulator.sim_visual_projection_ms / n
                        << "\nsim_visual_utility_ms=" << perf_accumulator.sim_visual_utility_ms / n
                        << "\nsim_visual_rebuild_ms=" << perf_accumulator.sim_visual_rebuild_ms / n
                        << "\nsim_visual_prepare_ms=" << perf_accumulator.sim_visual_prepare_ms / n
                        << "\nsim_visual_equal_ms=" << perf_accumulator.sim_visual_equal_ms / n
                        << "\nsim_visual_materialize_ms=" << perf_accumulator.sim_visual_materialize_ms / n
                        << "\nsim_visual_append_upload_ms=" << perf_accumulator.sim_visual_append_upload_ms / n
                        << "\nsim_outcomes_finance_ms=" << perf_accumulator.sim_outcomes_finance_ms / n
                        << "\nsim_session_ms=" << perf_accumulator.sim_session_ms / n
                        << "\napi_draw_calls=" << perf_accumulator.api_draw_calls / n
                        << "\nglass_range_cull_active_frames=" << perf_accumulator.glass_range_cull_active_frames
                        << "\nglass_range_candidates=" << perf_accumulator.glass_range_candidates / n
                        << "\nglass_range_culled=" << perf_accumulator.glass_range_culled / n
                        << "\nglass_range_conservative=" << perf_accumulator.glass_range_conservative / n
                        << "\nglass_enumeration_ms=" << perf_accumulator.glass_enumeration_ms / n
                        << "\nglass_cull_ms=" << perf_accumulator.glass_cull_ms / n
                        << "\nglass_sort_ms=" << perf_accumulator.glass_sort_ms / n
                        << "\nglass_submit_ms=" << perf_accumulator.glass_submit_ms / n
                        << "\nglass_indirect_calls=" << perf_accumulator.glass_indirect_calls / n
                        << "\nglass_indirect_commands=" << perf_accumulator.glass_indirect_commands / n
                        << "\nglass_indirect_bytes=" << perf_accumulator.glass_indirect_bytes / n
                        << "\nglass_indirect_fallback_frames=" << perf_accumulator.glass_indirect_fallback_frames
                        << "\nglass_blocks_tested=" << perf_accumulator.glass_blocks_tested / n
                        << "\nglass_bulk_culled_ranges=" << perf_accumulator.glass_bulk_culled_ranges / n
                        << "\nglass_bulk_accepted_ranges=" << perf_accumulator.glass_bulk_accepted_ranges / n
                        << "\nglass_bulk_depth_proven_ranges=" << perf_accumulator.glass_bulk_depth_proven_ranges / n
                        << "\nglass_sort_cache_used_frames=" << perf_accumulator.glass_sort_cache_used_frames
                        << "\nglass_sort_cache_fallback_frames=" << perf_accumulator.glass_sort_cache_fallback_frames
                        << "\nmaterial_requests_cpu_ms=" << perf_accumulator.material_requests_cpu_ms / n
                        << "\nmaterial_stage_cpu_ms=" << perf_accumulator.material_stage_cpu_ms / n
                        << "\nmaterial_descriptors_cpu_ms=" << perf_accumulator.material_descriptors_cpu_ms / n
                        << "\nglass_binding_runs=" << perf_accumulator.glass_binding_runs / n
                        << "\nglass_binding_run_ranges=" << perf_accumulator.glass_binding_run_ranges / n
                        << "\nglass_binding_single_draw_runs=" << perf_accumulator.glass_binding_single_draw_runs / n
                        << "\nglass_logical_draws=" << perf_accumulator.glass_logical_draws / n
                        << "\nglass_far_blocks=" << perf_accumulator.glass_far_blocks / n
                        << "\nglass_far_ranges=" << perf_accumulator.glass_far_ranges / n
                        << "\nglass_far_draws=" << perf_accumulator.glass_far_draws / n
                        << "\nglass_binding_run_max=" << perf_accumulator.glass_binding_run_max
                        << "\nglass_binding_run_draw_max=" << perf_accumulator.glass_binding_run_draw_max
                        << "\napi_draw_mismatch_frames=" << perf_accumulator.api_draw_mismatch_frames
                        << "\nshadow_depth_copy_commands=" << perf_accumulator.shadow_depth_copy_commands / n
                        << "\nshadow_raster_copy_slices=" << perf_accumulator.shadow_raster_copy_slices / n
                        << "\napi_draw_shadow_static=" << perf_accumulator.api_draw_passes[0] / n
                        << "\napi_draw_shadow_live=" << perf_accumulator.api_draw_passes[1] / n
                        << "\napi_draw_shadow_copy=" << perf_accumulator.api_draw_passes[2] / n
                        << "\napi_draw_building_mesh=" << perf_accumulator.api_draw_passes[3] / n
                        << "\napi_draw_building_tiles=" << perf_accumulator.api_draw_passes[4] / n
                        << "\napi_draw_building_wind=" << perf_accumulator.api_draw_passes[5] / n
                        << "\napi_draw_terrain=" << perf_accumulator.api_draw_passes[6] / n
                        << "\napi_draw_transport_base=" << perf_accumulator.api_draw_passes[7] / n
                        << "\napi_draw_transport_opaque=" << perf_accumulator.api_draw_passes[8] / n
                        << "\napi_draw_transport_transparent=" << perf_accumulator.api_draw_passes[9] / n
                        << "\napi_draw_roads=" << perf_accumulator.api_draw_passes[10] / n
                        << "\napi_draw_vegetation=" << perf_accumulator.api_draw_passes[11] / n
                        << "\napi_draw_details=" << perf_accumulator.api_draw_passes[12] / n
                        << "\napi_draw_instances=" << perf_accumulator.api_draw_passes[13] / n
                        << "\napi_draw_glass=" << perf_accumulator.api_draw_passes[14] / n
                        << "\napi_draw_water=" << perf_accumulator.api_draw_passes[15] / n
                        << "\napi_draw_post=" << perf_accumulator.api_draw_passes[16] / n
                        << "\napi_draw_ui=" << perf_accumulator.api_draw_passes[17] / n
                        << "\napi_draw_other=" << perf_accumulator.api_draw_passes[18] / n
                        << "\ndraw_calls=" << perf_accumulator.draw_calls / n
                        << "\ninstance_draws=" << perf_accumulator.instance_draws / n
                        << "\ntriangles=" << perf_accumulator.triangles / n
                        << "\nupload_bytes=" << perf_accumulator.upload_bytes / n
                        << "\nrebuild_count=" << perf_accumulator.rebuild_count / n
                        << "\nvisible_instances=" << perf_accumulator.visible_instances / n
                        << "\nresident_instances=" << perf_accumulator.resident_instances / n
                        << "\nauthored_building_instances_sample_mean=" << perf_accumulator.authored_instances / n
                        << "\nfixture_representation_mismatch_frames=" << perf_accumulator.fixture_representation_mismatch_frames
                        << "\nculled_instances=" << perf_accumulator.culled_instances / n
                        << "\ninstance_batches=" << perf_accumulator.instance_batches / n
                        << "\nvisible_terrain_pages=" << perf_accumulator.terrain_pages / n
                        << "\nvisible_road_pages=" << perf_accumulator.road_pages / n
                        << "\nvisible_building_pages=" << perf_accumulator.building_pages / n
                        << "\nused_buffer_bytes=" << perf_accumulator.used_bytes / n
                        << "\nallocated_buffer_bytes=" << perf_accumulator.allocated_bytes / n << "\n";
                    out << "near_grass_submitted=" << near_grass_submitted
                        << "\nnear_grass_discarded=" << near_grass_discarded
                        << "\nnear_grass_snapshot_max_ms=" << near_grass_snapshot_max_ms
                        << "\nnear_grass_worker_max_ms=" << near_grass_worker_max_ms << '\n';
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                    out << "web_snapshot_full_bytes=" << web_snapshot_full_bytes
                        << "\nweb_snapshot_posted_bytes=" << web_snapshot_posted_bytes
                        << "\nweb_snapshot_full_posts=" << web_snapshot_full_posts
                        << "\nweb_snapshot_delta_posts=" << web_snapshot_delta_posts << '\n';
#endif
                    constexpr std::array<std::string_view, 6> shadow_reason_names{
                        "cold", "configuration", "light", "static_geometry", "foliage", "buildings"};
                    for (std::size_t cascade = 0; cascade < 3; ++cascade)
                        for (std::size_t reason = 0; reason < shadow_reason_names.size(); ++reason)
                            out << "shadow_cascade_" << cascade << "_" << shadow_reason_names[reason]
                                << "_frames=" << perf_accumulator.shadow_invalidation_counts[cascade][reason] << '\n';
                    if (perf_ui_soak) {
                        out << "autosave_requests=" << background_autosave_requests
                            << "\nautosave_successes=" << background_autosave_successes
                            << "\nautosave_failures=" << background_autosave_failures
                            << "\nautosave_last_capture_ms=" << background_autosave_last_capture_ms
                            << "\nautosave_last_write_ms=" << background_autosave_last_write_ms
                            << "\nautosave_max_capture_ms=" << background_autosave_max_capture_ms
                            << "\nautosave_max_write_ms=" << background_autosave_max_write_ms << "\n";
                        out << "experience_requested=" << experience_acceptance
                            << "\nexperience_course_requested=" << experience_course
                            << "\nexperience_first_resident_tick=" << experience.first_resident_tick
                            << "\nexperience_saved_population=" << experience.saved_population
                            << "\nexperience_save_reloaded=" << experience.reloaded
                            << "\nexperience_course_stage=" <<
                                experience_course_stage_name(experience.course_stage)
                            << "\nexperience_course_completed=" <<
                                (experience.course_stage == ExperienceCourseStage::Completed)
                            << "\nexperience_course_final_saved=" << experience.final_saved
                            << "\nexperience_course_final_save_id=" << experience.final_save_id
                            << "\nexperience_course_ui_actions=" << experience.ui_actions
                            << "\nexperience_course_world_clicks=" << experience.world_clicks
                            << "\nexperience_tutorial_step=" <<
                                static_cast<unsigned>(game_session.tutorial().current)
                            << "\nexperience_tutorial_completed=" << game_session.tutorial().completed
                            << "\nexperience_final_civics=" << visual_civic.facilities().size()
                            << "\nexperience_final_stations=" << rail_network.stations().size()
                            << "\nexperience_final_depots=" << rail_network.depots().size()
                            << "\nexperience_final_rail_edges=" << rail_network.edges().size()
                            << "\nexperience_final_services=" << rail_network.services().size()
                            << "\nexperience_final_population=" << utility_world.total_population()
                            << "\nexperience_final_cash=" << visual_finance.cash_balance() << "\n";
                        out << "building_lifecycle_requested=" << perf_building_lifecycle_test
                            << "\nbuilding_lifecycle_forced_permits=" << perf_building_lifecycle_test
                            << "\nlegacy_building_updates=" << perf_legacy_building_updates
                            << "\nbuilding_lifecycle_completed=" << building_lifecycle_probe.completed
                            << "\nbuilding_lifecycle_waves=" << building_lifecycle_probe.waves
                            << "\nbuilding_lifecycle_starts=" << building_lifecycle_probe.starts
                            << "\nbuilding_lifecycle_progressed=" << building_lifecycle_probe.progressed
                            << "\nbuilding_lifecycle_completions=" << building_lifecycle_probe.completions
                            << "\nbuilding_lifecycle_started_seconds=" << building_lifecycle_probe.started_seconds
                            << "\nbuilding_lifecycle_completed_seconds=" << building_lifecycle_probe.completed_seconds
                            << "\nbuilding_lifecycle_frame_max_ms=" << building_lifecycle_probe.frame_max_ms
                            << "\nbuilding_lifecycle_projection_max_ms=" << building_lifecycle_probe.projection_max_ms
                            << "\nbuilding_lifecycle_rebuild_max_ms=" << building_lifecycle_probe.rebuild_max_ms << '\n';
                        for (std::size_t index = 0U; index < building_lifecycle_probe.sites.size(); ++index) {
                            const auto& site = building_lifecycle_probe.sites[index];
                            out << "building_lifecycle_id_" << index << '=' << site.building.id
                                << "\nbuilding_lifecycle_parcel_" << index << '=' << site.parcel.id << '\n';
                        }
                        out << "construction_cycle_requested=" << (perf_construction_cycle ? 1 : 0)
                            << "\nconstruction_cycle_completed=" <<
                                (construction_acceptance.stage == ConstructionAcceptanceStage::Completed ? 1 : 0)
                            << "\nconstruction_cycle_stage=" <<
                                construction_stage_name(construction_acceptance.stage)
                            << "\nconstruction_ui_clicks=" << construction_acceptance.ui_clicks
                            << "\nconstruction_parameter_checks=" << construction_acceptance.parameter_checks
                            << "\nconstruction_world_clicks=" << construction_acceptance.world_clicks
                            << "\nconstruction_road_built=" << construction_acceptance.road_built
                            << "\nconstruction_zone_built=" << construction_acceptance.zone_built
                            << "\nconstruction_civic_built=" << construction_acceptance.civic_built
                            << "\nconstruction_station_built=" << construction_acceptance.station_built
                            << "\nconstruction_track_built=" << construction_acceptance.track_built
                            << "\nconstruction_road_segments_added=" <<
                                construction_acceptance.road_segments_added
                            << "\nconstruction_rail_edges_added=" <<
                                construction_acceptance.rail_edges_added
                            << "\nconstruction_zones_removed=" <<
                                construction_acceptance.zones_removed
                            << "\nconstruction_save_reloaded=" << construction_acceptance.save_reloaded
                            << "\nconstruction_history_roundtrip=" << construction_acceptance.history_roundtrip
                            << "\nconstruction_saved_hash=" <<
                                construction_acceptance.saved_authoritative_hash
                            << "\nconstruction_reloaded_hash=" <<
                                construction_acceptance.reloaded_authoritative_hash << "\n";
                    }
                    auto slow_frames = perf_accumulator.frame_samples;
                    std::stable_sort(slow_frames.begin(), slow_frames.end(),
                        [](const auto& left, const auto& right) {
                            return left.frame_ms > right.frame_ms;
                        });
                    const auto reported_slow_frames = std::min<std::size_t>(
                        8U, slow_frames.size());
                    for (std::size_t index = 0U; index < reported_slow_frames; ++index) {
                        const auto& sample = slow_frames[index];
                        out << "slow_frame_" << index << "_ms=" << sample.frame_ms
                            << "\nslow_frame_" << index << "_cpu_ms=" << sample.cpu_ms
                            << "\nslow_frame_" << index << "_gpu_ms=" << sample.gpu_ms
                            << "\nslow_frame_" << index << "_wait_ms=" << sample.wait_ms
                            << "\nslow_frame_" << index << "_present_ms=" << sample.present_ms
                            << "\nslow_frame_" << index << "_simulation_ms=" << sample.simulation_ms
                            << "\nslow_frame_" << index << "_simulation_goods_ms="
                            << sample.simulation_goods_ms
                            << "\nslow_frame_" << index << "_simulation_economy_ms="
                            << sample.simulation_economy_ms
                            << "\nslow_frame_" << index << "_simulation_utility_ms="
                            << sample.simulation_utility_ms
                            << "\nslow_frame_" << index << "_simulation_housing_ms="
                            << sample.simulation_housing_ms
                            << "\nslow_frame_" << index << "_simulation_migration_ms="
                            << sample.simulation_migration_ms
                            << "\nslow_frame_" << index << "_simulation_land_use_ms="
                            << sample.simulation_land_use_ms
                            << "\nslow_frame_" << index << "_simulation_civic_ms="
                            << sample.simulation_civic_ms
                            << "\nslow_frame_" << index << "_simulation_parcel_projection_ms="
                            << sample.simulation_parcel_projection_ms
                            << "\nslow_frame_" << index << "_simulation_parcel_updates_ms="
                            << sample.simulation_parcel_updates_ms
                            << "\nslow_frame_" << index << "_simulation_visual_projection_ms="
                            << sample.simulation_visual_projection_ms
                            << "\nslow_frame_" << index << "_goods_production_ms="
                            << sample.goods_production_ms
                            << "\nslow_frame_" << index << "_goods_allocation_ms="
                            << sample.goods_allocation_ms
                            << "\nslow_frame_" << index << "_goods_assignment_ms="
                            << sample.goods_assignment_ms
                            << "\nslow_frame_" << index << "_goods_route_searches="
                            << sample.goods_route_searches
                            << "\nslow_frame_" << index << "_goods_od_pairs="
                            << sample.goods_od_pairs
                            << "\nslow_frame_" << index << "_transport_generation_ms="
                            << sample.transport_generation_ms
                            << "\nslow_frame_" << index << "_transport_assignment_ms="
                            << sample.transport_assignment_ms
                            << "\nslow_frame_" << index << "_transport_accessibility_ms="
                            << sample.transport_accessibility_ms
                            << "\nslow_frame_" << index << "_transport_od_pairs="
                            << sample.transport_od_pairs
                            << "\nslow_frame_" << index << "_transport_unique_origins="
                            << sample.transport_unique_origins
                            << "\nslow_frame_" << index << "_transport_path_searches="
                            << sample.transport_path_searches
                            << "\nslow_frame_" << index << "_transport_candidate_pairs="
                            << sample.transport_candidate_pairs
                            << "\nslow_frame_" << index << "_congestion_iterations="
                            << sample.congestion_iterations
                            << "\nslow_frame_" << index << "_congestion_total_ms="
                            << sample.congestion_total_ms
                            << "\nslow_frame_" << index << "_congestion_assignment_ms="
                            << sample.congestion_assignment_ms
                            << "\nslow_frame_" << index << "_congestion_routing_ms="
                            << sample.congestion_routing_ms
                            << "\nslow_frame_" << index << "_congestion_cost_update_ms="
                            << sample.congestion_cost_update_ms
                            << "\nslow_frame_" << index << "_congestion_flow_blend_ms="
                            << sample.congestion_flow_blend_ms
                            << "\nslow_frame_" << index << "_congestion_error="
                            << sample.congestion_error
                            << "\nslow_frame_" << index << "_congestion_rerouted_pairs="
                            << sample.congestion_rerouted_pairs
                            << "\nslow_frame_" << index << "_congestion_max_vc="
                            << sample.congestion_max_vc
                            << "\nslow_frame_" << index << "_upload_bytes=" << sample.upload_bytes
                            << "\nslow_frame_" << index << "_rebuild_count=" << sample.rebuild_count
                            << "\n";
                    }
                    if (train_cab_view || playable_city_cab_demo) {
                        out << "cab_pose_updates=" << cab_soak_diagnostics.pose_updates
                            << "\ncab_lost_pose_ticks=" << cab_soak_diagnostics.lost_pose_ticks
                            << "\ncab_teleport_count=" << cab_soak_diagnostics.teleport_count
                            << "\ncab_instant_reversal_count=" <<
                                cab_soak_diagnostics.instant_reversal_count
                            << "\ncab_maximum_pose_step_metres=" <<
                                cab_soak_diagnostics.maximum_pose_step_metres
                            << "\ncab_maximum_heading_step_degrees=" <<
                                cab_soak_diagnostics.maximum_heading_step_degrees << "\n";
                    }
                    if (benchmark_city_population > 0U) {
                        std::array<std::uint64_t, 4U> fixture_use_counts{};
                        for (const auto& building : parcel_buildings.buildings()) {
                            switch (building.land_use) {
                            case building::BuildingUse::Residential: ++fixture_use_counts[0]; break;
                            case building::BuildingUse::Commercial: ++fixture_use_counts[1]; break;
                            case building::BuildingUse::Industrial: ++fixture_use_counts[2]; break;
                            case building::BuildingUse::Office: ++fixture_use_counts[3]; break;
                            default: break;
                            }
                        }
                        out << "target_population=" << benchmark_city_population
                            << "\nfixture_name=" << game_session.rules().city_name
                            << "\nfixture_initial_residents=" << (playable_city_settlement ? playable_city_settlement->residents:benchmark_city_population)
                            << "\nfixture_initial_jobs=" << (playable_city_settlement ? playable_city_settlement->jobs:0U)
                            << "\nfixture_game_mode=" <<
                                (game_session.rules().mode == game::GameMode::Sandbox ?
                                    "sandbox" : game_session.rules().mode == game::GameMode::Demo ?
                                        "demo" : "standard")
                            << "\nfixture_all_tools_unlocked=" <<
                                (game_session.unlocked().size() ==
                                    static_cast<std::size_t>(game::UnlockId::Count) ? 1 : 0)
                            << "\nfixture_civic_unlocked=" <<
                                (game_session.is_unlocked(game::UnlockId::CivicServices) ? 1 : 0)
                            << "\nfixture_population=" << utility_world.total_population()
                            << "\nfixture_parcels=" << parcel_buildings.parcels().size()
                            << "\nfixture_buildings=" << parcel_buildings.buildings().size()
                            << "\nfixture_residential_buildings=" << fixture_use_counts[0]
                            << "\nfixture_commercial_buildings=" << fixture_use_counts[1]
                            << "\nfixture_industrial_buildings=" << fixture_use_counts[2]
                            << "\nfixture_office_buildings=" << fixture_use_counts[3]
                            << "\nfixture_residential_capacity=" <<
                                parcel_buildings.metrics().residential_capacity
                            << "\nfixture_employment_capacity=" <<
                                parcel_buildings.metrics().employment_capacity
                            << "\nfixture_under_construction=" <<
                                parcel_buildings.metrics().buildings_under_construction
                            << "\nfixture_road_segments=" << road_source.segments().size()
                            << "\nauthored_building_instances=" <<
                                authored_building_metrics.authored_buildings
                            << "\nauthored_building_skipped_limits=" <<
                                authored_building_metrics.skipped_limits
                            << "\nauthored_building_skipped_steep=" <<
                                authored_building_metrics.skipped_steep_terrain
                            << "\nauthored_building_missing_revisions=" <<
                                authored_building_metrics.missing_revisions
                            << "\nauthored_building_vertices=" << authored_building_mesh.vertices.size()
                            << "\nauthored_building_triangles=" << authored_building_mesh.indices.size() / 3U
                            << "\nauthored_building_dressed_props=" << authored_building_metrics.dressed_props
                            << "\n";
                        if (playable_city_blueprint) {
                            const auto& city_metrics = playable_city_blueprint->metrics;
                            const auto district_types = static_cast<std::size_t>(std::count_if(
                                city_metrics.parcels_by_district.begin(),
                                city_metrics.parcels_by_district.end(),
                                [](const auto count) { return count > 0U; }));
                            const auto open_space_types = static_cast<std::size_t>(std::count_if(
                                city_metrics.parcels_by_open_space.begin() + 1U,
                                city_metrics.parcels_by_open_space.end(),
                                [](const auto count) { return count > 0U; }));
                            out << "fixture_total_city_parcels=" << city_metrics.total_parcels
                                << "\nfixture_open_space_parcels=" << city_metrics.open_space_parcels
                                << "\nfixture_district_types=" << district_types
                                << "\nfixture_open_space_types=" << open_space_types
                                << "\nfixture_high_rise_buildings=" << city_metrics.high_rise_parcels
                                << "\nfixture_curved_road_segments=" << city_metrics.curved_road_segments
                                << "\nfixture_diagonal_road_segments=" << city_metrics.diagonal_road_segments
                                << "\nfixture_station_aligned_road_segments=" <<
                                    city_metrics.station_aligned_road_segments
                                << "\nfixture_station_aligned_frontage_parcels=" <<
                                    city_metrics.station_aligned_frontage_parcels
                                << "\nfixture_station_transition_greenways=" <<
                                    city_metrics.station_transition_greenways
                                << "\nfixture_station_transition_plazas=" <<
                                    city_metrics.station_transition_plazas
                                << "\nfixture_station_transition_mobility_courts=" <<
                                    city_metrics.station_transition_mobility_courts
                                << "\nfixture_station_public_realm_surfaces=" <<
                                    city_metrics.station_public_realm_surfaces
                                << "\nfixture_station_public_realm_road_violations=" <<
                                    city_metrics.station_public_realm_road_violations
                                << "\nfixture_station_public_realm_rail_violations=" <<
                                    city_metrics.station_public_realm_rail_violations
                                << "\nfixture_station_public_realm_building_violations=" <<
                                    city_metrics.station_public_realm_building_violations
                                << "\nfixture_station_public_realm_open_space_violations=" <<
                                    city_metrics.station_public_realm_open_space_violations
                                << "\nfixture_omitted_grid_segments=" << city_metrics.omitted_grid_segments
                                << "\nfixture_void_blocks=" << city_metrics.void_blocks
                                << "\nfixture_rail_edges=" << rail_network.edges().size()
                                 << "\nfixture_rail_stations=" << rail_network.stations().size()
                                 << "\nfixture_maximum_same_footprint_run=" <<
                                     city_metrics.maximum_same_footprint_run
                                 << "\nfixture_building_road_violations=" <<
                                     city_metrics.building_road_clearance_violations
                                 << "\nfixture_building_rail_violations=" <<
                                     city_metrics.building_rail_clearance_violations
                                 << "\nfixture_building_overlap_violations=" <<
                                     city_metrics.building_building_overlap_violations
                                 << "\nfixture_rail_crossings=" << city_metrics.rail_crossings
                                 << "\nfixture_unauthorized_rail_crossings=" <<
                                     city_metrics.unauthorized_rail_crossings
                                 << "\nfixture_road_rail_buffer_violations=" <<
                                     city_metrics.road_rail_buffer_violations
                                 << "\nfixture_maximum_road_node_degree=" <<
                                     city_metrics.maximum_road_node_degree
                                 << "\nlandscape_vertices=" << population_city_landscape_metrics.vertex_count
                                << "\nlandscape_triangles=" <<
                                    population_city_landscape_metrics.index_count / 3U
                                << "\nlandscape_rail_boundary_fence_spans=" <<
                                    population_city_landscape_metrics.rail_boundary_fence_spans
                                << "\nlandscape_rail_boundary_openings=" <<
                                    population_city_landscape_metrics.rail_boundary_openings
                                << "\nlandscape_rail_intersecting_block_surfaces_clipped=" <<
                                    population_city_landscape_metrics.rail_intersecting_block_surfaces_clipped
                                << "\nlandscape_rail_adjacent_lot_surfaces_clipped=" <<
                                    population_city_landscape_metrics.rail_adjacent_lot_surfaces_clipped
                                << "\nlandscape_rail_crossing_decks=" <<
                                    population_city_landscape_metrics.rail_crossing_decks
                                << "\nlandscape_rail_crossing_rail_head_surfaces=" <<
                                    population_city_landscape_metrics.
                                        rail_crossing_rail_head_surfaces
                                << "\nlandscape_station_public_realm_protected_blocks=" <<
                                    population_city_landscape_metrics.station_public_realm_protected_blocks
                                << "\nlandscape_station_adjacent_lot_surfaces_clipped=" <<
                                    population_city_landscape_metrics.station_adjacent_lot_surfaces_clipped
                                << "\nlandscape_central_property_hidden_axis_extensions=" <<
                                    population_city_landscape_metrics.
                                        central_property_hidden_axis_extensions
                                << "\nlandscape_central_property_large_surfaces=" <<
                                    population_city_landscape_metrics.
                                        central_property_large_surfaces
                                << "\nlandscape_central_property_large_use_divisions=" <<
                                    population_city_landscape_metrics.
                                        central_property_large_use_divisions
                                << "\nlandscape_central_property_residual_bands=" <<
                                    population_city_landscape_metrics.
                                        central_property_residual_bands
                                << "\nlandscape_central_property_service_courts=" <<
                                    population_city_landscape_metrics.
                                        central_property_service_courts
                                << "\nlandscape_central_property_forecourts=" <<
                                    population_city_landscape_metrics.
                                        central_property_forecourts
                                << "\nlandscape_central_property_side_accesses=" <<
                                    population_city_landscape_metrics.
                                        central_property_side_accesses
                                << "\nlandscape_station_property_public_realm_surfaces=" <<
                                    population_city_landscape_metrics.
                                        station_property_public_realm_surfaces
                                << "\nlandscape_central_single_building_residual_courts=" <<
                                    population_city_landscape_metrics.
                                        central_single_building_residual_courts
                                << "\nlandscape_central_single_building_residual_divisions=" <<
                                    population_city_landscape_metrics.
                                        central_single_building_residual_divisions
                                << "\nlandscape_central_irregular_block_reuses=" <<
                                    population_city_landscape_metrics.
                                        central_irregular_block_reuses
                                << "\nlandscape_central_residual_strip_reuses=" <<
                                    population_city_landscape_metrics.
                                        central_residual_strip_reuses
                                << "\nlandscape_central_irregular_microcourts=" <<
                                    population_city_landscape_metrics.
                                        central_irregular_microcourts
                                << "\nlandscape_central_irregular_microcourt_divisions=" <<
                                    population_city_landscape_metrics.
                                        central_irregular_microcourt_divisions
                                << "\nlandscape_industrial_side_work_cells=" <<
                                    population_city_landscape_metrics.
                                        industrial_side_work_cells
                                << "\nlandscape_industrial_property_surfaces=" <<
                                    population_city_landscape_metrics.
                                        industrial_property_surfaces
                                << "\nlandscape_industrial_property_surface_blocks=" <<
                                    population_city_landscape_metrics.
                                        industrial_property_surface_blocks
                                << "\nlandscape_industrial_property_accesses=" <<
                                    population_city_landscape_metrics.
                                        industrial_property_accesses
                                << "\nlandscape_industrial_property_work_zones=" <<
                                    population_city_landscape_metrics.
                                        industrial_property_work_zones
                                << "\nlandscape_periurban_field_parcels=" <<
                                    population_city_landscape_metrics.
                                        periurban_field_parcels
                                << "\nlandscape_periurban_hedgerow_spans=" <<
                                    population_city_landscape_metrics.
                                        periurban_hedgerow_spans
                                << "\nlandscape_periurban_access_tracks=" <<
                                    population_city_landscape_metrics.
                                        periurban_access_tracks
                                << "\nlandscape_periurban_trees=" <<
                                    population_city_landscape_metrics.periurban_trees
                                << "\nlandscape_central_managed_ground_cells=" <<
                                    population_city_landscape_metrics.central_managed_ground_cells
                                << "\nlandscape_station_managed_ground_cells=" <<
                                    population_city_landscape_metrics.station_managed_ground_cells
                                << "\nlandscape_public_managed_ground_cells=" <<
                                    population_city_landscape_metrics.public_managed_ground_cells
                                << "\nlandscape_residual_managed_ground_cells=" <<
                                    population_city_landscape_metrics.residual_managed_ground_cells
                                << "\nlandscape_periurban_rail_bed_segments=" <<
                                    population_city_landscape_metrics.
                                        periurban_rail_bed_segments
                                << "\nlandscape_periurban_clearance_rejections=" <<
                                    population_city_landscape_metrics.
                                        periurban_clearance_rejections
                                << "\nlandscape_periurban_road_clearance_violations=" <<
                                    population_city_landscape_metrics.
                                        periurban_road_clearance_violations
                                << "\nlandscape_periurban_rail_clearance_violations=" <<
                                    population_city_landscape_metrics.
                                        periurban_rail_clearance_violations
                                << "\nlandscape_periurban_building_clearance_violations=" <<
                                    population_city_landscape_metrics.
                                        periurban_building_clearance_violations
                                << "\nparcel_life_props=" << parcel_life_dressing_metrics.props
                                << "\nparcel_life_vertices=" << parcel_life_dressing_metrics.vertices
                                << "\nparcel_life_triangles=" << parcel_life_dressing_metrics.indices / 3U
                                << "\nparcel_life_budget_rejected=" <<
                                    parcel_life_dressing_metrics.budget_rejected
                                << "\n";
                        }
                    }
                    if (perf_scenario == L"terrain-edit") {
                        out << "terrain_edits=" << perf_terrain_edit_count
                            << "\nterrain_max_changed_pages=" << perf_terrain_max_changed_pages
                            << "\nterrain_changed_samples=" << perf_terrain_changed_samples
                            << "\nterrain_world_rebuilds=0\n";
                    }
                    core::log_format(core::LogLevel::Info, "Perf capture wrote {} ({} {} frames)",
                        perf_capture_path.string(), scenario, perf_accumulator.samples);
                    out.flush();
                    if (terrain_transition_probe && !terrain_transition_complete) {
                        terrain_transition_csv.flush();
                        throw std::runtime_error(std::format(
                            "terrain transition probe incomplete: {}/{} captures; diagnostics retained at {}",
                            terrain_transition_capture_index,
                            terrain_transition_probe_state ?
                                terrain_transition_probe_state->capture_count() : 0U,
                            perf_capture_path.string()));
                    }
                    break;
                }
            }
