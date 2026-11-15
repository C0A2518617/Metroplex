// Shared by world clicks and perf-build-script. Keep validation, earthworks,
// finance, undo and refresh work on the player path. No script-only game rules.
const auto pick_demolition_rail = [&]() {
    const double tolerance = std::max(0.8, camera.world_height * 0.015);
    std::optional<terrain::RaySegmentClosest> best;
    rail::RailEdgeId nearest_edge = 0U;
    double nearest_edge_fraction = 0.5;
    for (const auto& edge : rail_network.edges()) {
        if (!edge.enabled || edge.station_internal ||
            (underground_view != (edge.elevation_mode == rail::RailElevationMode::Underground)))
            continue;
        const auto from = std::find_if(rail_network.nodes().begin(),
            rail_network.nodes().end(), [&](const auto& node) { return node.id == edge.from; });
        const auto to = std::find_if(rail_network.nodes().begin(),
            rail_network.nodes().end(), [&](const auto& node) { return node.id == edge.to; });
        if (from == rail_network.nodes().end() || to == rail_network.nodes().end()) continue;
        const auto hit = terrain::closest_ray_segment(cursor_ray_origin, cursor_ray_direction,
            {from->x, from->elevation, from->z}, {to->x, to->elevation, to->z});
        if (hit && terrain::better_ray_pick(*hit, best, tolerance)) {
            best = hit;
            nearest_edge = edge.id;
            nearest_edge_fraction = hit->segment_fraction;
        }
    }
    return std::pair{nearest_edge, nearest_edge_fraction};
};

