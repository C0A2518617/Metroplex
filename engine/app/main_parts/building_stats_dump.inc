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
            std::size_t written = 0;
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
                app::write_building_stats_line(out, static_cast<unsigned long long>(entity.id),
                    use < uses.size() ? uses[use] : "unknown", density < densities.size() ? densities[density] : "unknown",
                    entity.floor_count, bounds.width, bounds.depth, bounds.height);
                if (written == 0) { min_x = max_x = bounds.center_x; min_z = max_z = bounds.center_z; }
                min_x = std::min(min_x, bounds.center_x); max_x = std::max(max_x, bounds.center_x);
                min_z = std::min(min_z, bounds.center_z); max_z = std::max(max_z, bounds.center_z);
                ++written;
            }
            out.close();
            if (!out) throw std::runtime_error("building stats write failed");
            core::log_format(core::LogLevel::Info,
                "Building stats: parcel_entities={} bounds={} written={} limit={} center_range_x=[{},{}] center_range_z=[{},{}] metres; excludes other render paths and unresolved bounds; path={}",
                parcel_buildings.buildings().size(), captured.size(), written, limit,
                min_x, max_x, min_z, max_z, path.string());
            core::shutdown_logging();
            return 0;
        }
