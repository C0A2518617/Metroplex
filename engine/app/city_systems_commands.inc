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
                        changed=city_systems->regional.assign_chunk(chunk,municipality);
                        if(changed) (void)parcel_buildings.assign_chunk_municipality(chunk,municipality);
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
                    else if(action=="removeAgreement")
                        changed=city_systems->regional.remove_agreement(static_cast<std::uint64_t>(web_json_number(message,"id").value_or(0)));
                    city_systems->status=changed ? "自治体の設定を更新しました" : "自治体の設定を更新できませんでした";
                    if(changed) {city_services_last_update=UINT64_MAX;refresh_regional_tax_inputs();update_city_services();}
                    continue;
                }
