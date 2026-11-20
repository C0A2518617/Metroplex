                if (world_click && !municipal_brush.active &&
                    (player_ui.tool == ui::PlayerTool::Inspect ||
                        (player_ui.tool == ui::PlayerTool::Select && entity_hover_enabled))) {
                    cancel_station_extension();
                    cancel_station_module();
                    world_selection.clear(); selected.reset(); road_cache.set_selected({});
                    double nearest_distance = std::numeric_limits<double>::infinity();
                    ui::SelectionRef nearest_selection=hovered_entity;
                    selected_tree.reset();
                    if (nearest_selection.kind == ui::SelectionKind::Tree && hovered_tree) {
                        selected_tree=hovered_tree;
                        selected_tree_tile_x=static_cast<int>(std::floor(hovered_tree->tree.position[0]/512.0));
                        selected_tree_tile_z=static_cast<int>(std::floor(hovered_tree->tree.position[2]/512.0));
                    }
                    if (nearest_selection) nearest_distance=0.0;
                    // Authored utility facilities are not ParcelBuilding
                    // entities, so test their actual rotated footprint before
                    // the generic ray pick.
                    if (!nearest_selection) for (const auto& facility : utility_facility_placements) {
                        const auto dx = cursor.x - facility.x;
                        const auto dz = cursor.y - facility.z;
                        const auto cosine = std::cos(facility.rotation);
                        const auto sine = std::sin(facility.rotation);
                        const auto local_x = dx * cosine + dz * sine;
                        const auto local_z = -dx * sine + dz * cosine;
                        if (std::abs(local_x) > facility.width * 0.5 + 0.5 ||
                            std::abs(local_z) > facility.depth * 0.5 + 0.5) continue;
                        nearest_distance = std::hypot(dx, dz);
                        nearest_selection = {ui::SelectionKind::Utility,
                            facility.id, static_cast<std::uint32_t>(facility.kind) + 1U};
                        break;
                    }
                    // A station is a long, visible site. Let any platform,
                    // canopy or ticket-hall click select it before the generic
                    // parcel-building ray pick can claim an adjacent façade.
                    if (!nearest_selection) for (const auto& station : rail_network.stations()) {
                        if (!rail_network.station_contains_point(
                                station.id, cursor.x, cursor.y)) continue;
                        nearest_distance = std::hypot(
                            station.x - cursor.x, station.z - cursor.y);
                        nearest_selection = {
                            ui::SelectionKind::Station, station.id, 0U};
                        break;
                    }
                    if (!nearest_selection) {
                        if (const auto* entity = pick_building_from_ray(
                                cursor_ray_origin, cursor_ray_direction)) {
                            nearest_selection = {ui::SelectionKind::Building,
                                entity->id, entity->generation};
                            nearest_distance = 0.0;
                        }
                    }
                    for (const auto& depot : rail_network.depots()) {
                        const auto distance = std::hypot(depot.x - cursor.x, depot.z - cursor.y);
                        if (distance <= 3.0 && distance < nearest_distance) { nearest_distance = distance; nearest_selection = {ui::SelectionKind::Depot, depot.id, 0U}; }
                    }
                    for (const auto& facility : visual_civic.facilities()) {
                        const auto distance = std::hypot(facility.x - cursor.x,
                            facility.z - cursor.y);
                        if (distance <= 1.5 && distance < nearest_distance) { nearest_distance = distance; nearest_selection = {ui::SelectionKind::Civic, facility.id, 0U}; }
                    }
                    for (const auto& node : water_network.nodes()) {
                        const auto distance = std::hypot(node.x - cursor.x, node.z - cursor.y);
                        if (distance <= 0.45 && distance < nearest_distance) { nearest_distance = distance; nearest_selection = {ui::SelectionKind::Utility, node.id, 0U}; }
                    }
                    if (!nearest_selection) {
                        selected = underground_view ? graphics::pick_tunnel_road_segment(
                            road_source, terrain_heightfield, cursor, camera.world_height * 0.015) :
                            graphics::pick_road_segment(road_source, cursor, camera.world_height * 0.015);
                        if (selected) nearest_selection = {ui::SelectionKind::Road, *selected, 0U};
                    }
                    if (!nearest_selection) for (const auto& parcel : parcel_buildings.parcels()) {
                        const auto distance = std::hypot(parcel.footprint.center_x - cursor.x, parcel.footprint.center_z - cursor.y);
                        if (distance <= std::max(2.0, std::hypot(parcel.footprint.width, parcel.footprint.depth) * 0.5) && distance < nearest_distance) {
                            nearest_distance = distance; nearest_selection = {ui::SelectionKind::Parcel, parcel.id, parcel.generation};
                        }
                    }
                    if (!nearest_selection && utility_chunk_at(cursor.x, cursor.y) != nullptr) {
                        nearest_selection = {ui::SelectionKind::Municipality,
                            city_systems->territory.owner_at(cursor.x, cursor.y, default_municipality()), 0U};
                    }
                    if (nearest_selection) {
                        world_selection.select(nearest_selection); player_ui.select(nearest_selection.id, nearest_selection.generation);
                        {
                            // Per-category select cue: what you click sounds like what it is.
                            auto cue_asset = audio::AudioAssetId::None;
                            switch (nearest_selection.kind) {
                            case ui::SelectionKind::Building:
                                if (const auto* picked = parcel_buildings.find_building_id(nearest_selection.id)) {
                                    switch (picked->land_use) {
                                    case building::BuildingUse::Residential: cue_asset = audio::AudioAssetId::SelectResidential; break;
                                    case building::BuildingUse::Industrial: cue_asset = audio::AudioAssetId::SelectIndustrial; break;
                                    case building::BuildingUse::Commercial:
                                    case building::BuildingUse::Office:
                                    case building::BuildingUse::Mixed: cue_asset = audio::AudioAssetId::SelectCommercial; break;
                                    }
                                } else cue_asset = audio::AudioAssetId::SelectResidential;
                                break;
                            case ui::SelectionKind::Parcel: cue_asset = audio::AudioAssetId::SelectResidential; break;
                            case ui::SelectionKind::Civic: case ui::SelectionKind::Municipality: cue_asset = audio::AudioAssetId::SelectCivic; break;
                            case ui::SelectionKind::Station: case ui::SelectionKind::Depot: cue_asset = audio::AudioAssetId::SelectStation; break;
                            case ui::SelectionKind::Utility: cue_asset = audio::AudioAssetId::SelectIndustrial; break;
                            case ui::SelectionKind::Tree: cue_asset = audio::AudioAssetId::SelectPark; break;
                            default: break;
                            }
                            const auto& select_audio_settings = audio_system.settings();
                            if (cue_asset != audio::AudioAssetId::None && !select_audio_settings.muted)
                                (void)audio_backend.play({cue_asset, audio::make_audio_event(audio::AudioEventType::UiConfirm, utility_tick),
                                    select_audio_settings.master * select_audio_settings.ui});
                        }
                        if (nearest_selection.kind == ui::SelectionKind::Road) { selected = nearest_selection.id; road_cache.set_selected(selected); }
                        (void)game_session.record_action(game::TutorialAction::EntityInspected, utility_tick);
                    } else { player_ui.selected_entity.reset(); notification_feed.push("Nothing to inspect here", ui::NotificationSeverity::Info, utility_tick); }
                    if(selection_diagnostics)core::log_format(core::LogLevel::Info,
                        "Selection diagnostic inspect: kind={} id={} generation={} current={} current_id={} current_generation={} tree_cached={}",
                        static_cast<unsigned>(nearest_selection.kind),nearest_selection.id,nearest_selection.generation,
                        static_cast<unsigned>(world_selection.current().kind),world_selection.current().id,
                        world_selection.current().generation,selected_tree.has_value());
                    if (experience_course) {
                        core::log_format(core::LogLevel::Info,
                            "Experience inspection input: cursor=({}, {}) tool={} selected-kind={} selected-id={}",
                            cursor.x, cursor.y, static_cast<unsigned>(player_ui.tool),
                            static_cast<unsigned>(nearest_selection.kind), nearest_selection.id);
                    }
                    page_upload_required = true;
                    preview_upload_required = true;
                } else if (world_click && player_ui.tool == ui::PlayerTool::Demolition) {
                    (void)commit_world_demolition();
                } else if (world_click) {
                    if (municipal_brush.active) {
                        begin_municipal_stroke(cursor.x, cursor.y, municipal_brush.erase);
                        preview_upload_required = true;
                    } else if (player_ui.tool == ui::PlayerTool::Rail) {
                        const auto option = player_ui.active_option;
                        const bool track_option = option == ui::UiControlId::RailTrack ||
                            option == ui::UiControlId::RailTrackSingle || option == ui::UiControlId::RailTrackDouble ||
                            option == ui::UiControlId::RailTrackElevated || option == ui::UiControlId::RailTrackUnderground;
                        if (track_option) {
                            if (!rail_pending_start) {
                                rail_pending_start = rail_cursor;
                                rail_pending_start_snap = rail_cursor_snap;
                                rail_start_elevation=rail_cursor_snap ? rail_cursor_snap->elevation :
                                    terrain_heightfield.sample_render_height(rail_cursor.x,rail_cursor.y)+
                                    (rail_smooth_grade ? rail_target_height :
                                        rail_selected_elevation==rail::RailElevationMode::Elevated ? 6.0 :
                                        rail_selected_elevation==rail::RailElevationMode::Underground ? -6.0 : 0.0);
                                const bool station_port_locked = rail_pending_start_snap &&
                                    rail_pending_start_snap->kind == rail::RailSnapKind::StationPort;
                                notification_feed.push(station_port_locked ?
                                    (rail_curve_mode ?
                                        "Station port locked: choose a curve control point" :
                                        "Station port locked: choose an end point") :
                                    (rail_curve_mode ?
                                        "Rail start selected: choose a curve control point" :
                                        "Rail start selected: choose an end point"),
                                    ui::NotificationSeverity::Info, utility_tick);
                                preview_upload_required = true;
                            } else if (rail_curve_mode && !rail_pending_control) {
                                // A manual curve's middle click is intentionally
                                // freeform; snapping is reserved for its real
                                // endpoints so the tangent can be shaped freely.
                                rail_pending_control = cursor;
                                notification_feed.push("Curve control selected: choose an end point",
                                    ui::NotificationSeverity::Info, utility_tick);
                                preview_upload_required = true;
                            }
                            else {
                                (void)commit_rail_track();
                            }
                        } else if (option == ui::UiControlId::RailStation || option == ui::UiControlId::RailStationSurface ||
                            option == ui::UiControlId::RailStationElevated || option == ui::UiControlId::RailStationUnderground ||
                            option == ui::UiControlId::RailStationLocal || option == ui::UiControlId::RailStationCentral || option == ui::UiControlId::RailStationIsland) {
                            (void)commit_rail_station(option);
                        } else if (player_ui.active_option == ui::UiControlId::RailDepot) {
                            (void)commit_rail_depot();
                        } else if (player_ui.active_option == ui::UiControlId::RailService || player_ui.active_option == ui::UiControlId::RailServiceRapid) {
                            const auto* current_draft = rail_line_builder.draft();
                            const std::optional<rail::RailServiceStop> previous_stop =
                                current_draft != nullptr && !current_draft->stops.empty() ?
                                std::optional<rail::RailServiceStop>{current_draft->stops.back()} :
                                std::nullopt;
                            const auto picked_stop = pick_rail_service_stop(cursor.x, cursor.y,
                                std::clamp(camera.world_height * 0.012, 14.0, 22.0),
                                previous_stop);
                            if (!picked_stop.stop) {
                                notification_feed.push("駅を選択してください。色付き停車ポイントで番線を指定できます",
                                    ui::NotificationSeverity::Info, utility_tick);
                                rail_line_message = "Select a station (or click a coloured point for a specific track).";
                                rail_line_error = rail_line_builder.active();
                            } else {
                                const bool rapid = player_ui.active_option == ui::UiControlId::RailServiceRapid;
                                if (!rail_line_builder.active()) {
                                    const auto ordinal = rail_network.services().size() + 1U;
                                    rail_line_builder.begin((rapid ? "Metro Rapid " : "Metro Local ") +
                                        std::to_string(ordinal), rapid ? rail::RailServiceType::Rapid :
                                        rail::RailServiceType::Local);
                                    rail_line_error = false;
                                }
                                const auto result = rail_line_builder.append_stop(rail_network,
                                    *picked_stop.stop);
                                rail_line_validation = rail_line_builder.validate(rail_network);
                                if (result.changed) {
                                    const auto* draft = rail_line_builder.draft();
                                    const auto count = draft != nullptr ? draft->stops.size() : 0U;
                                    rail_line_message = count < 2U ?
                                        "Choose the next station; click a coloured point to override the track." :
                                        "Add the next stop, or finish just before the origin: the line closes back to it.";
                                    rail_line_error = false;
                                    notification_feed.push(std::string(picked_stop.explicit_platform ?
                                            "停車番線を指定しました: " :
                                            "停車番線を自動選択しました: ") +
                                        std::to_string(picked_stop.stop->track_index + 1U),
                                        ui::NotificationSeverity::Info, utility_tick);
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                                    // Clicking the origin station again closes the
                                    // loop: finalize_circular drops the duplicate.
                                    if (draft != nullptr && draft->stops.size() >= 3U &&
                                        draft->stops.back().station_id == draft->stops.front().station_id) {
                                        auto finish = ui::validate_web_message(
                                            R"({"type":"railLine","action":"finish"})");
                                        if (finish.command) (void)web_ui_messages.push(std::move(*finish.command));
                                    }
#endif
                                } else if (!result.validation.issues.empty()) {
                                    rail_line_error = true;
                                    rail_line_message = std::string(rail::rail_line_issue_message(
                                        result.validation.issues.front().code));
                                    notification_feed.push(rail_line_message, ui::NotificationSeverity::Warning,
                                        utility_tick);
                                }
                                preview_upload_required = true;
                            }
                        }
                    } else if (utility_facility_mode) {
                        if (utility_facility_preview.valid) {
                            const auto spec = utility_facility_gameplay_spec(
                                *utility_facility_mode);
                            player_commands.enqueue(ui::PlaceUtilityFacilityCommand{*utility_facility_mode,
                                utility_facility_preview.footprint.x, utility_facility_preview.footprint.z,
                                utility_facility_preview.footprint.rotation,
                                spec.capacity});
                        } else {
                            notification_feed.push(utility_facility_preview.reason.empty() ?
                                "施設を道路沿いの空き地へ配置してください" : utility_facility_preview.reason,
                                ui::NotificationSeverity::Warning, utility_tick);
                        }
                    } else if (civic_placement_mode && !direct_building_selection.empty()) {
                        const auto& f = civic_placement_preview.footprint;
                        const auto checked = direct_building_preview(direct_building_selection,f.x,f.z,f.rotation);
                        const auto* chunk = utility_world.find_nearest_world_chunk(f.x,f.z,zoning.config().chunk_world_size);
                        if (checked.valid && chunk) {
                            core::HitchScope hitch_scope_7("building-place", "buildings", parcel_buildings.buildings().size());
                            auto history_before = capture_infrastructure_history(true);
                            const auto index = static_cast<std::uint32_t>(chunk - utility_world.chunks().data());
                            const auto placed = building::commit_direct_building(parcel_buildings,
                                growable_building_catalog, direct_building_selection,
                                {f.x,f.z,f.width,f.depth,f.rotation}, index, 1U, checked.road_id,
                                scaled_construction_cost(1.0), direct_building_quote,
                                visual_finance.available_construction_cash(), utility_tick,
                                [&] { return direct_building_preview(direct_building_selection,f.x,f.z,f.rotation).valid; },
                                [&](double cost) {
                                    const auto before = visual_finance.capture_persistent_state();
                                    auto receipt_before = construction_receipt;
                                    try { return record_construction_expense("直接建築", cost); }
                                    catch (...) {
                                        (void)visual_finance.restore_persistent_state(before);
                                        construction_receipt = std::move(receipt_before);
                                        throw;
                                    }
                                }, direct_building_visual_seed);
                            if (placed.id) {
                                push_infrastructure_history(std::move(history_before));
                                runtime_completed_capacity.reset();
                                (void)refresh_utility_coverage();
                                building_upload_required = true;
                                (void)rebuild_authored_buildings(); append_visual_scene_building();
                                clear_player_views(); player_ui.tool = ui::PlayerTool::Select;
                                notification_feed.push("選択した建物を建設しました", ui::NotificationSeverity::Info, utility_tick);
                            } else notification_feed.push("価格または配置条件が変わりました。再選択してください", ui::NotificationSeverity::Warning, utility_tick);
                        } else notification_feed.push(checked.reason, ui::NotificationSeverity::Warning, utility_tick);
                    } else if (civic_placement_mode) {
                        if (civic_placement_preview.valid) {
                            if (const auto* chunk = utility_world.find_nearest_world_chunk(
                                    civic_placement_preview.footprint.x,
                                    civic_placement_preview.footprint.z,
                                    zoning.config().chunk_world_size)) {
                                player_commands.enqueue(ui::PlaceCivicCommand{
                                    civic_service, chunk->coord(),
                                    civic_placement_preview.footprint.x,
                                    civic_placement_preview.footprint.z,
                                    civic_placement_preview.footprint.rotation,
                                    civic_facility_capacity * civic::civic_archetype_multiplier(civic_archetype), civic_archetype});
                            } else {
                                notification_feed.push(
                                    "No simulation district owns this site",
                                    ui::NotificationSeverity::Warning, utility_tick);
                            }
                        } else {
                            notification_feed.push(civic_placement_preview.reason.empty() ?
                                "公共施設を道路沿いの平坦な空き地へ配置してください" :
                                civic_placement_preview.reason,
                                ui::NotificationSeverity::Warning, utility_tick);
                        }
                    } else if (zoning_mode) {
                        (void)ensure_visible_zoning_grid();
                        if (!visible_zoning_grid.ready()) {
                            notification_feed.push("ゾーニング範囲を準備中です",
                                ui::NotificationSeverity::Info, utility_tick);
                            preview_upload_required = true;
                            continue;
                        }
                        zoning_tool.begin(cursor.x, cursor.y);
                        zoning_tool.set_existing_zones(zoning.designations());
                        zoning_tool.set_grid_cells(ensure_visible_zoning_grid());
                        zoning_tool_grid_revision = visible_zoning_grid.revision();
                        zoning_pointer_active = true;
                    } else if (utility_mode != UtilityMode::Road) {
                        const auto network = utility_mode == UtilityMode::Water ? ui::UtilityNetworkKind::Water :
                            utility_mode == UtilityMode::Sewage ? ui::UtilityNetworkKind::Sewage : ui::UtilityNetworkKind::Power;
                        const auto snap = utility_snap_target_at(network, cursor.x, cursor.y);
                        const auto node = snap ? snap->node : 0U;
                        const auto segment = snap ? snap->segment : 0U;
                        const auto position = snap ? snap->position : cursor;
                        if (!pending_utility_start) {
                            pending_utility_node = node;
                            pending_utility_segment = segment;
                            pending_utility_start = position;
                        } else {
                            player_commands.enqueue(ui::PlaceUtilityLineCommand{
                                network, pending_utility_node, node, utility_trunk_capacity,
                                pending_utility_start->x, pending_utility_start->y,
                                position.x, position.y, pending_utility_node == 0U,
                                node == 0U, pending_utility_segment, segment});
                        }
                    }
                    if (!civic_placement_mode && !zoning_mode && utility_mode == UtilityMode::Road && player_ui.tool == ui::PlayerTool::Road) {
                        if (!road_tool.placing()) {
                            road_start_height_offset = road_height_offset;
                            road_start_surface_elevation = cursor_on_road_surface ?
                                std::optional<double>{cursor_surface_elevation} : std::nullopt;
                            road_start_on_elevated_surface = cursor_on_elevated_surface;
                        }
                        apply_road_height_profile(cursor,
                            cursor_on_road_surface ? std::optional<double>{cursor_surface_elevation} : std::nullopt,
                            cursor_on_elevated_surface);
                        if (road_tool.accept_click(cursor)) {
                            if (road_tool.mode() == transport::RoadToolMode::Grid) {
                                const auto layout = road_tool.grid_layout();
                                std::vector<transport::RoadPlacementRequest> requests;
                                if (layout.valid) {
                                    requests.reserve(layout.roads.size());
                                    for (const auto& request : layout.roads)
                                        requests.push_back(configure_road_request(request));
                                }
                                player_commands.enqueue(ui::BuildRoadGridCommand{
                                    std::move(requests), active_custom_road});
                            } else {
                                player_commands.enqueue(ui::BuildRoadCommand{
                                    configure_road_request(road_tool.preview_request()), active_custom_road});
                                if (road_tool.parallel())
                                    player_commands.enqueue(ui::BuildRoadCommand{
                                        configure_road_request(road_tool.parallel_request()), active_custom_road});
                            }
                        }
                    }
                    preview_upload_required = true;
                }
