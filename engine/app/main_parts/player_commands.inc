        const auto process_player_commands = [&](std::uint64_t measured_sequence = 0U) {
            std::optional<ui::PlayerCommandResult> measured_result;
            // Called every frame: wait for the worker only when there is something to commit.
            if (player_commands.size() != 0U) terrain_water_publish(true);
            core::HitchScope hitch_scope_1("commands", "roads", road_source.segments().size());
            const auto road_profile_unlocked = [&](transport::RoadProfile profile) {
                if (profile == transport::RoadProfile::Collector)
                    return game_session.is_unlocked(game::UnlockId::Collector);
                if (profile == transport::RoadProfile::Arterial)
                    return game_session.is_unlocked(game::UnlockId::Arterial);
                if (profile == transport::RoadProfile::HighCapacity)
                    return game_session.is_unlocked(game::UnlockId::Highway);
                return game_session.is_unlocked(game::UnlockId::LocalStreet);
            };
            for (const auto& command : player_commands.drain()) {
                const auto gate_cash_before = roads_zones_gate_requested ? visual_finance.cash_balance() : 0.0;
                const auto gate_command_kind = std::visit([&](const auto& payload) -> std::string_view {
                    using T = std::decay_t<decltype(payload)>;
                    if constexpr (std::is_same_v<T, ui::BuildRoadCommand>) return "road";
                    else if constexpr (std::is_same_v<T, ui::BuildRoadGridCommand>) return "road_grid";
                    else if constexpr (std::is_same_v<T, ui::ApplyZoneCommand>) return "zone";
                    else if constexpr (std::is_same_v<T, ui::PlaceUtilityFacilityCommand> || std::is_same_v<T, ui::PlaceCivicCommand>)
                        return roads_zones_gate.is_facility_command(command.sequence) ? "facility" : "forbidden";
                    else if constexpr (std::is_same_v<T, ui::IssueMunicipalBondCommand>)
                        return roads_zones_gate.is_bond_command(command.sequence) ? "bond" : "forbidden";
                    else return "forbidden";
                }, command.payload);
                auto result = ui::validate_command(command);
                std::optional<game::TutorialAction> tutorial_action;
                if (!result.success()) {
                    if (roads_zones_gate_requested && roads_zones_gate.opened())
                        roads_zones_gate.command(command.sequence, utility_tick, gate_command_kind, gate_command_kind != "forbidden",
                            false, false, result.estimated_cost, gate_cash_before, visual_finance.cash_balance(), result.message_key, unsigned(result.code), result.code == ui::CommandResultCode::InsufficientFunds);
                    notification_feed.push(result.message_key, ui::NotificationSeverity::Warning, utility_tick);
                    core::log_format(core::LogLevel::Warning, "Player command {} rejected: {}", command.sequence, result.message_key);
                    if (command.sequence == measured_sequence) measured_result = result;
                    continue;
                }
                std::visit([&](const auto& payload) {
                    using T = std::decay_t<decltype(payload)>;
                    if constexpr (std::is_same_v<T, ui::SetSimulationSpeedCommand>) {
                        const auto previous_speed = player_ui.speed;
                        player_ui.speed = payload.speed;
                        if (payload.speed != ui::SimulationSpeed::Paused)
                            pause_resume_speed = payload.speed;
                        result.state_changed = previous_speed != payload.speed;
                        if (previous_speed == ui::SimulationSpeed::Paused &&
                            payload.speed != ui::SimulationSpeed::Paused) {
                            game_session.acknowledge_critical_pause();
                        }
                        if (result.state_changed) tutorial_action = previous_speed == ui::SimulationSpeed::Paused && payload.speed != ui::SimulationSpeed::Paused ?
                            game::TutorialAction::SimulationStarted : game::TutorialAction::SimulationSpeedChanged;
                    } else if constexpr (std::is_same_v<T, ui::SetTaxRateCommand>) {
                        result.state_changed = visual_finance.set_tax_rate(payload.category, payload.rate);
                        news_policy_dirty |= result.state_changed;
                        if (!result.state_changed) result.code = ui::CommandResultCode::InvalidInput;
                    } else if constexpr (std::is_same_v<T, ui::SetFundingCommand>) {
                        result.state_changed = visual_finance.set_civic_funding(payload.service, payload.funding);
                        news_policy_dirty |= result.state_changed;
                        if (!result.state_changed) result.code = ui::CommandResultCode::InvalidInput;
                    } else if constexpr (std::is_same_v<T, ui::SetHealthcareFeeCommand>) {
                        result.state_changed = visual_finance.set_healthcare_user_fee(payload.tier, payload.rate);
                        news_policy_dirty |= result.state_changed;
                        if (!result.state_changed) result.code = ui::CommandResultCode::InvalidInput;
                    } else if constexpr (std::is_same_v<T, ui::SetHouseholdSupportCommand>) {
                        result.state_changed = visual_finance.set_household_support(payload.tier, payload.amount_per_resident);
                        news_policy_dirty |= result.state_changed;
                        if (!result.state_changed) result.code = ui::CommandResultCode::InvalidInput;
                    } else if constexpr (std::is_same_v<T, ui::IssueMunicipalBondCommand>) {
                        finance_debt_status_action = "issue";
                        result.state_changed = visual_finance.issue_bond(payload.amount, payload.term_years);
                        news_policy_dirty |= result.state_changed;
                        finance_debt_status_code = result.state_changed ? "issued" : "limit";
                        ++finance_debt_status_revision;
                        if (!result.state_changed) result.code = ui::CommandResultCode::CapacityConstraint;
                    } else if constexpr (std::is_same_v<T, ui::RedeemMunicipalBondCommand>) {
                        finance_debt_status_action = "redeem";
                        result.state_changed = visual_finance.redeem_bond(payload.bond_id, payload.amount);
                        news_policy_dirty |= result.state_changed;
                        finance_debt_status_code = result.state_changed ? "redeemed" : "funds";
                        ++finance_debt_status_revision;
                        if (!result.state_changed) result.code = ui::CommandResultCode::InsufficientFunds;
                    } else if constexpr (std::is_same_v<T, ui::RefinanceMunicipalBondCommand>) {
                        finance_debt_status_action = "refinance";
                        result.state_changed = visual_finance.refinance_bond(payload.bond_id, payload.term_years);
                        news_policy_dirty |= result.state_changed;
                        finance_debt_status_code = result.state_changed ? "refinanced" : "unchanged";
                        ++finance_debt_status_revision;
                        if (!result.state_changed) result.code = ui::CommandResultCode::InvalidInput;
                    } else if constexpr (std::is_same_v<T, ui::BuildRoadCommand>) {
                        core::HitchScope hitch_scope_2("road-build", "roads", road_source.segments().size());
                        auto request = payload.request;
                        transport::apply_corridor_to_road_request(request, road_corridor_runtime(payload.corridor));
                        if (!road_profile_unlocked(request.profile)) {
                            result.code = ui::CommandResultCode::Protected;
                            result.message_key = "MilestoneLocked";
                            return;
                        }
                        auto [preview, planned_cost] = evaluate_build_road(request);
                        if (!perf_build_script_path.empty()) {
                            core::log_format(core::LogLevel::Info,
                                "BuildScript road structure: class={} bridge_span={:.2f} tunnel_span={:.2f} max_fill={:.2f} max_cut={:.2f}",
                                terrain::road_construction_class_name(preview.terrain.classification),
                                preview.terrain.bridge_span, preview.terrain.tunnel_span,
                                preview.terrain.maximum_fill_height, preview.terrain.maximum_cut_depth);
                        }
                        if (!preview.valid) {
                            result.code = preview.edit.failure == transport::RoadEditFailure::InsufficientFunds ?
                                ui::CommandResultCode::InsufficientFunds :
                                preview.edit.failure == transport::RoadEditFailure::InfrastructureConflict ?
                                    ui::CommandResultCode::InfrastructureConflict : ui::CommandResultCode::InvalidGeometry;
                            result.message_key = preview.reason;
                            return;
                        }
                        if (planned_cost > visual_finance.available_construction_cash() + 1.0e-6) {
                            result.code = ui::CommandResultCode::InsufficientFunds;
                            result.message_key = "InsufficientFunds";
                            return;
                        }
                        auto history_before = capture_infrastructure_history();
                        // Preview and commit share the same authoritative operation;
                        // the preview ran on an isolated source copy above.
                        const auto edit = transport::place_road(road_source, preview.request);
                        if (!edit.success) {
                            result.code = ui::CommandResultCode::InvalidGeometry;
                            result.message_key = edit.error;
                            return;
                        }
                        std::string corridor_error;
                        if (!corridor_runtime.apply_road_edit(road_source, edit, payload.corridor, &corridor_error)) {
                            throw std::runtime_error("could not apply placed road corridor: " + corridor_error);
                        }
                        std::vector<transport::RoadSegmentId> earthwork_segments = edit.created_segments;
                        earthwork_segments.insert(earthwork_segments.end(),
                            edit.replaced_segments.begin(), edit.replaced_segments.end());
                        auto earthwork = apply_road_earthworks(earthwork_segments);
                        road_cache.set_corridor_bindings(corridor_runtime.bindings());
                        result.entity_id = edit.created_segments.empty() ? 0U : edit.created_segments.front();
                        result.estimated_cost = planned_cost;
                        (void)record_construction_expense("道路", result.estimated_cost);
                        paint_new_road_auto_zones(edit.created_segments);
                        for (const auto id : edit.created_segments) road_cache.mark_created(id);
                        for (const auto id : edit.removed_segments) road_cache.mark_removed(id);
                        for (const auto id : edit.replaced_segments) road_cache.mark_modified(id);
                        for (const auto id : edit.removed_segments) { terrain_road_dependencies.remove_segment(id); disasters.on_road_removed(id); }
                        for (const auto& rep : edit.replacement_map)
                            (void)regional_transport.on_road_split(road_source, rep.source_segment, rep.replacement_segments, corridor_runtime.bindings());
                        for (const auto id : edit.removed_segments) (void)regional_transport.on_road_removed(id);
                        for (const auto id : edit.created_segments) terrain_road_dependencies.update_segment(terrain_heightfield, road_source, id);
                        for (const auto id : edit.replaced_segments) terrain_road_dependencies.update_segment(terrain_heightfield, road_source, id);
                        if (earthwork.success) refresh_after_terrain_edit(earthwork);
                        pending_traffic_invalidation.insert(pending_traffic_invalidation.end(), edit.created_segments.begin(), edit.created_segments.end());
                        pending_traffic_invalidation.insert(pending_traffic_invalidation.end(), edit.replaced_segments.begin(), edit.replaced_segments.end());
                        schedule_routing_rebuild();
                        geometry_dirty = true;
                        road_tool.cancel();
                        road_start_height_offset.reset();
                        road_start_surface_elevation.reset();
                        road_start_on_elevated_surface = false;
                        result.state_changed = true;
                        refresh_zoned_parcels(ParcelRefresh::RoadEdit);
                        (void)refresh_utility_coverage();
                        push_infrastructure_history(std::move(history_before));
                        tutorial_action = game::TutorialAction::RoadBuilt;
                    } else if constexpr (std::is_same_v<T, ui::BuildRoadGridCommand>) {
                        core::HitchScope hitch_scope_3("road-grid-build", "roads", road_source.segments().size());
                        auto requests = payload.requests;
                        for (auto& request : requests)
                            transport::apply_corridor_to_road_request(request, road_corridor_runtime(payload.corridor));
                        if (requests.empty() ||
                            !road_profile_unlocked(requests.front().profile)) {
                            result.code = ui::CommandResultCode::Protected;
                            result.message_key = "MilestoneLocked";
                            return;
                        }
                        auto evaluation = evaluate_build_road_grid(requests);
                        if (!evaluation.valid) {
                            result.code = evaluation.reason == "InsufficientFunds" ?
                                ui::CommandResultCode::InsufficientFunds :
                                evaluation.reason == "InfrastructureConflict" ?
                                    ui::CommandResultCode::InfrastructureConflict :
                                    ui::CommandResultCode::InvalidGeometry;
                            result.message_key = evaluation.reason;
                            return;
                        }
                        if (evaluation.cost > visual_finance.available_construction_cash() + 1.0e-6) {
                            result.code = ui::CommandResultCode::InsufficientFunds;
                            result.message_key = "InsufficientFunds";
                            return;
                        }
                        auto history_before = capture_infrastructure_history();
                        auto staged_roads = road_source;
                        auto staged_corridors = corridor_runtime;
                        std::vector<transport::RoadEditResult> edits;
                        edits.reserve(evaluation.requests.size());
                        for (const auto& request : evaluation.requests) {
                            auto edit = transport::place_road(staged_roads, request);
                            if (!edit.success) {
                                result.code = ui::CommandResultCode::InvalidGeometry;
                                result.message_key = edit.error;
                                return;
                            }
                            std::string corridor_error;
                            if (!staged_corridors.apply_road_edit(staged_roads, edit,
                                    payload.corridor, &corridor_error)) {
                                result.code = ui::CommandResultCode::InvalidGeometry;
                                result.message_key = corridor_error;
                                return;
                            }
                            edits.push_back(std::move(edit));
                        }
                        road_source = std::move(staged_roads);
                        invalidate_visible_zoning_grid();
                        corridor_runtime = std::move(staged_corridors);

                        std::vector<transport::RoadSegmentId> earthwork_segments;
                        for (const auto& edit : edits) {
                            earthwork_segments.insert(earthwork_segments.end(),
                                edit.created_segments.begin(), edit.created_segments.end());
                            earthwork_segments.insert(earthwork_segments.end(),
                                edit.replaced_segments.begin(), edit.replaced_segments.end());
                            for (const auto id : edit.created_segments) road_cache.mark_created(id);
                            for (const auto id : edit.removed_segments) road_cache.mark_removed(id);
                            for (const auto id : edit.replaced_segments) road_cache.mark_modified(id);
                            for (const auto id : edit.removed_segments) { terrain_road_dependencies.remove_segment(id); disasters.on_road_removed(id); }
                            for (const auto& rep : edit.replacement_map)
                                (void)regional_transport.on_road_split(road_source, rep.source_segment, rep.replacement_segments, corridor_runtime.bindings());
                            for (const auto id : edit.removed_segments) (void)regional_transport.on_road_removed(id);
                        }
                        std::sort(earthwork_segments.begin(), earthwork_segments.end());
                        earthwork_segments.erase(std::unique(earthwork_segments.begin(),
                            earthwork_segments.end()), earthwork_segments.end());
                        earthwork_segments.erase(std::remove_if(earthwork_segments.begin(),
                            earthwork_segments.end(), [&](const auto id) {
                                return road_source.find_segment(id) == nullptr;
                            }), earthwork_segments.end());
                        for (const auto id : earthwork_segments)
                            terrain_road_dependencies.update_segment(terrain_heightfield, road_source, id);
                        auto earthwork = apply_road_earthworks(earthwork_segments);
                        if (earthwork.success) refresh_after_terrain_edit(earthwork);
                        road_cache.set_corridor_bindings(corridor_runtime.bindings());
                        pending_traffic_invalidation.insert(pending_traffic_invalidation.end(),
                            earthwork_segments.begin(), earthwork_segments.end());
                        schedule_routing_rebuild();
                        geometry_dirty = true;
                        result.entity_id = earthwork_segments.empty() ? 0U : earthwork_segments.front();
                        result.estimated_cost = evaluation.cost;
                        (void)record_construction_expense("道路グリッド", result.estimated_cost);
                        paint_new_road_auto_zones(earthwork_segments);
                        road_tool.cancel();
                        road_start_height_offset.reset();
                        road_start_surface_elevation.reset();
                        road_start_on_elevated_surface = false;
                        result.state_changed = true;
                        refresh_zoned_parcels(ParcelRefresh::RoadEdit);
                        (void)refresh_utility_coverage();
                        push_infrastructure_history(std::move(history_before));
                        tutorial_action = game::TutorialAction::RoadBuilt;
                    } else if constexpr (std::is_same_v<T, ui::ApplyZoneCommand>) {
                        if (payload.type == land_use::ZoningDesignationType::Industrial &&
                            !game_session.is_unlocked(game::UnlockId::Industrial)) {
                            result.code = ui::CommandResultCode::Protected;
                            result.message_key = "MilestoneLocked";
                            return;
                        }
                        const auto edit_started = std::chrono::steady_clock::now();
                        auto zoning_before = zoning.capture_persistent_state();
                        const std::array single_area{payload.area};
                        const auto requested_areas = payload.areas.empty() ?
                            std::span<const land_use::ZoningRect>{single_area} :
                            std::span<const land_use::ZoningRect>{payload.areas};
                        const auto available_areas = land_use::exclude_zoning_footprints(
                            requested_areas, zoning_exclusion_footprints());
                        const auto ids = zoning.paint_rectangles(available_areas, payload.type,
                            std::clamp(payload.density, 0, 4));
                        if (payload.type == land_use::ZoningDesignationType::Auto)
                            for (const auto id : ids) (void)zoning.set_auto_allowed_mask(id, payload.auto_allowed_mask);
                        result.entity_id = ids.empty() ? 0U : ids.front();
                        result.state_changed = zoning.last_edit_metrics().changed_designations != 0U;
                        const auto paint_finished = std::chrono::steady_clock::now();
                        if (ids.empty()) {
                            result.code = ui::CommandResultCode::ZoningConflict;
                            result.message_key = "OccupiedByFacility";
                        }
                        if (result.state_changed) {
                            const bool res_tutorial = payload.type == land_use::ZoningDesignationType::Residential ||
                                payload.type == land_use::ZoningDesignationType::Mixed ||
                                (payload.type == land_use::ZoningDesignationType::Auto &&
                                    (payload.auto_allowed_mask & 0x11U) != 0U);
                            tutorial_action = res_tutorial ?
                                game::TutorialAction::ZoneAppliedResidential : game::TutorialAction::ZoneAppliedOther;
                        }
                        if (result.state_changed) {
                            // Other systems have not changed yet. Capture their
                            // undo state only for a real edit, then substitute
                            // the pre-paint zoning. Reclicks need no world copy.
                            auto history_before = capture_infrastructure_history();
                            history_before.zoning = std::move(zoning_before);
                            refresh_zoned_parcels(ParcelRefresh::ZoningEdit);
                            (void)refresh_utility_coverage();
                            push_infrastructure_history(std::move(history_before));
                        }
                        if (perf_ui_soak) core::log_format(core::LogLevel::Info,
                            "Zoning edit: cells={} changed={} paint_ms={} total_ms={}",
                            available_areas.size(), zoning.last_edit_metrics().changed_designations,
                            std::chrono::duration<double,std::milli>(paint_finished-edit_started).count(),
                            std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-edit_started).count());
                        preview_upload_required = true;
                    } else if constexpr (std::is_same_v<T, ui::ClearZoneCommand>) {
                        auto zoning_before = zoning.capture_persistent_state();
                        if (payload.areas.empty()) {
                            result.state_changed = zoning.remove_at(payload.x, payload.z);
                        } else {
                            std::vector<land_use::ZoningPoint> points;
                            points.reserve(payload.areas.size());
                            for (const auto& area : payload.areas) {
                                points.push_back({
                                    (area.minimum_x + area.maximum_x) * 0.5,
                                    (area.minimum_z + area.maximum_z) * 0.5});
                            }
                            result.state_changed = zoning.remove_at_points(points);
                        }
                        if (!result.state_changed) result.code = ui::CommandResultCode::InvalidLocation;
                        if (result.state_changed) {
                            auto history_before = capture_infrastructure_history();
                            history_before.zoning = std::move(zoning_before);
                            refresh_zoned_parcels(ParcelRefresh::ZoningEdit);
                            (void)refresh_utility_coverage();
                            push_infrastructure_history(std::move(history_before));
                        }
                        preview_upload_required = true;
                    } else if constexpr (std::is_same_v<T, ui::RemoveRoadCommand>) {
                        core::HitchScope hitch_scope_4("road-remove", "roads", road_source.segments().size());
                        auto history_before = capture_infrastructure_history();
                        const auto edit = transport::remove_segment_edit(road_source, payload.segment_id);
                        result.state_changed = edit.success;
                        if (!result.state_changed) result.code = ui::CommandResultCode::InvalidLocation;
                        if (result.state_changed) {
                            std::string corridor_error;
                            if (!corridor_runtime.apply_road_edit(road_source, edit, {}, &corridor_error)) {
                                throw std::runtime_error("could not remove road corridor binding: " + corridor_error);
                            }
                            road_cache.set_corridor_bindings(corridor_runtime.bindings());
                            for (const auto id : edit.removed_segments) road_cache.mark_removed(id);
                            for (const auto id : edit.removed_segments) {
                                terrain_road_dependencies.remove_segment(id);
                                disasters.on_road_removed(id);
                                (void)regional_transport.on_road_removed(id);
                            }
                            selected.reset(); road_cache.set_selected({}); schedule_routing_rebuild(); geometry_dirty = true;
                            refresh_zoned_parcels(ParcelRefresh::RoadEdit);
                            (void)refresh_utility_coverage();
                            push_infrastructure_history(std::move(history_before));
                        }
                    } else if constexpr (std::is_same_v<T, ui::PlaceCivicCommand>) {
                        if (!game_session.is_unlocked(game::UnlockId::CivicServices)) {
                            result.code = ui::CommandResultCode::Protected;
                            result.message_key = "MilestoneLocked";
                            return;
                        }
                        const auto actual_civic_cost = scaled_construction_cost(civic_facility_cost * civic::civic_archetype_multiplier(payload.archetype));
                        const auto [width, depth] = civic_facility_dimensions(payload.service, payload.archetype);
                        const placement::PlacementRequest request{
                            payload.x, payload.z, payload.rotation,
                            width, depth, actual_civic_cost,
                            civic_facility_base_upkeep(payload.service) * civic::civic_archetype_multiplier(payload.archetype) *
                                game_session.difficulty_config().maintenance_cost_multiplier,
                            payload.capacity, 0.85, 3.0, false, true, false};
                        const auto obstacles = placement_obstacles();
                        auto placement = placement::solve(request, road_source, obstacles,
                            construction_anarchy ? placement::PlacementRules{false, false} :
                                placement::PlacementRules{});
                        if (placement.valid && !construction_anarchy &&
                            footprint_intersects_surface_road(road_source,
                                {placement.footprint.x, placement.footprint.z,
                                    placement.footprint.width, placement.footprint.depth,
                                    placement.footprint.rotation})) {
                            placement.valid = false;
                            placement.failure = placement::PlacementFailure::InfrastructureConflict;
                            placement.reason = "RoadOccupied";
                        }
                        if (placement.valid && !construction_anarchy &&
                            footprint_intersects_surface_rail(rail_network,
                                {placement.footprint.x, placement.footprint.z,
                                    placement.footprint.width, placement.footprint.depth,
                                    placement.footprint.rotation})) {
                            placement.valid = false;
                            placement.failure = placement::PlacementFailure::InfrastructureConflict;
                            placement.reason = "RailOccupied";
                        }
                        if (placement.valid && !construction_anarchy &&
                            !terrain_supports_parcel_facility(terrain_heightfield,
                                {placement.footprint.x, placement.footprint.z,
                                    placement.footprint.width, placement.footprint.depth,
                                    placement.footprint.rotation})) {
                            placement.valid = false;
                            placement.failure = placement::PlacementFailure::InvalidLocation;
                            placement.reason = "TerrainUneven";
                        }
                        if (!placement.valid) {
                            result.code = placement.failure == placement::PlacementFailure::Collision ||
                                    placement.failure == placement::PlacementFailure::InfrastructureConflict ?
                                ui::CommandResultCode::InfrastructureConflict :
                                placement.failure == placement::PlacementFailure::InsufficientFunds ?
                                    ui::CommandResultCode::InsufficientFunds :
                                placement.failure == placement::PlacementFailure::NotConnected ?
                                    ui::CommandResultCode::NotConnected : ui::CommandResultCode::InvalidLocation;
                            result.message_key = placement.reason;
                            return;
                        }
                        if (actual_civic_cost > visual_finance.available_construction_cash() + 1.0e-6) {
                            result.code = ui::CommandResultCode::InsufficientFunds;
                            result.message_key = "InsufficientFunds";
                            return;
                        }
                        auto history_before = capture_infrastructure_history();
                        result.entity_id = visual_civic.create_facility(payload.service, payload.chunk,
                            payload.capacity, payload.archetype, true, payload.x, payload.z,
                            payload.rotation);
                        result.state_changed = result.entity_id != 0U;
                        if (!result.state_changed) result.code = ui::CommandResultCode::InfrastructureConflict;
                        if (result.state_changed) {
                            (void)clear_zoning_under_footprint({
                                placement.footprint.x - placement.footprint.width * 0.5,
                                placement.footprint.z - placement.footprint.depth * 0.5,
                                placement.footprint.x + placement.footprint.width * 0.5,
                                placement.footprint.z + placement.footprint.depth * 0.5,
                                placement.footprint.rotation});
                            (void)record_construction_expense("公共施設", actual_civic_cost);
                            push_infrastructure_history(std::move(history_before));
                            (void)rebuild_authored_buildings();
                            append_visual_scene_building();
                            building_upload_required = true;
                        }
                        if (result.state_changed) tutorial_action = game::TutorialAction::CivicFacilityBuilt;
                        preview_upload_required = true;
                    } else if constexpr (std::is_same_v<T, ui::PlaceUtilityLineCommand>) {
                        const auto requested_position = [&](std::uint64_t id,
                            std::uint64_t segment, bool create, double x, double z)
                            -> std::optional<transport::RoadWorldPosition> {
                            if (id != 0U) return utility_node_position(id);
                            if ((segment == 0U && !create) ||
                                !std::isfinite(x) || !std::isfinite(z)) return {};
                            return transport::RoadWorldPosition{x, z};
                        };
                        const auto requested_start = requested_position(payload.from,
                            payload.from_segment, payload.create_from,
                            payload.from_x, payload.from_z);
                        const auto requested_end = requested_position(payload.to,
                            payload.to_segment, payload.create_to,
                            payload.to_x, payload.to_z);
                        if (!requested_start || !requested_end) {
                            result.code = ui::CommandResultCode::InvalidLocation;
                            result.message_key = "InvalidLocation";
                            return;
                        }
                        const auto line_distance = std::hypot(
                            requested_end->x - requested_start->x,
                            requested_end->y - requested_start->y);
                        if (line_distance <= 0.25) {
                            result.code = ui::CommandResultCode::InvalidGeometry;
                            result.message_key = "InvalidGeometry";
                            return;
                        }
                        const auto cost_per_metre = payload.network ==
                            ui::UtilityNetworkKind::Power ? 4.0 : 2.5;
                        const auto line_construction_cost = scaled_construction_cost(
                            line_distance * cost_per_metre * water::sewage_pipe_cost_factor(payload.network,
                                requested_start->x,requested_start->y,requested_end->x,requested_end->y,utility_facility_placements));
                        if (line_construction_cost > visual_finance.available_construction_cash() + 1.0e-6) {
                            result.code = ui::CommandResultCode::InsufficientFunds;
                            result.message_key = "InsufficientFunds";
                            return;
                        }
                        auto history_before = capture_infrastructure_history();
                        const auto resolve_endpoint = [&](std::uint64_t existing,
                            std::uint64_t split_segment, bool create,
                            transport::RoadWorldPosition position) {
                            if (existing != 0U && utilities::shared_utility_node_exists(
                                    water_network, sewage_network, power_network, existing))
                                return existing;
                            if (!create && split_segment == 0U) return std::uint64_t{0U};
                            struct SplitEdge {
                                std::uint64_t from = 0U;
                                std::uint64_t to = 0U;
                                double capacity = 0.0;
                                bool bidirectional = true;
                            };
                            std::optional<SplitEdge> split_edge;
                            if (split_segment != 0U) {
                                const auto find_edge = [&](auto edges) {
                                    const auto found = std::find_if(edges.begin(), edges.end(),
                                        [&](const auto& edge) {
                                            return edge.id == split_segment && edge.enabled;
                                        });
                                    if (found != edges.end()) split_edge = SplitEdge{
                                        found->from, found->to, found->capacity,
                                        found->bidirectional};
                                };
                                if (payload.network == ui::UtilityNetworkKind::Water)
                                    find_edge(water_network.pipes());
                                else if (payload.network == ui::UtilityNetworkKind::Sewage)
                                    find_edge(sewage_network.pipes());
                                else
                                    find_edge(power_network.lines());
                                if (!split_edge) return std::uint64_t{0U};
                            }
                            const auto allocated = utilities::add_shared_utility_node(
                                water_network, sewage_network, power_network,
                                next_utility_node_id, position.x, position.y);
                            if (!allocated) return std::uint64_t{0U};
                            utility_placements.push_back(
                                {*allocated, position.x, position.y});
                            if (split_edge) {
                                const bool removed = payload.network == ui::UtilityNetworkKind::Water ?
                                    water_network.remove_pipe(split_segment) :
                                    payload.network == ui::UtilityNetworkKind::Sewage ?
                                        sewage_network.remove_pipe(split_segment) :
                                        power_network.remove_line(split_segment);
                                if (!removed) return std::uint64_t{0U};
                                utility_network_segments.erase(std::remove_if(
                                    utility_network_segments.begin(), utility_network_segments.end(),
                                    [&](const UtilityNetworkSegment& authored) {
                                        return authored.network == payload.network &&
                                            authored.id == split_segment;
                                    }), utility_network_segments.end());
                                const auto add_piece = [&](std::uint64_t from, std::uint64_t to) {
                                    const auto id = next_utility_pipe_id;
                                    const bool added = payload.network == ui::UtilityNetworkKind::Water ?
                                        water_network.add_pipe({id, from, to, split_edge->capacity,
                                            split_edge->bidirectional, true}) :
                                        payload.network == ui::UtilityNetworkKind::Sewage ?
                                            sewage_network.add_pipe({id, from, to, split_edge->capacity,
                                                split_edge->bidirectional, true}) :
                                            power_network.add_line({id, from, to, split_edge->capacity,
                                                split_edge->bidirectional, true});
                                    if (!added) return false;
                                    utility_network_segments.push_back({payload.network, id});
                                    if (next_utility_pipe_id !=
                                            std::numeric_limits<std::uint64_t>::max())
                                        ++next_utility_pipe_id;
                                    return true;
                                };
                                if (!add_piece(split_edge->from, *allocated) ||
                                    !add_piece(*allocated, split_edge->to))
                                    return std::uint64_t{0U};
                            }
                            return *allocated;
                        };
                        const auto from = resolve_endpoint(payload.from,
                            payload.from_segment, payload.create_from, *requested_start);
                        const auto to = resolve_endpoint(payload.to,
                            payload.to_segment, payload.create_to, *requested_end);
                        if (from == 0U || to == 0U || from == to) {
                            (void)restore_infrastructure_history(history_before);
                            result.code = ui::CommandResultCode::InfrastructureConflict;
                            result.message_key = "InfrastructureConflict";
                            return;
                        }
                        const auto connection_id = next_utility_pipe_id;
                        const auto pipe = water::UtilityPipe{connection_id, from, to,
                            payload.capacity, true};
                        const bool placed = payload.network == ui::UtilityNetworkKind::Water ? water_network.add_pipe(pipe) :
                            payload.network == ui::UtilityNetworkKind::Sewage ? sewage_network.add_pipe(pipe) :
                            power_network.add_line({pipe.id, pipe.from, pipe.to, pipe.capacity, pipe.bidirectional, true});
                        result.entity_id = pipe.id;
                        result.state_changed = placed;
                        if (!placed) {
                            (void)restore_infrastructure_history(history_before);
                            result.code = ui::CommandResultCode::InfrastructureConflict;
                        }
                        if (placed) {
                            environment_tick=std::numeric_limits<std::uint64_t>::max();
                            if (next_utility_pipe_id !=
                                    std::numeric_limits<std::uint64_t>::max())
                                ++next_utility_pipe_id;
                            utility_network_segments.push_back(
                                {payload.network, connection_id});
                            const auto [covered_chunks, covered_facilities] =
                                refresh_utility_coverage();
                            core::log_format(core::LogLevel::Info,
                                "Utility corridor {:.1f} m covered {} city areas and {} facilities",
                                line_distance, covered_chunks, covered_facilities);
                            result.estimated_cost = line_construction_cost;
                            (void)record_construction_expense("インフラ管線", line_construction_cost);
                            push_infrastructure_history(std::move(history_before));
                            pending_utility_node = 0U;
                            pending_utility_segment = 0U;
                            pending_utility_start.reset();
                            log_utility_service();
                            tutorial_action = payload.network == ui::UtilityNetworkKind::Water ? game::TutorialAction::WaterLineBuilt :
                                payload.network == ui::UtilityNetworkKind::Sewage ? game::TutorialAction::SewageLineBuilt : game::TutorialAction::ElectricityLineBuilt;
                        }
                    } else if constexpr (std::is_same_v<T, ui::PlaceUtilityFacilityCommand>) {
                        const auto spec = utility_facility_gameplay_spec(payload.kind);
                        const double treatment_capacity = payload.kind == ui::UtilityFacilityKind::SewagePlantCompact ?
                            spec.capacity : payload.capacity;
                        const auto actual_utility_cost = scaled_construction_cost(spec.construction_cost);
                        const auto subsidy = ui::facility_capital_subsidy(
                            actual_utility_cost, payload.kind, visual_finance.capital_subsidy_enabled());
                        const auto city_cost = actual_utility_cost - subsidy;
                        const auto [width, depth] = utility_facility_dimensions(payload.kind);
                        const auto obstacles = placement_obstacles();
                        placement::PlacementRequest request{};
                        request.x = payload.x;
                        request.z = payload.z;
                        request.rotation = payload.rotation;
                        request.width = width;
                        request.depth = depth;
                        request.construction_cost = actual_utility_cost;
                        request.upkeep_cost = spec.upkeep *
                            game_session.difficulty_config().maintenance_cost_multiplier;
                        request.capacity = treatment_capacity;
                        request.service_coverage = 0.85;
                        request.road_connection_radius = 3.0;
                        // The command already contains the authoritative preview footprint.
                        // Revalidate it without applying the road angle or magnetic offset twice.
                        request.align_to_road = false;
                        request.require_road_connection = true;
                        const auto water_site=water::facility_site(payload.kind,request.x,request.z,width,depth,request.rotation,
                            terrain_heightfield,hydrology.snapshot());
                        if(water::shore_facility(payload.kind)||water::ground_facility(payload.kind)) {
                            request.rotation=water_site.rotation;request.require_road_connection=false;
                        }
                        auto placement = placement::solve(request, road_source, obstacles,
                            construction_anarchy ? placement::PlacementRules{false, false} :
                                placement::PlacementRules{});
                        if (placement.valid && !construction_anarchy &&
                            footprint_intersects_surface_road(road_source,
                                {placement.footprint.x, placement.footprint.z,
                                    placement.footprint.width, placement.footprint.depth,
                                    placement.footprint.rotation})) {
                            placement.valid = false;
                            placement.failure = placement::PlacementFailure::InfrastructureConflict;
                            placement.reason = "RoadOccupied";
                        }
                        if (placement.valid && !construction_anarchy &&
                            footprint_intersects_surface_rail(rail_network,
                                {placement.footprint.x, placement.footprint.z,
                                    placement.footprint.width, placement.footprint.depth,
                                    placement.footprint.rotation})) {
                            placement.valid = false;
                            placement.failure = placement::PlacementFailure::InfrastructureConflict;
                            placement.reason = "RailOccupied";
                        }
                        if (placement.valid && !construction_anarchy &&
                            !utility_facility_ground_supported(payload.kind,
                                placement.footprint.x, placement.footprint.z,
                                placement.footprint.rotation, terrain_heightfield)) {
                            placement.valid = false;
                            placement.failure = placement::PlacementFailure::InvalidLocation;
                            placement.reason = "TerrainUneven";
                        }
                        if(!water_site.valid) {placement.valid=false;placement.failure=placement::PlacementFailure::InvalidLocation;placement.reason=water_site.reason;}
                        if (!placement.valid) {
                            result.code = placement.failure == placement::PlacementFailure::Collision ||
                                    placement.failure == placement::PlacementFailure::InfrastructureConflict ?
                                ui::CommandResultCode::InfrastructureConflict :
                                placement.failure == placement::PlacementFailure::InsufficientFunds ?
                                    ui::CommandResultCode::InsufficientFunds :
                                placement.failure == placement::PlacementFailure::NotConnected ?
                                    ui::CommandResultCode::NotConnected : ui::CommandResultCode::InvalidLocation;
                            result.message_key = placement.reason;
                            return;
                        }
                        if (city_cost > visual_finance.available_construction_cash() + 1.0e-6) {
                            result.code = ui::CommandResultCode::InsufficientFunds;
                            result.message_key = "InsufficientFunds";
                            return;
                        }
                        auto history_before = capture_infrastructure_history();
                        const auto allocated_node = utilities::add_shared_utility_node(
                            water_network, sewage_network, power_network,
                            next_utility_node_id, placement.footprint.x,
                            placement.footprint.z);
                        if (!allocated_node) {
                            (void)restore_infrastructure_history(history_before);
                            result.code = ui::CommandResultCode::InfrastructureConflict;
                            result.message_key = "InfrastructureConflict";
                            return;
                        }
                        const auto node = *allocated_node;
                        bool placed = false;
                        if (payload.kind == ui::UtilityFacilityKind::WaterPlant) {
                            const bool treatment = water_network.add_treatment({next_utility_record_id++, node,
                                payload.capacity, true});
                            placed = treatment;
                            water_network.set_node_type(node,water::UtilityNodeType::Treatment);
                            tutorial_action = game::TutorialAction::WaterFacilityBuilt;
                        } else if(payload.kind==ui::UtilityFacilityKind::WaterIntakePump || payload.kind==ui::UtilityFacilityKind::WellPump) {
                            placed=water_network.add_source({next_utility_record_id++,node,
                                payload.kind==ui::UtilityFacilityKind::WellPump?water::WaterSourceType::Groundwater:water::WaterSourceType::RiverIntake,
                                spec.capacity,1.0,true});
                            water_network.set_node_type(node,water::UtilityNodeType::Source);
                            tutorial_action=game::TutorialAction::WaterFacilityBuilt;
                        } else if(payload.kind==ui::UtilityFacilityKind::SewageOutfall) {
                            placed=sewage_network.set_node_type(node,water::UtilityNodeType::Outfall);
                        } else if (ui::is_water_tower(payload.kind)) {
                            placed=water_network.set_node_type(node,water::UtilityNodeType::Storage);
                        } else if (ui::is_sewage_plant(payload.kind)) {
                            const bool treatment = sewage_network.add_treatment(
                                {next_utility_record_id++, node, treatment_capacity});
                            placed = treatment;
                            tutorial_action = game::TutorialAction::SewageFacilityBuilt;
                        } else if (payload.kind == ui::UtilityFacilityKind::OilPowerPlant ||
                            payload.kind == ui::UtilityFacilityKind::NuclearPowerPlant) {
                            const bool generator = power_network.add_generator({next_utility_record_id++, node,
                                payload.kind == ui::UtilityFacilityKind::NuclearPowerPlant ?
                                    power::PowerGeneratorType::Nuclear : power::PowerGeneratorType::Generic, payload.capacity, true});
                            placed = generator;
                            tutorial_action = game::TutorialAction::ElectricityFacilityBuilt;
                        } else if (payload.kind == ui::UtilityFacilityKind::MegaSolar ||
                            payload.kind == ui::UtilityFacilityKind::WindTurbine ||
                            payload.kind == ui::UtilityFacilityKind::LargeWindTurbine) {
                            const bool generator = power_network.add_generator({next_utility_record_id++, node,
                                power::PowerGeneratorType::Variable, payload.capacity, true});
                            placed = generator;
                            tutorial_action = game::TutorialAction::ElectricityFacilityBuilt;
                        } else if (payload.kind == ui::UtilityFacilityKind::WasteIncinerator) {
                            // Energy recovery is a real, modest generator.  The
                            // much larger payload capacity remains solid-waste
                            // throughput and is reported separately.
                            placed = power_network.add_generator({next_utility_record_id++, node,
                                power::PowerGeneratorType::Generic, 100.0, true});
                        } else {
                            placed = true;
                        }
                        result.entity_id = node;
                        result.state_changed = placed;
                        if (!placed) {
                            (void)restore_infrastructure_history(history_before);
                            result.code = ui::CommandResultCode::InfrastructureConflict;
                        }
                        if (placed) {
                            utility_placements.push_back({node,
                                placement.footprint.x, placement.footprint.z});
                            utility_facility_placements.push_back({node, payload.kind,
                                placement.footprint.x, placement.footprint.z, width, depth,
                                placement.footprint.rotation});
                            environment_tick=std::numeric_limits<std::uint64_t>::max();
                            (void)clear_zoning_under_footprint({
                                placement.footprint.x - width * 0.5,
                                placement.footprint.z - depth * 0.5,
                                placement.footprint.x + width * 0.5,
                                placement.footprint.z + depth * 0.5,
                                placement.footprint.rotation});
                            (void)refresh_utility_coverage();
                            (void)rebuild_authored_buildings();
                            const auto expense_label = payload.kind == ui::UtilityFacilityKind::PocketPark ?
                                "ポケットパーク" : payload.kind == ui::UtilityFacilityKind::DistrictPark ?
                                    "街区公園" : payload.kind == ui::UtilityFacilityKind::DisasterPark ?
                                    "防災公園" : payload.kind == ui::UtilityFacilityKind::StationPlaza ?
                                    "駅前広場" : payload.kind == ui::UtilityFacilityKind::Landfill ?
                                        "ゴミ置き場" : payload.kind == ui::UtilityFacilityKind::RecyclingCenter ?
                                            "リサイクルセンター" : payload.kind == ui::UtilityFacilityKind::WasteIncinerator ?
                                            "ごみ焼却場" : "インフラ施設";
                            (void)record_construction_expense(expense_label, city_cost);
                            visual_finance.record_facility_subsidy(subsidy);
                            result.facility_total_cost = actual_utility_cost;
                            result.facility_subsidy = subsidy;
                            result.facility_city_cost = city_cost;
                            push_infrastructure_history(std::move(history_before));
                            log_utility_service();
                            preview_upload_required = true;
                        }
                    }
                }, command.payload);
                if (command.sequence == measured_sequence) measured_result = result;
                if (roads_zones_gate_requested && roads_zones_gate.opened())
                    roads_zones_gate.command(command.sequence, utility_tick, gate_command_kind, gate_command_kind != "forbidden",
                        result.success(), result.state_changed, result.estimated_cost, gate_cash_before, visual_finance.cash_balance(), result.message_key, unsigned(result.code), result.code == ui::CommandResultCode::InsufficientFunds);
                const auto audio_action = std::visit([](const auto& payload) {
                    using T = std::decay_t<decltype(payload)>;
                    if constexpr (std::is_same_v<T, ui::BuildRoadCommand> ||
                        std::is_same_v<T, ui::BuildRoadGridCommand>)
                        return audio::PlayerAudioAction::Road;
                    else if constexpr (std::is_same_v<T, ui::RemoveRoadCommand>)
                        return audio::PlayerAudioAction::Demolition;
                    else if constexpr (std::is_same_v<T, ui::PlaceCivicCommand>)
                        return audio::PlayerAudioAction::Civic;
                    else if constexpr (std::is_same_v<T, ui::PlaceUtilityLineCommand> ||
                        std::is_same_v<T, ui::PlaceUtilityFacilityCommand>)
                        return audio::PlayerAudioAction::Utility;
                    else return audio::PlayerAudioAction::Other;
                }, command.payload);
                if (!result.success()) {
                    const auto* rejected_zone = std::get_if<ui::ApplyZoneCommand>(&command.payload);
                    if (result.message_key == "MilestoneLocked" && rejected_zone &&
                        rejected_zone->type == land_use::ZoningDesignationType::Industrial)
                        notification_feed.push(industrial_unlock_message(), ui::NotificationSeverity::Warning, utility_tick);
                    else notification_feed.push(ui::command_result_text(result.code), ui::NotificationSeverity::Warning, utility_tick);
                    audio_bridge.command_failed(audio_action, utility_tick);
                } else if (result.state_changed) {
                    if (std::holds_alternative<ui::PlaceUtilityFacilityCommand>(command.payload) ||
                        std::holds_alternative<ui::PlaceUtilityLineCommand>(command.payload)) {
                        prepare_telecom_power_loads();
                        (void)power_loop.update(utility_tick, false);
                        city_services_last_update = UINT64_MAX;
                        update_city_services(false);
                    }
                    if (tutorial_action) (void)game_session.record_action(*tutorial_action, utility_tick);
                    const auto success_message = std::visit([&](const auto& payload) -> std::string_view {
                        using T = std::decay_t<decltype(payload)>;
                        if constexpr (std::is_same_v<T, ui::BuildRoadCommand>) return auto_zone_new_roads ? "道路を建設しました（自動区画: ON・指定可能な沿道のみ）" : "道路を建設しました（自動区画: OFF）。区画はゾーンツールで指定してください";
                        else if constexpr (std::is_same_v<T, ui::BuildRoadGridCommand>) return auto_zone_new_roads ? "道路グリッドを建設しました（自動区画: ON・指定可能な沿道のみ）" : "道路グリッドを建設しました（自動区画: OFF）。区画はゾーンツールで指定してください";
                        else if constexpr (std::is_same_v<T, ui::RemoveRoadCommand>) return "道路を撤去しました";
                        else if constexpr (std::is_same_v<T, ui::ApplyZoneCommand>) return "ゾーンを指定しました";
                        else if constexpr (std::is_same_v<T, ui::ClearZoneCommand>) return "ゾーンを解除しました";
                        else if constexpr (std::is_same_v<T, ui::PlaceCivicCommand>) return "公共施設を建設しました";
                        else if constexpr (std::is_same_v<T, ui::PlaceUtilityLineCommand>) return "インフラ幹線を敷設しました。接続と供給状況は建物の検査で確認してください";
                        else if constexpr (std::is_same_v<T, ui::PlaceUtilityFacilityCommand>) return "インフラ施設を建設しました";
                        else if constexpr (std::is_same_v<T, ui::IssueMunicipalBondCommand>) return "市債を発行しました";
                        else if constexpr (std::is_same_v<T, ui::RedeemMunicipalBondCommand>) return "市債を繰上償還しました";
                        else if constexpr (std::is_same_v<T, ui::RefinanceMunicipalBondCommand>) return "市債を借り換えました";
                        else return "都市設定を更新しました";
                    }, command.payload);
                    notification_feed.push(success_message, ui::NotificationSeverity::Info, utility_tick);
                    if (const auto* speed = std::get_if<ui::SetSimulationSpeedCommand>(&command.payload)) {
                        audio_system.emit(audio::make_audio_event(speed->speed == ui::SimulationSpeed::Paused ?
                            audio::AudioEventType::Pause : audio::AudioEventType::Resume, utility_tick));
                    } else {
                        audio_bridge.command_succeeded(audio_action, utility_tick);
                    }
                }
            }
            notification_feed.expire(utility_tick);
            return measured_result;
        };
        const auto clear_player_views = [&] {
            area_tool.active = false; area_tool.points.clear(); area_tool.status.clear();
            regional_transport_tool=-1;pending_bus_stops.clear();regional_transport_selected=0;
            regional_transport_rotation_manual=false;regional_transport_snapped_preview.reset();
            cancel_station_extension();
            player_ui.station_extension_available = false;
            train_selection.clear();
            // UI changes also occur while expensive preview work is deferred.
            // Never leave another metric's resident colours active meanwhile.
            renderer.clear_information_regions();
            prop_mode.reset(); prop_remove = false; prop_remove_target.reset();
            prop_row_start.reset(); prop_candidates.clear();
            road_upgrade_mode = rail_upgrade_mode = false;
            upgrade_cache_key.clear();
            if (!terrain_stroke_delta.empty())
                terrain_edit_history.push(std::move(terrain_stroke_delta));
            terrain_stroke_delta = {};
            zoning_mode = false; zoning_erase = false; zoning_view = false;
            zoning_tool.cancel(); zoning_pointer_active = false;
            finish_municipal_stroke();
            municipal_brush.active = false; municipal_brush.hover.reset();
            city_systems->brush.active = false;
            utility_mode = UtilityMode::Road; pending_utility_node = 0U;
            pending_utility_segment = 0U;
            pending_utility_start.reset();
            utility_facility_mode.reset(); utility_facility_preview = {};
            civic_view = false; civic_placement_mode = false;
            direct_building_selection.clear(); direct_building_visual_seed=0; direct_building_palette_preview=false; direct_building_ghost = {};
            civic_preview_cost = civic_facility_cost;
            land_value_view = false; outcome_view = false; housing_view = false;
            property_view = false; development_view = false; migration_view = false;
            transport_view = false; goods_view = false;
            player_ui.overlay = ui::OverlayKind::None;
            selected.reset(); road_cache.set_selected({}); player_ui.selected_entity.reset(); world_selection.clear();
            rail_pending_start.reset();
            rail_pending_start_snap.reset();
            rail_pending_control.reset();
            rail_line_builder.clear();
            rail_line_validation = {};
            rail_line_message.clear();
            rail_line_error = false;
            road_tool.cancel();
            road_start_height_offset.reset();
            road_start_surface_elevation.reset();
            road_start_on_elevated_surface = false;
            terrain_tool_mode = TerrainToolMode::None;
            terrain_slope_start.reset();
            terrain_level_height.reset();
            terrain_pointer_active = false;
            preview_upload_required = true;
        };
        const auto update_visible_zoning_grid = [&]() -> const std::vector<land_use::ZoningRect>& {
            // Use the actual ground footprint of the camera. A 25% overscan
            // keeps the high-quality one-metre lattice present just outside
            // every screen edge while the cache absorbs small pans.
            const std::array screen_points{
                camera.screen_to_world(0.0, 0.0, window.width(), window.height()),
                camera.screen_to_world(static_cast<double>(window.width()), 0.0,
                    window.width(), window.height()),
                camera.screen_to_world(0.0, static_cast<double>(window.height()),
                    window.width(), window.height()),
                camera.screen_to_world(static_cast<double>(window.width()),
                    static_cast<double>(window.height()), window.width(), window.height())};
            auto minimum_x = screen_points.front().x, maximum_x = minimum_x;
            auto minimum_z = screen_points.front().y, maximum_z = minimum_z;
            for (const auto point : screen_points) {
                minimum_x = std::min(minimum_x, point.x); maximum_x = std::max(maximum_x, point.x);
                minimum_z = std::min(minimum_z, point.y); maximum_z = std::max(maximum_z, point.y);
            }
            const auto center_x = (minimum_x + maximum_x) * 0.5;
            const auto center_z = (minimum_z + maximum_z) * 0.5;
            const auto quantize_extent = [](double half_extent) {
                return std::max(64.0, std::ceil(half_extent * 1.25 / 64.0) * 64.0);
            };
            const auto half_width = quantize_extent((maximum_x - minimum_x) * 0.5);
            const auto half_depth = quantize_extent((maximum_z - minimum_z) * 0.5);
            const auto previous_grid_revision=visible_zoning_grid.revision();
            const land_use::RoadsideZoningGridConfig grid_config = {.cell_size = 1.0, .frontage_depth = zoning_frontage_depth,
                    .query_radius = std::max(half_width, half_depth),
                    .query_half_width = half_width, .query_half_depth = half_depth,
                    .refresh_distance = std::max(4.0, std::min(half_width, half_depth) * 0.16),
                    .maximum_cells = 98'304U};
            const auto& roadside_grid = visible_zoning_grid.update(road_source, center_x, center_z, grid_config);
            if (arguments.find(L"--perf-verify-zoning") != std::wstring::npos &&
                visible_zoning_grid.ready() &&
                previous_grid_revision!=visible_zoning_grid.revision()) {
                auto reference_config=grid_config; reference_config.spatial_road_index=false;
                const auto reference=land_use::build_roadside_zoning_grid(road_source,
                    visible_zoning_grid.active_center_x(),
                    visible_zoning_grid.active_center_z(), reference_config);
                if (reference.size()!=roadside_grid.size() ||
                    (!reference.empty() && std::memcmp(reference.data(),roadside_grid.data(),reference.size()*sizeof(land_use::ZoningRect))!=0))
                    throw std::runtime_error("Indexed zoning grid differs from all-road reference");
                core::log(core::LogLevel::Info,"Zoning grid: exact all-road reference match");
            }
            if (perf_ui_soak && previous_grid_revision != visible_zoning_grid.revision())
                core::log_format(core::LogLevel::Info,
                    "Zoning region ready build_ms={} cached_regions={} cells={}",
                    visible_zoning_grid.last_build_ms(),
                    visible_zoning_grid.cached_regions(), roadside_grid.size());
            return roadside_grid;
        };
        const auto ensure_visible_zoning_grid = [&]() -> const std::vector<land_use::ZoningRect>& {
            const auto grid_started = std::chrono::steady_clock::now();
            const auto& roadside_grid = update_visible_zoning_grid();
            const auto grid_finished = std::chrono::steady_clock::now();
            const auto exclusions = zoning_exclusion_footprints();
            const auto mix = [](std::uint64_t hash, std::uint64_t value) {
                return hash ^ (value + 0x9E3779B97F4A7C15ULL +
                    (hash << 6U) + (hash >> 2U));
            };
            std::uint64_t occupancy_hash = exclusions.size();
            for (const auto& footprint : exclusions) {
                occupancy_hash = mix(occupancy_hash,
                    std::bit_cast<std::uint64_t>(footprint.minimum_x));
                occupancy_hash = mix(occupancy_hash,
                    std::bit_cast<std::uint64_t>(footprint.minimum_z));
                occupancy_hash = mix(occupancy_hash,
                    std::bit_cast<std::uint64_t>(footprint.maximum_x));
                occupancy_hash = mix(occupancy_hash,
                    std::bit_cast<std::uint64_t>(footprint.maximum_z));
                occupancy_hash = mix(occupancy_hash,
                    std::bit_cast<std::uint64_t>(footprint.rotation));
            }
            if (available_zoning_source_revision != visible_zoning_grid.revision() ||
                available_zoning_occupancy_hash != occupancy_hash) {
                available_zoning_grid = land_use::exclude_zoning_footprints(
                    roadside_grid, exclusions);
                available_zoning_source_revision = visible_zoning_grid.revision();
                available_zoning_occupancy_hash = occupancy_hash;
            }
            const auto grid_end = std::chrono::steady_clock::now();
            if (perf_ui_soak) core::log_format(core::LogLevel::Info, "Zoning grid grid_ms={} exclusions_ms={} cells={}",
                std::chrono::duration<double,std::milli>(grid_finished-grid_started).count(),
                std::chrono::duration<double,std::milli>(grid_end-grid_finished).count(), available_zoning_grid.size());
            return available_zoning_grid;
        };
        const auto update_network_upgrade = [&](transport::RoadWorldPosition point, bool force,
            transport::RoadSegmentId visible_road) {
            if (!road_upgrade_mode && !rail_upgrade_mode) return;
            const auto tolerance = std::clamp(camera.world_height * 0.015, 1.0, 5.0);
            const auto road_id = road_upgrade_mode ? visible_road : 0U;
            rail::RailEdgeId rail_id = 0U;
            if (rail_upgrade_mode) {
                double ray_origin[3]{}, ray_direction[3]{};
                camera.screen_ray(window.mouse_x(), window.mouse_y(), window.width(), window.height(),
                    ray_origin, ray_direction);
                std::unordered_map<rail::RailNodeId, const rail::RailNode*> nodes;
                for (const auto& node : rail_network.nodes()) nodes.emplace(node.id, &node);
                auto nearest = tolerance;
                auto nearest_ray = std::numeric_limits<double>::infinity();
                for (const auto& edge : rail_network.edges()) {
                    if (!edge.enabled || edge.station_internal ||
                        (underground_view != (edge.elevation_mode == rail::RailElevationMode::Underground))) continue;
                    const auto a = nodes.find(edge.from), b = nodes.find(edge.to);
                    if (a == nodes.end() || b == nodes.end()) continue;
                    const auto dx = b->second->x - a->second->x, dz = b->second->z - a->second->z;
                    auto rail_point = point;
                    // Project onto this track's actual height, not the ground
                    // behind an elevated railway. Refine for sloped segments.
                    auto t = 0.5;
                    auto ray_t = 0.0;
                    for (int refinement = 0; refinement < 3; ++refinement) {
                        if (std::abs(ray_direction[1]) > 1.0e-8) {
                            ray_t = (std::lerp(a->second->elevation, b->second->elevation, t) -
                                ray_origin[1]) / ray_direction[1];
                            rail_point = {ray_origin[0] + ray_direction[0] * ray_t,
                                ray_origin[2] + ray_direction[2] * ray_t};
                        }
                        t = std::clamp(((rail_point.x - a->second->x) * dx +
                            (rail_point.y - a->second->z) * dz) / std::max(1.0e-9, dx * dx + dz * dz), 0.0, 1.0);
                    }
                    const auto distance = std::hypot(rail_point.x - a->second->x - dx * t,
                        rail_point.y - a->second->z - dz * t);
                    if (ray_t > 0.0 && distance <= tolerance &&
                        (distance < nearest - 0.05 || (std::abs(distance - nearest) <= 0.05 && ray_t < nearest_ray))) {
                        nearest = distance; nearest_ray = ray_t; rail_id = edge.id;
                    }
                }
            }
            const auto key = std::to_string(road_id) + ":" + std::to_string(rail_id) + ":" +
                std::to_string(static_cast<int>(road_tool.profile())) + ":" +
                (active_custom_road ? corridor_asset_key(*active_custom_road) : "") + ":" +
                std::to_string(rail_track_count) + ":" + std::to_string(road_source.topology_version()) + ":" +
                std::to_string(road_source.cost_capacity_version()) + ":" + std::to_string(rail_network.edges().size()) + ":" +
                std::to_string(rail_network.services().size()) + ":" + std::to_string(parcel_buildings.buildings().size()) + ":" +
                std::to_string(regional_transport.revision()) + ":" + std::to_string(area_revision);
            const auto now = std::chrono::steady_clock::now();
            const bool simulation_changed = utility_tick != upgrade_checked_tick &&
                now - upgrade_checked_at >= std::chrono::milliseconds(500);
            if (force || upgrade_cache_key != key || simulation_changed) {
                upgrade_cache_key = key;
                upgrade_checked_at = now;
                upgrade_checked_tick = utility_tick;
                if (road_upgrade_mode) {
                    road_upgrade_plan = transport::plan_road_upgrade(road_source, corridor_runtime,
                        road_id, road_tool.profile(), active_custom_road, &terrain_heightfield);
                    auto& preview = road_upgrade_plan.preview;
                    const auto profile = road_tool.profile();
                    const auto unlock = profile == transport::RoadProfile::Collector ? game::UnlockId::Collector :
                        profile == transport::RoadProfile::Arterial ? game::UnlockId::Arterial :
                        profile == transport::RoadProfile::HighCapacity ? game::UnlockId::Highway : game::UnlockId::LocalStreet;
                    if (preview.valid && !game_session.is_unlocked(unlock)) {
                        preview.valid = false; preview.reason = "MilestoneLocked";
                    }
                    if (preview.valid) {
                        std::vector<std::array<double, 2U>> path;
                        for (const auto& p : preview.request.points) path.push_back({p.x, p.y});
                        const auto* runtime = selected_corridor_runtime();
                        const auto width = runtime ? runtime->total_width : transport::road_corridor_type(profile).total_width;
                        const auto offset = runtime ? (runtime->right_extent - runtime->left_extent) * 0.5 : 0.0;
                        const auto half_width = std::max(0.0, width * 0.5 - 0.25);
                        if (app::placed_area_intersects_corridor(placed_areas, path, half_width, offset)) {
                            preview.valid = false;
                            preview.reason = "Occupied";
                        }
                        for (const auto& obstacle : placement_obstacles(0U,false,road_upgrade_plan.segment)) {
                            if (!obstacle.boundary.empty()) continue;
                            if (building::parcel_footprint_intersects_polyline(
                                    {obstacle.x, obstacle.z, obstacle.width, obstacle.depth, obstacle.rotation}, path,
                                    half_width)) {
                                preview.valid = false; preview.reason = "Occupied"; break;
                            }
                        }
                    }
                } else {
                    rail_upgrade_plan = rail::plan_rail_upgrade(rail_network, rail_id,
                        static_cast<int>(rail_track_count), terrain_heightfield, &water_geography);
                    if (rail_id == 0U) rail_upgrade_plan.reason = "SelectUpgradeTarget";
                    if (rail_upgrade_plan.valid && rail_track_count == 2U && rail_upgrade_plan.paths.size() > 1U) {
                        std::vector<RailWorldPoint> path;
                        for (const auto& p : rail_upgrade_plan.paths.back()) path.push_back({p.x, p.z});
                        if (occupied_corridor_intersects(path, 2.0)) {
                            rail_upgrade_plan.valid = false; rail_upgrade_plan.reason = "Occupied";
                        }
                        std::vector<std::array<double, 2U>> points;
                        for (const auto& p : path) points.push_back({p.x, p.y});
                        for (const auto& facility : visual_civic.facilities()) {
                            const auto [w, d] = civic_facility_dimensions(facility.service, facility.archetype);
                            if (building::parcel_footprint_intersects_polyline(
                                    {facility.x, facility.z, w, d, facility.rotation}, points, 2.0)) {
                                rail_upgrade_plan.valid = false; rail_upgrade_plan.reason = "Occupied";
                            }
                        }
                        for (const auto& facility : utility_facility_placements) {
                            if (building::parcel_footprint_intersects_polyline(
                                    {facility.x, facility.z, facility.width, facility.depth, facility.rotation}, points, 2.0)) {
                                rail_upgrade_plan.valid = false; rail_upgrade_plan.reason = "Occupied";
                            }
                        }
                    }
                }
                preview_upload_required = true;
            }
            const auto previous_valid = upgrade_valid;
            upgrade_valid = road_upgrade_mode ? road_upgrade_plan.preview.valid : rail_upgrade_plan.valid;
            upgrade_reason = road_upgrade_mode ? road_upgrade_plan.preview.reason : rail_upgrade_plan.reason;
            upgrade_cost = scaled_construction_cost(road_upgrade_mode ? road_upgrade_plan.cost : rail_upgrade_plan.cost);
            upgrade_distance = road_upgrade_mode ? road_upgrade_plan.preview.distance : rail_upgrade_plan.length;
            if (upgrade_valid && upgrade_cost > visual_finance.available_construction_cash() + 1.0e-6) {
                upgrade_valid = false; upgrade_reason = "InsufficientFunds";
            }
            if (previous_valid != upgrade_valid) preview_upload_required = true;
        };
        const auto return_to_city = [&] {
            player_ui.screen = ui::UiScreen::City;
            player_ui.tool = ui::PlayerTool::Inspect;
            player_ui.speed = ui::SimulationSpeed::One;
            player_ui.data_panel_open = false;
            player_ui.context_panel_open = false;
        };
