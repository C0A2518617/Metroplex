    const auto runtime_paths = shipping::RuntimePaths::from_process();
    graphics::initialize_baked_residential_lods(runtime_paths.asset_root);
    const bool mtpx_meshes_loaded = graphics::initialize_mtpx_train_meshes(runtime_paths.asset_root);
    if (!tenk_gate::profile_is_isolated(command_line ? std::wstring_view(command_line) : std::wstring_view{},
            runtime_paths.user_data_root)) return 64;
    core::LogRetentionPolicy logging_policy;
    logging_policy.flush_every_message = command_line &&
        std::wstring_view(command_line).find(L"--perf-flush-every-log") != std::wstring_view::npos;
    core::initialize_logging(runtime_paths.log_root / "metroplex.log", logging_policy);
    const bool shutdown_probe_enabled = [] {
        wchar_t value[3]{};
        return GetEnvironmentVariableW(L"METROPLEX_DIAGNOSTIC_SHUTDOWN", value, 3) == 1 && value[0] == L'1';
    }();
    struct ShutdownScopeProbe {
        bool enabled;
        ~ShutdownScopeProbe() noexcept {
            if (enabled) {
                std::fprintf(stderr, "Shutdown probe: automatic scope complete\n");
                std::fflush(stderr);
            }
        }
    } shutdown_scope_probe{shutdown_probe_enabled};
    if (!mtpx_meshes_loaded)
        core::log(core::LogLevel::Warning, "MTPX 1326 mesh kit unavailable; using the built-in commuter mesh");
    graphics::configure_actor_geometry_reporting(runtime_paths.log_root / "actor_geometry",
        std::string(METROPLEX_BUILD_COMMIT)+" dirty="+METROPLEX_BUILD_DIRTY+
        " edition="+METROPLEX_BUILD_EDITION+" steam="+METROPLEX_BUILD_STEAM+
        " web_ui="+METROPLEX_BUILD_WEB_UI+" configuration="+METROPLEX_BUILD_CONFIGURATION);
    core::log(core::LogLevel::Info,"Actor geometry monitor enabled: creation checks and <=1024 CPU vertices/frame; automatic reports in logs/actor_geometry");
    bool report_fatal_to_user = command_line == nullptr || *command_line == L'\0';
    try {
        std::string japan_dem_error;
        if (!terrain::install_japan_playable_dem(
                runtime_paths.asset_root / "geodata" / "japan_national.mjp", &japan_dem_error))
            throw std::runtime_error("could not load playable Japan DEM: " + japan_dem_error);
        {
            // --japan-dem=<file>: diagnostic replacement of the 1:1 elevation
            // data (scripts/generate_test_island.py). Must precede the shipped
            // install, which is skipped once a dataset is active.
            const app::LaunchArguments early_launch_arguments(command_line ? command_line : L"");
            if (const auto override_path = early_launch_arguments.value(L"--japan-dem="); !override_path.empty() &&
                !terrain::install_japan_full_dem_override(std::filesystem::path(override_path), &japan_dem_error))
                throw std::runtime_error("could not load --japan-dem file: " + japan_dem_error);
        }
        if (!terrain::install_japan_full_dem(
                runtime_paths.asset_root / "geodata" / "japan_full.mjp", &japan_dem_error))
            throw std::runtime_error("could not load full-scale Japan DEM: " + japan_dem_error);
        shipping::SettingsState shipping_settings = shipping::default_settings();
        std::string support_action_status = "診断情報は自動送信されません。";
        std::string settings_error;
        (void)shipping::load_settings(runtime_paths.settings_path, shipping_settings, &settings_error);
        graphics::VisualTuningValues visual_tuning;
        const auto visual_inspector_path = runtime_paths.settings_path.parent_path() / "visual_inspector.ini";
        const bool visual_inspector_loaded = app::load_visual_inspector(visual_inspector_path, visual_tuning);
        [[maybe_unused]] std::uint64_t visual_inspector_revision = 1U;
        [[maybe_unused]] std::uint64_t visual_inspector_request_id = 0U;
        std::string visual_inspector_status = visual_inspector_loaded ? "" : "設定を読み込めなかったため初期値を使用しています";
        const auto apply_city_detail_tuning = [&] {
            return graphics::set_city_detail_tuning({
                visual_tuning.get(graphics::VisualTuningId::ParcelDetailDensity),
                visual_tuning.get(graphics::VisualTuningId::BuildingServiceDetailDensity),
                visual_tuning.get(graphics::VisualTuningId::RoadDetailDensity),
                visual_tuning.get(graphics::VisualTuningId::RoadCurbHeight)});
        };
        (void)apply_city_detail_tuning();
        const auto localized_wide = [&](const wchar_t* japanese, const wchar_t* english) {
            return ui::is_japanese_language(shipping_settings.language) ? japanese : english;
        };
        const app::LaunchArguments launch_arguments(command_line ? command_line : L"");
        const auto& arguments = launch_arguments.raw();
        const auto building_stats_argument = launch_arguments.value(L"--dump-building-stats=");
        if (arguments.find(L"--dump-building-stats=") != std::wstring::npos && building_stats_argument.empty())
            throw std::runtime_error("--dump-building-stats requires a path");
        const auto mv_path_argument = launch_arguments.value(L"--mv-path=");
        if (arguments.find(L"--mv-path=") != std::wstring::npos && mv_path_argument.empty())
            throw std::runtime_error("MV: --mv-path requires a JSON path");
        [[maybe_unused]] auto mv_path = mv_path_argument.empty() ? std::optional<app::MvPath>{} :
            std::optional<app::MvPath>{app::read_mv_path(std::filesystem::path(mv_path_argument))};
        const bool mv_new_game = launch_arguments.has_exact_flag(L"--mv-new-game");
        const bool keyart_world = launch_arguments.has_exact_flag(L"--keyart-world");
        if (keyart_world && !mv_new_game) throw std::runtime_error("Keyart requires --mv-new-game");
        if (mv_new_game && !mv_path) throw std::runtime_error("MV: --mv-new-game requires --mv-path");
        const auto mv_preview_argument = launch_arguments.value(L"--mv-preview=");
        if (arguments.find(L"--mv-preview=") != std::wstring::npos) {
            if (!mv_path) throw std::runtime_error("MV: --mv-preview requires --mv-path");
            if (mv_preview_argument == L"off") mv_path->preview = app::MvPreview::Off;
            else if (mv_preview_argument == L"fast") mv_path->preview = app::MvPreview::Fast;
            else throw std::runtime_error("MV: invalid --mv-preview");
        }
        if (mv_path && mv_path->background == app::MvBackground::Transparent)
            throw std::runtime_error("MV: transparent background is not supported yet; use background=green");
        // Steam is opt-in; standalone Standard games still record local intent.
        // Diagnostic and generated-city launches cannot submit remote unlocks.
        platform::steam::Runtime steam_runtime;
        std::string observed_steam_status;
        const auto steam_launch = launch_arguments.steam_policy();
        const bool steam_requested = steam_launch.requested, steam_probe = steam_launch.probe;
        const bool diagnostic_city_keys_requested = steam_launch.diagnostic_city_keys;
        bool achievement_gameplay_launch = steam_launch.achievement_gameplay;
        if(steam_requested || steam_probe) {
            const bool ready=steam_runtime.start(true);
            core::log(ready?core::LogLevel::Info:core::LogLevel::Warning,steam_runtime.status());
            observed_steam_status=steam_runtime.status();
            if(steam_probe) {
                steam_runtime.pump();
                core::log_format(core::LogLevel::Info,"Steam registered achievements: {} (read-only probe)",steam_runtime.achievement_count());
                core::shutdown_logging();
                return ready?0:7;
            }
        }
#ifdef METROPLEX_RENDER_BENCHMARK
        achievement_gameplay_launch=false;
        constexpr bool render_benchmark = true;
#else
        const bool render_benchmark = arguments.find(L"--render-benchmark") != std::wstring::npos;
#endif
        if (render_benchmark) {
            // Keep the fixed gate from being dominated by unrelated desktop
            // scheduler pre-emption while leaving enough priority for the OS,
            // driver, and capture stack to make progress.
            if (!SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS)) {
                core::log(core::LogLevel::Warning, "Could not raise fixed renderer benchmark process priority");
            }
            shipping_settings.width = 1920U;
            shipping_settings.height = 1080U;
            shipping_settings.vsync = false;
            shipping_settings.edge_scroll = false;
            shipping_settings.graphics = shipping::GraphicsPreset::Medium;
        }
        const auto wind_hdr_launch = launch_arguments.wind_hdr_options();
        const bool wind_hdr_v1_explicit = wind_hdr_launch.explicitly_enabled;
        bool wind_hdr_v1_enabled = wind_hdr_launch.enabled;
        const auto& wind_hdr_normal_fixture = wind_hdr_launch.normal_fixture;
        const auto& wind_hdr_emission_override = wind_hdr_launch.emission_override;
        const auto city_launch = launch_arguments.city_options();
        const auto& benchmark_city_argument = city_launch.benchmark;
        const auto& playable_city_argument = city_launch.playable;
        const bool playable_city_fixture = !playable_city_argument.empty();
        const bool shinkyo_city_fixture=playable_city_argument==L"shinkyo";
        const bool hachiyo_city_fixture=playable_city_argument==L"hachiyo";
        const bool corridor_station_capture_early =
            arguments.find(L"--corridor-station-capture") != std::wstring::npos;
        const bool new50k_city_fixture = playable_city_argument == L"new50k" ||
            (playable_city_argument == L"50000" && !corridor_station_capture_early);
        const bool new200k_city_fixture = new50k_city_fixture ||
            playable_city_argument == L"new200k" || playable_city_argument == L"200000";
        const bool frontage_city_sample=playable_city_argument==L"tokyo-sample";
        const bool frontage_city_fixture=frontage_city_sample || playable_city_argument==L"tokyo1m";
        const bool physical_city_fixture=new200k_city_fixture || frontage_city_fixture;
        const bool reference_npc_enabled =
            arguments.find(L"--npc-reference-man") != std::wstring::npos;
        if (reference_npc_enabled && !new200k_city_fixture)
            throw std::runtime_error("--npc-reference-man requires --play-city=new200k");
        std::shared_ptr<const graphics::AuthoredPedestrianSet> reference_npc_models;
        if (reference_npc_enabled) {
            std::string npc_error;
            reference_npc_models = graphics::load_authored_pedestrian_set(
                runtime_paths.asset_root / "models" / "reference_man_180cm", &npc_error);
            if (!reference_npc_models)
                throw std::runtime_error("Reference NPC load failed: " + npc_error);
            core::log(core::LogLevel::Info,
                "New200K reference-man NPC replacement loaded (near/mid/far)");
        }
        const bool regional_city_fixture=shinkyo_city_fixture || hachiyo_city_fixture;
        std::uint64_t benchmark_city_population = 0U;
        if (!benchmark_city_argument.empty() || playable_city_fixture) {
            benchmark_city_population = frontage_city_fixture ? app::frontage_city_config(frontage_city_sample).target_population : new200k_city_fixture ? (new50k_city_fixture ? 50'000U : 200'000U) : hachiyo_city_fixture ? app::hachiyo_city_config().target_population : shinkyo_city_fixture ? app::shinkyo_city_config().target_population : std::stoull(playable_city_fixture ?
                playable_city_argument : benchmark_city_argument);
            if (benchmark_city_population == 0U)
                throw std::runtime_error("city fixture population must be greater than zero");
        }
        const bool benchmark_city_build_burst = benchmark_city_population > 0U &&
            arguments.find(L"--benchmark-city-build-burst") != std::wstring::npos;
        const auto visual_scene = launch_arguments.value(L"--visual-scene=");
        const bool road_visual_fixture = visual_scene == L"road-matrix";
        if (road_visual_fixture) benchmark_city_population = 0U;
        const auto road_density_argument = launch_arguments.value(L"--road-density=");
        std::optional<float> forced_time_of_day;
        if (const auto value = launch_arguments.value(L"--time-of-day="); !value.empty()) {
            forced_time_of_day = graphics::wrap_hour(std::stof(value));
        }
        if (mv_path) forced_time_of_day = static_cast<float>(mv_path->start_hour);
        // Presentation-only calendar month (1-12, mid-month) for captures.
        std::optional<float> forced_year_phase;
        if (const auto value = launch_arguments.value(L"--month="); !value.empty()) {
            const auto month = std::clamp(std::stoi(value), 1, 12);
            forced_year_phase = (static_cast<float>(month) - .5F) / 12.0F;
        }
        graphics::WeatherState weather_state = graphics::WeatherState::Clear;
        if (const auto value = launch_arguments.value(L"--weather="); !value.empty()) {
            if (value == L"rain" || value == L"wet")
                weather_state = graphics::WeatherState::Rain;
            else if (value == L"snow")
                weather_state = graphics::WeatherState::Snow;
            else if (value != L"clear" && value != L"sunny")
                throw std::runtime_error("weather must be clear, rain or snow");
        }
        const auto launch_weather_state = weather_state;
        const bool weather_forced = !launch_arguments.value(L"--weather=").empty();
        const auto fixed_road_density = road_density_argument == L"empty" ? FixedRoadDensity::Empty :
            road_density_argument == L"small" ? FixedRoadDensity::Small : FixedRoadDensity::Dense;
        double benchmark_focus_x = fixed_renderer_focus_x;
        double benchmark_focus_z = fixed_renderer_focus_z;
        double benchmark_yaw = fixed_renderer_yaw;
        if (visual_scene == L"junction") {
            benchmark_focus_x = 96.0;
            benchmark_focus_z = 20.0;
            benchmark_yaw = 0.34;
        } else if (visual_scene == L"building-slope") {
            benchmark_focus_x = 4200.0;
            benchmark_focus_z = 0.0;
            benchmark_yaw = 0.56;
        } else if (visual_scene == L"road-earthwork" || visual_scene == L"chiba-earthwork") {
            benchmark_focus_x = 0.0;
            benchmark_focus_z = 0.0;
            benchmark_yaw = 0.58;
        } else if (visual_scene == L"terrain-showcase") {
            if (arguments.find(L"--terrain=mountainous") != std::wstring::npos ||
                arguments.find(L"--terrain=ridge") != std::wstring::npos) {
                benchmark_focus_x = 4200.0;
                benchmark_focus_z = 0.0;
                benchmark_yaw = 0.78;
            } else if (arguments.find(L"--terrain=coastal") != std::wstring::npos) {
                benchmark_focus_x = 0.0;
                benchmark_focus_z = 0.0;
                benchmark_yaw = 0.22;
            } else {
                benchmark_focus_x = 0.0;
                benchmark_focus_z = 0.0;
                benchmark_yaw = 0.28;
            }
        }
        std::filesystem::path benchmark_output_dir = std::filesystem::current_path() / "out";
        if (const auto value = launch_arguments.value(L"--benchmark-output="); !value.empty()) benchmark_output_dir = value;
        const bool demo_build =
#ifdef METROPLEX_DEMO_BUILD
            true;
#else
            arguments.find(L"--demo") != std::wstring::npos;
