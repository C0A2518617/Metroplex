                if (*type == "regionalTransport") {
                    const auto action=message.string("action").value_or("");
                    const auto id=static_cast<std::uint64_t>(message.number("id").value_or(0));
                    if(action=="busStop"||action=="harbor"||action=="airfield"||action=="line"||
                            action=="cargoPort"||action=="regionalAirport") {
                        clear_player_views();player_ui.screen=ui::UiScreen::City;player_ui.category=ui::BuildCategory::Rail;
                        player_ui.tool=ui::PlayerTool::Select;player_ui.active_option=ui::UiControlId::CaptureOnly;
                        terrain_tool_mode=TerrainToolMode::None;player_ui.context_panel_open=false;
                        if(action=="cargoPort")regional_transport_tool=static_cast<int>(transport::RegionalTransportKind::CargoPort);
                        else if(action=="regionalAirport")regional_transport_tool=static_cast<int>(transport::RegionalTransportKind::RegionalAirport);
                        else regional_transport_tool=action=="busStop"?0:action=="harbor"?1:action=="airfield"?2:3;
                        regional_transport_rotation_manual=false;
                        regional_transport_effective_rotation=regional_transport_rotation;
                        regional_transport_snapped_preview.reset();
                        regional_transport_status=regional_transport_tool==3?"停車するバス停を順に選んでください":"道路の近くに配置してください";
                    }else if(action=="finish") {
                        auto history_before=capture_infrastructure_history(false,true);
                        std::string reason;const auto line=regional_transport.add_line("バス路線 "+std::to_string(regional_transport.state().lines.size()+1),pending_bus_stops,road_source,&reason,corridor_runtime.bindings());
                        regional_transport_status=line?"バスの運行を開始しました":reason;
                        if(line){push_regional_transport_history(std::move(history_before));pending_bus_stops.clear();regional_transport_tool=-1;regional_transport_selected=line;}
                    }else if(action=="back") {if(!pending_bus_stops.empty())pending_bus_stops.pop_back();}
                    else if(action=="cancel") {clear_player_views();player_ui.tool=ui::PlayerTool::Inspect;}
                    else if(action=="rotate") {
                        const double increment=regional_transport_tool==static_cast<int>(transport::RegionalTransportKind::CargoPort)?
                            std::numbers::pi/12:std::numbers::pi/2;
                        if(!regional_transport_rotation_manual) {
                            regional_transport_rotation=regional_transport_effective_rotation;
                            regional_transport_rotation_manual=true;
                        }
                        regional_transport_rotation=std::remainder(regional_transport_rotation+increment,2*std::numbers::pi);
                        regional_transport_effective_rotation=regional_transport_rotation;
                    }
                    else if(action=="select") {
                        regional_transport_selected=id;
                        if(const auto* f=regional_transport.facility(id)){camera.center_x=f->position.x;camera.center_y=f->position.z;}
                        else for(const auto& p:regional_transport.state().connections)if(p.id==id){camera.center_x=p.position.x;camera.center_y=p.position.z;break;}
                    }else if(action=="remove") {
                        auto history_before=capture_infrastructure_history(false,true);
                        const bool removed_facility=regional_transport.remove_facility(id);
                        const bool removed=removed_facility||regional_transport.remove_line(id);
                        if(removed_facility)(void)refresh_zoned_parcels(ParcelRefresh::ZoningEdit);
                        if(removed)push_regional_transport_history(std::move(history_before));
                        regional_transport_status=removed?"交通施設・路線を撤去しました":"対象が見つかりません";regional_transport_selected=0;
                    }else if(action=="rename") (void)regional_transport.rename(id,message.string("name").value_or(""));
                    else if(action=="buses") (void)regional_transport.set_line_buses(id,static_cast<std::uint32_t>(message.number("buses").value_or(2)));
                    else if(action=="toggle") (void)regional_transport.set_line_enabled(id,message.boolean("enabled").value_or(true));
                    refresh_regional_transport(true);preview_upload_required=true;last_ui_build_time=std::chrono::steady_clock::time_point::min();
                    continue;
                }
                if (*type == "municipalityBrush") {
                    if (!message.boolean("active").value_or(false)) {
                        finish_municipal_stroke();
                        municipal_brush.active=false; municipal_brush.hover.reset();
                        city_systems->brush.active=false;
                        preview_upload_required=true;
                        continue;
                    }
                    if (!municipal_brush.active) clear_player_views();
                    municipal_brush.active=true;
                    if (const auto mode=message.string("mode")) municipal_brush.erase=*mode=="erase";
                    if (const auto radius=message.number("radius")) municipal_brush.radius=std::clamp(*radius,8.0,256.0);
                    if (const auto target=message.number("target")) municipal_brush.target=static_cast<regional::MunicipalityId>(*target);
                    terrain_tool_mode=TerrainToolMode::None;
                    player_ui.screen=ui::UiScreen::City;
                    // Territory painting owns world input and its own tray.
                    // Do not retain the preceding road option/context: the
                    // native snapshot would otherwise expose road controls
                    // when the player paints over an existing road.
                    player_ui.category=ui::BuildCategory::Data;
                    player_ui.tool=ui::PlayerTool::Select;
                    player_ui.active_option=ui::UiControlId::CaptureOnly;
                    player_ui.context_panel_open=false;
                    player_ui.data_panel_open=false;
                    city_systems->brush={true,municipal_brush.erase,!municipal_undo.empty(),municipal_brush.radius,municipal_brush.target};
                    preview_upload_required=true;
                    continue;
                }
                if (*type == "municipalityHistory") {
                    (void)undo_municipal_stroke();
                    preview_upload_required=true;
                    continue;
                }
                if (*type == "selectMunicipality") {
                    const auto id=static_cast<regional::MunicipalityId>(message.number("municipality").value_or(0));
                    if (city_systems->regional.find_municipality(id)) {
                        player_ui.tool=ui::PlayerTool::Inspect;
                        world_selection.select({ui::SelectionKind::Municipality,id,0U});
                        player_ui.context_panel_open=true;
                        last_ui_build_time=std::chrono::steady_clock::time_point::min();
                    }
                    continue;
                }
                if (*type == "cityNetworks") {
                    const simulation::CityNetworkPolicy policy{
                        message.number("freightRoadAllocation").value_or(-1.0),
                        message.number("freightRailAllocation").value_or(-1.0)};
                    city_systems->status=city_systems->networks.set_policy(policy) ?
                        "貨物に割り当てる道路・鉄道容量を変更しました" : "容量配分を変更できませんでした";
                    continue;
                }
                if (*type == "regionalNetwork") {
                    const auto action=message.string("action").value_or("");
                    const auto municipality=static_cast<std::uint32_t>(message.number("municipality").value_or(0));
                    bool changed=false;
                    if(action=="create" && city_systems->regional.municipalities().size()<256U)
                        changed=city_systems->regional.create_municipality(message.string("name").value_or(""))!=0U;
                    else if(action=="rename")
                        changed=city_systems->regional.rename_municipality(municipality,message.string("name").value_or(""));
                    else if(action=="assignChunk") {
                        const auto chunk=static_cast<std::uint32_t>(message.number("chunk").value_or(0));
                        // Painted territory is authoritative: assigning a chunk paints
                        // its lots so the next ownership derivation keeps them.
                        changed=chunk<city_systems->regional.chunk_municipalities().size() &&
                            city_systems->regional.find_municipality(municipality);
                        if(changed) {
                            for(const auto& parcel:parcel_buildings.parcels_for_chunk(chunk)) {
                                const auto& p=parcel.footprint;
                                (void)city_systems->territory.paint_segment(p.center_x,p.center_z,p.center_x,p.center_z,
                                    std::max(p.width,p.depth)*.5,municipality==default_municipality() ? 0U : municipality);
                            }
                            changed=city_systems->regional.assign_chunk(chunk,municipality);
                            (void)parcel_buildings.assign_chunk_municipality(chunk,municipality);
                        }
                    } else if(action=="tax")
                        changed=city_systems->regional.set_tax_rates(municipality,
                            message.number("propertyTaxRate").value_or(-1),
                            message.number("incomeTaxRate").value_or(-1),
                            message.number("salesTaxRate").value_or(-1));
                    else if(action=="agreement" && city_systems->regional.agreements().size()<1024U)
                        changed=city_systems->regional.add_agreement({city_systems->regional.next_agreement_id(),
                            static_cast<std::uint32_t>(message.number("first").value_or(0)),
                            static_cast<std::uint32_t>(message.number("second").value_or(0)),
                            static_cast<regional::SharedServiceKind>(static_cast<unsigned>(message.number("service").value_or(0))),
                            message.number("costShareFirst").value_or(.5),true});
                    else if(action=="remove" && municipality!=default_municipality() &&
                        city_systems->regional.find_municipality(municipality)) {
                        // Undo entries naming the removed town then restore unpainted land.
                        (void)city_systems->territory.reassign(municipality,0U);
                        changed=city_systems->regional.remove_municipality(municipality);
                        if(changed) apply_municipal_territory();
                    }
                    else if(action=="removeAgreement")
                        changed=city_systems->regional.remove_agreement(static_cast<std::uint64_t>(message.number("id").value_or(0)));
                    city_systems->status=changed ? "自治体の設定を更新しました" : "自治体の設定を更新できませんでした";
                    if(changed) {city_services_last_update=UINT64_MAX;refresh_regional_tax_inputs();update_city_services();}
                    continue;
                }
