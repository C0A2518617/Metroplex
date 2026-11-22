                    std::chrono::duration<double>(frame_time - last_web_ui_snapshot).count() >= 0.25)) {
                    const auto web_snapshot_started = std::chrono::steady_clock::now();
                    // Diagnostics are opt-in; disabled builds perform no extra clock reads.
                    static const bool ui_timing_enabled = [] {
                        wchar_t value[3]{};
                        return GetEnvironmentVariableW(L"METROPLEX_DIAGNOSTIC_UI_TIMINGS", value, 3) == 1 && value[0] == L'1';
                    }();
                    std::array<double, 15> ui_timing_ms{};
                    auto ui_timing_last = web_snapshot_started;
                    const auto ui_timing_mark = [&](std::size_t phase) {
                        if (ui_timing_enabled) {
                            const auto now = std::chrono::steady_clock::now();
                            ui_timing_ms[phase] += std::chrono::duration<double, std::milli>(now - ui_timing_last).count();
                            ui_timing_last = now;
                        }
                    };
                    const auto* new_world_terrain_preview =
                        player_ui.screen == ui::UiScreen::NewGameSetup ?
                            pending_terrain_preview() : nullptr;
                    std::ostringstream snapshot;
                    const auto clock = forced_time_of_day ? graphics::simulation_time_at_hour(*forced_time_of_day) :
                        graphics::simulation_time_at_hour(static_cast<float>(solar_clock.hour));
                    const bool web_rail_track_active = player_ui.category == ui::BuildCategory::Rail &&
                        player_ui.tool == ui::PlayerTool::Rail &&
                        (player_ui.active_option == ui::UiControlId::RailTrack ||
                         player_ui.active_option == ui::UiControlId::RailTrackSingle ||
                         player_ui.active_option == ui::UiControlId::RailTrackDouble ||
                         player_ui.active_option == ui::UiControlId::RailTrackElevated ||
                         player_ui.active_option == ui::UiControlId::RailTrackUnderground);
                    const bool web_rail_station_active = player_ui.category == ui::BuildCategory::Rail &&
                        player_ui.tool == ui::PlayerTool::Rail &&
                        (player_ui.active_option == ui::UiControlId::RailStation ||
                            player_ui.active_option == ui::UiControlId::RailStationSurface ||
                            player_ui.active_option == ui::UiControlId::RailStationElevated ||
                            player_ui.active_option == ui::UiControlId::RailStationUnderground ||
                            player_ui.active_option == ui::UiControlId::RailStationLocal ||
                            player_ui.active_option == ui::UiControlId::RailStationCentral || player_ui.active_option == ui::UiControlId::RailStationIsland);
                    const bool web_rail_depot_active = player_ui.category == ui::BuildCategory::Rail &&
                        player_ui.tool == ui::PlayerTool::Rail &&
                        player_ui.active_option == ui::UiControlId::RailDepot;
                    const bool web_rail_construction_active = web_rail_track_active ||
                        web_rail_station_active || web_rail_depot_active;
                    const auto merge_tapers = rail_merge_tapers();
                    const bool web_rail_pair_contract_valid =
                        !((merge_tapers[0] > 0.0 || merge_tapers[1] > 0.0) && rail_current_path_reason == "TooShort") &&
                        rail_current_path_reason != "PairedPortTrackMismatch" &&
                        rail_current_path_reason != "PairedTrackUnavailable" &&
                        rail_current_path_reason != "PairedPathInvalid";
                    const auto web_four_continuation = rail_track_count == 4U ?
                        rail_four_track_continuation(rail_current_path, rail_pending_start_snap) : std::nullopt;
                    bool web_rail_geometry_valid = web_rail_station_active ?
                        rail_station_placement_preview.valid : web_rail_depot_active ?
                            rail_depot_placement_preview.valid : (rail_track_count != 4U ||
                                (!rail_pending_start_snap && !rail_cursor_snap) || web_four_continuation) && (!rail_pending_start ||
                                ((construction_anarchy ?
                                    rail_path_has_constructible_segments(rail_current_path) :
                                    rail_current_path_valid) && web_rail_pair_contract_valid));
                    double web_rail_maximum_grade = 0.0;
                    double web_rail_estimated_track_cost = 0.0;
                    if (web_rail_track_active && rail_pending_start &&
                        web_rail_geometry_valid) {
                        const auto preflight_path = [&](std::span<const RailWorldPoint> path,
                            bool allow_automatic_bridge = true) {
                            if (path.size() < 2U) return false;
                            const auto heights=rail_alignment_heights(path);
                            for (std::size_t segment = 1U; segment < path.size(); ++segment) {
                                rail::RailTrackPlacementRequest request{
                                    path[segment - 1U].x, path[segment - 1U].y,
                                    path[segment].x, path[segment].y,
                                    rail_selected_elevation, allow_automatic_bridge,
                                    transport::network_maximum_average_grade,
                                    construction_anarchy};
                                if (!heights.empty()) {
                                    request.start_elevation=heights[segment-1];
                                    request.end_elevation=heights[segment];
                                    request.automatic_structure=true;
                                }
                                const auto checked = rail_network.validate_track(request,
                                    terrain_heightfield, &water_geography);
                                web_rail_maximum_grade = std::max(web_rail_maximum_grade,
                                    checked.maximum_grade);
                                web_rail_estimated_track_cost += checked.estimated_cost;
                                if (checked.success()) continue;
                                rail_current_path_reason =
                                    checked.status == rail::RailConstructionStatus::InvalidGrade ?
                                        "SlopeTooSteep" :
                                    checked.status == rail::RailConstructionStatus::InvalidWaterCrossing ?
                                        "InvalidWaterCrossing" : "InvalidLocation";
                                return false;
                            }
                            return true;
                        };
                        if (rail_track_count == 2U && rail_current_path_has_paired_path) {
                            std::vector<RailWorldPoint> preview_centre;
                            if (rail_current_path.size() == rail_current_paired_path.size()) {
                                for (std::size_t i = 0; i < rail_current_path.size(); ++i)
                                    preview_centre.push_back({(rail_current_path[i].x + rail_current_paired_path[i].x) * 0.5,
                                        (rail_current_path[i].y + rail_current_paired_path[i].y) * 0.5});
                            }
                            std::vector<rail::RailTrackPlacementRequest> preview_pair_requests;
                            web_rail_geometry_valid = rail_shared_pair_requests(preview_centre, preview_pair_requests,
                                rail_current_path, rail_current_paired_path);
                            for (const auto& request : preview_pair_requests) {
                                const auto checked = rail_network.validate_track(request, terrain_heightfield, &water_geography);
                                web_rail_maximum_grade = std::max(web_rail_maximum_grade, checked.maximum_grade);
                                web_rail_estimated_track_cost += checked.estimated_cost;
                            }
                        } else if ((rail_track_count == 2U || rail_track_count == 4U) && !rail_current_path_crossover) {
                            std::vector<rail::RailTrackPlacementRequest> pair_requests;
                            web_rail_geometry_valid = web_four_continuation ?
                                rail_four_track_continuation_requests(*web_four_continuation, pair_requests) :
                                rail_shared_pair_requests(rail_current_path, pair_requests, {}, {}, rail_track_count, merge_tapers[0], merge_tapers[1]);
                            if (rail_track_count == 4U && web_rail_geometry_valid &&
                                rail_four_track_connects_existing(pair_requests, web_four_continuation ? std::span<const rail::RailAllowedConnection>{web_four_continuation->allowed_connections} : std::span<const rail::RailAllowedConnection>{})) {
                                web_rail_geometry_valid = false;
                                rail_current_path_reason = "4線の接続は準備中";
                            }
                            for (const auto& request : pair_requests) {
                                const auto checked = rail_network.validate_track(request, terrain_heightfield, &water_geography);
                                web_rail_maximum_grade = std::max(web_rail_maximum_grade, checked.maximum_grade);
                                web_rail_estimated_track_cost += checked.estimated_cost;
                            }
                        } else {
                            web_rail_geometry_valid = preflight_path(rail_current_path);
                        }
                    }
                    const auto web_rail_phase = web_rail_station_active || web_rail_depot_active ?
                        "Place" : !rail_pending_start ? "Start" :
                            rail_curve_mode && !rail_pending_control ? "Control" : "End";
                    const auto web_rail_kind = web_rail_station_active ? "Station" :
                        web_rail_depot_active ? "Depot" : "Track";
                    const auto web_rail_elevation = rail_selected_elevation;
                    const bool web_double_track = rail_track_count >= 2U;
                    const double web_rail_distance = rail_pending_start ?
                        rail_path_length(rail_current_path) : 0.0;
                    const double web_rail_track_multiplier = web_double_track &&
                        !rail_current_path_crossover ? static_cast<double>(rail_track_count) : 1.0;
                    const double web_rail_cost_distance = rail_current_path_has_paired_path ?
                        web_rail_distance + rail_path_length(rail_current_paired_path) :
                        web_rail_distance * web_rail_track_multiplier;
                    const double web_rail_cost = scaled_construction_cost(web_rail_station_active ?
                        rail_station_cost_for_layout(rail_station_layout_for_control(
                            player_ui.active_option), app::station_platform_length(
                                rail_station_layout_for_control(player_ui.active_option), rail_station_platform_cars)) : web_rail_depot_active ?
                            rail_depot_construction_cost : web_rail_estimated_track_cost > 0.0 ?
                                web_rail_estimated_track_cost : web_rail_cost_distance *
                                    rail::rail_track_construction_cost_per_metre(web_rail_elevation));
                    const bool web_rail_affordable = web_rail_cost <=
                        visual_finance.available_construction_cash() + 1.0e-6;
                    const bool web_rail_construction_valid = web_rail_geometry_valid &&
                        web_rail_affordable;
                    const std::string_view web_rail_reason = web_rail_station_active ?
                        (!rail_station_placement_preview.valid ?
                            rail_station_placement_preview.reason : !web_rail_affordable ?
                                std::string_view{"InsufficientFunds"} :
                                rail_station_placement_preview.reason) : web_rail_depot_active ?
                            (!rail_depot_placement_preview.valid ?
                                rail_depot_placement_preview.reason : !web_rail_affordable ?
                                    std::string_view{"InsufficientFunds"} :
                                    rail_depot_placement_preview.reason) : !web_rail_geometry_valid ?
                                (rail_track_count == 4U && (rail_pending_start_snap || rail_cursor_snap) && !web_four_continuation ? std::string_view{"4線の接続は準備中"} : rail_current_path_reason) : !web_rail_affordable ?
                                    std::string_view{"InsufficientFunds"} : rail_pending_start ?
                                (construction_anarchy && web_rail_construction_valid ?
                                    std::string_view{"Anarchy"} : rail_current_path_reason) :
                                std::string_view{"Ready"};
                    const bool web_utility_line_active = utility_line_active;
                    const auto rail_snap_label = [](const std::optional<rail::RailSnapTarget>& target)
                        -> std::string_view {
                        if (!target) return "";
                        switch (target->kind) {
                        case rail::RailSnapKind::StationPort: return "駅番線";
                        case rail::RailSnapKind::DepotPort: return "車庫接続口";
                        case rail::RailSnapKind::EdgePoint: return "線路途中";
                        case rail::RailSnapKind::StationStop: return "停車ポイント";
                        case rail::RailSnapKind::Node: return "線路端";
                        case rail::RailSnapKind::None: break;
                        }
                        return "";
                    };
                    const auto* web_rail_draft = rail_line_builder.draft();
                    const auto web_rail_stop_count = web_rail_draft != nullptr ?
                        web_rail_draft->stops.size() : 0U;
                    const bool web_rail_track_ready = std::any_of(rail_network.edges().begin(),
                        rail_network.edges().end(), [](const rail::RailEdge& edge) {
                            return edge.enabled && !edge.station_internal;
                        });
                    bool web_rail_depot_ready = false;
                    for (const auto& depot : rail_network.depots()) {
                        if (!depot.enabled || !rail_network.depot_has_physical_connection(depot.id)) continue;
                        std::uint32_t used = 0U;
                        for (const auto& service : rail_network.services()) {
                            if (service.depot_id == depot.id) used += service.assigned_trainsets;
                        }
                        if (used < depot.trainset_capacity) {
                            web_rail_depot_ready = true;
                            break;
                        }
                    }
                    double web_rail_draft_length = 0.0;
                    if (web_rail_draft != nullptr) {
                        for (const auto& leg : web_rail_draft->legs) {
                            for (const auto edge_id : leg.route_edges) {
                                const auto edge = std::find_if(rail_network.edges().begin(),
                                    rail_network.edges().end(), [edge_id](const auto& value) {
                                        return value.id == edge_id;
                                    });
                                if (edge != rail_network.edges().end()) web_rail_draft_length += edge->length;
                            }
                        }
                    }
                    std::ostringstream web_rail_stops_json;
                    web_rail_stops_json << '[';
                    if (web_rail_draft != nullptr) {
                        for (std::size_t index = 0U; index < web_rail_draft->stops.size(); ++index) {
                            const auto& stop = web_rail_draft->stops[index];
                            if (index != 0U) web_rail_stops_json << ',';
                            const auto station = std::find_if(rail_network.stations().begin(),
                                rail_network.stations().end(), [&stop](const auto& value) {
                                    return value.id == stop.station_id;
                                });
                            web_rail_stops_json << "{\"stationId\":" << stop.station_id
                                << ",\"stationName\":\"" << json_escape(station != rail_network.stations().end() ?
                                    std::string_view{station->name} : std::string_view{"Unknown station"}) << "\""
                                << ",\"trackIndex\":" << stop.track_index
                                << ",\"stopNodeId\":" << stop.stop_node_id << '}';
                        }
                    }
                    web_rail_stops_json << ']';
                    ui::InspectionModel web_inspection{};
                    std::string web_inspection_info_view;
                    std::string web_inspection_display_name;
                    std::string web_inspection_address;
                    if (selection_overlay_enabled &&
                        world_selection.validate(parcel_buildings, road_source,
                            rail_network)) {
                        const auto selection = world_selection.current();
                        if (selection.kind == ui::SelectionKind::Road) {
                            if (const auto* segment = road_source.find_segment(selection.id)) {
                                double length = 0.0;
                                const auto* from = road_source.find_node(segment->from_node);
                                const auto* to = road_source.find_node(segment->to_node);
                                if (from != nullptr && to != nullptr)
                                    length = transport::polyline_length(
                                        transport::segment_centerline(*segment,
                                            from->position, to->position));
                                const auto stats = routing.segment_statistics(selection.id);
                                web_inspection = ui::inspect_road(*segment, length,
                                    stats.combined_flow, 0.0, stats.combined_vc);
                                web_inspection_display_name = ui::display_road_name(
                                    *segment, road_source);
                                web_inspection_info_view = "DataTransportation";
                            }
                        } else if (selection.kind == ui::SelectionKind::Building) {
                            if (const auto* entity = std::as_const(parcel_buildings).find(
                                    building::BuildingReference{selection.id,
                                        selection.generation})) {
                                const auto* parcel = std::as_const(parcel_buildings).find(entity->parcel);
                                const auto* environment = parcel != nullptr &&
                                        parcel->chunk_index < parcel_development_inputs.size() ?
                                    &parcel_development_inputs[parcel->chunk_index] : nullptr;
                                web_inspection = ui::inspect_building(*entity, parcel,
                                    environment, parcel ? parcel_buildings.road_utility_access(parcel->road_id) : 7,
                                    inspection_utility_rates(parcel,environment), shipping_settings.language);
                                const auto district = parcel != nullptr ?
                                    ui::display_district_name(parcel->footprint.center_x,
                                        parcel->footprint.center_z, parcel->municipality) :
                                    std::string{"中央"};
                                const auto* identity_binding = parcel_buildings.asset_binding(entity->id);
                                const auto identity_presentation = parcel ? graphics::resolve_presentation_binding(growable_building_catalog, *entity, *parcel, identity_binding, graphics::generated_buildings_only()) : std::nullopt;
                                identity_binding = identity_presentation ? &*identity_presentation : nullptr;
                                const auto* identity_document = identity_binding ?
                                    growable_building_catalog.resolve(identity_binding->revision) : nullptr;
                                std::optional<assets::ResolvedAssetAppearance> identity_appearance;
                                if(identity_document && !identity_document->appearances.empty()) {
                                    identity_appearance=assets::resolve_asset_appearance(*identity_document,
                                        entity->variation_seed!=0U?entity->variation_seed:entity->id);
                                    identity_document=&identity_appearance->document;
                                }
                                web_inspection_display_name = ui::display_building_name(
                                    *entity, district, identity_document);
                                if (const auto name = parcel_buildings.custom_name(
                                        {entity->id, entity->generation}); !name.empty())
                                    web_inspection_display_name = name;
                                const auto* fronting_road = parcel != nullptr ?
                                    road_source.find_segment(parcel->road_id) : nullptr;
                                const auto road_name = fronting_road != nullptr ?
                                    ui::display_road_name(*fronting_road, road_source) :
                                    std::string{"名称未設定道路"};
                                const auto street_number = 1U + static_cast<unsigned int>(
                                    (entity->variation_seed != 0U ?
                                        entity->variation_seed : entity->id) % 99U);
                                web_inspection_address = std::format("{} {}{}番地",
                                    district, road_name, street_number);
                                const auto age_months = static_cast<std::uint64_t>(
                                    static_cast<long double>(entity->age_ticks) *
                                    static_cast<long double>(
                                        parcel_buildings.config().update_period) /
                                    static_cast<long double>(
                                        game::realtime_ticks_per_city_month));
                                const auto age_row = std::find_if(
                                    web_inspection.rows.begin(),
                                    web_inspection.rows.end(), [](const auto& row) {
                                        return row.label == "Age";
                                    });
                                if (age_row != web_inspection.rows.end())
                                    age_row->value = age_months == 0U ?
                                        "Under 1 month" : std::format("{} month{}",
                                            age_months, age_months == 1U ? "" : "s");
                                web_inspection_info_view = "DataDevelopment";
                            }
                        } else if (selection.kind == ui::SelectionKind::Parcel) {
                            if (const auto* parcel = std::as_const(parcel_buildings).find(
                                    building::ParcelReference{selection.id,
                                        selection.generation})) {
                                web_inspection = ui::inspect_parcel(*parcel);
                                const auto district = ui::display_district_name(
                                    parcel->footprint.center_x, parcel->footprint.center_z,
                                    parcel->municipality);
                                web_inspection_display_name = std::format("{} {}街区",
                                    district, 1U + static_cast<unsigned int>(
                                        parcel->id % 24U));
                                if (const auto* fronting_road = road_source.find_segment(
                                        parcel->road_id))
                                    web_inspection_address = ui::display_road_name(
                                        *fronting_road, road_source);
                                web_inspection_info_view = "DataDevelopment";
                            }
                        } else if (selection.kind == ui::SelectionKind::Station) {
                            const auto station = std::find_if(rail_network.stations().begin(),
                                rail_network.stations().end(), [&](const auto& value) {
                                    return value.id == selection.id;
                                });
                            if (station != rail_network.stations().end()) {
                                const auto& demand = rail_network.demand().stations;
                                const auto entry = std::find_if(demand.begin(), demand.end(), [&](const auto& item) { return item.id == station->id; });
                                web_inspection = ui::inspect_station(*station,
                                    rail_network.services(), entry != demand.end() ? &*entry : nullptr);
                                append_station_pedestrian_inspection(web_inspection, *station, rail_render_lod);
                                web_inspection_info_view = "DataRail";
                            }
                        } else if (selection.kind == ui::SelectionKind::Depot) {
                            const auto depot = std::find_if(rail_network.depots().begin(),
                                rail_network.depots().end(), [&](const auto& value) {
                                    return value.id == selection.id;
                                });
                            if (depot != rail_network.depots().end()) {
                                web_inspection = ui::inspect_depot(*depot,
                                    rail_network.services());
                                web_inspection_info_view = "DataRail";
                            }
                        } else if (selection.kind == ui::SelectionKind::Civic) {
                            if (const auto* facility = visual_civic.find_facility(selection.id)) {
                                web_inspection.selection = selection;
                                web_inspection.title = "Civic Facility " +
                                    std::to_string(facility->id);
                                web_inspection.subtitle = facility->service ==
                                        civic::CivicServiceType::Fire ? "Fire" :
                                    facility->service == civic::CivicServiceType::Police ?
                                        "Police" : facility->service ==
                                            civic::CivicServiceType::Healthcare ?
                                                "Healthcare" : "Education";
                                web_inspection.rows.push_back({"Capacity",
                                    ui::format_compact_number(facility->capacity)});
                                web_inspection.rows.push_back({"Enabled",
                                    facility->enabled ? "Yes" : "No"});
                                const auto& summary = visual_civic.services()[
                                    static_cast<std::size_t>(facility->service)];
                                web_inspection.rows.push_back({"Delivered / unmet",
                                    ui::format_compact_number(summary.total_delivered) +
                                        " / " + ui::format_compact_number(
                                            summary.total_unmet)});
                                web_inspection.rows.push_back({"Coverage",
                                    ui::format_precise_number(
                                        summary.mean_coverage_ratio * 100.0, 1U) + "%"});
                                web_inspection.valid = true;
                                web_inspection_info_view = "DataCivic";
                            }
                        } else if (selection.kind == ui::SelectionKind::Utility) {
                            web_inspection.selection = selection;
                            const auto facility = std::find_if(
                                utility_facility_placements.begin(),
                                utility_facility_placements.end(),
                                [&](const auto& candidate) {
                                    return candidate.id == selection.id &&
                                        selection.generation ==
                                            static_cast<std::uint32_t>(candidate.kind) + 1U;
                                });
                            const auto facility_type_name = [](ui::UtilityFacilityKind kind)
                                -> std::string_view {
                                switch (kind) {
                                case ui::UtilityFacilityKind::WaterTowerSmall: return "Small Water Tower";
                                case ui::UtilityFacilityKind::WaterTowerMedium: return "Medium Water Tower";
                                case ui::UtilityFacilityKind::WaterTowerLarge: return "Large Water Tower";
                                case ui::UtilityFacilityKind::SewagePlantCompact: return "Compact Sewage Treatment Plant";
                                case ui::UtilityFacilityKind::WaterPlant:
                                    return "Water Plant";
                                case ui::UtilityFacilityKind::SewagePlant:
                                    return "Sewage Treatment Plant";
                                case ui::UtilityFacilityKind::OilPowerPlant:
                                    return "Oil Power Plant";
                                case ui::UtilityFacilityKind::NuclearPowerPlant:
                                    return "Nuclear Power Plant";
                                case ui::UtilityFacilityKind::Landfill:
                                    return "Waste Collection Yard";
                                case ui::UtilityFacilityKind::RecyclingCenter: return "Recycling Center";
                                case ui::UtilityFacilityKind::WasteIncinerator:
                                    return "Waste Incinerator";
                                case ui::UtilityFacilityKind::PocketPark:
                                    return "Pocket Park";
                                case ui::UtilityFacilityKind::StationPlaza:
                                    return "Station Plaza";
                                case ui::UtilityFacilityKind::DistrictPark:
                                    return "District Park";
                                case ui::UtilityFacilityKind::DisasterPark:
                                    return "Disaster Park";
                                case ui::UtilityFacilityKind::MegaSolar:
                                    return "Mega Solar Farm";
                                case ui::UtilityFacilityKind::WindTurbine:
                                    return "Wind Turbine";
                                case ui::UtilityFacilityKind::LargeWindTurbine:
                                    return "Large Wind Turbine";
                                case ui::UtilityFacilityKind::RadioMast: return "Radio Mast";
                                case ui::UtilityFacilityKind::TelecomTower: return "Telecom Tower";
                                case ui::UtilityFacilityKind::ServerFarm: return "Server Farm";
                                case ui::UtilityFacilityKind::WaterIntakePump: return "Water Intake Pump";
                                case ui::UtilityFacilityKind::WellPump: return "Well Pump";
                                case ui::UtilityFacilityKind::SewageOutfall: return "Sewage Outfall";
                                case ui::UtilityFacilityKind::SewageLiftStation: return "Sewage Lift Station";
                                }
                                return "Utility Facility";
                            };
                            web_inspection.title = facility ==
                                    utility_facility_placements.end() ?
                                "Utility Node " + std::to_string(selection.id) :
                                std::string(facility_type_name(facility->kind)) + " " +
                                    std::to_string(selection.id);
                            web_inspection.subtitle = facility ==
                                    utility_facility_placements.end() ? "Water network node" :
                                std::string(facility_type_name(facility->kind));
                            if (facility == utility_facility_placements.end()) {
                                web_inspection.rows.push_back({"Water service",
                                    ui::format_compact_number(water_network.metrics().delivered) +
                                        " / " + ui::format_compact_number(
                                            water_network.metrics().total_demand)});
                                web_inspection.rows.push_back({"Sewage treatment",
                                    ui::format_compact_number(sewage_network.metrics().treated) +
                                        " / " + ui::format_compact_number(
                                            sewage_network.metrics().generated)});
                                web_inspection.rows.push_back({"Power service",
                                    ui::format_compact_number(power_network.metrics().delivered) +
                                        " / " + ui::format_compact_number(
                                            power_network.metrics().total_demand)});
                            } else {
                                const auto spec = utility_facility_gameplay_spec(facility->kind);
                                web_inspection.rows.push_back({"Monthly upkeep",
                                    ui::format_money(spec.upkeep * (facility->kind==ui::UtilityFacilityKind::WaterPlant?water_network.metrics().treatment_cost_multiplier:1.0) *
                                        game_session.difficulty_config().maintenance_cost_multiplier)});
                                switch (facility->kind) {
                                case ui::UtilityFacilityKind::WaterTowerSmall:
                                case ui::UtilityFacilityKind::WaterTowerMedium:
                                case ui::UtilityFacilityKind::WaterTowerLarge:
                                    web_inspection.rows.push_back({"Function", "Water distribution junction"});
                                    break;
                                case ui::UtilityFacilityKind::WaterIntakePump:
                                case ui::UtilityFacilityKind::WellPump:
                                    for(const auto& source:water_network.sources()) if(source.node==facility->id) {
                                        web_inspection.rows.push_back({"Intake capacity",ui::format_compact_number(source.capacity)});
                                        web_inspection.rows.push_back({"Raw water quality",ui::format_precise_number(source.quality*100,1U)+"%"});
                                        web_inspection.rows.push_back({"Intake status",source.active?"Online":"Stopped: pollution or site"});
                                    }
                                    break;
                                case ui::UtilityFacilityKind::WaterPlant:
                                    web_inspection.rows.push_back({"Water capacity",
                                        ui::format_compact_number(spec.capacity)});
                                    web_inspection.rows.push_back({"Network delivery",
                                        ui::format_compact_number(water_network.metrics().delivered) +
                                            " / " + ui::format_compact_number(
                                                water_network.metrics().total_demand)});
                                    break;
                                case ui::UtilityFacilityKind::SewageOutfall:
                                case ui::UtilityFacilityKind::SewageLiftStation:
                                case ui::UtilityFacilityKind::SewagePlant:
                                case ui::UtilityFacilityKind::SewagePlantCompact:
                                    web_inspection.rows.push_back({"Treatment capacity",
                                        ui::format_compact_number(spec.capacity)});
                                    web_inspection.rows.push_back({"Network treatment",
                                        ui::format_compact_number(sewage_network.metrics().treated) +
                                            " / " + ui::format_compact_number(
                                                sewage_network.metrics().generated)});
                                    break;
                                case ui::UtilityFacilityKind::NuclearPowerPlant:
                                    for (const auto& reactor : power_network.generators()) if (reactor.node == facility->id) {
                                        web_inspection.rows.push_back({"Reactor status", disasters.power_repair_blocked(reactor.id) ?
                                            "Fallout active: repair and demolition blocked" : reactor.failed ? "Failed: repair required" :
                                            reactor.enabled ? "Online" : "Offline"});
                                        web_inspection.rows.push_back({"Reactor health",
                                            ui::format_precise_number(reactor.condition * 100.0, 1U) + "%"});
                                    }
                                    [[fallthrough]];
                                case ui::UtilityFacilityKind::OilPowerPlant:
                                case ui::UtilityFacilityKind::MegaSolar:
                                case ui::UtilityFacilityKind::WindTurbine:
                                case ui::UtilityFacilityKind::LargeWindTurbine:
                                    web_inspection.rows.push_back({"Power capacity",
                                        ui::format_compact_number(spec.capacity)});
                                    web_inspection.rows.push_back({"Network delivery",
                                        ui::format_compact_number(power_network.metrics().delivered) +
                                            " / " + ui::format_compact_number(
                                                power_network.metrics().total_demand)});
                                    break;
                                case ui::UtilityFacilityKind::Landfill:
                                    web_inspection.rows.push_back({"Waste capacity",
                                        ui::format_compact_number(spec.capacity) + " residents"});
                                    web_inspection.rows.push_back({"Local effect",
                                        "Civic quality -20% within 220 m"});
                                    break;
                                case ui::UtilityFacilityKind::RecyclingCenter:
                                    web_inspection.rows.push_back({"Waste capacity", ui::format_compact_number(spec.capacity) + " residents"});
                                    break;
                                case ui::UtilityFacilityKind::WasteIncinerator:
                                    web_inspection.rows.push_back({"Waste capacity",
                                        ui::format_compact_number(spec.capacity) + " residents"});
                                    web_inspection.rows.push_back({"Energy recovery", "100 power"});
                                    web_inspection.rows.push_back({"Local effect",
                                        "Civic quality -8% within 140 m"});
                                    break;
                                case ui::UtilityFacilityKind::RadioMast:
                                case ui::UtilityFacilityKind::TelecomTower:
                                case ui::UtilityFacilityKind::ServerFarm:
                                    web_inspection.rows.push_back({"Network bandwidth",ui::format_compact_number(spec.capacity)});
                                    web_inspection.rows.push_back({"City network service",ui::format_precise_number(city_systems->telecom.average_service*100.0,1U)+"%"});
                                    break;
                                case ui::UtilityFacilityKind::PocketPark:
                                case ui::UtilityFacilityKind::DistrictPark:
                                case ui::UtilityFacilityKind::DisasterPark: {
                                    const auto amenity = ui::park_amenity(facility->kind);
                                    web_inspection.rows.push_back({"Local effect",
                                        std::format("Civic quality +{:.0f}% within {:.0f} m",
                                            amenity.civic_quality*100, amenity.radius)});
                                    break;
                                }
                                case ui::UtilityFacilityKind::StationPlaza:
                                    web_inspection.rows.push_back({"Passenger access",
                                        "+12% within 120 m"});
                                    web_inspection.rows.push_back({"Customer / office access",
                                        "+8% within 120 m"});
                                    break;
                                }
                            }
                            web_inspection.valid = true;
                            web_inspection_info_view =
                                facility == utility_facility_placements.end() ||
                                    water::water_facility(facility->kind) ?
                                        "DataWater" : water::sewage_facility(facility->kind) ?
                                                "DataSewage" : ui::park_amenity(facility->kind).radius > 0.0 ?
                                                        "DataCivic" : facility->kind ==
                                                            ui::UtilityFacilityKind::StationPlaza ?
                                                                "DataTransportation" : facility->kind ==
                                                                    ui::UtilityFacilityKind::Landfill ?
                                                                        "DataUtilities" : "DataPower";
                        } else if (selection.kind == ui::SelectionKind::Vehicle || selection.kind == ui::SelectionKind::Pedestrian) {
                            web_inspection.selection=selection;
                            const bool vehicle=selection.kind==ui::SelectionKind::Vehicle;
                            web_inspection.title=vehicle?"走行車両":"街を歩く人";
                            web_inspection.subtitle=vehicle?"道路交通の代表車両":"歩行交通の代表者";
                            const auto actor_hit=selection.generation==0U ? entity_pick_index.actor(selection.id) : std::nullopt;
                            const auto* found_actor=actor_hit ? actor_hit->actor : nullptr;
                            const auto& people_index=selection.generation==3U ? station_ambient_pick_index :
                                selection.generation==4U ? parcel_person_pick_index : station_pedestrian_pick_index;
                            const auto* person=!vehicle && selection.generation!=0U ?
                                people_index.find(selection.id,selection.generation) : nullptr;
                            const auto* parked=vehicle && selection.generation!=0U ?
                                (selection.generation==1U ? landscape_vehicle_pick_index : parcel_vehicle_pick_index).
                                    find(selection.id,selection.generation) : nullptr;
                            if(vehicle && selection.generation==5U) {
                                for(const auto& v:regional_transport.vehicles(regional_transport_height))if(v.id==selection.id) {
                                    web_inspection.title=v.kind==transport::RegionalTransportKind::BusStop?"路線バス":
                                        v.kind==transport::RegionalTransportKind::CargoPort?"コンテナ船":
                                        transport::regional_is_seaport(v.kind)?"連絡船":"地域航空機";
                                    web_inspection.subtitle="公共交通";
                                    for(const auto& l:regional_transport.state().lines)if(l.id==v.service_id)web_inspection.subtitle=l.name;
                                    if(const auto* f=regional_transport.facility(v.service_id))web_inspection.subtitle=f->name;
                                    web_inspection.rows.push_back({"移動速度",ui::format_precise_number(v.speed_kmh,1U)+" km/h"});
                                    web_inspection.rows.push_back({"乗客",ui::format_precise_number(v.passengers,0U)+" 人"});
                                    web_inspection_display_name=web_inspection.title;web_inspection.valid=true;break;
                                }
                            } else if(parked) {
                                web_inspection.title="駐車車両";web_inspection.subtitle="駐車中";
                                web_inspection.rows.push_back({"移動速度","0 km/h"});
                                web_inspection.rows.push_back({"移動状態","駐車中"});
                                web_inspection_display_name=web_inspection.title;
                                web_inspection_address=ui::display_district_name(parked->position[0],parked->position[2],1);
                                web_inspection.valid=true;
                            } else if(person) {
                                web_inspection.title=selection.generation==2U ? "お店を訪れる人" :
                                    selection.generation==4U ? "街を歩く人" : "駅を利用する人";
                                web_inspection.subtitle="歩行者";
                                const rail::StationPedestrianAgent* agent=nullptr;
                                if(selection.generation==1U) {
                                    for(const auto& candidate:station_pedestrians.agents())
                                        if(candidate.id==selection.id) {agent=&candidate;break;}
                                } else if(selection.generation==2U) {
                                    for(const auto& visit:storefront_pedestrians.visits())
                                        if(visit.active && visit.pose.id==selection.id) {agent=&visit.pose;break;}
                                }
                                if(agent) {
                                    web_inspection.rows.push_back({"移動速度",ui::format_precise_number(agent->walking_speed*3.6,1U)+" km/h"});
                                    web_inspection.rows.push_back({"移動状態",agent->walking_speed<.025 ? "待機中" : "移動中"});
                                    if(selection.generation==1U) {
                                        const auto station=std::find_if(rail_network.stations().begin(),rail_network.stations().end(),
                                            [&](const auto& value){return value.id==agent->station_id;});
                                        if(station!=rail_network.stations().end()) web_inspection.rows.push_back({"駅",station->name});
                                    }
                                }
                                web_inspection_display_name=web_inspection.title;
                                web_inspection_address=ui::display_district_name(person->position[0],person->position[2],1);
                                web_inspection.valid=true;
                            } else if(found_actor) {
                                const auto road_name=[&](transport::RoadSegmentId id) {
                                    const auto* road=road_source.find_segment(id);
                                    return road?ui::display_road_name(*road,road_source):std::string{"不明"};
                                };
                                web_inspection.rows.push_back({"現在地",road_name(found_actor->current_segment)});
                                web_inspection.rows.push_back({"出発地",road_name(found_actor->origin_segment)});
                                web_inspection.rows.push_back({"目的地",road_name(found_actor->destination_segment)});
                                web_inspection.rows.push_back({"移動速度",ui::format_precise_number(found_actor->speed_kmh,1U)+" km/h"});
                                web_inspection.rows.push_back({"移動状態",found_actor->speed_kmh<.5?"待機中":"移動中"});
                                web_inspection_display_name=web_inspection.title;
                                web_inspection_address=ui::display_district_name(found_actor->position[0],found_actor->position[2],1);
                                web_inspection.valid=true;
                            } else {
                                web_inspection.rows.push_back({"移動状態","表示範囲の外へ移動しました"});
                                web_inspection.valid=true;
                            }
                            web_inspection_info_view="DataTransportation";
                        } else if (selection.kind == ui::SelectionKind::Tree && selection.generation==0U && selected_tree &&
                            selected_tree->tree.stable_id == selection.id) {
                            web_inspection.selection=selection;
                            web_inspection.title="樹木";
                            web_inspection.subtitle=graphics::forest_species[selected_tree->variant].name;
                            web_inspection.rows.push_back({"種類",graphics::forest_species[selected_tree->variant].name});
                            web_inspection.rows.push_back({"標高",ui::format_precise_number(selected_tree->tree.position[1],1U)+" m"});
                            web_inspection_display_name=web_inspection.title;
                            web_inspection_address=ui::display_district_name(selected_tree->tree.position[0],selected_tree->tree.position[2],1);
                            web_inspection.valid=true;
                        } else if (selection.kind == ui::SelectionKind::Tree && selection.generation!=0U) {
                            const auto& index=selection.generation==1U ? landscape_tree_pick_index :
                                selection.generation==2U ? placed_tree_pick_index : parcel_tree_pick_index;
                            if(const auto* tree=index.find(selection.id,selection.generation)) {
                                web_inspection.selection=selection;
                                web_inspection.title="樹木";
                                web_inspection.subtitle=selection.generation==2U ? "植えられた木" : "街の緑";
                                web_inspection.rows.push_back({"標高",ui::format_precise_number(tree->position[1],1U)+" m"});
                                web_inspection_display_name=web_inspection.title;
                                web_inspection_address=ui::display_district_name(tree->position[0],tree->position[2],1);
                                web_inspection.valid=true;
                            }
                        } else if (selection.kind == ui::SelectionKind::Municipality) {
                            web_inspection.selection = selection;
                            const auto* town = selection.id <= std::numeric_limits<regional::MunicipalityId>::max() ?
                                city_systems->regional.find_municipality(static_cast<regional::MunicipalityId>(selection.id)) : nullptr;
                            web_inspection.title = town ? std::string(town->name.data()) :
                                "Municipality " + std::to_string(selection.id);
                            web_inspection.subtitle = town && town->id == default_municipality() ?
                                "Municipality · unpainted land" : "Municipality";
                            if (town) {
                                const auto people = std::find_if(city_systems->municipality_population.begin(),
                                    city_systems->municipality_population.end(),
                                    [&](const auto& value) { return value.first == town->id; });
                                web_inspection.rows.push_back({"Population", ui::format_compact_number(
                                    people != city_systems->municipality_population.end() ? people->second : 0.0)});
                                const auto cell_area = city_systems->territory.cell_size() * city_systems->territory.cell_size();
                                if (town->id != default_municipality())
                                    web_inspection.rows.push_back({"Painted area", ui::format_precise_number(
                                        static_cast<double>(city_systems->territory.cell_count(town->id)) * cell_area / 1'000'000.0, 2U) + " km²"});
                                web_inspection.rows.push_back({"Property tax", ui::format_precise_number(town->property_tax_rate * 100.0, 2U) + "%"});
                                web_inspection.rows.push_back({"Income tax", ui::format_precise_number(town->income_tax_rate * 100.0, 2U) + "%"});
                                web_inspection.rows.push_back({"Sales tax", ui::format_precise_number(town->sales_tax_rate * 100.0, 2U) + "%"});
                                if (const auto* diagnostics = city_systems->regional.find_diagnostics(town->id))
                                    web_inspection.rows.push_back({"Estimated balance", ui::format_money(diagnostics->fiscal_balance)});
                            }
                            const auto aggregates = parcel_buildings.municipality_aggregates();
                            const auto aggregate = std::find_if(aggregates.begin(),
                                aggregates.end(), [&](const auto& value) {
                                    return value.municipality == selection.id;
                                });
                            if (aggregate != aggregates.end()) {
                                web_inspection.rows.push_back({"Buildings",
                                    ui::format_compact_number(static_cast<double>(
                                        aggregate->building_count))});
                                web_inspection.rows.push_back({"Vacancy",
                                    ui::format_precise_number(
                                        aggregate->vacancy * 100.0, 1U) + "%"});
                                web_inspection.rows.push_back({"Development activity",
                                    ui::format_precise_number(
                                        aggregate->development_activity * 100.0, 1U) + "%"});
                            }
                            web_inspection.valid = true;
                            web_inspection_info_view = "DataEconomy";
                        }
                    }
                    std::ostringstream web_development_json;
                    const auto web_inspection_kind = [&]() -> std::string_view {
                        switch (web_inspection.selection.kind) {
                        case ui::SelectionKind::Building: return "building";
                        case ui::SelectionKind::Parcel: return "parcel";
                        case ui::SelectionKind::Road: return "road";
                        case ui::SelectionKind::RailTrack: return "rail-track";
                        case ui::SelectionKind::Station: return "station";
                        case ui::SelectionKind::Depot: return "depot";
                        case ui::SelectionKind::Service: return "service";
                        case ui::SelectionKind::Utility: return "utility";
                        case ui::SelectionKind::Civic: return "civic";
                        case ui::SelectionKind::Municipality: return "municipality";
                        case ui::SelectionKind::Vehicle: return "vehicle";
                        case ui::SelectionKind::Pedestrian: return "pedestrian";
                        case ui::SelectionKind::Tree: return "tree";
                        case ui::SelectionKind::None: return "none";
                        }
                        return "none";
                    }();
                    if(selection_diagnostics && selection_diagnostics_snapshot_revision!=world_selection.revision()) {
                        selection_diagnostics_snapshot_revision=world_selection.revision();
                        core::log_format(core::LogLevel::Info,
                            "Selection diagnostic snapshot: selected={} id={} generation={} inspection={} inspection_id={} valid={} tool={} overlay={}",
                            static_cast<unsigned>(world_selection.current().kind),world_selection.current().id,world_selection.current().generation,
                            web_inspection_kind,web_inspection.selection.id,web_inspection.valid,static_cast<unsigned>(player_ui.tool),selection_overlay_enabled);
                    }
                    const auto& parcel_metrics = parcel_buildings.metrics();
                    const auto minimum_service = [](const auto& services, auto projection) {
                        if (services.empty()) return 0.0;
                        double result = 1.0;
                        for (const auto& service : services)
                            result = std::min(result, std::clamp(projection(service), 0.0, 1.0));
                        return result;
                    };
                    const auto development_power_service = minimum_service(power_loop.services(),
                        [](const auto& service) { return service.service_ratio; });
                    const auto development_water_service = minimum_service(utility_loop.services(),
                        [](const auto& service) { return service.water_service_reliability; });
                    const auto development_sewage_service = minimum_service(utility_loop.services(),
                        [](const auto& service) { return service.sewage_service_reliability; });
                    const double web_infrastructure_shortage = 1.0 - std::min({
                        development_power_service, development_water_service,
                        development_sewage_service});
                    static std::array<std::size_t, 4> web_zoned_parcels{};
                    static std::optional<std::uint64_t> web_zoned_revision;
                    static std::uint64_t web_zoned_session_revision=0;
                    const auto web_spatial_revision=parcel_buildings.spatial_revision();
                    if (!web_spatial_revision || web_zoned_revision!=web_spatial_revision || web_zoned_session_revision!=news_session_revision) {
                        web_zoned_parcels.fill(0);
                        for (const auto& parcel : parcel_buildings.parcels()) {
                            if (parcel.development_state == building::ParcelDevelopmentState::Demolished) continue;
                            switch (parcel.land_use) {
                            case building::BuildingUse::Residential: ++web_zoned_parcels[0]; break;
                            case building::BuildingUse::Commercial: ++web_zoned_parcels[1]; break;
                            case building::BuildingUse::Industrial: ++web_zoned_parcels[2]; break;
                            case building::BuildingUse::Office: ++web_zoned_parcels[3]; break;
                            case building::BuildingUse::Mixed:
                                ++web_zoned_parcels[0]; ++web_zoned_parcels[1]; break;
                            default: break;
                            }
                        }
                        web_zoned_revision=web_spatial_revision;
                        web_zoned_session_revision=news_session_revision;
                    }
                    double web_zoning_mismatch = 0.0;
                    for (std::size_t index = 0; index < web_zoned_parcels.size(); ++index) {
                        if (web_zoned_parcels[index] == 0U)
                            web_zoning_mismatch = std::max(web_zoning_mismatch, city_demand[index]);
                    }
                    web_development_json << "{\"zoneCells\":" << zoned_parcel_metrics.zoning_cells
                        << ",\"frontageCells\":" << zoned_parcel_metrics.frontage_cells
                        << ",\"formedParcels\":" << zoned_parcel_metrics.formed_parcels
                        << ",\"parcels\":" << parcel_metrics.parcel_count
                        << ",\"buildings\":" << parcel_metrics.building_count
                        << ",\"underConstruction\":" << parcel_metrics.buildings_under_construction
                        << ",\"developmentAttempts\":" << parcel_metrics.development_attempts
                        << ",\"population\":" << utility_world.total_population()
                        << ",\"powerService\":" << development_power_service
                        << ",\"waterService\":" << development_water_service
                        << ",\"sewageService\":" << development_sewage_service
                        << ",\"constructionStarts\":" << parcel_metrics.construction_starts
                        << ",\"constructionCompletions\":" << parcel_metrics.construction_completions
                        << ",\"authoredBuildings\":" << authored_building_metrics.authored_buildings
                        << ",\"constructionProxies\":" << authored_building_metrics.construction_proxies
                        << ",\"missingRevisions\":" << authored_building_metrics.missing_revisions
                        << ",\"developmentThreshold\":" << parcel_buildings.config().development_threshold
                        << ",\"pressureByUse\":[" << current_development_pressure_by_use[0] << ','
                        << current_development_pressure_by_use[1] << ','
                        << current_development_pressure_by_use[2] << ','
                        << current_development_pressure_by_use[3] << ']'
                        << ",\"vacancyByUse\":[" << current_development_vacancy_by_use[0] << ','
                        << current_development_vacancy_by_use[1] << ','
                        << current_development_vacancy_by_use[2] << ','
                        << current_development_vacancy_by_use[3] << ']'
                        << ",\"rejectionsByUse\":[";
                    for (std::size_t use = 0U; use < current_development_rejections_by_use.size(); ++use) {
                        if (use != 0U) web_development_json << ',';
                        web_development_json << '[';
                        for (std::size_t reason = 0U;
                            reason < current_development_rejections_by_use[use].size(); ++reason) {
                            if (reason != 0U) web_development_json << ',';
                            web_development_json << current_development_rejections_by_use[use][reason];
                        }
                        web_development_json << ']';
                    }
                    web_development_json << ']'
                        << ",\"rejections\":[";
                    for (std::size_t index = 0U; index < parcel_metrics.rejected_reasons.size(); ++index) {
                        if (index != 0U) web_development_json << ',';
                        web_development_json << parcel_metrics.rejected_reasons[index];
                    }
                    web_development_json << "]}";
                    const auto web_feed_tier = [](ui::NotificationSeverity severity) -> std::string_view {
                        return severity == ui::NotificationSeverity::Critical ? "crucial" :
                            severity == ui::NotificationSeverity::Warning || severity == ui::NotificationSeverity::Notice ?
                                "important" : "daily";
                    };
                    const auto web_news_category = [](ui::NewsCategory category) -> std::string_view {
                        switch (category) {
                        case ui::NewsCategory::Economy: return "経済";
                        case ui::NewsCategory::Development: return "開発";
                        case ui::NewsCategory::Transportation: return "交通";
                        case ui::NewsCategory::Rail: return "鉄道";
                        case ui::NewsCategory::Utilities: return "インフラ";
                        case ui::NewsCategory::Civic: return "公共サービス";
                        case ui::NewsCategory::Finance: return "財政";
                        case ui::NewsCategory::Milestone: return "マイルストーン";
                        case ui::NewsCategory::Event: return "イベント";
                        case ui::NewsCategory::General: return "都市";
                        }
                        return "都市";
                    };
                    ui_timing_mark(0); // snapshot preparation and model
                    const auto advisor_snap = advisor_system.snapshot();
                    const auto news_history = city_news.history();
                    const auto visible_notifications = notification_feed.visible();
                    static bool web_feed_cache_valid = false;
                    static std::uint64_t cached_feed_session = 0;
                    static unsigned cached_feed_hour = 0, cached_feed_minute = 0;
                    struct CachedNotifEntry {
                        std::uint64_t id;
                        std::uint8_t severity;
                        std::string message_key;
                        bool operator==(const CachedNotifEntry&) const = default;
                    };
                    struct CachedAdvisorEntry {
                        std::uint64_t id;
                        std::uint8_t severity;
                        std::string headline, body, cause, action, issue_key;
                        std::vector<std::pair<std::string, double>> facts;
                        bool operator==(const CachedAdvisorEntry&) const = default;
                    };
                    struct CachedNewsEntry {
                        std::uint64_t id;
                        std::uint64_t created_tick;
                        bool archived;
                        bool operator==(const CachedNewsEntry&) const = default;
                    };
                    static std::vector<CachedNotifEntry> cached_feed_notifs;
                    static std::vector<CachedAdvisorEntry> cached_feed_advisors;
                    static std::vector<CachedNewsEntry> cached_feed_news;
                    static std::string cached_web_feed_json;
                    bool feed_cache_hit = web_feed_cache_valid &&
                        cached_feed_session == news_session_revision &&
                        cached_feed_hour == static_cast<unsigned>(clock.display_hour) &&
                        cached_feed_minute == static_cast<unsigned>(clock.minute) &&
                        cached_feed_notifs.size() == visible_notifications.size() &&
                        cached_feed_advisors.size() == advisor_snap.messages.size() &&
                        cached_feed_news.size() == news_history.size();
                    if (feed_cache_hit) {
                        for (std::size_t i = 0; i < visible_notifications.size() && feed_cache_hit; ++i) {
                            const auto& n = visible_notifications[i];
                            const auto& c = cached_feed_notifs[i];
                            if (c.id != n.id || c.severity != static_cast<std::uint8_t>(n.severity) ||
                                c.message_key != n.message_key) feed_cache_hit = false;
                        }
                        for (std::size_t i = 0; i < advisor_snap.messages.size() && feed_cache_hit; ++i) {
                            const auto& a = advisor_snap.messages[i];
                            const auto& c = cached_feed_advisors[i];
                            if (c.id != a.id || c.severity != static_cast<std::uint8_t>(a.severity) ||
                                c.headline != a.headline || c.body != a.body || c.cause != a.cause ||
                                c.action != a.recommended_action || c.issue_key != a.issue_key ||
                                c.facts != a.facts) feed_cache_hit = false;
                        }
                        for (std::size_t i = 0; i < news_history.size() && feed_cache_hit; ++i) {
                            const auto& item = news_history[i];
                            const auto& c = cached_feed_news[i];
                            if (c.id != item.id || c.created_tick != item.created_tick ||
                                c.archived != (item.expires_tick <= utility_tick)) feed_cache_hit = false;
                        }
                    }
                    if (!feed_cache_hit) {
                        std::ostringstream web_city_feed_json;
                        web_city_feed_json << '[';
                        bool web_feed_first = true;
                        const auto append_web_feed = [&](std::string_view id, std::string_view title,
                            std::string_view summary, std::string_view category, ui::NotificationSeverity severity,
                            std::string_view cause = {}, std::string_view action = {},
                            std::string_view source_key = {}, const ui::NewsItem* news = nullptr,
                            const std::vector<std::pair<std::string,double>>* facts = nullptr) {
                            if (!web_feed_first) web_city_feed_json << ',';
                            web_feed_first = false;
                            web_city_feed_json << "{\"id\":\"" << json_escape(id)
                                << "\",\"title\":\"" << json_escape(title)
                                << "\",\"summary\":\"" << json_escape(summary)
                                << "\",\"category\":\"" << json_escape(category)
                                << "\",\"tier\":\"" << web_feed_tier(severity)
                                << "\",\"tone\":" << static_cast<unsigned int>(severity)
                                << ",\"time\":\"" << static_cast<unsigned int>(clock.display_hour) << ':'
                                << std::setfill('0') << std::setw(2) << static_cast<unsigned int>(clock.minute)
                                << std::setfill(' ') << "\",\"cause\":\"" << json_escape(cause)
                                << "\",\"action\":\"" << json_escape(action)
                                << "\",\"sourceKey\":\"" << json_escape(source_key) << "\"";
                            if (news) web_city_feed_json
                                << ",\"titleJa\":\"" << json_escape(news->headline_ja)
                                << "\",\"summaryJa\":\"" << json_escape(news->summary_ja)
                                << "\",\"publishedTick\":" << news->created_tick
                                << ",\"archived\":" << (news->expires_tick<=utility_tick?"true":"false");
                            const auto* observation = news ? &news->facts : facts;
                            if (observation && !observation->empty()) {
                                web_city_feed_json << ",\"facts\":{";
                                bool first_fact=true;
                                for (const auto& [key,value]:*observation) {
                                    if (!std::isfinite(value)) continue;
                                    if (!first_fact) web_city_feed_json << ',';
                                    first_fact=false;
                                    web_city_feed_json << '\"' << json_escape(key) << "\":" << std::setprecision(15) << value;
                                }
                                web_city_feed_json << '}';
                            }
                            web_city_feed_json << '}';
                        };
                        cached_feed_notifs.clear();
                        cached_feed_notifs.reserve(visible_notifications.size());
                        for (const auto& item : visible_notifications) {
                            append_web_feed("command-" + std::to_string(item.id), item.message_key,
                                item.message_key, "建設・操作", item.severity, {}, {}, item.message_key);
                            cached_feed_notifs.push_back({item.id, static_cast<std::uint8_t>(item.severity), item.message_key});
                        }
                        cached_feed_advisors.clear();
                        cached_feed_advisors.reserve(advisor_snap.messages.size());
                        for (const auto& item : advisor_snap.messages) {
                            append_web_feed("advisor-" + std::to_string(item.id), item.headline,
                                item.body, "アドバイザー", item.severity, item.cause,
                                item.recommended_action, item.issue_key, nullptr, &item.facts);
                            cached_feed_advisors.push_back({item.id, static_cast<std::uint8_t>(item.severity),
                                item.headline, item.body, item.cause, item.recommended_action, item.issue_key, item.facts});
                        }
                        cached_feed_news.clear();
                        cached_feed_news.resize(news_history.size());
                        for (std::size_t i = 0; i < news_history.size(); ++i) {
                            const auto& item = news_history[i];
                            cached_feed_news[i] = {item.id, item.created_tick, item.expires_tick <= utility_tick};
                        }
                        for (auto it=news_history.rbegin();it!=news_history.rend();++it) {
                            const auto& item=*it;
                            append_web_feed("news-" + std::to_string(item.id), item.headline,
                                item.summary, web_news_category(item.category), item.importance,
                                {}, {}, item.related_issue_key, &item);
                        }
                        web_city_feed_json << ']';
                        cached_web_feed_json = std::move(web_city_feed_json).str();
                        cached_feed_session = news_session_revision;
                        cached_feed_hour = static_cast<unsigned>(clock.display_hour);
                        cached_feed_minute = static_cast<unsigned>(clock.minute);
                        web_feed_cache_valid = true;
                    }
                    ui_timing_mark(1); // feed
                    static std::uint64_t web_history_revision=0;
                    static std::uint64_t web_history_session=0;
                    static bool web_history_valid=false;
                    static std::string cached_web_history_json;
                    if (!web_history_valid || web_history_session!=news_session_revision ||
                        web_history_revision!=city_history.revision()) {
                        const auto append_history_series = [&](std::ostringstream& output,
                            ui::HistoryMetric metric, double scale = 1.0) {
                            const auto series = city_history.series(metric);
                            output << '[';
                            for (std::size_t sample = 0U; sample < series.size(); ++sample) {
                                if (sample != 0U) output << ',';
                                output << series[sample] * scale;
                            }
                            output << ']';
                        };
                        std::ostringstream web_history_json;
                        web_history_json << "{\"dates\":[";
                        for (std::size_t sample = 0U; sample < city_history.samples().size(); ++sample) {
                            if (sample != 0U) web_history_json << ',';
                            const auto& dated = city_history.samples()[sample];
                            web_history_json << '"' << dated.year << '/' << std::setw(2)
                                << std::setfill('0') << static_cast<unsigned int>(dated.month)
                                << std::setfill(' ') << '"';
                        }
                        web_history_json << "],\"population\":";
                        append_history_series(web_history_json, ui::HistoryMetric::Population);
                        web_history_json << ",\"employment\":";
                        append_history_series(web_history_json, ui::HistoryMetric::Employment);
                        const auto append_named_history = [&](std::string_view name, ui::HistoryMetric metric,
                                                              double scale = 1.0) {
                            web_history_json << ",\"" << name << "\":";
                            append_history_series(web_history_json, metric, scale);
                        };
                        append_named_history("childPopulation", ui::HistoryMetric::ChildPopulation);
                        append_named_history("populationBirths", ui::HistoryMetric::PopulationBirths);
                        append_named_history("populationDeaths", ui::HistoryMetric::PopulationDeaths);
                        append_named_history("populationInflow", ui::HistoryMetric::PopulationInflow);
                        append_named_history("populationOutflow", ui::HistoryMetric::PopulationOutflow);
                        append_named_history("populationNetChange", ui::HistoryMetric::PopulationNetChange);
                        append_named_history("workingAgePopulation", ui::HistoryMetric::WorkingAgePopulation);
                        append_named_history("seniorPopulation", ui::HistoryMetric::SeniorPopulation);
                        append_named_history("unemploymentRate", ui::HistoryMetric::Unemployment, 100.0);
                        append_named_history("laborForce", ui::HistoryMetric::LaborForce);
                        append_named_history("unemployedCount", ui::HistoryMetric::UnemployedCount);
                        append_named_history("jobsAvailableTotal", ui::HistoryMetric::JobsAvailableTotal);
                        append_named_history("jobVacancies", ui::HistoryMetric::JobVacancies);
                        append_named_history("demandResidential", ui::HistoryMetric::ResidentialDemand, 100.0);
                        append_named_history("demandCommercial", ui::HistoryMetric::CommercialDemand, 100.0);
                        append_named_history("demandIndustrial", ui::HistoryMetric::IndustrialDemand, 100.0);
                        append_named_history("demandOffice", ui::HistoryMetric::OfficeDemand, 100.0);
                        append_named_history("housingCapacity", ui::HistoryMetric::ResidentialCapacity);
                        append_named_history("housingOccupied", ui::HistoryMetric::ResidentialOccupancy);
                        append_named_history("vacancyResidential", ui::HistoryMetric::ResidentialVacancyRate, 100.0);
                        append_named_history("vacancyCommercial", ui::HistoryMetric::CommercialVacancyRate, 100.0);
                        append_named_history("vacancyIndustrial", ui::HistoryMetric::IndustrialVacancyRate, 100.0);
                        append_named_history("vacancyOffice", ui::HistoryMetric::OfficeVacancyRate, 100.0);
                        append_named_history("rejectionPressure", ui::HistoryMetric::DevelopmentPressureRejections);
                        append_named_history("rejectionRoad", ui::HistoryMetric::RoadAccessRejections);
                        append_named_history("rejectionUtility", ui::HistoryMetric::UtilityRejections);
                        append_named_history("rejectionLandValue", ui::HistoryMetric::LandValueRejections);
                        append_named_history("rejectionZoning", ui::HistoryMetric::ZoningRejections);
                        append_named_history("rejectionParcelSize", ui::HistoryMetric::ParcelSizeRejections);
                        append_named_history("rejectionFreight", ui::HistoryMetric::FreightRejections);
                        append_named_history("revenue", ui::HistoryMetric::Revenue);
                        append_named_history("expenses", ui::HistoryMetric::Expenses);
                        append_named_history("zoningResidentialTotal", ui::HistoryMetric::ResidentialZoningTotal);
                        append_named_history("zoningResidentialPlanned", ui::HistoryMetric::ResidentialZoningPlanned);
                        append_named_history("zoningResidentialProperties", ui::HistoryMetric::ResidentialZoningProperties);
                        append_named_history("zoningCommercialTotal", ui::HistoryMetric::CommercialZoningTotal);
                        append_named_history("zoningCommercialPlanned", ui::HistoryMetric::CommercialZoningPlanned);
                        append_named_history("zoningCommercialProperties", ui::HistoryMetric::CommercialZoningProperties);
                        append_named_history("zoningIndustrialTotal", ui::HistoryMetric::IndustrialZoningTotal);
                        append_named_history("zoningIndustrialPlanned", ui::HistoryMetric::IndustrialZoningPlanned);
                        append_named_history("zoningIndustrialProperties", ui::HistoryMetric::IndustrialZoningProperties);
                        append_named_history("zoningOfficeTotal", ui::HistoryMetric::OfficeZoningTotal);
                        append_named_history("zoningOfficePlanned", ui::HistoryMetric::OfficeZoningPlanned);
                        append_named_history("zoningOfficeProperties", ui::HistoryMetric::OfficeZoningProperties);
                        append_named_history("jobsResidentialAvailable", ui::HistoryMetric::ResidentialJobs);
                        append_named_history("jobsCommercialAvailable", ui::HistoryMetric::CommercialJobs);
                        append_named_history("jobsIndustrialAvailable", ui::HistoryMetric::IndustrialJobs);
                        append_named_history("jobsOfficeAvailable", ui::HistoryMetric::OfficeJobs);
                        append_named_history("jobsResidentialFilled", ui::HistoryMetric::ResidentialEmployment);
                        append_named_history("jobsCommercialFilled", ui::HistoryMetric::CommercialEmployment);
                        append_named_history("jobsIndustrialFilled", ui::HistoryMetric::IndustrialEmployment);
                        append_named_history("jobsOfficeFilled", ui::HistoryMetric::OfficeEmployment);
                        append_named_history("economicOutput", ui::HistoryMetric::EconomicOutput);
                        append_named_history("landValueResidential", ui::HistoryMetric::ResidentialLandValue, 100.0);
                        append_named_history("landValueMixed", ui::HistoryMetric::MixedLandValue, 100.0);
                        append_named_history("wasteBacklog", ui::HistoryMetric::WasteBacklog);
                        append_named_history("wasteLandfillRemaining", ui::HistoryMetric::WasteLandfillRemaining);
                        append_named_history("zoningMixedTotal", ui::HistoryMetric::MixedZoningTotal);
                        append_named_history("zoningMixedPlanned", ui::HistoryMetric::MixedZoningPlanned);
                        append_named_history("zoningMixedProperties", ui::HistoryMetric::MixedZoningProperties);
                        append_named_history("averageCongestion", ui::HistoryMetric::AverageCongestion, 100.0);
                        append_named_history("congestedRoadShare", ui::HistoryMetric::CongestedRoadShare, 100.0);
                        append_named_history("landValueCommercial", ui::HistoryMetric::CommercialLandValue, 100.0);
                        append_named_history("landValueIndustrial", ui::HistoryMetric::IndustrialLandValue, 100.0);
                        append_named_history("landValueOffice", ui::HistoryMetric::OfficeLandValue, 100.0);
                        append_named_history("landValueGeneral", ui::HistoryMetric::GeneralLandValue, 100.0);
                        append_named_history("taxRateResidentialTarget", ui::HistoryMetric::TaxRateResidentialTarget, 100.0);
                        append_named_history("taxRateCommercialTarget", ui::HistoryMetric::TaxRateCommercialTarget, 100.0);
                        append_named_history("taxRateIndustrialTarget", ui::HistoryMetric::TaxRateIndustrialTarget, 100.0);
                        append_named_history("taxRateOfficeTarget", ui::HistoryMetric::TaxRateOfficeTarget, 100.0);
                        append_named_history("taxRateResidentialEffective", ui::HistoryMetric::TaxRateResidentialEffective, 100.0);
                        append_named_history("taxRateCommercialEffective", ui::HistoryMetric::TaxRateCommercialEffective, 100.0);
                        append_named_history("taxRateIndustrialEffective", ui::HistoryMetric::TaxRateIndustrialEffective, 100.0);
                        append_named_history("taxRateOfficeEffective", ui::HistoryMetric::TaxRateOfficeEffective, 100.0);
                        append_named_history("fundingFireTarget", ui::HistoryMetric::FundingFireTarget, 100.0);
                        append_named_history("fundingPoliceTarget", ui::HistoryMetric::FundingPoliceTarget, 100.0);
                        append_named_history("fundingHealthcareTarget", ui::HistoryMetric::FundingHealthcareTarget, 100.0);
                        append_named_history("fundingEducationTarget", ui::HistoryMetric::FundingEducationTarget, 100.0);
                        append_named_history("fundingFireEffective", ui::HistoryMetric::FundingFireEffective, 100.0);
                        append_named_history("fundingPoliceEffective", ui::HistoryMetric::FundingPoliceEffective, 100.0);
                        append_named_history("fundingHealthcareEffective", ui::HistoryMetric::FundingHealthcareEffective, 100.0);
                        append_named_history("fundingEducationEffective", ui::HistoryMetric::FundingEducationEffective, 100.0);
                        append_named_history("outcomeFireService", ui::HistoryMetric::FireServiceOutcome, 100.0);
                        append_named_history("outcomePoliceService", ui::HistoryMetric::PoliceServiceOutcome, 100.0);
                        append_named_history("outcomeHealth", ui::HistoryMetric::HealthOutcome, 100.0);
                        append_named_history("outcomeHumanCapital", ui::HistoryMetric::HumanCapitalOutcome, 100.0);
                        append_named_history("outcomePublicSafety", ui::HistoryMetric::PublicSafetyOutcome, 100.0);
                        append_named_history("constructionStartsTotal", ui::HistoryMetric::ConstructionStartsTotal);
                        append_named_history("constructionCompletionsTotal", ui::HistoryMetric::ConstructionCompletionsTotal);
                        append_named_history("buildingsUnderConstruction", ui::HistoryMetric::BuildingsUnderConstruction);
                        append_named_history("powerCapacity", ui::HistoryMetric::PowerCapacity);
                        append_named_history("powerGeneration", ui::HistoryMetric::PowerGeneration);
                        append_named_history("powerConsumption", ui::HistoryMetric::PowerConsumption);
                        append_named_history("powerDemand", ui::HistoryMetric::PowerDemand);
                        append_named_history("powerShortage", ui::HistoryMetric::PowerShortage);
                        append_named_history("powerUnused", ui::HistoryMetric::PowerUnused);
                        append_named_history("powerResidentialDemand", ui::HistoryMetric::PowerResidentialDemand);
                        append_named_history("powerServicesDemand", ui::HistoryMetric::PowerServicesDemand);
                        append_named_history("powerIndustrialDemand", ui::HistoryMetric::PowerIndustrialDemand);
                        append_named_history("waterCapacity", ui::HistoryMetric::WaterCapacity);
                        append_named_history("waterConsumption", ui::HistoryMetric::WaterConsumption);
                        append_named_history("waterDemand", ui::HistoryMetric::WaterDemand);
                        append_named_history("waterShortage", ui::HistoryMetric::WaterShortage);
                        append_named_history("waterSourceCapacity", ui::HistoryMetric::WaterSourceCapacity);
                        append_named_history("waterTreatmentCapacity", ui::HistoryMetric::WaterTreatmentCapacity);
                        append_named_history("sewageGenerated", ui::HistoryMetric::SewageGenerated);
                        append_named_history("sewageCollected", ui::HistoryMetric::SewageCollected);
                        append_named_history("sewageTreated", ui::HistoryMetric::SewageTreated);
                        append_named_history("sewageUnhandled", ui::HistoryMetric::SewageUnhandled);
                        append_named_history("sewageCollectionCapacity", ui::HistoryMetric::SewageCollectionCapacity);
                        append_named_history("sewageTreatmentCapacity", ui::HistoryMetric::SewageTreatmentCapacity);
                        append_named_history("wasteGenerated", ui::HistoryMetric::WasteGenerated);
                        append_named_history("wasteCapacity", ui::HistoryMetric::WasteCapacity);
                        append_named_history("wasteProcessed", ui::HistoryMetric::WasteProcessed);
                        append_named_history("wasteUnprocessed", ui::HistoryMetric::WasteUnprocessed);
                        append_named_history("wasteLandfillCapacity", ui::HistoryMetric::WasteLandfillCapacity);
                        append_named_history("wasteIncineratorCapacity", ui::HistoryMetric::WasteIncineratorCapacity);
                        append_named_history("powerServiceRate", ui::HistoryMetric::PowerServiceRate);
                        append_named_history("waterServiceRate", ui::HistoryMetric::WaterServiceRate);
                        append_named_history("sewageServiceRate", ui::HistoryMetric::SewageServiceRate);
                        append_named_history("wasteServiceRate", ui::HistoryMetric::WasteServiceRate);
                        append_named_history("powerLineLoad", ui::HistoryMetric::PowerLineLoad);
                        append_named_history("waterPipeLoad", ui::HistoryMetric::WaterPipeLoad);
                        append_named_history("powerUnservedPopulation", ui::HistoryMetric::PowerUnservedPopulation);
                        append_named_history("waterUnservedPopulation", ui::HistoryMetric::WaterUnservedPopulation);
                        append_named_history("powerLocalCapacity", ui::HistoryMetric::PowerLocalCapacity);
                        append_named_history("powerImportCapacity", ui::HistoryMetric::PowerImportCapacity);
                        append_named_history("powerLocalGeneration", ui::HistoryMetric::PowerLocalGeneration);
                        append_named_history("powerImported", ui::HistoryMetric::PowerImported);
                        append_named_history("powerOperatingCost", ui::HistoryMetric::PowerOperatingCost);
                        append_named_history("waterOperatingCost", ui::HistoryMetric::WaterOperatingCost);
                        append_named_history("sewageOperatingCost", ui::HistoryMetric::SewageOperatingCost);
                        append_named_history("wasteOperatingCost", ui::HistoryMetric::WasteOperatingCost);
                        append_named_history("utilityParkCost", ui::HistoryMetric::UtilityParkCost);
                        append_named_history("utilityImportCost", ui::HistoryMetric::UtilityImportCost);
                        append_named_history("utilityBilledCost", ui::HistoryMetric::UtilityBilledCost);
                        web_history_json << ",\"congestion\":";
                        append_history_series(web_history_json, ui::HistoryMetric::Congestion, 100.0);
                        web_history_json << ",\"railRidership\":";
                        append_history_series(web_history_json, ui::HistoryMetric::RailRidership);
                        web_history_json << ",\"cash\":";
                        append_history_series(web_history_json, ui::HistoryMetric::Cash);
                        const auto revenue_history = city_history.series(ui::HistoryMetric::Revenue);
                        const auto expense_history = city_history.series(ui::HistoryMetric::Expenses);
                        const auto history_count = std::min(revenue_history.size(), expense_history.size());
                        web_history_json << ",\"net\":[";
                        for (std::size_t sample = 0U; sample < history_count; ++sample) {
                            if (sample != 0U) web_history_json << ',';
                            web_history_json << revenue_history[sample] - expense_history[sample];
                        }
                        web_history_json << "]}";
                        cached_web_history_json=web_history_json.str();
                        web_history_revision=city_history.revision();
                        web_history_session=news_session_revision;
                        web_history_valid=true;
                    }
                    ui_timing_mark(2); // history
                    const auto web_disaster_costs = disaster_repair_costs();
                    std::ostringstream web_epidemics;
                    web_epidemics << '[';
                    bool first_epidemic = true;
                    for (const auto& event : disasters.events()) {
                        if (event.kind != simulation::DisasterKind::Epidemic) continue;
                        if (!first_epidemic) web_epidemics << ',';
                        first_epidemic = false;
                        web_epidemics << "{\"id\":" << event.id
                            << ",\"infectious\":" << event.epidemic.infectious
                            << ",\"hospitalized\":" << event.epidemic.hospitalized
                            << ",\"recovered\":" << event.epidemic.recovered << '}';
                    }
                    web_epidemics << ']';
                    std::ostringstream web_infrastructure_plans;
                    web_infrastructure_plans << "{\"status\":\"" << json_escape(infrastructure_plan_status) << "\",\"plans\":[";
                    bool first_plan = true;
                    for (const auto& plan : visual_land_value.plans()) {
                        if (!first_plan) web_infrastructure_plans << ',';
                        first_plan = false;
                        web_infrastructure_plans << "{\"id\":" << plan.id << ",\"kind\":" << static_cast<unsigned>(plan.kind)
                            << ",\"stage\":" << static_cast<unsigned>(plan.status) << ",\"x\":" << plan.x
                            << ",\"z\":" << plan.z << ",\"radius\":" << plan.radius << '}';
                    }
                    web_infrastructure_plans << "]}";
                    std::string web_building_placement = "null";
                    const auto placement_selection = world_selection.current();
                    if (placement_selection.kind == ui::SelectionKind::Building &&
                        std::as_const(parcel_buildings).find(building::BuildingReference{
                            placement_selection.id, placement_selection.generation})) {
                        if (const auto* binding = parcel_buildings.asset_binding(placement_selection.id)) {
                            std::ostringstream placement_json;
                            placement_json << "{\"id\":" << placement_selection.id << ",\"generation\":"
                                << placement_selection.generation << ",\"x\":" << binding->offset_x << ",\"z\":" << binding->offset_z
                                << ",\"surface\":" << static_cast<unsigned>(binding->surface_override) << '}';
                            web_building_placement = placement_json.str();
                        }
                    }
                    std::ostringstream web_building_tenants;
                    web_building_tenants << '[';
                    if (placement_selection.kind == ui::SelectionKind::Building) {
                        if (const auto* tenants = visual_economy.find_building_tenants(placement_selection.id)) {
                            bool first_tenant = true;
                            for (std::size_t i = 0; i < economy::FirmIndustryCount; ++i) {
                                if (tenants->floor_area[i] <= 0.0) continue;
                                if (!first_tenant) web_building_tenants << ',';
                                first_tenant = false;
                                web_building_tenants << "{\"name\":\"" << economy::firm_industry_name(
                                    static_cast<economy::FirmIndustry>(i)) << "\",\"floorArea\":" << tenants->floor_area[i]
                                    << ",\"employment\":" << tenants->employment[i] << '}';
                            }
                        }
                    }
                    web_building_tenants << ']';
                    std::ostringstream web_municipal_land;
                    const auto append_land_quote = [&](building::ParcelReference ref) {
                        const auto* parcel = std::as_const(parcel_buildings).find(ref);
                        if (!parcel) { web_municipal_land << "null"; return; }
                        const double unit_price = visual_land_value.market_price_per_square_metre(parcel->chunk_index,
                            static_cast<land_use::LandValueUse>(parcel->land_use));
                        const double value = parcel_buildings.municipal_land_value(ref, unit_price);
                        web_municipal_land << "{\"id\":" << ref.id << ",\"generation\":" << ref.generation
                            << ",\"area\":" << parcel->area << ",\"value\":" << value
                            << ",\"canPurchase\":" << (parcel_buildings.can_purchase_municipal_land(ref) &&
                                value <= visual_finance.cash_balance() ? "true" : "false")
                            << ",\"canSell\":" << (parcel_buildings.can_sell_municipal_land(ref) ? "true" : "false") << '}';
                    };
                    web_municipal_land << "{\"status\":\"" << json_escape(municipal_land_status) << "\",\"selected\":";
                    if (placement_selection.kind == ui::SelectionKind::Parcel)
                        append_land_quote({placement_selection.id, placement_selection.generation});
                    else web_municipal_land << "null";
                    web_municipal_land << ",\"holdings\":[";
                    bool first_holding = true;
                    for (const auto& holding : parcel_buildings.municipal_land_holdings()) {
                        if (!first_holding) web_municipal_land << ',';
                        first_holding = false;
                        append_land_quote({holding.parcel_id, holding.parcel_generation});
                    }
                    web_municipal_land << "]}";
                    double web_generator_health = 1.0, web_generator_capacity = 0.0, web_generator_age_years = 0.0;
                    std::size_t web_generator_failed = 0U;
                    std::ostringstream web_nuclear_reactors;
                    web_nuclear_reactors << '[';
                    bool first_reactor = true;
                    const auto web_active_meltdowns = std::count_if(disasters.events().begin(), disasters.events().end(),
                        [](const auto& event) { return event.kind == simulation::DisasterKind::NuclearMeltdown; });
                    for (const auto& generator : power_network.generators()) {
                        if (generator.type == power::PowerGeneratorType::Nuclear) {
                            if (!first_reactor) web_nuclear_reactors << ',';
                            first_reactor = false;
                            web_nuclear_reactors << "{\"id\":" << generator.id
                                << ",\"enabled\":" << (generator.enabled ? "true" : "false")
                                << ",\"failed\":" << (generator.failed ? "true" : "false")
                                << ",\"blocked\":" << (disasters.power_repair_blocked(generator.id) ? "true" : "false")
                                << ",\"ageYears\":" << static_cast<double>(generator.age_ticks) / (game::realtime_ticks_per_city_month * 12.0)
                                << ",\"health\":" << generator.condition << '}';
                        }
                        web_generator_health = std::min(web_generator_health, generator.condition);
                        web_generator_capacity += generator.capacity;
                        web_generator_failed += generator.failed ? 1U : 0U;
                        web_generator_age_years = std::max(web_generator_age_years,
                            static_cast<double>(generator.age_ticks) / (game::realtime_ticks_per_city_month * 12.0));
                    }
                    web_nuclear_reactors << ']';
                    const auto web_tax_rates = visual_finance.tax_rates();
                    const auto web_effective_tax_rates = visual_finance.effective_tax_rates();
                    const auto web_civic_funding = visual_finance.civic_funding();
                    const auto web_effective_civic_funding = visual_finance.effective_civic_funding();
                    const auto web_healthcare_fees = visual_finance.healthcare_user_fee_rates();
                    const auto web_effective_healthcare_fees = visual_finance.effective_healthcare_user_fee_rates();
                    const auto web_household_support = visual_finance.household_support_per_resident();
                    const auto web_effective_household_support = visual_finance.effective_household_support_per_resident();
                    const auto& web_citizen_policy = visual_finance.citizen_policy();
                    const auto& web_revenue = visual_finance.revenue();
                    const auto& web_expenditure = visual_finance.expenditure();
                    const auto& web_current_cash_flow = visual_finance.current_cash_flow();
                    const auto& web_previous_cash_flow = visual_finance.previous_cash_flow();
                    std::ostringstream web_finance_json;
                    const auto append_cash_flow = [&](const finance::MonthlyCashFlowState& flow) {
                        web_finance_json << "{\"period\":" << flow.fiscal_period
                            << ",\"openingCash\":" << flow.opening_cash
                            << ",\"closingCash\":" << flow.closing_cash
                            << ",\"recurringRevenue\":" << flow.recurring_revenue
                            << ",\"operatingExpense\":" << flow.operating_expenditure
                            << ",\"debtService\":" << flow.debt_service
                            << ",\"construction\":" << flow.capital_expenditure
                            << ",\"borrowing\":" << flow.borrowing
                            << ",\"debtRepayment\":" << flow.debt_repayment
                            << ",\"reserveTransfer\":" << flow.reserve_transfer
                            << ",\"transactions\":[";
                        for (std::size_t index = 0U; index < flow.transactions.size(); ++index) {
                            if (index != 0U) web_finance_json << ',';
                            const auto& transaction = flow.transactions[index];
                            web_finance_json << "{\"id\":" << transaction.id
                                << ",\"kind\":" << static_cast<unsigned>(transaction.kind)
                                << ",\"label\":\"" << json_escape(transaction.label) << "\""
                                << ",\"amount\":" << transaction.amount << '}';
                        }
                        web_finance_json << "]}";
                    };
                    web_finance_json << "{\"cash\":" << visual_finance.cash_balance()
                        << ",\"reserve\":" << visual_finance.reserve_balance()
                        << ",\"debt\":" << visual_finance.outstanding_debt()
                        << ",\"portfolioRate\":" << visual_finance.interest_rate()
                        << ",\"debtCeiling\":" << visual_finance.debt_ceiling()
                        << ",\"borrowingCapacity5\":" << visual_finance.borrowing_capacity(5U)
                        << ",\"borrowingCapacity10\":" << visual_finance.borrowing_capacity(10U)
                        << ",\"borrowingCapacity20\":" << visual_finance.borrowing_capacity(20U)
                        << ",\"offeredRate5\":" << visual_finance.offered_bond_rate(5U)
                        << ",\"offeredRate10\":" << visual_finance.offered_bond_rate(10U)
                        << ",\"offeredRate20\":" << visual_finance.offered_bond_rate(20U)
                        << ",\"fiscalPeriod\":" << visual_finance.metrics().fiscal_period
                        << ",\"periodsPerYear\":" << std::max<std::uint32_t>(1U,
                            visual_finance.config().annual_period_ticks /
                                visual_finance.config().accounting_period_ticks)
                        << ",\"debtStatusRevision\":" << finance_debt_status_revision
                        << ",\"debtStatusAction\":\"" << json_escape(finance_debt_status_action) << "\""
                        << ",\"debtStatusCode\":\"" << json_escape(finance_debt_status_code) << "\""
                        << ",\"creditPhase\":" << static_cast<unsigned>(visual_finance.credit_state().phase)
                        << ",\"constructionFrozen\":" << (visual_finance.construction_frozen() ? "true" : "false")
                        << ",\"creditScore\":" << visual_finance.credit_state().score
                        << ",\"flowPeriod\":\"city-month\",\"grossProduct\":" << visual_finance.credit_state().gross_product
                        << ",\"annualGrossProduct\":" << economy::annualize(visual_finance.credit_state().gross_product)
                        << ",\"growth\":" << visual_finance.credit_state().growth
                        << ",\"debtToProduct\":" << visual_finance.credit_state().debt_to_product
                        << ",\"maturityDueNextYear\":" << visual_finance.credit_state().maturity_due_next_year
                        << ",\"annualRefinancingNeed\":" << visual_finance.credit_state().annual_refinancing_need
                        << ",\"unfundedExpenditure\":" << visual_finance.metrics().unfunded_expenditure
                        << ",\"overduePrincipal\":" << visual_finance.overdue_principal()
                        << ",\"stress\":" << visual_finance.fiscal_stress_index()
                        << ",\"operatingBalance\":" << visual_finance.metrics().operating_balance
                        << ",\"totalBalance\":" << visual_finance.metrics().total_balance
                        << ",\"debtToRevenue\":" << visual_finance.metrics().debt_to_revenue_ratio
                        << ",\"revenueTotal\":" << web_revenue.total
                        << ",\"expenseTotal\":" << web_expenditure.total
                        << ",\"operatingTotal\":" << web_expenditure.operating_total
                        << ",\"capitalTotal\":" << web_expenditure.capital_total
                        << ",\"interest\":" << web_expenditure.interest
                        << ",\"principal\":" << web_expenditure.principal_repayment
                        << ",\"debtService\":" << web_expenditure.debt_service
                        << ",\"collectionEfficiency\":" << visual_finance.config().collection_efficiency
                        << ",\"railFareEstimate\":" << economy::monthly_from_hourly(rail_network.demand().fare_per_hour) * rail::ledger_units_per_fare_unit
                        << ",\"railCostEstimate\":" << rail::scaled_operating_cost(economy::monthly_from_hourly(rail_network.demand().operating_per_hour), game_session.difficulty_config().maintenance_cost_multiplier)
                        << ",\"healthcareOperatingCost\":" << web_expenditure.operating[static_cast<std::size_t>(finance::OperatingCategory::Healthcare)]
                        << ",\"healthcareFeeElasticity\":[" << visual_finance.config().healthcare_fee_elasticity[0] << ','
                        << visual_finance.config().healthcare_fee_elasticity[1] << ',' << visual_finance.config().healthcare_fee_elasticity[2] << "]"
                        << ",\"taxRates\":[" << web_tax_rates[0] << ',' << web_tax_rates[1]
                        << ',' << web_tax_rates[2] << ',' << web_tax_rates[3] << "]"
                        << ",\"effectiveTaxRates\":[" << web_effective_tax_rates[0] << ','
                        << web_effective_tax_rates[1] << ',' << web_effective_tax_rates[2] << ','
                        << web_effective_tax_rates[3] << "]"
                        << ",\"civicFunding\":[" << web_civic_funding[0] << ',' << web_civic_funding[1]
                        << ',' << web_civic_funding[2] << ',' << web_civic_funding[3] << "]"
                        << ",\"effectiveCivicFunding\":[" << web_effective_civic_funding[0] << ','
                        << web_effective_civic_funding[1] << ',' << web_effective_civic_funding[2] << ','
                        << web_effective_civic_funding[3] << "]"
                        << ",\"healthcareFees\":[" << web_healthcare_fees[0] << ',' << web_healthcare_fees[1] << ',' << web_healthcare_fees[2] << "]"
                        << ",\"effectiveHealthcareFees\":[" << web_effective_healthcare_fees[0] << ',' << web_effective_healthcare_fees[1] << ',' << web_effective_healthcare_fees[2] << "]"
                        << ",\"householdSupport\":[" << web_household_support[0] << ',' << web_household_support[1] << ',' << web_household_support[2] << "]"
                        << ",\"effectiveHouseholdSupport\":[" << web_effective_household_support[0] << ',' << web_effective_household_support[1] << ',' << web_effective_household_support[2] << "]"
                        << ",\"citizenPolicy\":{\"population\":[" << web_citizen_policy.population[0] << ',' << web_citizen_policy.population[1] << ',' << web_citizen_policy.population[2]
                        << "],\"healthcareAccess\":[" << web_citizen_policy.healthcare_access[0] << ',' << web_citizen_policy.healthcare_access[1] << ',' << web_citizen_policy.healthcare_access[2]
                        << "],\"healthcareVisits\":[" << web_citizen_policy.healthcare_visits[0] << ',' << web_citizen_policy.healthcare_visits[1] << ',' << web_citizen_policy.healthcare_visits[2]
                        << "],\"avoidedVisits\":[" << web_citizen_policy.healthcare_avoided_visits[0] << ',' << web_citizen_policy.healthcare_avoided_visits[1] << ',' << web_citizen_policy.healthcare_avoided_visits[2]
                        << "],\"baselineVisits\":" << web_citizen_policy.baseline_healthcare_visits
                        << ",\"realizedVisits\":" << web_citizen_policy.realized_healthcare_visits
                        << ",\"feeRevenue\":" << web_citizen_policy.healthcare_fee_revenue
                        << ",\"supportExpense\":" << web_citizen_policy.household_support_expense
                        << ",\"netRevenue\":" << web_citizen_policy.net_revenue << '}'
                        << ",\"forecastClosingCash\":" <<
                            (visual_finance.cash_balance() +
                                visual_finance.metrics().total_balance)
                        << ",\"currentCashFlow\":";
                    append_cash_flow(web_current_cash_flow);
                    web_finance_json << ",\"previousCashFlow\":";
                    append_cash_flow(web_previous_cash_flow);
                    web_finance_json
                        << ",\"policyTransitionActive\":" << (visual_finance.policy_transition_active() ? "true" : "false")
                        << ",\"revenueCategories\":[";
                    for (std::size_t index = 0U; index < web_revenue.categories.size(); ++index) {
                        if (index != 0U) web_finance_json << ',';
                        web_finance_json << web_revenue.categories[index];
                    }
                    web_finance_json << "],\"operatingCategories\":[";
                    for (std::size_t index = 0U; index < web_expenditure.operating.size(); ++index) {
                        if (index != 0U) web_finance_json << ',';
                        web_finance_json << web_expenditure.operating[index];
                    }
                    web_finance_json << "],\"bonds\":[";
                    const auto web_bonds = visual_finance.bonds();
                    for (std::size_t index = 0U; index < web_bonds.size(); ++index) {
                        if (index != 0U) web_finance_json << ',';
                        const auto& bond = web_bonds[index];
                        web_finance_json << "{\"id\":" << bond.id
                            << ",\"principal\":" << bond.principal
                            << ",\"annualRate\":" << bond.annual_interest_rate
                              << ",\"issuedPeriod\":" << bond.issued_fiscal_period
                              << ",\"maturityPeriod\":" << bond.maturity_fiscal_period
                            << ",\"termYears\":" << bond.term_years << '}';
                    }
                    web_finance_json << "]}";
                    std::ostringstream selected_train_json;
                    const auto selected_train = train_selection.current() ?
                        resolve_train_identity(*train_selection.current()) : std::nullopt;
                    if (!selected_train) selected_train_json << "null";
                    else {
                        const auto& identity = *train_selection.current();
                        const auto& pose = selected_train->runtime->poses()[selected_train->index];
                        const auto service = std::find_if(rail_network.services().begin(), rail_network.services().end(),
                            [&](const auto& value) { return value.id == identity.service_id; });
                        // RailService::name is the shared line label: set_line_name
                        // updates every service with this line_id. display_name is
                        // the independent passenger-facing service type.
                        const auto type_name = service->display_name.empty() ?
                            (service->type == rail::RailServiceType::Rapid ? "Rapid" :
                             service->type == rail::RailServiceType::Express ? "Express" :
                             service->type == rail::RailServiceType::Freight ? "Freight" :
                             service->type == rail::RailServiceType::Custom ? "Custom" : "Local") : service->display_name;
                        selected_train_json << "{\"selectionToken\":\"" << train_selection.token()
                            << "\",\"serviceId\":" << identity.service_id
                            << ",\"trainsetIndex\":" << identity.trainset_index
                            << ",\"lineName\":\"" << json_escape(service->name)
                            << "\",\"vehicleName\":\"" << json_escape(identity.authored ?
                                rail_vertical_slice.train_document().name : "Standard 3-car commuter")
                            << "\",\"serviceType\":\"" << json_escape(type_name)
                            << "\",\"speedKmh\":" << pose.speed_metres_per_second * 3.6
                            << ",\"dwelling\":" << (pose.dwelling ? "true" : "false")
                            << ",\"signalHeld\":" << (pose.signal_held ? "true" : "false")
                            << ",\"canDelete\":true,\"canCabView\":" << (train_cab_view ? "false" : "true")
                            << ",\"cabViewActive\":" << (train_cab_view ? "true" : "false") << ",\"stops\":[";
                        bool comma = false;
                        for (const auto& stop : selected_train->runtime->station_timeline(rail_network, selected_train->index)) {
                            const auto station = std::find_if(rail_network.stations().begin(), rail_network.stations().end(),
                                [&](const auto& value) { return value.id == stop.station_id; });
                            if (station == rail_network.stations().end()) continue;
                            if (comma) selected_train_json << ',';
                            comma = true;
                            const auto status = stop.status == rail::RailVehicleStopStatus::Past ? "past" :
                                stop.status == rail::RailVehicleStopStatus::Current ? "current" :
                                stop.status == rail::RailVehicleStopStatus::Next ? "next" : "future";
                            selected_train_json << "{\"stationId\":" << stop.station_id
                                << ",\"name\":\"" << json_escape(station->name) << "\",\"status\":\"" << status
                                << "\",\"etaSeconds\":";
                            if (stop.eta_seconds) selected_train_json << *stop.eta_seconds;
                            else selected_train_json << "null";
                            selected_train_json << '}';
                        }
                        selected_train_json << "]}";
                    }
                    std::string cab_next_station_name;
                    if (train_cab_current_pose &&
                        train_cab_current_pose->next_station_id != 0U) {
                        const auto next_station = std::find_if(
                            rail_network.stations().begin(), rail_network.stations().end(),
                            [&](const rail::RailStation& station) {
                                return station.id ==
                                    train_cab_current_pose->next_station_id;
                            });
                        if (next_station != rail_network.stations().end())
                            cab_next_station_name = next_station->name;
                    }
                    const bool web_save_catalog_visible = web_pause_menu_open ||
                        player_ui.screen == ui::UiScreen::MainMenu ||
                        player_ui.screen == ui::UiScreen::PauseMenu;
                    const auto web_save_catalog_revision = save_manager.catalog_revision();
                    const bool include_web_save_catalog = web_save_catalog_visible &&
                        web_save_catalog_revision_sent != web_save_catalog_revision;
                    ui_timing_mark(3); // inspection inputs
                    const building::ParcelRecord* web_hover_parcel = nullptr;
                    // Parcel hover is only consumed by parcel-based data views.
                    // Do not ray-test the entire city for an invisible tooltip
                    // on every 100 ms HUD refresh (road/rail have their own pickers).
                    if (player_ui.category == ui::BuildCategory::Data &&
                        player_ui.data_panel_open &&
                        player_ui.active_option != ui::UiControlId::DataTransportation &&
                        player_ui.active_option != ui::UiControlId::DataRail) {
                        static ui::ParcelPickIndex web_parcel_pick_index;
                        static std::optional<std::uint64_t> hover_spatial_revision;
                        static std::uint64_t hover_terrain_revision=0;
                        static std::uint64_t hover_session_revision=0;
                        static std::array<double,8> hover_ray{};
                        static std::optional<building::ParcelReference> hover_parcel;
                        const std::array<double,8> ray{{cursor_ray_origin[0],cursor_ray_origin[1],cursor_ray_origin[2],
                            cursor_ray_direction[0],cursor_ray_direction[1],cursor_ray_direction[2],cursor.x,cursor.y}};
                        const auto spatial_revision=parcel_buildings.spatial_revision();
                        const auto terrain_revision=terrain_heightfield.render_content_hash();
                        if (!spatial_revision || hover_spatial_revision!=spatial_revision ||
                            hover_terrain_revision!=terrain_revision || hover_session_revision!=news_session_revision || hover_ray!=ray) {
                            hover_parcel.reset();
                            if (hover_session_revision!=news_session_revision) web_parcel_pick_index=ui::ParcelPickIndex{};
                            if (const auto* building=pick_building_from_ray(cursor_ray_origin,cursor_ray_direction))
                                if (const auto* parcel=std::as_const(parcel_buildings).find(building->parcel))
                                    hover_parcel=building::ParcelReference{parcel->id,parcel->generation};
                            if (!hover_parcel) {
                                web_parcel_pick_index.update(parcel_buildings.parcels(),spatial_revision);
                                hover_parcel=web_parcel_pick_index.pick(cursor.x,cursor.y);
                            }
                            hover_spatial_revision=spatial_revision;hover_terrain_revision=terrain_revision;hover_ray=ray;
                            hover_session_revision=news_session_revision;
                        }
                        if (hover_parcel) web_hover_parcel=std::as_const(parcel_buildings).find(*hover_parcel);
                    }
                    bool web_data_hover_visible = false;
                    std::string web_data_hover_label;
                    std::string web_data_hover_value;
                    const auto set_web_data_hover = [&](std::string_view label,
                        std::string value) {
                        web_data_hover_visible = true;
                        web_data_hover_label = label;
                        web_data_hover_value = std::move(value);
                    };
                    if (player_ui.category == ui::BuildCategory::Data &&
                        player_ui.data_panel_open) {
                        const auto option = player_ui.active_option;
                        if (option == ui::UiControlId::DataTransportation) {
                            const auto road = graphics::pick_road_segment(road_source, cursor,
                                std::max(1.5, camera.world_height * 0.015));
                            if (road) {
                                const auto ratio = std::max(0.0,
                                    routing.segment_statistics(*road).combined_vc);
                                set_web_data_hover("道路混雑度",
                                    std::to_string(static_cast<int>(std::lround(ratio * 100.0))) + "%");
                            }
                        } else if (option == ui::UiControlId::DataRail) {
                            const auto station = std::min_element(rail_network.stations().begin(),
                                rail_network.stations().end(), [&](const auto& left, const auto& right) {
                                    return std::hypot(left.x - cursor.x, left.z - cursor.y) <
                                        std::hypot(right.x - cursor.x, right.z - cursor.y);
                                });
                            if (station != rail_network.stations().end() &&
                                std::hypot(station->x - cursor.x, station->z - cursor.y) <= 4.0) {
                                set_web_data_hover("駅利用者",
                                    ui::format_compact_number(station->usage) + " 人/時");
                            }
                        } else if (ui::is_environment_view(option)) {
                            const auto e=city_environment.field.sample(cursor.x,cursor.y);
                            const double v=option==ui::UiControlId::DataNoise?e.noise:option==ui::UiControlId::DataWaterPollution?e.water:e.air;
                            set_web_data_hover(option==ui::UiControlId::DataNoise?"騒音指数":option==ui::UiControlId::DataWaterPollution?"水質汚染指数":"大気汚染指数",std::to_string(static_cast<int>(v*100))+" / 100");
                        } else if (web_hover_parcel != nullptr) {
                            const auto chunk = web_hover_parcel->chunk_index;
                            if (option == ui::UiControlId::DataLandValue &&
                                chunk < visual_land_value.chunks().size()) {
                                const auto use = std::min<std::size_t>(
                                    static_cast<std::size_t>(web_hover_parcel->land_use),
                                    land_use::LandValueUseCount - 1U);
                                const auto market_use = static_cast<land_use::LandValueUse>(use);
                                const auto price = visual_land_value.market_price_per_square_metre(
                                    chunk, market_use);
                                const auto price_return = visual_land_value.chunks()[chunk]
                                    .price_return[use] * 100.0;
                                const auto phase = visual_land_value.market_phase(chunk, market_use);
                                const std::array phase_labels{"安定", "好況", "バブル",
                                    "調整", "暴落", "恐慌", "回復"};
                                std::ostringstream value;
                                value << ui::format_money(price)
                                    << "/m² · " << (price_return >= 0.0 ? "+" : "")
                                    << std::fixed << std::setprecision(1) << price_return << "% · "
                                    << phase_labels[static_cast<std::size_t>(phase)];
                                set_web_data_hover("土地価格", value.str());
                            } else if (option == ui::UiControlId::DataDevelopment &&
                                chunk < visual_development.units().size()) {
                                const auto& pressure = visual_development.units()[chunk].pressure;
                                const auto value = std::accumulate(pressure.begin(),
                                    pressure.begin() + 4U, 0.0) / 4.0;
                                set_web_data_hover("開発圧力",
                                    std::to_string(static_cast<int>(std::lround(value * 100.0))) + "%");
                            } else if ((option == ui::UiControlId::DataPower ||
                                    option == ui::UiControlId::DataWater ||
                                    option == ui::UiControlId::DataSewage ||
                                    option == ui::UiControlId::DataUtilities) &&
                                chunk < utility_world.chunks().size()) {
                                const auto network = option == ui::UiControlId::DataWater ?
                                    ui::UtilityNetworkKind::Water :
                                    option == ui::UiControlId::DataSewage ?
                                        ui::UtilityNetworkKind::Sewage :
                                        ui::UtilityNetworkKind::Power;
                                auto value = utility_service_at(chunk, network);
                                if (road_distribution.enabled) {
                                    const auto road = graphics::pick_road_segment(road_source,cursor,18.0);
                                    const unsigned kind=network==ui::UtilityNetworkKind::Power ? 0U : network==ui::UtilityNetworkKind::Water ? 1U : 2U;
                                    if (road) value=parcel_buildings.road_utility_service(*road,std::array<double,3>{value,value,value})[kind];
                                }
                                set_web_data_hover(network == ui::UtilityNetworkKind::Power ?
                                        "電力供給率" : network == ui::UtilityNetworkKind::Water ?
                                            "上水供給率" : "下水処理率",
                                    std::to_string(static_cast<int>(std::lround(value * 100.0))) + "%");
                            } else if (option == ui::UiControlId::DataCivic &&
                                chunk < visual_civic.chunks().size()) {
                                const auto value = std::clamp(visual_civic.chunks()[chunk]
                                    .service_ratio[static_cast<std::size_t>(civic_service)], 0.0, 1.0);
                                set_web_data_hover("公共サービス供給率",
                                    std::to_string(static_cast<int>(std::lround(value * 100.0))) + "%");
                            } else if (option == ui::UiControlId::DataEconomy &&
                                chunk < visual_economy.chunks().size()) {
                                set_web_data_hover("経済活動",
                                    ui::format_compact_number(std::max(0.0,
                                        visual_economy.chunks()[chunk].economic_output)));
                            } else if (option == ui::UiControlId::DataFreight &&
                                chunk < visual_goods.chunks().size()) {
                                const auto& goods = visual_goods.chunks()[chunk];
                                set_web_data_hover("貨物流動",
                                    ui::format_compact_number(std::max(0.0,
                                        goods.freight_generated + goods.freight_received)));
                            }
                        }
                    }
                    if (!web_data_hover_visible && game_active && world_input_allowed &&
                        player_ui.screen == ui::UiScreen::City &&
                        terrain_visualization_mode == graphics::TerrainVisualizationMode::Contours) {
                        const auto elevation=terrain_heightfield.sample_height(cursor.x,cursor.y);
                        if (elevation.status == terrain::TerrainSampleStatus::Resident)
                            set_web_data_hover("標高",ui::format_precise_number(elevation.height,1U)+" m");
                    }
                    ui_timing_mark(4); // hover
                    std::uint32_t web_unlock_mask=0;
                    for (unsigned i=0;i<static_cast<unsigned>(game::UnlockId::Count);++i)
                        if (game_session.is_unlocked(static_cast<game::UnlockId>(i))) web_unlock_mask|=1U<<i;
                    // Asset publication explicitly invalidates this cache. Prices,
                    // upkeep, unlocks and distribution mode are the only live
                    // inputs to these catalogs; camera/time changes are not.
                    const std::array<double,6> web_catalog_key{scaled_construction_cost(1.0),
                        game_session.difficulty_config().maintenance_cost_multiplier,
                        visual_finance.config().capital_cost_per_road_reference_length,
                        visual_finance.config().road_maintenance_per_segment,
                        static_cast<double>(web_unlock_mask),road_distribution.enabled?1.0:0.0};
                    if (!web_construction_catalog_key || *web_construction_catalog_key!=web_catalog_key) {
                        ++web_construction_catalog_revision;
                        std::ostringstream direct_catalog;
                        direct_catalog << "[";
                        bool first_direct = true;
                        for (const auto& asset : growable_building_catalog.assets()) {
                            const auto spec = building::direct_building_spec(asset);
                            if (!spec) continue;
                            if (!first_direct) direct_catalog << ',';
                            first_direct = false;
                            direct_catalog << "{\"id\":\"" << json_escape(building::direct_building_key(asset.revision))
                                << "\",\"name\":\"" << json_escape(asset.document.name + (spec->completed_townhouse ? "（完成敷地・自転車付き）" : ""))
                                << "\",\"use\":" << static_cast<unsigned>(spec->use)
                                << ",\"price\":" << std::setprecision(17) << scaled_construction_cost(spec->base_cost)
                                << ",\"width\":" << spec->width << ",\"depth\":" << spec->depth << "}";
                        }
                        direct_catalog << ']';
                        std::ostringstream construction_catalog;
#if defined(METROPLEX_RMLUI_CONSTRUCTION_AVAILABLE)
                        std::vector<ui::RetainedConstructionQuote> rml_quotes;
#endif
                        construction_catalog << "{\"revision\":" << web_construction_catalog_revision << ",\"items\":[";
                        bool first_catalog_item = true;
                        const auto catalog_money = [](double value) {
                            return ui::format_money(std::max(0.0, value));
                        };
                        const auto append_catalog_item = [&](std::string_view id,
                            std::string_view feature, std::string_view category, bool available,
                            std::string price, std::string upkeep, std::string_view capacity,
                            std::string_view footprint, std::string_view condition) {
#if defined(METROPLEX_RMLUI_CONSTRUCTION_AVAILABLE)
                            rml_quotes.push_back({std::string(id),price,upkeep,std::string(condition),available,std::string(capacity),std::string(footprint)});
#endif
                            if (!first_catalog_item) construction_catalog << ',';
                            first_catalog_item = false;
                            construction_catalog << "{\"id\":\"" << json_escape(id)
                                << "\",\"feature\":\"" << json_escape(feature)
                                << "\",\"category\":\"" << json_escape(category)
                                << "\",\"available\":" << (available ? "true" : "false")
                                << ",\"price\":\"" << json_escape(price)
                                << "\",\"upkeep\":\"" << json_escape(upkeep)
                                << "\",\"capacity\":\"" << json_escape(capacity)
                                << "\",\"footprint\":\"" << json_escape(footprint)
                                << "\",\"condition\":\"" << json_escape(condition) << "\"}";
                        };
                        const auto unlocked = [&](game::UnlockId id) {
                            return game_session.is_unlocked(id);
                        };
                        const auto road_price = catalog_money(scaled_construction_cost(
                            visual_finance.config().capital_cost_per_road_reference_length /
                                corridor::road_construction_reference_length_metres)) + " / m";
                        const auto road_upkeep = catalog_money(
                            visual_finance.config().road_maintenance_per_segment) + "+ / month";
                        append_catalog_item("road.local", "roads", "local", true,
                            road_price, road_upkeep, "Local access", "By road width", "Grade and collision checked");
                        append_catalog_item("road.narrow","roads","local",true,
                            catalog_money(scaled_construction_cost(corridor::road_construction_cost_per_metre(
                                corridor::built_in_corridor_definition(corridor::BuiltInCorridorPreset::JapaneseOneLane).construction_rules.capital_cost_per_reference_length)))+" / m",
                            road_upkeep,"1 lane · 20 km/h","4.2 m","One-way; building access on both sides");
                        append_catalog_item("road.collector", "roads", "collector",
                            unlocked(game::UnlockId::Collector), road_price, road_upkeep,
                            "Collector capacity", "By road width", "Settlement milestone required");
                        append_catalog_item("road.arterial", "roads", "arterial",
                            unlocked(game::UnlockId::Arterial), road_price, road_upkeep,
                            "Arterial capacity", "By road width", "Settlement milestone required");
                        append_catalog_item("road.highway", "roads", "highway",
                            unlocked(game::UnlockId::Highway), road_price, road_upkeep,
                            "High capacity", "By road width", "Town milestone required");
                        const auto civic_price = catalog_money(
                            scaled_construction_cost(civic_facility_cost));
                        const auto civic_upkeep = [&](civic::CivicServiceType service) {
                            return catalog_money(civic_facility_base_upkeep(service) *
                                game_session.difficulty_config().maintenance_cost_multiplier) + " / month";
                        };
                        const bool civic_available = unlocked(game::UnlockId::CivicServices);
                        append_catalog_item("build.police", "build", "safety", civic_available,
                            civic_price, civic_upkeep(civic::CivicServiceType::Police), "500", "40 x 32 m", "Road within 3 m");
                        append_catalog_item("build.koban", "build", "safety", civic_available,
                            catalog_money(scaled_construction_cost(civic_facility_cost * civic::civic_archetype_multiplier(civic::CivicFacilityArchetype::Small))), catalog_money(civic_facility_base_upkeep(civic::CivicServiceType::Police) * civic::civic_archetype_multiplier(civic::CivicFacilityArchetype::Small) * game_session.difficulty_config().maintenance_cost_multiplier) + " / month", "100", "12 x 12 m", "Road within 3 m");
                        append_catalog_item("build.clinic", "build", "safety", civic_available,
                            catalog_money(scaled_construction_cost(civic_facility_cost * civic::civic_archetype_multiplier(civic::CivicFacilityArchetype::Small))), catalog_money(civic_facility_base_upkeep(civic::CivicServiceType::Healthcare) * civic::civic_archetype_multiplier(civic::CivicFacilityArchetype::Small) * game_session.difficulty_config().maintenance_cost_multiplier) + " / month", "100", "28 x 22 m", "Road within 3 m");
                        append_catalog_item("build.fire", "build", "safety", civic_available,
                            civic_price, civic_upkeep(civic::CivicServiceType::Fire), "500", "45 x 35 m", "Road within 3 m");
                        append_catalog_item("build.hospital", "build", "safety", civic_available,
                            civic_price, civic_upkeep(civic::CivicServiceType::Healthcare), "500", "90 x 70 m", "Road within 3 m");
                        append_catalog_item("build.school", "build", "education", civic_available,
                            civic_price, civic_upkeep(civic::CivicServiceType::Education), "500", "120 x 90 m", "Road within 3 m");
                        append_catalog_item("build.fireSmall", "build", "safety", civic_available,
                            catalog_money(scaled_construction_cost(civic_facility_cost * civic::civic_archetype_multiplier(civic::CivicFacilityArchetype::Small))),
                            catalog_money(civic_facility_base_upkeep(civic::CivicServiceType::Fire) * civic::civic_archetype_multiplier(civic::CivicFacilityArchetype::Small) * game_session.difficulty_config().maintenance_cost_multiplier) + " / month", "100", "25 x 20 m", "Road within 3 m");
                        append_catalog_item("build.nursery", "build", "education", civic_available,
                            catalog_money(scaled_construction_cost(civic_facility_cost * civic::civic_archetype_multiplier(civic::CivicFacilityArchetype::Small))),
                            catalog_money(civic_facility_base_upkeep(civic::CivicServiceType::Education) * civic::civic_archetype_multiplier(civic::CivicFacilityArchetype::Small) * game_session.difficulty_config().maintenance_cost_multiplier) + " / month", "100", "40 x 30 m", "Road within 3 m");
                        append_catalog_item("build.policeMajor", "build", "safety", civic_available,
                            catalog_money(scaled_construction_cost(civic_facility_cost * civic::civic_archetype_multiplier(civic::CivicFacilityArchetype::Major))),
                            catalog_money(civic_facility_base_upkeep(civic::CivicServiceType::Police) * civic::civic_archetype_multiplier(civic::CivicFacilityArchetype::Major) * game_session.difficulty_config().maintenance_cost_multiplier) + " / month", "2000", "80 x 60 m", "Road within 3 m");
                        append_catalog_item("build.fireMajor", "build", "safety", civic_available,
                            catalog_money(scaled_construction_cost(civic_facility_cost * civic::civic_archetype_multiplier(civic::CivicFacilityArchetype::Major))),
                            catalog_money(civic_facility_base_upkeep(civic::CivicServiceType::Fire) * civic::civic_archetype_multiplier(civic::CivicFacilityArchetype::Major) * game_session.difficulty_config().maintenance_cost_multiplier) + " / month", "2000", "70 x 50 m", "Road within 3 m");
                        append_catalog_item("build.hospitalMajor", "build", "safety", civic_available,
                            catalog_money(scaled_construction_cost(civic_facility_cost * civic::civic_archetype_multiplier(civic::CivicFacilityArchetype::Major))),
                            catalog_money(civic_facility_base_upkeep(civic::CivicServiceType::Healthcare) * civic::civic_archetype_multiplier(civic::CivicFacilityArchetype::Major) * game_session.difficulty_config().maintenance_cost_multiplier) + " / month", "2000", "150 x 110 m", "Road within 3 m");
                        append_catalog_item("build.schoolMajor", "build", "education", civic_available,
                            catalog_money(scaled_construction_cost(civic_facility_cost * civic::civic_archetype_multiplier(civic::CivicFacilityArchetype::Major))),
                            catalog_money(civic_facility_base_upkeep(civic::CivicServiceType::Education) * civic::civic_archetype_multiplier(civic::CivicFacilityArchetype::Major) * game_session.difficulty_config().maintenance_cost_multiplier) + " / month", "2000", "160 x 130 m", "Road within 3 m");
                        const auto direct_utility_upkeep = [&](double units) {
                            return catalog_money(units *
                                game_session.difficulty_config().maintenance_cost_multiplier) +
                                "+ / month";
                        };
                        append_catalog_item("build.power", "build", "utilities", true,
                            catalog_money(scaled_construction_cost(utility_facility_gameplay_spec(ui::UtilityFacilityKind::OilPowerPlant).construction_cost)), direct_utility_upkeep(2.0), "2,500", "300 x 240 m", "Road within 3 m");
                        append_catalog_item("build.radioMast", "build", "telecom", true,
                            catalog_money(scaled_construction_cost(1800.0)),direct_utility_upkeep(18.0),"2,000 bandwidth", "25 x 25 m", "1,200 m range; road and 5 power required");
                        append_catalog_item("build.telecomTower", "build", "telecom", true,
                            catalog_money(scaled_construction_cost(9000.0)),direct_utility_upkeep(75.0),"12,000 bandwidth", "60 x 60 m", "2,800 m range; road and 25 power required");
                        append_catalog_item("build.serverFarm", "build", "telecom", true,
                            catalog_money(scaled_construction_cost(18000.0)),direct_utility_upkeep(180.0),"10,000 backbone", "160 x 110 m", "Increases existing radio bandwidth; road and 120 power required");
                        append_catalog_item("build.nuclear", "build", "utilities", true,
                            catalog_money(scaled_construction_cost(utility_facility_gameplay_spec(ui::UtilityFacilityKind::NuclearPowerPlant).construction_cost)), direct_utility_upkeep(14.0), "20,000 power", "300 x 240 m", "Road within 3 m; reactor meltdown causes 6 months of fallout");
                        append_catalog_item("build.solar", "build", "utilities", true,
                            catalog_money(scaled_construction_cost(utility_facility_gameplay_spec(ui::UtilityFacilityKind::MegaSolar).construction_cost)), direct_utility_upkeep(2.0), "3,000 power", "240 x 200 m", "Flat clear ground; road within 3 m");
                        append_catalog_item("build.wind", "build", "utilities", true,
                            catalog_money(scaled_construction_cost(utility_facility_gameplay_spec(ui::UtilityFacilityKind::WindTurbine).construction_cost)), direct_utility_upkeep(4.0), "1,600 power", "40 x 40 m", "Flat clear ground; road within 3 m");
                        append_catalog_item("build.windLarge", "build", "utilities", true,
                            catalog_money(scaled_construction_cost(utility_facility_gameplay_spec(ui::UtilityFacilityKind::LargeWindTurbine).construction_cost)), direct_utility_upkeep(9.0), "6,000 power", "100 x 100 m", "Flat clear ground; road within 3 m");
                        append_catalog_item("build.intake", "build", "utilities", true,
                            catalog_money(scaled_construction_cost(2500)), direct_utility_upkeep(2), "100-2500", "30 x 25 m", "Dry shore; connect pipes");
                        append_catalog_item("build.well", "build", "utilities", true,
                            catalog_money(scaled_construction_cost(1250)), direct_utility_upkeep(1), "500", "12 x 12 m", "30m inland; connect pipes");
                        append_catalog_item("build.outfall", "build", "utilities", true,
                            catalog_money(scaled_construction_cost(2500)), direct_utility_upkeep(1), "2500", "30 x 25 m", "Dry shore; connect pipes");
                        append_catalog_item("build.lift", "build", "utilities", true,
                            catalog_money(scaled_construction_cost(1250)), direct_utility_upkeep(0.5), "-25% pipe cost / 100m", "14 x 12 m", "30m inland; connect pipes");
                        append_catalog_item("build.water", "build", "utilities", true,
                            catalog_money(scaled_construction_cost(utility_facility_gameplay_spec(ui::UtilityFacilityKind::WaterPlant).construction_cost)), direct_utility_upkeep(4.0), "2,500", "200 x 150 m", "Road within 3 m");
                        append_catalog_item("build.sewage", "build", "utilities", true,
                            catalog_money(scaled_construction_cost(utility_facility_gameplay_spec(ui::UtilityFacilityKind::SewagePlant).construction_cost)), direct_utility_upkeep(2.0), "2,500", "220 x 160 m", "Road within 3 m");
                        for (const auto& [id, kind, capacity] : std::array{
                            std::tuple{"build.waterTowerSmall", ui::UtilityFacilityKind::WaterTowerSmall, "Distribution"},
                            std::tuple{"build.waterTowerMedium", ui::UtilityFacilityKind::WaterTowerMedium, "Distribution"},
                            std::tuple{"build.waterTowerLarge", ui::UtilityFacilityKind::WaterTowerLarge, "Distribution"},
                            std::tuple{"build.sewageCompact", ui::UtilityFacilityKind::SewagePlantCompact, "1,000"}}) {
                            const auto spec = utility_facility_gameplay_spec(kind);
                            const auto [width, depth] = utility_facility_dimensions(kind);
                            append_catalog_item(id, "build", "utilities", true,
                                catalog_money(scaled_construction_cost(spec.construction_cost)), direct_utility_upkeep(spec.upkeep),
                                capacity, std::format("{:.0f} x {:.0f} m", width, depth), "Road within 3 m");
                        }
                        append_catalog_item("build.landfill", "build", "waste", true,
                            catalog_money(scaled_construction_cost(utility_facility_gameplay_spec(ui::UtilityFacilityKind::Landfill).construction_cost)), direct_utility_upkeep(55.0), "3,000 people", "200 x 160 m", "Cheap; lowers nearby civic quality");
                        append_catalog_item("build.incinerator", "build", "waste", true,
                            catalog_money(scaled_construction_cost(utility_facility_gameplay_spec(ui::UtilityFacilityKind::WasteIncinerator).construction_cost)), direct_utility_upkeep(180.0), "10,000 people + 100 power", "120 x 90 m", "High upkeep; smaller local penalty");
                        append_catalog_item("build.recycling", "build", "waste", true,
                            catalog_money(scaled_construction_cost(utility_facility_gameplay_spec(ui::UtilityFacilityKind::RecyclingCenter).construction_cost)), direct_utility_upkeep(90.0), "5,000 people", "100 x 80 m", "Low residual waste");
                        for (const auto& [id, kind] : std::array{
                            std::pair{"build.park", ui::UtilityFacilityKind::PocketPark},
                            std::pair{"build.districtPark", ui::UtilityFacilityKind::DistrictPark},
                            std::pair{"build.disasterPark", ui::UtilityFacilityKind::DisasterPark}}) {
                            const auto spec = utility_facility_gameplay_spec(kind);
                            const auto [width, depth] = utility_facility_dimensions(kind);
                            const auto amenity = ui::park_amenity(kind);
                            append_catalog_item(id, "build", "places", true,
                                catalog_money(scaled_construction_cost(spec.construction_cost)), direct_utility_upkeep(spec.upkeep),
                                std::format("+{:.0f}% nearby civic quality", amenity.civic_quality*100),
                                std::format("{:.0f} x {:.0f} m", width, depth),
                                std::format("Road within 3 m; {:.0f} m effect", amenity.radius));
                        }
                        append_catalog_item("build.plaza", "build", "places", true,
                            catalog_money(scaled_construction_cost(utility_facility_gameplay_spec(ui::UtilityFacilityKind::StationPlaza).construction_cost)), direct_utility_upkeep(12.0), "+12% passenger access", "70 x 45 m", "Road within 3 m; 120 m effect");
                        const auto utility_line_upkeep = std::format("{}+ / month", ui::format_money(
                            0.35 * game_session.difficulty_config().maintenance_cost_multiplier));
                        append_catalog_item("utility.line.power", "build", "networks", true,
                            std::format("{} / m", catalog_money(scaled_construction_cost(4.0))),
                            utility_line_upkeep, "10,000", road_distribution.enabled ? "Road districts; endpoints within 12 m" : "24 m direct + building relay",
                            road_distribution.enabled ? "Connect separate districts with trunk endpoints beside surface roads" : "Connect a power source to the first building cluster");
                        append_catalog_item("utility.line.water", "build", "networks", true,
                            std::format("{} / m", catalog_money(scaled_construction_cost(2.5))),
                            utility_line_upkeep, "10,000", road_distribution.enabled ? "Road districts; endpoints within 12 m" : "20 m coverage band",
                            "Click to place each endpoint beside its district road");
                        append_catalog_item("utility.line.sewage", "build", "networks", true,
                            std::format("{} / m", catalog_money(scaled_construction_cost(2.5))),
                            utility_line_upkeep, "10,000", road_distribution.enabled ? "Road districts; endpoints within 12 m" : "20 m coverage band",
                            "Click to place each endpoint beside its district road");
                        const bool rail_available = unlocked(game::UnlockId::Rail);
                        const auto append_rail_track = [&](std::string_view id, double price,
                            std::string_view capacity, std::string_view footprint) {
                            append_catalog_item(id, "transport", "track", rail_available,
                                catalog_money(scaled_construction_cost(price)) + " / m",
                                "Included in rail operations", capacity, footprint,
                                "Length, grade and collision checked");
                        };
                        append_rail_track("rail.track.double", 170.0, "2 tracks", "8.8 m wide");
                        append_rail_track("rail.track.single", 85.0, "1 track", "3.4 m wide");
                        append_rail_track("rail.track.quad", 340.0, "4 tracks", "13.2 m wide");
                        append_rail_track("rail.track.elevated", 140.0, "1 track", "3.4 m wide");
                        append_rail_track("rail.track.subway", 180.0, "1 track", "3.4 m wide");
                        append_catalog_item("rail.station.local", "transport", "station",
                            rail_available,
                            catalog_money(scaled_construction_cost(
                                rail_local_station_construction_cost)),
                            "Included in rail operations", "3 cars / 2 platforms / 2 tracks",
                            "75 x 22 m", "Clear station site required");
                        append_catalog_item("rail.station.central", "transport", "station",
                            rail_available,
                            catalog_money(scaled_construction_cost(
                                rail_central_station_construction_cost)),
                            "Included in rail operations", "10 cars / 2 platforms / 4 tracks",
                            "220 x 38 m", "Clear station site required");
                        append_catalog_item("rail.station.island", "transport", "station",
                            rail_available,
                            catalog_money(scaled_construction_cost(rail_station_cost_for_layout(
                                rail::RailStationLayout::IslandTwoTrack, 65.0))) + "〜",
                            "Included in rail operations", "8 cars by default / 1 platform / 2 tracks",
                            "Approximately 238 x 25 m including ramps and forecourts",
                            "Clear station site required");
                        append_catalog_item("rail.depot", "transport", "station", rail_available,
                            catalog_money(scaled_construction_cost(rail_depot_construction_cost)),
                            "Included in rail operations", "8 trainsets", "104 x 29 m",
                            "Place first; connect its throat afterward");
                        append_catalog_item("rail.service.local", "transport", "service", rail_available,
                            "0円", "Train operating cost", "Initial 1 trainset", "Existing track", "Two stations and a depot required");
                        append_catalog_item("rail.service.rapid", "transport", "service",
                            unlocked(game::UnlockId::RapidRail), "0円", "Train operating cost",
                            "Initial 1 trainset", "Existing track", "Town milestone required");
                        construction_catalog << "]}";
                        cached_web_direct_catalog=direct_catalog.str();
                        cached_web_construction_catalog=construction_catalog.str();
#if defined(METROPLEX_RMLUI_CONSTRUCTION_AVAILABLE)
                        ui_timing_mark(5); // catalog build
                        if(rml_construction)rml_construction->set_catalog(std::move(rml_quotes));
                        ui_timing_mark(6); // Rml catalog setter
#endif
                        web_construction_catalog_key=web_catalog_key;
                    }
                    const double web_waste_generated =
                        static_cast<double>(utility_world.total_population());
                    const double web_waste_capacity = (solid_waste.landfill_per_day + solid_waste.incinerator_per_day) /
                        simulation::waste_tonnes_per_resident_day;
                    const auto web_road_grid_layout = road_tool.grid_layout();
                    const auto normalized_degrees = [](double radians) {
                        double degrees = std::fmod(radians * 180.0 /
                            std::numbers::pi_v<double>, 360.0);
                        if (degrees < 0.0) degrees += 360.0;
                        return degrees;
                    };
                    const bool web_regional_rotatable =
                        regional_transport_tool == static_cast<int>(transport::RegionalTransportKind::Airfield) ||
                        regional_transport_tool == static_cast<int>(transport::RegionalTransportKind::CargoPort) ||
                        regional_transport_tool == static_cast<int>(transport::RegionalTransportKind::RegionalAirport);
                    const bool web_rotatable_placement = prop_mode || civic_placement_mode ||
                        utility_facility_mode || web_rail_station_active || web_rail_depot_active || web_regional_rotatable;
                    const double web_placement_rotation = prop_mode ? prop_rotation : utility_facility_mode ?
                        utility_facility_rotation : web_rail_station_active || web_rail_depot_active ?
                            rail_placement_rotation : web_regional_rotatable ?
                                (regional_transport_rotation_manual ? regional_transport_rotation : regional_transport_effective_rotation) :
                                civic_placement_rotation;
                    ui_timing_mark(5); // catalog and post-catalog setup
                    std::ostringstream problem_json;
                    problem_json << '[';
                    if (player_ui.screen == ui::UiScreen::City && !photo_mode && !train_cab_view) {
                        const auto aspect=static_cast<double>(window.width())/std::max(1U,window.height());
                        const auto rows=camera.clip_rows(aspect);
                        std::array<std::uint64_t,24> marker_key{{parcel_buildings.metrics().state_hash,
                            parcel_buildings.road_utility_revision(),utility_tick,terrain_heightfield.render_content_hash(),
                            std::bit_cast<std::uint64_t>(camera.center_x),std::bit_cast<std::uint64_t>(camera.center_y),
                            std::bit_cast<std::uint64_t>(aspect)}};
                        for (std::size_t i=0;i<rows.size();++i) marker_key[7+i]=std::bit_cast<std::uint32_t>(rows[i]);
                        marker_key[23]=news_session_revision;
                        static std::array<std::uint64_t,24> previous_marker_key{};
                        static bool marker_cache_valid=false;
                        static std::vector<ui::BuildingProblemMarker> markers;
                        if (!marker_cache_valid || !parcel_buildings.spatial_revision() || previous_marker_key!=marker_key) {
                            markers=ui::building_problem_markers(parcel_buildings,parcel_development_inputs,
                                camera,terrain_heightfield,aspect);
                            previous_marker_key=marker_key;marker_cache_valid=true;
                        }
                        for (std::size_t i = 0; i < markers.size(); ++i) {
                            const auto& marker = markers[i];
                            if (i) problem_json << ',';
                            problem_json << "{\"id\":" << marker.building.id << ",\"generation\":" << marker.building.generation
                                << ",\"x\":" << marker.x << ",\"y\":" << marker.y << ",\"kind\":" << marker.kind
                                << ",\"worldX\":" << marker.world_x << ",\"worldY\":" << marker.world_y << ",\"worldZ\":" << marker.world_z
                                << ",\"scale\":" << std::clamp(1.0 - std::log2(std::max(1.0, camera.world_height / 120.0)) * 0.09, 0.76, 1.0)
                                << ",\"count\":" << marker.count << ",\"text\":\"" << json_escape(ui::building_problem_text(marker.kind)) << "\"}";
                        }
                    }
                    problem_json << ']';
                    ui_timing_mark(7); // markers
                    snapshot << "{\"type\":\"snapshot\",\"protocolVersion\":1"
                        << ",\"loading\":{\"active\":" << (startup_loading_active ? "true" : "false")
                        << ",\"progress\":" << startup_loading_progress << '}'
                        << ",\"terrainVisualization\":{\"mode\":\"" <<
                            (terrain_visualization_mode==graphics::TerrainVisualizationMode::Contours?"Contours":
                             terrain_visualization_mode==graphics::TerrainVisualizationMode::Heatmap?"Heatmap":"None") << "\"}"
                        << ",\"buildingProblems\":" << problem_json.str()
                        << ",\"cityActive\":" << (player_ui.screen == ui::UiScreen::City && !photo_mode && !train_cab_view ? "true" : "false")
                        << ",\"externalConnected\":" <<
                            (std::any_of(road_source.segments().begin(),road_source.segments().end(),
                                [](const auto& road) { return road.capacity > 0.0; }) &&
                             std::any_of(visual_goods.gateways().begin(),visual_goods.gateways().end(),
                                [](const auto& gateway) { return gateway.enabled; }) ? "true" : "false")
                        << ",\"audioReady\":" << (audio_backend.ready() ? "true" : "false")
                        << ",\"capabilities\":{\"modularTransportUi\":true,\"constructionCatalog\":true}"
                        ;
                    const bool include_web_construction_catalog=web_construction_catalog_sent!=web_construction_catalog_revision ||
                        web_direct_selection_sent!=direct_building_selection;
                    if (include_web_construction_catalog)
                        snapshot << ",\"directConstruction\":{\"selectedId\":\"" << json_escape(direct_building_selection)
                            << "\",\"items\":" << cached_web_direct_catalog << "}"
                            << ",\"constructionCatalog\":" << cached_web_construction_catalog;
                    // Route-sheet 種類 dropdown: one entry per catalog formation.
                    // The catalog is a compile-time table, so the text is built
                    // once and sent with every snapshot (a few hundred bytes).
                    static const std::string web_rail_vehicle_catalog = [] {
                        std::ostringstream catalog;
                        catalog << '[';
                        bool first = true;
                        for (const auto& spec : rail::rail_vehicle_types()) {
                            if (spec.freight) continue;
                            for (const auto cars : spec.car_counts) {
                                if (!first) catalog << ',';
                                first = false;
                                catalog << "{\"vehicleType\":\"" << json_escape(spec.id) << "\""
                                    << ",\"cars\":" << cars
                                    << ",\"label\":\"" << json_escape(std::format("{}-{}", spec.label_ja, cars)) << "\""
                                    << ",\"labelEn\":\"" << json_escape(std::format("{}-{}", spec.label_en, cars)) << "\""
                                    << ",\"capacity\":" << rail::rail_vehicle_capacity(spec, cars)
                                    << ",\"lengthMetres\":" << rail::rail_vehicle_formation_length(spec, cars) << '}';
                            }
                        }
                        catalog << ']';
                        return catalog.str();
                    }();
                    snapshot << ",\"railVehicleCatalog\":" << web_rail_vehicle_catalog;
                    snapshot
                        << ui::experience_snapshot_members(game_session)
                        << ",\"waste\":{\"generated\":" << web_waste_generated
                        << ",\"capacity\":" << web_waste_capacity
                        << ",\"serviceRatio\":" << (web_waste_generated <= 0.0 ? 1.0 :
                            std::clamp(solid_waste.disposed_per_day /
                                (web_waste_generated * simulation::waste_tonnes_per_resident_day), 0.0, 1.0)) << "}"
                        << ",\"unlocks\":{\"collector\":" <<
                            (game_session.is_unlocked(game::UnlockId::Collector) ? "true" : "false")
                        << ",\"arterial\":" <<
                            (game_session.is_unlocked(game::UnlockId::Arterial) ? "true" : "false")
                        << ",\"industrial\":" <<
                            (game_session.is_unlocked(game::UnlockId::Industrial) ? "true" : "false")
                        << ",\"industrialReason\":\"" << json_escape(industrial_unlock_message()) << "\""
                        << ",\"civic\":" <<
                            (game_session.is_unlocked(game::UnlockId::CivicServices) ? "true" : "false")
                        << ",\"rail\":" <<
                            (game_session.is_unlocked(game::UnlockId::Rail) ? "true" : "false")
                        << ",\"highway\":" <<
                            (game_session.is_unlocked(game::UnlockId::Highway) ? "true" : "false")
                        << ",\"rapidRail\":" <<
                            (game_session.is_unlocked(game::UnlockId::RapidRail) ? "true" : "false")
                        << "}"
                        << ",\"difficulty\":\"" <<
                            (game_session.rules().difficulty == game::Difficulty::Easy ? "Easy" :
                                game_session.rules().difficulty == game::Difficulty::Hard ? "Hard" : "Normal") << "\""
                        << ",\"constructionCostMultiplier\":" <<
                            game_session.difficulty_config().construction_cost_multiplier
                        << ",\"maintenanceCostMultiplier\":" <<
                            game_session.difficulty_config().maintenance_cost_multiplier
                        << ",\"population\":" << hud.population;
                    app::append_save_library_snapshot(snapshot, {
                        .screen = player_ui.screen,
                        .saved_game_available = player_ui.saved_game_available,
                        .load = {load_status_revision, load_status_state, load_status_message, load_status_detail},
                        .save = {save_status_revision, save_status_state, save_status_message, save_status_detail},
                        .reset = {reset_status_revision, reset_status_state, reset_status_message, reset_status_detail},
                        .catalog_revision = web_save_catalog_revision,
                        .include_catalog = include_web_save_catalog,
                        .entries = include_web_save_catalog ? std::span<const shipping::CitySaveCatalogEntry>{save_manager.catalog()} :
                            std::span<const shipping::CitySaveCatalogEntry>{},
                    });
                    snapshot << ",\"newWorld\":{\"active\":"
                        << (player_ui.screen == ui::UiScreen::NewGameSetup ? "true" : "false");

                    snapshot << ",\"presetId\":\"" << app::new_world::presets[pending_terrain_preset_index()].id
                        << "\",\"presets\":[";
                    for(std::size_t index=0;index<app::new_world::presets.size();++index) {
                        if(index)snapshot<<',';
                        const auto& preset=app::new_world::presets[index];
                        snapshot<<"{\"id\":\""<<preset.id<<"\",\"name\":\""<<json_escape(std::string(preset.name))<<"\"}";
                    }
                    const auto& creation=new_world_creation.status();
                    snapshot<<"],\"defaultCityName\":\"Metroplex\",\"creating\":"<<(new_world_creation.creating()?"true":"false")
                        <<",\"createStatus\":{\"requestId\":\""<<json_escape(creation.request_id)<<"\",\"state\":\""<<creation.state
                        <<"\",\"message\":\""<<json_escape(creation.message)<<"\",\"errorCode\":\""<<app::new_world::error_name(creation.error)
                        <<"\",\"cityId\":\""<<json_escape(creation.city_id)<<"\",\"revision\":"<<creation.revision<<'}';
                    snapshot
                        << ",\"mode\":\"" << (demo_build ? "Demo" : "Standard") << "\""
                        << ",\"terrain\":\"" << terrain_fixture_name(pending_terrain_config.fixture,
                            pending_terrain_config.generator_version,
                            pending_terrain_config.blueprint_preset) << "\""
                        << ",\"terrainGenerator\":" << pending_terrain_config.generator_version
                        << ",\"blueprintPreset\":\"" <<
                            (pending_terrain_config.blueprint_preset ==
                                terrain::TerrainBlueprintPreset::LakesideBasin ?
                                "LakesideBasin" :
                            pending_terrain_config.blueprint_preset ==
                                terrain::TerrainBlueprintPreset::MountainBasin ?
                                "MountainBasin" : "RiverTerrace") << "\""
                        << ",\"seed\":" << pending_terrain_config.seed
                        << ",\"seedText\":\"" <<
                            (terrain::terrain_fixture_is_japan(pending_terrain_config.fixture) ?
                                "固定 / Fixed" : std::to_string(pending_terrain_config.seed)) << "\"";
                    if (new_world_terrain_preview != nullptr) {
                        snapshot << ",\"preview\":{\"revision\":\""
                            << std::format("{:016x}", new_world_terrain_preview->state_hash) << "\""
                            << ",\"width\":" << new_world_terrain_preview->width
                            << ",\"height\":" << new_world_terrain_preview->height
                            << ",\"cells\":\"" << new_world_terrain_preview->encoded_cells << "\""
                            << ",\"startU\":" << new_world_terrain_preview->start_u
                            << ",\"startV\":" << new_world_terrain_preview->start_v
                            << ",\"waterFraction\":" << new_world_terrain_preview->water_fraction
                            << ",\"buildableFraction\":" << new_world_terrain_preview->buildable_fraction
                            << ",\"challengingFraction\":" << new_world_terrain_preview->challenging_fraction
                            << ",\"steepFraction\":" << new_world_terrain_preview->steep_fraction
                            << ",\"relief\":" << new_world_terrain_preview->relief
                            << '}';
                    }
                    snapshot
                        << ",\"difficulty\":\"" <<
                            (pending_game_difficulty == game::Difficulty::Easy ? "Easy" :
                                pending_game_difficulty == game::Difficulty::Hard ? "Hard" : "Normal") << "\""
                        << ",\"startPreset\":\"" <<
                            (pending_rail_ready_start ? "RailReady" : "Empty") << "\""
                        << ",\"waterLevel\":" << pending_terrain_config.water_level
                        << ",\"waterEnabled\":"
                        << (pending_terrain_config.fixture == terrain::TerrainFixture::Flat ? "false" : "true")
                        << ",\"waterAdjustable\":"
                        << (pending_terrain_config.fixture != terrain::TerrainFixture::Flat &&
                            !terrain::terrain_fixture_is_japan(pending_terrain_config.fixture) &&
                            pending_terrain_config.fixture != terrain::TerrainFixture::Natural &&
                            !terrain::terrain_generator_is_japanese_coast(pending_terrain_config.generator_version) &&
                            !terrain::terrain_generator_is_blueprint(pending_terrain_config.generator_version) ? "true" : "false")
                        << ",\"tutorialEnabled\":" << (pending_tutorial_enabled ? "true" : "false")
                        << ",\"tutorialCourse\":\"" <<
                            (pending_tutorial_course == game::TutorialCourse::FirstSteps ? "基本操作" :
                                pending_tutorial_course == game::TutorialCourse::CityFoundation ? "都市基盤" :
                                "はじめての都市") << "\""
                        << "}"
                        << ",\"settings\":{\"active\":"
                        << (player_ui.screen == ui::UiScreen::Settings ? "true" : "false")
                        << ",\"language\":\"" << shipping_settings.language << "\""
                        << ",\"graphics\":\""
                        << shipping::graphics_preset_name(shipping_settings.graphics)
                        << "\",\"vsync\":" << (shipping_settings.vsync ? "true" : "false")
                        << ",\"fullscreen\":" << (window.fullscreen() ? "true" : "false")
                        << ",\"cinematicLens\":" << (shipping_settings.cinematic_lens ? "true" : "false")
                        << ",\"frameRate\":" << shipping_settings.frame_rate_limit
                        << ",\"renderScaleActual\":" << renderer.frame_metrics().render_scale
                        << ",\"dynamicResolutionTargetActualMs\":" << renderer.adaptive_resolution_target_ms()
                        << ",\"performanceOverlay\":" << (shipping_settings.performance_overlay ? "true" : "false")
                        << ",\"panSpeed\":" << shipping_settings.pan_speed
                        << ",\"zoomSpeed\":" << shipping_settings.zoom_speed
                        << ",\"cameraDistanceLimit\":" << (shipping_settings.camera_distance_limit ? "true" : "false")
                        << ",\"edgeScroll\":" << (shipping_settings.edge_scroll ? "true" : "false")
                        << ",\"muted\":" << (shipping_settings.muted ? "true" : "false")
                        << ",\"masterVolume\":" << shipping_settings.master_volume
                        << ",\"effectsVolume\":" << shipping_settings.effects_volume
                        << ",\"ambientVolume\":" << shipping_settings.ambient_volume
                        << ",\"musicVolume\":" << shipping_settings.music_volume
                        << ",\"autosaveSeconds\":" << shipping_settings.autosave_interval_seconds
                        << ",\"width\":" << window.width()
                        << ",\"height\":" << window.height()
                        << "}"
                        << ",\"credits\":{\"active\":"
                        << (player_ui.screen == ui::UiScreen::Credits ? "true" : "false")
                        << ",\"version\":\"" << json_escape(shipping::build_version)
                        << "\",\"commit\":\"" << json_escape(METROPLEX_BUILD_COMMIT)
                        << "\",\"dirty\":\"" << json_escape(METROPLEX_BUILD_DIRTY)
                        << "\",\"status\":\"" << json_escape(support_action_status) << "\"}"
                        << ",\"demoEnding\":{\"active\":"
                        << (player_ui.screen == ui::UiScreen::DemoEnding ? "true" : "false")
                        << "}"
                        << ",\"demoClock\":{\"active\":"
                        << (game_active && game_session.rules().mode == game::GameMode::Demo ? "true" : "false")
                        << ",\"remainingSeconds\":" << game_session.demo_remaining_seconds()
                        << "}"
                        << ",\"cityName\":\"" << json_escape(game_session.rules().city_name) << "\""
                        << ",\"cash\":" << visual_finance.available_construction_cash()
                        << ",\"revenue\":" << hud.revenue
                        << ",\"expenses\":" << hud.expenses
                        << ",\"speed\":" << static_cast<unsigned int>(hud.speed)
                        << ",\"performance\":{\"visible\":"
                        << (shipping_settings.performance_overlay && ui_screenshot_path.empty() ? "true" : "false")
                        << ",\"fps\":" << (smoothed_frame_seconds > 0.0 ?
                            1.0 / smoothed_frame_seconds : 0.0)
                        << ",\"cpuMs\":" << previous_render_metrics.cpu_submission_ms
                        << ",\"gpuMs\":" << previous_render_metrics.gpu_frame_ms
                        << ",\"simulationMs\":" << previous_simulation_ms
                        << ",\"frameMs\":" << raw_frame_delta * 1000.0
                        << ",\"frameCapMs\":" << previous_frame_phases.frame_cap_ms
                        << ",\"gpuWaitMs\":" << previous_render_metrics.input_frame_wait_ms
                        << ",\"effectiveSpeed\":" << simulation_speed_meter.effective()
                        << ",\"requestedSpeed\":" << simulation_speed_meter.requested()
                        << ",\"speedPercent\":" << simulation_speed_meter.percent()
                        << ",\"speedReady\":" << (simulation_speed_meter.ready() ? "true" : "false")
                        << ",\"drawCalls\":" << previous_render_metrics.scene_draw_calls
                        << ",\"cameraX\":" << camera.eye_position()[0]
                        << ",\"cameraY\":" << camera.eye_position()[1]
                        << ",\"cameraZ\":" << camera.eye_position()[2]
                        << ",\"targetX\":" << camera.center_x
                        << ",\"targetY\":" << camera.target_height
                        << ",\"targetZ\":" << camera.center_y
                        << ",\"worldHeight\":" << camera.world_height
                        << ",\"zoomBand\":\"" << graphics::metro_zoom_band_name(stable_metro_band) << "\""
                        << ",\"terrainPages\":" << terrain_cache.pages().size()
                        << ",\"nearGrassTufts\":" << near_grass_metrics.tufts
                        << ",\"nearGrassVertices\":" << near_grass_vertex_count
                        << ",\"overviewReady\":" << (graphics::metro_overview_ready_for_view(
                            metro_overview_hash, metro_overview.bounds,
                            metro_ground_fallback_hash, metro_ground_fallback.bounds,
                            camera, window.width(), window.height()) ? "true" : "false")
                        << ",\"cameraYawDegrees\":" << normalized_degrees(camera.yaw)
                        << ",\"cameraPitchDegrees\":" << normalized_degrees(camera.pitch)
                        << ",\"placementActive\":" << (web_rotatable_placement ? "true" : "false")
                        << ",\"placementDegrees\":" << normalized_degrees(web_placement_rotation)
                        << "}"
                        << ",\"selectedTrain\":" << selected_train_json.str()
                        << ",\"cabView\":" << (train_cab_view ? "true" : "false")
                        << ",\"cabAvailable\":" << (select_cab_pose().has_value() ? "true" : "false")
                        << ",\"cabSpeedKmh\":" << train_cab_speed_kmh
                        << ",\"cabSignalHeld\":" << (train_cab_current_pose &&
                            train_cab_current_pose->signal_held ? "true" : "false")
                        << ",\"cabAuthorityMetres\":" << (train_cab_current_pose &&
                            std::isfinite(train_cab_current_pose->movement_authority_metres) ?
                            train_cab_current_pose->movement_authority_metres : -1.0)
                        << ",\"cabServiceId\":" << (train_cab_current_pose ?
                            train_cab_current_pose->service_id : 0U)
                        << ",\"cabSpeedLimitKmh\":" << (train_cab_current_pose ?
                            train_cab_current_pose->speed_limit_kmh : 0.0)
                        << ",\"cabNextStation\":\"" << json_escape(cab_next_station_name) << "\""
                        << ",\"cabNextStationMetres\":" << (train_cab_current_pose ?
                            train_cab_current_pose->distance_to_next_station_metres : 0.0)
                        << ",\"cabDwelling\":" << (train_cab_current_pose &&
                            train_cab_current_pose->dwelling ? "true" : "false")
                        << ",\"cabStopErrorMetres\":" << (train_cab_current_pose ?
                            train_cab_current_pose->station_stop_error_metres : 0.0)
                        << ",\"pauseMenuOpen\":" << (web_pause_menu_open ? "true" : "false")
                        << ",\"dataPanelOpen\":" << (player_ui.data_panel_open ? "true" : "false")
                        << ",\"infoOverlayOpacity\":" << shipping_settings.info_overlay_opacity
                        << ",\"overviewActive\":" << (player_ui.overview_active ? "true" : "false")
                        << ",\"highResolution\":" << (camera.high_resolution ? "true" : "false")
                        << ",\"photoMode\":" << (photo_mode ? "true" : "false")
                        << ",\"capturePresentation\":" << (!native_glass_ui_capture && !ui_screenshot_path.empty() &&
                            ui_screenshot_view != L"inspector" ? "true" : "false")
                        << ",\"visualInspector\":" << app::visual_inspector_json(visual_tuning,
                            visual_inspector_revision, visual_inspector_request_id, visual_inspector_status,
                            &effective_visual_tuning, shipping::graphics_preset_name(shipping_settings.graphics))
                        << ",\"gpuBudget\":{\"measured\":" << (renderer.gpu_budget_status().measured ? "true" : "false")
                        << ",\"milliseconds\":" << renderer.gpu_budget_status().ema_ms
                        << ",\"tier\":" << renderer.gpu_budget_status().tier
                        << ",\"detailScale\":" << renderer.gpu_budget_status().detail_scale
                        << ",\"materialScale\":" << renderer.gpu_budget_status().material_scale
                        << ",\"postScale\":" << renderer.gpu_budget_status().post_scale
                        << ",\"shadowCascades\":" << renderer.gpu_budget_status().shadow_cascades << '}'
                        << ",\"buildingPlacement\":" << web_building_placement
                        << ",\"buildingTenants\":" << web_building_tenants.str()
                        << ",\"infrastructurePlans\":" << web_infrastructure_plans.str()
                        << ",\"municipalLand\":" << web_municipal_land.str()
                        << ",\"disasters\":{\"events\":" << disasters.events().size()
                        << ",\"roads\":" << disasters.closed_roads().size()
                        << ",\"rail\":" << disasters.stopped_services().size()
                        << ",\"power\":" << disasters.disabled_generators().size()
                        << ",\"rubble\":" << disasters.rubble().size()
                        << ",\"generators\":" << power_network.generators().size()
                        << ",\"epidemics\":" << web_epidemics.str()
                        << ",\"nuclearReactors\":" << web_nuclear_reactors.str()
                        << ",\"activeMeltdowns\":" << web_active_meltdowns
                        << ",\"generatorHealth\":" << web_generator_health
                        << ",\"generatorAgeYears\":" << web_generator_age_years
                        << ",\"failedGenerators\":" << web_generator_failed
                        << ",\"ratedGeneration\":" << web_generator_capacity
                        << ",\"availableGeneration\":" << power_network.metrics().available_generation
                        << ",\"costs\":[" << web_disaster_costs[0] << ',' << web_disaster_costs[1] << ','
                            << web_disaster_costs[2] << ',' << web_disaster_costs[3] << ']'
                        << ",\"status\":\"" << json_escape(disaster_status) << "\"}"
                        << ",\"musicPlayer\":{\"automatic\":" << (music_player.is_automatic() ? "true" : "false")
                        << ",\"paused\":" << (audio_system.music_paused() ? "true" : "false")
                        << ",\"track\":" << static_cast<unsigned>(audio_system.diagnostics().music_state) << "}";
                    static std::uint64_t cached_industry_epoch = ~0ULL;
                    static std::uint64_t cached_industry_tick = ~0ULL;
                    static std::array<double, economy::FirmSectorCount> cached_industry_taxes{};
                    static std::string cached_industry_json;
                    const std::array<double, economy::FirmSectorCount> current_industry_taxes{
                        visual_finance.revenue().categories[1],
                        visual_finance.revenue().categories[2],
                        visual_finance.revenue().categories[6]};
                    if (cached_industry_json.empty() ||
                        cached_industry_epoch != resident_landscape_epoch ||
                        cached_industry_tick != utility_tick ||
                        cached_industry_taxes != current_industry_taxes) {
                        cached_industry_epoch = resident_landscape_epoch;
                        cached_industry_tick = utility_tick;
                        cached_industry_taxes = current_industry_taxes;
                        cached_industry_json = app::industry_snapshot_json(visual_economy, current_industry_taxes);
                    }
                    snapshot
                        << ",\"industryEconomy\":" << cached_industry_json
                        << ",\"photoAutofocus\":" << (photo_autofocus ? "true" : "false")
                        << ",\"photoDepth\":" << photo_manual_depth
                        << ",\"photoRange\":" << photo_sharp_range
                        << ",\"photoBlur\":" << photo_blur
                        << ",\"photoGrade\":" << photo_grade
                        << ",\"photoMinutes\":" << graphics::wrap_hour(forced_time_of_day.value_or(solar_clock.hour)) * 60.0F
                        << ",\"photoTimeRunning\":" << (forced_time_of_day ? "false" : "true")
                        << ",\"photoWeather\":\"" << (weather_state == graphics::WeatherState::Snow ? "Snow" :
                            weather_state == graphics::WeatherState::Rain ? "Rain" : "Clear") << "\""
                        << ",\"proCamera\":{\"fov\":" << camera.vertical_fov * 57.29577951308232
                        << ",\"yaw\":" << normalized_degrees(camera.yaw)
                        << ",\"pitch\":" << normalized_degrees(camera.pitch)
                        << ",\"height\":" << camera.world_height
                        << ",\"maximumHeight\":" << camera_maximum_world_height() << '}'
                        << ",\"propCount\":" << placed_props.size()
                        << ",\"propValid\":" << (prop_preview_valid ? "true" : "false")
                        << ",\"propRowMode\":" << (prop_row_mode ? "true" : "false")
                        << ",\"propSpacing\":" << prop_spacing
                        << ",\"propAlignRow\":" << (prop_align_row ? "true" : "false")
                        << ",\"propRowStarted\":" << (prop_row_start ? "true" : "false")
                        << ",\"propPreviewCount\":" << prop_candidates.size()
                        << ",\"propRotationDegrees\":" << normalized_degrees(prop_rotation)
                        << ",\"activeTool\":\"" << ui::tool_name(player_ui.tool) << "\""
                        << ",\"roadDistribution\":" << (road_distribution.enabled ? "true" : "false")
                        << ",\"utilityImportEnabled\":" << (road_distribution.import_enabled ? "true" : "false")
                        << ",\"utilityImportReady\":" << (road_distribution.import_node &&
                            std::any_of(power_network.generators().begin(), power_network.generators().end(),
                                [&](const auto& source) { return source.id == road_distribution.import_sources[0] && source.enabled; }) ? "true" : "false")
                        << ",\"utilityImportCapacity\":" << utilities::starter_import_capacity
                        << ",\"utilityImportFee\":" << utilities::starter_import_monthly_fee * game_session.difficulty_config().maintenance_cost_multiplier
                        << ",\"utilityDistrictCount\":" << road_distribution_layout.districts().size()
                        << ",\"utilityManagement\":" << utility_management_snapshot()
                        << ",\"environmentUpdateMs\":" << city_environment.update_ms
                        << ",\"environmentCells\":" << city_environment.field.cell_count()
                        << ",\"activeDataView\":\"" << json_escape(
                            player_ui.category == ui::BuildCategory::Data ?
                                ui::ui_control_name(player_ui.active_option) :
                            player_ui.category == ui::BuildCategory::Utilities &&
                                utility_mode != UtilityMode::Road ?
                                ui::ui_control_name(utility_data_control_for_mode(utility_mode)) :
                                std::string_view{}) << "\""
                        << ",\"dataHover\":{\"visible\":"
                            << (web_data_hover_visible ? "true" : "false")
                        << ",\"label\":\"" << json_escape(web_data_hover_label)
                        << "\",\"value\":\"" << json_escape(web_data_hover_value) << "\"}"
                        << ",\"stationExtension\":{\"available\":" << (player_ui.station_extension_available ? "true" : "false")
                        << ",\"canExtend\":" << (player_ui.station_extension_available &&
                            std::none_of(rail_network.stations().begin(), rail_network.stations().end(),
                                [&](const auto& station) { return station.id == world_selection.current().id &&
                                    station.layout == rail::RailStationLayout::IslandTwoTrack; }) ? "true" : "false")
                        << ",\"id\":" << (player_ui.station_extension_available ? world_selection.current().id : 0U)
                        << ",\"currentLength\":" << player_ui.station_platform_length
                        << ",\"currentCars\":" << (player_ui.station_platform_length >= 305.0 ? 15U :
                            player_ui.station_platform_length >= 245.0 ? 12U : player_ui.station_platform_length >= 205.0 ? 10U :
                            player_ui.station_platform_length >= 165.0 ? 8U : player_ui.station_platform_length >= 65.0 ? 3U : 0U)
                        << ",\"active\":" << (station_extension_active ? "true" : "false")
                        << ",\"cars\":" << station_extension_preview.cars
                        << ",\"targetLength\":" << station_extension_preview.platform_length
                        << ",\"valid\":" << (station_extension_preview.placement.valid ? "true" : "false")
                        << ",\"reason\":\"" << json_escape(station_extension_preview.message) << "\""
                        << ",\"reasonCode\":\"" << json_escape(station_extension_preview.placement.reason) << "\""
                        << ",\"topologyCode\":\"" << app::station_extension_topology_code(station_extension_preview.topology_status) << "\""
                        << ",\"cost\":" << station_extension_preview.cost
                        << ",\"anarchy\":" << (construction_anarchy ? "true" : "false")
                        << ",\"overlapWarning\":\"" << (station_extension_active && station_extension_preview.overlap_waived ?
                            "Existing objects remain in place; collision-free access is not guaranteed" : "") << "\""
                        << ",\"previewRevision\":" << station_extension_revision
                        << ",\"presets\":[{\"cars\":3,\"length\":65},{\"cars\":8,\"length\":165},"
                            "{\"cars\":10,\"length\":205},{\"cars\":12,\"length\":245},{\"cars\":15,\"length\":305}],\"affectedServices\":[";
                    bool first_extension_service=true;
                    if (player_ui.station_extension_available) {
                        for (const auto& service:rail_network.services()) {
                            if (!app::station_extension_service_affected(rail_network,
                                    static_cast<rail::RailStationId>(world_selection.current().id),service)) continue;
                            if (!first_extension_service) snapshot << ',';
                            first_extension_service=false;
                            snapshot << "{\"id\":" << service.id
                                << ",\"name\":\"" << json_escape(service.name) << "\""
                                << ",\"state\":\"" << app::station_extension_service_state(service.state) << "\""
                                << ",\"trainsets\":" << service.assigned_trainsets << '}';
                        }
                    }
                    snapshot << "]}";
                    append_station_module_snapshot(snapshot);
                    snapshot << ",\"inspection\":{\"visible\":"
                            << (web_inspection.valid ? "true" : "false")
                        << ",\"id\":" << web_inspection.selection.id
                        << ",\"kind\":\"" << web_inspection_kind << "\""
                        << ",\"title\":\"" << json_escape(web_inspection.title) << "\""
                        << ",\"subtitle\":\"" << json_escape(web_inspection.subtitle) << "\""
                        << ",\"displayName\":\"" << json_escape(
                            web_inspection_display_name) << "\""
                        << ",\"address\":\"" << json_escape(web_inspection_address) << "\""
                        << ",\"infoView\":\"" << json_escape(web_inspection_info_view)
                        << "\",\"rows\":[";
                    for (std::size_t index = 0U; index < web_inspection.rows.size();
                        ++index) {
                        if (index != 0U) snapshot << ',';
                        snapshot << "{\"label\":\"" << json_escape(
                            web_inspection.rows[index].label) << "\",\"value\":\""
                            << json_escape(web_inspection.rows[index].value) << "\"}";
                    }
                    snapshot << "],\"advancedRows\":[";
                    for (std::size_t index = 0U;
                        index < web_inspection.advanced_rows.size(); ++index) {
                        if (index != 0U) snapshot << ',';
                        snapshot << "{\"label\":\"" << json_escape(
                            web_inspection.advanced_rows[index].label) << "\",\"value\":\""
                            << json_escape(web_inspection.advanced_rows[index].value) << "\"}";
                    }
                    snapshot << "],\"reasons\":[";
                    for (std::size_t index = 0U;
                        index < web_inspection.reasons.size(); ++index) {
                        if (index != 0U) snapshot << ',';
                        const auto& reason = web_inspection.reasons[index];
                        snapshot << "{\"problem\":\"" << json_escape(reason.problem)
                            << "\",\"cause\":\"" << json_escape(reason.cause)
                            << "\",\"action\":\"" << json_escape(reason.action)
                            << "\",\"severity\":\""
                            << (reason.severity == ui::NotificationSeverity::Critical ?
                                "critical" : reason.severity ==
                                    ui::NotificationSeverity::Warning ? "warning" : "info")
                            << "\"}";
                    }
                    const auto area_base_cost = land_use::area_construction_cost(area_tool.kind, area_tool.points);
                    const auto area_preview_cost = std::isfinite(area_base_cost) ?
                        scaled_construction_cost(area_base_cost) : 0.0;
                    snapshot << "]}"
                        << ",\"roadElevation\":" << road_height_offset
                        << ",\"roadHeightMode\":\"" <<
                            (road_follow_terrain ? "FollowTerrain" : "KeepEndpoints") << "\""
                        << ",\"areaTool\":{\"active\":" << (area_tool.active ? "true" : "false")
                        << ",\"mode\":\"" << (area_tool.remove ? "Remove" : area_tool.kind == land_use::AreaKind::Waste ? "Waste" : "Parking") << "\""
                        << ",\"points\":" << area_tool.points.size()
                        << ",\"count\":" << placed_areas.size()
                        << ",\"snapEnabled\":" << (area_tool.snap_enabled ? "true" : "false")
                        << ",\"snapped\":" << (area_tool.snapped ? "true" : "false")
                        << ",\"cost\":" << area_preview_cost
                        << ",\"status\":\"" << json_escape(area_tool.status) << "\"}"
                        << ",\"zoning\":{\"active\":" << (zoning_mode ? "true" : "false")
                        << ",\"category\":\"" << (zoning_type == land_use::ZoningDesignationType::Commercial ? "commercial" :
                            zoning_type == land_use::ZoningDesignationType::Industrial ? "industrial" :
                            zoning_type == land_use::ZoningDesignationType::Office ? "office" :
                            zoning_type == land_use::ZoningDesignationType::Auto ? "auto" :
                            zoning_type == land_use::ZoningDesignationType::Mixed ? "mixed" : "residential") << "\""
                        << ",\"density\":" << zoning_density << ",\"depth\":" << zoning_frontage_depth
                        << ",\"autoPreset\":\"" << (auto_zoning_mask == 0x03U ? "RC" : auto_zoning_mask == 0x1bU ? "RCO" : "RCIO") << "\""
                        << ",\"roadside\":" << (auto_zone_new_roads ? "true" : "false")
                        << ",\"paintMode\":\"" << (zoning_tool.mode() == land_use::ZoningToolMode::Brush ? "Brush" :
                            zoning_tool.mode() == land_use::ZoningToolMode::Marquee ? "Marquee" : "Fill") << "\""
                        << ",\"erasing\":" << (zoning_erase ? "true" : "false") << "}"
                        << ",\"terrain\":{\"active\":" << (terrain_tool_mode != TerrainToolMode::None ? "true" : "false")
                        << ",\"mode\":\"" << terrain_tool_mode_name(terrain_tool_mode) << "\""
                        << ",\"radius\":" << terrain_brush_radius
                        << ",\"strength\":" << terrain_brush_strength
                        << ",\"falloff\":\"" << (terrain_brush_falloff == terrain::TerrainBrushFalloff::Constant ? "Constant" :
                            terrain_brush_falloff == terrain::TerrainBrushFalloff::Linear ? "Linear" : "Smooth") << "\""
                        << ",\"previewValid\":" << (terrain_brush_preview.valid ? "true" : "false")
                        << ",\"cut\":" << terrain_brush_preview.cut_volume
                        << ",\"fill\":" << terrain_brush_preview.fill_volume
                        << ",\"affected\":" << terrain_brush_preview.affected_samples
                        << ",\"canUndo\":" << (terrain_edit_history.can_undo() ? "true" : "false")
                        << ",\"canRedo\":" << (terrain_edit_history.can_redo() ? "true" : "false")
                        << ",\"canInfrastructureUndo\":" << (!infrastructure_undo.empty() ? "true" : "false")
                        << ",\"canInfrastructureRedo\":" << (!infrastructure_redo.empty() ? "true" : "false")
                        << ",\"underground\":" << (underground_view ? "true" : "false") << "}"
                        << ",\"year\":" << game_session.calendar().year
                        << ",\"month\":" << static_cast<unsigned int>(game_session.calendar().month)
                        << ",\"monthProgress\":" << game_session.month_progress()
                        << ",\"hour\":" << static_cast<unsigned int>(clock.display_hour)
                        << ",\"minute\":" << static_cast<unsigned int>(clock.minute)
                        << ",\"simulationPriority\":" << (simulation_priority_mode?"true":"false")
                        << ",\"demand\":{\"values\":[" << city_demand[0] << ','
                        << city_demand[1] << ',' << city_demand[2] << ',' << city_demand[3]
                        << "],\"availablePlots\":[" << current_available_zoned_plots[0] << ','
                        << current_available_zoned_plots[1] << ',' << current_available_zoned_plots[2] << ','
                        << current_available_zoned_plots[3] << "],\"history\":[";
                    constexpr std::array demand_history_metrics{
                        ui::HistoryMetric::ResidentialDemand, ui::HistoryMetric::CommercialDemand,
                        ui::HistoryMetric::IndustrialDemand, ui::HistoryMetric::OfficeDemand};
                    for (std::size_t demand_index = 0U;
                        demand_index < demand_history_metrics.size(); ++demand_index) {
                        if (demand_index != 0U) snapshot << ',';
                        const auto series = city_history.series(demand_history_metrics[demand_index]);
                        const auto first = series.size() > 12U ? series.size() - 12U : 0U;
                        snapshot << '[';
                        for (std::size_t sample = first; sample < series.size(); ++sample) {
                            if (sample != first) snapshot << ',';
                            snapshot << std::clamp(series[sample], 0.0, 1.0);
                        }
                        snapshot << ']';
                    }
                    snapshot << "],\"vacancy\":" << web_vacancy
                        << ",\"unemployment\":" << economy_status.unemployment_rate
                        << ",\"accessibility\":" << web_accessibility
                        << ",\"freightConstraint\":" << web_freight_constraint
                        << ",\"infrastructureShortage\":" << web_infrastructure_shortage
                        << ",\"zoningMismatch\":" << web_zoning_mismatch << "}"
                        << ",\"cityStatus\":[";
                    constexpr std::array status_keys{"power", "water", "sewage", "fire", "police",
                        "health", "education", "road", "housing", "employment", "finance", "rail"};
                    constexpr std::array status_labels{"電力", "上水", "下水", "消防", "警察", "医療",
                        "教育", "道路", "住宅", "雇用", "財政", "鉄道"};
                    double sewage_collection_capacity = 0.0;
                    double sewage_treatment_capacity = 0.0;
                    for (const auto& treatment : sewage_network.treatments()) {
                        if (!treatment.active) continue;
                        sewage_collection_capacity += std::max(0.0, treatment.collection_capacity >= 0.0 ?
                            treatment.collection_capacity : treatment.capacity);
                        sewage_treatment_capacity += std::max(0.0, treatment.treatment_capacity >= 0.0 ?
                            treatment.treatment_capacity : treatment.capacity);
                    }
                    const std::array utility_capacity{
                        power_network.metrics().available_generation,
                        water_network.metrics().available_supply,
                        std::min(sewage_collection_capacity, sewage_treatment_capacity)};
                    const std::array utility_demand{power_network.metrics().total_demand,
                        water_network.metrics().total_demand, sewage_network.metrics().generated};
                    for (std::size_t status_index = 0U; status_index < city_status.size(); ++status_index) {
                        if (status_index != 0U) snapshot << ',';
                        const bool utility_status = status_index < utility_demand.size();
                        const bool civic_status = status_index >= 3U && status_index < 7U;
                        const auto civic_availability = civic_status ?
                            resident_services.civic[status_index - 3U].availability :
                            app::ServiceAvailability::Active;
                        const bool locked = civic_availability == app::ServiceAvailability::Locked;
                        const auto idle = (utility_status &&
                            resident_services.utilities[status_index].availability == app::ServiceAvailability::NoDemand) ||
                            (civic_status && civic_availability == app::ServiceAvailability::NoDemand) || locked ||
                            (status_index == 11U && rail_network.services().empty());
                        snapshot << "{\"key\":\"" << status_keys[status_index]
                            << "\",\"label\":\"" << status_labels[status_index]
                            << "\",\"quality\":" << std::clamp(city_status[status_index].quality, 0.0, 1.0);
                        if (status_index == 7U) snapshot << ",\"displayRatio\":" << cached_max_road_vc;
                        if (status_index == 8U) snapshot << ",\"displayRatio\":" << city_demand[0];
                        if (status_index == 9U) snapshot << ",\"displayRatio\":" << economy_status.unemployment_rate;
                        if (status_index == 10U) snapshot << ",\"displayRatio\":" << visual_finance.fiscal_stress_index();
                        if (status_index == 11U) {
                            const auto active = std::count_if(rail_network.services().begin(), rail_network.services().end(),
                                [](const auto& value) { return value.state == rail::RailOperatingState::Active; });
                            snapshot << ",\"activeServices\":" << active
                                << ",\"serviceCount\":" << rail_network.services().size();
                        }
                        if (utility_status) {
                            // Quality remains delivered service for warning colours. The
                            // figure shows available capacity, exposing reserve above 100%.
                            snapshot << ",\"capacityRatio\":";
                            const auto ratio = idle ? 0.0 :
                                utility_capacity[status_index] / utility_demand[status_index];
                            if (idle || !std::isfinite(ratio)) snapshot << "null";
                            else snapshot << std::max(0.0, ratio);
                        }
                        snapshot << ",\"icon\":\"" << ui::ui_icon_name(city_status[status_index].icon)
                            << "\",\"idle\":" << (idle ? "true" : "false")
                            << ",\"locked\":" << (locked ? "true" : "false") << '}';
                    }
                    snapshot << ']';
                    const auto history_field_begin = static_cast<std::size_t>(snapshot.tellp());
                    snapshot << ",\"history\":" << cached_web_history_json;
                    const auto history_field_end = static_cast<std::size_t>(snapshot.tellp());
                    snapshot << ",\"finance\":" << web_finance_json.str()
                        << ",\"development\":" << web_development_json.str()
                        ;
                    const std::string_view web_feed_value = cached_web_feed_json;
                    const auto feed_field_begin = static_cast<std::size_t>(snapshot.tellp());
                    snapshot << ",\"cityFeed\":" << web_feed_value;
                    const auto feed_field_end = static_cast<std::size_t>(snapshot.tellp());
                    snapshot
                        << ",\"cityFeedSession\":" << news_session_revision
                        << ",\"dayPhase\":\"" << graphics::day_phase_name_ja(clock.phase) << "\""
                        << ",\"upgrade\":{\"active\":" << (road_upgrade_mode || rail_upgrade_mode ? "true" : "false")
                        << ",\"kind\":\"" << (rail_upgrade_mode ? "Track" : "Road") << "\""
                        << ",\"valid\":" << (upgrade_valid ? "true" : "false")
                        << ",\"reason\":\"" << json_escape(upgrade_reason) << "\""
                        << ",\"cost\":" << upgrade_cost << ",\"distance\":" << upgrade_distance << "}"
                        << ",\"construction\":{\"active\":" << (road_tool.placing() || civic_placement_mode || utility_facility_mode || web_utility_line_active ? "true" : "false")
                        << ",\"kind\":\"" << (road_tool.placing() ? "Road" :
                            utility_facility_mode ? "UtilityFacility" : civic_placement_mode ?
                                (direct_building_selection.empty() ? "Civic" : "DirectBuilding") : web_utility_line_active ? "UtilityLine" : "Idle") << "\""
                        << ",\"phase\":\"" << (road_tool.placing() ? "End" :
                            web_utility_line_active ? (!pending_utility_start ? "Start" : "End") :
                            "Place") << "\""
                        << ",\"anarchy\":" << (construction_anarchy ? "true" : "false")
                        << ",\"valid\":" << ((road_tool.placing() ? road_preview_state.valid :
                            utility_facility_mode ? utility_facility_preview.valid :
                            civic_placement_mode ? civic_placement_preview.valid :
                            web_utility_line_active ? utility_preview_valid : true) ? "true" : "false")
                        << ",\"cost\":" << (road_tool.placing() ? road_preview_cost :
                            utility_facility_mode ? scaled_construction_cost(utility_facility_gameplay_spec(*utility_facility_mode).construction_cost) : civic_placement_mode ?
                                scaled_construction_cost(civic_preview_cost) : web_utility_line_active ?
                                    utility_preview_cost : 0.0)
                        << ",\"subsidy\":" << (utility_facility_mode && !road_tool.placing() ?
                            ui::facility_capital_subsidy(scaled_construction_cost(
                                utility_facility_gameplay_spec(*utility_facility_mode).construction_cost),
                                *utility_facility_mode, visual_finance.capital_subsidy_enabled()) : 0.0)
                        << ",\"distance\":" << (road_tool.placing() ? road_preview_state.distance :
                            web_utility_line_active ? utility_preview_distance : 0.0)
                        << ",\"grade\":" << (road_tool.placing() ? road_preview_state.maximum_grade * 100.0 : 0.0)
                        << ",\"reason\":\"" << json_escape(road_tool.placing() ?
                            (road_preview_state.distance < 1.0 ? std::string_view{"SelectEnd"} :
                                std::string_view{road_preview_state.reason}) :
                            utility_facility_mode ? std::string_view{utility_facility_preview.reason} :
                            civic_placement_mode ? std::string_view{civic_placement_preview.reason} :
                            web_utility_line_active ? (!pending_utility_start ?
                                std::string_view{"SelectStart"} : std::string_view{"SelectEnd"}) :
                                std::string_view{"Idle"}) << "\""
                        << ",\"snapEnabled\":" << ((utility_facility_mode && utility_facility_position_snap_enabled) || web_utility_line_active ? "true" : "false")
                        << ",\"snapped\":" << ((utility_facility_mode && utility_facility_preview.snapped_to_road) ||
                            (web_utility_line_active && utility_cursor_snap.has_value()) ? "true" : "false")
                        << ",\"positionSnapEnabled\":" << (utility_facility_mode && utility_facility_position_snap_enabled ? "true" : "false")
                        << ",\"angleSnapEnabled\":" << (utility_facility_mode && utility_facility_angle_snap_enabled ? "true" : "false")
                        << ",\"positionSnapped\":" << (utility_facility_mode && utility_facility_preview.snapped_to_road ? "true" : "false")
                        << ",\"angleSnapped\":" << (utility_facility_mode && utility_facility_preview.aligned_to_road ? "true" : "false")
                        << ",\"rotationActive\":" << ((utility_facility_mode || civic_placement_mode) ? "true" : "false")
                        << ",\"rotationDegrees\":" << normalized_degrees(web_placement_rotation)
                        << ",\"roadMode\":\"" << (road_tool.mode() == transport::RoadToolMode::Grid ? "Grid" :
                            road_tool.mode() == transport::RoadToolMode::Curve ? "Curve" :
                            road_tool.mode() == transport::RoadToolMode::Freeform ? "Freeform" : "Straight") << "\""
                        << ",\"roadSnapEnabled\":" << (road_tool.snap_settings().enabled ? "true" : "false")
                        << ",\"roadSnapNode\":" << (road_tool.snap_settings().node ? "true" : "false")
                        << ",\"roadSnapSegment\":" << (road_tool.snap_settings().segment ? "true" : "false")
                        << ",\"roadSnapGuideline\":" << (road_tool.snap_settings().guideline ? "true" : "false")
                        << ",\"roadSnapOrthogonal\":" << (road_tool.snap_settings().orthogonal ? "true" : "false")
                        << ",\"roadSnapLength\":" << (road_tool.snap_settings().length ? "true" : "false")
                        << ",\"roadSnapGrid\":" << (road_tool.snap_settings().grid ? "true" : "false")
                        << ",\"roadParallel\":" << (road_tool.parallel() ? "true" : "false")
                        << ",\"roadPhase\":\"" << (!road_tool.placing() ? "Start" :
                            road_tool.mode() == transport::RoadToolMode::Grid && !road_tool.grid_width_locked() ?
                                "Width" : "Depth") << "\""
                        << ",\"gridSpacing\":" << road_tool.grid_spacing()
                        << ",\"gridRoads\":" << road_grid_preview_states.size()
                        << ",\"gridWidth\":" << (web_road_grid_layout.valid ? web_road_grid_layout.width : 0.0)
                        << ",\"gridDepth\":" << (web_road_grid_layout.valid ? web_road_grid_layout.depth : 0.0)
                        << ",\"gridWidthLines\":" << (web_road_grid_layout.valid ? web_road_grid_layout.width_lines : 0U)
                        << ",\"gridDepthLines\":" << (web_road_grid_layout.valid ? web_road_grid_layout.depth_lines : 0U)
                        << ",\"footprintWidth\":" << (utility_facility_mode ?
                            utility_facility_preview.footprint.width : civic_placement_mode ?
                                civic_placement_preview.footprint.width : 0.0)
                        << ",\"footprintDepth\":" << (utility_facility_mode ?
                            utility_facility_preview.footprint.depth : civic_placement_mode ?
                                civic_placement_preview.footprint.depth : 0.0)
                        << ",\"upkeep\":" << (utility_facility_mode ? utility_facility_gameplay_spec(*utility_facility_mode).upkeep :
                            civic_placement_mode ? civic_facility_base_upkeep(civic_service) *
                                game_session.difficulty_config().maintenance_cost_multiplier : 0.0)
                        << ",\"capacity\":" << (utility_facility_mode ? utility_facility_gameplay_spec(*utility_facility_mode).capacity :
                            civic_placement_mode ? civic_facility_capacity * civic::civic_archetype_multiplier(civic_archetype) : 0.0)
                        << ",\"lastTransaction\":{\"revision\":" << construction_receipt.revision
                        << ",\"label\":\"" << json_escape(construction_receipt.label) << "\""
                        << ",\"cost\":" << construction_receipt.cost
                        << ",\"cashAfter\":" << construction_receipt.cash_after << "}}"
                        << ",\"rail\":{\"construction\":{\"active\":" << (web_rail_construction_active ? "true" : "false")
                        << ",\"valid\":" << (web_rail_construction_valid ? "true" : "false")
                        << ",\"kind\":\"" << web_rail_kind << "\""
                        << ",\"phase\":\"" << web_rail_phase << "\""
                        << ",\"snapEnabled\":" << (rail_snap_enabled ? "true" : "false")
                        << ",\"snapped\":" << (web_rail_track_active && rail_cursor_snap ? "true" : "false")
                        << ",\"snapLabel\":\"" << rail_snap_label(rail_cursor_snap) << "\""
                        << ",\"startSnapped\":" << (rail_pending_start && rail_pending_start_snap ? "true" : "false")
                        << ",\"startSnapLabel\":\"" << rail_snap_label(rail_pending_start_snap) << "\""
                        << ",\"manualCurve\":" << (rail_curve_mode ? "true" : "false")
                        << ",\"autoCurve\":" << (rail_current_path_auto_curve ? "true" : "false")
                        << ",\"singleApproach\":false"
                        << ",\"crossover\":" << (rail_current_path_crossover ? "true" : "false")
                        << ",\"distance\":" << web_rail_distance
                        << ",\"gradePercent\":" << web_rail_maximum_grade * 100.0
                        << ",\"gradeLimitPercent\":" <<
                            transport::network_maximum_average_grade * 100.0
                        << ",\"curveRadiusLimit\":" << rail::rail_minimum_curve_radius_metres
                        << ",\"cost\":" << web_rail_cost
                        << ",\"footprintWidth\":" << (web_rail_station_active ?
                            rail_station_placement_preview.footprint.width :
                            web_rail_depot_active ? rail_depot_site_length : 0.0)
                        << ",\"footprintDepth\":" << (web_rail_station_active ?
                            rail_station_placement_preview.footprint.depth :
                            web_rail_depot_active ? rail_depot_site_width : 0.0)
                        << ",\"capacity\":" << (web_rail_station_active ?
                            (rail_station_layout_for_control(player_ui.active_option) ==
                                rail::RailStationLayout::CentralTenCar ? 9600.0 : 2400.0) :
                            web_rail_depot_active ? 8.0 : 0.0)
                        << ",\"rotationActive\":" << ((web_rail_station_active || web_rail_depot_active) ? "true" : "false")
                        << ",\"rotationDegrees\":" << normalized_degrees(rail_placement_rotation)
                        << ",\"reason\":\"" << json_escape(web_rail_reason) << "\"}"
                        << ",\"platformCars\":" << rail_station_platform_cars
                        << ",\"trackCount\":" << rail_track_count
                        << ",\"heightOffset\":" << (rail_smooth_grade ? rail_target_height :
                            rail_selected_elevation==rail::RailElevationMode::Elevated ? 6.0 : 0.0)
                        << ",\"smoothGrade\":" << (rail_smooth_grade ? "true" : "false")
                        << ",\"elevationMode\":\"" <<
                            (rail_selected_elevation == rail::RailElevationMode::Elevated ?
                                "Elevated" :
                             rail_selected_elevation == rail::RailElevationMode::Underground ?
                                "Underground" : "Surface") << "\""
                        << ",\"line\":{\"active\":" << (rail_line_builder.active() ? "true" : "false")
                        << ",\"name\":\"" << json_escape(web_rail_draft != nullptr ?
                            std::string_view{web_rail_draft->name} : std::string_view{}) << "\""
                        << ",\"type\":\"" << (web_rail_draft != nullptr &&
                            web_rail_draft->type == rail::RailServiceType::Rapid ? "Rapid" : "Local") << "\""
                        << ",\"stopCount\":" << web_rail_stop_count
                        << ",\"stops\":" << web_rail_stops_json.str()
                        << ",\"lengthKm\":" << web_rail_draft_length / 1000.0
                        << ",\"trackReady\":" << (web_rail_track_ready ? "true" : "false")
                        << ",\"stationCount\":" << rail_network.stations().size()
                        << ",\"depotReady\":" << (web_rail_depot_ready ? "true" : "false")
                        << ",\"canFinish\":" << (rail_line_builder.active() && rail_line_validation.can_finalize() ? "true" : "false")
                        << ",\"invalid\":" << (rail_line_error ? "true" : "false")
                        << ",\"message\":\"" << json_escape(rail_line_message) << "\"}"
                        << ",\"services\":[";
                    const auto rail_type_name = [](rail::RailServiceType type) {
                        return type == rail::RailServiceType::Rapid ? "Rapid" :
                            type == rail::RailServiceType::Express ? "Express" :
                            type == rail::RailServiceType::Freight ? "Freight" :
                            type == rail::RailServiceType::Custom ? "Custom" : "Local";
                    };
                    const auto rail_state_name = [](rail::RailOperatingState state) {
                        return state == rail::RailOperatingState::Active ? "Active" :
                            state == rail::RailOperatingState::Disconnected ? "Disconnected" :
                            state == rail::RailOperatingState::DepotUnavailable ? "DepotUnavailable" : "Suspended";
                    };
                    const auto rail_readiness_name = [](rail::RailServiceOpeningStatus status) {
                        switch (status) {
                        case rail::RailServiceOpeningStatus::Ready: return "Ready";
                        case rail::RailServiceOpeningStatus::ServiceMissing: return "ServiceMissing";
                        case rail::RailServiceOpeningStatus::StopsInvalid: return "StopsInvalid";
                        case rail::RailServiceOpeningStatus::RouteMissing: return "RouteMissing";
                        case rail::RailServiceOpeningStatus::RouteEdgeMissing: return "RouteEdgeMissing";
                        case rail::RailServiceOpeningStatus::RouteEdgeDisabled: return "RouteEdgeDisabled";
                        case rail::RailServiceOpeningStatus::RouteDisconnected: return "RouteDisconnected";
                        case rail::RailServiceOpeningStatus::RouteTooComplex: return "RouteTooComplex";
                        case rail::RailServiceOpeningStatus::DepotMissing: return "DepotMissing";
                        case rail::RailServiceOpeningStatus::DepotDisabled: return "DepotDisabled";
                        case rail::RailServiceOpeningStatus::DepotDisconnected: return "DepotDisconnected";
                        case rail::RailServiceOpeningStatus::NoTrainsets: return "NoTrainsets";
                        case rail::RailServiceOpeningStatus::TooManyTrainsets: return "TooManyTrainsets";
                        case rail::RailServiceOpeningStatus::PlatformTooShortForFormation: return "PlatformTooShortForFormation";
                        case rail::RailServiceOpeningStatus::RouteTooShortForFormation: return "RouteTooShortForFormation";
                        case rail::RailServiceOpeningStatus::InvalidFormation: return "InvalidFormation";
                        }
                        return "ServiceMissing";
                    };
                    struct CachedSnapRailStation {
                        std::string name;
                        unsigned tracks = 0U;
                    };
                    static std::uint64_t cached_snap_rail_hash = ~0ULL;
                    static std::size_t cached_snap_edge_count = ~0ULL;
                    static std::size_t cached_snap_station_count = ~0ULL;
                    static std::unordered_map<rail::RailEdgeId, double> snap_rail_edge_lengths;
                    static std::unordered_map<rail::RailStationId, CachedSnapRailStation> snap_rail_stations;
                    const auto cur_rail_hash = rail_network.state_hash();
                    if (cached_snap_rail_hash != cur_rail_hash ||
                        cached_snap_edge_count != rail_network.edges().size() ||
                        cached_snap_station_count != rail_network.stations().size()) {
                        cached_snap_rail_hash = cur_rail_hash;
                        cached_snap_edge_count = rail_network.edges().size();
                        cached_snap_station_count = rail_network.stations().size();
                        snap_rail_edge_lengths.clear();
                        snap_rail_edge_lengths.reserve(cached_snap_edge_count);
                        for (const auto& edge_entry : rail_network.edges())
                            snap_rail_edge_lengths.emplace(edge_entry.id, edge_entry.length);
                        snap_rail_stations.clear();
                        snap_rail_stations.reserve(cached_snap_station_count);
                        for (const auto& station_entry : rail_network.stations())
                            snap_rail_stations.emplace(station_entry.id, CachedSnapRailStation{
                                json_escape(station_entry.name), rail::rail_station_spec(station_entry).tracks});
                    }
                    const std::string unknown_station_escaped = json_escape("Unknown station");
                    for (std::size_t service_index = 0U; service_index < rail_network.services().size(); ++service_index) {
                        const auto& service = rail_network.services()[service_index];
                        const auto opening = rail_network.service_opening_status(service.id);
                        const auto fare_revenue = service.ridership_per_hour * service.fare *
                            rail::ledger_units_per_fare_unit;
                        const auto operating_cost = rail::scaled_operating_cost(service.operating_cost_per_hour,
                            game_session.difficulty_config().maintenance_cost_multiplier);
                        if (service_index != 0U) snapshot << ',';
                        double length = 0.0;
                        for (const auto edge_id : service.route_edges) {
                            if (const auto edge_it = snap_rail_edge_lengths.find(edge_id); edge_it != snap_rail_edge_lengths.end())
                                length += edge_it->second;
                        }
                        constexpr char HexDigits[] = "0123456789abcdef";
                        const auto chan_byte = [](double v) {
                            return static_cast<unsigned>(std::lround(std::clamp(v, 0.0, 1.0) * 255.0)) & 0xFFU;
                        };
                        const unsigned cr = chan_byte(service.color_r), cg = chan_byte(service.color_g), cb = chan_byte(service.color_b);
                        const char color[8] = {'#', HexDigits[cr >> 4U], HexDigits[cr & 0xFU],
                            HexDigits[cg >> 4U], HexDigits[cg & 0xFU], HexDigits[cb >> 4U], HexDigits[cb & 0xFU], '\0'};
                        snapshot << "{\"id\":" << service.id
                            << ",\"lineId\":" << service.line_id
                            << ",\"name\":\"" << json_escape(service.name) << "\""
                            << ",\"displayName\":\"" << json_escape(service.display_name) << "\""
                            << ",\"type\":\"" << rail_type_name(service.type) << "\""
                            << ",\"state\":\"" << rail_state_name(service.state) << "\""
                            << ",\"color\":\"" << color << "\""
                            << ",\"lengthKm\":" << length / 1000.0
                            << ",\"riders\":" << service.ridership_per_hour
                            << ",\"load\":" << service.load_factor
                            << ",\"frequency\":" << service.frequency_per_hour
                            << ",\"cycleMinutes\":" << (service.frequency_per_hour > 0 ? 60.0 * service.assigned_trainsets / service.frequency_per_hour : service.cycle_time_minutes)
                            << ",\"journeyMinutes\":" << service.journey_minutes
                            << ",\"runningMinutes\":" << service.running_minutes
                            << ",\"dwellMinutes\":" << service.intermediate_dwell_minutes
                            << ",\"turnaroundMinutes\":" << service.turnaround_minutes
                            << ",\"holdingMinutes\":" << (service.frequency_per_hour > 0 ? std::max(0.0, 60.0 * service.assigned_trainsets / service.frequency_per_hour - service.cycle_time_minutes) : 0.0)
                            << ",\"vehicleCapacity\":" << service.vehicle_capacity
                            << ",\"mtpxCars\":" << (mtpx_service(service.id) ? rail::mtpx_formation_cars(service) : 0U)
                            << ",\"headwayMinutes\":" << service.headway_minutes
                            << ",\"trainsets\":" << service.assigned_trainsets
                            << ",\"fare\":" << service.fare
                            << ",\"fareRevenue\":" << fare_revenue
                            << ",\"operatingCost\":" << operating_cost
                            << ",\"operatingBalance\":" << fare_revenue - operating_cost
                            << ",\"readiness\":\"" << rail_readiness_name(opening.status) << "\""
                            << ",\"readinessMessage\":\"" << json_escape(
                                rail::rail_service_opening_status_message(opening.status)) << "\""
                            << ",\"depotId\":" << service.depot_id
                            << ",\"stops\":[";
                        for (std::size_t stop_index = 0U; stop_index < service.stops.size(); ++stop_index) {
                            if (stop_index != 0U) snapshot << ',';
                            const auto station_id = service.stops[stop_index];
                            const auto st_it = snap_rail_stations.find(station_id);
                            snapshot << "\"" << (st_it != snap_rail_stations.end() ?
                                st_it->second.name : unknown_station_escaped) << "\"";
                        }
                        snapshot << "],\"stoppingPattern\":[";
                        for (std::size_t stop_index = 0U;
                            stop_index < service.stopping_pattern.size(); ++stop_index) {
                            if (stop_index != 0U) snapshot << ',';
                            snapshot << (service.stopping_pattern[stop_index] ? "true" : "false");
                        }
                        // Route sheet (路線シート) contract: stop points in cycle
                        // order (origin first, not repeated), the catalog vehicle,
                        // the reservation factor and an operation warning.
                        snapshot << "],\"circular\":" << (service.circular ? "true" : "false")
                            << ",\"stopPoints\":[";
                        for (std::size_t stop_index = 0U; stop_index < service.stops.size(); ++stop_index) {
                            if (stop_index != 0U) snapshot << ',';
                            const auto station_id = service.stops[stop_index];
                            const auto st_it = snap_rail_stations.find(station_id);
                            const auto track_index = stop_index < service.stop_points.size() ?
                                service.stop_points[stop_index].track_index : 0U;
                            const auto track_count = st_it != snap_rail_stations.end() ?
                                st_it->second.tracks : 0U;
                            const bool stopping = stop_index < service.stopping_pattern.size() &&
                                (service.stopping_pattern[stop_index] || (service.circular && stop_index == 0U));
                            snapshot << "{\"stationId\":" << station_id
                                << ",\"stationName\":\"" << (st_it != snap_rail_stations.end() ?
                                    st_it->second.name : unknown_station_escaped) << "\""
                                << ",\"trackIndex\":" << track_index
                                << ",\"trackCount\":" << track_count
                                << ",\"stop\":" << (stopping ? "true" : "false") << '}';
                        }
                        snapshot << "],\"vehicleType\":\"" << json_escape(service.vehicle_type) << "\""
                            << ",\"cars\":" << rail::mtpx_formation_cars(service)
                            << ",\"reservationFactor\":" << service.reservation_factor
                            << ",\"issue\":";
                        // A type without trainsets is probed as if it had one, so
                        // the sheet still warns when it could never operate.
                        const auto issue = service.assigned_trainsets == 0U ?
                            rail_network.service_opening_status(service.id, 1U) : opening;
                        if (issue.ready()) {
                            snapshot << "null";
                        } else {
                            const auto issue_text = rail::rail_service_issue_text(issue.status);
                            snapshot << "{\"code\":\"" << issue_text.code << "\",\"ja\":\""
                                << json_escape(issue_text.ja) << "\",\"en\":\""
                                << json_escape(issue_text.en) << "\"}";
                        }
                        snapshot << '}';
                    }
                    snapshot << "],\"impact\":{\"candidateTripsPerHour\":"
                        << rail_network.demand().trips
                        << ",\"servedTripsPerHour\":" << rail_network.demand().served
                        << ",\"unservedTripsPerHour\":" << rail_network.demand().denied
                        << ",\"modeShare\":" << rail_network.metrics().rail_mode_share
                        << ",\"transportFeedbackAvailable\":" <<
                            (visual_transport.feedback_available() ? "true" : "false")
                        << ",\"roadMaxVolumeCapacity\":" <<
                            visual_transport.congestion_metrics().max_volume_capacity
                        << ",\"jobAccessibility\":" << web_accessibility << "}}"
                        << ",\"tutorial\":{\"visible\":" << (tutorial_snapshot.visible ? "true" : "false")
                        << ",\"canSkip\":" << (tutorial_snapshot.can_skip ? "true" : "false")
                        << ",\"step\":" << static_cast<unsigned int>(tutorial_snapshot.step)
                        << ",\"stepCount\":" << tutorial_snapshot.step_count
                        << ",\"substep\":" << tutorial_snapshot.substep
                        << ",\"title\":\"" << json_escape(tutorial_snapshot.title)
                        << "\",\"instruction\":\"" << json_escape(tutorial_snapshot.instruction)
                        << "\",\"hint\":\"" << json_escape(tutorial_snapshot.hint)
                        << "\",\"progress\":" << tutorial_snapshot.progress
                        << ",\"waitingForSimulation\":" << (tutorial_snapshot.waiting_for_simulation ? "true" : "false")
                        << ",\"waitingForUnlock\":" << (tutorial_snapshot.waiting_for_unlock ? "true" : "false")
                        << ",\"unlockProgress\":" << tutorial_snapshot.unlock_progress
                        << ",\"checklistFlags\":" << tutorial_snapshot.checklist_flags
                        << ",\"highlight\":\"" << web_tutorial_highlight(tutorial_snapshot.highlight)
                        << "\"}";
                    ui_timing_mark(8); // snapshot formatting
                    snapshot << city_systems->snapshot_json(utility_world,visual_development.units());
                    append_regional_transport_snapshot(snapshot);
                    ui_timing_mark(9); // city systems
                    append_road_builder_snapshot(snapshot);
                    append_asset_builder_snapshot(snapshot);
                    ui_timing_mark(10); // builder snapshots
                    snapshot << '}';
                    auto full_snapshot = std::move(snapshot).str();
                    const auto full_snapshot_bytes = full_snapshot.size();
                    ui_timing_mark(11); // materialize JSON
#if defined(METROPLEX_RMLUI_CONSTRUCTION_AVAILABLE)
                    if(rml_construction)rml_construction->set_snapshot(full_snapshot);
#endif
                    ui_timing_mark(12); // Rml snapshot setter
                    auto transport_packet = web_snapshot_transport.prepare(std::move(full_snapshot),
                        {history_field_begin, history_field_end}, {feed_field_begin, feed_field_end},
                        cached_web_history_json, web_feed_value, web_snapshot_bridge_generation, news_session_revision);
                    ui_timing_mark(13); // transport prepare
                    if (web_ui.post_json(transport_packet.json)) {
                        web_snapshot_full_bytes += full_snapshot_bytes;
                        web_snapshot_posted_bytes += transport_packet.json.size();
                        if (transport_packet.is_delta) ++web_snapshot_delta_posts;
                        else ++web_snapshot_full_posts;
                        web_snapshot_transport.commit(std::move(transport_packet));
                        last_web_ui_snapshot = frame_time;
                        if (city_startup_self_test && priority_test_stage == 1U &&
                            simulation_priority_mode && !priority_test_snapshot_posted) {
                            // Start the existing browser settle interval only
                            // after F5 is applied and its state has been posted.
                            // Slow frames before that point are not UI wait time.
                            priority_test_snapshot_posted = true;
                            priority_test_next = std::chrono::steady_clock::now() + std::chrono::milliseconds{600};
                        }
                        if (include_web_construction_catalog) {
                            web_construction_catalog_sent=web_construction_catalog_revision;
                            web_direct_selection_sent=direct_building_selection;
                        }
                        if (include_web_save_catalog)
                            web_save_catalog_revision_sent = web_save_catalog_revision;
                    } else web_snapshot_transport.invalidate();
                    ui_timing_mark(14); // post and commit
                    frame_phases.web_snapshot_ms += std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - web_snapshot_started).count();
                    if (ui_timing_enabled) {
                        core::log_format(core::LogLevel::Info,
                            "UI snapshot timing ms: model={:.3f} feed={:.3f} history={:.3f} inspection={:.3f} hover={:.3f} catalog={:.3f} rml_catalog={:.3f} markers={:.3f} format={:.3f} city_systems={:.3f} builders={:.3f} materialize={:.3f} rml_snapshot={:.3f} transport={:.3f} post={:.3f}",
                            ui_timing_ms[0], ui_timing_ms[1], ui_timing_ms[2], ui_timing_ms[3],
                            ui_timing_ms[4], ui_timing_ms[5], ui_timing_ms[6], ui_timing_ms[7],
                            ui_timing_ms[8], ui_timing_ms[9], ui_timing_ms[10], ui_timing_ms[11],
                            ui_timing_ms[12], ui_timing_ms[13], ui_timing_ms[14]);
                    }
                }