const auto refresh_rail_facility_placement = [&](bool rail_station_active, bool rail_depot_active) {
    rail_station_placement_preview = {};
    if (rail_station_active) {
        const auto station_layout = rail_station_layout_for_control(
            player_ui.active_option);
        const auto platform_length = app::station_platform_length(station_layout, rail_station_platform_cars);
        const auto station_base_cost = rail_station_cost_for_layout(station_layout, platform_length);
        rail::RailStation candidate{};
        candidate.id = rail_network.next_station_id();
        candidate.layout = station_layout;
        candidate.platform_length_metres = platform_length;
        candidate.civic_concourse = station_layout == rail::RailStationLayout::IslandTwoTrack &&
            rail_station_platform_cars >= rail::island_concourse::default_cars;
        candidate.elevation_mode = player_ui.active_option == ui::UiControlId::RailStationElevated ? rail::RailElevationMode::Elevated :
            player_ui.active_option == ui::UiControlId::RailStationUnderground ? rail::RailElevationMode::Underground :
            (player_ui.active_option == ui::UiControlId::RailStationLocal || player_ui.active_option == ui::UiControlId::RailStationCentral || player_ui.active_option == ui::UiControlId::RailStationIsland) ?
                rail_selected_elevation : rail::RailElevationMode::Surface;
        candidate.x = cursor.x;
        candidate.z = cursor.y;
        candidate.passenger_capacity = station_layout == rail::RailStationLayout::CentralTenCar ?
            9600.0 : 2400.0;
        const auto initial_site = rail::rail_station_site_layout(candidate, rail_placement_rotation);
        placement::PlacementRequest request{};
        request.x = initial_site.footprint.center_x;
        request.z = initial_site.footprint.center_z;
        request.rotation = rail_placement_rotation;
        request.width = initial_site.footprint.width;
        request.depth = initial_site.footprint.depth;
        request.construction_cost = scaled_construction_cost(
            station_base_cost);
        request.capacity = station_layout == rail::RailStationLayout::CentralTenCar ?
            9600.0 : 2400.0;
        request.align_to_road = true;
        request.require_road_connection = true;
        request.snap_to_road = true;
        request.road_setback = 1.5;
        request.road_snap_radius = 24.0;
        const auto obstacles = placement_obstacles();
        rail_station_placement_preview = placement::solve(request, road_source,
            {}, construction_anarchy ? placement::PlacementRules{false, false} :
            placement::PlacementRules{true, false});
        // Snapping moves/rotates the asymmetric civil envelope.
        // Recover its track-centre anchor before construction; the
        // preview rectangle is deliberately not the station origin.
        candidate.x = candidate.z = 0.0;
        const auto relative_site = rail::rail_station_site_layout(candidate,
            rail_station_placement_preview.footprint.rotation);
        candidate.x = rail_station_placement_preview.footprint.x - relative_site.footprint.center_x;
        candidate.z = rail_station_placement_preview.footprint.z - relative_site.footprint.center_z;
        const auto facing = app::station_entrance_facing_road_heading(candidate,
            rail_station_placement_preview.footprint.rotation, road_source, corridor_runtime.bindings());
        rail_station_placement_preview.footprint.rotation = facing;
        rail_station_placement_preview.aligned_rotation = facing;
        // Axis is unchanged by a half-turn; recompute the asymmetric
        // origin from the actual next station ID and selected face.
        candidate.x = candidate.z = 0.0;
        const auto facing_site = rail::rail_station_site_layout(candidate, facing);
        candidate.x = rail_station_placement_preview.footprint.x - facing_site.footprint.center_x;
        candidate.z = rail_station_placement_preview.footprint.z - facing_site.footprint.center_z;
        rail_station_placement_origin = {candidate.x, candidate.z};
        rail_station_placement_site = rail::rail_station_site_layout(candidate,
            rail_station_placement_preview.footprint.rotation);
        const auto protected_parts = rail_station_placement_site.protected_footprints();
        if (rail_station_placement_preview.valid && !construction_anarchy &&
            std::any_of(protected_parts.begin(), protected_parts.end(), [&](const auto& part) {
                return std::any_of(obstacles.begin(), obstacles.end(), [&](const auto& obstacle) {
                    return app::site_overlaps_placement_obstacle(part, obstacle);
                });
            })) {
            rail_station_placement_preview.valid = false;
            rail_station_placement_preview.failure = placement::PlacementFailure::Collision;
            rail_station_placement_preview.reason = "Collision";
        }
        if (rail_station_placement_preview.valid && !construction_anarchy &&
            std::any_of(protected_parts.begin(), protected_parts.end(),
                [&](const auto& part) { return footprint_intersects_surface_rail(rail_network, part); })) {
            rail_station_placement_preview.valid = false;
            rail_station_placement_preview.failure = placement::PlacementFailure::InfrastructureConflict;
            rail_station_placement_preview.reason = "RailOccupied";
        }
        if (rail_station_placement_preview.valid && !construction_anarchy &&
            std::any_of(protected_parts.begin(), protected_parts.end(),
                [&](const auto& part) { return footprint_intersects_surface_road(road_source, part); })) {
            rail_station_placement_preview.valid = false;
            rail_station_placement_preview.failure = placement::PlacementFailure::InfrastructureConflict;
            rail_station_placement_preview.reason = "RoadOccupied";
        }
        if (rail_station_placement_preview.valid && !construction_anarchy &&
            std::any_of(protected_parts.begin(), protected_parts.end(),
                [&](const auto& part) { return !terrain_supports_parcel_facility(terrain_heightfield, part); })) {
            rail_station_placement_preview.valid = false;
            rail_station_placement_preview.failure = placement::PlacementFailure::InvalidLocation;
            rail_station_placement_preview.reason = "TerrainUneven";
        }
        if (rail_station_placement_preview.valid &&
            scaled_construction_cost(station_base_cost) >
                visual_finance.available_construction_cash() + 1.0e-6) {
            rail_station_placement_preview.valid = false;
            rail_station_placement_preview.failure = placement::PlacementFailure::InsufficientFunds;
            rail_station_placement_preview.reason = "InsufficientFunds";
        }
        preview_upload_required = true;
    }
    rail_depot_placement_preview = {};
    if (rail_depot_active) {
        // The cursor is the visible depot throat. The complete
        // yard extends behind it and may be placed before any
        // track exists; its generated throat node is connected by
        // an ordinary subsequent rail gesture.
        const auto site = rail_depot_site(rail_cursor.x, rail_cursor.y,
            rail_placement_rotation);
        placement::PlacementRequest request{};
        request.x = site.footprint.center_x;
        request.z = site.footprint.center_z;
        request.rotation = site.footprint.rotation;
        request.width = site.footprint.width;
        request.depth = site.footprint.depth;
        request.construction_cost = scaled_construction_cost(
            rail_depot_construction_cost);
        request.capacity = 8.0;
        request.align_to_road = false;
        request.require_road_connection = false;
        const auto obstacles = placement_obstacles();
        rail_depot_placement_preview = placement::solve(request, road_source,
            obstacles, construction_anarchy ? placement::PlacementRules{false, false} :
                placement::PlacementRules{false, true});
        bool rail_conflict = false;
        if (!construction_anarchy) {
            for (const auto& edge : rail_network.edges()) {
                if (!edge.enabled || edge.station_internal) continue;
                const auto from = std::find_if(rail_network.nodes().begin(), rail_network.nodes().end(),
                    [&edge](const auto& node) { return node.id == edge.from; });
                const auto to = std::find_if(rail_network.nodes().begin(), rail_network.nodes().end(),
                    [&edge](const auto& node) { return node.id == edge.to; });
                if (from != rail_network.nodes().end() && to != rail_network.nodes().end() &&
                    building::parcel_footprint_intersects_segment(site.footprint,
                        from->x, from->z, to->x, to->z, 1.70)) {
                    rail_conflict = true;
                    break;
                }
            }
        }
        if (rail_conflict) {
            rail_depot_placement_preview.valid = false;
            rail_depot_placement_preview.failure = placement::PlacementFailure::InfrastructureConflict;
            rail_depot_placement_preview.reason = "RailOccupied";
        }
        if (rail_depot_placement_preview.valid && !construction_anarchy &&
            footprint_intersects_surface_road(road_source, site.footprint)) {
            rail_depot_placement_preview.valid = false;
            rail_depot_placement_preview.failure = placement::PlacementFailure::InfrastructureConflict;
            rail_depot_placement_preview.reason = "RoadOccupied";
        }
        if (rail_depot_placement_preview.valid && !construction_anarchy &&
            !terrain_supports_parcel_facility(terrain_heightfield, site.footprint)) {
            rail_depot_placement_preview.valid = false;
            rail_depot_placement_preview.failure = placement::PlacementFailure::InvalidLocation;
            rail_depot_placement_preview.reason = "TerrainUneven";
        }
        if (rail_depot_placement_preview.valid &&
            scaled_construction_cost(rail_depot_construction_cost) >
                visual_finance.available_construction_cash() + 1.0e-6) {
            rail_depot_placement_preview.valid = false;
            rail_depot_placement_preview.failure = placement::PlacementFailure::InsufficientFunds;
            rail_depot_placement_preview.reason = "InsufficientFunds";
        }
        preview_upload_required = true;
    }
};

