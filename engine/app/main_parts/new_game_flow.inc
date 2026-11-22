        const auto reset_world_for_new_game = [&] {
            regional_transport.reset();
            regional_facility_footprints.invalidate();
            regional_transport_tool = -1;
            pending_bus_stops.clear();
            regional_transport_selected = 0;
            regional_transport_status.clear();
            regional_transport_rotation = 0.0;
            regional_transport_effective_rotation = 0.0;
            regional_transport_rotation_manual = false;
            regional_transport_snapped_preview.reset();
            regional_transport_refresh_tick = UINT64_MAX;
            regional_transport_refresh_revision = 0;
            regional_transport_refresh_roads = 0;
            regional_transport_terrain_revision = UINT64_MAX;
            regional_transport_rail_hash = UINT64_MAX;
            regional_bus_shares.clear();
            regional_transport_visual_tick = UINT64_MAX;
            regional_transport_visual_revision = 0;
            regional_transport_visuals = {};
            regional_vehicle_pick_index.clear();
            regional_transport_visual_center = {1e30, 1e30};
            regional_transport_preview_cursor = {1e30, 1e30, 1e30, 1e30};
            regional_transport_static_revision = UINT64_MAX;
            regional_transport_static_terrain_hash = UINT64_MAX;
            regional_transport_vehicle_terrain_hash = UINT64_MAX;
            regional_transport_vehicle_road_stamp = UINT64_MAX;
            regional_transport_vehicle_rail_hash = UINT64_MAX;
            regional_transport_visual_time = {};
            renderer.set_regional_transport_static_mesh({});
            renderer.set_regional_transport_vehicle_mesh({});
            renderer.set_rail_train_mesh(graphics::RoadRenderMesh{});
            cancel_station_module();
            cancel_station_extension();
            station_information_cache.invalidate();
            station_pedestrians.reset();
            storefront_pedestrians.reset();
            notification_feed = ui::NotificationFeed{};
            disasters = simulation::DisasterSystem{};
            disaster_presentation.reset();
            renderer.set_building_debris_mesh({});
            if (geographic_standard_world)
                standard_zoning_config.chunk_world_size =
                    terrain_config.fixture == terrain::TerrainFixture::JapanFull ?
                        national_district_size : standard_district_size;
            reset_construction_updates();
            routing_compiler.invalidate();
            ++routing_compile_generation;
            routing_compile_pending = false;
            routing_debounce = {};
            assignment_delay_frames = 0;
            regional_city_access_enabled=false;
            regional_access_mapping={};
            regional_access_revision=std::numeric_limits<std::uint64_t>::max();
            // New Game must start from a blank, playable map.  The renderer's
            // initial fixture is intentionally populated for the first frame,
            // so every simulation subsystem needs an explicit empty snapshot.
            auto world_config = utility_world.config();
            world_config.population = 0U;
            world_config.seed = terrain_config.seed;
            if (geographic_standard_world)
                world_config.chunk_count = standard_district_side * standard_district_side;
            utility_world = make_utility_world(world_config);

            // Product New Game is blank. The fixed renderer benchmark keeps
            // its authored road fixture so CLOSE/BLOCK captures exercise the
            // real Segment/Junction path instead of stale pre-reset GPU pages.
            road_source = visual_scene == L"road-earthwork" ?
                make_road_earthwork_showcase_fixture() :
                visual_scene == L"chiba-earthwork" ? app::make_chiba_road_fixture(terrain_heightfield).roads :
                render_benchmark ? make_camera_world_surface_fixture(fixed_road_density) :
                    transport::RoadNetworkSource{};
            if (visual_scene == L"road-earthwork") {
                apply_road_earthwork_showcase_terrain(terrain_heightfield);
                camera.center_x = 0.0;
                camera.center_y = 0.0;
            }
            invalidate_visible_zoning_grid();
            routing = transport::RoadNetwork{};
            visual_civic.set_road_network_snapshot(routing);
            std::string corridor_error;
            if (!corridor_runtime.synchronize(road_source, &corridor_error))
                core::log_format(core::LogLevel::Error, "New Game corridor reset failed: {}", corridor_error);
            road_cache.set_corridor_bindings(corridor_runtime.bindings());
            active_custom_road.reset();
            road_builder_editor.close();
            water_network = water::WaterNetwork{};
            sewage_network = water::SewageNetwork{};
            power_network = power::PowerNetwork{};
            for (const auto& chunk : utility_world.chunks()) {
                const auto node = water::chunk_utility_node_id(chunk.coord());
                const auto position = utilities::chunk_utility_node_world_position(
                    chunk.coord(), zoning.config().chunk_world_size);
                water_network.add_node({node, position.x, position.z});
                sewage_network.add_node({node, position.x, position.z});
                power_network.add_node({node, position.x, position.z});
            }
            next_utility_node_id = utilities::first_unused_shared_utility_node_id(
                water_network, sewage_network, power_network, 1U)
                .value_or(std::numeric_limits<std::uint64_t>::max());
            next_utility_record_id = 1U;
            next_utility_pipe_id = 1U;
            pending_utility_node = 0U;
            pending_utility_segment = 0U;
            pending_utility_start.reset();
            utility_placements.clear();
            utility_network_segments.clear();
            utility_facility_placements.clear();
            solid_waste = {};
            utility_facility_mode.reset();
            utility_facility_preview = {};
            construction_anarchy = false;
            placed_props.clear(); props_dirty = true;
            placed_areas.clear(); next_area_id = 1U; ++area_revision; area_tool = {};
            asset_builder.placements.clear(); asset_builder.placed_mesh = {};
            utility_coverage_cache_invalidated = true;
            history_road_snapshot.clear();
            history_terrain_snapshot.clear();
            road_distribution = {}; road_distribution.enabled = !playable_city_fixture;
            road_distribution.import_enabled = !playable_city_fixture && game_start.external_connection_access;
            road_distribution_layout.rebuild(road_source);
            civic_placement_rotation = 0.0;
            utility_facility_rotation = 0.0;
            rail_placement_rotation = 0.0;
            // A blank city no longer receives invisible production facilities.
            // Players build the power, water and sewage capacity represented by
            // the construction UI; the pre-created chunk nodes are connection
            // points only and provide no service by themselves.

            const auto restore_empty = [](auto& target, const auto& source) {
                std::string error;
                if (!target.restore_persistent_state(source.capture_persistent_state(), &error))
                    core::log_format(core::LogLevel::Error, "New Game reset failed: {}", error);
            };
            city_systems = std::make_unique<app::CitySystemsRuntime>(utility_world.chunks().size());
            municipal_undo.clear();
            city_services_last_update = UINT64_MAX;
            economy::AggregateEconomy empty_economy(utility_world, visual_economy.config());
            restore_empty(visual_economy, empty_economy);
            land_use::ResidentialHousingSystem empty_housing(utility_world, visual_housing.config());
            restore_empty(visual_housing, empty_housing);
            land_use::ZoningSystem empty_zoning(utility_world,
                geographic_standard_world ? standard_zoning_config : zoning.config());
            restore_empty(zoning, empty_zoning);
            if (geographic_standard_world)
                visual_civic.set_chunk_world_size(standard_zoning_config.chunk_world_size);
            land_use::LandValueSystem empty_land_value(utility_world, visual_economy, visual_housing, visual_land_value.config());
            restore_empty(visual_land_value, empty_land_value);
            visual_land_value_inputs.assign(utility_world.chunks().size(), {});
            visual_land_value.set_external_inputs(visual_land_value_inputs);
            land_use::GeneralizedLandUseSystem empty_land_use(utility_world, visual_housing, visual_economy, visual_land_use.config());
            empty_land_use.set_zoning_system(&zoning);
            empty_land_use.set_land_value_system(&visual_land_value);
            restore_empty(visual_land_use, empty_land_use);
            visual_land_use.set_zoning_system(&zoning);
            visual_land_use.set_land_value_system(&visual_land_value);

            simulation::MigrationAttractivenessSystem empty_migration(utility_world.chunks().size(), visual_migration.config());
            restore_empty(visual_migration, empty_migration);
            visual_demography = simulation::PopulationDemographySystem(
                utility_world.chunks().size(), demography_config);
            visual_demography.reset(utility_tick, utility_world.total_population());
            demography_health.assign(utility_world.chunks().size(), 1.0);
            water::PopulationUtilityLoop empty_utility_loop(utility_world, water_network, sewage_network, utility_loop.config());
            restore_empty(utility_loop, empty_utility_loop);
            power::PopulationPowerLoop empty_power_loop(utility_world, power_network, nullptr, power_loop.config());
            (void)empty_power_loop.update(0U, true);
            restore_empty(power_loop, empty_power_loop);
            (void)utility_loop.update(0U, true);
            (void)power_loop.update(0U, true);
            transport::AggregateTransportDemand empty_transport(utility_world.chunks().size(), visual_transport.config());
            restore_empty(visual_transport, empty_transport);
            transport::AggregateGoodsFlow empty_goods(utility_world.chunks().size(), visual_goods.config());
            restore_empty(visual_goods, empty_goods);
            if (game_start.external_connection_access && !utility_world.chunks().empty() &&
                !terrain::terrain_generator_is_japanese_coast(terrain_config.generator_version)) {
                constexpr double starter_gateway_capacity = 5'000.0;
                visual_goods.add_gateway({1U, 0U, starter_gateway_capacity,
                    starter_gateway_capacity, starter_gateway_capacity,
                    starter_gateway_capacity, 1.0, 1.0, true});
            }
            civic::CivicServiceSystem empty_civic(utility_world, visual_economy, visual_housing, visual_land_use, visual_civic.config());
            restore_empty(visual_civic, empty_civic);
            civic::CivicOutcomeSystem empty_outcomes(utility_world, visual_civic, visual_economy, visual_outcomes.config());
            restore_empty(visual_outcomes, empty_outcomes);
            building::BuildingDevelopmentSystem empty_development(utility_world, visual_development.config());
            restore_empty(visual_development, empty_development);
            building::ParcelBuildingSystem empty_parcels(utility_world.chunks().size(), parcel_buildings.config());
            empty_parcels.set_growable_asset_catalog(&growable_building_catalog);
            restore_empty(parcel_buildings, empty_parcels);
            runtime_completed_capacity.reset();
            parcel_buildings.set_road_utility_access({}, road_distribution.enabled);
            configure_road_utility_demand(); parcel_buildings.set_road_utility_rates({});
            parcel_buildings.set_growable_asset_catalog(&growable_building_catalog);

            const auto next_starting_cash = playable_city_fixture ?
                game_start.starting_cash_override :
                game::GameSession::difficulty_config_for(
                    pending_game_difficulty).starting_cash;
            auto finance_config = finance_config_for_difficulty(
                pending_game_difficulty, next_starting_cash);
            if (pending_infinite_funds) finance_config.initial_cash = finance::MunicipalFinanceSystem::infinite_cash_level;
            finance::MunicipalFinanceSystem empty_finance(utility_world.chunks().size(), finance_config);
            restore_empty(visual_finance, empty_finance);
            rail::RailNetwork empty_rail;
            restore_empty(rail_network, empty_rail);
            train_selection.clear();
            generic_rail_vehicle_runtime.clear();
            train_announcement_scheduler.clear();
            // Parcel formation is rail-aware, so run it only after the prior
            // city's rail reservation has been cleared.
            refresh_zoned_parcels();
            // The fixed renderer samples only after it has entered a new
            // game. Restore its immutable rail fixture after the ordinary
            // blank-world reset so the measured interval includes the active
            // service and fixed-tick vehicle, never a stale pre-reset mesh.
            if (render_benchmark_rail_fixture) {
                std::string rail_fixture_error;
                if (!rail_network.restore_persistent_state(
                        render_benchmark_rail_fixture->persistent_state,
                        &rail_fixture_error)) {
                    throw std::runtime_error("fixed renderer rail fixture reset failed: " +
                        rail_fixture_error);
                }
            }
            rail_line_builder.clear();
            rail_line_validation = {};
            rail_line_message.clear();
            rail_line_error = false;
            (void)utility_loop.update(0U, true);
            (void)power_loop.update(0U, true);
            visual_housing_inputs.assign(utility_world.chunks().size(), {});
            visual_utility_demand_inputs.assign(utility_world.chunks().size(), {});
            visual_migration_inputs.assign(utility_world.chunks().size(), {});
            parcel_development_inputs.assign(utility_world.chunks().size(), {});
        };
        std::optional<std::filesystem::path> natural_new_world_test_output;
        // The presentation-gated native creation probe also covers coastal modes.
        std::optional<app::new_world::Request> presentation_new_world_test_request;
        [[maybe_unused]] const auto require_presentation_self_test = [](bool ok, std::string_view message) {
            if (!ok) {
                core::log_format(core::LogLevel::Error, "New world presentation self-test failed: {}", message);
                throw std::runtime_error(std::string(message));
            }
        };
        [[maybe_unused]] std::chrono::steady_clock::time_point natural_test_started{}, natural_test_setup_finished{};
        double natural_test_recipe_ms = 0.0;
        const auto start_new_game = [&] {
            // All reset systems and the new calendar share the same tick epoch.
            utility_tick = 0U;
            reset_async_terrain_generation();
            if (train_cab_view) camera = train_cab_return_camera;
            train_cab_view = false;
            train_cab_previous_pose.reset(); train_cab_identity.reset();
            train_cab_current_pose.reset();
            train_cab_previous_eye_pose.reset();
            train_cab_current_eye_pose.reset();
            train_cab_speed_kmh = 0.0;
            city_history.clear();
            solar_clock.hour = graphics::simulation_start_hour;
            (void)snow_cover.reset(0.0);
            weather_state = launch_weather_state;
            renderer.set_weather(weather_state);
            terrain_config = pending_terrain_config;
            game_rules.seed = terrain_config.seed;
            game_rules.city_id = playable_city_fixture ?
                std::format("fixture-{}-{:016x}", benchmark_city_population,
                    game_rules.seed) : new_game_city_id();
            renderer.set_terrain_material(terrain_config.fixture, terrain_config.seed,
                static_cast<float>(terrain_config.water_level), terrain_debug_mode, terrain_config.generator_version);
            const auto terrain_recipe_started = std::chrono::steady_clock::now();
            terrain_heightfield = terrain::TerrainHeightfield(terrain_config);
            terrain_brush_preview_cache.clear();
            road_preview_mesh_key.reset();
            road_preview_cache.clear();
            parallel_road_preview_cache.clear();
            if (natural_new_world_test_output)
                natural_test_recipe_ms = std::chrono::duration<double,std::milli>(
                    std::chrono::steady_clock::now()-terrain_recipe_started).count();
            if (visual_scene == L"chiba-earthwork") prepare_chiba_earthwork();
            if (const auto start = terrain_heightfield.suggested_start(); start.available) {
                camera.center_x = start.world_x;
                camera.center_y = start.world_z;
#ifndef METROPLEX_RENDER_BENCHMARK
                if (!render_benchmark && !playable_city_fixture) {
                    if (terrain_config.fixture == terrain::TerrainFixture::Japan) {
                        camera.center_x += 120.0;
                        camera.center_y -= 60.0;
                        camera.world_height = 320.0;
                        camera.yaw = 0.24;
                    } else if (terrain::terrain_generator_is_blueprint(
                            terrain_config.generator_version)) {
                        const auto river = terrain_heightfield.authored_river_centerline();
                        if (!river.empty()) {
                            const auto nearest = std::min_element(river.begin(), river.end(),
                                [&](const auto& a, const auto& b) {
                                    return std::hypot(a.world_x - start.world_x,
                                        a.world_z - start.world_z) <
                                        std::hypot(b.world_x - start.world_x,
                                            b.world_z - start.world_z);
                                });
                            camera.center_x += (nearest->world_x - start.world_x) * 0.45;
                            camera.center_y += (nearest->world_z - start.world_z) * 0.45;
                        }
                        camera.world_height = 980.0;
                    } else {
                        camera.world_height = std::max(camera.world_height, 520.0);
                    }
                    camera.distance = camera.world_height * 1.8;
                }
#endif
            }
            terrain_water_discard();
            reset_world_for_new_game();
            if (keyart_world) {
                const auto& pose = mv_path->keys.front().values;
                camera.center_x = pose[0]; camera.center_y = pose[1];
                camera.world_height = pose[2]; camera.pitch = pose[3]; camera.yaw = pose[4];
                camera.target_height = pose[5]; camera.vertical_fov = pose[6];
                camera.allow_horizon = true;
                app::keyart::prepare_terrain(terrain_heightfield);
                const auto layout = app::keyart::make_layout();
                road_source = layout.roads;
                app::keyart::bind_roads(layout, corridor_runtime);
                app::keyart::railway(rail_network, terrain_heightfield);
                road_distribution_layout.rebuild(road_source);
                compile_routing();
            }
            const bool matsuzaki_region = !render_benchmark && !playable_city_fixture &&
                terrain::terrain_generator_is_japanese_coast(terrain_config.generator_version);
            if (matsuzaki_region) {
                auto region = app::make_matsuzaki_region(terrain_config);
                road_source = std::move(region.roads);
                std::string region_error;
                if (!rail_network.restore_persistent_state(region.railway, &region_error))
                    throw std::runtime_error("Matsuzaki railway: " + region_error);
                if (!regional_transport.set_connections(std::move(region.connections)))
                    throw std::runtime_error("Matsuzaki external connections are invalid");
                parcel_buildings.set_private_development_parcel_access(true,{});
                if (!corridor_runtime.synchronize(road_source, &region_error))
                    throw std::runtime_error("Matsuzaki roads: " + region_error);
                road_distribution_layout.rebuild(road_source);
                compile_routing();
            }
            reset_async_terrain_render();
            terrain_cache = {};
            water_cache = {};
            hydrology = terrain::HydrologySystem{};
            water_geography = {};
            // Road surface vertices contain terrain-relative heights baked at
            // mesh build time. A new world also replaces the complete topology;
            // reconstructing the cache guarantees removed node-only Junction
            // pages cannot survive the reset on the GPU.
            road_cache = graphics::RoadRenderPageCache(road_cache.page_size());
            road_cache.set_terrain(&terrain_heightfield);
            road_cache.set_corridor_bindings(corridor_runtime.bindings());
            active_road_lod = visual_road_lod_for_camera(camera.world_height);
            (void)road_cache.set_detail_level(base_road_lod());
            cancel_road_lod_prewarm();
            renderer.reset_road_lod(base_road_lod());
            road_cache.mark_all_dirty(road_source);
            water_stream_pending.clear();
            rail_mesh_worker.invalidate_world();
            cached_rail_render_hash = std::numeric_limits<std::uint64_t>::max();
            cached_rail_render_lod.reset();
            cached_rail_static_slice_revision = std::numeric_limits<std::uint64_t>::max();
            cached_rail_train_visual_revision = std::numeric_limits<std::uint64_t>::max();
            cached_rail_service_visual_tick = std::numeric_limits<std::uint64_t>::max();
            cached_rail_render_bounds = {1.0, 1.0, -1.0, -1.0};
            cached_road_activity_visual_tick = std::numeric_limits<std::uint64_t>::max();
            cached_rail_activity_mesh = {};
            cached_road_activity_bounds = {1.0, 1.0, -1.0, -1.0};
            road_activity_worker.invalidate();
            train_visual_worker.invalidate();
            cached_generic_train_mesh = {};
            cached_generic_ambient_people.clear();
            cached_generic_train_ready = false;
            cached_generic_train_uploaded = false;
            cached_authored_trains_uploaded = false;
            inspectable_road_actors={};
            renderer.set_road_actor_mesh({});
            renderer.set_road_actor_instances({});
            cached_road_activity_visibility = {-1.0, -1.0};
            terrain_heightfield.update_residency(camera.center_x, camera.center_y, 1U);
            (void)graphics::constrain_camera_to_terrain(
                camera, terrain_heightfield, 0.0, 10.0, 2.0, camera_maximum_world_height());
            hydrology.rebuild(terrain_heightfield);
            benchmark_water_hydrology_executed = true;
            water_geography = terrain::WaterGeographySnapshot::build(terrain_heightfield, hydrology.snapshot());
            if (matsuzaki_region) {
                refresh_regional_transport(true);
                // Connections has real roads but no settlement setup below to
                // create their automatic utility-district ownership. Build it
                // before the first save, just as ordinary road construction does.
                if (terrain_config.map_content != terrain::TerrainMapContent::Settlements)
                    (void)refresh_utility_coverage();
            }
            refresh_terrain_visual(camera.world_height, 0U);
            water_cache.rebuild_resident(terrain_heightfield, hydrology.snapshot(), &water_geography);
            terrain_edit_history.clear();
            terrain_stroke_delta = {};
            infrastructure_undo.clear();
            infrastructure_redo.clear();
            terrain_slope_start.reset();
            terrain_level_height.reset();
            terrain_pointer_active = false;
            pending_terrain_refresh.clear();
            if (road_benchmark_count == 0U) terrain_road_dependencies.rebuild(terrain_heightfield, road_source);
            metro_overview = {};
            metro_overview_hash = 0U;
            geometry_dirty = true;
            renderer.update_metro_overview({});
            renderer.update_metro_ground_fallback({});
            overview_ground_surface.clear();
            coarse_ground_surface.clear();
            metro_ground_fallback = {};
            metro_ground_fallback_hash = 0U;
            ++metro_edit_generation;
            ++resident_landscape_epoch;
            terrain_vegetation_worker.invalidate();
            displayed_vegetation_scene.reset();
            vegetation_resident = false;
            renderer.set_terrain_vegetation_tiles({});
            terrain_upload_required = true;
            water_upload_required = true;
            page_upload_required = true;
            building_upload_required = true;
            game_rules.mode = demo_build ? game::GameMode::Demo : game::GameMode::Standard;
            game_rules.maximum_elapsed_ticks = 0U;
            game_rules.auto_pause_critical = !demo_build;
            game_rules.difficulty = pending_game_difficulty;
            game_rules.tutorial_enabled = demo_build || pending_tutorial_enabled;
            game_rules.tutorial_course = pending_tutorial_course;
            game_rules.infinite_funds = pending_infinite_funds;
            game_rules.unlock_all = pending_unlock_all;
            game_session = game::GameSession(game_rules, game_start);
            game_session.start_new_game();
            demo_clock_was_running = false;
            if(achievement_gameplay_launch) game_session.enable_achievements_for_new_city();
            environment_tick=std::numeric_limits<std::uint64_t>::max();
            city_environment=environment::Runtime{};
            environment_warnings={};
            if (keyart_world) {
#include "keyart_world_setup.inc"
            }
            const bool populate_initial_settlement = matsuzaki_region &&
                terrain_config.map_content == terrain::TerrainMapContent::Settlements;
            if (populate_initial_settlement) {
                const auto zones = app::matsuzaki_zoning(road_source, terrain_config);
                (void)zoning.paint_rectangles(zones.residential, land_use::ZoningDesignationType::Residential, 1);
                (void)zoning.paint_rectangles(zones.commercial, land_use::ZoningDesignationType::Commercial, 1);
                (void)zoning.paint_rectangles(zones.industrial, land_use::ZoningDesignationType::Industrial, 1);
                refresh_zoned_parcels();
                const auto settlement = app::populate_matsuzaki_settlement(utility_world, parcel_buildings, terrain_config.seed);
                // Bulk creation keeps simulation entities independent of the
                // visual catalog; bind them now using normal site/seed selection.
                parcel_buildings.set_growable_asset_catalog(&growable_building_catalog);
                visual_demography.reset(utility_tick, utility_world.total_population());

                constexpr std::array kinds{ui::UtilityFacilityKind::WaterPlant,
                    ui::UtilityFacilityKind::SewagePlant, ui::UtilityFacilityKind::OilPowerPlant};
                const auto utility_sites = app::matsuzaki_utility_sites(terrain_config);
                for (std::size_t i = 0; i < kinds.size(); ++i) {
                    const auto site = utility_sites[i];
                    const auto allocated = utilities::add_shared_utility_node(water_network,
                        sewage_network, power_network, next_utility_node_id, site.x, site.z);
                    if (!allocated) throw std::runtime_error("Matsuzaki utility node allocation failed");
                    const auto node = *allocated;
                    const auto spec = utility_facility_gameplay_spec(kinds[i]);
                    bool added = false;
                    if (kinds[i] == ui::UtilityFacilityKind::WaterPlant)
                        added = water_network.add_source({next_utility_record_id++, node,
                            water::WaterSourceType::Reservoir, spec.capacity, 1.0}) &&
                            water_network.add_treatment({next_utility_record_id++, node, spec.capacity, true});
                    else if (kinds[i] == ui::UtilityFacilityKind::SewagePlant)
                        added = sewage_network.add_treatment({next_utility_record_id++, node, spec.capacity});
                    else added = power_network.add_generator({next_utility_record_id++, node,
                        power::PowerGeneratorType::Generic, spec.capacity, true});
                    if (!added) throw std::runtime_error("Matsuzaki utility facility creation failed");
                    const auto [width, depth] = utility_facility_dimensions(kinds[i]);
                    utility_placements.push_back({node, site.x, site.z});
                    utility_facility_placements.push_back({node, kinds[i], site.x, site.z, width, depth, 0.0});
                }
                const auto civic_sites = app::matsuzaki_civic_sites(terrain_config);
                for (std::size_t i = 0; i < civic_sites.size(); ++i) {
                    const auto site = civic_sites[i];
                    const auto* chunk = utility_world.find_nearest_world_chunk(site.x, site.z,
                        zoning.config().chunk_world_size);
                    if (!chunk || !visual_civic.create_facility(static_cast<civic::CivicServiceType>(i),
                            chunk->coord(), civic_facility_capacity,
                            civic::CivicFacilityArchetype::Standard, true, site.x, site.z, 0.0))
                        throw std::runtime_error("Matsuzaki civic facility creation failed");
                }
                (void)refresh_utility_coverage();
                (void)utility_loop.update(utility_tick, true);
                (void)power_loop.update(utility_tick, true);
                (void)visual_civic.update(utility_tick);
                app::initialize_matsuzaki_markets(utility_world, parcel_buildings, visual_economy, visual_housing);
                (void)rebuild_authored_buildings();
                refresh_regional_transport(true);
                camera.center_x = 210.0;
                camera.center_y = app::matsuzaki_village_side(terrain_config) * 300.0;
                building_upload_required = true;
                geometry_dirty = true;
                core::log_format(core::LogLevel::Info,
                    "Matsuzaki village: {} residents, {} homes, {} workplaces, {} job capacity",
                    settlement.people, settlement.houses, settlement.workplaces, settlement.jobs);
            }
            if (pending_rail_ready_start && !render_benchmark && !playable_city_fixture && !matsuzaki_region) {
                // This preset creates ordinary authored state. Every asset is
                // subsequently demolished, charged upkeep, simulated and saved
                // through the same paths as player-built infrastructure.
                (void)road_source.add_node({1U, {-84.0, 0.0}, {}});
                (void)road_source.add_node({2U, {0.0, 0.0}, {}});
                (void)road_source.add_node({3U, {84.0, 0.0}, {}});
                (void)road_source.add_segment({1U, 1U, 2U,
                    transport::RoadProfile::Local});
                (void)road_source.add_segment({2U, 2U, 3U,
                    transport::RoadProfile::Local});
                std::string preset_corridor_error;
                if (!corridor_runtime.synchronize(road_source,
                        &preset_corridor_error))
                    core::log_format(core::LogLevel::Error,
                        "Rail-ready preset corridor failed: {}",
                        preset_corridor_error);
                road_cache.set_corridor_bindings(corridor_runtime.bindings());
                road_cache.mark_all_dirty(road_source);
                compile_routing();

                const std::array starter_zones{
                    land_use::ZoningRect{-76.0, 7.0, -8.0, 27.0},
                    land_use::ZoningRect{8.0, 7.0, 76.0, 27.0}};
                (void)zoning.paint_rectangles(starter_zones,
                    land_use::ZoningDesignationType::Residential, 1);

                const auto add_starter_facility = [&](ui::UtilityFacilityKind kind,
                    double x, double z) {
                    const auto allocated = utilities::add_shared_utility_node(
                        water_network, sewage_network, power_network,
                        next_utility_node_id, x, z);
                    if (!allocated) return;
                    const auto node = *allocated;
                    const auto spec = utility_facility_gameplay_spec(kind);
                    bool added = true;
                    ui::UtilityNetworkKind network = ui::UtilityNetworkKind::Power;
                    if (kind == ui::UtilityFacilityKind::WaterPlant) {
                        added = water_network.add_source({next_utility_record_id++, node,
                            water::WaterSourceType::Reservoir, spec.capacity, 1.0}) &&
                            water_network.add_treatment({next_utility_record_id++, node,
                                spec.capacity, true});
                        network = ui::UtilityNetworkKind::Water;
                    } else if (kind == ui::UtilityFacilityKind::SewagePlant) {
                        added = sewage_network.add_treatment(
                            {next_utility_record_id++, node, spec.capacity});
                        network = ui::UtilityNetworkKind::Sewage;
                    } else if (kind == ui::UtilityFacilityKind::OilPowerPlant) {
                        added = power_network.add_generator({next_utility_record_id++, node,
                            power::PowerGeneratorType::Generic, spec.capacity, true});
                    }
                    if (!added) return;
                    const auto [width, depth] = utility_facility_dimensions(kind);
                    utility_placements.push_back({node, x, z});
                    utility_facility_placements.push_back(
                        {node, kind, x, z, width, depth, 0.0});
                    if (const auto* chunk = utility_world.find_nearest_world_chunk(
                            x, z, zoning.config().chunk_world_size)) {
                        const auto target = water::chunk_utility_node_id(chunk->coord());
                        const auto connection = next_utility_pipe_id;
                        if (add_utility_coverage_connection(network, node, target,
                                spec.capacity))
                            utility_network_segments.push_back({network, connection});
                    }
                };
                add_starter_facility(ui::UtilityFacilityKind::WaterPlant, -52.0, -24.0);
                add_starter_facility(ui::UtilityFacilityKind::SewagePlant, 0.0, -26.0);
                add_starter_facility(ui::UtilityFacilityKind::OilPowerPlant, 52.0, -24.0);
                add_starter_facility(ui::UtilityFacilityKind::StationPlaza, -54.0, 39.0);
                add_starter_facility(ui::UtilityFacilityKind::StationPlaza, 54.0, 39.0);
                refresh_zoned_parcels();
                (void)refresh_utility_coverage();
                (void)utility_loop.update(0U, true);
                (void)power_loop.update(0U, true);
                terrain_road_dependencies.rebuild(terrain_heightfield, road_source);
                geometry_dirty = true;
                page_upload_required = true;
                building_upload_required = true;
                core::log(core::LogLevel::Info,
                    "New Game: rail-ready starter assets created");
            }
            audio_bridge.reset_presentation_tracking();
            advisor_notifications = ui::NotificationCenter{
                game::realtime_ticks_per_city_month, 4U, 128U}; advisor_system = ui::AdvisorSystem{}; city_news = ui::NewsFeed{};
            ++news_session_revision;
            last_advisor_tick = std::numeric_limits<std::uint64_t>::max(); last_advisor_month_index = std::numeric_limits<std::uint64_t>::max(); last_game_event_sequence = 0U;
            observed_tutorial_step = game_session.tutorial().current; tutorial_step_started_at = std::chrono::steady_clock::now();
            tutorial_completion_dismissed = false;
            game_active = true;
            player_ui.overview_active = false;
            overview_return_world_height = camera.world_height;
            return_to_city();
            if (render_benchmark_rail_fixture) {
                const auto service = std::find_if(rail_network.services().begin(),
                    rail_network.services().end(), [&](const rail::RailService& value) {
                        return value.id == render_benchmark_rail_fixture->service_id;
                    });
                const auto poses = rail_vertical_slice.train_poses();
                const bool has_valid_pose = std::any_of(poses.begin(), poses.end(),
                    [](const rail::RailVehiclePose& pose) { return pose.valid; });
                if (service == rail_network.services().end() ||
                    service->state != rail::RailOperatingState::Active ||
                    service->assigned_trainsets != render_benchmark_rail_fixture->active_trainsets ||
                    !rail_network.depot_has_physical_connection(
                        render_benchmark_rail_fixture->depot_id) ||
                    !rail_vertical_slice.train_visible() || !has_valid_pose) {
                    throw std::runtime_error(
                        "fixed renderer active rail fixture was not restored after New Game");
                }
            }
            audio_system.emit(audio::make_audio_event(audio::AudioEventType::GameEnter, utility_tick));
            core::log_format(core::LogLevel::Info, "UI: New Game terrain seed {}", terrain_heightfield.config().seed);
            begin_city_presentation();
            core::log(core::LogLevel::Info, "UI: New Game state ready; presentation pending");
        };

        const auto create_new_world = [&](const app::new_world::Request& request) {
            if(new_world_creation.begin(request,player_ui.screen==ui::UiScreen::NewGameSetup)!=
                    app::new_world::Admission::Start)return;
            // Admission validates name and all settings before any reset or
            // mutation of the active city's authoritative state.
            (void)select_pending_terrain_preset(request.preset_id);
            pending_terrain_config.map_content=request.map_content=="Wild"?terrain::TerrainMapContent::Wild:
                request.map_content=="Settlements"?terrain::TerrainMapContent::Settlements:
                terrain::TerrainMapContent::Connections;
            pending_game_difficulty=request.difficulty=="Easy"?game::Difficulty::Easy:
                request.difficulty=="Hard"?game::Difficulty::Hard:game::Difficulty::Normal;
            pending_rail_ready_start=request.start_preset=="RailReady";
            pending_tutorial_enabled=*request.tutorial_enabled;
            pending_infinite_funds=request.infinite_funds;
            pending_unlock_all=request.unlock_all;
            pending_tutorial_course=game::TutorialCourse::CityFoundation;
            game_rules.city_name=request.city_name;
            try {
                start_new_game();
                new_world_creation.succeed(game_session.rules().city_id);
            } catch(const std::exception& error) {
                new_world_creation.fail();
                core::log_format(core::LogLevel::Error,"New world creation failed: {}",error.what());
                player_ui.screen=ui::UiScreen::NewGameSetup;
                player_ui.speed=ui::SimulationSpeed::Paused;
            }
        };
        if(const auto test_output=launch_arguments.value(L"--new-world-create-test-output=");!test_output.empty()) {
            const std::filesystem::path output(test_output);
            if(!output.is_absolute() || std::filesystem::exists(output/"RESULTS.json"))
                throw std::runtime_error("new world test requires fresh absolute output");
            std::filesystem::create_directories(output);
            const auto require=[](bool ok,const char* text){if(!ok){
                core::log_format(core::LogLevel::Error,"New world self-test failed: {}",text);
                throw std::runtime_error(text);
            }};
            player_ui.screen=ui::UiScreen::NewGameSetup;
            for(std::size_t i=0;i<app::new_world::presets.size();++i) {
                require(select_pending_terrain_preset(app::new_world::presets[i].id),"direct preset rejected");
                require(pending_terrain_preset_index()==i,"direct preset selected wrong map");
            }
            const auto test_terrain=launch_arguments.value(L"--new-world-create-test-terrain=");
            const bool natural_test=test_terrain==L"natural";
            const bool coast_test=test_terrain==L"japanese-coast";
            require(test_terrain.empty() || natural_test || coast_test,"unknown new world test terrain");
            const auto test_content=launch_arguments.value(L"--new-world-create-test-content=");
            require(test_content.empty() || (coast_test && (test_content==L"Wild" ||
                test_content==L"Connections" || test_content==L"Settlements")), "unknown coast test content");
            if (natural_test || coast_test) {
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                require(interactive_window_mode && !automated_startup,
                    "new world test requires interactive presentation");
                if (natural_test) {
                    require(select_pending_terrain_preset("NaturalTerrainV1"),"natural terrain preset rejected");
                    pending_terrain_config.seed=0x4D4554524F504C58ULL;
                }
                natural_new_world_test_output=output;
#else
                require(false,"new world test requires Web UI support");
#endif
            }
            const auto state_before=persistence::authoritative_state_hash(capture_city_state().world);
            const auto session_before=game_session.state_hash();
            app::new_world::Request request{"native-create-1","",natural_test?"NaturalTerrainV1":
                coast_test?"JapaneseCoast":"Flat","Normal","Empty",false};
            if (coast_test) {
                require(select_pending_terrain_preset("JapaneseCoast"), "coast preset rejected");
                pending_terrain_config.seed = 1000;
                if (const auto seed_text = launch_arguments.value(L"--new-world-create-test-seed="); !seed_text.empty())
                    pending_terrain_config.seed = std::wcstoull(seed_text.c_str(), nullptr, 10);
                request.map_content = test_content == L"Wild" ? "Wild" :
                    test_content == L"Settlements" ? "Settlements" : "Connections";
            }
            create_new_world(request);
            require(new_world_creation.status().error==app::new_world::Error::InvalidName &&
                persistence::authoritative_state_hash(capture_city_state().world)==state_before &&
                game_session.state_hash()==session_before,"invalid name reset or mutated current world");
            request.city_name="川瀬UI検証";
            natural_test_started=std::chrono::steady_clock::now();
            create_new_world(request);
            natural_test_setup_finished=std::chrono::steady_clock::now();
            require(new_world_creation.status().state=="success" && game_session.rules().city_name==request.city_name &&
                terrain_heightfield.config().fixture==(natural_test?terrain::TerrainFixture::Natural:
                    coast_test?terrain::TerrainFixture::Coastal:terrain::TerrainFixture::Flat),"named creation failed");
            if (natural_test || coast_test) {
                require(startup_loading_active && !window.input_enabled(),"new world bypassed presentation gate");
                presentation_new_world_test_request=request;
            } else {
            const auto id=game_session.rules().city_id;
            const auto named_hash=persistence::authoritative_state_hash(capture_city_state().world);
            create_new_world(request);
            require(game_session.rules().city_id==id && persistence::authoritative_state_hash(capture_city_state().world)==named_hash,
                "duplicate request reset the named world");
            const auto city=capture_city_state();std::string error;shipping::CitySaveState loaded;
            require(shipping::save_city(output/"named-city.mplxsave",city,{},&error),"named city save failed");
            require(shipping::load_city(output/"named-city.mplxsave",loaded,&error),"named city load failed");
            require(loaded.session.rules.city_name==request.city_name && loaded.session.rules.city_id==id &&
                persistence::authoritative_state_hash(loaded.world)==named_hash,"named city save identity mismatch");
            std::ofstream result(output/"RESULTS.json");
            result<<"{\"status\":\"DIRECT_PRESETS_NAMED_CREATE_DUPLICATE_AND_SAVE_PASS\",\"cityName\":\""
                <<json_escape(game_session.rules().city_name)<<"\",\"cityId\":\""<<id
                <<"\",\"invalidRequestPreservedWorld\":true,\"duplicatePreservedWorld\":true,\"presetCount\":"
                <<app::new_world::presets.size()<<",\"mapContent\":\""<<request.map_content
                <<"\",\"population\":"<<utility_world.total_population()
                <<",\"roadSegments\":"<<road_source.segments().size()
                <<",\"railEdges\":"<<rail_network.edges().size()
                <<",\"buildings\":"<<parcel_buildings.buildings().size()
                <<",\"civicFacilities\":"<<visual_civic.facilities().size()<<"}\n";
            result.close();renderer.shutdown();core::shutdown_logging();return 0;
            }
        }
        const auto load_save_id = [&](std::string_view save_id) {
            (void)poll_background_autosave(true);
            shipping::CitySaveState loaded{};
            shipping::SaveLoadReport report{};
            if (!save_manager.load_save(save_id, loaded, &report)) {
                ++load_status_revision;
                load_status_state = "error";
                load_status_message = report.user_message.empty() ?
                    "Unable to load save" : report.user_message;
                load_status_detail = report.diagnostic;
                notification_feed.push(report.user_message.empty() ?
                    "Unable to load save" : report.user_message,
                    ui::NotificationSeverity::Critical, utility_tick);
                core::log_format(core::LogLevel::Warning, "Save load failed: {}",
                    report.diagnostic);
                return false;
            }
            const auto demo_migration = shipping::adapt_city_save_for_build(loaded, demo_build);
            if (demo_migration == shipping::DemoMigrationResult::RejectedEdition) {
                ++load_status_revision;
                load_status_state = "error";
                load_status_message = "This city requires the Full version";
                load_status_detail = "Demo cannot load a Full or Sandbox city";
                notification_feed.push(load_status_message,
                    ui::NotificationSeverity::Warning, utility_tick);
                return false;
            }
            std::string load_error;
            if (!restore_city_state(loaded, &load_error)) {
                ++load_status_revision;
                load_status_state = "error";
                load_status_message = "Unable to restore saved city";
                load_status_detail = load_error;
                notification_feed.push("Unable to restore saved city",
                    ui::NotificationSeverity::Critical, utility_tick);
                core::log_format(core::LogLevel::Warning, "Save restore failed: {}", load_error);
                return false;
            }
            game_rules = loaded.session.rules;
            pending_game_difficulty = game_rules.difficulty;
            // Resume the saved tutorial, even after a month or a milestone.
            // Neither elapsed time nor city growth means the player skipped it.
            utility_tick = loaded.world.simulation_tick;
            environment_tick=std::numeric_limits<std::uint64_t>::max();
            city_environment=environment::Runtime{};
            environment_warnings={};
            simulation_speed_meter.reset();
            // Loading a city is not a new simulation interval. Preserve the
            // pre-load autosave as a recovery point instead of immediately
            // replacing it with the just-loaded slot on the next frame.
            save_manager.mark_autosave(std::chrono::steady_clock::now());
            game_active = true;
            demo_clock_was_running = false;
            web_pause_menu_open = false;
            player_ui.saved_game_available = true;
            audio_bridge.reset_presentation_tracking();
            return_to_city();
            if (demo_migration == shipping::DemoMigrationResult::ConvertedDemo) {
                std::string migration_save_error;
                if (!save_manager.save_manual(capture_city_state(), {},
                        &migration_save_error)) {
                    core::log_format(core::LogLevel::Warning,
                        "Demo city loaded in Full, but migration save failed: {}",
                        migration_save_error);
                    notification_feed.push("Demo city loaded; save it before leaving",
                        ui::NotificationSeverity::Warning, utility_tick);
                } else {
                    core::log(core::LogLevel::Info,
                        "Demo city migrated to Full and saved");
                }
            }
            notification_feed.push(report.recovered_backup ?
                "Backup save recovered and loaded" : "City loaded",
                report.recovered_backup ? ui::NotificationSeverity::Warning :
                    ui::NotificationSeverity::Info,
                utility_tick);
            ++load_status_revision;
            load_status_state = "success";
            load_status_message = report.recovered_backup ?
                "Backup save recovered and loaded" : "City loaded";
            load_status_detail.clear();
            return true;
        };
        const auto save_active_city = [&] {
            terrain_water_publish(true);
            (void)poll_background_autosave(true);
            ++save_status_revision;
            save_status_detail.clear();
            if (!game_active) {
                save_status_state = "error";
                save_status_message = "No active city";
                notification_feed.push(save_status_message,
                    ui::NotificationSeverity::Warning, utility_tick);
                return false;
            }
            std::string save_error;
            if (!save_manager.save_manual(capture_city_state(), {}, &save_error)) {
                save_status_state = "error";
                save_status_message = "Unable to save city";
                save_status_detail = save_error;
                notification_feed.push(save_status_message,
                    ui::NotificationSeverity::Critical, utility_tick);
                return false;
            }
            save_status_state = "success";
            save_status_message = "City saved";
            player_ui.saved_game_available = true;
            notification_feed.push(save_status_message,
                ui::NotificationSeverity::Info, utility_tick);
            return true;
        };
        double camera_velocity_x = 0.0;
        double camera_velocity_z = 0.0;
