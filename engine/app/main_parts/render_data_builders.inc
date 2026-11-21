        const auto build_road_utility_overlay = [&](ui::UtilityNetworkKind network) -> const graphics::RoadRenderMesh& {
            const auto kind = network == ui::UtilityNetworkKind::Power ? 0U : network == ui::UtilityNetworkKind::Water ? 1U : 2U;
            const auto mask = static_cast<std::uint8_t>(1U << kind);
            const auto focus_x=std::floor(camera.center_x/256.0)*256.0;
            const auto focus_z=std::floor(camera.center_y/256.0)*256.0;
            const auto radius=std::clamp(std::ceil(camera.world_height/256.0)*512.0,768.0,8192.0);
            const graphics::RoadRenderBounds region{focus_x-radius,focus_z-radius,focus_x+radius,focus_z+radius};
            // Only geometry and the displayed service colours invalidate this
            // view. Occupancy/economy ticks must not rebuild detailed meshes.
            const auto spatial_revision = parcel_buildings.spatial_revision();
            const std::optional<UtilityPaletteKey> palette_key=spatial_revision ?
                std::optional{UtilityPaletteKey{kind,*spatial_revision,parcel_buildings.road_utility_revision(),
                    road_source.committed_change_stamp(),news_session_revision,utility_world.chunks().size()}} : std::nullopt;
            std::uint64_t color_revision = 0;
            if(palette_key && cached_utility_palette_key==palette_key) {
                publish_information_colors({}, {}, nullptr, palette_key);
                color_revision=cached_utility_color_revision;
            } else {
                std::unordered_map<std::uint64_t,graphics::BuildingDataOverlayColor> road_colors;
                for (const auto& district : road_distribution_layout.districts()) {
                    const auto road = district.roads.front();
                    const auto color = graphics::utility_building_color(
                        (parcel_buildings.road_utility_access(road)&mask) != 0,
                        parcel_buildings.road_utility_service(road, std::array<double,3>{1,1,1})[kind]);
                    for (const auto id : district.roads) road_colors.emplace(id, color);
                    const bool supplied = (parcel_buildings.road_utility_access(road)&mask) != 0 &&
                        parcel_buildings.road_utility_service(road, std::array<double,3>{1,1,1})[kind] >= .99999;
                    color_revision ^= district.id + (supplied ? 1U : 0U) + 0x9e3779b97f4a7c15ULL +
                        (color_revision<<6) + (color_revision>>2);
                }
                std::vector<graphics::BuildingDataOverlayChunk> colors(utility_world.chunks().size());
                for (auto& chunk : colors) for (auto& color : chunk) color={.87F,.12F,.16F,1.F};
                publish_information_colors(colors, {}, &road_colors, palette_key);
                if(palette_key) cached_utility_color_revision=color_revision;
            }
            const auto body_revision = spatial_revision ? *spatial_revision :
                graphics::growable_building_body_revision(
                    parcel_buildings, &terrain_heightfield, 0U, &utility_overlay_revision_cache);
            std::uint64_t layout_revision=0;
            const auto mix_layout=[&](std::uint64_t value) {
                layout_revision^=value+0x9e3779b97f4a7c15ULL+(layout_revision<<6)+(layout_revision>>2);
            };
            for(const auto& node:power_network.nodes()) {
                mix_layout(node.id);mix_layout(std::bit_cast<std::uint64_t>(node.x));mix_layout(std::bit_cast<std::uint64_t>(node.z));
            }
            for(const auto& f:utility_facility_placements) mix_layout(facility_visual_revision(f));
            const auto hash_edges=[&](const auto& edges) {
                for(const auto& edge:edges) {mix_layout(edge.id);mix_layout(edge.from);mix_layout(edge.to);mix_layout(edge.enabled);}
            };
            if(kind==0)hash_edges(power_network.lines());
            else if(kind==1)hash_edges(water_network.pipes());
            else hash_edges(sewage_network.pipes());
            for(const auto& segment:utility_network_segments) {
                mix_layout(segment.id);mix_layout(static_cast<std::uint64_t>(segment.network));
            }
            const std::array<std::uint64_t,10> key{color_revision,layout_revision,
                road_source.committed_change_stamp(),body_revision,terrain_heightfield.render_content_hash(),
                std::bit_cast<std::uint64_t>(focus_x),std::bit_cast<std::uint64_t>(focus_z),std::bit_cast<std::uint64_t>(radius),
                news_session_revision,road_distribution.import_node};
            if (spatial_revision && utility_info_cache_keys[kind]==key) return utility_info_cache[kind];
            const auto overlay_started = std::chrono::steady_clock::now();
            graphics::UtilityAreaMask area(std::max(4.0,radius/256.0));
            const auto visible=[&](double x,double z,double extent=0.0) {
                return x+extent>=region.minimum_x && x-extent<=region.maximum_x &&
                    z+extent>=region.minimum_y && z-extent<=region.maximum_y;
            };
            for(const auto& district:road_distribution_layout.districts()) {
                for(auto id:district.roads) {
                    const auto* road=road_source.find_segment(id); if(!road) continue;
                    const auto* a=road_source.find_node(road->from_node), *b=road_source.find_node(road->to_node);
                    if(!a || !b) continue;
                    const auto points=transport::segment_centerline(*road,a->position,b->position);
                    for(std::size_t k=1;k<points.size();++k) {
                        const auto dx=points[k].x-points[k-1].x, dz=points[k].y-points[k-1].y;
                        const auto length=std::hypot(dx,dz);
                        const auto x=(points[k].x+points[k-1].x)*.5, z=(points[k].y+points[k-1].y)*.5;
                        if(visible(x,z,length*.5+20.0))
                            area.add_patch(x,z,length+8.0,32.0,std::atan2(dz,dx),district.id);
                    }
                }
            }
            for(const auto& parcel:parcel_buildings.parcels()) {
                const auto d=road_distribution_layout.district_for(parcel.road_id);
                if(d>=road_distribution_layout.districts().size()) continue;
                const auto& p=parcel.footprint;
                if(visible(p.center_x,p.center_z,std::max(p.width,p.depth)))
                    area.add_patch(p.center_x,p.center_z,p.width+6.0,p.depth+6.0,p.rotation,
                        road_distribution_layout.districts()[d].id);
            }
            auto mesh=area.mesh(terrain_heightfield);
            // The colour field covers all parcels at every camera distance;
            // this preview contains only the utility network visualization.
            std::string error;
            const std::array<float,4> trunk_color{.025F,.14F,.95F,1.F};
            const auto draw_edges=[&](const auto& edges) {
                for(const auto& authored:utility_network_segments) if(authored.network==network) {
                    const auto edge=std::find_if(edges.begin(),edges.end(),[&](const auto& e){return e.id==authored.id;});
                    if(edge==edges.end()) continue;
                    const auto a=utility_node_position(edge->from), b=utility_node_position(edge->to);
                    if(!a || !b) continue;
                    const auto color=edge->enabled ? trunk_color : std::array<float,4>{.25F,.25F,.28F,1.F};
                    // Dark blue ground trace stays readable even behind pylons.
                    append_utility_overlay_link(mesh,*a,*b,terrain_heightfield,color,1.1);
                    if(kind==0) {
                        const auto length=std::hypot(b->x-a->x,b->y-a->y);
                        const auto spans=std::max(1,static_cast<int>(std::ceil(length/28.0)));
                        for(int n=0;n<=spans;++n) {
                            const auto t=static_cast<double>(n)/spans;
                            const auto x=a->x+(b->x-a->x)*t,z=a->y+(b->y-a->y)*t;
                            if(!visible(x,z)) continue;
                            const float ground=static_cast<float>(terrain_heightfield.sample_render_height(x,z));
                            // An elevated mast and cross-arm use a narrow solid
                            // silhouette; no alpha-white geometry in info views.
                            // vertical quads (both axes) so edge-on views remain legible
                            const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
                            for(auto p:std::array<std::array<double,3>,8>{{{x-.35,ground,z},{x+.35,ground,z},{x+.35,ground+13,z},{x-.35,ground+13,z},
                                {x,ground,z-.35},{x,ground,z+.35},{x,ground+13,z+.35},{x,ground+13,z-.35}}}) {
                                graphics::RoadRenderVertex v{}; for(unsigned j=0;j<3;++j)v.position[j]=static_cast<float>(p[j]);
                                std::copy(color.begin(),color.end(),v.color);v.asset_material=graphics::data_overlay_material_marker;mesh.vertices.push_back(v);
                            }
                            for(auto j:{0U,1U,2U,0U,2U,3U,4U,5U,6U,4U,6U,7U})mesh.indices.push_back(base+j);
                            const std::array<rail::RailUpgradePoint,2> arm{{{x-2.5,z,ground+11},{x+2.5,z,ground+11}}};
                            auto arm_mesh=upgrade_strip_mesh(arm,.45,true);
                            for(auto& v:arm_mesh.vertices)std::copy(color.begin(),color.end(),v.color);
                            (void)append_rail_preview_mesh(mesh,arm_mesh);
                        }
                        std::vector<rail::RailUpgradePoint> wire;
                        for(int n=0;n<=spans*8;++n) {
                            const auto t=static_cast<double>(n)/(spans*8);
                            const auto x=a->x+(b->x-a->x)*t,z=a->y+(b->y-a->y)*t;
                            wire.push_back({x,z,terrain_heightfield.sample_render_height(x,z)+11.0-1.6*std::sin(std::numbers::pi_v<double>*std::fmod(t*spans,1.0))});
                        }
                        auto wires=upgrade_strip_mesh(wire,.35,true);
                        for(auto& v:wires.vertices)std::copy(color.begin(),color.end(),v.color);
                        (void)append_rail_preview_mesh(mesh,wires);
                    }
                }
            };
            if(kind==0)draw_edges(power_network.lines());else if(kind==1)draw_edges(water_network.pipes());else draw_edges(sewage_network.pipes());
            for(std::size_t facility_index=0;facility_index<utility_facility_placements.size();++facility_index) {
                const auto& facility=utility_facility_placements[facility_index];
                const auto k=water::water_facility(facility.kind)?1U:water::sewage_facility(facility.kind)?2U:0U;
                if(k!=kind || !utility_facility_gameplay_spec(facility.kind).utility_network || !visible(facility.x,facility.z))continue;
                const bool cached=facility_index<utility_mesh_cache.size() && utility_mesh_cache[facility_index].valid &&
                    utility_mesh_cache[facility_index].revision==facility_visual_revision(facility);
                auto body=cached ? utility_mesh_cache[facility_index].mesh :
                    graphics::build_utility_facility_mesh(facility.kind,facility.x,facility.z,facility.rotation,&terrain_heightfield,false,true,authored_utility_model(facility.kind),utility_facility_rendering(facility));
                for(auto& v:body.vertices) {
                    std::copy(trunk_color.begin(),trunk_color.end(),v.color);
                    v.asset_material=graphics::data_overlay_material_marker;v.road_profile=0;v.road_flags=0;
                }
                (void)append_rail_preview_mesh(mesh,body);
            }
            if(const auto p=utility_node_position(road_distribution.import_node)) {
                append_utility_overlay_link(mesh,{p->x-5,p->y},{p->x+5,p->y},terrain_heightfield,trunk_color,1.5);
                append_utility_overlay_link(mesh,{p->x,p->y-5},{p->x,p->y+5},terrain_heightfield,trunk_color,1.5);
            }
            utility_info_cache_keys[kind]=key;
            utility_info_cache[kind]=std::move(mesh);
            ++utility_info_mesh_generations[kind];
            if (!perf_capture_path.empty()) core::log_format(core::LogLevel::Info,
                "Utility overlay kind={} build_ms={} vertices={}",kind,
                std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-overlay_started).count(),
                utility_info_cache[kind].vertices.size());
            return utility_info_cache[kind];
        };
        const auto publish_road_utility_preview=[&](ui::UtilityNetworkKind network) {
            const auto kind=network==ui::UtilityNetworkKind::Power ? 0U : network==ui::UtilityNetworkKind::Water ? 1U : 2U;
            const auto& mesh=build_road_utility_overlay(network);
            const std::array<std::uint64_t,3> key{kind,utility_info_mesh_generations[kind],news_session_revision};
            // Every other preview writer advances this renderer revision. Thus
            // returning from terrain/placement/another view always restores the
            // complete utility mesh, while a stationary refresh sends nothing.
            if(published_utility_preview!=key || published_utility_preview_revision!=renderer.preview_revision()) {
                renderer.set_preview_mesh(mesh);
                published_utility_preview=key;
                published_utility_preview_revision=renderer.preview_revision();
            }
        };
        graphics::RoadRenderMesh cached_building_bodies;
        graphics::GrowableBuildingMeshMetrics cached_body_metrics;
        std::uint64_t cached_body_revision = 0;
        bool cached_body_valid = false;
        graphics::GrowableRevisionCache growable_revision_cache;
        graphics::AsyncBuildingDetails building_detail_worker;
        graphics::BuildingDetailResidency building_detail_residency;
        graphics::AsyncBuildingDetails building_base_worker;
        std::uint64_t pending_base_revision=0, cached_static_body_revision=0;
        std::optional<graphics::BuildingDetailResult> pending_building_detail;
        std::unordered_set<std::uint64_t> failed_building_detail_tiles;
        // Immutable body/lot scenes share a transaction: the old city remains
        // drawable until every replacement has reached the GPU.
        graphics::AsyncBuildingBase construction_base_worker(!perf_cpu_serial);
        graphics::AsyncParcelDressing construction_lot_worker(perf_cpu_serial?1U:2U);
        graphics::BuildingBaseView construction_base_view;
        std::uint64_t construction_base_view_key = 0;
        bool tiled_building_updates = false, construction_scene_ready = true;
        bool construction_first_view_ready = false;
        graphics::RoadRenderBounds construction_first_view_bounds{};
        const bool bake_initial_details = launch_arguments.has_exact_flag(L"--bake-hachiyo-initial-details");
        const auto initial_detail_path = runtime_paths.asset_root / "worlds/hachiyo-initial-details.mpx";
        using InitialDetailResults = std::vector<graphics::BuildingDetailResult>;
        std::future<std::optional<InitialDetailResults>> initial_detail_read;
        InitialDetailResults baked_initial_details;
        std::size_t initial_detail_cursor = 0;
        app::HachiyoDetailTiles initial_detail_tiles;
        std::array<std::vector<std::uint64_t>, 2> initial_detail_keys;
        std::array<std::unordered_set<std::uint64_t>, 2> initial_detail_exported;
        std::array<std::vector<std::uint64_t>, 2> initial_detail_retained;
        std::uint64_t initial_detail_key = 0;
        bool initial_details_required = false, initial_details_ready = false;
        bool construction_recheck = false;
        std::optional<graphics::BuildingBodyProof> pending_native_body_proof;
        std::shared_ptr<const WindHdrSceneSnapshot> pending_native_body_wind_hdr;
        bool pending_native_body_complete=false;
        std::optional<std::uint64_t> construction_failed_revision;
        bool building_upload_required = true;
        std::uint64_t construction_epoch = 1, construction_static_revision = 0;
        std::uint64_t construction_parcel_layout_revision = 0;
        std::array<std::unordered_map<std::uint64_t,std::uint64_t>,4> construction_keys;
        std::uint64_t next_construction_key = 1;
        std::unordered_map<std::uint64_t,std::uint64_t> committed_construction_keys;
        std::unordered_map<std::uint64_t,std::uint64_t> committed_body_content;
        std::uint64_t committed_construction_layout=0;
        bool committed_construction_wind_empty=false;
        std::uint64_t committed_base_scene_revision = 0, committed_lot_scene_revision = 0;
        std::uint64_t committed_body_source = 0;
        std::shared_ptr<const graphics::BuildingBaseScene> committed_base_scene;
        const auto env_flag_enabled_by_default = [](const wchar_t* name) {
            wchar_t value[8]{};
            const DWORD count = GetEnvironmentVariableW(name, value, 8U);
            if (count == 0U || count >= 8U) return true;
            std::wstring lower;
            lower.reserve(count);
            for (DWORD i = 0U; i < count; ++i) {
                const wchar_t ch = value[i];
                lower.push_back(ch >= L'A' && ch <= L'Z'
                    ? static_cast<wchar_t>(ch + (L'a' - L'A'))
                    : ch);
            }
            return lower != L"0" && lower != L"off" && lower != L"false";
        };
        const bool zoom_preparation_optimization =
            env_flag_enabled_by_default(L"METROPLEX_ZOOM_PREPARATION_OPTIMIZATION");
        std::array<std::unordered_map<std::uint64_t,std::shared_ptr<const graphics::BuildingBaseTile>>,2> construction_facility_tiles;
        // METROPLEX_EXPERIMENTAL_FAR_FACILITY: drop sub-pixel facility parts at
        // overview distances. Enabled by default; set to 0/off/false to keep near tiles.
        const bool far_facility_experiment =
            env_flag_enabled_by_default(L"METROPLEX_EXPERIMENTAL_FAR_FACILITY");
        // Far engages at 800 m and releases below 720 m; the hysteresis keeps a
        // camera parked at the boundary from thrashing the tile revision.
        bool far_facility_far_view = false;
        const auto far_facility_view = [&]() -> bool {
            if (!far_facility_experiment) return false;
            if (!far_facility_far_view && camera.world_height >= 800.0) far_facility_far_view = true;
            else if (far_facility_far_view && camera.world_height < 720.0) far_facility_far_view = false;
            return far_facility_far_view;
        };
        // Near and far tiles must never share one facility tile revision.
        constexpr std::uint64_t far_facility_revision_flag = 0xFA2FAC17ULL;
        // METROPLEX_EXPERIMENTAL_FAR_LOT: replace every lot's site detail with
        // one coarse terrain-following ground fan at overview distances. Enabled
        // by default; set to 0/off/false to keep the living parcel everywhere.
        const bool far_lot_experiment =
            env_flag_enabled_by_default(L"METROPLEX_EXPERIMENTAL_FAR_LOT");
        // Same engage/release hysteresis as the far facility prototype.
        bool far_lot_far_view = false;
        const auto far_lot_view = [&]() -> bool {
            if (!far_lot_experiment) return false;
            if (!far_lot_far_view && camera.world_height >= 800.0) far_lot_far_view = true;
            else if (far_lot_far_view && camera.world_height < 720.0) far_lot_far_view = false;
            return far_lot_far_view;
        };
        std::shared_ptr<const terrain::TerrainHeightfield> construction_terrain;
        const auto construction_key = [&](std::size_t layer, std::uint64_t semantic) {
            auto [it,inserted] = construction_keys[layer].try_emplace(semantic,0);
            if (inserted) it->second = next_construction_key++;
            return it->second;
        };
        struct ConstructionDecode {
            std::unique_ptr<graphics::RoadRenderMesh> mesh;
            std::unique_ptr<graphics::dx12::Dx12Renderer::PreparedAuthoredBuildingTile> prepared;
            double decode_ms=0;
        };
        struct ConstructionDecodeRequest {
            std::shared_ptr<const graphics::BuildingBaseTile> tile;
            std::future<ConstructionDecode> future;
            bool prefetched=false;
        };
        constexpr std::size_t construction_decode_lookahead = 4U;
        struct ConstructionFallbackPrep {
            std::vector<graphics::BuildingVisualPage> fallbacks;
            std::vector<graphics::ParcelDressingFallback> lot_fallbacks;
        };
        struct ConstructionUpdatePrep {
            std::vector<std::pair<std::uint64_t,std::shared_ptr<const graphics::BuildingBaseTile>>> uploads;
            std::vector<std::uint64_t> replaced_detail_tiles;
            std::unordered_map<std::uint64_t,std::uint64_t> replaced_detail_keys;
            std::vector<std::size_t> group_ends;
            std::size_t initial_upload_end = 0;
            std::vector<graphics::BuildingVisualPage> initial_fallbacks;
            bool has_initial_fallbacks = false;
            // Validated off-thread: scanning every facility vertex cost ~35 ms
            // on the main thread at each camera-driven construction commit.
            bool facilities_complete = true;
            std::vector<std::pair<std::uint64_t,std::uint64_t>> desired;
        };
        struct ConstructionUpdate {
            std::shared_ptr<const WindHdrSceneSnapshot> wind_hdr;
            std::shared_ptr<const building::ParcelBuildingSystem> model;
            std::shared_ptr<const terrain::TerrainHeightfield> terrain;
            std::shared_ptr<const graphics::ParcelDressingGroundSupport> support;
            std::shared_ptr<const graphics::BuildingBaseScene> bodies;
            std::shared_ptr<const graphics::ParcelDressingScene> lots;
            std::vector<std::pair<std::uint64_t,std::shared_ptr<const graphics::BuildingBaseTile>>> facilities;
            std::vector<graphics::BuildingVisualPage> fallbacks;
            std::vector<graphics::BuildingVisualPage> initial_fallbacks;
            std::vector<std::pair<std::uint64_t,std::shared_ptr<const graphics::BuildingBaseTile>>> uploads;
            std::vector<std::pair<std::uint64_t,std::uint64_t>> desired;
            std::vector<std::size_t> group_ends;
            std::size_t group_cursor=0;
            bool paired_publication=false, initial_partial=false;
            graphics::RoadRenderBounds initial_bounds{};
            std::size_t initial_upload_end=0;
            std::uint64_t layout_identity=0;
            std::vector<std::uint64_t> replaced_detail_tiles;
            std::unordered_map<std::uint64_t,std::uint64_t> replaced_detail_keys;
            std::uint64_t revision = 0, static_revision = 0, tick = 0;
            std::size_t upload_cursor = 0;
            std::size_t body_prestage_cursor = 0;
            std::size_t body_progress_staged = 0;
            std::shared_ptr<const graphics::BuildingBaseTile> body_progress_tile;
            std::vector<std::shared_ptr<const graphics::BuildingBaseTile>> body_prestage_order;
            double focus_x = 0.0, focus_z = 0.0;
            double decode_ms=0,decode_wait_ms=0;
            std::uint64_t decode_jobs=0,prefetch_dispatched=0,prefetch_consumed=0,stale_decode_results=0;
            std::uint64_t prepared_preserved_ready_skips=0;
            std::vector<ConstructionDecodeRequest> decode_queue;
            // A compressed CPU cache never expands the entire city at once.
            std::unique_ptr<graphics::RoadRenderMesh> decoded_upload;
            std::unique_ptr<graphics::dx12::Dx12Renderer::PreparedAuthoredBuildingTile> prepared_upload;
            std::uint64_t decoded_upload_key = 0;
            float detail_density = 1.F;
            graphics::GrowableMeshLayer base_layer = graphics::GrowableMeshLayer::CompactBase;
            graphics::BuildingBodyProof body_proof;
            bool mid_cards = false;
            bool lots_requested = false, prepared = false, replace_landscape = false, loading = false;
            bool facilities_complete = true;
            std::optional<std::future<ConstructionFallbackPrep>> fallback_prep_future;
            std::optional<std::future<ConstructionUpdatePrep>> update_prep_future;
            std::chrono::steady_clock::time_point started;
        };
        // Prepare a bounded window of immutable tiles while the render thread
        // uploads the head. The upload and publication order stays unchanged.
        const bool loading_prefetch_enabled =
            !launch_arguments.has_exact_flag(L"--perf-disable-loading-prefetch");
        jobs::JobSystem construction_decode_jobs(2U);
        struct FixtureLandscapeRequest {
            std::future<app::PopulationCityLandscapeResult> future;
            std::uint64_t terrain_revision = 0U, epoch = 0U;
            std::chrono::steady_clock::time_point started;
        };
        // Keep at most one job, including across reset: a completed old epoch
        // is discarded before another is queued. The promise-backed future
        // never joins; the existing pool joins before the blueprint is destroyed.
        std::optional<FixtureLandscapeRequest> fixture_landscape_request;
        enum class FixtureLandscapeStatus { Ready, Pending, Failed };
        const auto prepare_fixture_landscape = [&](std::uint64_t terrain_revision) {
            // Startup has already built the initial landscape. The legacy and
            // capture paths deliberately retain their synchronous behavior.
            if (!playable_city_blueprint || !landscape_cache_valid ||
                perf_cpu_serial || perf_legacy_building_updates || playable_city_capture ||
                landscape_terrain_revision == terrain_revision)
                return FixtureLandscapeStatus::Ready;
            if (fixture_landscape_request) {
                auto& request = *fixture_landscape_request;
                if (request.future.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                    return FixtureLandscapeStatus::Pending;
                const bool current = request.epoch == construction_epoch &&
                    request.terrain_revision == terrain_revision;
                const auto elapsed_ms = std::chrono::duration<double,std::milli>(
                    std::chrono::steady_clock::now() - request.started).count();
                try {
                    auto result = request.future.get();
                    fixture_landscape_request.reset();
                    if (current) {
                        core::log_format(core::LogLevel::Info,
                            "Fixture landscape worker accepted: epoch={} terrain={} ms={:.3f}",
                            construction_epoch,terrain_revision,elapsed_ms);
                        prepared_fixture_landscape = std::move(result);
                        prepared_fixture_landscape_terrain = terrain_revision;
                        return FixtureLandscapeStatus::Ready;
                    }
                    core::log_format(core::LogLevel::Info,
                        "Fixture landscape worker discarded: superseded input, ms={:.3f}",elapsed_ms);
                } catch (const std::exception& error) {
                    fixture_landscape_request.reset();
                    if (current) {
                        core::log_format(core::LogLevel::Error,
                            "Fixture landscape preparation failed: {}", error.what());
                        return FixtureLandscapeStatus::Failed;
                    }
                } catch (...) {
                    fixture_landscape_request.reset();
                    if (current) {
                        core::log(core::LogLevel::Error, "Fixture landscape preparation failed");
                        return FixtureLandscapeStatus::Failed;
                    }
                }
            }
            if (!construction_terrain || construction_terrain->render_content_hash() != terrain_revision)
                construction_terrain = terrain_heightfield.render_world_snapshot();
            const auto terrain_snapshot = construction_terrain;
            // The blueprint is created once at startup and outlives the job
            // pool; the immutable terrain is owned by the submitted task.
            const auto* blueprint = &*playable_city_blueprint;
            const auto budget = app::population_city_landscape_budget(blueprint->config.target_population);
            const auto promise = std::make_shared<std::promise<app::PopulationCityLandscapeResult>>();
            FixtureLandscapeRequest request;
            request.terrain_revision = terrain_revision;
            request.epoch = construction_epoch;
            request.started = std::chrono::steady_clock::now();
            request.future = promise->get_future();
            construction_decode_jobs.submit([promise,blueprint,terrain_snapshot,budget] {
                try {
                    promise->set_value(app::build_population_city_landscape_mesh(
                        *blueprint, terrain_snapshot.get(), false, budget.vertices, budget.indices));
                } catch (...) { promise->set_exception(std::current_exception()); }
            });
            fixture_landscape_request = std::move(request);
            return FixtureLandscapeStatus::Pending;
        };
        std::unique_ptr<ConstructionUpdate> construction_update;
        std::shared_ptr<const graphics::ParcelDressingGroundSupport> construction_ground_support;
        std::uint64_t construction_support_revision = 0;
        const auto begin_city_presentation = [&] {
            if (!interactive_window_mode || automated_startup) return;
#if defined(METROPLEX_WEB_UI_AVAILABLE)
            const bool dom_loading = web_ui_enabled && web_ui.ready();
            if (dom_loading)
                (void)web_ui.post_json("{\"type\":\"cityLoading\",\"active\":true,\"progress\":0.72}");
#else
            const bool dom_loading = false;
#endif
            if (!dom_loading && !startup_loading_active && !startup_loading.start(window.width(), window.height(),
                    L"Metroplex", localized_wide(L"都市を準備しています", L"Preparing your city"),
                    ui::is_japanese_language(shipping_settings.language), startup_fullscreen,window.native_handle()))
                throw std::runtime_error("Could not create the city loading window");
            startup_loading_active = true;
            city_presentation_gate.begin(std::chrono::steady_clock::now());
            // Rendering and bounded uploads continue while input/simulation pause.
            simulation_priority_mode = false;
            window.set_input_enabled(false);
            window.show();
            startup_stage(.72F, L"建物と地面を準備しています", L"Preparing buildings and ground");
        };
        const auto reset_construction_updates = [&] {
            overview_published_buildings.reset(); overview_published_terrain.reset();
            ++construction_epoch;
            construction_base_worker.invalidate(); construction_lot_worker.invalidate();
            building_base_worker.invalidate(); building_detail_worker.invalidate();
            pending_base_revision = 0; cached_body_valid = false;
            pending_building_detail.reset(); failed_building_detail_tiles.clear();
            pending_native_body_proof.reset(); pending_native_body_wind_hdr.reset();
            pending_native_body_complete = false;
            // The update owns its result futures. Dropping it discards their
            // results without waiting for queued workers or publishing old tiles.
            renderer.begin_building_detail_city(construction_epoch);
            construction_update.reset(); construction_ground_support.reset();
            prepared_fixture_landscape.reset();
            pending_tile_wind_hdr.reset();
            construction_terrain.reset();
            renderer.clear_authored_building_tiles();
            committed_construction_keys.clear();
            committed_body_content.clear();
            committed_construction_layout=0;committed_construction_wind_empty=false;
            committed_base_scene_revision = committed_lot_scene_revision = committed_body_source = 0;
            committed_base_scene.reset();
            for (auto& cache : construction_facility_tiles) cache.clear();
            tiled_building_updates = false; construction_scene_ready = false;
            construction_first_view_ready = false;
            initial_details_required = initial_details_ready = false;
            initial_detail_read = {};
            baked_initial_details.clear();
            initial_detail_cursor = 0;
            initial_detail_tiles = {};
            initial_detail_keys = {};
            initial_detail_exported = {};
            initial_detail_retained = {};
            initial_detail_key = 0;
            renderer.set_landscape_foliage({});
            landscape_cache_valid = false;
            construction_static_revision = 0; construction_recheck = true;
            construction_failed_revision.reset();
            authored_building_revision_valid = false;
        };
        const auto request_construction_update = [&](std::uint64_t revision,
            std::uint64_t static_revision, const std::vector<std::uint64_t>& utility_keys,
            const std::vector<std::uint64_t>& civic_keys,graphics::BuildingBodyProof body_proof) {
            if (construction_update) return;
            const auto started = std::chrono::steady_clock::now();
            const bool bootstrap = !tiled_building_updates;
            tiled_building_updates = true;
            if (bootstrap) construction_scene_ready = false;
            auto update = std::make_unique<ConstructionUpdate>();
            update->wind_hdr=staged_wind_hdr;
            update->loading = bootstrap;
            update->focus_x = camera.center_x;
            update->focus_z = camera.center_y;
            const auto model_started = std::chrono::steady_clock::now();
            update->model = parcel_buildings.shared_snapshot();
            update->detail_density = active_detail_density;
            update->base_layer = active_base_layer;
            update->body_proof=body_proof;
            // Authored lot geometry is retained at full detail; view selection
            // belongs to rendering, never the construction transaction.
            update->mid_cards = false;
            if (!construction_terrain || construction_terrain->render_content_hash() != terrain_heightfield.render_content_hash())
                construction_terrain = terrain_heightfield.render_world_snapshot();
            update->terrain = construction_terrain;
            update->revision = revision; update->static_revision = static_revision;
            update->tick = utility_tick; update->started = started;
            // Body generation only reads these immutable inputs. Start it
            // before landscape/support/facility preparation so the worker
            // overlaps foreground setup without borrowing mutable city state.
            construction_base_worker.request_shared(update->model,growable_building_catalog,
                runtime_paths.asset_root,*update->terrain,update->tick,construction_epoch,update->base_layer,
                update->model->buildings().size()>=128U ? graphics::GrowableDetailFocus{true,growable_detail_focus.x,growable_detail_focus.z,active_body_focus_radius} : graphics::GrowableDetailFocus{},update->terrain,
                construction_base_view,update->loading,
                hachiyo_city_fixture && bootstrap && !playable_city_capture ?
                    runtime_paths.asset_root / "worlds/hachiyo-buildings.mpx" : std::filesystem::path{},
                launch_arguments.has_exact_flag(L"--bake-hachiyo-buildings"),
                hachiyo_city_fixture && bootstrap && !playable_city_capture
                    ? runtime_paths.user_data_root / "cache/hachiyo-buildings.mpx" : std::filesystem::path{});
            const auto model_finished = std::chrono::steady_clock::now();
            const auto previous_landscape_misses = landscape_cache_misses;
            graphics::RoadRenderMesh unused;
            (void)append_playable_city_dressing(unused, authored_building_metrics, true);
            const bool replace_landscape = bootstrap || previous_landscape_misses != landscape_cache_misses;
            const bool hidden_bootstrap = bootstrap && (startup_loading_active || renderer.frame_serial() == 0U);
            if (replace_landscape && hidden_bootstrap) {
                authored_building_mesh = cached_landscape_mesh;
                authored_building_upload_required = true;
            }
            update->replace_landscape = replace_landscape && !hidden_bootstrap;
            const auto landscape_finished = std::chrono::steady_clock::now();
            const auto mix = [](std::uint64_t h,std::uint64_t v) { return (h^v)*1099511628211ULL; };
            auto support_revision = mix(road_source_content_hash(),rail_network.state_hash());
            support_revision = mix(support_revision,landscape_cache_misses);
            const auto additional_ground = additional_ground_reservations ?
                additional_ground_reservations() : std::vector<building::ParcelFootprint>{};
            for (const auto& footprint : additional_ground)
                for (double v : {footprint.center_x,footprint.center_z,footprint.width,footprint.depth,footprint.rotation})
                    support_revision = mix(support_revision,std::bit_cast<std::uint64_t>(v));
            for (auto key : civic_keys) support_revision = mix(support_revision,key);
            if (!construction_ground_support || construction_support_revision != support_revision) {
                auto support = std::make_shared<graphics::ParcelDressingGroundSupport>();
                support->revision = support_revision;
                for(const auto& segment:road_source.segments()) {
                    if(segment.grade!=transport::RoadGrade::AtGrade)continue;
                    const auto* from=road_source.find_node(segment.from_node);
                    const auto* to=road_source.find_node(segment.to_node);
                    if(!from||!to)continue;
                    const auto points=transport::segment_centerline(segment,from->position,to->position);
                    const double half_width=transport::road_corridor_type(segment.profile).total_width*.5;
                    for(std::size_t i=1;i<points.size();++i)
                        support->corridors.push_back({{points[i-1].x,points[i-1].y},
                            {points[i].x,points[i].y},half_width});
                }
                std::unordered_map<rail::RailNodeId,graphics::parcel_ground::Point> ground_rail_nodes;
                for(const auto& node:rail_network.nodes())ground_rail_nodes.emplace(node.id,
                    graphics::parcel_ground::Point{node.x,node.z});
                for(const auto& edge:rail_network.edges()) {
                    if(!edge.enabled || edge.elevation_mode!=rail::RailElevationMode::Surface)continue;
                    const auto from=ground_rail_nodes.find(edge.from),to=ground_rail_nodes.find(edge.to);
                    if(from!=ground_rail_nodes.end()&&to!=ground_rail_nodes.end())
                        support->corridors.push_back({from->second,to->second,2.1});
                }
                for(const auto& footprint:public_ground_reservations)
                    support->reserved_surfaces.push_back(graphics::parcel_ground::corners(footprint));
                for(const auto& footprint:additional_ground)
                    support->reserved_surfaces.push_back(graphics::parcel_ground::corners(footprint));
                for(const auto& polygon:public_ground_polygon_reservations)
                    support->reserved_surfaces.push_back(polygon);
                for(const auto& facility:visual_civic.facilities()) {
                    const auto [width,depth]=civic_facility_dimensions(facility.service, facility.archetype);
                    support->reserved_surfaces.push_back(graphics::parcel_ground::corners(
                        {facility.x,facility.z,width,depth,facility.rotation}));
                }
                for(const auto& station:rail_network.stations()) {
                    const auto site = rail::rail_station_site_layout(station,
                        rail_network.station_heading_radians(station.id));
                    for (const auto& footprint : site.protected_footprints())
                        support->reserved_surfaces.push_back(graphics::parcel_ground::corners(footprint));
                }
                for(const auto& depot:rail_network.depots())
                    support->reserved_surfaces.push_back(graphics::parcel_ground::corners(
                        rail_depot_site(depot.x,depot.z,depot.heading_radians).footprint));

                construction_ground_support = std::move(support);
                construction_support_revision = support_revision;
            }
            update->support = construction_ground_support;
            const auto layout_started = std::chrono::steady_clock::now();
            update->layout_identity=graphics::construction_layout_identity(*update->model,*update->support,
                update->terrain->render_content_hash());
            if(update->layout_identity) {
                update->layout_identity=mix(update->layout_identity,static_cast<unsigned>(update->base_layer));
                update->layout_identity=mix(update->layout_identity,std::bit_cast<std::uint32_t>(update->detail_density));
                update->layout_identity=mix(update->layout_identity,update->mid_cards);
                update->layout_identity=mix(update->layout_identity,growable_detail_focus.enabled);
                for(const double value:{growable_detail_focus.x,growable_detail_focus.z,growable_detail_focus.radius})
                    update->layout_identity=mix(update->layout_identity,std::bit_cast<std::uint64_t>(value));
            }
            const auto initial_footprint = graphics::metro_camera_ground_footprint(
                camera,window.width(),window.height(),camera.target_height);
            update->initial_partial = hidden_bootstrap && startup_loading_active && hachiyo_city_fixture &&
                !playable_city_capture && !wind_hdr_v1_explicit && initial_footprint.valid && update->wind_hdr &&
                update->wind_hdr->mesh.legacy_geometry.vertices.empty();
            if (update->initial_partial) {
                // The captured HDR owner is empty, so it is safe to establish
                // it before publishing any first-view building tiles.
                commit_wind_hdr(update->wind_hdr,"first-view-empty-owner");
                update->initial_bounds=initial_footprint.bounds;
                // Guard the fixed startup camera and buildings crossing tile boundaries.
                update->initial_bounds.minimum_x-=512.0; update->initial_bounds.minimum_y-=512.0;
                update->initial_bounds.maximum_x+=512.0; update->initial_bounds.maximum_y+=512.0;
                std::error_code detail_package_error;
                const bool initial_package_available = bake_initial_details || std::filesystem::is_regular_file(
                    initial_detail_path, detail_package_error);
                if (growable_detail_focus.enabled && update->layout_identity && initial_package_available &&
                    (bake_initial_details || initial_road_lod_in_range(camera.center_x, camera.center_y))) {
                    initial_details_required = true;
                    const auto tuning = graphics::visual_tuning_for_purpose(visual_tuning);
                    initial_detail_tiles = app::hachiyo_initial_detail_tiles(
                        camera, window.width(), window.height(), tuning);
                    for (std::size_t layer = 0; layer < initial_detail_tiles.size(); ++layer)
                        for (const auto tile : initial_detail_tiles[layer])
                            initial_detail_keys[layer].push_back(tile.key());
                    initial_details_ready = initial_detail_keys[0].empty() && initial_detail_keys[1].empty();
                    // The same body/lot pairs must cover both detail levels.
                    for (const auto& tiles : initial_detail_tiles)
                        for (const auto tile : tiles) {
                            const auto bounds = tile.bounds();
                            update->initial_bounds.minimum_x = std::min(update->initial_bounds.minimum_x, bounds.minimum_x);
                            update->initial_bounds.minimum_y = std::min(update->initial_bounds.minimum_y, bounds.minimum_y);
                            update->initial_bounds.maximum_x = std::max(update->initial_bounds.maximum_x, bounds.maximum_x);
                            update->initial_bounds.maximum_y = std::max(update->initial_bounds.maximum_y, bounds.maximum_y);
                        }
                }
            }
            update->paired_publication=update->initial_partial || (!bootstrap && !replace_landscape &&
                update->layout_identity!=0 && update->layout_identity==committed_construction_layout &&
                committed_construction_wind_empty && update->wind_hdr && update->wind_hdr->mesh.legacy_geometry.vertices.empty());
            const auto layout_finished = std::chrono::steady_clock::now();
            core::log_format(core::LogLevel::Info,
                "Construction publication policy: paired={} layout={} previous_layout={}",
                update->paired_publication,update->layout_identity,committed_construction_layout);
            const auto facility_tile = [&](std::size_t layer,std::uint64_t id,std::uint64_t key,
                const graphics::RoadRenderMesh& mesh) {
                auto& cache = construction_facility_tiles[layer-2];
                const auto found = cache.find(id);
                if (found != cache.end() && found->second->revision == key) {
                    update->facilities.emplace_back(construction_key(layer,id),found->second);
                    return;
                }
                auto tile = std::make_shared<graphics::BuildingBaseTile>();
                tile->revision = key;
                // Facility geometry is small and cached; it has its own GPU key
                // and cannot trigger a merged city allocation.
                tile->mesh = mesh;
                tile->bounds = graphics::mesh_vertex_bounds(mesh.vertices);
                tile->bounds.count = static_cast<std::uint32_t>(mesh.indices.size());
                bool smoke = false;
                tile->surface_tags = graphics::authored_surface_tags(mesh,graphics::industrial_smoke_marker,&smoke);
                if (smoke) tile->smoke_ranges = graphics::industrial_smoke_ranges(mesh.vertices,mesh.indices);
                cache[id] = tile;
                update->facilities.emplace_back(construction_key(layer,id),std::move(tile));
            };
            utility_mesh_cache.resize(utility_facility_placements.size());
            civic_mesh_cache.resize(visual_civic.facilities().size());
            const bool far_facility = far_facility_view();
            const auto facility_started = std::chrono::steady_clock::now();
            std::size_t utility_rebuilt = 0, civic_rebuilt = 0;
            std::size_t index = 0;
            for (const auto& facility : utility_facility_placements) {
                auto& cached = utility_mesh_cache[index]; const auto key = utility_keys[index++];
                if(wind_hdr_routed(facility))continue;
                if (!cached.valid || cached.revision != key) {
                    ++utility_rebuilt;
                    cached.mesh = graphics::build_utility_facility_mesh(facility.kind,facility.x,facility.z,
                        facility.rotation,&terrain_heightfield,false,true,authored_utility_model(facility.kind),utility_facility_rendering(facility));
                    cached.revision = key; cached.valid = true; cached.far_valid = false;
                }
                if (!far_facility) {
                    facility_tile(2,facility.id,key,cached.mesh);
                    continue;
                }
                if (!cached.far_valid) {
                    cached.far_mesh = graphics::remove_small_facility_parts(cached.mesh);
                    core::log_format(core::LogLevel::Info,
                        "Far facility: {} id {} triangles {} -> {}","utility",facility.id,
                        cached.mesh.indices.size()/3U,cached.far_mesh.indices.size()/3U);
                    cached.far_valid = true;
                }
                facility_tile(2,facility.id,key ^ far_facility_revision_flag,cached.far_mesh);
            }
            const auto utility_finished = std::chrono::steady_clock::now();
            {
                // A city load rebuilds every civic mesh at once (Hachiyo: 432
                // meshes, ~1.4 s on the main thread). The builders are pure
                // procedural geometry over const terrain sampling, so build
                // the stale ones in parallel; the loop below then reuses them.
                const auto facilities = visual_civic.facilities();
                std::vector<std::size_t> stale;
                for (std::size_t i = 0; i < facilities.size(); ++i)
                    if (!civic_mesh_cache[i].valid || civic_mesh_cache[i].revision != civic_keys[i]) stale.push_back(i);
                if (stale.size() >= 16U) {
                    const auto workers = std::clamp<std::size_t>(std::thread::hardware_concurrency(), 2U, 16U);
                    std::atomic<std::size_t> next{0U};
                    std::vector<std::future<void>> jobs;
                    jobs.reserve(workers);
                    for (std::size_t worker = 0; worker < workers; ++worker)
                        jobs.push_back(std::async(std::launch::async, [&] {
                            for (std::size_t item = next.fetch_add(1U); item < stale.size(); item = next.fetch_add(1U))
                                civic_mesh_cache[stale[item]].mesh =
                                    graphics::build_civic_facility_mesh(facilities[stale[item]], &terrain_heightfield);
                        }));
                    for (auto& job : jobs) job.get();
                    for (const auto i : stale) {
                        auto& cached = civic_mesh_cache[i];
                        cached.revision = civic_keys[i]; cached.valid = true; cached.far_valid = false;
                    }
                    civic_rebuilt += stale.size();
                }
            }
            index = 0;
            for (const auto& facility : visual_civic.facilities()) {
                auto& cached = civic_mesh_cache[index]; const auto key = civic_keys[index++];
                if (!cached.valid || cached.revision != key) {
                    ++civic_rebuilt;
                    cached.mesh = graphics::build_civic_facility_mesh(facility,&terrain_heightfield);
                    cached.revision = key; cached.valid = true; cached.far_valid = false;
                }
                if (!far_facility) {
                    facility_tile(3,facility.id,key,cached.mesh);
                    continue;
                }
                if (!cached.far_valid) {
                    cached.far_mesh = graphics::remove_small_facility_parts(cached.mesh);
                    core::log_format(core::LogLevel::Info,
                        "Far facility: {} id {} triangles {} -> {}","civic",facility.id,
                        cached.mesh.indices.size()/3U,cached.far_mesh.indices.size()/3U);
                    cached.far_valid = true;
                }
                facility_tile(3,facility.id,key ^ far_facility_revision_flag,cached.far_mesh);
            }
            const auto facility_finished = std::chrono::steady_clock::now();
            if (perf_ui_soak) core::log_format(core::LogLevel::Info,
                "Construction facility preparation: utility_ms={:.3f} civic_ms={:.3f} utility_rebuilt={} civic_rebuilt={} utility_total={} civic_total={}",
                std::chrono::duration<double, std::milli>(utility_finished - facility_started).count(),
                std::chrono::duration<double, std::milli>(facility_finished - utility_finished).count(),
                utility_rebuilt, civic_rebuilt, utility_facility_placements.size(), visual_civic.facilities().size());
            construction_update = std::move(update);
            const auto snapshot_finished = std::chrono::steady_clock::now();
            const auto elapsed_ms=[](auto a,auto b) {
                return std::chrono::duration<double,std::milli>(b-a).count();
            };
            core::log_format(core::LogLevel::Info,"Construction snapshot: revision={} ms={:.3f}",revision,
                elapsed_ms(started,snapshot_finished));
            core::log_format(core::LogLevel::Info,
                "Construction snapshot phases: landscape={:.3f} model={:.3f} support={:.3f} layout={:.3f} dispatch={:.3f} parcels={} buildings={}",
                elapsed_ms(model_finished,landscape_finished),elapsed_ms(model_started,model_finished),
                elapsed_ms(landscape_finished,layout_started),elapsed_ms(layout_started,layout_finished),
                elapsed_ms(layout_finished,snapshot_finished),parcel_buildings.parcels().size(),parcel_buildings.buildings().size());
        };
        const auto pump_construction_update_impl = [&] {
            if (!construction_update) return;
            auto& update = *construction_update;
            // The large per-frame loading budgets belong to the loading screen. When
            // the scene streams in behind gameplay (automated starts without a loading
            // window), keep frames short and let the load take longer instead.
            const bool loading_screen_budget = update.loading && startup_loading_active;
            // Edit commands can regenerate procedural pages while the initial
            // transaction streams. Keep the displayed snapshot paired with its
            // committed native groups until the full replacement is ready.
            if (update.initial_partial && update.prepared && building_upload_required)
                parcel_visual_pages = update.initial_fallbacks;
            const auto fail = [&](const std::string& reason) {
                if (!authored_building_revision_valid)
                    throw std::runtime_error("Initial construction scene preparation failed: " + reason);
                core::log_format(core::LogLevel::Error,
                    "Construction update rejected; retaining the previous complete scene: {}",reason);
                construction_failed_revision = update.revision;
                renderer.cancel_authored_building_tile_updates();
                construction_update.reset();
                construction_scene_ready = true;
                construction_recheck = true;
            };
            const auto clear_prepared_upload=[&] {
                update.decoded_upload.reset();update.prepared_upload.reset();
            };
            const auto needs_decode=[](const auto& tile) {
                return !tile->compressed_geometry.empty() || tile->vertex_count()>=1024U;
            };
            const auto dispatch_decode=[&](const auto& tile,bool prefetched) {
                auto promise=std::make_shared<std::promise<ConstructionDecode>>();
                update.decode_queue.push_back({tile,promise->get_future(),prefetched});
                ++update.decode_jobs;
                if(prefetched)++update.prefetch_dispatched;
                construction_decode_jobs.submit_named("construction tile decode",[tile,promise] {
                    try {
                        ConstructionDecode result;
                        const auto decode_started=std::chrono::steady_clock::now();
                        if (!tile->compressed_geometry.empty())
                            result.mesh=std::make_unique<graphics::RoadRenderMesh>(tile->decoded_geometry());
                        result.decode_ms=std::chrono::duration<double,std::milli>(
                            std::chrono::steady_clock::now()-decode_started).count();
                        const auto& source=result.mesh?*result.mesh:tile->mesh;
                        using Renderer = graphics::dx12::Dx12Renderer;
                        result.prepared=std::make_unique<Renderer::PreparedAuthoredBuildingTile>(
                            Renderer::prepare_authored_building_tile(source,tile->surface_tags));
                        promise->set_value(std::move(result));
                    } catch (...) { promise->set_exception(std::current_exception()); }
                });
            };
            const auto find_decode=[&](const auto& tile) {
                return std::find_if(update.decode_queue.begin(),update.decode_queue.end(),
                    [&](const auto& request) { return request.tile==tile; });
            };
            const auto prefetch_tile=[&](std::uint64_t key,const auto& tile) {
                if(!update.loading || !loading_prefetch_enabled || !tile ||
                    update.decode_queue.size()>=construction_decode_lookahead || !needs_decode(tile) ||
                    renderer.authored_building_tile_ready(key,tile->revision))return;
                if(update.decoded_upload_key==key &&
                    (update.decoded_upload || update.prepared_upload))return;
                if(find_decode(tile)==update.decode_queue.end())dispatch_decode(tile,true);
            };
            const auto stage_tile=[&](std::uint64_t key,const auto& tile, const auto& prefetch) {
                if(renderer.authored_building_tile_ready(key,tile->revision)) {
                    // Uploads revisit the ready prefix after body prestaging.
                    // Preserve another body's partially uploaded CPU packet.
                    if(update.decoded_upload_key==key)clear_prepared_upload();
                    else if(update.decoded_upload || update.prepared_upload)
                        ++update.prepared_preserved_ready_skips;
                    if(const auto pending=find_decode(tile);pending!=update.decode_queue.end()) {
                        update.decode_queue.erase(pending);
                        ++update.stale_decode_results;
                    }
                    prefetch();
                    return true;
                }
                if(update.decoded_upload_key!=key) {
                    clear_prepared_upload();update.decoded_upload_key=key;
                }
                if(needs_decode(tile) && !update.decoded_upload && !update.prepared_upload) {
                    if(find_decode(tile)==update.decode_queue.end())
                        dispatch_decode(tile,false);
                    prefetch();
                    const auto pending=find_decode(tile);
                    if(pending->future.wait_for(std::chrono::seconds{0})!=std::future_status::ready) {
                        const auto wait_started=std::chrono::steady_clock::now();
                        const auto wait=loading_screen_budget ? std::chrono::milliseconds(2) : std::chrono::milliseconds(0);
                        const bool ready=pending->future.wait_for(wait)==std::future_status::ready;
                        update.decode_wait_ms+=std::chrono::duration<double,std::milli>(
                            std::chrono::steady_clock::now()-wait_started).count();
                        if(!ready)return false;
                    }
                    auto decoded=pending->future.get();
                    update.decode_ms+=decoded.decode_ms;
                    update.prefetch_consumed+=pending->prefetched;
                    update.decoded_upload=std::move(decoded.mesh);
                    update.prepared_upload=std::move(decoded.prepared);
                    update.decode_queue.erase(pending);
                }
                prefetch();
                const auto& mesh=update.decoded_upload ? *update.decoded_upload : tile->mesh;
                if(!renderer.stage_authored_building_tile(key,tile->revision,mesh,
                    tile->bounds,tile->surface_tags,tile->smoke_ranges,
                    loading_screen_budget ? 32U*1024U*1024U : 8U*1024U*1024U,update.loading,
                    update.prepared_upload.get()))return false;
                clear_prepared_upload();return true;
            };
            if (!update.bodies) {
                auto result = construction_base_worker.poll();
                if (!result) {
                    if (update.loading) {
                        const auto started = std::chrono::steady_clock::now();
                        do {
                            if (!update.body_progress_tile)
                                update.body_progress_tile = construction_base_worker.poll_progress();
                            if (!update.body_progress_tile) break;
                            const auto key = construction_key(0,update.body_progress_tile->tile.key());
                            if (!stage_tile(key,update.body_progress_tile,[] {})) break;
                            update.body_progress_tile.reset();
                            ++update.body_progress_staged;
                        } while (std::chrono::steady_clock::now()-started < std::chrono::milliseconds(loading_screen_budget ? 32 : 3));
                    }
                    return;
                }
                if (!result->error.empty() || !result->scene) {
                    fail(result->error); return;
                }
                update.bodies = std::move(result->scene);
                if (initial_details_required && update.initial_partial) {
                    const auto fingerprint = update.bodies->package_fingerprint;
                    if (fingerprint) {
                        initial_detail_key = (update.layout_identity ^ fingerprint) * 1099511628211ULL;
                        if (!bake_initial_details && !initial_details_ready) {
                            auto read = std::make_shared<std::packaged_task<std::optional<InitialDetailResults>()>>(
                                [path = initial_detail_path, key = initial_detail_key, wanted = initial_detail_tiles] {
                                    return app::load_hachiyo_initial_details(path, key, wanted);
                                });
                            initial_detail_read = read->get_future();
                            construction_decode_jobs.submit_named("read Hachiyo first zoom building details", [read] { (*read)(); });
                        }
                    } else {
                        if (bake_initial_details)
                            throw std::runtime_error("Hachiyo initial details require a building asset fingerprint");
                        initial_details_required = false;
                    }
                    building_detail_worker.prepare_shared(update.model, growable_building_catalog,
                        runtime_paths.asset_root, update.terrain, update.tick, construction_epoch);
                }
                update.body_prestage_order = update.bodies->tiles;
                std::stable_sort(update.body_prestage_order.begin(),update.body_prestage_order.end(),
                    [&](const auto& a,const auto& b) {
                        return graphics::construction_tile_distance(a->tile.key(),update.focus_x,update.focus_z) <
                            graphics::construction_tile_distance(b->tile.key(),update.focus_x,update.focus_z);
                    });
                if (!zoom_preparation_optimization || update.loading || perf_ui_soak ||
                    update.bodies->revision != committed_base_scene_revision)
                    core::log_format(core::LogLevel::Info,"Construction bodies ready: tiles={} rebuilt={} package_hits={} ms={:.3f}",
                        update.bodies->tiles.size(),update.bodies->rebuilt_tiles,update.bodies->package_tiles,update.bodies->build_ms);
            }
            if (!update.lots_requested) {
                if (!update.fallback_prep_future) {
                    auto model_copy = update.model;
                    auto terrain_copy = update.terrain;
                    auto rendered_ids = update.bodies->metrics.rendered_building_ids;
                    const auto tick = update.tick;
                    const auto grounding = fallback_grounding;
                    const auto& assets = building_projection.assets();
                    auto promise = std::make_shared<std::promise<ConstructionFallbackPrep>>();
                    update.fallback_prep_future = promise->get_future();
                    construction_decode_jobs.submit_named("construction fallback prep",
                        [model_copy = std::move(model_copy), terrain_copy = std::move(terrain_copy),
                         rendered_ids = std::move(rendered_ids), tick, grounding, &assets, promise]() mutable {
                            try {
                                ConstructionFallbackPrep prep;
                                prep.fallbacks = graphics::project_parcel_buildings(*model_copy,
                                    assets, tick, nullptr, terrain_copy.get(), &rendered_ids, grounding);
                                std::unordered_map<building::BuildingId, const building::ParcelRecord*> fallback_parcels;
                                fallback_parcels.reserve(model_copy->buildings().size());
                                for (const auto& b : model_copy->buildings())
                                    fallback_parcels.emplace(b.id, model_copy->find(b.parcel));
                                for (const auto& page : prep.fallbacks) {
                                    for (const auto& instance : page.instances) {
                                        const auto found = fallback_parcels.find(instance.stable_id);
                                        const auto* parcel = found != fallback_parcels.end() ? found->second : nullptr;
                                        const auto* asset = assets.find(instance.asset_id);
                                        if (!parcel || !asset) continue;
                                        auto occupancy = parcel->footprint;
                                        occupancy.width = static_cast<double>(asset->footprint_width * instance.scale);
                                        occupancy.depth = static_cast<double>(asset->footprint_depth * instance.scale);
                                        prep.lot_fallbacks.push_back({instance.stable_id, occupancy});
                                    }
                                }
                                promise->set_value(std::move(prep));
                            } catch (...) { promise->set_exception(std::current_exception()); }
                        });
                }
                if (update.fallback_prep_future->wait_for(std::chrono::seconds{0}) != std::future_status::ready)
                    return;
                auto prep = update.fallback_prep_future->get();
                update.fallback_prep_future.reset();
                update.fallbacks = std::move(prep.fallbacks);
                graphics::ParcelDressingOptions options;
                options.focus = growable_detail_focus;
                options.detail_density = update.detail_density;
                options.mid_cards = update.mid_cards;
                options.authored_surface_override = keyart_world;
                options.surface_only_far = (playable_city_blueprint && playable_city_blueprint->config.enable_megaregion) || update.model->buildings().size()>=8192U;
                options.far_coarse_ground = far_lot_view();
                construction_lot_worker.request_shared(update.model,growable_building_catalog,*update.terrain,
                    update.bodies->metrics.rendered_building_ids,prep.lot_fallbacks,update.support,options,construction_epoch,update.terrain);
                update.lots_requested = true;
            }
            if (!update.lots) {
                auto result = construction_lot_worker.poll();
                if (!result) {
                    // A spatial transaction waits for its matching ground
                    // scene before allocating any replacements on the GPU.
                    if(update.paired_publication)return;
                    // Upload immutable body tiles while the lot worker runs.
                    // Nothing publishes until the full transaction commits.
                    const auto started=std::chrono::steady_clock::now();
                    while(update.body_prestage_cursor<update.body_prestage_order.size()) {
                        const auto& tile=update.body_prestage_order[update.body_prestage_cursor];
                        const auto key=construction_key(0,tile->tile.key());
                        if(!stage_tile(key,tile,[&] {
                            const auto end=std::min(update.body_prestage_order.size(),
                                update.body_prestage_cursor+1U+construction_decode_lookahead);
                            for(auto i=update.body_prestage_cursor+1U;i<end;++i) {
                                const auto& next=update.body_prestage_order[i];
                                prefetch_tile(construction_key(0,next->tile.key()),next);
                            }
                        }))break;
                        ++update.body_prestage_cursor;
                        if(std::chrono::steady_clock::now()-started>
                            std::chrono::milliseconds(loading_screen_budget ? 32 : 2))break;
                    }
                    return;
                }
                if (!result->error.empty() || !result->scene) {
                    fail(result->error); return;
                }
                update.lots = std::move(result->scene);
                // View changes can request the same resident bodies and lots.
                // Their combined revisions identify all tile keys and data;
                // the source proof also covers facilities and terrain.
                if (zoom_preparation_optimization && !update.loading && !update.replace_landscape &&
                    authored_building_revision_valid && update.body_proof.valid &&
                    committed_body_source == update.body_proof.source &&
                    committed_base_scene_revision == update.bodies->revision &&
                    committed_lot_scene_revision == update.lots->revision &&
                    !pending_native_body_proof && !pending_tile_wind_hdr &&
                    (!update.wind_hdr || (committed_wind_hdr_source_revision &&
                        *committed_wind_hdr_source_revision == update.wind_hdr->source_revision))) {
                    authored_building_revision = update.revision;
                    construction_update.reset();
                    construction_recheck = true; // An actual edit may have arrived while the workers ran.
                    return;
                }
                core::log_format(core::LogLevel::Info,"Construction lots ready: tiles={} rebuilt={} ms={:.3f}",
                    update.lots->tiles.size(),update.lots->rebuilt_tiles,update.lots->build_ms);
                const auto& lot_metrics = update.lots->metrics;
                core::log_format(core::LogLevel::Info,
                    "Construction lot surfaces: gravel={} driveways={} forecourts={} yards={} budget_rejected={}",
                    lot_metrics.family_counts[static_cast<std::size_t>(graphics::ParcelLifePropFamily::ResidentialGravel)],
                    lot_metrics.family_counts[static_cast<std::size_t>(graphics::ParcelLifePropFamily::ResidentialDriveway)],
                    lot_metrics.family_counts[static_cast<std::size_t>(graphics::ParcelLifePropFamily::PavedForecourt)],
                    lot_metrics.family_counts[static_cast<std::size_t>(graphics::ParcelLifePropFamily::IndustrialYard)],
                    lot_metrics.budget_rejected);
            }
            if (!update.prepared) {
                if (!update.update_prep_future) {
                    const auto log_storage = [&](const char* layer, const auto& tiles) {
                        std::uint64_t before=0,after=0,raw=0,tags=0,packed=0,vertices=0,indices=0;
                        for(const auto& tile:tiles) {
                            before+=tile->source_geometry_capacity_bytes ? tile->source_geometry_capacity_bytes : tile->cpu_geometry_bytes();
                            after+=tile->cpu_geometry_bytes();tags+=tile->surface_tags.capacity();
                            vertices+=tile->vertex_count();indices+=tile->index_count();
                            raw+=tile->vertex_count()*sizeof(graphics::RoadRenderVertex)+tile->index_count()*sizeof(std::uint32_t);
                            packed+=!tile->compressed_geometry.empty();
                        }
                        core::log_format(core::LogLevel::Info,
                            "MemoryStorage layer={} tiles={} compressed_tiles={} vertices={} indices={} geometry_raw_bytes={} cpu_geometry_before={} cpu_geometry_after={} surface_tag_bytes={}",
                            layer,tiles.size(),packed,vertices,indices,raw,before,after,tags);
                    };
                    log_storage("body",update.bodies->tiles);
                    log_storage("lot",update.lots->tiles);
                    std::vector<std::uint64_t> body_keys;
                    body_keys.reserve(update.bodies->tiles.size());
                    for (const auto& tile : update.bodies->tiles)
                        body_keys.push_back(construction_key(0, tile->tile.key()));
                    std::vector<std::uint64_t> lot_keys;
                    lot_keys.reserve(update.lots->tiles.size());
                    for (const auto& tile : update.lots->tiles)
                        lot_keys.push_back(construction_key(1, tile->tile.key()));
                    auto bodies_copy = update.bodies;
                    auto lots_copy = update.lots;
                    auto facilities_copy = update.facilities;
                    auto committed_body_content_copy = committed_body_content;
                    std::array<std::unordered_map<std::uint64_t, std::uint64_t>, 2> keys_copy{
                        construction_keys[0], construction_keys[1]};
                    auto committed_keys_copy = committed_construction_keys;
                    const bool paired_publication = update.paired_publication;
                    const bool initial_partial = update.initial_partial;
                    const auto initial_bounds = update.initial_bounds;
                    const double focus_x = update.focus_x;
                    const double focus_z = update.focus_z;
                    auto model_copy = update.model;
                    auto terrain_copy = update.terrain;
                    const auto tick = update.tick;
                    const auto grounding = fallback_grounding;
                    const auto& assets = building_projection.assets();
                    auto promise = std::make_shared<std::promise<ConstructionUpdatePrep>>();
                    update.update_prep_future = promise->get_future();
                    construction_decode_jobs.submit_named("construction update prep",
                        [bodies_copy = std::move(bodies_copy), lots_copy = std::move(lots_copy),
                         facilities_copy = std::move(facilities_copy), body_keys = std::move(body_keys),
                         lot_keys = std::move(lot_keys),
                         committed_body_content_copy = std::move(committed_body_content_copy),
                         keys_copy = std::move(keys_copy),
                         committed_keys_copy = std::move(committed_keys_copy),
                         paired_publication, initial_partial, initial_bounds, focus_x, focus_z,
                         model_copy = std::move(model_copy), terrain_copy = std::move(terrain_copy),
                         tick, grounding, &assets, promise]() mutable {
                            try {
                                ConstructionUpdatePrep prep;
                                std::unordered_set<std::uint64_t> next_body_keys;
                                next_body_keys.reserve(body_keys.size());
                                for (std::size_t i = 0; i < bodies_copy->tiles.size(); ++i) {
                                    const auto& tile = bodies_copy->tiles[i];
                                    const auto key = body_keys[i];
                                    next_body_keys.insert(key);
                                    const auto committed_content = committed_body_content_copy.find(key);
                                    if (committed_content == committed_body_content_copy.end() ||
                                        committed_content->second != tile->content_revision) {
                                        prep.replaced_detail_tiles.push_back(tile->tile.key());
                                        prep.replaced_detail_keys.emplace(key, tile->tile.key());
                                    }
                                    prep.uploads.emplace_back(key, tile);
                                }
                                for (const auto& entry : keys_copy[0])
                                    if (committed_body_content_copy.contains(entry.second) && !next_body_keys.contains(entry.second)) {
                                        prep.replaced_detail_tiles.push_back(entry.first);
                                        prep.replaced_detail_keys.emplace(entry.second, entry.first);
                                    }
                                for (std::size_t i = 0; i < lots_copy->tiles.size(); ++i)
                                    prep.uploads.emplace_back(lot_keys[i], lots_copy->tiles[i]);
                                prep.facilities_complete=std::all_of(facilities_copy.begin(),facilities_copy.end(),[](const auto& entry){
                                    const auto& tile=*entry.second;const auto& mesh=tile.mesh;
                                    return !mesh.vertices.empty() && !mesh.indices.empty() && mesh.indices.size()%3U==0U &&
                                        tile.surface_tags.size()==mesh.vertices.size() &&
                                        std::all_of(mesh.indices.begin(),mesh.indices.end(),[&](auto index){return index<mesh.vertices.size();}) &&
                                        std::all_of(mesh.vertices.begin(),mesh.vertices.end(),[](const auto& vertex){return
                                            std::isfinite(vertex.position[0])&&std::isfinite(vertex.position[1])&&std::isfinite(vertex.position[2]);});
                                });
                                prep.uploads.insert(prep.uploads.end(), facilities_copy.begin(), facilities_copy.end());
                                std::unordered_set<std::uint64_t> next_keys;
                                next_keys.reserve(prep.uploads.size());
                                for (const auto& item : prep.uploads) next_keys.insert(item.first);
                                for (const auto& entry : committed_keys_copy) {
                                    if (next_keys.contains(entry.first)) continue;
                                    auto empty = std::make_shared<graphics::BuildingBaseTile>();
                                    empty->revision = entry.second ^ 1ULL;
                                    prep.uploads.emplace_back(entry.first, std::move(empty));
                                }
                                if (paired_publication) {
                                    std::unordered_map<std::uint64_t, std::uint64_t> spatial_groups;
                                    for (std::size_t layer = 0; layer < 2U; ++layer)
                                        for (const auto& entry : keys_copy[layer])
                                            spatial_groups.emplace(entry.second, entry.first);
                                    std::unordered_set<std::uint64_t> initial_groups;
                                    if (initial_partial) {
                                        for (const auto& item : prep.uploads) {
                                            const auto group = spatial_groups.find(item.first);
                                            if (group == spatial_groups.end() || !item.second->index_count()) continue;
                                            const auto& bounds = item.second->bounds;
                                            if (bounds.maximum[0] >= initial_bounds.minimum_x &&
                                                bounds.minimum[0] <= initial_bounds.maximum_x &&
                                                bounds.maximum[2] >= initial_bounds.minimum_y &&
                                                bounds.minimum[2] <= initial_bounds.maximum_y)
                                                initial_groups.insert(group->second);
                                        }
                                    }
                                    prep.group_ends = graphics::construction_spatial_groups(
                                        prep.uploads, spatial_groups, focus_x, focus_z, true,
                                        initial_partial ? &initial_groups : nullptr);
                                    if (initial_partial) {
                                        for (const auto& item : prep.uploads) {
                                            const auto group = spatial_groups.find(item.first);
                                            if (group != spatial_groups.end() && !initial_groups.contains(group->second)) break;
                                            ++prep.initial_upload_end;
                                        }
                                        const std::vector<building::BuildingId> none_published;
                                        prep.initial_fallbacks = graphics::project_parcel_buildings(*model_copy,
                                            assets, tick, nullptr, terrain_copy.get(),
                                            &none_published, grounding);
                                        std::unordered_set<building::BuildingId> initial_native_ids;
                                        for (const auto& tile : bodies_copy->tiles)
                                            if (initial_groups.contains(tile->tile.key()))
                                                initial_native_ids.insert(tile->metrics.rendered_building_ids.begin(),
                                                    tile->metrics.rendered_building_ids.end());
                                        for (auto& page : prep.initial_fallbacks)
                                            std::erase_if(page.instances, [&](const auto& instance) {
                                                return initial_native_ids.contains(instance.stable_id);
                                            });
                                        prep.has_initial_fallbacks = true;
                                    }
                                }
                                prep.desired.reserve(prep.uploads.size());
                                for (const auto& item : prep.uploads)
                                    prep.desired.emplace_back(item.first, item.second->revision);
                                promise->set_value(std::move(prep));
                            } catch (...) { promise->set_exception(std::current_exception()); }
                        });
                }
                if (update.update_prep_future->wait_for(std::chrono::seconds{0}) != std::future_status::ready)
                    return;
                auto prep = update.update_prep_future->get();
                update.update_prep_future.reset();
                update.uploads = std::move(prep.uploads);
                update.replaced_detail_tiles = std::move(prep.replaced_detail_tiles);
                update.replaced_detail_keys = std::move(prep.replaced_detail_keys);
                update.group_ends = std::move(prep.group_ends);
                update.initial_upload_end = prep.initial_upload_end;
                update.desired = std::move(prep.desired);
                update.facilities_complete = prep.facilities_complete;
                if (prep.has_initial_fallbacks) {
                    parcel_visual_pages = std::move(prep.initial_fallbacks);
                    update.initial_fallbacks = parcel_visual_pages;
                    parcel_projection_cache_valid = false;
                    building_upload_required = true;
                }
                update.prepared = true;
            }
            const auto stage_started = std::chrono::steady_clock::now();
            // Yield the loading upload budget once the initial body/lot pairs have committed.
            if (update.initial_partial && construction_first_view_ready &&
                initial_details_required && startup_loading_active) return;
            while (update.upload_cursor < update.uploads.size()) {
                const auto& [key,tile] = update.uploads[update.upload_cursor];
                if(!stage_tile(key,tile,[&] {
                    const auto end=std::min(update.uploads.size(),update.upload_cursor+1U+construction_decode_lookahead);
                    for(auto i=update.upload_cursor+1U;i<end;++i)
                        prefetch_tile(update.uploads[i].first,update.uploads[i].second);
                }))break;
                ++update.upload_cursor;
                if(update.paired_publication && update.group_cursor<update.group_ends.size() &&
                    update.upload_cursor==update.group_ends[update.group_cursor] &&
                    (!update.initial_partial || update.upload_cursor<=update.initial_upload_end)) {
                    const auto begin=update.group_cursor==0U ? 0U : update.group_ends[update.group_cursor-1U];
                    const auto group=std::span(update.desired).subspan(begin,update.upload_cursor-begin);
                    if(!renderer.commit_authored_building_tiles(group))
                        throw std::runtime_error("complete construction body/ground pair failed to commit");
                    ++update.group_cursor;
                    std::vector<std::uint64_t> replaced_group_details;
                    for(std::size_t i=begin;i<update.upload_cursor;++i) {
                        const auto& [group_key,group_tile]=update.uploads[i];
                        if(group_tile->index_count())committed_construction_keys[group_key]=group_tile->revision;
                        else committed_construction_keys.erase(group_key);
                        if(group_tile->content_revision)committed_body_content[group_key]=group_tile->content_revision;
                        else committed_body_content.erase(group_key);
                        if (const auto detail=update.replaced_detail_keys.find(group_key);
                            detail!=update.replaced_detail_keys.end())
                            replaced_group_details.push_back(detail->second);
                    }
                    // Preserve old details only while their old body is still
                    // visible. Paired spatial commits can precede the full city.
                    renderer.discard_building_details(replaced_group_details);
                }
                if (update.initial_partial && !construction_first_view_ready && initial_details_required &&
                    update.upload_cursor >= update.initial_upload_end) break;
                if (std::chrono::steady_clock::now()-stage_started >
                    std::chrono::duration<double,std::milli>(graphics::construction_upload_slice_ms(
                        renderer.frame_metrics().wait_for_frame_ms,update.loading))) break;
            }
            if (update.initial_partial && !construction_first_view_ready &&
                update.upload_cursor>=update.initial_upload_end) {
                renderer.set_authored_building_tiles_visible(true);
                construction_first_view_bounds=update.initial_bounds;
                construction_first_view_ready=true;
                if (initial_details_required)
                    renderer.publish_building_detail_body(construction_epoch);
                core::log_format(core::LogLevel::Info,
                    "Construction first view committed: tiles={} total={}",
                    update.initial_upload_end,update.uploads.size());
                if (initial_details_required && startup_loading_active) return;
            }
            if (update.upload_cursor != update.uploads.size() ||
                !renderer.commit_authored_building_tiles(update.desired)) return;
            renderer.set_authored_building_tiles_visible(true);
            const auto& body_metrics=update.bodies->metrics;
            const bool native_complete=!update.bodies->tiles.empty() && body_metrics.authored_buildings>0U &&
                body_metrics.missing_revisions==0U && body_metrics.no_candidate==0U && body_metrics.skipped_limits==0U &&
                body_metrics.skipped_steep_terrain==0U &&
                body_metrics.rendered_building_ids.size()==body_metrics.authored_buildings;
            const bool facilities_complete=update.facilities_complete;
            pending_native_body_proof=update.body_proof;
            pending_native_body_complete=native_complete&&facilities_complete;
            pending_native_body_wind_hdr=update.wind_hdr;
            // Keep overview ownership until pages, landscape and matching HDR owner have all committed.
            renderer.publish_authored_body_scene(update.body_proof,false);
            // Bootstrap/replaced landscape can still contain old merged wind.
            // Defer its HDR switch to that actual upload boundary too.
            if(!wind_hdr_v1_explicit) {
                if(update.replace_landscape || pending_tile_wind_hdr)
                    pending_tile_wind_hdr=update.wind_hdr;
                else commit_wind_hdr(update.wind_hdr,"tile-commit");
            }
            if (update.replace_landscape) {
                authored_building_mesh = cached_landscape_mesh;
                authored_building_upload_required = true;
            }
            committed_construction_keys.clear();
            committed_body_content.clear();
            committed_construction_layout=update.layout_identity;
            committed_construction_wind_empty=update.wind_hdr && update.wind_hdr->mesh.legacy_geometry.vertices.empty();
            const bool overview_bodies_changed = !zoom_preparation_optimization ||
                committed_body_source != update.body_proof.source || !committed_base_scene ||
                committed_base_scene->static_revision != update.bodies->static_revision;
            committed_base_scene_revision = update.bodies->revision;
            committed_lot_scene_revision = update.lots->revision;
            committed_body_source = update.body_proof.source;
            if (zoom_preparation_optimization) {
                auto retired_base = std::exchange(committed_base_scene, update.bodies);
                if (retired_base) construction_decode_jobs.submit_named("retire construction base snapshot",
                    [retired = std::move(retired_base)] {});
            }
            for (const auto& [key,tile] : update.uploads)
                if (tile->index_count()) committed_construction_keys.emplace(key,tile->revision);
            for (const auto& tile : update.bodies->tiles)
                committed_body_content.emplace(construction_key(0,tile->tile.key()),tile->content_revision);
            authored_building_metrics = update.bodies->metrics;
            {
                static std::array<std::uint64_t,3> previous{~0ULL,~0ULL,~0ULL};
                const std::array<std::uint64_t,3> current{authored_building_metrics.unbound,authored_building_metrics.skipped_limits,authored_building_metrics.no_candidate};
                if (current!=previous) { core::log_format(core::LogLevel::Info,"Growable fallback: unbound={} budget={} no_candidate={}",current[0],current[1],current[2]); previous=current; }
            }
            parcel_life_dressing_metrics = update.lots->metrics;
            if (!zoom_preparation_optimization || !selection_parcel_scene ||
                selection_parcel_scene->revision != update.lots->revision) {
                parcel_vehicle_pick_index.clear();parcel_person_pick_index.clear();parcel_tree_pick_index.clear();
                selection_parcel_scene=update.lots;
                for(const auto& batch:selection_parcel_scene->individuals) if(batch) {
                    parcel_vehicle_pick_index.add(&batch->mesh,batch->vehicles);
                    parcel_person_pick_index.add(&batch->mesh,batch->people);
                    parcel_tree_pick_index.add(&batch->mesh,batch->trees);
                }
                ++static_individual_revision;
            }
            parcel_visual_pages = std::move(update.fallbacks);
            parcel_projection_cache_valid = false; building_upload_required = true;
            authored_building_revision = update.revision; authored_building_revision_valid = true;
            // Every published scaffold stage has physical bounds. Keep the far
            // representation on the same committed model/tick as the near mesh.
            const bool static_changed = construction_static_revision != update.static_revision;
            if (overview_bodies_changed) ++metro_structure_generation;
            construction_static_revision = update.static_revision;
            construction_scene_ready = true;
            if (update.initial_partial && initial_details_required)
                update.replaced_detail_tiles.clear(); // Same immutable scene as the early details.
            if (static_changed || !update.replaced_detail_tiles.empty()) {
                // Old ornaments belong to the replaced body. Keep unrelated
                // details, but never leave a demolished roof floating in space.
                renderer.discard_building_details(update.replaced_detail_tiles);
                // Removed/replaced tiles invalidate both LODs; unrelated tiles
                // already match the still-published content and stay resident.
                pending_building_detail.reset();
                failed_building_detail_tiles.clear();
                building_detail_worker.prepare_shared(update.model,growable_building_catalog,
                    runtime_paths.asset_root,update.terrain,update.tick,construction_epoch);
            }
            overview_published_buildings = std::move(update.model);
            overview_published_terrain = update.terrain;
            overview_published_tick = update.tick;
            core::log_format(core::LogLevel::Info,
                "Construction committed: revision={} bodies_rebuilt={} bodies_reused={} lots_rebuilt={} lots_reused={} body_ms={:.3f} lot_ms={:.3f} latency_ms={:.3f} resident_bytes={}",
                update.revision,update.bodies->rebuilt_tiles,update.bodies->reused_tiles,
                update.lots->rebuilt_tiles,update.lots->reused_tiles,update.bodies->build_ms,update.lots->build_ms,
                std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-update.started).count(),
                renderer.authored_tile_metrics().resident_bytes);
            // The detailed memory/profile lines serve the loading screen; per
            // camera-driven commit they cost ~4 ms of formatting and file I/O.
            if (update.loading) {
            const auto& memory=renderer.frame_metrics();
            core::log_format(core::LogLevel::Info,
                "Construction publication complete: paired={} groups={}",update.paired_publication,update.group_cursor);
            core::log_format(core::LogLevel::Info,
                "MemoryGPU default_live={} default_retired={} default_pooled={} upload_pending={} upload_in_flight={} upload_pooled={} tile_resident={} tile_staging={}",
                memory.live_default_bytes,memory.retired_default_bytes,memory.pooled_default_bytes,
                memory.pending_upload_bytes,memory.in_flight_upload_bytes,memory.pooled_upload_bytes,
                renderer.authored_tile_metrics().resident_bytes,renderer.authored_tile_metrics().staging_bytes);
            for(const auto* layer:{"body","lot"}) {
                const bool body=std::string_view(layer)=="body";
                core::log_format(core::LogLevel::Info,
                    "StartupProfile layer={} geometry_ms={:.3f} tags_ms={:.3f} compression_ms={:.3f} probe_ms={:.3f} encode_ms={:.3f} hash_ms={:.3f}",
                    layer,body?update.bodies->geometry_ms:update.lots->geometry_ms,
                    body?update.bodies->tags_ms:update.lots->tags_ms,
                    body?update.bodies->compression_ms:update.lots->compression_ms,
                    body?update.bodies->compression_probe_ms:update.lots->compression_probe_ms,
                    body?update.bodies->compression_encode_ms:update.lots->compression_encode_ms,
                    body?update.bodies->compression_hash_ms:update.lots->compression_hash_ms);
            }
            core::log_format(core::LogLevel::Info,
                "CpuExecution serial={} body_geometry_cpu_ms={:.3f} body_compression_cpu_ms={:.3f} body_worker_cpu_ms={:.3f} body_compression_wait_ms={:.3f} lot_geometry_cpu_ms={:.3f} lot_compression_cpu_ms={:.3f} lot_worker_cpu_ms={:.3f} body_content={} lot_content={}",
                perf_cpu_serial,update.bodies->geometry_cpu_ms,update.bodies->compression_cpu_ms,update.bodies->worker_cpu_ms,
                update.bodies->compression_wait_ms,update.lots->geometry_cpu_ms,update.lots->compression_cpu_ms,
                update.lots->worker_cpu_ms,update.bodies->content_hash,update.lots->content_hash);
            const auto& dictionary=renderer.authored_tile_metrics();
            core::log_format(core::LogLevel::Info,
                "StartupProfile upload decode_ms={:.3f} stage_cpu_ms={:.3f} dictionary_ms={:.3f} classification_ms={:.3f} allocation_ms={:.3f} queue_ms={:.3f} transferred={}",
                update.decode_ms,dictionary.stage_cpu_ms,dictionary.dictionary_build_ms,dictionary.classification_ms,
                dictionary.allocation_ms,dictionary.queue_ms,dictionary.transferred);
            core::log_format(core::LogLevel::Info,
                "StartupProfile loading_prefetch enabled={} jobs={} dispatched={} consumed={} stale={} ready_prefix_preserved={} demand_wait_ms={:.3f}",
                update.loading && loading_prefetch_enabled,update.decode_jobs,update.prefetch_dispatched,
                update.prefetch_consumed,update.stale_decode_results,update.prepared_preserved_ready_skips,
                update.decode_wait_ms);
            core::log_format(core::LogLevel::Info,"MemoryUpload initial_load={} body_tiles_prestaged={} body_progress_staged={}",
                update.loading,update.body_prestage_cursor,update.body_progress_staged);
            core::log_format(core::LogLevel::Info,
                "MemoryDictionary tiles={} vertex_source_bytes={} vertex_stored_bytes={} build_ms={:.3f} local_video_usage={}",
                dictionary.dictionary_tiles,dictionary.dictionary_source_bytes,dictionary.dictionary_stored_bytes,
                dictionary.dictionary_build_ms,renderer.local_video_memory_usage());
            core::log_format(core::LogLevel::Info,
                "MemoryCompaction source_vertices={} stored_vertices={} source_index_bytes={} stored_index_bytes={}",
                dictionary.compact_source_vertices,dictionary.compact_stored_vertices,
                dictionary.compact_source_indices_bytes,dictionary.compact_stored_indices_bytes);
            }
            construction_update.reset();
            construction_recheck = true;
        };
        const auto pump_construction_update = [&] {
            const auto pump_started = std::chrono::steady_clock::now();
            static const bool diag_pump = GetEnvironmentVariableW(L"METROPLEX_DIAG_PUMP", nullptr, 0) != 0;
            const int stage_before = !construction_update ? -1 : !construction_update->bodies ? 0 :
                !construction_update->lots ? 1 : !construction_update->prepared ? 2 : 3;
            pump_construction_update_impl();
            if (diag_pump && !construction_update && stage_before >= 0) {
                const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - pump_started).count();
                if (ms > 4.0) core::log_format(core::LogLevel::Info,
                    "ConstructionPumpSlow ms={:.2f} finished_from_stage={}", ms, stage_before);
            }
            if (diag_pump && construction_update) {
                const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - pump_started).count();
                if (ms > 4.0) core::log_format(core::LogLevel::Info,
                    "ConstructionPumpSlow ms={:.2f} loading={} bodies={} lots={} decodeq={} decode_wait_ms={:.2f} prestage={}/{} body_staged={} decoded_upload={} prepared_upload={}",
                    ms, construction_update->loading, static_cast<bool>(construction_update->bodies), static_cast<bool>(construction_update->lots),
                    construction_update->decode_queue.size(), construction_update->decode_wait_ms,
                    construction_update->body_prestage_cursor, construction_update->body_prestage_order.size(),
                    construction_update->body_progress_staged, static_cast<bool>(construction_update->decoded_upload), static_cast<bool>(construction_update->prepared_upload));
            }
        };
        const auto rebuild_authored_buildings = [&] {
            core::HitchScope hitch_scope_1("building-render-refresh", "buildings", parcel_buildings.buildings().size());
            {
                core::HitchScope hitch("building-refresh-wind", "buildings", parcel_buildings.buildings().size());
                sync_wind_hdr();
            }
            if (catalog_visual_capture || japan_night_showcase || pv_city_showcase) return true;
            // The committed tiles remain a complete scene while a replacement
            // is prepared. A changed body request already invalidates ownership
            // by source/request identity; optional-lot updates must not hide
            // unchanged buildings for the duration of the worker/upload.
            if (construction_update) return true;
            // Derive the profile from the loaded world too, not just its
            // launch preset. Loading a saved metropolis must not lose bodies.
            // Small towns also need bounded foreground mesh work. Near-detail
            // tiles retain the same geometry, generated on the existing worker.
            growable_detail_focus.enabled =
                (!perf_legacy_building_updates && !playable_city_capture) ||
                parcel_buildings.buildings().size() >= 128U;
            if (growable_detail_focus.enabled && playable_city_capture) {
                // Capture disables the asynchronous detail tiles so the image
                // is deterministic. Put the synchronous full-detail island at
                // the already-finalized camera target instead of the fixture's
                // nominal centre; edge/residential/street cameras must not
                // photograph the compact distant facade representation.
                growable_detail_focus.x = camera.center_x;
                growable_detail_focus.z = camera.center_y;
            }
            const bool stream_lot_ornaments=parcel_buildings.buildings().size()>=128U && !playable_city_capture;
            if (stream_lot_ornaments) {
                growable_detail_focus.x=std::floor(camera.center_x/128.)*128.+64.;
                growable_detail_focus.z=std::floor(camera.center_y/128.)*128.+64.;
            }
            graphics::GrowableBuildingRevisions building_revisions;
            {
                core::HitchScope hitch("building-refresh-revisions", "buildings", parcel_buildings.buildings().size());
                if (growable_detail_focus.enabled) {
                    building_revisions.body = graphics::growable_building_body_revision(
                        parcel_buildings, &terrain_heightfield, utility_tick, &growable_revision_cache);
                    building_revisions.scene = building_revisions.body;
                } else building_revisions = graphics::growable_building_revisions(
                    parcel_buildings, &terrain_heightfield, utility_tick, &growable_revision_cache);
            }
            const bool stream_details = growable_detail_focus.enabled && !playable_city_capture;
            auto revision = building_revisions.scene;
            // Megacity parked cars/planters are stable scenery, not individual
            // commuters. Occupancy-only changes must not copy/upload a 600MB
            // city every second. Real traffic, citizens, economy and services
            // continue updating independently. Construction, demolition,
            // terrain and facilities still invalidate. Camera focus NEVER does.
            if (growable_detail_focus.enabled)
                revision = building_revisions.body;
            const auto mix_revision = [](std::uint64_t hash, std::uint64_t value) {
                return hash ^ (value + 0x9E3779B97F4A7C15ULL +
                    (hash << 6U) + (hash >> 2U));
            };
            // Only optional lot ornaments follow camera tiles; all bodies and
            // paved ground stay authoritative and resident. Tile caches reuse
            // every lot whose near/far classification did not change.
            if (stream_lot_ornaments) {
                revision=mix_revision(revision,std::bit_cast<std::uint64_t>(growable_detail_focus.x));
                revision=mix_revision(revision,std::bit_cast<std::uint64_t>(growable_detail_focus.z));
            }
            // Other callers also recheck after commits and simulation changes.
            // Keep empty body scenes independent of the view on every path;
            // facility, landscape and terrain revisions still apply below.
            if (!perf_legacy_building_updates && !playable_city_capture && !parcel_buildings.buildings().empty())
                revision=mix_revision(revision,construction_base_view_key);
            revision = mix_revision(revision, road_source.topology_version());
            revision = mix_revision(revision, construction_parcel_layout_revision);
            revision = mix_revision(revision, std::bit_cast<std::uint32_t>(active_detail_density));
            revision = mix_revision(revision, std::bit_cast<std::uint64_t>(active_body_focus_radius));
            revision = mix_revision(revision, static_cast<std::uint64_t>(active_base_layer));
            revision = mix_revision(revision, graphics::city_detail_tuning_revision());
            // Far facility / lot tiles follow the camera height, so crossing the
            // overview threshold must request a construction update by itself.
            if (far_facility_experiment || far_lot_experiment)
                revision = mix_revision(revision, (far_facility_view() ? 1ULL : 0ULL) | (far_lot_view() ? 2ULL : 0ULL));
            // Landscape can change outside every building footprint. Include
            // its inputs before the early-out, including same-version save loads.
            const auto terrain_content_revision = [&] {
                core::HitchScope hitch("building-refresh-terrain-hash", "buildings", parcel_buildings.buildings().size());
                return terrain_heightfield.render_content_hash();
            }();
            revision = mix_revision(revision, terrain_content_revision);
            if (!playable_city_blueprint) {
                core::HitchScope hitch("building-refresh-road-hash", "roads", road_source.segments().size());
                revision = mix_revision(revision, road_source_content_hash());
            }
            std::vector<std::uint64_t> utility_keys, civic_keys;
            for (const auto& facility : utility_facility_placements) {
                const auto [width, depth] = graphics::utility_facility_render_dimensions(facility.kind);
                auto facility_revision = terrain::footprint_render_height_dependency_hash(terrain_heightfield,
                    {facility.x, facility.z, width, depth, facility.rotation});
                facility_revision = mix_revision(facility_revision, facility.id);
                facility_revision = mix_revision(facility_revision, static_cast<std::uint8_t>(facility.kind));
                // An HDR rejection must invalidate a formerly skipped legacy tile.
                facility_revision = mix_revision(facility_revision, wind_hdr_routed(facility) ? 1U : 0U);
                if (water::shore_facility(facility.kind)) {
                    facility_revision = mix_revision(facility_revision, water_geography.state_hash());
                    facility_revision = mix_revision(facility_revision, utility_facility_rendering(facility).discharging);
                }
                if (facility.kind == ui::UtilityFacilityKind::Landfill)
                    facility_revision = mix_revision(facility_revision, landfill_visual_stage(facility));
                facility_revision = mix_revision(facility_revision, std::bit_cast<std::uint64_t>(facility.x));
                facility_revision = mix_revision(facility_revision, std::bit_cast<std::uint64_t>(facility.z));
                facility_revision = mix_revision(facility_revision, std::bit_cast<std::uint64_t>(facility.width));
                facility_revision = mix_revision(facility_revision, std::bit_cast<std::uint64_t>(facility.depth));
                facility_revision = mix_revision(facility_revision, std::bit_cast<std::uint64_t>(facility.rotation));
                const auto ground = static_cast<float>(
                    terrain_heightfield.sample_render_height(facility.x, facility.z));
                facility_revision = mix_revision(facility_revision, std::bit_cast<std::uint32_t>(ground));
                utility_keys.push_back(facility_revision);
                revision = mix_revision(revision, facility_revision);
            }
            for (const auto& facility : visual_civic.facilities()) {
                const auto [width, depth] = civic_facility_dimensions(facility.service, facility.archetype);
                auto facility_revision = terrain::footprint_render_height_dependency_hash(terrain_heightfield,
                    {facility.x, facility.z, width, depth, facility.rotation});
                facility_revision = mix_revision(facility_revision, facility.id);
                facility_revision = mix_revision(facility_revision, static_cast<std::uint8_t>(facility.service));
                facility_revision = mix_revision(facility_revision, std::bit_cast<std::uint64_t>(facility.x));
                facility_revision = mix_revision(facility_revision, std::bit_cast<std::uint64_t>(facility.z));
                facility_revision = mix_revision(facility_revision, std::bit_cast<std::uint64_t>(facility.rotation));
                facility_revision = mix_revision(facility_revision, static_cast<std::uint8_t>(facility.archetype));
                facility_revision = mix_revision(facility_revision, facility.enabled ? 1U : 0U);
                const auto ground = static_cast<float>(terrain_heightfield.sample_render_height(
                    facility.x, facility.z));
                facility_revision = mix_revision(facility_revision, std::bit_cast<std::uint32_t>(ground));
                civic_keys.push_back(facility_revision);
                revision = mix_revision(revision, facility_revision);
            }
            // Identity of the actual base/facility inputs, excluding optional lot/detail density.
            auto body_source=mix_revision(mix_revision(building_revisions.body,terrain_content_revision),
                static_cast<std::uint64_t>(active_base_layer));
            body_source=mix_revision(body_source,road_source.topology_version());
            body_source=mix_revision(body_source,construction_parcel_layout_revision);
            for(const auto key:utility_keys)body_source=mix_revision(body_source,key);
            for(const auto key:civic_keys)body_source=mix_revision(body_source,key);
            const auto request_body_proof=[&] {
                core::HitchScope hitch("building-refresh-body-source", "buildings", parcel_buildings.buildings().size());
                return renderer.request_authored_body_source(body_source,static_cast<int>(active_base_layer));
            };
            // Construction progress also changes meshes in small towns. Use the
            // same immutable worker transaction at every population; the 128
            // building threshold controls optional detail, not foreground work.
            if (!perf_legacy_building_updates && !playable_city_capture) {
                construction_recheck = false;
                if (!construction_update && construction_failed_revision != revision &&
                    (!authored_building_revision_valid || revision != authored_building_revision)) {
                    const auto landscape_status = prepare_fixture_landscape(terrain_content_revision);
                    if (landscape_status == FixtureLandscapeStatus::Pending) {
                        // Continue presenting the last complete scene while
                        // the shared worker prepares the new terrain snapshot.
                        construction_recheck = true;
                        return true;
                    }
                    if (landscape_status == FixtureLandscapeStatus::Failed) {
                        construction_failed_revision = revision;
                        return false;
                    }
                    // Keep the prior published proof (and its full-resolution
                    // body tiles) while the landscape worker is still pending.
                    const auto body_proof = request_body_proof();
                    auto stable_revision = graphics::growable_building_body_revision(
                        parcel_buildings,&terrain_heightfield,0U,&growable_revision_cache);
                    stable_revision = mix_revision(stable_revision,terrain_content_revision);
                    stable_revision = mix_revision(stable_revision,road_source.topology_version());
                    stable_revision = mix_revision(stable_revision,static_cast<std::uint64_t>(active_base_layer));
                    for (auto key : utility_keys) stable_revision = mix_revision(stable_revision,key);
                    for (auto key : civic_keys) stable_revision = mix_revision(stable_revision,key);
                    core::HitchScope hitch("building-refresh-construction-request", "buildings", parcel_buildings.buildings().size());
                    request_construction_update(revision,stable_revision,utility_keys,civic_keys,body_proof);
                } else if (construction_failed_revision != revision) (void)request_body_proof();
                return true;
            }
            (void)request_body_proof();
            construction_recheck = false;
            if (authored_building_revision_valid && revision == authored_building_revision)
                return true;
            const auto bodies_started = std::chrono::steady_clock::now();
            double body_geometry_ms=0, detail_snapshot_ms=0;
            const auto body_revision = mix_revision(mix_revision(building_revisions.body, terrain_content_revision),
                static_cast<std::uint64_t>(active_base_layer));
            const auto static_body_revision = graphics::growable_building_body_revision(
                parcel_buildings,&terrain_heightfield,0U,&growable_revision_cache);
            if (!cached_body_valid || body_revision != cached_body_revision) {
                bool installed_async=false;
                // Only construction progress may lag by one worker result.
                // Placement, demolition, completed bodies and terrain edits
                // change the static revision and stay immediate/authoritative.
                if(stream_details && cached_body_valid && cached_static_body_revision==static_body_revision) {
                    auto ready=building_base_worker.poll();
                    if(ready && ready->city_epoch == construction_epoch && ready->error.empty()) {
                        cached_building_bodies=std::move(ready->mesh);
                        cached_body_metrics=std::move(ready->metrics);
                        cached_body_revision=pending_base_revision;
                        installed_async=true;
                        if(cached_body_revision!=body_revision) revision=0;
                    } else if(!ready) {
                        if(!building_base_worker.busy()) {
                            building_base_worker.prepare(parcel_buildings,growable_building_catalog,
                                runtime_paths.asset_root,terrain_heightfield,utility_tick,construction_epoch);
                            if(building_base_worker.request({},true,active_detail_density,active_base_layer)) pending_base_revision=body_revision;
                        }
                        return true;
                    }
                } else {
                    building_base_worker.invalidate();
                    (void)building_base_worker.poll();
                }
                std::string authored_error;
                const bool geometry_ok = [&] {
                    core::HitchScope hitch("building-refresh-body-geometry", "buildings", parcel_buildings.buildings().size());
                    return installed_async || graphics::build_growable_building_mesh(parcel_buildings,
                        growable_building_catalog, runtime_paths.asset_root,
                        &terrain_heightfield, utility_tick, cached_building_bodies,
                        &cached_body_metrics, &authored_error, growable_detail_focus,
                        active_base_layer == graphics::GrowableMeshLayer::FarBase ? active_base_layer :
                            stream_details ? graphics::GrowableMeshLayer::CompactBase : graphics::GrowableMeshLayer::Combined);
                }();
                if (!geometry_ok) {
                    core::log_format(core::LogLevel::Warning,
                        "Authored growable mesh rebuild skipped: {}", authored_error);
                    return false;
                }
                if(!installed_async) cached_body_revision = body_revision;
                cached_static_body_revision = static_body_revision;
                cached_body_valid = true;
                body_geometry_ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-bodies_started).count();
                const auto snapshot_started=std::chrono::steady_clock::now();
                if (stream_details) renderer.refresh_building_details();
                else renderer.clear_building_details();
                pending_building_detail.reset();
                failed_building_detail_tiles.clear();
                if (stream_details) building_detail_worker.prepare(parcel_buildings,
                    growable_building_catalog, runtime_paths.asset_root, terrain_heightfield, utility_tick, construction_epoch);
                else building_detail_worker.invalidate();
                detail_snapshot_ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-snapshot_started).count();
            }
            graphics::RoadRenderMesh rebuilt;
            graphics::GrowableBuildingMeshMetrics metrics = cached_body_metrics;
            // A copy otherwise loses spare capacity, making each subsequent
            // facility/parcel append copy the growing city buffers again.
            {
                core::HitchScope hitch("building-refresh-copy-projection", "buildings", parcel_buildings.buildings().size());
                rebuilt.vertices.reserve(authored_building_mesh.vertices.size());
                rebuilt.indices.reserve(authored_building_mesh.indices.size());
                rebuilt.structural_values.reserve(authored_building_mesh.structural_values.size());
                rebuilt = cached_building_bodies;
                parcel_visual_pages = graphics::project_parcel_buildings(parcel_buildings,
                    building_projection.assets(), utility_tick, nullptr, &terrain_heightfield,
                    &metrics.rendered_building_ids, fallback_grounding);
                parcel_projection_cache_valid = false;
            }
            const auto facilities_started = std::chrono::steady_clock::now();
            // Civic and utility facilities are gameplay state, whereas lot
            // dressing is optional presentation.  Append required facilities
            // first so an unusually dense city cannot consume their capacity.
            utility_mesh_cache.resize(utility_facility_placements.size());
            civic_mesh_cache.resize(visual_civic.facilities().size());
            std::size_t facility_index = 0;
            for (const auto& facility : utility_facility_placements) {
                auto& cached = utility_mesh_cache[facility_index];
                const auto key = utility_keys[facility_index++];
                if(wind_hdr_routed(facility))continue;
                if (!cached.valid || cached.revision != key) {
                    cached.mesh = graphics::build_utility_facility_mesh(
                        facility.kind, facility.x, facility.z, facility.rotation,
                        &terrain_heightfield, false, true,
                        authored_utility_model(facility.kind),utility_facility_rendering(facility));
                    cached.revision = key;
                    cached.valid = true;
                }
                if (!append_asset_mesh(rebuilt, cached.mesh)) {
                    core::log(core::LogLevel::Warning,
                        "Placed utility facility mesh limit reached");
                    break;
                }
            }
            facility_index = 0;
            for (const auto& facility : visual_civic.facilities()) {
                auto& cached = civic_mesh_cache[facility_index];
                const auto key = civic_keys[facility_index++];
                if (!cached.valid || cached.revision != key) {
                    cached.mesh = graphics::build_civic_facility_mesh(
                        facility, &terrain_heightfield);
                    cached.revision = key;
                    cached.valid = true;
                }
                if (!append_asset_mesh(rebuilt, cached.mesh)) {
                    core::log(core::LogLevel::Warning,
                        "Placed civic facility mesh limit reached");
                    break;
                }
            }
            const auto facilities_finished = std::chrono::steady_clock::now();
            const bool dressing_ok = [&] {
                core::HitchScope hitch("building-refresh-dressing", "buildings", parcel_buildings.buildings().size());
                return append_playable_city_dressing(rebuilt, metrics);
            }();
            if (!dressing_ok) {
                if (playable_city_capture)
                    throw std::runtime_error("Capture rejected: incomplete rebuilt city landscape/life dressing");
                core::log(core::LogLevel::Warning,
                    "Optional city dressing skipped because its mesh limit was reached");
            }
            if (!perf_capture_path.empty()) core::log_format(core::LogLevel::Info,
                "Mesh phases bodies_ms={} facilities_ms={} landscape_ms={} dressing_ms={} vertices={} landscape_hits={} landscape_misses={} parcels_rebuilt={} parcels_reused={}",
                std::chrono::duration<double, std::milli>(facilities_started - bodies_started).count(),
                std::chrono::duration<double, std::milli>(facilities_finished - facilities_started).count(),
                landscape_build_ms, parcel_dressing_build_ms, rebuilt.vertices.size(),
                landscape_cache_hits, landscape_cache_misses,
                parcel_dressing_cache.rebuilt(), parcel_dressing_cache.reused());
            authored_building_mesh = std::move(rebuilt);
            merged_wind_hdr=staged_wind_hdr;
            if (!perf_capture_path.empty()) core::log_format(core::LogLevel::Info,
                "Building projection geometry_ms={} snapshot_ms={}",body_geometry_ms,detail_snapshot_ms);
            construction_scene_ready = true;
            authored_building_metrics = metrics;
            {
                static std::array<std::uint64_t,3> previous{~0ULL,~0ULL,~0ULL};
                const std::array<std::uint64_t,3> current{metrics.unbound,metrics.skipped_limits,metrics.no_candidate};
                if (current!=previous) { core::log_format(core::LogLevel::Info,"Growable fallback: unbound={} budget={} no_candidate={}",current[0],current[1],current[2]); previous=current; }
            }
            authored_building_revision = revision;
            authored_building_revision_valid = true;
            overview_published_buildings.reset(); overview_published_terrain.reset();
            ++metro_structure_generation;
            authored_building_upload_required = true;
            if (land_value_view) preview_upload_required = true;
            return true;
        };
        const auto prepare_published_building_details = [&] {
            // Tuning/tenant changes can arrive before an asynchronous body
            // transaction. Never build ornaments from that unpublished city.
            if (overview_published_buildings && overview_published_terrain)
                building_detail_worker.prepare_shared(overview_published_buildings,
                    growable_building_catalog, runtime_paths.asset_root,
                    overview_published_terrain, overview_published_tick, construction_epoch);
            else if (!tiled_building_updates && authored_building_revision_valid &&
                !authored_building_upload_required)
                building_detail_worker.prepare(parcel_buildings, growable_building_catalog,
                    runtime_paths.asset_root, terrain_heightfield, utility_tick, construction_epoch);
            else building_detail_worker.invalidate();
        };
        transport::RoadWorldPosition uploaded_road_cursor{
            std::numeric_limits<double>::quiet_NaN(),
            std::numeric_limits<double>::quiet_NaN()};
        double uploaded_road_cursor_elevation = std::numeric_limits<double>::quiet_NaN();
        bool uploaded_road_cursor_active = false;
        bool uploaded_road_cursor_on_surface = false;
        std::optional<RoadPreviewMeshKey> road_preview_mesh_key;
        graphics::RoadRenderMesh road_preview_mesh_cache;
        std::uint64_t road_preview_observed_road_stamp = std::numeric_limits<std::uint64_t>::max();
        std::uint64_t road_preview_observed_terrain_revision = std::numeric_limits<std::uint64_t>::max();
        std::optional<std::uint64_t> road_preview_observed_building_revision;
        std::uint64_t road_preview_observed_regional_revision = std::numeric_limits<std::uint64_t>::max();
        std::uint64_t road_preview_observed_area_revision = std::numeric_limits<std::uint64_t>::max();
        bool terrain_upload_required = true;
        bool water_upload_required = true;
        const auto latch_terrain_cache_upload = [&] {
            const auto& metrics = terrain_cache.metrics();
            if (metrics.pages_created != 0U || metrics.pages_updated != 0U ||
                metrics.pages_destroyed != 0U || metrics.gpu_upload_bytes != 0U)
                terrain_upload_required = true;
        };
        const auto pump_async_terrain_render = [&] {
            benchmark_terrain_cache_executed = true;
            const auto hydrology_hash = hydrology.snapshot().state_hash();
            if (!terrain_render_hydrology || terrain_render_hydrology_hash != hydrology_hash) {
                terrain_render_hydrology =
                    std::make_shared<const terrain::HydrologySnapshot>(hydrology.snapshot());
                terrain_render_hydrology_hash = hydrology_hash;
            }
            const auto water_hash = water_geography.state_hash();
            if (!terrain_render_water || terrain_render_water_hash != water_hash) {
                terrain_render_water =
                    std::make_shared<const terrain::WaterGeographySnapshot>(water_geography);
                terrain_render_water_hash = water_hash;
            }
            const auto road_hash = road_source_content_hash();
            if (road_hash != terrain_cutout_source_hash ||
                metro_edit_generation != terrain_cutout_edit_generation) {
                cached_terrain_cutouts = tunnel_terrain_cutouts(road_source, terrain_heightfield);
                terrain_cutout_source_hash = road_hash;
                terrain_cutout_edit_generation = metro_edit_generation;
            }

            // Update the expected live target set before accepting any result.
            // Otherwise a completion from the prior edit/LOD could be accepted
            // during the frame in which its source changed.
            auto plan_accept_started = std::chrono::steady_clock::now();
            (void)terrain_cache.plan_async(terrain_heightfield,
                terrain_render_hydrology.get(), zoom_visual_step, zoom_tile_size,
                terrain_render_epoch, terrain_render_water.get(), cached_terrain_cutouts, 0U);
            terrain_render_async_diagnostics.plan_accept_cpu_ms +=
                std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - plan_accept_started).count();
            latch_terrain_cache_upload();

            constexpr std::size_t maximum_completions_per_frame = 8U;
            for (std::size_t completed = 0U; completed < maximum_completions_per_frame; ++completed) {
                auto result = terrain_render_worker.poll();
                if (!result) break;
                ++terrain_render_async_diagnostics.completed;
                const auto found = terrain_render_in_flight.find(result->request_id);
                if (found == terrain_render_in_flight.end()) {
                    ++terrain_render_async_diagnostics.rejected;
                    continue;
                }
                const auto ticket = found->second;
                terrain_render_in_flight.erase(found);
                if (result->epoch != terrain_render_epoch || !result->error.empty() || !result->page) {
                    terrain_cache.release_async_ticket(ticket);
                    ++terrain_render_async_diagnostics.failed;
                    if (!result->error.empty()) core::log_format(core::LogLevel::Warning,
                        "Terrain render worker request {} failed: {}",
                        result->request_id, result->error);
                    continue;
                }
                plan_accept_started = std::chrono::steady_clock::now();
                const bool accepted = terrain_cache.accept_async(ticket, std::move(*result->page));
                terrain_render_async_diagnostics.plan_accept_cpu_ms +=
                    std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - plan_accept_started).count();
                if (accepted) ++terrain_render_async_diagnostics.accepted;
                else {
                    // A signature/layout rejection can happen before the cache
                    // clears queued state. Release is idempotent for obsolete
                    // revisions and guarantees a current target can be issued.
                    terrain_cache.release_async_ticket(ticket);
                    ++terrain_render_async_diagnostics.rejected;
                }
                latch_terrain_cache_upload();
            }

            constexpr std::size_t maximum_render_in_flight = 8U;
            const auto available = terrain_render_in_flight.size() < maximum_render_in_flight ?
                maximum_render_in_flight - terrain_render_in_flight.size() : 0U;
            plan_accept_started = std::chrono::steady_clock::now();
            auto tickets = terrain_cache.plan_async(terrain_heightfield,
                terrain_render_hydrology.get(), zoom_visual_step, zoom_tile_size,
                terrain_render_epoch, terrain_render_water.get(), cached_terrain_cutouts, available);
            terrain_render_async_diagnostics.plan_accept_cpu_ms +=
                std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - plan_accept_started).count();
            latch_terrain_cache_upload();
            for (const auto& ticket : tickets) {
                graphics::TerrainRenderAsyncRequest request{};
                request.request_id = next_terrain_render_request_id++;
                request.epoch = terrain_render_epoch;
                request.tile = ticket.id;
                request.render_step = ticket.render_step;
                request.tile_size = ticket.tile_size;
                request.prepare_virtual_ranges = renderer.virtual_material_enabled();
                try {
                    const auto snapshot_started = std::chrono::steady_clock::now();
                    request.terrain = terrain_heightfield.render_snapshot(
                        ticket.id, ticket.tile_size, 1U, ticket.render_step);
                    terrain_render_async_diagnostics.snapshot_cpu_ms +=
                        std::chrono::duration<double, std::milli>(
                            std::chrono::steady_clock::now() - snapshot_started).count();
                    request.hydrology = terrain_render_hydrology;
                    request.water = terrain_render_water;
                    request.cutouts = cached_terrain_cutouts;
                } catch (const std::exception& error) {
                    terrain_cache.release_async_ticket(ticket);
                    ++terrain_render_async_diagnostics.failed;
                    core::log_format(core::LogLevel::Warning,
                        "Terrain render snapshot request {} failed: {}", request.request_id, error.what());
                    continue;
                }
                const auto request_id = request.request_id;
                if (!terrain_render_worker.submit(std::move(request))) {
                    terrain_cache.release_async_ticket(ticket);
                    ++terrain_render_async_diagnostics.rejected;
                    continue;
                }
                terrain_render_in_flight.emplace(request_id, ticket);
                ++terrain_render_async_diagnostics.submitted;
                terrain_render_async_diagnostics.maximum_pending = std::max(
                    terrain_render_async_diagnostics.maximum_pending,
                    terrain_render_in_flight.size());
            }
        };
        // The initial mesh is built before the runtime lambdas are declared;
        // rebuild once here so authored startup civic fixtures and any future
        // restored presentation records are included from the first upload.
        if (visual_scene == L"chiba-earthwork") core::log(core::LogLevel::Info, "Chiba proof: initial building presentation");
        if (!rebuild_authored_buildings())
            core::log(core::LogLevel::Warning,
                "Initial civic facility mesh rebuild skipped");
        building::ZonedParcelBridgeMetrics zoned_parcel_metrics{};
        building::ZonedParcelBridgeCache zoned_parcel_road_cache;
        // Fixture construction has already consumed its seed formation. Keep
        // the prior zoning output here, so the first local paint does not
        // compare an empty zoning layer against every authored city parcel.
        parcel_formation = building::build_zoned_parcel_formation(utility_world, zoning, road_source);
        // Assigned in utility_coverage.inc. Logic entry points call it before reading hydrology / water geography.
        std::function<void()> terrain_water_ensure;
        enum class ParcelRefresh { Full, ZoningEdit, RoadEdit };
        const auto refresh_zoned_parcels = [&](ParcelRefresh scope = ParcelRefresh::Full,
            bool rebuild_authoritative_parcels = true) {
            if (terrain_water_ensure) terrain_water_ensure();
            core::HitchScope hitch_scope_2("parcel-formation", "roads", road_source.segments().size());
            // Only pure zoning can reuse road searches. Road edits form fresh
            // candidates but keep parcels where the formation did not change.
            if (scope != ParcelRefresh::ZoningEdit) zoned_parcel_road_cache = {};
            const auto started = std::chrono::steady_clock::now();
            auto next_formation = building::build_zoned_parcel_formation(utility_world, zoning,
                road_source, {.chunk_world_size = zoning.config().chunk_world_size,
                    .frontage_cell_size = 1.0,
                    .minimum_frontage = parcel_building_config.minimum_frontage,
                    .maximum_frontage = render_benchmark ? parcel_building_config.maximum_frontage :
                        std::max(36.0,parcel_building_config.maximum_frontage),
                    .low_density_maximum_frontage = 10.0,
                    .medium_density_maximum_frontage = 12.0,
                    .parcel_depth = parcel_building_config.usable_depth,
                    .high_density_maximum_depth = render_benchmark ? 0.0 : 28.0,
                    .terrain = &terrain_heightfield,
                    .water = &water_geography,
                    .rail = &rail_network},
                &zoned_parcel_metrics, &zoned_parcel_road_cache);
            const auto regional_blocked = app::exclude_regional_facility_parcels(
                next_formation,regional_transport.state().facilities);
            std::size_t area_blocked = 0U;
            if (!placed_areas.empty()) {
                for (auto& chunk : next_formation) {
                    area_blocked += std::erase_if(chunk.candidates, [&](const auto& candidate) {
                        return app::placed_area_overlaps_site(candidate.footprint, placed_areas);
                    });
                }
            }
            zoned_parcel_metrics.formed_parcels -= std::min<std::uint64_t>(
                zoned_parcel_metrics.formed_parcels,static_cast<std::uint64_t>(regional_blocked + area_blocked));
            const auto& municipality_owners = city_systems->regional.chunk_municipalities();
            const auto unpainted_owner = city_systems->regional.municipalities().empty() ? 0U :
                city_systems->regional.municipalities().front().id;
            for (std::size_t chunk = 0; chunk < next_formation.size() && chunk < municipality_owners.size(); ++chunk) {
                next_formation[chunk].municipality = municipality_owners[chunk];
                // New lots belong to the painted municipality under their centre.
                for (auto& candidate : next_formation[chunk].candidates)
                    candidate.municipality = city_systems->territory.owner_at(candidate.footprint.center_x,
                        candidate.footprint.center_z, unpainted_owner == 0U ? municipality_owners[chunk] : unpainted_owner);
            }
            const auto formed = std::chrono::steady_clock::now();
            std::uint64_t rebuilt = 0U;
            if (rebuild_authoritative_parcels) {
                if (scope != ParcelRefresh::Full) {
                    rebuilt = building::rebuild_changed_zoned_parcels(
                        parcel_buildings, parcel_formation, next_formation);
                } else {
                    for (std::uint32_t chunk = 0U; chunk < parcel_buildings.chunk_count(); ++chunk)
                        (void)parcel_buildings.mark_chunk_dirty(chunk);
                    rebuilt = parcel_buildings.rebuild_dirty(next_formation,
                        static_cast<std::uint32_t>(parcel_buildings.chunk_count()));
                }
            } else if (!regional_transport.state().facilities.empty() || !placed_areas.empty()) {
                // Older saves may contain vacant lots beneath facilities that
                // were not protected when saved. Rebuild only affected chunks;
                // occupied buildings and municipal land retain their identity.
                bool dirty = false;
                for (const auto& parcel : parcel_buildings.parcels()) {
                    if (parcel.building.id != 0U || parcel_buildings.can_sell_municipal_land(
                            {parcel.id,parcel.generation}) ||
                        (!app::regional_facility_overlaps(parcel.footprint,
                             regional_transport.state().facilities) &&
                         !app::placed_area_overlaps_site(parcel.footprint, placed_areas))) continue;
                    (void)parcel_buildings.mark_chunk_dirty(parcel.chunk_index);
                    dirty = true;
                }
                if (dirty) rebuilt = parcel_buildings.rebuild_dirty(next_formation,
                    static_cast<std::uint32_t>(parcel_buildings.chunk_count()));
            }
            // A road split can retire the saved frontage ID while retaining the
            // occupied lot. Rebind only its same-site, current ground frontage;
            // also runs on load without rebuilding saved authoritative parcels.
            const auto repaired_frontages = parcel_buildings.reconcile_occupied_road_frontage(
                next_formation, road_source);
            if (repaired_frontages != 0U) core::log_format(core::LogLevel::Info,
                "Occupied parcel road frontage reconciled: {}", repaired_frontages);
            parcel_formation = std::move(next_formation);
            const auto rebuilt_at = std::chrono::steady_clock::now();
            if (scope != ParcelRefresh::ZoningEdit || rebuilt != 0U) {
                ++construction_parcel_layout_revision;
                (void)rebuild_authored_buildings();
                // Tiled publication installs fallback and authored bodies
                // together. Keep the previous complete scene until it commits.
                if (!tiled_building_updates) {
                    parcel_visual_pages = graphics::project_parcel_buildings(parcel_buildings,
                        building_projection.assets(), utility_tick, nullptr, &terrain_heightfield,
                        authored_building_revision_valid ?
                            &authored_building_metrics.rendered_building_ids : nullptr,
                        fallback_grounding);
                    parcel_projection_cache_valid = false;
                    append_visual_scene_building();
                    building_upload_required = true;
                }
            }
            if (perf_ui_soak) core::log_format(core::LogLevel::Info,
                "Zoning rebuild: formation_ms={} parcels_ms={} visual_ms={}",
                std::chrono::duration<double,std::milli>(formed-started).count(),
                std::chrono::duration<double,std::milli>(rebuilt_at-formed).count(),
                std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-rebuilt_at).count());
            core::log_format(core::LogLevel::Info,
                "Zoned parcels: {} cells, {} frontage cells, {} parcels, {} steep, {} water blocked, {} rail blocked, {} chunks rebuilt",
                zoned_parcel_metrics.zoning_cells, zoned_parcel_metrics.frontage_cells,
                zoned_parcel_metrics.formed_parcels, zoned_parcel_metrics.steep_parcels,
                zoned_parcel_metrics.water_blocked_parcels,
                zoned_parcel_metrics.rail_blocked_parcels, rebuilt);
            return repaired_frontages;
        };
        const auto utility_coverage_radius = [](ui::UtilityNetworkKind network) {
            // Water/sewage deliberately share the same generous underground
            // service band. Electricity uses a slightly wider local
            // distribution band, analogous to building-to-building power
            // transfer in Cities: Skylines 1.
            return network == ui::UtilityNetworkKind::Power ? 24.0 : 20.0;
        };
        const auto distance_to_segment = [](transport::RoadWorldPosition point,
            transport::RoadWorldPosition start,
            transport::RoadWorldPosition end) {
            const auto dx = end.x - start.x;
            const auto dz = end.y - start.y;
            const auto length_squared = dx * dx + dz * dz;
            if (length_squared <= 1.0e-9)
                return std::hypot(point.x - start.x, point.y - start.y);
            const auto t = std::clamp(((point.x - start.x) * dx +
                (point.y - start.y) * dz) / length_squared, 0.0, 1.0);
            return std::hypot(point.x - (start.x + dx * t),
                point.y - (start.y + dz * t));
        };
        const auto segments_near = [&](transport::RoadWorldPosition first_start,
            transport::RoadWorldPosition first_end,
            transport::RoadWorldPosition second_start,
            transport::RoadWorldPosition second_end, double tolerance) {
            const auto cross = [](transport::RoadWorldPosition a,
                transport::RoadWorldPosition b, transport::RoadWorldPosition c) {
                return (b.x - a.x) * (c.y - a.y) -
                    (b.y - a.y) * (c.x - a.x);
            };
            const auto first_side_a = cross(first_start, first_end, second_start);
            const auto first_side_b = cross(first_start, first_end, second_end);
            const auto second_side_a = cross(second_start, second_end, first_start);
            const auto second_side_b = cross(second_start, second_end, first_end);
            const bool bounds_overlap =
                std::max(std::min(first_start.x, first_end.x),
                    std::min(second_start.x, second_end.x)) <=
                    std::min(std::max(first_start.x, first_end.x),
                        std::max(second_start.x, second_end.x)) + tolerance &&
                std::max(std::min(first_start.y, first_end.y),
                    std::min(second_start.y, second_end.y)) <=
                    std::min(std::max(first_start.y, first_end.y),
                        std::max(second_start.y, second_end.y)) + tolerance;
            const bool crosses_first =
                (first_side_a <= 0.0 && first_side_b >= 0.0) ||
                (first_side_a >= 0.0 && first_side_b <= 0.0);
            const bool crosses_second =
                (second_side_a <= 0.0 && second_side_b >= 0.0) ||
                (second_side_a >= 0.0 && second_side_b <= 0.0);
            if (bounds_overlap && crosses_first && crosses_second) return true;
            return std::min({
                distance_to_segment(first_start, second_start, second_end),
                distance_to_segment(first_end, second_start, second_end),
                distance_to_segment(second_start, first_start, first_end),
                distance_to_segment(second_end, first_start, first_end)}) <= tolerance;
        };
        const auto utility_network_has_connection = [&](ui::UtilityNetworkKind network,
            std::uint64_t from, std::uint64_t to) {
            const auto matches = [from, to](const auto& edge) {
                return edge.enabled && ((edge.from == from && edge.to == to) ||
                    (edge.from == to && edge.to == from));
            };
            if (network == ui::UtilityNetworkKind::Water)
                return std::any_of(water_network.pipes().begin(),
                    water_network.pipes().end(), matches);
            if (network == ui::UtilityNetworkKind::Sewage)
                return std::any_of(sewage_network.pipes().begin(),
                    sewage_network.pipes().end(), matches);
            return std::any_of(power_network.lines().begin(),
                power_network.lines().end(), matches);
        };
        const auto add_utility_coverage_connection = [&](ui::UtilityNetworkKind network,
            std::uint64_t from, std::uint64_t to, double capacity) {
            if (from == 0U || to == 0U || from == to ||
                utility_network_has_connection(network, from, to)) return false;
            const auto id = next_utility_pipe_id;
            const bool added = network == ui::UtilityNetworkKind::Water ?
                water_network.add_pipe({id, from, to, capacity, true, true}) :
                network == ui::UtilityNetworkKind::Sewage ?
                    sewage_network.add_pipe({id, from, to, capacity, true, true}) :
                    power_network.add_line({id, from, to, capacity, true, true});
            if (added && next_utility_pipe_id !=
                    std::numeric_limits<std::uint64_t>::max())
                ++next_utility_pipe_id;
            return added;
        };
        const auto configure_road_utility_demand = [&](bool invalidate = true) {
            auto distribution=utilities::road_demand_distribution(road_distribution_layout,road_distribution,parcel_buildings,utility_world);
            utility_loop.set_distribution(distribution,invalidate); power_loop.set_distribution(std::move(distribution),invalidate);
        };
        // Same monthly costs for finance, history and the management report.
        // Categories: power, water, sewage, waste, parks, external contract.
        const auto utility_expense_breakdown = [&] {
            std::array<double,6> costs{};
            const auto count_without = [](std::size_t all, std::size_t generated) {
                return static_cast<double>(all > generated ? all-generated : 0U);
            };
            costs[0] = count_without(power_network.lines().size(),road_distribution.generated_edges[0].size())*.35 +
                count_without(power_network.generators().size(),road_distribution.import_node ? 1U : 0U)*2;
            costs[1] = count_without(water_network.pipes().size(),road_distribution.generated_edges[1].size())*.35 +
                count_without(water_network.sources().size()+water_network.treatments().size(),road_distribution.import_node ? 2U : 0U)*2;
            costs[2] = count_without(sewage_network.pipes().size(),road_distribution.generated_edges[2].size())*.35 +
                count_without(sewage_network.treatments().size(),road_distribution.import_node ? 1U : 0U)*2;
            for (const auto& facility : utility_facility_placements) {
                const auto spec=utility_facility_gameplay_spec(facility.kind);
                if (facility.kind==ui::UtilityFacilityKind::WasteIncinerator) {
                    costs[0]=std::max(0.0,costs[0]-2.0); costs[3]+=spec.upkeep;
                } else if (facility.kind==ui::UtilityFacilityKind::Landfill || facility.kind==ui::UtilityFacilityKind::RecyclingCenter) costs[3]+=spec.upkeep;
                else if(water::water_facility(facility.kind)) {
                    const auto records=std::count_if(water_network.sources().begin(),water_network.sources().end(),[&](const auto& s){return s.node==facility.id;})+
                        std::count_if(water_network.treatments().begin(),water_network.treatments().end(),[&](const auto& t){return t.node==facility.id;});
                    costs[1]+=spec.upkeep*(facility.kind==ui::UtilityFacilityKind::WaterPlant?water_network.metrics().treatment_cost_multiplier:1.0)-static_cast<double>(records)*2;
                } else if(water::sewage_facility(facility.kind)) {
                    const auto records=std::count_if(sewage_network.treatments().begin(),sewage_network.treatments().end(),[&](const auto& t){return t.node==facility.id;});
                    costs[2]+=spec.upkeep-static_cast<double>(records)*2;
                }
                else if (!spec.utility_network) costs[4]+=spec.upkeep;
                else if (facility.kind!=ui::UtilityFacilityKind::WaterPlant &&
                    facility.kind!=ui::UtilityFacilityKind::SewagePlant) costs[0]+=std::max(0.0,spec.upkeep-2.0);
            }
            const bool import_active = road_distribution.import_enabled && road_distribution.import_node &&
                std::any_of(power_network.generators().begin(), power_network.generators().end(),
                    [&](const auto& source) { return source.id == road_distribution.import_sources[0] && source.enabled; });
            costs[5]=import_active ?
                utilities::starter_import_monthly_fee : 0.0;
            for (auto& cost:costs) cost*=game_session.difficulty_config().maintenance_cost_multiplier;
            return costs;
        };
        const auto refresh_road_utility_rates = [&] {
            utility_diagnostic_districts = road_distribution.enabled ?
                utilities::district_diagnostics(road_distribution_layout,road_distribution,power_network,water_network,sewage_network) :
                std::vector<utilities::DistrictDiagnostic>{};
            if (road_distribution.enabled) parcel_buildings.set_road_utility_rates(utilities::road_distribution_rates(
                road_distribution_layout,utility_diagnostic_districts));
            else parcel_buildings.set_road_utility_rates({});
        };
        const auto utility_management_snapshot = [&] {
            if (!utility_report_open) return std::string{"null"};
            std::ostringstream out;
            out << "{\"districtMode\":" << (road_distribution.enabled ? "true":"false")
                << ",\"districtCount\":" << utility_diagnostic_districts.size()
                << ",\"facilityCount\":" << utility_facility_placements.size() << ",\"costs\":[";
            const auto costs=utility_expense_breakdown();
            for(std::size_t i=0;i<costs.size();++i) {if(i)out<<',';out<<costs[i];}
            out << "],\"accountedTotal\":" << visual_finance.expenditure().operating[static_cast<std::size_t>(finance::OperatingCategory::Utilities)]
                << ",\"districts\":[";
            std::vector<std::size_t> order(utility_diagnostic_districts.size());
            std::iota(order.begin(),order.end(),0);
            const auto deficit=[&](std::size_t index) {
                const auto& d=utility_diagnostic_districts[index];
                double score=0;
                for(unsigned k=0;k<3;++k) score+=std::max(0.0,d.demand[k]-d.supplied[k]);
                return score;
            };
            const auto count=std::min<std::size_t>(128,order.size());
            std::partial_sort(order.begin(),order.begin()+count,order.end(),[&](auto a,auto b) {
                const auto da=deficit(a),db=deficit(b);
                return da!=db ? da>db : utility_diagnostic_districts[a].id<utility_diagnostic_districts[b].id;
            });
            for(std::size_t i=0;i<count;++i) {
                const auto& d=utility_diagnostic_districts[order[i]];
                if(i)out<<',';
                out << "{\"id\":"<<d.id<<",\"access\":"<<static_cast<unsigned>(parcel_buildings.road_utility_access(d.id))
                    <<",\"demand\":["<<d.demand[0]<<','<<d.demand[1]<<','<<d.demand[2]
                    <<"],\"supplied\":["<<d.supplied[0]<<','<<d.supplied[1]<<','<<d.supplied[2]<<"]}";
            }
            out << "],\"facilities\":[";
            std::unordered_map<std::uint64_t,double> dispatched;
            for(const auto& source:power_network.metrics().generator_dispatch) dispatched[source.id]=source.dispatched;
            std::unordered_map<std::uint64_t,std::array<double,4>> by_node;
            for(const auto& source:power_network.generators()) {
                auto& values=by_node[source.node];
                if(source.enabled)values[0]+=source.capacity;
                if(const auto found=dispatched.find(source.id);found!=dispatched.end())values[3]+=found->second;
            }
            for(const auto& source:water_network.sources()) if(source.active)by_node[source.node][1]+=source.capacity;
            for(const auto& source:sewage_network.treatments()) if(source.active)
                by_node[source.node][2]+=std::min(source.collection_capacity<0?source.capacity:source.collection_capacity,
                    source.treatment_capacity<0?source.capacity:source.treatment_capacity);
            // Facility identity is its saved utility node; labels use explicit kinds below.
            std::size_t shown=0;
            for(const auto& f:utility_facility_placements) {
                if(shown>=128)break;
                if(shown++)out<<',';
                const auto spec=utility_facility_gameplay_spec(f.kind);
                const auto k=water::water_facility(f.kind)?1U:water::sewage_facility(f.kind)?2U:
                    f.kind==ui::UtilityFacilityKind::Landfill||f.kind==ui::UtilityFacilityKind::WasteIncinerator||f.kind==ui::UtilityFacilityKind::RecyclingCenter?3U:
                    !spec.utility_network?4U:0U;
                const auto label=ui::is_water_tower(f.kind)?"Water Tower":f.kind==ui::UtilityFacilityKind::SewagePlantCompact?"Compact Sewage Treatment Plant":f.kind==ui::UtilityFacilityKind::WaterIntakePump?"Water Intake Pump":f.kind==ui::UtilityFacilityKind::WellPump?"Well Pump":f.kind==ui::UtilityFacilityKind::SewageOutfall?"Sewage Outfall":f.kind==ui::UtilityFacilityKind::SewageLiftStation?"Sewage Lift Station":water::water_facility(f.kind)?"Water Plant":water::sewage_facility(f.kind)?"Sewage Plant":
                    f.kind==ui::UtilityFacilityKind::RecyclingCenter?"Recycling Center":f.kind==ui::UtilityFacilityKind::Landfill?"Waste Collection Yard":f.kind==ui::UtilityFacilityKind::WasteIncinerator?"Incinerator":
                    f.kind==ui::UtilityFacilityKind::MegaSolar?"Mega Solar":f.kind==ui::UtilityFacilityKind::WindTurbine?"Wind Turbine":
                    f.kind==ui::UtilityFacilityKind::LargeWindTurbine?"Large Wind Turbine":f.kind==ui::UtilityFacilityKind::PocketPark?"Pocket Park":
                    f.kind==ui::UtilityFacilityKind::StationPlaza?"Station Plaza":
                    f.kind==ui::UtilityFacilityKind::DistrictPark?"District Park":
                    f.kind==ui::UtilityFacilityKind::DisasterPark?"Disaster Park":
                    f.kind==ui::UtilityFacilityKind::RadioMast?"Radio Mast":
                    f.kind==ui::UtilityFacilityKind::TelecomTower?"Telecom Tower":f.kind==ui::UtilityFacilityKind::ServerFarm?"Server Farm":
                    f.kind==ui::UtilityFacilityKind::NuclearPowerPlant?"Nuclear Power Plant":"Oil Power Plant";
                out<<"{\"id\":"<<f.id<<",\"name\":\""<<label<<"\",\"kind\":"<<k<<",\"capacity\":"
                    <<(k<3?by_node[f.id][k]:k==3?spec.capacity:0.0)<<",\"generation\":"<<by_node[f.id][3]
                    <<",\"monthlyCost\":"<<spec.upkeep*(f.kind==ui::UtilityFacilityKind::WaterPlant?water_network.metrics().treatment_cost_multiplier:1.0)*game_session.difficulty_config().maintenance_cost_multiplier<<"}";
            }
            out<<"]}";
            return out.str();
        };
        bool utility_coverage_cache_invalidated = true;
        utilities::CoverageTopologyKey utility_coverage_topology_key;
        bool utility_coverage_topology_valid = false;
        utilities::CoverageParcelIndex utility_coverage_parcels;
        std::array<std::vector<std::uint64_t>,3> utility_coverage_parcel_edges;
        std::array<std::vector<std::uint64_t>,3> utility_coverage_crossing_edges;
        utilities::CoverageTopologyKey utility_coverage_crossing_key;
        bool utility_coverage_crossing_valid = false;
        struct UtilityCoverageCrossing {
            ui::UtilityNetworkKind network;
            std::uint64_t from,to;
            double capacity;
        };
        std::vector<UtilityCoverageCrossing> utility_coverage_crossings;
