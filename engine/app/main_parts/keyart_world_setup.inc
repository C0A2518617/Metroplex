                const auto keyart_started = std::chrono::steady_clock::now();
                const auto& layout = app::keyart::make_layout();
                app::keyart::populate(parcel_buildings, growable_building_catalog, layout);
                // Occupancy belongs to completed entities. The modest aggregate
                // population supplies people/road activity without growing a city.
                for (std::size_t i = 0; i < utility_world.chunks().size(); ++i) {
                    std::uint64_t residents = 0;
                    for (const auto& p : parcel_buildings.parcels()) if (p.chunk_index == i &&
                            p.land_use == building::BuildingUse::Residential) residents += 3;
                    (void)utility_world.set_chunk_population(utility_world.chunks()[i].coord(), residents);
                }
                visual_demography.reset(utility_tick, utility_world.total_population());
                const auto* school_chunk = utility_world.find_nearest_world_chunk(565, 642, zoning.config().chunk_world_size);
                if (!school_chunk || !visual_civic.create_facility(civic::CivicServiceType::Education,
                        school_chunk->coord(), civic_facility_capacity, civic::CivicFacilityArchetype::Standard,
                        true, 565, 642, 0))
                    throw std::runtime_error("Keyart school creation failed");
                app::keyart::trees(placed_props, parcel_buildings);
                props_dirty = true;
                // An actual two-stop bus service uses the rotary and shopping
                // street, with normal RegionalTransport routing and motion.
                app::keyart::bus(regional_transport, road_source, corridor_runtime.bindings());
                refresh_regional_transport(true);
                // Put the actual train in the central composition before frame
                // zero. Subsequent MV frames continue through the normal ticks.
                app::keyart::prime_train(generic_rail_vehicle_runtime, rail_network);
                // Depth of field stays off: the capture "look" tilt-shift blurs only
                // the far band at the top of the frame (user: blur only distance).
                (void)visual_tuning.set(graphics::VisualTuningId::PlayDof, 0);
                // MV captures run in photo mode, whose lens (photo_blur 1.0,
                // autofocus) blurred the whole foreground. Keyart uses no lens.
                photo_blur = 0.0F;
                landscape_cache_valid = false;
                terrain_road_dependencies.rebuild(terrain_heightfield, road_source);
                (void)rebuild_authored_buildings();
                page_upload_required = building_upload_required = geometry_dirty = true;
                std::vector<std::string> used_specs;
                for (const auto& binding : parcel_buildings.asset_bindings()) {
                    if (const auto* asset = growable_building_catalog.resolve(binding.revision)) {
                        const auto id = app::keyart::spec_id(*asset);
                        if (std::find(used_specs.begin(), used_specs.end(), id) == used_specs.end()) used_specs.push_back(id);
                    }
                }
                for (const auto& id : used_specs) core::log_format(core::LogLevel::Info, "Keyart asset: {}", id);
                std::array<std::size_t,8> land_counts{};
                const auto& land = app::keyart::land_plan();
                for (const auto& plot : land.plots) ++land_counts[static_cast<unsigned>(plot.use)];
                core::log_format(core::LogLevel::Info,
                    "Keyart land: {} blocks, {} field blocks; {} homes, {} apartments, {} shops, {} vegetable fields, {} greenhouses, {} orchards, {} parking lots, {} vacant lots; {} alley spans",
                    land.residential_blocks, land.field_blocks, land_counts[0], land_counts[1], land_counts[2],
                    land_counts[3], land_counts[4], land_counts[5], land_counts[6], land_counts[7],
                    std::count(layout.alleys.begin(), layout.alleys.end(), true));
                std::size_t private_drives = 0;
                double private_length = 0, private_min = 1e9, private_max = 0;
                for (const auto& edge : layout.land.edges) if (edge.private_drive) {
                    const double length = std::hypot(edge.b.x-edge.a.x, edge.b.y-edge.a.y);
                    ++private_drives; private_length += length;
                    private_min = std::min(private_min,length); private_max = std::max(private_max,length);
                }
                std::array<std::size_t,2> residential_counts{}, apartment_counts{};
                double home_area = 0, roof_area = 0, wall_area = 0;
                for (const auto& parcel : parcel_buildings.parcels()) {
                    if (parcel.land_use != building::BuildingUse::Residential) continue;
                    const auto* entity = parcel_buildings.find(parcel.building);
                    const auto* binding = entity ? parcel_buildings.asset_binding(entity->id) : nullptr;
                    const auto* asset = binding ? growable_building_catalog.resolve(binding->revision) : nullptr;
                    if (!asset) continue;
                    const auto group = app::keyart::station_core(parcel.footprint.center_x,parcel.footprint.center_z) ? 1U : 0U;
                    ++residential_counts[group];
                    if (entity->development_level == building::DevelopmentDensity::Medium) {++apartment_counts[group];continue;}
                    const auto traits = app::keyart::traits(app::keyart::spec_id(*asset));
                    const double scale_area = double(binding->scale)*binding->scale;
                    home_area += parcel.area; roof_area += traits.roof_area*scale_area; wall_area += traits.wall_area*scale_area;
                }
                core::log_format(core::LogLevel::Info,
                    "Keyart access: {} private drives, {:.1f} m total, {:.1f}-{:.1f} m long, 25-35 m target mouth cadence (unsuitable corners omitted); house projected roof/site {:.1f}%, wall/site {:.1f}%; apartments residential {}/{}, station {}/{}",
                    private_drives, private_length, private_drives ? private_min : 0., private_max,
                    home_area ? 100*roof_area/home_area : 0., home_area ? 100*wall_area/home_area : 0.,
                    apartment_counts[0], residential_counts[0], apartment_counts[1], residential_counts[1]);
                core::log_format(core::LogLevel::Info,
                    "Keyart ready: {} buildings, {} roads, {} trees, {} residents; placement {:.1f} ms",
                    parcel_buildings.buildings().size(), road_source.segments().size(), placed_props.size(),
                    utility_world.total_population(), std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - keyart_started).count());
