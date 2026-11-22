        const transport::TransportHeight regional_transport_height=[&](double x,double z){
            return terrain_heightfield.sample_render_height(x,z);
        };
        const transport::TransportWaterQuery regional_transport_water=[&](double x,double z)->std::optional<double>{
            const auto sample=terrain_heightfield.sample_authored_surface(x,z);
            if(sample.available&&sample.water&&std::isfinite(sample.water_surface)&&
                regional_transport_height(x,z)<=sample.water_surface+.02)return sample.water_surface;
            return std::nullopt;
        };
        struct RegionalGoodsGatewaySite {
            std::uint64_t id; double x, z, radius;
            bool connected;
            bool operator==(const RegionalGoodsGatewaySite&) const = default;
        };
        std::vector<RegionalGoodsGatewaySite> regional_goods_gateway_sites;
        std::uint64_t regional_goods_gateway_generation = 0;
        std::uint64_t regional_goods_cached_generation = UINT64_MAX;
        std::uint64_t regional_goods_cached_roads = UINT64_MAX;
        std::uint64_t regional_goods_cached_parcels = UINT64_MAX;
        std::uint64_t regional_goods_cached_routing = UINT64_MAX;
        std::uint64_t regional_goods_cached_transport_revision = UINT64_MAX;
        bool regional_goods_access_active = false;
        const auto outside_rail_nodes=[&](const transport::OutsideConnection& connection){
            std::unordered_set<rail::RailNodeId> nodes;rail::RailNodeId root=0;double best=8;
            for(const auto& node:rail_network.nodes()){const auto d=std::hypot(node.x-connection.position.x,node.z-connection.position.z);if(d<best){best=d;root=node.id;}}
            if(!root)return nodes;
            std::unordered_map<rail::RailNodeId,std::vector<rail::RailNodeId>> adjacency;
            for(const auto& edge:rail_network.edges())if(edge.enabled){adjacency[edge.from].push_back(edge.to);adjacency[edge.to].push_back(edge.from);}
            std::vector<rail::RailNodeId> pending{root};nodes.insert(root);
            for(std::size_t i=0;i<pending.size();++i)for(auto next:adjacency[pending[i]])if(nodes.insert(next).second)pending.push_back(next);
            if(nodes.size()<2)nodes.clear();return nodes;
        };
        const auto regional_bus_stop_elevation=[&](const transport::RegionalTransportFacility& f){
            const auto base=regional_transport_height(f.position.x,f.position.z);
            if(f.bus_curb.style!=transport::BusStopStyle::Shelter)return base;
            const auto bindings=corridor_runtime.bindings();
            const auto binding=std::lower_bound(bindings.begin(),bindings.end(),f.bus_curb.segment,
                [](const auto& entry,auto id){return entry.segment_id<id;});
            const auto* road=road_source.find_segment(f.bus_curb.segment);
            const auto width=binding!=bindings.end() && binding->segment_id==f.bus_curb.segment && binding->runtime ?
                binding->runtime->total_width : transport::road_corridor_type(road->profile).total_width;
            return base+graphics::road_surface_render_offset+graphics::road_sidewalk_render_height(width);
        };
        const auto refresh_regional_transport=[&](bool force=false){
            if(regional_transport.state().facilities.empty()&&regional_transport.state().connections.empty()) {
                if(!regional_bus_shares.empty())visual_transport.set_rail_shares(rail_network.demand().chunk_share);
                regional_bus_shares.clear();
                if (!regional_goods_gateway_sites.empty()) { regional_goods_gateway_sites.clear(); ++regional_goods_gateway_generation; }
                return;
            }
            if(!force&&regional_transport_refresh_tick!=UINT64_MAX&&utility_tick>=regional_transport_refresh_tick&&
                utility_tick-regional_transport_refresh_tick<120&&regional_transport_refresh_revision==regional_transport.revision()&&
                regional_transport_refresh_roads==road_source.committed_change_stamp()&&
                regional_transport_terrain_revision==metro_edit_generation&&regional_transport_rail_hash==rail_network.state_hash())return;
            if(regional_transport_refresh_roads!=road_source.committed_change_stamp() ||
                regional_transport_terrain_revision!=metro_edit_generation)
                regional_transport.rebind_bus_stops(road_source,corridor_runtime.bindings(),regional_bus_stop_elevation);
            std::vector<transport::TransportCatchment> demand;
            std::vector<double> homes(utility_world.chunks().size());
            for(const auto& b:parcel_buildings.buildings()) {
                const auto* p=std::as_const(parcel_buildings).find(b.parcel);
                if(p&&p->chunk_index<homes.size()&&b.lifecycle!=building::BuildingLifecycleState::Demolished&&b.lifecycle!=building::BuildingLifecycleState::UnderConstruction)
                    homes[p->chunk_index]+=b.residential_occupancy;
            }
            for(const auto& b:parcel_buildings.buildings()) {
                const auto* p=std::as_const(parcel_buildings).find(b.parcel);
                if(!p||p->chunk_index>=homes.size()||b.lifecycle==building::BuildingLifecycleState::Demolished||b.lifecycle==building::BuildingLifecycleState::UnderConstruction)continue;
                const auto people=homes[p->chunk_index]>0?utility_world.chunks()[p->chunk_index].aggregate().population*b.residential_occupancy/homes[p->chunk_index]:0;
                demand.push_back({p->footprint.center_x,p->footprint.center_z,people,b.employment_occupancy});
            }
            regional_transport.refresh(road_source,demand,regional_transport_height,regional_transport_water,
                [&](const auto& connection){return !outside_rail_nodes(connection).empty();},corridor_runtime.bindings());
            regional_bus_shares.assign(homes.size(),0.0);
            for(const auto& b:parcel_buildings.buildings()) {
                const auto* p=std::as_const(parcel_buildings).find(b.parcel);
                if(!p||p->chunk_index>=homes.size()||homes[p->chunk_index]<=0||b.lifecycle==building::BuildingLifecycleState::Demolished||b.lifecycle==building::BuildingLifecycleState::UnderConstruction)continue;
                regional_bus_shares[p->chunk_index]+=b.residential_occupancy/homes[p->chunk_index]*
                    regional_transport.transit_share(p->footprint.center_x,p->footprint.center_z);
            }
            auto transit_shares=rail_network.demand().chunk_share;
            transit_shares.resize(homes.size());
            for(std::size_t i=0;i<transit_shares.size();++i)transit_shares[i]=std::clamp(transit_shares[i]+(1-transit_shares[i])*regional_bus_shares[i],0.0,1.0);
            visual_transport.set_rail_shares(transit_shares);
            // These IDs occupy a reserved namespace. Old saves without physical
            // connections retain their original gateway until a region is added.
            if(!regional_transport.state().connections.empty()) {
                std::vector<std::uint64_t> ids;
                std::vector<std::pair<std::uint64_t,freight::ConnectionMode>> modes;
                auto previous_gateway_sites = std::move(regional_goods_gateway_sites);
                regional_goods_gateway_sites.clear();
                const auto gateway=[&](std::uint64_t id,transport::TransportPoint p,double capacity,bool connected,freight::ConnectionMode mode){
                    constexpr std::uint64_t gateway_base=0x40000000ULL;
                    id+=gateway_base;ids.push_back(id);
                    modes.push_back({id,mode});
                    if (std::none_of(regional_goods_gateway_sites.begin(),regional_goods_gateway_sites.end(),
                            [&](const auto& site) { return site.id == id; }))
                        regional_goods_gateway_sites.push_back({id,p.x,p.z,mode == freight::ConnectionMode::Road ? 48.0 : 100.0,connected});
                    const auto chunk=app::city_service_chunk_at(utility_world,p.x,p.z,zoning.config().chunk_world_size);
                    if(std::none_of(visual_goods.gateways().begin(),visual_goods.gateways().end(),[&](const auto& g){return g.id==id;}))
                        (void)visual_goods.add_gateway({id,chunk,capacity,capacity,capacity,capacity,1.15,1.1,connected});
                    else {(void)visual_goods.set_gateway_chunk(id,chunk);(void)visual_goods.set_gateway_capacity(id,capacity,capacity);(void)visual_goods.set_gateway_enabled(id,connected);}
                };
                for(const auto& p:regional_transport.state().connections)
                    if(p.kind==transport::OutsideConnectionKind::Road)
                        gateway(p.id,p.position,5000,regional_transport.connection_reachable(p.id),freight::ConnectionMode::Road);
                for(const auto& p:regional_transport.state().connections)if(p.enabled&&p.kind==transport::OutsideConnectionKind::Rail){
                    const auto nodes=outside_rail_nodes(p);
                    for(const auto& station:rail_network.stations()){
                        bool linked=false;
                        for(auto edge_id:station.connected_edges){const auto edge=std::find_if(rail_network.edges().begin(),rail_network.edges().end(),[&](const auto& candidate){return candidate.id==edge_id;});if(edge!=rail_network.edges().end()&&edge->enabled&&(nodes.contains(edge->from)||nodes.contains(edge->to))){linked=true;break;}}
                        if(linked&&transport::RegionalTransport::road_access(road_source,station.x,station.z,100))
                            gateway(0x100000ULL+station.id,{station.x,station.elevation,station.z},7000,true,freight::ConnectionMode::Rail);
                    }
                }
                for(const auto& f:regional_transport.state().facilities)if(f.kind!=transport::RegionalTransportKind::BusStop){
                    const auto s=std::find_if(regional_transport.services().begin(),regional_transport.services().end(),[&](const auto& v){return v.id==f.id;});
                    double capacity=transport::regional_is_seaport(f.kind)?12000:3000;
                    if(f.kind==transport::RegionalTransportKind::CargoPort)capacity=45000;
                    if(f.kind==transport::RegionalTransportKind::RegionalAirport)capacity=9000;
                    gateway(f.id,transport::regional_road_entrance(f),capacity,s!=regional_transport.services().end()&&s->connected,
                        transport::regional_is_seaport(f.kind)?freight::ConnectionMode::Port:freight::ConnectionMode::Airport);
                }
                std::vector<std::uint64_t> disable;
                for(const auto& g:visual_goods.gateways())if(std::find(ids.begin(),ids.end(),g.id)==ids.end())disable.push_back(g.id);
                for(auto id:disable)(void)visual_goods.set_gateway_enabled(id,false);
                city_systems->networks.set_gateway_modes(std::move(modes));
                if (previous_gateway_sites != regional_goods_gateway_sites) ++regional_goods_gateway_generation;
            }
            regional_transport_refresh_tick=utility_tick;regional_transport_refresh_revision=regional_transport.revision();regional_transport_refresh_roads=road_source.committed_change_stamp();
            regional_transport_terrain_revision=metro_edit_generation;regional_transport_rail_hash=rail_network.state_hash();
        };
        const auto sync_regional_goods_access = [&] {
            if (regional_transport.state().connections.empty()) {
                if (regional_goods_access_active) visual_goods.clear_physical_access();
                parcel_buildings.set_private_development_parcel_access(false,{});
                regional_goods_access_active = false;
                regional_goods_cached_generation = UINT64_MAX;
                return;
            }
            // Never publish paths built from the previous topology during the
            // async routing rebuild after a road removal.
            if (routing.revision() != road_source.topology_version()) {
                if (regional_goods_access_active) visual_goods.set_physical_access({},{});
                regional_goods_access_active = true;
                regional_goods_cached_generation = UINT64_MAX;
                return;
            }
            const auto roads_stamp = road_source.committed_change_stamp();
            const auto parcels_revision = parcel_buildings.spatial_revision();
            const bool cached = parcels_revision && regional_goods_access_active && regional_goods_cached_generation == regional_goods_gateway_generation &&
                regional_goods_cached_roads == roads_stamp && regional_goods_cached_parcels == *parcels_revision &&
                regional_goods_cached_routing == routing_install_generation;
            if (!cached) {
            transport::PhysicalRoadAccess roads(road_source);
            std::vector<transport::PhysicalGoodsGateway> gateways;
            gateways.reserve(regional_goods_gateway_sites.size());
            for (const auto& site : regional_goods_gateway_sites) {
                const auto anchor = roads.locate(site.x,site.z,site.radius);
                gateways.push_back({site.id,anchor.segment,anchor.fraction});
            }
            std::vector<transport::PhysicalGoodsDemand> demand;
            demand.reserve(parcel_buildings.parcels().size());
            for (const auto& parcel : parcel_buildings.parcels()) {
                const auto* road = road_source.find_segment(parcel.road_id);
                const auto anchor = road ? roads.locate_on_segment(*road,parcel.footprint.center_x,parcel.footprint.center_z) :
                    transport::PhysicalRoadAnchor{};
                demand.push_back({parcel.chunk_index,anchor.segment,anchor.fraction,0.0,0.0});
            }
            visual_goods.set_physical_access(std::move(gateways),std::move(demand));
            regional_goods_access_active = true;
            regional_goods_cached_generation = regional_goods_gateway_generation;
            regional_goods_cached_roads = roads_stamp;
            regional_goods_cached_parcels = parcels_revision.value_or(UINT64_MAX);
            regional_goods_cached_routing = routing_install_generation;
            }
            regional_goods_cached_transport_revision = regional_transport.revision();
            // Weights change with actual occupants, not just parcel geometry.
            // Empty lots remain in the physical list solely for construction
            // reachability and do not receive invented consumer demand.
            std::vector<double> households(utility_world.chunks().size(),0.0);
            for (const auto& parcel : parcel_buildings.parcels()) {
                if (parcel.chunk_index >= households.size()) continue;
                const auto* body = std::as_const(parcel_buildings).find(parcel.building);
                if (body && body->lifecycle != building::BuildingLifecycleState::Demolished &&
                    body->lifecycle != building::BuildingLifecycleState::UnderConstruction)
                    households[parcel.chunk_index] += std::max(0.0,body->residential_occupancy);
            }
            std::vector<transport::PhysicalGoodsWeight> weights;
            weights.reserve(parcel_buildings.parcels().size());
            for (const auto& parcel : parcel_buildings.parcels()) {
                transport::PhysicalGoodsWeight weight;
                const auto* body = std::as_const(parcel_buildings).find(parcel.building);
                if (body && parcel.chunk_index < households.size() &&
                    body->lifecycle != building::BuildingLifecycleState::Demolished &&
                    body->lifecycle != building::BuildingLifecycleState::UnderConstruction) {
                    const double residents = households[parcel.chunk_index] > 0.0 ?
                        static_cast<double>(utility_world.chunks()[parcel.chunk_index].aggregate().population) *
                            std::max(0.0,body->residential_occupancy) / households[parcel.chunk_index] : 0.0;
                    const double commercial_space = body->commercial_capacity > 0.0 ?
                        body->floor_area * body->use_shares[static_cast<std::size_t>(building::BuildingUse::Commercial)] *
                            std::clamp(body->commercial_occupancy / body->commercial_capacity,0.0,1.0) : 0.0;
                    weight.imports = residents*.18 + std::max(0.0,body->commercial_occupancy)*.35 +
                        std::max(0.0,commercial_space)*.015;
                    weight.exports = std::max(0.0,body->industrial_occupancy);
                }
                weights.push_back(weight);
            }
            (void)visual_goods.set_physical_weights(weights);
        };
        // Invalidate the derived parcel list before development can use a
        // market published against an earlier road or gateway configuration.
        // Existing contracts and the persisted market remain untouched.
        const auto invalidate_stale_regional_construction_access = [&] {
            if (regional_transport.state().connections.empty()) return;
            if (!regional_goods_access_active ||
                regional_goods_cached_generation != regional_goods_gateway_generation ||
                regional_goods_cached_roads != road_source.committed_change_stamp() ||
                regional_goods_cached_routing != routing_install_generation ||
                regional_goods_cached_transport_revision != regional_transport.revision() ||
                routing.revision() != road_source.topology_version())
                parcel_buildings.set_private_development_parcel_access(true,{});
        };
        const auto evaluate_regional_site=[&](int tool,double x,double z,double rotation,
            std::string& reason,std::optional<transport::RegionalTransportFacility>* shore_preview=nullptr){
            using K=transport::RegionalTransportKind;
            if(!transport::regional_placement_tool(tool)) return std::optional<transport::RegionalTransportFacility>{};
            transport::RegionalTransportFacility f;f.kind=static_cast<K>(tool);f.position={x,regional_transport_height(x,z),z};f.rotation=rotation;
            switch(f.kind) {
            case K::BusStop: f.name="バス停 "; break;
            case K::Harbor: f.name="港 "; break;
            case K::Airfield: f.name="飛行場 "; break;
            case K::CargoPort: f.name="コンテナ港 "; break;
            case K::RegionalAirport: f.name="地方空港 "; break;
            }
            f.name+=std::to_string(regional_transport.state().next_id);
            if(tool==0){
                if(!transport::RegionalTransport::snap_bus_stop(road_source,f,18,corridor_runtime.bindings())){
                    reason="交差点から離れた道路の乗降側を選んでください";return std::optional<transport::RegionalTransportFacility>{};
                }
                x=f.position.x;z=f.position.z;
                f.position.y=regional_bus_stop_elevation(f);
                const double longitudinal_x=std::sin(f.rotation),longitudinal_z=std::cos(f.rotation);
                const double curb_x=-longitudinal_z,curb_z=longitudinal_x;
                for(const auto& driveway:city_driveway_accesses) {
                    if(driveway.segment_id!=f.bus_curb.segment)continue;
                    const double dx=driveway.center.x-f.bus_curb.center_x,dz=driveway.center.y-f.bus_curb.center_z;
                    if(dx*curb_x+dz*curb_z>0 &&
                        std::abs(dx*longitudinal_x+dz*longitudinal_z)<driveway.width*.5+5.5) {
                        reason="車の出入口から離して配置してください";return std::optional<transport::RegionalTransportFacility>{};
                    }
                }
                if(parcel_buildings.occupied_footprint_intersects(transport::regional_transport_footprint(f))){reason="建物のない歩道を選んでください";return std::optional<transport::RegionalTransportFacility>{};}
            }
            if(tool!=0 && f.kind!=K::CargoPort) {
                const auto entrance=transport::regional_road_entrance(f);
                if(!transport::RegionalTransport::road_access(road_source,entrance.x,entrance.z,
                        transport::regional_road_access_radius(f.kind))) {
                    reason=tool<=2?"道路のそばに配置してください":"施設の入口を道路のそばに配置してください";
                    return std::optional<transport::RegionalTransportFacility>{};
                }
            }
            if(tool==1){
                const transport::OutsideConnection* sea=nullptr;
                for(const auto& p:regional_transport.state().connections)if(p.enabled&&p.kind==transport::OutsideConnectionKind::Sea&&(!sea||std::hypot(p.position.x-x,p.position.z-z)<std::hypot(sea->position.x-x,sea->position.z-z)))sea=&p;
                if(!sea){reason="この地域には海の外部接続がありません";return std::optional<transport::RegionalTransportFacility>{};}
                if(f.position.y>sea->position.y+5||f.position.y<sea->position.y-2){reason="港は道路のある水際に配置してください";return std::optional<transport::RegionalTransportFacility>{};}
                f.rotation=std::atan2(sea->position.x-x,sea->position.z-z);f.position.y=sea->position.y+.4;
                if(!transport::harbor_water_path(f.position,sea->position,regional_transport_water)){reason="港から外部航路まで水面がつながっていません";return std::optional<transport::RegionalTransportFacility>{};}
            }else if(f.kind==K::CargoPort){
                bool has_sea=false;
                for(const auto& p:regional_transport.state().connections)if(p.enabled&&p.kind==transport::OutsideConnectionKind::Sea){has_sea=true;break;}
                if(!has_sea){reason="この地域には海の外部接続がありません";return std::optional<transport::RegionalTransportFacility>{};}
                const auto sea=std::find_if(regional_transport.state().connections.begin(),regional_transport.state().connections.end(),
                    [&](const auto& p){return p.enabled&&p.kind==transport::OutsideConnectionKind::Sea&&
                        transport::cargo_port_water_path(f,p.position,regional_transport_water);});
                if(sea==regional_transport.state().connections.end()) {
                    reason="クレーン側を水面に向け、船が外部航路へ出られる岸に配置してください";
                    return std::optional<transport::RegionalTransportFacility>{};
                }
                double deck=sea->position.y+1.15;
                int dry_samples=0;
                for(double dx=-transport::cargo_port_half_quay_length;dx<=transport::cargo_port_half_quay_length;dx+=12.0)
                    for(double dz:{-90.0,-75.0,-60.0,-45.0,-30.0,-22.0}) {
                        const auto p=transport::regional_local_point(f,dx,dz);
                        const double ground=regional_transport_height(p.x,p.z);
                        if(!std::isfinite(ground)||ground>sea->position.y+6.5) {
                            reason="岸壁の陸側に幅240m・奥行90mの平坦な敷地が必要です";
                            return std::optional<transport::RegionalTransportFacility>{};
                        }
                        const bool wet=static_cast<bool>(regional_transport_water(p.x,p.z));
                        const bool require_dry=(dz<=-60.0&&std::abs(dx)<=48.0)||(dz==-90.0&&std::abs(dx)<=72.0);
                        if(wet && (require_dry || ground<sea->position.y-6.0)) {
                            reason="岸壁の陸側に幅240m・奥行90mの平坦な敷地が必要です";
                            return std::optional<transport::RegionalTransportFacility>{};
                        }
                        if(!wet) ++dry_samples;
                        deck=std::max(deck,ground+.08);
                    }
                if(dry_samples==0) {
                    reason="岸壁の陸側に幅240m・奥行90mの平坦な敷地が必要です";
                    return std::optional<transport::RegionalTransportFacility>{};
                }
                f.position.y=deck;
                if(shore_preview && !*shore_preview) *shore_preview=f;
                const auto entrance=transport::regional_road_entrance(f);
                if(!transport::RegionalTransport::road_access(road_source,entrance.x,entrance.z,
                        transport::regional_road_access_radius(f.kind))) {
                    reason="施設の入口を道路のそばに配置してください";
                    return std::optional<transport::RegionalTransportFacility>{};
                }
            }else if(transport::regional_is_airport(f.kind)){
                if(std::none_of(regional_transport.state().connections.begin(),regional_transport.state().connections.end(),[](const auto& p){return p.enabled&&p.kind==transport::OutsideConnectionKind::Air;})){reason="この地域には空の外部接続がありません";return std::optional<transport::RegionalTransportFacility>{};}
                if(f.kind==K::Airfield) {
                    for(double dx:{-15.0,0.0,30.0,60.0})for(double dz:{-160.0,-80.0,0.0,80.0,160.0}){
                        const auto p=transport::regional_local_point(f,dx,dz);
                        if(regional_transport_water(p.x,p.z)||std::abs(regional_transport_height(p.x,p.z)-f.position.y)>1.2){reason="飛行場には幅85m・長さ320mの平坦な陸地が必要です";return std::optional<transport::RegionalTransportFacility>{};}
                    }
                } else {
                    double lowest=f.position.y, highest=f.position.y;
                    for(double dx=-25;dx<=150;dx+=12.5)
                        for(double dz=-transport::regional_airport_half_runway_length;
                            dz<=transport::regional_airport_half_runway_length;dz+=16.0) {
                            const auto p=transport::regional_local_point(f,dx,dz);
                            const double ground=regional_transport_height(p.x,p.z);
                            if(!std::isfinite(ground)||regional_transport_water(p.x,p.z)) {
                                reason="地方空港には幅175m・長さ640mの平坦な陸地が必要です";
                                return std::optional<transport::RegionalTransportFacility>{};
                            }
                            lowest=std::min(lowest,ground);highest=std::max(highest,ground);
                        }
                    if(highest-lowest>1.2) {
                        reason="地方空港には幅175m・長さ640mの平坦な陸地が必要です";
                        return std::optional<transport::RegionalTransportFacility>{};
                    }
                    f.position.y=highest;
                }
            }
            const auto site=transport::regional_transport_footprint(f);
            const auto obstacles=placement_obstacles();
            if(app::regional_site_overlaps_obstacles(site,obstacles)) {
                reason="ほかの施設と重ならない敷地を選んでください";return std::optional<transport::RegionalTransportFacility>{};
            }
            for(const auto& prop:placed_props) {
                const auto size=world::prop_footprint(prop.kind);
                if(building::parcel_footprints_overlap(site,{prop.x,prop.z,size[0],size[1],prop.rotation})) {
                    reason="配置済みの小物と重なっています";return std::optional<transport::RegionalTransportFacility>{};
                }
            }
            if(tool!=0) {
                if(parcel_buildings.occupied_footprint_intersects(site)){reason="建物のない敷地を選んでください";return std::optional<transport::RegionalTransportFacility>{};}
                if(app::regional_site_intersects_roads(site,road_source,corridor_runtime.bindings())) {
                    reason="道路を塞がない敷地を選んでください";return std::optional<transport::RegionalTransportFacility>{};
                }
                if(app::regional_site_intersects_rail(site,rail_network.nodes(),rail_network.edges(),terrain_heightfield)) {
                    reason="線路を塞がない敷地を選んでください";return std::optional<transport::RegionalTransportFacility>{};
                }
            }
            reason.clear();return std::optional{f};
        };
        const auto regional_transport_site=[&](int tool,double x,double z,std::string& reason,bool allow_snap=true){
            using K=transport::RegionalTransportKind;
            regional_transport_snapped_preview.reset();
            if(tool!=static_cast<int>(K::CargoPort) || !allow_snap) {
                return evaluate_regional_site(tool,x,z,regional_transport_rotation,reason);
            }
            if(regional_transport_rotation_manual) {
                if(auto exact=evaluate_regional_site(tool,x,z,regional_transport_rotation,reason,&regional_transport_snapped_preview)) {
                    regional_transport_effective_rotation=exact->rotation;
                    return exact;
                }
            }
            std::vector<double> candidate_angles;
            double mid_x=x, mid_z=z;
            bool has_shore_mid=false;
            if(regional_transport_rotation_manual) {
                candidate_angles.push_back(regional_transport_rotation);
            } else {
                double wet_x=0,wet_z=0,dry_x=0,dry_z=0;
                int wet_n=0,dry_n=0;
                for(int ix=-4;ix<=4;++ix)for(int iz=-4;iz<=4;++iz) {
                    const double sx=x+ix*18.0, sz=z+iz*18.0;
                    if(regional_transport_water(sx,sz)){wet_x+=sx;wet_z+=sz;++wet_n;}
                    else if(std::isfinite(regional_transport_height(sx,sz))){dry_x+=sx;dry_z+=sz;++dry_n;}
                }
                if(wet_n>0 && dry_n>0) {
                    wet_x/=wet_n;wet_z/=wet_n;dry_x/=dry_n;dry_z/=dry_n;
                    const double dx=wet_x-dry_x,dz=wet_z-dry_z;
                    if(std::hypot(dx,dz)>1e-3) {
                        const double shore_rot=std::atan2(dx,dz);
                        mid_x=(wet_x+dry_x)*0.5;mid_z=(wet_z+dry_z)*0.5;
                        has_shore_mid=true;
                        for(double delta:{0.0,0.2617993877991494,-0.2617993877991494,0.5235987755982988,-0.5235987755982988})
                            candidate_angles.push_back(std::remainder(shore_rot+delta,2.0*std::numbers::pi));
                    }
                }
                if(candidate_angles.empty()) candidate_angles.push_back(regional_transport_rotation);
            }
            std::optional<transport::RegionalTransportFacility> best_shore_preview;
            std::string best_shore_reason;
            double best_preview_dist=std::numeric_limits<double>::infinity();
            for(const double rot:candidate_angles) {
                const double nx=std::sin(rot), nz=std::cos(rot);
                const double base_d=has_shore_mid ? std::clamp((mid_x-x)*nx+(mid_z-z)*nz,-48.0,48.0) : 0.0;
                for(double offset:{0.0,8.0,-8.0,16.0,-16.0,24.0,-24.0,32.0,-32.0,40.0,-40.0,48.0,-48.0,56.0,-56.0,64.0,-64.0}) {
                    const double d=base_d+offset;
                    const double cx=x+nx*d, cz=z+nz*d;
                    if(!regional_transport_water(cx+nx*16.0,cz+nz*16.0) || regional_transport_water(cx-nx*90.0,cz-nz*90.0)) continue;
                    std::string local_reason;
                    std::optional<transport::RegionalTransportFacility> shore_hit;
                    if(auto candidate=evaluate_regional_site(tool,cx,cz,rot,local_reason,&shore_hit)) {
                        regional_transport_effective_rotation=candidate->rotation;
                        return candidate;
                    }
                    if(shore_hit) {
                        const double dist=std::hypot(cx-x,cz-z);
                        if(dist<best_preview_dist) {
                            best_preview_dist=dist;
                            best_shore_preview=shore_hit;
                            best_shore_reason=local_reason;
                        }
                    }
                }
            }
            if(best_shore_preview) {
                regional_transport_snapped_preview=best_shore_preview;
                if(!regional_transport_rotation_manual) regional_transport_effective_rotation=best_shore_preview->rotation;
                reason=best_shore_reason;
                return std::optional<transport::RegionalTransportFacility>{};
            }
            return evaluate_regional_site(tool,x,z,regional_transport_rotation_manual?regional_transport_rotation:candidate_angles.front(),reason);
        };
        regional_history_site_available = [&](const transport::RegionalTransportFacility& saved,std::string& reason) {
            const auto previous_rotation = regional_transport_rotation;
            struct RotationGuard {
                double& target;
                double previous;
                ~RotationGuard() { target = previous; }
            } restore_rotation{regional_transport_rotation,previous_rotation};
            regional_transport_rotation = saved.rotation;
            const auto click_x=saved.kind==transport::RegionalTransportKind::BusStop && saved.bus_curb.segment ?
                std::lerp(saved.bus_curb.center_x,saved.position.x,.6) : saved.position.x;
            const auto click_z=saved.kind==transport::RegionalTransportKind::BusStop && saved.bus_curb.segment ?
                std::lerp(saved.bus_curb.center_z,saved.position.z,.6) : saved.position.z;
            const auto site = regional_transport_site(static_cast<int>(saved.kind),
                click_x,click_z,reason,false);
            if (!site) return false;
            if (std::hypot(site->position.x-saved.position.x,site->position.z-saved.position.z)>.01 ||
                std::abs(site->position.y-saved.position.y)>.01 ||
                std::abs(std::remainder(site->rotation-saved.rotation,2.0*std::numbers::pi))>.001) {
                reason="道路・水面・地形が変わったため元の場所には復元できません";
                return false;
            }
            return true;
        };
        const auto regional_transport_click=[&](double x,double z){
            if(regional_transport_tool==3){
                const transport::RegionalTransportFacility* nearest=nullptr;double distance=15;
                for(const auto& f:regional_transport.state().facilities)if(f.kind==transport::RegionalTransportKind::BusStop){const auto d=std::hypot(f.position.x-x,f.position.z-z);if(d<distance){nearest=&f;distance=d;}}
                if(!nearest){regional_transport_status="停車するバス停を順に選んでください";return;}
                if(std::find(pending_bus_stops.begin(),pending_bus_stops.end(),nearest->id)==pending_bus_stops.end())pending_bus_stops.push_back(nearest->id);
                regional_transport_status=std::to_string(pending_bus_stops.size())+" 停留所を選択。開業ボタンで運行を開始します";
            }else if(transport::regional_placement_tool(regional_transport_tool)){
                auto site=regional_transport_site(regional_transport_tool,x,z,regional_transport_status);if(!site)return;
                auto candidate=regional_transport.state();site->id=candidate.next_id++;candidate.facilities.push_back(*site);
                if(!transport::valid_regional_transport_state(candidate)){regional_transport_status="交通施設の建設上限です";return;}
                const auto cost=transport::RegionalTransport::construction_cost(site->kind)*game_session.difficulty_config().construction_cost_multiplier;
                auto history_before=capture_infrastructure_history(false,true);
                if(!visual_finance.record_capital_expenditure(cost,"交通施設")){regional_transport_status="建設資金が足りません";return;}
                (void)regional_transport.restore(candidate);
                // The underlying zoning remains player's data; remove only
                // candidate parcels now occupied by the new physical site.
                (void)refresh_zoned_parcels(ParcelRefresh::ZoningEdit);
                push_regional_transport_history(std::move(history_before));
                const auto id=site->id;regional_transport_selected=id;
                regional_transport_status=id?site->name+" を建設しました":"交通施設を建設できませんでした";refresh_regional_transport(true);
            }
        };
        const auto append_regional_transport_snapshot=[&](auto& snapshot){
            snapshot<<",\"regionalTransport\":{\"tool\":"<<regional_transport_tool<<",\"selected\":"<<regional_transport_selected
                <<",\"status\":\""<<json_escape(regional_transport_status)<<"\",\"journeys\":"<<regional_transport.state().passenger_journeys
                <<",\"arrivals\":"<<regional_transport.state().external_arrivals
                <<",\"costs\":{\"busStop\":"<<transport::RegionalTransport::construction_cost(transport::RegionalTransportKind::BusStop)*game_session.difficulty_config().construction_cost_multiplier
                <<",\"harbor\":"<<transport::RegionalTransport::construction_cost(transport::RegionalTransportKind::Harbor)*game_session.difficulty_config().construction_cost_multiplier
                <<",\"airfield\":"<<transport::RegionalTransport::construction_cost(transport::RegionalTransportKind::Airfield)*game_session.difficulty_config().construction_cost_multiplier
                <<",\"cargoPort\":"<<transport::RegionalTransport::construction_cost(transport::RegionalTransportKind::CargoPort)*game_session.difficulty_config().construction_cost_multiplier
                <<",\"regionalAirport\":"<<transport::RegionalTransport::construction_cost(transport::RegionalTransportKind::RegionalAirport)*game_session.difficulty_config().construction_cost_multiplier<<"},\"pendingStops\":[";
            for(std::size_t i=0;i<pending_bus_stops.size();++i){if(i)snapshot<<',';snapshot<<pending_bus_stops[i];}
            snapshot<<"],\"connections\":[";bool comma=false;
            for(const auto& p:regional_transport.state().connections){if(comma)snapshot<<',';comma=true;snapshot<<"{\"id\":"<<p.id<<",\"kind\":"<<static_cast<int>(p.kind)<<",\"name\":\""<<json_escape(p.name)<<"\",\"x\":"<<p.position.x<<",\"z\":"<<p.position.z<<",\"connected\":"<<(regional_transport.connection_reachable(p.id)?"true":"false")<<'}';}
            const auto diagnostic=[&](std::uint64_t id,std::optional<bool> physical_connection=std::nullopt){const auto s=std::find_if(regional_transport.services().begin(),regional_transport.services().end(),[&](const auto& v){return v.id==id;});snapshot<<",\"connected\":"<<(physical_connection.value_or(s!=regional_transport.services().end()&&s->connected)?"true":"false");if(s!=regional_transport.services().end())snapshot<<",\"passengersPerHour\":"<<s->passengers_per_hour<<",\"monthlyRevenue\":"<<s->monthly_revenue<<",\"monthlyCost\":"<<s->monthly_cost*game_session.difficulty_config().maintenance_cost_multiplier;};
            snapshot<<"],\"facilities\":[";comma=false;for(const auto& f:regional_transport.state().facilities){if(comma)snapshot<<',';comma=true;snapshot<<"{\"id\":"<<f.id<<",\"kind\":"<<static_cast<int>(f.kind)<<",\"name\":\""<<json_escape(f.name)<<"\",\"x\":"<<f.position.x<<",\"z\":"<<f.position.z;diagnostic(f.id);snapshot<<'}';}
            snapshot<<"],\"lines\":[";comma=false;for(const auto& l:regional_transport.state().lines){if(comma)snapshot<<',';comma=true;snapshot<<"{\"id\":"<<l.id<<",\"name\":\""<<json_escape(l.name)<<"\",\"buses\":"<<l.buses<<",\"enabled\":"<<(l.enabled?"true":"false")<<",\"passengers\":"<<l.passengers<<",\"stops\":[";for(std::size_t i=0;i<l.stops.size();++i){if(i)snapshot<<',';snapshot<<l.stops[i];}snapshot<<']';diagnostic(l.id,regional_transport.route(l.id)&&regional_transport.route(l.id)->connected);snapshot<<'}';}
            snapshot<<"]}";
        };
