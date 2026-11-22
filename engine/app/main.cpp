#include <stop_token>
#include "engine/app/sampling_profiler.h"
#include <cstdio>
#include "engine/transport/road_geometry_length_cache.h"
#include "engine/building/completed_job_totals_cache.h"
#include <cstring>
#include <cstdlib>
#include "engine/graphics/townhouse_lot.h"
#include "engine/graphics/piloti_lot.h"
#include "engine/graphics/photo_detached_lot.h"
#ifdef _WIN32
#include <Windows.h>
#include <shellapi.h>
#include <psapi.h>
#endif
#include "engine/app/build_identity.h"
#include "engine/app/web_ui_mapping.h"
#include "engine/app/snapshot_transport_cache.h"
#include "engine/app/fixed_renderer_fixture.h"
#include "engine/game/simulation_clock.h"
#include "engine/app/roads_zones_gate_runtime.h"
#include "engine/app/building_stats.h"
#include "engine/app/roads_zones_growth_policy.h"
#include "engine/app/new_world_setup.h"
#include "engine/app/launch_options.h"
#include "engine/app/mv_path.h"
#include "engine/app/save_library_snapshot.h"
#include "engine/app/photo_commands.h"
#include "engine/graphics/terrain_visualization.h"
#include "engine/app/city_presentation_gate.h"
#include "engine/game/simulation_batch_budget.h"
#include "engine/simulation/population_demography.h"
#include "engine/app/performance_statistics.h"
#include "engine/app/performance_scene_readiness.h"
#include "engine/app/diagnostic_city_input.h"
#include "engine/app/service_snapshot.h"
#include "engine/core/log.h"
#include "engine/core/hitch_scope.h"
#include "engine/core/profiling.h"
#include "engine/core/shared_snapshot.h"
#include "engine/jobs/job_system.h"
#include "engine/graphics/dx12/dx12_renderer.h"
#include "engine/graphics/building_visual_event.h"
#include "engine/graphics/road_render.h"
#include "engine/graphics/gameplay_camera_limits.h"
#include "engine/graphics/utility_info_view.h"
#include "engine/graphics/information_view.h"
#include "engine/ui/utility_history.h"
#include "engine/ui/building_pick_index.h"
#include "engine/utilities/coverage_cache.h"
#include "engine/graphics/product_camera.h"
#include "engine/graphics/photo_effects.h"
#include "engine/app/visual_inspector.h"
#include "engine/app/reference_capture.h"
#include "engine/app/disaster_presentation.h"
#include "engine/graphics/disaster_water_mesh.h"
#include "engine/app/industry_snapshot.h"
#include "engine/app/tenant_appearance.h"
#include "engine/app/chiba_road_fixture.h"
#include "engine/app/road_visual_fixture.h"
#include "engine/economy/flow_units.h"
#include "engine/app/interchange_access.h"
#include "engine/graphics/city_detail_tuning.h"
#include "engine/graphics/road_activity.h"
#include "engine/graphics/entity_selection.h"
#include "engine/graphics/authored_pedestrian.h"
#include "engine/graphics/liftback_palette.h"
#include "shaders/vehicle_material.h"
#include "engine/graphics/pedestrian_geometry.h"
#include "engine/graphics/async_road_activity.h"
#include "engine/graphics/async_rail_train_visuals.h"
#include "engine/graphics/async_terrain_vegetation.h"
#include "engine/graphics/async_zoning_overlay.h"
#include "engine/graphics/async_rail_mesh.h"
#include "engine/graphics/async_building_details.h"
#include "engine/graphics/async_building_base.h"
#include "engine/graphics/async_parcel_dressing.h"
#include "engine/graphics/authored_surface_tags.h"
#include "engine/graphics/industrial_smoke.h"
#include "engine/graphics/prewarm_budget.h"
#include "engine/graphics/construction_update_policy.h"
#include "engine/graphics/rail_render.h"
#include "engine/graphics/rail_cant.h"
#include "engine/app/rail_vertical_slice.h"
#include "engine/app/train_selection.h"
#include "engine/app/render_benchmark_rail_fixture.h"
#include "engine/app/cities2_comparison_scene.h"
#include "engine/app/population_city_fixture.h"
#include "engine/app/hachiyo_landscape_package.h"
#include "engine/app/regional_transport_placement.h"
#include "engine/app/city_systems_runtime.h"
#include "engine/graphics/regional_transport_render.h"
#include "engine/graphics/area_render.h"
#include "engine/app/matsuzaki_region.h"
#include "engine/app/keyart_world.h"
#include "engine/ui/web_command_queue.h"
#include "engine/app/level_crossing_detection.h"
#include "engine/graphics/residential_buildings.h"
#include "engine/graphics/generalized_buildings.h"
#include "engine/graphics/parcel_buildings.h"
#include "engine/graphics/terrain_render.h"
#include "engine/graphics/terrain_transition_probe.h"
#include "engine/platform/steam/steam_runtime.h"
#include "engine/game/achievement_catalog.h"
#include "engine/environment/environment_runtime.h"
#include "engine/graphics/environment_overlay.h"
#include "engine/graphics/water_quality_overlay.h"
#include "engine/graphics/terrain_vegetation.h"
#include "engine/graphics/metro_view.h"
#include "engine/graphics/terrain_material_field.h"
#include "engine/graphics/japan_night_showcase.h"
#include "engine/graphics/pv_city_map.h"
#include "engine/terrain/japan_playable_dem.h"
#include "engine/graphics/day_night.h"
#include "engine/graphics/weather_visual.h"
#include "engine/environment/snow_cover.h"
#include "engine/economy/aggregate_economy.h"
#include "engine/land_use/residential_housing.h"
#include "engine/land_use/land_value.h"
#include "engine/land_use/area.h"
#include "engine/civic/civic_services.h"
#include "engine/civic/civic_outcomes.h"
#include "engine/land_use/zoning.h"
#include "engine/platform/windows/win32_window.h"
#include "engine/platform/windows/startup_loading_window.h"
#if defined(METROPLEX_WEB_UI_AVAILABLE)
#include "engine/platform/windows/webview2_host.h"
#include "engine/platform/windows/ui_screenshot.h"
#endif
#include "engine/transport/congestion_assignment.h"
#include "engine/transport/transport_demand.h"
#include "engine/transport/goods_flow.h"
#include "engine/transport/physical_road_access.h"
#include "engine/utilities/physical_import.h"
#include "engine/building/building_development.h"
#include "engine/building/parcel_building.h"
#include "engine/building/direct_construction.h"
#include "engine/app/direct_construction_tool.h"
#include "engine/building/zoned_parcel_bridge.h"
#include "engine/corridor/corridor_save.h"
#include "engine/corridor/road_builder.h"