const auto commit_rail_track = [&](std::string* rejection_reason = nullptr) {
    bool rail_placement_succeeded = false;
    const auto elevation = rail_selected_elevation;
    const bool double_track = rail_track_count == 2U;
    std::vector<rail::RailTrackPlacementRequest> requests;
    const auto append_path = [&](std::span<const RailWorldPoint> path,
        bool allow_automatic_bridge = true) {
        if (path.size() < 2U) return false;
        const auto heights=rail_alignment_heights(path);
        for (std::size_t segment = 1U; segment < path.size(); ++segment) {
            if (std::hypot(path[segment].x - path[segment - 1U].x,
                    path[segment].y - path[segment - 1U].y) < 0.5) return false;
            requests.push_back({path[segment - 1U].x, path[segment - 1U].y,
                path[segment].x, path[segment].y, elevation, allow_automatic_bridge,
                transport::network_maximum_average_grade,
                construction_anarchy});
            if (!heights.empty()) {
                requests.back().start_elevation=heights[segment-1];
                requests.back().end_elevation=heights[segment];
                requests.back().automatic_structure=true;
            }
        }
        return true;
    };
    const auto merge_tapers = rail_merge_tapers();
    const bool paired_track_contract_valid =
        !((merge_tapers[0] > 0.0 || merge_tapers[1] > 0.0) && rail_current_path_reason == "TooShort") &&
        rail_current_path_reason != "PairedPortTrackMismatch" &&
        rail_current_path_reason != "PairedTrackUnavailable" &&
        rail_current_path_reason != "PairedPathInvalid";
    const auto four_continuation = rail_track_count == 4U ?
        rail_four_track_continuation(rail_current_path, rail_pending_start_snap) : std::nullopt;
    bool request_geometry_valid = (construction_anarchy ?
        rail_current_path.size() >= 2U : rail_current_path_valid) &&
        paired_track_contract_valid &&
        (rail_track_count != 4U || (!rail_pending_start_snap && !rail_cursor_snap) || four_continuation);
    const bool paired_track_approach = double_track &&
        rail_current_path_has_paired_path;
    const bool crossover = double_track && rail_current_path_crossover;
    std::vector<RailWorldPoint> paired_centre;
    if (request_geometry_valid && paired_track_approach) {
        if (rail_current_path.size() == rail_current_paired_path.size()) {
            for (std::size_t i = 0; i < rail_current_path.size(); ++i)
                paired_centre.push_back({(rail_current_path[i].x + rail_current_paired_path[i].x) * 0.5,
                    (rail_current_path[i].y + rail_current_paired_path[i].y) * 0.5});
            request_geometry_valid = rail_shared_pair_requests(paired_centre, requests,
                rail_current_path, rail_current_paired_path);
        } else request_geometry_valid = false;
    } else if (request_geometry_valid && (double_track || rail_track_count == 4U) && !crossover) {
        request_geometry_valid = four_continuation ?
            rail_four_track_continuation_requests(*four_continuation, requests) :
            rail_shared_pair_requests(rail_current_path, requests, {}, {}, rail_track_count, merge_tapers[0], merge_tapers[1]);
    } else if (request_geometry_valid) {
        request_geometry_valid = append_path(rail_current_path);
    }
    if (rail_track_count == 4U && request_geometry_valid &&
        rail_four_track_connects_existing(requests, four_continuation ? std::span<const rail::RailAllowedConnection>{four_continuation->allowed_connections} : std::span<const rail::RailAllowedConnection>{})) {
        request_geometry_valid = false;
        rail_current_path_reason = "4線の接続は準備中";
    }
    const bool building_occupied = !construction_anarchy && request_geometry_valid &&
        rail_requests_occupied(requests);
    if (building_occupied) {
        request_geometry_valid = false;
        rail_current_path_reason = "BuildingOccupied";
    }
    if (!request_geometry_valid || requests.empty()) {
        const auto* construction_error =
            rail_track_count == 4U && (((rail_pending_start_snap || rail_cursor_snap) && !four_continuation) ||
                rail_current_path_reason == "4線の接続は準備中") ?
                "4線の接続は準備中" :
            rail_current_path_reason == "BuildingOccupied" ?
                "Rail corridor enters an occupied building parcel" :
            rail_current_path_reason == "PairedPortTrackMismatch" ?
                "Double station rail must use the same track number at both station ports" :
            rail_current_path_reason == "PairedTrackUnavailable" ?
                "Double track needs two parallel rails here; use single track for an isolated spur" :
            rail_current_path_reason == "PairedPathInvalid" ?
                "Paired station approach is too short or has invalid geometry" :
            rail_current_path_reason == "CurveTooTight" ?
                "Rail curve is too tight; use a wider alignment" :
            rail_current_path_reason == "SharpAngle" ?
                "Rail connection angle is too sharp; approach the existing track more gradually" :
                "Rail track is too short or has invalid geometry";
        if (rejection_reason) *rejection_reason = construction_error;
        notification_feed.push(construction_error,
            ui::NotificationSeverity::Warning, utility_tick);
    } else {
        core::HitchScope hitch_scope_4("rail-commit", "requests", requests.size());
        const auto rail_phase_now = [&] {
            return perf_ui_soak ? std::chrono::steady_clock::now() :
                std::chrono::steady_clock::time_point{};
        };
        const auto rail_phase_started = rail_phase_now();
        auto history_before = capture_infrastructure_history();
        const auto rail_history_before_finished = rail_phase_now();
        const auto before_construction = rail_network.capture_persistent_state();
        const auto rail_rollback_snapshot_finished = rail_phase_now();
        terrain::TerrainEditResult rail_earthwork;
        rail::RailPlayerBundleRequest bundle_request;
        const auto& bundle_centre = four_continuation ? four_continuation->centre : paired_track_approach ? paired_centre : rail_current_path;
        if (four_continuation) bundle_request.allowed_connections = four_continuation->allowed_connections;
        for (const auto& point : bundle_centre)
            bundle_request.centreline.push_back({point.x, point.y});
        bundle_request.lane_count = (double_track || rail_track_count == 4U) && !crossover ? rail_track_count : 1U;
        core::log_format(core::LogLevel::Info,
            "Rail commit: lanes={} elevation={} requests={} start=({:.1f},{:.1f}) end=({:.1f},{:.1f})",
            bundle_request.lane_count, static_cast<unsigned>(requests.front().elevation_mode), requests.size(),
            bundle_centre.front().x, bundle_centre.front().y, bundle_centre.back().x, bundle_centre.back().y);
        bundle_request.request_lanes.resize(requests.size(), 0U);
        if (bundle_request.lane_count >= 2U) {
            const auto lane_segments = requests.size() / bundle_request.lane_count;
            // Lane indices follow the centreline's left normal, even
            // when the player selected the other existing rail first.
            const double pair_dx = requests[lane_segments].start_x - requests[0].start_x;
            const double pair_dz = requests[lane_segments].start_z - requests[0].start_z;
            const double centre_dx = bundle_centre[1].x - bundle_centre[0].x;
            const double centre_dz = bundle_centre[1].y - bundle_centre[0].y;
            const bool second_is_positive = (merge_tapers[0] > 0.0 || merge_tapers[1] > 0.0) ||
                -centre_dz * pair_dx + centre_dx * pair_dz > 0.0;
            for (std::size_t i = 0; i < requests.size(); ++i)
                bundle_request.request_lanes[i] = static_cast<std::uint8_t>(
                    (four_continuation || second_is_positive) ? i / lane_segments : bundle_request.lane_count - 1U - i / lane_segments);
        }
        const auto rail_build_started = rail_phase_now();
        const auto built = rail_network.build_tracks_with_earthworks_atomic(requests,
            terrain_heightfield, rail_earthwork, &water_geography,
            construction_anarchy ? rail::RailConstructionOccupancy{} :
                rail::RailConstructionOccupancy{rail_footprint_occupied},
            &bundle_request);
        const auto rail_build_finished = rail_phase_now();
        if (rejection_reason && !built.success())
            *rejection_reason = built.error + " status=" + std::to_string(static_cast<unsigned>(built.status));
        double total_cost = 0.0;
        for (const auto& segment : built.segments)
            total_cost += segment.estimated_cost;
        total_cost = scaled_construction_cost(total_cost);
        const bool affordable =
            total_cost <= visual_finance.available_construction_cash() + 1.0e-6;
        bool station_port_contract_valid = built.success();
        if (station_port_contract_valid && paired_track_approach &&
            !construction_anarchy) {
            const std::size_t primary_segment_count =
                rail_current_path.size() - 1U;
            const std::size_t paired_segment_count =
                rail_current_paired_path.size() - 1U;
            station_port_contract_valid =
                built.segments.size() ==
                    primary_segment_count + paired_segment_count;
            const auto endpoint_matches = [&](const auto& snap,
                std::size_t segment_index, bool from) {
                return !snap || snap->kind != rail::RailSnapKind::StationPort ||
                    (segment_index < built.segments.size() &&
                        (from ? built.segments[segment_index].from :
                            built.segments[segment_index].to) == snap->node_id);
            };
            station_port_contract_valid = station_port_contract_valid &&
                endpoint_matches(rail_pending_start_snap, 0U, true) &&
                endpoint_matches(rail_cursor_snap,
                    primary_segment_count - 1U, false);
            const auto paired_start = rail_pending_start_snap &&
                    rail_pending_start_snap->kind == rail::RailSnapKind::StationPort ?
                rail_network.parallel_station_port(*rail_pending_start_snap) :
                std::optional<rail::RailStationPort>{};
            const auto paired_end = rail_cursor_snap &&
                    rail_cursor_snap->kind == rail::RailSnapKind::StationPort ?
                rail_network.parallel_station_port(*rail_cursor_snap) :
                std::optional<rail::RailStationPort>{};
            station_port_contract_valid = station_port_contract_valid &&
                (!paired_start ||
                    built.segments[primary_segment_count].from ==
                        paired_start->node_id) &&
                (!paired_end ||
                    built.segments[primary_segment_count +
                        paired_segment_count - 1U].to ==
                        paired_end->node_id);

            // With two station endpoints, both
            // platform tracks must immediately be
            // routable. This catches a visually
            // touching but topologically free end
            // before the player pays for it.
            if (station_port_contract_valid && rail_pending_start_snap &&
                rail_cursor_snap &&
                rail_pending_start_snap->kind == rail::RailSnapKind::StationPort &&
                rail_cursor_snap->kind == rail::RailSnapKind::StationPort &&
                rail_pending_start_snap->station_id !=
                    rail_cursor_snap->station_id) {
                const auto first_track =
                    rail_pending_start_snap->track_index & ~1U;
                for (std::uint32_t track = first_track;
                    track < first_track + 2U; ++track) {
                    const auto start_stop = rail_network.station_stop(
                        rail_pending_start_snap->station_id, track);
                    const auto end_stop = rail_network.station_stop(
                        rail_cursor_snap->station_id, track);
                    rail::RailServiceStop start_ref{};
                    rail::RailServiceStop end_ref{};
                    if (start_stop && end_stop) {
                        start_ref.station_id = start_stop->station_id;
                        start_ref.stop_node_id = start_stop->node_id;
                        start_ref.track_index = start_stop->track_index;
                        end_ref.station_id = end_stop->station_id;
                        end_ref.stop_node_id = end_stop->node_id;
                        end_ref.track_index = end_stop->track_index;
                    }
                    if (!start_stop || !end_stop ||
                        rail_network.route_between_stops(start_ref,
                            end_ref).empty()) {
                        station_port_contract_valid = false;
                        break;
                    }
                }
            }
        }
        if (built.success() && !station_port_contract_valid) {
            if (rejection_reason) *rejection_reason = "StationPortContractRejected";
            if (!rail_earthwork.delta.empty())
                (void)terrain::apply_terrain_delta(terrain_heightfield,rail_earthwork.delta,false);
            std::string rollback_error;
            (void)rail_network.restore_persistent_state(
                before_construction, &rollback_error);
            notification_feed.push(
                "Station connection rejected: both platform tracks must attach to real station ports",
                ui::NotificationSeverity::Warning, utility_tick);
            audio_bridge.command_failed(audio::PlayerAudioAction::Rail,
                utility_tick);
        } else if (built.success() && !affordable) {
            if (rejection_reason) *rejection_reason = "InsufficientFunds";
            if (!rail_earthwork.delta.empty())
                (void)terrain::apply_terrain_delta(terrain_heightfield,rail_earthwork.delta,false);
            std::string rollback_error;
            (void)rail_network.restore_persistent_state(
                before_construction, &rollback_error);
            notification_feed.push("Insufficient funds",
                ui::NotificationSeverity::Warning, utility_tick);
            audio_bridge.command_failed(audio::PlayerAudioAction::Rail,
                utility_tick);
        } else if (built.success()) {
            const auto rail_terrain_started = rail_phase_now();
            if (rail_earthwork.success) refresh_after_terrain_edit(rail_earthwork);
            const auto rail_terrain_finished = rail_phase_now();
            (void)record_construction_expense("線路", total_cost);
            for (std::size_t n = 1; n < rail_current_path.size(); ++n)
                (void)visual_land_value.complete_segment(land_use::InfrastructurePlanKind::Rail,
                    rail_current_path[n-1].x, rail_current_path[n-1].y,
                    rail_current_path[n].x, rail_current_path[n].y, utility_tick);
            // Vacant zoning crossed by the new
            // railway must not later develop into
            // a building on top of the track.
            const auto rail_parcels_started = rail_phase_now();
            refresh_zoned_parcels();
            const auto rail_parcels_finished = rail_phase_now();
            notification_feed.push("Rail track built", ui::NotificationSeverity::Info, utility_tick);
            (void)game_session.record_action(game::TutorialAction::RailTrackBuilt, utility_tick);
            audio_bridge.command_succeeded(audio::PlayerAudioAction::Rail, utility_tick, audio::AudioWorldPosition{static_cast<float>(rail_cursor.x), 0.0F, static_cast<float>(rail_cursor.y)});
            if (crossover) {
                notification_feed.push("Rail crossover built; both main tracks were retained",
                    ui::NotificationSeverity::Info, utility_tick);
            } else if (paired_track_approach) {
                notification_feed.push("Double track built: both rails connected atomically",
                    ui::NotificationSeverity::Info, utility_tick);
            }
            const auto rail_history_after_started = rail_phase_now();
            push_infrastructure_history(std::move(history_before));
            const auto rail_history_after_finished = rail_phase_now();
            if (perf_ui_soak) {
                const auto elapsed_ms = [](auto a, auto b) {
                    return std::chrono::duration<double, std::milli>(b - a).count();
                };
                const double total = elapsed_ms(rail_phase_started, rail_history_after_finished);
                const double history_before_ms = elapsed_ms(rail_phase_started, rail_history_before_finished);
                const double rollback_snapshot_ms = elapsed_ms(rail_history_before_finished, rail_rollback_snapshot_finished);
                const double build_ms = elapsed_ms(rail_build_started, rail_build_finished);
                const double terrain_ms = elapsed_ms(rail_terrain_started, rail_terrain_finished);
                const double parcels_ms = elapsed_ms(rail_parcels_started, rail_parcels_finished);
                const double history_after_ms = elapsed_ms(rail_history_after_started, rail_history_after_finished);
                const double other_ms = total - history_before_ms - rollback_snapshot_ms - build_ms - terrain_ms -
                    parcels_ms - history_after_ms;
                core::log_format(core::LogLevel::Info,
                    "Rail commit phases: total={:.3f} history_before={:.3f} rollback_snapshot={:.3f} build_atomic={:.3f} terrain_refresh={:.3f} parcels={:.3f} history_after={:.3f} other={:.3f} requests={}",
                    total, history_before_ms, rollback_snapshot_ms, build_ms, terrain_ms, parcels_ms,
                    history_after_ms, other_ms, requests.size());
            }
            rail_placement_succeeded = true;
        } else {
            notification_feed.push("Rail track invalid; no partial track was built",
                ui::NotificationSeverity::Warning, utility_tick);
            audio_bridge.command_failed(audio::PlayerAudioAction::Rail,
                utility_tick);
        }
    }
    if (rail_placement_succeeded) {
        rail_pending_start.reset();
        rail_pending_start_snap.reset();
        rail_pending_control.reset();
    }
    preview_upload_required = true;
    return rail_placement_succeeded;
};

