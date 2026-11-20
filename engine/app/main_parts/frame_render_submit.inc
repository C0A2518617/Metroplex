                if (!simulation_priority_mode) {
                    std::vector<graphics::BuildingVisualEvent> fire_visual_events;
                    fire_visual_events.reserve(parcel_buildings.fires().size());
                    if (!parcel_buildings.fires().empty()) {
                        const auto spatial_revision=parcel_buildings.spatial_revision();
                        const auto terrain_revision=terrain_heightfield.render_revision();
                        std::vector<building::BuildingId> active_fire_ids;
                        for (const auto& fire:parcel_buildings.fires())
                            if (fire.intensity>0.0F) active_fire_ids.push_back(fire.building.id);
                        if (fire_visual_known_ids!=active_fire_ids || !spatial_revision ||
                            fire_visual_spatial_revision!=*spatial_revision ||
                            fire_visual_terrain_revision!=terrain_revision ||
                            fire_visual_session_revision!=news_session_revision) {
                            std::vector<graphics::GrowableBuildingPhysicalBounds> captured;
                            std::string bounds_error;
                            if (graphics::capture_growable_building_physical_bounds(parcel_buildings,
                                    growable_building_catalog,runtime_paths.asset_root,
                                    &terrain_heightfield,utility_tick,captured,nullptr,
                                    &bounds_error)) {
                                fire_visual_bounds.clear();
                                for (auto& bound:captured) {
                                    const auto fire=std::lower_bound(parcel_buildings.fires().begin(),
                                        parcel_buildings.fires().end(),bound.building_id,
                                        [](const auto& value,building::BuildingId id) {
                                            return value.building.id<id;
                                        });
                                    if (fire!=parcel_buildings.fires().end() &&
                                        fire->building.id==bound.building_id && fire->intensity>0.0F)
                                        fire_visual_bounds.emplace(bound.building_id,std::move(bound));
                                }
                                fire_visual_spatial_revision=spatial_revision.value_or(0U);
                                fire_visual_terrain_revision=terrain_revision;
                                fire_visual_session_revision=news_session_revision;
                                fire_visual_known_ids=std::move(active_fire_ids);
                            } else {
                                core::log_format(core::LogLevel::Warning,
                                    "Fire surface bounds unavailable: {}",bounds_error);
                            }
                        }
                    } else { fire_visual_bounds.clear(); fire_visual_known_ids.clear(); }
                    for (const auto& fire : parcel_buildings.fires()) {
                        if (fire.intensity <= 0.0F) continue;
                        const auto* building = std::as_const(parcel_buildings).find(fire.building);
                        if (building == nullptr) continue;
                        const auto footprint = occupied_building_footprint(*building);
                        if (footprint.width <= 0.0 || footprint.depth <= 0.0) continue;
                        const auto height = std::max(2.8,
                            static_cast<double>(std::max<std::uint16_t>(1U,
                                building->floor_count)) * 3.2);
                        graphics::BuildingVisualEvent event{building->id,
                            static_cast<float>(footprint.center_x),
                            static_cast<float>(terrain_heightfield.sample_render_height(
                                footprint.center_x, footprint.center_z)),
                            static_cast<float>(footprint.center_z),
                            static_cast<float>(footprint.width),
                            static_cast<float>(footprint.depth),
                            static_cast<float>(height), fire.intensity, 0.0F};
                        if (const auto found=fire_visual_bounds.find(building->id);
                            found!=fire_visual_bounds.end()) {
                            const auto& bounds=found->second;
                            event.x=static_cast<float>(bounds.center_x);
                            event.y=static_cast<float>(bounds.base_elevation);
                            event.z=static_cast<float>(bounds.center_z);
                            event.width=static_cast<float>(bounds.width);
                            event.depth=static_cast<float>(bounds.depth);
                            event.height=static_cast<float>(bounds.height);
                            event.surface_sources=bounds.fire_surface_sources;
                            event.surface_source_count=bounds.fire_surface_source_count;
                        }
                        fire_visual_events.push_back(event);
                    }
                    renderer.set_building_visual_events(fire_visual_events);
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                    if (native_glass_surfaces_enabled || native_glass_toolbar_opt_in || native_glass_benchmark) {
                        const UINT dpi=GetDpiForWindow(window.native_handle());
                        if (dpi!=native_glass_viewport_dpi) {
                            native_glass_viewport_dpi=dpi;
                            native_glass_toolbar={}; native_glass_toolbar.serial=++native_glass_render_sequence;
                            native_glass_toolbar.viewport_width=window.width(); native_glass_toolbar.viewport_height=window.height();
                            native_glass_received_at=std::chrono::steady_clock::time_point::min();
                            if(native_glass_surfaces_enabled) native_glass_reset_surfaces();
                    else renderer.set_native_glass_toolbar(native_glass_toolbar);
                        }
                    }
#endif
                    const auto native_glass_render_cpu_start = native_glass_benchmark ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
#if defined(METROPLEX_RMLUI_CONSTRUCTION_AVAILABLE)
                    if(rml_construction) {
                        ui::RetainedConstructionFrame retained;
                        retained.width=window.width();retained.height=window.height();
                        retained.visible=rml_construction_style_ready && interactive_window_mode && game_active && web_ui_enabled && web_ui.ready() && web_ui.visible() &&
                            ui::construction_hud_allowed(player_ui.screen, player_ui.hud_hidden, train_cab_view) && !web_modal_input_capture && !startup_loading_active;
                        retained.anarchy=construction_anarchy;
                        retained.position_snap=utility_facility_mode && utility_facility_position_snap_enabled;
                        retained.angle_snap=utility_facility_mode && utility_facility_angle_snap_enabled;
                        retained.road_snap=road_tool.snap_settings().enabled;retained.road_angle=road_tool.snap_settings().guideline;
                        retained.building=player_ui.tool!=ui::PlayerTool::Select;
                        retained.placing=road_tool.placing() || rail_pending_start.has_value();
                        retained.cash=visual_finance.cash_balance();
                        rml_construction->frame(retained);
                        renderer.set_retained_ui_glass(rml_construction->glass());
                        if(web_ui_enabled && web_ui.ready())renderer.set_player_ui_mesh(rml_construction->mesh());
                        if(web_ui_enabled && web_ui.ready() && web_ui.visible() &&
                            (rml_construction_config_at==std::chrono::steady_clock::time_point::min() || frame_time-rml_construction_config_at>=std::chrono::seconds{1})) {
                            // Loading can discard queued presentation messages; replay
                            // layout independently of DOM mutations and glass mode.
                            (void)web_ui.post_json("{\"type\":\"retainedConstruction\",\"action\":\"enable\",\"enabled\":true}");
                            rml_construction_config_at=frame_time;
                        }
                    }
#endif
                    try {
                        renderer.render_frame();
                    } catch (const graphics::dx12::Dx12DeviceLostError& error) {
                        core::log_format(core::LogLevel::Error, "DX12 device lost during frame render: {}", error.what());
                        if (!renderer.recover_from_device_loss()) throw;
                        geometry_dirty = true;
                        props_dirty = true;
                        renderer.render_frame();
                    }
                    // Optional BAT-play sampling. Buffer the rows so tracing
                    // does not add a synchronous log flush to each frame.
                    static auto zoom_lod_trace = [] {
                        wchar_t path[32768];
                        const auto length = GetEnvironmentVariableW(L"METROPLEX_ZOOM_LOD_TRACE",
                            path, static_cast<DWORD>(std::size(path)));
                        if (length == 0U || length >= std::size(path)) return std::ofstream{};
                        std::ofstream trace{std::filesystem::path(path)};
                        trace << "qpc,height,road_lod,road_near,road_medium,road_far,road_fallback,trees_drawn,trees_resident,trees_pending\n";
                        return trace;
                    }();
                    if (zoom_lod_trace.is_open()) {
                        LARGE_INTEGER timestamp{};
                        QueryPerformanceCounter(&timestamp);
                        const auto& frame = renderer.frame_metrics();
                        const auto& vegetation = renderer.vegetation_visibility_metrics();
                        const auto& pages = frame.retained_road_draw_pages;
                        zoom_lod_trace << timestamp.QuadPart << ',' << camera.world_height << ','
                            << static_cast<unsigned>(renderer.retained_road_lod()) << ',' << pages[0] << ','
                            << pages[1] << ',' << pages[2] << ',' << frame.retained_road_fallback_pages << ','
                            << frame.vegetation_color_instances << ',' << vegetation.resident_instances << ','
                            << vegetation.pending_tiles << '\n';
                    }
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                    if ((native_glass_surfaces_enabled || native_glass_toolbar_opt_in || native_glass_benchmark) && web_ui.ready() && web_ui.visible()) {
                        const auto now = std::chrono::steady_clock::now();
                        if (native_glass_config_at == std::chrono::steady_clock::time_point::min() ||
                            now - native_glass_config_at >= std::chrono::seconds{1}) {
                            if(native_glass_surfaces_enabled)
                                (void)web_ui.post_json(std::string{"{\"type\":\"nativeGlassSurfacesConfig\",\"version\":2,\"enabled\":true,\"epoch\":"}+std::to_string(native_glass_epoch)+"}");
                            else
                                (void)web_ui.post_json(std::string{"{\"type\":\"nativeGlassToolbarConfig\",\"version\":1,\"enabled\":true,\"epoch\":"}+std::to_string(native_glass_epoch)+"}");
                            native_glass_config_at = now;
                        }
                        if (native_glass_ack_at == std::chrono::steady_clock::time_point::min() ||
                            now - native_glass_ack_at >= (native_glass_surfaces_enabled ?
                                std::chrono::milliseconds{30} : std::chrono::milliseconds{100})) {
                            // A busy WebView (large snapshot, layout) can delay its
                            // 100 ms heartbeat. Declaring the plane stale then made
                            // the DOM flash its opaque fallback; geometry changes
                            // still revoke on the web side before paint.
                            const bool fresh = native_glass_received_at != std::chrono::steady_clock::time_point::min() &&
                                now - native_glass_received_at <= std::chrono::milliseconds{
                                    native_glass_surfaces_enabled ? 1500 : 300};
                            const bool ready = native_glass_toolbar_opt_in && fresh && native_glass_toolbar.enabled && native_glass_ready() &&
                                (native_glass_surfaces_enabled ? renderer.native_glass_surfaces_drawn_serial()==native_glass_snapshot.serial :
                                 renderer.native_glass_toolbar_drawn_serial()==native_glass_toolbar.serial);
                            if(native_glass_surfaces_enabled) {
                                std::ostringstream ack;ack<<"{\"type\":\"nativeGlassSurfacesAck\",\"version\":2,\"serial\":"<<native_glass_dom_serial
                                    <<",\"epoch\":"<<native_glass_epoch<<",\"nonce\":"<<native_glass_nonce<<",\"enabled\":"<<(ready?"true":"false")<<",\"ids\":[";
                                for(std::uint32_t i=0;i<native_glass_snapshot.count;++i){if(i)ack<<',';ack<<native_glass_snapshot.surfaces[i].id;}
                                ack<<"]}";(void)web_ui.post_json(ack.str());
                            } else
                            (void)web_ui.post_json(std::string{"{\"type\":\"nativeGlassToolbarAck\",\"version\":1,\"serial\":"} +
                                std::to_string(native_glass_dom_serial) + ",\"epoch\":" +
                                std::to_string(native_glass_epoch) + ",\"nonce\":" +
                                std::to_string(native_glass_nonce) + ",\"enabled\":" +
                                (ready ? "true}" : "false}"));
                            native_glass_ack_at = now;
                        }
                    }
#endif
                    if (native_glass_benchmark) {
                        const auto now = std::chrono::steady_clock::now();
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                        const bool dom_fresh = web_ui.ready() && web_ui.visible() && native_glass_toolbar.enabled &&
                            native_glass_received_at != std::chrono::steady_clock::time_point::min() &&
                            now - native_glass_received_at <= std::chrono::milliseconds{300};
#else
                        const bool dom_fresh = false;
#endif
                        const bool scene_ready = perf_ready_scene_frame.has_value() && construction_scene_ready &&
                            !construction_recheck && !authored_building_upload_required && !building_upload_required &&
                            !page_upload_required && !terrain_upload_required;
                        const auto current_source = renderer.frame_serial();
                        NativeGlassBenchmarkContext context;
                        context.tick = utility_tick;
                        context.render_cpu_ms = std::chrono::duration<double,std::milli>(now-native_glass_render_cpu_start).count();
                        context.loop_prefix_cpu_ms = std::chrono::duration<double,std::milli>(now-loop_prefix_started).count();
                        context.ready = scene_ready; context.dom_fresh = dom_fresh;
                        context.smoke_clock = static_cast<double>(utility_tick)*.05;
                        context.crossing_clock = level_crossing_visual_time_seconds;
                        context.actor_hash = native_glass_actor_hash; context.actor_count = native_glass_actor_count;
                        context.actor_observed = native_glass_actor_observed;
                        context.road_hash = road_source.state_hash(); context.parcel_hash = parcel_buildings.metrics().state_hash;
                        context.terrain_hash = terrain_heightfield.render_content_hash();
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                        context.toolbar = {native_glass_toolbar.x,native_glass_toolbar.y,native_glass_toolbar.width,
                            native_glass_toolbar.height,native_glass_toolbar.radius,native_glass_toolbar.clip_left,
                            native_glass_toolbar.clip_top,native_glass_toolbar.clip_right,native_glass_toolbar.clip_bottom,
                            native_glass_toolbar.hover,native_glass_toolbar.pressed};
#endif
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                        context.multi_proof=native_glass_surfaces_proof_json(renderer.native_glass_surfaces_frame_proof());
                        context.dom_snapshot=native_glass_snapshot_json(native_glass_snapshot);
                        context.epoch=native_glass_epoch;context.dom_serial=native_glass_dom_serial;context.nonce=native_glass_nonce;
#endif
                        context.submitted_observed_steady_ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
                        native_glass_context.emplace(current_source,context);
                        if (native_glass_measure_begin == 0U && scene_ready && dom_fresh &&
                            (!native_glass_toolbar_opt_in || native_glass_ready())) {
                            native_glass_measure_begin = ((current_source + native_glass_benchmark_warmup + 7U) / 8U) * 8U;
                            native_glass_measure_end = native_glass_measure_begin + native_glass_benchmark_frames;
                            core::log_format(core::LogLevel::Info,
                                "Native glass benchmark scheduled: begin={} end={} tick={} motion={}",
                                native_glass_measure_begin,native_glass_measure_end,utility_tick,native_glass_benchmark_motion);
                        }
                        if (const auto timing = renderer.take_native_glass_gpu_timing()) {
                            const auto found = native_glass_context.find(timing->source_serial);
                            if (found == native_glass_context.end()) throw std::runtime_error("native glass GPU source context missing");
                            const auto& source = found->second;
                            const bool measured = native_glass_measure_begin != 0U && timing->source_serial >= native_glass_measure_begin && timing->source_serial < native_glass_measure_end;
                            const char* phase = native_glass_measure_begin == 0U ? "WAIT_READY" : timing->source_serial < native_glass_measure_begin ? "WARMUP" : measured ? "MEASURE" : "DRAIN_ONLY";
                            native_glass_multi_csv<<"{\"type\":\"timing-completed\",\"phase\":\""<<phase<<"\",\"source_serial\":"<<timing->source_serial
                                <<",\"submitted_fence\":"<<timing->submitted_fence<<",\"observed_completed_fence\":"<<timing->observed_completed_fence
                                <<",\"submitted_observed_steady_ns\":"<<source.submitted_observed_steady_ns
                                <<",\"completed_observed_steady_ns\":"<<std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()
                                <<",\"epoch\":"<<source.epoch<<",\"dom_serial\":"<<source.dom_serial<<",\"nonce\":"<<source.nonce
                                <<",\"valid\":"<<(timing->valid?"true":"false")<<",\"requested\":"<<(timing->requested?"true":"false")
                                <<",\"issued\":"<<(timing->issued?"true":"false")<<",\"dom_fresh\":"<<(source.dom_fresh?"true":"false")
                                <<",\"dom_snapshot\":"<<(source.dom_snapshot.empty()?"null":source.dom_snapshot)
                                <<",\"native_glass_surfaces\":"<<(source.multi_proof.empty()?"null":source.multi_proof)<<"}\n";
                            if(!native_glass_multi_csv) throw std::runtime_error("all-UI benchmark evidence write failed");
                            native_glass_csv << phase << ',';
                            if(measured) native_glass_csv << timing->source_serial-native_glass_measure_begin;
                            native_glass_csv << ',' << timing->source_serial << ',' << timing->submitted_fence << ',' << timing->observed_completed_fence << ',' << timing->timestamp_frequency << ',' << timing->valid << ',' << timing->requested << ',' << timing->issued << ',' << timing->capture_requested << ',' << timing->deterministic_capture << ',' << timing->width << ',' << timing->height << ',' << timing->quality << ',' << timing->present_interval << ',' << timing->present_flags << ',' << timing->toolbar_serial << ',' << source.tick << ',' << source.ready << ',' << source.dom_fresh << ',' << source.road_hash << ',' << source.parcel_hash << ',' << source.terrain_hash << ',' << source.render_cpu_ms << ',' << source.loop_prefix_cpu_ms << ',';
                            if(timing->valid) native_glass_csv << timing->gpu_frame_ms;
                            native_glass_csv << ',';if(timing->valid) native_glass_csv << timing->tone_map_ms;
                            native_glass_csv << ',';if(timing->valid && timing->glass_ms) native_glass_csv << *timing->glass_ms;
                            native_glass_csv << ',';if(timing->valid) native_glass_csv << timing->tone_and_glass_ms;
                            native_glass_csv << ',' << timing->budget_target_ms << ',' << timing->budget.tier << ',' << timing->budget.detail_scale << ',' << timing->budget.material_scale << ',' << timing->budget.post_scale << ',' << timing->budget.shadow_cascades << ',' << timing->budget.ema_ms << ',' << timing->budget.measured << ',' << timing->draw_calls << ',' << timing->triangles << ',' << timing->post_history << ',' << timing->camera.center_x << ',' << timing->camera.center_y << ',' << timing->camera.target_height << ',' << timing->camera.world_height << ',' << timing->camera.distance << ',' << timing->camera.yaw << ',' << timing->camera.pitch << ',' << timing->camera.vertical_fov << ',' << static_cast<unsigned>(timing->camera.projection);
                            native_glass_csv << ",0," << source.smoke_clock << ',' << source.smoke_clock << ',' << source.crossing_clock << ",0," << source.actor_hash << ',' << source.actor_count << ',' << source.actor_observed << ",1";
                            for(auto value:source.toolbar)native_glass_csv << ',' << value;
                            for(auto value:timing->camera_constants)native_glass_csv << ',' << value;
                            for(auto value:timing->raw_ticks)native_glass_csv << ',' << value;
                            native_glass_csv << '\n';
                            if(measured) {
                                ++native_glass_measure_rows;
                                if(!timing->valid || !source.ready || !source.dom_fresh || source.tick!=native_glass_initial_tick ||
                                    timing->capture_requested || timing->deterministic_capture || timing->present_interval!=0U ||
                                    timing->budget_target_ms!=0.F || timing->budget.tier!=0U ||
                                    timing->budget.detail_scale!=1.F || timing->budget.material_scale!=1.F || timing->budget.post_scale!=1.F ||
                                    timing->requested!=native_glass_toolbar_opt_in || timing->issued!=native_glass_toolbar_opt_in)
                                    ++native_glass_invalid_rows;
                            }
                            native_glass_context.erase(found);
                        }
                        if(native_glass_context.size()>32U) throw std::runtime_error("native glass delayed timing did not resolve");
                        if(native_glass_measure_end!=0U && current_source>=native_glass_measure_end+2U) {
                            native_glass_multi_csv.flush();
                            native_glass_csv.flush();
                            if(!native_glass_csv || !native_glass_multi_csv || native_glass_measure_rows!=native_glass_benchmark_frames || native_glass_invalid_rows!=0U || utility_tick!=native_glass_initial_tick)
                                throw std::runtime_error("native glass benchmark incomplete/invalid; retain all raw CSV rows");
                            core::log_format(core::LogLevel::Info,"Native glass benchmark completed: rows={} invalid={} tick={} source_end={}; native GPU only, WebView/compositor excluded",native_glass_measure_rows,native_glass_invalid_rows,utility_tick,current_source);
                            native_glass_benchmark_done = true;
                        }
                        if(now-native_glass_benchmark_started>std::chrono::seconds{600}) throw std::runtime_error("native glass benchmark readiness deadline exceeded");
                    }
                }
