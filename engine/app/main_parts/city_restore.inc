        const auto restore_city_state = [&](const shipping::CitySaveState& city, std::string* error) {
            // Finish validation against the incoming world and its own dependencies
            // before changing the current city, its workers, or its presentation.
            const auto& saved = city.world;
            game::GameSession restored_session;
            transport::RegionalTransport restored_regional_transport;
            if (!restored_session.restore_persistent_state(city.session, error) ||
                !restored_regional_transport.restore(saved.regional_transport, error)) return false;
            auto restored_systems = std::make_unique<app::CitySystemsRuntime>(saved.world.chunks.size());
            if (city.world.has_city_systems &&
                city.world.city_systems.utilities.chunks.size() != city.world.world.chunks.size()) {
                if (error) *error = "city systems do not match world chunk count";
                return false;
            }
            if (city.world.has_city_systems && !restored_systems->restore(city.world.city_systems,error)) return false;
            if (city.world.has_municipal_territory) {
                if (!restored_systems->territory.restore_persistent_state(city.world.municipal_territory, error)) return false;
                for (const auto& cell : city.world.municipal_territory.cells)
                    if (!restored_systems->regional.find_municipality(cell.municipality)) {
                        if (error) *error = "municipal territory names an unknown municipality";
                        return false;
                    }
            }
            ui::HistoryStore restored_history(2'400U, 1U);
            if (saved.has_chronology && (!std::isfinite(saved.solar_hour) ||
                saved.solar_hour < 0.0 || saved.solar_hour >= 24.0 ||
                !restored_history.restore_persistent_state(saved.history))) {
                if (error) *error = "invalid city chronology";
                return false;
            }
            if (saved.has_weather && (saved.weather > static_cast<std::uint8_t>(graphics::WeatherState::Snow) ||
                !std::isfinite(saved.snow_cover) || saved.snow_cover < 0.0 || saved.snow_cover > 1.0)) {
                if (error) *error = "invalid presentation weather";
                return false;
            }
            world::ChunkWorld restored_world({.chunk_count = 1U});
            terrain::TerrainHeightfield restored_terrain;
            transport::RoadNetworkSource restored_roads;
            corridor::CorridorRuntimeState restored_corridors;
            if (!restored_world.restore_persistent_state(saved.world, error) ||
                !restored_terrain.restore_persistent_state(saved.terrain, error) ||
                !restored_roads.restore_persistent_state(saved.roads, error) ||
                !restored_corridors.restore(saved.corridors, restored_roads, {}, error)) return false;

            const auto chunk_count = restored_world.chunks().size();
            simulation::PopulationDemographySystem restored_demography(chunk_count, demography_config);
            if (saved.demography.initialized) {
                if (!restored_demography.restore_persistent_state(saved.demography, chunk_count, error)) return false;
            } else {
                restored_demography.reset(saved.simulation_tick, restored_world.total_population());
            }
            auto loaded_migration = saved.migration;
            const bool legacy_migration = city.session.rules.mode == game::GameMode::Standard &&
                loaded_migration.config.update_period == 1U &&
                loaded_migration.config.external_in_migration_rate == 0.002 &&
                loaded_migration.config.external_out_migration_rate == 0.001;
            if (legacy_migration) {
                loaded_migration.config.update_period =
                    simulation::standard_city_migration_config().update_period;
            }
            simulation::MigrationAttractivenessSystem restored_migration(chunk_count);
            transport::AggregateTransportDemand restored_transport(chunk_count);
            transport::AggregateGoodsFlow restored_goods(chunk_count);
            finance::MunicipalFinanceSystem restored_finance(chunk_count);
            rail::RailNetwork restored_rail;
            simulation::DisasterSystem restored_disasters;
            building::ParcelBuildingSystem restored_parcels(chunk_count, parcel_building_config);
            if (saved.has_parcel_buildings && saved.parcel_buildings.dirty_chunks.size() != chunk_count) {
                if (error) *error = "parcel buildings do not match world chunk count";
                return false;
            }
            if (!restored_migration.restore_persistent_state(loaded_migration, error) ||
                !restored_transport.restore_persistent_state(saved.transport_demand, error) ||
                !restored_goods.restore_persistent_state(saved.goods_flow, error) ||
                !restored_finance.restore_persistent_state(saved.municipal_finance, error) ||
                !restored_rail.restore_persistent_state(saved.rail, error) ||
                !restored_disasters.restore_persistent_state(saved.disasters, error) ||
                (saved.has_parcel_buildings &&
                    !restored_parcels.restore_persistent_state(saved.parcel_buildings, error))) return false;
            rail::RailVehicleRuntime restored_generic_fleet(generic_rail_vehicle_runtime.config());
            if (saved.has_generic_rail_vehicles && !restored_generic_fleet.restore_persistent_state(
                    restored_rail, saved.generic_rail_vehicles, error)) return false;

            auto loaded_water = saved.water;
            auto loaded_sewage = saved.sewage;
            auto loaded_power = saved.power;
            // Legacy UI trunks used the same 250-unit limit as a tiny plant.
            for (auto& pipe : loaded_water.pipes)
                if (pipe.capacity == 250.0) pipe.capacity = utility_trunk_capacity;
            for (auto& pipe : loaded_sewage.pipes)
                if (pipe.capacity == 250.0) pipe.capacity = utility_trunk_capacity;
            for (auto& line : loaded_power.lines)
                if (line.capacity == 250.0) line.capacity = utility_trunk_capacity;
            water::WaterNetwork restored_water;
            water::SewageNetwork restored_sewage;
            power::PowerNetwork restored_power;
            if (!restored_water.restore_persistent_state(loaded_water, error) ||
                !restored_sewage.restore_persistent_state(loaded_sewage, error) ||
                !restored_power.restore_persistent_state(loaded_power, error) ||
                !utilities::synchronize_aggregate_utility_node_positions(
                    restored_world, saved.zoning.config.chunk_world_size,
                    restored_water, restored_sewage, restored_power, error)) return false;

            std::vector<UtilityFacilityPlacement> restored_facilities;
            if (saved.has_utility_facilities) {
                restored_facilities.reserve(saved.utility_facilities.placements.size());
                for (const auto& facility : saved.utility_facilities.placements) {
                    using Kind = persistence::UtilityFacilitySaveKind;
                    const auto kind = facility.kind >= Kind::WaterIntakePump &&
                        facility.kind <= Kind::SewageLiftStation ?
                        std::optional{static_cast<ui::UtilityFacilityKind>(facility.kind)} :
                        utility_ui_kind(facility.kind);
                    if (!kind) {
                        if (error) *error = "unknown utility facility kind";
                        return false;
                    }
                    restored_facilities.push_back({facility.utility_node_id, *kind,
                        facility.x, facility.z, facility.width, facility.depth, facility.rotation});
                }
            }

            // These systems hold references to each other and to their owning
            // world. Validate them together, then restore the same data into the
            // established live graph so its references keep their lifetimes.
            {
                economy::AggregateEconomy economy_validator(restored_world);
                land_use::ZoningSystem zoning_validator(restored_world);
                land_use::ResidentialHousingSystem housing_validator(restored_world);
                land_use::GeneralizedLandUseSystem land_use_validator(
                    restored_world, housing_validator, economy_validator);
                land_use::LandValueSystem land_value_validator(
                    restored_world, economy_validator, housing_validator);
                civic::CivicServiceSystem civic_validator(
                    restored_world, economy_validator, housing_validator, land_use_validator);
                civic::CivicOutcomeSystem outcome_validator(restored_world, civic_validator, economy_validator);
                building::BuildingDevelopmentSystem development_validator(restored_world);
                water::PopulationUtilityLoop water_loop_validator(
                    restored_world, restored_water, restored_sewage);
                power::PopulationPowerLoop power_loop_validator(restored_world, restored_power);
                if (!economy_validator.restore_persistent_state(saved.economy, error) ||
                    !zoning_validator.restore_persistent_state(saved.zoning, error) ||
                    !housing_validator.restore_persistent_state(saved.housing, error) ||
                    !land_use_validator.restore_persistent_state(saved.land_use, error) ||
                    !land_value_validator.restore_persistent_state(saved.land_value, error) ||
                    !civic_validator.restore_persistent_state(saved.civic, error) ||
                    !outcome_validator.restore_persistent_state(saved.outcomes, error, false) ||
                    !development_validator.restore_persistent_state(saved.building_development, error) ||
                    !water_loop_validator.restore_persistent_state(saved.water_loop, error) ||
                    !power_loop_validator.restore_persistent_state(saved.power_loop, error)) return false;
            }

            // No malformed save can reach the live publication below.
            environment_tick=std::numeric_limits<std::uint64_t>::max();
            river_quality={};water_polluters.clear();polluted_intake_message.clear();
            environment_warnings.fill(false);
            road_preview_mesh_key.reset();
            cancel_station_module();
            station_extension_active = false;
            station_extension_preview = {};
            ++station_extension_revision;
            player_ui.station_extension_active = player_ui.station_extension_valid = false;
            station_information_cache.invalidate();
            station_pedestrians.reset();
            storefront_pedestrians.reset();
            utility_coverage_cache_invalidated = true;
            history_road_snapshot.clear();
            history_terrain_snapshot.clear();
            reset_construction_updates();
            regional_access_revision=std::numeric_limits<std::uint64_t>::max();
            regional_access_mapping={};
            reset_async_terrain_generation();
            construction_anarchy = false;
            direct_building_selection.clear(); direct_building_visual_seed=0; direct_building_palette_preview=false; direct_building_ghost = {};
            civic_preview_cost = civic_facility_cost;
            civic_placement_rotation = 0.0;
            utility_facility_rotation = 0.0;
            rail_placement_rotation = 0.0;
            // These are presentation/placement mirrors of authoritative save
            // data. Clear them before accepting either a current or legacy
            // world so a facility from the previously open city cannot leak
            // into the restored scene.
            utility_placements.clear();
            utility_network_segments.clear();
            utility_facility_placements = std::move(restored_facilities);
            solid_waste = city.world.utility_facilities.solid_waste;
            placed_props = city.world.placed_props;
            placed_areas = city.world.areas;
            next_area_id = 1U;
            for (const auto& area : placed_areas)
                next_area_id = std::max(next_area_id, area.id + 1U);
            ++area_revision;
            area_tool = {};
            asset_builder.placements = city.world.placed_assets;
            road_distribution = city.world.road_distribution;
            asset_builder.placed_mesh = {};
            props_dirty = true;
            prop_mode.reset(); prop_remove = false;
            game_session = std::move(restored_session);
            utility_tick = city.world.simulation_tick;
            // Notices expire against the tick they were raised on; a previous
            // city's later clock would keep them visible and deduplicated here.
            notification_feed = ui::NotificationFeed{};
            simulation_speed_meter.reset();
            if (train_cab_view) camera = train_cab_return_camera;
            train_cab_view = false;
            train_cab_previous_pose.reset(); train_cab_identity.reset();
            train_cab_current_pose.reset();
            train_cab_previous_eye_pose.reset();
            train_cab_current_eye_pose.reset();
            train_cab_speed_kmh = 0.0;
            city_history = std::move(restored_history);
            solar_clock.hour = saved.has_chronology ? saved.solar_hour :
                graphics::simulation_time_of_day(saved.simulation_tick).hour;
            (void)snow_cover.reset(city.world.has_weather ? city.world.snow_cover : 0.0);
            weather_state = weather_forced ? launch_weather_state :
                city.world.has_weather ? static_cast<graphics::WeatherState>(city.world.weather) :
                graphics::WeatherState::Clear;
            renderer.set_snow_cover(static_cast<float>(snow_cover.amount()));
            renderer.set_weather(weather_state);
            utility_world = std::move(restored_world);
            terrain_heightfield = std::move(restored_terrain);
            road_source = std::move(restored_roads);
            visual_demography = std::move(restored_demography);
            corridor_runtime = std::move(restored_corridors);
            visual_migration = std::move(restored_migration);
            visual_goods = std::move(restored_goods);
            visual_finance = std::move(restored_finance);
            rail_network = std::move(restored_rail);
            regional_transport = std::move(restored_regional_transport);
            disasters = std::move(restored_disasters);
            water_network = std::move(restored_water);
            sewage_network = std::move(restored_sewage);
            power_network = std::move(restored_power);
            parcel_buildings = std::move(restored_parcels);
            generic_rail_vehicle_runtime.replace_fleet(std::move(restored_generic_fleet));

            // The reference-bound systems were validated against these same
            // dependency states. A disagreement here is an engine invariant
            // violation, so it must never be reported as a recoverable bad save.
            const auto publish_validated = [](bool ok) {
                if (!ok) throw std::logic_error("validated city state could not be published");
            };
            publish_validated(visual_economy.restore_persistent_state(saved.economy));
            publish_validated(zoning.restore_persistent_state(saved.zoning));
            publish_validated(visual_housing.restore_persistent_state(saved.housing));
            publish_validated(visual_land_use.restore_persistent_state(saved.land_use));
            publish_validated(visual_land_value.restore_persistent_state(saved.land_value));
            // Publish the derived pressure before applying the saved civic
            // cadence. Deriving it on the next save would dirty civic state
            // and trigger an extra solve even when the city stayed paused.
            refresh_epidemic_healthcare_pressure();
            publish_validated(visual_civic.restore_persistent_state(saved.civic));
            publish_validated(visual_outcomes.restore_persistent_state(saved.outcomes, nullptr, false));
            publish_validated(visual_development.restore_persistent_state(saved.building_development));
            publish_validated(visual_transport.restore_persistent_state(saved.transport_demand));
            publish_validated(utility_loop.restore_persistent_state(saved.water_loop));
            publish_validated(power_loop.restore_persistent_state(saved.power_loop));

            demography_health.assign(utility_world.chunks().size(), 1.0);
            invalidate_visible_zoning_grid();
            road_cache.set_corridor_bindings(corridor_runtime.bindings());
            if (active_custom_road && corridor_runtime.find_definition(*active_custom_road) == nullptr) active_custom_road.reset();
            road_builder_editor.close();
            // Product builds before the Standard cadence was centralized ran
            // the regional fractions every simulation tick. Upgrade only that
            // exact shipped tuple in memory; custom/benchmark configs and all
            // other migration tuning (including enabled) remain authoritative.
            if (legacy_migration) {
                core::log_format(core::LogLevel::Info,
                    "Upgraded legacy Standard migration cadence to {} ticks",
                    simulation::standard_city_migration_config().update_period);
            }
            regional_facility_footprints.invalidate();
            regional_transport_tool=-1;pending_bus_stops.clear();regional_transport_selected=0;
            regional_transport_status.clear();regional_transport_rotation=0.0;
            regional_transport_effective_rotation=0.0;regional_transport_rotation_manual=false;
            regional_transport_snapped_preview.reset();
            regional_transport_refresh_tick=UINT64_MAX;regional_transport_visual_tick=UINT64_MAX;
            regional_transport_refresh_revision=0;regional_transport_refresh_roads=0;
            regional_transport_terrain_revision=UINT64_MAX;regional_transport_rail_hash=UINT64_MAX;
            regional_bus_shares.clear();regional_transport_visual_revision=0;regional_transport_visuals={};
            regional_vehicle_pick_index.clear();regional_transport_visual_center={1e30,1e30};
            regional_transport_preview_cursor={1e30,1e30,1e30,1e30};
            regional_transport_static_revision=UINT64_MAX;regional_transport_static_terrain_hash=UINT64_MAX;
            regional_transport_vehicle_terrain_hash=UINT64_MAX;regional_transport_vehicle_road_stamp=UINT64_MAX;
            regional_transport_vehicle_rail_hash=UINT64_MAX;regional_transport_visual_time={};
            renderer.set_regional_transport_static_mesh({});renderer.set_regional_transport_vehicle_mesh({});
            renderer.set_rail_train_mesh(graphics::RoadRenderMesh{});
            city_systems = std::move(restored_systems); city_services_last_update = UINT64_MAX;
            municipal_undo.clear();
            disaster_presentation.reset();
            renderer.set_building_debris_mesh({});
            const auto restored_land_value_inputs = visual_land_value.external_inputs();
            visual_land_value_inputs.assign(restored_land_value_inputs.begin(),
                restored_land_value_inputs.end());
            visual_housing_inputs.assign(utility_world.chunks().size(), {});
            visual_utility_demand_inputs.assign(utility_world.chunks().size(), {});
            visual_migration_inputs.assign(utility_world.chunks().size(), {});
            parcel_development_inputs.assign(utility_world.chunks().size(), {});
            // Loaded cities retain all utility state, but use the current
            // one-simulated-second service cadence. The former 8-tick cadence
            // recalculated identical maps 2.5 times per simulated second.
            utility_loop.set_solve_period_ticks(utility_solve_period_ticks);
            power_loop.set_solve_period_ticks(utility_solve_period_ticks);
            if (city.world.has_utility_facilities) {
                next_utility_node_id = city.world.utility_facilities.next_node_id;
                next_utility_record_id = city.world.utility_facilities.next_record_id;
                next_utility_pipe_id = city.world.utility_facilities.next_connection_id;
                for (const auto& facility : utility_facility_placements) {
                    const auto kind = facility.kind;
                    // Upgrade only legacy standard capacities of owned placed
                    // facilities. Custom/fixture capacities and enabled state stay intact.
                    const auto capacity = utility_facility_gameplay_spec(kind).capacity;
                    const double legacy = kind == ui::UtilityFacilityKind::MegaSolar ? 300.0 :
                        kind == ui::UtilityFacilityKind::WindTurbine ? 160.0 :
                        kind == ui::UtilityFacilityKind::LargeWindTurbine ? 600.0 : 250.0;
                    if (kind == ui::UtilityFacilityKind::WaterPlant) {
                        for (const auto& source : water_network.sources())
                            if (source.node == facility.id && source.capacity == legacy)
                                (void)water_network.set_source_capacity(source.id, capacity);
                        for (const auto& treatment : water_network.treatments())
                            if (treatment.node == facility.id && treatment.capacity == legacy)
                                (void)water_network.set_treatment_capacity(treatment.id, capacity);
                    } else if (kind == ui::UtilityFacilityKind::SewagePlant) {
                        for (const auto& treatment : sewage_network.treatments())
                            if (treatment.node == facility.id && treatment.capacity == legacy)
                                (void)sewage_network.set_treatment_capacity(treatment.id, capacity);
                    } else if (utility_facility_gameplay_spec(kind).utility_network) {
                        for (const auto& generator : power_network.generators())
                            if (generator.node == facility.id && generator.capacity == legacy)
                                (void)power_network.set_generator_capacity(generator.id, capacity);
                    }
                }
            } else {
                // Legacy saves had no allocation cursors. Select the first
                // unused positive identifiers instead of reusing records that
                // already exist in the restored utility networks.
                next_utility_node_id = 1U;
                // Facility records and connections share their respective
                // application cursors across all three utility networks.
                std::unordered_set<std::uint64_t> used_records;
                for (const auto& value : water_network.sources()) used_records.insert(value.id);
                for (const auto& value : water_network.treatments()) used_records.insert(value.id);
                for (const auto& value : sewage_network.treatments()) used_records.insert(value.id);
                for (const auto& value : power_network.generators()) used_records.insert(value.id);
                next_utility_record_id = 1U;
                while (used_records.contains(next_utility_record_id) &&
                    next_utility_record_id != std::numeric_limits<std::uint64_t>::max())
                    ++next_utility_record_id;
                std::unordered_set<std::uint64_t> used_connections;
                for (const auto& value : water_network.pipes()) used_connections.insert(value.id);
                for (const auto& value : sewage_network.pipes()) used_connections.insert(value.id);
                for (const auto& value : power_network.lines()) used_connections.insert(value.id);
                next_utility_pipe_id = 1U;
                while (used_connections.contains(next_utility_pipe_id) &&
                    next_utility_pipe_id != std::numeric_limits<std::uint64_t>::max())
                    ++next_utility_pipe_id;
            }
            // A v20 save may have been written by a build whose cursor still
            // overlapped a chunk aggregate (notably node 1 at New Game). Never
            // trust the serialized hint as proof that an ID is available.
            if (const auto repaired = utilities::first_unused_shared_utility_node_id(
                    water_network, sewage_network, power_network,
                    next_utility_node_id)) {
                next_utility_node_id = *repaired;
            } else {
                next_utility_node_id = std::numeric_limits<std::uint64_t>::max();
            }
            // Recover snap targets for utility nodes from the authoritative
            // networks. Chunk service anchors are implicit and must not become
            // user-created placement markers.
            std::unordered_set<std::uint64_t> aggregate_nodes;
            for (const auto& chunk : utility_world.chunks())
                aggregate_nodes.insert(water::chunk_utility_node_id(chunk.coord()));
            for (const auto& node : water_network.nodes()) {
                if (aggregate_nodes.contains(node.id) || std::find(road_distribution.generated_nodes.begin(),
                    road_distribution.generated_nodes.end(), node.id) != road_distribution.generated_nodes.end()) continue;
                const bool in_sewage = std::any_of(sewage_network.nodes().begin(),
                    sewage_network.nodes().end(), [&](const auto& candidate) {
                        return candidate.id == node.id;
                    });
                const bool in_power = std::any_of(power_network.nodes().begin(),
                    power_network.nodes().end(), [&](const auto& candidate) {
                        return candidate.id == node.id;
                    });
                if (in_sewage && in_power)
                    utility_placements.push_back({node.id, node.x, node.z});
            }
            const auto recover_network_segments = [&](auto edges,
                ui::UtilityNetworkKind network) {
                for (const auto& edge : edges) {
                    if (!edge.enabled) continue;
                    const auto kind = network == ui::UtilityNetworkKind::Power ? 0U : network == ui::UtilityNetworkKind::Water ? 1U : 2U;
                    const auto& owned = road_distribution.generated_edges[kind];
                    if (std::find(owned.begin(), owned.end(), edge.id) != owned.end()) continue;
                    const bool from_aggregate = aggregate_nodes.contains(edge.from);
                    const bool to_aggregate = aggregate_nodes.contains(edge.to);
                    // One aggregate endpoint denotes an automatic service
                    // attachment. Two authored endpoints (or two legacy
                    // aggregate endpoints) denote a player-drawn corridor.
                    if (from_aggregate != to_aggregate) continue;
                    utility_network_segments.push_back({network, edge.id});
                }
            };
            recover_network_segments(water_network.pipes(),
                ui::UtilityNetworkKind::Water);
            recover_network_segments(sewage_network.pipes(),
                ui::UtilityNetworkKind::Sewage);
            recover_network_segments(power_network.lines(),
                ui::UtilityNetworkKind::Power);
            train_selection.clear();
            train_announcement_scheduler.clear();
            // Version 17 saves retain construction progress, building identity and the immutable
            // authored revision binding. Older saves still reconstruct from authoritative zoning.
            runtime_completed_capacity.reset();
            if (!regional_transport.state().connections.empty())
                parcel_buildings.set_private_development_parcel_access(true,{});
            road_distribution_layout.rebuild(road_source);
            parcel_buildings.set_road_utility_access(utilities::road_distribution_access(
                road_distribution_layout, road_distribution, power_network, water_network, sewage_network, utility_world), road_distribution.enabled);
            configure_road_utility_demand(false);
            if (road_distribution.enabled) { (void)power_network.solve(); (void)water_network.solve(); (void)sewage_network.solve(); }
            refresh_road_utility_rates();
            parcel_buildings.set_growable_asset_catalog(&growable_building_catalog);
            // Recognize the saved geographic partition, not a display name.
            // Legacy round-robin saves retain their original mapping.
            regional_city_access_enabled=false;
            regional_city_config = utility_world.chunks().size() == app::hachiyo_city_config().chunk_count ?
                app::hachiyo_city_config() : app::shinkyo_city_config();
            if(utility_world.chunks().size()==regional_city_config.chunk_count && parcel_buildings.parcels().size()>1000) {
                const auto columns=app::population_city_region_columns(regional_city_config);
                const auto rows=regional_city_config.chunk_count/columns;
                std::size_t matching=0;
                for(const auto& parcel:parcel_buildings.parcels()) {
                    const auto x=static_cast<std::uint32_t>(std::clamp(parcel.footprint.center_x/
                        (regional_city_config.blocks_x*regional_city_config.block_spacing),0.0,.999999)*columns);
                    const auto z=static_cast<std::uint32_t>(std::clamp(parcel.footprint.center_z/
                        (regional_city_config.blocks_z*regional_city_config.block_spacing),0.0,.999999)*rows);
                    matching+=parcel.chunk_index==z*columns+x;
                }
                regional_city_access_enabled=matching>parcel_buildings.parcels().size()*.95;
            }
            visual_civic.set_chunk_world_size(regional_city_access_enabled ?
                0.0 : zoning.config().chunk_world_size);
            parcel_development_inputs.assign(utility_world.chunks().size(), {});
            // Current saves retain the last solved service state. Recompute only
            // when a legacy state is uninitialized or network/population
            // generations differ; a forced solve here would age reliability and
            // mutate an otherwise exact load while the game is paused.
            prepare_telecom_power_loads();
            (void)utility_loop.update(utility_tick, false);
            (void)power_loop.update(utility_tick, false);
            // Current saves already contain authoritative parcel identity,
            // construction and custom names. Rebuild only the derived formation
            // inputs; legacy saves without parcel data still need materialization.
            const auto restored_frontages = refresh_zoned_parcels(ParcelRefresh::Full, !city.world.has_parcel_buildings);
            if (restored_frontages != 0U && road_distribution.enabled) {
                // Re-route the repaired lot's demand immediately even on a
                // paused load. A derived solve must not age reliability/history.
                configure_road_utility_demand();
                utility_loop.refresh_routes_preserving_reliability(utility_tick);
                (void)power_loop.update(utility_tick, false);
                refresh_road_utility_rates();
            }
            // The authoring artifact is optional and may have been moved or
            // deleted between sessions. Reconstruct one deterministic visible
            // train from an active bound service (then lowest ID) in
            // authoritative save state, and always clear a train left over
            // from the previous city.
            rail_vertical_slice.clear_train();
            managed_rail_service = 0U;
            const rail::RailService* restored_train_service = nullptr;
            for (const auto& service : rail_network.services()) {
                if (service.vehicle_asset.id == assets::AssetUuid{} ||
                    service.vehicle_asset.revision == 0U) continue;
                const bool service_is_active =
                    service.state == rail::RailOperatingState::Active;
                const bool selected_is_active = restored_train_service != nullptr &&
                    restored_train_service->state == rail::RailOperatingState::Active;
                if (restored_train_service == nullptr ||
                    (service_is_active && !selected_is_active) ||
                    (service_is_active == selected_is_active &&
                        service.id < restored_train_service->id)) {
                    restored_train_service = &service;
                }
            }
            if (restored_train_service != nullptr) {
                std::string train_restore_error;
                if (rail_vertical_slice.restore_generated_train(
                        restored_train_service->vehicle_asset,
                        restored_train_service->id, rail_network,
                        &train_restore_error)) {
                    managed_rail_service = restored_train_service->id;
                    if (city.world.has_rail_vehicles &&
                        !rail_vertical_slice.restore_train_runtime_state(
                            rail_network, city.world.rail_vehicles,
                            &train_restore_error)) {
                        core::log_format(core::LogLevel::Warning,
                            "Saved rail vehicle state restore skipped for service {}: {}",
                            restored_train_service->id, train_restore_error);
                    }
                } else {
                    core::log_format(core::LogLevel::Warning,
                        "Saved train restore skipped for service {}: {}",
                        restored_train_service->id, train_restore_error);
                }
            }
            // Legacy saves did not contain the ordinary fleet. For current
            // saves this only fills services deliberately excluded because an
            // authored managed train owns their visible state; all restored
            // generic positions remain untouched when their route matches.
            if (const auto rejected = generic_rail_vehicle_runtime.synchronize_services(
                    rail_network, rail::default_rail_service_motion_spec,
                    rail_vertical_slice.visible_train_service_id())) {
                core::log_format(core::LogLevel::Warning,
                    "Rail vehicle fallback binding skipped for service {}: {}",
                    rejected->service_id,
                    rail::rail_vehicle_bind_status_message(rejected->status));
            }
            (void)prime_station_asset_decorators("city restore");
            terrain_config = terrain_heightfield.config();
            pending_terrain_config = terrain_config;
            // Save data is authoritative; every render-side surface is derived.
            // Reusing caches from the previously loaded city can otherwise
            // leave edited heights, water classification, and rail elevations
            // stale when the seed/topology happens to be unchanged.
            terrain_water_discard();
            reset_async_terrain_render();
            terrain_cache = {};
            water_cache = {};
            hydrology = terrain::HydrologySystem{};
            water_geography = {};
            // Load replaces topology and terrain, even when page IDs/revisions
            // overlap the previous city. Start a fresh road publication so a
            // large save uses the bounded shared arenas rather than extending
            // the title city's per-page GPU resources.
            road_cache = graphics::RoadRenderPageCache(road_cache.page_size());
            road_cache.set_terrain(&terrain_heightfield);
            road_cache.set_corridor_bindings(corridor_runtime.bindings());
            active_road_lod = visual_road_lod_for_camera(camera.world_height);
            (void)road_cache.set_detail_level(base_road_lod());
            cancel_road_lod_prewarm();
            renderer.reset_road_lod(base_road_lod());
            road_cache.mark_all_dirty(road_source);
            water_stream_pending.clear();
            terrain_heightfield.update_residency(camera.center_x, camera.center_y, 1U);
            (void)graphics::constrain_camera_to_terrain(
                camera, terrain_heightfield, 0.0, 10.0, 2.0, camera_maximum_world_height());
            const auto& restored_hydrology = hydrology.rebuild(terrain_heightfield);
            water_geography = terrain::WaterGeographySnapshot::build(
                terrain_heightfield, restored_hydrology);
            refresh_terrain_visual(camera.world_height, 0U);
            water_cache.rebuild_resident(
                terrain_heightfield, restored_hydrology, &water_geography);
            terrain_edit_history.clear();
            terrain_stroke_delta = {};
            infrastructure_undo.clear();
            infrastructure_redo.clear();
            terrain_slope_start.reset();
            terrain_level_height.reset();
            terrain_pointer_active = false;
            pending_terrain_refresh.clear();
            metro_overview = {};
            metro_overview_hash = 0U;
            ++metro_edit_generation;
            renderer.update_metro_overview({});
            renderer.update_metro_ground_fallback({});
            overview_ground_surface.clear();
            coarse_ground_surface.clear();
            metro_ground_fallback = {};
            metro_ground_fallback_hash = 0U;
            ++resident_landscape_epoch;
            terrain_vegetation_worker.invalidate();
            displayed_vegetation_scene.reset();
            vegetation_resident = false;
            renderer.set_terrain_vegetation_tiles({});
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
            renderer.set_terrain_material(terrain_config.fixture, terrain_config.seed,
                static_cast<float>(terrain_config.water_level), terrain_debug_mode, terrain_config.generator_version);
            std::size_t unavailable_assets = 0;
            for (const auto& placement : asset_builder.placements) {
                const auto* document = published_asset_catalog.resolve(placement.revision);
                graphics::RoadRenderMesh restored_mesh;
                std::string asset_error;
                if (document == nullptr || !load_asset_mesh(*document, placement.x, placement.z, restored_mesh, asset_error) ||
                    !append_asset_mesh(asset_builder.placed_mesh, restored_mesh)) ++unavailable_assets;
            }
            if (unavailable_assets != 0) {
                asset_builder.error = "Saved assets unavailable: " + std::to_string(unavailable_assets) +
                    ". Restore their published revisions. Placements are retained.";
                notification_feed.push(asset_builder.error, ui::NotificationSeverity::Warning, utility_tick);
            }
            refresh_tenant_appearance();
            compile_routing();
            parcel_projection_cache_valid = false;
            (void)rebuild_authored_buildings();
            // The tiled transaction publishes its exact fallback subset with
            // the authored bodies. Uploading a provisional fallback for every
            // saved building duplicates those bodies during normal Load and
            // competes with their bounded GPU transfer. Keep one publication.
            if (tiled_building_updates) parcel_visual_pages.clear();
            else parcel_visual_pages = graphics::project_parcel_buildings(parcel_buildings,
                building_projection.assets(), utility_tick, nullptr, &terrain_heightfield);
            append_visual_scene_building();
            advisor_notifications = ui::NotificationCenter{
                game::realtime_ticks_per_city_month, 4U, 128U}; advisor_system = ui::AdvisorSystem{}; city_news = ui::NewsFeed{};
            ++news_session_revision;
            std::uint64_t restored_audio_milestones = 0U;
            for (const auto& milestone : game_session.milestones()) if (milestone.completed)
                restored_audio_milestones |= std::uint64_t{1} << static_cast<std::uint8_t>(milestone.id);
            audio_bridge.reset_presentation_tracking(restored_audio_milestones, rail_network.services().size());
            last_advisor_tick = std::numeric_limits<std::uint64_t>::max(); last_advisor_month_index = std::numeric_limits<std::uint64_t>::max(); last_game_event_sequence = 0U;
            observed_tutorial_step = game_session.tutorial().current; tutorial_step_started_at = std::chrono::steady_clock::now();
            // A completed course is not a new completion event after Load.
            // Preserve unfinished guidance, but do not reopen the congratulations
            // card every time the player returns to an established save.
            tutorial_completion_dismissed = game_session.tutorial().completed;
            geometry_dirty = true; terrain_upload_required = true; water_upload_required = true;
            preview_upload_required = true; page_upload_required = true; building_upload_required = true;
            player_ui.overview_active = false;
            overview_return_world_height = camera.world_height;
            // Painted territory is authoritative; older saves only had chunk owners.
            if (!city.world.has_municipal_territory) migrate_chunk_territory();
            apply_municipal_territory(false);
            refresh_regional_tax_inputs();
            city_services_last_update = UINT64_MAX;
            update_city_services(false);
            // Rail demand, vehicle progress and stop dwell state are serialized.
            // Advancing the network during restore made Load itself consume a
            // simulation tick and changed a save before the player resumed it.
            begin_city_presentation();
            return true;
        };
        const auto schedule_routing_rebuild = [&] {
            routing_compiler.invalidate();
            ++routing_compile_generation;
            routing_compile_pending = true;
            routing_debounce.notify_edit();
            assignment_delay_frames = 0U;
        };
        const auto road_corridor_runtime = [&](const std::optional<corridor::CorridorAssetReference>& reference)
            -> const corridor::RuntimeCorridorType* {
            if (!reference) return nullptr;
            const auto* runtime = corridor_runtime.registry().find_runtime(reference->asset_id, reference->revision);
            return runtime ? runtime : corridor::built_in_corridor_registry().find_runtime(
                reference->asset_id, reference->revision);
        };
        const auto selected_corridor_runtime = [&]() -> const corridor::RuntimeCorridorType* {
            return road_corridor_runtime(active_custom_road);
        };
        const auto occupied_building_footprint = [&](const building::BuildingEntity& building) {
            const auto* parcel = std::as_const(parcel_buildings).find(building.parcel);
            if (parcel == nullptr) return building::ParcelFootprint{};
            const auto* binding = parcel_buildings.asset_binding(building.id);
            const auto presentation = graphics::resolve_presentation_binding(growable_building_catalog, building, *parcel, binding, graphics::generated_buildings_only());
            binding = presentation ? &*presentation : nullptr;
            const auto* document = binding != nullptr ?
                growable_building_catalog.resolve(binding->revision) : nullptr;
            if (binding == nullptr || document == nullptr) return parcel->footprint;
            return building::fitted_building_occupancy_footprint(parcel->footprint,
                document->growable.footprint_width,
                document->growable.footprint_depth, binding->scale, binding->offset_x, binding->offset_z);
        };
        ui::BuildingPickIndex building_pick_index;
        std::vector<ui::BuildingPickProxy> building_pick_proxies;
        std::optional<std::uint64_t> building_pick_revision;
        std::uint64_t building_pick_terrain_revision=0;
        std::uint64_t building_pick_session_revision=0;
        // Exact authored fire anchors are expensive to extract city-wide.
        // Keep only burning buildings, refreshing on a new fire, geometry edit,
        // terrain edit or loaded/new city session.
        std::unordered_map<building::BuildingId,graphics::GrowableBuildingPhysicalBounds>
            fire_visual_bounds;
        std::vector<building::BuildingId> fire_visual_known_ids;
        std::uint64_t fire_visual_spatial_revision=0;
        std::uint64_t fire_visual_terrain_revision=0;
        std::uint64_t fire_visual_session_revision=0;
        const auto pick_building_from_ray = [&](const double origin[3],
            const double direction[3]) -> const building::BuildingEntity* {
            const auto spatial_revision=parcel_buildings.spatial_revision();
            const auto terrain_revision=terrain_heightfield.render_content_hash();
            if (!spatial_revision || building_pick_revision!=spatial_revision || building_pick_terrain_revision!=terrain_revision || building_pick_session_revision!=news_session_revision) {
                building_pick_proxies.clear();
                building_pick_proxies.reserve(parcel_buildings.buildings().size());
                for (const auto& entity : parcel_buildings.buildings()) {
                    if (entity.lifecycle == building::BuildingLifecycleState::Vacant ||
                        entity.lifecycle == building::BuildingLifecycleState::Planned ||
                        entity.lifecycle == building::BuildingLifecycleState::Demolished) continue;
                    const auto footprint = occupied_building_footprint(entity);
                    if (footprint.width <= 0.0 || footprint.depth <= 0.0) continue;
                    const double completed_height = std::max(2.8,
                        static_cast<double>(std::max<std::uint16_t>(1U,entity.floor_count))*3.2);
                    const auto height = entity.lifecycle == building::BuildingLifecycleState::UnderConstruction ?
                        std::max(2.5,completed_height*.45) : completed_height;
                    building_pick_proxies.push_back({{entity.id,entity.generation},footprint,height});
                }
                building_pick_index.update(building_pick_proxies,terrain_heightfield.render_content_hash(),
                    [&](double x,double z){return terrain_heightfield.sample_render_height(x,z);});
                building_pick_revision=spatial_revision;building_pick_terrain_revision=terrain_revision;
                building_pick_session_revision=news_session_revision;
            }
            const auto picked=building_pick_index.pick(origin,direction);
            return picked ? std::as_const(parcel_buildings).find(*picked) : nullptr;
        };
        const auto occupied_building_footprint_intersects = [&](const building::ParcelFootprint& query) {
            return std::any_of(parcel_buildings.buildings().begin(),
                parcel_buildings.buildings().end(), [&](const building::BuildingEntity& building) {
                    if (building.lifecycle == building::BuildingLifecycleState::Demolished)
                        return false;
                    const auto occupied = occupied_building_footprint(building);
                    return occupied.width > 0.0 && occupied.depth > 0.0 &&
                        building::parcel_footprints_overlap(occupied, query);
                });
        };
        const auto placement_obstacles = [&](rail::RailStationId excluded_station = 0U,
            bool physical_buildings_only = false, transport::RoadSegmentId upgrading_road = 0U) {
            std::vector<placement::PlacementObstacle> obstacles;
            obstacles.reserve(parcel_buildings.buildings().size() +
                visual_civic.facilities().size() + utility_facility_placements.size() +
                rail_network.stations().size() + rail_network.depots().size() +
                regional_transport.state().facilities.size());
            for (const auto& entity : parcel_buildings.buildings()) {
                if (entity.lifecycle == building::BuildingLifecycleState::Demolished) continue;
                if (physical_buildings_only &&
                    (entity.lifecycle == building::BuildingLifecycleState::Vacant ||
                     entity.lifecycle == building::BuildingLifecycleState::Planned)) continue;
                const auto* occupied_parcel = physical_buildings_only ?
                    std::as_const(parcel_buildings).find(entity.parcel) : nullptr;
                // Grass also avoids the lot's authored paving and driveways.
                const auto footprint = occupied_parcel ? occupied_parcel->footprint :
                    occupied_building_footprint(entity);
                if (footprint.width > 0.0 && footprint.depth > 0.0)
                    obstacles.push_back({footprint.center_x, footprint.center_z,
                        footprint.width, footprint.depth, footprint.rotation});
            }
            for (const auto& facility : visual_civic.facilities()) {
                const auto [width, depth] = civic_facility_dimensions(facility.service, facility.archetype);
                obstacles.push_back({facility.x, facility.z, width, depth,
                    facility.rotation});
            }
            for (const auto& facility : utility_facility_placements)
                obstacles.push_back({facility.x, facility.z, facility.width,
                    facility.depth, facility.rotation});
            for (const auto& station : rail_network.stations()) {
                if (station.id == excluded_station) continue;
                const auto site = rail::rail_station_site_layout(station,
                    rail_network.station_heading_radians(station.id));
                for (const auto& footprint : site.protected_footprints())
                    obstacles.push_back({footprint.center_x, footprint.center_z,
                        footprint.width, footprint.depth, footprint.rotation});
            }
            for (const auto& depot : rail_network.depots()) {
                const auto site = rail_depot_site(
                    depot.x, depot.z, depot.heading_radians);
                obstacles.push_back({site.footprint.center_x, site.footprint.center_z,
                    site.footprint.width, site.footprint.depth,
                    site.footprint.rotation});
            }
            app::append_regional_placement_obstacles(regional_transport.state().facilities,obstacles,upgrading_road);
            for (const auto& area : placed_areas) {
                placement::PlacementObstacle obstacle;
                obstacle.boundary = area.boundary;
                obstacles.push_back(obstacle);
            }
            return obstacles;
        };
        std::vector<building::ParcelFootprint> station_pedestrian_obstacles;
        std::vector<building::ParcelFootprint> storefront_external_obstacles;
        std::optional<std::uint64_t> station_pedestrian_building_revision;
        std::uint64_t station_pedestrian_obstacle_key = 0U;
        std::uint64_t station_pedestrian_obstacle_revision = 0U;
        std::uint64_t station_pedestrian_obstacle_signature = 0U;
        std::uint64_t station_pedestrian_obstacle_check_tick = std::numeric_limits<std::uint64_t>::max();
        bool station_pedestrian_obstacles_valid = false;
        const auto synchronize_station_pedestrians = [&] {
            // Cache physical obstacles for supported stations and close storefronts.
            // Aggregate waiting and store economics remain authoritative.
            const bool needs_obstacles = camera.world_height < 200. || std::any_of(rail_network.stations().begin(),
                rail_network.stations().end(), [](const auto& station) {
                    return rail::local_station_access::enabled(station) && station.platforms == 2U;
                });
            if (needs_obstacles) {
                const auto spatial_revision = parcel_buildings.spatial_revision();
                std::uint64_t geometry_key = 1469598103934665603ULL;
                const auto mix = [&](std::uint64_t value) {
                    geometry_key = (geometry_key ^ value) * 1099511628211ULL;
                };
                const auto mix_number = [&](double value) {
                    mix(std::bit_cast<std::uint64_t>(value));
                };
                mix(metro_edit_generation);
                mix(news_session_revision);
                mix(graphics::rail_static_visual_signature(rail_network));
                for (const auto& facility : visual_civic.facilities()) {
                    mix(facility.id);
                    mix(static_cast<std::uint64_t>(facility.service));
                    mix_number(facility.x); mix_number(facility.z);
                    mix_number(facility.rotation);
                }
                mix(visual_civic.facilities().size());
                for (const auto& facility : utility_facility_placements) {
                    mix(facility.id);
                    mix_number(facility.x); mix_number(facility.z);
                    mix_number(facility.width); mix_number(facility.depth);
                    mix_number(facility.rotation);
                }
                mix(utility_facility_placements.size());
                for (const auto& depot : rail_network.depots()) {
                    mix(depot.id);
                    mix_number(depot.x); mix_number(depot.z);
                    mix_number(depot.heading_radians);
                }
                mix(rail_network.depots().size());
                // Mutable access invalidates the fast path rather than hiding
                // a later obstacle edit. Normal read-only inspection preserves
                // the precise spatial revision, so it never scans buildings.
                const bool pure_spatial_change = station_pedestrian_obstacles_valid &&
                    spatial_revision &&
                    station_pedestrian_building_revision != spatial_revision &&
                    station_pedestrian_obstacle_key == geometry_key;
                const bool throttle_spatial_rebuild = pure_spatial_change &&
                    station_pedestrian_obstacle_check_tick != std::numeric_limits<std::uint64_t>::max() &&
                    utility_tick >= station_pedestrian_obstacle_check_tick &&
                    (utility_tick - station_pedestrian_obstacle_check_tick) < 20U;
                if (!throttle_spatial_rebuild &&
                    (!station_pedestrian_obstacles_valid || !spatial_revision ||
                     station_pedestrian_building_revision != spatial_revision ||
                     station_pedestrian_obstacle_key != geometry_key)) {
                    station_pedestrian_obstacles.clear();
                    storefront_external_obstacles.clear();
                    station_pedestrian_obstacles.reserve(parcel_buildings.buildings().size() +
                        visual_civic.facilities().size() + utility_facility_placements.size() +
                        rail_network.depots().size());
                    for (const auto& entity : parcel_buildings.buildings()) {
                        if (entity.lifecycle == building::BuildingLifecycleState::Vacant ||
                            entity.lifecycle == building::BuildingLifecycleState::Planned ||
                            entity.lifecycle == building::BuildingLifecycleState::Demolished) continue;
                        const auto footprint = occupied_building_footprint(entity);
                        if (footprint.width > 0.0 && footprint.depth > 0.0)
                            station_pedestrian_obstacles.push_back(footprint);
                    }
                    for (const auto& facility : visual_civic.facilities()) {
                        const auto [width, depth] = civic_facility_dimensions(facility.service, facility.archetype);
                        storefront_external_obstacles.push_back({facility.x, facility.z, width, depth, facility.rotation});
                        station_pedestrian_obstacles.push_back({facility.x, facility.z,
                            width, depth, facility.rotation});
                    }
                    for (const auto& facility : utility_facility_placements) {
                        storefront_external_obstacles.push_back({facility.x, facility.z, facility.width, facility.depth, facility.rotation});
                        station_pedestrian_obstacles.push_back({facility.x, facility.z,
                            facility.width, facility.depth, facility.rotation});
                    }
                    for (const auto& depot : rail_network.depots()) {
                        const auto footprint=rail_depot_site(depot.x, depot.z, depot.heading_radians).footprint;
                        storefront_external_obstacles.push_back(footprint);
                        station_pedestrian_obstacles.push_back(footprint);
                    }
                    for(const auto& station:rail_network.stations()) {
                        const auto site=rail::rail_station_site_layout(station,rail_network.station_heading_radians(station.id));
                        const auto parts=site.protected_footprints();
                        storefront_external_obstacles.insert(storefront_external_obstacles.end(),parts.begin(),parts.end());
                    }
                    station_pedestrian_building_revision = spatial_revision;
                    station_pedestrian_obstacle_key = geometry_key;
                    station_pedestrian_obstacle_check_tick = utility_tick;
                    station_pedestrian_obstacles_valid = true;
                    std::uint64_t obstacle_signature=1469598103934665603ULL;
                    for(const auto& footprint:station_pedestrian_obstacles)
                        for(double value:{footprint.center_x,footprint.center_z,footprint.width,footprint.depth,footprint.rotation})
                            obstacle_signature=(obstacle_signature^std::bit_cast<std::uint64_t>(value))*1099511628211ULL;
                    if(obstacle_signature!=station_pedestrian_obstacle_signature) {
                        station_pedestrian_obstacle_signature=obstacle_signature;
                        ++station_pedestrian_obstacle_revision;
                    }
                }
            }
            const auto content_revision =
                (station_pedestrian_obstacle_revision * 1099511628211ULL ^
                    terrain_heightfield.render_content_hash()) * 1099511628211ULL ^
                (rail_vertical_slice.static_visual_revision() * 1099511628211ULL ^
                    station_pedestrian_corridor_revision) ^ city_driveway_revision;
            station_pedestrians.synchronize(rail_network, road_source, terrain_heightfield,
                content_revision, corridor_runtime.bindings(), station_pedestrian_obstacles, city_driveway_accesses);
            storefront_pedestrians.synchronize(parcel_buildings, growable_building_catalog, road_source,
                terrain_heightfield, camera.center_x, camera.center_y, camera.world_height < 200.,
                content_revision, corridor_runtime.bindings(), storefront_external_obstacles, &rail_network, city_driveway_accesses);
            storefront_pedestrians.apply_opening_state(forced_time_of_day.value_or(static_cast<float>(solar_clock.hour)));
        };
        const auto zoning_exclusion_footprints = [&] {
            std::vector<land_use::ZoningRect> footprints;
            footprints.reserve(visual_civic.facilities().size() +
                utility_facility_placements.size() + rail_network.stations().size() +
                rail_network.depots().size() + regional_transport.state().facilities.size());
            const auto append = [&footprints](double x, double z, double width,
                double depth, double rotation) {
                footprints.push_back({x - width * 0.5, z - depth * 0.5,
                    x + width * 0.5, z + depth * 0.5, rotation});
            };
            for (const auto& facility : visual_civic.facilities()) {
                const auto [width, depth] = civic_facility_dimensions(facility.service, facility.archetype);
                append(facility.x, facility.z, width, depth, facility.rotation);
            }
            for (const auto& facility : utility_facility_placements)
                append(facility.x, facility.z, facility.width, facility.depth,
                    facility.rotation);
            for (const auto& station : rail_network.stations()) {
                const auto site = rail::rail_station_site_layout(station,
                    rail_network.station_heading_radians(station.id));
                for (const auto& footprint : site.protected_footprints())
                    append(footprint.center_x, footprint.center_z,
                        footprint.width, footprint.depth, footprint.rotation);
            }
            for (const auto& depot : rail_network.depots()) {
                const auto site = rail_depot_site(depot.x, depot.z, depot.heading_radians);
                append(site.footprint.center_x, site.footprint.center_z,
                    site.footprint.width, site.footprint.depth,
                    site.footprint.rotation);
            }
            for (const auto& facility : regional_transport.state().facilities)
                footprints.push_back(app::regional_footprint_zoning_rect(
                    transport::regional_transport_footprint(facility)));
            return footprints;
        };
        const auto clear_zoning_under_footprint = [&](const land_use::ZoningRect& footprint) {
            std::vector<std::uint64_t> removals;
            for (const auto& designation : zoning.designations()) {
                if (land_use::zoning_rectangles_overlap(designation.area, footprint))
                    removals.push_back(designation.id);
            }
            for (const auto id : removals) (void)zoning.remove(id);
            invalidate_visible_zoning_grid();
            if (!removals.empty()) refresh_zoned_parcels();
            return !removals.empty();
        };
        const auto scaled_construction_cost = [&](double base_cost) {
            const auto event = game_session.effective_modifiers();
            const double event_multiplier = std::max(0.10, 1.0 + event.construction_cost);
            return std::max(0.0, base_cost) *
                game_session.difficulty_config().construction_cost_multiplier *
                event_multiplier * visual_economy.construction_cost_multiplier();
        };
        const auto record_construction_expense = [&](std::string_view label, double cost, bool restoration = false) {
            if (!visual_finance.record_capital_expenditure(cost, label, restoration)) return false;
            ++construction_receipt.revision;
            construction_receipt.label.assign(label);
            construction_receipt.cost = cost;
            construction_receipt.cash_after = visual_finance.cash_balance();
            return true;
        };
        const auto direct_building_preview = [&](const std::string& key, double x, double z,
            double rotation) {
            placement::PlacementResult preview{};
            const auto spec = building::find_direct_building(growable_building_catalog, key);
            if (!spec || !std::isfinite(rotation)) { preview.reason = "InvalidCatalogId"; return preview; }
            const auto cost = scaled_construction_cost(spec->base_cost);
            // Keep the player's explicit orientation; R/right-drag use the
            // same rotation controls as public facilities. No terrain edits.
            const placement::PlacementRequest request{x, z, rotation, spec->width, spec->depth,
                cost, 0, 0, 0, 3.0, false, true, false};
            preview = placement::solve(request, road_source, placement_obstacles(),
                construction_anarchy ? placement::PlacementRules{false, false} : placement::PlacementRules{});
            const building::ParcelFootprint footprint{x,z,spec->width,spec->depth,rotation};
            const auto reject = [&](std::string_view reason) { preview.valid = false; preview.reason = reason; };
            // A purchased lot cannot overwrite another paid/occupied lot even
            // when Anarchy relaxes the existing facility placement rules.
            for (const auto& parcel : parcel_buildings.parcels())
                if ((parcel.building.id || parcel_buildings.can_sell_municipal_land({parcel.id,parcel.generation})) &&
                    building::parcel_footprints_overlap(parcel.footprint, footprint)) reject("Collision");
            if (!construction_anarchy) {
                if (footprint_intersects_surface_road(road_source, footprint)) reject("RoadOccupied");
                if (footprint_intersects_surface_rail(rail_network, footprint)) reject("RailOccupied");
                if (!terrain_supports_parcel_facility(terrain_heightfield, footprint)) reject("TerrainUneven");
            }
            if (!utility_world.find_nearest_world_chunk(x,z,zoning.config().chunk_world_size)) reject("InvalidLocation");
            if (cost > visual_finance.available_construction_cash() + 1e-6) reject("InsufficientFunds");
            if (std::abs(cost - direct_building_quote) > 1e-6) reject("PriceChanged");
            return preview;
        };
        const auto occupied_corridor_intersects = [&](std::span<const RailWorldPoint> path,
            double half_width, double area_offset = 0.0) {
            std::vector<std::array<double, 2U>> points;
            points.reserve(path.size());
            for (const auto point : path) points.push_back({point.x, point.y});
            if (std::any_of(parcel_buildings.buildings().begin(),
                parcel_buildings.buildings().end(), [&](const building::BuildingEntity& building) {
                    if (building.lifecycle == building::BuildingLifecycleState::Demolished)
                        return false;
                    const auto occupied = occupied_building_footprint(building);
                    return occupied.width > 0.0 && occupied.depth > 0.0 &&
                        building::parcel_footprint_intersects_polyline(
                            occupied, points, half_width);
                })) return true;
            return app::regional_facility_intersects_corridor(
                regional_transport.state().facilities,points,half_width) ||
                app::placed_area_intersects_corridor(placed_areas, points, half_width, area_offset);
        };
        const auto road_request_intersects_buildings = [&](const transport::RoadPlacementRequest& request,
            const corridor::RuntimeCorridorType* runtime) {
            std::vector<RailWorldPoint> path;
            if (request.curve) {
                const auto sampled = transport::tessellate_curve(*request.curve);
                path.reserve(sampled.size());
                for (const auto point : sampled) path.push_back({point.x, point.y});
            } else {
                path = request.points;
            }
            const double width = runtime != nullptr ? runtime->total_width :
                transport::road_corridor_type(request.profile).total_width;
            // Parcel formation intentionally permits a facade to meet the
            // outside edge of a road/sidewalk. Compensate for the sub-cell
            // frontage quantization so such a legal edge contact is not
            // reported as a building penetration.
            constexpr double frontage_quantization_tolerance = 0.25;
            const double area_offset = runtime ? (runtime->right_extent - runtime->left_extent) * 0.5 : 0.0;
            return occupied_corridor_intersects(path,
                std::max(0.0, width * 0.5 - frontage_quantization_tolerance), area_offset);
        };