#endif
        const bool smoke_test = arguments.find(L"--smoke-test") != std::wstring::npos;
        const auto city_soak_source = launch_arguments.value(L"--city-soak-source=");
        const bool city_soak = !city_soak_source.empty();
        const auto roads_zones_gate_output_text = launch_arguments.value(L"--roads-zones-gate-output=");
        const bool roads_zones_gate_requested = !roads_zones_gate_output_text.empty();
        const bool roads_zones_expand = arguments.find(L"--roads-zones-gate-expand") != std::wstring::npos;
        if (!roads_zones_expand && (arguments.find(L"--roads-zones-gate-public-services") != std::wstring::npos ||
            arguments.find(L"--roads-zones-gate-regional-layout") != std::wstring::npos ||
            arguments.find(L"--roads-zones-gate-policy-seed=") != std::wstring::npos))
            throw std::runtime_error("growth policy options require --roads-zones-gate-expand");
        const bool roads_zones_zone_mix_specified = arguments.find(L"--roads-zones-gate-zone-mix") != std::wstring::npos;
        const auto roads_zones_zone_mix_value = launch_arguments.value(L"--roads-zones-gate-zone-mix=");
        if (roads_zones_zone_mix_specified && !roads_zones_expand)
            throw std::runtime_error("--roads-zones-gate-zone-mix requires --roads-zones-gate-expand");
        if (roads_zones_zone_mix_specified && roads_zones_zone_mix_value != L"none" &&
            roads_zones_zone_mix_value != L"industrial" && roads_zones_zone_mix_value != L"office" &&
            roads_zones_zone_mix_value != L"both")
            throw std::runtime_error("invalid zone mix; expected none, industrial, office, or both");
        const std::string roads_zones_zone_mix = roads_zones_zone_mix_value == L"industrial" ? "industrial" :
            roads_zones_zone_mix_value == L"office" ? "office" : roads_zones_zone_mix_value == L"both" ? "both" : "none";
        const bool roads_zones_municipal_bonds = arguments.find(L"--roads-zones-gate-municipal-bonds") != std::wstring::npos;
        if (roads_zones_municipal_bonds && !roads_zones_expand)
            throw std::runtime_error("--roads-zones-gate-municipal-bonds requires --roads-zones-gate-expand");
        const bool roads_zones_capital_subsidy = arguments.find(L"--roads-zones-gate-capital-subsidy") != std::wstring::npos;
        if (roads_zones_capital_subsidy && !roads_zones_expand)
            throw std::runtime_error("--roads-zones-gate-capital-subsidy requires --roads-zones-gate-expand");
        const bool roads_zones_local_grant = arguments.find(L"--roads-zones-gate-local-grant") != std::wstring::npos;
        const auto roads_zones_local_grant_mode = launch_arguments.value(L"--roads-zones-gate-local-grant=");
        if (!roads_zones_local_grant_mode.empty() && roads_zones_local_grant_mode != L"holdings")
            throw std::runtime_error("invalid local grant mode; expected holdings");
        if (roads_zones_local_grant && !roads_zones_expand)
            throw std::runtime_error("--roads-zones-gate-local-grant requires --roads-zones-gate-expand");
        if (roads_zones_expand && !roads_zones_gate_requested)
            throw std::runtime_error("--roads-zones-gate-expand requires --roads-zones-gate-output");
        if (roads_zones_expand && arguments.find(L"--roads-zones-gate-industry-comparison") != std::wstring::npos)
            throw std::runtime_error("expanding R/C diagnostic cannot be combined with industry comparison");
        tenk_gate::Runtime roads_zones_gate;
        if (roads_zones_gate_requested && (arguments.find(L"--city-soak") != std::wstring::npos ||
            arguments.find(L"--play-city") != std::wstring::npos || arguments.find(L"--benchmark") != std::wstring::npos ||
            arguments.find(L"--perf-") != std::wstring::npos || arguments.find(L"self-test") != std::wstring::npos ||
            arguments.find(L"--smoke-test") != std::wstring::npos || arguments.find(L"--visual-scene") != std::wstring::npos))
            throw std::runtime_error("roads/zones gate requires an independent normal NewGame run");
        const bool save_self_test = arguments.find(L"--save-self-test") != std::wstring::npos;
        [[maybe_unused]] const bool city_systems_self_test = arguments.find(L"--city-systems-self-test") != std::wstring::npos;
        // Postponed from initial release (docs/方針.md): disabled on Steam launches.
        [[maybe_unused]] const bool asset_builder_mode =
            !steam_requested && launch_arguments.has_exact_flag(L"--asset-builder");
        std::filesystem::path building_visual_capture_dir;
        if (const auto value = launch_arguments.value(L"--building-visual-capture="); !value.empty())
            building_visual_capture_dir = value;
        const bool building_visual_capture = !building_visual_capture_dir.empty();
        std::filesystem::path fallback_building_capture_dir;
        if (const auto value = launch_arguments.value(L"--fallback-building-capture="); !value.empty())
            fallback_building_capture_dir = value;
        const bool fallback_building_capture = !fallback_building_capture_dir.empty();
        std::filesystem::path asset_utility_capture_dir;
        if (const auto value = launch_arguments.value(L"--asset-utility-capture="); !value.empty())
            asset_utility_capture_dir = value;
        const bool asset_utility_capture = !asset_utility_capture_dir.empty();
        const auto spec_shot_ids = launch_arguments.value(L"--spec-shot-ids=");
        const auto spec_shot_view = launch_arguments.value(L"--spec-shot-view=");
        const auto spec_shot_shape_text = launch_arguments.value(L"--spec-shot-shape=");
        const int spec_shot_shape = spec_shot_shape_text.empty() ? 0 : std::stoi(spec_shot_shape_text);
        if (spec_shot_shape < 0 || spec_shot_shape >= 64) throw std::runtime_error("invalid spec shot shape");
        const bool spec_shot_variants = arguments.find(L"--spec-shot-variants") != std::wstring::npos;
        const bool spec_shot = !spec_shot_ids.empty();
        const auto spec_shot_band_text = launch_arguments.value(L"--spec-shot-band=");
        const int spec_shot_band = spec_shot_band_text.empty() ? 0 : std::stoi(spec_shot_band_text);
        if (spec_shot_band < 0 || spec_shot_band > 3) throw std::runtime_error("invalid spec shot band");
        if (spec_shot && !asset_utility_capture) throw std::runtime_error("spec shot requires asset utility capture");
        const auto scene_option = launch_arguments.value(L"--quality-scene=");
        const auto quality_kind_arg = launch_arguments.value(L"--quality-kind=");
        const auto quality_kind = quality_kind_arg.empty() && !scene_option.empty() ? std::wstring{L"track"} : quality_kind_arg;
        const auto quality_index_text = launch_arguments.value(L"--quality-index=");
        const int quality_index = quality_index_text.empty() ? (scene_option.empty() ? -1 : 0) : std::stoi(quality_index_text);
        const auto quality_cant_text = launch_arguments.value(L"--quality-cant-deg=");
        if (arguments.find(L"--quality-cant-deg=") != std::wstring::npos) {
            if (!asset_utility_capture || quality_cant_text.empty())
                throw std::runtime_error("quality cant requires an asset utility capture and an angle");
            std::size_t parsed = 0;
            const double degrees = std::stod(quality_cant_text, &parsed);
            if (parsed != quality_cant_text.size() || !std::isfinite(degrees) || degrees < 0. || degrees > 20.)
                throw std::runtime_error("quality cant angle must be between 0 and 20 degrees");
            graphics::set_rail_cant_capture_override(2. * rail::rail_head_center_offset *
                std::sin(degrees * std::numbers::pi / 180.));
        }
        double quality_curve_radius = 150.0;
        if (const auto radius_text = launch_arguments.value(L"--quality-curve-radius="); !radius_text.empty()) {
            std::size_t parsed = 0;
            quality_curve_radius = std::stod(radius_text, &parsed);
            if (!asset_utility_capture || quality_kind != L"track" || quality_index != 5 ||
                parsed != radius_text.size() || !std::isfinite(quality_curve_radius) ||
                quality_curve_radius < rail::rail_minimum_curve_radius_metres || quality_curve_radius > 400.0)
                throw std::runtime_error("quality curve radius requires track 5 and a radius from the minimum curve radius to 400 m");
        }
        const auto quality_track_view = launch_arguments.value(L"--quality-track-view=");
        if (arguments.find(L"--quality-track-view=") != std::wstring::npos &&
            (!asset_utility_capture || quality_kind!=L"track" || quality_index!=5 ||
             (quality_track_view!=L"head" && quality_track_view!=L"top")))
            throw std::runtime_error("quality track view requires track 5 and head or top");
        const bool quality_lit = launch_arguments.has_exact_flag(L"--quality-lit");
        if (quality_lit && (!asset_utility_capture || quality_kind != L"track" || quality_index < 0))
            throw std::runtime_error("quality-lit requires a track specimen capture");
        const bool cities2_comparison_requested=launch_arguments.has_exact_flag(L"--cities2-comparison");
        if(quality_kind==L"cities2" && !cities2_comparison_requested)
            throw std::runtime_error("cities2 specimen requires explicit comparison flag");
        const auto quality_appearance_text=launch_arguments.value(L"--quality-appearance=");
        if (arguments.find(L"--quality-appearance=")!=std::wstring::npos &&
            quality_appearance_text.empty())
            throw std::runtime_error("quality appearance ID cannot be empty");
        if (!quality_appearance_text.empty() &&
            (!asset_utility_capture || quality_kind!=L"growable" || quality_index<0))
            throw std::runtime_error("quality appearance requires a growable catalog specimen");
        std::string quality_appearance;
        for (const auto character:quality_appearance_text) {
            if (!((character>=L'a' && character<=L'z') ||
                (character>=L'0' && character<=L'9') ||
                character==L'-' || character==L'_'))
                throw std::runtime_error("quality appearance ID must be ASCII lowercase");
            quality_appearance.push_back(static_cast<char>(character));
        }
        const bool quality_rear = arguments.find(L"--quality-rear") != std::wstring::npos;
        const bool quality_close = arguments.find(L"--quality-close") != std::wstring::npos;
        const bool quality_audit_fit = arguments.find(L"--quality-audit-fit") != std::wstring::npos;
        const bool quality_building_reference = arguments.find(L"--quality-building-reference") != std::wstring::npos;
        const bool explicit_quality_resolution = arguments.find(L"--quality-resolution=") != std::wstring::npos;
        const auto quality_capture_resolution = app::reference_capture_resolution(
            launch_arguments.value(L"--quality-resolution="), asset_utility_capture && quality_building_reference);
        if (explicit_quality_resolution && !quality_capture_resolution)
            throw std::runtime_error("quality-resolution requires building-reference capture and 1920x1080 or 2560x1440");
        const bool quality_reference_motion = arguments.find(L"--quality-reference-motion") != std::wstring::npos;
        const bool quality_reference_oblique=arguments.find(L"--quality-reference-oblique")!=std::wstring::npos;
        if(quality_reference_oblique && !quality_building_reference)
            throw std::runtime_error("reference oblique view requires building-reference capture");
        const bool quality_reference_sweep = arguments.find(L"--quality-reference-sweep") != std::wstring::npos;
        const bool quality_reference_terrain_edit = arguments.find(L"--quality-reference-terrain-edit") != std::wstring::npos;
        std::uint64_t quality_reference_warmup=32U;
        if(const auto value=launch_arguments.value(L"--quality-reference-warmup="); !value.empty()) {
            std::size_t parsed=0;
            quality_reference_warmup=std::stoul(value,&parsed);
            if(!quality_building_reference || quality_reference_motion || quality_reference_sweep ||
                parsed!=value.size() || quality_reference_warmup<32U || quality_reference_warmup>600U)
                throw std::runtime_error("reference warmup requires a fixed building reference, 32..600 frames");
        }
        if (quality_reference_terrain_edit && !quality_building_reference)
            throw std::runtime_error("reference terrain edit requires building-reference capture");
        if ((quality_reference_motion || quality_reference_sweep) &&
            (!quality_building_reference || (quality_reference_motion && quality_reference_sweep)))
            throw std::runtime_error("reference diagnostics require a single building-reference capture mode");
        const auto quality_reference_view=launch_arguments.value(L"--quality-reference-view=");
        if(!quality_reference_view.empty() && (!quality_building_reference ||
            (quality_reference_view!=L"oblique" && quality_reference_view!=L"roof" &&
             quality_reference_view!=L"front" && quality_reference_view!=L"left" &&
             quality_reference_view!=L"right" && quality_reference_view!=L"rear" &&
             quality_reference_view!=L"entry")))
            throw std::runtime_error("reference view requires oblique, roof, front, left, right, rear or entry");
        std::uint64_t quality_reference_revision=0U;
        if(const auto text=launch_arguments.value(L"--quality-revision=");!text.empty()) {
            std::size_t parsed=0;quality_reference_revision=std::stoull(text,&parsed);
            if(!quality_building_reference || quality_kind!=L"growable" || parsed!=text.size() || quality_reference_revision==0U)
                throw std::runtime_error("quality revision requires a positive single growable reference revision");
        }
        const bool quality_civic_pass1=arguments.find(L"--quality-civic-pass1")!=std::wstring::npos;
        if(quality_civic_pass1 && (!quality_building_reference || quality_kind!=L"civic" || quality_index!=0))
            throw std::runtime_error("pass1 civic fixture requires the standard fire reference specimen");
        const bool quality_civic_baseline=arguments.find(L"--quality-civic-baseline")!=std::wstring::npos;
        if(quality_civic_baseline && (!asset_utility_capture || quality_kind!=L"civic" || quality_index!=0))
            throw std::runtime_error("baseline civic fixture requires the standard fire photo specimen");
        if (quality_building_reference && (!asset_utility_capture ||
                (quality_kind!=L"growable" && quality_kind!=L"civic") || quality_index<0 ||
                (quality_kind==L"civic" && quality_index>=8)))
            throw std::runtime_error("building reference camera requires a single growable or civic capture");
        const bool quality_house_eye = quality_kind==L"growable" &&
            (quality_index==44 || (quality_index==0 && arguments.find(L"--quality-house-eye")!=std::wstring::npos)) &&
            (arguments.find(L"--quality-house-eye")!=std::wstring::npos ||
             arguments.find(L"--quality-house-equipment")!=std::wstring::npos);
        const bool quality_residential_rebuild = quality_kind==L"growable" && std::find(
            assets::residential_rebuilds::indices.begin(),assets::residential_rebuilds::indices.end(),
            quality_index)!=assets::residential_rebuilds::indices.end();
        const bool quality_industrial_rebuild = quality_kind==L"growable" && quality_index>=0 &&
            assets::industrial_rebuilds::contains(static_cast<std::size_t>(quality_index));
        const bool quality_low_office_rebuild = quality_kind==L"growable" && quality_index>=0 &&
            assets::low_office_rebuilds::contains(static_cast<std::size_t>(quality_index));
        const bool quality_medium_office_rebuild = quality_kind==L"growable" && quality_index>=0 &&
            assets::medium_office_rebuilds::contains(static_cast<std::size_t>(quality_index));
        const bool quality_complete_site = quality_residential_rebuild || quality_industrial_rebuild || quality_low_office_rebuild || quality_medium_office_rebuild;
        const bool quality_estate_eye = quality_kind==L"growable" && (quality_index==3 || quality_index==4 || quality_complete_site) &&
            arguments.find(L"--quality-house-eye")!=std::wstring::npos;
        const auto quality_estate_view = launch_arguments.value(L"--quality-estate-view=");
        if (!quality_estate_view.empty() && (!asset_utility_capture || quality_kind!=L"growable" ||
            (quality_index!=3 && quality_index!=4 && !quality_complete_site) ||
            (quality_estate_view!=L"front" && quality_estate_view!=L"left" &&
             quality_estate_view!=L"right" && quality_estate_view!=L"rear" && quality_estate_view!=L"roof")))
            throw std::runtime_error("estate view requires a complete authored site and front, rear, left, right or roof");
        const bool quality_shop_eye = quality_kind==L"growable" && quality_index==9 &&
            arguments.find(L"--quality-shop-eye")!=std::wstring::npos;
        const auto quality_view = launch_arguments.value(L"--quality-view=");
        const auto quality_lod_text = launch_arguments.value(L"--quality-lod=");
        const auto quality_zoom_text = launch_arguments.value(L"--quality-zoom=");
        const auto quality_paint = launch_arguments.value(L"--quality-paint=");
        const bool quality_vehicle_options = arguments.find(L"--quality-view=") != std::wstring::npos ||
            arguments.find(L"--quality-lod=") != std::wstring::npos ||
            arguments.find(L"--quality-zoom=") != std::wstring::npos ||
            arguments.find(L"--quality-paint=") != std::wstring::npos;
        if (quality_vehicle_options && (!asset_utility_capture ||
                quality_kind != L"vehicle-style" || quality_index < 0 || quality_index >= 8))
            throw std::runtime_error("quality view, LOD, zoom and paint require a vehicle-style specimen");
        for (const auto* option : {L"--quality-view=", L"--quality-lod=", L"--quality-zoom=", L"--quality-paint="})
            if (arguments.find(option) != std::wstring::npos && launch_arguments.value(option).empty())
                throw std::runtime_error("vehicle quality option cannot be empty");
        if (!quality_view.empty() && quality_view != L"reference" && quality_view != L"front" &&
            quality_view != L"side" && quality_view != L"rear" && quality_view != L"rear-quarter")
            throw std::runtime_error("quality view must be reference, front, side, rear or rear-quarter");
        const auto* quality_vehicle_paint = [&]() -> const graphics::LiftbackPaint* {
            if (quality_paint.empty() && quality_index != 1 && quality_index != 7) return nullptr;
            const std::wstring_view name = quality_paint.empty() ? std::wstring_view{L"white"} :
                quality_paint == L"dark" ? std::wstring_view{L"black"} : std::wstring_view{quality_paint};
            for (const auto& paint : graphics::liftback_paints)
                if (paint.name.size() == name.size() &&
                    std::equal(paint.name.begin(),paint.name.end(),name.begin(),
                        [](char a,wchar_t b) { return static_cast<wchar_t>(a) == b; }))
                    return &paint;
            throw std::runtime_error("quality paint must be white, silver, graphite, black, red, blue, green, champagne or dark");
        }();
        const unsigned quality_lod = [&] {
            if (quality_lod_text.empty()) return 0U;
            std::size_t end=0;
            const auto value=std::stoul(quality_lod_text,&end);
            if (end != quality_lod_text.size() || value > 2U)
                throw std::runtime_error("quality LOD must be 0, 1 or 2");
            return static_cast<unsigned>(value);
        }();
        const double quality_zoom = [&] {
            if (quality_zoom_text.empty()) return 1.0;
            std::size_t end=0;
            const auto value=std::stod(quality_zoom_text,&end);
            if (end != quality_zoom_text.size() || !std::isfinite(value) || value < .5 || value > 2.0)
                throw std::runtime_error("quality zoom must be between 0.5 and 2.0");
            return value;
        }();
        const auto quality_vehicle_view = !quality_view.empty() ? quality_view :
            quality_rear ? std::wstring{L"rear-quarter"} : std::wstring{L"reference"};
        if (quality_index >= 0 && !asset_utility_capture && !fallback_building_capture)
            throw std::runtime_error("quality specimen requires a catalog capture directory");
        const bool catalog_visual_capture = building_visual_capture ||
            fallback_building_capture || asset_utility_capture;
        std::filesystem::path japan_night_capture_dir;
        if (const auto value = launch_arguments.value(L"--japan-night-capture="); !value.empty())
            japan_night_capture_dir = value;
        const bool japan_night_capture = !japan_night_capture_dir.empty();
        const bool japan_night_showcase = japan_night_capture ||
            arguments.find(L"--japan-night-showcase") != std::wstring::npos;
        const auto pv_city_name = launch_arguments.value(L"--pv-map=");
        const bool pv_city_showcase = pv_city_name == L"tokyo" ||
            pv_city_name == L"new_york";
        if (!pv_city_name.empty() && !pv_city_showcase)
            throw std::runtime_error("pv-map must be tokyo or new_york");
        if (pv_city_showcase && (playable_city_fixture ||
                !benchmark_city_argument.empty() || japan_night_showcase ||
                catalog_visual_capture))
            throw std::runtime_error("pv-map cannot be combined with another city showcase");
        const auto pv_city_view = launch_arguments.value(L"--pv-view=");
        if (!pv_city_view.empty() && pv_city_view != L"street" && pv_city_view != L"hero" &&
            pv_city_view != L"second" && pv_city_view != L"wide")
            throw std::runtime_error("pv-view must be street, hero, second or wide");
        if (!pv_city_view.empty() && !pv_city_showcase)
            throw std::runtime_error("pv-view requires pv-map");
        const bool pv_zoom = arguments.find(L"--pv-zoom") != std::wstring::npos;
        if (pv_zoom && pv_city_name != L"tokyo")
            throw std::runtime_error("pv-zoom requires the Tokyo PV map");
        const auto pv_capture_value = launch_arguments.value(L"--pv-capture=");
        const std::filesystem::path pv_capture_path = pv_capture_value;
        if (!pv_capture_path.empty() && !pv_city_showcase)
            throw std::runtime_error("pv-capture requires pv-map");
        std::uint64_t pv_capture_frame = 12U;
        if (const auto value = launch_arguments.value(L"--pv-capture-frame="); !value.empty())
            pv_capture_frame = std::clamp<std::uint64_t>(
                std::stoull(value), 12U, 600U);
        std::filesystem::path playable_city_capture_path;
        if (const auto value = launch_arguments.value(L"--play-city-capture="); !value.empty())
            playable_city_capture_path = value;
        const bool playable_city_capture = !playable_city_capture_path.empty();
        const bool capture_without_interaction_overlays = playable_city_capture || asset_utility_capture ||
            launch_arguments.has_exact_flag(L"--perf-scene-capture") ||
            // Scripted fixed-UI performance runs must not depend on where the
            // physical mouse happens to rest: hovering traffic rebuilds the
            // preview overlay and forces synchronous train meshes (~4 ms/frame).
            (launch_arguments.has_exact_flag(L"--perf-ui-soak") && launch_arguments.has_exact_flag(L"--perf-fixed-ui"));
        std::uint32_t mtpx_capture_cars = 0;
        constexpr std::array<std::uint32_t,4> mtpx_capture_formations{3U, 6U, 8U, 10U};
        bool mtpx_capture_all = false;
        rail::RailServiceId mtpx_capture_service = 0;
        if (const auto value = launch_arguments.value(L"--mtpx-capture-cars="); !value.empty()) {
            if (!mtpx_meshes_loaded || !playable_city_capture || !playable_city_fixture ||
                (value != L"3" && value != L"6" && value != L"8" && value != L"10" && value != L"all"))
                throw std::runtime_error("mtpx-capture-cars requires a playable city capture and 3, 6, 8, 10 or all");
            mtpx_capture_all = value == L"all";
            mtpx_capture_cars = mtpx_capture_all ? mtpx_capture_formations.front() :
                static_cast<std::uint32_t>(std::stoul(std::wstring(value)));
        }
        std::uint64_t playable_city_capture_frame = 12U;
        if (const auto value = launch_arguments.value(L"--play-city-capture-frame="); !value.empty())
            playable_city_capture_frame = std::clamp<std::uint64_t>(
                std::stoull(value), 12U, 600U);
        struct CityCaptureCamera {
            double x{}, y{}, z{}, height{}, yaw{}, pitch{}, fov{};
            double hour{-1.0};
            bool dof{};
            bool preset_camera{};
            std::filesystem::path path;
        };
        std::vector<CityCaptureCamera> city_capture_sequence;
        std::size_t city_capture_index = 0U;
        if (const auto value = launch_arguments.value(L"--play-city-capture-sequence="); !value.empty()) {
            if (!playable_city_capture)
                throw std::runtime_error("capture sequence requires play-city-capture");
            std::ifstream input{std::filesystem::path{value}};
            if (!input) throw std::runtime_error("could not read capture sequence");
            std::string line;
            while (std::getline(input, line)) {
                if (line.empty()) continue;
                CityCaptureCamera shot;
                std::istringstream fields{line};
                if (line.starts_with("preset\t")) {
                    shot.preset_camera = true;
                    auto path = line.substr(7);
                    if (!path.empty() && path.back() == '\r') path.pop_back();
                    shot.path = std::filesystem::path{std::u8string_view{
                        reinterpret_cast<const char8_t*>(path.data()), path.size()}};
                    if (path.empty()) throw std::runtime_error("empty preset capture path");
                    city_capture_sequence.push_back(std::move(shot));
                    if (city_capture_sequence.size() > 100U) throw std::runtime_error("capture sequence exceeds 100 images");
                    continue;
                }
                if (!(fields >> shot.x >> shot.y >> shot.z >> shot.height >> shot.yaw >> shot.pitch >> shot.fov))
                    throw std::runtime_error("invalid capture sequence camera");
                std::string path;
                std::getline(fields >> std::ws, path);
                if (!path.empty() && path.back() == '\r') path.pop_back();
                shot.path = std::filesystem::path{std::u8string_view{
                    reinterpret_cast<const char8_t*>(path.data()), path.size()}};
                const auto valid = [](double number, double low, double high) {
                    return std::isfinite(number) && number >= low && number <= high;
                };
                if (path.empty() || !valid(shot.x,-100000,100000) ||
                    !valid(shot.y,-100000,100000) || !valid(shot.z,-100000,100000) ||
                    !valid(shot.height,2,10000) || !valid(shot.yaw,-6.3,6.3) ||
                    !valid(shot.pitch,0,graphics::road_camera_horizon_maximum_pitch) ||
                    !valid(shot.fov,0.5235987755982988,1.3962634015954636))
                    throw std::runtime_error("capture sequence value outside supported range");
                city_capture_sequence.push_back(std::move(shot));
                if (city_capture_sequence.size() > 100U)
                    throw std::runtime_error("capture sequence exceeds 100 images");
            }
            if (city_capture_sequence.empty()) throw std::runtime_error("empty capture sequence");
        }
        if (mtpx_capture_all && city_capture_sequence.size() != mtpx_capture_formations.size())
            throw std::runtime_error("mtpx-capture-cars=all requires a capture sequence with four output paths");
        if (const auto value=launch_arguments.value(L"--play-city-capture-lighting="); !value.empty()) {
            if(city_capture_sequence.empty())throw std::runtime_error("capture lighting requires a camera sequence");
            std::ifstream input{std::filesystem::path{value}};
            for(auto& shot:city_capture_sequence) {
                unsigned dof{};
                if(!(input>>shot.hour>>dof)||!std::isfinite(shot.hour)||shot.hour < -1||shot.hour>=24||dof>1)
                    throw std::runtime_error("invalid capture sequence lighting");
                shot.dof=dof!=0;
            }
            std::string extra;
            if(input>>extra)throw std::runtime_error("capture lighting count differs from camera sequence");
        }
        const auto playable_city_source = launch_arguments.value(L"--play-city-source=");
        const bool corridor_station_capture =
            launch_arguments.has_exact_flag(L"--corridor-station-capture");
        if (corridor_station_capture && (!playable_city_fixture ||
                benchmark_city_population != 50'000U || !playable_city_capture ||
                !playable_city_source.empty() || !city_capture_sequence.empty() ||
                arguments.find(L"--perf-") != std::wstring::npos ||
                arguments.find(L"--ui-screenshot") != std::wstring::npos ||
                !launch_arguments.value(L"--ui-icon-capture=").empty() ||
                render_benchmark || catalog_visual_capture || japan_night_showcase ||
                cities2_comparison_requested || pv_city_showcase || road_visual_fixture))
            throw std::runtime_error(
                "corridor-station-capture requires fresh play-city=50000 single capture, no saved source");
        std::filesystem::path ui_screenshot_path;
        if (const auto value = launch_arguments.value(L"--ui-screenshot="); !value.empty())
            ui_screenshot_path = value;
        const bool ui_screenshot_scene_only =
            arguments.find(L"--ui-screenshot-scene-only") != std::wstring::npos;
        if (ui_screenshot_scene_only && ui_screenshot_path.extension() != L".png")
            throw std::runtime_error("scene-only UI screenshot requires a .png output path");
        const auto ui_screenshot_view = launch_arguments.value(L"--ui-screenshot-view=");
        const auto ui_screenshot_source = launch_arguments.value(L"--ui-screenshot-source=");
        const double ui_screenshot_delay_seconds = [&] {
            const auto value = launch_arguments.value(L"--ui-screenshot-delay-seconds=");
            return value.empty() ? 0.0 : std::clamp(std::stod(value), 0.0, 30.0);
        }();
#if !defined(METROPLEX_WEB_UI_AVAILABLE)
        (void)ui_screenshot_delay_seconds;
