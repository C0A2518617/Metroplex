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
                if (world_click && player_ui.tool == ui::PlayerTool::Inspect) {
                    cancel_station_extension();
                    cancel_station_module();
                    world_selection.clear(); selected.reset(); road_cache.set_selected({});
                    double nearest_distance = std::numeric_limits<double>::infinity();
                    ui::SelectionRef nearest_selection{};
                    // Visible road actors precede road and facade selection.
                    for (const auto& group : inspectable_road_actors.groups) {
                        const bool vehicle=graphics::road_actor_instance_template_is_vehicle(group.template_key);
                        for (const auto& actor : group.instances) {
                            const double dx=cursor.x-actor.position[0],dz=cursor.y-actor.position[2];
                            const double along=dx*std::cos(actor.yaw)+dz*std::sin(actor.yaw);
                            const double across=-dx*std::sin(actor.yaw)+dz*std::cos(actor.yaw);
                            if(std::abs(along)>(vehicle?2.6:.5)||std::abs(across)>(vehicle?1.15:.5))continue;
                            const double distance=std::hypot(dx,dz);
                            if(distance>=nearest_distance)continue;
                            nearest_distance=distance;
                            nearest_selection={vehicle?ui::SelectionKind::Vehicle:ui::SelectionKind::Pedestrian,actor.stable_id,0};
                        }
                    }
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
                        if (nearest_selection.kind == ui::SelectionKind::Road) { selected = nearest_selection.id; road_cache.set_selected(selected); }
                        (void)game_session.record_action(game::TutorialAction::EntityInspected, utility_tick);
                    } else { player_ui.selected_entity.reset(); notification_feed.push("Nothing to inspect here", ui::NotificationSeverity::Info, utility_tick); }
                    if (experience_course) {
                        core::log_format(core::LogLevel::Info,
                            "Experience inspection input: cursor=({}, {}) tool={} selected-kind={} selected-id={}",
                            cursor.x, cursor.y, static_cast<unsigned>(player_ui.tool),
                            static_cast<unsigned>(nearest_selection.kind), nearest_selection.id);
                    }
                    page_upload_required = true;
                } else if (world_click && player_ui.tool == ui::PlayerTool::Demolition) {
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
                    if (const auto* entity = pick_building_from_ray(
                            cursor_ray_origin, cursor_ray_direction)) {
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
                    if (!removed && !demolition_blocked) {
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
                    if (!removed && !demolition_blocked) {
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
                    if (!removed && !demolition_blocked) {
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
                            if (facility.kind == ui::UtilityFacilityKind::WaterPlant) {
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
                            } else if (facility.kind == ui::UtilityFacilityKind::SewagePlant) {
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
                    if (!removed && !demolition_blocked) {
                        for (const auto& facility : visual_civic.facilities()) {
                            const auto [width, depth] = civic_facility_dimensions(facility.service);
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

                    if (!removed && !demolition_blocked) {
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

                    if (!removed && !demolition_blocked) {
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
                    if (!removed && !demolition_blocked && zoning.remove_at(cursor.x, cursor.y)) {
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
                            cached_rail_render_hash = std::numeric_limits<std::uint64_t>::max();
                            cached_rail_render_lod.reset();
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
                                    notification_feed.push(construction_error,
                                        ui::NotificationSeverity::Warning, utility_tick);
                                } else {
                                    core::HitchScope hitch_scope_4("rail-commit", "requests", requests.size());
                                    auto history_before = capture_infrastructure_history();
                                    const auto before_construction = rail_network.capture_persistent_state();
                                    terrain::TerrainEditResult rail_earthwork;
                                    rail::RailPlayerBundleRequest bundle_request;
                                    const auto& bundle_centre = four_continuation ? four_continuation->centre : paired_track_approach ? paired_centre : rail_current_path;
                                    if (four_continuation) bundle_request.allowed_connections = four_continuation->allowed_connections;
                                    for (const auto& point : bundle_centre)
                                        bundle_request.centreline.push_back({point.x, point.y});
                                    bundle_request.lane_count = (double_track || rail_track_count == 4U) && !crossover ? rail_track_count : 1U;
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
                                    const auto built = rail_network.build_tracks_with_earthworks_atomic(requests,
                                        terrain_heightfield, rail_earthwork, &water_geography,
                                        construction_anarchy ? rail::RailConstructionOccupancy{} :
                                            rail::RailConstructionOccupancy{rail_footprint_occupied},
                                        &bundle_request);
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
                                        if (rail_earthwork.success) refresh_after_terrain_edit(rail_earthwork);
                                        (void)record_construction_expense("線路", total_cost);
                                        for (std::size_t n = 1; n < rail_current_path.size(); ++n)
                                            (void)visual_land_value.complete_segment(land_use::InfrastructurePlanKind::Rail,
                                                rail_current_path[n-1].x, rail_current_path[n-1].y,
                                                rail_current_path[n].x, rail_current_path[n].y, utility_tick);
                                        // Vacant zoning crossed by the new
                                        // railway must not later develop into
                                        // a building on top of the track.
                                        refresh_zoned_parcels();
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
                                        push_infrastructure_history(std::move(history_before));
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
                            }
                        } else if (option == ui::UiControlId::RailStation || option == ui::UiControlId::RailStationSurface ||
                            option == ui::UiControlId::RailStationElevated || option == ui::UiControlId::RailStationUnderground ||
                            option == ui::UiControlId::RailStationLocal || option == ui::UiControlId::RailStationCentral || option == ui::UiControlId::RailStationIsland) {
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
                                    rail_station_placement_preview.footprint.rotation, platform_length);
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
                        } else if (player_ui.active_option == ui::UiControlId::RailDepot) {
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
                                notification_feed.push("Select a station; click a coloured stop point to choose its track",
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
                                        "Add another station or confirm the line.";
                                    rail_line_error = false;
                                    notification_feed.push(std::string(picked_stop.explicit_platform ?
                                            "Rail stop selected explicitly: track " :
                                            "Rail stop selected automatically: track ") +
                                        std::to_string(picked_stop.stop->track_index + 1U),
                                        ui::NotificationSeverity::Info, utility_tick);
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
                                    civic_facility_capacity});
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

                const bool demolition_hover_active = game_active && world_input_allowed &&
                    !simulation_priority_mode && player_ui.screen == ui::UiScreen::City &&
                    player_ui.tool == ui::PlayerTool::Demolition;
                if (demolition_hover_active != demolition_rail_hover_active ||
                    (demolition_hover_active && (world_click ||
                        cached_rail_render_hash == std::numeric_limits<std::uint64_t>::max() ||
                        cursor.x != demolition_rail_hover_cursor.x || cursor.y != demolition_rail_hover_cursor.y ||
                        !std::equal(std::begin(cursor_ray_origin), std::end(cursor_ray_origin),
                            demolition_rail_hover_ray_origin.begin()) ||
                        !std::equal(std::begin(cursor_ray_direction), std::end(cursor_ray_direction),
                            demolition_rail_hover_ray_direction.begin()) ||
                        camera.world_height != demolition_rail_hover_height ||
                        underground_view != demolition_rail_hover_underground))) {
                    demolition_rail_hover_active = demolition_hover_active;
                    demolition_rail_hover_cursor = cursor;
                    std::copy(std::begin(cursor_ray_origin), std::end(cursor_ray_origin),
                        demolition_rail_hover_ray_origin.begin());
                    std::copy(std::begin(cursor_ray_direction), std::end(cursor_ray_direction),
                        demolition_rail_hover_ray_direction.begin());
                    demolition_rail_hover_height = camera.world_height;
                    demolition_rail_hover_underground = underground_view;
                    demolition_rail_hover_edges.clear();
                    if (demolition_hover_active) {
                        const auto [edge, fraction] = pick_demolition_rail();
                        (void)fraction;
                        if (edge != 0U) demolition_rail_hover_edges = rail_network.edges_in_build_operation(edge);
                    }
                    preview_upload_required = true;
                }