// Keep the visual integration translation unit coupled to aggregate freight state layout changes.
#include "engine/finance/municipal_finance.h"
#include "engine/transport/road_tool.h"
#include "engine/transport/async_road_network.h"
#include "engine/transport/road_preview.h"
#include "engine/transport/road_upgrade.h"
#include "engine/rail/rail_upgrade.h"
#include "engine/transport/road_corridor.h"
#include "engine/land_use/zoning_placement.h"
#include "engine/placement/placement_solver.h"
#include "engine/placement/facility_siting.h"
#include "engine/game/water_facility_choice.h"
#include "engine/rail/rail_line_builder.h"
#include "engine/rail/rail_network.h"
#include "engine/app/station_construction.h"
#include "engine/rail/rail_taper_path.h"
#include "engine/rail/rail_construction_tangent.h"
#include "engine/app/rail_screen_snap.h"
#include "engine/app/station_extension_preview.h"
#include "engine/app/station_module_preview.h"
#include "engine/app/station_pedestrian_placement.h"
#include "engine/graphics/rail_station_information.h"
#include "engine/rail/station_local_access.h"
#include "engine/graphics/station_pedestrian_render.h"
#include "engine/graphics/storefront_pedestrians.h"
#include "engine/rail/station_pedestrian_runtime.h"
#include "engine/graphics/rail_station_module_geometry.h"
#include "engine/app/station_extension_ui.h"
#include "engine/rail/rail_vertical_alignment.h"
#include "engine/terrain/terrain_footprint.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/terrain/terrain_world_preview.h"
#include "engine/terrain/terrain_edit.h"
#include "engine/terrain/road_construction.h"
#include "engine/terrain/ray_pick.h"
#include "engine/terrain/hydrology.h"
#include "engine/terrain/water_geography.h"
#include "engine/terrain/terrain_material.h"
#include "engine/assets/published_asset_catalog.h"
#include "engine/graphics/asset_preview.h"
#include "engine/graphics/baked_lod_runtime.h"
#include "engine/graphics/wind_hdr_v1.h"
#include "engine/assets/growable_buildings.h"
#include "engine/graphics/growable_building_mesh.h"
#include "engine/graphics/growable_building_presentation.h"
#include "engine/graphics/civic_facility_render.h"
#include "engine/graphics/first4_baseline_civic.h"
#include "engine/graphics/first4_pass1_civic.h"
#include "engine/graphics/utility_facility_render.h"
#include "engine/graphics/far_facility_mesh.h"
#include "engine/graphics/parcel_life_dressing.h"
#include "engine/graphics/parcel_ground_plan.h"
#include "engine/graphics/riparian_dressing.h"
#include "engine/graphics/riparian_props.h"
#include "engine/graphics/near_grass.h"
#include "engine/graphics/near_grass_surface_mask.h"
#include "engine/graphics/near_grass_worker.h"
#include "engine/graphics/scenery_stream_worker.h"
#include "engine/power/power_utility.h"
#include "engine/water/water_utility.h"
#include "engine/water/water_quality.h"
#include "engine/water/water_facility.h"
#include "engine/utilities/shared_utility_node.h"
#include "engine/utilities/starter_utilities.h"
#include "engine/ui/player_ui.h"
#include "engine/app/build_script.h"
#include "engine/transport/road_corridor_request.h"
#include "engine/ui/tutorial.h"
#include "engine/ui/ui_mesh.h"
#if defined(METROPLEX_RMLUI_CONSTRUCTION_AVAILABLE)
#include "engine/ui/rml_construction.h"
#endif
#include "engine/ui/data_visualization.h"
#include "engine/ui/management_ui.h"
#include "engine/ui/notification_center.h"
#include "engine/ui/experience_snapshot.h"
#include "engine/ui/road_focus.h"
#include "engine/ui/city_demand.h"
#include "engine/ui/advisor_news.h"
#include "engine/rail/rail_economy_calibration.h"
#include "engine/game/game_session.h"
#include "engine/audio/audio_runtime.h"
#include "engine/ui/building_problems.h"
#include "engine/audio/audio_system.h"
#include "engine/audio/music_player.h"
#include "engine/audio/train_announcements.h"
#include "engine/platform/windows/xaudio2_backend.h"
#include "engine/shipping/runtime_paths.h"
#include "engine/shipping/settings.h"
#include "engine/ui/locale_catalog.h"
#include "engine/shipping/leave_guard.h"
#include "engine/shipping/save_manager.h"
#include "engine/shipping/demo_migration.h"
#include "engine/shipping/build_info.h"
#include "engine/persistence/world_save.h"