#endif
        const bool borderless_fullscreen_requested =
            arguments.find(L"--borderless") != std::wstring::npos ||
            !ui_screenshot_path.empty() || !pv_capture_path.empty();
        const bool playable_city_cab_demo =
            arguments.find(L"--play-city-cab-demo") != std::wstring::npos;
        std::wstring playable_city_capture_view = L"overview";
        if (const auto value = launch_arguments.value(L"--play-city-capture-view="); !value.empty())
            playable_city_capture_view = value;
        if (catalog_visual_capture && japan_night_showcase)
            throw std::runtime_error("building and Japan showcase capture modes cannot be combined");
        if (static_cast<unsigned>(building_visual_capture) +
                static_cast<unsigned>(fallback_building_capture) +
                static_cast<unsigned>(asset_utility_capture) > 1U)
            throw std::runtime_error("catalog visual capture modes cannot be combined");
        if (playable_city_capture && !playable_city_fixture && playable_city_source.empty())
            throw std::runtime_error("play-city-capture requires --play-city or --play-city-source");
        if (playable_city_fixture && !playable_city_source.empty())
            throw std::runtime_error("play-city-source cannot be combined with --play-city");
        if (!playable_city_source.empty() && !playable_city_capture)
            throw std::runtime_error("play-city-source requires --play-city-capture");
        if (playable_city_cab_demo && !playable_city_fixture)
            throw std::runtime_error("play-city-cab-demo requires --play-city");
        if (playable_city_capture && (catalog_visual_capture || japan_night_showcase))
            throw std::runtime_error("playable city capture cannot be combined with another visual capture mode");
        if (!ui_screenshot_path.empty() && (render_benchmark || smoke_test ||
            playable_city_capture || catalog_visual_capture || japan_night_showcase))
            throw std::runtime_error(
                "ui-screenshot cannot be combined with a headless or no-UI capture mode");
        if (!ui_screenshot_view.empty() && ui_screenshot_path.empty())
            throw std::runtime_error("ui-screenshot-view requires ui-screenshot");
        if (!ui_screenshot_source.empty() && ui_screenshot_path.empty())
            throw std::runtime_error("ui-screenshot-source requires ui-screenshot");
        if (!ui_screenshot_view.empty() && ui_screenshot_view != L"land-price" &&
            ui_screenshot_view != L"traffic" && ui_screenshot_view != L"utilities" &&
            ui_screenshot_view != L"water" && ui_screenshot_view != L"sewage" &&
            ui_screenshot_view != L"stats-power" && ui_screenshot_view != L"stats-waste" &&
            ui_screenshot_view != L"stats-report" && ui_screenshot_view != L"inspector" && ui_screenshot_view != L"finance-preview" &&
            ui_screenshot_view != L"city-news" && ui_screenshot_view != L"city-column" &&
            ui_screenshot_view != L"selection" &&
            ui_screenshot_view != L"selection-analysis" &&
            ui_screenshot_view != L"selection-road" &&
            ui_screenshot_view != L"selection-vehicle" && ui_screenshot_view != L"selection-pedestrian" &&
            ui_screenshot_view != L"rail" &&
            ui_screenshot_view != L"air-pollution" && ui_screenshot_view != L"noise" && ui_screenshot_view != L"water-pollution" &&
            ui_screenshot_view != L"new-world" && ui_screenshot_view != L"new-city" &&
            ui_screenshot_view != L"photo")
            throw std::runtime_error("unknown ui-screenshot-view");
#if !defined(METROPLEX_WEB_UI_AVAILABLE)
        if (!ui_screenshot_path.empty())
            throw std::runtime_error("ui-screenshot requires the web-ui build");
#endif
        if (playable_city_capture && playable_city_capture_view != L"overview" &&
            playable_city_capture_view != L"station" &&
            playable_city_capture_view != L"residential" &&
            playable_city_capture_view != L"industrial" &&
            playable_city_capture_view != L"rail" &&
            playable_city_capture_view != L"edge" &&
            playable_city_capture_view != L"edge_south" &&
            playable_city_capture_view != L"edge_north" &&
            playable_city_capture_view != L"edge_west" &&
            playable_city_capture_view != L"edge_east" &&
            playable_city_capture_view != L"hero" &&
            playable_city_capture_view != L"cab" &&
            playable_city_capture_view != L"night" &&
            playable_city_capture_view != L"ground-oblique" &&
            playable_city_capture_view != L"rail-follow" &&
            playable_city_capture_view != L"low-wide" &&
            playable_city_capture_view != L"distant" &&
            playable_city_capture_view != L"street" &&
            playable_city_capture_view != L"slopewall" &&
            playable_city_capture_view != L"rooftops")
            throw std::runtime_error("unknown play-city-capture-view");
        std::filesystem::path perf_capture_path;
        std::filesystem::path ui_icon_capture_path;
        std::wstring perf_scenario = L"static";
        const bool perf_ui_soak = mv_path.has_value() || arguments.find(L"--perf-ui-soak") != std::wstring::npos;
        // The standalone benchmark uses exactly the same five presets as the
        // player settings screen, in an isolated perf profile.
        if (const auto preset = launch_arguments.value(L"--metroplex-benchmark-quality="); !preset.empty()) {
            if (!perf_ui_soak) throw std::runtime_error("benchmark quality requires perf-ui-soak");
            unsigned purpose = 0;
            if (preset == L"low") purpose = 1;
            else if (preset == L"mid") purpose = 0;
            else if (preset == L"high") purpose = 2;
            else if (preset == L"xhigh") purpose = 4;
            else if (preset == L"max") purpose = 5;
            else throw std::runtime_error("unknown benchmark quality");
            (void)app::apply_visual_render_preset(purpose, shipping_settings, visual_tuning);
            shipping_settings.vsync = false;
            (void)visual_tuning.set("renderScale", 1.F);
            (void)visual_tuning.set("dynamicResolutionMinimum", 1.F);
            (void)visual_tuning.set("dynamicResolutionTargetMs", 0.F);
            (void)apply_city_detail_tuning();
            // Diagnostic overrides, e.g. METROPLEX_DIAG_TUNE=playDof=0,dlaa=1
            wchar_t diag_tune[512]{};
            if (GetEnvironmentVariableW(L"METROPLEX_DIAG_TUNE", diag_tune, 512) != 0) {
                std::wstring list = diag_tune;
                for (std::size_t begin = 0; begin < list.size();) {
                    const auto end = std::min(list.find(L',', begin), list.size());
                    const auto item = list.substr(begin, end - begin);
                    const auto equals = item.find(L'=');
                    if (equals != std::wstring::npos) {
                        std::string key;
                        for (const auto ch : item.substr(0, equals)) key.push_back(static_cast<char>(ch));
                        (void)visual_tuning.set(key, std::stof(item.substr(equals + 1)));
                    }
                    begin = end + 1;
                }
            }
        }
        if (arguments.find(L"--hitch-threshold-ms=") != std::wstring::npos) {
            const auto value = launch_arguments.value(L"--hitch-threshold-ms=");
            std::size_t parsed = 0;
            const double threshold = std::stod(value, &parsed);
            if (parsed != value.size() || !std::isfinite(threshold) || threshold <= 0.0)
                throw std::runtime_error("hitch-threshold-ms must be finite and positive");
            core::hitch_threshold_ms.store(threshold, std::memory_order_relaxed);
        }
        auto perf_build_script_path = launch_arguments.value(L"--perf-build-script=");
        if (mv_path && !mv_path->build_script.empty()) {
            if (!perf_build_script_path.empty()) throw std::runtime_error("MV: build_script conflicts with --perf-build-script");
            perf_build_script_path = mv_path->build_script.wstring();
        }
        if (arguments.find(L"--perf-build-script=") != std::wstring::npos && perf_build_script_path.empty())
            throw std::runtime_error("perf-build-script requires a path");
        if (!perf_build_script_path.empty() && !perf_ui_soak)
            throw std::runtime_error("perf-build-script requires perf-ui-soak");
        const bool perf_build_script_city_funds = launch_arguments.has_exact_flag(L"--perf-build-script-city-funds");
        // Diagnostic A/B control: restore the former synchronous edit mesh
        // only during a perf build script, without changing normal play.
        const bool perf_sync_terrain_edit_render = !perf_build_script_path.empty() &&
            arguments.find(L"--perf-sync-terrain-edit-render") != std::wstring::npos;
        auto build_script_steps = perf_build_script_path.empty() ? std::vector<app::BuildScriptStep>{} :
            app::read_build_script(std::filesystem::path(perf_build_script_path));
        std::size_t build_script_next = 0;
        std::optional<std::chrono::steady_clock::time_point> build_script_start;
        // Terrain brushes need no city, so a bare --terrain review can script them.
        const bool build_script_terrain_only = !build_script_steps.empty() &&
            std::all_of(build_script_steps.begin(), build_script_steps.end(), [](const auto& step) {
                return step.kind.rfind("terrain_", 0) == 0;
            });
        const bool perf_cpu_serial=launch_arguments.has_exact_flag(L"--perf-cpu-serial");
        if(perf_cpu_serial && !perf_ui_soak)throw std::runtime_error("perf-cpu-serial requires perf-ui-soak");
        const bool perf_no_ui_preview=launch_arguments.has_exact_flag(L"--perf-no-ui-preview");
        if(perf_no_ui_preview && !perf_ui_soak)throw std::runtime_error("perf-no-ui-preview requires perf-ui-soak");
        const bool perf_frozen_animation = launch_arguments.has_exact_flag(L"--perf-frozen-animation");
        if (perf_frozen_animation && !perf_ui_soak)
            throw std::runtime_error("perf-frozen-animation requires perf-ui-soak");
        if(!wind_hdr_normal_fixture.empty() && (!perf_ui_soak || !launch_arguments.has_exact_flag(L"--perf-paused")))
            throw std::runtime_error("wind normal fixture requires perf-ui-soak and perf-paused");
        if(cities2_comparison_requested && (!asset_utility_capture || quality_kind!=L"cities2" || quality_index!=0 ||
            playable_city_fixture || benchmark_city_population!=0U || render_benchmark || smoke_test ||
            fallback_building_capture || quality_building_reference || quality_vehicle_options || perf_ui_soak ||
            arguments.find(L"--play-city-")!=std::wstring::npos || arguments.find(L"--perf-")!=std::wstring::npos ||
            arguments.find(L"--scene-camera-")!=std::wstring::npos || arguments.find(L"--japan-night")!=std::wstring::npos ||
            arguments.find(L"--pv-city")!=std::wstring::npos || arguments.find(L"--quality-reference")!=std::wstring::npos))
            throw std::runtime_error("cities2 comparison is an isolated capture-only fixture");
        const bool experience_acceptance = arguments.find(L"--experience-acceptance") != std::wstring::npos;
        const bool experience_course = arguments.find(L"--experience-course") != std::wstring::npos;
        if (experience_course && !experience_acceptance)
            throw std::runtime_error("experience course requires experience acceptance");
        if (experience_acceptance && (!perf_ui_soak || benchmark_city_population != 0U || playable_city_fixture))
            throw std::runtime_error("experience acceptance requires isolated perf-ui-soak and an empty Standard city");
        const bool facility_preview_self_test =
            arguments.find(L"--facility-preview-self-test") != std::wstring::npos;
        const bool props_self_test = arguments.find(L"--props-self-test") != std::wstring::npos;
        const bool city_startup_self_test = arguments.find(L"--shinkyo-startup-self-test") != std::wstring::npos;
        if (city_startup_self_test) {
            const auto profile = launch_arguments.value(L"--startup-test-profile=");
            if (!shinkyo_city_fixture || playable_city_capture || profile.empty() ||
                std::filesystem::weakly_canonical(runtime_paths.user_data_root) !=
                std::filesystem::weakly_canonical(std::filesystem::path(profile) / "Metroplex"))
                throw std::runtime_error("startup test requires isolated Shinkyo profile");
        }
        bool photo_mode = mv_path.has_value() || arguments.find(L"--photo-mode") != std::wstring::npos;
        bool simulation_priority_mode = false;
        bool deferred_city_visuals = false;
        [[maybe_unused]] ui::SimulationSpeed speed_before_priority = ui::SimulationSpeed::One;
        bool photo_autofocus = true;
        std::array<float,2> photo_cursor_uv{0.5F,0.5F};
        float photo_manual_depth = 250.0F;
        float photo_sharp_range = 50.0F;
        float photo_blur = 1.0F;
        float photo_grade = 1.0F;
        // Isolated G0 comparisons: keep the Photo grade but remove its lens.
        if (perf_ui_soak && arguments.find(L"--g0-photo-sharp") != std::wstring::npos)
            photo_blur = 0.0F;
        for (const auto& [key,index] : std::array<std::pair<const wchar_t*,unsigned>,2>{
                {{L"--photo-focus-u=",0U},{L"--photo-focus-v=",1U}}}) {
            if (const auto value = launch_arguments.value(key); !value.empty()) {
                const float uv = std::stof(value);
                if (!std::isfinite(uv) || uv<0 || uv>1) throw std::runtime_error("Photo focus UV must be in [0,1]");
                photo_cursor_uv[index] = uv;
            }
        }
        const bool photo_focus_test = playable_city_capture && arguments.find(L"--photo-focus-test") != std::wstring::npos;
        const bool metropolis_aerial_test = playable_city_capture && arguments.find(L"--metropolis-aerial-test") != std::wstring::npos;
        const bool photo_dof_test = playable_city_capture &&
            arguments.find(L"--photo-dof-test") != std::wstring::npos;
        const bool photo_dof_test_sharp =
            arguments.find(L"--photo-dof-test-sharp") != std::wstring::npos;
        if (facility_preview_self_test || props_self_test) {
            const auto profile = launch_arguments.value(L"--facility-test-profile=");
            if (!playable_city_fixture || benchmark_city_population != 100000U ||
                playable_city_capture || profile.empty() ||
                std::filesystem::weakly_canonical(runtime_paths.user_data_root) !=
                std::filesystem::weakly_canonical(std::filesystem::path(profile) / "Metroplex"))
                throw std::runtime_error("facility test requires isolated 100K play-city profile");
        }
        const bool perf_construction_cycle =
            arguments.find(L"--perf-construction-cycle") != std::wstring::npos;
        const bool perf_building_lifecycle_test =
            arguments.find(L"--perf-building-lifecycle-test") != std::wstring::npos;
        const bool perf_legacy_building_updates =
            arguments.find(L"--perf-legacy-building-updates") != std::wstring::npos;
        const auto perf_city_source = launch_arguments.value(L"--perf-city-source=");
        unsigned perf_fixed_speed = 0U;
        if (const auto value = launch_arguments.value(L"--perf-fixed-speed="); !value.empty()) {
            perf_fixed_speed = static_cast<unsigned>(std::stoul(value));
            if (perf_fixed_speed != 1U && perf_fixed_speed != 2U &&
                perf_fixed_speed != 10U && perf_fixed_speed != 100U)
                throw std::runtime_error("perf-fixed-speed must be 1, 2, 10, or 100");
        }
        std::wstring ui_icon_capture_mode = L"roads";
        std::uint32_t perf_frames = 0;
        std::uint32_t perf_warmup_frames = 8U;
        std::uint32_t perf_scene_capture_delay = 30U;
        std::uint32_t perf_terrain_edit_limit = 0U;
        double perf_seconds = 0.0;
        // Timed sub-pixel accumulation still capture (0 = off).
        double capture_accumulation_seconds = 0.0;
        bool capture_accumulation_active = false;
        bool capture_accumulation_done = false;
        std::chrono::steady_clock::time_point capture_accumulation_start{};
        std::uint64_t capture_accumulation_index = 0U;
        std::uint64_t capture_accumulation_failed_samples = 0U;
        double capture_dof_aperture = 0.0;       // lens radius in metres, 0 = pinhole
        double capture_dof_focus_distance = 0.0; // metres, 0 = camera distance
        if (const auto value = launch_arguments.value(L"--perf-capture="); !value.empty()) perf_capture_path = value;
        if (const auto value = launch_arguments.value(L"--ui-icon-capture="); !value.empty()) ui_icon_capture_path = value;
        if (const auto value = launch_arguments.value(L"--ui-icon-capture-mode="); !value.empty()) ui_icon_capture_mode = value;
        if (const auto value = launch_arguments.value(L"--perf-scenario="); !value.empty()) perf_scenario = value;
        if (perf_scenario != L"static" && perf_scenario != L"pan" && perf_scenario != L"zoomout" &&
            perf_scenario != L"dense" && perf_scenario != L"metro" && perf_scenario != L"terrain-edit" &&
            perf_scenario != L"city50k" && perf_scenario != L"city50k-burst" && perf_scenario != L"city200k" &&
            perf_scenario != L"shinkyo")
            throw std::runtime_error("unknown perf-scenario");
        if (const auto value = launch_arguments.value(L"--perf-terrain-edit-limit="); !value.empty())
            perf_terrain_edit_limit = static_cast<std::uint32_t>(std::stoul(value));
        if (const auto value = launch_arguments.value(L"--perf-frames="); !value.empty()) {
            perf_frames = static_cast<std::uint32_t>(std::stoul(value));
        }
        if (const auto value = launch_arguments.value(L"--perf-warmup="); !value.empty()) {
            perf_warmup_frames = static_cast<std::uint32_t>(std::stoul(value));
        }
        if (const auto value = launch_arguments.value(L"--perf-scene-capture-delay="); !value.empty()) {
            const auto delay = std::stoul(value);
            if (!perf_ui_soak || delay > 20000UL)
                throw std::runtime_error("perf-scene-capture-delay requires perf-ui-soak and at most 20000 frames");
            perf_scene_capture_delay = static_cast<std::uint32_t>(delay);
        }
        if (const auto value = launch_arguments.value(L"--perf-seconds="); !value.empty()) {
            perf_seconds = std::stod(value);
            if (!std::isfinite(perf_seconds) || perf_seconds <= 0.0)
                throw std::runtime_error("perf-seconds must be finite and positive");
        }
        if (!build_script_steps.empty() && perf_seconds > 0.0 && build_script_steps.back().at + 5.0 > perf_seconds)
            core::log(core::LogLevel::Warning, "BuildScript: last step plus 5 seconds exceeds perf-seconds");
        if (const auto value = launch_arguments.value(L"--capture-accumulation-seconds="); !value.empty()) {
            capture_accumulation_seconds = std::stod(value);
            if (!std::isfinite(capture_accumulation_seconds) || capture_accumulation_seconds <= 0.0 ||
                capture_accumulation_seconds > 60.0)
                throw std::runtime_error("capture-accumulation-seconds must be in (0, 60]");
            if (!perf_ui_soak || perf_capture_path.empty() ||
                !launch_arguments.has_exact_flag(L"--perf-scene-capture") ||
                !launch_arguments.has_exact_flag(L"--perf-scene-png"))
                throw std::runtime_error(
                    "capture-accumulation-seconds requires perf-ui-soak, perf-capture, perf-scene-capture and perf-scene-png");
        }
        if (const auto value = launch_arguments.value(L"--capture-dof-aperture="); !value.empty()) {
            capture_dof_aperture = std::stod(value);
            if (!std::isfinite(capture_dof_aperture) || capture_dof_aperture < 0.0 || capture_dof_aperture > 50.0)
                throw std::runtime_error("capture-dof-aperture must be in [0, 50] metres");
        }
        if (const auto value = launch_arguments.value(L"--capture-dof-focus="); !value.empty()) {
            capture_dof_focus_distance = std::stod(value);
            if (!std::isfinite(capture_dof_focus_distance) || capture_dof_focus_distance < 0.0)
                throw std::runtime_error("capture-dof-focus must be non-negative metres");
        }
        if (mv_path) perf_capture_path = runtime_paths.log_root / "mv-perf.txt";
        if (!perf_capture_path.empty()) {
            if (const auto value = launch_arguments.value(L"--perf-width="); !value.empty())
                shipping_settings.width = std::clamp(
                    static_cast<std::uint32_t>(std::stoul(value)), 960U, 3840U);
            if (const auto value = launch_arguments.value(L"--perf-height="); !value.empty())
                shipping_settings.height = std::clamp(
                    static_cast<std::uint32_t>(std::stoul(value)), 540U, 2160U);
            if (perf_frames == 0U && perf_seconds == 0.0) perf_frames = 32U;
        }
        if (mv_path) {
            shipping_settings.width = mv_path->width;
            shipping_settings.height = mv_path->height;
        }
        if (perf_ui_soak) {
            if (perf_capture_path.empty()) throw std::runtime_error("perf-ui-soak requires perf-capture");
            const auto profile = launch_arguments.value(L"--perf-profile=");
            if (profile.empty() || std::filesystem::weakly_canonical(runtime_paths.user_data_root) !=
                std::filesystem::weakly_canonical(std::filesystem::path(profile) / "Metroplex"))
                throw std::runtime_error("perf-ui-soak requires an isolated LOCALAPPDATA matching perf-profile");
        }
        // Diagnostic flags: not a production scheduling policy.
        const bool perf_warmup_paused = launch_arguments.has_exact_flag(L"--perf-warmup-paused");
        const bool perf_original_paused = arguments.find(L"--perf-paused") != std::wstring::npos;
        unsigned perf_simulation_budget_override_ms = 0U;
        if (const auto value = launch_arguments.value(L"--perf-simulation-budget-ms="); !value.empty()) {
            if (value != L"8" && value != L"12")
                throw std::runtime_error("perf-simulation-budget-ms must be exactly 8 or 12");
            perf_simulation_budget_override_ms = value == L"12" ? 12U : 8U;
        }
        if ((perf_warmup_paused || perf_simulation_budget_override_ms != 0U) &&
            (!perf_ui_soak || perf_capture_path.empty() || perf_fixed_speed == 0U ||
             city_soak || experience_course || perf_construction_cycle || perf_building_lifecycle_test))
            throw std::runtime_error("controlled perf diagnostics require isolated fixed-speed perf-ui-soak without other acceptance scenarios");
        if (perf_construction_cycle && !perf_ui_soak)
            throw std::runtime_error("perf-construction-cycle requires perf-ui-soak");
        if (perf_legacy_building_updates && !perf_ui_soak)
            throw std::runtime_error("perf-legacy-building-updates requires perf-ui-soak");
        if (perf_building_lifecycle_test && (!perf_ui_soak || perf_construction_cycle ||
                perf_fixed_speed == 0U || perf_seconds < 30.0 ||
                arguments.find(L"--perf-fixed-ui") == std::wstring::npos ||
                arguments.find(L"--perf-still-camera") == std::wstring::npos ||
                arguments.find(L"--perf-paused") != std::wstring::npos ||
                arguments.find(L"--perf-static-scene") != std::wstring::npos))
            throw std::runtime_error("building lifecycle test requires isolated running perf-ui-soak, fixed UI/camera/speed and at least 30 seconds");
        if (!ui_icon_capture_path.empty()) {
            if (!is_road_visual_capture_mode(ui_icon_capture_mode) &&
                ui_icon_capture_mode != L"zoning" &&
                !is_civic_visual_capture_mode(ui_icon_capture_mode) &&
                ui_icon_capture_mode != L"terrain" &&
                ui_icon_capture_mode != L"underground" &&
                !is_utility_visual_capture_mode(ui_icon_capture_mode)) {
                throw std::runtime_error(
                    "UI icon capture mode must be roads, road-sections, road-alignments, road-junctions, zoning, civic, school, civic-fire, civic-police, civic-healthcare, civic-education, terrain, underground, utility, utility-power, utility-water, utility-sewage, utility-landfill, utility-incinerator, or utility-recycling");
            }
            shipping_settings.width = 1920U;
            shipping_settings.height = 1080U;
            if (const auto value = launch_arguments.value(L"--ui-icon-capture-width="); !value.empty()) {
                shipping_settings.width = std::clamp(static_cast<std::uint32_t>(std::stoul(value)), 960U, 3840U);
            }
            if (const auto value = launch_arguments.value(L"--ui-icon-capture-height="); !value.empty()) {
                shipping_settings.height = std::clamp(static_cast<std::uint32_t>(std::stoul(value)), 540U, 2160U);
            }
            shipping_settings.edge_scroll = false;
            shipping_settings.vsync = false;
        }
        // Fixtures and visual diagnostics are disposable processes. They used
        // to create a fresh autosave city on their first simulation tick,
        // polluting the player's library with thousands of 0/1000-population
        // entries. Only an ordinary interactive session owns product saves.
        const bool product_autosave_allowed = !cities2_comparison_requested && !playable_city_fixture &&
            benchmark_city_population == 0U && perf_capture_path.empty() &&
            ui_icon_capture_path.empty() && ui_screenshot_path.empty() &&
            !catalog_visual_capture && !japan_night_showcase && !pv_city_showcase &&
            !playable_city_capture && !smoke_test && !render_benchmark && !roads_zones_gate_requested;