const auto commit_rail_station = [&](ui::UiControlId option) {
    core::HitchScope hitch_scope_5("station-commit", "stations", rail_network.stations().size());
    const auto station_mode = option == ui::UiControlId::RailStationElevated ? rail::RailElevationMode::Elevated :
        option == ui::UiControlId::RailStationUnderground ? rail::RailElevationMode::Underground :
        (option == ui::UiControlId::RailStationLocal ||
            option == ui::UiControlId::RailStationCentral || option == ui::UiControlId::RailStationIsland) ?
            rail_selected_elevation : rail::RailElevationMode::Surface;
    const auto station_layout = rail_station_layout_for_control(option);
    const auto station_spec = rail::rail_station_layout_spec(station_layout);
    const auto platform_length = app::station_platform_length(station_layout, rail_station_platform_cars);
    const auto station_cost = scaled_construction_cost(
        rail_station_cost_for_layout(station_layout, platform_length));
    const bool station_affordable = station_cost <=
        visual_finance.available_construction_cash() + 1.0e-6;
    auto history_before = capture_infrastructure_history();
    const auto id = !rail_station_placement_preview.valid || !station_affordable ? 0U :
        rail_network.add_station(
            rail_station_placement_origin.x,
            rail_station_placement_origin.y,
            "Station " + std::to_string(
                rail_network.stations().size() + 1U),
            terrain_heightfield, station_spec.platforms, station_mode,
            {}, station_layout,
            rail_station_placement_preview.footprint.rotation, platform_length,
            station_layout == rail::RailStationLayout::IslandTwoTrack &&
                rail_station_platform_cars >= rail::island_concourse::default_cars);
    if (id != 0U) {
        refresh_zoned_parcels();
        std::string preload_warning;
        if (!prime_station_asset_decorators("station placement", &preload_warning) &&
            !preload_warning.empty()) {
            notification_feed.push(preload_warning,
                ui::NotificationSeverity::Warning, utility_tick);
        }
        (void)record_construction_expense("鉄道駅",
            station_cost);
        push_infrastructure_history(std::move(history_before));
        (void)game_session.record_action(game::TutorialAction::RailStationBuilt, utility_tick);
        audio_bridge.command_succeeded(audio::PlayerAudioAction::Rail, utility_tick,
            audio::AudioWorldPosition{static_cast<float>(
                rail_station_placement_preview.footprint.x), 0.0F,
                static_cast<float>(
                    rail_station_placement_preview.footprint.z)});
    }
    else {
        notification_feed.push(!station_affordable ? "Insufficient funds" :
            rail_station_placement_preview.reason == "Collision" ?
                "Station footprint enters an occupied parcel or facility" :
            rail_station_placement_preview.reason == "RoadOccupied" ?
                "Station footprint overlaps a surface road" :
            rail_station_placement_preview.reason == "NotConnected" ?
                "Place the station beside a surface road" :
            rail_station_placement_preview.reason == "TerrainUneven" ?
                "Station site is too uneven; level the full station footprint" :
                "Station location invalid",
            ui::NotificationSeverity::Warning, utility_tick);
        audio_bridge.command_failed(audio::PlayerAudioAction::Rail,
            utility_tick);
    }
    return id != 0U;
};