#include <Windows.h>

#include <exception>
#include <filesystem>
#include <fstream>
#include <format>
#include <iomanip>
#include <chrono>
#include <charconv>
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <deque>
#include <limits>
#include <map>
#include <mutex>
#include <numbers>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>
#include <optional>
#include <numeric>
#include <stdexcept>
#include <thread>
#include <functional>
#include "engine/graphics/metro_overview_virtual_ranges.h"
#include "engine/graphics/metro_overview_surface_water.h"
#include <future>
#include <tuple>
#include <utility>
#include <unordered_set>
#include <unordered_map>
#include <vector>
#include "engine/app/main_parts/helpers.inc"
#include "engine/app/crash_diagnostics.h"
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR command_line, int) {
    using namespace metroplex;
    // METROPLEX_SAMPLE_PROFILE_FROM_START=1 samples the load as well; the
    // later start at warmup release is then ignored.
    if (wchar_t from_start[2]{}; GetEnvironmentVariableW(L"METROPLEX_SAMPLE_PROFILE_FROM_START", from_start, 2U) == 1U &&
        from_start[0] == L'1')
        metroplex::app::sampling_profiler_start();
#include "engine/app/main_parts/startup_options.inc"
    metroplex::app::stall_watchdog_start();
    app::install_unhandled_exception_handler({
        runtime_paths.log_root,
        std::string(shipping::build_version),
        METROPLEX_BUILD_COMMIT,
        METROPLEX_BUILD_DIRTY,
        shipping_settings.language,
        report_fatal_to_user});
#include "engine/app/main_parts/startup_fixtures.inc"
#include "engine/app/main_parts/quality_scene.inc"
#include "engine/app/main_parts/quality_capture_setup.inc"
#include "engine/app/main_parts/world_state_setup.inc"
#include "engine/app/main_parts/render_data_builders.inc"
#include "engine/app/main_parts/utility_coverage.inc"
#include "engine/app/main_parts/city_restore.inc"
#include "engine/app/main_parts/road_tools_and_snapshots.inc"
#include "engine/app/main_parts/player_commands.inc"
#include "engine/app/main_parts/area_tool_runtime.inc"
#include "engine/app/main_parts/regional_transport_runtime.inc"
#include "engine/app/main_parts/new_game_flow.inc"
#include "engine/app/main_parts/ui_controls.inc"
#include "engine/app/main_parts/self_tests.inc"
#include "engine/app/main_parts/acceptance_setup.inc"
#include "engine/app/main_parts/building_stats_dump.inc"
#include "engine/app/main_parts/benchmark_output.inc"
#include "engine/app/main_parts/web_ui_messages.inc"
        bool perf_warmup_released = !perf_warmup_paused;
        std::optional<std::uint64_t> perf_release_frame;
        std::uint64_t perf_release_tick = 0U;
        if (perf_warmup_paused) player_ui.speed = ui::SimulationSpeed::Paused;
        std::size_t perf_previous_steps = 0;
        unsigned perf_previous_speed = 0;
#if defined(METROPLEX_WEB_UI_AVAILABLE)
        if (city_startup_self_test) std::this_thread::sleep_for(std::chrono::seconds{16});
#include "engine/app/city_systems_self_test.inc"
        startup_stage(.72F, L"インターフェースを準備しています", L"Preparing interface");
        start_web_ui();
        // Finish the handshake with an actively pumped STA before the first
        // frame performs heavy GPU uploads. Those uploads can themselves take
        // several seconds in a large city and must not starve JS readiness.
        while (web_ui_enabled && web_ui.status() == platform::windows::WebView2Host::Status::Starting &&
            window.pump_messages()) {
            process_web_ui_messages();
            web_ui.update(std::chrono::steady_clock::now());
            if (startup_loading.cancelled()) throw StartupCancelled{};
            if (!web_ui.ready()) std::this_thread::sleep_for(std::chrono::milliseconds{2});
        }
        // GDI child windows cannot safely overlap an already-presenting flip
        // swapchain. Hand off to the opaque DOM loader before the first present;
        // subsequent city loads use that same WebView without another HWND.
        if (web_ui_enabled && web_ui.ready()) startup_loading.finish();
        if (ui_screenshot_view == L"photo" && !web_ui.exercise_photo_controls_for_test(0))
            throw std::runtime_error("Photo settings screenshot requires Web UI");
        const auto city_startup_test_started = std::chrono::steady_clock::now();
        unsigned city_startup_progress_checkpoint = 0U;
        unsigned city_startup_slow_frame_diagnostics = 0U;
        bool city_startup_test_passed = false;
        std::optional<bool> city_startup_hud_check;
        bool city_startup_check_requested = false;
        bool city_startup_news_requested = false;
        std::optional<bool> city_startup_news_check;
        std::optional<bool> city_startup_news_release;
        std::chrono::steady_clock::time_point city_news_release_at{};
        bool city_news_release_requested=false;
        unsigned priority_test_stage=0;
        std::optional<bool> priority_test_ui;
        bool priority_test_snapshot_posted = false;
        std::chrono::steady_clock::time_point priority_test_next{};
        std::uint64_t priority_test_frame=0,priority_test_tick=0;
        const auto startup_initial_population=utility_world.total_population();
        std::uint64_t audit_migration_in=0,audit_migration_out=0;
        ui_screenshot_armed_at = city_startup_test_started;
#endif
        if (mv_new_game) {
            pending_infinite_funds = true;
            pending_unlock_all = true;
            pending_tutorial_enabled = false;
            pending_rail_ready_start = false;
            start_new_game();
        }
        startup_stage(.80F, L"街をグラフィックメモリへ転送しています", L"Uploading city to graphics memory");
        // Bootstrap and deterministic acceptance modes stay synchronous. Large
        // interactive worlds pipeline immutable transport jobs across one
        // existing update interval. Committed rates remain available meanwhile;
        // publication still occurs at a fixed tick, not whenever a worker wins.
        visual_transport.set_async_enabled(!render_benchmark && !smoke_test && !city_soak && !roads_zones_gate_requested &&
            (perf_capture_path.empty() || perf_ui_soak) &&
            utility_world.total_population() >= 5'000'000ULL &&
            arguments.find(L"--perf-sync-transport") == std::wstring::npos,
            visual_transport.config().update_period);
        bool road_activity_async_enabled = !render_benchmark && !smoke_test && !city_soak && !roads_zones_gate_requested &&
            !playable_city_capture && (perf_capture_path.empty() || perf_ui_soak) &&
            arguments.find(L"--perf-sync-road-activity") == std::wstring::npos &&
            arguments.find(L"--perf-uncached-road-activity") == std::wstring::npos;
        PerfAccumulator::FramePhases frame_phases{};
        bool perf_detail_evaluated = false;
        // Optional building detail that is deliberately not streamed (sub-pixel at
        // this view and quality) can never reach ready==wanted; readiness gates
        // must not wait for it.
        bool perf_detail_streaming_skipped = false;
        double runtime_perf_seconds = 0.0, runtime_perf_worst_ms = 0.0;
        double runtime_perf_gpu_ms = 0.0;
        std::uint64_t runtime_perf_frames = 0U;
        std::uint64_t runtime_perf_ticks = 0U, runtime_perf_last_tick = utility_tick;
        PerfAccumulator::FramePhases runtime_perf_phases{};
        std::array<double, 4> runtime_gpu_detail{};
        std::array<double, 4> runtime_gpu_post_detail{};
        std::array<double, 14> runtime_sim_detail{};
        std::array<double, 8> runtime_goods_profile{};
        std::array<double, 3> runtime_transport_profile{};
        std::array<double, 6> runtime_parcel_profile{};
        std::array<double, 8> runtime_wait_profile{};
        std::uint64_t transport_async_yielded_batches = 0;
        double message_pump_ms = 0.0;
        double loop_input_wait_ms = 0.0;
        auto post_sim_started = std::chrono::steady_clock::now();
        auto prepare_draw_started = post_sim_started;
        auto loop_prefix_started = post_sim_started;
        auto frame_tail_started = post_sim_started;
        // MV state is dormant for ordinary launches. Capture sequencing arms
        // one fixed simulation step at a time; waiting never advances it.
        std::uint64_t mv_frame = 0U, mv_start_frame = 0U;
        bool mv_step = false, mv_capture_request = false, mv_capture_pending = false;
        bool mv_done = false, mv_ready_timeout = false, mv_initial_script_started = false;
        unsigned mv_wait_frames = 0U, mv_settled = 0U;
        std::uint64_t mv_growth_logged_frame = std::numeric_limits<std::uint64_t>::max();
        std::filesystem::path mv_temporary_file, mv_final_file;
        auto mv_frame_started = std::chrono::steady_clock::now();
        const bool mv_overwrite = launch_arguments.has_exact_flag(L"--mv-overwrite");
        if (mv_path) {
            const auto start = launch_arguments.value(L"--mv-start-frame=");
            if (!start.empty()) {
                std::size_t parsed = 0;
                mv_start_frame = std::stoull(start, &parsed);
                if (parsed != start.size() || mv_start_frame >= mv_path->frame_count)
                    throw std::runtime_error("MV: invalid start frame");
            } else if (arguments.find(L"--mv-start-frame=") != std::wstring::npos) {
                throw std::runtime_error("MV: start frame is empty");
            }
            std::filesystem::create_directories(mv_path->output_dir);
            if (!mv_overwrite) {
                for (auto index = mv_start_frame; index < mv_path->frame_count; ++index) {
                    if (index % mv_path->frame_step == 0U && std::filesystem::exists(mv_path->output_dir / std::format("frame_{:06}.png", index)))
                        throw std::runtime_error("MV: output frame already exists; use --mv-overwrite or --mv-start-frame");
                }
            }
        }
        last_frame_time = std::chrono::steady_clock::now();
        while ([&] {
#include "engine/app/main_parts/frame_prefix.inc"
#include "engine/app/main_parts/frame_self_test_drivers.inc"
#include "engine/app/main_parts/frame_simulation.inc"
            if (mv_path) mv_step = false;
#include "engine/app/main_parts/frame_presentation.inc"
            bool mv_just_advanced = false;
            if (mv_path && mv_capture_pending) {
                const auto result = renderer.take_frame_capture_result();
                if (!result || !result->success)
                    throw std::runtime_error("MV: capture failed: " + (result ? result->error : std::string("no capture result")));
                if (result->width != mv_path->width || result->height != mv_path->height)
                    throw std::runtime_error("MV: actual capture resolution differs from requested size");
                const DWORD flags = mv_overwrite ? MOVEFILE_REPLACE_EXISTING : 0U;
                if (!MoveFileExW(mv_temporary_file.c_str(), mv_final_file.c_str(), flags))
                    throw std::runtime_error("MV: could not install frame (destination may already exist)");
                const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - mv_frame_started).count();
                core::log_format(core::LogLevel::Info, "MV frame {}/{} completed in {:.3f}s", mv_frame + 1U, mv_path->frame_count, elapsed);
                mv_capture_pending = false;
                ++mv_frame;
                mv_just_advanced = true;
                mv_wait_frames = 0U;
                mv_ready_timeout = false;
                perf_ready_scene_frame.reset();
                mv_frame_started = std::chrono::steady_clock::now();
                if (mv_frame == mv_path->frame_count) { mv_done = true; break; }
                mv_step = true;
            }
            const auto perf_measured_steps = perf_previous_steps;
            const auto perf_measured_speed = perf_previous_speed;
            perf_previous_steps = frame_simulation_steps;
            perf_previous_speed = perf_frame_requested_speed;
            ++rendered_frames;
            if (perf_require_ready_scene && !perf_ready_scene_frame && construction_scene_ready &&
                (!mv_path || !mv_just_advanced)) {
                // Only wait for layers that the current zoom actually renders.
                // Match the actor/tree producer's unfiltered zoom band; the
                // terrain coverage band's hysteresis can retain District after
                // these local jobs have already stopped at City distance.
                const auto local_activity_band = graphics::metro_zoom_band(camera.world_height,
                    static_cast<double>(window.width()) / std::max(1U, window.height()));
                const bool local_trees_ready = !graphics::metro_draw_vegetation(local_activity_band) ||
                    (terrain_vegetation_worker.metrics().completed != 0U &&
                        terrain_vegetation_worker.metrics().running == 0U &&
                        terrain_vegetation_worker.metrics().queued == 0U &&
                        renderer.vegetation_visibility_metrics().pending_tiles == 0U &&
                        renderer.vegetation_visibility_metrics().scene_installs != 0U);
                // A genuinely empty New Game has no actor-producing network;
                // waiting for a non-empty publication can never complete.
                const bool empty_activity_network = road_source.segments().empty() &&
                    rail_network.edges().empty() && rail_network.stations().empty() &&
                    rail_network.depots().empty();
                // Natural maps may retain distant transport stubs while this
                // completed local view has no traffic origins or actors.
                const bool empty_actor_view_ready = app::performance_empty_actor_view_ready(
                    road_activity_worker.metrics(), reported_road_activity,
                    inspectable_road_actors.actor_count, road_activity_worker.needs_request(), utility_tick);
                const bool local_actors_ready = empty_activity_network ||
                    empty_actor_view_ready ||
                    !graphics::metro_draw_local_roads(local_activity_band) ||
                    vegetation_stop_probe ||
                    (graphics::road_activity_visibility_for_camera(camera.world_height).individual <= .001 ?
                        road_activity_worker.metrics().completed != 0U :
                        road_activity_worker.metrics().actor_completed != 0U);
                // Initial city upload may still carry its coarser startup LOD.
                // Wait for the requested road markings before capturing or
                // timing the settled near view, as for the LOD-return capture.
                const auto requested_road_lod = graphics::corridor_lod_for_visual_detail(visual_road_band);
                const auto requested_road_index = road_lod_index(requested_road_lod);
                const bool retained_road_detail_ready = ready_road_lod_gpu[requested_road_index] ||
                    requested_road_lod == graphics::CorridorRenderLod::Far;
                const bool local_road_detail_ready = !initial_road_build && (
                    !graphics::metro_draw_local_roads(local_activity_band) ||
                    (retained_road_mode ? retained_road_detail_ready : active_road_lod == requested_road_lod) ||
                    road_lod_suppressed_signatures[requested_road_index] == road_lod_signature);
                const bool overview_ready = graphics::metro_draw_detailed_terrain(stable_metro_band) ||
                    graphics::metro_overview_ready_for_view(
                        metro_overview_hash, metro_overview.bounds,
                        metro_ground_fallback_hash, metro_ground_fallback.bounds,
                        camera, window.width(), window.height());
                const bool optional_detail_requested = perf_require_ready_building_details && growable_detail_focus.enabled && !playable_city_capture &&
                    renderer.preview_building_detail_draw_intent(camera, window.width(), window.height()).may_request_optional();
                const bool detail_worker_idle = !building_detail_worker.busy() && !pending_building_detail;
                const bool detail_ready = !perf_require_ready_building_details || !optional_detail_requested || perf_detail_streaming_skipped ||
                    (perf_detail_evaluated && frame_phases.building_detail_ready == frame_phases.building_detail_wanted &&
                        detail_worker_idle && !construction_update && !construction_recheck && !pending_native_body_proof &&
                        !authored_building_upload_required && !building_upload_required);
                if (local_trees_ready && local_actors_ready && local_road_detail_ready && overview_ready && detail_ready) {
                    perf_ready_scene_frame = rendered_frames;
                    if (perf_require_ready_building_details) {
                        perf_ready_detail = {frame_phases.building_detail_ready, frame_phases.building_detail_wanted, detail_worker_idle};
                        core::log_format(core::LogLevel::Info, "Performance ready building details: requested={} evaluated={} ready={} wanted={} worker_idle={}",
                            optional_detail_requested, perf_detail_evaluated, perf_ready_detail.ready, perf_ready_detail.wanted, detail_worker_idle);
                    }
                }
                else if (rendered_frames % 600U == 0U)
                    core::log(core::LogLevel::Info, std::format(
                        "Performance readiness gates: trees={} actors={} roads={} overview={} height={:.1f} local_band={} stable_band={} road_lod={} visual_band={} bounds=[{:.1f},{:.1f},{:.1f},{:.1f}]",
                        local_trees_ready, local_actors_ready, local_road_detail_ready, overview_ready,
                        camera.world_height, static_cast<unsigned>(local_activity_band),
                        static_cast<unsigned>(stable_metro_band), static_cast<unsigned>(active_road_lod),
                        static_cast<unsigned>(visual_road_band), metro_overview.bounds.minimum_x,
                        metro_overview.bounds.minimum_y, metro_overview.bounds.maximum_x,
                        metro_overview.bounds.maximum_y));
            }
            if (perf_require_ready_scene && !perf_ready_scene_frame && rendered_frames % 600U == 0U) {
                const auto& vegetation = terrain_vegetation_worker.metrics();
                const auto& resident = renderer.vegetation_visibility_metrics();
                const auto& actors = road_activity_worker.metrics();
                core::log(core::LogLevel::Info, std::format(
                    "Performance scene readiness: vegetation completed={} running={} queued={} installs={} pending={}; actors completed={} expired={} worker_ms={:.2f} publications={} running={} queued={} needs_request={} published_tick={} current_tick={} considered={} candidates={} instances={}; construction_ready={} construction_update={} prepared={} upload_cursor={}/{} base_worker_busy={}",
                    vegetation.completed, vegetation.running, vegetation.queued,
                    resident.scene_installs, resident.pending_tiles, actors.actor_completed,
                    actors.expired, actors.worker_ms, actors.completed, actors.running, actors.queued,
                    road_activity_worker.needs_request(), actors.published_tick, utility_tick,
                    reported_road_activity.considered_segments,
                    reported_road_activity.candidate_vehicle_count + reported_road_activity.candidate_pedestrian_count,
                    inspectable_road_actors.actor_count, construction_scene_ready, bool(construction_update),
                    construction_update && construction_update->prepared,
                    construction_update ? construction_update->upload_cursor : 0U,
                    construction_update ? construction_update->uploads.size() : 0U,
                    construction_base_worker.busy()));
                if (perf_require_ready_building_details) {
                    const bool requested = growable_detail_focus.enabled && !playable_city_capture &&
                        renderer.preview_building_detail_draw_intent(camera, window.width(), window.height()).may_request_optional();
                    core::log_format(core::LogLevel::Info,
                        "Performance detail readiness: requested={} evaluated={} ready={}/{} epoch={} body_ready={} worker_busy={} pending={} failed={} proof_pending={} authored_upload={} building_upload={} recheck={}",
                        requested, perf_detail_evaluated, frame_phases.building_detail_ready,
                        frame_phases.building_detail_wanted, construction_epoch,
                        renderer.building_detail_body_ready(construction_epoch), building_detail_worker.busy(),
                        bool(pending_building_detail), failed_building_detail_tiles.size(),
                        bool(pending_native_body_proof), authored_building_upload_required,
                        building_upload_required, construction_recheck);
                }
            }
            if (mv_path && !mv_just_advanced && !startup_loading_active && game_active &&
                !mv_capture_request && !mv_capture_pending) {
                const bool settled_simulation = simulation_accumulator < fixed_simulation_tick_seconds;
                if (settled_simulation) {
                    // The first frame waits for the scene to converge. Later frames reuse the
                    // already-resident scene: a short wait lets terrain/LOD catch up with the
                    // small camera step without paying the full gate every output frame.
                    const unsigned mv_wait_limit = mv_path->preview != app::MvPreview::Off ? (mv_frame == 0U ? 600U : 2U) : (mv_frame == 0U ? 600U : 6U);
                    if (!perf_ready_scene_frame && ++mv_wait_frames >= mv_wait_limit) {
                        if (!mv_ready_timeout && mv_frame == 0U)
                            core::log_format(core::LogLevel::Warning, "MV frame {} readiness timed out after {} frames", mv_frame, mv_wait_limit);
                        mv_ready_timeout = true;
                        perf_ready_scene_frame = rendered_frames;
                    }
                    if (perf_ready_scene_frame && mv_frame == 0U && mv_settled < mv_path->settle_frames) {
                        ++mv_settled;
                        if (mv_settled < mv_path->settle_frames) perf_ready_scene_frame.reset();
                    }
                    if (perf_ready_scene_frame) {
                        if (!mv_initial_script_started && !perf_build_script_path.empty()) {
                            mv_initial_script_started = true;
                            mv_step = true;
                            perf_ready_scene_frame.reset();
                        } else {
                            if (mv_growth_logged_frame != mv_frame &&
                                (mv_frame % 30U == 0U || mv_frame + 1U == mv_path->frame_count)) {
                                mv_growth_logged_frame = mv_frame;
                                std::array<double, 3> demand{}, supply{};
                                for (const auto& district : utility_diagnostic_districts)
                                    for (std::size_t kind = 0; kind < 3; ++kind) {
                                        demand[kind] += district.demand[kind];
                                        supply[kind] += district.supplied[kind];
                                    }
                                const auto ratio = [&](std::size_t kind) {
                                    return demand[kind] > 0.0 ? std::clamp(supply[kind] / demand[kind], 0.0, 1.0) : 1.0;
                                };
                                const auto& metrics = parcel_buildings.metrics();
                                const auto& external = visual_economy.external_economy();
                                const double import_headroom = visual_goods.construction_import_headroom(utility_tick, routing);
                                std::size_t reachable_chunks = 0;
                                if (import_headroom > 0.0)
                                    for (std::uint32_t chunk = 0; chunk < utility_world.chunks().size(); ++chunk)
                                        if (visual_goods.construction_gateway_reachable(utility_tick, chunk, routing, city_transport_mapping()))
                                            ++reachable_chunks;
                                std::string rejections;
                                for (const auto count : metrics.rejected_reasons) {
                                    if (!rejections.empty()) rejections += ',';
                                    rejections += std::to_string(count);
                                }
                                core::log_format(core::LogLevel::Info,
                                    "MVGrowth: frame={} utility_tick={} population={} buildings={} zone_cells={} frontage_cells={} formed_parcels={} attempts={} rejections=[{}] construction_starts={} residential_demand={} residential_pressure={} power_ratio={} water_ratio={} sewage_ratio={} private_budget={} external_capital={} external_import={} import_headroom={} import_reachable_chunks={}",
                                    mv_frame, utility_tick, utility_world.total_population(), metrics.building_count,
                                    zoned_parcel_metrics.zoning_cells, zoned_parcel_metrics.frontage_cells,
                                    zoned_parcel_metrics.formed_parcels, metrics.development_attempts, rejections,
                                    metrics.construction_starts, current_city_demand[0], current_development_pressure_by_use[0],
                                    ratio(0), ratio(1), ratio(2), parcel_buildings.remaining_private_construction_budget(),
                                    external.capital_availability, external.import_capacity,
                                    import_headroom, reachable_chunks);
                            }
                            if (mv_frame < mv_start_frame || mv_frame % mv_path->frame_step != 0U) {
                                ++mv_frame;
                                if (mv_frame == mv_path->frame_count) { mv_done = true; break; }
                                mv_step = true;
                                mv_wait_frames = 0U;
                                mv_ready_timeout = false;
                                perf_ready_scene_frame.reset();
                                mv_frame_started = std::chrono::steady_clock::now();
                            } else {
                                mv_final_file = mv_path->output_dir / std::format("frame_{:06}.png", mv_frame);
                                mv_temporary_file = mv_path->output_dir / std::format(".mv-{}-{:06}.png", GetCurrentProcessId(), mv_frame);
                                if (std::filesystem::exists(mv_temporary_file)) throw std::runtime_error("MV: temporary output already exists");
                                mv_capture_request = true;
                            }
                        }
                    }
                }
            }
            const auto measured_after = perf_require_ready_scene ?
                perf_ready_scene_frame.value_or(std::numeric_limits<std::uint64_t>::max()-perf_warmup_frames) +
                    perf_warmup_frames : static_cast<std::uint64_t>(std::max(1U,perf_warmup_frames));
            if (perf_warmup_paused && !perf_warmup_released && rendered_frames >= measured_after) {
                perf_warmup_released = true;
                metroplex::app::sampling_profiler_start();
                perf_release_frame = rendered_frames;
                perf_release_tick = utility_tick;
                simulation_accumulator = 0.0;
                last_frame_time = std::chrono::steady_clock::now();
                if (!perf_original_paused)
                    player_ui.speed = perf_fixed_speed == 100U ? ui::SimulationSpeed::Hundred :
                        perf_fixed_speed == 10U ? ui::SimulationSpeed::Ten :
                        perf_fixed_speed == 2U ? ui::SimulationSpeed::Two : ui::SimulationSpeed::One;
                core::log_format(core::LogLevel::Info,
                    "Controlled performance warmup released frame={} tick={} speed={}",
                    rendered_frames, utility_tick, perf_original_paused ? 0U : perf_fixed_speed);
            }
            // Perf phases refer to the previous simulation frame. Exclude the
            // last paused frame: first active frame is release+1, sampled+2.
            const bool controlled_sample_ready = !perf_warmup_paused ||
                (perf_release_frame && rendered_frames > *perf_release_frame + 1U);
            if (native_glass_benchmark_done) break;
#include "engine/app/main_parts/perf_capture_results.inc"
            if (smoke_test && rendered_frames >= 32U) {
                if (!smoke_empty_road_lod_verified || !smoke_metro_chunk_budget_verified ||
                    !smoke_same_road_lod_replacement_verified || !smoke_metro_cold_ready ||
                    smoke_metro_cold_attempts < 6U ||
                    !renderer.verify_staged_metro_uploads(smoke_metro_overview))
                    throw std::runtime_error("DX12 Metro prewarm boundary diagnostic did not complete");
                const auto& metrics = renderer.frame_metrics();
                core::log_format(core::LogLevel::Info,
                    "DX12 prewarm diagnostic: empty road {}, same-LOD replacement {}, Metro chunk budget/readback {}, cold ready after {} staged frames",
                    smoke_empty_road_lod_verified, smoke_same_road_lod_replacement_verified,
                    smoke_metro_chunk_budget_verified, smoke_metro_cold_attempts);
                core::log_format(core::LogLevel::Info, "DX12 terrain/road/building/UI frame: CPU {:.3f} ms GPU {:.3f} ms sim {:.3f} ms draws {} tris {} instance draws {} visible {}/{} culled {} uploads {} rebuilds {} UI draws {} vertices {} terrain pages {} road pages {} building pages {} buildings {} buffers {}/{} bytes",
                    metrics.cpu_submission_ms, metrics.gpu_frame_ms, last_simulation_ms, metrics.draw_calls, metrics.triangles, metrics.instance_draws, metrics.visible_buildings, metrics.resident_instances, metrics.culled_buildings, metrics.last_upload_bytes, metrics.rebuild_count, metrics.ui_draw_calls, metrics.ui_vertices, metrics.visible_terrain_pages, metrics.visible_pages,
                    metrics.visible_building_pages, metrics.visible_buildings, metrics.used_buffer_bytes, metrics.allocated_buffer_bytes);
                break;
            }
#if !defined(METROPLEX_RENDER_BENCHMARK)
            if ((!render_benchmark && perf_capture_path.empty() && !smoke_test &&
                !catalog_visual_capture && !japan_night_capture && !playable_city_capture) || perf_cap_60) {
                const auto frame_cap_started = std::chrono::steady_clock::now();
                frame_phases.frame_tail_ms = std::chrono::duration<double, std::milli>(
                    frame_cap_started - frame_tail_started).count();
                const auto target_frame_time = std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                    std::chrono::duration<double>{1.0 / static_cast<double>(perf_ui_soak ? 60U : shipping_settings.frame_rate_limit)});
                // Include the input/GPU fence wait and message pump in this
                // frame's budget; starting after them quietly lowers the cap.
                const auto deadline = loop_prefix_started + target_frame_time;
                const auto remaining = deadline - std::chrono::steady_clock::now();
                if (remaining > std::chrono::steady_clock::duration::zero()) {
                    bool waited = false;
                    if (frame_timer.handle) {
                        constexpr auto spin_margin = std::chrono::microseconds(450);
                        if (remaining > spin_margin + std::chrono::microseconds(50)) {
                            LARGE_INTEGER due{};
                            due.QuadPart = -std::max<LONGLONG>(1,
                                std::chrono::duration_cast<std::chrono::nanoseconds>(remaining - spin_margin).count() / 100);
                            waited = SetWaitableTimer(frame_timer.handle, &due, 0, nullptr, nullptr, FALSE) &&
                                WaitForSingleObject(frame_timer.handle, 1000) == WAIT_OBJECT_0;
                        } else {
                            waited = true;
                        }
                        if (waited) {
                            while (std::chrono::steady_clock::now() < deadline) {
#ifdef _WIN32
                                YieldProcessor();
#endif
                            }
                        }
                    }
                    if (!waited) {
                        if (perf_cap_60)
                            throw std::runtime_error("high resolution frame timer failed");
                        std::this_thread::sleep_until(deadline);
                    }
                }
                frame_phases.frame_cap_ms += std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - frame_cap_started).count();
            }
