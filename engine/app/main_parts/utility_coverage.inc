        const auto refresh_utility_coverage = [&] {
            const bool restored = utility_coverage_cache_invalidated;
            if(restored) {
                utility_coverage_cache_invalidated=false;
                utility_coverage_topology_valid=false;utility_coverage_crossing_valid=false;
                utility_coverage_parcels.clear();
                // These IDs belonged to the old world. Never delete a record
                // in a restored world merely because it reuses one of its IDs.
                for(auto& ids:utility_coverage_parcel_edges)ids.clear();
                for(auto& ids:utility_coverage_crossing_edges)ids.clear();
                utility_coverage_crossings.clear();
            }
            const auto topology_key = [&] {
                utilities::CoverageTopologyKey key;
                key.integer(road_distribution.enabled);key.integer(road_distribution.import_enabled);
                key.integer(road_distribution.import_node);
                key.integer(regional_transport.revision());
                if(road_distribution.enabled)key.integer(road_source_content_hash());
                for(auto id:road_distribution.import_sources)key.integer(id);
                key.integer(road_distribution.generated_nodes.size());
                for(auto id:road_distribution.generated_nodes)key.integer(id);
                for(const auto& ids:road_distribution.generated_edges) {
                    key.integer(ids.size());for(auto id:ids)key.integer(id);
                }
                key.network(power_network.nodes(),power_network.lines());
                key.network(water_network.nodes(),water_network.pipes());
                key.network(sewage_network.nodes(),sewage_network.pipes());
                key.integer(utility_network_segments.size());
                for(const auto& segment:utility_network_segments) {
                    key.integer(static_cast<unsigned>(segment.network));key.integer(segment.id);
                }
                key.integer(utility_facility_placements.size());
                for(const auto& f:utility_facility_placements) {
                    key.integer(f.id);key.integer(static_cast<unsigned>(f.kind));
                    key.real(f.x);key.real(f.z);key.real(f.width);key.real(f.depth);key.real(f.rotation);
                }
                return key;
            };
            const auto input_key=topology_key();
            const bool topology_changed=!utility_coverage_topology_valid || input_key!=utility_coverage_topology_key;
            if (road_distribution.enabled) {
                if(topology_changed) {
                water_network.clear_demands(); sewage_network.clear_generation(); power_network.clear_demands();
                // Rebuild owned attachments, never player-authored trunk lines.
                for (auto id : road_distribution.generated_edges[0]) power_network.remove_line(id);
                for (auto id : road_distribution.generated_edges[1]) water_network.remove_pipe(id);
                for (auto id : road_distribution.generated_edges[2]) sewage_network.remove_pipe(id);
                for (auto id : road_distribution.generated_nodes) {
                    power_network.remove_node(id); water_network.remove_node(id); sewage_network.remove_node(id);
                }
                road_distribution.generated_nodes.clear();
                for (auto& ids : road_distribution.generated_edges) ids.clear();
                road_distribution_layout.rebuild(road_source);
                const auto& districts = road_distribution_layout.districts();
                const auto allocate = [&](transport::RoadWorldPosition p) {
                    const auto id = utilities::add_shared_utility_node(water_network, sewage_network, power_network,
                        next_utility_node_id, p.x, p.y);
                    if (!id) throw std::runtime_error("utility district node allocation failed");
                    return *id;
                };
                const auto link = [&](unsigned kind, std::uint64_t from, std::uint64_t to,
                    double capacity = 100'000.0, bool bidirectional = true) {
                    if (!from || !to || from == to) return;
                    const auto id = next_utility_pipe_id++;
                    const bool ok = kind == 0 ? power_network.add_line({id, from, to, capacity, bidirectional, true}) :
                        kind == 1 ? water_network.add_pipe({id, from, to, capacity, bidirectional, true}) :
                            sewage_network.add_pipe({id, from, to, capacity, bidirectional, true});
                    if (!ok) throw std::runtime_error("utility district attachment failed");
                    road_distribution.generated_edges[kind].push_back(id);
                };
                for (const auto& district : districts) road_distribution.generated_nodes.push_back(allocate(district.anchor));
                // A contract is a player setting. A regional road endpoint is
                // a separate physical prerequisite, never a reason to change
                // that setting or teleport utility service to another island.
                utilities::PhysicalUtilityImport import_access(road_source,regional_transport.state().connections);
                if (road_distribution.import_enabled && !road_distribution.import_node && !districts.empty()) {
                    const auto district = std::find_if(districts.begin(), districts.end(),
                        [&](const auto& candidate) { return import_access.district_connected(candidate); });
                    if (district != districts.end()) {
                    road_distribution.import_node = allocate(district->anchor);
                    for (auto& id : road_distribution.import_sources) id = next_utility_record_id++;
                    const auto& ids = road_distribution.import_sources;
                    const auto node = road_distribution.import_node;
                    const auto cap = utilities::starter_import_capacity;
                    if (!power_network.add_generator({ids[0], node, power::PowerGeneratorType::Generic, cap, true}) ||
                        !water_network.add_source({ids[1], node, water::WaterSourceType::Reservoir, cap, 1.0, true}) ||
                        !water_network.add_treatment({ids[2], node, cap, true}) ||
                        !sewage_network.add_treatment({ids[3], node, cap, cap, cap, true}))
                        throw std::runtime_error("external utility contract allocation failed");
                    const auto p = district->anchor;
                    if (geographic_standard_world && std::any_of(visual_goods.gateways().begin(),visual_goods.gateways().end(),
                            [](const auto& gateway){return gateway.id==1U;})) {
                        const auto* chunk = utility_world.find_nearest_world_chunk(
                            p.x, p.y, zoning.config().chunk_world_size);
                        if (chunk == nullptr || !visual_goods.set_gateway_chunk(1U,
                                static_cast<std::uint32_t>(chunk - utility_world.chunks().data())))
                            throw std::runtime_error("external goods contract district allocation failed");
                    }
                    utility_placements.push_back({node, p.x, p.y});
                    }
                }
                if (road_distribution.import_node) {
                    const auto& ids = road_distribution.import_sources;
                    const auto position = utility_node_position(road_distribution.import_node);
                    const bool active = road_distribution.import_enabled && position &&
                        std::any_of(districts.begin(),districts.end(),[&](const auto& district) {
                            return import_access.can_supply(true,district,*position);
                        });
                    power_network.set_generator_enabled(ids[0], active);
                    water_network.set_source_active(ids[1], active);
                    water_network.set_treatment_active(ids[2], active);
                    sewage_network.set_treatment_active(ids[3], active);
                }
                std::vector<std::vector<std::pair<transport::RoadWorldPosition, transport::RoadWorldPosition>>> paths(districts.size());
                for (std::size_t i = 0; i < districts.size(); ++i) for (auto id : districts[i].roads) {
                    const auto* road = road_source.find_segment(id);
                    if (!road) continue;
                    const auto* a = road_source.find_node(road->from_node); const auto* b = road_source.find_node(road->to_node);
                    if (!a || !b) continue;
                    const auto points = transport::segment_centerline(*road, a->position, b->position);
                    for (std::size_t k = 1; k < points.size(); ++k)
                        paths[i].push_back({{points[k-1].x, points[k-1].y}, {points[k].x, points[k].y}});
                }
                const auto nearby = [&](std::size_t district, transport::RoadWorldPosition a, transport::RoadWorldPosition b, double radius) {
                    return std::any_of(paths[district].begin(), paths[district].end(), [&](const auto& path) {
                        return segments_near(a, b, path.first, path.second, radius);
                    });
                };
                // Snapshot once: appending attachments invalidates network vectors.
                const auto authored_power = power_network.capture_persistent_state().lines;
                const auto authored_water = water_network.capture_persistent_state().pipes;
                const auto authored_sewage = sewage_network.capture_persistent_state().pipes;
                for (std::size_t i = 0; i < districts.size(); ++i) {
                    const auto node = road_distribution.generated_nodes[i];
                    if (const auto p = utility_node_position(road_distribution.import_node);
                            p && nearby(i, *p, *p, 12.0) && import_access.district_connected(districts[i]))
                        for (unsigned kind = 0; kind < 3; ++kind) link(kind, road_distribution.import_node, node, utilities::starter_import_capacity);
                    for (const auto& facility : utility_facility_placements) {
                        const transport::RoadWorldPosition p{facility.x, facility.z};
                        if (!nearby(i, p, p, std::max(facility.width, facility.depth) * .5 + 12.0)) continue;
                        const auto kind = water::water_facility(facility.kind) ? 1U :
                            water::sewage_facility(facility.kind) ? 2U : 0U;
                        if (utility_facility_gameplay_spec(facility.kind).utility_network ||
                            facility.kind==ui::UtilityFacilityKind::RadioMast || facility.kind==ui::UtilityFacilityKind::TelecomTower ||
                            facility.kind==ui::UtilityFacilityKind::ServerFarm) link(kind, facility.id, node);
                    }
                    for (const auto& authored : utility_network_segments) {
                        const auto kind = authored.network == ui::UtilityNetworkKind::Power ? 0U :
                            authored.network == ui::UtilityNetworkKind::Water ? 1U : 2U;
                        const auto attach = [&](const auto& edges) {
                            for (const auto& edge : edges) if (edge.id == authored.id && edge.enabled) {
                                const auto a = utility_node_position(edge.from), b = utility_node_position(edge.to);
                                // Connect endpoints only. Attaching every district to
                                // 'from' would bypass the authored trunk and its capacity.
                                if (a && nearby(i, *a, *a, 12.0)) link(kind, edge.from, node, edge.capacity);
                                if (b && nearby(i, *b, *b, 12.0)) link(kind, edge.to, node, edge.capacity);
                                break;
                            }
                        };
                        // Adding an attachment can reallocate network vectors.
                        if (kind == 0) attach(authored_power);
                        else if (kind == 1) attach(authored_water);
                        else attach(authored_sewage);
                    }
                }
                }
                const auto& districts=road_distribution_layout.districts();
                configure_road_utility_demand();
                (void)utility_loop.update(utility_tick, true); (void)power_loop.update(utility_tick, true);
                parcel_buildings.set_road_utility_access(utilities::road_distribution_access(
                    road_distribution_layout, road_distribution, power_network, water_network, sewage_network, utility_world), true);
                refresh_road_utility_rates();
                utility_coverage_topology_key=topology_key();utility_coverage_topology_valid=true;
                return std::pair<std::size_t, std::size_t>{districts.size(), road_distribution.generated_nodes.size()};
            }
            std::size_t attached_chunks = 0U;
            // The saved ownership lists also identify ordinary corridor
            // attachments. On restore/mode switch they belong to this world,
            // unlike the discarded in-memory cache from the previous world.
            if(restored || !road_distribution.generated_nodes.empty()) {
                for(auto id:road_distribution.generated_edges[0])power_network.remove_line(id);
                for(auto id:road_distribution.generated_edges[1])water_network.remove_pipe(id);
                for(auto id:road_distribution.generated_edges[2])sewage_network.remove_pipe(id);
                for(auto id:road_distribution.generated_nodes) {
                    power_network.remove_node(id);water_network.remove_node(id);sewage_network.remove_node(id);
                }
                road_distribution.generated_nodes.clear();
                for(auto& ids:road_distribution.generated_edges)ids.clear();
                utility_coverage_crossing_valid=false;
            }
            parcel_buildings.set_road_utility_access({}, false);
            configure_road_utility_demand(); refresh_road_utility_rates();
            std::size_t attached_facilities = 0U;
            // No authored corridor means no parcel can receive local service.
            // Avoid rebuilding the entire city index for unrelated zoning work.
            const bool parcels_changed=!utility_network_segments.empty() &&
                utility_coverage_parcels.refresh(parcel_buildings.parcels(),parcel_buildings.spatial_revision());
            if(!topology_changed && !parcels_changed) return std::pair{attached_chunks,attached_facilities};
            const auto remove_owned = [&](auto& groups) {
                for(auto id:groups[0])power_network.remove_line(id);
                for(auto id:groups[1])water_network.remove_pipe(id);
                for(auto id:groups[2])sewage_network.remove_pipe(id);
                for(auto& ids:groups)ids.clear();
            };
            remove_owned(utility_coverage_parcel_edges);
            if(restored) {
                // Legacy saves omit local-coverage ownership. Their aggregate
                // attachments are identifiable by exactly one chunk endpoint;
                // player-authored corridors are always protected explicitly.
                std::unordered_set<std::uint64_t> aggregates;
                for(const auto& chunk:utility_world.chunks())aggregates.insert(water::chunk_utility_node_id(chunk.coord()));
                const auto recover = [&](auto edges,ui::UtilityNetworkKind network) {
                    const auto kind=network==ui::UtilityNetworkKind::Power?0U:network==ui::UtilityNetworkKind::Water?1U:2U;
                    for(const auto& edge:edges) {
                        const bool authored=std::any_of(utility_network_segments.begin(),utility_network_segments.end(),
                            [&](const auto& segment){return segment.network==network&&segment.id==edge.id;});
                        if(!authored && aggregates.contains(edge.from)!=aggregates.contains(edge.to))
                            utility_coverage_parcel_edges[kind].push_back(edge.id);
                    }
                };
                recover(power_network.lines(),ui::UtilityNetworkKind::Power);
                recover(water_network.pipes(),ui::UtilityNetworkKind::Water);
                recover(sewage_network.pipes(),ui::UtilityNetworkKind::Sewage);
                remove_owned(utility_coverage_parcel_edges);
            }
            const auto add_owned = [&](auto& groups,ui::UtilityNetworkKind network,
                std::uint64_t from,std::uint64_t to,double capacity) {
                const auto id=next_utility_pipe_id;
                if(!add_utility_coverage_connection(network,from,to,capacity))return false;
                groups[network==ui::UtilityNetworkKind::Power?0U:network==ui::UtilityNetworkKind::Water?1U:2U].push_back(id);
                return true;
            };
            // Electricity differs from buried water and sewage pipes. A power
            // line energizes parcels in its immediate band, then real
            // buildings carry that service across short gaps to neighbouring
            // buildings. Empty zoning can receive power directly from a line
            // so the first building is able to develop, but it cannot conduct
            // power onward until a building exists.
            constexpr double power_building_gap = 8.0;
            const auto& power_parcels=utility_coverage_parcels.entries();
            std::vector<std::pair<UtilityCoverageCrossing,bool>> desired_parcel_connections;
            for (const auto& segment : utility_network_segments) {
                std::uint64_t from = 0U;
                std::uint64_t to = 0U;
                double capacity = 0.0;
                const auto find_edge = [&](auto edges) {
                    const auto found = std::find_if(edges.begin(), edges.end(),
                        [&](const auto& edge) {
                            return edge.id == segment.id && edge.enabled;
                        });
                    if (found == edges.end()) return false;
                    from = found->from;
                    to = found->to;
                    capacity = found->capacity;
                    return true;
                };
                const bool exists = segment.network == ui::UtilityNetworkKind::Water ?
                    find_edge(water_network.pipes()) :
                    segment.network == ui::UtilityNetworkKind::Sewage ?
                        find_edge(sewage_network.pipes()) :
                        find_edge(power_network.lines());
                if (!exists) continue;
                const auto start = utility_node_position(from);
                const auto end = utility_node_position(to);
                if (!start || !end) continue;
                const auto radius = utility_coverage_radius(segment.network);
                const auto candidates=utility_coverage_parcels.segment_candidates(
                    start->x,start->y,end->x,end->y,radius);
                std::unordered_set<std::uint32_t> covered_chunks;
                if (segment.network == ui::UtilityNetworkKind::Power) {
                    std::vector<std::uint8_t> reached(power_parcels.size(), 0U);
                    std::vector<std::size_t> frontier;
                    frontier.reserve(power_parcels.size());
                    for (const auto index:candidates) {
                        const auto& candidate = power_parcels[index];
                        if (!building::parcel_footprint_intersects_segment(
                                candidate.footprint, start->x, start->y,
                                end->x, end->y, radius)) continue;
                        reached[index] = 1U;
                        covered_chunks.insert(candidate.chunk);
                        if (candidate.conductive) frontier.push_back(index);
                    }
                    for (std::size_t cursor_index = 0U;
                         cursor_index < frontier.size(); ++cursor_index) {
                        const auto source_index = frontier[cursor_index];
                        const auto& source = power_parcels[source_index];
                        const auto neighbours=utility_coverage_parcels.candidates(
                            source.footprint.center_x-source.extent_x-power_building_gap,
                            source.footprint.center_z-source.extent_z-power_building_gap,
                            source.footprint.center_x+source.extent_x+power_building_gap,
                            source.footprint.center_z+source.extent_z+power_building_gap);
                                for (const auto neighbour_index : neighbours) {
                                    if (reached[neighbour_index] != 0U) continue;
                                    const auto& neighbour = power_parcels[neighbour_index];
                                    if (!neighbour.conductive) continue;
                                    const auto gap_x = std::max(0.0,
                                        std::abs(source.footprint.center_x -
                                            neighbour.footprint.center_x) -
                                        source.extent_x - neighbour.extent_x);
                                    const auto gap_z = std::max(0.0,
                                        std::abs(source.footprint.center_z -
                                            neighbour.footprint.center_z) -
                                        source.extent_z - neighbour.extent_z);
                                    if (std::hypot(gap_x, gap_z) > power_building_gap)
                                        continue;
                                    reached[neighbour_index] = 1U;
                                    frontier.push_back(neighbour_index);
                                    covered_chunks.insert(neighbour.chunk);
                                }
                    }
                } else {
                    for (const auto index:candidates) {
                        const auto& parcel=power_parcels[index];
                        if (building::parcel_footprint_intersects_segment(parcel.footprint,
                                start->x, start->y, end->x, end->y, radius))
                            covered_chunks.insert(parcel.chunk);
                    }
                }
                const auto closest_endpoint = [&](double x, double z) {
                    return std::hypot(x - start->x, z - start->y) <=
                        std::hypot(x - end->x, z - end->y) ? from : to;
                };
                for (const auto chunk_index : covered_chunks) {
                    if (chunk_index >= utility_world.chunks().size()) continue;
                    const auto& chunk = utility_world.chunks()[chunk_index];
                    const auto aggregate = water::chunk_utility_node_id(chunk.coord());
                    const auto position = utilities::chunk_utility_node_world_position(
                        chunk.coord(), zoning.config().chunk_world_size);
                    desired_parcel_connections.push_back({{segment.network,
                        closest_endpoint(position.x, position.z),aggregate,capacity},false});
                }
                for (const auto& facility : utility_facility_placements) {
                    const bool matching =
                        (segment.network == ui::UtilityNetworkKind::Power &&
                            (facility.kind == ui::UtilityFacilityKind::OilPowerPlant ||
                                facility.kind == ui::UtilityFacilityKind::NuclearPowerPlant ||
                                facility.kind == ui::UtilityFacilityKind::MegaSolar ||
                                facility.kind == ui::UtilityFacilityKind::WindTurbine ||
                                facility.kind == ui::UtilityFacilityKind::LargeWindTurbine ||
                                facility.kind == ui::UtilityFacilityKind::RadioMast ||
                                facility.kind == ui::UtilityFacilityKind::TelecomTower ||
                                facility.kind == ui::UtilityFacilityKind::ServerFarm)) ||
                        (segment.network == ui::UtilityNetworkKind::Water &&
                            water::water_facility(facility.kind)) ||
                        (segment.network == ui::UtilityNetworkKind::Sewage &&
                            water::sewage_facility(facility.kind));
                    if (!matching || !building::parcel_footprint_intersects_segment(
                            {facility.x, facility.z, facility.width, facility.depth,
                                facility.rotation}, start->x, start->y,
                            end->x, end->y, radius)) continue;
                    desired_parcel_connections.push_back({{segment.network,
                        closest_endpoint(facility.x, facility.z),facility.id,capacity},true});
                }
            }
            // Crossing or touching authored corridors form one network even
            // when the player did not hit a one-pixel endpoint precisely.
            utilities::CoverageTopologyKey crossing_key;
            if(topology_changed && utility_coverage_crossing_valid) {
                const auto intact = [&](auto edges,const auto& owned) {
                    std::unordered_set<std::uint64_t> live;
                    for(const auto& edge:edges)if(edge.enabled)live.insert(edge.id);
                    return std::all_of(owned.begin(),owned.end(),[&](auto id){return live.contains(id);});
                };
                utility_coverage_crossing_valid=intact(power_network.lines(),utility_coverage_crossing_edges[0]) &&
                    intact(water_network.pipes(),utility_coverage_crossing_edges[1]) &&
                    intact(sewage_network.pipes(),utility_coverage_crossing_edges[2]);
            }
            crossing_key.integer(utility_network_segments.size());
            for(const auto& segment:utility_network_segments) {
                crossing_key.integer(static_cast<unsigned>(segment.network));crossing_key.integer(segment.id);
                const auto append = [&](auto edges) {
                    const auto found=std::find_if(edges.begin(),edges.end(),[&](const auto& e){return e.id==segment.id;});
                    crossing_key.integer(found!=edges.end());
                    if(found==edges.end())return;
                    crossing_key.integer(found->from);crossing_key.integer(found->to);
                    crossing_key.integer(found->enabled);crossing_key.real(found->capacity);
                    for(const auto id:{found->from,found->to}) {
                        const auto p=utility_node_position(id);crossing_key.integer(p.has_value());
                        if(p){crossing_key.real(p->x);crossing_key.real(p->y);}
                    }
                };
                if(segment.network==ui::UtilityNetworkKind::Power)append(power_network.lines());
                else if(segment.network==ui::UtilityNetworkKind::Water)append(water_network.pipes());
                else append(sewage_network.pipes());
            }
            if(!utility_coverage_crossing_valid || crossing_key!=utility_coverage_crossing_key) {
            remove_owned(utility_coverage_crossing_edges);
            utility_coverage_crossings.clear();
            for (std::size_t left_index = 0U;
                 left_index < utility_network_segments.size(); ++left_index) {
                const auto& left = utility_network_segments[left_index];
                for (std::size_t right_index = left_index + 1U;
                     right_index < utility_network_segments.size(); ++right_index) {
                    const auto& right = utility_network_segments[right_index];
                    if (left.network != right.network) continue;
                    const auto endpoints = [&](const UtilityNetworkSegment& segment)
                        -> std::optional<std::pair<std::uint64_t, std::uint64_t>> {
                        const auto find = [&](auto edges)
                            -> std::optional<std::pair<std::uint64_t, std::uint64_t>> {
                            const auto found = std::find_if(edges.begin(), edges.end(),
                                [&](const auto& edge) {
                                    return edge.id == segment.id && edge.enabled;
                                });
                            if (found == edges.end()) return {};
                            return std::pair{found->from, found->to};
                        };
                        return segment.network == ui::UtilityNetworkKind::Water ?
                            find(water_network.pipes()) :
                            segment.network == ui::UtilityNetworkKind::Sewage ?
                                find(sewage_network.pipes()) :
                                find(power_network.lines());
                    };
                    const auto left_nodes = endpoints(left);
                    const auto right_nodes = endpoints(right);
                    if (!left_nodes || !right_nodes) continue;
                    const auto left_start = utility_node_position(left_nodes->first);
                    const auto left_end = utility_node_position(left_nodes->second);
                    const auto right_start = utility_node_position(right_nodes->first);
                    const auto right_end = utility_node_position(right_nodes->second);
                    if (!left_start || !left_end || !right_start || !right_end ||
                        !segments_near(*left_start, *left_end,
                            *right_start, *right_end, 1.25)) continue;
                    utility_coverage_crossings.push_back({left.network,
                        left_nodes->first, right_nodes->first,
                        std::min(250.0, std::max(1.0,
                            utility_coverage_radius(left.network) * 12.5))});
                }
            }
            utility_coverage_crossing_key=std::move(crossing_key);utility_coverage_crossing_valid=true;
            }
            // Remove obsolete crossing ownership before adding facility pairs:
            // an old crossing must not suppress a required facility attachment
            // and then disappear later in the same refresh.
            for(const auto& [connection,facility]:desired_parcel_connections) {
                if(add_owned(utility_coverage_parcel_edges,connection.network,
                    connection.from,connection.to,connection.capacity)) {
                    if(facility)++attached_facilities;else ++attached_chunks;
                }
            }
            // A facility attachment can temporarily satisfy the same pair as
            // a crossing. Re-materialize cached pairs after parcel removals,
            // without repeating any line/line geometric intersection tests.
            for(const auto& crossing:utility_coverage_crossings)
                (void)add_owned(utility_coverage_crossing_edges,crossing.network,
                    crossing.from,crossing.to,crossing.capacity);
            for(std::size_t kind=0;kind<3;++kind) {
                auto& owned=road_distribution.generated_edges[kind];
                owned=utility_coverage_parcel_edges[kind];
                owned.insert(owned.end(),utility_coverage_crossing_edges[kind].begin(),utility_coverage_crossing_edges[kind].end());
            }
            utility_coverage_topology_key=topology_key();utility_coverage_topology_valid=true;
            return std::pair{attached_chunks, attached_facilities};
        };
        TerrainToolMode terrain_tool_mode = TerrainToolMode::None;
        double terrain_brush_radius = 8.0;
        double terrain_brush_strength = 0.80;
        terrain::TerrainBrushFalloff terrain_brush_falloff = terrain::TerrainBrushFalloff::Smooth;
        terrain::TerrainEditHistory terrain_edit_history(96U);
        terrain::TerrainEditDelta terrain_stroke_delta{};
        terrain::TerrainBrushPreview terrain_brush_preview{};
        terrain::TerrainBrushPreviewCache terrain_brush_preview_cache{};
        terrain::TerrainBrush current_terrain_brush{};
        std::optional<transport::RoadWorldPosition> terrain_slope_start;
        double terrain_slope_start_height = 0.0;
        std::optional<double> terrain_level_height;
        bool terrain_pointer_active = false;
        [[maybe_unused]] bool underground_view = false;
        transport::RoadWorldPosition last_terrain_stroke_point{};
        struct PendingTerrainRefresh {
            std::unordered_set<terrain::TerrainPageCoord, terrain::TerrainPageCoordHash> pages;
            std::size_t edits = 0U;
            std::size_t changed_samples = 0U;
            double cut_volume = 0.0;
            double fill_volume = 0.0;
            double mutation_ms = 0.0;
            std::chrono::steady_clock::time_point last_edit{};

            void clear() {
                pages.clear();
                edits = 0U;
                changed_samples = 0U;
                cut_volume = 0.0;
                fill_volume = 0.0;
                mutation_ms = 0.0;
                last_edit = {};
            }
        } pending_terrain_refresh;
        std::vector<transport::RoadSegmentId> pending_traffic_invalidation;
        transport::RoadNetworkCompileWorkspace routing_workspace;
        transport::RoadRoutingRebuildDebounce routing_debounce;
        std::uint32_t assignment_delay_frames = 0U;
        std::uint64_t assignment_generation = 0U;
        std::uint64_t assignment_cost_generation = 0U;
        transport::AsyncRoadNetworkCompiler routing_compiler;
        std::uint64_t routing_compile_generation = 0;
        bool routing_compile_pending = false;
        std::uint64_t routing_install_generation = 0U;
        const auto install_routing_consumers = [&] {
            ++routing_install_generation;
            if (road_benchmark_count == 0U) {
                std::vector<terrain::TerrainPageCoord> resident_pages;
                resident_pages.reserve(terrain_heightfield.resident_pages().size());
                for (const auto* page : terrain_heightfield.resident_pages()) resident_pages.push_back(page->coord);
                terrain_road_dependencies.refresh(terrain_heightfield, road_source, resident_pages, &routing);
            }
            visual_civic.set_road_network_snapshot(routing);
        };
        const auto compile_routing = [&] {
            routing_compiler.invalidate();
            ++routing_compile_generation;
            routing_compile_pending = false;
            routing_debounce = {};
            visual_transport.invalidate_async();
            const auto start = std::chrono::steady_clock::now();
            std::string corridor_error;
            if (!corridor_runtime.synchronize(road_source, &corridor_error)) {
                throw std::runtime_error("could not synchronize road corridors: " + corridor_error);
            }
            road_cache.set_corridor_bindings(corridor_runtime.bindings());
            routing = transport::RoadNetwork::compile_with_corridors(
                road_source, corridor_runtime.bindings(), nullptr, &routing_workspace);
            install_routing_consumers();
            const auto elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            core::log_format(core::LogLevel::Info, "Road CSR rebuilt in {:.3f} ms: {} nodes, {} edges", elapsed,
                routing.nodes().size(), routing.edges().size());
        };
        const auto launch_routing_compile = [&] {
            std::string error;
            if (!corridor_runtime.synchronize(road_source, &error))
                throw std::runtime_error("could not synchronize road corridors: " + error);
            road_cache.set_corridor_bindings(corridor_runtime.bindings());
            visual_transport.invalidate_async();
            routing_compile_pending = true;
            routing_compiler.request(road_source.capture_persistent_state(),
                corridor_runtime.capture(road_source), ++routing_compile_generation);
        };
        const auto pump_routing_compile = [&] {
            if (routing_debounce.advance_frame()) launch_routing_compile();
            if (auto ready = routing_compiler.poll(); ready && ready->generation == routing_compile_generation) {
                if (!ready->error.empty()) {
                    core::log_format(core::LogLevel::Error, "Road background compile failed: {}", ready->error);
                    compile_routing();
                } else {
                    routing = std::move(ready->network);
                    install_routing_consumers();
                    cached_traffic_statistics_valid = false;
                    routing_compile_pending = false;
                    assignment_delay_frames = 2U;
                    core::log_format(core::LogLevel::Info, "Road CSR published: worker_ms={:.3f} nodes={} edges={}",
                        ready->build_ms, routing.nodes().size(), routing.edges().size());
                }
            }
        };
        const auto refresh_rail_demand = [&] {
            const auto count = utility_world.chunks().size();
            struct BuildingDemandSample {
                double x = 0.0;
                double z = 0.0;
                double res_occ = 0.0;
                double emp_occ = 0.0;
                double com_occ = 0.0;
                std::size_t chunk_index = 0U;
            };
            std::vector<double> homes(count), jobs(count);
            std::vector<BuildingDemandSample> samples;
            samples.reserve(parcel_buildings.buildings().size());
            for (const auto& b : parcel_buildings.buildings()) {
                if (b.lifecycle == building::BuildingLifecycleState::Demolished) continue;
                const auto* parcel = std::as_const(parcel_buildings).find(b.parcel);
                if (!parcel || parcel->chunk_index >= count) continue;
                const double res_occ = std::max(0.0, b.residential_occupancy);
                const double emp_occ = std::max(0.0, b.employment_occupancy);
                const double com_occ = std::max(0.0, b.commercial_occupancy);
                homes[parcel->chunk_index] += res_occ;
                jobs[parcel->chunk_index] += emp_occ;
                samples.push_back({parcel->footprint.center_x, parcel->footprint.center_z,
                    res_occ, emp_occ, com_occ, parcel->chunk_index});
            }
            std::vector<rail::RailDemandLocation> demand;
            demand.reserve(samples.size());
            for (const auto& sample : samples) {
                const auto i = sample.chunk_index;
                const auto& population = utility_world.chunks()[i].aggregate();
                const auto& economy = visual_economy.chunk_at(i);
                const double residential_share = homes[i] > 0.0 ? sample.res_occ / homes[i] : 0.0;
                const double job_share = jobs[i] > 0.0 ? sample.emp_occ / jobs[i] : 0.0;
                demand.push_back({sample.x, sample.z,
                    population.population * residential_share, population.employed * residential_share,
                    std::max(0.0, economy.jobs_filled) * job_share,
                    sample.com_occ, i});
            }
            rail_network.update_passenger_demand(demand, count);
            auto shares=rail_network.demand().chunk_share;
            const auto mode_shares=city_systems->networks.rail_shares();
            if(city_systems->networks.multimodal().metrics().tick>0U)
                for(std::size_t i=0;i<shares.size() && i<mode_shares.size();++i) shares[i]=std::min(shares[i],mode_shares[i]);
            for(std::size_t i=0;i<shares.size();++i)
                shares[i]*=city_systems->shared_service_ratio(i,regional::SharedServiceKind::Transit);
            (void)rail_network.apply_modal_demand_limits(shares);
            auto transit_shares=rail_network.demand().chunk_share;
            for(std::size_t i=0;i<transit_shares.size()&&i<regional_bus_shares.size();++i)
                transit_shares[i]=std::clamp(transit_shares[i]+(1-transit_shares[i])*regional_bus_shares[i],0.0,1.0);
            visual_transport.set_rail_shares(transit_shares);
        };
        transport::ChunkAccessMapping regional_access_mapping;
        std::uint64_t regional_access_revision=std::numeric_limits<std::uint64_t>::max();
        auto regional_city_config=hachiyo_city_fixture ? app::hachiyo_city_config() : app::shinkyo_city_config();
        bool regional_city_access_enabled=regional_city_fixture;
        std::size_t access_mapping_chunks = 0U;
        double access_mapping_spacing = 0.0;
        bool access_mapping_regional = false;
        std::uint64_t access_mapping_install_generation = UINT64_MAX;
        const auto city_transport_mapping = [&]() -> const transport::ChunkAccessMapping& {
            const bool regional = regional_city_access_enabled &&
                utility_world.chunks().size() == regional_city_config.chunk_count;
            const auto spacing = zoning.config().chunk_world_size;
            // The ordinary geographic mapping is the expensive nearest-node
            // search too. Cache it just like regional fixtures. New/load clear
            // regional_access_revision; road topology and annexation key below.
            if (regional_access_revision == routing.revision() &&
                access_mapping_install_generation == routing_install_generation &&
                access_mapping_chunks == utility_world.chunks().size() &&
                access_mapping_spacing == spacing && access_mapping_regional == regional)
                return regional_access_mapping;
            if (!regional) regional_access_mapping = transport::map_chunks_to_network(
                utility_world, routing, spacing);
            else {
                const double width = regional_city_config.blocks_x * regional_city_config.block_spacing;
                const double depth = regional_city_config.blocks_z * regional_city_config.block_spacing;
                const auto columns = app::population_city_region_columns(regional_city_config);
                regional_access_mapping = transport::map_region_grid_to_network(columns,
                    regional_city_config.chunk_count / columns, width, depth, routing);
            }
            regional_access_revision = routing.revision();
            access_mapping_install_generation = routing_install_generation;
            access_mapping_chunks = utility_world.chunks().size();
            access_mapping_spacing = spacing;
            access_mapping_regional = regional;
            return regional_access_mapping;
        };
        const auto update_solid_waste = [&] {
            const auto period = std::max<std::uint32_t>(1U, game_session.rules().ticks_per_month / 12U);
            if (utility_tick == 0U || utility_tick % period != 0U) return;
            std::vector<simulation::WasteFacility> facilities;
            std::vector<std::vector<std::uint32_t>> predecessors(routing.nodes().size());
            for (const auto& edge : routing.edges()) if (edge.enabled && edge.capacity > 0.0)
                predecessors[edge.to].push_back(edge.from);
            std::vector<bool> reached(routing.nodes().size());
            std::vector<std::uint32_t> queue;
            for (const auto& facility : utility_facility_placements) {
                if (facility.kind != ui::UtilityFacilityKind::Landfill && facility.kind != ui::UtilityFacilityKind::WasteIncinerator && facility.kind != ui::UtilityFacilityKind::RecyclingCenter) continue;
                double distance = 100.0 * 100.0;
                auto nearest = static_cast<std::uint32_t>(routing.nodes().size());
                for (std::uint32_t node = 0; node < routing.nodes().size(); ++node) {
                    const auto& point = routing.nodes()[node];
                    const auto squared = (point.x - facility.x) * (point.x - facility.x) + (point.y - facility.z) * (point.y - facility.z);
                    if (squared < distance) { distance = squared; nearest = node; }
                }
                const auto connected = nearest < reached.size();
                facilities.push_back({facility.id, utility_facility_gameplay_spec(facility.kind).capacity *
                    simulation::waste_tonnes_per_resident_day, facility.kind == ui::UtilityFacilityKind::Landfill, connected,
                    facility.kind == ui::UtilityFacilityKind::RecyclingCenter ? 0.03 : 0.10});
                if (connected && !reached[nearest]) { reached[nearest] = true; queue.push_back(nearest); }
            }
            for (std::size_t cursor = 0; cursor < queue.size(); ++cursor)
                for (const auto node : predecessors[queue[cursor]]) if (!reached[node]) { reached[node] = true; queue.push_back(node); }
            const auto& mapping = city_transport_mapping();
            double reachable = 0.0;
            for (std::size_t chunk = 0; chunk < utility_world.chunks().size() && chunk < mapping.access_nodes.size(); ++chunk) {
                const auto node = mapping.access_nodes[chunk];
                if (node >= reached.size() || !reached[node]) continue;
                double load = 0.0, capacity = 0.0;
                for (const auto edge_id : routing.outgoing_edges(node)) {
                    const auto& edge = routing.edges()[edge_id];
                    load += edge.road_equivalent_flow(); capacity += edge.capacity;
                }
                const auto transport_fraction = capacity > 0.0 ? 1.0 / std::max(1.0, load / capacity) : 1.0;
                reachable += utility_world.chunks()[chunk].aggregate().population * transport_fraction;
            }
            const auto population = static_cast<double>(utility_world.total_population());
            std::vector<std::pair<std::size_t, unsigned>> landfill_stages;
            for (std::size_t i=0; i<utility_facility_placements.size(); ++i) {
                const auto& facility = utility_facility_placements[i];
                if (facility.kind == ui::UtilityFacilityKind::Landfill)
                    landfill_stages.emplace_back(i,landfill_visual_stage(facility));
            }
            simulation::advance_solid_waste(solid_waste, utility_tick,
                population * simulation::waste_tonnes_per_resident_day,
                population > 0.0 ? reachable / population : 1.0, facilities, game_session.rules().ticks_per_month);
            if (std::any_of(landfill_stages.begin(),landfill_stages.end(),[&](const auto& entry) {
                return landfill_visual_stage(utility_facility_placements[entry.first]) != entry.second;
            })) {
                construction_recheck = true;
                preview_upload_required = true;
            }
        };
        const auto run_assignment = [&] {
            refresh_rail_demand();
            if (routing.revision() != road_source.topology_version()) return;
            visual_transport.invalidate_async();
            const auto start = std::chrono::steady_clock::now();
            if (!routing.nodes().empty()) {
                const auto& mapping = city_transport_mapping();
                const auto metrics = visual_transport.tick(utility_tick, utility_world,
                    visual_economy, routing, mapping, visual_goods.freight_od());
                road_cache.update_traffic(routing.all_segment_statistics());
                assignment_generation = routing.revision();
                assignment_cost_generation = routing.cost_capacity_revision();
                page_upload_required = true;
                core::log_format(core::LogLevel::Info, "Traffic assignment topology/cost generation {}/{} dispatched in {:.3f} ms, published max V/C {:.3f}",
                    assignment_generation, assignment_cost_generation,
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(),
                    metrics.max_volume_capacity_ratio);
            }
        };
        // The part of the deferred terrain-edit flush that depends on the (already published) hydrology and
        // water geography. Identical for the synchronous path and for the asynchronous publication.
        const auto terrain_flush_finish = [&](const std::vector<terrain::TerrainPageCoord>& changed_pages,
                                              const PendingTerrainRefresh& stats,
                                              std::vector<graphics::WaterRenderPage>* prepared_water = nullptr) {
            const auto& snapshot = hydrology.snapshot();
            {
                core::HitchScope hitch("terrain-water-terrain-mesh", "pages", changed_pages.size());
                refresh_terrain_visual(camera.world_height, 0U);
            }
            {
                core::HitchScope hitch("terrain-water-surface-mesh", "pages", changed_pages.size());
                if (prepared_water) {
                    for (auto& page : *prepared_water)
                        if (terrain_heightfield.find_page(page.id)) water_cache.accept_streamed(std::move(page));
                    water_cache.retain(terrain_heightfield);
                } else {
                    for (const auto page : changed_pages)
                        water_cache.upsert(terrain_heightfield, page, snapshot, &water_geography);
                }
            }
            water_upload_required = true;
            if (hydrology_debug) core::log_format(core::LogLevel::Info,
                "Hydrology edit: {} changed pages, {} affected cells, {} recomputed, {:.3f} ms",
                changed_pages.size(), hydrology.update_metrics().affected_cells,
                hydrology.update_metrics().recomputed_cells, hydrology.update_metrics().update_ms);
            const auto& refresh = terrain_road_dependencies.refresh(
                terrain_heightfield, road_source, changed_pages, &routing);
            if (refresh.routing_cost_updates != 0U)
                visual_civic.set_road_network_snapshot(routing);
            for (const auto id : terrain_road_dependencies.dependent_roads(changed_pages))
                road_cache.mark_modified(id);
            geometry_dirty = geometry_dirty || refresh.affected_roads != 0U;
            terrain_upload_required = true;
            preview_upload_required = true;
            if (refresh.routing_cost_updates != 0U) assignment_delay_frames = 1U;
            if (!catalog_visual_capture && !japan_night_showcase && !pv_city_showcase) {
                core::HitchScope hitch_projection("terrain-building-projection", "buildings", parcel_buildings.buildings().size());
                // Buildings, placed facilities and parcel-life props all
                // derive their Y coordinate from terrain.  Terrain edits must
                // therefore invalidate both the instanced fallback pages and
                // the combined authored/facility mesh; road/hydrology refresh
                // alone leaves them visibly floating until unrelated state
                // happens to change.
                authored_building_revision_valid = false;
                if (!rebuild_authored_buildings()) {
                    core::log(core::LogLevel::Warning,
                        "Terrain edit building/facility visual rebuild skipped");
                }
                // The transaction publishes authored and fallback buildings
                // together. Do not briefly draw a second fallback copy while
                // the worker is preparing their new terrain heights.
                if (!tiled_building_updates) {
                    parcel_visual_pages = graphics::project_parcel_buildings(
                        parcel_buildings, building_projection.assets(), utility_tick,
                        nullptr, &terrain_heightfield);
                    parcel_projection_cache_valid = false;
                    append_visual_scene_building();
                    building_upload_required = true;
                }
            }
            core::log_format(core::LogLevel::Info,
                "Terrain edit batch: {} dabs, {} pages, {} samples, cut {:.2f}m3, fill {:.2f}m3, {:.3f} ms mutation, {} roads/{:.3f} ms",
                stats.edits, changed_pages.size(),
                stats.changed_samples, stats.cut_volume,
                stats.fill_volume, stats.mutation_ms,
                refresh.affected_roads, refresh.elevation_refresh_ms);
        };
        struct TerrainWaterJob {
            struct Result {
                terrain::HydrologySystem hydrology;
                terrain::WaterGeographySnapshot water;
                std::vector<graphics::WaterRenderPage> surfaces;
            };
            std::future<Result> future;
            std::uint64_t checksum = 0U;
            bool active = false;
            std::vector<terrain::TerrainPageCoord> changed_pages;
            PendingTerrainRefresh stats;
        } terrain_water_job;
        // Publishes the asynchronous result. blocking=false returns immediately when the worker is still
        // running. A result whose input checksum no longer matches the current terrain is never used.
        const auto terrain_water_publish = [&](bool blocking) {
            if (!terrain_water_job.active) return;
            if (!blocking && terrain_water_job.future.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                return;
            core::HitchScope hitch("terrain-water-publish", "pages", terrain_water_job.changed_pages.size());
            auto result = terrain_water_job.future.get();
            terrain_water_job.active = false;
            auto changed_pages = std::move(terrain_water_job.changed_pages);
            const auto stats = terrain_water_job.stats;
            if (terrain_water_job.checksum == terrain_heightfield.water_input_checksum()) {
                hydrology = std::move(result.hydrology);
                water_geography = std::move(result.water);
                terrain_flush_finish(changed_pages, stats, &result.surfaces);
                return;
            }
            // The terrain changed while the worker was running (any path). Recompute for the union of the
            // pages, from the still-current published state, exactly as the synchronous flush would.
            for (const auto& page : pending_terrain_refresh.pages) changed_pages.push_back(page);
            std::sort(changed_pages.begin(), changed_pages.end(), [](auto left, auto right) {
                return left.z != right.z ? left.z < right.z : left.x < right.x;
            });
            changed_pages.erase(std::unique(changed_pages.begin(), changed_pages.end()), changed_pages.end());
            (void)hydrology.rebuild_after_terrain_edit(terrain_heightfield, changed_pages);
            water_geography = terrain::WaterGeographySnapshot::build(terrain_heightfield, hydrology.snapshot());
            terrain_flush_finish(changed_pages, stats);
            pending_terrain_refresh.clear();
        };
        // Drop an obsolete worker result without publishing it (the world is being replaced or fully rebuilt).
        const auto terrain_water_discard = [&] {
            if (!terrain_water_job.active) return;
            (void)terrain_water_job.future.get();
            terrain_water_job.active = false;
            terrain_water_job.changed_pages.clear();
        };
        terrain_water_ensure = [&] { terrain_water_publish(true); };
        const auto flush_terrain_edit_dependencies = [&] {
            if (pending_terrain_refresh.pages.empty()) return;
            core::HitchScope hitch("terrain-deferred-flush", "pages", pending_terrain_refresh.pages.size());
            // A previous worker must be finished and published before the next batch starts.
            terrain_water_publish(true);
            if (pending_terrain_refresh.pages.empty()) return;
            std::vector<terrain::TerrainPageCoord> changed_pages(
                pending_terrain_refresh.pages.begin(), pending_terrain_refresh.pages.end());
            // The ground shader takes its normals from the material field. A
            // full rebuild arrives with the next resident landscape (seconds
            // later); patch the edited area now so new relief is lit at once.
            if (!metro_ground_fallback.material_field.empty()) {
                core::HitchScope hitch_field("terrain-material-field-patch", "pages", changed_pages.size());
                const double extent = terrain_heightfield.page_extent();
                double min_x = std::numeric_limits<double>::max(), min_z = min_x;
                double max_x = std::numeric_limits<double>::lowest(), max_z = max_x;
                for (const auto page : changed_pages) {
                    min_x = std::min(min_x, page.x * extent); max_x = std::max(max_x, (page.x + 1.0) * extent);
                    min_z = std::min(min_z, page.z * extent); max_z = std::max(max_z, (page.z + 1.0) * extent);
                }
                if (graphics::patch_terrain_material_field(metro_ground_fallback.material_field,
                        terrain_heightfield, min_x, min_z, max_x, max_z))
                    renderer.update_terrain_material_field(metro_ground_fallback.material_field);
            }
            std::sort(changed_pages.begin(), changed_pages.end(), [](auto left, auto right) {
                return left.z != right.z ? left.z < right.z : left.x < right.x;
            });
            if (async_terrain_water) {
                core::HitchScope hitch_copy("terrain-water-job-start", "pages", changed_pages.size());
                auto input = terrain_heightfield.render_world_snapshot();
                terrain_water_job.checksum = input->water_input_checksum();
                auto base = hydrology;
                terrain_water_job.changed_pages = changed_pages;
                terrain_water_job.stats = pending_terrain_refresh;
                terrain_water_job.future = std::async(std::launch::async,
                    [input = std::move(input), base = std::move(base), changed_pages]() mutable {
                        const auto& hydro = base.rebuild_after_terrain_edit(*input, changed_pages);
                        auto water = terrain::WaterGeographySnapshot::build(*input, hydro);
                        graphics::WaterRenderPageCache surfaces;
                        for (const auto page : changed_pages)
                            surfaces.upsert(*input, page, hydro, &water);
                        return TerrainWaterJob::Result{std::move(base), std::move(water), surfaces.release_pages()};
                    });
                terrain_water_job.active = true;
                pending_terrain_refresh.clear();
                return;
            }
            {
                core::HitchScope hitch_hydrology("terrain-hydrology", "pages", changed_pages.size());
                (void)hydrology.rebuild_after_terrain_edit(terrain_heightfield, changed_pages);
            }
            {
                core::HitchScope hitch_water("terrain-water-geography", "pages", changed_pages.size());
                water_geography = terrain::WaterGeographySnapshot::build(terrain_heightfield, hydrology.snapshot());
            }
            terrain_flush_finish(changed_pages, pending_terrain_refresh);
            pending_terrain_refresh.clear();
        };
        const auto refresh_after_terrain_edit = [&](const terrain::TerrainEditResult& edit,
                                                    TerrainVisualRefreshDiagnostics* diagnostics = nullptr) {
            props_dirty = true;
            if (!edit.success || edit.changed_pages.empty()) return;
            pending_terrain_refresh.pages.insert(edit.changed_pages.begin(), edit.changed_pages.end());
            ++pending_terrain_refresh.edits;
            pending_terrain_refresh.changed_samples += edit.changed_samples;
            pending_terrain_refresh.cut_volume += edit.cut_volume;
            pending_terrain_refresh.fill_volume += edit.fill_volume;
            pending_terrain_refresh.mutation_ms += edit.mutation_ms;
            pending_terrain_refresh.last_edit = std::chrono::steady_clock::now();

            // Keep small pointer dabs immediate. Large edits can materialize
            // hundreds of off-camera pages; building eight large tiles before
            // the streaming pass may synchronously build meshes that are then
            // evicted in this same frame. The regular render worker replans
            // against current terrain and rejects stale tickets on later edits.
            ++metro_edit_generation;
            constexpr std::uint32_t immediate_rebuild_budget = 8U;
            if (!hydrology_debug && !perf_sync_terrain_edit_render &&
                edit.changed_pages.size() > immediate_rebuild_budget) {
                if (diagnostics != nullptr) {
                    diagnostics->deferred = true;
                    diagnostics->cache_pages = terrain_cache.pages().size();
                    diagnostics->render_step = zoom_visual_step;
                    diagnostics->tile_size = zoom_tile_size;
                }
            } else {
                refresh_terrain_visual(camera.world_height, immediate_rebuild_budget, diagnostics);
            }
            terrain_upload_required = true;
            preview_upload_required = true;
        };
        const auto refresh_tenant_appearance = [&] {
            std::size_t changed = 0;
            std::unordered_set<std::uint64_t> changed_detail_tiles;
            for (const auto& entity : std::as_const(parcel_buildings).buildings()) {
                parcel_buildings.set_building_market_viability(entity.id,
                    visual_economy.building_gpu_market_viability(entity.id));
                if (parcel_buildings.set_tenant_appearance(entity.id,
                    app::tenant_appearance(visual_economy.find_building_tenants(entity.id)))) {
                    ++changed;
                    if (const auto* parcel=std::as_const(parcel_buildings).find(entity.parcel)) {
                        const graphics::BuildingDetailTile tile{
                            static_cast<std::int32_t>(std::floor(parcel->footprint.center_x/128.0)),
                            static_cast<std::int32_t>(std::floor(parcel->footprint.center_z/128.0))};
                        changed_detail_tiles.insert(tile.key());
                    }
                }
            }
            if (changed) {
                construction_recheck = true;
                building_upload_required = true;
                authored_building_revision_valid = false;
                // The tiled body transaction includes each building's tenant
                // appearance in its owning tile revision. Keep both detail LODs
                // until that body tile is replaced; publication invalidates only
                // replaced_detail_tiles and then installs the new worker scene.
                // A monthly tenant change must not invalidate unrelated tiles
                // or restart all zoom prewarming before any body has changed.
                if (!tiled_building_updates) {
                    pending_building_detail.reset();
                    failed_building_detail_tiles.clear();
                    renderer.refresh_building_details();
                    prepare_published_building_details();
                }
                core::log_format(core::LogLevel::Info,
                    "Tenant appearance changed: buildings={} tiles={} detail_invalidation={}",
                    changed,changed_detail_tiles.size(),
                    tiled_building_updates ? "body-tile-publication" : "merged-body-refresh");
            }
        };
#include "engine/app/city_systems_wiring.inc"
        double city_capture_prepare_ms = 0.0, city_capture_copy_ms = 0.0;
        const auto capture_city_state = [&] {
            terrain_water_publish(true);
            const auto capture_started = std::chrono::steady_clock::now();
            // A snapshot may materialize an initial or genuinely stale solve, but
            // repeated snapshots at the same tick must be side-effect free.
            (void)city_systems->resize_chunks(utility_world.chunks().size());
            prepare_telecom_power_loads();
            (void)utility_loop.update(utility_tick, false);
            (void)power_loop.update(utility_tick, false);
            // A save can be requested before the first simulation frame (for example by
            // the shipping self-test or immediately after New Game).  Materialize the
            // derived civic/outcome state once so the persisted snapshot is restorable
            // even when no frame has run yet.
            refresh_epidemic_healthcare_pressure();
            auto civic_snapshot = visual_civic.capture_persistent_state();
            // Finance can change effective funding at the month boundary after
            // the civic solve. Do not persist new funding with old allocations.
            if (civic_snapshot.dirty || civic_snapshot.facility_diagnostics.size() != civic_snapshot.facilities.size()) {
                (void)visual_civic.update(utility_tick);
                civic_snapshot = visual_civic.capture_persistent_state();
            }
            auto outcome_snapshot = visual_outcomes.capture_persistent_state();
            if (outcome_snapshot.chunks.size() != utility_world.chunks().size()) {
                (void)visual_outcomes.update(utility_tick);
                outcome_snapshot = visual_outcomes.capture_persistent_state();
            }
            const auto capture_prepared = std::chrono::steady_clock::now();
            shipping::CitySaveState city{};
            city.session = game_session.capture_persistent_state();
            city.world.simulation_tick = utility_tick;
            city.world.demography = visual_demography.capture_persistent_state();
            city.world.world = utility_world.capture_persistent_state(); city.world.economy = visual_economy.capture_persistent_state();
            city.world.terrain = terrain_heightfield.capture_persistent_state(); city.world.roads = road_source.capture_persistent_state();
            city.world.corridors = corridor_runtime.capture(road_source);
            city.world.zoning = zoning.capture_persistent_state(); city.world.housing = visual_housing.capture_persistent_state(); city.world.land_use = visual_land_use.capture_persistent_state();
            city.world.migration = visual_migration.capture_persistent_state(); city.world.water = water_network.capture_persistent_state(); city.world.sewage = sewage_network.capture_persistent_state(); city.world.water_loop = utility_loop.capture_persistent_state();
            city.world.power = power_network.capture_persistent_state(); city.world.power_loop = power_loop.capture_persistent_state(); city.world.land_value = visual_land_value.capture_persistent_state();
            city.world.civic = std::move(civic_snapshot); city.world.outcomes = std::move(outcome_snapshot); city.world.transport_demand = visual_transport.capture_persistent_state(); city.world.goods_flow = visual_goods.capture_persistent_state();
            city.world.building_development = visual_development.capture_persistent_state();
            city.world.has_city_systems = true;
            city.world.city_systems = city_systems->capture();
            city.world.has_municipal_territory = true;
            city.world.municipal_territory = city_systems->territory.capture_persistent_state();
            city.world.regional_transport = regional_transport.state();
            city.world.has_parcel_buildings = true;
            city.world.disasters = disasters.capture_persistent_state();
            city.world.parcel_buildings = parcel_buildings.capture_persistent_state();
            city.world.has_utility_facilities = true;
            city.world.placed_props = placed_props;
            city.world.areas = placed_areas;
            city.world.placed_assets = asset_builder.placements;
            city.world.road_distribution = road_distribution;
            city.world.utility_facilities.next_node_id = next_utility_node_id;
            city.world.utility_facilities.solid_waste = solid_waste;
            city.world.utility_facilities.next_record_id = next_utility_record_id;
            city.world.utility_facilities.next_connection_id = next_utility_pipe_id;
            city.world.utility_facilities.placements.reserve(
                utility_facility_placements.size());
            for (const auto& facility : utility_facility_placements) {
                if (const auto kind = water::shore_facility(facility.kind)||water::ground_facility(facility.kind) ?
                    std::optional{static_cast<persistence::UtilityFacilitySaveKind>(facility.kind)}:utility_save_kind(facility.kind)) {
                    city.world.utility_facilities.placements.push_back({facility.id,
                        *kind, facility.x, facility.z, facility.width,
                        facility.depth, facility.rotation});
                }
            }
            city.world.municipal_finance = visual_finance.capture_persistent_state(); city.world.rail = rail_network.capture_persistent_state();
            if (const auto vehicles = rail_vertical_slice.capture_train_runtime_state()) {
                city.world.has_rail_vehicles = true;
                city.world.rail_vehicles = *vehicles;
            }
            (void)generic_rail_vehicle_runtime.synchronize_services(
                rail_network, rail::default_rail_service_motion_spec,
                rail_vertical_slice.visible_train_service_id());
            auto generic_vehicles =
                generic_rail_vehicle_runtime.capture_persistent_state();
            std::unordered_set<rail::RailServiceId> managed_services;
            for (const auto& binding : city.world.rail_vehicles.bindings)
                managed_services.insert(binding.service_id);
            generic_vehicles.bindings.erase(std::remove_if(
                generic_vehicles.bindings.begin(), generic_vehicles.bindings.end(),
                [&managed_services](const auto& binding) {
                    return managed_services.contains(binding.service_id);
                }), generic_vehicles.bindings.end());
            generic_vehicles.vehicles.erase(std::remove_if(
                generic_vehicles.vehicles.begin(), generic_vehicles.vehicles.end(),
                [&managed_services](const auto& vehicle) {
                    return managed_services.contains(vehicle.service_id);
                }), generic_vehicles.vehicles.end());
            if (!generic_vehicles.bindings.empty()) {
                city.world.has_generic_rail_vehicles = true;
                city.world.generic_rail_vehicles = std::move(generic_vehicles);
            }
            city.world.has_chronology = true;
            city.world.solar_hour = solar_clock.hour;
            city.world.has_weather = true;
            city.world.weather = static_cast<std::uint8_t>(weather_state);
            city.world.snow_cover = snow_cover.amount();
            city.world.history = city_history.capture_persistent_state();
            const auto capture_finished = std::chrono::steady_clock::now();
            city_capture_prepare_ms = std::chrono::duration<double,std::milli>(capture_prepared-capture_started).count();
            city_capture_copy_ms = std::chrono::duration<double,std::milli>(capture_finished-capture_prepared).count();
            return city;
        };
        struct BackgroundAutosaveResult {
            bool saved = false;
            std::string error;
            double write_ms = 0.0;
        };
        std::future<BackgroundAutosaveResult> background_autosave;
        std::uint64_t background_autosave_requests = 0U;
        std::uint64_t background_autosave_successes = 0U;
        std::uint64_t background_autosave_failures = 0U;
        double background_autosave_last_capture_ms = 0.0;
        double background_autosave_last_write_ms = 0.0;
        double background_autosave_max_capture_ms = 0.0;
        double background_autosave_max_write_ms = 0.0;
        const auto poll_background_autosave = [&](bool wait) {
            if (!background_autosave.valid()) return false;
            if (!wait && background_autosave.wait_for(std::chrono::seconds{0}) !=
                    std::future_status::ready) return false;
            auto result = background_autosave.get();
            background_autosave_last_write_ms = result.write_ms;
            background_autosave_max_write_ms = std::max(
                background_autosave_max_write_ms, result.write_ms);
            save_manager.invalidate_catalog_cache();
            if (result.saved) {
                ++background_autosave_successes;
                core::log_format(core::LogLevel::Info,
                    "Autosave completed off-frame: capture {:.3f} ms, write {:.3f} ms",
                    background_autosave_last_capture_ms, result.write_ms);
            } else {
                ++background_autosave_failures;
                core::log_format(core::LogLevel::Warning,
                    "Autosave failed off-frame after {:.3f} ms: {}",
                    result.write_ms, result.error);
                if (!perf_ui_soak)
                    notification_feed.push("Unable to autosave",
                        ui::NotificationSeverity::Critical, utility_tick);
            }
            return true;
        };
        const auto begin_background_autosave = [&] (
            std::optional<shipping::CitySaveState> captured_state = std::nullopt,
            double captured_state_ms = -1.0) {
            (void)poll_background_autosave(false);
            if (background_autosave.valid()) return false;
            const auto capture_began = std::chrono::steady_clock::now();
            auto state = captured_state ? std::move(*captured_state) : capture_city_state();
            background_autosave_last_capture_ms = captured_state_ms >= 0.0 ? captured_state_ms :
                std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - capture_began).count();
            background_autosave_max_capture_ms = std::max(
                background_autosave_max_capture_ms,
                background_autosave_last_capture_ms);
            const auto paths = save_manager.paths();
            save_manager.mark_autosave(std::chrono::steady_clock::now());
            ++background_autosave_requests;
            background_autosave = std::async(std::launch::async,
                [paths, state = std::move(state)]() mutable {
                    const auto write_began = std::chrono::steady_clock::now();
                    shipping::SaveManager worker(paths);
                    BackgroundAutosaveResult result{};
                    result.saved = worker.save_autosave(state, {}, &result.error);
                    result.write_ms = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - write_began).count();
                    return result;
                });
            if (!perf_capture_path.empty()) core::log_format(core::LogLevel::Info,
                "Autosave dispatch total_ms={} capture_ms={} prepare_ms={} copy_ms={} pre_captured={}",
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - capture_began).count(),
                background_autosave_last_capture_ms,
                captured_state ? -1.0 : city_capture_prepare_ms,
                captured_state ? -1.0 : city_capture_copy_ms, captured_state.has_value());
            return true;
        };
        const auto confirm_leave_active_city = [&](bool exit_to_desktop) {
            if (!interactive_window_mode || !game_active) return true;
            const std::wstring prompt = !ui::is_japanese_language(shipping_settings.language) ?
                std::wstring{L"Save the current city before "} +
                    (exit_to_desktop ? L"exiting to the desktop" :
                        L"returning to the title screen") +
                    L"?\n\nYes: save and continue\nNo: continue without saving\n"
                    L"Cancel: stay in the city" :
                std::wstring{L"現在の都市を保存してから"} +
                    (exit_to_desktop ? L"デスクトップへ終了しますか？" :
                        L"タイトル画面へ戻りますか？") +
                    L"\n\nはい：保存して続行\nいいえ：保存せず続行\n"
                    L"キャンセル：都市に戻る";
            const int choice = MessageBoxW(window.native_handle(), prompt.c_str(),
                L"Metroplex", MB_YESNOCANCEL | MB_ICONQUESTION | MB_DEFBUTTON1);
            std::string save_error;
            const auto leave_choice = choice == IDYES ? shipping::LeaveChoice::Save :
                choice == IDNO ? shipping::LeaveChoice::Discard :
                shipping::LeaveChoice::Cancel;
            const auto resolution = shipping::resolve_leave_request(true, leave_choice, [&] {
                (void)poll_background_autosave(true);
                return save_manager.save_manual(capture_city_state(), {}, &save_error);
            });
            if (resolution.allow_leave || !resolution.save_failed)
                return resolution.allow_leave;
            core::log_format(core::LogLevel::Warning,
                "Save before leaving the city failed: {}", save_error);
            MessageBoxW(window.native_handle(),
                localized_wide(
                    L"都市を保存できなかったため、Metroplexを開いたままにしました。\n\n"
                    L"もう一度保存するか、終了確認で「いいえ」を選んで保存せずに終了してください。",
                    L"The city could not be saved. Metroplex will remain open.\n\n"
                    L"Try saving again, or choose No on the exit prompt to leave without saving."),
                localized_wide(L"Metroplex - 保存失敗", L"Metroplex - Save failed"),
                MB_OK | MB_ICONERROR);
            return false;
        };
        window.set_close_request_callback([&] {
            return confirm_leave_active_city(true);
        });
        const auto prime_station_asset_decorators = [&](std::string_view context,
            std::string* warning = nullptr) {
            std::string preload_error;
            const bool ready = rail_vertical_slice.prime_station_asset_decorators(
                rail_network, published_asset_catalog, runtime_paths.asset_root,
                &preload_error);
            if (!ready && !preload_error.empty()) {
                core::log_format(core::LogLevel::Warning,
                    "Station asset preload during {}: {}", context, preload_error);
            }
            if (warning != nullptr) *warning = std::move(preload_error);
            return ready;
        };
