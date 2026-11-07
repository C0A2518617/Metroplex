        // Player-created surface areas. Geometry and persistence stay in land_use;
        // this layer owns cursor gestures, site checks and construction payment.
        const auto area_road_extents = [&](const transport::RoadSourceSegment& segment) {
            const auto bindings = corridor_runtime.bindings();
            const auto binding = std::find_if(bindings.begin(), bindings.end(), [&](const auto& value) {
                return value.segment_id == segment.id && value.runtime != nullptr;
            });
            const auto& runtime = binding == bindings.end() ?
                transport::road_corridor_type(segment.profile) : *binding->runtime;
            return std::pair{runtime.left_extent, runtime.right_extent};
        };
        const auto area_snap_cursor = [&](land_use::AreaPoint point) {
            area_tool.snapped = false;
            if (!area_tool.snap_enabled || area_tool.remove) return point;
            const auto original = point;
            const auto capture = std::clamp(camera.world_height * 0.012, 2.0, 12.0);
            auto best_distance = capture;
            // Authored corridors are at most 100 m wide; the index stores their
            // centreline, so expand the query by the largest possible extent.
            for (const auto id : road_source.segments_in_bounds(
                    {original.x - capture - 100.0, original.z - capture - 100.0},
                    {original.x + capture + 100.0, original.z + capture + 100.0})) {
                const auto* segment_ptr = road_source.find_segment(id);
                if (!segment_ptr) continue;
                const auto& segment = *segment_ptr;
                if (segment.grade != transport::RoadGrade::AtGrade) continue;
                const auto* from = road_source.find_node(segment.from_node);
                const auto* to = road_source.find_node(segment.to_node);
                if (!from || !to) continue;
                const auto centerline = transport::segment_centerline(segment, from->position, to->position);
                const auto [left_extent, right_extent] = area_road_extents(segment);
                for (std::size_t i = 1; i < centerline.size(); ++i) {
                    const auto a = centerline[i - 1U]; const auto b = centerline[i];
                    const auto dx = b.x - a.x, dz = b.y - a.y;
                    const auto length2 = dx * dx + dz * dz;
                    if (length2 < 1e-8) continue;
                    const auto t = std::clamp(((original.x - a.x) * dx + (original.z - a.y) * dz) / length2, 0.0, 1.0);
                    const auto x = a.x + t * dx, z = a.y + t * dz;
                    const auto length = std::sqrt(length2);
                    const auto nx = -dz / length, nz = dx / length;
                    const auto side = (original.x - x) * nx + (original.z - z) * nz < 0.0 ? -1.0 : 1.0;
                    const auto offset = (side < 0.0 ? left_extent : right_extent) + 0.35;
                    const land_use::AreaPoint candidate{x + nx * offset * side, z + nz * offset * side};
                    const auto distance = std::hypot(original.x - candidate.x, original.z - candidate.z);
                    if (distance < best_distance) {
                        best_distance = distance; point = candidate; area_tool.snapped = true;
                    }
                }
            }
            return point;
        };
        const auto area_site_error = [&](std::span<const land_use::AreaPoint> boundary) -> std::string_view {
            if (!land_use::validate_area(boundary)) return "InvalidShape";
            const auto bounds = land_use::area_bounds(boundary);
            const auto spacing = std::max(1.0, terrain_heightfield.config().sample_spacing);
            const auto check_ground = [&](land_use::AreaPoint point) -> std::string_view {
                const auto height = terrain_heightfield.sample_height(point.x, point.z);
                if (!height) return "Terrain";
                const auto water = water_geography.sample(point.x, point.z, terrain_heightfield.config().sample_spacing);
                if (water.status == terrain::WaterSampleStatus::InvalidCoordinate) return "Terrain";
                if (water.status == terrain::WaterSampleStatus::Water &&
                    height.height <= water.surface_level + .25) return "Water";
                if (water.status == terrain::WaterSampleStatus::NotResident) {
                    // Terrain can be streamed beyond the hydrology snapshot.
                    // Use the same authored/standing-water classifier as the
                    // visible terrain there, including continuous rivers.
                    const auto fallback = terrain::classify_water_sample(terrain_heightfield, point.x, point.z,
                        static_cast<float>(height.height), 0U, std::numeric_limits<std::uint64_t>::max(),
                        static_cast<std::int64_t>(std::floor(point.x / terrain_heightfield.config().sample_spacing)));
                    if (fallback.water && height.height <= fallback.surface_level + .25) return "Water";
                }
                const auto gradient = terrain_heightfield.sample_gradient(point.x, point.z);
                if (!gradient) return "Terrain";
                if (std::hypot(gradient.dx, gradient.dz) > .35) return "Slope";
                return {};
            };
            // Sample all boundary segments as well as interior lattice points;
            // this covers narrow and concave polygons without testing their
            // unrelated bounding-box corners.
            for (std::size_t i = 0; i < boundary.size(); ++i) {
                const auto a = boundary[i], b = boundary[(i + 1U) % boundary.size()];
                const auto steps = std::max<std::size_t>(1U, static_cast<std::size_t>(
                    std::ceil(std::hypot(b.x - a.x, b.z - a.z) / spacing)));
                for (std::size_t j = 0; j <= steps; ++j) {
                    const auto t = static_cast<double>(j) / static_cast<double>(steps);
                    const auto error = check_ground({a.x + (b.x - a.x) * t, a.z + (b.z - a.z) * t});
                    if (!error.empty()) return error;
                }
            }
            const auto first_x = static_cast<std::int64_t>(std::ceil(bounds.min_x / spacing));
            const auto last_x = static_cast<std::int64_t>(std::floor(bounds.max_x / spacing));
            const auto first_z = static_cast<std::int64_t>(std::ceil(bounds.min_z / spacing));
            const auto last_z = static_cast<std::int64_t>(std::floor(bounds.max_z / spacing));
            for (auto z = first_z; z <= last_z; ++z) for (auto x = first_x; x <= last_x; ++x) {
                const land_use::AreaPoint point{static_cast<double>(x) * spacing, static_cast<double>(z) * spacing};
                if (!land_use::area_contains_point(boundary, point)) continue;
                const auto error = check_ground(point);
                if (!error.empty()) return error;
            }
            for (const auto& existing : placed_areas)
                if (land_use::areas_overlap(boundary, existing.boundary)) return "Overlap";
            for (const auto id : road_source.segments_in_bounds(
                    {bounds.min_x - 100.0, bounds.min_z - 100.0},
                    {bounds.max_x + 100.0, bounds.max_z + 100.0})) {
                const auto* segment_ptr = road_source.find_segment(id);
                if (!segment_ptr) continue;
                const auto& segment = *segment_ptr;
                if (segment.grade != transport::RoadGrade::AtGrade) continue;
                const auto* from = road_source.find_node(segment.from_node);
                const auto* to = road_source.find_node(segment.to_node);
                if (!from || !to) continue;
                const auto centerline = transport::segment_centerline(segment, from->position, to->position);
                const auto [left_extent, right_extent] = area_road_extents(segment);
                const auto half_width = (left_extent + right_extent) * .5;
                const auto offset = (right_extent - left_extent) * .5;
                for (std::size_t i = 1; i < centerline.size(); ++i) {
                    const auto a = centerline[i - 1U], b = centerline[i];
                    const auto dx = b.x - a.x, dz = b.y - a.y, length = std::hypot(dx, dz);
                    if (length < 1e-8) continue;
                    const auto nx = -dz / length * offset, nz = dx / length * offset;
                    if (land_use::area_intersects_segment(boundary, {a.x + nx, a.y + nz},
                            {b.x + nx, b.y + nz}, half_width)) return "Road";
                }
            }
            for (const auto& edge : rail_network.edges()) {
                if (!edge.enabled || edge.elevation_mode != rail::RailElevationMode::Surface) continue;
                const auto from = std::find_if(rail_network.nodes().begin(), rail_network.nodes().end(),
                    [&](const auto& node) { return node.id == edge.from; });
                const auto to = std::find_if(rail_network.nodes().begin(), rail_network.nodes().end(),
                    [&](const auto& node) { return node.id == edge.to; });
                if (from != rail_network.nodes().end() && to != rail_network.nodes().end() &&
                    land_use::area_intersects_segment(boundary, {from->x, from->z}, {to->x, to->z}, 1.7)) return "Rail";
            }
            for (const auto& obstacle : placement_obstacles()) {
                if (!obstacle.boundary.empty()) continue; // checked exactly above
                if (land_use::area_intersects_oriented_rect(boundary, {obstacle.x, obstacle.z},
                        obstacle.width, obstacle.depth, obstacle.rotation)) return "Obstacle";
            }
            for (const auto& prop : placed_props) {
                const auto size = world::prop_footprint(prop.kind);
                if (land_use::area_intersects_oriented_rect(boundary, {prop.x, prop.z},
                        size[0], size[1], prop.rotation)) return "Obstacle";
            }
            return {};
        };
        const auto finish_area = [&] {
            if (terrain_water_ensure) terrain_water_ensure();
            const auto error = area_site_error(area_tool.points);
            if (!error.empty()) { area_tool.status = error; return false; }
            if (placed_areas.size() >= land_use::maximum_placed_areas ||
                next_area_id == std::numeric_limits<std::uint64_t>::max()) {
                area_tool.status = "Limit"; return false;
            }
            const auto cost = scaled_construction_cost(land_use::area_construction_cost(area_tool.kind, area_tool.points));
            if (!record_construction_expense(area_tool.kind == land_use::AreaKind::Parking ? "駐車場" : "ごみ置き場", cost)) {
                area_tool.status = "Funds"; return false;
            }
            placed_areas.push_back({next_area_id++, area_tool.kind, area_tool.points});
            ++area_revision;
            area_tool.points.clear(); area_tool.status = "Created";
            refresh_zoned_parcels();
            preview_upload_required = true;
            return true;
        };
        const auto area_click = [&](land_use::AreaPoint point) {
            if (area_tool.remove) {
                const auto found = std::find_if(placed_areas.rbegin(), placed_areas.rend(), [&](const auto& area) {
                    return land_use::area_contains_point(area.boundary, point);
                });
                if (found == placed_areas.rend()) { area_tool.status = "NoArea"; return; }
                placed_areas.erase(std::next(found).base());
                ++area_revision; area_tool.status = "Removed"; refresh_zoned_parcels();
                preview_upload_required = true; return;
            }
            const auto close_radius = std::clamp(camera.world_height * 0.004, 0.7, 2.0);
            if (area_tool.points.size() >= 3U &&
                std::hypot(point.x - area_tool.points.front().x, point.z - area_tool.points.front().z) <= close_radius) {
                (void)finish_area(); return;
            }
            if (terrain_heightfield.sample_height(point.x, point.z).status != terrain::TerrainSampleStatus::Resident) {
                area_tool.status = "Terrain"; return;
            }
            if (!area_tool.points.empty() &&
                std::hypot(point.x - area_tool.points.back().x, point.z - area_tool.points.back().z) < 0.5) {
                area_tool.status = "PointTooClose"; return;
            }
            if (area_tool.points.size() >= land_use::maximum_area_vertices) { area_tool.status = "PointLimit"; return; }
            area_tool.points.push_back(point); area_tool.status.clear(); preview_upload_required = true;
        };
        const auto area_preview_mesh = [&] {
            graphics::RoadRenderMesh mesh;
            auto points = area_tool.points;
            const auto close_radius = std::clamp(camera.world_height * 0.004, 0.7, 2.0);
            const bool close_to_start = !area_tool.remove && points.size() >= 3U &&
                std::hypot(area_tool.cursor.x - points.front().x, area_tool.cursor.z - points.front().z) <= close_radius;
            if (area_tool.remove) {
                const auto target = std::find_if(placed_areas.rbegin(), placed_areas.rend(), [&](const auto& area) {
                    return land_use::area_contains_point(area.boundary, area_tool.cursor);
                });
                if (target != placed_areas.rend()) points = target->boundary;
            }
            const bool error = !area_tool.status.empty() && area_tool.status != "Created" && area_tool.status != "Removed";
            const auto color = area_tool.remove || error ? std::array<float, 4>{1.F, .28F, .20F, .96F} :
                std::array<float, 4>{theme_color[0], theme_color[1], theme_color[2], .96F};
            const auto line = [&](land_use::AreaPoint a, land_use::AreaPoint b) {
                append_utility_overlay_link(mesh, {a.x, a.z}, {b.x, b.z}, terrain_heightfield, color,
                    std::clamp(camera.world_height * .004, .48, 2.0));
            };
            for (std::size_t i = 1; i < points.size(); ++i) line(points[i - 1U], points[i]);
            if (area_tool.remove && points.size() >= 3U) line(points.back(), points.front());
            else if (!points.empty()) {
                line(points.back(), close_to_start ? points.front() : area_tool.cursor);
                if (!close_to_start && points.size() >= 2U) line(area_tool.cursor, points.front());
            }
            if (!area_tool.remove) for (std::size_t i = 0; i < points.size(); ++i)
                append_road_cursor(mesh, {points[i].x, points[i].z},
                    terrain_heightfield.sample_render_height(points[i].x, points[i].z),
                    std::clamp(camera.world_height * .003, .45, 1.4), i == 0U, true);
            append_road_cursor(mesh, {area_tool.cursor.x, area_tool.cursor.z},
                terrain_heightfield.sample_render_height(area_tool.cursor.x, area_tool.cursor.z),
                std::clamp(camera.world_height * .006, .8, 3.0), area_tool.snapped || close_to_start, !error);
            return mesh;
        };
