        const auto configure_road_request = [&](transport::RoadPlacementRequest request) {
            // A grid contains many independent roads. The drag's endpoint
            // heights cannot be copied to every line in the grid.
            if (road_tool.mode() == transport::RoadToolMode::Grid &&
                request.points.size() >= 2U) {
                const bool ground = road_follow_terrain &&
                    std::abs(road_height_offset) <= 1.0e-9;
                if (ground) {
                    request.grade = transport::RoadGrade::AtGrade;
                    request.connect_at_grade_intersections = true;
                    request.elevation_mode = transport::RoadElevationMode::FollowTerrain;
                } else {
                    const auto& start = request.points.front();
                    const auto& end = request.points.back();
                    const bool raised = std::abs(road_height_offset) > 1.0e-9;
                    request.grade = raised ? transport::RoadGrade::GradeSeparated :
                        transport::RoadGrade::AtGrade;
                    request.connect_at_grade_intersections = !raised;
                    request.elevation_mode = transport::RoadElevationMode::Fixed;
                    request.fixed_elevation = static_cast<double>(
                        terrain_heightfield.sample_render_height(start.x, start.y)) +
                        road_height_offset - (raised ? 0.18 : 0.0);
                    request.fixed_elevation_end = static_cast<double>(
                        terrain_heightfield.sample_render_height(end.x, end.y)) +
                        road_height_offset - (raised ? 0.18 : 0.0);
                    request.linear_vertical_profile = std::abs(
                        request.fixed_elevation_end - request.fixed_elevation) > 1.0e-9;
                }
            }
            const bool bounded_preflight = request.points.size() >= 2U &&
                std::hypot(request.points.back().x - request.points.front().x,
                    request.points.back().y - request.points.front().y) <=
                    transport::road_maximum_construction_length_m &&
                (!request.curve || (
                    std::hypot(request.curve->p1.x - request.curve->p0.x,
                        request.curve->p1.y - request.curve->p0.y) +
                    std::hypot(request.curve->p2.x - request.curve->p1.x,
                        request.curve->p2.y - request.curve->p1.y) +
                    std::hypot(request.curve->p3.x - request.curve->p2.x,
                        request.curve->p3.y - request.curve->p2.y) <=
                    transport::road_maximum_construction_length_m));
            if (!road_follow_terrain && request.elevation_mode == transport::RoadElevationMode::Fixed &&
                request.grade == transport::RoadGrade::AtGrade && bounded_preflight) {
                transport::RoadNetworkSource probe;
                (void)probe.add_node({1U, request.points.front(), {}});
                (void)probe.add_node({2U, request.points.back(), {}});
                const transport::RoadSourceSegment segment{1U, 1U, 2U, request.profile,
                    request.directionality, request.capacity, request.free_flow_cost, {},
                    request.grade, request.curve, request.elevation_mode,
                    request.fixed_elevation, request.linear_vertical_profile,
                    request.fixed_elevation_end};
                if (probe.add_segment(segment)) {
                    const auto diagnostic = terrain::evaluate_road_construction(
                        terrain_heightfield, probe, *probe.find_segment(1U));
                    if (diagnostic.classification == terrain::RoadConstructionClass::BridgeCandidate ||
                        diagnostic.classification == terrain::RoadConstructionClass::TunnelCandidate) {
                        // A structural span has no level junction or ordinary
                        // street frontage. Preserve the physical deck height
                        // when adding the grade-separated rendering lift.
                        request.grade = transport::RoadGrade::GradeSeparated;
                        request.connect_at_grade_intersections = false;
                        request.fixed_elevation -= 0.18;
                        request.fixed_elevation_end -= 0.18;
                    }
                }
            }
            transport::apply_corridor_to_road_request(request, selected_corridor_runtime());
            if (request.points.size() >= 2U && (request.snap_to_nodes || request.snap_to_segments)) {
                constexpr double grade_separated_lift = 0.18;
                const transport::RoadGeometryConfig geometry_config{};
                std::array<std::optional<terrain::RoadElevationHit>, 2U> hits{
                    terrain::find_road_elevation_near(terrain_heightfield, road_source,
                        request.points.front(), geometry_config.segment_snap_tolerance),
                    terrain::find_road_elevation_near(terrain_heightfield, road_source,
                        request.points.back(), geometry_config.segment_snap_tolerance)};
                const bool joins_elevated = std::any_of(hits.begin(), hits.end(), [](const auto& hit) {
                    return hit && hit->grade == transport::RoadGrade::GradeSeparated;
                });
                if (request.grade != transport::RoadGrade::GradeSeparated && joins_elevated) {
                    // A ground road that meets a bridge stays a ground road, so it
                    // keeps its zoning frontage; only its joined end takes the deck
                    // height. Near ground level it simply follows the terrain.
                    std::array<double, 2U> ground{
                        static_cast<double>(terrain_heightfield.sample_render_height(
                            request.points.front().x, request.points.front().y)),
                        static_cast<double>(terrain_heightfield.sample_render_height(
                            request.points.back().x, request.points.back().y))};
                    auto ends = ground;
                    for (std::size_t index = 0U; index < hits.size(); ++index) {
                        if (hits[index]) ends[index] = hits[index]->elevation;
                    }
                    constexpr double level_tolerance = 0.5;
                    request.connect_at_grade_intersections = true;
                    if (road_follow_terrain && std::abs(ends[0] - ground[0]) <= level_tolerance &&
                        std::abs(ends[1] - ground[1]) <= level_tolerance) {
                        request.elevation_mode = transport::RoadElevationMode::FollowTerrain;
                    } else {
                        request.elevation_mode = transport::RoadElevationMode::Fixed;
                        request.fixed_elevation = ends[0];
                        request.fixed_elevation_end = ends[1];
                        request.linear_vertical_profile = std::abs(ends[1] - ends[0]) > 1.0e-9;
                    }
                } else if (request.grade == transport::RoadGrade::GradeSeparated) {
                    std::array<double, 2U> actual_elevations{};
                    if (request.elevation_mode == transport::RoadElevationMode::Fixed) {
                        const double lift = request.grade == transport::RoadGrade::GradeSeparated ?
                            grade_separated_lift : 0.0;
                        actual_elevations = {request.fixed_elevation + lift,
                            (request.linear_vertical_profile ? request.fixed_elevation_end : request.fixed_elevation) +
                                lift};
                    } else {
                        actual_elevations = {
                            static_cast<double>(terrain_heightfield.sample_render_height(
                                request.points.front().x, request.points.front().y)),
                            static_cast<double>(terrain_heightfield.sample_render_height(
                                request.points.back().x, request.points.back().y))};
                    }
                    for (std::size_t index = 0U; index < hits.size(); ++index) {
                        if (hits[index]) actual_elevations[index] = hits[index]->elevation;
                    }
                    request.grade = transport::RoadGrade::GradeSeparated;
                    request.connect_at_grade_intersections = false;
                    request.elevation_mode = transport::RoadElevationMode::Fixed;
                    request.fixed_elevation = actual_elevations.front() - grade_separated_lift;
                    request.fixed_elevation_end = actual_elevations.back() - grade_separated_lift;
                    request.linear_vertical_profile = std::abs(
                        request.fixed_elevation_end - request.fixed_elevation) > 1.0e-9;
                }
            }
            return request;
        };
        const auto apply_road_height_profile = [&](transport::RoadWorldPosition endpoint,
            std::optional<double> endpoint_surface_elevation = std::nullopt,
            bool endpoint_on_elevated_surface = false) {
            const auto start_offset = road_start_height_offset.value_or(road_height_offset);
            const bool joins_elevated_surface = road_start_on_elevated_surface ||
                endpoint_on_elevated_surface;
            // Fixed profiles store the logical elevation before the small
            // grade-separated render/simulation lift is applied.
            constexpr double grade_separated_lift = 0.18;
            const auto start = road_tool.start_position().value_or(endpoint);
            const auto start_surface = road_start_on_elevated_surface && road_start_surface_elevation ?
                *road_start_surface_elevation : static_cast<double>(
                    terrain_heightfield.sample_render_height(start.x, start.y));
            const auto end_surface = endpoint_on_elevated_surface && endpoint_surface_elevation ?
                *endpoint_surface_elevation : static_cast<double>(
                    terrain_heightfield.sample_render_height(endpoint.x, endpoint.y));
            const bool zero_offset = std::abs(start_offset) <= 1.0e-9 &&
                std::abs(road_height_offset) <= 1.0e-9;
            if (road_follow_terrain && zero_offset && !joins_elevated_surface) {
                road_tool.set_grade(transport::RoadGrade::AtGrade);
                road_tool.set_follow_terrain();
                return;
            }
            const auto start_elevation = start_surface + start_offset;
            const auto end_elevation = end_surface + road_height_offset;
            const bool raised = !zero_offset;
            road_tool.set_grade(raised ? transport::RoadGrade::GradeSeparated :
                transport::RoadGrade::AtGrade);
            road_tool.set_fixed_profile(start_elevation - (raised ? grade_separated_lift : 0.0),
                end_elevation - (raised ? grade_separated_lift : 0.0));
        };
        transport::RoadPlacementPreviewCache road_preview_cache;
        transport::RoadPlacementPreviewCache parallel_road_preview_cache;
        const auto evaluate_build_road = [&](const transport::RoadPlacementRequest& request,
            transport::RoadNetworkSource* preview_source = nullptr,
            transport::RoadPlacementPreviewCache* preview_cache = nullptr) {
            auto effective_request = request;
            const auto* construction_runtime = selected_corridor_runtime();
            effective_request.construction_width = construction_runtime ? construction_runtime->total_width :
                transport::road_corridor_type(request.profile).total_width;
            if (construction_anarchy) {
                // Do not split or connect an overlapping/crossing road. This
                // leaves the placed corridor structurally valid while allowing
                // the visual overlap requested by Anarchy.
                effective_request.connect_at_grade_intersections = false;
            }
            auto preview = preview_cache != nullptr && preview_source == nullptr ?
                preview_cache->evaluate(road_source, effective_request, &terrain_heightfield) :
                transport::evaluate_road_preview(
                    preview_source ? *preview_source : road_source, effective_request, &terrain_heightfield);
            const auto* runtime = selected_corridor_runtime();
            if (!construction_anarchy && preview.valid &&
                road_request_intersects_buildings(preview.request, runtime)) {
                preview.valid = false;
                preview.reason = "BuildingOccupied";
                preview.edit.failure = transport::RoadEditFailure::InfrastructureConflict;
                preview.edit.error = "road corridor enters an occupied building parcel";
            }
            if (construction_anarchy && preview.edit.success) {
                preview.valid = true;
                preview.reason = "Anarchy";
                preview.edit.failure = transport::RoadEditFailure::None;
                preview.edit.error.clear();
            }
            const auto reference_cost = runtime == nullptr ?
                visual_finance.config().capital_cost_per_road_reference_length :
                runtime->construction_rules.capital_cost_per_reference_length;
            const auto planned_cost = scaled_construction_cost(corridor::road_construction_cost(
                    preview.distance, reference_cost) +
                preview.infrastructure_cost.estimated_earthwork_cost +
                preview.infrastructure_cost.estimated_tunnel_cost);
            if (preview.valid && planned_cost > visual_finance.available_construction_cash() + 1.0e-6) {
                preview.valid = false;
                preview.reason = "InsufficientFunds";
                preview.edit.failure = transport::RoadEditFailure::InsufficientFunds;
            }
            return std::pair{std::move(preview), planned_cost};
        };
        struct RoadGridEvaluation {
            std::vector<transport::RoadPlacementPreview> previews;
            std::vector<transport::RoadPlacementRequest> requests;
            bool valid = false;
            std::string reason = "InvalidGridGeometry";
            double cost = 0.0;
        };
        const auto evaluate_build_road_grid = [&](std::span<const transport::RoadPlacementRequest> requests) {
            RoadGridEvaluation result{};
            if (requests.size() < 4U || requests.size() > 64U) return result;
            auto staged = road_source;
            result.previews.reserve(requests.size());
            result.requests.reserve(requests.size());
            for (const auto& input : requests) {
                auto [preview, cost] = evaluate_build_road(input, &staged);
                result.cost += cost;
                result.reason = preview.reason;
                result.previews.push_back(preview);
                if (!preview.valid) return result;
                const auto edit = transport::place_road(staged, preview.request);
                if (!edit.success) {
                    result.reason = edit.error.empty() ? "InvalidGridGeometry" : edit.error;
                    return result;
                }
                result.requests.push_back(preview.request);
            }
            result.valid = true;
            result.reason = "Ready";
            return result;
        };
        const auto apply_road_earthworks = [&](std::span<const transport::RoadSegmentId> segments) {
            constexpr double transition_margin = 6.0;
            constexpr double maximum_width_multiplier = 4.0;
            std::vector<terrain::TerrainBrush> brushes;
            std::size_t capped_sections = 0U;
            for (const auto id : segments) {
                const auto* segment = road_source.find_segment(id);
                if (segment == nullptr ||
                    (segment->elevation_mode != transport::RoadElevationMode::Fixed &&
                        segment->grade != transport::RoadGrade::GradeSeparated)) continue;
                const auto elevation = terrain::build_road_elevation_profile(
                    terrain_heightfield, road_source, *segment);
                const auto alignment = terrain::build_road_infrastructure_alignment(
                    terrain_heightfield, road_source, *segment, elevation);
                auto plan = transport::build_infrastructure_earthwork_plan(alignment,
                    {.shoulder_width = 0.75, .transition_margin = transition_margin});
                if (!plan.complete) continue;
                // Use the larger of the two edge requirements for a symmetric corridor.
                for (std::size_t i = 0; i < plan.samples.size(); ++i) {
                    auto& sample = plan.samples[i];
                    const auto* prev = i > 0 && !sample.starts_span ? &plan.samples[i - 1] : nullptr;
                    const auto* next = i + 1 < plan.samples.size() && !plan.samples[i + 1].starts_span ? &plan.samples[i + 1] : nullptr;
                    if (!prev && !next) continue;
                    const auto& a = prev ? *prev : sample;
                    const auto& b = next ? *next : sample;
                    const double dx = b.x - a.x, dz = b.z - a.z;
                    const double length = std::hypot(dx, dz);
                    if (length <= 1.0e-8) continue;
                    double required = transition_margin;
                    for (const double side : {-1.0, 1.0}) {
                        const double offset = side * sample.flatten_half_width;
                        const double ground = terrain_heightfield.sample_render_height(
                            sample.x - dz / length * offset, sample.z + dx / length * offset);
                        const double difference = ground - sample.target_elevation;
                        required = std::max(required, std::abs(difference) * (difference >= 0.0 ? 1.5 : 2.0));
                    }
                    const double maximum = sample.affected_half_width * maximum_width_multiplier;
                    double radius = std::min(maximum, sample.flatten_half_width + required);
                    // On sloping ground the original surface at the outer edge
                    // can be farther from the road than at the shoulder.
                    const auto reaches_ground = [&](double r) {
                        const double run = r - sample.flatten_half_width;
                        for (const double side : {-1.0, 1.0}) {
                            const double ground = terrain_heightfield.sample_render_height(
                                sample.x - dz / length * side * r, sample.z + dx / length * side * r);
                            const double difference = ground - sample.target_elevation;
                            if (std::abs(difference) * (difference >= 0.0 ? 1.5 : 2.0) > run + 1.0e-6)
                                return false;
                        }
                        return true;
                    };
                    const double step = std::max(terrain_heightfield.config().sample_spacing, 1.0);
                    while (radius < maximum && !reaches_ground(radius))
                        radius = std::min(maximum, radius + step);
                    if (!reaches_ground(radius)) ++capped_sections;
                    sample.affected_half_width = radius;
                }
                std::optional<transport::InfrastructureEarthworkSample> previous;
                for (const auto& sample : plan.samples) {
                    if (sample.starts_span || !previous) { previous = sample; continue; }
                    if (std::hypot(sample.x - previous->x, sample.z - previous->z) <= 1.0e-8) {
                        previous = sample; continue;
                    }
                    terrain::TerrainBrush brush{};
                    brush.operation = terrain::TerrainEditOperation::Slope;
                    brush.center_x = previous->x; brush.center_z = previous->z;
                    brush.radius = std::max(previous->affected_half_width, sample.affected_half_width);
                    brush.strength = 1.0; brush.target_height = previous->target_elevation;
                    brush.falloff = terrain::TerrainBrushFalloff::Linear;
                    brush.end_x = sample.x; brush.end_z = sample.z;
                    brush.end_height = sample.target_elevation;
                    brush.inner_radius = std::min(previous->flatten_half_width, sample.flatten_half_width);
                    brush.clamp_to_segment_ends = true;
                    brushes.push_back(brush);
                    previous = sample;
                }
            }
            if (capped_sections != 0U)
                core::log(core::LogLevel::Info, "Road earthworks: slope width capped at " +
                    std::to_string(capped_sections) + " cross sections");
            return terrain::apply_terrain_slope_brushes_batch(terrain_heightfield, brushes);
        };
        const auto prepare_chiba_earthwork = [&] {
            core::log(core::LogLevel::Info, "Chiba proof: selecting DEM alignment");
            auto proof = app::make_chiba_road_fixture(terrain_heightfield);
            if (!proof.valid) throw std::runtime_error(proof.error);
            road_source = std::move(proof.roads);
            camera.center_x = proof.center_x; camera.center_y = proof.center_z;
            camera.target_height = proof.target_height;
            camera.world_height = 140.0; camera.distance = 220.0;
            camera.yaw = .58; camera.pitch = .85;
            terrain_heightfield.update_residency(proof.center_x, proof.center_z, 3U);
            core::log(core::LogLevel::Info, "Chiba proof: applying construction earthwork");
            const std::array segments{transport::RoadSegmentId{1U}};
            const auto earthwork = apply_road_earthworks(segments);
            core::log(core::LogLevel::Info, "Chiba proof: rebuilding road dependencies and hydrology");
            road_cache.mark_all_dirty(road_source);
            terrain_road_dependencies.rebuild(terrain_heightfield, road_source);
            core::log_format(core::LogLevel::Info, "Chiba proof: hydrology rebuild with {} resident pages",
                terrain_heightfield.resident_pages().size());
            terrain_water_publish(true);
            hydrology.rebuild(terrain_heightfield);
            core::log_format(core::LogLevel::Info, "Chiba proof: hydrology ready, {} cells",
                hydrology.snapshot().cells().size());
            water_geography = terrain::WaterGeographySnapshot::build(terrain_heightfield, hydrology.snapshot());
            core::log(core::LogLevel::Info, "Chiba proof: water geography ready");
            refresh_terrain_visual(camera.world_height, 0U);
            geometry_dirty = true; terrain_upload_required = true;
            core::log_format(core::LogLevel::Info, "Chiba road earthwork: cut={} fill={} changed_samples={}",
                earthwork.cut_volume, earthwork.fill_volume, earthwork.changed_samples);
        };
        if (visual_scene == L"chiba-earthwork") prepare_chiba_earthwork();
        const auto capture_infrastructure_history = [&](bool include_parcel_buildings = false,
            bool include_regional_transport = false) {
            core::HitchScope hitch_scope_1("history-snapshot", "roads", road_source.segments().size());
            const auto started = perf_ui_soak ? std::chrono::steady_clock::now() :
                std::chrono::steady_clock::time_point{};
            // Paused construction/removal invalidates civic diagnostics without
            // running a simulation frame. History must be as restorable as a
            // normal save, including the newly added/removed facility list.
            refresh_epidemic_healthcare_pressure();
            (void)visual_civic.update(utility_tick);
            const auto prepared = perf_ui_soak ? std::chrono::steady_clock::now() : started;
            double roads_ms = 0, corridors_ms = 0, terrain_ms = 0, zoning_ms = 0;
            double civic_ms = 0, networks_ms = 0, finance_ms = 0, rail_ms = 0, parcels_ms = 0;
            const auto timed_capture = [&](double& elapsed, const auto& capture) {
                if (!perf_ui_soak) return capture();
                const auto begin = std::chrono::steady_clock::now();
                auto value = capture();
                elapsed += std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - begin).count();
                return value;
            };
            auto result = InfrastructureHistoryState{
                timed_capture(roads_ms, [&] { return history_road_snapshot.acquire(
                    {road_source.change_stamp(), road_source.topology_version(), metro_overview_generation},
                    [&] { return road_source.capture_persistent_state(); }); }),
                timed_capture(corridors_ms, [&] { return corridor_runtime.capture(road_source); }),
                timed_capture(terrain_ms, [&] { return history_terrain_snapshot.acquire(
                    terrain_heightfield.render_content_hash(),
                    [&] { return terrain_heightfield.capture_persistent_state(); }); }),
                timed_capture(zoning_ms, [&] { return zoning.capture_persistent_state(); }),
                timed_capture(civic_ms, [&] { return visual_civic.capture_persistent_state(); }),
                timed_capture(networks_ms, [&] { return water_network.capture_persistent_state(); }),
                timed_capture(networks_ms, [&] { return sewage_network.capture_persistent_state(); }),
                timed_capture(networks_ms, [&] { return power_network.capture_persistent_state(); }),
                timed_capture(finance_ms, [&] { return visual_finance.capture_persistent_state(); }),
                timed_capture(rail_ms, [&] {
                    return std::make_shared<const rail::RailPersistentState>(rail_network.capture_persistent_state());
                }),
                timed_capture(parcels_ms, [&] {
                    return include_parcel_buildings ?
                        std::optional{parcel_buildings.capture_persistent_state()} : std::nullopt;
                }),
                utility_placements,
                utility_network_segments,
                utility_facility_placements, road_distribution, next_utility_node_id,
                next_utility_record_id, next_utility_pipe_id,
                include_regional_transport ? std::optional{regional_transport.state()} : std::nullopt};
            if (perf_ui_soak) {
                const auto finished = std::chrono::steady_clock::now();
                const double total = std::chrono::duration<double, std::milli>(finished - started).count();
                const double health = std::chrono::duration<double, std::milli>(prepared - started).count();
                const double other = total - health - roads_ms - corridors_ms - terrain_ms - zoning_ms -
                    civic_ms - networks_ms - finance_ms - rail_ms - parcels_ms;
                core::log_format(core::LogLevel::Info,
                    "History snapshot phases: total={:.3f} health={:.3f} roads={:.3f} corridors={:.3f} terrain={:.3f} zoning={:.3f} civic={:.3f} networks={:.3f} finance={:.3f} rail={:.3f} parcels={:.3f} other={:.3f} include_parcels={}",
                    total, health, roads_ms, corridors_ms, terrain_ms, zoning_ms, civic_ms,
                    networks_ms, finance_ms, rail_ms, parcels_ms, other, include_parcel_buildings);
            }
            return result;
        };
        const auto restore_infrastructure_history = [&](const InfrastructureHistoryState& state,
            const finance::MunicipalFinancePersistentState* finance_state = nullptr) {
            cancel_station_module();
            station_extension_active = false;
            station_extension_preview = {};
            ++station_extension_revision;
            player_ui.station_extension_active = player_ui.station_extension_valid = false;
            station_information_cache.invalidate();
            station_pedestrians.reset();
            storefront_pedestrians.reset();
            history_road_snapshot.clear();
            history_terrain_snapshot.clear();
            utility_coverage_cache_invalidated = true;
            upgrade_cache_key.clear();
            runtime_completed_capacity.reset();
            std::string restore_error;
            if (!terrain_heightfield.restore_persistent_state(*state.terrain, &restore_error) ||
                !road_source.restore_persistent_state(*state.roads, &restore_error) ||
                !corridor_runtime.restore(state.corridors, road_source, {}, &restore_error) ||
                !zoning.restore_persistent_state(state.zoning, &restore_error) ||
                !visual_civic.restore_persistent_state(state.civic, &restore_error) ||
                !water_network.restore_persistent_state(state.water, &restore_error) ||
                !sewage_network.restore_persistent_state(state.sewage, &restore_error) ||
                !power_network.restore_persistent_state(state.power, &restore_error) ||
                !visual_finance.restore_persistent_state_preserving_capital_subsidy(
                    finance_state ? *finance_state : state.finance, &restore_error) ||
                !rail_network.restore_persistent_state(*state.rail, &restore_error) ||
                (state.parcel_buildings && !parcel_buildings.restore_persistent_state(
                    *state.parcel_buildings, &restore_error))) {
                core::log_format(core::LogLevel::Error,
                    "Infrastructure history restore failed: {}", restore_error);
                return false;
            }
            invalidate_visible_zoning_grid();
            utility_placements = state.utility_lines;
            utility_network_segments = state.utility_network_segments;
            utility_facility_placements = state.utility_facilities;
            road_distribution = state.road_distribution;
            road_distribution_layout.rebuild(road_source);
            parcel_buildings.set_road_utility_access(utilities::road_distribution_access(
                road_distribution_layout, road_distribution, power_network, water_network, sewage_network, utility_world), road_distribution.enabled);
            next_utility_node_id = state.next_utility_node;
            next_utility_record_id = state.next_utility_record;
            next_utility_pipe_id = state.next_utility_connection;
            terrain_heightfield.update_residency(camera.center_x, camera.center_y, 1U);
            terrain_water_discard();
            hydrology.rebuild(terrain_heightfield);
            water_geography = terrain::WaterGeographySnapshot::build(
                terrain_heightfield, hydrology.snapshot());
            reset_async_terrain_render();
            terrain_cache = {};
            water_cache = {};
            ++metro_edit_generation;
            refresh_terrain_visual(camera.world_height, 0U);
            water_cache.rebuild_resident(
                terrain_heightfield, hydrology.snapshot(), &water_geography);
            pending_terrain_refresh.clear();
            terrain_upload_required = true;
            water_upload_required = true;
            const auto page_size = road_cache.page_size();
            road_cache = graphics::RoadRenderPageCache(page_size);
            road_cache.set_terrain(&terrain_heightfield);
            road_cache.set_corridor_bindings(corridor_runtime.bindings());
            active_road_lod = visual_road_lod_for_camera(camera.world_height);
            (void)road_cache.set_detail_level(base_road_lod());
            cancel_road_lod_prewarm();
            renderer.reset_road_lod(base_road_lod());
            road_cache.mark_all_dirty(road_source);
            terrain_road_dependencies.rebuild(terrain_heightfield, road_source);
            launch_routing_compile();
            refresh_zoned_parcels();
            // refresh_zoned_parcels derives the parcel layout required by a
            // road/zoning undo. Restore the recorded building lifecycle once
            // more so a demolition undo also revives the exact building.
            if (state.parcel_buildings) {
                if (!parcel_buildings.restore_persistent_state(
                        *state.parcel_buildings, &restore_error)) {
                    core::log_format(core::LogLevel::Error,
                        "Infrastructure building history restore failed: {}", restore_error);
                    return false;
                }
                parcel_visual_pages = graphics::project_parcel_buildings(parcel_buildings,
                    building_projection.assets(), utility_tick, nullptr, &terrain_heightfield);
                parcel_projection_cache_valid = false;
                (void)rebuild_authored_buildings();
                append_visual_scene_building();
                building_upload_required = true;
            }
            configure_road_utility_demand();
            prepare_telecom_power_loads();
            (void)utility_loop.update(utility_tick, true);
            (void)power_loop.update(utility_tick, true);
            city_services_last_update = UINT64_MAX;
            update_city_services();
            refresh_road_utility_rates();
            (void)rebuild_authored_buildings();
            rail_mesh_worker.invalidate_world();
            cached_rail_render_hash = std::numeric_limits<std::uint64_t>::max();
            cached_rail_render_lod.reset();
            cached_rail_static_slice_revision = std::numeric_limits<std::uint64_t>::max();
            cached_rail_train_visual_revision = std::numeric_limits<std::uint64_t>::max();
            pending_utility_node = 0U;
            pending_utility_segment = 0U;
            pending_utility_start.reset();
            rail_pending_start.reset();
            rail_pending_start_snap.reset();
            rail_pending_control.reset();
            rail_line_builder.clear();
            rail_line_validation = {};
            rail_line_message.clear();
            rail_line_error = false;
            geometry_dirty = true;
            page_upload_required = true;
            preview_upload_required = true;
            selected.reset();
            road_cache.set_selected({});
            return true;
        };
        const auto push_infrastructure_history = [&](InfrastructureHistoryState before,
            std::vector<building::DemolishedBuilding> demolished_buildings = {}) {
            infrastructure_redo.clear();
            const bool include_parcel_buildings = before.parcel_buildings.has_value();
            const bool include_regional_transport = before.regional_transport.has_value();
            infrastructure_undo.push_back({std::move(before),
                capture_infrastructure_history(include_parcel_buildings, include_regional_transport),
                std::move(demolished_buildings)});
            if (infrastructure_undo.size() > 64U)
                infrastructure_undo.erase(infrastructure_undo.begin());
        };
        const auto push_regional_transport_history = [&](InfrastructureHistoryState before) {
            if (!before.regional_transport)
                throw std::logic_error("regional history requires a regional transport snapshot");
            push_infrastructure_history(std::move(before));
            infrastructure_undo.back().regional_edit = true;
        };
        const auto station_history_zoning_signature = [&] {
            const auto state = zoning.capture_persistent_state();
            auto hash = zoning.state_hash();
            for (const auto value : {state.next_serial, state.config.seed,
                    std::bit_cast<std::uint64_t>(state.config.chunk_world_size)})
                hash = (hash ^ value) * 1099511628211ULL;
            return hash;
        };
        const auto cancel_station_extension = [&] {
            station_extension_active = false;
            station_extension_preview = {};
            ++station_extension_revision;
            player_ui.station_extension_active = false;
            player_ui.station_extension_valid = false;
            preview_upload_required = true;
        };
        const auto evaluate_station_extension = [&](rail::RailStationId id, std::uint32_t cars) {
            const auto station = std::find_if(rail_network.stations().begin(), rail_network.stations().end(),
                [id](const auto& value) { return value.id == id; });
            double cost = 0.0;
            if (station != rail_network.stations().end()) {
                const auto current = rail::rail_station_spec(*station).platform_length;
                const auto base = rail::rail_station_layout_spec(station->layout).platform_length;
                cost = scaled_construction_cost(rail_station_cost_for_layout(station->layout) *
                    std::max(0.0, rail::rail_station_platform_length_for_cars(cars) - current) / base);
            }
            const auto obstacles = placement_obstacles(id);
            const auto* authored = rail_vertical_slice.train_vehicle_runtime();
            return app::preview_station_extension(rail_network, id, cars, terrain_heightfield,
                road_source, obstacles, generic_rail_vehicle_runtime.states(),
                authored ? authored->states() : std::span<const rail::RailVehicleState>{},
                cost, visual_finance.available_construction_cash(), &water_geography, construction_anarchy);
        };
        const auto withdraw_unallocated_rail_vehicles = [&](rail::RailServiceId id) {
            const auto service = std::find_if(rail_network.services().begin(), rail_network.services().end(),
                [id](const auto& value) { return value.id == id; });
            if (service == rail_network.services().end() || service->assigned_trainsets != 0U) return;
            (void)generic_rail_vehicle_runtime.unbind_service(id);
            // This is called only after the player's explicit trainset edit to
            // zero. The authored binding signature now invalidates its fleet;
            // NoTrainsets prevents movement/rebinding, including while paused.
            if (rail_vertical_slice.train_spec().service_id == id)
                rail_vertical_slice.tick(rail_network);
        };
        const auto begin_station_extension = [&](rail::RailStationId id, std::uint32_t cars) {
            if (station_module_active) {
                ++station_extension_revision;
                notification_feed.push("Finish or cancel the station equipment preview first",
                    ui::NotificationSeverity::Warning, utility_tick);
                return;
            }
            const auto selection = world_selection.current();
            if (player_ui.screen != ui::UiScreen::City || player_ui.tool != ui::PlayerTool::Inspect ||
                selection.kind != ui::SelectionKind::Station || selection.id != id ||
                !game_session.is_unlocked(game::UnlockId::Rail)) return;
            station_extension_preview = evaluate_station_extension(id, cars);
            station_extension_active = true;
            station_extension_source_length = station_extension_preview.old_platform_length;
            ++station_extension_revision;
            station_extension_checked_at = std::chrono::steady_clock::now();
            player_ui.station_extension_active = true;
            player_ui.station_extension_cars = cars;
            player_ui.station_extension_valid = station_extension_preview.placement.valid;
            preview_upload_required = true;
        };
        const auto apply_station_extension = [&](rail::RailStationId id, std::uint32_t cars,
            std::uint64_t preview_revision) {
            const auto selection = world_selection.current();
            if (station_module_active || !station_extension_active || preview_revision != station_extension_revision ||
                id != station_extension_preview.station_id || cars != station_extension_preview.cars ||
                player_ui.screen != ui::UiScreen::City || player_ui.tool != ui::PlayerTool::Inspect ||
                selection.kind != ui::SelectionKind::Station || selection.id != id ||
                !game_session.is_unlocked(game::UnlockId::Rail)) {
                ++station_extension_revision;
                notification_feed.push("Station extension preview expired; choose the length again",
                    ui::NotificationSeverity::Warning, utility_tick);
                return;
            }
            const auto old_length = station_extension_source_length;
            station_extension_preview = evaluate_station_extension(id, cars);
            // Re-evaluate every authority immediately before touching the world.
            // A stale browser result cannot charge money or overwrite new geometry.
            if (station_extension_preview.old_platform_length != old_length)
                station_extension_preview.message = "Station changed; choose the length again";
            if (!station_extension_preview.placement.valid ||
                station_extension_preview.old_platform_length != old_length) {
                ++station_extension_revision;
                station_extension_preview.placement.valid = false;
                player_ui.station_extension_valid = false;
                notification_feed.push(station_extension_preview.message,
                    ui::NotificationSeverity::Warning, utility_tick);
                audio_bridge.command_failed(audio::PlayerAudioAction::Rail, utility_tick);
                preview_upload_required = true;
                return;
            }
            const StationExtensionHistory extension_history{id, cars, station_extension_preview.cost,
                construction_anarchy, app::station_extension_history_signature(rail_network), 0U, station_history_zoning_signature(), 0U};
            auto history_before = capture_infrastructure_history();
            std::string extension_error;
            if (!app::commit_station_extension(rail_network, station_extension_preview,
                    evaluate_station_extension,
                    [&](double cost) { return record_construction_expense("Station extension", cost); },
                    &extension_error)) {
                ++station_extension_revision;
                station_extension_preview.placement.valid = false;
                station_extension_preview.message = extension_error;
                player_ui.station_extension_valid = false;
                notification_feed.push(extension_error, ui::NotificationSeverity::Warning, utility_tick);
                preview_upload_required = true;
                return;
            }
            // Keep zoning designations: the parcel bridge clips only actual
            // occupied components, leaving empty slots and future land usable.
            refresh_zoned_parcels();
            ++rail_visual_invalidation;
            push_infrastructure_history(std::move(history_before));
            infrastructure_undo.back().station_extension = extension_history;
            infrastructure_undo.back().station_extension->after_rail_hash = app::station_extension_history_signature(rail_network);
            infrastructure_undo.back().station_extension->after_zoning_hash = station_history_zoning_signature();
            notification_feed.push("Station extended in place to " + std::to_string(cars) + " cars" +
                (station_extension_preview.overlap_waived ?
                    "; Anarchy overlap retained existing objects" : ""),
                station_extension_preview.overlap_waived ? ui::NotificationSeverity::Warning :
                    ui::NotificationSeverity::Info, utility_tick);
            audio_bridge.command_succeeded(audio::PlayerAudioAction::Rail, utility_tick);
            cancel_station_extension();
        };
        constexpr std::uint64_t station_module_maximum_web_id = 9007199254740991ULL;
        const auto station_module_ids_supported = [&](const rail::RailStation& station) {
            return std::all_of(station.modules.begin(), station.modules.end(), [&](const auto& module) {
                    return module.id != 0U && module.id <= station_module_maximum_web_id;
                });
        };
        const auto station_module_cost = [&](rail::RailStationModuleKind kind) {
            // Provisional prototype balance: native authority, never an IPC price.
            const auto fraction = kind == rail::RailStationModuleKind::Shop ? .20 : .35;
            return scaled_construction_cost(rail_station_cost_for_layout(
                rail::RailStationLayout::LocalThreeCar) * fraction);
        };
        const auto evaluate_station_module = [&](const app::StationModuleRequest& request) {
            const auto station = std::find_if(rail_network.stations().begin(), rail_network.stations().end(),
                [&](const auto& value) { return value.id == request.station_id; });
            if (station != rail_network.stations().end() && (!station_module_ids_supported(*station) ||
                (request.operation == app::StationModuleOperation::Place &&
                    station->next_module_id > station_module_maximum_web_id))) {
                app::StationModulePreview rejected{};
                rejected.request = request;
                rejected.reason_code = "IdExhausted";
                rejected.message = "This station's equipment IDs exceed the inspector's supported range";
                return rejected;
            }
            const auto obstacles = placement_obstacles(request.station_id);
            return app::preview_station_module(rail_network, request, terrain_heightfield,
                road_source, obstacles, request.operation == app::StationModuleOperation::Remove ?
                    0.0 : station_module_cost(request.kind),
                visual_finance.available_construction_cash(), construction_anarchy, &water_geography);
        };
        const auto reject_station_module = [&](std::string message, std::string code = "PreviewExpired") {
            cancel_station_module();
            station_module_preview.reason_code = std::move(code);
            station_module_preview.message = std::move(message);
            notification_feed.push(station_module_preview.message, ui::NotificationSeverity::Warning, utility_tick);
        };
        const auto begin_station_module = [&](app::StationModuleRequest request) {
            const auto selection = world_selection.current();
            if (station_extension_active || player_ui.screen != ui::UiScreen::City ||
                player_ui.tool != ui::PlayerTool::Inspect || selection.kind != ui::SelectionKind::Station ||
                selection.id != request.station_id || !game_session.is_unlocked(game::UnlockId::Rail)) {
                reject_station_module(station_extension_active ?
                    "Finish or cancel the platform extension first" : "Select the station again");
                return;
            }
            if (request.operation == app::StationModuleOperation::Remove) {
                const auto station = std::find_if(rail_network.stations().begin(), rail_network.stations().end(),
                    [&](const auto& value) { return value.id == request.station_id; });
                if (station != rail_network.stations().end()) {
                    const auto module = std::find_if(station->modules.begin(), station->modules.end(),
                        [&](const auto& value) { return value.id == request.module_id; });
                    if (module != station->modules.end()) {
                        request.kind = module->kind;
                        request.slot_id = module->slot_id;
                    }
                }
            }
            station_module_preview = evaluate_station_module(request);
            station_module_active = true;
            ++station_module_revision;
            station_module_checked_at = std::chrono::steady_clock::now();
            preview_upload_required = true;
        };
        const auto apply_station_module = [&](rail::RailStationId id, std::uint64_t revision) {
            const auto selection = world_selection.current();
            if (!station_module_active || station_extension_active || revision != station_module_revision ||
                station_module_preview.request.station_id != id ||
                player_ui.screen != ui::UiScreen::City || player_ui.tool != ui::PlayerTool::Inspect ||
                selection.kind != ui::SelectionKind::Station || selection.id != id ||
                !game_session.is_unlocked(game::UnlockId::Rail)) {
                reject_station_module("Station equipment preview expired; choose the slot again");
                return;
            }
            auto history_before = capture_infrastructure_history();
            StationModuleHistory module_history{station_module_preview.request, station_module_preview.cost,
                station_module_preview.anarchy, app::station_extension_history_signature(rail_network),
                0U, station_history_zoning_signature(), 0U};
            std::string error;
            const auto operation = station_module_preview.request.operation;
            if (!app::commit_station_module(rail_network, station_module_preview, evaluate_station_module,
                    [&](double cost) { return cost == 0.0 || record_construction_expense(
                        "Station equipment (prototype)", cost); }, &error)) {
                reject_station_module(error);
                audio_bridge.command_failed(audio::PlayerAudioAction::Rail, utility_tick);
                return;
            }
            // Parcel formation suppresses future vacant development only on the
            // built union; existing buildings are grandfathered by rebuild_dirty.
            // No designation, occupied building, train or service is demolished.
            refresh_zoned_parcels();
            invalidate_visible_zoning_grid();
            ++rail_visual_invalidation;
            station_information_cache.invalidate();
            push_infrastructure_history(std::move(history_before));
            module_history.after_rail_hash = app::station_extension_history_signature(rail_network);
            module_history.after_zoning_hash = station_history_zoning_signature();
            infrastructure_undo.back().station_module = module_history;
            notification_feed.push(operation == app::StationModuleOperation::Remove ?
                "Station equipment removed; no refund" :
                station_module_preview.overlap_waived ?
                    "Station equipment installed with Anarchy overlap; existing objects retained" :
                    "Station equipment installed (prototype)",
                station_module_preview.overlap_waived ? ui::NotificationSeverity::Warning :
                    ui::NotificationSeverity::Info, utility_tick);
            audio_bridge.command_succeeded(audio::PlayerAudioAction::Rail, utility_tick);
            cancel_station_module();
        };
        const auto replay_station_module_history = [&](const InfrastructureHistoryRecord& record, bool redo) {
            const auto& edit = *record.station_module;
            const auto& from = redo ? record.before : record.after;
            const auto& target = redo ? record.after : record.before;
            const auto reject = [&](std::string_view message) {
                ++station_module_revision;
                notification_feed.push(message, ui::NotificationSeverity::Warning, utility_tick);
                return false;
            };
            if (app::station_extension_history_signature(rail_network) !=
                    (redo ? edit.before_rail_hash : edit.after_rail_hash) ||
                station_history_zoning_signature() != (redo ? edit.before_zoning_hash : edit.after_zoning_hash))
                return reject("Equipment history cannot overwrite rail, service, simulation or zoning changes made after this edit");
            // Both directions can reintroduce occupied land (undo removal also
            // installs). Revalidate every target-only module against today's world.
            for (const auto& station : target.rail->stations) {
                const auto current = std::find_if(rail_network.stations().begin(), rail_network.stations().end(),
                    [&](const auto& value) { return value.id == station.id; });
                if (current == rail_network.stations().end()) return reject("Station history is no longer valid");
                for (const auto& module : station.modules) {
                    if (std::any_of(current->modules.begin(), current->modules.end(),
                            [&](const auto& value) { return value.id == module.id; })) continue;
                    const auto obstacles = placement_obstacles(station.id);
                    const auto checked = app::preview_station_module(rail_network,
                        {station.id, app::StationModuleOperation::Place, module.kind, module.slot_id, 0U},
                        terrain_heightfield, road_source, obstacles, redo ? edit.cost : 0.0,
                        visual_finance.available_construction_cash(), edit.anarchy, &water_geography);
                    if (!checked.valid) return reject(checked.message);
                }
            }
            auto next_finance = visual_finance;
            if (!next_finance.replay_edit_cash(from.finance, target.finance,
                    redo ? "Redo station equipment" : "Undo station equipment"))
                return reject("Insufficient funds to redo station equipment");
            auto next_rail = rail_network;
            auto next_zoning = zoning;
            std::string error;
            if (!next_rail.restore_persistent_state(*target.rail, &error) ||
                !next_zoning.restore_persistent_state(target.zoning, &error))
                return reject("Station equipment history is no longer valid");
            const auto previous_zoning = zoning.capture_persistent_state();
            if (!zoning.restore_persistent_state(target.zoning, &error)) {
                std::string rollback_error;
                if (!zoning.restore_persistent_state(previous_zoning, &rollback_error))
                    throw std::runtime_error("Equipment zoning history rollback failed: " + rollback_error);
                return reject("Equipment zoning history could not be restored");
            }
            rail_network = std::move(next_rail);
            visual_finance = std::move(next_finance);
            invalidate_visible_zoning_grid();
            refresh_zoned_parcels();
            ++rail_visual_invalidation;
            station_information_cache.invalidate();
            upgrade_cache_key.clear();
            runtime_completed_capacity.reset();
            cancel_station_module();
            cancel_station_extension();
            return true;
        };
        const auto append_station_module_snapshot = [&](std::ostringstream& snapshot) {
            const auto selection = world_selection.current();
            const auto station = std::find_if(rail_network.stations().begin(), rail_network.stations().end(),
                [&](const auto& value) { return value.id == selection.id; });
            const bool available = player_ui.screen == ui::UiScreen::City &&
                player_ui.tool == ui::PlayerTool::Inspect && selection.kind == ui::SelectionKind::Station &&
                game_session.is_unlocked(game::UnlockId::Rail) && station != rail_network.stations().end();
            const bool supported = available && rail::rail_station_supports_modules(*station);
            const bool safe_ids = supported && station_module_ids_supported(*station);
            const bool active = available && station_module_active &&
                station_module_preview.request.station_id == selection.id;
            const auto reason = !available ? std::string{} : !supported ?
                std::string{"This prototype supports equipment on ordinary surface local stations only"} :
                !safe_ids ? std::string{"This station's equipment IDs exceed the inspector's supported range"} :
                !station_module_preview.message.empty() ? station_module_preview.message :
                std::string{"Prototype prices; elevator sets are static presentation, not simulated passenger transport"};
            const auto code = !available ? std::string{} : !supported ? std::string{"UnsupportedStation"} :
                !safe_ids ? std::string{"IdExhausted"} : station_module_preview.reason_code;
            snapshot << ",\"stationModules\":{\"available\":" << (available ? "true" : "false")
                << ",\"id\":" << (available ? selection.id : 0U)
                << ",\"active\":" << (active ? "true" : "false")
                << ",\"operation\":\"" << (station_module_preview.request.operation ==
                    app::StationModuleOperation::Remove ? "remove" : "place") << "\""
                << ",\"kind\":" << static_cast<unsigned>(station_module_preview.request.kind)
                << ",\"slotId\":" << station_module_preview.request.slot_id
                << ",\"moduleId\":" << (safe_ids ? station_module_preview.request.module_id : 0U)
                << ",\"valid\":" << (active && safe_ids && station_module_preview.valid ? "true" : "false")
                << ",\"reason\":\"" << json_escape(reason) << "\""
                << ",\"reasonCode\":\"" << json_escape(code) << "\""
                << ",\"cost\":" << station_module_preview.cost
                << ",\"previewRevision\":" << station_module_revision
                << ",\"anarchy\":" << (construction_anarchy ? "true" : "false")
                << ",\"overlapWarning\":\"" << (active && station_module_preview.overlap_waived ?
                    "Existing objects remain in place; collision-free access is not guaranteed" : "") << "\""
                << ",\"canRemove\":" << (safe_ids ? "true" : "false")
                << ",\"slots\":[";
            bool first = true;
            if (safe_ids) for (const auto& slot : rail::rail_station_module_slots(*station)) {
                if (!first) snapshot << ',';
                first = false;
                const auto module = std::find_if(station->modules.begin(), station->modules.end(),
                    [&](const auto& value) { return value.slot_id == slot.id; });
                snapshot << "{\"id\":" << slot.id << ",\"kind\":" << static_cast<unsigned>(slot.kind)
                    << ",\"occupied\":" << (module != station->modules.end() ? "true" : "false")
                    << ",\"cost\":" << station_module_cost(slot.kind);
                if (module != station->modules.end()) snapshot << ",\"moduleId\":" << module->id;
                snapshot << '}';
            }
            snapshot << "],\"installed\":[";
            first = true;
            if (safe_ids) for (const auto& module : station->modules) {
                if (!first) snapshot << ',';
                first = false;
                snapshot << "{\"id\":" << module.id << ",\"kind\":" << static_cast<unsigned>(module.kind)
                    << ",\"slotId\":" << module.slot_id << '}';
            }
            snapshot << "]}";
        };
        const auto refresh_history_buildings = [&] {
            parcel_visual_pages = graphics::project_parcel_buildings(parcel_buildings,
                building_projection.assets(), utility_tick, nullptr, &terrain_heightfield);
            parcel_projection_cache_valid = false;
            (void)rebuild_authored_buildings();
            append_visual_scene_building();
            building_upload_required = true;
            (void)utility_loop.update(utility_tick, true);
            (void)power_loop.update(utility_tick, true);
        };
        // Regional edits replay their own structural delta. Restoring the
        // entire world snapshot here would rewind unrelated buildings, road
        // edits, service settings, and simulation-time passenger totals.
        const auto replay_regional_transport_history = [&](InfrastructureHistoryRecord& record, bool redo) {
            auto& from_slot = redo ? record.before.regional_transport : record.after.regional_transport;
            auto& target_slot = redo ? record.after.regional_transport : record.before.regional_transport;
            const auto reject = [&](std::string_view message) {
                notification_feed.push(message, ui::NotificationSeverity::Warning, utility_tick);
                return false;
            };
            if (!from_slot || !target_slot) return reject("交通施設の履歴が無効です");
            const auto& from = *from_slot;
            const auto& target = *target_slot;
            auto remembered = from;
            auto next = regional_transport.state();
            const auto find_id = [](auto& values, std::uint64_t id) {
                return std::find_if(values.begin(), values.end(),
                    [id](const auto& value) { return value.id == id; });
            };
            for (const auto& facility : from.facilities) {
                if (find_id(target.facilities, facility.id) != target.facilities.end()) continue;
                const auto current = find_id(next.facilities, facility.id);
                if (current == next.facilities.end()) return reject("交通施設の状態が変わりました");
                // Preserve later renames and the exact live facility when a
                // subsequently redone placement is removed by Undo.
                *find_id(remembered.facilities, facility.id) = *current;
                next.facilities.erase(current);
            }
            for (const auto& facility : target.facilities) {
                if (find_id(from.facilities, facility.id) != from.facilities.end()) continue;
                if (find_id(next.facilities, facility.id) != next.facilities.end())
                    return reject("交通施設の状態が変わりました");
                std::string reason;
                if (!regional_history_site_available || !regional_history_site_available(facility, reason))
                    return reject(reason.empty() ? "交通施設の敷地は使用中です" : reason);
                next.facilities.push_back(facility);
            }
            for (const auto& line : from.lines) {
                const auto target_line = find_id(target.lines, line.id);
                const auto current = find_id(next.lines, line.id);
                if (target_line == target.lines.end()) {
                    if (current == next.lines.end()) return reject("バス路線の状態が変わりました");
                    *find_id(remembered.lines, line.id) = *current;
                    next.lines.erase(current);
                } else if (line.stops != target_line->stops) {
                    if (current == next.lines.end() || current->stops != line.stops)
                        return reject("バス路線の停留所が変更されています");
                    current->stops = target_line->stops;
                }
            }
            for (const auto& line : target.lines) {
                if (find_id(from.lines, line.id) != from.lines.end()) continue;
                if (find_id(next.lines, line.id) != next.lines.end())
                    return reject("バス路線の状態が変わりました");
                next.lines.push_back(line);
            }
            next.next_id = std::max({next.next_id, from.next_id, target.next_id});
            std::string validation_error;
            if (!transport::valid_regional_transport_state(next, &validation_error))
                return reject("交通施設・路線の接続が変わりました");
            auto next_finance = visual_finance;
            const auto& finance_from = redo ? record.before.finance : record.after.finance;
            const auto& finance_target = redo ? record.after.finance : record.before.finance;
            if (!next_finance.replay_edit_cash(finance_from, finance_target,
                    redo ? "Redo regional transport" : "Undo regional transport"))
                return reject("交通施設をやり直すための資金が足りません");
            if (!regional_transport.restore(next, &validation_error))
                return reject("交通施設・路線の復元に失敗しました");
            visual_finance = std::move(next_finance);
            from_slot = std::move(remembered);
            regional_facility_footprints.invalidate();
            regional_transport_refresh_tick = UINT64_MAX;
            regional_transport_static_revision = UINT64_MAX;
            regional_transport_visual_revision = UINT64_MAX;
            std::erase_if(pending_bus_stops, [&](const auto id) {
                const auto* stop = regional_transport.facility(id);
                return !stop || stop->kind != transport::RegionalTransportKind::BusStop;
            });
            if (regional_transport_selected != 0U &&
                !regional_transport.facility(regional_transport_selected) &&
                find_id(regional_transport.state().lines, regional_transport_selected) ==
                    regional_transport.state().lines.end() &&
                find_id(regional_transport.state().connections, regional_transport_selected) ==
                    regional_transport.state().connections.end()) regional_transport_selected = 0U;
            invalidate_visible_zoning_grid();
            (void)refresh_zoned_parcels(ParcelRefresh::ZoningEdit);
            upgrade_cache_key.clear();
            preview_upload_required = true;
            regional_transport_status = redo ? "交通施設・路線をやり直しました" :
                "交通施設・路線の操作を元に戻しました";
            return true;
        };
        const auto replay_station_extension_history = [&](const InfrastructureHistoryRecord& record, bool redo) {
            const auto& extension = *record.station_extension;
            const auto& from = redo ? record.before : record.after;
            const auto& target = redo ? record.after : record.before;
            const auto* authored = rail_vertical_slice.train_vehicle_runtime();
            const auto reason = app::station_extension_history_block_reason(rail_network, extension.station,
                redo ? extension.before_rail_hash : extension.after_rail_hash,
                station_history_zoning_signature() == (redo ? extension.before_zoning_hash : extension.after_zoning_hash),
                generic_rail_vehicle_runtime.states(),
                authored ? authored->states() : std::span<const rail::RailVehicleState>{});
            const auto reject = [&](std::string_view message) {
                notification_feed.push(message, ui::NotificationSeverity::Warning, utility_tick);
                return false;
            };
            if (!reason.empty()) return reject(reason);
            if (redo) {
                const auto obstacles = placement_obstacles(extension.station);
                const auto checked = app::preview_station_extension(rail_network, extension.station,
                    extension.cars, terrain_heightfield, road_source, obstacles,
                    generic_rail_vehicle_runtime.states(),
                    authored ? authored->states() : std::span<const rail::RailVehicleState>{},
                    extension.cost, visual_finance.available_construction_cash(), &water_geography, extension.anarchy);
                if (!checked.placement.valid) return reject(checked.message);
            }
            // Stage every restorable subsystem before mutating anything. This
            // path deliberately does not replay roads, terrain, utility/civic
            // state or building snapshots for a station-only transaction.
            auto next_finance = visual_finance;
            if (!next_finance.replay_edit_cash(from.finance, target.finance,
                    redo ? "Redo station extension" : "Undo station extension"))
                return reject("Insufficient funds to redo station extension");
            auto next_rail = rail_network;
            auto next_zoning = zoning;
            std::string error;
            if (!next_rail.restore_persistent_state(*target.rail, &error) ||
                !next_zoning.restore_persistent_state(target.zoning, &error))
                return reject("Station history is no longer valid");
            const auto previous_zoning = zoning.capture_persistent_state();
            if (!zoning.restore_persistent_state(target.zoning, &error)) {
                std::string rollback_error;
                if (!zoning.restore_persistent_state(previous_zoning, &rollback_error))
                    throw std::runtime_error("Station zoning history rollback failed: " + rollback_error);
                return reject("Station zoning history could not be restored");
            }
            rail_network = std::move(next_rail);
            visual_finance = std::move(next_finance);
            invalidate_visible_zoning_grid();
            refresh_zoned_parcels();
            ++rail_visual_invalidation;
            upgrade_cache_key.clear();
            runtime_completed_capacity.reset();
            cancel_station_module();
            cancel_station_extension();
            station_information_cache.invalidate();
            return true;
        };
        const auto undo_infrastructure = [&] {
            if (std::any_of(disasters.events().begin(), disasters.events().end(), [](const auto& event) {
                    return event.kind == simulation::DisasterKind::NuclearMeltdown; })) return false;
            if (infrastructure_undo.empty()) return false;
            if (infrastructure_undo.back().regional_edit) {
                if (!replay_regional_transport_history(infrastructure_undo.back(), false)) return false;
                infrastructure_redo.push_back(std::move(infrastructure_undo.back()));
                infrastructure_undo.pop_back();
                return true;
            }
            if (infrastructure_undo.back().station_module) {
                if (!replay_station_module_history(infrastructure_undo.back(), false)) return false;
                infrastructure_redo.push_back(std::move(infrastructure_undo.back()));
                infrastructure_undo.pop_back();
                return true;
            }
            if (infrastructure_undo.back().station_extension) {
                if (!replay_station_extension_history(infrastructure_undo.back(), false)) return false;
                infrastructure_redo.push_back(std::move(infrastructure_undo.back()));
                infrastructure_undo.pop_back();
                return true;
            }
            auto replayed_finance = visual_finance;
            if (!replayed_finance.replay_edit_cash(infrastructure_undo.back().after.finance,
                    infrastructure_undo.back().before.finance, "Undo construction")) return false;
            const auto finance_state = replayed_finance.capture_persistent_state();
            const auto finance_before_undo = visual_finance.capture_persistent_state();
            auto record = std::move(infrastructure_undo.back());
            infrastructure_undo.pop_back();
            if (!restore_infrastructure_history(record.before, &finance_state)) {
                infrastructure_undo.push_back(std::move(record));
                return false;
            }
            if (!record.demolished_buildings.empty()) {
                std::vector<building::BuildingReference> revived;
                for (const auto& demolished : record.demolished_buildings) {
                    if (!parcel_buildings.restore_demolished(demolished)) break;
                    revived.push_back({demolished.building.id, demolished.building.generation});
                }
                if (revived.size() != record.demolished_buildings.size()) {
                    for (const auto reference : revived) (void)parcel_buildings.demolish(reference);
                    (void)restore_infrastructure_history(record.after, &finance_before_undo);
                    infrastructure_undo.push_back(std::move(record));
                    notification_feed.push("The demolished building's lot is in use; it cannot be restored",
                        ui::NotificationSeverity::Warning, utility_tick);
                    return false;
                }
                refresh_history_buildings();
            }
            infrastructure_redo.push_back(std::move(record));
            return true;
        };
        const auto redo_infrastructure = [&] {
            if (std::any_of(disasters.events().begin(), disasters.events().end(), [](const auto& event) {
                    return event.kind == simulation::DisasterKind::NuclearMeltdown; })) return false;
            if (infrastructure_redo.empty()) return false;
            if (infrastructure_redo.back().regional_edit) {
                if (!replay_regional_transport_history(infrastructure_redo.back(), true)) return false;
                infrastructure_undo.push_back(std::move(infrastructure_redo.back()));
                infrastructure_redo.pop_back();
                return true;
            }
            if (infrastructure_redo.back().station_module) {
                if (!replay_station_module_history(infrastructure_redo.back(), true)) return false;
                infrastructure_undo.push_back(std::move(infrastructure_redo.back()));
                infrastructure_redo.pop_back();
                return true;
            }
            if (infrastructure_redo.back().station_extension) {
                if (!replay_station_extension_history(infrastructure_redo.back(), true)) return false;
                infrastructure_undo.push_back(std::move(infrastructure_redo.back()));
                infrastructure_redo.pop_back();
                return true;
            }
            auto replayed_finance = visual_finance;
            if (!replayed_finance.replay_edit_cash(infrastructure_redo.back().before.finance,
                    infrastructure_redo.back().after.finance, "Redo construction")) return false;
            const auto finance_state = replayed_finance.capture_persistent_state();
            auto record = std::move(infrastructure_redo.back());
            infrastructure_redo.pop_back();
            if (!restore_infrastructure_history(record.after, &finance_state)) {
                infrastructure_redo.push_back(std::move(record));
                return false;
            }
            for (const auto& demolished : record.demolished_buildings)
                (void)parcel_buildings.demolish({demolished.building.id, demolished.building.generation});
            if (!record.demolished_buildings.empty()) refresh_history_buildings();
            infrastructure_undo.push_back(std::move(record));
            return true;
        };
        const auto append_road_builder_snapshot = [&](std::ostringstream& snapshot) {
            const auto element_type_name = [](corridor::CorridorElementType type) -> std::string_view {
                switch (type) {
                case corridor::CorridorElementType::VehicleLane: return "VehicleLane";
                case corridor::CorridorElementType::Sidewalk: return "Sidewalk";
                case corridor::CorridorElementType::Median: return "Median";
                case corridor::CorridorElementType::Shoulder: return "Shoulder";
                default: return "Unsupported";
                }
            };
            const auto direction_name = [](corridor::CorridorDirection direction) -> std::string_view {
                switch (direction) {
                case corridor::CorridorDirection::Forward: return "Forward";
                case corridor::CorridorDirection::Backward: return "Backward";
                case corridor::CorridorDirection::Bidirectional: return "Bidirectional";
                default: return "None";
                }
            };
            std::map<corridor::CorridorAssetId, const corridor::CorridorDefinition*> latest_assets;
            for (const auto& definition : corridor_runtime.registry().definitions()) {
                if (!corridor::is_user_corridor_asset(definition.asset_id)) continue;
                const auto found = latest_assets.find(definition.asset_id);
                if (found == latest_assets.end() || found->second->revision < definition.revision)
                    latest_assets[definition.asset_id] = &definition;
            }
            snapshot << ",\"roadBuilder\":{\"open\":" << (road_builder_editor.open() ? "true" : "false")
                << ",\"changeRevision\":" << road_builder_editor.change_revision()
                << ",\"dirty\":" << (road_builder_editor.dirty() ? "true" : "false")
                << ",\"activeAsset\":\"" << (active_custom_road ? corridor_asset_key(*active_custom_road) : "")
                << "\",\"assets\":[";
            bool first_asset = true;
            for (const auto& [asset_id, definition] : latest_assets) {
                (void)asset_id;
                // The registry already compiled this exact asset revision when it
                // was added. Reuse that result instead of rebuilding its geometry
                // for every UI snapshot; retain the original fallback if absent.
                const auto* runtime = corridor_runtime.registry().find_runtime(
                    definition->asset_id, definition->revision);
                const auto fallback = runtime == nullptr ?
                    std::optional{corridor::compile_corridor_definition(*definition)} : std::nullopt;
                if (!first_asset) snapshot << ',';
                first_asset = false;
                snapshot << "{\"key\":\"" << corridor_asset_key({definition->asset_id, definition->revision})
                    << "\",\"name\":\"" << json_escape(definition->name)
                    << "\",\"revision\":" << definition->revision
                    << ",\"width\":" << (runtime != nullptr ? runtime->total_width :
                        fallback->success() ? fallback->runtime.total_width : 0.0) << '}';
            }
            snapshot << "],\"draft\":";
            const auto* draft = road_builder_editor.draft();
            if (draft == nullptr) {
                snapshot << "null}";
                return;
            }
            const auto compiled = road_builder_editor.compile_preview();
            double width = 0.0;
            for (const auto& element : draft->elements) width += element.width;
            snapshot << "{\"name\":\"" << json_escape(draft->name)
                << "\",\"assetKey\":\"" << (draft->asset_id.valid() ?
                    corridor_asset_key({draft->asset_id, draft->revision}) : "")
                << "\",\"revision\":" << draft->revision
                << ",\"selectedElement\":" << road_builder_editor.selected_element_id()
                << ",\"valid\":" << (compiled.success() ? "true" : "false")
                << ",\"validation\":\"" << json_escape(compiled.error)
                << "\",\"totalWidth\":" << width << ",\"elements\":[";
            bool first_element = true;
            for (const auto& element : draft->elements) {
                if (!first_element) snapshot << ',';
                first_element = false;
                snapshot << "{\"id\":" << element.id
                    << ",\"type\":\"" << element_type_name(element.type) << '"'
                    << ",\"width\":" << element.width
                    << ",\"direction\":\"" << direction_name(element.direction) << '"'
                    << ",\"modes\":" << element.allowed_modes
                    << ",\"speed\":" << element.maximum_speed_kmh
                    << ",\"capacity\":" << element.capacity
                    << ",\"access\":" << (element.supports_building_access ? "true" : "false")
                    << ",\"zoning\":" << (element.supports_zoning ? "true" : "false")
                    << ",\"selected\":" << (element.id == road_builder_editor.selected_element_id() ? "true" : "false") << '}';
            }
            snapshot << "]}}";
        };
        const auto append_asset_builder_snapshot = [&](std::ostringstream& snapshot) {
            std::uint64_t instance_count = 0;
            for (const auto& object : asset_builder.draft.objects) {
                std::uint64_t count = 1;
                for (const auto axis_count : object.array_count) count *= axis_count;
                instance_count += count * (assets::is_building_component(object.kind) ?
                    assets::building_component_parts(object).count : 1U);
            }
            snapshot << ",\"assetBuilder\":{\"open\":" << (asset_builder.open ? "true" : "false")
                << ",\"assetId\":\"" << (asset_builder.draft.id == assets::AssetUuid{} ? "" : assets::to_string(asset_builder.draft.id))
                << "\",\"selectedAssetKey\":\"" << (asset_builder.selected ? asset_key(*asset_builder.selected) : "")
                << "\",\"selectedObject\":" << asset_builder.selected_object
                << ",\"selectedAppearance\":" << asset_builder.selected_appearance
                << ",\"selectedAppearanceSlot\":" << asset_builder.selected_appearance_slot
                << ",\"projects\":[";
            bool first = true;
            for (const auto& project : asset_builder.projects) {
                if (!first) snapshot << ',';
                first = false;
                snapshot << "{\"id\":\"" << assets::to_string(project.id)
                    << "\",\"name\":\"" << json_escape(project.name)
                    << "\",\"type\":" << static_cast<unsigned>(project.asset_type) << '}';
            }
            snapshot << "],\"assets\":[";
            first = true;
            for (const auto& ref : published_asset_catalog.revisions()) {
                const auto* document = published_asset_catalog.resolve(ref);
                if (document == nullptr) continue;
                if (!first) snapshot << ',';
                first = false;
                snapshot << "{\"key\":\"" << asset_key(ref) << "\",\"id\":\"" << assets::to_string(ref.id)
                    << "\",\"name\":\"" << json_escape(document->name) << "\",\"revision\":" << ref.revision << '}';
            }
            snapshot << "],\"document\":{\"name\":\"" << json_escape(asset_builder.draft.name)
                << "\",\"meshPath\":\"" << json_escape(asset_builder.draft.mesh_path)
                << "\",\"assetType\":" << static_cast<unsigned>(asset_builder.draft.asset_type)
                << ",\"positionX\":" << asset_builder.position_x << ",\"positionZ\":" << asset_builder.position_z
                << ",\"size\":" << asset_builder.draft.transform.size
                << ",\"groundOffset\":" << asset_builder.draft.transform.ground_offset
                << ",\"orientation\":" << asset_builder.draft.transform.orientation_degrees
                << ",\"materials\":[";
            for (std::size_t index = 0; index < asset_builder.draft.materials.size(); ++index) {
                const auto& material = asset_builder.draft.materials[index];
                if (index != 0U) snapshot << ',';
                snapshot << "{\"name\":\"" << json_escape(material.name)
                    << "\",\"texture\":\"" << json_escape(material.texture)
                    << "\",\"reflectivity\":" << material.reflectivity
                    << ",\"roughness\":" << material.roughness
                    << ",\"emission\":" << material.emission
                    << ",\"color\":[" << material.base_color[0] << ',' << material.base_color[1]
                    << ',' << material.base_color[2] << ',' << material.base_color[3]
                    << "],\"textureScale\":" << material.texture_scale_m
                    << ",\"alphaMode\":" << static_cast<unsigned>(material.alpha_mode)
                    << ",\"alphaCutoff\":" << material.alpha_cutoff
                    << ",\"doubleSided\":" << (material.double_sided ? "true" : "false") << '}';
            }
            snapshot << "],\"appearances\":[";
            for (std::size_t appearance_index = 0;
                appearance_index < asset_builder.draft.appearances.size(); ++appearance_index) {
                const auto& appearance = asset_builder.draft.appearances[appearance_index];
                if (appearance_index != 0U) snapshot << ',';
                snapshot << "{\"id\":\"" << json_escape(appearance.id)
                    << "\",\"name\":\"" << json_escape(appearance.name)
                    << "\",\"weight\":" << appearance.weight << ",\"overrides\":[";
                for (std::size_t override_index = 0; override_index < appearance.overrides.size(); ++override_index) {
                    const auto& entry = appearance.overrides[override_index];
                    const auto& material = entry.material;
                    if (override_index != 0U) snapshot << ',';
                    snapshot << "{\"slot\":" << entry.slot
                        << ",\"texture\":\"" << json_escape(material.texture)
                        << "\",\"reflectivity\":" << material.reflectivity
                        << ",\"roughness\":" << material.roughness
                        << ",\"emission\":" << material.emission
                        << ",\"textureScale\":" << material.texture_scale_m
                        << ",\"alphaMode\":" << static_cast<unsigned>(material.alpha_mode)
                        << ",\"alphaCutoff\":" << material.alpha_cutoff
                        << ",\"doubleSided\":" << (material.double_sided ? "true" : "false")
                        << ",\"color\":[" << material.base_color[0] << ','
                        << material.base_color[1] << ',' << material.base_color[2] << ','
                        << material.base_color[3] << "]}";
                }
                snapshot << "]}";
            }
            snapshot << "],\"objects\":[";
            for (std::size_t index = 0; index < asset_builder.draft.objects.size(); ++index) {
                const auto& object = asset_builder.draft.objects[index];
                if (index != 0U) snapshot << ',';
                snapshot << "{\"id\":" << object.id << ",\"name\":\"" << json_escape(object.name)
                    << "\",\"kind\":" << static_cast<unsigned>(object.kind)
                    << ",\"position\":[" << object.position[0] << ',' << object.position[1] << ',' << object.position[2]
                    << "],\"rotation\":[" << object.rotation_degrees[0] << ',' << object.rotation_degrees[1] << ',' << object.rotation_degrees[2]
                    << "],\"dimensions\":[" << object.dimensions[0] << ',' << object.dimensions[1] << ',' << object.dimensions[2]
                    << "],\"faceMaterials\":[" << object.face_materials[0] << ',' << object.face_materials[1] << ','
                    << object.face_materials[2] << ',' << object.face_materials[3] << ',' << object.face_materials[4] << ',' << object.face_materials[5]
                    << "],\"arrayCount\":[" << object.array_count[0] << ',' << object.array_count[1] << ',' << object.array_count[2]
                    << "],\"arraySpacing\":[" << object.array_spacing[0] << ',' << object.array_spacing[1] << ',' << object.array_spacing[2]
                    << "],\"segments\":" << object.segments << '}';
            }
            snapshot << "]},\"metrics\":{\"objects\":" << asset_builder.draft.objects.size()
                << ",\"instances\":" << instance_count
                << ",\"materials\":" << asset_builder.draft.materials.size()
                << ",\"vertices\":" << asset_builder.preview_mesh.vertices.size()
                << ",\"triangles\":" << asset_builder.preview_mesh.indices.size() / 3U
                << "},\"dirty\":false,\"validationError\":\"" << json_escape(asset_builder.error)
                << "\",\"status\":\"" << json_escape(asset_builder.status)
                << "\",\"runtimeReady\":" << (asset_builder.selected ? "true" : "false")
                << ",\"railPresets\":{\"stationVisible\":"
                << (rail_vertical_slice.station_visible() ? "true" : "false")
                << ",\"trainVisible\":" << (rail_vertical_slice.train_visible() ? "true" : "false")
                << ",\"trainLoaded\":" << (rail_vertical_slice.train_loaded() ? "true" : "false")
                << ",\"trainOperating\":" << (rail_vertical_slice.train_operating() ? "true" : "false")
                << ",\"status\":\"" << json_escape(rail_vertical_slice.status()) << "\"}}";
        };
        const auto disaster_repair_costs = [&] {
            std::array<double, 4> costs{}; // roads, rail dispatch, power, rubble
            for (const auto& closure : disasters.closed_roads()) {
                const auto* road = road_source.find_segment(closure.id);
                if (!road) continue;
                double length = transport::polyline_length(road->geometry);
                if (length <= 0) {
                    const auto* from = road_source.find_node(road->from_node);
                    const auto* to = road_source.find_node(road->to_node);
                    if (from && to) length = std::hypot(from->position.x - to->position.x, from->position.y - to->position.y);
                }
                costs[0] += 0.25 * corridor::road_construction_cost(length,
                    visual_finance.config().capital_cost_per_road_reference_length);
            }
            for (const auto& generator : power_network.generators()) {
                const bool outage = std::any_of(disasters.disabled_generators().begin(),
                    disasters.disabled_generators().end(), [&](const auto& item) { return item.id == generator.id; });
                if (disasters.power_repair_blocked(generator.id) ||
                    (!outage && generator.condition >= 1.0 && !generator.failed)) continue;
                const auto spec = utility_facility_gameplay_spec(generator.type == power::PowerGeneratorType::Nuclear ?
                    ui::UtilityFacilityKind::NuclearPowerPlant : ui::UtilityFacilityKind::OilPowerPlant);
                costs[2] += generator.capacity / spec.capacity * spec.construction_cost *
                    std::max(outage ? 0.25 : 0.0, 1.0 - generator.condition);
            }
            for (const auto ref : disasters.rubble())
                if (const auto* body = std::as_const(parcel_buildings).find(ref))
                    costs[3] += std::max(1.0, body->construction_cost * 0.05);
            for (auto& cost : costs) cost = scaled_construction_cost(cost);
            return costs;
        };
        const auto paint_new_road_auto_zones = [&](std::span<const transport::RoadSegmentId> segments) {
            for (const auto id : segments) {
                const auto* segment = road_source.find_segment(id);
                if (!segment) continue;
                const auto* from = road_source.find_node(segment->from_node);
                const auto* to = road_source.find_node(segment->to_node);
                if (from && to) {
                    const auto points = transport::segment_centerline(*segment, from->position, to->position);
                    for (std::size_t n = 1; n < points.size(); ++n)
                        (void)visual_land_value.complete_segment(land_use::InfrastructurePlanKind::Road,
                            points[n-1].x, points[n-1].y, points[n].x, points[n].y, utility_tick);
                }
            }
            if (!auto_zone_new_roads || segments.empty()) return;
            transport::RoadNetworkSource new_roads;
            for (const auto id : segments) {
                const auto* segment = road_source.find_segment(id);
                if (!segment) continue;
                for (const auto node_id : {segment->from_node, segment->to_node}) {
                    if (new_roads.find_node(node_id)) continue;
                    const auto* source = road_source.find_node(node_id);
                    if (source) (void)new_roads.add_node({source->id, source->position, {}});
                }
                (void)new_roads.add_segment(*segment);
            }
            land_use::RoadsideZoningGridConfig config{};
            config.frontage_depth = zoning_frontage_depth;
            config.maximum_cells = std::numeric_limits<std::size_t>::max();
            auto cells = land_use::build_complete_roadside_zoning_grid(new_roads, config);
            auto exclusions = zoning_exclusion_footprints();
            // Existing player zoning is authoritative, including explicit clear /
            // no-development designations. Auto paint only fills new free land.
            for (const auto& designation : zoning.designations()) exclusions.push_back(designation.area);
            const auto road_exclusions = land_use::build_zoning_road_exclusions(road_source);
            exclusions.insert(exclusions.end(), road_exclusions.begin(), road_exclusions.end());
            cells = land_use::exclude_zoning_footprints(cells, exclusions);
            const auto ids = zoning.paint_rectangles(cells, land_use::ZoningDesignationType::Auto, zoning_density);
            for (const auto id : ids) (void)zoning.set_auto_allowed_mask(id, auto_zoning_mask);
        };
        const auto industrial_unlock_message = [&] {
            const double multiplier = game_session.difficulty_config().milestone_multiplier;
            return std::format("\u5de5\u696d\u30be\u30fc\u30f3\u306f\u6700\u521d\u306e\u30de\u30a4\u30eb\u30b9\u30c8\u30fc\u30f3\u9054\u6210\u3067\u89e3\u7981: \u4eba\u53e3 {:.0f} \u4eba \u307e\u305f\u306f \u958b\u767a\u6e08\u307f\u5e8a\u9762\u7a4d {:.0f} m2",
                std::ceil(1'000.0 * multiplier), std::ceil(500.0 * multiplier));
        };
