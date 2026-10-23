                if (*type == "municipalityBrush") {
                    if (!ui::validate_web_message(message).accepted) continue;
                    if (!web_json_bool(message,"active").value_or(false)) {
                        finish_municipal_stroke();
                        municipal_brush.active=false; municipal_brush.hover.reset();
                        city_systems->brush.active=false;
                        preview_upload_required=true;
                        continue;
                    }
                    if (!municipal_brush.active) clear_player_views();
                    municipal_brush.active=true;
                    if (const auto mode=web_json_string(message,"mode")) municipal_brush.erase=*mode=="erase";
                    if (const auto radius=web_json_number(message,"radius")) municipal_brush.radius=std::clamp(*radius,8.0,256.0);
                    if (const auto target=web_json_number(message,"target")) municipal_brush.target=static_cast<regional::MunicipalityId>(*target);
                    terrain_tool_mode=TerrainToolMode::None;
                    player_ui.screen=ui::UiScreen::City;
                    player_ui.tool=ui::PlayerTool::Select;
                    player_ui.context_panel_open=true;
                    city_systems->brush={true,municipal_brush.erase,!municipal_undo.empty(),municipal_brush.radius,municipal_brush.target};
                    preview_upload_required=true;
                    continue;
                }
                if (*type == "municipalityHistory") {
                    if (!ui::validate_web_message(message).accepted) continue;
                    (void)undo_municipal_stroke();
                    preview_upload_required=true;
                    continue;
                }
                if (*type == "selectMunicipality") {
                    if (!ui::validate_web_message(message).accepted) continue;
                    const auto id=static_cast<regional::MunicipalityId>(web_json_number(message,"municipality").value_or(0));
                    if (city_systems->regional.find_municipality(id)) {
                        player_ui.tool=ui::PlayerTool::Inspect;
                        world_selection.select({ui::SelectionKind::Municipality,id,0U});
                        player_ui.context_panel_open=true;
                        last_ui_build_time=std::chrono::steady_clock::time_point::min();
                    }
                    continue;
                }
                if (*type == "cityNetworks") {
                    if (!ui::validate_web_message(message).accepted) continue;
                    const simulation::CityNetworkPolicy policy{
                        web_json_number(message,"freightRoadAllocation").value_or(-1.0),
                        web_json_number(message,"freightRailAllocation").value_or(-1.0)};
                    city_systems->status=city_systems->networks.set_policy(policy) ?
                        "貨物に割り当てる道路・鉄道容量を変更しました" : "容量配分を変更できませんでした";
                    continue;
                }
                if (*type == "regionalNetwork") {
                    if (!ui::validate_web_message(message).accepted) continue;
                    const auto action=web_json_string(message,"action").value_or("");
                    const auto municipality=static_cast<std::uint32_t>(web_json_number(message,"municipality").value_or(0));
                    bool changed=false;
                    if(action=="create" && city_systems->regional.municipalities().size()<256U)
                        changed=city_systems->regional.create_municipality(web_json_string(message,"name").value_or(""))!=0U;
                    else if(action=="rename")
                        changed=city_systems->regional.rename_municipality(municipality,web_json_string(message,"name").value_or(""));
                    else if(action=="assignChunk") {
                        const auto chunk=static_cast<std::uint32_t>(web_json_number(message,"chunk").value_or(0));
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
                            web_json_number(message,"propertyTaxRate").value_or(-1),
                            web_json_number(message,"incomeTaxRate").value_or(-1),
                            web_json_number(message,"salesTaxRate").value_or(-1));
                    else if(action=="agreement" && city_systems->regional.agreements().size()<1024U)
                        changed=city_systems->regional.add_agreement({city_systems->regional.next_agreement_id(),
                            static_cast<std::uint32_t>(web_json_number(message,"first").value_or(0)),
                            static_cast<std::uint32_t>(web_json_number(message,"second").value_or(0)),
                            static_cast<regional::SharedServiceKind>(static_cast<unsigned>(web_json_number(message,"service").value_or(0))),
                            web_json_number(message,"costShareFirst").value_or(.5),true});
                    else if(action=="remove" && municipality!=default_municipality() &&
                        city_systems->regional.find_municipality(municipality)) {
                        // Undo entries naming the removed town then restore unpainted land.
                        (void)city_systems->territory.reassign(municipality,0U);
                        changed=city_systems->regional.remove_municipality(municipality);
                        if(changed) apply_municipal_territory();
                    }
                    else if(action=="removeAgreement")
                        changed=city_systems->regional.remove_agreement(static_cast<std::uint64_t>(web_json_number(message,"id").value_or(0)));
                    city_systems->status=changed ? "自治体の設定を更新しました" : "自治体の設定を更新できませんでした";
                    if(changed) {city_services_last_update=UINT64_MAX;refresh_regional_tax_inputs();update_city_services();}
                    continue;
                }
