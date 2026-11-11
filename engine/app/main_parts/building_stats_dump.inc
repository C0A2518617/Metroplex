        if (!building_stats_argument.empty()) {
            if (!playable_city_fixture)
                throw std::runtime_error("--dump-building-stats requires --play-city");
            std::vector<graphics::GrowableBuildingPhysicalBounds> captured;
            std::string error;
            if (!graphics::capture_growable_building_physical_bounds(parcel_buildings,
                    growable_building_catalog, runtime_paths.asset_root, &terrain_heightfield,
                    utility_tick, captured, nullptr, &error))
                throw std::runtime_error("building stats bounds: " + error);
            const std::filesystem::path path(building_stats_argument);
            std::error_code directory_error;
            if (!path.parent_path().empty())
                std::filesystem::create_directories(path.parent_path(), directory_error);
            if (directory_error) throw std::runtime_error("building stats directory: " + directory_error.message());
            std::ofstream out(path, std::ios::trunc);
            if (!out) throw std::runtime_error("cannot open building stats output");
            std::unordered_map<building::BuildingId, const building::BuildingEntity*> entities;
            for (const auto& entity : parcel_buildings.buildings()) entities.emplace(entity.id, &entity);
            std::size_t written = 0, roof_missing = 0, facade_missing = 0;
            std::map<std::string,std::size_t> asset_counts;
            double min_x = 0, max_x = 0, min_z = 0, max_z = 0;
            constexpr std::size_t limit = 50'000;
            constexpr std::array<const char*, 5> uses{"residential", "commercial", "industrial", "mixed", "office"};
            constexpr std::array<const char*, 3> densities{"low", "medium", "high"};
            for (const auto& bounds : captured) {
                if (written == limit) break;
                const auto it = entities.find(bounds.building_id);
                if (it == entities.end() || !std::isfinite(bounds.width) || !std::isfinite(bounds.depth) ||
                    !std::isfinite(bounds.height) || !std::isfinite(bounds.center_x) || !std::isfinite(bounds.center_z) ||
                    bounds.width <= 0 || bounds.depth <= 0 || bounds.height <= 0) continue;
                const auto& entity = *it->second;
                const auto use = static_cast<std::size_t>(entity.land_use);
                const auto density = static_cast<std::size_t>(entity.development_level);
                const char* roof = nullptr;
                std::string texture;
                std::array<float, 3> tint{};
                bool has_facade = false;
                const auto* parcel = parcel_buildings.find(entity.parcel);
                if (parcel && entity.lifecycle != building::BuildingLifecycleState::UnderConstruction) {
                    const auto binding = graphics::resolve_presentation_binding(growable_building_catalog, entity,
                        *parcel, parcel_buildings.asset_binding(entity.id), graphics::generated_buildings_only());
                    const auto* doc = binding ? growable_building_catalog.resolve(binding->revision) : nullptr;
                    if (doc) ++asset_counts[doc->name];
                    if (doc && graphics::is_procedural_building(*doc)) {
                        const auto seed = entity.variation_seed == 0U ? entity.id : entity.variation_seed;
                        const auto resolved = assets::resolve_asset_appearance(*doc, seed);
                        bool flat = false, gable = false, hip = false, other = false;
                        for (const auto& object : resolved.document.objects) {
                            const auto& name = object.name;
                            flat |= name.find("thick flat roof deck") != std::string::npos;
                            gable |= name.find("closed gable infill") != std::string::npos;
                            hip |= name.find("hip corner flashing") != std::string::npos;
                            other |= name.find("shed high wall closure") != std::string::npos ||
                                name.find("northlight glazing") != std::string::npos ||
                                name.find("butterfly valley channel") != std::string::npos;
                        }
                        // Mixed roof types are not reduced to a misleading single class.
                        // Hip and mansard share the same generated markers.
                        if (!hip && static_cast<int>(flat) + static_cast<int>(gable) + static_cast<int>(other) == 1)
                            roof = flat ? "flat" : gable ? "gable" : "other";
                        std::vector<double> wall_area(resolved.document.materials.size(), 0.0);
                        for (const auto& object : resolved.document.objects) {
                            const double repeat = static_cast<double>(object.array_count[0]) * object.array_count[1] * object.array_count[2];
                            for (std::size_t face = 0; face < 4; ++face) {
                                const auto slot = object.face_materials[face];
                                if (slot < wall_area.size())
                                    wall_area[slot] += repeat * object.dimensions[1] * object.dimensions[face < 2 ? 0 : 2];
                            }
                        }
                        double largest = 0;
                        for (std::size_t i = 0; i < wall_area.size(); ++i) {
                            const auto& material = resolved.document.materials[i];
                            if (wall_area[i] > largest && material.name.find("[pg:wall-") != std::string::npos) {
                                largest = wall_area[i]; texture = material.texture;
                                std::copy_n(material.base_color.begin(), 3, tint.begin()); has_facade = true;
                            }
                        }
                    }
                }
                if (!roof) ++roof_missing;
                if (!has_facade) ++facade_missing;
                app::write_building_stats_line(out, static_cast<unsigned long long>(entity.id),
                    use < uses.size() ? uses[use] : "unknown", density < densities.size() ? densities[density] : "unknown",
                    entity.floor_count, bounds.width, bounds.depth, bounds.height, roof, texture, has_facade ? tint.data() : nullptr);
                if (written == 0) { min_x = max_x = bounds.center_x; min_z = max_z = bounds.center_z; }
                min_x = std::min(min_x, bounds.center_x); max_x = std::max(max_x, bounds.center_x);
                min_z = std::min(min_z, bounds.center_z); max_z = std::max(max_z, bounds.center_z);
                ++written;
            }
            out.close();
            if (!out) throw std::runtime_error("building stats write failed");
            core::log_format(core::LogLevel::Info,
                "Building stats: parcel_entities={} bounds={} written={} roof_missing={} facade_missing={} limit={} center_range_x=[{},{}] center_range_z=[{},{}] metres; excludes other render paths and unresolved bounds; path={}",
                parcel_buildings.buildings().size(), captured.size(), written, roof_missing, facade_missing, limit,
                min_x, max_x, min_z, max_z, path.string());
            for (const auto& [asset_name, count] : asset_counts)
                core::log_format(core::LogLevel::Info, "Building stats asset: {} = {}", asset_name, count);
            core::shutdown_logging();
            return 0;
        }
