#if defined(METROPLEX_WEB_UI_AVAILABLE)
        const auto remove_ui_screenshot_temporary_files = [&] {
            if (native_glass_ui_capture) return; // Preserve both original layers as diagnostic evidence.
            std::error_code ignored;
            if (!ui_screenshot_city_frame.empty())
                std::filesystem::remove(ui_screenshot_city_frame, ignored);
            ignored.clear();
            if (!ui_screenshot_ui_preview.empty())
                std::filesystem::remove(ui_screenshot_ui_preview, ignored);
        };
        const auto arm_ui_screenshot = [&] {
            if (ui_screenshot_stage != UiScreenshotStage::Idle) {
                core::log(core::LogLevel::Warning,
                    "A UI screenshot is already in progress");
                return;
            }
            const auto timestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            ui_screenshot_output = std::filesystem::current_path() / "out" /
                "screenshots" / std::format("metroplex_ui_{}.png", timestamp);
            ui_screenshot_ready_frames = 0U;
            ui_screenshot_armed_at = std::chrono::steady_clock::now();
            ui_screenshot_scene_wait_completed = false;
            ui_screenshot_stage = UiScreenshotStage::AwaitingUi;
            core::log_format(core::LogLevel::Info,
                "UI screenshot armed for {}", ui_screenshot_output.string());
        };
        bool city_startup_road_focus_checked = false;
        bool web_world_hover = true;
        bool rml_world_hover = true;
        const auto web_world_input_blocked = [&] {
            return web_modal_input_capture || web_text_input_capture ||
                web_pointer_input_capture;
        };
        const auto cancel_native_world_input = [&] {
            for (std::uint16_t key = 0U; key < 256U; ++key) {
                window.inject_key(static_cast<std::uint8_t>(key), false);
                (void)window.consume_key(static_cast<std::uint8_t>(key));
            }
            for (std::uint8_t button = 0U; button < 3U; ++button)
                window.inject_mouse_cancel(button, window.mouse_x(), window.mouse_y());
            (void)window.consume_left_click();
            (void)window.consume_right_click();
            std::int32_t ignored_x = 0;
            std::int32_t ignored_y = 0;
            (void)window.consume_middle_drag(ignored_x, ignored_y);
            (void)window.consume_right_drag(ignored_x, ignored_y);
            (void)window.consume_mouse_wheel();
            camera_velocity_x = 0.0;
            camera_velocity_z = 0.0;
        };
        const auto process_web_ui_messages = [&] {
            while (auto queued = web_ui_messages.pop()) {
                const auto message = std::move(*queued);
                const auto type = message.string("type");
                if (!type) continue;
                if (*type == "ready") {
                    web_world_hover=true;
                    rml_world_hover=true;
#if defined(METROPLEX_RMLUI_CONSTRUCTION_AVAILABLE)
                    if(rml_construction) {
                        rml_construction_style_ready=false;
                        (void)web_ui.post_json("{\"type\":\"retainedConstruction\",\"action\":\"enable\",\"enabled\":true}");
                    }
#endif
                    web_construction_catalog_sent=0;
                    web_save_catalog_revision_sent=0;
                    ++web_snapshot_bridge_generation;
                    if (native_glass_surfaces_enabled || native_glass_toolbar_opt_in || native_glass_benchmark || native_glass_ui_capture) {
                        ++native_glass_epoch; native_glass_dom_serial = 0U; native_glass_nonce = 0U; native_glass_highest_begin_nonce=0U;
                        native_glass_toolbar = {};
                        native_glass_toolbar.serial = ++native_glass_render_sequence;
                        if(native_glass_surfaces_enabled) native_glass_reset_surfaces();
                    else renderer.set_native_glass_toolbar(native_glass_toolbar);
                        native_glass_received_at = std::chrono::steady_clock::time_point::min();
                        native_glass_config_at = std::chrono::steady_clock::time_point::min();
                    }
                    last_web_hud_hidden.reset();
                    core::log(core::LogLevel::Info, "Web UI bridge ready");
                    continue;
                }
                // Ownership notifications must survive loading: otherwise the
                // modal/pointer release is dropped and stays cached in JS until Esc.
                if (*type == "uiInputCapture") {
                    web_modal_input_capture = message.boolean("modal").value_or(false);
                    web_text_input_capture = message.boolean("text").value_or(false);
                    web_pointer_input_capture = message.boolean("pointer").value_or(false);
                    if (web_world_input_blocked()) cancel_native_world_input();
                    continue;
                }
                if (*type == "worldHover") {
                    web_world_hover=message.boolean("active").value_or(false);
                    continue;
                }
                if (*type == "hudReady") {
                    continue;
                }
                // Gameplay commands remain blocked until the scene is resident.
                if (startup_loading_active) continue;
                if (*type == "nativeGlassBegin" || *type == "nativeGlassSurface" || *type == "nativeGlassCommit") {
                    if (!native_glass_surfaces_enabled || !web_ui.ready() || !web_ui.visible()) continue;
                    // The host has already canonicalized the strict flat schema.
                    // No JSON array/string can masquerade as a primitive field.
                    const auto n=[&](std::string_view key){return message.number(key).value_or(-1.0);};
                    const auto id=[&](std::string_view key){return static_cast<std::uint64_t>(n(key));};
                    const auto now=std::chrono::steady_clock::now();
                    if (*type == "nativeGlassBegin") {
                        if (id("epoch")!=native_glass_epoch || id("nonce")<=native_glass_highest_begin_nonce ||
                            id("serial")<native_glass_dom_serial) continue;
                        native_glass_highest_begin_nonce=id("nonce");
                        native_glass_pending={};
                        const double sx=static_cast<double>(window.width())/n("viewportWidth");
                        const double sy=static_cast<double>(window.height())/n("viewportHeight");
                        const double dpi=static_cast<double>(GetDpiForWindow(window.native_handle()))/96.0;
                        if (!std::isfinite(sx) || !std::isfinite(sy) || window.width()==0 || window.height()==0 ||
                            std::abs(sx-sy)>.025 || std::abs(sx-n("dpr"))>.05 || std::abs(sx-dpi)>.05) continue;
                        native_glass_pending.active=true; native_glass_pending.began=now;
                        native_glass_pending.epoch=id("epoch"); native_glass_pending.nonce=id("nonce");
                        native_glass_pending.dom_serial=id("serial");
                        native_glass_pending.sx=sx; native_glass_pending.sy=sy;
                        native_glass_pending.css_width=n("viewportWidth"); native_glass_pending.css_height=n("viewportHeight");
                        native_glass_pending.snapshot.count=static_cast<std::uint32_t>(n("count"));
                        native_glass_pending.snapshot.viewport_width=window.width();
                        native_glass_pending.snapshot.viewport_height=window.height();
                        native_glass_pending.opacity=static_cast<float>(n("opacity"));
                        native_glass_pending.reduced_motion=message.boolean("reducedMotion").value_or(false);
                        native_glass_pending.high_contrast=message.boolean("highContrast").value_or(false);
                        native_glass_pending.reduce_transparency=message.boolean("reduceTransparency").value_or(false);
                        continue;
                    }
                    auto& pending=native_glass_pending;
                    if (!pending.active || pending.epoch!=id("epoch") || pending.nonce!=id("nonce") ||
                        pending.dom_serial!=id("serial") || now-pending.began>std::chrono::milliseconds{100} ||
                        pending.snapshot.viewport_width!=window.width() || pending.snapshot.viewport_height!=window.height()) {
                        pending.active=false; continue;
                    }
                    if (*type == "nativeGlassSurface") {
                        const auto index=static_cast<std::uint32_t>(n("index"));
                        if (index>=pending.snapshot.count || pending.seen[index] || n("zOrder")!=n("index") ||
                            n("x")+n("width")>pending.css_width+.01 || n("y")+n("height")>pending.css_height+.01) {
                            pending.active=false; continue;
                        }
                        graphics::dx12::NativeGlassSurface surface{};
                        surface.enabled=true; surface.id=id("id"); surface.parent_id=id("parentId");
                        surface.z_order=static_cast<std::int32_t>(n("zOrder"));
                        surface.x=static_cast<float>(n("x")*pending.sx); surface.y=static_cast<float>(n("y")*pending.sy);
                        surface.width=static_cast<float>(n("width")*pending.sx); surface.height=static_cast<float>(n("height")*pending.sy);
                        surface.radius=static_cast<float>(n("radius")*std::min(pending.sx,pending.sy));
                        surface.clip_left=static_cast<float>(n("clipLeft")*pending.sx); surface.clip_top=static_cast<float>(n("clipTop")*pending.sy);
                        surface.clip_right=static_cast<float>(n("clipRight")*pending.sx); surface.clip_bottom=static_cast<float>(n("clipBottom")*pending.sy);
                        surface.viewport_width=window.width(); surface.viewport_height=window.height();
                        surface.hover=message.boolean("hovered").value_or(false)?1.F:0.F;
                        surface.pressed=message.boolean("pressed").value_or(false)?1.F:0.F;
                        surface.opacity=pending.opacity; surface.reduced_motion=pending.reduced_motion;
                        surface.high_contrast=pending.high_contrast; surface.reduce_transparency=pending.reduce_transparency;
                        for(std::uint32_t i=0;i<pending.snapshot.count;++i) if(pending.seen[i]) {
                            const auto& old=pending.snapshot.surfaces[i];
                            if(old.id==surface.id || (old.x<surface.x+surface.width && surface.x<old.x+old.width &&
                                old.y<surface.y+surface.height && surface.y<old.y+old.height)) pending.active=false;
                        }
                        if(!pending.active) continue;
                        pending.snapshot.surfaces[index]=surface; pending.seen[index]=true;
                        continue;
                    }
                    pending.active=false;
                    if(n("count")!=static_cast<double>(pending.snapshot.count) ||
                        !std::all_of(pending.seen.begin(),pending.seen.begin()+pending.snapshot.count,[](bool b){return b;})) continue;
                    const auto signature=native_glass_snapshot_json(pending.snapshot,false);
                    // A reused DOM serial cannot replace geometry/options. A
                    // late/replayed/partial transaction never refreshes native TTL.
                    if(pending.dom_serial==native_glass_dom_serial && signature!=native_glass_snapshot_signature) continue;
                    pending.snapshot.serial=native_glass_snapshot.serial;
                    if(pending.dom_serial!=native_glass_dom_serial) pending.snapshot.serial=++native_glass_render_sequence;
                    for(std::uint32_t i=0;i<pending.snapshot.count;++i) pending.snapshot.surfaces[i].serial=pending.snapshot.serial;
                    native_glass_snapshot=pending.snapshot; native_glass_snapshot_signature=signature;
                    native_glass_dom_serial=pending.dom_serial; native_glass_nonce=pending.nonce;
                    native_glass_received_at=now;
                    // The v1 field is a representative for old diagnostics only;
                    // multi-region acceptance always uses the complete proof.
                    native_glass_toolbar={}; native_glass_toolbar.serial=native_glass_snapshot.serial;
                    native_glass_toolbar.viewport_width=window.width(); native_glass_toolbar.viewport_height=window.height();
                    if(native_glass_snapshot.count) native_glass_toolbar=native_glass_snapshot.surfaces[0];
                    renderer.set_native_glass_surfaces(native_glass_snapshot);
                    continue;
                }
                if (*type == "nativeGlassToolbar") {
                    if (!native_glass_legacy_only || (!native_glass_toolbar_opt_in && !native_glass_benchmark)) continue;
                    const auto fail_closed = [&] {
                        native_glass_toolbar.enabled = false;
                        if(native_glass_surfaces_enabled) native_glass_reset_surfaces();
                    else renderer.set_native_glass_toolbar(native_glass_toolbar);
                        native_glass_received_at = std::chrono::steady_clock::time_point::min();
                    };
                    constexpr std::array<std::string_view, 15> keys{
                        "x", "y", "width", "height", "radius", "clipLeft", "clipTop",
                        "clipRight", "clipBottom", "viewportWidth", "viewportHeight", "dpr", "serial", "epoch", "nonce"};
                    std::array<double, keys.size()> values{};
                    // The ingress validator already enforces the 2048-byte glass limit.
                    bool valid = web_ui.ready() && web_ui.visible() &&
                        message.number("version").value_or(0.0) == 1.0;
                    for (std::size_t index = 0U; index < keys.size(); ++index) {
                        const auto value = message.number(keys[index]);
                        valid = valid && value.has_value() && std::isfinite(value.value_or(0.0));
                        values[index] = value.value_or(0.0);
                    }
                    const auto visible = message.boolean("visible");
                    const auto hovered = message.boolean("hovered");
                    const auto pressed = message.boolean("pressed");
                    valid = valid && visible.has_value() && hovered.has_value() && pressed.has_value() &&
                        values[9] >= 1.0 && values[9] <= 16384.0 &&
                        values[10] >= 1.0 && values[10] <= 16384.0 &&
                        values[11] >= .5 && values[11] <= 4.0 &&
                        values[12] >= 1.0 && values[12] <= 4294967295.0 &&
                        std::floor(values[12]) == values[12] &&
                        values[12] >= static_cast<double>(native_glass_dom_serial) &&
                        values[13] == static_cast<double>(native_glass_epoch) &&
                        values[14] >= 1.0 && values[14] <= 4294967295.0 &&
                        std::floor(values[14]) == values[14];
                    if (!valid || window.width() == 0U || window.height() == 0U) {
                        fail_closed(); continue;
                    }
                    if (values[14] <= static_cast<double>(native_glass_nonce)) continue;
                    const double sx = static_cast<double>(window.width()) / values[9];
                    const double sy = static_cast<double>(window.height()) / values[10];
                    const double dpi_scale = static_cast<double>(GetDpiForWindow(window.native_handle())) / 96.0;
                    valid = std::isfinite(sx) && std::isfinite(sy) &&
                        std::abs(sx - sy) <= .025 && std::abs(sx - values[11]) <= .05 &&
                        dpi_scale >= .5 && dpi_scale <= 4.0 && std::abs(sx - dpi_scale) <= .05;
                    const bool glass = message.string("theme").value_or("") == "glass";
                    if (visible.value_or(false) && glass) {
                        valid = valid && values[0] >= 0.0 && values[1] >= 0.0 &&
                            values[2] > 0.0 && values[3] > 0.0 &&
                            values[0] + values[2] <= values[9] + .01 &&
                            values[1] + values[3] <= values[10] + .01 &&
                            values[4] >= 0.0 && values[4] <= std::min(values[2], values[3]) * .5 + .01 &&
                            values[5] >= 0.0 && values[6] >= 0.0 &&
                            values[7] <= values[9] && values[8] <= values[10] &&
                            values[5] < values[7] && values[6] < values[8] &&
                            values[5] < values[0] + values[2] && values[7] > values[0] &&
                            values[6] < values[1] + values[3] && values[8] > values[1];
                    }
                    if (!valid) { fail_closed(); continue; }
                    graphics::dx12::NativeGlassToolbar next{};
                    next.enabled = glass && visible.value_or(false);
                    next.serial = native_glass_toolbar.serial;
                    if (values[12] != static_cast<double>(native_glass_dom_serial) ||
                        next.enabled != native_glass_toolbar.enabled)
                        next.serial = ++native_glass_render_sequence;
                    native_glass_dom_serial = static_cast<std::uint64_t>(values[12]);
                    native_glass_nonce = static_cast<std::uint64_t>(values[14]);
                    next.viewport_width = window.width(); next.viewport_height = window.height();
                    if (next.enabled) {
                        next.x = static_cast<float>(values[0] * sx); next.y = static_cast<float>(values[1] * sy);
                        next.width = static_cast<float>(values[2] * sx); next.height = static_cast<float>(values[3] * sy);
                        next.radius = static_cast<float>(values[4] * std::min(sx, sy));
                        next.clip_left = static_cast<float>(values[5] * sx); next.clip_top = static_cast<float>(values[6] * sy);
                        next.clip_right = static_cast<float>(values[7] * sx); next.clip_bottom = static_cast<float>(values[8] * sy);
                        next.hover = hovered.value_or(false) ? 1.F : 0.F;
                        next.pressed = pressed.value_or(false) ? 1.F : 0.F;
                    }
                    native_glass_toolbar = next;
                    native_glass_received_at = std::chrono::steady_clock::now();
                    renderer.set_native_glass_toolbar(next);
                    continue;
                }
#if defined(METROPLEX_RMLUI_CONSTRUCTION_AVAILABLE)
                if(*type=="retainedConstruction") {
                    if(rml_construction) {
                        const auto action=message.string("action").value_or("");
                        if(action=="escape") (void)rml_construction->escape();
                        else if(action=="style") {
                            const double vw=message.number("viewportWidth").value_or(window.width());
                            const double vh=message.number("viewportHeight").value_or(window.height());
                            rml_construction_style.scale=static_cast<float>(std::clamp(message.number("scale").value_or(1)*window.width()/std::max(1.0,vw),.5,2.5));
                            rml_construction_style.bottom=static_cast<float>(message.number("bottom").value_or(235)*window.height()/std::max(1.0,vh));
                            rml_construction_style.opacity=static_cast<float>(message.number("opacity").value_or(.35));
                            rml_construction_style.glass=native_glass_surfaces_enabled && message.boolean("glass").value_or(true);
                            rml_construction_style.reduced_motion=message.boolean("reducedMotion").value_or(false);
                            rml_construction_style.high_contrast=message.boolean("highContrast").value_or(false);
                            rml_construction_style.reduce_transparency=message.boolean("reduceTransparency").value_or(false);
                            rml_construction_style.feature_open=message.boolean("featureOpen").value_or(false);
                            rml_construction->set_style(rml_construction_style);
                            rml_construction_style_ready=true;
                        }
                    }
                    continue;
                }
#endif
                if (*type == "uiLocale") {
                    const auto language = message.string("language").value_or("");
                    if (!ui::is_supported_language(language)) continue;
                    auto updated_settings = shipping_settings;
                    updated_settings.language = language;
                    std::string save_error;
                    if (shipping::save_settings(runtime_paths.settings_path,
                            updated_settings, &save_error)) {
                        shipping_settings = std::move(updated_settings);
                    } else {
                        core::log_format(core::LogLevel::Warning,
                            "Language settings save failed: {}", save_error);
                        notification_feed.push(!ui::is_japanese_language(language) ?
                            "Unable to save language setting" :
                            "言語設定を保存できませんでした",
                            ui::NotificationSeverity::Warning, utility_tick);
                    }
                    continue;
                }
                if (*type == "constructionExerciseDiagnostic") {
                    core::log_format(core::LogLevel::Info,
                        "Construction UI click index={} found={} disabled={} feature={}",
                        static_cast<unsigned>(message.number("index").value_or(999.0)),
                        message.boolean("found").value_or(false),
                        message.boolean("disabled").value_or(false),
                        message.string("activeFeature").value_or(""));
                    continue;
                }
                if (*type == "renameBuilding") {
                    const auto selection = world_selection.current();
                    const auto id = message.number("id").value_or(0);
                    if (selection.kind == ui::SelectionKind::Building &&
                        id == static_cast<double>(selection.id)) {
                        (void)parcel_buildings.rename({selection.id, selection.generation},
                            message.string("name").value_or(""));
                    }
                    continue;
                }
                if (*type == "clearSelection") {
                    train_selection.clear();
                    world_selection.clear();
                    player_ui.selected_entity.reset();
                    selected.reset();
                    road_cache.set_selected({});
                    page_upload_required = true;
                    continue;
                }

                if (*type == "terrainVisualization") {
                    const auto mode=message.string("mode").value_or("None");
                    terrain_visualization_mode=mode=="Contours"?graphics::TerrainVisualizationMode::Contours:
                        mode=="Heatmap"?graphics::TerrainVisualizationMode::Heatmap:graphics::TerrainVisualizationMode::None;
                    renderer.set_terrain_visualization(terrain_visualization_mode);
                    continue;
                }
                if (*type == "setThemeColors") {
                    const auto fill=graphics::parse_theme_color(message.string("themeColor").value_or(""));
                    const auto accent=graphics::parse_theme_color(message.string("themeAccentColor").value_or(""));
                    if (fill && accent) {
                        theme_color=*fill;
                        theme_accent_color=*accent;
                        preview_upload_required=true;
                    }
                    continue;
                }
                if (*type == "newWorldPreset") {
                    if(player_ui.screen!=ui::UiScreen::NewGameSetup || new_world_creation.creating())continue;
                    if(!select_pending_terrain_preset(message.string("presetId").value_or("")))
                        new_world_creation.reject({},app::new_world::Error::InvalidPreset,"Select a valid map");
                    continue;
                }
                if (*type == "newWorldCreate") {
                    create_new_world({message.string("requestId").value_or(""),
                        message.string("cityName").value_or(""),message.string("presetId").value_or(""),
                        message.string("difficulty").value_or(""),message.string("startPreset").value_or(""),
                        message.boolean("tutorialEnabled"),
                        message.boolean("infiniteFunds").value_or(false),message.boolean("unlockAll").value_or(false),
                        message.string("mapContent").value_or("Connections")});
                    continue;
                }
                if (*type == "newGameDifficulty") {
                    const auto value = message.string("value").value_or("Normal");
                    pending_game_difficulty = value == "Easy" ? game::Difficulty::Easy :
                        value == "Hard" ? game::Difficulty::Hard : game::Difficulty::Normal;
                    continue;
                }
                if (*type == "newGamePreset") {
                    pending_rail_ready_start =
                        message.string("value").value_or("Empty") == "RailReady";
                    continue;
                }
                if (*type == "disaster") {
                    if (!game_active) continue;
                    const auto action = message.string("action").value_or("");
                    if (action == "meltdown") {
                        const auto id = message.number("generatorId").value_or(0.0);
                        const bool valid_id = std::isfinite(id) && id >= 1.0 && id <= 9'007'199'254'740'991.0 && std::floor(id) == id;
                        const bool triggered = valid_id && disasters.trigger_meltdown(static_cast<std::uint64_t>(id),
                            message.number("severity").value_or(0.5), utility_tick, power_network);
                        disaster_status = triggered ?
                            "原子炉事故が発生しました。発電停止・周辺被害・6か月間の放射能汚染が発生します。" :
                            "稼働中の原子力発電所を選んでください。停止・故障・事故中の原子炉は対象にできません。";
                        if (triggered) {
                            infrastructure_undo.clear(); infrastructure_redo.clear();
                            (void)power_loop.update(utility_tick, true);
                            refresh_epidemic_healthcare_pressure();
                            (void)visual_civic.update(utility_tick);
                            construction_recheck = true;
                            notification_feed.push(disaster_status, ui::NotificationSeverity::Critical, utility_tick);
                        }
                    } else if (action == "trigger") {
                        const auto kind = static_cast<simulation::DisasterKind>(message.number("kind").value_or(0));
                        const bool triggered = disasters.trigger(kind, camera.center_x, camera.center_y,
                            message.number("radius").value_or(250.0),
                            message.number("severity").value_or(0.5), utility_tick, &terrain_heightfield);
                        disaster_status = triggered ? "災害が発生しました。時間を進めると被害が進行します。" :
                            "発生条件を満たしません。津波は水域に近い地点を選んでください。";
                    } else {
                        const std::size_t index = action == "repairRoads" ? 0 : action == "resumeRail" ? 1 : action == "repairPower" ? 2 : 3;
                        if (index == 2 && std::none_of(power_network.generators().begin(), power_network.generators().end(),
                            [&](const auto& generator) {
                                if (disasters.power_repair_blocked(generator.id)) return false;
                                return generator.failed || generator.condition < 1.0 ||
                                    std::any_of(disasters.disabled_generators().begin(), disasters.disabled_generators().end(),
                                        [&](const auto& outage) { return outage.id == generator.id; });
                            })) {
                            disaster_status = "復旧可能な発電所がありません。放射能汚染中の原子炉は汚染終了後に復旧できます。";
                            continue;
                        }
                        const auto cost = disaster_repair_costs()[index];
                        if (!record_construction_expense("災害復旧", cost, true)) {
                            disaster_status = "復旧に必要な資金が不足しています。";
                            continue;
                        }
                        if (index == 0) {
                            const auto closures = disasters.capture_persistent_state().closed_roads;
                            for (const auto& closure : closures) (void)disasters.repair_road(closure.id, road_source);
                            schedule_routing_rebuild();
                        } else if (index == 1) {
                            const auto stops = disasters.capture_persistent_state().stopped_services;
                            for (const auto& stop : stops) (void)disasters.resume_rail(stop.id, rail_network);
                        } else if (index == 2) {
                            const auto outages = disasters.capture_persistent_state().disabled_generators;
                            for (const auto& outage : outages) (void)disasters.repair_power(outage.id, power_network);
                            std::vector<std::uint64_t> generator_ids;
                            for (const auto& generator : power_network.generators())
                                if (!disasters.power_repair_blocked(generator.id) &&
                                    (generator.failed || generator.condition < 1)) generator_ids.push_back(generator.id);
                            for (const auto id : generator_ids) (void)power_network.repair_generator(id);
                            infrastructure_undo.clear(); infrastructure_redo.clear();
                            (void)power_loop.update(utility_tick, true);
                        } else {
                            const auto rubble = disasters.capture_persistent_state().rubble;
                            for (const auto ref : rubble) (void)disasters.clear_rubble(ref, parcel_buildings);
                            disaster_presentation.reset();
                        }
                        construction_recheck = true; building_upload_required = true;
                        (void)refresh_utility_coverage();
                        const bool contaminated = index == 2 && std::any_of(disasters.events().begin(), disasters.events().end(),
                            [](const auto& event) { return event.kind == simulation::DisasterKind::NuclearMeltdown; });
                        disaster_status = contaminated ? "復旧可能な発電所を復旧しました。汚染中の原子炉は停止を継続します。" :
                            "復旧費を計上し、復旧を反映しました。";
                    }
                    continue;
                }
                if (*type == "buildingPlacement") {
                    const auto selection = world_selection.current();
                    if (selection.kind == ui::SelectionKind::Building &&
                        message.number("id").value_or(0) == static_cast<double>(selection.id) &&
                        message.number("generation").value_or(-1) == static_cast<double>(selection.generation) &&
                        std::as_const(parcel_buildings).find(building::BuildingReference{selection.id, selection.generation}) &&
                        parcel_buildings.set_asset_placement(selection.id,
                            static_cast<float>(message.number("x").value_or(0)),
                            static_cast<float>(message.number("z").value_or(0)))) {
                        construction_recheck = true;
                        page_upload_required = true;
                        building_upload_required = true;
                        building_pick_revision.reset();
                    }
                    visual_inspector_request_id = std::max(visual_inspector_request_id,
                        static_cast<std::uint64_t>(message.number("requestId").value_or(0)));
                    continue;
                }
                if (*type == "buildingSurface") {
                    const auto selection = world_selection.current();
                    if (selection.kind == ui::SelectionKind::Building &&
                        message.number("id").value_or(0) == static_cast<double>(selection.id) &&
                        message.number("generation").value_or(-1) == static_cast<double>(selection.generation) &&
                        std::as_const(parcel_buildings).find(building::BuildingReference{selection.id, selection.generation}) &&
                        parcel_buildings.set_parcel_surface(selection.id, static_cast<building::ParcelSurfaceOverride>(
                            static_cast<unsigned>(message.number("surface").value_or(0))))) {
                        construction_recheck = true;
                        page_upload_required = true;
                        building_upload_required = true;
                    }
                    visual_inspector_request_id = std::max(visual_inspector_request_id,
                        static_cast<std::uint64_t>(message.number("requestId").value_or(0)));
                    continue;
                }
                if (*type == "musicPlayer") {
                    const auto action = message.string("action").value_or("");
                    if (action == "select")
                        (void)music_player.select(static_cast<std::size_t>(message.number("track").value_or(0.0)));
                    else if (action == "next") (void)music_player.next(1);
                    else if (action == "previous") (void)music_player.next(-1);
                    else if (action == "pause") audio_system.set_music_paused(true);
                    else if (action == "resume") audio_system.set_music_paused(false);
                    else if (action == "automatic") {
                        music_player.automatic();
                        (void)audio_system.transition_music(audio_director.state());
                    }
                    shipping_settings.music_automatic = music_player.is_automatic();
                    shipping_settings.music_paused = audio_system.music_paused();
                    shipping_settings.music_track = static_cast<std::uint32_t>(audio_system.diagnostics().music_state);
                    std::string music_settings_error;
                    if (!shipping::save_settings(runtime_paths.settings_path, shipping_settings, &music_settings_error))
                        core::log_format(core::LogLevel::Warning, "Music settings save failed: {}", music_settings_error);
                    continue;
                }
                if (*type == "audioSettings") {
                    const auto channel = message.string("channel").value_or("");
                    const auto value = static_cast<float>(std::clamp(
                        message.number("value").value_or(1.0), 0.0, 1.0));
                    if (channel == "master") shipping_settings.master_volume = value;
                    else if (channel == "effects") {
                        shipping_settings.effects_volume = value;
                        shipping_settings.ui_volume = value;
                    }
                    else if (channel == "ambient") shipping_settings.ambient_volume = value;
                    else if (channel == "music") shipping_settings.music_volume = value;
                    else continue;
                    audio_system.set_settings({shipping_settings.master_volume,
                        shipping_settings.ui_volume, shipping_settings.effects_volume,
                        shipping_settings.ambient_volume, shipping_settings.music_volume,
                        shipping_settings.muted});
                    continue;
                }
                if (*type == "cameraDistanceLimit") {
                    auto updated = shipping_settings;
                    updated.camera_distance_limit = message.boolean("enabled").value_or(true);
                    std::string error;
                    if (shipping::save_settings(runtime_paths.settings_path, updated, &error))
                        shipping_settings = std::move(updated);
                    else notification_feed.push("Camera setting was not saved: " + error,
                        ui::NotificationSeverity::Warning, utility_tick);
                    continue;
                }
                if (*type == "displaySettings") {
                    const auto rate=message.number("frameRate").value_or(60.0);
                    if (std::isfinite(rate) && std::floor(rate)==rate && rate>=30.0 && rate<=240.0)
                        shipping_settings.frame_rate_limit=static_cast<std::uint32_t>(rate);
                    continue;
                }
                if (*type == "screenshot") {
                    arm_ui_screenshot();
                    continue;
                }
#include "engine/app/city_systems_commands.inc"
                if (*type == "areaTool") {
                    const auto action = message.string("action").value_or("");
                    if (action == "select") {
                        const auto mode = message.string("mode").value_or("Parking");
                        clear_player_views();
                        area_tool.active = true;
                        area_tool.remove = mode == "Remove";
                        area_tool.kind = mode == "Waste" ? land_use::AreaKind::Waste : land_use::AreaKind::Parking;
                        player_ui.screen = ui::UiScreen::City;
                        player_ui.tool = ui::PlayerTool::Select;
                        player_ui.active_option = ui::UiControlId::CaptureOnly;
                        player_ui.context_panel_open = false;
                    } else if (action == "close") {
                        area_tool.active = false; area_tool.points.clear(); area_tool.status.clear();
                    } else if (area_tool.active) {
                        if (action == "finish" && !area_tool.remove) (void)finish_area();
                        else if (action == "undo") {
                            if (!area_tool.points.empty()) area_tool.points.pop_back();
                            area_tool.status.clear();
                        } else if (action == "cancel") {
                            area_tool.points.clear(); area_tool.status.clear();
                        } else if (action == "snap") area_tool.snap_enabled = message.boolean("enabled").value_or(true);
                    }
                    preview_upload_required = true;
                    last_ui_build_time = std::chrono::steady_clock::time_point::min();
                    continue;
                }
                if (*type == "financeTax") {
                    const auto category_index = static_cast<std::size_t>(std::clamp(
                        message.number("category").value_or(0.0), 0.0, 3.0));
                    constexpr std::array categories{
                        finance::RevenueCategory::ResidentialProperty,
                        finance::RevenueCategory::CommercialProperty,
                        finance::RevenueCategory::IndustrialProperty,
                        finance::RevenueCategory::OfficeProperty};
                    const auto rate = std::clamp(
                        message.number("rate").value_or(0.0), 0.0, 0.20);
                    player_commands.enqueue(ui::SetTaxRateCommand{categories[category_index], rate});
                    continue;
                }
                if (*type == "financeFunding") {
                    const auto service_index = static_cast<std::size_t>(std::clamp(
                        message.number("service").value_or(0.0), 0.0, 3.0));
                    constexpr std::array services{
                        civic::CivicServiceType::Fire, civic::CivicServiceType::Police,
                        civic::CivicServiceType::Healthcare, civic::CivicServiceType::Education};
                    const auto funding = std::clamp(
                        message.number("funding").value_or(1.0), 0.0, 2.0);
                    player_commands.enqueue(ui::SetFundingCommand{services[service_index], funding});
                    continue;
                }
                if (*type == "financeDebt") {
                    const auto action = message.string("action").value_or("");
                    const auto amount = message.number("amount");
                    const auto term_value = message.number("termYears");
                    const auto bond_value = message.number("bondId");
                    const auto valid_term = term_value && std::isfinite(*term_value) &&
                        (*term_value == 5.0 || *term_value == 10.0 || *term_value == 20.0);
                    const auto valid_bond = bond_value && std::isfinite(*bond_value) &&
                        *bond_value >= 1.0 && *bond_value <= 9'007'199'254'740'991.0 &&
                        std::floor(*bond_value) == *bond_value;
                    if (action == "restructure") {
                        const auto haircut = message.number("haircut").value_or(0.0);
                        const auto years = static_cast<std::uint32_t>(term_value.value_or(5.0));
                        const bool changed = visual_finance.restructure_debt(haircut, years, 0.0);
                        finance_debt_status_action = action;
                        finance_debt_status_code = changed ? "restructured" : "unchanged";
                        ++finance_debt_status_revision;
                    } else if (action == "issue" && amount && std::isfinite(*amount) && *amount > 0.0 && valid_term) {
                        player_commands.enqueue(ui::IssueMunicipalBondCommand{
                            *amount, static_cast<std::uint32_t>(*term_value)});
                    } else if (action == "redeem" && valid_bond &&
                        amount && std::isfinite(*amount) && *amount > 0.0) {
                        player_commands.enqueue(ui::RedeemMunicipalBondCommand{
                            static_cast<std::uint64_t>(*bond_value), *amount});
                    } else if (action == "refinance" && valid_bond && valid_term) {
                        player_commands.enqueue(ui::RefinanceMunicipalBondCommand{
                            static_cast<std::uint64_t>(*bond_value),
                            static_cast<std::uint32_t>(*term_value)});
                    } else {
                        finance_debt_status_action = action;
                        finance_debt_status_code = "invalid";
                        ++finance_debt_status_revision;
                    }
                    continue;
                }
                if (*type == "toggleUi") {
                    // Use the same one-shot path as the native F2 key.
                    window.inject_key(VK_F2, true);
                    window.inject_key(VK_F2, false);
                    continue;
                }
                if (*type == "zoneAuto") {
                    const auto preset = message.string("preset").value_or("RCIO");
                    auto_zoning_mask = preset == "RC" ? 0x03U : preset == "RCO" ? 0x1bU : 0x1fU;
                    auto_zone_new_roads = message.boolean("roadside").value_or(false);
                    if (!message.boolean("activate").value_or(true)) continue;
                    // Entering zoning through a smart zone starts with the bucket,
                    // like the Zoning control; switching presets keeps the mode.
                    if (!zoning_mode) zoning_tool.set_mode(land_use::ZoningToolMode::Fill);
                    clear_player_views();
                    player_ui.screen = ui::UiScreen::City;
                    player_ui.category = ui::BuildCategory::Zoning;
                    player_ui.tool = ui::PlayerTool::Zoning;
                    zoning_mode = true; zoning_view = true; zoning_erase = false;
                    zoning_type = land_use::ZoningDesignationType::Auto;
                    preview_upload_required = true;
                    continue;
                }
                if (*type == "constructionFreeze") {
                    visual_finance.set_construction_frozen(message.boolean("frozen").value_or(false));
                    preview_upload_required = true;
                    continue;
                }
                if (*type == "zoneStyle") {
                    zoning_density = static_cast<std::int32_t>(std::clamp(
                        message.number("density").value_or(2.0), 0.0, 4.0));
                    preview_upload_required = true;
                    continue;
                }
                if (*type == "utilityFacility") {
                    const auto kind = message.string("kind").value_or("Power");
                    if (facility_preview_self_test)
                        core::log_format(core::LogLevel::Info, "Facility test native receipt: kind={}", kind);
                    clear_player_views();
                    utility_facility_mode = kind == "Water" ? ui::UtilityFacilityKind::WaterPlant :
                        kind == "WaterTowerSmall" ? ui::UtilityFacilityKind::WaterTowerSmall :
                        kind == "WaterTowerMedium" ? ui::UtilityFacilityKind::WaterTowerMedium :
                        kind == "WaterTowerLarge" ? ui::UtilityFacilityKind::WaterTowerLarge :
                        kind == "Sewage" ? ui::UtilityFacilityKind::SewagePlant :
                        kind == "SewagePlantCompact" ? ui::UtilityFacilityKind::SewagePlantCompact :
                        kind == "WaterIntakePump" ? ui::UtilityFacilityKind::WaterIntakePump :
                        kind == "WellPump" ? ui::UtilityFacilityKind::WellPump :
                        kind == "SewageOutfall" ? ui::UtilityFacilityKind::SewageOutfall :
                        kind == "SewageLiftStation" ? ui::UtilityFacilityKind::SewageLiftStation :
                        kind == "Landfill" ? ui::UtilityFacilityKind::Landfill :
                        kind == "WasteIncinerator" ? ui::UtilityFacilityKind::WasteIncinerator :
                        kind == "RecyclingCenter" ? ui::UtilityFacilityKind::RecyclingCenter :
                        kind == "PocketPark" ? ui::UtilityFacilityKind::PocketPark :
                        kind == "StationPlaza" ? ui::UtilityFacilityKind::StationPlaza :
                        kind == "DistrictPark" ? ui::UtilityFacilityKind::DistrictPark :
                        kind == "DisasterPark" ? ui::UtilityFacilityKind::DisasterPark :
                        kind == "MegaSolar" ? ui::UtilityFacilityKind::MegaSolar :
                        kind == "WindTurbine" ? ui::UtilityFacilityKind::WindTurbine :
                        kind == "LargeWindTurbine" ? ui::UtilityFacilityKind::LargeWindTurbine :
                        kind == "NuclearPowerPlant" ? ui::UtilityFacilityKind::NuclearPowerPlant :
                        kind == "RadioMast" ? ui::UtilityFacilityKind::RadioMast :
                        kind == "TelecomTower" ? ui::UtilityFacilityKind::TelecomTower :
                        kind == "ServerFarm" ? ui::UtilityFacilityKind::ServerFarm :
                        ui::UtilityFacilityKind::OilPowerPlant;
                    utility_mode = water::water_facility(*utility_facility_mode) ? UtilityMode::Water :
                        water::sewage_facility(*utility_facility_mode) ? UtilityMode::Sewage : UtilityMode::Power;
                    const bool supply_facility = utility_facility_gameplay_spec(*utility_facility_mode).utility_network;
                    if (!supply_facility) utility_mode = UtilityMode::Road;
                    player_ui.screen = ui::UiScreen::City;
                    player_ui.category = ui::BuildCategory::Utilities;
                    player_ui.tool = ui::PlayerTool::Utility;
                    player_ui.active_option = kind == "WaterIntakePump" ? ui::UiControlId::UtilityWaterIntakePump :
                        kind == "WellPump" ? ui::UiControlId::UtilityWellPump :
                        kind == "SewageOutfall" ? ui::UiControlId::UtilitySewageOutfall :
                        kind == "SewageLiftStation" ? ui::UiControlId::UtilitySewageLiftStation :
                        utility_mode == UtilityMode::Water ? ui::UiControlId::UtilityWater :
                        utility_mode == UtilityMode::Sewage ? ui::UiControlId::UtilitySewage : ui::UiControlId::UtilityPower;
                    player_ui.overlay = utility_overlay_for_mode(utility_mode);
                    player_ui.context_panel_open = true;
                    player_ui.data_panel_open = supply_facility;
                    preview_upload_required = true;
                    continue;
                }
                if (*type == "propSettings") {
                    const bool row=message.string("mode").value_or("Single")=="Row";
                    if (row!=prop_row_mode) prop_row_start.reset();
                    prop_row_mode=row;
                    prop_spacing=message.number("spacing").value_or(3.0);
                    prop_align_row=message.boolean("align").value_or(true);
                    preview_upload_required=true;
                    continue;
                }
                if (*type == "audioTest") {
                    audio_system.emit(audio::make_audio_event(audio::AudioEventType::UiConfirm, utility_tick));
                    notification_feed.push(audio_backend.ready() ?
                        "音声テスト：音が聞こえない場合は音量・ミュートとWindowsの出力先を確認してください" :
                        "音声出力を初期化できません。Windowsの出力先を確認して再起動してください",
                        ui::NotificationSeverity::Info, utility_tick);
                    continue;
                }
                if (*type == "utilityImport") {
                    if (road_distribution.enabled) {
                        const auto before = capture_infrastructure_history();
                        road_distribution.import_enabled = message.boolean("enabled").value_or(false);
                        (void)refresh_utility_coverage();
                        push_infrastructure_history(before);
                        preview_upload_required = true;
                    }
                    continue;
                }
                if (*type == "utilityReport") {
                    utility_report_open=message.boolean("enabled").value_or(false);
                    last_web_ui_snapshot=std::chrono::steady_clock::time_point::min();
                    continue;
                }
                if (*type == "focusUtility") {
                    const auto id=static_cast<std::uint64_t>(message.number("id").value_or(0));
                    const auto network=static_cast<unsigned>(message.number("network").value_or(0));
                    double x=0,z=0; bool found=false;
                    if(message.string("target").value_or("")=="district") {
                        for(const auto& district:road_distribution_layout.districts()) if(district.id==id && road_distribution.enabled) {
                            const auto target=ui::road_focus_target(road_source,id);
                            if(target){x=target->x;z=target->z;found=true;} break;
                        }
                    } else {
                        for(const auto& facility:utility_facility_placements) if(facility.id==id) {
                            x=facility.x;z=facility.z;found=true;break;
                        }
                    }
                    if(!found) { notification_feed.push("対象が変更されました。診断を更新してください",ui::NotificationSeverity::Info,utility_tick);continue; }
                    if(train_cab_view){camera=train_cab_return_camera;train_cab_view=false;train_cab_previous_pose.reset(); train_cab_identity.reset(); train_cab_previous_eye_pose.reset(); train_cab_current_eye_pose.reset();}
                    if(network<3)apply_ui_control(network==0?ui::UiControlId::DataPower:network==1?ui::UiControlId::DataWater:ui::UiControlId::DataSewage);
                    else apply_ui_control(ui::UiControlId::InspectTool);
                    camera.center_x=x;camera.center_y=z;camera.world_height=150;camera.pitch=1.05;
                    camera.target_height=terrain_heightfield.sample_render_height(x,z);
                    camera_velocity_x=camera_velocity_z=camera_zoom_velocity=0;
                    page_upload_required=preview_upload_required=true;
                    continue;
                }
                const auto photo_effects = app::dispatch_photo_command(message, {
                    photo_mode, train_cab_view, photo_autofocus, photo_cursor_uv,
                    photo_manual_depth, photo_sharp_range, photo_blur, photo_grade,
                    solar_clock.hour, forced_time_of_day, weather_state, camera,
                });
                if (photo_effects.handled) {
                    if (photo_effects.weather_changed) renderer.set_weather(weather_state);
                    if (photo_effects.camera_changed) {
                        graphics::sanitize_camera(camera, 2.0, camera_maximum_world_height());
                        camera_velocity_x = camera_velocity_z = camera_zoom_velocity = 0.0;
                        player_ui.overview_active = false;
                        page_upload_required = preview_upload_required = true;
                    }
                    continue;
                }
                if (*type == "directConstruction") {
                    const auto key = message.string("id").value_or("");
                    const auto spec = building::find_direct_building(growable_building_catalog, key);
                    const auto quote = message.number("price").value_or(-1.0);
                    clear_player_views();
                    if (!game_active || !spec || !std::isfinite(quote) ||
                        std::abs(quote - scaled_construction_cost(spec->base_cost)) > 1e-6) {
                        notification_feed.push("建物または価格が更新されました。再選択してください", ui::NotificationSeverity::Warning, utility_tick);
                        continue;
                    }
                    const auto* document = growable_building_catalog.resolve(spec->revision);
                    const auto visual_seed=parcel_buildings.direct_building_variation_seed(spec->revision);
                    std::optional<assets::ResolvedAssetAppearance> appearance;
                    if(document && spec->photo_palette_variation)
                        appearance=assets::resolve_asset_appearance(*document,visual_seed);
                    const auto* preview_document=appearance ? &appearance->document : document;
                    std::string error;
                    if (!preview_document || !graphics::build_asset_preview_mesh(runtime_paths.asset_root,
                        *preview_document, direct_building_ghost, &error)) {
                        notification_feed.push("建物モデルを読み込めません", ui::NotificationSeverity::Warning, utility_tick);
                        continue;
                    }
                    for (auto& vertex : direct_building_ghost.vertices) {
                        vertex.position[0] += spec->offset_x;
                        vertex.position[2] += spec->offset_z;
                    }
                    if (spec->completed_townhouse) {
                        building::ParcelRecord lot;
                        lot.footprint = {0,0,spec->width,spec->depth,0};
                        graphics::ParcelLifeDressingContext context;
                        context.building_mesh_present = true;
                        context.building_occupancy = building::fitted_building_occupancy_footprint(
                            lot.footprint,4.6,7.4,1,spec->offset_x,spec->offset_z);
                        // Same lot/household planner as normal close-view dressing.
                        // No unvalidated driveway or parked car is enabled.
                        graphics::append_townhouse_lot(direct_building_ghost,lot,context,0,spec->household_seed);
                    }
                    if (spec->completed_piloti) {
                        building::ParcelRecord lot; lot.footprint={0,0,spec->width,spec->depth,0};
                        graphics::ParcelLifeDressingContext context;
                        context.building_occupancy=lot.footprint;
                        direct_building_ghost.structural_values.resize(direct_building_ghost.vertices.size(),0);
                        graphics::piloti_lot::append(direct_building_ghost,lot,context,0,spec->household_seed);
                    }
                    if (spec->completed_photo_detached>=0) {
                        building::ParcelRecord lot; lot.footprint={0,0,spec->width,spec->depth,0};
                        graphics::ParcelLifeDressingContext context;
                        context.photo_detached_index=spec->completed_photo_detached;
                        context.photo_detached_house_height=0.F;
                        context.building_occupancy=lot.footprint;
                        direct_building_ghost.structural_values.resize(direct_building_ghost.vertices.size(),0);
                        graphics::photo_detached_lot::append(direct_building_ghost,lot,context,0,visual_seed);
                    }
                    direct_building_selection = key;
                    direct_building_visual_seed = visual_seed;
                    direct_building_palette_preview = spec->photo_palette_variation;
                    direct_building_quote = quote;
                    civic_preview_cost = spec->base_cost;
                    app::activate_direct_construction_tool(player_ui, civic_placement_mode,
                        civic_placement_rotation, preview_upload_required);
                    continue;
                }
                if (*type == "propTool") {
                    const auto kind = message.string("kind").value_or("");
                    clear_player_views();
                    prop_remove = kind == "Remove";
                    if (!prop_remove) prop_mode = kind == "Tree" ? world::PropKind::Tree :
                        kind == "Bench" ? world::PropKind::Bench :
                        kind == "RecyclingBins" ? world::PropKind::RecyclingBins :
                        kind == "FlowerBed" ? world::PropKind::FlowerBed :
                        kind == "Driftwood" ? world::PropKind::Driftwood :
                        kind == "SandFence" ? world::PropKind::SandFence :
                        kind == "BeachSign" ? world::PropKind::BeachSign :
                        kind == "Tetrapod" ? world::PropKind::Tetrapod :
                        kind == "FishingBoat" ? world::PropKind::FishingBoat :
                        kind == "Boardwalk" ? world::PropKind::Boardwalk : world::PropKind::VendingMachine;
                    player_ui.screen = ui::UiScreen::City;
                    player_ui.tool = ui::PlayerTool::Props;
                    player_ui.context_panel_open = false;
                    player_ui.data_panel_open = false;
                    continue;
                }
                if (*type == "zoningDepth") {
                    zoning_frontage_depth = std::clamp(
                        message.number("depth").value_or(10.0), 1.0, 12.0);
                    zoning_tool.set_frontage_depth(zoning_frontage_depth);
                    preview_upload_required = true;
                    continue;
                }
                if (*type == "railStationPlatformCars") {
                    rail_station_platform_cars = static_cast<unsigned>(message.number("cars")
                        .value_or(rail::island_concourse::default_cars));
                    preview_upload_required = true;
                    continue;
                }
                if (*type == "railTrackConfig") {
                    if (!game_session.is_unlocked(game::UnlockId::Rail)) continue;
                    // Explicitly choosing track leaves regional placement;
                    // merely opening its management page sends no rail command.
                    if (regional_transport_tool >= 0) clear_player_views();
                    const bool already_placing_track = player_ui.tool == ui::PlayerTool::Rail &&
                        (player_ui.active_option == ui::UiControlId::RailTrack ||
                         player_ui.active_option == ui::UiControlId::RailTrackSingle ||
                         player_ui.active_option == ui::UiControlId::RailTrackDouble ||
                         player_ui.active_option == ui::UiControlId::RailTrackElevated ||
                         player_ui.active_option == ui::UiControlId::RailTrackUnderground);
                    const bool already_placing_station = player_ui.tool == ui::PlayerTool::Rail &&
                        (player_ui.active_option == ui::UiControlId::RailStation ||
                         player_ui.active_option == ui::UiControlId::RailStationLocal ||
                         player_ui.active_option == ui::UiControlId::RailStationCentral || player_ui.active_option == ui::UiControlId::RailStationIsland ||
                         player_ui.active_option == ui::UiControlId::RailStationSurface ||
                         player_ui.active_option == ui::UiControlId::RailStationElevated ||
                         player_ui.active_option == ui::UiControlId::RailStationUnderground) &&
                        !message.number("height");
                    if (const auto tracks = message.number("tracks"))
                        rail_track_count = static_cast<unsigned>(std::lround(*tracks));
                    if (const auto elevation = message.string("elevation")) {
                        rail_target_height = *elevation == "Elevated" ? 6.0 :
                            *elevation == "Underground" ? -6.0 : 0.0;
                    }
                    if (const auto height = message.number("height"))
                        rail_target_height = std::clamp(*height, -12.0, 30.0);
                    rail_smooth_grade = true;
                    rail_selected_elevation = rail_target_height > 0.0 ? rail::RailElevationMode::Elevated :
                        rail_target_height < 0.0 ? rail::RailElevationMode::Underground : rail::RailElevationMode::Surface;
                    player_ui.screen = ui::UiScreen::City;
                    player_ui.category = ui::BuildCategory::Rail;
                    player_ui.tool = ui::PlayerTool::Rail;
                    if (!already_placing_station) player_ui.active_option = ui::UiControlId::RailTrack;
                    else if (player_ui.active_option != ui::UiControlId::RailStationLocal &&
                        player_ui.active_option != ui::UiControlId::RailStationCentral &&
                        player_ui.active_option != ui::UiControlId::RailStationIsland)
                        player_ui.active_option = rail_selected_elevation == rail::RailElevationMode::Underground ?
                            ui::UiControlId::RailStationUnderground : rail_selected_elevation == rail::RailElevationMode::Elevated ?
                                ui::UiControlId::RailStationElevated : ui::UiControlId::RailStationSurface;
                    player_ui.overlay = ui::OverlayKind::Rail;
                    player_ui.context_panel_open = true;
                    // Presets and signed height changes alter the pending end,
                    // never discard the selected start / curve control.
                    if (!already_placing_track) {
                        rail_pending_start.reset();
                        rail_pending_start_snap.reset();
                        rail_pending_control.reset();
                    }
                    preview_upload_required = true;
                    continue;
                }
                if (*type == "roadElevation") {
                    road_height_offset = std::clamp(
                        message.number("height").value_or(0.0), -12.0, 30.0);
                    preview_upload_required = true;
                    continue;
                }
                if (*type == "municipalLand") {
                    const building::ParcelReference ref{
                        static_cast<std::uint64_t>(message.number("id").value_or(0)),
                        static_cast<std::uint32_t>(message.number("generation").value_or(0))};
                    const auto* parcel = std::as_const(parcel_buildings).find(ref);
                    const auto action = message.string("action").value_or("");
                    const auto land_selection = world_selection.current();
                    bool accepted = false;
                    bool clear_site = parcel != nullptr;
                    if (parcel) {
                        clear_site = !footprint_intersects_surface_road(road_source, parcel->footprint) &&
                            !footprint_intersects_surface_rail(rail_network, parcel->footprint);
                        for (const auto& site : zoning_exclusion_footprints()) {
                            const building::ParcelFootprint occupied{
                                (site.minimum_x + site.maximum_x) * .5, (site.minimum_z + site.maximum_z) * .5,
                                site.maximum_x - site.minimum_x, site.maximum_z - site.minimum_z, site.rotation};
                            if (building::parcel_footprints_overlap(parcel->footprint, occupied)) { clear_site = false; break; }
                        }
                    }
                    if (clear_site && (action == "sell" || (land_selection.kind == ui::SelectionKind::Parcel &&
                        land_selection.id == ref.id && land_selection.generation == ref.generation))) {
                        const double price = visual_land_value.market_price_per_square_metre(parcel->chunk_index,
                            static_cast<land_use::LandValueUse>(parcel->land_use));
                        accepted = action == "purchase" ?
                            visual_finance.purchase_parcel(parcel_buildings, ref, price, utility_tick) :
                            visual_finance.sell_parcel(parcel_buildings, ref, price);
                    }
                    municipal_land_status = accepted ? (action == "purchase" ? "空地を取得しました" : "市有地を売却しました") :
                        "空地・所有権・資金の条件を確認してください";
                    if (accepted) construction_recheck = true;
                    continue;
                }
                if (*type == "infrastructurePlan") {
                    const auto action = message.string("action").value_or("");
                    if (action == "announce") {
                        visual_land_value.set_plan_chunk_world_size(zoning.config().chunk_world_size);
                        const auto kind = static_cast<land_use::InfrastructurePlanKind>(
                            static_cast<unsigned>(message.number("kind").value_or(0)));
                        const auto id = visual_land_value.announce_plan(kind, camera.center_x, camera.center_y,
                            message.number("radius").value_or(500), kind == land_use::InfrastructurePlanKind::Rail ? .18 : .10,
                            utility_tick);
                        infrastructure_plan_status = id ? "計画を発表しました" : "計画を発表できませんでした";
                    } else if (action == "cancel") {
                        const auto id = static_cast<std::uint64_t>(message.number("id").value_or(0));
                        infrastructure_plan_status = visual_land_value.cancel_plan(id, utility_tick) ?
                            "計画を中止しました" : "発表中の計画を選んでください";
                    }
                    continue;
                }
                if (*type == "visualTuning" || *type == "visualTuningReset" || *type == "visualTuningSave" || *type == "visualRenderPreset") {
                    bool accepted = true;
                    if (*type == "visualRenderPreset") {
                        const auto previous_quality = shipping_settings.graphics;
                        accepted = app::apply_visual_render_preset(
                            static_cast<unsigned>(message.number("purpose").value_or(0.0)),
                            shipping_settings, visual_tuning);
                        if (accepted) {
                            if (previous_quality != shipping_settings.graphics) {
                                apply_graphics_quality();
                                refresh_terrain_visual(camera.world_height, 0U);
                                terrain_upload_required = true;
                            }
                            visual_inspector_status = "プリセット適用済み・未保存";
                        }
                    } else if (*type == "visualTuning") {
                        // Editing a preset becomes an editable custom copy of
                        // its effective appearance, rather than a frozen override.
                        if (message.string("key").value_or("") != "renderPurpose" &&
                            visual_tuning.get(graphics::VisualTuningId::RenderPurpose) != 0.F) {
                            visual_tuning = graphics::visual_tuning_for_purpose(visual_tuning);
                            (void)visual_tuning.set("renderPurpose", 0.F);
                        }
                        accepted = visual_tuning.set(message.string("key").value_or(""),
                            static_cast<float>(message.number("value").value_or(0.0)));
                        if (accepted) visual_inspector_status = "適用済み・未保存";
                    } else if (*type == "visualTuningReset") {
                        visual_tuning = graphics::VisualTuningValues{};
                        visual_inspector_status = "初期値に戻しました・未保存";
                    } else {
                        std::string error;
                        const bool saved = app::save_visual_inspector(visual_inspector_path, visual_tuning, &error) &&
                            shipping::save_settings(runtime_paths.settings_path, shipping_settings, &error);
                        visual_inspector_status = saved ? "設定を保存しました" : "保存できませんでした: " + error;
                    }
                    if (accepted) {
                        if (apply_city_detail_tuning()) {
                            construction_recheck = true;
                            authored_building_revision_valid = false;
                            page_upload_required = building_upload_required = true;
                            prepare_published_building_details();
                            pending_building_detail.reset();
                            failed_building_detail_tiles.clear();
                            renderer.refresh_building_details();
                        }
                        ++visual_inspector_revision;
                        visual_inspector_request_id = std::max(visual_inspector_request_id,
                            static_cast<std::uint64_t>(message.number("requestId").value_or(0.0)));
                    }
                    continue;
                }
                if (*type == "roadHeightMode") {
                    const auto mode = message.string("mode").value_or("");
                    if (mode == "KeepEndpoints" || mode == "FollowTerrain") {
                        road_follow_terrain = mode == "FollowTerrain";
                        preview_upload_required = true;
                    }
                    continue;
                }
                if (*type == "roadGridSpacing") {
                    road_tool.set_grid_spacing(
                        message.number("spacing").value_or(32.0));
                    preview_upload_required = true;
                    continue;
                }
                if (*type == "terrainTool") {
                    const auto mode = message.string("mode").value_or("Raise");
                    clear_player_views();
                    terrain_tool_mode = mode == "Lower" ? TerrainToolMode::Lower :
                        mode == "Level" ? TerrainToolMode::Level :
                        mode == "Smooth" ? TerrainToolMode::Smooth :
                        mode == "Slope" ? TerrainToolMode::Slope : TerrainToolMode::Raise;
                    player_ui.screen = ui::UiScreen::City;
                    player_ui.tool = ui::PlayerTool::Select;
                    player_ui.context_panel_open = true;
                    terrain_slope_start.reset();
                    terrain_level_height.reset();
                    terrain_pointer_active = false;
                    preview_upload_required = true;
                    continue;
                }
                if (*type == "terrainSettings") {
                    terrain_brush_radius = std::clamp(
                        message.number("radius").value_or(terrain_brush_radius), 1.0, 64.0);
                    terrain_brush_strength = std::clamp(
                        message.number("strength").value_or(terrain_brush_strength), 0.05, 1.0);
                    const auto falloff = message.string("falloff").value_or("Smooth");
                    terrain_brush_falloff = falloff == "Constant" ? terrain::TerrainBrushFalloff::Constant :
                        falloff == "Linear" ? terrain::TerrainBrushFalloff::Linear :
                        terrain::TerrainBrushFalloff::Smooth;
                    preview_upload_required = true;
                    continue;
                }
                if (*type == "terrainHistory") {
                    const auto action = message.string("action").value_or("");
                    auto result = action == "undo" ? terrain_edit_history.undo(terrain_heightfield) :
                        action == "redo" ? terrain_edit_history.redo(terrain_heightfield) : terrain::TerrainEditResult{};
                    if (result.success) refresh_after_terrain_edit(result);
                    continue;
                }
                if (*type == "infrastructureHistory") {
                    const auto action = message.string("action").value_or("");
                    const bool changed = action == "undo" ? undo_infrastructure() :
                        action == "redo" ? redo_infrastructure() : false;
                    if (!changed && (action == "undo" ? infrastructure_undo.empty() :
                            action != "redo" || infrastructure_redo.empty()))
                        notification_feed.push("Infrastructure history is empty",
                            ui::NotificationSeverity::Info, utility_tick);
                    continue;
                }
                if (*type == "undergroundView") {
                    underground_view = message.boolean("enabled").value_or(!underground_view);
                    renderer.set_underground_view(underground_view);
                    preview_upload_required = true;
                    continue;
                }
                if (*type == "tutorialShown") {
                    core::log_format(core::LogLevel::Info, "Web UI tutorial rendered: step {}",
                        message.number("step").value_or(0.0));
                    continue;
                }
                if (*type == "financeCitizenPolicy") {
                    const auto tier_index = static_cast<std::size_t>(std::clamp(
                        message.number("tier").value_or(0.0), 0.0, 2.0));
                    const auto tier = static_cast<finance::IncomeTier>(tier_index);
                    const auto policy = message.string("policy").value_or("");
                    const auto value = message.number("value").value_or(0.0);
                    if (policy == "healthcareFee" && std::isfinite(value)) {
                        player_commands.enqueue(ui::SetHealthcareFeeCommand{tier, std::clamp(value, 0.0, 2.0)});
                    } else if (policy == "householdSupport" && std::isfinite(value)) {
                        player_commands.enqueue(ui::SetHouseholdSupportCommand{tier, std::clamp(value, 0.0, 500.0)});
                    }
                    continue;
                }
                if (*type == "tutorialSelect") {
                    if (player_ui.screen != ui::UiScreen::MainMenu) continue;
                    const auto course = message.string("course").value_or("FirstCity");
                    pending_tutorial_enabled = true;
                    pending_rail_ready_start = false;
                    pending_tutorial_course = course == "FirstSteps" ? game::TutorialCourse::FirstSteps :
                        course == "CityFoundation" ? game::TutorialCourse::CityFoundation :
                        game::TutorialCourse::FirstCity;
                    pending_terrain_config = terrain_config;
                    pending_terrain_config.fixture = terrain::TerrainFixture::RiverValley;
                    pending_terrain_config.generator_version =
                        terrain::terrain_generator_expansive_blueprint_version;
                    pending_terrain_config.blueprint_preset =
                        terrain::TerrainBlueprintPreset::RiverTerrace;
                    pending_terrain_config.water_level = 0.0;
                    pending_terrain_config.seed = new_game_seed();
                    player_ui.screen = ui::UiScreen::NewGameSetup;
                    player_ui.tool = ui::PlayerTool::Select;
                    player_ui.speed = ui::SimulationSpeed::Paused;
                    audio_system.emit(audio::make_audio_event(audio::AudioEventType::UiOpen, utility_tick));
                    core::log_format(core::LogLevel::Info, "UI: Tutorial selected ({})", course);
                    continue;
                }
                if (*type == "tutorialDismissed") {
                    if (game_session.tutorial().current == game::TutorialStepId::Complete)
                        tutorial_completion_dismissed = true;
                    continue;
                }
                if (*type == "financeCitizenPolicyPreview") {
                    std::array<std::uint64_t, 3> population{};
                    for (const auto& chunk : utility_world.chunks()) {
                        population[0] += chunk.aggregate().low_income;
                        population[1] += chunk.aggregate().middle_income;
                        population[2] += chunk.aggregate().high_income;
                    }
                    constexpr auto healthcare = static_cast<std::size_t>(civic::CivicServiceType::Healthcare);
                    double healthcare_cost = 0.0;
                    for (const auto& facility : visual_civic.facilities())
                        if (facility.enabled && facility.service == civic::CivicServiceType::Healthcare)
                            healthcare_cost += facility.capacity * visual_finance.config().civic_cost_per_capacity[healthcare] *
                                visual_finance.effective_civic_funding()[healthcare];
                    visual_finance.set_citizen_policy_preview_baseline(population,
                        visual_civic.services()[healthcare].total_delivered, healthcare_cost);
                    const auto preview = visual_finance.preview_citizen_policy(
                        {message.number("fee0").value_or(0), message.number("fee1").value_or(0), message.number("fee2").value_or(0)},
                        {message.number("support0").value_or(0), message.number("support1").value_or(0), message.number("support2").value_or(0)});
                    std::ostringstream response;
                    response << "{\"type\":\"citizenPolicyPreview\",\"requestId\":"
                        << static_cast<std::uint64_t>(message.number("requestId").value_or(0))
                        << ",\"population\":[" << preview.population[0] << ',' << preview.population[1] << ',' << preview.population[2]
                        << "],\"healthcareAccess\":[" << preview.healthcare_access[0] << ',' << preview.healthcare_access[1] << ',' << preview.healthcare_access[2]
                        << "],\"baselineVisits\":" << preview.baseline_healthcare_visits
                        << ",\"avoidedVisits\":" << preview.baseline_healthcare_visits - preview.realized_healthcare_visits
                        << ",\"feeRevenue\":" << preview.healthcare_fee_revenue
                        << ",\"supportExpense\":" << preview.household_support_expense
                        << ",\"netRevenue\":" << preview.net_revenue
                        << ",\"targetBalance\":" << visual_finance.metrics().total_balance - visual_finance.citizen_policy().net_revenue + preview.net_revenue << '}';
                    (void)web_ui.post_json(response.str());
                    if (ui_screenshot_view == L"finance-preview")
                        core::log_format(core::LogLevel::Info, "Citizen preview: population={} support={} net={}",
                            preview.population[0] + preview.population[1] + preview.population[2],
                            preview.household_support_expense, preview.net_revenue);
                    continue;
                }
                if (*type == "newGameGuide") {
                    if (player_ui.screen != ui::UiScreen::NewGameSetup || demo_build) continue;
                    pending_tutorial_enabled = message.boolean("enabled").value_or(true);
                    pending_tutorial_course = game::TutorialCourse::CityFoundation;
                    continue;
                }
                if (*type == "tutorialResume") {
                    if (!game_active) continue;
                    clear_player_views();
                    player_ui.screen = ui::UiScreen::City;
                    game_session.restart_tutorial(game::TutorialCourse::CityFoundation);
                    tutorial_completion_dismissed = false;
                    observed_tutorial_step = game_session.tutorial().current;
                    tutorial_step_started_at = std::chrono::steady_clock::now();
                    player_ui.tutorial_active = true;
                    continue;
                }
                if (*type == "tutorialFinance") {
                    const auto action = message.string("action").value_or("");
                    const auto tutorial_action = action == "tax" ?
                        game::TutorialAction::FinanceTaxViewed : action == "maintenance" ?
                        game::TutorialAction::FinanceMaintenanceViewed : action == "debt" ?
                        game::TutorialAction::FinanceDebtViewed : action == "closed" ?
                        game::TutorialAction::FinanceClosed : game::TutorialAction::Unrelated;
                    (void)game_session.record_action(tutorial_action, utility_tick);
                    continue;
                }
                if (*type == "infoOverlayOpacity") {
                    // Slider drags preview live; the release commits to settings.
                    const auto value = message.number("value");
                    if (value && std::isfinite(*value))
                        shipping_settings.info_overlay_opacity = std::clamp(static_cast<float>(*value), 0.25F, 1.5F);
                    if (message.boolean("commit").value_or(false)) {
                        std::string settings_error;
                        if (!shipping::save_settings(runtime_paths.settings_path, shipping_settings, &settings_error))
                            notification_feed.push("Overlay strength was not saved: " + settings_error,
                                ui::NotificationSeverity::Warning, utility_tick);
                    }
                    continue;
                }
                if (*type == "cityName") {
                    std::string rename_error;
                    const auto name = message.string("value").value_or("");
                    if (!game_session.set_city_name(name, &rename_error)) {
                        notification_feed.push("City name was not changed: " + rename_error,
                            ui::NotificationSeverity::Warning, utility_tick);
                    } else {
                        game_rules.city_name = game_session.rules().city_name;
                        notification_feed.push("City name changed",
                            ui::NotificationSeverity::Info, utility_tick);
                    }
                    continue;
                }
                if (*type == "roadBuilder") {
                    const auto action = message.string("action").value_or("");
                    if (!asset_builder_mode && action != "selectAsset" &&
                        action != "selectNarrowLane" && action != "selectStationStreet" &&
                        action != "close") {
                        continue;
                    }
                    std::string builder_error;
                    if (action == "openPreset") {
                        const auto preset_name = message.string("preset").value_or("Local");
                        const auto preset = preset_name == "Japanese2Lane" ? corridor::BuiltInCorridorPreset::Japanese2Lane :
                            preset_name == "Japanese2LaneMarked" ? corridor::BuiltInCorridorPreset::Japanese2LaneMarked :
                            preset_name == "Japanese4Lane" ? corridor::BuiltInCorridorPreset::Japanese4Lane :
                            preset_name == "Japanese6Lane" ? corridor::BuiltInCorridorPreset::Japanese6Lane :
                            preset_name == "Japanese8Lane" ? corridor::BuiltInCorridorPreset::Japanese8Lane :
                            preset_name == "Collector" ? corridor::BuiltInCorridorPreset::Collector :
                            preset_name == "Arterial" ? corridor::BuiltInCorridorPreset::Arterial :
                            preset_name == "Highway" ? corridor::BuiltInCorridorPreset::Highway :
                            corridor::BuiltInCorridorPreset::LocalStreet;
                        (void)road_builder_editor.begin_from_preset(preset, &builder_error);
                    } else if (action == "editAsset" || action == "selectAsset" ||
                        action == "selectNarrowLane" || action == "selectStationStreet") {
                        const auto parsed = action == "selectStationStreet" ?
                            std::optional<corridor::CorridorAssetReference>{{corridor::built_in_corridor_asset_id(
                                corridor::BuiltInCorridorPreset::StationStreet),1U}} : action == "selectNarrowLane" ?
                            std::optional<corridor::CorridorAssetReference>{{corridor::built_in_corridor_asset_id(
                                corridor::BuiltInCorridorPreset::JapaneseOneLane),1U}} :
                            corridor_asset_reference(message.string("assetKey").value_or(""));
                        const auto* definition = parsed ? corridor_runtime.find_definition(*parsed) : nullptr;
                        if (definition == nullptr) builder_error = "Road asset is missing";
                        else if (action == "editAsset") (void)road_builder_editor.begin_from_asset(*definition, &builder_error);
                        else {
                            active_custom_road = *parsed;
                            const auto* runtime = selected_corridor_runtime();
                            if (runtime != nullptr) road_tool.set_profile(runtime->total_width >= 24.0 ? transport::RoadProfile::HighCapacity :
                                runtime->total_width >= 16.0 ? transport::RoadProfile::Arterial :
                                runtime->total_width >= 10.0 ? transport::RoadProfile::Collector : transport::RoadProfile::Local);
                            road_tool.cancel();
                            road_start_height_offset.reset();
                            road_start_surface_elevation.reset();
                            road_start_on_elevated_surface = false;
                            player_ui.screen = ui::UiScreen::City;
                            player_ui.category = ui::BuildCategory::Roads;
                            player_ui.tool = ui::PlayerTool::Road;
                            preview_upload_required = true;
                        }
                    } else if (action == "selectElement") {
                        (void)road_builder_editor.select_element(static_cast<std::uint32_t>(std::max(0.0,
                            message.number("elementId").value_or(0.0))));
                    } else if (action == "setName") {
                        (void)road_builder_editor.set_name(message.string("value").value_or(""));
                    } else if (action == "setWidth") {
                        (void)road_builder_editor.set_width(message.number("value").value_or(0.0));
                    } else if (action == "setDirection") {
                        const auto value = message.string("value").value_or("Forward");
                        const auto direction = value == "Backward" ? corridor::CorridorDirection::Backward :
                            value == "Bidirectional" ? corridor::CorridorDirection::Bidirectional :
                            corridor::CorridorDirection::Forward;
                        (void)road_builder_editor.set_direction(direction);
                    } else if (action == "setSpeed") {
                        (void)road_builder_editor.set_speed(message.number("value").value_or(0.0));
                    } else if (action == "toggleMode") {
                        const auto value = static_cast<std::uint32_t>(std::max(0.0,
                            message.number("mode").value_or(0.0)));
                        if (value != 0U && (value & (value - 1U)) == 0U && value <= corridor::mode_mask(corridor::CorridorMode::Rail))
                            (void)road_builder_editor.toggle_mode(static_cast<corridor::CorridorMode>(value));
                    } else if (action == "setAccess") {
                        (void)road_builder_editor.set_building_access(
                            message.boolean("enabled").value_or(false));
                    } else if (action == "setZoning") {
                        (void)road_builder_editor.set_zoning(
                            message.boolean("enabled").value_or(false));
                    } else if (action == "addElement") {
                        const auto value = message.string("elementType").value_or("");
                        const auto element_type = value == "Sidewalk" ? corridor::CorridorElementType::Sidewalk :
                            value == "Median" ? corridor::CorridorElementType::Median :
                            value == "Shoulder" ? corridor::CorridorElementType::Shoulder :
                            corridor::CorridorElementType::VehicleLane;
                        (void)road_builder_editor.add_element(element_type);
                    } else if (action == "duplicateElement") {
                        (void)road_builder_editor.duplicate_element();
                    } else if (action == "removeElement") {
                        (void)road_builder_editor.remove_element();
                    } else if (action == "moveElement") {
                        (void)road_builder_editor.move_element(
                            message.number("direction").value_or(0.0) < 0.0 ? -1 : 1);
                    } else if (action == "save") {
                        corridor::CorridorAssetReference saved_reference{};
                        if (road_builder_editor.save(corridor_runtime, road_source, &saved_reference, &builder_error)) {
                            // Re-authoring a sidewalk may change its band even
                            // when no RoadNetworkSource segment was replaced.
                            ++station_pedestrian_corridor_revision;
                            active_custom_road = saved_reference;
                            road_cache.set_corridor_bindings(corridor_runtime.bindings());
                            notification_feed.push("Road asset saved", ui::NotificationSeverity::Info, utility_tick);
                            preview_upload_required = true;
                        }
                    } else if (action == "close") {
                        road_builder_editor.close();
                    }
                    if (!builder_error.empty()) {
                        notification_feed.push(builder_error, ui::NotificationSeverity::Warning, utility_tick);
                    }
                    continue;
                }
                if (*type == "assetBuilder") {
                    if (!asset_builder_mode) continue;
                    const auto action = message.string("action").value_or("");
                    const auto previous = asset_builder;
                    std::string builder_error;
                    const auto load_appearance_preview = [&](const assets::AssetDocument& document,
                        std::size_t appearance, double x, double z, graphics::RoadRenderMesh& output) {
                        if (appearance >= document.appearances.size())
                            return load_asset_mesh(document,x,z,output,builder_error);
                        auto shown = document;
                        for (const auto& entry : document.appearances[appearance].overrides)
                            shown.materials[entry.slot] = entry.material;
                        shown.appearances.clear();
                        return load_asset_mesh(shown,x,z,output,builder_error);
                    };
                    const auto frame_asset = [&](bool entrance) {
                        const auto& mesh = asset_builder.preview_mesh;
                        if (mesh.vertices.empty()) return;
                        std::array<double,3> lo{1e9,1e9,1e9}, hi{-1e9,-1e9,-1e9};
                        for (const auto& vertex : mesh.vertices)
                            for (std::size_t axis=0; axis<3U; ++axis) {
                                lo[axis] = std::min(lo[axis],double(vertex.position[axis]));
                                hi[axis] = std::max(hi[axis],double(vertex.position[axis]));
                            }
                        const double width=hi[0]-lo[0], depth=hi[2]-lo[2], height=hi[1]-lo[1];
                        const double aspect=window.height() ? double(window.width())/window.height() : 16.0/9.0;
                        camera.projection=graphics::CameraProjection::Perspective;
                        camera.allow_horizon=true;
                        camera.yaw=entrance ? std::numbers::pi : std::numbers::pi+.29;
                        camera.pitch=entrance ? 1.44 : 1.24;
                        camera.world_height=entrance ? std::max(14.0,width*.83) :
                            std::max(height*1.52,std::max(width,depth)*2.8);
                        const double shift=graphics::visible_world_width(camera.world_height,aspect)*.23;
                        camera.center_x=(lo[0]+hi[0])*.5+std::cos(camera.yaw)*shift;
                        camera.center_y=(entrance ? hi[2]-std::min(5.0,depth*.20) : (lo[2]+hi[2])*.5) -
                            std::sin(camera.yaw)*shift;
                        camera.target_height=lo[1]+(entrance ? std::min(5.5,height*.43) : height*.48);
                        camera_velocity_x=camera_velocity_z=0.0;
                        camera_zoom_velocity=0.0;
                    };
                    const auto selected_published_revision = [&]() -> std::optional<assets::AssetRevision> {
                        if (const auto key = message.string("assetKey"); key && !key->empty()) {
                            const auto reference = parse_asset_key(*key);
                            if (reference && published_asset_catalog.resolve(*reference) != nullptr)
                                return reference;
                        }
                        if (asset_builder.selected &&
                            published_asset_catalog.resolve(*asset_builder.selected) != nullptr)
                            return asset_builder.selected;
                        const auto revisions = published_asset_catalog.revisions();
                        return revisions.empty() ? std::optional<assets::AssetRevision>{} :
                            std::optional<assets::AssetRevision>{revisions.back()};
                    };
                    const auto document_from_message = [&](assets::AssetDocument draft) {
                        if (const auto value = message.string("name")) draft.name = *value;
                        if (const auto value = message.string("meshPath")) draft.mesh_path = *value;
                        if (const auto value = message.number("assetType"); value &&
                            *value >= 0.0 && *value <= static_cast<double>(assets::AssetBuilderType::Infrastructure) &&
                            std::floor(*value) == *value)
                            draft.asset_type = static_cast<assets::AssetBuilderType>(static_cast<unsigned>(*value));
                        if (const auto value = message.number("size")) draft.transform.size = static_cast<float>(*value);
                        if (const auto value = message.number("groundOffset")) draft.transform.ground_offset = static_cast<float>(*value);
                        if (const auto value = message.number("orientation")) draft.transform.orientation_degrees = static_cast<float>(*value);
                        while (draft.materials.size() < 3U) {
                            assets::AssetMaterialSlot material;
                            material.name = draft.materials.empty() ? "Facade" :
                                (draft.materials.size() == 1U ? "Roof" : "Foundation");
                            draft.materials.push_back(std::move(material));
                        }
                        const auto apply_material = [&](std::size_t index, std::string_view prefix) {
                            const std::string key(prefix);
                            if (const auto value = message.string(key + "Texture")) draft.materials[index].texture = *value;
                            if (const auto value = message.number(key + "Reflectivity")) draft.materials[index].reflectivity = static_cast<float>(*value);
                            if (const auto value = message.number(key + "Roughness")) draft.materials[index].roughness = static_cast<float>(*value);
                            if (const auto value = message.number(key + "Emission")) draft.materials[index].emission = static_cast<float>(*value);
                            if (const auto value = message.number(key + "TextureScale")) draft.materials[index].texture_scale_m = static_cast<float>(*value);
                            if (const auto value = message.number(key + "AlphaMode"); value &&
                                *value >= 0.0 && *value <= static_cast<double>(assets::AssetAlphaMode::Mask) &&
                                std::floor(*value) == *value)
                                draft.materials[index].alpha_mode = static_cast<assets::AssetAlphaMode>(static_cast<unsigned>(*value));
                            if (const auto value = message.number(key + "AlphaCutoff")) draft.materials[index].alpha_cutoff = static_cast<float>(*value);
                            if (const auto value = message.boolean(key + "DoubleSided")) draft.materials[index].double_sided = *value;
                            if (const auto value = message.number(key + "R")) draft.materials[index].base_color[0] = static_cast<float>(*value);
                            if (const auto value = message.number(key + "G")) draft.materials[index].base_color[1] = static_cast<float>(*value);
                            if (const auto value = message.number(key + "B")) draft.materials[index].base_color[2] = static_cast<float>(*value);
                        };
                        apply_material(0U, "facade"); apply_material(1U, "roof"); apply_material(2U, "foundation");
                        std::size_t selected_object = asset_builder.selected_object;
                        if (const auto value = message.number("selectedObject"); value && *value >= 0.0 && std::floor(*value) == *value)
                            selected_object = static_cast<std::size_t>(*value);
                        if (selected_object < draft.objects.size() &&
                            !assets::is_building_component(draft.objects[selected_object].kind)) {
                            auto& object = draft.objects[selected_object];
                            if (const auto value = message.string("objectName")) object.name = *value;
                            if (const auto value = message.number("objectKind"); value && *value >= 0.0 &&
                                *value <= static_cast<double>(assets::AssetObjectKind::Cylinder) && std::floor(*value) == *value)
                                object.kind = static_cast<assets::AssetObjectKind>(static_cast<unsigned>(*value));
                            const auto set_float = [&](const char* key, float& target) {
                                if (const auto value = message.number(key)) target = static_cast<float>(*value);
                            };
                            set_float("objectX", object.position[0]); set_float("objectY", object.position[1]); set_float("objectZ", object.position[2]);
                            set_float("rotationX", object.rotation_degrees[0]); set_float("rotationY", object.rotation_degrees[1]); set_float("rotationZ", object.rotation_degrees[2]);
                            set_float("dimensionX", object.dimensions[0]); set_float("dimensionY", object.dimensions[1]); set_float("dimensionZ", object.dimensions[2]);
                            set_float("spacingX", object.array_spacing[0]); set_float("spacingY", object.array_spacing[1]); set_float("spacingZ", object.array_spacing[2]);
                            const auto set_count = [&](const char* key, std::uint32_t& target) {
                                if (const auto value = message.number(key); value && *value >= 0.0 &&
                                    *value <= 64.0 && std::floor(*value) == *value) target = static_cast<std::uint32_t>(*value);
                            };
                            set_count("countX", object.array_count[0]); set_count("countY", object.array_count[1]); set_count("countZ", object.array_count[2]);
                            const auto set_material = [&](const char* key, std::uint16_t& target) {
                                if (const auto value = message.number(key); value && *value >= 0.0 &&
                                    *value < static_cast<double>(draft.materials.size()) && std::floor(*value) == *value)
                                    target = static_cast<std::uint16_t>(*value);
                            };
                            auto side_material = object.face_materials[0];
                            set_material("sideMaterial",side_material);
                            if (side_material != object.face_materials[0])
                                std::fill_n(object.face_materials.begin(),4U,side_material);
                            set_material("topMaterial", object.face_materials[4]); set_material("bottomMaterial", object.face_materials[5]);
                            set_count("segments", object.segments);
                        }
                        return draft;
                    };
                    if (action == "generateStation") {
                        const auto dependency = selected_published_revision();
                        if (!dependency) builder_error = "Publish or select an Asset revision first";
                        else if (rail_vertical_slice.generate_station(*dependency,
                            published_asset_catalog, station_preset_artifact, &builder_error)) {
                            std::string preload_warning;
                            if (!prime_station_asset_decorators("station generation", &preload_warning) &&
                                !preload_warning.empty()) {
                                notification_feed.push(preload_warning,
                                    ui::NotificationSeverity::Warning, utility_tick);
                            }
                        }
                    } else if (action == "generateTrain") {
                        const auto dependency = selected_published_revision();
                        if (!dependency) builder_error = "Publish or select an Asset revision first";
                        else {
                            // A line can legitimately be confirmed before its depot is built.
                            // Generating its first asset train is the convenient point to
                            // connect an available depot, allocate a formation, and start it.
                            const auto services = rail_network.services();
                            auto service = std::find_if(services.begin(), services.end(),
                                [&](const auto& candidate) {
                                    return candidate.id == managed_rail_service &&
                                        !candidate.route_edges.empty();
                                });
                            if (service == services.end()) {
                                service = std::find_if(services.begin(), services.end(),
                                    [](const auto& candidate) { return !candidate.route_edges.empty(); });
                            }
                            if (service == services.end()) {
                                builder_error = "Confirm a rail line with at least two station stops first";
                            } else {
                                const auto service_id = service->id;
                                const auto depots = rail_network.depots();
                                const auto connected_depot = std::find_if(depots.begin(),
                                    depots.end(), [&](const rail::RailDepot& depot) {
                                        return depot.id == service->depot_id && depot.enabled &&
                                            rail_network.depot_has_physical_connection(depot.id);
                                    });
                                const auto any_connected_depot = connected_depot != depots.end() ?
                                    connected_depot : std::find_if(depots.begin(),
                                        depots.end(), [&rail_network](const rail::RailDepot& depot) {
                                            return depot.enabled && rail_network.depot_has_physical_connection(depot.id);
                                        });
                                if (any_connected_depot == depots.end()) {
                                    builder_error = "Place a depot snapped to an enabled rail track before generating a train";
                                } else {
                                    const auto network_before_train_generation =
                                        rail_network.capture_persistent_state();
                                    const auto configured_services = rail_network.services();
                                    const auto configured = std::find_if(configured_services.begin(),
                                        configured_services.end(), [service_id](const auto& candidate) {
                                            return candidate.id == service_id;
                                        });
                                    const auto requested_trainsets = configured == configured_services.end() ||
                                        configured->assigned_trainsets == 0U ? 1U : configured->assigned_trainsets;
                                    if (!rail_network.assign_depot(service_id,
                                            any_connected_depot->id)) {
                                        builder_error = "Could not assign the connected depot to this rail line";
                                    } else if (!rail_network.assign_trainsets(service_id,
                                            requested_trainsets)) {
                                        builder_error = "The connected depot has no capacity for this trainset";
                                    } else if (!rail_network.set_service_state(service_id,
                                        rail::RailOperatingState::Active)) {
                                        builder_error = "The rail service could not be activated; check its depot connection";
                                    } else if (!rail_network.set_service_vehicle_asset(
                                            service_id, *dependency)) {
                                        builder_error = "Could not bind the selected Asset revision to this rail line";
                                    } else if (!rail_vertical_slice.generate_train(*dependency,
                                            service_id, rail_network, published_asset_catalog,
                                            train_preset_artifact, &builder_error)) {
                                        if (builder_error.empty())
                                            builder_error = "Train preset generation failed";
                                    } else {
                                        managed_rail_service = service_id;
                                    }
                                    if (!builder_error.empty()) {
                                        std::string rollback_error;
                                        if (!rail_network.restore_persistent_state(
                                                network_before_train_generation,
                                                &rollback_error)) {
                                            builder_error += "; rail rollback failed: " +
                                                rollback_error;
                                        }
                                    }
                                }
                            }
                        }
                    } else if (action == "loadStationPreset") {
                        if (rail_vertical_slice.load_station(station_preset_artifact,
                            published_asset_catalog, &builder_error)) {
                            std::string preload_warning;
                            if (!prime_station_asset_decorators("station preset load", &preload_warning) &&
                                !preload_warning.empty()) {
                                notification_feed.push(preload_warning,
                                    ui::NotificationSeverity::Warning, utility_tick);
                            }
                        }
                    } else if (action == "loadTrainPreset") {
                        (void)rail_vertical_slice.load_train(train_preset_artifact,
                            rail_network, published_asset_catalog, &builder_error);
                    } else if (action == "clearStationPreset") {
                        rail_vertical_slice.clear_station();
                        (void)prime_station_asset_decorators("station preset clear");
                    } else if (action == "clearTrainPreset") {
                        rail_vertical_slice.clear_train();
                    } else if (action == "open") {
                        asset_builder.open = true; asset_builder.error.clear(); asset_builder.status = "Ready";
                    } else if (action == "close") {
                        asset_builder.open = false; asset_builder.preview_mesh = {};
                    } else if (action == "frameAsset" || action == "frameEntrance") {
                        if (asset_builder_mode) frame_asset(action == "frameEntrance");
                    } else if (action == "new" || action == "loadTowerMk2") {
                        assets::AssetDocument draft{};
                        if (action == "loadTowerMk2") {
                            const auto buildings = growable_building_catalog.assets();
                            const auto tower = std::find_if(buildings.begin(),buildings.end(),[](const auto& asset) {
                                return asset.document.provenance ==
                                    "Metroplex procedural building: res-high-jp-tower-mk2-01";
                            });
                            if (tower == buildings.end()) builder_error = "MK2 building template is unavailable";
                            else draft = tower->document;
                        } else {
                            draft.name = "Low-poly Building";
                            draft.materials.push_back({"Facade", "window01_dark", 0.08F, 0.62F, 0.0F});
                            draft.materials.push_back({"Roof", "totan", 0.12F, 0.72F, 0.0F});
                            draft.materials.push_back({"Foundation", "concrete001", 0.04F, 0.86F, 0.0F});
                            assets::AssetObject building;
                            building.id = 1U; building.name = "Building mass";
                            building.position = {0.0F, 6.0F, 0.0F};
                            building.dimensions = {10.0F, 12.0F, 8.0F};
                            building.face_materials = {0U, 0U, 0U, 0U, 1U, 2U};
                            draft.objects.push_back(std::move(building));
                        }
                        draft.id = assets::make_asset_uuid();
                        draft.revision = 0U;
                        graphics::RoadRenderMesh preview;
                        if (!builder_error.empty() || !assets::validate(draft, &builder_error) ||
                            !load_appearance_preview(draft, 0U, 0.0, 0.0, preview)) {
                            asset_builder = previous;
                        } else {
                            asset_builder.open = true; asset_builder.draft = std::move(draft);
                            asset_builder.selected.reset(); asset_builder.selected_object = 0U;
                            asset_builder.selected_appearance = 0U;
                            asset_builder.selected_appearance_slot = 0U;
                            asset_builder.position_x = 0.0; asset_builder.position_z = 0.0;
                            asset_builder.preview_mesh = std::move(preview); asset_builder.error.clear();
                            asset_builder.status = action == "loadTowerMk2" ? "MK2 template loaded" : "Building draft ready";
                            if (asset_builder_mode) frame_asset(false);
                        }
                    } else if (action == "loadProject" || action == "load") {
                        assets::AssetUuid project_id{};
                        const auto id_text = message.string("projectId").value_or("");
                        const auto project = std::find_if(asset_builder.projects.begin(), asset_builder.projects.end(),
                            [&](const auto& candidate) { return (!id_text.empty() && assets::parse_uuid(id_text, project_id) && candidate.id == project_id); });
                        const auto selected_project = project != asset_builder.projects.end() ? project :
                            (asset_builder.projects.empty() ? asset_builder.projects.end() : std::prev(asset_builder.projects.end()));
                        if (selected_project == asset_builder.projects.end()) builder_error = "No saved Asset Project";
                        else {
                            graphics::RoadRenderMesh preview;
                            if (!load_appearance_preview(*selected_project, 0U, asset_builder.position_x,
                                asset_builder.position_z, preview)) asset_builder = previous;
                            else {
                                asset_builder.open = true; asset_builder.draft = *selected_project;
                                asset_builder.selected.reset(); asset_builder.selected_object = 0U;
                                asset_builder.selected_appearance = 0U;
                                asset_builder.selected_appearance_slot = 0U;
                                asset_builder.preview_mesh = std::move(preview);
                                if (asset_builder_mode) frame_asset(false);
                                asset_builder.status = "Project loaded"; asset_builder.error.clear();
                            }
                        }
                    } else if (action == "select") {
                        const auto reference = parse_asset_key(message.string("assetKey").value_or(""));
                        const auto* document = reference ? published_asset_catalog.resolve(*reference) : nullptr;
                        if (!reference || document == nullptr) builder_error = "Asset revision is missing";
                        else {
                            graphics::RoadRenderMesh preview;
                            if (!load_appearance_preview(*document, 0U, asset_builder.position_x, asset_builder.position_z,
                                preview)) asset_builder = previous;
                            else { asset_builder.open = true; asset_builder.draft = *document; asset_builder.selected = *reference;
                                asset_builder.selected_object = 0U; asset_builder.preview_mesh = std::move(preview);
                                asset_builder.selected_appearance = 0U;
                                asset_builder.selected_appearance_slot = 0U;
                                asset_builder.status = "Published revision loaded"; asset_builder.error.clear(); }
                        }
                    } else if (action == "addAppearance" || action == "duplicateAppearance" ||
                        action == "deleteAppearance" || action == "selectAppearance" ||
                        action == "selectAppearanceSlot" ||
                        action == "setAppearance") {
                        auto draft = asset_builder.draft;
                        auto selected_appearance = asset_builder.selected_appearance;
                        auto selected_slot = asset_builder.selected_appearance_slot;
                        if (draft.id == assets::AssetUuid{} || draft.materials.empty())
                            builder_error = "Create an asset with materials first";
                        if (builder_error.empty() && action == "selectAppearanceSlot") {
                            if (const auto value = message.number("appearanceSlot");
                                value && *value >= 0.0 && std::floor(*value) == *value &&
                                *value < static_cast<double>(draft.materials.size()))
                                selected_slot = static_cast<std::size_t>(*value);
                            else builder_error = "Appearance material slot is out of range";
                        } else if (builder_error.empty() && action == "selectAppearance") {
                            if (const auto value = message.number("targetAppearance");
                                value && *value >= 0.0 && std::floor(*value) == *value &&
                                *value < static_cast<double>(draft.appearances.size()))
                                selected_appearance = static_cast<std::size_t>(*value);
                            else builder_error = "Appearance selection is out of range";
                        } else if (builder_error.empty() && action == "addAppearance") {
                            if (draft.appearances.size() >= 16U) builder_error = "Appearance limit reached";
                            else {
                                assets::AssetAppearanceVariant appearance;
                                unsigned suffix = 1U;
                                do {
                                    appearance.id = "appearance-" + std::to_string(suffix++);
                                } while (std::any_of(draft.appearances.begin(), draft.appearances.end(),
                                    [&](const auto& existing) { return existing.id == appearance.id; }));
                                appearance.name = "Appearance " + std::to_string(suffix - 1U);
                                for (std::size_t index = 0U; index < draft.materials.size(); ++index)
                                    appearance.overrides.push_back({static_cast<std::uint16_t>(index), draft.materials[index]});
                                draft.appearances.push_back(std::move(appearance));
                                selected_appearance = draft.appearances.size() - 1U;
                                selected_slot = 0U;
                            }
                        } else if (builder_error.empty() && action == "duplicateAppearance") {
                            if (draft.appearances.empty() || selected_appearance >= draft.appearances.size())
                                builder_error = "Select an appearance to duplicate";
                            else if (draft.appearances.size() >= 16U) builder_error = "Appearance limit reached";
                            else {
                                auto copy = draft.appearances[selected_appearance];
                                const auto base_id = copy.id;
                                unsigned suffix = 2U;
                                do {
                                    copy.id = base_id + "-" + std::to_string(suffix++);
                                } while (std::any_of(draft.appearances.begin(), draft.appearances.end(),
                                    [&](const auto& existing) { return existing.id == copy.id; }));
                                copy.name += " copy";
                                draft.appearances.push_back(std::move(copy));
                                selected_appearance = draft.appearances.size() - 1U;
                            }
                        } else if (builder_error.empty() && action == "deleteAppearance") {
                            if (draft.appearances.empty() || selected_appearance >= draft.appearances.size())
                                builder_error = "Select an appearance to delete";
                            else {
                                draft.appearances.erase(draft.appearances.begin() +
                                    static_cast<std::ptrdiff_t>(selected_appearance));
                                selected_appearance = draft.appearances.empty() ? 0U :
                                    std::min(selected_appearance, draft.appearances.size() - 1U);
                            }
                        } else if (builder_error.empty() && action == "setAppearance") {
                            if (draft.appearances.empty() || selected_appearance >= draft.appearances.size())
                                builder_error = "Select an appearance to edit";
                            else {
                                auto& appearance = draft.appearances[selected_appearance];
                                if (const auto value = message.string("appearanceName"))
                                    appearance.name = *value;
                                if (const auto value = message.number("appearanceWeight"))
                                    appearance.weight = static_cast<float>(*value);
                                if (const auto value = message.number("appearanceSlot");
                                    value && *value >= 0.0 && std::floor(*value) == *value &&
                                    *value < static_cast<double>(draft.materials.size()))
                                    selected_slot = static_cast<std::size_t>(*value);
                                else builder_error = "Appearance material slot is out of range";
                                if (builder_error.empty()) {
                                    auto found = std::find_if(appearance.overrides.begin(), appearance.overrides.end(),
                                        [selected_slot](const auto& item) { return item.slot == selected_slot; });
                                    if (found == appearance.overrides.end()) {
                                        appearance.overrides.push_back({static_cast<std::uint16_t>(selected_slot),
                                            draft.materials[selected_slot]});
                                        found = std::prev(appearance.overrides.end());
                                    }
                                    auto& material = found->material;
                                    if (const auto value = message.string("appearanceTexture")) material.texture = *value;
                                    const auto set_appearance_float = [&](const char* key, float& output) {
                                        if (const auto value = message.number(key)) output = static_cast<float>(*value);
                                    };
                                    set_appearance_float("appearanceReflectivity", material.reflectivity);
                                    set_appearance_float("appearanceRoughness", material.roughness);
                                    set_appearance_float("appearanceEmission", material.emission);
                                    set_appearance_float("appearanceTextureScale", material.texture_scale_m);
                                    set_appearance_float("appearanceAlphaCutoff", material.alpha_cutoff);
                                    set_appearance_float("appearanceR", material.base_color[0]);
                                    set_appearance_float("appearanceG", material.base_color[1]);
                                    set_appearance_float("appearanceB", material.base_color[2]);
                                    if (const auto value = message.number("appearanceAlphaMode"); value &&
                                        *value >= 0.0 && *value <= 1.0 && std::floor(*value) == *value)
                                        material.alpha_mode = static_cast<assets::AssetAlphaMode>(static_cast<unsigned>(*value));
                                    if (const auto value = message.boolean("appearanceDoubleSided"))
                                        material.double_sided = *value;
                                }
                            }
                        }
                        graphics::RoadRenderMesh preview;
                        if (builder_error.empty() && assets::validate(draft, &builder_error)) {
                            if (load_appearance_preview(draft, selected_appearance, asset_builder.position_x,
                                asset_builder.position_z, preview)) {
                                asset_builder.draft = std::move(draft);
                                asset_builder.selected_appearance = selected_appearance;
                                asset_builder.selected_appearance_slot = selected_slot;
                                asset_builder.preview_mesh = std::move(preview);
                                asset_builder.selected.reset();
                                asset_builder.status = "Appearance updated";
                            }
                        }
                    } else if (action == "selectObject" || action == "placeComponent" || action == "moveComponent" ||
                        action == "addBox" || action == "addPlane" ||
                        action == "addCylinder" || action == "duplicateObject" || action == "deleteObject") {
                        auto draft = document_from_message(asset_builder.draft);
                        std::size_t selected_object_index = asset_builder.selected_object;
                        if (action == "selectObject") {
                            if (const auto value = message.number("targetObject"); value && *value >= 0.0 &&
                                std::floor(*value) == *value && *value < static_cast<double>(draft.objects.size()))
                                selected_object_index = static_cast<std::size_t>(*value);
                            else builder_error = "Object selection is out of range";
                        } else if (action == "placeComponent" || action == "moveComponent") {
                            const auto coordinates = [&](std::string_view prefix) {
                                std::array<float,3> point{};
                                for (std::size_t i=0; i<point.size(); ++i)
                                    point[i] = static_cast<float>(message.number(std::string(prefix)+"XYZ"[i])
                                        .value_or(std::numeric_limits<double>::quiet_NaN()));
                                return point;
                            };
                            const auto start = coordinates("start"), end = coordinates("end");
                            const float yaw = static_cast<float>(message.number("yaw").value_or(0.0));
                            if (action == "placeComponent") {
                                const auto kind = message.number("componentKind").value_or(-1.0);
                                if (draft.id == assets::AssetUuid{} || kind != std::floor(kind) ||
                                    kind < static_cast<double>(assets::AssetObjectKind::ParkBench) ||
                                    kind > static_cast<double>(assets::AssetObjectKind::StoneParapet))
                                    builder_error = "Select a component in an open building project";
                                else if (assets::append_building_component(draft,static_cast<assets::AssetObjectKind>(static_cast<unsigned>(kind)),
                                    start,end,yaw,&builder_error))
                                    selected_object_index = draft.objects.size()-1U;
                            } else if (selected_object_index >= draft.objects.size() ||
                                !assets::position_building_component(draft.objects[selected_object_index],start,end,yaw)) {
                                builder_error = "Component requires valid coordinates and a level span of 0.25 to 80 m";
                            }
                        } else if (action == "deleteObject") {
                            if (draft.objects.size() <= 1U || selected_object_index >= draft.objects.size())
                                builder_error = "A project must keep at least one object";
                            else { draft.objects.erase(draft.objects.begin() + static_cast<std::ptrdiff_t>(selected_object_index));
                                selected_object_index = std::min(selected_object_index, draft.objects.size() - 1U); }
                        } else {
                            std::uint32_t next_id = 1U;
                            for (const auto& object : draft.objects) next_id = std::max(next_id, object.id + 1U);
                            assets::AssetObject object;
                            if (action == "duplicateObject" && selected_object_index < draft.objects.size()) {
                                object = draft.objects[selected_object_index]; object.name += " copy";
                                object.position[0] += object.dimensions[0] + 1.0F;
                            } else {
                                object.kind = action == "addPlane" ? assets::AssetObjectKind::Plane :
                                    (action == "addCylinder" ? assets::AssetObjectKind::Cylinder : assets::AssetObjectKind::Box);
                                object.name = action == "addPlane" ? "Plane" : (action == "addCylinder" ? "Cylinder" : "Box");
                                object.dimensions = object.kind == assets::AssetObjectKind::Plane ?
                                    std::array<float, 3>{8.0F, 0.1F, 8.0F} : std::array<float, 3>{4.0F, 4.0F, 4.0F};
                                object.position[1] = object.kind == assets::AssetObjectKind::Plane ? 0.05F : 2.0F;
                                object.face_materials = {0U, 0U, 0U, 0U, 1U, 2U};
                            }
                            object.id = next_id; draft.objects.push_back(std::move(object));
                            selected_object_index = draft.objects.size() - 1U;
                        }
                        graphics::RoadRenderMesh preview;
                        if (builder_error.empty() && (!assets::validate(draft, &builder_error) ||
                            !load_appearance_preview(draft, asset_builder.selected_appearance, asset_builder.position_x,
                                asset_builder.position_z, preview))) asset_builder = previous;
                        else if (builder_error.empty()) {
                            asset_builder.draft = std::move(draft); asset_builder.selected_object = selected_object_index;
                            asset_builder.preview_mesh = std::move(preview); asset_builder.selected.reset();
                            asset_builder.error.clear(); asset_builder.status = "Object updated";
                        }
                    } else if (action == "preview") {
                        auto draft = document_from_message(asset_builder.draft);
                        double preview_x = asset_builder.position_x;
                        double preview_z = asset_builder.position_z;
                        if (const auto value = message.number("positionX")) preview_x = *value;
                        if (const auto value = message.number("positionZ")) preview_z = *value;
                        if (!std::isfinite(preview_x) || !std::isfinite(preview_z) ||
                            std::abs(preview_x) > 1.0e6 || std::abs(preview_z) > 1.0e6)
                            builder_error = "Asset position is out of range";
                        if (!builder_error.empty() || !assets::validate(draft, &builder_error) ||
                            !load_appearance_preview(draft, asset_builder.selected_appearance, preview_x,
                                preview_z, asset_builder.preview_mesh)) {
                            asset_builder = previous;
                        } else { asset_builder.draft = std::move(draft); asset_builder.position_x = preview_x; asset_builder.position_z = preview_z; asset_builder.error.clear(); asset_builder.status = "Preview"; }
                    } else if (action == "save" || action == "saveAs") {
                        auto draft = document_from_message(asset_builder.draft);
                        if (action == "saveAs") draft.id = assets::make_asset_uuid();
                        if (!assets::validate(draft, &builder_error)) builder_error = builder_error.empty() ? "Invalid asset" : builder_error;
                        else {
                            const auto root = runtime_paths.user_data_root / "assets" / "drafts";
                            std::error_code ec; std::filesystem::create_directories(root, ec);
                            if (ec || !assets::save_document(root / (assets::to_string(draft.id) + ".massetproj"), draft, &builder_error)) builder_error = builder_error.empty() ? "Asset save failed" : builder_error;
                            else {
                                const auto existing = std::find_if(asset_builder.projects.begin(), asset_builder.projects.end(),
                                    [&](const auto& project) { return project.id == draft.id; });
                                if (existing == asset_builder.projects.end()) asset_builder.projects.push_back(draft);
                                else *existing = draft;
                                asset_builder.draft = std::move(draft); asset_builder.selected.reset();
                                asset_builder.status = action == "saveAs" ? "Saved as new Project" : "Project saved";
                            }
                        }
                    } else if (action == "publish") {
                        auto draft = document_from_message(asset_builder.draft);
                        assets::AssetRevision reference{};
                        graphics::RoadRenderMesh validated_mesh;
                        if (!assets::validate(draft, &builder_error) ||
                            !load_asset_mesh(draft, asset_builder.position_x, asset_builder.position_z,
                                validated_mesh, builder_error) ||
                            !published_asset_catalog.publish(draft, runtime_paths.user_data_root / "assets", reference, &builder_error)) builder_error = builder_error.empty() ? "Asset publish failed" : builder_error;
                        else { asset_builder.draft = std::move(draft); asset_builder.selected = reference;
                            asset_builder.preview_mesh = std::move(validated_mesh);
                            growable_building_catalog.append(published_asset_catalog);
                            web_construction_catalog_key.reset();
                            overview_catalog = std::make_shared<const assets::GrowableBuildingCatalog>(growable_building_catalog);
                            ++metro_structure_generation;
                            parcel_buildings.set_growable_asset_catalog(&growable_building_catalog);
                            asset_builder.status = "Published"; asset_builder.error.clear(); }
                    } else if (action == "place") {
                        const auto reference = parse_asset_key(message.string("assetKey").value_or(""));
                        const auto* published = reference ? published_asset_catalog.resolve(*reference) : nullptr;
                        if (!reference || published == nullptr) builder_error = "Published asset revision is required";
                        else if (asset_builder.placements.size() >= 10'000U) builder_error = "Saved asset placement limit reached";
                        else {
                            graphics::RoadRenderMesh candidate;
                            auto placed = asset_builder.placed_mesh;
                            if (!load_asset_mesh(*published, asset_builder.position_x, asset_builder.position_z, candidate, builder_error) || !append_asset_mesh(placed, candidate)) builder_error = builder_error.empty() ? "Asset placement limit exceeded" : builder_error;
                            else { asset_builder.placements.push_back({*reference, asset_builder.position_x, asset_builder.position_z}); asset_builder.selected = *reference; asset_builder.preview_mesh = std::move(candidate); asset_builder.placed_mesh = std::move(placed); asset_builder.status = "Placed"; asset_builder.error.clear(); preview_upload_required = true; props_dirty = true; }
                        }
                    } else { builder_error = "Unknown asset builder action"; }
                    if (!builder_error.empty()) { asset_builder.error = builder_error; asset_builder.status = "Error"; asset_builder = (action == "open" || action == "close") ? asset_builder : previous; asset_builder.error = builder_error; asset_builder.status = "Error"; }
                    else {
                        asset_builder.error.clear();
                        preview_upload_required = true;
                    }
                    continue;
                }
                if (*type == "trainSelection") {
                    const auto token = message.string("selectionToken").value_or("");
                    if (!train_selection.accepts(token)) continue;
                    const auto identity = *train_selection.current();
                    const auto train = resolve_train_identity(identity);
                    const auto action = message.string("action").value_or("");
                    if (action == "clear" || !train) {
                        train_selection.clear();
                        continue;
                    }
                    if (!game_active || player_ui.screen != ui::UiScreen::City || photo_mode ||
                        player_ui.overview_active ||
                        (player_ui.tool != ui::PlayerTool::Select && player_ui.tool != ui::PlayerTool::Inspect)) {
                        train_selection.clear();
                        continue;
                    }
                    if (action == "cabView") {
                        if (!train_cab_view) apply_ui_control(ui::UiControlId::TrainCabView);
                        train_selection.acknowledge();
                    } else if (action == "delete") {
                        const bool removed = identity.authored ?
                            rail_vertical_slice.remove_trainset(rail_network, identity.trainset_index) :
                            generic_rail_vehicle_runtime.remove_trainset(rail_network,
                                identity.service_id, identity.trainset_index);
                        if (removed) {
                            if (train_cab_view && train_cab_identity && *train_cab_identity == identity) {
                                camera = train_cab_return_camera;
                                train_cab_view = false;
                                train_cab_previous_pose.reset(); train_cab_identity.reset();
                                train_cab_current_pose.reset(); train_cab_speed_kmh = 0.0;
                                train_cab_previous_eye_pose.reset(); train_cab_current_eye_pose.reset();
                            }
                            train_selection.clear();
                            rail_network.tick(utility_tick);
                            refresh_rail_demand();
                            cached_rail_service_visual_tick = std::numeric_limits<std::uint64_t>::max();
                            notification_feed.push("Train deleted", ui::NotificationSeverity::Info, utility_tick);
                        } else {
                            train_selection.acknowledge();
                            notification_feed.push("Train is no longer available", ui::NotificationSeverity::Warning, utility_tick);
                        }
                    }
                    continue;
                }
                if (*type == "railService") {
                    const auto action = message.string("action").value_or("");
                    const auto id_value = message.number("serviceId").value_or(0.0);
                    if (!std::isfinite(id_value) || id_value < 1.0 || std::floor(id_value) != id_value ||
                        id_value > static_cast<double>(std::numeric_limits<rail::RailServiceId>::max())) {
                        notification_feed.push("Rail service no longer exists",
                            ui::NotificationSeverity::Warning, utility_tick);
                        ++station_extension_revision;
                        continue;
                    }
                    const auto service_id = static_cast<rail::RailServiceId>(id_value);
                    const auto service = std::find_if(rail_network.services().begin(),
                        rail_network.services().end(), [service_id](const auto& value) {
                            return value.id == service_id;
                        });
                    if (service == rail_network.services().end()) {
                        notification_feed.push("Rail service no longer exists",
                            ui::NotificationSeverity::Warning, utility_tick);
                        ++station_extension_revision;
                        continue;
                    }
                    managed_rail_service = service_id;
                    if (action == "select") continue;
                    if (train_selection.current() && train_selection.current()->service_id == service_id)
                        train_selection.clear();
                    ui::ManagementResult edit{};
                    const auto commission_if_ready = [&](rail::RailServiceId id,
                        std::uint32_t minimum_trainsets = 1U) {
                        const auto before = rail_network.capture_persistent_state();
                        auto result = ui::auto_commission_rail_service(
                            rail_network, id, minimum_trainsets);
                        if (!result.success) return result;
                        const auto opening = rail_network.service_opening_status(id);
                        if (opening.ready()) return result;
                        std::string rollback_error;
                        result.success = false;
                        result.message = std::string(
                            rail::rail_service_opening_status_message(opening.status));
                        if (!rail_network.restore_persistent_state(before, &rollback_error))
                            result.message += "; rail service rollback failed: " + rollback_error;
                        return result;
                    };
                    if (action == "rename") {
                        edit = ui::apply_rail_service_edit(rail_network, ui::SetRailNameEdit{
                            service_id, message.string("name").value_or("")});
                    } else if (action == "renameType") {
                        edit = ui::apply_rail_service_edit(rail_network, ui::SetRailDisplayNameEdit{
                            service_id, message.string("name").value_or("")});
                    } else if (action == "setColor") {
                        edit = ui::apply_rail_service_edit(rail_network, ui::SetRailColorEdit{
                            service_id,
                            message.number("red").value_or(-1.0),
                            message.number("green").value_or(-1.0),
                            message.number("blue").value_or(-1.0)});
                    } else if (action == "renameLine") {
                        edit = ui::apply_rail_service_edit(rail_network, ui::SetRailLineNameEdit{
                            service->line_id, message.string("name").value_or("")});
                    } else if (action == "setFare") {
                        edit = ui::apply_rail_service_edit(rail_network, ui::SetRailFareEdit{
                            service_id, message.number("fare").value_or(-1.0)});
                        if (edit.success) edit.message = "Rail fare updated";
                    } else if (action == "toggleStop") {
                        const auto index_value = message.number("stopIndex").value_or(-1.0);
                        if (!std::isfinite(index_value) || index_value < 0.0 ||
                            std::floor(index_value) != index_value ||
                            index_value >= static_cast<double>(service->stopping_pattern.size())) {
                            edit.message = "Rail stop no longer exists";
                        } else {
                            std::vector<std::uint8_t> pattern;
                            pattern.reserve(service->stopping_pattern.size());
                            for (const bool stop : service->stopping_pattern)
                                pattern.push_back(stop ? 1U : 0U);
                            const auto index = static_cast<std::size_t>(index_value);
                            pattern[index] = pattern[index] == 0U ? 1U : 0U;
                            edit = ui::apply_rail_service_edit(rail_network,
                                ui::SetRailPatternEdit{service_id, std::move(pattern)});
                            if (edit.success) edit.message = "Stopping pattern updated";
                            else if (edit.message.empty())
                                edit.message = "At least two stations must remain stops";
                        }
                    } else if (action == "addType") {
                        const auto requested = message.string("serviceType").value_or("Custom");
                        const auto requested_type = requested == "Local" ? rail::RailServiceType::Local :
                            requested == "Express" ? rail::RailServiceType::Express :
                            requested == "Rapid" ? rail::RailServiceType::Rapid :
                            requested == "Freight" ? rail::RailServiceType::Freight :
                            rail::RailServiceType::Custom;
                        if (requested_type == rail::RailServiceType::Rapid &&
                            !game_session.is_unlocked(game::UnlockId::RapidRail)) {
                            edit.message = "Rapid service unlocks at the Town milestone";
                        } else {
                            edit = ui::apply_rail_service_edit(rail_network,
                                ui::AddRailServiceVariantEdit{service_id, requested_type});
                            if (edit.success) edit.message = "Rail service type added";
                        }
                    } else if (action == "deleteType") {
                        const auto siblings = std::count_if(rail_network.services().begin(),
                            rail_network.services().end(), [&](const auto& candidate) {
                                return candidate.line_id == service->line_id;
                            });
                        if (siblings <= 1) {
                            edit.message = "Delete the line instead of its last service type";
                        } else {
                            edit = ui::apply_rail_service_edit(rail_network,
                                ui::RemoveRailServiceEdit{service_id});
                            if (edit.success) {
                                edit.message = "Rail service type deleted";
                                managed_rail_service = 0U;
                            }
                        }
                    } else if (action == "deleteLine") {
                        const auto line_id = service->line_id;
                        edit = ui::apply_rail_service_edit(rail_network,
                            ui::RemoveRailLineEdit{line_id});
                        if (edit.success) {
                            edit.message = "Rail line deleted";
                            managed_rail_service = 0U;
                        }
                    } else if (action == "suspend") {
                        edit = ui::apply_rail_service_edit(rail_network, ui::SetRailStateEdit{
                            service_id, rail::RailOperatingState::Suspended});
                        if (edit.success) edit.message = "Rail service suspended";
                    } else if (action == "start") {
                        edit = commission_if_ready(service_id);
                    } else if (action == "toggle") {
                        // Compatibility for a staged legacy UI. Current clients
                        // send the intended state explicitly, avoiding a stale
                        // snapshot turning Suspend into an attempted restart.
                        edit = service->state == rail::RailOperatingState::Active ?
                            ui::apply_rail_service_edit(rail_network, ui::SetRailStateEdit{
                                service_id, rail::RailOperatingState::Suspended}) :
                            commission_if_ready(service_id);
                    } else if (action == "setFormation" || action == "setVehicle") {
                        const auto cars = static_cast<std::uint32_t>(message.number("cars").value_or(0.));
                        // setFormation is the legacy alias: keep the current
                        // vehicle when it offers that car count, otherwise
                        // fall back to the MTPX 1326 stock it used to imply.
                        std::string vehicle_type = message.string("vehicleType").value_or(service->vehicle_type);
                        if (action == "setFormation") {
                            const auto* current = rail::find_rail_vehicle_type(service->vehicle_type);
                            if (current == nullptr || !rail::rail_vehicle_supports_cars(*current, cars))
                                vehicle_type = std::string{rail::mtpx_1326_vehicle_type_id};
                        }
                        const auto* spec = rail::find_rail_vehicle_type(vehicle_type);
                        if (service->type == rail::RailServiceType::Freight || service->vehicle_asset != assets::AssetRevision{}) {
                            edit.message = "This service uses its own authored rolling stock";
                        } else if (spec == nullptr || spec->freight) {
                            edit.message = "Unknown rail vehicle type";
                        } else {
                            const auto before = rail_network.capture_persistent_state();
                            const bool running = service->state == rail::RailOperatingState::Active;
                            const auto status = rail_network.set_service_vehicle(service_id, vehicle_type, cars);
                            switch (status) {
                            case rail::RailServiceVehicleStatus::Applied:
                                edit.success = true;
                                edit.message = std::format("Rolling stock set to {}-{}", spec->label_en, cars);
                                break;
                            case rail::RailServiceVehicleStatus::UnsupportedCarCount:
                                edit.message = std::format("{} is not available with {} cars", spec->name_en, cars);
                                break;
                            case rail::RailServiceVehicleStatus::PlatformTooShortWhileRunning:
                                edit.message = "A stopping platform is too short for that formation; suspend the service or extend the platform first";
                                break;
                            default:
                                edit.message = "Could not change the rolling stock";
                                break;
                            }
                            // A running fleet is rebound on the next tick; refuse
                            // a change that would leave it unable to operate.
                            if (edit.success && running) {
                                const auto opening = rail_network.service_opening_status(service_id);
                                if (!opening.ready()) {
                                    std::string rollback_error;
                                    edit.success = false;
                                    edit.message = std::string(
                                        rail::rail_service_opening_status_message(opening.status));
                                    if (!rail_network.restore_persistent_state(before, &rollback_error))
                                        edit.message += "; rail service rollback failed: " + rollback_error;
                                }
                            }
                        }
                    } else if (action == "setStopPlatform") {
                        const auto index_value = message.number("stopIndex").value_or(-1.0);
                        const auto delta = message.number("delta").value_or(0.0);
                        if (!std::isfinite(index_value) || index_value < 0.0 ||
                            std::floor(index_value) != index_value ||
                            index_value >= static_cast<double>(service->stops.size())) {
                            edit.message = "Rail stop no longer exists";
                        } else {
                            const auto before = rail_network.capture_persistent_state();
                            const bool running = service->state == rail::RailOperatingState::Active;
                            const auto status = rail_network.set_stop_platform(service_id,
                                static_cast<std::size_t>(index_value), delta < 0.0 ? -1 : 1);
                            edit.success = status == rail::RailStopPlatformStatus::Applied;
                            edit.message = edit.success ? "Stopping track changed" :
                                status == rail::RailStopPlatformStatus::NoRoutableTrack ?
                                    "No other track of this station can be routed" : "Rail stop no longer exists";
                            if (edit.success && running) {
                                const auto opening = rail_network.service_opening_status(service_id);
                                if (!opening.ready()) {
                                    std::string rollback_error;
                                    edit.success = false;
                                    edit.message = std::string(
                                        rail::rail_service_opening_status_message(opening.status));
                                    if (!rail_network.restore_persistent_state(before, &rollback_error))
                                        edit.message += "; rail service rollback failed: " + rollback_error;
                                }
                            }
                        }
                    } else if (action == "setStationStop") {
                        const auto station_value = message.number("stationId").value_or(0.0);
                        const auto stop = message.boolean("stop").value_or(true);
                        const auto station_id = static_cast<rail::RailStationId>(station_value);
                        if (!stop && service->circular && !service->stops.empty() &&
                            service->stops.front() == station_id) {
                            edit.message = "The origin station is always a stop";
                        } else {
                            edit.success = rail_network.set_station_stop(service_id, station_id, stop);
                            edit.message = edit.success ? "Stopping pattern updated" :
                                "At least two stations must remain stops";
                        }
                    } else if (action == "duplicateType") {
                        const auto created = rail_network.duplicate_service(service_id);
                        edit.success = created != 0U;
                        edit.message = edit.success ? "Rail service type duplicated" :
                            "This service type cannot be duplicated";
                        if (edit.success) managed_rail_service = created;
                    } else if (action == "setReservationFactor") {
                        const auto factor = message.number("factor").value_or(1.0);
                        edit.success = rail_network.set_service_reservation_factor(service_id,
                            static_cast<std::uint32_t>(std::clamp(factor, 1.0, 10.0)));
                        edit.message = edit.success ? "Track reservation factor updated" :
                            "Could not change the track reservation factor";
                    } else if (action == "setTrainsets") {
                        const auto requested=message.number("trainsets").value_or(-1.0);
                        if (!app::station_extension_withdrawal_allowed(*service,requested)) {
                            edit.message="Suspend this service before explicitly withdrawing its trainsets";
                        } else {
                            edit=ui::apply_rail_service_edit(rail_network,ui::SetRailTrainsetsEdit{service_id,0U});
                            if (edit.success) edit.message="Trainsets explicitly withdrawn";
                        }
                    } else if (action == "trainsetsUp" || action == "trainsetsDown") {
                        const auto before = rail_network.capture_persistent_state();
                        const auto trainsets = action == "trainsetsUp" ?
                            service->assigned_trainsets + 1U :
                            service->assigned_trainsets == 0U ? 0U : service->assigned_trainsets - 1U;
                        if (trainsets == 0U && service->state == rail::RailOperatingState::Active)
                            (void)rail_network.set_service_state(service_id,
                                rail::RailOperatingState::Suspended);
                        edit = service->depot_id == 0U && trainsets != 0U ?
                            commission_if_ready(service_id, trainsets) :
                            ui::apply_rail_service_edit(rail_network, ui::SetRailTrainsetsEdit{
                                service_id, trainsets});
                        if (edit.success && trainsets != 0U) {
                            const auto opening = rail_network.service_opening_status(service_id);
                            if (!opening.ready()) {
                                std::string rollback_error;
                                edit.success = false;
                                edit.message = std::string(
                                    rail::rail_service_opening_status_message(opening.status));
                                if (!rail_network.restore_persistent_state(before, &rollback_error))
                                    edit.message += "; rail service rollback failed: " + rollback_error;
                            }
                        }
                    } else {
                        edit.message = "Unknown rail service action";
                    }
                    if (edit.success && (action == "trainsetsDown" || action == "setTrainsets"))
                        withdraw_unallocated_rail_vehicles(service_id);
                    if (edit.success && action == "setColor") ++rail_visual_invalidation;
                    rail_network.tick(utility_tick);
                    refresh_rail_demand();
                    if (station_extension_active) {
                        station_extension_preview=evaluate_station_extension(
                            station_extension_preview.station_id,station_extension_preview.cars);
                        player_ui.station_extension_valid=station_extension_preview.placement.valid;
                    }
                    ++station_extension_revision;
                    notification_feed.push(edit.message, edit.success ?
                        ui::NotificationSeverity::Info : ui::NotificationSeverity::Warning,
                        utility_tick);
                    preview_upload_required = true;
                    continue;
                }
                if (*type == "railLine") {
                    const auto action = message.string("action").value_or("");
                    const auto refresh_validation = [&] {
                        rail_line_validation = rail_line_builder.validate(rail_network);
                    };
                    if (action == "back") {
                        const auto result = rail_line_builder.remove_last_stop();
                        if (result.changed) {
                            refresh_validation();
                            rail_line_error = false;
                            const auto* draft = rail_line_builder.draft();
                            const auto count = draft != nullptr ? draft->stops.size() : 0U;
                            rail_line_message = count == 0U ?
                                "Select a station; click a coloured point to choose its track." :
                                count == 1U ? "Choose the next station (or a specific coloured track point)." :
                                "Add more stops or confirm the line.";
                            notification_feed.push("Removed last rail stop", ui::NotificationSeverity::Info, utility_tick);
                        } else if (!result.validation.issues.empty()) {
                            refresh_validation();
                            rail_line_error = true;
                            rail_line_message = std::string(rail::rail_line_issue_message(
                                result.validation.issues.front().code));
                        }
                    } else if (action == "cancel") {
                        rail_line_builder.clear();
                        rail_line_validation = {};
                        rail_line_message.clear();
                        rail_line_error = false;
                        player_ui.active_option = ui::UiControlId::RailTrack;
                        notification_feed.push("Rail line draft cancelled", ui::NotificationSeverity::Info, utility_tick);
                    } else if (action == "finish") {
                        // 完成 closes the drawn route back to its origin: the
                        // line tool always creates a circular service.
                        const auto result = rail_line_builder.finalize_circular(rail_network);
                        rail_line_validation = result.validation;
                        if (result.success()) {
                            managed_rail_service = result.service_id;
                            const auto before_commission = rail_network.capture_persistent_state();
                            auto commissioned = ui::auto_commission_rail_service(
                                rail_network, result.service_id);
                            if (commissioned.success) {
                                const auto opening = rail_network.service_opening_status(
                                    result.service_id);
                                if (!opening.ready()) {
                                    std::string rollback_error;
                                    commissioned.success = false;
                                    commissioned.message = std::string(
                                        rail::rail_service_opening_status_message(opening.status));
                                    if (!rail_network.restore_persistent_state(
                                            before_commission, &rollback_error))
                                        commissioned.message +=
                                            "; rail service rollback failed: " + rollback_error;
                                }
                            }
                            rail_network.tick(utility_tick);
                            refresh_rail_demand();
                            if (commissioned.success) {
                                (void)game_session.record_action(game::TutorialAction::RailServiceCreated, utility_tick);
                                audio_bridge.update_rail_service_count(rail_network.services().size(), utility_tick);
                                notification_feed.push("Rail line opened with one default trainset",
                                    ui::NotificationSeverity::Info, utility_tick);
                            } else {
                                notification_feed.push(commissioned.message,
                                    ui::NotificationSeverity::Warning, utility_tick);
                            }
                            player_ui.active_option = ui::UiControlId::RailTrack;
                            rail_line_validation = {};
                            rail_line_message.clear();
                            rail_line_error = false;
                        } else if (!result.validation.issues.empty()) {
                            rail_line_error = true;
                            rail_line_message = std::string(rail::rail_line_issue_message(
                                result.validation.issues.front().code));
                            notification_feed.push(rail_line_message, ui::NotificationSeverity::Warning, utility_tick);
                        }
                    }
                    preview_upload_required = true;
                    continue;
                }
                if (*type == "loadSave") {
                    if (const auto save_id = message.string("id"))
                        (void)load_save_id(*save_id);
                    continue;
                }
                if (*type == "deleteSave") {
                    if (const auto save_id = message.string("id")) {
                        // A writer must not recreate or rotate the selected
                        // entry while its recovery family is being removed.
                        (void)poll_background_autosave(true);
                        std::string delete_error;
                        ++load_status_revision;
                        if (save_manager.delete_save(*save_id, &delete_error)) {
                            load_status_state = "success";
                            load_status_message = "Save deleted";
                            load_status_detail.clear();
                            player_ui.saved_game_available =
                                save_manager.continue_save_id().has_value();
                            notification_feed.push("Save deleted",
                                ui::NotificationSeverity::Info, utility_tick);
                        } else {
                            load_status_state = "error";
                            load_status_message = "Unable to delete save";
                            load_status_detail = delete_error;
                            notification_feed.push("Unable to delete save",
                                ui::NotificationSeverity::Warning, utility_tick);
                        }
                    }
                    continue;
                }
                if (*type == "deleteAllSaves") {
                    // The browser presents three explicit confirmations. Stop
                    // the writer before deletion and close the active city on
                    // success so it cannot immediately recreate an autosave.
                    (void)poll_background_autosave(true);
                    std::string delete_error;
                    ++reset_status_revision;
                    if (save_manager.delete_all_saves(&delete_error)) {
                        reset_status_state = "success";
                        reset_status_message = "All save data deleted";
                        reset_status_detail.clear();
                        web_pause_menu_open = false;
                        game_active = false;
                        player_ui.screen = ui::UiScreen::MainMenu;
                        player_ui.speed = ui::SimulationSpeed::Paused;
                        player_ui.saved_game_available = false;
                        notification_feed.push("All save data deleted",
                            ui::NotificationSeverity::Info, utility_tick);
                        audio_system.emit(audio::make_audio_event(
                            audio::AudioEventType::MenuEnter, utility_tick));
                    } else {
                        reset_status_state = "error";
                        reset_status_message = "Unable to delete all save data";
                        reset_status_detail = delete_error;
                        notification_feed.push("Unable to delete all save data",
                            ui::NotificationSeverity::Warning, utility_tick);
                    }
                    continue;
                }
                if (*type == "focusBuilding") {
                    const building::BuildingReference reference{
                        static_cast<std::uint64_t>(message.number("id").value_or(0)),
                        static_cast<std::uint32_t>(message.number("generation").value_or(0))};
                    if (const auto* entity = std::as_const(parcel_buildings).find(reference)) {
                        if (const auto* parcel = std::as_const(parcel_buildings).find(entity->parcel)) {
                            const auto* environment = parcel->chunk_index < parcel_development_inputs.size() ?
                                &parcel_development_inputs[parcel->chunk_index] : nullptr;
                            const auto problem = ui::building_problem_kind(*entity, *parcel, environment,
                                parcel_buildings.road_utility_access(parcel->road_id),inspection_utility_rates(parcel,environment));
                            if (problem) apply_ui_control(ui::building_problem_view(problem));
                            player_ui.tool = ui::PlayerTool::Inspect;
                            world_selection.select({ui::SelectionKind::Building, entity->id, entity->generation});
                            player_ui.select(entity->id, entity->generation);
                            player_ui.context_panel_open = true;
                            camera.center_x = parcel->footprint.center_x; camera.center_y = parcel->footprint.center_z;
                            camera_velocity_x = camera_velocity_z = 0;
                            last_ui_build_time = std::chrono::steady_clock::time_point::min();
                        }
                    }
                    continue;
                }
                if (*type == "focusRoad") {
                    const auto id=static_cast<transport::RoadSegmentId>(message.number("segmentId").value_or(0));
                    const auto target=ui::road_focus_target(road_source,id);
                    if(!target) {
                        notification_feed.push("This road no longer exists. Open the latest traffic report.",ui::NotificationSeverity::Info,utility_tick);
                        continue;
                    }
                    if(train_cab_view){camera=train_cab_return_camera;train_cab_view=false;train_cab_previous_pose.reset(); train_cab_identity.reset(); train_cab_previous_eye_pose.reset(); train_cab_current_eye_pose.reset();}
                    apply_ui_control(ui::UiControlId::DataTransportation);
                    player_ui.tool=ui::PlayerTool::Inspect;
                    world_selection.select({ui::SelectionKind::Road,id,0U});
                    player_ui.select(id,0U);
                    selected=id;road_cache.set_selected(selected);
                    camera.center_x=target->x;camera.center_y=target->z;
                    camera.world_height=target->view_height;camera.pitch=1.05;
                    camera.target_height=terrain_heightfield.sample_render_height(target->x,target->z);
                    camera_velocity_x=camera_velocity_z=camera_zoom_velocity=0.0;
                    page_upload_required=preview_upload_required=true;
                    last_ui_build_time=std::chrono::steady_clock::time_point::min();
                    if(city_startup_self_test) {
                        const auto selection=world_selection.current();
                        if(selection.kind!=ui::SelectionKind::Road || selection.id!=id ||
                            !transport_view || transport_view_mode!=4U ||
                            player_ui.speed!=ui::SimulationSpeed::Paused)
                            throw std::runtime_error("City Feed road navigation state regression");
                        city_startup_road_focus_checked=true;
                        core::log_format(core::LogLevel::Info,"City Feed road navigation: selected {} at ({}, {}), traffic overlay active",id,camera.center_x,camera.center_y);
                    }
                    continue;
                }
                if (*type == "control") {
                    if (const auto name = message.string("name")) {
#if defined(METROPLEX_RMLUI_CONSTRUCTION_AVAILABLE)
                        if(rml_construction && (*name=="CloseContext" || *name=="OpenMenu" || *name=="CityScreen")) rml_construction->cancel();
#endif
                        if (const auto control = web_ui_control(*name)) apply_ui_control(*control);
                    }
                    continue;
                }
                if (*type == "stationModule") {
                    const auto action = message.string("action").value_or("");
                    // Recheck before every cast even though the web host also
                    // validates the strict action-specific message contract.
                    const auto integer = [&](std::string_view key, std::uint64_t maximum, bool zero = false)
                        -> std::optional<std::uint64_t> {
                        const auto value = message.number(key);
                        if (!value || !std::isfinite(*value) || std::floor(*value) != *value ||
                            *value < (zero ? 0.0 : 1.0) || *value > static_cast<double>(maximum)) return {};
                        return static_cast<std::uint64_t>(*value);
                    };
                    if (action == "cancel") cancel_station_module();
                    else {
                        const auto id = integer("stationId", std::numeric_limits<rail::RailStationId>::max());
                        if (!id) { reject_station_module("Invalid station identifier"); continue; }
                        if (action == "apply") {
                            const auto revision = integer("previewRevision", station_module_maximum_web_id);
                            if (revision) apply_station_module(static_cast<rail::RailStationId>(*id), *revision);
                            else reject_station_module("Invalid equipment preview revision");
                        } else if (action == "preview") {
                            const auto kind = integer("kind", 1U, true);
                            const auto slot = integer("slotId", std::numeric_limits<rail::RailStationModuleSlotId>::max());
                            if (kind && slot) begin_station_module({static_cast<rail::RailStationId>(*id),
                                app::StationModuleOperation::Place, static_cast<rail::RailStationModuleKind>(*kind),
                                static_cast<rail::RailStationModuleSlotId>(*slot), 0U});
                            else reject_station_module("Choose a supported equipment slot", "InvalidSlot");
                        } else if (action == "previewRemove") {
                            const auto module = integer("moduleId", station_module_maximum_web_id);
                            if (module) begin_station_module({static_cast<rail::RailStationId>(*id),
                                app::StationModuleOperation::Remove, rail::RailStationModuleKind::Shop, 0U, *module});
                            else reject_station_module("Invalid equipment identifier", "ModuleMissing");
                        } else reject_station_module("Unknown station equipment operation");
                    }
                    continue;
                }
                if (*type == "stationExtension") {
                    const auto action = message.string("action").value_or("");
                    if (action == "cancel") cancel_station_extension();
                    else {
                        const auto id = static_cast<rail::RailStationId>(message.number("stationId").value_or(0.0));
                        const auto cars = static_cast<std::uint32_t>(message.number("cars").value_or(0.0));
                        if (action == "preview") begin_station_extension(id, cars);
                        else if (action == "apply") apply_station_extension(id, cars,
                            static_cast<std::uint64_t>(message.number("previewRevision").value_or(0.0)));
                    }
                    continue;
                }
                if (*type == "networkUpgrade") {
                    const auto kind = message.string("kind").value_or("Road");
                    const bool enabled = message.boolean("enabled").value_or(true);
                    if (kind != "Road" && kind != "Track") continue;
                    if (kind == "Track" && !game_session.is_unlocked(game::UnlockId::Rail)) continue;
                    clear_player_views();
                    road_upgrade_mode = enabled && kind == "Road";
                    rail_upgrade_mode = enabled && kind == "Track";
                    road_upgrade_plan = {};
                    rail_upgrade_plan = {};
                    upgrade_reason = "SelectUpgradeTarget";
                    upgrade_valid = false;
                    upgrade_cost = upgrade_distance = 0.0;
                    player_ui.screen = ui::UiScreen::City;
                    player_ui.category = kind == "Road" ? ui::BuildCategory::Roads : ui::BuildCategory::Rail;
                    player_ui.tool = kind == "Road" ? ui::PlayerTool::Road : ui::PlayerTool::Rail;
                    if (kind == "Track") player_ui.active_option = ui::UiControlId::RailTrack;
                    player_ui.context_panel_open = true;
                    preview_upload_required = true;
                    continue;
                }
                if (*type == "assist") {
                    if (const auto name = message.string("name")) {
                        if (*name == "Anarchy") {
                            construction_anarchy = !construction_anarchy;
                            if (station_extension_active) {
                                station_extension_preview = evaluate_station_extension(
                                    station_extension_preview.station_id, station_extension_preview.cars);
                                player_ui.station_extension_valid = station_extension_preview.placement.valid;
                                ++station_extension_revision;
                                preview_upload_required = true;
                            }
                            if (station_module_active) {
                                station_module_preview = evaluate_station_module(station_module_preview.request);
                                ++station_module_revision;
                                preview_upload_required = true;
                            }
                            notification_feed.push(construction_anarchy ?
                                "Anarchy enabled: placement rules ignored; costs still apply" :
                                "Anarchy disabled: normal placement rules restored",
                                construction_anarchy ? ui::NotificationSeverity::Warning :
                                    ui::NotificationSeverity::Info,
                                utility_tick);
                        } else if (*name == "RailSnap") {
                            if (player_ui.category == ui::BuildCategory::Rail) rail_snap_enabled = !rail_snap_enabled;
                        } else if (*name == "FacilityPositionSnap") {
                            if (player_ui.category == ui::BuildCategory::Utilities)
                                utility_facility_position_snap_enabled = !utility_facility_position_snap_enabled;
                        } else if (*name == "FacilityAngleSnap") {
                            if (player_ui.category == ui::BuildCategory::Utilities)
                                utility_facility_angle_snap_enabled = !utility_facility_angle_snap_enabled;
                        } else if (*name == "Snap" || *name == "SnapMaster" || *name == "スナップ") {
                            if (player_ui.category == ui::BuildCategory::Utilities)
                                utility_facility_position_snap_enabled = !utility_facility_position_snap_enabled;
                            else road_tool.toggle_snapping();
                        }
                        else if (*name == "SnapNode") road_tool.toggle_node_snap();
                        else if (*name == "SnapSegment") road_tool.toggle_segment_snap();
                        else if (*name == "Angle" || *name == "SnapGuideline" || *name == "角度")
                            road_tool.toggle_guideline_snap();
                        else if (*name == "SnapOrthogonal") road_tool.toggle_orthogonal_snap();
                        else if (*name == "Length" || *name == "SnapLength" || *name == "長さ")
                            road_tool.toggle_length_snap();
                        else if (*name == "SnapGrid") road_tool.toggle_grid_snap();
                        else if (*name == "GridMode") {
                            if (player_ui.category == ui::BuildCategory::Zoning) {
                                zoning_tool.set_alignment_mode(land_use::ZoningAlignmentMode::Grid);
                                zoning_tool.set_cell_size(1.0);
                                zoning_tool.set_frontage_depth(zoning_frontage_depth);
                            }
                            else road_tool.toggle_grid_snap();
                        } else if (*name == "FreeMode") {
                            if (player_ui.category == ui::BuildCategory::Zoning) {
                                zoning_tool.set_alignment_mode(land_use::ZoningAlignmentMode::Free);
                                zoning_tool.set_cell_size(1.0);
                            }
                            else road_tool.set_mode(transport::RoadToolMode::Freeform);
                        }
                        else if (*name == "Brush") zoning_tool.set_mode(land_use::ZoningToolMode::Brush);
                        else if (*name == "Marquee") zoning_tool.set_mode(land_use::ZoningToolMode::Marquee);
                        else if (*name == "Fill") zoning_tool.set_mode(land_use::ZoningToolMode::Fill);
                        else if (*name == "Rotate") {
                            bool rotated = false;
                            if (civic_placement_mode && !direct_building_selection.empty()) {
                                app::rotate_direct_construction(std::numbers::pi_v<double> * .5,
                                    civic_placement_rotation, preview_upload_required);
                                rotated = true;
                            }
                            else if (prop_mode) {
                                prop_rotation = std::remainder(prop_rotation + std::numbers::pi_v<double>*.5,
                                    std::numbers::pi_v<double>*2);
                                rotated = true;
                            }
                            else if (utility_facility_mode) {
                                utility_facility_rotation += 3.14159265358979323846 * 0.5;
                                rotated = true;
                            }
                            else if (player_ui.category == ui::BuildCategory::Rail &&
                                (player_ui.active_option == ui::UiControlId::RailStation ||
                                    player_ui.active_option == ui::UiControlId::RailStationSurface ||
                                    player_ui.active_option == ui::UiControlId::RailStationElevated ||
                                    player_ui.active_option == ui::UiControlId::RailStationUnderground ||
                                    player_ui.active_option == ui::UiControlId::RailStationLocal ||
                                    player_ui.active_option == ui::UiControlId::RailStationCentral || player_ui.active_option == ui::UiControlId::RailStationIsland ||
                                    player_ui.active_option == ui::UiControlId::RailDepot)) {
                                rail_placement_rotation += 3.14159265358979323846 * 0.5;
                                rotated = true;
                            }
                            else if (civic_placement_mode) {
                                civic_placement_rotation += 3.14159265358979323846 * 0.5;
                                rotated = true;
                            }
                            if (rotated) preview_upload_required = true;
                        }
                        else if (*name == "Parallel" || *name == "並行") road_tool.toggle_parallel();
                        else if (*name == "RoadGrid")
                            road_tool.set_mode(transport::RoadToolMode::Grid);
                        else if (*name == "Straight") {
                            if (player_ui.category == ui::BuildCategory::Rail) {
                                rail_curve_mode = false;
                                rail_pending_start.reset();
                                rail_pending_start_snap.reset();
                                rail_pending_control.reset();
                            } else road_tool.set_mode(transport::RoadToolMode::Straight);
                        }
                        else if (*name == "Curve" || *name == "曲面") {
                            if (player_ui.category == ui::BuildCategory::Rail) {
                                rail_curve_mode = true;
                                rail_pending_start.reset();
                                rail_pending_start_snap.reset();
                                rail_pending_control.reset();
                            } else road_tool.set_mode(transport::RoadToolMode::Curve);
                        }
                        preview_upload_required = true;
                    }
                    continue;
                }
                if (*type == "speed") {
                    const auto value = message.number("value").value_or(1.0);
                    const auto rounded = static_cast<unsigned int>(std::clamp(
                        std::round(value), 0.0, 255.0));
                    const auto requested = static_cast<ui::SimulationSpeed>(rounded);
                    if (ui::valid_simulation_speed(requested))
                        player_commands.enqueue(ui::SetSimulationSpeedCommand{requested});
                    continue;
                }
                const auto scale_pointer = [&](std::string_view coordinate,
                    std::string_view extent, std::uint32_t native_extent) {
                    const double css_coordinate = message.number(coordinate).value_or(0.0);
                    const double css_extent = std::max(1.0,
                        message.number(extent).value_or(static_cast<double>(native_extent)));
                    return static_cast<std::int32_t>(std::lround(css_coordinate *
                        static_cast<double>(native_extent) / css_extent));
                };
                if (*type == "pointer") {
                    const auto phase = message.string("phase");
                    if (!phase) continue;
                    const auto x = scale_pointer("x", "viewportWidth", window.width());
                    const auto y = scale_pointer("y", "viewportHeight", window.height());
                    const auto button_value = message.number("button").value_or(0.0);
                    const auto button = static_cast<std::uint8_t>(std::clamp(button_value, 0.0, 2.0));
#if defined(METROPLEX_RMLUI_CONSTRUCTION_AVAILABLE)
                    if(rml_construction) {
                        const bool consumed=rml_construction->pointer(*phase,button,x,y);
                        if(*phase=="move" || *phase=="down") rml_world_hover=!consumed;
                        if(consumed) {window.inject_mouse_cancel(button,x,y); continue;}
                    }
#endif
                    if (web_world_input_blocked()) {
                        if (*phase == "up" || *phase == "cancel")
                            window.inject_mouse_cancel(button, x, y);
                        continue;
                    }
                    if (*phase == "move") window.inject_mouse_move(x, y);
                    else if (*phase == "cancel") window.inject_mouse_cancel(button, x, y);
                    else window.inject_mouse_button(button, *phase == "down", x, y);
                    continue;
                }
                if (*type == "wheel") {
#if defined(METROPLEX_RMLUI_CONSTRUCTION_AVAILABLE)
                    if(rml_construction && rml_construction->wheel(static_cast<float>(message.number("delta").value_or(0)),
                        scale_pointer("x","viewportWidth",window.width()),scale_pointer("y","viewportHeight",window.height())))continue;
#endif
                    if (web_world_input_blocked()) continue;
                    window.inject_mouse_move(
                        scale_pointer("x", "viewportWidth", window.width()),
                        scale_pointer("y", "viewportHeight", window.height()));
                    window.inject_mouse_wheel(static_cast<float>(
                        std::clamp(message.number("delta").value_or(0.0), -8.0, 8.0)));
                    continue;
                }
                if (*type == "key") {
                    const auto phase = message.string("phase");
                    const double key_value = message.number("key").value_or(0.0);
                    if (phase && key_value >= 0.0 && key_value <= 255.0 &&
                        (!web_world_input_blocked() || *phase == "up"))
                        window.inject_key(static_cast<std::uint8_t>(key_value), *phase == "down");
                }
            }
        };
        // A playable fixture is already a fully initialized game. Starting a
        // second blank game here would discard it just before the first frame.
        // Normal launch waits at the title screen. New Game and Continue are
        // explicit player actions; fixtures and acceptance modes initialize
        // their authored city through their own paths.
        if (ui_screenshot_view == L"selection" ||
            ui_screenshot_view == L"selection-analysis") {
            if (parcel_buildings.buildings().empty())
                throw std::runtime_error(
                    "selection UI screenshot requires at least one building");
            const auto residential = std::find_if(parcel_buildings.buildings().begin(),
                parcel_buildings.buildings().end(), [](const auto& candidate) {
                    return candidate.land_use == building::BuildingUse::Residential;
                });
            const auto& entity = residential != parcel_buildings.buildings().end() ?
                *residential : parcel_buildings.buildings().front();
            const ui::SelectionRef selection{
                ui::SelectionKind::Building, entity.id, entity.generation};
            world_selection.select(selection);
            player_ui.select(selection.id, selection.generation);
            player_ui.screen = ui::UiScreen::City;
            player_ui.tool = ui::PlayerTool::Inspect;
            player_ui.context_panel_open = false;
            player_ui.data_panel_open = false;
            page_upload_required = true;
        } else if (ui_screenshot_view == L"selection-road") {
            if (road_source.segments().empty())
                throw std::runtime_error(
                    "road selection UI screenshot requires at least one road");
            const ui::SelectionRef selection{ui::SelectionKind::Road,
                road_source.segments().front().id, 0U};
            world_selection.select(selection);
            player_ui.select(selection.id, selection.generation);
            player_ui.screen = ui::UiScreen::City;
            player_ui.tool = ui::PlayerTool::Inspect;
            player_ui.context_panel_open = false;
            player_ui.data_panel_open = false;
            page_upload_required = true;
        }
#endif