#if defined(METROPLEX_WEB_UI_AVAILABLE)
        // The WebView is the product UI. Keep benchmark/smoke-test runs
        // headless and deterministic, but retain it for the explicit cab-view
        // acceptance capture and ordinary desktop play.
        const bool web_ui_requested = !render_benchmark && !smoke_test &&
            (benchmark_city_population == 0U || playable_city_fixture || perf_ui_soak) &&
            (perf_capture_path.empty() || playable_city_cab_demo || perf_ui_soak) &&
            !catalog_visual_capture && !japan_night_showcase && !pv_city_showcase &&
            !playable_city_capture;
#endif
        if (building_visual_capture) {
            shipping_settings.width = 1920U;
            shipping_settings.height = 1080U;
            shipping_settings.vsync = false;
            shipping_settings.edge_scroll = false;
            shipping_settings.graphics = shipping::GraphicsPreset::High;
            forced_time_of_day = 0.0F;
        }
        if (fallback_building_capture) {
            shipping_settings.width = 1920U;
            shipping_settings.height = 1080U;
            shipping_settings.vsync = false;
            shipping_settings.edge_scroll = false;
            shipping_settings.graphics = shipping::GraphicsPreset::High;
            if (!forced_time_of_day) forced_time_of_day = 12.0F;
        }
        if (asset_utility_capture) {
            shipping_settings.width = quality_capture_resolution ? quality_capture_resolution->width : 1920U;
            shipping_settings.height = quality_capture_resolution ? quality_capture_resolution->height : 1080U;
            shipping_settings.vsync = false;
            shipping_settings.edge_scroll = false;
            shipping_settings.graphics = shipping::GraphicsPreset::High;
            if (!forced_time_of_day) forced_time_of_day = 12.0F;
        }
        if (japan_night_showcase) {
            shipping_settings.vsync = false;
            shipping_settings.edge_scroll = false;
            shipping_settings.graphics = shipping::GraphicsPreset::High;
            forced_time_of_day = 0.0F;
        }
        if (pv_city_showcase) {
            shipping_settings.vsync = false;
            shipping_settings.edge_scroll = false;
            shipping_settings.graphics = shipping::GraphicsPreset::High;
            if (!forced_time_of_day) forced_time_of_day = 14.0F;
            if (!pv_capture_path.empty()) {
                shipping_settings.width = 1920U;
                shipping_settings.height = 1080U;
            }
        }
        if (japan_night_capture) {
            shipping_settings.width = 1920U;
            shipping_settings.height = 1080U;
        }
        if (playable_city_capture) {
            shipping_settings.width = 1920U;
            shipping_settings.height = 1080U;
            shipping_settings.vsync = false;
            shipping_settings.edge_scroll = false;
            shipping_settings.graphics = shipping::GraphicsPreset::High;
            // A named capture view owns both its composition and its default
            // lighting.  Previously `night` selected only the night camera
            // while this common fallback still forced 10:00, so the exported
            // Steam "night" shot was visibly a daytime city.  Use the same
            // 20:30 blue-hour lighting as the authored store capture: it is
            // dark enough to read as night while occupied windows still make
            // the city feel alive. Keep an
            // explicit --time-of-day override authoritative for QA.
            if (!forced_time_of_day) {
                forced_time_of_day = playable_city_capture_view == L"night" ?
                    20.5F : 10.0F;
            }
        }
        if (arguments.find(L"--cinematic") != std::wstring::npos)
            shipping_settings.graphics = shipping::GraphicsPreset::Cinematic;
        if (const auto value = launch_arguments.value(L"--quality-graphics="); !value.empty()) {
            if (!quality_building_reference) throw std::runtime_error("quality-graphics requires building-reference capture");
            if (value == L"low") shipping_settings.graphics = shipping::GraphicsPreset::Low;
            else if (value == L"medium") shipping_settings.graphics = shipping::GraphicsPreset::Medium;
            else if (value == L"high") shipping_settings.graphics = shipping::GraphicsPreset::High;
            else if (value == L"cinematic") shipping_settings.graphics = shipping::GraphicsPreset::Cinematic;
            else throw std::runtime_error("unknown quality-graphics value");
        }
        if (arguments.find(L"--cinematic-lens") != std::wstring::npos)
            shipping_settings.cinematic_lens = true;
        if(cities2_comparison_requested) {
            shipping_settings.width=1920U;shipping_settings.height=1080U;shipping_settings.vsync=false;
            if(!forced_time_of_day)forced_time_of_day=22.35F;
        }
        const bool interactive_window_mode = !render_benchmark && !smoke_test &&
            !city_startup_self_test &&
            perf_capture_path.empty() && ui_screenshot_path.empty() &&
            !catalog_visual_capture && !japan_night_showcase && !playable_city_capture;
        const bool startup_fullscreen = borderless_fullscreen_requested ||
            (interactive_window_mode && shipping_settings.fullscreen);
        const bool curve_benchmark = arguments.find(L"--curve-heavy") != std::wstring::npos;
        const bool flat_terrain = asset_builder_mode || road_visual_fixture || catalog_visual_capture || japan_night_showcase || pv_city_showcase ||
            (!render_benchmark && arguments.find(L"--flat-terrain") != std::wstring::npos);
        // Diagnostic terrain is opt-in and limited to ordinary population cities.
        const bool terrain_tilt_enabled = arguments.find(L"--play-city-terrain-tilt") != std::wstring::npos;
        const bool terrain_hills_enabled = arguments.find(L"--play-city-terrain-hills") != std::wstring::npos;
        if (terrain_tilt_enabled && terrain_hills_enabled)
            throw std::runtime_error("play-city-terrain-hills conflicts with --play-city-terrain-tilt");
        double terrain_hills_percent = 8.0;
        double terrain_hills_wavelength = 140.0;
        if (terrain_hills_enabled) {
            if (!playable_city_fixture || shinkyo_city_fixture || hachiyo_city_fixture ||
                new200k_city_fixture || frontage_city_fixture)
                throw std::runtime_error("play-city-terrain-hills requires a numeric --play-city");
            if (flat_terrain || launch_arguments.has_exact_flag(L"--flat-terrain"))
                throw std::runtime_error("play-city-terrain-hills conflicts with --flat-terrain");
            const auto value = launch_arguments.value(L"--play-city-terrain-hills=");
            if (!value.empty()) {
                const auto comma = value.find(L',');
                const auto parse_number = [](const std::wstring& text) {
                    std::size_t used = 0;
                    const double number = std::stod(text, &used);
                    if (used != text.size() || !std::isfinite(number))
                        throw std::runtime_error("invalid play-city-terrain-hills value");
                    return number;
                };
                terrain_hills_percent = parse_number(value.substr(0, comma));
                if (comma != std::wstring::npos) terrain_hills_wavelength = parse_number(value.substr(comma + 1));
            }
            if (terrain_hills_percent < 0.0 || terrain_hills_percent > 20.0)
                throw std::runtime_error("play-city-terrain-hills grade must be between 0 and 20 percent");
            if (terrain_hills_wavelength < 60.0 || terrain_hills_wavelength > 600.0)
                throw std::runtime_error("play-city-terrain-hills wavelength must be between 60 and 600 metres");
        }
        const bool terrain_slope_diagnostic = terrain_tilt_enabled || terrain_hills_enabled;
        double terrain_tilt_percent = 4.0;
        double terrain_tilt_azimuth = 90.0;
        if (terrain_tilt_enabled) {
            if (!playable_city_fixture || shinkyo_city_fixture || hachiyo_city_fixture ||
                new200k_city_fixture || frontage_city_fixture)
                throw std::runtime_error("play-city-terrain-tilt requires a numeric --play-city");
            if (flat_terrain || launch_arguments.has_exact_flag(L"--flat-terrain"))
                throw std::runtime_error("play-city-terrain-tilt conflicts with --flat-terrain");
            const auto value = launch_arguments.value(L"--play-city-terrain-tilt=");
            if (!value.empty()) {
                const auto comma = value.find(L',');
                const auto parse_number = [](const std::wstring& text) {
                    std::size_t used = 0;
                    const double number = std::stod(text, &used);
                    if (used != text.size() || !std::isfinite(number))
                        throw std::runtime_error("invalid play-city-terrain-tilt value");
                    return number;
                };
                terrain_tilt_percent = parse_number(value.substr(0, comma));
                if (comma != std::wstring::npos) terrain_tilt_azimuth = parse_number(value.substr(comma + 1));
            }
            if (terrain_tilt_percent < 0.0 || terrain_tilt_percent > 12.0)
                throw std::runtime_error("play-city-terrain-tilt grade must be between 0 and 12 percent");
        }
        const bool hydrology_debug = arguments.find(L"--hydrology-debug") != std::wstring::npos;
        // Default: after a terrain edit, hydrology and water geography are recomputed on a worker; logic entry
        // points wait for it (terrain_water_ensure) before reading them and a result whose input checksum no
        // longer matches is discarded. --sync-terrain-water restores the previous fully synchronous flush.
        const bool async_terrain_water = arguments.find(L"--sync-terrain-water") == std::wstring::npos;
        [[maybe_unused]] auto terrain_visualization_mode = graphics::TerrainVisualizationMode::None;
        auto terrain_debug_mode = terrain::TerrainMaterialDebugMode::None;
        if (const auto value = launch_arguments.value(L"--terrain-debug="); !value.empty()) {
            char name[32]{};
            const auto length = std::min(value.size(), sizeof(name) - 1U);
            for (std::size_t i = 0; i < length; ++i) name[i] = static_cast<char>(value[i] & 0x7F);
            terrain_debug_mode = terrain::parse_terrain_debug_mode(name);
        }
        if (const auto position = arguments.find(L"--validate-save="); position != std::wstring::npos) {
            const auto save_path = std::filesystem::path(arguments.substr(position + 16U));
            game::GameSessionPersistentState loaded{}; game::SaveMetadata metadata{}; std::string load_error;
            bool valid = game::load_game_session(save_path, loaded, &load_error, &metadata);
            if (!valid) {
                shipping::CitySaveState city{}; std::string city_error;
                valid = shipping::load_city(save_path, city, &city_error, &metadata);
                if (!valid) load_error += "; city: " + city_error;
                else if (shipping::adapt_city_save_for_build(city, demo_build) ==
                    shipping::DemoMigrationResult::RejectedEdition) {
                    valid = false;
                    load_error = "Demo cannot load a Full or Sandbox city";
                }
            }
            core::log_format(valid ? core::LogLevel::Info : core::LogLevel::Error, "Save validation {}: {}", valid ? "passed" : "failed", valid ? metadata.build_version : load_error);
            core::shutdown_logging(); return valid ? 0 : 2;
        }
        std::uint64_t road_benchmark_count = 0U;
        if (const auto position = arguments.find(L"--road-count="); position != std::wstring::npos) {
            road_benchmark_count = std::stoull(arguments.substr(position + 13U));
        }
        // Reserve the window thread's apartment before audio/font/texture
        // initialization can claim MTA. WebView creation itself stays deferred
        // until the message loop is ready; COM ownership outlives the host.
        struct WindowStaApartment {
            bool owned = false;
            explicit WindowStaApartment(bool required) {
                if (required) {
                    const auto result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
                    if (FAILED(result)) throw std::runtime_error("Window thread STA initialization failed");
                    owned = true;
                }
            }
            ~WindowStaApartment() { if (owned) CoUninitialize(); }
        } window_sta_apartment(
#if defined(METROPLEX_WEB_UI_AVAILABLE)
            web_ui_requested
#else
            false
#endif
        );
        const auto startup_started = std::chrono::steady_clock::now();
        const bool startup_ux_test = arguments.find(L"--startup-ux-test") != std::wstring::npos;
        const bool startup_cancel_test = arguments.find(L"--startup-cancel-test") != std::wstring::npos;
        const bool automated_startup = arguments.find(L"self-test") != std::wstring::npos ||
            arguments.find(L"--simulate-gpu-failure") != std::wstring::npos || city_soak || roads_zones_gate_requested;
        report_fatal_to_user = interactive_window_mode && !automated_startup &&
            !startup_ux_test && !startup_cancel_test;
        platform::windows::Win32Window window;
        platform::windows::StartupLoadingWindow startup_loading;
        bool startup_loading_active = interactive_window_mode && !automated_startup;
        float startup_loading_progress = 0.0F;
        app::CityPresentationGate city_presentation_gate;
        if (startup_loading_active) {
            if (!window.create(L"Metroplex",shipping_settings.width,shipping_settings.height,{},
                    startup_fullscreen,startup_fullscreen)) throw std::runtime_error("Could not create Metroplex window");
            window.set_input_enabled(false);
            window.set_close_request_callback([&] {startup_loading.cancel();return false;});
            window.show();
        }
        if (startup_loading_active && !startup_loading.start(shipping_settings.width,
                shipping_settings.height, L"Metroplex", hachiyo_city_fixture ? L"八葉 / HACHIYO · 80M" :
                    shinkyo_city_fixture ? L"新京 / SHINKYO" : localized_wide(L"都市をつくる、その前に。", L"YOUR NEXT CITY STARTS HERE"),
                ui::is_japanese_language(shipping_settings.language), startup_fullscreen,window.native_handle()))
            throw std::runtime_error("Could not create the startup loading window");
        const auto startup_stage = [&](float progress, const wchar_t* ja, const wchar_t* en) {
            startup_loading_progress = progress;
            if (startup_cancel_test && progress >= .38F) startup_loading.cancel();
            if (startup_loading.cancelled()) throw StartupCancelled{};
            if (startup_loading_active && !window.pump_messages()) throw StartupCancelled{};
            if (startup_loading_active) startup_loading.set_progress(progress, localized_wide(ja, en),
                localized_wide(L"準備が整うと自動で街に移ります。読み込み中は都市の時間が進みません。",
                    L"Your city opens when ready. Simulation is paused during loading."));
            std::string stage_name;
            for (const wchar_t* ch = en; *ch; ++ch) stage_name.push_back(static_cast<char>(*ch));
            core::log_format(core::LogLevel::Info, "Startup stage {}: {:.3f} s",
                stage_name,
                std::chrono::duration<double>(std::chrono::steady_clock::now()-startup_started).count());
        };
        startup_stage(.02F, L"描画エンジンを準備しています", L"Preparing graphics");
        window.set_message_diagnostics_enabled(!perf_capture_path.empty());
        graphics::dx12::Dx12Renderer renderer;
        if (mv_path) {
            using Pass = graphics::dx12::Dx12Renderer::DrawPass;
            const auto bit = [](Pass pass) { return 1U << static_cast<unsigned>(pass); };
            const auto shadows = bit(Pass::ShadowStatic) | bit(Pass::ShadowLive) | bit(Pass::ShadowCopy);
            const auto building = bit(Pass::BuildingMesh) | bit(Pass::BuildingTiles) | bit(Pass::BuildingWind);
            const auto transport = bit(Pass::TransportBase) | bit(Pass::TransportOpaque) | bit(Pass::TransportTransparent);
            const auto common = bit(Pass::Post) | bit(Pass::Ui) | bit(Pass::Other);
            std::uint32_t mask = ~0U;
            bool override_clear = false;
            std::array<float, 3> clear{0.0F, 1.0F, 0.0F};
            if (mv_path->layer == app::MvLayer::Building) mask = common | building | bit(Pass::Glass) | bit(Pass::Details) | bit(Pass::Instances);
            else if (mv_path->layer == app::MvLayer::Road) mask = common | bit(Pass::Roads);
            else if (mv_path->layer == app::MvLayer::Train) mask = common | transport | bit(Pass::Glass);
            if (mv_path->layer != app::MvLayer::All) {
                mask &= ~shadows;            // no ground shadows on a keyed layer
                override_clear = mv_path->background == app::MvBackground::Green;
            }
            if (mv_path->preview == app::MvPreview::Fast) {
                mask &= ~shadows;
            }
            renderer.set_mv_draw_mask(mask, override_clear, clear);
        }
        const bool native_glass_legacy_only = launch_arguments.has_exact_flag(L"--native-glass-toolbar");
        const bool native_glass_toolbar_opt_in = !launch_arguments.has_exact_flag(L"--native-glass-off");
        // v2 metadata remains enabled in OFF diagnostics, so comparisons use
        // the actual same DOM regions while ACKs retain their CSS backgrounds.
        const bool native_glass_surfaces_enabled = !native_glass_legacy_only;
        renderer.set_native_glass_enabled(native_glass_toolbar_opt_in);
        const bool native_glass_ui_capture = launch_arguments.has_exact_flag(L"--native-glass-ui-capture");
        const std::filesystem::path native_glass_fallback_capture = launch_arguments.value(L"--native-glass-fallback-capture=");
        const std::filesystem::path native_glass_ui_trigger = launch_arguments.value(L"--native-glass-ui-capture-trigger=");
        const std::filesystem::path native_glass_fallback_request = native_glass_fallback_capture.empty() ?
            std::filesystem::path{} : std::filesystem::path(native_glass_fallback_capture.string()+".request");
        std::filesystem::path native_glass_evidence_path = launch_arguments.value(L"--native-glass-evidence=");
        const bool native_glass_capture_diagnostic = native_glass_ui_capture || !native_glass_fallback_capture.empty() || !native_glass_ui_trigger.empty() || !native_glass_evidence_path.empty();
        if (native_glass_capture_diagnostic) {
            if (ui_screenshot_path.empty() || ui_screenshot_scene_only ||
                !perf_capture_path.empty() || render_benchmark || smoke_test || playable_city_capture ||
                catalog_visual_capture || asset_utility_capture || japan_night_capture || !pv_capture_path.empty() ||
                !ui_icon_capture_path.empty() ||
                ui_screenshot_path.extension() != L".png" || !ui_screenshot_path.is_absolute() ||
                std::filesystem::exists(ui_screenshot_path) ||
                std::filesystem::exists(ui_screenshot_path.string()+".city.tmp.png") ||
                std::filesystem::exists(ui_screenshot_path.string()+".ui.tmp.png") ||
                std::filesystem::exists(ui_screenshot_path.string()+".native-glass.json") ||
                (!native_glass_fallback_capture.empty() && (!native_glass_ui_capture || !native_glass_toolbar_opt_in)))
                throw std::runtime_error("native glass capture diagnostics require ordinary UI screenshot PNG without perf/scene-only routes; fallback requires native opt-in");
            if (!native_glass_ui_trigger.empty() && (!native_glass_ui_capture || !native_glass_ui_trigger.is_absolute() ||
                native_glass_ui_trigger.parent_path()!=ui_screenshot_path.parent_path() || std::filesystem::exists(native_glass_ui_trigger)))
                throw std::runtime_error("native glass UI trigger must be a new private file beside the screenshot; root creates it after bounded UI checks");
            if (!native_glass_fallback_capture.empty() && (!native_glass_fallback_capture.is_absolute() ||
                native_glass_fallback_capture.extension()!=L".png" || std::filesystem::exists(native_glass_fallback_capture) ||
                std::filesystem::exists(native_glass_fallback_request) || std::filesystem::exists(native_glass_fallback_capture.string()+".json") ||
                !std::filesystem::is_directory(native_glass_fallback_capture.parent_path())))
                throw std::runtime_error("native glass fallback capture must be a new absolute PNG in an existing directory");
            if (native_glass_evidence_path.empty()) native_glass_evidence_path = ui_screenshot_path.string()+".native-glass.jsonl";
            if (!native_glass_evidence_path.is_absolute() || std::filesystem::exists(native_glass_evidence_path) ||
                !std::filesystem::is_directory(native_glass_evidence_path.parent_path()))
                throw std::runtime_error("native glass evidence must be a new absolute path in an existing directory");
#if !defined(METROPLEX_WEB_UI_AVAILABLE)
            throw std::runtime_error("native glass capture diagnostics require actual WebView UI");
#endif
        }
        const std::filesystem::path native_glass_benchmark_path = launch_arguments.value(L"--native-glass-benchmark=");
        const bool native_glass_benchmark = !native_glass_benchmark_path.empty();
        const bool native_glass_benchmark_motion = launch_arguments.has_exact_flag(L"--native-glass-benchmark-motion");
        unsigned native_glass_benchmark_warmup = 600U, native_glass_benchmark_frames = 120U;
        const auto glass_count = [&](std::wstring_view key, unsigned low, unsigned high, unsigned fallback) {
            const auto value = launch_arguments.value(key);
            if (value.empty()) return fallback;
            std::size_t used = 0U; const auto count = std::stoul(value, &used);
            if (used != value.size() || count < low || count > high)
                throw std::runtime_error("native glass benchmark count outside supported bounds");
            return static_cast<unsigned>(count);
        };
        native_glass_benchmark_warmup = glass_count(L"--native-glass-benchmark-warmup=",120U,2400U,600U);
        native_glass_benchmark_frames = glass_count(L"--native-glass-benchmark-frames=",16U,600U,120U);
        if ((native_glass_benchmark_motion || !launch_arguments.value(L"--native-glass-benchmark-warmup=").empty() ||
                !launch_arguments.value(L"--native-glass-benchmark-frames=").empty()) && !native_glass_benchmark)
            throw std::runtime_error("native glass benchmark controls require native-glass-benchmark");
        if (native_glass_benchmark) {
            if (!perf_ui_soak || !perf_original_paused || !perf_warmup_paused || perf_fixed_speed != 1U ||
                !launch_arguments.has_exact_flag(L"--perf-fixed-ui") || !launch_arguments.has_exact_flag(L"--perf-still-camera") ||
                !launch_arguments.has_exact_flag(L"--perf-require-ready-scene") || !perf_no_ui_preview ||
                (perf_city_source.empty() && !playable_city_fixture) ||
                playable_city_capture || !ui_screenshot_path.empty() || !ui_icon_capture_path.empty() ||
                catalog_visual_capture || render_benchmark || smoke_test || city_soak || experience_course ||
                perf_construction_cycle || perf_building_lifecycle_test ||
                launch_arguments.has_exact_flag(L"--capture-deterministic") ||
                launch_arguments.has_exact_flag(L"--perf-wide-pan") || launch_arguments.has_exact_flag(L"--perf-city-loop") ||
                launch_arguments.has_exact_flag(L"--perf-pitch-sweep") || launch_arguments.has_exact_flag(L"--perf-zoom-sweep") ||
                launch_arguments.has_exact_flag(L"--perf-time-based-zoom") ||
                launch_arguments.has_exact_flag(L"--perf-pointer-sweep") || launch_arguments.has_exact_flag(L"--perf-cap-60") ||
                launch_arguments.has_exact_flag(L"--perf-lod-sequence") ||
                arguments.find(L"--perf-scene-capture") != std::wstring::npos ||
                arguments.find(L"--g0-scene-sequence") != std::wstring::npos ||
                arguments.find(L"--perf-terrain-edit") != std::wstring::npos ||
                arguments.find(L"--terrain-transition-probe") != std::wstring::npos ||
                arguments.find(L"--perf-vegetation-stop-probe") != std::wstring::npos ||
                asset_utility_capture || japan_night_capture || !pv_capture_path.empty() ||
                !native_glass_benchmark_path.is_absolute() || std::filesystem::exists(native_glass_benchmark_path) ||
                !std::filesystem::is_directory(native_glass_benchmark_path.parent_path()))
                throw std::runtime_error("native glass benchmark requires isolated paused fixed-UI capture-free ordinary perf route");
#if !defined(METROPLEX_WEB_UI_AVAILABLE)
            throw std::runtime_error("native glass benchmark requires actual Web UI");
#endif
        }
        renderer.set_native_glass_timing_enabled(native_glass_benchmark);
        const bool vehicle_order_normal_route=ui_icon_capture_path.empty() && !asset_utility_capture &&
            !catalog_visual_capture && !japan_night_showcase && !pv_city_showcase;
        renderer.set_vehicle_order_v1(vehicle_order_normal_route &&
            !launch_arguments.has_exact_flag(L"--no-vehicle-order-v1"));
