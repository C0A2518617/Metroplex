                if (!simulation_priority_mode && preview_upload_required) {
                    information_regions_used = false;
                    const auto apply_theme_to_valid_preview = [&](graphics::RoadRenderMesh& mesh,bool valid) {
                        if (!valid) return;
                        for(auto& vertex:mesh.vertices) {
                            std::copy_n(theme_color.begin(),3U,vertex.color);
                            vertex.asset_material=graphics::data_overlay_material_marker;
                            vertex.authored_texture_id=0U;vertex.road_flags=vertex.road_profile=0U;
                        }
                        mesh.structural_values.assign(mesh.vertices.size(),0U);
                    };
                    const auto selected_entity = selection_overlay_enabled ?
                        world_selection.current() : ui::SelectionRef{};
                    const auto visible_hover = visible_hover_selection(hovered_entity);
                    const auto visual_selection = visible_hover ? visible_hover : selected_entity;
                    const auto selected_train = selection_overlay_enabled ? train_selection.current() : std::nullopt;
                    const auto visual_hovered_train = hovered_train && hovered_train!=selected_train ?
                        hovered_train : std::nullopt;
                    const auto entity_geometry = [&](ui::SelectionRef selection) {
                        graphics::RoadRenderMesh surface;
                        if (!entity_hover_enabled && !selection_overlay_enabled) return surface;
                        if (selection.kind == ui::SelectionKind::Vehicle || selection.kind == ui::SelectionKind::Pedestrian) {
                            if(selection.kind==ui::SelectionKind::Vehicle && selection.generation==5U) {
                                if(const auto* vehicle=regional_vehicle_pick_index.find(selection.id,5U))surface=regional_vehicle_pick_index.mesh(*vehicle);
                            } else if(selection.kind==ui::SelectionKind::Vehicle && selection.generation!=0U) {
                                const auto& index=selection.generation==1U ? landscape_vehicle_pick_index : parcel_vehicle_pick_index;
                                if(const auto* vehicle=index.find(selection.id,selection.generation))surface=index.mesh(*vehicle);
                            } else if(selection.kind==ui::SelectionKind::Pedestrian && selection.generation==4U) {
                                if(const auto* person=parcel_person_pick_index.find(selection.id,4U))surface=parcel_person_pick_index.mesh(*person);
                            } else
                            if (selection.kind==ui::SelectionKind::Pedestrian && selection.generation!=0U) {
                                const auto& index=selection.generation==3U ? station_ambient_pick_index : station_pedestrian_pick_index;
                                if(const auto* person=index.find(selection.id,selection.generation))
                                    surface=index.mesh(*person);
                            } else if (const auto actor=entity_pick_index.actor(selection.id))
                                surface=graphics::selection_actor_mesh(*actor,renderer.road_actor_interpolation());
                        } else if (selection.kind == ui::SelectionKind::Tree) {
                            if(selection.generation==0U) {
                                const auto tree=hovered_tree && hovered_tree->tree.stable_id==selection.id ? hovered_tree : selected_tree;
                                if (tree && tree->tree.stable_id==selection.id) surface=graphics::selection_tree_mesh(*tree);
                            } else {
                                const auto& index=selection.generation==1U ? landscape_tree_pick_index :
                                    selection.generation==2U ? placed_tree_pick_index : parcel_tree_pick_index;
                                if(const auto* tree=index.find(selection.id,selection.generation))surface=index.mesh(*tree);
                            }
                        } else if (selection.kind == ui::SelectionKind::Utility) {
                            const auto facility=std::find_if(utility_facility_placements.begin(),utility_facility_placements.end(),
                                [&](const auto& value) { return value.id==selection.id &&
                                    static_cast<std::uint32_t>(value.kind)+1U==selection.generation; });
                            if(facility!=utility_facility_placements.end()) {
                                const auto index=static_cast<std::size_t>(facility-utility_facility_placements.begin());
                                if(index<utility_mesh_cache.size() && utility_mesh_cache[index].valid &&
                                    utility_mesh_cache[index].revision==facility_visual_revision(*facility))
                                    surface=utility_mesh_cache[index].mesh;
                                else surface=graphics::build_utility_facility_mesh(facility->kind,facility->x,facility->z,
                                    facility->rotation,&terrain_heightfield,false,true,authored_utility_model(facility->kind),utility_facility_rendering(*facility));
                            }
                        } else if (selection.kind == ui::SelectionKind::Civic) {
                            const auto facilities=visual_civic.facilities();
                            const auto facility=std::find_if(facilities.begin(),facilities.end(),
                                [&](const auto& value) {return value.id==selection.id;});
                            if(facility!=facilities.end()) surface=graphics::build_civic_facility_mesh(*facility,&terrain_heightfield);
                        } else if (selection.kind == ui::SelectionKind::Road) {
                            const auto* detailed = selected_road_overlay_lod ?
                                ready_road_lods[road_lod_index(*selected_road_overlay_lod)].get() : nullptr;
                            if (!detailed || !detailed->decode_segment_mesh(selection.id, surface)) {
                                if (const auto* mesh = road_cache.segment_mesh(selection.id)) surface = *mesh;
                            }
                        } else if (selection.kind == ui::SelectionKind::Station || selection.kind == ui::SelectionKind::Depot) {
                            surface=graphics::rail_object_render_mesh(renderer.rail_mesh_for_selection(),cached_rail_object_ranges,
                                selection.kind==ui::SelectionKind::Station ? graphics::RailObjectKind::Station :
                                    graphics::RailObjectKind::Depot,selection.id);
                        }
                        return surface;
                    };
                    graphics::RoadRenderMesh entity_overlay;
                    auto fill=theme_color,accent=theme_accent_color;
                    fill[3]=0.40F;accent[3]=0.98F;
                    const double stroke=std::clamp(camera.world_height /
                        static_cast<double>(std::max(1U,window.height()))*0.85,0.018,1.5);
                    const auto overlay_eye=camera.eye_position();
                    const auto append_entity_overlay = [&](const graphics::RoadRenderMesh& surface) {
                        if (!surface.vertices.empty() && !surface.indices.empty())
                            (void)append_rail_preview_mesh(entity_overlay,graphics::entity_hover_overlay(surface,
                                overlay_eye,stroke,fill,accent));
                    };
                    const auto append_selection_overlay = [&](ui::SelectionRef selection) {
                        if (selection.kind != ui::SelectionKind::Building) {
                            append_entity_overlay(entity_geometry(selection));return;
                        }
                        const auto* building = std::as_const(parcel_buildings).find(
                            building::BuildingReference{selection.id, selection.generation});
                        if (!building) return;
                        const auto footprint = occupied_building_footprint(*building);
                        const double c = std::cos(footprint.rotation), s = std::sin(footprint.rotation);
                        const double width = footprint.width * .5 + stroke;
                        const double depth = footprint.depth * .5 + stroke;
                        const auto corner = [&](double x, double z) {
                            return transport::RoadWorldPosition{
                                footprint.center_x + x*c - z*s, footprint.center_z + x*s + z*c};
                        };
                        const std::array corners{corner(-width,-depth), corner(width,-depth),
                            corner(width,depth), corner(-width,depth)};
                        auto color = accent;
                        color[3] = selected_entity == selection ? .98F : .75F;
                        for (std::size_t index = 0; index < corners.size(); ++index) {
                            append_utility_overlay_link(entity_overlay, corners[index],
                                corners[(index + 1U) % corners.size()], terrain_heightfield, color,
                                std::max(.06, stroke));
                        }
                    };
                    append_selection_overlay(visual_selection);
                    if (selected_entity && selected_entity!=visual_selection)
                        append_selection_overlay(selected_entity);
                    if (selected_train && selected_train_geometry_identity == selected_train)
                        append_entity_overlay(selected_train_geometry);
                    if (entity_hover_enabled && visual_hovered_train && hovered_train_geometry_identity == visual_hovered_train)
                        append_entity_overlay(hovered_train_geometry);
                    const auto selected_bus_line=std::find_if(regional_transport.state().lines.begin(),
                        regional_transport.state().lines.end(),[&](const auto& line){return line.id==regional_transport_selected;});
                    const bool regional_bus_draft=regional_transport_tool==3;
                    const bool regional_bus_selected=regional_transport_tool<0 &&
                        selected_bus_line!=regional_transport.state().lines.end();
                    if (capture_without_interaction_overlays) {
                        renderer.set_preview_mesh({});
                    } else if (transport::regional_placement_tool(regional_transport_tool)) {
                        std::string reason;
                        const auto candidate=regional_transport_site(regional_transport_tool,cursor.x,cursor.y,reason);
                        const auto preview_site=candidate?candidate:regional_transport_snapped_preview;
                        graphics::RoadRenderMesh ghost;
                        const transport::TransportPoint point=preview_site?preview_site->position:transport::TransportPoint{cursor.x,cursor_surface_elevation,cursor.y};
                        graphics::regional_transport_art::Builder builder{ghost,point,preview_site?preview_site->rotation:regional_transport_rotation};
                        graphics::regional_transport_art::facility(builder,static_cast<transport::RegionalTransportKind>(regional_transport_tool),
                            preview_site?preview_site->bus_curb.style:transport::BusStopStyle::LegacyShelter);
                        for(auto& v:ghost.vertices) {
                            v.color[0]=candidate?theme_color[0]:.9F;
                            v.color[1]=candidate?theme_color[1]:.15F;
                            v.color[2]=candidate?theme_color[2]:.12F;
                            v.color[3]=.65F;
                            v.road_flags=0U;
                            v.authored_texture_id=0U;
                        }
                        if(candidate && candidate->kind==transport::RegionalTransportKind::BusStop) {
                            const auto& curb=candidate->bus_curb;
                            graphics::regional_transport_art::Builder arrow{ghost,
                                {curb.center_x,regional_transport_height(curb.center_x,curb.center_z),curb.center_z},candidate->rotation};
                            constexpr graphics::regional_transport_art::Color arrow_tint{.96F,.82F,.27F,.98F};
                            arrow.box(0,.55,0,.44,.025,4.2,arrow_tint);
                            arrow.face({-.95,.575,1.9},{0,.575,3.7},{.95,.575,1.9},{-.95,.575,1.9},arrow_tint);
                        }
                        renderer.set_preview_mesh(std::move(ghost));
                    } else if (regional_bus_draft || regional_bus_selected) {
                        transport::BusRoute draft_route;
                        const transport::BusRoute* route=nullptr;
                        const auto& stops=regional_bus_draft?pending_bus_stops:selected_bus_line->stops;
                        if(regional_bus_draft) {
                            transport::BusLine draft;draft.stops=stops;
                            draft_route=transport::build_bus_route(road_source,regional_transport.state().facilities,draft,corridor_runtime.bindings());
                            route=&draft_route;
                        } else {
                            route=regional_transport.route(selected_bus_line->id);
                            if(!route) {
                                draft_route=transport::build_bus_route(road_source,regional_transport.state().facilities,*selected_bus_line,corridor_runtime.bindings());
                                route=&draft_route;
                            }
                        }
                        auto preview=graphics::build_regional_bus_route_preview(*route,
                            regional_transport.state().facilities,stops,regional_transport_height,
                            theme_color,theme_accent_color);
                        (void)append_rail_preview_mesh(preview.mesh,entity_overlay);
                        renderer.set_preview_mesh(preview.mesh);
                    } else if (!entity_overlay.vertices.empty() && !entity_overlay.indices.empty()) {
                        renderer.set_preview_mesh(std::move(entity_overlay));
                    } else if (station_module_active) {
                        graphics::RoadRenderMesh ghost;
                        const auto& request = station_module_preview.request;
                        const auto current = std::find_if(rail_network.stations().begin(), rail_network.stations().end(),
                            [&](const auto& station) { return station.id == request.station_id; });
                        if (current != rail_network.stations().end()) {
                            auto candidate = station_module_preview.structural.candidate.value_or(*current);
                            if (request.operation == app::StationModuleOperation::Remove) candidate = *current;
                            const auto module_id = request.operation == app::StationModuleOperation::Remove ?
                                request.module_id : station_module_preview.structural.module_id;
                            std::erase_if(candidate.modules, [&](const auto& module) { return module.id != module_id; });
                            graphics::station_module_geometry::append(ghost, candidate,
                                rail_network.station_heading_radians(candidate.id),
                                rail::station_formation_elevation(
                                    rail_network, candidate, &terrain_heightfield),
                                graphics::CorridorRenderLod::Medium,
                                [](auto&&...) {});
                            placement::PlacementResult footprint_preview{};
                            footprint_preview.valid = station_module_preview.valid;
                            for (const auto& module : candidate.modules) {
                                const auto layout = rail::rail_station_module_layout(candidate,
                                    rail_network.station_heading_radians(candidate.id), module);
                                for (const auto& part : layout.parts()) {
                                    const auto& area = part.protected_footprint;
                                    footprint_preview.footprint = {area.center_x, area.center_z,
                                        area.width, area.depth, area.rotation};
                                    (void)append_rail_preview_mesh(ghost, placement_preview_mesh(
                                        footprint_preview, &terrain_heightfield, PlacementPreviewStyle::Footprint));
                                }
                            }
                            auto color = !station_module_preview.valid ?
                                std::array<float, 4>{1.F,.14F,.12F,.52F} :
                                request.operation == app::StationModuleOperation::Remove ?
                                    std::array<float, 4>{1.F,.65F,.12F,.52F} :
                                    std::array<float, 4>{.20F,.95F,.52F,.46F};
                            if (station_module_preview.valid && request.operation != app::StationModuleOperation::Remove) {
                                color=theme_color;color[3]=.46F;
                            }
                            for (auto& vertex : ghost.vertices) {
                                vertex.road_profile = vertex.road_flags = vertex.asset_material = 0U;
                                std::copy(color.begin(), color.end(), vertex.color);
                                vertex.position[1] += .025F;
                            }
                            ghost.structural_values.assign(ghost.vertices.size(), 0U);
                        }
                        renderer.set_preview_mesh(std::move(ghost));
                    } else if (station_extension_active) {
                        auto mesh=station_occupied_preview_mesh(
                            station_extension_preview.placement, station_extension_preview.site.protected_footprints(),
                            &terrain_heightfield);
                        apply_theme_to_valid_preview(mesh,station_extension_preview.placement.valid);
                        renderer.set_preview_mesh(std::move(mesh));
                    } else if (catalog_visual_capture || japan_night_showcase || playable_city_capture ||
                        (player_ui.category == ui::BuildCategory::Data && !information_view_active && !municipal_brush.active)) {
                        renderer.set_preview_mesh({});
                    } else if (road_upgrade_mode || rail_upgrade_mode) {
                        graphics::RoadRenderMesh mesh;
                        if (rail_upgrade_mode) {
                            for (const auto& path : rail_upgrade_plan.paths)
                                append_rail_preview_mesh(mesh, upgrade_strip_mesh(path, 4.0, upgrade_valid));
                        } else {
                            const auto& request = road_upgrade_plan.preview.request;
                            std::vector<rail::RailUpgradePoint> path;
                            double along = 0.0;
                            for (std::size_t i = 0U; i < request.points.size(); ++i) {
                                const auto& p = request.points[i];
                                if (i > 0U) along += std::hypot(p.x - request.points[i - 1U].x,
                                    p.y - request.points[i - 1U].y);
                                auto height = terrain_heightfield.sample_height(p.x, p.y).height;
                                if (request.elevation_mode == transport::RoadElevationMode::Fixed) {
                                    height = request.fixed_elevation;
                                    if (request.linear_vertical_profile) height +=
                                        (request.fixed_elevation_end - request.fixed_elevation) *
                                        transport::road_vertical_profile_blend(along /
                                            std::max(1.0e-6, road_upgrade_plan.preview.distance));
                                }
                                path.push_back({p.x, p.y, height});
                            }
                            const auto* runtime = selected_corridor_runtime();
                            const auto width = runtime ? runtime->total_width :
                                transport::road_corridor_type(road_tool.profile()).total_width;
                            mesh = upgrade_strip_mesh(path, width, upgrade_valid);
                        }
                        renderer.set_preview_mesh(mesh);
                    } else if (prop_mode) {
                        auto mesh = graphics::build_placed_prop_mesh(prop_preview,prop_ground,true,false);
                        if (!prop_candidates.empty()) {
                            mesh = {};
                            for (const auto& candidate : prop_candidates)
                                append_rail_preview_mesh(mesh, graphics::build_placed_prop_mesh(candidate,
                                    static_cast<float>(terrain_heightfield.sample_render_height(candidate.x,candidate.z))+.12F,
                                    true,prop_preview_valid));
                        }
                        apply_theme_to_valid_preview(mesh,prop_preview_valid);
                        renderer.set_preview_mesh(mesh);
                    } else if (prop_remove) {
                        if (prop_remove_target && *prop_remove_target < placed_props.size()) {
                            const auto& target = placed_props[*prop_remove_target];
                            renderer.set_preview_mesh(graphics::build_placed_prop_mesh(target,
                                static_cast<float>(terrain_heightfield.sample_render_height(target.x,target.z))+.13F, true, false));
                        } else renderer.set_preview_mesh({});
                    } else if (area_tool.active) {
                        renderer.set_preview_mesh(area_preview_mesh());
                    } else if (municipal_brush.active) {
                        std::optional<graphics::TerritoryBrushRing> ring;
                        if (municipal_brush.hover)
                            ring = graphics::TerritoryBrushRing{municipal_brush.hover->first, municipal_brush.hover->second,
                                municipal_brush.radius, municipal_brush.erase || (municipal_brush.pointer && municipal_brush.stroke_erase)};
                        const auto cells = city_systems->territory.cells();
                        renderer.set_preview_mesh(graphics::territory_overlay_mesh(cells,
                            city_systems->territory.cell_size(), &terrain_heightfield, ring));
                    } else if (terrain_tool_mode != TerrainToolMode::None) {
                        renderer.set_preview_mesh(terrain_brush_mesh(terrain_heightfield,
                            current_terrain_brush, terrain_tool_mode, terrain_slope_start.has_value()));
                    } else if (player_ui.category == ui::BuildCategory::Data &&
                        (player_ui.active_option == ui::UiControlId::DataPower ||
                         player_ui.active_option == ui::UiControlId::DataWater ||
                         player_ui.active_option == ui::UiControlId::DataSewage ||
                         player_ui.active_option == ui::UiControlId::DataUtilities)) {
                        const auto network = player_ui.active_option == ui::UiControlId::DataWater ?
                            ui::UtilityNetworkKind::Water :
                            player_ui.active_option == ui::UiControlId::DataSewage ?
                                ui::UtilityNetworkKind::Sewage :
                                ui::UtilityNetworkKind::Power;
                        const auto metric = network == ui::UtilityNetworkKind::Power ?
                            ui::DataMetric::PowerCoverage :
                            network == ui::UtilityNetworkKind::Water ?
                                ui::DataMetric::WaterCoverage : ui::DataMetric::SewageCoverage;
                        std::vector<double> values;
                        values.reserve(utility_world.chunks().size());
                        for (std::size_t index = 0U;
                             index < utility_world.chunks().size(); ++index)
                            values.push_back(utility_service_at(index, network));
                        if (road_distribution.enabled) publish_road_utility_preview(network);
                        else renderer.set_preview_mesh(build_chunk_data_overlay(values,
                            metric, network == ui::UtilityNetworkKind::Power ? "Electricity" :
                                network == ui::UtilityNetworkKind::Water ? "Water" : "Sewage"));
                    } else if (player_ui.category == ui::BuildCategory::Data && ui::is_environment_view(player_ui.active_option)) {
                        const auto channel=player_ui.active_option==ui::UiControlId::DataNoise?1:player_ui.active_option==ui::UiControlId::DataWaterPollution?2:0;
                        if(channel==2) {
                            auto overlay=graphics::water_quality_overlay(river_quality,hydrology.snapshot(),terrain_heightfield,water_geography,
                                camera.center_x,camera.center_y,camera.world_height*2.5,utility_tick);
                            for(const auto& f:utility_facility_placements) if(water::shore_facility(f.kind))
                                graphics::append_water_site_label(overlay,f.x,f.z,terrain_heightfield.sample_render_height(f.x,f.z)+20,
                                    f.kind==ui::UtilityFacilityKind::WaterIntakePump);
                            renderer.set_preview_mesh(overlay);
                        } else renderer.set_preview_mesh(graphics::environment_overlay(city_environment.visual_cells,channel,terrain_heightfield,camera.center_x,camera.center_y,camera.world_height*2.5));
                    } else if (player_ui.category == ui::BuildCategory::Data && player_ui.active_option == ui::UiControlId::DataEconomy) {
                        std::vector<double> values;
                        values.reserve(visual_economy.chunks().size());
                        for (const auto& state : visual_economy.chunks())
                            values.push_back(std::max(0.0, state.economic_output));
                        renderer.set_preview_mesh(build_chunk_data_overlay(values,
                            ui::DataMetric::CommercialActivity, "Economy"));
                    } else if (player_ui.category == ui::BuildCategory::Data && player_ui.active_option == ui::UiControlId::DataRail) {
                        renderer.set_preview_mesh(rail_ridership_overlay_mesh(
                            rail_network, &terrain_heightfield));
                    } else if (development_view) {
                        std::vector<double> values;
                        values.reserve(visual_development.units().size());
                        for (const auto& unit : visual_development.units()) {
                            values.push_back(std::accumulate(unit.pressure.begin(),
                                unit.pressure.begin() + 4U, 0.0) / 4.0);
                        }
                        renderer.set_preview_mesh(build_chunk_data_overlay(values,
                            ui::DataMetric::DevelopmentPressure, "Development"));
                    } else if (property_view) {
                        renderer.set_preview_mesh(property_overlay_mesh(utility_world.chunks(), visual_land_use.chunks(), property_view_mode, &terrain_heightfield));
                    } else if (migration_view) {
                        renderer.set_preview_mesh(migration_overlay_mesh(utility_world.chunks(), visual_migration.states(), visual_migration.residential_inputs(), migration_view_mode, &terrain_heightfield));
                    } else if (housing_view) {
                        renderer.set_preview_mesh(housing_overlay_mesh(utility_world.chunks(), visual_housing.chunks(), housing_view_mode, &terrain_heightfield));
                    } else if (outcome_view) {
                        renderer.set_preview_mesh(outcome_overlay_mesh(utility_world.chunks(), visual_outcomes.chunks(), outcome_health_view, &terrain_heightfield));
                    } else if (player_ui.category == ui::BuildCategory::Utilities &&
                        !utility_facility_mode && utility_mode != UtilityMode::Road) {
                        const auto network = utility_mode == UtilityMode::Power ?
                            ui::UtilityNetworkKind::Power : utility_mode == UtilityMode::Water ?
                                ui::UtilityNetworkKind::Water : ui::UtilityNetworkKind::Sewage;
                        const auto metric = network == ui::UtilityNetworkKind::Power ?
                            ui::DataMetric::PowerCoverage :
                            network == ui::UtilityNetworkKind::Water ?
                                ui::DataMetric::WaterCoverage : ui::DataMetric::SewageCoverage;
                        std::vector<double> service_values;
                        service_values.reserve(utility_world.chunks().size());
                        for (std::size_t index = 0U;
                             index < utility_world.chunks().size(); ++index)
                            service_values.push_back(utility_service_at(index, network));
                        auto mesh = road_distribution.enabled ? build_road_utility_overlay(network) : build_chunk_data_overlay(service_values, metric,
                            network == ui::UtilityNetworkKind::Power ? "Electricity construction" :
                                network == ui::UtilityNetworkKind::Water ?
                                    "Water construction" : "Sewage construction", false);
                        const auto color = utility_mode == UtilityMode::Power ?
                            std::array<float, 4>{1.0F, 0.78F, 0.12F, 0.88F} :
                            utility_mode == UtilityMode::Water ?
                                std::array<float, 4>{0.12F, 0.72F, 1.0F, 0.88F} :
                                std::array<float, 4>{0.76F, 0.36F, 1.0F, 0.88F};
                        const auto width = std::clamp(camera.world_height * 0.0024, 0.18, 0.64);
                        const auto append_link = [&](std::uint64_t from, std::uint64_t to) {
                            const auto start = utility_node_position(from);
                            const auto end = utility_node_position(to);
                            if (!start || !end) return;
                            append_utility_overlay_link(mesh, *start, *end,
                                terrain_heightfield, color, width);
                        };
                        for (const auto& segment : utility_network_segments) {
                            if (segment.network != network) continue;
                            const auto find_and_append = [&](auto edges) {
                                const auto found = std::find_if(edges.begin(), edges.end(),
                                    [&](const auto& edge) {
                                        return edge.id == segment.id && edge.enabled;
                                    });
                                if (found != edges.end()) append_link(found->from, found->to);
                            };
                            if (network == ui::UtilityNetworkKind::Power)
                                find_and_append(power_network.lines());
                            else if (network == ui::UtilityNetworkKind::Water)
                                find_and_append(water_network.pipes());
                            else
                                find_and_append(sewage_network.pipes());
                        }

                        const auto marker_radius = std::clamp(
                            camera.world_height * 0.009, 0.62, 2.1);
                        const auto hovered_snap = utility_snap_target_at(
                            network, cursor.x, cursor.y);
                        const auto hovered_position = hovered_snap ?
                            hovered_snap->position : cursor;
                        append_road_cursor(mesh, hovered_position,
                            terrain_heightfield.sample_render_height(
                                hovered_position.x, hovered_position.y),
                            marker_radius * (hovered_snap ? 1.4 : 0.9), true, true);
                        if (pending_utility_start) {
                            auto preview_color = std::array<float, 4>{0.28F, 1.0F, 0.62F, 0.92F};
                            append_utility_overlay_link(mesh, *pending_utility_start,
                                hovered_position, terrain_heightfield, preview_color,
                                width * 1.45);
                            // Show the construction envelope as two stable edge
                            // guides instead of one huge translucent strip. The
                            // old strip overlapped at junctions and fought the
                            // terrain depth buffer, producing the cyan moire seen
                            // whenever the camera moved.
                            const auto dx = hovered_position.x - pending_utility_start->x;
                            const auto dz = hovered_position.y - pending_utility_start->y;
                            const auto length = std::hypot(dx, dz);
                            if (length > 1.0e-6 && !road_distribution.enabled) {
                                const auto radius = utility_coverage_radius(network);
                                const auto offset_x = -dz / length * radius;
                                const auto offset_z = dx / length * radius;
                                auto edge_color = color;
                                edge_color[3] = 0.34F;
                                append_utility_overlay_link(mesh,
                                    {pending_utility_start->x + offset_x,
                                        pending_utility_start->y + offset_z},
                                    {hovered_position.x + offset_x,
                                        hovered_position.y + offset_z},
                                    terrain_heightfield, edge_color, width * 0.62);
                                append_utility_overlay_link(mesh,
                                    {pending_utility_start->x - offset_x,
                                        pending_utility_start->y - offset_z},
                                    {hovered_position.x - offset_x,
                                        hovered_position.y - offset_z},
                                    terrain_heightfield, edge_color, width * 0.62);
                            }
                            append_road_cursor(mesh, *pending_utility_start,
                                terrain_heightfield.sample_render_height(
                                    pending_utility_start->x, pending_utility_start->y),
                                marker_radius * 1.65, true, true);
                        }
                        renderer.set_preview_mesh(std::move(mesh));
                    } else if (utility_facility_mode) {
                        if (!ui_icon_capture_path.empty() &&
                            is_utility_visual_capture_mode(ui_icon_capture_mode)) {
                            renderer.set_preview_mesh(
                                graphics::build_utility_facility_mesh(
                                    *utility_facility_mode,
                                    utility_facility_preview.footprint.x,
                                    utility_facility_preview.footprint.z,
                                    utility_facility_preview.footprint.rotation,
                                    &terrain_heightfield, false, true,
                                    authored_utility_model(
                                        *utility_facility_mode), {&water_geography}));
                        } else {
                            const auto facility_preview_started = std::chrono::steady_clock::now();
                            auto facility_preview = utility_facility_model_preview(
                                utility_facility_preview, *utility_facility_mode);
                            apply_theme_to_valid_preview(facility_preview,utility_facility_preview.valid);
                            const auto network = water::water_facility(*utility_facility_mode) ?
                                ui::UtilityNetworkKind::Water :
                                water::sewage_facility(*utility_facility_mode) ?
                                    ui::UtilityNetworkKind::Sewage :
                                    ui::UtilityNetworkKind::Power;
                            const auto metric = network == ui::UtilityNetworkKind::Power ?
                                ui::DataMetric::PowerCoverage :
                                network == ui::UtilityNetworkKind::Water ?
                                    ui::DataMetric::WaterCoverage : ui::DataMetric::SewageCoverage;
                            std::vector<double> values;
                            values.reserve(utility_world.chunks().size());
                            for (std::size_t index = 0U;
                                 index < utility_world.chunks().size(); ++index)
                                values.push_back(utility_service_at(index, network));
                            auto combined = !utility_facility_gameplay_spec(*utility_facility_mode).utility_network ? graphics::RoadRenderMesh{} :
                                road_distribution.enabled ? build_road_utility_overlay(network) : build_chunk_data_overlay(values, metric,
                                network == ui::UtilityNetworkKind::Power ? "Electricity" :
                                    network == ui::UtilityNetworkKind::Water ? "Water" : "Sewage", false);
                            (void)append_rail_preview_mesh(combined, facility_preview);
                            ++facility_preview_builds;
                            facility_preview_vertices = combined.vertices.size();
                            renderer.set_preview_mesh(std::move(combined));
                            facility_preview_max_ms = std::max(facility_preview_max_ms,
                                std::chrono::duration<double, std::milli>(
                                    std::chrono::steady_clock::now() - facility_preview_started).count());
                        }
                    } else if (civic_placement_mode && !direct_building_selection.empty()) {
                        auto ghost = direct_building_ghost;
                        // Show the frozen palette on a valid photo placement.
                        // Invalid placement keeps the established red feedback.
                        if(!direct_building_palette_preview || !civic_placement_preview.valid)
                            for (auto& vertex : ghost.vertices) {
                                vertex.color[0] = civic_placement_preview.valid ? .25F : .95F;
                                vertex.color[1] = civic_placement_preview.valid ? .85F : .20F;
                                vertex.color[2] = .35F;
                            }
                        apply_theme_to_valid_preview(ghost,civic_placement_preview.valid);
                        renderer.set_preview_mesh(transform_asset_mesh(std::move(ghost),
                            civic_placement_preview.footprint.x,civic_placement_preview.footprint.z,
                            civic_placement_preview.footprint.rotation));
                    } else if (civic_placement_mode) {
                        if (!ui_icon_capture_path.empty() &&
                            is_civic_visual_capture_mode(ui_icon_capture_mode)) {
                            civic::CivicFacility showcase{};
                            showcase.id = 1U;
                            showcase.service = civic_service;
                            showcase.archetype = civic_archetype;
                            showcase.x = civic_placement_preview.footprint.x;
                            showcase.z = civic_placement_preview.footprint.z;
                            showcase.rotation = civic_placement_preview.footprint.rotation;
                            renderer.set_preview_mesh(graphics::build_civic_facility_mesh(
                                showcase, &terrain_heightfield));
                        } else {
                            auto ghost=graphics::build_civic_facility_preview_mesh(
                                    civic_service,
                                    civic_archetype,
                                    civic_placement_preview.footprint.x,
                                    civic_placement_preview.footprint.z,
                                    civic_placement_preview.footprint.rotation,
                                    &terrain_heightfield,
                                    civic_placement_preview.valid);
                            apply_theme_to_valid_preview(ghost,civic_placement_preview.valid);
                            renderer.set_preview_mesh(std::move(ghost));
                        }
                    } else if (player_ui.category == ui::BuildCategory::Rail &&
                        player_ui.tool == ui::PlayerTool::Rail &&
                        (player_ui.active_option == ui::UiControlId::RailStation ||
                            player_ui.active_option == ui::UiControlId::RailStationSurface ||
                            player_ui.active_option == ui::UiControlId::RailStationElevated ||
                            player_ui.active_option == ui::UiControlId::RailStationUnderground ||
                            player_ui.active_option == ui::UiControlId::RailStationLocal ||
                            player_ui.active_option == ui::UiControlId::RailStationCentral || player_ui.active_option == ui::UiControlId::RailStationIsland)) {
                        auto mesh=station_occupied_preview_mesh(
                            rail_station_placement_preview, rail_station_placement_site.protected_footprints(),
                            &terrain_heightfield);
                        apply_theme_to_valid_preview(mesh,rail_station_placement_preview.valid);
                        renderer.set_preview_mesh(std::move(mesh));
                    } else if (player_ui.category == ui::BuildCategory::Rail &&
                        player_ui.tool == ui::PlayerTool::Rail &&
                        player_ui.active_option == ui::UiControlId::RailDepot) {
                        auto mesh=placement_preview_mesh(rail_depot_placement_preview, &terrain_heightfield);
                        apply_theme_to_valid_preview(mesh,rail_depot_placement_preview.valid);
                        renderer.set_preview_mesh(std::move(mesh));
                    } else if (civic_view) {
                        std::vector<double> values;
                        values.reserve(visual_civic.chunks().size());
                        const auto slot = static_cast<std::size_t>(civic_service);
                        for (const auto& state : visual_civic.chunks())
                            values.push_back(std::clamp(state.service_ratio[slot], 0.0, 1.0));
                        renderer.set_preview_mesh(build_chunk_data_overlay(values,
                            ui::DataMetric::FireCoverage, "Civic"));
                    } else if (land_value_view) {
                        const auto use = player_ui.active_option == ui::UiControlId::DataLandValue ?
                            std::optional<building::BuildingUse>{} :
                            std::optional<building::BuildingUse>{static_cast<building::BuildingUse>(land_value_use)};
                        publish_information_colors(land_value_building_colors(visual_land_value.chunks()), use);
                        std::vector<double> district_prices;
                        for (const auto& state : visual_land_value.chunks())
                            district_prices.push_back(100.0 * (use ? state.market_price_index[static_cast<std::size_t>(*use)] : state.general_market_price_index));
                        renderer.set_preview_mesh(build_chunk_data_overlay(district_prices, ui::DataMetric::LandValue, "LandValue"));
                    } else if (zoning_view) {
                        const auto zoning_started = std::chrono::steady_clock::now();
                        const auto preview = zoning_tool.preview();
                        const auto& available_grid = ensure_visible_zoning_grid();
                        // Passive pointer hover must not paint a brighter island
                        // over an otherwise uniform city-wide lattice. A colour
                        // preview appears only after an actual paint gesture starts.
                        const auto preview_cells = zoning_mode && zoning_tool.active() ?
                            std::span<const land_use::ZoningRect>{preview.cells} :
                            std::span<const land_use::ZoningRect>{};
                        const bool show_boundaries = true;
                        if (zoning_road_exclusion_stamp != road_source.committed_change_stamp()) {
                            zoning_road_exclusions = land_use::build_zoning_road_exclusions(road_source);
                            zoning_road_exclusion_stamp = road_source.committed_change_stamp();
                        }
                        const graphics::ZoningOverlayKey overlay_key{
                            visible_zoning_grid.revision(), available_zoning_occupancy_hash,
                            zoning.state_hash(), terrain_heightfield.render_content_hash(), show_boundaries,
                            zoning_road_exclusion_stamp};
                        if (zoning_overlay_worker.request(overlay_key, zoning.designations(),
                            available_grid, terrain_heightfield, zoning_road_exclusions)) zoning_base_overlay_cache = {};
                        if (auto ready = zoning_overlay_worker.poll()) {
                            zoning_base_overlay_cache = std::move(*ready);
                            // Preserve the zero tags formerly filled by every
                            // append, including an empty hover, once per base.
                            if (zoning_base_overlay_cache.structural_values.size() !=
                                zoning_base_overlay_cache.vertices.size())
                                zoning_base_overlay_cache.structural_values.resize(
                                    zoning_base_overlay_cache.vertices.size(), 0U);
                            if (arguments.find(L"--perf-verify-zoning") != std::wstring::npos) {
                                const auto reference = zoning_overlay_mesh(zoning.designations(), available_grid, {},
                                    zoning_type, zoning_density, show_boundaries, &terrain_heightfield, false,
                                    zoning_road_exclusions);
                                if (reference.indices != zoning_base_overlay_cache.indices ||
                                    reference.vertices.size() != zoning_base_overlay_cache.vertices.size() ||
                                    (!reference.vertices.empty() && std::memcmp(reference.vertices.data(),
                                        zoning_base_overlay_cache.vertices.data(),
                                        reference.vertices.size()*sizeof(graphics::RoadRenderVertex)) != 0))
                                    throw std::runtime_error("Async zoning mesh differs from serial reference");
                                core::log(core::LogLevel::Info, "Zoning async mesh: exact serial match");
                            }
                        }
                        const auto hover_mesh = zoning_overlay_mesh({}, {}, preview_cells,
                            zoning_erase ? land_use::ZoningDesignationType::NoDevelopment : zoning_type,
                            zoning_density, show_boundaries, &terrain_heightfield, true, zoning_road_exclusions);
                        if (hover_mesh.vertices.empty() && hover_mesh.indices.empty()) {
                            // The setter owns its copy before returning. Keep
                            // the cached base available for future hover edits.
                            renderer.set_preview_mesh(zoning_base_overlay_cache);
                        } else {
                            auto zoning_mesh = zoning_base_overlay_cache;
                            (void)append_rail_preview_mesh(zoning_mesh, hover_mesh);
                            renderer.set_preview_mesh(std::move(zoning_mesh));
                        }
                        const auto zoning_main_ms = std::chrono::duration<double,std::milli>(
                            std::chrono::steady_clock::now()-zoning_started).count();
                        zoning_overlay_main_max_ms = std::max(zoning_overlay_main_max_ms, zoning_main_ms);
                        if (perf_ui_soak) core::log_format(core::LogLevel::Info, "Zoning overlay total_ms={}", zoning_main_ms);
                    } else if (transport_view) {
                        // Congestion is a road-network property. The road cache
                        // carries the per-segment V/C classes; tinting nearby
                        // buildings here would imply a false parcel metric.
                        renderer.set_preview_mesh({});
                    } else if (goods_view) {
                        renderer.set_preview_mesh(freight_road_overlay_mesh(road_source, routing, terrain_heightfield));
                    } else if (player_ui.category == ui::BuildCategory::Rail &&
                        player_ui.tool == ui::PlayerTool::Rail &&
                        (player_ui.active_option == ui::UiControlId::RailTrack ||
                         player_ui.active_option == ui::UiControlId::RailTrackSingle ||
                         player_ui.active_option == ui::UiControlId::RailTrackDouble ||
                         player_ui.active_option == ui::UiControlId::RailTrackElevated ||
                         player_ui.active_option == ui::UiControlId::RailTrackUnderground) &&
                        rail_pending_start.has_value()) {
                        const auto preview_elevation = rail_selected_elevation;
                        std::vector<rail::RailSnapTarget> preview_connections;
                        const auto add_preview_connection = [&](const std::optional<rail::RailSnapTarget>& snap) {
                            if (!snap) return;
                            preview_connections.push_back(*snap);
                            if (rail_track_count == 2U &&
                                (rail_current_path_has_paired_path || rail_current_bundle_branch)) {
                                if (const auto partner = rail_network.parallel_track_target(*snap))
                                    preview_connections.push_back(*partner);
                            }
                        };
                        add_preview_connection(rail_pending_start_snap);
                        add_preview_connection(rail_cursor_snap);
                        const auto preview_structure_modes = [&](std::span<const RailWorldPoint> centre,
                            std::span<const double> heights) {
                            std::vector<rail::RailElevationMode> modes;
                            if (centre.size() < 2U || heights.size() != centre.size()) return modes;
                            for (std::size_t i = 1; i < centre.size(); ++i) {
                                rail::RailTrackPlacementRequest request{centre[i-1].x, centre[i-1].y,
                                    centre[i].x, centre[i].y, preview_elevation};
                                request.start_elevation = heights[i-1]; request.end_elevation = heights[i];
                                request.automatic_structure = rail_smooth_grade;
                                modes.push_back(rail::classify_rail_structure(request, terrain_heightfield));
                            }
                            return modes;
                        };
                        const auto build_preview_path = [&](std::span<const RailWorldPoint> path,
                            unsigned track_count) {
                            std::vector<double> preview_x;
                            std::vector<double> preview_z;
                            preview_x.reserve(path.size());
                            preview_z.reserve(path.size());
                            for (const auto& point : path) {
                                preview_x.push_back(point.x);
                                preview_z.push_back(point.y);
                            }
                            // These are the same implicit-height requests that
                            // commit uses for an individual path, including its
                            // automatic water-bridge validation.
                            const bool validate_automatic_bridge = !construction_anarchy &&
                                (rail_track_count == 1U || (rail_track_count == 2U &&
                                    rail_current_path_crossover && !rail_current_path_has_paired_path));
                            return graphics::build_rail_preview_mesh(preview_x, preview_z,
                                track_count, preview_elevation, &terrain_heightfield,rail_alignment_heights(path),
                                {}, preview_connections, validate_automatic_bridge ? &rail_network : nullptr,
                                validate_automatic_bridge ? &water_geography : nullptr);
                        };
                        const unsigned preview_track_count = rail_track_count == 4U ? 4U :
                            (rail_track_count == 2U && !rail_current_path_crossover &&
                            !rail_current_path_has_paired_path ? 2U : 1U);
                        const auto merge_tapers = rail_merge_tapers();
                        const bool merge = merge_tapers[0] > 0.0 || merge_tapers[1] > 0.0;
                        auto rail_preview = (preview_track_count == 4U || merge || rail_current_bundle_branch) ? graphics::RoadRenderMesh{} :
                            build_preview_path(rail_current_path, preview_track_count);
                        if (rail_current_bundle_branch && rail_current_path.size() == rail_current_paired_path.size()) {
                            std::vector<RailWorldPoint> centre;
                            for (std::size_t i = 0; i < rail_current_path.size(); ++i)
                                centre.push_back({(rail_current_path[i].x + rail_current_paired_path[i].x)*0.5,
                                    (rail_current_path[i].y + rail_current_paired_path[i].y)*0.5});
                            std::vector<rail::RailTrackPlacementRequest> requests;
                            if (rail_shared_pair_requests(centre, requests, rail_current_path, rail_current_paired_path)) {
                                const auto segments = requests.size()/2U;
                                for (std::size_t lane = 0; lane < 2U && segments > 0U; ++lane) {
                                    std::vector<double> x, z, heights;
                                    std::vector<rail::RailElevationMode> modes;
                                    const auto& first = requests[lane*segments];
                                    x.push_back(first.start_x); z.push_back(first.start_z);
                                    heights.push_back(*first.start_elevation);
                                    for (std::size_t i = 0; i < segments; ++i) {
                                        const auto& request = requests[lane*segments+i];
                                        x.push_back(request.end_x); z.push_back(request.end_z);
                                        heights.push_back(*request.end_elevation);
                                        modes.push_back(request.shared_structure.value_or(preview_elevation));
                                    }
                                    const auto mesh = graphics::build_rail_preview_mesh(x, z, 1U,
                                        preview_elevation, &terrain_heightfield, heights, modes, preview_connections);
                                    (void)append_rail_preview_mesh(rail_preview, mesh);
                                }
                            } else {
                                rail_preview = build_preview_path(rail_current_path, 1U);
                                const auto paired_preview = build_preview_path(rail_current_paired_path, 1U);
                                (void)append_rail_preview_mesh(rail_preview, paired_preview);
                            }
                        }
                        if (merge) {
                            const auto centre = rail_tapered_path(rail_current_path, 0.0, merge_tapers[0], merge_tapers[1]);
                            auto heights = rail_alignment_heights(centre);
                            if (heights.empty()) {
                                const double vertical_offset = preview_elevation == rail::RailElevationMode::Elevated ? 6.0 :
                                    preview_elevation == rail::RailElevationMode::Underground ? -6.0 : 0.0;
                                for (const auto& point : centre)
                                    heights.push_back(terrain_heightfield.sample_render_height(point.x, point.y) + vertical_offset);
                            }
                            if (!heights.empty() && merge_tapers[0] > 0.0 && rail_pending_start_snap)
                                heights.front() = rail_pending_start_snap->elevation;
                            if (!heights.empty() && merge_tapers[1] > 0.0 && rail_cursor_snap)
                                heights.back() = rail_cursor_snap->elevation;
                            const auto modes = preview_structure_modes(centre, heights);
                            for (const double offset : {-2.2, 2.2}) {
                                const auto lane = rail_tapered_path(rail_current_path, offset, merge_tapers[0], merge_tapers[1]);
                                if (lane.size() != centre.size() || lane.size() < 2U) continue;
                                std::vector<double> x, z;
                                for (const auto& point : lane) { x.push_back(point.x); z.push_back(point.y); }
                                const auto lane_preview = graphics::build_rail_preview_mesh(x, z, 1U,
                                    preview_elevation, &terrain_heightfield, heights, modes, preview_connections);
                                (void)append_rail_preview_mesh(rail_preview, lane_preview);
                            }
                        }
                        const auto preview_continuation = preview_track_count == 4U ?
                            rail_four_track_continuation(rail_current_path, rail_pending_start_snap) : std::nullopt;
                        if (preview_continuation) {
                            for (const auto& connection : preview_continuation->allowed_connections) {
                                rail::RailSnapTarget target{};
                                target.kind = rail::RailSnapKind::Node;
                                target.x = connection.x; target.z = connection.z;
                                target.elevation = preview_continuation->start_elevations[connection.lane];
                                preview_connections.push_back(target);
                            }
                            auto heights = rail_alignment_heights(preview_continuation->centre);
                            if (heights.empty()) {
                                const double offset = preview_elevation == rail::RailElevationMode::Elevated ? 6.0 :
                                    preview_elevation == rail::RailElevationMode::Underground ? -6.0 : 0.0;
                                for (const auto& point : preview_continuation->centre)
                                    heights.push_back(terrain_heightfield.sample_render_height(point.x, point.y) + offset);
                            }
                            const auto modes = preview_structure_modes(preview_continuation->centre, heights);
                            for (std::size_t lane = 0; lane < preview_continuation->paths.size(); ++lane) {
                                const auto& path = preview_continuation->paths[lane];
                                if (path.size() != heights.size() || path.size() < 2U) continue;
                                auto lane_heights = heights;
                                lane_heights.front() = preview_continuation->start_elevations[lane];
                                std::vector<double> x, z;
                                for (const auto& point : path) { x.push_back(point.x); z.push_back(point.y); }
                                const auto mesh = graphics::build_rail_preview_mesh(x, z, 1U,
                                    preview_elevation, &terrain_heightfield, lane_heights, modes, preview_connections);
                                (void)append_rail_preview_mesh(rail_preview, mesh);
                            }
                        } else if (preview_track_count == 4U) {
                            auto heights = rail_alignment_heights(rail_current_path);
                            if (heights.empty()) {
                                const double vertical_offset = preview_elevation == rail::RailElevationMode::Elevated ? 6.0 :
                                    preview_elevation == rail::RailElevationMode::Underground ? -6.0 : 0.0;
                                for (const auto& point : rail_current_path)
                                    heights.push_back(terrain_heightfield.sample_render_height(point.x, point.y) + vertical_offset);
                            }
                            const auto modes = preview_structure_modes(rail_current_path, heights);
                            for (const double offset : {-6.6, -2.2, 2.2, 6.6}) {
                                const auto lane = rail_offset_path(rail_current_path, offset);
                                std::vector<double> x, z;
                                for (const auto& point : lane) { x.push_back(point.x); z.push_back(point.y); }
                                const auto lane_preview = graphics::build_rail_preview_mesh(x, z, 1U,
                                    preview_elevation, &terrain_heightfield, heights, modes, preview_connections);
                                (void)append_rail_preview_mesh(rail_preview, lane_preview);
                            }
                        }
                        if (rail_track_count != 4U && rail_current_path_has_paired_path && !rail_current_bundle_branch) {
                            // The primary path already sits on a real station
                            // rail. Render each member independently instead
                            // of offsetting that rail away from its port.
                            const auto paired_preview = build_preview_path(rail_current_paired_path, 1U);
                            (void)append_rail_preview_mesh(rail_preview, paired_preview);
                        }
                        // Preview feedback uses a high-contrast tint only; permanent
                        // rail materials remain untouched after the atomic build.
                        const std::array<float, 4> preview_color =
                            !construction_anarchy && !rail_current_path_valid ?
                            std::array<float, 4>{1.0F, 0.28F, 0.34F, 0.94F} :
                            std::array<float, 4>{theme_color[0], theme_color[1], theme_color[2], 0.90F};
                        for (auto& vertex : rail_preview.vertices) {
                            vertex.color[0] = preview_color[0];
                            vertex.color[1] = preview_color[1];
                            vertex.color[2] = preview_color[2];
                            vertex.color[3] = preview_color[3];
                        }
                        renderer.set_preview_mesh(std::move(rail_preview));
                    } else if (player_ui.category == ui::BuildCategory::Rail &&
                        player_ui.tool == ui::PlayerTool::Rail &&
                        (player_ui.active_option == ui::UiControlId::RailService ||
                         player_ui.active_option == ui::UiControlId::RailServiceRapid) &&
                        rail_line_builder.active()) {
                        const auto* draft = rail_line_builder.draft();
                        std::vector<rail::RailServiceStop> stops;
                        std::vector<rail::RailEdgeId> route;
                        if (draft != nullptr) {
                            stops.reserve(draft->stops.size() + 1U);
                            stops.insert(stops.end(), draft->stops.begin(), draft->stops.end());
                            for (const auto& leg : draft->legs)
                                route.insert(route.end(), leg.route_edges.begin(), leg.route_edges.end());
                        }
                        const std::optional<rail::RailServiceStop> previous_stop = stops.empty() ?
                            std::nullopt : std::optional<rail::RailServiceStop>{stops.back()};
                        const auto hovered_stop = pick_rail_service_stop(cursor.x, cursor.y,
                            std::clamp(camera.world_height * 0.012, 14.0, 22.0),
                            previous_stop);
                        if (hovered_stop.stop) {
                            if (stops.empty()) {
                                stops.push_back(*hovered_stop.stop);
                            } else if (!(*hovered_stop.stop == stops.back())) {
                                const auto hover_route = rail_network.route_between_stops(
                                    stops.back(), *hovered_stop.stop);
                                if (!hover_route.empty()) {
                                    route.insert(route.end(), hover_route.begin(), hover_route.end());
                                    stops.push_back(*hovered_stop.stop);
                                }
                            }
                        }
                        const std::array<float, 4> route_color =
                            player_ui.active_option == ui::UiControlId::RailServiceRapid ?
                                std::array<float, 4>{1.0F, 0.55F, 0.16F, 1.0F} :
                                std::array<float, 4>{0.15F, 0.78F, 1.0F, 1.0F};
                        auto service_preview = graphics::build_rail_service_preview_mesh(
                            rail_network, route, stops, route_color, &terrain_heightfield);
                        renderer.set_preview_mesh(service_preview);
                    } else {
                        auto road_mesh = graphics::RoadRenderMesh{};
                        auto* road_mesh_to_upload = &road_mesh;
                        if (road_tool.placing() && !road_grid_preview_states.empty()) {
                            for (const auto& grid_preview : road_grid_preview_states) {
                                const auto part = preview_mesh(grid_preview, &terrain_heightfield,
                                    selected_corridor_runtime(), nullptr, false,
                                    camera.world_height, corridor_runtime.bindings(), theme_color, theme_accent_color);
                                if (!append_rail_preview_mesh(road_mesh, part)) break;
                            }
                        } else if (road_tool.placing() &&
                            road_preview_state.distance > road_detailed_preview_limit_m) {
                            const auto* runtime = selected_corridor_runtime();
                            const auto& corridor = runtime != nullptr ? *runtime :
                                transport::road_corridor_type(road_preview_state.request.profile);
                            const RoadPreviewMeshKey key{road_preview_state.request,
                                road_preview_state.edit.snapped_points,
                                road_preview_state.edit.intersection_points,
                                road_tool.snap_settings(), road_preview_state.edit.error,
                                road_preview_state.edit.snap_node, road_preview_state.edit.snap_segment,
                                road_source.committed_change_stamp(), terrain_heightfield.render_revision(),
                                corridor.total_width, corridor.left_extent, corridor.right_extent,
                                camera.world_height, road_preview_state.valid,
                                theme_color, theme_accent_color};
                            if (!road_preview_mesh_key || !(*road_preview_mesh_key == key)) {
                                road_preview_mesh_cache = preview_mesh(road_preview_state, &terrain_heightfield,
                                    runtime, &road_tool.snap_settings(), true,
                                    camera.world_height, corridor_runtime.bindings(), theme_color, theme_accent_color);
                                road_preview_mesh_key = key;
                            }
                            road_mesh_to_upload = &road_preview_mesh_cache;
                        } else if (road_tool.placing()) {
                            road_mesh = preview_mesh(road_preview_state, &terrain_heightfield,
                                selected_corridor_runtime(), &road_tool.snap_settings(), true,
                                camera.world_height, corridor_runtime.bindings(), theme_color, theme_accent_color);
                        }
                        const auto base_vertices = road_mesh_to_upload->vertices.size();
                        const auto base_indices = road_mesh_to_upload->indices.size();
                        const auto base_structural_values = road_mesh_to_upload->structural_values.size();
                        if (road_pointer_active) {
                            auto cursor_elevation = cursor_surface_elevation + road_height_offset;
                            const auto cursor_request = road_tool.preview_request();
                            if (road_tool.placing() && cursor_request.elevation_mode ==
                                transport::RoadElevationMode::Fixed) {
                                constexpr double grade_separated_lift = 0.18;
                                cursor_elevation = (cursor_request.linear_vertical_profile ?
                                    cursor_request.fixed_elevation_end : cursor_request.fixed_elevation) +
                                    grade_separated_lift;
                            }
                            append_road_cursor(*road_mesh_to_upload, cursor, cursor_elevation,
                                std::clamp(camera.world_height * 0.012, 0.72, 4.0),
                                cursor_on_road_surface, !road_tool.placing() || road_preview_state.valid);
                        }
                        if (!road_tool.placing() && !road_pointer_active &&
                            asset_builder.open) {
                            auto asset_mesh = graphics::RoadRenderMesh{};
                            if (asset_builder.open)
                                (void)append_asset_mesh(asset_mesh, asset_builder.preview_mesh);
                            renderer.set_preview_mesh(asset_mesh);
                        } else {
                            renderer.set_preview_mesh(*road_mesh_to_upload);
                        }
                        // Keep the cached geometry independent of the raw cursor,
                        // which can move while the snapped road stays fixed.
                        if (road_mesh_to_upload == &road_preview_mesh_cache) {
                            road_mesh_to_upload->vertices.resize(base_vertices);
                            road_mesh_to_upload->indices.resize(base_indices);
                            road_mesh_to_upload->structural_values.resize(base_structural_values);
                        }
                    }
                    if (!information_regions_used) renderer.clear_information_regions();
                    preview_upload_required = false;
                }
