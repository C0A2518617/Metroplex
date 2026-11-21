            if (props_self_test) {
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                if (frame_time - facility_test_start > std::chrono::seconds{40})
                    throw std::runtime_error("Props interaction test timed out");
                player_ui.speed=ui::SimulationSpeed::Paused;
                const auto x=static_cast<int>(window.width()/2), y=static_cast<int>(window.height()/2);
                window.inject_mouse_move(x,y);
                if (web_ui.ready() && frame_time>=facility_test_next) {
                    const auto click=[&](unsigned selector) {
                        if (!web_ui.exercise_test_construction_control(selector))
                            throw std::runtime_error("Props Web UI click failed");
                        ++facility_test_stage;
                        // Initial GPU uploads can make the frame timestamp old
                        // before this asynchronous DOM click is submitted.
                        facility_test_next=std::chrono::steady_clock::now()+
                            std::chrono::milliseconds{350};
                    };
                    if (facility_test_stage==0) {
                        camera.center_x=2500; camera.center_y=0; camera.world_height=22;
                        camera.pitch=.65; camera.yaw=0;
                        camera.target_height=terrain_heightfield.sample_render_height(camera.center_x,camera.center_y);
                        camera_velocity_x=camera_velocity_z=0;
                        click(20);
                        facility_test_category_primed=true;
                    } else if (facility_test_stage==1) {
                        if (facility_test_category_primed) {
                            // First click opens the construction tray; the same
                            // visible category control then selects its contents.
                            click(20);
                            --facility_test_stage;
                            facility_test_category_primed=false;
                        } else click(21+facility_test_case);
                    }
                    else if (facility_test_stage==2) {
                        if (!prop_mode || static_cast<unsigned>(*prop_mode)!=facility_test_case)
                            throw std::runtime_error("Props native selection mismatch");
                        window.inject_key('R',true); window.inject_key('R',false);
                        facility_test_stage=3;
                        facility_test_next=frame_time+std::chrono::milliseconds{100};
                    } else if (facility_test_stage==3) {
                        if (!prop_preview_valid) {
                            camera.center_x+=4;
                        } else {
                            window.inject_mouse_button(0,true,x,y); window.inject_mouse_button(0,false,x,y);
                            facility_test_stage=4;
                        }
                        facility_test_next=frame_time+std::chrono::milliseconds{200};
                    } else if (facility_test_stage==4) {
                        if (placed_props.size()!=facility_test_case+1 ||
                            std::abs(placed_props.back().rotation-std::remainder(
                                (facility_test_case+1)*std::numbers::pi_v<double>*.5,
                                std::numbers::pi_v<double>*2))>.001)
                            throw std::runtime_error("Props world placement/rotation failed");
                        if (++facility_test_case<5) {
                            camera.center_x+=4;
                            facility_test_stage=1;
                        } else { click(26); facility_test_stage=5; }
                    } else if (facility_test_stage==5) {
                        if (!prop_remove || !prop_remove_target)
                            throw std::runtime_error("Props remove preview failed");
                        window.inject_mouse_button(0,true,x,y); window.inject_mouse_button(0,false,x,y);
                        facility_test_stage=6; facility_test_next=frame_time+std::chrono::milliseconds{250};
                    } else if (facility_test_stage==6) {
                        if (placed_props.size()!=4) throw std::runtime_error("Props remove failed");
                        click(19);
                    } else if (facility_test_stage==7) {
                        if (prop_mode || prop_remove) throw std::runtime_error("Props cancellation failed");
                        click(27);
                    } else if (facility_test_stage==8) {
                        if (!camera.high_resolution) throw std::runtime_error("Hi-Res did not enable");
                        click(27);
                    } else if (facility_test_stage==9) {
                        if (camera.high_resolution) throw std::runtime_error("Hi-Res did not disable");
                        camera.center_x=2506; camera.center_y=0; camera.world_height=26;
                        facility_test_stage=10;
                        facility_test_next=frame_time+std::chrono::milliseconds{400};
                    } else if (facility_test_stage==10) {
                        (void)renderer.request_frame_capture(runtime_paths.user_data_root / "props-regression.bmp");
                        facility_test_stage=11;
                        facility_test_next=frame_time+std::chrono::milliseconds{500};
                    } else if (facility_test_stage==11) {
                        click(20);
                    } else if (facility_test_stage==12) {
                        camera.center_x=2600; camera.center_y=0;
                        click(23);
                    } else if (facility_test_stage==13) {
                        props_test_x=camera.center_x; props_test_z=camera.center_y;
                        props_test_rotation=prop_rotation;
                        window.inject_mouse_button(2,true,x,y);
                        window.inject_mouse_move(x+60,y);
                        window.inject_mouse_button(2,false,x+60,y);
                        ++facility_test_stage;
                        facility_test_next=frame_time+std::chrono::milliseconds{200};
                    } else if (facility_test_stage==14) {
                        if (!prop_mode || std::abs(camera.center_x-props_test_x)>.001 ||
                            std::abs(camera.center_y-props_test_z)>.001 ||
                            std::abs(prop_rotation-std::remainder(props_test_rotation+.6,std::numbers::pi_v<double>*2))>.001)
                            throw std::runtime_error("Right-drag must rotate prop without panning or cancelling");
                        props_test_rotation=prop_rotation;
                        window.inject_mouse_button(1,true,x,y);
                        window.inject_mouse_move(x+20,y);
                        window.inject_mouse_button(1,false,x+20,y);
                        ++facility_test_stage;
                        facility_test_next=frame_time+std::chrono::milliseconds{200};
                    } else if (facility_test_stage==15) {
                        if (std::hypot(camera.center_x-props_test_x,camera.center_y-props_test_z)<.1 ||
                            std::abs(prop_rotation-props_test_rotation)>.001)
                            throw std::runtime_error("Middle-drag must pan, not rotate prop");
                        click(28);
                    } else if (facility_test_stage==16) {
                        if (!prop_row_mode || !prop_preview_valid) throw std::runtime_error("Row mode not ready");
                        props_test_count=placed_props.size();
                        window.inject_mouse_button(0,true,x,y); window.inject_mouse_button(0,false,x,y);
                        ++facility_test_stage;
                        facility_test_next=frame_time+std::chrono::milliseconds{200};
                    } else if (facility_test_stage==17) {
                        if (!prop_row_start || placed_props.size()!=props_test_count)
                            throw std::runtime_error("Row first click must anchor without placing");
                        camera.center_x+=10;
                        ++facility_test_stage;
                        facility_test_next=frame_time+std::chrono::milliseconds{200};
                    } else if (facility_test_stage==18) {
                        props_test_row_count=prop_candidates.size();
                        if (!prop_preview_valid || props_test_row_count<3)
                            throw std::runtime_error("Row preview failed");
                        window.inject_mouse_button(0,true,x,y); window.inject_mouse_button(0,false,x,y);
                        ++facility_test_stage;
                        facility_test_next=frame_time+std::chrono::milliseconds{200};
                    } else if (facility_test_stage==19) {
                        (void)renderer.request_frame_capture(runtime_paths.user_data_root / "props-row-regression.bmp");
                        if (prop_row_start || placed_props.size()!=props_test_count+props_test_row_count)
                            throw std::runtime_error("Row second click did not commit preview count");
                        for (std::size_t i=props_test_count+1;i<placed_props.size();++i)
                            if (std::abs(std::hypot(placed_props[i].x-placed_props[i-1].x,
                                placed_props[i].z-placed_props[i-1].z)-prop_spacing)>.001)
                                throw std::runtime_error("Live row spacing mismatch");
                        camera.center_x+=10;
                        ++facility_test_stage;
                        facility_test_next=frame_time+std::chrono::milliseconds{200};
                    } else if (facility_test_stage==20) {
                        window.inject_mouse_button(0,true,x,y); window.inject_mouse_button(0,false,x,y);
                        ++facility_test_stage;
                        facility_test_next=frame_time+std::chrono::milliseconds{200};
                    } else if (facility_test_stage==21) {
                        if (!prop_row_start) throw std::runtime_error("Second row did not anchor");
                        window.inject_mouse_button(2,true,x,y); window.inject_mouse_button(2,false,x,y);
                        ++facility_test_stage;
                        facility_test_next=frame_time+std::chrono::milliseconds{200};
                    } else if (facility_test_stage==22) {
                        if (prop_row_start || !prop_mode || placed_props.size()!=props_test_count+props_test_row_count)
                            throw std::runtime_error("Right-click row cancellation failed");
                        click(29);
                    } else if (facility_test_stage==23) {
                        if (prop_row_mode) throw std::runtime_error("Return to single placement failed");
                        click(30);
                    } else if (facility_test_stage==24) {
                        if (std::abs(prop_rotation-std::remainder(props_test_rotation+std::numbers::pi_v<double>*.5,
                            std::numbers::pi_v<double>*2))>.001)
                            throw std::runtime_error("Props rotate assist failed");
                        click(31);
                    } else if (facility_test_stage==25) {
                        if (!photo_mode) throw std::runtime_error("Photo mode did not enable");
                        click(31);
                    } else if (facility_test_stage==26) {
                        if (photo_mode) throw std::runtime_error("Photo mode did not disable");
                        if (!web_ui.exercise_photo_controls_for_test(0)) throw std::runtime_error("Photo panel action failed");
                        ++facility_test_stage; facility_test_next=frame_time+std::chrono::milliseconds{400};
                    } else if (facility_test_stage==27) {
                        if (!photo_mode) throw std::runtime_error("Shift Photo did not enable photo mode");
                        if (!web_ui.exercise_photo_controls_for_test(1)) throw std::runtime_error("Photo settings action failed");
                        ++facility_test_stage; facility_test_next=frame_time+std::chrono::milliseconds{400};
                    } else if (facility_test_stage==28) {
                        if (photo_autofocus || photo_manual_depth!=345 || photo_sharp_range!=72 ||
                            std::abs(photo_blur-.65F)>.001F || std::abs(photo_grade-.4F)>.001F ||
                            !forced_time_of_day || std::abs(*forced_time_of_day-(5.0F+37.0F/60.0F))>.001F)
                            throw std::runtime_error("Live photo lens/time controls did not reach renderer state");
                        if (!web_ui.exercise_photo_controls_for_test(2)) throw std::runtime_error("Photo focus action failed");
                        ++facility_test_stage; facility_test_next=frame_time+std::chrono::milliseconds{400};
                    } else if (facility_test_stage==29 || facility_test_stage==30) {
                        if (!photo_autofocus || std::abs(photo_cursor_uv[0]-.25F)>.002F || std::abs(photo_cursor_uv[1]-.7F)>.002F)
                            throw std::runtime_error("Photo cursor focus/UI hold failed");
                        if (!web_ui.exercise_photo_controls_for_test(facility_test_stage==29?3:4)) throw std::runtime_error("Photo panel hold/close action failed");
                        ++facility_test_stage; facility_test_next=frame_time+std::chrono::milliseconds{400};
                    } else if (facility_test_stage==31) {
                        if (forced_time_of_day) throw std::runtime_error("Photo clock resume failed");
                        if (!web_ui.exercise_photo_controls_for_test(5)) throw std::runtime_error("ProCamera controls action failed");
                        ++facility_test_stage; facility_test_next=frame_time+std::chrono::milliseconds{400};
                    } else if (facility_test_stage==32) {
                        if (!photo_mode || weather_state != graphics::WeatherState::Rain ||
                            std::abs(camera.vertical_fov * 57.29577951308232 - 68.0) > .01 ||
                            std::abs(camera.yaw * 57.29577951308232 - 135.0) > .01 ||
                            std::abs(camera.pitch * 57.29577951308232 - 50.0) > .01 ||
                            std::abs(visual_tuning.get(graphics::VisualTuningId::ColorContrast) - 1.25F) > .001F ||
                            std::abs(visual_tuning.get(graphics::VisualTuningId::ColorSaturation) - .4F) > .001F ||
                            std::abs(visual_tuning.get(graphics::VisualTuningId::ColorTemperature) - .5F) > .001F ||
                            std::abs(visual_tuning.get(graphics::VisualTuningId::ColorVignette) - .5F) > .001F ||
                            std::abs(visual_tuning.get(graphics::VisualTuningId::ColorGrain) - .35F) > .001F)
                            throw std::runtime_error("ProCamera weather/camera/color controls did not reach renderer state");
                        if (!web_ui.exercise_photo_controls_for_test(6)) throw std::runtime_error("ProCamera exit action failed");
                        ++facility_test_stage; facility_test_next=frame_time+std::chrono::milliseconds{400};
                    } else if (facility_test_stage==33) {
                        if (photo_mode || weather_state != graphics::WeatherState::Clear)
                            throw std::runtime_error("ProCamera exit/weather reset failed");
                        const auto saved = capture_city_state();
                        if (saved.world.placed_props.size()!=placed_props.size() ||
                            !world::valid_props(saved.world.placed_props))
                            throw std::runtime_error("Props missing from live city save snapshot");
                        core::log(core::LogLevel::Info,"Props/ProCamera regression passed: placement, save, extended detail, live lens/time, cursor autofocus/UI hold, weather, camera, color and exit");
                        break;
                    }
                }
#else
                throw std::runtime_error("Props regression requires Web UI");
#endif
            }
            if (facility_preview_self_test) {
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                if (frame_time - facility_test_start > std::chrono::seconds{35})
                    throw std::runtime_error("100K facility selection test timed out");
                if (!web_ui_enabled)
                    throw std::runtime_error("100K facility test requires the actual Web UI");
                player_ui.speed = ui::SimulationSpeed::Paused;
                constexpr std::array facility_cases{ui::UtilityFacilityKind::OilPowerPlant,
                    ui::UtilityFacilityKind::MegaSolar, ui::UtilityFacilityKind::WaterPlant,
                    ui::UtilityFacilityKind::SewagePlant,ui::UtilityFacilityKind::Landfill,
                    ui::UtilityFacilityKind::WasteIncinerator,ui::UtilityFacilityKind::PocketPark,
                    ui::UtilityFacilityKind::StationPlaza};
                constexpr std::array facility_selectors{15U,16U,17U,18U,33U,34U,36U,37U};
                // Waste facilities live in the Build tray's Other tab. The
                // bulldozer is now a direct demolition tool, so open any
                // Build category before selecting the Other tab below.
                constexpr std::array facility_category_selectors{88U,88U,89U,89U,88U,88U,91U,91U};
                // Exercise the surface that actually owns construction input.
                // Retained mode hides the legacy toolbar; clicking those DOM
                // selectors would never open the shipped native tray.
                const auto retained_click = [&](std::string_view target) {
#if defined(METROPLEX_RMLUI_CONSTRUCTION_AVAILABLE)
                    if (rml_construction) {
                        const auto layout = rml_construction->inspect_layout();
                        const auto control = std::find_if(layout.begin(), layout.end(), [&](const auto& element) {
                            return (element.id == target || element.label == target) && element.visible &&
                                element.width > 0 && element.height > 0;
                        });
                        if (control == layout.end()) return false;
                        const int x = static_cast<int>(control->x + control->width * .5F);
                        const int y = static_cast<int>(control->y + control->height * .5F);
                        if (control->id.starts_with("item-")) {
                            const auto list = std::find_if(layout.begin(), layout.end(), [](const auto& element) {
                                return element.id == "items" && element.visible;
                            });
                            if (list != layout.end() && (y <= list->y || y >= list->y + list->height ||
                                    control->center_hit != "button:" + control->id)) {
                                // Outer bounds include scrollbar space. Scroll
                                // until the requested button itself wins the
                                // actual center hit test, not a clipping slider.
                                const int scroll_x = static_cast<int>(list->x + list->width * .5F);
                                const int scroll_y = static_cast<int>(list->y + list->height * .5F);
                                (void)rml_construction->pointer("move", 0U, scroll_x, scroll_y);
                                const float delta = y >= list->y + list->height * .5F ? -1.F : 1.F;
                                if (!rml_construction->wheel(delta, scroll_x, scroll_y))
                                    throw std::runtime_error("facility retained item list is not scrollable/hittable");
                                core::log_format(core::LogLevel::Info,
                                    "Facility retained scroll: case={} item={} center_y={} clip_top={} clip_bottom={} hit={} delta={}",
                                    facility_test_case, control->id, y, list->y, list->y + list->height, control->center_hit, delta);
                                return false; // Next rendered layout owns the new tile position.
                            }
                        }
                        if (control->center_hit != "button:" + control->id) return false;
                        if (x < 0 || y < 0 || x >= static_cast<int>(window.width()) || y >= static_cast<int>(window.height()))
                            throw std::runtime_error("facility retained control is outside the viewport");
                        const bool down = rml_construction->pointer("down", 0U, x, y);
                        const bool up = rml_construction->pointer("up", 0U, x, y);
                        core::log_format(core::LogLevel::Info,
                            "Facility retained click: case={} stage={} id={} label={} point=({}, {}) down={} up={}",
                            facility_test_case, facility_test_stage, control->id, control->label, x, y, down, up);
                        return down && up;
                    }
#else
                    (void)target;
#endif
                    return false;
                };
                bool retained_facility_test = false;
#if defined(METROPLEX_RMLUI_CONSTRUCTION_AVAILABLE)
                retained_facility_test = rml_construction != nullptr;
#endif
                constexpr std::array retained_facility_items{"火力発電所", "太陽光発電", "給水施設", "下水処理場",
                    "埋立地", "ごみ発電施設", "ポケットパーク", "駅前広場"};
                if (web_ui.hud_ready() && frame_time >= facility_test_next) {
                    const auto exercise = [&](std::uint32_t selector, std::string_view retained_target) {
                        if (retained_facility_test) {
                            // Layout becomes actionable on its first rendered
                            // frame, after the HUD has published its dock bounds.
                            if (!retained_click(retained_target)) return false;
                        } else if (!web_ui.exercise_test_construction_control(selector))
                            throw std::runtime_error("facility Web UI selector request failed");
                        // Measure settling from ExecuteScript submission rather
                        // than the timestamp sampled before first-frame uploads.
                        facility_test_next = std::chrono::steady_clock::now() +
                            std::chrono::milliseconds{250};
                        ++facility_test_stage;
                        return true;
                    };
                    if (facility_test_stage == 0U) {
                        if (exercise(facility_category_selectors[facility_test_case],
                            facility_test_case >= 6U ? "地価" : "供給"))
                            facility_test_category_primed = true;
                    } else if (facility_test_stage == 1U) {
                        if (facility_test_category_primed) {
                            // Opening the tray and choosing its category are
                            // distinct player actions. Waste needs the visible
                            // Other tab after entering through the Power bar.
                            if (exercise(facility_test_case == 4U || facility_test_case == 5U ?
                                    92U : facility_category_selectors[facility_test_case],
                                    facility_test_case >= 6U ? "公園" : facility_test_case >= 4U ? "ごみ" :
                                    facility_test_case >= 2U ? "上下水道" : "電気")) {
                                --facility_test_stage;
                                facility_test_category_primed = false;
                            }
                        } else {
                            facility_test_build = facility_preview_builds;
                            if (exercise(facility_selectors[facility_test_case], retained_facility_items[facility_test_case])) {
                                // A real retained click leaves its pointer over
                                // the tray. Move back to the world before asking
                                // for the placement ghost, as a player does.
                                const int x = static_cast<int>(window.width() / 2U);
                                const int y = static_cast<int>(window.height() / 2U);
                                window.inject_mouse_move(x, y);
#if defined(METROPLEX_RMLUI_CONSTRUCTION_AVAILABLE)
                                if (rml_construction) (void)rml_construction->pointer("move", 0U, x, y);
#endif
                            }
                        }
                    } else if (facility_test_stage == 2U) {
                        if (utility_facility_mode != facility_cases[facility_test_case] ||
                            facility_preview_builds <= facility_test_build)
                            throw std::runtime_error(std::format(
                                "facility selection did not produce its preview: case={} expected={} actual={} builds={} previous={} retained={}",
                                facility_test_case, static_cast<unsigned>(facility_cases[facility_test_case]),
                                utility_facility_mode ? static_cast<int>(*utility_facility_mode) : -1,
                                facility_preview_builds, facility_test_build, retained_facility_test));
                        const auto expected_mode=!utility_facility_gameplay_spec(facility_cases[facility_test_case]).utility_network ? UtilityMode::Road :
                            facility_cases[facility_test_case]==ui::UtilityFacilityKind::WaterPlant ? UtilityMode::Water :
                            facility_cases[facility_test_case]==ui::UtilityFacilityKind::SewagePlant ? UtilityMode::Sewage : UtilityMode::Power;
                        if(utility_mode!=expected_mode || player_ui.overlay!=utility_overlay_for_mode(expected_mode))
                            throw std::runtime_error("facility selected the wrong information network");
                        if(player_ui.data_panel_open!=(expected_mode!=UtilityMode::Road))
                            throw std::runtime_error("non-network facility retained an unrelated data panel");
                        facility_test_frame = rendered_frames;
                        facility_test_stage = 3U;
                    } else if (facility_test_stage == 3U) {
                        // Move across the real placement/render path for 20 frames.
                        const auto moved = rendered_frames - facility_test_frame;
                        window.inject_mouse_move(static_cast<int>(window.width() / 2U + moved * 2U),
                            static_cast<int>(window.height() / 2U));
                        if (moved >= 20U) {
                            if (facility_preview_builds < facility_test_build + 20U ||
                                facility_preview_vertices == 0U || facility_preview_vertices > 200000U ||
                                full_building_overlay_builds != 0U)
                                throw std::runtime_error("facility preview rebuilt full-city geometry or stopped updating");
                            core::log_format(core::LogLevel::Info,
                                "100K facility test: kind={} vertices={} max_build_ms={:.3f}",
                                static_cast<unsigned>(facility_cases[facility_test_case]),
                                facility_preview_vertices, facility_preview_max_ms);
                            // Run Escape through the Web document so its visible tray
                            // closes and the validated native key bridge cancels the
                            // authoritative placement in the same player action.
                            if (!(retained_facility_test ? retained_click("close") :
                                    web_ui.exercise_escape_key_for_test()))
                                throw std::runtime_error("facility Web UI Escape request failed");
                            facility_test_next = frame_time + std::chrono::milliseconds{250};
                            ++facility_test_stage;
                        }
                    } else if (facility_test_stage == 4U) {
                        // ExecuteScript and the WebView/native bridge complete on
                        // separate pumps. Wait for the authoritative Escape receipt;
                        // the enclosing test timeout still catches a lost cancel.
                        if (!utility_facility_mode) {
                            if (++facility_test_case == facility_cases.size()) {
                                if (facility_preview_max_ms > 1500.0)
                                    throw std::runtime_error("facility preview exceeded responsiveness limit");
                                core::log_format(core::LogLevel::Info,
                                    "100K facility regression passed: {} selections/moves/cancellations, {} previews, zero full-building overlays",
                                    facility_test_case, facility_preview_builds);
                                break;
                            }
                            facility_test_stage = 0U;
                        }
                    }
                }
#else
                throw std::runtime_error("facility test requires Web UI build");
#endif
            }
            if (experience_acceptance) {
                const auto population = utility_world.total_population();
                const auto completed = parcel_buildings.completed_residential_capacity_by_chunk();
                const auto capacity_people = std::accumulate(completed.begin(), completed.end(), 0.0) *
                    visual_housing.config().residents_per_unit;
                if (static_cast<double>(population) > capacity_people)
                    throw std::runtime_error("experience population exceeds completed physical homes");
                if (!experience.zones_queued && !road_source.segments().empty()) {
                    // Use the same road-aligned cells as the real paint tool.
                    // A single large rectangle is not a row of frontage cells.
                    const auto cells = land_use::build_complete_roadside_zoning_grid(road_source,
                        {.frontage_depth = 12.0});
                    ui::ApplyZoneCommand homes{}, shops{};
                    homes.density = 1;
                    shops.density = 1;
                    shops.type = land_use::ZoningDesignationType::Commercial;
                    for (const auto& cell : cells) {
                        const auto center = land_use::zoning_rect_center(cell);
                        if (experience_course &&
                            std::abs(center.z - experience.origin.y) > 48.0) continue;
                        if (center.z > soak_camera_origin.center_y) homes.areas.push_back(cell);
                        else shops.areas.push_back(cell);
                    }
                    if (homes.areas.empty() || shops.areas.empty())
                        throw std::runtime_error("experience road produced no usable zoning cells");
                    homes.area = homes.areas.front();
                    shops.area = shops.areas.front();
                    player_commands.enqueue(homes);
                    player_commands.enqueue(shops);
                    experience.zones_queued = true;
                }
                if (experience_course && experience.zones_queued &&
                    !experience.support_road_queued) {
                    ui::BuildRoadCommand support_road{};
                    support_road.request.points = {
                        {experience.origin.x - 210.0, experience.origin.y + 220.0},
                        {experience.origin.x + 210.0, experience.origin.y + 220.0}};
                    player_commands.enqueue(std::move(support_road));
                    experience.support_road_queued = true;
                    core::log(core::LogLevel::Info,
                        "Experience course: queued normal-cost unzoned service road");
                }
                if (population > 0U && experience.first_resident_tick == 0U)
                    experience.first_resident_tick = utility_tick;
                if (perf_accumulator.wall_seconds >= experience.next_report) {
                    experience.next_report = perf_accumulator.wall_seconds + 10.0;
                    core::log_format(core::LogLevel::Info,
                        "Experience growth: tick={} population={} housing={} buildings={} roads={} parcels={} cash={} balance={} gateways={}",
                        utility_tick, population, parcel_buildings.metrics().residential_capacity,
                        parcel_buildings.buildings().size(), road_source.segments().size(),
                        parcel_buildings.parcels().size(), visual_finance.cash_balance(),
                        visual_finance.metrics().operating_balance, visual_goods.metrics().connected_gateways);
                    if (!parcel_buildings.buildings().empty()) {
                        const auto& first_home = parcel_buildings.buildings().front();
                        const auto* first_parcel = std::as_const(parcel_buildings).find(first_home.parcel);
                        if (first_parcel && first_parcel->chunk_index < visual_housing.chunks().size()) {
                            const auto index = first_parcel->chunk_index;
                            const auto receiving = land_use::cap_receiving_capacity_to_completed_housing(
                                visual_housing.receiving_capacity_people(), completed,
                                utility_world, visual_housing.config().residents_per_unit);
                            core::log_format(core::LogLevel::Info,
                                "Experience first home: id={} lifecycle={} condition={} started={} duration={} completed={} housing={} receiving={} migrated={} cost={} external={}",
                                first_home.id, static_cast<unsigned>(first_home.lifecycle), first_home.condition,
                                first_home.construction_started_tick, first_home.construction_duration,
                                completed[index], visual_housing.chunks()[index].residential_capacity,
                                receiving[index], visual_migration.last_metrics().external_in_population,
                                first_home.construction_cost, first_home.external_bootstrap_financed);
                        }
                    }
                    for (std::size_t reason = 1; reason < current_development_rejections.size(); ++reason) {
                        if (current_development_rejections[reason] == 0U) continue;
                        core::log_format(core::LogLevel::Info,
                            "Experience development blocker: reason={} parcels={}",
                            reason, current_development_rejections[reason]);
                    }
                }
                if (!experience.reloaded && population > 0U && utility_tick >= game_session.rules().ticks_per_month) {
                    const auto tutorial_before = game_session.tutorial();
                    const double cash_before = visual_finance.cash_balance();
                    if (!save_active_city()) throw std::runtime_error("experience manual save failed");
                    const auto id = save_manager.continue_save_id();
                    if (!id || !load_save_id(*id)) throw std::runtime_error("experience reload failed");
                    const auto& tutorial_after = game_session.tutorial();
                    if (utility_world.total_population() != population || visual_finance.cash_balance() != cash_before ||
                        tutorial_before.current != tutorial_after.current || tutorial_before.active != tutorial_after.active ||
                        tutorial_before.observed_actions != tutorial_after.observed_actions)
                        throw std::runtime_error("experience reload lost population, cash or tutorial progress");
                    experience.saved_population = population;
                    experience.reloaded = true;
                    // A load intentionally restores paused/normal speed. Resume
                    // the requested, player-selectable speed for the soak.
                    player_ui.speed = perf_fixed_speed == 100U ? ui::SimulationSpeed::Hundred :
                        perf_fixed_speed == 10U ? ui::SimulationSpeed::Ten :
                        perf_fixed_speed == 2U ? ui::SimulationSpeed::Two : ui::SimulationSpeed::One;
                    core::log(core::LogLevel::Info, "Experience acceptance: manual save/reload preserved active tutorial after month one");
                }
                if (experience_course &&
                    experience.course_stage != ExperienceCourseStage::Completed) {
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                    using CourseStage = ExperienceCourseStage;
                    const double elapsed = perf_accumulator.wall_seconds;
                    // The automated course owns a stationary centre-screen
                    // world pointer, just like the props acceptance test.
                    // Reassert it after pumping real HWND/WebView messages:
                    // one hover at camera reposition is otherwise overwritten
                    // by an unrelated host mouse move while awaiting a preview.
                    // This does not bypass placement rules or input capture.
                    window.inject_mouse_move(static_cast<std::int32_t>(window.width() / 2U),
                        static_cast<std::int32_t>(window.height() / 2U));
                    const auto advance_course = [&](CourseStage next,
                        double delay = 0.30) {
                        experience.course_stage = next;
                        experience.course_stage_started = elapsed;
                        experience.course_next_action = elapsed + delay;
                        core::log_format(core::LogLevel::Info,
                            "Experience course stage: {} tutorial={} substep={} population={} cash={}",
                            experience_course_stage_name(next),
                            static_cast<unsigned>(game_session.tutorial().current),
                            game_session.tutorial().substep, population,
                            visual_finance.cash_balance());
                    };
                    const auto click_course_control = [&](std::uint32_t selector,
                        CourseStage next, double delay = 0.40) {
                        if (!web_ui.exercise_test_construction_control(selector)) return false;
                        ++experience.ui_actions;
                        advance_course(next, delay);
                        return true;
                    };
                    const auto move_course_cursor = [&](transport::RoadWorldPosition point,
                        CourseStage next, double delay = 0.55) {
                        camera.center_x = point.x;
                        camera.center_y = point.y;
                        camera.world_height = 80.0;
                        camera.distance = 144.0;
                        camera.yaw = 0.0;
                        camera.pitch = 0.72;
                        // A save/load preserves the product camera's smoothed
                        // focus elevation. Re-centering only X/Z leaves the
                        // centre ray aimed tens of metres beyond the requested
                        // ground point until that smoothing converges. Pin the
                        // harness camera to the real terrain at the target so
                        // this and every later placement click use the same
                        // world point the state machine requested.
                        camera.target_height = static_cast<double>(
                            terrain_heightfield.sample_render_height(point.x, point.y));
                        camera_velocity_x = 0.0;
                        camera_velocity_z = 0.0;
                        camera_zoom_velocity = 0.0;
                        graphics::sanitize_camera(camera);
                        window.inject_mouse_move(static_cast<std::int32_t>(window.width() / 2U),
                            static_cast<std::int32_t>(window.height() / 2U));
                        advance_course(next, delay);
                    };
                    const auto click_course_world = [&](CourseStage next,
                        double delay = 0.35) {
                        const auto x = static_cast<std::int32_t>(window.width() / 2U);
                        const auto y = static_cast<std::int32_t>(window.height() / 2U);
                        window.inject_mouse_button(0U, true, x, y);
                        window.inject_mouse_button(0U, false, x, y);
                        ++experience.world_clicks;
                        advance_course(next, delay);
                    };
                    const bool natural_wait = experience.course_stage ==
                        CourseStage::AwaitNaturalCity;
                    const double course_timeout = natural_wait ? 300.0 :
                        (experience.course_stage == CourseStage::AwaitWebUi ? 30.0 : 20.0);
                    if (elapsed - experience.course_stage_started > course_timeout) {
                        throw std::runtime_error(std::format(
                            "experience course timed out at {} (tutorial={} substep={} population={} civic_unlock={} rail_unlock={} civics={} stations={} depots={} rail_edges={} services={} tool={} option={} civic_preview={} station_preview={} station_reason={} station_cursor=({}, {}) depot_preview={} depot_reason={} rail_pending={} line_active={} line_ready={})",
                            experience_course_stage_name(experience.course_stage),
                            static_cast<unsigned>(game_session.tutorial().current),
                            game_session.tutorial().substep, population,
                            game_session.is_unlocked(game::UnlockId::CivicServices),
                            game_session.is_unlocked(game::UnlockId::Rail),
                            visual_civic.facilities().size(), rail_network.stations().size(),
                            rail_network.depots().size(), rail_network.edges().size(),
                            rail_network.services().size(), static_cast<unsigned>(player_ui.tool),
                            static_cast<unsigned>(player_ui.active_option),
                            civic_placement_preview.valid,
                            rail_station_placement_preview.valid,
                            rail_station_placement_preview.reason, window.mouse_x(), window.mouse_y(),
                            rail_depot_placement_preview.valid,
                            rail_depot_placement_preview.reason, rail_pending_start.has_value(),
                            rail_line_builder.active(), rail_line_validation.can_finalize()));
                    }
                    if (elapsed >= experience.course_next_action) {
                        switch (experience.course_stage) {
                        case CourseStage::AwaitWebUi:
                            if (web_ui.ready()) {
                                window.inject_key('W', true);
                                advance_course(CourseStage::CameraPanDown, 0.30);
                            }
                            break;
                        case CourseStage::CameraPanDown:
                            window.inject_key('W', false);
                            advance_course(CourseStage::CameraPanUp, 0.20);
                            break;
                        case CourseStage::CameraPanUp:
                            window.inject_mouse_wheel(120.0F);
                            advance_course(CourseStage::CameraZoom, 0.35);
                            break;
                        case CourseStage::CameraZoom:
                            if (game_session.tutorial().completed_steps[0])
                                advance_course(CourseStage::OpenPowerCategory);
                            break;
                        case CourseStage::OpenPowerCategory:
                            (void)click_course_control(88U, CourseStage::SelectPowerLine);
                            break;
                        case CourseStage::SelectPowerLine:
                            (void)click_course_control(54U, CourseStage::OpenWaterCategory);
                            break;
                        case CourseStage::OpenWaterCategory:
                            (void)click_course_control(89U, CourseStage::SelectWaterLine);
                            break;
                        case CourseStage::SelectWaterLine:
                            (void)click_course_control(55U, CourseStage::SelectSewageLine);
                            break;
                        case CourseStage::SelectSewageLine:
                            (void)click_course_control(56U, CourseStage::SelectInspection);
                            break;
                        case CourseStage::SelectInspection:
                            if (!web_ui.exercise_escape_key_for_test())
                                throw std::runtime_error("experience Web UI Escape request failed");
                            ++experience.ui_actions;
                            advance_course(CourseStage::MoveInspection, 0.45);
                            break;
                        case CourseStage::MoveInspection:
                            if (!road_source.segments().empty()) {
                                const auto& segment = road_source.segments().front();
                                const auto* from = road_source.find_node(segment.from_node);
                                const auto* to = road_source.find_node(segment.to_node);
                                if (from != nullptr && to != nullptr) {
                                    experience.inspection_point = {
                                        (from->position.x + to->position.x) * 0.5,
                                        (from->position.y + to->position.y) * 0.5};
                                }
                            }
                            move_course_cursor(experience.inspection_point,
                                CourseStage::ClickInspection);
                            break;
                        case CourseStage::ClickInspection:
                            if (player_ui.tool != ui::PlayerTool::Inspect) {
                                if (!web_ui.exercise_escape_key_for_test())
                                    throw std::runtime_error("experience Web UI Escape retry failed");
                                ++experience.ui_actions;
                                advance_course(CourseStage::MoveInspection, 0.45);
                                break;
                            }
                            ++experience.inspection_attempts;
                            click_course_world(CourseStage::AwaitInspection);
                            break;
                        case CourseStage::AwaitInspection:
                            if (game_session.tutorial().completed_steps[7]) {
                                advance_course(CourseStage::OpenData);
                            } else if (experience.inspection_attempts < 5U) {
                                // A WebView toolbar transition and the native
                                // world click are intentionally asynchronous.
                                // Re-aim at an authoritative road midpoint and
                                // retry the real Inspect click if the first
                                // input landed during that hand-off.
                                advance_course(CourseStage::MoveInspection, 0.75);
                            } else {
                                throw std::runtime_error(std::format(
                                    "experience inspection failed after {} real clicks (tool={} selection-kind={} selection-id={})",
                                    experience.inspection_attempts,
                                    static_cast<unsigned>(player_ui.tool),
                                    static_cast<unsigned>(world_selection.current().kind),
                                    world_selection.current().id));
                            }
                            break;
                        case CourseStage::OpenData:
                            (void)click_course_control(60U, CourseStage::SelectData);
                            break;
                        case CourseStage::SelectData:
                            (void)click_course_control(61U, CourseStage::CloseData);
                            break;
                        case CourseStage::CloseData:
                            if (game_session.tutorial().completed_steps[8])
                                (void)click_course_control(62U, CourseStage::OpenFinance);
                            break;
                        case CourseStage::OpenFinance:
                            (void)click_course_control(63U, CourseStage::FinanceMonthly);
                            break;
                        case CourseStage::FinanceMonthly:
                            (void)click_course_control(64U, CourseStage::FinanceTax);
                            break;
                        case CourseStage::FinanceTax:
                            (void)click_course_control(65U, CourseStage::FinanceMaintenance);
                            break;
                        case CourseStage::FinanceMaintenance:
                            (void)click_course_control(66U, CourseStage::FinanceCitizen);
                            break;
                        case CourseStage::FinanceCitizen:
                            (void)click_course_control(67U, CourseStage::FinanceDebt);
                            break;
                        case CourseStage::FinanceDebt:
                            (void)click_course_control(68U, CourseStage::CloseFinance);
                            break;
                        case CourseStage::CloseFinance:
                            (void)click_course_control(69U, CourseStage::AwaitNaturalCity);
                            break;
                        case CourseStage::AwaitNaturalCity:
                            if (experience.reloaded && game_session.tutorial().completed_steps[9] &&
                                game_session.is_unlocked(game::UnlockId::CivicServices) &&
                                game_session.is_unlocked(game::UnlockId::Rail))
                                advance_course(CourseStage::OpenCivicBuild);
                            break;
                        case CourseStage::OpenCivicBuild:
                            (void)click_course_control(90U, CourseStage::SelectFire);
                            break;
                        case CourseStage::SelectFire:
                            (void)click_course_control(6U, CourseStage::MoveCivic);
                            break;
                        case CourseStage::MoveCivic:
                            move_course_cursor(experience.civic_cursor,
                                CourseStage::AwaitCivicPreview, 0.70);
                            break;
                        case CourseStage::AwaitCivicPreview:
                            if (civic_placement_preview.valid)
                                advance_course(CourseStage::ClickCivic, 0.15);
                            break;
                        case CourseStage::ClickCivic:
                            click_course_world(CourseStage::AwaitCivic);
                            break;
                        case CourseStage::AwaitCivic:
                            if (visual_civic.facilities().size() > experience.initial_civics)
                                advance_course(CourseStage::OpenTransit);
                            break;
                        case CourseStage::OpenTransit:
                            (void)click_course_control(70U, CourseStage::OpenStations);
                            break;
                        case CourseStage::OpenStations:
                            (void)click_course_control(71U, CourseStage::SelectFirstStation);
                            break;
                        case CourseStage::SelectFirstStation:
                            (void)click_course_control(72U, CourseStage::MoveFirstStation);
                            break;
                        case CourseStage::MoveFirstStation:
                            // ExecuteScript returning successfully only proves that the visible
                            // card received a DOM click.  Wait for its real WebMessage to reach
                            // the native tool state before moving the world cursor; otherwise a
                            // slow WebView can leave this stage waiting forever on an empty
                            // placement preview.  Re-clicking the same visible card remains a
                            // product-path retry and the original stage timeout stays in force.
                            if (player_ui.tool != ui::PlayerTool::Rail ||
                                player_ui.active_option != ui::UiControlId::RailStationLocal) {
                                if (web_ui.exercise_test_construction_control(72U))
                                    ++experience.ui_actions;
                                experience.course_next_action = elapsed + 0.45;
                                break;
                            }
                            move_course_cursor(experience.first_station_cursor,
                                CourseStage::AwaitFirstStationPreview, 0.70);
                            break;
                        case CourseStage::AwaitFirstStationPreview:
                            if (rail_station_placement_preview.valid)
                                advance_course(CourseStage::ClickFirstStation, 0.15);
                            break;
                        case CourseStage::ClickFirstStation:
                            click_course_world(CourseStage::AwaitFirstStation);
                            break;
                        case CourseStage::AwaitFirstStation:
                            if (rail_network.stations().size() > experience.initial_stations)
                                advance_course(CourseStage::SelectSecondStation);
                            break;
                        case CourseStage::SelectSecondStation:
                            (void)click_course_control(72U, CourseStage::MoveSecondStation);
                            break;
                        case CourseStage::MoveSecondStation:
                            if (player_ui.tool != ui::PlayerTool::Rail ||
                                player_ui.active_option != ui::UiControlId::RailStationLocal) {
                                if (web_ui.exercise_test_construction_control(72U))
                                    ++experience.ui_actions;
                                experience.course_next_action = elapsed + 0.45;
                                break;
                            }
                            move_course_cursor(experience.second_station_cursor,
                                CourseStage::AwaitSecondStationPreview, 0.70);
                            break;
                        case CourseStage::AwaitSecondStationPreview:
                            if (rail_station_placement_preview.valid)
                                advance_course(CourseStage::ClickSecondStation, 0.15);
                            break;
                        case CourseStage::ClickSecondStation:
                            click_course_world(CourseStage::AwaitSecondStation);
                            break;
                        case CourseStage::AwaitSecondStation:
                            if (rail_network.stations().size() >= experience.initial_stations + 2U) {
                                experience.station_edges = rail_network.edges().size();
                                advance_course(CourseStage::SelectDepot);
                            }
                            break;
                        case CourseStage::SelectDepot:
                            (void)click_course_control(73U, CourseStage::MoveDepot);
                            break;
                        case CourseStage::MoveDepot:
                            if (player_ui.tool != ui::PlayerTool::Rail ||
                                player_ui.active_option != ui::UiControlId::RailDepot) {
                                if (web_ui.exercise_test_construction_control(73U))
                                    ++experience.ui_actions;
                                experience.course_next_action = elapsed + 0.45;
                                break;
                            }
                            move_course_cursor(experience.depot_cursor,
                                CourseStage::AwaitDepotPreview, 0.70);
                            break;
                        case CourseStage::AwaitDepotPreview:
                            if (rail_depot_placement_preview.valid)
                                advance_course(CourseStage::ClickDepot, 0.15);
                            break;
                        case CourseStage::ClickDepot:
                            click_course_world(CourseStage::AwaitDepot);
                            break;
                        case CourseStage::AwaitDepot:
                            if (rail_network.depots().size() > experience.initial_depots) {
                                const auto& first = rail_network.stations()[experience.initial_stations];
                                const auto& second = rail_network.stations()[experience.initial_stations + 1U];
                                const auto first_ports = rail_network.station_ports(first.id);
                                const auto second_ports = rail_network.station_ports(second.id);
                                double best = std::numeric_limits<double>::infinity();
                                for (const auto& from : first_ports) {
                                    for (const auto& to : second_ports) {
                                        if (from.track_index != to.track_index) continue;
                                        const double distance = std::hypot(from.x - to.x,
                                            from.z - to.z);
                                        if (distance < best) {
                                            best = distance;
                                            experience.main_track_start = {from.x, from.z};
                                            experience.main_track_end = {to.x, to.z};
                                        }
                                    }
                                }
                                if (!std::isfinite(best))
                                    throw std::runtime_error("experience course could not resolve station ports");
                                experience.depot_track_start = {
                                    rail_network.depots().back().x,
                                    rail_network.depots().back().z};
                                experience.depot_track_end = experience.main_track_start;
                                advance_course(CourseStage::OpenTracks);
                            }
                            break;
                        case CourseStage::OpenTracks:
                            (void)click_course_control(74U, CourseStage::SelectDoubleTrack);
                            break;
                        case CourseStage::SelectDoubleTrack:
                            (void)click_course_control(75U, CourseStage::MoveMainTrackStart);
                            break;
                        case CourseStage::MoveMainTrackStart:
                            move_course_cursor(experience.main_track_start,
                                CourseStage::ClickMainTrackStart);
                            break;
                        case CourseStage::ClickMainTrackStart:
                            click_course_world(CourseStage::AwaitMainTrackStart);
                            break;
                        case CourseStage::AwaitMainTrackStart:
                            if (rail_pending_start)
                                advance_course(CourseStage::MoveMainTrackEnd);
                            break;
                        case CourseStage::MoveMainTrackEnd:
                            move_course_cursor(experience.main_track_end,
                                CourseStage::ClickMainTrackEnd, 0.70);
                            break;
                        case CourseStage::ClickMainTrackEnd:
                            click_course_world(CourseStage::AwaitMainTrack);
                            break;
                        case CourseStage::AwaitMainTrack:
                            if (rail_network.edges().size() > experience.station_edges) {
                                experience.main_track_edges = rail_network.edges().size();
                                advance_course(CourseStage::SelectSingleTrack);
                            }
                            break;
                        case CourseStage::SelectSingleTrack:
                            (void)click_course_control(11U, CourseStage::MoveDepotTrackStart);
                            break;
                        case CourseStage::MoveDepotTrackStart:
                            move_course_cursor(experience.depot_track_start,
                                CourseStage::ClickDepotTrackStart);
                            break;
                        case CourseStage::ClickDepotTrackStart:
                            click_course_world(CourseStage::AwaitDepotTrackStart);
                            break;
                        case CourseStage::AwaitDepotTrackStart:
                            if (rail_pending_start)
                                advance_course(CourseStage::MoveDepotTrackEnd);
                            break;
                        case CourseStage::MoveDepotTrackEnd:
                            move_course_cursor(experience.depot_track_end,
                                CourseStage::ClickDepotTrackEnd, 0.70);
                            break;
                        case CourseStage::ClickDepotTrackEnd:
                            click_course_world(CourseStage::AwaitDepotTrack);
                            break;
                        case CourseStage::AwaitDepotTrack:
                            if (rail_network.edges().size() > experience.main_track_edges &&
                                rail_network.depot_has_physical_connection(
                                    rail_network.depots().back().id))
                                advance_course(CourseStage::OpenServices);
                            break;
                        case CourseStage::OpenServices:
                            (void)click_course_control(76U, CourseStage::SelectLocalService);
                            break;
                        case CourseStage::SelectLocalService:
                            (void)click_course_control(77U, CourseStage::MoveFirstStop);
                            break;
                        case CourseStage::MoveFirstStop: {
                            const auto& station = rail_network.stations()[experience.initial_stations];
                            move_course_cursor({station.x, station.z}, CourseStage::ClickFirstStop);
                            break;
                        }
                        case CourseStage::ClickFirstStop:
                            click_course_world(CourseStage::MoveSecondStop, 0.45);
                            break;
                        case CourseStage::MoveSecondStop: {
                            const auto& station = rail_network.stations()[experience.initial_stations + 1U];
                            move_course_cursor({station.x, station.z}, CourseStage::ClickSecondStop);
                            break;
                        }
                        case CourseStage::ClickSecondStop:
                            click_course_world(CourseStage::AwaitLineReady, 0.45);
                            break;
                        case CourseStage::AwaitLineReady:
                            if (rail_line_builder.active() && rail_line_validation.can_finalize())
                                advance_course(CourseStage::FinishService);
                            break;
                        case CourseStage::FinishService:
                            (void)click_course_control(78U, CourseStage::AwaitService, 0.60);
                            break;
                        case CourseStage::AwaitService:
                            if (rail_network.services().size() > experience.initial_services)
                                advance_course(CourseStage::OpenRoutes);
                            break;
                        case CourseStage::OpenRoutes:
                            (void)click_course_control(79U, CourseStage::OpenRouteDetails, 0.55);
                            break;
                        case CourseStage::OpenRouteDetails:
                            (void)click_course_control(80U, CourseStage::OpenRouteEditor, 0.55);
                            break;
                        case CourseStage::OpenRouteEditor:
                            (void)click_course_control(81U, CourseStage::IncreaseTrainsets, 0.55);
                            break;
                        case CourseStage::IncreaseTrainsets:
                            (void)click_course_control(82U, CourseStage::IncreaseFare, 0.45);
                            break;
                        case CourseStage::IncreaseFare:
                            (void)click_course_control(83U, CourseStage::AwaitTutorialComplete, 0.45);
                            break;
                        case CourseStage::AwaitTutorialComplete:
                            if (game_session.tutorial().completed &&
                                game_session.tutorial().current == game::TutorialStepId::Complete)
                                advance_course(CourseStage::DismissTutorial);
                            break;
                        case CourseStage::DismissTutorial:
                            (void)click_course_control(86U, CourseStage::FinalSave, 0.50);
                            break;
                        case CourseStage::FinalSave: {
                            if (!tutorial_completion_dismissed) break;
                            if (!save_active_city())
                                throw std::runtime_error("experience course final save failed");
                            const auto id = save_manager.continue_save_id();
                            if (!id) throw std::runtime_error(
                                "experience course final save has no continue id");
                            if (visual_finance.cash_balance() >= experience.starting_cash)
                                throw std::runtime_error(
                                    "experience course did not pay normal construction costs");
                            experience.final_saved = true;
                            experience.final_save_id = *id;
                            advance_course(CourseStage::Completed, 0.0);
                            core::log_format(core::LogLevel::Info,
                                "Experience course completed: save={} population={} cash={} civics={} stations={} depots={} tracks={} services={} ui_actions={} world_clicks={}",
                                *id, population, visual_finance.cash_balance(),
                                visual_civic.facilities().size(), rail_network.stations().size(),
                                rail_network.depots().size(), rail_network.edges().size(),
                                rail_network.services().size(), experience.ui_actions,
                                experience.world_clicks);
                            break;
                        }
                        case CourseStage::Disabled:
                        case CourseStage::Completed:
                            break;
                        }
                    }
#else
                    throw std::runtime_error("experience course requires Web UI support");
#endif
                }
            }
            if (perf_building_lifecycle_test) {
                auto& probe = building_lifecycle_probe;
                const auto event = [&](std::string_view name, std::size_t index) {
                    const auto& site = probe.sites[index];
                    probe.events << name << ',' << perf_accumulator.wall_seconds << ','
                        << rendered_frames << ',' << utility_tick << ',' << index / 2U << ','
                        << site.parcel.id << ',' << site.building.id << ',' << site.progress_step << ','
                        << raw_frame_delta * 1000.0 << ','
                        << previous_simulation_diagnostics.visual_projection_ms << ','
                        << previous_simulation_diagnostics.visual_rebuild_ms << '\n';
                };
                if (!probe.started && std::chrono::duration<double>(
                        frame_time - probe.waiting_since).count() > 180.0)
                    throw std::runtime_error("building lifecycle test timed out waiting for the complete warm scene");
                if (!probe.started && construction_scene_ready &&
                    perf_ready_scene_frame && perf_accumulator.samples != 0U &&
                    perf_accumulator.wall_seconds >= 2.0) {
                    // Controlled permits isolate rendering/lifecycle latency
                    // from demand balance. Reuse six existing valid parcels in
                    // this disposable process; do not flatten Hachiyo or place
                    // synthetic roads outside its playable terrain.
                    std::vector<std::pair<double, building::ParcelReference>> candidates;
                    const auto rows = camera.clip_rows(static_cast<double>(window.width()) /
                        std::max(1U, window.height()));
                    const double radius = std::max(80.0, camera.world_height * 2.0);
                    for (const auto& parcel : parcel_buildings.parcels()) {
                        const auto* entity = std::as_const(parcel_buildings).find(parcel.building);
                        if (entity == nullptr || entity->lifecycle != building::BuildingLifecycleState::Active ||
                            parcel.road_id == 0U || parcel.road_access < parcel_building_config.road_access_threshold ||
                            parcel.terrain_suitability < parcel_building_config.terrain_suitability_threshold ||
                            parcel.water_exclusion > parcel_building_config.maximum_water_exclusion) continue;
                        const double x = parcel.footprint.center_x - camera.center_x;
                        const double z = parcel.footprint.center_z - camera.center_y;
                        const double distance_squared = x * x + z * z;
                        if (distance_squared > radius * radius) continue;
                        const double y = terrain_heightfield.sample_render_height(
                            parcel.footprint.center_x, parcel.footprint.center_z) + 1.0;
                        std::array<double, 4U> clip{};
                        for (std::size_t row = 0U; row < clip.size(); ++row)
                            clip[row] = rows[row * 4U] * x + rows[row * 4U + 1U] * y +
                                rows[row * 4U + 2U] * z + rows[row * 4U + 3U];
                        if (!(clip[3U] > 0.0) || std::abs(clip[0U]) > clip[3U] * .85 ||
                            std::abs(clip[1U]) > clip[3U] * .85 || clip[2U] < 0.0 || clip[2U] > clip[3U]) continue;
                        candidates.push_back({distance_squared, {parcel.id, parcel.generation}});
                    }
                    std::sort(candidates.begin(), candidates.end(), [](const auto& a, const auto& b) {
                        return a.first != b.first ? a.first < b.first : a.second.id < b.second.id;
                    });
                    if (candidates.size() < probe.sites.size())
                        throw std::runtime_error("building lifecycle test needs six visible active parcels at the fixed camera");
                    for (std::size_t index = 0U; index < probe.sites.size(); ++index)
                        probe.sites[index].parcel = candidates[index].second;
                    probe.started = true;
                    probe.started_seconds = perf_accumulator.wall_seconds;
                    core::log_format(core::LogLevel::Info,
                        "Building lifecycle diagnostic: forced permits, six existing visible parcels, three waves; legacy_updates={}",
                        perf_legacy_building_updates);
                }
                if (probe.started) {
                    probe.frame_max_ms = std::max(probe.frame_max_ms, raw_frame_delta * 1000.0);
                    probe.projection_max_ms = std::max(probe.projection_max_ms,
                        previous_simulation_diagnostics.visual_projection_ms);
                    probe.rebuild_max_ms = std::max(probe.rebuild_max_ms,
                        previous_simulation_diagnostics.visual_rebuild_ms);
                    if (probe.waves < 3U && perf_accumulator.wall_seconds >=
                            probe.started_seconds + static_cast<double>(probe.waves) * 6.0) {
                        for (std::size_t index = probe.waves * 2U; index < (probe.waves + 1U) * 2U; ++index) {
                            auto& site = probe.sites[index];
                            auto* parcel = std::as_const(parcel_buildings).find(site.parcel);
                            if (parcel == nullptr || !parcel_buildings.demolish(parcel->building))
                                throw std::runtime_error("building lifecycle diagnostic lost its reserved parcel before the wave");
                            site.parcel = {parcel->id, parcel->generation};
                            building::ParcelDevelopmentInput input;
                            input.demand.fill(0.0);
                            input.demand[static_cast<std::size_t>(parcel->land_use)] = 1.0;
                            input.land_value = .2;
                            input.accessibility = .2;
                            input.rail_accessibility = 0.0;
                            input.construction_material_availability = 1.0;
                            site.building = parcel_buildings.force_develop(site.parcel, input, utility_tick);
                            const auto* created = std::as_const(parcel_buildings).find(site.building);
                            if (created == nullptr || created->lifecycle != building::BuildingLifecycleState::UnderConstruction ||
                                created->construction_duration == 0U)
                                throw std::runtime_error("building lifecycle diagnostic did not start a real construction");
                            ++probe.starts;
                            event("start", index);
                        }
                        ++probe.waves;
                        probe.events.flush();
                        runtime_completed_capacity.reset();
                        deferred_city_visuals = true;
                    }
                    for (std::size_t index = 0U; index < probe.sites.size(); ++index) {
                        auto& site = probe.sites[index];
                        if (site.building.id == 0U || site.completed) continue;
                        const auto* entity = std::as_const(parcel_buildings).find(site.building);
                        if (entity == nullptr || entity->lifecycle == building::BuildingLifecycleState::Demolished)
                            throw std::runtime_error("building lifecycle diagnostic lost a tracked construction");
                        if (entity->lifecycle == building::BuildingLifecycleState::UnderConstruction) {
                            const auto age = utility_tick >= entity->construction_started_tick ?
                                utility_tick - entity->construction_started_tick : 0U;
                            const auto step = static_cast<unsigned>(std::min<std::uint64_t>(15U,
                                age * 16U / std::max<std::uint64_t>(1U, entity->construction_duration)));
                            if (step > site.progress_step) {
                                site.progress_step = step;
                                if (!site.progressed) { site.progressed = true; ++probe.progressed; }
                                event("progress", index);
                            }
                        } else {
                            if (!site.progressed)
                                throw std::runtime_error("building lifecycle diagnostic completed without an observed progress step");
                            site.completed = true;
                            ++probe.completions;
                            event("complete", index);
                            probe.events.flush();
                        }
                    }
                    if (!probe.completed && probe.completions == probe.sites.size()) {
                        probe.completed = true;
                        probe.completed_seconds = perf_accumulator.wall_seconds;
                        core::log_format(core::LogLevel::Info,
                            "Building lifecycle diagnostic PASS: starts={} progressed={} completions={} waves={} elapsed={:.2f}s",
                            probe.starts, probe.progressed, probe.completions, probe.waves,
                            probe.completed_seconds - probe.started_seconds);
                    }
                    if (!probe.completed && perf_accumulator.wall_seconds - probe.started_seconds >
                            std::max(25.0, perf_seconds - 5.0))
                        throw std::runtime_error(std::format(
                            "building lifecycle diagnostic timed out: starts={} progressed={} completions={} tick={}",
                            probe.starts, probe.progressed, probe.completions, utility_tick));
                }
            }
            if (perf_construction_cycle &&
                construction_acceptance.stage != ConstructionAcceptanceStage::Completed) {
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                using AcceptanceStage = ConstructionAcceptanceStage;
                const double elapsed = perf_accumulator.wall_seconds;
                const auto advance_acceptance = [&](AcceptanceStage next,
                    double delay = 0.25) {
                    construction_acceptance.stage = next;
                    construction_acceptance.stage_started = elapsed;
                    construction_acceptance.next_action = elapsed + delay;
                    core::log_format(core::LogLevel::Info,
                        "Construction acceptance stage: {}",
                        construction_stage_name(next));
                };
                const auto click_web_control = [&](std::uint32_t selector,
                    AcceptanceStage next, double delay = 0.35) {
                    if (!web_ui.exercise_test_construction_control(selector)) return false;
                    ++construction_acceptance.ui_clicks;
                    advance_acceptance(next, delay);
                    return true;
                };
                const auto move_world_cursor = [&](transport::RoadWorldPosition point,
                    AcceptanceStage next, double delay = 0.50) {
                    camera.center_x = point.x;
                    camera.center_y = point.y;
                    camera.world_height = 80.0;
                    camera.distance = 144.0;
                    camera.yaw = 0.0;
                    camera.pitch = 0.72;
                    camera_velocity_x = 0.0;
                    camera_velocity_z = 0.0;
                    graphics::sanitize_camera(camera);
                    window.inject_mouse_move(static_cast<std::int32_t>(window.width() / 2U),
                        static_cast<std::int32_t>(window.height() / 2U));
                    advance_acceptance(next, delay);
                };
                const auto click_world = [&](AcceptanceStage next,
                    double delay = 0.25) {
                    const auto x = static_cast<std::int32_t>(window.width() / 2U);
                    const auto y = static_cast<std::int32_t>(window.height() / 2U);
                    window.inject_mouse_button(0U, true, x, y);
                    window.inject_mouse_button(0U, false, x, y);
                    ++construction_acceptance.world_clicks;
                    advance_acceptance(next, delay);
                };
                const double timeout = construction_acceptance.stage == AcceptanceStage::AwaitZoningGrid ||
                        construction_acceptance.stage == AcceptanceStage::AwaitSave ? 45.0 : 12.0;
                if (elapsed - construction_acceptance.stage_started > timeout) {
                    throw std::runtime_error(std::format(
                        "construction acceptance timed out at {} (tool={} category={} option={} civic_mode={} civic_unlock={} rail_unlock={} civic_valid={} civic_reason={} civic_x={:.1f} civic_z={:.1f} station_valid={} station_reason={} station_x={:.1f} station_z={:.1f} road_placing={} road_valid={} road_reason={} road_distance={:.1f} road_grade={:.1f}%)",
                        construction_stage_name(construction_acceptance.stage),
                        static_cast<unsigned>(player_ui.tool),
                        static_cast<unsigned>(player_ui.category),
                        static_cast<unsigned>(player_ui.active_option),
                        civic_placement_mode,
                        game_session.is_unlocked(game::UnlockId::CivicServices),
                        game_session.is_unlocked(game::UnlockId::Rail),
                        civic_placement_preview.valid, civic_placement_preview.reason,
                        civic_placement_preview.footprint.x, civic_placement_preview.footprint.z,
                        rail_station_placement_preview.valid, rail_station_placement_preview.reason,
                        rail_station_placement_preview.footprint.x, rail_station_placement_preview.footprint.z,
                        road_tool.placing(), road_preview_state.valid,
                        road_preview_state.reason, road_preview_state.distance,
                        road_preview_state.maximum_grade * 100.0));
                }
                if (elapsed >= construction_acceptance.next_action) {
                    switch (construction_acceptance.stage) {
                    case AcceptanceStage::AwaitWebUi:
                        // runtime.js announces the bridge just before the React construction
                        // surface installs its feature controller. Give the real tray time to
                        // mount so the acceptance cycle cannot race an otherwise healthy UI.
                        if (web_ui.ready()) advance_acceptance(AcceptanceStage::OpenRoads, 0.75);
                        break;
                    case AcceptanceStage::OpenRoads:
                        (void)click_web_control(0U, AcceptanceStage::SelectLocalRoad);
                        break;
                    case AcceptanceStage::SelectLocalRoad:
                        construction_acceptance.parameter_step = 0U;
                        // Road settings are already exposed in the current tray.
                        (void)click_web_control(1U, AcceptanceStage::ExerciseRoadFields, 0.45);
                        break;
                    case AcceptanceStage::ExerciseRoadFields: {
                        const auto step = construction_acceptance.parameter_step;
                        const bool accepted = step == 0U ||
                            (step == 1U && road_height_offset == 6.0) ||
                            (step == 2U && road_height_offset == 0.0) ||
                            (step == 3U && road_tool.mode() == transport::RoadToolMode::Grid) ||
                            (step == 4U && road_tool.grid_spacing() == 64.0) ||
                            (step == 5U && road_tool.mode() == transport::RoadToolMode::Straight);
                        if (!accepted) break;
                        if (step != 0U) ++construction_acceptance.parameter_checks;
                        if (step == 5U) {
                            advance_acceptance(AcceptanceStage::MoveRoadStart);
                        } else if (click_web_control(38U + step, AcceptanceStage::ExerciseRoadFields, 0.45)) {
                            ++construction_acceptance.parameter_step;
                        }
                        break;
                    }
                    case AcceptanceStage::MoveRoadStart:
                        if (player_ui.tool != ui::PlayerTool::Road) {
                            // Re-open the tray as well as retrying the item. This recovers if the
                            // toolbar click landed while the React controller was still mounting.
                            (void)web_ui.exercise_test_construction_control(0U);
                            ++construction_acceptance.ui_clicks;
                            advance_acceptance(AcceptanceStage::SelectLocalRoad, 0.50);
                            break;
                        }
                        move_world_cursor(construction_acceptance.road_start,
                            AcceptanceStage::ClickRoadStart);
                        break;
                    case AcceptanceStage::ClickRoadStart:
                        click_world(AcceptanceStage::AwaitRoadStart);
                        break;
                    case AcceptanceStage::AwaitRoadStart:
                        if (road_tool.placing())
                            advance_acceptance(AcceptanceStage::MoveRoadEnd);
                        break;
                    case AcceptanceStage::MoveRoadEnd:
                        move_world_cursor(construction_acceptance.road_end,
                            AcceptanceStage::ClickRoadEnd);
                        break;
                    case AcceptanceStage::ClickRoadEnd:
                        click_world(AcceptanceStage::AwaitRoadBuilt);
                        break;
                    case AcceptanceStage::AwaitRoadBuilt:
                        if (road_source.segments().size() > construction_acceptance.initial_roads) {
                            construction_acceptance.road_segments_added = road_source.segments().size() -
                                construction_acceptance.initial_roads;
                            construction_acceptance.road_built = true;
                            advance_acceptance(AcceptanceStage::OpenZones);
                        }
                        break;
                    case AcceptanceStage::OpenZones:
                        (void)click_web_control(2U, AcceptanceStage::SelectResidentialCategory);
                        break;
                    case AcceptanceStage::SelectResidentialCategory:
                        // The shipped tray opens in Smart zoning; choose the
                        // residential category before its density item exists.
                        (void)click_web_control(97U, AcceptanceStage::SelectResidentialZone, 0.45);
                        break;
                    case AcceptanceStage::SelectResidentialZone:
                        construction_acceptance.parameter_step = 0U;
                        (void)click_web_control(3U, AcceptanceStage::ExerciseZoneFields, 0.45);
                        break;
                    case AcceptanceStage::ExerciseZoneFields: {
                        const auto step = construction_acceptance.parameter_step;
                        const bool accepted = step == 0U ||
                            (step == 1U && zoning_density == 3) ||
                            (step == 2U && zoning_frontage_depth == 12U) ||
                            (step == 3U && zoning_density == 2);
                        if (!accepted) break;
                        if (step != 0U) ++construction_acceptance.parameter_checks;
                        if (step == 3U) {
                            advance_acceptance(AcceptanceStage::MoveZone);
                        } else if (click_web_control(43U + step, AcceptanceStage::ExerciseZoneFields, 0.45)) {
                            ++construction_acceptance.parameter_step;
                        }
                        break;
                    }
                    case AcceptanceStage::MoveZone:
                        if (!zoning_mode || zoning_tool.mode() != land_use::ZoningToolMode::Fill) {
                            (void)web_ui.exercise_test_construction_control(3U);
                            ++construction_acceptance.ui_clicks;
                            construction_acceptance.next_action = elapsed + 0.25;
                            break;
                        }
                        move_world_cursor(construction_acceptance.zone_point,
                            AcceptanceStage::AwaitZoningGrid, 0.75);
                        break;
                    case AcceptanceStage::AwaitZoningGrid:
                        if (visible_zoning_grid.ready() && !ensure_visible_zoning_grid().empty())
                            advance_acceptance(AcceptanceStage::ClickZone, 0.20);
                        break;
                    case AcceptanceStage::ClickZone:
                        click_world(AcceptanceStage::AwaitZoneBuilt, 0.35);
                        break;
                    case AcceptanceStage::AwaitZoneBuilt:
                        if (zoning.designations().size() > construction_acceptance.initial_zones) {
                            construction_acceptance.zone_built = true;
                            advance_acceptance(AcceptanceStage::OpenBuild);
                        }
                        break;
                    case AcceptanceStage::OpenBuild:
                        (void)click_web_control(5U, AcceptanceStage::SelectFireStation, 0.45);
                        break;
                    case AcceptanceStage::SelectFireStation:
                        (void)click_web_control(6U, AcceptanceStage::MoveCivic, 0.45);
                        break;
                    case AcceptanceStage::MoveCivic:
                        if (!civic_placement_mode || civic_service != civic::CivicServiceType::Fire) {
                            (void)web_ui.exercise_test_construction_control(5U);
                            ++construction_acceptance.ui_clicks;
                            advance_acceptance(AcceptanceStage::SelectFireStation, 0.50);
                            break;
                        }
                        move_world_cursor(construction_acceptance.civic_cursor,
                            AcceptanceStage::AwaitCivicPreview, 0.65);
                        break;
                    case AcceptanceStage::AwaitCivicPreview:
                        if (civic_placement_preview.valid) {
                            construction_acceptance.civic_position = {
                                civic_placement_preview.footprint.x,
                                civic_placement_preview.footprint.z};
                            advance_acceptance(AcceptanceStage::ClickCivic, 0.20);
                        }
                        break;
                    case AcceptanceStage::ClickCivic:
                        click_world(AcceptanceStage::AwaitCivicBuilt, 0.35);
                        break;
                    case AcceptanceStage::AwaitCivicBuilt:
                        if (visual_civic.facilities().size() > construction_acceptance.initial_civics) {
                            const auto& facility = visual_civic.facilities().back();
                            construction_acceptance.civic_position = {facility.x, facility.z};
                            construction_acceptance.civic_built = true;
                            advance_acceptance(AcceptanceStage::OpenTransit);
                        }
                        break;
                    case AcceptanceStage::OpenTransit:
                        (void)click_web_control(0U, AcceptanceStage::SelectTransitFeature, 0.45);
                        break;
                    case AcceptanceStage::SelectTransitFeature:
                        (void)click_web_control(94U, AcceptanceStage::SelectStationCategory, 0.45);
                        break;
                    case AcceptanceStage::SelectStationCategory:
                        (void)click_web_control(8U, AcceptanceStage::SelectLocalStation, 0.45);
                        break;
                    case AcceptanceStage::SelectLocalStation:
                        (void)click_web_control(9U, AcceptanceStage::MoveStation, 0.45);
                        break;
                    case AcceptanceStage::MoveStation:
                        if (player_ui.tool != ui::PlayerTool::Rail ||
                            player_ui.active_option != ui::UiControlId::RailStationLocal) {
                            advance_acceptance(AcceptanceStage::OpenTransit, 0.50);
                            break;
                        }
                        move_world_cursor(construction_acceptance.station_cursor,
                            AcceptanceStage::AwaitStationPreview, 0.65);
                        break;
                    case AcceptanceStage::AwaitStationPreview:
                        if (rail_station_placement_preview.valid) {
                            construction_acceptance.station_position = {
                                rail_station_placement_preview.footprint.x,
                                rail_station_placement_preview.footprint.z};
                            advance_acceptance(AcceptanceStage::ClickStation, 0.20);
                        }
                        break;
                    case AcceptanceStage::ClickStation:
                        click_world(AcceptanceStage::AwaitStationBuilt, 0.35);
                        break;
                    case AcceptanceStage::AwaitStationBuilt:
                        if (rail_network.stations().size() > construction_acceptance.initial_stations) {
                            const auto& station = rail_network.stations().back();
                            construction_acceptance.station_position = {station.x, station.z};
                            construction_acceptance.station_rail_edges = rail_network.edges().size();
                            construction_acceptance.station_built = true;
                            advance_acceptance(AcceptanceStage::UnfoldTrackTray);
                        }
                        break;
                    case AcceptanceStage::UnfoldTrackTray:
                        // Optional: a pinned tray is already open.
                        (void)web_ui.exercise_test_construction_control(95U);
                        advance_acceptance(AcceptanceStage::SelectTrackCategory, 0.45);
                        break;
                    case AcceptanceStage::SelectTrackCategory:
                        (void)click_web_control(10U, AcceptanceStage::SelectSingleTrack, 0.45);
                        break;
                    case AcceptanceStage::SelectSingleTrack:
                        (void)click_web_control(11U, AcceptanceStage::MoveTrackStart, 0.45);
                        break;
                    case AcceptanceStage::MoveTrackStart:
                        if (player_ui.tool != ui::PlayerTool::Rail ||
                            player_ui.active_option != ui::UiControlId::RailTrack || rail_track_count != 1U) {
                            advance_acceptance(AcceptanceStage::UnfoldTrackTray, 0.50);
                            break;
                        }
                        move_world_cursor(construction_acceptance.track_start,
                            AcceptanceStage::ClickTrackStart);
                        break;
                    case AcceptanceStage::ClickTrackStart:
                        click_world(AcceptanceStage::AwaitTrackStart);
                        break;
                    case AcceptanceStage::AwaitTrackStart:
                        if (rail_pending_start)
                            advance_acceptance(AcceptanceStage::MoveTrackEnd);
                        break;
                    case AcceptanceStage::MoveTrackEnd:
                        move_world_cursor(construction_acceptance.track_end,
                            AcceptanceStage::ClickTrackEnd, 0.65);
                        break;
                    case AcceptanceStage::ClickTrackEnd:
                        click_world(AcceptanceStage::AwaitTrackBuilt, 0.35);
                        break;
                    case AcceptanceStage::AwaitTrackBuilt:
                        if (rail_network.edges().size() > construction_acceptance.station_rail_edges) {
                            construction_acceptance.rail_edges_added = rail_network.edges().size() -
                                construction_acceptance.station_rail_edges;
                            construction_acceptance.track_built = true;
                            advance_acceptance(AcceptanceStage::OpenDemolish);
                        }
                        break;
                    case AcceptanceStage::OpenDemolish:
                        (void)click_web_control(12U, AcceptanceStage::SelectUniversalDemolish, 0.40);
                        break;
                    case AcceptanceStage::SelectUniversalDemolish:
                        (void)click_web_control(13U, AcceptanceStage::MoveTrackRemoval, 0.40);
                        break;
                    case AcceptanceStage::MoveTrackRemoval:
                        if (player_ui.tool != ui::PlayerTool::Demolition) {
                            (void)web_ui.exercise_test_construction_control(13U);
                            ++construction_acceptance.ui_clicks;
                            construction_acceptance.next_action = elapsed + 0.25;
                            break;
                        }
                        move_world_cursor({
                                (construction_acceptance.track_start.x + construction_acceptance.track_end.x) * 0.5,
                                (construction_acceptance.track_start.y + construction_acceptance.track_end.y) * 0.5},
                            AcceptanceStage::ClickTrackRemoval);
                        break;
                    case AcceptanceStage::ClickTrackRemoval:
                        click_world(AcceptanceStage::AwaitTrackRemoved, 0.35);
                        break;
                    case AcceptanceStage::AwaitTrackRemoved:
                        if (rail_network.edges().size() == construction_acceptance.station_rail_edges)
                            advance_acceptance(AcceptanceStage::MoveStationRemoval);
                        break;
                    case AcceptanceStage::MoveStationRemoval:
                        move_world_cursor(construction_acceptance.station_position,
                            AcceptanceStage::ClickStationRemoval);
                        break;
                    case AcceptanceStage::ClickStationRemoval:
                        click_world(AcceptanceStage::AwaitStationRemoved, 0.35);
                        break;
                    case AcceptanceStage::AwaitStationRemoved:
                        if (rail_network.stations().size() == construction_acceptance.initial_stations &&
                            rail_network.edges().size() == construction_acceptance.initial_rail_edges)
                            advance_acceptance(AcceptanceStage::MoveCivicRemoval);
                        break;
                    case AcceptanceStage::MoveCivicRemoval:
                        move_world_cursor(construction_acceptance.civic_position,
                            AcceptanceStage::ClickCivicRemoval);
                        break;
                    case AcceptanceStage::ClickCivicRemoval:
                        click_world(AcceptanceStage::AwaitCivicRemoved, 0.35);
                        break;
                    case AcceptanceStage::AwaitCivicRemoved:
                        if (visual_civic.facilities().size() == construction_acceptance.initial_civics)
                            advance_acceptance(AcceptanceStage::RemoveNextZone);
                        break;
                    case AcceptanceStage::RemoveNextZone: {
                        const auto designation = std::find_if(zoning.designations().begin(),
                            zoning.designations().end(), [&](const auto& value) {
                                return value.id > construction_acceptance.initial_zone_serial;
                            });
                        if (designation == zoning.designations().end()) {
                            if (zoning.designations().size() != construction_acceptance.initial_zones)
                                throw std::runtime_error("construction acceptance zoning cleanup count mismatch");
                            advance_acceptance(AcceptanceStage::MoveRoadRemoval);
                            break;
                        }
                        construction_acceptance.pending_zone_count = zoning.designations().size();
                        const transport::RoadWorldPosition point{
                            (designation->area.minimum_x + designation->area.maximum_x) * 0.5,
                            (designation->area.minimum_z + designation->area.maximum_z) * 0.5};
                        camera.center_x = point.x;
                        camera.center_y = point.y;
                        window.inject_mouse_move(static_cast<std::int32_t>(window.width() / 2U),
                            static_cast<std::int32_t>(window.height() / 2U));
                        const auto x = static_cast<std::int32_t>(window.width() / 2U);
                        const auto y = static_cast<std::int32_t>(window.height() / 2U);
                        window.inject_mouse_button(0U, true, x, y);
                        window.inject_mouse_button(0U, false, x, y);
                        ++construction_acceptance.world_clicks;
                        advance_acceptance(AcceptanceStage::AwaitZoneRemoved, 0.30);
                        break;
                    }
                    case AcceptanceStage::AwaitZoneRemoved:
                        if (zoning.designations().size() < construction_acceptance.pending_zone_count) {
                            ++construction_acceptance.zones_removed;
                            // Fill deliberately exercises a whole road-side region and can
                            // create thousands of one-metre designations. One authoritative
                            // GUI demolition above proves the user path; remove the remaining
                            // acceptance-owned cells in one cleanup pass so soak time measures
                            // the game rather than spending minutes on synthetic clicks.
                            std::vector<std::uint64_t> remaining;
                            for (const auto& designation : zoning.designations()) {
                                if (designation.id > construction_acceptance.initial_zone_serial)
                                    remaining.push_back(designation.id);
                            }
                            for (const auto id : remaining) (void)zoning.remove(id);
                            construction_acceptance.zones_removed += remaining.size();
                            if (!remaining.empty()) {
                                invalidate_visible_zoning_grid();
                                refresh_zoned_parcels();
                                (void)refresh_utility_coverage();
                                geometry_dirty = true;
                                preview_upload_required = true;
                            }
                            if (zoning.designations().size() != construction_acceptance.initial_zones)
                                throw std::runtime_error("construction acceptance zoning cleanup count mismatch");
                            advance_acceptance(AcceptanceStage::MoveRoadRemoval);
                        }
                        break;
                    case AcceptanceStage::MoveRoadRemoval:
                        move_world_cursor({
                                (construction_acceptance.road_start.x + construction_acceptance.road_end.x) * 0.5,
                                (construction_acceptance.road_start.y + construction_acceptance.road_end.y) * 0.5},
                            AcceptanceStage::ClickRoadRemoval);
                        break;
                    case AcceptanceStage::ClickRoadRemoval:
                        construction_acceptance.demolition_cash = visual_finance.cash_balance();
                        click_world(AcceptanceStage::AwaitRoadRemoved, 0.35);
                        break;
                    case AcceptanceStage::AwaitRoadRemoved:
                        if (road_source.segments().size() == construction_acceptance.initial_roads) {
                            if (visual_finance.cash_balance() != construction_acceptance.demolition_cash)
                                throw std::runtime_error("demolition contradicted its no-refund policy");
                            advance_acceptance(AcceptanceStage::OpenDemolitionStatus);
                        }
                        break;
                    case AcceptanceStage::OpenDemolitionStatus:
                        // Optional if the status details are already open.
                        (void)web_ui.exercise_test_construction_control(96U);
                        advance_acceptance(AcceptanceStage::UndoRoadRemoval, 0.45);
                        break;
                    case AcceptanceStage::UndoRoadRemoval:
                        (void)click_web_control(87U, AcceptanceStage::AwaitRoadUndo, 0.60);
                        break;
                    case AcceptanceStage::AwaitRoadUndo:
                        if (road_source.segments().size() == construction_acceptance.initial_roads +
                                construction_acceptance.road_segments_added) {
                            if (visual_finance.cash_balance() != construction_acceptance.demolition_cash)
                                throw std::runtime_error("demolition undo changed cash");
                            window.inject_key(VK_CONTROL, true);
                            window.inject_key('Y', true);
                            advance_acceptance(AcceptanceStage::ReleaseRoadRedo, 0.20);
                        }
                        break;
                    case AcceptanceStage::ReleaseRoadRedo:
                        window.inject_key('Y', false);
                        window.inject_key(VK_CONTROL, false);
                        advance_acceptance(AcceptanceStage::AwaitRoadRedo, 0.60);
                        break;
                    case AcceptanceStage::AwaitRoadRedo:
                        if (road_source.segments().size() == construction_acceptance.initial_roads) {
                            if (visual_finance.cash_balance() != construction_acceptance.demolition_cash)
                                throw std::runtime_error("demolition redo changed cash");
                            construction_acceptance.history_roundtrip = true;
                            advance_acceptance(AcceptanceStage::RequestSave);
                        }
                        break;
                    case AcceptanceStage::RequestSave: {
                        const auto capture_began = std::chrono::steady_clock::now();
                        auto state = capture_city_state();
                        const double capture_ms = std::chrono::duration<double, std::milli>(
                            std::chrono::steady_clock::now() - capture_began).count();
                        construction_acceptance.saved_authoritative_hash =
                            persistence::authoritative_state_hash(state.world);
                        construction_acceptance.autosave_successes_before =
                            background_autosave_successes;
                        if (begin_background_autosave(std::move(state), capture_ms))
                            advance_acceptance(AcceptanceStage::AwaitSave, 0.20);
                        break;
                    }
                    case AcceptanceStage::AwaitSave:
                        if (!background_autosave.valid() &&
                            background_autosave_successes >
                                construction_acceptance.autosave_successes_before)
                            advance_acceptance(AcceptanceStage::ReloadSave);
                        break;
                    case AcceptanceStage::ReloadSave: {
                        const auto save_id = save_manager.continue_save_id();
                        shipping::CitySaveState loaded{};
                        shipping::SaveLoadReport report{};
                        if (!save_id || !save_manager.load_save(*save_id, loaded, &report))
                            throw std::runtime_error("construction acceptance could not reload autosave: " +
                                report.diagnostic);
                        construction_acceptance.reloaded_authoritative_hash =
                            persistence::authoritative_state_hash(loaded.world);
                        if (construction_acceptance.reloaded_authoritative_hash !=
                                construction_acceptance.saved_authoritative_hash)
                            throw std::runtime_error("construction acceptance autosave hash mismatch");
                        std::string restore_error;
                        if (!restore_city_state(loaded, &restore_error))
                            throw std::runtime_error("construction acceptance restore failed: " +
                                restore_error);
                        if (road_source.segments().size() != construction_acceptance.initial_roads ||
                            zoning.designations().size() != construction_acceptance.initial_zones ||
                            visual_civic.facilities().size() != construction_acceptance.initial_civics ||
                            rail_network.stations().size() != construction_acceptance.initial_stations ||
                            rail_network.edges().size() != construction_acceptance.initial_rail_edges)
                            throw std::runtime_error("construction acceptance reloaded structural counts differ");
                        construction_acceptance.save_reloaded = true;
                        construction_acceptance.stage = AcceptanceStage::Completed;
                        construction_acceptance.stage_started = elapsed;
                        construction_acceptance.next_action = elapsed;
                        player_ui.speed = perf_static_scene ? ui::SimulationSpeed::Paused :
                            construction_acceptance.resume_speed;
                        soak_next_action = elapsed + 10.0;
                        soak_next_save = elapsed + 120.0;
                        core::log(core::LogLevel::Info,
                            "Construction acceptance completed through GUI placement, demolition, autosave, and reload");
                        break;
                    }
                    case AcceptanceStage::Disabled:
                    case AcceptanceStage::Completed:
                        break;
                    }
                }
#else
                throw std::runtime_error("construction acceptance requires Web UI support");
#endif
            }
            // METROPLEX_WORLD_CYCLE=<n> stress test: create or load a different world
            // every time the previous one is playable, n times, and fail if a load
            // makes no progress for four minutes (the Coastal-after-Matsuzaki hang).
            {
                static const unsigned world_cycles = [] {
                    wchar_t value[16]{};
                    return GetEnvironmentVariableW(L"METROPLEX_WORLD_CYCLE", value, 16U) ?
                        static_cast<unsigned>(std::wcstoul(value, nullptr, 10)) : 0U;
                }();
                // METROPLEX_WORLD_CYCLE_SETTLE=<frames> (default 240): switching sooner
                // leaves the previous world's background jobs still running.
                static const unsigned world_cycle_settle = [] {
                    wchar_t value[16]{};
                    return GetEnvironmentVariableW(L"METROPLEX_WORLD_CYCLE_SETTLE", value, 16U) ?
                        static_cast<unsigned>(std::wcstoul(value, nullptr, 10)) : 240U;
                }();
                static unsigned world_cycle_step = 0U, world_cycle_stable = 0U;
                static auto world_cycle_started = std::chrono::steady_clock::now();
                if (world_cycles != 0U) {
                    const bool cycle_ready = !startup_loading_active && construction_scene_ready;
                    world_cycle_stable = cycle_ready ? world_cycle_stable + 1U : 0U;
                    // METROPLEX_WORLD_CYCLE_PAN=1: fly the camera high and fast over the
                    // world just before leaving it, so a wide landscape update is
                    // still running when the next world starts (the player's case).
                    static const bool world_cycle_pan =
                        GetEnvironmentVariableW(L"METROPLEX_WORLD_CYCLE_PAN", nullptr, 0U) != 0U;
                    if (world_cycle_pan && cycle_ready) {
                        camera.world_height = 14000.0;
                        camera.center_x += 2500.0 * frame_delta;
                    }
                    const auto waited = std::chrono::duration<double>(
                        std::chrono::steady_clock::now() - world_cycle_started).count();
                    if (!cycle_ready && waited > 240.0) {
                        core::log_format(core::LogLevel::Error,
                            "WORLD_CYCLE_STALL step {} waited {:.0f} s", world_cycle_step, waited);
                        core::shutdown_logging();
                        ExitProcess(3U);
                    }
                    if (cycle_ready && world_cycle_stable >= world_cycle_settle) {
                        world_cycle_stable = 0U;
                        if (world_cycle_step > 0U)
                            core::log_format(core::LogLevel::Info, "WORLD_CYCLE_OK step {} in {:.1f} s",
                                world_cycle_step, waited);
                        if (++world_cycle_step > world_cycles) {
                            core::log(core::LogLevel::Info, "WORLD_CYCLE_PASS");
                            PostQuitMessage(0);
                        } else {
                            world_cycle_started = std::chrono::steady_clock::now();
                            static constexpr std::array<const char*, 8U> plan{"JapaneseCoast", "Coastal",
                                "NaturalTerrainV1", "LOAD", "JapaneseCoast", "Rolling", "LOAD", "Coastal"};
                            const std::string_view what = plan[(world_cycle_step - 1U) % plan.size()];
                            if (what == "LOAD") {
                                if (const auto id = save_manager.continue_save_id()) {
                                    core::log_format(core::LogLevel::Info, "WORLD_CYCLE step {} load", world_cycle_step);
                                    (void)load_save_id(*id);
                                }
                            } else {
                                core::log_format(core::LogLevel::Info, "WORLD_CYCLE step {} create {}",
                                    world_cycle_step, what);
                                player_ui.screen = ui::UiScreen::NewGameSetup;
                                (void)select_pending_terrain_preset(what);
                                pending_terrain_config.seed = 1000U + world_cycle_step * 7919U;
                                create_new_world(app::new_world::Request{
                                    std::format("cycle-{}", world_cycle_step), std::format("Cycle {}", world_cycle_step),
                                    std::string(what), "Normal", "Empty", false});
                            }
                        }
                    }
                }
            }
            if (window.consume_key(VK_F11)) {
                if (window.key_down(VK_SHIFT)) housing_price_shortcut_pressed = true;
                else (void)apply_window_fullscreen(!window.fullscreen());
            }
            transport::RoadWorldPosition cursor{};
            transport::RoadWorldPosition rail_cursor{};
            double cursor_ray_origin[3]{};
            double cursor_ray_direction[3]{};
            std::optional<rail::RailSnapTarget> rail_cursor_snap;
            std::vector<RailWorldPoint> rail_current_path;
            std::vector<RailWorldPoint> rail_current_paired_path;
            bool rail_current_bundle_branch = false;
            std::array<double, 2U> rail_branch_start_heights{};
            const auto rail_alignment_heights = [&](std::span<const RailWorldPoint> path) {
                if (!rail_smooth_grade || path.empty()) return std::vector<double>{};
                const auto& end=path.back();
                // Preserve terrain-following surface track until a height
                // transition is requested; flat construction need not create
                // hundreds of four-metre graph edges.
                const auto& start = path.front();
                if (rail_target_height == 0.0 &&
                    std::abs(rail_start_elevation - terrain_heightfield.sample_render_height(start.x, start.y)) < .02 &&
                    (!rail_cursor_snap || std::abs(rail_cursor_snap->elevation -
                        terrain_heightfield.sample_render_height(end.x, end.y)) < .02))
                    return std::vector<double>{};
                const double target=rail_cursor_snap ? rail_cursor_snap->elevation :
                    terrain_heightfield.sample_render_height(end.x,end.y)+rail_target_height;
                return rail::vertical_alignment_heights(path,rail_start_elevation,target);
            };
            const auto rail_footprint_occupied = [&](const rail::RailConstructionFootprint& footprint) {
                const std::array<RailWorldPoint,2> path{{{footprint.start_x,footprint.start_z},
                    {footprint.end_x,footprint.end_z}}};
                return occupied_corridor_intersects(path,footprint.half_width);
            };
            const auto rail_requests_occupied = [&](std::span<const rail::RailTrackPlacementRequest> requests) {
                std::vector<rail::RailConstructionResult> checked;
                checked.reserve(requests.size());
                // Only the small candidate gesture is indexed. Existing snap
                // connections are resolved below; never copy the whole city.
                std::map<std::pair<double,double>,std::vector<double>> surface_endpoints;
                const auto add_surface = [&](double x,double z,double height) {
                    surface_endpoints[{x,z}].push_back(height);
                };
                for(const auto& request:requests) {
                    checked.push_back(rail_network.validate_track(request,terrain_heightfield,&water_geography));
                    if(checked.back().applied_mode!=rail::RailElevationMode::Surface) continue;
                    add_surface(request.start_x,request.start_z,request.start_elevation.value_or(
                        terrain_heightfield.sample_render_height(request.start_x,request.start_z)));
                    add_surface(request.end_x,request.end_z,request.end_elevation.value_or(
                        terrain_heightfield.sample_render_height(request.end_x,request.end_z)));
                }
                const auto add_snap_surface = [&](const std::optional<rail::RailSnapTarget>& snap) {
                    if(!snap) return;
                    const bool surface=snap->elevation_mode==rail::RailElevationMode::Surface ||
                        (snap->node_id!=0U && std::any_of(rail_network.edges().begin(),rail_network.edges().end(),
                            [&](const auto& edge) {return edge.enabled &&
                                edge.elevation_mode==rail::RailElevationMode::Surface &&
                                (edge.from==snap->node_id || edge.to==snap->node_id);}));
                    if(surface) add_surface(snap->x,snap->z,snap->elevation);
                };
                add_snap_surface(rail_pending_start_snap);add_snap_surface(rail_cursor_snap);
                if(rail_track_count == 2U) {
                    if(rail_pending_start_snap) add_snap_surface(rail_network.parallel_track_target(*rail_pending_start_snap));
                    if(rail_cursor_snap) add_snap_surface(rail_network.parallel_track_target(*rail_cursor_snap));
                }
                const auto surface_at = [&](double x,double z,const std::optional<double>& height) {
                    const auto found=surface_endpoints.find({x,z});
                    return height && found!=surface_endpoints.end() &&
                        std::any_of(found->second.begin(),found->second.end(),
                            [&](double h){return std::abs(h-*height)<=.05;});
                };
                for(std::size_t i=0;i<requests.size();++i) {
                    const auto& request=requests[i];
                    for(const auto& footprint:rail::rail_construction_footprints(request,checked[i].applied_mode,
                            terrain_heightfield,surface_at(request.start_x,request.start_z,request.start_elevation),
                            surface_at(request.end_x,request.end_z,request.end_elevation)))
                        if(rail_footprint_occupied(footprint)) return true;
                }
                return false;
            };
            // A merge only extends a single open public endpoint into free space.
            const auto rail_merge_tapers = [&]() -> std::array<double, 2U> {
                if (rail_track_count != 2U || bool(rail_pending_start_snap) == bool(rail_cursor_snap)) return {0.0, 0.0};
                const auto& snap = rail_pending_start_snap ? rail_pending_start_snap : rail_cursor_snap;
                if (snap->kind != rail::RailSnapKind::Node || rail_network.parallel_track_target(*snap)) return {0.0, 0.0};
                std::size_t degree = 0U;
                for (const auto& edge : rail_network.edges()) {
                    if (!edge.enabled || (edge.from != snap->node_id && edge.to != snap->node_id)) continue;
                    if (edge.station_internal) return {0.0, 0.0};
                    ++degree;
                }
                if (degree != 1U) return {0.0, 0.0};
                return rail_pending_start_snap ? std::array<double, 2U>{30.0, 0.0} : std::array<double, 2U>{0.0, 30.0};
            };
            const auto rail_tapered_path = [](std::span<const RailWorldPoint> centre, double offset,
                double taper_start, double taper_end) {
                // Preserve the exact legacy output, including its handling of degenerate input.
                if (taper_start == 0.0 && taper_end == 0.0) return rail_offset_path(centre, offset);
                std::vector<rail::RailAlignmentPoint> alignment;
                for (const auto& point : centre) alignment.push_back({point.x, point.y});
                const auto tapered = rail::tapered_offset_path(alignment, offset, taper_start, taper_end);
                std::vector<RailWorldPoint> result;
                for (const auto& point : tapered) result.push_back({point.x, point.z});
                return result;
            };
            // Resolve both actual lane points before replacing the legacy paired path.
            const auto rail_bundle_branch_paths = [&](std::span<const RailWorldPoint> primary,
                std::vector<RailWorldPoint>& first, std::vector<RailWorldPoint>& second) {
                if (rail_track_count != 2U || !rail_pending_start_snap || rail_cursor_snap ||
                    rail_pending_start_snap->kind != rail::RailSnapKind::EdgePoint || primary.size() < 2U) return false;
                const auto& snap = *rail_pending_start_snap;
                const auto partner = rail_network.parallel_track_target(snap);
                if (!partner) return false;
                const auto edges = rail_network.edges();
                const auto nodes = rail_network.nodes();
                const auto edge = std::find_if(edges.begin(), edges.end(), [&](const auto& e) { return e.id == snap.edge_id; });
                if (edge == edges.end() || !edge->enabled || edge->station_internal || edge->bundle_id == 0U) return false;
                const auto* bundle = rail_network.bundle(edge->bundle_id);
                if (!bundle || (bundle->lanes.size() != 2U && bundle->lanes.size() != 4U)) return false;
                if (bundle->lanes.size() == 4U && edge->lane_index != 1U && edge->lane_index != 2U) return false;
                const auto from = std::find_if(nodes.begin(), nodes.end(), [&](const auto& n) { return n.id == edge->from; });
                const auto to = std::find_if(nodes.begin(), nodes.end(), [&](const auto& n) { return n.id == edge->to; });
                if (from == nodes.end() || to == nodes.end()) return false;
                const double dx = to->x - from->x, dz = to->z - from->z;
                const double length2 = dx*dx + dz*dz;
                if (length2 <= 1.0e-8) return false;
                const double fraction = std::clamp(((snap.x-from->x)*dx + (snap.z-from->z)*dz)/length2, 0.0, 1.0);
                const rail::RailBundleEdge* entry = nullptr;
                for (const auto& lane : bundle->lanes) for (const auto& candidate : lane.edges)
                    if (candidate.edge_id == edge->id) {
                        if (entry || lane.lane_index != edge->lane_index) return false;
                        entry = &candidate;
                    }
                if (!entry) return false;
                const double s = std::lerp(entry->s_begin, entry->s_end, entry->forward ? fraction : 1.0-fraction);
                const auto points = rail_network.resolve_bundle_station(bundle->id, s);
                if (!points || points->size() != bundle->lanes.size()) return false;
                const auto lane_point_near = [](double x, double z, const auto& point) { return std::hypot(x-point.x, z-point.z) <= 0.25; };
                const rail::RailBundleLanePoint* first_point = nullptr;
                const rail::RailBundleLanePoint* second_point = nullptr;
                if (points->size() == 2U) {
                    first_point = &(*points)[0]; second_point = &(*points)[1];
                } else {
                    for (const auto& point : *points) {
                        if (point.lane_index == 1U) {
                            if (first_point) return false;
                            first_point = &point;
                        } else if (point.lane_index == 2U) {
                            if (second_point) return false;
                            second_point = &point;
                        }
                    }
                }
                if (!first_point || !second_point || first_point->lane_index == second_point->lane_index) return false;
                const bool match0 = lane_point_near(snap.x, snap.z, *first_point);
                const bool match1 = lane_point_near(snap.x, snap.z, *second_point);
                if (match0 == match1) return false;
                const auto& selected = match0 ? *first_point : *second_point;
                const auto& other = match0 ? *second_point : *first_point;
                if (selected.lane_index != edge->lane_index || !lane_point_near(partner->x, partner->z, other) ||
                    lane_point_near(partner->x, partner->z, selected)) return false;
                const double chord_x = primary.back().x-primary.front().x;
                const double chord_z = primary.back().y-primary.front().y;
                const double chord_length = std::hypot(chord_x, chord_z);
                if (chord_length <= 1.0e-8 ||
                    std::abs(selected.tangent_x*chord_z-selected.tangent_z*chord_x)/chord_length < 0.01) return false;
                const double shift_x = (selected.x + other.x)*0.5 - primary.front().x;
                const double shift_z = (selected.z + other.z)*0.5 - primary.front().y;
                std::vector<rail::RailAlignmentPoint> centre;
                for (const auto& p : primary) centre.push_back({p.x + shift_x, p.y + shift_z});
                const double tx = centre[1].x-centre[0].x, tz = centre[1].z-centre[0].z;
                const double side = -tz*(selected.x-other.x) + tx*(selected.z-other.z);
                if (!std::isfinite(side) || std::abs(side) <= 1.0e-8) return false;
                const std::array<double, 2U> offsets{side > 0.0 ? 2.2 : -2.2, side > 0.0 ? -2.2 : 2.2};
                const std::array<rail::RailAlignmentPoint, 2U> starts{{{selected.x, selected.z}, {other.x, other.z}}};
                const auto paths = rail::branch_lane_paths(centre, offsets, starts, 30.0);
                // A resolved branch which is too short or degenerate is invalid, not a legacy fallback.
                first.clear(); second.clear();
                if (paths.size() == 2U) {
                    for (const auto& p : paths[0]) first.push_back({p.x, p.z});
                    for (const auto& p : paths[1]) second.push_back({p.x, p.z});
                }
                const auto height = [&](const auto& point) -> std::optional<double> {
                    const auto e = std::find_if(edges.begin(), edges.end(), [&](const auto& item) { return item.id == point.edge_id; });
                    if (e == edges.end()) return std::nullopt;
                    const auto a = std::find_if(nodes.begin(), nodes.end(), [&](const auto& n) { return n.id == e->from; });
                    const auto b = std::find_if(nodes.begin(), nodes.end(), [&](const auto& n) { return n.id == e->to; });
                    if (a == nodes.end() || b == nodes.end()) return std::nullopt;
                    return std::lerp(a->elevation, b->elevation, point.edge_fraction);
                };
                const auto h0 = height(selected), h1 = height(other);
                if (!h0 || !h1) return false;
                rail_branch_start_heights = {*h0, *h1};
                return true;
            };
            // Build and preflight the same centre-derived requests for preview and commit.
            const auto rail_shared_pair_requests = [&](std::span<const RailWorldPoint> centre,
                std::vector<rail::RailTrackPlacementRequest>& requests,
                std::span<const RailWorldPoint> paired_first = {},
                std::span<const RailWorldPoint> paired_second = {}, unsigned lane_count = 2U,
                double taper_start = 0.0, double taper_end = 0.0) {
                if (centre.size() < 2U || (lane_count != 2U && lane_count != 4U) ||
                    (lane_count != 2U && (!paired_first.empty() || !paired_second.empty() || taper_start != 0.0 || taper_end != 0.0)) ||
                    ((taper_start != 0.0 || taper_end != 0.0) && (!paired_first.empty() || !paired_second.empty()))) return false;
                const auto dense_centre = (taper_start != 0.0 || taper_end != 0.0) ?
                    rail_tapered_path(centre, 0.0, taper_start, taper_end) : std::vector<RailWorldPoint>(centre.begin(), centre.end());
                if (dense_centre.size() < 2U) return false;
                std::vector<std::vector<RailWorldPoint>> paths;
                for (unsigned lane = 0U; lane < lane_count; ++lane) {
                    const double offset = (static_cast<double>(lane) - (lane_count - 1U) * 0.5) * 4.4;
                    if (lane == 0U && !paired_first.empty())
                        paths.emplace_back(paired_first.begin(), paired_first.end());
                    else if (lane == 1U && !paired_second.empty())
                        paths.emplace_back(paired_second.begin(), paired_second.end());
                    else paths.push_back(rail_tapered_path(centre, offset, taper_start, taper_end));
                    if (paths.back().size() != dense_centre.size()) return false;
                }
                auto heights = rail_alignment_heights(dense_centre);
                if (heights.empty()) {
                    const double offset = rail_selected_elevation == rail::RailElevationMode::Elevated ? 6.0 :
                        rail_selected_elevation == rail::RailElevationMode::Underground ? -6.0 : 0.0;
                    for (const auto& point : dense_centre)
                        heights.push_back(terrain_heightfield.sample_render_height(point.x, point.y) + offset);
                }
                if (taper_start > 0.0 && rail_pending_start_snap) heights.front() = rail_pending_start_snap->elevation;
                if (taper_end > 0.0 && rail_cursor_snap) heights.back() = rail_cursor_snap->elevation;
                std::vector<rail::RailTrackPlacementRequest> centre_requests;
                for (std::size_t i = 1; i < dense_centre.size(); ++i) {
                    rail::RailTrackPlacementRequest request{dense_centre[i-1].x, dense_centre[i-1].y,
                        dense_centre[i].x, dense_centre[i].y, rail_selected_elevation, paired_first.empty(),
                        transport::network_maximum_average_grade, construction_anarchy};
                    request.start_elevation = heights[i-1]; request.end_elevation = heights[i];
                    request.automatic_structure = rail_smooth_grade;
                    const auto checked = rail_network.validate_track(request, terrain_heightfield, &water_geography);
                    if (!checked.success()) return false;
                    request.shared_structure = checked.applied_mode;
                    centre_requests.push_back(request);
                }
                // Probe the complete cross-section, including the outer rail footprint.
                for (std::size_t i = 0; i < centre_requests.size(); ++i) {
                    for (int lateral = -4; lateral <= 4; ++lateral) {
                        const double fraction = static_cast<double>(lateral) / 4.0;
                        auto probe = centre_requests[i];
                        const double outer_offset = (lane_count - 1U) * 0.5 * 4.4;
                        const double scale = lane_count == 2U ? 3.9 / 2.2 : (outer_offset + 1.7) / outer_offset;
                        const auto& edge = lane_count == 2U || lateral >= 0 ? paths.back() : paths.front();
                        const double signed_fraction = lane_count == 2U ? fraction : std::abs(fraction);
                        probe.start_x = dense_centre[i].x + (edge[i].x-dense_centre[i].x)*signed_fraction*scale;
                        probe.start_z = dense_centre[i].y + (edge[i].y-dense_centre[i].y)*signed_fraction*scale;
                        probe.end_x = dense_centre[i+1].x + (edge[i+1].x-dense_centre[i+1].x)*signed_fraction*scale;
                        probe.end_z = dense_centre[i+1].y + (edge[i+1].y-dense_centre[i+1].y)*signed_fraction*scale;
                        if (!rail_network.validate_track(probe, terrain_heightfield, &water_geography).success()) return false;
                    }
                }
                for (unsigned lane = 0U; lane < lane_count; ++lane) {
                    const auto& path = paths[lane];
                    for (std::size_t i = 0; i < centre_requests.size(); ++i) {
                        auto request = centre_requests[i];
                        request.start_x = path[i].x; request.start_z = path[i].y;
                        request.end_x = path[i+1].x; request.end_z = path[i+1].y;
                        if (i == 0U && rail_current_bundle_branch) {
                            request.start_elevation = rail_branch_start_heights[lane];
                        } else if (i == 0U && !paired_first.empty() && rail_pending_start_snap) {
                            const auto lane_start = lane == 0U ? rail_pending_start_snap :
                                rail_network.parallel_track_target(*rail_pending_start_snap);
                            if (lane_start) request.start_elevation = lane_start->elevation;
                        }
                        if (!rail_network.validate_track(request, terrain_heightfield, &water_geography).success()) return false;
                        requests.push_back(request);
                    }
                }
                return true;
            };
            struct RailFourTrackContinuation {
                std::vector<RailWorldPoint> centre;
                std::vector<std::vector<RailWorldPoint>> paths;
                std::array<double, 4U> start_elevations;
                std::vector<rail::RailAllowedConnection> allowed_connections;
            };
            const auto rail_four_track_continuation = [&](std::span<const RailWorldPoint> centre,
                const std::optional<rail::RailSnapTarget>& snap) -> std::optional<RailFourTrackContinuation> {
                if (!snap || snap->kind != rail::RailSnapKind::Node || rail_cursor_snap || centre.size() < 2U) return std::nullopt;
                const auto end = rail_network.find_bundle_end_at_node(snap->node_id);
                if (!end || (end->lanes.size() != 2U && end->lanes.size() != 4U) ||
                    end->elevations.size() != end->lanes.size()) return std::nullopt;
                const double dx = centre[1].x-centre[0].x, dz = centre[1].y-centre[0].y;
                const double length = std::hypot(dx, dz);
                if (length <= 1.0e-8 || (dx*end->outward_tangent_x + dz*end->outward_tangent_z)/length < 0.9396926207859084)
                    return std::nullopt;
                double cx = 0.0, cz = 0.0;
                std::vector<std::size_t> order;
                for (std::size_t i = 0; i < end->lanes.size(); ++i) {
                    cx += end->lanes[i].x; cz += end->lanes[i].z; order.push_back(i);
                }
                cx /= end->lanes.size(); cz /= end->lanes.size();
                std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
                    const auto projection = [&](std::size_t i) {
                        return -end->outward_tangent_z*(end->lanes[i].x-cx) +
                            end->outward_tangent_x*(end->lanes[i].z-cz);
                    };
                    return projection(a) < projection(b);
                });
                std::vector<rail::RailAlignmentPoint> translated;
                for (const auto& p : centre) translated.push_back({cx+p.x-centre.front().x, cz+p.y-centre.front().y});
                const std::array<double, 4U> offsets{-6.6, -2.2, 2.2, 6.6};
                std::array<rail::RailAlignmentPoint, 4U> starts;
                RailFourTrackContinuation result;
                for (std::size_t i = 0; i < 4U; ++i) {
                    const auto index = order[end->lanes.size() == 2U ? i/2U : i];
                    starts[i] = {end->lanes[index].x, end->lanes[index].z};
                    result.start_elevations[i] = end->elevations[index];
                    result.allowed_connections.push_back({static_cast<std::uint32_t>(i), starts[i].x, starts[i].z, 0.25});
                }
                const auto paths = rail::branch_lane_paths(translated, offsets, starts, 30.0);
                const auto dense = rail::tapered_offset_path(translated, 0.0, 30.0, 0.0);
                for (const auto& p : dense) result.centre.push_back({p.x, p.z});
                for (const auto& path : paths) {
                    result.paths.emplace_back();
                    for (const auto& p : path) result.paths.back().push_back({p.x, p.z});
                }
                return result;
            };
            const auto rail_four_track_continuation_requests = [&](const RailFourTrackContinuation& continuation,
                std::vector<rail::RailTrackPlacementRequest>& requests) {
                const auto& centre = continuation.centre;
                if (centre.size() < 2U || continuation.paths.size() != 4U) return false;
                auto heights = rail_alignment_heights(centre);
                if (heights.empty()) {
                    const double offset = rail_selected_elevation == rail::RailElevationMode::Elevated ? 6.0 :
                        rail_selected_elevation == rail::RailElevationMode::Underground ? -6.0 : 0.0;
                    for (const auto& p : centre) heights.push_back(terrain_heightfield.sample_render_height(p.x, p.y) + offset);
                }
                std::vector<rail::RailTrackPlacementRequest> centres;
                for (std::size_t i = 1; i < centre.size(); ++i) {
                    rail::RailTrackPlacementRequest request{centre[i-1].x, centre[i-1].y, centre[i].x, centre[i].y,
                        rail_selected_elevation, true, transport::network_maximum_average_grade, construction_anarchy};
                    request.start_elevation = heights[i-1]; request.end_elevation = heights[i];
                    request.automatic_structure = rail_smooth_grade;
                    const auto checked = rail_network.validate_track(request, terrain_heightfield, &water_geography);
                    if (!checked.success()) return false;
                    request.shared_structure = checked.applied_mode;
                    centres.push_back(request);
                }
                for (const auto& path : continuation.paths) if (path.size() != centre.size()) return false;
                for (std::size_t i = 0; i < centres.size(); ++i) {
                    for (int lateral = -4; lateral <= 4; ++lateral) {
                        const auto& edge = lateral >= 0 ? continuation.paths.back() : continuation.paths.front();
                        const double fraction = std::abs(static_cast<double>(lateral)/4.0) * (8.3/6.6);
                        auto probe = centres[i];
                        probe.start_x = centre[i].x+(edge[i].x-centre[i].x)*fraction;
                        probe.start_z = centre[i].y+(edge[i].y-centre[i].y)*fraction;
                        probe.end_x = centre[i+1].x+(edge[i+1].x-centre[i+1].x)*fraction;
                        probe.end_z = centre[i+1].y+(edge[i+1].y-centre[i+1].y)*fraction;
                        if (!rail_network.validate_track(probe, terrain_heightfield, &water_geography).success()) return false;
                    }
                }
                for (std::size_t lane = 0; lane < 4U; ++lane) for (std::size_t i = 0; i < centres.size(); ++i) {
                    auto request = centres[i];
                    const auto& path = continuation.paths[lane];
                    request.start_x = path[i].x; request.start_z = path[i].y;
                    request.end_x = path[i+1].x; request.end_z = path[i+1].y;
                    if (i == 0U) request.start_elevation = continuation.start_elevations[lane];
                    if (!rail_network.validate_track(request, terrain_heightfield, &water_geography).success()) return false;
                    requests.push_back(request);
                }
                return true;
            };
            // build_track can also connect an unsnapped lane endpoint to an existing
            // node or split an edge. Conservatively reject these in four-track mode.
            const auto rail_four_track_connects_existing = [&](std::span<const rail::RailTrackPlacementRequest> requests,
                std::span<const rail::RailAllowedConnection> allowed = {}) {
                std::map<rail::RailNodeId, const rail::RailNode*> nodes_by_id;
                for (const auto& node : rail_network.nodes()) nodes_by_id.emplace(node.id, &node);
                const auto connected = [&](double x, double z) {
                    for (const auto& node : rail_network.nodes())
                        if (std::hypot(node.x - x, node.z - z) <= 0.05) return true;
                    for (const auto& edge : rail_network.edges()) {
                        if (!edge.enabled || edge.station_internal) continue;
                        const auto first = nodes_by_id.find(edge.from);
                        const auto second = nodes_by_id.find(edge.to);
                        if (first == nodes_by_id.end() || second == nodes_by_id.end()) continue;
                        const auto* from = first->second;
                        const auto* to = second->second;
                        const double dx = to->x - from->x, dz = to->z - from->z;
                        const double length_squared = dx*dx + dz*dz;
                        if (length_squared <= 1.0e-8) continue;
                        const double t = std::clamp(((x-from->x)*dx + (z-from->z)*dz) / length_squared, 0.0, 1.0);
                        if (std::hypot(x - (from->x + t*dx), z - (from->z + t*dz)) <= 0.05) return true;
                    }
                    return false;
                };
                const std::size_t segments = allowed.empty() ? 0U : requests.size() / allowed.size();
                for (std::size_t i = 0; i < requests.size(); ++i) {
                    const auto& request = requests[i];
                    const bool allowed_start = segments > 0U && i % segments == 0U &&
                        std::hypot(request.start_x-allowed[i/segments].x, request.start_z-allowed[i/segments].z) <= allowed[i/segments].tolerance_metres;
                    if ((!allowed_start && connected(request.start_x, request.start_z)) || connected(request.end_x, request.end_z)) return true;
                }
                return false;
            };
            const auto rail_occupied_alignment = [&](std::span<const RailWorldPoint> path) {
                if(path.size()<2U) return false;
                const auto samples=path;
                const auto heights=rail_alignment_heights(samples);
                std::vector<rail::RailTrackPlacementRequest> requests;
                for(std::size_t i=1;i<samples.size();++i) {
                    rail::RailTrackPlacementRequest request{samples[i-1].x,samples[i-1].y,
                        samples[i].x,samples[i].y,rail_selected_elevation};
                    if(!heights.empty()) {
                        request.start_elevation=heights[i-1];request.end_elevation=heights[i];
                        request.automatic_structure=true;
                    }
                    requests.push_back(request);
                }
                return rail_requests_occupied(requests);
            };
            bool rail_current_path_auto_curve = false;
            bool rail_current_path_valid = true;
            bool rail_current_endpoint_alignment_valid = true;
            bool rail_current_path_has_paired_path = false;
            bool rail_current_path_crossover = false;
            std::string_view rail_current_path_reason = "Ready";
            double cursor_surface_elevation = 0.0;
            bool cursor_on_road_surface = false;
            transport::RoadSegmentId cursor_road_segment = 0U;
            bool cursor_on_elevated_surface = false;
            bool road_pointer_active = false;

#include "engine/app/main_parts/construction_commits.inc"