#endif
        }
#if defined(METROPLEX_WEB_UI_AVAILABLE)
        if (city_startup_self_test && !city_startup_test_passed)
            throw std::runtime_error("Shinkyo startup regression exited before completion");
#endif
        if (perf_building_lifecycle_test && (!building_lifecycle_probe.completed ||
                building_lifecycle_probe.starts != 6U || building_lifecycle_probe.progressed != 6U ||
                building_lifecycle_probe.completions != 6U))
            throw std::runtime_error("building lifecycle test ended before all six constructions progressed and completed");
        if (experience_acceptance && (!experience.reloaded || experience.first_resident_tick == 0U))
            throw std::runtime_error("Standard experience acceptance did not reach natural residents and save/reload");
        if (mv_path && !mv_done) throw std::runtime_error("MV: rendering stopped before all frames completed");
        if (experience_course &&
            (experience.course_stage != ExperienceCourseStage::Completed ||
                !experience.final_saved || !game_session.tutorial().completed))
            throw std::runtime_error(std::format(
                "Standard experience course did not complete (stage={}, saved={}, tutorial={})",
                experience_course_stage_name(experience.course_stage),
                experience.final_saved, game_session.tutorial().completed));
        landscape_prewarm_stop.request_stop();
        core::log(core::LogLevel::Info, "Shutdown: frame loop exited; preserving settings");
        if (ui_icon_capture_path.empty() && !catalog_visual_capture &&
            !japan_night_capture && !playable_city_capture) {
            if (interactive_window_mode) {
                shipping_settings.fullscreen = window.fullscreen();
                if (!window.fullscreen()) {
                    shipping_settings.width = window.width();
                    shipping_settings.height = window.height();
                }
            }
            std::string final_settings_error;
            (void)shipping::save_settings(runtime_paths.settings_path, shipping_settings, &final_settings_error);
        }
        core::log(core::LogLevel::Info, "Shutdown: waiting for autosave");
        (void)poll_background_autosave(true);