#if defined(METROPLEX_WEB_UI_AVAILABLE)
        ui::WebCommandQueue web_ui_messages;
        platform::windows::WebView2Host web_ui;
#if defined(METROPLEX_RMLUI_CONSTRUCTION_AVAILABLE)
        std::unique_ptr<ui::RmlConstruction> rml_construction;
        ui::RetainedConstructionStyle rml_construction_style;
        bool rml_construction_style_ready=false;
        auto rml_construction_config_at=std::chrono::steady_clock::time_point::min();
#endif
        bool web_ui_enabled = false;
        bool web_ui_failure_reported = false;
        std::optional<bool> last_web_hud_hidden;
        std::string web_ui_startup_error;
        graphics::dx12::NativeGlassSnapshot native_glass_snapshot{};
        graphics::dx12::NativeGlassSnapshot native_glass_preview_snapshot{};
        std::string native_glass_snapshot_signature;
        std::uint64_t native_glass_highest_begin_nonce=0;
        struct NativeGlassPending {
            graphics::dx12::NativeGlassSnapshot snapshot{};
            std::array<bool,32> seen{};
            std::uint64_t epoch=0,nonce=0,dom_serial=0;
            double sx=0,sy=0,css_width=0,css_height=0;
            float opacity=.35F;
            bool active=false,reduced_motion=false,high_contrast=false,reduce_transparency=false;
            std::chrono::steady_clock::time_point began{};
        } native_glass_pending;
        graphics::dx12::NativeGlassToolbar native_glass_toolbar{};
        std::uint64_t native_glass_epoch = 0U, native_glass_dom_serial = 0U;
        std::uint64_t native_glass_render_sequence = 0U, native_glass_nonce = 0U;
        const auto native_glass_snapshot_json = [](const auto& snapshot,bool include_serial=true) {
            std::ostringstream out; out<<std::setprecision(17);
            out<<"{\"count\":"<<snapshot.count<<",\"viewport_width\":"<<snapshot.viewport_width<<",\"viewport_height\":"<<snapshot.viewport_height;
            if(include_serial) out<<",\"serial\":"<<snapshot.serial;
            out<<",\"surfaces\":[";
            for(std::uint32_t i=0;i<snapshot.count;++i) {
                const auto& s=snapshot.surfaces[i]; if(i)out<<',';
                out<<"{\"id\":"<<s.id<<",\"parent_id\":"<<s.parent_id<<",\"z_order\":"<<s.z_order;
                if(include_serial)out<<",\"serial\":"<<s.serial;
                out<<",\"rect\":["<<s.x<<','<<s.y<<','<<s.width<<','<<s.height<<','<<s.radius
                    <<"],\"clip\":["<<s.clip_left<<','<<s.clip_top<<','<<s.clip_right<<','<<s.clip_bottom
                    <<"],\"hover\":"<<s.hover<<",\"pressed\":"<<s.pressed<<",\"opacity\":"<<s.opacity
                    <<",\"reduced_motion\":"<<(s.reduced_motion?"true":"false")
                    <<",\"high_contrast\":"<<(s.high_contrast?"true":"false")
                    <<",\"reduce_transparency\":"<<(s.reduce_transparency?"true":"false")<<'}';
            }
            out<<"]}"; return out.str();
        };
        const auto native_glass_surfaces_proof_json = [&](const auto& proof) {
            std::ostringstream out;out<<std::setprecision(17);
            out<<"{\"source_serial\":"<<proof.source_serial<<",\"submitted_fence\":"<<proof.submitted_fence
                <<",\"observed_completed_fence\":"<<proof.observed_completed_fence<<",\"snapshot_serial\":"<<proof.snapshot_serial
                <<",\"submitted\":"<<(proof.submitted?"true":"false")<<",\"completed\":"<<(proof.completed?"true":"false")
                <<",\"multi_surface\":"<<(proof.multi_surface?"true":"false")<<",\"width\":"<<proof.width<<",\"height\":"<<proof.height
                <<",\"composite_draw_count\":"<<proof.composite_draw_count<<",\"shared_blur_count\":"<<proof.shared_blur_count
                <<",\"scissor_pixel_area\":"<<proof.scissor_pixel_area<<",\"snapshot\":"<<native_glass_snapshot_json(proof.snapshot)
                <<",\"modes\":[";
            for(std::uint32_t i=0;i<proof.snapshot.count;++i){if(i)out<<',';out<<static_cast<unsigned>(proof.modes[i]);}
            out<<"],\"ages_ms\":[";
            for(std::uint32_t i=0;i<proof.snapshot.count;++i){if(i)out<<',';out<<(std::isfinite(proof.ages_ms[i])?proof.ages_ms[i]:-1.0);}
            out<<"]}";return out.str();
        };
        const auto native_glass_reset_surfaces=[&]{
            native_glass_pending={}; native_glass_snapshot={}; native_glass_snapshot_signature.clear();
            native_glass_snapshot.serial=native_glass_toolbar.serial;
            native_glass_snapshot.viewport_width=native_glass_toolbar.viewport_width;
            native_glass_snapshot.viewport_height=native_glass_toolbar.viewport_height;
            renderer.set_native_glass_surfaces(native_glass_snapshot);
        };
        const auto native_glass_ready=[&]{return native_glass_surfaces_enabled?
            renderer.native_glass_surfaces_ready():renderer.native_glass_toolbar_ready();};
        UINT native_glass_viewport_dpi=0U;
        auto native_glass_received_at = std::chrono::steady_clock::time_point::min();
        auto native_glass_config_at = std::chrono::steady_clock::time_point::min();
        auto native_glass_ack_at = std::chrono::steady_clock::time_point::min();
#else
        const auto native_glass_ready = [&] { (void)native_glass_surfaces_enabled; return false; };
#endif
        const auto on_window_resize=[&](std::uint32_t width,std::uint32_t height) {
                renderer.resize(width, height);
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                if (native_glass_surfaces_enabled || native_glass_toolbar_opt_in || native_glass_benchmark) {
                    native_glass_toolbar = {};
                    native_glass_toolbar.serial = ++native_glass_render_sequence;
                    native_glass_toolbar.viewport_width = width; native_glass_toolbar.viewport_height = height;
                    native_glass_received_at = std::chrono::steady_clock::time_point::min();
                    if(native_glass_surfaces_enabled) native_glass_reset_surfaces();
                    else renderer.set_native_glass_toolbar(native_glass_toolbar);
                }
                web_ui.resize(width, height);
#endif
            };
        window.set_resize_callback(on_window_resize);
        if (!window.native_handle() && !window.create(L"Metroplex",shipping_settings.width,shipping_settings.height,
                on_window_resize,mv_path.has_value() || quality_capture_resolution.has_value() || playable_city_capture || startup_fullscreen ||
                (!perf_capture_path.empty() && playable_city_cab_demo),
                startup_fullscreen)) {
            core::log(core::LogLevel::Fatal, "Metroplex window creation failed");
            core::shutdown_logging();
            return 1;
        }
        window.set_input_enabled(!startup_loading_active && !playable_city_capture && !catalog_visual_capture &&
            !japan_night_capture && ui_icon_capture_path.empty());
        if (quality_capture_resolution && (window.width() != quality_capture_resolution->width ||
                window.height() != quality_capture_resolution->height))
            throw std::runtime_error("Photo capture window extent differs from requested resolution");
        const bool wind_hdr_v1_normal_route=ui_icon_capture_path.empty() && !asset_utility_capture &&
            !catalog_visual_capture && !japan_night_showcase && !pv_city_showcase;
        if((wind_hdr_v1_explicit || !wind_hdr_normal_fixture.empty()) && !wind_hdr_v1_normal_route)
            throw std::runtime_error("wind HDRv1 diagnostic requires actual normal-world routing, not icon/gallery/showcase");
        wind_hdr_v1_enabled=wind_hdr_v1_enabled && wind_hdr_v1_normal_route;
        renderer.set_wind_hdr_v1_enabled(wind_hdr_v1_enabled);
        renderer.set_wind_hdr_v1_diagnostics(wind_hdr_v1_explicit || !wind_hdr_normal_fixture.empty());
        renderer.initialize(window.native_handle(), window.width(), window.height());
#if defined(METROPLEX_RMLUI_CONSTRUCTION_AVAILABLE)
        if(interactive_window_mode && arguments.find(L"--web-construction")==std::wstring::npos && !asset_builder_mode) {
            auto retained=std::make_unique<ui::RmlConstruction>();
            if(retained->initialize(runtime_paths.install_root/"rml_construction",
                [&](std::string message) {
                    auto validated = ui::validate_web_message(message);
                    if (validated.command) (void)web_ui_messages.push(std::move(*validated.command));
                    else core::log_format(core::LogLevel::Warning,
                        "RmlUi rejected message: {}", validated.error);
                },
                [&](std::string_view action){
                    (void)web_ui.post_json("{\"type\":\"retainedConstruction\",\"action\":\""+std::string(action)+"\"}");
                })) rml_construction=std::move(retained);
            else core::log(core::LogLevel::Warning,"RmlUi construction unavailable; keeping the Web UI construction controls");
        }
#endif
        renderer.set_weather(weather_state);
        renderer.set_deterministic_capture(arguments.find(L"--capture-deterministic") != std::wstring::npos);
        if (arguments.find(L"--simulate-gpu-failure") != std::wstring::npos)
            renderer.simulate_device_failure_for_test();
        renderer.set_vsync(shipping_settings.vsync);
        renderer.set_shadow_cache(arguments.find(L"--perf-no-shadow-cache") == std::wstring::npos);
        renderer.set_actor_storage_policy(
            arguments.find(L"--perf-actor-wide-indices") == std::wstring::npos,
            arguments.find(L"--perf-actor-upload-geometry") == std::wstring::npos);
        renderer.set_stable_authored_indices(arguments.find(L"--perf-packed-authored-indices") == std::wstring::npos);
        renderer.set_full_spatial_rebuilds(arguments.find(L"--perf-full-spatial-rebuilds") != std::wstring::npos);
        renderer.set_authored_culling(arguments.find(L"--perf-no-authored-culling") == std::wstring::npos);
        renderer.set_full_authored_uploads(arguments.find(L"--perf-full-authored-uploads") != std::wstring::npos);
        renderer.set_draw_distance_scale(shipping_settings.graphics == shipping::GraphicsPreset::Low ? 0.85 :
            shipping_settings.graphics >= shipping::GraphicsPreset::High ? 1.15 : 1.0);
        renderer.set_visual_quality(static_cast<std::uint32_t>(shipping_settings.graphics));
        renderer.set_cinematic_lens(shipping_settings.cinematic_lens);
#if defined(METROPLEX_WEB_UI_AVAILABLE)
        // Only begin the asynchronous STA/JS watchdog when the application
        // can pump messages. World generation below can take over 15 seconds.
        const auto utf8_to_wide = [](std::string_view utf8) -> std::wstring {
            if (utf8.empty()) return {};
            const int count = MultiByteToWideChar(CP_UTF8, 0, utf8.data(),
                static_cast<int>(utf8.size()), nullptr, 0);
            if (count <= 0) return std::wstring(utf8.begin(), utf8.end());
            std::wstring result(static_cast<std::size_t>(count), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, utf8.data(),
                static_cast<int>(utf8.size()), result.data(), count);
            return result;
        };
        constexpr const wchar_t* webview2_evergreen_download_url =
            L"https://go.microsoft.com/fwlink/p/?LinkId=2124703";
        const auto start_web_ui = [&] {
        if (web_ui_requested) {
            const auto document = runtime_paths.install_root / "web_ui" / "final.html";
            web_ui_enabled = web_ui.initialize(window.native_handle(), document,
                runtime_paths.user_data_root / "webview2", true,
                [&web_ui_messages](ui::ValidatedWebCommand message) {
                    (void)web_ui_messages.push(std::move(message));
                }, asset_builder_mode ? L"assetBuilder=1" :
                    ui_screenshot_view == L"selection-analysis" ?
                        L"inspectionMode=advanced" : L"");
            if (!web_ui_enabled) {
                web_ui_startup_error = std::string(web_ui.error());
                core::log_format(core::LogLevel::Error,
                    "WebView2 Evergreen Runtime required; Metroplex will close: {}",
                    web_ui_startup_error);
            }
        }
        if (!web_ui_startup_error.empty()) {
            const auto message = std::wstring(localized_wide(
                    L"Metroplex の起動には Microsoft Edge WebView2 Evergreen Runtime が必要です。\n\n原因: ",
                    L"Metroplex requires Microsoft Edge WebView2 Evergreen Runtime.\n\nReason: ")) +
                utf8_to_wide(web_ui_startup_error) +
                localized_wide(
                    L"\n\nMicrosoft 公式ページを開いて WebView2 Runtime をインストールまたは修復しますか？\n"
                    L"（https://go.microsoft.com/fwlink/p/?LinkId=2124703）\n\n"
                    L"導入後、Metroplex を再起動してください。",
                    L"\n\nOpen the official Microsoft download page to install or repair WebView2 Runtime?\n"
                    L"(https://go.microsoft.com/fwlink/p/?LinkId=2124703)\n\n"
                    L"After installing or repairing WebView2, restart Metroplex.");
            if (interactive_window_mode) {
                if (startup_loading_active) {
                    startup_loading.finish();
                    startup_loading_active = false;
                }
                const int choice = MessageBoxW(window.native_handle(), message.c_str(),
                    localized_wide(L"Metroplex - WebView2 Runtime が必要です",
                        L"Metroplex - WebView2 Runtime Required"),
                    MB_YESNO | MB_ICONERROR);
                if (choice == IDYES) {
                    (void)ShellExecuteW(nullptr, L"open", webview2_evergreen_download_url,
                        nullptr, nullptr, SW_SHOWNORMAL);
                }
                web_ui_failure_reported = true;
                PostMessageW(window.native_handle(), WM_CLOSE, 0, 0);
            } else {
                throw std::runtime_error("WebView2 Runtime unavailable: " + web_ui_startup_error);
            }
        }
        };
#endif
        if (!startup_loading_active) window.show();
        core::log_format(core::LogLevel::Info, "Metroplex started with {} backend", renderer.backend_name());
        core::log_format(core::LogLevel::Info, "Metroplex build {}", shipping::build_version);

        startup_stage(.10F, L"都市と交通網を組み立てています", L"Building city and transport network");
        std::optional<app::PopulationCityBlueprint> playable_city_blueprint;
        std::optional<app::CitySettlement> playable_city_settlement;
        std::vector<app::CityCivicSite> city_civic_sites;
        if (playable_city_fixture && !road_visual_fixture) {
            const auto blueprint_started = std::chrono::steady_clock::now();
            auto city_config = frontage_city_fixture ? app::frontage_city_config(frontage_city_sample) : new200k_city_fixture ? (new50k_city_fixture ? app::new50k_city_config() : app::new200k_city_config()) : hachiyo_city_fixture ? app::hachiyo_city_config() : shinkyo_city_fixture ? app::shinkyo_city_config() :
                app::population_city_config_for_target(benchmark_city_population);
            city_config.enable_corridor_station_capture = corridor_station_capture;
            city_config.enable_station_skyline = arguments.find(L"--station-skyline") != std::wstring::npos;
            city_config.enable_metropolitan_redevelopment =
                arguments.find(L"--metropolitan-districts") != std::wstring::npos;
            if(city_config.enable_metropolitan_redevelopment) city_config.maximum_frontage=36.0;
            if (const auto value = launch_arguments.value(L"--seed="); !value.empty())
                city_config.seed = std::stoull(value);
            playable_city_blueprint.emplace(app::make_population_city_blueprint(city_config));
            std::string city_error;
            if (!app::validate_population_city_blueprint(*playable_city_blueprint, &city_error))
                throw std::runtime_error("playable city blueprint invalid: " + city_error);
            if (regional_city_fixture) {
                city_civic_sites = app::reserve_city_civic_sites(*playable_city_blueprint);
            }
            if (regional_city_fixture || physical_city_fixture) {
                playable_city_settlement=app::make_city_settlement(*playable_city_blueprint);
                benchmark_city_population=playable_city_settlement->residents;
                core::log_format(core::LogLevel::Info,"Regional settlement: residents={} occupied_jobs={}",
                    benchmark_city_population,playable_city_settlement->jobs);
            }
            const auto blueprint_ms = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - blueprint_started).count();
            core::log_format(core::LogLevel::Info,
                "Playable city blueprint: {} blocks, {} parcels, {} roads in {:.3f} ms",
                city_config.blocks_x * city_config.blocks_z,
                playable_city_blueprint->metrics.total_parcels,
                playable_city_blueprint->roads.segments().size(), blueprint_ms);
        }
        startup_stage(.25F, L"地形と建物データを読み込んでいます", L"Loading terrain and building assets");
        transport::RoadNetworkSource road_source = road_visual_fixture ? app::make_road_visual_fixture() : road_benchmark_count > 0U ?
            make_render_fixture(road_benchmark_count, curve_benchmark) :
            playable_city_blueprint ? playable_city_blueprint->roads :
            benchmark_city_population > 0U ? make_population_benchmark_road_fixture() :
            (asset_builder_mode || catalog_visual_capture || japan_night_showcase || pv_city_showcase) ? transport::RoadNetworkSource{} :
            render_benchmark ? make_camera_world_surface_fixture(fixed_road_density) :
            transport::RoadNetworkSource::make_irregular_fixture();
        // Main-thread render consumers share the unchanged deterministic hash.
        // Preview transactions roll back before this observer runs; cache by
        // committed content so they do not force a full road hash each frame.
        std::uint64_t road_hash_stamp = 0U, road_hash_value = 0U;
        const auto road_source_content_hash = [&] {
            if (road_hash_stamp != road_source.committed_change_stamp()) {
                road_hash_value = road_source.state_hash();
                road_hash_stamp = road_source.committed_change_stamp();
            }
            return road_hash_value;
        };
        transport::RoadNetwork routing;
        corridor::CorridorRuntimeState corridor_runtime;
        std::string corridor_restore_error;
        const auto initial_corridors = hachiyo_city_fixture && playable_city_blueprint ?
            app::hachiyo_initial_corridors(*playable_city_blueprint, road_source) : corridor::CorridorSaveState{};
        if (!corridor_runtime.restore(initial_corridors, road_source, {}, &corridor_restore_error)) {
            throw std::runtime_error("could not initialize corridor runtime: " + corridor_restore_error);
        }
        if (physical_city_fixture) {
            // Use the same editable/saved corridor as player-built narrow streets.
            // Leave cul-de-sacs two-way and avoid consecutive one-way junctions.
            std::unordered_set<transport::RoadSourceNodeId> narrow_street_nodes;
            std::vector<transport::RoadSegmentId> narrow_streets;
            const auto has_return_path = [&](const transport::RoadSourceSegment& excluded) {
                std::vector<transport::RoadSourceNodeId> pending{excluded.to_node};
                std::unordered_set<transport::RoadSourceNodeId> visited{excluded.to_node};
                for (std::size_t index = 0U; index < pending.size(); ++index) {
                    const auto* node = road_source.find_node(pending[index]);
                    if (!node) continue;
                    for (const auto id : node->connected_segments) {
                        if (id == excluded.id) continue;
                        const auto* edge = road_source.find_segment(id);
                        if (!edge || (edge->directionality == transport::RoadDirectionality::OneWay &&
                            edge->from_node != node->id)) continue;
                        const auto next = edge->from_node == node->id ? edge->to_node : edge->from_node;
                        if (next == excluded.from_node) return true;
                        if (visited.insert(next).second) pending.push_back(next);
                    }
                }
                return false;
            };
            for (const auto& segment : road_source.segments()) {
                if (segment.profile != transport::RoadProfile::Local || segment.id % 4U != 1U ||
                    road_source.node_degree(segment.from_node) < 2U ||
                    road_source.node_degree(segment.to_node) < 2U ||
                    narrow_street_nodes.contains(segment.from_node) ||
                    narrow_street_nodes.contains(segment.to_node) || !has_return_path(segment)) continue;
                narrow_streets.push_back(segment.id);
                road_source.update_segment_directionality(segment.id, transport::RoadDirectionality::OneWay);
                narrow_street_nodes.insert(segment.from_node);
                narrow_street_nodes.insert(segment.to_node);
            }
            const auto& narrow_definition = corridor::built_in_corridor_definition(
                corridor::BuiltInCorridorPreset::JapaneseOneLane);
            for (const auto id : narrow_streets) {
                if (!corridor_runtime.bind_segment(road_source, id,
                        corridor::CorridorAssetReference{narrow_definition.asset_id,
                            narrow_definition.revision}, &corridor_restore_error))
                    throw std::runtime_error("could not bind narrow street: " + corridor_restore_error);
            }
            core::log_format(core::LogLevel::Info,
                "Japanese streets: {} saved 4.2m one-lane corridors", narrow_streets.size());
            double best_camera_distance = std::numeric_limits<double>::infinity();
            for (const auto id : narrow_streets) {
                const auto* segment = road_source.find_segment(id);
                const auto* from = road_source.find_node(segment->from_node);
                const auto* to = road_source.find_node(segment->to_node);
                const auto dx = to->position.x - from->position.x;
                const auto dz = to->position.y - from->position.y;
                if (std::hypot(dx, dz) < 30.0) continue;
                const auto x = from->position.x + dx * .2;
                const auto z = from->position.y + dz * .2;
                const auto distance = std::hypot(x - 761.0, z - 578.0);
                if (distance >= best_camera_distance) continue;
                best_camera_distance = distance;
                core::log_format(core::LogLevel::Info,
                    "Narrow street camera candidate: segment={} x={} z={} yaw_degrees={}",
                    id, x, z, std::atan2(dx, dz) * 180.0 / 3.14159265358979323846);
            }
        }
        const double road_render_page_size = road_benchmark_count > 0U ? 512.0 :
            render_benchmark ? 4.0 : 32.0;
        graphics::RoadRenderPageCache road_cache(road_render_page_size);
        terrain::TerrainConfig terrain_config{};
