        if (city_systems_self_test) {
            const auto require_city=[](bool condition,const char* message) {
                if(!condition) throw std::runtime_error(message);
            };
            const auto send_city_command=[&](std::string message) {
                auto validated = ui::validate_web_message(message);
                require_city(validated.command.has_value(),"city systems test command rejected");
                require_city(web_ui_messages.push(std::move(*validated.command)),"city systems test command queue full");
                process_web_ui_messages();
            };
            send_city_command(R"({"type":"regionalNetwork","action":"create","name":"東市"})");
            require_city(city_systems->regional.municipalities().size()==2U,"municipality creation failed");
            send_city_command(R"({"type":"regionalNetwork","action":"assignChunk","chunk":0,"municipality":2})");
            send_city_command(R"({"type":"regionalNetwork","action":"tax","municipality":2,"propertyTaxRate":0.025,"incomeTaxRate":0.012,"salesTaxRate":0.008})");
            send_city_command(R"({"type":"regionalNetwork","action":"agreement","first":1,"second":2,"service":1,"costShareFirst":0.3})");
            send_city_command(R"({"type":"cityNetworks","action":"policy","freightRoadAllocation":0.25,"freightRailAllocation":0.65})");
            require_city(city_systems->regional.chunk_municipalities()[0]==2U &&
                city_systems->regional.agreements().size()==1U,"municipality commands did not reach native state");
            bool freight_command_verified=false;
            const auto passenger_source=std::find_if(rail_network.services().begin(),rail_network.services().end(),
                [](const auto& service){return service.type!=rail::RailServiceType::Freight;});
            if(passenger_source!=rail_network.services().end()) {
                const auto source_id=passenger_source->id;
                send_city_command("{\"type\":\"railService\",\"action\":\"addType\",\"serviceId\":"+
                    std::to_string(source_id)+",\"serviceType\":\"Freight\"}");
                const auto freight_service=std::find_if(rail_network.services().begin(),rail_network.services().end(),
                    [](const auto& service){return service.type==rail::RailServiceType::Freight;});
                require_city(freight_service!=rail_network.services().end(),"native freight variant creation failed");
                const auto freight_id=freight_service->id;
                for(const auto* action:{"trainsetsUp","start"})
                    send_city_command("{\"type\":\"railService\",\"action\":\""+std::string(action)+
                        "\",\"serviceId\":"+std::to_string(freight_id)+"}");
                const auto active_freight=std::find_if(rail_network.services().begin(),rail_network.services().end(),
                    [freight_id](const auto& service){return service.id==freight_id;});
                require_city(active_freight!=rail_network.services().end() && active_freight->assigned_trainsets>0U &&
                    active_freight->state==rail::RailOperatingState::Active,"native freight service commissioning failed");
                freight_command_verified=true;
            }
            const auto before_cash=visual_finance.cash_balance();
            construction_anarchy=true;
            std::vector<std::uint64_t> telecom_nodes;
            for(unsigned i=0;i<3U;++i) {
                const auto kind=static_cast<ui::UtilityFacilityKind>(static_cast<unsigned>(ui::UtilityFacilityKind::RadioMast)+i);
                const auto spec=utility_facility_gameplay_spec(kind);
                const auto before=utility_facility_placements.size();
                player_commands.enqueue(ui::PlaceUtilityFacilityCommand{kind,400.0+static_cast<double>(i)*80.0,100.0,0.0,spec.capacity});
                process_player_commands();
                require_city(utility_facility_placements.size()==before+1U,"native telecom facility placement failed");
                telecom_nodes.push_back(utility_facility_placements.back().id);
            }
            require_city(visual_finance.cash_balance()<before_cash,"telecom construction was not charged");
            require_city(power_loop.facility_demands().size()==3U,"paused placement did not create telecom power demands");
            // Test electrical operation against a real native source; these
            // explicit test lines stay solely in the isolated test profile.
            if(power_network.generators().empty()) {
                require_city(power_network.add_generator({next_utility_record_id++,telecom_nodes.front(),
                    power::PowerGeneratorType::Generic,1000.0,true}),"test power source failed");
            }
            const auto source=power_network.generators().front().node;
            for(auto node:telecom_nodes) if(node!=source)
                require_city(power_network.add_line({next_utility_pipe_id++,source,node,1000.0,true,true}),"test telecom power connection failed");
            prepare_telecom_power_loads();
            (void)power_loop.update(utility_tick,true);
            require_city(power_loop.facility_demands().size()==3U,"telecom loads missing");
            city_services_last_update=UINT64_MAX; update_city_services();
            require_city(city_systems->telecom.total_capacity>0.0,"powered telecom network has no capacity");
            const auto& mapping=city_transport_mapping();
            refresh_rail_demand();
            (void)city_systems->networks.tick(utility_tick,utility_world,visual_economy,rail_network,routing,mapping,
                visual_goods.gateways(),visual_transport.congestion_metrics().max_volume_capacity);
            (void)visual_development.plan_parcels(utility_tick,parcel_buildings,parcel_development_inputs);
            require_city(visual_development.validate_invariants(),"parcel planner state invalid");
            // Cities-style painting through the real brush path: a stroke on
            // unpainted land founds a town that owns the parcels under it, undo
            // dissolves it, and a repainted town survives the save round trip.
            send_city_command(R"({"type":"municipalityBrush","active":true,"mode":"paint","radius":64,"target":0})");
            require_city(municipal_brush.active && city_systems->brush.active,"municipality brush did not activate");
            const auto unpainted=std::find_if(parcel_buildings.parcels().begin(),parcel_buildings.parcels().end(),[&](const auto& parcel) {
                return city_systems->territory.owner_at(parcel.footprint.center_x,parcel.footprint.center_z,0U)==0U;});
            std::optional<std::size_t> painted_index;
            regional::MunicipalityId kept_town=0U;
            if(unpainted!=parcel_buildings.parcels().end()) {
                painted_index=static_cast<std::size_t>(unpainted-parcel_buildings.parcels().begin());
                const auto x=unpainted->footprint.center_x, z=unpainted->footprint.center_z;
                const auto towns_before=city_systems->regional.municipalities().size();
                const auto paint_stroke=[&] {
                    begin_municipal_stroke(x,z,false);
                    (void)continue_municipal_stroke(x+48.0,z);
                    finish_municipal_stroke();
                    return city_systems->regional.municipalities().back().id;
                };
                const auto founded=paint_stroke();
                require_city(city_systems->regional.municipalities().size()==towns_before+1U,"painting unpainted land did not found a municipality");
                require_city(parcel_buildings.parcels()[*painted_index].municipality==founded,"painted parcel did not change owner");
                require_city(std::any_of(city_systems->label_anchors.begin(),city_systems->label_anchors.end(),
                    [&](const auto& anchor){return anchor.municipality==founded;}),"painted municipality has no map label");
                send_city_command(R"({"type":"municipalityHistory","action":"undo"})");
                require_city(!city_systems->regional.find_municipality(founded) &&
                    parcel_buildings.parcels()[*painted_index].municipality==default_municipality(),"undo did not dissolve the founded municipality");
                kept_town=paint_stroke();
                send_city_command("{\"type\":\"selectMunicipality\",\"municipality\":"+std::to_string(kept_town)+"}");
            }
            send_city_command(R"({"type":"municipalityBrush","active":false})");
            require_city(!municipal_brush.active,"municipality brush did not close");
            const auto saved=capture_city_state();
            const auto path=runtime_paths.user_data_root/"city-systems-self-test.mplxsave";
            std::string save_error;
            const bool saved_ok=shipping::save_city(path,saved,{},&save_error);
            require_city(saved_ok,save_error.c_str());
            shipping::CitySaveState loaded;
            const bool loaded_ok=shipping::load_city(path,loaded,&save_error);
            require_city(loaded_ok,save_error.c_str());
            require_city(loaded.world.has_city_systems && loaded.world.has_utility_facilities,"new systems missing from city container");
            require_city(persistence::encode_city_systems(saved.world.city_systems)==
                persistence::encode_city_systems(loaded.world.city_systems),"city container changed integrated simulation state");
            require_city(loaded.world.utility_facilities.placements.size()==saved.world.utility_facilities.placements.size(),"telecom placements lost on save");
            app::CitySystemsRuntime reopened(utility_world.chunks().size());
            require_city(reopened.restore(loaded.world.city_systems,&save_error),"city systems restore failed");
            require_city(reopened.regional.agreements().size()==1U && reopened.networks.policy().freight_rail_allocation==.65,
                "saved policies or agreements lost");
            const bool restored_ok=restore_city_state(loaded,&save_error);
            require_city(restored_ok,save_error.c_str());
            require_city(power_loop.facility_demands().size()==3U,"paused load lost telecom power demands");
            require_city(loaded.world.has_municipal_territory &&
                loaded.world.municipal_territory.cells==saved.world.municipal_territory.cells &&
                city_systems->territory.cells()==saved.world.municipal_territory.cells,"painted territory lost on save");
            if(painted_index) require_city(parcel_buildings.parcels()[*painted_index].municipality==kept_town,
                "painted parcel owner lost on load");
            require_city(city_systems->telecom.total_capacity>0.0,"paused load did not restore telecom service");
            std::ofstream proof(runtime_paths.user_data_root/"city-systems-self-test.json");
            proof<<"{\"status\":\"PASS\",\"nativeCommands\":true,\"telecomPlacements\":3,\"electricalLoads\":3,\"cityContainerRoundTrip\":true"
                <<",\"freightCommand\":"<<(freight_command_verified ? "true" : "false")
                <<",\"territoryCells\":"<<city_systems->territory.size()<<",\"paintedParcel\":"<<(painted_index ? "true" : "false")
                <<city_systems->snapshot_json(utility_world,visual_development.units())<<'}';
            core::log(core::LogLevel::Info,"City systems native integration self-test PASS");
            return 0;
        }
