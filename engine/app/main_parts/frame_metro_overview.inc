                if (graphics::metro_draw_overview(zoom_band) && !japan_night_showcase && !pv_city_showcase) {
                    // The 16 m material field (cover, normal, bank distance) already unifies
                    // ground representations on the other fixtures. METROPLEX_TERRAIN_MATERIAL_FIELD_JAPAN=0 disables it for Japan.
                    static const bool material_field_japan_enabled = [] {
                        wchar_t value[8]{};
                        return GetEnvironmentVariableW(L"METROPLEX_TERRAIN_MATERIAL_FIELD_JAPAN", value, 8U) != 1U || value[0] != L'0';
                    }();
                    const auto overview_prepare_started = std::chrono::steady_clock::now();
                    metro_snapshot_frame_ms=0.0;
                    drain_metro_overview_prewarm();
                    frame_phases.overview_drain_ms=std::chrono::duration<double,std::milli>(
                        std::chrono::steady_clock::now()-overview_prepare_started).count();
                    const auto ground_footprint = graphics::metro_camera_ground_footprint(
                        camera, window.width(), window.height(), camera.target_height, true);
                    // Keep one world-aligned physical fallback independent of
                    // overview/road LOD. Resident pages replace it at their real
                    // footprints while focus refreshes preserve fine banks and
                    // terrain beneath pages that have not streamed in yet.
                    const auto landscape_revision = terrain_heightfield.render_content_hash();
                    const auto publish_landscape = [&](ResidentLandscapeResult&& ready) {
                        if (ready.epoch != resident_landscape_epoch ||
                            ready.terrain_revision != landscape_revision) return;
                        const auto upload_started = std::chrono::steady_clock::now();
                        renderer.update_metro_ground_fallback(ready.mesh);
                        frame_phases.resident_landscape_ms[2] += std::chrono::duration<double,std::milli>(
                            std::chrono::steady_clock::now()-upload_started).count();
                        const auto surface_started = std::chrono::steady_clock::now();
                        metro_ground_fallback_hash = ready.mesh.content_hash;
                        metro_ground_fallback = std::move(ready.mesh);
                        resident_landscape_focus = ready.focus;
                        resident_landscape_terrain_revision = ready.terrain_revision;
                        if (ready.surface.triangle_count() == 0U)
                            ready.surface.activate(metro_ground_fallback);
                        coarse_ground_surface = std::move(ready.surface);
                        frame_phases.resident_landscape_ms[3] += std::chrono::duration<double,std::milli>(
                            std::chrono::steady_clock::now()-surface_started).count();
                    };
                    const auto capture_resident_snapshot = [&] {
                        const auto started = std::chrono::steady_clock::now();
                        auto snapshot = terrain_heightfield.render_world_snapshot();
                        frame_phases.resident_landscape_ms[0] += std::chrono::duration<double,std::milli>(
                            std::chrono::steady_clock::now()-started).count();
                        return snapshot;
                    };
                    if (resident_landscape_pending.valid() &&
                        resident_landscape_pending.wait_for(std::chrono::seconds{0}) == std::future_status::ready) {
                        const auto started = std::chrono::steady_clock::now();
                        auto ready = resident_landscape_pending.get();
                        frame_phases.resident_landscape_ms[1] += std::chrono::duration<double,std::milli>(
                            std::chrono::steady_clock::now()-started).count();
                        publish_landscape(std::move(ready));
                    }
                    const transport::RoadWorldPosition focus{
                        std::round(camera.center_x / 512.0) * 512.0,
                        std::round(camera.center_y / 512.0) * 512.0};
                    const auto metro_center_for_fp = graphics::metro_overview_center_for_footprint(
                        ground_footprint, graphics::MetroZoomBand::Metropolitan);
                    const auto default_metro_bounds = graphics::metro_overview_bounds(
                        metro_center_for_fp, graphics::MetroZoomBand::Metropolitan);
                    const bool grazing_landscape_view =
                        camera.projection == graphics::CameraProjection::Perspective &&
                        ground_footprint.valid &&
                        (!graphics::metro_overview_covers_footprint(default_metro_bounds, ground_footprint) ||
                         camera.world_height > 12000.0);
                    const transport::RoadWorldPosition anchored_wide_center{
                        std::round(camera.center_x / 16384.0) * 16384.0,
                        std::round(camera.center_y / 16384.0) * 16384.0};
                    const auto coarse_center = grazing_landscape_view ? anchored_wide_center : metro_center_for_fp;
                    const double wide_half_extent = grazing_landscape_view ?
                        std::clamp(std::round(std::max(131072.0, camera.world_height * 4.5) / 8192.0) * 8192.0,
                            131072.0, 327680.0) :
                        graphics::metro_overview_extent_m * 0.5;
                    const auto landscape_bounds = grazing_landscape_view ?
                        graphics::RoadRenderBounds{
                            coarse_center.x - wide_half_extent, coarse_center.y - wide_half_extent,
                            coarse_center.x + wide_half_extent, coarse_center.y + wide_half_extent} :
                        default_metro_bounds;
                    if (ground_footprint.valid && metro_ground_fallback.terrain.vertices.empty()) {
                        const auto coarse_started = std::chrono::steady_clock::now();
                        // Only initial world preparation waits. Build on the
                        // same worker as hot updates to prime its bounded
                        // focus-independent physical sample cache.
                        auto initial = std::make_shared<std::packaged_task<graphics::MetroOverviewMesh()>>(
                            [snapshot = capture_resident_snapshot(), landscape_bounds, coarse_center, focus, keyart_world] {
                                auto base = (terrain::terrain_generator_is_blueprint(snapshot->config().generator_version) ||
                                    snapshot->config().generator_version==terrain::terrain_generator_new200k_version ||
                                    snapshot->config().fixture==terrain::TerrainFixture::Natural ||
                                    terrain::terrain_generator_is_japanese_coast(snapshot->config().generator_version)) ?
                                    graphics::build_metro_resident_landscape(*snapshot, landscape_bounds, focus, true) :
                                    graphics::build_metro_overview(*snapshot, nullptr, nullptr,
                                        graphics::MetroZoomBand::Metropolitan, nullptr, coarse_center, false, {}, true, focus);
                                if (keyart_world) app::keyart::refine_overview(base);
                                if (!keyart_world && (!terrain::terrain_fixture_is_japan(snapshot->config().fixture) || material_field_japan_enabled))
                                    base.material_field=graphics::build_terrain_material_field(*snapshot,focus.x,focus.y);
                                graphics::prepare_overview_virtual_ranges(base);
                                graphics::prepare_overview_surface_water(base);
                                return base;
                            });
                        auto initial_ready = initial->get_future();
                        const bool worker_was_busy = resident_landscape_pending.valid();
                        // Diagnostic: METROPLEX_DIAG_SHARED_LANDSCAPE_WORKER=1 restores the old single-worker queueing.
                        static const bool shared_landscape_worker_diag =
                            GetEnvironmentVariableW(L"METROPLEX_DIAG_SHARED_LANDSCAPE_WORKER", nullptr, 0U) != 0U;
                        ((worker_was_busy && !shared_landscape_worker_diag) ? resident_landscape_initial_jobs : resident_landscape_jobs).submit_named("initial resident landscape",
                            [initial, coarse_started, worker_was_busy] {
                                // A stale hot update from the previous world still
                                // owns the single worker; the log shows how long the
                                // load queued behind it.
                                const auto waited = std::chrono::duration<double,std::milli>(
                                    std::chrono::steady_clock::now()-coarse_started).count();
                                if (waited > 1000.0 || worker_was_busy)
                                    core::log_format(core::LogLevel::Info,
                                        "Initial resident landscape queued {:.0f} ms (previous job pending: {})",
                                        waited, worker_was_busy);
                                (*initial)();
                            });
                        while (initial_ready.wait_for(std::chrono::milliseconds{100}) !=
                               std::future_status::ready) {
                            metroplex::app::stall_watchdog_beat();
                        }
                        auto base = initial_ready.get();
                        publish_landscape({std::move(base), focus,
                            resident_landscape_epoch, landscape_revision});
                        core::log_format(core::LogLevel::Info,
                            "Resident landscape base: vertices {} build/upload {:.2f} ms",
                            metro_ground_fallback.terrain.vertices.size(),
                            std::chrono::duration<double,std::milli>(
                                std::chrono::steady_clock::now()-coarse_started).count());
                    } else if (ground_footprint.valid && !resident_landscape_pending.valid() &&
                        (focus.x != resident_landscape_focus.x || focus.y != resident_landscape_focus.y ||
                            landscape_revision != resident_landscape_terrain_revision ||
                            (grazing_landscape_view ?
                                (std::abs(metro_ground_fallback.bounds.minimum_x - landscape_bounds.minimum_x) > 4096.0 ||
                                 std::abs(metro_ground_fallback.bounds.maximum_x - landscape_bounds.maximum_x) > 4096.0 ||
                                 std::abs(metro_ground_fallback.bounds.minimum_y - landscape_bounds.minimum_y) > 4096.0 ||
                                 std::abs(metro_ground_fallback.bounds.maximum_y - landscape_bounds.maximum_y) > 4096.0) :
                                !graphics::metro_overview_covers_footprint(metro_ground_fallback.bounds, ground_footprint)))) {
                        auto task = std::make_shared<std::packaged_task<ResidentLandscapeResult()>>(
                            [snapshot = capture_resident_snapshot(), landscape_bounds, coarse_center,
                                focus, epoch = resident_landscape_epoch, landscape_revision, keyart_world] {
                                auto base = (terrain::terrain_generator_is_blueprint(snapshot->config().generator_version) ||
                                    snapshot->config().generator_version==terrain::terrain_generator_new200k_version ||
                                    snapshot->config().fixture==terrain::TerrainFixture::Natural ||
                                    terrain::terrain_generator_is_japanese_coast(snapshot->config().generator_version)) ?
                                    graphics::build_metro_resident_landscape(*snapshot, landscape_bounds, focus, true) :
                                    graphics::build_metro_overview(*snapshot, nullptr, nullptr,
                                        graphics::MetroZoomBand::Metropolitan, nullptr, coarse_center, false, {}, true, focus);
                                if (keyart_world) app::keyart::refine_overview(base);
                                if (!keyart_world && (!terrain::terrain_fixture_is_japan(snapshot->config().fixture) || material_field_japan_enabled))
                                    base.material_field=graphics::build_terrain_material_field(*snapshot,focus.x,focus.y);
                                graphics::prepare_overview_virtual_ranges(base);
                                graphics::prepare_overview_surface_water(base);
                                graphics::MetroOverviewSurfaceSampler surface;
                                surface.activate(base);
                                return ResidentLandscapeResult{std::move(base), focus, epoch,
                                    landscape_revision, std::move(surface)};
                            });
                        resident_landscape_pending = task->get_future();
                        resident_landscape_jobs.submit_named("resident landscape focus", [task] { (*task)(); });
                    }
                    const auto coverage = graphics::metro_landscape_coverage(
                        camera, window.width(), window.height(),
                        terrain_config.fixture == terrain::TerrainFixture::JapanFull);
                    const auto overview_band = coverage.band;
                    const bool grazing_overview_center =
                        !coverage.covers && camera.projection == graphics::CameraProjection::Perspective;
                    const auto overview_center = ground_footprint.valid ?
                        (grazing_overview_center ? anchored_wide_center : coverage.center) :
                        graphics::metro_overview_center(camera.center_x, camera.center_y, overview_band);
                    const transport::RoadWorldPosition snapped_rock_focus{
                        std::round(camera.center_x / 256.0) * 256.0,
                        std::round(camera.center_y / 256.0) * 256.0};
                    const std::optional<transport::RoadWorldPosition> rock_focus =
                        zoom_band <= graphics::MetroZoomBand::Block ?
                            std::optional{snapped_rock_focus} : std::nullopt;
                    const auto next_hash = metro_overview_request_hash(
                        overview_band, overview_center, rock_focus);
                    // A completed same-world camera request remains useful even
                    // if the player moved again while it was building. Prefer the
                    // exact request, otherwise publish the best covering result
                    // before waiting for the new focus. This prevents starvation.
                    auto candidate_index = metro_band_index(overview_band);
                    auto candidate_hash = next_hash;
                    if (!ready_metro_overviews[candidate_index] ||
                        ready_metro_overview_hashes[candidate_index] != next_hash) {
                        double best_distance = std::numeric_limits<double>::infinity();
                        for (std::size_t i = 0; i < ready_metro_overviews.size(); ++i) {
                            const auto& ready = ready_metro_overviews[i];
                            if (!ready) continue;
                            const bool covers_ready = coverage.covers ?
                                graphics::metro_overview_covers_footprint(ready->bounds, ground_footprint) :
                                (camera.center_x >= ready->bounds.minimum_x + 16384.0 &&
                                 camera.center_x <= ready->bounds.maximum_x - 16384.0 &&
                                 camera.center_y >= ready->bounds.minimum_y + 16384.0 &&
                                 camera.center_y <= ready->bounds.maximum_y - 16384.0);
                            if (!covers_ready) continue;
                            const double distance = std::hypot(
                                (ready->bounds.minimum_x+ready->bounds.maximum_x)*.5-camera.center_x,
                                (ready->bounds.minimum_y+ready->bounds.maximum_y)*.5-camera.center_y);
                            if (distance < best_distance) {
                                best_distance = distance;
                                candidate_index = i;
                                candidate_hash = ready_metro_overview_hashes[i];
                            }
                        }
                    }
                    if (next_hash != metro_overview_hash) desired_metro_stage_hash = candidate_hash;
                    if (next_hash != metro_overview_hash) {
                        const auto overview_started = std::chrono::steady_clock::now();
                        const auto index = candidate_index;
                        bool overview_changed = false;
                        if (startup_loading_active && metro_overview_hash == 0U &&
                            ready_metro_overviews[index] != nullptr &&
                            ready_metro_overview_hashes[index] == candidate_hash) {
                            // This is the first world, not a speculative LOD
                            // replacement. No previous overview must coexist.
                            // Install it directly behind the responsive loader,
                            // rather than rejecting it against transient initial
                            // upload memory and waiting 120 frames to retry.
                            renderer.cancel_staged_metro_overview();
                            renderer.update_metro_overview(*ready_metro_overviews[index]);
                            metro_overview = std::move(*ready_metro_overviews[index]);
                            overview_ground_surface.activate(metro_overview);
                            ready_metro_overviews[index].reset();
                            ready_metro_overview_gpu.fill(false);
                            staged_metro_overview_owner.reset();
                            staged_metro_overview_request_hash = 0U;
                            staged_metro_overview_content_hash = 0U;
                            overview_changed = true;
                        } else if (ready_metro_overviews[index] != nullptr &&
                            ready_metro_overview_hashes[index] == candidate_hash &&
                            ready_metro_overview_gpu[index]) {
                            const auto content_hash = ready_metro_overviews[index]->content_hash;
                            const bool owns_staged_slot = staged_metro_overview_owner == index &&
                                staged_metro_overview_request_hash == candidate_hash &&
                                staged_metro_overview_content_hash == content_hash;
                            if (owns_staged_slot &&
                                renderer.activate_staged_metro_overview(content_hash)) {
                                const auto install_started=std::chrono::steady_clock::now();
                                metro_overview = std::move(*ready_metro_overviews[index]);
                                overview_ground_surface.activate(metro_overview);
                                ready_metro_overviews[index].reset();
                                ready_metro_overview_gpu.fill(false);
                                staged_metro_overview_owner.reset();
                                staged_metro_overview_request_hash = 0U;
                                staged_metro_overview_content_hash = 0U;
                                overview_changed = true;
                                frame_phases.overview_install_ms+=std::chrono::duration<double,std::milli>(
                                    std::chrono::steady_clock::now()-install_started).count();
                            } else {
                                // The renderer has one overview staging slot. A
                                // newer band's upload may have replaced it.
                                // Clear the stale flag so this band is restaged.
                                ready_metro_overview_gpu[index] = false;
                                if (staged_metro_overview_owner == index) {
                                    staged_metro_overview_owner.reset();
                                    staged_metro_overview_request_hash = 0U;
                                    staged_metro_overview_content_hash = 0U;
                                    renderer.cancel_staged_metro_overview();
                                }
                            }
                        } else {
                            // The bounded ground fallback already covers the new
                            // footprint, even when the old overview does not. Never
                            // build/upload the entire replacement on the render thread.
                            schedule_metro_overview_prewarm(
                                overview_band, overview_center, next_hash, rock_focus);
                        }
                        if (overview_changed) {
                            core::log_format(core::LogLevel::Info,
                                "Landscape overview activated: band {} vertices {} target height {}",
                                static_cast<unsigned>(overview_band), metro_overview.terrain.vertices.size(), camera.target_height);
                            metro_overview_hash = candidate_hash;
                            benchmark_overview_updated = true;
                            benchmark_overview_ms = std::chrono::duration<double, std::milli>(
                                std::chrono::steady_clock::now() - overview_started).count();
                        }
                    }
                    // Visible work wins over speculation. Otherwise the next-band
                    // request replaces the pending current-band request every frame.
                    if (zoom_band != (terrain_config.fixture == terrain::TerrainFixture::JapanFull ?
                            graphics::MetroZoomBand::National : graphics::MetroZoomBand::Metropolitan) &&
                        metro_overview_hash == next_hash) {
                        const auto anticipated_band = static_cast<graphics::MetroZoomBand>(
                            static_cast<unsigned>(zoom_band) + 1U);
                        const auto anticipated_world_height = [&] {
                            switch (anticipated_band) {
                            case graphics::MetroZoomBand::Close: return 16.0;
                            case graphics::MetroZoomBand::Block: return 400.0;
                            case graphics::MetroZoomBand::District: return 2000.0;
                            case graphics::MetroZoomBand::City: return 10000.0;
                            case graphics::MetroZoomBand::Metropolitan: return 30000.0;
                            case graphics::MetroZoomBand::National: return 120000.0;
                            }
                            return camera.world_height;
                        }();
                        auto anticipated_camera = camera;
                        anticipated_camera.world_height = anticipated_world_height;
                        anticipated_camera.distance = std::max(8.0, anticipated_world_height * 1.8);
                        const auto anticipated_footprint = graphics::metro_camera_ground_footprint(
                            anticipated_camera, window.width(), window.height(),
                            anticipated_camera.target_height, true);
                        const auto anticipated_coverage = graphics::metro_landscape_coverage(
                            anticipated_camera, window.width(), window.height(),
                            terrain_config.fixture == terrain::TerrainFixture::JapanFull);
                        const auto anticipated_overview_band = anticipated_coverage.band;
                        const auto anticipated_center = anticipated_footprint.valid ?
                            anticipated_coverage.center : graphics::metro_overview_center(
                                camera.center_x, camera.center_y, anticipated_overview_band);
                        const std::optional<transport::RoadWorldPosition> anticipated_rock_focus =
                            anticipated_band <= graphics::MetroZoomBand::Block ?
                                std::optional{snapped_rock_focus} : std::nullopt;
                        const auto anticipated_hash = metro_overview_request_hash(
                            anticipated_overview_band, anticipated_center, anticipated_rock_focus);
                        if (anticipated_hash != metro_overview_hash) {
                            desired_metro_stage_hash = anticipated_hash;
                            schedule_metro_overview_prewarm(anticipated_overview_band,
                                anticipated_center, anticipated_hash, anticipated_rock_focus);
                        }
                    }
                    frame_phases.overview_prepare_ms += std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - overview_prepare_started).count();
                    frame_phases.overview_snapshot_ms=metro_snapshot_frame_ms;
                    if (*std::max_element(frame_phases.resident_landscape_ms.begin(),
                        frame_phases.resident_landscape_ms.end()) > 50.0)
                        core::log_format(core::LogLevel::Info,
                            "Resident landscape foreground: frame={} camera=({:.2f},{:.2f}) snapshot_ms={:.3f} get_ms={:.3f} upload_ms={:.3f} surface_ms={:.3f}",
                            rendered_frames, camera.center_x, camera.center_y,
                            frame_phases.resident_landscape_ms[0], frame_phases.resident_landscape_ms[1],
                            frame_phases.resident_landscape_ms[2], frame_phases.resident_landscape_ms[3]);
                }