#ifdef METROPLEX_RENDER_BENCHMARK
        terrain_config.seed = 0x4D4554524F504C58ULL;
#endif
        terrain_config.fixture = render_benchmark ? terrain::TerrainFixture::RiverValley :
            flat_terrain ? terrain::TerrainFixture::Flat : terrain::TerrainFixture::Rolling;
        if (const auto value = launch_arguments.value(L"--map-content="); !value.empty()) {
            if (value == L"wild") terrain_config.map_content = terrain::TerrainMapContent::Wild;
            else if (value == L"connections") terrain_config.map_content = terrain::TerrainMapContent::Connections;
            else if (value == L"settlements") terrain_config.map_content = terrain::TerrainMapContent::Settlements;
            else throw std::runtime_error("map-content must be wild, connections or settlements");
        }
        if (arguments.find(L"--terrain=japanese-coast") != std::wstring::npos) {
            terrain_config.fixture = terrain::TerrainFixture::Coastal;
            terrain_config.generator_version = terrain::terrain_generator_japanese_coast_v20_version;
            terrain_config.water_level = 0.0;
        }
        else if (arguments.find(L"--terrain=japan-full") != std::wstring::npos) {
            terrain_config.fixture = terrain::TerrainFixture::JapanFull;
            terrain_config.generator_version = terrain::terrain_generator_japan_full_version;
            terrain_config.water_level = 0.0;
        }
        else if (arguments.find(L"--terrain=japan") != std::wstring::npos) {
            terrain_config.fixture = terrain::TerrainFixture::Japan;
            terrain_config.generator_version = terrain::terrain_generator_japan_dem_version;
            terrain_config.water_level = 0.0;
        }
        else if (arguments.find(L"--terrain=coastal") != std::wstring::npos) terrain_config.fixture = terrain::TerrainFixture::Coastal;
        else if (arguments.find(L"--terrain=expansive-river-terrace") != std::wstring::npos) {
            terrain_config.fixture = terrain::TerrainFixture::RiverValley;
            terrain_config.generator_version = terrain::terrain_generator_dramatic_blueprint_version;
            terrain_config.blueprint_preset = terrain::TerrainBlueprintPreset::RiverTerrace;
        }
        else if (arguments.find(L"--terrain=lakeside-basin") != std::wstring::npos) {
            terrain_config.fixture = terrain::TerrainFixture::RiverValley;
            terrain_config.generator_version = terrain::terrain_generator_erosion_blueprint_version;
            terrain_config.blueprint_preset = terrain::TerrainBlueprintPreset::LakesideBasin;
        } else if (arguments.find(L"--terrain=mountain-basin") != std::wstring::npos) {
            terrain_config.fixture = terrain::TerrainFixture::RiverValley;
            terrain_config.generator_version = terrain::terrain_generator_erosion_blueprint_version;
            terrain_config.blueprint_preset = terrain::TerrainBlueprintPreset::MountainBasin;
        } else if (arguments.find(L"--terrain=river-terrace") != std::wstring::npos) {
            terrain_config.fixture = terrain::TerrainFixture::RiverValley;
            terrain_config.generator_version = terrain::terrain_generator_erosion_blueprint_version;
        } else if (arguments.find(L"--terrain=river-valley") != std::wstring::npos) terrain_config.fixture = terrain::TerrainFixture::RiverValley;
        else if (arguments.find(L"--terrain=mountainous") != std::wstring::npos || arguments.find(L"--terrain=ridge") != std::wstring::npos) terrain_config.fixture = terrain::TerrainFixture::Ridge;
        if (visual_scene == L"chiba-earthwork") terrain_config.fixture = terrain::TerrainFixture::Japan;
        if (visual_scene == L"road-earthwork") {
            terrain_config.fixture = terrain::TerrainFixture::Flat;
            terrain_config.water_level = -100.0;
        }
        if (terrain_config.fixture == terrain::TerrainFixture::Flat) terrain_config.water_level = -100.0;
        if (const auto position = arguments.find(L"--seed="); position != std::wstring::npos) {
            terrain_config.seed = std::stoull(arguments.substr(position + 7U));
        }
        terrain_config.sample_spacing = 0.5;
        if (hachiyo_city_fixture) {
            terrain_config.generator_version = terrain::terrain_generator_alpine_hachiyo_version;
            terrain_config.fixture = terrain::TerrainFixture::RiverValley;
            terrain_config.water_level = -2.0;
        }
        if (new200k_city_fixture) {
            terrain_config.generator_version = terrain::terrain_generator_new200k_version;
            terrain_config.fixture = terrain::TerrainFixture::RiverValley;
            terrain_config.water_level = -1.0;
        }
        if (frontage_city_fixture) { terrain_config.fixture=terrain::TerrainFixture::Flat; terrain_config.water_level=-100.; }
        if (terrain_tilt_enabled) {
            terrain_config.fixture = terrain::TerrainFixture::Rolling;
            terrain_config.generator_version = terrain::terrain_generator_current_version;
            terrain_config.water_level = -10000.0;
            terrain_config.diagnostic_tilt_enabled = true;
            terrain_config.diagnostic_tilt_percent = terrain_tilt_percent;
            terrain_config.diagnostic_tilt_azimuth = std::fmod(terrain_tilt_azimuth, 360.0);
        }
        if (terrain_hills_enabled) {
            terrain_config.fixture = terrain::TerrainFixture::Rolling;
            terrain_config.generator_version = terrain::terrain_generator_current_version;
            terrain_config.water_level = -100.0;
            terrain_config.diagnostic_hills_enabled = true;
            terrain_config.diagnostic_hills_percent = terrain_hills_percent;
            terrain_config.diagnostic_hills_wavelength = terrain_hills_wavelength;
            terrain_config.diagnostic_hills_center_x = playable_city_blueprint->config.blocks_x *
                playable_city_blueprint->config.block_spacing * 0.5;
            terrain_config.diagnostic_hills_center_z = playable_city_blueprint->config.blocks_z *
                playable_city_blueprint->config.block_spacing * 0.5;
        }
        terrain::TerrainConfig pending_terrain_config = terrain_config;
        if (keyart_world) {
            terrain_config.fixture = terrain::TerrainFixture::Flat;
            terrain_config.water_level = -100.0;
            terrain_config.sample_spacing = 2.0;
            terrain_config.seed = app::keyart::seed;
            pending_terrain_config = terrain_config;
        }
        renderer.set_terrain_material(terrain_hills_enabled ? terrain::TerrainFixture::Flat : terrain_config.fixture, terrain_config.seed,
            static_cast<float>(terrain_config.water_level), terrain_debug_mode, terrain_config.generator_version);
        terrain::TerrainHeightfield terrain_heightfield(terrain_config);
        if (terrain_slope_diagnostic && playable_city_blueprint) {
#ifdef _WIN32
            char slope_debug_value[16]{};
            std::size_t slope_debug_length = 0U;
            const bool slope_debug = getenv_s(&slope_debug_length, slope_debug_value,
                sizeof(slope_debug_value), "METROPLEX_DEBUG_SLOPE") == 0 && slope_debug_value[0] == '1';
#else
            const char* slope_debug_value = std::getenv("METROPLEX_DEBUG_SLOPE");
            const bool slope_debug = slope_debug_value != nullptr && slope_debug_value[0] == '1';
#endif
            if (slope_debug) {
                const double width = playable_city_blueprint->config.blocks_x *
                    playable_city_blueprint->config.block_spacing;
                const double depth = playable_city_blueprint->config.blocks_z *
                    playable_city_blueprint->config.block_spacing;
                const double baseline = terrain_heightfield.sample_generated_height(width * 0.5, depth * 0.5);
                double min_height = std::numeric_limits<double>::max();
                double max_height = std::numeric_limits<double>::lowest();
                // Inclusive grid, with at least eight samples per hills wavelength.
                const double step = terrain_hills_enabled ? terrain_hills_wavelength / 8.0 : 10.0;
                const auto nx = std::max(1, static_cast<int>(std::ceil(width / step)));
                const auto nz = std::max(1, static_cast<int>(std::ceil(depth / step)));
                for (int iz = 0; iz <= nz; ++iz) {
                    for (int ix = 0; ix <= nx; ++ix) {
                        const double height = terrain_heightfield.sample_generated_height(
                            width * ix / nx, depth * iz / nz) - baseline;
                        min_height = std::min(min_height, height);
                        max_height = std::max(max_height, height);
                    }
                }
                core::log_format(core::LogLevel::Info,
                    "Slope terrain: generated height relative to city center, sampled grid {}x{} min_m={:.3f} max_m={:.3f}",
                    nx + 1, nz + 1, min_height, max_height);
                std::size_t steep_roads = 0U;
                double max_road_grade = 0.0;
                for (const auto& segment : road_source.segments()) {
                    const auto* from = road_source.find_node(segment.from_node);
                    const auto* to = road_source.find_node(segment.to_node);
                    if (!from || !to) continue;
                    const double length = std::hypot(to->position.x - from->position.x,
                        to->position.y - from->position.y);
                    if (length <= 1.0e-8) continue;
                    const double grade = std::abs(terrain_heightfield.sample_generated_height(
                        to->position.x, to->position.y) - terrain_heightfield.sample_generated_height(
                        from->position.x, from->position.y)) / length;
                    max_road_grade = std::max(max_road_grade, grade);
                    if (grade > transport::network_maximum_average_grade) ++steep_roads;
                }
                core::log_format(steep_roads ? core::LogLevel::Warning : core::LogLevel::Info,
                    "Slope roads: generated terrain endpoint grade max_percent={:.3f} above_construction_limit={} limit_percent={:.1f}; blueprint roads are not validated here",
                    max_road_grade * 100.0, steep_roads, transport::network_maximum_average_grade * 100.0);
            }
        }
        if (visual_scene == L"chiba-earthwork") {
            auto proof = app::make_chiba_road_fixture(terrain_heightfield);
            if (!proof.valid) throw std::runtime_error(proof.error);
            road_source = std::move(proof.roads);
            benchmark_focus_x = proof.center_x;
            benchmark_focus_z = proof.center_z;
            core::log_format(core::LogLevel::Info, "Chiba DEM road: x={} z={} cut={} fill={}",
                proof.center_x, proof.center_z, proof.maximum_cut, proof.maximum_fill);
        }
        if (visual_scene == L"road-earthwork") {
            // A deterministic close-range proof scene: one side of the road
            // is cut into a bank and the other is carried on fill. The road
            // remains at authoritative elevation zero while the same terrain
            // brush used by construction produces the surrounding formation.
            road_source = make_road_earthwork_showcase_fixture();
            apply_road_earthwork_showcase_terrain(terrain_heightfield);
        }
        if (visual_scene == L"terrain-showcase" &&
            terrain_config.fixture == terrain::TerrainFixture::Ridge) {
            double best_relief = -1.0;
            for (double z = -4000.0; z <= 4000.0; z += 250.0) {
                for (double x = 2000.0; x <= 6000.0; x += 250.0) {
                    const auto west = terrain_heightfield.sample_generated_height(x - 350.0, z);
                    const auto east = terrain_heightfield.sample_generated_height(x + 350.0, z);
                    const auto north = terrain_heightfield.sample_generated_height(x, z - 350.0);
                    const auto south = terrain_heightfield.sample_generated_height(x, z + 350.0);
                    const double relief_score = std::max(std::abs(static_cast<double>(east - west)),
                        std::abs(static_cast<double>(south - north)));
                    if (relief_score > best_relief) {
                        best_relief = relief_score;
                        benchmark_focus_x = x;
                        benchmark_focus_z = z;
                    }
                }
            }
        } else if (visual_scene == L"terrain-showcase" &&
            terrain::terrain_generator_is_blueprint(terrain_config.generator_version) &&
            terrain_config.blueprint_preset == terrain::TerrainBlueprintPreset::LakesideBasin) {
            // A Lakeside showcase must inspect the authored shore rather than
            // the safe start terrace several kilometres upstream. Runtime
            // coordinates already include the Blueprint start-site offset.
            const auto lakes = terrain_heightfield.authored_lakes();
            if (!lakes.empty()) {
                const auto& lake = lakes.front();
                // Aim across the minor-axis shoreline: centring a multi-
                // kilometre lake makes Close/Block captures an uninformative
                // full-screen sheet of water.
                constexpr double shoreline_focus = 0.92;
                benchmark_focus_x = lake.world_x - std::sin(lake.rotation) *
                    lake.minor_radius * shoreline_focus;
                benchmark_focus_z = lake.world_z + std::cos(lake.rotation) *
                    lake.minor_radius * shoreline_focus;
            }
        }
        struct CompletedTerrainPage {
            std::uint64_t epoch = 0U;
            terrain::TerrainPage page;
        };
        std::mutex terrain_generation_mutex;
        std::deque<CompletedTerrainPage> completed_terrain_pages;
        std::unordered_map<terrain::TerrainPageCoord, std::uint64_t, terrain::TerrainPageCoordHash> terrain_pages_in_flight;
        jobs::JobSystem terrain_generation_jobs(2U);
        std::uint64_t terrain_generation_epoch = 1U;
        graphics::TerrainRenderPageCache terrain_cache;
        graphics::TerrainRenderAsyncWorker terrain_render_worker(8U);
        std::uint64_t terrain_render_epoch = 1U;
        std::uint64_t next_terrain_render_request_id = 1U;
        struct TerrainRenderAsyncDiagnostics {
            std::uint64_t submitted = 0U;
            std::uint64_t completed = 0U;
            std::uint64_t accepted = 0U;
            std::uint64_t rejected = 0U;
            std::uint64_t failed = 0U;
            std::uint64_t cancelled = 0U;
            std::size_t maximum_pending = 0U;
            double snapshot_cpu_ms = 0.0;
            double plan_accept_cpu_ms = 0.0;
        } terrain_render_async_diagnostics;
        std::unordered_map<std::uint64_t, graphics::TerrainRenderPageCache::AsyncTicket>
            terrain_render_in_flight;
        std::shared_ptr<const terrain::HydrologySnapshot> terrain_render_hydrology;
        std::shared_ptr<const terrain::WaterGeographySnapshot> terrain_render_water;
        std::uint64_t terrain_render_hydrology_hash = std::numeric_limits<std::uint64_t>::max();
        std::uint64_t terrain_render_water_hash = std::numeric_limits<std::uint64_t>::max();
        const auto reset_async_terrain_render = [&] {
            terrain_render_async_diagnostics.cancelled += terrain_render_in_flight.size();
            ++terrain_render_epoch;
            terrain_render_worker.cancel_before_epoch(terrain_render_epoch);
            terrain_cache.cancel_async_before_epoch(terrain_render_epoch);
            terrain_render_in_flight.clear();
            terrain_render_hydrology.reset();
            terrain_render_water.reset();
            terrain_render_hydrology_hash = std::numeric_limits<std::uint64_t>::max();
            terrain_render_water_hash = std::numeric_limits<std::uint64_t>::max();
        };
        const auto reset_async_terrain_generation = [&] {
            std::scoped_lock lock(terrain_generation_mutex);
            ++terrain_generation_epoch;
            completed_terrain_pages.clear();
            terrain_pages_in_flight.clear();
            reset_async_terrain_render();
        };
        const auto terrain_quality_step = [&]() -> std::uint32_t {
            if (terrain_heightfield.config().resolution < 33U) return 1U;
            if (shipping_settings.graphics == shipping::GraphicsPreset::Low) return 4U;
            if (shipping_settings.graphics >= shipping::GraphicsPreset::High) return 1U;
            return 2U;
        };
        std::uint32_t zoom_tile_size = 1U;
        std::uint32_t zoom_visual_step = terrain_quality_step();
        const auto update_zoom_lod = [&](double world_height) {
            const auto target_tile = graphics::terrain_zoom_tile_size(world_height);
            const auto target_step = graphics::terrain_zoom_visual_step(terrain_quality_step(), world_height);
            if (target_tile > zoom_tile_size) zoom_tile_size = target_tile;
            else if (zoom_tile_size == 4U && world_height < 72.0) zoom_tile_size = 2U;
            else if (zoom_tile_size == 2U && world_height < 36.0) zoom_tile_size = 1U;
            if (target_step > zoom_visual_step) zoom_visual_step = target_step;
            else if (zoom_visual_step >= 8U && world_height < 216.0) zoom_visual_step = std::max(target_step, 4U);
            else if (zoom_visual_step >= 4U && world_height < 36.0) zoom_visual_step = target_step;
            // Cinematic riverbanks must not become 16 m staircase triangles
            // merely because the camera rose above street height.
            if (shipping_settings.graphics == shipping::GraphicsPreset::Cinematic && world_height < 800.0)
                zoom_visual_step = std::min(zoom_visual_step, 2U);
        };
        const auto apply_graphics_quality = [&] {
            renderer.set_vsync(shipping_settings.vsync);
            renderer.set_draw_distance_scale(shipping_settings.graphics == shipping::GraphicsPreset::Low ? 0.85 :
                shipping_settings.graphics >= shipping::GraphicsPreset::High ? 1.15 : 1.0);
            renderer.set_visual_quality(static_cast<std::uint32_t>(shipping_settings.graphics));
            renderer.set_cinematic_lens(shipping_settings.cinematic_lens);
        };
        const auto apply_window_fullscreen = [&](bool fullscreen) {
            if (!interactive_window_mode) return false;
            if (!window.fullscreen() && fullscreen) {
                shipping_settings.width = window.width();
                shipping_settings.height = window.height();
            }
            if (!window.set_fullscreen(fullscreen)) {
                core::log_format(core::LogLevel::Warning,
                    "Could not switch Metroplex to {} mode",
                    fullscreen ? "fullscreen" : "windowed");
                return false;
            }
            shipping_settings.fullscreen = fullscreen;
            return true;
        };
        std::uint64_t terrain_cutout_source_hash = 0U;
        std::uint64_t terrain_cutout_edit_generation = std::numeric_limits<std::uint64_t>::max();
        std::vector<graphics::TerrainRenderCutout> cached_terrain_cutouts;
        graphics::WaterRenderPageCache water_cache;
        graphics::WaterStreamWorker water_stream_worker;
        graphics::MetroOverviewMesh metro_ground_fallback;
        std::uint64_t metro_ground_fallback_hash = 0;
        transport::RoadWorldPosition resident_landscape_focus{};
        std::uint64_t resident_landscape_epoch = 1U;
        std::uint64_t resident_landscape_terrain_revision = 0U;
        struct ResidentLandscapeResult {
            graphics::MetroOverviewMesh mesh;
            transport::RoadWorldPosition focus;
            std::uint64_t epoch;
            std::uint64_t terrain_revision;
            graphics::MetroOverviewSurfaceSampler surface;
        };
        std::future<ResidentLandscapeResult> resident_landscape_pending;
        graphics::MetroOverviewSurfaceSampler coarse_ground_surface;
        graphics::MetroOverviewSurfaceSampler overview_ground_surface;
        graphics::MetroOverviewMesh metro_overview;
        std::uint64_t metro_overview_hash = 0;
        auto stable_metro_band = graphics::MetroZoomBand::Close;
        graphics::JapanTerrainDataset japan_terrain;
        graphics::JapanNightShowcaseMetrics japan_showcase_metrics{};
        graphics::PvCityMap pv_city_map;
        if (pv_city_showcase) {
            std::string map_error;
            const auto map_path = runtime_paths.asset_root / "geodata" /
                (pv_city_name == L"tokyo" ? "pv_tokyo.mpvp" : "pv_new_york.mpvp");
            if (!graphics::load_pv_city_map(map_path, pv_city_map, &map_error))
                throw std::runtime_error("could not load PV city map: " + map_error);
            metro_overview = std::move(pv_city_map.overview);
            renderer.set_pv_overview_overlay(true);
            renderer.update_metro_overview(metro_overview);
            metro_overview_hash = metro_overview.content_hash;
            core::log_format(core::LogLevel::Info,
                "PV city map: {} buildings, {} road/rail segments",
                pv_city_map.buildings, pv_city_map.transport_segments);
        }
        if (japan_night_showcase) {
            std::string japan_error;
            const auto japan_path = runtime_paths.asset_root / "geodata" / "japan_national.mjp";
            if (!graphics::load_japan_terrain_dataset(japan_path, japan_terrain, &japan_error))
                throw std::runtime_error("could not load Japan showcase terrain: " + japan_error);
            metro_overview = graphics::build_japan_night_showcase(
                japan_terrain, &japan_showcase_metrics);
            if (metro_overview.terrain.vertices.empty() ||
                metro_overview.overlay.vertices.empty())
                throw std::runtime_error("Japan showcase terrain or city lights are empty");
            renderer.update_metro_overview(metro_overview);
            metro_overview_hash = metro_overview.content_hash;
            core::log_format(core::LogLevel::Info,
                "Japan night showcase: {}x{} DEM, {} land samples, {} light points, {:.0f}x{:.0f} km",
                japan_terrain.width, japan_terrain.height,
                japan_showcase_metrics.land_samples,
                japan_showcase_metrics.light_points,
                japan_showcase_metrics.world_width_m / 1000.0,
                japan_showcase_metrics.world_depth_m / 1000.0);
        }
        std::uint64_t metro_edit_generation = 0;
        std::uint64_t metro_structure_generation = 0;
        std::shared_ptr<const building::ParcelBuildingSystem> overview_published_buildings;
        std::shared_ptr<const terrain::TerrainHeightfield> overview_published_terrain;
        std::uint64_t overview_published_tick = 0;
        struct CompletedRoadLod {
            std::uint64_t generation = 0U;
            graphics::CorridorRenderLod lod = graphics::CorridorRenderLod::Near;
            std::unique_ptr<graphics::RoadRenderPageCache> cache;
            std::string error;
        };
        struct CompletedMetroOverview {
            std::uint64_t generation = 0U;
            std::uint64_t request_hash = 0U;
            graphics::MetroZoomBand band = graphics::MetroZoomBand::Close;
            std::unique_ptr<graphics::MetroOverviewMesh> mesh;
            std::string error;
        };
        struct MetroOverviewStructureSource {
            std::shared_ptr<const building::ParcelBuildingSystem> buildings;
            std::shared_ptr<const terrain::TerrainHeightfield> terrain;
            std::shared_ptr<const assets::GrowableBuildingCatalog> catalog;
            std::filesystem::path asset_root;
            std::filesystem::path baked_bounds_path;
            std::filesystem::path cached_bounds_path;
            bool bake_bounds = false;
            std::vector<graphics::MetroOverviewStructure> facilities;
            std::uint64_t tick = 0;
        };
        struct MetroOverviewScene {
            std::shared_ptr<const terrain::TerrainPersistentState> terrain;
            std::shared_ptr<const transport::RoadNetworkSource> roads;
            std::shared_ptr<const rail::RailPersistentState> rails;
            std::shared_ptr<const terrain::WaterGeographySnapshot> water;
            std::shared_ptr<const MetroOverviewStructureSource> structures;
            bool aggregate_overlay = true;
        };
        core::SharedSnapshotCache<terrain::TerrainPersistentState, std::uint64_t> overview_terrain_snapshot;
        core::SharedSnapshotCache<transport::RoadNetworkSource, std::uint64_t> overview_road_snapshot;
        core::SharedSnapshotCache<rail::RailPersistentState, std::uint64_t> overview_rail_snapshot;
        core::SharedSnapshotCache<terrain::WaterGeographySnapshot, std::uint64_t> overview_water_snapshot;
        core::SharedSnapshotCache<MetroOverviewStructureSource,
            std::array<std::uint64_t, 3>> overview_structure_snapshot;
        struct MetroOverviewRequest {
            std::uint64_t generation = 0U;
            std::uint64_t request_hash = 0U;
            graphics::MetroZoomBand band = graphics::MetroZoomBand::Close;
            transport::RoadWorldPosition center{};
            std::optional<transport::RoadWorldPosition> rock_focus;
            std::shared_ptr<const MetroOverviewScene> scene;
        };
        std::shared_ptr<const MetroOverviewScene> cached_metro_scene;
        std::array<std::uint64_t,6> cached_metro_scene_key{};
        std::mutex road_lod_prewarm_mutex;
        std::deque<CompletedRoadLod> completed_road_lods;
        std::deque<CompletedMetroOverview> completed_metro_overviews;
        std::array<std::unique_ptr<graphics::RoadRenderPageCache>, 3U> ready_road_lods{};
        std::array<bool, 3U> ready_road_lod_gpu{};
        std::array<std::uint64_t, 3U> road_lod_retry_after_frame{};
        std::array<std::uint32_t, 3U> road_lod_capacity_rejections{};
        std::array<std::uint64_t, 3U> road_lod_suppressed_signatures{};
        std::optional<graphics::CorridorRenderLod> road_lod_in_flight;
        std::uint64_t road_lod_in_flight_generation = 0U;
        std::uint64_t road_lod_generation = 1U;
        std::uint64_t road_lod_signature = std::numeric_limits<std::uint64_t>::max();
        auto active_road_lod = graphics::CorridorRenderLod::Near;
        std::array<std::unique_ptr<graphics::MetroOverviewMesh>, 6U> ready_metro_overviews{};
        std::array<std::uint64_t, 6U> ready_metro_overview_hashes{};
        std::array<bool, 6U> ready_metro_overview_gpu{};
        std::optional<MetroOverviewRequest> pending_metro_overview_request;
        bool metro_overview_worker_running = false;
        std::optional<std::uint64_t> metro_overview_active_request_hash;
        std::uint64_t metro_overview_active_generation = 0U;
        std::uint64_t metro_overview_generation = 1U;
        std::optional<std::size_t> staged_metro_overview_owner;
        std::optional<std::uint64_t> desired_metro_stage_hash;
        unsigned render_prewarm_deferrals = 0U;
        std::uint64_t render_prewarm_deferred_total = 0U, render_prewarm_runs = 0U;
        std::uint64_t staged_metro_overview_request_hash = 0U;
        std::uint64_t staged_metro_overview_content_hash = 0U;
        std::array<std::uint64_t, 6U> metro_overview_retry_after_frame{};
        std::array<std::uint32_t, 6U> metro_overview_capacity_rejections{};
        std::array<std::uint64_t, 6U> metro_overview_suppressed_hashes{};
        // Destroy (and join) the worker before any state captured by its jobs.
        std::stop_source landscape_prewarm_stop;
        jobs::JobSystem road_lod_prewarm_jobs(1U);
        // Terrain readiness must not queue behind a city's road mesh rebuild.
        jobs::JobSystem landscape_prewarm_jobs(1U);
        // Construct immediately after the pool: on normal and exceptional
        // scope exit request stop before the pool joins and before its state dies.
        struct LandscapePrewarmStopGuard {
            std::stop_source& stop;
            ~LandscapePrewarmStopGuard() noexcept { stop.request_stop(); }
        } landscape_prewarm_stop_guard{landscape_prewarm_stop};
        jobs::JobSystem resident_landscape_jobs(1U);
        // Used only when a stale hot update from the previous world still holds the
        // worker above, so a new world's first landscape never queues behind it.
        jobs::JobSystem resident_landscape_initial_jobs(1U);
        const auto road_lod_index = [](graphics::CorridorRenderLod lod) noexcept {
            switch (lod) {
            case graphics::CorridorRenderLod::Near: return std::size_t{0U};
            case graphics::CorridorRenderLod::Medium: return std::size_t{1U};
            case graphics::CorridorRenderLod::Far: return std::size_t{2U};
            }
            return std::size_t{0U};
        };
        const auto metro_band_index = [](graphics::MetroZoomBand band) noexcept {
            return static_cast<std::size_t>(band);
        };
        terrain::HydrologySystem hydrology;
        terrain::WaterGeographySnapshot water_geography;
        std::unordered_set<terrain::TerrainPageCoord, terrain::TerrainPageCoordHash> water_stream_pending;
        std::uint64_t cached_rail_render_hash = std::numeric_limits<std::uint64_t>::max();
        std::optional<graphics::CorridorRenderLod> cached_rail_render_lod;
        std::uint64_t cached_rail_static_slice_revision =
            std::numeric_limits<std::uint64_t>::max();
        std::uint64_t cached_rail_train_visual_revision =
            std::numeric_limits<std::uint64_t>::max();
        // Generic RailNetwork service markers are visual-only and move at the
        // same deterministic tick as the asset-backed train overlay.
        std::uint64_t cached_rail_service_visual_tick =
            std::numeric_limits<std::uint64_t>::max();
        std::uint64_t cached_road_activity_visual_tick =
            std::numeric_limits<std::uint64_t>::max();
        graphics::RoadRenderMesh cached_rail_activity_mesh;
        graphics::RoadActivityCache road_activity_cache;
        graphics::AsyncRoadActivity road_activity_worker;
        graphics::AsyncRailTrainVisuals train_visual_worker;
        graphics::RoadRenderMesh cached_generic_train_mesh;
        std::vector<graphics::IndividualVisualRange> cached_generic_ambient_people;
        bool cached_generic_train_ready = false;
        bool cached_generic_train_uploaded = false;
        bool cached_authored_trains_uploaded = false;
        graphics::RoadActorInstanceScene inspectable_road_actors;
        bool perf_scene_capture_requested = false;
        unsigned perf_lod_sequence_frame = 0U;
        std::optional<std::uint64_t> perf_lod_settle_start;
        bool perf_lod_settle_captured = false;
        unsigned g0_sequence_index = 0U;
        std::uint64_t g0_sequence_next_frame = 0U;
        std::uint64_t g0_sequence_overview_hash = 0U;
        std::uint64_t g0_sequence_overview_ready_frame = 0U;
        std::optional<graphics::TerrainTransitionProbe> terrain_transition_probe_state;
        std::uint64_t terrain_transition_probe_start_frame = 0U;
        std::size_t terrain_transition_capture_index = 0U;
        std::ofstream terrain_transition_csv;
        std::optional<std::uint64_t> vegetation_stop_start_frame;
        std::size_t vegetation_stop_capture_index = 0U;
        std::ofstream vegetation_stop_csv;
        graphics::RoadActivityMetrics reported_road_activity;
        graphics::RoadRenderBounds cached_rail_render_bounds{1.0, 1.0, -1.0, -1.0};
        graphics::AsyncRailMesh rail_mesh_worker;
        graphics::RailMeshSchedule rail_mesh_schedule;
        graphics::RailRoadVisualCache rail_road_visual_cache;
        std::uint64_t rail_visual_invalidation = 0;
        std::uint64_t rail_dynamic_generation = 0;
        graphics::RailStationInformationCache station_information_cache;
        std::uint64_t cached_rail_render_terrain_hash = 0;
        double cached_rail_render_far_depth = 0.0;
        graphics::RoadRenderBounds cached_road_activity_bounds{1.0, 1.0, -1.0, -1.0};
        graphics::RoadActivityVisibility cached_road_activity_visibility{-1.0, -1.0};
        bool benchmark_terrain_cache_executed = false;
        bool benchmark_water_hydrology_executed = false;
        // Every call goes through refresh_terrain_visual, so this tracks a
        // staging advance across input, edit, and streaming paths alike.
        bool terrain_visual_refreshed_this_frame = false;
        std::vector<transport::RoadSegmentTrafficStats> cached_traffic_statistics;
        bool cached_traffic_statistics_valid = false;
        std::uint64_t cached_traffic_statistics_tick = 0U;
        std::uint64_t cached_traffic_statistics_routing_rev = 0U;
        std::uint64_t cached_traffic_statistics_routing_cost_rev = 0U;
        std::uint64_t cached_traffic_statistics_road_stamp = 0U;
        struct TerrainStreamIdleState {
            bool settled = false;
            double center_x = 0.0;
            double center_y = 0.0;
            std::uint32_t residency_radius = 0U;
            std::uint32_t keep_radius = 0U;
            std::uint64_t generation_epoch = 0U;
            std::uint64_t content_hash = 0U;
            std::size_t resident_count = 0U;
            bool detailed_terrain = false;
        };
        TerrainStreamIdleState terrain_stream_idle_state;
        std::uint64_t new_game_serial = 0U;
        const auto new_game_seed = [&] {
            auto value = static_cast<std::uint64_t>(std::chrono::high_resolution_clock::now().time_since_epoch().count());
            value ^= ++new_game_serial * 0x9E3779B97F4A7C15ULL;
            value ^= value >> 30U; value *= 0xBF58476D1CE4E5B9ULL;
            value ^= value >> 27U; value *= 0x94D049BB133111EBULL;
            value ^= value >> 31U;
            return value == 0U ? 0x4D4554524F504C58ULL : value;
        };
        const auto new_game_city_id = [&] {
            if (roads_zones_gate_requested) return std::string("roads-zones-10k-54454e4b4e4f524d");
            return std::format("{:016x}{:016x}", new_game_seed(), new_game_seed());
        };
        const auto terrain_fixture_name = [](terrain::TerrainFixture fixture,
            std::uint32_t generator_version = terrain::terrain_generator_current_version,
            terrain::TerrainBlueprintPreset blueprint_preset =
                terrain::TerrainBlueprintPreset::RiverTerrace) -> std::string_view {
            if(terrain::terrain_generator_is_japanese_coast(generator_version))
                return "日本の砂浜と松林 / Japanese Coast";
            switch (fixture) {
            case terrain::TerrainFixture::Natural: return "自然地形（実験版） / Natural terrain (Experimental)";
            case terrain::TerrainFixture::Flat: return "Flat";
            case terrain::TerrainFixture::Rolling: return "Rolling";
            case terrain::TerrainFixture::Ridge: return "Ridge";
            case terrain::TerrainFixture::Coastal: return "Coastal";
            case terrain::TerrainFixture::Japan: return "日本 / Japan (DEM)";
            case terrain::TerrainFixture::JapanFull: return "日本 1:1 / Japan";
            case terrain::TerrainFixture::RiverValley:
                if (!terrain::terrain_generator_is_blueprint(generator_version)) {
                    return "River Valley";
                }
                if (blueprint_preset == terrain::TerrainBlueprintPreset::LakesideBasin) {
                    return "湖畔盆地（日本） / Lakeside Basin";
                }
                return blueprint_preset == terrain::TerrainBlueprintPreset::MountainBasin ?
                    "山間盆地（日本） / Mountain Basin" :
                    "河岸段丘（日本） / River Terrace";
            }
            return "Rolling";
        };
        const auto cycle_pending_terrain_fixture = [&](int direction) {
            const auto count=static_cast<int>(app::new_world::presets.size());
            const auto current=static_cast<int>(app::new_world::terrain_preset_index(pending_terrain_config));
            const auto next=(current+direction%count+count)%count;
            const auto seed=terrain::terrain_fixture_is_japan(pending_terrain_config.fixture)?
                new_game_seed():pending_terrain_config.seed;
            app::new_world::select_terrain_preset(pending_terrain_config,app::new_world::presets[next].id,seed);
        };

        app::new_world::Creation new_world_creation;
        const auto pending_terrain_preset_index = [&]() -> std::size_t {
            return app::new_world::terrain_preset_index(pending_terrain_config);
        };
        const auto select_pending_terrain_preset = [&](std::string_view id) {
            const auto target=app::new_world::preset_index(id);
            if(!target)return false;
            if(*target==pending_terrain_preset_index())return true;
            const auto seed=terrain::terrain_fixture_is_japan(pending_terrain_config.fixture)?
                new_game_seed():pending_terrain_config.seed;
            return app::new_world::select_terrain_preset(pending_terrain_config,id,seed);
        };
        struct PendingTerrainPreviewCache {
            terrain::TerrainFixture fixture = terrain::TerrainFixture::Rolling;
            std::uint64_t seed = 0U;
            std::uint32_t generator_version = 0U;
            terrain::TerrainBlueprintPreset blueprint_preset =
                terrain::TerrainBlueprintPreset::RiverTerrace;
            double water_level = 0.0;
            bool initialized = false;
            std::optional<terrain::TerrainWorldPreview> preview;
        } pending_terrain_preview_cache;
        const auto pending_terrain_preview = [&]() -> const terrain::TerrainWorldPreview* {
            const bool changed = !pending_terrain_preview_cache.initialized ||
                pending_terrain_preview_cache.fixture != pending_terrain_config.fixture ||
                pending_terrain_preview_cache.seed != pending_terrain_config.seed ||
                pending_terrain_preview_cache.generator_version !=
                    pending_terrain_config.generator_version ||
                pending_terrain_preview_cache.blueprint_preset !=
                    pending_terrain_config.blueprint_preset ||
                pending_terrain_preview_cache.water_level != pending_terrain_config.water_level;
            if (changed) {
                pending_terrain_preview_cache.fixture = pending_terrain_config.fixture;
                pending_terrain_preview_cache.seed = pending_terrain_config.seed;
                pending_terrain_preview_cache.generator_version =
                    pending_terrain_config.generator_version;
                pending_terrain_preview_cache.blueprint_preset =
                    pending_terrain_config.blueprint_preset;
                pending_terrain_preview_cache.water_level = pending_terrain_config.water_level;
                pending_terrain_preview_cache.initialized = true;
                try {
                    pending_terrain_preview_cache.preview =
                        terrain::build_terrain_world_preview(pending_terrain_config);
                } catch (const std::exception& error) {
                    pending_terrain_preview_cache.preview.reset();
                    core::log_format(core::LogLevel::Warning,
                        "Could not build New World terrain preview: {}", error.what());
                }
            }
            return pending_terrain_preview_cache.preview ?
                &*pending_terrain_preview_cache.preview : nullptr;
        };
        struct TerrainVisualRefreshDiagnostics {
            double reset_ms = 0.0;
            double lod_ms = 0.0;
            double cutouts_ms = 0.0;
            double synchronize_ms = 0.0;
            std::size_t created = 0;
            std::size_t updated = 0;
            std::size_t destroyed = 0;
            std::size_t cache_pages = 0;
            std::size_t pending_layout_pages = 0;
            std::uint32_t render_step = 0;
            std::uint32_t tile_size = 0;
            bool deferred = false;
            graphics::TerrainRenderSyncDiagnostics cache;
        };
        const auto refresh_terrain_visual = [&](double world_height, std::uint32_t max_rebuilds,
                                                TerrainVisualRefreshDiagnostics* diagnostics = nullptr) {
            using Clock = std::chrono::steady_clock;
            const auto started = diagnostics ? Clock::now() : Clock::time_point{};
            reset_async_terrain_render();
            const auto reset_end = diagnostics ? Clock::now() : Clock::time_point{};
            terrain_visual_refreshed_this_frame = true;
            update_zoom_lod(world_height);
            const auto lod_end = diagnostics ? Clock::now() : Clock::time_point{};
            benchmark_terrain_cache_executed = true;
            const auto road_hash = road_source_content_hash();
            if (road_hash != terrain_cutout_source_hash ||
                metro_edit_generation != terrain_cutout_edit_generation) {
                cached_terrain_cutouts = tunnel_terrain_cutouts(road_source, terrain_heightfield);
                terrain_cutout_source_hash = road_hash;
                terrain_cutout_edit_generation = metro_edit_generation;
            }
            const auto cutouts_end = diagnostics ? Clock::now() : Clock::time_point{};
            const auto& metrics = terrain_cache.synchronize(terrain_heightfield, &hydrology.snapshot(),
                zoom_visual_step, zoom_tile_size, max_rebuilds, &water_geography,
                cached_terrain_cutouts, diagnostics ? &diagnostics->cache : nullptr);
            if (diagnostics != nullptr) {
                const auto finished = Clock::now();
                diagnostics->reset_ms = std::chrono::duration<double, std::milli>(reset_end - started).count();
                diagnostics->lod_ms = std::chrono::duration<double, std::milli>(lod_end - reset_end).count();
                diagnostics->cutouts_ms = std::chrono::duration<double, std::milli>(cutouts_end - lod_end).count();
                diagnostics->synchronize_ms = std::chrono::duration<double, std::milli>(finished - cutouts_end).count();
                diagnostics->created = metrics.pages_created;
                diagnostics->updated = metrics.pages_updated;
                diagnostics->destroyed = metrics.pages_destroyed;
                diagnostics->cache_pages = metrics.pages;
                diagnostics->pending_layout_pages = terrain_cache.pending_layout_pages();
                diagnostics->render_step = zoom_visual_step;
                diagnostics->tile_size = zoom_tile_size;
            }
        };
        water::WaterNetwork water_network;
        water::SewageNetwork sewage_network;
        power::PowerNetwork power_network;
        // The blank Standard world spans three 16,384 m terrain regions on
        // each axis. Keep aggregate districts coarse enough for the city
        // simulation, but cover the entire playable atlas instead of only a
        // four-chunk strip beside the origin. Fixture/benchmark layouts stay
        // on their authored coordinates.
        constexpr std::uint32_t standard_district_side = 12U;
        constexpr double standard_district_size = 4'096.0;
        constexpr double national_district_size = 262'144.0;
        const bool geographic_standard_world = !playable_city_blueprint &&
            benchmark_city_population == 0U && !render_benchmark && !smoke_test && !road_visual_fixture && !keyart_world;
        std::vector<world::ChunkCoord> standard_district_coords;
        if (geographic_standard_world) {
            standard_district_coords.reserve(standard_district_side * standard_district_side);
            for (std::int32_t z = -6; z < 6; ++z)
                for (std::int32_t x = -6; x < 6; ++x)
                    standard_district_coords.push_back({x, z});
        }
        const auto make_utility_world = [&](world::WorldConfig config) {
            return standard_district_coords.empty() ? world::ChunkWorld(config) :
                world::ChunkWorld(config, standard_district_coords);
        };
        world::ChunkWorld utility_world = make_utility_world({benchmark_city_population > 0U ?
            benchmark_city_population : 1'000U,
            playable_city_blueprint ? playable_city_blueprint->config.chunk_count :
                geographic_standard_world ? standard_district_side * standard_district_side : 4U,
            0xC175EED});
        if(playable_city_settlement) {
            std::vector<std::uint64_t> regional_residents(utility_world.chunks().size());
            for(std::size_t i=0;i<playable_city_blueprint->parcels.size();++i) {
                const auto& p=playable_city_blueprint->parcels[i];
                if(p.formation.land_use==building::BuildingUse::Residential)
                    regional_residents[p.chunk_index]+=playable_city_settlement->parcels[i].occupied;
            }
            for(std::size_t i=0;i<regional_residents.size();++i)
                utility_world.set_chunk_population(utility_world.chunks()[i].coord(),regional_residents[i]);
        }
        economy::EconomyConfig economy_config{};
        economy_config.infrastructure_feedback.enabled = true;
        economy::AggregateEconomy visual_economy(utility_world, economy_config);
        visual_economy.tick(0, economy::EconomyMode::Lod);
        land_use::ResidentialHousingConfig visual_housing_config{};
        visual_housing_config.update_period = 1;
        visual_housing_config.development_rate = 0.0;
        land_use::ResidentialHousingSystem visual_housing(utility_world, visual_housing_config);
        auto standard_zoning_config = land_use::ZoningSystem::Config{};
        if (keyart_world) standard_zoning_config.chunk_world_size = 512.0;
        if (geographic_standard_world)
            standard_zoning_config.chunk_world_size =
                terrain_config.fixture == terrain::TerrainFixture::JapanFull ?
                    national_district_size : standard_district_size;
        land_use::ZoningSystem zoning(utility_world, standard_zoning_config);
        land_use::LandValueSystem visual_land_value(utility_world, visual_economy, visual_housing);
        std::vector<land_use::LandValueExternalInput> visual_land_value_inputs(utility_world.chunks().size());
        for (std::size_t i = 0; i < visual_land_value_inputs.size(); ++i) {
            const auto x = static_cast<double>(geographic_standard_world ?
                std::max(0, utility_world.chunks()[i].coord().x) :
                utility_world.chunks()[i].coord().x);
            visual_land_value_inputs[i].passenger_accessibility = 0.30 + 0.62 / (1.0 + x * 0.22);
            visual_land_value_inputs[i].customer_accessibility = 0.25 + 0.68 / (1.0 + x * 0.30);
            visual_land_value_inputs[i].freight_accessibility = 0.25 + 0.65 * std::min(1.0, x / 10.0);
            visual_land_value_inputs[i].road_access = 0.38 + 0.54 / (1.0 + x * 0.18);
            visual_land_value_inputs[i].terrain_suitability = 0.90;
            visual_land_value_inputs[i].congestion = std::min(0.80, 0.06 + x * 0.035);
        }
        visual_land_value.set_external_inputs(visual_land_value_inputs);
        std::vector<land_use::HousingMarketInput> visual_housing_inputs(utility_world.chunks().size());
        std::vector<water::PopulationUtilityDemandInput> visual_utility_demand_inputs(utility_world.chunks().size());
        land_use::GeneralizedLandUseConfig visual_land_use_config{};
        visual_land_use_config.update_period = 1;
        visual_land_use_config.property_development_rate = 0.0;
        land_use::GeneralizedLandUseSystem visual_land_use(utility_world, visual_housing, visual_economy, visual_land_use_config);
        visual_land_use.set_zoning_system(&zoning);
        visual_land_use.set_land_value_system(&visual_land_value);
        auto visual_migration_config = simulation::standard_city_migration_config();
        if (benchmark_city_population > 0U && !playable_city_fixture) {
            // Keep the fixture at its requested population so repeated runs
            // compare the same city instead of benchmarking migration growth.
            visual_migration_config.enabled = false;
            visual_migration_config.external_in_migration_rate = 0.0;
            visual_migration_config.external_out_migration_rate = 0.0;
        }
        simulation::MigrationAttractivenessSystem visual_migration(utility_world.chunks().size(), visual_migration_config);
        std::vector<simulation::MigrationResidentialInput> visual_migration_inputs(utility_world.chunks().size());
        const bool megacity_simulation_profile = playable_city_blueprint &&
            playable_city_blueprint->config.target_population >= 5'000'000U;
        transport::TransportDemandConfig visual_transport_config{};
        // Origin-grouped path searches are independent within an MSA pass.
        // Reuse a bounded worker pool so transport cadence work does not create
        // threads or serialize all regional origins on the render thread. The
        // caller also processes one origin, so leave it one logical processor
        // and avoid oversubscribing smaller Steam Deck/laptop class systems.
        const auto logical_processor_count = std::max<std::size_t>(1U,
            static_cast<std::size_t>(std::thread::hardware_concurrency()));
        const auto transport_worker_count = logical_processor_count <= 2U ? 1U :
            std::min<std::size_t>(8U, logical_processor_count - 1U);
        visual_transport_config.congestion.threads = transport_worker_count;
        if (megacity_simulation_profile) {
            // Ten-million-resident fixtures represent 64 aggregate regions,
            // not ten million individual commuters.  Solving the complete
            // 5,000-road assignment at the small-city 0.4-second cadence only
            // produces periodic frame stalls; a slower four-pass regional
            // refresh preserves the same authoritative totals and graph data.
            visual_transport_config.update_period = 128U;
            visual_transport_config.congestion.max_iterations = 4U;
            visual_transport_config.congestion.threads =
                std::min<std::size_t>(4U, transport_worker_count);
        }
        transport::AggregateTransportDemand visual_transport(
            utility_world.chunks().size(), visual_transport_config);
        rail::RailNetwork rail_network;
        static rail::StationLevelRailLinePathResolver rail_line_resolver;
        rail::RailLineBuilder rail_line_builder{rail_line_resolver};
        rail::RailLineValidation rail_line_validation{};
        std::string rail_line_message;
        // Validation errors and the normal "one stop so far" state should
        // not look the same in the web route builder.  Keep the former as an
        // explicit transient UI state; the draft itself remains entirely in
        // RailLineBuilder and is never serialized here.
        bool rail_line_error = false;
        std::optional<app::RenderBenchmarkRailFixture> render_benchmark_rail_fixture;
        if (render_benchmark && visual_scene != L"terrain-showcase" &&
            visual_scene != L"building-slope" && visual_scene != L"road-earthwork" &&
            visual_scene != L"chiba-earthwork" && !road_visual_fixture) {
            render_benchmark_rail_fixture =
                app::make_render_benchmark_rail_fixture(terrain_config);
            std::string rail_error;
            if (!rail_network.restore_persistent_state(
                    render_benchmark_rail_fixture->persistent_state, &rail_error)) {
                throw std::runtime_error("fixed renderer rail fixture invalid: " + rail_error);
            }
        } else if (playable_city_blueprint) {
            try {
                const auto playable_rail = app::make_population_city_rail_fixture(
                    *playable_city_blueprint, terrain_heightfield);
                std::string rail_error;
                if (!rail_network.restore_persistent_state(playable_rail, &rail_error)) {
                    throw std::runtime_error("playable city rail fixture invalid: " + rail_error);
                }
            } catch (const std::exception& error) {
                if (terrain_slope_diagnostic) {
                    core::log_format(core::LogLevel::Error,
                        "Slope capture: rail/station fixture generation or validation failed: {}", error.what());
                }
                throw;
            }
        }
        transport::GoodsFlowConfig visual_goods_config{};
        if (megacity_simulation_profile) visual_goods_config.update_period = 128U;
        transport::AggregateGoodsFlow visual_goods(
            utility_world.chunks().size(), visual_goods_config);
        auto city_systems = std::make_unique<app::CitySystemsRuntime>(utility_world.chunks().size());
        std::uint64_t city_services_last_update = UINT64_MAX;
        const double fixture_gateway_capacity = playable_city_fixture ?
            std::max(100'000.0, static_cast<double>(benchmark_city_population) * 2.0) : 5'000.0;
        if(regional_city_fixture) {
            const auto columns=app::population_city_region_columns(playable_city_blueprint->config);
            const auto count=playable_city_blueprint->config.chunk_count;
            const std::array<std::uint32_t,4> boundary_regions{0U,columns-1U,count-columns,count-1U};
            std::uint64_t id=1;
            for(const auto region:boundary_regions)visual_goods.add_gateway({id++,region,
                fixture_gateway_capacity/4,fixture_gateway_capacity/4,fixture_gateway_capacity/4,
                fixture_gateway_capacity/4,1.0,1.0,true});
        } else visual_goods.add_gateway({1U, 0U, fixture_gateway_capacity, fixture_gateway_capacity,
            fixture_gateway_capacity, fixture_gateway_capacity, 1.0, 1.0, true});
        // One fiscal posting is one displayed city month. The finance defaults
        // predate the real-time 20 Hz calendar and posted every eight ticks,
        // draining a playable fixture before the player could open a tool.
        game::Difficulty pending_game_difficulty = game::Difficulty::Normal;
        bool pending_rail_ready_start = false;
        bool pending_tutorial_enabled = false;
        bool pending_infinite_funds = false;
        bool pending_unlock_all = false;
        game::TutorialCourse pending_tutorial_course = game::TutorialCourse::FirstCity;
        const double initial_city_cash = regional_city_fixture ?
            std::floor(static_cast<double>(benchmark_city_population)*18.43) : playable_city_fixture ?
            (benchmark_city_population >= 150'000U ? 12'000'000.0 : 5'000'000.0) :
            game::GameSession::difficulty_config_for(pending_game_difficulty).starting_cash;
        auto visual_finance_config = finance_config_for_difficulty(
            pending_game_difficulty, initial_city_cash);
        visual_finance_config.maximum_borrowing_per_period = playable_city_fixture ?
            std::max(500'000.0, static_cast<double>(benchmark_city_population) * 20.0) :
            visual_finance_config.maximum_borrowing_per_period;
        finance::MunicipalFinanceSystem visual_finance(
            utility_world.chunks().size(), visual_finance_config);
        civic::CivicServiceConfig visual_civic_config{};
        visual_civic_config.update_period = 8;
        civic::CivicServiceSystem visual_civic(utility_world, visual_economy, visual_housing, visual_land_use, visual_civic_config);
        if (!regional_city_fixture)
            visual_civic.set_chunk_world_size(zoning.config().chunk_world_size);
        const double fixture_civic_capacity = playable_city_fixture ?
            std::max(100'000.0, static_cast<double>(benchmark_city_population) * 2.0) : 1'000.0;
        if (regional_city_fixture) {
            // Each aggregate district owns reachable local services. Huge
            // capacity in four remote facilities cannot replace coverage.
            constexpr std::array capacity_per_resident{.040, .035, .025, .32};
            std::vector<double> regional_jobs(utility_world.chunks().size());
            for(std::size_t i=0;i<playable_city_blueprint->parcels.size();++i) {
                const auto& parcel=playable_city_blueprint->parcels[i];
                if(parcel.formation.land_use!=building::BuildingUse::Residential)
                    regional_jobs[parcel.chunk_index]+=playable_city_settlement->parcels[i].capacity;
            }
            for (const auto& site : city_civic_sites) {
                const auto& chunk = utility_world.chunks()[site.chunk_index];
                const auto& footprint = playable_city_blueprint->parcels[site.parcel_index].formation.footprint;
                // Business districts need policing for daytime activity too.
                // This is initial facility capacity (with normal upkeep), not
                // an ongoing override of simulated service fulfillment.
                const double business_reserve=site.service==1U ?
                    regional_jobs[site.chunk_index]*visual_civic_config.demand.police_commercial_activity*1.2 : 0.0;
                const auto capacity = std::ceil(static_cast<double>(chunk.aggregate().population) *
                    capacity_per_resident[site.service]+business_reserve);
                if (visual_civic.create_facility(static_cast<civic::CivicServiceType>(site.service),
                    chunk.coord(), capacity, civic::CivicFacilityArchetype::Standard, true,
                    footprint.center_x, footprint.center_z, footprint.rotation) == 0)
                    throw std::runtime_error("Regional district facility initialization failed");
            }
            core::log_format(core::LogLevel::Info, "Regional civic network: {} placed facilities across {} districts",
                city_civic_sites.size(), utility_world.chunks().size());
        } else if (!road_visual_fixture && !asset_builder_mode) {
        visual_civic.create_facility(civic::CivicServiceType::Fire, utility_world.chunks()[0].coord(), fixture_civic_capacity);
        visual_civic.create_facility(civic::CivicServiceType::Police, utility_world.chunks()[1].coord(), fixture_civic_capacity);
        visual_civic.create_facility(civic::CivicServiceType::Healthcare, utility_world.chunks()[2].coord(), fixture_civic_capacity);
        visual_civic.create_facility(civic::CivicServiceType::Education, utility_world.chunks()[3].coord(), fixture_civic_capacity);
        }
        civic::CivicOutcomeSystem visual_outcomes(utility_world, visual_civic, visual_economy);
        building::BuildingDevelopmentConfig visual_development_config{};
        visual_development_config.update_period = 120;
        visual_development_config.max_capacity_per_chunk = 1.0e12;
        visual_development_config.max_evaluations_per_update = 128;
        building::BuildingDevelopmentSystem visual_development(utility_world, visual_development_config);
        building::ParcelBuildingConfig parcel_building_config{};
        // Keep ordinary play on its compact 16-unit fixture. The fixed renderer
        // uses a wider east-bank strip with smaller real parcel buildings, so
        // Close shows streets, façades, shoreline, and relief in one frame.
        parcel_building_config.chunk_world_size = render_benchmark ? 32.0 : 16.0;
        parcel_building_config.minimum_area = physical_city_fixture ? 30.0 : render_benchmark ? 20.0 : 40.0;
        parcel_building_config.minimum_frontage = 4.0;
        parcel_building_config.maximum_frontage = playable_city_blueprint ?
            playable_city_blueprint->config.maximum_frontage :
            benchmark_city_population > 0U ? 9.0 :
            render_benchmark ? 5.0 : 36.0;
        if(!render_benchmark)
            parcel_building_config.maximum_frontage=std::max(36.0,parcel_building_config.maximum_frontage);
        // A 10 x 11 m lot is a common enough detached-house contract to be a
        // normal low-density parcel, not an unreachable Asset Builder edge
        // case. Fixed visual benchmarks retain their authored compact sites.
        parcel_building_config.usable_depth = render_benchmark ? 6.0 : 11.0;
        // Natural play issues permits once per second at x1. Fixed visual
        // benchmarks keep their one-tick cadence because their fixture state
        // is authored and their warm-up interval is deliberately bounded.
        parcel_building_config.update_period = render_benchmark ? 1U : 20U;
        const auto parcel_fixture_started = std::chrono::steady_clock::now();
        assets::GrowableBuildingCatalog growable_building_catalog;
        growable_building_catalog.reset_to_builtins();
        assets::PublishedAssetCatalog shipped_asset_catalog;
        assets::PublishedAssetCatalog published_asset_catalog;
        {
            std::string catalog_error;
            if (!shipped_asset_catalog.load_directory(runtime_paths.asset_root,
                    &catalog_error)) {
                if (!catalog_error.empty())
                    core::log_format(core::LogLevel::Warning,
                        "Shipped asset catalog load skipped: {}", catalog_error);
            } else {
                growable_building_catalog.append(shipped_asset_catalog);
            }
            catalog_error.clear();
            if (!published_asset_catalog.load_directory(
                    runtime_paths.user_data_root / "assets", &catalog_error)) {
                if (!catalog_error.empty())
                    core::log_format(core::LogLevel::Warning,
                        "Published asset catalog load skipped: {}", catalog_error);
            } else {
                // User revisions are appended second so an exact revision can
                // override its shipped editable starting point.
                growable_building_catalog.append(published_asset_catalog);
            }
        }
        auto overview_catalog = std::make_shared<const assets::GrowableBuildingCatalog>(growable_building_catalog);
        building::ParcelBuildingSystem parcel_buildings(utility_world.chunks().size(), parcel_building_config);
        // App-owned snapshot only: all runtime building edits/ticks refresh the
        // authoritative hash. Keep the public live-query API uncached because
        // callers outside this controller may mutate retained entity pointers.
        std::optional<building::CompletedBuildingCapacities> runtime_completed_capacity;
        building::CompletedJobTotalsCache history_completed_job_totals;
        std::uint64_t runtime_capacity_state_hash = 0U;
        std::uint64_t runtime_capacity_edit_generation = 0U;
        parcel_buildings.set_growable_asset_catalog(&growable_building_catalog);
        std::vector<building::ParcelFormationInput> parcel_formation(utility_world.chunks().size());
        std::vector<building::ParcelDevelopmentInput> parcel_development_inputs(utility_world.chunks().size());
        std::array<std::array<std::uint64_t, building::DevelopmentRejectionReasonCount>, 4>
            current_development_rejections_by_use{};
        std::array<std::uint64_t, building::DevelopmentRejectionReasonCount>
            current_development_rejections{};
        std::array<double, 4> current_development_pressure_by_use{};
        std::array<double, 4> current_city_demand{};
        std::array<std::uint64_t, 4> current_available_zoned_plots{};
        std::array<double, 4> current_development_vacancy_by_use{};
        const auto current_parcel_development_pressure = [&] {
            if (parcel_development_inputs.empty()) return 0.0;
            double total = 0.0;
            for (const auto& input : parcel_development_inputs)
                total += *std::max_element(input.demand.begin(), input.demand.end());
            return total / static_cast<double>(parcel_development_inputs.size());
        };
        if (playable_city_blueprint) {
            parcel_formation = playable_city_blueprint->parcel_formation;
            for (auto& input : parcel_development_inputs) {
                input.demand[static_cast<std::size_t>(building::BuildingUse::Residential)] = 0.90;
                input.demand[static_cast<std::size_t>(building::BuildingUse::Commercial)] = 0.72;
                input.demand[static_cast<std::size_t>(building::BuildingUse::Industrial)] = 0.68;
                input.demand[static_cast<std::size_t>(building::BuildingUse::Office)] = 0.70;
                input.land_value = 0.65;
                input.accessibility = 0.80;
                input.freight_accessibility = 0.80;
            }
        } else if (benchmark_city_population > 0U) {
            for (auto& formation : parcel_formation)
                formation.use_explicit_candidates = true;
            for (std::uint32_t z = 0U; z < population_benchmark_city_side; ++z) {
                for (std::uint32_t x = 0U; x < population_benchmark_city_side; ++x) {
                    const auto linear = z * population_benchmark_city_side + x;
                    const auto chunk = static_cast<std::size_t>(linear % parcel_formation.size());
                    building::ParcelFormationInput::Candidate candidate{};
                    candidate.footprint = {
                        (static_cast<double>(x) + 0.5) * population_benchmark_block_spacing,
                        (static_cast<double>(z) + 0.5) * population_benchmark_block_spacing,
                        9.0, 9.0, 0.0};
                    candidate.road_id = 1U + linear;
                    candidate.land_use = building::BuildingUse::Residential;
                    candidate.municipality = 1U;
                    candidate.road_access = 1.0;
                    candidate.terrain_suitability = 1.0;
                    parcel_formation[chunk].candidates.push_back(candidate);
                }
            }
            for (auto& input : parcel_development_inputs) {
                input.demand[static_cast<std::size_t>(building::BuildingUse::Residential)] = 0.9;
                input.land_value = 0.65;
                input.accessibility = 0.8;
                input.freight_accessibility = 0.8;
            }
        } else {
            for (std::size_t i = 0; i < parcel_formation.size(); ++i) {
                // The fixed Close shot uses the two compact street-facing assets;
                // warehouse and mixed-use footprints remain available in ordinary
                // play but would occlude this 16 m representative camera view.
                const auto preferred = render_benchmark ?
                    (i % 2U == 0U ? building::BuildingUse::Residential : building::BuildingUse::Commercial) :
                    static_cast<building::BuildingUse>(i % building::BuildingUseCount);
                parcel_formation[i] = {1U, std::clamp(visual_land_value_inputs[i].road_access, 0.0, 1.0), static_cast<transport::RoadSegmentId>(i + 1U), 0.9, 0.0, preferred, 0.5};
                parcel_development_inputs[i].demand[static_cast<std::size_t>(preferred)] = 0.9; parcel_development_inputs[i].land_value = 0.65; parcel_development_inputs[i].accessibility = visual_land_value_inputs[i].passenger_accessibility; parcel_development_inputs[i].freight_accessibility = visual_land_value_inputs[i].freight_accessibility;
            }
        }
        if (road_visual_fixture || asset_builder_mode) {
            for (auto& formation : parcel_formation) {
                formation = {};
                formation.use_explicit_candidates = true;
            }
        }
        (void)parcel_buildings.rebuild_dirty(parcel_formation);
