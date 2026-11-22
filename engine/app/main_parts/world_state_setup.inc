        const auto refresh_road_activity_controls = [&] {
            std::uint64_t binding_hash = 1469598103934665603ULL;
            for (const auto& binding : corridor_runtime.bindings()) {
                binding_hash = (binding_hash ^ binding.segment_id) * 1099511628211ULL;
                if (binding.runtime)
                    binding_hash = (binding_hash ^ binding.runtime->content_hash) * 1099511628211ULL;
            }
            if (road_activity_layout_stamp != road_source.committed_change_stamp() ||
                road_activity_layout_hash != binding_hash) {
                auto layouts = std::make_shared<std::vector<graphics::RoadActivityRoadLayout>>();
                std::unordered_map<const corridor::RuntimeCorridorType*,
                    std::shared_ptr<const corridor::RuntimeCorridorType>> activity_corridors;
                for (const auto& binding : corridor_runtime.bindings()) {
                    if (!binding.runtime) continue;
                    const auto& runtime = *binding.runtime;
                    graphics::RoadActivityRoadLayout layout;
                    layout.segment = binding.segment_id;
                    auto& snapshot = activity_corridors[&runtime];
                    if (!snapshot) snapshot = std::make_shared<const corridor::RuntimeCorridorType>(runtime);
                    layout.corridor_runtime = snapshot;
                    layout.total_width = runtime.total_width;
                    layout.minimum_walk_offset = -runtime.left_extent + .3;
                    layout.maximum_walk_offset = runtime.right_extent - .3;
                    bool forward_found = false, reverse_found = false;
                    for (const auto& band : runtime.bands) {
                        const auto centre = (band.minimum_offset + band.maximum_offset) * .5;
                        if (band.type == corridor::CorridorElementType::Sidewalk) {
                            (centre < 0.0 ? layout.minimum_walk_offset : layout.maximum_walk_offset) = centre;
                            layout.sidewalk_height = .16;
                        }
                        if (band.type != corridor::CorridorElementType::VehicleLane) continue;
                        if (band.direction == corridor::CorridorDirection::Forward ||
                            band.direction == corridor::CorridorDirection::Bidirectional) {
                            if (!forward_found || std::abs(centre) < std::abs(layout.forward_lane_offset))
                                layout.forward_lane_offset = centre;
                            forward_found = true;
                        }
                        if (band.direction == corridor::CorridorDirection::Backward ||
                            band.direction == corridor::CorridorDirection::Bidirectional) {
                            if (!reverse_found || std::abs(centre) < std::abs(layout.reverse_lane_offset))
                                layout.reverse_lane_offset = -centre;
                            reverse_found = true;
                        }
                        if (band.maximum_speed_kmh > 0.0)
                            layout.maximum_speed_kmh = layout.maximum_speed_kmh > 0.0 ?
                                std::min(layout.maximum_speed_kmh, band.maximum_speed_kmh) : band.maximum_speed_kmh;
                    }
                    layouts->push_back(layout);
                }
                road_activity_layouts = std::move(layouts);
                road_activity_layout_stamp = road_source.committed_change_stamp();
                road_activity_layout_hash = binding_hash;
            }
            std::uint64_t crossing_geometry_hash=1469598103934665603ULL;
            for(const auto& gate:level_crossing_gates)
                for(const auto value:{gate.crossing.x,gate.crossing.z,gate.crossing.elevation,
                        gate.crossing.heading_radians})
                    crossing_geometry_hash=(crossing_geometry_hash^std::bit_cast<std::uint64_t>(value))*1099511628211ULL;
            const bool remap = road_activity_crossing_stamp != road_source.committed_change_stamp() ||
                road_activity_crossing_geometry_hash != crossing_geometry_hash ||
                !road_activity_crossings || road_activity_crossing_gate_count != level_crossing_gates.size();
            auto controls = remap ? std::vector<graphics::RoadActivityCrossingControl>{} :
                *road_activity_crossings;
            bool controls_changed = remap;
            if (remap) {
                road_activity_crossing_gate_indices.clear();
                for(const auto& mapped:app::map_level_crossing_controls(road_source,level_crossing_gates)) {
                    controls.push_back(mapped.control);
                    road_activity_crossing_gate_indices.push_back(mapped.gate_index);
                }
                road_activity_crossing_gate_count = level_crossing_gates.size();
                road_activity_crossing_geometry_hash=crossing_geometry_hash;
            }
            for (std::size_t i = 0U; i < controls.size(); ++i) {
                const auto& gate = level_crossing_gates[road_activity_crossing_gate_indices[i]];
                auto& control = controls[i];
                const bool blocked = gate.warning || gate.closure > .08;
                controls_changed = controls_changed || control.blocked != blocked;
                control.blocked = blocked;
            }
            if (controls_changed) road_activity_crossings =
                std::make_shared<const std::vector<graphics::RoadActivityCrossingControl>>(std::move(controls));
                road_activity_crossing_stamp = road_source.committed_change_stamp();
        };
        audio_system.emit(audio::make_audio_event(audio::AudioEventType::MenuEnter, 0U));
        std::vector<land_use::PlacedArea> placed_areas;
        std::uint64_t next_area_id = 1U;
        std::uint64_t area_revision = 0U;
        struct AreaToolState {
            bool active = false;
            bool remove = false;
            bool snapped = false;
            bool snap_enabled = true;
            land_use::AreaKind kind = land_use::AreaKind::Parking;
            std::vector<land_use::AreaPoint> points;
            land_use::AreaPoint cursor{};
            std::string status;
        } area_tool;
        ui::PlayerCommandQueue player_commands;
        transport::RegionalTransport regional_transport;
        transport::RegionalFacilityFootprints regional_facility_footprints;
        int regional_transport_tool = -1; // Facility kind, 3 for bus line selection, -1 when idle.
        std::vector<std::uint64_t> pending_bus_stops;
        std::uint64_t regional_transport_selected = 0;
        std::string regional_transport_status;
        double regional_transport_rotation = 0;
        double regional_transport_effective_rotation = 0;
        bool regional_transport_rotation_manual = false;
        std::optional<transport::RegionalTransportFacility> regional_transport_snapped_preview;
        // Assigned by the regional placement code after the ordinary history
        // lambdas exist; redo uses the same current-world placement rules.
        std::function<bool(const transport::RegionalTransportFacility&, std::string&)>
            regional_history_site_available;
        std::uint64_t regional_transport_refresh_tick = UINT64_MAX;
        std::uint64_t regional_transport_refresh_revision = 0, regional_transport_refresh_roads = 0;
        std::uint64_t regional_transport_visual_tick = UINT64_MAX, regional_transport_visual_revision = 0;
        std::uint64_t regional_transport_static_revision = UINT64_MAX;
        std::uint64_t regional_transport_static_terrain_hash = UINT64_MAX;
        std::uint64_t regional_transport_vehicle_terrain_hash = UINT64_MAX;
        std::uint64_t regional_transport_vehicle_road_stamp = UINT64_MAX;
        std::uint64_t regional_transport_vehicle_rail_hash = UINT64_MAX;
        std::chrono::steady_clock::time_point regional_transport_visual_time{};
        graphics::IndividualVisualBatch regional_transport_visuals;
        graphics::IndividualPickIndex regional_vehicle_pick_index;
        std::vector<double> regional_bus_shares;
        std::array<double,2> regional_transport_visual_center{1e30,1e30};
        std::array<double,4> regional_transport_preview_cursor{1e30,1e30,1e30,1e30};
        std::uint64_t regional_transport_terrain_revision=UINT64_MAX, regional_transport_rail_hash=UINT64_MAX;
        std::uint64_t finance_debt_status_revision = 0U;
        std::string finance_debt_status_action;
        std::string finance_debt_status_code = "ready";
        std::uint64_t load_status_revision = 0U;
        std::string load_status_state;
        std::string load_status_message;
        std::string load_status_detail;
        std::uint64_t save_status_revision = 0U;
        std::string save_status_state;
        std::string save_status_message;
        std::string save_status_detail;
        [[maybe_unused]] std::uint64_t reset_status_revision = 0U;
        [[maybe_unused]] std::string reset_status_state;
        [[maybe_unused]] std::string reset_status_message;
        [[maybe_unused]] std::string reset_status_detail;
        ui::NotificationFeed notification_feed;
        ui::NotificationCenter advisor_notifications{
            game::realtime_ticks_per_city_month, 4U, 128U};
        ui::AdvisorSystem advisor_system;
        ui::NewsFeed city_news;
        bool news_policy_dirty = false;
        std::uint64_t news_session_revision = 1U;
        ui::HistoryStore city_history(2'400U, 1U);
        graphics::SolarClock solar_clock{};
        environment::SnowCover snow_cover{};
        std::uint64_t last_advisor_tick = std::numeric_limits<std::uint64_t>::max();
        std::uint64_t last_advisor_month_index = std::numeric_limits<std::uint64_t>::max();
        transport::RoadGeometryLengthCache advisor_road_lengths;
        std::uint64_t last_game_event_sequence = 0U;
        double cached_max_road_vc = 0.0;
        rail::RailServiceId managed_rail_service = 0U;
        std::size_t managed_municipality = 0U;
        const auto log_utility_service = [&] {
            (void)utility_loop.update(utility_tick, false);
            (void)power_loop.update(utility_tick, false);
            if (utility_mode == UtilityMode::Water) {
                const auto& metrics = water_network.metrics();
                core::log_format(core::LogLevel::Info, "Water utility: population {}, chunks {}, demand {:.1f}, supply {:.1f}, delivered {:.1f}, unmet {:.1f}, served population {}, solve {:.3f} ms",
                    utility_world.total_population(), utility_loop.services().size(), metrics.total_demand, metrics.available_supply,
                    metrics.delivered, metrics.unmet_demand, metrics.served_population, metrics.solve_ms);
            } else if (utility_mode == UtilityMode::Sewage) {
                const auto& metrics = sewage_network.metrics();
                core::log_format(core::LogLevel::Info, "Sewage utility: generated {:.1f}, collected {:.1f}, treated {:.1f}, unhandled {:.1f}, chunks {}, solve {:.3f} ms",
                    metrics.generated, metrics.collected, metrics.treated, metrics.unhandled, utility_loop.services().size(), metrics.solve_ms);
            } else if (utility_mode == UtilityMode::Power) {
                const auto& metrics = power_network.metrics();
                core::log_format(core::LogLevel::Info, "Power utility: population {}, chunks {}, demand {:.1f}, generation {:.1f}, delivered {:.1f}, unserved {:.1f}, islands {}, served population {}, solve {:.3f} ms",
                    utility_world.total_population(), power_loop.services().size(), metrics.total_demand, metrics.available_generation,
                    metrics.delivered, metrics.unserved, metrics.islands.size(), metrics.served_population, metrics.solve_ms);
            }
        };
        road_cache.mark_all_dirty(road_source);
        road_cache.set_corridor_bindings(corridor_runtime.bindings());
        transport::RoadPlacementTool road_tool;
        transport::RoadSnapSolver road_snap_solver;
        double road_height_offset = 0.0;
        // The player chooses whether a zero-height road keeps its two bank
        // elevations (allowing a bridge) or hugs every terrain sample.
        bool road_follow_terrain = true;
        std::optional<double> road_start_height_offset;
        std::optional<double> road_start_surface_elevation;
        bool road_start_on_elevated_surface = false;
        corridor::RoadBuilderEditor road_builder_editor;
        std::optional<corridor::CorridorAssetReference> active_custom_road;
        struct AssetBuilderState {
            bool open = false;
            assets::AssetDocument draft{};
            std::optional<assets::AssetRevision> selected;
            std::string status = "Idle";
            std::string error;
            double position_x = 0.0;
            double position_z = 0.0;
            graphics::RoadRenderMesh preview_mesh;
            graphics::RoadRenderMesh placed_mesh;
            std::vector<persistence::WorldSaveState::PlacedAsset> placements;
            std::vector<assets::AssetDocument> projects;
            std::size_t selected_object = 0;
            std::size_t selected_appearance = 0;
            std::size_t selected_appearance_slot = 0;
        } asset_builder;
        placed_asset_mesh = &asset_builder.placed_mesh;
        app::RailVerticalSliceRuntime rail_vertical_slice;
        // Ordinary player-created services use the same physical fixed-tick
        // runtime as authored trains. The renderer consumes these poses rather
        // than maintaining a second, station-blind timetable animation.
        rail::RailVehicleRuntime generic_rail_vehicle_runtime;
        // Bounded visual representatives follow aggregate demand and the same
        // fixed simulation clock as trains. No pedestrian state is serialized.
        rail::StationPedestrianRuntime station_pedestrians(graphics::road_pedestrian_access_query());
        graphics::StorefrontPedestrians storefront_pedestrians;
        std::uint64_t uploaded_storefront_revision = 0;
        std::uint64_t station_pedestrian_corridor_revision = 0U;
        std::uint64_t uploaded_station_pedestrian_revision =
            std::numeric_limits<std::uint64_t>::max();
        std::optional<graphics::RoadRenderBounds> uploaded_station_pedestrian_bounds;
        std::optional<graphics::CorridorRenderLod> uploaded_station_pedestrian_lod;
        graphics::RoadRenderMesh cached_station_pedestrian_mesh;
        graphics::IndividualPickIndex station_pedestrian_pick_index;
        std::uint64_t station_pedestrian_identity_epoch=station_pedestrians.identity_epoch();
        graphics::IndividualPickIndex station_ambient_pick_index;
        const auto append_station_pedestrian_inspection = [&](ui::InspectionModel& model,
            const rail::RailStation& station, graphics::CorridorRenderLod lod) {
            const auto statuses = station_pedestrians.station_status();
            const auto status = std::find_if(statuses.begin(), statuses.end(),
                [&](const auto& candidate) { return candidate.station_id == station.id; });
            const auto representatives = status == statuses.end() ? 0U : status->agents;
            const auto station_cap = lod == graphics::CorridorRenderLod::Near ?
                graphics::maximum_station_pedestrians_per_station_near :
                lod == graphics::CorridorRenderLod::Medium ?
                    graphics::maximum_station_pedestrians_per_station_medium : 0U;
            const auto scene_cap = lod == graphics::CorridorRenderLod::Near ?
                graphics::maximum_station_pedestrians_near :
                lod == graphics::CorridorRenderLod::Medium ?
                    graphics::maximum_station_pedestrians_medium : 0U;
            model.rows.push_back({"Pedestrians", std::format(
                "{} representatives; visible cap {}/station, {} total",
                representatives, station_cap, scene_cap)});
            std::string access = "Unsupported station";
            if (status != statuses.end()) {
                switch (status->support) {
                case rail::StationPedestrianSupport::Connected:
                    access = status->ground_approach ?
                        (status->unpaved_approach ?
                            std::format("Sidewalk + {:.1f} m unpaved approach", status->ground_approach_metres) :
                            std::format("Sidewalk + {:.1f} m existing paved approach", status->ground_approach_metres)) :
                        "Connected sidewalk"; break;
                case rail::StationPedestrianSupport::WaitingFallback:
                    access = "Unconnected; waiting-only fallback"; break;
                case rail::StationPedestrianSupport::NoSidewalk:
                    access = "Unconnected; no safe sidewalk approach"; break;
                case rail::StationPedestrianSupport::Blocked:
                    access = "Blocked sidewalk access"; break;
                case rail::StationPedestrianSupport::UnsupportedLayout:
                    access = "Unsupported station layout"; break;
                case rail::StationPedestrianSupport::InvalidRoutes:
                    access = "Blocked; invalid pedestrian route"; break;
                case rail::StationPedestrianSupport::NoKnownFormation:
                    access = "Blocked; no compatible train formation"; break;
                default:
                    access = "Blocked pedestrian access"; break;
                }
            } else if (rail::local_station_access::enabled(station) && station.platforms == 2U) {
                access = "Blocked; presentation station limit";
            }
            model.rows.push_back({"Pedestrian access", std::move(access)});
        };
        const auto rail_preset_root = runtime_paths.user_data_root / "assets" / "rail_presets";
        const auto station_preset_artifact = rail_preset_root / "surface_side_platform.mstation";
        const auto train_preset_artifact = rail_preset_root / "orange_line_commuter.mtrain";
        {
            const auto load_projects = [&](const std::filesystem::path& project_root) {
                std::error_code ec;
                if (std::filesystem::exists(project_root, ec) && !ec) {
                    std::vector<std::filesystem::path> files;
                    for (std::filesystem::recursive_directory_iterator iterator(project_root, ec);
                        !ec && iterator != std::filesystem::recursive_directory_iterator(); iterator.increment(ec)) {
                        const auto extension = iterator->path().extension();
                        if (iterator->is_regular_file() &&
                            (extension == L".massetproj" || extension == L".masset"))
                            files.push_back(iterator->path());
                    }
                    std::sort(files.begin(), files.end());
                    for (const auto& file : files) {
                        assets::AssetDocument project;
                        std::string project_error;
                        if (assets::load_document(file, project, &project_error)) {
                            const auto existing = std::find_if(asset_builder.projects.begin(),
                                asset_builder.projects.end(), [&](const auto& candidate) {
                                    return candidate.id == project.id;
                                });
                            if (existing == asset_builder.projects.end())
                                asset_builder.projects.push_back(std::move(project));
                            else
                                *existing = std::move(project);
                        } else
                            core::log_format(core::LogLevel::Warning,
                                "Asset project load skipped: {} ({})", file.string(), project_error);
                    }
                }
            };
            // Shipped projects and user drafts are only loaded in explicit
            // --asset-builder sessions (editor/MOD features postponed for 0.1.0).
            if (asset_builder_mode) {
                load_projects(runtime_paths.asset_root / "projects");
                load_projects(runtime_paths.user_data_root / "assets" / "drafts");
            }
        }
        // These normal-play utilities are adopted directly from editable Asset
        // Builder projects. Keep the local-space meshes immutable; placement
        // and preview both transform the same compiled source.
        graphics::RoadRenderMesh mega_solar_authored_model;
        graphics::RoadRenderMesh wind_turbine_authored_model;
        graphics::RoadRenderMesh large_wind_turbine_authored_model;
        const auto use_runtime_wind_ground = [](assets::AssetDocument& project) {
            // The placed site meshes own their service paths and foundations.
            // The editable source assemblies keep their standalone hardstands.
            std::erase_if(project.objects,[](const auto& object) {
                return object.name.ends_with("Crane hardstand") || object.name.ends_with("Access track");
            });
        };
        const auto load_required_utility_model = [&](std::string_view slug,
            graphics::RoadRenderMesh& output) {
            assets::AssetDocument project;
            std::string project_error;
            const auto project_path = runtime_paths.asset_root / "projects" /
                "utilities" / (std::string(slug) + ".massetproj");
            if (!assets::load_document(project_path,project,&project_error)) {
                throw std::runtime_error("required utility Asset Builder project invalid (" +
                    std::string(slug) + "): " + project_error);
            }
            if (slug == "wind_turbine" || slug == "large_wind_turbine")
                use_runtime_wind_ground(project);
            if (!graphics::build_asset_preview_mesh(runtime_paths.asset_root,
                    project, output, &project_error)) {
                throw std::runtime_error("required utility Asset Builder project invalid (" +
                    std::string(slug) + "): " + project_error);
            }
        };
        load_required_utility_model("mega_solar", mega_solar_authored_model);
        load_required_utility_model("wind_turbine", wind_turbine_authored_model);
        load_required_utility_model("large_wind_turbine",
            large_wind_turbine_authored_model);
        graphics::WindHdrV1Mesh wind_hdr_v1_small,wind_hdr_v1_large;
        if(wind_hdr_v1_enabled) {
            const auto load_hdr=[&](const char* slug,graphics::WindHdrV1Mesh& output) {
                assets::AssetDocument project;std::string error;
                const auto fallback=[&] {
                    if(wind_hdr_v1_explicit)
                        throw std::runtime_error("Wind HDR explicit diagnostic rejected: "+error);
                    output={};
                    core::log_format(core::LogLevel::Warning,
                        "WindHDR legacy fallback model={} reason={}",slug,error);
                };
                if(!assets::load_document(runtime_paths.asset_root/"projects"/"utilities"/(std::string(slug)+".massetproj"),project,&error)) {
                    fallback();return;
                }
                use_runtime_wind_ground(project);
                if(wind_hdr_emission_override) {
                    if(project.materials.size()<=19U) {error="missing beacon slot";fallback();return;}
                    project.materials.at(19).emission=*wind_hdr_emission_override;
                }
                if(!graphics::build_wind_hdr_v1(runtime_paths.asset_root,project,output,&error)) {
                    fallback();return;
                }
                core::log_format(core::LogLevel::Info,"WindHDR model={} source={} vertices={} hdr={}",
                    slug,project.materials.at(19).emission,output.legacy_geometry.vertices.size(),output.hdr_vertices);
            };
            load_hdr("wind_turbine",wind_hdr_v1_small);load_hdr("large_wind_turbine",wind_hdr_v1_large);
        }
        const auto wind_hdr_kind=[](ui::UtilityFacilityKind kind) {
            return kind==ui::UtilityFacilityKind::WindTurbine || kind==ui::UtilityFacilityKind::LargeWindTurbine;
        };
        const auto authored_utility_model = [&](ui::UtilityFacilityKind kind)
            -> const graphics::RoadRenderMesh* {
            switch (kind) {
            case ui::UtilityFacilityKind::MegaSolar:
                return &mega_solar_authored_model;
            case ui::UtilityFacilityKind::WindTurbine:
                return &wind_turbine_authored_model;
            case ui::UtilityFacilityKind::LargeWindTurbine:
                return &large_wind_turbine_authored_model;
            default:
                return nullptr;
            }
        };
        if (render_benchmark_rail_fixture) {
            // Keep the test asset and its generated train artifact underneath
            // the requested benchmark output. This prevents a fixed renderer
            // run from reading or modifying the user's published asset data.
            const auto fixture_root = benchmark_output_dir / "rail_runtime_fixture" /
                std::to_string(GetCurrentProcessId());
            assets::PublishedAssetCatalog fixture_catalog;
            std::string fixture_error;
            if (!fixture_catalog.load_directory(fixture_root, &fixture_error)) {
                throw std::runtime_error("fixed renderer rail asset catalog invalid: " + fixture_error);
            }
            assets::AssetRevision fixture_asset_revision{};
            if (!fixture_catalog.publish(render_benchmark_rail_fixture->vehicle_asset,
                    fixture_root, fixture_asset_revision, &fixture_error)) {
                throw std::runtime_error("fixed renderer rail asset publish failed: " + fixture_error);
            }
            if (!rail_vertical_slice.generate_train(fixture_asset_revision,
                    render_benchmark_rail_fixture->service_id, rail_network, fixture_catalog,
                    fixture_root / "active_commuter.mtrain", &fixture_error) ||
                !rail_vertical_slice.train_loaded() || !rail_vertical_slice.train_visible() ||
                rail_vertical_slice.train_poses().empty()) {
                throw std::runtime_error("fixed renderer active rail train setup failed: " +
                    (fixture_error.empty() ? std::string(rail_vertical_slice.status()) : fixture_error));
            }
        }
        transport::RoadPlacementPreview road_preview_state{};
        bool road_upgrade_mode = false;
        bool rail_upgrade_mode = false;
        transport::RoadUpgradePlan road_upgrade_plan{};
        rail::RailUpgradePlan rail_upgrade_plan{};
        app::StationModulePreview station_module_preview{};
        std::uint64_t station_module_revision = 0U;
        bool station_module_active = false;
        std::chrono::steady_clock::time_point station_module_checked_at{};
        app::StationExtensionPreview station_extension_preview{};
        std::uint64_t station_extension_revision = 0U;
        bool station_extension_active = false;
        double station_extension_source_length = 0.0;
        std::chrono::steady_clock::time_point station_extension_checked_at{};
        std::string upgrade_reason = "SelectUpgradeTarget";
        bool upgrade_valid = false;
        double upgrade_cost = 0.0;
        double upgrade_distance = 0.0;
        std::string upgrade_cache_key;
        std::chrono::steady_clock::time_point upgrade_checked_at{};
        std::uint64_t upgrade_checked_tick = 0U;
        std::vector<transport::RoadPlacementPreview> road_grid_preview_states;
        std::vector<transport::RoadPlacementRequest> road_grid_preview_requests;
        double road_preview_cost = 0.0;
        bool road_preview_funds_ok = true;
        struct InfrastructureHistoryState {
            std::shared_ptr<const transport::RoadNetworkSourcePersistentState> roads;
            corridor::CorridorSaveState corridors;
            std::shared_ptr<const terrain::TerrainPersistentState> terrain;
            land_use::ZoningPersistentState zoning;
            civic::CivicPersistentState civic;
            water::WaterNetworkPersistentState water;
            water::SewageNetworkPersistentState sewage;
            power::PowerNetworkPersistentState power;
            finance::MunicipalFinancePersistentState finance;
            std::shared_ptr<const rail::RailPersistentState> rail;
            std::optional<building::ParcelBuildingPersistentState> parcel_buildings;
            std::vector<UtilityPlacement> utility_lines;
            std::vector<UtilityNetworkSegment> utility_network_segments;
            std::vector<UtilityFacilityPlacement> utility_facilities;
            utilities::RoadDistributionState road_distribution;
            std::uint64_t next_utility_node = 1U;
            std::uint64_t next_utility_record = 1U;
            std::uint64_t next_utility_connection = 1U;
            std::optional<transport::RegionalTransportState> regional_transport;
        };
        struct StationExtensionHistory {
            rail::RailStationId station = 0U;
            std::uint32_t cars = 0U;
            double cost = 0.0;
            bool anarchy = false;
            std::uint64_t before_rail_hash = 0U, after_rail_hash = 0U;
            std::uint64_t before_zoning_hash = 0U, after_zoning_hash = 0U;
        };
        struct StationModuleHistory {
            app::StationModuleRequest request{};
            double cost = 0.0;
            bool anarchy = false;
            std::uint64_t before_rail_hash = 0U, after_rail_hash = 0U;
            std::uint64_t before_zoning_hash = 0U, after_zoning_hash = 0U;
        };
        struct InfrastructureHistoryRecord {
            InfrastructureHistoryState before;
            InfrastructureHistoryState after;
            // Buildings the edit demolished. Undo revives these alone rather
            // than reverting every building in the city to the edit time.
            std::vector<building::DemolishedBuilding> demolished_buildings;
            std::optional<StationExtensionHistory> station_extension;
            std::optional<StationModuleHistory> station_module;
            bool regional_edit = false;
        };
        std::vector<InfrastructureHistoryRecord> infrastructure_undo;
        std::vector<InfrastructureHistoryRecord> infrastructure_redo;
        core::SharedSnapshotCache<transport::RoadNetworkSourcePersistentState,
            std::array<std::uint64_t, 3>> history_road_snapshot;
        core::SharedSnapshotCache<terrain::TerrainPersistentState, std::uint64_t> history_terrain_snapshot;
        std::optional<transport::RoadWorldPosition> rail_pending_start;
        std::optional<rail::RailSnapTarget> rail_pending_start_snap;
        std::optional<transport::RoadWorldPosition> rail_pending_control;
        bool rail_snap_enabled = true;
        // False is the Cities-style default: start/end are two clicks and a
        // compatible endpoint is eased automatically. True is the explicit
        // three-click Bézier mode requested by the Curve assist.
        bool rail_curve_mode = false;
        unsigned rail_track_count = 2U;
        unsigned rail_station_platform_cars = rail::island_concourse::default_cars;
        rail::RailElevationMode rail_selected_elevation =
            rail::RailElevationMode::Surface;
        bool rail_smooth_grade = true;
        double rail_target_height = 0.0;
        double rail_start_elevation = 0.0;
        struct RailServiceStopPick {
            std::optional<rail::RailServiceStop> stop;
            bool explicit_platform = false;
        };
        const auto pick_rail_service_stop = [&](double x, double z,
            double station_radius,
            const std::optional<rail::RailServiceStop>& previous) -> RailServiceStopPick {
            std::optional<rail::RailSnapTarget> nearest_stop;
            constexpr std::array stop_modes{rail::RailElevationMode::Surface,
                rail::RailElevationMode::Elevated, rail::RailElevationMode::Underground};
            for (const auto mode : stop_modes) {
                const auto candidate = rail_network.find_snap_target({x, z, 2.2,
                    mode, false, false, true});
                if (!candidate || candidate->kind != rail::RailSnapKind::StationStop) continue;
                if (!nearest_stop || candidate->distance < nearest_stop->distance - 1.0e-9 ||
                    (std::abs(candidate->distance - nearest_stop->distance) <= 1.0e-9 &&
                        std::tie(candidate->station_id, candidate->track_index) <
                        std::tie(nearest_stop->station_id, nearest_stop->track_index)))
                    nearest_stop = candidate;
            }
            if (nearest_stop) {
                if (const auto physical = rail_network.station_stop(nearest_stop->station_id,
                        nearest_stop->track_index);
                    physical && physical->node_id == nearest_stop->node_id) {
                    rail::RailServiceStop selected{};
                    selected.station_id = physical->station_id;
                    selected.stop_node_id = physical->node_id;
                    selected.track_index = physical->track_index;
                    return {selected, true};
                }
            }

            const rail::RailStation* nearest_station = nullptr;
            double nearest_distance = std::numeric_limits<double>::infinity();
            for (const auto& station : rail_network.stations()) {
                const double distance = std::hypot(station.x - x, station.z - z);
                if (distance <= station_radius && distance < nearest_distance) {
                    nearest_station = &station;
                    nearest_distance = distance;
                }
            }
            if (nearest_station == nullptr) return {};
            return {rail_network.preferred_service_stop(nearest_station->id, previous), false};
        };
        transport::RoadWorldPosition uploaded_rail_preview_cursor{};
        bool uploaded_rail_preview_active = false;
        graphics::RoadCamera camera = road_benchmark_count > 0U ?
            graphics::RoadCamera{static_cast<double>(road_benchmark_count) * 0.5, 0.0,
                std::max(16.0, static_cast<double>(road_benchmark_count) * 0.60)} : graphics::RoadCamera{5.5, 4.0, 16.0};
        if (benchmark_city_population > 0U) {
            const auto city_extent = new200k_city_fixture ? 1280.0 : playable_city_blueprint ?
                static_cast<double>(playable_city_blueprint->config.blocks_x) *
                    playable_city_blueprint->config.block_spacing :
                static_cast<double>(population_benchmark_city_side) *
                    population_benchmark_block_spacing;
            const auto aspect = window.height() == 0U ? 1.0 :
                static_cast<double>(window.width()) / static_cast<double>(window.height());
            camera.center_x = city_extent * 0.5;
            camera.center_y = city_extent * 0.5;
            camera.world_height = graphics::world_height_for_visible_width(city_extent * 1.18, aspect);
            camera.yaw = 0.36;
            if (playable_city_capture) {
                // Crop well inside the fixture boundary so the overview reads
                // as a continuing city rather than exposing the rectangular
                // test board and its empty green surround.
                camera.center_x = city_extent * 0.50;
                camera.center_y = city_extent * 0.50;
                camera.world_height = graphics::world_height_for_visible_width(
                    city_extent * 0.68, aspect);
                camera.yaw = 0.54;
                camera.pitch = 0.64;
                camera.target_height = 7.0;
                if (playable_city_capture_view == L"station") {
                    // Treat this as the railway product shot: frame the
                    // concourse, platforms and a full commuter formation tightly enough
                    // that the station is the subject rather than one more
                    // roof in a broad district survey.
                    camera.center_x = city_extent * 0.465;
                    camera.center_y = city_extent * 0.518;
                    camera.world_height = graphics::world_height_for_visible_width(
                        city_extent * 0.17, aspect);
                    camera.yaw = -0.08;
                    camera.pitch = 0.86;
                    camera.target_height = 4.5;
                } else if (playable_city_capture_view == L"residential") {
                    camera.center_x = city_extent * 0.27;
                    camera.center_y = city_extent * 0.58;
                    camera.world_height = graphics::world_height_for_visible_width(
                        city_extent * 0.34, aspect);
                    camera.yaw = 0.46;
                    camera.pitch = 0.72;
                    camera.target_height = 3.5;
                } else if (playable_city_capture_view == L"industrial") {
                    camera.center_x = city_extent * 0.80;
                    camera.center_y = city_extent * 0.72;
                    camera.world_height = graphics::world_height_for_visible_width(
                        city_extent * 0.28, aspect);
                    camera.yaw = 0.44;
                    camera.pitch = 0.78;
                    camera.target_height = 4.5;
                } else if (playable_city_capture_view == L"rail") {
                    camera.center_x = city_extent * 0.50;
                    camera.center_y = city_extent * 0.51;
                    camera.world_height = graphics::world_height_for_visible_width(
                        city_extent * 0.58, aspect);
                    camera.yaw = 0.24;
                    camera.pitch = 0.60;
                    camera.target_height = 5.0;
                } else if (playable_city_capture_view == L"edge") {
                    // Keep one deterministic boundary view for checking the
                    // playable transition between authored urban blocks and
                    // the surrounding terrain. This is a QA view, not part of
                    // the cropped store suite.
                    camera.center_x = city_extent * 0.075;
                    camera.center_y = city_extent * 0.075;
                    camera.world_height = graphics::world_height_for_visible_width(
                        city_extent * 0.26, aspect);
                    camera.yaw = 0.34;
                    camera.pitch = 0.72;
                    camera.target_height = 2.5;
                } else if (playable_city_capture_view == L"edge_south" ||
                           playable_city_capture_view == L"edge_north" ||
                           playable_city_capture_view == L"edge_west" ||
                           playable_city_capture_view == L"edge_east") {
                    // Four deterministic side-on QA views expose the complete
                    // urban/peri-urban boundary. These deliberately include
                    // terrain outside the city and are not store-page crops.
                    camera.center_x = city_extent * 0.50;
                    camera.center_y = city_extent * 0.50;
                    if (playable_city_capture_view == L"edge_south") {
                        camera.center_y = city_extent * 0.015;
                        camera.yaw = 0.26;
                    } else if (playable_city_capture_view == L"edge_north") {
                        camera.center_y = city_extent * 0.985;
                        camera.yaw = 0.62;
                    } else if (playable_city_capture_view == L"edge_west") {
                        camera.center_x = city_extent * 0.015;
                        camera.center_y = city_extent * 0.30;
                        camera.yaw = 0.46;
                    } else {
                        camera.center_x = city_extent * 0.985;
                        camera.center_y = city_extent * 0.70;
                        camera.yaw = 0.18;
                    }
                    camera.world_height = graphics::world_height_for_visible_width(
                        city_extent * 0.34, aspect);
                    camera.pitch = 0.72;
                    camera.target_height = 2.5;
                } else if (playable_city_capture_view == L"hero") {
                    const bool megacity_hero = playable_city_blueprint &&
                        playable_city_blueprint->config.target_population >= 5'000'000U;
                    const bool metropolitan_hero = playable_city_blueprint &&
                        playable_city_blueprint->config.target_population >= 750'000U;
                    const bool regional_hero = playable_city_blueprint &&
                        playable_city_blueprint->config.target_population >= 150'000U &&
                        !metropolitan_hero;
                    if (megacity_hero) {
                        // The 10M lead is a skyline view, not a survey map.
                        // A lower pitch preserves building height; the broad
                        // crop keeps Central, the railway and two secondary
                        // centres in one frame while streets continue at every
                        // edge.
                        camera.center_x = city_extent * 0.490;
                        camera.center_y = city_extent * 0.490;
                        camera.world_height = graphics::world_height_for_visible_width(
                            city_extent * 0.24, aspect);
                        camera.yaw = 0.52;
                        camera.pitch = 1.05;
                        camera.target_height = 20.0;
                        camera.allow_horizon = true;
                    } else if (metropolitan_hero) {
                        // Steam lead image: put the central station and active
                        // railway in the near third, then look along the urban
                        // grain toward the eastern rail-led centre. The crop is
                        // still well inside the 1M fixture, so streets and
                        // buildings continue through every edge instead of
                        // exposing a rectangular test board.
                        camera.center_x = city_extent * 0.545;
                        camera.center_y = city_extent * 0.535;
                        camera.world_height = graphics::world_height_for_visible_width(
                            city_extent * 0.30, aspect);
                        camera.yaw = 0.55;
                        camera.pitch = 0.84;
                        camera.target_height = 11.0;
                    } else if (regional_hero) {
                        // The 200K store image must sell a larger city, not
                        // repeat the 50K station close-up. Frame Central in the
                        // near third while retaining the western and eastern
                        // rail-led centres as a continuous regional skyline.
                        camera.center_x = city_extent * 0.515;
                        camera.center_y = city_extent * 0.515;
                        camera.world_height = graphics::world_height_for_visible_width(
                            city_extent * 0.44, aspect);
                        camera.yaw = 0.53;
                        camera.pitch = 0.76;
                        camera.target_height = 8.0;
                    } else {
                        // Frame the station with an oblique skyline: enough
                        // elevation to clear nearby roofs while retaining height.
                        camera.center_x = city_extent * 0.495;
                        camera.center_y = city_extent * 0.515;
                        camera.world_height = graphics::world_height_for_visible_width(
                            city_extent * 0.25, aspect);
                        camera.yaw = 0.55;
                        camera.pitch = 1.12;
                        camera.target_height = 14.0;
                        camera.allow_horizon = true;
                    }
                } else if (playable_city_capture_view == L"street" ||
                           playable_city_capture_view == L"slopewall") {
                    // Find an actual residential road so the eye is on the
                    // carriageway, not inside an arbitrary foreground house.
                    double best = std::numeric_limits<double>::max();
                    for (const auto& segment : road_source.segments()) {
                        const auto* from = road_source.find_node(segment.from_node);
                        const auto* to = road_source.find_node(segment.to_node);
                        if (!from || !to || segment.curve || !segment.geometry.empty()) continue;
                        const auto dx = to->position.x - from->position.x;
                        const auto dz = to->position.y - from->position.y;
                        const auto length = std::hypot(dx, dz);
                        if (length < 24.0 || length > 80.0) continue;
                        const auto mx = (from->position.x + to->position.x) * 0.5;
                        const auto mz = (from->position.y + to->position.y) * 0.5;
                        const auto score = std::hypot(mx - city_extent * (new200k_city_fixture ? .56 : .27),
                            mz - city_extent * (new200k_city_fixture ? .25 : .57));
                        if (score >= best) continue;
                        best = score;
                        camera.world_height = 28.0;
                        camera.vertical_fov = 0.90;
                        camera.pitch = 1.47;
                        camera.yaw = std::atan2(dx, dz);
                        camera.allow_horizon = true;
                        const auto distance = camera.world_height /
                            (2.0 * std::tan(camera.vertical_fov * 0.5));
                        camera.center_x = mx + dx / length * distance * std::sin(camera.pitch);
                        camera.center_y = mz + dz / length * distance * std::sin(camera.pitch);
                        camera.target_height = 2.8 - distance * std::cos(camera.pitch);
                        if (terrain_slope_diagnostic) {
                            // Raise the eye above nearby walls and anchor it to the sloping street.
                            camera.target_height += 5.0 + terrain_heightfield.sample_generated_height(mx, mz);
                        }
                    }
                } else if (playable_city_capture_view == L"rooftops") {
                    camera.center_x = city_extent * 0.48;
                    camera.center_y = city_extent * 0.49;
                    // Clear full-height infill, not just the old recessed
                    // crowns. The former low eye could land inside a tower.
                    // Explicit comparison-camera arguments still override this.
                    camera.world_height = 140.0;
                    camera.yaw = 0.54;
                    camera.pitch = 1.02;
                    camera.target_height = 18.0;
                    if (terrain_slope_diagnostic)
                        camera.target_height += terrain_heightfield.sample_generated_height(camera.center_x, camera.center_y);
                    camera.vertical_fov = 0.82;
                    camera.allow_horizon = true;
                } else if (playable_city_capture_view == L"night") {
                    // At night the lit station approaches and surrounding
                    // blocks are the subject; the former wide overview left
                    // the railway as an unreadable black stripe.
                    camera.center_x = city_extent * 0.50;
                    camera.center_y = city_extent * 0.515;
                    camera.world_height = graphics::world_height_for_visible_width(
                        city_extent * 0.31, aspect);
                    camera.yaw = 0.38;
                    camera.pitch = 0.78;
                    camera.target_height = 5.0;
                }
            }
        }
        if (playable_city_capture && playable_city_capture_view == L"slopewall") {
            struct SlopeWallCandidate {
                building::ParcelId id = 0;
                building::ParcelFootprint footprint{};
                float range = -1.F, height = 0.F, stair_x = 0.F;
                bool stairs = false;
                building::BuildingUse use = building::BuildingUse::Residential;
                std::uint64_t tie = 0;
            };
            std::optional<SlopeWallCandidate> best;
            std::size_t residential_stairs = 0;
            const std::unordered_set<building::BuildingId> rendered(
                authored_building_metrics.rendered_building_ids.begin(),
                authored_building_metrics.rendered_building_ids.end());
            for (const auto& entity : parcel_buildings.buildings()) {
                const auto* parcel = std::as_const(parcel_buildings).find(entity.parcel);
                if (!parcel || !rendered.contains(entity.id)) continue;
                const auto* binding = parcel_buildings.asset_binding(entity.id);
                const auto presentation = graphics::resolve_presentation_binding(
                    growable_building_catalog, entity, *parcel, binding, graphics::generated_buildings_only());
                if (!presentation) continue;
                binding = &*presentation;
                const auto* document = growable_building_catalog.resolve(binding->revision);
                if (!document || !graphics::is_procedural_building(*document)) continue;
                const auto boundary = parcel_ground_boundaries.find(parcel->id);
                if (boundary == parcel_ground_boundaries.end()) continue;
                graphics::ParcelLifeDressingContext context{};
                context.authored_complete_site = true;
                context.building_mesh_present = true;
                context.ground_boundary = boundary->second;
                context.building_occupancy = building::fitted_building_occupancy_footprint(
                    parcel->footprint, document->growable.footprint_width,
                    document->growable.footprint_depth, binding->scale, binding->offset_x, binding->offset_z);
                context.sample_ground_height = [&](double x, double z) {
                    return static_cast<float>(terrain_heightfield.sample_render_height(x, z));
                };
                for (const auto& object : document->objects) {
                    if (object.name != "Street entrance threshold" && object.name != "Entrance step" &&
                        object.name != "Reference lobby landing" && object.name != "Reference shopfront floor") continue;
                    const float outer_z = object.position[2] + object.dimensions[2] * .5F;
                    if (outer_z < document->growable.footprint_depth * .25F) continue;
                    context.entrance_local = std::array<float, 2>{
                        object.position[0] * binding->scale + binding->offset_x,
                        outer_z * binding->scale + binding->offset_z};
                    break;
                }
                const auto& f = *context.building_occupancy;
                const double c = std::cos(f.rotation), sn = std::sin(f.rotation);
                float low = std::numeric_limits<float>::infinity(), high = -low;
                for (int z = -1; z <= 1; ++z) for (int x = -1; x <= 1; ++x) {
                    const double lx = x * f.width * .5, lz = z * f.depth * .5;
                    const float h = context.sample_ground_height(f.center_x + lx*c - lz*sn,
                        f.center_z + lx*sn + lz*c);
                    low = std::min(low, h); high = std::max(high, h);
                }
                if (!std::isfinite(low) || !std::isfinite(high) || high-low < .15F) continue;
                graphics::RoadRenderMesh probe;
                const float ground = context.sample_ground_height(parcel->footprint.center_x, parcel->footprint.center_z);
                const auto result = graphics::append_parcel_life_dressing(probe, *parcel, entity,
                    entity.variation_seed, graphics::ParcelLifeDressingBudget{}, ground, context);
                std::uint64_t tie = static_cast<std::uint64_t>(parcel->id) ^ terrain_config.seed;
                tie ^= tie >> 30; tie *= 0xbf58476d1ce4e5b9ULL;
                tie ^= tie >> 27; tie *= 0x94d049bb133111ebULL; tie ^= tie >> 31;
                const SlopeWallCandidate candidate{parcel->id, f, high-low,
                    result.slope_front_wall_height, result.slope_stair_local_x, result.slope_front_stairs,
                    entity.land_use, tie};
                const bool residential = candidate.use == building::BuildingUse::Residential && candidate.height > 0.F;
                const bool best_residential = best && best->use == building::BuildingUse::Residential && best->height > 0.F;
                if (residential && candidate.stairs) ++residential_stairs;
                const bool qualified = candidate.range >= .5F && candidate.height > 0.F;
                const bool best_qualified = best && best->range >= .5F && best->height > 0.F;
                if (!best || (residential != best_residential ? residential :
                    residential ? (candidate.stairs != best->stairs ? candidate.stairs :
                        candidate.height != best->height ? candidate.height > best->height : candidate.tie < best->tie) :
                    (qualified != best_qualified ? qualified :
                    (qualified && candidate.stairs != best->stairs ? candidate.stairs :
                     candidate.range != best->range ? candidate.range > best->range : candidate.tie < best->tie))))
                    best = candidate;
            }
            core::log_format(core::LogLevel::Info,
                "Slope wall capture: residential front-wall candidates with stairs={} (occlusion not checked)", residential_stairs);
            if (residential_stairs == 0)
                core::log(core::LogLevel::Info, "Slope wall capture: no residential candidates with stairs; try another seed or terrain settings");
            if (best && !(best->use == building::BuildingUse::Residential && best->height > 0.F) &&
                (best->range < .5F || best->height <= 0.F))
                core::log(core::LogLevel::Info, "Slope wall capture: no eligible front wall with range >= 0.5m; try -Hills 10 -Wavelength 160; using largest sampled range");
            if (!best) {
                core::log(core::LogLevel::Info, "Slope wall capture: no sloped generated parcel (flat or unavailable); using street; try -Hills 10 -Wavelength 160");
            } else {
                const auto& f = best->footprint;
                const double c = std::cos(f.rotation), sn = std::sin(f.rotation);
                const double target_lx = best->stairs ? best->stair_x : 0.0;
                const double target_x = f.center_x + target_lx*c - f.depth*.5*sn;
                const double target_z = f.center_z + target_lx*sn + f.depth*.5*c;
                // Road/curb positions are unavailable here; use the requested sidewalk-side fallback.
                constexpr double distance = 3.5;
                const double lateral = distance * std::tan(25.0 * std::numbers::pi / 180.0);
                const double eye_x = target_x + lateral*c - distance*sn;
                const double eye_z = target_z + lateral*sn + distance*c;
                const double eye_y = terrain_heightfield.sample_render_height(eye_x, eye_z) + 1.6;
                float high = -std::numeric_limits<float>::infinity();
                for (int z = -1; z <= 1; ++z) for (int x = -1; x <= 1; ++x) {
                    const double lx = x*f.width*.5, lz = z*f.depth*.5;
                    high = std::max(high, static_cast<float>(terrain_heightfield.sample_render_height(
                        f.center_x + lx*c-lz*sn, f.center_z + lx*sn+lz*c)));
                }
                camera.center_x = target_x; camera.center_y = target_z;
                camera.vertical_fov = graphics::road_camera_default_vertical_fov;
                camera.target_height = std::min(eye_y, static_cast<double>(high + .02F - best->height*.5F));
                const double horizontal = std::hypot(target_x-eye_x, target_z-eye_z);
                const double dy = eye_y-camera.target_height;
                const double camera_distance = std::hypot(horizontal, dy);
                camera.yaw = std::atan2(target_x-eye_x, target_z-eye_z);
                camera.pitch = std::atan2(horizontal, dy);
                camera.world_height = 2.0*camera_distance*std::tan(camera.vertical_fov*.5);
                camera.allow_horizon = true;
                const char* use = "unknown";
                switch (best->use) {
                case building::BuildingUse::Residential: use = "residential"; break;
                case building::BuildingUse::Commercial: use = "commercial"; break;
                case building::BuildingUse::Industrial: use = "industrial"; break;
                case building::BuildingUse::Mixed: use = "mixed"; break;
                case building::BuildingUse::Office: use = "office"; break;
                }
                core::log_format(core::LogLevel::Info,
                    "Slope wall capture: parcel={} use={} position=({:.2f},{:.2f}) range={:.3f}m front_wall={:.3f}m stairs={} camera=({:.2f},{:.2f},{:.2f}) front_offset=3.5m fixed fallback; occlusion not checked",
                    best->id, use, f.center_x, f.center_z, best->range, best->height, best->stairs,
                    eye_x, eye_y, eye_z);
            }
        }
        if (new200k_city_fixture && playable_city_blueprint && playable_city_capture &&
            playable_city_capture_view != L"street" && playable_city_capture_view != L"slopewall") {
            const double aspect=static_cast<double>(window.width())/std::max(1U,window.height());
            camera.center_x=660;camera.center_y=655;camera.target_height=6;
            camera.yaw=.20;camera.pitch=.63;camera.allow_horizon=false;
            double width=1050;
            if(playable_city_capture_view==L"overview") {
                camera.center_x=640;camera.center_y=640;camera.yaw=0;camera.pitch=.08;width=1450;
            } else if(playable_city_capture_view==L"residential") {
                camera.center_x=710;camera.center_y=340;width=390;
            } else if(playable_city_capture_view==L"industrial") {
                camera.center_x=1070;camera.center_y=440;width=350;
            } else if(playable_city_capture_view==L"station"||playable_city_capture_view==L"rooftops") {
                camera.center_x=650;camera.center_y=735;width=playable_city_capture_view==L"station"?240:470;
                camera.pitch=.86;camera.target_height=12;
            }
            camera.world_height=graphics::world_height_for_visible_width(width,aspect);
        }
        if (hachiyo_city_fixture && playable_city_blueprint) {
            const auto region_aspect = static_cast<double>(window.width()) / std::max(1U, window.height());
            const auto& region = playable_city_blueprint->config;
            const auto cities = app::hachiyo_city_centers();
            const auto selected = launch_arguments.value(L"--region-center=");
            const auto index = selected.empty() ? 0U : std::stoull(selected);
            if (index >= cities.size()) throw std::runtime_error("region-center must be 0 through 7");
            const bool overview = arguments.find(L"--region-overview") != std::wstring::npos;
            camera.center_x = (overview ? .50 : cities[index].x) * region.blocks_x * region.block_spacing;
            camera.center_y = (overview ? .50 : cities[index].z) * region.blocks_z * region.block_spacing;
            camera.world_height = overview ? graphics::world_height_for_visible_width(
                std::max(region.blocks_x * region.block_spacing,
                    region.blocks_z * region.block_spacing * region_aspect) * 1.20, region_aspect) : 300.0;
            camera.pitch = overview ? .25 : .88;
            camera.yaw = overview ? 0.0 : .35;
            camera.target_height = overview ? 0.0 : 18.0;
            camera.allow_horizon = !overview;
        }
        if (pv_city_showcase) {
            const bool tokyo = pv_city_name == L"tokyo";
            const bool street = pv_city_view == L"street";
            const bool wide = pv_city_view == L"wide";
            const bool second = pv_city_view == L"second";
            // Frame a district, including its complete skyline, rather than
            // placing the eye inside a tower. Coordinates use the geodata
            // origin: east is X, north is Y. Pitch is measured from vertical.
            if (tokyo) {
                // Southwest view of the west-Shinjuku tower cluster; Shibuya
                // keeps the station corridor and surrounding terraces visible.
                camera.center_x = street ? -435.0 : wide ? -550.0 : second ? -140.0 : -950.0;
                camera.center_y = street ? 1512.0 : wide ? -550.0 : second ? -2430.0 : 1240.0;
                camera.world_height = street ? 85.0 : wide ? 2300.0 : second ? 1000.0 : 850.0;
                // The more westerly hero angle separates the north/south
                // government towers instead of stacking their crowns.
                camera.yaw = street ? 1.55 : wide ? .20 : second ? -.38 : 1.05;
                camera.pitch = street ? 1.49 : wide ? 1.10 : second ? .94 : 1.24;
                camera.target_height = street ? 3.0 : wide ? 75.0 : second ? 65.0 : 120.0;
            } else {
                // The harbor-side hero includes WTC and the Financial District.
                // The second view looks across the Hudson toward Midtown;
                // wide connects both skylines along the Manhattan shoreline.
                camera.center_x = wide ? 700.0 : second ? 1550.0 : 230.0;
                camera.center_y = wide ? 0.0 : second ? 1900.0 : -2750.0;
                camera.world_height = wide ? 5100.0 : second ? 2900.0 : 1350.0;
                camera.yaw = wide ? .62 : second ? 1.15 : 1.15;
                camera.pitch = wide ? .90 : second ? 1.04 : 1.27;
                camera.target_height = wide ? 130.0 : second ? 155.0 : 200.0;
            }
            camera.allow_horizon = true;
        }
        if (playable_city_capture || !ui_screenshot_path.empty() || pv_city_showcase) {
            // Reproducible photo composition without recompiling the game.
            const auto photo_value = [&](const wchar_t* key, double& value,
                                         double minimum, double maximum) {
                const auto text = launch_arguments.value(key);
                if (text.empty()) return;
                const auto parsed = std::stod(text);
                if (!std::isfinite(parsed) || parsed < minimum || parsed > maximum)
                    throw std::runtime_error("capture camera value outside supported range");
                value = parsed;
            };
            photo_value(L"--capture-x=", camera.center_x, -100000.0, 100000.0);
            photo_value(L"--capture-z=", camera.center_y, -100000.0, 100000.0);
            photo_value(L"--capture-height=", camera.world_height, 10.0,
                pv_city_showcase ? 30000.0 : 10000.0);
            photo_value(L"--capture-yaw=", camera.yaw, -6.3, 6.3);
            photo_value(L"--capture-pitch=", camera.pitch, 0.0, graphics::road_camera_horizon_maximum_pitch);
            photo_value(L"--capture-fov=", camera.vertical_fov, 0.5235987755982988,
                1.3962634015954636);
            photo_value(L"--capture-target-height=", camera.target_height, -100.0, 1000.0);
        }
        const bool metropolitan_store_hero = playable_city_capture &&
            playable_city_blueprint &&
            playable_city_blueprint->config.target_population >= 750'000U &&
            playable_city_capture_view == L"hero";
        const bool regional_store_hero = playable_city_capture &&
            playable_city_blueprint &&
            playable_city_blueprint->config.target_population >= 150'000U &&
            playable_city_blueprint->config.target_population < 750'000U &&
            playable_city_capture_view == L"hero";
        if (metropolitan_store_hero || regional_store_hero) {
            // The lead image is read at thumbnail scale, where physically
            // distinct concrete, planting and facade families otherwise
            // collapse into one grey mass. Keep the correction capture-local:
            // gameplay, all other store views and the established 50K suite
            // retain the neutral renderer grade.
            renderer.set_presentation_exposure(
                playable_city_blueprint->config.target_population >= 5'000'000U ?
                    1.06F : metropolitan_store_hero ? 1.045F : 1.025F);
        }
        if (render_benchmark) {
            camera.center_x = benchmark_focus_x;
            camera.center_y = benchmark_focus_z;
            camera.yaw = benchmark_yaw;
        }
        if (perf_ui_soak) {
            if (const auto value = launch_arguments.value(L"--g0-exposure="); !value.empty()) {
                const float factor = std::stof(value);
                if (!std::isfinite(factor) || factor < .5F || factor > 2.0F)
                    throw std::runtime_error("G0 exposure probe must be in [0.5,2]");
                renderer.set_presentation_exposure(factor);
            }
        }
        const auto frame_building_visual_gallery = [&](const auto& layout, bool detail_page) {
            camera.center_x = layout.center_x;
            camera.center_y = layout.center_z;
            // The overview leaves a broad border around the entire catalog.
            // Detail pages are intentionally closer but still account for the
            // projected height of a tower at the fixed 45-degree pitch.
            camera.world_height = detail_page ?
                std::max({layout.width / 1.10, layout.depth * 1.18,
                    layout.maximum_height * (layout.building_count == 1U ? 2.8 : 1.65),
                    layout.building_count == 1U ? 18.0 : 42.0}) :
                std::max({layout.width / 1.25, layout.depth * 1.55,
                    layout.maximum_height * 3.10, 132.0});
            camera.yaw = std::numbers::pi / 4.0;
            camera.pitch = std::numbers::pi / 4.0;
            camera.target_height = layout.maximum_height * (detail_page ? 0.34 : 0.28);
            camera.distance = std::max(8.0, camera.world_height * 1.8);
        };
        if (building_visual_capture)
            frame_building_visual_gallery(building_gallery_layout, false);
        if (fallback_building_capture) {
            const auto aspect = window.height() == 0U ? 1.0 :
                static_cast<double>(window.width()) / static_cast<double>(window.height());
            camera.center_x = fallback_building_gallery_layout.center_x;
            camera.center_y = fallback_building_gallery_layout.center_z;
            camera.world_height = std::max({
                fallback_building_gallery_layout.width / std::max(1.0, aspect) * 1.08,
                fallback_building_gallery_layout.depth * 0.80,
                fallback_building_gallery_layout.maximum_height * 2.2,
                112.0});
            camera.yaw = 0.0;
            camera.pitch = 0.70;
            camera.target_height = fallback_building_gallery_layout.maximum_height * 0.24;
            camera.projection = graphics::CameraProjection::Orthographic;
            camera.distance = std::max(8.0, camera.world_height * 1.8);
        }
        if (asset_utility_capture) {
            const auto aspect = window.height() == 0U ? 1.0 :
                static_cast<double>(window.width()) / static_cast<double>(window.height());
            camera.center_x = asset_utility_gallery_layout.center_x;
            camera.center_y = asset_utility_gallery_layout.center_z;
            camera.world_height = std::max({
                asset_utility_gallery_layout.width / std::max(1.0, aspect) * 1.34,
                asset_utility_gallery_layout.depth * 1.08,
                asset_utility_gallery_layout.maximum_height * 2.9,
                154.0});
            camera.yaw = 0.56;
            camera.pitch = 0.70;
            camera.target_height = asset_utility_gallery_layout.maximum_height * 0.22;
            camera.projection = graphics::CameraProjection::Orthographic;
            camera.distance = std::max(8.0, camera.world_height * 1.8);
        }
        if (quality_index>=0 && (asset_utility_capture || fallback_building_capture)) {
            const auto& layout=asset_utility_capture ? asset_utility_gallery_layout : fallback_building_gallery_layout;
            camera.center_x=layout.center_x; camera.center_y=layout.center_z;
            camera.world_height=asset_utility_capture ?
                std::max({layout.width*.85,layout.depth*1.25,layout.maximum_height*2.8,12.0}) :
                std::max(22.0,layout.maximum_height*2.8);
            camera.yaw=std::numbers::pi*.25+(quality_rear ? std::numbers::pi : 0);
            camera.pitch=std::numbers::pi*.25;
            camera.target_height=layout.maximum_height*.34;
            if ((quality_kind==L"project" && quality_index==1) ||
                (quality_kind==L"civic" && quality_index==2)) camera.world_height*=1.2;
            // Hall detail complements the complete long-platform views.
            if (quality_kind==L"station" && quality_index>=3)
                camera.world_height=quality_index==3 ? 38.0 : 60.0;
            if (quality_kind==L"tree") {
                // Specimen QA needs the complete silhouette, not the generic
                // building close-up.  Frame the tree's projected bounds at a
                // stable 72% of the image height: crown and trunk remain in
                // shot, with enough terrain below for the cast shadow.  Both
                // directions retain the same three-quarter scale.
                const auto aspect = window.height() == 0U ? 1.0 :
                    static_cast<double>(window.width()) /
                    static_cast<double>(window.height());
                const double projected_depth =
                    std::abs(std::sin(camera.yaw)) * layout.width +
                    std::abs(std::cos(camera.yaw)) * layout.depth;
                const double projected_width =
                    std::abs(std::cos(camera.yaw)) * layout.width +
                    std::abs(std::sin(camera.yaw)) * layout.depth;
                const double projected_height =
                    layout.maximum_height * std::cos(camera.pitch) +
                    projected_depth * std::sin(camera.pitch);
                camera.world_height=std::max({
                    projected_height / 0.72,
                    projected_width / std::max(1.0,aspect) / 0.78,
                    12.0});
                camera.target_height=layout.maximum_height*.5;
            }
            camera.distance=camera.world_height*1.8;
            if (quality_audit_fit) {
                const auto aspect = window.height() == 0U ? 1.0 :
                    static_cast<double>(window.width()) / static_cast<double>(window.height());
                camera.pitch=.72;
                const double projected_depth = std::abs(std::sin(camera.yaw))*layout.width +
                    std::abs(std::cos(camera.yaw))*layout.depth;
                const double projected_width = std::abs(std::cos(camera.yaw))*layout.width +
                    std::abs(std::sin(camera.yaw))*layout.depth;
                const double projected_height = layout.maximum_height*std::cos(camera.pitch) +
                    projected_depth*std::sin(camera.pitch);
                camera.world_height=std::max({projected_height/.62,
                    projected_width/std::max(1.0,aspect)/.70,2.0});
                camera.target_height=layout.maximum_height*.5;
                camera.distance=camera.world_height*1.8;
            }
            if (quality_kind==L"vehicle-style" && (quality_close || quality_vehicle_options)) {
                // Review the complete car from a photographer's low three-quarter
                // view; the generic building close-up crops bumpers and wheels.
                const auto aspect = window.height() == 0U ? 1.0 :
                    static_cast<double>(window.width()) / static_cast<double>(window.height());
                // RoadCamera pitch is measured from vertical, not the horizon;
                // the car's nose points +X, so view it from positive X/Z.
                camera.allow_horizon=true;
                const bool quarter_view=quality_vehicle_view==L"reference" || quality_vehicle_view==L"rear-quarter";
                camera.pitch=std::numbers::pi*.5-(quarter_view ? .16 : .07);
                camera.yaw=quality_vehicle_view==L"front" ? -std::numbers::pi*.5 :
                    quality_vehicle_view==L"side" ? std::numbers::pi :
                    quality_vehicle_view==L"rear" ? std::numbers::pi*.5 :
                    .85+std::numbers::pi+(quality_vehicle_view==L"rear-quarter" ? std::numbers::pi : 0.0);
                const double projected_depth=std::abs(std::sin(camera.yaw))*layout.width +
                    std::abs(std::cos(camera.yaw))*layout.depth;
                const double projected_width=std::abs(std::cos(camera.yaw))*layout.width +
                    std::abs(std::sin(camera.yaw))*layout.depth;
                camera.world_height=std::max(
                    (layout.maximum_height*std::sin(camera.pitch)+projected_depth*std::cos(camera.pitch))/.74,
                    projected_width/std::max(1.0,aspect)/.82);
                camera.target_height=layout.maximum_height*.48;
                camera.world_height/=quality_zoom;
                camera.distance=camera.world_height*1.8;
            } else if (quality_close && quality_kind!=L"tree" &&
                !(quality_kind==L"rail-extra" && quality_index==4)) {
                camera.world_height*=.4;
                camera.distance=camera.world_height*1.8;
            }
            if (quality_kind==L"track") {
                camera.world_height=quality_index>=2 ? (quality_close ? 20.0 : 42.0) : (quality_close ? 8.0 : 14.0);
                camera.target_height=terrain_heightfield.sample_render_height(0,0)+(quality_index>=2 ? 3.5 : 0.0);
                if (quality_index>=2) camera.pitch=1.05;
                camera.distance=camera.world_height*1.8;
            }
            if (quality_kind==L"track" && quality_index==5 && !quality_track_view.empty()) {
                camera.projection=graphics::CameraProjection::Perspective;
                camera.allow_horizon=true;
                const double ground=terrain_heightfield.sample_render_height(0,0);
                if (quality_track_view==L"head") {
                    // Lead end of the formation (about (40, 5) on the 150 m curve), looking back
                    // along its tangent; tighter curves bring the camera in with the train.
                    const double cars=quality_curve_radius<80.0 ? 2.0 : 4.0;
                    const double lead_angle=(cars*21.0*.5)/quality_curve_radius;
                    camera.center_x=quality_curve_radius*std::sin(lead_angle);
                    camera.center_y=quality_curve_radius*(1.0-std::cos(lead_angle))+0.3;
                    camera.target_height=ground+1.8;
                    camera.yaw=-std::numbers::pi*.5-.75*lead_angle;
                    camera.pitch=std::numbers::pi*.5-.001;
                    camera.distance=std::clamp(quality_curve_radius*.25,12.0,35.0);
                    camera.vertical_fov=std::numbers::pi/6.0;
                    camera.world_height=2.0*camera.distance*std::tan(camera.vertical_fov*.5);
                } else {
                    camera.center_x=0.0; camera.center_y=-10.0;
                    camera.target_height=ground; camera.yaw=0.0; camera.pitch=.001;
                    camera.distance=75.0; camera.vertical_fov=1.3962634015954636;
                    camera.world_height=2.0*camera.distance*std::tan(camera.vertical_fov*.5);
                }
            }
            if(quality_building_reference) {
                camera.allow_horizon=true;
                camera.yaw=(quality_reference_oblique ? .60 : -.55)+(quality_rear ? std::numbers::pi : 0.0);
                camera.pitch=quality_reference_oblique ? .93 : 1.16;
                if(quality_reference_view==L"front" || quality_reference_view==L"entry")camera.yaw=0.0;
                else if(quality_reference_view==L"left")camera.yaw=-std::numbers::pi*.5;
                else if(quality_reference_view==L"right")camera.yaw=std::numbers::pi*.5;
                else if(quality_reference_view==L"rear")camera.yaw=std::numbers::pi;
                if(quality_reference_view==L"roof")camera.pitch=.001;
                else if(!quality_reference_view.empty() && quality_reference_view!=L"oblique")camera.pitch=1.50;
                camera.world_height=std::max(6.0,layout.maximum_height*1.18);
                camera.target_height=layout.maximum_height*.44;
                camera.distance=camera.world_height*1.8;
            }
            if(quality_shop_eye) {
                camera.allow_horizon=true;
                camera.pitch=1.55;
                camera.world_height=4.8;
                camera.target_height=1.55;
                camera.distance=camera.world_height*1.8;
            }
            if (quality_house_eye || quality_estate_eye) {
                // Complement the roof overview with a street-facing audit.
                camera.allow_horizon=true;
                camera.pitch=1.18;
                camera.world_height=11.5;
                camera.target_height=3.0;
                if(quality_estate_eye) {
                    camera.pitch=1.50;
                    camera.world_height=quality_index==3?13.5:14.8;
                    camera.target_height=quality_index==3?3.1:4.0;
                    if(quality_complete_site) {
                        camera.world_height=std::max({layout.maximum_height*1.18,layout.width*.85,layout.depth*.85});
                        camera.target_height=layout.maximum_height*.47;
                    }
                }
                if (quality_house_eye && arguments.find(L"--quality-house-equipment")!=std::wstring::npos) {
                    // The single-specimen gallery rotates authored homes by pi.
                    camera.center_x-=1.12;
                    camera.center_y+=3.53;
                    camera.target_height=.58;
                    camera.world_height=2.2;
                    camera.pitch=1.40;
                }
                camera.distance=camera.world_height*1.8;
            }
            if (!quality_estate_view.empty()) {
                camera.allow_horizon=true;
                // The single-house gallery rotates authored geometry by pi.
                camera.yaw=quality_estate_view==L"left" ? -std::numbers::pi*.5 :
                    quality_estate_view==L"right" ? std::numbers::pi*.5 :
                    quality_estate_view==L"rear" ? std::numbers::pi : 0.0;
                camera.pitch=quality_estate_view==L"roof" ? .001 : 1.50;
                camera.world_height=quality_estate_view==L"roof" ? 18.0 : 13.0;
                camera.target_height=quality_estate_view==L"roof" ? 0.0 : layout.maximum_height*.5;
                if(quality_complete_site) {
                    const auto aspect=static_cast<double>(window.width())/std::max(1U,window.height());
                    const double horizontal=(quality_estate_view==L"left" || quality_estate_view==L"right") ? layout.depth : layout.width;
                    camera.world_height=quality_estate_view==L"roof" ?
                        std::max(layout.depth,layout.width/aspect)*1.2 :
                        std::max(layout.maximum_height*1.18,horizontal/aspect*1.2);
                }
                camera.distance=camera.world_height*1.8;
            }
            if (quality_kind==L"rail-grade" && quality_close && rail_grade_capture_portal_x) {
                camera.center_x=*rail_grade_capture_portal_x;
                camera.center_y=0.0;
                camera.world_height=38.0;
                camera.target_height=2.6;
                camera.pitch=.55;
                // View the entrance from the exposed railway side.
                camera.yaw=quality_rear ? 3.95 : .81;
                camera.distance=camera.world_height*1.8;
            }
        }
        if (japan_night_showcase) {
            const auto aspect = window.height() == 0U ? 1.0 :
                static_cast<double>(window.width()) / static_cast<double>(window.height());
            camera = graphics::japan_night_showcase_camera(japan_terrain, aspect);
        }
        camera.pitch = road_benchmark_count > 0U ? 0.45 :
            benchmark_city_population > 0U ?
                (playable_city_capture || (!ui_screenshot_path.empty() && !launch_arguments.value(L"--capture-pitch=").empty()) ? camera.pitch : 0.64) :
            (catalog_visual_capture || japan_night_showcase || pv_city_showcase) ? camera.pitch :
            visual_scene == L"terrain-showcase" ? 0.44 : 0.72;
        camera.distance = std::max(8.0, camera.world_height * 1.8);
        if ((playable_city_capture || !ui_screenshot_path.empty() || pv_city_showcase) &&
            !launch_arguments.value(L"--capture-pitch=").empty())
            camera.allow_horizon = true;
        if (playable_city_capture || !ui_screenshot_path.empty() || pv_city_showcase) {
            // HUD XYZ denotes the eye, whereas legacy capture-x/z denotes
            // the orbit target. Translate the target after all view presets
            // and horizon limits have been applied so the eye is exact.
            const std::array<std::wstring, 3U> eye_text{
                launch_arguments.value(L"--capture-eye-x="),
                launch_arguments.value(L"--capture-eye-y="),
                launch_arguments.value(L"--capture-eye-z=")};
            const auto supplied = std::count_if(eye_text.begin(), eye_text.end(),
                [](const auto& text) { return !text.empty(); });
            if (supplied != 0) {
                if (supplied != 3)
                    throw std::runtime_error("capture eye requires x, y and z together");
                std::array<double, 3U> requested{};
                for (std::size_t axis = 0U; axis < requested.size(); ++axis) {
                    std::size_t consumed{};
                    requested[axis] = std::stod(eye_text[axis], &consumed);
                    if (consumed != eye_text[axis].size() ||
                        !std::isfinite(requested[axis]) || std::abs(requested[axis]) > 100000.0)
                        throw std::runtime_error("capture eye outside supported range");
                }
                const auto eye = camera.eye_position();
                camera.center_x += requested[0] - eye[0];
                camera.target_height += requested[1] - eye[1];
                camera.center_y += requested[2] - eye[2];
            }
        }
        const bool capture_eye_locked = playable_city_capture &&
            (!city_capture_sequence.empty() || !launch_arguments.value(L"--capture-eye-x=").empty());
        bool capture_sequence_dof=false;
        if(quality_building_reference && quality_reference_view!=L"entry"){
            const double aspect=static_cast<double>(window.width())/std::max(1U,window.height());
            // Keep the close development view, widening only when the actual
            // specimen (including a broad shop's complete lot) would be cropped.
            for(unsigned fit=0;fit<40U;++fit){
                const auto clip=camera.clip_rows(aspect);bool complete=true;
                for(const auto& vertex:authored_building_mesh.vertices){
                    const double x=vertex.position[0]-camera.center_x,y=vertex.position[1],z=vertex.position[2]-camera.center_y;
                    const double w=clip[12]*x+clip[13]*y+clip[14]*z+clip[15];
                    if(w<=0){complete=false;break;}
                    const double px=(clip[0]*x+clip[1]*y+clip[2]*z+clip[3])/w;
                    const double py=(clip[4]*x+clip[5]*y+clip[6]*z+clip[7])/w;
                    if(std::abs(px)>=.94 || std::abs(py)>=.94){complete=false;break;}
                }
                if(complete)break;
                camera.world_height*=1.06;camera.distance=camera.world_height*1.8;
            }
        }
        if(quality_building_reference && quality_reference_view==L"entry") {
            camera.world_height=std::max(4.8,camera.world_height*.58);
            camera.target_height=1.30;camera.distance=camera.world_height*1.8;
        }
        if(quality_building_reference) {
            // Optional exact camera for fair revision-pair captures. Applied after fit.
            const auto set_reference_value=[&](const wchar_t* option,double& target) {
                const auto value=launch_arguments.value(option);if(value.empty())return;
                std::size_t parsed=0;const double number=std::stod(value,&parsed);
                if(parsed!=value.size() || !std::isfinite(number))throw std::runtime_error("invalid reference camera number");
                target=number;
            };
            set_reference_value(L"--quality-camera-height=",camera.world_height);
            set_reference_value(L"--quality-camera-pitch=",camera.pitch);
            set_reference_value(L"--quality-camera-yaw=",camera.yaw);
            set_reference_value(L"--quality-camera-target-height=",camera.target_height);
            if(camera.world_height<=0 || camera.pitch<0 || camera.pitch>1.56)
                throw std::runtime_error("reference camera is outside valid height/pitch range");
            camera.distance=camera.world_height*1.8;
        }
        if (quality_lit && quality_track_view.empty()) {
            // Match the track close view's approximate vertical span at its target.
            camera.projection = graphics::CameraProjection::Perspective;
            if (quality_index<2) {
                camera.world_height = 8.0;
                camera.distance = 14.4;
            }
            camera.vertical_fov = 2.0 * std::atan(camera.world_height / (2.0 * camera.distance));
        }
        if (has_quality_scene) {
            camera.projection=graphics::CameraProjection::Perspective; camera.allow_horizon=true;
            const auto& lo=quality_scene.minimum; const auto& hi=quality_scene.maximum;
            const double dx=hi[0]-lo[0], dy=hi[1]-lo[1], dz=hi[2]-lo[2];
            const double aspect=static_cast<double>(window.width())/std::max(1U,window.height());
            camera.center_x=(lo[0]+hi[0])*.5; camera.target_height=(lo[1]+hi[1])*.5; camera.center_y=(lo[2]+hi[2])*.5;
            camera.yaw=.75; camera.pitch=std::numbers::pi/2.-35.*std::numbers::pi/180.;
            camera.vertical_fov=std::numbers::pi/3.;
            const double half_angle=std::atan(std::tan(camera.vertical_fov*.5)*std::min(1.,aspect));
            const double radius=std::max(1.,std::sqrt(dx*dx+dy*dy+dz*dz)*.5);
            camera.distance=radius/std::sin(half_angle)*1.1;
            if (quality_scene.camera=="top") {
                camera.yaw=0.; camera.pitch=.001;
                camera.distance=std::hypot(dx,dz)*.5/std::tan(half_angle)*1.15+dy*.5;
            } else if (quality_scene.camera=="side") { camera.yaw=0.; camera.pitch=1.4; }
            else if (quality_scene.camera=="low") { camera.yaw=.75; camera.pitch=1.48; }
            else if (quality_scene.camera=="head") {
                double heading=quality_scene.head_heading;
                double visible_length=quality_scene.visible_length;
                if (quality_scene.has_head) {
                    camera.center_x=quality_scene.head_x; camera.center_y=quality_scene.head_z;
                    camera.target_height=quality_scene.head_height+1.8;
                } else {
                    const auto& path=quality_scene.tracks.front().points;
                    double s=rail_path_length(path)*.5; std::size_t i=1;
                    for (;i+1<path.size();++i) { const double segment=std::hypot(path[i].x-path[i-1].x,path[i].y-path[i-1].y); if (s<=segment) break; s-=segment; }
                    const auto a=path[i-1],b=path[i]; const double segment=std::hypot(b.x-a.x,b.y-a.y);
                    const double t=std::clamp(s/segment,0.,1.);
                    camera.center_x=a.x+(b.x-a.x)*t; camera.center_y=a.y+(b.y-a.y)*t;
                    camera.target_height=terrain_heightfield.sample_render_height(camera.center_x,camera.center_y)+(quality_scene.tracks.front().structure=="ground"?0.:7.)+1.8;
                    heading=std::atan2(b.y-a.y,b.x-a.x); visible_length=rail_path_length(path);
                }
                camera.yaw=std::atan2(-std::cos(heading),-std::sin(heading)); camera.pitch=1.48;
                camera.vertical_fov=std::numbers::pi/6.;
                camera.distance=quality_scene.has_head ? std::clamp(visible_length/(2.*std::tan(camera.vertical_fov*.5))*1.4,12.,60.) :
                    std::max(12.,visible_length/(2.*std::tan(camera.vertical_fov*.5))*1.4);
            } else if (quality_scene.camera=="direct") {
                const auto& v=quality_scene.direct;
                const double vx=v[3]-v[0],vy=v[4]-v[1],vz=v[5]-v[2];
                camera.distance=std::hypot(std::hypot(vx,vz),vy);
                if (camera.distance<.01 || v[6]<1. || v[6]>=179.) throw std::runtime_error("invalid direct scene camera");
                camera.center_x=v[3]; camera.target_height=v[4]; camera.center_y=v[5];
                camera.yaw=std::atan2(vx,vz); camera.pitch=std::acos(std::clamp(-vy/camera.distance,-1.,1.));
                camera.vertical_fov=v[6]*std::numbers::pi/180.;
            }
            if (quality_scene.camera!="direct") camera.distance*=quality_scene.distance_scale;
            camera.world_height=2.*camera.distance*std::tan(camera.vertical_fov*.5);
        }
        const auto capture_preset_camera = camera;
        const auto capture_default_hour = forced_time_of_day;
        auto capture_shot_started = std::chrono::steady_clock::now();
        const auto apply_city_capture_camera = [&](const CityCaptureCamera& shot) {
            forced_time_of_day = shot.hour >= 0 ? std::optional<float>{static_cast<float>(shot.hour)} : capture_default_hour;
            capture_shot_started = std::chrono::steady_clock::now();
            capture_sequence_dof=shot.dof;
            if (shot.preset_camera) {
                camera = capture_preset_camera;
                playable_city_capture_path = shot.path;
                return;
            }
            camera.projection = graphics::CameraProjection::Perspective;
            camera.world_height = shot.height;
            camera.yaw = shot.yaw;
            camera.pitch = shot.pitch;
            camera.vertical_fov = shot.fov;
            camera.allow_horizon = true;
            const auto eye = camera.eye_position();
            camera.center_x += shot.x - eye[0];
            camera.target_height += shot.y - eye[1];
            camera.center_y += shot.z - eye[2];
            playable_city_capture_path = shot.path;
        };
        if (!city_capture_sequence.empty()) apply_city_capture_camera(city_capture_sequence.front());
        if(cities2_scene)camera=cities2_scene->camera;
        app::TrainSelection train_selection;
        std::uint64_t uploaded_train_selection_revision = 0U;
        std::optional<app::TrainIdentity> train_cab_identity;
        struct ResolvedSelectedTrain {
            const rail::RailVehicleRuntime* runtime = nullptr;
            std::size_t index = 0U;
        };
        const auto resolve_train_identity = [&](const app::TrainIdentity& identity)
            -> std::optional<ResolvedSelectedTrain> {
            const auto* runtime = identity.authored ? rail_vertical_slice.train_vehicle_runtime() :
                &generic_rail_vehicle_runtime;
            if (runtime == nullptr || runtime->binding_revision() != identity.binding_revision ||
                (identity.authored && (!rail_vertical_slice.train_visible() ||
                    rail_vertical_slice.train_binding_revision() != identity.authored_revision))) return {};
            const auto service = std::find_if(rail_network.services().begin(), rail_network.services().end(),
                [&](const auto& value) { return value.id == identity.service_id; });
            if (service == rail_network.services().end() || service->state != rail::RailOperatingState::Active ||
                service->assigned_trainsets == 0U) return {};
            const auto poses = runtime->poses();
            const auto i = identity.vehicle_index;
            if (i < poses.size() && i < runtime->states().size()) {
                const auto& pose = poses[i];
                const auto status = runtime->states()[i].status;
                if (pose.service_id == identity.service_id && pose.trainset_index == identity.trainset_index &&
                    pose.valid && (status == rail::RailVehicleStatus::Running || status == rail::RailVehicleStatus::Dwelling ||
                        status == rail::RailVehicleStatus::SignalHeld)) return ResolvedSelectedTrain{runtime, i};
            }
            return {};
        };
        const auto identity_for_train = [&](const rail::RailVehicleRuntime& runtime,
            const rail::RailVehiclePose& pose, bool authored,
            std::size_t vehicle_index = std::numeric_limits<std::size_t>::max()) {
            if (vehicle_index == std::numeric_limits<std::size_t>::max()) {
                const auto poses = runtime.poses();
                const auto found = std::find_if(poses.begin(), poses.end(), [&](const auto& candidate) {
                    return candidate.service_id == pose.service_id && candidate.trainset_index == pose.trainset_index;
                });
                vehicle_index = static_cast<std::size_t>(found - poses.begin());
            }
            return app::TrainIdentity{pose.service_id, pose.trainset_index, runtime.binding_revision(),
                authored ? rail_vertical_slice.train_binding_revision() : 0U, authored, vehicle_index};
        };
        const auto mtpx_service = [&](rail::RailServiceId id) -> const rail::RailService* {
            if (!mtpx_meshes_loaded) return nullptr;
            const auto services = rail_network.services();
            const auto found = std::find_if(services.begin(), services.end(), [id](const auto& service) {
                return service.id == id && service.type != rail::RailServiceType::Freight &&
                    service.vehicle_asset == assets::AssetRevision{} &&
                    rail::rail_vehicle_uses_mtpx_kit(service.vehicle_type);
            });
            return found == services.end() ? nullptr : &*found;
        };
        const auto visit_selected_train_boxes = [&](const ResolvedSelectedTrain& selected_train,
            bool authored, double interpolation, const graphics::RoadRenderBounds* bounds,
            auto&& visitor) {
            graphics::RailTrainElevationResolver elevations(rail_network, &terrain_heightfield, bounds);
            constexpr std::array<double, rail::default_rail_car_count> generic_lengths{19.35,19.35,19.35};
            if (authored) {
                std::vector<double> lengths;
                lengths.reserve(rail_vertical_slice.train_document().cars.size());
                for (const auto& car : rail_vertical_slice.train_document().cars) lengths.push_back(car.length);
                app::visit_train_car_boxes(rail_network, *selected_train.runtime, selected_train.index,
                    lengths, elevations, interpolation, bounds, visitor);
            } else if (const auto* service = mtpx_service(selected_train.runtime->poses()[selected_train.index].service_id)) {
                std::array<double, 10> lengths;
                lengths.fill(rail::mtpx_car_body_metres);
                app::visit_train_car_boxes(rail_network, *selected_train.runtime, selected_train.index,
                    std::span(lengths).first(rail::mtpx_formation_cars(*service)),
                    elevations, interpolation, bounds, visitor,
                    rail::mtpx_car_pitch_metres - rail::mtpx_car_body_metres);
            } else app::visit_train_car_boxes(rail_network, *selected_train.runtime, selected_train.index,
                generic_lengths, elevations, interpolation, bounds, visitor);
        };
        bool train_cab_view = false;
        graphics::RoadCamera train_cab_return_camera = camera;
        std::optional<rail::RailVehiclePose> train_cab_previous_pose;
        std::optional<rail::RailVehiclePose> train_cab_current_pose;
        std::optional<rail::RailVehiclePose> train_cab_previous_eye_pose;
        std::optional<rail::RailVehiclePose> train_cab_current_eye_pose;
        double train_cab_speed_kmh = 0.0;
        const auto train_visual_length = [&](rail::RailServiceId service_id) {
            const auto& cars = rail_vertical_slice.train_document().cars;
            if (rail_vertical_slice.train_visible() &&
                rail_vertical_slice.train_document().service_id == service_id &&
                !cars.empty()) {
                return rail::train_formation_body_span(rail_vertical_slice.train_document());
            }
            if (const auto* service = mtpx_service(service_id))
                return (rail::mtpx_formation_cars(*service) - 1U) * rail::mtpx_car_pitch_metres +
                    rail::mtpx_car_body_metres;
            return rail::default_rail_service_body_span;
        };
        const auto select_cab_pose = [&]() -> std::optional<rail::RailVehiclePose> {
            // Once entered, a cab follows one physical consist. A deleted or
            // rebound train must end this view instead of jumping to another.
            const auto identity = train_cab_view && train_cab_identity ? train_cab_identity :
                train_selection.current();
            if (identity) {
                const auto train = resolve_train_identity(*identity);
                return train ? std::optional{train->runtime->poses()[train->index]} : std::nullopt;
            }
            const auto authored = rail_vertical_slice.train_poses();
            const auto generic = generic_rail_vehicle_runtime.poses();
            const auto find_pose = [](std::span<const rail::RailVehiclePose> poses,
                                      rail::RailServiceId service_id) {
                return std::find_if(poses.begin(), poses.end(), [service_id](
                    const rail::RailVehiclePose& pose) {
                    return pose.valid && (service_id == 0U || pose.service_id == service_id);
                });
            };
            // Honour the service selected in the line manager before falling
            // back to another line.  The authored and default three-car
            // fleets are both real RailVehicleRuntime poses and must therefore
            // both be eligible for V/cab view.
            if (managed_rail_service != 0U) {
                const auto selected_authored = find_pose(authored, managed_rail_service);
                if (selected_authored != authored.end()) return *selected_authored;
                const auto selected_generic = find_pose(generic, managed_rail_service);
                if (selected_generic != generic.end()) return *selected_generic;
            }
            const auto any_authored = find_pose(authored, 0U);
            if (any_authored != authored.end()) return *any_authored;
            const auto any_generic = find_pose(generic, 0U);
            return any_generic == generic.end() ? std::optional<rail::RailVehiclePose>{} :
                std::optional<rail::RailVehiclePose>{*any_generic};
        };
        const auto select_leading_cab_pose = [&](const rail::RailVehiclePose& base) -> rail::RailVehiclePose {
            const auto* authored_runtime = rail_vertical_slice.train_vehicle_runtime();
            const bool authored = authored_runtime != nullptr && rail_vertical_slice.train_visible() &&
                rail_vertical_slice.visible_train_service_id() == base.service_id;
            const auto identity = train_cab_view && train_cab_identity ? train_cab_identity :
                identity_for_train(authored ? *authored_runtime : generic_rail_vehicle_runtime, base, authored);
            if (identity) {
                if (const auto train = resolve_train_identity(*identity)) {
                    if (const auto cab = train->runtime->leading_cab_pose(
                            rail_network, train->index, train_visual_length(base.service_id)))
                        return *cab;
                }
            }
            return base;
        };
        auto effective_visual_tuning = visual_tuning;
        auto visual_road_band = graphics::VisualDetailBand::Near;
        auto visual_building_band = graphics::VisualDetailBand::Near;
        app::InterchangeAccess interchange_access;
        std::optional<std::array<std::uint64_t, 3U>> interchange_access_key;
        std::vector<double> chunk_interchange_access;
        float active_detail_density = visual_tuning.get(graphics::VisualTuningId::NearDetailDensity);
        auto active_detail_layer = graphics::GrowableMeshLayer::NearDetails;
        auto active_base_layer = graphics::GrowableMeshLayer::CompactBase;
        const auto body_focus_radius_for_tuning = [&](const graphics::VisualTuningValues& tuning) {
            const bool photo=photo_mode || shipping_settings.graphics==shipping::GraphicsPreset::Cinematic ||
                tuning.get(graphics::VisualTuningId::RenderPurpose)>=3.F;
            return !photo&&tuning.get(graphics::VisualTuningId::GpuMaterialQualityLimit)<.5F ?
                512.0*std::clamp(static_cast<double>(tuning.get(graphics::VisualTuningId::GpuNearRadiusLimit)),.5,1.0):512.0;
        };
        double active_body_focus_radius=body_focus_radius_for_tuning(visual_tuning);
        const auto visual_road_lod_for_camera = [&](double world_height,
            [[maybe_unused]] graphics::CorridorRenderLod previous = graphics::CorridorRenderLod::Near) {
            const auto pixels = graphics::visual_detail_feature_pixels(0.08,
                static_cast<unsigned>(window.height()), camera.distance, camera.vertical_fov,
                world_height, camera.projection == graphics::CameraProjection::Perspective);
            visual_road_band = graphics::visual_detail_band(pixels, visual_road_band, effective_visual_tuning);
            return graphics::corridor_lod_for_visual_detail(visual_road_band);
        };
        const auto use_retained_road_lods = [&] { return road_source.segments().size() >= 8192U; };
        active_road_lod = visual_road_lod_for_camera(camera.world_height);
        const auto base_road_lod = [&] {
            return use_retained_road_lods() ? graphics::CorridorRenderLod::Far : active_road_lod;
        };
        (void)road_cache.set_detail_level(base_road_lod());
        renderer.reset_road_lod(base_road_lod());
        struct RoadLodCorridorSnapshot {
            transport::RoadSegmentId segment_id = 0U;
            corridor::RuntimeCorridorType runtime{};
            bool use_runtime_simulation = true;
        };
        struct RoadLodSceneSnapshot {
            transport::RoadNetworkSource roads;
            terrain::TerrainPersistentState terrain;
            std::vector<RoadLodCorridorSnapshot> corridors;
            std::vector<graphics::RoadDrivewayAccess> driveway_accesses;
        };
        std::shared_ptr<const RoadLodSceneSnapshot> road_lod_scene;
        std::optional<std::array<double, 2>> retained_road_center;
        std::array<std::vector<const graphics::RoadRenderPage*>, 3> retained_road_upload_pages;
        std::array<bool, 3> retained_road_attribute_refresh{};
        constexpr double retained_road_draw_radius = 640.0;
        constexpr double retained_road_pan_margin = 128.0;
        using InitialRoadLods = std::array<std::optional<app::HachiyoRoadPackage>, 2>;
        std::future<InitialRoadLods> initial_road_lod_read;
        InitialRoadLods initial_road_lods;
        std::array<bool, 2> using_initial_road_lod{};
        std::array<bool, 2> initial_road_lod_rejected{};
        std::chrono::steady_clock::time_point initial_road_idle_since{};
        std::uint64_t initial_road_lod_signature = 0U;
        std::uint64_t initial_road_lod_stamp = 0U, initial_road_lod_terrain_hash = 0U;
        std::uint64_t initial_road_lod_driveways = 0U, initial_road_lod_tuning = 0U;
        std::uint64_t initial_road_lod_edit_generation = 0U;
        const auto initial_road_lod_content_valid = [&] {
            return initial_road_lod_stamp == road_source.committed_change_stamp() &&
                initial_road_lod_terrain_hash == terrain_heightfield.render_content_hash() &&
                initial_road_lod_driveways == city_driveway_revision &&
                initial_road_lod_tuning == graphics::city_detail_tuning_revision() &&
                initial_road_lod_edit_generation == metro_edit_generation;
        };
        const auto initial_road_lod_in_range = [&](double x, double z) {
            return std::hypot(x - app::hachiyo_initial_road_x, z - app::hachiyo_initial_road_z) +
                retained_road_draw_radius + retained_road_pan_margin <= app::hachiyo_initial_road_radius;
        };
        const auto road_lod_content_signature = [&] {
            std::uint64_t hash = road_source_content_hash();
            hash ^= metro_edit_generation + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
            hash ^= terrain_heightfield.config().seed;
            hash ^= static_cast<std::uint64_t>(terrain_heightfield.config().fixture) << 56U;
            hash ^= graphics::city_detail_tuning_revision();
            for (const auto& access : city_driveway_accesses) {
                hash ^= access.segment_id + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
                for (double value : {access.center.x, access.center.y, access.width})
                    hash ^= std::bit_cast<std::uint64_t>(value) + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
            }
            for (const auto& binding : corridor_runtime.bindings()) {
                const auto runtime_hash = binding.runtime == nullptr ? 0U : binding.runtime->content_hash;
                hash ^= binding.segment_id + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
                hash ^= runtime_hash + (binding.use_runtime_simulation ? 0xA0761D6478BD642FULL : 0U);
            }
            return hash;
        };
        const bool megacity_road_lod_profile = playable_city_blueprint &&
            playable_city_blueprint->config.target_population >= 5'000'000U;
        const auto retire_road_cpu_cache = [&](std::unique_ptr<graphics::RoadRenderPageCache>& cache) {
            if (!cache) return;
            // Rejected Near LODs can own gigabytes of CPU vectors. Their
            // destruction is not a rendering operation: never charge all of
            // those frees to the frame which detects a GPU capacity rejection.
            std::shared_ptr<graphics::RoadRenderPageCache> retired(std::move(cache));
            road_lod_prewarm_jobs.submit_named("retire road LOD CPU mesh",
                [retired = std::move(retired)] {});
        };
        const auto cancel_road_lod_prewarm = [&] {
            road_lod_scene.reset();
            ++road_lod_generation;
            ++metro_overview_generation;
            for (auto& ready : ready_road_lods) retire_road_cpu_cache(ready);
            retained_road_center.reset();
            for (auto& pages : retained_road_upload_pages) pages.clear();
            retained_road_attribute_refresh.fill(false);
            ready_road_lod_gpu.fill(false);
            road_lod_retry_after_frame.fill(0U);
            road_lod_capacity_rejections.fill(0U);
            road_lod_suppressed_signatures.fill(0U);
            renderer.cancel_staged_road_lods();
            for (auto& ready : ready_metro_overviews) ready.reset();
            ready_metro_overview_hashes.fill(0U);
            ready_metro_overview_gpu.fill(false);
            staged_metro_overview_owner.reset();
            staged_metro_overview_request_hash = 0U;
            staged_metro_overview_content_hash = 0U;
            metro_overview_retry_after_frame.fill(0U);
            metro_overview_capacity_rejections.fill(0U);
            metro_overview_suppressed_hashes.fill(0U);
            {
                std::scoped_lock lock(road_lod_prewarm_mutex);
                pending_metro_overview_request.reset();
                completed_metro_overviews.clear();
            }
            renderer.cancel_staged_metro_overview();
        };
        const auto capture_road_lod_scene = [&]() -> std::shared_ptr<const RoadLodSceneSnapshot> {
            if (road_lod_scene) return road_lod_scene;
            auto scene = std::make_shared<RoadLodSceneSnapshot>();
            scene->roads = road_source;
            scene->terrain = terrain_heightfield.capture_persistent_state();
            scene->driveway_accesses = city_driveway_accesses;
            scene->corridors.reserve(corridor_runtime.bindings().size());
            for (const auto& binding : corridor_runtime.bindings()) {
                if (binding.runtime == nullptr) continue;
                scene->corridors.push_back({binding.segment_id, *binding.runtime,
                    binding.use_runtime_simulation});
            }
            road_lod_scene = std::move(scene);
            return road_lod_scene;
        };
        // Render-only baked Far pages bridge startup while the fully editable
        // page cache is rebuilt on a worker. Scene edits invalidate the bridge.
        struct InitialRoadBuild {
            std::mutex mutex;
            std::unique_ptr<graphics::RoadRenderPageCache> cache;
            std::string error;
            bool done = false;
            std::uint64_t road_stamp = 0U, terrain_hash = 0U, driveway_revision = 0U, edit_generation = 0U, tuning = 0U, signature = 0U;
        };
        std::shared_ptr<InitialRoadBuild> initial_road_build;
        std::optional<app::HachiyoRoadPackage> initial_road_pages;
        std::optional<std::uint64_t> initial_road_package_key;
        // Capture before the HUD becomes interactive, not on the first zoom.
        // Edits/load cancel the scene; all camera-only LOD requests share it.
        road_lod_signature = road_lod_content_signature();
        (void)capture_road_lod_scene();
        const auto schedule_road_lod_prewarm = [&](graphics::CorridorRenderLod lod) {
            const auto lod_index = road_lod_index(lod);
            const bool retained = use_retained_road_lods();
            if (lod == base_road_lod() || road_lod_in_flight.has_value() ||
                ready_road_lods[lod_index] != nullptr ||
                road_lod_suppressed_signatures[lod_index] == road_lod_signature) return;
            if (retained) {
                road_lod_scene.reset();
                road_lod_signature = road_lod_content_signature();
            }
            const auto scene = capture_road_lod_scene();
            const auto generation = road_lod_generation;
            const auto page_size = road_cache.page_size();
            const auto tuning = graphics::city_detail_tuning_revision();
            road_lod_in_flight = lod;
            road_lod_in_flight_generation = generation;
            road_lod_prewarm_jobs.submit_named("road/overview prewarm", [
                generation, lod, page_size, scene, tuning, retained,
                &road_lod_prewarm_mutex, &completed_road_lods]() mutable {
                CompletedRoadLod completed{};
                completed.generation = generation;
                completed.lod = lod;
                try {
                    const graphics::CityDetailTuningScope tuning_scope(tuning);
                    terrain::TerrainHeightfield terrain_snapshot(scene->terrain.config);
                    std::string terrain_error;
                    if (!terrain_snapshot.restore_persistent_state(scene->terrain, &terrain_error))
                        throw std::runtime_error("road LOD terrain snapshot invalid: " + terrain_error);
                    std::vector<transport::RoadSegmentCorridorBinding> bindings;
                    bindings.reserve(scene->corridors.size());
                    for (const auto& binding : scene->corridors) {
                        bindings.push_back({binding.segment_id, &binding.runtime,
                            binding.use_runtime_simulation});
                    }
                    auto cache = std::make_unique<graphics::RoadRenderPageCache>(page_size);
                    if (retained) cache->compact_retained_geometry();
                    cache->set_terrain(&terrain_snapshot);
                    cache->set_corridor_bindings(bindings);
                    cache->set_driveway_accesses(scene->driveway_accesses);
                    (void)cache->set_detail_level(lod);
                    cache->mark_all_dirty(scene->roads);
                    constexpr std::size_t retained_road_build_workers = 4U;
                    (void)cache->rebuild_geometry(scene->roads, nullptr,
                        retained ? retained_road_build_workers : 0U);
                    completed.cache = std::move(cache);
                } catch (const std::exception& exception) {
                    completed.error = exception.what();
                }
                std::scoped_lock lock(road_lod_prewarm_mutex);
                completed_road_lods.push_back(std::move(completed));
            });
        };
        const auto refresh_road_lod_prewarm = [&](graphics::CorridorRenderLod desired_lod,
            bool road_geometry_changed, bool road_selected) {
            const bool retained = use_retained_road_lods();
            if (initial_road_lod_read.valid() &&
                initial_road_lod_read.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                auto packages = initial_road_lod_read.get();
                if (initial_road_lod_content_valid() && packages[0] && packages[1] &&
                    initial_road_lod_signature == road_lod_content_signature()) {
                    initial_road_lods = std::move(packages);
                    core::log_format(core::LogLevel::Info, "Hachiyo first zoom road packages loaded: Near={} Medium={}",
                        initial_road_lods[0]->views.size(), initial_road_lods[1]->views.size());
                }
            }
            if (initial_road_lods[0] && (!initial_road_lod_content_valid() ||
                ((road_geometry_changed || city_driveway_accesses_dirty) &&
                    initial_road_lod_signature != road_lod_content_signature()))) {
                cancel_road_lod_prewarm();
                auto expired = std::make_shared<InitialRoadLods>(std::move(initial_road_lods));
                initial_road_lods = {};
                using_initial_road_lod.fill(false);
                road_lod_prewarm_jobs.submit_named("retire baked road LODs", [expired] {});
            }
            const bool local_startup_roads = (initial_road_lods[0] || initial_road_lod_read.valid()) &&
                !initial_road_lod_rejected[0] && !initial_road_lod_rejected[1] &&
                initial_road_lod_content_valid() && !road_selected &&
                !(transport_view && transport_view_mode >= 4U) &&
                weather_state != graphics::WeatherState::Snow && snow_cover.amount() <= .01 &&
                initial_road_lod_in_range(std::round(camera.center_x / retained_road_pan_margin) * retained_road_pan_margin,
                    std::round(camera.center_y / retained_road_pan_margin) * retained_road_pan_margin);
            road_lod_suppressed_signatures[road_lod_index(desired_lod)]=0U;
            // Ordinary edits are forwarded to completed retained caches.
            // A loader job has an immutable snapshot and must be discarded
            // if road content changes before it has finished building.
            const auto signature = retained && !road_lod_in_flight ?
                road_lod_signature : road_lod_content_signature();
            if (signature != road_lod_signature) {
                road_lod_signature = signature;
                if (retained) {
                    ++road_lod_generation;
                    road_lod_scene.reset();
                } else cancel_road_lod_prewarm();
            }
            std::deque<CompletedRoadLod> completed;
            {
                std::scoped_lock lock(road_lod_prewarm_mutex);
                completed.swap(completed_road_lods);
            }
            for (auto& result : completed) {
                if (road_lod_in_flight == result.lod &&
                    road_lod_in_flight_generation == result.generation) {
                    road_lod_in_flight.reset();
                }
                if (result.generation != road_lod_generation) {
                    retire_road_cpu_cache(result.cache);
                    continue;
                }
                if (!result.error.empty() || result.cache == nullptr) {
                    core::log_format(core::LogLevel::Warning,
                        "Road LOD prewarm failed for {}: {}", static_cast<unsigned>(result.lod), result.error);
                    continue;
                }
                result.cache->set_terrain(&terrain_heightfield);
                result.cache->set_corridor_bindings(corridor_runtime.bindings());
                const auto index = road_lod_index(result.lod);
                const bool preserve_baked = index < using_initial_road_lod.size() && using_initial_road_lod[index];
                if (retained) {
                    if (!preserve_baked) retained_road_upload_pages[index].clear();
                    retained_road_attribute_refresh[index] = true;
                    core::log_format(core::LogLevel::Info, "Retained road LOD prepared: lod={} pages={} mesh_bytes={}",
                        static_cast<unsigned>(result.lod), result.cache->pages().size(), result.cache->metrics().used_bytes);
                }
                retire_road_cpu_cache(ready_road_lods[index]);
                ready_road_lods[index] = std::move(result.cache);
                if (!preserve_baked) ready_road_lod_gpu[index] = false;
                road_lod_retry_after_frame[index] = 0U;
                road_lod_capacity_rejections[index] = 0U;
                // A cached GPU geometry set can be reused when returning to a
                // LOD, but traffic and selection are live state and must be
                // repacked from the newly completed CPU cache.
                if (!preserve_baked) renderer.invalidate_staged_road_lod_traffic(result.lod);
            }
            if (!startup_loading_active && !local_startup_roads) {
                initial_road_idle_since = {};
            }
            if (retained) {
                const bool fill_city = initial_road_idle_since != std::chrono::steady_clock::time_point{} &&
                    std::chrono::steady_clock::now() - initial_road_idle_since >= std::chrono::seconds(6);
                if (!local_startup_roads || fill_city) {
                    schedule_road_lod_prewarm(graphics::CorridorRenderLod::Medium);
                    schedule_road_lod_prewarm(graphics::CorridorRenderLod::Near);
                }
            } else if (desired_lod != active_road_lod) {
                schedule_road_lod_prewarm(desired_lod);
            } else if (!megacity_road_lod_profile &&
                active_road_lod == graphics::CorridorRenderLod::Near) {
                schedule_road_lod_prewarm(graphics::CorridorRenderLod::Medium);
            } else if (!megacity_road_lod_profile &&
                active_road_lod == graphics::CorridorRenderLod::Medium) {
                schedule_road_lod_prewarm(graphics::CorridorRenderLod::Far);
            } else if (!megacity_road_lod_profile) {
                schedule_road_lod_prewarm(graphics::CorridorRenderLod::Medium);
            }
        };
        const auto capture_metro_overview_facilities = [&] {
            std::vector<graphics::MetroOverviewStructure> structures;
            if (visual_scene == L"terrain-showcase") return structures;
            structures.reserve(utility_facility_placements.size());
            // Facility meshes are cached later in the presentation pipeline;
            // retain their declared dimensions until physical bounds are available.
            for (const auto& facility : utility_facility_placements) {
                double height = 14.0;
                switch (facility.kind) {
                case ui::UtilityFacilityKind::WaterPlant: height = 9.0; break;
                case ui::UtilityFacilityKind::WaterTowerSmall: height = 14.0; break;
                case ui::UtilityFacilityKind::WaterTowerMedium: height = 24.0; break;
                case ui::UtilityFacilityKind::WaterTowerLarge: height = 36.0; break;
                case ui::UtilityFacilityKind::SewagePlant: height = 25.0; break;
                case ui::UtilityFacilityKind::SewagePlantCompact: height = 8.0; break;
                case ui::UtilityFacilityKind::OilPowerPlant: height = 40.0; break;
                case ui::UtilityFacilityKind::Landfill: height = 5.0; break;
                case ui::UtilityFacilityKind::WasteIncinerator: height = 90.2; break;
                case ui::UtilityFacilityKind::RecyclingCenter: height = 12.0; break;
                case ui::UtilityFacilityKind::WellPump: height = 4.1; break;
                case ui::UtilityFacilityKind::SewageLiftStation: height = 4.2; break;
                case ui::UtilityFacilityKind::PocketPark: height = 3.5; break;
                case ui::UtilityFacilityKind::StationPlaza: height = 4.0; break;
                case ui::UtilityFacilityKind::DistrictPark: height = 3.5; break;
                case ui::UtilityFacilityKind::DisasterPark: height = 4.1; break;
                case ui::UtilityFacilityKind::MegaSolar: height = 7.5; break;
                case ui::UtilityFacilityKind::WindTurbine: height = 44.0; break;
                case ui::UtilityFacilityKind::LargeWindTurbine: height = 124.0; break;
                case ui::UtilityFacilityKind::NuclearPowerPlant: height = 46.0; break;
                case ui::UtilityFacilityKind::RadioMast: height = 30.0; break;
                case ui::UtilityFacilityKind::TelecomTower: height = 65.0; break;
                case ui::UtilityFacilityKind::ServerFarm: height = 27.0; break;
                }
                structures.push_back({facility.x, facility.z, facility.width, facility.depth,
                    facility.rotation, height,
                    facility.id ^ (static_cast<std::uint64_t>(facility.kind) << 56U),
                    static_cast<std::uint8_t>(building::BuildingUse::Industrial)});
            }
            return structures;
        };
        const auto metro_overview_request_hash = [&](graphics::MetroZoomBand band,
            transport::RoadWorldPosition center,
            std::optional<transport::RoadWorldPosition> rock_focus) {
            auto hash = metro_edit_generation ^ road_source_content_hash() ^ rail_network.state_hash();
            hash ^= terrain_heightfield.config().seed;
            hash ^= static_cast<std::uint64_t>(terrain_heightfield.config().fixture);
            hash ^= static_cast<std::uint64_t>(band) << 8U;
            hash ^= static_cast<std::uint64_t>(graphics::metro_overview_width_class(band));
            hash ^= static_cast<std::uint64_t>(std::llround(center.x));
            hash ^= static_cast<std::uint64_t>(std::llround(center.y)) << 1U;
            if (rock_focus) {
                hash ^= 0x524F434B464F4355ULL;
                const auto mix_focus = [&](double coordinate) {
                    auto value = static_cast<std::uint64_t>(std::llround(coordinate));
                    value = (value ^ (value >> 30U)) * 0xbf58476d1ce4e5b9ULL;
                    value = (value ^ (value >> 27U)) * 0x94d049bb133111ebULL;
                    hash ^= (value ^ (value >> 31U)) + 0x9e3779b97f4a7c15ULL +
                        (hash << 6U) + (hash >> 2U);
                };
                mix_focus(rock_focus->x);
                mix_focus(rock_focus->y);
            }
            hash ^= water_geography.state_hash();
            if (band >= graphics::MetroZoomBand::District || rock_focus)
                hash ^= metro_structure_generation + 0xD6E8FEB86659FD93ULL;
            return hash;
        };
        const auto drain_metro_overview_prewarm = [&] {
            std::deque<CompletedMetroOverview> completed;
            {
                std::scoped_lock lock(road_lod_prewarm_mutex);
                completed.swap(completed_metro_overviews);
            }
            for (auto& result : completed) {
                if (result.generation != metro_overview_generation) continue;
                if (!result.error.empty() || result.mesh == nullptr) {
                    core::log_format(core::LogLevel::Warning,
                        "Metro overview prewarm failed: {}", result.error);
                    continue;
                }
                const auto index = metro_band_index(result.band);
                ready_metro_overview_hashes[index] = result.request_hash;
                ready_metro_overview_gpu[index] = false;
                ready_metro_overviews[index] = std::move(result.mesh);
                metro_overview_retry_after_frame[index] = 0U;
                metro_overview_capacity_rejections[index] = 0U;
                if (metro_overview_suppressed_hashes[index] != result.request_hash)
                    metro_overview_suppressed_hashes[index] = 0U;
            }
        };
        double metro_snapshot_frame_ms=0.0;
        const auto schedule_metro_overview_prewarm = [&](graphics::MetroZoomBand band,
            transport::RoadWorldPosition center, std::uint64_t request_hash,
            std::optional<transport::RoadWorldPosition> rock_focus) {
            const auto index = metro_band_index(band);
            if (ready_metro_overviews[index] != nullptr &&
                ready_metro_overview_hashes[index] == request_hash) return;
            {
                std::scoped_lock lock(road_lod_prewarm_mutex);
                if ((metro_overview_active_request_hash == request_hash &&
                        metro_overview_active_generation == metro_overview_generation) ||
                    (pending_metro_overview_request.has_value() &&
                        pending_metro_overview_request->request_hash == request_hash &&
                        pending_metro_overview_request->generation == metro_overview_generation)) return;
            }
            MetroOverviewRequest request{};
            request.generation = metro_overview_generation;
            request.request_hash = request_hash;
            request.band = band;
            request.center = center;
            request.rock_focus = rock_focus;
            const auto snapshot_started=std::chrono::steady_clock::now();
            // Camera/band changes only change a small request. Copy the city
            // once per actual content change, and share that immutable snapshot
            // with both the active worker and its one coalesced pending request.
            const std::array<std::uint64_t,6> scene_key{{metro_overview_generation,
                terrain_heightfield.render_content_hash(),road_source_content_hash(),
                rail_network.state_hash(),water_geography.state_hash(),metro_structure_generation}};
            if (!cached_metro_scene || cached_metro_scene_key!=scene_key) {
                auto scene=std::make_shared<MetroOverviewScene>();
                // A completed building changes only structures. Retain the
                // immutable terrain, transport and water inputs independently.
                scene->terrain=overview_terrain_snapshot.acquire(scene_key[1], [&] {
                    return terrain_heightfield.capture_persistent_state(); });
                scene->roads=overview_road_snapshot.acquire(scene_key[2], [&] { return road_source; });
                scene->rails=overview_rail_snapshot.acquire(scene_key[3], [&] {
                    return rail_network.capture_persistent_state(); });
                scene->water=overview_water_snapshot.acquire(scene_key[4], [&] { return water_geography; });
                scene->structures=overview_structure_snapshot.acquire({scene_key[0], scene_key[1], scene_key[5]}, [&] {
                    MetroOverviewStructureSource source;
                    // Tiled publication already owns exactly the model, terrain
                    // and tick used by the visible near mesh. Do not derive or
                    // copy city-sized bounds on this foreground request path.
                    if (visual_scene != L"terrain-showcase") {
                        source.buildings = overview_published_buildings ? overview_published_buildings :
                            parcel_buildings.shared_snapshot();
                        source.terrain = overview_published_terrain ? overview_published_terrain :
                            terrain_heightfield.render_world_snapshot();
                        source.tick = overview_published_buildings ? overview_published_tick : utility_tick;
                    }
                    source.catalog = overview_catalog;
                    source.asset_root = runtime_paths.asset_root;
                    if (hachiyo_city_fixture && playable_city_blueprint &&
                        playable_city_blueprint->config == app::hachiyo_city_config() && source.terrain &&
                        source.terrain->edited_page_coords().empty()) {
                        source.baked_bounds_path = runtime_paths.asset_root / "worlds/hachiyo-overview-bounds.mpx";
                        if (!playable_city_capture && startup_loading_active)
                            source.cached_bounds_path = runtime_paths.user_data_root / "cache/hachiyo-overview-bounds.mpx";
                        source.bake_bounds = launch_arguments.has_exact_flag(L"--bake-hachiyo-overview-bounds");
                    }
                    source.facilities = capture_metro_overview_facilities();
                    return source; });
                scene->aggregate_overlay=visual_scene!=L"terrain-showcase";
                cached_metro_scene=std::move(scene);
                cached_metro_scene_key=scene_key;
            }
            request.scene=cached_metro_scene;
            metro_snapshot_frame_ms+=std::chrono::duration<double,std::milli>(
                std::chrono::steady_clock::now()-snapshot_started).count();
            {
                std::scoped_lock lock(road_lod_prewarm_mutex);
                if (metro_overview_worker_running) {
                    if ((metro_overview_active_request_hash == request_hash &&
                            metro_overview_active_generation == request.generation) ||
                        (pending_metro_overview_request.has_value() &&
                            pending_metro_overview_request->request_hash == request_hash &&
                            pending_metro_overview_request->generation == request.generation)) return;
                    // Coalesce rapid zoom/edit/reset requests: at most one heavy
                    // build is active and only the latest snapshot remains queued.
                    pending_metro_overview_request = std::move(request);
                    return;
                }
                metro_overview_worker_running = true;
                metro_overview_active_request_hash = request_hash;
                metro_overview_active_generation = request.generation;
            }
            landscape_prewarm_jobs.submit_named("landscape prewarm", [
                request = std::move(request), &road_lod_prewarm_mutex,
                &completed_metro_overviews, &pending_metro_overview_request,
                &metro_overview_worker_running, &metro_overview_active_request_hash,
                &metro_overview_active_generation, &landscape_prewarm_stop, keyart_world,
                shutdown_probe_enabled]() mutable {
                const auto landscape_stop_token = landscape_prewarm_stop.get_token();
                const auto check_landscape_stop = [&] { if (landscape_stop_token.stop_requested()) throw graphics::MetroOverviewCancelled{}; };
                const auto landscape_stage = [shutdown_probe_enabled](const char* landscape_stage_name) {
                    if (shutdown_probe_enabled) { std::fprintf(stderr, "Shutdown landscape: %s\n", landscape_stage_name); std::fflush(stderr); }
                };
                const auto clear_landscape_state = [&] {
                    metro_overview_worker_running = false;
                    metro_overview_active_request_hash.reset();
                    metro_overview_active_generation = 0U;
                    pending_metro_overview_request.reset();
                };
                for (;;) {
                    CompletedMetroOverview completed{};
                    bool landscape_failed = false;
                    completed.generation = request.generation;
                    completed.request_hash = request.request_hash;
                    completed.band = request.band;
                    try {
                        check_landscape_stop();
                        const auto& scene=*request.scene;
                        landscape_stage("terrain construct begin");
                        terrain::TerrainHeightfield terrain_snapshot(scene.terrain->config);
                        landscape_stage("terrain construct end; restore begin");
                        check_landscape_stop();
                        std::string error;
                        if (!terrain_snapshot.restore_persistent_state(*scene.terrain, &error))
                            throw std::runtime_error("overview terrain snapshot invalid: " + error);
                        check_landscape_stop();
                        landscape_stage("terrain restore end; rail restore begin");
                        rail::RailNetwork rail_snapshot;
                        if (!rail_snapshot.restore_persistent_state(*scene.rails, &error))
                            throw std::runtime_error("overview rail snapshot invalid: " + error);
                        check_landscape_stop();
                        landscape_stage("rail restore end; bounds begin");
                        // Only this serial worker accesses its one-entry derived
                        // cache. Its key owns every input, including the catalog;
                        // replacing a world cannot leave references to live state.
                        struct StructureCache {
                            std::shared_ptr<const MetroOverviewStructureSource> source;
                            std::vector<graphics::MetroOverviewStructure> bounds;
                        };
                        thread_local StructureCache structure_cache;
                        const auto bounds_started = std::chrono::steady_clock::now();
                        if (structure_cache.source != scene.structures) {
                            std::vector<graphics::MetroOverviewStructure> structures;
                            const auto& source = *scene.structures;
                            if (source.buildings) {
                                std::vector<graphics::GrowableBuildingPhysicalBounds> bounds;
                                bool landscape_bounds_cancelled = false;
                                const auto revision = source.baked_bounds_path.empty() ? 0U :
                                    graphics::growable_building_body_revision(*source.buildings,
                                        source.terrain.get(), source.tick, nullptr, source.catalog.get());
                                const bool loaded = revision && !source.bake_bounds &&
                                    (app::load_hachiyo_overview_bounds(source.baked_bounds_path, revision, bounds) ||
                                        (!source.cached_bounds_path.empty() &&
                                            app::load_hachiyo_overview_bounds(source.cached_bounds_path, revision, bounds)));
                                const bool bounds_captured = loaded || graphics::capture_growable_building_physical_bounds(
                                        *source.buildings, *source.catalog, source.asset_root,
                                        source.terrain.get(), source.tick, bounds, nullptr, &error, landscape_stop_token,
                                        &landscape_bounds_cancelled);
                                if (!bounds_captured && !landscape_bounds_cancelled)
                                    throw std::runtime_error("overview building bounds invalid: " + error);
                                if (landscape_bounds_cancelled)
                                    throw graphics::MetroOverviewCancelled{};
                                check_landscape_stop();
                                if (loaded) core::log(core::LogLevel::Info, "Hachiyo prebuilt overview bounds loaded");
                                else if (revision) {
                                    const auto& output = source.bake_bounds ? source.baked_bounds_path : source.cached_bounds_path;
                                    if (!output.empty() && app::write_hachiyo_overview_bounds(output, revision, bounds))
                                        core::log(core::LogLevel::Info, "Hachiyo overview bounds cached");
                                }
                                structures.reserve(bounds.size() + source.facilities.size());
                                for (const auto& bound : bounds) {
                                    check_landscape_stop();
                                    structures.push_back({bound.center_x, bound.center_z, bound.width,
                                        bound.depth, bound.rotation, bound.height, bound.visual_seed,
                                        static_cast<std::uint8_t>(bound.use), bound.base_elevation});
                                }
                            }
                            structures.insert(structures.end(), source.facilities.begin(), source.facilities.end());
                            check_landscape_stop();
                            structure_cache.bounds = std::move(structures);
                            structure_cache.source = scene.structures;
                        }
                        const auto bounds_ms = std::chrono::duration<double, std::milli>(
                            std::chrono::steady_clock::now() - bounds_started).count();
                        check_landscape_stop();
                        landscape_stage("bounds end; overview begin");
                        completed.mesh = std::make_unique<graphics::MetroOverviewMesh>(
                            graphics::build_metro_overview(terrain_snapshot, scene.roads.get(),
                                &rail_snapshot, request.band, scene.water.get(), request.center,
                                scene.aggregate_overlay, structure_cache.bounds,
                                false, request.rock_focus, landscape_stop_token, shutdown_probe_enabled));
                        check_landscape_stop();
                        landscape_stage("overview end; keyart begin");
                        if (keyart_world) app::keyart::refine_overview(*completed.mesh);
                        graphics::prepare_overview_virtual_ranges(*completed.mesh);
                        graphics::prepare_overview_lake_reflection(*completed.mesh,
                            graphics::metro_overview_virtual_range_parameters(*completed.mesh).land_index_count);
                        landscape_stage("keyart end; logging begin");
                        check_landscape_stop();
                        core::log_format(core::LogLevel::Info,
                            "Landscape overview ready: generator {} band {} grid {} vertices {} river segments {} bounds_ms={:.3f}",
                            scene.terrain->config.generator_version, static_cast<unsigned>(request.band),
                            completed.mesh->resolution, completed.mesh->terrain.vertices.size(),
                            completed.mesh->authored_river_segments, bounds_ms);
                        landscape_stage("logging end");
                    } catch (const graphics::MetroOverviewCancelled&) {
                        landscape_stage("cancelled");
                        std::scoped_lock lock(road_lod_prewarm_mutex);
                        clear_landscape_state();
                        return;
                    } catch (const std::exception& exception) {
                        landscape_failed = true;
                        completed.mesh.reset();
                        completed.error = exception.what();
                        std::fprintf(stderr, "Landscape overview failed: %s\n", completed.error.c_str());
                        std::fflush(stderr);
                    }
                    std::scoped_lock lock(road_lod_prewarm_mutex);
                    if (landscape_stop_token.stop_requested() && !landscape_failed) {
                        clear_landscape_state();
                        return;
                    }
                    completed_metro_overviews.push_back(std::move(completed));
                    if (landscape_stop_token.stop_requested()) { clear_landscape_state(); return; }
                    if (!pending_metro_overview_request.has_value()) {
                        metro_overview_worker_running = false;
                        metro_overview_active_request_hash.reset();
                        metro_overview_active_generation = 0U;
                        break;
                    }
                    request = std::move(*pending_metro_overview_request);
                    pending_metro_overview_request.reset();
                    metro_overview_active_request_hash = request.request_hash;
                    metro_overview_active_generation = request.generation;
                }
            });
        };
        const auto camera_maximum_world_height = [&window, japan_night_showcase,
            &japan_showcase_metrics, &terrain_config] {
            const double aspect = window.height() == 0U ? 1.0 :
                static_cast<double>(window.width()) / static_cast<double>(window.height());
            if (japan_night_showcase) return std::max(2.0,
                std::max(japan_showcase_metrics.world_depth_m,
                    japan_showcase_metrics.world_width_m / aspect) * 2.0);
            if (terrain_config.fixture == terrain::TerrainFixture::JapanFull)
                return graphics::metro_national_maximum_world_height(aspect);
            return graphics::metro_maximum_world_height(aspect);
        };
        double overview_return_world_height = camera.world_height;
        double japan_overview_return_x = camera.center_x;
        double japan_overview_return_z = camera.center_y;
        double japan_overview_return_yaw = camera.yaw;
        double japan_overview_return_pitch = camera.pitch;
        if (!perf_capture_path.empty()) {
            renderer.set_vsync(false);
            if (perf_scenario==L"shinkyo" && playable_city_blueprint) {
                const auto& config=playable_city_blueprint->config;
                camera.center_x=config.blocks_x*config.block_spacing*.49;
                camera.center_y=config.blocks_z*config.block_spacing*.49;
                camera.world_height=config.blocks_x*config.block_spacing*.135;
                camera.yaw=.52; camera.pitch=1.05; camera.target_height=20;
                camera.allow_horizon=true;
            }
            if (perf_scenario == L"zoomout" || perf_scenario == L"dense" || perf_scenario == L"metro") {
                if (perf_scenario == L"metro") camera.world_height = graphics::metro_maximum_world_height();
                else camera.world_height = perf_scenario == L"dense" ? 28.0 : 96.0;
                camera.distance = std::max(8.0, camera.world_height * 1.8);
            }
        }
        const auto utility_chunk_at = [&](double x, double z) -> const world::Chunk* {
            const auto tolerance = std::max(0.35, camera.world_height * 0.012);
            for (const auto& chunk : utility_world.chunks()) {
                const auto position = utilities::chunk_utility_node_world_position(
                    chunk.coord(), zoning.config().chunk_world_size);
                if (std::hypot(position.x - x, position.z - z) <= tolerance)
                    return &chunk;
            }
            return nullptr;
        };
        const auto utility_node_position = [&](std::uint64_t id)
            -> std::optional<transport::RoadWorldPosition> {
            const auto node = std::find_if(power_network.nodes().begin(),
                power_network.nodes().end(), [id](const auto& value) {
                    return value.id == id;
                });
            if (node == power_network.nodes().end()) return {};
            return transport::RoadWorldPosition{node->x, node->z};
        };
        struct UtilitySnapTarget {
            std::uint64_t node = 0U;
            std::uint64_t segment = 0U;
            transport::RoadWorldPosition position{};
            double distance = std::numeric_limits<double>::infinity();
        };
        const auto utility_snap_target_at = [&](ui::UtilityNetworkKind network,
            double x, double z) -> std::optional<UtilitySnapTarget> {
            const auto tolerance = std::clamp(camera.world_height * 0.025, 0.75, 4.0);
            std::optional<UtilitySnapTarget> best;
            for (const auto& placement : utility_placements) {
                const auto distance = std::hypot(placement.x - x, placement.z - z);
                if (distance <= tolerance && (!best || distance < best->distance) &&
                    utilities::shared_utility_node_exists(water_network,
                        sewage_network, power_network, placement.id))
                    best = UtilitySnapTarget{placement.id, 0U,
                        {placement.x, placement.z}, distance};
            }
            if (best) return best;
            for (const auto& authored : utility_network_segments) {
                if (authored.network != network) continue;
                std::uint64_t from = 0U;
                std::uint64_t to = 0U;
                const auto find_edge = [&](auto edges) {
                    const auto found = std::find_if(edges.begin(), edges.end(),
                        [&](const auto& edge) {
                            return edge.id == authored.id && edge.enabled;
                        });
                    if (found == edges.end()) return false;
                    from = found->from;
                    to = found->to;
                    return true;
                };
                const bool found = network == ui::UtilityNetworkKind::Water ?
                    find_edge(water_network.pipes()) :
                    network == ui::UtilityNetworkKind::Sewage ?
                        find_edge(sewage_network.pipes()) :
                        find_edge(power_network.lines());
                if (!found) continue;
                const auto start = utility_node_position(from);
                const auto end = utility_node_position(to);
                if (!start || !end) continue;
                const auto dx = end->x - start->x;
                const auto dz = end->y - start->y;
                const auto length_squared = dx * dx + dz * dz;
                if (length_squared <= 1.0e-9) continue;
                const auto ratio = std::clamp(((x - start->x) * dx +
                    (z - start->y) * dz) / length_squared, 0.0, 1.0);
                const transport::RoadWorldPosition projected{
                    start->x + dx * ratio, start->y + dz * ratio};
                const auto distance = std::hypot(projected.x - x, projected.y - z);
                if (distance <= tolerance && (!best || distance < best->distance))
                    best = UtilitySnapTarget{0U, authored.id, projected, distance};
            }
            return best;
        };
        const auto utility_snap_node_at = [&](double x, double z) {
            const auto network = utility_mode == UtilityMode::Power ?
                ui::UtilityNetworkKind::Power : utility_mode == UtilityMode::Sewage ?
                    ui::UtilityNetworkKind::Sewage : ui::UtilityNetworkKind::Water;
            const auto target = utility_snap_target_at(network, x, z);
            return target ? target->node : std::uint64_t{0U};
        };
        const auto utility_node_at = [&](double x, double z) {
            if (const auto snapped = utility_snap_node_at(x, z); snapped != 0U)
                return snapped;
            // Aggregate utility nodes remain available to diagnostic tools,
            // but authored construction uses physical endpoint/segment snaps.
            if (const auto* chunk = utility_world.find_nearest_world_chunk(
                    x, z, zoning.config().chunk_world_size)) {
                const auto aggregate = water::chunk_utility_node_id(chunk->coord());
                return utilities::shared_utility_node_exists(water_network,
                    sewage_network, power_network, aggregate) ? aggregate : 0U;
            }
            return std::uint64_t{0U};
        };
        const auto is_aggregate_utility_node = [&](std::uint64_t node_id) {
            return std::any_of(utility_world.chunks().begin(),
                utility_world.chunks().end(), [node_id](const auto& chunk) {
                    return water::chunk_utility_node_id(chunk.coord()) == node_id;
                });
        };
        const auto utility_facility_dimensions = [](ui::UtilityFacilityKind kind) {
            if(water::shore_facility(kind)) return std::pair{30.0,25.0};
            if(kind==ui::UtilityFacilityKind::WellPump) return std::pair{12.0,12.0};
            if(kind==ui::UtilityFacilityKind::SewageLiftStation) return std::pair{14.0,12.0};
            return graphics::utility_facility_render_dimensions(kind);
        };
        const auto utility_facility_ground_supported = [&](ui::UtilityFacilityKind kind,double x,double z,
            double rotation,const terrain::TerrainHeightfield& ground) {
            if(water::shore_facility(kind) || water::ground_facility(kind)) {
                const auto [width,depth]=utility_facility_dimensions(kind);
                return terrain_supports_parcel_facility(ground,{x,z,width,depth,rotation});
            }
            return graphics::utility_facility_terrain_supported(kind,x,z,rotation,ground);
        };
        const auto asset_key = [](assets::AssetRevision ref) {
            return assets::to_string(ref.id) + ":" + std::to_string(ref.revision);
        };
        const auto parse_asset_key = [](std::string_view value) -> std::optional<assets::AssetRevision> {
            const auto separator = value.rfind(':');
            if (separator == std::string_view::npos) return {};
            assets::AssetRevision result{};
            if (!assets::parse_uuid(std::string(value.substr(0, separator)), result.id)) return {};
            try {
                std::size_t used = 0U;
                result.revision = std::stoull(std::string(value.substr(separator + 1U)), &used);
                if (used != value.size() - separator - 1U || result.revision == 0U) return {};
            } catch (...) { return {}; }
            return result;
        };
        const auto transform_asset_mesh = [&](graphics::RoadRenderMesh mesh,
            double x, double z, double rotation) {
            const auto ground = static_cast<float>(terrain_heightfield.sample_render_height(x, z));
            graphics::transform_asset_preview_mesh(mesh, x, ground, z, rotation);
            return mesh;
        };
        const auto load_asset_mesh = [&](const assets::AssetDocument& document,
            double x, double z, graphics::RoadRenderMesh& output, std::string& error,
            double rotation = 0.0) {
            graphics::RoadRenderMesh loaded;
            if (!graphics::build_asset_preview_mesh(runtime_paths.asset_root, document, loaded, &error)) return false;
            if (loaded.vertices.size() > 100000U || loaded.indices.size() > 300000U) {
                error = "Asset preview exceeds render limits"; return false;
            }
            output = transform_asset_mesh(std::move(loaded), x, z, rotation);
            return true;
        };
        const auto utility_facility_model_preview = [&](const placement::PlacementResult& placement,
            ui::UtilityFacilityKind kind) {
            return graphics::build_utility_facility_preview_mesh(kind,
                placement.footprint.x, placement.footprint.z,
                placement.footprint.rotation, &terrain_heightfield,
                placement.valid, authored_utility_model(kind), {&water_geography});
        };
        const auto append_asset_mesh = [&](graphics::RoadRenderMesh& destination,
            const graphics::RoadRenderMesh& source) {
            // Required placed facilities must still fit after the growable
            // bodies and presentation dressing. Keep the same finite city
            // tier here; a smaller legacy 5.3M ceiling rejected facilities in
            // the otherwise complete 200K scene.
            const auto city_mesh_budget = app::population_city_authored_mesh_budget(
                playable_city_blueprint ?
                    playable_city_blueprint->config.target_population : 0U,
                parcel_buildings.buildings().size());
            const std::size_t maximum_vertices = city_mesh_budget.vertices + 300'000U;
            const std::size_t maximum_indices = city_mesh_budget.indices + 900'000U;
            if (destination.vertices.size() + source.vertices.size() > maximum_vertices ||
                destination.indices.size() + source.indices.size() > maximum_indices) return false;
            if (destination.structural_values.size() != destination.vertices.size())
                destination.structural_values.resize(destination.vertices.size(), 0U);
            const auto base = static_cast<std::uint32_t>(destination.vertices.size());
            destination.vertices.insert(destination.vertices.end(), source.vertices.begin(), source.vertices.end());
            for (const auto index : source.indices) destination.indices.push_back(base + index);
            if (source.structural_values.size() == source.vertices.size()) {
                destination.structural_values.insert(destination.structural_values.end(),
                    source.structural_values.begin(), source.structural_values.end());
            } else {
                destination.structural_values.insert(destination.structural_values.end(),
                    source.vertices.size(), 0U);
            }
            return true;
        };
        // Only the complete hydrology halo is generated synchronously. The
        // surrounding visible ring streams from the terrain workers after the
        // first frame, keeping New World confirmation responsive.
        terrain_heightfield.update_residency(camera.center_x, camera.center_y, 1U);
        const bool playable_tamagawa_transit = playable_city_blueprint &&
            playable_city_blueprint->config.target_population >= 100'000U &&
            playable_city_blueprint->config.target_population < 150'000U;
        const bool playable_city_transit_capture = hachiyo_city_fixture || playable_tamagawa_transit || playable_city_cab_demo ||
            (playable_city_capture && playable_city_capture_view != L"residential" &&
                playable_city_capture_view != L"industrial");
        if (terrain_slope_diagnostic && playable_city_transit_capture && playable_city_blueprint)
            core::log_format(core::LogLevel::Info,
                "Slope capture: skipped capture rail depot and service because the depot requires level terrain");
        if (!terrain_slope_diagnostic && playable_city_transit_capture && playable_city_blueprint &&
            rail_network.services().empty() &&
            rail_network.stations().size() >= 3U && rail_network.edges().size() >= 6U &&
            rail_network.nodes().size() > 3U) {
            // The authored city fixture intentionally contains only the
            // physical rail axis. Give every deterministic product capture one
            // small, stable service so overview, station, rail, hero, and night
            // frames all carry a lived-in transport read. Tamagawa also keeps
            // this service in its playable fixture. Other ordinary playable-
            // city launches retain the empty starting rail state; the explicit
            // cab-demo flag reuses this setup solely for reproducible real-UI QA.
            // A depot is a terminal facility, never a building placed over a
            // passenger running line.  Build a real suburban spur with normal
            // grade validation, then reserve the complete 104 x 29 m site past
            // its throat.  Trying both map approaches and both sides keeps the
            // deterministic fixture robust without enabling Anarchy.
            rail::RailDepotId depot = 0U;
            std::vector<std::size_t> approach_nodes{
                0U, rail_network.nodes().size() - 1U};
            if (hachiyo_city_fixture) {
                // Coastal and foothill endpoints need not contain a legal
                // depot site. Try the other real track nodes, retaining every
                // normal collision, terrain and physical-connection check.
                for (std::size_t i=1;i+1<rail_network.nodes().size();++i) approach_nodes.push_back(i);
            }
            for (const auto node_index : approach_nodes) {
                if (depot != 0U) break;
                const auto nodes_before_spur = rail_network.nodes();
                if (node_index >= nodes_before_spur.size()) continue;
                const auto& base = nodes_before_spur[node_index];
                const auto neighbor_index = node_index == 0U ? 1U : node_index - 1U;
                if (neighbor_index >= nodes_before_spur.size()) continue;
                const auto& neighbor = nodes_before_spur[neighbor_index];
                double tangent_x = neighbor.x - base.x;
                double tangent_z = neighbor.z - base.z;
                const double tangent_length = std::hypot(tangent_x, tangent_z);
                if (tangent_length <= 1.0e-8) continue;
                tangent_x /= tangent_length;
                tangent_z /= tangent_length;
                for (const double side : std::array<double, 2U>{{1.0, -1.0}}) {
                    const double outward_x = -tangent_z * side;
                    const double outward_z = tangent_x * side;
                    constexpr double spur_length = 32.0;
                    const double throat_x = base.x + outward_x * spur_length;
                    const double throat_z = base.z + outward_z * spur_length;
                    const building::ParcelFootprint site{
                        throat_x + outward_x * rail_depot_site_center_from_throat,
                        throat_z + outward_z * rail_depot_site_center_from_throat,
                        rail_depot_site_length, rail_depot_site_width,
                        std::atan2(-outward_z, -outward_x)};
                    bool occupied = false;
                    for (const auto& entity : parcel_buildings.buildings()) {
                        if (entity.lifecycle == building::BuildingLifecycleState::Demolished) continue;
                        const auto* parcel = std::as_const(parcel_buildings).find(entity.parcel);
                        if (parcel != nullptr && building::parcel_footprints_overlap(
                                parcel->footprint, site)) {
                            occupied = true;
                            break;
                        }
                    }
                    terrain_heightfield.update_residency(site.center_x, site.center_z, 1U);
                    const bool road_overlap = footprint_intersects_surface_road(road_source, site);
                    const bool rail_overlap = footprint_intersects_surface_rail(rail_network, site);
                    const bool supported = terrain_supports_parcel_facility(terrain_heightfield, site);
                    if (occupied || road_overlap || rail_overlap || !supported) {
                        core::log_format(core::LogLevel::Info,
                            "Capture depot rejected: buildings={} road={} rail={} supported={}",
                            occupied, road_overlap, rail_overlap, supported);
                        continue;
                    }
                    terrain_heightfield.update_residency(throat_x, throat_z, 1U);
                    // The spur is longer than a high-detail terrain page.
                    // Moving residency to its throat can evict the junction;
                    // construction requires BOTH endpoints to be resident.
                    terrain_heightfield.ensure_resident(
                        terrain_heightfield.page_coord(base.x, base.z));
                    const auto before_spur = rail_network.capture_persistent_state();
                    const auto spur = rail_network.build_track({base.x, base.z,
                        throat_x, throat_z, rail::RailElevationMode::Surface,
                        false, transport::network_maximum_average_grade, false},
                        terrain_heightfield);
                    if (!spur.success()) {
                        core::log_format(core::LogLevel::Info,
                            "Capture depot spur rejected: status={}", static_cast<int>(spur.status));
                        continue;
                    }
                    depot = rail_network.add_depot(throat_x, throat_z,
                        terrain_heightfield,
                        playable_city_blueprint->config.target_population >= 5'000'000U ?
                            12U : 8U, site.rotation);
                    if (depot == 0U || !rail_network.depot_has_physical_connection(depot)) {
                        std::string restore_error;
                        (void)rail_network.restore_persistent_state(before_spur, &restore_error);
                        depot = 0U;
                    }
                    if (depot != 0U) break;
                }
            }
            const bool regional_through_service = playable_city_cab_demo ||
                playable_city_capture_view == L"cab";
            const auto service_plan = app::make_population_city_rail_service_plan(
                *playable_city_blueprint, rail_network,
                regional_through_service ?
                    app::PopulationCityRailServicePattern::RegionalThrough :
                    app::PopulationCityRailServicePattern::Urban);
            const auto service = rail_network.create_service(
                regional_through_service ? "Metroplex Regional Through" :
                    "Metroplex Urban Local",
                rail::RailServiceType::Local, service_plan.stops, service_plan.route);
            const bool depot_assigned = depot != 0U && service != 0U &&
                rail_network.assign_depot(service, depot);
            const bool metropolitan_hero = playable_city_blueprint &&
                playable_city_blueprint->config.target_population >= 750'000U &&
                playable_city_capture_view == L"hero";
            const bool megacity_hero = metropolitan_hero &&
                playable_city_blueprint->config.target_population >= 5'000'000U;
            const bool regional_hero = playable_city_blueprint &&
                playable_city_blueprint->config.target_population >= 150'000U &&
                playable_city_blueprint->config.target_population < 750'000U &&
                playable_city_capture_view == L"hero";
            // A ten-car authored formation occupies most of this short QA
            // shuttle. Use one physically separated consist for the cab view;
            // the distant store compositions retain their lighter three-car
            // generic formations and denser presentation traffic.
            const auto capture_trainsets = (mtpx_capture_cars != 0U || playable_city_cab_demo ||
                playable_city_capture_view == L"cab") ? 1U :
                megacity_hero ? 10U : metropolitan_hero ? 6U : regional_hero ? 5U : 4U;
            const bool formation_assigned = mtpx_capture_cars == 0U ||
                rail_network.set_service_formation(service, rail::mtpx_formation_motion(mtpx_capture_cars),
                    mtpx_capture_cars * rail::default_rail_capacity_per_car);
            const bool trainsets_assigned = depot_assigned && formation_assigned &&
                rail_network.assign_trainsets(service, capture_trainsets);
            const bool service_active = trainsets_assigned &&
                rail_network.set_service_state(service, rail::RailOperatingState::Active);
            if (!depot_assigned || !trainsets_assigned || !service_active) {
                throw std::runtime_error(std::format(
                    "playable city capture rail service setup failed (depot {}, service {}, assign {}, trainsets {}, active {})",
                    depot, service, depot_assigned, trainsets_assigned, service_active));
            }
            if (mtpx_capture_cars != 0U) mtpx_capture_service = service;
            if (playable_city_cab_demo || playable_city_capture_view == L"cab") {
                // The ordinary store suite can use the cheap generic service
                // formations. This QA view must instead bind the same authored
                // ten-car commuter runtime used by the interactive cab camera,
                // so its camera and vehicle motion share one authoritative pose.
                const auto rail_fixture = app::make_render_benchmark_rail_fixture(terrain_config);
                const assets::AssetRevision dependency{rail_fixture.vehicle_asset.id, 1U};
                std::string train_error;
                if (!rail_network.set_service_vehicle_asset(service, dependency) ||
                    !rail_vertical_slice.restore_generated_train(
                        dependency, service, rail_network, &train_error)) {
                    throw std::runtime_error("cab capture train setup failed: " + train_error);
                }
                managed_rail_service = service;
                // Binding allocates the authoritative consists; the first
                // fixed simulation step materializes their route poses.
                rail_vertical_slice.tick(rail_network);
                const auto pose = select_cab_pose();
                if (!pose)
                    throw std::runtime_error(std::format(
                        "cab capture requires an active rail vehicle pose ({} poses; {})",
                        rail_vertical_slice.train_poses().size(), rail_vertical_slice.status()));
                train_cab_previous_pose = *pose;
                train_cab_current_pose = *pose;
                train_cab_previous_eye_pose = select_leading_cab_pose(*pose);
                train_cab_current_eye_pose = train_cab_previous_eye_pose;
                train_cab_view = true;
                const auto view = graphics::build_rail_cab_view(
                    *train_cab_previous_eye_pose, *train_cab_current_eye_pose,
                    1.0, train_visual_length(pose->service_id));
                if (!view)
                    throw std::runtime_error("cab capture could not build the rail camera");
                camera = view->camera;
                train_cab_speed_kmh = view->speed_kmh;
                active_road_lod = visual_road_lod_for_camera(camera.world_height);
                (void)road_cache.set_detail_level(base_road_lod());
                renderer.reset_road_lod(base_road_lod());
            }
            rail_network.tick(utility_tick);
        }
        if (!japan_night_showcase && !pv_city_showcase && !capture_eye_locked &&
            !(asset_utility_capture && (quality_kind==L"vehicle-style" || quality_house_eye || quality_estate_eye || !quality_estate_view.empty() || quality_shop_eye))) {
            (void)graphics::constrain_camera_to_terrain(
                camera, terrain_heightfield, 0.0, 10.0, 2.0, camera_maximum_world_height());
        }
        startup_stage(.60F, L"地形と水系を確定しています", L"Finalizing terrain and waterways");
        {
            const auto& snapshot = hydrology.rebuild(terrain_heightfield);
            water_geography = terrain::WaterGeographySnapshot::build(terrain_heightfield, snapshot);
            refresh_terrain_visual(camera.world_height, 0U);
            water_cache.rebuild_resident(terrain_heightfield, snapshot, &water_geography);
            core::log_format(core::LogLevel::Info, "Terrain generator: version {}, preset {}",
                terrain_heightfield.config().generator_version,
                static_cast<int>(terrain_heightfield.config().blueprint_preset));
            core::log_format(core::LogLevel::Info, "Terrain/Water: fixture {}, seed {}, {} water cells, {} bodies, {:.2f} area, {} river segments",
                static_cast<int>(terrain_heightfield.config().fixture), terrain_heightfield.config().seed,
                water_geography.metrics().cells, water_geography.metrics().bodies, water_geography.metrics().water_area,
                snapshot.metrics().river_segments);
            if (terrain_debug_mode != terrain::TerrainMaterialDebugMode::None) {
                core::log_format(core::LogLevel::Info, "Terrain material debug view: {}",
                    terrain::terrain_debug_mode_name(terrain_debug_mode));
            }
            if (hydrology_debug) core::log_format(core::LogLevel::Info, "Hydrology debug: {} cells, {} watersheds, {:.3f} ms",
                snapshot.metrics().cells, snapshot.metrics().watersheds, hydrology.update_metrics().update_ms);
        }
        terrain::RoadTerrainDependencyIndex terrain_road_dependencies;
        if (visual_scene == L"chiba-earthwork") core::log(core::LogLevel::Info, "Chiba proof: initial road terrain dependencies");
        if (road_benchmark_count == 0U) terrain_road_dependencies.rebuild(terrain_heightfield, road_source);
        if (visual_scene == L"chiba-earthwork") core::log(core::LogLevel::Info, "Chiba proof: road terrain dependencies ready");
        road_cache.set_terrain(&terrain_heightfield);
        std::optional<transport::RoadSegmentId> selected;
        ui::SelectionState world_selection;
        std::array<float,4> theme_color{56.F/255.F,207.F/255.F,1.F,1.F};
        std::array<float,4> theme_accent_color{212.F/255.F,248.F/255.F,1.F,1.F};
        graphics::EntityPickIndex entity_pick_index;
        {
            entity_pick_index.set_actor_bounds_cache(true);
            entity_pick_index.set_actor_index_reuse(true);
            entity_pick_index.set_lazy_actors(true);
        }
        bool entity_hover_enabled=false;
        bool selection_overlay_enabled=false;
        ui::SelectionRef hovered_entity{};
        const auto visible_hover_selection = [](ui::SelectionRef selection) {
            switch (selection.kind) {
            case ui::SelectionKind::Road:
            case ui::SelectionKind::RailTrack:
            case ui::SelectionKind::Station:
            case ui::SelectionKind::Depot:
            case ui::SelectionKind::Service:
            case ui::SelectionKind::Utility:
                return ui::SelectionRef{};
            default:
                return selection;
            }
        };
        std::optional<graphics::EntityPickIndex::ActorHit> hovered_actor;
        std::optional<graphics::EntityPickIndex::TreeHit> hovered_tree;
        std::optional<app::TrainIdentity> hovered_train;
        std::optional<graphics::EntityPickIndex::TreeHit> selected_tree;
        std::optional<graphics::IndividualVisualRange> hovered_static_individual;
        std::optional<graphics::IndividualVisualRange> hovered_station_person;
        int selected_tree_tile_x=0, selected_tree_tile_z=0;
        std::uint64_t entity_pick_session_revision=news_session_revision;
        std::uint64_t observed_static_individual_revision=static_individual_revision;
        const bool selection_diagnostics=arguments.find(L"--selection-diagnostics")!=std::wstring::npos;
        [[maybe_unused]] std::uint64_t selection_diagnostics_snapshot_revision=std::numeric_limits<std::uint64_t>::max();
        std::chrono::steady_clock::time_point entity_pick_checked_at{};
        std::chrono::steady_clock::time_point selection_overlay_checked_at{};
        std::array<double,6> entity_pick_ray{};
        std::array<double,4> entity_pick_view{};
        graphics::RoadRenderMesh selected_train_geometry;
        std::optional<app::TrainIdentity> selected_train_geometry_identity;
        graphics::RoadRenderMesh hovered_train_geometry;
        std::optional<app::TrainIdentity> hovered_train_geometry_identity;
        std::vector<graphics::RailObjectRenderRange> cached_rail_object_ranges;
        struct BuildingHoverCache {
            ui::SelectionRef selection{};
            std::optional<std::uint64_t> spatial_revision;
            std::uint64_t session=0U,terrain_revision=0U,visual_revision=0U,construction_step=0U;
            bool body_valid=false;
            graphics::RoadRenderMesh body;
        };
        std::array<BuildingHoverCache,2U> building_hover_cache{};
        std::size_t building_hover_cache_next=0U;
        bool geometry_dirty = true;
        bool page_upload_required = true;
        bool retained_road_mode = use_retained_road_lods();
        std::optional<graphics::CorridorRenderLod> selected_road_overlay_lod;
        bool preview_upload_required = true;
        // Shared epoch is never reset by selection changes, history or load.
        const auto cancel_station_module = [&] {
            station_module_active = false;
            station_module_preview = {};
            ++station_module_revision;
            preview_upload_required = true;
        };

        bool authored_building_upload_required = true;
        std::uint64_t authored_building_revision = 0U;
        bool authored_building_revision_valid = false;
        const auto selection_building_body = [&](ui::SelectionRef selection) -> BuildingHoverCache* {
            const auto* entity=std::as_const(parcel_buildings).find(
                building::BuildingReference{selection.id,selection.generation});
            if(!entity || entity->lifecycle==building::BuildingLifecycleState::Demolished)return nullptr;
            const auto spatial_revision=parcel_buildings.spatial_revision();
            auto entry=std::find_if(building_hover_cache.begin(),building_hover_cache.end(),
                [&](const auto& item){return item.body_valid && item.selection==selection;});
            if(entry==building_hover_cache.end()) {
                entry=building_hover_cache.begin()+(building_hover_cache_next++%building_hover_cache.size());
                entry->body_valid=false;
            }
            std::uint64_t step=255U;
            if(entity->lifecycle==building::BuildingLifecycleState::UnderConstruction) {
                const auto elapsed=utility_tick>entity->construction_started_tick ? utility_tick-entity->construction_started_tick : 0U;
                const auto duration=std::max<std::uint64_t>(1U,entity->construction_duration);
                step=std::min<std::uint64_t>(16U,static_cast<std::uint64_t>(static_cast<long double>(elapsed)*16U/duration));
            }
            const auto terrain_revision=terrain_heightfield.render_content_hash();
            if(!spatial_revision || !entry->body_valid || entry->selection!=selection || entry->spatial_revision!=spatial_revision ||
                entry->session!=news_session_revision || entry->terrain_revision!=terrain_revision ||
                entry->visual_revision!=authored_building_revision || entry->construction_step!=step) {
                entry->selection=selection;entry->spatial_revision=spatial_revision;entry->session=news_session_revision;
                entry->terrain_revision=terrain_revision;entry->visual_revision=authored_building_revision;entry->construction_step=step;
                entry->body={};
                const auto* parcel=std::as_const(parcel_buildings).find(entity->parcel);
                bool fallback=false;
                if(parcel && parcel->chunk_index<parcel_visual_pages.size()) {
                    const auto& page=parcel_visual_pages[parcel->chunk_index];
                    const auto found=std::lower_bound(page.instances.begin(),page.instances.end(),entity->id,
                        [](const auto& instance,auto id){return instance.stable_id<id;});
                    if(page.resident && found!=page.instances.end() && found->stable_id==entity->id) {
                        fallback=true;
                        if(const auto* asset=building_projection.assets().find(found->asset_id))
                            entry->body=graphics::selection_fallback_building_mesh(renderer.fallback_building_atlas(),*asset,*found);
                    }
                }
                if(!fallback) (void)graphics::capture_growable_building_body_mesh(parcel_buildings,growable_building_catalog,
                    runtime_paths.asset_root,&terrain_heightfield,utility_tick,entity->id,entry->body);
                entry->body_valid=!entry->body.vertices.empty() && !entry->body.indices.empty();
            }
            return entry->body_valid ? &*entry : nullptr;
        };
        [[maybe_unused]] std::uint64_t full_building_overlay_builds = 0U;
        environment::Runtime city_environment;
        water::RiverQuality river_quality;
        std::unordered_map<std::uint64_t,std::pair<double,double>> water_polluters;
        std::string polluted_intake_message;
        std::uint64_t water_overlay_tick=std::numeric_limits<std::uint64_t>::max();
        std::uint64_t environment_tick=std::numeric_limits<std::uint64_t>::max();
        std::array<bool,3> environment_warnings{};
        const auto rebuild_environment = [&] {
            std::vector<environment::Source> sources;
            for(const auto& f:utility_facility_placements) {
                double air=0,noise=0,water=0;
                switch(f.kind) {
                case ui::UtilityFacilityKind::OilPowerPlant:
                    if(std::any_of(power_network.generators().begin(),power_network.generators().end(),[&](const auto& g){return g.node==f.id&&g.enabled;})) {air=3.5;noise=1.8;} break;
                case ui::UtilityFacilityKind::WasteIncinerator: air=2.4;noise=1;break;
                case ui::UtilityFacilityKind::RecyclingCenter: air=.2;noise=.5;break;
                case ui::UtilityFacilityKind::Landfill: air=1;noise=.4;water=.5;break;
                case ui::UtilityFacilityKind::WindTurbine: noise=.8;break;
                case ui::UtilityFacilityKind::LargeWindTurbine: noise=1.5;break;
                case ui::UtilityFacilityKind::NuclearPowerPlant: noise=.8;break;
                case ui::UtilityFacilityKind::SewagePlant: noise=.5;break;
                case ui::UtilityFacilityKind::SewagePlantCompact: noise=.25;break;
                default:break;
                }
                if(air+noise+water>0) sources.push_back({f.x,f.z,air,noise,water});
            }
            city_environment.update(utility_world,parcel_buildings,routing,road_source,rail_network,utility_loop,terrain_heightfield,sources);
#include "engine/app/main_parts/water_quality_update.inc"
            environment_tick=utility_tick;
            std::array<double,3> worst{};
            worst[2]=worst_intake/(1.0+worst_intake);
            for(std::size_t i=0;i<city_environment.exposure.size();++i) {
                if(utility_world.chunks()[i].aggregate().population==0) continue;
                worst[0]=std::max(worst[0],city_environment.exposure[i].air);
                worst[1]=std::max(worst[1],city_environment.exposure[i].noise);
                if(i<utility_loop.services().size()) worst[2]=std::max(worst[2],1.0-utility_loop.services()[i].drinking_water_quality);
            }
            const std::array<const char*,3> warnings{
                "大気汚染：住宅を工場・火力発電所の風下から離してください（風向：西→東）",
                "騒音公害：住宅と幹線道路・運行中の鉄道・騒音施設との距離を確保してください",
                "水源汚染：取水位置を地表流出の上流へ移し、未処理下水を減らしてください"};
            for(std::size_t i=0;i<worst.size();++i) {
                const double threshold=i==2?.15:.65;
                if(worst[i]>threshold&&!environment_warnings[i]) {
                    notification_feed.push(i==2 && !polluted_intake_message.empty()?polluted_intake_message:warnings[i],ui::NotificationSeverity::Warning,utility_tick);
                    environment_warnings[i]=true;
                } else if(worst[i]<threshold*.65) environment_warnings[i]=false;
            }
            if(ui::is_environment_view(player_ui.active_option)) preview_upload_required=true;
        };
        std::uint64_t facility_preview_builds = 0U;
        std::size_t facility_preview_vertices = 0U;
        double facility_preview_max_ms = 0.0;
        bool information_regions_used = false;
        using UtilityPaletteKey=std::array<std::uint64_t,6>;
        std::optional<UtilityPaletteKey> cached_utility_palette_key;
        std::vector<graphics::InformationColorRegion> cached_utility_palette_regions;
        std::uint64_t cached_utility_palette_revision=0;
        std::uint64_t cached_utility_color_revision=0;
        const auto publish_information_colors = [&](
            std::span<const graphics::BuildingDataOverlayChunk> colors,
            std::optional<building::BuildingUse> use_override = {},
            const std::unordered_map<std::uint64_t, graphics::BuildingDataOverlayColor>* road_colors = nullptr,
            std::optional<UtilityPaletteKey> utility_key = {}) {
            if(utility_key && cached_utility_palette_key==utility_key) {
                // A view close may retire the GPU buffer. Re-specifying the
                // immutable CPU palette restores it; unchanged GPU state is O(1).
                renderer.set_information_regions(cached_utility_palette_regions,cached_utility_palette_revision);
                information_regions_used=true;
                return;
            }
            std::vector<graphics::InformationColorRegion> regions;
            regions.reserve(parcel_buildings.parcels().size());
            std::uint64_t revision = 0x494e464f434f4c52ULL;
            const auto mix = [&](std::uint64_t value) {
                revision ^= value + 0x9e3779b97f4a7c15ULL + (revision << 6U) + (revision >> 2U);
            };
            for (const auto& parcel : parcel_buildings.parcels()) {
                if (parcel.chunk_index >= colors.size()) continue;
                const auto use = std::min<std::size_t>(static_cast<std::size_t>(
                    use_override.value_or(parcel.land_use)), building::BuildingUseCount - 1U);
                auto color = colors[parcel.chunk_index][use];
                if (road_colors) {
                    const auto found = road_colors->find(parcel.road_id);
                    color = found == road_colors->end() ?
                        graphics::BuildingDataOverlayColor{.87F,.12F,.16F,1.F} : found->second;
                }
                const auto& p = parcel.footprint;
                regions.push_back({p.center_x, p.center_z, p.width, p.depth, p.rotation, color});
                for (const auto value : {p.center_x, p.center_z, p.width, p.depth, p.rotation})
                    mix(std::bit_cast<std::uint64_t>(value));
                for (const auto value : color) mix(std::bit_cast<std::uint32_t>(value));
            }
            renderer.set_information_regions(regions, revision);
            if(utility_key) {
                cached_utility_palette_key=utility_key;
                cached_utility_palette_regions=std::move(regions);
                cached_utility_palette_revision=revision;
            }
            information_regions_used = true;
        };
        const auto build_chunk_data_overlay = [&](std::span<const double> values,
            ui::DataMetric metric, [[maybe_unused]] std::string_view diagnostic_name,
            [[maybe_unused]] bool include_buildings = true) {
            publish_information_colors(chunk_data_overlay_colors(values, metric));
            // Existing ground, buildings and all their LODs read the colour
            // field. No second city mesh is generated or drawn.
            return graphics::RoadRenderMesh{};
        };
        const auto utility_service_at = [&](std::size_t index,
            ui::UtilityNetworkKind network) {
            double water = 1.0;
            double sewage = 1.0;
            double power = 1.0;
            if (index < utility_loop.services().size()) {
                water = utility_loop.services()[index].water_service_reliability;
                sewage = utility_loop.services()[index].sewage_service_reliability;
            }
            if (index < power_loop.services().size())
                power = power_loop.services()[index].service_ratio;
            const auto value = network == ui::UtilityNetworkKind::Power ? power :
                network == ui::UtilityNetworkKind::Water ? water : sewage;
            return std::clamp(value, 0.0, 1.0);
        };
        const auto inspection_utility_rates = [&](const building::ParcelRecord* parcel, const building::ParcelDevelopmentInput* environment) {
            return parcel && environment ? parcel_buildings.road_utility_service(parcel->road_id,environment->utility_service) :
                std::array<double,3>{-1,-1,-1};
        };
        std::array<graphics::RoadRenderMesh,3> utility_info_cache;
        struct CachedFacilityMesh {
            std::uint64_t revision = 0;
            bool valid = false;
            graphics::RoadRenderMesh mesh;
            // METROPLEX_EXPERIMENTAL_FAR_FACILITY keeps the overview twin alive
            // so a near/far switch rebuilds tiles, not facility meshes.
            bool far_valid = false;
            graphics::RoadRenderMesh far_mesh;
        };
        std::vector<CachedFacilityMesh> utility_mesh_cache, civic_mesh_cache;
        const auto landfill_visual_stage = [&](const auto& facility) -> unsigned {
            if (facility.kind != ui::UtilityFacilityKind::Landfill) return 0U;
            const auto inventory = std::find_if(solid_waste.landfills.begin(),solid_waste.landfills.end(),
                [&](const auto& record) { return record.id == facility.id; });
            if (inventory == solid_waste.landfills.end()) return 0U;
            const auto storage = utility_facility_gameplay_spec(facility.kind).capacity *
                simulation::waste_tonnes_per_resident_day * simulation::landfill_storage_days;
            const double fraction = std::clamp(inventory->used_tonnes / storage,0.0,1.0);
            return static_cast<unsigned>(fraction * 10.0);
        };
        const auto utility_facility_rendering = [&](const auto& facility) {
            const auto& discharges = sewage_network.metrics().discharges;
            return graphics::UtilityFacilityRendering{&water_geography,
                facility.kind == ui::UtilityFacilityKind::SewageOutfall &&
                std::any_of(discharges.begin(),discharges.end(),[&](const auto& discharge) {
                    return discharge.node == facility.id && discharge.treated > .01;
                }), landfill_visual_stage(facility)};
        };
        const auto facility_visual_revision = [&](const auto& facility) {
            const auto [width, depth] = graphics::utility_facility_render_dimensions(facility.kind);
            auto hash = terrain::footprint_render_height_dependency_hash(terrain_heightfield,
                {facility.x, facility.z, width, depth, facility.rotation});
            const auto mix=[&](std::uint64_t value) {hash^=value+0x9e3779b97f4a7c15ULL+(hash<<6)+(hash>>2);};
            mix(facility.id);mix(static_cast<std::uint8_t>(facility.kind));
            if (water::shore_facility(facility.kind)) {
                mix(water_geography.state_hash());
                mix(utility_facility_rendering(facility).discharging);
            }
            if (facility.kind == ui::UtilityFacilityKind::Landfill) mix(landfill_visual_stage(facility));
            for(const double value:{facility.x,facility.z,facility.width,facility.depth,facility.rotation})
                mix(std::bit_cast<std::uint64_t>(value));
            mix(std::bit_cast<std::uint32_t>(static_cast<float>(terrain_heightfield.sample_render_height(facility.x,facility.z))));
            return hash;
        };
        struct WindHdrSceneSnapshot {
            graphics::WindHdrV1Mesh mesh;
            std::uint64_t source_revision=0;
            std::size_t facilities=0;
        };
        std::shared_ptr<const WindHdrSceneSnapshot> staged_wind_hdr, merged_wind_hdr, pending_tile_wind_hdr;
        std::optional<std::uint64_t> committed_wind_hdr_source_revision;
        const auto commit_wind_hdr=[&](const std::shared_ptr<const WindHdrSceneSnapshot>& snapshot,
            const char* boundary) {
            if(!snapshot || (committed_wind_hdr_source_revision &&
                *committed_wind_hdr_source_revision==snapshot->source_revision))return;
            renderer.set_wind_hdr_v1_mesh(snapshot->mesh);
            committed_wind_hdr_source_revision=snapshot->source_revision;
            core::log_format(core::LogLevel::Info,
                "WindHDR owner commit policy={} boundary={} fixture={} source_revision={} renderer_revision={}",
                wind_hdr_v1_explicit ? "explicit-diagnostic" : "production-paired",boundary,
                !wind_hdr_normal_fixture.empty(),snapshot->source_revision,renderer.wind_hdr_v1_metrics().revision);
            core::log_format(core::LogLevel::Info,
                "WindHDR normal batch facilities={} source_revision={} renderer_revision={}",
                snapshot->facilities,snapshot->source_revision,renderer.wind_hdr_v1_metrics().revision);
        };
        std::optional<std::uint64_t> published_wind_hdr_revision;
        std::vector<std::uint64_t> wind_hdr_routed_ids;
        const auto wind_hdr_routed=[&](const auto& facility) {
            return wind_hdr_v1_enabled && wind_hdr_kind(facility.kind) &&
                std::find(wind_hdr_routed_ids.begin(),wind_hdr_routed_ids.end(),facility.id)!=wind_hdr_routed_ids.end();
        };
        const auto sync_wind_hdr=[&] {
            ensure_wind_normal_fixture();
            if(!wind_hdr_v1_enabled)return;
            std::uint64_t revision = 0;
            const auto mix=[&](std::uint64_t x){revision^=x+0x9e3779b97f4a7c15ULL+(revision<<6U)+(revision>>2U);};
            std::size_t facilities=0;
            for(const auto& f:utility_facility_placements)if(wind_hdr_kind(f.kind)){mix(facility_visual_revision(f));++facilities;}
            mix(facilities);
            if(published_wind_hdr_revision && *published_wind_hdr_revision==revision)return;
            graphics::WindHdrV1Mesh batch;std::string error;
            std::vector<std::uint64_t> routed_ids;
            for(const auto& f:utility_facility_placements)if(wind_hdr_kind(f.kind)) {
                const auto& local=f.kind==ui::UtilityFacilityKind::WindTurbine ? wind_hdr_v1_small : wind_hdr_v1_large;
                // Rejected/unknown source stays in the original normal owner.
                if(local.legacy_geometry.vertices.empty())continue;
                graphics::WindHdrV1Mesh placed;
                if(!graphics::place_wind_hdr_v1(local,f.kind,f.x,f.z,f.rotation,&terrain_heightfield,placed,&error) ||
                   !graphics::append_wind_hdr_v1(batch,placed,&error)) {
                    if(wind_hdr_v1_explicit)
                        throw std::runtime_error("Wind HDR normal placement/append rejected: "+error);
                    core::log_format(core::LogLevel::Warning,
                        "WindHDR legacy fallback id={} reason={}",f.id,error);
                    continue;
                }
                routed_ids.push_back(f.id);
                std::array<float,3> lo{std::numeric_limits<float>::max(),std::numeric_limits<float>::max(),std::numeric_limits<float>::max()};
                std::array<float,3> hi{std::numeric_limits<float>::lowest(),std::numeric_limits<float>::lowest(),std::numeric_limits<float>::lowest()};
                float source_value=0;std::size_t selected=0;
                for(std::size_t i=0;i<placed.emission_hdr_v1.size();++i)if(placed.emission_hdr_v1[i]>=0) {
                    source_value=placed.emission_hdr_v1[i];++selected;
                    for(unsigned axis=0;axis<3U;++axis) {
                        const auto value=placed.legacy_geometry.vertices[i].position[axis];
                        lo[axis]=std::min(lo[axis],value);hi[axis]=std::max(hi[axis],value);
                    }
                }
                core::log_format(core::LogLevel::Info,
                    "WindHDR actual placement source_revision={} id={} kind={} x={} z={} rotation={} ground={} source={} selected={} minx={} miny={} minz={} maxx={} maxy={} maxz={}",
                    revision,f.id,static_cast<unsigned>(f.kind),f.x,f.z,f.rotation,placed.placement_ground,source_value,selected,
                    lo[0],lo[1],lo[2],hi[0],hi[1],hi[2]);
            }
            staged_wind_hdr=std::make_shared<const WindHdrSceneSnapshot>(
                WindHdrSceneSnapshot{std::move(batch),revision,facilities});
            wind_hdr_routed_ids=std::move(routed_ids);
            published_wind_hdr_revision=revision;
            // Existing diagnostic evidence retains its original immediate route.
            // Production commits alongside the matching legacy scene below.
            if(wind_hdr_v1_explicit)commit_wind_hdr(staged_wind_hdr,"diagnostic-immediate");
        };
        graphics::GrowableRevisionCache utility_overlay_revision_cache;
        std::array<std::array<std::uint64_t,10>,3> utility_info_cache_keys{};
        std::array<std::uint64_t,3> utility_info_mesh_generations{};
        std::optional<std::array<std::uint64_t,3>> published_utility_preview;
        std::uint64_t published_utility_preview_revision=0;
        auto next_utility_info_refresh=std::chrono::steady_clock::time_point{};