#if defined(METROPLEX_WEB_UI_AVAILABLE)
        // Stop browser callbacks while their captured city/UI state is still alive.
        core::log(core::LogLevel::Info, "Shutdown: closing Web UI");
        web_ui.close();
        core::log(core::LogLevel::Info, "Shutdown: Web UI closed");
#endif
        // Active simulation can leave the latest road-actor presentation job
        // in flight when a bounded capture ends. Join it before tearing down
        // the renderer and the scene state it publishes into.
        core::log(core::LogLevel::Info, "Shutdown: joining road activity worker");
        road_activity_worker.shutdown();
        train_visual_worker.shutdown();
        core::log(core::LogLevel::Info, "Shutdown: retiring renderer");
        window.set_resize_callback({});
        window.set_close_request_callback({});
        renderer.shutdown();
        metroplex::app::stall_watchdog_stop();
        core::log(core::LogLevel::Info, "Shutdown: explicit teardown complete");
        core::shutdown_logging();
        return render_benchmark && (correctness_failed || performance_failed) ? 4 : 0;
    } catch (const StartupCancelled&) {
        metroplex::app::stall_watchdog_stop();
        core::log(core::LogLevel::Info, "Startup cancelled safely; no city save was modified");
        core::shutdown_logging();
        return 0;
    } catch (const std::exception& error) {
        metroplex::app::stall_watchdog_stop();
        core::log_format(core::LogLevel::Fatal, "Metroplex terminated with error: {}", error.what());
        const auto written_path = app::write_fatal_diagnostic_json(
            runtime_paths.log_root,
            shipping::build_version,
            METROPLEX_BUILD_COMMIT,
            METROPLEX_BUILD_DIRTY,
            error.what());
        const auto diagnostic_path = written_path.empty()
            ? (runtime_paths.log_root / "fatal_diagnostic.json")
            : written_path;
        core::shutdown_logging();
        if (report_fatal_to_user) {
            const auto dialog = app::format_fatal_dialog_text(
                app::global_crash_handler_context().language, diagnostic_path);
            MessageBoxW(nullptr, dialog.body.c_str(), dialog.title.c_str(),
                MB_OK | MB_ICONERROR);
        }
        return 1;
    }
}
