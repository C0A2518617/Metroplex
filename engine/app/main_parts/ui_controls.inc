        const auto apply_ui_control = [&](ui::UiControlId control) {
            using enum ui::UiControlId;
            if (control == CaptureOnly) return;
            if (control >= StationExtend3 && control <= StationExtend15) {
                constexpr std::array cars{3U, 8U, 10U, 12U, 15U};
                const auto index = static_cast<std::size_t>(control) - static_cast<std::size_t>(StationExtend3);
                begin_station_extension(static_cast<rail::RailStationId>(world_selection.current().id), cars[index]);
                return;
            }
            if (control == StationExtendApply) {
                apply_station_extension(station_extension_preview.station_id,
                    station_extension_preview.cars, station_extension_revision);
                return;
            }
            if (control == StationExtendCancel) { cancel_station_extension(); return; }

            const auto required_unlock = [&]() -> std::optional<game::UnlockId> {
                if (control == RoadCollector) return game::UnlockId::Collector;
                if (control == RoadArterial) return game::UnlockId::Arterial;
                if (control == RoadHighway) return game::UnlockId::Highway;
                if (control == ZoneIndustrial) return game::UnlockId::Industrial;
                if (control == Civic || control == CivicFire || control == CivicPolice ||
                    control == CivicHealthcare || control == CivicEducation || control == CivicPoliceSmall || control == CivicHealthcareSmall || control == CivicFireSmall || control == CivicEducationSmall || control == CivicPoliceMajor || control == CivicFireMajor || control == CivicHealthcareMajor || control == CivicEducationMajor)
                    return game::UnlockId::CivicServices;
                if (control == RailTrack || control == RailStation ||
                    control == RailDepot || control == RailService ||
                    control == RailTrackSingle || control == RailTrackDouble ||
                    control == RailTrackElevated || control == RailTrackUnderground ||
                    control == RailStationSurface || control == RailStationElevated ||
                    control == RailStationUnderground || control == RailStationLocal ||
                    control == RailStationCentral || control == RailStationIsland)
                    return game::UnlockId::Rail;
                if (control == RailServiceRapid) return game::UnlockId::RapidRail;
                return std::nullopt;
            }();
            if (required_unlock && !game_session.is_unlocked(*required_unlock)) {
                if (*required_unlock == game::UnlockId::Industrial)
                    notification_feed.push(industrial_unlock_message(), ui::NotificationSeverity::Notice, utility_tick);
                else notification_feed.push("Milestone not reached yet",
                    ui::NotificationSeverity::Notice, utility_tick);
                return;
            }
            if (control != NewGameCancel && control != SettingsBack)
                audio_system.emit(audio::make_audio_event(audio::AudioEventType::UiConfirm, utility_tick));
            if (control == TutorialSkip) { game_session.skip_tutorial(); player_ui.tutorial_active = false; return; }
            if (control == ToggleDataPanel) {
                player_ui.data_panel_open = !player_ui.data_panel_open;
                if (player_ui.data_panel_open) {
                    player_ui.context_panel_open = false;
                    if (player_ui.category != ui::BuildCategory::Data) {
                        clear_player_views();
                        player_ui.screen = ui::UiScreen::City;
                        player_ui.category = ui::BuildCategory::Data;
                        player_ui.tool = ui::PlayerTool::Select;
                        player_ui.active_option = DataDevelopment;
                        development_view = true;
                        player_ui.overlay = ui::OverlayKind::LandDevelopment;
                        preview_upload_required = true;
                        (void)game_session.record_action(
                            game::TutorialAction::DataViewOpened, utility_tick);
                    }
                } else if (player_ui.category == ui::BuildCategory::Data) {
                    clear_player_views();
                    player_ui.tool = ui::PlayerTool::Inspect;
                    player_ui.active_option = ui::UiControlId::CaptureOnly;
                }
                return;
            }
            if (control == CloseContext) {
                clear_player_views();
                player_ui.screen = ui::UiScreen::City;
                player_ui.tool = ui::PlayerTool::Inspect;
                player_ui.data_panel_open = false;
                player_ui.context_panel_open = false;
                return;
            }
            if (control == TrainCabView) {
                if (train_cab_view) {
                    camera = train_cab_return_camera;
                    train_cab_view = false;
                    train_cab_previous_pose.reset(); train_cab_identity.reset();
                    train_cab_current_pose.reset();
                    train_cab_previous_eye_pose.reset();
                    train_cab_current_eye_pose.reset();
                    train_cab_speed_kmh = 0.0;
                    notification_feed.push("前面展望を終了しました", ui::NotificationSeverity::Info,
                        utility_tick);
                    return;
                }
                const auto pose = select_cab_pose();
                if (!pose || train_visual_length(pose->service_id) <= 0.0) {
                    notification_feed.push("運行中の実車がありません",
                        ui::NotificationSeverity::Warning, utility_tick);
                    return;
                }
                train_cab_return_camera = camera;
                train_cab_previous_pose = *pose;
                train_cab_current_pose = *pose;
                const auto* authored_runtime = rail_vertical_slice.train_vehicle_runtime();
                const bool authored = authored_runtime != nullptr && rail_vertical_slice.train_visible() &&
                    rail_vertical_slice.visible_train_service_id() == pose->service_id;
                train_cab_identity = identity_for_train(authored ? *authored_runtime : generic_rail_vehicle_runtime,
                    *pose, authored);
                managed_rail_service = pose->service_id;
                train_cab_view = true;
                train_cab_previous_eye_pose = select_leading_cab_pose(*pose);
                train_cab_current_eye_pose = train_cab_previous_eye_pose;
                player_ui.overview_active = false;
                if (const auto view = graphics::build_rail_cab_view(
                        *train_cab_previous_eye_pose, *train_cab_current_eye_pose, 1.0,
                        train_visual_length(pose->service_id))) {
                    camera = view->camera;
                    train_cab_speed_kmh = view->speed_kmh;
                }
                notification_feed.push("実車の前面展望 · Vで戻る",
                    ui::NotificationSeverity::Info, utility_tick);
                return;
            }
            if (control == Overview) {
                if (!player_ui.overview_active) {
                    clear_player_views();
                    player_ui.data_panel_open = false;
                    player_ui.context_panel_open = false;
                    overview_return_world_height = camera.world_height;
                    camera.world_height = camera_maximum_world_height();
                    if (terrain_config.fixture == terrain::TerrainFixture::JapanFull) {
                        japan_overview_return_x = camera.center_x;
                        japan_overview_return_z = camera.center_y;
                        japan_overview_return_yaw = camera.yaw;
                        japan_overview_return_pitch = camera.pitch;
                        camera.center_x = terrain::japan_full_world_x(138.5);
                        camera.center_y = terrain::japan_full_world_z(38.2);
                        camera.yaw = 0.0;
                        camera.pitch = 0.0;
                    }
                } else {
                    camera.world_height = std::clamp(overview_return_world_height, 2.0, camera_maximum_world_height());
                    if (terrain_config.fixture == terrain::TerrainFixture::JapanFull) {
                        camera.center_x = japan_overview_return_x;
                        camera.center_y = japan_overview_return_z;
                        camera.yaw = japan_overview_return_yaw;
                        camera.pitch = japan_overview_return_pitch;
                    }
                }
                player_ui.overview_active = !player_ui.overview_active;
                camera.distance = std::max(8.0, camera.world_height * 1.8);
                refresh_terrain_visual(camera.world_height, 0U);
                terrain_upload_required = true;
                water_upload_required = true;
                return;
            }
            if (control == UtilityPower || control == DataPower || control == DataUtilities)
                (void)game_session.record_action(game::TutorialAction::ElectricityViewOpened, utility_tick);
            if (control == UtilityWater || control == DataWater)
                (void)game_session.record_action(game::TutorialAction::WaterViewOpened, utility_tick);
            if (control == UtilitySewage || control == DataSewage)
                (void)game_session.record_action(game::TutorialAction::SewageViewOpened, utility_tick);
            if (control == CityCenter) {
                const auto start = terrain_heightfield.suggested_start();
                camera.center_x = start.available ? start.world_x : 0.0;
                camera.center_y = start.available ? start.world_z : 0.0;
                // Imported large cities can lie far from the new-world start.
                // Center their occupied district without changing terrain or saves.
                if (parcel_buildings.buildings().size() >= 8192U) {
                    double min_x=std::numeric_limits<double>::infinity();
                    double min_z=min_x, max_x=-min_x, max_z=-min_x;
                    for (const auto& entity : parcel_buildings.buildings()) {
                        if (entity.lifecycle == building::BuildingLifecycleState::Demolished ||
                            entity.lifecycle == building::BuildingLifecycleState::Vacant ||
                            entity.lifecycle == building::BuildingLifecycleState::Planned) continue;
                        const auto* parcel=std::as_const(parcel_buildings).find(entity.parcel);
                        if (!parcel) continue;
                        min_x=std::min(min_x,parcel->footprint.center_x);
                        max_x=std::max(max_x,parcel->footprint.center_x);
                        min_z=std::min(min_z,parcel->footprint.center_z);
                        max_z=std::max(max_z,parcel->footprint.center_z);
                    }
                    if (min_x <= max_x && min_z <= max_z) {
                        camera.center_x=(min_x+max_x)*.5;
                        camera.center_y=(min_z+max_z)*.5;
                    }
                }
                camera.target_height = static_cast<double>(terrain_heightfield.sample_render_height(
                    camera.center_x, camera.center_y));
                camera_velocity_x = 0.0;
                camera_velocity_z = 0.0;
                return;
            }
            if (control == QuickSave) {
                (void)save_active_city();
                return;
            }
            if (control == HighResolution) {
                camera.high_resolution = !camera.high_resolution;
                return;
            }
            if (control == Props) {
                clear_player_views();
                player_ui.screen = ui::UiScreen::City;
                player_ui.tool = ui::PlayerTool::Props;
                player_ui.context_panel_open = false;
                player_ui.data_panel_open = false;
                return;
            }
            if (control == OpenMenu) {
                if (player_ui.speed != ui::SimulationSpeed::Paused)
                    pause_resume_speed = player_ui.speed;
                player_ui.speed = ui::SimulationSpeed::Paused;
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                if (web_ui_enabled) {
                    player_ui.screen = ui::UiScreen::City;
                    web_pause_menu_open = true;
                    audio_system.emit(audio::make_audio_event(audio::AudioEventType::Pause, utility_tick));
                    return;
                }
#endif
                player_ui.screen = ui::UiScreen::PauseMenu;
                audio_system.emit(audio::make_audio_event(audio::AudioEventType::Pause, utility_tick));
                return;
            }
            if (control == NewGameTerrainPrev) { cycle_pending_terrain_fixture(-1); return; }
            if (control == NewGameTerrainNext) { cycle_pending_terrain_fixture(1); return; }
            if (control == NewGameSeedReroll) {
                if (!terrain::terrain_fixture_is_japan(pending_terrain_config.fixture))
                    pending_terrain_config.seed = new_game_seed();
                return;
            }
            if (control == NewGameWaterDown || control == NewGameWaterUp) {
                if (pending_terrain_config.fixture != terrain::TerrainFixture::Flat &&
                    !terrain::terrain_fixture_is_japan(pending_terrain_config.fixture) &&
                    pending_terrain_config.fixture != terrain::TerrainFixture::Natural &&
                    !terrain::terrain_generator_is_japanese_coast(pending_terrain_config.generator_version) &&
                    !terrain::terrain_generator_is_blueprint(pending_terrain_config.generator_version)) {
                    const double delta = control == NewGameWaterUp ? 1.0 : -1.0;
                    pending_terrain_config.water_level = std::clamp(pending_terrain_config.water_level + delta, -20.0, 20.0);
                }
                return;
            }
            if (control == NewGameCancel) { audio_system.emit(audio::make_audio_event(audio::AudioEventType::UiCancel, utility_tick)); player_ui.screen = ui::UiScreen::MainMenu; player_ui.speed = ui::SimulationSpeed::Paused; return; }
            if (control == NewGameConfirm) { if(player_ui.screen==ui::UiScreen::NewGameSetup && !new_world_creation.creating()) start_new_game(); return; }
            if (control == MainNewGame) {
                if(new_world_creation.creating())return;
                new_world_creation.reset_status();
                core::log(core::LogLevel::Info, "UI: New Game selected");
                pending_tutorial_enabled = true;
                pending_rail_ready_start = false;
                pending_tutorial_course = game::TutorialCourse::CityFoundation;
                pending_terrain_config = terrain_config;
                pending_terrain_config.fixture = terrain::TerrainFixture::Japan;
                pending_terrain_config.generator_version =
                    terrain::terrain_generator_japan_dem_version;
                pending_terrain_config.blueprint_preset =
                    terrain::TerrainBlueprintPreset::RiverTerrace;
                pending_terrain_config.water_level = 0.0;
                pending_terrain_config.seed = 0x4A4150414E44454DULL;
                player_ui.screen = ui::UiScreen::NewGameSetup;
                player_ui.tool = ui::PlayerTool::Select;
                player_ui.speed = ui::SimulationSpeed::Paused;
                audio_system.emit(audio::make_audio_event(audio::AudioEventType::UiOpen, utility_tick));
                return;
            }
            if (control == MainContinue || control == MainLoadGame) {
                (void)poll_background_autosave(true);
                if (const auto save_id = save_manager.continue_save_id()) {
                    (void)load_save_id(*save_id);
                }
                return;
            }
            if (control == MainSettings || control == PauseSettings) {
                web_settings_return_to_pause = control == PauseSettings || web_pause_menu_open;
                web_pause_menu_open = false;
                player_ui.screen = ui::UiScreen::Settings;
                audio_system.emit(audio::make_audio_event(audio::AudioEventType::UiOpen, utility_tick));
                return;
            }
            if (control == MainCredits) {
                player_ui.screen = ui::UiScreen::Credits;
                player_ui.speed = ui::SimulationSpeed::Paused;
                audio_system.emit(audio::make_audio_event(
                    audio::AudioEventType::UiOpen, utility_tick));
                return;
            }
            if (control == SupportOpenLogs) {
                std::error_code directory_error;
                std::filesystem::create_directories(runtime_paths.log_root, directory_error);
                const auto opened = !directory_error && reinterpret_cast<std::intptr_t>(
                    ShellExecuteW(window.native_handle(), L"open", runtime_paths.log_root.c_str(),
                        nullptr, nullptr, SW_SHOWNORMAL)) > 32;
                support_action_status = opened ? "診断フォルダーを開きました。" :
                    "診断フォルダーを開けませんでした。";
                notification_feed.push(support_action_status,
                    opened ? ui::NotificationSeverity::Info : ui::NotificationSeverity::Warning,
                    utility_tick);
                return;
            }
            if (control == SupportOpenGuide) {
                const auto guide = runtime_paths.install_root / "SUPPORT.md";
                const auto opened = std::filesystem::is_regular_file(guide) &&
                    reinterpret_cast<std::intptr_t>(ShellExecuteW(window.native_handle(), L"open",
                        guide.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
                support_action_status = opened ? "サポートガイドを開きました。" :
                    "SUPPORT.mdを開けませんでした。";
                notification_feed.push(support_action_status,
                    opened ? ui::NotificationSeverity::Info : ui::NotificationSeverity::Warning,
                    utility_tick);
                return;
            }
            if (control == SupportCopySummary) {
                const auto summary = std::format(
                    "Metroplex diagnostic summary\r\nVersion: {}\r\nCommit: {}\r\nBuild dirty: {}\r\nPackage identity: {}\r\nPlatform: Windows 11 x64\r\nLogs: %LOCALAPPDATA%\\Metroplex\\logs\r\n",
                    shipping::build_version, METROPLEX_BUILD_COMMIT, METROPLEX_BUILD_DIRTY,
                    METROPLEX_PACKAGE_IDENTITY);
                const auto wide_size = MultiByteToWideChar(CP_UTF8, 0, summary.data(),
                    static_cast<int>(summary.size()), nullptr, 0);
                bool copied = false;
                if (wide_size > 0 && OpenClipboard(window.native_handle())) {
                    if (EmptyClipboard()) {
                        const auto memory = GlobalAlloc(GMEM_MOVEABLE,
                            static_cast<SIZE_T>(wide_size + 1) * sizeof(wchar_t));
                        if (memory != nullptr) {
                            if (auto* destination = static_cast<wchar_t*>(GlobalLock(memory))) {
                                MultiByteToWideChar(CP_UTF8, 0, summary.data(),
                                    static_cast<int>(summary.size()), destination, wide_size);
                                destination[wide_size] = L'\0';
                                GlobalUnlock(memory);
                                copied = SetClipboardData(CF_UNICODETEXT, memory) != nullptr;
                            }
                            if (!copied) GlobalFree(memory);
                        }
                    }
                    CloseClipboard();
                }
                support_action_status = copied ? "診断概要をクリップボードへコピーしました。" :
                    "診断概要をコピーできませんでした。";
                notification_feed.push(support_action_status,
                    copied ? ui::NotificationSeverity::Info : ui::NotificationSeverity::Warning,
                    utility_tick);
                return;
            }
            if (control == SettingsMute) {
                shipping_settings.muted = !shipping_settings.muted;
                audio_system.set_settings({shipping_settings.master_volume, shipping_settings.ui_volume, shipping_settings.effects_volume,
                    shipping_settings.ambient_volume, shipping_settings.music_volume, shipping_settings.muted});
                return;
            }
            if (control == SettingsAutosaveDown || control == SettingsAutosaveUp) {
                constexpr std::array<std::uint32_t, 8U> choices{{
                    0U, 60U, 120U, 300U, 600U, 900U, 1800U, 3600U,
                }};
                const auto current = shipping_settings.autosave_interval_seconds;
                if (control == SettingsAutosaveUp) {
                    const auto next = std::find_if(choices.begin(), choices.end(),
                        [&](std::uint32_t value) { return value > current; });
                    shipping_settings.autosave_interval_seconds =
                        next == choices.end() ? choices.back() : *next;
                } else {
                    const auto previous = std::find_if(choices.rbegin(), choices.rend(),
                        [&](std::uint32_t value) { return value < current; });
                    shipping_settings.autosave_interval_seconds =
                        previous == choices.rend() ? choices.front() : *previous;
                }
                save_manager.set_autosave_interval(std::chrono::seconds{shipping_settings.autosave_interval_seconds}); return;
            }
            if (control == SettingsGraphicsLow || control == SettingsGraphicsMedium || control == SettingsGraphicsHigh || control == SettingsGraphicsCinematic) {
                shipping_settings.graphics = control == SettingsGraphicsCinematic ? shipping::GraphicsPreset::Cinematic :
                    control == SettingsGraphicsLow ? shipping::GraphicsPreset::Low :
                    control == SettingsGraphicsHigh ? shipping::GraphicsPreset::High : shipping::GraphicsPreset::Medium;
                apply_graphics_quality();
                refresh_terrain_visual(camera.world_height, 0U);
                terrain_upload_required = true;
                return;
            }
            if (control == SettingsCinematicLens) {
                shipping_settings.cinematic_lens = !shipping_settings.cinematic_lens;
                renderer.set_cinematic_lens(shipping_settings.cinematic_lens);
                return;
            }
            if (control == SettingsPanDown) { shipping_settings.pan_speed = std::max(0.35F, shipping_settings.pan_speed - 0.15F); return; }
            if (control == SettingsPanUp) { shipping_settings.pan_speed = std::min(2.5F, shipping_settings.pan_speed + 0.15F); return; }
            if (control == SettingsZoomDown) { shipping_settings.zoom_speed = std::max(0.35F, shipping_settings.zoom_speed - 0.15F); return; }
            if (control == SettingsZoomUp) { shipping_settings.zoom_speed = std::min(2.5F, shipping_settings.zoom_speed + 0.15F); return; }
            if (control == SettingsEdgeScroll) { shipping_settings.edge_scroll = !shipping_settings.edge_scroll; return; }
            if (control == SettingsFullscreen) { (void)apply_window_fullscreen(!window.fullscreen()); return; }
            if (control == SettingsVsync) { shipping_settings.vsync = !shipping_settings.vsync; apply_graphics_quality(); return; }
            if (control == SettingsFrameRateDown) {
                shipping_settings.frame_rate_limit = std::max(30U, shipping_settings.frame_rate_limit - 30U); return;
            }
            if (control == SettingsFrameRateUp) {
                shipping_settings.frame_rate_limit = std::min(240U, shipping_settings.frame_rate_limit + 30U); return;
            }
            if (control == SettingsPerformanceOverlay) {
                shipping_settings.performance_overlay = !shipping_settings.performance_overlay;
                return;
            }
            if (control == SettingsSave) {
                if (interactive_window_mode) {
                    shipping_settings.fullscreen = window.fullscreen();
                    if (!window.fullscreen()) {
                        shipping_settings.width = window.width();
                        shipping_settings.height = window.height();
                    }
                }
                std::string save_error;
                if (!shipping::save_settings(runtime_paths.settings_path, shipping_settings, &save_error))
                    core::log_format(core::LogLevel::Warning, "Settings save failed: {}", save_error);
                return;
            }
            if (control == SettingsBack) {
                if (player_ui.screen == ui::UiScreen::Credits) {
                    player_ui.screen = ui::UiScreen::MainMenu;
                    player_ui.speed = ui::SimulationSpeed::Paused;
                    audio_system.emit(audio::make_audio_event(
                        audio::AudioEventType::UiClose, utility_tick));
                    return;
                }
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                if (web_ui_enabled) {
                    if (game_active && web_settings_return_to_pause) {
                        player_ui.screen = ui::UiScreen::City;
                        web_pause_menu_open = true;
                    } else {
                        player_ui.screen = game_active ? ui::UiScreen::City : ui::UiScreen::MainMenu;
                    }
                    web_settings_return_to_pause = false;
                    audio_system.emit(audio::make_audio_event(audio::AudioEventType::UiClose, utility_tick));
                    return;
                }
#endif
                player_ui.screen = game_active ? ui::UiScreen::PauseMenu : ui::UiScreen::MainMenu;
                audio_system.emit(audio::make_audio_event(audio::AudioEventType::UiClose, utility_tick));
                return;
            }
            if (control == MainQuit || control == PauseQuit || control == ExitDesktop) { PostMessageW(window.native_handle(), WM_CLOSE, 0, 0); return; }
            if (control == PauseResume) {
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                if (web_ui_enabled) {
                    web_pause_menu_open = false;
                    player_ui.screen = ui::UiScreen::City;
                    player_ui.speed = pause_resume_speed;
                    audio_system.emit(audio::make_audio_event(audio::AudioEventType::Resume, utility_tick));
                    return;
                }
#endif
                return_to_city(); audio_system.emit(audio::make_audio_event(audio::AudioEventType::Resume, utility_tick)); return;
            }
            if (control == PauseExit) {
                player_ui.screen = ui::UiScreen::ExitMenu;
                player_ui.speed = ui::SimulationSpeed::Paused;
                audio_system.emit(audio::make_audio_event(audio::AudioEventType::UiOpen, utility_tick));
                return;
            }
            if (control == ExitCancel) {
                player_ui.screen = ui::UiScreen::PauseMenu;
                audio_system.emit(audio::make_audio_event(audio::AudioEventType::UiCancel, utility_tick));
                return;
            }
            if (control == ExitTitle) {
                if (!confirm_leave_active_city(false)) return;
                web_pause_menu_open = false;
                game_active = false;
                player_ui.screen = ui::UiScreen::MainMenu;
                player_ui.speed = ui::SimulationSpeed::Paused;
                audio_system.emit(audio::make_audio_event(audio::AudioEventType::MenuEnter, utility_tick));
                return;
            }
            if (control == PauseSave) {
                (void)save_active_city();
                return;
            }
            if (control == PauseLoad) {
                (void)poll_background_autosave(true);
                if (const auto save_id = save_manager.continue_save_id()) {
                    (void)load_save_id(*save_id);
                }
                return;
            }
            if (control == PauseMainMenu) {
                if (!confirm_leave_active_city(false)) return;
                game_active = false;
                player_ui.screen = ui::UiScreen::MainMenu; player_ui.speed = ui::SimulationSpeed::Paused;
                audio_system.emit(audio::make_audio_event(audio::AudioEventType::MenuEnter, utility_tick)); return;
            }
            if (control == DemoContinueToFull) {
                if (!demo_build || !game_active ||
                    game_session.rules().mode != game::GameMode::Demo ||
                    !save_active_city()) return;
                constexpr wchar_t steam_store_url[] = L"steam://store/5143900";
                constexpr wchar_t web_store_url[] =
                    L"https://store.steampowered.com/app/5143900/";
                auto opened = reinterpret_cast<std::intptr_t>(ShellExecuteW(
                    window.native_handle(), L"open", steam_store_url,
                    nullptr, nullptr, SW_SHOWNORMAL)) > 32;
                if (!opened) opened = reinterpret_cast<std::intptr_t>(ShellExecuteW(
                    window.native_handle(), L"open", web_store_url,
                    nullptr, nullptr, SW_SHOWNORMAL)) > 32;
                if (!opened) {
                    notification_feed.push("City saved; Steam could not be opened",
                        ui::NotificationSeverity::Warning, utility_tick);
                    core::log(core::LogLevel::Warning,
                        "Demo city saved, but the Steam store could not be opened");
                }
                return;
            }
            if (control == DemoExit) {
                if (game_active && !save_active_city()) return;
                player_ui.screen = ui::UiScreen::MainMenu;
                game_active = false;
                return;
            }
            if (control == Pause) {
                if (player_ui.screen == ui::UiScreen::City)
                    player_commands.enqueue(ui::SetSimulationSpeedCommand{ui::SimulationSpeed::Paused});
                return;
            }
            if (control == SpeedOne || control == SpeedTwo || control == SpeedFour) {
                const auto speed = control == SpeedOne ? ui::SimulationSpeed::One :
                    control == SpeedTwo ? ui::SimulationSpeed::Two : ui::SimulationSpeed::Four;
                player_commands.enqueue(ui::SetSimulationSpeedCommand{speed});
                return;
            }
            if (control == CityScreen || control == StatisticsScreen || control == FinanceScreen ||
                control == MunicipalitiesScreen || control == RailServicesScreen || control == NotificationsScreen || control == SettingsScreen) {
                clear_player_views();
                player_ui.data_panel_open = false;
                player_ui.context_panel_open = false;
                player_ui.screen = control == CityScreen ? ui::UiScreen::City :
                    control == StatisticsScreen ? ui::UiScreen::Statistics :
                    control == FinanceScreen ? ui::UiScreen::Finance :
                    control == MunicipalitiesScreen ? ui::UiScreen::Municipalities :
                    control == RailServicesScreen ? ui::UiScreen::RailServices :
                    control == NotificationsScreen ? ui::UiScreen::Notifications : ui::UiScreen::Settings;
                player_ui.tool = ui::PlayerTool::Select;
                if (control == FinanceScreen) (void)game_session.record_action(game::TutorialAction::FinanceOpened, utility_tick);
                return;
            }
            if (control == InspectTool) {
                clear_player_views(); player_ui.screen = ui::UiScreen::City; player_ui.tool = ui::PlayerTool::Inspect;
                player_ui.data_panel_open = false; player_ui.context_panel_open = false; return;
            }
            const auto adjust_tax = [&](finance::RevenueCategory category, std::size_t index, double delta) {
                const auto rates = visual_finance.tax_rates();
                player_commands.enqueue(ui::SetTaxRateCommand{category, std::clamp(rates[index] + delta, 0.0, 0.20)});
            };
            if (control == TaxResidentialDown || control == TaxResidentialUp) { adjust_tax(finance::RevenueCategory::ResidentialProperty, 0U, control == TaxResidentialUp ? 0.001 : -0.001); return; }
            if (control == TaxCommercialDown || control == TaxCommercialUp) { adjust_tax(finance::RevenueCategory::CommercialProperty, 1U, control == TaxCommercialUp ? 0.001 : -0.001); return; }
            if (control == TaxIndustrialDown || control == TaxIndustrialUp) { adjust_tax(finance::RevenueCategory::IndustrialProperty, 2U, control == TaxIndustrialUp ? 0.001 : -0.001); return; }
            if (control == TaxOfficeDown || control == TaxOfficeUp) { adjust_tax(finance::RevenueCategory::OfficeProperty, 3U, control == TaxOfficeUp ? 0.001 : -0.001); return; }
            const auto adjust_funding = [&](civic::CivicServiceType service, std::size_t index, double delta) {
                const auto funding = visual_finance.civic_funding();
                player_commands.enqueue(ui::SetFundingCommand{service, std::clamp(funding[index] + delta, 0.0, 2.0)});
            };
            if (control == FundingFireDown || control == FundingFireUp) { adjust_funding(civic::CivicServiceType::Fire, 0U, control == FundingFireUp ? 0.05 : -0.05); return; }
            if (control == FundingPoliceDown || control == FundingPoliceUp) { adjust_funding(civic::CivicServiceType::Police, 1U, control == FundingPoliceUp ? 0.05 : -0.05); return; }
            if (control == FundingHealthcareDown || control == FundingHealthcareUp) { adjust_funding(civic::CivicServiceType::Healthcare, 2U, control == FundingHealthcareUp ? 0.05 : -0.05); return; }
            if (control == FundingEducationDown || control == FundingEducationUp) { adjust_funding(civic::CivicServiceType::Education, 3U, control == FundingEducationUp ? 0.05 : -0.05); return; }
            if (control == RailPrevious || control == RailNext) {
                const auto services = rail_network.services();
                if (!services.empty()) {
                    auto found = std::find_if(services.begin(), services.end(), [&](const auto& value) { return value.id == managed_rail_service; });
                    std::size_t index = found == services.end() ? 0U : static_cast<std::size_t>(found - services.begin());
                    index = control == RailNext ? (index + 1U) % services.size() : (index + services.size() - 1U) % services.size();
                    managed_rail_service = services[index].id;
                }
                return;
            }
            if (control == RailTrainsetsDown || control == RailTrainsetsUp || control == RailToggleActive) {
                const auto services = rail_network.services();
                const auto found = std::find_if(services.begin(), services.end(), [&](const auto& value) { return value.id == managed_rail_service; });
                if (found != services.end()) {
                    ui::ManagementResult edit{};
                    if (control == RailToggleActive) {
                        edit = found->state == rail::RailOperatingState::Active ?
                            ui::apply_rail_service_edit(rail_network, ui::SetRailStateEdit{
                                found->id, rail::RailOperatingState::Suspended}) :
                            ui::auto_commission_rail_service(rail_network, found->id);
                    } else {
                        const auto trainsets = control == RailTrainsetsUp ?
                            found->assigned_trainsets + 1U :
                            found->assigned_trainsets == 0U ? 0U : found->assigned_trainsets - 1U;
                        if (trainsets == 0U && found->state == rail::RailOperatingState::Active)
                            (void)rail_network.set_service_state(found->id, rail::RailOperatingState::Suspended);
                        edit = found->depot_id == 0U && trainsets != 0U ?
                            ui::auto_commission_rail_service(rail_network, found->id, trainsets) :
                            ui::apply_rail_service_edit(rail_network, ui::SetRailTrainsetsEdit{
                                found->id, trainsets});
                    }
                    if (edit.success && control == RailTrainsetsDown)
                        withdraw_unallocated_rail_vehicles(managed_rail_service);
                    rail_network.tick(utility_tick);
                    refresh_rail_demand();
                    // A prerequisite action acknowledges a new authoritative
                    // snapshot even on refusal; an old preview never stays armed.
                    if (station_extension_active) {
                        station_extension_preview=evaluate_station_extension(
                            station_extension_preview.station_id,station_extension_preview.cars);
                        player_ui.station_extension_valid=station_extension_preview.placement.valid;
                    }
                    ++station_extension_revision;
                    notification_feed.push(edit.message, edit.success ? ui::NotificationSeverity::Info : ui::NotificationSeverity::Warning, utility_tick);
                }
                return;
            }
            if (control == MunicipalityPrevious || control == MunicipalityNext) {
                const auto count = parcel_buildings.municipality_aggregates().size();
                if (count != 0U) managed_municipality = control == MunicipalityNext ? (managed_municipality + 1U) % count : (managed_municipality + count - 1U) % count;
                return;
            }
            if (control == NotificationAcknowledge) {
                const auto visible = advisor_notifications.visible(); if (!visible.empty()) (void)advisor_notifications.acknowledge(visible.front()->id); return;
            }
            if (control == NotificationNavigate) {
                const auto visible = advisor_notifications.visible();
                if (!visible.empty()) {
                    const auto& target = visible.front()->signal.target;
                    if (target.screen) player_ui.screen = *target.screen;
                    if (target.data_view) {
                        clear_player_views(); player_ui.screen = ui::UiScreen::City; player_ui.category = ui::BuildCategory::Data; player_ui.tool = ui::PlayerTool::Select;
                        const auto metric = *target.data_view;
                        player_ui.active_option = metric == ui::DataMetric::AirPollution ? DataAirPollution : metric == ui::DataMetric::NoisePollution ? DataNoise : metric == ui::DataMetric::WaterPollution ? DataWaterPollution :
                            metric == ui::DataMetric::Congestion || metric == ui::DataMetric::TrafficVolume || metric == ui::DataMetric::Accessibility ? DataTransportation :
                            metric == ui::DataMetric::RailRidership ? DataRail : metric == ui::DataMetric::FreightFlow || metric == ui::DataMetric::FreightBottleneck ? DataFreight :
                            metric == ui::DataMetric::PowerCoverage || metric == ui::DataMetric::PowerStress ? DataPower :
                            metric == ui::DataMetric::WaterCoverage || metric == ui::DataMetric::WaterStress ? DataWater :
                            metric == ui::DataMetric::SewageCoverage || metric == ui::DataMetric::SewageStress ? DataSewage :
                            metric >= ui::DataMetric::WasteCoverage && metric <= ui::DataMetric::TelecomStress ? DataUtilities :
                            metric >= ui::DataMetric::FireCoverage ? DataCivic : metric >= ui::DataMetric::Employment && metric <= ui::DataMetric::IndustrialActivity ? DataEconomy : DataDevelopment;
                        if (player_ui.active_option == DataTransportation) { transport_view = true; transport_view_mode = 4U; player_ui.overlay = ui::OverlayKind::Transportation; }
                        else if (player_ui.active_option == DataFreight) { goods_view = true; goods_view_mode = 3U; player_ui.overlay = ui::OverlayKind::Freight; }
                        else if (player_ui.active_option == DataPower) player_ui.overlay = ui::OverlayKind::Power;
                        else if (player_ui.active_option == DataWater) player_ui.overlay = ui::OverlayKind::Water;
                        else if (player_ui.active_option == DataSewage) player_ui.overlay = ui::OverlayKind::Sewage;
                        else if (player_ui.active_option == DataUtilities) player_ui.overlay = ui::OverlayKind::Power;
                        else if (player_ui.active_option == DataCivic) { civic_view = true; player_ui.overlay = ui::OverlayKind::Civic; }
                        else if (player_ui.active_option == DataEconomy) player_ui.overlay = ui::OverlayKind::Economy;
                        else { development_view = true; player_ui.overlay = ui::OverlayKind::LandDevelopment; }
                        preview_upload_required = true;
                    }
                }
                return;
            }
            if (control == Roads || control == Rail || control == Zoning || control == Utilities || control == Civic ||
                control == Demolition || control == Data) {
                clear_player_views();
                player_ui.data_panel_open = control == Data;
                player_ui.context_panel_open = control != Data;
                player_ui.screen = ui::UiScreen::City;
                player_ui.category = control == Roads ? ui::BuildCategory::Roads : control == Rail ? ui::BuildCategory::Rail : control == Zoning ? ui::BuildCategory::Zoning :
                    control == Utilities ? ui::BuildCategory::Utilities : control == Civic ? ui::BuildCategory::Civic :
                    control == Demolition ? ui::BuildCategory::Demolition : ui::BuildCategory::Data;
                player_ui.tool = control == Roads ? ui::PlayerTool::Road : control == Rail ? ui::PlayerTool::Rail : control == Zoning ? ui::PlayerTool::Zoning :
                    control == Utilities ? ui::PlayerTool::Utility : control == Civic ? ui::PlayerTool::Civic :
                    control == Demolition ? ui::PlayerTool::Demolition : ui::PlayerTool::Select;
                player_ui.active_option = control == Roads ? RoadLocal : control == Rail ? RailTrack : control == Zoning ? ZoneResidential :
                    control == Utilities ? UtilityWater : control == Civic ? CivicFire :
                    control == Data ? DataDevelopment : CaptureOnly;
                if (control == Roads) { road_tool.set_profile(transport::RoadProfile::Local); active_custom_road.reset(); }
                if (control == Rail) player_ui.overlay = ui::OverlayKind::Rail;
                if (control == Zoning) {
                    // The React tray opens with Medium Residential selected.
                    // Reset the complete native tool state as well; retaining
                    // the density from a previous session made that highlight
                    // lie on the next paint stroke.
                    zoning_mode = true; zoning_erase = false; zoning_view = true;
                    zoning_type = land_use::ZoningDesignationType::Residential;
                    zoning_density = 2;
                    zoning_tool.set_alignment_mode(land_use::ZoningAlignmentMode::Grid);
                    zoning_tool.set_mode(land_use::ZoningToolMode::Fill);
                    zoning_tool.set_cell_size(1.0);
                    zoning_tool.set_frontage_depth(zoning_frontage_depth);
                }
                if (control == Utilities) {
                    utility_mode = UtilityMode::Water;
                    utility_facility_mode.reset();
                    player_ui.overlay = ui::OverlayKind::Water;
                    // Utility construction and its corresponding information
                    // view are complementary. Keep both panels open so choosing
                    // a pipe never requires a second trip through Info Views.
                    player_ui.data_panel_open = true;
                    player_ui.context_panel_open = true;
                }
                if (control == Civic) { civic_archetype = civic::CivicFacilityArchetype::Standard; civic_placement_mode = true; direct_building_selection.clear(); direct_building_visual_seed=0; direct_building_palette_preview=false; civic_preview_cost = civic_facility_cost; civic_view = true; civic_service = civic::CivicServiceType::Fire; player_ui.overlay = ui::OverlayKind::Civic; }
                if (control == Data) { development_view = true; player_ui.overlay = ui::OverlayKind::LandDevelopment; }
                if (control == Data) (void)game_session.record_action(game::TutorialAction::DataViewOpened, utility_tick);
                return;
            }
            const bool selects_rail_option = control == RailTrack || control == RailTrackSingle || control == RailTrackDouble ||
                control == RailTrackElevated || control == RailTrackUnderground || control == RailStation ||
                control == RailStationSurface || control == RailStationElevated || control == RailStationUnderground ||
                control == RailStationLocal || control == RailStationCentral || control == RailStationIsland ||
                control == RailDepot || control == RailService || control == RailServiceRapid;
            if (selects_rail_option && regional_transport_tool >= 0) {
                clear_player_views();
                player_ui.screen = ui::UiScreen::City;
                player_ui.category = ui::BuildCategory::Rail;
            }
            player_ui.active_option = control;
            player_ui.tool = player_ui.category == ui::BuildCategory::Roads ? ui::PlayerTool::Road :
                player_ui.category == ui::BuildCategory::Rail ? ui::PlayerTool::Rail :
                player_ui.category == ui::BuildCategory::Zoning ? ui::PlayerTool::Zoning :
                player_ui.category == ui::BuildCategory::Utilities ? ui::PlayerTool::Utility :
                player_ui.category == ui::BuildCategory::Civic ? ui::PlayerTool::Civic : ui::PlayerTool::Select;
            if (selects_rail_option) {
                if (control != RailTrack && control != RailTrackSingle && control != RailTrackDouble &&
                    control != RailTrackElevated && control != RailTrackUnderground) {
                    rail_upgrade_mode = false;
                    upgrade_cache_key.clear();
                }
                player_ui.overlay = ui::OverlayKind::Rail;
                rail_pending_start.reset();
                rail_pending_start_snap.reset();
                rail_pending_control.reset();
                rail_line_builder.clear();
                rail_line_validation = {};
                rail_line_message.clear();
                rail_line_error = false;
                if (control == RailTrackSingle || control == RailTrackDouble ||
                    control == RailTrackElevated || control == RailTrackUnderground) {
                    rail_track_count = control == RailTrackDouble ? 2U : 1U;
                    rail_selected_elevation = control == RailTrackElevated ?
                        rail::RailElevationMode::Elevated :
                        control == RailTrackUnderground ?
                            rail::RailElevationMode::Underground :
                            rail::RailElevationMode::Surface;
                    rail_smooth_grade=true;
                    rail_target_height = rail_selected_elevation == rail::RailElevationMode::Elevated ? 6.0 :
                        rail_selected_elevation == rail::RailElevationMode::Underground ? -6.0 : 0.0;
                }
                if (control == RailService || control == RailServiceRapid) {
                    const bool rapid = control == RailServiceRapid;
                    const auto ordinal = rail_network.services().size() + 1U;
                    rail_line_builder.begin((rapid ? "Metro Rapid " : "Metro Local ") +
                        std::to_string(ordinal), rapid ? rail::RailServiceType::Rapid :
                        rail::RailServiceType::Local);
                    rail_line_validation = rail_line_builder.validate(rail_network);
                    rail_line_message =
                        "Select the first station; click a coloured point to choose its track.";
                }
            } else if (control == RoadLocal) { road_tool.set_profile(transport::RoadProfile::Local); active_custom_road.reset(); }
            else if (control == RoadCollector) { road_tool.set_profile(transport::RoadProfile::Collector); active_custom_road.reset(); }
            else if (control == RoadArterial) { road_tool.set_profile(transport::RoadProfile::Arterial); active_custom_road.reset(); }
            else if (control == RoadHighway) { road_tool.set_profile(transport::RoadProfile::Highway); active_custom_road.reset(); }
            else if (control == ZoneResidential || control == ZoneCommercial || control == ZoneIndustrial || control == ZoneOffice ||
                control == ZoneMixed || control == ZoneClear) {
                zoning_mode = true; zoning_view = true; zoning_erase = control == ZoneClear;
                if (control == ZoneResidential) zoning_type = land_use::ZoningDesignationType::Residential;
                else if (control == ZoneCommercial) zoning_type = land_use::ZoningDesignationType::Commercial;
                else if (control == ZoneIndustrial) zoning_type = land_use::ZoningDesignationType::Industrial;
                else if (control == ZoneOffice) zoning_type = land_use::ZoningDesignationType::Office;
                else if (control == ZoneMixed) zoning_type = land_use::ZoningDesignationType::Mixed;
            } else if(control==UtilityWaterIntakePump || control==UtilityWellPump || control==UtilitySewageOutfall || control==UtilitySewageLiftStation) {
                clear_player_views();
                utility_facility_mode=control==UtilityWaterIntakePump?ui::UtilityFacilityKind::WaterIntakePump:
                    control==UtilityWellPump?ui::UtilityFacilityKind::WellPump:
                    control==UtilitySewageOutfall?ui::UtilityFacilityKind::SewageOutfall:ui::UtilityFacilityKind::SewageLiftStation;
                utility_mode=water::water_facility(*utility_facility_mode)?UtilityMode::Water:UtilityMode::Sewage;
                player_ui.category=ui::BuildCategory::Utilities;player_ui.tool=ui::PlayerTool::Utility;
                player_ui.overlay=utility_overlay_for_mode(utility_mode);
                player_ui.data_panel_open=true;player_ui.context_panel_open=true;
            } else if (control == UtilityWater || control == UtilitySewage || control == UtilityPower) {
                utility_mode = control == UtilityWater ? UtilityMode::Water : control == UtilitySewage ? UtilityMode::Sewage : UtilityMode::Power;
                utility_facility_mode.reset(); pending_utility_node = 0U;
                pending_utility_segment = 0U;
                pending_utility_start.reset(); player_ui.overlay = utility_overlay_for_mode(utility_mode);
                player_ui.data_panel_open = true;
                player_ui.context_panel_open = true;
                (void)game_session.record_action(
                    game::TutorialAction::DataViewOpened, utility_tick);
            } else if (control == CivicFire || control == CivicPolice || control == CivicHealthcare || control == CivicEducation || control == CivicPoliceSmall || control == CivicHealthcareSmall || control == CivicFireSmall || control == CivicEducationSmall || control == CivicPoliceMajor || control == CivicFireMajor || control == CivicHealthcareMajor || control == CivicEducationMajor) {
                utility_facility_mode.reset(); civic_placement_mode = true; direct_building_selection.clear(); direct_building_visual_seed=0; direct_building_palette_preview=false; civic_preview_cost = civic_facility_cost; civic_view = true; player_ui.overlay = ui::OverlayKind::Civic;
                civic_archetype = (control == CivicPoliceSmall || control == CivicHealthcareSmall || control == CivicFireSmall || control == CivicEducationSmall) ? civic::CivicFacilityArchetype::Small : (control == CivicPoliceMajor || control == CivicFireMajor || control == CivicHealthcareMajor || control == CivicEducationMajor) ? civic::CivicFacilityArchetype::Major : civic::CivicFacilityArchetype::Standard;
                civic_preview_cost = civic_facility_cost * civic::civic_archetype_multiplier(civic_archetype);
                civic_service = (control == CivicFire || control == CivicFireSmall || control == CivicFireMajor) ? civic::CivicServiceType::Fire : (control == CivicPolice || control == CivicPoliceSmall || control == CivicPoliceMajor) ? civic::CivicServiceType::Police :
                    (control == CivicHealthcare || control == CivicHealthcareSmall || control == CivicHealthcareMajor) ? civic::CivicServiceType::Healthcare : civic::CivicServiceType::Education;
            } else {
                clear_player_views(); player_ui.category = ui::BuildCategory::Data; player_ui.tool = ui::PlayerTool::Select;
                player_ui.data_panel_open = true; player_ui.context_panel_open = false;
                player_ui.active_option = control;
                if (control == DataDevelopment) { development_view = true; player_ui.overlay = ui::OverlayKind::LandDevelopment; }
                else if (control == DataLandValue) { land_value_view = true; land_value_use = land_use::LandValueUse::Residential; player_ui.overlay = ui::OverlayKind::LandDevelopment; }
                else if (control == DataTransportation) { transport_view = true; transport_view_mode = 4U; player_ui.overlay = ui::OverlayKind::Transportation; }
                else if (control == DataRail) { player_ui.overlay = ui::OverlayKind::Rail; }
                else if (control == DataFreight) { goods_view = true; goods_view_mode = 3U; player_ui.overlay = ui::OverlayKind::Freight; }
                else if (control == DataPower) { player_ui.overlay = ui::OverlayKind::Power; }
                else if (control == DataWater) { player_ui.overlay = ui::OverlayKind::Water; }
                else if (control == DataSewage) { player_ui.overlay = ui::OverlayKind::Sewage; }
                else if (control == DataUtilities) { player_ui.active_option = DataPower; player_ui.overlay = ui::OverlayKind::Power; }
                else if (control == DataCivic) { civic_view = true; civic_placement_mode = false; player_ui.overlay = ui::OverlayKind::Civic; }
                else if (control == DataEconomy) { player_ui.overlay = ui::OverlayKind::Economy; }
                else if (ui::is_environment_view(control)) { player_ui.overlay=ui::OverlayKind::Environment; rebuild_environment(); }
                if (control == DataDevelopment || control == DataLandValue || control == DataTransportation || control == DataRail ||
                    control == DataFreight || control == DataUtilities || control == DataPower ||
                    control == DataWater || control == DataSewage || control == DataCivic ||
                    control == DataEconomy)
                    (void)game_session.record_action(game::TutorialAction::DataViewOpened, utility_tick);
            }
            preview_upload_required = true;
        };
        compile_routing();
        visual_civic.set_road_network_snapshot(routing);
        road_cache.set_driveway_accesses(city_driveway_accesses);
        // Load the render-only bridge before the first expensive road build.
        // A failed or ineligible package retains the original synchronous path.
        if (hachiyo_city_fixture) core::log_format(core::LogLevel::Info,
            "Hachiyo road startup eligibility: page_size={} corridors={} terrain_match={} edited_pages={} selected={} traffic_view={} snow={} tuning={}",
            road_cache.page_size(), corridor_runtime.bindings().size(),
            terrain_heightfield.config() == app::hachiyo_landscape_terrain_config(),
            terrain_heightfield.edited_page_coords().size(), selected.has_value(),
            transport_view && transport_view_mode >= 4U,
            weather_state == graphics::WeatherState::Snow || snow_cover.amount() > .01,
            graphics::city_detail_tuning_revision());
        if (hachiyo_city_fixture && road_cache.page_size() == 32.0 &&
            terrain_heightfield.config() == app::hachiyo_landscape_terrain_config() &&
            terrain_heightfield.edited_page_coords().empty() && !selected &&
            !(transport_view && transport_view_mode >= 4U) &&
            weather_state != graphics::WeatherState::Snow && snow_cover.amount() <= .01) {
            const auto key = app::hachiyo_road_package_key(road_source, terrain_heightfield,
                city_driveway_accesses, corridor_runtime.bindings(), road_cache.page_size());
            core::log_format(core::LogLevel::Info,
                "Hachiyo road startup identity: road={} terrain={} driveways={} corridors={} key={}",
                road_source.state_hash(), terrain_heightfield.render_content_hash(), city_driveway_accesses.size(),
                corridor_runtime.bindings().size(), key);
            initial_road_pages = app::load_hachiyo_road_package(
                runtime_paths.asset_root / "worlds/hachiyo-roads.mpx", key);
            if (initial_road_pages) {
                initial_road_pages->rebuild_views(); initial_road_package_key = key;
                core::log(core::LogLevel::Info, "Hachiyo baked road pages validated before startup build");
                if (use_retained_road_lods() && initial_road_lod_in_range(camera.center_x, camera.center_y)) {
                    initial_road_lod_signature = road_lod_content_signature();
                    initial_road_lod_stamp = road_source.committed_change_stamp();
                    initial_road_lod_terrain_hash = terrain_heightfield.render_content_hash();
                    initial_road_lod_driveways = city_driveway_revision;
                    initial_road_lod_tuning = graphics::city_detail_tuning_revision();
                    initial_road_lod_edit_generation = metro_edit_generation;
                    auto read = std::make_shared<std::packaged_task<InitialRoadLods()>>(
                        [root = runtime_paths.asset_root / "worlds", key] {
                            using graphics::CorridorRenderLod;
                            return InitialRoadLods{
                                app::load_hachiyo_road_package(root / app::hachiyo_initial_road_package_name(CorridorRenderLod::Near), key),
                                app::load_hachiyo_road_package(root / app::hachiyo_initial_road_package_name(CorridorRenderLod::Medium), key)};
                        });
                    initial_road_lod_read = read->get_future();
                    road_lod_prewarm_jobs.submit_named("load Hachiyo initial road LODs", [read] { (*read)(); });
                }
            }
        }
        if (!initial_road_pages) road_cache.rebuild_geometry(road_source);
        if (road_benchmark_count == 0U) run_assignment();
        core::log(core::LogLevel::Info, "Road: straight uses start/end clicks; simple curve uses start/tangent/end clicks; grid uses corner/width/depth clicks; O one-way; G grade; C cycles geometry; [ raises and ] lowers road elevation; B +6m overpass; T tunnel profile; N terrain profile; / select; Delete remove. Simulation: 1/2/4 speed, Space pause/resume. Display: F11 toggles fullscreen. Mouse wheel zoom; hold WASD or middle-drag to smoothly pan; hold Q/E to rotate; hold R/F to change view angle; right-drag rotates an active building placement; Z/X yaw. Zoning and road profiles are selected in the UI. Land value: F1/F2/F3/F4 residential/commercial/industrial/mixed heatmap. Civic: F5/F6/F7/F8 Fire/Police/Healthcare/Education heatmap and click-place facility, Delete removes nearest civic facility. Outcomes: F9 Human Capital, F10 Health. Housing: Shift+F11 price/rent, F12 vacancy, F13 development pressure, F14 density heatmap. Building development: Insert pressure view, Scroll Lock cycles viability/redevelopment/vacancy/density/construction/condition. Property: F15/F16/F17 commercial rent/vacancy/pressure, F18/F19/F20 industrial rent/vacancy/pressure. Migration: F21 attractiveness, F22 net migration, F23 blocked in-migration, F24 employment access/commute. Transport: PageUp job accessibility; PageDown cycles worker accessibility, commute burden, travel time, traffic flow, congestion, V-C. Goods: Home production, End cycle demand/unmet/freight/logistics/import-export. Terrain: +/- raise/lower; H flatten; J smooth; comma/period radius. Hydrology debug: --hydrology-debug. Utilities: U water line, Y sewage line, M power line, V water source, P population, Esc road mode. Diagnostic --diagnostic-city-keys (achievements disabled): I power generator, Shift+I selected-building fire, K treatment.");

