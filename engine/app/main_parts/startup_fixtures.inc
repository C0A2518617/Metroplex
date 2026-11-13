        if (benchmark_city_population > 0U) {
            std::unordered_multimap<transport::RoadSegmentId,const app::CityParcelBlueprint*> bootstrap_frontages;
            if (playable_city_blueprint) for (const auto& candidate:playable_city_blueprint->parcels)
                if (candidate.buildable) bootstrap_frontages.emplace(candidate.formation.road_id,&candidate);
            const auto find_city_parcel = [&](const building::ParcelRecord& parcel) ->
                const app::CityParcelBlueprint* {
                if (!playable_city_blueprint) return nullptr;
                const auto [first,last]=bootstrap_frontages.equal_range(parcel.road_id);
                for (auto it=first;it!=last;++it) {
                    const auto* candidate=it->second;
                    if (std::abs(candidate->formation.footprint.center_x-parcel.footprint.center_x)<1.0e-6 &&
                        std::abs(candidate->formation.footprint.center_z-parcel.footprint.center_z)<1.0e-6)
                        return candidate;
                }
                return nullptr;
            };
            const auto building_count = static_cast<std::uint64_t>(parcel_buildings.parcels().size());
            const auto residential_count = static_cast<std::uint64_t>(std::count_if(
                parcel_buildings.parcels().begin(), parcel_buildings.parcels().end(),
                [](const auto& parcel) { return parcel.land_use == building::BuildingUse::Residential; }));
            const auto job_count = building_count - residential_count;
            const auto housing_divisor = playable_city_fixture ? residential_count : building_count;
            const auto capacity_each = benchmark_city_population /
                std::max<std::uint64_t>(1U, housing_divisor);
            const auto capacity_remainder = benchmark_city_population %
                std::max<std::uint64_t>(1U, housing_divisor);
            const auto jobs_target = static_cast<std::uint64_t>(std::llround(
                static_cast<double>(benchmark_city_population) * 0.68));
            const auto jobs_each = jobs_target / std::max<std::uint64_t>(1U, job_count);
            const auto jobs_remainder = jobs_target % std::max<std::uint64_t>(1U, job_count);
            double residential_weight_total = 0.0;
            double employment_weight_total = 0.0;
            if (playable_city_blueprint) {
                for (const auto& parcel : parcel_buildings.parcels()) {
                    const auto* city_parcel = find_city_parcel(parcel);
                    if (city_parcel == nullptr)
                        throw std::runtime_error("playable city parcel metadata missing");
                    const auto weight = std::max(0.01, city_parcel->initial_capacity_weight);
                    if (parcel.land_use == building::BuildingUse::Residential)
                        residential_weight_total += weight;
                    else
                        employment_weight_total += weight;
                }
            }
            std::uint64_t index = 0U;
            std::uint64_t residential_index = 0U;
            std::uint64_t job_index = 0U;
            std::uint64_t residential_capacity_assigned = 0U;
            std::uint64_t employment_capacity_assigned = 0U;
            double residential_weight_seen = 0.0;
            double employment_weight_seen = 0.0;
            std::vector<std::uint64_t> new200k_dwelling_units_by_chunk(utility_world.chunks().size());
            if (physical_city_fixture && playable_city_settlement) {
                for (std::size_t i = 0; i < playable_city_blueprint->parcels.size(); ++i)
                    new200k_dwelling_units_by_chunk[playable_city_blueprint->parcels[i].chunk_index] +=
                        playable_city_settlement->parcels[i].dwelling_units;
            }
            std::vector<building::BuildingCreationRequest> fixture_buildings;
            fixture_buildings.reserve(parcel_buildings.parcels().size());
            // Gap filling must not reroll every pre-existing building merely
            // because new parcels are interleaved in the simulation chunks.
            std::uint64_t existing_visual_index=0U;
            const auto market_building_count=playable_city_blueprint ? std::count_if(
                playable_city_blueprint->parcels.begin(),playable_city_blueprint->parcels.end(),
                [](const auto& p) {return p.buildable && p.station_market;}) : 0;
            std::uint64_t market_visual_index=1'000'000U;
            std::uint64_t infill_visual_index=playable_city_blueprint ?
                playable_city_blueprint->metrics.buildable_parcels-
                    playable_city_blueprint->metrics.street_infill_parcels-market_building_count : building_count;
            for (const auto& parcel : parcel_buildings.parcels()) {
                building::BuildingEntity prototype{};
                prototype.land_use = playable_city_fixture ? parcel.land_use : building::BuildingUse::Residential;
                prototype.asset_id = 1U + static_cast<std::uint64_t>(prototype.land_use) * 10U;
                const auto* city_parcel = find_city_parcel(parcel);
                if (city_parcel != nullptr) {
                    prototype.floor_count = city_parcel->planned_floor_count;
                    prototype.development_level = prototype.floor_count >= 10U ?
                        building::DevelopmentDensity::High : prototype.floor_count >= 4U ?
                        building::DevelopmentDensity::Medium : building::DevelopmentDensity::Low;
                } else {
                    prototype.development_level = index % 5U == 0U ? building::DevelopmentDensity::High :
                        index % 3U == 0U ? building::DevelopmentDensity::Low :
                        building::DevelopmentDensity::Medium;
                    prototype.floor_count = prototype.development_level == building::DevelopmentDensity::High ? 12U :
                        prototype.development_level == building::DevelopmentDensity::Medium ? 5U : 2U;
                }
                prototype.floor_area = parcel.area * 0.72 * static_cast<double>(prototype.floor_count);
                prototype.use_shares = {};
                prototype.use_shares[static_cast<std::size_t>(prototype.land_use)] = 1.0;
                if (prototype.land_use == building::BuildingUse::Residential) {
                    std::uint64_t residential_capacity = capacity_each +
                        (residential_index < capacity_remainder ? 1U : 0U);
                    if (city_parcel != nullptr) {
                        residential_weight_seen += std::max(0.01, city_parcel->initial_capacity_weight);
                        const auto cumulative_target = static_cast<std::uint64_t>(std::llround(
                            static_cast<double>(benchmark_city_population) * residential_weight_seen /
                            std::max(0.01, residential_weight_total)));
                        residential_capacity = cumulative_target - residential_capacity_assigned;
                        residential_capacity_assigned = cumulative_target;
                    }
                    prototype.residential_capacity = static_cast<double>(residential_capacity);
                    prototype.residential_occupancy = benchmark_city_build_burst ? 0.0 :
                        prototype.residential_capacity;
                    ++residential_index;
                } else {
                    std::uint64_t allocated_jobs = jobs_each +
                        (job_index < jobs_remainder ? 1U : 0U);
                    if (city_parcel != nullptr) {
                        employment_weight_seen += std::max(0.01, city_parcel->initial_capacity_weight);
                        const auto cumulative_target = static_cast<std::uint64_t>(std::llround(
                            static_cast<double>(jobs_target) * employment_weight_seen /
                            std::max(0.01, employment_weight_total)));
                        allocated_jobs = cumulative_target - employment_capacity_assigned;
                        employment_capacity_assigned = cumulative_target;
                    }
                    const double job_capacity = static_cast<double>(allocated_jobs);
                    if (prototype.land_use == building::BuildingUse::Commercial)
                        prototype.commercial_capacity = prototype.commercial_occupancy = job_capacity;
                    else if (prototype.land_use == building::BuildingUse::Industrial)
                        prototype.industrial_capacity = prototype.industrial_occupancy = job_capacity;
                    else if (prototype.land_use == building::BuildingUse::Office)
                        prototype.office_capacity = prototype.office_occupancy = job_capacity;
                    prototype.employment_capacity = job_capacity;
                    prototype.employment_occupancy = job_capacity;
                    ++job_index;
                }
                if (playable_city_settlement && city_parcel) {
                    const auto plan_index=static_cast<std::size_t>(city_parcel-playable_city_blueprint->parcels.data());
                    const auto& settled=playable_city_settlement->parcels.at(plan_index);
                    if (prototype.land_use==building::BuildingUse::Residential) {
                        // Regional capacity is allocated in residents. Housing
                        // units hold households, whose size follows the seeded
                        // age mix (about 2.2), not the nominal 3 per unit.
                        const auto& seeded=utility_world.chunks()[parcel.chunk_index].aggregate();
                        const double residents_per_household=seeded.households>0U ?
                            static_cast<double>(seeded.population)/static_cast<double>(seeded.households) :
                            visual_housing_config.residents_per_unit;
                        prototype.residential_capacity=physical_city_fixture ?
                            static_cast<double>(settled.dwelling_units) :
                            std::ceil(static_cast<double>(settled.capacity)/residents_per_household);
                        prototype.residential_occupancy=physical_city_fixture ?
                            prototype.residential_capacity * std::clamp(
                                static_cast<double>(seeded.households) /
                                std::max(1.0, static_cast<double>(new200k_dwelling_units_by_chunk[parcel.chunk_index])),
                                0.0, 1.0) : static_cast<double>(settled.occupied)/residents_per_household;
                    } else {
                        const double capacity=static_cast<double>(settled.capacity);
                        const double occupied=static_cast<double>(settled.occupied);
                        if (prototype.land_use==building::BuildingUse::Commercial) {
                            prototype.commercial_capacity=capacity; prototype.commercial_occupancy=occupied;
                        } else if (prototype.land_use==building::BuildingUse::Industrial) {
                            prototype.industrial_capacity=capacity; prototype.industrial_occupancy=occupied;
                        } else {prototype.office_capacity=capacity; prototype.office_occupancy=occupied;}
                        prototype.employment_capacity=capacity; prototype.employment_occupancy=occupied;
                    }
                }
                prototype.lifecycle = benchmark_city_build_burst ?
                    building::BuildingLifecycleState::UnderConstruction :
                    building::BuildingLifecycleState::Active;
                prototype.construction_started_tick = 0U;
                prototype.construction_duration = benchmark_city_build_burst ? 1'000U : 0U;
                const auto visual_index=city_parcel && city_parcel->station_market ? market_visual_index++ :
                    city_parcel && city_parcel->street_infill ? infill_visual_index++ : existing_visual_index++;
                prototype.variation_seed = playable_city_blueprint ?
                    playable_city_blueprint->config.seed ^
                        ((visual_index + 1U) * 0x9E3779B97F4A7C15ULL) :
                    0x50000U + index;
                fixture_buildings.push_back({{parcel.id, parcel.generation}, prototype});
                ++index;
            }
            const auto created_fixture_buildings = parcel_buildings.create_buildings(
                fixture_buildings);
            if (created_fixture_buildings.size() != fixture_buildings.size() ||
                std::any_of(created_fixture_buildings.begin(),
                    created_fixture_buildings.end(), [](const auto& reference) {
                        return reference.id == 0U;
                    }))
                throw std::runtime_error("population benchmark building fixture rejected");
            // Bind all directly created buildings to the ordinary authored
            // growable catalog, exactly as gameplay development does.
            parcel_buildings.set_growable_asset_catalog(&growable_building_catalog);
        } else {
            for (std::uint64_t warmup = 0; warmup < 8U; ++warmup)
                (void)parcel_buildings.tick(warmup, parcel_development_inputs, true);
        }
        if (playable_city_blueprint) {
            const auto parcel_fixture_ms = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - parcel_fixture_started).count();
            core::log_format(core::LogLevel::Info,
                "Playable city parcel runtime: {} parcels, {} buildings in {:.3f} ms",
                parcel_buildings.parcels().size(), parcel_buildings.buildings().size(),
                parcel_fixture_ms);
        }
        graphics::GeneralizedVisualProjectionConfig building_config{};
        building_config.lots.minimum_frontage = 20.0;
        building_config.lots.intersection_exclusion_radius = 0.5;
        graphics::GeneralizedLandUseVisualProjection building_projection(utility_world, visual_land_use, building_config,
            graphics::BuildingAssetCatalog::make_procedural_generalized(), &visual_development);
        building_projection.set_road_source(&road_source);
        building_projection.set_terrain(&terrain_heightfield);
        // Rendering below consumes parcel_visual_pages; the generalized
        // projection is retained only as the fallback asset catalog. Running
        // its legacy city-wide lot generator here would create a second,
        // invisible building city beside the authoritative parcel system.
        graphics::GrowableRevisionCache fallback_grounding_cache;
        auto* fallback_grounding = arguments.find(L"--perf-uncached-building-grounding") == std::wstring::npos ? &fallback_grounding_cache : nullptr;
        auto parcel_visual_pages = graphics::project_parcel_buildings(parcel_buildings, building_projection.assets(), 0U, nullptr, &terrain_heightfield, nullptr, fallback_grounding);
        graphics::PreparedParcelBuildingProjection cached_parcel_projection;
        graphics::PreparedParcelBuildingProjection pending_parcel_projection;
        bool parcel_projection_cache_valid = false;
        graphics::RoadRenderMesh authored_building_mesh;
        graphics::GrowableBuildingMeshMetrics authored_building_metrics;
        graphics::GrowableDetailFocus growable_detail_focus;
        if (parcel_buildings.buildings().size() >= 128U && playable_city_blueprint) {
            growable_detail_focus = {true,
                new200k_city_fixture ? 640.0 : playable_city_blueprint->config.blocks_x * playable_city_blueprint->config.block_spacing * .49,
                new200k_city_fixture ? 652.0 : playable_city_blueprint->config.blocks_z * playable_city_blueprint->config.block_spacing * .49,
                260.0};
        }
        // Interactive cities with 128 or more buildings publish their bodies
        // through the tiled bootstrap below. Building a full merged mesh here
        // would immediately discard it when that bootstrap installs landscape.
        // Keep deterministic captures, regional fixtures, and the explicit
        // legacy benchmark on their existing synchronous path.
        const auto initial_building_count = parcel_buildings.buildings().size();
        const bool defer_initial_city_mesh = !playable_city_capture &&
            (initial_building_count >= 8192U || (initial_building_count >= 128U &&
                !regional_city_fixture && !perf_legacy_building_updates));
        app::PopulationCityLandscapeMetrics population_city_landscape_metrics{};
        std::vector<graphics::RoadDrivewayAccess> city_driveway_accesses;
        std::uint64_t city_driveway_revision = 1U;
        std::shared_ptr<const std::vector<graphics::RoadDrivewayAccess>> city_driveway_access_snapshot;
        bool city_driveway_accesses_dirty = false;
        graphics::ParcelLifeDressingMetrics parcel_life_dressing_metrics{};
        graphics::ParcelLifeDressingCache parcel_dressing_cache;
        graphics::parcel_ground::Plan parcel_ground_plan;
        std::vector<building::ParcelFootprint> public_ground_reservations;
        std::vector<graphics::parcel_ground::Polygon> public_ground_polygon_reservations;
        std::unordered_map<building::ParcelId,graphics::parcel_ground::Polygon> parcel_ground_boundaries;
        std::uint64_t parcel_ground_generation=0;
        std::function<std::vector<building::ParcelFootprint>()> additional_ground_reservations;
        graphics::TerrainVegetationMetrics terrain_vegetation_metrics{};
        graphics::AsyncTerrainVegetation terrain_vegetation_worker;
        std::shared_ptr<const graphics::PreparedVegetationScene> displayed_vegetation_scene;
        double landscape_build_ms = 0.0, parcel_dressing_build_ms = 0.0;
        graphics::RoadRenderMesh cached_landscape_mesh;
        graphics::RoadRenderMesh landscape_foliage_pick_mesh;
        graphics::IndividualPickIndex landscape_tree_pick_index;
        graphics::IndividualPickIndex landscape_vehicle_pick_index;
        graphics::IndividualPickIndex parcel_vehicle_pick_index,parcel_person_pick_index,parcel_tree_pick_index;
        std::shared_ptr<const graphics::ParcelDressingScene> selection_parcel_scene;
        std::uint64_t static_individual_revision=0U;
        std::uint64_t landscape_terrain_revision = 0, landscape_road_revision = 0;
        bool landscape_cache_valid = false;
        bool landscape_cache_complete = true;
        std::uint64_t landscape_cache_hits = 0, landscape_cache_misses = 0;
        // A live terrain edit can prepare the immutable fixture landscape on
        // the construction worker; startup and deterministic captures remain
        // synchronous. Publication still uses the single owner-thread path.
        std::optional<app::PopulationCityLandscapeResult> prepared_fixture_landscape;
        std::uint64_t prepared_fixture_landscape_terrain = 0;
        graphics::RoadRenderBounds vegetation_tile_bounds{1.0, 1.0, -1.0, -1.0};
        std::int32_t vegetation_priority_x = std::numeric_limits<std::int32_t>::min();
        std::int32_t vegetation_priority_z = std::numeric_limits<std::int32_t>::min();
        std::int32_t vegetation_residency_x = std::numeric_limits<std::int32_t>::min();
        std::int32_t vegetation_residency_z = std::numeric_limits<std::int32_t>::min();
        bool vegetation_resident = false;
        std::uint64_t vegetation_terrain_revision = 0U, vegetation_road_revision = 0U,
            vegetation_facility_generation = 0U;
        std::uint64_t scenery_area_revision = 0U, scenery_site_generation = 1U;
        std::vector<building::ParcelFootprint> scenery_facility_footprints;
        std::uint64_t scenery_facility_revision = 0U;
        std::uint64_t published_area_mesh_revision = 0U;
        std::int32_t riparian_tile_x = std::numeric_limits<std::int32_t>::min();
        std::int32_t riparian_tile_z = std::numeric_limits<std::int32_t>::min();
        std::uint64_t riparian_terrain_revision = 0U, riparian_road_revision = 0U,
            riparian_building_revision = 0U, riparian_facility_generation = 0U;
        bool riparian_mesh_active = false;
        graphics::RiparianStreamWorker riparian_worker;
        std::optional<std::pair<std::int32_t,std::int32_t>> riparian_prefetched;
        std::array<std::uint64_t,5> riparian_prefetch_key{};
        double scenery_velocity_x=0.0, scenery_velocity_z=0.0;
        double scenery_last_x=0.0, scenery_last_z=0.0;
        bool scenery_pose_valid=false;
        std::int64_t near_grass_tile_x = std::numeric_limits<std::int64_t>::min();
        std::int64_t near_grass_tile_z = std::numeric_limits<std::int64_t>::min();
        std::array<std::uint64_t,13U> near_grass_content_key{};
        graphics::NearGrassSurfaceMask near_grass_landscape_surfaces;
        std::uint64_t near_grass_landscape_generation = std::numeric_limits<std::uint64_t>::max();
        graphics::NearGrassMetrics near_grass_metrics{};
        std::size_t near_grass_vertex_count = 0U;
        bool near_grass_mesh_active = false;
        std::chrono::steady_clock::time_point near_grass_log_after{};
        graphics::NearGrassWorker near_grass_worker;
        std::uint64_t near_grass_submitted = 0U, near_grass_discarded = 0U;
        double near_grass_snapshot_max_ms = 0.0, near_grass_worker_max_ms = 0.0;
        const auto append_playable_city_dressing = [&](graphics::RoadRenderMesh& mesh,
            const graphics::GrowableBuildingMeshMetrics& building_metrics, bool landscape_only = false) {
            const auto landscape_started = std::chrono::steady_clock::now();
            parcel_life_dressing_metrics = {};
            // Parcel dressing is part of the ordinary game presentation, not
            // a benchmark-only fixture.  The blueprint contributes the large
            // static landscape when present, while player-grown cities still
            // receive the same restrained cars, planting and lot-edge props.
            // The authored growable builder can legitimately produce more than
            // the old 1.2M-vertex presentation ceiling.  A lower downstream
            // ceiling made a successful rebuild fail forever, leaving the GPU
            // on a stale revision.  Keep headroom for the optional landscape
            // and parcel-life pass at every supported city tier.
            // No population/object quota: uint32 indices are the renderer's
            // actual addressability safety limit. Local-detail residency below
            // controls cost without deleting city objects by ordinal.
            const std::size_t maximum_authored_vertices =
                std::numeric_limits<std::uint32_t>::max();
            const std::size_t maximum_authored_indices =
                std::numeric_limits<std::uint32_t>::max();
            // Blueprint is immutable for this application lifetime. Ordinary cities
            // also depend on roads; content hashes handle load/reset even when
            // topology version counters are reused. Terrain includes edited pages.
            const auto terrain_revision = terrain_heightfield.render_content_hash();
            const auto road_revision = playable_city_blueprint ? 0U : road_source_content_hash();
            if (!landscape_cache_valid || terrain_revision != landscape_terrain_revision ||
                road_revision != landscape_road_revision) {
                landscape_cache_complete = true;
                graphics::RoadRenderMesh next_landscape;
                std::vector<graphics::IndividualVisualRange> next_landscape_trees;
                std::vector<graphics::IndividualVisualRange> next_landscape_vehicles;
                graphics::LandscapeFoliage next_foliage;
                graphics::RoadRenderMesh next_foliage_pick_mesh;
                std::vector<graphics::IndividualVisualRange> next_foliage_pick_ranges;
                population_city_landscape_metrics = {};
                terrain_vegetation_metrics = {};
                if (playable_city_blueprint) {
                    const auto budget = app::population_city_landscape_budget(
                        playable_city_blueprint->config.target_population);
                    auto landscape = [&] {
                        if (prepared_fixture_landscape && prepared_fixture_landscape_terrain == terrain_revision) {
                            auto ready = std::move(*prepared_fixture_landscape);
                            prepared_fixture_landscape.reset();
                            return ready;
                        }
                        prepared_fixture_landscape.reset();
                        if (hachiyo_city_fixture && !playable_city_capture) {
                            auto package = app::load_hachiyo_landscape_package(
                                runtime_paths.asset_root / "worlds/hachiyo-landscape.mpx",
                                playable_city_blueprint->config, terrain_heightfield);
                            if (package) {
                                core::log(core::LogLevel::Info, "Hachiyo prebuilt landscape loaded");
                                return std::move(*package);
                            }
                        }
                        return app::build_population_city_landscape_mesh(
                            *playable_city_blueprint, &terrain_heightfield, false,
                            budget.vertices, budget.indices);
                    }();
                    population_city_landscape_metrics = landscape.metrics;
                    if (city_driveway_accesses != landscape.driveway_accesses) {
                        city_driveway_accesses = std::move(landscape.driveway_accesses);
                        ++city_driveway_revision;
                        city_driveway_access_snapshot=std::make_shared<const std::vector<graphics::RoadDrivewayAccess>>(
                            city_driveway_accesses);
                        road_cache.set_driveway_accesses(city_driveway_accesses);
                        city_driveway_accesses_dirty = true;
                    }
                    public_ground_reservations=std::move(landscape.public_ground_footprints);
                    public_ground_polygon_reservations=std::move(landscape.public_ground_polygons);
                    if (landscape.metrics.truncated) {
                        core::log_format(core::LogLevel::Warning,
                            "City landscape truncated: {} vertices / {} indices (limits {} / {})",
                            landscape.mesh.vertices.size(), landscape.mesh.indices.size(),
                            budget.vertices, budget.indices);
                        // The detailed landscape limit is an allocation-safety
                        // boundary, not an object-population cap. Preserve its
                        // complete prefix and continue into parcel ground; the
                        // former early return removed every private surface and
                        // boundary from an otherwise valid regional city.
                    }
                    next_landscape = std::move(landscape.mesh);
                    next_landscape_trees = std::move(landscape.trees);
                    next_landscape_vehicles = std::move(landscape.vehicles);
                    next_foliage = std::move(landscape.foliage);
                    next_foliage_pick_mesh = std::move(landscape.foliage_pick_mesh);
                    next_foliage_pick_ranges = std::move(landscape.foliage_pick_ranges);
                } else {
                    // Countryside trees are streamed through the dedicated
                    // world-tile instance layer below, not duplicated here.
                    next_landscape = keyart_world ? app::keyart::landscape(road_source,parcel_buildings) : graphics::RoadRenderMesh{};
                    if (!city_driveway_accesses.empty()) {
                        city_driveway_accesses.clear();
                        ++city_driveway_revision;
                        city_driveway_access_snapshot.reset();
                        road_cache.set_driveway_accesses({});
                        city_driveway_accesses_dirty = true;
                    }
                    public_ground_reservations.clear();
                    if(keyart_world)public_ground_reservations={app::keyart::school,app::keyart::grove,
                        app::keyart::park,app::keyart::parking,app::keyart::rotary,app::keyart::station_site,
                        app::keyart::bus_bay};
                    public_ground_polygon_reservations.clear();
                }
                cached_landscape_mesh = std::move(next_landscape);
                landscape_tree_pick_index.update(&cached_landscape_mesh,std::move(next_landscape_trees));
                landscape_foliage_pick_mesh = std::move(next_foliage_pick_mesh);
                landscape_tree_pick_index.add(&landscape_foliage_pick_mesh, next_foliage_pick_ranges);
                renderer.set_landscape_foliage(next_foliage);
                landscape_vehicle_pick_index.update(&cached_landscape_mesh,std::move(next_landscape_vehicles));
                ++static_individual_revision;
                landscape_terrain_revision = terrain_revision;
                landscape_road_revision = road_revision;
                landscape_cache_valid = true;
                ++landscape_cache_misses;
            } else ++landscape_cache_hits;
            if (!landscape_cache_complete) {
                landscape_build_ms = 0.0;
                parcel_dressing_build_ms = 0.0;
                return false;
            }
            if (landscape_only) return landscape_cache_complete;
            if (cached_landscape_mesh.vertices.size() > maximum_authored_vertices -
                    std::min(maximum_authored_vertices, mesh.vertices.size()) ||
                cached_landscape_mesh.indices.size() > maximum_authored_indices -
                    std::min(maximum_authored_indices, mesh.indices.size()) ||
                !append_rail_preview_mesh(mesh, cached_landscape_mesh)) {
                core::log(core::LogLevel::Warning, "City landscape exceeded authored mesh limits");
                return false;
            }
            const auto dressing_started = std::chrono::steady_clock::now();
            // Geometry-only dirty generation: occupancy animation does not
            // rebuild property subdivisions or rescan the road network.
            std::uint64_t ground_generation=1469598103934665603ULL;
            const auto ground_mix=[&](std::uint64_t v){ground_generation^=v;ground_generation*=1099511628211ULL;};
            ground_mix(road_source_content_hash());ground_mix(rail_network.state_hash());
            ground_mix(terrain_revision);ground_mix(landscape_cache_misses);
            const auto additional_ground=additional_ground_reservations ?
                additional_ground_reservations() : std::vector<building::ParcelFootprint>{};
            for(const auto& footprint:additional_ground)
                for(double value:{footprint.center_x,footprint.center_z,footprint.width,footprint.depth,footprint.rotation})
                    ground_mix(std::bit_cast<std::uint64_t>(value));
            for(const auto& parcel:parcel_buildings.parcels()) {
                ground_mix(parcel.id);ground_mix(parcel.generation);
                for(double value:{parcel.footprint.center_x,parcel.footprint.center_z,
                    parcel.footprint.width,parcel.footprint.depth,parcel.footprint.rotation})
                    ground_mix(std::bit_cast<std::uint64_t>(value));
            }
            for(const auto& facility:visual_civic.facilities()) {
                ground_mix(facility.id);ground_mix(std::bit_cast<std::uint64_t>(facility.x));
                ground_mix(std::bit_cast<std::uint64_t>(facility.z));
                ground_mix(std::bit_cast<std::uint64_t>(facility.rotation));
            }
            if(ground_generation!=parcel_ground_generation) {
                parcel_ground_plan={};parcel_ground_boundaries.clear();
                for(const auto& segment:road_source.segments()) {
                    if(segment.grade!=transport::RoadGrade::AtGrade)continue;
                    const auto* from=road_source.find_node(segment.from_node);
                    const auto* to=road_source.find_node(segment.to_node);
                    if(!from||!to)continue;
                    const auto points=transport::segment_centerline(segment,from->position,to->position);
                    const double half_width=transport::road_corridor_type(segment.profile).total_width*.5;
                    for(std::size_t i=1;i<points.size();++i)
                        parcel_ground_plan.corridors.push_back({{points[i-1].x,points[i-1].y},
                            {points[i].x,points[i].y},half_width});
                }
                std::unordered_map<rail::RailNodeId,graphics::parcel_ground::Point> ground_rail_nodes;
                for(const auto& node:rail_network.nodes())ground_rail_nodes.emplace(node.id,
                    graphics::parcel_ground::Point{node.x,node.z});
                for(const auto& edge:rail_network.edges()) {
                    if(!edge.enabled || edge.elevation_mode!=rail::RailElevationMode::Surface)continue;
                    const auto from=ground_rail_nodes.find(edge.from),to=ground_rail_nodes.find(edge.to);
                    if(from!=ground_rail_nodes.end()&&to!=ground_rail_nodes.end())
                        parcel_ground_plan.corridors.push_back({from->second,to->second,2.1});
                }
                for(const auto& footprint:public_ground_reservations)
                    parcel_ground_plan.reserve(graphics::parcel_ground::corners(footprint));
                for(const auto& footprint:additional_ground)
                    parcel_ground_plan.reserve(graphics::parcel_ground::corners(footprint));
                for(const auto& polygon:public_ground_polygon_reservations)
                    parcel_ground_plan.reserve(polygon);
                for(const auto& facility:visual_civic.facilities()) {
                    const auto [width,depth]=civic_facility_dimensions(facility.service, facility.archetype);
                    parcel_ground_plan.reserve(graphics::parcel_ground::corners(
                        {facility.x,facility.z,width,depth,facility.rotation}));
                }
                for(const auto& station:rail_network.stations()) {
                    const auto site = rail::rail_station_site_layout(station,
                        rail_network.station_heading_radians(station.id));
                    for (const auto& footprint : site.protected_footprints())
                        parcel_ground_plan.reserve(graphics::parcel_ground::corners(footprint));
                }
                for(const auto& depot:rail_network.depots())
                    parcel_ground_plan.reserve(graphics::parcel_ground::corners(
                        rail_depot_site(depot.x,depot.z,depot.heading_radians).footprint));
                parcel_ground_plan.prepare(parcel_buildings.parcels());
                parcel_ground_generation=ground_generation;
            }
            landscape_build_ms = std::chrono::duration<double, std::milli>(dressing_started - landscape_started).count();
            const std::unordered_set<building::BuildingId> rendered_authored_buildings(
                building_metrics.rendered_building_ids.begin(),
                building_metrics.rendered_building_ids.end());
            parcel_dressing_cache.begin_update();
            parcel_vehicle_pick_index.clear();parcel_person_pick_index.clear();parcel_tree_pick_index.clear();
            selection_parcel_scene.reset();
            for (const auto& building : parcel_buildings.buildings()) {
                const auto* parcel = std::as_const(parcel_buildings).find(building.parcel);
                if (parcel == nullptr) continue;
                const auto remaining_vertices = maximum_authored_vertices -
                    std::min(maximum_authored_vertices, mesh.vertices.size());
                const auto remaining_indices = maximum_authored_indices -
                    std::min(maximum_authored_indices, mesh.indices.size());
                if (remaining_vertices == 0U || remaining_indices == 0U) {
                    ++parcel_life_dressing_metrics.budget_rejected;
                    break;
                }
                const graphics::ParcelLifeDressingBudget budget{
                    remaining_vertices, remaining_indices,
                    std::numeric_limits<std::size_t>::max()};
                // ParcelLife owns private paving in both normal and generated
                // cities. Landscape no longer paints an oversized second lot
                // underneath it, so furniture shares the real terrain pivot.
                const float parcel_surface_lift = 0.0F;
                const auto ground_y = static_cast<float>(terrain_heightfield.sample_render_height(
                    parcel->footprint.center_x, parcel->footprint.center_z)) + parcel_surface_lift;
                graphics::ParcelLifeDressingContext context{};
                context.authored_surface_override=keyart_world;
                context.landscaped_backland=terrain_heightfield.config().generator_version==
                    terrain::terrain_generator_new200k_version;
                if (((playable_city_blueprint && playable_city_blueprint->config.enable_megaregion) ||
                    parcel_buildings.buildings().size()>=8192U) && growable_detail_focus.enabled) {
                    const auto distance = std::hypot(
                        parcel->footprint.center_x - growable_detail_focus.x,
                        parcel->footprint.center_z - growable_detail_focus.z);
                    context.surface_only = distance > growable_detail_focus.radius;
                }
                auto [ground_it,new_ground]=parcel_ground_boundaries.try_emplace(parcel->id);
                if(new_ground) {
                    ground_it->second=parcel_ground_plan.property(*parcel,parcel_buildings.parcels(),
                        graphics::parcel_ground::property_extension(building,
                            terrain_heightfield.config().generator_version));
                    // Never infer developed ground over water or a steep
                    // unengineered slope; keep the recorded lot in that case.
                    bool supported=ground_it->second.size()>=3;
                    for(std::size_t i=0;i<ground_it->second.size()&&supported;++i) {
                        const auto a=ground_it->second[i],b=ground_it->second[(i+1)%ground_it->second.size()];
                        const auto samples=static_cast<unsigned>(std::ceil(std::hypot(b[0]-a[0],b[1]-a[1])/3.))+1U;
                        for(unsigned step=0;step<=samples;++step) {
                            const double t=static_cast<double>(step)/samples;
                            const double y=terrain_heightfield.sample_render_height(a[0]+(b[0]-a[0])*t,a[1]+(b[1]-a[1])*t);
                            if(y<=terrain_heightfield.config().water_level+.08 || std::abs(y-ground_y)>1.25) {supported=false;break;}
                        }
                    }
                    if(!supported)ground_it->second=graphics::parcel_ground::corners(parcel->footprint);
                }
                context.ground_boundary=ground_it->second;
                context.sample_ground_height = [&terrain_heightfield, parcel_surface_lift](
                    double world_x, double world_z) {
                    return static_cast<float>(terrain_heightfield.sample_render_height(
                        world_x, world_z)) + parcel_surface_lift;
                };
                const auto* binding = parcel_buildings.asset_binding(building.id);
                const auto presentation = graphics::resolve_presentation_binding(growable_building_catalog, building, *parcel, binding, graphics::generated_buildings_only());
                binding = presentation ? &*presentation : nullptr;
                const auto* document = binding != nullptr && rendered_authored_buildings.contains(building.id) ?
                    growable_building_catalog.resolve(binding->revision) : nullptr;
                if (document != nullptr) {
                    context.authored_complete_site = graphics::is_procedural_building(*document);
                    graphics::collect_yard_plants(context,*document,binding->scale,binding->offset_x,binding->offset_z);
                    context.townhouse_frontage=graphics::owns_townhouse_lot(*document);
                    context.piloti_frontage=assets::piloti_house::owns_lot(*document);
                    context.photo_detached_index=binding->revision.revision>=1 ?
                        assets::photo_building_sites::index(*document) : -1;
                    context.surface_override = binding->surface_override;
                    context.building_mesh_present =
                        rendered_authored_buildings.contains(building.id);
                    context.building_occupancy =
                        building::fitted_building_occupancy_footprint(
                            parcel->footprint,
                            document->growable.footprint_width,
                            document->growable.footprint_depth,
                            binding->scale, binding->offset_x, binding->offset_z);
                    if (context.townhouse_frontage || context.piloti_frontage || context.photo_detached_index>=0) {
                        const auto& f=*context.building_occupancy;
                        const auto grounding=graphics::sample_building_grounding(&terrain_heightfield,
                            f.center_x,f.center_z,f.rotation,f.width,f.depth);
                        if (grounding.valid) {
                            if(context.townhouse_frontage)context.townhouse_house_height=grounding.placement_height;
                            if(context.piloti_frontage)context.piloti_house_height=grounding.placement_height;
                            if(context.photo_detached_index>=0)context.photo_detached_house_height=grounding.placement_height;
                        }
                    }
                    // Follow the actual authored front landing, including
                    // off-centre walk-up entrances, rather than the body centre.
                    // Rear/side shop slabs are not street entrance anchors.
                    for (const auto& object : document->objects) {
                        if (object.name != "Street entrance threshold" &&
                            object.name != "Entrance step" &&
                            object.name != "Reference lobby landing" &&
                            object.name != "Reference shopfront floor") continue;
                        const float outer_z = object.position[2] + object.dimensions[2] * .5F;
                        if (outer_z < document->growable.footprint_depth * .25F) continue;
                        context.entrance_local = std::array<float, 2>{
                            object.position[0] * binding->scale + binding->offset_x,
                            outer_z * binding->scale + binding->offset_z};
                        break;
                    }
                } else {
                    const graphics::BuildingInstance* fallback_instance = nullptr;
                    if (parcel->chunk_index < parcel_visual_pages.size()) {
                        const auto& instances =
                            parcel_visual_pages[parcel->chunk_index].instances;
                        const auto found = std::lower_bound(instances.begin(),
                            instances.end(), building.id,
                            [](const graphics::BuildingInstance& candidate,
                                building::BuildingId id) {
                                return candidate.stable_id < id;
                            });
                        if (found != instances.end() &&
                            found->stable_id == building.id) {
                            fallback_instance = &*found;
                        }
                    }
                    context.building_mesh_present = fallback_instance != nullptr;
                    if (fallback_instance != nullptr) {
                        if (const auto* asset = building_projection.assets().find(
                                fallback_instance->asset_id)) {
                            auto occupied = parcel->footprint;
                            // Use the dimensions actually sent to the fallback
                            // renderer.  Re-fitting them here would incorrectly
                            // shrink the 0.35 minimum-scale narrow-lot case.
                            occupied.width = static_cast<double>(
                                asset->footprint_width * fallback_instance->scale);
                            occupied.depth = static_cast<double>(
                                asset->footprint_depth * fallback_instance->scale);
                            context.building_occupancy = occupied;
                        } else {
                            context.building_mesh_present = false;
                        }
                    }
                }
                const auto& dressing = parcel_dressing_cache.get(*parcel, building,
                    building.variation_seed, budget, ground_y, context, terrain_revision);
                if (!append_rail_preview_mesh(mesh, dressing.mesh)) break;
                parcel_vehicle_pick_index.add(&dressing.individuals.mesh,dressing.individuals.vehicles);
                parcel_person_pick_index.add(&dressing.individuals.mesh,dressing.individuals.people);
                parcel_tree_pick_index.add(&dressing.individuals.mesh,dressing.individuals.trees);
                const auto& added = dressing.metrics;
                parcel_life_dressing_metrics.props += added.props;
                parcel_life_dressing_metrics.vertices += added.vertices;
                parcel_life_dressing_metrics.indices += added.indices;
                parcel_life_dressing_metrics.budget_rejected += added.budget_rejected;
                for (std::size_t family = 0U;
                    family < graphics::ParcelLifePropFamilyCount; ++family) {
                    parcel_life_dressing_metrics.family_counts[family] +=
                        added.family_counts[family];
                    parcel_life_dressing_metrics.family_vertices[family] +=
                        added.family_vertices[family];
                    parcel_life_dressing_metrics.family_indices[family] +=
                        added.family_indices[family];
                }
            }
            parcel_dressing_cache.end_update();
            ++static_individual_revision;
            parcel_dressing_build_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - dressing_started).count();
            return mesh.vertices.size() <= maximum_authored_vertices &&
                mesh.indices.size() <= maximum_authored_indices;
        };
        startup_stage(.38F, L"街並みを組み立てています", L"Preparing building geometry");
        if (!defer_initial_city_mesh) {
            const auto authored_mesh_started = std::chrono::steady_clock::now();
            std::string authored_error;
            if (!graphics::build_growable_building_mesh(parcel_buildings,
                    growable_building_catalog, runtime_paths.asset_root,
                    &terrain_heightfield, 0U, authored_building_mesh,
                    &authored_building_metrics, &authored_error, growable_detail_focus)) {
                core::log_format(core::LogLevel::Warning,
                    "Authored growable mesh initialization skipped: {}", authored_error);
            }
            const auto authored_mesh_ms = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - authored_mesh_started).count();
            if (playable_city_blueprint)
                core::log_format(core::LogLevel::Info,
                    "Playable city authored mesh: {} buildings, {} vertices ({} body vertices, {} skipped) in {:.3f} ms",
                    authored_building_metrics.authored_buildings,
                    authored_building_mesh.vertices.size(), authored_building_metrics.body_vertices,
                    authored_building_metrics.skipped_limits, authored_mesh_ms);
        }
        startup_stage(.48F, L"道路・敷地・緑地を整えています", L"Preparing streets and landscape");
        const auto city_dressing_started = std::chrono::steady_clock::now();
        parcel_visual_pages = graphics::project_parcel_buildings(parcel_buildings,
            building_projection.assets(), 0U, nullptr, &terrain_heightfield,
            &authored_building_metrics.rendered_building_ids);
        parcel_projection_cache_valid = false;
        if (regional_city_fixture && playable_city_capture &&
            authored_building_metrics.skipped_limits != 0U)
            throw std::runtime_error("Regional capture rejected: building bodies exceeded geometry budget");
        const bool initial_city_dressing_complete = append_playable_city_dressing(
            authored_building_mesh, authored_building_metrics, defer_initial_city_mesh);
        if (playable_city_capture && !initial_city_dressing_complete)
            throw std::runtime_error("Capture rejected: incomplete city landscape/life dressing");
        if (playable_city_blueprint) {
            const auto city_dressing_ms = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - city_dressing_started).count();
            core::log_format(core::LogLevel::Info,
                "Playable city landscape/life dressing: {} vertices, {} props in {:.3f} ms",
                population_city_landscape_metrics.vertex_count +
                    parcel_life_dressing_metrics.vertices,
                parcel_life_dressing_metrics.props, city_dressing_ms);
            core::log_format(core::LogLevel::Info,
                "City dressing phases: landscape={:.3f} ms parcel_life={:.3f} ms",
                landscape_build_ms,parcel_dressing_build_ms);
            double property_area=0;
            for(const auto& [id,boundary]:parcel_ground_boundaries) {
                (void)id;property_area+=graphics::parcel_ground::area(boundary);
            }
            core::log_format(core::LogLevel::Info,
                "Parcel ground ownership: {} properties, {:.3f} m2, {} public footprints, {} public polygons",
                parcel_ground_boundaries.size(),property_area,public_ground_reservations.size(),
                public_ground_polygon_reservations.size());
            for(std::size_t family=0;family<graphics::ParcelLifePropFamilyCount;++family)
                core::log_format(core::LogLevel::Info,
                    "Parcel life family {}: {} props / {} vertices / {} indices",
                    family,parcel_life_dressing_metrics.family_counts[family],
                    parcel_life_dressing_metrics.family_vertices[family],
                    parcel_life_dressing_metrics.family_indices[family]);
        }
        std::optional<std::array<double, 2U>> visual_building_location;
        const auto append_visual_scene_building = [&] {
            if (visual_scene == L"terrain-showcase" || visual_scene == L"road-earthwork" ||
                visual_scene == L"chiba-earthwork" || road_visual_fixture) {
                parcel_visual_pages.clear();
                return;
            }
            if (visual_scene != L"building-slope" ||
                building_projection.assets().archetypes().empty()) return;
            const auto* selected_asset = building_projection.assets().find(3U);
            const auto& asset = selected_asset != nullptr ? *selected_asset :
                building_projection.assets().archetypes().front();
            constexpr float scale = 0.35F;
            graphics::BuildingGroundingSample best{};
            double best_x = visual_building_location ? (*visual_building_location)[0] : benchmark_focus_x;
            double best_z = visual_building_location ? (*visual_building_location)[1] : benchmark_focus_z;
            if (!visual_building_location) {
                for (double dz = -1024.0; dz <= 1024.0; dz += 16.0) {
                    for (double dx = -1024.0; dx <= 1024.0; dx += 16.0) {
                        const auto candidate = graphics::sample_building_grounding(&terrain_heightfield,
                            benchmark_focus_x + dx, benchmark_focus_z + dz, 0.35,
                            static_cast<double>(asset.footprint_width) * scale,
                            static_cast<double>(asset.footprint_depth) * scale);
                        if (!candidate.valid || candidate.footprint_slope > 0.28) continue;
                        if (!best.valid || candidate.footprint_slope > best.footprint_slope) {
                            best = candidate;
                            best_x = benchmark_focus_x + dx;
                            best_z = benchmark_focus_z + dz;
                        }
                    }
                }
                if (!best.valid) return;
                visual_building_location = std::array<double, 2U>{best_x, best_z};
            } else {
                best = graphics::sample_building_grounding(&terrain_heightfield,
                    best_x, best_z, 0.35,
                    static_cast<double>(asset.footprint_width) * scale,
                    static_cast<double>(asset.footprint_depth) * scale);
                if (!best.valid) return;
            }
            benchmark_focus_x = best_x;
            benchmark_focus_z = best_z;
            graphics::BuildingInstance instance{};
            instance.stable_id = 0x56495355414C534CULL;
            instance.asset_id = asset.id;
            instance.flags = 1U;
            instance.position_x = static_cast<float>(best_x);
            instance.position_y = best.placement_height;
            instance.position_z = static_cast<float>(best_z);
            instance.rotation = 0.35F;
            instance.scale = scale;
            instance.foundation_depth = best.foundation_depth;
            graphics::BuildingVisualPage page{};
            page.resident = true;
            page.minimum_x = best_x - 24.0;
            page.minimum_z = best_z - 24.0;
            page.maximum_x = best_x + 24.0;
            page.maximum_z = best_z + 24.0;
            page.instances.push_back(instance);
            parcel_visual_pages.clear();
            parcel_visual_pages.push_back(std::move(page));
        };
        append_visual_scene_building();
        graphics::GrowableBuildingGalleryLayout building_gallery_layout{};
        if (building_visual_capture) {
            std::string gallery_error;
            if (!graphics::build_growable_building_gallery_mesh(
                    growable_building_catalog, runtime_paths.asset_root,
                    authored_building_mesh, &building_gallery_layout, &gallery_error)) {
                throw std::runtime_error("could not build building visual gallery: " + gallery_error);
            }
            parcel_visual_pages.clear();
            authored_building_metrics = {};
            authored_building_metrics.authored_buildings = building_gallery_layout.building_count;
        }
        graphics::GrowableBuildingGalleryLayout fallback_building_gallery_layout{};
        if (fallback_building_capture) {
            const auto archetypes = building_projection.assets().archetypes();
            if (archetypes.size() != 23U)
                throw std::runtime_error("fallback building capture requires all 23 archetypes");
            constexpr std::size_t columns = 6U;
            constexpr double column_spacing = 34.0;
            constexpr double row_spacing = 36.0;
            graphics::BuildingVisualPage page{};
            page.resident = true;
            page.minimum_x = -120.0;
            page.minimum_z = -78.0;
            page.maximum_x = 120.0;
            page.maximum_z = 78.0;
            page.instances.reserve(archetypes.size());
            double maximum_height = 0.0;
            for (std::size_t index = 0U; index < archetypes.size(); ++index) {
                if (quality_index>=0 && index!=static_cast<std::size_t>(quality_index)) continue;
                const auto& asset = archetypes[index];
                const auto row = index / columns;
                const auto column = index % columns;
                const auto row_count = std::min(columns, archetypes.size() - row * columns);
                const double x = quality_index>=0 ? 0.0 : (static_cast<double>(column) -
                    (static_cast<double>(row_count) - 1.0) * 0.5) * column_spacing;
                const double z = quality_index>=0 ? 0.0 : (static_cast<double>(row) - 1.5) * row_spacing;
                const float scale = std::clamp(13.0F /
                    std::max(asset.footprint_width, asset.footprint_depth), 0.45F, 1.35F);
                const auto grounding = graphics::sample_building_grounding(
                    &terrain_heightfield, x, z, 0.0,
                    static_cast<double>(asset.footprint_width) * scale,
                    static_cast<double>(asset.footprint_depth) * scale);
                graphics::BuildingInstance instance{};
                instance.stable_id = 0x46414C4C00000000ULL + asset.id;
                instance.visual_seed = instance.stable_id ^ 0x4D4554524F504C58ULL;
                instance.asset_id = asset.id;
                instance.flags = 1U;
                instance.lod = static_cast<std::uint8_t>(graphics::BuildingVisualLod::Near);
                instance.material_variant = static_cast<std::uint8_t>(
                    asset.id % asset.material_variant_count);
                instance.roof_variant = static_cast<std::uint8_t>(asset.id % 4U);
                instance.window_variant = static_cast<std::uint8_t>((asset.id / 2U) % 4U);
                instance.prop_variant = static_cast<std::uint8_t>((asset.id / 3U) % 4U);
                instance.position_x = static_cast<float>(x);
                instance.position_y = grounding.valid ? grounding.placement_height : 0.0F;
                instance.position_z = static_cast<float>(z);
                instance.scale = scale;
                instance.foundation_depth = grounding.valid ? grounding.foundation_depth : 0.18F;
                page.instances.push_back(instance);
                maximum_height = std::max(maximum_height,
                    static_cast<double>(asset.height) * scale * 1.36);
            }
            parcel_visual_pages.clear();
            parcel_visual_pages.push_back(std::move(page));
            authored_building_mesh = {};
            authored_building_metrics = {};
            fallback_building_gallery_layout.building_count = archetypes.size();
            fallback_building_gallery_layout.center_x = 0.0;
            fallback_building_gallery_layout.center_z = 0.0;
            fallback_building_gallery_layout.width = column_spacing *
                static_cast<double>(columns);
            fallback_building_gallery_layout.depth = row_spacing * 4.0;
            fallback_building_gallery_layout.maximum_height = maximum_height;
        }
        constexpr std::array<std::string_view, 6U> asset_utility_capture_slugs{{
            "coal_power_plant", "nuclear_power_plant", "mega_solar",
            "wind_turbine", "water_pump_station", "sewage_pump_station",
        }};
        graphics::GrowableBuildingGalleryLayout asset_utility_gallery_layout{};
        std::optional<double> rail_grade_capture_portal_x;
        std::optional<std::chrono::steady_clock::time_point> rail_grade_capture_wait_started;
        std::uint32_t rail_grade_capture_ready_frames = 0U;
        if (asset_utility_capture && quality_index<0) {
            constexpr std::array<std::array<double, 2U>, 6U> placements{{
                {{-76.0, -40.0}}, {{0.0, -40.0}}, {{76.0, -40.0}},
                {{-76.0, 40.0}}, {{0.0, 40.0}}, {{76.0, 40.0}},
            }};
            graphics::RoadRenderMesh gallery;
            double maximum_height = 0.0;
            for (std::size_t index = 0U; index < asset_utility_capture_slugs.size(); ++index) {
                const auto project_path = runtime_paths.asset_root / "projects" / "utilities" /
                    (std::string(asset_utility_capture_slugs[index]) + ".massetproj");
                assets::AssetDocument project;
                std::string gallery_error;
                if (!assets::load_document(project_path, project, &gallery_error))
                    throw std::runtime_error("could not load utility gallery asset " +
                        project_path.string() + ": " + gallery_error);
                graphics::RoadRenderMesh specimen;
                if (!graphics::build_asset_preview_mesh(runtime_paths.asset_root, project,
                        specimen, &gallery_error))
                    throw std::runtime_error("could not build utility gallery asset " +
                        project.name + ": " + gallery_error);
                for (const auto& vertex : specimen.vertices)
                    maximum_height = std::max(maximum_height,
                        static_cast<double>(vertex.position[1]));
                graphics::transform_asset_preview_mesh(specimen,
                    placements[index][0], 0.02, placements[index][1], 0.0);
                if (!append_rail_preview_mesh(gallery, specimen))
                    throw std::runtime_error("utility gallery mesh exceeds index limits");
            }
            authored_building_mesh = std::move(gallery);
            parcel_visual_pages.clear();
            authored_building_metrics = {};
            authored_building_metrics.authored_buildings =
                asset_utility_capture_slugs.size();
            asset_utility_gallery_layout.building_count =
                asset_utility_capture_slugs.size();
            asset_utility_gallery_layout.center_x = 0.0;
            asset_utility_gallery_layout.center_z = 0.0;
            asset_utility_gallery_layout.width = 218.0;
            asset_utility_gallery_layout.depth = 138.0;
            asset_utility_gallery_layout.maximum_height = maximum_height;
        }
        if (quality_reference_terrain_edit) {
            for (int tz=-1;tz<=1;++tz) for (int tx=-1;tx<=1;++tx)
                (void)terrain_heightfield.ensure_resident({tx,tz});
            const auto edit=terrain::apply_terrain_brush(terrain_heightfield,
                {terrain::TerrainEditOperation::Raise,35.0,10.0,8.0,3.0,0.0,terrain::TerrainBrushFalloff::Smooth});
            if (!edit.success) throw std::runtime_error("reference terrain control edit failed");
        }
        std::optional<app::cities2_comparison::Scene> cities2_scene;