const auto commit_rail_depot = [&]() {
    bool placed = false;
    core::HitchScope hitch_scope_6("depot-commit", "depots", rail_network.depots().size());
    const auto depot_cost = scaled_construction_cost(
        rail_depot_construction_cost);
    const bool depot_affordable = depot_cost <=
        visual_finance.available_construction_cash() + 1.0e-6;
    if (!depot_affordable) {
        notification_feed.push("Insufficient funds",
            ui::NotificationSeverity::Warning, utility_tick);
        audio_bridge.command_failed(audio::PlayerAudioAction::Rail,
            utility_tick);
    } else if (!rail_depot_placement_preview.valid) {
        const auto message = rail_depot_placement_preview.reason == "Collision" ?
                "The full 104 x 29 m depot site overlaps a building or facility" :
            rail_depot_placement_preview.reason == "RailOccupied" ?
                "The depot site overlaps another railway" :
            rail_depot_placement_preview.reason == "RoadOccupied" ?
                "The depot site overlaps a surface road" :
            rail_depot_placement_preview.reason == "TerrainUneven" ?
                "The depot site is too uneven; level the full 104 x 29 m parcel" :
                "Depot location invalid";
        notification_feed.push(message,
            ui::NotificationSeverity::Warning, utility_tick);
        audio_bridge.command_failed(audio::PlayerAudioAction::Rail,
            utility_tick);
    } else {
        auto history_before = capture_infrastructure_history();
        const auto id = rail_network.add_depot(rail_cursor.x, rail_cursor.y,
            terrain_heightfield, 8U,
            rail_depot_placement_preview.footprint.rotation);
        if (id != 0U) {
            placed = true;
            (void)clear_zoning_under_footprint({
                rail_depot_placement_preview.footprint.x -
                    rail_depot_placement_preview.footprint.width * 0.5,
                rail_depot_placement_preview.footprint.z -
                    rail_depot_placement_preview.footprint.depth * 0.5,
                rail_depot_placement_preview.footprint.x +
                    rail_depot_placement_preview.footprint.width * 0.5,
                rail_depot_placement_preview.footprint.z +
                    rail_depot_placement_preview.footprint.depth * 0.5,
                rail_depot_placement_preview.footprint.rotation});
            refresh_zoned_parcels();
            (void)record_construction_expense("鉄道車庫",
                depot_cost);
            push_infrastructure_history(std::move(history_before));
            (void)game_session.record_action(game::TutorialAction::RailDepotBuilt, utility_tick);
            audio_bridge.command_succeeded(audio::PlayerAudioAction::Rail, utility_tick,
                audio::AudioWorldPosition{static_cast<float>(rail_cursor.x), 0.0F,
                    static_cast<float>(rail_cursor.y)});
            notification_feed.push("Rail depot placed; connect track to its highlighted throat",
                ui::NotificationSeverity::Info, utility_tick);
        } else {
            notification_feed.push("Depot location invalid", ui::NotificationSeverity::Warning,
                utility_tick);
            audio_bridge.command_failed(audio::PlayerAudioAction::Rail,
                utility_tick);
        }
    }
    return placed;
};

const auto commit_world_demolition = [&](std::string_view target = {}) {
    core::HitchScope hitch_scope_1("demolition-click", "buildings", parcel_buildings.buildings().size());
    const auto point_in_footprint = [&](const building::ParcelFootprint& footprint) {
        const double dx = cursor.x - footprint.center_x;
        const double dz = cursor.y - footprint.center_z;
        const double cosine = std::cos(footprint.rotation);
        const double sine = std::sin(footprint.rotation);
        const double local_x = dx * cosine + dz * sine;
        const double local_z = -dx * sine + dz * cosine;
        return std::abs(local_x) <= footprint.width * 0.5 + 0.5 &&
            std::abs(local_z) <= footprint.depth * 0.5 + 0.5;
    };
    bool removed = false;
    bool demolition_blocked = false;
    bool refresh_parcels_after_removal = false;
    std::string removed_label;
    auto history_before = capture_infrastructure_history(true);
    std::vector<building::DemolishedBuilding> demolished_buildings;
    // Removals that free buildable land keep the city-wide
    // building snapshot, so undo cannot rebuild over new growth.
    bool frees_buildable_land = true;

    // Solid objects win over the networks running under or
    // through them. This keeps clicking a station, depot or
    // building from unexpectedly deleting one short rail or
    // road segment below the cursor.
    if (const auto* entity = target != "rail" ? pick_building_from_ray(
            cursor_ray_origin, cursor_ray_direction) : nullptr) {
        core::HitchScope hitch_scope_2("building-remove", "buildings", parcel_buildings.buildings().size());
        const building::BuildingReference reference{entity->id, entity->generation};
        auto demolition = parcel_buildings.demolition_record(reference);
        removed = demolition && parcel_buildings.demolish(reference);
        if (removed) {
            demolished_buildings.push_back(std::move(*demolition));
            frees_buildable_land = false;
            parcel_visual_pages = graphics::project_parcel_buildings(parcel_buildings,
                building_projection.assets(), utility_tick, nullptr, &terrain_heightfield);
            parcel_projection_cache_valid = false;
            (void)rebuild_authored_buildings();
            append_visual_scene_building();
            building_upload_required = true;
            removed_label = "Building demolished";
        }
    }
    if (target.empty() && !removed && !demolition_blocked) {
        for (const auto& station : rail_network.stations()) {
            const auto site = rail::rail_station_site_layout(station,
                rail_network.station_heading_radians(station.id));
            if (std::none_of(site.protected_footprints().begin(),
                    site.protected_footprints().end(), point_in_footprint)) continue;
            removed = rail_network.remove_station(station.id);
            if (removed) {
                refresh_parcels_after_removal = true;
                removed_label = "Rail station demolished";
            }
            break;
        }
    }
    if (target.empty() && !removed && !demolition_blocked) {
        for (const auto& depot : rail_network.depots()) {
            if (!point_in_footprint(rail_depot_site(depot.x, depot.z,
                    depot.heading_radians).footprint)) continue;
            removed = rail_network.remove_depot(depot.id);
            if (removed) {
                refresh_parcels_after_removal = true;
                removed_label = "Rail depot demolished";
            }
            break;
        }
    }
    if (target.empty() && !removed && !demolition_blocked) {
        for (const auto& facility : utility_facility_placements) {
            if (!point_in_footprint({facility.x, facility.z, facility.width,
                    facility.depth, facility.rotation})) continue;
            const auto node = facility.id;
            if (std::any_of(power_network.generators().begin(), power_network.generators().end(),
                [&](const auto& generator) {
                    return generator.node == node && std::any_of(disasters.disabled_generators().begin(),
                        disasters.disabled_generators().end(), [&](const auto& outage) { return outage.id == generator.id; });
                })) {
                demolition_blocked = true;
                break;
            }
            const bool owns_node = !is_aggregate_utility_node(node);
            if(telecom_kind(facility.kind)) power_network.clear_demands();
            if (water::water_facility(facility.kind)) {
                std::vector<std::uint64_t> pipes;
                std::vector<std::uint64_t> sources;
                std::vector<std::uint64_t> treatments;
                if (owns_node) for (const auto& pipe : water_network.pipes())
                    if (pipe.from == node || pipe.to == node) pipes.push_back(pipe.id);
                for (const auto& source : water_network.sources())
                    if (source.node == node) sources.push_back(source.id);
                for (const auto& treatment : water_network.treatments())
                    if (treatment.node == node) treatments.push_back(treatment.id);
                for (const auto id : pipes) (void)water_network.remove_pipe(id);
                for (const auto id : sources) (void)water_network.remove_source(id);
                for (const auto id : treatments) (void)water_network.remove_treatment(id);
            } else if (water::sewage_facility(facility.kind)) {
                std::vector<std::uint64_t> pipes;
                std::vector<std::uint64_t> treatments;
                if (owns_node) for (const auto& pipe : sewage_network.pipes())
                    if (pipe.from == node || pipe.to == node) pipes.push_back(pipe.id);
                for (const auto& treatment : sewage_network.treatments())
                    if (treatment.node == node) treatments.push_back(treatment.id);
                for (const auto id : pipes) (void)sewage_network.remove_pipe(id);
                for (const auto id : treatments) (void)sewage_network.remove_treatment(id);
            } else {
                std::vector<std::uint64_t> lines;
                std::vector<std::uint64_t> generators;
                if (owns_node) for (const auto& line : power_network.lines())
                    if (line.from == node || line.to == node) lines.push_back(line.id);
                for (const auto& generator : power_network.generators())
                    if (generator.node == node) generators.push_back(generator.id);
                for (const auto id : lines) (void)power_network.remove_line(id);
                for (const auto id : generators) (void)power_network.remove_generator(id);
            }
            // Current facilities own a dedicated shared node.
            // Preserve aggregate anchors when loading a save
            // produced before that invariant was enforced.
            if (owns_node) {
                (void)water_network.remove_node(node);
                (void)sewage_network.remove_node(node);
                (void)power_network.remove_node(node);
            }
            utility_placements.erase(std::remove_if(utility_placements.begin(),
                utility_placements.end(), [node](const auto& placement) {
                    return placement.id == node;
                }), utility_placements.end());
            utility_facility_placements.erase(std::remove_if(
                utility_facility_placements.begin(), utility_facility_placements.end(),
                [node](const auto& placement) { return placement.id == node; }),
                utility_facility_placements.end());
            (void)rebuild_authored_buildings();
            append_visual_scene_building();
            building_upload_required = true;
            removed = true;
            removed_label = "Utility facility demolished";
            break;
        }
    }
    if (target.empty() && !removed && !demolition_blocked) {
        for (const auto& facility : visual_civic.facilities()) {
            const auto [width, depth] = civic_facility_dimensions(facility.service, facility.archetype);
            if (!point_in_footprint({facility.x, facility.z, width, depth,
                    facility.rotation})) continue;
            removed = visual_civic.remove_facility(facility.id);
            if (removed) {
                (void)rebuild_authored_buildings();
                append_visual_scene_building();
                building_upload_required = true;
                removed_label = "Civic facility demolished";
            }
            break;
        }
    }

    if (target != "building" && !removed && !demolition_blocked) {
        const auto [nearest_edge, nearest_edge_fraction] = pick_demolition_rail();
        if (nearest_edge != 0U) {
            core::HitchScope hitch_scope_3("rail-demolish", "edges", rail_network.edges().size());
            const auto selected_track = std::find_if(rail_network.edges().begin(),
                rail_network.edges().end(), [nearest_edge](const auto& edge) {
                    return edge.id == nearest_edge;
                });
            const bool bundled_track = selected_track != rail_network.edges().end() &&
                selected_track->bundle_id != 0U;
            const bool build_operation = selected_track != rail_network.edges().end() &&
                selected_track->build_operation_id != 0U;
            const auto removed_segments = build_operation ?
                rail_network.remove_build_operation(nearest_edge) :
                rail_network.remove_track_section(nearest_edge, nearest_edge_fraction);
            removed = removed_segments != 0U;
            if (removed) {
                refresh_parcels_after_removal = true;
                removed_label = build_operation ?
                    "Rail build demolished (" + std::to_string(removed_segments) + " segments)" :
                    bundled_track ? "Rail bundle demolished (1 section)" :
                    removed_segments > 1U ?
                    "Rail section demolished (" +
                        std::to_string(removed_segments) + " segments)" :
                    "Rail track demolished";
            }
        }
    }

    if (target.empty() && !removed && !demolition_blocked) {
        const auto road = terrain::pick_demolition_road_ray(terrain_heightfield, road_source,
            cursor_ray_origin, cursor_ray_direction,
            std::max(0.8, camera.world_height * 0.015), underground_view);
        if (road) {
            // Keep road/corridor cleanup in its existing
            // validated command path.
            player_commands.enqueue(ui::RemoveRoadCommand{*road});
            removed = true;
            removed_label = "Road queued for demolition";
        }
    }
    if (target.empty() && !removed && !demolition_blocked && zoning.remove_at(cursor.x, cursor.y)) {
        refresh_zoned_parcels();
        removed = true;
        frees_buildable_land = false;
        removed_label = "Zoning removed";
    }

    if (removed) {
        if (removed_label != "Road queued for demolition") {
            if (refresh_parcels_after_removal) refresh_zoned_parcels();
            if (road_distribution.enabled) (void)refresh_utility_coverage();
            invalidate_visible_zoning_grid();
            if (!frees_buildable_land) history_before.parcel_buildings.reset();
            push_infrastructure_history(std::move(history_before),
                std::move(demolished_buildings));
            geometry_dirty = true;
            ++rail_visual_invalidation;
            prepare_telecom_power_loads();
            (void)utility_loop.update(utility_tick, true);
            (void)power_loop.update(utility_tick, true);
            city_services_last_update = UINT64_MAX;
            update_city_services();
            audio_bridge.command_succeeded(audio::PlayerAudioAction::Demolition,
                utility_tick, audio::AudioWorldPosition{static_cast<float>(cursor.x),
                    0.0F, static_cast<float>(cursor.y)});
            notification_feed.push(removed_label,
                ui::NotificationSeverity::Info, utility_tick);
        }
    } else {
        notification_feed.push(demolition_blocked ?
            "災害で停止した発電所は復旧後に撤去できます。汚染中の原子炉は安全確保が必要です。" : "Nothing removable here",
            demolition_blocked ? ui::NotificationSeverity::Warning : ui::NotificationSeverity::Info, utility_tick);
        audio_bridge.command_failed(audio::PlayerAudioAction::Demolition,
            utility_tick);
    }
    preview_upload_required = true;
    return removed;
};

